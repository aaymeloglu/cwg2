#include "battle/hex_geometry.h"

#include "battle/camera.h"

namespace cwg2 {

ScreenXY hexToScreen(const Camera& cam, int col, int row) {
    return {HexGeometry::absX(col) - cam.pixelOffsetX() + HexGeometry::kOriginBias,
            HexGeometry::absY(col, row) - cam.pixelOffsetY() + HexGeometry::kOriginBias};
}

std::optional<HexRef> pixelToHex(const Camera& cam, int px, int py) {
    // pad=1: the 70x60 cell body overhangs its 53/30 pitch, so a pixel just
    // past the last fully-visible column/row can still land in a
    // neighbour's body. visibleHexRange is pixel-derived (Camera::
    // visibleHexRange, camera.cpp) rather than a half-span guess, so this
    // scan can't leave a blind strip at the viewport's far edges.
    const VisibleHexRange range = cam.visibleHexRange(1);

    for (int col = range.colLo; col <= range.colHi; ++col) {
        for (int row = range.rowLo; row <= range.rowHi; ++row) {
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
