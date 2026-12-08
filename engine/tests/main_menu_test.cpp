#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <memory>

#include "assets/lbm.h"
#include "corpus_util.h"
#include "gamedata/gamedata_paths.h"
#include "platform/framebuffer.h"
#include "shell/screens/main_menu_screen.h"
#include "shell_test_util.h"
#include "ui/cursor.h"
#include "ui/font_atlas.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::test::corpusDataRoot;
using cwg2::test::RecordingScreenManager;

namespace {

// Fires a completed click (down then up) at the centre of a button's plate by
// id — the same seam the plan calls for, driven through the screen's own event
// path so it exercises the real WidgetGroup dispatch.
void clickButton(MainMenuScreen& s, AppContext& ctx, int id) {
    const Rect r = MainMenuScreen::buttonRect(id);
    const int cx = r.x + r.w / 2, cy = r.y + r.h / 2;
    s.handleEvent(ctx, UiEvent::mouseDown(cx, cy));
    s.handleEvent(ctx, UiEvent::mouseUp(cx, cy));
}

// The CWG2DATA root for corpus-gated cases (same convention as the other corpus
// tests): CWG2_DATA if set, else the repo's iso/CWG2DATA.
fs::path corpusRoot() { return corpusDataRoot() / "CWG2DATA"; }

}  // namespace

// --- buttonRect: the layout is the single source of truth for build + tests ---

TEST_CASE("buttonRect places the six plates on the captured grid") {
    // Dev-note positions baked into TITLEBUT.LBM: 121/258/395 × 342/387, 128×29.
    CHECK(MainMenuScreen::buttonRect(kBtnLoadSavedGame).x == 121);
    CHECK(MainMenuScreen::buttonRect(kBtnLoadSavedGame).y == 342);
    CHECK(MainMenuScreen::buttonRect(kBtnBattles).x == 395);
    CHECK(MainMenuScreen::buttonRect(kBtnBattles).y == 342);
    CHECK(MainMenuScreen::buttonRect(kBtnMultiPlayer).x == 121);
    CHECK(MainMenuScreen::buttonRect(kBtnMultiPlayer).y == 387);
    CHECK(MainMenuScreen::buttonRect(kBtnQuit).x == 395);
    CHECK(MainMenuScreen::buttonRect(kBtnQuit).y == 387);
    for (int id = kBtnLoadSavedGame; id <= kBtnQuit; ++id) {
        CHECK(MainMenuScreen::buttonRect(id).w == 128);
        CHECK(MainMenuScreen::buttonRect(id).h == 29);
    }
    // Ids outside 1..6 are empty (defensive).
    CHECK(MainMenuScreen::buttonRect(0).w == 0);
    CHECK(MainMenuScreen::buttonRect(99).w == 0);
}

// --- Routing / disabled / quit: all run corpus-free. enter() with empty paths
//     raises a notice for the missing TITLE.LBM but still builds the buttons. ---

TEST_CASE("enter without a corpus shows a notice and still builds the buttons") {
    AppContext ctx{};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    MainMenuScreen screen;

    REQUIRE_NOTHROW(screen.enter(ctx));  // never crashes on a missing background
    CHECK(rec.noticeShown);              // the parser error surfaced as a notice

    // Buttons exist despite the art failure: an enabled one still routes.
    clickButton(screen, ctx, kBtnBattles);
    CHECK(rec.lastRequested == GamePhase::ScenarioSelect);
}

TEST_CASE("each enabled button routes to its phase") {
    struct Case {
        int id;
        GamePhase phase;
    };
    for (Case c : {Case{kBtnLoadSavedGame, GamePhase::LoadSaveShell},
                   Case{kBtnCampaigns, GamePhase::CampaignSelect},
                   Case{kBtnBattles, GamePhase::ScenarioSelect},
                   // Stage 6 Task 7 (gameplay.md §14, Andy's hotseat-only
                   // ruling): MULTI PLAYER routes to the SAME battle-select
                   // flow as BATTLES -- no session-type picker, no separate
                   // screen (main_menu_screen.cpp's own citation).
                   Case{kBtnMultiPlayer, GamePhase::ScenarioSelect}}) {
        AppContext ctx{};
        RecordingScreenManager rec;
        ctx.screens = &rec;
        MainMenuScreen screen;
        screen.enter(ctx);

        clickButton(screen, ctx, c.id);
        CHECK(rec.lastRequested == c.phase);
        CHECK_FALSE(ctx.quitRequested);
    }
}

