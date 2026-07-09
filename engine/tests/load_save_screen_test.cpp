// LoadSaveShellScreen (shell/screens/load_save_screen.h): the in-engine "Load a
// Game" wood panel over the menu art. Lists saveDir()'s *.SAV stems, fills the
// name field on selection, and routes Back/Escape to previousPhase(); Load and
// Delete only raise a Stage 8 boundary notice and touch no files (Stage 4 shell).
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "platform/framebuffer.h"
#include "shell/screens/list_skins.h"  // WellListSkin geometry for row clicks
#include "shell/screens/load_save_screen.h"
#include "shell_test_util.h"
#include "ui/widget.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::test::RecordingScreenManager;
using cwg2::test::TempDir;

namespace {

fs::path corpusRoot() { return fs::path(CWG2_REPO_ROOT) / "iso" / "CWG2DATA"; }
bool haveCorpus() {
    return fs::exists(corpusRoot() / "PICS" / "TITLE.LBM") &&
           fs::is_directory(corpusRoot() / "SAVEGAME");
}

// A ctx wired with a RecordingScreenManager whose previousPhase() reports
// MainMenu — the caller of the load screen in the shipped flow (LOAD SAVED GAME
// on the menu). Screens read previousPhase(), never a hardcoded phase.
struct Harness {
    RecordingScreenManager rec;
    AppContext ctx{};
    Harness() {
        ctx.screens = &rec;
        rec.cannedPrevious = GamePhase::MainMenu;
    }
};

// Framebuffer point at the center of the k-th visible list row. The well
// interior is inside the gold frame (kFrameInset) and each row is kRowHeight.
UiEvent rowClick(int k) {
    const Rect w = LoadSaveShellScreen::wellRect();
    const int inX = w.x + WellListSkin::kFrameInset;
    const int inY = w.y + WellListSkin::kFrameInset;
    return UiEvent::mouseDown(inX + 4, inY + k * WellListSkin::kRowHeight + 4);
}
// Center of a button.
UiEvent btnClick(int id) {
    const Rect r = LoadSaveShellScreen::buttonRect(id);
    return UiEvent::mouseDown(r.x + r.w / 2, r.y + r.h / 2);
}

// A temp save dir seeded with two dummy .SAV files (+ a non-save sibling that
// must be ignored). Points ctx.paths.root at it. Art will be absent, so enter()
// raises an (incidental) notice; tests that assert on notices clear rec first.
void seedSaves(Harness& h, const TempDir& dir) {
    fs::create_directories(dir.path() / "SAVEGAME");
    for (const char* name : {"ALPHA.SAV", "BRAVO.SAV", "ALPHA.SAF"}) {
        std::ofstream(dir.path() / "SAVEGAME" / name) << "x";
    }
    h.ctx.paths = GameDataPaths{dir.path()};
}

}  // namespace

// --- Geometry sanity --------------------------------------------------------

TEST_CASE("panel matches the decomp blit rect and holds its widgets") {
    CHECK(LoadSaveShellScreen::panelRect().x == 100);
    CHECK(LoadSaveShellScreen::panelRect().y == 120);
    CHECK(LoadSaveShellScreen::buttonRect(kBackButton).w > 0);
    CHECK(LoadSaveShellScreen::buttonRect(0).w == 0);  // out-of-range = empty
    // The name field and list well sit inside the panel.
    const Rect p = LoadSaveShellScreen::panelRect();
    for (Rect r : {LoadSaveShellScreen::nameFieldRect(),
                   LoadSaveShellScreen::wellRect()}) {
        CHECK(r.x >= p.x);
        CHECK(r.y >= p.y);
        CHECK(r.x + r.w <= p.x + p.w);
        CHECK(r.y + r.h <= p.y + p.h);
    }
}

// --- Save listing (temp dir, no corpus needed) ------------------------------

TEST_CASE("lists only *.SAV files, by stem, and ignores siblings") {
    Harness h;
    TempDir dir("loadsave_list");
    seedSaves(h, dir);
    LoadSaveShellScreen s;
    s.enter(h.ctx);

    REQUIRE(s.saveCount() == 2);       // ALPHA.SAF is not a save
    CHECK(s.saves()[0] == "ALPHA");    // sorted, extension stripped
    CHECK(s.saves()[1] == "BRAVO");
    CHECK(s.selectedRow() == -1);      // nothing selected on entry
    CHECK_FALSE(s.loadEnabled());
    CHECK_FALSE(s.deleteEnabled());
}

