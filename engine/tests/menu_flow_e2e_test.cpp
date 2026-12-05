// Stage 7 Task 15 fix round (owner playtest bug, wave 1): "I chose
// confederacy, did some stuff, now it's the union's turn... and I'm still
// controlling the union." Every AI test that existed before this file drove
// BattleScreen DIRECTLY (ai_turn_test.cpp) or via a hand-built BattleScreen
// bypassing the real menu chain (ai_battle_e2e_test.cpp's own Harness) --
// none of them ever walked main.cpp's ACTUAL screen graph the way the owner
// did (MainMenuScreen -> ScenarioSelectScreen -> BriefingScreen ->
// BattleScreen, each one built by the SAME ScreenManager::Factory shape
// main.cpp itself uses, consuming ctx.pendingBattle the same way). This file
// is that walk. It reproduces two independent, compounding root causes:
//
//   1) THE DEADLOCK (battle_screen.cpp's update(), fixed alongside this
//      file): beginHalfModalSequence() unconditionally opens the incoming
//      side's handover modal as turnModal_ -- including when the incoming
//      side is AI-controlled, where ai_turn_driver.h's own
//      dismissIncomingHandoverModal() exists specifically to clear it
//      SILENTLY. That dismissal only runs from inside AiTurnDriver::tick(),
//      which was only ever reached AFTER a `turnModal_` gate in update() --
//      so the ONE modal the driver exists to silently clear was, by
//      construction, always open at the one moment tick() needed to run.
//      Every prior e2e test masked this: their own pump helpers dismiss
//      turnModal_ via handleEvent(Enter) BEFORE calling update(), exactly
//      standing in for what only a human's own keypress could do in the
//      real interactive loop -- see pumpAiHalf's own citation in
//      ai_battle_e2e_test.cpp. Section B below drives update() ALONE, with
//      no handleEvent call in between, to prove the driver's own silent
//      dismissal is what runs -- not a test-side workaround.
//
//   2) THE SIBLING GAP (aiControlsCurrentSide(), also fixed alongside this
//      file): once the AI seat is genuinely engaged, nothing stopped a
//      human's own map click from issuing a move/attack order on the AI's
//      behalf -- the exact "I'm still controlling the union" experience.
//      Section C proves the guard.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "battle/hex_geometry.h"
#include "corpus_util.h"
#include "gamedata/campaign.h"
#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/roster.h"
#include "gamedata/spread.h"
#include "rules/campaign_run.h"
#include "rules/campaign_writeback.h"
#include "shell/campaign_flow.h"
#include "shell/save_file.h"
#include "shell/screen_manager.h"
#include "shell/screens/armory_screen.h"
#include "shell/screens/battle_handoff.h"
#include "shell/screens/battle_screen.h"
#include "shell/screens/battle_screen_test_api.h"
#include "shell/screens/briefing_screen.h"
#include "shell/screens/report_screen.h"
#include "shell/screens/campaign_end_screen.h"
#include "shell/screens/hospital_report_screen.h"
#include "shell/screens/campaign_select_screen.h"
#include "shell/screens/list_skins.h"
#include "shell/screens/load_save_screen.h"
#include "shell/screens/main_menu_screen.h"
#include "shell/screens/scenario_select_screen.h"
#include "shell_test_util.h"
#include "spread_fixture_text.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::test::corpusDataRoot;

namespace {

fs::path corpusRoot() { return corpusDataRoot() / "CWG2DATA"; }

bool haveCorpus() {
    return fs::exists(corpusRoot() / "PICS" / "BACKDRP5.LBM") && fs::exists(corpusRoot() / "SCENARIO");
}

// The SAME factory shape main.cpp wires (main.cpp's own ScreenManager
// lambda): Battle/Briefing consume ctx.pendingBattle through the SAME
// production function the real shell calls (battle_handoff.h's
// makePendingBattleScreen; ledger S7-13 fold, Stage 14 T8b), so this test
// walk can never silently diverge from production by rebuilding a fresh
// BattleModel/ScenarioSet somewhere along the way (the coordinator's own
// "prime suspect" hypothesis for wave 1 -- ruled out here by construction,
// not by inspection). Only the genuinely test-local differences stay here:
// this walk never visits Intro/Credits/Options,
// and an unstaged/unknown phase yields nullptr rather than main.cpp's
// BlankScreen (a main.cpp-private placeholder with no place in a test).
std::unique_ptr<Screen> makeScreen(AppContext& ctx, GamePhase p) {
    switch (p) {
        case GamePhase::MainMenu:
            return std::make_unique<MainMenuScreen>();
        case GamePhase::ScenarioSelect:
            return std::make_unique<ScenarioSelectScreen>();
        case GamePhase::CampaignSelect:
            return std::make_unique<CampaignSelectScreen>();
        case GamePhase::CampaignEnd:
            return makeCampaignEndScreen(ctx);
        case GamePhase::HospitalReport:
            return makeHospitalReportScreen(ctx);
        case GamePhase::Armory:
            return makeArmoryScreen(ctx);
        case GamePhase::LoadSaveShell:
            return std::make_unique<LoadSaveShellScreen>();
        case GamePhase::Briefing:
        case GamePhase::Battle:
            return makePendingBattleScreen(ctx, p);
        default:
            return nullptr;
    }
}

void clickCenter(ScreenManager& s, AppContext& ctx, const Rect& r) {
    s.handleEvent(ctx, UiEvent::mouseDown(r.x + r.w / 2, r.y + r.h / 2));
    s.handleEvent(ctx, UiEvent::mouseUp(r.x + r.w / 2, r.y + r.h / 2));
}

// The hospital report's done (0x4eb1f8's cmd 3 widget). A whole click: lane D's screen acts on the
// left MouseDown in it, the seam's placeholder on the MouseUp.
const Rect kHospitalDone{590, 439, 42, 19};

// Stage 42: the Armory follows the hospital report. Its done, through prompt 399's Yes and the 120 ms
// press flash, runs the reload into the next battle's briefing.
void finishArmory(ScreenManager& s, AppContext& ctx) {
    auto* armory = dynamic_cast<ArmoryScreen*>(s.current());
    REQUIRE(armory != nullptr);
    if (armory->tipsOpen()) s.handleEvent(ctx, UiEvent::key(UiKey::Enter));  // the tips, once per run
    s.handleEvent(ctx, UiEvent::key(UiKey::Enter));                          // done -> 399
    REQUIRE(armory->confirmOpen());
    s.handleEvent(ctx, UiEvent::key(UiKey::Enter));  // Yes -> the flash
    s.update(ctx, 0.2);                              // the flash ends: the reload
    REQUIRE_FALSE(s.noticeOpen());
    s.applyPending(ctx);
}

// scenario_select_test.cpp's own clickAt: ScenarioSelectScreen fires its
// buttons/flags/rows on MouseDown, not MouseUp (its own documented
// deviation) -- a MouseUp here would be a second, harmless no-op click.
void pressAt(ScreenManager& s, AppContext& ctx, const Rect& r) {
    s.handleEvent(ctx, UiEvent::mouseDown(r.x + r.w / 2, r.y + r.h / 2));
}

// scenario_select_test.cpp's own clickFirstRow, reproduced verbatim (that
// file's own helper lives in an anonymous namespace, unreachable from here):
// the row content starts below the recessed frame top / up-arrow box
// (ParchmentListSkin::kContentTop), not the well's own outer y.
void clickFirstHistoricalRow(ScreenManager& s, AppContext& ctx) {
    const Rect w = ScenarioSelectScreen::wellRect(/*historical=*/true);
    s.handleEvent(ctx, UiEvent::mouseDown(w.x + 30, w.y + ParchmentListSkin::kContentTop + 3));
}

// Walks MainMenu -> (BATTLES) -> ScenarioSelect -> (Confederate flag, first
// historical row, START) -> Briefing -> (START) -> Battle, driven entirely
// through ScreenManager::handleEvent/applyPending -- the SAME public surface
// main.cpp's own event loop uses, never touching a screen's internals
// directly. Returns the live BattleScreen*, still owned by `screens`.
BattleScreen* walkToRealBattle(ScreenManager& screens, AppContext& ctx) {
    screens.requestPhase(GamePhase::MainMenu);
    screens.applyPending(ctx);
    REQUIRE(screens.current() != nullptr);

    clickCenter(screens, ctx, MainMenuScreen::buttonRect(kBtnBattles));
    screens.applyPending(ctx);
    REQUIRE(dynamic_cast<ScenarioSelectScreen*>(screens.current()) != nullptr);
    CHECK(ctx.vsAiEntry);  // main_menu_screen.cpp: BATTLES stamps this true

    pressAt(screens, ctx, ScenarioSelectScreen::flagRectConfederate());
    clickFirstHistoricalRow(screens, ctx);
    pressAt(screens, ctx, ScenarioSelectScreen::buttonRect(kBtnStart));
    screens.applyPending(ctx);
    REQUIRE(dynamic_cast<BriefingScreen*>(screens.current()) != nullptr);

    screens.handleEvent(ctx, UiEvent::key(UiKey::Enter));  // BriefingScreen::start()
    screens.applyPending(ctx);
    auto* battle = dynamic_cast<BattleScreen*>(screens.current());
    REQUIRE(battle != nullptr);
    return battle;
}

}  // namespace

