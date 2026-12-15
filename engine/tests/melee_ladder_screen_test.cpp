#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "battle_screen_test_util.h"
#include "rules/battle_state.h"
#include "rules/presentation.h"
#include "shell/prefs.h"
#include "shell/screens/battle_screen.h"
#include "shell/screens/battle_screen_test_api.h"
#include "shell_test_util.h"

using namespace cwg2;
using cwg2::test::countIndex;
using cwg2::test::Harness;
using cwg2::test::selectKeepingStat9;
using cwg2::test::makeBareMap;

namespace {
// Confederate infantry A (9002, class 1, weapon 501, formation 1, stat9 85, MP 2) at 505; a
// Confederate artillery F (9003, Stack 2 -- A may stack with it) at 506, A's only approach to
// the Union target T (9001) at 507 within its one Move-1 step (2 - 1 collapses to 0); no
// friend-free hex A can reach borders 507, so the strict-stacking probe fails (local_4 = 1).
// Union units at each of `flankHexes`. From 506, d = S: the flank hexes are SW 406 and SE 606,
// both bordering 507.
BattleModel makeFlankModel(std::vector<int> flankHexes) {
    ScenarioSet set = makeBareMap();
    const auto unit = [](int id, int side, int hex, int type, int weapon) {
        UnitRecord u;
        u.id = id; u.side = side; u.hexId = hex; u.movePoints = 5; u.unitTypeId = type; u.weaponId = weapon;
        u.origMen = u.men = 100; u.u7 = 82; u.u8 = 85;
        return u;
    };
    std::vector<UnitRecord> units{unit(1, 0, 505, 9002, 501), unit(2, 0, 506, 9003, 505), unit(3, 1, 507, 9001, 501)};
    for (int hex : flankHexes) units.push_back(unit(int(units.size()) + 1, 1, hex, 9001, 501));
    set.roster = cwg2::test::resolveCorpsRoster(std::move(units));
    BattleModel m = cwg2::test::buildFixtureModel(std::move(set), /*playerSide=*/0, /*supply=*/8);
    m.state.units[0].formation = 1;  // no reform cost
    m.state.units[0].stat9 = 85;     // 004651c0 (> 24) and 00464e50 (85 * 0.016 = 1.36 > 1.2)
    m.state.units[0].mp = 2;         // one step: 506 only
    return m;
}

void enterSelectingA(BattleScreen& s, Harness& h) {
    s.enter(h.ctx);
    selectKeepingStat9(s, [&] { s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter)); });
    selectKeepingStat9(s, [&] { REQUIRE(s.devSelectHex(505)); });
}
}  // namespace

TEST_CASE("An approach through friendly ground with no safe flank asks WARNING (string 10)",
          "[stage15][melee-screen]") {
    Harness h;
    BattleScreen s(makeFlankModel({406, 606}));
    enterSelectingA(s, h);
    const BattleState before = s.model().state;
    const auto saved = s.buildSaveGame();
    s.devIssueAttack(h.ctx, 5, 7);
    REQUIRE(BattleScreenTestApi::flankWarningModalOpen(s));
    CHECK(BattleScreenTestApi::flankWarningModal(s)->message() == kFlankWarningText);
    CHECK(BattleScreenTestApi::flankWarningModal(s)->leftLabel() == "No");
    CHECK(BattleScreenTestApi::flankWarningModal(s)->rightLabel() == "Yes");
    CHECK(s.model().state == before);  // nothing moved or fired yet
    CHECK(s.buildSaveGame().rngState == saved.rngState);
}

TEST_CASE("Yes on WARNING proceeds with the attack (IDYES clears -1 to 0)", "[stage15][melee-screen]") {
    Harness h;
    BattleScreen s(makeFlankModel({406, 606}));
    enterSelectingA(s, h);
    s.devIssueAttack(h.ctx, 5, 7);
    REQUIRE(BattleScreenTestApi::flankWarningModalOpen(s));
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // Yes
    CHECK_FALSE(BattleScreenTestApi::flankWarningModalOpen(s));
    CHECK(s.model().state.units[0].hexId != 505);  // moved to 506 (it may advance further if 507 empties)
    CHECK(s.model().state.units[0].fired);
}

TEST_CASE("No on WARNING cancels with No_sir (code -1, 00490330 default)", "[stage15][melee-screen]") {
    Harness h;
    BattleScreen s(makeFlankModel({406, 606}));
    enterSelectingA(s, h);
    s.devIssueAttack(h.ctx, 5, 7);
    REQUIRE(BattleScreenTestApi::flankWarningModalOpen(s));
    const BattleState before = s.model().state;
    const int noSirBefore = BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));  // No
    CHECK_FALSE(BattleScreenTestApi::flankWarningModalOpen(s));
    CHECK(s.model().state == before);
    CHECK(BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow) == noSirBefore + 1);
    CHECK_FALSE(s.turnModalOpen());
}

