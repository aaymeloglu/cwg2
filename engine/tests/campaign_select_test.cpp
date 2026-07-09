#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <filesystem>

#include "gamedata/gamedata_paths.h"
#include "platform/framebuffer.h"
#include "shell/screens/campaign_select_screen.h"
#include "shell/screens/list_skins.h"
#include "shell/screens/select_common.h"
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
           fs::exists(corpusRoot() / "CAMPAIGN");
}

// A MouseDown at a rect's centre — the seam the screen selects/routes on.
void clickAt(CampaignSelectScreen& s, AppContext& ctx, const Rect& r) {
    s.handleEvent(ctx, UiEvent::mouseDown(r.x + r.w / 2, r.y + r.h / 2));
}

// The well geometry the migrated ListBox hit-tests against, taken from the skin
// metrics (not copied) so these track the source. Rows sit in the baked recessed
// area (kContentTop below the well top, kContentBot above the bottom), so visible
// rows follow from that height over the row pitch — not from the gold frame
// inset (Task 22 FIX: row top-inset + gutter-excluded hit region).
constexpr int kRowH = WellListSkin::kRowHeight;
constexpr int kGutter = WellListSkin::kGutter;
constexpr int kCTop = ParchmentListSkin::kContentTop;
constexpr int kCBot = ParchmentListSkin::kContentBot;
const int kVisible =
    (CampaignSelectScreen::wellRect().h - kCTop - kCBot) / kRowH;

// The centre of the first visible row of the well (just below the recessed
// frame top, level with the up-arrow box).
void clickFirstRow(CampaignSelectScreen& s, AppContext& ctx) {
    const Rect w = CampaignSelectScreen::wellRect();
    s.handleEvent(ctx, UiEvent::mouseDown(w.x + 30, w.y + kCTop + 3));
}

}  // namespace

// --- Geometry ---------------------------------------------------------------

TEST_CASE("campaign: button and flag geometry is stable and bounded") {
    CHECK(CampaignSelectScreen::buttonRect(kBtnOptions).w == 86);
    CHECK(CampaignSelectScreen::buttonRect(kBtnBack).w == 86);
    CHECK(CampaignSelectScreen::buttonRect(kBtnStart).w == 86);
    CHECK(CampaignSelectScreen::buttonRect(0).w == 0);   // out of range
    CHECK(CampaignSelectScreen::buttonRect(99).w == 0);
    // The one well sits left; the flags top-left and top-right; the painting
    // frame sits to the right of the well, clear of it.
    CHECK(CampaignSelectScreen::flagRectConfederate().x <
          CampaignSelectScreen::flagRectUnion().x);
    const Rect well = CampaignSelectScreen::wellRect();
    const Rect paint = CampaignSelectScreen::paintingFrame();
    CHECK(paint.x >= well.x + well.w);  // painting right of the well, no overlap
}

// --- No corpus: never crashes, raises a notice, list stays empty ------------

TEST_CASE("campaign: enter without a corpus shows a notice and does not crash") {
    AppContext ctx{};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    CampaignSelectScreen s;

    REQUIRE_NOTHROW(s.enter(ctx));
    CHECK(rec.noticeShown);  // missing BACKDRP5.LBM surfaced
    CHECK(s.campaignCount() == 0);
    CHECK(s.selectedRow() == -1);

    IndexedFramebuffer fb;
    REQUIRE_NOTHROW(s.render(ctx, fb));  // renders over black, no font, no crash
}

// --- Routing / gating (corpus-free) -----------------------------------------

TEST_CASE("campaign: BACK routes to the main menu") {
    AppContext ctx{};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    CampaignSelectScreen s;
    s.enter(ctx);

    clickAt(s, ctx, CampaignSelectScreen::buttonRect(kBtnBack));
    CHECK(rec.lastRequested == GamePhase::MainMenu);
}

TEST_CASE("campaign: Escape also routes to the main menu (BACK)") {
    AppContext ctx{};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    CampaignSelectScreen s;
    s.enter(ctx);

    s.handleEvent(ctx, UiEvent::key(UiKey::Escape));
    CHECK(rec.lastRequested == GamePhase::MainMenu);
}

TEST_CASE("campaign: OPTIONS routes to the options phase") {
    AppContext ctx{};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    CampaignSelectScreen s;
    s.enter(ctx);

    clickAt(s, ctx, CampaignSelectScreen::buttonRect(kBtnOptions));
    CHECK(rec.lastRequested == GamePhase::Options);
}

