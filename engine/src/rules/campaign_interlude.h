#pragma once

#include <array>
#include <string>

#include "gamedata/branch_rank.h"
#include "rules/battle_state.h"
#include "rules/campaign_army.h"
#include "rules/rng.h"

namespace cwg2 {

// Stage 40 (campaign PR 2): the between-battles leader pass and report writer 004ab480, the
// hospital pass (re/export/stage40-evidence/pins-interlude.md §2, §5). Seam declarations; lane B
// implements them in campaign_interlude.cpp.

// What the pass reads besides the parked BattleState and the army's records. Seam choice: the
// minimum the plan names; lane B extends it.
// - scenarioLevel: the .SCF level= scale [0x4ec18c] of the ended battle (promotion eligibility,
//   §2.4). The shell captures it before advanceCampaign moves the stem.
// - branches, ranks: the promotions' BRANCH target rank and the RANK row it names (§2.4).
struct InterludeInputs {
    int scenarioLevel = 0;
    BranchTable branches;
    RankTable ranks;
};

// The report the 0x3d8 screen shows: the text 004ab480 writes to "<btl stem><side>.txt", by side
// (0 Confederate, 1 Union). Only the human side's is shown.
struct InterludeReport {
    std::array<std::string, 2> text;
};

// 004ab480 on the ended battle (pins-interlude §2): heal rolls, the Name/Health/Condition table,
// promotions, returns to duty, temporary commands, deaths and retirements, new hospitalisations,
// then +0x94 cleared. Runs after vacateStandIns and before foldBattleIntoArmy. Names and static
// columns come from `army`'s records (army index == state index; a mint's from LeaderState::name).
InterludeReport runHospitalPass(BattleState& state, const CampaignArmy& army, const InterludeInputs& inputs,
                                Rng& rng);

}  // namespace cwg2
