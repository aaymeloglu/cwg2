// rules/ai_planner.h: the DRL AI planner port (re/notes/ai.md "Planner
// decisions", Stage 7 Task 13). Determinism/legality invariants, per-ported-
// rule tests citing ai.md, and the mutation teeth Task 13's brief calls out
// by name: the strategy 0=Attack/1=Defend polarity (via the Rest-gate), one
// posture predicate's strict >0.5 threshold, and the emission table's
// arm-9->action-0xa mapping.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <vector>

#include "corpus_util.h"
#include "gamedata/aiprefs.h"
#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/roster.h"
#include "rules/ai_planner.h"
#include "rules/battle_state.h"
#include "rules/combat.h"    // hexDistance
#include "rules/fire_estimate.h"
#include "rules/movement.h"  // hexNeighbors
#include "rules/rng.h"
#include "rules_test_util.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::rules_test::kBeginner;
using cwg2::rules_test::makeUnit;
using cwg2::test::corpusDataRoot;

namespace {

// Class legend per combat.md/ai.md: 1=Infantry, 2=Engineer, 3=Specialist,
// 4=HQ, 5=Cavalry, 6=Scout, 7=Artillery, 0xb=Frigate, 0xc=Gunboat.
SpreadTable makeUnitTypes() {
    SpreadTable t;
    t.header = {"ID", "MP", "class"};
    t.rows = {
        {"9001", "5", "1"},   // Infantry
        {"9002", "5", "2"},   // Engineer
        {"9003", "5", "3"},   // Specialist
        {"9004", "5", "4"},   // HQ
        {"9005", "5", "5"},   // Cavalry
        {"9006", "5", "6"},   // Scout
        {"9007", "5", "7"},   // Artillery
        {"9011", "5", "11"},  // Frigate (0xb)
        {"9012", "5", "12"},  // Gunboat (0xc)
    };
    return t;
}

// Weapon 501 melee (Range 0), 502 short (Range 1), 505 long (Range 5).
SpreadTable makeWeapons() {
    SpreadTable t;
    t.header = {"ID", "Range", "Power"};
    t.rows = {{"501", "0", "50"}, {"502", "1", "50"}, {"505", "5", "200"}};
    return t;
}

// One UnitRecord with a resolvable unit type / weapon / org-node.
// `corpsGroupKey` becomes the ORG's own corpsOrgId (this port's own
// APPROXIMATED group-formation clustering key, ai_planner.cpp's own
// citation) -- two units sharing the same value cluster into one group.
// `stat9` (BattleUnit::stat9, .UDT col 9 -- the closing clamp's own average
// input, ai_planner.cpp's applyClosingClamp citation) defaults to 0: the
// underlying `makeUnit` builder leaves UnitRecord::raw empty, and
// battle_state.cpp's rawIntAt degrades that to 0 the same way it always
// has, so every fixture that doesn't override it keeps clamping to Defend
// exactly as before this parameter existed.
UnitRecord makeAiUnit(int id, int side, int hexId, int unitTypeId, int weaponId, int orgNodeId,
                      int men = 50, int origMen = 50, int stat9 = 0) {
    UnitRecord u = makeUnit(id, side, hexId, /*arrivalTurn=*/0, unitTypeId, /*movePoints=*/5, men, origMen);
    u.weaponId = weaponId;
    u.orgNodeId = orgNodeId;
    std::vector<std::string> raw(35, "0");
    raw[9] = std::to_string(stat9);
    u.raw = std::move(raw);
    return u;
}

OrgRecord makeOrg(int id, int corpsGroupKey) {
    OrgRecord o;
    o.id = id;
    o.corpsOrgId = corpsGroupKey;
    return o;
}

// Full three-tier ancestor chain, for exercising the LIVE
// brigade-primary/division-fallback key path directly (fix round).
OrgRecord makeOrgFull(int id, int brigadeOrgId, int divisionOrgId, int corpsOrgId) {
    OrgRecord o;
    o.id = id;
    o.brigadeOrgId = brigadeOrgId;
    o.divisionOrgId = divisionOrgId;
    o.corpsOrgId = corpsOrgId;
    return o;
}

// Builds a full ScenarioSet (units + orgs, resolved against unitTypes/
// weapons) and returns both the BattleState and the Roster planAiTurn needs
// -- rules_test_util.h's own makeSet() doesn't thread orgs through, and
// group formation needs them.
struct Fixture {
    ScenarioSet set;
    BattleState state;
};

Fixture makeFixture(std::vector<UnitRecord> units, std::vector<OrgRecord> orgs) {
    Fixture f;
    f.set.roster = resolveRoster(std::move(units), {}, std::move(orgs), makeUnitTypes(), makeWeapons());
    f.state = buildBattleState(f.set);
    return f;
}

// The closing clamp (ai_planner.cpp's own applyClosingClamp [RE
// FUN_0043bb30]) forces every non-kOrgEchelon-postured group to Defend
// whenever its own phase-0 units' AVERAGE stat9 rounds below 0x32 (50) --
// true of every small fixture elsewhere in this file (makeAiUnit's own
// stat9 default is 0), which is exactly why those tests check
// action-shape/globalStrategy rather than `group.order` directly. Tests
// that DO need to observe `group.order` un-clamped (the sticky/revise
// persistence pair) pass a stat9 >= 50 (90, the BULL1 corpus anchor --
// battlefield.md ~:1324) on the tested group's own unit to clear the
// clamp; unlike the old countEnemiesWithinRange substitute this replaced,
// nearby enemy strength no longer matters at all.
AiPrefs neutralPrefs() {
    AiPrefs p;
    p.attackThreshold = 1.0f;
    p.changeChance = 0;  // no strategy flip -- isolates the baseline ratio computation
    p.hqOrderFromGlobalChangeChance = 0;
    p.groupOrderFromHqChangeChance = 0;
    return p;
}

// ---------------------------------------------------------------------
// Wave 8 Task H: minimal map/terrain fixtures for the real per-arm scorers
// (scoreFriendlyHex/scoreEngineerHex/scoreAttackTargetHex, all `mapCtx`-
// dependent). Mirrors movement_test.cpp's own makeUniformMap/TileInfo/
// TerrFx/TransFx pattern.
// ---------------------------------------------------------------------

const std::string kAiTerrFxHeader =
    " ID\tName\tClass\tFormation\tDescription\tContig?\tMove\tForm\tAttack\tFlee\tDig In?\tRest\t"
    "Prepared\tNatural\tO-Move \tH-Move\tMorale\tO-Form\tH-Form\tO-digin\tH-digin\tO-Rest\tH-Rest\t"
    "O-Attack\tH-Attack\tO-Defend\tH-Defend\tName\tDescription\r\n";

// A uniform 9x9 battlefield (cols/rows 0..8, plenty of room for radius-3/
// radius-10 gathers without going negative), tile id 1 everywhere -- plain
// "Grass"-like terrain, TerrFx bit 1, no VP/structure content (each test
// overlays what it needs onto specific hexes via the returned map).
ScenarioMap makeAiMap(int size = 9) {
    ScenarioMap map;
    map.info.xsize = size;
    map.info.ysize = size;
    map.hexes.assign(size_t(size) * size_t(size), MapHex{});
    for (int c = 0; c < size; ++c) {
        for (int r = 0; r < size; ++r) {
            MapHex hex;
            hex.hexId = c * 100 + r;
            hex.tileId = 1;
            hex.u2 = 1;  // Lane D: the terrain word the rules read (Grass, = tile 1's mask)
            hex.list3 = {99999, 99999, 99999, 99999};
            hex.list8 = {0, 0};
            map.hexes[size_t(c) * size_t(size) + size_t(r)] = hex;
        }
    }
    return map;
}

TileInfoTable makeAiTileInfo() {
    static const std::string kTsv =
        "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
        "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
        "1\t1\tGrass\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";
    return parseTileInfo(reinterpret_cast<const uint8_t*>(kTsv.data()), kTsv.size(), "TILEINFO.TXT");
}

TransFxTable makeAiTransFx() {
    const std::string tsv =
        rules_test::kTransFxHeader + "1\t1\t0\t0\tGrass\t\t\"(Base terrain, can accept overlays)\"\r\n";
    return parseTransFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TRANSFX.TXT");
}

// TERRFX.TXT stand-in: terrain id 1, class `cls`, both formations, hand-
// chosen Move/Prepared/Natural/Morale values a test can verify its own
// formula term against directly. Other columns are inert filler.
TerrFxTable makeAiTerrFx(int cls, int move, int prepared, int natural, int morale) {
    auto row = [&](int formation) {
        return "1\tGrass\t" + std::to_string(cls) + "\t" + std::to_string(formation) + "\tGrass\t0\t" +
               std::to_string(move) + "\t3\t0\t3\t0\t1\t" + std::to_string(prepared) + "\t" +
               std::to_string(natural) + "\t0\t0\t" + std::to_string(morale) +
               "\t0\t0\t0\t0\t0\t0\t0\t0\t0\t0\tGrass\tGrass\r\n";
    };
    const std::string tsv = kAiTerrFxHeader + row(0) + row(1);
    return parseTerrFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TERRFX.TXT");
}

MapHex* findHex(ScenarioMap& map, int hexId) {
    for (auto& h : map.hexes)
        if (h.hexId == hexId) return &h;
    return nullptr;
}

// Stage 14 T5 (00437f10 LOS filter): artillery 9007 / weapon 505 (Range 5) at
// 101 (side 0), infantry 9001 at 406 (side 1). rules_test::treeTransFx() carries the "Tree"
// key 32768 (LOS 1); `tree` marks 404 -- an intervening hex only on the
// 402 -> 406 line, never a unit/path/target hex (X-1) -- with u2 = 32768.
// Non-copyable so `ctx` always points at this object's own tables.
struct RangedLosFixture {
    explicit RangedLosFixture(bool tree)
        : fixture(makeFixture({makeAiUnit(1000, 0, 101, 9007, 505, 1), makeAiUnit(2000, 1, 406, 9001, 501, 2)},
                              {makeOrg(1, 1), makeOrg(2, 2)})),
          state(fixture.state) {
        if (tree) findHex(map, 404)->u2 = 32768;
    }
    RangedLosFixture(const RangedLosFixture&) = delete;
    RangedLosFixture& operator=(const RangedLosFixture&) = delete;

    Fixture fixture;
    BattleState& state;
    ScenarioMap map = makeAiMap(9);
    TileInfoTable tileInfo = makeAiTileInfo();
    TerrFxTable terrFx = makeAiTerrFx(/*cls=*/7, /*move=*/9, /*prepared=*/0, /*natural=*/0, /*morale=*/0);
    TransFxTable transFx = rules_test::treeTransFx();
    AiMapContext ctx{&map, &tileInfo, &terrFx, &transFx};
};

}  // namespace

// ---------------------------------------------------------------------
// Determinism [INV]
// ---------------------------------------------------------------------

TEST_CASE("planAiTurn is deterministic given the same seed [INV]") {
    Fixture f = makeFixture(
        {makeAiUnit(1000, 0, 101, 9001, 501, 1), makeAiUnit(1001, 0, 102, 9005, 502, 1),
         makeAiUnit(2000, 1, 505, 9001, 501, 2)},
        {makeOrg(1, 1), makeOrg(2, 2)});
    AiPrefs prefs = neutralPrefs();

    StdRng rng1(42);
    StdRng rng2(42);
    AiPlan p1 = planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng1);
    AiPlan p2 = planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng2);

    REQUIRE(p1.orders.size() == p2.orders.size());
    REQUIRE(p1.groups.size() == p2.groups.size());
    for (size_t i = 0; i < p1.orders.size(); ++i) {
        CHECK(p1.orders[i].unitNum == p2.orders[i].unitNum);
        CHECK(p1.orders[i].action == p2.orders[i].action);
        CHECK(p1.orders[i].targetHex == p2.orders[i].targetHex);
        CHECK(p1.orders[i].groupIndex == p2.orders[i].groupIndex);
    }
    CHECK(p1.globalStrategy == p2.globalStrategy);
}

// ---------------------------------------------------------------------
// Legality self-check [INV]
// ---------------------------------------------------------------------

TEST_CASE("every planned order carries a known action code and a resolvable unitNum, or is the terminator [INV]") {
    Fixture f = makeFixture(
        {makeAiUnit(1000, 0, 101, 9001, 501, 1), makeAiUnit(1001, 0, 102, 9005, 502, 1),
         makeAiUnit(1002, 0, 103, 9011, 501, 3), makeAiUnit(2000, 1, 505, 9001, 501, 2)},
        {makeOrg(1, 1), makeOrg(2, 2), makeOrg(3, 3)});
    AiPrefs prefs = neutralPrefs();
    StdRng rng(7);
    AiPlan plan = planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng);

    REQUIRE_FALSE(plan.orders.empty());
    CHECK(plan.orders.back().action == AiAction::kTerminator);  // [RE ai.md: queue always ends 0x49]

    static const std::vector<int> kKnownActions = {
        AiAction::kNoop,     AiAction::kMoveToCombatLine, AiAction::kAttack,     AiAction::kDigIn,
        AiAction::kRest,     AiAction::kAttackVariant,    AiAction::kMoveAdjacent,
        AiAction::kAttackAtScoredHex, AiAction::kMoveToScoredHex, AiAction::kAttackNearbyTarget,
        AiAction::kTerminator,
    };
    for (const auto& o : plan.orders) {
        CHECK(std::find(kKnownActions.begin(), kKnownActions.end(), o.action) != kKnownActions.end());
        if (o.action == AiAction::kTerminator) continue;  // terminator carries no real unitNum
        REQUIRE(o.unitNum >= 0);
        REQUIRE(size_t(o.unitNum) < f.state.units.size());
        CHECK(f.state.units[size_t(o.unitNum)].side == f.state.currentSide);  // only ever orders its own side
        REQUIRE(o.groupIndex >= 0);
        REQUIRE(size_t(o.groupIndex) < plan.groups.size());
    }
}

// ---------------------------------------------------------------------
// Group formation: org-hierarchy clustering (APPROXIMATED key)
// ---------------------------------------------------------------------

TEST_CASE("formGroups clusters same-side units sharing an org corps key, "
          "and never crosses sides [RE ai.md ai_DrlFormGroups]") {
    Fixture f = makeFixture(
        {makeAiUnit(1000, 0, 101, 9001, 501, 1), makeAiUnit(1001, 0, 102, 9001, 501, 1),  // same corps key
         makeAiUnit(1002, 0, 103, 9001, 501, 9),                                          // different corps key
         makeAiUnit(2000, 1, 505, 9001, 501, 1)},                                          // enemy side, same key -- must NOT join
        {makeOrg(1, 100), makeOrg(9, 900)});
    AiPrefs prefs = neutralPrefs();
    StdRng rng(1);
    AiPlan plan = planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng);

    // Exactly two side-0 groups: {1000,1001} and {1002}. The enemy unit
    // (2000) never contributes to a side-0 group even though it shares the
    // same org key.
    int groupsWithTwo = 0, groupsWithOne = 0;
    for (const auto& g : plan.groups) {
        REQUIRE(g.active);
        for (int idx : g.phase0) CHECK(f.state.units[size_t(idx)].side == 0);
        if (g.phase0.size() == 2) ++groupsWithTwo;
        if (g.phase0.size() == 1) ++groupsWithOne;
    }
    CHECK(groupsWithTwo == 1);
    CHECK(groupsWithOne == 1);
}

// ---------------------------------------------------------------------
// Org-key fix round: brigade-primary/division-fallback, NOT corps
// [RE ai.md fix round, org.md fields 15-17]
// ---------------------------------------------------------------------

