// Term-level [RE] tests for the Stage 8 W3 attrition-economy package
// (re/notes/combat.md's "Stage 8 W3" section, re/notes/orders.md §5d): the
// per-attack org/health decrement (terrain + hot-lead components, the
// shared fixed roller, stat_roller.h), the idle-unit auto-rest sweep, and the routed-
// unit rally sweep. See attack_grind_test.cpp's own HARDEE1 acceptance
// test for the end-to-end break-speed fidelity check (attack ~5 vs the
// pre-W3 ~29) -- this file covers each component's own formula in
// isolation, derived inline rather than replayed against a recorded
// magnitude.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <tuple>
#include <vector>

#include "combat_test_util.h"
#include "gamedata/roster.h"
#include "rules/battle_state.h"
#include "rules/combat.h"
#include "rules/orders.h"
#include "rules/presentation.h"
#include "rules/rng.h"
#include "rules/stat_roller.h"
#include "rules/turn.h"
#include "rules_test_util.h"

using namespace cwg2;
using namespace cwg2::rules_test;

namespace {

// A single-row TerrFxTable (id=1, class=1, formation=0) with distinct,
// known values in every Stage 8 W3 column -- O-Form=6/H-Form=4,
// O-Attack=10/H-Attack=20, O-Defend=8/H-Defend=14 -- chosen so each
// column's own contribution is individually distinguishable in a test
// assertion (no two share a value). Reuses makeUniform*'s own map/
// tileInfo/transFx (a uniform single-tile grid, combat_test_util.h).
TerrFxTable makeAttritionTerrFx() {
    const std::string tsv =
        kTerrFxHeader +
        "1\tGrass\t1\t0\tGrass\t0\t1\t3\t0\t3\t0\t1\t6\t2\t0\t0\t3\t6\t4\t0\t0\t-8\t-8\t10\t20\t8\t14\tGrass\tGrass\r\n";
    return parseTerrFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TERRFX.TXT");
}

struct Fixture {
    SpreadTable unitTypes = makeUnitTypes();
    SpreadTable weapons = makeWeapons();
    ScenarioMap map = makeUniformMap(6, 6);
    TileInfoTable tileInfo = makeUniformTileInfo();
    TerrFxTable terrFx = makeAttritionTerrFx();
    TransFxTable transFx = makeUniformTransFx();
};

}  // namespace

// ---------------------------------------------------------------------------
// rollStatDamage / statDamageSuccessProbability -- the shared roller.
// ---------------------------------------------------------------------------

TEST_CASE("rollStatDamage: kSubtract floor-clamps at 1, never below") {
    // f(20, 65) = 13 (00466b80 under srand(0), stat_roller.h): 99 - 13 = 86, well above the floor.
    CHECK(rollStatDamage(99, 20, 65, StatDamageMode::kSubtract) == 86);
    // A stat already at 3 losing f(5, 65) = 5 floors at 1, not -2.
    CHECK(rollStatDamage(3, 5, 65, StatDamageMode::kSubtract) == 1);
    // Already at the floor: stays at 1.
    CHECK(rollStatDamage(1, 10, 65, StatDamageMode::kSubtract) == 1);
}

TEST_CASE("rollStatDamage: kAdd has no ceiling here -- the leader/strength cap (FUN_00466640, "
          "Stage 9 Task 10) is a separate post-processing step callers apply AFTER this roll, "
          "not something rollStatDamage itself does") {
    CHECK(rollStatDamage(90, 20, 65, StatDamageMode::kAdd) == 103);  // + f(20, 65) = 13: past the [1,99] UDT domain
}

TEST_CASE("rollStatDamage: the gain is f(N, p) -- N itself for N <= 5 at p 65, 5 at N = 6 (the sixth value, "
          "97, misses), the p 50 count, and nothing at p 0") {
    for (int n = 0; n <= 5; ++n) CHECK(rollStatDamage(50, n, 65, StatDamageMode::kSubtract) == 50 - n);
    CHECK(rollStatDamage(50, 6, 65, StatDamageMode::kSubtract) == 45);
    CHECK(rollStatDamage(50, 6, 50, StatDamageMode::kSubtract) == 46);  // 38 19 38 37 below 50; 55 97 not
    CHECK(rollStatDamage(50, 30, 0, StatDamageMode::kSubtract) == 50);
    CHECK(rollStatDamage(50, 30, 0, StatDamageMode::kAdd) == 50);
}

TEST_CASE("statDamageSuccessProbability: difficulty 0/1 are flat, difficulty-independent of "
          "mode/leader/stat10/stat11 [RE FUN_00466b80's own INLINE immediates]") {
    CHECK(statDamageSuccessProbability(0, StatDamageMode::kSubtract, false, 1, 1, 1) == 65);
    CHECK(statDamageSuccessProbability(0, StatDamageMode::kAdd, true, 99, 99, 99) == 65);
    CHECK(statDamageSuccessProbability(1, StatDamageMode::kSubtract, false, 1, 1, 1) == 50);
    CHECK(statDamageSuccessProbability(1, StatDamageMode::kAdd, true, 99, 99, 99) == 50);
}

TEST_CASE("statDamageSuccessProbability: difficulty 2's real formula, hand-derived "
          "[RE: hqBonus - 20 + round((leaderU7*2.0 + stat10 + stat11) * 0.25)]") {
    // leaderU7=50, stat10=50, stat11=50: weighted = (50*2.0+50+50)*0.25 = 50.0. The +15 needs the
    // flag (mode) != 0 and hqNearInLine (466bf6..466c58).
    CHECK(statDamageSuccessProbability(2, StatDamageMode::kSubtract, /*hqNearInLine=*/true, 50, 50, 50) == 30);
    CHECK(statDamageSuccessProbability(2, StatDamageMode::kSubtract, /*hqNearInLine=*/false, 50, 50, 50) == 30);
    CHECK(statDamageSuccessProbability(2, StatDamageMode::kAdd, /*hqNearInLine=*/true, 50, 50, 50) == 45);
    CHECK(statDamageSuccessProbability(2, StatDamageMode::kAdd, /*hqNearInLine=*/false, 50, 50, 50) == 30);
}

// T8 spec-review input (Stage 9 Task 11's own citation): the difficulty-2
// formula tests just above call statDamageSuccessProbability directly with
// hand-picked ints for leaderU7/stat10/stat11 -- they can't see a bounds/
// transform regression in the REAL leaderU7For/leaderInfluenceValue(
// kSeverityBias) chain (combat.h's own citation: leaderU7For is a thin
// `int(...)` wrapper over a `double` read off a real LeaderState, copied from
// LeaderRecord at buildBattleState time -- an uncapped, unclamped chain
// unlike kMoraleBlend's own [1,99] clamp at its call site). This test drives
// applyTerrainStatDamage's difficulty-2 arm through a REAL unit + a REAL
// leader (u7=40, resolved via resolveRoster/buildBattleState, NOT constructed
// by hand-calling the pure formula function) so a regression in that chain
// -- e.g. leaderU7For silently returning 0, or truncating instead of
// rounding -- would flip this test's own pass/fail boundary, not just shift
// a directly-supplied int.
TEST_CASE("applyTerrainStatDamage: difficulty 2's formula through the REAL leaderU7For/"
          "leaderInfluenceValue(kSeverityBias) chain, not a hand-picked int [RE: rearAttackBonus - "
          "20 + round((leaderU7*2.0 + stat10 + stat11) * 0.25), leaderU7 from a real leader]") {
    Fixture fx;
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, 500, 500)}, fx.unitTypes, fx.weapons);
    set.roster.units[0].weaponId = 501;
    LeaderRecord commander;
    commander.id = 9100;  // distinct from combat_test_util.h's own id 9000 (makeCapNeverBindsLeader)
    commander.u7 = 40;
    set.roster.units[0].leaderId = commander.id;
    set.roster = resolveRoster(set.roster.units, {commander}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    REQUIRE(st.units[0].leaderIdx >= 0);  // the leader actually resolved, not the no-leader fallback
    st.units[0].stat10 = 30;
    st.units[0].stat11 = 20;
    st.units[0].stat7 = 50;
    st.units[0].stat8 = 50;
    // leaderU7For(st, unit) reads leaderInfluenceValue(kSeverityBias) ->
    // LeaderState::u7 (copied from LeaderRecord::u7=40 above) -> int(40.0) --
    // the REAL chain, not a hand-picked int passed straight to the formula.
    REQUIRE(leaderU7For(st, st.units[0]) == 40);
    // weighted = (40*2.0+30+20)*0.25 = 32.5 -> roundHalfAway = 33 (half away
    // from zero); kSubtract -> rearAttackBonus structurally 0; P = 0-20+33 =
    // 13.
    DecrementLog log;
    applyTerrainStatDamage(st, 0, TerrainDamageClass::kDefend, fx.unitTypes, fx.map, fx.tileInfo, fx.terrFx,
                           fx.transFx, StatRollInputs{/*difficulty=*/2, /*timeOfDayBonus=*/0, &log});
    // O-Defend=8 -> N=round(8*0.5)=4; H-Defend=14 -> N=round(14*0.5)=7 (makeAttritionTerrFx's own
    // fixture). f(7, 13) = f(4, 13) = 0: none of the first seven values after srand(0) (38 19 38 37 55
    // 97 65) is below 13.
    CHECK(log == DecrementLog{{0, DecrementSource::kTerrain, 3, 8, 7, 13, 50, 50},
                              {0, DecrementSource::kTerrain, 3, 7, 4, 13, 50, 50}});
}

