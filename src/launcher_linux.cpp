// kon-launcher: the program the Linux player opens (the counterpart of
// src/launcher.cpp). A small SDL3 window installs the game from the player's
// own PSP disc image (.iso or .cso, chosen in a file dialog or dropped on the
// window), prepares it for this PC (native_build.hpp) and starts it.
//
//   kon-launcher [--root <folder>] [image.iso ...] [ja|en] [--rebuild]
//                [--no-launch] [--quick-play]
//     --root        installation folder (default: the launcher's folder)
//     --no-launch   install and build in the terminal, without a window
//     --quick-play  skip the window and start the game (automated tests)
//     ja | en | es  start the game in that language
//   KON_GAME_EXTRA_ARGS  extra arguments for the game; implies --quick-play
//
// For launchers that read recomplauncher.json (native_prepare.hpp):
//   kon-launcher --prepare [--game=<image>]  install and build, no window
//   kon-launcher --play                      start the prepared game
//
// Language, FPS, controls and screen options live in the game's own menu (F1).
#include "kon_version.h"
#include "launcher_decisions.hpp"
#include "linux_gamepad_style.hpp"
#include "linux_ui_text.hpp"
#include "linux_window_capture.hpp"
#include "native_build.hpp"
#include "native_install.hpp"
#include "native_port_settings.hpp"
#include "native_prepare.hpp"
#include "native_process.hpp"
#include "platform/png.hpp"
#include "ui_text.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <mutex>
#include <optional>
#include <spawn.h>
#include <string>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

extern char** environ;

namespace {
namespace fs = std::filesystem;

constexpr const char* kTitle = "K-On! Houkago Live!! Recompiled";

struct Options {
    fs::path root;
    std::vector<fs::path> isos;
    std::string game_language;
    bool rebuild = false;
    bool launch = true;
    bool quick_play = false;
    bool prepare = false;
    bool play = false;
    std::optional<fs::path> prepare_image;
    std::optional<fs::path> ps3_disc;  // --ps3-disc=<image>: HD textures (native_ps3_hd.hpp)
};

fs::path executable_folder() {
    std::error_code error;
    const auto self = fs::read_symlink("/proc/self/exe", error);
    if (error) return fs::current_path();
    return self.parent_path();
}

// The interface language when the player has not chosen one: the system's.
kon::UiLanguage system_ui_language() {
    for (const char* name : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
        const char* value = std::getenv(name);
        if (value == nullptr || *value == '\0') continue;
        return std::strncmp(value, "es", 2) == 0 ? kon::UiLanguage::Spanish : kon::UiLanguage::English;
    }
    return kon::UiLanguage::English;
}

fs::path settings_file(const fs::path& root) {
    return root / "config" / "settings.ini";
}

bool installed(const fs::path& root) {
    const kon::GameBuild build{root};
    std::error_code error;
    return fs::is_regular_file(build.elf(), error) && kon::installed_content_available(root);
}

// The game the package built, or in a development tree without recomp/ the
// kon_game next to this launcher.
fs::path game_executable(const fs::path& root) {
    const kon::GameBuild build{root};
    std::error_code error;
    if (fs::is_regular_file(build.game(), error)) return build.game();
    const auto development = executable_folder() / "kon_game";
    if (!build.has_toolkit() && fs::is_regular_file(development, error)) return development;
    return build.game();
}

bool needs_build(const fs::path& root) {
    const kon::GameBuild build{root};
    return build.has_toolkit() && !build.up_to_date();
}

bool python_available() {
    kon::Command command("python3");
    command.arg("--version");
    return kon::run_command(command, fs::current_path(), {}) == 0;
}

std::string missing_python_message() {
    return kon::tr(
        "Falta Python 3, que se usa para preparar el juego. Instálalo con el gestor de paquetes de tu "
        "distribución (por ejemplo: sudo apt install python3) y vuelve a intentarlo.",
        "Python 3 is missing; it is used to prepare the game. Install it with your distribution's "
        "package manager (for example: sudo apt install python3) and try again.");
}

// Splits KON_GAME_EXTRA_ARGS at spaces, as the Windows launcher passes it.
std::vector<std::string> extra_game_arguments() {
    std::vector<std::string> out;
    const char* extra = std::getenv("KON_GAME_EXTRA_ARGS");
    if (extra == nullptr) return out;
    std::string word;
    for (const char* c = extra; *c != '\0'; ++c) {
        if (*c != ' ') {
            word += *c;
            continue;
        }
        if (!word.empty()) out.push_back(word);
        word.clear();
    }
    if (!word.empty()) out.push_back(word);
    return out;
}

// Starts the game in its own session, so it keeps running if the launcher
// closes; returns its process id, or -1 when it could not be started.
pid_t start_game(const Options& options) {
    const auto exe = game_executable(options.root);
    std::error_code error;
    if (!fs::is_regular_file(exe, error)) return -1;
    std::vector<std::string> arguments{exe.string(), "--root", options.root.string(), "--window"};
    if (!options.game_language.empty()) {
        arguments.push_back("--language");
        arguments.push_back(options.game_language);
    }
    for (auto& extra : extra_game_arguments()) arguments.push_back(std::move(extra));
    std::vector<char*> argv;
    for (auto& argument : arguments) argv.push_back(argument.data());
    argv.push_back(nullptr);

    posix_spawnattr_t attributes;
    posix_spawnattr_init(&attributes);
    posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSID);
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    const std::string folder = options.root.string();
    posix_spawn_file_actions_addchdir_np(&actions, folder.c_str());
    pid_t pid = 0;
    const int started = posix_spawn(&pid, argv[0], &actions, &attributes, argv.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    posix_spawnattr_destroy(&attributes);
    return started == 0 ? pid : -1;
}

// The report the game leaves next to itself when it stops on an error.
fs::path crash_report(const fs::path& root) {
    return root / "ultimo_fallo.txt";
}

std::optional<fs::file_time_type> modified(const fs::path& file) {
    std::error_code error;
    const auto time = fs::last_write_time(file, error);
    if (error) return std::nullopt;
    return time;
}

// --no-launch, --quick-play and automated tests: everything in the terminal.
int run_headless(const Options& options) {
    kon::GameBuild build{options.root};
    if (!installed(options.root) || !options.isos.empty()) {
        std::cout << kon::tr(
            "Instalación: solo necesitas tu ISO de K-On! Houkago Live!! (japonesa o la traducción inglesa).\n",
            "Installation: you only need your K-On! Houkago Live!! ISO (Japanese or the English translation).\n");
        if (kon::install_from_isos(options.root, options.isos)) return 1;
    }
    if (options.rebuild) {
        std::error_code error;
        fs::remove(build.cache() / "built_with.txt", error);
    }
    if (needs_build(options.root)) {
        if (!python_available()) throw std::runtime_error(missing_python_message());
        std::cout << "\n" << kon::tr(
            "Preparando el juego para tu PC. Solo pasa la primera vez y tras una actualización.\n",
            "Preparing the game for your PC. Only happens the first time and after an update.\n") << std::flush;
        const auto start = std::chrono::steady_clock::now();
        build.build();
        const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - start).count();
        std::cout << "\n" << kon::tr("Juego listo en ", "Game ready in ") << seconds << kon::tr(" s.\n", " s.\n") << std::flush;
    }
    if (!options.launch) return 0;
    if (start_game(options) < 0) throw std::runtime_error(kon::tr("No se pudo abrir el juego", "Could not open the game"));
    return 0;
}

