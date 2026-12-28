#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <memory>
#include <string>
#include <vector>

#include "artillery_screen_fixture.h"
#include "battle_screen_test_util.h"
#include "rules/battle_state.h"
#include "rules/indirect_fire.h"
#include "rules/presentation.h"
#include "shell/combat_log.h"
#include "shell/prefs.h"
#include "shell/headless_battle.h"
#include "shell/screens/ai_turn_driver.h"
#include "shell/screens/battle_screen.h"
#include "shell/screens/battle_screen_test_api.h"
#include "shell_test_util.h"

using namespace cwg2;
using cwg2::test::Harness;
using cwg2::test::selectKeepingStat9;
using cwg2::test::makeBareMap;
using cwg2::test::countIndex;
using cwg2::test::leftClickHex;
using cwg2::test::kWeaponTextIndirect;
using cwg2::test::kWeaponTextIndirectHeavy;
using cwg2::test::installDeployedGunTerrain;
using cwg2::test::makeArtilleryModel;
using cwg2::test::enterWithGunSelected;

namespace {
// LOS keys MapHex::u2 (P-9/X-1): only the TRANSFX row is needed; the tree hex
// itself is marked in makeArtilleryModel via u2.
const std::string kTransFxTextWithTree = cwg2::test::kTransFxText + cwg2::rules_test::kTransFxTreeRow;

void installTrees(Harness& h) { cwg2::test::writeTextFile(h.dir / "SPREAD" / "TRANSFX.TXT", kTransFxTextWithTree); }

}  // namespace

TEST_CASE("Line of Fire preference gates direct-fire shading and clicks", "[stage14][line-of-fire]") {
    for (bool lineOfFire : {true, false}) {
        INFO("lineOfFire=" << lineOfFire);
        Harness h(kWeaponTextIndirect);
        installTrees(h);
        Prefs prefs;
        prefs.lineOfFire = lineOfFire;
        h.ctx.prefs = &prefs;
        BattleScreen s(makeArtilleryModel(505, /*tree=*/true));
        s.enter(h.ctx);
        selectKeepingStat9(s, [&] {
            s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
            REQUIRE(s.devSelectHex(505));
        });
        REQUIRE(s.devAttackRangePtr());
        CHECK(s.devAttackRangePtr()->count(509) == (lineOfFire ? 0u : 1u));
        const BattleState before = s.model().state;
        const int noSirBefore = BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow);
        const AttackResult r = s.devIssueAttack(h.ctx, 5, 9);
        CHECK(r.ok == !lineOfFire);
        if (lineOfFire) {
            CHECK(s.model().state == before);
            CHECK_FALSE(s.turnModalOpen());      // no "no chance" modal
            CHECK(s.hud().messageText().empty()); // no hint text, No_sir only
            CHECK(BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow) == noSirBefore + 1);  // 00490330 default: audio_PlaySfx(4,1)
        }
    }
}

TEST_CASE("Line of Fire never blocks an indirect weapon's shading", "[stage14][line-of-fire]") {
    Harness h(kWeaponTextIndirect);
    installTrees(h);
    Prefs prefs;  // lineOfFire defaults on
    h.ctx.prefs = &prefs;
    BattleScreen s(makeArtilleryModel(506, /*tree=*/true));
    s.enter(h.ctx);
    selectKeepingStat9(s, [&] {
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        REQUIRE(s.devSelectHex(505));
    });
    REQUIRE(s.devAttackRangePtr());
    CHECK(s.devAttackRangePtr()->count(509) == 1u);
    REQUIRE(BattleScreenTestApi::devIndirectBlindPtr(s));
    CHECK(BattleScreenTestApi::devIndirectBlindPtr(s)->count(509) == 1u);
}

TEST_CASE("Empty-hex click with an indirect weapon moves first, then asks", "[stage14][indirect-screen]") {
    Harness h(kWeaponTextIndirect);
    installTrees(h);
    BattleScreen s(makeArtilleryModel(506, /*tree=*/false));
    enterWithGunSelected(s, h);
    // 508 is empty and within Range 5; the deployed gun has no legal move there
    // (the Harness TERRFX has no class-7 rows, so every step is blocked).
    REQUIRE(s.devMoveRangePtr());
    REQUIRE(s.devMoveRangePtr()->count(508) == 0);
    const auto saved = s.buildSaveGame();
    const std::string hintBefore = s.hud().messageText();
    const int noSirBefore = BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow);
    s.handleEvent(h.ctx, leftClickHex(*s.camera(), 5, 8));
    REQUIRE(BattleScreenTestApi::indirectFireModalOpen(s));
    CHECK(BattleScreenTestApi::indirectFireModal(s)->message() == kIndirectEmptyHexConfirmText);
    CHECK(BattleScreenTestApi::indirectFireModal(s)->leftLabel() == "No");
    CHECK(BattleScreenTestApi::indirectFireModal(s)->rightLabel() == "Yes");
    CHECK(s.buildSaveGame().rngState == saved.rngState);  // no draw before the answer
    // P-2 (a): 004161e0 cleared the move's feedback flag for the deployed gun.
    CHECK(s.hud().messageText() == hintBefore);
    CHECK(BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow) == noSirBefore);
}

TEST_CASE("No on the empty-hex modal returns silently but still consumed the draws", "[stage14][indirect-screen]") {
    Harness h(kWeaponTextIndirect);
    installTrees(h);
    BattleScreen s(makeArtilleryModel(506, false));
    enterWithGunSelected(s, h);
    s.handleEvent(h.ctx, leftClickHex(*s.camera(), 5, 8));
    REQUIRE(BattleScreenTestApi::indirectFireModalOpen(s));
    const BattleState before = s.model().state;
    const auto saved = s.buildSaveGame();
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));  // No
    CHECK_FALSE(BattleScreenTestApi::indirectFireModalOpen(s));
    CHECK(s.model().state == before);
    CHECK(s.buildSaveGame().rngState != saved.rngState);  // 00490430:90-108 ran before code 10
    CHECK_FALSE(s.turnModalOpen());
}

