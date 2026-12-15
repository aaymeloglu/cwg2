// LoadSaveShellScreen (shell/screens/load_save_screen.h): the in-engine "Load a
// Game"/"Save a Game" wood panel over the menu art. Lists ctx.userSaveDir's
// *.SAV stems (Stage 9 T4 -- NOT the corpus ctx.paths.saveDir(), spec Decision
// 8), fills the name field on selection, and (Load mode) routes Back/Escape to
// previousPhase() by default or a caller's setOnDismiss() override (the
// battle-menu overlay usage). Delete gates on a real confirm modal; Load
// parses for real (sniffing an original-format .SAV first); Save mode writes
// a caller-supplied SaveGame for real.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>

#include "battle/battle_model.h"
#include "corpus_util.h"
#include "gamedata/game_set.h"
#include "platform/framebuffer.h"
#include "rules/ai_planner.h"
#include "rules/battle_state.h"
#include "rules/campaign_army.h"
#include "rules/rng.h"
#include "shell/campaign_flow.h"
#include "shell/screens/list_skins.h"  // WellListSkin geometry for row clicks
#include "shell/screens/load_save_screen.h"
#include "shell_test_util.h"
#include "ui/font_atlas.h"
#include "ui/widget.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::test::corpusDataRoot;
using cwg2::test::narrowSyntheticFont;
using cwg2::test::RecordingScreenManager;
using cwg2::test::TempDir;
using cwg2::test::wideSyntheticFont;

