// #48: 00462cf0's boxes mid-attack, through the battle screen: the 0x67 Leader Replacement Question
// (the held order, its answers, the computer seat, the approach walk and the board exit) and the
// 0x78 notices. The seeds were found by search for each case; each test REQUIREs its case first.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "artillery_screen_fixture.h"
#include "battle_screen_test_util.h"
#include "rules/battle_state.h"
#include "rules/movement.h"
#include "rules/presentation.h"
#include "shell/screens/ai_turn_driver.h"
#include "shell/screens/battle_screen.h"
#include "shell/screens/battle_screen_test_api.h"
#include "shell_test_util.h"

using namespace cwg2;
using cwg2::test::enterWithGunSelected;
using cwg2::test::Harness;
using cwg2::test::installDeployedGunTerrain;
using cwg2::test::kWeaponTextIndirect;
using cwg2::test::kWeaponTextIndirectHeavy;
using cwg2::test::makeArtilleryModel;
using cwg2::test::selectKeepingStat9;

namespace {
LeaderState fieldLeader(int id, int side, int health) {
    LeaderState leader;
    leader.id = id;
    leader.side = side;
    leader.health = health;
    leader.u6 = leader.u7 = leader.u8 = 50;
    return leader;
}

// The gun (2000 men, which keeps the casualty chance up) and the Union target on 509, whose leader
// is at `health`.
BattleModel leaderTargetModel(int health, std::array<bool, 2> ai = {false, false}) {
    auto m = makeArtilleryModel(505, false);
    m.state.units[0].men = m.state.units[0].origMen = 2000;
    m.state.leaders.push_back(fieldLeader(7001, 1, health));
    m.state.units[1].leaderIdx = int(m.state.leaders.size()) - 1;
    m.state.aiControlled = ai;
    return m;
}

// Hotseat melee: Confederate infantry (state id 2, 508) attacks the Union infantry on 509; both
// 3000 men and both leaders at 60.
std::unique_ptr<BattleScreen> meleeLeaderScreen(Harness& h, uint32_t seed, int attackerHex = 508,
                                                const std::function<void(BattleModel&)>& tweak = {}) {
    auto m = makeArtilleryModel(505, false, {509}, {attackerHex});
    for (size_t i = 1; i < m.state.units.size(); ++i) {
        BattleUnit& u = m.state.units[i];
        m.state.leaders.push_back(fieldLeader(7000 + int(i), u.side, 60));
        u.leaderIdx = int(m.state.leaders.size()) - 1;
        u.stat7 = u.stat8 = u.stat9 = 95;
        u.formation = 1;
        u.men = u.origMen = 3000;
    }
    if (tweak) tweak(m);
    auto s = std::make_unique<BattleScreen>(std::move(m), seed);
    s->enter(h.ctx);
    selectKeepingStat9(*s, [&] { s->handleEvent(h.ctx, UiEvent::key(UiKey::Enter)); });
    selectKeepingStat9(*s, [&] { REQUIRE(s->devSelectHex(attackerHex)); });
    return s;
}

// Every box until the order is answered or the report is reached: the notices' texts and, for a
// 0x67 box, its text after "Q:". Answers each 0x67 from `answers` in order.
std::vector<std::string> answerThrough(BattleScreen& s, Harness& h, std::vector<bool> answers) {
    std::vector<std::string> seen;
    size_t next = 0;
    for (int guard = 0; guard < 16; ++guard) {
        test::finishShell(s, h.ctx);
        test::finishWalks(s, h.ctx);
        if (const auto* q = BattleScreenTestApi::leaderQuestionModal(s)) {
            seen.push_back("Q:" + q->message());
            REQUIRE(next < answers.size());
            s.handleEvent(h.ctx, UiEvent::key(answers[next++] ? UiKey::Enter : UiKey::Escape));
        } else if (s.turnModalOpen()) {
            seen.push_back(BattleScreenTestApi::turnModalText(s));
            test::pressEnter(s, h.ctx);
        } else {
            break;
        }
    }
    CHECK(next == answers.size());
    return seen;
}

size_t countOf(const std::vector<std::string>& seen, const std::string& text) {
    return size_t(std::count(seen.begin(), seen.end(), text));
}
}  // namespace

TEST_CASE("#48: a human owner is asked 0x67 after the shot lands; the order waits on an untouched state",
          "[leader48]") {
    for (const bool yes : {true, false}) {
        CAPTURE(yes);
        Harness h(kWeaponTextIndirectHeavy);
        BattleScreen s(leaderTargetModel(60), 944);
        enterWithGunSelected(s, h);
        const BattleState before = s.model().state;
        const std::string streamBefore = BattleScreenTestApi::rngForTest(s).serializeState();
        const AttackResult held = s.devIssueAttack(h.ctx, 5, 9);
        CHECK_FALSE(held.ok);
        REQUIRE(s.awaitingLeaderQuestion());
        CHECK(s.model().state == before);  // the probe ran on a copy
        CHECK(BattleScreenTestApi::rngForTest(s).serializeState() == streamBefore);
        CHECK(BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow) == 0);  // no refusal cue
        REQUIRE(s.shellAnimating());  // 00490430 animates before the wrapper resolves
        CHECK_FALSE(BattleScreenTestApi::leaderQuestionModal(s));
        test::finishShell(s, h.ctx);
        const auto* modal = BattleScreenTestApi::leaderQuestionModal(s);
        REQUIRE(modal);
        CHECK(modal->message() == kLeaderReplacementQuestionText);  // string 18: the Union is not acting
        const auto seen = answerThrough(s, h, {yes});
        CHECK_FALSE(s.awaitingLeaderQuestion());
        const BattleState& st = s.model().state;
        CHECK(st.units[0].fired);
        const LeaderState& wounded = st.leaders[0];
        CHECK(wounded.health >= 41);
        CHECK(wounded.health <= 60);
        CHECK(wounded.woundedThisBattle);
        CHECK(wounded.outOfAction == yes);
        CHECK((st.units[1].leaderIdx != 0) == yes);
        CHECK(BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kArtyShellImpact) == 1);  // one shot
        REQUIRE_FALSE(seen.empty());
        for (size_t i = 0; i + 1 < seen.size(); ++i) CHECK(seen[i].find("general") == std::string::npos);
        CHECK(seen.back().find("Firepower") != std::string::npos);  // the report, last
    }
}

