#pragma once
// HD textures from the player's PS3 disc of K-On! Houkago Live!! HD Ver.
//
// The launchers take the PS3 disc like the PSP one (Add ISO, a dropped file,
// or --ps3-disc=<image> with --prepare): install_ps3_disc (native_install.hpp)
// runs tools/kon-ps3-extract, which copies the HD Ver.'s std.cpk to
// analysis/extracted/ps3/std.cpk. When the game is
// prepared, tools/kon_ps3_hd.py pairs its textures with those of the Japanese
// PSP disc and writes assets/ps3_hd/textures/<hash>.uvr (GameBuild, in
// native_build.hpp). The game loads that folder as enlarged replacements
// (native_mods.hpp) unless settings.ini says hd_textures=0; they show at an
// internal resolution above 1x, with the Vulkan renderer.
#include "native_port_settings.hpp"
#include <filesystem>
#include <optional>
#include <string>

namespace kon {

inline constexpr const char* kPs3HdKey = "hd_textures";
#ifdef _WIN32
inline constexpr const char* kPs3ExtractProgram = "kon-ps3-extract.exe";
#else
inline constexpr const char* kPs3ExtractProgram = "kon-ps3-extract";
#endif

inline std::filesystem::path ps3_hd_folder(const std::filesystem::path& root) {
    return root / "assets" / "ps3_hd";
}

// The HD Ver.'s std.cpk as the launcher keeps it, to build the textures
// again when the tools change.
inline std::filesystem::path ps3_std_cpk(const std::filesystem::path& root) {
    return root / "analysis" / "extracted" / "ps3" / "std.cpk";
}

// Complete: tools/kon_ps3_hd.py writes ps3_hd.json last.
inline bool ps3_hd_installed(const std::filesystem::path& root) {
    std::error_code error;
    return std::filesystem::is_regular_file(ps3_hd_folder(root) / "ps3_hd.json", error);
}

inline bool ps3_hd_enabled(const std::filesystem::path& root, const std::filesystem::path& settings) {
    return ps3_hd_installed(root) && read_port_setting(settings, kPs3HdKey).value_or("1") != "0";
}

}  // namespace kon
