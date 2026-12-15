#pragma once

#include <memory>
#include <optional>

#include "assets/indexed_image.h"
#include "battle/cell_ref.h"
#include "gamedata/gamedata_paths.h"

namespace cwg2 {

// Unit status-overlay cells cut from MAPBITS.LBM / NMAPBITS.LBM (night) —
// or HALFBITS.LBM / NHALFBIT.LBM for the half-size map. The grid
// addresses match at both scales. The (cellX,cellY) formulas are read
// directly off render_LoadMapBits's (00443dd0) register-call literals, which
// is the only place the packing exists (there's no table).
//
// Every accessor's returned CellRef::sheet is borrowed (aliases pixels owned
// by this set) — the MapBitsSet must outlive any CellRef taken from it.
class MapBitsSet {
public:
    static MapBitsSet load(const GameDataPaths& paths, bool night, bool halfZoom = false);
    static MapBitsSet forTest(IndexedImage sheet);

    // Box/counter unit fallback — drawn instead of the figure only for an
    // ordinary unselected/unstacked/non-naval (class 8/9/0xa) unit on a
    // *night* turn-schedule slot (unitgfx.md gap 7). g_UnitBoxCounterFull
    // (005acbf0): 00443dd0 registers side 0 at pixel rect
    // (0x8c,0x168,0x46,0x3c) and side 1 one column to the right at
    // (0xd2,0x168) -> cellX = 2+side, cellY = 6. side must be in [0,2).
    std::optional<CellRef> counter(int side) const;
    // 445a5c and 445acc register the burst in the same grid slot at both zooms.
    std::optional<CellRef> shellImpact() const;

    // Leader/org attachment marker, drawn when unit.unk_0xc0 != 99999.
    // g_UnitOrgMarkerTable (005acdf0): 00443dd0 packs the 6 (side,pos) slots
    // side-major — 3 consecutive records per side stepping y by one cell,
    // then the other side's 3 at x+1 cell — so cellX = side, cellY = pos.
    // side must be in [0,2), pos in [0,3).
    std::optional<CellRef> orgMarker(int side, int pos) const;

    // Times Defended pip (n capped at 3, unit +0xcc). g_UnitStackPipsFull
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
    // DAT_004ffa08 means commander reassignment, not ordinary selection.
    std::optional<CellRef> orgMarkerSelected() const;

    // Movement-range shading overlay: the dither/stipple tile drawn over
    // every hex a selected unit CANNOT reach this move (gameplay.md §1,
    // orders.md §3a: "the render-side reader is
    // g_MoveRangeUnreachableTile/...Half (MAPBITS.LBM, not MASK*.LBM --
    // registered by render_LoadMapBits 00443dd0, the SAME loader/sheet as
    // the org markers, dug-in shovel, stack pips, and the big-star cell)").
    // 00443dd0 registers the same grid cell (0, 7) at both scales.
    std::optional<CellRef> moveRangeUnreachable() const;
    // 004b7a40's mark-2 overlay DAT_005a8da0: render_LoadMapBits (00443dd0:232)
    // registers MAPBITS.LBM rect (70,420,70,60) -- the cell right of the shade tile.
    std::optional<CellRef> attackRangeIndirectBlind() const;

    // 00443dd0 registers the ground pair at (0,6) and water at (5,6).
    std::optional<CellRef> supply(int side, bool water) const;

    // 0045ae60 / 0045b110. F11 puts a marker behind each side's value
    // and switches the owner flag from row 1 to row 0, at both zooms.
    std::optional<CellRef> vpValueSide(int side) const;
    std::optional<CellRef> vpOwner(int owner, bool values) const;

private:
    bool halfZoom_ = false;
    CellRef cell(int col, int row) const;
    std::unique_ptr<IndexedImage> sheet_;
};

}  // namespace cwg2
