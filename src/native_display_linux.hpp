#pragma once
// Linux presentation for NativeDisplay (SDL3). As on Windows, the window, its
// events, the in-game menu (F1) and all drawing live on a presentation thread
// of their own, so painting never delays original game code: the game thread
// only hands over finished pixel buffers and reads the keyboard bits.
// SDL itself is only included by native_display_linux.cpp.
#include "native_controls.hpp"
#include "native_port_settings.hpp"
#include "native_present_filter.hpp"
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace kon {
class NativeWindow {
public:
    // Process-wide presentation settings, set once before the window exists.
    static std::string& preferred_adapter(){static std::string name;return name;}
    static bool& gdi_only(){static bool value=false;return value;}
    // Silent test runs: the window still presents, but hidden.
    static bool& hidden(){static bool value=false;return value;}
    // Full screen when the window opens (the saved setting); F11 toggles it.
    static bool& start_fullscreen(){static bool value=false;return value;}
    // FPS counter in the corner (F3), saved by the services.
    static std::atomic<bool>& show_fps(){static std::atomic<bool> value{true};return value;}
    static std::atomic<int>& fps_position(){static std::atomic<int> value{int(FpsPosition::TopLeft)};return value;}
    static std::atomic<int>& fps_size(){static std::atomic<int> value{int(FpsSize::Small)};return value;}
    static std::atomic<int>& fps_style(){static std::atomic<int> value{int(FpsStyle::Clean)};return value;}
    static std::function<void(bool)>& fps_toggled(){static std::function<void(bool)> f;return f;}
    // In-game menu: where its settings are saved and the installation folder
    // (its fonts are in assets/fonts).
    static std::function<void(const std::string&,const std::string&)>& save_setting(){static std::function<void(const std::string&,const std::string&)> f;return f;}
    // Reads one key of config/settings.ini (set with save_setting).
    static std::function<std::optional<std::string>(const std::string&)>& read_setting(){static std::function<std::optional<std::string>(const std::string&)> f;return f;}
    static std::filesystem::path& root_folder(){static std::filesystem::path path;return path;}
    // Game languages for the menu: installed ids, the running one and the saved one.
    static std::vector<std::string>& game_languages(){static std::vector<std::string> ids;return ids;}
    static std::string& running_language(){static std::string id;return id;}
    static std::string& saved_language(){static std::string id;return id;}

    struct TextInput {std::wstring text;bool accepted=false;};
    enum class OnlineAction {Status,Host,Join,Leave,Code};
    using OnlineHandler=std::function<std::wstring(OnlineAction,const std::wstring&)>;
    using Compose=ScanoutCompose;
    // Input latency inside the port: from the controller read used by a frame
    // to that frame's hand-off to the window.
    struct Latency {std::uint64_t frames=0,total_us=0,max_us=0;};

    NativeWindow();
    ~NativeWindow();
    NativeWindow(const NativeWindow&)=delete;
    NativeWindow& operator=(const NativeWindow&)=delete;

    void pump(){} // the presentation thread owns the event loop
    bool closed() const;
    bool minimized() const;
    bool focused() const;
    // Frames handed to the window (the FPS counter counts these).
    std::uint64_t window_frames() const{return frames_submitted_.load(std::memory_order_relaxed);}
    std::uint32_t consume_key_presses();
    std::uint32_t peek_key_presses();
    void acknowledge_key_presses(std::uint32_t delivered);
    // On-screen keyboard (sceUtilityOsk): a text box over the picture. The
    // game keeps running; the result is polled until accepted or cancelled.
    void begin_text_input(std::wstring description,std::wstring initial,unsigned limit);
    std::optional<TextInput> text_input_result();
    void request_menu();
    void set_online_handler(OnlineHandler handler);
    static std::uint64_t host_us(){
        return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
    }
    Latency take_latency();
    bool fullscreen() const;
    void set_fullscreen(bool on);
    std::string presenter_name() const;

    // Finished frames (BGRA, width x height). present_swap takes the buffer and
    // hands back the window's previous one; present_compose writes the frame
    // when the window draws it.
    void present_swap(std::vector<std::uint32_t>& pixels,unsigned width,unsigned height,bool new_frame,std::uint64_t input_us=0);
    void present_compose(Compose compose,unsigned width,unsigned height,bool new_frame,std::uint64_t input_us=0);
    void present(std::vector<std::uint32_t> pixels,unsigned width,unsigned height,bool new_frame,std::uint64_t input_us=0){
        present_swap(pixels,width,height,new_frame,input_us);
    }

    struct Impl;
private:
    std::atomic<std::uint64_t> frames_submitted_{0};
    std::unique_ptr<Impl> impl_;
};
}
