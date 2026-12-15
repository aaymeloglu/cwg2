#include <catch2/catch_test_macros.hpp>

#include <filesystem>

#include "corpus_util.h"
#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "platform/framebuffer.h"
#include "shell/screens/list_skins.h"
#include "shell/screens/scenario_select_screen.h"
#include "shell/screens/select_common.h"
#include "shell_test_util.h"
#include "ui/font_atlas.h"  // kMenuFontSpec (instruction-panel fit test)
#include "ui/widget.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::test::corpusDataRoot;
using cwg2::test::RecordingScreenManager;

namespace {

fs::path corpusRoot() { return corpusDataRoot() / "CWG2DATA"; }

bool haveCorpus() {
    return fs::exists(corpusRoot() / "PICS" / "BACKDRP5.LBM") &&
           fs::exists(corpusRoot() / "SCENARIO");
}

// A complete left click at the centre of a control.
void clickAt(ScenarioSelectScreen& s, AppContext& ctx, const Rect& r) {
    s.handleEvent(ctx, UiEvent::mouseDown(r.x + r.w / 2, r.y + r.h / 2));
    s.handleEvent(ctx, UiEvent::mouseUp(r.x + r.w / 2, r.y + r.h / 2));
}

// Parchment content metrics the migrated ListBox hit-tests against, taken from
// the skin (Task 22 FIX: rows sit below the baked inner-frame top and left of
// the scroll channel, so these derive from the recessed area, not the gold frame
// inset). Both wells share the same geometry, so one set covers both.
constexpr int kRowH = WellListSkin::kRowHeight;
constexpr int kGutter = WellListSkin::kGutter;
constexpr int kCTop = ParchmentListSkin::kContentTop;
constexpr int kCBot = ParchmentListSkin::kContentBot;
const int kVisible =
    (ScenarioSelectScreen::wellRect(true).h - kCTop - kCBot) / kRowH;

// The centre of the first visible row of a well (just below the recessed frame
// top, level with the up-arrow box).
void clickFirstRow(ScenarioSelectScreen& s, AppContext& ctx, bool historical) {
    const Rect w = ScenarioSelectScreen::wellRect(historical);
    s.handleEvent(ctx, UiEvent::mouseDown(w.x + 30, w.y + kCTop + 3));
}

}  // namespace

// --- Geometry ---------------------------------------------------------------

// --- Instruction-panel fit (Task 22) ---------------------------------------
// The 7-line welcome paragraph must fit inside the 79px gold panel so the last
// line never spills onto the parchment (the bug this layout helper fixes). The
// panel height and line count are the same on both select screens; the font is
// the menu/body font.
TEST_CASE("instruction paragraph fits within the 79px gold panel") {
    const int kPanelH = 79;  // STARTJ's instruction panel graphic (both screens)
    const int kLines = 7;    // kInstructions[] on both select screens
    const int fontH = kMenuFontSpec.cellHeight;
    const parchment::InstructionLayout lay =
        parchment::instructionLayout(kPanelH, fontH, kLines);
    CHECK(lay.topInset >= 0);
    CHECK(lay.pitch >= fontH);  // lines don't overlap
    // The load-bearing invariant: the whole block stays inside the panel.
    CHECK(lay.topInset + (kLines - 1) * lay.pitch + fontH <= kPanelH);
}

// The helper must keep its fit guarantee even for a pathologically tall font /
// many lines, where it has to tighten the pitch below the comfortable default.
TEST_CASE("instruction layout tightens to fit and never overlaps unfittably") {
    for (int panelH : {40, 79, 120}) {
        for (int fontH : {6, 8, 9, 12}) {
            for (int lines : {2, 5, 7, 10}) {
                const auto lay = parchment::instructionLayout(panelH, fontH, lines);
                CHECK(lay.topInset >= 0);
                // Fits AND never overlaps whenever the raw stack of single-height
                // lines could fit — the tighten path must still keep pitch >=
                // fontH in that regime.
                if (fontH * lines <= panelH) {
                    CHECK(lay.pitch >= fontH);
                    CHECK(lay.topInset + (lines - 1) * lay.pitch + fontH <= panelH);
                }
            }
        }
    }
}

