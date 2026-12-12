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

#include <algorithm>
#include <fstream>

#include "combat_test_util.h"
#include "gamedata/roster.h"
#include "rules/battle_state.h"
#include "rules/combat.h"
#include "rules/orders.h"
#include "rules/presentation.h"
#include "rules_test_util.h"
#include "shell/combat_log.h"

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

// Three-unit setup for `resolveAttack`'s own the accepted Charge (`AttackOptions::eligibility.charge == ChargeIntent::kAccepted`) tests
// below (Stage 11 Task 4): index 0 is the PRICING-REFERENCE unit (side/
// position irrelevant to combat -- `resolveAttack` debits/credits THIS
// unit's own `men`/`historyStat`, never the actual charger, per the
// original's own never-written `DAT_005f3168` BSS global, `AttackResult::
// chargeCost`'s own citation), placed off-board at hexId 50 -- never
// targeted, never adjacent to anything -- the SAME "index 0: pricing ref"
// placement the multi-unit `planCharge` fixtures above already use. Index 1
// is the charger/attacker at hexId 0; index 2 is the defender at hexId 1
// (adjacent -- `makeChargeSet`'s own hex pair, reused). `attackerWeaponId`
// defaults to 501 (melee, Range 0); the ranged-ignore test below overrides
// it to reach a non-melee dispatch.
ScenarioSet makeAttackChargeSet(Fixture& fx, int pricingMen, int chargerMen, int defenderMen,
                                int attackerWeaponId = 501) {
    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/50, 0, 9001, 5, pricingMen, pricingMen),
                               makeUnit(2000, 0, /*hexId=*/0, 0, 9001, 5, chargerMen, chargerMen),
                               makeUnit(3000, 1, /*hexId=*/1, 0, 9001, 5, defenderMen, defenderMen)},
                              fx.unitTypes, fx.weapons);
    set.roster.units[1].weaponId = attackerWeaponId;
    set.roster.units[2].weaponId = 501;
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
    // stat7=63, no leader (u7=1 -- leaderInfluenceValue's clamped no-leader
    // reading), elev=0 (plain uniform map): readiness = (63*4+1)*0.2*0.02 =
    // 253*0.004 = 1.012 -- in [0.9, 1.1]. threshold(1.2)-0.3 = 0.9 <= 1.012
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
          "readiness (1.012, stat7=63) that clears class 5's 1.2 threshold now falls short of "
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
    st.units[0].stat7 = 0;   // readiness = 0.004 (no leader -> u7=1, elev=0)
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
    // readiness = 72*0.016 + 0.004 (leaderless u7 = 1) = 1.156 -- threshold(1.4)-0.3=1.1
    // (1.156>=1.1, passes); threshold-0.2=1.2 (1.156<1.2, would wrongly refuse if the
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
    st.units[0].stat7 = 100;  // readiness = 100*0.016 + 0.004 = 1.604 -- passes 1.4-0.3=1.1
    st.units[0].stat8 = 50;
    st.units[0].stat9 = 90;   // an(roll=0) = 90*0.016 + 0.004 = 1.444 > 1.4 -- free charge at step 4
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
    st.units[0].stat7 = 100;  // readiness 1.604 -- passes the gate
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
    st.units[0].stat7 = 100;  // readiness 1.604 -- passes the gate; ALSO feeds effectiveStrength below
    st.units[0].stat8 = 100;
    st.units[0].stat9 = 1;    // an(roll=0) = 1*0.016 + 0.004 = 0.02 <= 1.4 -- does NOT free-charge at step 4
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
    st.units[1].stat7 = 100;  // readiness 1.604 -- passes
    st.units[1].stat8 = 50;
    st.units[1].stat9 = 85;   // an(r)=(85+r)*0.016+0.004: an(0)=1.364, an(1)=1.38, an(2)=1.396 <= 1.4;
                              // an(3)=1.412>1.4 -- clears at roll 3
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
    // an(4)=(83+4)*0.016+0.004=1.396<=1.4; an(5)=(83+5)*0.016+0.004=1.412>1.4
    // -- clears ONLY on the fifth and final try.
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
    st.units[0].stat7 = 100;  // readiness 1.604 -- passes
    st.units[0].stat8 = 50;
    st.units[0].stat9 = 1;    // an(5) = (1+5)*0.016 + 0.004 = 0.1 -- nowhere near threshold 1.4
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
    st.units[1].stat9 = 87;   // an(0)=87*0.016+0.004=1.396<=1.4; an(1)=1.412>1.4 -- rollsUsed=1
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
    // signedSquare=16): ((100*4+1)*0.2-16)*0.02 = (80.2-16)*0.02 = 1.284 --
    // passes threshold(1.4)-0.3=1.1.
    st.units[0].stat7 = 100;
    st.units[0].stat8 = 50;
    st.units[0].stat9 = 50;
    st.units[0].supply = 8;
    st.units[1].stat7 = 50;
    st.units[1].stat8 = 50;
    st.moralePool[0] = 1000;

    // CORRECT (fromHexId=1, elev=8-4=4, signedSquare=16): an(roll) =
    // (((50+roll)*4+1)*0.2-16)*0.02 -- roll 1: (205*0.2-16)*0.02=(41-16)*0.02
    // =0.5; roll 5: (221*0.2-16)*0.02=(44.2-16)*0.02=0.564 -- NEVER clears
    // 1.4 -> kLosingHeart.
    // WRONG (using unit.hexId=0, elev=8-20=-12, signedSquare=-144): an(0) =
    // ((200+1)*0.2+144)*0.02 = (40.2+144)*0.02 = 3.684 > 1.4 -- would wrongly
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

