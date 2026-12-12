// license:GPLv3+

#include "Plugin.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

namespace GMC {

namespace {

// Triple buffer: the BCP socket thread fills 'back' and publishes it as 'latest', the renderer takes 'latest' as 'front'
struct Display
{
   Display(std::string displayName, uint32_t displayId, uint32_t w, uint32_t h, bool dmd)
      : name(std::move(displayName)), id(displayId), width(w), height(h), isDmd(dmd)
   {
      for (auto& b : buffers)
         b.assign(static_cast<size_t>(w) * h * 3, 0);
   }

   void Write(const uint8_t* data, size_t size)
   {
      const size_t pixels = static_cast<size_t>(width) * height;
      std::vector<uint8_t>& dst = buffers[back];
      if (size == pixels * 3)
         std::memcpy(dst.data(), data, size);
      else if (size == pixels * 4)
      {
         for (size_t i = 0; i < pixels; i++)
         {
            dst[i * 3 + 0] = data[i * 4 + 0];
            dst[i * 3 + 1] = data[i * 4 + 1];
            dst[i * 3 + 2] = data[i * 4 + 2];
         }
      }
      else
      {
         if (!sizeWarned)
            LOGE(std::format("Display {} is registered as {}x{} but Godot sent {} bytes", name, width, height, size));
         sizeWarned = true;
         return;
      }
      std::lock_guard lock(mutex);
      std::swap(back, latest);
      latestId = ++counter;
      fresh = true;
      received = true;
   }

   DisplayFrame Read()
   {
      std::lock_guard lock(mutex);
      if (fresh)
      {
         std::swap(front, latest);
         frontId = latestId;
         fresh = false;
      }
      return { frontId, buffers[front].data() };
   }

   void Blank()
   {
      std::lock_guard lock(mutex);
      std::ranges::fill(buffers[latest], 0);
      latestId = ++counter;
      fresh = true;
   }

   const std::string name;
   const uint32_t id;
   const uint32_t width;
   const uint32_t height;
   const bool isDmd;

   std::mutex mutex;
   std::vector<uint8_t> buffers[3];
   int back = 0;
   int latest = 1;
   int front = 2;
   unsigned int counter = 1;
   unsigned int latestId = 1;
   unsigned int frontId = 0;
   bool fresh = true;
   bool received = false;
   bool sizeWarned = false;
};

std::mutex displaysMutex;
std::map<std::string, std::shared_ptr<Display>> displays;
std::unique_ptr<PinballPlugin::Controller::CtrlItemProvider<DisplaySrcId>> displayProvider;
unsigned int getAuxRendererMsgId = 0;
unsigned int onAuxRendererChgMsgId = 0;

struct WindowTexture
{
   VPXTexture texture = nullptr;
   unsigned int frameId = 0;
};
WindowTexture windowTexture;

void DeleteWindowTextures()
{
   if (windowTexture.texture && vpxApi)
      vpxApi->DeleteTexture(windowTexture.texture);
   windowTexture = {};
}

// The media controller's display on the score view window (where B2S or PUP can embed it), like Nixie: VPX picks the
// renderer of the window by priority ([ScoreView] Priority.GMC), and this one only draws once Godot has sent a frame, so
// the next renderer is used otherwise. It is not offered for the backglass, where it would replace the B2S art: B2S
// display overlays show it on the art instead.
int MSGPIAPI RenderWindow(VPXRenderContext2D* ctx, void*)
{
   if (ctx->window != VPXWINDOW_ScoreView || !vpxApi)
      return 0;
   std::shared_ptr<Display> display;
   {
      std::lock_guard lock(displaysMutex);
      for (auto& [name, candidate] : displays)
         if (!display || candidate->id < display->id)
            display = candidate;
   }
   if (!display)
      return 0;
   {
      std::lock_guard lock(display->mutex);
      if (!display->received)
         return 0;
   }
   const DisplayFrame frame = display->Read();
   WindowTexture& wt = windowTexture;
   if (!wt.texture || wt.frameId != frame.frameId)
   {
      vpxApi->UpdateTexture(&wt.texture, static_cast<int>(display->width), static_cast<int>(display->height), VPXTEXFMT_sRGB8, frame.frame);
      wt.frameId = frame.frameId;
   }
   const auto w = static_cast<float>(display->width);
   const auto h = static_cast<float>(display->height);
   ctx->srcWidth = w;
   ctx->srcHeight = h;
   ctx->DrawImage(ctx, wt.texture, 1.f, 1.f, 1.f, 1.f, 0.f, 0.f, w, h, 0.f, 0.f, 0.f, 0.f, 0.f, w, h);
   return 1;
}

void MSGPIAPI OnGetAuxRenderer(const unsigned int, void*, void* msgData)
{
   static constexpr AncillaryRendererDef entry = { "GMC", "GMC", "Display of the Godot media controller (GMC)", nullptr, RenderWindow };
   auto* msg = static_cast<GetAncillaryRendererMsg*>(msgData);
   if (msg->window == VPXWINDOW_ScoreView)
   {
      if (msg->count < msg->maxEntryCount)
         msg->entries[msg->count] = entry;
      msg->count++;
   }
}

DisplayFrame MSGPIAPI GetRenderFrame(void* context) { return static_cast<Display*>(context)->Read(); }

void Advertise()
{
   if (!displayProvider)
      return;
   displayProvider->ClearItems();
   std::vector<DisplaySrcId> items;
   {
      std::lock_guard lock(displaysMutex);
      for (auto& [name, display] : displays)
      {
         DisplaySrcId src {};
         src.id = { .endpointId = endpointId, .resId = display->id };
         src.width = display->width;
         src.height = display->height;
         src.hardware = display->isDmd ? CTLPI_DISPLAY_HARDWARE_RGB_LED : CTLPI_DISPLAY_HARDWARE_LCD_DISPLAY;
         src.callContext = display.get();
         src.frameFormat = CTLPI_DISPLAY_FORMAT_SRGB888;
         src.GetRenderFrame = GetRenderFrame;
         items.push_back(src);
      }
   }
   if (!items.empty())
      displayProvider->AddItems(items);
}

}

void RegisterDisplays()
{
   displayProvider = std::make_unique<PinballPlugin::Controller::CtrlItemProvider<DisplaySrcId>>(msgApi, endpointId, CTLPI_DISPLAY_GET_SRC_MSG, CTLPI_DISPLAY_ON_SRC_CHG_MSG);
   msgApi->SubscribeMsg(endpointId, getAuxRendererMsgId = msgApi->GetMsgID(VPXPI_NAMESPACE, VPXPI_MSG_GET_AUX_RENDERER), OnGetAuxRenderer, nullptr);
   msgApi->BroadcastMsg(endpointId, onAuxRendererChgMsgId = msgApi->GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_AUX_RENDERER_CHG), nullptr);
}

