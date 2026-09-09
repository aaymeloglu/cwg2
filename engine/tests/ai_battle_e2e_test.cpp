// Stage 7 Task 15: end-to-end AI battle -- the entry split's own deliverable
// is BattleScreen's INTERNAL AiTurnDriver wiring (battle_screen.h's own
// aiDriver_ citation: built in enter() when model_.aiControlled has a seat,
// ticked once per frame by update() whenever the CURRENT side is
// AI-controlled). Every test here drives that wiring directly through the
// screen's own public update()/handleEvent() surface -- NOT by hand-
// constructing a separate AiTurnDriver (ai_turn_test.cpp's own established
// pattern for testing the driver's OWN internals) -- because the whole point
// of this file is proving the WIRING itself works, the way a real
// interactive battle actually reaches it.
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>

#include "combat_invariants.h"
#include "corpus_util.h"
#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/roster.h"
#include "gamedata/spread.h"
#include "rules/movement.h"  // hexNeighbors (unused here directly, kept for parity with ai_turn_test.cpp's fixture shape)
#include "shell/screens/battle_screen.h"
#include "shell_test_util.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::harness::assertStateInvariants;
using cwg2::test::corpusDataRoot;
using cwg2::test::humanNoopHalf;
using cwg2::test::TempDir;
using cwg2::test::writeMinimalLbm;
using cwg2::test::writeTextFile;

namespace {

// --- Pump helpers: drive the REAL production wiring, not a hand-built driver ---

// Drives BattleScreen::update() until the CURRENT side's half ends
// (currentSide flips) or the battle itself ends (overlayOpen(), the endgame
// report) -- draining any modal that opens along the way (attack-result,
// handover) with Enter, exactly as a human watching a vs-AI battle would.
// A large dt on each update() call collapses the WHOLE of any
// in-flight move-camera animation in a single step (update()'s own
// moveAnim_ while-loop consumes dt eagerly until the path is exhausted), so
// this pumps an entire AI half in a handful of real calls rather than
// needing to simulate wall-clock frame pacing one hex-slide at a time.
void pumpAiHalf(BattleScreen& s, AppContext& ctx, int guardTicks = 20000) {
    const int side = s.model().state.currentSide;
    int i = 0;
    while (s.model().state.currentSide == side && !s.overlayOpen() && i++ < guardTicks) {
        if (s.turnModalOpen() || s.resupplyModalOpen()) {
            s.handleEvent(ctx, UiEvent::key(UiKey::Enter));
        } else {
            s.update(ctx, 1000.0);
        }
    }
    REQUIRE(i < guardTicks);  // a hung half is a real bug, not something to shrug off as flaky
}

// humanNoopHalf: shell_test_util.h's own shared helper now (Wave 8 Task S
// quality fold -- ai_turn_test.cpp's own str-656 tests need the SAME
// "drive a vs-AI battle past a human half" behavior this file's tests
// already used, so it moved rather than growing a second copy).

// --- Synthetic short-schedule fixture (ai_turn_test.cpp's own Harness/
// makeAiUnit/makeCorpsOrg shape -- each shell-screen test file owns its own
// copy, battle_screen_test.cpp/battle_hud_test.cpp/etc.'s established
// per-file convention, not a shared header) ---------------------------------

const std::string kUnitTypeText =
    "ID\tGfx id#\tclass\tStack\t3Sizes?\tDescription\tForm Change\r\n"
    "9001\t1\t1\t0\t0\tInfantry\t1\r\n";
// Range 0 (melee) -- deliberately: this fixture keeps both sides' units far
// enough apart that a single turn's move points can never close to
// adjacency, so no attack is ever possible and the ONLY way the short
// schedule below can end the battle is checkBattleEnd's turn-limit path
// (never the "no living units" elimination path) -- see the graded-outcome
// test's own citation.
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
// A SINGLE row, and (below) firstTurn == lastTurn exactly -> battleTurnCount
// == 1 (turn_schedule.cpp's own formula: (lastHour-firstHour) +
// daySpan*numRows + 1, all three terms zero here but the trailing +1). The
// SHORTEST possible schedule: the battle can only end at the close of turn
// 1's second half.
const std::string kTurnTimeText = "10:00\t0\r\n";
const std::string kSoundFxText = "Infantry = 9001\t\t\r\n9001\t0\t0\tInf_Mv_N.wav\tInfantry, movement mode\r\n";
const std::string kVideoText = "1\t0\t9\t0\t0\tTest.smk\r\n";

struct Harness {
    TempDir dir{"ai_battle_e2e"};
    AppContext ctx{};