TEST_CASE("button and flag geometry is stable and bounded") {
    CHECK(ScenarioSelectScreen::buttonRect(kBtnOptions).w == 86);
    CHECK(ScenarioSelectScreen::buttonRect(kBtnBack).w == 86);
    CHECK(ScenarioSelectScreen::buttonRect(kBtnStart).w == 86);
    CHECK(ScenarioSelectScreen::buttonRect(0).w == 0);   // out of range
    CHECK(ScenarioSelectScreen::buttonRect(99).w == 0);
    // The two wells sit left and right; the flags top-left and top-right.
    CHECK(ScenarioSelectScreen::wellRect(true).x <
          ScenarioSelectScreen::wellRect(false).x);
    CHECK(ScenarioSelectScreen::flagRectConfederate().x <
          ScenarioSelectScreen::flagRectUnion().x);
    // Stage 39 D1: the Confederate flag's left edge sits at x=70 (oracle captures 04/10, pins-screens).
    CHECK(ScenarioSelectScreen::flagRectConfederate().x == 70);
}

// --- No corpus: never crashes, raises a notice, lists stay empty ------------

TEST_CASE("enter without a corpus shows a notice and does not crash") {
    AppContext ctx{};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    ScenarioSelectScreen s;

    REQUIRE_NOTHROW(s.enter(ctx));
    CHECK(rec.noticeShown);  // missing BACKDRP5.LBM surfaced
    CHECK(s.historicalCount() == 0);
    CHECK(s.alternateCount() == 0);

    IndexedFramebuffer fb;
    REQUIRE_NOTHROW(s.render(ctx, fb));  // renders over black, no font, no crash
}

// --- Routing / gating (corpus-free) -----------------------------------------

TEST_CASE("Scenario selection captures the painted flag or plate until release", "[select-controls]") {
    AppContext ctx{};
    ctx.paths = cwg2::test::bundledGamePaths();
    RecordingScreenManager rec;
    ctx.screens = &rec;
    ScenarioSelectScreen s;
    s.enter(ctx);
    s.handleEvent(ctx, UiEvent::mouseDown(515, 56));
    CHECK(s.side() == ArmySide::None);
    s.handleEvent(ctx, UiEvent::mouseUp(473, 20));  // transparent inside the Union slot
    CHECK(s.side() == ArmySide::None);
    clickAt(s, ctx, ScenarioSelectScreen::flagRectUnion());
    CHECK(s.side() == ArmySide::Union);
    s.handleEvent(ctx, UiEvent::mouseDown(96, 398));  // Options
    CHECK_FALSE(rec.lastRequested);
    s.handleEvent(ctx, UiEvent::mouseUp(96, 430));  // over Back
    CHECK_FALSE(rec.lastRequested);
    s.handleEvent(ctx, UiEvent::mouseDown(96, 398));
    s.handleEvent(ctx, UiEvent::mouseUp(96, 398));
    CHECK(rec.lastRequested == GamePhase::Options);
}

TEST_CASE("BACK routes to the main menu") {
    AppContext ctx{};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    ScenarioSelectScreen s;
    s.enter(ctx);

    clickAt(s, ctx, ScenarioSelectScreen::buttonRect(kBtnBack));
    CHECK(rec.lastRequested == GamePhase::MainMenu);
}

TEST_CASE("Escape also routes to the main menu (BACK)") {
    AppContext ctx{};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    ScenarioSelectScreen s;
    s.enter(ctx);

    s.handleEvent(ctx, UiEvent::key(UiKey::Escape));
    CHECK(rec.lastRequested == GamePhase::MainMenu);
}

TEST_CASE("OPTIONS routes to the options phase") {
    AppContext ctx{};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    ScenarioSelectScreen s;
    s.enter(ctx);

    clickAt(s, ctx, ScenarioSelectScreen::buttonRect(kBtnOptions));
    CHECK(rec.lastRequested == GamePhase::Options);
}

