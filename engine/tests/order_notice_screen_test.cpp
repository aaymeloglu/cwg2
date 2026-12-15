// Stage 16 T4: the order ladders' NOTICE / SURPRISE box (00491260 4915be, 00490430 490817), shown to a human
// attacker before the attack resolves.
#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "battle_screen_test_util.h"
#include "rules/battle_state.h"
#include "rules/presentation.h"
#include "shell/screens/battle_screen.h"
#include "shell/screens/battle_screen_test_api.h"
#include "shell_test_util.h"

using namespace cwg2;
using cwg2::test::countIndex;
using cwg2::test::Harness;
using cwg2::test::selectKeepingStat9;
using cwg2::test::makeBareMap;

namespace {

// Confederate infantry A (9002, class 1, in line, stat9 85) at 505 against Union infantry T (9002) at 506.
// T in formation 0 is a 00463840 surprise target; in line it is an ordinary one.
BattleModel makeMeleeModel(bool targetInLine, bool aiAttacker = false) {
    ScenarioSet set = makeBareMap();
    const auto unit = [](int id, int side, int hex) {
        UnitRecord u;
        u.id = id; u.side = side; u.hexId = hex; u.movePoints = 5; u.unitTypeId = 9002; u.weaponId = 501;
        u.origMen = u.men = 100; u.u7 = 82; u.u8 = 85;
        return u;
    };
    set.roster = cwg2::test::resolveCorpsRoster({unit(1, 0, 505), unit(2, 1, 506)});
    BattleModel m = cwg2::test::buildFixtureModel(std::move(set), /*playerSide=*/0, /*supply=*/8);
    m.state.units[0].formation = 1;  // no reform cost
    m.state.units[0].stat9 = 85;     // 004651c0 (> 24) and 00464e50 (85 * 0.016 = 1.36 > 1.2)
    m.state.units[0].stat7 = m.state.units[0].stat8 = 85;
    if (targetInLine) m.state.units[1].formation = 1;
    m.state.aiControlled[0] = aiAttacker;
    if (aiAttacker) m.state.units[0].supply = 3;  // aiShouldCharge's supply < 4 gate: an ordinary attack
    return m;
}

void enterSelectingA(BattleScreen& s, Harness& h) {
    s.enter(h.ctx);
    selectKeepingStat9(s, [&] {
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        REQUIRE(s.devSelectHex(505));
    });
}

void drainTurnModals(BattleScreen& s, Harness& h) {
    for (int i = 0; i < 16 && s.turnModalOpen(); ++i) cwg2::test::pressEnter(s, h.ctx);
    REQUIRE_FALSE(s.turnModalOpen());
}

}  // namespace

TEST_CASE("A human melee order on a surprise target shows SURPRISE ATTACK body 21 before resolving; OK resolves it",
          "[stage16][notice-screen]") {
    Harness h;
    BattleScreen s(makeMeleeModel(/*targetInLine=*/false));
    enterSelectingA(s, h);
    const BattleState before = s.model().state;
    const auto saved = s.buildSaveGame();
    s.devIssueAttack(h.ctx, 5, 6);
    REQUIRE(BattleScreenTestApi::orderNoticeOpen(s));
    CHECK(BattleScreenTestApi::orderNoticeTitle(s) == kSurpriseAttackTitleText);
    CHECK(BattleScreenTestApi::orderNoticeText(s) == kCaughtBritchesDownText);
    CHECK(s.model().state == before);  // nothing marked, fired or drawn yet
    CHECK(s.buildSaveGame().rngState == saved.rngState);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    CHECK_FALSE(BattleScreenTestApi::orderNoticeOpen(s));
    CHECK(s.model().state.units[0].fired);
    CHECK(s.turnModalOpen());  // the attack's result modals follow
}