    Harness() {
        fs::create_directories(dir / "PICS");
        fs::create_directories(dir / "SPREAD");
        for (const char* name : {"MAINSCRN.LBM", "NMAINSCR.LBM", "HEX1.LBM", "NHEX1.LBM",
                                  "SOUTH1.LBM", "SOUTH2.LBM", "SOUTH3.LBM", "SOUTH4.LBM",
                                  "NORTH1.LBM", "NORTH2.LBM", "NORTH3.LBM", "NORTH4.LBM",
                                  "MAPBITS.LBM", "NMAPBITS.LBM", "MODIFIER.LBM", "NMODIFIR.LBM"})
            writeMinimalLbm(dir / "PICS" / name, 70, 60, /*fillIndex=*/5);
        writeTextFile(dir / "SPREAD" / "TILEINFO.TXT", kTileInfoText);
        writeTextFile(dir / "SPREAD" / "UNITTYPE.TXT", kUnitTypeText);
        writeTextFile(dir / "SPREAD" / "WEAPON.TXT", kWeaponText);
        writeTextFile(dir / "SPREAD" / "TERRFX.TXT", kTerrFxText);
        writeTextFile(dir / "SPREAD" / "TRANSFX.TXT", kTransFxText);
        writeTextFile(dir / "SPREAD" / "TURNTIME.TXT", kTurnTimeText);
        writeTextFile(dir / "SPREAD" / "SOUNDFX.TXT", kSoundFxText);
        writeTextFile(dir / "SPREAD" / "VIDEO.TXT", kVideoText);
        ctx.paths = GameDataPaths{dir.path()};
    }
};

UnitRecord makeUnit(int id, int side, int hexId, int orgNodeId, int men = 100) {
    UnitRecord u;
    u.id = id;
    u.side = side;
    u.hexId = hexId;
    u.arrivalTurn = 0;
    u.movePoints = 5;
    u.unitTypeId = 9001;
    u.weaponId = 501;
    u.orgNodeId = orgNodeId;
    u.origMen = men;
    u.men = men;
    u.u7 = 82;
    u.u8 = 85;
    return u;
}

// Like makeUnit above but with overridable movePoints and BattleUnit::stat9
// (.UDT col 9 -- the closing clamp's own average input, ai_planner.cpp's
// applyClosingClamp citation). stat9 defaults to 0 here too (makeUnit's own
// UnitRecord::raw stays empty, which battle_state.cpp's rawIntAt degrades
// to 0) -- only the closing-clamp tooth test below needs a real value.
UnitRecord makeUnitEx(int id, int side, int hexId, int orgNodeId, int men, int movePoints, int stat9) {
    UnitRecord u = makeUnit(id, side, hexId, orgNodeId, men);
    u.movePoints = movePoints;
    std::vector<std::string> raw(35, "0");
    raw[9] = std::to_string(stat9);
    u.raw = std::move(raw);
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

Roster resolveTestRoster(std::vector<UnitRecord> units, std::vector<OrgRecord> orgs) {
    const SpreadTable unitTypes = parseSpreadTable(
        reinterpret_cast<const uint8_t*>(kUnitTypeText.data()), kUnitTypeText.size(), "UNITTYPE.TXT");
    const SpreadTable weapons = parseSpreadTable(
        reinterpret_cast<const uint8_t*>(kWeaponText.data()), kWeaponText.size(), "WEAPON.TXT");
    return resolveRoster(std::move(units), {}, std::move(orgs), unitTypes, weapons);
}

// A 1-turn, no-possible-combat scenario: two Confederate units clustered at
// (2,2)/(2,3), one Union unit clear across a 20x20 map at (18,18) -- 5
// move points and one turn (2 halves) can never close that gap, so
// checkBattleEnd's turn-limit path is the ONLY reachable ending (the
// "no living units" elimination path stays unreachable by construction).
ScenarioSet makeShortSchedule() {
    ScenarioSet set;
    set.info.fullName = "AI Battle E2E: short schedule";
    set.info.firstTurn = GameDate{1, 1, 2000, 0};
    set.info.lastTurn = GameDate{1, 1, 2000, 0};  // == firstTurn -> battleTurnCount == 1
    set.map.info.xsize = 20;
    set.map.info.ysize = 20;
    set.map.hexes.assign(20 * 20, MapHex{});
    for (MapHex& h : set.map.hexes) {
        h.tileId = 1;
        h.terrModIdx = 99999;
        h.labelId = 99999;
    }
    set.labels = buildMapLabels({});

    const int confedHexA = 2 * 100 + 2;
    const int confedHexB = 2 * 100 + 3;
    const int unionHex = 18 * 100 + 18;
    std::vector<UnitRecord> units = {
        makeUnit(1001, /*side=*/0, confedHexA, /*orgNodeId=*/100),
        makeUnit(1002, /*side=*/0, confedHexB, /*orgNodeId=*/100),
        makeUnit(2001, /*side=*/1, unionHex, /*orgNodeId=*/200),
    };
    set.roster = resolveTestRoster(units, {makeCorpsOrg(100, 0), makeCorpsOrg(200, 1)});
    set.placement = buildPlacement(set.roster.units);
    return set;
}

// A closable-distance, multi-turn scenario for the closing-clamp behavioral
// tooth (Wave 7 Task K, [RE FUN_0043bb30]): unlike makeShortSchedule above
// (deliberately unreachable), this ISOLATES the clamp's real-world effect
// -- generous move points (10/turn) and turns (10 -> 20 halves) against a
// STATIONARY enemy only ~5-6 hexes away, so the only thing standing
// between the AI and an attack is whether applyClosingClamp forces Defend.
// Before this pass's fix, the port's countEnemiesWithinRange substitute
// force-Defended every group in a small fixture like this regardless of
// stat9 (too few nearby enemies to ever clear its own >=50-within-20-hexes
// bar) -- the AI never closed distance at all, the exact passivity repro
// this task fixes. The Confederate units' stat9=90 (BULL1 corpus anchor)
// pins that the FIX, not fixture geometry, is what makes this pass; the
// Union unit's own stat9 doesn't matter -- it's never AI-controlled here.
ScenarioSet makeClosableSchedule() {
    ScenarioSet set;
    set.info.fullName = "AI Battle E2E: closing clamp behavioral tooth";
    set.info.firstTurn = GameDate{1, 1, 2000, 0};
    set.info.lastTurn = GameDate{1, 10, 2000, 0};  // 9-day span, 1-row schedule -> battleTurnCount == 10
    set.map.info.xsize = 20;
    set.map.info.ysize = 20;
    set.map.hexes.assign(20 * 20, MapHex{});
    for (MapHex& h : set.map.hexes) {
        h.tileId = 1;
        h.terrModIdx = 99999;
        h.labelId = 99999;
    }
    set.labels = buildMapLabels({});

    const int confedHexA = 2 * 100 + 2;
    const int confedHexB = 2 * 100 + 3;
    const int unionHex = 2 * 100 + 8;  // several hexes away (~5-6), not adjacent, not unreachable
    std::vector<UnitRecord> units = {
        makeUnitEx(1001, /*side=*/0, confedHexA, /*orgNodeId=*/100, /*men=*/100, /*movePoints=*/10,
                  /*stat9=*/90),
        makeUnitEx(1002, /*side=*/0, confedHexB, /*orgNodeId=*/100, /*men=*/100, /*movePoints=*/10,
                  /*stat9=*/90),
        makeUnit(2001, /*side=*/1, unionHex, /*orgNodeId=*/200),
    };
    set.roster = resolveTestRoster(units, {makeCorpsOrg(100, 0), makeCorpsOrg(200, 1)});
    set.placement = buildPlacement(set.roster.units);
    return set;
}

// BattleUnit::supply defaults to 0 (buildBattleState's own citation on the
// unpinned initial-value gap) -- a resolved order needs it nonzero. Not that
// any order here CAN resolve into a real attack (see makeShortSchedule's own
// citation), but Rest/Dig-In/Move all touch supply too.
void seedSupply(BattleState& state, int amount = 8) {
    for (BattleUnit& u : state.units) u.supply = amount;
}

}  // namespace

// --- Test 1: the wiring itself -- both sides AI, zero human input at all ---

TEST_CASE("Stage 7 Task 15: BattleScreen builds its own AiTurnDriver only when "
         "aiControlled has a seat, and update() alone (no handleEvent(T) ever) "
         "drives a fully-autonomous battle to its graded outcome [INV]") {
    Harness h;

    // Hotseat control: no seat -> no driver at all (aiControlled()'s own
    // citation: "a fully-human/hotseat battle never allocates one").
    {
        BattleModel hotseat(makeShortSchedule());
        seedSupply(hotseat.state);
        BattleScreen s(std::move(hotseat));
        s.enter(h.ctx);
        CHECK_FALSE(s.hasAiDriverForTest());
    }

    // Both sides AI: update() ticks are the ONLY thing that ever runs --
    // this test sends no UiKey::T at all, so if the battle still reaches a
    // graded outcome, the wiring (not a human simulating anything) did it.
    BattleModel m(makeShortSchedule());
    m.aiControlled = {true, true};
    seedSupply(m.state);
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    REQUIRE(s.hasAiDriverForTest());

    const BattleState beforeAll = s.model().state;
    pumpAiHalf(s, h.ctx);  // turn 1's first half (side 0, firstPlayer default)
    REQUIRE_FALSE(s.overlayOpen());  // one half in: the SECOND half hasn't run the turn-limit check yet
    pumpAiHalf(s, h.ctx);  // turn 1's second half -- checkBattleEnd's turn-limit path fires here
    CHECK(s.overlayOpen());  // the endgame report opened -- a graded outcome was reached

    // Confirms it was genuinely the TURN-LIMIT path, not "no living units":
    // both sides still have at least one live unit (makeShortSchedule's own
    // citation: no attack was ever geometrically possible).
    bool side0Alive = false, side1Alive = false;
    for (const BattleUnit& u : s.model().state.units) {
        if (u.men <= 0) continue;
        if (u.side == 0) side0Alive = true;
        if (u.side == 1) side1Alive = true;
    }
    CHECK(side0Alive);
    CHECK(side1Alive);

    // The lighter per-order-tolerant sweep (endHalf may append reinforcements
    // -- none exist in this fixture, but the tolerant form is the correct
    // one to reach for across a half-transition regardless).
    for (const BattleUnit& u : s.model().state.units) {
        CHECK(u.men >= 0);
        CHECK(u.men <= u.origMen);
    }
    CHECK(harness::ge2(s.model().state.losses.killed, beforeAll.losses.killed));
}

// --- Test 1b: the closing clamp fix behavioral tooth (Wave 7 Task K) ---

TEST_CASE("Wave 7 Task K: an AI group several hexes from a stationary enemy, "
         "with ample MP/turns, closes distance AND lands at least one attack "
         "via the REAL driver [RE FUN_0043bb30; pre-fix-fail on `attacked` "
         "specifically -- forced to Defend, the old countEnemiesWithinRange "
         "substitute's own objectiveHex (nearest own-owned hex, none exist "
         "here) never resolves an engagement, so the group never lands a "
         "real attack even though its per-order rejection fallbacks "
         "(tryRelocate's own small nudges) can still cause SOME incidental "
         "displacement]") {
    Harness h;
    BattleModel m(makeClosableSchedule());
    m.playerSide = 1;  // human plays the stationary Union side
    m.aiControlled = {true, false};
    seedSupply(m.state);
    // Fixed seeds (BattleScreen's own default is std::random_device{}() --
    // genuinely non-deterministic): this test's own assertions depend on
    // real combat/movement outcomes, unlike Test 1/2 above (which only
    // check a turn-limit graded-outcome that holds regardless of RNG), so
    // it needs a pinned seed to be a reliable tooth rather than a flake.
    BattleScreen s(std::move(m), /*rngSeed=*/12345, /*aiRngSeed=*/6789);
    s.enter(h.ctx);
    REQUIRE(s.hasAiDriverForTest());

    std::vector<int> aiIndices;
    int enemyIdx = -1;
    for (size_t i = 0; i < s.model().state.units.size(); ++i) {
        const BattleUnit& u = s.model().state.units[i];
        if (u.side == 0) aiIndices.push_back(int(i));
        if (u.side == 1) enemyIdx = int(i);
    }
    REQUIRE(aiIndices.size() == 2);
    REQUIRE(enemyIdx >= 0);

    std::vector<int> startHexes;
    for (int i : aiIndices) startHexes.push_back(s.model().state.units[size_t(i)].hexId);
    const int enemyStartMen = s.model().state.units[size_t(enemyIdx)].men;

    // Generous N: up to 20 halves (the fixture's own 10-turn schedule), but
    // this stops the moment both the displacement and the attack are
    // observed -- a real fix closes and attacks well before the budget
    // runs out.
    bool closed = false, attacked = false;
    for (int half = 0; half < 20 && !s.overlayOpen() && !(closed && attacked); ++half) {
        const int side = s.model().state.currentSide;
        if (s.aiControlled(side)) {
            pumpAiHalf(s, h.ctx);
        } else {
            humanNoopHalf(s, h.ctx);
        }
        for (size_t k = 0; k < aiIndices.size(); ++k) {
            if (s.model().state.units[size_t(aiIndices[k])].hexId != startHexes[k]) closed = true;
        }
        if (s.model().state.units[size_t(enemyIdx)].men < enemyStartMen) attacked = true;
    }
    CHECK(closed);    // the AI actually moved -- not permanently passive
    CHECK(attacked);  // and landed at least one attack (enemy losses > 0)
}

// --- Test 2: one AI seat + a human-noop opponent -- both flag-pick assignments ---

TEST_CASE("Stage 7 Task 15: a short vs-AI battle (human plays one side, "
         "noop-ending every half; the AI plays the other) reaches the SAME "
         "graded outcome for EITHER seat assignment [INV]") {
    // [Mutation tooth -- recompute equivalence]: this loop exercises BOTH
    // aiControlled assignments precisely so a port bug that hardcodes
    // "side 1 is always the AI" (rather than reading model_.aiControlled[
    // currentSide] fresh, battle_screen.h's own aiControlled() citation)
    // would make the aiSide==0 iteration fail here while aiSide==1 passes --
    // a single-assignment test could not catch that class of bug.
    for (const int aiSide : {0, 1}) {
        Harness h;
        BattleModel m(makeShortSchedule());
        m.playerSide = 1 - aiSide;
        m.aiControlled[size_t(aiSide)] = true;
        seedSupply(m.state);
        BattleScreen s(std::move(m));
        s.enter(h.ctx);
        REQUIRE(s.hasAiDriverForTest());

        int halves = 0;
        while (!s.overlayOpen() && halves++ < 4) {
            const int side = s.model().state.currentSide;
            if (s.aiControlled(side)) {
                pumpAiHalf(s, h.ctx);
            } else {
                humanNoopHalf(s, h.ctx);
            }
        }
        CHECK(s.overlayOpen());  // reached in at most 2 halves (turn 1's own two halves)
        CHECK(halves <= 2);
    }
}

// --- Test 3: corpus -- BULL1, 4+ real turns, human-noop vs AI, both seats ---

TEST_CASE("Stage 7 Task 15: corpus -- BULL1 alternates human-noop and AI "
         "halves for 4+ turns, both AI-side assignments; invariants hold "
         "every half, the turn counter advances, and undo never spans a "
         "half boundary [INV]",
         "[corpus]") {
    const fs::path root = corpusDataRoot();
    // The exists() guard checks the CWG2DATA level, not just iso/ -- the
    // GameDataPaths construction below always reads at that level, so a
    // partial iso/ (present but no CWG2DATA/ subfolder) SKIPs cleanly here
    // instead of sailing past the guard and failing messily.
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());

