// Term-level [RE] tests for Stage 11 Task 3: `chargeReadiness` (FUN_00465100)
// and `planCharge` (`combat_DrlCheckAttackMoraleAffordable`, `00464a70`) --
// see combat.h's own `chargeReadiness`/`calcAttackNumber` citations and
// orders.h's own `planCharge` citation for the full raw-byte derivations
// this file's fixtures are hand-derived against. No recorded-output
// assertions: every expected number below is derived from the fixture's own
// values in each test's own comment, matching attrition_test.cpp's
// (Rally section) own convention.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "combat_test_util.h"
#include "gamedata/roster.h"
#include "rules/battle_state.h"
#include "rules/combat.h"
#include "rules/orders.h"
#include "rules_test_util.h"

using namespace cwg2;
using namespace cwg2::rules_test;

namespace {

// A charge-specific TerrFx table (class 1 and class 5, both formation 0,
// tileId 1 "Grass" matching combat_test_util.h's makeUniform* pieces) with
// Morale (column index 16, kTerrFxHeader's own citation) forced to 0 for
// BOTH rows -- unlike makeUniformTerrFx()'s Morale=1/makeAttritionTerrFx()'s
// Morale=3, zeroing this term lets every planCharge fixture below control
// `calcAttackNumber`'s own attackNumber purely through `stat9`/leaderStat/
// the elevation term, without an extra unresolved-to-the-reader terrain
// constant folded into the hand-derived expected numbers.
TerrFxTable makeChargeTerrFx() {
    const std::string tsv =
        kTerrFxHeader +
        "1\tGrass\t1\t0\tGrass\t0\t1\t3\t0\t3\t0\t1\t6\t2\t0\t0\t0\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tGrass\r\n"
        "1\tGrass\t5\t0\tGrass\t0\t1\t3\t0\t3\t0\t1\t6\t2\t0\t0\t0\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tGrass\r\n";
    return parseTerrFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TERRFX.TXT");
}

struct Fixture {
    SpreadTable unitTypes = makeUnitTypes();
    SpreadTable weapons = makeWeapons();
    ScenarioMap map = makeUniformMap(3, 3);
    TileInfoTable tileInfo = makeUniformTileInfo();
    TerrFxTable terrFx = makeChargeTerrFx();
    TransFxTable transFx = makeUniformTransFx();
};

// Common two-unit setup used by most planCharge fixtures below: a charger
// (index 0, unitType 9001 -- class 1/Infantry, threshold 1.4) at hexId 0,
// weapon 501 (melee, Range 0 -- WEAPON.TXT-driven signed-square elevation
// gate, combat.h's own calcAttackNumber citation), and a defender (index 1,
// side 1) standing on `targetHexId`. `fromHexId` (100) and `targetHexId` (1)
// both resolve to elevGrid 0 on the plain uniform map, so the elevation term
// is 0 throughout unless a test overrides `fx.map` -- isolating the ladder/
// gate arithmetic from the elevation term (covered by its own dedicated
// tests below).
ScenarioSet makeChargeSet(Fixture& fx, int chargerMen, int defenderMen) {
    ScenarioSet set = makeSet({makeUnit(2000, 0, /*hexId=*/0, 0, 9001, /*mp=*/5, chargerMen, chargerMen),
                               makeUnit(3000, 1, /*hexId=*/1, 0, 9001, /*mp=*/5, defenderMen, defenderMen)},
                              fx.unitTypes, fx.weapons);
    set.roster.units[0].weaponId = 501;
    set.roster.units[1].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    return set;
}

}  // namespace

// ---------------------------------------------------------------------------
// chargeReadiness [RE FUN_00465100]
// ---------------------------------------------------------------------------