// ---------------------------------------------------------------------------
// resolveAttack -- the accepted Charge (eligibility.charge == kAccepted) [RE 0044d2b0:24-32, 00491260:78-84,
// 0048e740:38-39, 0048dee0:34-35; the melee exchange-2 gate is spec B10]
// (Stage 11 Task 4)
// ---------------------------------------------------------------------------

TEST_CASE("[INV] AttackOptions{} default-constructs to the pre-fold three-parameter defaults -- "
          "kNone/0/0, plus charge=false/chargeRolls=0") {
    AttackOptions opts;
    CHECK(opts.choice == StackTargetChoice::kNone);
    CHECK(opts.eligibility.difficulty == 0);
    CHECK(opts.timeOfDayBonus == 0);
    CHECK(opts.eligibility.charge == ChargeIntent::kNone);
    CHECK(opts.chargeRolls == 0);
}

TEST_CASE("resolveAttack: an accepted Charge with chargeRolls=3 debits moralePool via units[0] "
          "(NOT the attacker), credits units[0].historyStat by the roll count, and leaves the "
          "supply debit at the existing flat -1 (the two-supply rule is a GATE, not an extra "
          "consumer) [RE 0044d2b0:24-32]") {
    // A DELTA comparison against a charge=false run at the SAME seed/fixture
    // (rather than an absolute post-attack `moralePool`/`historyStat`
    // value): the attack itself already moves `moralePool` via the
    // PRE-EXISTING `comboMoraleAndVp` mechanism (AttackResult::
    // attackerMoraleChange/defenderMoraleChange's own citation) and can move
    // the ATTACKER's own `historyStat` via the PRE-EXISTING CR 0x18 melee
    // writer -- both unrelated to the charge option. Reusing the SAME
    // guaranteed-rout defender shape as the "does NOT skip" retreat test
    // below keeps the underlying combat (casualties, outcome, `comboMorale
    // AndVp`'s own inputs) byte-identical between the two runs, isolating
    // the charge's own two side effects to a clean before/after delta.
    Fixture fx;
    fx.map = makeUniformMap(6, 6);
    auto run = [&](bool charge) {
        ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/500, 0, 9001, 5, 97, 97),      // pricing ref
                                   makeUnit(2000, 0, /*hexId=*/101, 0, 9001, 5, 2000, 2000),  // charger
                                   makeUnit(3000, 1, /*hexId=*/102, 0, 9001, 5, 100, 100)},   // defender
                                  fx.unitTypes, fx.weapons);
        set.roster.units[1].weaponId = 501;
        set.roster.units[2].weaponId = 501;
        set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
        BattleState st = buildBattleState(set);
        standInLine(st.units[2]);  // an ordinary melee (not a 00463840 surprise target)
        st.units[1].supply = 8;
        st.units[2].supply = 8;
        st.moralePool[0] = 1000;

        FixedRng rng(0);
        AttackOptions opts;
        opts.eligibility.charge = charge ? ChargeIntent::kAccepted : ChargeIntent::kNone;
        opts.chargeRolls = charge ? 3 : 0;
        passMeleeLadder(st.units[1]);
        const AttackResult r = resolveAttack(st, /*attackerIdx=*/1, /*targetHexId=*/102,
                                             {fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx},
                                             rng, nullptr, opts);
        REQUIRE(r.ok);
        REQUIRE(r.dispatch == CombatDispatch::kMelee);
        return std::pair{r, st};
    };

    const auto [rCharge, stCharge] = run(true);
    const auto [rPlain, stPlain] = run(false);

    CHECK(rCharge.charged);
    // cost = units[0].men * rolls / 5 = 97*3/5 = 291/5 = 58 (truncated).
    CHECK(rCharge.chargeCost == 58);
    CHECK_FALSE(rPlain.charged);
    CHECK(rPlain.chargeCost == 0);

    // pool += men*rolls/-5 = 291/-5 = -58 (C++ integer division truncates
    // toward zero, matching the original's own `idiv`) -- NOT -59.
    CHECK(stCharge.moralePool[0] == stPlain.moralePool[0] - 58);
    // historyStat += rolls (payload[8] itself, unclamped) -- NOT the cost.
    CHECK(stCharge.units[0].historyStat == stPlain.units[0].historyStat + 3);
    // The charger's own historyStat is untouched BY THE CHARGE specifically
    // -- the pricing quirk lands on units[0], never the attacker (whatever
    // the pre-existing CR 0x18 writer independently does to units[1] is the
    // SAME in both runs).
    CHECK(stCharge.units[1].historyStat == stPlain.units[1].historyStat);
    // Supply: the two-supply GATE demanded >=2 to attempt; consumption
    // itself stays the existing flat -1 (CR 0xd) either way -- identical
    // between the two runs, not an extra -1 for the charge.
    CHECK(stCharge.units[1].supply == stPlain.units[1].supply);
    CHECK(rCharge.supplyCost == 1);
}

