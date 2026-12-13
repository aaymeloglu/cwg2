#pragma once

#include <array>
#include <optional>
#include <string>
#include <vector>

#include "gamedata/campaign.h"
#include "rules/battle_state.h"
#include "rules/campaign_army.h"
#include "rules/campaign_interlude.h"
#include "rules/campaign_writeback.h"
#include "rules/rng.h"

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

// Stage 40: the ended battle, parked on the run at the result screen's second click
// (re/export/stage40-evidence/pins-interlude.md §1). The battle-end vacate, the hospital pass and
// the fold run on it; the interlude and the reload then draw from its Rng.
struct EndedBattle {
    // The working form at battle end: orgs, leaders and units. Its units are still present, so the
    // hospital pass's has-unit tests (orgHasUnit) read them, as g_NumUnits is not yet zeroed.
    BattleState state;
    // A copy of the battle's Rng (BattleScreen::rng_, a StdRng). The 651 save already carries its
    // state, so a resume replays the same interlude and reload draws.
    StdRng rng{0};
    // The hospital pass's other inputs, scenario level included, captured from the fought
    // scenario before advanceCampaign moves the stem.
    InterludeInputs inputs;
    // Stage 41: the write-back's per-org men pair (writeBackUnits), read by growth.
    std::vector<OrgGrowthMen> growthMen;
    // Stage 42: the Armory's year index, 004704a0(g_CurrentTurn)'s year - 1861 at the battle's end
    // (yearIndexAtTurn), captured here because the run's stem has moved on by the Armory.
    int yearIndex = 0;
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
    // Stage 40: the carried army (pins-reload §8). Battle 1 seeds it from its files (seedArmy);
    // a battle-2+ save holds it as of that battle's load. Saved (v7).
    CampaignArmy army;
    // Transient (not saved): the ended battle, from the result screen's second click until the next
    // battle's reload has drawn from its Rng. Nothing saves between the 651 prompt and the next battle.
    std::optional<EndedBattle> endedBattle;
    // The hospital pass's report, shown by the 0x3d8 screen at the interlude and from the battle menu's
    // Hospital Report (0x9cd9) during the next battle. Its text is saved (CampaignSave::reportText, the
    // original's two "%s%d.txt" files); the deltas live for one interlude and are not.
    InterludeReport report;
};

// What the advance resolves to (004aa150 + 0042d020's sentinel and token tests).
enum class CampaignStep { kNextBattle, kChoice, kCampaignEnd, kNotFound };

struct CampaignAdvance {
    CampaignStep step = CampaignStep::kNotFound;
    std::string nextStem;              // kNextBattle
    std::vector<std::string> choices;  // kChoice: the space tokens, in field order
    int textId = 99999;               // 004a6590, 99999 skips the notice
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

// Stage 40: the battle end on the parked battle, once per battle, after the advance
// (pins-interlude §1: 0042d020 42d607/42d60c, 0045a550 45a6f3/45a6f8): the vacate and the hospital
// pass on run.endedBattle's state, drawing from its Rng, then the fold into run.army. The report
// goes to run.report. The battle stays parked: the next battle's reload draws from its Rng.
// Throws std::logic_error when no battle is parked.
void closeEndedBattle(CampaignRun& run);

// The campaign-end grade (004019b0, bytes 4019b0..401af2): the mean of the history columns as a
// real (4019d4 fild of the sum, 4019e1 fidiv by the count; never rounded), <= 1.5 -> 1, <= 2.5 -> 2, < 3.5 -> 3, < 4.5 -> 4, else 5. Side-absolute like the columns
// (1 = Confederate Major); the side flag only picks the screen's music and art from it.
int campaignGrade(const CampaignRun& run);

// The native save's campaign block (shell/save_file.h, version 6; the army since version 7): what a
// resume needs besides the .CMP/.BTL, which are re-read. cmpFile is the .CMP's own campaign= name
// (CampaignInfo::fileName). Port-designed: the original's resume (the .SAF/.CPS pair) was not traced
// (pins-army §5).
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
    // Stage 40: the army as of this battle's load (pins-reload §13). A battle-2+ save restores its
    // battle from it; the fold at the battle end reads it.
    CampaignArmy army;
    // Stage 51 (#193): CampaignRun::report.text, by side, for the in-battle Hospital Report.
    std::array<std::string, 2> reportText;
    bool operator==(const CampaignSave&) const = default;
};

CampaignSave campaignSaveOf(const CampaignRun& run);

// The run a save resumes: the re-read .CMP/.BTL (the shell's restoreCampaign loads them) with the
// saved state applied; resumeAtResult = atBattleEnd.
CampaignRun resumeCampaign(CampaignFiles files, const CampaignSave& saved);

}  // namespace cwg2