    for (const int aiSide : {0, 1}) {
        AppContext ctx;
        const GameDataPaths paths{root / "CWG2DATA"};
        ctx.paths = paths;
        BattleModel m(loadScenarioSet(paths, paths.scenarioDir() / "BULL1.NSC"));
        m.playerSide = 1 - aiSide;
        m.aiControlled[size_t(aiSide)] = true;

        BattleScreen s(std::move(m));
        s.enter(ctx);
        REQUIRE(s.hasAiDriverForTest());

        int lastTurn = s.model().state.turn;
        int turnsCompleted = 0;
        // 4 full turns == 8 halves; +2 slack for the opening/no-op edge.
        for (int half = 0; half < 10 && turnsCompleted < 4; ++half) {
            const int side = s.model().state.currentSide;
            const BattleState before = s.model().state;

            if (s.aiControlled(side)) {
                pumpAiHalf(s, ctx);
                // [INV] undo isolation (ai_turn_driver.h's own "UNDO"
                // citation: cleared a SECOND time at half-end so none of
                // the AI's own move/attack entries survive into the
                // human's next intervening turn) -- checked right as
                // control passes back, the exact point a human could
                // otherwise press Undo and roll back the computer's move.
                CHECK(s.undoEmpty());
            } else {
                humanNoopHalf(s, ctx);
            }
            if (s.overlayOpen()) break;  // BULL1's real 48-turn schedule makes this unlikely in 4 turns, but stay honest

            // [INV] the lighter per-half-transition-tolerant sweep
            // (endHalf may append reinforcements, so units.size() can only
            // grow, never the strict assertStateInvariants equality).
            CHECK(s.model().state.units.size() >= before.units.size());
            for (const BattleUnit& u : s.model().state.units) {
                CHECK(u.men >= 0);
                CHECK(u.men <= u.origMen);
                CHECK(u.supply >= 0);
            }
            CHECK(harness::ge2(s.model().state.losses.killed, before.losses.killed));
            CHECK(harness::ge2(s.model().state.losses.eliminated, before.losses.eliminated));

            if (s.model().state.turn != lastTurn) {
                CHECK(s.model().state.turn > lastTurn);  // [INV] the turn counter only ever advances
                lastTurn = s.model().state.turn;
                ++turnsCompleted;
            }
        }
        CHECK(turnsCompleted >= 4);
    }
}

