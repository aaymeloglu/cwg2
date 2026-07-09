#include <catch2/catch_test_macros.hpp>

#include "battle/camera.h"
#include "battle/hex_geometry.h"

using namespace cwg2;

TEST_CASE("hex absolute coordinates follow the 53/30 stagger") {
    REQUIRE(HexGeometry::absX(0) == 0);
    REQUIRE(HexGeometry::absX(1) == 53);
    REQUIRE(HexGeometry::absX(10) == 530);
    // row pitch 60; odd columns offset by 30 (PARITY VERIFY in hex_geometry.h
    // — keep in sync if Task 13's fidelity pass flips the parity read).
    REQUIRE(HexGeometry::absY(0, 0) == 0);
    REQUIRE(HexGeometry::absY(0, 1) == 60);
    REQUIRE(HexGeometry::absY(1, 0) == 30);
    REQUIRE(HexGeometry::absY(1, 1) == 90);
}

TEST_CASE("hexId split matches col*100+row") {
    REQUIRE(HexGeometry::colOf(102) == 1);
    REQUIRE(HexGeometry::rowOf(102) == 2);
    REQUIRE(HexGeometry::colOf(0) == 0);
    REQUIRE(HexGeometry::rowOf(0) == 0);
    REQUIRE(HexGeometry::colOf(2503) == 25);
    REQUIRE(HexGeometry::rowOf(2503) == 3);
}

TEST_CASE("hexToScreen applies the camera pixel offset and the -5 origin bias") {
    Camera cam(30, 30);
    cam.scrollTo(0, 0);
    auto origin = hexToScreen(cam, 0, 0);
    REQUIRE(origin.x == -5);
    REQUIRE(origin.y == -5);

    cam.scrollTo(10, 10);
    auto s = hexToScreen(cam, 12, 9);
    // absX(12) - pixelOffsetX() - 5 = 636 - 530 - 5
    REQUIRE(s.x == 636 - 530 - 5);
    // absY(12,9) - pixelOffsetY() - 5 = 540 - 600 - 5 (col 12 is even: no +30)
    REQUIRE(s.y == 540 - 600 - 5);
}

TEST_CASE("pixelToHex inverts hexToScreen inside the cell body") {
    Camera cam(/*mapCols=*/30, /*mapRows=*/30);
    cam.scrollTo(10, 10);
    auto [sx, sy] = hexToScreen(cam, 12, 9);
    auto hit = pixelToHex(cam, sx + 35, sy + 30);  // cell centre
    REQUIRE(hit.has_value());
    REQUIRE(hit->col == 12);
    REQUIRE(hit->row == 9);

    // and the neighbouring hex's centre resolves to itself, not hex (12,9)
    auto [sx2, sy2] = hexToScreen(cam, 13, 9);
    auto hit2 = pixelToHex(cam, sx2 + 35, sy2 + 30);
    REQUIRE(hit2.has_value());
    REQUIRE(hit2->col == 13);
    REQUIRE(hit2->row == 9);
}

TEST_CASE("pixelToHex misses return nullopt outside the map") {
    Camera cam(5, 5);
    cam.scrollTo(0, 0);
    // Far off-screen in both directions, well past any cell body.
    REQUIRE_FALSE(pixelToHex(cam, -10000, -10000).has_value());
    REQUIRE_FALSE(pixelToHex(cam, 10000, 10000).has_value());
}
