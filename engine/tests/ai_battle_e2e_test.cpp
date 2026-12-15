// Stage 7 Task 15: end-to-end AI battle -- the entry split's own deliverable
// is BattleScreen's INTERNAL AiTurnDriver wiring (battle_screen.h's own
// aiDriver_ citation: built in enter() when model_.state.aiControlled has a seat,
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

#include "battle_screen_test_util.h"  // readLines/linesWithPrefix -- Stage 11 Task 6's own CHARGE| log assertions
#include "combat_invariants.h"
#include "corpus_util.h"
#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/roster.h"
#include "gamedata/spread.h"
#include "shell/combat_log.h"
#include "shell/headless_battle.h"
#include "shell/screens/battle_screen.h"
#include "shell/screens/battle_screen_test_api.h"
#include "shell_test_util.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::test::corpusDataRoot;
using cwg2::test::humanNoopHalf;
using cwg2::test::linesWithPrefix;
using cwg2::test::readLines;
using cwg2::test::selectKeepingStat9;
using cwg2::test::TempDir;
using cwg2::test::writeMinimalLbm;
using cwg2::test::writeTextFile;

namespace {

// pumpAiHalf (shell/headless_battle.h): drives the REAL production wiring, not a hand-built driver.
// Moved there for the #176 headless driver; it returns false on a hung half, which every caller here
// REQUIREs against (a hung half is a real bug, not something to shrug off as flaky).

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
        writeTextFile(dir / "SPREAD" / "BRANCH.TXT", cwg2::test::kBranchText);
        writeTextFile(dir / "SPREAD" / "RANK.TXT", cwg2::test::kRankText);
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
        h.u2 = 1;  // Lane D: the terrain word the rules decompose (Grass, = tile 1's mask)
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
        h.u2 = 1;  // Lane D: the terrain word the rules decompose (Grass, = tile 1's mask)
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

// Stage 11 Task 6 (orders.md "AI verdict") -- unlike makeShortSchedule/
// makeClosableSchedule above, this fixture places its two units ADJACENT
// (hex 505/506, hexNeighbors(5,5)'s own entry -- the SAME pairing
// charge_screen_test.cpp/battle_screen_test.cpp use) so a direct
// aiSelectUnit+devIssueAttack call (the SAME dev/test seam
// ai_turn_driver.cpp's own dispatchMoveOrAttack/tryAdjacentAttack call, not
// a hand-rolled second path) resolves a real melee attack with no move-and-
// attack machinery in the way -- the deliberately narrow, controllable
// counterpart to pumpAiHalf's own full-planner runs elsewhere in this file.
ScenarioSet makeAdjacentChargeScenario() {
    ScenarioSet set;
    set.info.fullName = "AI Battle E2E: charge adjacency";
    set.info.firstTurn = GameDate{1, 1, 2000, 0};
    set.info.lastTurn = GameDate{1, 1, 2000, 0};  // == firstTurn -> battleTurnCount == 1
    set.map.info.xsize = 20;
    set.map.info.ysize = 20;
    set.map.hexes.assign(20 * 20, MapHex{});
    for (MapHex& h : set.map.hexes) {
        h.tileId = 1;
        h.u2 = 1;  // Lane D: the terrain word the rules decompose (Grass, = tile 1's mask)
        h.terrModIdx = 99999;
        h.labelId = 99999;
    }
    set.labels = buildMapLabels({});

    const int attackerHex = 5 * 100 + 5;
    const int defenderHex = 5 * 100 + 6;
    std::vector<UnitRecord> units = {
        makeUnit(1001, /*side=*/0, attackerHex, /*orgNodeId=*/100),
        makeUnit(2001, /*side=*/1, defenderHex, /*orgNodeId=*/200),
    };
    set.roster = resolveTestRoster(units, {makeCorpsOrg(100, 0), makeCorpsOrg(200, 1)});
    set.placement = buildPlacement(set.roster.units);
    return set;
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
        // GH #31: default-seeded ctor draws std::random_device{}() --
        // pinned here so this file's runs are reproducible (this test
        // never runs a half, so the seed cannot affect its one assertion,
        // but a fixed seed is still cheap insurance against a future edit).
        BattleScreen s(std::move(hotseat), /*rngSeed=*/101, /*aiRngSeed=*/102);
        s.enter(h.ctx);
        CHECK_FALSE(BattleScreenTestApi::hasAiDriverForTest(s));
    }

