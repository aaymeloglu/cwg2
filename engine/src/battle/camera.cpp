#include "battle/camera.h"

#include <algorithm>

#include "battle/hex_geometry.h"

namespace cwg2 {

namespace {

// Screen-centring offsets — the original's g_ScrollCenterX (005f4520) /
// g_ScrollCenterY (005e05e0). CAPTURE-PINNED LATER: derived from the oracle's
// 13-*.png captures (a selected unit's known hex vs. its screen position) at
// Task 10/13 — see re/notes/battlefield.md "Open items". Zero until then;
// nothing in this task's tests depends on their value, only on clamping
// monotonicity and per-call step size.
constexpr int kCenterX = 0;
constexpr int kCenterY = 0;

// Fixed game viewport (every Stage 5 screen surface is 640x480).
constexpr int kViewportW = 640;
constexpr int kViewportH = 480;

// screenX of column `col` when the camera's scroll column is `scrollCol` —
// the x half of hexToScreen, inlined here since visibleHexRange's pixel scan
// (below) needs it without a live Camera reference for the neighbouring-
// column probe. (No longer used by the constructor's maxScrollCol/Row --
// Round-3 Item 3 replaced that pixel search with the code-exact
// mapDimension-minus-halfSpan formula, see the constructor's own citation.)
int screenXFor(int col, int scrollCol) {
    return HexGeometry::kXPitch * (col - scrollCol) + kCenterX + HexGeometry::kOriginBias;
}

int screenYFor(int refCol, int row, int scrollRow) {
    return HexGeometry::absY(refCol, row) - (HexGeometry::kYHalf * scrollRow * 2 - kCenterY) +
           HexGeometry::kOriginBias;
}

}  // namespace

Camera::Camera(int mapCols, int mapRows) : mapCols_(mapCols), mapRows_(mapRows) {
    // render_ClampViewport (0049fde0): maxScrollCol/Row = mapCols/Rows -
    // kHalfSpanX/Y (see kHalfSpanX/Y's own citation, camera.h) -- CODE-EXACT,
    // not a pixel-search approximation.
    //
    // Round-3 Item 3 (rail render-debug): an EARLIER version of this
    // constructor pixel-searched for the largest scrollCol/Row at which the
    // map's last column/row still reaches kViewportW/kViewportH=640/480 --
    // reasonable-looking, but wrong in a way that only bites near the map's
    // BOTTOM edge: it targets the full 480px screen, not accounting for the
    // 115px battle HUD bar (battle_hud.cpp's kBarY=365) painted over the
    // bottom of it every frame. That let the camera scroll rows near the
    // map's bottom edge (e.g. BULL1's Manassas Gap RR rail line, hex(21,49)-
    // (28,54)) down UNDER the bar -- or, for odd-parity columns near the very
    // last row, entirely off the bottom of the 480px framebuffer -- where
    // they can never be drawn, no matter how far the camera scrolls. This
    // reproduced exactly as Andy described it: scrolling along the rail line
    // toward the map's bottom-right corner, segments would simply stop
    // appearing rather than the line staying continuous. A fresh disassembly
    // chase (this task) found the real render_ClampViewport formula uses a
    // SMALLER, explicit viewport-height pair of globals (DAT_005f39a8=30,
    // DAT_005f452c=362 at the battle-open menu-shown state -- summing to 392,
    // not 480) that resolves to exactly the already-pinned kHalfSpanY=7 used
    // elsewhere in this port for camera centring (battle_screen.cpp's
    // FUN_004b7660 citation) -- i.e. the CORRECT fix was already half-known,
    // just not wired into this constructor. This is NOT the same "half-span
    // guess" an even earlier version of this file used and rejected as
    // under-covering the viewport (git history, commit b290634): that guess
    // derived its half-span from naively halving the raw screen dimensions
    // (kViewportW/2, kViewportH/2), landing on 7/4 -- wrong numbers, not a
    // wrong formula shape. kHalfSpanX/Y=13/7 are the CODE-EXACT values (see
    // their own citation), so this doesn't reintroduce that bug: verified via
    // camera_test.cpp's "visibleHexRange bounds are pixel-derived" case
    // (unaffected -- visibleHexRange's own pixel-search scan window, which
    // that earlier fix actually targeted, is untouched by this change) and a
    // new maxScrollRow-specific regression case.
    maxScrollCol_ = std::max(0, mapCols_ - kHalfSpanX);
    maxScrollRow_ = std::max(0, mapRows_ - kHalfSpanY);
}

void Camera::scrollTo(int col, int row) {
    scrollCol_ = std::clamp(col, 0, maxScrollCol_);
    scrollRow_ = std::clamp(row, 0, maxScrollRow_);
}

int Camera::pixelOffsetX() const { return HexGeometry::kXPitch * scrollCol_ - kCenterX; }

int Camera::pixelOffsetY() const { return HexGeometry::kYHalf * scrollRow_ * 2 - kCenterY; }

VisibleHexRange Camera::visibleHexRange(int pad) const {
    // Column bounds: screenX doesn't depend on row/parity, so expand
    // outward from scrollCol_ while the neighbouring 70-wide cell body still
    // intersects [0, kViewportW). screenXFor is monotonic in col, so this
    // range is contiguous.
    auto colVisible = [&](int col) {
        int x = screenXFor(col, scrollCol_);
        return x < kViewportW && x + HexGeometry::kCellW > 0;
    };
    int colLo = scrollCol_;
    while (colLo > 0 && colVisible(colLo - 1)) --colLo;
    int colHi = scrollCol_;
    while (colHi < mapCols_ - 1 && colVisible(colHi + 1)) ++colHi;

    // Row bounds against the reference column scrollCol_ (its parity is
    // whatever it is); +1 slack below covers the up-to-30px shift a column
    // of the opposite parity would apply, rather than solving per-column.
    auto rowVisible = [&](int row) {
        // + contentTopY_: the menu-bar content shift moves every row's screen
        // origin down, so the visible window shifts with it (setContentTopY).
        int y = screenYFor(scrollCol_, row, scrollRow_) + contentTopY_;
        return y < kViewportH && y + HexGeometry::kCellH > 0;
    };
    int rowLo = scrollRow_;
    while (rowLo > 0 && rowVisible(rowLo - 1)) --rowLo;
    int rowHi = scrollRow_;
    while (rowHi < mapRows_ - 1 && rowVisible(rowHi + 1)) ++rowHi;

    const int rowSlack = pad + 1;
    return VisibleHexRange{std::max(0, colLo - pad), std::min(mapCols_ - 1, colHi + pad),
                            std::max(0, rowLo - rowSlack), std::min(mapRows_ - 1, rowHi + rowSlack)};
}

}  // namespace cwg2
