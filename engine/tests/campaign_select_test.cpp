#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
#include <vector>

#include "assets/lbm.h"

#include "corpus_util.h"
#include "gamedata/campaign.h"
#include "gamedata/gamedata_paths.h"
#include "platform/framebuffer.h"
#include "rules/campaign_run.h"
#include "shell/campaign_flow.h"
#include "shell/screens/campaign_select_screen.h"
#include "shell/screens/list_skins.h"
#include "shell/screens/select_common.h"
#include "shell_test_util.h"
#include "ui/widget.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::test::corpusDataRoot;
using cwg2::test::RecordingScreenManager;

namespace {

fs::path corpusRoot() { return corpusDataRoot() / "CWG2DATA"; }

bool haveCorpus() {
    return fs::exists(corpusRoot() / "PICS" / "BACKDRP5.LBM") &&
           fs::exists(corpusRoot() / "CAMPAIGN");
}

// A complete left click at the centre of a control.
void clickAt(CampaignSelectScreen& s, AppContext& ctx, const Rect& r) {
    s.handleEvent(ctx, UiEvent::mouseDown(r.x + r.w / 2, r.y + r.h / 2));
    s.handleEvent(ctx, UiEvent::mouseUp(r.x + r.w / 2, r.y + r.h / 2));
}

// The well geometry the migrated ListBox hit-tests against, taken from the skin
// metrics (not copied) so these track the source. Rows sit in the baked recessed
// area (kContentTop below the well top, kContentBot above the bottom), so visible
// rows follow from that height over the row pitch — not from the gold frame
// inset (Task 22 FIX: row top-inset + gutter-excluded hit region).
constexpr int kRowH = WellListSkin::kRowHeight;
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

// 004d72d0 refuses START with modal 0x66 id 683 (pins-screens D6), whichever of the
// flag or the campaign is missing.
constexpr const char* kRefusal683 =
    "General, you must select a Flag and a Campaign before Starting.\n"
    "Make sure the Options are to your liking.\n"
    "Some choices can only be made prior to play.";

TEST_CASE("campaign: START with nothing selected raises the 683 refusal and does not route", "[stage39-c]") {
    AppContext ctx{};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    CampaignSelectScreen s;
    s.enter(ctx);
    rec.noticeShown = false;  // enter's no-corpus notice

    clickAt(s, ctx, CampaignSelectScreen::buttonRect(kBtnStart));
    CHECK_FALSE(rec.lastRequested.has_value());  // no phase change
    CHECK(rec.noticeShown);
    CHECK(rec.noticeText == kRefusal683);
    CHECK_FALSE(ctx.campaign.has_value());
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

TEST_CASE("campaign: START with a campaign but no side raises the 683 refusal",
          "[corpus][stage39-c]") {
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
    CHECK(rec.noticeText == kRefusal683);
    CHECK_FALSE(ctx.campaign.has_value());
    CHECK(s.statusText() == "Choose Which Army You Will Command");
}

TEST_CASE("campaign: flags pick a side; START begins the campaign on that side",
          "[corpus][stage39-c][campaign-merge]") {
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

    // Campaign + side chosen → START begins the run on the Union side and stages battle 1's
    // briefing (004d72d0 → 0x3e2).
    clickFirstRow(s, ctx);
    clickAt(s, ctx, CampaignSelectScreen::buttonRect(kBtnStart));
    CHECK_FALSE(rec.noticeShown);
    CHECK(rec.lastRequested == GamePhase::Briefing);
    REQUIRE(ctx.campaign.has_value());
    CHECK(ctx.campaign->side == 1);
    REQUIRE(ctx.pendingBattle != nullptr);
    CHECK(ctx.pendingBattle->playerSide == 1);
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
    const int gutterX = w.x + 211;  // in the channel/gutter column
    s.handleEvent(ctx, UiEvent::mouseDown(gutterX, w.y + kCTop + 3));
    CHECK(s.selectedRow() == -1);
}

TEST_CASE("campaign: held scroll arrows step one row and stop on release",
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
    const int gutterX = w.x + 211;
    const int inY = w.y + kCTop;
    const int inH = w.h - kCTop - kCBot;
    s.handleEvent(ctx, UiEvent::mouseDown(gutterX, inY + inH));
    s.update(ctx, 0.01);
    CHECK(s.topRow() == 1);
    s.update(ctx, 0.032);
    CHECK(s.topRow() == 2);
    s.handleEvent(ctx, UiEvent::mouseUp(gutterX, inY + inH));
    s.update(ctx, 0.1);
    CHECK(s.topRow() == 2);
    s.handleEvent(ctx, UiEvent::mouseDown(gutterX, inY));
    s.handleEvent(ctx, UiEvent::mouseUp(gutterX, inY));
    CHECK(s.topRow() == 1);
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

// --- Stage 39: the select-screen fixes (D1, D2) as rendered ------------------

namespace {

// True when every non-key pixel of the atlas cut `src` lands at (dx,dy) in `fb`.
bool cutDrawnAt(const IndexedFramebuffer& fb, const IndexedImage& img, const Rect& src, int dx, int dy) {
    for (int j = 0; j < src.h; ++j)
        for (int i = 0; i < src.w; ++i) {
            const uint8_t p = img.pixels[size_t(src.y + j) * size_t(img.width) + size_t(src.x + i)];
            if (p != 0 && fb.pixel(dx + i, dy + j) != p) return false;
        }
    return true;
}

// True when `r` on screen shows exactly the backdrop (nothing composited over it).
bool showsBackdrop(const IndexedFramebuffer& fb, const IndexedImage& backdrop, const Rect& r) {
    for (int y = r.y; y < r.y + r.h; ++y)
        for (int x = r.x; x < r.x + r.w; ++x)
            if (fb.pixel(x, y) != backdrop.pixels[size_t(y) * 640 + size_t(x)]) return false;
    return true;
}

}  // namespace

TEST_CASE("Campaign selection uses the STARTJ mask, hover and captured flag cuts", "[select-controls]") {
    AppContext ctx{};
    ctx.paths = cwg2::test::bundledGamePaths();
    RecordingScreenManager rec;
    ctx.screens = &rec;
    CampaignSelectScreen s;
    s.enter(ctx);
    const auto atlas = loadLbm(ctx.paths.picsDir() / "STARTJ.LBM");
    IndexedFramebuffer fb;
    // The rectangle's corner misses the mask. Its centre hits the mask.
    s.handleEvent(ctx, UiEvent::mouseDown(70, 22));
    s.handleEvent(ctx, UiEvent::mouseUp(70, 22));
    CHECK(s.side() == ArmySide::None);
    s.handleEvent(ctx, UiEvent::mouseMove(111, 54));
    s.render(ctx, fb);
    CHECK(cutDrawnAt(fb, atlas, {114, 23, 82, 64}, 70, 22));
    s.handleEvent(ctx, UiEvent::mouseDown(111, 54));
    CHECK(s.side() == ArmySide::None);
    s.render(ctx, fb);
    CHECK(cutDrawnAt(fb, atlas, {201, 23, 82, 64}, 70, 22));
    s.handleEvent(ctx, UiEvent::mouseMove(515, 56));
    s.render(ctx, fb);
    CHECK(cutDrawnAt(fb, atlas, {114, 23, 82, 64}, 70, 22));
    CHECK(cutDrawnAt(fb, atlas, {291, 20, 84, 72}, 473, 20));
    s.handleEvent(ctx, UiEvent::mouseUp(515, 56));
    CHECK(s.side() == ArmySide::None);
    s.render(ctx, fb);
    CHECK(cutDrawnAt(fb, atlas, {28, 23, 82, 64}, 70, 22));
    clickAt(s, ctx, CampaignSelectScreen::flagRectUnion());
    CHECK(s.side() == ArmySide::Union);
    s.render(ctx, fb);
    CHECK(cutDrawnAt(fb, atlas, {473, 20, 84, 72}, 473, 20));
}

TEST_CASE("Campaign Start draws the pressed plate and posts only on release inside", "[select-controls]") {
    AppContext ctx{};
    ctx.paths = cwg2::test::bundledGamePaths();
    RecordingScreenManager rec;
    ctx.screens = &rec;
    CampaignSelectScreen s;
    s.enter(ctx);
    const auto atlas = loadLbm(ctx.paths.picsDir() / "STARTJ.LBM");
    IndexedFramebuffer fb;
    s.handleEvent(ctx, UiEvent::mouseDown(630, 430));
    CHECK_FALSE(rec.noticeShown);
    s.render(ctx, fb);
    CHECK(cutDrawnAt(fb, atlas, {544, 338, 86, 27}, 544, 403));
    s.handleEvent(ctx, UiEvent::mouseMove(631, 430));
    s.render(ctx, fb);
    CHECK(cutDrawnAt(fb, atlas, {544, 403, 86, 27}, 544, 403));
    s.handleEvent(ctx, UiEvent::mouseUp(631, 430));
    CHECK_FALSE(rec.noticeShown);
    s.handleEvent(ctx, UiEvent::mouseDown(544, 403));
    s.handleEvent(ctx, UiEvent::mouseUp(630, 430));
    CHECK(rec.noticeText == kRefusal683);
}

TEST_CASE("campaign: the flags sit in the 0043d060 slots and the .MRT cut at (241,98) (D1, D2)",
          "[corpus][stage39-c]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());

    AppContext ctx{};
    ctx.paths = GameDataPaths{corpusRoot()};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    CampaignSelectScreen s;
    s.enter(ctx);
    const IndexedImage startj = loadLbm(corpusRoot() / "PICS" / "STARTJ.LBM");
    const IndexedImage backdrop = loadLbm(corpusRoot() / "PICS" / "BACKDRP5.LBM");
    const IndexedImage mrt = loadLbm(corpusRoot() / "CAMPAIGN" / "DEFAULT.MRT");

    IndexedFramebuffer fb;
    s.render(ctx, fb);
    CHECK(CampaignSelectScreen::flagRectConfederate().x == 70);
    // Nothing chosen: both faded, the Confederate one at (70,22) and not at its atlas home.
    CHECK(cutDrawnAt(fb, startj, Rect{28, 23, 82, 64}, 70, 22));
    CHECK(showsBackdrop(fb, backdrop, Rect{28, 23, 40, 64}));
    CHECK(cutDrawnAt(fb, startj, Rect{291, 20, 84, 72}, 473, 20));
    // DEFAULT.MRT's (0,0,388,155) cut at (241,98).
    CHECK(cutDrawnAt(fb, mrt, Rect{0, 0, 388, 155}, 241, 98));

    clickAt(s, ctx, CampaignSelectScreen::flagRectConfederate());
    s.render(ctx, fb);
    CHECK(cutDrawnAt(fb, startj, Rect{201, 23, 82, 64}, 70, 22));  // chosen: full
    CHECK(cutDrawnAt(fb, startj, Rect{291, 20, 84, 72}, 473, 20));  // the other: faded
}

// --- Stage 39: the battle-choice mode (0x3e3 with [0x4ed188], pins-screens §2.4) ---

namespace {

// A run parked on a two-way choice. The tokens' order is the reverse of their full names'
// ("Harper's Ferry, Early #1" vs "Cross Keys, Alt 1"), so a pick by token order would stage the
// wrong battle.
void parkChoice(AppContext& ctx, int side) {
    CampaignRun run;
    run.side = side;
    run.info.portrait = "62_East.mrt";
    run.currentStem = "Cross2H";
    run.pendingChoices = {"HarpFic1", "Cross1"};
    run.endedBattle = EndedBattle{};  // the result screen parked the battle before the advance
    ctx.campaign = std::move(run);
}

constexpr const char* kRefusal669 =
    "Sir, you must choose a Flag and a Scenario before starting.\n"
    "Make sure the Options are to your liking,\n"
    "as some can only be set before the battle.";

}  // namespace

TEST_CASE("campaign choice: lists the tokens' .SCF full names sorted, on the run's fixed side",
          "[corpus][stage39-c]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());

    AppContext ctx{};
    ctx.paths = GameDataPaths{corpusRoot()};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    parkChoice(ctx, 1);
    ctx.cursor = SpriteCursor::load(ctx.paths.picsDir());
    ctx.cursor->setShape(SpriteCursor::frameForCursorId(0x21));
    CampaignSelectScreen s;
    s.enter(ctx);

    REQUIRE(s.choiceMode());
    CHECK(ctx.cursor->shape() == 0);
    CHECK_FALSE(rec.noticeShown);
    CHECK(s.rowNames() == std::vector<std::string>{"Cross Keys, Alt 1", "Harper's Ferry, Early #1"});
    CHECK(s.choiceStems() == std::vector<std::string>{"Cross1", "HarpFic1"});
    CHECK(s.side() == ArmySide::Union);
    CHECK(s.paintingWidth() > 0);  // the run's own .MRT
    CHECK(s.statusText() == "Select a Battle");

    // No OPTIONS, BACK, flag clicks or Escape: the battle must be chosen.
    clickAt(s, ctx, CampaignSelectScreen::buttonRect(kBtnBack));
    clickAt(s, ctx, CampaignSelectScreen::buttonRect(kBtnOptions));
    clickAt(s, ctx, CampaignSelectScreen::flagRectConfederate());
    s.handleEvent(ctx, UiEvent::key(UiKey::Escape));
    CHECK_FALSE(rec.lastRequested.has_value());
    CHECK(s.side() == ArmySide::Union);
}

TEST_CASE("campaign choice: no readable token ends the campaign instead of stranding the screen",
          "[corpus][stage39-c]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());

    AppContext ctx{};
    ctx.paths = GameDataPaths{corpusRoot()};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    parkChoice(ctx, 0);
    ctx.campaign->pendingChoices = {"NoSuchA", "NoSuchB"};
    CampaignSelectScreen s;
    s.enter(ctx);

    CHECK(s.rowNames().empty());
    CHECK(rec.noticeShown);
    CHECK_FALSE(ctx.campaign.has_value());
    REQUIRE(rec.lastRequested.has_value());
    CHECK(*rec.lastRequested == GamePhase::MainMenu);
}

TEST_CASE("campaign choice: START with nothing highlighted raises 669 and keeps the choice", "[corpus][stage39-c]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());

    AppContext ctx{};
    ctx.paths = GameDataPaths{corpusRoot()};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    parkChoice(ctx, 0);
    CampaignSelectScreen s;
    s.enter(ctx);

    s.handleEvent(ctx, UiEvent::mouseDown(630, 430));
    CHECK_FALSE(rec.noticeShown);
    s.handleEvent(ctx, UiEvent::mouseUp(630, 430));
    CHECK(rec.noticeText == kRefusal669);
    CHECK_FALSE(rec.lastRequested.has_value());
    REQUIRE(ctx.campaign.has_value());
    CHECK(ctx.campaign->pendingChoices.size() == 2);
    CHECK(ctx.pendingBattle == nullptr);
}

TEST_CASE("campaign choice: START runs the battle end, and the Armory's done stages the picked stem",
          "[corpus][stage39-c][stage40]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());

    for (int side : {0, 1}) {
        CAPTURE(side);
        AppContext ctx{};
        ctx.paths = GameDataPaths{corpusRoot()};
        RecordingScreenManager rec;
        ctx.screens = &rec;
        parkChoice(ctx, side);
        CampaignSelectScreen s;
        s.enter(ctx);

        clickFirstRow(s, ctx);  // "Cross Keys, Alt 1"
        REQUIRE(s.selectedRow() == 0);
        clickAt(s, ctx, CampaignSelectScreen::buttonRect(kBtnStart));

        // 0045a550: the pick, then the write-back and 004ab480, then 0x3d8 (pins-interlude §1).
        CHECK_FALSE(rec.noticeShown);
        CHECK(rec.lastRequested == GamePhase::HospitalReport);
        CHECK(ctx.pendingBattle == nullptr);
        REQUIRE(ctx.campaign.has_value());
        CHECK(ctx.campaign->endedBattle.has_value());  // the reload draws from its Rng

        continueAfterHospitalReport(ctx);
        CHECK(rec.lastRequested == GamePhase::Armory);
        leaveArmory(ctx);
        CHECK_FALSE(rec.noticeShown);
        CHECK(rec.lastRequested == GamePhase::Briefing);
        REQUIRE(ctx.pendingBattle != nullptr);
        CHECK(ctx.pendingBattle->set.manifestPath.stem().string() == "CROSS1");
        CHECK(ctx.pendingBattle->playerSide == side);
        CHECK(ctx.pendingBattle->state.aiControlled[size_t(1 - side)]);
        REQUIRE(ctx.campaign.has_value());
        CHECK_FALSE(ctx.campaign->endedBattle.has_value());
    }
}

TEST_CASE("campaign choice: START commits the picked stem on the run, battleNum untouched",
          "[corpus][stage39-c][campaign-merge]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());
    AppContext ctx{};
    ctx.paths = GameDataPaths{corpusRoot()};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    parkChoice(ctx, 0);
    ctx.campaign->battleNum = 1;
    CampaignSelectScreen s;
    s.enter(ctx);
    clickFirstRow(s, ctx);  // "Cross Keys, Alt 1"
    clickAt(s, ctx, CampaignSelectScreen::buttonRect(kBtnStart));

    // 0045a550 through commitBattleChoice: the pick is the current battle, the tokens clear, and
    // battleNum stays (its -1 write is on the dead 0x3e1 branch).
    REQUIRE(ctx.campaign.has_value());
    CHECK(ctx.campaign->currentStem == "Cross1");
    CHECK(ctx.campaign->pendingChoices.empty());
    CHECK(ctx.campaign->battleNum == 1);
    CHECK(rec.lastRequested == GamePhase::HospitalReport);
}

TEST_CASE("campaign choice: renders START only, the run's side full and the other faded", "[corpus][stage39-c]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());

    AppContext ctx{};
    ctx.paths = GameDataPaths{corpusRoot()};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    parkChoice(ctx, 1);
    CampaignSelectScreen s;
    s.enter(ctx);
    const IndexedImage startj = loadLbm(corpusRoot() / "PICS" / "STARTJ.LBM");
    const IndexedImage backdrop = loadLbm(corpusRoot() / "PICS" / "BACKDRP5.LBM");
    const IndexedImage mrt = loadLbm(corpusRoot() / "CAMPAIGN" / "62_EAST.MRT");

    IndexedFramebuffer fb;
    s.render(ctx, fb);
    CHECK(cutDrawnAt(fb, startj, CampaignSelectScreen::buttonRect(kBtnStart),
                     CampaignSelectScreen::buttonRect(kBtnStart).x,
                     CampaignSelectScreen::buttonRect(kBtnStart).y));
    CHECK(showsBackdrop(fb, backdrop, CampaignSelectScreen::buttonRect(kBtnOptions)));
    CHECK(showsBackdrop(fb, backdrop, CampaignSelectScreen::buttonRect(kBtnBack)));
    CHECK(cutDrawnAt(fb, startj, Rect{28, 23, 82, 64}, 70, 22));    // Confederate faded
    CHECK(cutDrawnAt(fb, startj, Rect{473, 20, 84, 72}, 473, 20));  // Union (the run) full
    CHECK(cutDrawnAt(fb, mrt, Rect{0, 0, 388, 155}, 241, 98));
}

TEST_CASE("Stage 55 #290: campaign: a right press on BACK or OPTIONS does nothing (004d6cb0, 0x201 only)",
          "[stage55]") {
    AppContext ctx{};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    CampaignSelectScreen s;
    s.enter(ctx);
    rec.lastRequested.reset();
    for (int id : {kBtnBack, kBtnOptions}) {
        const Rect r = CampaignSelectScreen::buttonRect(id);
        s.handleEvent(ctx, UiEvent::mouseDown(r.x + r.w / 2, r.y + r.h / 2, /*right=*/true));
    }
    CHECK_FALSE(rec.lastRequested.has_value());
    clickAt(s, ctx, CampaignSelectScreen::buttonRect(kBtnBack));
    CHECK(rec.lastRequested == GamePhase::MainMenu);
}