// --- Stage 9 save/load Task 3: BattleScreen::buildSaveGame()'s aiPlans field ---

TEST_CASE("BattleScreen::buildSaveGame() populates aiPlans from the screen's OWN "
          "internal aiDriver_ (not a hand-built one), matching per-side plan/no-plan "
          "state exactly") {
    Harness h;
    BattleModel m(makeShortSchedule());
    m.aiControlled = {true, false};  // side 0 only -- side 1 never plans in this test
    seedSupply(m.state);
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    REQUIRE(s.hasAiDriverForTest());

    // Before side 0's half has run: buildSaveGame() must not invent a plan.
    SaveGame beforeSave = s.buildSaveGame();
    CHECK_FALSE(beforeSave.aiPlans[0].has_value());
    CHECK_FALSE(beforeSave.aiPlans[1].has_value());

    pumpAiHalf(s, h.ctx);  // side 0's first half -- plans and ends via the terminator

    const SaveGame save = s.buildSaveGame();
    REQUIRE(save.aiPlans[0].has_value());   // side 0 planned this half
    CHECK_FALSE(save.aiPlans[1].has_value());  // side 1 is hotseat, never plans

    // The rest of buildSaveGame()'s population, checked against the live
    // model it was built from (state.h's own "buildSaveGame collects state
    // copy + rng/aiRng serialized state + plans + playerSide/night/
    // selectedUnit/aiControlled" brief).
    CHECK(save.playerSide == s.model().playerSide);
    CHECK(save.night == s.model().night);
    CHECK(save.selectedUnit == s.model().selectedUnit);
    CHECK(save.aiControlled == s.model().aiControlled);
    CHECK(save.state.turn == s.model().state.turn);
    CHECK_FALSE(save.rngState.empty());
    CHECK_FALSE(save.aiRngState.empty());
    // scenarioStem/displayName are the caller's job (battle_screen.h's own
    // asymmetry note) -- buildSaveGame() alone leaves them at SaveGame's
    // struct defaults.
    CHECK(save.scenarioStem.empty());
    CHECK(save.displayName.empty());
}