TEST_CASE("applyTerrainStatDamage: difficulty 2's formula through the REAL leader chain -- the "
          "rounding boundary: stat10 26 gives weighted 31.5 -> 32, P 12 (stat10 30 gave 13)") {
    Fixture fx;
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, 500, 500)}, fx.unitTypes, fx.weapons);
    set.roster.units[0].weaponId = 501;
    LeaderRecord commander;
    commander.id = 9100;
    commander.u7 = 40;
    set.roster.units[0].leaderId = commander.id;
    set.roster = resolveRoster(set.roster.units, {commander}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    REQUIRE(st.units[0].leaderIdx >= 0);
    st.units[0].stat10 = 26;
    st.units[0].stat11 = 20;
    st.units[0].stat7 = 50;
    st.units[0].stat8 = 50;
    REQUIRE(leaderU7For(st, st.units[0]) == 40);

    DecrementLog log;
    applyTerrainStatDamage(st, 0, TerrainDamageClass::kDefend, fx.unitTypes, fx.map, fx.tileInfo, fx.terrFx,
                           fx.transFx, StatRollInputs{/*difficulty=*/2, /*timeOfDayBonus=*/0, &log});
    REQUIRE(log.size() == 2);
    CHECK(log[0].p == 12);
    CHECK(log[1].p == 12);
}

// ---------------------------------------------------------------------------
// applyTerrainStatDamage -- component 1.
// ---------------------------------------------------------------------------

TEST_CASE("applyTerrainStatDamage: kDefend reads O-Defend/H-Defend scaled by "
          "g_FormulaSeverityCap (0.5), floor-clamped at 1 [RE combat_DrlApplyTerrainOrgDamage/"
          "HealthDamage, 00466730/00466870]") {
    Fixture fx;
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, 500, 500)}, fx.unitTypes, fx.weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    st.units[0].stat7 = 50;
    st.units[0].stat8 = 50;

    DecrementLog log;
    applyTerrainStatDamage(st, 0, TerrainDamageClass::kDefend, fx.unitTypes, fx.map, fx.tileInfo, fx.terrFx,
                           fx.transFx, StatRollInputs{/*difficulty=*/0, /*timeOfDayBonus=*/0, &log});
    // O-Defend=8 -> N=round(8*0.5)=4; H-Defend=14 -> N=round(14*0.5)=7. p 65: f(4) = 4, f(7) = 5.
    // Health (00466870) first, then org (00466730).
    CHECK(log == DecrementLog{{0, DecrementSource::kTerrain, 3, 8, 7, 65, 50, 45},
                              {0, DecrementSource::kTerrain, 3, 7, 4, 65, 50, 46}});
    CHECK(st.units[0].stat7 == 46);  // 50-4
    CHECK(st.units[0].stat8 == 45);  // 50-5

    // Floor-clamped at 1.
    st.units[0].stat8 = 3;
    applyTerrainStatDamage(st, 0, TerrainDamageClass::kDefend, fx.unitTypes, fx.map, fx.tileInfo, fx.terrFx,
                           fx.transFx, kBeginnerNoLog);
    CHECK(st.units[0].stat8 == 1);
}

TEST_CASE("applyTerrainStatDamage: kAttack reads O-Attack/H-Attack (a DIFFERENT pair of columns "
          "than kDefend), same 0.5 scale") {
    Fixture fx;
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, 500, 500)}, fx.unitTypes, fx.weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    st.units[0].stat7 = 50;
    st.units[0].stat8 = 50;

    DecrementLog log;
    applyTerrainStatDamage(st, 0, TerrainDamageClass::kAttack, fx.unitTypes, fx.map, fx.tileInfo, fx.terrFx,
                           fx.transFx, StatRollInputs{/*difficulty=*/0, /*timeOfDayBonus=*/0, &log});
    // O-Attack=10 -> N=round(10*0.5)=5; H-Attack=20 -> N=round(20*0.5)=10. f(5) = 5, f(10) = 7.
    CHECK(log == DecrementLog{{0, DecrementSource::kTerrain, 4, 8, 10, 65, 50, 43},
                              {0, DecrementSource::kTerrain, 4, 7, 5, 65, 50, 45}});
    CHECK(st.units[0].stat7 == 45);  // 50-5
    CHECK(st.units[0].stat8 == 43);  // 50-7
}

TEST_CASE("applyTerrainStatDamage: kFormFatigue reads O-Form/H-Form UNSCALED -- no *0.5, the "
          "one severityClass this component does NOT apply g_FormulaSeverityCap to") {
    Fixture fx;
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, 500, 500)}, fx.unitTypes, fx.weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    st.units[0].stat7 = 50;
    st.units[0].stat8 = 50;

    DecrementLog log;
    applyTerrainStatDamage(st, 0, TerrainDamageClass::kFormFatigue, fx.unitTypes, fx.map, fx.tileInfo, fx.terrFx,
                           fx.transFx, StatRollInputs{/*difficulty=*/0, /*timeOfDayBonus=*/0, &log});
    // O-Form=6, H-Form=4 -- RAW, not halved (contrast kDefend/kAttack above): N 6 and 4, f(6) = 5, f(4) = 4.
    CHECK(log == DecrementLog{{0, DecrementSource::kFormFatigue, 2, 8, 4, 65, 50, 46},
                              {0, DecrementSource::kFormFatigue, 2, 7, 6, 65, 50, 45}});
    CHECK(st.units[0].stat7 == 45);  // 50-5
    CHECK(st.units[0].stat8 == 46);  // 50-4
}

TEST_CASE("applyTerrainStatDamage: the day-phase boost is added to N only when N>0, matching "
          "combat_DrlTurnScheduleDamageBoost's own 'N>0' gate") {
    Fixture fx;
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, 500, 500)}, fx.unitTypes, fx.weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    st.units[0].stat7 = 50;
    st.units[0].stat8 = 50;

    // O-Defend=8 -> base N=round(8*0.5)=4, +4 night boost -> N=8 (f = 5).
    // H-Defend=14 -> base N=round(14*0.5)=7, +4 night boost -> N=11 (f = 8).
    DecrementLog log;
    applyTerrainStatDamage(st, 0, TerrainDamageClass::kDefend, fx.unitTypes, fx.map, fx.tileInfo, fx.terrFx,
                           fx.transFx, StatRollInputs{/*difficulty=*/0, /*timeOfDayBonus=*/4, &log});
    REQUIRE(log.size() == 2);
    CHECK(log[0].n == 11);
    CHECK(log[1].n == 8);
    CHECK(st.units[0].stat7 == 45);  // 50-5
    CHECK(st.units[0].stat8 == 42);  // 50-8
}

// ---------------------------------------------------------------------------
// applyHotLeadStatDamage -- component 2 (casualty-severity-driven).
// ---------------------------------------------------------------------------

TEST_CASE("applyHotLeadStatDamage: health's own final multiplier (3.0) and org's DIFFERENT one "
          "(1.5) produce genuinely different N -- the twins are NOT formula-identical [RE "
          "004674e0 vs 00467640, spec-review catch]") {
    Fixture fx;
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, 500, 500)}, fx.unitTypes, fx.weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    st.units[0].stat7 = 90;
    st.units[0].stat8 = 90;

    // severity=0.2: pct = 0.2*100=20; denom = 4.0-(50-20)*0.02*3.0 = 4.0-1.8=2.2;
    // pct' = 20/2.2 = 9.0909...
    // N_health = round(9.0909*3.0) = round(27.27) = 27
    // N_org    = round(9.0909*1.5) = round(13.64) = 14
    // f(27, 65) = 17, f(14, 65) = 10.
    DecrementLog log;
    applyHotLeadStatDamage(st, 0, TerrainDamageClass::kDefend, /*casualtySeverityRatio=*/0.2,
                           StatRollInputs{/*difficulty=*/0, /*timeOfDayBonus=*/0, &log});
    CHECK(log == DecrementLog{{0, DecrementSource::kHotLead, 3, 8, 27, 65, 90, 73},
                              {0, DecrementSource::kHotLead, 3, 7, 14, 65, 90, 80}});
    CHECK(st.units[0].stat8 == 73);  // 90-17
    CHECK(st.units[0].stat7 == 80);  // 90-10
}

TEST_CASE("applyHotLeadStatDamage: zero severity does nothing (N rounds to 0 on both stats, no "
          "floor-clamp artifact)") {
    Fixture fx;
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, 500, 500)}, fx.unitTypes, fx.weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    st.units[0].stat7 = 90;
    st.units[0].stat8 = 90;

    applyHotLeadStatDamage(st, 0, TerrainDamageClass::kDefend, /*casualtySeverityRatio=*/0.0,
                           kBeginnerNoLog);
    CHECK(st.units[0].stat7 == 90);
    CHECK(st.units[0].stat8 == 90);
}

// ---------------------------------------------------------------------------
// attemptRally -- the automatic single-roll variant.
// ---------------------------------------------------------------------------