TEST_CASE("resolveAttack: melee and rear Charge debit the pre-attack pool and credit unit-zero history") {
    Fixture fx;
    // Zero weapon power leaves each side with the casualty floor of one.
    // Their equal casualty-ratio terms cancel in comboMoraleAndVp, so this
    // fixture exposes the Charge debit directly in the post-attack pool.
    // High organization also keeps the pre-fire break predictor from adding
    // an unrelated outcome-class morale change.
    fx.weapons.rows[0][2] = "0";  // Power
    fx.weapons.rows[0][3] = "0";  // HandtoHand
    for (const bool rear : {false, true}) {
        ScenarioSet set = makeAttackChargeSet(fx, /*pricingMen=*/97, /*chargerMen=*/2000, /*defenderMen=*/2000);
        BattleState st = buildBattleState(set);
        standInLine(st.units[2]);  // an ordinary melee (not a 00463840 surprise target)
        st.units[1].supply = 8;
        st.units[2].supply = 8;
        st.units[1].stat7 = st.units[1].stat8 = 99;
        st.units[1].stat9 = st.units[1].stat10 = st.units[1].stat11 = 99;
        st.units[2].stat7 = st.units[2].stat8 = 99;
        st.units[2].stat10 = st.units[2].stat11 = 99;
        if (rear) st.units[2].attackedFromDir.fill(true);
        st.moralePool[0] = 1000;

        constexpr int rollsUsed = 3;
        const int expectedCost = st.units[0].men * rollsUsed / 5;
        const int poolBefore = st.moralePool[0];
        const int historyBefore = st.units[0].historyStat;
        FixedRng rng(0);
        AttackOptions opts;
        opts.eligibility.charge = ChargeIntent::kAccepted;
        opts.chargeRolls = rollsUsed;
        const AttackResult r = resolveAttack(st, 1, 1,
                                             {fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx},
                                             rng, nullptr, opts);
        INFO("rear=" << rear);
        REQUIRE(r.ok);
        CHECK(r.dispatch == (rear ? CombatDispatch::kRearAttack : CombatDispatch::kMelee));
        CHECK(r.charged);
        CHECK(r.chargeCost == expectedCost);
        // The equal casualty-floor losses cancel in the aggregate, so the pool shows the Charge debit alone.
        CHECK(r.attackerMoraleChange == 0);
        CHECK(st.moralePool[0] == poolBefore - expectedCost);
        CHECK(st.units[0].historyStat == historyBefore + rollsUsed);
    }
}

TEST_CASE("resolveAttack: the Charge credit lands before CR 1 setup, so every stat9 store of the attack reads "
          "unit zero's credited history [RE 0044d2b0 44d383 before 44d3c2; #105]",
          "[stage28][charge-credit-order]") {
    // Unit zero is the charger here (makeChargeSet: index 0 attacks index 1), so the credit's reader is the
    // attacker's own refresh. 0.2 x history is the only history term in 00467860: 0 at history 0, 1 at 5.
    // Credited first, the tail's refresh (the attack's last stat9 store) reads history 5 and the record
    // stays consistent with its own history. Credited after the exchange, it read 0 and stat9 is one low.
    Fixture fx;
    const RuleTables tables{fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx};
    ScenarioSet set = makeChargeSet(fx, /*chargerMen=*/2000, /*defenderMen=*/2000);
    BattleState st = buildBattleState(set);
    standInLine(st.units[1]);
    st.units[0].supply = 8;
    st.units[1].supply = 8;
    st.moralePool[0] = 1000;
    REQUIRE(st.units[0].historyStat == 0);
    passMeleeLadder(st.units[0]);

    FixedRng rng(0);
    AttackOptions opts;
    opts.eligibility.charge = ChargeIntent::kAccepted;
    opts.chargeRolls = 5;
    const AttackResult r = resolveAttack(st, /*attackerIdx=*/0, /*targetHexId=*/1,
                                         {fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx},
                                         rng, nullptr, opts);
    REQUIRE(r.ok);
    REQUIRE(r.charged);
    REQUIRE(r.exchanges == 1);  // no CR 0x18 (exchange 2 only), so the credit is the only history write
    REQUIRE(st.units[0].men > 0);
    CHECK(st.units[0].historyStat == 5);

    BattleState refreshed = st;
    const int consistent = refreshUnitMorale(refreshed, 0, tables);
    BattleState uncredited = st;
    uncredited.units[0].historyStat = 0;
    REQUIRE(refreshUnitMorale(uncredited, 0, tables) == consistent - 1);  // the order is visible here
    CHECK(st.units[0].stat9 == consistent);
}

