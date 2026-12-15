// shell/screens/ai_turn_driver.h (Stage 7 Task 14): the AI turn driver.
// Mirrors battle_screen_test.cpp's own disk-backed Harness pattern (a
// synthetic PICS/SPREAD tree BattleScreen::enter() loads for real) since
// AiTurnDriver drives a live BattleScreen through its own public dev/AI
// seams, not a bare BattleState -- combat_invariants.h's helpers back the
// per-order/per-half invariant sweeps.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <climits>
#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>
#include <string>

#include "combat_invariants.h"
#include "combat_test_util.h"  // hexRef
#include "corpus_util.h"
#include "spread_fixture_text.h"
#include "gamedata/aiprefs.h"
#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/roster.h"
#include "gamedata/spread.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "gamedata/turn_schedule.h"
#include "rules/ai_planner.h"
#include "rules/combat.h"
#include "rules/movement.h"
#include "rules/rng.h"
#include "shell/screens/ai_turn_driver.h"
#include "shell/screens/battle_screen.h"
#include "shell/screens/battle_screen_test_api.h"
#include "shell_test_util.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::harness::assertStateInvariants;
using cwg2::test::corpusDataRoot;
using cwg2::test::dismissEnterModal;
using cwg2::test::RecordingScreenManager;
using cwg2::test::humanNoopHalf;
using cwg2::test::pressEnter;
using cwg2::test::runFullHalfSimulatingHuman;
using cwg2::test::TempDir;
using cwg2::test::writeMinimalLbm;
using cwg2::test::writeTextFile;

namespace {

// UNITTYPE.TXT: one class-1 (Infantry) row -- combat_test_util.h's own
// convention, sufficient for findFirstPlayerUnit's LOWEST-priority scan
// group and for every combat/movement/dig-in/rest gate this driver exercises.
// Plus a class-7 (Artillery) row, id 9002, "Form Change"=1 -- unreferenced by
// every existing test in this file (a superset table, the SAME "extra rows
// are inert" convention combat_test_util.h's own header comment documents),
// added only for the Wave 5 Task U AI-half-completes-without-hang test below
// (a limbered artillery unit whose ranged attack the unlimber gate rejects).
// Plus a class-5 (Cavalry) row, id 9003 -- one of the three "light" classes
// (ai_planner.h's own citation, {3,5,6}=Specialist/Cavalry/Scout) that
// trigger AiPosture::kMajorityLight (decision-value 0xc), used only by the
// spec-review fix-round production-wiring test below.
const std::string kUnitTypeText =
    "ID\tGfx id#\tclass\tStack\t3Sizes?\tDescription\tForm Change\r\n"
    "9001\t1\t1\t0\t0\tInfantry\t1\r\n"
    "9002\t1\t7\t0\t0\tArtillery\t1\r\n"
    "9003\t1\t5\t0\t0\tCavalry\t1\r\n";

// WEAPON.TXT: Range 0 (melee -- attacker/defender must be hex-adjacent),
// Full Supply/Supply Cost = Boone's Sharpshooters' own real corpus values
// (rules/orders.h's own citation, matching battle_screen_test.cpp's
// kWeaponText), Power a plausible nonzero firepower base. Plus a Range-5
// artillery weapon, id 502 (Wave 5 Task U's own AI test, same "inert extra
// row" convention as the unit-type table above).
const std::string kWeaponText =
    "ID\tRange\tPower\tFull Supply\tSupply Cost\r\n501\t0\t50\t8\t5\r\n502\t5\t50\t8\t5\r\n";

const std::string kTileInfoText =
    "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
    "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
    "1\t1\tTest\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";

// TERRFX.TXT: class 1, both formations -- Move=1 (cheap, lets units reach
// each other within a small MP budget), Dig In?=1/Rest=1 (legal everywhere,
// so the dig-in/rest dispatch paths have somewhere to succeed).
const std::string kTerrFxText =
    " ID\tName\tClass\tFormation\tDescription\tContig?\tMove\tForm\tAttack\tFlee\tDig In?\tRest\t"
    "Prepared\tNatural\tO-Move \tH-Move\tMorale\tO-Form\tH-Form\tO-digin\tH-digin\tO-Rest\tH-Rest\t"
    "O-Attack\tH-Attack\tO-Defend\tH-Defend\tName\tDescription\r\n"
    "1\tGrass\t1\t0\tTest\t0\t1\t3\t0\t3\t1\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tTest\r\n"
    "1\tGrass\t1\t1\tTest\t0\t1\t3\t0\t3\t1\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tTest\r\n";

const std::string kTransFxText =
    "TerrFX ID\tIndex\tGraphic id\tLOS Block?\tName\t\tComment\r\n"
    "1\t1\t0\t0\tGrass\t\t\"(Base terrain, can accept overlays)\"\r\n";

// TERRFX.TXT variant carrying a nonzero Attack cost at formation 1 (Wave 5
// Task T's own Attack MP-cost gate) -- kTerrFxText above fixes Attack at 0,
// a neutral no-op every OTHER test in this file relies on; this variant
// gives Grass/class-1/formation-1 an Attack cost of 7 (the real TERRFX.TXT
// Grass row, terrfx_test.cpp's own corpus citation) so a low-MP attacker's
// melee attack is genuinely unaffordable, for the AI-half-completes test
// below.
const std::string kTerrFxTextHighAttackCost =
    " ID\tName\tClass\tFormation\tDescription\tContig?\tMove\tForm\tAttack\tFlee\tDig In?\tRest\t"
    "Prepared\tNatural\tO-Move \tH-Move\tMorale\tO-Form\tH-Form\tO-digin\tH-digin\tO-Rest\tH-Rest\t"
    "O-Attack\tH-Attack\tO-Defend\tH-Defend\tName\tDescription\r\n"
    "1\tGrass\t1\t0\tTest\t0\t1\t3\t0\t3\t1\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tTest\r\n"
    "1\tGrass\t1\t1\tTest\t0\t1\t3\t7\t3\t1\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tTest\r\n";

// (26-8)+0*29+1 -- a small-but-real turn count (not the actual field, just
// enough rows for turnScheduleIndex to resolve).
const std::string kTurnTimeText = "7:00\t0\r\n10:00\t0\r\n20:00\t1\r\n";

const std::string kSoundFxText =
    "Infantry = 9001\t\t\r\n9001\t0\t0\tInf_Mv_N.wav\tInfantry, movement mode\r\n";

const std::string kVideoText = "1\t0\t9\t0\t0\tTest.smk\r\n";

struct Harness {
    TempDir dir{"ai_turn"};
    AppContext ctx{};