// --- Section A: the walk itself -- does the AI seat survive it? ------------

TEST_CASE("Stage 7 Task 15 fix round: the REAL BATTLES menu walk (main menu -> "
         "scenario select -> Confederate flag -> briefing -> battle) seats the "
         "AI on the Union side inside the LIVE BattleScreen [INV]",
         "[corpus]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());

    AppContext ctx{};
    ctx.paths = GameDataPaths{corpusRoot()};
    ScreenManager screens([&ctx](GamePhase p) { return makeScreen(ctx, p); });
    ctx.screens = &screens;

    BattleScreen* battle = walkToRealBattle(screens, ctx);

    // The walk's own deliverable: this is what the coordinator's "prime
    // suspect" (a factory rebuilding a fresh BattleModel/ScenarioSet,
    // dropping aiControlled) would break. It doesn't -- main.cpp's own
    // Battle/Briefing factory arms both just move ctx.pendingBattle through
    // unchanged, via the same makePendingBattleScreen() this test's
    // makeScreen() calls.
    CHECK(battle->model().playerSide == 0);          // Confederate, the flag clicked
    CHECK_FALSE(battle->aiControlled(0));             // the human's own side stays human
    CHECK(battle->aiControlled(1));                   // the UNCHOSEN side (Union) is the AI's
    CHECK(BattleScreenTestApi::hasAiDriverForTest(*battle));              // aiDriver_ actually got built
}

// --- Section B: the deadlock -- update() ALONE must engage the driver ------

TEST_CASE("Stage 7 Task 15 fix round: the AI driver silently clears its own "
         "incoming handover modal through update() alone -- no handleEvent "
         "dismiss from the caller, matching the real interactive loop's own "
         "event-then-update ordering [INV]",
         "[corpus]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());

    AppContext ctx{};
    ctx.paths = GameDataPaths{corpusRoot()};
    ScreenManager screens([&ctx](GamePhase p) { return makeScreen(ctx, p); });
    ctx.screens = &screens;

    BattleScreen* battle = walkToRealBattle(screens, ctx);
    REQUIRE(battle->aiControlled(1));

    // enter() already ran beginHalfModalSequence() for turn 1's opening half
    // (battle_screen.cpp's own citation) -- whichever side is first, a
    // handover modal is open right now. If the human's own side (0) opened
    // first, end that human half through the REAL T-then-Enter event path
    // (gameplay.md's own accelerator, battle_screen_test.cpp's established
    // pattern) -- NOT a dev seam -- to reach the AI's own incoming half.
    if (battle->model().state.currentSide == 0) {
        int guard = 0;
        while (battle->turnModalOpen() && guard++ < 8)
            battle->handleEvent(ctx, UiEvent::key(UiKey::Enter));
        battle->handleEvent(ctx, UiEvent::key(UiKey::T));
        guard = 0;
        while (battle->resupplyModalOpen() && guard++ < 8)
            battle->handleEvent(ctx, UiEvent::key(UiKey::Enter));
    }
    REQUIRE(battle->model().state.currentSide == 1);
    REQUIRE(battle->aiControlled(battle->model().state.currentSide));
    REQUIRE(battle->turnModalOpen());  // the incoming AI handover, freshly queued

    // The DECISIVE step: no handleEvent call anywhere below. Before the fix,
    // update()'s own top-of-function gate returned immediately every single
    // call because turnModal_ was open -- aiDriver_->tick() (and therefore
    // dismissIncomingHandoverModal()) was UNREACHABLE, so turnModal_ would
    // stay open, and model().selectedUnit would stay whatever the human's
    // OWN last half left it as, forever. After the fix, the relaxed gate
    // lets tick() run; planHalf() calls dismissIncomingHandoverModal()
    // (screen_.handleEvent(Enter) called FROM INSIDE this same update()
    // call), which drains the handover, and openNextModal()'s own
    // kHalfTransition tail (selectFirstPlayerUnit/centerCameraOnFirstPlayer-
    // Unit) then selects a UNION unit -- side 1, never reachable any other
    // way at this point since no human input drove it.
    const std::optional<int> beforeSel = battle->model().selectedUnit;
    if (beforeSel) CHECK(battle->model().state.units[size_t(*beforeSel)].side != 1);

    bool sawUnionSelected = false;
    for (int i = 0; i < 8 && !sawUnionSelected; ++i) {
        screens.update(ctx, 1000.0);  // pumpAiHalf's own large-dt convention
        if (const std::optional<int> sel = battle->model().selectedUnit) {
            if (*sel >= 0 && size_t(*sel) < battle->model().state.units.size() &&
                battle->model().state.units[size_t(*sel)].side == 1) {
                sawUnionSelected = true;
            }
        }
    }
    CHECK(sawUnionSelected);
}

