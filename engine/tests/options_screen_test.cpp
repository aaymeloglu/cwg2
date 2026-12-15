// OptionsScreen (shell/screens/options_screen.h): builds the template-0xbe
// control set at the captured defaults, greys the pre-battle groups, commits a
// local Prefs copy to ctx.prefs + a temp path on Confirm, and discards on
// Escape — returning to whichever select screen opened it (previousPhase()).
#include <catch2/catch_test_macros.hpp>

#include <cmath>

#include "assets/lbm.h"
#include "corpus_util.h"
#include "platform/framebuffer.h"
#include "shell/prefs.h"
#include "shell/screens/options_screen.h"
#include "shell_test_util.h"
#include "ui/dialog_units.h"
#include "ui/font_atlas.h"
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

// Click the center of a control given its template dialog-unit rect, recomputing
// the centered client origin exactly as OptionsScreen does (DialogUnits 6/13 +
// an 18px caption strip). Center-clicking selects a radio option, toggles a
// checkbox, or — on a speed slider sitting at 0 — pages it up by one page.
void clickDu(OptionsScreen& s, AppContext& ctx, int x, int y, int w, int h) {
    DialogUnits u;
    const int clientW = u.toPixelsX(280);
    const int clientH = u.toPixelsY(263);
    const int caption = 18;
    const int ox = (IndexedFramebuffer::kWidth - clientW) / 2;
    const int oy = (IndexedFramebuffer::kHeight - (clientH + caption)) / 2 + caption;
    const int px = ox + u.toPixelsX(x) + u.toPixelsX(w) / 2;
    const int py = oy + u.toPixelsY(y) + u.toPixelsY(h) / 2;
    s.handleEvent(ctx, UiEvent::mouseDown(px, py));
    s.handleEvent(ctx, UiEvent::mouseUp(px, py));
}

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

TEST_CASE("GH #24 fix: every radio group option carries real, non-empty label text") {
    // Every addRadio call used to pass "" for each option's label (the glyph
    // box drew, the text never did -- CHECKBOX labels were unaffected since
    // Checkbox's ctor always took a real label string). Assert against the
    // dialog resource's own text (re/export-resources/dialog_190.txt) so a
    // future edit can't silently reintroduce a blank one.
    Harness h;
    OptionsScreen s;
    s.enter(h.ctx);

    auto checkLabels = [](const RadioGroup* g, std::vector<std::string> expected) {
        REQUIRE(g != nullptr);
        REQUIRE(g->optionCount() == static_cast<int>(expected.size()));
        for (int i = 0; i < g->optionCount(); ++i) {
            CHECK_FALSE(g->label(i).empty());
            CHECK(g->label(i) == expected[static_cast<size_t>(i)]);
        }
    };

    checkLabels(s.difficultyGroup(), {"Beginner", "Intermediate", "Advanced"});
    checkLabels(s.timeLimitGroup(),
                {"none", "5 Min.", "10 min.", "15 min.", "20 min.", "30 min."});
    checkLabels(s.musicGroup(),
                {"No Music", "Historical", "Alternate Renditions", "Random Selections"});
    checkLabels(s.combatGroup(), {"Always", "Never", "Only When I Attack",
                                  "Only When I Defend"});
}

// wideSyntheticFont/narrowSyntheticFont live in shell_test_util.h now
// (hoisted once load_save_screen_test.cpp needed the identical pair) --
// neither exposes OptionsScreen::chromeFont() itself.
using cwg2::test::narrowSyntheticFont;
using cwg2::test::wideSyntheticFont;

