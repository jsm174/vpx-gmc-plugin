// license:GPLv3+

#include "GodotHost.h"

#include "gdextension_interface.h"

#include <atomic>
#include <cstdint>
#include <cstring>
#include <format>
#include <mutex>

#if defined(GMC_STATIC_GODOT)
#elif defined(_WIN32)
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
using SetDataDirFn = void (*)(const char*);

constexpr GDExtensionInt kHashBoolNoArgs = 2240911060;

GDExtensionInterfaceGetProcAddress getProcAddress = nullptr;
GDExtensionInterfaceObjectMethodBindPtrcall methodBindPtrcall = nullptr;
GDExtensionObjectPtr instance = nullptr;
GDExtensionMethodBindPtr startBind = nullptr;
GDExtensionMethodBindPtr iterationBind = nullptr;
std::atomic<bool> started { false };
DestroyInstanceFn destroyInstance = nullptr;
MixAudioFn mixAudio = nullptr;
std::mutex mixMutex;
std::filesystem::path dataDir;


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
   auto getDestructor = reinterpret_cast<GDExtensionInterfaceVariantGetPtrDestructor>(getProcAddress("variant_get_ptr_destructor"));
   if (!newStringName || !getMethodBind || !getDestructor)
      return nullptr;
   const GDExtensionPtrDestructor destroyStringName = getDestructor(GDEXTENSION_VARIANT_TYPE_STRING_NAME);
   alignas(8) uint8_t classStringName[8] {};
   alignas(8) uint8_t methodStringName[8] {};
   newStringName(classStringName, className);
   newStringName(methodStringName, methodName);
   const GDExtensionMethodBindPtr bind = getMethodBind(classStringName, methodStringName, hash);
   if (destroyStringName)
   {
      destroyStringName(classStringName);
      destroyStringName(methodStringName);
   }
   return bind;
}

bool CallBool(GDExtensionMethodBindPtr bind)
{
   alignas(8) uint8_t result[8] {};
   methodBindPtrcall(bind, instance, nullptr, result);
   return result[0] != 0;
}

#if defined(GMC_STATIC_GODOT)

extern "C"
{
   GDExtensionObjectPtr libgodot_create_godot_instance(int, char*[], GDExtensionInitializationFunction);
   void libgodot_destroy_godot_instance(GDExtensionObjectPtr);
   void libgodot_use_host_audio(int);
   int libgodot_mix_audio(int, int32_t*);
#ifdef __ANDROID__
   void libgodot_android_set_data_dir(const char*);
#endif
}

struct GodotLibrary
{
   CreateInstanceFn createInstance = libgodot_create_godot_instance;
   DestroyInstanceFn destroyInstance = libgodot_destroy_godot_instance;
   UseHostAudioFn useHostAudio = libgodot_use_host_audio;
   MixAudioFn mixAudio = libgodot_mix_audio;
#ifdef __ANDROID__
   SetDataDirFn setDataDir = libgodot_android_set_data_dir;
#else
   SetDataDirFn setDataDir = nullptr;
#endif
};

bool LoadGodotLibrary(const std::filesystem::path&, GodotLibrary&, std::string&) { return true; }

#else

struct GodotLibrary
{
   CreateInstanceFn createInstance = nullptr;
   DestroyInstanceFn destroyInstance = nullptr;
   UseHostAudioFn useHostAudio = nullptr;
   MixAudioFn mixAudio = nullptr;
   SetDataDirFn setDataDir = nullptr;
};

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

bool LoadGodotLibrary(const std::filesystem::path& library, GodotLibrary& godot, std::string& error)
{
   void* module = OpenLibrary(library, error);
   if (!module)
      return false;
   godot.createInstance = reinterpret_cast<CreateInstanceFn>(GetSymbol(module, "libgodot_create_godot_instance"));
   godot.destroyInstance = reinterpret_cast<DestroyInstanceFn>(GetSymbol(module, "libgodot_destroy_godot_instance"));
   godot.useHostAudio = reinterpret_cast<UseHostAudioFn>(GetSymbol(module, "libgodot_use_host_audio"));
   godot.mixAudio = reinterpret_cast<MixAudioFn>(GetSymbol(module, "libgodot_mix_audio"));
   godot.setDataDir = reinterpret_cast<SetDataDirFn>(GetSymbol(module, "libgodot_android_set_data_dir"));
   return true;
}

#endif

}

// No frame cap: the plugin paces the iterations, and Godot must not sleep on its thread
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

   GodotLibrary godot;
   if (!LoadGodotLibrary(library, godot, error))
      return false;
   if (!godot.createInstance || !godot.destroyInstance)
   {
      error = "libgodot_create_godot_instance not found";
      return false;
   }
   destroyInstance = godot.destroyInstance;
   if (godot.setDataDir)
   {
      std::error_code ec;
      std::filesystem::create_directories(dataDir, ec);
      godot.setDataDir(dataDir.string().c_str());
   }
   mixAudio = nullptr;
   if (hostAudioRate > 0)
   {
      if (!godot.useHostAudio || !godot.mixAudio)
      {
         error = "libgodot has no host audio support (libgodot_use_host_audio)";
         return false;
      }
      mixAudio = godot.mixAudio;
      godot.useHostAudio(hostAudioRate);
   }

   std::vector<std::string> argStorage = args;
   std::vector<char*> argv;
   for (auto& arg : argStorage)
      argv.push_back(arg.data());
   argv.push_back(nullptr);

   instance = godot.createInstance(static_cast<int>(argStorage.size()), argv.data(), InitializeHost);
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

void SetGodotDataDir(const std::filesystem::path& dir) { dataDir = dir; }

bool IterateGodot()
{
   if (!started)
      return false;
   return CallBool(iterationBind);
}

bool IsGodotStarted() { return started; }

void DestroyGodot()
{
   {
      std::lock_guard lock(mixMutex);
      started = false;
   }
   if (instance && destroyInstance)
      destroyInstance(instance);
   instance = nullptr;
}

int MixGodotAudio(int frames, int32_t* buffer)
{
   std::lock_guard lock(mixMutex);
   return started && mixAudio ? mixAudio(frames, buffer) : 0;
}

}
