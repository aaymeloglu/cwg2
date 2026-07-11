#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <unordered_map>
#include <vector>

#include "gamedata/map.h"
#include "gamedata/tileinfo.h"

namespace cwg2 {

// Typed view of SPREAD/TERRFX.TXT (docs/formats/spread.md: "Terrain-effect
// rules per (terrain, formation) pair: movement/formation-change/attack/
// flee/entrenchment costs"), 29 columns x 503 rows -- the on-disk source of
// the original's `gTerrFX` table (newterr.c, assert
// "gTerrFX[id][unit_class][formation].ID==id" 004edcf0, re/notes/orders.md
// "MP cost"). Each row is keyed by the triple (ID, Class, Formation); ID is
// the terrain-type id (1=Grass .. 24=Un-Rail Gap, `TerrFxRow::id`), Class is
// SPREAD/UNITTYPE.TXT's own "class" column value (record +0x2c, spread.md's
// UNITTYPE offset map), Formation is BattleUnit::formation's 2-way value
// (orders.md §3b).
//
// Only "Move" is typed here (state_ComputeHexMoveCost's own `+0x10`
// "normal-movement cost" result field per orders.md's citation) -- the
// table also carries "O-Move "/"H-Move" (ordered/hidden variants) and
// per-action columns (Form/Attack/Flee/Rest/"Dig In?"/Prepared) that Task
// 8.5/10 may promote when they need them. WHICH of Move/O-Move/H-Move
// exactly backs state_ComputeHexMoveCost's `+0x10` field is not
// disassembly-pinned (orders.md: "the result struct's own... column-to-
// semantics mapping... is left as an open question -- not chased further
// this pass"); "Move" (the plain, unqualified column, matching the result
// field's own "normal" framing) is this port's documented reading.
struct TerrFxRow {
    int id = 0;          // col 0 (header " ID" -- note the leading space,
                          // see parseTerrFx's own citation), TERRFX.TXT's
                          // own 1-24 terrain-type id
    int unitClass = 0;    // col 2 "Class"
    int formation = 0;    // col 3 "Formation", 0/1
    int move = 0;          // col 6 "Move", the movement-cost reading above
};

class TerrFxTable {
public:
    std::vector<TerrFxRow> rows;

    // (id, unitClass, formation) -> row pointer, nullptr if that exact
    // triple isn't in the table (some unit classes have no defined cost for
    // some terrain types -- e.g. naval-only terrain vs a land unit class;
    // movement.cpp treats a miss as impassable for that unit rather than
    // guessing a cost, matching rules/'s "never invent a number" contract).
    const TerrFxRow* find(int id, int unitClass, int formation) const;

private:
    friend TerrFxTable parseTerrFx(const uint8_t*, size_t, const std::string&);
    std::unordered_map<int64_t, int> keyToRow_;
};

TerrFxTable parseTerrFx(const uint8_t* data, size_t size, const std::string& name);
TerrFxTable loadTerrFx(const std::filesystem::path& path);

// The per-hex terrain-fx bitmask newterr.c's state_BuildTerrainEffects reads
// (its own `param_2+0xc` argument -- re/export/decomp's
// 00414c40_state_BuildTerrainEffects.c, Stage 6 Task 8 research): an OR of
// the hex's BASE tile row's TileInfoRow::terrFx bit plus every resolving
// overlay row's bit (mhx.md field 3's list3, 99999-sentinel-skipped) --
// the SAME "per-hex effective mask" formula tileinfo.md and
// battle_hud.cpp's own (shell-layer, duplicated here since rules/ cannot
// depend on shell/ or battle/ per the plan's library-layering rule)
// hexEffectiveTerrFx already establish; promoted to gamedata/ so both
// layers can share the underlying MapHex/TileInfoTable inputs even though
// the two call sites stay textually separate. nullopt if the hex's own
// base tile id doesn't resolve in `tileInfo` (never a crash -- the same
// tolerance every other unresolved-id read in this codebase gets).
std::optional<uint32_t> effectiveTerrFxMask(const MapHex& hex, const TileInfoTable& tileInfo);

// Typed view of SPREAD/TRANSFX.TXT (docs/formats/spread.md: "Terrain-
// transition/overlay graphics"; 7 columns x 309 rows). Spec-review fix
// round (Stage 6 Task 8): this table -- NOT a name-matching heuristic --
// is the real on-disk source of the bitmask -> TERRFX.TXT-id join
// `terrFxIdsForMask` below performs. Column 0 ("TerrFX ID") is the raw
// lookup key: for the 20 rows where it's a single bit (a power of two,
// matching TileInfoRow::terrFx's own domain), column 1 ("Index") is the
// corresponding TERRFX.TXT numeric id (verified: all 20 non-zero, all
// distinct, 1-20). The other 289 rows are pre-authored MULTI-BIT combos
// (e.g. raw=33="Grass/Stream") whose own Index is 0 -- not a valid
// TERRFX.TXT id, and (per FUN_004147a0's `(0 < iVar1) && (iVar1 < 99999)`
// gate, re/export/decomp research) NOT accepted as a direct resolution
// even when the exact combo matches a row: the original always falls
// through to per-bit decomposition for any multi-bit mask. Kept generic
// (every row, not just the 20 single-bit ones) since a future task may
// want the combo rows' own Graphic id/LOS-Block columns.
struct TransFxRow {
    uint32_t rawValue = 0;  // col 0 "TerrFX ID" -- a bitmask/combo value, NOT a small id
    int index = 0;          // col 1 "Index" -- the real TERRFX.TXT id for single-bit rows, 0 for combos
};

class TransFxTable {
public:
    std::vector<TransFxRow> rows;

    // rawValue -> row pointer, nullptr if that exact value never appears in
    // column 0. Every one of TILEINFO.TXT's 20 shipped single-bit values
    // resolves; an unresolved value degrades to "can't determine this
    // hex's terrain-fx id" at the caller (terrFxIdsForMask), never a crash.
    const TransFxRow* find(uint32_t rawValue) const;

private:
    friend TransFxTable parseTransFx(const uint8_t*, size_t, const std::string&);
    std::unordered_map<uint32_t, int> valueToRow_;
};

TransFxTable parseTransFx(const uint8_t* data, size_t size, const std::string& name);
TransFxTable loadTransFx(const std::filesystem::path& path);

// Resolves a per-hex effective TerrFx BITMASK (effectiveTerrFxMask above)
// to the list of TERRFX.TXT numeric ids (TerrFxRow::id) it decomposes into
// -- state_ComputeHexMoveCost's own multi-id list (`local_78`/`local_98` in
// re/export/decomp's 00414e30_state_ComputeHexMoveCost.c), one entry per
// SET BIT of `effectiveMask`, via TransFxTable::find(bitValue)->index. A
// bit with no TransFxTable row, or index<=0 (would only happen for a bit
// value this port has never seen -- every real TILEINFO.TXT bit resolves),
// is silently skipped rather than invented. Order is ascending bit value;
// movement.cpp's moveCost SUMS each resolved id's own TerrFxTable row (the
// original's own accumulation, see that file's citation), so caller-visible
// order doesn't matter.
std::vector<int> terrFxIdsForMask(uint32_t effectiveMask, const TransFxTable& transFx);

}  // namespace cwg2