TEST_CASE("groupKey clusters at BRIGADE level, not corps -- two units sharing "
          "a corps but in DIFFERENT brigades must NOT cluster [mutation tooth: "
          "reverting to corpsOrgId would merge them]") {
    Fixture f = makeFixture(
        {makeAiUnit(1000, 0, 101, 9001, 501, 10), makeAiUnit(1001, 0, 102, 9001, 501, 11)},
        {makeOrgFull(10, /*brigade=*/100, /*division=*/50, /*corps=*/5),
         makeOrgFull(11, /*brigade=*/200, /*division=*/50, /*corps=*/5)});  // same corps+division, DIFFERENT brigade
    AiPrefs prefs = neutralPrefs();
    StdRng rng(1);
    AiPlan plan = planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng);

    CHECK(plan.groups.size() == 2);  // NOT 1 -- brigade beats corps
    for (const auto& g : plan.groups) CHECK(g.phase0.size() == 1);
}

TEST_CASE("groupKey clusters units sharing a brigade even across different "
          "corps [RE ai.md fix round: brigadeOrgId is the live primary key]") {
    Fixture f = makeFixture(
        {makeAiUnit(1000, 0, 101, 9001, 501, 10), makeAiUnit(1001, 0, 102, 9001, 501, 11)},
        {makeOrgFull(10, /*brigade=*/100, /*division=*/50, /*corps=*/5),
         makeOrgFull(11, /*brigade=*/100, /*division=*/999, /*corps=*/6)});  // same brigade, everything else differs
    AiPrefs prefs = neutralPrefs();
    StdRng rng(1);
    AiPlan plan = planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng);

    REQUIRE(plan.groups.size() == 1);
    CHECK(plan.groups[0].phase0.size() == 2);
}

TEST_CASE("groupKey falls back to divisionOrgId when brigadeOrgId is the "
          "99999 sentinel [RE ai.md fix round: FUN_0044ad80's fallback]") {
    Fixture f = makeFixture(
        {makeAiUnit(1000, 0, 101, 9001, 501, 10), makeAiUnit(1001, 0, 102, 9001, 501, 11)},
        {makeOrgFull(10, /*brigade=*/99999, /*division=*/70, /*corps=*/5),
         makeOrgFull(11, /*brigade=*/99999, /*division=*/70, /*corps=*/6)});  // no brigade ancestor, same division
    AiPrefs prefs = neutralPrefs();
    StdRng rng(1);
    AiPlan plan = planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng);

    REQUIRE(plan.groups.size() == 1);  // clustered on divisionOrgId, corps disagrees and is ignored
    CHECK(plan.groups[0].phase0.size() == 2);
}

// ---------------------------------------------------------------------
// Posture predicates -- mutation tooth: the strict >0.5 threshold
// ---------------------------------------------------------------------

TEST_CASE("majority-light posture requires STRICTLY more than half the group "
          "[RE ai.md raw-PE 0.5 threshold, mutation tooth]") {
    // Exactly 50/50 (1 Cavalry + 1 Infantry) must NOT trigger majority-light.
    {
        Fixture f = makeFixture(
            {makeAiUnit(1000, 0, 101, 9005, 501, 1), makeAiUnit(1001, 0, 102, 9001, 501, 1)},
            {makeOrg(1, 1)});
        AiPrefs prefs = neutralPrefs();
        StdRng rng(1);
        AiPlan plan = planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng);
        REQUIRE(plan.groups.size() == 1);
        CHECK(plan.groups[0].posture != AiPosture::kMajorityLight);
    }
    // 2 of 3 (Cavalry+Cavalry+Infantry) is a real majority (>0.5) -> triggers.
    {
        Fixture f = makeFixture(
            {makeAiUnit(1000, 0, 101, 9005, 501, 1), makeAiUnit(1001, 0, 102, 9005, 501, 1),
             makeAiUnit(1002, 0, 103, 9001, 501, 1)},
            {makeOrg(1, 1)});
        AiPrefs prefs = neutralPrefs();
        StdRng rng(1);
        AiPlan plan = planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng);
        REQUIRE(plan.groups.size() == 1);
        CHECK(plan.groups[0].posture == AiPosture::kMajorityLight);
    }
}

TEST_CASE("naval posture triggers on ANY naval unit, no majority needed [RE ai.md]") {
    Fixture f = makeFixture(
        {makeAiUnit(1000, 0, 101, 9001, 501, 1), makeAiUnit(1001, 0, 102, 9001, 501, 1),
         makeAiUnit(1002, 0, 103, 9011, 501, 1)},  // 1 of 3 is a Frigate
        {makeOrg(1, 1)});
    AiPrefs prefs = neutralPrefs();
    StdRng rng(1);
    AiPlan plan = planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng);
    REQUIRE(plan.groups.size() == 1);
    CHECK(plan.groups[0].posture == AiPosture::kNaval);
}

TEST_CASE("ranged posture triggers on any weapon Range>1 [RE ai.md ai_DrlGroupHasRangedUnit]") {
    Fixture f = makeFixture({makeAiUnit(1000, 0, 101, 9007, 505, 1)}, {makeOrg(1, 1)});
    AiPrefs prefs = neutralPrefs();
    StdRng rng(1);
    AiPlan plan = planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng);
    REQUIRE(plan.groups.size() == 1);
    CHECK(plan.groups[0].posture == AiPosture::kRanged);
}

// ---------------------------------------------------------------------
// Strategy polarity -- mutation tooth via the Rest-gate
// ---------------------------------------------------------------------

TEST_CASE("Defend(1) forces every active group's units to Rest or Dig-In, "
          "unconditionally [RE ai.md CORRECTED polarity, mutation tooth]") {
    // Two enemies close by on the far side of the map so shouldDigInInstead
    // is false for our units (isolating the Rest-gate's own effect from the
    // dig-in override).
    Fixture f = makeFixture(
        {makeAiUnit(1000, 0, 101, 9001, 501, 1), makeAiUnit(2000, 1, 4040, 9001, 501, 2)},
        {makeOrg(1, 1), makeOrg(2, 2)});
    // calculateGlobalStrategy's fallback also forces Attack on vp_hex_ratio <= 1.0. Side 1 owns no VP
    // hex here, so the ratio is 1000.0 (0043b2f0) and attackThreshold alone drives this test.
    AiPrefs prefs = neutralPrefs();
    prefs.attackThreshold = 1e9f;  // forces the baseline ratio test to Defend(1)
    StdRng rng(3);
    AiPlan plan = planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng);

    REQUIRE(plan.globalStrategy == 1);  // Defend
    bool sawRealOrder = false;
    for (const auto& o : plan.orders) {
        if (o.action == AiAction::kTerminator) continue;
        sawRealOrder = true;
        // [RE ai.md]: Defend forces Rest(5) unconditionally, EXCEPT the
        // dig-in-instead gate can still substitute Dig-In(4) -- no other
        // action (Move/Attack/MoveAdjacent) is reachable.
        CHECK((o.action == AiAction::kRest || o.action == AiAction::kDigIn));
    }
    CHECK(sawRealOrder);
}

// ---------------------------------------------------------------------
// ai_CalcMenRatio (0043b250, #118)
// ---------------------------------------------------------------------

namespace {
BattleUnit menUnit(int side, int men) {
    BattleUnit u;
    u.side = side;
    u.men = men;
    return u;
}
}  // namespace

TEST_CASE("menRatio is sumA / sumB with no +1, and 1000.0 only when sumB is 0 [0043b250, #118]",
          "[stage30]") {
    BattleState s;
    s.units = {menUnit(0, 90), menUnit(1, 100)};
    CHECK(menRatio(s, 0, 1) == 0.9);
    CHECK(menRatio(s, 1, 0) == 100.0 / 90.0);
    s.units = {menUnit(0, 10)};
    CHECK(menRatio(s, 0, 1) == 1000.0);  // 43b298..43b2a4: sumB == 0
    CHECK(menRatio(s, 1, 0) == 0.0);     // sumA == 0 with sumB > 0 divides normally
    s.units.clear();
    CHECK(menRatio(s, 0, 1) == 1000.0);  // both 0: still the sumB == 0 arm
}

TEST_CASE("menRatio counts pending reinforcements; removed and 0-men units add 0 [0043b250, #118]",
          "[stage30]") {
    BattleState s;
    s.units = {menUnit(0, 40), menUnit(1, 50)};
    s.pendingReinforcements = {menUnit(0, 60), menUnit(1, 50)};  // not yet arrived: the roster still holds them
    CHECK(menRatio(s, 0, 1) == 1.0);
    BattleUnit removed = menUnit(1, 0);  // retreat.cpp / melee_resolution.cpp zero a removed unit's men
    removed.outcomeCode = kOutcomeRemoved;
    s.units.push_back(removed);
    s.units.push_back(menUnit(0, 0));
    CHECK(menRatio(s, 0, 1) == 1.0);
    BattleUnit routed = menUnit(0, 10);  // no outcome gate: a routed unit's men count
    routed.outcomeCode = kOutcomeRouted;
    s.units.push_back(routed);
    CHECK(menRatio(s, 0, 1) == 1.1);  // (40 + 60 + 10) / (50 + 50)
    s.pendingReinforcements.clear();
    CHECK(menRatio(s, 0, 1) == 1.0);  // (40 + 10) / 50
}

TEST_CASE("opening VP and live VP choose and revise AI strategy (0043af20)", "[strategy171]") {
    // Pending men count toward the ratio without creating groups that would draw more rolls.
    Fixture f = makeFixture({}, {});
    BattleState& state = f.state;
    state.pendingReinforcements.resize(2);
    state.pendingReinforcements[1].side = 1;
    state.pendingReinforcements[1].men = 100;
    state.origVp = {20, 10};
    state.vpHexValue = {10, 10};
    AiPrefs prefs = neutralPrefs();
    prefs.changeChance = 100;
    AiPlan prior;
    constexpr int attack = 0, defend = 1;
    auto check = [&](int men, const AiPlan* previous, int expected, int draws) {
        CAPTURE(men, state.turn, expected, draws);
        state.pendingReinforcements[0].men = men;
        CrtRng rng(17);
        const auto plan = planAiTurn(state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng, previous);
        CHECK(plan.globalStrategy == expected);
        CHECK(rng.draws() == draws);
    };

    SECTION("the first turn replaces even a prior strategy, regardless of live totals") {
        state.vpHexValue = {0, 40};
        check(180, &prior, defend, 0);
        state.origVp = {0, 20};
        check(80, nullptr, attack, 0);
        state.currentSide = 1;
        check(80, nullptr, defend, 0);
        state.currentSide = 0;
        state.origVp = {-1, 20};
        check(80, &prior, defend, 0); // negative leaves no hint
    }
    state.turn = 2;
    SECTION("Defend hint changes only above 1.2 times threshold or below even VP") {
        prior.globalStrategy = defend;
        check(120, &prior, defend, 0);
        check(121, &prior, attack, 1);
        check(120, nullptr, attack, 0); // no standing value, fall through to the men test
        state.vpHexValue = {9, 10};
        check(80, nullptr, attack, 0);
        check(80, &prior, attack, 1);
        prefs.changeChance = 0;
        check(80, &prior, defend, 1);
    }
    SECTION("Attack hint needs both fewer men and a VP lead") {
        state.origVp = {0, 20};
        check(80, &prior, attack, 0);
        state.vpHexValue = {11, 10};
        check(100, &prior, attack, 0);
        check(99, &prior, defend, 1);
        state.vpHexValue = {0, 0}; // 1000.0
        check(99, &prior, defend, 1);
        prior.globalStrategy = defend;
        check(99, &prior, defend, 0);
        check(150, &prior, defend, 0); // keep the standing value even if it differs from the hint
        state.origVp = {0, 0};
        check(150, &prior, attack, 1);
    }
}

TEST_CASE("the strategy test reads the exact men ratio, where the old +1 smoothing chose the other "
          "strategy [0043b250, 43b10a, #118]",
          "[stage30]") {
    // No map: vpHexRatio is 1000.0 > 1.0, so the men test alone decides (Attack 0 / Defend 1).
    Fixture f = makeFixture(
        {makeAiUnit(1000, 0, 101, 9001, 501, 1), makeAiUnit(2000, 1, 4040, 9001, 501, 2)},
        {makeOrg(1, 1), makeOrg(2, 2)});
    auto strategy = [&](int own, int other, float threshold) {
        f.state.units[0].men = own;
        f.state.units[1].men = other;
        AiPrefs prefs = neutralPrefs();
        prefs.attackThreshold = threshold;
        FixedRng rng(50);
        return planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng).globalStrategy;
    };
    CHECK(strategy(2, 1, 2.0f) == 0);     // 2/1 = 2.0 meets 2.0; (2+1)/(1+1) = 1.5 would Defend
    CHECK(strategy(1, 2, 0.625f) == 1);   // 1/2 = 0.5 misses 0.625; (1+1)/(2+1) = 0.667 would Attack
    CHECK(strategy(10, 0, 500.0f) == 0);  // 1000.0 arm; (10+1)/(0+1) = 11 would Defend
}

TEST_CASE("Attack(0), far from the scenario's last turn, is NOT forced to "
          "universal Rest [RE ai.md CORRECTED polarity, mutation tooth]") {
    Fixture f = makeFixture(
        {makeAiUnit(1000, 0, 101, 9001, 501, 1), makeAiUnit(2000, 1, 4040, 9001, 501, 2)},
        {makeOrg(1, 1), makeOrg(2, 2)});
    AiPrefs prefs = neutralPrefs();
    prefs.attackThreshold = -1e9f;  // forces the baseline ratio test to Attack(0)
    // FixedRng(50): the strategy flip gate (0<=50, changeChance=0) never
    // fires, AND the hardcoded rand()%100<20 Rest gate (50<20) never fires
    // either -- isolates "Attack doesn't universally Rest" from the 1-in-5
    // hardcoded gate's own randomness.
    FixedRng rng(50);
    AiPlan plan = planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng);

    REQUIRE(plan.globalStrategy == 0);  // Attack
    bool sawNonRestOrder = false;
    for (const auto& o : plan.orders) {
        if (o.action == AiAction::kTerminator) continue;
        if (o.action != AiAction::kRest && o.action != AiAction::kDigIn) sawNonRestOrder = true;
    }
    CHECK(sawNonRestOrder);
}

// ---------------------------------------------------------------------
// #116 (Stage 54): the planner emits a routed unit's orders like any other.
// The original diverts them when they run (ai_DrlExecuteOrder 475c36,
// ai_DrlRedirectOrder 436274 -> order 0x47), which the driver ports
// (ai_turn_test.cpp's [stage54] case). The Stage 10 Task 9 planner filter
// on move orders is folded into that gate.
// ---------------------------------------------------------------------

TEST_CASE("planAiTurn queues a routed unit's move and attack orders alike; the driver diverts them (#116)",
          "[stage54]") {
    // Group 1 (unit 0, org key 1): stat9=90 (the BULL1 corpus anchor other
    // tests in this file use to escape the closing clamp) keeps its
    // Attack(0)-assigned group order -> decision 6 -> nearestUnusedEnemyTarget
    // finds the only enemy on the board (unit 1, at hex 102) via
    // computeObjectiveHex's own "nearest enemy hex" reading for an
    // Attack-ordered group -- a genuine ATTACK-family order.
    // Group 3 (unit 2, org key 3): stat9 defaults to 0, so the closing
    // clamp (avg stat9 < 50) forces Defend(8) regardless of globalStrategy
    // -> case 8 queues a MOVE-family order even with no map.
    Fixture f = makeFixture(
        {makeAiUnit(1000, 0, 101, 9001, 501, /*orgNodeId=*/1, /*men=*/50, /*origMen=*/50, /*stat9=*/90),
         makeAiUnit(2000, 1, 102, 9001, 501, /*orgNodeId=*/2),
         makeAiUnit(1001, 0, 800, 9001, 501, /*orgNodeId=*/3)},
        {makeOrg(1, 1), makeOrg(2, 2), makeOrg(3, 3)});
    f.state.units[0].outcomeCode = 2;  // routed -- attack-eligible group
    f.state.units[2].outcomeCode = 2;  // routed -- would-be move-only group

    AiPrefs prefs = neutralPrefs();
    prefs.attackThreshold = -1e9f;  // forces globalStrategy Attack(0) -- this file's own recipe
    FixedRng rng(50);  // avoids the 20%-hardcoded Rest gate (50>=20) and the strategy-flip roll
    AiPlan plan = planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng);
    REQUIRE(plan.globalStrategy == 0);

    bool sawUnit0Attack = false, sawUnit2Move = false;
    for (const auto& o : plan.orders) {
        if (o.action == AiAction::kTerminator) continue;
        if (o.unitNum == 2) {
            CHECK(o.action == AiAction::kMoveToScoredHex);
            sawUnit2Move = true;
        }
        if (o.unitNum == 0) {
            CHECK(o.action == AiAction::kAttackNearbyTarget);
            sawUnit0Attack = true;
        }
    }
    CHECK(sawUnit0Attack);
    CHECK(sawUnit2Move);
}

