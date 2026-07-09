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
class MapBitsSet {
public:
    static MapBitsSet load(const GameDataPaths& paths, bool night);
    static MapBitsSet forTest(IndexedImage sheet);

    // Box/counter unit fallback — drawn instead of the figure only for an
    // ordinary unselected/unstacked/non-0xb/0xc unit on a *night* turn-
    // schedule slot (unitgfx.md gap 7). g_UnitBoxCounterFull (005acbf0):
    // 00443dd0 registers side 0 at pixel rect (0x8c,0x168,0x46,0x3c) and side
    // 1 one column to the right at (0xd2,0x168) -> cellX = 2+side, cellY = 6.
    // side must be in [0,2).
    std::optional<CellRef> counter(int side) const;

    // Leader/org attachment marker, drawn when unit.unk_0xc0 != 99999.
    // g_UnitOrgMarkerTable (005acdf0): 00443dd0 packs the 6 (side,pos) slots
    // 2-columns x 3-rows in file order — index = side*3+pos -> cellX =
    // index%2, cellY = index/2. side must be in [0,2), pos in [0,3).
    std::optional<CellRef> orgMarker(int side, int pos) const;

    // Stack-size pip (n capped at 3, unit.unk_0xc0+0xc). g_UnitStackPipsFull
    // (005a86f0): 00443dd0's side/occ/n nested loop derives pixel x from
    // `side*3+(n-1)` (not occ) and pixel y from `3+occ` -> cellX =
    // side*3+(n-1), cellY = 3+occ. side in [0,2), occ in [0,3), n in [1,3].
    std::optional<CellRef> stackPip(int side, int occ, int n) const;

    // Dug-in/entrenched marker (unit.dugInFlags != 0), battlefield.md's
    // shovel icon. g_UnitDugInMarkerFull (005a89c0): same 2x3 pack as
    // orgMarker, shifted 2 columns right — index = side*3+occ -> cellX =
    // 2+(index%2), cellY = index/2. side in [0,2), occ in [0,3).
    std::optional<CellRef> dugInMarker(int side, int occ) const;

private:
    std::unique_ptr<IndexedImage> sheet_;
};

}  // namespace cwg2
