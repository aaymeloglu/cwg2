// Stage 39 PR 1 (docs/superpowers/plans/2026-12-04-stage39-campaign-skeleton.md), lane C task C1:
// the shell's campaign routing (shell/campaign_flow.h). These tests build CampaignRun and
// CampaignAdvance values by hand, so they hold whatever lane A's advance returns; the end-to-end
// walk over the real advance is the menu-flow e2e.
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <string>

#include "battle/battle_model.h"
#include "corpus_util.h"
#include "gamedata/campaign.h"
#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "rules/battle_state.h"
#include "rules/campaign_army.h"
#include "rules/campaign_growth.h"
#include "rules/campaign_interlude.h"
#include "rules/campaign_run.h"
#include "rules/rng.h"
#include "rules_test_util.h"
#include "shell/campaign_flow.h"
#include "shell/screen_manager.h"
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

// A run whose result screen has parked an (empty) ended battle.
CampaignRun parkedRun(int side, const std::string& stem) {
    CampaignRun run = handRun(side, stem);
    run.endedBattle = EndedBattle{};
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

TEST_CASE("campaign flow: a next battle that cannot be loaded ends the campaign at the Armory's done",
          "[stage39-c][stage40][stage42]") {
    AppContext ctx{};  // no corpus: every stem lookup misses
    RecordingScreenManager screens;
    ctx.screens = &screens;
    ctx.campaign = parkedRun(0, "NoSuchBattle");

    CampaignAdvance adv;
    adv.step = CampaignStep::kNextBattle;
    adv.nextStem = "NoSuchBattle";
    routeCampaignAdvance(ctx, adv);
    REQUIRE(ctx.campaign.has_value());
    CHECK(screens.lastRequested == GamePhase::HospitalReport);
    CHECK_FALSE(screens.noticeShown);

    continueAfterHospitalReport(ctx);  // growth, then the Armory: the reload has not run yet
    REQUIRE(ctx.campaign.has_value());
    CHECK(screens.lastRequested == GamePhase::Armory);
    CHECK_FALSE(screens.noticeShown);

    leaveArmory(ctx);  // 399's Yes: the reload's file read finds no such battle
    CHECK_FALSE(ctx.campaign.has_value());
    CHECK(ctx.pendingBattle == nullptr);
    CHECK(screens.noticeShown);
    CHECK(screens.noticeText.find("NoSuchBattle") != std::string::npos);
    CHECK(screens.lastRequested == GamePhase::MainMenu);
}

TEST_CASE("campaign flow: the hospital report's done on a run with nothing to continue abandons to the main menu",
          "[stage40-c]") {
    // Lane D's screen tests press done on an empty run. With and without the corpus: a stem that
    // resolves must not reach the reload either.
    for (const bool corpus : {false, true}) {
        CAPTURE(corpus);
        if (corpus && !haveCorpus()) continue;
        for (const std::string stem : {"", "Bull2H"}) {
            CAPTURE(stem);
            AppContext ctx{};
            if (corpus) ctx.paths = GameDataPaths{corpusRoot()};
            RecordingScreenManager screens;
            ctx.screens = &screens;
            ctx.campaign = handRun(0, stem);  // no army, no ended battle
            continueAfterHospitalReport(ctx);
            CHECK_FALSE(ctx.campaign.has_value());
            CHECK(ctx.pendingBattle == nullptr);
            CHECK(screens.noticeShown);
            CHECK(screens.noticeText.find("no ended battle") != std::string::npos);
            CHECK(screens.lastRequested == GamePhase::MainMenu);

            // The Armory's done on such a run: the same (Stage 42).
            RecordingScreenManager screens2;
            ctx.screens = &screens2;
            ctx.campaign = handRun(0, stem);
            leaveArmory(ctx);
            CHECK_FALSE(ctx.campaign.has_value());
            CHECK(ctx.pendingBattle == nullptr);
            CHECK(screens2.noticeText.find("no ended battle") != std::string::npos);
            CHECK(screens2.lastRequested == GamePhase::MainMenu);
        }
    }
}

TEST_CASE("campaign flow: the next battle runs the battle end on the parked battle, then the hospital report",
          "[stage40]") {
    AppContext ctx{};
    RecordingScreenManager screens;
    ctx.screens = &screens;
    CampaignRun run = parkedRun(0, "Bull2H");
    // One org commanded by a stand-in the battle minted (leader 1, past the army's one leader).
    run.army.orgs.resize(1);
    run.army.orgs[0].id = 7;
    run.army.orgs[0].leaderId = 1000;
    run.army.leaders.resize(1);
    run.army.leaders[0].id = 1000;
    BattleState& st = run.endedBattle->state;
    st.leaders.resize(2);
    st.leaders[0].id = 1000;
    st.leaders[0].u7 = 77;  // a field the hospital pass leaves alone here (no org to promote in)
    st.leaders[1].id = 40001;
    st.leaders[1].minted = true;
    st.orgs.resize(1);
    st.orgs[0].id = 7;
    st.orgs[0].commanderIdx = 1;
    ctx.campaign = std::move(run);

    CampaignAdvance adv;
    adv.step = CampaignStep::kNextBattle;
    adv.nextStem = "Bull2H";
    routeCampaignAdvance(ctx, adv);

    REQUIRE(ctx.campaign.has_value());
    CHECK(screens.lastRequested == GamePhase::HospitalReport);
    CHECK_FALSE(screens.noticeShown);
    const CampaignArmy& army = ctx.campaign->army;
    REQUIRE(army.leaders.size() == 2);  // the mint is folded in
    CHECK(army.leaders[0].u7 == 77);
    CHECK(army.leaders[1].minted);
    CHECK(army.orgs[0].leaderId == kNoneId);  // vacated (004adf70) before the fold
    REQUIRE(ctx.campaign->endedBattle.has_value());  // the reload draws from its Rng
    CHECK(ctx.campaign->endedBattle->state.orgs[0].commanderIdx == -1);
}

TEST_CASE("campaign flow: an advance with no parked battle ends the campaign with a notice", "[stage40]") {
    AppContext ctx{};
    RecordingScreenManager screens;
    ctx.screens = &screens;
    ctx.campaign = handRun(0, "Bull1");

    CampaignAdvance adv;
    adv.step = CampaignStep::kNextBattle;
    adv.nextStem = "Bull2H";
    routeCampaignAdvance(ctx, adv);
    CHECK_FALSE(ctx.campaign.has_value());
    CHECK(screens.noticeShown);
    CHECK(screens.lastRequested == GamePhase::MainMenu);

    // The hospital report's done with nothing parked: the same.
    RecordingScreenManager screens2;
    ctx.screens = &screens2;
    ctx.campaign = handRun(0, "Bull2H");
    continueAfterHospitalReport(ctx);
    CHECK_FALSE(ctx.campaign.has_value());
    CHECK(screens2.noticeShown);
}

TEST_CASE("campaign flow: the campaign end runs no battle end and drops the parked battle", "[stage40]") {
    AppContext ctx{};
    RecordingScreenManager screens;
    ctx.screens = &screens;
    ctx.campaign = parkedRun(1, "Bull3");
    ctx.campaign->army.leaders.resize(1);
    ctx.campaign->endedBattle->state.leaders.resize(1);
    ctx.campaign->endedBattle->state.leaders[0].u7 = 77;

    CampaignAdvance adv;
    adv.step = CampaignStep::kCampaignEnd;
    routeCampaignAdvance(ctx, adv);
    REQUIRE(ctx.campaign.has_value());
    CHECK(screens.lastRequested == GamePhase::CampaignEnd);
    CHECK_FALSE(ctx.campaign->endedBattle.has_value());
    CHECK(ctx.campaign->army.leaders[0].u7 == 0);  // not folded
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

TEST_CASE("campaign flow: a choice commit runs the battle end; an unloadable stem ends the campaign at the done",
          "[stage39-c][stage40]") {
    AppContext ctx{};  // no corpus: every stem lookup misses
    RecordingScreenManager screens;
    ctx.screens = &screens;
    ctx.campaign = parkedRun(0, "Cross2H");
    ctx.campaign->pendingChoices = {"NoSuchBattle"};
    ctx.campaign->army.leaders.resize(1);
    ctx.campaign->endedBattle->state.leaders.resize(1);
    ctx.campaign->endedBattle->state.leaders[0].u7 = 77;
    commitCampaignChoice(ctx, "NoSuchBattle");
    REQUIRE(ctx.campaign.has_value());
    CHECK(ctx.campaign->currentStem == "NoSuchBattle");
    CHECK(ctx.campaign->army.leaders[0].u7 == 77);  // folded at the pick (0045a550 45a6f3)
    CHECK(screens.lastRequested == GamePhase::HospitalReport);
    CHECK_FALSE(screens.noticeShown);

    continueAfterHospitalReport(ctx);
    CHECK(screens.lastRequested == GamePhase::Armory);
    leaveArmory(ctx);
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

TEST_CASE("campaign flow: battle 1 seats the human on the run's side and seeds the army from its files",
          "[corpus][stage39-c][stage40]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());

    for (int side : {0, 1}) {
        AppContext ctx{};
        ctx.paths = GameDataPaths{corpusRoot()};
        RecordingScreenManager screens;
        ctx.screens = &screens;
        ctx.campaign = handRun(side, "BlackH");

        std::string error;
        REQUIRE(stageCampaignBattle(ctx, "bull1", &error));  // .BTL tokens are mixed case; the lookup is not

        REQUIRE(ctx.pendingBattle != nullptr);
        CHECK(ctx.pendingBattle->set.manifestPath.stem().string() == "BULL1");
        CHECK(ctx.pendingBattle->playerSide == side);
        CHECK(ctx.pendingBattle->state.aiControlled[static_cast<size_t>(1 - side)]);
        CHECK_FALSE(ctx.pendingBattle->state.aiControlled[static_cast<size_t>(side)]);
        REQUIRE(ctx.campaign.has_value());
        CHECK(ctx.campaign->currentStem == "BlackH");  // the run's to set, not staging's
        CHECK(screens.lastRequested == GamePhase::Briefing);
        CHECK_FALSE(screens.noticeShown);
        // The battle is built over the army, index for index (pins-reload §8).
        REQUIRE_FALSE(ctx.campaign->army.leaders.empty());
        CHECK(ctx.campaign->army == seedArmy(ctx.pendingBattle->set.roster));
    }
}

TEST_CASE("campaign flow: the Armory's done stages the next battle over the carried army",
          "[corpus][stage40][stage42]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());
    AppContext ctx{};
    ctx.paths = GameDataPaths{corpusRoot()};
    RecordingScreenManager screens;
    ctx.screens = &screens;
    ctx.campaign = parkedRun(1, "Bull1");
    (void)loadFirstCampaignBattle(ctx.paths, findScenarioManifestByStem(ctx.paths, "BlackH"), *ctx.campaign);
    // A carried change: the merge keeps a real leader whole (pins-reload §3).
    ctx.campaign->army.leaders[0].health = 37;
    const int carriedId = ctx.campaign->army.leaders[0].id;

    continueAfterHospitalReport(ctx);  // growth, then the Armory
    CHECK(screens.lastRequested == GamePhase::Armory);
    REQUIRE(ctx.campaign.has_value());
    CHECK(ctx.campaign->endedBattle.has_value());  // parked until the reload
    CHECK(ctx.pendingBattle == nullptr);
    leaveArmory(ctx);
    INFO(screens.noticeText);
    CHECK_FALSE(screens.noticeShown);
    CHECK(screens.lastRequested == GamePhase::Briefing);
    REQUIRE(ctx.pendingBattle != nullptr);
    REQUIRE(ctx.campaign.has_value());
    CHECK_FALSE(ctx.campaign->endedBattle.has_value());
    const BattleModel& next = *ctx.pendingBattle;
    CHECK(next.set.manifestPath.stem().string() == "BULL1");
    CHECK(next.playerSide == 1);
    CHECK(next.state.aiControlled[0]);
    // The roster is the whole army in table order, and the battle's leaders are its records.
    CHECK(next.set.roster.orgs == ctx.campaign->army.orgs);
    CHECK(next.set.roster.leaders == ctx.campaign->army.leaders);
    REQUIRE_FALSE(next.state.leaders.empty());
    CHECK(next.state.leaders[0].id == carriedId);
    CHECK(next.state.leaders[0].health == 37);
}

TEST_CASE("campaign flow: campaign START begins Bull Run at Blackburn's Ford, over a stale run",
          "[corpus][stage39-c][campaign-merge]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());
    const fs::path cmp = corpusRoot() / "CAMPAIGN" / "BULLRUN.CMP";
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

// --- Stage 40: the interlude and the reload draw from the parked battle's Rng (plan "RNG") --------
// Meaningful only with lanes A's and B's bodies: each SKIPs while its seam stub is in place.
namespace {

bool hospitalPassStubbed() {
    BattleState st;
    st.leaders.resize(1);
    st.leaders[0].health = 50;  // a heal roll (pins-interlude §2.2), and a Name/Health/Condition row
    CampaignArmy army;
    army.leaders.resize(1);
    StdRng rng(1);
    const InterludeReport r = runHospitalPass(st, army, InterludeInputs{}, rng);
    return r.text[0].empty() && r.text[1].empty();
}

bool reloadStubbed(const GameDataPaths& paths) { return compactWeapons(loadArmyTables(paths).weapons).empty(); }

// Battle 1 of LEES2ND, seeded, with its leaders wounded and the battle parked with `seed`.
CampaignRun endedLees(const GameDataPaths& paths, uint32_t seed) {
    CampaignRun run = handRun(0, "2fred3h");
    const ScenarioSet set = loadFirstCampaignBattle(paths, findScenarioManifestByStem(paths, "Chance2h"), run);
    EndedBattle ended{buildBattleState(set), StdRng(seed), InterludeInputs{set.info.level, set.branches, set.ranks, 0, 0}, {}};
    for (size_t i = 0; i < ended.state.leaders.size(); i += 7) ended.state.leaders[i].health = 45;
    run.endedBattle = std::move(ended);
    return run;
}

}  // namespace

TEST_CASE("campaign flow: the hospital pass draws from the parked battle's Rng", "[corpus][stage40-merge]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());
    if (hospitalPassStubbed()) SKIP("lane B's hospital pass is the seam stub");
    const GameDataPaths paths{corpusRoot()};
    CampaignRun a = endedLees(paths, 1), b = endedLees(paths, 1), c = endedLees(paths, 2);
    closeEndedBattle(a);
    closeEndedBattle(b);
    closeEndedBattle(c);
    CHECK(a.army == b.army);
    CHECK(a.report.text == b.report.text);
    CHECK_FALSE(a.army == c.army);  // the heal rolls differ with the parked stream
    // The stream moved on: the reload draws after the pass, not from its start.
    CHECK_FALSE(a.endedBattle->rng.serializeState() == StdRng(1).serializeState());
}

TEST_CASE("campaign flow: the reload draws from the parked battle's Rng", "[corpus][stage40-merge]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());
    const GameDataPaths paths{corpusRoot()};
    if (reloadStubbed(paths)) SKIP("lane A's reload is the seam stub");
    const std::filesystem::path next = findScenarioManifestByStem(paths, "2fred3h");
    CampaignRun a = endedLees(paths, 1), b = endedLees(paths, 1), c = endedLees(paths, 2);
    for (CampaignRun* r : {&a, &b, &c}) {
        r->endedBattle->state = BattleState{};  // the reload reads only the Rng
        (void)loadNextCampaignBattle(paths, next, *r);
        CHECK_FALSE(r->endedBattle.has_value());
    }
    CHECK(a.army == b.army);
    CHECK_FALSE(a.army == c.army);  // regeneration's draws differ with the parked stream
}

// --- Stage 41: growth at the hospital report's done (pins-gaps §1.1) ------------------------------
namespace {

// endedLees with every unit's combat counter, and its org's f23, at `count`: growth then rolls,
// whether the write-back copies the counters into f23 (lane C) or leaves f23 as set.
CampaignRun foughtLees(const GameDataPaths& paths, uint32_t seed, int count) {
    CampaignRun run = endedLees(paths, seed);
    BattleState& st = run.endedBattle->state;
    for (auto* units : {&st.units, &st.pendingReinforcements})
        for (BattleUnit& u : *units) {
            u.combatCounter = count;
            if (u.orgIdx >= 0 && size_t(u.orgIdx) < run.army.orgs.size()) run.army.orgs[size_t(u.orgIdx)].f23 = count;
        }
    return run;
}

bool anyStatDelta(const InterludeReport& r) {
    return std::any_of(r.leaderDeltas.begin(), r.leaderDeltas.end(),
                       [](const LeaderDelta& d) { return d.u6 != 0 || d.u7 != 0 || d.u8 != 0; });
}

}  // namespace

TEST_CASE("campaign flow: the battle end, then growth at the done, then the reload, once each, on the parked Rng",
          "[corpus][stage41]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());
    const GameDataPaths paths{corpusRoot()};
    const std::filesystem::path next = findScenarioManifestByStem(paths, "2fred3h");

    // The shell: the advance (the battle end, then the hospital report), then the report's done.
    AppContext ctx{};
    ctx.paths = paths;
    RecordingScreenManager screens;
    ctx.screens = &screens;
    ctx.campaign = foughtLees(paths, 1, 10);
    CampaignAdvance adv;
    adv.step = CampaignStep::kNextBattle;
    adv.nextStem = "2fred3h";
    routeCampaignAdvance(ctx, adv);
    REQUIRE(screens.lastRequested == GamePhase::HospitalReport);
    continueAfterHospitalReport(ctx);
    REQUIRE(screens.lastRequested == GamePhase::Armory);
    leaveArmory(ctx);
    INFO(screens.noticeText);
    REQUIRE_FALSE(screens.noticeShown);
    REQUIRE(ctx.campaign.has_value());
    CHECK(screens.lastRequested == GamePhase::Briefing);

    // By hand, in the original's order on one parked Rng: 004ab480, 004aab80, 004aa7d0.
    CampaignRun grown = foughtLees(paths, 1, 10);
    closeEndedBattle(grown);
    growEndedBattle(grown);
    REQUIRE(grown.endedBattle.has_value());  // growth leaves the battle parked for the reload
    (void)loadNextCampaignBattle(paths, next, grown);
    REQUIRE(anyStatDelta(grown.report));  // growth rolled: the comparisons below can tell
    CHECK(ctx.campaign->army == grown.army);
    CHECK(ctx.campaign->report.leaderDeltas == grown.report.leaderDeltas);
    CHECK(ctx.campaign->report.orgDeltas == grown.report.orgDeltas);

    // Without growth, or with it twice, the carried army differs.
    CampaignRun none = foughtLees(paths, 1, 10);
    closeEndedBattle(none);
    (void)loadNextCampaignBattle(paths, next, none);
    CHECK_FALSE(none.army == grown.army);
    CampaignRun twice = foughtLees(paths, 1, 10);
    closeEndedBattle(twice);
    growEndedBattle(twice);
    growEndedBattle(twice);
    (void)loadNextCampaignBattle(paths, next, twice);
    CHECK_FALSE(twice.army == grown.army);
}

TEST_CASE("Campaign advance selects a text ID by outcome and by side", "[text186]") {
    const int side = GENERATE(0, 1);
    auto run = parkedRun(side, "First");
    run.table.markers.push_back({"#Battle1", 0});
    BattleRow row;
    row.current = "First";
    row.outcome[1] = {"EC", "1001"};
    row.outcome[2] = {"EC", "1101 1202"};
    row.outcome[3] = {"EC", "99999"};
    row.outcome[4] = {"EC", "103  301"};
    run.table.rows.push_back(row);
    SECTION("one text serves both sides") { CHECK(advanceCampaign(run, 2).textId == 1001); }
    SECTION("two texts are side-specific") { CHECK(advanceCampaign(run, 3).textId == (side ? 1202 : 1101)); }
    SECTION("no message") { CHECK(advanceCampaign(run, 4).textId == 99999); }
    SECTION("adjacent delimiters count") { CHECK(advanceCampaign(run, 5).textId == (side ? 0 : 103)); }
}

TEST_CASE("Campaign end waits for the selected BTL text to be dismissed once", "[text186]") {
    rules_test::TempDir dir("outcome");
    AppContext ctx{};
    ctx.paths.root = dir.path();
    fs::create_directories(ctx.paths.campaignDir());
    rules_test::writeTextFile(ctx.paths.campaignDir() / "STORY.TXT",
                              "8\tOther\r\n 42\t\tLast battle|Well done!\r\n42\tDuplicate\r\n");
    REQUIRE(campaignOutcomeText(ctx.paths.campaignDir(), "story.btl", 42) == "Last battle\nWell done!");
    CHECK(campaignOutcomeText(ctx.paths.campaignDir(), "story.btl", 1).empty());
    std::vector<GamePhase> entered;
    ScreenManager screens([&](GamePhase phase) {
        entered.push_back(phase);
        return std::unique_ptr<Screen>{};
    });
    ctx.screens = &screens;
    ctx.campaign = parkedRun(1, "First");
    ctx.campaign->info.database = "story.btl";
    ctx.campaign->table.markers.push_back({"#Battle1", 0});
    BattleRow row;
    row.current = "First";
    row.outcome[2] = {"EC", "99999 42"};
    bool notice = true;
    SECTION("side one sees the text") {}
    SECTION("side zero skips it") {
        ctx.campaign->side = 0;
        notice = false;
    }
    ctx.campaign->table.rows.push_back(row);
    continueCampaign(ctx, 3);
    REQUIRE(screens.noticeOpen() == notice);
    if (notice) {
        screens.applyPending(ctx);
        CHECK(entered.empty());
        CHECK(ctx.campaign->endedBattle.has_value());
        screens.handleEvent(ctx, UiEvent::key(UiKey::Enter));
        CHECK_FALSE(screens.noticeOpen());
    }
    screens.applyPending(ctx);
    CHECK(entered == std::vector<GamePhase>{GamePhase::CampaignEnd});
    CHECK_FALSE(ctx.campaign->endedBattle.has_value());
    CHECK(ctx.campaign->battleNum == 1);
}