TEST_CASE("#48: the answered order resolves as the computer's Yes would; a computer owner is not asked",
          "[leader48]") {
    Harness h(kWeaponTextIndirectHeavy);
    BattleScreen human(leaderTargetModel(60), 944);
    enterWithGunSelected(human, h);
    human.devIssueAttack(h.ctx, 5, 9);
    REQUIRE(human.awaitingLeaderQuestion());
    test::finishShell(human, h.ctx);
    human.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));

    BattleScreen computer(leaderTargetModel(60, {false, true}), 944);
    enterWithGunSelected(computer, h);
    const AttackResult r = computer.devIssueAttack(h.ctx, 5, 9);
    REQUIRE(r.ok);
    CHECK_FALSE(computer.awaitingLeaderQuestion());
    REQUIRE(r.leaderCasualties.size() == 1);
    CHECK_FALSE(r.leaderCasualties[0].asked);
    CHECK(r.leaderCasualties[0].replaced);
    BattleState a = human.model().state, b = computer.model().state;
    a.aiControlled = b.aiControlled;
    CHECK(a == b);
    CHECK(BattleScreenTestApi::rngForTest(human).serializeState() ==
          BattleScreenTestApi::rngForTest(computer).serializeState());
    // 00477660 answers silently, and 41..60 has no notice of its own.
    const auto seen = answerThrough(computer, h, {});
    for (const auto& text : seen) CHECK(text.find("general") == std::string::npos);
}

TEST_CASE("#48: a forced band shows its 0x78 notice after the shot and before the report", "[leader48]") {
    Harness h(kWeaponTextIndirectHeavy);
    BattleScreen s(leaderTargetModel(99), 366);
    enterWithGunSelected(s, h);
    const AttackResult r = s.devIssueAttack(h.ctx, 5, 9);
    REQUIRE(r.ok);
    REQUIRE(r.leaderCasualties.size() == 1);
    REQUIRE(r.leaderCasualties[0].health >= 1);
    REQUIRE(r.leaderCasualties[0].health <= 40);
    CHECK(r.leadersReplaced == 1);
    CHECK(r.defenderLeadersKilled == 0);
    CHECK_FALSE(s.awaitingLeaderQuestion());
    const auto seen = answerThrough(s, h, {});
    REQUIRE(seen.size() >= 2);
    CHECK(seen[0] == kLeaderWoundedText);  // string 17
    CHECK(countOf(seen, kLeaderWoundedText) == 1);
    CHECK(s.model().state.leaders[0].outOfAction);
}

TEST_CASE("#48: an unanswered 0x78 leader notice closes itself after 30 s (4840c7..4840eb)", "[leader48]") {
    Harness h(kWeaponTextIndirectHeavy);
    BattleScreen s(leaderTargetModel(99), 366);
    enterWithGunSelected(s, h);
    REQUIRE(s.devIssueAttack(h.ctx, 5, 9).ok);
    test::finishShell(s, h.ctx);
    test::finishWalks(s, h.ctx);
    REQUIRE(s.turnModalOpen());
    REQUIRE(BattleScreenTestApi::turnModalText(s) == kLeaderWoundedText);
    s.update(h.ctx, 29.5);
    REQUIRE(s.turnModalOpen());
    CHECK(BattleScreenTestApi::turnModalText(s) == kLeaderWoundedText);
    s.update(h.ctx, 1.0);
    CHECK_FALSE((s.turnModalOpen() && BattleScreenTestApi::turnModalText(s) == kLeaderWoundedText));
}

TEST_CASE("#48: the computer's order waits for a human owner's answer", "[leader48]") {
    for (const bool yes : {true, false}) {
        CAPTURE(yes);
        Harness h(kWeaponTextIndirectHeavy);
        installDeployedGunTerrain(h);
        auto m = leaderTargetModel(60, {true, false});
        for (auto& u : m.state.units) {
            u.formation = 1;
            u.stat7 = u.stat8 = u.stat9 = u.stat10 = u.stat11 = 95;
        }
        BattleScreen s(std::move(m), 405);
        enterWithGunSelected(s, h);
        auto* driver = BattleScreenTestApi::aiDriverForTest(s);
        REQUIRE(driver);
        AiPlan plan;
        AiOrder attack;
        attack.action = AiAction::kAttack;
        attack.unitNum = 0;
        attack.targetHex = 509;
        attack.groupIndex = 0;
        AiOrder end;
        end.action = AiAction::kTerminator;
        plan.orders = {attack, end};
        driver->setPlanForTest(plan);
        REQUIRE(driver->tick(h.ctx));
        REQUIRE(s.awaitingLeaderQuestion());
        CHECK(driver->tick(h.ctx));  // waits: no further order
        CHECK(driver->ordersProcessedThisHalf() == 1);
        CHECK_FALSE(s.model().state.units[0].fired);
        test::finishShell(s, h.ctx);
        REQUIRE(s.leaderQuestionModalOpen());
        CHECK(s.attackQuestionModalOpen());
        CHECK(BattleScreenTestApi::leaderQuestionModal(s)->message() == kLeaderReplacementQuestionText);
        s.handleEvent(h.ctx, UiEvent::key(yes ? UiKey::Enter : UiKey::Escape));
        CHECK_FALSE(s.awaitingAttackQuestion());
        const BattleState& st = s.model().state;
        CHECK(st.units[0].fired);
        CHECK(st.leaders[0].outOfAction == yes);
        CHECK((st.units[1].leaderIdx != 0) == yes);
    }
}