    // `terrFxText` defaults to the shared kTerrFxText (Attack==0 everywhere,
    // a neutral no-op for every pre-existing test in this file); the Wave 5
    // Task T AI-half-completes test below passes a variant with a nonzero
    // Attack cost instead, so it needs no second Harness-like struct.
    explicit Harness(const std::string& terrFxText = kTerrFxText) {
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
        writeTextFile(dir / "SPREAD" / "TERRFX.TXT", terrFxText);
        writeTextFile(dir / "SPREAD" / "TRANSFX.TXT", kTransFxText);
        writeTextFile(dir / "SPREAD" / "TURNTIME.TXT", kTurnTimeText);
        writeTextFile(dir / "SPREAD" / "SOUNDFX.TXT", kSoundFxText);
        writeTextFile(dir / "SPREAD" / "VIDEO.TXT", kVideoText);
        ctx.paths = GameDataPaths{dir.path()};
    }
};

ScenarioSet makeBareMap() {
    ScenarioSet set;
    set.info.fullName = "AI Turn Test";
    set.info.firstTurn = GameDate{1, 1, 2000, 0};
    set.info.lastTurn = GameDate{1, 1, 2000, 1};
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
    return set;
}

Roster resolveTestRoster(std::vector<UnitRecord> units, std::vector<OrgRecord> orgs) {
    const SpreadTable unitTypes = parseSpreadTable(
        reinterpret_cast<const uint8_t*>(kUnitTypeText.data()), kUnitTypeText.size(), "UNITTYPE.TXT");
    const SpreadTable weapons = parseSpreadTable(
        reinterpret_cast<const uint8_t*>(kWeaponText.data()), kWeaponText.size(), "WEAPON.TXT");
    return resolveRoster(std::move(units), {}, std::move(orgs), unitTypes, weapons);
}

UnitRecord makeAiUnit(int id, int side, int hexId, int orgNodeId, int men = 100) {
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

OrgRecord makeCorpsOrg(int id, int side) {
    OrgRecord o;
    o.id = id;
    o.side = side;
    o.orgLevel = 0;
    o.corpsOrgId = id;
    return o;
}

// Two side-0 units (same org -- one AI group) near (5,5); one side-1 unit
// adjacent to the first side-0 unit (melee range, weapon 501's Range=0), so
// a real attack can resolve. `unionAdjacentToConfed0` -- the real hexNeighbors
// stagger, not a hand-derived col/row delta -- guarantees hex-adjacency.
ScenarioSet makeCombatSet() {
    ScenarioSet set = makeBareMap();
    const int confedHexA = 5 * 100 + 5;
    const int confedHexB = 5 * 100 + 6;
    const auto neighborsOfA = hexNeighbors(5, 5);
    const int unionHex = neighborsOfA[0].first * 100 + neighborsOfA[0].second;

    std::vector<UnitRecord> units = {
        makeAiUnit(1001, /*side=*/0, confedHexA, /*orgNodeId=*/100),
        makeAiUnit(1002, /*side=*/0, confedHexB, /*orgNodeId=*/100),
        makeAiUnit(2001, /*side=*/1, unionHex, /*orgNodeId=*/200),
    };
    set.roster = resolveTestRoster(units, {makeCorpsOrg(100, 0), makeCorpsOrg(200, 1)});
    set.placement = buildPlacement(set.roster.units);
    return set;
}

// BattleUnit::supply defaults to 0 (buildBattleState reads it off the
// roster's own raw .UDT field, which this file's synthetic UnitRecords never
// populate -- combat_harness_test.cpp's own buildState() sets it directly
// post-construction for the same reason). A resolved attack always costs 1
// supply (combat_invariants.h's own citation) -- without this, the ladder's
// supply rung rejects every attack this whole file's combat-dispatch tests rely on.
void seedSupply(BattleState& state, int amount = 8) {
    for (BattleUnit& u : state.units) u.supply = amount;
}

BattleModel makeCombatModel(int aiSide = 0) {
    BattleModel m(makeCombatSet());
    m.playerSide = 1 - aiSide;
    m.state.aiControlled[size_t(aiSide)] = true;
    seedSupply(m.state);
    return m;
}

AiPrefs neutralPrefs() {
    AiPrefs p;
    p.attackThreshold = 1.0f;
    p.changeChance = 0;
    p.hqOrderFromGlobalChangeChance = 0;
    p.groupOrderFromHqChangeChance = 0;
    return p;
}

// Loads the SAME UNITTYPE/WEAPON tables BattleScreen::enter() itself reads
// off `paths` -- AiTurnDriver's own constructor citation: supplied by the
// caller rather than re-read from BattleScreen's own private members.
// Wave 8 Task H fix round: tileInfo/terrFx/transFx loaded the SAME way
// BattleScreen::enter() itself loads its own same-named members, so
// AiTurnDriver's constructor here gets the SAME kind of real map/terrain
// data production wiring now threads (this file's own "production-wiring"
// test below needs a genuinely resolvable board -- makeCombatModel()'s own
// map, not a synthetic empty one -- to prove the fix, not just compile).
struct Deps {
    SpreadTable unitTypes;
    SpreadTable weapons;
    AiPrefs prefs = neutralPrefs();
    StdRng chanceRng{1};
    TileInfoTable tileInfo;
    TerrFxTable terrFx;
    TransFxTable transFx;
    explicit Deps(const GameDataPaths& paths)
        : unitTypes(loadSpreadTable(paths.spreadDir() / "UNITTYPE.TXT")),
          weapons(loadSpreadTable(paths.spreadDir() / "WEAPON.TXT")),
          tileInfo(loadTileInfo(paths.spreadDir() / "TILEINFO.TXT")),
          terrFx(loadTerrFx(paths.spreadDir() / "TERRFX.TXT")),
          transFx(loadTransFx(paths.spreadDir() / "TRANSFX.TXT")) {}
};

// Quality-pass fold: the ~16 call sites in this file that build an
// AiTurnDriver over a `Deps` fixture all constructed it identically modulo
// `totalTurns` -- collapsed to one helper. `deps` is taken by reference
// (not const): AiTurnDriver's own constructor borrows `deps.unitTypes`/
// `deps.weapons`/`deps.prefs`/`deps.chanceRng` by reference too, so `deps`
// must outlive the returned driver exactly like it did at every inlined
// call site this replaces. Relies on C++17's mandatory copy elision for the
// `return` below -- AiTurnDriver holds reference members, so it has no
// usable copy/move assignment, only direct-construction-in-place.
AiTurnDriver makeDriver(BattleScreen& s, Deps& deps, int totalTurns = 48) {
    const AiMapContext mapCtx{&s.model().set.map, &deps.tileInfo, &deps.terrFx, &deps.transFx};
    return AiTurnDriver(s, s.model().set.roster, deps.unitTypes, deps.weapons, deps.prefs, totalTurns,
                        deps.chanceRng, mapCtx);
}

}  // namespace

TEST_CASE("tick() advances exactly one order per call [RE ai.md: 'ONE order per idle tick']") {
    Harness h;
    BattleScreen s(makeCombatModel());
    s.enter(h.ctx);
    dismissEnterModal(s, h.ctx);
    Deps deps(h.ctx.paths);
    AiTurnDriver driver = makeDriver(s, deps);

    AiPlan plan;
    AiOrder noop1;
    noop1.unitNum = 0;
    noop1.action = AiAction::kNoop;
    AiOrder noop2 = noop1;
    plan.orders = {noop1, noop2};
    AiOrder term;
    term.action = AiAction::kTerminator;
    plan.orders.push_back(term);
    driver.setPlanForTest(plan);

    CHECK(driver.ordersProcessedThisHalf() == 0);
    CHECK(driver.tick(h.ctx));  // noop1
    CHECK(driver.ordersProcessedThisHalf() == 1);
    CHECK(driver.tick(h.ctx));  // noop2
    CHECK(driver.ordersProcessedThisHalf() == 2);
    CHECK_FALSE(driver.tick(h.ctx));  // terminator -- half ends
    CHECK(driver.ordersProcessedThisHalf() == 3);
}

TEST_CASE("The AI terminator buys Over once per idle unit", "[supply221]") {
    Harness h;
    auto m = makeCombatModel();
    m.state.supplyPool[0] = 1000000;
    SECTION("an underfull unit pays for Full only") { m.state.units[0].supply = 7; }
    SECTION("a full unit pays for Over") {}
    m.state.units[1].mp = 0;
    m.state.units[1].supply = 3;
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    Deps deps(h.ctx.paths);
    auto driver = makeDriver(s, deps);
    AiPlan plan;
    AiOrder term;
    term.action = AiAction::kTerminator;
    plan.orders = {term};
    driver.setPlanForTest(plan);
    const auto& model = s.model();
    const auto& u = model.state.units[0];
    const auto ladder = resupplyLadder(model.state, u, model.set.map, weaponSupplyInfo(u, deps.weapons));
    const auto expected = ladder[u.supply == 8 ? 0 : 1];
    REQUIRE(expected.cost > 0);
    CHECK_FALSE(driver.tick(h.ctx));
    CHECK(u.supply == expected.newSupply);
    CHECK(model.state.units[1].supply == 3);
    CHECK(model.state.supplyPool[0] == 1000000 - expected.cost);
}

TEST_CASE("terminator ends the half via exactly one finishEndTurn (currentSide flips once, not twice)") {
    Harness h;
    BattleScreen s(makeCombatModel());
    s.enter(h.ctx);
    Deps deps(h.ctx.paths);
    AiTurnDriver driver = makeDriver(s, deps);

    const int sideBefore = s.model().state.currentSide;
    REQUIRE(sideBefore == 0);
    runFullHalfSimulatingHuman(driver, s, h.ctx);
    // One finishEndTurn -> one endHalf -> currentSide flips 0->1 exactly
    // once. Two calls would flip it back to 0.
    CHECK(s.model().state.currentSide == 1);
}

TEST_CASE("a full AI half on a small live scenario preserves ALL per-order state invariants "
          "[INV combat_invariants.h]") {
    Harness h;
    BattleScreen s(makeCombatModel());
    s.enter(h.ctx);
    Deps deps(h.ctx.paths);
    AiTurnDriver driver = makeDriver(s, deps);

    const BattleState before = s.model().state;
    CHECK_NOTHROW(runFullHalfSimulatingHuman(driver, s, h.ctx));
    assertStateInvariants(before, s.model().state);
}

TEST_CASE("undo is cleared at AI-half end -- no AI-authored move/attack entry survives into the "
          "next turn [REQUIRED: 'undo must not span the AI half']") {
    Harness h;
    BattleScreen s(makeCombatModel());
    s.enter(h.ctx);
    Deps deps(h.ctx.paths);
    AiTurnDriver driver = makeDriver(s, deps);
    // The AI's own orders go through devIssueMove/devIssueAttack -- the SAME
    // lanes that push onto the shared undo_ stack a human click does -- so a
    // real half genuinely has something to clear, not an already-empty stack.
    runFullHalfSimulatingHuman(driver, s, h.ctx);
    // Cleared at half-START (whatever the PREVIOUS side left behind) AND at
    // half-END (this driver's own extension -- see ai_turn_driver.h's own
    // "UNDO" citation) -- either way, nothing survives past this call.
    CHECK(s.undoEmpty());
}

TEST_CASE("the REQUIRED defensive cap: runFullHalf stops at exactly kMaxAiOrders+1 dispatches "
          "and force-ends via the normal half-end tail") {
    Harness h;
    BattleScreen s(makeCombatModel());
    s.enter(h.ctx);
    dismissEnterModal(s, h.ctx);
    Deps deps(h.ctx.paths);
    AiTurnDriver driver = makeDriver(s, deps);

    AiPlan plan;
    AiOrder noop;
    noop.unitNum = 0;
    noop.action = AiAction::kNoop;
    plan.orders.assign(size_t(AiTurnDriver::kMaxAiOrders) + 500, noop);
    driver.setPlanForTest(plan);

    const int ticks = driver.runFullHalf(h.ctx);
    CHECK(driver.cappedThisHalf());
    CHECK(driver.ordersProcessedThisHalf() == AiTurnDriver::kMaxAiOrders + 1);
    CHECK(ticks == AiTurnDriver::kMaxAiOrders + 1);
    // The cap's own force-end still ran the real half-end tail -- side flips
    // exactly like a normal terminator-triggered end would.
    CHECK(s.model().state.currentSide == 1);
}

TEST_CASE("#263: an expired computer half before the first tick cannot inherit the opponent's plan",
          "[timer263]") {
    Harness h;
    BattleScreen s(makeCombatModel(/*aiSide=*/0));
    BattleScreenTestApi::setAiSide(s, 1, true);
    s.enter(h.ctx);
    Deps deps(h.ctx.paths);
    AiTurnDriver driver = makeDriver(s, deps);
    runFullHalfSimulatingHuman(driver, s, h.ctx);
    REQUIRE(s.model().state.currentSide == 1);
    REQUIRE(driver.previousPlanForTest(0));
    REQUIRE_FALSE(driver.previousPlanForTest(1));
    driver.endHalf(h.ctx);
    CHECK(s.model().state.currentSide == 0);
    CHECK_FALSE(driver.previousPlanForTest(1));
}

TEST_CASE("plan-history threading: a side's second half sees its first half's plan "
          "[RE ai_planner.h: cross-turn AiPlan persistence -- sticky groups]") {
    Harness h;
    BattleScreen s(makeCombatModel(/*aiSide=*/0));
    BattleScreenTestApi::setAiSide(s, 1, true);  // both sides AI-controlled -- drive the whole battle through the driver
    s.enter(h.ctx);
    Deps deps(h.ctx.paths);
    AiTurnDriver driver = makeDriver(s, deps);

    REQUIRE_FALSE(driver.previousPlanForTest(0).has_value());
    runFullHalfSimulatingHuman(driver, s, h.ctx);  // side 0's first half
    REQUIRE(driver.previousPlanForTest(0).has_value());
    const size_t groupCountHalf1 = driver.previousPlanForTest(0)->groups.size();
    REQUIRE(groupCountHalf1 >= 1);
    std::vector<int> membersHalf1 = driver.previousPlanForTest(0)->groups[0].phase0;

    runFullHalfSimulatingHuman(driver, s, h.ctx);  // side 1's first half
    runFullHalfSimulatingHuman(driver, s, h.ctx);  // side 0's SECOND half -- must thread `previous`

    REQUIRE(driver.previousPlanForTest(0).has_value());
    // Sticky groups: ai_DrlFormGroups never re-clusters an already-active
    // group (ai_planner.h's own citation) -- the SAME group, same
    // membership, persists rather than being rebuilt from scratch.
    CHECK(driver.previousPlanForTest(0)->groups.size() == groupCountHalf1);
    REQUIRE_FALSE(driver.previousPlanForTest(0)->groups.empty());
    CHECK(driver.previousPlanForTest(0)->groups[0].phase0 == membersHalf1);
}

TEST_CASE("Stage 9 save/load seam: previousPlans()/restorePreviousPlans() round-trip "
          "the whole per-side history, independent of previousPlanForTest's own indexing") {
    Harness h;
    BattleScreen s(makeCombatModel());
    s.enter(h.ctx);
    Deps deps(h.ctx.paths);
    AiTurnDriver driver = makeDriver(s, deps);

    // Fresh driver: both sides empty.
    CHECK_FALSE(driver.previousPlans()[0].has_value());
    CHECK_FALSE(driver.previousPlans()[1].has_value());

    AiPlan side0Plan;
    side0Plan.globalStrategy = 1;
    AiGroup g;
    g.active = true;
    g.objectiveHex = 42;
    g.phase0 = {3, 5, 7};
    side0Plan.groups.push_back(g);

    AiPlan side1Plan;
    side1Plan.globalStrategy = 0;

    driver.restorePreviousPlans({std::optional<AiPlan>(side0Plan), std::optional<AiPlan>(side1Plan)});

    const auto& restored = driver.previousPlans();
    REQUIRE(restored[0].has_value());
    REQUIRE(restored[1].has_value());
    CHECK(restored[0]->globalStrategy == 1);
    REQUIRE(restored[0]->groups.size() == 1);
    CHECK(restored[0]->groups[0].objectiveHex == 42);
    CHECK(restored[0]->groups[0].phase0 == std::vector<int>{3, 5, 7});
    CHECK(restored[1]->globalStrategy == 0);
    CHECK(restored[1]->groups.empty());

    // previousPlanForTest reads the SAME array (battle_screen.h's own
    // "delegates to previousPlans()" citation) -- not a separate copy.
    CHECK(driver.previousPlanForTest(0)->globalStrategy == 1);

    // Restoring an all-nullopt bundle clears both sides again -- proves
    // this is a plain assignment, not a merge/accumulate.
    driver.restorePreviousPlans({std::nullopt, std::nullopt});
    CHECK_FALSE(driver.previousPlans()[0].has_value());
    CHECK_FALSE(driver.previousPlans()[1].has_value());
}

TEST_CASE("pause-vs-drain regression tooth: a dispatched attack leaves its result modal OPEN, "
          "and a further tick() is a genuine no-op until the human dismisses it "
          "[REQUIRED -- ai_turn_driver.h's own 'MODALS (FIX ROUND)' policy]") {
    // Mutation check performed by hand for this tooth (not re-run by CI):
    // temporarily restore an Enter-key auto-dismiss right after the
    // devIssueAttack call in dispatchMoveOrAttack, rebuild, and confirm the
    // REQUIRE(s.turnModalOpen()) below fails -- then revert. Without this
    // test, runFullHalfSimulatingHuman's own dismiss loop absorbs either
    // behavior (auto-drain or genuine pause) and the whole fix round is
    // unprotected against a silent regression back to auto-drain.
    Harness h;
    BattleModel combat = makeCombatModel();
    cwg2::rules_test::refreshesGateReady(combat.state.units[0]);  // the driver's selection refreshes stat9 (#103)
    BattleScreen s(std::move(combat));
    s.enter(h.ctx);
    dismissEnterModal(s, h.ctx);
    Deps deps(h.ctx.paths);
    AiTurnDriver driver = makeDriver(s, deps);

    // unit 0 (confed) and unit 2 (union) are hex-adjacent by construction
    // (makeCombatSet's own hexNeighbors-derived placement, weapon 501's
    // Range=0) -- a direct Attack(3) order at unit 2's own hex resolves in
    // range with no fallback needed, so exactly ONE devIssueAttack call (and
    // therefore exactly one presentAttackResult modal) happens this tick.
    const int enemyHex = s.model().state.units[2].hexId;
    AiPlan plan;
    AiOrder atk;
    atk.unitNum = 0;
    atk.action = AiAction::kAttack;
    atk.targetHex = enemyHex;
    atk.groupIndex = 0;
    plan.orders = {atk};
    AiOrder term;
    term.action = AiAction::kTerminator;
    plan.orders.push_back(term);
    driver.setPlanForTest(plan);

    REQUIRE_FALSE(s.turnModalOpen());
    CHECK(driver.tick(h.ctx));  // dispatches the attack order
    const int processedAfterAttack = driver.ordersProcessedThisHalf();
    REQUIRE(processedAfterAttack == 1);

    cwg2::test::finishWalks(s, h.ctx);
    // THE TOOTH: the attack's own result modal must still be open -- if the
    // driver silently auto-dismissed it (the pre-fix-round drainModals()
    // behavior this test guards against), this would already be false.
    REQUIRE(s.turnModalOpen());

    // A further tick() while that modal is open must be a genuine no-op --
    // no order consumed, the terminator never reached.
    CHECK(driver.tick(h.ctx));
    CHECK(driver.ordersProcessedThisHalf() == processedAfterAttack);
    CHECK(s.turnModalOpen());

    // Only once the human dismisses (the normal handleEvent path) does the
    // driver make progress again -- presentAttackResult's own sequence can
    // queue more than one message (retreat notice / leader-replacement /
    // the result table, battle_screen.h's own "up to four messages" citation),
    // so drain the whole queue the same way a human clicking OK repeatedly
    // would, bounded so a genuinely stuck widget can't hang this test.
    int guard = 0;
    while (s.turnModalOpen() && guard++ < 8) cwg2::test::pressEnter(s, h.ctx);
    CHECK_FALSE(s.turnModalOpen());
    CHECK_FALSE(driver.tick(h.ctx));  // terminator -- half ends
}

TEST_CASE("rejection follow-up: 0x72 adjacent-retry attacks a neighbor of an out-of-range target "
          "[RE ai.md g_AiOrderResult 0x72]") {
    Harness h;
    ScenarioSet set = makeBareMap();

    // confedHex's own neighbor ring gives an ADJACENT enemy hex (melee
    // range); a neighbor of THAT hex, excluded from confedHex's own ring, is
    // a genuinely out-of-range (distance 2) enemy hex. order.targetHex names
    // the FAR enemy (forces the direct attack to reject on range); the 0x72
    // analog must find and hit the NEAR one instead, via targetHex's own
    // neighbor scan.
    // Picked via hexDistance directly (this game's own stagger topology,
    // rules/combat.h's own primitive) rather than manual ring-set
    // arithmetic, which turned out NOT to reliably imply "2 hexes away" --
    // a neighbor-of-a-neighbor can still be hexDistance 1 from the origin
    // under this grid's real metric.
    const int confedHex = 10 * 100 + 10;
    const auto ring1 = hexNeighbors(10, 10);
    const int nearHex = ring1[0].first * 100 + ring1[0].second;  // adjacent to confedHex
    // farHex must satisfy BOTH: hexDistance(confedHex,farHex)>1 (so the ladder's
    // reach rung -- the SAME hexDistance-based withinWeaponReach this
    // fixture's attack ultimately checks -- genuinely rejects a direct hit)
    // AND nearHex must appear in hexNeighbors(farHex) ITSELF (the exact scan
    // tryAdjacentAttack performs) -- not merely the reverse, since this
    // offset grid's neighbor lists aren't assumed symmetric here.
    int farHex = -1;
    for (const auto& [c, r] : hexNeighbors(nearHex / 100, nearHex % 100)) {
        const int hex = c * 100 + r;
        if (hexDistance(confedHex, hex) <= 1) continue;
        bool nearIsNeighborOfHex = false;
        for (const auto& [c2, r2] : hexNeighbors(c, r))
            if (c2 * 100 + r2 == nearHex) nearIsNeighborOfHex = true;
        if (nearIsNeighborOfHex) {
            farHex = hex;
            break;
        }
    }
    REQUIRE(farHex != -1);
    REQUIRE(hexDistance(confedHex, nearHex) <= 1);  // nearHex must itself be melee range of the attacker

    std::vector<UnitRecord> units = {
        makeAiUnit(1001, /*side=*/0, confedHex, /*orgNodeId=*/100),  // index 0: the attacker
        makeAiUnit(2001, /*side=*/1, nearHex, /*orgNodeId=*/200),    // index 1: the 0x72 fallback target
        makeAiUnit(2002, /*side=*/1, farHex, /*orgNodeId=*/200),     // index 2: the (rejected) direct target
    };
    set.roster = resolveTestRoster(units, {makeCorpsOrg(100, 0), makeCorpsOrg(200, 1)});
    set.placement = buildPlacement(set.roster.units);

    BattleModel m(set);
    m.playerSide = 1;
    m.state.aiControlled[0] = true;
    seedSupply(m.state);
    // MP 3, exactly this fixture's own melee reform cost (kTerrFxText's
    // "Form" column) -- found the hard way (a temporary diagnostic pass):
    // issueAttackOrder's own move-and-attack composition would otherwise
    // walk the attacker up to farHex and succeed there too (this fixture's
    // cheap 1-MP terrain makes a 1-hex approach trivial), masking the
    // rejection this test needs; MP 0 over-corrected THAT but then also
    // starved the melee attack's own mandatory pre-attack reform-to-line
    // (combat.cpp's prepareAttackFormation, resolveAttack's own citation --
    // "an infantry unit ALWAYS fires from line" -- the
    // melee ladder's reform-preview rung refuses an unaffordable reform as
    // code 1 / string 40, the SAME code as the reach rung, which is what a
    // 0-MP unit was actually hitting on nearHex too). MP 3 affords the
    // reform alone (nearHex, no move needed) but not
    // reform PLUS the 1-MP approach move farHex's move-and-attack would
    // need -- that combined attempt rolls back cleanly (battle_screen_
    // input.cpp's own "commits the move then rolls it back on an
    // unaffordable attack" citation), leaving a genuine, recoverable
    // rejection for the 0x72 fallback to act on.
    m.state.units[0].mp = 3;
    cwg2::rules_test::refreshesGateReady(m.state.units[0]);  // the driver's selection refreshes stat9 (#103)
    BattleScreen s(std::move(m), /*rngSeed=*/12345);  // fixed: determinism, not the casualty roll itself
    s.enter(h.ctx);
    dismissEnterModal(s, h.ctx);
    Deps deps(h.ctx.paths);
    AiTurnDriver driver = makeDriver(s, deps);

    AiPlan plan;
    AiOrder atk;
    atk.unitNum = 0;
    atk.action = AiAction::kAttack;
    atk.targetHex = farHex;
    atk.groupIndex = 0;
    plan.orders = {atk};
    AiOrder term;
    term.action = AiAction::kTerminator;
    plan.orders.push_back(term);
    driver.setPlanForTest(plan);

    const int farMenBefore = s.model().state.units[2].men;
    // The attack's own result modal genuinely pauses tick() now (this
    // fixture's own attack does open one, win or lose) -- simulate the
    // human clicking through it so the terminator can still run.
    runFullHalfSimulatingHuman(driver, s, h.ctx);

    CHECK(s.model().state.units[2].men == farMenBefore);  // the far, out-of-range enemy is never reachable
    // A resolved melee charges every defender slot 1 supply when it has any (48afd9 / 48cc57), whatever the
    // casualty roll -- a DETERMINISTIC proof the 0x72 fallback's attack on the
    // near enemy was ACCEPTED (not merely a 0-casualty miss on the far one,
    // which men-deltas alone can't tell apart). Side 1 is the human side; nothing resupplies it during this
    // half. `fired` is no proof here: the full half ends and the next half start clears it for both sides
    // (#62); nor is the attacker's own -1, which the AI's end-of-half resupply can refill from supply it
    // captured (#210).
    CHECK(s.model().state.units[1].supply < 8);
}

TEST_CASE("rejection follow-up: an attack with no reachable target relocates or digs in "
          "without corrupting state [RE ai.md g_AiOrderResult 0x75]") {
    Harness h;
    BattleScreen s(makeCombatModel());
    s.enter(h.ctx);
    dismissEnterModal(s, h.ctx);
    Deps deps(h.ctx.paths);
    AiTurnDriver driver = makeDriver(s, deps);

    const int confedUnit = 1;  // the OTHER confed unit -- not adjacent to any enemy
    const int isolatedTarget = 19 * 100 + 19;  // far corner, no unit there at all

    AiPlan plan;
    AiOrder atk;
    atk.unitNum = confedUnit;
    atk.action = AiAction::kAttack;
    atk.targetHex = isolatedTarget;
    atk.groupIndex = 0;
    plan.orders = {atk};
    AiOrder term;
    term.action = AiAction::kTerminator;
    plan.orders.push_back(term);
    driver.setPlanForTest(plan);

    // No attack modal expected: isolatedTarget holds no enemy, so
    // dispatchMoveOrAttack's own hexHasLiveEnemy gate takes the MOVE branch
    // (devIssueMove, never devIssueAttack) -- plain runFullHalf is safe.
    const BattleState before = s.model().state;
    CHECK_NOTHROW(driver.runFullHalf(h.ctx));
    assertStateInvariants(before, s.model().state);
}

TEST_CASE("rejection follow-up: a second Dig-In order for a dug-in unit is handled without corrupting state "
          "[RE 00475b00 case 4]") {
    // The second order finds the unit dug in and becomes Rest (00475b00 case 4). The 0x71 retry this
    // test once covered belongs to the non-Drl executor, which battles never run (ai.md, Half-turn pacing).
    Harness h;
    BattleScreen s(makeCombatModel());
    s.enter(h.ctx);
    dismissEnterModal(s, h.ctx);
    Deps deps(h.ctx.paths);
    AiTurnDriver driver = makeDriver(s, deps);

    AiPlan plan;
    AiOrder digIn;
    digIn.unitNum = 0;
    digIn.action = AiAction::kDigIn;
    plan.orders = {digIn, digIn};  // the second asks Rest, which the first's spent MP refuses
    AiOrder term;
    term.action = AiAction::kTerminator;
    plan.orders.push_back(term);
    driver.setPlanForTest(plan);

    const BattleState before = s.model().state;
    CHECK_NOTHROW(driver.runFullHalf(h.ctx));
    assertStateInvariants(before, s.model().state);
    CHECK(s.model().state.units[0].dugIn);
}

TEST_CASE("rejection follow-up: a limbered artillery unit's ranged attack order is rejected by the "
          "unlimber gate WITHOUT hanging the AI half [RE FUN_00490430:50-54, Wave 5 Task U]") {
    Harness h;
    ScenarioSet set = makeBareMap();

    const int confedHex = 10 * 100 + 10;
    const int unionHex = 13 * 100 + 10;  // within the artillery's Range-5 reach, well short of adjacency

    std::vector<UnitRecord> units = {
        makeAiUnit(1001, /*side=*/0, confedHex, /*orgNodeId=*/100),  // index 0: the limbered artillery
        makeAiUnit(2001, /*side=*/1, unionHex, /*orgNodeId=*/200),   // index 1: in weapon reach
    };
    units[0].unitTypeId = 9002;  // Artillery (class 7), "Form Change"=1 -- kUnitTypeText's own citation
    units[0].weaponId = 502;     // Range 5
    set.roster = resolveTestRoster(units, {makeCorpsOrg(100, 0), makeCorpsOrg(200, 1)});
    set.placement = buildPlacement(set.roster.units);

    BattleModel m(set);
    m.playerSide = 1;
    m.state.aiControlled[0] = true;
    seedSupply(m.state);
    REQUIRE(m.state.units[0].formation == 0);  // limbered -- UnitRecord::formation's own default, unset above
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    dismissEnterModal(s, h.ctx);
    Deps deps(h.ctx.paths);
    AiTurnDriver driver = makeDriver(s, deps);

    AiPlan plan;
    AiOrder atk;
    atk.unitNum = 0;
    atk.action = AiAction::kAttack;
    atk.targetHex = unionHex;
    atk.groupIndex = 0;
    plan.orders = {atk};
    AiOrder term;
    term.action = AiAction::kTerminator;
    plan.orders.push_back(term);
    driver.setPlanForTest(plan);

    const BattleState before = s.model().state;
    // Wave 8 Task R: dispatch the attack order ALONE first (one manual
    // tick(), same as the pause-vs-drain tooth above) so the no-modal/
    // no-hint assertions land BEFORE runFullHalfSimulatingHuman's own
    // dismiss loop would otherwise absorb either a real modal or a
    // suppressed one indistinguishably.
    CHECK(driver.tick(h.ctx));
    // Neither the rejection modal nor the hint/beep fires for this
    // AI-issued rejection -- battle_screen.cpp/battle_screen_input.cpp's own
    // AI-controlled presentation gate keeps it a complete no-op (this
    // predicate's own unlimber-gate refusal doesn't depend on POSITION, so
    // the driver's OWN pre-filter, devAttackRangePtr(), independently skips
    // ever calling devIssueAttack here too -- either gate alone would
    // already make this pass).
    CHECK_FALSE(s.turnModalOpen());
    // Wave 8 Task S: the dispatch-tick hint (str-664 "Opponent Issuing Orders") fires for every
    // dispatched order. The attack itself never reaches devIssueAttack (the pre-filter above skips it);
    // tryAdjacentAttack and tryRelocate find nothing, so the driver gives its Dig In order, and the
    // limbered piece's Dig In, formation change and Rest are refused by their pre-checks, which are
    // silent (#272) whoever is acting. So str-664 is still the last hint. A broken AI gate in
    // rejectHint is caught by "the AI's Dig In fallback after a failed move" instead, whose refused
    // move does reach rejectHint.
    CHECK(s.hud().messageText() == "Opponent Issuing Orders");

    int ticks = 1;
    CHECK_NOTHROW(ticks += runFullHalfSimulatingHuman(driver, s, h.ctx));
    // Well under kMaxAiOrders (5200) -- a genuine "no hang", not merely
    // "eventually rescued by the defensive cap" (Test #849's own citation).
    // This 2-order plan (attack, terminator) plus a small fallback-chain
    // budget (tryAdjacentAttack/tryRelocate/issueDigInOrder, all inline within
    // ONE tick per ai_turn_driver.cpp's own citation) never approaches that
    // cap if the driver isn't stuck retrying the same rejected order.
    CHECK(ticks < 20);
    assertStateInvariants(before, s.model().state);
    // The rejection left the attack itself unresolved (the ladder's "a
    // rejection leaves state untouched" contract, combat_eligibility.h's citation) --
    // proving the unlimber gate actually fired here, not that the attack
    // silently landed (this port's WEAPON.TXT/UNITTYPE.TXT fixture would
    // otherwise let it succeed: Range 5 covers the 3-hex gap, both sides have
    // supply, nothing else here would reject it).
    CHECK_FALSE(s.model().state.units[0].fired);
    CHECK(s.model().state.units[1].men == 100);
}

TEST_CASE("an AI ranged attacker the 00464e50 worthiness rung refuses never fires; the same unit at "
          "gate-ready inputs does [RE ranged rung 6, 4905f0]", "[stage15][worthiness]") {
    // A deployed Range-5 artillery piece three hexes from an infantry target of
    // equal organization strength (stat7 82 / stat8 85 both sides, the records'
    // u7 / u8: 77 vs 77, not > 4x), so rung 6 decides on the attack number alone.
    // The driver's selection stores the refreshed stat9 (#103), and only the
    // attacker's stat10 / stat11 differ between the runs: at 0 the refresh is 42
    // (attack number 0.676, under the 1.1 floor), at 99 it is 77 (1.236, over it).
    // Everything else about the order is legal, so the control run proves the
    // refused run is refused by rung 6.
    const auto runHalf = [](int stat10And11) {
        // Give the deployed class-7 unit an affordable attack so both runs reach rung 6 (#317).
        Harness h(kTerrFxText +
                  "1\tGrass\t7\t1\tTest\t0\t1\t3\t1\t3\t1\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tTest\r\n");
        ScenarioSet set = makeBareMap();
        const int confedHex = 10 * 100 + 10;
        const int unionHex = 13 * 100 + 10;
        std::vector<UnitRecord> units = {
            makeAiUnit(1001, /*side=*/0, confedHex, /*orgNodeId=*/100),
            makeAiUnit(2001, /*side=*/1, unionHex, /*orgNodeId=*/200),
        };
        units[0].unitTypeId = 9002;  // Artillery (class 7)
        units[0].weaponId = 502;     // Range 5
        set.roster = resolveTestRoster(units, {makeCorpsOrg(100, 0), makeCorpsOrg(200, 1)});
        set.placement = buildPlacement(set.roster.units);

        BattleModel m(set);
        m.playerSide = 1;
        m.state.aiControlled[0] = true;
        seedSupply(m.state);
        m.state.units[0].formation = 1;  // deployed: clears the limber rung
        m.state.units[0].stat10 = m.state.units[0].stat11 = stat10And11;
        BattleScreen s(std::move(m));
        s.enter(h.ctx);
        dismissEnterModal(s, h.ctx);
        REQUIRE(s.aiUnitSelectable(0));
        Deps deps(h.ctx.paths);
        AiTurnDriver driver = makeDriver(s, deps);

        AiPlan plan;
        AiOrder atk;
        atk.unitNum = 0;
        atk.action = AiAction::kAttack;
        atk.targetHex = unionHex;
        atk.groupIndex = 0;
        plan.orders = {atk};
        AiOrder term;
        term.action = AiAction::kTerminator;
        plan.orders.push_back(term);
        driver.setPlanForTest(plan);

        const BattleState before = s.model().state;
        int ticks = 0;
        CHECK_NOTHROW(ticks = runFullHalfSimulatingHuman(driver, s, h.ctx));
        CHECK(ticks < 20);
        assertStateInvariants(before, s.model().state);
        // A resolved attack spends 1 supply; `fired` is cleared again by the next half start (#62).
        const bool attacked = s.model().state.units[0].supply < before.units[0].supply;
        return std::pair{attacked, s.model().state.units[1].men};
    };
    const auto [refusedFired, refusedTargetMen] = runHalf(0);
    CHECK_FALSE(refusedFired);         // no attack issued against the target
    CHECK(refusedTargetMen == 100);
    const auto [readyFired, readyTargetMen] = runHalf(99);
    CHECK(readyFired);                 // control: the same order lands once rung 6 passes
    CHECK(readyTargetMen < 100);
}

TEST_CASE("an AI no-op order still selects its unit and stores its refreshed stat9 (#103: 4773b1)",
          "[stage37]") {
    // The original's per-order switch selects at 4773b1, before the case's target returns, for cases
    // 3 / 0x4c among others (ai_turn_driver.cpp selectsBeforeChecks). Each order here targets the unit's own
    // hex, so the driver dispatches nothing; the store must still happen.
    for (const int action : {AiAction::kAttack, AiAction::kMoveAdjacent}) {
        CAPTURE(action);
        Harness h;
        ScenarioSet set = makeBareMap();
        const int ownHex = 10 * 100 + 10;
        set.roster = resolveTestRoster({makeAiUnit(1001, 0, ownHex, 100), makeAiUnit(1002, 0, ownHex + 2, 100),
                                        makeAiUnit(2001, 1, 13 * 100 + 10, 200)},
                                       {makeCorpsOrg(100, 0), makeCorpsOrg(200, 1)});
        set.placement = buildPlacement(set.roster.units);
        BattleModel m(set);
        m.playerSide = 1;
        m.state.aiControlled[0] = true;
        seedSupply(m.state);
        BattleScreen s(std::move(m));
        s.enter(h.ctx);
        dismissEnterModal(s, h.ctx);
        // After the half start's own selection: unit 1 holds a stale stat9 its inputs refresh away from.
        BattleUnit& u = BattleScreenTestApi::modelForTest(s).state.units[1];
        cwg2::rules_test::refreshesGateReady(u);
        u.stat9 = 50;
        Deps deps(h.ctx.paths);
        AiTurnDriver driver = makeDriver(s, deps);
        AiPlan plan;
        AiOrder order;
        order.unitNum = 1;
        order.action = action;
        order.targetHex = ownHex + 2;
        order.groupIndex = 0;
        AiOrder term;
        term.action = AiAction::kTerminator;
        plan.orders = {order, term};
        driver.setPlanForTest(plan);
        REQUIRE(driver.tick(h.ctx));  // the order, not yet the terminator (whose half end rolls the stats)
        CHECK(s.model().state.units[1].hexId == ownHex + 2);  // no order ran
        CHECK(s.model().state.units[1].stat9 == cwg2::rules_test::kRefreshReadyStat9);
    }
}

TEST_CASE("rejection follow-up: an attack refused by the Attack MP cost rung "
          "is handled WITHOUT hanging the AI half -- same rejection lane the unlimber-gate test above "
          "exercises, now for a melee attacker below the terrain's Attack cost [Wave 5 Task T]") {
    Harness h{kTerrFxTextHighAttackCost};  // Grass Attack==7 at formation 1 (kUnitTypeText's own citation)
    ScenarioSet set = makeBareMap();

    const int confedHex = 10 * 100 + 10;
    const auto neighborsOfConfed = hexNeighbors(10, 10);
    const int unionHex = neighborsOfConfed[0].first * 100 + neighborsOfConfed[0].second;  // adjacent

    std::vector<UnitRecord> units = {
        makeAiUnit(1001, /*side=*/0, confedHex, /*orgNodeId=*/100),  // index 0: the low-MP attacker
        makeAiUnit(2001, /*side=*/1, unionHex, /*orgNodeId=*/200),   // index 1: adjacent target
    };
    units[0].movePoints = 5;  // < Grass's own Attack==7 -- genuinely unaffordable
    set.roster = resolveTestRoster(units, {makeCorpsOrg(100, 0), makeCorpsOrg(200, 1)});
    set.placement = buildPlacement(set.roster.units);

    BattleModel m(set);
    m.playerSide = 1;
    m.state.aiControlled[0] = true;
    seedSupply(m.state);
    m.state.units[0].formation = 1;  // already deployed -- isolates the Attack-cost gate from the reform gate
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    dismissEnterModal(s, h.ctx);
    Deps deps(h.ctx.paths);
    AiTurnDriver driver = makeDriver(s, deps);

    AiPlan plan;
    AiOrder atk;
    atk.unitNum = 0;
    atk.action = AiAction::kAttack;
    atk.targetHex = unionHex;
    atk.groupIndex = 0;
    plan.orders = {atk};
    AiOrder term;
    term.action = AiAction::kTerminator;
    plan.orders.push_back(term);
    driver.setPlanForTest(plan);

    const BattleState before = s.model().state;
    // Wave 8 Task R: same isolated-first-tick shape as the unlimber-gate
    // test above.
    CHECK(driver.tick(h.ctx));
    CHECK_FALSE(s.turnModalOpen());
    // Spec review Issue 2, traced to ground: devAttackRangePtr()'s own
    // pre-filter (Wave 8 Task R) composes attackEligibilityFrom, whose
    // Attack-MP rung is computeAttackMpCostPreview -- so this
    // fixture's MP==5 < Attack==7 already excludes unionHex from the
    // attack-range set BEFORE devIssueAttack is ever called (verified: the
    // unlimber-gate test's own PRE-EXISTING comment above already documents
    // this same pre-filter-skip mechanism for its own rejection). devIssueAttack/
    // rejectHint() never run here -- there is no rejection-hint leak risk
    // for this test to guard against; Task R's own AI-controlled rejectHint
    // guarantee is verified separately, with a GENUINE devIssueAttack call
    // that bypasses this driver entirely (battle_screen_test.cpp's own
    // "Wave 8 Task R" test, its own citation on why it calls devIssueAttack
    // directly rather than through AiTurnDriver). What IS observable here:
    // str-664 fires unconditionally at dispatch, then this fixture's own
    // real move range (MP 5, Move==1 terrain) lets tryRelocate's ring-search
    // find somewhere legal to go, so str-663 (this driver's own issueMove()
    // wrapper) genuinely overwrites it -- the natural fallback-chain
    // outcome, not a masked rejection.
    CHECK(s.hud().messageText() == "Enemy Troops Moving");

    int ticks = 1;
    CHECK_NOTHROW(ticks += runFullHalfSimulatingHuman(driver, s, h.ctx));
    // Same "genuine no-hang" bound as the unlimber-gate test above -- the
    // driver's own fallback chain (tryAdjacentAttack/tryRelocate/devIssueDigIn)
    // resolves within one tick, never retries the same rejected order.
    CHECK(ticks < 20);
    assertStateInvariants(before, s.model().state);
    // The rejection left the attack itself unresolved -- proving the Attack
    // MP cost gate actually fired here (this fixture's own MP==5 < Attack==7
    // would otherwise let a full-cost attack succeed on every other axis:
    // adjacent, in supply, correct side).
    CHECK_FALSE(s.model().state.units[0].fired);
    CHECK(s.model().state.units[1].men == 100);
}

TEST_CASE("Wave 8 Task R: the AI driver's pre-filter skips a doomed reform-then-attack BEFORE "
          "ever issuing it -- distinguishable from presentation-suppression-alone because the "
          "reform itself is never committed (prepareAttackFormation's own MP/formation mutation, "
          "which resolveAttack does NOT roll back on a later Attack-MP-cost rejection, combat.cpp's "
          "own citation) -- pre-fix-fail on the formation assertion (dropping the pre-filter still "
          "leaves the presentation gate suppressing the modal/hint, but the attempted attack "
          "reforms the unit to formation 1 anyway before rejecting)") {
    Harness h{kTerrFxTextHighAttackCost};  // Grass Attack==7 at formation 1
    ScenarioSet set = makeBareMap();

    const int confedHex = 10 * 100 + 10;
    const auto neighborsOfConfed = hexNeighbors(10, 10);
    const int unionHex = neighborsOfConfed[0].first * 100 + neighborsOfConfed[0].second;  // adjacent

    std::vector<UnitRecord> units = {
        makeAiUnit(1001, /*side=*/0, confedHex, /*orgNodeId=*/100),  // index 0: the reform-then-attack case
        makeAiUnit(2001, /*side=*/1, unionHex, /*orgNodeId=*/200),   // index 1: adjacent target
    };
    // MP 5: affords the melee reform alone (kTerrFxText's own "Form"==3 at
    // formation 0) but NOT reform (3) plus the formation-1 Attack cost (7) --
    // 5-3=2 < 7. Unlike the test just above (which starts already deployed,
    // isolating the Attack-cost gate from the reform gate), this unit starts
    // LIMBERED/march (formation 0, UnitRecord's own default) so a real
    // devIssueAttack attempt would run prepareAttackFormation FIRST -- and
    // commit its reform (formation 0->1, mp 5->2) -- before the Attack-MP
    // rung rejects. The driver's own pre-filter (devAttackRangePtr()) uses
    // computeAttackFormationPreview/computeAttackMpCostPreview instead
    // (attackEligibilityFrom's own READ-ONLY preview pair, combat_eligibility.cpp), so it
    // predicts the SAME rejection WITHOUT that mutation and skips the
    // attempt outright.
    units[0].movePoints = 5;
    set.roster = resolveTestRoster(units, {makeCorpsOrg(100, 0), makeCorpsOrg(200, 1)});
    set.placement = buildPlacement(set.roster.units);

    BattleModel m(set);
    m.playerSide = 1;
    m.state.aiControlled[0] = true;
    seedSupply(m.state);
    REQUIRE(m.state.units[0].formation == 0);  // limbered/march -- the default, unset above
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    dismissEnterModal(s, h.ctx);
    Deps deps(h.ctx.paths);
    AiTurnDriver driver = makeDriver(s, deps);

    AiPlan plan;
    AiOrder atk;
    atk.unitNum = 0;
    atk.action = AiAction::kAttack;
    atk.targetHex = unionHex;
    atk.groupIndex = 0;
    plan.orders = {atk};
    AiOrder term;
    term.action = AiAction::kTerminator;
    plan.orders.push_back(term);
    driver.setPlanForTest(plan);

    const BattleState before = s.model().state;
    int ticks = 0;
    CHECK_NOTHROW(ticks = runFullHalfSimulatingHuman(driver, s, h.ctx));
    CHECK(ticks < 20);
    assertStateInvariants(before, s.model().state);
    CHECK_FALSE(s.model().state.units[0].fired);
    CHECK(s.model().state.units[1].men == 100);  // the attack never landed

    // THE TOOTH: the unit's formation is untouched -- proving the attack was
    // never ATTEMPTED at all (a real devIssueAttack attempt commits the
    // reform before the Attack-MP-cost gate rejects it, per this test's own
    // citation above; only skipping the attempt outright keeps formation at
    // its pre-attack value). Distinguishable from the presentation gate
    // alone: that gate only silences the modal/hint, it does not touch
    // resolveAttack's own reform mutation, so dropping JUST the pre-filter
    // (keeping the presentation gate) would still let formation flip to 1
    // here even though nothing is ever shown to the human.
    CHECK(s.model().state.units[0].formation == 0);
}

TEST_CASE("The briefing arms intelligence for precisely the next half", "[notice18]") {
    Harness h;
    auto model = makeCombatModel();
    bool expectNotice = true;
    bool expectHandover = false;
    model.intelligenceNoticePending = true;
    SECTION("AI opening after the briefing") {}
    SECTION("two computers") { model.state.aiControlled[1] = true; }
    SECTION("no briefing on direct entry") {
        model.intelligenceNoticePending = false;
        expectNotice = false;
    }
    SECTION("hotseat") {
        model.state.aiControlled = {false, false};
        expectNotice = false;
        expectHandover = true;
    }
    SECTION("human opening consumes the arm") {
        model.state.aiControlled = {false, true};
        expectNotice = false;
        expectHandover = true;
    }
    BattleScreen s(std::move(model));
    s.enter(h.ctx);
    CHECK_FALSE(s.model().intelligenceNoticePending);
    REQUIRE(s.turnModalOpen() == (expectNotice || expectHandover));
    if (expectNotice)
        CHECK(s.lastQueuedModalMessage() == "Enemy troop movements detected!\nPlease wait while we gather intelligence.");
    if (s.turnModalOpen()) pressEnter(s, h.ctx);
    CHECK_FALSE(s.turnModalOpen());
    s.devFinishEndTurn(h.ctx);
    CHECK(s.turnModalOpen() == !s.model().state.aiControlled[1]);
}

TEST_CASE("Menu Objectives arms a single intelligence notice on the coming AI half", "[notice18]") {
    Harness h;
    BattleScreen s(makeCombatModel(1));
    s.enter(h.ctx);
    dismissEnterModal(s, h.ctx);
    s.devOpenObjectivesReport(h.ctx);
    REQUIRE(s.model().intelligenceNoticePending);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));
    s.update(h.ctx, 0.0);
    s.devFinishEndTurn(h.ctx);
    REQUIRE(s.turnModalOpen());
    CHECK(s.lastQueuedModalMessage().starts_with("Enemy troop movements detected!"));
    s.update(h.ctx, 29.9);
    CHECK(s.turnModalOpen());
    s.update(h.ctx, 0.2);
    CHECK_FALSE(s.turnModalOpen());
    CHECK_FALSE(s.model().intelligenceNoticePending);
}