TEST_CASE("One admissible flank hex means no WARNING", "[stage15][melee-screen]") {
    Harness h;
    BattleScreen s(makeFlankModel({606}));  // SW 406 open
    enterSelectingA(s, h);
    const AttackResult r = s.devIssueAttack(h.ctx, 5, 7);
    CHECK_FALSE(BattleScreenTestApi::flankWarningModalOpen(s));
    CHECK(r.ok);
    CHECK(s.model().state.units[0].fired);
}

TEST_CASE("The AI answers WARNING No: the attack is refused silently", "[stage15][melee-screen]") {
    Harness h;
    BattleModel m = makeFlankModel({406, 606});
    m.state.aiControlled[0] = true;
    m.state.units[0].supply = 3;  // aiShouldCharge's supply < 4 gate: an ordinary attack, so rung 9 decides
    BattleScreen s(std::move(m));
    selectKeepingStat9(s, [&] { s.enter(h.ctx); });
    selectKeepingStat9(s, [&] { REQUIRE(s.aiSelectUnit(0)); });
    const BattleState before = s.model().state;
    const int noSirBefore = BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow);
    const AttackResult r = s.devIssueAttack(h.ctx, 5, 7);
    CHECK_FALSE(r.ok);
    CHECK(r.refusal == AttackRefusal::kNoSafeFallback);  // 00477660 case 0x65 -> 7
    CHECK_FALSE(BattleScreenTestApi::flankWarningModalOpen(s));
    CHECK(BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow) == noSirBefore);
    CHECK(s.model().state == before);
}

TEST_CASE("Prefs::difficulty reaches the melee ladder (Intermediate refuses 50/50/50)", "[stage15][melee-screen]") {
    for (bool intermediate : {false, true}) {
        INFO("intermediate=" << intermediate);
        Harness h;
        Prefs prefs;
        prefs.difficulty = intermediate ? Difficulty::Intermediate : Difficulty::Beginner;
        h.ctx.prefs = &prefs;
        BattleModel m = makeFlankModel({606});  // 406 open: no WARNING
        BattleUnit& a = m.state.units[0];
        a.stat7 = a.stat8 = a.stat9 = 50;  // no leader: Intermediate needs 160 - 150 = 10 < u8 = 0 -> refused
        a.men = 1000;                      // 00464e50 passes on strength: 391 > 4 * 77
        BattleScreen s(std::move(m));
        enterSelectingA(s, h);
        const AttackResult r = s.devIssueAttack(h.ctx, 5, 7);
        CHECK(r.ok == !intermediate);
        if (intermediate) CHECK(r.refusal == AttackRefusal::kNotWorthy);
    }
}

TEST_CASE("The selection's stored stat9 is what the ladder reads: a hand-set 99 over inputs that refresh low "
          "is not shaded and refuses with code 2 (#103)", "[stage37][melee-screen]") {
    Harness h;
    BattleModel m = makeFlankModel({606});  // 406 open: no WARNING
    BattleUnit& a = m.state.units[0];
    a.stat9 = 99;                // would clear 00464e50: (4 * 99 + 1) * 0.004 = 1.588 > 1.2
    a.stat10 = a.stat11 = 1;     // but the selection's refresh (stat7 82, stat8 85) stores about 42
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(s.devSelectHex(505));
    CHECK(s.model().state.units[0].stat9 < 50);
    REQUIRE(s.devAttackRangePtr());
    CHECK(s.devAttackRangePtr()->count(507) == 0);  // not shaded attackable
    const AttackResult r = s.devIssueAttack(h.ctx, 5, 7);
    CHECK_FALSE(r.ok);
    CHECK(r.refusal == AttackRefusal::kNotWorthy);  // code 2, 00464e50 (melee rung 5)
}

TEST_CASE("Advanced reaches resolveAttack's preflight too (a stat-20 attacker under a strong leader)",
          "[stage15][melee-screen]") {
    // 004651c0 Advanced is not monotone with Beginner: u7 99, stat10 = stat11 = 99 give
    // t = ((396 + 198) / 6 - 70) * (-1/3) + 24 = 14.33, so stat7 20 passes; 170 - 200 < u8 50.
    // At Beginner the same unit fails (20 <= 24). The attack must succeed end to end, so
    // the preflight in resolveAttack has to see Advanced as well (AttackOptions::eligibility).
    Harness h;
    Prefs prefs;
    prefs.difficulty = Difficulty::Advanced;
    h.ctx.prefs = &prefs;
    BattleModel m = makeFlankModel({606});  // 406 open: no WARNING
    BattleUnit& a = m.state.units[0];
    a.stat7 = 20; a.stat8 = 90; a.stat9 = 90; a.stat10 = 99; a.stat11 = 99;
    LeaderState leader;
    leader.u7 = 99;
    leader.u8 = 50;
    m.state.leaders.push_back(leader);
    a.leaderIdx = int(m.state.leaders.size()) - 1;
    BattleScreen s(std::move(m));
    enterSelectingA(s, h);
    const AttackResult r = s.devIssueAttack(h.ctx, 5, 7);
    CHECK(r.ok);
    CHECK(r.refusal == AttackRefusal::kNone);
    CHECK(s.model().state.units[0].fired);
}

