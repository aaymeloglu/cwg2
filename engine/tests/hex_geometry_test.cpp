#include <catch2/catch_test_macros.hpp>

#include <cstdlib>

#include "battle/camera.h"
#include "battle/hex_geometry.h"
#include "rules/movement.h"

using namespace cwg2;

TEST_CASE("hex absolute coordinates follow the 53/30 stagger") {
    REQUIRE(HexGeometry::absX(0) == 0);
    REQUIRE(HexGeometry::absX(1) == 53);
    REQUIRE(HexGeometry::absX(10) == 530);
    // row pitch 60; EVEN columns offset by 30 (PARITY CORRECTED, Stage 7
    // Task 9 hex-parity reconciliation — supersedes the Stage 5 Task 7 Step
    // 6 "ODD columns" pin; see hex_geometry.h's full derivation).
    REQUIRE(HexGeometry::absY(0, 0) == 30);
    REQUIRE(HexGeometry::absY(0, 1) == 90);
    REQUIRE(HexGeometry::absY(1, 0) == 0);
    REQUIRE(HexGeometry::absY(1, 1) == 60);
}

// PERMANENT [INV], added Stage 7 Task 9 (hex-parity reconciliation): the
// game-logic neighbor table (rules/movement.cpp's hexNeighbors) and the
// rendering stagger (HexGeometry::absX/absY) are two INDEPENDENTLY derived
// systems that must agree on which hexes are visually adjacent -- exactly
// the invariant that silently broke for the length of Stage 5-7 (hexNeighbors
// and HexGeometry disagreed on column parity; every "neighbor" two columns
// apart in the wrong direction actually rendered a full extra half-row away,
// and one direction's diagonal neighbor rendered at the SAME pixel row as its
// origin). Nothing in the old suite tied the two systems together, so the
// mismatch shipped through three stages undetected until a real captured
// attack (combat.md "THE 6931 ADJACENCY FINDING") exposed it structurally.
// This test would have caught it on day one: for every hex in a sweep and
// every one of its 6 hexNeighbors, the screen-pixel delta (via the SAME
// absX/absY formula hexToScreen itself uses) must be exactly one of the six
// legal staggered-hex step vectors -- never 0 (an accidental same-pixel
// overlap) and never a doubled step (the two-parities-disagree symptom).
TEST_CASE("[INV] hexNeighbors and HexGeometry agree on visual adjacency: every "
          "neighbor hex renders exactly one hex-step away, never overlapping "
          "or double-stepped") {
    constexpr int kXPitch = HexGeometry::kXPitch;  // 53
    constexpr int kYHalf = HexGeometry::kYHalf;    // 30
    for (int col = 0; col < 12; ++col) {
        for (int row = 0; row < 12; ++row) {
            const int ox = HexGeometry::absX(col), oy = HexGeometry::absY(col, row);
            for (const auto& [ncol, nrow] : hexNeighbors(col, row)) {
                const int nx = HexGeometry::absX(ncol), ny = HexGeometry::absY(ncol, nrow);
                const int dx = nx - ox, dy = ny - oy;
                INFO("hex (" << col << "," << row << ") -> neighbor (" << ncol << "," << nrow
                              << "): screen delta (" << dx << "," << dy << ")");
                if (ncol == col) {
                    // Same-column neighbor: a full row-step vertically, no
                    // horizontal shift, parity-independent by construction.
                    CHECK(dx == 0);
                    CHECK(std::abs(dy) == 2 * kYHalf);
                } else {
                    // Diagonal neighbor (adjacent column): exactly one
                    // column-pitch horizontally, and exactly a HALF row-step
                    // vertically -- never 0 (overlap) and never a full/double
                    // row-step (the parity-mismatch symptom this test guards).
                    CHECK(std::abs(dx) == kXPitch);
                    CHECK(std::abs(dy) == kYHalf);
                }
            }
        }
    }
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
    // col 0 is even: gets the +30 stagger under the corrected parity, so the
    // origin hex is NOT flush with y=-5 the way col 1 (odd) would be.
    REQUIRE(origin.y == 30 - 5);

    cam.scrollTo(10, 10);
    auto s = hexToScreen(cam, 12, 9);
    // absX(12) - pixelOffsetX() - 5 = 636 - 530 - 5
    REQUIRE(s.x == 636 - 530 - 5);
    // absY(12,9) - pixelOffsetY() - 5 = 570 - 600 - 5 (col 12 is even: +30
    // applies under the corrected parity — HexGeometry::absY).
    REQUIRE(s.y == 570 - 600 - 5);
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
    // the two swapped — see hex_geometry.h's own citation).
    //
    // REDERIVED (Stage 7 Task 9 hex-parity reconciliation): under the
    // now-superseded parity, west's and north's slack-inflated bodies sat in
    // a fixed, disjoint 5px y-gap, so no pixel could ever reach both and the
    // west-before-north scan order was provably inert. Under the CORRECTED
    // parity that gap closes — west (col=-1, now the "no +30" side) and
    // north (col=0/row=-1, now the "+30" side) genuinely overlap for a range
    // of pixels near the map's top-left corner (own re-derivation, confirmed
    // by an exhaustive integer sweep of both slack rects). The scan order
    // remains behaviorally inert regardless, but for a DIFFERENT reason now:
    // resolution is nearest-cell-CENTER (input_HitTestUnitsAtPixel,
    // hex_geometry.h), and no pixel in the overlap is an exact tie between
    // the two centers, so order (which only ever breaks exact ties) never
    // gets a chance to matter. This test now pins that overlap-but-still-
    // deterministic behavior directly instead of a disjointness claim.
    Camera cam(5, 5);
    cam.scrollTo(0, 0);
    const ScreenXY west = hexToScreen(cam, -1, 0);
    const ScreenXY north = hexToScreen(cam, 0, -1);
    const ScreenXY westCenter{west.x + HexGeometry::kCellW / 2, west.y + HexGeometry::kCellH / 2};
    const ScreenXY northCenter{north.x + HexGeometry::kCellW / 2,
                                north.y + HexGeometry::kCellH / 2};

    // A pixel at the shared map-origin corner sits inside BOTH candidates'
    // slack bodies now (own re-derivation) but resolves unambiguously to
    // whichever CENTER it's actually closer to — here, north's.
    auto hitNearOrigin = pixelToHex(cam, 0, 0);
    REQUIRE(hitNearOrigin.has_value());
    CHECK(hitNearOrigin->col == 0);
    CHECK(hitNearOrigin->row == -1);

    // A pixel offset toward west's own center, while still inside both
    // slack bodies, resolves to west instead — proving both candidates are
    // live contenders and nearest-center (not scan order) is what decides.
    const int biasedX = (westCenter.x + northCenter.x) / 2 - 10;
    const int biasedY = (westCenter.y + northCenter.y) / 2;
    auto hitWestSide = pixelToHex(cam, biasedX, biasedY);
    REQUIRE(hitWestSide.has_value());
    CHECK(hitWestSide->col == -1);
    CHECK(hitWestSide->row == 0);
}
