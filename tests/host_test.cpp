// license:GPLv3+

#include "Bcp.h"
#include "GodotHost.h"

#include <chrono>
#include <cstdio>
#include <fstream>
#include <mutex>
#include <thread>
#include <vector>

#ifdef __APPLE__
#include <mach/mach.h>
#include <malloc/malloc.h>
extern "C" void* objc_autoreleasePoolPush();
extern "C" void objc_autoreleasePoolPop(void*);
#endif

static double ResidentMB()
{
#ifdef __APPLE__
   mach_task_basic_info info {};
   mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
   if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, reinterpret_cast<task_info_t>(&info), &count) == KERN_SUCCESS)
      return info.resident_size / (1024.0 * 1024.0);
#endif
   return 0;
}

int main(int argc, char** argv)
{
   if (argc < 5)
   {
      std::fprintf(stderr, "usage: %s libgodot.dylib game.pck width height [seconds] [out.ppm] [recreate N]\n", argv[0]);
      return 2;
   }
   const std::filesystem::path library = argv[1];
   const std::filesystem::path pack = argv[2];
   const int width = std::atoi(argv[3]);
   const int height = std::atoi(argv[4]);
   const double seconds = argc > 5 ? std::atof(argv[5]) : 15.0;
   const std::string out = argc > 6 ? argv[6] : "frame.ppm";

   std::mutex frameMutex;
   std::vector<uint8_t> lastFrame;
   size_t frameCount = 0;
   GMC::BcpClient bcp([&](const std::string& name, const uint8_t* data, size_t size) {
      std::lock_guard lock(frameMutex);
      lastFrame.assign(data, data + size);
      frameCount++;
   });

   GMC::SetGodotDataDir(std::filesystem::absolute(out).parent_path() / "godot-data");
   std::fprintf(stderr, "resident before godot: %.0f MB\n", ResidentMB());
   const int recreateCycles = argc > 8 && std::string(argv[7]) == "recreate" ? std::atoi(argv[8]) : 0;
   const int audioRate = recreateCycles > 0 ? 48000 : 0;
   std::string error;
   if (!GMC::StartGodot(library, GMC::LaunchArgs(library, pack, false), audioRate, error))
   {
      std::fprintf(stderr, "start failed: %s\n", error.c_str());
      return 1;
   }
   std::fprintf(stderr, "godot started\n");

   auto session = [&](bool playGameSlide) {
      bcp.Connect(5050);
      const auto start = std::chrono::steady_clock::now();
      auto next = start;
      size_t iterations = 0;
      double maxIterMs = 0;
      bool sentReset = false;
      while (std::chrono::steady_clock::now() - start < std::chrono::duration<double>(seconds))
      {
         const auto t0 = std::chrono::steady_clock::now();
#ifdef __APPLE__
         void* pool = objc_autoreleasePoolPush();
         const bool quit = GMC::IterateGodot();
         objc_autoreleasePoolPop(pool);
#else
         const bool quit = GMC::IterateGodot();
#endif
         if (quit)
         {
            std::fprintf(stderr, "godot asked to quit\n");
            break;
         }
         const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
         if (iterations > 30 && ms > maxIterMs)
            maxIterMs = ms;
         iterations++;
         if (bcp.IsConnected() && !sentReset)
         {
            bcp.Send("reset");
            if (playGameSlide)
               bcp.Send(R"(trigger?json={"name": "slides_play", "settings": {"base": {"action": "play", "expire": 0}}, "context": "base", "calling_context": "", "priority": 200})");
            sentReset = true;
         }
         GMC::BcpMessage m;
         while (bcp.Pop(m))
            if (m.command == "hello")
               std::fprintf(stderr, "bcp <- %s\n", m.raw.substr(0, 160).c_str());
         next += std::chrono::milliseconds(33);
         std::this_thread::sleep_until(next);
      }
      std::fprintf(stderr, "iterations %zu, max iteration %.1f ms, connected %d, frames %zu, error '%s'\n", iterations, maxIterMs, bcp.IsConnected() ? 1 : 0, frameCount,
         bcp.GetLastError().c_str());
   };

   auto writeFrame = [&](const std::string& path) {
      std::lock_guard lock(frameMutex);
      const size_t pixels = static_cast<size_t>(width) * height;
      if (lastFrame.size() == pixels * 3 || lastFrame.size() == pixels * 4)
      {
         const size_t bpp = lastFrame.size() / pixels;
         std::ofstream f(path, std::ios::binary);
         f << "P6\n" << width << " " << height << "\n255\n";
         for (size_t i = 0; i < pixels; i++)
            f.write(reinterpret_cast<const char*>(&lastFrame[i * bpp]), 3);
         std::fprintf(stderr, "wrote %s (%zu bytes per pixel)\n", path.c_str(), bpp);
      }
      else if (!lastFrame.empty())
         std::fprintf(stderr, "frame size %zu does not match %dx%d\n", lastFrame.size(), width, height);
   };

   auto iterateFor = [](int ms, bool untilQuit) {
      const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
      while (std::chrono::steady_clock::now() < end)
      {
         if (GMC::IterateGodot() && untilQuit)
            return true;
         std::this_thread::sleep_for(std::chrono::milliseconds(16));
      }
      return false;
   };

   auto numbered = [&](int n) { return out.substr(0, out.rfind('.')) + "-" + std::to_string(n) + out.substr(out.rfind('.')); };
   if (recreateCycles > 0)
   {
      for (int cycle = 1; cycle <= recreateCycles; cycle++)
      {
         if (cycle > 1)
         {
            const auto t0 = std::chrono::steady_clock::now();
            if (!GMC::StartGodot(library, GMC::LaunchArgs(library, pack, false), audioRate, error))
            {
               std::fprintf(stderr, "cycle %d: start failed: %s\n", cycle, error.c_str());
               return 1;
            }
            std::fprintf(stderr, "cycle %d: godot started in %.0f ms\n", cycle, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
         }
         {
            std::lock_guard lock(frameMutex);
            lastFrame.clear();
         }
         session(cycle % 2 == 1);
         writeFrame(numbered(cycle));
         {
            std::vector<int32_t> mix(1024 * 2);
            int mixed = 0;
            for (int i = 0; i < 20; i++)
               mixed += GMC::MixGodotAudio(1024, mix.data());
            std::fprintf(stderr, "cycle %d: host audio mixed %d frames\n", cycle, mixed);
         }
         std::fprintf(stderr, "cycle %d: resident while running: %.0f MB\n", cycle, ResidentMB());
         bcp.Disconnect();
         iterateFor(200, true);
         const auto t0 = std::chrono::steady_clock::now();
#ifdef __APPLE__
         void* pool = objc_autoreleasePoolPush();
         GMC::DestroyGodot();
         objc_autoreleasePoolPop(pool);
#else
         GMC::DestroyGodot();
#endif
#ifdef __APPLE__
         malloc_zone_pressure_relief(nullptr, 0);
#endif
         std::fprintf(stderr, "cycle %d: destroyed in %.0f ms, resident after: %.0f MB\n", cycle, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(), ResidentMB());
      }
      std::fprintf(stderr, "recreate test done\n");
      return 0;
   }

   session(false);
   writeFrame(out);
   bcp.Disconnect();
   std::_Exit(0);
}
