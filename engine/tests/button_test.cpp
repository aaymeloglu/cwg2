#include <catch2/catch_test_macros.hpp>

#include "ui/button.h"

using namespace cwg2;

TEST_CASE("click fires on down+up inside; not on up outside") {
    int fired = 0;
    Button b({10, 10, 50, 20}, "OK", [&] { ++fired; });
    b.handleEvent(UiEvent::mouseDown(15, 15));
    REQUIRE(b.pressed());
    b.handleEvent(UiEvent::mouseUp(15, 15));
    REQUIRE(fired == 1);
    b.handleEvent(UiEvent::mouseDown(15, 15));
    b.handleEvent(UiEvent::mouseUp(200, 200));  // capture routes it here; outside = no fire
    REQUIRE(fired == 1);
    REQUIRE(!b.pressed());
}

TEST_CASE("Space/Enter fire when focused; disabled button never fires") {
    int fired = 0;
    Button b({0, 0, 10, 10}, "Go", [&] { ++fired; });
    b.focused = true;
    b.handleEvent(UiEvent::key(UiKey::Space));
    b.handleEvent(UiEvent::key(UiKey::Enter));
    REQUIRE(fired == 2);
    b.enabled = false;
    b.handleEvent(UiEvent::key(UiKey::Space));
    b.handleEvent(UiEvent::mouseDown(5, 5));
    b.handleEvent(UiEvent::mouseUp(5, 5));
    REQUIRE(fired == 2);
}

TEST_CASE("focusable() is false when disabled or invisible") {
    Button b({0, 0, 10, 10}, "X", [] {});
    REQUIRE(b.focusable());
    b.enabled = false;
    REQUIRE(!b.focusable());
    b.enabled = true;
    b.visible = false;
    REQUIRE(!b.focusable());
}
