#pragma once

#include "rules/battle_state.h"
#include "rules/campaign_army.h"

namespace cwg2 {

// Stage 40 (campaign PR 2): the battle-end write-back 004adf70 (re/export/stage40-evidence/
// pins-writeback.md §1, §6). PR 2 ports its org pass; the unit pass is PR 2b. Seam declarations;
// lane C implements them in campaign_writeback.cpp.

// 004adf70's org pass on the parked BattleState: every post held by a minted leader is vacated.
// The port clears the indices as well as the ids (commanderIdx / u18LeaderIdx = -1), so every
// later reader sees the post as vacant (DEVIATION #189).
void vacateStandIns(BattleState& state);

// Copies the battle-mutable leader and org fields back to the army, index for index, and appends
// the battle's mints. Runs after the hospital pass.
void foldBattleIntoArmy(CampaignArmy& army, const BattleState& state);

}  // namespace cwg2
