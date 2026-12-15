#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "battle_screen_test_util.h"
#include "shell/sfx_player.h"
#include "ui/dialog_units.h"

using namespace cwg2;

namespace {
struct BattleOptionsFixture {
    test::Harness h;
    Prefs prefs;
    AppContext& ctx = h.ctx;
    BattleScreen screen{test::makeTestModel()};

    BattleOptionsFixture() {
        test::installMenuFont(ctx);
        ctx.prefs = &prefs;
        ctx.prefsPath = h.dir / "battle.ini";
    }

    void click(int x, int y) {
        DialogUnits du;
        const int px = (IndexedFramebuffer::kWidth - du.toPixelsX(280)) / 2 + du.toPixelsX(x);
        const int py = (IndexedFramebuffer::kHeight - du.toPixelsY(263) - 18) / 2 + 18 + du.toPixelsY(y);
        screen.handleEvent(ctx, UiEvent::mouseDown(px, py));
        screen.handleEvent(ctx, UiEvent::mouseUp(px, py));
    }

    void begin() {
        screen.enter(ctx);
        screen.handleEvent(ctx, UiEvent::key(UiKey::Enter));
    }
};
}  // namespace

TEST_CASE("File Options keeps the live battle and locks setup rules", "[battle-options]") {
    BattleOptionsFixture f;
    auto& s = f.screen;
    SfxPlayer sfx(f.h.dir / "SOUND");
    f.ctx.sfx = &sfx;
    s.enter(f.ctx);
    s.handleEvent(f.ctx, UiEvent::ctrl('O'));
    CHECK_FALSE(s.overlayOpen());
    s.handleEvent(f.ctx, UiEvent::key(UiKey::Enter));
    const auto selection = s.model().selectedUnit;
    REQUIRE(s.menuBar().enabled(0x9cd5));
    REQUIRE(test::clickMenuItem(s, f.ctx, 0x9cd5));
    REQUIRE(s.overlayOpen());
    const int col = s.camera()->scrollCol();
    s.handleEvent(f.ctx, UiEvent::key(UiKey::Right));
    s.update(f.ctx, 1);
    CHECK(s.camera()->scrollCol() == col);
    f.click(28, 73);    // Advanced
    f.click(29, 100);   // Full Visibility
    f.click(29, 127);   // Line of Fire
    f.click(66, 178);   // Time limit
    f.click(126, 165);  // Turn Separators
    f.click(131, 46);   // No Music
    CHECK(f.prefs.music == MusicMode::None);
    f.click(125, 151);  // Sound Effects
    CHECK_FALSE(sfx.enabled());
    f.click(131, 117);  // Never
    f.click(200, 151);  // Video clips
    f.click(200, 166);  // Auto-select
    f.click(243, 228);  // Confirm
    REQUIRE_FALSE(s.overlayOpen());
    CHECK(s.model().selectedUnit == selection);
    const auto saved = Prefs::load(f.ctx.prefsPath);
    CHECK(saved.difficulty == Difficulty::Beginner);
    CHECK(saved.fullVisibility);
    CHECK(saved.lineOfFire);
    CHECK(saved.timeLimit == TimeLimit::None);
    CHECK_FALSE(saved.turnSeparators);
    CHECK(saved.autoSelectNextUnit);
    CHECK_FALSE(saved.videoClips);
    CHECK_FALSE(saved.soundFx);
    CHECK(saved.combatReport == CombatReport::Never);
    s.handleEvent(f.ctx, UiEvent::ctrl('O'));
    REQUIRE(s.overlayOpen());
    f.click(125, 151);
    s.handleEvent(f.ctx, UiEvent::key(UiKey::Escape));
    CHECK_FALSE(s.overlayOpen());
    CHECK(sfx.enabled());
    CHECK(Prefs::load(f.ctx.prefsPath).soundFx);
}

TEST_CASE("Combat report choice filters the final table independently of earlier notices", "[battle-options]") {
    for (bool ai : {false, true}) {
        for (auto mode : {CombatReport::Always, CombatReport::Never, CombatReport::OnlyAttack, CombatReport::OnlyDefend}) {
            CAPTURE(ai, int(mode));
            test::Harness h;
            Prefs prefs;
            prefs.combatReport = mode;
            h.ctx.prefs = &prefs;
            auto model = test::makeTestModel();
            model.state.aiControlled[model.state.currentSide] = ai;
            BattleScreen s(std::move(model));
            s.enter(h.ctx);
            s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
            AttackResult r;
            r.ok = true;
            r.attackerIdx = 0;
            r.defenderIdx = 1;
            r.defenderRetreated = true;
            r.defenderBreaks = {{1, CombatOutcomeKind::kRetreat, 1011}};
            s.presentAttackResult(h.ctx, r);
            if (!ai) {  // Only the human attacker sees the retreat (audience 3).
                REQUIRE(s.turnModalOpen());
                s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
            }
            const bool show = mode == CombatReport::Always ||
                              mode == (ai ? CombatReport::OnlyDefend : CombatReport::OnlyAttack);
            CHECK(s.turnModalOpen() == show);
        }
    }
}

