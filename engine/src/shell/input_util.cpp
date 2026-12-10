#include "shell/input_util.h"

#include <SDL.h>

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

bool isShellMouseButton(int sdlButton) { return sdlButton == SDL_BUTTON_LEFT || sdlButton == SDL_BUTTON_RIGHT; }

std::optional<UiEvent> mouseButtonEvent(bool down, int sdlButton, int x, int y, int clicks) {
    if (!isShellMouseButton(sdlButton)) return std::nullopt;
    const bool right = sdlButton == SDL_BUTTON_RIGHT;
    if (!down) return UiEvent::mouseUp(x, y, right);
    UiEvent ev = UiEvent::mouseDown(x, y, right);
    ev.isDouble = clicks >= 2;
    return ev;
}

bool pollSkipEvents(bool& quitRequested) {
    bool skip = false;
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        switch (e.type) {
            case SDL_QUIT:
                quitRequested = true;
                skip = true;
                break;
            case SDL_KEYDOWN:
                // A bare modifier or auto-repeat is not a real skip — a
                // ⌘⇧4 screenshot chord must not cut the movie (isAdvanceKey).
                if (isAdvanceKey(e.key.keysym.sym, e.key.repeat)) skip = true;
                break;
            case SDL_MOUSEBUTTONDOWN:
                // Middle and X presses are dropped as in the app loop (mouseButtonEvent).
                if (isShellMouseButton(e.button.button)) skip = true;
                break;
            default:
                break;
        }
    }
    return skip;
}

}  // namespace cwg2