TEST_CASE("chargeReadiness: ((stat7*4 + u7) * 0.2 - abs(elev)*elev) * 0.02, elev = target.elevGrid - "
          "from.elevGrid, from-hex != unit's own hex (proves fromHexId, not unit.hexId, is read) "
          "[RE FUN_00465100]") {
    Fixture fx;
    // unit's own hex (0) carries a DECOY elevation (9) distinct from both
    // fromHexId (1, elev 3) and targetHexId (2, elev 7) -- a bug that
    // silently read unit.hexId here instead of the explicit fromHexId
    // parameter would combine elev 7-9=-2 (signedSquare -4) instead of the
    // correct 7-3=4 (signedSquare 16), a result this test's own Approx
    // would catch.
    fx.map.hexes[0].elevGrid = 9;  // hexId 0 -- unit's own hex (unused by the formula)
    fx.map.hexes[1].elevGrid = 3;  // hexId 1 -- fromHexId
    fx.map.hexes[2].elevGrid = 7;  // hexId 2 -- targetHexId

    LeaderRecord commander;
    commander.id = 9100;
    commander.u7 = 50;
    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/0, 0, 9001, 5, 50, 50)}, fx.unitTypes, fx.weapons);
    set.roster.units[0].leaderId = commander.id;
    set.roster = resolveRoster(set.roster.units, {commander}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    REQUIRE(st.units[0].leaderIdx >= 0);
    st.units[0].stat7 = 15;

    // elev = 7-3 = 4; signedSquare = abs(4)*4 = 16.
    // readiness = ((15*4 + 50)*0.2 - 16) * 0.02 = ((60+50)*0.2-16)*0.02
    //           = (110*0.2-16)*0.02 = (22-16)*0.02 = 6*0.02 = 0.12.
    CHECK(chargeReadiness(st, 0, /*targetHexId=*/2, /*fromHexId=*/1, fx.unitTypes, fx.map) ==
          Catch::Approx(0.12).margin(1e-9));
}

// ---------------------------------------------------------------------------
// planCharge -- threshold selection [RE 00464a70]
// ---------------------------------------------------------------------------

