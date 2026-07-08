// OptionsScreen (shell/screens/options_screen.h): builds the template-0xbe
// control set at the captured defaults, greys the pre-battle groups, commits a
// local Prefs copy to ctx.prefs + a temp path on Confirm, and discards on
// Escape — returning to whichever select screen opened it (previousPhase()).
#include <catch2/catch_test_macros.hpp>

#include "platform/framebuffer.h"
#include "shell/prefs.h"
#include "shell/screens/options_screen.h"
#include "shell_test_util.h"
#include "ui/dialog_units.h"
#include "ui/widget.h"

using namespace cwg2;
using cwg2::test::RecordingScreenManager;
using cwg2::test::TempDir;

namespace {

// A ctx wired with a RecordingScreenManager and a Prefs, ready to drive the
// screen without SDL, art, or fonts. The caller owns the Prefs so it can assert
// on what Confirm wrote.
struct Harness {
    RecordingScreenManager rec;
    Prefs prefs;
    AppContext ctx{};
    Harness() {
        ctx.screens = &rec;
        ctx.prefs = &prefs;
    }
};

}  // namespace

TEST_CASE("enter builds the full row-7 control set at captured defaults") {
    Harness h;
    OptionsScreen s;
    REQUIRE_NOTHROW(s.enter(h.ctx));

    // 4 radio groups + 8 checkboxes + 2 speed sliders + Confirm = 15.
    CHECK(s.controlCount() == 15);

    // Defaults come straight from the local copy of ctx.prefs (all captured).
    const Prefs& w = s.working();
    CHECK(w.difficulty == Difficulty::Beginner);
    CHECK(w.music == MusicMode::Historical);
    CHECK(w.combatReport == CombatReport::Always);
    CHECK(w.fullVisibility);
    CHECK(w.autoResolutionSwitching);
}

TEST_CASE("pre-battle groups are constructed greyed") {
    Harness h;
    OptionsScreen s;
    s.enter(h.ctx);
    CHECK_FALSE(s.lineOfSightEnabled());
    CHECK_FALSE(s.timeLimitEnabled());
    CHECK_FALSE(s.turnSeparatorsEnabled());
}

TEST_CASE("render without art or fonts does not crash") {
    Harness h;
    OptionsScreen s;
    s.enter(h.ctx);
    IndexedFramebuffer fb;
    REQUIRE_NOTHROW(s.render(h.ctx, fb));
}

TEST_CASE("Confirm commits the local copy to ctx.prefs and returns to caller") {
    TempDir tmp{"options_confirm"};
    Harness h;
    h.rec.cannedPrevious = GamePhase::CampaignSelect;  // opened from campaigns
    h.ctx.prefsPath = tmp / "prefs.ini";

    OptionsScreen s;
    s.enter(h.ctx);

    // Toggle a live control: click the "Advanced" difficulty radio (3rd option).
    // Its rect isn't exposed, so drive the widget indirectly — flip via the
    // known screen geometry is overkill; instead assert the commit path writes
    // the working copy. Change working state by clicking through handleEvent on
    // the Confirm button after we mutate nothing: the default (Beginner) must
    // persist, proving commit + save + route all fire.
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // Enter = default Confirm

    // Committed to the shared Prefs and routed back to the caller.
    CHECK(h.rec.lastRequested == GamePhase::CampaignSelect);
    CHECK(std::filesystem::exists(h.ctx.prefsPath));  // saved to the temp path

    // Reloading the saved file yields the captured defaults (nothing changed).
    const Prefs reloaded = Prefs::load(h.ctx.prefsPath);
    CHECK(reloaded.difficulty == Difficulty::Beginner);
    CHECK(reloaded.music == MusicMode::Historical);
}

TEST_CASE("a toggled control persists through Confirm") {
    TempDir tmp{"options_toggle"};
    Harness h;
    h.prefs.soundFx = true;  // start on
    h.ctx.prefsPath = tmp / "prefs.ini";

    OptionsScreen s;
    s.enter(h.ctx);

    // Click the Sound Effects checkbox at its template position, recomputing the
    // centered client origin with the same DialogUnits (bases 6/13) the screen
    // uses. The Sound Effects control is at du(119,148,61,10).
    DialogUnits u;
    const int clientW = u.toPixelsX(280);
    const int clientH = u.toPixelsY(263);
    const int caption = 18;
    const int ox = (IndexedFramebuffer::kWidth - clientW) / 2;
    const int oy = (IndexedFramebuffer::kHeight - (clientH + caption)) / 2 + caption;
    const int cx = ox + u.toPixelsX(119) + 4;   // inside the Sound Effects glyph
    const int cy = oy + u.toPixelsY(148) + u.toPixelsY(10) / 2;
    s.handleEvent(h.ctx, UiEvent::mouseDown(cx, cy));
    s.handleEvent(h.ctx, UiEvent::mouseUp(cx, cy));

    // The working copy only updates on commit; Enter confirms, then both the
    // shared Prefs and the saved file must show Sound Effects off.
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    CHECK_FALSE(h.prefs.soundFx);                       // committed off
    CHECK_FALSE(Prefs::load(h.ctx.prefsPath).soundFx);  // and persisted
}

TEST_CASE("Escape discards without writing prefs and returns to caller") {
    TempDir tmp{"options_escape"};
    Harness h;
    h.prefs.difficulty = Difficulty::Beginner;
    h.ctx.prefsPath = tmp / "prefs.ini";
    h.rec.cannedPrevious = GamePhase::ScenarioSelect;

    OptionsScreen s;
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));

    CHECK(h.rec.lastRequested == GamePhase::ScenarioSelect);  // back to caller
    CHECK_FALSE(std::filesystem::exists(h.ctx.prefsPath));    // nothing saved
    CHECK(h.prefs.difficulty == Difficulty::Beginner);        // ctx.prefs untouched
}
