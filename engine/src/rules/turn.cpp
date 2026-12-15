#include "rules/turn.h"
#include "rules/spotting.h"

#include <algorithm>
#include <optional>
#include <utility>

#include "gamedata/turn_schedule.h"
#include "rules/combat.h"
#include "rules/combat_basics.h"  // roundHalfAway (00475250)
#include "rules/movement.h"  // hexColRow/hexIdOf/hexNeighbors
#include "rules/org_chart.h"
#include "rules/retreat.h"   // admitsUnit (004dca30)
#include "rules/vp_accrual.h"  // accrueHeldHexVp (0045a8a0)

namespace cwg2 {

namespace {

// 00449cb0's nine passes per org, one per UNITTYPE.TXT class (Q4; 00449cb0.c lines 25-243): class 4
// ("Infantry HQ") first, then 11, 12, the combined set {7,8,9,10} (one pass, roster order within it),
// then 2, 3, 6, 5, 1. A class outside the list is never queued. re/notes/battlefield.md "SELECTION
// LOGIC -- ANSWERED".
const std::vector<std::vector<int>>& classPriorityGroups() {
    static const std::vector<std::vector<int>> kGroups = {
        {4}, {11}, {12}, {7, 8, 9, 10}, {2}, {3}, {6}, {5}, {1},
    };
    return kGroups;
}


// state_ResetUnitsForNewTurn (004c0970, orders.md §5b) -- called from
// state_StartSideHalf. It has no side test (4c0987..4c09e9 walk every roster
// unit), so every reset below applies to both sides at every half start (#62).
void resetUnitsForNewTurn(BattleState& state, const SpreadTable& unitTypes) {
    for (BattleUnit& bu : state.units) {
        // +0xcc (4c09c0) and the attacked-from bytes +0xa4..+0xa9 (4c09c7..4c09da):
        // both describe the attacks since the last half start.
        bu.defensesThisTurn = 0;
        bu.attackedFromDir = {};
        // +0xf0 &= 0xffffd75e, which includes the FIRED flag (orders.md §5b).
        bu.fired = false;
        // +0xa0 = UNITTYPE[typeIdx].MP (g_UnitTypeTable +0x30), unconditionally: the type
        // table's MP rating, not the .UDT movePoints snapshot buildBattleState seeded.
        // `unitFullMp` degrades to the current mp when the column or row is unresolved.
        bu.mp = unitFullMp(bu, unitTypes);
        // Port bookkeeping for the bulk-resupply gate (battle_state.h), not an original
        // field; it stays scoped to the side whose half begins.
        if (bu.side == state.currentSide) bu.movedThisHalf = false;
    }
}

// state_ArriveReinforcements (004c0320, orders.md §5c's CORRECTED/SCOPED
// pin -- the roster-side mechanism wired to the live renderer/camera,
// ported in preference to the on-board state_PlaceDueReinforcements twin).
// Parameterized by `side`/`turn` (not read off `state.currentSide`/
// `state.turn` directly) because the ORIGINAL calls this same function
// TWICE per half-transition, at two different points relative to the flip
// (see endHalf's own citation): 004c0070 (ui.tsv:404) calls it for the
// ENDING side before the flip, at the turn value still in effect;
// 004c02d0 (ui.tsv:406) calls it for the NEW side after the flip. (A
// round-2 pass read the trailing 0/1 call-site arguments as a silent/
// visible mode flag -- REFUTED by round-3: state_ArriveReinforcements'
// own recovered signature is 2-param, the 3rd argument is never read by
// the callee, and both outcome branches call the identical
// FUN_00483e50(0x66,0,0,...) regardless of caller. See orders.md §5c's
// own REFUTED note and endHalf's citation for the corrected picture --
// both passes' placements are now surfaced to the caller.) The entry hex is
// the unit's own stored roster hexId (udt.md field 12), or a neighbour of it.
//
// Admission (#78; re/notes/orders.md "Stage 20"): per due unit (+0x98 <= turn, +0x98 != 0), in
// roster order, with its formation zeroed for the tests: 004dca30(col, row, unit, 0) on the stored
// hex (on-map, occupancy and stack pair, 00415680's Move column and coast tail), then on refusal the
// 00474650 neighbours k = 0..5, the first that admits replacing the stored hex. A unit no hex admits
// stays pending with its arrival turn, so the next pass retries it. Each arrival is on the board
// before the next unit is tested.
std::optional<int> admittedArrivalHex(const BattleState& state, const BattleUnit& bu, const RuleTables& t) {
    BattleUnit probe = bu;
    probe.formation = 0;  // +0xb0 saved, zeroed and restored around the tests
    const auto [col, row] = hexColRow(bu.hexId);
    if (admitsUnit(state, probe, /*selfIdx=*/-1, col, row, t, /*fleeFlag=*/false)) return bu.hexId;
    for (const auto& [nc, nr] : hexNeighbors(col, row))
        if (admitsUnit(state, probe, /*selfIdx=*/-1, nc, nr, t, /*fleeFlag=*/false)) return hexIdOf(nc, nr);
    return std::nullopt;
}

std::vector<ArrivalInfo> arriveReinforcements(BattleState& state, int side, int turn, const RuleTables& t) {
    std::vector<ArrivalInfo> arrivals;
    std::vector<BattleUnit> stillPending;
    stillPending.reserve(state.pendingReinforcements.size());
    for (BattleUnit& bu : state.pendingReinforcements) {
        const bool due = bu.side == side && bu.arrivalTurn != 0 && bu.arrivalTurn <= turn;
        const std::optional<int> hex = due ? admittedArrivalHex(state, bu, t) : std::nullopt;
        if (!hex) {
            stillPending.push_back(std::move(bu));
            continue;
        }
        // udt.md field 12: the arrival zeroes +0x98, the same "< 1 == eligible" state an at-start
        // unit has (BattleScreen::findFirstPlayerUnit reads it for selectability).
        bu.arrivalTurn = 0;
        bu.hexId = *hex;
        const int idx = state.addUnit(std::move(bu));
        // 004c0320 then calls 00412950 on the arrival cell: the cell is rebuilt in roster order
        // and takes the arriving unit's side as its owner (412b1d), no VP (#63).
        state.placeUnitInRosterOrder(idx, state.units[size_t(idx)].hexId);
        arrivals.push_back(ArrivalInfo{idx});
    }
    state.pendingReinforcements = std::move(stillPending);
    return arrivals;
}

}  // namespace

std::vector<int> unitSelectionOrder(const BattleState& state, const SpreadTable& unitTypes, int admit) {
    std::vector<int> candidates;
    for (size_t i = 0; i < state.units.size(); ++i) {
        const BattleUnit& u = state.units[i];
        // 449d55..449d82 uses the live arrival field and MP. Routed units
        // with MP still qualify. A reinforcement can precede a starting unit.
        if (u.side != state.currentSide || u.arrivalTurn >= 1 || state.removedFromRoster(u)) continue;
        if (u.mp <= 0 && int(i) != admit) continue;
        if (validOrg(state, u.orgIdx)) candidates.push_back(int(i));
    }
    std::sort(candidates.begin(), candidates.end(), [&](int a, int b) {
        return state.units[size_t(a)].rosterIndex < state.units[size_t(b)].rosterIndex;
    });

    // 0044a350 checks the corps ancestor, including the corps itself.
    // Preserve the shell's existing corps-level bound for level=3 maps
    // (stage45-pins-unit-cycling.md Q3/Q6).
    const int classCol = findColumn(unitTypes, "class");
    std::vector<int> queue;
    for (const OrgState& org : state.orgs) {
        if (org.side != state.currentSide || org.level != 0) continue;
        for (const auto& group : classPriorityGroups()) {
            for (int idx : candidates) {
                const BattleUnit& u = state.units[size_t(idx)];
                if (state.orgs[size_t(u.orgIdx)].ancestorIds[0] != org.id) continue;
                const int cls = cellIntAt(unitTypes, u.unitTypeIdx, classCol, -1);
                if (std::find(group.begin(), group.end(), cls) != group.end()) queue.push_back(idx);
            }
        }
    }
    return queue;
}

std::optional<int> autoSelectForHalf(BattleState& state, const RuleTables& tables) {
    const auto queue = unitSelectionOrder(state, tables.unitTypes);
    if (queue.empty()) return std::nullopt;
    return autoSelectForHalf(state, tables, queue.front());
}

std::optional<int> autoSelectForHalf(BattleState& state, const RuleTables& tables, std::optional<int> head) {
    if (head) refreshUnitMorale(state, *head, tables);
    return head;
}

EndHalfResult TurnController::endHalf(BattleState& state, const RuleTables& tables, bool dayHalf,
                                     const std::function<bool(BattleState&)>& beforeNewSideStart) {
    std::vector<ArrivalInfo> endingSideArrivals = closeHalf(state, tables, dayHalf);
    auto result = startNextHalf(state, tables, std::move(endingSideArrivals), beforeNewSideStart);
    // BattleScreen uses startNextHalf directly and selects after its notices.
    if (!result.battleEnd.over) autoSelectForHalf(state, tables);
    return result;
}

std::vector<ArrivalInfo> TurnController::closeHalf(BattleState& state, const RuleTables& tables, bool dayHalf) {
    if (state.fogOfWar) refreshSpotting(state, tables);  // 004bf710 before 004c0070
    // 1. end-half work for the ENDING side. state_EndSideHalf itself (TOP of
    //    the original function, BEFORE the flip, orders.md §5a) was never
    //    chased past its on-board (vestigial) reinforcement pass by RE-prep
    //    A -- nothing ported from IT. But state_AdvanceTurnCampaign's own
    //    004c0070 wrapper (ui.tsv:404, Stage 6 Task 7 spec review's
    //    callgraph re-walk) runs a reinforcement-arrival pass for the ending
    //    side, at the turn value still in effect -- ported here, before the
    //    flip. Its placements are real (mutates state.units/unitsByHex_) AND
    //    surfaced (round-3 spec review: the earlier "silent by design"
    //    reading is REFUTED -- state_ArriveReinforcements never branches on
    //    a mode, so there is no code-level basis for suppressing this pass's
    //    modal while showing the other's; see orders.md §5c's own REFUTED
    //    note).
    const int endingSide = state.currentSide;
    std::vector<ArrivalInfo> arrivals = arriveReinforcements(state, endingSide, state.turn, tables);
    // 1b. 0045a8a0 for the ending side (4bf7b9 pushes [0x5f3164]), after its arrivals: an arrival that
    //     takes a VP hex accrues it this half (#108, pins-vp.md §2).
    accrueHeldHexVp(state, tables.map, endingSide, dayHalf);
    return arrivals;
}

EndHalfResult TurnController::flipHalf(BattleState& state) {
    EndHalfResult result;
    const int endingSide = state.currentSide;

    // 2. flip.
    state.currentSide = 1 - state.currentSide;

    // 3. turn++ / schedule-index advance, ONE event, ONLY on the
    //    0x3a1->0x3a0 transition -- i.e. only when the ENDING side was the
    //    SECOND-half side (!firstPlayer), so the NEW half is the first
    //    player's (orders.md §5a). Keyed off firstPlayer, NOT a hardcoded
    //    "endingSide == 1": when Union opens (firstPlayer==1, e.g. Antietam)
    //    the second half is side 0's, and the turn rolls over when side 0's
    //    half ends. `endingSide != state.firstPlayer` == "the second half just
    //    ended" for either opener.
    if (endingSide != state.firstPlayer) {
        ++state.turn;
        result.turnAdvanced = true;
    }
    return result;
}

EndHalfResult TurnController::startNextHalf(BattleState& state, const RuleTables& tables,
                                           std::vector<ArrivalInfo> endingSideArrivals,
                                           const std::function<bool(BattleState&)>& beforeNewSideStart) {
    const SpreadTable& unitTypes = tables.unitTypes;
    EndHalfResult result = flipHalf(state);
    result.endingSideArrivals = std::move(endingSideArrivals);

    // 3b. 004bf710's 00497f60 (the routed rally sweep) for the NEW side, before 004c02d0's
    //     arrivals and resets (#80): a forced retreat can take or free a hex an arrival's
    //     admission then reads.
    //     A sweep delete that empties the new side ends the battle (#83): 0046c670's tail
    //     (46c810) re-enters 004bf710, whose 0x3a1 arm runs 004c0750 with the new side current
    //     and ends on own-side elimination (4c0800). [0x4ed160] stays 1, so 004c02d0 is skipped.
    //     DEVIATION: from 0x3a0 (the new side is the first player) the nested advance hands the
    //     half over instead (4bf803, 4bf869) and leaves [0x4ed160] stuck at 1 until a load, an
    //     original bug. The port ends the battle in both cases (Andy's ruling on #83).
    if (beforeNewSideStart && beforeNewSideStart(state)) {
        result.battleEnd = {true, BattleEndReason::kOwnEliminated, 1 - state.currentSide};
        return result;
    }

    // 4. start-half work for the NEW current side -- 004c02d0 (ui.tsv:406,
    //    mode=1, Stage 6 Task 7 spec review): "calls
    //    state_ArriveReinforcements... THEN state_ResetUnitsForNewTurn" --
    //    the arrivals-then-resets ORDER is CONFIRMED by this row directly,
    //    not a judgment call. It also means a unit arriving THIS half-start
    //    gets the SAME fired-clear/MP-refresh pass every other unit of its
    //    side gets, rather than being left on whatever MP value
    //    buildBattleState's roster-snapshot seeded it with.
    result.arrivals = arriveReinforcements(state, state.currentSide, state.turn, tables);
    resetUnitsForNewTurn(state, unitTypes);
    refreshCommanderBands(state);  // 004c02d0, after arrivals and reset
    if (state.fogOfWar) refreshSpotting(state, tables);  // 004bf710 after 004c02d0

    return result;
}

bool TurnController::isDayHalf(const GameDataPaths& paths, const ScenarioInfo& info, const BattleState& state) {
    return turnSchedulePeriod(paths, turnScheduleIndex(paths, info, state.turn)) == 0;
}

bool TurnController::isNight(const GameDataPaths& paths, const ScenarioInfo& info,
                             const BattleState& state) {
    return turnScheduleIsNight(paths, turnScheduleIndex(paths, info, state.turn));
}

int TurnController::dayPhaseBonus(const GameDataPaths& paths, const ScenarioInfo& info,
                                  const BattleState& state) {
    return turnScheduleDamageBoost(paths, turnScheduleIndex(paths, info, state.turn));
}

bool sideHasLivingUnits(const BattleState& state, int side) {
    // DEVIATION (#91, ruled by Andy 2026-11-24 as an original defect): 004c08b0 tests +0xac != 3,
    // and nothing live stores 3 there, so the original counts a casualties-only 0-man unit as living
    // and keeps the battle going. The port treats a 0-man unit as destroyed (men > 0 here, eviction
    // in applyCasualtySeverity). re/notes/orders.md "Stage 24".
    for (const BattleUnit& bu : state.units)
        if (bu.side == side && bu.men > 0) return true;
    // A unit still due to arrive as a reinforcement is NOT eliminated: the
    // original's roster scan (state_CheckSideHasLivingUnits 004c08b0 -- turn.h,
    // "a status != 3 unit") walks the FULL roster, so a not-yet-arrived unit
    // (status != 3) counts as living. Scanning only state.units would let the
    // battle be declared over while a side still has a reinforcement due --
    // surfaced by Stage 6 Task 13 wiring checkBattleEnd onto the live end-turn
    // path (a reinforcement-only side would otherwise read as eliminated the
    // half before its unit lands). pendingReinforcements is the port's holding
    // area for exactly those due units (battle_state.h).
    for (const BattleUnit& bu : state.pendingReinforcements)
        if (bu.side == side && bu.men > 0) return true;
    return false;
}

bool eitherSideEliminated(const BattleState& state) {
    return !sideHasLivingUnits(state, 0) || !sideHasLivingUnits(state, 1);
}

EarlyFinish earlyFinishDirection(const BattleState& state, int side) {
    int favoured = -1;
    if (sideHasLivingUnits(state, 0)) favoured = 0;       // 430e94: 00475680(0)
    else if (sideHasLivingUnits(state, 1)) favoured = 1;  // 430ea1: 00475680(1)
    if (favoured < 0) return EarlyFinish::kNotEarly;      // both rosters empty: a0 = a1 = 0 (430e94..430ec8)
    return favoured == side ? EarlyFinish::kFavorsSide : EarlyFinish::kFavorsEnemy;
}

BattleEndResult TurnController::checkBattleEnd(const BattleState& state, int totalTurns) {
    const int own = state.currentSide;
    const int enemy = 1 - own;

    // 1. own side eliminated -> the enemy wins (state_CheckSideHasLivingUnits
    //    (g_CurrentPlayer, 1) first, per 004c0750's own ordering).
    // 2. opposing side eliminated -> the current side wins.
    if (eitherSideEliminated(state))
        return sideHasLivingUnits(state, own) ? BattleEndResult{true, BattleEndReason::kEnemyEliminated, own}
                                              : BattleEndResult{true, BattleEndReason::kOwnEliminated, enemy};
    // 3. turn limit -- SECOND HALF only AND turn == total exactly (the
    //    original's `!=` early-out). The second half is the !firstPlayer
    //    side's, NOT a hardcoded side 1: when Union opens (firstPlayer==1,
    //    e.g. Antietam) the second half is side 0's, so the turn limit must
    //    fire when side 0's half ends, not side 1's. `own != state.firstPlayer`
    //    is the port's g_IsSecondHalfOfTurn==1 analogue for EITHER opener --
    //    mutation-sensitive (it must NOT fire on firstPlayer's own half).
    //    No decisive winner: the outcome is VP-graded.
    //    The original ALSO guards `g_CurrentPhase != 0x3b1` (a view/overlay
    //    sub-phase) before ending -- intentionally NOT modeled here: the port
    //    evaluates the end at the equivalent post-END-TURN point, where that
    //    transient overlay phase is never active, so the guard is effectively
    //    always-false and has nothing to gate.
    if (own != state.firstPlayer && state.turn == totalTurns)
        return {true, BattleEndReason::kTurnLimit, -1};

    return {};  // over=false: NO VP-sudden-death path exists (state.md).
}

namespace {

// campaign_ComputeBattleOutcome's four VP-ratio thresholds, raw-PE-verified
// (Stage 6 Task 12: a scratch PE-header parser read the 8-byte little-endian
// double at each RVA directly from gamefiles/WIN95/Cwg2.exe -- the same
// raw-PE method combat.md's Task 9 constants audit used, uncommitted per
// convention; bytes recorded beside each value). These are own-VP/enemy-VP
// ratio cut points, NOT own/total: 4.0 and 2.0 exceed 1 and would be
// unreachable for an own/total SHARE -- confirming the denominator the
// decompile divides by (DAT_007d0fb4) is g_BattleVpBySide[1] (the enemy
// side's VP, +4 from g_BattleVpBySide[0]), NOT the separate "g_BattleVpTotal"
// its globals.d/campaign.tsv row tentatively named. See state.md's Task 12
// note for the correction.
constexpr double kOutcomeRatioT1 = 4.0;   // _DAT_004ea0e0  00 00 00 00 00 00 10 40
constexpr double kOutcomeRatioT2 = 2.0;   // _DAT_004ea0e8  00 00 00 00 00 00 00 40
constexpr double kOutcomeRatioT3 = 0.5;   // _DAT_004ea0f0  00 00 00 00 00 00 e0 3f
constexpr double kOutcomeRatioT4 = 0.25;  // _DAT_004ea0f8  00 00 00 00 00 00 d0 3f

}  // namespace

BattleGrade computeBattleOutcome(const std::array<int, 2>& vpBySide, int side, int currentTurn,
                                   int totalTurns, EarlyFinish earlyFinish) {
    const int ownVp = std::max(vpBySide[size_t(side)], 1);        // floor-of-1 clamp
    const int enemyVp = std::max(vpBySide[size_t(1 - side)], 1);  // (both, per 00430da0)
    const double ratio = double(ownVp) / double(enemyVp);         // double, not x87 float10
                                                                  // (Andy-accepted deviation)

    // The exact nested-branch boundaries: `<=` on the two upper thresholds
    // (a ratio EQUAL to 4.0/2.0 falls into the lower tier), `<` on the two
    // lower ones (a ratio equal to 0.5/0.25 stays in the higher tier) --
    // read straight off 00430da0's `<=`/`<` operator mix.
    int tier;
    if (ratio > kOutcomeRatioT1) tier = 1;
    else if (ratio > kOutcomeRatioT2) tier = 2;
    else if (ratio >= kOutcomeRatioT3) tier = 3;
    else if (ratio >= kOutcomeRatioT4) tier = 4;
    else tier = 5;

    // Early-finish ±1 nudge, gated on the original's `g_CurrentTurn <
    // totalTurns - 1`. The direction is the caller's, from
    // earlyFinishDirection (00475680) or kNotEarly at the turn limit.
    if (currentTurn < totalTurns - 1) {
        if (earlyFinish == EarlyFinish::kFavorsSide) tier = std::max(1, tier - 1);
        else if (earlyFinish == EarlyFinish::kFavorsEnemy) tier = std::min(5, tier + 1);
    }

    BattleGrade out;
    out.tier = tier;
    switch (tier) {
        case 1: out.category = OutcomeCategory::kVictory; out.label = "Major Victory"; break;
        case 2: out.category = OutcomeCategory::kVictory; out.label = "Minor Victory"; break;
        case 3: out.category = OutcomeCategory::kDraw;    out.label = "Draw"; break;
        case 4: out.category = OutcomeCategory::kDefeat;  out.label = "Minor Defeat"; break;
        default: out.category = OutcomeCategory::kDefeat; out.label = "Major Defeat"; break;
    }

    // Verbatim STRINGTABLE templates (string_15 ids 233/234/235, string_43
    // ids 686/687). side 1 == Union.
    const bool isUnion = (side == 1);
    if (out.category == OutcomeCategory::kDraw) {
        out.headline = "A Draw";
    } else if (out.category == OutcomeCategory::kVictory) {
        out.headline = "A " + out.label + (isUnion ? " for the Union player" : " for the Confederate player");
    } else {
        out.headline = (isUnion ? "The Union has suffered a " : "The Confederacy has suffered a ") + out.label;
    }
    return out;
}

void settleCapturedWeapons(BattleState& state, int side, int totalTurns, EarlyFinish earlyFinish) {
    constexpr double kEarlyFinishFavouredScale = 1.25;  // [0x4ea100]
    constexpr double kEarlyFinishOtherScale = 0.75;     // [0x4ea108]
    std::array<int, 2>& money = state.losses.weaponCostCaptured;  // 0x7d0fa8 / 0x7d0fac
    if (state.turn < totalTurns - 1 && earlyFinish != EarlyFinish::kNotEarly) {
        const size_t favoured = size_t(earlyFinish == EarlyFinish::kFavorsSide ? side : 1 - side);
        money[favoured] = roundHalfAway(money[favoured] * kEarlyFinishFavouredScale);  // 00475250
        money[1 - favoured] = roundHalfAway(money[1 - favoured] * kEarlyFinishOtherScale);
    }
    money[0] += state.supplyPool[0];  // [0x4ec194]
    money[1] += state.supplyPool[1];  // [0x4ec198]
}

}  // namespace cwg2