TEST_CASE("START with nothing selected pops the validation modal, does not route") {
    AppContext ctx{};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    ScenarioSelectScreen s;
    s.enter(ctx);

    clickAt(s, ctx, ScenarioSelectScreen::buttonRect(kBtnStart));
    CHECK_FALSE(rec.lastRequested.has_value());  // no phase change
    CHECK(rec.noticeShown);                      // modal instead of silent ignore
    // Verbatim owner capture (strings.txt id 0082074e).
    CHECK(rec.noticeText ==
          "Sir, you must choose a Flag and a Scenario before starting.\n"
          "Make sure the Options are to your liking,\n"
          "as some can only be set before the battle.");
    CHECK(s.statusText() == "Select A Historical Battle");
}

// --- Corpus-gated: real lists, split, selection, flags, START ----------------

TEST_CASE("corpus: lists split on the historical flag and total 213",
          "[corpus]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());

    AppContext ctx{};
    ctx.paths = GameDataPaths{corpusRoot()};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    ScenarioSelectScreen s;
    s.enter(ctx);

    // Independently recompute the expected split from the same loader.
    Listing<ScenarioListEntry> listing = listScenarios(ctx.paths);
    int expHist = 0, expAlt = 0;
    for (const ScenarioListEntry& e : listing.entries)
        (e.info.historical != 0 ? expHist : expAlt)++;

    CHECK(listing.problems.empty());          // a clean corpus shows no notice
    CHECK_FALSE(rec.noticeShown);
    CHECK(s.historicalCount() == expHist);
    CHECK(s.alternateCount() == expAlt);
    CHECK(s.historicalCount() + s.alternateCount() == 213);
    CHECK(expHist > 0);
    CHECK(expAlt > 0);
}

TEST_CASE("corpus: selecting in one list clears the other", "[corpus]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());

    AppContext ctx{};
    ctx.paths = GameDataPaths{corpusRoot()};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    ScenarioSelectScreen s;
    s.enter(ctx);

    clickFirstRow(s, ctx, /*historical=*/true);
    CHECK(s.selectedRow() >= 0);
    CHECK(s.selectionIsHistorical());
    CHECK(s.statusText() == "Choose Which Army You Will Command");

    clickFirstRow(s, ctx, /*historical=*/false);
    CHECK(s.selectedRow() >= 0);
    CHECK_FALSE(s.selectionIsHistorical());  // selection moved to the other list
}

TEST_CASE("corpus: the gold panel shows the selected battle's description",
          "[corpus]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());

    AppContext ctx{};
    ctx.paths = GameDataPaths{corpusRoot()};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    ScenarioSelectScreen s;
    s.enter(ctx);

    // No selection → the static welcome text (an empty description seam).
    CHECK(s.selectedDescription().empty());
    // Selecting a battle surfaces its blurb, which render swaps into the panel.
    clickFirstRow(s, ctx, /*historical=*/true);
    REQUIRE(s.selectedRow() == 0);
    CHECK_FALSE(s.selectedDescription().empty());
}

