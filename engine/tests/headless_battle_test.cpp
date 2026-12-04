// Stage 39 PR 1 (docs/superpowers/plans/2026-12-04-stage39-campaign-skeleton.md), lane A4 (#176): the
// headless campaign driver chains real battles through campaign_run. The one-turn fixture tests of
// playBattleToEnd live with their fixture in ai_battle_e2e_test.cpp.
#include <catch2/catch_test_macros.hpp>

#include <filesystem>

#include "corpus_util.h"
#include "gamedata/game_set.h"
#include "rules/campaign_run.h"
#include "shell/headless_battle.h"
#include "shell/screen.h"

namespace fs = std::filesystem;
using namespace cwg2;

TEST_CASE("corpus: the headless driver chains Bull Run's two battles from the Union side", "[corpus][stage39]") {
    const fs::path root = cwg2::test::corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    AppContext ctx;
    ctx.paths = GameDataPaths{root / "CWG2DATA"};

    const HeadlessCampaignResult r = playCampaign(ctx, ctx.paths.campaignDir() / "BULLRUN.CMP", 1, 2, 1);
    INFO(r.error);
    CHECK(r.error.empty());
    REQUIRE(r.battles.size() == 2);
    CHECK(r.battles[0].stem == "BlackH");
    CHECK(r.battles[0].battleNum == 0);
    REQUIRE(r.battles[0].advance.step == CampaignStep::kNextBattle);
    CHECK(r.battles[1].stem == r.battles[0].advance.nextStem);
    CHECK(r.battles[1].battleNum == 1);
    CHECK(r.run.side == 1);

    // Each battle is recorded once, under its scenario's full name, with the column it ended on.
    std::array<int, 2> killed{}, vp{};
    REQUIRE(r.run.history.size() == 2);
    for (size_t i = 0; i < 2; ++i) {
        const HeadlessBattleResult& b = r.battles[i].result;
        REQUIRE(b.ended);
        CHECK(b.column == outcomeColumn(b.grade.tier, 1));
        CHECK(r.run.history[i].column == b.column);
        for (size_t s = 0; s < 2; ++s) {
            killed[s] += b.losses.killed[s];
            vp[s] += b.vp[s];
        }
    }
    CHECK(r.run.history[0].fullName != r.run.history[1].fullName);
    CHECK(r.run.killed == killed);
    CHECK(r.run.vp == vp);
    CHECK(describeCampaignBattle(r.battles[0]).rfind("battle 1 BlackH: turn ", 0) == 0);
}
