#include "rules/retreat.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

#include "rules/indirect_fire.h"  // originalHexOnMap (00475620)
#include "rules/org_chart.h"           // commandingHqNearInLine
#include "rules/los.h"            // buildLosLine (004337d0)
#include "rules/movement.h"
#include "rules/rule_tables.h"
#include "rules/stat_roller.h"

// The retreat resolver family: 004dca30, 0048a490 (mode 0, and mode 1 as the melee
// ladder's flank probe), 00434230, 00498be0, 00498990 and the wrappers' rout
// collapse. Declarations are in retreat.h.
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

}  // namespace

// 004dca30(col, row, unit, flag) in full; combat.h admitsOnOriginalMap has the rule order. `selfIdx`
// is the unit's board index (-1 for a reinforcement not yet placed); `fleeFlag` is the flag passed on
// to 00415680 (1 Flee for retreat probes, 0 Move for arrival).
bool admitsUnit(const BattleState& state, const BattleUnit& unit, int selfIdx, int col, int row,
                const RuleTables& t, bool fleeFlag) {
    if (!originalHexOnMap(t.map, col, row)) return false;  // 4dca49
    const int hexId = hexIdOf(col, row);
    const std::vector<int>& occupants = state.unitsAt(hexId);
    if (occupants.size() >= 2) return false;  // 4dcaa5
    if (occupants.size() == 1) {
        if (occupants[0] == selfIdx) return true;  // 4dcae8..4dcaf4: before any terrain test
        const BattleUnit& occupant = state.units[size_t(occupants[0])];
        if (occupant.side != unit.side) return false;  // 4dcb05
        if (!stackPairAllowed(unitStackOf(unit, t.unitTypes), unitStackOf(occupant, t.unitTypes))) return false;
    }
    return fleeFlag ? retreatAdmits(unit, t.unitTypes, t.map, t.tileInfo, t.terrFx, t.transFx, hexId)
                    : arrivalTerrainAdmits(unit, t.unitTypes, t.map, t.tileInfo, t.terrFx, t.transFx, hexId);
}