TEST_CASE("corpus: keyboard navigation clamps at both ends", "[corpus]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());

    AppContext ctx{};
    ctx.paths = GameDataPaths{corpusRoot()};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    ScenarioSelectScreen s;
    s.enter(ctx);
    REQUIRE(s.historicalCount() > 2);  // nav needs a few rows to move through

    // From no selection, Down lands on the top row of the (default) historical
    // list.
    s.handleEvent(ctx, UiEvent::key(UiKey::Down));
    CHECK(s.selectionIsHistorical());
    CHECK(s.selectedRow() == 0);

    // Regression: Up at row 0 HOLDS at 0. It used to pass -1 into select() and
    // clear the selection (the low bound wasn't clamped).
    s.handleEvent(ctx, UiEvent::key(UiKey::Up));
    CHECK(s.selectedRow() == 0);
    s.handleEvent(ctx, UiEvent::key(UiKey::PageUp));  // also clamps, not clears
    CHECK(s.selectedRow() == 0);

    // Down advances by one.
    s.handleEvent(ctx, UiEvent::key(UiKey::Down));
    CHECK(s.selectedRow() == 1);

    // End jumps to the last row; Down / PageDown past it hold there.
    const int last = s.historicalCount() - 1;
    s.handleEvent(ctx, UiEvent::key(UiKey::End));
    CHECK(s.selectedRow() == last);
    s.handleEvent(ctx, UiEvent::key(UiKey::Down));
    CHECK(s.selectedRow() == last);
    s.handleEvent(ctx, UiEvent::key(UiKey::PageDown));
    CHECK(s.selectedRow() == last);

    // Home returns to the top.
    s.handleEvent(ctx, UiEvent::key(UiKey::Home));
    CHECK(s.selectedRow() == 0);
}

TEST_CASE("corpus: START with a battle but no side stays put and asks for army",
          "[corpus]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());

    AppContext ctx{};
    ctx.paths = GameDataPaths{corpusRoot()};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    ScenarioSelectScreen s;
    s.enter(ctx);

    s.handleEvent(ctx, UiEvent::key(UiKey::Down));  // select row 0, no side
    REQUIRE(s.selectedRow() >= 0);
    REQUIRE(s.side() == ArmySide::None);

    clickAt(s, ctx, ScenarioSelectScreen::buttonRect(kBtnStart));
    CHECK_FALSE(rec.lastRequested.has_value());  // no phase change
    CHECK(rec.noticeShown);  // a battle but no flag still misses the "both" gate
    CHECK(s.statusText() == "Choose Which Army You Will Command");
}

TEST_CASE("corpus: a click in the well's bottom dead zone selects nothing",
          "[corpus]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());

    AppContext ctx{};
    ctx.paths = GameDataPaths{corpusRoot()};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    ScenarioSelectScreen s;
    s.enter(ctx);

    const Rect w = ScenarioSelectScreen::wellRect(true);
    // Below the last visible row but still inside the well frame — this used to
    // select an invisible row.
    const int deadY = w.y + kCTop + kVisible * kRowH + 1;
    REQUIRE(deadY < w.y + w.h);  // genuinely inside the well
    s.handleEvent(ctx, UiEvent::mouseDown(w.x + 40, deadY));
    CHECK(s.selectedRow() == -1);

    // A click in the left gold frame (x < interior) is likewise a no-op.
    s.handleEvent(ctx, UiEvent::mouseDown(w.x + 4, w.y + kCTop + 3));
    CHECK(s.selectedRow() == -1);

    // Sanity: a click on the first real row DOES select (guards aren't too wide).
    s.handleEvent(ctx, UiEvent::mouseDown(w.x + 40, w.y + kCTop + 3));
    CHECK(s.selectedRow() == 0);
}

TEST_CASE("corpus: a click in the scroll gutter selects no row", "[corpus]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());

    AppContext ctx{};
    ctx.paths = GameDataPaths{corpusRoot()};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    ScenarioSelectScreen s;
    s.enter(ctx);

    // Regression pin (Task 22 FIX): a click at row 0's height but in the baked
    // gutter column (right of the content, over the channel) must NOT select that
    // row — the row hit region stops at the channel's left edge. On a fresh screen
    // (nothing selected) the gutter click only scrolls, leaving the selection
    // empty; before the fix the full-well-width content rect selected row 0 here.
    const Rect w = ScenarioSelectScreen::wellRect(true);
    const int gutterX = w.x + w.w - kGutter / 2;  // in the channel/gutter column
    s.handleEvent(ctx, UiEvent::mouseDown(gutterX, w.y + kCTop + 3));
    CHECK(s.selectedRow() == -1);
}