TEST_CASE("Wave 8 Task S: the message-bar AI status hint shows str-664 'Opponent Issuing "
          "Orders' per dispatch tick, str-663 'Enemy Troops Moving' when the driver actually "
          "executes a move order, and clears before the human's own half begins "
          "[RE ai_DrlProcessTurn 00475740:12 / input_ApplyMoveCommand 0044d4e0:14]") {
    Harness h;
    BattleScreen s(makeCombatModel());
    s.enter(h.ctx);
    dismissEnterModal(s, h.ctx);
    Deps deps(h.ctx.paths);
    AiTurnDriver driver = makeDriver(s, deps);

    CHECK(s.hud().messageText().empty());  // nothing set yet

    AiPlan plan;
    AiOrder rest;
    rest.unitNum = 0;
    rest.action = AiAction::kRest;  // dispatch-only -- never reaches devIssueMove
    AiOrder move;
    move.unitNum = 1;
    move.action = AiAction::kMoveToCombatLine;
    move.groupIndex = -1;            // skip the group lookup -- use targetHex directly
    move.targetHex = 5 * 100 + 10;   // empty hex, distinct from unit 1's own (506), no enemy there
    AiOrder term;
    term.action = AiAction::kTerminator;
    plan.orders = {rest, move, term};
    driver.setPlanForTest(plan);  // bypasses planHalf() entirely -- str-662 is never externally
                                   // observable via tick() anyway (ai_turn_driver.h's own
                                   // citation: it's superseded by str-664 within the SAME tick()
                                   // call that plans a fresh half), so this test doesn't try

    driver.tick(h.ctx);  // dispatches `rest`
    CHECK(s.hud().messageText() == "Opponent Issuing Orders");  // str-664, no move happened

    driver.tick(h.ctx);  // dispatches `move`
    CHECK(s.hud().messageText() == "Enemy Troops Moving");  // str-663 overwrote str-664 -- a move
                                                             // was actually ATTEMPTED via this
                                                             // driver's own issueMove() wrapper,
                                                             // regardless of whether it ultimately
                                                             // lands (ai_turn_driver.h's own
                                                             // "unconditional at entry" citation)

    CHECK_FALSE(driver.tick(h.ctx));  // dispatches the terminator -- the half ends
    // THE TOOTH: the human's own half must not inherit stale AI status text
    // (mutation: drop endHalf()'s own devSetAiStatusHint("") clear -> this fails).
    CHECK(s.hud().messageText().empty());
}