TEST_CASE("attemptRally: the class-keyed threshold table [RE FUN_00463a00] -- a fixed "
          "attackNumber crosses success/failure differently per class bucket") {
    Fixture fx;
    // class 9001 (Infantry, class 1) -> threshold 1.05 (neither the 4/5/6 nor
    // the artillery-family bucket). roll=0 -- the automatic single-roll
    // variant's own value (combat.h's own attemptRally citation has the
    // raw-byte push-sequence recovery, Stage 10 T11 fix round), contributing
    // nothing extra to calcAttackNumber's rallyRollBonus.
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, 500, 500)}, fx.unitTypes, fx.weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    // calcAttackNumber = ((stat9*4.0 + leaderStat)*0.2 - terrainTerm)*0.02,
    // opponent==self (attemptRally's own disclosed approximation) so
    // terrainTerm reads this unit's own hex's Morale column -- 3, in
    // makeAttritionTerrFx's own fixture row. leaderStat is
    // leaderInfluenceValue's clamped leaderless reading (1, no leaderIdx
    // resolves here -- this unit has no leader in this minimal fixture).
    st.units[0].stat9 = 99;  // attackNumber = ((99*4.0 + 1)*0.2 - 3)*0.02 = 1.528 -- clears 1.05
    CHECK(attemptRally(st, 0, fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx, fx.tileInfo, fx.map, /*roll=*/0));

    st.units[0].stat9 = 1;  // attackNumber = ((1*4.0 + 1)*0.2 - 3)*0.02 = -0.04 -- well under 1.05
    CHECK_FALSE(
        attemptRally(st, 0, fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx, fx.tileInfo, fx.map, /*roll=*/0));
}

TEST_CASE("attemptRally: the class-keyed threshold table -- a class-5 (Cavalry, threshold 0.95) "
          "unit rallies at an attackNumber that a class-1 (Infantry, threshold 1.05) unit does "
          "NOT, proving the table is genuinely read per-class, not one flat constant") {
    Fixture fx;
    // stat9=67, roll=0 -> attackNumber = ((67*4.0 + 1)*0.2 - 3)*0.02 = 1.016 --
    // strictly between the two thresholds (0.95 < 1.016 < 1.05).
    auto rallyAt = [&](int unitTypeId) {
        ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, unitTypeId, 5, 500, 500)}, fx.unitTypes, fx.weapons);
        set.roster.units[0].weaponId = 501;
        set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
        BattleState st = buildBattleState(set);
        st.units[0].stat9 = 67;
        return attemptRally(st, 0, fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx, fx.tileInfo, fx.map,
                            /*roll=*/0);
    };
    CHECK(rallyAt(9005));        // class 5 (Cavalry), threshold 0.95 -- 1.016 clears it
    CHECK_FALSE(rallyAt(9001));  // class 1 (Infantry), threshold 1.05 -- 1.016 does NOT clear it
}

TEST_CASE("calcAttackNumber: rallyRollBonus is a pure additive term on friendlyCount -- "
          "attackNumber(r) - attackNumber(0) == r * 0.016 exactly [RE 00464f70 param_5, "
          "Stage 10 T11 fix round]") {
    Fixture fx;
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, 500, 500)}, fx.unitTypes, fx.weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    st.units[0].stat9 = 50;

    const double base = calcAttackNumber(st, 0, /*opponentIdx=*/0, fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx,
                                         fx.tileInfo, fx.map, /*indirectFire=*/true, /*rallyRollBonus=*/0);
    for (int r = 1; r <= 5; ++r) {
        const double bonused = calcAttackNumber(st, 0, /*opponentIdx=*/0, fx.unitTypes, fx.weapons, fx.terrFx,
                                                fx.transFx, fx.tileInfo, fx.map, /*indirectFire=*/true,
                                                /*rallyRollBonus=*/r);
        // 4.0 (friendly scale numerator) * 0.2 (FriendlyScale) * 0.02
        // (FinalScale) = 0.016 per roll -- combat.h's own citation has the
        // derivation.
        CHECK(bonused - base == Catch::Approx(r * 0.016).margin(1e-9));
    }
}

// ---------------------------------------------------------------------------
// sweepIdleUnitsForAutoRest -- the AND-form qualification predicate.
// ---------------------------------------------------------------------------

TEST_CASE("sweepIdleUnitsForAutoRest: qualifies ONLY side-matched, active, full-MP, on-board "
          "units -- moved/wrong-side/routed/arriving units are all excluded [RE 004c00b0's "
          "AND-form gate, orders.md §5d]") {
    Fixture fx;
    ScenarioSet set = makeSet(
        {
            makeUnit(1000, 0, 0, 0, 9001, 5, 500, 500),  // idle -- SHOULD qualify
            makeUnit(1001, 0, 1, 0, 9001, 5, 500, 500),  // moved this half -- excluded
            makeUnit(1002, 1, 2, 0, 9001, 5, 500, 500),  // wrong side -- excluded
            makeUnit(1003, 0, 3, 0, 9001, 5, 500, 500),  // routed -- excluded
        },
        fx.unitTypes, fx.weapons);
    // A high-u7 leader so the FUN_00466640 rest/dig-in cap (Stage 9 Task 10)
    // never binds against unit 1000's own stat7 assertion below -- this test
    // is about the qualification gate, not the cap.
    const LeaderRecord commander = rules_test::makeCapNeverBindsLeader();
    for (auto& u : set.roster.units) {
        u.weaponId = 501;
        u.leaderId = commander.id;
    }
    set.roster = resolveRoster(set.roster.units, {commander}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    const int mpCol = findColumn(fx.unitTypes, "MP");
    const int fullMp = cellIntAt(fx.unitTypes, st.units[0].unitTypeIdx, mpCol, 0);
    for (auto& u : st.units) {
        u.mp = fullMp;
        u.stat7 = 50;
        u.stat8 = 50;
    }
    st.units[1].mp = fullMp - 1;   // moved -- mp no longer at the full allotment
    st.units[3].outcomeCode = 2;   // routed -- excluded regardless of mp
    st.supplyPool[0] = 10000;      // ample pool -- applyRest's own affordability gate must clear too

    const IdleAutoRestResult result =
        sweepIdleUnitsForAutoRest(st, /*side=*/0, fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx,
                                  fx.transFx, SupplyTier::kFull, kBeginnerNoLog);
    CHECK(result.unitsRested == 1);          // only unit 1000 qualified
    CHECK(st.units[0].stat7 == 55);          // idle unit got the rest buff: O-Rest -8 -> N 8, f(8, 65) = 5
    CHECK(st.units[0].mp == 0);              // applyRest's own MP-zeroing tail
    CHECK(st.units[1].stat7 == 50);          // moved unit untouched
    CHECK(st.units[1].mp == fullMp - 1);     // its own mp left exactly as set (not re-zeroed)
    CHECK(st.units[3].stat7 == 50);          // routed unit untouched
}

TEST_CASE("sweepIdleUnitsForAutoRest: a pending reinforcement (arrivalTurn>0) never qualifies, "
          "even if it happens to read full MP and outcome 0") {
    Fixture fx;
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, 500, 500)}, fx.unitTypes, fx.weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    const int mpCol = findColumn(fx.unitTypes, "MP");
    st.units[0].mp = cellIntAt(fx.unitTypes, st.units[0].unitTypeIdx, mpCol, 0);
    st.units[0].stat7 = 50;
    st.units[0].arrivalTurn = 3;  // not yet on the map
    st.supplyPool[0] = 10000;

    const IdleAutoRestResult result =
        sweepIdleUnitsForAutoRest(st, /*side=*/0, fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx,
                                  fx.transFx, SupplyTier::kFull, kBeginnerNoLog);
    CHECK(result.unitsRested == 0);
    CHECK(st.units[0].stat7 == 50);
}

// ---------------------------------------------------------------------------
// sweepRoutedUnitsForRally -- both outcomes.
// ---------------------------------------------------------------------------

TEST_CASE("sweepRoutedUnitsForRally: a routed unit that clears the rally threshold gets the "
          "settle bonus AND has outcomeCode reset to 0 [RE 00497f60's success path]") {
    Fixture fx;
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, 500, 500)}, fx.unitTypes, fx.weapons);
    set.roster.units[0].weaponId = 501;
    // A high-u7 leader so the FUN_00466640 rest/dig-in cap (Stage 9 Task 10 --
    // the settle bonus is ALSO a real cap caller, 00466e40/00466ff0) never
    // binds against this test's own stat7/8 assertions below (below-99 by
    // construction) -- this test is about the settle bonus/rally outcome, not
    // the cap, which has its own dedicated tests.
    const LeaderRecord commander = rules_test::makeCapNeverBindsLeader();
    set.roster.units[0].leaderId = commander.id;
    set.roster = resolveRoster(set.roster.units, {commander}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    st.units[0].outcomeCode = 2;  // routed
    st.units[0].stat9 = 99;       // healthy stat9 -> attemptRally clears its threshold
    st.units[0].stat7 = 50;
    st.units[0].stat8 = 50;
    st.units[0].fleeMode = 2;
    st.units[0].fleeTargetHexId = 1015;

    const RoutedRallyResult result =
        sweepRoutedUnitsForRally(st, /*side=*/0, fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx,
                                 kBeginnerNoLog);
    CHECK(result.rallied == 1);
    CHECK(result.forcedRetreat == 0);
    CHECK(st.units[0].outcomeCode == 0);  // GH #20's own reset semantics
    CHECK(st.units[0].fleeMode == 0);     // 'Y' 44c904
    CHECK(st.units[0].fleeTargetHexId == 1015);  // +0xe8 is left
    // The settle runs, but this leader's u8 (+0x70) is 0, read as 1: N' = round(8 * (1 - 30) * 0.025 * 2.5)
    // < 0, so 00466b80 draws nothing (#65). The scaling has its own tests below.
    CHECK(st.units[0].stat7 == 50);
    CHECK(st.units[0].stat8 == 50);
}