// --play: the game takes the place of this process, so the launcher that
// started us waits for the game itself and gets its exit code.
int play_prepared_game(const Options& options) {
    if (!kon::game_prepared(options.root)) {
        std::cout << kon::not_prepared_message() << "\n" << std::flush;
        return kon::kNotPreparedExit;
    }
    const auto exe = game_executable(options.root);
    std::vector<std::string> arguments{exe.string(), "--root", options.root.string(), "--window"};
    for (auto& extra : extra_game_arguments()) arguments.push_back(std::move(extra));
    std::vector<char*> argv;
    for (auto& argument : arguments) argv.push_back(argument.data());
    argv.push_back(nullptr);
    if (chdir(options.root.c_str()) != 0) throw std::runtime_error(std::strerror(errno));
    execv(argv[0], argv.data());
    throw std::runtime_error(kon::tr("No se pudo abrir el juego", "Could not open the game"));
}

// Colours of the Windows launcher (launcher_ui.hpp).
constexpr SDL_Color kPrimary{136, 14, 79, 255};
constexpr SDL_Color kPrimaryHover{173, 20, 87, 255};
constexpr SDL_Color kBackground{255, 247, 250, 255};
constexpr SDL_Color kCard{255, 255, 255, 255};
constexpr SDL_Color kStatus{255, 228, 238, 255};
constexpr SDL_Color kBorder{232, 202, 215, 255};
constexpr SDL_Color kText{43, 43, 43, 255};
constexpr SDL_Color kMuted{102, 102, 102, 255};
constexpr SDL_Color kWhite{255, 255, 255, 255};

// Layout units: the window is 720 x 440 of them, whatever its pixel size.
constexpr float kWidth = 720;
constexpr float kHeight = 440;

class LauncherWindow {
public:
    explicit LauncherWindow(Options options) : options_(std::move(options)) {}
    ~LauncherWindow() { close(); }