// ---------------------------------------------------------------------
// Cross-turn persistence (fix round): sticky groups, gated order/strategy
// changes. [RE ai.md fix round: ai_DrlResetGroupTable/ai_DrlFormGroups/
// ai_AssignGroupOrders' own persistence shape]
// ---------------------------------------------------------------------

TEST_CASE("null previous reproduces the pre-persistence (turn-1) behavior "
          "exactly [regression guard]") {
    // Two independent planAiTurn(..., previous=nullptr) calls over the SAME
    // state/seed must agree bit-for-bit with each other AND with the
    // determinism test above -- proves the new default argument changed
    // nothing observable for the no-persistence case.
    Fixture f = makeFixture(
        {makeAiUnit(1000, 0, 101, 9001, 501, 1), makeAiUnit(2000, 1, 303, 9001, 501, 2)},
        {makeOrg(1, 1), makeOrg(2, 2)});
    AiPrefs prefs = neutralPrefs();
    StdRng rng1(9), rng2(9);
    AiPlan p1 = planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng1);
    AiPlan p2 = planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng2,
                           /*previous=*/nullptr);
    REQUIRE(p1.orders.size() == p2.orders.size());
    CHECK(p1.globalStrategy == p2.globalStrategy);
    for (size_t i = 0; i < p1.orders.size(); ++i) CHECK(p1.orders[i].action == p2.orders[i].action);
}

TEST_CASE("a carried-forward group's order is STICKY when the "
          "hqOrderFromGlobalChangeChance gate does NOT fire, even if the "
          "candidate order would differ [RE ai.md fix round, mutation tooth: "
          "an always-revise implementation would fail this]") {
    // stat9=90 (the BULL1 corpus anchor) on the tested group's only unit
    // clears the closing clamp so `group.order` reflects ONLY the
    // persistence gate under test, not the clamp's own independent
    // Defend-forcing (see makeAiUnit's own citation).
    std::vector<UnitRecord> units = {makeAiUnit(1000, 0, 101, 9001, 501, 1, 50, 50, 90),
                                     makeAiUnit(2000, 1, 9999, 9001, 501, 2)};
    Fixture f = makeFixture(units, {makeOrg(1, 1), makeOrg(2, 2)});
    // vp_hex_ratio <= 1.0 would force Attack; side 1 owns no VP hex, so it is 1000.0 (0043b2f0).
    AiPrefs prefs = neutralPrefs();
    prefs.attackThreshold = -1e9f;  // Attack(0) baseline
    prefs.changeChance = 0;  // turn 1's fresh-path strategy roll never fires -- globalStrategy==candidate==0
    prefs.hqOrderFromGlobalChangeChance = 0;  // ORDER gate NEVER fires (roll(0,99)<0 is always false)
    StdRng rng(11);
    AiPlan turn1 = planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng);
    REQUIRE(turn1.groups.size() == 1);
    REQUIRE(turn1.globalStrategy == 0);
    const int order1 = turn1.groups[0].order;
    REQUIRE(order1 == AiGroupOrder::kAttack);  // Attack threshold -> candidate 6, fresh group applies unconditionally

    // Turn 2: flip the baseline to Defend(1) AND raise changeChance to 100
    // -- the PERSISTED strategy path's own disagreement roll (100%,
    // `roll(0,99)` is always <100) is now guaranteed to fire, so
    // globalStrategy flips deterministically and the ORDER candidate
    // genuinely DISAGREES with the standing order (6). The order gate is
    // still 0%, so the carried group's order must NOT change.
    prefs.attackThreshold = 1e9f;  // Defend(1) baseline now
    prefs.changeChance = 100;
    AiPlan turn2 = planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng, &turn1);
    REQUIRE(turn2.groups.size() == 1);
    REQUIRE(turn2.globalStrategy == 1);  // strategy DID flip -- the candidate genuinely disagrees
    CHECK(turn2.groups[0].order == order1);  // sticky -- order unchanged despite the disagreeing candidate
}

TEST_CASE("a carried-forward group's order DOES revise when the "
          "hqOrderFromGlobalChangeChance gate fires and the candidate "
          "disagrees [RE ai.md fix round]") {
    // stat9=90 on the tested group's only unit clears the closing clamp --
    // see the sticky test's own citation, immediately above.
    std::vector<UnitRecord> units = {makeAiUnit(1000, 0, 101, 9001, 501, 1, 50, 50, 90),
                                     makeAiUnit(2000, 1, 9999, 9001, 501, 2)};
    Fixture f = makeFixture(units, {makeOrg(1, 1), makeOrg(2, 2)});
    // vp_hex_ratio <= 1.0 would force Attack; side 1 owns no VP hex, so it is 1000.0 (0043b2f0).
    AiPrefs prefs = neutralPrefs();
    prefs.attackThreshold = -1e9f;  // Attack(0) baseline
    prefs.changeChance = 0;  // turn 1's fresh-path strategy roll never fires -- see the sticky test's own citation
    prefs.hqOrderFromGlobalChangeChance = 100;  // ORDER gate ALWAYS fires (roll(0,99)<100 is always true)
    StdRng rng(12);
    AiPlan turn1 = planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng);
    REQUIRE(turn1.groups.size() == 1);
    REQUIRE(turn1.globalStrategy == 0);
    REQUIRE(turn1.groups[0].order == AiGroupOrder::kAttack);

    // changeChance=100 makes the PERSISTED strategy path's disagreement
    // roll unconditional too -- both layers' candidates genuinely disagree
    // with their standing values this call.
    prefs.attackThreshold = 1e9f;  // Defend(1) baseline -- both strategy and order candidates now disagree
    prefs.changeChance = 100;
    AiPlan turn2 = planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng, &turn1);
    REQUIRE(turn2.groups.size() == 1);
    REQUIRE(turn2.globalStrategy == 1);
    CHECK(turn2.groups[0].order == AiGroupOrder::kDefend);  // revised -- gate hit
}

// ---------------------------------------------------------------------
// Closing clamp [RE FUN_0043bb30 -- Wave 7 pin, ai_planner.cpp's own
// applyClosingClamp citation]: forces a group to Defend iff its phase-0
// units' AVERAGE stat9 rounds below 0x32 (50), strict `<`. All three tests
// below use a fresh (turn-1) group so the candidate order applies
// unconditionally (AiGroup::order starts kNone), isolating the clamp from
// the persistence gates the sticky/revise pair above already cover.
// ---------------------------------------------------------------------

TEST_CASE("closing clamp: a group averaging stat9==90 (BULL1 corpus anchor) "
          "is NOT forced to Defend -- pre-fix-fail against the old "
          "countEnemiesWithinRange substitute, which force-Defends any "
          "small fixture regardless of stat9 [RE FUN_0043bb30]") {
    Fixture f = makeFixture(
        {makeAiUnit(1000, 0, 101, 9001, 501, 1, 50, 50, 90),
         makeAiUnit(2000, 1, 9999, 9001, 501, 2)},
        {makeOrg(1, 1), makeOrg(2, 2)});
    AiPrefs prefs = neutralPrefs();
    prefs.attackThreshold = -1e9f;  // Attack(0) baseline candidate
    StdRng rng(21);
    AiPlan plan = planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng);
    REQUIRE(plan.groups.size() == 1);
    REQUIRE(plan.globalStrategy == 0);
    CHECK(plan.groups[0].order == AiGroupOrder::kAttack);  // clamp did NOT override the candidate
}

TEST_CASE("closing clamp: a group averaging stat9==10 (<50) IS forced to "
          "Defend, overriding an Attack candidate [RE FUN_0043bb30]") {
    Fixture f = makeFixture(
        {makeAiUnit(1000, 0, 101, 9001, 501, 1, 50, 50, 10),
         makeAiUnit(2000, 1, 9999, 9001, 501, 2)},
        {makeOrg(1, 1), makeOrg(2, 2)});
    AiPrefs prefs = neutralPrefs();
    prefs.attackThreshold = -1e9f;  // Attack(0) baseline candidate -- the clamp must override this
    StdRng rng(22);
    AiPlan plan = planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng);
    REQUIRE(plan.groups.size() == 1);
    REQUIRE(plan.globalStrategy == 0);
    CHECK(plan.groups[0].order == AiGroupOrder::kDefend);  // clamp fired
}

TEST_CASE("closing clamp: a group averaging EXACTLY stat9==50 is NOT forced "
          "to Defend -- the original's own `<0x32` is strict, not `<=` "
          "[RE ai_AssignGroupOrders 0043b420:109, mutation tooth: flipping "
          "< to <= makes this fail]") {
    Fixture f = makeFixture(
        {makeAiUnit(1000, 0, 101, 9001, 501, 1, 50, 50, 50),
         makeAiUnit(2000, 1, 9999, 9001, 501, 2)},
        {makeOrg(1, 1), makeOrg(2, 2)});
    AiPrefs prefs = neutralPrefs();
    prefs.attackThreshold = -1e9f;  // Attack(0) baseline candidate
    StdRng rng(23);
    AiPlan plan = planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng);
    REQUIRE(plan.groups.size() == 1);
    REQUIRE(plan.globalStrategy == 0);
    CHECK(plan.groups[0].order == AiGroupOrder::kAttack);  // exactly 50 does NOT clear the clamp's own strict `<`
}

TEST_CASE("carried-forward group membership is stable across calls when no "
          "unit dies, and drops only dead units [RE ai.md fix round: "
          "ai_DrlFormGroups never re-clusters an active group]") {
    Fixture f = makeFixture(
        {makeAiUnit(1000, 0, 101, 9001, 501, 1), makeAiUnit(1001, 0, 102, 9001, 501, 1),
         makeAiUnit(2000, 1, 9999, 9001, 501, 2)},
        {makeOrg(1, 1), makeOrg(2, 2)});
    AiPrefs prefs = neutralPrefs();
    StdRng rng(13);
    AiPlan turn1 = planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng);
    REQUIRE(turn1.groups.size() == 1);
    REQUIRE(turn1.groups[0].phase0.size() == 2);

    // Same state, same call again: membership must be the EXACT same set
    // (not merely the same size) -- formGroups must skip both already-
    // claimed units rather than re-clustering them into a fresh group.
    AiPlan turn2 = planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng, &turn1);
    REQUIRE(turn2.groups.size() == 1);  // no NEW group formed -- both units were already claimed
    std::vector<int> m1 = turn1.groups[0].phase0, m2 = turn2.groups[0].phase0;
    std::sort(m1.begin(), m1.end());
    std::sort(m2.begin(), m2.end());
    CHECK(m1 == m2);

    // Kill one member, replan: the dead unit drops out, the group survives
    // (still active) with the one survivor.
    BattleState wounded = f.state;
    wounded.units[size_t(turn1.groups[0].phase0[0])].men = 0;
    AiPlan turn3 =
        planAiTurn(wounded, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng, &turn2);
    REQUIRE(turn3.groups.size() == 1);
    CHECK(turn3.groups[0].active);
    CHECK(turn3.groups[0].phase0.size() == 1);
}

TEST_CASE("planAiTurn threading a previous plan is deterministic given the "
          "same seed [INV]") {
    Fixture f = makeFixture(
        {makeAiUnit(1000, 0, 101, 9001, 501, 1), makeAiUnit(2000, 1, 9999, 9001, 501, 2)},
        {makeOrg(1, 1), makeOrg(2, 2)});
    AiPrefs prefs = neutralPrefs();
    prefs.hqOrderFromGlobalChangeChance = 50;
    prefs.changeChance = 50;
    StdRng seedRng(99);
    AiPlan turn1 = planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, seedRng);

    StdRng rngA(42), rngB(42);
    AiPlan a = planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rngA, &turn1);
    AiPlan b = planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rngB, &turn1);
    REQUIRE(a.orders.size() == b.orders.size());
    CHECK(a.globalStrategy == b.globalStrategy);
    for (size_t i = 0; i < a.orders.size(); ++i) {
        CHECK(a.orders[i].action == b.orders[i].action);
        CHECK(a.orders[i].targetHex == b.orders[i].targetHex);
    }
}

// ---------------------------------------------------------------------
// Objective hysteresis gate [RE FUN_0043b8b0, PINNED -- Wave 8 Task H]:
// ai_planner.cpp's own applyObjectiveHysteresis citation. Only Attack(6)/
// AggressiveAttack(0xe) groups ever recompute +0xc; every other order keeps
// its standing objective indefinitely (Defend's own +0x14 re-sync is a
// byte-identical no-op once the two fields are folded).
// ---------------------------------------------------------------------

TEST_CASE("Defend keeps an assigned objective across halves even when an earlier hex qualifies", "[objective117]") {
    Fixture f = makeFixture(
        {makeAiUnit(1000, 0, 101, 9001, 501, 1, 50, 50, 90),  // stat9=90 clears the closing clamp
         makeAiUnit(2000, 1, 9999, 9001, 501, 2)},
        {makeOrg(1, 1), makeOrg(2, 2)});
    AiPrefs prefs = neutralPrefs();
    prefs.attackThreshold = 1e9f;  // Defend(1) baseline candidate
    // Side 1 owns no VP hex: vp_hex_ratio is 1000.0, so the fallback's OR doesn't force Attack.
    // 0043ba70's candidates (#77): side 0's supply hexes with a positive side-0 VP value.
    ScenarioMap map = makeAiMap();
    for (int hex : {404, 808}) {
        findHex(map, hex)->list18 = {1, 0};
        findHex(map, hex)->list8 = {5, 0};
    }
    const auto tileInfo = makeAiTileInfo();
    const auto terrFx = makeAiTerrFx(1, 5, 0, 0, 0);
    const auto transFx = makeAiTransFx();
    const AiMapContext ctx{&map, &tileInfo, &terrFx, &transFx};
    StdRng rng(31);
    AiPlan turn1 = planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng, nullptr, ctx);
    REQUIRE(turn1.groups.size() == 1);
    REQUIRE(turn1.globalStrategy == 1);
    REQUIRE(turn1.groups[0].order == AiGroupOrder::kDefend);
    const int objective1 = turn1.groups[0].objectiveHex;
    REQUIRE(objective1 == 404);
    findHex(map, 202)->list18 = {1, 0};
    findHex(map, 202)->list8 = {5, 0};
    BattleState state2 = f.state;
    state2.moveUnit(0, 807);
    AiPlan turn2 = planAiTurn(state2, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng, &turn1, ctx);
    REQUIRE(turn2.groups.size() == 1);
    REQUIRE(turn2.groups[0].order == AiGroupOrder::kDefend);
    CHECK(turn2.groups[0].objectiveHex == objective1);

    // Turn 3: 404 no longer qualifies at all -- 202 would win on a recompute. Still unchanged.
    findHex(map, 404)->list18 = {0, 0};
    AiPlan turn3 = planAiTurn(state2, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng, &turn2, ctx);
    REQUIRE(turn3.groups.size() == 1);
    CHECK(turn3.groups[0].objectiveHex == objective1);
}