// Stage 9 T4: LOAD SAVED GAME must always land in Load mode, even if a
// PREVIOUS battle's Save As left ctx.pendingLoadSaveMode/pendingSaveName
// dirty (AppContext is one long-lived object for the whole session --
// main_menu_screen.cpp's own citation on why this route resets rather than
// relying on it having been freshly set already, unlike vsAiEntry's
// "harmless if stale" reasoning right below).
TEST_CASE("Stage 9 T4: LOAD SAVED GAME resets pendingLoadSaveMode to Load, "
         "clearing a stale Save mode/name from an earlier battle") {
    AppContext ctx{};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    // Simulate the dirty leftover a battle's Save As would leave behind.
    ctx.pendingLoadSaveMode = LoadSaveShellMode::kSave;
    ctx.pendingSaveName = "STALE";

    MainMenuScreen screen;
    screen.enter(ctx);
    clickButton(screen, ctx, kBtnLoadSavedGame);

    CHECK(rec.lastRequested == GamePhase::LoadSaveShell);
    CHECK(ctx.pendingLoadSaveMode == LoadSaveShellMode::kLoad);
    CHECK(ctx.pendingSaveName.empty());
}

TEST_CASE("Stage 7 Task 15: BATTLES stamps vsAiEntry=true, MULTI PLAYER stamps "
         "false -- the only visible difference between the two otherwise-"
         "identical routes") {
    AppContext ctx{};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    MainMenuScreen screen;
    screen.enter(ctx);

    clickButton(screen, ctx, kBtnBattles);
    CHECK(rec.lastRequested == GamePhase::ScenarioSelect);
    CHECK(ctx.vsAiEntry);

    clickButton(screen, ctx, kBtnMultiPlayer);
    CHECK(rec.lastRequested == GamePhase::ScenarioSelect);
    CHECK_FALSE(ctx.vsAiEntry);

    // Mutation tooth: BATTLES clicked AGAIN after MULTI PLAYER must flip it
    // back -- proves each click freshly stamps the field rather than only
    // ever setting it once.
    clickButton(screen, ctx, kBtnBattles);
    CHECK(ctx.vsAiEntry);
}

// A button that never sets vsAiEntry (Campaigns) must leave whatever value
// was already there alone -- screen.h's own "nothing clears it" citation.
TEST_CASE("Stage 7 Task 15: a route that doesn't touch vsAiEntry leaves it untouched") {
    AppContext ctx{};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    ctx.vsAiEntry = true;
    MainMenuScreen screen;
    screen.enter(ctx);

    clickButton(screen, ctx, kBtnCampaigns);
    CHECK(rec.lastRequested == GamePhase::CampaignSelect);
    CHECK(ctx.vsAiEntry);  // untouched by a button that never sets it
}

TEST_CASE("QUIT raises quitRequested rather than routing to a phase") {
    AppContext ctx{};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    MainMenuScreen screen;
    screen.enter(ctx);

    clickButton(screen, ctx, kBtnQuit);
    CHECK(ctx.quitRequested);
    CHECK_FALSE(rec.lastRequested.has_value());  // quit is not a phase request
}

TEST_CASE("Escape quits the menu") {
    AppContext ctx{};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    MainMenuScreen screen;
    screen.enter(ctx);

    screen.handleEvent(ctx, UiEvent::key(UiKey::Escape));
    CHECK(ctx.quitRequested);
}

TEST_CASE("disabled EDITOR does nothing when clicked") {
    // MULTI PLAYER used to be in this disabled group too (Stage 5) -- Stage
    // 6 Task 7 enables it (see the routing test above); EDITOR remains the
    // plan's one genuinely out-of-scope button.
    AppContext ctx{};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    MainMenuScreen screen;
    screen.enter(ctx);

    clickButton(screen, ctx, kBtnEditor);
    CHECK_FALSE(rec.lastRequested.has_value());
    CHECK_FALSE(ctx.quitRequested);
}

// --- Corpus-gated: real TITLE.LBM loads, and the sprite cursor swaps hand ↔
//     sword on hover. ---