void UnregisterDisplays()
{
   msgApi->UnsubscribeMsg(getAuxRendererMsgId, OnGetAuxRenderer, nullptr);
   msgApi->BroadcastMsg(endpointId, onAuxRendererChgMsgId, nullptr);
   msgApi->ReleaseMsgID(getAuxRendererMsgId);
   msgApi->ReleaseMsgID(onAuxRendererChgMsgId);
   DeleteWindowTextures();
   displayProvider.reset();
   std::lock_guard lock(displaysMutex);
   displays.clear();
}

bool AddDisplay(const std::string& name, int width, int height, int id, bool isDmd, std::string& error)
{
   if (name.empty() || width < 1 || height < 1 || width > 8192 || height > 8192 || id < 0)
   {
      error = std::format("Invalid display {} {}x{} id {}", name, width, height, id);
      return false;
   }
   {
      std::lock_guard lock(displaysMutex);
      for (auto& [otherName, other] : displays)
      {
         if (otherName != name && other->id == static_cast<uint32_t>(id))
         {
            error = std::format("Display id {} is already used by {}", id, otherName);
            return false;
         }
      }
      displays[name] = std::make_shared<Display>(name, static_cast<uint32_t>(id), static_cast<uint32_t>(width), static_cast<uint32_t>(height), isDmd);
   }
   Advertise();
   LOGI(std::format("Display {} {}x{} published as ctrl://gmc/display?id={}", name, width, height, id));
   return true;
}

void ClearDisplays()
{
   if (displayProvider)
      displayProvider->ClearItems();
   std::lock_guard lock(displaysMutex);
   displays.clear();
}

void BlankDisplays()
{
   std::lock_guard lock(displaysMutex);
   for (auto& [name, display] : displays)
      display->Blank();
}

void OnFrame(const std::string& name, const uint8_t* data, size_t size)
{
   std::shared_ptr<Display> display;
   {
      std::lock_guard lock(displaysMutex);
      const auto it = displays.find(name);
      if (it == displays.end())
         return;
      display = it->second;
   }
   display->Write(data, size);
}

}