TEST_CASE("sweepRoutedUnitsForRally: a routed unit that FAILS the rally threshold runs 00497760 instead, "
          "outcomeCode NOT reset") {
    Fixture fx;
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, 500, 500)}, fx.unitTypes, fx.weapons);
    set.roster.units[0].weaponId = 501;
    // Same cap-never-binds leader as the success-path test above.
    const LeaderRecord commander = rules_test::makeCapNeverBindsLeader();
    set.roster.units[0].leaderId = commander.id;
    set.roster = resolveRoster(set.roster.units, {commander}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    st.units[0].outcomeCode = 2;
    st.units[0].stat9 = 1;  // attackNumber collapses well under any class threshold -> rally fails
    st.units[0].stat7 = 50;
    st.units[0].stat8 = 50;

    const RoutedRallyResult result =
        sweepRoutedUnitsForRally(st, /*side=*/0, fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx,
                                 kBeginnerNoLog);
    CHECK(result.rallied == 0);
    CHECK(result.forcedRetreat == 1);
    // The settle runs before the (failed) rally roll, but with u8 0 it recovers nothing (#65).
    CHECK(st.units[0].stat7 == 50);
}

TEST_CASE("sweepRoutedUnitsForRally: the automatic attempt passes roll=0 to attemptRally, NOT 1 -- "
          "a fixture that fails at roll 0 but would wrongly succeed at roll 1, regression guard "
          "for the raw-byte-confirmed automatic-branch push sequence [RE 00463b40 0x463b6d "
          "'push 0x0', Stage 10 T11 fix round]") {
    Fixture fx;
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, 500, 500)}, fx.unitTypes, fx.weapons);
    set.roster.units[0].weaponId = 501;
    const LeaderRecord commander = rules_test::makeCapNeverBindsLeader();
    set.roster.units[0].leaderId = commander.id;
    set.roster = resolveRoster(set.roster.units, {commander}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    st.units[0].outcomeCode = 2;
    // attackNumber(roll=0) = 1.044 <= 1.05 threshold -> must FAIL (forced
    // retreat). attackNumber(roll=1) = 1.06 > 1.05 -- if the sweep ever
    // mistakenly passed roll=1 here (the manual ladder's own first try)
    // instead of the automatic branch's real roll=0, this unit would
    // erroneously rally instead.
    st.units[0].stat9 = 69;
    st.units[0].stat7 = 50;
    st.units[0].stat8 = 50;

    const RoutedRallyResult result =
        sweepRoutedUnitsForRally(st, /*side=*/0, fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx,
                                 kBeginnerNoLog);
    CHECK(result.rallied == 0);
    CHECK(result.forcedRetreat == 1);
    // roll=0 correctly failed: 00497760 ran, and with no supply hex and no partner it had no path, so the
    // unit surrendered (a rally would have left 0).
    CHECK(st.units[0].outcomeCode == kOutcomeRemoved);
}

TEST_CASE("sweepRoutedUnitsForRally: the settle bonus is ALSO capped by FUN_00466640 -- "
          "00466e40/00466ff0 are real callers too (Stage 9 Task 10), not just applyRest's own "
          "004669a0/00466a80 pair [RE 466640:37-42's two independent ceiling clamps]") {
    Fixture fx;
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/100, /*origMen=*/100)}, fx.unitTypes,
                              fx.weapons);
    set.roster.units[0].weaponId = 501;
    LeaderRecord commander;
    commander.id = 9000;
    commander.u7 = 50;  // +0x6c severity-bias slot
    commander.u8 = 70;  // +0x70: settle d = (70 - 30) * 0.025 = 1.0
    set.roster.units[0].leaderId = commander.id;
    set.roster = resolveRoster(set.roster.units, {commander}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    st.units[0].outcomeCode = 2;  // routed -- qualifies for the sweep
    st.units[0].stat9 = 1;        // rally fails; irrelevant to the settle bonus/cap, which run first
    // strengthFactor = ((100-100)*0.5+100)/100 = 1.0; cap =
    // round(50*1.0*1.4) = 70. O-Rest/H-Rest = -8 (makeAttritionTerrFx) -> N=8
    // each, scaled N' = round(8 * 1.0 * 2.5) = 20, f(20, 65) = 13.
    st.units[0].stat7 = 68;  // 68+13=81 > cap(70) -> clamped DOWN
    st.units[0].stat8 = 40;  // 40+13=53 <= cap(70) -> NOT clamped, rolled value stands

    sweepRoutedUnitsForRally(st, /*side=*/0, fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx,
                             kBeginnerNoLog);
    CHECK(st.units[0].stat7 == 70);
    CHECK(st.units[0].stat8 == 53);
}

// #65: 00466e40/00466ff0 scale the settle N by (leader +0x70 - 30) * 0.025 * m before 00466b80,
// m = 2.5 at difficulty 0 and 2.0 otherwise (no org chart here, so no 3.0 arm: #56 below). Read from
// the recorded calls: both fields' N' per leader rating and difficulty, after the time-of-day boost.
TEST_CASE("sweepRoutedUnitsForRally: the settle N scales by the leader's +0x70 rating and the difficulty (#65)") {
    struct Case {
        int u8, difficulty, timeOfDay, expectedN;
    };
    // O-Rest/H-Rest = -8 (makeAttritionTerrFx): N = 8 (+ time of day).
    const Case cases[] = {
        {70, 0, 0, 20},  // 8 * 1.0 * 2.5
        {70, 1, 0, 16},  // 8 * 1.0 * 2.0
        {70, 2, 0, 16},
        {50, 0, 0, 10},  // 8 * 0.5 * 2.5
        {70, 0, 2, 25},  // (8 + 2) * 1.0 * 2.5: the boost is added before the scaling
        {31, 0, 0, 1},   // round(8 * 0.025 * 2.5) = round(0.5) = 1, half away from zero
        {30, 0, 0, 0},   // d = 0: no recovery
        {10, 0, 0, -10}, // d < 0: N' < 0, 00466b80 draws nothing
    };
    for (const Case& c : cases) {
        INFO("u8 " << c.u8 << " difficulty " << c.difficulty << " tod " << c.timeOfDay);
        Fixture fx;
        ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, 500, 500)}, fx.unitTypes, fx.weapons);
        set.roster.units[0].weaponId = 501;
        LeaderRecord commander = rules_test::makeCapNeverBindsLeader();
        commander.u8 = c.u8;
        set.roster.units[0].leaderId = commander.id;
        set.roster = resolveRoster(set.roster.units, {commander}, {}, fx.unitTypes, fx.weapons);
        BattleState st = buildBattleState(set);
        st.units[0].outcomeCode = 2;
        st.units[0].stat7 = 40;
        st.units[0].stat8 = 40;
        DecrementLog log;
        sweepRoutedUnitsForRally(st, /*side=*/0, fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx,
                                 fx.transFx, StatRollInputs{c.difficulty, c.timeOfDay, &log});
        std::vector<DecrementRecord> settle;
        for (const DecrementRecord& r : log)
            if (r.source == DecrementSource::kRallySettle) settle.push_back(r);
        REQUIRE(settle.size() == 2);
        CHECK(settle[0].stat == 8);  // 00497f60: 00466e40 (stat8), then 00466ff0 (stat7)
        CHECK(settle[1].stat == 7);
        for (const DecrementRecord& r : settle) {
            CHECK(r.n == c.expectedN);
            CHECK(r.after - r.before == (c.expectedN > 0 ? statRollSuccesses(c.expectedN, r.p) : 0));
        }
    }
}

namespace {
// The #65 fixture's routed unit at hex 0 (leader u8 70: d = 1.0), with a commanding HQ (addCommandingHq)
// at `hqHex` in `hqFormation`. Returns the two settle records (stat8, stat7).
std::vector<DecrementRecord> settleWithHq(int difficulty, int hqHex, int hqFormation, bool pending = false) {
    Fixture fx;
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, 500, 500)}, fx.unitTypes, fx.weapons);
    set.roster.units[0].weaponId = 501;
    LeaderRecord commander = rules_test::makeCapNeverBindsLeader();
    commander.u8 = 70;
    set.roster.units[0].leaderId = commander.id;
    set.roster = resolveRoster(set.roster.units, {commander}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    addCommandingHq(st, 0, hqHex, hqFormation, pending);
    st.units[0].outcomeCode = 2;
    st.units[0].stat7 = 40;
    st.units[0].stat8 = 40;
    DecrementLog log;
    sweepRoutedUnitsForRally(st, /*side=*/0, fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx,
                             StatRollInputs{difficulty, 0, &log});
    std::vector<DecrementRecord> settle;
    for (const DecrementRecord& r : log)
        if (r.source == DecrementSource::kRallySettle) settle.push_back(r);
    return settle;
}
}  // namespace

TEST_CASE("#56 settle: m = 3.0 at difficulty 1 and 2 when the commanding HQ is within 3 hexes in formation 1; "
          "2.5 still at 0 [466f3c..466f96]") {
    struct Case {
        int difficulty, hqHex, hqFormation, expectedN;
    };
    // N = 8, d = 1.0. Hex 3 is 3 hexes from hex 0, hex 4 is 4.
    const Case cases[] = {
        {1, 3, 1, 24}, {2, 3, 1, 24},  // 8 * 3.0
        {1, 4, 1, 16}, {2, 4, 1, 16},  // too far: 2.0
        {1, 3, 0, 16}, {2, 3, 0, 16},  // formation 0: 2.0
        {0, 3, 1, 20},                 // difficulty 0: 2.5 regardless
    };
    for (const Case& c : cases) {
        INFO("difficulty " << c.difficulty << " hq hex " << c.hqHex << " formation " << c.hqFormation);
        const std::vector<DecrementRecord> settle = settleWithHq(c.difficulty, c.hqHex, c.hqFormation);
        REQUIRE(settle.size() == 2);
        for (const DecrementRecord& r : settle) CHECK(r.n == c.expectedN);
    }
}

