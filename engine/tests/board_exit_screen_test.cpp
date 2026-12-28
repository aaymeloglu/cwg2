#include <catch2/catch_test_macros.hpp>

#include <string>

#include "artillery_screen_fixture.h"
#include "battle_screen_test_util.h"
#include "rules/battle_state.h"
#include "rules/board_exit.h"
#include "rules/presentation.h"
#include "shell/screens/battle_screen.h"
#include "shell/screens/battle_screen_test_api.h"
#include "shell_test_util.h"

// #76: modal 0x76 on the move path (BattleScreen::openBoardExitModal) and its answers.
// re/export/stage38-evidence/pins-vp.md §6.1-§6.3.

using namespace cwg2;
using cwg2::test::countIndex;
using cwg2::test::Harness;
using cwg2::test::installMenuFont;
using cwg2::test::leftClickHex;
using cwg2::test::makeSet;

namespace {

// makeSet()'s two corps (Confederate unit at 505, Union at 1010), with hex 506 the Confederate exit
// (field 18 {1, 0}, list8 {40, 0}) and 1011 the Union's ({0, 1}, {0, 30}). `secondConfed` adds a
// Confederate unit at 808, so an exit does not empty the side.
BattleModel makeExitModel(bool secondConfed, int firstPlayer = 0) {
    ScenarioSet set = makeSet();
    if (secondConfed) {
        std::vector<UnitRecord> units = set.roster.units;
        UnitRecord other = units[0];
        other.id = 3;
        other.hexId = 808;
        units.push_back(other);
        set.roster = cwg2::test::resolveTestRoster(units, set.roster.orgs);
    }
    set.info.firstPlayer = firstPlayer;
    MapHex& confedExit = set.map.hexes[size_t(5 * 30 + 6)];
    confedExit.list8 = {40, 0};
    confedExit.list18 = {1, 0};
    MapHex& unionExit = set.map.hexes[size_t(10 * 30 + 11)];
    unionExit.list8 = {0, 30};
    unionExit.list18 = {0, 1};
    return cwg2::test::buildFixtureModel(std::move(set));
}

// Entered, the opening modal dismissed, the unit on `hex` selected.
void enterAndSelect(BattleScreen& s, Harness& h, int hex) {
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(s.devSelectHex(hex));
}

int movementVoices(const BattleScreen& s) {
    return BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kMovement);
}

}  // namespace

TEST_CASE("#76 a human move onto the side's VP supply hex asks modal 0x76 with the live value", "[stage38-c]") {
    Harness h;
    BattleScreen s(makeExitModel(/*secondConfed=*/true));
    enterAndSelect(s, h, 505);
    BattleScreenTestApi::modelForTest(s).state.setVpPair(506, {45, 0});  // the live value, not .MHX field 8
    const int voices = movementVoices(s);
    REQUIRE(s.devIssueMove(5, 6).ok);
    REQUIRE(s.moveAnimating());
    CHECK_FALSE(BattleScreenTestApi::boardExitModalOpen(s));
    s.update(h.ctx, 10.0);
    REQUIRE(BattleScreenTestApi::boardExitModalOpen(s));
    const ConfirmModal* modal = BattleScreenTestApi::boardExitModal(s);
    CHECK(modal->message() == "Do you wish to exit the board for 45 victory points?");
    CHECK(modal->leftLabel() == "No");
    CHECK(modal->rightLabel() == "Yes");
    // #262: the walk voice starts with the walk (45c3f3) and stops before the question (45c9ed).
    CHECK(movementVoices(s) == voices + 1);
    CHECK(s.model().state.units[0].hexId == 506);
}

