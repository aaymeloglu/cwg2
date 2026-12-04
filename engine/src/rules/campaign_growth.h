#pragma once

#include "rules/campaign_run.h"

namespace cwg2 {

// Stage 41 (campaign PR 2b): between-battles growth 004aab80 (re/export/stage40-evidence/
// pins-interlude.md §3; re/export/stage41-evidence/pins-gaps.md §1). It runs at the hospital
// report's done, after closeEndedBattle and before the reload, on the parked battle: propagation
// of f23 into the ancestors, then each commander's u7/u8/u6 (004ab0f0), then each org's f10/f9
// (004aae70). It writes run.army and adds each applied step to run.report's deltas, and draws from
// run.endedBattle->rng. Deviations: #190 (only formations that fought), #194 (ii) (a senior
// commander's roll count is the per-formation average), #206 (the loss is measured with the
// write-back's men pair).
void growEndedBattle(CampaignRun& run);

}  // namespace cwg2
