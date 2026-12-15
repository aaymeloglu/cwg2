#include "rules/movement.h"

#include <algorithm>
#include <array>

#include "rules/combat.h"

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

namespace {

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

// 00414e30's road loop (414ee8..415099), the same arithmetic on Move (+0x10) and Flee (+0x1c): when
// 00415200 (roadFollowId) finds a road or rail id, the column is zeroed and, over the ids of D's word
// without Stream (0x20) and River (0x40) (414f09..414f49), 00414b30 (41505c) adds the row's Contig when
// the row is the road's and its Contig is neither 0 nor 888, or 2 for any row whose Contig is 888 (the
// Abatis overlay). A total below 1 restores `seed` (41508c..415099). So an abatis on a road costs the
// road's Contig + 2, and a road row whose own Contig is 888 gives 2. No road id: `seed`.
int roadFoldedCost(const BattleUnit& unit, const SpreadTable& unitTypes, const ScenarioMap& map,
                   const TerrFxTable& terrFx, const TransFxTable& transFx, int fromHexId, int toHexId, int seed) {
    const int roadId = roadFollowId(map, transFx, fromHexId, toHexId);
    if (roadId <= 0) return seed;
    constexpr uint32_t kStreamBit = 0x20, kRiverBit = 0x40;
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
    return folded < 1 ? seed : folded;
}

// The hex's .TMD row has column 1 > 0: 00415520 admits only a land unit (41555b..4155ab), 00415680
// refuses a naval one and admits a land one.
bool terrainModBarsNaval(const ScenarioMap& map, const MapHex& hex) {
    if (hex.terrModIdx == 99999 || hex.terrModIdx < 0 || size_t(hex.terrModIdx) >= map.terrainMods.size())
        return false;
    const std::vector<int>& mod = map.terrainMods[size_t(hex.terrModIdx)].raw;
    return mod.size() > 1 && mod[1] > 0;
}

// 00415520(U, D, S), the hexside test 00414e30 runs before 00415680 (414e9e; bytes 415520..41567f). A
// .TMD row with col 1 > 0 on D admits a land unit and refuses a naval one (41555b..4155ab). Otherwise,
// with d the direction from D toward S (00474650 order), D's +0x78 code (MapHex::u12) is split into
// its seven digits and the two at the table 0x4edc48[d] = {(6,1), (1,2), (2,3), (3,4), (4,5), (5,6)}
// are read: the step is refused when neither equals the mover's naval flag (1 naval, 0 land; 415636..
// 415672). Not adjacent: the original asserts (0x5f0); here it refuses.
bool hexsideAdmits(const BattleUnit& unit, const SpreadTable& unitTypes, const ScenarioMap& map, int fromHexId,
                   int toHexId) {
    const MapHex* toHex = hexAt(map, toHexId);
    if (!toHex) return false;
    const int naval = isNavalClass(unitClassOf(unit, unitTypes)) ? 1 : 0;
    if (terrainModBarsNaval(map, *toHex)) return naval == 0;
    const std::optional<int> dir = directionToward(toHexId, fromHexId);
    if (!dir) return false;
    static constexpr std::array<std::pair<size_t, size_t>, 6> kDigitPair{{{6, 1}, {1, 2}, {2, 3}, {3, 4}, {4, 5}, {5, 6}}};
    const std::array<int, 7> d = mhxCodeDigits(toHex->u12);
    const auto [a, b] = kDigitPair[size_t(*dir)];
    return d[a] == naval || d[b] == naval;
}

// 00415680's range test (4156c5..4156f3): the flag's column of D's seed record in 1..19.
bool rangeAdmits(const TerrainEffectSum& range) { return range.resolved && range.total >= 1 && range.total <= 19; }

// 00415680's coast ladder (4156fd..), the shared tail after its range test.
bool coastLadderAdmits(int unitClass, const ScenarioMap& map, const MapHex& hex) {
    constexpr int kAllWaterCode = 1111111;  // 0x10f447, 415730
    if (unitClass == 11 && hex.u12 == kAllWaterCode) return true;

    const std::array<int, 7> d = mhxCodeDigits(hex.u12);
    const int centre = d[0];
    const bool binaryCentre = centre == 0 || centre == 1;
    int water = 0;
    bool pair = false;
    for (size_t k = 1; k < d.size(); ++k) {
        if (d[k] == 1) ++water;
        if (k > 1 && binaryCentre && d[k] == centre && d[k - 1] == centre) pair = true;
    }
    if (!pair && binaryCentre && d[6] == centre && d[1] == centre) pair = true;  // 4157d0..41580c wrap

    const bool mod = terrainModBarsNaval(map, hex);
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

// 00415680 on a seed record already built: `range` (the flag's column of D's record) in 1..19, then D's
// coast ladder. False for an unresolved hex.
bool rangeAndLadderAdmit(const BattleUnit& unit, const SpreadTable& unitTypes, const ScenarioMap& map, int hexId,
                         const TerrainEffectSum& range) {
    const MapHex* hex = hexAt(map, hexId);
    return hex && rangeAdmits(range) && coastLadderAdmits(unitClassOf(unit, unitTypes), map, *hex);
}

// 00415680 in full: `rangeField` is the flag's column (flag 1 Flee, flag 0 Move), then the ladder.
bool terrainAdmits(const BattleUnit& unit, const SpreadTable& unitTypes, const ScenarioMap& map,
                   const TileInfoTable& tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx, int hexId,
                   int TerrFxRow::*rangeField) {
    return rangeAndLadderAdmit(unit, unitTypes, map, hexId,
                               terrainEffectSum(unit, unitTypes, map, tileInfo, terrFx, transFx, hexId, rangeField));
}

// 00414e30's legality for the step S -> D (414e99..414ed2): 00415520 (414e9e), then 00415680 (414ec8) on
// the seed record 00414c40 built for D (0x5020f0). `range` is that record's column for 00415680's flag,
// which is 00414e30's own fourth argument: Move (0) for an ordinary move and the rout flight, Flee (1) for
// 00498be0's retreat. Either refusal zeroes Move and Flee (4151dc); the road loop runs only after both.
bool stepAdmits(const BattleUnit& unit, const SpreadTable& unitTypes, const ScenarioMap& map, int fromHexId,
                int toHexId, const TerrainEffectSum& range) {
    return hexsideAdmits(unit, unitTypes, map, fromHexId, toHexId) &&
           rangeAndLadderAdmit(unit, unitTypes, map, toHexId, range);
}

}  // namespace

bool usesWaterSupplyIcon(const ScenarioMap& map, const MapHex& hex) {
    // 0045acf0 matches the class-11 coast test, including the all-water
    // shortcut before the .TMD override. There is no Move or Flee test.
    return coastLadderAdmits(11, map, hex);
}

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
    // 00414e30's legality with fourth argument 0: the hexside test (#232), then 00415680 on Move, its range
    // and its coast ladder (#258).
    if (!stepAdmits(unit, unitTypes, map, fromHexId, toHexId, s)) return kBlockedMoveCost;
    const int seed = s.total;  // in 1..19