// Stage 9 T3 quality round [INV] (coordinator-ruled): buildSaveGame() must
// actually CAPTURE hexOrders, not just leave SaveGame's own default-empty
// vector -- without this, the save/load [stacks] machinery (battle_state.h/
// save_file.h/battle_model.h, the T3 fix round) has nothing to persist and
// every real save silently renormalizes a movement-formed stack on load,
// the exact bug that fix round exists to close, moved one layer up.
// Exercised through buildSaveGame() itself (NOT multiOccupantHexOrders()
// directly, which the earlier fix-round tests already cover at the
// BattleState layer) -- forms the stack via modelForTest(), the same
// "author a field the synthetic fixture doesn't set" seam this file's
// other model-mutating tests already use (battle_screen.h's own citation
// on that seam's purpose), since routing a move through the real
// map/movement/legality pipeline is unrelated surface this test doesn't
// need. Mutation-verified: comment out buildSaveGame()'s own
// `save.hexOrders = model_.state.multiOccupantHexOrders();` line -> the
// REQUIRE below fails (hexOrders comes back empty).
TEST_CASE("BattleScreen::buildSaveGame() captures a movement-formed (non-ascending) "
          "stack's occupant order via multiOccupantHexOrders()") {
    BattleModel m(makeShortSchedule());
    seedSupply(m.state);
    BattleScreen s(std::move(m));

    // Two Confederate units built at DISTINCT hexes (makeShortSchedule's own
    // confedHexA/confedHexB) -- slot 0 arrives at slot 1's hex, so lived
    // order there is [1, 0] (the higher-index unit, already resident,
    // first), NOT the ascending [0, 1] buildBattleState alone would ever
    // produce. No enter()/AppContext needed -- buildSaveGame() reads
    // model_/rng_/aiChanceRng_ only, none of which depend on enter()
    // having run.
    BattleModel& model = s.modelForTest();
    REQUIRE(model.state.units.size() >= 2);
    const int targetHex = model.state.units[1].hexId;
    model.state.moveUnit(0, targetHex);
    REQUIRE(model.state.unitsAt(targetHex) == std::vector<int>{1, 0});

    const SaveGame save = s.buildSaveGame();
    REQUIRE(save.hexOrders.size() == 1);
    CHECK(save.hexOrders[0].first == targetHex);
    CHECK(save.hexOrders[0].second == std::vector<int>{1, 0});
}

