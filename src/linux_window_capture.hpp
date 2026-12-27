#pragma once
// Diagnostics for the Linux windows: with KON_WINDOW_SCREENSHOT=<file.bmp>
// the launcher and the game save what they draw (at most once a second), so
// automated tests can check the window without a person looking at it.
#include <SDL3/SDL.h>
#include <cstdlib>

namespace kon {
// Call between drawing and SDL_RenderPresent.
inline void capture_window_if_asked(SDL_Renderer* renderer){
    static const char* file=std::getenv("KON_WINDOW_SCREENSHOT");
    static Uint64 last_ms=0;
    if(file==nullptr || *file=='\0')return;
    const Uint64 now=SDL_GetTicks();
    if(last_ms!=0 && now-last_ms<1000)return;
    last_ms=now;
    SDL_Surface* surface=SDL_RenderReadPixels(renderer,nullptr);
    if(surface==nullptr)return;
    SDL_SaveBMP(surface,file);
    SDL_DestroySurface(surface);
}
}