    // The road loop (#233), shared with fleeStepCost.
    int cost = roadFoldedCost(unit, unitTypes, map, terrFx, transFx, fromHexId, toHexId, seed);

    // Climb (415192..4151c6): when Move is nonzero and D is higher than S, the difference is added;
    // descending is free. An unresolved hex skips the term.
    const MapHex* toHex = hexAt(map, toHexId);
    const MapHex* fromHex = hexAt(map, fromHexId);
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

// 00414e30(U, D, S, mode), its Flee (+0x1c) and Attack (+0x18) entries (pins-rout-target.md §4; decomp
// and bytes). The seed is 00414c40's record for D: every field summed over D's terrain ids, with the
// .TMD overlay (col 1 on Flee; col 2 on Attack only for a unit whose own weapon Range is 0, 00414c40
// reading the weapon's +0x8c). `mode` is 00414e30's fourth argument (FleeMode). Then, in order:
//   - stepAdmits: 00415520 (414e9e) and 00415680 with the mode as its flag (414ec8; Move in 1..19 for the
//     flight, Flee for the retreat, then the coast ladder) must admit D, else Move and Flee are 0
//     (414ea3 / 414ed2 -> 4151dc..4151e6). Attack keeps the seed whatever happens.
//   - The road loop when 00415200 (414ee8) finds a road (roadFoldedCost, shared with moveCost).
//   - ZOC, the flight only (41509e skips it for a nonzero mode; 4150ac..41515d): both S and D enemy ZOC,
//     and the live MP below UNITTYPE MP or D more than one hex from the unit's own hex (00434080 from
//     +0x8c, 4150c4; 415148..415154), zero Flee.
//   - An enemy on D zeroes Flee (41517a..41518d), either mode.
// Flee has no negative clamp and no climb: both touch Move only (415192..4151c6).
FleeStepCost fleeStepCost(const BattleState& state, int unitIdx, int fromHexId, int toHexId, int mp,
                          const RuleTables& tables, FleeMode mode) {
    const auto& [unitTypes, weapons, map, tileInfo, terrFx, transFx] = tables;
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size()) return {};
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    FleeStepCost out;
    const TerrainEffectSum attack = terrainEffectSum(unit, unitTypes, map, tileInfo, terrFx, transFx, toHexId,
                                                     &TerrFxRow::attack, {weaponIntCol(unit, weapons, "Range", 0)});
    if (attack.resolved) out.attack = attack.total;
    const TerrainEffectSum seed =
        terrainEffectSum(unit, unitTypes, map, tileInfo, terrFx, transFx, toHexId, &TerrFxRow::flee);
    if (!seed.resolved) return out;
    const bool retreat = mode == FleeMode::kRetreat;
    const TerrainEffectSum range =
        retreat ? seed : terrainEffectSum(unit, unitTypes, map, tileInfo, terrFx, transFx, toHexId, &TerrFxRow::move);
    if (!stepAdmits(unit, unitTypes, map, fromHexId, toHexId, range)) return out;

