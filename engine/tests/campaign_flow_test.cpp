// Stage 39 PR 1 (docs/superpowers/plans/2026-12-04-stage39-campaign-skeleton.md), lane C task C1:
// the shell's campaign routing (shell/campaign_flow.h). These tests build CampaignRun and
// CampaignAdvance values by hand, so they hold whatever lane A's advance returns; the end-to-end
// walk over the real advance is the menu-flow e2e.
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <filesystem>
#include <string>

#include "corpus_util.h"
#include "gamedata/campaign.h"
#include "gamedata/gamedata_paths.h"
#include "rules/campaign_run.h"
#include "shell/campaign_flow.h"
#include "shell/screens/main_menu_screen.h"
#include "shell_test_util.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::test::corpusDataRoot;
using cwg2::test::RecordingScreenManager;

namespace {

fs::path corpusRoot() { return corpusDataRoot() / "CWG2DATA"; }
bool haveCorpus() { return fs::exists(corpusRoot() / "SCENARIO" / "BULL1.NSC"); }

CampaignRun handRun(int side, const std::string& stem) {
    CampaignRun run;
    run.side = side;
    run.currentStem = stem;
    return run;
}

}  // namespace

TEST_CASE("campaign flow: a choice parks the tokens and enters the battle-choice screen", "[stage39-c]") {
    AppContext ctx{};
    RecordingScreenManager screens;
    ctx.screens = &screens;
    ctx.campaign = handRun(0, "Cross2H");

    CampaignAdvance adv;
    adv.step = CampaignStep::kChoice;
    adv.choices = {"Cross1", "HarpFic1"};
    routeCampaignAdvance(ctx, adv);

    REQUIRE(ctx.campaign.has_value());
    CHECK(ctx.campaign->pendingChoices == adv.choices);
    CHECK(screens.lastRequested == GamePhase::CampaignSelect);
    CHECK_FALSE(screens.noticeShown);
}

TEST_CASE("campaign flow: the end sentinel enters the campaign end and keeps the run for it", "[stage39-c]") {
    AppContext ctx{};
    RecordingScreenManager screens;
    ctx.screens = &screens;
    ctx.campaign = handRun(1, "Bull3");

    CampaignAdvance adv;
    adv.step = CampaignStep::kCampaignEnd;
    routeCampaignAdvance(ctx, adv);

    CHECK(ctx.campaign.has_value());  // the 0x3db screen reads the history and totals
    CHECK(screens.lastRequested == GamePhase::CampaignEnd);
}

TEST_CASE("campaign flow: not found shows a notice, clears the campaign and returns to the main menu", "[stage39-c]") {
    AppContext ctx{};
    RecordingScreenManager screens;
    ctx.screens = &screens;
    ctx.campaign = handRun(0, "Stones4");

    routeCampaignAdvance(ctx, CampaignAdvance{});  // step defaults to kNotFound

    CHECK_FALSE(ctx.campaign.has_value());
    CHECK(screens.noticeShown);
    CHECK(screens.noticeText.find("Stones4") != std::string::npos);
    CHECK(screens.lastRequested == GamePhase::MainMenu);
}

TEST_CASE("campaign flow: a next battle that cannot be loaded is treated as not found", "[stage39-c]") {
    AppContext ctx{};  // no corpus: every stem lookup misses
    RecordingScreenManager screens;
    ctx.screens = &screens;
    ctx.campaign = handRun(0, "Bull1");

    CampaignAdvance adv;
    adv.step = CampaignStep::kNextBattle;
    adv.nextStem = "NoSuchBattle";
    routeCampaignAdvance(ctx, adv);

    CHECK_FALSE(ctx.campaign.has_value());
    CHECK(ctx.pendingBattle == nullptr);
    CHECK(screens.noticeShown);
    CHECK(screens.lastRequested == GamePhase::MainMenu);
}

TEST_CASE("campaign flow: staging needs a campaign, and a bad .CMP leaves none", "[stage39-c]") {
    AppContext ctx{};
    RecordingScreenManager screens;
    ctx.screens = &screens;
    std::string error;
    CHECK_FALSE(stageCampaignBattle(ctx, "Bull1", &error));
    CHECK_FALSE(error.empty());

    error.clear();
    CHECK_FALSE(beginCampaign(ctx, "/nonexistent/NOPE.CMP", 0, &error));
    CHECK_FALSE(ctx.campaign.has_value());
    CHECK_FALSE(error.empty());
    CHECK_FALSE(screens.lastRequested.has_value());
}