TEST_CASE("#56 settle: the +15 lands on the settle's own 00466b80 at difficulty 2 only, with the same test") {
    const auto pOf = [](int difficulty, int hqHex, int hqFormation, bool pending = false) {
        const std::vector<DecrementRecord> settle = settleWithHq(difficulty, hqHex, hqFormation, pending);
        REQUIRE(settle.size() == 2);
        CHECK(settle[0].p == settle[1].p);
        return settle[0].p;
    };
    const int base = pOf(2, 4, 1);
    CHECK(pOf(2, 3, 1) == base + 15);
    CHECK(pOf(2, 3, 0) == base);
    CHECK(pOf(2, 3, 1, /*pending=*/true) == base + 15);  // a pending HQ at its stored hex
    CHECK(pOf(1, 3, 1) == 50);
    CHECK(pOf(0, 3, 1) == 65);
}

TEST_CASE("#56 the flag-0 callers never take the +15: terrain and hot-lead decrements at difficulty 2") {
    const auto ps = [](bool nearHq) {
        Fixture fx;
        ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, 500, 500)}, fx.unitTypes, fx.weapons);
        set.roster.units[0].weaponId = 501;
        BattleState st = buildBattleState(set);
        addCommandingHq(st, 0, nearHq ? 3 : 5, 1);
        st.units[0].stat7 = st.units[0].stat8 = 50;
        DecrementLog log;
        applyTerrainStatDamage(st, 0, TerrainDamageClass::kDefend, fx.unitTypes, fx.map, fx.tileInfo, fx.terrFx,
                               fx.transFx, StatRollInputs{2, 0, &log});
        applyHotLeadStatDamage(st, 0, TerrainDamageClass::kDefend, 0.5, StatRollInputs{2, 0, &log});
        std::vector<int> out;
        for (const DecrementRecord& r : log) out.push_back(r.p);
        return out;
    };
    const std::vector<int> near = ps(true);
    REQUIRE(near.size() == 4);
    CHECK(near == ps(false));
}

// ---------------------------------------------------------------------------
// The second exchange -- melee only, end to end via resolveAttack. Spec B10
// (#44): exchange 2 runs only for a held Charge (attacker slot outcome 0)
// on a still-held hex; an ordinary melee is one exchange (the oracle fit F1).
// ---------------------------------------------------------------------------

TEST_CASE("resolveAttack: an ordinary melee is ONE exchange -- the defender's terrain-component org call "
          "runs exactly once, whether it stands fast or breaks (spec B10: exchange 2 only for a held "
          "Charge on a still-held hex; the oracle fit F1)") {
    Fixture fx;
    // Terrain magnitude is severity-INDEPENDENT (unlike hot-lead), so this is an EXACT check:
    // O-Defend=8 -> per-exchange N=round(8*0.5)=4, f(4, 65) = 4 -- the decrement record shows each
    // call, so ONE exchange is one kind-3 terrain org record, regardless of whether the defender
    // stands or breaks. (Before Stage 16 T7 the port ran a second re-roll here: two records.)
    struct Run {
        bool broke;
        std::vector<DecrementRecord> defenderTerrainOrg;
    };
    auto runOnce = [&](int defenderCluster) {
        ScenarioSet set = makeSet(
            {
                makeUnit(1000, 0, 0, 0, 9001, 5, 2000, 2000),  // attacker
                makeUnit(2000, 1, 1, 0, 9001, 5, 2000, 2000),  // defender
            },
            fx.unitTypes, fx.weapons);
        for (auto& u : set.roster.units) u.weaponId = 501;  // melee, Range 0
        set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
        BattleState st = buildBattleState(set);
        for (auto& u : st.units) {
            u.stat7 = 99;
            u.stat8 = 99;
            u.stat10 = 99;
            u.stat11 = 99;
            u.supply = 8;  // the ladder's supply rung (supply > 0)
        }
        st.units[1].stat7 = defenderCluster;
        st.units[1].stat10 = defenderCluster;
        st.units[1].stat11 = defenderCluster;

        FixedRng always(0);
        passWorthiness(st.units[0]);
        const AttackResult r = resolveAttack(st, /*attackerIdx=*/0, /*targetHexId=*/1,
                                             {fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx},
                                             always, nullptr);
        REQUIRE(r.ok);
        REQUIRE((r.dispatch == CombatDispatch::kMelee || r.dispatch == CombatDispatch::kRearAttack));
        Run run{r.defenderOutcomeKind != CombatOutcomeKind::kNone, {}};
        for (const DecrementRecord& rec : r.decrementLog)
            if (rec.unitIdx == 1 && rec.source == DecrementSource::kTerrain && rec.stat == 7)
                run.defenderTerrainOrg.push_back(rec);
        return run;
    };

    // Both a standing-fast and a breaking defender occur across the two clusters.
    const Run stood = runOnce(/*defenderCluster=*/99);
    const Run broke = runOnce(/*defenderCluster=*/40);
    REQUIRE_FALSE(stood.broke);
    REQUIRE(broke.broke);
    for (const Run* run : {&stood, &broke}) {
        INFO("broke " << run->broke);
        REQUIRE(run->defenderTerrainOrg.size() == 1);
        for (const DecrementRecord& rec : run->defenderTerrainOrg) {
            CHECK(rec.kind == 3);
            CHECK(rec.n == 4);
            CHECK(rec.after == std::max(1, rec.before - 4));
        }
    }
}

TEST_CASE("resolveAttack: NEITHER kShortNoReturn NOR kRangedMutual's ordinary exchange wears "
          "the attacker via the hot-lead component -- only the melee wrappers' defenders' volleys "
          "(and the still-unported GH #11 duel block) touch attacker-role hot-lead [RE: "
          "0048dee0/0048e740 grepped zero times for a g_ComboAttackerUnit-indexed hot-lead call "
          "outside the duel block]") {
    Fixture fx;
    // `defenderWeaponId` lets the kRangedMutual case give the defender its
    // OWN Range>1 weapon (505) so a genuine return-fire round actually runs
    // (mutual fire is this dispatch's whole point) and produces real,
    // nonzero severity -- unlike a Range-0 defender, which would leave the
    // duel-block/return-fire path structurally unexercised and this test
    // blind to a real regression there, same as the short-range case below
    // was blind to kRangedMutual specifically before this fix round.
    auto attackerHealthLoss = [&](int attackerWeaponId, int defenderWeaponId) {
        ScenarioSet set = makeSet(
            {
                makeUnit(1000, 0, 0, 0, 9001, 5, 2000, 2000),  // attacker
                makeUnit(2000, 1, 1, 0, 9001, 5, 2000, 2000),  // defender (adjacent, hex 1)
            },
            fx.unitTypes, fx.weapons);
        set.roster.units[0].weaponId = attackerWeaponId;
        set.roster.units[1].weaponId = defenderWeaponId;
        set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
        BattleState st = buildBattleState(set);
        for (auto& u : st.units) {
            u.stat7 = 99;
            u.stat8 = 99;
            u.stat10 = 99;
            u.stat11 = 99;
            u.supply = 8;
        }
        passWorthiness(st.units[0]);
        FixedRng always(0);
        const AttackResult r = resolveAttack(st, /*attackerIdx=*/0, /*targetHexId=*/1,
                                             {fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx},
                                             always, nullptr);
        REQUIRE(r.ok);
        // dispatch + attacker's own health loss + this attack's own return-
        // fire casualty count (so the ranged-mutual call site below can
        // confirm real, nonzero severity actually fed the return-fire round
        // rather than silently probing a structurally-blind zero-severity
        // case).
        return std::tuple{r.dispatch, 99 - st.units[0].stat8, r.attackerCasualties};
    };

    // The terrain-only loss, exact (severity-independent): H-Attack 20 for this fixture -> N =
    // round(20 * 0.5) = 10, f(10, 65) = 7, ONE exchange (neither dispatch has a second exchange).
    constexpr int terrainOnlyAttackerLoss = 7;

    // weapon 502 (Range 1, kShortNoReturn -- combat_test_util.h's own
    // citation): no return-fire round exists at all for this dispatch, so
    // there's no severity to feed an attacker-role hot-lead call even if one
    // existed.
    const auto [shortDispatch, shortRangeLoss, shortCasualties] = attackerHealthLoss(502, 501);
    REQUIRE(shortDispatch == CombatDispatch::kShortNoReturn);
    (void)shortCasualties;  // kShortNoReturn has no return-fire round, so this is always 0 -- not asserted
    CHECK(shortRangeLoss == terrainOnlyAttackerLoss);

    // weapon 505 (Range 5, kRangedMutual) attacking, defender ALSO weapon
    // 505 (Range 5) so return fire genuinely runs (mutual fire, this
    // dispatch's whole point). REQUIRE nonzero attackerCasualties confirms
    // real severity actually fed the return-fire round, so this isn't a
    // structurally-blind probe the way a Range-0 defender would be.
    const auto [rangedDispatch, rangedLoss, rangedCasualties] = attackerHealthLoss(505, 505);
    REQUIRE(rangedDispatch == CombatDispatch::kRangedMutual);
    REQUIRE(rangedCasualties > 0);

    // MUTATION TARGET (the team-lead-requested tooth, now covering BOTH
    // dispatch kinds): if a future edit wrongly added an attacker-role
    // hot-lead call to either wrapper's own ordinary exchange, the
    // corresponding loss would exceed this terrain-only ceiling (hot-lead
    // is strictly additive, never negative) -- these equalities are the
    // teeth that catch it.
    CHECK(rangedLoss == terrainOnlyAttackerLoss);
}

