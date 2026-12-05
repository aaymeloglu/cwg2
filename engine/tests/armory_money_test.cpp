// Stage 42 lane B: the money (plan docs/superpowers/plans/2026-12-05-stage42-armory.md, B1 and B2).
// 00494750's weapon arm at its carried sites (pins-armory-logic §1.2) and 00430da0's tail (§1.3).
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <filesystem>
#include <string>
#include <utility>

#include "battle_screen_test_util.h"
#include "corpus_util.h"
#include "gamedata/game_set.h"
#include "rules/combat.h"
#include "rules/orders.h"
#include "rules/retreat.h"
#include "rules/turn.h"
#include "rules_test_util.h"
#include "shell/headless_battle.h"
#include "shell/screens/report_screen.h"

namespace fs = std::filesystem;
using namespace cwg2;
namespace rt = cwg2::rules_test;

namespace {

// makeWeapons() plus WEAPON "Weapon Cost" (+0x70): 501 -> 7, 502 -> 11, 505 -> 13.
void addWeaponCost(SpreadTable& weapons) {
    weapons.header.push_back("Weapon Cost");
    const char* costs[] = {"7", "11", "13"};
    for (size_t i = 0; i < weapons.rows.size(); ++i) weapons.rows[i].push_back(i < 3 ? costs[i] : "0");
}

struct MoneyFixture : rt::CombatFixture {
    MoneyFixture() { addWeaponCost(weapons); }
    RuleTables tables() const { return {unitTypes, weapons, map, tileInfo, terrFx, transFx}; }
    // Every hex unresolved terrain except `keep`: no retreat candidate is admitted.
    void surround(std::initializer_list<int> keep) {
        for (auto& hex : map.hexes) rt::setHexTerrain(hex, -1, tileInfo);
        for (int id : keep) rt::setHexTerrain(rt::hexRef(map, id), 1, tileInfo);
    }
};

// 13 men: trunc(13 / 2) = 6 and trunc(13 / 8) = 1, so the three modes and "after the zero" all differ.
constexpr int kMen = 13;

// 00494750's supply arm on makeWeapons' 502 (Supply Cost 1, Full Supply 8): kMen x `count` / 8, truncated.
constexpr int supplyCredit(int count) { return kMen * count / 8; }

}  // namespace

TEST_CASE("captureWeaponCost: the victim's enemy gains Weapon Cost x men/2, men/8 or men lost", "[stage42]") {
    MoneyFixture fx;
    BattleState st = buildBattleState(rt::buildCombatSet(fx, {{1000, 0, 202, 9001, 502, kMen},
                                                              {2000, 1, 404, 9001, 505, kMen}}));
    captureWeaponCost(st, 0, kMen, WeaponCapture::kHalfMen, fx.weapons);
    CHECK(st.losses.weaponCostCaptured == std::array<int, 2>{0, 11 * 6});
    captureWeaponCost(st, 0, kMen, WeaponCapture::kEighthMen, fx.weapons);
    CHECK(st.losses.weaponCostCaptured == std::array<int, 2>{0, 11 * 6 + 11 * 1});
    captureWeaponCost(st, 1, kMen, WeaponCapture::kMenLost, fx.weapons);  // a Union victim credits side 0
    CHECK(st.losses.weaponCostCaptured == std::array<int, 2>{13 * kMen, 11 * 7});
}