TEST_CASE("campaign: START with nothing selected does not route and nudges") {
    AppContext ctx{};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    CampaignSelectScreen s;
    s.enter(ctx);

    clickAt(s, ctx, CampaignSelectScreen::buttonRect(kBtnStart));
    CHECK_FALSE(rec.lastRequested.has_value());  // no phase change
    CHECK(s.statusText() == "Select A Campaign");
}

// --- Corpus-gated: real list, selection, painting, flags, START --------------

TEST_CASE("campaign: the corpus lists 17 campaigns, sorted, no notice",
          "[corpus]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());

    AppContext ctx{};
    ctx.paths = GameDataPaths{corpusRoot()};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    CampaignSelectScreen s;
    s.enter(ctx);

    CHECK(s.campaignCount() == 17);
    CHECK_FALSE(rec.noticeShown);  // a clean corpus shows no problem notice
    // At rest, DEFAULT.MRT is displayed (no selection but a painting is shown).
    CHECK(s.selectedRow() == -1);
    CHECK(s.paintingWidth() > 0);
    CHECK(s.paintingHeight() > 0);
}

TEST_CASE("campaign: selecting a row loads that campaign's overview .MRT",
          "[corpus]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());

    AppContext ctx{};
    ctx.paths = GameDataPaths{corpusRoot()};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    CampaignSelectScreen s;
    s.enter(ctx);

    clickFirstRow(s, ctx);
    CHECK(s.selectedRow() == 0);
    CHECK(s.statusText() == "Choose Which Army You Will Command");
    CHECK(s.paintingWidth() > 0);   // the selection decoded its .MRT
    CHECK(s.paintingHeight() > 0);
    CHECK_FALSE(rec.noticeShown);   // a shipped campaign's .MRT loads cleanly
}

TEST_CASE("campaign: the gold panel shows the selected campaign's description",
          "[corpus]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());

    AppContext ctx{};
    ctx.paths = GameDataPaths{corpusRoot()};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    CampaignSelectScreen s;
    s.enter(ctx);

    // No selection → the static welcome text (an empty description seam).
    CHECK(s.selectedDescription().empty());
    // Selecting a campaign surfaces its blurb (the shipped campaigns all carry a
    // description=), which the render swaps into the instruction panel.
    clickFirstRow(s, ctx);
    REQUIRE(s.selectedRow() == 0);
    CHECK_FALSE(s.selectedDescription().empty());
}