TEST_CASE("sweepRoutedUnitsForRally: a non-routed unit (outcomeCode==0) is never touched") {
    Fixture fx;
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, 500, 500)}, fx.unitTypes, fx.weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    st.units[0].outcomeCode = 0;
    st.units[0].stat7 = 50;

    const RoutedRallyResult result =
        sweepRoutedUnitsForRally(st, /*side=*/0, fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx,
                                 kBeginnerNoLog);
    CHECK(result.rallied == 0);
    CHECK(result.forcedRetreat == 0);
    CHECK(st.units[0].stat7 == 50);  // untouched
}

// ---------------------------------------------------------------------------
// planManualRally / commitManualRally / rallyCost -- the manual (player-
// clicked) Rally action, Stage 10 Task 11, orders.md's "1a. Manual Rally"
// section. All fixtures below use unitType 9001 (class 1/Infantry, MP=5,
// threshold 1.05, orders_test.cpp/combat_test_util.h's own shared table) and
// men=15 (chosen, per this task's own brief, so strength*rollsUsed/10 is
// NEVER integral -- e.g. 15*1/10 == 1, not 1.5 -- pinning the signed
// truncating division on both the positive cost and the negative pool
// debit). stat9=99 makes attemptRally ALWAYS true (attackNumber 1.524+ once
// the roll bonus is added, well past the 1.05 threshold at roll 1 already,
// makeAttritionTerrFx's own terrainTerm=3 fixture); stat9=1 makes it ALWAYS
// false even with a roll bonus up to 5 (attackNumber climbs only to 0.036,
// still well under 1.05) -- both exactly the same fixture values the
// pre-existing attemptRally tests above use.
//
// DETERMINISM/ROLL-SENSITIVITY (this task's own required investigation,
// UPDATED per the T11 fix round): `calcAttackNumber` draws no RNG anywhere
// (stat9, leaderStat, terrain, elevation, and now `rallyRollBonus` -- all
// plain reads/arithmetic off `state`/the static tables/the caller-supplied
// roll), so `attemptRally(state, ..., roll)` is a pure function of
// `(state, roll)`: calling it twice with the SAME roll over unchanged state
// always agrees, but calling it with a DIFFERENT roll can now genuinely
// differ (attackNumber climbs by 0.016 per roll, `calcAttackNumber`'s own
// citation has the derivation) -- a real roll of 2, 3, or 4 is reachable
// (see the roll=3/roll=5-exact fixtures below), matching the original. No
// `Rng&` threading is needed anywhere in this file's own
// `planManualRally`/`rallyCost` signatures -- the formula is still
// deterministic, just roll-sensitive now.
// ---------------------------------------------------------------------------

TEST_CASE("rallyCost: strength*rollsUsed/10, signed truncating division -- clears on roll 1, "
          "clears on roll 3 (a genuine mid-ladder roll, now reachable post-T11-fix), and exhausts "
          "to the roll-5 clamp [RE combat_DrlCalcRallyCost 00463aa0]") {
    Fixture fx;
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/15, /*origMen=*/15)}, fx.unitTypes,
                              fx.weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);

    st.units[0].stat9 = 99;  // attemptRally already clears at roll 1 -> ladder resolves on roll 1
    CHECK(rallyCost(st, 0, fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx, fx.tileInfo, fx.map) ==
          1);  // 15*1/10 = 1 (truncated, not rounded to 2)

    // stat9=67: attackNumber(1)=1.028, attackNumber(2)=1.044 (both <=1.05),
    // attackNumber(3)=1.06 (>1.05) -- clears on roll 3 specifically, neither
    // earlier nor by coincidence at roll 1.
    st.units[0].stat9 = 67;
    CHECK(rallyCost(st, 0, fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx, fx.tileInfo, fx.map) ==
          4);  // 15*3/10 = 4 (truncated, not rounded to 5)

    st.units[0].stat9 = 1;  // attemptRally never clears even with the roll bonus -> exhausts to 5
    CHECK(rallyCost(st, 0, fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx, fx.tileInfo, fx.map) ==
          7);  // 15*5/10 = 7 (truncated, not rounded to 8)
}

TEST_CASE("planManualRally: a non-routed unit is refused kNotRouted, state byte-unchanged "
          "[RE 00417d20's outcomeCode==2 entry gate]") {
    Fixture fx;
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, 15, 15)}, fx.unitTypes, fx.weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    st.units[0].outcomeCode = 0;  // active, not routed
    const BattleState before = st;

    const ManualRallyPlan plan =
        planManualRally(st, 0, fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx, fx.tileInfo, fx.map);
    CHECK(plan.refusal == ManualRallyRefusal::kNotRouted);
    CHECK_FALSE(plan.succeeded);
    CHECK(st == before);
}

TEST_CASE("planManualRally: insufficient MP is refused kNotEnoughMp, state byte-unchanged "
          "[RE 00417d20 precondition A]") {
    Fixture fx;
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, 15, 15)}, fx.unitTypes, fx.weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    st.units[0].outcomeCode = 2;
    st.units[0].mp = 4;  // unitType 9001's own MP column is 5 -- one short
    const BattleState before = st;

    const ManualRallyPlan plan =
        planManualRally(st, 0, fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx, fx.tileInfo, fx.map);
    CHECK(plan.refusal == ManualRallyRefusal::kNotEnoughMp);
    CHECK(st == before);
}

TEST_CASE("planManualRally: insufficient pool is refused kInsufficientMorale, carrying cost/pool "
          "for string 201's two %d's, state byte-unchanged [RE 00417d20 precondition B]") {
    Fixture fx;
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, 15, 15)}, fx.unitTypes, fx.weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    st.units[0].outcomeCode = 2;
    st.units[0].stat9 = 99;  // clears the threshold on roll 1 -> cost = 15*1/10 = 1
    st.moralePool[0] = 0;    // pool < cost
    const BattleState before = st;

    const ManualRallyPlan plan =
        planManualRally(st, 0, fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx, fx.tileInfo, fx.map);
    CHECK(plan.refusal == ManualRallyRefusal::kInsufficientMorale);
    CHECK(plan.cost == 1);
    CHECK(plan.pool == 0);
    CHECK(st == before);
}

TEST_CASE("planManualRally: both preconditions clear and the real ladder succeeds on roll 1 -- "
          "pure, no state mutation [RE combat_DrlAttemptRally 00463b40, param_2==0]") {
    Fixture fx;
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/15, 15)}, fx.unitTypes, fx.weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    st.units[0].outcomeCode = 2;
    st.units[0].stat9 = 99;
    st.moralePool[0] = 1000;
    const BattleState before = st;

    const ManualRallyPlan plan =
        planManualRally(st, 0, fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx, fx.tileInfo, fx.map);
    CHECK(plan.refusal == ManualRallyRefusal::kNone);
    CHECK(plan.succeeded);
    CHECK(plan.rollsUsed == 1);
    CHECK(plan.cost == 1);
    CHECK(plan.pool == 1000);
    CHECK(st == before);  // planManualRally never mutates state
}

TEST_CASE("planManualRally: succeeds on a genuine mid-ladder roll 3 -- attackNumber climbs by "
          "0.016/roll and clears the threshold between rolls 2 and 3, not at roll 1 [RE T11 fix "
          "round -- rallyRollBonus]") {
    Fixture fx;
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/15, 15)}, fx.unitTypes, fx.weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    st.units[0].outcomeCode = 2;
    st.units[0].stat9 = 67;  // attackNumber(1)=1.028, (2)=1.044, (3)=1.06 -- clears at roll 3
    st.units[0].historyStat = 0;
    st.moralePool[0] = 1000;
    const BattleState before = st;

    const ManualRallyPlan plan =
        planManualRally(st, 0, fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx, fx.tileInfo, fx.map);
    CHECK(plan.refusal == ManualRallyRefusal::kNone);
    CHECK(plan.succeeded);
    CHECK(plan.rollsUsed == 3);
    CHECK(plan.cost == 4);      // 15*3/10 = 4
    CHECK(plan.pool == 1000);
    CHECK(st == before);  // still pure -- no state mutation

    UndoStack undo;
    const OrderResult r = commitManualRally(st, 0, plan, &undo);
    CHECK(r.ok);
    CHECK(st.units[0].historyStat == 12);   // rollsUsed*4 = 3*4
    CHECK(st.moralePool[0] == 1000 - 4);    // 15*3/-10 = -4 (truncated, not -5)
    CHECK(st.units[0].outcomeCode == 0);
}

TEST_CASE("planManualRally: succeeds EXACTLY on roll 5 (never earlier) -- the loop-bound-4 "
          "mutation-kill fixture: a bound of 4 would wrongly report exhaustion/failure here") {
    Fixture fx;
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/15, 15)}, fx.unitTypes, fx.weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    st.units[0].outcomeCode = 2;
    // attackNumber(1)=0.996, (2)=1.012, (3)=1.028, (4)=1.044 (all <=1.05),
    // (5)=1.06 (>1.05) -- clears ONLY on the fifth and final try.
    st.units[0].stat9 = 65;
    st.moralePool[0] = 1000;

    const ManualRallyPlan plan =
        planManualRally(st, 0, fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx, fx.tileInfo, fx.map);
    CHECK(plan.refusal == ManualRallyRefusal::kNone);
    CHECK(plan.succeeded);
    CHECK(plan.rollsUsed == 5);
    CHECK(plan.cost == 7);  // 15*5/10 = 7 -- same magnitude as an exhausted failure, but succeeded=true
}