TEST_CASE("captureSupply (00494750's supply arm): the victim's enemy gains Supply Cost x men x count / Full "
          "Supply, multiplied first and truncated, in Supply Captured and its pool",
          "[stage43]") {
    MoneyFixture fx;
    fx.weapons.rows[1][size_t(findColumn(fx.weapons, "Supply Cost"))] = "3";  // 502
    BattleState st = buildBattleState(rt::buildCombatSet(fx, {{1000, 0, 202, 9001, 502, kMen},
                                                              {2000, 1, 404, 9001, 505, kMen}}));
    st.supplyPool = {100, 200};
    st.units[0].supply = st.units[1].supply = 4;
    CHECK(captureSupply(st, 0, 2, fx.weapons) == 9);  // 3 x 13 x 2 / 8 = 9.75: truncated, not 10
    CHECK(st.losses.supplyCaptured == std::array<int, 2>{0, 9});
    CHECK(st.supplyPool == std::array<int, 2>{100, 209});
    CHECK(captureSupply(st, 1, 5, fx.weapons) == 8);  // a Union victim credits side 0: 1 x 13 x 5 / 8
    CHECK(st.losses.supplyCaptured == std::array<int, 2>{8, 9});
    CHECK(st.supplyPool == std::array<int, 2>{108, 209});
    CHECK(captureSupply(st, 1, 0, fx.weapons) == 0);  // nothing taken
    st.units[1].weaponIdx = -1;                       // no weapon row: Full Supply 0 (port bound)
    CHECK(captureSupply(st, 1, 5, fx.weapons) == 0);
    CHECK(st.supplyPool == std::array<int, 2>{108, 209});
    CHECK(st.units[0].supply == 4);  // the arm never writes the victim's own supply
    CHECK(st.units[1].supply == 4);
}

TEST_CASE("00462a60 (462b3a): every casualty credits the enemy cost x the men lost", "[stage42]") {
    MoneyFixture fx;
    BattleState st = buildBattleState(rt::buildCombatSet(fx, {{1000, 0, 202, 9001, 501, 100},
                                                              {2000, 1, 404, 9001, 505, 100}}));
    FixedRng rng(50);
    const CasualtyResult conf = applyCasualtySeverity(st, 0, 0.5, nullptr, -1, false, fx.unitTypes, fx.weapons, rng);
    REQUIRE(conf.menKilled > 0);
    CHECK(st.losses.weaponCostCaptured == std::array<int, 2>{0, 7 * conf.menKilled});
    const CasualtyResult uni = applyCasualtySeverity(st, 1, 0.5, nullptr, -1, false, fx.unitTypes, fx.weapons, rng);
    REQUIRE(uni.menKilled > 0);
    CHECK(st.losses.weaponCostCaptured == std::array<int, 2>{13 * uni.menKilled, 7 * conf.menKilled});
}

TEST_CASE("00498be0 (498dc8): a trapped defender credits cost x men/2 when the attacker is adjacent, men/8 when "
          "not, on its men before removal",
          "[stage42]") {
    MoneyFixture fx;
    const auto trap = [&](int attackerHex) {
        fx.surround({202, attackerHex});
        BattleState st = buildBattleState(rt::buildCombatSet(fx, {{1000, 0, attackerHex, 9001, 501, 100},
                                                                  {2000, 1, 202, 9001, 502, kMen}}));
        st.units[1].supply = 5;
        const DefenderSlotResolution r =
            resolveDefenderSlotOutcome(st, 1, /*slotOutcome=*/1, attackerHex, /*targetHex=*/202, fx.tables(),
                                       rt::kBeginnerNoLog);
        REQUIRE(r.morale.retreat.destroyed);
        CHECK(st.units[1].men == 0);
        // #210: the supply arm of the same call credits the whole supply on the same men; 498dc8 leaves it.
        CHECK(r.morale.supplyCaptured == supplyCredit(5));
        CHECK(st.losses.supplyCaptured == std::array<int, 2>{supplyCredit(5), 0});
        CHECK(st.supplyPool == std::array<int, 2>{supplyCredit(5), 0});
        CHECK(st.units[1].supply == 5);
        return st.losses.weaponCostCaptured;
    };
    SECTION("adjacent (004748a0 holds): surrendered, mode 2") { CHECK(trap(302) == std::array<int, 2>{11 * 6, 0}); }
    SECTION("not adjacent: destroyed, mode 3") { CHECK(trap(404) == std::array<int, 2>{11 * 1, 0}); }
}

