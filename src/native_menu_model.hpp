#pragma once
#include "native_controls_file.hpp"
#include "native_game_menu.hpp"
#include "native_port_settings.hpp"
#include "native_rhythm_delay.hpp"
#include "native_stats.hpp"
#include "native_video_settings.hpp"
#include "ui_text.hpp"
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>
// In-game menu (F1 or START + SELECT): its pages, rows and what each row does,
// without any drawing. Each platform draws it over the picture and feeds it
// keys from its presentation thread (native_menu_windows.hpp with GDI,
// native_menu_linux.hpp with SDL3), also while the game is stopped.
namespace kon {
class GameMenuModel {
public:
    enum class Page { Closed, Main, Statistics, Controls, Advanced, Restart, Exit, Countdown };
    struct Hooks {
        std::function<void(const std::string&, const std::string&)> save; // one key of settings.ini
        std::function<void()> online, report, exit, changed;
        std::function<bool()> fullscreen;
        std::function<void(bool)> set_fullscreen;
        std::function<bool()> auto_video;
        std::function<void(bool)> set_auto_video;
        std::atomic<bool>* show_fps = nullptr;
        std::atomic<int>*position = nullptr, *size = nullptr, *style = nullptr;
        // Game languages installed (ids of ContentMount), the one running and
        // the one saved for the next start; changing it needs a restart.
        std::vector<std::string> game_languages;
        std::string running_language, saved_language;
        // One key of settings.ini as saved now (nullptr: the start values).
        std::function<std::optional<std::string>(const std::string&)> read;
        // Stops the game and starts it again (nullptr: not offered).
        std::function<void()> restart;
        // config/controls.ini, edited on the Controls page (empty: that page
        // only lists the default keys); controls_saved reloads the bindings.
        std::filesystem::path controls_file;
        std::function<void()> controls_saved;
        // Names of the graphics cards, asked when the Advanced page opens.
        std::function<std::vector<std::string>()> list_gpus;
    };
    enum Key { Up, Down, Left, Right, Accept, Back };
    Hooks hooks;

