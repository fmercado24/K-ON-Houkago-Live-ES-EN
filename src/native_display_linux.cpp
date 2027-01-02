// Linux game window (SDL3): see native_display_linux.hpp.
//
// The presentation thread initializes SDL, owns the window, the renderer and
// every SDL call, and sleeps in SDL_WaitEventTimeout. Other threads only touch
// the shared state below under a mutex and wake it with an SDL user event.
#include "native_display_linux.hpp"
#include "kon_version.h"
#include "linux_gamepad_style.hpp"
#include "linux_ui_text.hpp"
#include "linux_window_capture.hpp"
#include "native_game_menu.hpp"
#include "native_gamepads.hpp"
#include "native_gpu_list.hpp"
#include "native_menu_model.hpp"
#include "native_stats.hpp"
#include "native_video_settings.hpp"
#include "platform/keyboard.hpp"
#include "platform/png.hpp"
#include "ui_text.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <fstream>
#include <iostream>
#include <map>
#include <mutex>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <unistd.h>
#include <utility>

namespace kon {
namespace {
constexpr unsigned kPspWidth=480;
constexpr unsigned kPspHeight=272;

std::uint64_t now_ms(){
    return SDL_GetTicks();
}

// Windows virtual-key codes, which the key bindings use (native_button_map.hpp).
// SDL key codes follow the keyboard layout, as Windows virtual keys do.
unsigned virtual_key(SDL_Keycode key){
    if(key>=SDLK_A && key<=SDLK_Z)return unsigned('A'+(key-SDLK_A));
    if(key>=SDLK_0 && key<=SDLK_9)return unsigned('0'+(key-SDLK_0));
    if(key>=SDLK_F1 && key<=SDLK_F12)return 112u+unsigned(key-SDLK_F1);
    switch(key){
    case SDLK_BACKSPACE:return 8;
    case SDLK_TAB:return 9;
    case SDLK_RETURN:return 13;
    case SDLK_KP_ENTER:return 13;
    case SDLK_LSHIFT:return 16;
    case SDLK_RSHIFT:return 16;
    case SDLK_LCTRL:return 17;
    case SDLK_RCTRL:return 17;
    case SDLK_LALT:return 18;
    case SDLK_RALT:return 18;
    case SDLK_ESCAPE:return 27;
    case SDLK_SPACE:return 32;
    case SDLK_LEFT:return 37;
    case SDLK_UP:return 38;
    case SDLK_RIGHT:return 39;
    case SDLK_DOWN:return 40;
    default:return 0;
    }
}

PadState gamepad_state(SDL_Gamepad* pad,InputStyle style){
    using namespace psp_button;
    PadState state;
    state.valid=true;
    const bool xbox=style==InputStyle::Xbox;
    const std::array<std::pair<SDL_GamepadButton,std::uint32_t>,12> map{{
        {SDL_GAMEPAD_BUTTON_BACK,select},
        {SDL_GAMEPAD_BUTTON_START,start},
        {SDL_GAMEPAD_BUTTON_DPAD_UP,up},
        {SDL_GAMEPAD_BUTTON_DPAD_RIGHT,right},
        {SDL_GAMEPAD_BUTTON_DPAD_DOWN,down},
        {SDL_GAMEPAD_BUTTON_DPAD_LEFT,left},
        {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,l},
        {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,r},
        {SDL_GAMEPAD_BUTTON_NORTH,triangle},
        {SDL_GAMEPAD_BUTTON_SOUTH,xbox?circle:cross},
        {SDL_GAMEPAD_BUTTON_EAST,xbox?cross:circle},
        {SDL_GAMEPAD_BUTTON_WEST,square},
    }};
    for(const auto& [button,bit]:map)if(SDL_GetGamepadButton(pad,button))state.buttons|=bit;
    // Same dead zone as XInput's left stick (7849 of 32767).
    constexpr int dead_zone=7849;
    const auto axis=[](int value){return std::uint8_t((value+32768)*255/65535);};
    const int x=SDL_GetGamepadAxis(pad,SDL_GAMEPAD_AXIS_LEFTX);
    const int y=SDL_GetGamepadAxis(pad,SDL_GAMEPAD_AXIS_LEFTY);
    if(std::abs(x)>dead_zone)state.x=axis(x);
    if(std::abs(y)>dead_zone)state.y=axis(y);
    return state;
}

std::optional<double> read_number(const std::filesystem::path& file){
    std::ifstream in(file);
    double value=0;
    if(in>>value)return value;
    return std::nullopt;
}

// On-screen statistics that Linux reads from /proc and /sys without special
// permissions; same texts as the Windows version (native_stats_windows.hpp).
class LinuxStats {
public:
    // Once per second, on the presentation thread.
    void sample(){
        sample_cpu();
        sample_memory();
        sample_battery();
        sample_temperature();
    }
    std::wstring text(unsigned mask,bool show_fps,double fps) const{
        std::wstring out;
        wchar_t line[96];
        const auto add=[&out](const wchar_t* s){if(!out.empty())out+=L'\n';out+=s;};
        const auto& v=StatsValues::instance();
        const wchar_t* none=tr(L"no disponible",L"not available");
        if(show_fps && !GameMenu::instance().paused.load()){
            if(fps>=0)std::swprintf(line,96,L"%.1f FPS",fps);
            else std::swprintf(line,96,L"-- FPS");
            add(line);
        }
        if(mask&stat_bit(Stat::Speed)){
            const auto speed=v.speed_percent.load(std::memory_order_relaxed);
            if(speed>0)std::swprintf(line,96,L"%ls %.0f %%",tr(L"Velocidad",L"Speed"),speed);
            else std::swprintf(line,96,L"%ls --",tr(L"Velocidad",L"Speed"));
            add(line);
        }
        if(mask&stat_bit(Stat::Resolution)){
            const auto width=v.width.load(),height=v.height.load();
            if(width && height)std::swprintf(line,96,L"%u×%u",width,height);
            else std::swprintf(line,96,L"%ls",none);
            add(line);
        }
        if(mask&stat_bit(Stat::FrameTime)){
            const auto frame=v.frame_ms.load(std::memory_order_relaxed),worst=v.worst_ms.load(std::memory_order_relaxed);
            if(frame>0.0)std::swprintf(line,96,tr(L"%.1f ms (máx. %.1f)",L"%.1f ms (max %.1f)"),frame,worst);
            else std::swprintf(line,96,L"%ls",none);
            add(line);
        }
        if(mask&stat_bit(Stat::Temperature)){
            if(temperature_)std::swprintf(line,96,L"GPU %.0f °C",*temperature_);
            else std::swprintf(line,96,L"%ls %ls",tr(L"Temp. GPU",L"GPU temp"),none);
            add(line);
        }
        if(mask&stat_bit(Stat::Cpu)){
            if(cpu_)std::swprintf(line,96,L"CPU %.0f %%",*cpu_);
            else std::swprintf(line,96,L"CPU --");
            add(line);
        }
        if(mask&stat_bit(Stat::Memory)){
            std::swprintf(line,96,L"RAM %u MB",memory_mb_);
            add(line);
        }
        if(mask&stat_bit(Stat::Battery)){
            if(battery_)std::swprintf(line,96,L"%ls %u %%",tr(L"Batería",L"Battery"),*battery_);
            else std::swprintf(line,96,L"%ls %ls",tr(L"Batería",L"Battery"),none);
            add(line);
        }
        return out;
    }
private:
    // Share of all the machine's CPU time used by this process.
    void sample_cpu(){
        std::ifstream self("/proc/self/stat");
        std::string content((std::istreambuf_iterator<char>(self)),std::istreambuf_iterator<char>());
        const auto close=content.rfind(')');
        if(close==std::string::npos)return;
        std::istringstream fields(content.substr(close+2));
        std::string field;
        unsigned long long user=0,system=0;
        for(int n=3;n<=15 && fields>>field;++n){
            if(n==14)user=std::stoull(field);
            if(n==15)system=std::stoull(field);
        }
        const auto process=user+system;
        const auto wall=SDL_GetTicksNS();
        const long ticks=sysconf(_SC_CLK_TCK);
        const long cpus=sysconf(_SC_NPROCESSORS_ONLN);
        if(last_wall_ns_ && wall>last_wall_ns_ && ticks>0 && cpus>0){
            const double used=double(process-last_process_)/double(ticks);
            const double elapsed=double(wall-last_wall_ns_)/1e9;
            cpu_=std::clamp(used*100.0/elapsed/double(cpus),0.0,100.0);
        }
        last_process_=process;
        last_wall_ns_=wall;
    }
    void sample_memory(){
        std::ifstream statm("/proc/self/statm");
        unsigned long total=0,resident=0;
        const long page=sysconf(_SC_PAGESIZE);
        if(statm>>total>>resident && page>0)memory_mb_=unsigned(double(resident)*double(page)/(1024.0*1024.0));
    }
    void sample_battery(){
        battery_.reset();
        std::error_code error;
        for(const auto& entry:std::filesystem::directory_iterator("/sys/class/power_supply",error)){
            const auto name=entry.path().filename().string();
            if(name.rfind("BAT",0)!=0)continue;
            if(const auto capacity=read_number(entry.path()/"capacity")){battery_=unsigned(*capacity);return;}
        }
    }
    // First DRM card with a hwmon temperature (AMD and Intel drivers publish it).
    void sample_temperature(){
        temperature_.reset();
        std::error_code error;
        for(const auto& card:std::filesystem::directory_iterator("/sys/class/drm",error)){
            const auto name=card.path().filename().string();
            if(name.rfind("card",0)!=0 || name.find('-')!=std::string::npos)continue;
            for(const auto& hwmon:std::filesystem::directory_iterator(card.path()/"device"/"hwmon",error)){
                if(const auto milli=read_number(hwmon.path()/"temp1_input")){temperature_=*milli/1000.0;return;}
            }
        }
    }
    std::optional<double> cpu_,temperature_;
    std::optional<unsigned> battery_;
    unsigned memory_mb_=0;
    unsigned long long last_process_=0;
    std::uint64_t last_wall_ns_=0;
};

// The in-game menu drawn with SDL: a panel in the middle of the window.
class LinuxGameMenu : public GameMenuModel {
public:
    SDL_FRect layout(float width,float height) const{
        if(page_==Page::Countdown){ // a small box: the player must see the notes
            const float side=height/4;
            return {(width-side)/2,(height-side)/2,side,side};
        }
        const float w=std::min(width-8,std::max(width*0.62f,std::min(width-8,300.0f)));
        const float h=std::min(height-8,height*0.86f);
        return {(width-w)/2,(height-h)/2,w,h};
    }
    void draw(SDL_Renderer* renderer,UiText& text,float width,float height){
        const SDL_FRect box=layout(width,height);
        fill(renderer,box,{26,21,38,240});
        SDL_SetRenderDrawColor(renderer,120,100,150,255);
        SDL_RenderRect(renderer,&box);
        hit_.clear();
        const int guess=std::max(11,int(box.h/19)); // characters per line of the message at the usual size
        const int px=std::max(10,text_size(int(box.h),message_lines(int(box.w-2*float(guess))*5/std::max(1,guess*2))));
        const int small=std::max(10,px*4/5);
        const float pad=float(px);
        if(page_==Page::Countdown){
            const int big=std::max(12,int(box.h*3/4));
            const auto digit=std::to_wstring(std::max(1u,shown_second_));
            const float w=text.width(digit,big,true);
            text.draw(digit,box.x+(box.w-w)/2,box.y+(box.h-float(text.line_height(big)))/2,big,{255,255,255,255},true);
            return;
        }
        float y=box.y+pad*2/3;
        text.draw(title(),box.x+pad,y,px,{255,196,225,255},true);
        if(page_==Page::Main){
            const std::wstring version=L"v" KON_VERSION_WIDE;
            text.draw(version,box.x+box.w-pad-text.width(version,small),y+float(px-small)/2,small,{175,165,195,255});
        }
        y+=float(text.line_height(px))+float(px)/2;
        const auto note=message();
        if(!note.empty()){
            for(const auto& line:text.wrap(note,small,box.w-2*pad)){
                text.draw(line,box.x+pad,y,small,{225,220,235,255});
                y+=float(text.line_height(small));
            }
            y+=float(px)/2;
        }
        const auto list=rows();
        const float available=box.y+box.h-y-float(px*2);
        const float step=std::min(float(px)*3/2,std::max(1.0f,available/float(std::max<std::size_t>(1,list.size()))));
        for(std::size_t i=0;i<list.size();++i,y+=step){
            const SDL_FRect row{box.x+pad/2,y,box.w-pad,step};
            hit_.push_back(row);
            const bool selected=int(i)==row_;
            if(selected)fill(renderer,row,{136,14,79,255});
            const float text_y=y+(step-float(text.line_height(px)))/2;
            text.draw(list[i].label,row.x+pad/2,text_y,px,{255,255,255,255},selected);
            if(!list[i].value.empty()){
                const std::wstring value=L"‹  "+list[i].value+L"  ›";
                text.draw(value,row.x+row.w-pad/2-text.width(value,px,selected),text_y,px,{255,255,255,255},selected);
            }
        }
        const std::wstring foot=tr(L"↑↓ elegir   ←→ cambiar   Intro/A aceptar   Esc/B volver",L"↑↓ select   ←→ change   Enter/A accept   Esc/B back");
        const float foot_width=text.width(foot,small);
        text.draw(foot,box.x+(box.w-foot_width)/2,box.y+box.h-float(px)*3/2,small,{175,165,195,255});
    }
    // `x`,`y` in window pixels of the last drawing.
    void pointer(float x,float y,bool click,std::uint64_t now){
        for(std::size_t i=0;i<hit_.size();++i){
            const SDL_FRect& r=hit_[i];
            if(x<r.x || x>=r.x+r.w || y<r.y || y>=r.y+r.h)continue;
            if(row_!=int(i)){row_=int(i);changed();}
            if(click){
                const bool left_part=x<r.x+r.w*2/3 && has_value(row_);
                activate(row_,left_part?-1:1,now);
                changed();
            }
            return;
        }
    }
private:
    static void fill(SDL_Renderer* renderer,const SDL_FRect& r,SDL_Color c){
        SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer,c.r,c.g,c.b,c.a);
        SDL_RenderFillRect(renderer,&r);
    }
    std::vector<SDL_FRect> hit_;
};

// What other threads ask the window thread to do.
enum class Request : std::int32_t {Wake,Fullscreen,Window,Menu,Text,Close};
}