TEST_CASE("resolveAttack: an accepted Charge with a MELEE (Range 0) attacker at supply==1 is "
          "rejected kChargeNotEnoughSupplyText, leaving state untouched [RE combat_DrlCanWeAttack "
          "00491260:78-84, input_HandleAttackClick 00416c10:29-40]") {
    Fixture fx;
    ScenarioSet set = makeAttackChargeSet(fx, 97, 200, 200);
    BattleState st = buildBattleState(set);
    st.units[1].supply = 1;  // one short of the charge's own supply-2 demand
    st.moralePool[0] = 1000;
    passMeleeLadder(st.units[1]);
    const BattleState before = st;

    FixedRng rng(32767);
    AttackOptions opts;
    opts.eligibility.charge = ChargeIntent::kAccepted;
    opts.chargeRolls = 3;
    const AttackResult r = resolveAttack(st, /*attackerIdx=*/1, /*targetHexId=*/1,
                                         {fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx},
                                         rng, nullptr, opts);
    REQUIRE_FALSE(r.ok);
    CHECK(r.reason == std::string(kChargeNotEnoughSupplyText));
    CHECK(r.refusal == AttackRefusal::kChargeNoSupply);  // 00491260 rung 8 via ChargeIntent::kAccepted
    CHECK(st == before);
}

TEST_CASE("resolveAttack: an accepted Charge with the attacker at EXACTLY supply==2 (the gate's "
          "own boundary) proceeds -- charged==true, supply ends at 1 (the ordinary flat -1, not an "
          "extra charge-specific consumption) [RE 00491260:83]") {
    Fixture fx;
    ScenarioSet set = makeAttackChargeSet(fx, 97, 200, 200);
    BattleState st = buildBattleState(set);
    st.units[1].supply = 2;  // exactly the gate's own minimum -- must NOT refuse
    st.moralePool[0] = 1000;

    FixedRng rng(32767);
    AttackOptions opts;
    opts.eligibility.charge = ChargeIntent::kAccepted;
    opts.chargeRolls = 3;
    passMeleeLadder(st.units[1]);
    const AttackResult r = resolveAttack(st, /*attackerIdx=*/1, /*targetHexId=*/1,
                                         {fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx},
                                         rng, nullptr, opts);
    REQUIRE(r.ok);
    CHECK(r.charged);
    CHECK(st.units[1].supply == 1);
    CHECK(r.supplyCost == 1);
}

TEST_CASE("resolveAttack: an accepted Charge with a Range==1 (kShortNoReturn) attacker at "
          "supply==1 is ALSO rejected kChargeNotEnoughSupplyText -- the gate is keyed on Range<=1, "
          "not on melee dispatch specifically [RE combat_DrlCanWeAttack 00491260:78-84, "
          "input_HandleAttackClick 00416c10:29-40 (Range<=1 dispatches through CanWeAttack too)]") {
    Fixture fx;
    ScenarioSet set = makeAttackChargeSet(fx, 97, 200, 200, /*attackerWeaponId=*/502);  // Range 1
    BattleState st = buildBattleState(set);
    st.units[1].supply = 1;
    st.moralePool[0] = 1000;
    passMeleeLadder(st.units[1]);
    const BattleState before = st;

    FixedRng rng(32767);
    AttackOptions opts;
    opts.eligibility.charge = ChargeIntent::kAccepted;
    opts.chargeRolls = 3;
    const AttackResult r = resolveAttack(st, /*attackerIdx=*/1, /*targetHexId=*/1,
                                         {fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx},
                                         rng, nullptr, opts);
    REQUIRE_FALSE(r.ok);
    CHECK(r.reason == std::string(kChargeNotEnoughSupplyText));
    CHECK(r.refusal == AttackRefusal::kChargeNoSupply);  // 00491260 rung 8 via ChargeIntent::kAccepted
    CHECK(st == before);
}

