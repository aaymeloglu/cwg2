#pragma once

namespace cwg2 {

// An inclusive [colLo,colHi] x [rowLo,rowHi] rectangle of hex indices —
// Camera::visibleHexRange's result, and the scan window MapRenderer (Task 7)
// and pixelToHex (hex_geometry.h) both draw/hit-test against. colHi < colLo
// (or rowHi < rowLo) means nothing is visible.
struct VisibleHexRange {
    int colLo = 0, colHi = -1;
    int rowLo = 0, rowHi = -1;
};

// The scroll state for a battle map view: (scrollCol, scrollRow) is the hex
// whose screen position is given by the pixelOffset formulas below — with
// the current kCenterX/kCenterY == 0 that places it at the viewport's
// top-left edge, but that is a placeholder, not a guaranteed convention: once
// Task 10/13 pins the real centring constants (re/notes/battlefield.md "Open
// items"), the scroll hex lands wherever those constants put it. Clamped so
// the 640x480 viewport never scans past the map edges. Mirrors
// state_SetMapScroll (004845f0) + render_ClampViewport (0049fde0);
// re/notes/unitgfx.md Q5.
class Camera {
public:
    Camera(int mapCols, int mapRows);

    void scrollTo(int col, int row);
    void scrollBy(int deltaCol, int deltaRow) { scrollTo(scrollCol_ + deltaCol, scrollRow_ + deltaRow); }

    int scrollCol() const { return scrollCol_; }
    int scrollRow() const { return scrollRow_; }
    int maxScrollCol() const { return maxScrollCol_; }
    int maxScrollRow() const { return maxScrollRow_; }

    int mapCols() const { return mapCols_; }
    int mapRows() const { return mapRows_; }

    // g_ScrollPixelX/Y (state_SetMapScroll 004845f0): kXPitch*scrollCol -
    // kCenterX, kYHalf*scrollRow*2 - kCenterY.
    int pixelOffsetX() const;
    int pixelOffsetY() const;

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
    int maxScrollCol_, maxScrollRow_;
};

}  // namespace cwg2
