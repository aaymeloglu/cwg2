#pragma once

#include <vector>

#include "rules/battle_state.h"
#include "rules/campaign_army.h"
#include "rules/campaign_interlude.h"
#include "rules/campaign_run.h"
#include "rules/campaign_writeback.h"
#include "rules/rng.h"

namespace cwg2 {

// Stage 41 (campaign PR 2b): between-battles growth 004aab80 (re/export/stage40-evidence/
// pins-interlude.md §3; re/export/stage41-evidence/pins-gaps.md §1). It runs at the hospital
// report's done, after closeEndedBattle and before the reload, on the parked battle: propagation
// of f23 into the ancestors, then each commander's u7/u8/u6 (004ab0f0), then each org's f10/f9
// (004aae70). It writes run.army and adds each applied step to run.report's deltas, and draws from
// run.endedBattle->rng. Deviations: #190 (only formations that fought), #194 (ii) (a senior
// commander's roll count is the per-formation average), #206 (the loss is measured with the
// write-back's men pair). A run with no parked battle is left alone. Stage 42: the grown u6..u8
// are mirrored into the parked state's leaders, so the Armory's dismissal re-fold keeps them.
void growEndedBattle(CampaignRun& run);

// growEndedBattle's body, on its parts: `state` is the parked battle after the hospital pass and the
// fold (army index == state index), `growthMen` the write-back's pair by org index (a missing row
// reads as start 0), `inputs` the fought battle's scale, lyear and turn count. `report`'s delta
// tables are grown to the army's sizes and added to. Draws from `rng` in the original's order:
// leaders in table order (n each for u7, u8, u6), then orgs in table order (pins-interlude §5).
void growArmy(CampaignArmy& army, const BattleState& state, const std::vector<OrgGrowthMen>& growthMen,
              const InterludeInputs& inputs, Rng& rng, InterludeReport& report);

}  // namespace cwg2