TEST_CASE("#308: Yes on the empty-hex modal resolves the shot", "[stage14][indirect-screen][panels466]") {
    Harness h(kWeaponTextIndirect);
    installTrees(h);
    BattleScreen s(makeArtilleryModel(506, false));
    enterWithGunSelected(s, h);
    BattleScreenTestApi::input(s).showSelection(1, 1);
    s.handleEvent(h.ctx, leftClickHex(*s.camera(), 5, 8));
    REQUIRE(BattleScreenTestApi::indirectFireModalOpen(s));
    const int unionMen = s.model().state.units[1].men;
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // Yes
    CHECK_FALSE(BattleScreenTestApi::indirectFireModalOpen(s));
    CHECK(s.model().state.units[0].fired);
    CHECK(s.model().state.units[1].men == unionMen);  // CanSee 100 with LOS: hit on the empty 508
    REQUIRE(s.shellAnimating());
    s.update(h.ctx, .300);
    CHECK(s.hud().lastSelected(1) == 1);  // 490a65 skips an empty hex
    CHECK(s.camera()->scrollRow() == 8 - s.camera()->spanY() / 2);
    CHECK(BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kArtyShellImpact) == 1);
    s.update(h.ctx, .300);
    CHECK_FALSE(s.shellAnimating());
    // P-4: zero defenders -- no Morale/VPs or after-combat report modal.
    CHECK_FALSE(s.turnModalOpen());
}

TEST_CASE("An AI-controlled indirect battery auto-answers Yes without a modal", "[stage14][indirect-screen]") {
    Harness h(kWeaponTextIndirect);
    installTrees(h);
    BattleModel m = makeArtilleryModel(506, false);
    m.state.aiControlled[0] = true;
    BattleScreen s(std::move(m));
    selectKeepingStat9(s, [&] { s.enter(h.ctx); });
    selectKeepingStat9(s, [&] { REQUIRE(s.aiSelectUnit(0)); });
    const auto saved = s.buildSaveGame();
    const AttackResult r = s.devIssueAttack(h.ctx, 5, 8);
    CHECK_FALSE(BattleScreenTestApi::indirectFireModalOpen(s));
    CHECK(r.ok);
    REQUIRE(r.indirect);
    CHECK(r.indirect->aimedHexId == 508);
    CHECK(r.indirect->hit);
    CHECK(r.indirect->draws == 1);  // 00477660 case 0x77 answers Yes with no draw of its own
    CHECK(r.defenderIdx == -1);
    CHECK(s.buildSaveGame().rngState != saved.rngState);
    CHECK(s.model().state.units[0].fired);
}

TEST_CASE("An enemy-occupied target fires without the modal and records the shot", "[stage14][indirect-screen]") {
    Harness h(kWeaponTextIndirect);
    installTrees(h);
    BattleScreen s(makeArtilleryModel(506, /*tree=*/true));  // no LOS: Can't See column
    enterWithGunSelected(s, h);
    const AttackResult r = s.devIssueAttack(h.ctx, 5, 9);
    CHECK_FALSE(BattleScreenTestApi::indirectFireModalOpen(s));
    CHECK(r.ok);
    REQUIRE(r.indirect);
    CHECK(r.indirect->aimedHexId == 509);
    CHECK_FALSE(r.indirect->los);
}

TEST_CASE("render() draws the open indirect-fire modal (S10-5 rule)", "[stage14][indirect-screen]") {
    Harness h(kWeaponTextIndirect);
    installTrees(h);
    cwg2::test::installMenuFont(h.ctx);
    BattleScreen s(makeArtilleryModel(506, false));
    enterWithGunSelected(s, h);
    IndexedFramebuffer before;
    s.render(h.ctx, before);
    REQUIRE(countIndex(before, 63) == 0);
    s.handleEvent(h.ctx, leftClickHex(*s.camera(), 5, 8));
    REQUIRE(BattleScreenTestApi::indirectFireModalOpen(s));
    IndexedFramebuffer open;
    s.render(h.ctx, open);
    CHECK(countIndex(open, 63) > 100);  // the modal's wood frame
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));
    IndexedFramebuffer closed;
    s.render(h.ctx, closed);
    CHECK(countIndex(closed, 63) == 0);
}

TEST_CASE("An undeployed indirect gun's empty-hex click is code 10 -- silent with no modal or draw",
          "[stage14][indirect-screen]") {
    Harness h(kWeaponTextIndirect);
    installTrees(h);
    BattleModel m = makeArtilleryModel(506, false);
    m.state.units[0].formation = 0;
    BattleScreen s(std::move(m));
    enterWithGunSelected(s, h);
    BattleScreenTestApi::modelForTest(s).state.units[0].mp = 0;  // exhausted after the half start
    const BattleState before = s.model().state;
    const auto saved = s.buildSaveGame();
    const int noSirBefore = BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow);
    s.handleEvent(h.ctx, leftClickHex(*s.camera(), 5, 8));
    // Exactly the move's No_sir: the attack path's unlimber rejection never surfaces.
    CHECK(BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow) == noSirBefore + 1);
    CHECK_FALSE(BattleScreenTestApi::indirectFireModalOpen(s));
    CHECK_FALSE(s.turnModalOpen());
    CHECK(s.model().state == before);
    CHECK(s.buildSaveGame().rngState == saved.rngState);
}

TEST_CASE("#308: a direct ranged stack gets its rear attack notice before firing and the target question",
          "[notice-screen]") {
    Harness h(kWeaponTextIndirect);
    BattleModel m = makeArtilleryModel(505, false, {509, 509});
    m.state.units[1].attackedFromDir.fill(true);
    BattleScreen s(std::move(m));
    enterWithGunSelected(s, h);
    s.devIssueAttack(h.ctx, 5, 9);
    REQUIRE(BattleScreenTestApi::orderNoticeOpen(s));
    CHECK_FALSE(s.shellAnimating());
    CHECK_FALSE(BattleScreenTestApi::stackChoiceModalOpen(s));
    test::pressEnter(s, h.ctx);
    REQUIRE(s.shellAnimating());
    test::finishShell(s, h.ctx);
    REQUIRE(BattleScreenTestApi::stackChoiceModalOpen(s));
    test::pressEnter(s, h.ctx);
    CHECK(s.model().state.units[0].fired);
    CHECK_FALSE(BattleScreenTestApi::orderNoticeOpen(s));
    CHECK_FALSE(s.shellAnimating());
    CHECK(BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kAttack) == 1);
}