TEST_CASE("planCharge: threshold is 1.2 for class 5 + formation 0 (mounted cavalry) -- readiness "
          "pinned between 0.9 and 1.1 so ONLY the threshold choice decides the readiness gate "
          "[RE 00464a70]") {
    Fixture fx;
    // stat7=63, no leader (u7=0 -- leaderInfluenceValue's own no-leader
    // fallback), elev=0 (plain uniform map): readiness = (63*4)*0.2*0.02 =
    // 252*0.004 = 1.008 -- in [0.9, 1.1]. threshold(1.2)-0.3 = 0.9 <= 1.008
    // -- passes.
    ScenarioSet set =
        makeSet({makeUnit(2000, 0, /*hexId=*/0, 0, /*unitTypeId=*/9005, 5, 50, 50)}, fx.unitTypes, fx.weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    st.units[0].stat7 = 63;
    st.units[0].supply = 8;
    st.units[0].formation = 0;

    // targetHexId 201 carries no occupant -- the free-charge short-circuit
    // (step 5) resolves AFTER the readiness gate passes.
    const ChargePlan plan = planCharge(st, 0, /*targetHexId=*/201, /*fromHexId=*/100, fx.unitTypes, fx.weapons,
                                       fx.terrFx, fx.transFx, fx.tileInfo, fx.map);
    CHECK(plan.refusal == ChargeRefusal::kNone);
    CHECK_FALSE(plan.needsConfirm);
    CHECK(plan.rollsUsed == 0);
    CHECK(plan.cost == 0);
}

TEST_CASE("planCharge: threshold is 1.4 for every non-(class5+formation0) unit -- the SAME "
          "readiness (1.008, stat7=63) that clears class 5's 1.2 threshold now falls short of "
          "1.4-0.3=1.1, refusing kLosingHeart [RE 00464a70]") {
    Fixture fx;
    ScenarioSet set =
        makeSet({makeUnit(2000, 0, /*hexId=*/0, 0, /*unitTypeId=*/9001, 5, 50, 50)}, fx.unitTypes, fx.weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    st.units[0].stat7 = 63;
    st.units[0].supply = 8;

    const ChargePlan plan = planCharge(st, 0, /*targetHexId=*/201, /*fromHexId=*/100, fx.unitTypes, fx.weapons,
                                       fx.terrFx, fx.transFx, fx.tileInfo, fx.map);
    CHECK(plan.refusal == ChargeRefusal::kLosingHeart);
}

// ---------------------------------------------------------------------------
// planCharge -- refusal ladder, in 00464a70's own order
// ---------------------------------------------------------------------------

TEST_CASE("planCharge: readiness < threshold-0.3 refuses kLosingHeart BEFORE any pool check -- a "
          "pool of 0 must not change the answer [RE 00464a70]") {
    Fixture fx;
    ScenarioSet set =
        makeSet({makeUnit(2000, 0, /*hexId=*/0, 0, /*unitTypeId=*/9001, 5, 50, 50)}, fx.unitTypes, fx.weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    st.units[0].stat7 = 0;   // readiness = 0 (no leader -> u7=0, elev=0)
    st.units[0].supply = 8;
    st.moralePool[0] = 0;    // MUST NOT flip the answer to kInsufficientMorale

    const ChargePlan plan = planCharge(st, 0, /*targetHexId=*/201, /*fromHexId=*/100, fx.unitTypes, fx.weapons,
                                       fx.terrFx, fx.transFx, fx.tileInfo, fx.map);
    CHECK(plan.refusal == ChargeRefusal::kLosingHeart);
    CHECK(plan.cost == 0);
    CHECK(plan.pool == 0);
}

TEST_CASE("planCharge: the readiness gate's own margin is EXACTLY 0.3 (raw .rdata _DAT_004ea1e0), "
          "not some other constant -- readiness pinned between threshold-0.3 and threshold-0.2 so "
          "only the 0.3 margin decides [RE 00464a70]") {
    Fixture fx;
    ScenarioSet set =
        makeSet({makeUnit(2000, 0, /*hexId=*/0, 0, /*unitTypeId=*/9001, 5, 50, 50)}, fx.unitTypes, fx.weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    // readiness = 72*0.016 = 1.152 -- threshold(1.4)-0.3=1.1 (1.152>=1.1,
    // passes); threshold-0.2=1.2 (1.152<1.2, would wrongly refuse if the
    // margin constant were 0.2 instead of 0.3).
    st.units[0].stat7 = 72;
    st.units[0].supply = 8;

    const ChargePlan plan = planCharge(st, 0, /*targetHexId=*/201, /*fromHexId=*/100, fx.unitTypes, fx.weapons,
                                       fx.terrFx, fx.transFx, fx.tileInfo, fx.map);
    CHECK(plan.refusal == ChargeRefusal::kNone);  // passes the gate -> reaches the empty-hex free charge
}

TEST_CASE("planCharge: attack number above threshold at roll 0 is a FREE charge -- kNone, "
          "needsConfirm=false, rollsUsed=0, cost=0 [RE 00464a70]") {
    Fixture fx;
    ScenarioSet set = makeChargeSet(fx, /*chargerMen=*/50, /*defenderMen=*/50);
    BattleState st = buildBattleState(set);
    st.units[0].stat7 = 100;  // readiness = 100*0.016 = 1.6 -- passes threshold(1.4)-0.3=1.1
    st.units[0].stat8 = 50;
    st.units[0].stat9 = 90;   // an(roll=0) = 90*0.016 = 1.44 > 1.4 -- free charge at step 4
    st.units[0].supply = 8;
    st.units[1].stat7 = 50;
    st.units[1].stat8 = 50;  // troopsInHex = organizationStrength(50,50,50) = 20 (see ladder test's own derivation)

    const ChargePlan plan =
        planCharge(st, 0, /*targetHexId=*/1, /*fromHexId=*/100, fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx,
                  fx.tileInfo, fx.map);
    CHECK(plan.refusal == ChargeRefusal::kNone);
    CHECK_FALSE(plan.needsConfirm);
    CHECK(plan.rollsUsed == 0);
    CHECK(plan.cost == 0);
}

TEST_CASE("planCharge: an empty target hex is the SAME free-charge return as an cleared threshold "
          "-- kNone, needsConfirm=false [RE 00464a70]") {
    Fixture fx;
    ScenarioSet set =
        makeSet({makeUnit(2000, 0, /*hexId=*/0, 0, /*unitTypeId=*/9001, 5, 50, 50)}, fx.unitTypes, fx.weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    st.units[0].stat7 = 100;  // readiness 1.6 -- passes the gate
    st.units[0].supply = 8;

    // targetHexId 201 -- no unit ever placed there.
    const ChargePlan plan = planCharge(st, 0, /*targetHexId=*/201, /*fromHexId=*/100, fx.unitTypes, fx.weapons,
                                       fx.terrFx, fx.transFx, fx.tileInfo, fx.map);
    CHECK(plan.refusal == ChargeRefusal::kNone);
    CHECK_FALSE(plan.needsConfirm);
    CHECK(plan.rollsUsed == 0);
    CHECK(plan.cost == 0);
}

TEST_CASE("planCharge: effectiveStrength(unit)/troopsInHex > 6.0 is the SAME free-charge return -- "
          "kNone, needsConfirm=false [RE 00464a70]") {
    Fixture fx;
    ScenarioSet set = makeChargeSet(fx, /*chargerMen=*/100, /*defenderMen=*/1);
    BattleState st = buildBattleState(set);
    st.units[0].stat7 = 100;  // readiness 1.6 -- passes the gate; ALSO feeds effectiveStrength below
    st.units[0].stat8 = 100;
    st.units[0].stat9 = 1;    // an(roll=0) = 1*0.016 = 0.016 <= 1.4 -- does NOT free-charge at step 4
    st.units[0].supply = 8;
    st.units[1].stat7 = 1;
    st.units[1].stat8 = 1;    // organizationStrength(1,1,1): f(1)=(1+99*0.25)*0.01=0.2575; 0.2575^2*1=
                              // 0.066 -> round 0 -> floored to 1 (men>0) -- troopsInHex = 1

    // effectiveStrength(charger) = organizationStrength(100,100,100): f(100)=1.0 both -> 100*1*1=100.
    // ratio = 100/1 = 100 > 6.0 -- free charge.
    const ChargePlan plan =
        planCharge(st, 0, /*targetHexId=*/1, /*fromHexId=*/100, fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx,
                  fx.tileInfo, fx.map);
    CHECK(plan.refusal == ChargeRefusal::kNone);
    CHECK_FALSE(plan.needsConfirm);
    CHECK(plan.rollsUsed == 0);
    CHECK(plan.cost == 0);
}

TEST_CASE("planCharge: the roll ladder clears on a genuine roll 3 (the 0.016/roll term, "
          "stat9-driven, no leader) -- cost prices off units[0], a DIFFERENT unit from the "
          "charger (men=97 -> cost 58, truncated) [RE 00464a70, RE 00464a70:54 pricing quirk]") {
    Fixture fx;
    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/50, 0, 9001, 5, /*men=*/97, 97),   // index 0: pricing ref
                               makeUnit(2000, 0, /*hexId=*/0, 0, 9001, 5, 50, 50),            // index 1: charger
                               makeUnit(3000, 1, /*hexId=*/1, 0, 9001, 5, 50, 50)},           // index 2: defender
                              fx.unitTypes, fx.weapons);
    set.roster.units[1].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    st.units[1].stat7 = 100;  // readiness 1.6 -- passes
    st.units[1].stat8 = 50;
    st.units[1].stat9 = 85;   // an(0)=85*0.016=1.36<=1.4; an(1)=86*0.016=1.376<=1.4;
                              // an(2)=87*0.016=1.392<=1.4; an(3)=88*0.016=1.408>1.4 -- clears at roll 3
    st.units[1].supply = 8;
    st.units[2].stat7 = 50;
    st.units[2].stat8 = 50;   // troopsInHex(hex 1) = organizationStrength(50,50,50) = 20 (below)
    st.moralePool[0] = 1000;  // ample -- affordability isn't what's under test here

    const ChargePlan plan =
        planCharge(st, 1, /*targetHexId=*/1, /*fromHexId=*/100, fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx,
                  fx.tileInfo, fx.map);
    CHECK(plan.refusal == ChargeRefusal::kNone);
    CHECK(plan.needsConfirm);
    CHECK(plan.rollsUsed == 3);
    CHECK(plan.cost == 58);  // 97*3/5 = 58.2 -> truncated to 58, NOT the charger's own 50*3/5=30
    CHECK(plan.pool == 1000);
}

TEST_CASE("planCharge: the ladder clears EXACTLY on roll 5 (never earlier) -- the loop-bound-4 "
          "mutation-kill fixture: a bound of 4 would wrongly report kLosingHeart here [RE "
          "00464a70]") {
    Fixture fx;
    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/50, 0, 9001, 5, /*men=*/50, 50),   // index 0: pricing ref
                               makeUnit(2000, 0, /*hexId=*/0, 0, 9001, 5, 50, 50),            // index 1: charger
                               makeUnit(3000, 1, /*hexId=*/1, 0, 9001, 5, 50, 50)},           // index 2: defender
                              fx.unitTypes, fx.weapons);
    set.roster.units[1].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    st.units[1].stat7 = 100;
    st.units[1].stat8 = 50;
    // an(4)=(83+4)*0.016=87*0.016=1.392<=1.4; an(5)=(83+5)*0.016=88*0.016=
    // 1.408>1.4 -- clears ONLY on the fifth and final try.
    st.units[1].stat9 = 83;
    st.units[1].supply = 8;
    st.units[2].stat7 = 50;
    st.units[2].stat8 = 50;
    st.moralePool[0] = 1000;

    const ChargePlan plan =
        planCharge(st, 1, /*targetHexId=*/1, /*fromHexId=*/100, fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx,
                  fx.tileInfo, fx.map);
    CHECK(plan.refusal == ChargeRefusal::kNone);
    CHECK(plan.needsConfirm);
    CHECK(plan.rollsUsed == 5);
    CHECK(plan.cost == 50);  // units[0].men=50 * 5/5 = 50
}