namespace {

fs::path corpusRoot() { return corpusDataRoot() / "CWG2DATA"; }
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

void installGrayPalette(Harness& h) {
    std::array<Color, 256> gray{};
    for (int i = 0; i < 256; ++i) gray[i] = {uint8_t(i), uint8_t(i), uint8_t(i)};
    h.ctx.palette.setMaster(gray);
}

// Framebuffer point at the center of the k-th visible list row. The well
// interior and row height are the ones drawn by WoodListSkin.
UiEvent rowClick(int k) {
    const Rect w = LoadSaveShellScreen::wellRect();
    const int inX = w.x + WoodListSkin::kContentLeft;
    const int inY = w.y + WoodListSkin::kContentTop;
    return UiEvent::mouseDown(inX + 4, inY + k * WellListSkin::kRowHeight + 4);
}
// Center of a button.
UiEvent buttonDown(int id) {
    const Rect r = LoadSaveShellScreen::buttonRect(id);
    return UiEvent::mouseDown(r.x + r.w / 2, r.y + r.h / 2);
}

void clickButton(LoadSaveShellScreen& screen, AppContext& ctx, int id) {
    const UiEvent down = buttonDown(id);
    screen.handleEvent(ctx, down);
    screen.handleEvent(ctx, UiEvent::mouseUp(down.x, down.y));
}

// A temp save dir seeded with two dummy .SAV files (+ a non-save sibling that
// must be ignored). Points ctx.paths.root AND ctx.userSaveDir at it (Stage 9
// T4: listSaves() reads userSaveDir now, but ctx.paths still drives the
// TITLE.LBM art load) -- ctx.paths.root and userSaveDir happen to share a
// SAVEGAME subdirectory here for convenience, not because the production code
// ties them together (it deliberately doesn't, spec Decision 8). Art will be
// absent, so enter() raises an (incidental) notice; tests that assert on
// notices clear rec first. The two dummy files' content ("x") is deliberately
// NOT a valid save -- any test that actually LOADS one exercises the
// parse-failure path; dedicated tests below cover a genuinely valid save and
// an original-format sniff hit.
void seedSaves(Harness& h, const TempDir& dir) {
    fs::create_directories(dir.path() / "SAVEGAME");
    for (const char* name : {"ALPHA.SAV", "BRAVO.SAV", "ALPHA.SAF"}) {
        std::ofstream(dir.path() / "SAVEGAME" / name) << "x";
    }
    h.ctx.paths = GameDataPaths{dir.path()};
    h.ctx.userSaveDir = dir.path() / "SAVEGAME";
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

TEST_CASE("Load/Save plates capture a left press and act only on release inside", "[loadsave-buttons]") {
    Harness h;
    TempDir dir("loadsave_buttons");
    seedSaves(h, dir);
    installGrayPalette(h);
    LoadSaveShellScreen s;
    s.enter(h.ctx);
    h.rec.noticeShown = false;
    IndexedFramebuffer fb;
    const Rect back = LoadSaveShellScreen::buttonRect(kBackButton);
    for (int id : {kDeleteButton, kLoadButton, kBackButton}) {
        CAPTURE(id);
        const Rect r = LoadSaveShellScreen::buttonRect(id);
        const int x = r.x + r.w, y = r.y + r.h;  // inclusive bottom-right corner
        const auto bevel = [&] {
            s.render(h.ctx, fb);
            return int(fb.pixel(r.x, r.y));
        };
        if (id == kDeleteButton) {
            const auto raised = bevel();
            // Disabled plates ignore their command and retain the dim bevel.
            s.handleEvent(h.ctx, UiEvent::mouseDown(x, y));
            CHECK(bevel() == raised);
            s.handleEvent(h.ctx, UiEvent::mouseUp(x, y));
            CHECK_FALSE(s.deleteConfirmOpen());
            const auto first = rowClick(0);
            s.handleEvent(h.ctx, first);
            s.handleEvent(h.ctx, UiEvent::mouseUp(first.x, first.y));
        }
        const auto raised = bevel();
        const int inset = fb.pixel(r.x + 4, r.y + r.h - 1);
        REQUIRE(raised != inset);
        s.handleEvent(h.ctx, UiEvent::mouseDown(x, y));
        CHECK(bevel() == inset);
        s.handleEvent(h.ctx, UiEvent::mouseMove(x + 1, y));
        CHECK(bevel() == raised);
        s.handleEvent(h.ctx, UiEvent::mouseMove(x, y));
        CHECK(bevel() == inset);
        s.handleEvent(h.ctx, UiEvent::mouseUp(id == kBackButton ? x + 1 : back.x, back.y));
        CHECK(bevel() == raised);
        CHECK_FALSE(s.deleteConfirmOpen());
        CHECK_FALSE(h.rec.lastRequested);
        CHECK_FALSE(h.rec.noticeShown);
    }
    s.handleEvent(h.ctx, UiEvent::mouseDown(back.x, back.y));
    s.handleEvent(h.ctx, UiEvent::mouseUp(back.x + back.w, back.y + back.h));
    CHECK(h.rec.lastRequested == GamePhase::MainMenu);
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

TEST_CASE("a press below the last save clamps to it") {
    Harness h;
    TempDir dir("loadsave_deadzone");
    seedSaves(h, dir);  // only two rows
    LoadSaveShellScreen s;
    s.enter(h.ctx);

    s.handleEvent(h.ctx, rowClick(5));  // well below both entries
    CHECK(s.selectedRow() == 1);
    CHECK(s.nameText() == "BRAVO");
    s.handleEvent(h.ctx, UiEvent::mouseMove(rowClick(0).x, rowClick(0).y));
    CHECK(s.selectedRow() == 0);
    CHECK(s.nameText() == "ALPHA");
    CHECK(s.loadEnabled());
}

TEST_CASE("Releasing the same save row restores its edited name") {
    Harness h;
    TempDir dir("loadsave_reselect");
    seedSaves(h, dir);
    h.ctx.pendingLoadSaveMode = LoadSaveShellMode::kSave;
    LoadSaveShellScreen s;
    s.enter(h.ctx);
    const auto row = rowClick(0);
    s.handleEvent(h.ctx, row);
    s.handleEvent(h.ctx, UiEvent::mouseUp(row.x, row.y));
    s.handleEvent(h.ctx, UiEvent::text('X'));
    REQUIRE(s.nameText() != "ALPHA");
    s.handleEvent(h.ctx, row);
    CHECK(s.nameText() != "ALPHA");
    s.handleEvent(h.ctx, UiEvent::mouseUp(row.x, row.y));
    CHECK(s.nameText() == "ALPHA");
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

// --- Load mode: real parsing, sniffing, and degrade paths -------------------

TEST_CASE("Load: an unparseable save notifies and changes no phase (never crashes)") {
    Harness h;
    TempDir dir("loadsave_load");
    seedSaves(h, dir);  // ALPHA.SAV's content is "x" -- not valid save text
    LoadSaveShellScreen s;
    s.enter(h.ctx);
    s.handleEvent(h.ctx, rowClick(0));

    h.rec.noticeShown = false;
    h.rec.lastRequested.reset();
    REQUIRE_NOTHROW(clickButton(s, h.ctx, kLoadButton));
    CHECK(h.rec.noticeShown);
    CHECK_FALSE(h.rec.lastRequested.has_value());  // stays on the load screen
}

TEST_CASE("Load: an original-format .SAV is sniffed and refused with a notice") {
    Harness h;
    TempDir dir("loadsave_sniff");
    seedSaves(h, dir);
    // Overwrite ALPHA.SAV with genuine original-.SAV-shaped content (sav.md's
    // own 9-key flat manifest, no [save]/version marker) -- looksLikeOriginalSav's
    // own detection rule (shell/save_file.h).
    std::ofstream(dir.path() / "SAVEGAME" / "ALPHA.SAV") << "savegame=tutor1.saf\nmaphex=tutor1.mhx\n";
    LoadSaveShellScreen s;
    s.enter(h.ctx);
    s.handleEvent(h.ctx, rowClick(0));

    h.rec.noticeShown = false;
    REQUIRE_NOTHROW(clickButton(s, h.ctx, kLoadButton));
    CHECK(h.rec.noticeShown);
    // The SPECIFIC sniff wording, not just "some notice fired" -- a mutation
    // that disabled the sniff check outright would still show a notice (the
    // fallback parse of the same original-format text also fails to parse,
    // "Could not read that save"), so the generic noticeShown check alone
    // can't tell the two failure modes apart; the wording can.
    CHECK(h.rec.noticeText.find("original-format") != std::string::npos);
    CHECK_FALSE(h.rec.lastRequested.has_value());
}

TEST_CASE("Load: a genuinely valid save naming an unresolvable scenario notices and stays "
          "(never crashes, never half-applies) [Stage 9 T5 degrade]") {
    Harness h;
    TempDir dir("loadsave_valid_parse");
    fs::create_directories(dir.path() / "SAVEGAME");
    SaveGame sg;
    sg.scenarioStem = "BULL1";  // no SCENARIO dir exists under `dir` at all
    sg.displayName = "GOODSAVE";
    REQUIRE(writeSaveFile(dir.path() / "SAVEGAME" / "GOODSAVE.sav", sg));
    h.ctx.paths = GameDataPaths{dir.path()};
    h.ctx.userSaveDir = dir.path() / "SAVEGAME";
    LoadSaveShellScreen s;
    s.enter(h.ctx);
    s.handleEvent(h.ctx, rowClick(0));
    REQUIRE(s.nameText() == "GOODSAVE");

    h.rec.noticeShown = false;
    // The save text itself parses cleanly (proving parse success is NOT what's
    // under test here) but its scenarioStem resolves to nothing under this
    // temp dir -- findScenarioManifestByStem's own "empty = no match" contract
    // (load_save_screen.cpp's doLoad()). Reaching this branch without crashing,
    // never touching ctx.pendingBattle/pendingRestore, and never requesting a
    // phase change is exactly what's in scope here.
    REQUIRE_NOTHROW(clickButton(s, h.ctx, kLoadButton));
    CHECK(h.rec.noticeShown);
    // Distinct from BOTH the sniff wording and the generic parse-failure
    // wording -- an unresolvable-scenario notice must not be mistaken for
    // either.
    CHECK(h.rec.noticeText.find("original-format") == std::string::npos);
    CHECK(h.rec.noticeText.find("Could not read") == std::string::npos);
    CHECK(h.rec.noticeText.find("BULL1") != std::string::npos);
    CHECK_FALSE(h.rec.lastRequested.has_value());  // no phase change -- stays on the load screen
    CHECK_FALSE(h.ctx.pendingBattle);               // no half-applied load
    CHECK_FALSE(h.ctx.pendingRestore.has_value());
}

// --- Load mode: the full hand-off, real corpus scenario data -----------------

TEST_CASE("corpus: Load drives the real hand-off -- a valid save resolves its scenario, builds a "
          "restored BattleModel, populates the restore bundle, and requests GamePhase::Battle "
          "[Stage 9 T5]",
          "[corpus]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());
    Harness h;
    TempDir dir("loadsave_full_handoff");
    fs::create_directories(dir.path() / "SAVEGAME");

    // A real BULL1 battle state (buildBattleState alone, no attacks run) --
    // this test's own scope is the HAND-OFF plumbing (manifest resolution,
    // BattleModel construction, the restore bundle, the phase request), not
    // combat correctness (corpus_battle_test.cpp's own anchor invariants own
    // that).
    const GameDataPaths corpusPaths{corpusRoot()};
    const ScenarioSet set = loadScenarioSet(corpusPaths, corpusPaths.scenarioDir() / "BULL1.NSC");
    SaveGame sg;
    sg.scenarioStem = "BULL1";
    sg.displayName = "MIDBATL";
    sg.state = buildBattleState(set);
    REQUIRE(sg.state.units.size() >= 2);  // [INV] fixture precondition (moveUnit below needs a second unit)
    sg.playerSide = 1;
    sg.night = true;
    sg.selectedUnit = 0;
    sg.state.aiControlled = {false, true};
    sg.rngState = StdRng(42).serializeState();
    sg.aiRngState = StdRng(43).serializeState();
    AiPlan plan;
    plan.globalStrategy = 1;
    sg.aiPlans[1] = plan;

    // Exercise the production load path with a movement-formed stack.
    const int targetHex = sg.state.units[1].hexId;
    sg.state.moveUnit(0, targetHex);
    REQUIRE(sg.state.unitsAt(targetHex) == std::vector<int>{1, 0});
    REQUIRE(writeSaveFile(dir.path() / "SAVEGAME" / "MIDBATL.sav", sg));

    // ctx.paths must resolve the REAL corpus scenario dir (BULL1.NSC lives
    // there, not under the temp save dir) -- userSaveDir stays the temp dir,
    // same "two independent roots" shape production wiring uses (main()'s own
    // ctx.paths vs ctx.userSaveDir citation, screen.h).
    h.ctx.paths = corpusPaths;
    h.ctx.userSaveDir = dir.path() / "SAVEGAME";
    LoadSaveShellScreen s;
    s.enter(h.ctx);
    s.handleEvent(h.ctx, rowClick(0));
    REQUIRE(s.nameText() == "MIDBATL");

    h.rec.noticeShown = false;
    REQUIRE_NOTHROW(clickButton(s, h.ctx, kLoadButton));
    CHECK_FALSE(h.rec.noticeShown);  // a successful load shows no notice
    REQUIRE(h.rec.lastRequested.has_value());
    CHECK(*h.rec.lastRequested == GamePhase::Battle);

    REQUIRE(h.ctx.pendingBattle);
    CHECK(h.ctx.pendingBattle->set.manifestPath.stem().string() == "BULL1");
    CHECK(h.ctx.pendingBattle->state.units.size() == sg.state.units.size());
    CHECK(h.ctx.pendingBattle->playerSide == 1);
    CHECK_FALSE(h.ctx.pendingBattle->night);  // not read back: BattleScreen::enter() takes it from the turn (#146)
    CHECK(h.ctx.pendingBattle->selectedUnit == 0);
    CHECK(h.ctx.pendingBattle->state.aiControlled == std::array<bool, 2>{false, true});
    CHECK(h.ctx.pendingBattle->state.unitsAt(targetHex) == std::vector<int>{0, 1});

    REQUIRE(h.ctx.pendingRestore.has_value());
    CHECK(h.ctx.pendingRestore->rngState == sg.rngState);
    CHECK(h.ctx.pendingRestore->aiRngState == sg.aiRngState);
    CHECK(h.ctx.pendingRestore->displayName == "MIDBATL");
    REQUIRE(h.ctx.pendingRestore->aiPlans[1].has_value());
    CHECK(h.ctx.pendingRestore->aiPlans[1]->globalStrategy == 1);
}

TEST_CASE("corpus: Load with a corrupt/truncated file notices and stays -- no crash, no "
          "half-applied state [Stage 9 T5 degrade]",
          "[corpus]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());
    Harness h;
    TempDir dir("loadsave_corrupt");
    fs::create_directories(dir.path() / "SAVEGAME");
    std::ofstream(dir.path() / "SAVEGAME" / "BROKEN.sav") << "[save]\nversion=not-a-number\n";
    h.ctx.paths = GameDataPaths{corpusRoot()};
    h.ctx.userSaveDir = dir.path() / "SAVEGAME";
    LoadSaveShellScreen s;
    s.enter(h.ctx);
    s.handleEvent(h.ctx, rowClick(0));

    h.rec.noticeShown = false;
    REQUIRE_NOTHROW(clickButton(s, h.ctx, kLoadButton));
    CHECK(h.rec.noticeShown);
    CHECK_FALSE(h.rec.lastRequested.has_value());
    CHECK_FALSE(h.ctx.pendingBattle);
    CHECK_FALSE(h.ctx.pendingRestore.has_value());
}

TEST_CASE("corpus: failed restore preserves an existing pending battle", "[corpus]") {
    if (!haveCorpus()) SKIP("game data not present");
    Harness h;
    TempDir dir("loadsave_invalid_restore");
    h.ctx.paths = GameDataPaths{corpusRoot()};
    h.ctx.userSaveDir = dir.path() / "SAVEGAME";
    const auto set = loadScenarioSet(h.ctx.paths, h.ctx.paths.scenarioDir() / "BULL1.NSC");
    h.ctx.pendingBattle = std::make_unique<BattleModel>(set);
    auto* const previous = h.ctx.pendingBattle.get();
    SaveGame saved;
    saved.scenarioStem = "BULL1";
    saved.displayName = "INVALID";
    saved.state = buildBattleState(set);
    saved.rngState = StdRng(42).serializeState();
    saved.aiRngState = StdRng(43).serializeState();
    for (bool invalidRng : {false, true}) {
        INFO("invalid RNG: " << invalidRng);
        SaveGame bad = saved;
        if (invalidRng) bad.aiRngState = "garbage";
        else bad.state.units[0].leaderIdx = 999999;
        REQUIRE(writeSaveFile(h.ctx.userSaveDir / "INVALID.sav", bad));
        LoadSaveShellScreen screen;
        screen.enter(h.ctx);
        screen.handleEvent(h.ctx, rowClick(0));
        h.rec.noticeShown = false;
        REQUIRE_NOTHROW(clickButton(screen, h.ctx, kLoadButton));
        CHECK(h.rec.noticeShown);
        CHECK_FALSE(h.rec.lastRequested);
        CHECK(h.ctx.pendingBattle.get() == previous);
        CHECK(h.ctx.pendingBattle->state == saved.state);
        CHECK_FALSE(h.ctx.pendingRestore);
    }
}

// --- Delete: gated on a real confirm modal ----------------------------------

TEST_CASE("Delete opens a confirm modal naming the save; files untouched until answered") {
    Harness h;
    TempDir dir("loadsave_delete_open");
    seedSaves(h, dir);
    LoadSaveShellScreen s;
    s.enter(h.ctx);
    s.handleEvent(h.ctx, rowClick(0));  // ALPHA

    clickButton(s, h.ctx, kDeleteButton);
    REQUIRE(s.deleteConfirmOpen());
    CHECK(s.deleteConfirm()->message().find("ALPHA") != std::string::npos);
    CHECK(fs::exists(dir.path() / "SAVEGAME" / "ALPHA.SAV"));
    CHECK(s.saveCount() == 2);
}

TEST_CASE("Delete: No/Escape cancels -- nothing is removed") {
    Harness h;
    TempDir dir("loadsave_delete_cancel");
    seedSaves(h, dir);
    LoadSaveShellScreen s;
    s.enter(h.ctx);
    s.handleEvent(h.ctx, rowClick(0));
    clickButton(s, h.ctx, kDeleteButton);
    REQUIRE(s.deleteConfirmOpen());

    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));  // No
    CHECK_FALSE(s.deleteConfirmOpen());
    CHECK(fs::exists(dir.path() / "SAVEGAME" / "ALPHA.SAV"));
    CHECK(fs::exists(dir.path() / "SAVEGAME" / "ALPHA.SAF"));  // sibling untouched too
    CHECK(s.saveCount() == 2);
}

TEST_CASE("Delete: Yes removes the .sav file and refreshes the list") {
    Harness h;
    TempDir dir("loadsave_delete_confirm");
    seedSaves(h, dir);
    LoadSaveShellScreen s;
    s.enter(h.ctx);
    s.handleEvent(h.ctx, rowClick(0));  // ALPHA
    REQUIRE(s.nameText() == "ALPHA");

    clickButton(s, h.ctx, kDeleteButton);
    REQUIRE(s.deleteConfirmOpen());
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // Yes
    CHECK_FALSE(s.deleteConfirmOpen());

    CHECK_FALSE(fs::exists(dir.path() / "SAVEGAME" / "ALPHA.SAV"));
    CHECK(fs::exists(dir.path() / "SAVEGAME" / "BRAVO.SAV"));  // the other save survives
    REQUIRE(s.saveCount() == 1);
    CHECK(s.saves()[0] == "BRAVO");
    CHECK(s.selectedRow() == -1);  // ListBox::setItems reset it -- nothing points at the gone row
    CHECK(s.nameText().empty());   // the field named the JUST-deleted save; cleared
}

TEST_CASE("Delete's confirm swallows other input while open") {
    Harness h;
    TempDir dir("loadsave_delete_swallow");
    seedSaves(h, dir);
    LoadSaveShellScreen s;
    s.enter(h.ctx);
    s.handleEvent(h.ctx, rowClick(0));
    clickButton(s, h.ctx, kDeleteButton);
    REQUIRE(s.deleteConfirmOpen());

    s.handleEvent(h.ctx, UiEvent::text('Z'));  // must NOT reach the name field
    CHECK(s.nameText() == "ALPHA");
}

TEST_CASE("Load/Delete with no selection do nothing") {
    Harness h;
    TempDir dir("loadsave_noselect");
    seedSaves(h, dir);
    LoadSaveShellScreen s;
    s.enter(h.ctx);

    h.rec.noticeShown = false;
    clickButton(s, h.ctx, kLoadButton);
    clickButton(s, h.ctx, kDeleteButton);
    CHECK_FALSE(h.rec.noticeShown);
    CHECK_FALSE(s.deleteConfirmOpen());
    CHECK_FALSE(h.rec.lastRequested.has_value());
}

TEST_CASE("a held Enter's auto-repeat does not re-trigger Load") {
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
    CHECK(h.rec.noticeShown);        // genuine press actually attempts the load
}

// --- Save mode (Stage 9 T4: entered from the battle menu) -------------------

TEST_CASE("Load mode is the default when ctx.pendingLoadSaveMode is left unset") {
    Harness h;
    TempDir dir("loadsave_loadmode_default");
    h.ctx.paths = GameDataPaths{dir.path()};
    LoadSaveShellScreen s;
    s.enter(h.ctx);
    CHECK(s.mode() == LoadSaveShellMode::kLoad);
}

TEST_CASE("Save mode: enter() reads ctx.pendingLoadSaveMode/pendingSaveName") {
    Harness h;
    TempDir dir("loadsave_savemode");
    h.ctx.paths = GameDataPaths{dir.path()};
    h.ctx.userSaveDir = dir.path() / "SAVEGAME";
    h.ctx.pendingLoadSaveMode = LoadSaveShellMode::kSave;
    h.ctx.pendingSaveName = "EXISTING";
    LoadSaveShellScreen s;
    s.enter(h.ctx);

    CHECK(s.mode() == LoadSaveShellMode::kSave);
    CHECK(s.nameText() == "EXISTING");
    CHECK_FALSE(s.loadEnabled());  // Load's own accessor is false outside Load mode
    CHECK(s.saveEnabled());        // non-empty pre-filled name
}

TEST_CASE("Save mode: an empty name field disables Save; Enter is a no-op") {
    Harness h;
    TempDir dir("loadsave_save_empty");
    h.ctx.paths = GameDataPaths{dir.path()};
    h.ctx.userSaveDir = dir.path() / "SAVEGAME";
    h.ctx.pendingLoadSaveMode = LoadSaveShellMode::kSave;
    LoadSaveShellScreen s;
    s.setPendingSaveGame(SaveGame{});
    s.enter(h.ctx);

    CHECK_FALSE(s.saveEnabled());
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    CHECK_FALSE(fs::exists(dir.path() / "SAVEGAME"));  // never even created
}

TEST_CASE("Save mode: Save with no pending SaveGame refuses with a notice, writes nothing") {
    Harness h;
    TempDir dir("loadsave_save_nopending");
    h.ctx.paths = GameDataPaths{dir.path()};
    h.ctx.userSaveDir = dir.path() / "SAVEGAME";
    h.ctx.pendingLoadSaveMode = LoadSaveShellMode::kSave;
    LoadSaveShellScreen s;
    s.enter(h.ctx);  // no setPendingSaveGame() -- the "reached Save mode wrong" case
    s.handleEvent(h.ctx, UiEvent::text('X'));

    h.rec.noticeShown = false;
    clickButton(s, h.ctx, kLoadButton);  // this button is Save in this mode
    CHECK(h.rec.noticeShown);
    CHECK_FALSE(fs::exists(dir.path() / "SAVEGAME"));
}

TEST_CASE("Save mode: Save writes a real file, sets lastSavedName(), and calls onDismiss") {
    Harness h;
    TempDir dir("loadsave_save_write");
    h.ctx.paths = GameDataPaths{dir.path()};
    h.ctx.userSaveDir = dir.path() / "SAVEGAME";
    h.ctx.pendingLoadSaveMode = LoadSaveShellMode::kSave;
    LoadSaveShellScreen s;
    SaveGame sg;
    sg.scenarioStem = "BULL1";
    sg.playerSide = 1;
    s.setPendingSaveGame(sg);
    bool dismissed = false;
    s.setOnDismiss([&](AppContext&) { dismissed = true; });
    s.enter(h.ctx);

    for (char c : std::string("MYSAVE")) s.handleEvent(h.ctx, UiEvent::text(c));
    const UiEvent down = buttonDown(kLoadButton);
    s.handleEvent(h.ctx, down);
    CHECK_FALSE(dismissed);
    CHECK_FALSE(fs::exists(h.ctx.userSaveDir / "MYSAVE.sav"));
    s.handleEvent(h.ctx, UiEvent::mouseUp(down.x, down.y));

    CHECK(dismissed);
    CHECK(s.lastSavedName() == "MYSAVE");
    REQUIRE(fs::exists(dir.path() / "SAVEGAME" / "MYSAVE.sav"));

    std::string err;
    const std::optional<SaveGame> loaded = loadSaveFile(dir.path() / "SAVEGAME" / "MYSAVE.sav", &err);
    REQUIRE(loaded.has_value());
    CHECK(loaded->scenarioStem == "BULL1");
    CHECK(loaded->displayName == "MYSAVE");
    CHECK(loaded->playerSide == 1);
}

// --- Back / Escape return to the caller -------------------------------------

TEST_CASE("Back button returns to the caller (previousPhase)") {
    Harness h;
    TempDir dir("loadsave_back");
    seedSaves(h, dir);
    LoadSaveShellScreen s;
    s.enter(h.ctx);

    clickButton(s, h.ctx, kBackButton);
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

// --- Name field font (GH #7 review round, following GH #24's Options fix) --

TEST_CASE("GH #7 fix: the save-name field draws with menuFont, not smallFont") {
    // Same swap OptionsScreen::chromeFont already made for GH #24: ctx.menuFont
    // gets the WIDE synthetic font, ctx.smallFont the NARROW one -- the
    // opposite of what load_save_screen.cpp used to prefer for this field
    // (ctx.smallFont ?: ctx.menuFont). If the screen still picked smallFont
    // (the pre-fix order), the typed name would render at the NARROW font's
    // width; this asserts it renders at the WIDE one's instead -- the same
    // "which font actually drew this" technique options_screen_test.cpp's own
    // GH #24/#7 regression test uses.
    Harness h;
    TempDir dir("loadsave_font");
    h.ctx.paths = GameDataPaths{dir.path()};  // no PICS/TITLE.LBM -> art load
                                               // fails, degrading to a plain
                                               // clear + the notice (never a
                                               // crash); resolveColors() then
                                               // runs against the palette we
                                               // set below, not a failed load.
    // A real gray ramp -- resolveColors() needs distinct palette entries to
    // give the field's ink and gold background different indices; the
    // default all-black master would collapse both to the same nearest
    // index and make ink undetectable regardless of font.
    installGrayPalette(h);
    h.ctx.menuFont = std::make_unique<FontAtlas>(wideSyntheticFont());
    h.ctx.smallFont = std::make_unique<FontAtlas>(narrowSyntheticFont());

    LoadSaveShellScreen s;
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::text('N'));
    s.handleEvent(h.ctx, UiEvent::text('E'));
    s.handleEvent(h.ctx, UiEvent::text('W'));
    REQUIRE(s.nameText() == "NEW");

    IndexedFramebuffer fb;
    s.render(h.ctx, fb);

    // "NEW" (3 chars, no spaces) -- expected ink span under EACH font, per
    // FontAtlas::drawText's plain glyphWidth sum (color-override path, no
    // kerning -- the name field draws with drawText, not drawTextPreserve).
    const int wideWidth = h.ctx.menuFont->textWidth("NEW");
    const int narrowWidth = h.ctx.smallFont->textWidth("NEW");
    REQUIRE(wideWidth > narrowWidth);  // the two synthetic fonts really do differ

    // Scan the name field's interior (render()'s own 3px inset, load_save_
    // screen.cpp's `nin` rect) for the leftmost/rightmost inked column -- the
    // typed name's own drawn span (the caret's 1px tail sits right at the
    // text's own right edge, within tolerance below). The background sample
    // is taken 1px left of the text origin (field.x + 2): the field's sunken
    // bevel occupies exactly the first/last 2px of kNameField (drawSunkenBevel
    // in load_save_screen.cpp), so field.x + 1 (2px in) would read the bevel's
    // own dark line, not the plain gold interior, and falsely register every
    // column as "ink".
    const Rect field = LoadSaveShellScreen::nameFieldRect();
    const int textX = field.x + 3, textY = field.y + 3;
    const int bg = fb.pixel(field.x + 2, textY);
    int leftInk = -1, rightInk = -1;
    for (int x = textX; x < textX + wideWidth + 10; ++x) {
        bool inkHere = false;
        for (int y = textY; y < textY + field.h - 6; ++y)
            if (fb.pixel(x, y) != bg) inkHere = true;
        if (inkHere) {
            if (leftInk < 0) leftInk = x;
            rightInk = x;
        }
    }
    REQUIRE(leftInk >= 0);  // the field actually drew something
    const int renderedSpan = rightInk - leftInk + 1;
    // Within a few px of the WIDE font's width, and clearly NOT the narrow one's.
    CHECK(renderedSpan > narrowWidth + 5);
    CHECK(std::abs(renderedSpan - wideWidth) <= 3);
}

// --- Corpus: the shipped tutorial saves must NOT appear (spec Decision 8) --

TEST_CASE("corpus: the CORPUS SAVEGAME dir (TUTOR1/2) is never listed", "[corpus]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());
    Harness h;
    h.ctx.paths = GameDataPaths{corpusRoot()};  // TITLE.LBM art still loads from here
    // ctx.userSaveDir is deliberately LEFT UNSET -- the regression this proves:
    // listSaves() must read userSaveDir, NOT ctx.paths.saveDir() (which WOULD
    // resolve to corpusRoot()/SAVEGAME, TUTOR1/2's actual home in the
    // gitignored corpus tree). Reverting listSaves() back to ctx.paths.saveDir()
    // would make this fail.
    LoadSaveShellScreen s;
    REQUIRE_NOTHROW(s.enter(h.ctx));

    CHECK(s.saveCount() == 0);
    CHECK(std::find(s.saves().begin(), s.saves().end(), "TUTOR1") == s.saves().end());
    CHECK(std::find(s.saves().begin(), s.saves().end(), "TUTOR2") == s.saves().end());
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

TEST_CASE("corpus: Load resumes a campaign save's campaign and clears it for a standalone save [Stage 39]",
          "[corpus][stage39]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());
    const GameDataPaths corpusPaths{corpusRoot()};
    const fs::path manifest = corpusPaths.scenarioDir() / "BULL1.NSC";
    // Battle 2 restores over the saved army (Stage 40): here BULL1's own records, without the file
    // rows, which the save does not hold.
    CampaignSave saved{"BullRun.cmp", 1, 1, "Bull1", {{"First Bull Run", 4}}, {10, 20}, {3, 4}, {50, 60}};
    saved.army = seedArmy(loadScenarioSet(corpusPaths, manifest).roster);
    for (OrgRecord& o : saved.army.orgs) o.raw.clear();
    for (LeaderRecord& l : saved.army.leaders) l.raw.clear();
    SaveGame sg;
    sg.scenarioStem = "BULL1";
    sg.state = buildBattleState(loadCarriedCampaignBattle(corpusPaths, manifest, saved.army));
    sg.rngState = StdRng(42).serializeState();
    sg.aiRngState = StdRng(43).serializeState();

    TempDir dir("loadsave_campaign");
    fs::create_directories(dir.path() / "SAVEGAME");
    sg.displayName = "CAMP";
    sg.campaign = saved;
    REQUIRE(writeSaveFile(dir.path() / "SAVEGAME" / "CAMP.sav", sg));
    sg.displayName = "SOLO";
    sg.campaign.reset();
    REQUIRE(writeSaveFile(dir.path() / "SAVEGAME" / "SOLO.sav", sg));

    Harness h;
    h.ctx.paths = corpusPaths;
    h.ctx.userSaveDir = dir.path() / "SAVEGAME";
    auto load = [&](const char* name) {
        LoadSaveShellScreen s;
        s.enter(h.ctx);
        for (int row = 0; row < 2 && s.nameText() != name; ++row) s.handleEvent(h.ctx, rowClick(row));
        REQUIRE(s.nameText() == name);
        h.rec.noticeShown = false;
        clickButton(s, h.ctx, kLoadButton);
        CHECK_FALSE(h.rec.noticeShown);
    };

    load("CAMP");
    REQUIRE(h.ctx.campaign.has_value());
    CHECK(campaignSaveOf(*h.ctx.campaign) == saved);
    CHECK(h.ctx.campaign->info.fullName.size() > 0);
    CHECK(firstBattleStem(h.ctx.campaign->table) == "BlackH");

    load("SOLO");
    CHECK_FALSE(h.ctx.campaign.has_value());
}

TEST_CASE("Stage 55 #290: a right press on a row or Back does nothing (004d4580's widgets, 0x201 only)",
          "[stage55]") {
    Harness h;
    TempDir dir("loadsave_right");
    seedSaves(h, dir);
    LoadSaveShellScreen s;
    s.enter(h.ctx);
    h.rec.lastRequested.reset();
    for (UiEvent e : {rowClick(1), buttonDown(kBackButton)}) {
        e.rightButton = true;
        s.handleEvent(h.ctx, e);
    }
    CHECK(s.selectedRow() != 1);
    CHECK_FALSE(h.rec.lastRequested.has_value());
    s.handleEvent(h.ctx, rowClick(1));
    CHECK(s.selectedRow() == 1);
}
