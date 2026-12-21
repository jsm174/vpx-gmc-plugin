// license:GPLv3+
#pragma once

#include "plugins/ControllerPlugin.h"
#include "plugins/LoggingPlugin.h"
#include "plugins/MsgPlugin.h"
#include "plugins/ScriptablePlugin.h"
#include "plugins/VPXPlugin.h"

#include <cstdint>
#include <filesystem>
#include <format>
#include <string>

using namespace std::string_literals;

namespace GMC {

LPI_USE_CPP();

extern const MsgPluginAPI* msgApi;
extern VPXPluginAPI* vpxApi;
extern ScriptablePluginAPI* scriptApi;
extern uint32_t endpointId;

constexpr double kQueued = 0.0001;

std::filesystem::path PluginDirectory();
std::filesystem::path AssetsDirectory();
std::filesystem::path TableDirectory();
void PinModule();

void LaunchPack(const std::filesystem::path& pack);
bool LaunchProject(const std::filesystem::path& project, std::string& error);

void RegisterDisplays();
void UnregisterDisplays();
bool AddDisplay(const std::string& name, int width, int height, int id, bool isDmd, std::string& error);
void ClearDisplays();
void BlankDisplays();
void OnFrame(const std::string& name, const uint8_t* data, size_t size);

void RegisterAudio();
void UnregisterAudio();
int AudioOutputRate();
void StartAudioPump(int rate);
void StopAudioPump();

void RegisterScriptClasses();
void UnregisterScriptClasses();
void DisconnectControllers();
void CloseMediaController();
void LoadBcpScript();
void UnloadBcpScript();
void FlushGodotLog();

}

#define LOGD GMC::LPI_LOGD_CPP
#define LOGI GMC::LPI_LOGI_CPP
#define LOGW GMC::LPI_LOGW_CPP
#define LOGE GMC::LPI_LOGE_CPP