TEST_CASE("planCharge: no roll (1..5) clears the threshold -- exhausts to kLosingHeart [RE "
          "00464a70]") {
    Fixture fx;
    ScenarioSet set = makeChargeSet(fx, /*chargerMen=*/50, /*defenderMen=*/50);
    BattleState st = buildBattleState(set);
    st.units[0].stat7 = 100;  // readiness 1.6 -- passes
    st.units[0].stat8 = 50;
    st.units[0].stat9 = 1;    // an(5) = (1+5)*0.016 = 0.096 -- nowhere near threshold 1.4
    st.units[0].supply = 8;
    st.units[1].stat7 = 50;
    st.units[1].stat8 = 50;   // troopsInHex = 20, ratio(charger ES 31 / 20 = 1.55) <= 6 -- doesn't free-charge
    st.moralePool[0] = 1000;

    const ChargePlan plan =
        planCharge(st, 0, /*targetHexId=*/1, /*fromHexId=*/100, fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx,
                  fx.tileInfo, fx.map);
    CHECK(plan.refusal == ChargeRefusal::kLosingHeart);
}

TEST_CASE("planCharge: cost==0 (units[0].men=4, rollsUsed=1 -> 4*1/5=0) refuses kLosingHeart -- "
          "00464a70's own fall-through, NOT a free charge [RE 00464a70:66]") {
    Fixture fx;
    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/50, 0, 9001, 5, /*men=*/4, 4),     // index 0: pricing ref
                               makeUnit(2000, 0, /*hexId=*/0, 0, 9001, 5, 50, 50),            // index 1: charger
                               makeUnit(3000, 1, /*hexId=*/1, 0, 9001, 5, 50, 50)},           // index 2: defender
                              fx.unitTypes, fx.weapons);
    set.roster.units[1].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    st.units[1].stat7 = 100;
    st.units[1].stat8 = 50;
    st.units[1].stat9 = 87;   // an(0)=87*0.016=1.392<=1.4; an(1)=88*0.016=1.408>1.4 -- rollsUsed=1
    st.units[1].supply = 8;
    st.units[2].stat7 = 50;
    st.units[2].stat8 = 50;
    st.moralePool[0] = 1000;

    const ChargePlan plan =
        planCharge(st, 1, /*targetHexId=*/1, /*fromHexId=*/100, fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx,
                  fx.tileInfo, fx.map);
    CHECK(plan.refusal == ChargeRefusal::kLosingHeart);
}

