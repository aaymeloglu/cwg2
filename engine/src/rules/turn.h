#pragma once

#include <vector>

#include "gamedata/gamedata_paths.h"
#include "gamedata/scenario.h"
#include "gamedata/spread.h"
#include "rules/battle_state.h"

namespace cwg2 {

// One reinforcement TurnController::endHalf placed this call. Enough for the
// caller (BattleScreen) to build the arrival modal by joining back through
// units[stateIndex].rosterIndex -> the roster, the same display-vs-state
// split every other HUD/modal consumer in this codebase uses -- rules/
// itself never touches display strings (orgNodeId names, unit-type
// descriptions), matching the layering rule (spec §Decisions 6).
struct ArrivalInfo {
    int stateIndex = -1;  // BattleState::units index of the newly placed unit
};

// One endHalf() call's worth of what changed, for BattleScreen to react to
// (which modal(s) to show). Pure data -- no rendering, no UI.
struct EndHalfResult {
    // true only on the 0x3a1->0x3a0 transition (orders.md §5a) -- side 0's
    // half is starting AND state.turn/the schedule index just advanced.
    bool turnAdvanced = false;
    // Placed by the ENDING side's own same-half retry pass, BEFORE the
    // flip (004c0070/ui.tsv:404). Round-3 spec review REFUTED this pass's
    // earlier "silent by design" reading (orders.md §5c's own REFUTED
    // note): state_ArriveReinforcements (004c0320) never reads a mode
    // argument at all, and both its outcome branches call the identical
    // FUN_00483e50(0x66,0,0,...) regardless of which wrapper invoked it --
    // if anything, evidence the original shows a modal for this pass too.
    // BattleScreen shows this list's arrival modal BEFORE the handover
    // modal (these units belong to the side about to lose control).
    std::vector<ArrivalInfo> endingSideArrivals;
    // Placed by the NEW side's start-half pass, AFTER the flip
    // (004c02d0/ui.tsv:406). Shown AFTER the handover modal.
    std::vector<ArrivalInfo> arrivals;
};

// Advances BattleState by one side-half, porting state_AdvanceTurnLocal's
// pinned ordering (re/notes/orders.md §5a-§5c, EXPANDED then partially
// REFUTED by Task 7 spec review's callgraph re-walk -- see orders.md §5c's
// own REFUTED note for the full story; this comment reflects the corrected
// picture only):
//   1. end-half work for the ENDING side: state_EndSideHalf itself (TOP of
//      the original function, BEFORE the phase/side flip) was never chased
//      past its on-board (vestigial) reinforcement pass -- nothing ported
//      from IT -- but state_AdvanceTurnCampaign's own 004c0070 wrapper
//      (ui.tsv:404) runs alongside it: a reinforcement-arrival pass
//      (state_ArriveReinforcements(g_CurrentPlayer,g_CurrentTurn, <a 3rd
//      argument the callee never reads>)) for the ending side, at the turn
//      value still in effect -- a second chance for a reinforcement
//      blocked at this side's own half-START (same turn) to arrive if its
//      stored hex has since cleared, before control passes to the other
//      side. Real placements (state.units/unitsByHex_ mutate), surfaced in
//      EndHalfResult::endingSideArrivals (round-3: NOT suppressed -- the
//      original mode-flag reading that justified suppressing this is
//      refuted).
//   2. flip currentSide.
//   3. turn++ AND the day/night schedule-index advance, as ONE event, ONLY
//      on the 0x3a1->0x3a0 transition (i.e. only when side 0's/the first
//      player's half is about to begin) -- orders.md §5a's empirical +
//      disassembly pin, "matches the plan's empirical pin".
//   4. start-half work for the NEW current side: 004c02d0 (ui.tsv:406) --
//      "calls state_ArriveReinforcements... THEN
//      state_ResetUnitsForNewTurn" -- the ARRIVALS-THEN-RESETS ordering is
//      CONFIRMED by this row directly, not inferred (see turn.cpp's own
//      citation). Both due reinforcement arrivals (surfaced in
//      EndHalfResult::arrivals) and fired-clear/MP refresh are scoped to
//      the NEW side's own units only.
// `unitTypes` is the SAME SPREAD/UNITTYPE.TXT table the caller resolved the
// roster against when it built BattleState (BattleUnit::unitTypeIdx indexes
// its rows) -- passed explicitly rather than stashed on BattleState, per the
// porting principle (spec §Decisions 7: explicit params over globals).
class TurnController {
public:
    static EndHalfResult endHalf(BattleState& state, const SpreadTable& unitTypes);

    // The TURNTIME.TXT day/night flag for `state`'s CURRENT turn. Reuses
    // gamedata/turn_schedule.h's turnScheduleIsNight/turnScheduleIndex
    // rather than duplicating either (orders.md §5a: "the flip is entirely
    // PASSIVE... every night-aware consumer already reads
    // g_TurnScheduleIndex-indexed data live" -- there is no dedicated
    // code path to port beyond this read). Deliberately NOT called by
    // endHalf() itself, which stays paths/info-free pure BattleState
    // mutation; BattleScreen calls this separately wherever it needs to
    // know day/night (the modal text; a future asset-reload task, out of
    // this one's scope).
    static bool isNight(const GameDataPaths& paths, const ScenarioInfo& info,
                        const BattleState& state);
};

}  // namespace cwg2
