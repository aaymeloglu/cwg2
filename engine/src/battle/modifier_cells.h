#pragma once

#include <memory>
#include <optional>

#include "assets/indexed_image.h"
#include "battle/cell_ref.h"
#include "gamedata/gamedata_paths.h"

namespace cwg2 {

// The 72-cell terrain-modifier sprite bank (re/notes/unitgfx.md "Task 2 gap
// resolutions" #3): FUN_004b5370 (terrmod.c) decodes modifier.lbm/nmodifir.lbm
// (night-gated, full zoom; halfmod/nhalfmod are the half-zoom twins, out of
// scope) and cuts a 9-col x 8-row grid of 70x60 cells into g_TerrainModCells
// (005155a0) — the same grid geometry as TileSet's paged hex sheets, but a
// single unpaged sheet. A hex's .MHX field 16 (terrModIdx; still named
// MapHex::u16 in the port — a rename outside this task's assigned scope,
// mhx.md documents the resolved semantics) selects a cell directly:
// render_DrawMapHex (00442890) addresses `&g_TerrainModCells + idx*0x28`,
// i.e. cellIndex == idx with no page multiplier, decoded here as
// X = idx/8, Y = idx%8 (mirrors FUN_004b5370's own nested-loop fill order).
class ModifierCells {
public:
    static ModifierCells load(const GameDataPaths& paths, bool night);
    static ModifierCells forTest(IndexedImage sheet);

    // idx must be in [0, 72) (render_DrawMapHex's own `-1 < iVar3 && iVar3 <
    // 0x48` bound, which also rejects the 99999 "no mod" sentinel). Out of
    // range, or no sheet loaded, yields nullopt — never a crash.
    std::optional<CellRef> cellForIndex(int idx) const;

private:
    static constexpr int kCellCount = 72;  // 9x8 grid, FUN_004b5370

    std::unique_ptr<IndexedImage> sheet_;
};

}  // namespace cwg2
