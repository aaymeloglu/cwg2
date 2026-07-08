#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <filesystem>

#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "platform/framebuffer.h"
#include "shell/screens/scenario_select_screen.h"
#include "shell_test_util.h"
#include "ui/widget.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::test::RecordingScreenManager;

namespace {

fs::path corpusRoot() {
    if (const char* env = std::getenv("CWG2_DATA")) return fs::path(env);
    return fs::path(CWG2_REPO_ROOT) / "iso" / "CWG2DATA";
}

bool haveCorpus() {
    return fs::exists(corpusRoot() / "PICS" / "BACKDRP5.LBM") &&
           fs::exists(corpusRoot() / "SCENARIO");
}

// A MouseDown at a rect's centre — the seam the screen selects/routes on.
void clickAt(ScenarioSelectScreen& s, AppContext& ctx, const Rect& r) {
    s.handleEvent(ctx, UiEvent::mouseDown(r.x + r.w / 2, r.y + r.h / 2));
}

// The centre of the first visible row of a well (12px gold frame + a bit).
void clickFirstRow(ScenarioSelectScreen& s, AppContext& ctx, bool historical) {
    const Rect w = ScenarioSelectScreen::wellRect(historical);
    s.handleEvent(ctx, UiEvent::mouseDown(w.x + 30, w.y + 18));
}

}  // namespace

// --- Geometry ---------------------------------------------------------------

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

TEST_CASE("START with nothing selected does not route and sets a nudge") {
    AppContext ctx{};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    ScenarioSelectScreen s;
    s.enter(ctx);

    clickAt(s, ctx, ScenarioSelectScreen::buttonRect(kBtnStart));
    CHECK_FALSE(rec.lastRequested.has_value());  // no phase change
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

    // Battle + side chosen → START shows the boundary notice, no phase change.
    clickFirstRow(s, ctx, /*historical=*/true);
    clickAt(s, ctx, ScenarioSelectScreen::buttonRect(kBtnStart));
    CHECK(rec.noticeShown);
    CHECK_FALSE(rec.lastRequested.has_value());
}
