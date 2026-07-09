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
// the x half of hexToScreen, inlined here so maxScrollCol's search doesn't
// need a live Camera (it's computing the bound the constructor hasn't set
// yet).
int screenXFor(int col, int scrollCol) {
    return HexGeometry::kXPitch * (col - scrollCol) + kCenterX + HexGeometry::kOriginBias;
}

int screenYFor(int refCol, int row, int scrollRow) {
    return HexGeometry::absY(refCol, row) - (HexGeometry::kYHalf * scrollRow * 2 - kCenterY) +
           HexGeometry::kOriginBias;
}

}  // namespace

Camera::Camera(int mapCols, int mapRows) : mapCols_(mapCols), mapRows_(mapRows) {
    // Largest scrollCol/Row at which the map's last column/row still reaches
    // the viewport's far edge — scrolling past this would show blank space
    // beyond the map, which render_ClampViewport (0049fde0) exists to
    // prevent. Pixel-exact against screenXFor/screenYFor rather than a
    // half-span constant guess (that guess under-covered the viewport and is
    // what this fix replaces). Row edge uses column 0 (even parity) as the
    // reference; Task 13's oracle edge-stop captures verify the exact clamp.
    maxScrollCol_ = 0;
    for (int candidate = 1; candidate < mapCols_; ++candidate) {
        if (screenXFor(mapCols_ - 1, candidate) + HexGeometry::kCellW < kViewportW) break;
        maxScrollCol_ = candidate;
    }
    maxScrollRow_ = 0;
    for (int candidate = 1; candidate < mapRows_; ++candidate) {
        if (screenYFor(0, mapRows_ - 1, candidate) + HexGeometry::kCellH < kViewportH) break;
        maxScrollRow_ = candidate;
    }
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
        int y = screenYFor(scrollCol_, row, scrollRow_);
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