TEST_CASE("#48: a melee shows the volley's earlier 0x78 notice before the question, once", "[leader48]") {
    Harness h(kWeaponTextIndirectHeavy);
    auto screen = meleeLeaderScreen(h, 2112);
    BattleScreen& s = *screen;
    s.devIssueAttack(h.ctx, 5, 9);
    REQUIRE(s.awaitingLeaderQuestion());
    const auto seen = answerThrough(s, h, {false});
    REQUIRE(seen.size() >= 3);
    CHECK(seen[0] == kLeaderWoundedActingText);  // string 16: the Confederate attacker's leader, 1..40
    CHECK(seen[1] == std::string("Q:") + kLeaderReplacementQuestionText);
    CHECK(countOf(seen, kLeaderWoundedActingText) == 1);
    const BattleState& st = s.model().state;
    CHECK(st.units[1].leaderIdx == 0);  // No: the Union leader keeps the command
    CHECK(st.units[2].leaderIdx != 1);  // the attacker's leader was replaced
}

TEST_CASE("#48: one attack can ask twice; each answer resolves again from the held order", "[leader48]") {
    Harness h(kWeaponTextIndirectHeavy);
    auto screen = meleeLeaderScreen(h, 9402);
    BattleScreen& s = *screen;
    s.devIssueAttack(h.ctx, 5, 9);
    REQUIRE(s.awaitingLeaderQuestion());
    const auto seen = answerThrough(s, h, {true, false});
    size_t questions = 0;
    for (const auto& text : seen) questions += text.rfind("Q:", 0) == 0;
    CHECK(questions == 2);
    // The attacker's own leader is asked with string 19, the defender's with 18.
    CHECK(countOf(seen, std::string("Q:") + kLeaderReplacementQuestionText) == 1);
    CHECK(countOf(seen, std::string("Q:") + kLeaderReplacementQuestionActingText) == 1);
    CHECK_FALSE(s.awaitingLeaderQuestion());
    const BattleState& st = s.model().state;
    // Union leader 0 on state id 1, Confederate leader 1 on state id 2: one Yes, one No.
    const int kept = (st.units[1].leaderIdx == 0) + (st.units[2].leaderIdx == 1);
    CHECK(kept == 1);
    for (const int L : {0, 1}) CHECK(st.leaders[size_t(L)].woundedThisBattle);
    CHECK(seen.back().find("Firepower") != std::string::npos);  // the report, last
}

TEST_CASE("#48: a held melee plays its Attack voice before the first box, once (0048aba0: the voice, then CR 2)",
          "[leader48]") {
    using T = BattleScreenTestApi;
    SECTION("two questions: one voice, before the first") {
        Harness h(kWeaponTextIndirectHeavy);
        auto screen = meleeLeaderScreen(h, 9402);
        BattleScreen& s = *screen;
        s.devIssueAttack(h.ctx, 5, 9);
        REQUIRE(s.awaitingLeaderQuestion());
        test::finishWalks(s, h.ctx);
        REQUIRE(s.leaderQuestionModalOpen());
        CHECK(T::devUnitVoiceCount(s, SoundFxAction::kAttack) == 1);
        answerThrough(s, h, {true, false});
        CHECK_FALSE(s.awaitingLeaderQuestion());
        CHECK(T::devUnitVoiceCount(s, SoundFxAction::kAttack) == 1);
    }
    SECTION("the voice comes before the volley's earlier 0x78 notice") {
        Harness h(kWeaponTextIndirectHeavy);
        auto screen = meleeLeaderScreen(h, 2112);
        BattleScreen& s = *screen;
        s.devIssueAttack(h.ctx, 5, 9);
        test::finishWalks(s, h.ctx);
        REQUIRE(s.turnModalOpen());
        REQUIRE(T::turnModalText(s) == kLeaderWoundedActingText);
        CHECK(T::devUnitVoiceCount(s, SoundFxAction::kAttack) == 1);
    }
    SECTION("a dropped held order leaves the next attack its own voice") {
        Harness h(kWeaponTextIndirectHeavy);
        auto screen = meleeLeaderScreen(h, 9402);
        BattleScreen& s = *screen;
        s.devIssueAttack(h.ctx, 5, 9);
        test::finishWalks(s, h.ctx);
        REQUIRE(s.leaderQuestionModalOpen());
        T::modelForTest(s).state.units[1].men -= 1;  // the target changed: the order is dropped
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        REQUIRE_FALSE(s.awaitingLeaderQuestion());
        REQUIRE_FALSE(s.model().state.units[2].fired);
        while (s.turnModalOpen()) test::pressEnter(s, h.ctx);
        s.devIssueAttack(h.ctx, 5, 9);
        test::finishWalks(s, h.ctx);
        CHECK(T::devUnitVoiceCount(s, SoundFxAction::kAttack) == 2);
    }
}