TEST_CASE("#76 No keeps the unit and its undoable move, and plays no voice", "[stage38-c]") {
    Harness h;
    BattleScreen s(makeExitModel(true));
    enterAndSelect(s, h, 505);
    BattleScreenTestApi::modelForTest(s).state.vpOwner[506] = 0;  // already held: no 'N' sync
    const int voices = movementVoices(s);
    REQUIRE(s.devIssueMove(5, 6).ok);
    REQUIRE(s.moveAnimating());
    CHECK_FALSE(BattleScreenTestApi::boardExitModalOpen(s));
    s.update(h.ctx, 10.0);
    REQUIRE(BattleScreenTestApi::boardExitModalOpen(s));
    const BattleState moved = s.model().state;
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));  // No (7)
    CHECK_FALSE(BattleScreenTestApi::boardExitModalOpen(s));
    CHECK(s.model().state == moved);
    CHECK_FALSE(s.undoEmpty());
    // #262: the move's walk voice only. No (45ca62) runs the loop to its end and 45ca90's 4b0850(unit, 0),
    // a stop of the dead 0x3e9.. ids (av.md): nothing sounds after the answer.
    CHECK(movementVoices(s) == voices + 1);
}

TEST_CASE("#76 Yes exits the unit: VP added, off the board, no undo, the next unit selected", "[stage38-c]") {
    Harness h;
    BattleScreen s(makeExitModel(true));
    enterAndSelect(s, h, 505);
    BattleScreenTestApi::modelForTest(s).state.vpOwner[506] = 0;  // already held: no 'N' sync
    const int voices = movementVoices(s);
    const int stops = BattleScreenTestApi::devWalkVoiceStopCount(s);
    const std::array<int, 2> vp = s.model().state.vpAccrued;
    REQUIRE(s.devIssueMove(5, 6).ok);
    REQUIRE(s.moveAnimating());
    CHECK_FALSE(BattleScreenTestApi::boardExitModalOpen(s));
    s.update(h.ctx, 10.0);
    REQUIRE(BattleScreenTestApi::boardExitModalOpen(s));
    REQUIRE_FALSE(s.undoEmpty());
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // Yes (6)
    CHECK_FALSE(BattleScreenTestApi::boardExitModalOpen(s));
    const BattleState& st = s.model().state;
    CHECK(st.units[0].outcomeCode == kOutcomeExited);
    CHECK(st.units[0].men == 0);
    CHECK(st.unitsAt(506).empty());
    CHECK(st.vpAccrued[0] == vp[0] + 40);
    CHECK(st.vpHexValue[0] == st.vpAccrued[0]);
    CHECK(s.undoEmpty());
    CHECK(s.model().selectedUnit == 2);  // #175: the queue's next unit, the one at 808
    CHECK(s.hud().lastSelected(0) == 2);
    CHECK_FALSE(s.moveAnimating());
    CHECK(movementVoices(s) == voices + 1);  // #262: the walk's voice; 45cb26 returns with no other sound
    CHECK(BattleScreenTestApi::devWalkVoiceStopCount(s) == stops + 1);  // the walk ends with its unit (45c9ed)
    CHECK_FALSE(s.overlayOpen());        // the side still has a unit

    // The next half-start auto-select (00449cb0's walk) skips it, though the reset refills its MP.
    BattleScreenTestApi::modelForTest(s).state.units[0].mp = 5;
    BattleScreenTestApi::rebuildUnitCycle(s);
    CHECK(BattleScreenTestApi::unitCycleForTest(s).front() == 2);  // the unit at 808

    // The minimap draws no dot where it left (BattleHud: removedFromRoster units are skipped).
    IndexedFramebuffer fb;
    s.render(h.ctx, fb);
    const Rect content = s.hud().minimapContentRect();
    constexpr int kMinimapHexPx = 3;
    constexpr uint8_t kRedDot = 135;
    CHECK(fb.pixel(content.x + 8 * kMinimapHexPx, content.y + 8 * kMinimapHexPx) == kRedDot);  // the other unit
    CHECK(fb.pixel(content.x + 5 * kMinimapHexPx, content.y + 6 * kMinimapHexPx) != kRedDot);
}

TEST_CASE("#76 Yes on the side's last unit ends the battle at once (0046c670's tail)", "[stage38-c]") {
    Harness h;
    BattleScreen s(makeExitModel(/*secondConfed=*/false));
    enterAndSelect(s, h, 505);
    REQUIRE(s.devIssueMove(5, 6).ok);
    REQUIRE(s.moveAnimating());
    CHECK_FALSE(BattleScreenTestApi::boardExitModalOpen(s));
    s.update(h.ctx, 10.0);
    REQUIRE(BattleScreenTestApi::boardExitModalOpen(s));
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    CHECK(s.model().state.units[0].outcomeCode == kOutcomeExited);
    CHECK(s.overlayOpen());  // the endgame report
    CHECK_FALSE(s.turnModalOpen());
}