TEST_CASE("campaign flow: a choice commit with an unloadable stem ends the campaign", "[stage39-c]") {
    AppContext ctx{};  // no corpus: every stem lookup misses
    RecordingScreenManager screens;
    ctx.screens = &screens;
    ctx.campaign = handRun(0, "Cross2H");
    ctx.campaign->pendingChoices = {"NoSuchBattle"};
    commitCampaignChoice(ctx, "NoSuchBattle");
    CHECK_FALSE(ctx.campaign.has_value());
    CHECK(screens.noticeShown);
    CHECK(screens.lastRequested == GamePhase::MainMenu);
}

TEST_CASE("campaign flow: entering the main menu ends the campaign", "[stage39-c]") {
    AppContext ctx{};
    RecordingScreenManager screens;
    ctx.screens = &screens;
    ctx.campaign = handRun(0, "Bull1");
    MainMenuScreen menu;
    menu.enter(ctx);
    CHECK_FALSE(ctx.campaign.has_value());
}

TEST_CASE("campaign flow: a staged battle seats the human on the run's side and the AI on the other",
          "[corpus][stage39-c]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());

    for (int side : {0, 1}) {
        AppContext ctx{};
        ctx.paths = GameDataPaths{corpusRoot()};
        RecordingScreenManager screens;
        ctx.screens = &screens;
        ctx.campaign = handRun(side, "BlackH");

        CampaignAdvance adv;
        adv.step = CampaignStep::kNextBattle;
        adv.nextStem = "bull1";  // .BTL tokens are mixed case; the lookup is not
        routeCampaignAdvance(ctx, adv);

        REQUIRE(ctx.pendingBattle != nullptr);
        CHECK(ctx.pendingBattle->set.manifestPath.stem().string() == "BULL1");
        CHECK(ctx.pendingBattle->playerSide == side);
        CHECK(ctx.pendingBattle->state.aiControlled[static_cast<size_t>(1 - side)]);
        CHECK_FALSE(ctx.pendingBattle->state.aiControlled[static_cast<size_t>(side)]);
        REQUIRE(ctx.campaign.has_value());
        CHECK(ctx.campaign->currentStem == "BlackH");  // the run's to set, not staging's
        CHECK(screens.lastRequested == GamePhase::Briefing);
        CHECK_FALSE(screens.noticeShown);
    }
}

TEST_CASE("campaign flow: campaign START begins Bull Run at Blackburn's Ford, over a stale run",
          "[corpus][stage39-c][campaign-merge]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());
    const fs::path cmp = corpusRoot() / "CAMPAIGN" / "BULLRUN.CMP";
    // MERGE: delete this guard once lane A's campaign_run.cpp replaces the lane C link stub.
    if (firstBattleStem(loadBattleTable(corpusRoot() / "CAMPAIGN" / "BULLRUN.BTL")).empty())
        SKIP("lane A's campaign_run bodies are not merged yet");

    AppContext ctx{};
    ctx.paths = GameDataPaths{corpusRoot()};
    RecordingScreenManager screens;
    ctx.screens = &screens;
    // A run left over from an earlier campaign (#180): the new one must not inherit any of it.
    CampaignRun stale = handRun(0, "Stones4");
    stale.battleNum = 4;
    stale.history = {{"Stones River", 1}};
    stale.killed = {10, 20};
    stale.wounded = {30, 40};
    stale.vp = {50, 60};
    stale.pendingChoices = {"Cross1"};
    ctx.campaign = stale;
    std::string error;
    REQUIRE(beginCampaign(ctx, cmp, 1, &error));
    REQUIRE(ctx.campaign.has_value());
    CHECK(ctx.campaign->side == 1);
    CHECK(ctx.campaign->battleNum == 0);
    CHECK(ctx.campaign->currentStem == "BlackH");
    CHECK(ctx.campaign->history.empty());
    CHECK(ctx.campaign->killed == std::array<int, 2>{});
    CHECK(ctx.campaign->wounded == std::array<int, 2>{});
    CHECK(ctx.campaign->vp == std::array<int, 2>{});
    CHECK(ctx.campaign->pendingChoices.empty());
    REQUIRE(ctx.pendingBattle != nullptr);
    CHECK(ctx.pendingBattle->playerSide == 1);
    CHECK(ctx.pendingBattle->state.aiControlled[0]);
    CHECK(screens.lastRequested == GamePhase::Briefing);
}