TEST_CASE("planCharge: pool < cost refuses kInsufficientMorale, cost/pool filled for string 36's "
          "two %d's [RE 00464a70]") {
    Fixture fx;
    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/50, 0, 9001, 5, /*men=*/97, 97),
                               makeUnit(2000, 0, /*hexId=*/0, 0, 9001, 5, 50, 50),
                               makeUnit(3000, 1, /*hexId=*/1, 0, 9001, 5, 50, 50)},
                              fx.unitTypes, fx.weapons);
    set.roster.units[1].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    st.units[1].stat7 = 100;
    st.units[1].stat8 = 50;
    st.units[1].stat9 = 85;   // clears at roll 3, cost = 97*3/5 = 58 (as the ladder test above)
    st.units[1].supply = 8;
    st.units[2].stat7 = 50;
    st.units[2].stat8 = 50;
    st.moralePool[0] = 10;   // < 58

    const ChargePlan plan =
        planCharge(st, 1, /*targetHexId=*/1, /*fromHexId=*/100, fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx,
                  fx.tileInfo, fx.map);
    CHECK(plan.refusal == ChargeRefusal::kInsufficientMorale);
    CHECK(plan.cost == 58);
    CHECK(plan.pool == 10);
}

TEST_CASE("planCharge: supply < 2 refuses kNotEnoughSupply on an otherwise-clear confirm path -- "
          "overrides the ladder's own kNone [RE combat_DrlCanWeAttack 00491260:83]") {
    Fixture fx;
    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/50, 0, 9001, 5, /*men=*/97, 97),
                               makeUnit(2000, 0, /*hexId=*/0, 0, 9001, 5, 50, 50),
                               makeUnit(3000, 1, /*hexId=*/1, 0, 9001, 5, 50, 50)},
                              fx.unitTypes, fx.weapons);
    set.roster.units[1].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    st.units[1].stat7 = 100;
    st.units[1].stat8 = 50;
    st.units[1].stat9 = 85;  // clears at roll 3, cost 58 -- everything else clear
    st.units[1].supply = 1;  // ONE short
    st.units[2].stat7 = 50;
    st.units[2].stat8 = 50;
    st.moralePool[0] = 1000;

    const ChargePlan plan =
        planCharge(st, 1, /*targetHexId=*/1, /*fromHexId=*/100, fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx,
                  fx.tileInfo, fx.map);
    CHECK(plan.refusal == ChargeRefusal::kNotEnoughSupply);
    CHECK_FALSE(plan.needsConfirm);
}