TEST_CASE("an absent save dir yields an empty list, not a crash") {
    Harness h;
    TempDir dir("loadsave_nodir");  // has no SAVEGAME subdir
    h.ctx.paths = GameDataPaths{dir.path()};
    LoadSaveShellScreen s;
    REQUIRE_NOTHROW(s.enter(h.ctx));
    CHECK(s.saveCount() == 0);
    CHECK_FALSE(s.loadEnabled());
    CHECK_FALSE(s.deleteEnabled());
}

// --- Selection --------------------------------------------------------------

TEST_CASE("selecting a row fills the name field with the save name") {
    Harness h;
    TempDir dir("loadsave_select");
    seedSaves(h, dir);
    LoadSaveShellScreen s;
    s.enter(h.ctx);

    s.handleEvent(h.ctx, rowClick(1));
    CHECK(s.selectedRow() == 1);
    CHECK(s.nameText() == "BRAVO");
    CHECK(s.loadEnabled());
    CHECK(s.deleteEnabled());
}

TEST_CASE("a click in the well's dead zone below the last row selects nothing") {
    Harness h;
    TempDir dir("loadsave_deadzone");
    seedSaves(h, dir);  // only two rows
    LoadSaveShellScreen s;
    s.enter(h.ctx);

    s.handleEvent(h.ctx, rowClick(5));  // well below both entries
    CHECK(s.selectedRow() == -1);
    CHECK_FALSE(s.loadEnabled());
}

TEST_CASE("keyboard navigation lands on the top row then clamps at both ends") {
    Harness h;
    TempDir dir("loadsave_nav");
    seedSaves(h, dir);
    LoadSaveShellScreen s;
    s.enter(h.ctx);

    s.handleEvent(h.ctx, UiEvent::key(UiKey::Up));    // nothing selected -> top
    CHECK(s.selectedRow() == 0);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Up));    // clamps at 0, holds
    CHECK(s.selectedRow() == 0);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Down));
    CHECK(s.selectedRow() == 1);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Down));  // clamps at last row
    CHECK(s.selectedRow() == 1);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::PageDown));
    CHECK(s.selectedRow() == 1);
}

// --- Stage 8 boundaries: Load/Delete notify, never touch files --------------

TEST_CASE("Load with a selection raises the Stage 8 notice and changes no phase") {
    Harness h;
    TempDir dir("loadsave_load");
    seedSaves(h, dir);
    LoadSaveShellScreen s;
    s.enter(h.ctx);
    s.handleEvent(h.ctx, rowClick(0));

    h.rec.noticeShown = false;
    h.rec.lastRequested.reset();
    s.handleEvent(h.ctx, btnClick(kLoadButton));
    CHECK(h.rec.noticeShown);
    CHECK_FALSE(h.rec.lastRequested.has_value());  // stays on the load screen
}

TEST_CASE("Delete with a selection notifies and deletes no file") {
    Harness h;
    TempDir dir("loadsave_delete");
    seedSaves(h, dir);
    LoadSaveShellScreen s;
    s.enter(h.ctx);
    s.handleEvent(h.ctx, rowClick(0));

    h.rec.noticeShown = false;
    s.handleEvent(h.ctx, btnClick(kDeleteButton));
    CHECK(h.rec.noticeShown);
    // The save file (and its siblings) are untouched — deletion is Stage 8.
    CHECK(fs::exists(dir.path() / "SAVEGAME" / "ALPHA.SAV"));
    CHECK(fs::exists(dir.path() / "SAVEGAME" / "ALPHA.SAF"));
    CHECK(s.saveCount() == 2);
}

TEST_CASE("a held Enter's auto-repeat does not re-raise the Stage 8 notice") {
    Harness h;
    TempDir dir("loadsave_enter_repeat");
    seedSaves(h, dir);
    LoadSaveShellScreen s;
    s.enter(h.ctx);
    s.handleEvent(h.ctx, rowClick(0));  // a selection makes Load live

    h.rec.noticeShown = false;
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter, /*shift=*/false, /*isRepeat=*/true));
    CHECK_FALSE(h.rec.noticeShown);  // repeat is inert
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter, /*shift=*/false, /*isRepeat=*/false));
    CHECK(h.rec.noticeShown);        // genuine press raises the boundary notice
}

