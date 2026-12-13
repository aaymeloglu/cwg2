#pragma once

#include <optional>
#include <stdexcept>
#include <utility>

#include "gamedata/game_set.h"
#include "rules/battle_state.h"

namespace cwg2 {

// Authored scenario plus mutable battle state. Selection indexes state.units,
// not the roster (off-board units and reinforcements make those spaces differ).
struct BattleModel {
    // 00455ff0, Ctrl-F2 through Ctrl-F7. Only one Overview highlight is active.
    enum class Highlight { VictoryPoints, Ready, Fleeing, LowSupply, Commanders, Reinforcements };
    struct Display {
        bool grid = false;
        bool defended = true;
        bool grayout = true;
        std::optional<Highlight> highlight;
    } display;

    explicit BattleModel(ScenarioSet s) : set(std::move(s)), state(buildBattleState(set)) {}

    // Validate the saved list before applying the load-time rebuild (40c492).
    BattleModel(ScenarioSet s, BattleState restored)
        : set(std::move(s)), state(std::move(restored)) {
        if (!state.hasValidUnitIndex())
            throw std::runtime_error("battle state has an invalid occupancy index");
        state.sortStacksByRoster();
    }

    ScenarioSet set;
    BattleState state;
    int playerSide = 0;                 // 0 Confederate, 1 Union
    // The live art flag: TurnController::isNight for the current turn, kept by
    // BattleScreen::loadPeriodArt (at enter() and at every day/night crossing, #146).
    bool night = false;
    std::optional<int> selectedUnit;
    // 4fd490, armed by the briefing and consumed at the very next half start.
    bool intelligenceNoticePending = false;
    // 004ffa08 and 005072e8: present while assigning, including the 500 ms
    // hold on the new carrier. Ordinary selection keeps this empty.
    std::optional<int> placingCommanderOrg;
};

}  // namespace cwg2