TEST_CASE("#308: Fish-in-barrel is asked on the FINAL (post-scatter) hex", "[stage14][indirect-screen]") {
    Harness h(kWeaponTextIndirect);
    installTrees(h);
    // One Union unit aimed at 508, two stacked at 509; the tree at 507 blocks 505->508.
    BattleScreen s(makeArtilleryModel(506, /*tree=*/true, {508, 509, 509}));
    enterWithGunSelected(s, h);
    const int aimedMen = s.model().state.units[1].men;
    const int stackedMen = s.model().state.units[2].men + s.model().state.units[3].men;
    // P-14: a Can't See miss scattered to 509 (candidates {507,607,608,509,408,407}, index 3).
    BattleScreenTestApi::devFinishIndirectShot(s, h.ctx, 0, IndirectShot{508, false, 509, false, 2});
    REQUIRE(s.shellAnimating());
    CHECK_FALSE(BattleScreenTestApi::stackChoiceModalOpen(s));
    CHECK(BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kAttack) == 1);
    s.update(h.ctx, .300);
    CHECK(BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kArtyShellImpact) == 1);
    CHECK_FALSE(BattleScreenTestApi::stackChoiceModalOpen(s));
    s.update(h.ctx, .300);
    REQUIRE(BattleScreenTestApi::stackChoiceModalOpen(s));
    CHECK(BattleScreenTestApi::devPendingStackChoiceHex(s) == 509);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));  // "Both Units"
    CHECK_FALSE(BattleScreenTestApi::stackChoiceModalOpen(s));
    CHECK_FALSE(s.shellAnimating());
    CHECK(BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kAttack) == 1);
    CHECK(BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kArtyShellImpact) == 1);
    CHECK(s.model().state.units[0].fired);
    CHECK(s.model().state.units[1].men == aimedMen);  // no re-roll re-aims at 508
    CHECK(s.model().state.units[2].men + s.model().state.units[3].men < stackedMen);
}

TEST_CASE("A deployed indirect gun failing the move gate silently falls through to its shot", "[withdrawal]") {
    Harness h(kWeaponTextIndirect);
    installTrees(h);
    installDeployedGunTerrain(h);
    BattleScreen s(makeArtilleryModel(506, false));
    enterWithGunSelected(s, h);
    REQUIRE(s.model().state.units[0].stat7 <= 24);
    REQUIRE(s.devMoveRangePtr()->count(508) == 1);
    s.handleEvent(h.ctx, leftClickHex(*s.camera(), 5, 8));
    CHECK_FALSE(BattleScreenTestApi::withdrawalModal(s));
    CHECK(BattleScreenTestApi::indirectFireModalOpen(s));
    CHECK(s.model().state.units[0].hexId == 505);
}

TEST_CASE("An empty-hex click a limbered indirect gun can reach is a move and not an attack",
          "[stage14][indirect-screen]") {
    Harness h(kWeaponTextIndirect);
    installTrees(h);
    // Class 7 formation 0 Grass row (Move 1) so the limbered gun can step to 506.
    cwg2::test::writeTextFile(h.dir / "SPREAD" / "TERRFX.TXT",
        cwg2::test::kTerrFxText +
            "1\tGrass\t7\t0\tTest\t0\t1\t3\t0\t3\t1\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tTest\r\n");
    BattleModel m = makeArtilleryModel(506, false);
    m.state.units[0].formation = 0;  // limbered, mobile
    m.state.units[0].stat7 = 82;  // in condition to move (004651c0)
    BattleScreen s(std::move(m));
    enterWithGunSelected(s, h);
    REQUIRE(s.devMoveRangePtr());
    REQUIRE(s.devMoveRangePtr()->count(506) == 1);
    s.handleEvent(h.ctx, leftClickHex(*s.camera(), 5, 6));
    CHECK(s.model().state.units[0].hexId == 506);
    CHECK_FALSE(BattleScreenTestApi::indirectFireModalOpen(s));
}

TEST_CASE("A resumed fish-in-barrel answer resolves the rolled shot without re-planning",
          "[stage14][indirect-screen]") {
    // Same seeds, same final hex 509 (no LOS from 505): a MISS resolves at x0.3,
    // a HIT at x0.7 (0048e740:136-155) -- only if the stashed shot is resolved.
    const auto stackLosses = [](bool hit) {
        Harness h(kWeaponTextIndirectHeavy);
        installTrees(h);
        BattleScreen s(makeArtilleryModel(506, /*tree=*/true, {508, 509, 509}), 42, 43);
        enterWithGunSelected(s, h);
        const int men = s.model().state.units[2].men + s.model().state.units[3].men;
        BattleScreenTestApi::devFinishIndirectShot(s, h.ctx, 0, IndirectShot{508, hit, 509, false, hit ? 1 : 2});
        test::finishShell(s, h.ctx);
        REQUIRE(BattleScreenTestApi::stackChoiceModalOpen(s));
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));  // "Both Units"
        REQUIRE(s.model().state.units[0].fired);
        return men - (s.model().state.units[2].men + s.model().state.units[3].men);
    };
    const int missLosses = stackLosses(false);
    const int hitLosses = stackLosses(true);
    INFO("miss=" << missLosses << " hit=" << hitLosses);
    CHECK(missLosses < hitLosses);
}

TEST_CASE("A selected ENEMY indirect battery's empty-hex click stays a silent no-op", "[stage14][indirect-screen]") {
    Harness h(kWeaponTextIndirect);
    installTrees(h);
    BattleModel m = makeArtilleryModel(506, false);
    // The Union unit at 509 becomes a deployed indirect battery (same type/weapon as the gun).
    m.state.units[1].unitTypeIdx = m.state.units[0].unitTypeIdx;
    m.state.units[1].weaponIdx = m.state.units[0].weaponIdx;
    m.state.units[1].formation = 1;
    BattleScreen s(std::move(m));
    enterWithGunSelected(s, h);
    selectKeepingStat9(s, [&] { REQUIRE(s.devSelectHex(509)); });  // right-click-style selection of the enemy battery
    REQUIRE(s.model().state.units[1].side != s.model().state.currentSide);
    const BattleState before = s.model().state;
    const auto saved = s.buildSaveGame();
    s.handleEvent(h.ctx, leftClickHex(*s.camera(), 5, 8));
    CHECK_FALSE(BattleScreenTestApi::indirectFireModalOpen(s));
    CHECK_FALSE(s.turnModalOpen());  // no "no chance" modal
    CHECK(s.model().state == before);
    CHECK(s.buildSaveGame().rngState == saved.rngState);
}