// --- Section C: the sibling gap -- human clicks must not command AI units --

namespace {

// A tiny, deterministic 2-unit fixture (ai_battle_e2e_test.cpp's own
// makeShortSchedule() shape, trimmed further): ONE Confederate unit at
// (5,5), ONE Union unit at (6,5) -- adjacent, so a left-click move/attack
// gesture on the Union unit is unambiguous. firstPlayer=1 (Union) so the
// battle opens with the AI's own half already current -- no end-turn dance
// needed to reach it.
const std::string kUnitTypeText =
    "ID\tGfx id#\tclass\tStack\t3Sizes?\tDescription\tForm Change\r\n9001\t1\t1\t0\t0\tInfantry\t1\r\n";
const std::string kWeaponText = "ID\tRange\tPower\tFull Supply\tSupply Cost\r\n501\t0\t50\t8\t5\r\n";
const std::string kTileInfoText =
    "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
    "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
    "1\t1\tTest\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";
const std::string kTerrFxText =
    " ID\tName\tClass\tFormation\tDescription\tContig?\tMove\tForm\tAttack\tFlee\tDig In?\tRest\t"
    "Prepared\tNatural\tO-Move \tH-Move\tMorale\tO-Form\tH-Form\tO-digin\tH-digin\tO-Rest\tH-Rest\t"
    "O-Attack\tH-Attack\tO-Defend\tH-Defend\tName\tDescription\r\n"
    "1\tGrass\t1\t0\tTest\t0\t1\t3\t0\t3\t1\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tTest\r\n"
    "1\tGrass\t1\t1\tTest\t0\t1\t3\t0\t3\t1\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tTest\r\n";
const std::string kTransFxText =
    "TerrFX ID\tIndex\tGraphic id\tLOS Block?\tName\t\tComment\r\n"
    "1\t1\t0\t0\tGrass\t\t\"(Base terrain, can accept overlays)\"\r\n";
const std::string kTurnTimeText = "10:00\t0\r\n";
const std::string kSoundFxText = "Infantry = 9001\t\t\r\n9001\t0\t0\tInf_Mv_N.wav\tInfantry, movement mode\r\n";
const std::string kVideoText = "1\t0\t9\t0\t0\tTest.smk\r\n";

struct InputGuardHarness {
    cwg2::test::TempDir dir{"menu_flow_input_guard"};
    AppContext ctx{};

    InputGuardHarness() {
        fs::create_directories(dir / "PICS");
        fs::create_directories(dir / "SPREAD");
        for (const char* name : {"MAINSCRN.LBM", "NMAINSCR.LBM", "HEX1.LBM", "NHEX1.LBM",
                                  "SOUTH1.LBM", "SOUTH2.LBM", "SOUTH3.LBM", "SOUTH4.LBM",
                                  "NORTH1.LBM", "NORTH2.LBM", "NORTH3.LBM", "NORTH4.LBM",
                                  "MAPBITS.LBM", "NMAPBITS.LBM", "MODIFIER.LBM", "NMODIFIR.LBM"})
            cwg2::test::writeMinimalLbm(dir / "PICS" / name, 70, 60, /*fillIndex=*/5);
        cwg2::test::writeTextFile(dir / "SPREAD" / "TILEINFO.TXT", kTileInfoText);
        cwg2::test::writeTextFile(dir / "SPREAD" / "UNITTYPE.TXT", kUnitTypeText);
        cwg2::test::writeTextFile(dir / "SPREAD" / "WEAPON.TXT", kWeaponText);
        cwg2::test::writeTextFile(dir / "SPREAD" / "BRANCH.TXT", cwg2::test::kBranchText);
        cwg2::test::writeTextFile(dir / "SPREAD" / "RANK.TXT", cwg2::test::kRankText);
        cwg2::test::writeTextFile(dir / "SPREAD" / "TERRFX.TXT", kTerrFxText);
        cwg2::test::writeTextFile(dir / "SPREAD" / "TRANSFX.TXT", kTransFxText);
        cwg2::test::writeTextFile(dir / "SPREAD" / "TURNTIME.TXT", kTurnTimeText);
        cwg2::test::writeTextFile(dir / "SPREAD" / "SOUNDFX.TXT", kSoundFxText);
        cwg2::test::writeTextFile(dir / "SPREAD" / "VIDEO.TXT", kVideoText);
        ctx.paths = GameDataPaths{dir.path()};
    }
};

UnitRecord makeUnit(int id, int side, int hexId, int orgNodeId) {
    UnitRecord u;
    u.id = id;
    u.side = side;
    u.hexId = hexId;
    u.arrivalTurn = 0;
    u.movePoints = 5;
    u.unitTypeId = 9001;
    u.weaponId = 501;
    u.orgNodeId = orgNodeId;
    u.origMen = 100;
    u.men = 100;
    u.u7 = 82;
    u.u8 = 85;
    return u;
}

OrgRecord makeCorpsOrg(int id, int side) {
    OrgRecord o;
    o.id = id;
    o.side = side;
    o.orgLevel = 0;
    o.corpsOrgId = id;
    return o;
}

ScenarioSet makeAdjacentPairScenario(int firstPlayer) {
    ScenarioSet set;
    set.info.fullName = "menu_flow_e2e: input-guard fixture";
    set.info.firstTurn = GameDate{1, 1, 2000, 0};
    set.info.lastTurn = GameDate{1, 1, 2000, 0};
    set.info.firstPlayer = firstPlayer;
    set.map.info.xsize = 12;
    set.map.info.ysize = 12;
    set.map.hexes.assign(12 * 12, MapHex{});
    for (MapHex& h : set.map.hexes) {
        h.tileId = 1;
        h.u2 = 1;  // Lane D: the terrain word the rules decompose (Grass, = tile 1's mask)
        h.terrModIdx = 99999;
        h.labelId = 99999;
    }
    set.labels = buildMapLabels({});

    const int confedHex = 5 * 100 + 5;
    const int unionHex = 6 * 100 + 5;
    std::vector<UnitRecord> units = {
        makeUnit(1001, /*side=*/0, confedHex, /*orgNodeId=*/100),
        makeUnit(2001, /*side=*/1, unionHex, /*orgNodeId=*/200),
    };
    const SpreadTable unitTypes = parseSpreadTable(
        reinterpret_cast<const uint8_t*>(kUnitTypeText.data()), kUnitTypeText.size(), "UNITTYPE.TXT");
    const SpreadTable weapons = parseSpreadTable(
        reinterpret_cast<const uint8_t*>(kWeaponText.data()), kWeaponText.size(), "WEAPON.TXT");
    set.roster =
        resolveRoster(std::move(units), {}, {makeCorpsOrg(100, 0), makeCorpsOrg(200, 1)}, unitTypes, weapons);
    set.placement = buildPlacement(set.roster.units);
    return set;
}

}  // namespace

