// In-game menu pages without a window (Linux and Windows): note timing,
// advanced settings, restart, controls remapping, and the note timing delay.
#include "native_button_map.hpp"
#include "native_menu_model.hpp"
#include "native_rhythm_delay.hpp"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace {
int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        ++failures;
        std::printf("FAIL %s\n", what);
    }
}

void rhythm_delay() {
    using kon::RhythmInputDelay;
    check(RhythmInputDelay::parse(std::nullopt) == RhythmInputDelay::kAuto, "missing setting is auto");
    check(RhythmInputDelay::parse(std::string("auto")) == RhythmInputDelay::kAuto, "auto");
    check(RhythmInputDelay::parse(std::string("0")) == 0, "no delay");
    check(RhythmInputDelay::parse(std::string("40")) == 40, "milliseconds");
    check(RhythmInputDelay::parse(std::string("999")) == RhythmInputDelay::kAuto, "too long is auto");
    check(RhythmInputDelay::parse(std::string("-5")) == RhythmInputDelay::kAuto, "negative is auto");
    check(RhythmInputDelay::delay_us(RhythmInputDelay::kAuto, 30) == 0, "auto adds nothing at 30 FPS");
    check(RhythmInputDelay::delay_us(RhythmInputDelay::kAuto, 60) == 33333 - 16666, "auto at 60 FPS");
    check(RhythmInputDelay::delay_us(RhythmInputDelay::kAuto, 144) == 33333 - 6944, "auto at 144 FPS");
    check(RhythmInputDelay::delay_us(20, 30) == 20000, "a fixed delay applies at any rate");

    RhythmInputDelay delay;
    constexpr std::uint32_t cross = 0x4000u;
    constexpr std::uint64_t d = 26000;
    check(delay.apply(cross, 0, 0) == cross, "no delay passes the buttons");
    check(delay.apply(0, 1000, d) == 0, "nothing that old yet");
    check(delay.apply(cross, 10000, d) == 0, "a press is not seen at once");
    check(delay.apply(cross, 35000, d) == 0, "nor before the delay");
    check(delay.apply(cross, 36000, d) == cross, "it is seen after the delay");
    check(delay.apply(0, 40000, d) == cross, "a release is delayed too");
    check(delay.apply(0, 65000, d) == cross, "the press lasts as long as it did");
    check(delay.apply(0, 66000, d) == 0, "and then ends");
    check(delay.apply(cross, 70000, 0) == cross, "turning the delay off passes the buttons again");
}

struct Fixture {
    std::vector<std::pair<std::string, std::string>> saved;
    std::map<std::string, std::string> settings;
    int restarts = 0;
    int reloads = 0;
    std::filesystem::path controls;

    Fixture() {
        controls = std::filesystem::temp_directory_path() / "kon_menu_model_test" / "controls.ini";
        std::error_code ec;
        std::filesystem::remove_all(controls.parent_path(), ec);
        auto& shared = kon::GameMenu::instance();
        shared.open = false;
        shared.paused = false;
        shared.in_song = false;
        shared.network = false;
        shared.fps = 144;
        shared.scale = 1;
        shared.scale_limit = 1;
        shared.restart = false;
        shared.rhythm_delay = kon::RhythmInputDelay::kAuto;
        shared.set_start({});
    }
    void attach(kon::GameMenuModel& menu) {
        menu.hooks.save = [this](const std::string& k, const std::string& v) {
            saved.emplace_back(k, v);
            settings[k] = v;
        };
        menu.hooks.read = [this](const std::string& k) -> std::optional<std::string> {
            const auto found = settings.find(k);
            if (found == settings.end()) return std::nullopt;
            return found->second;
        };
        menu.hooks.restart = [this] { ++restarts; };
        menu.hooks.list_gpus = [] { return std::vector<std::string>{"GPU A", "GPU B"}; };
        menu.hooks.controls_file = controls;
        menu.hooks.controls_saved = [this] { ++reloads; };
    }
    bool last(const std::string& key, const std::string& value) const {
        return !saved.empty() && saved.back() == std::pair<std::string, std::string>{key, value};
    }
};

