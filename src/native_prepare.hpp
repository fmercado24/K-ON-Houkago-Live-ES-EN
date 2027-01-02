#pragma once
// Setup and play for launchers that read recomplauncher.json (RecompLauncher
// and others; docs/RECOMPLAUNCHER.md). Both launchers (src/launcher.cpp and
// src/launcher_linux.cpp) take the same options:
//
//   --prepare [--game=<image>] [--ps3-disc=<image>]  install the disc (when
//       given) and build the game with no window, printing "progress <0-1>
//       <text>" lines. Without --game it rebuilds from the disc files
//       installed before. --ps3-disc takes the PS3 disc of the HD Ver. for
//       its HD textures (native_ps3_hd.hpp), an optional add-on.
//   --play  start the built game straight away and return its exit code.
//
// Without these options nothing changes: the launcher opens as always.
#include "native_build.hpp"
#include "native_install.hpp"
#include "native_iso_reader.hpp"
#include "recomplauncher.hpp"
#include "ui_text.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <functional>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

namespace kon {

// Written by --prepare when everything is ready (prepare.done in
// recomplauncher.json): removed first, so a cut-off run never looks finished.
inline std::filesystem::path prepared_marker(const GameBuild& build) {
    return build.cache() / "prepared.txt";
}

inline bool disc_installed(const std::filesystem::path& root) {
    const GameBuild build{root};
    std::error_code error;
    return std::filesystem::is_regular_file(build.elf(), error) && installed_content_available(root);
}

// Installed and built for this package: --play can start the game.
inline bool game_prepared(const std::filesystem::path& root) {
    const GameBuild build{root};
    std::error_code error;
    if (!disc_installed(root)) return false;
    if (build.has_toolkit()) return build.up_to_date();
    return std::filesystem::is_regular_file(build.game(), error);
}

inline std::string not_prepared_message() {
    return tr("El juego no está preparado para esta versión. Vuelve a prepararlo desde el lanzador.",
              "The game is not prepared for this version. Set it up again from the launcher.");
}

// --game=<path> or --game <path>; empty when absent.
inline std::optional<std::filesystem::path> game_option(std::string_view argument, std::string_view next, bool& used_next) {
    used_next = false;
    constexpr std::string_view joined = "--game=";
    if (argument.substr(0, joined.size()) == joined) return std::filesystem::path(std::string(argument.substr(joined.size())));
    if (argument == "--game" && !next.empty()) {
        used_next = true;
        return std::filesystem::path(std::string(next));
    }
    return std::nullopt;
}

// The setup step's "progress <0-1> <text>" lines. The bar never moves back
// (the build reports its language packs after assembling the game at 95 %)
// and the same line is not printed twice.
class PrepareProgress {
public:
    void report(double fraction, const std::string& text) {
        fraction = std::max(std::clamp(fraction, 0.0, 1.0), shown_);
        char number[16];
        std::snprintf(number, sizeof number, "%.3f", fraction);
        const std::string line = std::string("progress ") + number + ' ' + text;
        if (line == last_) return;
        shown_ = fraction;
        last_ = line;
        std::cout << line << '\n' << std::flush;
    }

private:
    double shown_ = 0;
    std::string last_;
};

inline std::string first_line(std::string_view text) {
    return std::string(text.substr(0, text.find('\n')));
}

// The setup step. Returns the exit code: 0 when the game is ready. A wrong
// image is answered with "wrong-input game <reason>" (or "wrong-input ps3");
// any other failure ends with its reason as the last line, which is what the
// player reads first. A PS3 disc that cannot be copied for another reason
// does not stop the setup: the game is prepared without HD textures.
// missing_tools returns what the build needs and this PC lacks, if anything.
inline int prepare_game(const std::filesystem::path& root,
                        const std::optional<std::filesystem::path>& game,
                        const std::optional<std::filesystem::path>& ps3_disc = {},
                        const std::function<std::string()>& missing_tools = {}) {
    GameBuild build{root};
    PrepareProgress progress;
    std::error_code ignore;
    std::filesystem::remove(prepared_marker(build), ignore);
    try {
        if (game) {
            try {
                DiscImage image(*game);
                image.inspect();
            } catch (const std::exception& e) {
                std::cout << "wrong-input game " << first_line(e.what()) << '\n' << std::flush;
                return 3;
            }
            progress.report(0, tr("Instalando el disco...", "Installing the disc..."));
            const auto install_progress = [&progress](const std::string& phase, unsigned percent) {
                progress.report(0.3 * std::min(percent, 100u) / 100.0, phase);
            };
            std::string error;
            if (install_from_isos(root, {*game}, install_progress, &error)) throw std::runtime_error(error);
        } else if (!disc_installed(root)) {
            std::cout << tr("Falta el disco instalado: elige tu ISO/CSO de K-On! Houkago Live!! (ULJM05709).",
                            "The installed disc is missing: choose your K-On! Houkago Live!! ISO/CSO (ULJM05709).")
                      << '\n' << std::flush;
            return 4;
        }
        if (ps3_disc) {
            progress.report(0.3, tr("Copiando el disco de PS3 (texturas HD)...", "Copying the PS3 disc (HD textures)..."));
            bool wrong = !is_ps3_hd_disc(*ps3_disc);
            std::string problem;
            if (!wrong) problem = install_ps3_disc(root, *ps3_disc, &wrong);
            if (wrong) {
                std::cout << "wrong-input ps3 "
                          << tr("Esta imagen no es el disco de PS3 de K-On! Houkago Live!! HD Ver.",
                                "This image is not the PS3 disc of K-On! Houkago Live!! HD Ver.")
                          << '\n' << std::flush;
                return 3;
            }
            if (!problem.empty()) std::cout << first_line(problem) << '\n' << std::flush;
        }
        if (!build.has_toolkit()) {
            throw std::runtime_error(tr("Falta la carpeta recomp junto al juego (vuelve a descomprimir el paquete)",
                                        "The recomp folder is missing next to the game (extract the package again)"));
        }
        if (build.up_to_date()) {
            write_text(prepared_marker(build), build.kit_id());
            std::cout << "progress 1 Already built\n" << std::flush;
            return 0;
        }
        if (missing_tools) {
            const auto problem = missing_tools();
            if (!problem.empty()) throw std::runtime_error(problem);
        }
        const auto build_progress = [&progress](const std::string& phase, unsigned percent) {
            progress.report(0.3 + 0.7 * std::min(percent, 100u) / 100.0, phase);
        };
        build.build(build_progress);
        write_text(prepared_marker(build), build.kit_id());
        progress.report(1, tr("Juego preparado.", "Game prepared."));
        return 0;
    } catch (const std::exception& e) {
        std::cout << e.what() << '\n' << std::flush;
        return 1;
    }
}

}  // namespace kon