TEST_CASE("An empty defender's notice follows any surprise and holds the attack until final OK",
          "[notice-screen]") {
    Harness h;
    bool inLine = false;
    SECTION("ammunition alone") { inLine = true; }
    SECTION("surprise followed by ammunition") {}
    auto model = makeMeleeModel(inLine);
    model.state.units[1].supply = 0;
    BattleScreen s(std::move(model));
    enterSelectingA(s, h);
    const auto before = s.buildSaveGame();
    s.devIssueAttack(h.ctx, 5, 6);
    if (!inLine) {
        REQUIRE(BattleScreenTestApi::orderNoticeOpen(s));
        CHECK(BattleScreenTestApi::orderNoticeText(s) == kCaughtBritchesDownText);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    }
    REQUIRE(BattleScreenTestApi::orderNoticeOpen(s));
    CHECK(BattleScreenTestApi::orderNoticeTitle(s) == kNoticeTitleText);
    CHECK(BattleScreenTestApi::orderNoticeText(s) == kNoAmmunitionText);
    CHECK(s.buildSaveGame() == before);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    CHECK_FALSE(BattleScreenTestApi::orderNoticeOpen(s));
    CHECK(s.model().state.units[0].fired);
}

TEST_CASE("No order notice on an ordinary target or for an AI attacker (00483e50 audience 3)",
          "[stage16][notice-screen]") {
    SECTION("ordinary target: the attack resolves at once") {
        Harness h;
        BattleScreen s(makeMeleeModel(/*targetInLine=*/true));
        enterSelectingA(s, h);
        const AttackResult r = s.devIssueAttack(h.ctx, 5, 6);
        CHECK(r.ok);
        CHECK_FALSE(BattleScreenTestApi::orderNoticeOpen(s));
        CHECK(s.model().state.units[0].fired);
    }
    SECTION("AI attacker on a surprise target: no box, resolved, reason 2") {
        Harness h;
        auto model = makeMeleeModel(/*targetInLine=*/false, /*aiAttacker=*/true);
        model.state.units[1].supply = 0;
        BattleScreen s(std::move(model));
        selectKeepingStat9(s, [&] { s.enter(h.ctx); });
        drainTurnModals(s, h);
        selectKeepingStat9(s, [&] { REQUIRE(s.devSelectHex(505)); });
        const AttackResult r = s.devIssueAttack(h.ctx, 5, 6);
        CHECK(r.ok);
        CHECK(r.meleeReason == MeleeDispatchReason::kSurprise);
        CHECK_FALSE(BattleScreenTestApi::orderNoticeOpen(s));
    }
}

TEST_CASE("render() draws the open order notice (S10-5 rule)", "[stage16][notice-screen]") {
    Harness h;
    cwg2::test::installMenuFont(h.ctx);
    BattleScreen s(makeMeleeModel(/*targetInLine=*/false));
    enterSelectingA(s, h);
    IndexedFramebuffer before;
    s.render(h.ctx, before);
    REQUIRE(countIndex(before, 63) == 0);
    s.devIssueAttack(h.ctx, 5, 6);
    REQUIRE(BattleScreenTestApi::orderNoticeOpen(s));
    IndexedFramebuffer open;
    s.render(h.ctx, open);
    CHECK(countIndex(open, 63) > 100);  // the modal's wood frame
    drainTurnModals(s, h);
    IndexedFramebuffer closed;
    s.render(h.ctx, closed);
    CHECK(countIndex(closed, 63) == 0);
}

TEST_CASE("A real map left-click on a surprise target opens the order notice; OK resolves the attack",
          "[stage16][notice-screen]") {
    Harness h;
    BattleScreen s(makeMeleeModel(/*targetInLine=*/false));
    enterSelectingA(s, h);
    REQUIRE(s.devCamera());
    s.devCamera()->scrollTo(0, 4);
    s.handleEvent(h.ctx, cwg2::test::leftClickHex(*s.camera(), 5, 6));
    REQUIRE(BattleScreenTestApi::orderNoticeOpen(s));
    CHECK_FALSE(s.model().state.units[0].fired);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    CHECK(s.model().state.units[0].fired);
}