// --- Corpus: a real AI half on BULL1, both sides, without throwing ---------

TEST_CASE("corpus: an AI half runs on BULL1 for BOTH sides without throwing, state stays legal",
         "[corpus]") {
    const fs::path root = corpusDataRoot();
    // The exists() guard checks the CWG2DATA level, not just iso/ -- the
    // GameDataPaths construction below always reads at that level, so a
    // partial iso/ (present but no CWG2DATA/ subfolder) SKIPs cleanly here
    // instead of sailing past the guard and failing messily.
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());

    AppContext ctx;
    const GameDataPaths paths{root / "CWG2DATA"};
    ctx.paths = paths;
    BattleModel m(loadScenarioSet(paths, paths.scenarioDir() / "BULL1.NSC"));
    m.playerSide = 0;
    m.state.aiControlled = {true, true};  // drive both halves through the driver

    BattleScreen s(std::move(m));
    s.enter(ctx);

    const SpreadTable unitTypes = loadSpreadTable(paths.spreadDir() / "UNITTYPE.TXT");
    const SpreadTable weapons = loadSpreadTable(paths.spreadDir() / "WEAPON.TXT");
    const AiPrefs prefs = loadAiPrefs(paths);
    const int totalTurns = battleTurnCount(paths, s.model().set.info);
    const TileInfoTable tileInfo = loadTileInfo(paths.spreadDir() / "TILEINFO.TXT");
    const TerrFxTable terrFx = loadTerrFx(paths.spreadDir() / "TERRFX.TXT");
    const TransFxTable transFx = loadTransFx(paths.spreadDir() / "TRANSFX.TXT");
    StdRng chanceRng(99);
    const AiMapContext mapCtx{&s.model().set.map, &tileInfo, &terrFx, &transFx};
    AiTurnDriver driver(s, s.model().set.roster, unitTypes, weapons, prefs, totalTurns, chanceRng, mapCtx);

    // NOT combat_invariants.h's assertStateInvariants here: its own citation
    // flags it "not used across TurnController::endHalf, which may append
    // arrived reinforcements and so change units.size()" -- a full AI HALF
    // ends with exactly that call (devFinishEndTurn), so a legitimate
    // reinforcement arrival can grow units.size() between before/after. The
    // lighter, half-transition-tolerant sweep below checks what MUST hold
    // regardless: no unit ever disappears, every count stays legal, and
    // cumulative losses only grow.
    auto checkToleratesArrivals = [](const BattleState& before, const BattleState& after) {
        CHECK(after.units.size() >= before.units.size());  // [INV] a half only ever ADDS units (reinforcements)
        for (const auto& u : after.units) {
            CHECK(u.men >= 0);
            CHECK(u.men <= u.origMen);
            CHECK(u.supply >= 0);
        }
        CHECK(harness::ge2(after.losses.killed, before.losses.killed));
        CHECK(harness::ge2(after.losses.surrendered, before.losses.surrendered));
    };

    // Real planAiTurn on a real scenario -- genuine attack modals are
    // expected, so this drives the simulated-human loop, not plain
    // runFullHalf (which would hang the instant one opens).
    const BattleState beforeSide0 = s.model().state;
    CHECK_NOTHROW(runFullHalfSimulatingHuman(driver, s, ctx));  // side 0's half
    checkToleratesArrivals(beforeSide0, s.model().state);

    const BattleState beforeSide1 = s.model().state;
    CHECK_NOTHROW(runFullHalfSimulatingHuman(driver, s, ctx));  // side 1's half
    checkToleratesArrivals(beforeSide1, s.model().state);
}