TEST_CASE("planManualRally: the real ladder exhausts to 5 misses when the threshold never clears "
          "even with the full roll bonus (roll 5's own attackNumber still well under threshold)") {
    Fixture fx;
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/15, 15)}, fx.unitTypes, fx.weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    st.units[0].outcomeCode = 2;
    st.units[0].stat9 = 1;    // attackNumber(5) = 0.036, nowhere near 1.05
    st.moralePool[0] = 1000;  // ample -- the affordability gate isn't what's under test here

    const ManualRallyPlan plan =
        planManualRally(st, 0, fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx, fx.tileInfo, fx.map);
    CHECK(plan.refusal == ManualRallyRefusal::kNone);
    CHECK_FALSE(plan.succeeded);
    CHECK(plan.rollsUsed == 5);
    CHECK(plan.cost == 7);
}

TEST_CASE("commitManualRally: 'Y' success -- pool debit truncates toward zero on the negative "
          "quotient (-1, not -2), historyStat, mp=0, outcomeCode cleared, undo cleared "
          "[RE input_ApplyRallyCommand 0044c850]") {
    Fixture fx;
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/15, 15)}, fx.unitTypes, fx.weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    st.units[0].outcomeCode = 2;
    st.units[0].stat9 = 99;
    st.units[0].historyStat = 0;
    st.moralePool[0] = 1000;
    st.units[0].fleeMode = 1;
    st.units[0].fleeTargetHexId = 1015;

    const ManualRallyPlan plan =
        planManualRally(st, 0, fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx, fx.tileInfo, fx.map);
    REQUIRE(plan.succeeded);
    REQUIRE(plan.rollsUsed == 1);

    UndoStack undo;
    UndoEntry stale;
    stale.unitIdx = 0;
    stale.before = st.units[0];
    undo.push(stale);
    REQUIRE_FALSE(undo.empty());

    const OrderResult r = commitManualRally(st, 0, plan, &undo);
    CHECK(r.ok);
    CHECK(st.moralePool[0] == 999);       // 1000 + 15*1/-10 = 1000-1 (truncated, not -2)
    CHECK(st.units[0].historyStat == 4);  // rollsUsed*4
    CHECK(st.units[0].mp == 0);
    CHECK(st.units[0].outcomeCode == 0);  // 'Y' -- the second writer of outcomeCode==0
    CHECK(st.units[0].fleeMode == 0);     // 44c904
    CHECK(st.units[0].fleeTargetHexId == 1015);
    CHECK(undo.empty());
}

TEST_CASE("commitManualRally: 'B' failure -- same pool/historyStat/mp mechanics but outcomeCode "
          "stays routed, undo still cleared [RE input_ApplyRallyFailCommand 0044ca90]") {
    Fixture fx;
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/15, 15)}, fx.unitTypes, fx.weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    st.units[0].outcomeCode = 2;
    st.units[0].stat9 = 1;
    st.units[0].historyStat = 0;
    st.moralePool[0] = 1000;
    st.units[0].fleeMode = 2;

    const ManualRallyPlan plan =
        planManualRally(st, 0, fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx, fx.tileInfo, fx.map);
    REQUIRE_FALSE(plan.succeeded);
    REQUIRE(plan.rollsUsed == 5);

    UndoStack undo;
    UndoEntry stale;
    stale.unitIdx = 0;
    stale.before = st.units[0];
    undo.push(stale);

    const OrderResult r = commitManualRally(st, 0, plan, &undo);
    CHECK(r.ok);  // 'B' is a real, successful apply of the failure consequence -- not itself an error
    CHECK(st.moralePool[0] == 993);        // 1000 + 15*5/-10 = 1000-7 (truncated, not -8)
    CHECK(st.units[0].historyStat == 20);  // 5*4
    CHECK(st.units[0].mp == 0);
    CHECK(st.units[0].outcomeCode == 2);  // 'B' never clears it -- stays routed
    CHECK(st.units[0].fleeMode == 2);     // nor the flee mode
    CHECK(undo.empty());
}

TEST_CASE("commitManualRally: a refused plan (never committed by a real caller, defensive-only "
          "here) is a no-op -- no state change, undo left untouched") {
    Fixture fx;
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, 15, 15)}, fx.unitTypes, fx.weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    st.units[0].outcomeCode = 0;  // not routed

    ManualRallyPlan plan;
    plan.refusal = ManualRallyRefusal::kNotRouted;
    const BattleState before = st;

    UndoStack undo;
    UndoEntry stale;
    stale.unitIdx = 0;
    stale.before = st.units[0];
    undo.push(stale);

    const OrderResult r = commitManualRally(st, 0, plan, &undo);
    CHECK_FALSE(r.ok);
    CHECK(r.reason == "Rally is not available -- unit is not routed");
    CHECK(st == before);
    CHECK_FALSE(undo.empty());  // untouched, not cleared -- commitManualRally never ran the real effects
}

TEST_CASE("commitManualRally: a kNotEnoughMp-refused plan returns the exact kRallyNotEnoughMpText "
          "(string 199, no runtime substitution needed) -- no-op, state unchanged") {
    Fixture fx;
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, 15, 15)}, fx.unitTypes, fx.weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    st.units[0].outcomeCode = 2;

    ManualRallyPlan plan;
    plan.refusal = ManualRallyRefusal::kNotEnoughMp;
    const BattleState before = st;

    const OrderResult r = commitManualRally(st, 0, plan, nullptr);
    CHECK_FALSE(r.ok);
    CHECK(r.reason == kRallyNotEnoughMpText);
    CHECK(st == before);
}

TEST_CASE("commitManualRally: a kInsufficientMorale-refused plan returns a short reason -- no-op, "
          "state unchanged") {
    Fixture fx;
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, 15, 15)}, fx.unitTypes, fx.weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    st.units[0].outcomeCode = 2;

    ManualRallyPlan plan;
    plan.refusal = ManualRallyRefusal::kInsufficientMorale;
    plan.cost = 4;
    plan.pool = 0;
    const BattleState before = st;

    const OrderResult r = commitManualRally(st, 0, plan, nullptr);
    CHECK_FALSE(r.ok);
    CHECK(r.reason == "Insufficient Army morale to rally");
    CHECK(st == before);
}

// ---------------------------------------------------------------------------
// #84: 00497f60 skips the roster record after a deleted unit. 0046c670 (497fd5, or 00497760's
// own delete at 497832) shifts every later record down one slot and the loop still steps
// `add esi, 0xf8; inc ebx` (497fdd..497fe3).
// ---------------------------------------------------------------------------

namespace {

// One roster row for the sweep tests: `trapped` units sit on hex 0 with every on-map neighbour
// blocked and fail the rally (stat9 1), so the forced retreat destroys them; the others are
// healthy (stat9 99) and rally if the walk visits them.
struct SweepRow {
    int side = 0;
    bool trapped = false;
    int arrivalTurn = 0;
    int hexId = 303;
};

struct SweepBoard {
    Fixture fx;
    ScenarioSet set;
    BattleState st;

    explicit SweepBoard(const std::vector<SweepRow>& rows) {
        std::vector<UnitRecord> units;
        const LeaderRecord commander = rules_test::makeCapNeverBindsLeader();
        for (size_t i = 0; i < rows.size(); ++i) {
            const SweepRow& r = rows[i];
            UnitRecord u = makeUnit(1000 + int(i), r.side, r.trapped ? 0 : r.hexId, r.arrivalTurn, 9001, 5, 500, 500);
            u.weaponId = 501;
            u.leaderId = commander.id;
            units.push_back(u);
        }
        set = makeSet(units, fx.unitTypes, fx.weapons);
        set.roster = resolveRoster(units, {commander}, {}, fx.unitTypes, fx.weapons);
        for (int hex : {1, 100, 101}) rules_test::setHexTerrain(rules_test::hexRef(fx.map, hex), -1, fx.tileInfo);
        st = buildBattleState(set);
        for (BattleUnit& u : st.units) {
            const SweepRow& r = rows[size_t(u.rosterIndex)];
            u.outcomeCode = kOutcomeRouted;
            u.stat9 = r.trapped ? 1 : 99;
            u.stat7 = 50;
            u.stat8 = 50;
        }
    }
    BattleUnit& byRoster(int rosterIndex) { return st.units[size_t(*st.stateIndexForRoster(rosterIndex))]; }
    RoutedRallyResult sweep(int side = 0) {
        return sweepRoutedUnitsForRally(st, side, fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx,
                                        fx.transFx, kBeginnerNoLog);
    }
};

}  // namespace

TEST_CASE("A rally sweep deletion reorders the other side's stacks", "[stack101]") {
    SweepBoard b({{0, true}, {1, false, 0, 404}, {1, false}});
    b.st.moveUnit(1, 303);
    REQUIRE(b.st.unitsAt(303) == std::vector<int>{2, 1});
    REQUIRE(b.sweep().destroyed == 1);
    CHECK(b.st.unitsAt(303) == std::vector<int>{1, 2});
}

TEST_CASE("sweepRoutedUnitsForRally: the unit after a destroyed one is not visited (#84)") {
    SweepBoard b({{0, true}, {0, false}});
    const RoutedRallyResult result = b.sweep();
    CHECK(result.destroyed == 1);
    CHECK(b.byRoster(0).outcomeCode == 5);
    CHECK(result.rallied == 0);
    CHECK(b.byRoster(1).outcomeCode == 2);  // skipped: still routed
}

