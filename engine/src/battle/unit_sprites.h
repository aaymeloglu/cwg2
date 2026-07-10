#pragma once

#include <memory>
#include <optional>
#include <vector>

#include "assets/indexed_image.h"
#include "battle/cell_ref.h"
#include "gamedata/gamedata_paths.h"

namespace cwg2 {

// Unit figure sprites: SOUTH1-4.LBM (side 0, Confederate) / NORTH1-4.LBM
// (side 1, Union) — full zoom only; the half-zoom N1-4.LBM/S1-4.LBM twins are
// out of scope (unitgfx.md Q1). Each side's 4 sheets carry 16 gfx-classes, 4
// per sheet (file index = gfxClass/4); a sheet is the same 9x8 grid of 70x60
// cells (HexGeometry::kCellW/kCellH) as terrain hex sheets. A class occupies
// 2 sheet rows (row = state + (gfxClass&3)*2) and 9 columns (col =
// facing*3+tier for facing<3, fixed col 7 for facing==3) — the cellIndex
// formula from sprite_LoadUnitSprites (004d8c30) / sprite_SelectUnitCell
// (004d9740, unitgfx.md Q2):
//   cellIndex = (((((gfxClass*2+side)*2+zoom)*2+state)*4+facing)*3+tier)
// with zoom fixed to full (0) here.
//
// Gating: 004d8c30's loader guards which (gfxClass,state,facing,tier) combos
// actually get a pixel copy — gfxClass >= 13 gets none at all; gfxClass 10 on
// side 0 (south) gets none; gfxClass 8-10 only register state==0 && tier==0
// (any facing); facing groups 6 (facing==2) and 9 (facing==3) only register
// tier==0. Combos the original never registered have no allocated pixel
// buffer (the cell record + DAT_00513730 pointer stay zeroed, i.e. produce no
// draw at all in the original). This port does NOT replicate that guard:
// cell() always returns the geometrically-implied rect for any in-range
// input. This is a deliberate scope call, not an oversight — but it is NOT
// hypothetical: UNITTYPE.TXT col 5 (Gfx id#) confirms gfxClass 8 (Gunboat), 9
// (Mortar Gunboat), and 10 (Frigate) all ship, and state/tier are reachable
// at runtime (state via day/night, tier via combat-loss strength reduction),
// so the excluded (state!=0 || tier!=0) combos for these naval classes ARE
// exercised in normal play. Accepted fidelity gap (not a crash risk): the
// port will show whatever the formula's rect happens to contain on that
// sheet rather than a blank cell for those combos. Deferred to Task 13.
//
// Unlike TileSet's lazy per-page cache (a map typically touches only a
// handful of terrain pages), all 8 sheets here are loaded eagerly at
// construction: every unit draw needs a sheet as soon as any unit is drawn,
// so eager loading avoids a per-call has-loaded branch for no memory
// savings.
//
// cell()'s returned CellRef::sheet is borrowed (aliases pixels owned by this
// set) — the UnitSpriteSet must outlive any CellRef taken from it.
class UnitSpriteSet {
public:
    static UnitSpriteSet load(const GameDataPaths& paths);
    // sheets.size() must be 8 (full zoom only, half-zoom slots are not
    // modeled): [south1,south2,south3,south4,north1,north2,north3,north4],
    // i.e. side*4+fileIndex, matching sheetFor's indexing.
    static UnitSpriteSet forTest(std::vector<IndexedImage> sheets);

    // gfxClass [0,16), side [0,2), state [0,2), facing [0,4), tier [0,3);
    // any out-of-range input, or a side/fileIndex whose sheet wasn't
    // supplied, yields nullopt.
    std::optional<CellRef> cell(int gfxClass, int side, int state, int facing, int tier) const;

    // Test-only: the decoded sheet backing (side, fileIndex [0,4)).
    const IndexedImage* sheetForTest(int side, int fileIndex) const;

private:
    static constexpr int kClassesPerSheet = 4;
    static constexpr int kSheetsPerSide = 4;

    const IndexedImage* sheetFor(int side, int fileIndex) const;

    // index = side*kSheetsPerSide + fileIndex; size 8 once loaded.
    std::vector<std::unique_ptr<IndexedImage>> sheets_;
};

}  // namespace cwg2