    int run() {
        if (!open()) return 1;
        choose_first_screen();
        if (!options_.isos.empty()) start_work(options_.isos, false);
        while (!quit_) {
            SDL_Event event;
            const bool working = screen_ == Screen::Working;
            if (SDL_WaitEventTimeout(&event, working ? 50 : 500)) {
                handle(event);
                while (SDL_PollEvent(&event)) handle(event);
            }
            collect_work();
            collect_dialog();
            collect_game();
            if (game_running_) continue;
            draw();
        }
        return exit_code_;
    }

private:
    enum class Screen { NeedsDisc, Ready, Working, Error };
    enum class Action { Play, ChooseDisc, Retry, Language, Quit };
    struct Button {
        Action action;
        std::wstring label;
        bool primary;
        SDL_FRect rect;
    };
    // What the worker thread shares with the window.
    struct Work {
        std::mutex mutex;
        std::string phase;
        unsigned percent = 0;
        bool finished = false;
        bool failed = false;
        std::string error;
    };

    bool open() {
        if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
            std::cerr << "SDL_Init: " << SDL_GetError() << "\n";
            return false;
        }
        wake_event_ = SDL_RegisterEvents(1);
        const SDL_DisplayID display = SDL_GetPrimaryDisplay();
        float scale = SDL_GetDisplayContentScale(display);
        if (scale < 1) scale = 1;
        window_ = SDL_CreateWindow(kTitle, int(kWidth * scale), int(kHeight * scale), SDL_WINDOW_HIGH_PIXEL_DENSITY);
        if (window_ == nullptr) {
            std::cerr << "SDL_CreateWindow: " << SDL_GetError() << "\n";
            return false;
        }
        renderer_ = SDL_CreateRenderer(window_, nullptr);
        if (renderer_ == nullptr) {
            std::cerr << "SDL_CreateRenderer: " << SDL_GetError() << "\n";
            return false;
        }
        SDL_SetRenderVSync(renderer_, 1);
        set_icon();
        text_ = std::make_unique<kon::UiText>(renderer_);
        if (!text_->load(options_.root)) {
            const std::string message = kon::tr(
                "Faltan las fuentes de letra (assets/fonts). Vuelve a descomprimir el paquete completo.",
                "The fonts are missing (assets/fonts). Extract the full package again.");
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, kTitle, message.c_str(), window_);
            return false;
        }
        return true;
    }

    void close() {
        if (worker_.joinable()) worker_.join();
        if (game_waiter_.joinable()) game_waiter_.detach();
        for (auto& [id, pad] : gamepads_) SDL_CloseGamepad(pad);
        gamepads_.clear();
        text_.reset();
        if (renderer_ != nullptr) SDL_DestroyRenderer(renderer_);
        if (window_ != nullptr) SDL_DestroyWindow(window_);
        renderer_ = nullptr;
        window_ = nullptr;
        SDL_Quit();
    }

    void set_icon() {
        std::ifstream in(options_.root / "assets" / "icon.png", std::ios::binary);
        if (!in) return;
        std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        try {
            unsigned width = 0;
            unsigned height = 0;
            auto pixels = kon::platform::decode_png(bytes, width, height);
            SDL_Surface* surface = SDL_CreateSurfaceFrom(int(width), int(height), SDL_PIXELFORMAT_ARGB8888, pixels.data(), int(width * 4));
            if (surface == nullptr) return;
            SDL_SetWindowIcon(window_, surface);
            SDL_DestroySurface(surface);
        } catch (const std::exception&) {
        }
    }

    void choose_first_screen() {
        if (!installed(options_.root)) {
            screen_ = Screen::NeedsDisc;
        } else {
            show_ready();
        }
        focus_ = 0;
    }

    // Whether the game still has to be built is worked out here, once: it
    // reads and hashes files.
    void show_ready() {
        build_needed_ = needs_build(options_.root);
        screen_ = Screen::Ready;
    }

    // ---- work in the background: install from the images, then build ----

    void start_work(std::vector<fs::path> isos, bool launch_when_ready) {
        if (screen_ == Screen::Working) return;
        if (worker_.joinable()) worker_.join();
        {
            std::lock_guard lock(work_.mutex);
            work_.phase = kon::tr("Empezando...", "Starting...");
            work_.percent = 0;
            work_.finished = false;
            work_.failed = false;
            work_.error.clear();
        }
        screen_ = Screen::Working;
        launch_when_ready_ = launch_when_ready;
        last_isos_ = isos;
        const bool rebuild = options_.rebuild;
        options_.rebuild = false;
        worker_ = std::thread([this, isos = std::move(isos), rebuild] { work(isos, rebuild); });
    }

    void work(const std::vector<fs::path>& isos, bool rebuild) {
        const auto progress = [this](const std::string& phase, unsigned percent) {
            {
                std::lock_guard lock(work_.mutex);
                work_.phase = phase;
                work_.percent = percent;
            }
            wake();
        };
        std::string error;
        try {
            if (!isos.empty()) {
                if (kon::install_from_isos(options_.root, isos, progress, &error)) throw std::runtime_error(error);
            }
            kon::GameBuild build{options_.root};
            if (rebuild) {
                std::error_code ignore;
                fs::remove(build.cache() / "built_with.txt", ignore);
            }
            if (needs_build(options_.root)) {
                if (!python_available()) throw std::runtime_error(missing_python_message());
                build.build(progress);
            }
        } catch (const std::exception& e) {
            error = e.what();
            if (error.empty()) error = kon::tr("Error desconocido", "Unknown error");
        }
        {
            std::lock_guard lock(work_.mutex);
            work_.finished = true;
            work_.failed = !error.empty();
            work_.error = error;
        }
        wake();
    }

    void collect_work() {
        if (screen_ != Screen::Working) return;
        bool failed = false;
        std::string error;
        {
            std::lock_guard lock(work_.mutex);
            if (!work_.finished) return;
            failed = work_.failed;
            error = work_.error;
        }
        worker_.join();
        focus_ = 0;
        if (failed) {
            error_ = error;
            screen_ = Screen::Error;
            return;
        }
        show_ready();
        if (launch_when_ready_) play();
    }

    void wake() {
        SDL_Event event{};
        event.type = wake_event_;
        SDL_PushEvent(&event);
    }

    // ---- the file dialog (its answer may arrive on another thread) ----

    void choose_disc() {
        if (dialog_open_) return;
        dialog_open_ = true;
        filter_name_ = kon::tr("Imagen de disco de PSP (.iso, .cso)", "PSP disc image (.iso, .cso)");
        filters_[0] = SDL_DialogFileFilter{filter_name_.c_str(), "iso;cso;ISO;CSO"};
        SDL_ShowOpenFileDialog(&LauncherWindow::dialog_done, this, window_, filters_, 1, nullptr, true);
    }

    static void SDLCALL dialog_done(void* self, const char* const* files, int) {
        auto* window = static_cast<LauncherWindow*>(self);
        std::lock_guard lock(window->dialog_mutex_);
        window->dialog_answered_ = true;
        window->dialog_failed_ = files == nullptr;
        window->dialog_files_.clear();
        for (; files != nullptr && *files != nullptr; ++files) window->dialog_files_.emplace_back(*files);
        window->wake();
    }

    void collect_dialog() {
        std::vector<fs::path> files;
        bool failed = false;
        {
            std::lock_guard lock(dialog_mutex_);
            if (!dialog_answered_) return;
            dialog_answered_ = false;
            failed = dialog_failed_;
            files.swap(dialog_files_);
        }
        dialog_open_ = false;
        if (failed) {
            error_ = std::string(kon::tr(
                "No se pudo abrir el selector de archivos. Arrastra tu ISO/CSO a esta ventana, o ábrela con: ",
                "The file chooser could not be opened. Drop your ISO/CSO on this window, or open it with: "))
                + "kon-launcher <ISO>";
            screen_ = Screen::Error;
            focus_ = 0;
            return;
        }
        if (!files.empty()) start_work(std::move(files), false);
    }

    // ---- actions ----

    void play() {
        if (build_needed_) {
            start_work({}, true);
            return;
        }
        const auto report_before = modified(crash_report(options_.root));
        const pid_t pid = start_game(options_);
        if (pid < 0) {
            error_ = kon::tr("No se pudo abrir el juego. Pulsa Reintentar para prepararlo de nuevo.",
                             "Could not open the game. Press Retry to prepare it again.");
            options_.rebuild = true;
            screen_ = Screen::Error;
            focus_ = 0;
            return;
        }
        // Hidden while the game runs, back when it closes ("Exit to the
        // launcher" in the game menu), as on Windows.
        SDL_HideWindow(window_);
        game_running_ = true;
        if (game_waiter_.joinable()) game_waiter_.join();
        game_waiter_ = std::thread([this, pid, report_before] {
            int status = 0;
            while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
            }
            const bool normal = WIFEXITED(status) && kon::launcher_decisions::normal_game_exit(unsigned(WEXITSTATUS(status)));
            const auto report_after = modified(crash_report(options_.root));
            const bool new_report = report_after && report_after != report_before;
            {
                std::lock_guard lock(game_mutex_);
                game_finished_ = true;
                game_failed_ = !normal || new_report;
                game_new_report_ = new_report;
            }
            wake();
        });
    }

    void collect_game() {
        if (!game_running_) return;
        bool failed = false;
        bool new_report = false;
        {
            std::lock_guard lock(game_mutex_);
            if (!game_finished_) return;
            game_finished_ = false;
            failed = game_failed_;
            new_report = game_new_report_;
        }
        game_waiter_.join();
        game_running_ = false;
        SDL_ShowWindow(window_);
        SDL_RaiseWindow(window_);
        focus_ = 0;
        if (!failed) {
            show_ready();
            return;
        }
        error_ = kon::tr("El juego se cerró inesperadamente.", "The game closed unexpectedly.");
        if (new_report)
            error_ += kon::tr(" Se guardó un informe en ultimo_fallo.txt, en la carpeta del juego; adjúntalo si abres un issue.",
                              " A report was saved to ultimo_fallo.txt in the game folder; attach it if you open an issue.");
        screen_ = Screen::Error;
    }

    void activate(Action action) {
        switch (action) {
        case Action::Play:
            play();
            break;
        case Action::ChooseDisc:
            choose_disc();
            break;
        case Action::Retry:
            if (installed(options_.root)) {
                start_work({}, false);
            } else if (!last_isos_.empty()) {
                start_work(last_isos_, false);
            } else {
                choose_first_screen();
            }
            break;
        case Action::Language: {
            const auto next = kon::ui_language().load() == kon::UiLanguage::Spanish
                ? kon::UiLanguage::English : kon::UiLanguage::Spanish;
            kon::ui_language().store(next);
            kon::write_port_setting(settings_file(options_.root), kon::kUiLanguageKey, kon::ui_language_id(next));
            break;
        }
        case Action::Quit:
            quit_ = true;
            break;
        }
    }

    // The buttons of the current screen; the language one is always last.
    std::vector<Button> buttons() const {
        std::vector<Button> out;
        const auto add = [&out](Action action, const char* es, const char* en, bool primary) {
            out.push_back({action, kon::widen_utf8(kon::tr(es, en)), primary, {}});
        };
        switch (screen_) {
        case Screen::NeedsDisc:
            add(Action::ChooseDisc, "Elegir ISO/CSO", "Choose ISO/CSO", true);
            add(Action::Quit, "Salir", "Quit", false);
            break;
        case Screen::Ready:
            if (build_needed_) add(Action::Play, "Preparar y jugar", "Prepare and play", true);
            else add(Action::Play, "Jugar", "Play", true);
            add(Action::ChooseDisc, "Cambiar disco", "Change disc", false);
            add(Action::Quit, "Salir", "Quit", false);
            break;
        case Screen::Error:
            add(Action::Retry, "Reintentar", "Retry", true);
            add(Action::ChooseDisc, "Elegir ISO/CSO", "Choose ISO/CSO", false);
            add(Action::Quit, "Salir", "Quit", false);
            break;
        case Screen::Working:
            break;
        }
        if (screen_ != Screen::Working) {
            const bool spanish = kon::ui_language().load() == kon::UiLanguage::Spanish;
            out.push_back({Action::Language, spanish ? L"English" : L"Español", false, {}});
        }
        return out;
    }

    // ---- input ----

    void handle(const SDL_Event& event) {
        // While the game runs the hidden window takes no input: a button
        // pressed in the game must not press one here. Quitting (also by a
        // signal) still works; the game keeps running on its own.
        const bool device_change = event.type == SDL_EVENT_GAMEPAD_ADDED || event.type == SDL_EVENT_GAMEPAD_REMOVED;
        if (game_running_ && event.type == SDL_EVENT_QUIT) {
            quit_ = true;
            return;
        }
        if (game_running_ && !device_change) return;
        switch (event.type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            request_quit();
            break;
        case SDL_EVENT_KEY_DOWN:
            key(event.key.key);
            break;
        case SDL_EVENT_MOUSE_MOTION:
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            mouse(event);
            break;
        case SDL_EVENT_DROP_FILE:
            if (event.drop.data != nullptr) dropped_.emplace_back(event.drop.data);
            break;
        case SDL_EVENT_DROP_COMPLETE:
            if (!dropped_.empty() && screen_ != Screen::Working) start_work(dropped_, false);
            dropped_.clear();
            break;
        case SDL_EVENT_GAMEPAD_ADDED:
            if (SDL_Gamepad* pad = SDL_OpenGamepad(event.gdevice.which)) gamepads_[event.gdevice.which] = pad;
            break;
        case SDL_EVENT_GAMEPAD_REMOVED: {
            const auto found = gamepads_.find(event.gdevice.which);
            if (found != gamepads_.end()) {
                SDL_CloseGamepad(found->second);
                gamepads_.erase(found);
            }
            break;
        }
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
            gamepad_button(event.gbutton);
            break;
        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
            gamepad_axis(event.gaxis);
            break;
        default:
            break;
        }
    }

    // Closing while the game is being prepared stops the launcher at once;
    // the next start resumes from what was finished.
    void request_quit() {
        if (screen_ != Screen::Working) {
            quit_ = true;
            return;
        }
        SDL_Quit();
        std::_Exit(1);
    }

    void move_focus(int step) {
        const int count = int(buttons().size());
        if (count == 0) return;
        focus_ = (focus_ + step + count) % count;
    }

    void activate_focused() {
        const auto list = buttons();
        if (focus_ >= 0 && focus_ < int(list.size())) activate(list[std::size_t(focus_)].action);
    }

    void key(SDL_Keycode code) {
        switch (code) {
        case SDLK_LEFT:
        case SDLK_UP:
            move_focus(-1);
            break;
        case SDLK_RIGHT:
        case SDLK_DOWN:
        case SDLK_TAB:
            move_focus(1);
            break;
        case SDLK_RETURN:
        case SDLK_KP_ENTER:
        case SDLK_SPACE:
            activate_focused();
            break;
        case SDLK_ESCAPE:
            request_quit();
            break;
        default:
            break;
        }
    }

    void mouse(const SDL_Event& original) {
        SDL_Event event = original;
        SDL_ConvertEventToRenderCoordinates(renderer_, &event);
        const float x = event.type == SDL_EVENT_MOUSE_MOTION ? event.motion.x : event.button.x;
        const float y = event.type == SDL_EVENT_MOUSE_MOTION ? event.motion.y : event.button.y;
        const auto list = layout_buttons();
        for (std::size_t i = 0; i < list.size(); ++i) {
            const auto& r = list[i].rect;
            if (x < r.x || y < r.y || x >= r.x + r.w || y >= r.y + r.h) continue;
            focus_ = int(i);
            if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT) activate(list[i].action);
            return;
        }
    }

    // The confirm button is Circle: A (bottom) on Xbox-style pads, the right
    // one on PlayStation and Nintendo pads, as in the game.
    void gamepad_button(const SDL_GamepadButtonEvent& event) {
        SDL_Gamepad* pad = SDL_GetGamepadFromID(event.which);
        const bool xbox = pad == nullptr || kon::sdl_gamepad_style(pad) == kon::InputStyle::Xbox;
        const auto accept = xbox ? SDL_GAMEPAD_BUTTON_SOUTH : SDL_GAMEPAD_BUTTON_EAST;
        switch (event.button) {
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
        case SDL_GAMEPAD_BUTTON_DPAD_UP:
            move_focus(-1);
            break;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
            move_focus(1);
            break;
        case SDL_GAMEPAD_BUTTON_START:
            activate_focused();
            break;
        default:
            if (event.button == accept) activate_focused();
            break;
        }
    }

    // The left stick moves the focus once each time it leaves the centre.
    void gamepad_axis(const SDL_GamepadAxisEvent& event) {
        if (event.axis != SDL_GAMEPAD_AXIS_LEFTX && event.axis != SDL_GAMEPAD_AXIS_LEFTY) return;
        constexpr int threshold = 16000;
        const int direction = event.value > threshold ? 1 : (event.value < -threshold ? -1 : 0);
        int& held = stick_[event.axis == SDL_GAMEPAD_AXIS_LEFTX ? 0 : 1];
        if (direction != 0 && held == 0) move_focus(direction);
        held = direction;
    }

    // ---- drawing (layout in units; see kWidth) ----

    float unit() const {
        int width = 0;
        int height = 0;
        SDL_GetCurrentRenderOutputSize(renderer_, &width, &height);
        return std::max(0.5f, float(width) / kWidth);
    }

    void fill(const SDL_FRect& r, SDL_Color c) {
        SDL_SetRenderDrawColor(renderer_, c.r, c.g, c.b, c.a);
        SDL_RenderFillRect(renderer_, &r);
    }

    void outline(const SDL_FRect& r, SDL_Color c, float thickness) {
        fill({r.x, r.y, r.w, thickness}, c);
        fill({r.x, r.y + r.h - thickness, r.w, thickness}, c);
        fill({r.x, r.y, thickness, r.h}, c);
        fill({r.x + r.w - thickness, r.y, thickness, r.h}, c);
    }

    int px(float units) const { return std::max(8, int(units * unit() + 0.5f)); }

    // Buttons placed in pixels: the screen's at the bottom right, the
    // language one at the top right.
    std::vector<Button> layout_buttons() {
        auto list = buttons();
        const float u = unit();
        const int size = px(15);
        float right = (kWidth - 28) * u;
        const float height = 40 * u;
        const float top = (kHeight - 28) * u - height;
        for (std::size_t n = list.size(); n-- > 0;) {
            auto& button = list[n];
            const float width = std::max(110 * u, text_->width(button.label, size, true) + 36 * u);
            if (button.action == Action::Language) {
                const float small = std::max(80 * u, text_->width(button.label, px(12)) + 24 * u);
                button.rect = {(kWidth - 20) * u - small, 18 * u, small, 30 * u};
                continue;
            }
            button.rect = {right - width, top, width, height};
            right -= width + 12 * u;
        }
        return list;
    }

    void draw_text_block(const std::string& text, float x, float y, float limit, int size, SDL_Color color, bool bold = false) {
        const auto lines = text_->wrap(kon::widen_utf8(text), size, limit, bold);
        for (const auto& line : lines) {
            text_->draw(line, x, y, size, color, bold);
            y += float(text_->line_height(size));
        }
    }

    std::string heading() const {
        switch (screen_) {
        case Screen::NeedsDisc:
            return kon::tr("Instala el juego desde tu disco", "Install the game from your disc");
        case Screen::Ready:
            if (build_needed_) return kon::tr("Disco instalado", "Disc installed");
            return kon::tr("Juego listo", "Game ready");
        case Screen::Working:
            return kon::tr("Preparando...", "Preparing...");
        case Screen::Error:
            return kon::tr("Algo ha fallado", "Something went wrong");
        }
        return {};
    }

    std::string body() const {
        switch (screen_) {
        case Screen::NeedsDisc:
            return kon::tr(
                "Elige la imagen de tu disco de PSP de K-On! Houkago Live!! (ULJM05709, japonesa o con la "
                "traducción inglesa), en formato .iso o .cso. También puedes arrastrarla a esta ventana.\n\n"
                "El juego no se descarga de internet: necesitas tu propia copia.",
                "Choose the image of your K-On! Houkago Live!! PSP disc (ULJM05709, Japanese or with the "
                "English translation), as .iso or .cso. You can also drop it on this window.\n\n"
                "The game is not downloaded from the internet: you need your own copy.");
        case Screen::Ready:
            if (build_needed_)
                return kon::tr(
                    "La primera vez se prepara el juego para tu PC: tarda unos minutos y solo se repite tras "
                    "una actualización.",
                    "The first time, the game is prepared for your PC: it takes a few minutes and only happens "
                    "again after an update.");
            return kon::tr(
                "Dentro del juego, F1 (o START + SELECT durante un segundo en el mando) abre el menú: idioma de "
                "la interfaz y del juego, FPS y controles. F11 cambia a pantalla completa.",
                "In the game, F1 (or holding START + SELECT for a second on a controller) opens the menu: "
                "interface and game language, FPS and controls. F11 toggles full screen.");
        case Screen::Error:
            return error_;
        case Screen::Working:
            break;
        }
        return {};
    }

    void draw() {
        const float u = unit();
        fill({0, 0, kWidth * u, kHeight * u}, kBackground);
        text_->draw(kon::widen_utf8(kTitle), 28 * u, 22 * u, px(22), kPrimary, true);
        text_->draw(kon::widen_utf8(std::string("v") + KON_VERSION_STRING + " · Linux"), 28 * u, 54 * u, px(12), kMuted);

        const SDL_FRect card{28 * u, 86 * u, (kWidth - 56) * u, 240 * u};
        fill(card, kCard);
        outline(card, kBorder, std::max(1.0f, u));
        const float inner_x = card.x + 22 * u;
        const float inner_w = card.w - 44 * u;
        text_->draw(kon::widen_utf8(heading()), inner_x, card.y + 18 * u, px(17), kText, true);

        if (screen_ == Screen::Working) {
            std::string phase;
            unsigned percent = 0;
            {
                std::lock_guard lock(work_.mutex);
                phase = work_.phase;
                percent = std::min(100u, work_.percent);
            }
            draw_text_block(phase, inner_x, card.y + 58 * u, inner_w, px(14), kText);
            const SDL_FRect bar{inner_x, card.y + 150 * u, inner_w, 22 * u};
            fill(bar, kStatus);
            fill({bar.x, bar.y, bar.w * float(percent) / 100.0f, bar.h}, kPrimary);
            outline(bar, kBorder, std::max(1.0f, u));
            text_->draw(kon::widen_utf8(std::to_string(percent) + " %"), inner_x, bar.y + 32 * u, px(13), kMuted);
            draw_text_block(kon::tr("Puedes seguir usando el PC mientras tanto.", "You can keep using the PC meanwhile."),
                            inner_x, card.y + 200 * u, inner_w, px(12), kMuted);
        } else {
            draw_text_block(body(), inner_x, card.y + 58 * u, inner_w, px(14), kText);
        }

        const auto list = layout_buttons();
        if (focus_ >= int(list.size())) focus_ = 0;
        for (std::size_t i = 0; i < list.size(); ++i) {
            const auto& button = list[i];
            const bool focused = int(i) == focus_;
            const bool language = button.action == Action::Language;
            const int size = language ? px(12) : px(15);
            if (button.primary) {
                fill(button.rect, focused ? kPrimaryHover : kPrimary);
            } else {
                fill(button.rect, kCard);
                outline(button.rect, focused ? kPrimary : kBorder, std::max(1.0f, (focused ? 2 : 1) * u));
            }
            if (focused && button.primary) outline(button.rect, kText, std::max(1.0f, 2 * u));
            const SDL_Color color = button.primary ? kWhite : kPrimary;
            const float width = text_->width(button.label, size, !language);
            const float x = button.rect.x + (button.rect.w - width) / 2;
            const float y = button.rect.y + (button.rect.h - float(text_->line_height(size))) / 2;
            text_->draw(button.label, x, y, size, color, !language);
        }
        kon::capture_window_if_asked(renderer_);
        SDL_RenderPresent(renderer_);
    }

    Options options_;
    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    std::unique_ptr<kon::UiText> text_;
    Uint32 wake_event_ = 0;
    Screen screen_ = Screen::NeedsDisc;
    bool build_needed_ = false;
    int focus_ = 0;
    bool quit_ = false;
    int exit_code_ = 0;
    std::string error_;
    std::vector<fs::path> dropped_;
    std::vector<fs::path> last_isos_;
    std::map<SDL_JoystickID, SDL_Gamepad*> gamepads_;
    int stick_[2] = {0, 0};

    Work work_;
    std::thread worker_;
    bool launch_when_ready_ = false;

    // The game started from the window, waited for by game_waiter_.
    std::thread game_waiter_;
    std::mutex game_mutex_;
    bool game_running_ = false;
    bool game_finished_ = false;
    bool game_failed_ = false;
    bool game_new_report_ = false;

    std::mutex dialog_mutex_;
    bool dialog_open_ = false;
    bool dialog_answered_ = false;
    bool dialog_failed_ = false;
    std::vector<fs::path> dialog_files_;
    std::string filter_name_;
    SDL_DialogFileFilter filters_[1]{};
};