    int flee = roadFoldedCost(unit, unitTypes, map, terrFx, transFx, fromHexId, toHexId, seed.total);

    if (!retreat && isZocHex(state, unit.side, fromHexId, unitTypes, map) &&
        isZocHex(state, unit.side, toHexId, unitTypes, map)) {
        const std::optional<int> fullMp = configuredUnitFullMp(unit, unitTypes);
        if (!fullMp || mp < *fullMp || hexDistance(toHexId, unit.hexId) > 1) flee = 0;
    }
    if (enemyOccupied(state, unit.side, toHexId)) flee = 0;  // 41518d
    out.flee = flee;
    return out;
}

// 00414e30 (414f4e..41507a) and 00414b30. The road loop clears both fatigue
// fields and adds them for every retained row, even when Contig is zero.
void applyMarchFatigue(BattleState& state, int unitIdx, int from, int to, const RuleTables& t,
                       const StatRollInputs& rolls) {
    if (rolls.difficulty == 0 || !rolls.marchRng) return;
    BattleUnit& unit = state.units[size_t(unitIdx)];
    const auto* hex = hexAt(t.map, to);
    if (!hex) return;
    uint32_t mask = uint32_t(hex->u2);
    if (roadFollowId(t.map, t.transFx, from, to)) mask &= ~(0x20u | 0x40u);
    int health = 0, org = 0;
    for (int id : terrFxIdsForMask(mask, t.transFx)) {
        const auto* row = t.terrFx.find(id, unitClassOf(unit, t.unitTypes), unit.formation);
        if (!row) continue;
        health += row->moveFatigue8;
        org += row->moveFatigue7;
    }

    // 45e100 before 45df00. The index into each table is day, twilight, night.
    const int phase = rolls.timeOfDayBonus == 4 ? 2 : rolls.timeOfDayBonus == 2 ? 1 : 0;
    const bool ai = state.aiControlled[size_t(state.currentSide)];
    Rng& rng = *rolls.marchRng;
    if (rolls.difficulty == 1) {
        // 4f3fc0 and 4f4050, expressed as the first roll giving one and two points.
        constexpr int regular[3][2] = {{6, 11}, {4, 11}, {3, 10}};
        constexpr int autoPlay[3][2] = {{8, 12}, {7, 11}, {5, 11}};
        const auto subtract = [&](int value, int n, const int* cut) {
            for (int i = 0; i < n; ++i) {
                const int draw = rng.roll(0, 11);
                value -= (draw >= cut[0]) + (draw >= cut[1]);
            }
            return std::max(1, value);
        };
        unit.stat8 = subtract(unit.stat8, health, ai ? autoPlay[phase] : regular[phase]);
        unit.stat7 = subtract(unit.stat7, org, regular[phase]);
    } else {
        constexpr int healthWeight[] = {327, 420, 513};
        constexpr int orgWeight[] = {286, 368, 449};
        constexpr int aiOrgWeight[] = {163, 245, 327};
        const int base = 3 * unit.stat11 + 2 * leaderU7For(state, unit) + unit.stat10 + unit.stat9;
        // 45e2b7 and 45e0b9 are inclusive. Compare as integers to avoid a
        // rounded quotient at an exact boundary. The health roll reads pre-step org.
        const auto subtract = [&](int value, int n, int weight, int divisor) {
            for (int i = 0; i < n; ++i) {
                const int draw = rng.roll(0, 99);
                if (divisor > 0 && draw * divisor <= weight * 100) --value;
            }
            return std::max(1, value);
        };
        unit.stat8 = subtract(unit.stat8, health, healthWeight[phase], base + unit.stat7);
        unit.stat7 = subtract(unit.stat7, org, (ai ? aiOrgWeight : orgWeight)[phase], base);
    }
}

}  // namespace cwg2
