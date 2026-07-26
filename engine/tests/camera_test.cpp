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
    // Column bounds don't depend on parity and are unchanged by the Stage 7
    // Task 9 hex-parity fix. Row bounds are computed against the reference
    // column's screenY (screenYFor -> HexGeometry::absY), so they shifted
    // by the same corrected parity (own re-derivation, camera.cpp's
    // screenYFor).
    Camera cam(30, 30);
    cam.scrollTo(0, 0);
    auto r0 = cam.visibleHexRange(0);
    REQUIRE(r0.colLo == 0);
    REQUIRE(r0.colHi == 12);
    REQUIRE(r0.rowLo == 0);
    REQUIRE(r0.rowHi == 8);

    cam.scrollTo(10, 10);
    auto r1 = cam.visibleHexRange(0);
    REQUIRE(r1.colLo == 9);
    REQUIRE(r1.colHi == 22);
    REQUIRE(r1.rowLo == 8);
    REQUIRE(r1.rowHi == 18);
}

TEST_CASE("a tiny map still yields non-negative, well-ordered scroll bounds") {
    Camera cam(1, 1);
    REQUIRE(cam.maxScrollCol() >= 0);
    REQUIRE(cam.maxScrollRow() >= 0);
    cam.scrollTo(0, 0);
    REQUIRE(cam.scrollCol() == 0);
    REQUIRE(cam.scrollRow() == 0);
}

TEST_CASE("maxScrollCol/Row are CODE-EXACT mapDimension-minus-halfSpan (render_ClampViewport)",
         "[camera]") {
    // Round-3 Item 3 (rail render-debug) regression pin: an earlier version
    // of Camera's constructor pixel-searched for the largest scroll at which
    // the map's last row still reached the FULL 480px screen -- wrong, since
    // 115px of that is the battle HUD's own bottom bar (battle_hud.cpp's
    // kBarY=365), not scrollable map. That let the camera scroll bottom-edge
    // map content (e.g. BULL1's Manassas Gap RR rail line, hex(21,49)-
    // (28,54)) down under the bar, or for odd-parity columns near the map's
    // last row, entirely off the 480px framebuffer where nothing could ever
    // draw it. camera.h's own kHalfSpanX/Y=13/7 citation has the disassembly
    // trail (fresh Ghidra chase, this task) for these exact numbers.
    Camera cam(80, 55);  // BULL1's own dimensions
    CHECK(cam.maxScrollCol() == 80 - Camera::kHalfSpanX);
    CHECK(cam.maxScrollRow() == 55 - Camera::kHalfSpanY);
}

TEST_CASE("bottom-edge map content scrolls fully above the HUD bar at max scroll", "[camera]") {
    // The actual bug this task found and fixed: BEFORE the fix, BULL1's real
    // hex(25,52) (part of the disconnected-looking rail line) landed at
    // screen y=385 even at the (then-buggy) max scroll -- 20px INSIDE the
    // 365-480 HUD bar band, invisible behind it. AFTER the fix, the SAME hex
    // must land fully above y=365 (battle_hud.cpp's own kBarY, not directly
    // includable here -- shell/ depends on battle/, not the reverse, so the
    // literal is cited, not shared) at the camera's own new max scroll.
    Camera cam(80, 55);
    cam.scrollTo(cam.maxScrollCol(), cam.maxScrollRow());
    constexpr int kBarY = 365;  // battle_hud.cpp's own kButtonStripY/kBarY citation
    const ScreenXY pos = hexToScreen(cam, 25, 52);
    CHECK(pos.y + HexGeometry::kCellH <= kBarY);
}
