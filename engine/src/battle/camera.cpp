#include "battle/camera.h"

#include <algorithm>

#include "battle/hex_geometry.h"

namespace cwg2 {

Camera::Camera(int mapCols, int mapRows) : mapCols_(mapCols), mapRows_(mapRows) {}

void Camera::toggleZoom() {
    // 004bab60 and 004babd0 keep the old centre hex. 004baac0 stops
    // one row earlier than manual edge scrolling (00484350) at half zoom.
    const int col = scrollCol_ + spanX() / 2;
    const int row = scrollRow_ + spanY() / 2;
    halfZoom_ = !halfZoom_;
    scrollTo(col - spanX() / 2, std::min(row - spanY() / 2, maxScrollRow() - int(halfZoom_)));
}

void Camera::scrollToFocus(int col, int row) {
    scrollTo(std::min(col, maxScrollCol() - int(halfZoom_)), row);
}

void Camera::scrollTo(int col, int row) {
    scrollCol_ = std::clamp(col, 0, maxScrollCol());
    scrollRow_ = std::clamp(row, 0, maxScrollRow());
}

int Camera::pixelOffsetX() const { return pitchX() * scrollCol_ - (halfZoom_ ? 3 : 0); }
int Camera::pixelOffsetY() const { return cellH() * scrollRow_ - (halfZoom_ ? 3 : 0); }

VisibleHexRange Camera::visibleHexRange(int pad) const {
    constexpr int kViewportW = 640;
    constexpr int kViewportH = 480;
    // At half zoom 00451b50 follows the 24 by 12 viewport. The renderer
    // requests padding to include cells overlapping its right and bottom.
    if (halfZoom_)
        return {std::max(0, scrollCol_ - pad), std::min(mapCols_ - 1, scrollCol_ + spanX() - 1 + pad),
                std::max(0, scrollRow_ - pad), std::min(mapRows_ - 1, scrollRow_ + spanY() - 1 + pad)};

    // Column bounds: screenX doesn't depend on row/parity, so expand
    // outward from scrollCol_ while the neighbouring 70-wide cell body still
    // intersects [0, kViewportW). x is monotonic in col, so this
    // range is contiguous.
    auto colVisible = [&](int col) {
        int x = hexToScreen(*this, col, 0).x;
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
        int y = hexToScreen(*this, scrollCol_, row).y;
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