TEST_CASE("Movement and scrolling use the options delays during play", "[battle-options]") {
    BattleOptionsFixture f;
    f.begin();
    auto& s = f.screen;
    s.handleEvent(f.ctx, UiEvent::ctrl('O'));
    REQUIRE(s.overlayOpen());
    f.click(60, 227);
    f.click(159, 227);
    s.handleEvent(f.ctx, UiEvent::key(UiKey::Enter));
    CHECK(f.prefs.moveSpeed == 10);
    CHECK(f.prefs.scrollSpeed == 10);
    s.handleEvent(f.ctx, UiEvent::mouseMove(639, 200));
    const int start = s.camera()->scrollCol();
    s.update(f.ctx, .001);
    CHECK(s.camera()->scrollCol() == start + 1);
    s.update(f.ctx, .005);
    CHECK(s.camera()->scrollCol() == start + 1);
    s.update(f.ctx, .006);
    CHECK(s.camera()->scrollCol() == start + 2);
    REQUIRE(s.devIssueMove(5, 7).ok);
    const auto voice = BattleScreenTestApi::devLastWalkVoice(s);
    REQUIRE(voice);
    const double duration = 2 * (kMoveStepSeconds + 16 * .01);
    CHECK(voice->second == Catch::Approx(duration));
    f.prefs.moveSpeed = 0;  // already playing, should finish on the voice's original timeline
    s.update(f.ctx, duration - .01);
    CHECK(s.moveAnimating());
    s.update(f.ctx, .02);
    CHECK_FALSE(s.moveAnimating());
}

TEST_CASE("#296 a slow diagonal walk holds each four-pixel point and its voice", "[battle-options]") {
    BattleOptionsFixture f;
    f.prefs.moveSpeed = Prefs::kMaxSpeed;
    f.begin();
    REQUIRE(f.screen.devIssueMove(6, 5).ok);  // 505 -> 605: +53, +30
    const auto voice = BattleScreenTestApi::devLastWalkVoice(f.screen);
    REQUIRE(voice);
    const double seconds = kMoveStepSeconds + 15 * .150;
    CHECK(voice->second == Catch::Approx(seconds));

    MoveAnimation walk;
    walk.originHex = 505;
    walk.path = {605};
    walk.durations = {seconds};
    const auto point = [&](double frame) {
        walk.elapsed = frame * seconds / 15;
        return walk.offset(*f.screen.camera());
    };
    CHECK(point(.99).x == 0);
    CHECK(point(1.1).x == 4);
    CHECK(point(1.9).y == 0);
    CHECK(point(2.1).y == 4);
    CHECK(point(14.9).x == 56);  // final sample overshoots by three, then the unit snaps to 605
    CHECK(point(14.9).y == 28);
    f.screen.update(f.ctx, seconds - .01);
    CHECK(f.screen.moveAnimating());
    f.screen.update(f.ctx, .02);
    CHECK_FALSE(f.screen.moveAnimating());
}

TEST_CASE("Changing either speed preserves the other speed in battle and on disk", "[battle-options]") {
    BattleOptionsFixture f;
    f.prefs.moveSpeed = 4;
    f.begin();
    auto change = [&](int x, int scroll, int move) {
        f.screen.handleEvent(f.ctx, UiEvent::ctrl('O'));
        REQUIRE(f.screen.overlayOpen());
        f.click(x, 227);
        f.screen.handleEvent(f.ctx, UiEvent::key(UiKey::Enter));
        CHECK(f.prefs.scrollSpeed == scroll);
        CHECK(f.prefs.moveSpeed == move);
        const auto saved = Prefs::load(f.ctx.prefsPath);
        CHECK(saved.scrollSpeed == scroll);
        CHECK(saved.moveSpeed == move);
    };
    change(96, 1, 4);  // #340 would produce 150 and 0
    change(159, 1, 14);
}

