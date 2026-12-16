#pragma once

#include "rules/battle_state.h"
#include "rules/stat_roller.h"

namespace cwg2 {

void applyOrderHistory(BattleState& state, const BattleUnit& actor, int amount);
void applyMoveHistory(BattleState& state, int unitIdx, const StatRollInputs& rolls);

void applyAdvanceHistory(BattleState& state, const BattleUnit& actor, bool objective);

void applyFriendlyFireHistory(BattleState& state, const BattleUnit& victim);

void applyHoldHistory(BattleState& state, const BattleUnit& defender);

// Kinds 6 through 9. A loss applies once, a win to each eligible opponent.
void applyBreakLoss(BattleState& state, const BattleUnit& unit, bool rout);
void applyBreakWin(BattleState& state, const BattleUnit& unit, bool rout);

// The wrapper chooses which org supplies the losing side's level.
enum class RoutPass { kOrdinary, kOrdinarySecond, kRear, kRangedDefender, kRangedAttacker };
void applyRoutCheckHistory(BattleState& state, const BattleUnit& loser, const BattleUnit& winner, RoutPass pass);

void applyLeaderHistory(BattleState& state, const BattleUnit& victim, const BattleUnit& shooter,
                        const LeaderState& leader, bool victimIsAttacker);

}  // namespace cwg2
