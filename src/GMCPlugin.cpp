// license:GPLv3+

#include "GodotHost.h"
#include "GMCVersion.h"
#include "Plugin.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <climits>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace GMC {

LPI_IMPLEMENT_CPP

const MsgPluginAPI* msgApi = nullptr;
VPXPluginAPI* vpxApi = nullptr;
ScriptablePluginAPI* scriptApi = nullptr;
uint32_t endpointId = 0;

namespace {

unsigned int getVpxApiMsgId = 0;
unsigned int getScriptApiMsgId = 0;
unsigned int onGameEndMsgId = 0;

MSGPI_INT_VAL_SETTING(frameRateProp, "FrameRate", "Frame rate", "How many times per second Godot runs a frame", true, 10, 120, 30);

std::filesystem::path GodotLibrary()
{
#if defined(GMC_STATIC_GODOT)
   return "libgodot";
#elif defined(_WIN32)
   return PluginDirectory() / "libgodot.dll";
#elif defined(__APPLE__)
   return PluginDirectory() / "libgodot.dylib";
#else
   return PluginDirectory() / "libgodot.so";
#endif
}

// Godot renders offscreen on a thread of its own, so it needs neither VPX's main thread nor a window. An instance is
// created for each game and destroyed at its end.
struct GodotThread
{
   std::thread thread;
   std::mutex mutex;
   std::condition_variable wake;
   bool stop = false;
   std::atomic<int> frameRate { 30 };
   std::mutex logMutex;
   std::vector<std::pair<unsigned int, std::string>> logs;
};

GodotThread godot;

void ThreadLog(unsigned int level, std::string text)
{
   std::lock_guard lock(godot.logMutex);
   godot.logs.emplace_back(level, std::move(text));
}

bool StopRequested()
{
   std::lock_guard lock(godot.mutex);
   return godot.stop;
}

void RunGodot(std::vector<std::string> args, int audioRate)
{
   const std::filesystem::path library = args[0];
   std::string error;
   const auto launchStart = std::chrono::steady_clock::now();
   if (!StartGodot(library, args, audioRate, error))
      ThreadLog(LPI_LVL_ERROR, error);
   else
   {
      ThreadLog(LPI_LVL_INFO, std::format("Godot started in {} ms", std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - launchStart).count()));
      auto next = std::chrono::steady_clock::now();
      while (!StopRequested())
      {
         if (IterateGodot())
         {
            ThreadLog(LPI_LVL_WARN, "Godot media controller quit during the game");
            break;
         }
         next += std::chrono::microseconds(1000000 / std::clamp(godot.frameRate.load(), 10, 120));
         const auto now = std::chrono::steady_clock::now();
         if (next < now)
            next = now;
         std::unique_lock lock(godot.mutex);
         godot.wake.wait_until(lock, next, [&] { return godot.stop; });
      }
      // The BCP client is closed before stopping: GMC then stops its server and asks to quit, which ends its BCP thread
      const auto quitDeadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(2000);
      while (std::chrono::steady_clock::now() < quitDeadline && !IterateGodot())
         std::this_thread::sleep_for(std::chrono::milliseconds(16));
   }
   const auto destroyStart = std::chrono::steady_clock::now();
   DestroyGodot();
   ThreadLog(LPI_LVL_INFO, std::format("Godot destroyed in {} ms", std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - destroyStart).count()));
}

void StopGodot()
{
   if (!godot.thread.joinable())
      return;
   StopAudioPump();
   CloseMediaController();
   {
      std::lock_guard lock(godot.mutex);
      godot.stop = true;
   }
   godot.wake.notify_all();
   godot.thread.join();
}

void Suspend()
{
   DisconnectControllers();
   CloseMediaController();
   UnloadBcpScript();
   BlankDisplays();
   StopGodot();
   FlushGodotLog();
}

void MSGPIAPI OnGameEnd(const unsigned int, void*, void*) { Suspend(); }

void Launch(const std::filesystem::path& target, bool isProject)
{
   std::error_code ec;
   const auto canonical = std::filesystem::weakly_canonical(target, ec);
   StopGodot();
   godot.frameRate = frameRateProp_Get();
   godot.stop = false;
   const int audioRate = AudioOutputRate();
   VPXInfo info {};
   vpxApi->GetVpxInfo(&info);
   if (info.prefPath)
      SetGodotDataDir(std::filesystem::path(info.prefPath) / "gmc");
   LOGI(std::format("Starting Godot in process with {}", canonical.string()));
   godot.thread = std::thread(RunGodot, LaunchArgs(GodotLibrary(), canonical, isProject), audioRate);
   StartAudioPump(audioRate);
}

}