    // Both sides AI: update() ticks are the ONLY thing that ever runs --
    // this test sends no Ctrl-T at all, so if the battle still reaches a
    // graded outcome, the wiring (not a human simulating anything) did it.
    BattleModel m(makeShortSchedule());
    m.state.aiControlled = {true, true};
    seedSupply(m.state);
    // GH #31: pinned (this test's assertions are outcome-shape checks that
    // hold regardless of RNG, but a fixed seed removes any doubt).
    BattleScreen s(std::move(m), /*rngSeed=*/201, /*aiRngSeed=*/202);
    s.enter(h.ctx);
    REQUIRE(BattleScreenTestApi::hasAiDriverForTest(s));

    const BattleState beforeAll = s.model().state;
    REQUIRE(pumpAiHalf(s, h.ctx));  // turn 1's first half (side 0, firstPlayer default)
    REQUIRE_FALSE(s.overlayOpen());  // one half in: the SECOND half hasn't run the turn-limit check yet
    REQUIRE(pumpAiHalf(s, h.ctx));  // turn 1's second half -- checkBattleEnd's turn-limit path fires here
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
    m.state.aiControlled = {true, false};
    seedSupply(m.state);
    // The driver's every selection stores the refreshed stat9 (#103): at its orders an attacker
    // carries what its inputs give (84 here), not the fixture's 90.
    for (BattleUnit& u : m.state.units)
        if (u.side == 0) cwg2::rules_test::refreshesGateReady(u);
    // Fixed seeds (BattleScreen's own default is std::random_device{}() --
    // genuinely non-deterministic): this test's own assertions depend on
    // real combat/movement outcomes, unlike Test 1/2 above (which only
    // check a turn-limit graded-outcome that holds regardless of RNG), so
    // it needs a pinned seed to be a reliable tooth rather than a flake.
    BattleScreen s(std::move(m), /*rngSeed=*/12345, /*aiRngSeed=*/6789);
    s.enter(h.ctx);
    REQUIRE(BattleScreenTestApi::hasAiDriverForTest(s));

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
            REQUIRE(pumpAiHalf(s, h.ctx));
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
    // "side 1 is always the AI" (rather than reading model_.state.aiControlled[
    // currentSide] fresh, battle_screen.h's own aiControlled() citation)
    // would make the aiSide==0 iteration fail here while aiSide==1 passes --
    // a single-assignment test could not catch that class of bug.
    for (const int aiSide : {0, 1}) {
        Harness h;
        BattleModel m(makeShortSchedule());
        m.playerSide = 1 - aiSide;
        m.state.aiControlled[size_t(aiSide)] = true;
        seedSupply(m.state);
        // GH #31: pinned (this test's assertions are a turn-limit graded
        // outcome that holds regardless of RNG, but a fixed seed removes
        // any doubt and keeps the whole file reproducible).
        BattleScreen s(std::move(m), /*rngSeed=*/301, /*aiRngSeed=*/302);
        s.enter(h.ctx);
        REQUIRE(BattleScreenTestApi::hasAiDriverForTest(s));

        int halves = 0;
        while (!s.overlayOpen() && halves++ < 4) {
            const int side = s.model().state.currentSide;
            if (s.aiControlled(side)) {
                REQUIRE(pumpAiHalf(s, h.ctx));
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
        m.state.aiControlled[size_t(aiSide)] = true;

        // GH #31 fix: BattleScreen's default ctor draws BOTH RNG seeds from
        // std::random_device{}() (battle_screen.h's own citation), so
        // reinforcement arrivals and AI choices varied run to run, and this
        // loop's per-unit CHECK count follows units.size() (reinforcements
        // can append units) -- the house determinism gate (assertion-count
        // comparison) saw 1525 vs 1528 assertions across 5 runs of this
        // case before this fix (raw, reproduced pre-fix). Pinned seeds make
        // the whole run byte-for-byte identical; 5 post-fix runs all landed
        // on 1528 assertions (Stage 11 T7). variantRng_ (battle_screen.cpp's
        // own citation) is separately random_device-seeded but feeds only
        // buildCombatPresentation's clip/SFX selection -- a pure function
        // over CombatPresentationInput that returns PresentationStep data,
        // never touches BattleState -- so it cannot affect any assertion
        // here (all of which read BattleState/units/losses/turn).
        BattleScreen s(std::move(m), /*rngSeed=*/11, /*aiRngSeed=*/23);
        s.enter(ctx);
        REQUIRE(BattleScreenTestApi::hasAiDriverForTest(s));

        int lastTurn = s.model().state.turn;
        int turnsCompleted = 0;
        // 4 full turns == 8 halves; +2 slack for the opening/no-op edge.
        for (int half = 0; half < 10 && turnsCompleted < 4; ++half) {
            const int side = s.model().state.currentSide;
            const BattleState before = s.model().state;

            if (s.aiControlled(side)) {
                REQUIRE(pumpAiHalf(s, ctx));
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
            CHECK(harness::ge2(s.model().state.losses.surrendered, before.losses.surrendered));

            if (s.model().state.turn != lastTurn) {
                CHECK(s.model().state.turn > lastTurn);  // [INV] the turn counter only ever advances
                lastTurn = s.model().state.turn;
                ++turnsCompleted;
            }
        }
        CHECK(turnsCompleted >= 4);
    }
}

// #121. A single --ai-ticks pass stops making progress when the human regains control.
// Alternate the same two half-turn drivers as the BULL1 grind, using the bundled aiprefs.
TEST_CASE("HARDEE2 keeps its opening defense and revises an unhinted strategy", "[ai-grind][strategy171]") {
    AppContext ctx;
    ctx.paths = test::bundledGamePaths();
    BattleModel m(loadScenarioSet(ctx.paths, findScenarioManifestByStem(ctx.paths, "HARDEE2")));
    REQUIRE(m.state.origVp == std::array{0, 200});
    SECTION("shipped opening points") {}
    SECTION("without the opening hint") { m.state.origVp = {}; }
    const bool hinted = m.state.origVp[1] > 0;
    m.playerSide = 0;
    m.state.aiControlled = {false, true};
    BattleScreen s(std::move(m), /*rngSeed=*/11, /*aiRngSeed=*/23);
    s.enter(ctx);

    for (int turn = 1; turn <= 5; ++turn) {
        CAPTURE(turn);
        REQUIRE(s.model().state.currentSide == 0);
        humanNoopHalf(s, ctx);
        REQUIRE(s.model().state.currentSide == 1);
        REQUIRE(pumpAiHalf(s, ctx));
        const auto save = s.buildSaveGame();
        REQUIRE(save.aiPlans[1]);
        const AiPlan& plan = *save.aiPlans[1];
        int attack = 0, defend = 0;
        for (const auto& group : plan.groups) {
            if (group.order == AiGroupOrder::kAttack) ++attack;
            if (group.order == AiGroupOrder::kDefend) ++defend;
        }
        // A fresh plan on turn five would give every group the new order.
        CHECK(plan.globalStrategy == (hinted || turn == 5 ? 1 : 0));
        const int attackingGroups = hinted ? 0 : (turn < 5 ? 24 : 12);
        CHECK(attack == attackingGroups);
        CHECK(defend == 24 - attackingGroups);
    }
}

TEST_CASE("3VICKS2 starts planning for side one only after the opening human half", "[ai-grind]") {
    AppContext ctx;
    ctx.paths = test::bundledGamePaths();
    BattleModel m(loadScenarioSet(ctx.paths, findScenarioManifestByStem(ctx.paths, "3VICKS2")));
    m.playerSide = 0;
    m.state.aiControlled = {false, true};
    BattleScreen s(std::move(m), /*rngSeed=*/1, /*aiRngSeed=*/1);
    s.enter(ctx);

    REQUIRE(s.model().state.currentSide == 0);
    test::dismissEnterModal(s, ctx);
    REQUIRE_FALSE(s.turnModalOpen());
    for (int i = 0; i < 400; ++i) s.update(ctx, 1.0 / 30.0);
    CHECK(s.model().state.currentSide == 0);
    CHECK_FALSE(s.buildSaveGame().aiPlans[1]);
    humanNoopHalf(s, ctx);
    REQUIRE(s.model().state.currentSide == 1);
    REQUIRE(pumpAiHalf(s, ctx));
    CHECK(s.buildSaveGame().aiPlans[1].has_value());
}

// --- Stage 9 save/load Task 3: BattleScreen::buildSaveGame()'s aiPlans field ---

TEST_CASE("BattleScreen::buildSaveGame() populates aiPlans from the screen's OWN "
          "internal aiDriver_ (not a hand-built one), matching per-side plan/no-plan "
          "state exactly") {
    Harness h;
    BattleModel m(makeShortSchedule());
    m.state.aiControlled = {true, false};  // side 0 only -- side 1 never plans in this test
    seedSupply(m.state);
    // GH #31: pinned for reproducibility (this test's assertions check
    // aiPlans/save-field population, not RNG-dependent outcomes).
    BattleScreen s(std::move(m), /*rngSeed=*/401, /*aiRngSeed=*/402);
    s.enter(h.ctx);
    REQUIRE(BattleScreenTestApi::hasAiDriverForTest(s));

    // Before side 0's half has run: buildSaveGame() must not invent a plan.
    SaveGame beforeSave = s.buildSaveGame();
    CHECK_FALSE(beforeSave.aiPlans[0].has_value());
    CHECK_FALSE(beforeSave.aiPlans[1].has_value());

    REQUIRE(pumpAiHalf(s, h.ctx));  // side 0's first half -- plans and ends via the terminator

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
    CHECK(save.state.aiControlled == s.model().state.aiControlled);
    CHECK(save.state.turn == s.model().state.turn);
    CHECK_FALSE(save.rngState.empty());
    CHECK_FALSE(save.aiRngState.empty());
    // scenarioStem/displayName are the caller's job (battle_screen.h's own
    // asymmetry note) -- buildSaveGame() alone leaves them at SaveGame's
    // struct defaults.
    CHECK(save.scenarioStem.empty());
    CHECK(save.displayName.empty());
}

TEST_CASE("BattleScreen::buildSaveGame() captures a movement-formed (non-ascending) "
          "stack's occupant order via multiOccupantHexOrders()") {
    BattleModel m(makeShortSchedule());
    seedSupply(m.state);
    // GH #31: pinned for reproducibility, though this test never runs a
    // half or draws any RNG (it manipulates model_ directly), so the seed
    // is inert here -- kept only to leave no default-seeded construction
    // in this file.
    BattleScreen s(std::move(m), /*rngSeed=*/501, /*aiRngSeed=*/502);

    BattleModel& model = BattleScreenTestApi::modelForTest(s);
    REQUIRE(model.state.units.size() >= 2);
    const int targetHex = model.state.units[1].hexId;
    model.state.moveUnit(0, targetHex);
    REQUIRE(model.state.unitsAt(targetHex) == std::vector<int>{1, 0});

    const SaveGame save = s.buildSaveGame();
    REQUIRE(save.state.multiOccupantHexOrders().size() == 1);
    CHECK(save.state.multiOccupantHexOrders()[0].first == targetHex);
    CHECK(save.state.multiOccupantHexOrders()[0].second == std::vector<int>{1, 0});
}

TEST_CASE("BattleScreen restores both RNG streams and rejects incomplete bundles") {
    BattleScreen original(BattleModel(makeShortSchedule()), 111, 222);
    const SaveGame saved = original.buildSaveGame();
    const BattleScreenRestore valid{saved.rngState, saved.aiRngState, {}, "MYLOADED"};
    BattleScreen restored(BattleModel(makeShortSchedule()), 999, 888, &valid);
    CHECK(restored.buildSaveGame().rngState == saved.rngState);
    CHECK(restored.buildSaveGame().aiRngState == saved.aiRngState);
    CHECK(BattleScreenTestApi::currentSaveNameForTest(restored) == "MYLOADED");
    for (const auto& bad : {
             BattleScreenRestore{saved.rngState, "invalid", {}, "BADAI"},
             BattleScreenRestore{"invalid", saved.aiRngState, {}, "BADRNG"},
             BattleScreenRestore{"", "", {}, "EMPTY"}}) {
        REQUIRE_THROWS_AS(BattleScreen(BattleModel(makeShortSchedule()), 999, 888, &bad),
                          std::runtime_error);
    }
}

// --- Stage 11 Task 6: the AI's own Charge decision, end to end -----------

TEST_CASE("Stage 11 Task 6: an AI-controlled attacker adjacent to a supply-starved (weak) "
         "defender charges via the REAL devIssueAttack seam ai_turn_driver.cpp itself uses "
         "[RE 004373d0/00476e60]") {
    Harness h;
    TempDir logDir("ai_battle_e2e_charge");
    const fs::path logPath = logDir / "combat.log";
    CombatLog log;
    REQUIRE(log.open(logPath, "# header"));
    h.ctx.combatLog = &log;

    BattleModel m(makeAdjacentChargeScenario());
    m.state.aiControlled = {true, false};
    seedSupply(m.state, 8);
    m.state.units[0].stat7 = 100;
    // an(0) = stat9*0.016 = 90*0.016 = 1.44 > 1.4 (class 1, non-mounted
    // threshold) -- the SAME free-charge derivation charge_screen_test.cpp's
    // own fixtures use (this file's own kTerrFxText also carries Morale=0,
    // makeAdjacentChargeScenario's own citation confirms the same reduction
    // applies here).
    m.state.units[0].stat9 = 90;
    m.state.units[1].supply = 0;  // aiShouldCharge's own "def<1" arm -- unitFireEstimate(defender)==0
    m.state.units[1].stat7 = 50;
    m.state.units[1].stat8 = 50;  // troopsInHex nonzero divisor for planCharge's own free-charge shortcuts

    BattleScreen s(std::move(m), /*rngSeed=*/11, /*aiRngSeed=*/23);
    selectKeepingStat9(s, [&] { s.enter(h.ctx); });
    selectKeepingStat9(s, [&] { REQUIRE(s.aiSelectUnit(0)); });  // stat9 90 is the knob (#103)
    const AttackResult r = s.devIssueAttack(h.ctx, 5, 6);
    CHECK(r.ok);
    CHECK(r.charged);
    CHECK_FALSE(BattleScreenTestApi::chargeModalOpen(s));  // the AI never opens a modal

    const std::vector<std::string> lines = readLines(logPath);
    CHECK(linesWithPrefix(lines, "CHARGE|").size() == 1);
}

TEST_CASE("Stage 11 Task 6: the SAME fixture with the attacker's supply at 3 makes an ordinary "
         "attack instead -- aiShouldCharge's own supply<4 gate [RE 004373d0]") {
    Harness h;
    TempDir logDir("ai_battle_e2e_no_charge");
    const fs::path logPath = logDir / "combat.log";
    CombatLog log;
    REQUIRE(log.open(logPath, "# header"));
    h.ctx.combatLog = &log;

    BattleModel m(makeAdjacentChargeScenario());
    m.state.aiControlled = {true, false};
    seedSupply(m.state, 8);
    m.state.units[0].supply = 3;  // below aiShouldCharge's own supply>=4 gate
    m.state.units[0].stat7 = 100;
    m.state.units[0].stat9 = 90;
    m.state.units[1].supply = 0;
    m.state.units[1].stat7 = 50;
    m.state.units[1].stat8 = 50;

    BattleScreen s(std::move(m), /*rngSeed=*/11, /*aiRngSeed=*/23);
    selectKeepingStat9(s, [&] { s.enter(h.ctx); });
    selectKeepingStat9(s, [&] { REQUIRE(s.aiSelectUnit(0)); });  // stat9 90 is the knob (#103)
    const AttackResult r = s.devIssueAttack(h.ctx, 5, 6);
    CHECK(r.ok);
    CHECK_FALSE(r.charged);

    const std::vector<std::string> lines = readLines(logPath);
    CHECK(linesWithPrefix(lines, "CHARGE|").empty());
}

// --- Stage 39 (#176): the headless driver on the one-turn fixture ---

TEST_CASE("playBattleToEnd plays both seats to the graded end and reports the screen's own grade",
          "[stage39]") {
    for (const int playerSide : {0, 1}) {
        INFO("playerSide " << playerSide);
        Harness h;
        BattleModel m(makeShortSchedule());
        m.playerSide = playerSide;
        seedSupply(m.state);
        const HeadlessBattleResult r = playBattleToEnd(h.ctx, std::move(m), 201, 202);
        REQUIRE(r.ended);
        CHECK(r.error.empty());
        CHECK(r.halves == 2);  // the one-turn schedule ends at the close of turn 1's second half
        CHECK(r.turn == 1);
        // The turn-limit end is not early: the grade is the VP ratio's alone.
        const BattleGrade expected = computeBattleOutcome(r.vp, playerSide, r.turn, 1, EarlyFinish::kNotEarly);
        CHECK(r.grade.tier == expected.tier);
        CHECK(r.column == outcomeColumn(r.grade.tier, playerSide));
    }
}

TEST_CASE("playBattleToEnd reports a battle that has not ended by the half limit", "[stage39]") {
    Harness h;
    BattleModel m(makeShortSchedule());
    seedSupply(m.state);
    const HeadlessBattleResult r = playBattleToEnd(h.ctx, std::move(m), 201, 202, /*maxHalves=*/1);
    CHECK_FALSE(r.ended);
    CHECK(r.halves == 1);
    CHECK(r.error.find("no end after 1 halves") != std::string::npos);
}

TEST_CASE("playBattleToEnd refuses a context that holds a campaign", "[stage39]") {
    Harness h;
    h.ctx.campaign = CampaignRun{};
    BattleModel m(makeShortSchedule());
    seedSupply(m.state);
    const HeadlessBattleResult r = playBattleToEnd(h.ctx, std::move(m), 201, 202);
    CHECK_FALSE(r.ended);
    CHECK(r.halves == 0);
    CHECK(r.error.find("campaign") != std::string::npos);
}