TEST_CASE("resolveAttack: an accepted Charge with a RANGED (Range>1) attacker at supply==1 "
          "PROCEEDS instead of being gated -- 00416c10:29-40's own `range<=1` assertion means a "
          "Range>1 attacker never reaches combat_DrlCanWeAttack's supply-2 demand at all "
          "[RE input_HandleAttackClick 00416c10:29-40]") {
    Fixture fx;
    ScenarioSet set = makeAttackChargeSet(fx, 97, 200, 200, /*attackerWeaponId=*/505);  // Range 5
    BattleState st = buildBattleState(set);
    st.units[1].supply = 1;  // would refuse a Range<=1 attacker -- must NOT refuse this one
    passWorthiness(st.units[1]);
    st.moralePool[0] = 1000;

    FixedRng rng(32767);
    AttackOptions opts;
    opts.eligibility.charge = ChargeIntent::kAccepted;
    opts.chargeRolls = 3;
    const AttackResult r = resolveAttack(st, /*attackerIdx=*/1, /*targetHexId=*/1,
                                         {fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx},
                                         rng, nullptr, opts);
    REQUIRE(r.ok);
    REQUIRE(r.dispatch == CombatDispatch::kRangedMutual);
    // The ordinary flat -1 still applies (CR 0xd) -- only the CHARGE's own
    // extra demand is skipped for a ranged attacker.
    CHECK(st.units[1].supply == 0);
    // And the charge option itself is still ignored on this dispatch (the
    // ranged-ignored test below has the full rationale) -- reaching combat
    // at all does not mean the charge silently "worked."
    CHECK_FALSE(r.charged);
    CHECK(r.chargeCost == 0);
}

TEST_CASE("resolveAttack: an accepted Charge on a ranged (Range>1) attack is ignored -- no "
          "debit, no historyStat credit, charged=false [RE 0048e740:38-39]") {
    // Compared against a charge=false run at the SAME seed rather than an
    // absolute post-attack value (this attack's own comboMoraleAndVp
    // mechanism moves `moralePool` regardless of charge, this test's own
    // debit-test sibling above has the full rationale) -- "ignored" here
    // means the charge=true and charge=false runs land on the IDENTICAL
    // pool/historyStat, not that the pool never moves at all.
    Fixture fx;
    auto run = [&](bool charge) {
        ScenarioSet set = makeAttackChargeSet(fx, /*pricingMen=*/97, /*chargerMen=*/200, /*defenderMen=*/200,
                                              /*attackerWeaponId=*/505);  // Range 5 -- kRangedMutual dispatch
        BattleState st = buildBattleState(set);
        st.units[1].supply = 8;
        st.units[2].supply = 8;
        passWorthiness(st.units[1]);
        st.moralePool[0] = 1000;

        FixedRng rng(32767);
        AttackOptions opts;
        opts.eligibility.charge = charge ? ChargeIntent::kAccepted : ChargeIntent::kNone;
        opts.chargeRolls = charge ? 3 : 0;
        const AttackResult r = resolveAttack(st, /*attackerIdx=*/1, /*targetHexId=*/1,
                                             {fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx},
                                             rng, nullptr, opts);
        REQUIRE(r.ok);
        REQUIRE(r.dispatch == CombatDispatch::kRangedMutual);
        return std::pair{r, st};
    };

    const auto [rCharge, stCharge] = run(true);
    const auto [rPlain, stPlain] = run(false);
    CHECK_FALSE(rCharge.charged);
    CHECK(rCharge.chargeCost == 0);
    CHECK(stCharge.moralePool[0] == stPlain.moralePool[0]);
    CHECK(stCharge.units[0].historyStat == stPlain.units[0].historyStat);
}

TEST_CASE("resolveAttack: an accepted Charge on a Range==1 (0048dee0's own \"medium\"/"
          "short-no-return) attack is ALSO ignored, the same as a truly ranged one [RE "
          "0048dee0:34-35]") {
    Fixture fx;
    auto run = [&](bool charge) {
        ScenarioSet set = makeAttackChargeSet(fx, 97, 200, 200, /*attackerWeaponId=*/502);  // Range 1
        BattleState st = buildBattleState(set);
        st.units[1].supply = 8;
        st.units[2].supply = 8;
        st.moralePool[0] = 1000;

        FixedRng rng(32767);
        AttackOptions opts;
        opts.eligibility.charge = charge ? ChargeIntent::kAccepted : ChargeIntent::kNone;
        opts.chargeRolls = charge ? 3 : 0;
        passMeleeLadder(st.units[1]);
        const AttackResult r = resolveAttack(st, /*attackerIdx=*/1, /*targetHexId=*/1,
                                             {fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx},
                                             rng, nullptr, opts);
        REQUIRE(r.ok);
        REQUIRE(r.dispatch == CombatDispatch::kShortNoReturn);
        return std::pair{r, st};
    };

    const auto [rCharge, stCharge] = run(true);
    const auto [rPlain, stPlain] = run(false);
    CHECK_FALSE(rCharge.charged);
    CHECK(rCharge.chargeCost == 0);
    CHECK(stCharge.moralePool[0] == stPlain.moralePool[0]);
    CHECK(stCharge.units[0].historyStat == stPlain.units[0].historyStat);
}