TEST_CASE("Stage 7 Task 15 fix round: a human map click issuing a move order "
         "against an AI-controlled unit is inert during the AI's own half, "
         "but the SAME click works once it's genuinely the human's half [INV]") {
    InputGuardHarness h;

    BattleModel m(makeAdjacentPairScenario(/*firstPlayer=*/1));  // Union (AI) opens
    m.playerSide = 0;
    m.state.aiControlled[1] = true;
    for (BattleUnit& u : m.state.units) u.supply = 8;
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    REQUIRE(BattleScreenTestApi::hasAiDriverForTest(s));
    REQUIRE(s.model().state.currentSide == 1);
    REQUIRE(s.aiControlled(1));

    // Drain whatever modal enter()'s own beginHalfModalSequence(EndHalfResult{})
    // just queued for turn 1's opening half -- via ordinary handleEvent, same
    // as any modal dismiss; update() is deliberately never called in this
    // section, so the driver never gets a chance to plan or dispatch
    // anything of its own. This isolates the CLICK's own effect from any AI
    // action -- exactly what's needed to pin the guard, not the driver.
    int guard = 0;
    while (s.turnModalOpen() && guard++ < 8) s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE_FALSE(s.turnModalOpen());
    REQUIRE(s.model().state.currentSide == 1);  // still the AI's half -- no update() ran

    const int unionStateIdx = *s.model().state.stateIndexForRoster(1);  // roster idx 1 == unit 2001
    const BattleUnit before = s.model().state.units[size_t(unionStateIdx)];
    REQUIRE(before.side == 1);
    REQUIRE(before.hexId == 6 * 100 + 5);

    // The exact gesture the owner's report describes: a left-click on the
    // AI-controlled unit's own map hex, attempting to move it one hex east
    // to an empty, in-range, reachable tile (7,5) -- devIssueMove's own dev
    // seam is NOT used here on purpose; this goes through the REAL
    // handleEvent(MouseDown) path, camera_ and all, the same one main.cpp's
    // SDL_MOUSEBUTTONDOWN case reaches.
    REQUIRE(s.camera() != nullptr);
    const ScreenXY unionScreen = hexToScreen(*s.camera(), 6, 5);
    s.handleEvent(h.ctx, UiEvent::mouseDown(unionScreen.x + 35, unionScreen.y + 30));
    // Right-click (selection) stays live -- selecting the AI's unit to LOOK
    // at it is fine; only order issuance is guarded. Confirms the click
    // coordinates are actually landing on the right hex.
    s.handleEvent(h.ctx, UiEvent::mouseDown(unionScreen.x + 35, unionScreen.y + 30, /*right=*/true));
    CHECK(s.model().selectedUnit == unionStateIdx);

    const ScreenXY targetScreen = hexToScreen(*s.camera(), 7, 5);
    s.handleEvent(h.ctx, UiEvent::mouseDown(targetScreen.x + 35, targetScreen.y + 30));  // the move attempt

    const BattleUnit afterAiHalf = s.model().state.units[size_t(unionStateIdx)];
    CHECK(afterAiHalf.hexId == before.hexId);  // UNCHANGED -- the click issued no order
    CHECK(s.undoEmpty());                      // no order was pushed onto the undo stack either

    // --- Positive control: end the AI's half (via devFinishEndTurn, the
    // driver's own half-end tail, so no order needs to actually succeed) and
    // confirm the IDENTICAL click sequence, now on the human's OWN half
    // (side 0, Confederate, never AI-controlled here), genuinely selects and
    // moves the unit -- proving the guard blocks specifically because it's
    // an AI half, not because the click coordinates are wrong or move is
    // unconditionally broken in this fixture.
    s.devFinishEndTurn(h.ctx);
    guard = 0;
    while (s.turnModalOpen() && guard++ < 8) s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(s.model().state.currentSide == 0);
    REQUIRE_FALSE(s.aiControlled(0));

    const int confedStateIdx = *s.model().state.stateIndexForRoster(0);
    const ScreenXY confedScreen = hexToScreen(*s.camera(), 5, 5);
    s.handleEvent(h.ctx, UiEvent::mouseDown(confedScreen.x + 35, confedScreen.y + 30));
    CHECK(s.model().selectedUnit == confedStateIdx);
    const ScreenXY emptyScreen = hexToScreen(*s.camera(), 5, 6);
    s.handleEvent(h.ctx, UiEvent::mouseDown(emptyScreen.x + 35, emptyScreen.y + 30));
    CHECK(s.model().state.units[size_t(confedStateIdx)].hexId == 5 * 100 + 6);  // the move DID happen
}

// --- Section D: Stage 39, a campaign from the main menu to its second briefing -----------------