TEST_CASE("corpus: gutter clicks jump the scroll view proportionally",
          "[corpus]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());

    AppContext ctx{};
    ctx.paths = GameDataPaths{corpusRoot()};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    ScenarioSelectScreen s;
    s.enter(ctx);

    // The alternate list is long enough to scroll.
    REQUIRE(s.alternateCount() > kVisible);
    const Rect w = ScenarioSelectScreen::wellRect(false);
    const int gutterX = w.x + w.w - kGutter / 2;   // inside the gutter
    const int inY = w.y + kCTop;
    const int inH = w.h - kCTop - kCBot;
    const int maxTop = s.alternateCount() - kVisible;

    // Click at the bottom of the gutter → last page; at the top → row 0.
    s.handleEvent(ctx, UiEvent::mouseDown(gutterX, inY + inH));
    CHECK(s.topRow(false) == maxTop);
    s.handleEvent(ctx, UiEvent::mouseDown(gutterX, inY));
    CHECK(s.topRow(false) == 0);
    // A gutter click selects nothing — it only scrolls.
    CHECK(s.selectedRow() == -1);
}

TEST_CASE("corpus: selecting an off-screen row scrolls it into view",
          "[corpus]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());

    AppContext ctx{};
    ctx.paths = GameDataPaths{corpusRoot()};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    ScenarioSelectScreen s;
    s.enter(ctx);
    REQUIRE(s.historicalCount() > kVisible);

    CHECK(s.topRow(true) == 0);
    s.handleEvent(ctx, UiEvent::key(UiKey::End));  // jump to the last row
    const int last = s.historicalCount() - 1;
    CHECK(s.selectedRow() == last);
    // The window scrolled so the last row is the bottom visible one.
    CHECK(s.topRow(true) == last - kVisible + 1);
}

TEST_CASE("corpus: flags pick a side and START then hits the Stage 5 boundary",
          "[corpus]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());

    AppContext ctx{};
    ctx.paths = GameDataPaths{corpusRoot()};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    ScenarioSelectScreen s;
    s.enter(ctx);

    clickAt(s, ctx, ScenarioSelectScreen::flagRectConfederate());
    CHECK(s.side() == ArmySide::Confederate);
    clickAt(s, ctx, ScenarioSelectScreen::flagRectUnion());
    CHECK(s.side() == ArmySide::Union);

    // Battle + side chosen → START loads the scenario and routes to the
    // pre-battle briefing, not the battlefield directly (Stage 5 Task 10.5;
    // corpus_battle_test.cpp's "every scenario full-loads" proves this can't
    // hit the loader's error path for any of the 213 shipped scenarios).
    clickFirstRow(s, ctx, /*historical=*/true);
    clickAt(s, ctx, ScenarioSelectScreen::buttonRect(kBtnStart));
    CHECK_FALSE(rec.noticeShown);
    REQUIRE(rec.lastRequested.has_value());
    CHECK(*rec.lastRequested == GamePhase::Briefing);
    REQUIRE(ctx.pendingBattle != nullptr);
    CHECK(ctx.pendingBattle->playerSide == 1);  // Union, the last flag clicked
}