TEST_CASE("resolveAttack: an accepted Charge against a defender that stands, with the hex still held, "
          "compared against the SAME seed with charge=false [RE 0048aba0 48b5ea..48b6aa, spec B10]") {
    Fixture fx;
    auto run = [&](bool charge) {
        ScenarioSet set = makeAttackChargeSet(fx, /*pricingMen=*/97, /*chargerMen=*/2000, /*defenderMen=*/2000);
        BattleState st = buildBattleState(set);
        standInLine(st.units[2]);  // an ordinary melee (not a 00463840 surprise target)
        st.units[1].supply = 8;
        st.units[2].supply = 8;
        st.units[2].stat7 = 90;
        st.units[2].stat8 = 90;
        st.units[2].stat10 = 99;
        st.units[2].stat11 = 99;
        st.moralePool[0] = 1000;

        FixedRng rng(0);  // 0 < every difficulty-0 stat-damage probability (65) -- every trial succeeds
        AttackOptions opts;
        opts.eligibility.charge = charge ? ChargeIntent::kAccepted : ChargeIntent::kNone;
        opts.chargeRolls = charge ? 3 : 0;
        passMeleeLadder(st.units[1]);
        const AttackResult r = resolveAttack(st, /*attackerIdx=*/1, /*targetHexId=*/1,
                                             {fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx},
                                             rng, nullptr, opts);
        REQUIRE(r.ok);
        REQUIRE(r.dispatch == CombatDispatch::kMelee);
        REQUIRE(r.defenderOutcomeKind == CombatOutcomeKind::kNone);  // stood fast -- the skip's own precondition
        REQUIRE_FALSE(r.defenderRetreated);
        REQUIRE_FALSE(r.defenderDestroyed);
        return std::pair{r, st};
    };

    const auto [rCharge, stCharge] = run(true);
    const auto [rPlain, stPlain] = run(false);
    CHECK(rCharge.charged);
    CHECK(rCharge.chargeCost == 58);
    CHECK_FALSE(rPlain.charged);
    CHECK(rPlain.chargeCost == 0);
    CHECK(stCharge.units[0].historyStat == stPlain.units[0].historyStat + 3);
    // Stage 16 (spec B10, #44): exchange 2 needs the attacker held (slot 0) as well as the Charge and the
    // still-held hex; this attacker's slot breaks against the fresh 2000-man defender, so both runs are one
    // exchange and relocate it, leaving the defender at the same stats.
    CHECK(rCharge.exchanges == 1);
    CHECK(rPlain.exchanges == 1);
    CHECK(stCharge.units[2].stat7 == stPlain.units[2].stat7);
    CHECK(stCharge.units[2].stat8 == stPlain.units[2].stat8);
}

TEST_CASE("resolveAttack: a Charge whose defender retreats off the hex runs no exchange 2 -- the "
          "attacker's stats match charge=false exactly at the SAME seed (spec B10: exchange 2 needs the "
          "hex still held)") {
    Fixture fx;
    fx.map = makeUniformMap(6, 6);
    // Keep the surviving attacker above the stat floor, with a nonzero
    // second-pass terrain effect: defender stats0 would mask a skipped pass.
    for (auto& row : fx.terrFx.rows) { row.attackDamage7 = 8; row.attackDamage8 = 14; }
    auto run = [&](bool charge) {
        ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/500, 0, 9001, 5, 97, 97),   // pricing ref, off-board
                                   makeUnit(2000, 0, /*hexId=*/101, 0, 9001, 5, 2000, 2000),  // charger
                                   makeUnit(3000, 1, /*hexId=*/102, 0, 9001, 5, 100, 100)},   // defender
                                  fx.unitTypes, fx.weapons);
        set.roster.units[1].weaponId = 501;
        set.roster.units[2].weaponId = 501;
        set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
        BattleState st = buildBattleState(set);
        standInLine(st.units[2]);  // an ordinary melee (not a 00463840 surprise target)
        st.units[1].supply = 8;
        st.units[1].stat7 = st.units[1].stat8 = 90;
        st.units[2].supply = 8;
        // All-zero org stats: routCheck's own leaderless breakPoint (30)
        // escape fails both `stat7>=breakPoint`/`stat8>=breakPoint` checks,
        // combinedScore stays deeply negative (well under 89), and the
        // outnumbered-rout ratio (a 2000-man attacker's org strength over
        // this 100-man defender's own single-occupant hex support) clears
        // 4.0 -- an unconditional kRout, matching the "guaranteed rout"
        // idiom this file's siblings already use for an all-zero defender.
        // hexId 102 has five real open neighbours on a 6x6 board (no
        // blockers placed) -- not trapped, so the rout resolves as a
        // legal-hex move, not a destroy.
        st.moralePool[0] = 1000;

        FixedRng rng(0);
        AttackOptions opts;
        opts.eligibility.charge = charge ? ChargeIntent::kAccepted : ChargeIntent::kNone;
        opts.chargeRolls = charge ? 3 : 0;
        passWorthiness(st.units[1]);
        const AttackResult r = resolveAttack(st, /*attackerIdx=*/1, /*targetHexId=*/102,
                                             {fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx},
                                             rng, nullptr, opts);
        REQUIRE(r.ok);
        REQUIRE(r.dispatch == CombatDispatch::kMelee);
        REQUIRE(r.defenderRetreated);
        REQUIRE_FALSE(r.defenderDestroyed);
        REQUIRE(st.units[1].stat7 > 0);
        REQUIRE(st.units[1].stat8 > 0);
        return std::pair{st.units[1].stat7, st.units[1].stat8};
    };

    const auto [stat7Charge, stat8Charge] = run(true);
    const auto [stat7Plain, stat8Plain] = run(false);
    CHECK(stat7Charge == stat7Plain);
    CHECK(stat8Charge == stat8Plain);
}

