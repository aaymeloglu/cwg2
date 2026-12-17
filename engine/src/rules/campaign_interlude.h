#pragma once

#include <array>
#include <string>
#include <vector>

#include "gamedata/branch_rank.h"
#include "rules/battle_state.h"
#include "rules/campaign_army.h"
#include "rules/rng.h"

namespace cwg2 {

// Stage 40 (campaign PR 2): the between-battles leader pass and report writer 004ab480, the
// hospital pass (re/export/stage40-evidence/pins-interlude.md §2, §5).

// What the pass reads besides the parked BattleState and the army's records.
// - scenarioLevel: the .SCF level= scale [0x4ec18c] of the ended battle (promotion eligibility,
//   §2.4). The shell captures it before advanceCampaign moves the stem.
// - branches, ranks: the promotions' BRANCH target rank and the RANK row it names (§2.4), the
//   rank names the report prints (RANK +0x04) and the org suffixes of the 640 rename (§2.7).
// - lyear, totalTurns (Stage 41, growth): the ended battle's last-turn year index [0x4ec1d4]
//   (0 = 1861; indexes the 0x4fb870 Quality targets) and its turn count (00470410; under 30 selects
//   growth's tight clamp). pins-gaps §1.2.
struct InterludeInputs {
    int scenarioLevel = 0;
    BranchTable branches;
    RankTable ranks;
    int lyear = 0;
    int totalTurns = 0;
};

// The report the 0x3d8 screen shows: the text 004ab480 writes to "<btl stem><side>.txt", by side
// (0 Confederate, 1 Union). Only the human side's is shown.
// The delta tables (#202, pins-interlude §2.1), by army index, mints included: written by the pass
// and by growth, read by the Armory (PR 3).
struct LeaderDelta {
    int heal = 0;         // +0x00
    int u6 = 0;           // +0x04
    int u7 = 0;           // +0x08
    int u8 = 0;           // +0x0c
    bool newlyOut = false;  // +0x10
    bool operator==(const LeaderDelta&) const = default;
};
struct OrgDelta {
    int f10 = 0;            // +0x00
    int f9 = 0;             // +0x04
    bool dismissed = false;  // +0x08 (the Armory's)
    bool operator==(const OrgDelta&) const = default;
};
struct InterludeReport {
    std::array<std::string, 2> text;
    std::vector<LeaderDelta> leaderDeltas;
    std::vector<OrgDelta> orgDeltas;
};

// Leader +0x9c at the interlude, by leader index: the commander of every org a unit's f22 names
// (see the definition). Growth's scale-2 division test reads it too.
std::vector<bool> attachedCommanders(const BattleState& s);

// 00474170: an org's generic name for a leader, "<last word of the name>'s <suffix>", the suffix
// being BRANCH `branchRow`'s for `level` (+0x2c + level*0x28, raw[2+level]). The last word is the
// text after the name's last space (004745e0), so a name ending in a space gives an empty word.
// A level outside 0..3, or a branch row that does not resolve, gives no suffix. Its two scale
// special cases (level 2 at scale 2, level 3 at scale 3) read the same cells, so the scale is
// not a parameter. The 640 rename compares it with the org's name (pins-interlude §2.7).
std::string genericOrgName(const std::string& leaderName, const BranchTable& branches, int branchRow, int level);

// 004ab480 on the ended battle (pins-interlude §2): heal rolls, the Name/Health/Condition table,
// promotions, returns to duty, temporary commands, deaths and retirements, new hospitalisations,
// then +0x94 cleared. Runs after vacateStandIns and before foldBattleIntoArmy. A leader's name is
// LeaderState::name for mints and panel edits, else its army record's (army index == state index).
// Draws from `rng` in the original's order, count and modulus (§5 items 1-3).
InterludeReport runHospitalPass(BattleState& state, const CampaignArmy& army, const InterludeInputs& inputs,
                                Rng& rng);

}  // namespace cwg2