TEST_CASE("hysteresis: an Attack-ordered group still recomputes its objective "
          "every call [RE FUN_0043b8b0]") {
    Fixture f = makeFixture(
        {makeAiUnit(1000, 0, 101, 9001, 501, 1, 50, 50, 90),
         makeAiUnit(2000, 1, 9999, 9001, 501, 2)},
        {makeOrg(1, 1), makeOrg(2, 2)});
    AiPrefs prefs = neutralPrefs();
    prefs.attackThreshold = -1e9f;  // Attack(0) baseline candidate
    StdRng rng(32);
    AiPlan turn1 = planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng);
    REQUIRE(turn1.groups.size() == 1);
    REQUIRE(turn1.groups[0].order == AiGroupOrder::kAttack);
    CHECK(turn1.groups[0].objectiveHex == 9999);  // the only enemy's hex

    BattleState state2 = f.state;
    state2.units[1].hexId = 4040;  // move the enemy
    AiPlan turn2 = planAiTurn(state2, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng, &turn1);
    REQUIRE(turn2.groups.size() == 1);
    REQUIRE(turn2.groups[0].order == AiGroupOrder::kAttack);
    CHECK(turn2.groups[0].objectiveHex == 4040);  // recomputed to the enemy's new hex, NOT stuck at 9999
}

TEST_CASE("hysteresis: first assignment still resolves a real objective for a "
          "non-Attack order when there is no previous plan to carry forward "
          "[RE FUN_0043b8b0's own 99999-sentinel-start parity]") {
    Fixture f = makeFixture(
        {makeAiUnit(1000, 0, 101, 9001, 501, 1, 50, 50, 90),
         makeAiUnit(2000, 1, 9999, 9001, 501, 2)},
        {makeOrg(1, 1), makeOrg(2, 2)});
    AiPrefs prefs = neutralPrefs();
    prefs.attackThreshold = 1e9f;  // Defend(1) baseline
    ScenarioMap map = makeAiMap();
    findHex(map, 505)->list18 = {1, 0};
    findHex(map, 505)->list8 = {5, 0};
    const auto tileInfo = makeAiTileInfo();
    const auto terrFx = makeAiTerrFx(1, 5, 0, 0, 0);
    const auto transFx = makeAiTransFx();
    StdRng rng(33);
    AiPlan turn1 = planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng, nullptr,
                              AiMapContext{&map, &tileInfo, &terrFx, &transFx});
    REQUIRE(turn1.groups.size() == 1);
    REQUIRE(turn1.groups[0].order == AiGroupOrder::kDefend);
    CHECK(turn1.groups[0].objectiveHex == 505);  // fallback fired on first assignment despite order != Attack
}

// #77 (0043ba70, pins-77.md R3): the Defend objective is a supply hex of the group's side with a positive
// own VP value. It reads no owner: an owned VP hex that is no supply hex, the other side's supply hex,
// and an own supply hex worth nothing to the side are all skipped.
TEST_CASE("computeObjectiveHex (Defend): own supply hex with own VP value, owner not read (#77)", "[objective117]") {
    Fixture f = makeFixture(
        {makeAiUnit(1000, 0, 101, 9001, 501, 1, 50, 50, 90), makeAiUnit(2000, 1, 9999, 9001, 501, 2)},
        {makeOrg(1, 1), makeOrg(2, 2)});
    AiPrefs prefs = neutralPrefs();
    prefs.attackThreshold = 1e9f;
    ScenarioMap map = makeAiMap();
    findHex(map, 102)->list8 = {5, 0};  // owned by side 0, not a supply hex
    f.state.vpOwner[102] = 0;
    findHex(map, 202)->list8 = {5, 5};  // side 1's supply hex
    findHex(map, 202)->list18 = {0, 1};
    findHex(map, 203)->list18 = {1, 0};  // own supply hex, own VP 0 (the other side's is 5)
    findHex(map, 203)->list8 = {0, 5};
    findHex(map, 707)->list18 = {1, 0};  // the only candidate; owned by side 1
    findHex(map, 707)->list8 = {3, 0};
    f.state.vpOwner[707] = 1;
    const auto tileInfo = makeAiTileInfo();
    const auto terrFx = makeAiTerrFx(1, 5, 0, 0, 0);
    const auto transFx = makeAiTransFx();
    StdRng rng(34);
    AiPlan plan = planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng, nullptr,
                             AiMapContext{&map, &tileInfo, &terrFx, &transFx});
    REQUIRE(plan.groups.size() == 1);
    REQUIRE(plan.groups[0].order == AiGroupOrder::kDefend);
    CHECK(plan.groups[0].objectiveHex == 707);
    f.state.setVpPair(707, {0, 0});
    const auto miss = planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng, nullptr,
                                 AiMapContext{&map, &tileInfo, &terrFx, &transFx});
    REQUIRE(miss.groups.size() == 1);
    REQUIRE(miss.groups[0].order == AiGroupOrder::kDefend);
    CHECK(miss.groups[0].objectiveHex == 101);  // never emit the sentinel as a destination
}

// ---------------------------------------------------------------------
// Emission table arm dispatch -- mutation tooth: decision-value 9 -> action 0xa
// ---------------------------------------------------------------------

TEST_CASE("emitArmForUnit: decision-value 9 queues action 0xa unconditionally "
          "[RE ai.md, mutation tooth]") {
    Fixture f = makeFixture(
        {makeAiUnit(1000, 0, 101, 9001, 501, 1), makeAiUnit(2000, 1, 303, 9001, 501, 2)},
        {makeOrg(1, 1), makeOrg(2, 2)});
    AiGroup g;
    g.active = true;
    g.phase0 = {0};
    g.objectiveHex = -1;
    auto order = emitArmForUnit(f.state, /*unitIdx=*/0, /*groupIndex=*/0, g, /*decisionValue=*/9,
                                makeUnitTypes(), makeWeapons());
    REQUIRE(order.has_value());
    CHECK(order->action == AiAction::kAttackAtScoredHex);
    CHECK(order->action == 0xa);
    CHECK(order->unitNum == 0);
    CHECK(order->groupIndex == 0);
}

TEST_CASE("emitArmForUnit: decision-value 10 queues kMoveToScoredHex (Wave 8 "
          "Task H's real best-scored-hex targeting, superseding the old "
          "combat-line placeholder), NOT action 0xa and NOT gated by "
          "shouldDigInInstead [RE ai.md Task 12 fix round: 'never Rest or "
          "Dig-In', mutation tooth]") {
    Fixture f = makeFixture(
        {makeAiUnit(1000, 0, 101, 9001, 501, 1), makeAiUnit(2000, 1, 9999, 9001, 501, 2)},
        {makeOrg(1, 1), makeOrg(2, 2)});
    AiGroup g;
    g.active = true;
    g.phase0 = {0};
    g.objectiveHex = -1;
    auto order = emitArmForUnit(f.state, 0, 0, g, /*decisionValue=*/10, makeUnitTypes(), makeWeapons());
    REQUIRE(order.has_value());
    CHECK(order->action != AiAction::kAttackAtScoredHex);
    CHECK(order->action == AiAction::kMoveToScoredHex);
    CHECK(order->action != AiAction::kDigIn);
}

// ---------------------------------------------------------------------
// Playtest Wave 4 Task B: cases 6/8/10/0xb-else/0xc must NOT import the
// shouldDigInInstead gate cases 2/3/5/7 use. ai.md's Task 12 fix round pins:
// "every observed re-queued action from this family (3, 6, 9) is
// combat/positioning-adjacent, never Rest or Dig-In" -- so an enemy sitting
// within 2 hexes must NOT degrade these arms to Dig-In the way it correctly
// does for case 2. assignGroupOrders defaults to kAttack(6)/kDefend(8), so
// these two are the arms that were actually causing the playtest's
// dig-in-along-the-whole-front regression. Wave 8 Task H superseded the old
// uniform combat-line placeholder these two used to share with a real
// scored target (kAttackNearbyTarget for 6, kMoveToScoredHex for 8) -- the
// "never Dig-In" invariant these tests exist to guard is unchanged, only
// the specific action queued when the gate correctly does NOT fire.
// ---------------------------------------------------------------------

TEST_CASE("emitArmForUnit: decision-value 6 (kAttack) with an enemy within 2 "
          "hexes still queues kAttackNearbyTarget, never Dig-In "
          "[RE ai.md Task 12 fix round: 'never Rest or Dig-In']") {
    Fixture f = makeFixture(
        {makeAiUnit(1000, 0, 101, 9001, 501, 1), makeAiUnit(2000, 1, 101, 9001, 501, 2)},
        {makeOrg(1, 1), makeOrg(2, 2)});
    AiGroup g;
    g.active = true;
    g.phase0 = {0};
    g.objectiveHex = -1;
    REQUIRE(shouldDigInInstead(f.state, 0));  // sanity: the gate WOULD fire if wrongly imported here
    auto order = emitArmForUnit(f.state, 0, 0, g, /*decisionValue=*/AiGroupOrder::kAttack,
                                makeUnitTypes(), makeWeapons());
    REQUIRE(order.has_value());
    CHECK(order->action == AiAction::kAttackNearbyTarget);
    CHECK(order->action != AiAction::kDigIn);
}

TEST_CASE("emitArmForUnit: decision-value 8 (kDefend) with an enemy within 2 "
          "hexes still queues kMoveToScoredHex, never Dig-In "
          "[RE ai.md Task 12 fix round: 'never Rest or Dig-In']") {
    Fixture f = makeFixture(
        {makeAiUnit(1000, 0, 101, 9001, 501, 1), makeAiUnit(2000, 1, 101, 9001, 501, 2)},
        {makeOrg(1, 1), makeOrg(2, 2)});
    AiGroup g;
    g.active = true;
    g.phase0 = {0};
    g.objectiveHex = -1;
    REQUIRE(shouldDigInInstead(f.state, 0));  // sanity: the gate WOULD fire if wrongly imported here
    auto order = emitArmForUnit(f.state, 0, 0, g, /*decisionValue=*/AiGroupOrder::kDefend,
                                makeUnitTypes(), makeWeapons());
    REQUIRE(order.has_value());
    CHECK(order->action == AiAction::kMoveToScoredHex);
    CHECK(order->action != AiAction::kDigIn);
}

TEST_CASE("emitArmForUnit: decision-value 2 (a genuinely gated arm) still "
          "Dig-Ins when an enemy is within 2 hexes -- the fix must not delete "
          "the gate everywhere [RE ai.md cases 2/3/5/7 gate]") {
    Fixture f = makeFixture(
        {makeAiUnit(1000, 0, 101, 9001, 501, 1), makeAiUnit(2000, 1, 101, 9001, 501, 2)},
        {makeOrg(1, 1), makeOrg(2, 2)});
    AiGroup g;
    g.active = true;
    g.phase0 = {0};
    g.objectiveHex = -1;
    auto order = emitArmForUnit(f.state, 0, 0, g, /*decisionValue=*/2, makeUnitTypes(), makeWeapons());
    REQUIRE(order.has_value());
    CHECK(order->action == AiAction::kDigIn);
}

TEST_CASE("emitArmForUnit: an unmapped decision value produces no order [RE ai.md NAI_GLOBAL_NONE]") {
    Fixture f = makeFixture({makeAiUnit(1000, 0, 101, 9001, 501, 1)}, {makeOrg(1, 1)});
    AiGroup g;
    g.active = true;
    g.phase0 = {0};
    auto order = emitArmForUnit(f.state, 0, 0, g, AiGroupOrder::kNone, makeUnitTypes(), makeWeapons());
    CHECK_FALSE(order.has_value());
}

// ---------------------------------------------------------------------
// Pure tactics helpers, tested directly
// ---------------------------------------------------------------------

TEST_CASE("countEnemiesWithinRange / shouldDigInInstead [RE ai.md, fully pinned]") {
    Fixture f = makeFixture(
        {makeAiUnit(1000, 0, 101, 9001, 501, 1), makeAiUnit(2000, 1, 101, 9001, 501, 2),  // adjacent-ish (same hex encoding col=1,row=1 vs col=1,row=1... use distinct)
         makeAiUnit(2001, 1, 9999, 9001, 501, 2)},
        {makeOrg(1, 1), makeOrg(2, 2)});
    // Unit 0 (side 0) at hex 101; enemy unit 1 (index depends on placement
    // order) is also at 101 -- distance 0, well within any radius.
    CHECK(countEnemiesWithinRange(f.state, 0, 101, 0) >= 1);
    CHECK(shouldDigInInstead(f.state, 0));  // an enemy at distance 0 <= 2
}

TEST_CASE("bestAdjacentAttackHex never returns a hex already at the 2-unit "
          "stacking cap [RE ai.md movement.h stacking gate]") {
    Fixture f = makeFixture(
        {makeAiUnit(1000, 0, 101, 9001, 501, 1), makeAiUnit(2000, 1, 9999, 9001, 501, 2)},
        {makeOrg(1, 1), makeOrg(2, 2)});
    const int hex = bestAdjacentAttackHex(f.state, 0, makeWeapons());
    CHECK(f.state.unitsAt(hex).size() < 2);
}

TEST_CASE("repositionTargetForClass's pinned default returns the unit's own "
          "current hex [RE ai.md, non-HQ/Engineer default]") {
    Fixture f = makeFixture({makeAiUnit(1000, 0, 101, 9001, 501, 1)}, {makeOrg(1, 1)});
    CHECK(repositionTargetForClass(f.state, 0, makeUnitTypes()) == 101);
}

// --- aiShouldCharge (Stage 11 Task 6, orders.md "AI verdict", `FUN_004373d0`) ---
//
// Every fixture below is idx0 (attacker, side 0, hex 101) vs idx1 (defender,
// side 1, hex 102) -- aiShouldCharge only ever reads `targetHexId`'s own
// occupants, never adjacency/range, so the two hexes need not be adjacent
// for this pure-function coverage (the shell layer's own melee-eligibility
// gate, battle_screen_input.cpp, is what restricts real callers to an
// adjacent enemy). Both units weapon 501 (melee, Range=0, Power=50 --
// makeWeapons()'s own table): weaponTerm reduces to a flat `0.5`, and with
// stat7=stat8=100 (f(100)=1.0 exactly, gamedata/roster.cpp's own
// organizationStrength) `strength == men` exactly, so
// `unitFireEstimate == round(men * 0.5 * 3.10) == round(men * 1.55)` for
// every non-cavalry unit here -- hand-derivable without any rounding
// surprises except where a fixture deliberately lands on a `.5`/`.75` tie.

TEST_CASE("[RE 004373d0] aiShouldCharge: supply<4 gates to false") {
    Fixture f = makeFixture({makeAiUnit(1000, 0, 101, 9001, 501, 1, /*men=*/100),
                             makeAiUnit(2000, 1, 102, 9001, 501, 2, /*men=*/100)},
                            {makeOrg(1, 1), makeOrg(2, 2)});
    f.state.units[0].supply = 3;
    f.state.units[0].stat7 = f.state.units[0].stat8 = f.state.units[0].stat9 = 100;
    // A starved defender opens the next decision path; equal forces would
    // still refuse on ratio after deleting the supply guard.
    f.state.units[1].supply = 0;
    f.state.units[1].stat7 = f.state.units[1].stat8 = f.state.units[1].stat9 = 100;
    CHECK_FALSE(aiShouldCharge(f.state, 0, 102, makeUnitTypes(), makeWeapons(), kBeginner));
    f.state.units[0].supply = 4;
    CHECK(aiShouldCharge(f.state, 0, 102, makeUnitTypes(), makeWeapons(), kBeginner));
}