TEST_CASE("#48: a changed state drops the held order unspent", "[leader48]") {
    Harness h(kWeaponTextIndirectHeavy);
    BattleScreen s(leaderTargetModel(60), 944);
    enterWithGunSelected(s, h);
    s.devIssueAttack(h.ctx, 5, 9);
    test::finishShell(s, h.ctx);
    REQUIRE(s.leaderQuestionModalOpen());
    auto& state = BattleScreenTestApi::modelForTest(s).state;
    state.moveUnit(1, 508);
    const auto before = state.units;
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    CHECK_FALSE(s.awaitingLeaderQuestion());
    CHECK(state.units == before);
}

TEST_CASE("#48: an approach walks first; the held order blocks input until its question opens", "[leader48]") {
    Harness h(kWeaponTextIndirectHeavy);
    auto screen = meleeLeaderScreen(h, 12, 507);  // the Confederate infantry steps to 508 first
    BattleScreen& s = *screen;
    s.devIssueAttack(h.ctx, 5, 9);
    REQUIRE(s.awaitingLeaderQuestion());
    REQUIRE(s.moveAnimating());
    CHECK_FALSE(s.leaderQuestionModalOpen());
    s.handleEvent(h.ctx, UiEvent::ctrl('T'));  // End Turn mid-walk: swallowed
    CHECK_FALSE(s.resupplyModalOpen());
    CHECK(s.model().state.currentSide == 0);
    test::finishWalks(s, h.ctx);
    while (s.turnModalOpen()) test::pressEnter(s, h.ctx);  // any earlier 0x78 notice of the volley
    REQUIRE(s.leaderQuestionModalOpen());
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));
    CHECK_FALSE(s.awaitingLeaderQuestion());
    CHECK(s.model().state.units[2].fired);
}

TEST_CASE("#48: the leaderkilled clip keys on the wound roll's hit: a 0x67 No and a 61..99 wound keep it",
          "[leader48]") {
    using T = BattleScreenTestApi;
    Harness h(kWeaponTextIndirectHeavy);
    SECTION("a No: nobody is replaced, the defender's clip is still queued") {
        BattleScreen s(leaderTargetModel(60), 944);
        enterWithGunSelected(s, h);
        s.devIssueAttack(h.ctx, 5, 9);
        REQUIRE(s.awaitingLeaderQuestion());
        const AttackResult r = T::input(s).resolveLeaderQuestion(false);
        REQUIRE(r.ok);
        CHECK(r.leadersReplaced == 0);
        CHECK(r.defenderLeaderHit);
        CHECK_FALSE(r.attackerLeaderHit);
        const CombatPresentationInput in = T::combatPresentationInputForTest(s, h.ctx, r);
        CHECK(in.defenderLeaderKilled);
        CHECK_FALSE(in.attackerLeaderKilled);
    }
    SECTION("a hit that leaves 61..99: no band, no box, the clip") {
        BattleScreen s(leaderTargetModel(99), 76);
        enterWithGunSelected(s, h);
        const AttackResult r = s.devIssueAttack(h.ctx, 5, 9);
        REQUIRE(r.ok);
        REQUIRE(r.leadersCasualty == 1);
        REQUIRE(r.leaderCasualties.empty());  // health still above 60
        REQUIRE(s.model().state.leaders[0].health > 60);
        CHECK(r.defenderLeaderHit);
        CHECK(r.leadersReplaced == 0);
        CHECK(T::combatPresentationInputForTest(s, h.ctx, r).defenderLeaderKilled);
    }
    SECTION("no hit, no clip") {
        BattleScreen s(leaderTargetModel(99), 1);
        enterWithGunSelected(s, h);
        const AttackResult r = s.devIssueAttack(h.ctx, 5, 9);
        REQUIRE(r.ok);
        REQUIRE(r.leadersCasualty == 0);
        CHECK_FALSE(T::combatPresentationInputForTest(s, h.ctx, r).defenderLeaderKilled);
    }
}

// Hotseat duel (the [human11] setup): the Union target is a gun of the same weapon; both leaders at 60.
BattleModel duelLeaderModel() {
    auto m = leaderTargetModel(60);
    m.state.units[1].weaponIdx = m.state.units[0].weaponIdx;
    for (auto& u : m.state.units) {
        u.formation = 1;
        u.stat7 = u.stat8 = u.stat9 = u.stat10 = u.stat11 = 95;
    }
    m.state.leaders.push_back(fieldLeader(7002, 0, 60));
    m.state.units[0].leaderIdx = int(m.state.leaders.size()) - 1;
    return m;
}

TEST_CASE("#48: after a counter-battery Yes the gun's answer plays before the 0x67 question, once",
          "[leader48]") {
    for (const bool yes : {true, false}) {
        CAPTURE(yes);
        Harness h(kWeaponTextIndirectHeavy);
        BattleScreen s(duelLeaderModel(), 775);
        enterWithGunSelected(s, h);
        s.devIssueAttack(h.ctx, 5, 9);
        test::finishShell(s, h.ctx);
        REQUIRE(BattleScreenTestApi::artilleryQuestionModal(s));
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));  // stay: the duel is offered
        REQUIRE(BattleScreenTestApi::artilleryQuestionModal(s));
        REQUIRE(BattleScreenTestApi::artilleryQuestionModal(s)->message() == kCounterBatteryText);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        REQUIRE(s.awaitingLeaderQuestion());
        // The attacking gun's own leader, wounded by the answering gun (48f078).
        REQUIRE(BattleScreenTestApi::input(s).pendingLeaderQuestion()->question().side == 0);
        CHECK_FALSE(BattleScreenTestApi::leaderQuestionModal(s));
        REQUIRE(s.shellAnimating());  // 490e57..4911c7 run before the wrapper asks
        test::finishShell(s, h.ctx);
        REQUIRE(BattleScreenTestApi::leaderQuestionModal(s));
        CHECK(BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kArtyShellImpact) == 2);
        const auto seen = answerThrough(s, h, {yes});
        CHECK_FALSE(s.awaitingLeaderQuestion());
        CHECK(BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kArtyShellImpact) == 2);  // not replayed
        REQUIRE_FALSE(seen.empty());
        CHECK(seen.back().find("Firepower") != std::string::npos);
        CHECK(s.model().state.units[0].fired);
    }
}

