// license:GPLv3+

#include "GodotHost.h"

#include "gdextension_interface.h"

#include <atomic>
#include <cstdint>
#include <cstring>
#include <format>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace GMC {

namespace {

using CreateInstanceFn = GDExtensionObjectPtr (*)(int, char*[], GDExtensionInitializationFunction);
using DestroyInstanceFn = void (*)(GDExtensionObjectPtr);
using UseHostAudioFn = void (*)(int);
using MixAudioFn = int (*)(int, int32_t*);

constexpr GDExtensionInt kHashBoolNoArgs = 2240911060;

GDExtensionInterfaceGetProcAddress getProcAddress = nullptr;
GDExtensionInterfaceObjectMethodBindPtrcall methodBindPtrcall = nullptr;
GDExtensionObjectPtr instance = nullptr;
GDExtensionMethodBindPtr startBind = nullptr;
GDExtensionMethodBindPtr iterationBind = nullptr;
std::atomic<bool> started { false };
DestroyInstanceFn destroyInstance = nullptr;
MixAudioFn mixAudio = nullptr;


void InitializeLevel(void*, GDExtensionInitializationLevel) { }

GDExtensionBool InitializeHost(GDExtensionInterfaceGetProcAddress getProc, GDExtensionClassLibraryPtr, GDExtensionInitialization* init)
{
   getProcAddress = getProc;
   init->minimum_initialization_level = GDEXTENSION_INITIALIZATION_CORE;
   init->userdata = nullptr;
   init->initialize = InitializeLevel;
   init->deinitialize = InitializeLevel;
   return 1;
}

GDExtensionMethodBindPtr GetMethodBind(const char* className, const char* methodName, GDExtensionInt hash)
{
   auto newStringName = reinterpret_cast<GDExtensionInterfaceStringNameNewWithUtf8Chars>(getProcAddress("string_name_new_with_utf8_chars"));
   auto getMethodBind = reinterpret_cast<GDExtensionInterfaceClassdbGetMethodBind>(getProcAddress("classdb_get_method_bind"));
   if (!newStringName || !getMethodBind)
      return nullptr;
   alignas(8) uint8_t classStringName[8] {};
   alignas(8) uint8_t methodStringName[8] {};
   newStringName(classStringName, className);
   newStringName(methodStringName, methodName);
   return getMethodBind(classStringName, methodStringName, hash);
}

bool CallBool(GDExtensionMethodBindPtr bind)
{
   alignas(8) uint8_t result[8] {};
   methodBindPtrcall(bind, instance, nullptr, result);
   return result[0] != 0;
}

void* OpenLibrary(const std::filesystem::path& library, std::string& error)
{
#ifdef _WIN32
   HMODULE module = LoadLibraryW(library.wstring().c_str());
   if (!module)
      error = std::format("Failed to load {}", library.string());
   return module;
#else
   void* module = dlopen(library.string().c_str(), RTLD_NOW | RTLD_LOCAL | RTLD_NODELETE);
   if (!module)
      error = std::format("Failed to load {}: {}", library.string(), dlerror());
   return module;
#endif
}

void* GetSymbol(void* module, const char* name)
{
#ifdef _WIN32
   return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(module), name));
#else
   return dlsym(module, name);
#endif
}

}

// The offscreen display server (added by this plugin's Godot patch) renders without any window. GMC keeps sending its DMD
// frames, so nothing has to be presented. Iterations must not sleep on the host's thread, hence no frame cap.
std::vector<std::string> LaunchArgs(const std::filesystem::path& library, const std::filesystem::path& target, bool isProject)
{
   return { library.string(), isProject ? "--path" : "--main-pack", target.string(), "--display-driver", "offscreen", "--audio-driver", "Dummy", "--max-fps", "0" };
}

bool StartGodot(const std::filesystem::path& library, const std::vector<std::string>& args, int hostAudioRate, std::string& error)
{
   if (started)
      return true;
   if (instance)
   {
      error = "Godot failed to start earlier in this process";
      return false;
   }
   getProcAddress = nullptr;

   void* module = OpenLibrary(library, error);
   if (!module)
      return false;
   auto createInstance = reinterpret_cast<CreateInstanceFn>(GetSymbol(module, "libgodot_create_godot_instance"));
   if (!createInstance)
   {
      error = "libgodot_create_godot_instance not found";
      return false;
   }

   std::vector<std::string> argStorage = args;
   std::vector<char*> argv;
   for (auto& arg : argStorage)
      argv.push_back(arg.data());
   argv.push_back(nullptr);

   destroyInstance = reinterpret_cast<DestroyInstanceFn>(GetSymbol(module, "libgodot_destroy_godot_instance"));
   if (hostAudioRate > 0)
   {
      auto useHostAudio = reinterpret_cast<UseHostAudioFn>(GetSymbol(module, "libgodot_use_host_audio"));
      mixAudio = reinterpret_cast<MixAudioFn>(GetSymbol(module, "libgodot_mix_audio"));
      if (!useHostAudio || !mixAudio)
      {
         error = "libgodot has no host audio support (libgodot_use_host_audio)";
         return false;
      }
      useHostAudio(hostAudioRate);
   }

   instance = createInstance(static_cast<int>(argStorage.size()), argv.data(), InitializeHost);
   if (!instance || !getProcAddress)
   {
      error = "Godot instance creation failed";
      return false;
   }

   methodBindPtrcall = reinterpret_cast<GDExtensionInterfaceObjectMethodBindPtrcall>(getProcAddress("object_method_bind_ptrcall"));
   startBind = GetMethodBind("GodotInstance", "start", kHashBoolNoArgs);
   iterationBind = GetMethodBind("GodotInstance", "iteration", kHashBoolNoArgs);
   if (!methodBindPtrcall || !startBind || !iterationBind)
   {
      error = "GodotInstance methods not found";
      return false;
   }

   started = CallBool(startBind);
   if (!started)
      error = "GodotInstance.start failed";
   return started;
}

bool IterateGodot()
{
   if (!started)
      return false;
   return CallBool(iterationBind);
}

bool IsGodotStarted() { return started; }

void DestroyGodot()
{
   started = false;
   if (instance && destroyInstance)
      destroyInstance(instance);
   instance = nullptr;
}

int MixGodotAudio(int frames, int32_t* buffer) { return started && mixAudio ? mixAudio(frames, buffer) : 0; }

}
