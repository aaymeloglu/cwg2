#include "rules/turn.h"

#include <algorithm>
#include <utility>

#include "gamedata/turn_schedule.h"
#include "rules/movement.h"  // unitStackOf/stackPairAllowed -- Stage 7 Wave 5 Task S's own citation below
#include "rules/orders.h"    // unitFullMp -- Stage 10 Task 11 quality fold, this file's own citation below

namespace cwg2 {

namespace {

// state_ResetUnitsForNewTurn (004c0970, orders.md §5b) -- called from
// state_StartSideHalf "for the NEW g_CurrentPlayer" (already-confirmed
// roster-based function; see turn.h's own citation). orders.md's "per
// roster unit" phrasing doesn't itself name a side filter, but scoping this
// to state.currentSide's own units is the only reading consistent with a
// two-half turn actually working: a side's MP pool is spent during its OWN
// half and meaningless outside it, so refreshing the OTHER side's MP here
// would let it act twice before its own half starts. Judgment call, flagged
// rather than silently assumed.
void resetUnitsForNewTurn(BattleState& state, const SpreadTable& unitTypes) {
    for (BattleUnit& bu : state.units) {
        if (bu.side != state.currentSide) continue;
        // orders.md §5b: "+0xf0 &= 0xffffd75e -- includes the FIRED flag
        // among the cleared bits". BattleUnit.fired is a discrete bool, not
        // a bitfield mirror of +0xf0 (battle_state.h's own field citation),
        // so clearing it is simply this assignment.
        bu.fired = false;
        // BattleUnit::movedThisHalf's own citation (battle_state.h, Task
        // 8.5): a fresh half means no orders have been issued yet, same
        // rationale as `fired`'s own reset one line above.
        bu.movedThisHalf = false;
        // Re-reads the unit's OWN unit-TYPE row's MP column every
        // half-start -- NOT the .UDT col-15 movePoints snapshot
        // buildBattleState seeded `mp` from at battle start. orders.md §5b:
        // "replenishes movement points (+0xa0 = UNITTYPE[typeIdx].MP,
        // g_UnitTypeTable +0x30 -- the primary evidence udt.md already
        // cites for column 15 = movePoints)" -- the TYPE table's own MP
        // rating, read via the SAME resolved row index (unitTypeIdx)
        // buildBattleState already cached, not a fresh roster-column read.
        // A missing "MP" column (col<0) or unresolved type row degrades to
        // the unit's current mp (never throws, per rules/'s own contract).
        // Reads via the shared `unitFullMp` helper (Stage 10 Task 11 quality
        // fold -- orders.h's own citation) rather than a hand-rolled
        // `findColumn`/`cellIntAt` pair duplicated a second time in this file.
        bu.mp = unitFullMp(bu, unitTypes);
        // orders.md §5b also names a small cluster of other per-turn fields
        // (+0xcc, +0xa4..+0xa9) this same original function zeroes -- no
        // BattleUnit mirror exists for any of them (battle_state.h only
        // mirrors pinned/consumed fields), so they are not modeled here.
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
// both passes' placements are now surfaced to the caller.) Moves every
// pendingReinforcements entry matching `side`/`turn` into `state.units` at
// its own authored hexId. udt.md field
// 12's own citation -- "the turn-start arrival scan places every unit... at
// its stored hex and zeroes the field (004c0320)" -- settles that the entry
// hex IS the unit's own roster hexId, not a separate area-table search
// result; buildBattleState's identical per-unit conversion already carried
// it onto the pending BattleUnit.
//
// Legality: the DAT_005f4e3c nearest-reinforcement-area fallback search
// orders.md §5c describes (state_FindNearestReinforcementArea/
// state_FindReinforcementEntryHex/state_IsReinforcementHexLegal) is the
// candidate mechanism for a blocked stored hex, but `state_
// FindNearestReinforcementArea` (00447400) is NOT demonstrated to belong to
// either reinforcement path at the call-site level -- state.tsv's own row
// notes it is "Also called from combat's morale/retreat lane (00425f80) and
// two other sites -- a shared nearest-area utility" (orders.md §5c's own
// CORRECTED note, Stage 6 Task 7 spec review). `state_FindReinforcementEntryHex`/
// `state_IsReinforcementHexLegal` ARE reinforcement-specific, but their
// relationship to THIS (roster-side) function's own internals --
// FUN_004dca30/FUN_00474650 -- were explicitly left UNTRACED by RE-prep A
// ("left OPEN for whoever implements Task 7", orders.md §5c). This ports the
// pinned OUTER shape only: due AND the stored hex has room -> place; due but
// blocked -> defer to this side's next half-start (gameplay.md's "try again
// later" observation), without inventing the un-RE'd nearest-area
// substitute for the blocked case.
//
// "Has room" (Stage 7 Wave 5 Task S) -- orders.md §5c itself names
// `state_ArriveReinforcements`'s entry-hex-search as calling FUN_004dca30
// directly ("its OWN, independent entry-hex-search calls (FUN_004dca30/
// FUN_00474650)"), the SAME predicate movement.h's own stack-pair citation
// ports for the movement-admission gate -- so this lane gets the full
// occupancy==2 cap AND (Stage 7 Wave 5 Task S, new) the occupancy==1
// stack-pair check, not just the flat cap movement.h's stacking-cap comment
// names. An enemy-held stored hex also refuses (FUN_004dca30's own
// occupancy==1 side-mismatch branch, already ported for movement as
// isEnemyOccupied) -- defensive here since a reinforcement's authored hex
// should always be the owning side's own territory in real scenario data.
bool reinforcementHexHasRoom(const BattleState& state, const BattleUnit& bu,
                             const SpreadTable& unitTypes) {
    const std::vector<int>& occ = state.unitsAt(bu.hexId);
    if (occ.empty()) return true;
    if (occ.size() >= 2) return false;
    const BattleUnit& occupant = state.units[size_t(occ[0])];
    if (occupant.side != bu.side) return false;
    return stackPairAllowed(unitStackOf(bu, unitTypes), unitStackOf(occupant, unitTypes));
}

std::vector<ArrivalInfo> arriveReinforcements(BattleState& state, int side, int turn,
                                              const SpreadTable& unitTypes) {
    std::vector<ArrivalInfo> arrivals;
    std::vector<BattleUnit> stillPending;
    stillPending.reserve(state.pendingReinforcements.size());
    for (BattleUnit& bu : state.pendingReinforcements) {
        const bool due = bu.side == side && bu.arrivalTurn == turn;
        if (due && reinforcementHexHasRoom(state, bu, unitTypes)) {
            // udt.md field 12's own citation: "the turn-start arrival scan
            // places every unit... at its stored hex and ZEROES THE FIELD
            // (004c0320)" -- the original's on-board arrivalTurn becomes 0
            // once a reinforcement arrives, the same "< 1 == eligible" state
            // an at-start unit always had. BattleScreen::findFirstPlayerUnit
            // reads this same field (off BattleUnit, not the static roster
            // UnitRecord) to decide selectability, so a just-arrived unit
            // must pass that gate exactly like an at-start one.
            bu.arrivalTurn = 0;
            const int idx = state.addUnit(std::move(bu));
            arrivals.push_back(ArrivalInfo{idx});
        } else {
            stillPending.push_back(std::move(bu));
        }
    }
    state.pendingReinforcements = std::move(stillPending);
    return arrivals;
}

}  // namespace

EndHalfResult TurnController::endHalf(BattleState& state, const SpreadTable& unitTypes) {
    EndHalfResult result;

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
    result.endingSideArrivals = arriveReinforcements(state, endingSide, state.turn, unitTypes);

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

    // 4. start-half work for the NEW current side -- 004c02d0 (ui.tsv:406,
    //    mode=1, Stage 6 Task 7 spec review): "calls
    //    state_ArriveReinforcements... THEN state_ResetUnitsForNewTurn" --
    //    the arrivals-then-resets ORDER is CONFIRMED by this row directly,
    //    not a judgment call. It also means a unit arriving THIS half-start
    //    gets the SAME fired-clear/MP-refresh pass every other unit of its
    //    side gets, rather than being left on whatever MP value
    //    buildBattleState's roster-snapshot seeded it with.
    result.arrivals = arriveReinforcements(state, state.currentSide, state.turn, unitTypes);
    resetUnitsForNewTurn(state, unitTypes);

    return result;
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

BattleEndResult TurnController::checkBattleEnd(const BattleState& state, int totalTurns) {
    const int own = state.currentSide;
    const int enemy = 1 - own;

    // 1. own side eliminated -> the enemy wins (state_CheckSideHasLivingUnits
    //    (g_CurrentPlayer, 1) first, per 004c0750's own ordering).
    if (!sideHasLivingUnits(state, own)) return {true, BattleEndReason::kOwnEliminated, enemy};
    // 2. opposing side eliminated -> the current side wins.
    if (!sideHasLivingUnits(state, enemy)) return {true, BattleEndReason::kEnemyEliminated, own};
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
    // totalTurns - 1` (see EarlyFinish's citation for why the DIRECTION is a
    // caller input, not FUN_00475680 re-derived here).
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

}  // namespace cwg2
