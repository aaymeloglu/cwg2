#pragma once

#include <optional>

#include "gamedata/game_set.h"

namespace cwg2 {

// Everything the battle screen renders from. Owns the loaded set; selection is
// an index into set.roster.units (nullopt = none).
struct BattleModel {
    ScenarioSet set;
    int playerSide = 0;                    // chosen army (0=Confederate)
    bool night = false;                    // first-turn schedule night flag
    std::optional<int> selectedUnit;
};

}  // namespace cwg2