TEST_CASE("#48: an approach onto an exit hex offers the exit first; the held question follows", "[leader48]") {
    using T = BattleScreenTestApi;
    for (const bool exitYes : {true, false}) {
        CAPTURE(exitYes);
        Harness h(kWeaponTextIndirectHeavy);
        auto screen = meleeLeaderScreen(h, 12, 507, [](BattleModel& m) {
            hexAt(m.set.map, 508)->list18 = {1, 0};  // Confederate exit hex
            m.state.setVpPair(508, {45, 0});
        });
        BattleScreen& s = *screen;
        auto& state = T::modelForTest(s).state;
        s.devIssueAttack(h.ctx, 5, 9);
        REQUIRE(s.awaitingLeaderQuestion());
        test::finishWalks(s, h.ctx);
        REQUIRE(T::boardExitModalOpen(s));  // the offer comes first, as for a resolved attack
        CHECK_FALSE(s.leaderQuestionModalOpen());
        s.handleEvent(h.ctx, UiEvent::key(exitYes ? UiKey::Enter : UiKey::Escape));
        CHECK(static_cast<bool>(T::input(s).pendingBoardExit()) == exitYes);  // No drops the offer
        while (s.turnModalOpen()) test::pressEnter(s, h.ctx);  // any earlier 0x78 notice of the volley
        REQUIRE(s.leaderQuestionModalOpen());
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        CHECK_FALSE(s.awaitingLeaderQuestion());
        CHECK(state.units[2].fired);
        REQUIRE(s.turnModalOpen());
        CHECK(state.units[2].outcomeCode != kOutcomeExited);  // the exit waits behind the report
        const auto seen = answerThrough(s, h, {});
        REQUIRE_FALSE(seen.empty());
        CHECK_FALSE(s.turnModalOpen());
        CHECK((state.units[2].outcomeCode == kOutcomeExited) == exitYes);
    }
}

// #457: 00475450, the move-time 0x67 (string 46), before a human's move click submits.
namespace {
// The gun on 505, Union infantry (state id 1) on 509, Confederate infantry on each of `confedHexes`
// (state ids 2, ...). Every infantry unit has its own leader, at 95 stats, with the first
// Confederate's at `health`; the screen selects that unit with rows 5..9 in view.
std::unique_ptr<BattleScreen> movingLeaderScreen(Harness& h, int health, std::array<bool, 2> ai = {false, true},
                                                 std::vector<int> confedHexes = {507}) {
    auto m = makeArtilleryModel(505, false, {509}, confedHexes);
    for (size_t i = 1; i < m.state.units.size(); ++i) {
        BattleUnit& u = m.state.units[i];
        m.state.leaders.push_back(fieldLeader(7000 + int(i), u.side, i == 2 ? health : 99));
        u.leaderIdx = int(m.state.leaders.size()) - 1;
        u.stat7 = u.stat8 = u.stat9 = 95;
    }
    m.state.aiControlled = ai;
    auto s = std::make_unique<BattleScreen>(std::move(m), 7);
    s->enter(h.ctx);
    selectKeepingStat9(*s, [&] { s->handleEvent(h.ctx, UiEvent::key(UiKey::Enter)); });
    selectKeepingStat9(*s, [&] { REQUIRE(s->devSelectHex(confedHexes.front())); });
    s->devCamera()->scrollTo(0, 4);
    return s;
}

void clickHex(BattleScreen& s, Harness& h, int hexId) {
    s.handleEvent(h.ctx, test::leftClickHex(*s.camera(), hexId / 100, hexId % 100));
}
}  // namespace

TEST_CASE("#457: a move click under 61 asks 0x67 first; Yes replaces the leader and moves, No cancels",
          "[leader457]") {
    using T = BattleScreenTestApi;
    for (const bool yes : {true, false}) {
        CAPTURE(yes);
        Harness h(kWeaponTextIndirectHeavy);
        auto screen = movingLeaderScreen(h, 60);
        BattleScreen& s = *screen;
        auto& state = T::modelForTest(s).state;
        REQUIRE(s.devMoveRangePtr()->count(506) == 1);
        const BattleState before = state;
        const std::string streamBefore = T::rngForTest(s).serializeState();
        const int noSir = T::devRowPlayCount(s, kSoundFxNoSirRow);
        clickHex(s, h, 506);
        const auto* modal = T::leaderQuestionModal(s);
        REQUIRE(modal);
        CHECK(modal->message() == kWoundedLeaderMoveQuestionText);
        CHECK(modal->leftLabel() == "No");
        CHECK(modal->rightLabel() == "Yes");
        CHECK(state == before);  // nothing replaced or moved before the answer
        CHECK(T::rngForTest(s).serializeState() == streamBefore);
        s.handleEvent(h.ctx, UiEvent::key(yes ? UiKey::Enter : UiKey::Escape));
        CHECK_FALSE(T::input(s).pendingMoveLeaderQuestion());
        test::finishWalks(s, h.ctx);
        const BattleUnit& unit = state.units[2];
        const LeaderState& wounded = state.leaders[1];
        CHECK(unit.hexId == (yes ? 506 : 507));
        CHECK((unit.leaderIdx != 1) == yes);  // 00462e60(-1, unit) on Yes
        CHECK_FALSE(wounded.outOfAction);      // 00475450 writes neither +0x90
        CHECK_FALSE(wounded.woundedThisBattle);  // nor +0x94
        CHECK(T::devRowPlayCount(s, kSoundFxNoSirRow) == noSir);  // No submits nothing: no No_sir
        CHECK_FALSE(s.leaderQuestionModalOpen());
        if (!yes) CHECK(state == before);
    }
}

