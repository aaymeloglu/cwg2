#include "rules/movement.h"

#include <algorithm>
#include <array>

#include "gamedata/spread.h"
#include "rules/combat_basics.h"  // unitClassOf

namespace cwg2 {

TerrainEffectSum terrainEffectSum(const BattleUnit& unit, const SpreadTable& unitTypes,
                                  const ScenarioMap& map, const TileInfoTable& tileInfo,
                                  const TerrFxTable& terrFx, const TransFxTable& transFx, int hexId,
                                  int TerrFxRow::*field, TerrainModContext ctx) {
    // Lane D: no rules code reads TileInfoTable any more (every rules/ mention only forwards it);
    // kept to avoid a large signature sweep, tracked as a ledger WATCH row (added at T8).
    (void)tileInfo;
    const MapHex* hex = hexAt(map, hexId);
    // The lifted unit's cell -1: a zero u2 skips the decomposition, the record stays the all-zero template,
    // and .TMD row 0 is overlaid (terrain-mod index 0; kLiftedHexId).
    static const MapHex kZeroCell{};
    if (hexId == kLiftedHexId) hex = &kZeroCell;
    if (!hex) return {};

    // Lane D [RE 00414c40 -> 004147a0(hex+0xc)]: the original decomposes the hex's own
    // MHX field-2 word (MapHex::u2, loaded verbatim by 00413d10 case 2), NOT the
    // tile-derived effectiveTerrFxMask -- which drops the Grass bit on every shipped
    // tree hex (re/notes/orders.md Stage 14 Lane D pin). An empty/unresolvable word
    // resolves nothing (the original folds an all-zero seed; Move 0 blocks either way).
    const bool zeroCell = hexId == kLiftedHexId;
    const std::vector<int> terrainIds = zeroCell ? std::vector<int>{} : terrFxIdsForMask(uint32_t(hex->u2), transFx);
    if (terrainIds.empty() && !zeroCell) return {};

    const int unitClass = unitClassOf(unit, unitTypes);
    if (unitClass < 0) return {};

    // SUM every decomposed bit's own `field` value (this branch only runs on
    // the tier-2 fallback -- terrFxIdsForMask's own citation: a real
    // combo, e.g. a bridge, resolves via ONE direct id and never reaches
    // this loop at all). Only reached for an UNAUTHORED multi-bit
    // combination the original never gave its own TRANSFX.TXT row.
    //
    // RESOLVED (re/notes/orders.md "STATIC PIN (Stage 9, 2026-09-08)",
    // Headline 2 point 1 -- superseding the "T15 DEFERRED ITEM" specula-
    // tion this comment carried through Stage 9): the old reading conflated
    // TWO DIFFERENT functions' accumulators. `FUN_004149e0`/`00414b30`'s
    // `_DAT_xxx += in_stack_xxx` pattern IS the seed-building step this
    // loop models (state_BuildTerrainEffects, 00414c40) -- confirmed by the
    // pin to `+=` Move (and Form/Attack/Flee/Prepared/Natural/O-*/H-*)
    // exactly like every other field; SUM is CODE-EXACT here, not an
    // interim guess. The conditional-with-flat-+2 shape this comment
    // previously attributed to Move's OWN accumulation (the
    // "class==formation-match && value!=0 && value!=0x378" gate, 0x378 =
    // 888 = Abatis's Contig? value) is a SEPARATE function entirely: the
    // pin's own step 4, the per-id ROAD-FOLLOWING loop inside
    // `state_ComputeHexMoveCost` that runs ONLY when step 3 resolves a
    // road/rail id and OVERWRITES the seed's Move with that row's Contig?
    // (movement.h's own moveCost citation, `TerrFxRow::contig`) -- not a
    // combination rule for THIS function's tier-2 decomposed-mask fallback
    // at all. Both readings turned out correct once properly attributed:
    // SUM for the seed (every field, this loop), Contig-override for the
    // separate road-following step (moveCost, not terrainEffectSum). Un-
    // changed for the common case either way: a hex with one set bit
    // reduces to exactly one row, the same result regardless.
    TerrainEffectSum out;
    for (const int terrainId : terrainIds) {
        const TerrFxRow* row = terrFx.find(terrainId, unitClass, unit.formation);
        if (!row) return {};  // never invent a missing row's cost
        out.total += row->*field;
        // Stage 10 Task 5: `allRowsNonZero` starts true (TerrainEffectSum's
        // own default) and is cleared by ANY row whose own `field` value is
        // 0 -- [RE 004149e0]'s zero-if-row-zero shape (see the struct's own
        // citation). Populated for every field, not just Dig In?/Rest --
        // cheap, and keeps this the ONE walk over `terrainIds`.
        if (row->*field == 0) out.allRowsNonZero = false;
    }
    if (zeroCell) out.allRowsNonZero = false;  // the all-zero template
    out.resolved = true;

    // Stage 10 Task 4: the `.TMD` terrain-mod overlay [RE 00414bc0 /
    // 00414c40:99-121] -- see this function's own header citation for the
    // six-column-to-field mapping and its re-derivation. Applied AFTER the
    // sum above and BEFORE any caller-side gate (moveCost's own
    // `max(seed, 0)`/[1,19] clamp runs on `out.total` after this returns).
    if (hex->terrModIdx >= 0 && hex->terrModIdx < 72 &&
        size_t(hex->terrModIdx) < map.terrainMods.size()) {
        const std::vector<int>& row = map.terrainMods[size_t(hex->terrModIdx)].raw;
        if (row.size() >= 5) {
            if (field == &TerrFxRow::move) {
                out.total += row[1];
            } else if (field == &TerrFxRow::attack) {
                if (ctx.weaponRange == 0) out.total += row[2];
            } else if (field == &TerrFxRow::coverNatural) {
                out.total += row[3];
            } else if (field == &TerrFxRow::coverPrepared) {
                out.total += row[4];
            } else if (field == &TerrFxRow::morale) {
                out.total += row[0];
            } else if (field == &TerrFxRow::flee) {
                out.total += row[1];  // 00414bc0: _DAT_0050203c += col1, unconditional
            }
            // digIn/rest/form are untouched by FUN_00414bc0 itself, not a
            // port gap.
        }
    }
    return out;
}

bool terrainAllRowsNonZero(const TerrainEffectSum& sum) { return sum.resolved && sum.allRowsNonZero; }

namespace {

// FUN_00499de0(out, 7, code): the seven decimal digits of a 7-digit .MHX side
// code, most significant first. d[0] is the LEADING digit (10^6 place: the
// road/rail TYPE for roadCode/railCode, the centre for the u12 coast code);
// d[k + 1] is hex side k (0..5), i.e. side k sits at 10^(5-k) of the trailing
// six [RE orders.md STATIC PIN step 3; Stage 14 T1 coast-code pin step 4].
// The side reading mirrors corpus_gamedata_test.cpp's corpus-verified
// `sideDigit` lambda.
std::array<int, 7> mhxCodeDigits(int code) {
    static constexpr int kPow10[7] = {1000000, 100000, 10000, 1000, 100, 10, 1};
    std::array<int, 7> d{};
    for (size_t i = 0; i < d.size(); ++i) d[i] = (code / kPow10[i]) % 10;
    return d;
}

// [RE orders.md STATIC PIN step 3] The first bit of `bits` (probed in
// order) present in `mask`, resolved to a TERRFX id via `transFx` -- the
// SAME TransFxTable::find(bit)->index join terrFxIdsForMask's own per-bit
// decomposition uses. 0 (no id) if no probed bit resolves to a positive
// index.
int probeTerrFxId(uint32_t mask, std::initializer_list<uint32_t> bits, const TransFxTable& transFx) {
    for (uint32_t bit : bits) {
        if ((mask & bit) == 0) continue;
        if (const TransFxRow* row = transFx.find(bit); row && row->index > 0) return row->index;
    }
    return 0;
}

// 00415200(D, S), the road-following probe (orders.md STATIC PIN step 3): the TERRFX id of the road
// (Road, Major Road, Sunken Road, City, in probe order) or else rail (Rail, Un-Rail) that D's
// roadCode / railCode marks on its side facing S; 0 when the two are not adjacent or no id resolves.
int roadFollowId(const ScenarioMap& map, const TransFxTable& transFx, int fromHexId, int toHexId) {
    const MapHex* toHex = hexAt(map, toHexId);
    if (!toHex) return 0;
    const std::optional<int> dir = directionToward(toHexId, fromHexId);
    if (!dir) return 0;
    // 00415200 reads D's param_1[3] = hex+0xc: the terrain word MapHex::u2 (Lane D).
    const uint32_t mask = uint32_t(toHex->u2);
    if (mhxCodeDigits(toHex->roadCode)[size_t(*dir) + 1] > 0)
        return probeTerrFxId(mask, {kTerrFxRoadBit, kTerrFxMajorRoadBit, kTerrFxSunkenRoadBit, kTerrFxCityBit},
                             transFx);
    if (mhxCodeDigits(toHex->railCode)[size_t(*dir) + 1] > 0)
        return probeTerrFxId(mask, {kTerrFxRailBit, kTerrFxUnRailBit}, transFx);
    return 0;
}

// 00415520(U, D, S), the hexside test 00414e30 runs before 00415680 (414e9e; bytes 415520..41567f). A
// .TMD row with col 1 > 0 on D admits a land unit and refuses a naval one (41555b..4155ab). Otherwise,
// with d the direction from D toward S (00474650 order), D's +0x78 code (MapHex::u12) is split into
// its seven digits and the two at the table 0x4edc48[d] = {(6,1), (1,2), (2,3), (3,4), (4,5), (5,6)}
// are read: the step is refused when neither equals the mover's naval flag (1 naval, 0 land; 415636..
// 415672). Not adjacent: the original asserts (0x5f0); here it refuses. Flee only for now; moveCost lacks it (#232).
bool hexsideAdmits(const BattleUnit& unit, const SpreadTable& unitTypes, const ScenarioMap& map, int fromHexId,
                   int toHexId) {
    const MapHex* toHex = hexAt(map, toHexId);
    if (!toHex) return false;
    const int naval = isNavalClass(unitClassOf(unit, unitTypes)) ? 1 : 0;
    if (toHex->terrModIdx != 99999 && toHex->terrModIdx >= 0 && size_t(toHex->terrModIdx) < map.terrainMods.size()) {
        const std::vector<int>& mod = map.terrainMods[size_t(toHex->terrModIdx)].raw;
        if (mod.size() > 1 && mod[1] > 0) return naval == 0;
    }
    const std::optional<int> dir = directionToward(toHexId, fromHexId);
    if (!dir) return false;
    static constexpr std::array<std::pair<size_t, size_t>, 6> kDigitPair{{{6, 1}, {1, 2}, {2, 3}, {3, 4}, {4, 5}, {5, 6}}};
    const std::array<int, 7> d = mhxCodeDigits(toHex->u12);
    const auto [a, b] = kDigitPair[size_t(*dir)];
    return d[a] == naval || d[b] == naval;
}

// 00415680 in full: `rangeField` is the flag's column (flag 1 Flee, flag 0 Move), then the shared tail.
bool terrainAdmits(const BattleUnit& unit, const SpreadTable& unitTypes, const ScenarioMap& map,
                   const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx, int hexId,
                   int TerrFxRow::*rangeField) {
    const MapHex* hex = hexAt(map, hexId);
    if (!hex) return false;
    const TerrainEffectSum range =
        terrainEffectSum(unit, unitTypes, map, tileInfo, terrFx, transFx, hexId, rangeField);
    if (!range.resolved || range.total < 1 || range.total > 19) return false;  // 004156cd..004156f3

    const int unitClass = unitClassOf(unit, unitTypes);
    constexpr int kAllWaterCode = 1111111;  // 0x10f447, 415730
    if (unitClass == 11 && hex->u12 == kAllWaterCode) return true;

    const std::array<int, 7> d = mhxCodeDigits(hex->u12);
    const int centre = d[0];
    const bool binaryCentre = centre == 0 || centre == 1;
    int water = 0;
    bool pair = false;
    for (size_t k = 1; k < d.size(); ++k) {
        if (d[k] == 1) ++water;
        if (k > 1 && binaryCentre && d[k] == centre && d[k - 1] == centre) pair = true;
    }
    if (!pair && binaryCentre && d[6] == centre && d[1] == centre) pair = true;  // 4157d0..41580c wrap

    const bool mod = hex->terrModIdx != 99999 && hex->terrModIdx >= 0 &&
                     size_t(hex->terrModIdx) < map.terrainMods.size() &&
                     map.terrainMods[size_t(hex->terrModIdx)].raw.size() > 1 &&
                     map.terrainMods[size_t(hex->terrModIdx)].raw[1] > 0;
    if (isNavalClass(unitClass)) {
        if (mod) return false;
        if (centre == 0 && water < 5 && !pair) return false;
        if (centre == 1 && water > 2) return true;
        if (centre == 1 && water > 1 && !pair) return true;
        return water > 3;
    }
    if (mod) return true;
    if (centre == 1 && water > 1 && !pair) return false;
    if (centre == 0 && water < 4) return true;
    if (centre == 0 && water < 5 && !pair) return true;
    return water < 3;
}

}  // namespace

bool retreatAdmits(const BattleUnit& unit, const SpreadTable& unitTypes, const ScenarioMap& map,
                   const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx,
                   int hexId) {
    return terrainAdmits(unit, unitTypes, map, tileInfo, terrFx, transFx, hexId, &TerrFxRow::flee);
}

bool arrivalTerrainAdmits(const BattleUnit& unit, const SpreadTable& unitTypes, const ScenarioMap& map,
                          const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx,
                          int hexId) {
    return terrainAdmits(unit, unitTypes, map, tileInfo, terrFx, transFx, hexId, &TerrFxRow::move);
}


int moveCost(const BattleUnit& unit, const SpreadTable& unitTypes, const ScenarioMap& map,
            const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx,
            int fromHexId, int toHexId) {
    const TerrainEffectSum s =
        terrainEffectSum(unit, unitTypes, map, tileInfo, terrFx, transFx, toHexId, &TerrFxRow::move);
    if (!s.resolved) return kBlockedMoveCost;

    // Pin step 1's own `Move = max(Move, 0)` clamp, then step 2's [1,19]
    // legality gate (FUN_00415680's Move-range check) -- narrower than the
    // pre-Stage-10 "> 0 or blocked" reading this function carried through
    // Stage 9 (movement.h's own citation on both): a seed of 20+ is real
    // shipped data too and is blocked exactly like a non-positive one.
    const int seed = std::max(s.total, 0);
    if (seed < 1 || seed > 19) return kBlockedMoveCost;
    // Not ported here (#232): 00414e30 runs the hexside test 00415520 before this range check
    // (hexsideAdmits; fleeStepCost applies it).

    int cost = seed;
    const MapHex* toHex = hexAt(map, toHexId);
    const MapHex* fromHex = hexAt(map, fromHexId);

    // Pin steps 3-4: road-following only applies between two hexes
    // `directionToward` actually finds adjacent (roadFollowId returns 0 otherwise -- e.g.
    // executeMove's very first step, whose `fromHexId` IS the unit's real
    // origin and so is always adjacent to the first path hex; a caller that
    // passes an unrelated `fromHexId` simply gets no road term, matching
    // the original's own D/S-adjacency precondition for FUN_00415200).
    if (const int roadId = roadFollowId(map, transFx, fromHexId, toHexId); roadId > 0) {
        // Same (id, class, formation) lookup terrainEffectSum's own
        // resolution walk uses (unitClassOf). A
        // resolved id with no row here is "never invent a missing
        // row's cost" (moveCost's longstanding contract, unchanged)
        // -- treated as no road, the seed stands.
        const int unitClass = unitClassOf(unit, unitTypes);
        if (unitClass >= 0) {
            if (const TerrFxRow* row = terrFx.find(roadId, unitClass, unit.formation)) {
                // Pin step 4: Contig REPLACES the seed (0 = "no
                // override", seed stands; 888/Abatis = flat seed+2
                // either way, TerrFxRow::contig's own citation).
                // #233: the original's loop (00414b30) also adds 2 for ANY Abatis (888) row of D, so an
                // abatis on a road costs Contig + 2, and an 888 road row gives 2, not seed + 2. fleeStepCost
                // folds as the original; this function does not yet.
                if (row->contig == 888)
                    cost = seed + 2;
                else if (row->contig != 0)
                    cost = row->contig;
            }
        }
    }

    // Pin step 7: climb, applied AFTER any road override (the pin's own
    // ordering -- "if Move != 0 && D.elev > S.elev"). Descending is free.
    // Both hexes must resolve; an unresolved fromHex (synthetic-test
    // placeholder, out-of-bounds) skips the term rather than inventing an
    // elevation delta.
    if (cost != 0 && toHex && fromHex && toHex->elevGrid > fromHex->elevGrid) {
        cost += toHex->elevGrid - fromHex->elevGrid;
    }

    // The FINAL cost must be STRICTLY positive -- 0045e900/0045c1e0's own
    // callers gate on `0 < cost`, not `0 <= cost` (movement.h's own
    // citation): every "Unlimbered" artillery formation row carries Move==0
    // even on plain Grass, and TERRFX.TXT id 13/River carries Move=-50 for
    // most classes -- both mean "not enterable by ordinary movement" here.
    return cost > 0 ? cost : kBlockedMoveCost;
}

// 00414e30(U, D, S, 0), its Flee (+0x1c) and Attack (+0x18) entries (pins-rout-target.md §4; decomp
// and bytes). The seed is 00414c40's record for D: every field summed over D's terrain ids, with the
// .TMD overlay (col 1 on Flee; col 2 on Attack only for a unit whose own weapon Range is 0, 00414c40
// reading the weapon's +0x8c). Then, in order:
//   - 00415520 (414e9e) and 00415680 with flag 0 (414ec8, Move in 1..19 plus the coast ladder) must
//     admit D, else Move and Flee are 0 (414ea3 / 414ed2 -> 4151dc..4151e6). Attack keeps the seed whatever happens.
//   - The road loop when 00415200 (414ee8) finds a road: Flee is zeroed, then for each id of
//     D's word without Stream and River (414f09..414f49) 00414b30 (41505c) adds that row's Contig to Flee when the
//     row is the road's and Contig is neither 0 nor 888, or 2 when Contig is 888 (any row: the Abatis
//     overlay on a road). A total below 1 restores the seed (41508c..415099).
//   - ZOC (fourth argument 0, 41509e..41515d): both S and D enemy ZOC, and the live MP below UNITTYPE
//     MP or D more than one hex from the unit's own hex (00434080 from +0x8c, 4150c4; 415148..415154), zero Flee.
//   - An enemy on D zeroes Flee (41517a..41518d).
// Flee has no negative clamp and no climb: both touch Move only (415192..4151c6).
FleeStepCost fleeStepCost(const BattleState& state, int unitIdx, int fromHexId, int toHexId, int mp,
                          const RuleTables& tables) {
    const auto& [unitTypes, weapons, map, tileInfo, terrFx, transFx] = tables;
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size()) return {};
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    FleeStepCost out;
    const TerrainEffectSum attack = terrainEffectSum(unit, unitTypes, map, tileInfo, terrFx, transFx, toHexId,
                                                     &TerrFxRow::attack, {weaponIntCol(unit, weapons, "Range", 0)});
    if (attack.resolved) out.attack = attack.total;
    const TerrainEffectSum seed =
        terrainEffectSum(unit, unitTypes, map, tileInfo, terrFx, transFx, toHexId, &TerrFxRow::flee);
    if (!seed.resolved || !hexsideAdmits(unit, unitTypes, map, fromHexId, toHexId) ||
        !arrivalTerrainAdmits(unit, unitTypes, map, tileInfo, terrFx, transFx, toHexId))
        return out;