TEST_CASE("The speed control jumps to its endpoint at 100 and throttles repeated keys", "[battle-options]") {
    BattleOptionsFixture f;
    f.prefs.scrollSpeed = 99;
    f.begin();
    auto& s = f.screen;
    s.handleEvent(f.ctx, UiEvent::ctrl('O'));
    f.click(96, 227);
    s.handleEvent(f.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(f.prefs.scrollSpeed == 150);
    const int start = s.camera()->scrollCol();
    s.handleEvent(f.ctx, UiEvent::key(UiKey::Right));
    s.handleEvent(f.ctx, UiEvent::key(UiKey::Right, false, true));
    CHECK(s.camera()->scrollCol() == start + 1);
    s.update(f.ctx, .151);
    s.handleEvent(f.ctx, UiEvent::key(UiKey::Right, false, true));
    CHECK(s.camera()->scrollCol() == start + 2);
}

TEST_CASE("#263: the configured clock starts after handover and expires once into bulk resupply", "[timer263]") {
    for (bool dismiss : {false, true}) {
        CAPTURE(dismiss);
        BattleOptionsFixture f;
        f.prefs.timeLimit = TimeLimit::Min5;
        auto& s = f.screen;
        s.enter(f.ctx);
        s.update(f.ctx, 400);
        REQUIRE(s.turnModalOpen());
        CHECK(BattleScreenTestApi::turnModalText(s) == s.turnModalMessage());
        s.handleEvent(f.ctx, UiEvent::key(UiKey::Enter));
        CHECK(s.windowTitle(f.ctx).ends_with(" 5:00"));
        s.update(f.ctx, 241);
        CHECK(s.windowTitle(f.ctx).ends_with("  :59"));
        s.update(f.ctx, 59.5);
        CHECK_FALSE(s.turnModalOpen());
        CHECK(s.windowTitle(f.ctx).ends_with("  :00"));
        s.update(f.ctx, 0.5);
        REQUIRE(s.turnModalOpen());
        CHECK(BattleScreenTestApi::turnModalText(s) == "Time just ran out.");
        CHECK(BattleScreenTestApi::turnModalTitle(s) == "Question?");
        CHECK(s.windowTitle(f.ctx).ends_with(" 0:00"));
        CHECK_FALSE(s.resupplyModalOpen());
        if (dismiss) s.handleEvent(f.ctx, UiEvent::key(UiKey::Enter));
        else {
            s.update(f.ctx, 29.5);
            REQUIRE(s.turnModalOpen());
            s.update(f.ctx, 0.5);
        }
        REQUIRE(s.resupplyModalOpen());
        s.handleEvent(f.ctx, UiEvent::key(UiKey::Escape));
        REQUIRE(s.resupplyModalOpen());
        s.update(f.ctx, 400);
        CHECK(s.resupplyModalOpen());
        test::pressEnter(s, f.ctx);
        REQUIRE(s.model().state.currentSide == 1);
        REQUIRE(s.turnModalOpen());
        test::pressEnter(s, f.ctx);
        CHECK(s.windowTitle(f.ctx).ends_with(" 5:00"));
    }
}

TEST_CASE("#263: no limit waits forever and the longest choice is thirty minutes", "[timer263]") {
    BattleOptionsFixture f;
    SECTION("no limit") {
        f.begin();
        f.screen.update(f.ctx, 3600);
        CHECK_FALSE(f.screen.turnModalOpen());
        CHECK_FALSE(f.screen.resupplyModalOpen());
        CHECK(f.screen.model().state.currentSide == 0);
    }
    SECTION("a dialog stays in control until dismissed") {
        f.prefs.timeLimit = TimeLimit::Min30;
        f.begin();
        CHECK(f.screen.windowTitle(f.ctx).ends_with("30:00"));
        f.screen.handleEvent(f.ctx, UiEvent::ctrl('O'));
        REQUIRE(f.screen.overlayOpen());
        f.screen.update(f.ctx, 1801);
        CHECK(f.screen.overlayOpen());
        f.screen.handleEvent(f.ctx, UiEvent::key(UiKey::Escape));
        f.screen.update(f.ctx, 0.01);
        REQUIRE(f.screen.turnModalOpen());
        CHECK(BattleScreenTestApi::turnModalText(f.screen) == "Time just ran out.");
    }
    SECTION("computer expiry advances without a question") {
        f.prefs.timeLimit = TimeLimit::Min10;
        BattleScreenTestApi::setAiSide(f.screen, 0, true);
        f.screen.enter(f.ctx);
        f.screen.update(f.ctx, 601);
        CHECK(f.screen.model().state.currentSide == 1);
        CHECK_FALSE(f.screen.resupplyModalOpen());
        CHECK(BattleScreenTestApi::turnModalText(f.screen) == f.screen.turnModalMessage());
    }
}