TEST_CASE("Stage 7 Task 15: ctx.vsAiEntry seats the AI on the UNCHOSEN side; "
         "hotseat leaves both sides human", "[corpus]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());

    // vsAi_ is latched from ctx.vsAiEntry at enter() -- vsAiForTest() lets
    // this test confirm the latch happened without reaching into the built
    // BattleModel first.
    {
        AppContext ctx{};
        ctx.paths = GameDataPaths{corpusRoot()};
        ctx.vsAiEntry = true;  // the BATTLES route (main_menu_screen.cpp's citation)
        RecordingScreenManager rec;
        ctx.screens = &rec;
        ScenarioSelectScreen s;
        s.enter(ctx);
        CHECK(s.vsAiForTest());

        clickAt(s, ctx, ScenarioSelectScreen::flagRectConfederate());  // human plays side 0
        clickFirstRow(s, ctx, /*historical=*/true);
        clickAt(s, ctx, ScenarioSelectScreen::buttonRect(kBtnStart));
        REQUIRE(ctx.pendingBattle != nullptr);
        CHECK(ctx.pendingBattle->playerSide == 0);
        // The seat assignment [RE ai.md "Seat encoding" -- mutation tooth:
        // flip this to the CHOSEN side (index 0) and the assertion below
        // fails, proving the test actually pins which side, not merely
        // that SOME side got flagged].
        CHECK_FALSE(ctx.pendingBattle->state.aiControlled[0]);  // the human's own side stays human
        CHECK(ctx.pendingBattle->state.aiControlled[1]);        // the UNCHOSEN side is the AI's
    }

    // The same lane, but the human picks the OTHER flag -- the AI seat must
    // follow (side 0 becomes AI), proving this isn't a hardcoded side.
    {
        AppContext ctx{};
        ctx.paths = GameDataPaths{corpusRoot()};
        ctx.vsAiEntry = true;
        RecordingScreenManager rec;
        ctx.screens = &rec;
        ScenarioSelectScreen s;
        s.enter(ctx);

        clickAt(s, ctx, ScenarioSelectScreen::flagRectUnion());  // human plays side 1
        clickFirstRow(s, ctx, /*historical=*/true);
        clickAt(s, ctx, ScenarioSelectScreen::buttonRect(kBtnStart));
        REQUIRE(ctx.pendingBattle != nullptr);
        CHECK(ctx.pendingBattle->playerSide == 1);
        CHECK(ctx.pendingBattle->state.aiControlled[0]);         // the UNCHOSEN side is the AI's
        CHECK_FALSE(ctx.pendingBattle->state.aiControlled[1]);   // the human's own side stays human
    }

    // MULTI PLAYER (vsAiEntry=false): the SAME flag-pick/START flow leaves
    // BOTH sides human -- hotseat, unchanged from before Stage 7's AI.
    {
        AppContext ctx{};
        ctx.paths = GameDataPaths{corpusRoot()};
        ctx.vsAiEntry = false;
        RecordingScreenManager rec;
        ctx.screens = &rec;
        ScenarioSelectScreen s;
        s.enter(ctx);
        CHECK_FALSE(s.vsAiForTest());

        clickAt(s, ctx, ScenarioSelectScreen::flagRectConfederate());
        clickFirstRow(s, ctx, /*historical=*/true);
        clickAt(s, ctx, ScenarioSelectScreen::buttonRect(kBtnStart));
        REQUIRE(ctx.pendingBattle != nullptr);
        CHECK_FALSE(ctx.pendingBattle->state.aiControlled[0]);
        CHECK_FALSE(ctx.pendingBattle->state.aiControlled[1]);
    }
}

TEST_CASE("corpus: selecting a battle loads its .OVW preview", "[corpus]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());

    AppContext ctx{};
    ctx.paths = GameDataPaths{corpusRoot()};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    ScenarioSelectScreen s;
    s.enter(ctx);

    clickFirstRow(s, ctx, /*historical=*/true);
    CHECK(s.ovwPreviewLoaded());
    IndexedFramebuffer fb;
    REQUIRE_NOTHROW(s.render(ctx, fb));  // .OVW decode + blit doesn't throw
}

TEST_CASE("Stage 55 #290: a right press on BACK or OPTIONS does nothing (004d6cb0's widgets, 0x201 only)",
          "[stage55]") {
    AppContext ctx{};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    ScenarioSelectScreen s;
    s.enter(ctx);
    rec.lastRequested.reset();
    for (int id : {kBtnBack, kBtnOptions}) {
        const Rect r = ScenarioSelectScreen::buttonRect(id);
        s.handleEvent(ctx, UiEvent::mouseDown(r.x + r.w / 2, r.y + r.h / 2, /*right=*/true));
    }
    CHECK_FALSE(rec.lastRequested.has_value());
    clickAt(s, ctx, ScenarioSelectScreen::buttonRect(kBtnBack));
    CHECK(rec.lastRequested == GamePhase::MainMenu);
}
