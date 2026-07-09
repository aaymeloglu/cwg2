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

TEST_CASE("visibleHexRange bounds are pixel-derived and pinned for a known camera") {
    // Values below are computed independently from the same screenX/screenY
    // formulas camera.cpp uses (kXPitch=53/kYHalf=30/kCellW=70/kCellH=60,
    // kOriginBias=-5, kCenterX=kCenterY=0), not copied from the
    // implementation — this is the regression pin for the coverage fix (a
    // symmetric halfSpan guess previously gave {0,8,0,5} here, well short of
    // the map's actual on-screen reach).
    Camera cam(30, 30);
    cam.scrollTo(0, 0);
    auto r0 = cam.visibleHexRange(0);
    REQUIRE(r0.colLo == 0);
    REQUIRE(r0.colHi == 12);
    REQUIRE(r0.rowLo == 0);
    REQUIRE(r0.rowHi == 9);

    cam.scrollTo(10, 10);
    auto r1 = cam.visibleHexRange(0);
    REQUIRE(r1.colLo == 9);
    REQUIRE(r1.colHi == 22);
    REQUIRE(r1.rowLo == 9);
    REQUIRE(r1.rowHi == 19);
}

TEST_CASE("a tiny map still yields non-negative, well-ordered scroll bounds") {
    Camera cam(1, 1);
    REQUIRE(cam.maxScrollCol() >= 0);
    REQUIRE(cam.maxScrollRow() >= 0);
    cam.scrollTo(0, 0);
    REQUIRE(cam.scrollCol() == 0);
    REQUIRE(cam.scrollRow() == 0);
}