TEST_CASE("sweepRoutedUnitsForRally: 00497760's early delete (497832) skips the next record too (#84)",
          "[stage44]") {
    // Roster 0 fails its rally (stat9 1) at its flee target (mode 2, target its own hex): 00497760 deletes it
    // on entry. Roster 1, routed and healthy, is never visited: no settle, no rally roll, no flight.
    SweepBoard b({{0, false}, {0, false}});
    BattleUnit& a = b.byRoster(0);
    a.stat9 = 1;
    a.fleeMode = 2;
    a.fleeTargetHexId = a.hexId;
    const BattleUnit next = b.byRoster(1);
    const RoutedRallyResult result = b.sweep();
    CHECK(result.destroyed == 1);
    CHECK(result.rallied == 0);
    REQUIRE(result.routFlights.size() == 1);
    CHECK(result.routFlights[0].exit == RoutExit::kEarlyDelete);
    CHECK(result.routFlights[0].unitIdx == *b.st.stateIndexForRoster(0));
    CHECK(b.byRoster(0).outcomeCode == kOutcomeRemoved);
    CHECK(b.byRoster(1) == next);  // untouched, still routed
}

TEST_CASE("sweepRoutedUnitsForRally: two deletes in one sweep each skip their own next record (#84)") {
    SweepBoard b({{0, true}, {0, false}, {0, true}, {0, false}});
    const RoutedRallyResult result = b.sweep();
    CHECK(result.destroyed == 2);
    CHECK(result.rallied == 0);
    CHECK(b.byRoster(1).outcomeCode == 2);
    CHECK(b.byRoster(3).outcomeCode == 2);
}

TEST_CASE("sweepRoutedUnitsForRally: a unit before the destroyed one is visited as usual (#84)") {
    SweepBoard b({{0, false}, {0, true}});
    const RoutedRallyResult result = b.sweep();
    CHECK(result.destroyed == 1);
    CHECK(result.rallied == 1);
    CHECK(b.byRoster(0).outcomeCode == 0);
}

TEST_CASE("sweepRoutedUnitsForRally: a unit deleted before the sweep is not a roster record, so the skip "
          "passes over it to the next unit (#84)") {
    SweepBoard b({{0, true}, {0, false}, {0, false}});
    b.byRoster(1).outcomeCode = kOutcomeRemoved;  // deleted by an earlier attack's tail
    const RoutedRallyResult result = b.sweep();
    CHECK(result.destroyed == 1);
    CHECK(result.rallied == 0);
    CHECK(b.byRoster(2).outcomeCode == 2);
}

TEST_CASE("sweepRoutedUnitsForRally: a pending reinforcement is a roster record and takes the skip (#84)") {
    SweepBoard b({{0, true}, {0, false, /*arrivalTurn=*/5}, {0, false}});
    REQUIRE(b.st.pendingReinforcements.size() == 1);
    const RoutedRallyResult result = b.sweep();
    CHECK(result.destroyed == 1);
    CHECK(result.rallied == 1);
    CHECK(b.byRoster(2).outcomeCode == 0);
}

TEST_CASE("sweepRoutedUnitsForRally: an other-side record after the destroyed unit takes the skip (#84)") {
    SweepBoard b({{0, true}, {1, false, 0, 505}, {0, false}});
    const RoutedRallyResult result = b.sweep();
    CHECK(result.destroyed == 1);
    CHECK(result.rallied == 1);
    CHECK(b.byRoster(1).outcomeCode == 2);  // other side: never swept
    CHECK(b.byRoster(2).outcomeCode == 0);
}

TEST_CASE("sweepRoutedUnitsForRally: the walk is in roster order, not state.units order (#84)") {
    // Roster 0 is a reinforcement that arrived after roster 1 was placed, so it sits last in
    // state.units. Walked in roster order it is destroyed first and roster 1 is skipped.
    SweepBoard b({{0, true, /*arrivalTurn=*/2}, {0, false}});
    REQUIRE(b.st.pendingReinforcements.size() == 1);
    BattleUnit arrived = b.st.pendingReinforcements.front();
    b.st.pendingReinforcements.clear();
    arrived.arrivalTurn = 0;
    arrived.hexId = 0;
    arrived.outcomeCode = kOutcomeRouted;
    arrived.stat9 = 1;
    arrived.stat7 = 50;
    arrived.stat8 = 50;
    b.st.addUnit(arrived);
    REQUIRE(b.st.units.back().rosterIndex == 0);
    const RoutedRallyResult result = b.sweep();
    CHECK(result.destroyed == 1);
    CHECK(result.rallied == 0);
    CHECK(b.byRoster(1).outcomeCode == 2);
}

// ---------------------------------------------------------------------------
// #83: a sweep delete that leaves the swept side with no living unit ends the battle. 0046c670's
// tail (46c810) re-enters 004bf710; the port ends in both phase cases (Andy's ruling) and skips
// 004c02d0. These run the real sweep through endHalf, side 1 ending so side 0 is swept.
// ---------------------------------------------------------------------------

namespace {

EndHalfResult endHalfWithSweep(SweepBoard& b, int firstPlayer) {
    b.st.firstPlayer = firstPlayer;
    b.st.currentSide = 1;
    for (BattleUnit& u : b.st.units)
        if (u.side == 1) u.fired = true;  // cleared by 004c02d0's resets when they run
    return TurnController::endHalf(b.st, {b.fx.unitTypes, b.fx.weapons, b.fx.map, b.fx.tileInfo, b.fx.terrFx,
                                          b.fx.transFx}, /*dayHalf=*/false,
                                   [&](BattleState& s) { return b.sweep(s.currentSide).sideEliminated; });
}

bool otherSideFired(const SweepBoard& b) {
    for (const BattleUnit& u : b.st.units)
        if (u.side == 1) return u.fired;
    return false;
}

}  // namespace

TEST_CASE("endHalf: a sweep delete that empties the new side ends the battle and skips 004c02d0, "
          "for either first player (#83)") {
    for (const int firstPlayer : {0, 1}) {
        CAPTURE(firstPlayer);
        // The record after the deleted one is the other side's: the original's post-shift side read
        // (46c7e4..46c7fb) would miss this; the port tests the deleted unit's own side.
        SweepBoard b({{0, true}, {1, false, 0, 505}});
        const EndHalfResult r = endHalfWithSweep(b, firstPlayer);
        CHECK(b.byRoster(0).outcomeCode == kOutcomeRemoved);
        CHECK(r.battleEnd.over);
        CHECK(r.battleEnd.reason == BattleEndReason::kOwnEliminated);
        CHECK(r.battleEnd.winningSide == 1);
        CHECK(r.arrivals.empty());
        CHECK(otherSideFired(b));  // no resets
        CHECK(b.st.currentSide == 0);
        CHECK(r.turnAdvanced == (firstPlayer == 0));
    }
}

TEST_CASE("endHalf: an early delete (00497760 497832) that empties the new side ends the battle (#83)",
          "[stage44]") {
    SweepBoard b({{0, false}, {1, false, 0, 505}});
    BattleUnit& a = b.byRoster(0);
    a.stat9 = 1;
    a.fleeMode = 2;
    a.fleeTargetHexId = a.hexId;
    const EndHalfResult r = endHalfWithSweep(b, 0);
    CHECK(b.byRoster(0).outcomeCode == kOutcomeRemoved);
    CHECK(r.battleEnd.over);
    CHECK(r.battleEnd.reason == BattleEndReason::kOwnEliminated);
    CHECK(otherSideFired(b));  // no resets
}

TEST_CASE("endHalf: the deleted unit being the last roster record still ends the battle (#83)") {
    SweepBoard b({{1, false, 0, 505}, {0, true}});
    const EndHalfResult r = endHalfWithSweep(b, 0);
    CHECK(r.battleEnd.over);
    CHECK(otherSideFired(b));
}

TEST_CASE("endHalf: a sweep delete that leaves the side a living unit does not end the battle (#83)") {
    for (const int firstPlayer : {0, 1}) {
        CAPTURE(firstPlayer);
        SweepBoard b({{0, true}, {0, false}, {1, false, 0, 505}});  // roster 1 is skipped (#84) but alive
        const EndHalfResult r = endHalfWithSweep(b, firstPlayer);
        CHECK(b.byRoster(0).outcomeCode == kOutcomeRemoved);
        CHECK_FALSE(r.battleEnd.over);
        CHECK_FALSE(otherSideFired(b));  // resets ran
    }
}

TEST_CASE("endHalf: a living pending reinforcement keeps the swept side alive (#83)") {
    for (const int firstPlayer : {0, 1}) {
        CAPTURE(firstPlayer);
        SweepBoard b({{0, true}, {0, false, /*arrivalTurn=*/9}, {1, false, 0, 505}});
        REQUIRE(b.st.pendingReinforcements.size() == 1);
        const EndHalfResult r = endHalfWithSweep(b, firstPlayer);
        CHECK(b.byRoster(0).outcomeCode == kOutcomeRemoved);
        CHECK_FALSE(r.battleEnd.over);
        CHECK_FALSE(otherSideFired(b));
    }
}

TEST_CASE("endHalf: a new side already empty with no sweep delete does not end the battle there (#83)") {
    SweepBoard b({{1, false, 0, 505}});
    const EndHalfResult r = endHalfWithSweep(b, 0);
    CHECK_FALSE(r.battleEnd.over);
    CHECK_FALSE(otherSideFired(b));
}