void FlushGodotLog()
{
   std::vector<std::pair<unsigned int, std::string>> logs;
   {
      std::lock_guard lock(godot.logMutex);
      logs.swap(godot.logs);
   }
   for (const auto& [level, text] : logs)
   {
      if (level == LPI_LVL_ERROR)
         LOGE(text);
      else if (level == LPI_LVL_WARN)
         LOGW(text);
      else
         LOGI(text);
   }
}

std::filesystem::path PluginDirectory()
{
#ifdef _WIN32
   HMODULE module = nullptr;
   GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&PluginDirectory), &module);
   wchar_t buffer[MAX_PATH];
   GetModuleFileNameW(module, buffer, MAX_PATH);
   return std::filesystem::path(buffer).parent_path();
#else
   Dl_info info {};
   if (dladdr(reinterpret_cast<void*>(&PluginDirectory), &info) == 0 || !info.dli_fname)
      return {};
   char buffer[PATH_MAX];
   if (!realpath(info.dli_fname, buffer))
      return {};
   return std::filesystem::path(buffer).parent_path();
#endif
}

// On iOS and Android VPX's application packages the assets of all plugins under plugins/<plugin> of its own path
std::filesystem::path AssetsDirectory()
{
#if defined(GMC_STATIC_GODOT)
   VPXInfo info {};
   if (vpxApi)
      vpxApi->GetVpxInfo(&info);
   return std::filesystem::path(info.path ? info.path : "") / "plugins" / "gmc" / "assets";
#else
   return PluginDirectory() / "assets";
#endif
}

std::filesystem::path TableDirectory()
{
   if (!vpxApi || !vpxApi->GetTableInfo)
      return std::filesystem::current_path();
   VPXTableInfo info {};
   vpxApi->GetTableInfo(&info);
   if (!info.path || !*info.path)
      return std::filesystem::current_path();
   return std::filesystem::path(info.path).parent_path();
}

// Godot keeps pointers into this module (the host's GDExtension callbacks) while an instance exists
void PinModule()
{
#ifdef _WIN32
   HMODULE module = nullptr;
   GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, reinterpret_cast<LPCSTR>(&PinModule), &module);
#else
   Dl_info info {};
   if (dladdr(reinterpret_cast<void*>(&PinModule), &info) != 0 && info.dli_fname)
      dlopen(info.dli_fname, RTLD_NOW | RTLD_NODELETE);
#endif
}

void LaunchPack(const std::filesystem::path& pack) { Launch(pack, false); }

bool LaunchProject(const std::filesystem::path& project, std::string& error)
{
   std::error_code ec;
   if (!std::filesystem::is_regular_file(project / "project.godot", ec))
   {
      error = std::format("{} is not a Godot project folder", project.string());
      return false;
   }
   Launch(project, true);
   return true;
}

}

using namespace GMC;

MSGPI_EXPORT void MSGPIAPI GMCPluginLoad(const uint32_t sessionId, const MsgPluginAPI* api)
{
   PinModule();
   msgApi = api;
   endpointId = sessionId;
   LPISetup(endpointId, msgApi);

   msgApi->RegisterSetting(endpointId, &frameRateProp);

   getVpxApiMsgId = msgApi->GetMsgID(VPXPI_NAMESPACE, VPXPI_MSG_GET_API);
   msgApi->BroadcastMsg(endpointId, getVpxApiMsgId, &vpxApi);
   getScriptApiMsgId = msgApi->GetMsgID(SCRIPTPI_NAMESPACE, SCRIPTPI_MSG_GET_API);
   msgApi->BroadcastMsg(endpointId, getScriptApiMsgId, &scriptApi);
   msgApi->SubscribeMsg(endpointId, onGameEndMsgId = msgApi->GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_ON_GAME_END), OnGameEnd, nullptr);

   RegisterDisplays();
   RegisterAudio();
   RegisterScriptClasses();

   LOGI("GMC plugin v" GMC_PLUGIN_VERSION " (" GMC_PLUGIN_SHA ") loaded, with Godot " GMC_GODOT_TAG " and " GMC_GODOT_PATCHES " patches"s);
}

MSGPI_EXPORT void MSGPIAPI GMCPluginUnload()
{
   Suspend();
   UnregisterScriptClasses();
   UnregisterAudio();
   UnregisterDisplays();
   msgApi->FlushPendingCallbacks(endpointId);

   msgApi->UnsubscribeMsg(onGameEndMsgId, OnGameEnd, nullptr);
   msgApi->ReleaseMsgID(onGameEndMsgId);
   msgApi->ReleaseMsgID(getVpxApiMsgId);
   msgApi->ReleaseMsgID(getScriptApiMsgId);

   vpxApi = nullptr;
   scriptApi = nullptr;
   msgApi = nullptr;
   endpointId = 0;
}