TEST_CASE("[RE 004373d0/00465370] aiShouldCharge: a defender fire estimate <1 gates to true "
         "unconditionally") {
    Fixture f = makeFixture({makeAiUnit(1000, 0, 101, 9001, 501, 1, /*men=*/100),
                             makeAiUnit(2000, 1, 102, 9001, 501, 2, /*men=*/100)},
                            {makeOrg(1, 1), makeOrg(2, 2)});
    f.state.units[0].supply = 8;
    f.state.units[0].stat7 = f.state.units[0].stat8 = f.state.units[0].stat9 = 100;
    f.state.units[1].supply = 0;  // unitFireEstimate's own supply==0 gate -> def == 0 < 1
    f.state.units[1].stat7 = f.state.units[1].stat8 = f.state.units[1].stat9 = 100;
    // A positive own estimate divided by zero would still pass the later
    // ratio gate if def<1 were removed. Power0 makes own0 while supply8,
    // alive infantry and the occupied target keep the other gates open.
    auto weapons = makeWeapons();
    weapons.rows[0][size_t(findColumn(weapons, "Power"))] = "0";
    REQUIRE(f.state.units[0].men == 100);
    REQUIRE(f.state.units[1].men == 100);
    REQUIRE(unitFireEstimate(f.state, 0, makeUnitTypes(), weapons, kBeginner) == 0);
    REQUIRE(hexFireEstimate(f.state, 1, makeUnitTypes(), weapons, kBeginner) == 0);
    CHECK(aiShouldCharge(f.state, 0, 102, makeUnitTypes(), weapons, kBeginner));
}

TEST_CASE("[RE 004373d0] aiShouldCharge: mounted cavalry (class 5, formation 0) gates to true "
         "regardless of the own/def ratio") {
    // Deliberately a WEAK attacker (men=10) against a STRONG defender
    // (men=1000, own/def ~ 0.01, nowhere near >4.0) -- isolates the mounted-
    // cavalry arm from the ratio arm. NOTE this is `formation==0` -- the
    // OPPOSITE value `applyMountedLongRangeScale`'s own class==5 mounted-
    // scale check uses (`formation==1`, combat.h's own citation); see
    // ai_planner.h's own citation on this raw-bytes discrepancy.
    Fixture f = makeFixture({makeAiUnit(1000, 0, 101, 9005, 501, 1, /*men=*/10),  // 9005 = Cavalry, class 5
                             makeAiUnit(2000, 1, 102, 9001, 501, 2, /*men=*/1000)},
                            {makeOrg(1, 1), makeOrg(2, 2)});
    f.state.units[0].supply = 8;
    f.state.units[0].stat7 = f.state.units[0].stat8 = f.state.units[0].stat9 = 100;
    f.state.units[0].formation = 0;
    f.state.units[1].supply = 8;
    f.state.units[1].stat7 = f.state.units[1].stat8 = f.state.units[1].stat9 = 100;
    CHECK(aiShouldCharge(f.state, 0, 102, makeUnitTypes(), makeWeapons(), kBeginner));
}

TEST_CASE("[RE 004373d0] aiShouldCharge: own/def ratio > 4.0 gates to true") {
    // own = round(100*1.55) = 155; def = round(24*1.55) = round(37.2) = 37;
    // ratio = 155/37 = 4.189... > 4.0.
    Fixture f = makeFixture({makeAiUnit(1000, 0, 101, 9001, 501, 1, /*men=*/100),
                             makeAiUnit(2000, 1, 102, 9001, 501, 2, /*men=*/24)},
                            {makeOrg(1, 1), makeOrg(2, 2)});
    f.state.units[0].supply = 8;
    f.state.units[0].stat7 = f.state.units[0].stat8 = f.state.units[0].stat9 = 100;
    f.state.units[1].supply = 8;
    f.state.units[1].stat7 = f.state.units[1].stat8 = f.state.units[1].stat9 = 100;
    CHECK(aiShouldCharge(f.state, 0, 102, makeUnitTypes(), makeWeapons(), kBeginner));
}

TEST_CASE("[RE 004373d0] aiShouldCharge: own/def ratio just under 4.0 gates to false "
         "[mutation: > vs >=]") {
    // own = round(100*1.55) = 155; def = round(25*1.55) = round(38.75) = 39;
    // ratio = 155/39 = 3.974... < 4.0 -- deliberately close to the boundary.
    Fixture f = makeFixture({makeAiUnit(1000, 0, 101, 9001, 501, 1, /*men=*/100),
                             makeAiUnit(2000, 1, 102, 9001, 501, 2, /*men=*/25)},
                            {makeOrg(1, 1), makeOrg(2, 2)});
    f.state.units[0].supply = 8;
    f.state.units[0].stat7 = f.state.units[0].stat8 = f.state.units[0].stat9 = 100;
    f.state.units[1].supply = 8;
    f.state.units[1].stat7 = f.state.units[1].stat8 = f.state.units[1].stat9 = 100;
    CHECK_FALSE(aiShouldCharge(f.state, 0, 102, makeUnitTypes(), makeWeapons(), kBeginner));
    // Retain the under-boundary vector, then isolate > from >= at equality.
    // With stats100 and Power50, round(men * 1.55) gives124 and31.
    f.state.units[0].men = f.state.units[0].origMen = 80;
    f.state.units[1].men = f.state.units[1].origMen = 20;
    REQUIRE(unitFireEstimate(f.state, 0, makeUnitTypes(), makeWeapons(), kBeginner) == 124);
    REQUIRE(hexFireEstimate(f.state, 1, makeUnitTypes(), makeWeapons(), kBeginner) == 31);
    CHECK_FALSE(aiShouldCharge(f.state, 0, 102, makeUnitTypes(), makeWeapons(), kBeginner));
}

// ---------------------------------------------------------------------
// Wave 8 Task H: the real per-arm scorers [RE FUN_004369e0/FUN_00436e90/
// FUN_00436c90/FUN_00436910]. Every score below is HAND-COMPUTED against
// the exact ported formula (ai_planner.cpp's own citations) -- a wrong
// coefficient, sign, or gate anywhere in the term produces a different
// exact number, so these are their own mutation teeth without a separate
// flip/drop pass.
// ---------------------------------------------------------------------

TEST_CASE("scoreFriendlyHex (melee): distance + morale*weight + VP terms "
          "(unowned gate) + natural*6, hand-computed [RE FUN_004369e0]") {
    Fixture f = makeFixture({makeAiUnit(1000, 0, 101, 9001, 501, 1)}, {makeOrg(1, 1)});
    ScenarioMap map = makeAiMap();
    findHex(map, 101)->list8 = {4, 6};  // side0=4 (own), side1=6 (other)
    const TileInfoTable tileInfo = makeAiTileInfo();
    const TerrFxTable terrFx = makeAiTerrFx(/*cls=*/1, /*move=*/5, /*prepared=*/9, /*natural=*/3, /*morale=*/2);
    const TransFxTable transFx = makeAiTransFx();
    AiMapContext ctx{&map, &tileInfo, &terrFx, &transFx};
    AiPrefs prefs;
    prefs.defensiveMoraleWeight = 15;
    prefs.defensiveVpWeight = 10;

    // hex101 unowned (not in vpOwner) -> VP gate fires. dist=0 (candidate ==
    // own hex): 10/(0+1)=10; +15*2=30 -> 40; +VP(other=6)*5 + VP(own=4)*10 =
    // 30+40=70 -> 110; +natural*6=18 -> 128. No neighbor structure (uniform
    // grass map) -> +0.
    CHECK(scoreFriendlyHex(f.state, 0, 101, makeUnitTypes(), makeWeapons(), prefs, ctx) == 128);
}

TEST_CASE("scoreFriendlyHex (melee): a SUPPLY hex skips the VP term entirely; the owner byte is not read "
          "[RE 004369e0 436b02..436b19, .MHX field 18, #77, mutation tooth]") {
    Fixture f = makeFixture({makeAiUnit(1000, 0, 101, 9001, 501, 1)}, {makeOrg(1, 1)});
    f.state.vpOwner[101] = 0;  // owned -- the SAME hex the unit stands on
    ScenarioMap map = makeAiMap();
    findHex(map, 101)->list8 = {4, 6};
    findHex(map, 101)->list18 = {0, 1};  // the other side's supply hex: the sum gate, not a per-side one
    const TileInfoTable tileInfo = makeAiTileInfo();
    const TerrFxTable terrFx = makeAiTerrFx(1, 5, 9, 3, 2);
    const TransFxTable transFx = makeAiTransFx();
    AiMapContext ctx{&map, &tileInfo, &terrFx, &transFx};
    AiPrefs prefs;
    prefs.defensiveMoraleWeight = 15;
    prefs.defensiveVpWeight = 10;

    // Same as above MINUS the 70-point VP term: 10 + 30 + 18 = 58.
    CHECK(scoreFriendlyHex(f.state, 0, 101, makeUnitTypes(), makeWeapons(), prefs, ctx) == 58);
    // Owned but not a supply hex: the term is back (128, the unowned case above).
    findHex(map, 101)->list18 = {0, 0};
    CHECK(scoreFriendlyHex(f.state, 0, 101, makeUnitTypes(), makeWeapons(), prefs, ctx) == 128);
}

TEST_CASE("scoreFriendlyHex (melee): Morale<0 gates to 0 [RE FUN_004369e0, "
          "mutation tooth]") {
    Fixture f = makeFixture({makeAiUnit(1000, 0, 101, 9001, 501, 1)}, {makeOrg(1, 1)});
    ScenarioMap map = makeAiMap();
    const TileInfoTable tileInfo = makeAiTileInfo();
    const TerrFxTable terrFx = makeAiTerrFx(1, /*move=*/5, 0, 0, /*morale=*/-1);
    const TransFxTable transFx = makeAiTransFx();
    AiMapContext ctx{&map, &tileInfo, &terrFx, &transFx};
    CHECK(scoreFriendlyHex(f.state, 0, 101, makeUnitTypes(), makeWeapons(), AiPrefs{}, ctx) == 0);
}

TEST_CASE("scoreFriendlyHex (melee): Move<1 gates to 0 [RE FUN_004369e0, "
          "mutation tooth]") {
    Fixture f = makeFixture({makeAiUnit(1000, 0, 101, 9001, 501, 1)}, {makeOrg(1, 1)});
    ScenarioMap map = makeAiMap();
    const TileInfoTable tileInfo = makeAiTileInfo();
    const TerrFxTable terrFx = makeAiTerrFx(1, /*move=*/0, 0, 0, /*morale=*/0);
    const TransFxTable transFx = makeAiTransFx();
    AiMapContext ctx{&map, &tileInfo, &terrFx, &transFx};
    CHECK(scoreFriendlyHex(f.state, 0, 101, makeUnitTypes(), makeWeapons(), AiPrefs{}, ctx) == 0);
}

