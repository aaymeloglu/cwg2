#include <catch2/catch_test_macros.hpp>

#include "battle/camera.h"
#include "battle/hex_geometry.h"

using namespace cwg2;

TEST_CASE("hex absolute coordinates follow the 53/30 stagger") {
    REQUIRE(HexGeometry::absX(0) == 0);
    REQUIRE(HexGeometry::absX(1) == 53);
    REQUIRE(HexGeometry::absX(10) == 530);
    // row pitch 60; odd columns offset by 30 (PARITY CONFIRMED empirically,
    // Stage 5 Task 7 Step 6 — see hex_geometry.h).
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

TEST_CASE("pixelToHex covers every viewport pixel, including the corners") {
    // Regression test for the blind strip a symmetric halfSpan-based scan
    // window left uncovered along the viewport's right/bottom edges (a real
    // defect caught in review): every point in the 640x480 viewport must
    // resolve to some hex.
    //
    // Scrolled to the map's true top-left corner (0,0) — Task 12's ±0xf/+10
    // slack plus the row=-1/col=-1 edge fallback (hex_geometry.h) now close
    // the staggered-board top-left notch this test used to have to scroll
    // away from (half the columns, the ones offset +30, don't have a cell
    // body reaching y=0 under strict 70x60 containment alone).
    Camera cam(40, 40);
    cam.scrollTo(0, 0);
    REQUIRE(pixelToHex(cam, 0, 0).has_value());
    REQUIRE(pixelToHex(cam, 639, 0).has_value());
    REQUIRE(pixelToHex(cam, 0, 479).has_value());
    REQUIRE(pixelToHex(cam, 639, 479).has_value());
    for (int y = 0; y < 480; y += 20) {
        for (int x = 0; x < 640; x += 20) {
            INFO("x=" << x << " y=" << y);
            REQUIRE(pixelToHex(cam, x, y).has_value());
        }
    }
}

TEST_CASE("pixelToHex slack: a pixel just outside strict containment still hits, "
         "asymmetrically") {
    // input_PixelToHex's own -0xf(near)/+10(far) slack (hex_geometry.h):
    // wider on the top-left edge than the bottom-right one.
    Camera cam(30, 30);
    cam.scrollTo(10, 10);
    const ScreenXY s = hexToScreen(cam, 12, 10);  // col 12 even, no stagger

    // Strict containment would miss all four of these; the slack recovers
    // them.
    CHECK(pixelToHex(cam, s.x - 14, s.y + 30).has_value());               // 14px left of the body
    CHECK(pixelToHex(cam, s.x + HexGeometry::kCellW + 9, s.y + 30).has_value());  // 9px right
    CHECK(pixelToHex(cam, s.x + 35, s.y - 14).has_value());               // 14px above
    CHECK(pixelToHex(cam, s.x + 35, s.y + HexGeometry::kCellH + 9).has_value());  // 9px below

    // Beyond the far (bottom-right) edge's own +10 slack, a pixel misses
    // outright on an isolated single-hex map: unlike the near (top-left)
    // edge, there is no south/east virtual-cell fallback (input_PixelToHex
    // only ever softens north/west — hex_geometry.h), so nothing recovers it.
    Camera isolated(1, 1);
    isolated.scrollTo(0, 0);
    const ScreenXY origin = hexToScreen(isolated, 0, 0);
    CHECK_FALSE(
        pixelToHex(isolated, origin.x + HexGeometry::kCellW + 10, origin.y + 30).has_value());
    CHECK_FALSE(
        pixelToHex(isolated, origin.x + 35, origin.y + HexGeometry::kCellH + 10).has_value());
}

TEST_CASE("pixelToHex resolves overlapping slack by nearest cell center") {
    // Two adjacent even columns' slack-inflated bodies overlap in the gap
    // between them; a pixel dropped exactly on the boundary between two
    // candidates must resolve to whichever cell's CENTER it's actually
    // closer to (input_HitTestUnitsAtPixel's own resolution — hex_geometry.h),
    // not "first in scan order".
    Camera cam(30, 30);
    cam.scrollTo(10, 10);
    const ScreenXY s12 = hexToScreen(cam, 12, 10);
    const ScreenXY s13 = hexToScreen(cam, 13, 10);

    // A pixel 2px past col 13's own left edge (well inside col 13's body,
    // but also inside col 12's slack overhang) must resolve to col 13 — its
    // own true home — not col 12, even though col 12 is scanned first
    // (col-major inner loop, ascending).
    auto hit = pixelToHex(cam, s13.x + 2, s13.y + 30);
    REQUIRE(hit.has_value());
    CHECK(hit->col == 13);
    CHECK(hit->row == 10);
}

TEST_CASE("pixelToHex: west and north virtual-edge candidates never both apply to the "
         "same pixel (their scan order, though corrected to match 004748d0, is "
         "currently inert)") {
    // 004748d0's own edge-fallback processes its col=-1 (WEST) table BEFORE
    // its row=-1 (NORTH) one (re-derived directly from the shard during Task
    // 12's spec review, correcting an earlier version of this port that had
    // the two swapped — see hex_geometry.h's own citation). This test can't
    // pin that order with a same-pixel scan-order TIE, because no such tie
    // is constructible: under this port's pinned geometry, a west
    // candidate's slack body and a north candidate's slack body are
    // ALWAYS disjoint. At their closest possible approach (col=-1,row=0 vs
    // row=-1,col=0 — every other index pair is farther apart, verified by
    // sweeping scrollCol/scrollRow x0..7 and the row/col index x0..19
    // during review), the two slack-inflated y-ranges are exactly
    // (10,95) and (-80,5) relative to the same origin — a fixed, unbridgeable
    // 5px gap (95's near-neighbour would need to start below 5, but starts
    // at 10). This test pins that gap directly: the pixel sitting in it
    // resolves to NEITHER virtual candidate.
    Camera cam(5, 5);
    cam.scrollTo(0, 0);
    const ScreenXY west = hexToScreen(cam, -1, 0);
    const ScreenXY north = hexToScreen(cam, 0, -1);

    // West's own near-edge slack boundary (y = west.y - 15, exclusive) and
    // north's own far-edge slack boundary (y = north.y + kCellH + 10,
    // exclusive) are respectively 10 and 5 relative to a shared origin here
    // — the pixel at y=7, squarely in the 5px gap between them, must miss
    // both (and, on this isolated 5x5 map far from any other geometry, miss
    // entirely).
    REQUIRE(west.y - 15 == 10);   // pins the 5px-gap derivation itself
    REQUIRE(north.y + HexGeometry::kCellH + 10 == 5);
    CHECK_FALSE(pixelToHex(cam, west.x + 35, 7).has_value());  // in the gap: no candidate at all

    // Each side of the gap, taken alone, DOES resolve — to its own virtual
    // cell, confirming the fallback logic itself (not just the gap) works.
    auto hitWest = pixelToHex(cam, west.x + 35, west.y + 30);
    REQUIRE(hitWest.has_value());
    CHECK(hitWest->col == -1);
    CHECK(hitWest->row == 0);

    auto hitNorth = pixelToHex(cam, north.x + 35, north.y + 30);
    REQUIRE(hitNorth.has_value());
    CHECK(hitNorth->col == 0);
    CHECK(hitNorth->row == -1);
}