TEST_CASE("resolveAttack: a Charge whose casualties alone destroy the defender runs no exchange 2 (the "
          "hex empties, no morale check ever runs; spec B10)") {
    Fixture fx;
    // The dead defender cannot expose a missing second pass. Its surviving
    // attacker can, with nonzero local terrain fatigue and unclamped stats.
    for (auto& row : fx.terrFx.rows) { row.attackDamage7 = 8; row.attackDamage8 = 14; }
    const auto run = [&](bool charge) {
        // Reuses combat_morale_test.cpp's own men=1-vs-men=100000 "casualties "
        // alone zero the defender" shape (that file's own kSurrenderDestroy "
        // citation) -- a massively overmatched one-man defender guarantees the
        // men<=0 short-circuit fires, bypassing routCheck/retreatCheck
        // entirely, regardless of charge.
        ScenarioSet set = makeAttackChargeSet(fx, /*pricingMen=*/97, /*chargerMen=*/100000, /*defenderMen=*/1);
        BattleState st = buildBattleState(set);
        standInLine(st.units[2]);  // an ordinary melee (not a 00463840 surprise target)
        st.units[1].supply = 8;
        st.units[1].stat7 = st.units[1].stat8 = 90;
        st.moralePool[0] = 1000;

        FixedRng rng(0);  // overwhelming strength still kills; every terrain-fatigue trial succeeds
        AttackOptions opts;
        opts.eligibility.charge = charge ? ChargeIntent::kAccepted : ChargeIntent::kNone;
        opts.chargeRolls = charge ? 3 : 0;
        passWorthiness(st.units[1]);
        const AttackResult r = resolveAttack(st, /*attackerIdx=*/1, /*targetHexId=*/1,
                                             {fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx},
                                             rng, nullptr, opts);
        REQUIRE(r.ok);
        REQUIRE(r.dispatch == CombatDispatch::kMelee);
        CHECK(st.units[2].men == 0);
        CHECK(r.defenderDestroyed);
        CHECK(r.defenderOutcomeKind == CombatOutcomeKind::kSurrenderDestroy);
        CHECK_FALSE(r.defenderRetreated);
        // The charge option itself still applies (it only gates on melee
        // dispatch, not on the combat's own outcome) -- the debit/credit are
        // independent of whether the second-exchange skip could ever engage.
        CHECK(r.charged == charge);
        CHECK(r.chargeCost == (charge ? 58 : 0));  // 97*3/5, the SAME pricing-quirk arithmetic as the debit test above
        REQUIRE(st.units[1].stat7 > 0);
        REQUIRE(st.units[1].stat8 > 0);
        return std::pair{st.units[1].stat7, st.units[1].stat8};
    };
    const auto charged = run(true);
    const auto plain = run(false);
    CHECK(charged.first == plain.first);
    CHECK(charged.second == plain.second);
}

