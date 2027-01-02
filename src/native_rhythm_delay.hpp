#pragma once
#include <cstdint>
#include <deque>
#include <optional>
#include <string>

// Note timing above 30 FPS (config/settings.ini rhythm_delay, in-game menu).
//
// The game judges a press by the chart position of the logic frame that reads
// it, with the same windows at any frame rate (measured: Perfect about ±2
// ticks of 1/60 s, Great about ±4). What changes with the frame rate is how
// late a press reaches that frame: at 30 FPS a press waits for the next frame
// and the picture stays on screen for 33 ms; at 144 FPS both take about 7 ms.
// A player used to 30 FPS (or to the PSP) then presses early at high rates,
// and the game seems to run ahead.
//
// "auto" hands the rhythm game each button change as late as 30 FPS did: one
// 30 FPS frame minus one frame at the current rate (26 ms at 144 FPS, 0 at
// 30). A number of milliseconds replaces that; 0 is the lowest latency.
namespace kon {
class RhythmInputDelay {
public:
    static constexpr int kAuto = -1;
    static constexpr int kMaxMs = 100;

    // rhythm_delay from settings.ini: "auto" (or missing), or 0..100 ms.
    static int parse(const std::optional<std::string>& value) {
        if (!value || value->empty() || *value == "auto") return kAuto;
        if (value->find_first_not_of("0123456789") != std::string::npos || value->size() > 3) return kAuto;
        const int ms = std::stoi(*value);
        return ms <= kMaxMs ? ms : kAuto;
    }
    static std::string format(int setting) {
        return setting == kAuto ? "auto" : std::to_string(setting);
    }
    // The delay for a setting at this logic frame rate, in microseconds.
    static std::uint64_t delay_us(int setting, unsigned fps) {
        if (setting != kAuto) return std::uint64_t(setting) * 1000u;
        if (fps <= 30) return 0;
        return 1000000u / 30u - 1000000u / fps;
    }

    // The buttons as they were `delay_us` ago (the newest state at or before
    // then). A delay of 0 passes them through and forgets the history.
    std::uint32_t apply(std::uint32_t buttons, std::uint64_t now_us, std::uint64_t delay_us) {
        if (delay_us == 0) {
            history_.clear();
            return buttons;
        }
        if (history_.empty() || history_.back().buttons != buttons || history_.back().at > now_us)
            history_.push_back({now_us, buttons});
        const std::uint64_t then = now_us > delay_us ? now_us - delay_us : 0;
        // Keep the newest change at or before `then`, and everything after it.
        while (history_.size() > 1 && history_[1].at <= then) history_.pop_front();
        if (history_.front().at > then) return 0; // nothing that old yet: nothing pressed
        return history_.front().buttons;
    }

private:
    struct Change {
        std::uint64_t at;
        std::uint32_t buttons;
    };
    std::deque<Change> history_;
};
} // namespace kon