    bool visible() const { return page_ != Page::Closed; }
    Page page() const { return page_; }
    void open() {
        if (visible()) return;
        auto& m = GameMenu::instance();
        fps_ = m.fps.load(); scale_ = m.scale.load();
        in_song_ = m.in_song.load(); network_ = m.network.load();
        row_ = main_row_ = 0; page_ = Page::Main;
        game_language_ = hooks.saved_language.empty() ? hooks.running_language : hooks.saved_language;
        load_settings();
        m.set_open(true);
        changed();
    }
    // Return to the game: at once, or after 3-2-1 when a song was stopped.
    void resume(std::uint64_t now_ms) {
        if (page_ == Page::Closed) return;
        if (in_song_ && GameMenu::instance().paused.load()) { page_ = Page::Countdown; countdown_end_ = now_ms + 3000; shown_second_ = 0; changed(); }
        else close();
    }
    void close() { page_ = Page::Closed; GameMenu::instance().set_open(false); changed(); }
    // Presentation thread, while visible. Returns true when the picture changed.
    bool tick(std::uint64_t now_ms) {
        if (page_ != Page::Countdown) return false;
        if (now_ms >= countdown_end_) { close(); return true; }
        const auto second = unsigned((countdown_end_ - now_ms + 999) / 1000);
        if (second == shown_second_) return false;
        shown_second_ = second; changed(); return true;
    }
    void key(Key k, std::uint64_t now_ms) {
        if (page_ == Page::Closed) return;
        if (page_ == Page::Countdown) { if (k == Back) { page_ = Page::Main; row_ = 0; changed(); } return; }
        if (capturing()) { // waiting for a key: a controller can only cancel
            if (k == Back) capture_ = -1;
            changed();
            return;
        }
        const int count = int(rows().size());
        switch (k) {
        case Up: row_ = (row_ + count - 1) % count; break;
        case Down: row_ = (row_ + 1) % count; break;
        case Left: activate(row_, -1, now_ms); break;
        case Right: activate(row_, 1, now_ms); break;
        case Accept: activate(row_, 0, now_ms); break;
        case Back: if (page_ == Page::Main) resume(now_ms); else go(Page::Main); break;
        }
        changed();
    }
    // Controls page, keyboard row accepted: the window hands the next key
    // pressed here (a Windows virtual-key code; Esc keeps the old key).
    bool capturing() const { return page_ == Page::Controls && capture_ >= 0; }
    void capture_key(unsigned code) {
        if (!capturing()) return;
        if (code == 27) {
            capture_ = -1;
            changed();
            return;
        }
        const auto name = controls_file::key_name(code);
        if (name.empty()) return; // a key the port cannot bind: keep waiting
        controls_.bindings[0][std::size_t(capture_)] = name;
        capture_ = -1;
        save_controls();
        changed();
    }
    // Text size for a panel of this height: the usual one when the page fits,
    // smaller for long pages so every row keeps its spacing.
    int text_size(int panel_height, int message_lines) const {
        const int tenths = 50 + message_lines * 10 + int(rows().size()) * 15;
        return std::min(panel_height / 19, panel_height * 10 / std::max(1, tenths));
    }
    // Lines the message takes with about this many characters per line.
    int message_lines(int chars_per_line) const {
        const auto note = message();
        if (note.empty()) return 0;
        const std::size_t width = std::size_t(std::max(8, chars_per_line));
        int lines = 0;
        std::size_t begin = 0;
        while (begin <= note.size()) {
            const auto end = std::min(note.find(L'\n', begin), note.size());
            lines += int((end - begin + width - 1) / width) + (end == begin ? 1 : 0);
            begin = end + 1;
        }
        return lines;
    }
protected:
    enum class Item { Resume, AutoVideo, Fps, NoteTiming, Scale, Screen, UiLanguage, GameLanguage, RestartNow, Stats, Controls, Advanced, Online, Report, Exit,
                      StatSwitch, Position, Size, Style, Renderer, Gpu, AudioBlock, HdTextures, Discord, Updates, Device, Binding, ResetControls, Back, ConfirmExit, ConfirmRestart };
    struct Row { Item item; std::wstring label, value; unsigned stat = 0; }; // stat: statistic, or PSP button of a binding
    Page page_ = Page::Closed;
    int row_ = 0, main_row_ = 0; // main_row_: where the main page was left
    unsigned fps_ = 30, scale_ = 1, shown_second_ = 0;
    std::string game_language_; // chosen in this menu (or saved before)
    bool in_song_ = false, network_ = false;
    std::uint64_t countdown_end_ = 0;
    // Settings that apply at start: as the game started, and as saved now.
    StartSettings start_;
    std::string renderer_ = "auto", gpu_ = "auto", audio_ = "23";
    bool discord_ = true, updates_ = true, hd_textures_ = true;
    std::vector<std::string> gpus_; // graphics cards by name (hooks.list_gpus)
    bool gpus_listed_ = false;
    // Controls page: the file being edited, the device shown and the button
    // waiting for a key (-1: none).
    controls_file::ControlsState controls_;
    std::size_t device_ = 0;
    int capture_ = -1;
    bool controls_error_ = false;

