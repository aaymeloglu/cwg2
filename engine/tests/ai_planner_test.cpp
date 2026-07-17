// rules/ai_planner.h: the DRL AI planner port (re/notes/ai.md "Planner
// decisions", Stage 7 Task 13). Determinism/legality invariants, per-ported-
// rule tests citing ai.md, and the mutation teeth Task 13's brief calls out
// by name: the strategy 0=Attack/1=Defend polarity (via the Rest-gate), one
// posture predicate's strict >0.5 threshold, and the emission table's
// arm-9->action-0xa mapping.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <vector>

#include "gamedata/aiprefs.h"
#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/roster.h"
#include "rules/ai_planner.h"
#include "rules/battle_state.h"
#include "rules/rng.h"
#include "rules_test_util.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::rules_test::makeUnit;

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
UnitRecord makeAiUnit(int id, int side, int hexId, int unitTypeId, int weaponId, int orgNodeId,
                      int men = 50, int origMen = 50) {
    UnitRecord u = makeUnit(id, side, hexId, /*arrivalTurn=*/0, unitTypeId, /*movePoints=*/5, men, origMen);
    u.weaponId = weaponId;
    u.orgNodeId = orgNodeId;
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

AiPrefs neutralPrefs() {
    AiPrefs p;
    p.attackThreshold = 1.0f;
    p.changeChance = 0;  // no strategy flip -- isolates the baseline ratio computation
    p.hqOrderFromGlobalChangeChance = 0;
    p.groupOrderFromHqChangeChance = 0;
    return p;
}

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
        AiAction::kAttackAtScoredHex, AiAction::kTerminator,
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

TEST_CASE("emitArmForUnit: decision-value 10 is aliased to the case-2 shape, "
          "NOT action 0xa [RE ai.md smallest-approximation, mutation tooth]") {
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
    CHECK((order->action == AiAction::kMoveToCombatLine || order->action == AiAction::kDigIn));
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

// ---------------------------------------------------------------------
// Corpus sweep (Task 13's brief): planAiTurn must run on every shipped
// scenario's opening state without throwing, and never exceed MAX_AI_ORDERS.
// ---------------------------------------------------------------------

namespace {
fs::path corpusDataRoot() {
    if (const char* env = std::getenv("CWG2_DATA")) return fs::path(env);
    return fs::path(CWG2_REPO_ROOT) / "iso";
}
}  // namespace

TEST_CASE("corpus: planAiTurn runs on every shipped scenario's opening state "
          "without throwing; order counts stay under MAX_AI_ORDERS 0x1450 "
          "[RE ai.md]",
         "[corpus]") {
    const fs::path root = corpusDataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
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
