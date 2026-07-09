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
// PARITY CONFIRMED (Stage 5 Task 7 Step 6, empirical settlement): the decomp
// alone doesn't pin which column parity gets the +30 y-offset (render_HexToScreen
// only *reads* a precomputed per-hex screenX/screenY, g_MapHexGrid +0x64/+0x68;
// the writer that lays those out from (col,row) is unlocated — unitgfx.md Q5 /
// render.md, both closed as non-blocking since the layout is recomputable from
// these constants either way — and unitgfx.md's own prose is non-committal,
// "odd/even columns offset 30px in y"). Settled empirically instead: rendered
// BULL1's real corpus terrain (MapRenderer, throwaway harness, not committed)
// with this ODD-column formula and, separately, with a locally flipped
// EVEN-column formula, at identical camera positions. The odd-column render
// shows roads and field-patch boundaries flowing as continuous, coherent
// shapes across column boundaries (matching how the hex art is authored to
// tile); the flipped even-column render shows a visible sharp kink/discontinuity
// in an otherwise-smooth road curve at a column boundary, and shifted field-
// patch edges — the classic wrong-parity sawtooth artifact. ODD columns
// (col & 1 == 1) getting +30px lower is therefore CONFIRMED, not just kept
// under ambiguity; no code change from the prior assumption.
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

// Port of input_PixelToHex (004748d0) + its only caller, input_HitTestUnitsAtPixel
// (00417a50) — Stage 5 Task 12, re/notes/battlefield.md "Selection model".
// input_PixelToHex itself scans the camera's visible window, ROW-major then
// COL-major (its outer do-while walks row, inner walks col — the opposite
// axis order from this port's pre-Task-12 scan), for up to 3 hexes whose body
// contains (px,py) once inflated by an asymmetric slack: -0xf (15px) on the
// near/top-left edge, +10 on the far/bottom-right edge (`*screenX + -0xf <
// px < *screenX + kCellW + 10`, same on y). When fewer than 3 real hexes are
// found, it ALSO probes two virtual edge strips — a row=-1 (north) and a
// col=-1 (west) neighbour per visible column/row — which is what closes the
// staggered board's genuine top-left-corner no-hit notch (odd columns are
// physically shifted +30px down, so their real row-0 cell doesn't reach y=0
// even with slack; only the row=-1 neighbour, which does, covers it — see
// hex_geometry_test.cpp's coverage test). The shard reads those two strips
// from a precomputed data table (DAT_00625b24/DAT_0062de64) this port can't
// recover from the decompile alone; recomputing them via the same absX/absY
// stagger formula evaluated at the negative index is algebraically
// equivalent and is what's ported here. A resulting HexRef with a negative
// col or row is one of these virtual cells — "no real hex", not a hex to look
// anything up by; callers must check before using it.
//
// input_PixelToHex returns its up-to-3 candidates raw; input_HitTestUnitsAtPixel
// immediately resolves them to ONE by nearest cell-CENTER distance (ties
// favor the LAST candidate in scan order — a `<=` comparison walking the
// array). This port folds both steps into one function since every caller
// only ever wants the single resolved hex.
std::optional<HexRef> pixelToHex(const Camera& cam, int px, int py);

}  // namespace cwg2