TEST_CASE("#76 an AI seat never asks: 00477660 answers 0x76 with 7", "[stage38-c]") {
    Harness h;
    BattleModel m = makeExitModel(true);
    m.state.aiControlled = {true, false};
    BattleScreen s(std::move(m));
    enterAndSelect(s, h, 505);
    REQUIRE(s.devIssueMove(5, 6).ok);
    s.update(h.ctx, 10.0);
    CHECK_FALSE(BattleScreenTestApi::boardExitModalOpen(s));
    CHECK(s.model().state.units[0].hexId == 506);
    CHECK(s.model().state.units[0].outcomeCode == kOutcomeActive);
    CHECK(s.model().state.vpAccrued[0] == 0);
}

TEST_CASE("#76 with no AI seat both sides are asked (hotseat)", "[stage38-c]") {
    Harness h;
    BattleScreen s(makeExitModel(true, /*firstPlayer=*/1));
    REQUIRE(s.model().state.currentSide == 1);
    enterAndSelect(s, h, 1010);
    REQUIRE(s.devIssueMove(10, 11).ok);
    REQUIRE(s.moveAnimating());
    CHECK_FALSE(BattleScreenTestApi::boardExitModalOpen(s));
    s.update(h.ctx, 10.0);
    REQUIRE(BattleScreenTestApi::boardExitModalOpen(s));
    CHECK(BattleScreenTestApi::boardExitModal(s)->message() == "Do you wish to exit the board for 30 victory points?");
}

TEST_CASE("#76 a map click finishes its walk before asking about the exit", "[stage38-c]") {
    Harness h;
    installMenuFont(h.ctx);
    BattleScreen s(makeExitModel(true));
    enterAndSelect(s, h, 505);
    REQUIRE(s.devCamera());
    s.devCamera()->scrollTo(0, 2);
    IndexedFramebuffer before;
    s.render(h.ctx, before);
    REQUIRE(countIndex(before, 63) == 0);

    s.handleEvent(h.ctx, leftClickHex(*s.camera(), 5, 6));
    const auto moved = s.model().state;
    s.handleEvent(h.ctx, UiEvent::ctrl('T'));
    CHECK_FALSE(s.resupplyModalOpen());
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));
    CHECK(s.model().state == moved);
    CHECK_FALSE(BattleScreenTestApi::confirmModalOpen(s));
    CHECK(BattleScreenTestApi::devWalkVoiceStopCount(s) == 0);
    REQUIRE(s.moveAnimating());
    CHECK_FALSE(BattleScreenTestApi::boardExitModalOpen(s));
    s.update(h.ctx, 10.0);
    REQUIRE(BattleScreenTestApi::boardExitModalOpen(s));
    IndexedFramebuffer open;
    s.render(h.ctx, open);
    CHECK(countIndex(open, 63) > 100);  // the wood-framed panel

    CHECK_FALSE(s.moveAnimating());
    CHECK(BattleScreenTestApi::devWalkVoiceStopCount(s) == 1);

    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));
    IndexedFramebuffer closed;
    s.render(h.ctx, closed);
    CHECK(countIndex(closed, 63) == 0);
}