TEST_CASE("planCharge: supply < 2 ALSO refuses kNotEnoughSupply on the FREE-charge path (attack "
          "number above threshold) -- string 44 applies to both [RE combat_DrlCanWeAttack "
          "00491260:83]") {
    Fixture fx;
    ScenarioSet set = makeChargeSet(fx, /*chargerMen=*/50, /*defenderMen=*/50);
    BattleState st = buildBattleState(set);
    st.units[0].stat7 = 100;
    st.units[0].stat8 = 50;
    st.units[0].stat9 = 90;  // an(0) = 1.44 > 1.4 -- free charge
    st.units[0].supply = 1;  // ONE short
    st.units[1].stat7 = 50;
    st.units[1].stat8 = 50;

    const ChargePlan plan =
        planCharge(st, 0, /*targetHexId=*/1, /*fromHexId=*/100, fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx,
                  fx.tileInfo, fx.map);
    CHECK(plan.refusal == ChargeRefusal::kNotEnoughSupply);
    CHECK_FALSE(plan.needsConfirm);
    CHECK(plan.rollsUsed == 0);
    CHECK(plan.cost == 0);
}

TEST_CASE("planCharge: threads fromHexId into calcAttackNumber's ownHexOverride, NOT unit.hexId -- "
          "a decoy elevation at the unit's own hex would flip this outcome to a free charge if the "
          "override were dropped [RE 00464a70:16,45]") {
    Fixture fx;
    fx.map.hexes[0].elevGrid = 20;  // hexId 0 -- unit's OWN hex: a decoy, must NOT be read
    fx.map.hexes[1].elevGrid = 4;   // hexId 1 -- fromHexId
    fx.map.hexes[2].elevGrid = 8;   // hexId 2 -- targetHexId

    ScenarioSet set = makeSet({makeUnit(2000, 0, /*hexId=*/0, 0, 9001, 5, 50, 50),
                               makeUnit(3000, 1, /*hexId=*/2, 0, 9001, 5, 50, 50)},
                              fx.unitTypes, fx.weapons);
    set.roster.units[0].weaponId = 501;  // Range 0 -- elevation delta runs through the signed-square gate
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    // readiness (chargeReadiness, SAME target/from hexes, elev=8-4=4,
    // signedSquare=16): ((100*4+0)*0.2-16)*0.02 = (80-16)*0.02 = 1.28 --
    // passes threshold(1.4)-0.3=1.1.
    st.units[0].stat7 = 100;
    st.units[0].stat8 = 50;
    st.units[0].stat9 = 50;
    st.units[0].supply = 8;
    st.units[1].stat7 = 50;
    st.units[1].stat8 = 50;
    st.moralePool[0] = 1000;

    // CORRECT (fromHexId=1, elev=8-4=4, signedSquare=16): an(roll) =
    // (((50+roll)*4)*0.2-16)*0.02 -- roll 1: (51*0.8-16)*0.02=(40.8-16)*0.02
    // =0.496; roll 5: (55*0.8-16)*0.02=(44-16)*0.02=0.56 -- NEVER clears
    // 1.4 -> kLosingHeart.
    // WRONG (using unit.hexId=0, elev=8-20=-12, signedSquare=-144): an(0) =
    // ((200)*0.2+144)*0.02 = (40+144)*0.02 = 3.68 > 1.4 -- would wrongly
    // free-charge at step 4 instead.
    const ChargePlan plan =
        planCharge(st, 0, /*targetHexId=*/2, /*fromHexId=*/1, fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx,
                  fx.tileInfo, fx.map);
    CHECK(plan.refusal == ChargeRefusal::kLosingHeart);
}

