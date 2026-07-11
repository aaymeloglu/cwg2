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

// Resolves a per-hex effective TerrFx BITMASK (see effectiveTerrFxMask
// above) to TERRFX.TXT's own small numeric terrain-type id (TerrFxRow::id),
// the "id" state_ComputeHexMoveCost's assert names and gTerrFX is actually
// indexed by.
//
// WHY this needs a table at all, not a formula: a disassembly trace this
// task ran (re/export/decomp/00414c40_state_BuildTerrainEffects.c,
// 00414e30_state_ComputeHexMoveCost.c, 00414700_FUN_00414700.c,
// 004147a0_FUN_004147a0.c) shows the "id" gTerrFX is indexed by (used
// directly as `id*15 + unitClass` in the flat-array address arithmetic,
// so it MUST be a small ~1-24 value, matching TERRFX.TXT's own ID column,
// not the large power-of-two TileInfoRow::terrFx bit value) is produced by
// a RUNTIME HASH-TABLE LOOKUP (FUN_00414700 -> FUN_004df580 against
// DAT_007d05c0/DAT_00636334) that translates a raw bitmask/bit value into
// that small id -- the hash table's own contents were NOT recovered this
// pass (would need a dedicated binary-data dig, out of Task 8's own
// implementation budget; flagged for a future RE follow-up).
//
// This port instead derives the bit -> TERRFX.TXT-id correspondence
// EMPIRICALLY, by matching NAMES across the two shipped data files rather
// than inventing numbers: for each of the 20 distinct TerrFx bit values
// TILEINFO.TXT's corpus actually uses, this task extracted the FIRST
// TILEINFO row's own "Description" text that introduces that bit (file
// order -- the same "registration order, not priority order" mechanism
// battle_hud.cpp's kTerrFxCellTable already established for the unrelated
// thumbnail-cell problem), then matched that description text against
// TERRFX.TXT's own "Name" column. 18 of 20 bits match EXACTLY or
// near-exactly to a UNIQUE TERRFX.TXT id (Grass/City/Water/Swamp/Fort/
// Stream/River/Coast/Road/Wall/Pontoon/Trees/RockyKnoll/RuinedFort/
// Tree-Swamp/Abatis, plus "UN-rail Gap"->"Un-Rail Gap" and "Sunken Road"->
// "Sunken Rd" as near-exact abbreviation matches) -- including bit 8
// ("Road"), independently ORACLE-VERIFIED already (battlefield.md's
// kTerrFxCellTable citation), which resolves to TERRFX id 6 ("Road") under
// this scheme, consistent with that verification. The remaining 2 bits are
// TILEINFO compound/combined categories with no single clean TERRFX.TXT
// match (bit 9 "Maj Rd/Bridg" spans TERRFX's separate "Major Road"(7)/
// "Road Bridge"(21)/"Maj Rd Bridge"(22) ids; bit 10 "City/Rail" spans
// "City"(9, already claimed by bit 1)/"Rail"(10)) -- this port picks the
// plainer, non-bridge/non-city member of each pair (7 "Major Road", 10
// "Rail") as the best single-value stand-in, a JUDGMENT CALL, not a pinned
// fact.
//
// UNVERIFIED beyond the one oracle-confirmed bit (Road) -- matches this
// codebase's own established tolerance for this exact class of gap (the
// kTerrFxCellTable precedent: "this port's own best-effort visual match...
// individually unverified", shipped and flagged the same way). A future RE
// pass that recovers the real hash table should replace this with the
// code-exact mapping.
//
// A hex with MULTIPLE bits set (a road cut through grass under a tree line
// -- effectiveTerrFxMask ORs base + every overlay) resolves via a priority
// order (terrfx.cpp's own kBitPriority), NOT lowest-bit-wins: constructed/
// tactical features outrank natural cover outranks bare Grass.
std::optional<int> terrFxIdForBit(uint32_t effectiveMask);

}  // namespace cwg2
