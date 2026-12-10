#include <catch2/catch_test_macros.hpp>

#include <SDL_keycode.h>
#include <SDL_mouse.h>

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

TEST_CASE("Stage 52 #271: mouseButtonEvent maps the left and right buttons with their release, and drops the rest",
          "[stage52]") {
    const auto leftDown = mouseButtonEvent(true, SDL_BUTTON_LEFT, 10, 20, 1);
    REQUIRE(leftDown);
    CHECK(leftDown->type == UiEvent::MouseDown);
    CHECK_FALSE(leftDown->rightButton);
    CHECK(leftDown->x == 10);
    CHECK(leftDown->y == 20);
    CHECK_FALSE(leftDown->isDouble);
    CHECK(mouseButtonEvent(true, SDL_BUTTON_LEFT, 0, 0, 2)->isDouble);

    const auto rightUp = mouseButtonEvent(false, SDL_BUTTON_RIGHT, 3, 4, 1);
    REQUIRE(rightUp);
    CHECK(rightUp->type == UiEvent::MouseUp);
    CHECK(rightUp->rightButton);  // the release keeps its button
    CHECK(mouseButtonEvent(true, SDL_BUTTON_RIGHT, 0, 0, 1)->rightButton);
    CHECK_FALSE(mouseButtonEvent(false, SDL_BUTTON_LEFT, 0, 0, 1)->rightButton);

    // No window procedure handles 0x207..0x209: a middle or X press or release is not an event.
    for (int b : {SDL_BUTTON_MIDDLE, SDL_BUTTON_X1, SDL_BUTTON_X2}) {
        CAPTURE(b);
        CHECK_FALSE(mouseButtonEvent(true, b, 0, 0, 1));
        CHECK_FALSE(mouseButtonEvent(false, b, 0, 0, 1));
    }
}
