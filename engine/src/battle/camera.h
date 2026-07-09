#pragma once

namespace cwg2 {

// The scroll state for a battle map view: which hex (scrollCol, scrollRow)
// sits at the viewport's top-left, clamped so the 640x480 viewport never
// scans past the map edges. Mirrors state_SetMapScroll (004845f0) +
// render_ClampViewport (0049fde0); re/notes/unitgfx.md Q5.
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

    // Half-span of the visible hex window in each axis, used by pixelToHex's
    // scan (re/notes/unitgfx.md Q5 g_ViewportHalfSpanX/Y, recomputed by
    // render_ClampViewport 0049fde0 from viewport-size globals we don't have
    // pinned values for). We adopt: ceil(viewport_dim/2 / cell_pitch) against
    // a fixed 640x480 viewport, i.e. half the screen's hex coverage in each
    // axis — this happens to reproduce the Y default (4) FUN_004a0250(1)
    // ships before the first recompute; X (7) is our own derivation, not a
    // decomp-read value. Documented deviation, not a correctness-critical one
    // (Task 12 will re-derive precisely if the fidelity pass needs it).
    int viewportHalfSpanCols() const;
    int viewportHalfSpanRows() const;

private:
    int mapCols_, mapRows_;
    int scrollCol_ = 0, scrollRow_ = 0;
    int maxScrollCol_, maxScrollRow_;
};

}  // namespace cwg2