TEST_CASE("campaign: keyboard navigation clamps at both ends", "[corpus]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());

    AppContext ctx{};
    ctx.paths = GameDataPaths{corpusRoot()};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    CampaignSelectScreen s;
    s.enter(ctx);
    REQUIRE(s.campaignCount() > 2);  // nav needs a few rows to move through

    // From no selection, Down lands on the top row.
    s.handleEvent(ctx, UiEvent::key(UiKey::Down));
    CHECK(s.selectedRow() == 0);

    // Up at row 0 HOLDS at 0 (does not clear back to the default painting).
    s.handleEvent(ctx, UiEvent::key(UiKey::Up));
    CHECK(s.selectedRow() == 0);
    s.handleEvent(ctx, UiEvent::key(UiKey::PageUp));  // also clamps, not clears
    CHECK(s.selectedRow() == 0);

    // Down advances by one.
    s.handleEvent(ctx, UiEvent::key(UiKey::Down));
    CHECK(s.selectedRow() == 1);

    // End jumps to the last row; Down / PageDown past it hold there.
    const int last = s.campaignCount() - 1;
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

TEST_CASE("campaign: START with a campaign but no side asks for an army",
          "[corpus]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());

    AppContext ctx{};
    ctx.paths = GameDataPaths{corpusRoot()};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    CampaignSelectScreen s;
    s.enter(ctx);

    s.handleEvent(ctx, UiEvent::key(UiKey::Down));  // select row 0, no side
    REQUIRE(s.selectedRow() >= 0);
    REQUIRE(s.side() == ArmySide::None);

    clickAt(s, ctx, CampaignSelectScreen::buttonRect(kBtnStart));
    CHECK_FALSE(rec.lastRequested.has_value());  // no phase change
    CHECK_FALSE(rec.noticeShown);                // not the Stage 8 boundary
    CHECK(s.statusText() == "Choose Which Army You Will Command");
}

TEST_CASE("campaign: flags pick a side and START then hits the Stage 8 boundary",
          "[corpus]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());

    AppContext ctx{};
    ctx.paths = GameDataPaths{corpusRoot()};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    CampaignSelectScreen s;
    s.enter(ctx);

    clickAt(s, ctx, CampaignSelectScreen::flagRectConfederate());
    CHECK(s.side() == ArmySide::Confederate);
    clickAt(s, ctx, CampaignSelectScreen::flagRectUnion());
    CHECK(s.side() == ArmySide::Union);

    // Campaign + side chosen → START shows the boundary notice, no phase change.
    clickFirstRow(s, ctx);
    clickAt(s, ctx, CampaignSelectScreen::buttonRect(kBtnStart));
    CHECK(rec.noticeShown);
    CHECK_FALSE(rec.lastRequested.has_value());
}

TEST_CASE("campaign: a click in the well's bottom dead zone selects nothing",
          "[corpus]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());

    AppContext ctx{};
    ctx.paths = GameDataPaths{corpusRoot()};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    CampaignSelectScreen s;
    s.enter(ctx);

    const Rect w = CampaignSelectScreen::wellRect();
    // Below the last visible row but still inside the well frame.
    const int deadY = w.y + kCTop + kVisible * kRowH + 1;
    REQUIRE(deadY < w.y + w.h);
    s.handleEvent(ctx, UiEvent::mouseDown(w.x + 40, deadY));
    CHECK(s.selectedRow() == -1);

    // A click in the left gold frame (x < interior) is likewise a no-op.
    s.handleEvent(ctx, UiEvent::mouseDown(w.x + 4, w.y + kCTop + 3));
    CHECK(s.selectedRow() == -1);

    // Sanity: a click on the first real row DOES select.
    s.handleEvent(ctx, UiEvent::mouseDown(w.x + 40, w.y + kCTop + 3));
    CHECK(s.selectedRow() == 0);
}

TEST_CASE("campaign: a click in the scroll gutter selects no row", "[corpus]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());

    AppContext ctx{};
    ctx.paths = GameDataPaths{corpusRoot()};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    CampaignSelectScreen s;
    s.enter(ctx);

    // Regression pin (Task 22 FIX): a click at row 0's height but in the baked
    // gutter column (right of the content, over the channel) must NOT select that
    // row — the row hit region stops at the channel's left edge. On a fresh screen
    // (nothing selected) the gutter click only scrolls, leaving the selection
    // empty; before the fix the full-well-width content rect selected row 0 here.
    const Rect w = CampaignSelectScreen::wellRect();
    const int gutterX = w.x + w.w - kGutter / 2;  // in the channel/gutter column
    s.handleEvent(ctx, UiEvent::mouseDown(gutterX, w.y + kCTop + 3));
    CHECK(s.selectedRow() == -1);
}

TEST_CASE("campaign: gutter clicks jump the scroll view proportionally",
          "[corpus]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());

    AppContext ctx{};
    ctx.paths = GameDataPaths{corpusRoot()};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    CampaignSelectScreen s;
    s.enter(ctx);

    REQUIRE(s.campaignCount() > kVisible);  // 17 campaigns > 9 visible rows
    const Rect w = CampaignSelectScreen::wellRect();
    const int gutterX = w.x + w.w - kGutter / 2;
    const int inY = w.y + kCTop;
    const int inH = w.h - kCTop - kCBot;
    const int maxTop = s.campaignCount() - kVisible;

    s.handleEvent(ctx, UiEvent::mouseDown(gutterX, inY + inH));  // bottom → last
    CHECK(s.topRow() == maxTop);
    s.handleEvent(ctx, UiEvent::mouseDown(gutterX, inY));        // top → row 0
    CHECK(s.topRow() == 0);
    CHECK(s.selectedRow() == -1);  // a gutter click only scrolls
}

TEST_CASE("campaign: selecting an off-screen row scrolls it into view",
          "[corpus]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());

    AppContext ctx{};
    ctx.paths = GameDataPaths{corpusRoot()};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    CampaignSelectScreen s;
    s.enter(ctx);
    REQUIRE(s.campaignCount() > kVisible);

    CHECK(s.topRow() == 0);
    s.handleEvent(ctx, UiEvent::key(UiKey::End));  // jump to the last row
    const int last = s.campaignCount() - 1;
    CHECK(s.selectedRow() == last);
    CHECK(s.topRow() == last - kVisible + 1);  // scrolled so last is bottom row
}