// main menu → CAMPAIGNS → Bull Run, Union flag, START → Blackburn's Ford briefing → battle → a
// forced end → the 651 save prompt answered No → the result screen's two clicks → the hospital
// report (Stage 40) → its done → the next briefing, over the carried army. Every hop goes through
// ScreenManager::handleEvent/applyPending.
// It relies on devOpenEndgameReport going through openEndgameReport (the 651 prompt first, in a
// campaign), on Escape answering the prompt No, and on the result screen's second click calling
// continueCampaign.
TEST_CASE("Stage 39: a campaign walks from the main menu through one battle to the next briefing",
          "[corpus][campaign-merge][stage40-c]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());

    AppContext ctx{};
    ctx.paths = GameDataPaths{corpusRoot()};
    ScreenManager screens([&ctx](GamePhase p) { return makeScreen(ctx, p); });
    ctx.screens = &screens;

    screens.requestPhase(GamePhase::MainMenu);
    screens.applyPending(ctx);
    clickCenter(screens, ctx, MainMenuScreen::buttonRect(kBtnCampaigns));
    screens.applyPending(ctx);
    auto* select = dynamic_cast<CampaignSelectScreen*>(screens.current());
    REQUIRE(select != nullptr);
    REQUIRE_FALSE(select->choiceMode());

    // Highlight Bull Run with the keyboard (the first Down lands on row 0).
    const std::vector<std::string>& names = select->rowNames();
    const auto it = std::find(names.begin(), names.end(), "Bull Run Campaign");
    REQUIRE(it != names.end());
    for (long i = 0; i <= it - names.begin(); ++i) screens.handleEvent(ctx, UiEvent::key(UiKey::Down));
    pressAt(screens, ctx, CampaignSelectScreen::flagRectUnion());
    pressAt(screens, ctx, CampaignSelectScreen::buttonRect(kBtnStart));
    REQUIRE_FALSE(screens.noticeOpen());
    screens.applyPending(ctx);
    auto* briefing = dynamic_cast<BriefingScreen*>(screens.current());
    REQUIRE(briefing != nullptr);
    REQUIRE(ctx.campaign.has_value());
    CHECK(ctx.campaign->side == 1);
    CHECK(ctx.campaign->currentStem == "BlackH");
    CHECK(briefing->model().playerSide == 1);
    CHECK(briefing->shown().title == "Bull Run Campaign");  // battle 1 names the .CMP (F1)

    screens.handleEvent(ctx, UiEvent::key(UiKey::Enter));  // briefing START
    screens.applyPending(ctx);
    auto* battle = dynamic_cast<BattleScreen*>(screens.current());
    REQUIRE(battle != nullptr);
    CHECK(battle->aiControlled(0));
    CHECK_FALSE(battle->aiControlled(1));
    int guard = 0;
    while (battle->turnModalOpen() && guard++ < 8) screens.handleEvent(ctx, UiEvent::key(UiKey::Enter));

    // A carried change (Stage 40): a leader killed in battle 1 is dead in battle 2. Health 0 is
    // untouched by the heal (pins-interlude §2.2), the deaths (§2.7) and the merge (pins-reload §3).
    BattleState& fought = BattleScreenTestApi::modelForTest(*battle).state;
    REQUIRE_FALSE(fought.leaders.empty());
    fought.leaders[0].health = 0;
    const int deadId = fought.leaders[0].id;
    const std::vector<LeaderRecord> battle1Leaders = battle->model().set.roster.leaders;

    // The forced end: the 651 prompt, answered No, then the result screen.
    battle->devOpenEndgameReport(ctx);
    REQUIRE(BattleScreenTestApi::campaignSaveModal(*battle) != nullptr);  // the 651 prompt first
    REQUIRE_FALSE(battle->overlayOpen());
    screens.handleEvent(ctx, UiEvent::key(UiKey::Escape));  // No
    REQUIRE(BattleScreenTestApi::campaignSaveModal(*battle) == nullptr);
    REQUIRE(battle->overlayOpen());
    REQUIRE(dynamic_cast<ReportScreen*>(BattleScreenTestApi::overlayForTest(*battle)) != nullptr);
    screens.handleEvent(ctx, UiEvent::mouseDown(320, 240));  // stage 1 → stage 2
    screens.handleEvent(ctx, UiEvent::mouseDown(320, 240));  // stage 2 → the advance
    REQUIRE_FALSE(screens.noticeOpen());
    screens.applyPending(ctx);

    // The battle end (vacate, hospital pass, fold) has run; the report shows the human side's text.
    auto* hospital = dynamic_cast<HospitalReportScreen*>(screens.current());
    REQUIRE(hospital != nullptr);
    REQUIRE(ctx.campaign.has_value());
    CHECK(hospital->text() == ctx.campaign->report.text[1]);
    REQUIRE(ctx.campaign->endedBattle.has_value());
    clickCenter(screens, ctx, kHospitalDone);
    REQUIRE_FALSE(screens.noticeOpen());
    screens.applyPending(ctx);
    REQUIRE(ctx.campaign->endedBattle.has_value());  // the Armory runs on the parked battle
    finishArmory(screens, ctx);

    auto* next = dynamic_cast<BriefingScreen*>(screens.current());
    REQUIRE(next != nullptr);
    REQUIRE(ctx.campaign.has_value());
    CHECK_FALSE(ctx.campaign->endedBattle.has_value());
    CHECK(ctx.campaign->battleNum == 1);
    CHECK(ctx.campaign->history.size() == 1);
    const std::vector<std::string> bullStems = {"Bull1", "Bull2H", "Bull3", "Bull4", "Bull5"};
    CHECK(std::find(bullStems.begin(), bullStems.end(), ctx.campaign->currentStem) != bullStems.end());
    CHECK(next->model().playerSide == 1);
    CHECK(next->shown().title == next->model().set.info.fullName);  // battle 2 names its scenario
    CHECK(next->model().state.aiControlled[0]);

    // The carried leaders: battle 2's roster is the army, battle 1's leaders first and in order, and
    // the dead leader is still dead.
    const Roster& roster = next->model().set.roster;
    CHECK(roster.leaders == ctx.campaign->army.leaders);
    REQUIRE(roster.leaders.size() >= battle1Leaders.size());
    for (size_t i = 0; i < battle1Leaders.size(); ++i) CHECK(roster.leaders[i].id == battle1Leaders[i].id);
    const auto dead = std::find_if(next->model().state.leaders.begin(), next->model().state.leaders.end(),
                                   [&](const LeaderState& l) { return l.id == deadId; });
    REQUIRE(dead != next->model().state.leaders.end());
    CHECK(dead->health == 0);
}