struct NativeWindow::Impl {
    explicit Impl(NativeWindow& owner):owner_(owner){}

    // --- shared with the game and render threads (under mutex_) ---
    std::mutex mutex_;
    std::condition_variable ready_cv_;
    bool ready_=false;
    std::string error_;
    std::vector<std::uint32_t> pending_pixels_;
    Compose pending_compose_;
    unsigned pending_width_=0,pending_height_=0;
    bool pending_frame_=false;
    std::uint64_t pending_input_us_=0;
    Latency latency_;
    std::optional<TextInput> text_result_;
    std::wstring text_description_,text_initial_;
    unsigned text_limit_=0;
    OnlineHandler online_handler_;
    std::string presenter_="sdl";

    std::atomic<bool> closed_{false},focused_{false},minimized_{false},fullscreen_{false};
    std::atomic<bool> wake_pending_{false},stopping_{false};
    NativeKeyboard keyboard_;
    Uint32 event_type_=0;
    std::thread thread_;

    // --- presentation thread only ---
    NativeWindow& owner_;
    SDL_Window* window_=nullptr;
    SDL_Renderer* renderer_=nullptr;
    SDL_Texture* texture_=nullptr;
    unsigned texture_width_=0,texture_height_=0;
    std::vector<std::uint32_t> shown_pixels_;
    std::unique_ptr<UiText> text_;
    LinuxGameMenu menu_;
    LinuxStats stats_;
    std::map<SDL_JoystickID,SDL_Gamepad*> gamepads_;
    std::uint32_t menu_pad_=0;
    std::uint64_t menu_repeat_=0;
    std::uint64_t fps_sample_ms_=0,fps_sample_frames_=0;
    double fps_shown_=-1;
    std::wstring stats_text_;
    bool has_picture_=false;
    // On-screen keyboard while it is open.
    bool text_open_=false;
    std::wstring text_value_;

