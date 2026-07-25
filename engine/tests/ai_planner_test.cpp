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
    // computeStrategyCandidate's own fallback OR's in "vpHexRatio<=1.0 ->
    // Attack" as a tie-break -- an empty vpOwner (both sides own 0 hexes,
    // ratio exactly 1.0) would win that OR regardless of attackThreshold.
    // Give side 0 an owned hex so vpHexRatio>1.0, isolating attackThreshold
    // as the one thing this test drives.
    f.state.vpOwner[9999] = 0;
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
    // vpHexRatio<=1.0 is an independent Attack-forcing tie-break in
    // computeStrategyCandidate's own fallback -- give side 0 an owned hex
    // so the Defend baseline below (attackThreshold alone) isn't masked by it.
    f.state.vpOwner[9998] = 0;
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
    // vpHexRatio<=1.0 is an independent Attack-forcing tie-break in
    // computeStrategyCandidate's own fallback -- give side 0 an owned hex
    // so the Defend baseline below (attackThreshold alone) isn't masked by it.
    f.state.vpOwner[9998] = 0;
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
    f.state.vpOwner[9998] = 0;  // isolates attackThreshold from the vpHexRatio<=1.0 tie-break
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
    f.state.vpOwner[9998] = 0;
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
    f.state.vpOwner[9998] = 0;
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

TEST_CASE("hysteresis: a Defend-ordered group's objectiveHex stays IDENTICAL "
          "across 3 planned halves even as which owned hex is nearest keeps "
          "changing -- pre-fix-fail: the old unconditional-recompute code "
          "tracked whichever owned hex was closest every single call "
          "[RE FUN_0043b8b0, mutation tooth: dropping the gate makes this "
          "fail]") {
    Fixture f = makeFixture(
        {makeAiUnit(1000, 0, 101, 9001, 501, 1, 50, 50, 90),  // stat9=90 clears the closing clamp
         makeAiUnit(2000, 1, 9999, 9001, 501, 2)},
        {makeOrg(1, 1), makeOrg(2, 2)});
    AiPrefs prefs = neutralPrefs();
    prefs.attackThreshold = 1e9f;  // Defend(1) baseline candidate
    // vpHexRatio>1.0 so the fallback's OR doesn't force Attack regardless of
    // attackThreshold (computeStrategyCandidate's own tie-break).
    f.state.vpOwner[9998] = 0;
    f.state.vpOwner[150] = 0;  // the nearest owned hex to 101 at turn 1
    StdRng rng(31);
    AiPlan turn1 = planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng);
    REQUIRE(turn1.groups.size() == 1);
    REQUIRE(turn1.globalStrategy == 1);
    REQUIRE(turn1.groups[0].order == AiGroupOrder::kDefend);
    const int objective1 = turn1.groups[0].objectiveHex;
    REQUIRE(objective1 == 150);  // sanity: resolves via computeObjectiveHex's own Defend/nearest-owned-hex branch

    // Turn 2: a NEW owned hex appears adjacent to the unit's own hex (101) --
    // far closer than 150. If this were recomputed every call (the pre-fix
    // bug), objectiveHex would jump to 102.
    BattleState state2 = f.state;
    state2.vpOwner[102] = 0;
    AiPlan turn2 = planAiTurn(state2, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng, &turn1);
    REQUIRE(turn2.groups.size() == 1);
    REQUIRE(turn2.groups[0].order == AiGroupOrder::kDefend);
    CHECK(turn2.groups[0].objectiveHex == objective1);  // unchanged despite a much closer candidate

    // Turn 3: the ORIGINAL nearest hex (150) is no longer even owned -- only
    // the far-away 9998 remains reachable via a recompute. Still unchanged.
    BattleState state3 = state2;
    state3.vpOwner.erase(150);
    state3.vpOwner.erase(102);
    AiPlan turn3 = planAiTurn(state3, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng, &turn2);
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
    f.state.vpOwner[9998] = 0;
    f.state.vpOwner[150] = 0;
    StdRng rng(33);
    AiPlan turn1 = planAiTurn(f.state, f.set.roster, makeUnitTypes(), makeWeapons(), prefs, 48, rng);
    REQUIRE(turn1.groups.size() == 1);
    REQUIRE(turn1.groups[0].order == AiGroupOrder::kDefend);
    CHECK(turn1.groups[0].objectiveHex == 150);  // fallback fired on first assignment despite order != Attack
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

TEST_CASE("emitArmForUnit: decision-value 10 queues kMoveToCombatLine "
          "unconditionally, NOT action 0xa and NOT gated by shouldDigInInstead "
          "[RE ai.md Task 12 fix round: 'never Rest or Dig-In', mutation tooth]") {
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
    CHECK(order->action == AiAction::kMoveToCombatLine);
}

// ---------------------------------------------------------------------
// Playtest Wave 4 Task B: cases 6/8/10/0xb-else/0xc must NOT import the
// shouldDigInInstead gate cases 2/3/5/7 use. ai.md's Task 12 fix round pins:
// "every observed re-queued action from this family (3, 6, 9) is
// combat/positioning-adjacent, never Rest or Dig-In" -- so an enemy sitting
// within 2 hexes must NOT degrade these arms to Dig-In the way it correctly
// does for case 2. assignGroupOrders defaults to kAttack(6)/kDefend(8), so
// these two are the arms that were actually causing the playtest's
// dig-in-along-the-whole-front regression.
// ---------------------------------------------------------------------

TEST_CASE("emitArmForUnit: decision-value 6 (kAttack) with an enemy within 2 "
          "hexes still queues kMoveToCombatLine, never Dig-In "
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
    CHECK(order->action == AiAction::kMoveToCombatLine);
    CHECK(order->action != AiAction::kDigIn);
}

TEST_CASE("emitArmForUnit: decision-value 8 (kDefend) with an enemy within 2 "
          "hexes still queues kMoveToCombatLine, never Dig-In "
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
    CHECK(order->action == AiAction::kMoveToCombatLine);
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
