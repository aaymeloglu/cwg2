#pragma once

#include <array>
#include <string>
#include <vector>

#include "gamedata/campaign.h"

namespace cwg2 {

// A campaign in progress: the live .CMP route (re/export/stage39-evidence/pins-flow.md §1, §3, §7).
// Headless; the shell holds one on AppContext::campaign while a campaign runs, and the native save
// carries it. Contract seam for Stage 39 PR 1 — lane A implements campaign_run.cpp.

// One history row (0x7d0fd4 names, 0x7d235c outcomes; 004aa710). The original keys it by the
// scenario's full_filename.
struct CampaignBattleRecord {
    std::string fullName;
    int column = 3;  // side-absolute .BTL column 1..5 (1 = Confederate Major)
};

struct CampaignRun {
    CampaignInfo info;           // the .CMP
    BattleTable table;           // its .BTL
    int side = 0;                // the human side (g_CampaignSideFlag), 0 = Confederate
    int battleNum = 0;           // [0x5811b4]: 0 for the first battle, +1 at each advance
    std::string currentStem;     // the battle being (or just) fought
    std::vector<CampaignBattleRecord> history;
    std::array<int, 2> killed{}, wounded{}, vp{};  // 4ed170 / 4ed178 / 4ed180, by side
    // Shell handoff only (not saved): the battle-choice tokens while the 0x3e3 choice screen is up.
    std::vector<std::string> pendingChoices;
};

// What the advance resolves to (004aa150 + 0042d020's sentinel and token tests).
enum class CampaignStep { kNextBattle, kChoice, kCampaignEnd, kNotFound };

struct CampaignAdvance {
    CampaignStep step = CampaignStep::kNotFound;
    std::string nextStem;              // kNextBattle
    std::vector<std::string> choices;  // kChoice: the space tokens, in field order
};

// The first battle's stem: the first data row under #Battle1 (004a6810, pins-flow §1).
std::string firstBattleStem(const BattleTable& table);

// Start state for a campaign; resets totals and history (DEVIATION #180).
CampaignRun startCampaign(CampaignInfo info, BattleTable table, int side);

// The side-absolute .BTL column for a grade tier from the player's side (pins-flow G2).
int outcomeColumn(int playerTier, int playerSide);

// Record the finished battle once (00430da0 totals + 004aa710 history).
void recordBattle(CampaignRun& run, const std::string& fullName, int column,
                  const std::array<int, 2>& killed, const std::array<int, 2>& wounded,
                  const std::array<int, 2>& vp);

// Advance past the result screen: battleNum + 1, row lookup (004a6590), name pick (004aa150).
CampaignAdvance advanceCampaign(CampaignRun& run, int column);

// The campaign-end grade: the mean of the history columns against 1.5/2.5/3.5/4.5 (004019b0).
int campaignGrade(const CampaignRun& run);

}  // namespace cwg2
