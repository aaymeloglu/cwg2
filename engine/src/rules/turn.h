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
    std::vector<ArrivalInfo> arrivals;
};

// Advances BattleState by one side-half, porting state_AdvanceTurnLocal's
// pinned ordering (re/notes/orders.md §5a-§5c):
//   1. end-half work for the ENDING side (state_EndSideHalf, TOP of the
//      original function, BEFORE the phase/side flip). orders.md's own
//      pass didn't chase this function's body past its on-board (vestigial)
//      reinforcement pass -- nothing is ported here.
//   2. flip currentSide.
//   3. turn++ AND the day/night schedule-index advance, as ONE event, ONLY
//      on the 0x3a1->0x3a0 transition (i.e. only when side 0's/the first
//      player's half is about to begin) -- orders.md §5a's empirical +
//      disassembly pin, "matches the plan's empirical pin".
//   4. start-half work for the NEW current side (state_StartSideHalf, AFTER
//      the flip): due reinforcement arrivals (state_ArriveReinforcements,
//      §5c's CORRECTED/SCOPED pin) THEN fired-clear + MP refresh
//      (state_ResetUnitsForNewTurn, §5b), both for that side's own units
//      only -- arrivals go first so a unit arriving this half-start gets
//      the same fresh-half treatment as every other unit of its side (see
//      turn.cpp's own citation on this ordering; orders.md doesn't pin a
//      relative order between the two original functions).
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
