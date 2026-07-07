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