TEST_CASE("GH #24/#7 fix: OptionsScreen draws its own chrome with menuFont, not smallFont") {
    // ctx.menuFont gets the WIDE font, ctx.smallFont the NARROW one -- the
    // opposite of which one options_screen.cpp used to prefer. If the screen
    // still picked smallFont (the pre-fix order), the "Options" caption would
    // render at the NARROW font's width; this asserts it renders at the WIDE
    // one's instead.
    Harness h;
    // A real gray ramp -- resolve() needs distinct palette entries to give
    // caption text and its background different indices; PaletteManager's
    // default master is all-black, which would collapse every style role to
    // the same nearest index and make ink undetectable regardless of font.
    std::array<Color, 256> gray{};
    for (int i = 0; i < 256; ++i) gray[i] = {uint8_t(i), uint8_t(i), uint8_t(i)};
    h.ctx.palette.setMaster(gray);
    h.ctx.menuFont = std::make_unique<FontAtlas>(wideSyntheticFont());
    h.ctx.smallFont = std::make_unique<FontAtlas>(narrowSyntheticFont());

    OptionsScreen s;
    s.enter(h.ctx);
    IndexedFramebuffer fb;
    s.render(h.ctx, fb);

    // "Options" (7 chars, no spaces) -- expected ink span under EACH font,
    // per FontAtlas::drawText's plain glyphWidth sum (color-override path,
    // no kerning).
    const int wideWidth = h.ctx.menuFont->textWidth("Options");
    const int narrowWidth = h.ctx.smallFont->textWidth("Options");
    REQUIRE(wideWidth > narrowWidth);  // the two synthetic fonts really do differ

    // Scan the caption strip (same geometry clickDu's own citation uses) for
    // the leftmost/rightmost inked column -- the caption text's own drawn span.
    DialogUnits u;
    const int clientW = u.toPixelsX(280);
    const int clientH = u.toPixelsY(263);
    const int caption = 18;
    const int ox = (IndexedFramebuffer::kWidth - clientW) / 2;
    const int oy = (IndexedFramebuffer::kHeight - (clientH + caption)) / 2 + caption;
    const int textX = ox + 6;
    const int textY = oy - caption + 4;
    int leftInk = -1, rightInk = -1;
    for (int x = textX; x < textX + wideWidth + 10; ++x) {
        bool inkHere = false;
        for (int y = textY; y < textY + 8; ++y)
            if (fb.pixel(x, y) != fb.pixel(textX - 2, textY)) inkHere = true;  // != caption bg
        if (inkHere) {
            if (leftInk < 0) leftInk = x;
            rightInk = x;
        }
    }
    REQUIRE(leftInk >= 0);  // the caption actually drew something
    const int renderedSpan = rightInk - leftInk + 1;
    // Within a few px of the WIDE font's width, and clearly NOT the narrow one's.
    CHECK(renderedSpan > narrowWidth + 5);
    CHECK(std::abs(renderedSpan - wideWidth) <= 3);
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

    // Confirm with nothing changed: the whole commit path (write ctx.prefs,
    // save, route back to the caller) fires and the captured defaults persist.
    // The per-field toggle coverage — that each control's value is actually read
    // into ctx.prefs — is the "every field toggled" case below.
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // Enter = default Confirm

    CHECK(h.rec.lastRequested == GamePhase::CampaignSelect);
    CHECK(std::filesystem::exists(h.ctx.prefsPath));  // saved to the temp path

    const Prefs reloaded = Prefs::load(h.ctx.prefsPath);
    CHECK(reloaded.difficulty == Difficulty::Beginner);
    CHECK(reloaded.music == MusicMode::Historical);
}

TEST_CASE("a held Enter's auto-repeat does not re-commit (no repeated disk write)") {
    TempDir tmp{"options_repeat"};
    Harness h;
    h.rec.cannedPrevious = GamePhase::CampaignSelect;
    h.ctx.prefsPath = tmp / "prefs.ini";

    OptionsScreen s;
    s.enter(h.ctx);

    // A held Enter must not commit: no route back to the caller, no prefs file.
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter, /*shift=*/false, /*isRepeat=*/true));
    CHECK_FALSE(h.rec.lastRequested.has_value());
    CHECK_FALSE(std::filesystem::exists(h.ctx.prefsPath));

    // The genuine press commits (routes back, writes the file).
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter, /*shift=*/false, /*isRepeat=*/false));
    CHECK(h.rec.lastRequested == GamePhase::CampaignSelect);
    CHECK(std::filesystem::exists(h.ctx.prefsPath));
}

TEST_CASE("a toggled control persists through Confirm") {
    TempDir tmp{"options_toggle"};
    Harness h;
    h.prefs.soundFx = true;  // start on
    h.ctx.prefsPath = tmp / "prefs.ini";

    OptionsScreen s;
    s.enter(h.ctx);

    // Sound Effects checkbox is at du(119,148,61,10); toggle it off.
    clickDu(s, h.ctx, 119, 148, 61, 10);

    // The working copy only updates on commit; Enter confirms, then both the
    // shared Prefs and the saved file must show Sound Effects off.
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    CHECK_FALSE(h.prefs.soundFx);                       // committed off
    CHECK_FALSE(Prefs::load(h.ctx.prefsPath).soundFx);  // and persisted
}

