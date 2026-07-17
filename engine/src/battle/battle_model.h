#pragma once

#include <array>
#include <optional>

#include "gamedata/game_set.h"
#include "rules/battle_state.h"

namespace cwg2 {

// Everything the battle screen renders from. Owns the loaded set AND (Stage 6
// Task 6) the mutable per-battle authority built once from it: `state` is
// buildBattleState(set), the source renderer/HUD/screen code now reads for
// position/men/side/stat fields (see rules/battle_state.h). `set` stays the
// immutable roster/map/labels -- display-only strings, org paths, and other
// authored-not-mutated data still resolve through it via
// state.units[i].rosterIndex.
//
// selection is an index into state.units (nullopt = none) -- NOT
// set.roster.units. The two index spaces differ whenever the roster carries
// off-board units or pending reinforcements (buildBattleState's three-way
// split skips both), which is the normal shape of real scenario data.
struct BattleModel {
    // The ONLY construction path -- no default constructor. A default
    // constructor would let a caller build an empty BattleModel and assign
    // `.set` afterward, same as this type's pre-Task-6 shape allowed; that
    // pattern now silently strands `state` empty (built from nothing) while
    // `set` holds the real roster, a foot-gun quality review flagged this
    // task. buildBattleState needs the FINAL roster, so any hand-editing a
    // caller still does to set.roster/set.placement must happen BEFORE this
    // constructor runs, not after -- a couple of test fixtures build the
    // full ScenarioSet first for exactly this reason. Callers that used to
    // default-construct then assign `.set` (main.cpp, scenario_select_
    // screen.cpp, briefing_screen_test.cpp) now pass the loaded ScenarioSet
    // here instead.
    explicit BattleModel(ScenarioSet s) : set(std::move(s)), state(buildBattleState(set)) {}

    ScenarioSet set;
    BattleState state;
    int playerSide = 0;                    // chosen army (0=Confederate)
    bool night = false;                    // first-turn schedule night flag
    std::optional<int> selectedUnit;       // index into state.units

    // Stage 7 Task 14: which side(s) the computer plays, per-half
    // (ai.md "Seat encoding" -- g_AiAutoPlay is recomputed every half from
    // g_GameType x g_CurrentPhase, not a fixed per-side flag; this port
    // reduces that to a static per-battle seat assignment, matching the
    // hotseat-only shape this port's own UI can express so far). Dev-only
    // affordance for Task 14's own testing until Task 15 wires the real
    // entry split (BattleScreen::setAiSide's own citation) -- default
    // {false,false} keeps every existing test/scenario fully human-driven.
    std::array<bool, 2> aiControlled{false, false};
};

}  // namespace cwg2