TEST_CASE("#457: undoing the move and an earlier formation toggle keeps the Yes's replacement leader",
          "[leader457]") {
    using T = BattleScreenTestApi;
    Harness h(kWeaponTextIndirectHeavy);
    auto screen = movingLeaderScreen(h, 60);
    BattleScreen& s = *screen;
    auto& state = T::modelForTest(s).state;
    state.units[2].mp = 40;  // room for the toggle and the move
    const int formation = state.units[2].formation;
    REQUIRE(test::pressHudButton(s, h.ctx, BattleHud::kFormationButtonIndex));
    REQUIRE(state.units[2].formation != formation);
    clickHex(s, h, 506);
    REQUIRE(s.leaderQuestionModalOpen());
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    test::finishWalks(s, h.ctx);
    REQUIRE(state.units[2].hexId == 506);
    const int replacement = state.units[2].leaderIdx;
    REQUIRE(replacement != 1);
    REQUIRE(test::pressHudButton(s, h.ctx, BattleHud::kUndoButtonIndex));
    REQUIRE(test::pressHudButton(s, h.ctx, BattleHud::kUndoButtonIndex));
    CHECK(state.units[2].hexId == 507);
    CHECK(state.units[2].formation == formation);
    CHECK(state.units[2].leaderIdx == replacement);  // 00462e60's write is not part of either order
}

TEST_CASE("#457: an unseen enemy's hex (unspotted kind 2, 416aa5..416aec) asks first; Yes moves, No goes to "
          "416b7a's attack",
          "[leader457]") {
    using T = BattleScreenTestApi;
    for (const bool yes : {true, false}) {
        CAPTURE(yes);
        Harness h(kWeaponTextIndirectHeavy);
        auto screen = movingLeaderScreen(h, 60);  // direct-fire infantry on 507, the Union on 509
        BattleScreen& s = *screen;
        auto& state = T::modelForTest(s).state;
        state.fogOfWar = true;
        state.units[1].spotted = false;
        REQUIRE_FALSE(state.unitVisible(1));
        clickHex(s, h, 509);
        const auto* modal = T::leaderQuestionModal(s);
        REQUIRE(modal);
        CHECK(modal->message() == kWoundedLeaderMoveQuestionText);
        CHECK(state.units[2].hexId == 507);
        s.handleEvent(h.ctx, UiEvent::key(yes ? UiKey::Enter : UiKey::Escape));
        test::finishWalks(s, h.ctx);
        const BattleUnit& unit = state.units[2];
        CHECK((unit.leaderIdx != 1) == yes);
        // Yes: 0045bd70 moves (toward the hidden unit, onto 508), so 416b7a is not reached.
        // No: 416af8 jumps to 416b72; an unspotted kind 2 attacks for any weapon (416baa je 416be5).
        CHECK(unit.fired == !yes);
        if (yes) CHECK(unit.hexId == 508);
    }
}

TEST_CASE("#457: health 61 moves without the question; 60 asks (4754b1: cmp +0x78, 0x3d; jge)", "[leader457]") {
    for (const int health : {61, 99}) {
        CAPTURE(health);
        Harness h(kWeaponTextIndirectHeavy);
        auto screen = movingLeaderScreen(h, health);
        BattleScreen& s = *screen;
        clickHex(s, h, 506);
        CHECK_FALSE(s.leaderQuestionModalOpen());
        test::finishWalks(s, h.ctx);
        CHECK(s.model().state.units[2].hexId == 506);
        CHECK(s.model().state.units[2].leaderIdx == 1);
    }
}

TEST_CASE("#457: a move onto a friendly hex (kind 1, 416a3f) asks too; an inert friendly click does not",
          "[leader457]") {
    using T = BattleScreenTestApi;
    for (const bool yes : {true, false}) {
        CAPTURE(yes);
        Harness h(kWeaponTextIndirectHeavy);
        auto screen = movingLeaderScreen(h, 45);
        BattleScreen& s = *screen;
        REQUIRE(s.devMoveRangePtr()->count(505) == 1);  // a legal stack with the gun
        clickHex(s, h, 505);
        REQUIRE(s.leaderQuestionModalOpen());
        s.handleEvent(h.ctx, UiEvent::key(yes ? UiKey::Enter : UiKey::Escape));
        test::finishWalks(s, h.ctx);
        CHECK(s.model().state.units[2].hexId == (yes ? 505 : 507));
        CHECK((s.model().state.units[2].leaderIdx != 1) == yes);
        CHECK_FALSE(T::indirectFireModalOpen(s));  // kind 1 never reaches an attack (416bac)
        CHECK_FALSE(s.turnModalOpen());
    }
    Harness h(kWeaponTextIndirectHeavy);
    auto screen = movingLeaderScreen(h, 45);
    BattleScreen& s = *screen;
    clickHex(s, h, 507);  // the unit's own hex toggles the panel rows (41695a..4169c1)
    CHECK_FALSE(s.leaderQuestionModalOpen());

    // A full stack (the gun and an infantry unit on 505): 0045cd40 refuses it, silently, before
    // 00475450 (416a2c je 416b7a).
    auto full = movingLeaderScreen(h, 45, {false, true}, {507, 505});
    clickHex(*full, h, 505);
    CHECK_FALSE(full->leaderQuestionModalOpen());
    CHECK_FALSE(full->turnModalOpen());
}

