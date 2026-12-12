#pragma once

#include <algorithm>

#include "battle/hex_geometry.h"

namespace cwg2 {

// An inclusive [colLo,colHi] x [rowLo,rowHi] rectangle of hex indices —
// Camera::visibleHexRange's result, and the scan window MapRenderer (Task 7)
// and pixelToHex (hex_geometry.h) both draw/hit-test against. colHi < colLo
// (or rowHi < rowLo) means nothing is visible.
struct VisibleHexRange {
    int colLo = 0, colHi = -1;
    int rowLo = 0, rowHi = -1;
};

// The scroll position is a hex ID split into column and row. Both zoom
// levels share this state, including the content shift when the menu opens.
class Camera {
public:
    // 0049fde0 at the battle window's 634 by 362 client area and
    // 00454970 for the fixed half-size map. See map-zoom.md Z1.
    static constexpr int kHalfSpanX = 13, kHalfSpanY = 7;

    Camera(int mapCols, int mapRows);

    void toggleZoom();
    bool halfZoom() const { return halfZoom_; }
    int spanX() const { return halfZoom_ ? 24 : kHalfSpanX; }
    int spanY() const { return halfZoom_ ? 12 : kHalfSpanY; }
    int pitchX() const { return halfZoom_ ? 27 : HexGeometry::kXPitch; }
    int cellW() const { return HexGeometry::width(halfZoom_); }
    int cellH() const { return HexGeometry::height(halfZoom_); }
    void scrollTo(int col, int row);
    void scrollToFocus(int col, int row);  // 00432290, centre on unit or overview click
    void scrollBy(int deltaCol, int deltaRow) { scrollTo(scrollCol_ + deltaCol, scrollRow_ + deltaRow); }

    int scrollCol() const { return scrollCol_; }
    int scrollRow() const { return scrollRow_; }
    int maxScrollCol() const { return std::max(0, mapCols_ - spanX()); }
    int maxScrollRow() const { return std::max(0, mapRows_ - spanY() - int(halfZoom_)); }

    int mapCols() const { return mapCols_; }
    int mapRows() const { return mapRows_; }

    // 004845f0 and 00443610 use the current pitch and scroll inset.
    int pixelOffsetX() const;
    int pixelOffsetY() const;

    // The battle menu bar's content shift (DAT_005f4de8, battlefield.md /
    // menu.md): the pixels the map's whole screen origin drops by while the
    // top menu bar is visible, so its first row clears the bar rather than
    // hiding under it (the original's `-SM_CYMENU`/DAT_005f4de8 offset added to
    // every map/HUD y). 0 = bar hidden (the default, and Stage 5's constant
    // state). Added into hexToScreen and visibleHexRange so rendering AND
    // hit-testing shift together -- a click below the bar still maps to the
    // hex actually drawn there.
    void setContentTopY(int y) { contentTopY_ = y; }
    int contentTopY() const { return contentTopY_; }

    // The hex columns/rows whose cell body can intersect the 640x480
    // viewport at the current scroll, found by pixel arithmetic (not a
    // half-span constant guess — see camera.cpp) and clamped to map bounds.
    // pad widens the result by that many extra hexes on every edge (e.g. for
    // a hit-test's fudge margin); row bounds always get one extra hex of
    // slack beyond pad, because the (col & 1) parity shifts a column's cells
    // by 30px and this range is computed against a single reference column
    // rather than solved per-column. Shared by pixelToHex (hex_geometry.h)
    // and MapRenderer's draw scan (Task 7).
    VisibleHexRange visibleHexRange(int pad = 0) const;

private:
    int mapCols_, mapRows_;
    int scrollCol_ = 0, scrollRow_ = 0;
    bool halfZoom_ = false;
    int contentTopY_ = 0;  // menu-bar content shift; see setContentTopY()
};

}  // namespace cwg2