TEST_CASE("hexHasNeighborStructure: requires BOTH a gate bit (0x20|0x40) AND "
          "a structure bit on the SAME neighbor -- either alone is false "
          "[RE FUN_00437120/FUN_00437190, mutation tooth]") {
    ScenarioMap map = makeAiMap();
    const TileInfoTable tileInfo = makeAiTileInfo();
    const int center = 404;  // col4,row4 -- interior hex, all 6 neighbors on-board
    const auto [nc, nr] = hexNeighbors(4, 4)[0];
    const int neighborHex = nc * 100 + nr;

    // Neither bit: false.
    CHECK_FALSE(hexHasNeighborStructure({&map, &tileInfo, nullptr, nullptr}, center));

    // Gate bit only (0x20), no structure bit: still false.
    {
        std::string tsv =
            "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
            "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
            "1\t1\tGrass\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n"
            "2\t32\tGateOnly\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";
        const TileInfoTable ti2 =
            parseTileInfo(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TILEINFO.TXT");
        rules_test::setHexTerrain(*findHex(map, neighborHex), 2, ti2);  // Lane D: u2 = 32
        CHECK_FALSE(hexHasNeighborStructure({&map, &ti2, nullptr, nullptr}, center));

        // Structure bit only (0x100), no gate bit: still false.
        std::string tsv2 =
            "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
            "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
            "1\t1\tGrass\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n"
            "2\t256\tStructOnly\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";
        const TileInfoTable ti3 =
            parseTileInfo(reinterpret_cast<const uint8_t*>(tsv2.data()), tsv2.size(), "TILEINFO.TXT");
        rules_test::setHexTerrain(*findHex(map, neighborHex), 2, ti3);  // u2 = 256
        CHECK_FALSE(hexHasNeighborStructure({&map, &ti3, nullptr, nullptr}, center));

        // BOTH bits (0x20|0x100=288) on the SAME neighbor: true.
        std::string tsv3 =
            "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
            "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
            "1\t1\tGrass\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n"
            "2\t288\tBoth\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";
        const TileInfoTable ti4 =
            parseTileInfo(reinterpret_cast<const uint8_t*>(tsv3.data()), tsv3.size(), "TILEINFO.TXT");
        rules_test::setHexTerrain(*findHex(map, neighborHex), 2, ti4);  // u2 = 288
        CHECK(hexHasNeighborStructure({&map, &ti4, nullptr, nullptr}, center));
    }
}

TEST_CASE("scoreFriendlyHex delegates to the ranged formula when weapon "
          "Range>1 [RE FUN_004369e0's own internal dispatch, NOT a caller-"
          "side class switch]") {
    // Artillery (class 7), weapon 505 (Range 5).
    Fixture f = makeFixture(
        {makeAiUnit(1000, 0, 101, 9007, 505, 1), makeAiUnit(2000, 1, 102, 9001, 501, 2),
         makeAiUnit(2001, 1, 100, 9001, 501, 2)},
        {makeOrg(1, 1), makeOrg(2, 2)});
    ScenarioMap map = makeAiMap();
    const TileInfoTable tileInfo = makeAiTileInfo();
    const TerrFxTable terrFx = makeAiTerrFx(/*cls=*/7, /*move=*/9, /*prepared=*/7, /*natural=*/2, /*morale=*/1);
    const TransFxTable transFx = makeAiTransFx();
    AiMapContext ctx{&map, &tileInfo, &terrFx, &transFx};
    AiPrefs prefs;
    prefs.defensiveMoraleWeight = 15;

    // 2 enemies at hex distance 1 from the candidate (== the unit's own hex,
    // dist=0) -- within weapon range 5 (firing richness=2), NOT within the
    // (2,7) standoff band (nearestEnemyDist=1). ((0+2*5)*2+7)*5 = (20+7)*5=
    // 135... wait: (0+2*5)*2=20; +prepared(7)=27; *5=135; +morale*W=1*15=15
    // ->150; +natural*6=12 ->162; +5/(0+1)=5 ->167. No standoff bonus.
    CHECK(scoreFriendlyHex(f.state, 0, 101, makeUnitTypes(), makeWeapons(), prefs, ctx) == 167);
}

TEST_CASE("scoreFriendlyHex ranged: the +100/dist stand-off bonus fires only "
          "when the unit's OWN current hex sits 3-6 hexes from the nearest "
          "enemy [RE FUN_00436e90]") {
    // Enemy at hex 105 -- same column as the unit's hex 101, hex distance
    // |5-1|=4 (combat.cpp's own axial formula: same-column moves are a
    // plain row difference), inside the (2,7) band.
    Fixture f = makeFixture({makeAiUnit(1000, 0, 101, 9007, 505, 1), makeAiUnit(2000, 1, 105, 9001, 501, 2)},
                            {makeOrg(1, 1), makeOrg(2, 2)});
    ScenarioMap map = makeAiMap();
    const TileInfoTable tileInfo = makeAiTileInfo();
    const TerrFxTable terrFx = makeAiTerrFx(7, 9, 7, 2, 1);
    const TransFxTable transFx = makeAiTransFx();
    AiMapContext ctx{&map, &tileInfo, &terrFx, &transFx};
    AiPrefs prefs;
    prefs.defensiveMoraleWeight = 15;

    // Candidate hex 601 (col6,row1): distance from the enemy (105) is 6 (out
    // of weapon range 5 -- firing richness=0), distance from the unit's own
    // hex (101) is 5. ((0+0)*2+7)*5=35; +15 (morale) ->50; +12 (natural)
    // ->62; +5/(5+1)=0 ->62. Standoff: nearestEnemyDist-from-OWN-hex=4, in
    // (2,7) -> +100/4=25. Total 87.
    CHECK(scoreFriendlyHex(f.state, 0, 601, makeUnitTypes(), makeWeapons(), prefs, ctx) == 87);
}

TEST_CASE("scoreFriendlyHex ranged: stand-off band boundary, all four edges "
          "hand-computed [RE FUN_00436e90, mutation tooth on the 2<d<7 "
          "boundary]. Scored at the unit's own hex (dist=0 to the candidate) "
          "so the ONLY things that vary between sub-cases are firing "
          "richness (enemy within weapon range 5 of the candidate) and the "
          "stand-off bonus (enemy 2<d<7 from the unit's own hex) -- both "
          "measured off the SAME enemy placement here, since candidate == "
          "own hex.") {
    ScenarioMap map = makeAiMap();
    const TileInfoTable tileInfo = makeAiTileInfo();
    const TerrFxTable terrFx = makeAiTerrFx(7, 9, 0, 0, 0);  // move=9, prepared=natural=morale=0
    const TransFxTable transFx = makeAiTransFx();
    const AiMapContext ctx{&map, &tileInfo, &terrFx, &transFx};

    auto scoreAtDistance = [&](int enemyHex) {
        Fixture f = makeFixture(
            {makeAiUnit(1000, 0, 101, 9007, 505, 1), makeAiUnit(2000, 1, enemyHex, 9001, 501, 2)},
            {makeOrg(1, 1), makeOrg(2, 2)});
        return scoreFriendlyHex(f.state, 0, 101, makeUnitTypes(), makeWeapons(), AiPrefs{}, ctx);
    };

    // dist=2 (hex103, just below the band): firingRichness=1 (2<=range 5),
    // ((0+5)*2+0)*5=50; +5/(0+1)=5 -> 55. No stand-off bonus (2 is NOT >2).
    CHECK(scoreAtDistance(103) == 55);
    // dist=3 (hex104, just inside): same firingRichness/base=55; stand-off
    // bonus 100/3=33 -> 88.
    CHECK(scoreAtDistance(104) == 88);
    // dist=6 (hex107, just inside): firingRichness=0 (6>range 5),
    // (0+0)*5=0; +5 -> 5; stand-off bonus 100/6=16 -> 21.
    CHECK(scoreAtDistance(107) == 21);
    // dist=7 (hex108, just above): firingRichness=0, base=5. No stand-off
    // bonus (7 is NOT <7).
    CHECK(scoreAtDistance(108) == 5);
}

TEST_CASE("scoreEngineerHex: Attack strategy, the two independent flag "
          "checks (0x80000 own-flag test, 0x40 structure-complete test) "
          "[RE FUN_00436c90]") {
    // Candidate is hex 102 (dist=1 from the unit's own hex 101), NOT the
    // unit's own hex -- scoring the unit's own occupied hex would always
    // read `hexEmpty=false` (it's occupied by the SCORING unit itself),
    // masking every bonus this test exists to exercise.
    Fixture f = makeFixture({makeAiUnit(1000, 0, 101, 9002, 501, 1)}, {makeOrg(1, 1)});
    const TileInfoTable tileInfo = makeAiTileInfo();

    // hasDirectStruct(0x100) + 0x80000 set, hex empty, Attack(0):
    // base 10/(1+1)=5, + 0x96(150) = 155. No 0x40 -> the return-early +300
    // branch does not fire.
    {
        ScenarioMap map = makeAiMap();
        std::string tsv =
            "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
            "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
            "2\t" + std::to_string(0x100 | 0x80000) +
            "\tX\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";
        const TileInfoTable ti =
            parseTileInfo(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TILEINFO.TXT");
        rules_test::setHexTerrain(*findHex(map, 102), 2, ti);  // Lane D: u2 = tile 2's mask
        CHECK(scoreEngineerHex(f.state, 0, 102, /*globalStrategy=*/0, {&map, &ti, nullptr, nullptr}) == 155);
    }
    // hasDirectStruct(0x100) + 0x40 set (no 0x80000), hex empty, Attack(0):
    // the structure-complete branch returns base(5)+300=305 -- the 0x80000
    // branch never contributes (condition false).
    {
        ScenarioMap map = makeAiMap();
        std::string tsv =
            "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
            "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
            "2\t" + std::to_string(0x100 | 0x40) +
            "\tX\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";
        const TileInfoTable ti =
            parseTileInfo(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TILEINFO.TXT");
        rules_test::setHexTerrain(*findHex(map, 102), 2, ti);  // Lane D: u2 = tile 2's mask
        CHECK(scoreEngineerHex(f.state, 0, 102, /*globalStrategy=*/0, {&map, &ti, nullptr, nullptr}) == 305);
    }
}

TEST_CASE("scoreEngineerHex: Defend strategy inverts the 0x80000 test versus "
          "Attack [RE FUN_00436c90, mutation tooth: the two strategy arms "
          "test OPPOSITE polarities on the SAME flag]") {
    Fixture f = makeFixture({makeAiUnit(1000, 0, 101, 9002, 501, 1)}, {makeOrg(1, 1)});
    ScenarioMap map = makeAiMap();
    // hasDirectStruct(0x100) only -- no 0x80000, no 0x40.
    std::string tsv =
        "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
        "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
        "2\t256\tX\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";
    const TileInfoTable ti =
        parseTileInfo(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TILEINFO.TXT");
    rules_test::setHexTerrain(*findHex(map, 102), 2, ti);  // Lane D: u2 = tile 2's mask
    const AiMapContext ctx{&map, &ti, nullptr, nullptr};

    // Defend(1): 0x80000 is CLEAR -> condition (mask&0x80000==0) is TRUE ->
    // base(5)+150=155.
    CHECK(scoreEngineerHex(f.state, 0, 102, /*globalStrategy=*/1, ctx) == 155);
    // Attack(0): the SAME clear 0x80000 makes the Attack condition
    // (mask&0x80000!=0) FALSE -> no bonus, no 0x40 either -> base(5) only.
    CHECK(scoreEngineerHex(f.state, 0, 102, /*globalStrategy=*/0, ctx) == 5);
}

TEST_CASE("scoreEngineerHex: no direct structure flag at all -> base score "
          "only, regardless of the other flags [RE FUN_00436c90, mutation "
          "tooth on the hasDirectStruct gate]") {
    Fixture f = makeFixture({makeAiUnit(1000, 0, 101, 9002, 501, 1)}, {makeOrg(1, 1)});
    ScenarioMap map = makeAiMap();
    std::string tsv =
        "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
        "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
        "2\t" + std::to_string(0x80000 | 0x40) +
        "\tX\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";
    const TileInfoTable ti =
        parseTileInfo(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TILEINFO.TXT");
    rules_test::setHexTerrain(*findHex(map, 102), 2, ti);  // Lane D: u2 = tile 2's mask
    const AiMapContext ctx{&map, &ti, nullptr, nullptr};
    CHECK(scoreEngineerHex(f.state, 0, 102, 0, ctx) == 5);
    CHECK(scoreEngineerHex(f.state, 0, 102, 1, ctx) == 5);
}

TEST_CASE("scoreAttackTargetHex: VP terms (x3 opposing/x5 own) + distance, "
          "divided by nearby-enemy count when positive [RE FUN_00436910]") {
    Fixture f = makeFixture({makeAiUnit(1000, 0, 101, 9001, 501, 1)}, {makeOrg(1, 1)});
    ScenarioMap map = makeAiMap();
    findHex(map, 101)->list8 = {4, 6};  // side0(own)=4, side1(other)=6
    const TileInfoTable tileInfo = makeAiTileInfo();
    const AiMapContext ctx{&map, &tileInfo, nullptr, nullptr};

    // No nearby enemies: 6*3 + 4*5 + 100/(0+1) = 18+20+100 = 138.
    CHECK(scoreAttackTargetHex(f.state, 0, 101, ctx) == 138);
}

TEST_CASE("scoreAttackTargetHex: the risk division property -- a rich hex "
          "surrounded by MORE nearby enemies scores LOWER than the SAME rich "
          "hex surrounded by fewer, all else equal [RE FUN_00436910's own "
          "divide-by-nearby-enemy-count, the property case 0xc's combinator "
          "relies on to prefer weakly- over heavily-held rich hexes]") {
    ScenarioMap map = makeAiMap();
    findHex(map, 101)->list8 = {4, 6};
    const TileInfoTable tileInfo = makeAiTileInfo();
    const AiMapContext ctx{&map, &tileInfo, nullptr, nullptr};

    Fixture lightlyHeld = makeFixture(
        {makeAiUnit(1000, 0, 101, 9001, 501, 1), makeAiUnit(2000, 1, 102, 9001, 501, 2)},
        {makeOrg(1, 1), makeOrg(2, 2)});
    Fixture heavilyHeld = makeFixture(
        {makeAiUnit(1000, 0, 101, 9001, 501, 1), makeAiUnit(2000, 1, 102, 9001, 501, 2),
         makeAiUnit(2001, 1, 100, 9001, 501, 2)},
        {makeOrg(1, 1), makeOrg(2, 2)});

    const int lightScore = scoreAttackTargetHex(lightlyHeld.state, 0, 101, ctx);
    const int heavyScore = scoreAttackTargetHex(heavilyHeld.state, 0, 101, ctx);
    CHECK(lightScore == 138 / 1);   // 1 nearby enemy
    CHECK(heavyScore == 138 / 2);   // 2 nearby enemies
    CHECK(heavyScore < lightScore);
}

// ---------------------------------------------------------------------
// Wave 8 Task H: the three candidate gatherers [RE FUN_00437bb0/00437520/
// 00437e60] -- radii, filters, caps read directly off each body.
// ---------------------------------------------------------------------

TEST_CASE("findNearbyFriendlyHexes: within radius, friendly-or-empty only "
          "-- excludes enemy-occupied, excludes out-of-radius [RE FUN_00437bb0]") {
    const int enemyHex = 102;
    const int friendlyHex = 201;
    Fixture f = makeFixture(
        {makeAiUnit(1000, 0, 101, 9001, 501, 1), makeAiUnit(2000, 1, enemyHex, 9001, 501, 2),
         makeAiUnit(1001, 0, friendlyHex, 9001, 501, 1)},
        {makeOrg(1, 1), makeOrg(2, 2)});
    const auto hexes = findNearbyFriendlyHexes(f.state, 0, 101, 1, makeAiMap());
    CHECK(std::find(hexes.begin(), hexes.end(), 100) == hexes.end());  // odd column, top row
    CHECK(std::find(hexes.begin(), hexes.end(), friendlyHex) != hexes.end());  // friendly-occupied: included
    CHECK(std::find(hexes.begin(), hexes.end(), enemyHex) == hexes.end());     // enemy-occupied: excluded
    CHECK(std::find(hexes.begin(), hexes.end(), 101) != hexes.end());  // own (empty of OTHER units): included
    CHECK(std::find(hexes.begin(), hexes.end(), 108) == hexes.end());  // hex distance 7: well out of radius 1
}

TEST_CASE("Supply objectives use the first admitted column, then row, and 99999 on failure", "[objective117]") {
    Fixture f = makeFixture({makeAiUnit(1000, 1, 702, 9001, 501, 1)}, {makeOrg(1, 1)});
    ScenarioMap map = makeAiMap();
    const auto tileInfo = makeAiTileInfo();
    auto terrFx = makeAiTerrFx(1, 5, 0, 0, 0);
    const auto transFx = makeAiTransFx();
    const AiMapContext ctx{&map, &tileInfo, &terrFx, &transFx};
    const auto pick = [&] { return findOwnedObjectiveHex(f.state, 0, makeUnitTypes(), ctx); };
    CHECK(pick() == 99999);
    for (int id : {108, 201, 702}) {
        findHex(map, id)->list18 = {0, 1};
        f.state.setVpPair(id, {0, 3});
    }
    CHECK(pick() == 108);  // last row, farther than 201 or the unit's own hex
    findHex(map, 108)->u2 = 0;
    CHECK(pick() == 201);
    f.state.setVpPair(201, {0, 0});
    CHECK(pick() == 702);
    terrFx = makeAiTerrFx(1, 20, 0, 0, 0);
    CHECK(pick() == 99999);  // Flee is still 3
}

TEST_CASE("00437520 includes occupied enemy objectives in scan order", "[objective117]") {
    ScenarioMap map = makeAiMap();
    findHex(map, 201)->list8 = {3, 2};  // VP-bearing
    findHex(map, 202)->list8 = {3, 2};  // VP-bearing but occupied
    findHex(map, 203)->list8 = {0, 0};  // zero VP
    const AiMapContext ctx{&map, nullptr, nullptr, nullptr};

    Fixture f = makeFixture(
        {makeAiUnit(1000, 0, 101, 9001, 501, 1), makeAiUnit(2000, 1, 202, 9001, 501, 2)},
        {makeOrg(1, 1), makeOrg(2, 2)});
    f.state.vpOwner[201] = 1;  // enemy-owned, VP>0, empty -- a real candidate
    f.state.vpOwner[202] = 1;  // enemy-owned, VP>0, occupied
    f.state.vpOwner[203] = 1;  // enemy-owned, but VP==0 -- excluded
    f.state.vpOwner[204] = 0;  // OWNED BY ME -- excluded regardless of VP
    findHex(map, 204)->list8 = {3, 2};

    const auto hexes = findWeakEnemyObjectiveHexes(f.state, 0, ctx);
    CHECK(std::find(hexes.begin(), hexes.end(), 201) != hexes.end());
    CHECK(hexes == std::vector<int>{201, 202});
    CHECK(std::find(hexes.begin(), hexes.end(), 203) == hexes.end());
    CHECK(std::find(hexes.begin(), hexes.end(), 204) == hexes.end());
}

// #77 (00437520 437575..437596, pins-77.md R5): the scan walks the map, not the owner entries. An
// unowned VP hex is a candidate (owner 2 != side), a supply hex of either side is not, an own VP hex is
// not, and the result is in column-major order.
TEST_CASE("findWeakEnemyObjectiveHexes: unowned VP hexes pass, supply hexes do not, column-major (#77)") {
    ScenarioMap map = makeAiMap();
    findHex(map, 305)->list8 = {0, 4};  // unowned: candidate
    findHex(map, 302)->list8 = {4, 0};  // unowned: candidate, earlier in the scan than 305
    findHex(map, 204)->list8 = {4, 4};  // enemy-owned but side 0's supply hex: excluded
    findHex(map, 204)->list18 = {1, 0};
    findHex(map, 206)->list8 = {4, 4};  // unowned, side 1's supply hex: excluded
    findHex(map, 206)->list18 = {0, 1};
    findHex(map, 207)->list8 = {4, 4};  // own VP hex: excluded
    const AiMapContext ctx{&map, nullptr, nullptr, nullptr};
    Fixture f = makeFixture({makeAiUnit(1000, 0, 101, 9001, 501, 1)}, {makeOrg(1, 1)});
    f.state.vpOwner[204] = 1;
    f.state.vpOwner[207] = 0;
    CHECK(findWeakEnemyObjectiveHexes(f.state, 0, ctx) == std::vector<int>{302, 305});
}

// 00437520 tests each cell with 00475620 (43755c): col <= W-2, row <= H-2, and row >= 1 on odd columns.
TEST_CASE("findWeakEnemyObjectiveHexes: cells 00475620 rejects are skipped (#77)") {
    ScenarioMap map = makeAiMap();  // 9x9
    for (int hex : {300, 302, 800, 208, 200}) findHex(map, hex)->list8 = {4, 4};
    const AiMapContext ctx{&map, nullptr, nullptr, nullptr};
    Fixture f = makeFixture({makeAiUnit(1000, 0, 101, 9001, 501, 1)}, {makeOrg(1, 1)});
    // 300: odd column, row 0. 800: last column. 208: last row. 200 (even column, row 0) and 302 pass.
    CHECK(findWeakEnemyObjectiveHexes(f.state, 0, ctx) == std::vector<int>{200, 302});
}

TEST_CASE("findNearbyEnemyUnits: within radius, enemy side, alive only "
          "[RE FUN_00437e60]") {
    Fixture f = makeFixture(
        {makeAiUnit(1000, 0, 101, 9001, 501, 1), makeAiUnit(2000, 1, 102, 9001, 501, 2),  // alive enemy, near
         makeAiUnit(2001, 1, 108, 9001, 501, 2, /*men=*/0),  // dead enemy, near -- excluded
         makeAiUnit(2002, 1, 900, 9001, 501, 2),             // far enemy -- out of radius
         makeAiUnit(1001, 0, 103, 9001, 501, 1)},            // friendly, near -- wrong side
        {makeOrg(1, 1), makeOrg(2, 2)});
    const auto idx = findNearbyEnemyUnits(f.state, 0, 101, /*radius=*/2);
    REQUIRE(idx.size() == 1);
    CHECK(f.state.units[size_t(idx[0])].hexId == 102);
}

// ---------------------------------------------------------------------
// Wave 8 Task H: arm-level wiring -- the emission table's real targeting
// (supersedes the old "smallest approximation" uniform combat-line alias).
// ---------------------------------------------------------------------

TEST_CASE("emitArmForUnit: decision-value 8 (Engineer, class 2) routes "
          "through scoreEngineerHex and seeks a structure-flagged hex over a "
          "plain one [RE ai.md: 'ai_DrlAssignBestScoredHex ... or "
          "FUN_00436c90 for class-2/Engineer']") {
    Fixture f = makeFixture({makeAiUnit(1000, 0, 101, 9002, 501, 1)}, {makeOrg(1, 1)});
    ScenarioMap map = makeAiMap();
    std::string tsv =
        "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
        "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
        "1\t1\tGrass\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n"
        "2\t" + std::to_string(0x100 | 0x40) +
        "\tStruct\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";
    const TileInfoTable tileInfo =
        parseTileInfo(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TILEINFO.TXT");
    rules_test::setHexTerrain(*findHex(map, 102), 2, tileInfo);  // Lane D: u2 = tile 2's mask
    const AiMapContext ctx{&map, &tileInfo, nullptr, nullptr};

    AiGroup g;
    g.active = true;
    g.phase0 = {0};
    g.objectiveHex = 101;
    AiTargetUsage usage;
    // globalStrategy=0 (Attack): hex 102's own 0x40 bit returns score+300,
    // dwarfing every plain grass candidate's own base-only score.
    auto order = emitArmForUnit(f.state, 0, 0, g, /*decisionValue=*/8, makeUnitTypes(), makeWeapons(),
                                AiPrefs{}, ctx, /*globalStrategy=*/0, &usage);
    REQUIRE(order.has_value());
    CHECK(order->action == AiAction::kMoveToScoredHex);
    CHECK(order->targetHex == 102);
}

// NOTE on a property this port's own re-derivation DISPROVED (worth
// recording, not just silently dropping): the stand-off bonus (+100/d) is
// computed from the SCORING UNIT's OWN current hex vs. the nearest enemy's
// current hex [RE FUN_00436e90: `FUN_00434080(currentHex, nearestEnemy.
// currentHex)`] -- it does NOT vary by candidate hex at all. It is therefore
// a CONSTANT added identically to every one of a unit's own candidates this
// call, and can never influence WHICH candidate wins (adding the same
// constant to every option never changes the argmax) -- only whether the
// unit's own CURRENT score (compared across separate calls/units) is higher
// or lower. The scorer-level test above ("the +100/dist stand-off bonus
// fires only when...") already covers that real, per-unit-absolute-score
// property directly; testing for "the chosen candidate sits in the band" at
// the arm/combinator level, as an earlier draft of this test did, asserts
// something the real formula cannot produce and was replaced.

TEST_CASE("emitArmForUnit: decision-value 8, a ranged unit's real candidate "
          "selection is driven by firing richness (enemies within weapon "
          "range of the CANDIDATE), not the stand-off bonus [RE "
          "FUN_00436e90 wired through the real combinator]") {
    // Artillery (class 7, Range 5) at hex710 on a 15x15 board -- enough room
    // that the unit's OWN hex and both radius-3 candidates (707 toward the
    // enemies, 713 away from them) can each be placed OUT of weapon range of
    // the enemy cluster except the one candidate this test picks out (707,
    // distance 3/4/5 from the enemies vs. the unit's own hex at 7/8 and the
    // opposite candidate at 10/11 -- both cleanly beyond range 5).
    Fixture f = makeFixture(
        {makeAiUnit(1000, 0, 710, 9007, 505, 1), makeAiUnit(2000, 1, 703, 9001, 501, 2),
         makeAiUnit(2001, 1, 702, 9001, 501, 2)},
        {makeOrg(1, 1), makeOrg(2, 2)});
    ScenarioMap map = makeAiMap(15);
    const TileInfoTable tileInfo = makeAiTileInfo();
    const TerrFxTable terrFx = makeAiTerrFx(7, 9, 0, 0, 0);  // flat terrain, no cover/morale noise
    const TransFxTable transFx = makeAiTransFx();
    const AiMapContext ctx{&map, &tileInfo, &terrFx, &transFx};

    // Direct scorer check first (the hand-computable half of this property):
    // candidate 707 sees both enemies within range 5 (firing richness 2);
    // neither the unit's own hex (710) nor the opposite candidate (713)
    // sees either (both enemies are 7+ hexes from both).
    CHECK(scoreFriendlyHex(f.state, 0, 707, makeUnitTypes(), makeWeapons(), AiPrefs{}, ctx) >
          scoreFriendlyHex(f.state, 0, 710, makeUnitTypes(), makeWeapons(), AiPrefs{}, ctx));
    CHECK(scoreFriendlyHex(f.state, 0, 707, makeUnitTypes(), makeWeapons(), AiPrefs{}, ctx) >
          scoreFriendlyHex(f.state, 0, 713, makeUnitTypes(), makeWeapons(), AiPrefs{}, ctx));

    AiGroup g;
    g.active = true;
    g.phase0 = {0};
    g.objectiveHex = 710;
    AiTargetUsage usage;
    auto order = emitArmForUnit(f.state, 0, 0, g, /*decisionValue=*/8, makeUnitTypes(), makeWeapons(),
                                AiPrefs{}, ctx, 0, &usage);
    REQUIRE(order.has_value());
    CHECK(order->action == AiAction::kMoveToScoredHex);
    CHECK(order->targetHex == 707);  // the high-firing-richness candidate wins the combinator's own max
}

TEST_CASE("emitArmForUnit: decision-value 0xc targets a rich-but-WEAKLY-held "
          "enemy objective over a RICHER but heavily-held one, purely on the "
          "risk-division term [RE FUN_00436910's own divide-by-nearby-enemy-"
          "count property, wired through bestScoredWeakEnemyObjectiveHex; "
          "spec-review fix round: an earlier draft used two candidates at "
          "DIFFERENT distances from the unit (2 vs 5), so the plain 100/"
          "(dist+1) distance term alone -- with no division at all --  "
          "already favored the same candidate the test asserted, and a "
          "dropped-division mutation survived. Both candidates here sit at "
          "the SAME hex distance (2) from the unit, and the heavily-held one "
          "is given a HIGHER own-VP so its pre-division score is the larger "
          "of the two -- only the division flips the winner, which is what "
          "this test needs to actually prove]") {
    ScenarioMap map = makeAiMap();
    // hex103: distance 2 from unit@101 (col1,row3 -- same-column offset,
    // combat.cpp's own axial formula reduces same-column distance to a
    // plain row difference). hex301: ALSO distance 2 from unit@101 (verified
    // via the SAME hexDistance function, not assumed -- see the CHECK below).
    REQUIRE(hexDistance(101, 103) == 2);
    REQUIRE(hexDistance(101, 301) == 2);
    findHex(map, 301)->list8 = {0, 10};  // weakly held: pre-division score 10*3+100/3=63
    findHex(map, 103)->list8 = {0, 20};  // heavily held: pre-division score 20*3+100/3=93 (HIGHER than 301's)
    const AiMapContext ctx{&map, nullptr, nullptr, nullptr};

    Fixture f = makeFixture(
        {makeAiUnit(1000, 0, 101, 9001, 501, 1),
         // Two enemies adjacent to hex103 (within radius 3) depress ITS
         // score via the ÷2 risk term; both are well outside radius 3 of
         // hex301 (verified below), which stays undivided.
         makeAiUnit(2000, 1, 104, 9001, 501, 2), makeAiUnit(2001, 1, 105, 9001, 501, 2)},
        {makeOrg(1, 1), makeOrg(2, 2)});
    REQUIRE(hexDistance(301, 104) > 3);
    REQUIRE(hexDistance(301, 105) > 3);
    f.state.vpOwner[301] = 1;
    f.state.vpOwner[103] = 1;

    AiGroup g;
    g.active = true;
    g.phase0 = {0};
    g.objectiveHex = -1;
    AiTargetUsage usage;
    // Direct scorer check (hand-computable): 301 scores 63 undivided; 103
    // scores 93 undivided but 93/2=46 once its 2 nearby enemies apply --
    // 301(63) > 103(46) only because of the division. Removing the
    // division would make 103(93) beat 301(63) instead -- the mutation
    // this test exists to catch.
    CHECK(scoreAttackTargetHex(f.state, 0, 301, ctx) == 63);
    CHECK(scoreAttackTargetHex(f.state, 0, 103, ctx) == 46);
    auto order = emitArmForUnit(f.state, 0, 0, g, /*decisionValue=*/0xc, makeUnitTypes(), makeWeapons(),
                                AiPrefs{}, ctx, /*globalStrategy=*/0, &usage);
    REQUIRE(order.has_value());
    CHECK(order->action == AiAction::kAttack);
    CHECK(order->targetHex == 301);  // the weakly-held hex wins despite a LOWER pre-division score
}

TEST_CASE("emitArmForUnit: decision-value 6 does not re-target an enemy "
          "already used twice this phase -- a THIRD unit gets redirected to a "
          "DIFFERENT nearby enemy once the usage cap hits [RE ai.md "
          "'usage-cap 2', AiTargetUsage]") {
    // Three friendly units on three DISTINCT hexes (buildBattleState's own
    // "no more than 2 units per hex at scenario start" load cap -- distinct
    // from the runtime reachability gate -- rejects 3 units sharing one
    // hex), each close enough that hex102 is its own nearest candidate
    // while available.
    Fixture f = makeFixture(
        {makeAiUnit(1000, 0, 101, 9001, 501, 1), makeAiUnit(1001, 0, 103, 9001, 501, 1),
         makeAiUnit(1002, 0, 104, 9001, 501, 1),
         makeAiUnit(2000, 1, 102, 9001, 501, 2),   // the ONLY close enemy -- would be picked every time without a cap
         makeAiUnit(2001, 1, 401, 9001, 501, 2)},  // second enemy on the radius-three boundary
        {makeOrg(1, 1), makeOrg(2, 2)});
    AiGroup g;
    g.active = true;
    g.phase0 = {0, 1, 2};
    g.objectiveHex = 101;
    AiTargetUsage usage;

    auto o1 = emitArmForUnit(f.state, 0, 0, g, /*decisionValue=*/6, makeUnitTypes(), makeWeapons(), AiPrefs{},
                             {}, 0, &usage);
    auto o2 = emitArmForUnit(f.state, 1, 0, g, 6, makeUnitTypes(), makeWeapons(), AiPrefs{}, {}, 0, &usage);
    auto o3 = emitArmForUnit(f.state, 2, 0, g, 6, makeUnitTypes(), makeWeapons(), AiPrefs{}, {}, 0, &usage);
    REQUIRE(o1.has_value());
    REQUIRE(o2.has_value());
    REQUIRE(o3.has_value());
    CHECK(o1->action == AiAction::kAttackNearbyTarget);
    CHECK(o2->action == AiAction::kAttackNearbyTarget);
    CHECK(o3->action == AiAction::kAttackNearbyTarget);
    CHECK(o1->targetHex == 102);
    CHECK(o2->targetHex == 102);  // usage count now 2 -- at the cap, not yet over it
    CHECK(o3->targetHex == 401);
}

TEST_CASE("Light groups keep attacking weak objectives after both claims are used", "[assign17]") {
    Fixture f = makeFixture({makeAiUnit(1000, 0, 505, 9005, 501, 1),
                             makeAiUnit(2000, 1, 504, 9001, 501, 2)}, {makeOrg(1, 1), makeOrg(2, 2)});
    ScenarioMap map = makeAiMap();
    findHex(map, 101)->list8 = {0, 1};
    findHex(map, 606)->list8 = {0, 50};
    AiGroup g;
    g.objectiveHex = 505;
    AiTargetUsage usage;
    for (int expected : {606, 606, 101, 101, 101}) {
        const auto order = emitArmForUnit(f.state, 0, 0, g, 0xc, makeUnitTypes(), makeWeapons(),
                                          AiPrefs{}, {&map}, 0, &usage);
        REQUIRE(order);
        CHECK(order->action == AiAction::kAttack);
        CHECK(order->targetHex == expected);
    }
    CHECK(usage.hexCount.at(101) == 2);
    CHECK(usage.hexCount.at(606) == 2);
    CHECK(usage.enemyUnitIndexCount.empty());
}

TEST_CASE("Pending enemies contribute neither a nearby target nor a coordinate", "[assign17]") {
    Fixture f = makeFixture({makeAiUnit(1000, 0, 101, 9005, 501, 1),
                             makeAiUnit(2000, 1, 102, 9001, 501, 2),
                             makeAiUnit(2001, 1, 1515, 9001, 501, 2)}, {makeOrg(1, 1), makeOrg(2, 2)});
    // Put the original roster's pending entry in the scan to exercise +0x98 directly.
    f.state.units[1].arrivalTurn = 2;
    CHECK(findNearbyEnemyUnits(f.state, 0, 101, 10).empty());
    AiGroup g;
    g.objectiveHex = 101;
    const auto order = emitArmForUnit(f.state, 0, 0, g, 0xc, makeUnitTypes(), makeWeapons());
    REQUIRE(order);
    CHECK(order->targetHex == 1515);
}

TEST_CASE("Light groups without nearby targets average enemy columns and rows independently", "[assign17]") {
    Fixture f = makeFixture({makeAiUnit(1000, 0, 101, 9005, 501, 1),
                             makeAiUnit(2000, 1, 1515, 9001, 501, 2),
                             makeAiUnit(2001, 1, 1816, 9001, 501, 2),
                             makeAiUnit(2002, 1, 1212, 9001, 501, 2)}, {makeOrg(1, 1), makeOrg(2, 2)});
    f.state.units[3].men = 0;
    AiGroup g;
    g.objectiveHex = 101;
    auto pick = [&] {
        const auto order = emitArmForUnit(f.state, 0, 0, g, 0xc, makeUnitTypes(), makeWeapons());
        REQUIRE(order);
        CHECK(order->action == AiAction::kAttackNearbyTarget);
        return order->targetHex;
    };
    CHECK(pick() == 1716);  // 16.5, 15.5
    f.state.units[1].men = f.state.units[2].men = 0;
    CHECK(pick() == 101);
}

TEST_CASE("Friendly positions use the group objective and one claim per hex", "[assign17]") {
    Fixture f = makeFixture({makeAiUnit(1000, 0, 101, 9001, 501, 1),
                             makeAiUnit(1001, 0, 102, 9001, 501, 1)}, {makeOrg(1, 1)});
    ScenarioMap map = makeAiMap(12);
    const auto ti = makeAiTileInfo();
    const auto fx = makeAiTerrFx(1, 5, 0, 0, 0);
    const auto trans = makeAiTransFx();
    const AiMapContext ctx{&map, &ti, &fx, &trans};
    AiGroup g;
    g.objectiveHex = 707;
    findHex(map, 707)->elevGrid = 100;
    findHex(map, 710)->elevGrid = 90;
    findHex(map, 711)->elevGrid = 200;  // outside the playable rectangle and radius
    findHex(map, 703)->elevGrid = 200;  // playable, but four steps from the objective
    AiTargetUsage usage;
    auto pick = [&](int idx, int decision) {
        auto order = emitArmForUnit(f.state, idx, 0, g, decision, makeUnitTypes(), makeWeapons(),
                                    AiPrefs{}, ctx, 0, &usage);
        REQUIRE(order);
        CHECK(order->action == AiAction::kMoveToScoredHex);
        return order->targetHex;
    };
    CHECK(pick(0, 8) == 707);
    CHECK(pick(1, 0xb) == 710);  // 707 has already been used
    g.objectiveHex = 101;
    CHECK(pick(0, 10) != 101);
    CHECK(pick(0, 8) == 101);
}

TEST_CASE("Friendly positions distinguish no candidates from no winner", "[assign17]") {
    Fixture f = makeFixture({makeAiUnit(1000, 0, 0, 9001, 501, 1),
                             makeAiUnit(2000, 1, 1, 9001, 501, 2)}, {makeOrg(1, 1), makeOrg(2, 2)});
    ScenarioMap map = makeAiMap(3);  // 0, 1 and 101 playable
    AiGroup g;
    g.objectiveHex = 101;
    AiTargetUsage usage;
    auto pick = [&](int decision) {
        auto order = emitArmForUnit(f.state, 0, 0, g, decision, makeUnitTypes(), makeWeapons(),
                                    AiPrefs{}, {&map}, 0, &usage);
        REQUIRE(order);
        CHECK(order->action == AiAction::kMoveToScoredHex);
        return order->targetHex;
    };
    CHECK(pick(10) == 101);  // own hex excluded
    CHECK(pick(10) == 0);    // slot zero even though excluded
    CHECK_FALSE(usage.hexCount.contains(0));
    CHECK(pick(8) == 0);
    CHECK(pick(8) == 0);
    CHECK(usage.hexCount.at(0) == 1);
    map.info.xsize = 1;  // no playable cell
    CHECK(pick(8) == 101);
}

TEST_CASE("Decision 6 searches around the objective and retains action 6 on fallback", "[assign17]") {
    Fixture f = makeFixture({makeAiUnit(1000, 0, 510, 9001, 501, 1),
                             makeAiUnit(2000, 1, 509, 9001, 501, 2),
                             makeAiUnit(2001, 1, 502, 9001, 501, 2)},
                            {makeOrg(1, 1), makeOrg(2, 2)});
    AiGroup g;
    g.objectiveHex = 505;
    AiTargetUsage usage;
    auto pick = [&](int decision) {
        auto order = emitArmForUnit(f.state, 0, 0, g, decision, makeUnitTypes(), makeWeapons(), AiPrefs{},
                                    {}, 0, &usage);
        REQUIRE(order);
        CHECK(order->action == AiAction::kAttackNearbyTarget);
        CHECK(order->auxTarget == 510);
        return order->targetHex;
    };
    CHECK(pick(6) == 502);  // 509 is closer to the unit but four from 505
    CHECK(pick(6) == 502);
    CHECK(pick(6) == 502);  // exhausted list reuses slot zero
    CHECK(usage.enemyUnitIndexCount.at(2) == 2);
    g.objectiveHex = 515;
    CHECK(pick(6) == 515);  // no enemy within three
    CHECK(pick(0xc) == 509);  // the light group has radius ten
}

TEST_CASE("An enemy claimed twice by one group remains available to the next", "[assign17]") {
    Fixture f = makeFixture({makeAiUnit(1000, 0, 501, 9001, 501, 1, 50, 50, 90),
                             makeAiUnit(1001, 0, 502, 9001, 501, 1, 50, 50, 90),
                             makeAiUnit(1002, 0, 503, 9001, 501, 3, 50, 50, 90),
                             makeAiUnit(2000, 1, 504, 9001, 501, 2),
                             makeAiUnit(2001, 1, 507, 9001, 501, 2)},
                            {makeOrg(1, 1), makeOrg(2, 2), makeOrg(3, 3)});
    AiPrefs prefs = neutralPrefs();
    prefs.attackThreshold = -1e9f;
    FixedRng rng(50);
    const auto plan = planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng);
    REQUIRE(plan.groups.size() == 2);
    REQUIRE(plan.orders.size() == 4);
    for (int i = 0; i < 3; ++i) {
        CHECK(plan.orders[i].action == AiAction::kAttackNearbyTarget);
        CHECK(plan.orders[i].targetHex == 504);
    }
}

// ---------------------------------------------------------------------
// Corpus sweep (Task 13's brief): planAiTurn must run on every shipped
// scenario's opening state without throwing, and never exceed MAX_AI_ORDERS.
// ---------------------------------------------------------------------

TEST_CASE("corpus: planAiTurn runs on every shipped scenario's opening state "
          "without throwing; order counts stay under MAX_AI_ORDERS 0x1450 "
          "[RE ai.md]",
         "[corpus]") {
    const fs::path root = corpusDataRoot();
    // The exists() guard checks the CWG2DATA level, not just iso/ -- the
    // GameDataPaths construction below always reads at that level, so a
    // partial iso/ (present but no CWG2DATA/ subfolder) SKIPs cleanly here
    // instead of sailing past the guard and failing messily.
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    GameDataPaths paths{root / "CWG2DATA"};
    const auto list = listScenarios(paths);
    REQUIRE(list.entries.size() == 213);
    REQUIRE(list.problems.empty());

    const SpreadTable unitTypes = loadSpreadTable(paths.spreadDir() / "UNITTYPE.TXT");
    const SpreadTable weapons = loadSpreadTable(paths.spreadDir() / "WEAPON.TXT");
    AiPrefs prefs;
    prefs.attackThreshold = 1.0f;
    prefs.changeChance = 50;

    static constexpr int kMaxAiOrders = 0x1450;  // [RE ai.md: "assert num_of_ai_orders <= MAX_AI_ORDERS"]

    size_t loadFailures = 0, planFailures = 0, overLimit = 0;
    for (const auto& e : list.entries) {
        INFO(e.manifestPath.string());
        ScenarioSet set;
        try {
            set = loadScenarioSet(paths, e.manifestPath);
        } catch (const std::exception&) {
            ++loadFailures;
            continue;
        }
        BattleState state = buildBattleState(set);
        StdRng rng(1234);
        try {
            AiPlan plan = planAiTurn(state, set.roster, unitTypes, weapons, prefs, /*totalTurns=*/48, rng);
            if (plan.orders.size() > size_t(kMaxAiOrders)) ++overLimit;
        } catch (const std::exception& ex) {
            INFO(ex.what());
            ++planFailures;
        }
    }
    CHECK(loadFailures == 0);
    CHECK(planFailures == 0);
    CHECK(overLimit == 0);
}

TEST_CASE("Ranged fire richness counts only enemies the candidate hex can see", "[stage14][ai-los]") {
    // Ranged unit (weapon 505, Range 5) at 101; candidate hex 402; enemy at 406
    // (distance 4, vertical line through 403/404/405). Tree (u2 = 32768) at 404 blocks.
    const RangedLosFixture visible(/*tree=*/false), blocked(/*tree=*/true);
    const int clear = scoreFriendlyHex(visible.state, 0, 402, makeUnitTypes(), makeWeapons(), neutralPrefs(), visible.ctx);
    const int dark = scoreFriendlyHex(blocked.state, 0, 402, makeUnitTypes(), makeWeapons(), neutralPrefs(), blocked.ctx);
    CHECK(clear - dark == 50);  // one enemy x (5 * 2 * 5), 00437f10 via 004333f0(candidate, enemy)
}

TEST_CASE("scoreFriendlyHex adds the candidate hex's map elevation: elev*3 melee (004369e0:39), "
          "(elev*2)*5 ranged (00436e90:19); a gated melee hex stays 0 (#40)",
          "[stage25][ai]") {
    const TileInfoTable tileInfo = makeAiTileInfo();
    const TransFxTable transFx = makeAiTransFx();
    SECTION("melee") {
        Fixture f = makeFixture({makeAiUnit(1000, 0, 101, 9001, 501, 1)}, {makeOrg(1, 1)});
        ScenarioMap map = makeAiMap();
        findHex(map, 101)->list8 = {4, 6};
        findHex(map, 101)->elevGrid = 4;
        const TerrFxTable terrFx = makeAiTerrFx(1, 5, 9, 3, 2);
        AiMapContext ctx{&map, &tileInfo, &terrFx, &transFx};
        AiPrefs prefs;
        prefs.defensiveMoraleWeight = 15;
        prefs.defensiveVpWeight = 10;
        // The flat-map 128 above, + 4*3.
        CHECK(scoreFriendlyHex(f.state, 0, 101, makeUnitTypes(), makeWeapons(), prefs, ctx) == 140);
    }
    SECTION("melee, Morale<0 gate") {
        Fixture f = makeFixture({makeAiUnit(1000, 0, 101, 9001, 501, 1)}, {makeOrg(1, 1)});
        ScenarioMap map = makeAiMap();
        findHex(map, 101)->elevGrid = 4;
        const TerrFxTable terrFx = makeAiTerrFx(1, 5, 0, 0, -1);
        AiMapContext ctx{&map, &tileInfo, &terrFx, &transFx};
        CHECK(scoreFriendlyHex(f.state, 0, 101, makeUnitTypes(), makeWeapons(), AiPrefs{}, ctx) == 0);
    }
    SECTION("ranged") {
        Fixture f = makeFixture(
            {makeAiUnit(1000, 0, 101, 9007, 505, 1), makeAiUnit(2000, 1, 102, 9001, 501, 2),
             makeAiUnit(2001, 1, 100, 9001, 501, 2)},
            {makeOrg(1, 1), makeOrg(2, 2)});
        ScenarioMap map = makeAiMap();
        findHex(map, 101)->elevGrid = 3;
        const TerrFxTable terrFx = makeAiTerrFx(7, 9, 7, 2, 1);
        AiMapContext ctx{&map, &tileInfo, &terrFx, &transFx};
        AiPrefs prefs;
        prefs.defensiveMoraleWeight = 15;
        // The flat-map 167 above: ((3 + 2*5)*2 + 7)*5 + 15 + 12 + 5 = 197.
        CHECK(scoreFriendlyHex(f.state, 0, 101, makeUnitTypes(), makeWeapons(), prefs, ctx) == 197);
    }
}

// #77: ai_CalcVpHexRatio (0043b2f0, pins-77.md R2) through planAiTurn's fresh strategy. With
// attackThreshold out of reach the fallback picks Attack(0) exactly when vp_hex_ratio <= 1.0
// (43b11b..43b126). Each side sums list8[its own side] over the hexes it owns; a hex with no value for
// its owner adds nothing, whatever the other side's value; unowned hexes count for nobody.
namespace {
int strategyWithOwners(const std::vector<std::pair<int, std::vector<int>>>& hexValues,
                       const std::vector<std::pair<int, int>>& owners) {
    Fixture f = makeFixture({makeAiUnit(1000, 0, 101, 9001, 501, 1), makeAiUnit(2000, 1, 9999, 9001, 501, 2)},
                            {makeOrg(1, 1), makeOrg(2, 2)});
    ScenarioMap map = makeAiMap();
    for (const auto& [hex, list8] : hexValues) findHex(map, hex)->list8 = list8;
    f.state.vpOwner.clear();
    for (const auto& [hex, owner] : owners) f.state.vpOwner[hex] = owner;
    AiPrefs prefs = neutralPrefs();
    prefs.attackThreshold = 1e9f;
    StdRng rng(35);
    return planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng, nullptr,
                      AiMapContext{&map, nullptr, nullptr, nullptr})
        .globalStrategy;
}
}  // namespace

TEST_CASE("#77 vp_hex_ratio (0043b2f0): 1000.0 when the other side's sum is 0; equal sums give 1.0") {
    // Side 1 owns only a hex worth 0 to it, and an unowned VP hex counts for nobody: sumB 0 -> 1000.0.
    CHECK(strategyWithOwners({{202, {5, 0}}, {303, {7, 7}}}, {{202, 1}}) == 1);
    CHECK(strategyWithOwners({}, {}) == 1);
    // 5 / 5 = 1.0 -> Attack; 6 / 5 = 1.2 -> Defend.
    CHECK(strategyWithOwners({{202, {5, 0}}, {203, {0, 5}}}, {{202, 0}, {203, 1}}) == 0);
    CHECK(strategyWithOwners({{202, {6, 0}}, {203, {0, 5}}}, {{202, 0}, {203, 1}}) == 1);
}

TEST_CASE("#77 vp_hex_ratio (0043b2f0): an owned hex adds its owner's list8, so non-VP hexes weigh 0") {
    // Side 0 owns four hexes against side 1's one, but only 4 points against 5: 0.8 -> Attack. An entry
    // count (4 + 1) / (1 + 1) would pick Defend.
    CHECK(strategyWithOwners({{202, {4, 0}}, {203, {0, 5}}}, {{202, 0}, {204, 0}, {205, 0}, {206, 0}, {203, 1}}) == 0);
    // Side 0's hex 204 is worth 9 to side 1 and 0 to side 0: it adds 0, so 5 / 5 -> Attack. Summing
    // list8[other] there would give 14 / 5 -> Defend.
    CHECK(strategyWithOwners({{202, {5, 0}}, {204, {0, 9}}, {203, {0, 5}}}, {{202, 0}, {204, 0}, {203, 1}}) == 0);
}


// Stage 38 A3: the AI reads the cell's live list8 (+0x40/+0x44), which melee (0045a7b0) and drift (0045a960)
// change in battle, not the loaded .MHX field 8 (pins-vp.md §7: 0043b2f0 reads the cell).
TEST_CASE("the AI's VP readers take the live list8: ratio, attack scorer and objective scan (Stage 38 A3)",
          "[stage38][vp]") {
    SECTION("ai_CalcVpHexRatio (0043b2f0) through the strategy fallback") {
        Fixture f = makeFixture(
            {makeAiUnit(1000, 0, 101, 9001, 501, 1), makeAiUnit(2000, 1, 4040, 9001, 501, 2)},
            {makeOrg(1, 1), makeOrg(2, 2)});
        ScenarioMap map = makeAiMap();
        findHex(map, 102)->list8 = {0, 10};
        f.state.vpOwner[102] = 1;  // side 1 holds 10
        f.state.vpOwner[303] = 0;  // side 0 holds a hex the map gives 0
        const AiMapContext ctx{&map, nullptr, nullptr, nullptr};
        AiPrefs prefs = neutralPrefs();
        prefs.attackThreshold = 1e9f;  // the men test never passes: the VP ratio decides
        auto strategy = [&] {
            FixedRng rng(50);
            return planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng, nullptr, ctx)
                .globalStrategy;
        };
        CHECK(strategy() == 0);           // 0 / 10 <= 1.0: Attack
        f.state.setVpPair(303, {20, 0});  // created or raised in battle
        CHECK(strategy() == 1);           // 20 / 10 > 1.0: Defend
    }
    SECTION("scoreAttackTargetHex (00436910)") {
        Fixture f = makeFixture({makeAiUnit(1000, 0, 101, 9001, 501, 1)}, {makeOrg(1, 1)});
        ScenarioMap map = makeAiMap();
        findHex(map, 101)->list8 = {4, 6};
        const TileInfoTable tileInfo = makeAiTileInfo();
        const AiMapContext ctx{&map, &tileInfo, nullptr, nullptr};
        f.state.setVpPair(101, {7, 9});
        CHECK(scoreAttackTargetHex(f.state, 0, 101, ctx) == 9 * 3 + 7 * 5 + 100);
    }
    SECTION("findWeakEnemyObjectiveHexes (00437520)") {
        ScenarioMap map = makeAiMap();
        findHex(map, 302)->list8 = {4, 4};  // the battle zeroes it: no longer a candidate
        const AiMapContext ctx{&map, nullptr, nullptr, nullptr};
        Fixture f = makeFixture({makeAiUnit(1000, 0, 101, 9001, 501, 1)}, {makeOrg(1, 1)});
        f.state.setVpPair(302, {0, 0});
        f.state.setVpPair(305, {5, 5});  // a melee-created VP hex
        CHECK(findWeakEnemyObjectiveHexes(f.state, 0, ctx) == std::vector<int>{305});
    }
}