// Stage 39 audit F2: a campaign save made at the 651 prompt, loaded through the shell's load screen,
// resumes into the result screen (CampaignSave::atBattleEnd -> CampaignRun::resumeAtResult), records
// the battle once and advances to the same next battle as the unsaved run did. The real save file,
// the real load path and the default CampaignCalls throughout. Two ends: the dev-forced one (graded
// as a turn-limit end) and an elimination, which the resume regrades from the saved state.
namespace {

std::string slurp(const fs::path& p) {
    std::ifstream f(p);
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}

void clickRect(ScreenManager& s, AppContext& ctx, const Rect& r) {
    s.handleEvent(ctx, UiEvent::mouseDown(r.x + r.w / 2, r.y + r.h / 2));
}

void clickResultTwice(ScreenManager& s, AppContext& ctx) {
    s.handleEvent(ctx, UiEvent::mouseDown(320, 240));  // stage 1 -> stage 2
    s.handleEvent(ctx, UiEvent::mouseDown(320, 240));  // stage 2 -> the advance
    s.applyPending(ctx);
}

// The hospital report (Stage 40) is up after a next-battle advance; its done opens the Armory, whose
// done loads the next battle.
void finishHospitalReport(ScreenManager& s, AppContext& ctx) {
    INFO("phase " << (s.current() ? int(s.current()->phase()) : -1) << ", stem "
                  << (ctx.campaign ? ctx.campaign->currentStem : "(no campaign)"));
    REQUIRE(dynamic_cast<HospitalReportScreen*>(s.current()) != nullptr);
    clickCenter(s, ctx, kHospitalDone);
    REQUIRE_FALSE(s.noticeOpen());
    s.applyPending(ctx);
    finishArmory(s, ctx);
}

enum class ForcedEnd { kDevReport, kElimination };

void saveLoadResume(ForcedEnd end) {
    cwg2::test::TempDir saves{"campaign_resume"};
    AppContext ctx{};
    ctx.paths = GameDataPaths{corpusRoot()};
    ctx.userSaveDir = saves.path();
    ScreenManager screens([&ctx](GamePhase p) { return makeScreen(ctx, p); });
    ctx.screens = &screens;

    std::string err;
    REQUIRE(beginCampaign(ctx, ctx.paths.campaignDir() / "BULLRUN.CMP", /*side=*/1, &err));
    screens.applyPending(ctx);
    REQUIRE(dynamic_cast<BriefingScreen*>(screens.current()) != nullptr);
    screens.handleEvent(ctx, UiEvent::key(UiKey::Enter));  // briefing START
    screens.applyPending(ctx);
    auto* battle = dynamic_cast<BattleScreen*>(screens.current());
    REQUIRE(battle != nullptr);
    int guard = 0;
    while (battle->turnModalOpen() && guard++ < 8) screens.handleEvent(ctx, UiEvent::key(UiKey::Enter));

    if (end == ForcedEnd::kDevReport) {
        battle->devOpenEndgameReport(ctx);
    } else {
        BattleState& st = BattleScreenTestApi::modelForTest(*battle).state;
        for (auto* list : {&st.units, &st.pendingReinforcements})  // the Confederacy (the AI seat),
            for (BattleUnit& u : *list)                             // reinforcements included, is gone
                if (u.side == 0) u.men = 0;
        battle->devFinishEndTurn(ctx);
        REQUIRE(battle->endGrade().has_value());
    }
    REQUIRE(BattleScreenTestApi::campaignSaveModal(*battle) != nullptr);  // 651
    screens.handleEvent(ctx, UiEvent::key(UiKey::Enter));                 // Yes -> Save As
    REQUIRE(dynamic_cast<LoadSaveShellScreen*>(BattleScreenTestApi::overlayForTest(*battle)) != nullptr);
    for (char c : std::string("RESUME")) screens.handleEvent(ctx, UiEvent::text(c));
    const Rect button = LoadSaveShellScreen::buttonRect(kLoadButton);  // Save, in save mode
    clickRect(screens, ctx, button);
    REQUIRE_FALSE(screens.noticeOpen());
    REQUIRE(fs::exists(saves / "RESUME.sav"));
    REQUIRE(dynamic_cast<ReportScreen*>(BattleScreenTestApi::overlayForTest(*battle)) != nullptr);
    REQUIRE(ctx.campaign->history.size() == 1);
    const CampaignBattleRecord first = ctx.campaign->history[0];
    CHECK(first.column == outcomeColumn(battle->endGrade()->tier, 1));
    const std::array<int, 2> killed = ctx.campaign->killed, wounded = ctx.campaign->wounded,
                             vp = ctx.campaign->vp;

    // The file holds the run as it stood at the prompt: before the record, flagged at the end.
    const std::optional<SaveGame> sg = parseSaveText(slurp(saves / "RESUME.sav"), &err);
    INFO(err);
    REQUIRE(sg.has_value());
    REQUIRE(sg->campaign.has_value());
    CHECK(sg->campaign->atBattleEnd);
    CHECK(sg->campaign->history.empty());
    CHECK(sg->campaign->battleNum == 0);
    CHECK(sg->campaign->currentStem == "BlackH");
    CHECK(sg->campaign->killed == std::array<int, 2>{0, 0});

    clickResultTwice(screens, ctx);
    finishHospitalReport(screens, ctx);
    REQUIRE(ctx.campaign.has_value());
    REQUIRE(ctx.campaign->battleNum == 1);
    const std::string nextStem = ctx.campaign->currentStem;

    for (int round = 0; round < 2; ++round) {  // a second load of the same file changes nothing
        INFO("load " << round);
        screens.requestPhase(GamePhase::MainMenu);
        screens.applyPending(ctx);
        REQUIRE_FALSE(ctx.campaign.has_value());
        ctx.pendingLoadSaveMode = LoadSaveShellMode::kLoad;  // the main menu's LOAD
        screens.requestPhase(GamePhase::LoadSaveShell);
        screens.applyPending(ctx);
        auto* load = dynamic_cast<LoadSaveShellScreen*>(screens.current());
        REQUIRE(load != nullptr);
        const Rect well = LoadSaveShellScreen::wellRect();
        screens.handleEvent(ctx, UiEvent::mouseDown(well.x + WellListSkin::kFrameInset + 4,
                                                    well.y + WellListSkin::kFrameInset + 4));
        REQUIRE(load->nameText() == "RESUME");
        clickRect(screens, ctx, button);
        REQUIRE_FALSE(screens.noticeOpen());
        REQUIRE(ctx.campaign.has_value());
        CHECK(ctx.campaign->resumeAtResult);
        screens.applyPending(ctx);

        auto* resumed = dynamic_cast<BattleScreen*>(screens.current());
        REQUIRE(resumed != nullptr);
        CHECK(BattleScreenTestApi::campaignSaveModal(*resumed) == nullptr);  // no second 651
        REQUIRE(dynamic_cast<ReportScreen*>(BattleScreenTestApi::overlayForTest(*resumed)) != nullptr);
        CHECK_FALSE(ctx.campaign->resumeAtResult);
        REQUIRE(ctx.campaign->history.size() == 1);
        CHECK(ctx.campaign->history[0] == first);
        CHECK(ctx.campaign->killed == killed);
        CHECK(ctx.campaign->wounded == wounded);
        CHECK(ctx.campaign->vp == vp);
        CHECK(ctx.campaign->battleNum == 0);

        clickResultTwice(screens, ctx);
        finishHospitalReport(screens, ctx);
        REQUIRE(ctx.campaign.has_value());
        CHECK(ctx.campaign->battleNum == 1);
        CHECK(ctx.campaign->history.size() == 1);
        CHECK(ctx.campaign->currentStem == nextStem);
        CHECK(dynamic_cast<BriefingScreen*>(screens.current()) != nullptr);
    }
}

}  // namespace