// ---------------------------------------------------------------------
// Spec-review fix round, Wave 8 Task H Issue 1 (MAJOR): planHalf() called
// planAiTurn WITHOUT its own `mapCtx` argument, so it silently defaulted to
// `{}` (all null) in EVERY real battle -- the Wave 8 Task H scorers/
// gatherers/combinators (decision-values 6/8/10/0xb-else/0xc) degraded back
// to the old uniform Move-to-Combat-Line placeholder in production, despite
// being correct and unit-tested at the rules::ai_planner level. Fixed by
// threading BattleScreen's own real map/tileInfo/terrFx/transFx members into
// AiTurnDriver at construction (this file's own `Deps`/production call sites
// above) and building a real AiMapContext in planHalf() every call.
// ---------------------------------------------------------------------

TEST_CASE("production wiring: AiTurnDriver threads a REAL AiMapContext into "
          "planAiTurn through the driver path -- decision-value 0xc's own "
          "weak-enemy-objective arm (posture kMajorityLight) targets the "
          "real VP-bearing hex, something the null-mapCtx default CANNOT "
          "produce (it has no MapHex::list8 to read at all, so "
          "findWeakEnemyObjectiveHexes always comes back empty and the arm "
          "falls through to the nearest-enemy-UNIT fallback instead) "
          "[spec-review Issue 1 fix round]") {
    Harness h;
    ScenarioSet set = makeBareMap();
    const int unitHex = 5 * 100 + 5;    // 505
    const int enemyHex = 15 * 100 + 15;  // 1515 -- far from both the unit and the VP hex
    const int vpHex = 6 * 100 + 6;       // 606 -- near the unit, enemy-owned, VP-bearing, empty

    cwg2::rules_test::hexRef(set.map, vpHex).list8 = {0, 10};  // side 1's own VP value at this hex

    UnitRecord cav;
    cav.id = 1001;
    cav.side = 0;
    cav.hexId = unitHex;
    cav.arrivalTurn = 0;
    cav.movePoints = 5;
    cav.unitTypeId = 9003;  // Cavalry (class 5) -- triggers kMajorityLight -> decision-value 0xc
    cav.weaponId = 501;
    cav.orgNodeId = 100;
    cav.origMen = 100;
    cav.men = 100;
    cav.u7 = 82;
    cav.u8 = 85;
    std::vector<UnitRecord> units = {cav, makeAiUnit(2001, /*side=*/1, enemyHex, /*orgNodeId=*/200)};
    set.roster = resolveTestRoster(units, {makeCorpsOrg(100, 0), makeCorpsOrg(200, 1)});
    set.placement = buildPlacement(set.roster.units);

    BattleModel m(set);
    m.playerSide = 1;
    m.state.aiControlled[0] = true;
    seedSupply(m.state);
    // The VP hex is unowned: findWeakEnemyObjectiveHexes takes any hex not owned by the mover's side.

    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    Deps deps(h.ctx.paths);
    deps.prefs.attackThreshold = -1e9f;  // force globalStrategy=0 (Attack) -- Defend(1) would force-Rest unconditionally
    // totalTurns=1 makes THIS half's own turn (BattleState::turn starts at 1)
    // the scenario's last turn, so emitForGroup's own Rest-forcing override
    // takes its deterministic "skip the roll" branch (Attack + last turn)
    // instead of the hardcoded 20%-chance one -- no RNG dependency for
    // whether decision-value 0xc is even reached.
    AiTurnDriver driver = makeDriver(s, deps, /*totalTurns=*/1);

    CHECK_NOTHROW(runFullHalfSimulatingHuman(driver, s, h.ctx));

    REQUIRE(driver.previousPlanForTest(0).has_value());
    const AiPlan& plan = *driver.previousPlanForTest(0);
    const auto it = std::find_if(plan.orders.begin(), plan.orders.end(),
                                 [](const AiOrder& o) { return o.unitNum == 0; });
    REQUIRE(it != plan.orders.end());
    // THE TOOTH: with a real AiMapContext, case 0xc's own >=1 branch finds
    // vpHex (the only weak-enemy-objective candidate) and queues a REAL
    // scored Attack there. VERIFIED pre-fix-fail by temporarily reverting
    // planHalf()'s own mapCtx argument back to the omitted-default call
    // shape: vpAt then reads 0 for every hex (no ScenarioMap to resolve
    // list8 from), the gather comes back empty, and the arm falls all the
    // way through case 0xc's own nested structure to its DEEPEST fallback --
    // stat9 defaults to 0 on this fixture's cavalry unit, so the closing
    // clamp (FUN_0043bb30) forces order=8/Defend regardless of the strategy
    // candidate; computeObjectiveHex's own Defend branch finds no
    // side-0-owned hex (this fixture seeds none) and falls back to the
    // unit's OWN current hex (505); the enemy at 1515 then sits well outside
    // radius 10 of THAT centerHex, so even nearestUnusedEnemyTarget's own
    // fallback finds no candidate -- landing on `AiAction::kAttackNearbyTarget`
    // targeting hex 505 (the FUN_00435c80 stand-in, ai_planner.cpp's own
    // citation), not 606. Either way the mutated result is NOT
    // `(kAttack, vpHex)` -- confirmed by actually reverting and re-running.
    CHECK(it->action == AiAction::kAttack);
    CHECK(it->targetHex == vpHex);
}

