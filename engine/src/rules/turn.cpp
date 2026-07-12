#include "rules/turn.h"

#include <utility>

#include "gamedata/turn_schedule.h"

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
    const int mpCol = findColumn(unitTypes, "MP");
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
        bu.mp = cellIntAt(unitTypes, bu.unitTypeIdx, mpCol, bu.mp);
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
// pinned OUTER shape only: due AND the stored hex has room (< 2 occupants,
// the same stacking cap buildBattleState/movement enforce) -> place; due but
// blocked -> defer to this side's next half-start (gameplay.md's "try again
// later" observation), without inventing the un-RE'd nearest-area
// substitute for the blocked case.
std::vector<ArrivalInfo> arriveReinforcements(BattleState& state, int side, int turn) {
    std::vector<ArrivalInfo> arrivals;
    std::vector<BattleUnit> stillPending;
    stillPending.reserve(state.pendingReinforcements.size());
    for (BattleUnit& bu : state.pendingReinforcements) {
        const bool due = bu.side == side && bu.arrivalTurn == turn;
        if (due && state.unitsAt(bu.hexId).size() < 2) {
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
    result.endingSideArrivals = arriveReinforcements(state, endingSide, state.turn);

    // 2. flip.
    state.currentSide = 1 - state.currentSide;

    // 3. turn++ / schedule-index advance, ONE event, ONLY on the
    //    0x3a1->0x3a0 transition -- i.e. only when the ENDING side was side
    //    1 (Union), so the NEW half is side 0's (Confederate/the first
    //    player's) (orders.md §5a).
    if (endingSide == 1) {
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
    result.arrivals = arriveReinforcements(state, state.currentSide, state.turn);
    resetUnitsForNewTurn(state, unitTypes);

    return result;
}

bool TurnController::isNight(const GameDataPaths& paths, const ScenarioInfo& info,
                             const BattleState& state) {
    return turnScheduleIsNight(paths, turnScheduleIndex(paths, info, state.turn));
}

}  // namespace cwg2
