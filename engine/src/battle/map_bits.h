#pragma once

#include <memory>
#include <optional>

#include "assets/indexed_image.h"
#include "battle/cell_ref.h"
#include "gamedata/gamedata_paths.h"

namespace cwg2 {

// Unit status-overlay cells cut from MAPBITS.LBM / NMAPBITS.LBM (night) —
// full zoom only; HALFBITS.LBM/NHALFBIT.LBM's half-zoom twins are out of
// scope. All four banks below share one sheet and one 70x60
// (HexGeometry::kCellW/kCellH) grid; the (cellX,cellY) formulas are read
// directly off render_LoadMapBits's (00443dd0) register-call literals, which
// is the only place the packing exists (there's no table).
//
// Every accessor's returned CellRef::sheet is borrowed (aliases pixels owned
// by this set) — the MapBitsSet must outlive any CellRef taken from it.
class MapBitsSet {
public:
    static MapBitsSet load(const GameDataPaths& paths, bool night);
    static MapBitsSet forTest(IndexedImage sheet);

    // Box/counter unit fallback — drawn instead of the figure only for an
    // ordinary unselected/unstacked/non-naval (class 8/9/0xa) unit on a
    // *night* turn-schedule slot (unitgfx.md gap 7). g_UnitBoxCounterFull
    // (005acbf0): 00443dd0 registers side 0 at pixel rect
    // (0x8c,0x168,0x46,0x3c) and side 1 one column to the right at
    // (0xd2,0x168) -> cellX = 2+side, cellY = 6. side must be in [0,2).
    std::optional<CellRef> counter(int side) const;

    // Leader/org attachment marker, drawn when unit.unk_0xc0 != 99999.
    // g_UnitOrgMarkerTable (005acdf0): 00443dd0 packs the 6 (side,pos) slots
    // side-major — 3 consecutive records per side stepping y by one cell,
    // then the other side's 3 at x+1 cell — so cellX = side, cellY = pos.
    // side must be in [0,2), pos in [0,3).
    std::optional<CellRef> orgMarker(int side, int pos) const;

    // Stack-size pip (n capped at 3, unit.unk_0xc0+0xc). g_UnitStackPipsFull
    // (005a86f0): 00443dd0's side/occ/n nested loop derives pixel x from
    // `side*3+(n-1)` (not occ) and pixel y from `3+occ` -> cellX =
    // side*3+(n-1), cellY = 3+occ. side in [0,2), occ in [0,3), n in [1,3].
    std::optional<CellRef> stackPip(int side, int occ, int n) const;

    // Dug-in/entrenched marker (unit.dugInFlags != 0), battlefield.md's
    // shovel icon. g_UnitDugInMarkerFull (005a89c0): same side-major pack as
    // orgMarker, shifted 2 columns right — cellX = 2+side, cellY = occ.
    // side in [0,2), occ in [0,3).
    std::optional<CellRef> dugInMarker(int side, int occ) const;

    // Selected-unit org/leader marker variant: a single fixed cell (no
    // side/pos indexing) — sprite_DrawUnit (004d9180) takes
    // `puVar3 = &g_UnitOrgMarkerSelected` directly, with none of the
    // orgMarker's offset arithmetic, when the attached-org unit is also the
    // currently-selected one (gated in the original on DAT_004ffa08). 00443dd0
    // line 62: rect (0x118,0x1a4,0x46,0x3c) = (280,420,70,60) -> cellX 4,
    // cellY 7 — this cell metadata is shard-exact and stays exposed/tested.
    //
    // TRIGGER — PINNED (orders.md §7, Stage 6 Task 2, corrects the Stage 5
    // Round-6 "closed-no-trigger" verdict AND this class's own earlier
    // "unpinned" framing above): `sprite_DrawUnit` (`004d9180`) draws this
    // SELECTED cell instead of the plain `orgMarker()` cell iff
    // `DAT_004ffa08 != 0` AND the unit being drawn is the current selection
    // AND `g_EditorMode == 0`. `DAT_004ffa08` is the **leader-reassignment UI
    // mode flag**: `input_ApplyLeaderAssignCommand` ('C', `0044d610`) sets it
    // while dragging a leader onto a unit — a distinct interaction from
    // ordinary selection, which is exactly why re/oracle/29's own probe
    // (ordinary select, no leader drag) never observed it. Stage 6's order
    // scope (move/attack/formation/dig-in/rest, docs/superpowers/plans/
    // 2026-07-10-stage6-core-gameplay.md) has no leader-reassignment gesture,
    // so this accessor CORRECTLY never fires this stage — Task 11 confirmed
    // no such path exists in scope and closed this as documented, not
    // wired. A future stage that adds leader reassignment is the one that
    // should call this accessor from drawOccupant().
    std::optional<CellRef> orgMarkerSelected() const;

    // Movement-range shading overlay: the dither/stipple tile drawn over
    // every hex a selected unit CANNOT reach this move (gameplay.md §1,
    // orders.md §3a: "the render-side reader is
    // g_MoveRangeUnreachableTile/...Half (MAPBITS.LBM, not MASK*.LBM --
    // registered by render_LoadMapBits 00443dd0, the SAME loader/sheet as
    // the org markers, dug-in shovel, stack pips, and the big-star cell)").
    // g_MoveRangeUnreachableTile (005a8c34-adjacent, re/export/decomp's
    // 00443dd0_render_LoadMapBits.c line 222): 00443dd0 registers the
    // FULL-zoom cell at pixel rect (0,0x1a4,0x46,0x3c) = (0,420,70,60) ->
    // cellX 0, cellY 7 -- CODE-EXACT, not a candidate/guess (this task's own
    // research: the RE notes' own "the exact cell needs identifying" framing
    // undersold how directly this resolves once the loader's OWN
    // registration call is read). g_MoveRangeUnreachableTileHalf's sibling
    // registration (line 227) is the HALFBITS.LBM/NHALFBIT.LBM half-zoom
    // twin -- out of scope, matching this class's own half-zoom exclusion
    // (Stage 5's deferred half-zoom art gap, gameplay.md's own scope ruling).
    std::optional<CellRef> moveRangeUnreachable() const;
    // 004b7a40's mark-2 overlay DAT_005a8da0: render_LoadMapBits (00443dd0:232)
    // registers MAPBITS.LBM rect (70,420,70,60) -- the cell right of the shade tile.
    std::optional<CellRef> attackRangeIndirectBlind() const;

    // 00443dd0, full-size MAPBITS cuts used by 0045ae60 in the F11 report.
    std::optional<CellRef> vpValueSide(int side) const;
    std::optional<CellRef> vpValueOwner(int owner) const;

private:
    std::unique_ptr<IndexedImage> sheet_;
};

}  // namespace cwg2