TEST_CASE("A shot scattered onto a FRIENDLY stack asks nothing and fires Just Artillery",
          "[stage14][indirect-screen][panels466]") {
    // 00490430:138-140: the 0x69 question needs the final hex's owner side to
    // differ from the attacker's; else DAT_004f9ee8 stays 0 (Just Artillery).
    // Units 2 and 3 stacked at 509: Confederate (friendly) or Union (enemy, answered "Just Artillery").
    const auto stackLosses = [](bool friendly, AttackResult* out) {
        Harness h(kWeaponTextIndirectHeavy);
        installTrees(h);
        BattleModel m = friendly ? makeArtilleryModel(506, true, {508}, {509, 509})
                                 : makeArtilleryModel(506, true, {508, 509, 509});
        BattleScreen s(std::move(m), 42, 43);
        enterWithGunSelected(s, h);
        BattleScreenTestApi::input(s).showSelection(1, 1);
        const int men = s.model().state.units[2].men + s.model().state.units[3].men;
        const int poolBefore = s.model().state.moralePool[0];
        const AttackResult r =
            BattleScreenTestApi::devFinishIndirectShot(s, h.ctx, 0, IndirectShot{508, false, 509, false, 2});
        s.update(h.ctx, .300);
        CHECK(s.hud().lastSelected(1) == (friendly ? 1 : 2));  // 490a8e skips a friendly impact
        CHECK(s.hud().lastSelected(0) == 0);
        test::finishShell(s, h.ctx);
        if (friendly) {
            CHECK_FALSE(BattleScreenTestApi::stackChoiceModalOpen(s));
            REQUIRE(r.ok);
            CHECK(r.friendlyFire);
            REQUIRE(r.indirect);
            CHECK(r.indirect->finalHexId == 509);
            // P-12: comboMoraleAndVp's same-side flag suppresses the attacker's pool credit.
            CHECK(s.model().state.moralePool[0] - poolBefore ==
                  r.defenderMoraleChange + std::min(r.attackerMoraleChange, 0));
            if (out) *out = r;
        } else {
            REQUIRE(BattleScreenTestApi::stackChoiceModalOpen(s));
            s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // "Just Artillery"
        }
        REQUIRE(s.model().state.units[0].fired);
        return men - (s.model().state.units[2].men + s.model().state.units[3].men);
    };
    AttackResult friendlyResult;
    const int friendlyLosses = stackLosses(true, &friendlyResult);
    const int enemyJustArtilleryLosses = stackLosses(false, nullptr);
    INFO("friendly=" << friendlyLosses << " enemyJA=" << enemyJustArtilleryLosses);
    CHECK(friendlyLosses > 0);
    CHECK(friendlyLosses == enemyJustArtilleryLosses);  // same seeds, same x0.25 Range<2 split
}

TEST_CASE("Code 0xb plays No_sir once with no text, direct and indirect occupied", "[stage15][ladder-screen]") {
    for (int weaponId : {505, 506}) {
        INFO("weapon=" << weaponId);
        Harness h(kWeaponTextIndirect);
        BattleScreen s(makeArtilleryModel(weaponId, /*tree=*/false, /*unionHexes=*/{511}));  // distance 6 > Range 5
        s.enter(h.ctx);
        selectKeepingStat9(s, [&] {
            s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
            REQUIRE(s.devSelectHex(505));
        });
        const std::string hintBefore = s.hud().messageText();
        const int noSirBefore = BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow);
        const BattleState before = s.model().state;
        const AttackResult r = s.devIssueAttack(h.ctx, 5, 11);
        CHECK_FALSE(r.ok);
        CHECK(r.refusal == AttackRefusal::kOutOfReach);
        CHECK(BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow) == noSirBefore + 1);
        CHECK(s.hud().messageText() == hintBefore);
        CHECK_FALSE(s.turnModalOpen());
        CHECK(s.model().state == before);
    }
}

TEST_CASE("Code 0xb during an AI half plays nothing (Q12)", "[stage15][ladder-screen]") {
    Harness h(kWeaponTextIndirect);
    BattleModel m = makeArtilleryModel(505, /*tree=*/false, /*unionHexes=*/{511});
    m.state.aiControlled[0] = true;
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(s.aiControlled(0));
    selectKeepingStat9(s, [&] { REQUIRE(s.devSelectHex(505)); });
    const int noSirBefore = BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow);
    const AttackResult r = s.devIssueAttack(h.ctx, 5, 11);
    CHECK(r.refusal == AttackRefusal::kOutOfReach);
    CHECK(BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow) == noSirBefore);
}

TEST_CASE("Code 10 is silent: a limbered gun's attack shows and plays nothing", "[stage15][ladder-screen]") {
    Harness h(kWeaponTextIndirect);
    BattleModel m = makeArtilleryModel(505, /*tree=*/false);
    m.state.units[0].formation = 0;  // limbered; kUnitTypeText 9003 has Form Change 1
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    selectKeepingStat9(s, [&] { s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter)); });
    selectKeepingStat9(s, [&] { REQUIRE(s.devSelectHex(505)); });
    const std::string hintBefore = s.hud().messageText();
    const int noSirBefore = BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow);
    const AttackResult r = s.devIssueAttack(h.ctx, 5, 9);
    CHECK(r.refusal == AttackRefusal::kLimbered);
    CHECK(BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow) == noSirBefore);
    CHECK(s.hud().messageText() == hintBefore);
    CHECK_FALSE(s.turnModalOpen());
}

