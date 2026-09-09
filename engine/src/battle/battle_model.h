#pragma once

#include <array>
#include <optional>
#include <stdexcept>
#include <utility>

#include "gamedata/game_set.h"
#include "rules/battle_state.h"

namespace cwg2 {

// Authored scenario plus mutable battle state. Selection indexes state.units,
// not the roster (off-board units and reinforcements make those spaces differ).
struct BattleModel {
    explicit BattleModel(ScenarioSet s) : set(std::move(s)), state(buildBattleState(set)) {}

    // Restoration preserves the state's validated membership AND stack order.
    // Rebuilding here would discard arrival order and change return fire.
    BattleModel(ScenarioSet s, BattleState restored)
        : set(std::move(s)), state(std::move(restored)) {
        if (!state.hasValidUnitIndex())
            throw std::runtime_error("battle state has an invalid occupancy index");
    }

    ScenarioSet set;
    BattleState state;
    int playerSide = 0;                 // 0 Confederate, 1 Union
    bool night = false;
    std::optional<int> selectedUnit;
    // Static seats; the current half selects which one acts (ai.md, "Seat encoding").
    std::array<bool, 2> aiControlled{false, false};
};

}  // namespace cwg2
