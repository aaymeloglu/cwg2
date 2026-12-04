#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "battle/battle_model.h"
#include "rules/campaign_run.h"
#include "rules/turn.h"

namespace cwg2 {

struct AppContext;
class BattleScreen;

// Stage 39 PR 1 lane A (#176): drive a battle to its end with both seats AI, no SDL, and chain
// campaign battles headlessly. Dev tooling (main.cpp --play-to-end, --campaign) and tests.

// Drives BattleScreen::update() until the current side's half ends (currentSide flips) or the
// battle ends (overlayOpen(), the endgame report), draining any modal that opens on the way
// (attack result, handover) with Enter, as a human watching a vs-AI half would. A large dt per
// update() collapses each move animation into one step. False if `guardTicks` ran out: a hung half.
bool pumpAiHalf(BattleScreen& s, AppContext& ctx, int guardTicks = 20000);

struct HeadlessBattleResult {
    bool ended = false;  // false: `error` says why (a hung half or the half limit)
    std::string error;
    BattleGrade grade;   // the player's (model.playerSide) grade, as the endgame report shows it
    int column = 3;      // side-absolute .BTL column (outcomeColumn)
    int turn = 0;        // the turn the battle ended on
    int halves = 0;      // halves played
    std::array<int, 2> vp{};  // BattleState::vpAccrued at the end
    LossTotals losses;
};

// Plays `model` with both seats AI from its loaded state to its end. ctx must hold the data paths;
// a context holding a campaign is refused with an error (a campaign battle's end raises the save
// prompt, which this does not answer; playCampaign keeps its run local). Fixed seeds make a run reproducible.
HeadlessBattleResult playBattleToEnd(AppContext& ctx, BattleModel model, uint32_t rngSeed = 1,
                                     uint32_t aiRngSeed = 2, int maxHalves = 1000);

// One line per campaign battle: the battle, its column, and where the advance went.
struct HeadlessCampaignBattle {
    int battleNum = 0;  // CampaignRun::battleNum while it was fought
    std::string stem;
    HeadlessBattleResult result;
    CampaignAdvance advance;
    std::string picked;  // kChoice: the first choice, which the driver takes
};

struct HeadlessCampaignResult {
    std::vector<HeadlessCampaignBattle> battles;
    CampaignRun run;      // the state after the last advance
    std::string error;    // non-empty: a load failed, a battle did not end, or the advance failed
};

// Starts `cmpPath`'s campaign for `side` and plays up to `maxBattles` battles, each loaded fresh
// (PR 1: no roster carry), recording each and advancing through campaign_run. A choice takes its
// first stem. Stops at the campaign end, kNotFound, an error, or the battle limit.
HeadlessCampaignResult playCampaign(AppContext& ctx, const std::filesystem::path& cmpPath, int side,
                                    int maxBattles, uint32_t seed = 1);

// "battle <n> <stem>: turn <t>, column <c> (<label>), vp <a>/<b> -> <next battle | choice ... | end | not found>".
std::string describeCampaignBattle(const HeadlessCampaignBattle& b);

}  // namespace cwg2
