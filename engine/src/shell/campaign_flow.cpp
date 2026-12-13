#include "shell/campaign_flow.h"

#include <exception>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

#include "battle/battle_model.h"
#include "gamedata/campaign.h"
#include "gamedata/game_set.h"
#include "rules/campaign_army.h"
#include "rules/campaign_growth.h"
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

// Loads `stem` through `load(manifest)` into ctx.pendingBattle (human = run side, AI = the other)
// and requests the briefing.
template <class Load>
bool stageBattle(AppContext& ctx, const std::string& stem, Load load, std::string* error) {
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
        auto model = std::make_unique<BattleModel>(load(manifest));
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

// Growth, the Armory and the reload all run on the parked battle. False (after ending the campaign
// with a notice) when none is parked.
bool requireEndedBattle(AppContext& ctx) {
    if (ctx.campaign->endedBattle) return true;
    abandonCampaign(ctx, "The campaign cannot continue: there is no ended battle to carry the army from.");
    return false;
}

// The battle end after the advance (0042d020 42d607, 0045a550 45a6f3): the vacate, the hospital pass
// and the fold on the parked battle, then the hospital report (0x3d8).
void enterHospitalReport(AppContext& ctx) {
    try {
        closeEndedBattle(*ctx.campaign);
    } catch (const std::exception& e) {
        abandonCampaign(ctx, e.what());
        return;
    }
    if (ctx.screens) ctx.screens->requestPhase(GamePhase::HospitalReport);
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

ScenarioSet loadFirstCampaignBattle(const GameDataPaths& paths, const std::filesystem::path& manifest,
                                    CampaignRun& run) {
    ScenarioSet set = loadScenarioSet(paths, manifest);
    run.army = seedArmy(set.roster);
    return set;
}

ScenarioSet loadNextCampaignBattle(const GameDataPaths& paths, const std::filesystem::path& manifest,
                                   CampaignRun& run) {
    if (!run.endedBattle) throw std::logic_error("no ended battle is parked on the campaign");
    std::vector<UnitRecord> units =
        reloadRoster(run.army, loadRosterRecords(manifest), run.side, loadArmyTables(paths), run.endedBattle->rng);
    run.endedBattle.reset();
    return loadCampaignBattleSet(paths, manifest, RosterRecords{std::move(units), run.army.leaders, run.army.orgs});
}

ScenarioSet loadCarriedCampaignBattle(const GameDataPaths& paths, const std::filesystem::path& manifest,
                                      const CampaignArmy& army) {
    std::vector<UnitRecord> units = loadRosterRecords(manifest).units;
    const std::vector<CompactWeapon> weapons = compactWeapons(loadArmyTables(paths).weapons);
    copyOrgToUnits(army, resolveOrgWeapons(army, weapons), units, weapons);  // 004ad3b0
    return loadCampaignBattleSet(paths, manifest, RosterRecords{std::move(units), army.leaders, army.orgs});
}

bool stageCampaignBattle(AppContext& ctx, const std::string& stem, std::string* error) {
    return stageBattle(
        ctx, stem,
        [&](const std::filesystem::path& manifest) {
            return loadFirstCampaignBattle(ctx.paths, manifest, *ctx.campaign);
        },
        error);
}

void routeCampaignAdvance(AppContext& ctx, const CampaignAdvance& advance) {
    if (!ctx.campaign) return;
    switch (advance.step) {
        case CampaignStep::kNextBattle:
            // 0042d020: the write-back and 004ab480 (42d607/42d60c), then 0x3d8 (42d613). The hospital
            // report's done grows the army and opens the Armory (continueAfterHospitalReport); the next
            // battle loads at the Armory's done (leaveArmory).
            enterHospitalReport(ctx);
            return;
        case CampaignStep::kChoice:
            // 0042d020 sets [0x4ed188] and enters 0x3e3 (42d5eb); the select screen reads the
            // parked tokens and opens in its battle-choice mode (pins-screens §2.4). The ended
            // battle stays parked until the pick (commitCampaignChoice).
            ctx.campaign->pendingChoices = advance.choices;
            if (ctx.screens) ctx.screens->requestPhase(GamePhase::CampaignSelect);
            return;
        case CampaignStep::kCampaignEnd:
            // 0x3db (42d62e), with no write-back (pins-interlude §1).
            ctx.campaign->endedBattle.reset();
            if (ctx.screens) ctx.screens->requestPhase(GamePhase::CampaignEnd);
            return;
        case CampaignStep::kNotFound:
            abandonCampaign(ctx, "Next Battle not found: " + ctx.campaign->currentStem);
            return;
    }
}

void commitCampaignChoice(AppContext& ctx, const std::string& stem) {
    if (!ctx.campaign) return;
    // 0045a550: the pick becomes the current battle and [0x4ed188] clears (45a6ad); battleNum is
    // untouched on this path (its only -1 write, 45a684, is on the dead 0x3e1 branch). Then the
    // write-back and 004ab480 (45a6f3/45a6f8) and 0x3d8.
    commitBattleChoice(*ctx.campaign, stem);
    enterHospitalReport(ctx);
}

void continueAfterHospitalReport(AppContext& ctx) {
    if (!ctx.campaign) return;
    // Growth and the reload need the parked battle (its state and its Rng). A run without one (an
    // empty run, as the screen's own tests hold) has nothing to continue, as a next battle that
    // cannot be found.
    if (!requireEndedBattle(ctx)) return;
    // 0x3d8 cmd 3 (00401000, decomp): SFX 3 (the screen's), growth 004aab80 on the parked battle
    // (pins-gaps §1.1), [0x4fe538] = 0, then 0x3da, the Armory (pins-armory-screen.md §6.2).
    growEndedBattle(*ctx.campaign);
    if (ctx.screens) ctx.screens->requestPhase(GamePhase::Armory);
}

void leaveArmory(AppContext& ctx) {
    if (!ctx.campaign) return;
    if (!requireEndedBattle(ctx)) return;
    // 004cb650 case 0 between battles: loader_ReloadRosterDatabase(&g_NextBattleName) 004aa7d0, which
    // ends in 0x3e2. The Armory's purchases and dismissals are already in run.army, and its money
    // on the parked battle, which the reload drops (pins-armory-logic.md §1.4).
    std::string error;
    const bool staged = stageBattle(
        ctx, ctx.campaign->currentStem,
        [&](const std::filesystem::path& manifest) {
            return loadNextCampaignBattle(ctx.paths, manifest, *ctx.campaign);
        },
        &error);
    if (!staged) abandonCampaign(ctx, error);
}

void continueCampaign(AppContext& ctx, int column) {
    if (!ctx.campaign) return;
    const CampaignAdvance advance = advanceCampaign(*ctx.campaign, column);
    // 0042d020 waits for 0x66 before any of the choice, interlude or end routes.
    if (advance.textId != 99999 && ctx.screens) {
        std::string text;
        try {
            text = campaignOutcomeText(ctx.paths.campaignDir(), ctx.campaign->info.database, advance.textId);
        } catch (const std::exception& e) {
            text = e.what();
        }
        if (!text.empty()) {
            ctx.screens->showNoticeThen(ctx, text, [advance](AppContext& c) { routeCampaignAdvance(c, advance); });
            return;
        }
    }
    routeCampaignAdvance(ctx, advance);
}

}  // namespace cwg2
