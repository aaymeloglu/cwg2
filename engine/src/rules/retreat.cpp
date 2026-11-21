#include "rules/combat.h"

#include <array>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

#include "rules/indirect_fire.h"  // originalHexOnMap (00475620)
#include "rules/los.h"            // buildLosLine (004337d0)
#include "rules/movement.h"

// The retreat resolver family: 004dca30, 0048a490 (mode 0, and mode 1 as the melee
// ladder's flank probe), 00434230, 00498be0, 00498990 and the wrappers' rout
// collapse. Declarations are in combat.h.
namespace cwg2 {
namespace {

// 0048ab80 pushes 10; 0048a490 returns -1 on entry with budget < 0 (48a53f).
constexpr int kRetreatSearchBudget = 10;
// Mode-0 probe rows in probe order (48a727, 48a7f8, 48a8bc, 48a98c, 48aa55): body
// esp+0x20 (d+3), +0x68 (d+2), +0x80 (d+4), +0x38 (d+1), +0x50 (d+5). d itself is
// never probed.
constexpr std::array<int, 5> kMode0ProbeOffsets{3, 2, 4, 1, 5};
// Mode-1 flank rows (48a5ed +0x38, 48a636 +0x50).
constexpr std::array<int, 2> kMode1FlankOffsets{1, 5};

struct RetreatTables {
    const SpreadTable& unitTypes;
    const ScenarioMap& map;
    const TileInfoTable& tileInfo;
    const TerrFxTable& terrFx;
    const TransFxTable& transFx;
};

// 004dca30(col, row, unit, 1) in full; combat.h admitsOnOriginalMap has the rule
// order. Every 0048a490 and 00498990 probe goes through here.
bool admits(const BattleState& state, int unitIdx, int col, int row, const RetreatTables& t) {
    if (!originalHexOnMap(t.map, col, row)) return false;  // 4dca49
    const int hexId = hexIdOf(col, row);
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    const std::vector<int>& occupants = state.unitsAt(hexId);
    if (occupants.size() >= 2) return false;  // 4dcaa5
    if (occupants.size() == 1) {
        if (occupants[0] == unitIdx) return true;  // 4dcae8..4dcaf4: before any terrain test
        const BattleUnit& occupant = state.units[size_t(occupants[0])];
        if (occupant.side != unit.side) return false;  // 4dcb05
        if (!stackPairAllowed(unitStackOf(unit, t.unitTypes), unitStackOf(occupant, t.unitTypes))) return false;
    }
    return retreatAdmits(unit, t.unitTypes, t.map, t.tileInfo, t.terrFx, t.transFx, hexId);  // 00415680(..., 1, 0)
}

// 00434230(origin, away), Q5: the 004747e0 direction of the first 004337d0 line
// entry, in builder order and including skipped entries, that neighbours the
// origin. An adjacent away hex is its own entry 1, so its hex direction is
// returned directly, with no 00475620 bound on that branch.
int retreatFacingDirection(int originHex, int awayHex, const ScenarioMap& map) {
    if (const std::optional<int> adjacent = directionToward(originHex, awayHex)) return *adjacent;
    if (originHex == awayHex) return 0;  // count == 0: returns 0 after the drllos.c 0x207 assert
    const auto [col, row] = hexColRow(originHex);
    const auto neighbours = hexNeighbors(col, row);
    for (const LosLineEntry& e : buildLosLine(originHex, awayHex, map.info.xsize)) {
        // 00475510 composes the entry id; 004747e0 gives -1 for a neighbour off the
        // original map (00475620), so such a neighbour never matches.
        const std::optional<int> d = directionToward(originHex, hexIdOf(e.col, e.row));
        if (d && originalHexOnMap(map, neighbours[size_t(*d)].first, neighbours[size_t(*d)].second)) return *d;
    }
    // Port bound (WATCH S15-B2): no entry neighbours the origin. The original
    // asserts and leaves d = 6, which indexes past 0048a490's row tables; never
    // observed in Q5's sweeps (212,800 interior and 113,120 all-on-map pairs).
    // Treated like the count == 0 return.
    return 0;
}

// One top-level search's results (one 0048ab80 call), keyed by (origin, away, budget).
using RetreatSearchMemo = std::unordered_map<std::int64_t, std::optional<int>>;

std::optional<int> searchMode0(const BattleState& state, int unitIdx, int originHex, int awayHex,
                               int excludedHex, int budget, const RetreatTables& t, RetreatSearchMemo& memo);

// One 0048a490 mode-0 frame (budget >= 0). `excludedHex` is g_ComboAttackerHex
// (0x519e74), global to the whole recursion; below the root "away" is the parent
// origin (48ab24..48ab60). No visited set, no scoring: the first admitted hex in
// depth-first probe order wins, and a loop back to a hex whose lone occupant is
// the unit returns it.
std::optional<int> expandMode0(const BattleState& state, int unitIdx, int originHex, int awayHex,
                               int excludedHex, int budget, const RetreatTables& t, RetreatSearchMemo& memo) {
    const int d = retreatFacingDirection(originHex, awayHex, t.map);
    const auto [col, row] = hexColRow(originHex);
    const auto neighbours = hexNeighbors(col, row);
    const int side = state.units[size_t(unitIdx)].side;
    std::vector<int> fallbacks;
    for (const int k : kMode0ProbeOffsets) {
        const auto [nc, nr] = neighbours[size_t((d + k) % 6)];
        if (nc < 0 || nc >= t.map.info.xsize || nr < 0 || nr >= t.map.info.ysize) continue;
        const int hex = hexIdOf(nc, nr);
        if (hex == excludedHex) continue;
        if (admits(state, unitIdx, nc, nr, t)) return hex;
        // A fallback root holds exactly one same-side unit (48a7a6..48a7f4). The
        // original's root test has no 00475620 call: 00474650 bounds the probe to
        // [0,xsize) x [0,ysize) only. The on-map test here is a PORT ADDITION: the
        // port's movement can leave a unit on a hex the original's move-cost
        // routine 0045e900 refuses (it runs 00475620 on both endpoints), so no
        // original unit can stand there and such a hex is never a root.
        const std::vector<int>& occupants = state.unitsAt(hex);
        if (occupants.size() == 1 && state.units[size_t(occupants[0])].side == side &&
            originalHexOnMap(t.map, nc, nr))
            fallbacks.push_back(hex);
    }
    for (const int root : fallbacks)
        if (const std::optional<int> found =
                searchMode0(state, unitIdx, root, originHex, excludedHex, budget - 1, t, memo))
            return found;
    return std::nullopt;
}

// 0048a490 mode 0 with its budget test (48a53f). The recursion is at most 11
// frames deep (budget 10..0) with up to 5 roots per frame, so the original walks
// up to ~5^11 frames; that worst case needs an origin it cannot loop back to (a
// two-unit stack) inside an exit-less blob of lone friends (a lone origin ends
// through the own-hex loop). A frame's result is a pure function of (origin,
// away, budget) for one board, unit and excluded hex, so the port caches it for
// the duration of one top-level search. The memo is per call and exact: it
// returns what the uncached recursion would, with no cut-off, visited set or
// pruning, only fewer repeats of an identical frame.
std::optional<int> searchMode0(const BattleState& state, int unitIdx, int originHex, int awayHex,
                               int excludedHex, int budget, const RetreatTables& t, RetreatSearchMemo& memo) {
    if (budget < 0) return std::nullopt;
    const std::int64_t key = (std::int64_t(originHex) * 10000 + awayHex) * 16 + budget;
    if (const auto it = memo.find(key); it != memo.end()) return it->second;
    const std::optional<int> result = expandMode0(state, unitIdx, originHex, awayHex, excludedHex, budget, t, memo);
    memo.emplace(key, result);
    return result;
}

// 0048ab80(unit, origin, away, 0): pushes budget 10 into 0048a490 mode 0, with a
// fresh memo. `excludedHex` is g_ComboAttackerHex.
std::optional<int> topLevelSearch(const BattleState& state, int unitIdx, int originHex, int awayHex,
                                  int excludedHex, const RetreatTables& t) {
    RetreatSearchMemo memo;
    return searchMode0(state, unitIdx, originHex, awayHex, excludedHex, kRetreatSearchBudget, t, memo);
}

// Every wrapper's rout store (Q6): formation <- 0, then (the two history calls,
// unported) the outcome code <- 2, before 00498be0 / 00498990.
void collapseRoutedUnit(BattleUnit& unit) {
    unit.formation = 0;
    unit.outcomeCode = kOutcomeRouted;
}

}  // namespace

bool admitsOnOriginalMap(const BattleState& state, int unitIdx, int hexId, const SpreadTable& unitTypes,
                         const ScenarioMap& map, const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                         const TransFxTable& transFx) {
    const auto [col, row] = hexColRow(hexId);
    return admits(state, unitIdx, col, row, RetreatTables{unitTypes, map, tileInfo, terrFx, transFx});
}

bool flankFallbackExists(const BattleState& state, int attackerIdx, int fromHexId, int targetHexId,
                         const SpreadTable& unitTypes, const ScenarioMap& map, const TileInfoTable& tileInfo,
                         const TerrFxTable& terrFx, const TransFxTable& transFx) {
    const RetreatTables t{unitTypes, map, tileInfo, terrFx, transFx};
    const auto [targetCol, targetRow] = hexColRow(targetHexId);
    if (admits(state, attackerIdx, targetCol, targetRow, t)) return true;  // 48a5cf
    const auto [col, row] = hexColRow(fromHexId);
    const auto neighbours = hexNeighbors(col, row);
    const int d = retreatFacingDirection(fromHexId, targetHexId, map);
    for (const int k : kMode1FlankOffsets) {
        const auto [nc, nr] = neighbours[size_t((d + k) % 6)];
        if (admits(state, attackerIdx, nc, nr, t)) return true;
    }
    return false;
}

std::optional<int> findRetreatHex(const BattleState& state, int unitIdx, int awayFromHex,
                                  const SpreadTable& unitTypes, const ScenarioMap& map,
                                  const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                  const TransFxTable& transFx) {
    // 00498be0 498c5c..498c87: 0048ab80(unit, g_ComboDefenderHex, g_ComboAttackerHex, 0).
    return topLevelSearch(state, unitIdx, state.units[size_t(unitIdx)].hexId, awayFromHex, awayFromHex,
                          RetreatTables{unitTypes, map, tileInfo, terrFx, transFx});
}

namespace {

// 00498be0's found branch for its wrapper callers (all six push mode 0, flag 1, so
// 498eb3/498ec0 always pass), 498ec4..498fc0, in order, all BEFORE the move:
// 4946c0 clears the facing history (again at 498f94..498fa9); 00475180's result is
// unused; supply -2, or 0 when 2 or less (498edb..498ef7); the 494750 pool update,
// 004c4860 and the string-28 NOTICE (the shell's) and the 00403650 clip are not
// state; 004671a0(unit, 0, 5) then 00467340(unit, 0, 5) roll stat8 then stat7 down
// (rollFoundBranchStats); 00467860 recomputes stat9 (+0x7c, 498f90) at the hex the
// unit is leaving, from the rolled stats; then 0044d710: dug-in (+0xd0) <- 0 and
// formation (+0xb0) <- 0 for UNITTYPE class 2, 4, 7 or 8 (44d75b..44d76f), before
// 0045c1e0 moves it.
//
// 004671a0 / 00467340 with sel 0, kind 5: the TERRFX field of the unit's current hex
// (00414c40) is H-Defend +0x60 (stat8) / O-Defend +0x5c (stat7); N = |v|, plus the
// 00466610 time-of-day boost when N > 0, then round(N * 0.5) ([0x4ea268]); 00466b80
// (unit, N, 1) counts N draws below p (combat.h statDamageSuccessProbability, mode
// 1); the stat drops by the count, floored at 1. Port bound (WATCH S15-B16): the
// difficulty-2 +15 term (0044acf0's unit within 3 hexes and in formation 1) is
// taken as false.
void rollFoundBranchStats(BattleState& state, int unitIdx, const RetreatTables& t, const RetreatRollInputs& rolls) {
    BattleUnit& unit = state.units[size_t(unitIdx)];
    const int p = statDamageSuccessProbability(rolls.difficulty, StatDamageMode::kAdd, /*rearAttackEligible=*/false,
                                               unit.stat10, unit.stat11, leaderU7For(state, unit));
    constexpr double kFormulaSeverityCap = 0.5;  // 004ea268
    for (const auto& [field, stat] : {std::pair{&TerrFxRow::defendDamage8, &BattleUnit::stat8},
                                      std::pair{&TerrFxRow::defendDamage7, &BattleUnit::stat7}}) {
        const TerrainEffectSum sum =
            terrainEffectSum(unit, t.unitTypes, t.map, t.tileInfo, t.terrFx, t.transFx, unit.hexId, field);
        int magnitude = sum.resolved ? std::abs(sum.total) : 0;
        if (magnitude > 0) magnitude += rolls.timeOfDayBonus;
        const int n = roundHalfAway(double(magnitude) * kFormulaSeverityCap);
        const int before = unit.*stat;
        unit.*stat = rollStatDamage(unit.*stat, n, p, StatDamageMode::kSubtract, rolls.rng);
        if (rolls.log)
            rolls.log->push_back({unitIdx, DecrementSource::kFoundBranch, 5, stat == &BattleUnit::stat8 ? 8 : 7, n,
                                  p, before, unit.*stat});
    }
}

// The wrapper path's extra inputs: WEAPON.TXT for the morale refresh and the rolls.
struct WrapperPath {
    const SpreadTable& weapons;
    const RetreatRollInputs& rolls;
};

void applyFoundBranch(BattleState& state, int unitIdx, const RetreatTables& t, const WrapperPath& wrapper) {
    BattleUnit& unit = state.units[size_t(unitIdx)];
    unit.supply = unit.supply > 2 ? unit.supply - 2 : 0;
    rollFoundBranchStats(state, unitIdx, t, wrapper.rolls);
    refreshUnitMorale(state, unitIdx, t.unitTypes, wrapper.weapons, t.terrFx, t.transFx, t.tileInfo, t.map);
    unit.dugIn = false;
    const int unitClass = unitClassOf(unit, t.unitTypes);
    if (unitClass == 2 || unitClass == 4 || unitClass == 7 || unitClass == 8) unit.formation = 0;
}

// The search and its two outcomes. `wrapper` is non-null on the wrappers' 00498be0
// path (resolveMoraleOutcome) and null for the half-start stand-in, whose original
// counterpart is 00497760, not 00498be0 (WATCH S15-B5).
RetreatResolution retreatOrDestroy(BattleState& state, int unitIdx, int attackFromHex, const RetreatTables& t,
                                   const WrapperPath* wrapper) {
    RetreatResolution result;
    BattleUnit& unit = state.units[size_t(unitIdx)];
    const std::optional<int> hex = topLevelSearch(state, unitIdx, unit.hexId, attackFromHex, attackFromHex, t);
    // 498c99..498cad: the unit's own hex (+0x8c), or g_ComboDefenderHex in mode 0,
    // means trapped. The port's search origin IS the unit's hex, so one test covers
    // both. A rout's formation and outcome code were already written by the caller.
    if (hex && *hex != unit.hexId) {
        unit.attackedFromDir = {};  // 4946c0 and 498f94..498fa9
        if (wrapper) applyFoundBranch(state, unitIdx, t, *wrapper);
        state.moveUnit(unitIdx, *hex);  // 0044d710 -> 0045c1e0
        result.retreated = true;
        result.destinationHexId = *hex;
        return result;
    }

    // Trapped (Q8): removed (004974c0), +0xac 5 (498e1f; slot outcome 5 at 498e3b
    // keeps 00497760 from running). The presenter picks string 31 (adjacent) or 33
    // from the start hexes (battle_screen.cpp trapped-notice block). Both tallies
    // stay in losses.eliminated: Q8's 0x7d0f98 / 0x7d0f90 are not the accumulators
    // state.md maps to the report rows.
    state.losses.eliminated[size_t(unit.side)] += unit.men;
    unit.men = 0;
    unit.outcomeCode = kOutcomeRemoved;
    state.evictUnit(unitIdx);
    // A wrapper deletes the unit only at its tail (0046c670, 48b7da/48b7e4 and the
    // matching sites), after every leader roll; resolveAttack clears this at its end.
    if (wrapper) state.removalsPendingThisAttack.push_back(unitIdx);
    result.destroyed = true;
    return result;
}

}  // namespace

RetreatResolution resolveRetreatOrDestroy(BattleState& state, int unitIdx, int attackFromHex,
                                          MoraleOutcome outcome, const SpreadTable& unitTypes,
                                          const ScenarioMap& map, const TileInfoTable& tileInfo,
                                          const TerrFxTable& terrFx, const TransFxTable& transFx) {
    if (outcome == MoraleOutcome::kStandFast) return {};
    return retreatOrDestroy(state, unitIdx, attackFromHex, RetreatTables{unitTypes, map, tileInfo, terrFx, transFx},
                            nullptr);
}

MoraleOutcome moraleCheck(const BattleState& state, int unitIdx, int opponentIdx, const SpreadTable& unitTypes,
                          const SpreadTable& weapons, const TerrFxTable& terrFx, const TransFxTable& transFx,
                          const TileInfoTable& tileInfo, const ScenarioMap& map, bool coverRearState) {
    const MoraleOutcome rout = routCheck(state, unitIdx, opponentIdx, unitTypes);
    if (rout != MoraleOutcome::kStandFast) return rout;
    return retreatCheck(state, unitIdx, opponentIdx, unitTypes, weapons, terrFx, transFx, tileInfo, map,
                        coverRearState);
}

MoraleOutcomeResult resolveMoraleOutcome(BattleState& state, int unitIdx, int opponentIdx, int awayFromHex,
                                         const SpreadTable& unitTypes, const SpreadTable& weapons,
                                         const TerrFxTable& terrFx, const TransFxTable& transFx,
                                         const TileInfoTable& tileInfo, const ScenarioMap& map,
                                         const RetreatRollInputs& rolls, bool coverRearState) {
    const MoraleOutcome outcome = moraleCheck(state, unitIdx, opponentIdx, unitTypes, weapons, terrFx, transFx,
                                              tileInfo, map, coverRearState);
    // Defender rout sites 48b50e, 48ce9d, 48e4a7, 48f369 (the exchange-2 sites
    // 48c121/48dabc have no port pass): collapse before the search, on the found and
    // the trapped branch alike (Q6). In the port this also precedes return fire and
    // the second-exchange decrement of the same defender loop (the original fires
    // first): accepted, WATCH S15-B3.
    if (outcome == MoraleOutcome::kRout) collapseRoutedUnit(state.units[size_t(unitIdx)]);
    const WrapperPath wrapper{weapons, rolls};
    const RetreatResolution retreat =
        outcome == MoraleOutcome::kStandFast
            ? RetreatResolution{}
            : retreatOrDestroy(state, unitIdx, awayFromHex, RetreatTables{unitTypes, map, tileInfo, terrFx, transFx},
                               &wrapper);

    MoraleOutcomeResult out;
    out.retreat = retreat;
    if (retreat.destroyed) {
        out.kind = CombatOutcomeKind::kSurrenderDestroy;
    } else if (retreat.retreated) {
        // A legal-hex kRout moves like kRetreat but is a different VIDEO.TXT action
        // (av.md: action 3 Rout vs action 2 Retreat).
        out.kind = outcome == MoraleOutcome::kRout ? CombatOutcomeKind::kRout : CombatOutcomeKind::kRetreat;
        out.retreatHexId = retreat.destinationHexId;
    }
    return out;
}

AttackerRelocation chooseAttackerRelocation(const BattleState& state, int attackerIdx, int defenderHex,
                                            const SpreadTable& unitTypes, const ScenarioMap& map,
                                            const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                            const TransFxTable& transFx) {
    const RetreatTables t{unitTypes, map, tileInfo, terrFx, transFx};
    // g_ComboAttackerHex: 0048e740 never lifts its attacker (Q6), so it is the unit's hex.
    const int attackerHex = state.units[size_t(attackerIdx)].hexId;
    const auto [col, row] = hexColRow(attackerHex);
    AttackerRelocation out;
    if (admits(state, attackerIdx, col, row, t)) {  // 4989d9
        out.hexId = attackerHex;
        return out;
    }
    for (const auto& [nc, nr] : hexNeighbors(col, row)) {  // 4989eb..498a55, d = 0..5
        // Redundant with admits' own 00475620 test (an off-map -1 decodes to (0, -1) and
        // fails it); kept so the loop reads in the original's order.
        if (!originalHexOnMap(map, nc, nr)) continue;
        const int hex = hexIdOf(nc, nr);
        if (!directionToward(defenderHex, hex)) continue;  // 004748a0(g_ComboDefenderHex, hex)
        if (admits(state, attackerIdx, nc, nr, t)) {
            out.hexId = hex;
            return out;
        }
    }
    // 498a5c..498a9a: 0048ab80(attacker, g_ComboAttackerHex, g_ComboDefenderHex, 0), so
    // the origin is also the excluded hex and a loop back to it is skipped. The
    // original does not check the result: on -1 it fails the 004dca30 re-check, calls the
    // CanStackUnitHere assert (combatrl.c 0xc35, 498af8 -> 004842c0) and then reaches
    // 00497550 with hex -1 (498b11). Port bound (WATCH S15-B1): the port keeps the hex.
    const std::optional<int> found = topLevelSearch(state, attackerIdx, attackerHex, defenderHex, attackerHex, t);
    out.searched = true;
    out.hexId = found.value_or(attackerHex);
    return out;
}

MoraleOutcomeResult relocateBrokenAttacker(BattleState& state, int attackerIdx, MoraleOutcome outcome,
                                           int defenderHex, const SpreadTable& unitTypes, const ScenarioMap& map,
                                           const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                           const TransFxTable& transFx) {
    MoraleOutcomeResult out;
    if (outcome == MoraleOutcome::kStandFast) return out;  // 48f434: slot outcome 0
    BattleUnit& attacker = state.units[size_t(attackerIdx)];
    if (outcome == MoraleOutcome::kRout) collapseRoutedUnit(attacker);  // 48f450, 48f46c
    const AttackerRelocation where =
        chooseAttackerRelocation(state, attackerIdx, defenderHex, unitTypes, map, tileInfo, terrFx, transFx);
    if (where.searched) attacker.outcomeCode = kOutcomeRouted;  // 498a70 (+0xac), 498a7b (slot); no formation write
    state.moveUnit(attackerIdx, where.hexId);  // 00497550; a no-op on its own hex
    out.kind = outcome == MoraleOutcome::kRout || where.searched ? CombatOutcomeKind::kRout
                                                                 : CombatOutcomeKind::kRetreat;
    // 00498990 and 00497550 never write +0xa4..+0xa9; an outcome-2 attacker goes on to the
    // unported 00497760, which clears them (497d71). Port bound: cleared here for kRout.
    if (out.kind == CombatOutcomeKind::kRout) attacker.attackedFromDir = {};
    out.retreatHexId = where.hexId;
    if (out.kind == CombatOutcomeKind::kRetreat) {
        // 498b21: slot outcome still 1. The string-29 NOTICE (498b40..498b53) is the
        // shell's, keyed on this kind; 00475180's result is unused. 498b6a..498b9e:
        // supply >= 2 loses 2, else drops to 0. 00403650(attacker, hex, 2) and the
        // 00494750(attacker, removed, 1, 0, 1) pool update are not ported (WATCH S15-B4).
        attacker.supply = attacker.supply >= 2 ? attacker.supply - 2 : 0;
    }
    return out;
}

}  // namespace cwg2