TEST_CASE("resolveAttack: an accepted Charge on a rear-attack dispatch ALSO debits/credits, and takes "
          "0048c510's same post-exchange gate [RE 0048c510:41-42, 48cf82]") {
    Fixture fx;
    auto run = [&](bool charge) {
        // Stage 12's pinned .02 cover term reduces the rear-shot severity.
        // 3000 men (org strength 188, versus the old 2000-men strength 125)
        // keeps the second exchange's stat8 decrement above the integer
        // rounding threshold while the defender still stands fast.
        ScenarioSet set = makeAttackChargeSet(fx, /*pricingMen=*/97, /*chargerMen=*/3000, /*defenderMen=*/2000);
        BattleState st = buildBattleState(set);
        st.units[1].supply = 8;
        st.units[2].supply = 8;
        st.units[2].stat7 = 90;
        st.units[2].stat8 = 90;
        st.units[2].stat10 = 99;
        st.units[2].stat11 = 99;
        st.units[2].attackedFromDir.fill(true);  // forces checkRearAttack -> result.rearAttack = true
        st.moralePool[0] = 1000;

        FixedRng rng(0);
        AttackOptions opts;
        opts.eligibility.charge = charge ? ChargeIntent::kAccepted : ChargeIntent::kNone;
        opts.chargeRolls = charge ? 3 : 0;
        passMeleeLadder(st.units[1]);
        // CR 1 setup refreshes the attacker's stat9 from its other stats (#99); left as it was, this
        // fixture's attacker breaks before exchange 2. stat10/11 99 and a 99 leader hold it at 62 and the
        // attack number up.
        st.units[1].stat10 = st.units[1].stat11 = 99;
        LeaderState leader;
        leader.u6 = leader.u7 = leader.u8 = 99;
        st.leaders.push_back(leader);
        st.units[1].leaderIdx = int(st.leaders.size()) - 1;
        REQUIRE(stateAtSetup(st, {fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx}, {1})
                    .units[1].stat9 == 62);
        const AttackResult r = resolveAttack(st, /*attackerIdx=*/1, /*targetHexId=*/1,
                                             {fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx},
                                             rng, nullptr, opts);
        REQUIRE(r.ok);
        REQUIRE(r.rearAttack);
        REQUIRE(r.dispatch == CombatDispatch::kRearAttack);
        REQUIRE(r.defenderOutcomeKind == CombatOutcomeKind::kNone);
        REQUIRE_FALSE(r.defenderRetreated);
        REQUIRE_FALSE(r.defenderDestroyed);
        return std::pair{r, st};
    };

    const auto [rCharge, stCharge] = run(true);
    const auto [rPlain, stPlain] = run(false);

    // The debit/credit: 0048aba0 forwards a rear attack to 0048c510 with
    // `param_4==3` intact, and `input_ApplyAttackCommand` debits BEFORE any
    // dispatch decision -- charging still applies here, same as melee (this
    // file's own combat.cpp charge-debit citation).
    CHECK(rCharge.charged);
    CHECK(rCharge.chargeCost == 58);  // 97*3/5, the same pricing arithmetic as the melee debit test
    CHECK_FALSE(rPlain.charged);
    // The debit, net of each run's own aggregate delta (exchange 2 changes the casualties it reads).
    CHECK(stCharge.moralePool[0] - rCharge.attackerMoraleChange ==
          stPlain.moralePool[0] - rPlain.attackerMoraleChange - 58);
    CHECK(stCharge.units[0].historyStat == stPlain.units[0].historyStat + 3);

    // Stage 16 T8 (spec B10/B11): the held Charge on a still-held hex gets 0048c510's exchange 2 (48d2c1..),
    // the plain attack does not, so the charged run wears the defender further.
    CHECK(rCharge.exchanges == 2);
    CHECK(rPlain.exchanges == 1);
    CHECK(stCharge.units[2].men < stPlain.units[2].men);
}

// ---------------------------------------------------------------------------
// CombatLog::logCharge (Stage 11 Task 4 -- the shell wires the real call
// site in Task 5; this locks in the line shape now, mirroring logRally's
// own "unit=idx(label)|..." convention, combat_log.h's own citation).
// ---------------------------------------------------------------------------

TEST_CASE("CombatLog::logCharge writes a CHARGE|<stamp>|unit=<idx>(<label>)|rolls=<n>|cost=<n>"
          "|pool=<n> line, mirroring logRally's own shape") {
    TempDir dir("charge_combat_log");
    const std::filesystem::path logPath = dir / "combat.log";
    CombatLog log;
    REQUIRE(log.open(logPath, "# header"));

    log.logCharge(/*turn=*/3, /*half=*/1, /*attackerIdx=*/1, "Radford's Cavalry", /*rolls=*/3, /*cost=*/58,
                  /*pool=*/942);

    std::ifstream in(logPath);
    std::vector<std::string> lines;
    for (std::string line; std::getline(in, line);) lines.push_back(line);
    const auto it =
        std::find_if(lines.begin(), lines.end(), [](const std::string& l) { return l.rfind("CHARGE|", 0) == 0; });
    REQUIRE(it != lines.end());
    CHECK(it->find("t3h1") != std::string::npos);
    CHECK(it->find("unit=1(Radford's Cavalry)") != std::string::npos);
    CHECK(it->find("rolls=3") != std::string::npos);
    CHECK(it->find("cost=58") != std::string::npos);
    CHECK(it->find("pool=942") != std::string::npos);
}