    int flee = seed.total;
    if (const int roadId = roadFollowId(map, transFx, fromHexId, toHexId); roadId > 0) {
        constexpr uint32_t kStreamBit = 0x20, kRiverBit = 0x40;  // stripped at 414f09..414f40
        const MapHex* toHex = hexAt(map, toHexId);
        const int unitClass = unitClassOf(unit, unitTypes);
        int folded = 0;
        for (const int id : terrFxIdsForMask(uint32_t(toHex->u2) & ~(kStreamBit | kRiverBit), transFx)) {
            const TerrFxRow* row = terrFx.find(id, unitClass, unit.formation);
            if (!row) continue;  // the original asserts on a missing row (0x560)
            if (id == roadId && row->contig != 0 && row->contig != 888)
                folded += row->contig;
            else if (row->contig == 888)
                folded += 2;
        }
        flee = folded < 1 ? seed.total : folded;
    }

    if (isZocHex(state, unit.side, fromHexId, unitTypes, map) && isZocHex(state, unit.side, toHexId, unitTypes, map)) {
        const std::optional<int> fullMp = configuredUnitFullMp(unit, unitTypes);
        if (!fullMp || mp < *fullMp || hexDistance(toHexId, unit.hexId) > 1) flee = 0;
    }
    const std::vector<int>& occupants = state.unitsAt(toHexId);
    if (!occupants.empty() && state.units[size_t(occupants.front())].side != unit.side) flee = 0;
    out.flee = flee;
    return out;
}

}  // namespace cwg2
