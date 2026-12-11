#include <catch2/catch_test_macros.hpp>

#include <SDL.h>
#include <SDL_keycode.h>
#include <SDL_mouse.h>

#include <vector>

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

TEST_CASE("Stage 55 #290: only a left press skips a movie (00404510 stops on 0x201, 0x100, 0x102)", "[stage55]") {
    CHECK(isMovieSkipButton(SDL_BUTTON_LEFT));
    for (int b : {SDL_BUTTON_RIGHT, SDL_BUTTON_MIDDLE, SDL_BUTTON_X1, SDL_BUTTON_X2}) {
        CAPTURE(b);
        CHECK_FALSE(isMovieSkipButton(b));
    }
}

TEST_CASE("Stage 55 #294: discardQueuedInput drops queued key and button events and keeps motion and the wheel",
          "[stage55]") {
    REQUIRE(SDL_InitSubSystem(SDL_INIT_EVENTS) == 0);
    SDL_FlushEvents(SDL_FIRSTEVENT, SDL_LASTEVENT);
    // No SDL_TEXTINPUT: sdl2-compat crashes pushing one without a window. It lies inside the
    // SDL_KEYDOWN..SDL_TEXTINPUT range the keys are flushed with.
    for (Uint32 type : {Uint32(SDL_KEYDOWN), Uint32(SDL_KEYUP), Uint32(SDL_MOUSEBUTTONDOWN),
                        Uint32(SDL_MOUSEBUTTONUP), Uint32(SDL_MOUSEMOTION), Uint32(SDL_MOUSEWHEEL)}) {
        SDL_Event e{};
        e.type = type;
        REQUIRE(SDL_PushEvent(&e) == 1);
    }
    discardQueuedInput();
    std::vector<Uint32> left;
    SDL_Event e;
    while (SDL_PollEvent(&e))
        if (e.type == SDL_KEYDOWN || e.type == SDL_KEYUP || e.type == SDL_TEXTINPUT ||
            (e.type >= SDL_MOUSEMOTION && e.type <= SDL_MOUSEWHEEL))
            left.push_back(e.type);
    SDL_QuitSubSystem(SDL_INIT_EVENTS);
    CHECK(left == std::vector<Uint32>{SDL_MOUSEMOTION, SDL_MOUSEWHEEL});
}

TEST_CASE("Stage 55 #290: pollSkipEvents skips on a left press and not on a right or middle one", "[stage55]") {
    REQUIRE(SDL_InitSubSystem(SDL_INIT_EVENTS) == 0);
    SDL_FlushEvents(SDL_FIRSTEVENT, SDL_LASTEVENT);
    auto pressSkips = [](Uint8 button) {
        SDL_Event e{};
        e.type = SDL_MOUSEBUTTONDOWN;
        e.button.button = button;
        REQUIRE(SDL_PushEvent(&e) == 1);
        bool quit = false;
        const bool skip = pollSkipEvents(quit);
        CHECK_FALSE(quit);
        return skip;
    };
    CHECK_FALSE(pressSkips(SDL_BUTTON_RIGHT));
    CHECK_FALSE(pressSkips(SDL_BUTTON_MIDDLE));
    CHECK(pressSkips(SDL_BUTTON_LEFT));
    SDL_QuitSubSystem(SDL_INIT_EVENTS);
}