TEST_CASE("Code 0xd shows string 187 as the modal only, without No_sir", "[stage15][ladder-screen]") {
    Harness h(kWeaponTextIndirect);
    BattleModel m = makeArtilleryModel(505, /*tree=*/false);
    m.state.turn = 3;  // Harness TURNTIME row 2 (20:00, column 2 == 1); makeBareMap's ftime is row 0
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    BattleScreenTestApi::modelForTest(s).night = false;  // C7: the per-turn rule decides, not the art flag
    selectKeepingStat9(s, [&] {
        while (s.turnModalOpen()) cwg2::test::pressEnter(s, h.ctx);
        REQUIRE(s.devSelectHex(505));
    });
    // The shading builder (eligibilityOptionsForRules) carries night too: the
    // in-range enemy at 509 is not shaded attackable at night.
    REQUIRE(s.devAttackRangePtr());
    CHECK(s.devAttackRangePtr()->count(509) == 0u);
    const std::string hintBefore = s.hud().messageText();
    const int noSirBefore = BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow);
    const AttackResult r = s.devIssueAttack(h.ctx, 5, 9);
    CHECK(r.refusal == AttackRefusal::kNight);
    CHECK(r.reason == kNightText);
    CHECK(s.turnModalOpen());
    CHECK(s.lastQueuedModalMessage() == kNightText);  // the last non-handover modal shown
    // 00490330's message arms open a dialog only (004b55a0); the strip is untouched.
    CHECK(s.hud().messageText() == hintBefore);
    CHECK(BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow) == noSirBefore);
}

TEST_CASE("Night comes from TURNTIME, not BattleModel::night", "[stage15][ladder-screen]") {
    Harness h(kWeaponTextIndirect);
    BattleModel m = makeArtilleryModel(505, /*tree=*/false);
    REQUIRE(m.state.turn == 1);
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    // The art flag forced on, but turn 1 is TURNTIME row 0 (7:00, column 2 == 0).
    BattleScreenTestApi::modelForTest(s).night = true;
    selectKeepingStat9(s, [&] {
        while (s.turnModalOpen()) cwg2::test::pressEnter(s, h.ctx);
        REQUIRE(s.devSelectHex(505));
    });
    REQUIRE(s.devAttackRangePtr());
    CHECK(s.devAttackRangePtr()->count(509) == 1u);  // shaded attackable: day by the schedule
    const AttackResult r = s.devIssueAttack(h.ctx, 5, 9);
    CHECK(r.refusal != AttackRefusal::kNight);
    CHECK(r.ok);
}

TEST_CASE("Code 2 shows string 41 as the modal only, without No_sir", "[stage15][ladder-screen]") {
    Harness h(kWeaponTextIndirect);
    BattleModel m = makeArtilleryModel(505, /*tree=*/false);
    m.state.units[0].stat9 = 10;  // AN 0.16; strength 22 vs the 509 infantry's 77
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    selectKeepingStat9(s, [&] {
        while (s.turnModalOpen()) cwg2::test::pressEnter(s, h.ctx);
        REQUIRE(s.devSelectHex(505));
    });
    // The shading builder runs the same ladder: the in-range enemy is not attackable.
    REQUIRE(s.devAttackRangePtr());
    CHECK(s.devAttackRangePtr()->count(509) == 0u);
    const std::string hintBefore = s.hud().messageText();
    const int noSirBefore = BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow);
    const AttackResult r = s.devIssueAttack(h.ctx, 5, 9);
    CHECK(r.refusal == AttackRefusal::kNotWorthy);
    CHECK(r.reason == kNotWorthyText);
    CHECK(s.turnModalOpen());
    CHECK(s.lastQueuedModalMessage() == kNotWorthyText);
    // 00490330's message arms open a dialog only (004b55a0); the strip is untouched.
    CHECK(s.hud().messageText() == hintBefore);
    CHECK(BattleScreenTestApi::devRowPlayCount(s, kSoundFxNoSirRow) == noSirBefore);
}

TEST_CASE("An indirect hit on a hostile hex whose first occupant was attacked from behind shows NOTICE body 20 "
          "before resolving (00490430 490817, the post-scatter hex)",
          "[stage16][notice-screen]") {
    Harness h(kWeaponTextIndirect);
    BattleModel m = makeArtilleryModel(506, /*tree=*/false);
    m.state.units[1].attackedFromDir.fill(true);
    BattleScreen s(std::move(m));
    enterWithGunSelected(s, h);
    BattleScreenTestApi::devFinishIndirectShot(s, h.ctx, 0, IndirectShot{509, true, 509, true, 1});
    REQUIRE(BattleScreenTestApi::orderNoticeOpen(s));
    CHECK(BattleScreenTestApi::orderNoticeTitle(s) == kNoticeTitleText);
    CHECK(BattleScreenTestApi::orderNoticeText(s) == kAttackFromBehindText);
    CHECK_FALSE(s.model().state.units[0].fired);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    CHECK(s.model().state.units[0].fired);
}

TEST_CASE("Unseen troops have no map selection, attack highlight or minimap dot", "[spotting]") {
    for (bool full : {true, false}) {
        Harness h(kWeaponTextIndirect);
        Prefs prefs;
        prefs.fullVisibility = full;
        h.ctx.prefs = &prefs;
        BattleScreen s(makeArtilleryModel(506, false));
        enterWithGunSelected(s, h);
        REQUIRE(s.model().state.unitVisible(1) == full);
        REQUIRE(s.devAttackRangePtr());
        CHECK(s.devAttackRangePtr()->contains(509) == full);
        IndexedFramebuffer fb;
        s.render(h.ctx, fb);
        const Rect mini = s.hud().minimapContentRect();
        CHECK((fb.pixel(mini.x + 5 * 3 + 1, mini.y + 9 * 3 + 1) == 149) == full);
        UiEvent inspect = leftClickHex(*s.camera(), 5, 9);
        inspect.rightButton = true;
        s.handleEvent(h.ctx, inspect);
        CHECK(s.model().selectedUnit == (full ? 1 : 0));
        if (!full) {
            s.handleEvent(h.ctx, leftClickHex(*s.camera(), 5, 9));
            REQUIRE(BattleScreenTestApi::indirectFireModalOpen(s));
            CHECK(BattleScreenTestApi::indirectFireModal(s)->message() == kIndirectEmptyHexConfirmText);
        }
    }
}