void press(kon::GameMenuModel& menu, kon::GameMenuModel::Key key, int times = 1) {
    for (int i = 0; i < times; ++i) menu.key(key, 0);
}

// Main page without auto video, scale, game languages, online or reports:
// Resume, FPS, note timing, full screen, interface language, statistics,
// controls, advanced, exit.
void note_timing() {
    Fixture f;
    kon::GameMenuModel menu;
    f.attach(menu);
    menu.open();
    press(menu, kon::GameMenuModel::Down, 2);
    press(menu, kon::GameMenuModel::Right);
    check(f.last("rhythm_delay", "0"), "note timing steps from auto to no delay");
    check(kon::GameMenu::instance().rhythm_delay.load() == 0, "and applies at once");
    press(menu, kon::GameMenuModel::Right);
    check(f.last("rhythm_delay", "10"), "then to 10 ms");
    press(menu, kon::GameMenuModel::Left, 2);
    check(f.last("rhythm_delay", "auto") && kon::GameMenu::instance().rhythm_delay.load() == kon::RhythmInputDelay::kAuto, "and back to auto");
    menu.close();
}

void advanced() {
    Fixture f;
    kon::GameMenuModel menu;
    f.attach(menu);
    menu.open();
    press(menu, kon::GameMenuModel::Down, 7);
    press(menu, kon::GameMenuModel::Accept);
    check(menu.page() == kon::GameMenuModel::Page::Advanced, "advanced page opens");
    // Renderer, graphics card, audio buffer, Discord, updates, back.
    press(menu, kon::GameMenuModel::Down);
    press(menu, kon::GameMenuModel::Right);
    check(f.last("gpu_adapter", "integrated"), "graphics card: integrated");
    press(menu, kon::GameMenuModel::Right, 2);
    check(f.last("gpu_adapter", "GPU A"), "graphics card: the cards found by name");
    press(menu, kon::GameMenuModel::Down);
    press(menu, kon::GameMenuModel::Left);
    check(f.last("audio_block_ms", "48"), "audio buffer steps back to the longest");
    press(menu, kon::GameMenuModel::Down);
    press(menu, kon::GameMenuModel::Accept);
    check(f.last("discord", "0"), "Discord off");
    press(menu, kon::GameMenuModel::Down);
    press(menu, kon::GameMenuModel::Accept);
    check(f.last("updates", "0"), "update notices off");
    // Renderer to CPU hides the graphics card row.
    press(menu, kon::GameMenuModel::Up, 4);
    press(menu, kon::GameMenuModel::Accept);
    check(f.last("renderer", "cpu"), "renderer: CPU only");
    // Renderer, audio buffer, Discord, updates, restart, back.
    press(menu, kon::GameMenuModel::Down, 4);
    press(menu, kon::GameMenuModel::Accept);
    check(menu.page() == kon::GameMenuModel::Page::Restart, "restart row asks first");
    press(menu, kon::GameMenuModel::Accept);
    check(menu.page() == kon::GameMenuModel::Page::Main && f.restarts == 0, "cancel keeps playing");
    menu.close();
    // A new opening reads what was saved; the restart row is now on the main page.
    menu.open();
    press(menu, kon::GameMenuModel::Down, 5);
    press(menu, kon::GameMenuModel::Accept);
    check(menu.page() == kon::GameMenuModel::Page::Restart, "main page offers the restart while changes wait");
    press(menu, kon::GameMenuModel::Down);
    press(menu, kon::GameMenuModel::Accept);
    check(f.restarts == 1 && !menu.visible(), "restart confirmed: the menu closes");
    // Back to the start values: nothing waits for a restart.
    kon::GameMenu::instance().set_start({"cpu", "GPU A", "48", false});
    f.settings["updates"] = "1";
    menu.open();
    press(menu, kon::GameMenuModel::Down, 5);
    press(menu, kon::GameMenuModel::Accept);
    check(menu.page() == kon::GameMenuModel::Page::Statistics, "no restart row when nothing changed");
    menu.close();
}