TEST_CASE("#457: No on a deployed indirect gun's empty-hex click falls through to 416b7a's attack", "[leader457]") {
    using T = BattleScreenTestApi;
    for (const bool yes : {true, false}) {
        CAPTURE(yes);
        Harness h(kWeaponTextIndirect);
        auto m = makeArtilleryModel(506, false);
        m.state.leaders.push_back(fieldLeader(7000, 0, 50));
        m.state.units[0].leaderIdx = 0;
        BattleScreen s(std::move(m));
        enterWithGunSelected(s, h);
        REQUIRE(s.devMoveRangePtr()->count(508) == 0);
        clickHex(s, h, 508);
        REQUIRE(s.leaderQuestionModalOpen());
        CHECK_FALSE(T::indirectFireModalOpen(s));
        s.handleEvent(h.ctx, UiEvent::key(yes ? UiKey::Enter : UiKey::Escape));
        // Yes: the move fails silently (esi cleared) and falls through; No: 416af8 jumps there at once.
        CHECK(T::indirectFireModalOpen(s));
        CHECK((s.model().state.units[0].leaderIdx != 0) == yes);
    }
}

TEST_CASE("#460: the block reads an attached org's commander (44af19..44af54); Yes replaces him, so the next "
          "click moves, and undo keeps him",
          "[leader457][fix460]") {
    using T = BattleScreenTestApi;
    Harness h(kWeaponTextIndirectHeavy);
    auto screen = movingLeaderScreen(h, 99);
    BattleScreen& s = *screen;
    auto& state = T::modelForTest(s).state;
    BattleUnit& unit = state.units[2];
    REQUIRE(validOrg(state, unit.orgIdx));
    // Attach some other org whose commander is wounded.
    int other = -1;
    for (size_t o = 0; o < state.orgs.size() && other < 0; ++o)
        if (int(o) != unit.orgIdx) other = int(o);
    REQUIRE(other >= 0);
    state.leaders.push_back(fieldLeader(7100, 0, 55));
    const int wounded = int(state.leaders.size()) - 1;
    state.orgs[size_t(other)].commanderIdx = wounded;
    unit.attachedOrgIdx = other;
    const int colonel = unit.leaderIdx;
    const int ownCommander = state.orgs[size_t(unit.orgIdx)].commanderIdx;
    REQUIRE(moveLeaderQuestionDue(state, 2));
    clickHex(s, h, 506);
    REQUIRE(s.leaderQuestionModalOpen());
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    test::finishWalks(s, h.ctx);
    REQUIRE(unit.hexId == 506);
    const int replacement = state.orgs[size_t(other)].commanderIdx;
    CHECK(replacement != wounded);  // DEVIATION (#460): the commander asked about is replaced
    CHECK(state.leaders[size_t(replacement)].health >= 61);
    CHECK(unit.leaderIdx == colonel);  // the unit's own colonel is unchanged
    CHECK(state.orgs[size_t(unit.orgIdx)].commanderIdx == ownCommander);
    CHECK_FALSE(moveLeaderQuestionDue(state, 2));
    REQUIRE(test::pressHudButton(s, h.ctx, BattleHud::kUndoButtonIndex));
    REQUIRE(unit.hexId == 507);
    CHECK(state.orgs[size_t(other)].commanderIdx == replacement);  // 00462e60's write is not part of the order
    clickHex(s, h, 506);
    CHECK_FALSE(s.leaderQuestionModalOpen());  // no repeat: the move goes ahead
    test::finishWalks(s, h.ctx);
    CHECK(unit.hexId == 506);
}

TEST_CASE("#457: hotseat asks the Union player on his own half", "[leader457]") {
    Harness h(kWeaponTextIndirectHeavy);
    auto m = makeArtilleryModel(505, false, {509}, {507});
    for (size_t i = 1; i < m.state.units.size(); ++i) {
        BattleUnit& u = m.state.units[i];
        m.state.leaders.push_back(fieldLeader(7000 + int(i), u.side, i == 1 ? 50 : 99));
        u.leaderIdx = int(m.state.leaders.size()) - 1;
        u.stat7 = u.stat8 = u.stat9 = 95;
    }
    m.state.aiControlled = {false, false};
    BattleScreen s(std::move(m), 7);
    s.enter(h.ctx);
    test::humanNoopHalf(s, h.ctx);
    REQUIRE(s.model().state.currentSide == 1);
    while (s.turnModalOpen()) test::pressEnter(s, h.ctx);
    selectKeepingStat9(s, [&] { REQUIRE(s.devSelectHex(509)); });
    s.devCamera()->scrollTo(0, 4);
    REQUIRE(s.devMoveRangePtr()->count(508) == 1);
    clickHex(s, h, 508);
    REQUIRE(s.leaderQuestionModalOpen());
    CHECK(BattleScreenTestApi::leaderQuestionModal(s)->message() == kWoundedLeaderMoveQuestionText);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    test::finishWalks(s, h.ctx);
    CHECK(s.model().state.units[1].hexId == 508);
    CHECK(s.model().state.units[1].leaderIdx != 0);
}

