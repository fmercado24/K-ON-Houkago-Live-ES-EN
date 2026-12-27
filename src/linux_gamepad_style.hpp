#pragma once
// Layout of an SDL gamepad, shared by the Linux game window and launcher.
#include "native_gamepad_reports.hpp"
#include <SDL3/SDL.h>

namespace kon {
// SDL reports buttons by position; the PSP buttons follow the same rules as
// the Windows hub (native_gamepad_reports.hpp): the bottom face button is
// Cross and the right one Circle, except on Xbox-style pads, where A (bottom)
// confirms like the game's Circle and B goes back.
inline InputStyle sdl_gamepad_style(SDL_Gamepad* pad){
    switch(SDL_GetGamepadType(pad)){
    case SDL_GAMEPAD_TYPE_PS3:
    case SDL_GAMEPAD_TYPE_PS4:
    case SDL_GAMEPAD_TYPE_PS5:
        return InputStyle::PlayStation;
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
        return InputStyle::Nintendo;
    default:
        // Xbox pads and everything SDL maps to the standard layout (Steam Deck
        // and Steam Input among them) have A at the bottom.
        return InputStyle::Xbox;
    }
}
}