TEST_CASE("corpus: main menu loads TITLE.LBM and hover swaps hand and sword",
          "[corpus]") {
    const fs::path root = corpusRoot();
    const fs::path pics = root / "PICS";
    if (!fs::exists(pics / "TITLE.LBM"))
        SKIP("game data not present at " + (pics / "TITLE.LBM").string());

    AppContext ctx{};
    ctx.paths = GameDataPaths{root};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    ctx.cursor = SpriteCursor::load(pics);
    const IndexedImage fontSheet = loadLbm(pics / "FONTS.LBM");
    ctx.menuFont = std::make_unique<FontAtlas>(
        FontAtlas::carve(fontSheet, kMenuFontSpec));

    MainMenuScreen screen;
    screen.enter(ctx);
    CHECK_FALSE(rec.noticeShown);  // TITLE.LBM loaded cleanly

    // Pin the cursor by its DRAWN CONTENT, not just its shape index — an index
    // check alone passed even when the indices named the wrong frames (a wagon
    // and a paint palette). Draw the current shape at (100,100) over a sentinel
    // fill (254 — no cursor frame uses it) and probe the sheet-measured pixels
    // that separate the gauntleted hand (frame 8, 437 ink px) from the sabre
    // (frame 9, 97 ink px). Frames 8/9 have frame 0/1's silhouettes in other ink
    // indices (TITLE.LBM's palette range), so the ink values tell the pairs apart.
    // Values from MOUSE02.LBM (re/export/stage42-evidence/cursor_frames.py's cell layout).
    const int kSentinel = 254;
    auto inkCount = [&](const IndexedFramebuffer& fb, int ox, int oy) {
        int n = 0;
        for (int y = 0; y < 32; ++y)
            for (int x = 0; x < 32; ++x)
                if (fb.pixel(ox + x, oy + y) != kSentinel) ++n;
        return n;
    };

    // Menu resting cursor: the gauntleted pointing hand (cursor id 9 = frame 8, #214).
    CHECK(ctx.cursor->shape() == kCursorHand);
    {
        IndexedFramebuffer fb;
        fb.clear(kSentinel);
        ctx.cursor->draw(fb, 100, 100);
        CHECK(inkCount(fb, 100, 100) == 437);  // dense hand silhouette
        CHECK(fb.pixel(100, 100) == 45);       // gauntlet tip at cell (0,0); frame 0's is 111
        CHECK(fb.pixel(119, 114) == 83);       // hand ink where the sabre is blank; frame 0's is 49
        CHECK(fb.pixel(102, 108) == kSentinel);  // sabre-only cell: clear for the hand
    }

    // Hover an enabled button → the cavalry sabre (cursor id 10 = frame 9): a sparse, clearly
    // different silhouette.
    const Rect b = MainMenuScreen::buttonRect(kBtnBattles);
    screen.handleEvent(ctx, UiEvent::mouseMove(b.x + b.w / 2, b.y + b.h / 2));
    CHECK(ctx.cursor->shape() == kCursorSword);
    {
        IndexedFramebuffer fb;
        fb.clear(kSentinel);
        ctx.cursor->draw(fb, 100, 100);
        CHECK(inkCount(fb, 100, 100) == 97);   // thin blade, far fewer ink px
        CHECK(fb.pixel(100, 100) == 232);      // blade tip at cell (0,0); frame 1's is 56
        CHECK(fb.pixel(102, 108) == 112);      // sabre ink where the hand is blank; frame 1's is 35
        CHECK(fb.pixel(119, 114) == kSentinel);  // hand-only cell: clear for the sabre
    }

    // Move off any button → back to hand.
    screen.handleEvent(ctx, UiEvent::mouseMove(5, 5));
    CHECK(ctx.cursor->shape() == kCursorHand);

    // Hover a disabled button → stays hand (only enabled plates arm the sword).
    const Rect d = MainMenuScreen::buttonRect(kBtnEditor);
    screen.handleEvent(ctx, UiEvent::mouseMove(d.x + d.w / 2, d.y + d.h / 2));
    CHECK(ctx.cursor->shape() == kCursorHand);

    // The full paint path (background blit + plates + labels) must not crash.
    IndexedFramebuffer fb;
    REQUIRE_NOTHROW(screen.render(ctx, fb));

    // exit() resets the cursor to the default hand (frame 0) so neither menu
    // frame leaks into the next screen: arm the sword by hovering, then leave.
    screen.handleEvent(ctx, UiEvent::mouseMove(b.x + b.w / 2, b.y + b.h / 2));
    REQUIRE(ctx.cursor->shape() == kCursorSword);
    screen.exit(ctx);
    CHECK(ctx.cursor->shape() == kCursorDefault);
}