TEST_CASE("#267: the driver's move fallbacks break distance ties toward a second hex, then by the lowest hex "
          "id, whatever the range's insertion order or bucket count",
          "[stage54]") {
    // PRep2 turn 1 (Stage 51's trace): unit 19 at 5758 relocates one hex; 5858, 5857, 5757 and 5657 tie.
    const std::vector<int> tied = {5858, 5857, 5757, 5657};
    const std::vector<int> farther = {5956, 6058, 5556};  // three out
    for (const bool reversed : {false, true}) {
        for (const size_t buckets : {size_t(1), size_t(7), size_t(64), size_t(1024)}) {
            std::unordered_map<int, int> range;
            range.rehash(buckets);
            std::vector<int> all = tied;
            all.insert(all.end(), farther.begin(), farther.end());
            all.push_back(5758);  // the unit's own hex
            if (reversed) std::reverse(all.begin(), all.end());
            for (const int h : all) range[h] = 3;
            // tryRelocate: 1 or 2 hexes from the unit's own hex, ties toward the attack's target.
            // Toward 6256 (the trace's target) 5858 and 5857 are both 4 away: the lower id, 5857.
            CHECK(nearestHexInRange(range, 5758, 1, 2, 6256) == std::optional<int>(5857));
            CHECK(nearestHexInRange(range, 5758, 1, 2, 5258) == std::optional<int>(5657));  // 4; the others 5, 6
            CHECK(nearestHexInRange(range, 5758, 1, 2, 5755) == std::optional<int>(5757));  // 2; the others 3, 4
            // closestReachableHexToward: nearest the target at any distance; the own hex wins outright.
            CHECK(nearestHexInRange(range, 5758, 0, INT_MAX, 5758) == std::optional<int>(5758));
        }
    }
    // closestReachableHexToward's tie goes to the hex nearest the unit's own: 5757 and 5556 are both 2 from
    // 5755, but 5757 is 1 from the unit at 5758 and 5556 is 3 (the lower id would pick 5556).
    CHECK(nearestHexInRange({{5556, 1}, {5757, 1}}, 5755, 0, INT_MAX, 5758) == std::optional<int>(5757));
    CHECK(nearestHexInRange({{5757, 1}, {5556, 1}}, 5755, 0, INT_MAX, 5758) == std::optional<int>(5757));
    // Out-of-band and empty ranges give nothing: the unit's own hex, or a hex three out, is no relocation.
    CHECK_FALSE(nearestHexInRange({{5758, 0}}, 5758, 1, 2, 6256));
    REQUIRE(hexDistance(5758, 6058) == 3);
    CHECK_FALSE(nearestHexInRange({{5758, 0}, {6058, 0}}, 5758, 1, 2, 6256));
    CHECK(nearestHexInRange({{6058, 0}}, 5758, 0, INT_MAX, 5758) == std::optional<int>(6058));
    CHECK_FALSE(nearestHexInRange({}, 5758, 0, INT_MAX, 5758));
}

TEST_CASE("#116 / #302: a routed unit's computer order becomes its Rally (475c36 / 436274 -> order 0x47), "
          "which an empty pool refuses silently, so the unit is only selected; the same orders act for a unit "
          "that is not routed",
          "[stage54][stage57]") {
    struct Snap {
        int hexId, mp, supply, formation, men, enemyMen;
        bool dugIn, fired;
        bool operator==(const Snap&) const = default;
    };
    const auto snap = [](const BattleState& st) {
        const BattleUnit& u = st.units[0];
        return Snap{u.hexId, u.mp, u.supply, u.formation, u.men, st.units[2].men, u.dugIn, u.fired};
    };
    for (const int action : {AiAction::kAttack, AiAction::kDigIn, AiAction::kRest, AiAction::kMoveToScoredHex}) {
        for (const bool routed : {false, true}) {
            CAPTURE(action, routed);
            Harness h;
            BattleModel combat = makeCombatModel();
            combat.state.units[0].outcomeCode = routed ? kOutcomeRouted : 0;
            combat.state.moralePool = {0, 0};  // 00417d20: the Rally's cost is above the pool ("too low")
            BattleScreen s(std::move(combat));
            s.enter(h.ctx);
            dismissEnterModal(s, h.ctx);
            BattleScreenTestApi::modelForTest(s).selectedUnit = 1;  // so the order's own selection shows
            Deps deps(h.ctx.paths);
            AiTurnDriver driver = makeDriver(s, deps);
            AiPlan plan;
            AiOrder order;
            order.unitNum = 0;
            order.action = action;
            // The attack goes at the adjacent Union unit; the move at a hex two out, inside one half's MP.
            order.targetHex = action == AiAction::kAttack ? s.model().state.units[2].hexId : 5 * 100 + 3;
            order.groupIndex = 0;
            AiOrder term;
            term.action = AiAction::kTerminator;
            plan.orders = {order, term};
            driver.setPlanForTest(plan);
            const Snap before = snap(s.model().state);
            REQUIRE(driver.tick(h.ctx));  // the order, not yet the terminator
            CHECK(s.model().selectedUnit == std::optional<int>(0));
            if (routed) {
                CHECK(snap(s.model().state) == before);
                CHECK_FALSE(s.turnModalOpen());
            } else if (action != AiAction::kRest) {  // this board's Rest is refused anyway (nothing to draw on)
                CHECK_FALSE(snap(s.model().state) == before);  // the fixture's order does act
            }
        }
    }
}