TEST_CASE("render() draws the open WARNING modal (S10-5 rule)", "[stage15][melee-screen]") {
    Harness h;
    cwg2::test::installMenuFont(h.ctx);
    BattleScreen s(makeFlankModel({406, 606}));
    enterSelectingA(s, h);
    IndexedFramebuffer before;
    s.render(h.ctx, before);
    REQUIRE(countIndex(before, 63) == 0);
    s.devIssueAttack(h.ctx, 5, 7);
    REQUIRE(BattleScreenTestApi::flankWarningModalOpen(s));
    IndexedFramebuffer open;
    s.render(h.ctx, open);
    CHECK(countIndex(open, 63) > 100);  // the modal's wood frame
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));
    IndexedFramebuffer closed;
    s.render(h.ctx, closed);
    CHECK(countIndex(closed, 63) == 0);
}

TEST_CASE("No attack refusal writes the 257 px message strip (port-gate texts are wider)",
          "[stage15][melee-screen]") {
    // A port-only text wider than the strip must not reach it. Each text below measures
    // wider than the strip in the menu font, so the width check has teeth.
    Harness h;
    cwg2::test::installMenuFont(h.ctx);
    const FontAtlas& font = *h.ctx.menuFont;
    const int stripWidth = BattleHud::messageRect().w;
    REQUIRE(stripWidth == 257);
    const std::string changed = kAttackChangedReason;
    for (const std::string& text :
         {std::string(kPortGateFallbackText), changed, std::string(kChargeNotEnoughSupplyText)})
        REQUIRE(font.textWidthPreserve(text) > stripWidth);
    const auto stripFits = [&](const BattleScreen& s) {
        return font.textWidthPreserve(s.hud().messageText()) <= stripWidth;
    };
    {
        // A port gate with an empty reason (a friendly target hex): the fallback modal, No_sir.
        BattleScreen s(makeFlankModel({}));
        enterSelectingA(s, h);
        const std::string hintBefore = s.hud().messageText();
        const int noSirBefore = BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow);
        const AttackResult r = s.devIssueAttack(h.ctx, 5, 6);
        CHECK_FALSE(r.ok);
        CHECK(r.refusal == AttackRefusal::kNone);
        CHECK(s.turnModalOpen());
        CHECK(s.lastQueuedModalMessage() == kPortGateFallbackText);
        CHECK(BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow) == noSirBefore + 1);
        CHECK(s.hud().messageText() == hintBefore);
        CHECK(stripFits(s));
    }
    {
        // Stale WARNING consent: the "attack has changed" port text, modal only.
        BattleScreen s(makeFlankModel({406, 606}));
        enterSelectingA(s, h);
        const std::string hintBefore = s.hud().messageText();
        s.devIssueAttack(h.ctx, 5, 7);
        REQUIRE(BattleScreenTestApi::flankWarningModalOpen(s));
        ++BattleScreenTestApi::modelForTest(s).state.units[0].historyStat;
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // Yes
        CHECK(s.turnModalOpen());
        CHECK(s.lastQueuedModalMessage() == changed);
        CHECK_FALSE(s.model().state.units[0].fired);
        CHECK(s.hud().messageText() == hintBefore);
        CHECK(stripFits(s));
    }
}

TEST_CASE("A flank WARNING plan carries no order notice even on a surprise target (rung 9's -1 skips 4915be)",
          "[stage16][notice-screen]") {
    Harness h;
    BattleModel m = makeFlankModel({406, 606});
    m.state.units[2].unitTypeIdx = 1;  // T becomes 9002, class 1 in formation 0: a 00463840 surprise target
    BattleScreen s(std::move(m));
    enterSelectingA(s, h);
    s.devIssueAttack(h.ctx, 5, 7);
    REQUIRE(BattleScreenTestApi::flankWarningModalOpen(s));
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // Yes
    CHECK_FALSE(BattleScreenTestApi::orderNoticeOpen(s));
    CHECK(s.model().state.units[0].fired);
}