// With the PS3 HD textures installed, the advanced page can turn them off
// (at the next start); without them the row is not there.
void hd_textures() {
    Fixture f;
    kon::StartSettings start;
    start.ps3_hd_installed = true;
    kon::GameMenu::instance().set_start(start);
    kon::GameMenuModel menu;
    f.attach(menu);
    menu.open();
    press(menu, kon::GameMenuModel::Down, 7);
    press(menu, kon::GameMenuModel::Accept);
    // Renderer, graphics card, audio buffer, HD textures, Discord, updates, back.
    press(menu, kon::GameMenuModel::Down, 3);
    press(menu, kon::GameMenuModel::Accept);
    check(f.last("hd_textures", "0"), "HD textures off");
    // Restart row after updates.
    press(menu, kon::GameMenuModel::Down, 3);
    press(menu, kon::GameMenuModel::Accept);
    check(menu.page() == kon::GameMenuModel::Page::Restart, "turning HD textures off waits for a restart");
    menu.close();
    kon::GameMenu::instance().set_start({});
    f.saved.clear();
    f.settings.clear();
    menu.open();
    press(menu, kon::GameMenuModel::Down, 7);
    press(menu, kon::GameMenuModel::Accept);
    press(menu, kon::GameMenuModel::Down, 3);
    press(menu, kon::GameMenuModel::Accept);
    check(f.last("discord", "0"), "without the textures the fourth row is Discord");
    menu.close();
}

std::string read_file(const std::filesystem::path& path) {
    std::ifstream in(path);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}

void controls() {
    Fixture f;
    kon::GameMenuModel menu;
    f.attach(menu);
    menu.open();
    press(menu, kon::GameMenuModel::Down, 6);
    press(menu, kon::GameMenuModel::Accept);
    check(menu.page() == kon::GameMenuModel::Page::Controls, "controls page opens");
    // Device, cross, circle, square, triangle, L, R, START, SELECT, reset, back.
    press(menu, kon::GameMenuModel::Down);
    press(menu, kon::GameMenuModel::Accept);
    check(menu.capturing(), "a keyboard row waits for a key");
    menu.capture_key(0x70); // F1: not a key the port binds
    check(menu.capturing(), "keys that cannot be bound are ignored");
    menu.capture_key('K');
    check(!menu.capturing() && f.reloads == 1, "the key is saved and the bindings reloaded");
    check(read_file(f.controls).find("[keyboard]\ncross=K\n") != std::string::npos, "controls.ini has the new key");
    kon::ButtonMap map;
    check(map.reload(f.controls).empty(), "ButtonMap reads the file the menu wrote");
    bool cross_on_k = false;
    for (const auto& [code, bit] : map.keys())
        if (code == 'K' && bit == kon::psp_button::cross) cross_on_k = true;
    check(cross_on_k, "and cross is on K");
    press(menu, kon::GameMenuModel::Accept);
    menu.capture_key(27);
    check(!menu.capturing() && f.reloads == 1, "Esc keeps the key");
    press(menu, kon::GameMenuModel::Accept);
    press(menu, kon::GameMenuModel::Back);
    check(!menu.capturing() && menu.page() == kon::GameMenuModel::Page::Controls, "a controller's back cancels the wait");
    // Xbox: left and right step through its buttons.
    press(menu, kon::GameMenuModel::Up);
    press(menu, kon::GameMenuModel::Right);
    press(menu, kon::GameMenuModel::Down);
    press(menu, kon::GameMenuModel::Right);
    check(read_file(f.controls).find("[xbox]\ncross=X\n") != std::string::npos, "Xbox cross steps from B to X");
    press(menu, kon::GameMenuModel::Down, 8);
    press(menu, kon::GameMenuModel::Accept);
    check(read_file(f.controls).find("[xbox]\ncross=B\n") != std::string::npos, "reset restores this device");
    check(read_file(f.controls).find("[keyboard]\ncross=K\n") != std::string::npos, "and keeps the others");
    check(menu.text_size(600, 2) < 600 / 19, "long pages use smaller text");
    menu.close();
    std::error_code ec;
    std::filesystem::remove_all(f.controls.parent_path(), ec);
}
} // namespace

int main() {
    rhythm_delay();
    note_timing();
    advanced();
    hd_textures();
    controls();
    if (!failures) std::printf("PASS native_menu_model_test: note timing, advanced settings, HD textures, restart, controls remapping\n");
    return failures != 0;
}
