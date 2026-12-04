#include "shell/campaign_flow.h"

#include <exception>
#include <memory>
#include <utility>

#include "battle/battle_model.h"
#include "gamedata/campaign.h"
#include "gamedata/game_set.h"
#include "shell/screen.h"
#include "shell/screen_manager.h"

namespace cwg2 {

namespace {

// 004a6590's "Next Battle not found" error (00483a60), shown with the stem the lookup was for.
// The original then runs on with uninitialised buffers (pins-flow §3.2); the port stops the
// campaign instead (lane A's kNotFound contract).
void abandonCampaign(AppContext& ctx, const std::string& message) {
    ctx.campaign.reset();
    if (!ctx.screens) return;
    ctx.screens->showNotice(ctx, message);
    ctx.screens->requestPhase(GamePhase::MainMenu);
}

}  // namespace

bool beginCampaign(AppContext& ctx, const std::filesystem::path& cmpPath, int side, std::string* error) {
    // 004d72d0 (pins-flow §1.1): the .CMP (004a6980), its .BTL (`database=`), battle number 0, the
    // first stem under #Battle1 (004a6810), then the 0x3e2 briefing.
    // A fresh run replaces whatever ctx.campaign held: a new campaign starts with empty totals
    // and history (DEVIATION #180, re/notes/deviations.md).
    try {
        CampaignFiles files = loadCampaignFiles(cmpPath);
        ctx.campaign = startCampaign(std::move(files.info), std::move(files.table), side);
    } catch (const std::exception& e) {
        ctx.campaign.reset();
        if (error) *error = e.what();
        return false;
    }
    const std::string first = ctx.campaign->currentStem;  // startCampaign set it to firstBattleStem
    if (first.empty()) {
        if (error) *error = "Next Battle not found: " + cmpPath.filename().string() + " has no #Battle1 row";
        ctx.campaign.reset();
        return false;
    }
    if (!stageCampaignBattle(ctx, first, error)) {
        ctx.campaign.reset();
        return false;
    }
    return true;
}

bool stageCampaignBattle(AppContext& ctx, const std::string& stem, std::string* error) {
    if (!ctx.campaign) {
        if (error) *error = "No campaign is in progress.";
        return false;
    }
    // .BTL tokens are mixed case; the scenario lookup is case-insensitive.
    const std::filesystem::path manifest = findScenarioManifestByStem(ctx.paths, stem);
    if (manifest.empty()) {
        if (error) *error = "Next Battle not found: " + stem;
        return false;
    }
    try {
        auto model = std::make_unique<BattleModel>(loadScenarioSet(ctx.paths, manifest));
        // The seat is the standalone one (pins-flow headline 9: g_GameType = first_player ==
        // g_CampaignSideFlag ? 0 : 1 at each load, 4055de..4055fe): the human commands the run's
        // side and the AI the other, as scenario_select_screen's vs-AI START does.
        const int side = ctx.campaign->side;
        model->playerSide = side;
        model->state.aiControlled[static_cast<size_t>(1 - side)] = true;
        ctx.pendingBattle = std::move(model);
    } catch (const std::exception& e) {
        if (error) *error = e.what();
        return false;
    }
    // currentStem is the run's (startCampaign, advanceCampaign, commitBattleChoice), not set here.
    if (ctx.screens) ctx.screens->requestPhase(GamePhase::Briefing);
    return true;
}

void routeCampaignAdvance(AppContext& ctx, const CampaignAdvance& advance) {
    if (!ctx.campaign) return;
    switch (advance.step) {
        case CampaignStep::kNextBattle: {
            // PR 1 goes straight to the next briefing; PR 2 puts the hospital report (0x3d8) and
            // PR 3 the Armory (0x3da) in between (pins-flow §3.4).
            std::string error;
            if (!stageCampaignBattle(ctx, advance.nextStem, &error)) abandonCampaign(ctx, error);
            return;
        }
        case CampaignStep::kChoice:
            // 0042d020 sets [0x4ed188] and enters 0x3e3 (42d5eb); the select screen reads the
            // parked tokens and opens in its battle-choice mode (pins-screens §2.4).
            ctx.campaign->pendingChoices = advance.choices;
            if (ctx.screens) ctx.screens->requestPhase(GamePhase::CampaignSelect);
            return;
        case CampaignStep::kCampaignEnd:
            if (ctx.screens) ctx.screens->requestPhase(GamePhase::CampaignEnd);  // 0x3db (42d62e)
            return;
        case CampaignStep::kNotFound:
            abandonCampaign(ctx, "Next Battle not found: " + ctx.campaign->currentStem);
            return;
    }
}

void commitCampaignChoice(AppContext& ctx, const std::string& stem) {
    if (!ctx.campaign) return;
    // 0045a550: the pick becomes the current battle and [0x4ed188] clears (45a6ad); battleNum is
    // untouched on this path (its only -1 write, 45a684, is on the dead 0x3e1 branch).
    commitBattleChoice(*ctx.campaign, stem);
    std::string error;
    if (!stageCampaignBattle(ctx, stem, &error)) abandonCampaign(ctx, error);
}

void continueAfterHospitalReport(AppContext& ctx) {
    if (!ctx.campaign) return;
    std::string error;
    if (!stageCampaignBattle(ctx, ctx.campaign->currentStem, &error)) abandonCampaign(ctx, error);
}

void continueCampaign(AppContext& ctx, int column) {
    if (!ctx.campaign) return;
    routeCampaignAdvance(ctx, advanceCampaign(*ctx.campaign, column));
}

}  // namespace cwg2
