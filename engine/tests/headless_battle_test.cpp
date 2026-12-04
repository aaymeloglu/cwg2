// Stage 39 PR 1 (docs/superpowers/plans/2026-12-04-stage39-campaign-skeleton.md), lane A4 (#176): the
// headless campaign driver chains real battles through campaign_run. The one-turn fixture tests of
// playBattleToEnd live with their fixture in ai_battle_e2e_test.cpp.
#include <catch2/catch_test_macros.hpp>

#include <filesystem>

#include "corpus_util.h"
#include "gamedata/game_set.h"
#include "gamedata/turn_schedule.h"
#include "rules/campaign_run.h"
#include "shell/headless_battle.h"
#include "shell/screen.h"

namespace fs = std::filesystem;
using namespace cwg2;

TEST_CASE("corpus: the headless driver chains Bull Run's two battles from the Union side", "[corpus][stage39]") {
    // Seed 3 makes battle 1 a Confederate Major (column 1, the Union's tier 5), so the column and the
    // player's tier pick different rows: a driver that advanced on the tier would go to Bull5.
    const fs::path root = cwg2::test::corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    AppContext ctx;
    ctx.paths = GameDataPaths{root / "CWG2DATA"};

    const HeadlessCampaignResult r = playCampaign(ctx, ctx.paths.campaignDir() / "BULLRUN.CMP", 1, 2, 3);
    INFO(r.error);
    CHECK(r.error.empty());
    REQUIRE(r.battles.size() == 2);
    CHECK(r.battles[0].stem == "BlackH");
    CHECK(r.battles[0].battleNum == 0);
    REQUIRE(r.battles[0].advance.step == CampaignStep::kNextBattle);
    CHECK(r.battles[1].stem == r.battles[0].advance.nextStem);
    const int column = r.battles[0].result.column;
    REQUIRE(column != 3);  // a draw is column 3 from either side; pick another seed if the AI changes
    CHECK(r.battles[1].stem == r.run.table.rows[0].outcome[size_t(column - 1)].next);  // BlackH's row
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

    // Stage 40: battle 1's end folded into the army it seeded, and battle 2 was loaded over it; the
    // campaign end runs no battle end, and the reload consumed the parked battle.
    CHECK(r.battles[0].armyOrgs > 0);
    CHECK(r.battles[0].armyLeaders > 0);
    CHECK(r.battles[1].armyOrgs == r.run.army.orgs.size());
    CHECK(r.battles[1].armyLeaders == r.run.army.leaders.size());
    // Battle 2's reload merged its .ORG into the carried army. Bull1 names the same orgs and leaders
    // as BlackH, so the counts hold; the merge shows in f21 (field 21, +0xd8) instead. Each arm of
    // the merge takes it from the next file and nothing else writes it, and BlackH's and Bull1's
    // differ on 34 orgs: every org carries Bull1's f21.
    const RosterRecords first = loadRosterRecords(findScenarioManifestByStem(ctx.paths, r.battles[0].stem));
    const RosterRecords second = loadRosterRecords(findScenarioManifestByStem(ctx.paths, r.battles[1].stem));
    REQUIRE(first.orgs.size() == second.orgs.size());
    REQUIRE(r.run.army.orgs.size() == second.orgs.size());
    int changed = 0;
    for (size_t i = 0; i < second.orgs.size(); ++i) {
        const OrgRecord& next = second.orgs[i];
        REQUIRE(first.orgs[i].id == next.id);
        REQUIRE(r.run.army.orgs[i].id == next.id);
        INFO("org " << next.id);
        CHECK(r.run.army.orgs[i].f21 == next.f21);
        if (first.orgs[i].f21 != next.f21) ++changed;
    }
    CHECK(changed > 0);  // else the f21 check cannot tell a merged army from battle 1's
    CHECK_FALSE(r.run.endedBattle.has_value());
    CHECK(r.run.killed == killed);
    CHECK(r.run.vp == vp);
    CHECK(describeCampaignBattle(r.battles[0]).rfind("battle 1 BlackH: turn ", 0) == 0);

    // Stage 41: growth's inputs are the fought battle's (pins-gaps §1.2): [0x4ec1d4] lyear, 0-based from
    // 1861, and 00470410's turn count, the one the endgame graded with. Battle 2 ends the campaign, so
    // its result keeps the battle it would have parked.
    REQUIRE(r.battles[1].result.endedBattle.has_value());
    const InterludeInputs& in = r.battles[1].result.endedBattle->inputs;
    const ScenarioSet set2 = loadScenarioSet(ctx.paths, findScenarioManifestByStem(ctx.paths, r.battles[1].stem));
    CHECK(in.lyear == 0);  // July 1861
    CHECK(in.lyear == set2.info.lastTurn.year - 1861);
    CHECK(in.totalTurns == battleTurnCount(ctx.paths, set2.info));
    CHECK(in.totalTurns > 1);  // not endTotalTurns_'s default
    CHECK(in.scenarioLevel == set2.info.level);

    // Stage 41: the driver runs growth at battle 1's interlude (004aab80 after 004ab480). Only growth
    // writes the org deltas' f10/f9 (004aae70), so a non-zero one shows it ran on the parked battle.
    // Battle 2 ends the campaign with no interlude, so the report is still battle 1's.
    bool orgGrew = false;
    for (const OrgDelta& d : r.run.report.orgDeltas) orgGrew = orgGrew || d.f10 != 0 || d.f9 != 0;
    CHECK(orgGrew);
}