TEST_CASE("[INV] planCharge is pure -- state is byte-identical before/after, and takes no Rng& "
          "(structurally draws no RNG)") {
    Fixture fx;
    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/50, 0, 9001, 5, /*men=*/97, 97),
                               makeUnit(2000, 0, /*hexId=*/0, 0, 9001, 5, 50, 50),
                               makeUnit(3000, 1, /*hexId=*/1, 0, 9001, 5, 50, 50)},
                              fx.unitTypes, fx.weapons);
    set.roster.units[1].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    st.units[1].stat7 = 100;
    st.units[1].stat8 = 50;
    st.units[1].stat9 = 85;
    st.units[1].supply = 8;
    st.units[2].stat7 = 50;
    st.units[2].stat8 = 50;
    st.moralePool[0] = 1000;
    const BattleState before = st;

    const ChargePlan plan =
        planCharge(st, 1, /*targetHexId=*/1, /*fromHexId=*/100, fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx,
                  fx.tileInfo, fx.map);
    REQUIRE(plan.refusal == ChargeRefusal::kNone);
    REQUIRE(plan.needsConfirm);
    CHECK(st == before);

    // Calling again with the SAME state agrees exactly -- pure function of
    // (state, unitIdx, targetHexId, fromHexId, tables).
    const ChargePlan again =
        planCharge(st, 1, /*targetHexId=*/1, /*fromHexId=*/100, fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx,
                  fx.tileInfo, fx.map);
    CHECK(again.refusal == plan.refusal);
    CHECK(again.rollsUsed == plan.rollsUsed);
    CHECK(again.cost == plan.cost);
    CHECK(st == before);
}
