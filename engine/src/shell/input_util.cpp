#include "shell/input_util.h"

#include <SDL_keycode.h>

namespace cwg2 {

bool isAdvanceKey(int sdlKeycode, bool isRepeat) {
    if (isRepeat) return false;
    switch (sdlKeycode) {
        case SDLK_LSHIFT:
        case SDLK_RSHIFT:
        case SDLK_LCTRL:
        case SDLK_RCTRL:
        case SDLK_LALT:
        case SDLK_RALT:
        case SDLK_LGUI:
        case SDLK_RGUI:
        case SDLK_CAPSLOCK:
        case SDLK_MODE:
            return false;
        default:
            return true;
    }
}

}  // namespace cwg2
