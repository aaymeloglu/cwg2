#include <catch2/catch_test_macros.hpp>

#include <SDL_keycode.h>

#include "shell/input_util.h"

using namespace cwg2;

TEST_CASE("isAdvanceKey accepts ordinary keydowns") {
    CHECK(isAdvanceKey(SDLK_RETURN, false));
    CHECK(isAdvanceKey(SDLK_SPACE, false));
    CHECK(isAdvanceKey(SDLK_ESCAPE, false));
    CHECK(isAdvanceKey(SDLK_a, false));
    CHECK(isAdvanceKey(SDLK_LEFT, false));
}

TEST_CASE("isAdvanceKey rejects bare modifier keydowns (screenshot chord)") {
    // ⌘⇧4 fires LGUI/LSHIFT keydowns on their own — none may skip/advance.
    for (int k : {SDLK_LSHIFT, SDLK_RSHIFT, SDLK_LCTRL, SDLK_RCTRL, SDLK_LALT,
                  SDLK_RALT, SDLK_LGUI, SDLK_RGUI, SDLK_CAPSLOCK, SDLK_MODE}) {
        INFO("keycode " << k);
        CHECK_FALSE(isAdvanceKey(k, false));
    }
}

TEST_CASE("isAdvanceKey rejects key auto-repeat regardless of key") {
    CHECK_FALSE(isAdvanceKey(SDLK_RETURN, true));
    CHECK_FALSE(isAdvanceKey(SDLK_SPACE, true));
}
