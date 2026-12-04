#pragma once

#include <array>
#include <string>
#include <vector>

#include "gamedata/campaign.h"
#include "gamedata/gamedata_paths.h"

namespace cwg2 {

// A campaign in progress: the live .CMP route (re/export/stage39-evidence/pins-flow.md §1, §3, §7).
// Headless; the shell holds one on AppContext::campaign while a campaign runs, and the native save
// carries it. Contract seam for Stage 39 PR 1 — lane A implements campaign_run.cpp.

// One history row (0x7d0fd4 names, 0x7d235c outcomes; 004aa710). The original keys it by the
// scenario's full_filename.
struct CampaignBattleRecord {
    std::string fullName;
    int column = 3;  // side-absolute .BTL column 1..5 (1 = Confederate Major)
    bool operator==(const CampaignBattleRecord&) const = default;
};

struct CampaignRun {
    CampaignInfo info;           // the .CMP
    BattleTable table;           // its .BTL
    int side = 0;                // the human side (g_CampaignSideFlag), 0 = Confederate
    int battleNum = 0;           // [0x5811b4]: 0 for the first battle, +1 at each advance
    // The battle being (or just) fought; the original reads it from the loaded SCF's filename=
    // (0x4eb958), which equals the .BTL stem on every corpus path. Written by startCampaign, by
    // advanceCampaign on kNextBattle, and by commitBattleChoice; the shell's staging does not.
    std::string currentStem;
    std::vector<CampaignBattleRecord> history;
    std::array<int, 2> killed{}, wounded{}, vp{};  // 4ed170 / 4ed178 / 4ed180, by side
    // Shell handoff only (not saved): the battle-choice tokens while the 0x3e3 choice screen is up.
    std::vector<std::string> pendingChoices;
    // Transient (not saved): set by resumeCampaign from CampaignSave::atBattleEnd. The loaded battle
    // has already ended (a 651 save), so the shell opens the result screen instead of resuming play:
    // another End Turn would run closeHalf twice and accrue the last half's VP again.
    bool resumeAtResult = false;
};

// What the advance resolves to (004aa150 + 0042d020's sentinel and token tests).
enum class CampaignStep { kNextBattle, kChoice, kCampaignEnd, kNotFound };

struct CampaignAdvance {
    CampaignStep step = CampaignStep::kNotFound;
    std::string nextStem;              // kNextBattle
    std::vector<std::string> choices;  // kChoice: the space tokens, in field order
};

// The first battle's stem: the data row after the first "#Battle" marker (004a6810, pins-flow §1).
std::string firstBattleStem(const BattleTable& table);

// Start state for a campaign: battleNum 0, currentStem = firstBattleStem; totals and history
// empty (DEVIATION #180).
CampaignRun startCampaign(CampaignInfo info, BattleTable table, int side);

// The side-absolute .BTL column for a grade tier from the player's side (pins-flow G2).
int outcomeColumn(int playerTier, int playerSide);

// Record the finished battle once (00430da0 totals + 004aa710 history).
void recordBattle(CampaignRun& run, const std::string& fullName, int column,
                  const std::array<int, 2>& killed, const std::array<int, 2>& wounded,
                  const std::array<int, 2>& vp);

// Advance past the result screen: battleNum + 1, row lookup (004a6590), name pick (004aa150).
// kNextBattle sets run.currentStem = nextStem; kChoice sets run.pendingChoices = choices.
CampaignAdvance advanceCampaign(CampaignRun& run, int column);

// The battle-choice screen's commit (0045a550): the picked stem becomes current, the choices clear.
void commitBattleChoice(CampaignRun& run, const std::string& stem);

// The campaign-end grade (004019b0, bytes 4019b0..401af2): the integer mean of the history
// columns, <= 1.5 -> 1, <= 2.5 -> 2, < 3.5 -> 3, < 4.5 -> 4, else 5. Side-absolute like the columns
// (1 = Confederate Major); the side flag only picks the screen's music and art from it.
int campaignGrade(const CampaignRun& run);

// The native save's campaign block (shell/save_file.h, version 6): what a resume needs besides the
// .CMP/.BTL, which are re-read. cmpFile is the .CMP's own campaign= name (CampaignInfo::fileName).
// Port-designed: the original's resume (the .SAF/.CPS pair) was not traced (pins-army §5).
struct CampaignSave {
    std::string cmpFile;
    int side = 0;
    int battleNum = 0;
    std::string currentStem;
    std::vector<CampaignBattleRecord> history;
    std::array<int, 2> killed{}, wounded{}, vp{};
    // The save was taken at the battle-end prompt (string 651): the battle is over. campaignSaveOf
    // leaves it false; the 651 save path sets it.
    bool atBattleEnd = false;
    bool operator==(const CampaignSave&) const = default;
};

CampaignSave campaignSaveOf(const CampaignRun& run);

// Re-read the .CMP (cmpFile, case-insensitive in paths.campaignDir()) and its .BTL, and apply the
// saved state; resumeAtResult = atBattleEnd. Throws std::runtime_error if the files are missing or unreadable.
CampaignRun resumeCampaign(const GameDataPaths& paths, const CampaignSave& saved);

}  // namespace cwg2
