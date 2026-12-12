// license:GPLv3+
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace GMC {

std::vector<std::string> LaunchArgs(const std::filesystem::path& library, const std::filesystem::path& target, bool isProject);
bool StartGodot(const std::filesystem::path& library, const std::vector<std::string>& args, int hostAudioRate, std::string& error);
bool IterateGodot();
bool IsGodotStarted();
void DestroyGodot();
int MixGodotAudio(int frames, int32_t* buffer);

}
