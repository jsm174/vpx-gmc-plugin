// license:GPLv3+

#include "GodotHost.h"
#include "Plugin.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace GMC {

namespace {

// A sound starts with the first non silent packet and ends after this much continuous silence
constexpr int kSilenceTailMs = 250;
constexpr int kMaxPull = 1024;

std::unique_ptr<PinballPlugin::Controller::CtrlItemProvider<AudioSrcId>> audioProvider;
unsigned int onAudioUpdateMsgId = 0;
unsigned int getAudioOutputMsgId = 0;

std::mutex sinkMutex;
bool sinkOpen = false;

struct Pump
{
   std::thread thread;
   std::mutex mutex;
   std::condition_variable wake;
   bool stop = false;
   int rate = 48000;
};
Pump pump;

CtlResId SourceId() { return { .endpointId = endpointId, .resId = 0 }; }
CtlResId StreamId() { return { .endpointId = endpointId, .resId = 1 }; }

// Audio still queued for the main thread when a run of the pump ends must not start the stream again
std::atomic<unsigned int> pumpRun { 0 };

struct QueuedAudio
{
   AudioUpdateMsg msg {};
   std::vector<uint8_t> samples;
   unsigned int run = 0;
};

void MSGPIAPI PostAudio(void* userData)
{
   std::unique_ptr<QueuedAudio> queued(static_cast<QueuedAudio*>(userData));
   if (msgApi && queued->run == pumpRun)
      msgApi->BroadcastMsg(endpointId, onAudioUpdateMsgId, &queued->msg);
}

void Forward(const std::vector<int32_t>& mixed, int frames, int rate)
{
   std::lock_guard lock(sinkMutex);
   if (!sinkOpen || !msgApi)
      return;
   auto queued = std::make_unique<QueuedAudio>();
   queued->run = pumpRun;
   queued->samples.resize(static_cast<size_t>(frames) * 2 * sizeof(float));
   auto* out = reinterpret_cast<float*>(queued->samples.data());
   for (int i = 0; i < frames * 2; i++)
      out[i] = static_cast<float>(mixed[i]) * (1.f / 2147483648.f);
   AudioUpdateMsg& msg = queued->msg;
   msg.sourceId = SourceId();
   msg.streamId = StreamId();
   msg.channelFormat = CTLPI_AUDIO_FORMAT_CHANNEL_STEREO;
   msg.sampleFormat = CTLPI_AUDIO_FORMAT_SAMPLE_FLOAT;
   msg.sampleRate = static_cast<unsigned int>(rate);
   msg.volume = 1.f;
   msg.bufferSize = static_cast<unsigned int>(queued->samples.size());
   msg.buffer = queued->samples.data();
   msgApi->RunOnMainThread(endpointId, kQueued, PostAudio, queued.release());
}

void RunPump()
{
   std::vector<int32_t> mixed(kMaxPull * 2);
   bool playing = false;
   int silentFrames = 0;
   int64_t produced = 0;
   auto start = std::chrono::steady_clock::now();
   while (true)
   {
      const int rate = pump.rate;
      if (!IsGodotStarted())
      {
         start = std::chrono::steady_clock::now();
         produced = 0;
      }
      const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
      int64_t due = static_cast<int64_t>(elapsed * rate) - produced;
      if (due > rate / 5)
      {
         // Late by more than 200 ms (the host stalled): skip ahead rather than catching up in a burst
         produced += due - rate / 50;
         due = rate / 50;
      }
      while (due > 0)
      {
         const int frames = static_cast<int>(std::min<int64_t>(due, kMaxPull));
         if (MixGodotAudio(frames, mixed.data()) != frames)
            break;
         produced += frames;
         due -= frames;
         bool silent = true;
         for (int i = 0; i < frames * 2 && silent; i++)
            silent = mixed[i] == 0;
         if (silent)
         {
            if (!playing)
               continue;
            silentFrames += frames;
            if (silentFrames >= rate * kSilenceTailMs / 1000)
            {
               playing = false;
               continue;
            }
         }
         else
         {
            playing = true;
            silentFrames = 0;
         }
         Forward(mixed, frames, rate);
      }
      std::unique_lock lock(pump.mutex);
      if (pump.wake.wait_for(lock, std::chrono::milliseconds(5), [] { return pump.stop; }))
         break;
   }
}

}

void RegisterAudio()
{
   onAudioUpdateMsgId = msgApi->GetMsgID(CTLPI_NAMESPACE, CTLPI_AUDIO_ON_UPDATE_MSG);
   getAudioOutputMsgId = msgApi->GetMsgID(CTLPI_NAMESPACE, CTLPI_AUDIO_GET_OUTPUT_MSG);
   audioProvider = std::make_unique<PinballPlugin::Controller::CtrlItemProvider<AudioSrcId>>(msgApi, endpointId, CTLPI_AUDIO_GET_SRC_MSG, CTLPI_AUDIO_ON_SRC_CHG_MSG);
   audioProvider->SetItem({ .id = SourceId(), .overrideId = {}, .name = "GMC", .desc = "Audio of the Godot media controller (GMC)", .target = CTLPI_AUDIO_TARGET_BACKGLASS });
   std::lock_guard lock(sinkMutex);
   sinkOpen = true;
}

void UnregisterAudio()
{
   {
      std::lock_guard lock(sinkMutex);
      sinkOpen = false;
   }
   audioProvider.reset();
   msgApi->ReleaseMsgID(onAudioUpdateMsgId);
   msgApi->ReleaseMsgID(getAudioOutputMsgId);
}

int AudioOutputRate()
{
   GetAudioOutputMsg msg { CTLPI_AUDIO_TARGET_BACKGLASS, 0 };
   msgApi->BroadcastMsg(endpointId, getAudioOutputMsgId, &msg);
   return msg.sampleRate ? static_cast<int>(msg.sampleRate) : 48000;
}

void StartAudioPump(int rate)
{
   if (pump.thread.joinable())
      return;
   pump.rate = rate;
   pump.stop = false;
   pump.thread = std::thread(RunPump);
}

void StopAudioPump()
{
   if (!pump.thread.joinable())
      return;
   {
      std::lock_guard lock(pump.mutex);
      pump.stop = true;
   }
   pump.wake.notify_all();
   pump.thread.join();
   pumpRun++;
   if (msgApi)
   {
      AudioUpdateMsg msg {};
      msg.sourceId = SourceId();
      msg.streamId = StreamId();
      msg.buffer = nullptr;
      msgApi->BroadcastMsg(endpointId, onAudioUpdateMsgId, &msg);
   }
}

}