    std::string saved(const char* key, const std::string& fallback) const {
        if (hooks.read) {
            const auto value = hooks.read(key);
            if (value && !value->empty()) return *value;
        }
        return fallback;
    }
    void load_settings() {
        start_ = GameMenu::instance().start();
        start_.renderer = start_.renderer == "cpu" ? "cpu" : "auto";
        renderer_ = saved("renderer", start_.renderer) == "cpu" ? "cpu" : "auto";
        gpu_ = saved("gpu_adapter", start_.gpu_adapter);
        audio_ = audio_block_setting(saved("audio_block_ms", start_.audio_block_ms));
        discord_ = saved("discord", start_.discord ? "1" : "0") != "0";
        updates_ = saved("updates", "1") != "0";
        hd_textures_ = saved("hd_textures", start_.hd_textures ? "1" : "0") != "0";
        controls_ = {};
        if (!hooks.controls_file.empty()) controls_.load(hooks.controls_file);
        device_ = 0;
        capture_ = -1;
        controls_error_ = false;
    }
    bool language_pending() const { return !game_language_.empty() && game_language_ != hooks.running_language; }
    bool restart_pending() const {
        return language_pending() || renderer_ != start_.renderer || gpu_ != start_.gpu_adapter
            || audio_ != start_.audio_block_ms || discord_ != start_.discord
            || (start_.ps3_hd_installed && hd_textures_ != start_.hd_textures);
    }
    void save_controls() {
        controls_error_ = !controls_.save(hooks.controls_file);
        if (!controls_error_ && hooks.controls_saved) hooks.controls_saved();
    }