TEST_CASE("The defending computer chooses withdrawal on the impact hex", "[aiscreen11]") {
    for (bool withdraw : {false, true}) {
        uint32_t seed = 0;
        while (seed < 1000 && (StdRng(seed).roll(0, 32767) >= 31458) != withdraw) ++seed;
        REQUIRE(seed < 1000);
        Harness h(kWeaponTextIndirect);
        auto m = makeArtilleryModel(506, false, {508, 509, 509});
        m.state.aiControlled = {true, true};
        auto& gun = m.state.units[3];
        gun.weaponIdx = m.state.units[0].weaponIdx;
        for (auto& u : m.state.units) {
            u.formation = 1;
            u.stat7 = u.stat8 = u.stat9 = u.stat10 = u.stat11 = 95;
        }
        BattleScreen s(std::move(m), seed);
        enterWithGunSelected(s, h);
        const auto r = BattleScreenTestApi::devFinishIndirectShot(s, h.ctx, 0, IndirectShot{508, false, 509, false, 2});
        REQUIRE(r.ok);
        CHECK(s.model().state.units[1].hexId == 508);
        CHECK(s.model().state.units[2].hexId == 509);
        CHECK((s.model().state.units[3].supply == 6) == withdraw);
        CHECK((s.model().state.units[3].hexId != 509) == withdraw);
    }
}

TEST_CASE("A human defender answers 0x6a, then 0x6b unless it withdrew, after the computer's shot lands",
          "[human11]") {
    struct Answers {
        bool withdraw, counterfire;
    };
    for (const Answers answers : {Answers{true, false}, Answers{false, true}, Answers{false, false}}) {
        INFO("withdraw " << answers.withdraw << " counterfire " << answers.counterfire);
        Harness h(kWeaponTextIndirect);
        installDeployedGunTerrain(h);
        auto m = makeArtilleryModel(505, false);
        m.state.aiControlled = {true, false};
        m.state.units[1].weaponIdx = m.state.units[0].weaponIdx;
        for (auto& u : m.state.units) {
            u.formation = 1;
            u.stat7 = u.stat8 = u.stat9 = u.stat10 = u.stat11 = 95;
        }
        BattleScreen s(std::move(m), 1);
        enterWithGunSelected(s, h);
        const auto& units = s.model().state.units;
        REQUIRE(units[0].spotted);  // 490e1a
        const int menBefore = units[0].men;
        REQUIRE(s.aiUnitSelectable(0));
        REQUIRE(s.devAttackRangePtr());
        REQUIRE(s.devAttackRangePtr()->count(509));
        REQUIRE_FALSE(s.turnModalOpen());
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
        REQUIRE(s.awaitingArtilleryQuestion());
        CHECK(driver->tick(h.ctx));
        CHECK(driver->ordersProcessedThisHalf() == 1);
        REQUIRE(s.shellAnimating());
        CHECK_FALSE(BattleScreenTestApi::artilleryQuestionModal(s));
        test::finishShell(s, h.ctx);
        const auto* modal = BattleScreenTestApi::artilleryQuestionModal(s);
        REQUIRE(modal);
        CHECK(modal->message() == kArtilleryWithdrawalText);
        s.update(h.ctx, 2.0);
        REQUIRE_FALSE(units[0].fired);
        CHECK(units[0].supply == 8);
        if (answers.withdraw) {
            pumpAiHalf(s, h.ctx, 1);  // one Enter, stop before the next order
        } else {
            s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));
            // 490d20..490e4d: the guns stay, so the same defender is asked to counterfire.
            const auto* duel = BattleScreenTestApi::artilleryQuestionModal(s);
            REQUIRE(duel);
            CHECK(duel->message() == kCounterBatteryText);
            CHECK_FALSE(s.shellAnimating());
            REQUIRE_FALSE(units[0].fired);
            s.handleEvent(h.ctx, UiEvent::key(answers.counterfire ? UiKey::Enter : UiKey::Escape));
        }
        CHECK_FALSE(s.awaitingArtilleryQuestion());
        CHECK_FALSE(BattleScreenTestApi::artilleryQuestionModal(s));
        // A Yes draws the gun's own fire and impact (490e57..4911c7, #308) before the combat's presentation.
        CHECK(s.shellAnimating() == answers.counterfire);
        test::finishShell(s, h.ctx);
        CHECK_FALSE(s.shellAnimating());
        CHECK(units[0].fired);
        CHECK(units[0].supply == 7);
        // A withdrawal pays min(2, supply); the duel pays one (48f110).
        CHECK(units[1].supply == (answers.withdraw ? 6 : answers.counterfire ? 7 : 8));
        CHECK((units[1].hexId != 509) == answers.withdraw);
        CHECK((units[0].men < menBefore) == answers.counterfire);
        CHECK(BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kArtyShellImpact) ==
              (answers.counterfire ? 2 : 1));
    }
}

TEST_CASE("A human attack on a computer gun rolls 0x6b after a 0x6a No, with no click", "[human11]") {
    // 477711..477733: Yes while rand()*100 >> 15 <= 90. The 0x6a draw comes first (4776e0).
    for (bool counterfire : {true, false}) {
        INFO("counterfire " << counterfire);
        uint32_t seed = 0;
        const auto fits = [&](uint32_t sd) {
            StdRng rng(sd);
            if (rng.roll(0, 32767) >= 31458) return false;  // 0x6a: stay
            return (rng.roll(0, 32767) * 100 >> 15 <= 90) == counterfire;
        };
        while (seed < 1000 && !fits(seed)) ++seed;
        REQUIRE(seed < 1000);
        Harness h(kWeaponTextIndirect);
        auto m = makeArtilleryModel(505, false);
        m.state.aiControlled = {false, true};
        m.state.units[1].weaponIdx = m.state.units[0].weaponIdx;
        for (auto& u : m.state.units) {
            u.formation = 1;
            u.stat7 = u.stat8 = u.stat9 = u.stat10 = u.stat11 = 95;
        }
        BattleScreen s(std::move(m), seed);
        enterWithGunSelected(s, h);
        const int menBefore = s.model().state.units[0].men;
        REQUIRE(s.devIssueAttack(h.ctx, 5, 9).ok);
        CHECK_FALSE(s.awaitingArtilleryQuestion());
        CHECK(s.model().state.units[1].supply == (counterfire ? 7 : 8));
        CHECK((s.model().state.units[0].men < menBefore) == counterfire);
    }
}

