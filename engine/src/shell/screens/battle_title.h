#pragma once

#include <string>

#include "battle/battle_model.h"
#include "gamedata/turn_schedule.h"
#include "shell/screen.h"

namespace cwg2 {

// One instance per battle or briefing. Only the date/time requires a table read.
class BattleTitle {
public:
    std::string format(const GameDataPaths& paths, const BattleModel& model) {
        const auto& state = model.state;
        const auto side = size_t(state.currentSide);
        if (side >= state.aiControlled.size() || state.aiControlled[side]) return Screen::kDefaultTitle;
        if (turn_ != state.turn) {
            turn_ = state.turn;
            try {
                date_ = turnDateText(paths, model.set.info, state.turn);
            } catch (const std::exception&) {
                date_ = {};
            }
        }
        if (date_.time.empty()) return Screen::kDefaultTitle;
        // 004c4860, string 416. No countdown while the turn timer is inactive (#263).
        return "CWG 2   " + date_.date + "   " + date_.time + "   Supply = " +
               std::to_string(state.supplyPool[side]) + ", Army Morale = " +
               std::to_string(state.moralePool[side]) + " ";
    }

private:
    int turn_ = -1;
    TurnDateText date_;
};

}  // namespace cwg2