Options parse_options(int argc, char** argv) {
    Options options;
    options.root = executable_folder();
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--root" && i + 1 < argc) {
            options.root = fs::absolute(argv[++i]);
        } else if (a == "--rebuild") {
            options.rebuild = true;
        } else if (a == "--no-launch") {
            options.launch = false;
        } else if (a == "--quick-play") {
            options.quick_play = true;
        } else if (a == "--prepare") {
            options.prepare = true;
        } else if (a == "--play") {
            options.play = true;
        } else if (a.rfind("--game=", 0) == 0) {
            options.prepare_image = fs::absolute(a.substr(7));
        } else if (a == "--game" && i + 1 < argc) {
            options.prepare_image = fs::absolute(argv[++i]);
        } else if (a.rfind("--ps3-disc=", 0) == 0) {
            options.ps3_disc = fs::absolute(a.substr(11));
        } else if (a == "ja" || a == "en" || a == "es") {
            options.game_language = a;
        } else {
            std::error_code error;
            if (fs::is_regular_file(a, error)) options.isos.push_back(fs::absolute(a));
        }
    }
    if (std::getenv("KON_GAME_EXTRA_ARGS") != nullptr) options.quick_play = true;
    return options;
}
} // namespace

int main(int argc, char** argv) {
    const Options options = parse_options(argc, argv);
    std::optional<kon::UiLanguage> saved;
    if (const auto value = kon::read_port_setting(settings_file(options.root), kon::kUiLanguageKey))
        saved = kon::parse_ui_language(*value);
    kon::ui_language().store(saved.value_or(system_ui_language()));

    if (options.prepare) {
        const auto missing_tools = [] { return python_available() ? std::string() : missing_python_message(); };
        return kon::prepare_game(options.root, options.prepare_image, options.ps3_disc, missing_tools);
    }
    const bool headless = !options.launch || options.quick_play;
    // Under RecompLauncher errors go to its log, not to a window of ours.
    const bool error_window = !headless && !kon::started_by_recomplauncher();
    try {
        if (options.play) return play_prepared_game(options);
        if (headless) return run_headless(options);
        LauncherWindow window(options);
        return window.run();
    } catch (const std::exception& e) {
        std::cerr << "\nERROR: " << e.what() << "\n";
        if (error_window) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, kTitle, e.what(), nullptr);
        return 1;
    }
}