namespace {

// 004dca30(col, row, unit, 1). Every 0048a490 and 00498990 probe goes through here.
bool admits(const BattleState& state, int unitIdx, int col, int row, const RuleTables& t) {
    return admitsUnit(state, state.units[size_t(unitIdx)], unitIdx, col, row, t, /*fleeFlag=*/true);
}

// One top-level search's results (one 0048ab80 call), keyed by (origin, away, budget).
using RetreatSearchMemo = std::unordered_map<std::int64_t, std::optional<int>>;

std::optional<int> searchMode0(const BattleState& state, int unitIdx, int originHex, int awayHex,
                               int excludedHex, int budget, const RuleTables& t, RetreatSearchMemo& memo);

// One 0048a490 mode-0 frame (budget >= 0). `excludedHex` is g_ComboAttackerHex
// (0x519e74), global to the whole recursion; below the root "away" is the parent
// origin (48ab24..48ab60). No visited set, no scoring: the first admitted hex in
// depth-first probe order wins, and a loop back to a hex whose lone occupant is
// the unit returns it.
std::optional<int> expandMode0(const BattleState& state, int unitIdx, int originHex, int awayHex,
                               int excludedHex, int budget, const RuleTables& t, RetreatSearchMemo& memo) {
    const int d = hexFacingDirection(originHex, awayHex, t.map);
    const auto [col, row] = hexColRow(originHex);
    const auto neighbours = hexNeighbors(col, row);
    const int side = state.units[size_t(unitIdx)].side;
    std::vector<int> fallbacks;
    for (const int k : kMode0ProbeOffsets) {
        const auto [nc, nr] = neighbours[size_t((d + k) % 6)];
        if (!inMapBounds(t.map, nc, nr)) continue;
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
                               int excludedHex, int budget, const RuleTables& t, RetreatSearchMemo& memo) {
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
                                  int excludedHex, const RuleTables& t) {
    RetreatSearchMemo memo;
    return searchMode0(state, unitIdx, originHex, awayHex, excludedHex, kRetreatSearchBudget, t, memo);
}

}  // namespace

// 00434230(origin, away), Q5: the 004747e0 direction of the first 004337d0 line
// entry, in builder order and including skipped entries, that neighbours the
// origin. An adjacent away hex is its own entry 1, so its hex direction is
// returned directly, with no 00475620 bound on that branch.
int hexFacingDirection(int originHex, int awayHex, const ScenarioMap& map) {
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

void collapseRoutedUnit(BattleUnit& unit) {
    unit.formation = 0;
    unit.outcomeCode = kOutcomeRouted;
}

bool admitsOnOriginalMap(const BattleState& state, int unitIdx, int hexId, const RuleTables& t) {
    const auto [col, row] = hexColRow(hexId);
    return admits(state, unitIdx, col, row, t);
}

bool flankFallbackExists(const BattleState& state, int attackerIdx, int fromHexId, int targetHexId,
                         const RuleTables& t) {
    const auto [targetCol, targetRow] = hexColRow(targetHexId);
    if (admits(state, attackerIdx, targetCol, targetRow, t)) return true;  // 48a5cf
    const auto [col, row] = hexColRow(fromHexId);
    const auto neighbours = hexNeighbors(col, row);
    const int d = hexFacingDirection(fromHexId, targetHexId, t.map);
    for (const int k : kMode1FlankOffsets) {
        const auto [nc, nr] = neighbours[size_t((d + k) % 6)];
        if (admits(state, attackerIdx, nc, nr, t)) return true;
    }
    return false;
}

std::optional<int> findRetreatHex(const BattleState& state, int unitIdx, int awayFromHex, const RuleTables& t) {
    // 00498be0 498c5c..498c87: 0048ab80(unit, g_ComboDefenderHex, g_ComboAttackerHex, 0).
    return topLevelSearch(state, unitIdx, state.units[size_t(unitIdx)].hexId, awayFromHex, awayFromHex, t);
}

namespace {

// 00498be0's found branch for its wrapper callers (all six push mode 0, flag 1, so
// 498eb3/498ec0 always pass), 498ec4..498fc0, in order, all BEFORE the move:
// 4946c0 clears the facing history (again at 498f94..498fa9); 00475180's result is
// unused; supply -2, or 0 when 2 or less (498edb..498ef7); 00494750(unit, taken, 1, 0, 0)
// (498f0d) credits the amount taken to the enemy (captureSupply); 004c4860, the string-28
// NOTICE (the shell's) and the 00403650 clip are not state; 004671a0(unit, 0, 5) then
// 00467340(unit, 0, 5) roll stat8 then stat7 down (rollFoundBranchStats); 00467860
// recomputes stat9 (+0x7c, 498f90) at the hex the unit is leaving, from the rolled
// stats; then 0044d710: dug-in (+0xd0) <- 0 and formation (+0xb0) <- 0 for UNITTYPE
// class 2, 4, 7 or 8 (44d75b..44d76f), before
// 0045c1e0 moves it.
//
// 004671a0 / 00467340 with sel 0, kind 5: the TERRFX field of the unit's current hex
// (00414c40) is H-Defend +0x60 (stat8) / O-Defend +0x5c (stat7); N = |v|, plus the
// 00466610 time-of-day boost when N > 0, then round(N * 0.5) ([0x4ea268]); 00466b80
// (unit, N, 1) returns f(N, p) (stat_roller.h: srand(0) per call, so no stream draws;
// p is statDamageSuccessProbability's mode 1, so its difficulty-2 +15 applies and here
// makes the drop larger); the stat drops by it, floored at 1.
void rollFoundBranchStats(BattleState& state, int unitIdx, const RuleTables& t, const StatRollInputs& rolls) {
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    const int p = statDamageSuccessProbability(rolls.difficulty, StatDamageMode::kAdd,
                                               commandingHqNearInLine(state, unit), unit.stat10, unit.stat11,
                                               leaderU7For(state, unit));
    for (const auto& [field, stat] : {std::pair{&TerrFxRow::defendDamage8, &BattleUnit::stat8},
                                      std::pair{&TerrFxRow::defendDamage7, &BattleUnit::stat7}}) {
        const TerrainEffectSum sum =
            terrainEffectSum(unit, t.unitTypes, t.map, t.tileInfo, t.terrFx, t.transFx, unit.hexId, field);
        int magnitude = sum.resolved ? std::abs(sum.total) : 0;
        if (magnitude > 0) magnitude += rolls.timeOfDayBonus;
        const int n = roundHalfAway(double(magnitude) * kFormulaSeverityCap);
        rollStatRecorded(state, unitIdx, stat, n, p, StatDamageMode::kSubtract, DecrementSource::kFoundBranch, 5,
                         rolls.log);
    }
}

// Returns the supply 498f0d credited.
int applyFoundBranch(BattleState& state, int unitIdx, const RuleTables& t, const StatRollInputs& rolls,
                     bool sameSide) {
    BattleUnit& unit = state.units[size_t(unitIdx)];
    const int taken = std::min(unit.supply, 2);  // 498ee2..498ef7: 2, or all of it when 2 or less
    unit.supply -= taken;
    // 498f0d, after the store, skipped when [0x4f9ef8] is set (498efd): 0048e740's same-side flag, the
    // port's AttackResult::friendlyFire (an indirect scatter onto a friendly hex; Stage 43 ruling 5).
    const int captured = sameSide ? 0 : captureSupply(state, unitIdx, taken, t.weapons);
    rollFoundBranchStats(state, unitIdx, t, rolls);
    // 498f90. Always overwritten, unread, by the retreat move's tail store at the destination (#104).
    refreshUnitMorale(state, unitIdx, t);
    unit.dugIn = false;
    const int unitClass = unitClassOf(unit, t.unitTypes);
    if (unitClass == 2 || unitClass == 4 || unitClass == 7 || unitClass == 8) unit.formation = 0;
    return captured;
}

// The 00497760 stand-in's supply (Andy's ruling 1, Stage 43): 00497760's flee arrival inside an attack
// ([0x4f2794] != 0, 497d79) reads and zeroes the routed unit's whole supply (497d98..497da6), then
// 00494750(unit, supply, 1, 0, p2) (497dad) credits it to the enemy. The port has no 00497760 (#45) and no
// flee move: the unit stays where 00498be0 / 00498990 left it. Port bound: 00497760's early delete of a unit
// already at its flee target (00497eb0), which credits nothing, cannot arise without a flee target.
int surrenderRoutedSupply(BattleState& state, int unitIdx, const RuleTables& t) {
    BattleUnit& unit = state.units[size_t(unitIdx)];
    const int count = unit.supply;
    unit.supply = 0;
    return captureSupply(state, unitIdx, count, t.weapons);
}

// The weapon-cost mode 00494750 is called with when a unit is removed with no retreat (captureWeaponCost):
// - 00498be0 (a wrapper): 498dc8 passes 2, surrendered, when 004748a0(g_ComboDefenderHex,
//   g_ComboAttackerHex) holds (498d0a; the string-31 branch), else 3, destroyed (498daf).
// - The half-start stand-in for 00497760: 00497760 removes a unit at two sites (bytes, decomp).
//   - 497c21 (mode 2) is the surrender when the flee finds no path. Its block needs g_AttackInProgress
//     [0x4f2794] == 0 (bytes, 497b38), so it is the half-start sweep's (inferred): the stand-in's empty
//     search. Its [0x4f9ef8] == 0 gate reads the last attack's friendly-fire flag, which the port does
//     not keep (port bound: taken as 0).
//   - 497829 (mode 3) is the deletion of a unit that has reached its flee target (00497eb0: +0xe4 flee
//     state, +0xe8 target hex; bytes 497ece/497ef6). The port has no flee target, so it is not carried
//     (#45, the 00497760 port).
WeaponCapture trappedCaptureMode(int targetHex, int attackFromHex, bool wrapper) {
    if (!wrapper) return WeaponCapture::kHalfMen;
    return directionToward(targetHex, attackFromHex) ? WeaponCapture::kHalfMen : WeaponCapture::kEighthMen;
}

// The search and its two outcomes. `wrapperRolls` (the found branch's roll inputs) is
// non-null on the wrappers' 00498be0 path (resolveMoraleOutcome) and null for the
// half-start stand-in, whose original counterpart is 00497760, not 00498be0 (WATCH S15-B5).
// `targetHex` is g_ComboDefenderHex (0x519e70): 00498be0 searches from it, not from the unit's
// hex (498c6b..498c87: 0048ab80(unit, [0x519e70], [0x519e74], mode)). The two differ only for a
// defender resolved again in exchange 2 after it moved in exchange 1 (audit F5). `sameSide` gates
// the found branch's supply credit (applyFoundBranch).
RetreatResolution retreatOrDestroy(BattleState& state, int unitIdx, int attackFromHex, int targetHex,
                                   const RuleTables& t, const StatRollInputs* wrapperRolls, bool sameSide) {
    RetreatResolution result;
    BattleUnit& unit = state.units[size_t(unitIdx)];
    const std::optional<int> hex = topLevelSearch(state, unitIdx, targetHex, attackFromHex, attackFromHex, t);
    // 498c99..498cad: the unit's own hex (+0x8c), or g_ComboDefenderHex in mode 0 (every
    // caller here), means trapped. A rout's formation and outcome code were already written
    // by the caller.
    if (hex && *hex != unit.hexId && *hex != targetHex) {
        unit.attackedFromDir = {};  // 4946c0 and 498f94..498fa9
        if (wrapperRolls) result.supplyCaptured = applyFoundBranch(state, unitIdx, t, *wrapperRolls, sameSide);
        state.moveUnit(unitIdx, *hex);  // 0044d710 -> 0045c1e0
        // 0045c1e0's tail stores a refreshed stat9 for the mover at the hex it ends on (45cbaf /
        // 45cbc7, #104), whichever caller: 44d78b (this retreat) and 497d68 (00497760's flee) too.
        refreshUnitMorale(state, unitIdx, t);
        // 0045c1e0 writes the owner byte on every stepped hex (45c7b1/45c951), flee or not (#63).
        // Its VP capture (44c260 at 45caf3) needs modal 0x76's answer, asked only when
        // fleeing_unit == 0; a retreat passes 1 (44d78b), so no VP. Port bound: the port moves
        // straight to the destination, so a multi-step flee path (a defender resolved again in
        // exchange 2 after it moved) claims only the destination.
        state.vpOwner[*hex] = unit.side;
        result.retreated = true;
        result.destinationHexId = *hex;
        return result;
    }

    // Trapped (Q8): removed (004974c0), +0xac 5 (498e1f; slot outcome 5 at 498e3b
    // keeps 00497760 from running). The presenter picks string 31 (adjacent) or 33
    // from the start hexes (battle_screen.cpp trapped-notice block). Both tallies
    // stay in losses.eliminated: Q8's 0x7d0f98 / 0x7d0f90 are not the accumulators
    // state.md maps to the report rows.
    // DEVIATION (#64, original defect, not ported): the trapped path has no +0xbc store
    // and sets no out flag, so in a held Charge's exchange 2 the original has the unit
    // fight again at full men, be resolved again and, with slot 2 and a found hex, come
    // back on the map undeleted; 0048c510's exchange-2 tail (48dd0a) also skips a flagged
    // trapped slot and never deletes it. The port zeroes the men here, the slot sits out
    // exchange 2 (melee_resolution.cpp resolveDefenders) and the tail always deletes it. 00462190 still reads the men (menBeforeRemoval). Until the tail, its
    // +0x8c reads -1 (BattleState::recordHexId, #91). The original's re-resolved slot can be trapped
    // again and credit its weapon cost and its supply a second time at 498dc8; the port credits both once (below).
    // The zero is also what the battle end reports to the org (DEVIATION #191, campaign_writeback.cpp).
    state.losses.eliminated[size_t(unit.side)] += unit.men;
    result.menBeforeRemoval = unit.men;
    captureWeaponCost(state, unitIdx, unit.men, trappedCaptureMode(targetHex, attackFromHex, wrapperRolls != nullptr),
                      t.weapons);  // on the men before the zero below
    // 00494750(unit, supply, 1, mode, 0): the whole supply, on the men before the zero. 498dc8 (ungated) leaves
    // the supply as it is; 497c21 (gated on [0x4f9ef8], the last 0048e740's flag, taken as 0: see
    // trappedCaptureMode) zeroes it first (497bc3/497bc5), which an
    // evicted unit cannot show. The half-start's credit reaches no report cell: the next attack's CR 1 zeroes
    // [0x6026cc] before anything reads it.
    result.supplyCaptured = captureSupply(state, unitIdx, unit.supply, t.weapons);
    unit.men = 0;
    unit.outcomeCode = kOutcomeRemoved;
    state.evictUnit(unitIdx);
    // A wrapper deletes the unit only at its tail (0046c670, 48b7da/48b7e4 and the
    // matching sites), after every leader roll; resolveAttack clears this at its end.
    if (wrapperRolls) state.removalsPendingThisAttack.push_back(unitIdx);
    result.destroyed = true;
    return result;
}

}  // namespace

RetreatResolution resolveRetreatOrDestroy(BattleState& state, int unitIdx, int attackFromHex,
                                          MoraleOutcome outcome, const RuleTables& t) {
    if (outcome == MoraleOutcome::kStandFast) return {};
    return retreatOrDestroy(state, unitIdx, attackFromHex, state.units[size_t(unitIdx)].hexId, t, nullptr,
                            /*sameSide=*/false);
}

DefenderSlotResolution resolveDefenderSlotOutcome(BattleState& state, int unitIdx, int slotOutcome, int awayFromHex,
                                                  int targetHex, const RuleTables& t, const StatRollInputs& rolls,
                                                  bool sameSide) {
    DefenderSlotResolution out;
    out.slotOutcome = slotOutcome;
    if (slotOutcome == 0) return out;
    // Defender rout sites 48b50e, 48ce9d, 48e4a7, 48f369 (the exchange-2 sites
    // 48c121/48dabc have no port pass): collapse before the search, on the found and
    // the trapped branch alike (Q6). In the ranged port this still precedes the port's
    // return round, which the original does not have: accepted, WATCH S15-B3.
    if (slotOutcome == 2) collapseRoutedUnit(state.units[size_t(unitIdx)]);
    const RetreatResolution retreat = retreatOrDestroy(state, unitIdx, awayFromHex, targetHex, t, &rolls, sameSide);
    out.morale.retreat = retreat;
    out.morale.supplyCaptured = retreat.supplyCaptured;
    if (retreat.destroyed) {
        out.morale.kind = CombatOutcomeKind::kSurrenderDestroy;
        out.slotOutcome = 5;  // 498e3b
    } else if (retreat.retreated) {
        // A legal-hex rout moves like a retreat but is a different VIDEO.TXT action
        // (av.md: action 3 Rout vs action 2 Retreat).
        out.morale.kind = slotOutcome == 2 ? CombatOutcomeKind::kRout : CombatOutcomeKind::kRetreat;
        out.morale.retreatHexId = retreat.destinationHexId;
        // A routed defender's 00497760(D, 0) follows its 00498be0 at every wrapper site (48b598, 48c1a6,
        // 48cf2f, 48db47, 48e531, 48f402); its supply goes to counter 0.
        if (slotOutcome == 2) out.morale.supplyCaptured += surrenderRoutedSupply(state, unitIdx, t);
    }
    return out;
}

void applyRoutCheckStore(BattleState& state, int unitIdx, const RuleTables& t, const StatRollInputs& rolls,
                         Rng& rng) {
    state.units[size_t(unitIdx)].stat7 = 1;
    rollRoutHealth(state, unitIdx, t, rolls, rng);
}

MoraleOutcome moraleCheckWithRoutStore(BattleState& state, int unitIdx, int opponentIdx, const RuleTables& t,
                                       const StatRollInputs& rolls, Rng& rng, bool coverRearState, int slotBefore,
                                       bool routCheckRuns) {
    if (routCheckRuns && routCheck(state, unitIdx, opponentIdx, t.unitTypes) != MoraleOutcome::kStandFast) {
        applyRoutCheckStore(state, unitIdx, t, rolls, rng);
        return MoraleOutcome::kRout;
    }
    if (slotBefore == 2) return MoraleOutcome::kRout;  // 48f30e: 00463f20 skipped
    return retreatCheck(state, unitIdx, opponentIdx, t.unitTypes, t.weapons, t.terrFx, t.transFx, t.tileInfo, t.map,
                        rolls.difficulty, coverRearState);
}

MoraleOutcomeResult resolveMoraleOutcome(BattleState& state, int unitIdx, int opponentIdx, int awayFromHex,
                                         const RuleTables& t, const StatRollInputs& rolls, Rng& rng,
                                         bool coverRearState, bool routCheckRuns, bool sameSide) {
    // 0048dee0 runs its 00463df0 loop (and so the 48e3db store) only when the attacker's entry +0xac is 0
    // (48e387); a unit with a non-zero +0xac can open a ranged or short attack (#86, combat.md Stage 29), and
    // resolveFireExchange passes routCheckRuns false for one. With the loop skipped the original's defender
    // slots keep their pre-fire 00464330 values (48e0d1) for 48e470 and the 48e5aa strip gate; the port
    // starts them at 0 (#67), so each goes to retreatCheck.
    const MoraleOutcome outcome = moraleCheckWithRoutStore(state, unitIdx, opponentIdx, t, rolls, rng, coverRearState,
                                                           /*slotBefore=*/0, routCheckRuns);
    // The ranged and short wrappers resolve a defender still on the target hex.
    const int targetHex = state.units[size_t(unitIdx)].hexId;
    return resolveDefenderSlotOutcome(state, unitIdx, static_cast<int>(outcome), awayFromHex, targetHex, t, rolls,
                                      sameSide)
        .morale;
}

AttackerRelocation chooseAttackerRelocation(const BattleState& state, int attackerIdx, int attackerHex,
                                            int defenderHex, const RuleTables& t) {
    const auto [col, row] = hexColRow(attackerHex);
    AttackerRelocation out;
    if (admits(state, attackerIdx, col, row, t)) {  // 4989d9
        out.hexId = attackerHex;
        return out;
    }
    for (const auto& [nc, nr] : hexNeighbors(col, row)) {  // 4989eb..498a55, d = 0..5
        // Redundant with admits' own 00475620 test (an off-map -1 decodes to (0, -1) and
        // fails it); kept so the loop reads in the original's order.
        if (!originalHexOnMap(t.map, nc, nr)) continue;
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

MoraleOutcomeResult relocateBrokenAttacker(BattleState& state, int attackerIdx, int slotOutcome, int attackerHex,
                                           int defenderHex, const RuleTables& t) {
    MoraleOutcomeResult out;
    BattleUnit& attacker = state.units[size_t(attackerIdx)];
    const AttackerRelocation where = chooseAttackerRelocation(state, attackerIdx, attackerHex, defenderHex, t);
    int slot = slotOutcome;
    if (where.searched) {
        attacker.outcomeCode = kOutcomeRouted;  // 498a70 (+0xac); 498a7b slot <- 2; no formation write
        slot = 2;
    }
    state.placeUnitInRosterOrder(attackerIdx, where.hexId);  // 00497550 (412950: roster order)
    out.retreatHexId = where.hexId;
    if (slot == 2) {
        out.kind = CombatOutcomeKind::kRout;
        // 00498990 and 00497550 never write +0xa4..+0xa9; an outcome-2 attacker goes on to the
        // unported 00497760, which clears them (497d71). Port bound: cleared here.
        attacker.attackedFromDir = {};
        out.supplyCaptured = surrenderRoutedSupply(state, attackerIdx, t);  // 00497760(A, 1) at 498bbd
    } else if (slot == 1) {
        out.kind = CombatOutcomeKind::kRetreat;
        // 498b21: slot outcome still 1. The string-29 NOTICE (498b40..498b53) is the
        // shell's, keyed on this kind; 00475180's result is unused. 498b6a..498b9e:
        // supply >= 2 loses 2, else drops to 0; 00494750(attacker, taken, 1, 0, 1) (498bac) credits
        // the amount taken to the defender's side. 00403650(attacker, hex, 2) is the clip.
        const int taken = std::min(attacker.supply, 2);
        attacker.supply -= taken;
        out.supplyCaptured = captureSupply(state, attackerIdx, taken, t.weapons);
    }
    return out;
}

void rollRoutHealth(BattleState& state, int unitIdx, const RuleTables& t, const StatRollInputs& rolls, Rng& rng) {
    BattleUnit& unit = state.units[size_t(unitIdx)];
    const TerrainEffectSum sum = terrainEffectSum(unit, t.unitTypes, t.map, t.tileInfo, t.terrFx, t.transFx,
                                                  unit.hexId, &TerrFxRow::defendDamage8);  // 467262: role 0
    int n = sum.resolved ? std::abs(sum.total) : 0;  // 467271..467274
    if (n > 0) n += rolls.timeOfDayBonus;            // 46728a
    const int p = liveStatRollProbability(rolls.difficulty, unit.stat10, unit.stat11);
    const int before = unit.stat8;
    unit.stat8 = std::max(1, unit.stat8 - liveStatRollSuccesses(rng, n, p));  // 4672fa, floor 467307
    if (rolls.log) rolls.log->push_back({unitIdx, DecrementSource::kRoutHealth, 6, 8, n, p, before, unit.stat8});
}

}  // namespace cwg2