    void start(){
        thread_=std::thread([this]{run();});
        std::unique_lock lock(mutex_);
        ready_cv_.wait(lock,[this]{return ready_;});
        if(!error_.empty()){
            const auto message=error_;
            lock.unlock();
            thread_.join();
            throw std::runtime_error(message);
        }
    }
    void stop(){
        stopping_=true;
        post(Request::Close);
        if(thread_.joinable())thread_.join();
    }
    void post(Request request){
        if(!event_type_)return;
        SDL_Event event{};
        event.type=event_type_;
        event.user.code=std::int32_t(request);
        SDL_PushEvent(&event);
    }
    void wake(){
        if(!wake_pending_.exchange(true))post(Request::Wake);
    }

    void run(){
        SDL_SetHint(SDL_HINT_APP_NAME,"K-On! Houkago Live!! Recompiled");
        SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER,"0");
        if(!SDL_Init(SDL_INIT_VIDEO|SDL_INIT_GAMEPAD)){
            fail(std::string("SDL_Init: ")+SDL_GetError());
            return;
        }
        event_type_=SDL_RegisterEvents(1);
        if(!create_window()){
            SDL_Quit();
            return;
        }
        {
            std::lock_guard lock(mutex_);
            ready_=true;
        }
        ready_cv_.notify_all();
        loop();
        destroy();
        SDL_Quit();
    }
    void fail(const std::string& message){
        std::lock_guard lock(mutex_);
        error_=message;
        ready_=true;
        ready_cv_.notify_all();
    }
    // The largest whole multiple of the PSP screen that fits in 85 % of the desktop.
    int initial_scale(){
        SDL_Rect usable{};
        if(!SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(),&usable))return 2;
        const int fit=std::min(usable.w*85/100/int(kPspWidth),usable.h*85/100/int(kPspHeight));
        return std::clamp(fit,1,4);
    }
    bool create_window(){
        const int scale=initial_scale();
        SDL_WindowFlags flags=SDL_WINDOW_RESIZABLE|SDL_WINDOW_HIGH_PIXEL_DENSITY;
        if(hidden())flags|=SDL_WINDOW_HIDDEN;
        window_=SDL_CreateWindow("K-On! Houkago Live!! Recompiled",int(kPspWidth)*scale,int(kPspHeight)*scale,flags);
        if(!window_){fail(std::string("SDL_CreateWindow: ")+SDL_GetError());return false;}
        SDL_SetWindowMinimumSize(window_,int(kPspWidth),int(kPspHeight));
        renderer_=SDL_CreateRenderer(window_,nullptr);
        if(!renderer_){fail(std::string("SDL_CreateRenderer: ")+SDL_GetError());return false;}
        SDL_SetRenderVSync(renderer_,std::getenv("KON_NO_VSYNC")?0:1);
        if(const char* name=SDL_GetRendererName(renderer_)){
            std::lock_guard lock(mutex_);
            presenter_=std::string("sdl-")+name;
        }
        set_icon();
        text_=std::make_unique<UiText>(renderer_);
        if(!text_->load(root_folder()))std::cout<<"linux_menu_font=missing (assets/fonts/DejaVuSans.ttf)\n";
        if(const auto* mode=SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window_)))
            if(mode->refresh_rate>1)GameMenu::instance().screen_hz=unsigned(std::lround(mode->refresh_rate));
        if(start_fullscreen())apply_fullscreen(true);
        focused_=!hidden();
        if(!hidden())SDL_RaiseWindow(window_);
        refresh_stats_text();
        render();
        return true;
    }
    void set_icon(){
        const auto file=root_folder()/"assets"/"icon.png";
        std::ifstream in(file,std::ios::binary);
        if(!in)return;
        std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)),std::istreambuf_iterator<char>());
        try{
            unsigned width=0,height=0;
            auto pixels=platform::decode_png(bytes,width,height);
            SDL_Surface* surface=SDL_CreateSurfaceFrom(int(width),int(height),SDL_PIXELFORMAT_ARGB8888,pixels.data(),int(width*4));
            if(surface){
                SDL_SetWindowIcon(window_,surface);
                SDL_DestroySurface(surface);
            }
        }catch(const std::exception&){}
    }
    void destroy(){
        for(auto& [id,pad]:gamepads_)SDL_CloseGamepad(pad);
        gamepads_.clear();
        text_.reset();
        if(texture_)SDL_DestroyTexture(texture_);
        if(renderer_)SDL_DestroyRenderer(renderer_);
        if(window_)SDL_DestroyWindow(window_);
        texture_=nullptr;
        renderer_=nullptr;
        window_=nullptr;
    }

    void loop(){
        while(!stopping_){
            const bool busy=menu_.visible() || text_open_;
            SDL_Event event;
            bool redraw=false;
            if(SDL_WaitEventTimeout(&event,busy?16:250)){
                redraw|=handle(event);
                while(SDL_PollEvent(&event))redraw|=handle(event);
            }
            if(stopping_)break;
            if(take_frame())redraw=true;
            const auto now=now_ms();
            if(now>=fps_sample_ms_+1000){
                const auto frames=owner_.window_frames();
                if(fps_sample_ms_)fps_shown_=double(frames-fps_sample_frames_)*1000.0/double(now-fps_sample_ms_);
                fps_sample_ms_=now;
                fps_sample_frames_=frames;
                stats_.sample();
                refresh_stats_text();
                redraw=true;
            }
            if(menu_.visible()){
                redraw|=menu_.tick(now);
                redraw|=menu_controller(now);
            }
            if(text_open_)redraw|=text_controller();
            if(redraw)render();
        }
    }
    // Returns true when the picture has to be drawn again.
    bool handle(const SDL_Event& event){
        if(event.type==event_type_){
            switch(Request(event.user.code)){
            case Request::Wake:return false; // the frame is taken after the events
            case Request::Fullscreen:apply_fullscreen(true);return true;
            case Request::Window:apply_fullscreen(false);return true;
            case Request::Menu:open_menu();return true;
            case Request::Text:open_text();return true;
            case Request::Close:return false;
            }
            return false;
        }
        switch(event.type){
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            closed_=true;
            return false;
        case SDL_EVENT_WINDOW_FOCUS_GAINED:
            focused_=true;
            return false;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            focused_=false;
            release_keys();
            return false;
        case SDL_EVENT_WINDOW_MINIMIZED:
            minimized_=true;
            return false;
        case SDL_EVENT_WINDOW_RESTORED:
        case SDL_EVENT_WINDOW_MAXIMIZED:
            minimized_=false;
            return true;
        case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
            fullscreen_=true;
            return true;
        case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
            fullscreen_=false;
            return true;
        case SDL_EVENT_WINDOW_RESIZED:
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        case SDL_EVENT_WINDOW_EXPOSED:
            return true;
        case SDL_EVENT_RENDER_DEVICE_RESET:
        case SDL_EVENT_RENDER_TARGETS_RESET:
            // The textures are gone with the device.
            if(texture_)SDL_DestroyTexture(texture_);
            texture_=nullptr;
            texture_width_=texture_height_=0;
            if(text_)text_->clear();
            return true;
        case SDL_EVENT_KEY_DOWN:
            return key_down(event.key);
        case SDL_EVENT_KEY_UP:
            if(const unsigned code=virtual_key(event.key.key))platform::set_key_state(int(code),false);
            return false;
        case SDL_EVENT_TEXT_INPUT:
            if(text_open_){type_text(event.text.text);return true;}
            return false;
        case SDL_EVENT_MOUSE_MOTION:
            if(menu_.visible()){menu_.pointer(event.motion.x*pixel_density(),event.motion.y*pixel_density(),false,now_ms());return true;}
            return false;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            if(menu_.visible() && event.button.button==SDL_BUTTON_LEFT){menu_.pointer(event.button.x*pixel_density(),event.button.y*pixel_density(),true,now_ms());return true;}
            return false;
        case SDL_EVENT_GAMEPAD_ADDED:
            add_gamepad(event.gdevice.which);
            return false;
        case SDL_EVENT_GAMEPAD_REMOVED:
            remove_gamepad(event.gdevice.which);
            return false;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP:
        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
            submit_gamepad(event.type==SDL_EVENT_GAMEPAD_AXIS_MOTION?event.gaxis.which:event.gbutton.which);
            return false;
        default:
            return false;
        }
    }
    float pixel_density() const{
        const float density=SDL_GetWindowPixelDensity(window_);
        return density>0?density:1.0f;
    }

    // --- keyboard ---
    bool key_down(const SDL_KeyboardEvent& key){
        const bool alt=(key.mod&SDL_KMOD_ALT)!=0;
        if((key.key==SDLK_F11 || (alt && (key.key==SDLK_RETURN || key.key==SDLK_KP_ENTER))) && !key.repeat){
            apply_fullscreen(!fullscreen_.load());
            return true;
        }
        if(text_open_)return text_key(key);
        if(key.key==SDLK_F1 && !key.repeat){
            if(menu_.visible())menu_.resume(now_ms());
            else open_menu();
            return true;
        }
        if(menu_.visible() && key.key!=SDLK_F3){
            const auto now=now_ms();
            if(menu_.capturing()){ // Controls page: this key is the new binding
                if(!key.repeat)menu_.capture_key(virtual_key(key.key));
                return true;
            }
            switch(key.key){
            case SDLK_UP:menu_.key(GameMenuModel::Up,now);break;
            case SDLK_DOWN:menu_.key(GameMenuModel::Down,now);break;
            case SDLK_LEFT:menu_.key(GameMenuModel::Left,now);break;
            case SDLK_RIGHT:menu_.key(GameMenuModel::Right,now);break;
            case SDLK_RETURN:
            case SDLK_KP_ENTER:
            case SDLK_SPACE:
                if(!key.repeat)menu_.key(GameMenuModel::Accept,now);
                break;
            case SDLK_ESCAPE:
            case SDLK_BACKSPACE:
                if(!key.repeat)menu_.key(GameMenuModel::Back,now);
                break;
            default:break;
            }
            return true;
        }
        if(key.key==SDLK_F3 && !key.repeat){
            const bool on=!show_fps().load();
            show_fps()=on;
            if(fps_toggled())fps_toggled()(on);
            refresh_stats_text();
            return true;
        }
        const unsigned code=virtual_key(key.key);
        if(!code)return false;
        platform::set_key_state(int(code),true);
        keyboard_.down(code,key.repeat);
        GamepadHub::instance().note_keyboard();
        return false;
    }
    void release_keys(){
        for(int code=0;code<256;++code)platform::set_key_state(code,false);
        keyboard_.lose_focus();
    }

    // --- controllers ---
    static std::uint64_t device_id(SDL_JoystickID id){return 0x5344'4C00'0000'0000ull|id;} // "SDL" + instance
    void add_gamepad(SDL_JoystickID id){
        if(gamepads_.count(id))return;
        SDL_Gamepad* pad=SDL_OpenGamepad(id);
        if(!pad)return;
        gamepads_[id]=pad;
        const char* name=SDL_GetGamepadName(pad);
        std::cout<<"linux_gamepad_added name="<<(name?name:"?")<<" style="<<input_style_name(sdl_gamepad_style(pad))<<'\n';
        submit_gamepad(id);
    }
    void remove_gamepad(SDL_JoystickID id){
        const auto found=gamepads_.find(id);
        if(found==gamepads_.end())return;
        SDL_CloseGamepad(found->second);
        gamepads_.erase(found);
        GamepadHub::instance().remove(device_id(id));
    }
    void submit_gamepad(SDL_JoystickID id){
        const auto found=gamepads_.find(id);
        if(found==gamepads_.end())return;
        SDL_Gamepad* pad=found->second;
        GamepadHub::DeviceInfo info;
        if(const char* name=SDL_GetGamepadName(pad))info.name=name;
        info.vendor=SDL_GetGamepadVendor(pad);
        info.product=SDL_GetGamepadProduct(pad);
        info.style=sdl_gamepad_style(pad);
        GamepadHub::instance().submit(device_id(id),info,gamepad_state(pad,info.style));
    }
    // Every controller as menu buttons (PSP bits, before controls.ini).
    std::uint32_t menu_buttons(){
        using namespace psp_button;
        std::uint32_t buttons=0;
        for(const auto& [id,pad]:gamepads_){
            const auto state=gamepad_state(pad,sdl_gamepad_style(pad));
            buttons|=state.buttons;
            if(state.y<64)buttons|=up;
            if(state.y>192)buttons|=down;
            if(state.x<64)buttons|=left;
            if(state.x>192)buttons|=right;
        }
        return buttons;
    }

    // --- in-game menu (same hooks and repetition as the Windows window) ---
    void open_menu(){
        if(menu_.visible())return;
        if(text_open_ || (hidden() && !std::getenv("KON_TEST_MENU"))){
            std::cout<<"linux_menu=blocked text_box="<<text_open_<<" hidden="<<hidden()<<std::endl;
            return;
        }
        auto& h=menu_.hooks;
        h.save=[](const std::string& key,const std::string& value){
            if(key=="language")saved_language()=value;
            if(save_setting())save_setting()(key,value);
        };
        h.game_languages=save_setting()?game_languages():std::vector<std::string>{};
        h.running_language=running_language();
        h.saved_language=saved_language();
        h.show_fps=&show_fps();
        h.position=&fps_position();
        h.size=&fps_size();
        h.style=&fps_style();
        h.fullscreen=[this]{return fullscreen_.load();};
        h.set_fullscreen=[this](bool on){apply_fullscreen(on);};
        h.online=nullptr;
        h.report=nullptr;
        h.auto_video=nullptr;
        h.set_auto_video=nullptr;
        if(GameMenu::instance().auto_available){
            h.auto_video=[]{return GameMenu::instance().auto_video.load();};
            h.set_auto_video=[](bool on){
                GameMenu::instance().auto_video=on;
                if(!save_setting())return;
                save_setting()("video_auto",on?"1":"0");
                if(on){save_setting()("auto_fps","0");save_setting()("auto_scale","0");}
            };
        }
        h.exit=[this]{closed_=true;};
        h.read=read_setting();
        h.restart=nullptr;
        if(save_setting())h.restart=[]{GameMenu::instance().restart=true;};
        h.controls_file=root_folder().empty()?std::filesystem::path{}:root_folder()/"config"/"controls.ini";
        h.controls_saved=[file=h.controls_file]{
            for(const auto& problem:ButtonMap::instance().reload(file))std::cout<<"controls_ini_problem="<<problem<<'\n';
        };
        h.list_gpus=[]{return vulkan_gpu_names();};
        h.changed=[this]{refresh_stats_text();};
        menu_pad_=menu_buttons()|~0u;
        menu_repeat_=0;
        release_keys();
        menu_.open();
        std::cout<<"linux_menu=open"<<std::endl;
    }
    // Controllers are read while the menu is open: the game may be stopped.
    bool menu_controller(std::uint64_t now){
        if(!focused_)return false;
        using namespace psp_button;
        const std::uint32_t buttons=menu_buttons();
        const std::uint32_t pressed=buttons&~menu_pad_;
        const std::uint32_t directions=up|down|left|right;
        const bool held=(buttons&directions) && (buttons&directions)==(menu_pad_&directions);
        const bool repeat=held && menu_repeat_ && now>=menu_repeat_;
        if(pressed&directions)menu_repeat_=now+400;
        else if(repeat)menu_repeat_=now+110;
        else if(!(buttons&directions))menu_repeat_=0;
        menu_pad_=buttons;
        const std::uint32_t act=pressed|(repeat?buttons&directions:0u);
        bool changed=false;
        if(act&up){menu_.key(GameMenuModel::Up,now);changed=true;}
        if(act&down){menu_.key(GameMenuModel::Down,now);changed=true;}
        if(act&left){menu_.key(GameMenuModel::Left,now);changed=true;}
        if(act&right){menu_.key(GameMenuModel::Right,now);changed=true;}
        if(pressed&circle){menu_.key(GameMenuModel::Accept,now);changed=true;}
        else if(pressed&cross){menu_.key(GameMenuModel::Back,now);changed=true;}
        return changed;
    }

    // --- on-screen keyboard ---
    void open_text(){
        {
            std::lock_guard lock(mutex_);
            text_value_=text_initial_;
        }
        text_open_=true;
        release_keys();
        SDL_StartTextInput(window_);
        menu_pad_=menu_buttons()|~0u;
    }
    void finish_text(bool accepted){
        SDL_StopTextInput(window_);
        text_open_=false;
        std::lock_guard lock(mutex_);
        text_result_=TextInput{text_value_,accepted};
    }
    void type_text(const char* utf8){
        unsigned limit=0;
        {
            std::lock_guard lock(mutex_);
            limit=text_limit_;
        }
        for(const wchar_t c:widen_utf8(utf8)){
            if(limit && text_value_.size()>=limit)break;
            text_value_+=c;
        }
    }
    bool text_key(const SDL_KeyboardEvent& key){
        switch(key.key){
        case SDLK_BACKSPACE:
            if(!text_value_.empty())text_value_.pop_back();
            return true;
        case SDLK_RETURN:
        case SDLK_KP_ENTER:
            if(!key.repeat)finish_text(true);
            return true;
        case SDLK_ESCAPE:
            if(!key.repeat)finish_text(false);
            return true;
        default:
            return false;
        }
    }
    // START accepts the text as it is (handhelds without a keyboard).
    bool text_controller(){
        const std::uint32_t buttons=menu_buttons();
        const std::uint32_t pressed=buttons&~menu_pad_;
        menu_pad_=buttons;
        if(pressed&psp_button::start){finish_text(true);return true;}
        return false;
    }

    // --- screen ---
    void apply_fullscreen(bool on){
        if(!window_)return;
        SDL_SetWindowFullscreen(window_,on);
        SDL_SyncWindow(window_);
        fullscreen_=(SDL_GetWindowFlags(window_)&SDL_WINDOW_FULLSCREEN)!=0;
    }
    void refresh_stats_text(){
        stats_text_=stats_.text(stats_mask().load(),show_fps().load(),fps_shown_);
    }
    // Takes the newest frame handed over since the last one; true when there was one.
    bool take_frame(){
        wake_pending_=false;
        Compose compose;
        unsigned width=0,height=0;
        {
            std::lock_guard lock(mutex_);
            if(!pending_frame_)return false;
            pending_frame_=false;
            width=pending_width_;
            height=pending_height_;
            if(pending_compose_)compose=std::move(pending_compose_);
            else std::swap(shown_pixels_,pending_pixels_);
            pending_compose_={};
        }
        if(!width || !height)return false;
        if(!texture_ || texture_width_!=width || texture_height_!=height){
            if(texture_)SDL_DestroyTexture(texture_);
            texture_=SDL_CreateTexture(renderer_,SDL_PIXELFORMAT_ARGB8888,SDL_TEXTUREACCESS_STREAMING,int(width),int(height));
            if(!texture_)return false;
            SDL_SetTextureScaleMode(texture_,SDL_SCALEMODE_LINEAR);
            texture_width_=width;
            texture_height_=height;
        }
        void* pixels=nullptr;
        int pitch=0;
        if(!SDL_LockTexture(texture_,nullptr,&pixels,&pitch))return false;
        auto* out=static_cast<std::uint32_t*>(pixels);
        const unsigned stride=unsigned(pitch)/4u;
        if(compose){
            compose(ScanoutTarget(out,stride,false));
        }else if(shown_pixels_.size()>=std::size_t(width)*height){
            for(unsigned y=0;y<height;++y)std::memcpy(out+std::size_t(y)*stride,shown_pixels_.data()+std::size_t(y)*width,std::size_t(width)*4u);
        }
        SDL_UnlockTexture(texture_);
        has_picture_=true;
        return true;
    }
    void render(){
        if(!renderer_)return;
        int width=0,height=0;
        SDL_GetCurrentRenderOutputSize(renderer_,&width,&height);
        SDL_SetRenderDrawColor(renderer_,0,0,0,255);
        SDL_RenderClear(renderer_);
        if(has_picture_ && texture_ && width>0 && height>0){
            // The picture keeps its shape inside the window.
            const float scale=std::min(float(width)/float(kPspWidth),float(height)/float(kPspHeight));
            const float w=float(kPspWidth)*scale,h=float(kPspHeight)*scale;
            const SDL_FRect target{(float(width)-w)/2,(float(height)-h)/2,w,h};
            SDL_RenderTexture(renderer_,texture_,nullptr,&target);
        }
        if(text_ && *text_){
            draw_stats(float(width),float(height));
            if(menu_.visible())menu_.draw(renderer_,*text_,float(width),float(height));
            if(text_open_)draw_text_box(float(width),float(height));
        }
        kon::capture_window_if_asked(renderer_);
        SDL_RenderPresent(renderer_);
    }
    void draw_stats(float width,float height){
        if(stats_text_.empty() || menu_.visible())return;
        static constexpr int sizes[]{14,20,28};
        const int size=sizes[std::clamp(fps_size().load(),0,2)];
        const int px=std::max(10,int(float(size)*std::max(1.0f,height/720.0f)));
        const auto lines=text_->wrap(stats_text_,px,width);
        float block=0;
        for(const auto& line:lines)block=std::max(block,text_->width(line,px,true));
        const float line_h=float(text_->line_height(px));
        const float margin=float(px)/2;
        const int position=fps_position().load();
        const bool right=position==int(FpsPosition::TopRight) || position==int(FpsPosition::BottomRight);
        const bool bottom=position==int(FpsPosition::BottomLeft) || position==int(FpsPosition::BottomRight);
        float x=right?width-block-margin*2:margin;
        float y=bottom?height-line_h*float(lines.size())-margin*2:margin;
        if(fps_style().load()==int(FpsStyle::Pill)){
            const SDL_FRect pill{x-margin/2,y-margin/4,block+margin,line_h*float(lines.size())+margin/2};
            SDL_SetRenderDrawBlendMode(renderer_,SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(renderer_,0,0,0,150);
            SDL_RenderFillRect(renderer_,&pill);
        }
        for(const auto& line:lines){
            text_->draw(line,x+1,y+1,px,{0,0,0,200},true);
            text_->draw(line,x,y,px,{255,255,120,255},true);
            y+=line_h;
        }
    }
    void draw_text_box(float width,float height){
        std::wstring description;
        {
            std::lock_guard lock(mutex_);
            description=text_description_;
        }
        const float w=std::min(width-16,std::max(width*0.6f,320.0f));
        const int px=std::max(12,int(height/30));
        const float pad=float(px);
        const auto lines=text_->wrap(description,px,w-2*pad);
        const float line_h=float(text_->line_height(px));
        const float h=pad*3+line_h*float(lines.size()+3);
        const SDL_FRect box{(width-w)/2,(height-h)/2,w,h};
        SDL_SetRenderDrawBlendMode(renderer_,SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer_,26,21,38,240);
        SDL_RenderFillRect(renderer_,&box);
        SDL_SetRenderDrawColor(renderer_,120,100,150,255);
        SDL_RenderRect(renderer_,&box);
        float y=box.y+pad;
        for(const auto& line:lines){
            text_->draw(line,box.x+pad,y,px,{255,196,225,255},true);
            y+=line_h;
        }
        y+=pad/2;
        const SDL_FRect field{box.x+pad,y,box.w-2*pad,line_h+pad/2};
        SDL_SetRenderDrawColor(renderer_,10,8,16,255);
        SDL_RenderFillRect(renderer_,&field);
        const bool caret=(now_ms()/500)%2==0;
        text_->draw(text_value_+(caret?L"|":L""),field.x+pad/2,field.y+pad/4,px,{255,255,255,255});
        y+=line_h+pad;
        const std::wstring help=tr(L"Intro o START: aceptar   Esc: cancelar",L"Enter or START: accept   Esc: cancel");
        text_->draw(help,box.x+(box.w-text_->width(help,px*4/5))/2,y,px*4/5,{175,165,195,255});
    }
};

NativeWindow::NativeWindow():impl_(std::make_unique<Impl>(*this)){
    impl_->start();
}
NativeWindow::~NativeWindow(){
    impl_->stop();
}
bool NativeWindow::closed() const{return impl_->closed_.load();}
bool NativeWindow::minimized() const{return impl_->minimized_.load();}
bool NativeWindow::focused() const{return impl_->focused_.load();}
std::uint32_t NativeWindow::consume_key_presses(){
    if(!focused())impl_->keyboard_.lose_focus();
    return impl_->keyboard_.consume();
}
std::uint32_t NativeWindow::peek_key_presses(){
    if(!focused())impl_->keyboard_.lose_focus();
    return impl_->keyboard_.peek();
}
void NativeWindow::acknowledge_key_presses(std::uint32_t delivered){impl_->keyboard_.acknowledge(delivered);}
void NativeWindow::begin_text_input(std::wstring description,std::wstring initial,unsigned limit){
    {
        std::lock_guard lock(impl_->mutex_);
        impl_->text_description_=std::move(description);
        impl_->text_initial_=std::move(initial);
        impl_->text_limit_=limit;
        impl_->text_result_.reset();
    }
    impl_->post(Request::Text);
}
std::optional<NativeWindow::TextInput> NativeWindow::text_input_result(){
    std::lock_guard lock(impl_->mutex_);
    auto result=std::move(impl_->text_result_);
    impl_->text_result_.reset();
    return result;
}
void NativeWindow::request_menu(){impl_->post(Request::Menu);}
void NativeWindow::set_online_handler(OnlineHandler handler){
    std::lock_guard lock(impl_->mutex_);
    impl_->online_handler_=std::move(handler);
}
NativeWindow::Latency NativeWindow::take_latency(){
    std::lock_guard lock(impl_->mutex_);
    return std::exchange(impl_->latency_,Latency{});
}
bool NativeWindow::fullscreen() const{return impl_->fullscreen_.load();}
void NativeWindow::set_fullscreen(bool on){impl_->post(on?Request::Fullscreen:Request::Window);}
std::string NativeWindow::presenter_name() const{
    std::lock_guard lock(impl_->mutex_);
    return impl_->presenter_;
}
void NativeWindow::present_swap(std::vector<std::uint32_t>& pixels,unsigned width,unsigned height,bool new_frame,std::uint64_t input_us){
    if(new_frame)frames_submitted_.fetch_add(1,std::memory_order_relaxed);
    {
        std::lock_guard lock(impl_->mutex_);
        std::swap(impl_->pending_pixels_,pixels);
        impl_->pending_compose_={};
        impl_->pending_width_=width;
        impl_->pending_height_=height;
        impl_->pending_frame_=true;
        if(new_frame && input_us){
            const auto now=host_us();
            const auto spent=now>input_us?now-input_us:0;
            ++impl_->latency_.frames;
            impl_->latency_.total_us+=spent;
            impl_->latency_.max_us=std::max(impl_->latency_.max_us,spent);
        }
    }
    impl_->wake();
}
void NativeWindow::present_compose(Compose compose,unsigned width,unsigned height,bool new_frame,std::uint64_t input_us){
    if(!compose)return;
    if(new_frame)frames_submitted_.fetch_add(1,std::memory_order_relaxed);
    {
        std::lock_guard lock(impl_->mutex_);
        impl_->pending_compose_=std::move(compose);
        impl_->pending_width_=width;
        impl_->pending_height_=height;
        impl_->pending_frame_=true;
        if(new_frame && input_us){
            const auto now=host_us();
            const auto spent=now>input_us?now-input_us:0;
            ++impl_->latency_.frames;
            impl_->latency_.total_us+=spent;
            impl_->latency_.max_us=std::max(impl_->latency_.max_us,spent);
        }
    }
    impl_->wake();
}
}