    void changed() { if (hooks.changed) hooks.changed(); }
    void go(Page p) {
        if (page_ == Page::Main) main_row_ = row_;
        page_ = p; row_ = p == Page::Main ? main_row_ : 0;
    }
    const wchar_t* title() const {
        switch (page_) {
        case Page::Statistics: return tr(L"Estadísticas en pantalla", L"On-screen statistics");
        case Page::Controls: return tr(L"Controles", L"Controls");
        case Page::Advanced: return tr(L"Ajustes avanzados", L"Advanced settings");
        case Page::Restart: return tr(L"¿Reiniciar el juego?", L"Restart the game?");
        case Page::Exit: return tr(L"¿Salir al lanzador?", L"Exit to the launcher?");
        default: return tr(L"Menú", L"Menu");
        }
    }
    std::wstring message() const {
        if (page_ == Page::Exit || page_ == Page::Restart) return tr(L"Se perderá lo que no hayas guardado en el juego.", L"Anything you have not saved in the game will be lost.");
        if (page_ == Page::Main && network_) return tr(L"Partida en red: el juego sigue en marcha mientras el menú está abierto.", L"Network play: the game keeps running while this menu is open.");
        if (page_ == Page::Main && language_pending()) {
            if (hooks.restart) return tr(L"El idioma del juego cambiará al reiniciar: elige «Reiniciar para aplicar los cambios».", L"The game language changes when the game restarts: choose \"Restart to apply the changes\".");
            return tr(L"El idioma del juego cambiará la próxima vez que empiece: sal al lanzador y pulsa Jugar.", L"The game language changes the next time it starts: exit to the launcher and press Play.");
        }
        if (page_ == Page::Advanced) return tr(L"Se guardan al momento y se aplican al reiniciar el juego.", L"They are saved at once and apply when the game restarts.");
        if (page_ == Page::Controls) return hooks.controls_file.empty() ? controls_text() : binding_text();
        return {};
    }
    // Controls page with controls.ini: shortcuts, then how to change a button.
    std::wstring binding_text() const {
        if (capturing()) {
            return tr(L"Pulsa la tecla nueva para ", L"Press the new key for ") + std::wstring(controls_file::action_label(std::size_t(capture_)))
                + tr(L". Esc deja la que había.", L". Esc keeps the current one.");
        }
        std::wstring text = tr(L"Flechas: cruceta · I J K L: stick · F1 o START + SELECT (1 s): este menú · F3: FPS · F11: pantalla completa",
                               L"Arrows: d-pad · I J K L: stick · F1 or START + SELECT (1 s): this menu · F3: FPS · F11: full screen");
        if (hooks.online) text += tr(L" · F8: online", L" · F8: online play");
        text += tr(L"\n←→ cambia el botón. En el teclado, Intro y pulsa la tecla nueva. Se guarda al momento.",
                   L"\n←→ changes the button. On the keyboard, Enter, then press the new key. Saved at once.");
        if (controls_error_) text += tr(L"\nNo se pudo guardar config/controls.ini.", L"\nCould not save config/controls.ini.");
        return text;
    }
    std::wstring controls_text() const {
        std::wstring text = tr(
            L"Flechas: cruceta   ·   I J K L: stick\nS: Triángulo   X: Círculo   Z: Cruz   A: Cuadrado\nQ: L   W: R   Intro: START   Retroceso: SELECT\n"
            L"La barra inferior del juego indica qué botón confirma y cuál vuelve.\n\nF1 o START + SELECT (1 s): este menú\nF3: mostrar u ocultar los FPS\n",
            L"Arrows: d-pad   ·   I J K L: stick\nS: Triangle   X: Circle   Z: Cross   A: Square\nQ: L   W: R   Enter: START   Backspace: SELECT\n"
            L"The bar at the bottom of the game shows which button confirms and which goes back.\n\nF1 or START + SELECT (1 s): this menu\nF3: show or hide FPS\n");
        if (hooks.online) text += tr(L"F8: jugar online\n", L"F8: online play\n");
        text += tr(L"F11 o Alt + Intro: pantalla completa\n\n", L"F11 or Alt + Enter: full screen\n\n");
#ifdef KON_LINUX
        // The Linux launcher has no controls window yet.
        text += tr(L"Estas son las teclas originales. Puedes cambiarlas en config/controls.ini.",
                   L"These are the default keys. You can change them in config/controls.ini.");
#else
        text += tr(L"Estas son las teclas originales. Puedes cambiarlas en el lanzador.",
                   L"These are the default keys. You can change them in the launcher.");
#endif
        return text;
    }
    static const wchar_t* on_off(bool on) { return on ? tr(L"Sí", L"On") : tr(L"No", L"Off"); }
public:
    // Name of a game language (a ContentMount id) in the interface language.
    static std::wstring language_name(const std::string& id) {
        if (id == "ja") return tr(L"Japonés (original)", L"Japanese (original)");
        if (id == "en") return L"English";
        if (id == "es") return L"Español";
        return std::wstring(id.begin(), id.end());
    }
protected:
    // UTF-8 (GPU names, key names) for drawing.
    static std::wstring widen(const std::string& text) {
        std::wstring out;
        for (std::size_t i = 0; i < text.size();) {
            const auto c = static_cast<unsigned char>(text[i]);
            unsigned code = c;
            std::size_t length = 1;
            if (c >= 0xE0 && i + 2 < text.size()) {
                code = ((c & 0x0Fu) << 12) | ((static_cast<unsigned char>(text[i + 1]) & 0x3Fu) << 6) | (static_cast<unsigned char>(text[i + 2]) & 0x3Fu);
                length = 3;
            } else if (c >= 0xC0 && i + 1 < text.size()) {
                code = ((c & 0x1Fu) << 6) | (static_cast<unsigned char>(text[i + 1]) & 0x3Fu);
                length = 2;
            } else if (c >= 0x80) {
                code = L'?';
            }
            out += wchar_t(code);
            i += length;
        }
        return out;
    }
    std::vector<std::string> gpu_options() const {
        std::vector<std::string> list{"auto", "integrated", "discrete"};
        for (const auto& name : gpus_)
            if (std::find(list.begin(), list.end(), name) == list.end()) list.push_back(name);
        if (std::find(list.begin(), list.end(), gpu_) == list.end()) list.push_back(gpu_);
        return list;
    }
    static std::wstring gpu_name(const std::string& id) {
        if (id == "auto") return tr(L"Automática", L"Automatic");
        if (id == "integrated") return tr(L"Integrada (AMD / Intel)", L"Integrated (AMD / Intel)");
        if (id == "discrete") return tr(L"Dedicada (NVIDIA / AMD)", L"Dedicated (NVIDIA / AMD)");
        return widen(id);
    }
    std::vector<std::string> audio_options() const {
        std::vector<std::string> list{"23", "12", "20", "32", "48"};
        if (std::find(list.begin(), list.end(), audio_) == list.end()) list.push_back(audio_);
        return list;
    }
    static std::wstring audio_name(const std::string& ms) {
        if (ms == "23") return tr(L"Predeterminado (23 ms)", L"Default (23 ms)");
        if (ms == "12") return tr(L"Muy corto (12 ms)", L"Very short (12 ms)");
        if (ms == "20") return tr(L"Corto (20 ms)", L"Short (20 ms)");
        if (ms == "32") return tr(L"Estable (32 ms)", L"Stable (32 ms)");
        if (ms == "48") return tr(L"Largo (48 ms)", L"Long (48 ms)");
        return tr(L"Personalizado (", L"Custom (") + widen(ms) + L" ms)";
    }
    // Note timing (native_rhythm_delay.hpp): "as at 30 FPS" shows what it adds now.
    std::wstring note_timing_name(int setting) const {
        if (setting == RhythmInputDelay::kAuto) {
            const auto us = RhythmInputDelay::delay_us(setting, fps_);
            std::wstring name = tr(L"Como a 30 FPS", L"As at 30 FPS");
            if (us) name += L" (+" + std::to_wstring((us + 500) / 1000) + L" ms)";
            return name;
        }
        if (setting == 0) return tr(L"Sin retardo", L"No delay");
        return L"+" + std::to_wstring(setting) + L" ms";
    }
    // The next (step 1) or previous (-1) entry of a list, wrapping around.
    static std::string step_in(const std::vector<std::string>& list, const std::string& current, int step) {
        const int count = int(list.size());
        int at = 0;
        for (int i = 0; i < count; ++i)
            if (list[std::size_t(i)] == current) at = i;
        return list[std::size_t((at + step + count) % count)];
    }
    std::vector<Row> rows() const {
        const auto back = Row{Item::Back, tr(L"Volver", L"Back"), {}};
        switch (page_) {
        case Page::Main: {
            std::vector<Row> list;
            list.push_back({Item::Resume, tr(L"Seguir jugando", L"Resume"), {}});
            if (hooks.auto_video && hooks.set_auto_video)
                list.push_back({Item::AutoVideo, tr(L"Calidad automática", L"Automatic quality"), on_off(hooks.auto_video())});
            list.push_back({Item::Fps, tr(L"Fotogramas por segundo", L"Frames per second"), std::to_wstring(fps_) + (fps_ == 30 ? tr(L" (original)", L" (original)") : L"")});
            list.push_back({Item::NoteTiming, tr(L"Sincronía de las notas", L"Note timing"), note_timing_name(GameMenu::instance().rhythm_delay.load())});
            if (GameMenu::instance().scale_limit.load() > 1) // the CPU renderer has only one
                list.push_back({Item::Scale, tr(L"Resolución interna", L"Internal resolution"), std::to_wstring(scale_) + L"×  " + std::to_wstring(scale_ * 272) + L"p"});
            list.push_back({Item::Screen, tr(L"Pantalla completa", L"Full screen"), on_off(hooks.fullscreen && hooks.fullscreen())});
            list.push_back({Item::UiLanguage, tr(L"Idioma de la interfaz", L"Interface language"), ui_language().load() == UiLanguage::English ? L"English" : L"Español"});
            if (hooks.game_languages.size() > 1)
                list.push_back({Item::GameLanguage, tr(L"Idioma del juego", L"Game language"), language_name(game_language_)});
            if (hooks.restart && restart_pending())
                list.push_back({Item::RestartNow, tr(L"Reiniciar para aplicar los cambios", L"Restart to apply the changes"), {}});
            list.push_back({Item::Stats, tr(L"Estadísticas en pantalla…", L"On-screen statistics…"), {}});
            list.push_back({Item::Controls, tr(L"Controles…", L"Controls…"), {}});
            list.push_back({Item::Advanced, tr(L"Ajustes avanzados…", L"Advanced settings…"), {}});
            // Only where the platform has them (Linux has neither yet).
            if (hooks.online) list.push_back({Item::Online, tr(L"Jugar online…", L"Online play…"), {}});
            if (hooks.report) list.push_back({Item::Report, tr(L"Reportar un fallo…", L"Report a bug…"), {}});
            list.push_back({Item::Exit, tr(L"Salir al lanzador", L"Exit to the launcher"), {}});
            return list;
        }
        case Page::Statistics: {
            const unsigned mask = stats_mask().load();
            const auto stat = [&](Stat s, const wchar_t* name) { const unsigned b = stat_bit(s); return Row{Item::StatSwitch, name, on_off(s == Stat::Fps ? hooks.show_fps && hooks.show_fps->load() : (mask & b) != 0), unsigned(s)}; };
            const int pos = hooks.position ? hooks.position->load() : 0, size = hooks.size ? hooks.size->load() : 0, style = hooks.style ? hooks.style->load() : 0;
            const wchar_t* places[]{tr(L"Arriba izq.", L"Top left"), tr(L"Arriba der.", L"Top right"), tr(L"Abajo izq.", L"Bottom left"), tr(L"Abajo der.", L"Bottom right")};
            const wchar_t* sizes[]{tr(L"Pequeño", L"Small"), tr(L"Mediano", L"Medium"), tr(L"Grande", L"Large")};
            return {stat(Stat::Fps, L"FPS"), stat(Stat::Speed, tr(L"Velocidad del juego", L"Game speed")), stat(Stat::Resolution, tr(L"Resolución", L"Resolution")),
                stat(Stat::Temperature, tr(L"Temperatura de la GPU", L"GPU temperature")), stat(Stat::FrameTime, tr(L"Tiempo por fotograma", L"Frame time")),
                stat(Stat::Cpu, tr(L"Uso de CPU", L"CPU usage")), stat(Stat::Memory, tr(L"Memoria", L"Memory")), stat(Stat::Battery, tr(L"Batería", L"Battery")),
                {Item::Position, tr(L"Posición", L"Position"), places[pos & 3]}, {Item::Size, tr(L"Tamaño", L"Size"), sizes[std::clamp(size, 0, 2)]},
                {Item::Style, tr(L"Fondo", L"Background"), on_off(style != 0)}, back};
        }
        case Page::Controls: {
            if (hooks.controls_file.empty()) return {back};
            std::vector<Row> list;
            list.push_back({Item::Device, tr(L"Dispositivo", L"Device"), controls_file::device_label(device_)});
            for (std::size_t a = 0; a < controls_file::kActions.size(); ++a) {
                const std::wstring value = capture_ == int(a) ? tr(L"Pulsa una tecla…", L"Press a key…") : widen(controls_.bindings[device_][a]);
                list.push_back({Item::Binding, controls_file::action_label(a), value, unsigned(a)});
            }
            list.push_back({Item::ResetControls, tr(L"Restablecer los de fábrica", L"Reset to defaults"), {}});
            list.push_back(back);
            return list;
        }
        case Page::Advanced: {
            std::vector<Row> list;
            const bool cpu = renderer_ == "cpu";
            list.push_back({Item::Renderer, tr(L"Renderizado", L"Renderer"),
                            cpu ? tr(L"Solo CPU (compatibilidad)", L"CPU only (compatibility)") : tr(L"Automático (Vulkan)", L"Automatic (Vulkan)")});
            if (!cpu) list.push_back({Item::Gpu, tr(L"Tarjeta gráfica", L"Graphics card"), gpu_name(gpu_)});
            list.push_back({Item::AudioBlock, tr(L"Búfer de audio", L"Audio buffer"), audio_name(audio_)});
            if (start_.ps3_hd_installed)
                list.push_back({Item::HdTextures, tr(L"Texturas HD del disco de PS3", L"HD textures from the PS3 disc"), on_off(hd_textures_)});
            list.push_back({Item::Discord, L"Discord Rich Presence", on_off(discord_)});
            list.push_back({Item::Updates, tr(L"Avisar de versiones nuevas", L"Notify about new versions"), on_off(updates_)});
            if (hooks.restart && restart_pending())
                list.push_back({Item::RestartNow, tr(L"Reiniciar para aplicar los cambios", L"Restart to apply the changes"), {}});
            list.push_back(back);
            return list;
        }
        case Page::Restart: return {{Item::Back, tr(L"Cancelar", L"Cancel"), {}}, {Item::ConfirmRestart, tr(L"Reiniciar", L"Restart"), {}}};
        case Page::Exit: return {{Item::Back, tr(L"Cancelar", L"Cancel"), {}}, {Item::ConfirmExit, tr(L"Salir", L"Exit"), {}}};
        default: return {back};
        }
    }
    bool has_value(int i) const { const auto list = rows(); return i >= 0 && i < int(list.size()) && !list[std::size_t(i)].value.empty(); }
    void save(const char* key, const std::string& value) { if (hooks.save) hooks.save(key, value); }
    // direction 0: accept (Enter); on a value it steps forward.
    void activate(int index, int direction, std::uint64_t now_ms) {
        const auto list = rows();
        if (index < 0 || index >= int(list.size())) return;
        const Row& r = list[std::size_t(index)];
        if (r.value.empty() && direction < 0) return;
        const int step = direction < 0 ? -1 : 1;
        switch (r.item) {
        case Item::Resume: resume(now_ms); break;
        case Item::Back: go(Page::Main); break;
        case Item::Stats: go(Page::Statistics); break;
        case Item::Controls: go(Page::Controls); break;
        case Item::Advanced:
            if (!gpus_listed_ && hooks.list_gpus) gpus_ = hooks.list_gpus();
            gpus_listed_ = true;
            go(Page::Advanced);
            break;
        case Item::RestartNow: go(Page::Restart); break;
        case Item::Exit: go(Page::Exit); break;
        case Item::ConfirmExit: if (hooks.exit) hooks.exit(); break;
        case Item::ConfirmRestart:
            if (hooks.restart) {
                hooks.restart();
                close();
            }
            break;
        case Item::Renderer:
            renderer_ = renderer_ == "cpu" ? "auto" : "cpu";
            save("renderer", renderer_);
            break;
        case Item::Gpu:
            gpu_ = step_in(gpu_options(), gpu_, step);
            save("gpu_adapter", gpu_);
            break;
        case Item::AudioBlock:
            audio_ = step_in(audio_options(), audio_, step);
            save("audio_block_ms", audio_);
            break;
        case Item::HdTextures:
            hd_textures_ = !hd_textures_;
            save("hd_textures", hd_textures_ ? "1" : "0");
            break;
        case Item::Discord:
            discord_ = !discord_;
            save("discord", discord_ ? "1" : "0");
            break;
        case Item::Updates:
            updates_ = !updates_;
            save("updates", updates_ ? "1" : "0");
            break;
        case Item::Device:
            device_ = (device_ + std::size_t(step + int(controls_file::kDevices.size()))) % controls_file::kDevices.size();
            break;
        case Item::Binding:
            if (direction == 0 && device_ == 0) { // keyboard: the next key pressed
                capture_ = int(r.stat);
                break;
            }
            controls_.bindings[device_][r.stat] = step_in(controls_file::options_for_device(device_), controls_.bindings[device_][r.stat], step);
            save_controls();
            break;
        case Item::ResetControls:
            controls_.reset_device(device_);
            save_controls();
            break;
        case Item::Online: if (hooks.online) hooks.online(); break;
        case Item::Report: if (hooks.report) hooks.report(); break;
        case Item::Screen: if (hooks.set_fullscreen && hooks.fullscreen) hooks.set_fullscreen(!hooks.fullscreen()); break;
        case Item::UiLanguage: { // at once: every text is picked when drawn
            const auto next = ui_language().load() == UiLanguage::English ? UiLanguage::Spanish : UiLanguage::English;
            ui_language().store(next);
            save(kUiLanguageKey, ui_language_id(next));
            break;
        }
        case Item::GameLanguage: {
            const auto& ids = hooks.game_languages;
            const int count = int(ids.size());
            int at = 0;
            for (int i = 0; i < count; ++i) if (ids[std::size_t(i)] == game_language_) at = i;
            game_language_ = ids[std::size_t((at + step + count) % count)];
            save("language", game_language_);
            break;
        }
        case Item::AutoVideo:
            if (hooks.auto_video && hooks.set_auto_video) hooks.set_auto_video(!hooks.auto_video());
            break;
        case Item::Fps: {
            std::vector<unsigned> rates{30, 60, 120, 165};
            if (const unsigned hz = GameMenu::instance().screen_hz.load(); hz > 30 && hz <= 240) rates.push_back(hz);
            std::sort(rates.begin(), rates.end());
            rates.erase(std::unique(rates.begin(), rates.end()), rates.end());
            const int count = int(rates.size());
            int at = 0;
            for (int i = 0; i < count; ++i) if (rates[i] <= fps_) at = i; // a custom rate steps to its neighbours
            if (step < 0 && rates[at] < fps_) ++at;
            fps_ = rates[(at + step + count) % count];
            request_video({.fps = fps_}); // applied when the game goes on
            // Without automatic quality here (the CPU renderer), a video_auto=1
            // saved before would start the next game at 30 FPS again.
            if (!hooks.set_auto_video) save("video_auto", "0");
            save("logic_fps", std::to_string(fps_)); // leaving from the menu keeps it too
            if (hooks.set_auto_video) hooks.set_auto_video(false);
            break;
        }
        case Item::NoteTiming: {
            std::vector<std::string> options{"auto", "0", "10", "20", "30", "40", "50", "60"};
            const auto current = RhythmInputDelay::format(GameMenu::instance().rhythm_delay.load());
            if (std::find(options.begin(), options.end(), current) == options.end()) options.push_back(current);
            const auto next = step_in(options, current, step);
            GameMenu::instance().rhythm_delay = RhythmInputDelay::parse(next);
            save("rhythm_delay", next);
            break;
        }
        case Item::Scale: {
            const unsigned limit = std::max(1u, GameMenu::instance().scale_limit.load());
            scale_ = unsigned((int(scale_) - 1 + step + int(limit)) % int(limit)) + 1;
            request_video({.scale = scale_});
            save("internal_scale", std::to_string(scale_));
            if (hooks.set_auto_video) hooks.set_auto_video(false);
            break;
        }
        case Item::StatSwitch:
            if (r.stat == unsigned(Stat::Fps)) { if (hooks.show_fps) { const bool on = !hooks.show_fps->load(); *hooks.show_fps = on; save("show_fps", on ? "1" : "0"); } }
            else { const unsigned bit = 1u << r.stat, mask = stats_mask().fetch_xor(bit) ^ bit; save(kStatKeys[r.stat], mask & bit ? "1" : "0"); }
            break;
        case Item::Position: if (hooks.position) { static constexpr const char* ids[]{"top_left", "top_right", "bottom_left", "bottom_right"}; const int v = (hooks.position->load() + step + 4) % 4; *hooks.position = v; save("fps_position", ids[v]); } break;
        case Item::Size: if (hooks.size) { static constexpr const char* ids[]{"small", "medium", "large"}; const int v = (hooks.size->load() + step + 3) % 3; *hooks.size = v; save("fps_size", ids[v]); } break;
        case Item::Style: if (hooks.style) { const int v = hooks.style->load() ? 0 : 1; *hooks.style = v; save("fps_style", v ? "pill" : "clean"); } break;
        }
    }
};
} // namespace kon