namespace {

// TERRFX.TXT for the AI Dig In chain: Grass, class 1, with Dig In? per formation and one Move cost for both.
std::string digInTerrFx(int digInFormation0, int digInFormation1, int move = 1) {
    std::string text =
        " ID\tName\tClass\tFormation\tDescription\tContig?\tMove\tForm\tAttack\tFlee\tDig In?\tRest\t"
        "Prepared\tNatural\tO-Move \tH-Move\tMorale\tO-Form\tH-Form\tO-digin\tH-digin\tO-Rest\tH-Rest\t"
        "O-Attack\tH-Attack\tO-Defend\tH-Defend\tName\tDescription\r\n";
    for (const int formation : {0, 1}) {
        text += "1\tGrass\t1\t" + std::to_string(formation) + "\tTest\t0\t" + std::to_string(move) + "\t3\t0\t3\t" +
                std::to_string(formation == 0 ? digInFormation0 : digInFormation1) +
                "\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tTest\r\n";
    }
    return text;
}

// Runs one AI order for Confederate unit 0 (formation 0, 5 MP) through a fresh driver, and stops there: the
// half's end would rest an unmoved unit anyway (004c00b0).
struct DigInChainRun {
    Harness h;
    BattleScreen s;
    explicit DigInChainRun(const std::string& terrFx, bool dugIn = false)
        : h(terrFx), s(makeCombatModel()) {
        s.enter(h.ctx);
        dismissEnterModal(s, h.ctx);
        BattleScreenTestApi::modelForTest(s).state.units[0].dugIn = dugIn;
        REQUIRE(s.model().state.units[0].formation == 0);
    }
    const BattleUnit& unit() { return s.model().state.units[0]; }
    void run(const AiOrder& order) {
        Deps deps(h.ctx.paths);
        AiTurnDriver driver = makeDriver(s, deps);
        AiPlan plan;
        AiOrder term;
        term.action = AiAction::kTerminator;
        plan.orders = {order, term};
        driver.setPlanForTest(plan);
        driver.tick(h.ctx);
    }
    void runDigIn() {
        AiOrder digIn;
        digIn.unitNum = 0;
        digIn.action = AiAction::kDigIn;
        run(digIn);
    }
};

}  // namespace

TEST_CASE("#303 computer Rest, Dig In and its Rest fallback spend only affordable supply", "[ai][ai303]") {
    // Empty unit of strength 77. Quarter costs 96, Half 192 and Full 385.
    struct Case { int pool, granted, left; };
    for (const auto [pool, granted, left] : {Case{0, 0, 0}, Case{95, 0, 95}, Case{96, 2, 0},
                                            Case{191, 2, 95}, Case{192, 4, 0}, Case{384, 4, 192},
                                            Case{385, 8, 0}, Case{1000, 8, 615}}) {
        for (const bool digIn : {false, true}) {
            for (const bool allowed : {false, true}) {
                if (!digIn && !allowed) continue;
                CAPTURE(pool, digIn, allowed);
                DigInChainRun r(digInTerrFx(allowed, allowed));
                auto& state = BattleScreenTestApi::modelForTest(r.s).state;
                state.units[0].supply = 0;
                state.supplyPool = {pool, 900};
                AiOrder order;
                order.unitNum = 0;
                order.action = digIn ? AiAction::kDigIn : AiAction::kRest;
                r.run(order);
                CHECK_FALSE(r.s.resupplyModalOpen());
                CHECK(r.unit().mp == 0);
                CHECK(r.unit().dugIn == (digIn && allowed));
                CHECK(r.unit().supply == granted);
                CHECK(state.supplyPool == std::array<int, 2>{left, 900});
            }
        }
    }
}

TEST_CASE("#326: only a visible successful computer Dig In pauses", "[ai]") {
    for (const bool allowed : {false, true}) {
        for (const bool spotted : {false, true}) {
            CAPTURE(allowed, spotted);
            DigInChainRun r(digInTerrFx(allowed, 1));
            BattleState& state = BattleScreenTestApi::modelForTest(r.s).state;
            state.fogOfWar = true;
            state.units[0].spotted = spotted;
            REQUIRE(state.unitVisible(0) == spotted);
            std::vector<double> holds;
            r.h.ctx.holdAudio = [&](double seconds) {
                CHECK(r.unit().dugIn);
                holds.push_back(seconds);
            };
            r.runDigIn();
            CHECK(r.unit().dugIn == allowed);
            CHECK(holds == (allowed && spotted ? std::vector<double>{0.300} : std::vector<double>{}));
        }
    }
}

TEST_CASE("an AI Dig In order the terrain refuses changes formation when the other formation may dig in "
          "[RE 00476e60 case 4, 476fe8..4770f1]", "[stage54][ai]") {
    DigInChainRun r(digInTerrFx(/*formation 0*/ 0, /*formation 1*/ 1));
    r.runDigIn();
    CHECK(r.unit().formation == 1);
    CHECK_FALSE(r.unit().dugIn);
}

TEST_CASE("an AI Dig In order neither formation may carry out rests at Full instead "
          "[RE 00476e60 case 4, 4770fc]", "[stage54][ai]") {
    DigInChainRun r(digInTerrFx(0, 0));
    BattleState& state = BattleScreenTestApi::modelForTest(r.s).state;
    state.units[0].supply = 3;
    state.supplyPool[0] = 1000;
    r.runDigIn();
    CHECK(r.unit().formation == 0);
    CHECK_FALSE(r.unit().dugIn);
    CHECK(r.unit().mp == 0);
    CHECK(r.unit().supply == 8);  // Full Supply, the 0x411 tier
}

TEST_CASE("an AI Dig In order for a dug-in unit rests, without trying the formation change "
          "[RE 00475b00 case 4]", "[stage54][ai]") {
    DigInChainRun r(digInTerrFx(0, 1), /*dugIn=*/true);
    r.runDigIn();
    CHECK(r.unit().formation == 0);
    CHECK(r.unit().dugIn);
    CHECK(r.unit().mp == 0);
}

TEST_CASE("the AI's Dig In fallback after a failed move runs the same chain "
          "[RE 00476e60 477574]", "[stage54][ai]") {
    // Move costs more than the unit has, so neither the move nor a step toward the target can go.
    DigInChainRun r(digInTerrFx(0, 1, /*move=*/99));
    AiOrder atk;
    atk.unitNum = 0;
    atk.action = AiAction::kAttack;
    atk.targetHex = 19 * 100 + 19;  // empty: the move branch
    r.run(atk);
    CHECK(r.unit().formation == 1);
    CHECK_FALSE(r.unit().dugIn);
    // The refused move went through rejectHint, which stays silent on the computer's half.
    CHECK(r.s.hud().messageText() == "Enemy Troops Moving");
}

TEST_CASE("the move tail's Dig In order for a dug-in unit rests: the queued action-4 order passes through "
          "the executor [RE 00475740, 00475b00 case 4, 477574]", "[stage54][ai]") {
    DigInChainRun r(digInTerrFx(0, 1, /*move=*/99), /*dugIn=*/true);
    AiOrder atk;
    atk.unitNum = 0;
    atk.action = AiAction::kAttack;
    atk.targetHex = 19 * 100 + 19;
    r.run(atk);
    CHECK(r.unit().formation == 0);
    CHECK(r.unit().dugIn);
    CHECK(r.unit().mp == 0);
}

namespace {

// UNITTYPE.TXT with an MP column (the Rally's full-MP test, 00417d20) of 5 for every type; same rows and
// classes as kUnitTypeText. With the default TERRFX a unit with 5 MP can still step (0044a670: selectable).
const std::string kUnitTypeTextMp5 =
    "ID\tGfx id#\tclass\tMP\tStack\t3Sizes?\tDescription\tForm Change\r\n"
    "9001\t1\t1\t5\t0\t0\tInfantry\t1\r\n"
    "9002\t1\t7\t5\t0\t0\tArtillery\t1\r\n"
    "9003\t1\t5\t5\t0\t0\tCavalry\t1\r\n"
    "9004\t1\t11\t5\t0\t0\tShip\t0\r\n"
    "9005\t1\t12\t5\t0\t0\tShip\t0\r\n";

// kTerrFxText with Move and Form 9 on Grass: a 5-MP unit buys no step, no Form and (Attack 0) no Attack, so
// 0044a670 says it can do nothing.
std::string costlyTerrFx() {
    std::string text = kTerrFxText;
    for (size_t at = 0; (at = text.find("\tTest\t0\t1\t3\t0\t", at)) != std::string::npos;)
        text.replace(at, 17, "\tTest\t0\t9\t9\t0\t");
    return text;
}

// One computer half on makeCombatModel's board, the Union unit moved away from the Confederates, the computer
// playing `aiSide`. `unit` is routed with full MP (5) and morale `stat9` (99 rallies on roll 1, 1 fails all five
// rolls).
struct RallyRun {
    Harness h;
    BattleScreen s;
    RecordingScreenManager rec;
    std::optional<AiTurnDriver> driver;
    std::unique_ptr<Deps> deps;
    int unit;
    RallyRun(int aiSide, int unitIdx, int stat9, std::array<int, 2> pools,
             const std::string& terrFx = kTerrFxText)
        : h(terrFx), s(makeCombatModel(aiSide)), unit(unitIdx) {
        writeTextFile(h.dir / "SPREAD" / "UNITTYPE.TXT", kUnitTypeTextMp5);
        s.enter(h.ctx);
        dismissEnterModal(s, h.ctx);
        h.ctx.screens = &rec;
        BattleModel& m = BattleScreenTestApi::modelForTest(s);
        m.state.currentSide = aiSide;
        m.state.moralePool = pools;
        m.state.moveUnit(2, 15 * 100 + 15);  // the Union unit away: no enemy next to either side's rallier
        BattleUnit& u = m.state.units[size_t(unitIdx)];
        u.outcomeCode = kOutcomeRouted;
        // The select refreshes stat9 (#103, refreshUnitMorale) from these four: set them all.
        u.stat7 = u.stat8 = u.stat10 = u.stat11 = u.stat9 = stat9;
        u.mp = 5;
        m.selectedUnit = unitIdx == 1 ? 0 : 1;  // another unit, so the order's own selection shows
        deps = std::make_unique<Deps>(h.ctx.paths);
        driver.emplace(makeDriver(s, *deps));
    }
    BattleState& state() { return BattleScreenTestApi::modelForTest(s).state; }
    const BattleUnit& u() const { return s.model().state.units[size_t(unit)]; }
    void plan(std::vector<int> actions) {
        AiPlan p;
        for (const int action : actions) {
            AiOrder o;
            o.unitNum = unit;
            o.action = action;
            o.targetHex = s.model().state.units[unit == 2 ? 0 : 2].hexId;  // an enemy
            o.groupIndex = -1;
            p.orders.push_back(o);
        }
        AiOrder term;
        term.action = AiAction::kTerminator;
        p.orders.push_back(term);
        driver->setPlanForTest(p);
    }
    void tick() { REQUIRE(driver->tick(h.ctx)); }  // an order, never the terminator
};

}  // namespace

