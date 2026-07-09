#include <catch2/catch_test_macros.hpp>

#include "ui/scrollbar.h"

using namespace cwg2;

TEST_CASE("scrollbar maps position to range and clamps") {
    ScrollBar sb({620, 40, 16, 200}, /*vertical=*/true);
    sb.setRange(0, 100, /*page=*/10);
    REQUIRE(sb.value() == 0);
    sb.setValue(55);
    REQUIRE(sb.value() == 55);
    sb.setValue(1000);
    REQUIRE(sb.value() == 100);
    sb.setValue(-5);
    REQUIRE(sb.value() == 0);
}

TEST_CASE("arrow clicks step by 1, track clicks page") {
    int changed = 0;
    ScrollBar sb({620, 40, 16, 200}, true);
    sb.setRange(0, 100, 10);
    sb.onChange = [&](int) { ++changed; };
    sb.handleEvent(UiEvent::mouseDown(628, 235));  // bottom arrow (y 224..239)
    sb.handleEvent(UiEvent::mouseUp(628, 235));
    REQUIRE(sb.value() == 1);
    sb.handleEvent(UiEvent::mouseDown(628, 200));  // track below thumb
    sb.handleEvent(UiEvent::mouseUp(628, 200));
    REQUIRE(sb.value() == 11);  // paged
    REQUIRE(changed == 2);
}

TEST_CASE("thumb drag maps position to value; clamped end fires no onChange") {
    int changed = 0;
    ScrollBar sb({620, 40, 16, 200}, true);
    sb.setRange(0, 100, 10);
    sb.onChange = [&](int) { ++changed; };
    sb.handleEvent(UiEvent::mouseDown(628, 60));   // grab thumb near its top edge
    REQUIRE(changed == 0);                          // grabbing doesn't move value
    sb.handleEvent(UiEvent::mouseMove(628, 120));   // drag down
    REQUIRE(sb.value() > 0);
    REQUIRE(sb.value() < 100);
    REQUIRE(changed >= 1);
    sb.handleEvent(UiEvent::mouseMove(628, 400));   // past the bottom → clamp 100
    REQUIRE(sb.value() == 100);
    int atClamp = changed;
    sb.handleEvent(UiEvent::mouseMove(628, 460));   // still past bottom, value unchanged
    REQUIRE(changed == atClamp);                     // no spurious onChange
    sb.handleEvent(UiEvent::mouseUp(628, 460));
}

// Horizontal path (the Options speed sliders, du rects 0x435/0x436). Before
// Task 20 only the vertical axis was exercised; the arrow/track/drag geometry
// all runs through coordOf's x branch here.
TEST_CASE("horizontal scrollbar: arrows step, track pages along the x axis") {
    int changed = 0;
    ScrollBar sb({100, 300, 200, 16}, /*vertical=*/false);
    sb.setRange(0, 100, 10);
    sb.onChange = [&](int) { ++changed; };
    sb.handleEvent(UiEvent::mouseDown(292, 308));  // right arrow (x 284..300)
    sb.handleEvent(UiEvent::mouseUp(292, 308));
    REQUIRE(sb.value() == 1);
    sb.handleEvent(UiEvent::mouseDown(105, 308));   // left arrow (x 100..116)
    sb.handleEvent(UiEvent::mouseUp(105, 308));
    REQUIRE(sb.value() == 0);
    sb.handleEvent(UiEvent::mouseDown(260, 308));   // track right of thumb
    sb.handleEvent(UiEvent::mouseUp(260, 308));
    REQUIRE(sb.value() == 10);                       // paged +10
    REQUIRE(changed == 3);
}

TEST_CASE("horizontal scrollbar: thumb drag maps x to value and clamps") {
    ScrollBar sb({100, 300, 200, 16}, /*vertical=*/false);
    sb.setRange(0, 100, 10);
    sb.handleEvent(UiEvent::mouseDown(120, 308));    // grab thumb near left edge
    sb.handleEvent(UiEvent::mouseMove(200, 308));    // drag right
    REQUIRE(sb.value() > 0);
    REQUIRE(sb.value() < 100);
    sb.handleEvent(UiEvent::mouseMove(400, 308));    // past the right end → clamp
    REQUIRE(sb.value() == 100);
    sb.handleEvent(UiEvent::mouseUp(400, 308));
}