TEST_CASE("Stage 39: a 651 save loads into the result screen and resumes the campaign once (audit F2)",
          "[corpus][campaign-merge]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());
    SECTION("a dev-forced end") { saveLoadResume(ForcedEnd::kDevReport); }
    SECTION("an elimination end") { saveLoadResume(ForcedEnd::kElimination); }
}

// --- Section E: Stage 40, the army across a save in battle 2 -------------------------------------
// LEES2ND: Chancellorsville (Chance2h) -> Fredericksburg (2fred1..5) -> Gettysburg (Getty1..5); no
// battle-2 row ends the campaign. Each battle is forced to its end with the dev report, and the hospital
// report's done is clicked.
namespace {

// The army without the file rows: a save does not hold them (save v7), and nothing reads them.
CampaignArmy withoutRaw(CampaignArmy army) {
    for (OrgRecord& o : army.orgs) o.raw.clear();
    for (LeaderRecord& l : army.leaders) l.raw.clear();
    return army;
}

BattleScreen* startBattle(ScreenManager& screens, AppContext& ctx) {
    REQUIRE(dynamic_cast<BriefingScreen*>(screens.current()) != nullptr);
    screens.handleEvent(ctx, UiEvent::key(UiKey::Enter));  // briefing START
    screens.applyPending(ctx);
    auto* battle = dynamic_cast<BattleScreen*>(screens.current());
    REQUIRE(battle != nullptr);
    int guard = 0;
    while (battle->turnModalOpen() && guard++ < 8) screens.handleEvent(ctx, UiEvent::key(UiKey::Enter));
    return battle;
}

// The 651 prompt answered Yes and the save written as `name`, back on the result screen.
void saveAtPrompt(ScreenManager& screens, AppContext& ctx, BattleScreen& battle, const std::string& name) {
    REQUIRE(BattleScreenTestApi::campaignSaveModal(battle) != nullptr);
    screens.handleEvent(ctx, UiEvent::key(UiKey::Enter));  // Yes -> Save As
    REQUIRE(dynamic_cast<LoadSaveShellScreen*>(BattleScreenTestApi::overlayForTest(battle)) != nullptr);
    for (char c : name) screens.handleEvent(ctx, UiEvent::text(c));
    clickRect(screens, ctx, LoadSaveShellScreen::buttonRect(kLoadButton));  // Save, in save mode
    REQUIRE_FALSE(screens.noticeOpen());
    REQUIRE(dynamic_cast<ReportScreen*>(BattleScreenTestApi::overlayForTest(battle)) != nullptr);
}

// A forced end of the current battle, the 651 prompt (saved as `saveName`, or answered No), the result
// screen's two clicks, the hospital report and its done: the next battle's briefing.
void endBattleToNextBriefing(ScreenManager& screens, AppContext& ctx, BattleScreen& battle,
                             const std::string& saveName = "") {
    battle.devOpenEndgameReport(ctx);
    if (saveName.empty()) {
        REQUIRE(BattleScreenTestApi::campaignSaveModal(battle) != nullptr);
        screens.handleEvent(ctx, UiEvent::key(UiKey::Escape));  // No
    } else {
        saveAtPrompt(screens, ctx, battle, saveName);
    }
    clickResultTwice(screens, ctx);
    finishHospitalReport(screens, ctx);
    REQUIRE(dynamic_cast<BriefingScreen*>(screens.current()) != nullptr);
}

// The main menu's LOAD of the only save in the directory.
void loadOnlySave(ScreenManager& screens, AppContext& ctx, const std::string& name) {
    screens.requestPhase(GamePhase::MainMenu);
    screens.applyPending(ctx);
    REQUIRE_FALSE(ctx.campaign.has_value());
    ctx.pendingLoadSaveMode = LoadSaveShellMode::kLoad;
    screens.requestPhase(GamePhase::LoadSaveShell);
    screens.applyPending(ctx);
    auto* load = dynamic_cast<LoadSaveShellScreen*>(screens.current());
    REQUIRE(load != nullptr);
    const Rect well = LoadSaveShellScreen::wellRect();
    screens.handleEvent(ctx, UiEvent::mouseDown(well.x + WellListSkin::kFrameInset + 4,
                                                well.y + WellListSkin::kFrameInset + 4));
    REQUIRE(load->nameText() == name);
    clickRect(screens, ctx, LoadSaveShellScreen::buttonRect(kLoadButton));
    REQUIRE_FALSE(screens.noticeOpen());
    REQUIRE(ctx.campaign.has_value());
    screens.applyPending(ctx);
}

struct LeesHarness {
    cwg2::test::TempDir saves{"stage40_lees"};
    AppContext ctx{};
    std::unique_ptr<ScreenManager> screens;
    LeesHarness() {
        ctx.paths = GameDataPaths{corpusRoot()};
        ctx.userSaveDir = saves.path();
        screens = std::make_unique<ScreenManager>([this](GamePhase p) { return makeScreen(ctx, p); });
        ctx.screens = screens.get();
    }
    // Battle 1 fought to its end, answered No; battle 2 started.
    BattleScreen* toBattle2() {
        std::string err;
        REQUIRE(beginCampaign(ctx, ctx.paths.campaignDir() / "LEES2ND.CMP", /*side=*/0, &err));
        screens->applyPending(ctx);
        endBattleToNextBriefing(*screens, ctx, *startBattle(*screens, ctx));
        REQUIRE(ctx.campaign->battleNum == 1);
        return startBattle(*screens, ctx);
    }
};

}  // namespace