TEST_CASE("A battered unit can decline withdrawal or move to an exit instead of the clicked hex", "[withdrawal]") {
    Harness h;
    BattleScreen s(makeExitModel(true));
    enterAndSelect(s, h, 505);
    BattleState& st = BattleScreenTestApi::modelForTest(s).state;
    st.units[0].stat7 = 24;
    installMenuFont(h.ctx);
    const BattleState before = st;
    REQUIRE(s.camera());
    IndexedFramebuffer frame;
    s.render(h.ctx, frame);
    REQUIRE(countIndex(frame, 63) == 0);
    s.handleEvent(h.ctx, leftClickHex(*s.camera(), 5, 4));
    const ConfirmModal* prompt = BattleScreenTestApi::withdrawalModal(s);
    REQUIRE(prompt);
    s.render(h.ctx, frame);
    CHECK(countIndex(frame, 63) > 100);  // the wood-framed question
    CHECK(prompt->message() == "If these boys can move at all, it will be to the rear.\n"
                               "Should they try to retreat wherever they can?");
    CHECK(st == before);
    CHECK(s.undoEmpty());
    CHECK_FALSE(s.moveAnimating());
    SECTION("No") {
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));
        CHECK(st == before);
        CHECK_FALSE(BattleScreenTestApi::boardExitModalOpen(s));
    }
    SECTION("Yes gives an ordinary move towards the supply hex and its board-exit offer") {
        const int voices = movementVoices(s);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        CHECK(st.units[0].hexId == 506);
        CHECK(st.units[0].mp == before.units[0].mp - 1);
        CHECK(st.units[0].outcomeCode == kOutcomeActive);
        CHECK(st.units[0].fleeMode == 2);
        CHECK(st.units[0].fleeTargetHexId == before.units[0].fleeTargetHexId);
        CHECK(movementVoices(s) == voices + 1);
        CHECK_FALSE(BattleScreenTestApi::boardExitModalOpen(s));
        s.update(h.ctx, 10.0);
        CHECK(BattleScreenTestApi::boardExitModalOpen(s));
    }
    CHECK_FALSE(BattleScreenTestApi::withdrawalModal(s));
}

TEST_CASE("Move orders use the same difficulty gate as melee only after finding a path", "[withdrawal]") {
    Harness h;
    Prefs prefs;
    h.ctx.prefs = &prefs;
    BattleScreen s(makeExitModel(true));
    enterAndSelect(s, h, 505);
    BattleState& st = BattleScreenTestApi::modelForTest(s).state;
    st.units[0].stat7 = st.units[0].stat8 = st.units[0].stat9 = 40;
    SECTION("Beginner accepts all three above 24") {
        REQUIRE(s.devIssueMove(5, 4).ok);
    }
    SECTION("Intermediate also tests the sum against the leader") {
        prefs.difficulty = Difficulty::Intermediate;
        CHECK_FALSE(s.devIssueMove(5, 4).ok);
        REQUIRE(BattleScreenTestApi::withdrawalModal(s));
        CHECK(st.units[0].hexId == 505);
        return;
    }
    SECTION("a failed path has no withdrawal question") {
        st.units[0].stat9 = 1;
        CHECK_FALSE(s.devIssueMove(5, 19).ok);
    }
    SECTION("an AI order bypasses map click validation") {
        st.units[0].stat9 = 1;
        st.aiControlled[0] = true;
        REQUIRE(s.devIssueMove(5, 4).ok);
    }
    CHECK_FALSE(BattleScreenTestApi::withdrawalModal(s));
}

TEST_CASE("#463: withdrawal resumes the attack on an unseen enemy after the answer and walk", "[withdrawal463]") {
    using T = BattleScreenTestApi;
    Harness h;
    BattleScreen s(makeExitModel(true));
    enterAndSelect(s, h, 505);
    BattleState& st = T::modelForTest(s).state;
    st.fogOfWar = true;
    st.moveUnit(1, 503);
    st.units[1].spotted = false;
    REQUIRE_FALSE(st.unitVisible(1));
    st.units[0].stat7 = 24;
    st.units[0].mp = 10;

    const auto ask = [&] {
        s.handleEvent(h.ctx, leftClickHex(*s.camera(), 5, 3));
        REQUIRE(T::withdrawalModal(s));
    };
    SECTION("No attacks from the original hex") {
        ask();
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));
        CHECK(st.units[0].hexId == 505);
        CHECK_FALSE(s.moveAnimating());
    }
    SECTION("Yes with no HQ to withdraw to attacks without waiting for a walk") {
        st.units[0].fleeMode = 1;
        ask();
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        CHECK_FALSE(s.moveAnimating());
    }
    SECTION("Yes follows the board-exit answer") {
        ask();
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        REQUIRE(s.moveAnimating());
        CHECK(st.units[0].hexId == 506);
        CHECK_FALSE(s.turnModalOpen());
        test::finishWalks(s, h.ctx);
        REQUIRE(T::boardExitModalOpen(s));
        SECTION("stay and attack") { s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape)); }
        SECTION("leave without giving the next unit the attack") {
            s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
            REQUIRE(s.model().selectedUnit == 2);
            CHECK_FALSE(T::anyModalOpen(s));
            CHECK_FALSE(T::input(s).hasDeferredAttack());
            return;
        }
    }
    // The same 004651c0 that refused the move now refuses the melee attack (491409).
    CHECK(T::turnModalText(s) == kNotWorthyText);
    CHECK_FALSE(T::input(s).hasDeferredAttack());
}

