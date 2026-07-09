#pragma once

#include <optional>

namespace cwg2 {

class Camera;

// The original's staggered hex layout (re/notes/unitgfx.md Q5). Constants
// read from FUN_004a0250(1)'s geometry-setup globals: g_HexCellWidth/Height
// (005f3994/96) = 70/60, g_HexStaggerX/Y (005f399c/a0) = 53/30. Scroll math
// from state_SetMapScroll (004845f0); coordinate reader render_HexToScreen
// (00484800).
//
// PARITY VERIFY: which column parity gets the +30 y-offset is NOT nailed down
// by the decomp we have. render_HexToScreen only *reads* a precomputed
// per-hex screenX/screenY (g_MapHexGrid +0x64/+0x68); the writer that lays
// those out from (col,row) is unlocated (unitgfx.md Q5 "the per-hex
// coordinate WRITER remains unlocated" / render.md same lead, both closed as
// non-blocking since the layout is recomputable from these constants either
// way). unitgfx.md's own prose is non-committal ("odd/even columns offset 30px
// in y"). Per the Stage 5 plan's instruction to keep the plan's assumption
// under ambiguity rather than guess the opposite: this implementation treats
// ODD columns (col & 1 == 1) as the ones offset +30px lower. Task 13's
// pixel-diff fidelity pass against the oracle captures is the source of
// truth that will confirm or flip this.
struct HexGeometry {
    static constexpr int kCellW = 70, kCellH = 60;
    static constexpr int kXPitch = 53, kYHalf = 30;
    static constexpr int kOriginBias = -5;

    static constexpr int absX(int col) { return kXPitch * col; }
    static constexpr int absY(int col, int row) { return kYHalf * (row * 2 + (col & 1)); }
    // Precondition: hexId >= 0 (the game's hex ids are always col*100+row
    // with col,row >= 0; render_HexIdSplit 00484700 does the same plain
    // div/mod with no sign handling).
    static constexpr int colOf(int hexId) { return hexId / 100; }
    static constexpr int rowOf(int hexId) { return hexId % 100; }
};

struct HexRef {
    int col = 0, row = 0;
};

struct ScreenXY {
    int x = 0, y = 0;
};

// (53*col [+30 if col odd], 30*row*2) - cam.pixelOffset{X,Y}() + the -5
// sprite-origin bias, per render_HexToScreen (00484800): the same math with
// the per-hex absolute coordinate replaced by HexGeometry::absX/absY (the
// original's writer for those is unlocated but recomputable, see above).
ScreenXY hexToScreen(const Camera& cam, int col, int row);

// Port of input_PixelToHex's (004748d0) mechanism: scan the camera's visible
// window for the cell whose body contains (px,py). This is the basic
// containment scan only — the original's exact per-axis ±0xf/+10 slack and
// its up-to-3-candidate return (ties broken by scan order) are pinned and
// applied in Task 12; until then this returns the first (col-major,
// row-minor) exact-body hit or nullopt.
std::optional<HexRef> pixelToHex(const Camera& cam, int px, int py);

}  // namespace cwg2
