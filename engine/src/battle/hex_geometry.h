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
// PARITY CORRECTED (Stage 7 Task 9 hex-parity reconciliation, spec-review
// fix round -- supersedes the Stage 5 Task 7 Step 6 "ODD columns confirmed"
// pin below, kept for the record, NOT trusted anymore). The Stage 5 pin's
// own empirical test (real BULL1 terrain, ODD- vs EVEN-column render
// compared for road/field-patch seam continuity) is real and its OWN
// conclusion -- SOME fixed half of the columns get the +30 offset -- is not
// in doubt; what's now believed wrong is which physical columns that test's
// own scratch code (never committed) LABELED "odd" vs "even" when writing
// the finding back into `col & 1`. Two independent, code-level findings pin
// the opposite parity decisively: (1) the ORIGINAL's own game-logic
// hex-neighbor table (`FUN_004747e0` AND `FUN_00474650` -- TWO independently
// decompiled functions sharing a byte-identical 18-int lookup table, zero
// FPU/decompiler-elision risk) is algebraically consistent ONLY with EVEN
// columns getting the offset (own derivation: `rules/movement.cpp`'s
// `hexNeighbors` citation has the full byte trail); (2) a REAL captured
// attack (the "Dyntrace 2026-07-11" section, combat.md) has a unit's
// post-move hex only reachable/adjacent under that SAME even-column parity.
// Decisive plausibility check for picking even-over-odd here (not just
// picking the newer pin): if rendering (odd) and game-logic (even) parities
// genuinely differed, the very move-range highlight the game draws every
// turn would show 2 of every unit's 6 neighbor hexes almost DOUBLE the
// normal hex-step pixel distance away (104px vs the correct ~60px, own
// verification) -- an obviously broken, gapped highlight no shipped,
// playtested wargame would ship with. That rules out "the original
// genuinely has two independent, mismatched systems" and points instead at
// a label/off-by-one slip in the Stage 5 test's own code-to-finding
// translation. EVEN columns (`col & 1 == 0`) getting the +30 is therefore
// the corrected reading.
//
// SUPERSEDED (Stage 5 Task 7 Step 6, kept for the record): "ODD columns
// (col & 1 == 1) getting +30px lower is CONFIRMED" -- the decomp alone
// doesn't pin which column parity gets the +30 y-offset (render_HexToScreen
// only *reads* a precomputed per-hex screenX/screenY, g_MapHexGrid
// +0x64/+0x68; the writer that lays those out from (col,row) is unlocated --
// unitgfx.md Q5 / render.md). Settled empirically instead, at the time: the
// odd-column render showed roads/field-patch boundaries flowing continuously
// across column boundaries; the flipped even-column render showed a visible
// kink -- the classic wrong-parity sawtooth artifact. That test's own
// harness was a throwaway, uncommitted script; its col-indexing was never
// independently cross-checked against the canonical `hexId/100` convention
// before now.
struct HexGeometry {
    static constexpr int kCellW = 70, kCellH = 60;
    static constexpr int kXPitch = 53, kYHalf = 30;
    static constexpr int width(bool half) { return half ? 35 : kCellW; }
    static constexpr int height(bool half) { return half ? 30 : kCellH; }
    static constexpr int kOriginBias = -5;

    static constexpr int absX(int col) { return kXPitch * col; }
    static constexpr int absY(int col, int row) { return kYHalf * (row * 2 + ((col & 1) ^ 1)); }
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

// Half zoom uses 00443660 (map-zoom.md Z2). Full zoom uses the -5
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
// found, it ALSO probes two virtual edge strips, in this order — col=-1
// (WEST) first, THEN row=-1 (NORTH) — a col=-1/row=-1 neighbour per visible
// row/column respectively. 004748d0:52-85's own two-table loop is unambiguous
// on this order: table 1 (&DAT_00625b24) is the one whose hit branch assigns
// `col=-1`, i.e. WEST, and it's processed before table 2 (assigns `row=-1`,
// NORTH) — an earlier version of this port had the two swapped, in both code
// and this comment. This ordering is what closes the staggered board's
// genuine top-left-corner no-hit notch (odd columns are physically shifted
// +30px down, so their real row-0 cell doesn't reach y=0 even with slack;
// only the row=-1 neighbour, which does, covers it — see
// hex_geometry_test.cpp's coverage test). The shard reads those two strips
// from a precomputed data table (DAT_00625b24/DAT_0062de64) this port can't
// recover from the decompile alone; recomputing them via the same absX/absY
// stagger formula evaluated at the negative index is algebraically
// equivalent and is what's ported here. A resulting HexRef with a negative
// col or row is one of these virtual cells — "no real hex", not a hex to look
// anything up by; callers must check before using it.
//
// NOTE on the west/north order's actual impact: under THIS port's own pinned
// constants (kSlackNear=15, kSlackFar=10, kYHalf=30, kOriginBias=-5), a west
// virtual candidate's slack-inflated body and a north virtual candidate's
// slack-inflated body never geometrically overlap for ANY pixel — verified
// both algebraically (their y-ranges are disjoint by a fixed 5px gap at the
// closest possible approach, col=-1/row=0 vs row=-1/col=0) and by a brute-
// force sweep (scrollCol/scrollRow in [0,8), row/col index in [0,20)) during
// Task 12's fidelity review. So the west-vs-north SCAN ORDER, though now
// source-exact, is currently behaviorally inert for this port: swapping it
// changes zero pixelToHex() results today. It's still the correct port
// (matches the shard, and a future constant change could make the order
// matter again), and hex_geometry_test.cpp pins the mutual-exclusivity
// property directly rather than a same-pixel scan-order tie, since no such
// tie is constructible under the current geometry.
//
// input_PixelToHex returns its up-to-3 candidates raw; input_HitTestUnitsAtPixel
// immediately resolves them to ONE by nearest cell-CENTER distance (ties
// favor the LAST candidate in scan order — a `<=` comparison walking the
// array). This port folds both steps into one function since every caller
// only ever wants the single resolved hex.
std::optional<HexRef> pixelToHex(const Camera& cam, int px, int py);

}  // namespace cwg2
