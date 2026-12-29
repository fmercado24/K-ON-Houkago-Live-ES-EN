#pragma once
// What the game and its launchers share for launchers that read
// recomplauncher.json (RecompLauncher and others; docs/RECOMPLAUNCHER.md).
#include <cstdlib>
#include <string_view>

namespace kon {

// The launcher that started us installs and updates the game itself, so no
// update is checked for or installed by ours.
inline bool started_by_recomplauncher() {
    const char* value = std::getenv("RECOMPLAUNCHER");
    return value != nullptr && std::string_view(value) == "1";
}

// `launcher --play` when the game is not prepared for this version
// (recomplauncher.json explains it to the player in exit_codes).
inline constexpr int kNotPreparedExit = 20;

// Set by `launcher --play` on Windows: to change its language the game asks
// the launcher to start it again (kGameRestartExit) instead of starting a
// copy of itself, so the launcher that is waiting for the game keeps waiting.
inline constexpr const char* kLauncherRestartsEnv = "KON_LAUNCHER_RESTARTS";
inline constexpr int kGameRestartExit = 75;

inline bool launcher_restarts_game() {
    const char* value = std::getenv(kLauncherRestartsEnv);
    return value != nullptr && std::string_view(value) == "1";
}

}  // namespace kon