TEST_CASE("Load/Delete with no selection do nothing") {
    Harness h;
    TempDir dir("loadsave_noselect");
    seedSaves(h, dir);
    LoadSaveShellScreen s;
    s.enter(h.ctx);

    h.rec.noticeShown = false;
    s.handleEvent(h.ctx, btnClick(kLoadButton));
    s.handleEvent(h.ctx, btnClick(kDeleteButton));
    CHECK_FALSE(h.rec.noticeShown);
    CHECK_FALSE(h.rec.lastRequested.has_value());
}

// --- Back / Escape return to the caller -------------------------------------

TEST_CASE("Back button returns to the caller (previousPhase)") {
    Harness h;
    TempDir dir("loadsave_back");
    seedSaves(h, dir);
    LoadSaveShellScreen s;
    s.enter(h.ctx);

    s.handleEvent(h.ctx, btnClick(kBackButton));
    REQUIRE(h.rec.lastRequested.has_value());
    CHECK(*h.rec.lastRequested == GamePhase::MainMenu);
}

TEST_CASE("Escape returns to the caller (previousPhase)") {
    Harness h;
    TempDir dir("loadsave_esc");
    seedSaves(h, dir);
    LoadSaveShellScreen s;
    s.enter(h.ctx);

    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));
    REQUIRE(h.rec.lastRequested.has_value());
    CHECK(*h.rec.lastRequested == GamePhase::MainMenu);
}

// --- Name field: held Backspace repeats (Task 21 repeat-gate consequence) ----

TEST_CASE("a repeat Backspace erases in the name field (held key repeats)") {
    Harness h;
    TempDir dir("loadsave_repeat");
    seedSaves(h, dir);
    LoadSaveShellScreen s;
    s.enter(h.ctx);
    s.handleEvent(h.ctx, rowClick(0));  // name field := "ALPHA"
    REQUIRE(s.nameText() == "ALPHA");

    // The screen forwards KeyDown to the field regardless of the repeat flag, so
    // a held Backspace (isRepeat=true) still erases — the behaviour main()'s
    // repeat-gate move enables.
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Backspace, false, /*isRepeat=*/true));
    CHECK(s.nameText() == "ALPH");
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Backspace, false, /*isRepeat=*/true));
    CHECK(s.nameText() == "ALP");
}

TEST_CASE("typing in the name field appends printable characters") {
    Harness h;
    TempDir dir("loadsave_type");
    seedSaves(h, dir);
    LoadSaveShellScreen s;
    s.enter(h.ctx);

    s.handleEvent(h.ctx, UiEvent::text('N'));
    s.handleEvent(h.ctx, UiEvent::text('E'));
    s.handleEvent(h.ctx, UiEvent::text('W'));
    CHECK(s.nameText() == "NEW");
}

// --- Corpus: the shipped tutorial saves appear -----------------------------

TEST_CASE("corpus: the SAVEGAME dir lists the two tutorial saves", "[corpus]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());
    Harness h;
    h.ctx.paths = GameDataPaths{corpusRoot()};
    LoadSaveShellScreen s;
    REQUIRE_NOTHROW(s.enter(h.ctx));

    CHECK_FALSE(h.rec.noticeShown);  // TITLE.LBM loaded, clean list -> no notice
    REQUIRE(s.saveCount() >= 2);
    CHECK(std::find(s.saves().begin(), s.saves().end(), "TUTOR1") != s.saves().end());
    CHECK(std::find(s.saves().begin(), s.saves().end(), "TUTOR2") != s.saves().end());
}

TEST_CASE("corpus: enter renders without throwing", "[corpus]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());
    Harness h;
    h.ctx.paths = GameDataPaths{corpusRoot()};
    LoadSaveShellScreen s;
    s.enter(h.ctx);
    IndexedFramebuffer fb;
    REQUIRE_NOTHROW(s.render(h.ctx, fb));  // no font in ctx: chrome only, no crash
}