TEST_CASE("A human attack on a computer gun needs no withdrawal click", "[human11][panels466]") {
    Harness h(kWeaponTextIndirect);
    auto m = makeArtilleryModel(505, false);
    m.state.aiControlled = {false, true};
    m.state.units[1].weaponIdx = m.state.units[0].weaponIdx;
    for (auto& u : m.state.units) {
        u.formation = 1;
        u.stat7 = u.stat8 = u.stat9 = u.stat10 = u.stat11 = 95;
    }
    uint32_t seed = 0;
    while (seed < 1000 && StdRng(seed).roll(0, 32767) < 31458) ++seed;
    REQUIRE(seed < 1000);
    BattleScreen s(std::move(m), seed);
    enterWithGunSelected(s, h);
    REQUIRE_FALSE(s.hud().lastSelected(1));
    REQUIRE(s.devIssueAttack(h.ctx, 5, 9).ok);
    CHECK_FALSE(s.awaitingArtilleryQuestion());
    CHECK(s.model().state.units[1].supply == 6);
    // #466: the committed withdrawal has already moved the gun. Its panel waits for the burst.
    REQUIRE(s.model().state.unitsAt(509).empty());
    REQUIRE(s.shellAnimating());
    CHECK_FALSE(s.hud().lastSelected(1));
    s.update(h.ctx, .300);
    CHECK(s.hud().lastSelected(1) == 1);
}

TEST_CASE("#466: the enemy panel follows a scattered shot and the answering gun", "[panels466]") {
    for (bool firstGun : {false, true}) {
        CAPTURE(firstGun);
        Harness h(kWeaponTextIndirect);
        auto m = makeArtilleryModel(506, false, {508, 509, 509});
        m.state.units[3].weaponIdx = m.state.units[0].weaponIdx;
        if (firstGun) m.state.units[2].weaponIdx = m.state.units[0].weaponIdx;
        for (auto& u : m.state.units) {
            u.formation = 1;
            u.stat7 = u.stat8 = u.stat9 = u.stat10 = u.stat11 = 95;
        }
        BattleScreen s(std::move(m), 3);
        enterWithGunSelected(s, h);
        BattleScreenTestApi::input(s).showSelection(1, 1);  // inspecting the aimed hex
        const auto checkPanels = [&](int enemy) {
            CHECK(s.hud().lastSelected(1) == enemy);
            CHECK(s.hud().lastSelected(0) == 0);
            CHECK(s.model().selectedUnit == 0);
        };
        BattleScreenTestApi::devFinishIndirectShot(s, h.ctx, 0, IndirectShot{508, false, 509, false, 2});
        REQUIRE(s.shellAnimating());
        checkPanels(1);  // 490960 skips the attacker's own gun
        s.update(h.ctx, .300);
        checkPanels(2);  // 490a99, first occupant at 509
        s.update(h.ctx, .300);
        REQUIRE(BattleScreenTestApi::stackChoiceModalOpen(s));
        checkPanels(2);
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));  // both
        REQUIRE(s.artilleryQuestionModalOpen());
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));  // stay
        REQUIRE(s.artilleryQuestionModalOpen());
        test::pressEnter(s, h.ctx);  // counterfire
        REQUIRE(s.shellAnimating());
        checkPanels(firstGun ? 2 : 3);  // 490f46
        s.update(h.ctx, .300);
        checkPanels(firstGun ? 2 : 3);  // 49109f skips the attacker's hex
        s.update(h.ctx, .300);
        CHECK_FALSE(s.shellAnimating());
        checkPanels(2);  // the primary defender after combat
    }
}

TEST_CASE("Withdrawal resumes the same scattered shot after the target question", "[human11]") {
    Harness h(kWeaponTextIndirect);
    auto m = makeArtilleryModel(506, false, {508, 509, 509});
    m.state.units[3].weaponIdx = m.state.units[0].weaponIdx;
    for (auto& u : m.state.units) {
        u.formation = 1;
        u.stat7 = u.stat8 = u.stat9 = u.stat10 = u.stat11 = 95;
    }
    BattleScreen s(std::move(m), 3);
    enterWithGunSelected(s, h);
    BattleScreenTestApi::devFinishIndirectShot(s, h.ctx, 0, IndirectShot{508, false, 509, false, 2});
    test::finishShell(s, h.ctx);
    REQUIRE(BattleScreenTestApi::stackChoiceModalOpen(s));
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));
    REQUIRE(BattleScreenTestApi::artilleryQuestionModal(s));
    CHECK_FALSE(s.shellAnimating());
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    const auto& u = s.model().state.units;
    CHECK(u[0].fired);
    CHECK(u[1].hexId == 508);
    CHECK(u[2].hexId == 509);
    CHECK(u[3].hexId != 509);
    CHECK(BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kAttack) == 1);
    CHECK(BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kArtyShellImpact) == 1);
}

TEST_CASE("Changed targets invalidate a pending withdrawal without spending the shot", "[human11]") {
    Harness h(kWeaponTextIndirect);
    auto m = makeArtilleryModel(505, false);
    m.state.units[1].weaponIdx = m.state.units[0].weaponIdx;
    m.state.units[1].formation = 1;
    BattleScreen s(std::move(m), 1);
    enterWithGunSelected(s, h);
    s.devIssueAttack(h.ctx, 5, 9);
    test::finishShell(s, h.ctx);
    REQUIRE(s.artilleryQuestionModalOpen());
    auto& state = BattleScreenTestApi::modelForTest(s).state;
    state.moveUnit(1, 508);
    const auto before = state.units;
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    CHECK_FALSE(s.awaitingArtilleryQuestion());
    CHECK(state.units == before);
}

