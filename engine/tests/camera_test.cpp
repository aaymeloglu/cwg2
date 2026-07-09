#include <catch2/catch_test_macros.hpp>

#include "battle/camera.h"
#include "battle/hex_geometry.h"

using namespace cwg2;

TEST_CASE("camera clamps at all four edges") {
    Camera cam(25, 20);
    cam.scrollTo(-5, -5);
    REQUIRE(cam.scrollCol() >= 0);
    REQUIRE(cam.scrollRow() >= 0);
    cam.scrollTo(999, 999);
    REQUIRE(cam.scrollCol() <= cam.maxScrollCol());
    REQUIRE(cam.scrollRow() <= cam.maxScrollRow());
    // scroll steps move exactly one hex per call
    int c = cam.scrollCol();
    cam.scrollBy(-1, 0);
    REQUIRE(cam.scrollCol() == c - 1);
}

TEST_CASE("camera pixelOffset follows the state_SetMapScroll formulas") {
    Camera cam(30, 30);
    cam.scrollTo(0, 0);
    REQUIRE(cam.pixelOffsetX() == 0);
    REQUIRE(cam.pixelOffsetY() == 0);

    cam.scrollTo(4, 3);
    // g_ScrollPixelX = kXPitch*scrollCol - kCenterX (kCenterX pinned to 0 for now)
    REQUIRE(cam.pixelOffsetX() == HexGeometry::kXPitch * 4);
    // g_ScrollPixelY = kYHalf*scrollRow*2 - kCenterY
    REQUIRE(cam.pixelOffsetY() == HexGeometry::kYHalf * 3 * 2);
}

TEST_CASE("camera scrollBy composes with scrollTo's clamping") {
    Camera cam(10, 10);
    cam.scrollTo(cam.maxScrollCol(), cam.maxScrollRow());
    cam.scrollBy(100, 100);  // should clamp, not overflow past max
    REQUIRE(cam.scrollCol() == cam.maxScrollCol());
    REQUIRE(cam.scrollRow() == cam.maxScrollRow());

    cam.scrollTo(0, 0);
    cam.scrollBy(-100, -100);  // should clamp at 0, not go negative
    REQUIRE(cam.scrollCol() == 0);
    REQUIRE(cam.scrollRow() == 0);
}

TEST_CASE("a tiny map still yields non-negative, well-ordered scroll bounds") {
    Camera cam(1, 1);
    REQUIRE(cam.maxScrollCol() >= 0);
    REQUIRE(cam.maxScrollRow() >= 0);
    cam.scrollTo(0, 0);
    REQUIRE(cam.scrollCol() == 0);
    REQUIRE(cam.scrollRow() == 0);
}