TEST_CASE("#317: an unrouted unit that cannot act skips ordinary orders before selection", "[ai]") {
    for (const int action : {AiAction::kDigIn, AiAction::kRest, AiAction::kMoveAdjacent,
                             AiAction::kAttack, AiAction::kAttackVariant, AiAction::kMoveToCombatLine}) {
        CAPTURE(action);
        RallyRun r(0, 0, 99, {1000, 0}, costlyTerrFx());
        r.state().units[0].outcomeCode = 0;
        REQUIRE_FALSE(r.s.aiUnitSelectable(0));
        r.plan({action});
        r.tick();
        CHECK(r.s.model().selectedUnit == std::optional<int>(1));
        CHECK(r.u().mp == 5);
        CHECK_FALSE(r.u().dugIn);
        CHECK(r.u().formation == 0);
    }
}

TEST_CASE("#318: only visible computer rallies center the map and play the success cue", "[ai]") {
    for (const bool spotted : {false, true}) {
        CAPTURE(spotted);
        RallyRun r(1, 2, 99, {0, 400});
        r.state().fogOfWar = true;
        r.state().units[2].spotted = spotted;
        const int before = r.s.camera()->scrollRow();
        const int centered = 15 - r.s.camera()->spanY() / 2;
        REQUIRE(before != centered);
        r.plan({AiAction::kDigIn});
        r.tick();
        REQUIRE(r.u().outcomeCode == 0);
        CHECK(r.s.camera()->scrollRow() == (spotted ? centered : before));
        CHECK(BattleScreenTestApi::devRowPlayCount(r.s, 5) == int(spotted));
        CHECK(BattleScreenTestApi::devRowPlayCount(r.s, 6) == 0);
        CHECK(BattleScreenTestApi::devRowPlayCount(r.s, 7) == 0);
    }
}

TEST_CASE("#318: both naval classes use the ship Rally sound", "[ai]") {
    for (const int type : {3, 4}) {
        CAPTURE(type);
        RallyRun r(0, 0, 99, {400, 0});
        r.state().units[0].unitTypeIdx = type;
        r.plan({AiAction::kAttackNearbyTarget});
        r.tick();
        REQUIRE(r.u().outcomeCode == 0);
        CHECK(BattleScreenTestApi::devRowPlayCount(r.s, 7) == 1);
        CHECK(BattleScreenTestApi::devRowPlayCount(r.s, 6) == 0);
    }
}

TEST_CASE("#302: a selectable routed unit's computer order rallies it: select, 'Y' on Yes, no window "
          "[RE 475c36, 47727c, 00417d20, 00463b40, 00477660 case 0x70]",
          "[stage57]") {
    RallyRun r(/*aiSide=*/0, /*unit=*/0, /*stat9=*/99, {1000, 0});
    REQUIRE(r.s.aiUnitSelectable(0));
    r.plan({AiAction::kDigIn});
    r.tick();
    CHECK(r.s.model().selectedUnit == std::optional<int>(0));
    CHECK(r.u().outcomeCode == 0);  // 'Y'
    CHECK(r.u().mp == 0);
    CHECK(r.s.model().state.moralePool[0] == 1000 - 10);  // 100 men * roll 1 / -10
    CHECK(r.s.model().state.moralePool[1] == 0);
    CHECK_FALSE(r.s.turnModalOpen());
    CHECK_FALSE(r.rec.noticeShown);  // 0044c850's result notice is audience 0: not on the computer's half
}

TEST_CASE("#302: the gate split -- an unselectable routed unit rallies only on the orders ai_DrlRedirectOrder "
          "rewrites (6/9/0xa, and 3 for classes 2-6/0xb/0xc); every other order becomes action 1, no select "
          "[RE 475b6f..475bce, 436274, 475bf2, 475c10]",
          "[stage57]") {
    struct Case {
        int action;
        int unitTypeIdx;  // 0 infantry (class 1), 2 cavalry (class 5)
        bool rallies;
    };
    for (const Case c : {Case{AiAction::kNoop, 0, false}, Case{AiAction::kMoveToCombatLine, 0, false},
                         Case{AiAction::kAttack, 0, false}, Case{AiAction::kDigIn, 0, false},
                         Case{AiAction::kRest, 0, false}, Case{AiAction::kAttackVariant, 0, false},
                         Case{AiAction::kMoveAdjacent, 0, false}, Case{AiAction::kDigIn, 2, false},
                         Case{AiAction::kAttackNearbyTarget, 0, true}, Case{AiAction::kMoveToScoredHex, 0, true},
                         Case{AiAction::kAttackAtScoredHex, 0, true}, Case{AiAction::kAttack, 2, true}}) {
        CAPTURE(c.action, c.unitTypeIdx);
        RallyRun r(/*aiSide=*/0, /*unit=*/0, /*stat9=*/99, {1000, 0}, costlyTerrFx());
        r.state().units[0].unitTypeIdx = c.unitTypeIdx;
        REQUIRE_FALSE(r.s.aiUnitSelectable(0));
        r.plan({c.action});
        r.tick();
        if (c.rallies) {
            CHECK(r.s.model().selectedUnit == std::optional<int>(0));
            CHECK(r.u().outcomeCode == 0);
            CHECK(r.u().mp == 0);
            CHECK(r.s.model().state.moralePool[0] == 1000 - 10);
        } else {
            CHECK(r.s.model().selectedUnit == std::optional<int>(1));  // action 1: not even selected
            CHECK(r.u().outcomeCode == kOutcomeRouted);
            CHECK(r.u().mp == 5);
            CHECK(r.s.model().state.moralePool[0] == 1000);
        }
        CHECK_FALSE(r.s.turnModalOpen());
    }
}

TEST_CASE("#302 DEVIATION: the computer answers 0x70 against its own side's pool, not the Confederate one "
          "[RE 477799..4777cd; deviations.md row 33]",
          "[stage57]") {
    // The Union computer (side 1) rallies its routed unit 2: 100 men, roll 1, the question asks 10.
    SECTION("own pool 400 >> 2 = 100 > 10: Yes, though the Confederates have none") {
        RallyRun r(/*aiSide=*/1, /*unit=*/2, /*stat9=*/99, {0, 400});
        r.plan({AiAction::kDigIn});
        r.tick();
        CHECK(r.u().outcomeCode == 0);
        CHECK(r.s.model().state.moralePool[1] == 400 - 10);
        CHECK(r.s.model().state.moralePool[0] == 0);
    }
    SECTION("own pool 40 >> 2 = 10, not > 10: No, though the Confederates have 400; nothing changes") {
        RallyRun r(/*aiSide=*/1, /*unit=*/2, /*stat9=*/99, {400, 40});
        r.plan({AiAction::kDigIn});
        r.tick();
        CHECK(r.s.model().selectedUnit == std::optional<int>(2));
        CHECK(r.u().outcomeCode == kOutcomeRouted);
        CHECK(r.u().mp == 5);  // 463de2: no command
        CHECK(r.s.model().state.moralePool[0] == 400);
        CHECK(r.s.model().state.moralePool[1] == 40);
        CHECK_FALSE(r.rec.noticeShown);
    }
}

TEST_CASE("#302: the computer compares the rounded cost the question names (00475250 at 463d43 / 463c66), not "
          "the truncated 00463aa0 estimate",
          "[stage57]") {
    // 105 men, roll 1: the estimate is 10, the question asks round(10.5) = 11. Pool 44: 11 > 11 is No.
    for (const int pool : {44, 48}) {
        CAPTURE(pool);
        RallyRun r(/*aiSide=*/0, /*unit=*/0, /*stat9=*/99, {pool, 0});
        r.state().units[0].men = 105;
        r.plan({AiAction::kDigIn});
        r.tick();
        CHECK(r.u().outcomeCode == (pool == 48 ? 0 : kOutcomeRouted));
        CHECK(r.s.model().state.moralePool[0] == (pool == 48 ? pool - 10 : pool));  // 105 * 1 / -10
    }
    // Failure: 15 men ask round(15 * 5.0 * 0.1) = 8 against an estimate of 7. Pool 32: 8 > 8 is No.
    for (const int pool : {32, 36}) {
        CAPTURE(pool);
        RallyRun r(/*aiSide=*/0, /*unit=*/0, /*stat9=*/1, {pool, 0});
        r.state().units[0].men = 15;
        r.plan({AiAction::kDigIn});
        r.tick();
        CHECK(r.u().mp == (pool == 36 ? 0 : 5));
        CHECK(r.s.model().state.moralePool[0] == (pool == 36 ? pool - 7 : pool));  // 15 * 5 / -10
    }
}

TEST_CASE("#302: a failed computer Rally answered Yes commits 'B' (MP ends, the pool pays 5 rolls, +20 history, "
          "still routed); then its later orders that half do nothing ('already tried')",
          "[stage57]") {
    // 100 men failing all five rolls: the question asks 50. Pool 204 >> 2 = 51 > 50: Yes.
    RallyRun r(/*aiSide=*/0, /*unit=*/0, /*stat9=*/1, {204, 0});
    const int history = r.u().historyStat;
    r.plan({AiAction::kDigIn, AiAction::kDigIn, AiAction::kAttackNearbyTarget});
    r.tick();
    CHECK(r.u().outcomeCode == kOutcomeRouted);
    CHECK(r.u().mp == 0);
    CHECK(r.s.model().state.moralePool[0] == 204 - 50);  // 100 * 5 / -10
    CHECK(r.u().historyStat == history + 20);             // 5 * 4
    CHECK_FALSE(r.rec.noticeShown);

    // The executor path: 0 MP fails 0044a670, so action 1 -- not selected, nothing changes.
    BattleScreenTestApi::modelForTest(r.s).selectedUnit = 1;
    const BattleUnit afterFail = r.u();
    r.tick();
    CHECK(r.s.model().selectedUnit == std::optional<int>(1));
    CHECK(r.u() == afterFail);
    CHECK(r.s.model().state.moralePool[0] == 154);

    // The redirect path: selected and rallied, and 00417d20's MP test answers 0x66 "already tried" silently.
    // The select itself refreshes stat9 (#103); nothing else changes.
    r.tick();
    CHECK(r.s.model().selectedUnit == std::optional<int>(0));
    BattleUnit expected = afterFail;
    expected.stat9 = r.u().stat9;
    CHECK(r.u() == expected);
    CHECK(r.s.model().state.moralePool[0] == 154);
    CHECK_FALSE(r.s.turnModalOpen());
    CHECK_FALSE(r.rec.noticeShown);
}

TEST_CASE("#302: a failed computer Rally answered No changes nothing (pool 200 >> 2 = 50, not > 50)", "[stage57]") {
    RallyRun r(/*aiSide=*/0, /*unit=*/0, /*stat9=*/1, {200, 0});
    r.plan({AiAction::kDigIn});
    r.tick();
    CHECK(r.u().outcomeCode == kOutcomeRouted);
    CHECK(r.u().mp == 5);
    CHECK(r.s.model().state.moralePool[0] == 200);
}

TEST_CASE("#302: an order naming the other side's routed unit does nothing, even on the redirect path "
          "[RE 00476e60 prologue]",
          "[stage57]") {
    // The Confederate computer's half; the routed unit is the Union's.
    RallyRun r(/*aiSide=*/0, /*unit=*/2, /*stat9=*/99, {1000, 1000});
    r.plan({AiAction::kAttackNearbyTarget});
    r.tick();
    CHECK(r.s.model().selectedUnit == std::optional<int>(1));
    CHECK(r.u().outcomeCode == kOutcomeRouted);
    CHECK(r.s.model().state.moralePool[1] == 1000);
}

TEST_CASE("#302: redirectsBeforeSelectable over every action and class -- 6/7/9/0xa always, 3 only for classes "
          "2/3/4/5/6/0xb/0xc [RE 475b6f..475bce]",
          "[stage57]") {
    const std::vector<int> redirectClasses = {2, 3, 4, 5, 6, 0xb, 0xc};
    for (int action = 0; action <= 0x4c; ++action) {
        for (int unitClass = -1; unitClass <= 0x10; ++unitClass) {
            CAPTURE(action, unitClass);
            const bool expected =
                action == 6 || action == 7 || action == 9 || action == 0xa ||
                (action == 3 && std::find(redirectClasses.begin(), redirectClasses.end(), unitClass) !=
                                    redirectClasses.end());
            CHECK(redirectsBeforeSelectable(action, unitClass) == expected);
        }
    }
}