TEST_CASE("Hotseat shows both artillery questions to the defending player after the impact", "[human11]") {
    Harness h(kWeaponTextIndirect);
    auto m = makeArtilleryModel(505, false);
    m.state.units[1].weaponIdx = m.state.units[0].weaponIdx;
    for (auto& u : m.state.units) {
        u.formation = 1;
        u.stat7 = u.stat8 = u.stat9 = u.stat10 = u.stat11 = 95;
    }
    BattleScreen s(std::move(m), 1);
    enterWithGunSelected(s, h);
    const auto& units = s.model().state.units;
    const int menBefore = units[0].men;
    s.devIssueAttack(h.ctx, 5, 9);
    test::finishShell(s, h.ctx);
    REQUIRE(BattleScreenTestApi::artilleryQuestionModal(s));
    CHECK(BattleScreenTestApi::artilleryQuestionModal(s)->message() == kArtilleryWithdrawalText);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));
    REQUIRE(BattleScreenTestApi::artilleryQuestionModal(s));
    CHECK(BattleScreenTestApi::artilleryQuestionModal(s)->message() == kCounterBatteryText);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    CHECK(units[0].fired);
    CHECK(units[0].men < menBefore);
    CHECK(units[1].supply == 7);
    CHECK(BattleScreenTestApi::devUnitVoiceCount(s, SoundFxAction::kArtyShellImpact) == 1);
}

TEST_CASE("#11: a counter-battery Yes from a two-unit attacker hex brings the stack mate in as A1 through the "
          "screen, from the human defender's answer and from the computer's roll; the mate withdraws on screen "
          "[RE 490e4d, 477711; 49601e..4960b8; 498b21..498b53]",
          "[a1shell]") {
    // The battery (0) and its stack mate (2) share 505, both already withdrawing (+0xac 1). The gun at 509 is
    // predicted to break, so neither slot is checked (48f251) and each resolves from its seed: A0 is forced to
    // rout (the mate still stands on its hex, 4dcaa5), then A1 is admitted on 505 and withdraws, which shows
    // string 29 (498b40..498b53) and queues A1's Retreat clip (498b38). With no A1, neither appears.
    struct Run {
        std::vector<std::string> brk;
        std::vector<std::string> clips;
        bool withdrew = false;
    };
    const auto run = [](bool computerGun, bool yes) {
        Harness h(kWeaponTextIndirect);
        // A side-0 Retreat row on Grass: only an attacker slot's withdrawal can play it.
        test::writeTextFile(h.dir / "SPREAD" / "VIDEO.TXT", test::kVideoText + "1\t0\t9\t2\t0\tRetreat.smk\r\n");
        test::TempDir dir("a1_screen");
        CombatLog log;
        REQUIRE(log.open(dir / "combat.log", "# header"));
        h.ctx.combatLog = &log;
        Run out;
        h.ctx.playClip = [&](const std::string& name) { out.clips.push_back(name); };
        auto m = makeArtilleryModel(505, false, {509}, {505});
        for (UnitRecord& rec : m.set.roster.units) rec.name = "u" + std::to_string(rec.id);
        m.state.aiControlled = {false, computerGun};
        m.state.units[1].weaponIdx = m.state.units[0].weaponIdx;
        // The battery takes the mate's class-4 type: a deployed class-7 gun is re-placed on its own hex.
        m.state.units[0].unitTypeIdx = m.state.units[2].unitTypeIdx;
        for (auto& u : m.state.units) {
            u.formation = 1;
            u.stat7 = u.stat8 = u.stat9 = u.stat10 = u.stat11 = 95;
        }
        m.state.units[1].stat8 = 1;  // the gun's prediction breaks
        m.state.units[0].outcomeCode = m.state.units[2].outcomeCode = 1;
        // The computer stays at 0x6a and answers 0x6b with `yes` (477711..477733: Yes while rand()*100 >> 15 <= 90).
        uint32_t seed = 1;
        if (computerGun) {
            const auto fits = [&](uint32_t sd) {
                StdRng rng(sd);
                if (rng.roll(0, 32767) >= 31458) return false;
                return (rng.roll(0, 32767) * 100 >> 15 <= 90) == yes;
            };
            seed = 0;
            while (seed < 1000 && !fits(seed)) ++seed;
            REQUIRE(seed < 1000);
        }
        BattleScreen s(std::move(m), seed);
        enterWithGunSelected(s, h);
        REQUIRE(s.model().selectedUnit == 0);
        REQUIRE(s.model().state.unitsAt(505).size() == 2);
        s.devIssueAttack(h.ctx, 5, 9);
        test::finishShell(s, h.ctx);
        if (!computerGun) {
            REQUIRE(BattleScreenTestApi::artilleryQuestionModal(s));
            REQUIRE(BattleScreenTestApi::artilleryQuestionModal(s)->message() == kArtilleryWithdrawalText);
            s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));  // the guns stay
            REQUIRE(BattleScreenTestApi::artilleryQuestionModal(s));
            REQUIRE(BattleScreenTestApi::artilleryQuestionModal(s)->message() == kCounterBatteryText);
            s.handleEvent(h.ctx, UiEvent::key(yes ? UiKey::Enter : UiKey::Escape));
        }
        CHECK_FALSE(s.awaitingArtilleryQuestion());
        REQUIRE(s.model().state.units[0].fired);
        for (int i = 0; i < 64; ++i) {  // drain the walks, notices and clips
            test::finishWalks(s, h.ctx);
            if (s.turnModalOpen()) {
                out.withdrew |= BattleScreenTestApi::turnModalText(s).find(kAttackersWithdrewText) != std::string::npos;
                test::pressEnter(s, h.ctx);
            } else {
                s.update(h.ctx, 0.05);
            }
        }
        // BRK labels each attacker slot by secondAttackerIdx (combatLogUnitLabel; "?" for -1).
        for (const std::string& line : test::readLines(dir / "combat.log"))
            if (line.starts_with("BRK|")) out.brk.push_back(line.substr(line.find("|side=")));
        return out;
    };
    using V = std::vector<std::string>;
    for (const bool computerGun : {false, true}) {
        CAPTURE(computerGun);
        const Run yes = run(computerGun, true);
        CHECK(yes.brk == V{"|side=att|unit=0(u1)|outcome=rout|toHex=504",
                           "|side=att|unit=2(u3)|outcome=retreat|toHex=505",
                           "|side=def|unit=1(u2)|outcome=rout|toHex=510"});
        CHECK(yes.withdrew);
        CHECK(std::ranges::count(yes.clips, "Retreat.smk") == 1);
        const Run no = run(computerGun, false);
        CHECK(no.brk == V{"|side=att|unit=0(u1)|outcome=rout|toHex=504", "|side=def|unit=1(u2)|outcome=rout|toHex=510"});
        CHECK_FALSE(no.withdrew);
        CHECK(std::ranges::count(no.clips, "Retreat.smk") == 0);
    }
}
