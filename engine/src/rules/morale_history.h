#pragma once

#include "rules/battle_state.h"
#include "rules/stat_roller.h"

namespace cwg2 {

void applyOrderHistory(BattleState& state, const BattleUnit& actor, int amount);
void applyMoveHistory(BattleState& state, int unitIdx, const StatRollInputs& rolls);

void applyAdvanceHistory(BattleState& state, const BattleUnit& actor, bool objective);

void applyFriendlyFireHistory(BattleState& state, const BattleUnit& victim);

void applyHoldHistory(BattleState& state, const BattleUnit& defender);

}  // namespace cwg2