TEST_CASE("every field toggled through the dialog lands in ctx.prefs on Confirm") {
    // The commit() field list is duplicated across the Prefs struct, load, save,
    // build, and commit. This case is the guard for the commit() side: it drives
    // every control to a non-default and asserts each value reaches ctx.prefs, so
    // a field added to build/load/save but forgotten in commit() fails loudly.
    TempDir tmp{"options_allfields"};
    Harness h;
    h.ctx.prefsPath = tmp / "prefs.ini";
    // The two greyed groups can't be clicked, so seed them non-default in the
    // input prefs and assert commit preserves them (never clobbers to default).
    h.prefs.timeLimit = TimeLimit::Min15;
    h.prefs.turnSeparators = true;

    OptionsScreen s;
    s.enter(h.ctx);

    // Radios -> a non-default option. Checkboxes -> flipped. Sliders -> paged up.
    clickDu(s, h.ctx, 22, 70, 49, 10);    // Difficulty -> Advanced (idx 2)
    clickDu(s, h.ctx, 183, 55, 77, 10);   // Music -> Random Selections (idx 3)
    clickDu(s, h.ctx, 169, 113, 81, 10);  // Combat report -> Only When I Defend (idx 3)
    clickDu(s, h.ctx, 23, 96, 53, 10);    // Full Visibility  on -> off
    REQUIRE(s.lineOfSightEnabled());
    clickDu(s, h.ctx, 23, 110, 55, 10);   // Line of Sight    off -> on
    clickDu(s, h.ctx, 23, 123, 51, 10);   // Line of Fire     on -> off
    clickDu(s, h.ctx, 119, 148, 61, 10);  // Sound Effects    on -> off
    clickDu(s, h.ctx, 184, 148, 51, 10);  // Video Clips      on -> off
    clickDu(s, h.ctx, 184, 161, 84, 10);  // Auto-Select      off -> on
    clickDu(s, h.ctx, 119, 174, 99, 10);  // Auto-Resolution  on -> off
    clickDu(s, h.ctx, 19, 222, 81, 12);   // Scrolling Speed  0 -> +page
    clickDu(s, h.ctx, 117, 222, 81, 12);  // Movement Speed   0 -> +page

    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // Confirm

    // Every enabled field's new value made it through commit into ctx.prefs.
    const Prefs& p = h.prefs;
    CHECK(p.difficulty == Difficulty::Advanced);
    CHECK(p.music == MusicMode::Random);
    CHECK(p.combatReport == CombatReport::OnlyDefend);
    CHECK_FALSE(p.fullVisibility);
    CHECK_FALSE(p.lineOfFire);
    CHECK_FALSE(p.soundFx);
    CHECK_FALSE(p.videoClips);
    CHECK(p.autoSelectNextUnit);
    CHECK_FALSE(p.autoResolutionSwitching);
    CHECK(p.scrollSpeed > 0);
    CHECK(p.moveSpeed > 0);
    CHECK(p.lineOfSight);
    // Greyed groups carried through untouched.
    CHECK(p.timeLimit == TimeLimit::Min15);
    CHECK(p.turnSeparators);

    // And the same reaches disk, so nothing is lost between commit and save.
    const Prefs disk = Prefs::load(h.ctx.prefsPath);
    CHECK(disk.difficulty == Difficulty::Advanced);
    CHECK(disk.scrollSpeed == p.scrollSpeed);
    CHECK(disk.moveSpeed == p.moveSpeed);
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

TEST_CASE("Parchment Options draws the bundled paper without moving controls", "[dialog-theme]") {
    TempDir tmp{"options_parchment"};
    Harness h;
    h.ctx.prefsPath = tmp / "prefs.ini";
    h.ctx.paths = test::bundledGamePaths();
    h.ctx.menuFont = std::make_unique<FontAtlas>(narrowSyntheticFont());
    const auto paper = loadLbm(h.ctx.paths.picsDir() / "PANEL.LBM");
    OptionsScreen s;
    s.enter(h.ctx);
    IndexedFramebuffer fb;
    s.render(h.ctx, fb);
    CHECK(&h.ctx.dialogStyle() == &h.ctx.style);
    const auto classic = fb.pixel(100, 50);

    h.prefs.parchmentDialogs = true;
    OptionsScreen themed;
    themed.enter(h.ctx);
    themed.render(h.ctx, fb);
    CHECK(themed.controlCount() == s.controlCount());
    CHECK(fb.pixel(100, 50) != classic);

    // The left margin is clear of caption and controls. Compare it directly
    // to PANEL.LBM, mapped into the setup screen's BACKDRP5 palette.
    const int left = (IndexedFramebuffer::kWidth - DialogUnits{}.toPixelsX(280)) / 2 - 18;
    const int top = (IndexedFramebuffer::kHeight - DialogUnits{}.toPixelsY(263) - 18) / 2;
    for (int y = 50; y < 80; ++y) {
        const int src = (64 + y - top - 2) * paper.width + 32 + 100 - left - 2;
        CHECK(fb.pixel(100, y) == nearestIndex(h.ctx.palette.master(), paper.palette[paper.pixels.at(src)]));
    }

    clickDu(themed, h.ctx, 119, 148, 61, 10);  // Sound Effects
    clickDu(themed, h.ctx, 224, 221, 37, 15);  // Confirm
    const Prefs saved = Prefs::load(h.ctx.prefsPath);
    CHECK_FALSE(saved.soundFx);
    CHECK(saved.parchmentDialogs);
}

TEST_CASE("Parchment follows the screen palette and falls back if art is missing", "[dialog-theme]") {
    Harness h;
    h.prefs.parchmentDialogs = true;
    SECTION("custom data without PANEL.LBM") {
        TempDir tmp{"options_no_paper"};
        h.ctx.paths.root = tmp / "empty";
        CHECK(&h.ctx.dialogStyle() == &h.ctx.style);
    }
    SECTION("a new palette remaps the same cached texture") {
        h.ctx.paths = test::bundledGamePaths();
        IndexedFramebuffer fb;
        for (int index : {8, 23}) {
            std::array<Color, 256> pal{};
            pal[index] = {215, 163, 67};
            h.ctx.palette.setMaster(pal);
            fb.clear(42);
            h.ctx.dialogStyle().drawPanel(fb, {10, 10, 320, 180});
            CHECK(fb.pixel(12, 12) == index);
            CHECK(fb.pixel(327, 187) == index);
            CHECK(fb.pixel(330, 20) == 42);
        }
    }
}
