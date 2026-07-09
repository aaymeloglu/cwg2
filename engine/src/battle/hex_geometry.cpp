#include "battle/hex_geometry.h"

#include <algorithm>

#include "battle/camera.h"

namespace cwg2 {

ScreenXY hexToScreen(const Camera& cam, int col, int row) {
    return {HexGeometry::absX(col) - cam.pixelOffsetX() + HexGeometry::kOriginBias,
            HexGeometry::absY(col, row) - cam.pixelOffsetY() + HexGeometry::kOriginBias};
}

std::optional<HexRef> pixelToHex(const Camera& cam, int px, int py) {
    const int colHalf = cam.viewportHalfSpanCols();
    const int rowHalf = cam.viewportHalfSpanRows();
    // +1 margin: the 70x60 cell body overhangs its 53/30 pitch, so a pixel
    // just past the last fully-visible column/row can still land in a
    // neighbour's body.
    const int colLo = std::max(0, cam.scrollCol() - colHalf - 1);
    const int colHi = std::min(cam.mapCols() - 1, cam.scrollCol() + colHalf + 1);
    const int rowLo = std::max(0, cam.scrollRow() - rowHalf - 1);
    const int rowHi = std::min(cam.mapRows() - 1, cam.scrollRow() + rowHalf + 1);

    for (int col = colLo; col <= colHi; ++col) {
        for (int row = rowLo; row <= rowHi; ++row) {
            const ScreenXY s = hexToScreen(cam, col, row);
            if (px >= s.x && px < s.x + HexGeometry::kCellW && py >= s.y &&
                py < s.y + HexGeometry::kCellH) {
                return HexRef{col, row};
            }
        }
    }
    return std::nullopt;
}

}  // namespace cwg2