TEST_CASE("Stage 40: a save in battle 2 loads the same army and the same battle over it",
          "[corpus][stage40-c][campaign-merge]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());
    LeesHarness h;
    BattleScreen* battle = h.toBattle2();
    const std::optional<SaveGame> sg = BattleScreenTestApi::snapshotForSaveForTest(*battle, h.ctx);
    REQUIRE(sg.has_value());
    REQUIRE(sg->campaign.has_value());
    CHECK(sg->campaign->battleNum == 1);
    SaveGame named = *sg;
    named.displayName = "MID2";
    REQUIRE(writeSaveFile(h.saves / "MID2.sav", named));
    const CampaignArmy army = h.ctx.campaign->army;
    const BattleState state = battle->model().state;
    const std::string stem = battle->model().set.manifestPath.stem().string();
    std::vector<int> unitIds;
    for (const UnitRecord& u : battle->model().set.roster.units) unitIds.push_back(u.id);

    loadOnlySave(*h.screens, h.ctx, "MID2");
    auto* loaded = dynamic_cast<BattleScreen*>(h.screens->current());
    REQUIRE(loaded != nullptr);
    CHECK(h.ctx.campaign->army == withoutRaw(army));
    CHECK(h.ctx.campaign->battleNum == 1);
    CHECK(loaded->model().set.manifestPath.stem().string() == stem);
    // The roster is rebuilt from the saved army (the carried set), not the files.
    const Roster& roster = loaded->model().set.roster;
    CHECK(CampaignArmy{roster.orgs, roster.leaders} == withoutRaw(army));
    std::vector<int> loadedIds;
    for (const UnitRecord& u : roster.units) loadedIds.push_back(u.id);
    CHECK(loadedIds == unitIds);
    CHECK(loaded->model().state.leaders == state.leaders);
    CHECK(loaded->model().state.orgs == state.orgs);
    CHECK(loaded->model().state.units == state.units);
}

TEST_CASE("Stage 40: a 651 save in battle 2, resumed, ends with the army of the straight-through run",
          "[corpus][stage40-c][campaign-merge]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());
    LeesHarness h;
    BattleScreen* battle = h.toBattle2();
    endBattleToNextBriefing(*h.screens, h.ctx, *battle, "END2");  // saved at 651, then straight on
    REQUIRE(h.ctx.campaign->battleNum == 2);
    const CampaignArmy straight = h.ctx.campaign->army;
    const std::string stem3 = h.ctx.campaign->currentStem;
    const auto* briefing = dynamic_cast<BriefingScreen*>(h.screens->current());
    const BattleState battle3 = briefing->model().state;

    // The 651 save holds the army as of battle 2's load: before the battle end.
    std::string err;
    const std::optional<SaveGame> saved = parseSaveText(slurp(h.saves / "END2.sav"), &err);
    INFO(err);
    REQUIRE(saved.has_value());
    REQUIRE(saved->campaign.has_value());
    CHECK(saved->campaign->atBattleEnd);
    CHECK(saved->campaign->battleNum == 1);

    loadOnlySave(*h.screens, h.ctx, "END2");
    auto* resumed = dynamic_cast<BattleScreen*>(h.screens->current());
    REQUIRE(resumed != nullptr);
    REQUIRE(dynamic_cast<ReportScreen*>(BattleScreenTestApi::overlayForTest(*resumed)) != nullptr);
    CHECK(h.ctx.campaign->army == saved->campaign->army);
    clickResultTwice(*h.screens, h.ctx);
    finishHospitalReport(*h.screens, h.ctx);
    // The battle end ran once, on the same battle with the same Rng: the same army, the same battle 3.
    REQUIRE(h.ctx.campaign.has_value());
    CHECK(h.ctx.campaign->battleNum == 2);
    CHECK(h.ctx.campaign->currentStem == stem3);
    CHECK(withoutRaw(h.ctx.campaign->army) == withoutRaw(straight));  // the merge's appends carry rows
    const auto* again = dynamic_cast<BriefingScreen*>(h.screens->current());
    REQUIRE(again != nullptr);
    CHECK(again->model().state.leaders == battle3.leaders);
    CHECK(again->model().state.orgs == battle3.orgs);
    CHECK(again->model().state.units == battle3.units);
}

// --- Stage 41: growth replays once from a 651 save (lane D; [stage41-merge]) -----------------------
namespace {

// The resume carries growth only when the save holds the units' combat counters (lane B's
// combatcounter=) and the write-back copies them into org f23 (lane C's writeBackUnits).
bool growthResumeMerged() {
    SaveGame g;
    g.state.units.resize(1);
    g.state.units[0].combatCounter = 7;
    if (writeSaveText(g).find("combatcounter=") == std::string::npos) return false;
    CampaignArmy army;
    army.orgs.resize(1);
    BattleState st;
    st.orgs.resize(1);
    st.units.resize(1);
    st.units[0].orgIdx = 0;
    st.units[0].combatCounter = 7;
    (void)writeBackUnits(army, st, 2);
    return army.orgs[0].f23 == 7;
}

bool anyStatDelta(const InterludeReport& r) {
    return std::any_of(r.leaderDeltas.begin(), r.leaderDeltas.end(),
                       [](const LeaderDelta& d) { return d.u6 != 0 || d.u7 != 0 || d.u8 != 0; });
}

}  // namespace

TEST_CASE("Stage 41: a 651 save in battle 2, resumed, replays growth once", "[corpus][stage41-merge]") {
    if (!haveCorpus()) SKIP("game data not present at " + corpusRoot().string());
    if (!growthResumeMerged()) SKIP("[stage41-merge] needs lane B's save keys and lane C's write-back");
    LeesHarness h;
    BattleScreen* battle = h.toBattle2();
    BattleState& st = BattleScreenTestApi::modelForTest(*battle).state;
    for (auto* units : {&st.units, &st.pendingReinforcements})  // every unit fought: growth rolls
        for (BattleUnit& u : *units) u.combatCounter = 12;
    endBattleToNextBriefing(*h.screens, h.ctx, *battle, "GROW2");  // saved at 651, then straight on
    const CampaignArmy straight = h.ctx.campaign->army;
    const InterludeReport report = h.ctx.campaign->report;
    REQUIRE(anyStatDelta(report));

    loadOnlySave(*h.screens, h.ctx, "GROW2");
    REQUIRE(dynamic_cast<BattleScreen*>(h.screens->current()) != nullptr);
    clickResultTwice(*h.screens, h.ctx);
    finishHospitalReport(*h.screens, h.ctx);
    // The battle end and growth ran once, on the restored battle with the saved Rng.
    REQUIRE(h.ctx.campaign.has_value());
    CHECK(h.ctx.campaign->battleNum == 2);
    CHECK(h.ctx.campaign->report.leaderDeltas == report.leaderDeltas);
    CHECK(h.ctx.campaign->report.orgDeltas == report.orgDeltas);
    CHECK(withoutRaw(h.ctx.campaign->army) == withoutRaw(straight));
}
