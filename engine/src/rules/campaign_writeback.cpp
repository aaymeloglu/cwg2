#include "rules/campaign_writeback.h"

// Stage 40 seam bodies: lane C implements them (pins-writeback.md §1, §6).

namespace cwg2 {

void vacateStandIns(BattleState&) {}

void foldBattleIntoArmy(CampaignArmy&, const BattleState&) {}

}  // namespace cwg2