TEST_CASE("#463: the walk reveals the clicked enemy before 416ba0 retests visibility", "[withdrawal463]") {
    using T = BattleScreenTestApi;
    const std::string types =
        "ID\tGfx id#\tclass\tStack\t3Sizes?\tDescription\tForm Change\tSpot Range\r\n"
        "9001\t1\t4\t1\t0\tInfantry\t1\t1\r\n";
    Harness h(test::kWeaponText, types);
    BattleScreen s(makeExitModel(false));
    enterAndSelect(s, h, 505);
    BattleState& st = T::modelForTest(s).state;
    st.fogOfWar = true;
    st.moveUnit(1, 507);
    st.units[1].spotted = false;
    st.units[0].stat7 = 24;
    st.setVpPair(506, {0, 0});  // supply hex without an exit offer
    s.handleEvent(h.ctx, leftClickHex(*s.camera(), 5, 7));
    REQUIRE(T::withdrawalModal(s));
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(s.moveAnimating());
    test::finishWalks(s, h.ctx);
    REQUIRE(st.unitVisible(1));
    CHECK_FALSE(T::anyModalOpen(s));  // no melee refusal
    CHECK_FALSE(T::input(s).hasDeferredAttack());
}

TEST_CASE("#463: a formation-0 boat aims at the clicked hex from its post-withdrawal position", "[withdrawal463]") {
    using T = BattleScreenTestApi;
    const std::string boatTypes =
        "ID\tGfx id#\tclass\tStack\t3Sizes?\tDescription\tForm Change\r\n"
        "9001\t1\t4\t1\t0\tInfantry\t1\r\n9002\t1\t1\t1\t0\tCavalry\t1\r\n9003\t1\t12\t2\t0\tBoat\t0\r\n";
    Harness h(test::kWeaponTextIndirect, boatTypes);
    test::writeTextFile(h.dir / "SPREAD" / "TERRFX.TXT", test::kTerrFxText +
        "1\tGrass\t12\t0\tTest\t0\t1\t3\t0\t3\t1\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tTest\r\n");
    auto model = test::makeArtilleryModel(506, false);
    model.state.units[0].formation = 0;
    model.state.units[0].leaderIdx = int(model.state.leaders.size());
    auto& leader = model.state.leaders.emplace_back();
    leader.health = leader.u6 = leader.u8 = 99;
    for (int hex = 504; hex <= 507; ++hex) hexAt(model.set.map, hex)->u12 = 1111111;  // open water
    hexAt(model.set.map, 504)->list18 = {1, 0};
    BattleScreen s(std::move(model));
    test::enterWithGunSelected(s, h);
    auto& boat = T::modelForTest(s).state.units[0];
    boat.stat7 = 24;  // refuses the move, but morale after walking still clears the ranged attack gate
    boat.stat8 = boat.stat10 = boat.stat11 = 99;
    s.handleEvent(h.ctx, leftClickHex(*s.camera(), 5, 7));
    REQUIRE(T::withdrawalModal(s));
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(s.moveAnimating());
    CHECK_FALSE(T::input(s).pendingIndirectFire());
    s.handleEvent(h.ctx, UiEvent::ctrl('T'));  // the walk owns input until 416b7a
    CHECK_FALSE(s.resupplyModalOpen());
    test::finishWalks(s, h.ctx);
    REQUIRE(T::indirectFireModalOpen(s));
    const auto& shot = T::input(s).pendingIndirectFire();
    REQUIRE(shot);
    CHECK(shot->aimedHexId == 507);
    CHECK(shot->attackerAtRequest.hexId == 504);
}
