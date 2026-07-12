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
// the map's last column/row lands exactly kHalfSpanX/Y hexes from the scroll
// hex (render_ClampViewport's own maxScroll = mapDimension - halfSpan
// formula, Round-3 Item 3 disassembly chase -- NOT "the map's edge reaches
// the raw 640x480 screen edge", which is a DIFFERENT, larger bound: the
// original's own halfSpan is derived from a viewport-height constant smaller
// than the full screen, since 115px of it is the battle HUD's own bottom bar
// (battle_hud.cpp's kBarY), not scrollable map. Mirrors state_SetMapScroll
// (004845f0) + render_ClampViewport (0049fde0); re/notes/unitgfx.md Q5.
class Camera {
public:
    // render_ClampViewport's (0049fde0) own dynamic per-viewport-state
    // formula (ceil((DAT_005f39a4+DAT_005f2940)/kXPitch), ceil((DAT_005f39a8+
    // DAT_005f452c)/(kYHalf*2))) evaluated at the battle-open window state's
    // fixed inputs (Round-3 Item 3 disassembly chase, fresh Ghidra pass, not
    // assumed: DAT_005f39a4=17, DAT_005f2940=0x27a=634 -> ceil(651/53)=13;
    // DAT_005f39a8=30, DAT_005f452c=DAT_005f4de8+0x16a -> with the menu-shown
    // battle-start state DAT_005f4de8=0 (already pinned, battle_hud.cpp's own
    // kBarY citation), DAT_005f452c=362 -> ceil(392/60)=7). Stage 5 never
    // re-derives half-spans for a resized/zoomed window, so these are safe
    // compile-time constants rather than a re-implementation of the dynamic
    // formula. Shared by scroll clamping (below) AND camera-centring
    // (BattleScreen::centerCameraOnFirstPlayerUnit's own scrollTo(col-6,
    // row-3) -- FUN_004b7660 halves these same two constants).
    static constexpr int kHalfSpanX = 13, kHalfSpanY = 7;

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
    int maxScrollCol_, maxScrollRow_;
    int contentTopY_ = 0;  // menu-bar content shift; see setContentTopY()
};

}  // namespace cwg2