TEST_CASE("00497760 (497c21) through the half-start stand-in: a routed unit with no way out surrenders, cost x "
          "men/2 to the enemy",
          "[stage42]") {
    MoneyFixture fx;
    fx.surround({202});
    ScenarioSet set = rt::buildCombatSet(fx, {{1000, 0, 202, 9001, 502, kMen}});
    const LeaderRecord commander = rt::makeCapNeverBindsLeader();
    set.roster.units[0].leaderId = commander.id;
    set.roster = resolveRoster(set.roster.units, {commander}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    st.units[0].outcomeCode = 2;
    st.units[0].stat9 = 1;  // the rally fails
    st.units[0].supply = 5;
    const RoutedRallyResult r = sweepRoutedUnitsForRally(st, 0, fx.unitTypes, fx.weapons, fx.map, fx.tileInfo,
                                                         fx.terrFx, fx.transFx, rt::kBeginnerNoLog);
    REQUIRE(r.destroyed == 1);
    CHECK(st.losses.weaponCostCaptured == std::array<int, 2>{0, 11 * 6});
    // #210: and its supply arm, the whole supply on the men before the removal (pool and Supply Captured).
    CHECK(st.losses.supplyCaptured == std::array<int, 2>{0, supplyCredit(5)});
    CHECK(st.supplyPool == std::array<int, 2>{0, supplyCredit(5)});
}

TEST_CASE("settleCapturedWeapons: an early finish scales the favoured side x1.25 and the other x0.75, rounded "
          "half away, then adds each side's leftover supply pool",
          "[stage42]") {
    BattleState st;
    st.supplyPool = {10000, 40000};
    const auto settle = [&](std::array<int, 2> money, int side, int turn, int total, EarlyFinish ef) {
        st.losses.weaponCostCaptured = money;
        st.turn = turn;
        settleCapturedWeapons(st, side, total, ef);
        return st.losses.weaponCostCaptured;
    };
    // 2 x 1.25 = 2.5 -> 3 and 2 x 0.75 = 1.5 -> 2 (both away from zero).
    CHECK(settle({2, 2}, 1, 3, 10, EarlyFinish::kFavorsSide) == std::array<int, 2>{10000 + 2, 40000 + 3});
    CHECK(settle({2, 2}, 0, 3, 10, EarlyFinish::kFavorsSide) == std::array<int, 2>{10000 + 3, 40000 + 2});
    CHECK(settle({100, 7}, 0, 3, 10, EarlyFinish::kFavorsEnemy) == std::array<int, 2>{10000 + 75, 40000 + 9});
    // Not early: the last turn (turn == total - 1 is not < total - 1), or no direction. The pool still adds.
    CHECK(settle({100, 7}, 0, 9, 10, EarlyFinish::kFavorsSide) == std::array<int, 2>{10100, 40007});
    CHECK(settle({100, 7}, 0, 3, 10, EarlyFinish::kNotEarly) == std::array<int, 2>{10100, 40007});
}

TEST_CASE("the battle end settles once, at the result screen, on a standalone battle too", "[stage42]") {
    test::Harness h;
    test::RecordingScreenManager rec;
    h.ctx.screens = &rec;
    BattleScreen s(test::makeTestModel());
    BattleState& state = BattleScreenTestApi::modelForTest(s).state;
    state.losses.weaponCostCaptured = {850, 26};
    state.supplyPool = {1000, 4000};
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // the opening modal

    s.devOpenEndgameReport(h.ctx);  // a turn-limit end: no scaling
    CHECK(s.model().state.losses.weaponCostCaptured == std::array<int, 2>{1850, 4026});
    // The endgame report paints the settled pair (004306e0 in WM_PAINT, after 00430da0 in WM_CREATE).
    const auto* report = dynamic_cast<ReportScreen*>(BattleScreenTestApi::overlayForTest(s));
    REQUIRE(report != nullptr);
    REQUIRE(report->rows()[7].label == "Weapon Cost Captured");
    CHECK(report->rows()[7].conf == 1850);
    CHECK(report->rows()[7].uni == 4026);
    BattleScreenTestApi::reopenResultScreenForTest(s, h.ctx);
    CHECK(s.model().state.losses.weaponCostCaptured == std::array<int, 2>{1850, 4026});
    CHECK(s.endedBattle().state.losses.weaponCostCaptured == std::array<int, 2>{1850, 4026});
}

TEST_CASE("a campaign battle resumed at the result screen settles once, with gradeBattle's early finish",
          "[stage42]") {
    test::Harness h;
    test::RecordingScreenManager rec;
    h.ctx.screens = &rec;
    h.ctx.campaign = CampaignRun{};
    BattleScreen s(test::makeTestModel(/*side=*/1));
    BattleModel& m = BattleScreenTestApi::modelForTest(s);
    m.state.units[0].men = 0;              // the Confederates are gone: the Union player's early win
    m.set.info.lastTurn.hour += 8;         // 10 turns, so turn 1 finishes early
    m.state.losses.weaponCostCaptured = {2, 2};
    m.state.supplyPool = {1000, 4000};
    bool resume = true;
    int records = 0;
    BattleScreenTestApi::setCampaignCallsForTest(
        s, {[&records](CampaignRun&, const BattleScreen::CampaignBattleResult&) { ++records; },
            [](AppContext&, int) {}, [&resume](CampaignRun&) { return std::exchange(resume, false); }});
    s.enter(h.ctx);
    REQUIRE(s.overlayOpen());
    CHECK(records == 1);
    // kFavorsSide for the Union player: the Union x1.25 (2 -> 3), the Confederates x0.75 (2 -> 2).
    CHECK(s.model().state.losses.weaponCostCaptured == std::array<int, 2>{1002, 4003});
    BattleScreenTestApi::reopenResultScreenForTest(s, h.ctx);
    CHECK(s.model().state.losses.weaponCostCaptured == std::array<int, 2>{1002, 4003});
}

TEST_CASE("corpus: a headless battle settles at its end: casualties bought weapon cost on top of the leftover "
          "pools",
          "[corpus][stage42]") {
    const fs::path root = test::corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    AppContext ctx;
    ctx.paths = GameDataPaths{root / "CWG2DATA"};
    // Bull Run's first campaign battle, with the seeds the campaign driver test gives it: it has casualties.
    const fs::path manifest = findScenarioManifestByStem(ctx.paths, "BlackH");
    REQUIRE_FALSE(manifest.empty());
    BattleModel m(loadScenarioSet(ctx.paths, manifest));
    m.playerSide = 1;
    const HeadlessBattleResult r = playBattleToEnd(ctx, std::move(m), 3, 4);
    INFO(r.error);
    REQUIRE(r.ended);
    REQUIRE(r.endedBattle.has_value());
    const BattleState& ended = r.endedBattle->state;
    INFO("killed " << r.losses.killed[0] << "/" << r.losses.killed[1] << " money " << r.losses.weaponCostCaptured[0]
                   << "/" << r.losses.weaponCostCaptured[1] << " pool " << ended.supplyPool[0] << "/"
                   << ended.supplyPool[1]);
    REQUIRE(r.losses.killed[0] + r.losses.killed[1] > 0);
    CHECK(ended.losses.weaponCostCaptured == r.losses.weaponCostCaptured);
    for (size_t side = 0; side < 2; ++side) CHECK(r.losses.weaponCostCaptured[side] >= ended.supplyPool[side]);
    CHECK(r.losses.weaponCostCaptured[0] + r.losses.weaponCostCaptured[1] >
          ended.supplyPool[0] + ended.supplyPool[1]);
}