// Stage 9 save/load Task 3 [INV]: BattleScreen's restore-bundle constructor
// threads BOTH RNG streams atomically. Tested via the public API only --
// buildSaveGame()'s own rngState/aiRngState output is the sole observable,
// compared IMMEDIATELY after construction (before any roll has advanced
// either stream), so "restored" and "fresh-seeded" states stay perfectly
// distinguishable without a dedicated stream-peek seam.
TEST_CASE("BattleScreen's restore-bundle constructor restores both RNG streams "
          "when both parse, and neither when either fails to parse "
          "[REQUIRED -- header's own ALL-OR-NOTHING contract]") {
    Harness h;

    BattleScreen original(BattleModel(makeShortSchedule()), /*rngSeed=*/111, /*aiRngSeed=*/222);
    const SaveGame originalSave = original.buildSaveGame();
    REQUIRE_FALSE(originalSave.rngState.empty());
    REQUIRE_FALSE(originalSave.aiRngState.empty());

    // A screen freshly seeded with the SAME seeds `restoredOk` below uses --
    // the "what fresh-seeded (not restored) looks like" baseline for the
    // failure-case assertions.
    BattleScreen freshAtSameSeeds(BattleModel(makeShortSchedule()), /*rngSeed=*/999, /*aiRngSeed=*/888);
    const SaveGame freshSave = freshAtSameSeeds.buildSaveGame();

    // Both fields valid -> both streams restored, DIFFERENT seeds notwithstanding.
    {
        const BattleScreenRestore bundle{originalSave.rngState, originalSave.aiRngState, {}};
        BattleScreen restoredOk(BattleModel(makeShortSchedule()), /*rngSeed=*/999, /*aiRngSeed=*/888, &bundle);
        const SaveGame restoredSave = restoredOk.buildSaveGame();
        CHECK(restoredSave.rngState == originalSave.rngState);
        CHECK(restoredSave.aiRngState == originalSave.aiRngState);
    }

    // aiRngState garbage -> NEITHER stream restored (not just the bad one) --
    // both fall back to the fresh-seed values, matching freshAtSameSeeds
    // exactly.
    {
        const BattleScreenRestore bundle{originalSave.rngState, "not a valid mt19937 state", {}};
        BattleScreen restoredBad(BattleModel(makeShortSchedule()), /*rngSeed=*/999, /*aiRngSeed=*/888, &bundle);
        const SaveGame gotSave = restoredBad.buildSaveGame();
        CHECK(gotSave.rngState == freshSave.rngState);      // NOT originalSave's -- the valid field was still rejected
        CHECK(gotSave.aiRngState == freshSave.aiRngState);
    }

    // rngState garbage -> same all-or-nothing fallback, mirrored.
    {
        const BattleScreenRestore bundle{"also not valid", originalSave.aiRngState, {}};
        BattleScreen restoredBad2(BattleModel(makeShortSchedule()), /*rngSeed=*/999, /*aiRngSeed=*/888, &bundle);
        const SaveGame gotSave = restoredBad2.buildSaveGame();
        CHECK(gotSave.rngState == freshSave.rngState);
        CHECK(gotSave.aiRngState == freshSave.aiRngState);
    }
}