TEST_CASE("#457: a computer move never asks (only map clicks reach 00475450)", "[leader457]") {
    Harness h(kWeaponTextIndirectHeavy);
    auto screen = movingLeaderScreen(h, 50, {true, false});
    BattleScreen& s = *screen;
    auto* driver = BattleScreenTestApi::aiDriverForTest(s);
    REQUIRE(driver);
    AiPlan plan;
    AiOrder move;
    move.action = AiAction::kMoveToScoredHex;
    move.unitNum = 2;
    move.targetHex = 506;
    move.groupIndex = 0;
    AiOrder end;
    end.action = AiAction::kTerminator;
    plan.orders = {move, end};
    driver->setPlanForTest(plan);
    driver->tick(h.ctx);
    CHECK_FALSE(BattleScreenTestApi::input(s).pendingMoveLeaderQuestion());
    CHECK_FALSE(s.leaderQuestionModalOpen());
    test::finishWalks(s, h.ctx);
    CHECK(s.model().state.units[2].hexId == 506);
    CHECK(s.model().state.units[2].leaderIdx == 1);  // not replaced
    // A map click on the computer's half is refused before 00475450.
    clickHex(s, h, 505);
    CHECK_FALSE(s.leaderQuestionModalOpen());
}

TEST_CASE("#457: Yes submits the move through 0045bd70, so a refused order still offers withdrawal",
          "[leader457]") {
    using T = BattleScreenTestApi;
    Harness h(kWeaponTextIndirectHeavy);
    auto screen = movingLeaderScreen(h, 50);
    BattleScreen& s = *screen;
    T::modelForTest(s).state.units[2].stat7 = 20;  // 004651c0 refuses the move (orders.md 0x74)
    clickHex(s, h, 506);
    REQUIRE(s.leaderQuestionModalOpen());
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    CHECK(T::withdrawalModal(s));
    CHECK(s.model().state.units[2].hexId == 507);
    CHECK(s.model().state.units[2].leaderIdx != 1);  // the replacement came first (4754e4)
}

TEST_CASE("#457: No on a friendly hex never reaches the attack, even for a deployed indirect gun (416bac)",
          "[leader457]") {
    using T = BattleScreenTestApi;
    Harness h(kWeaponTextIndirect);
    installDeployedGunTerrain(h);
    auto m = makeArtilleryModel(506, false, {509}, {507});
    m.state.leaders.push_back(fieldLeader(7000, 0, 50));
    m.state.units[0].leaderIdx = 0;
    BattleScreen s(std::move(m));
    enterWithGunSelected(s, h);
    REQUIRE(s.devMoveRangePtr()->count(507) == 1);
    clickHex(s, h, 507);
    REQUIRE(s.leaderQuestionModalOpen());
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));
    CHECK_FALSE(T::indirectFireModalOpen(s));
    CHECK_FALSE(s.turnModalOpen());
    CHECK(s.model().state.units[0].hexId == 505);
}

TEST_CASE("#457: 00475450 runs before 0045bd70: the question comes before a routed unit's NOTICE 167",
          "[leader457]") {
    using T = BattleScreenTestApi;
    for (const bool yes : {true, false}) {
        CAPTURE(yes);
        Harness h(kWeaponTextIndirectHeavy);
        auto screen = movingLeaderScreen(h, 50);
        BattleScreen& s = *screen;
        T::modelForTest(s).state.units[2].outcomeCode = kOutcomeRouted;
        clickHex(s, h, 506);
        REQUIRE(s.leaderQuestionModalOpen());
        CHECK_FALSE(s.turnModalOpen());
        s.handleEvent(h.ctx, UiEvent::key(yes ? UiKey::Enter : UiKey::Escape));
        CHECK(s.turnModalOpen() == yes);  // Yes reaches 0045bd70's routed refusal; No never calls it
        if (yes) {
            CHECK(T::turnModalTitle(s) == kNoticeTitleText);
            CHECK(T::turnModalText(s) == kRoutedMoveRefusal);
        }
        CHECK(s.model().state.units[2].hexId == 507);
        CHECK((s.model().state.units[2].leaderIdx != 1) == yes);
    }
}

TEST_CASE("#457: kind 1 asks once 0045cd40 admits the hex, before 0045bd70 checks the path", "[leader457]") {
    using T = BattleScreenTestApi;
    for (const bool yes : {true, false}) {
        CAPTURE(yes);
        Harness h(kWeaponTextIndirectHeavy);
        auto screen = movingLeaderScreen(h, 50);
        BattleScreen& s = *screen;
        T::modelForTest(s).state.units[2].mp = 1;  // the gun's hex (cost 2) is out of reach
        const int noSir = T::devRowPlayCount(s, kSoundFxNoSirRow);
        clickHex(s, h, 505);
        REQUIRE(s.leaderQuestionModalOpen());
        s.handleEvent(h.ctx, UiEvent::key(yes ? UiKey::Enter : UiKey::Escape));
        CHECK(s.model().state.units[2].hexId == 507);
        CHECK(T::devRowPlayCount(s, kSoundFxNoSirRow) == noSir + (yes ? 1 : 0));  // 0045bd70's No_sir on Yes
        CHECK((s.model().state.units[2].leaderIdx != 1) == yes);
    }
}