// Stage 9 Task 5 [INV]: the restore bundle's own `displayName` field seeds
// `currentSaveName_` at construction (so a quick-save right after Load
// writes back to the same name, currentSaveNameForTest()'s own citation) --
// UNCONDITIONAL on `restore` being non-null alone, independent of whether
// the rng text happens to parse (battle_screen.cpp's own citation on this
// exact point).
TEST_CASE("BattleScreen's restore-bundle constructor seeds currentSaveName_ from "
          "BattleScreenRestore::displayName, even when the rng text fails to parse "
          "[Stage 9 Task 5]") {
    BattleScreen fresh{BattleModel(makeShortSchedule())};
    CHECK(fresh.currentSaveNameForTest().empty());  // no restore bundle at all -> unnamed

    const BattleScreenRestore bundle{"1 2 3", "4 5 6", {}, "MYLOADED"};
    BattleScreen restored(BattleModel(makeShortSchedule()), /*rngSeed=*/999, /*aiRngSeed=*/888, &bundle);
    CHECK(restored.currentSaveNameForTest() == "MYLOADED");

    // Garbage rng text (all-or-nothing fallback still applies to the rng
    // streams) does NOT block the name from seeding -- a battle that fails
    // to restore its rng continuation is still genuinely "this save's own
    // battle" for naming purposes.
    const BattleScreenRestore bundleBadRng{"not valid", "also not valid", {}, "STILLNAMED"};
    BattleScreen restoredBadRng(BattleModel(makeShortSchedule()), /*rngSeed=*/999, /*aiRngSeed=*/888, &bundleBadRng);
    CHECK(restoredBadRng.currentSaveNameForTest() == "STILLNAMED");
}
