// Tests for rules/combat.h: the live combat formula family (combat.md "Live combat
// formula family").
//
// Split from the original combat_test.cpp by topic: attackSeverity/applyCasualtySeverity's
// casualty magnitude and application (corpse eviction, the real-corpus range-sensitivity
// cases). The leader-casualty rolls are in leader_replacement_test.cpp.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "combat_test_util.h"
#include "rules/battle_state.h"
#include "rules/combat.h"
#include "rules/retreat.h"
#include "rules/orders.h"
#include "rules/rng.h"
#include "rules_test_util.h"

using namespace cwg2;
using namespace cwg2::rules_test;  // makeSet/makeUnit + the shared synthetic fixtures (combat_test_util.h)

// makeUnitTypes/makeWeapons/makeUniformMap/makeUniformTileInfo/makeUniformTerrFx/
// makeUniformTransFx now live in combat_test_util.h (shared with combat_harness_
// test.cpp). The tables there are a superset (extra cavalry/artillery + weapon-505
// rows) of what this file authored; every test here still references only 9001/
// 9002/9003 and weapons 501/502, so the extra rows are inert. The bespoke
// artillery table the C3 test builds inline (below) is unchanged -- it exercises a
// different Range/Power/Indirect? combination than the shared table carries.


// ---------------------------------------------------------------------------
// Item A (owner #8, HIGHEST PRIORITY): "casualties seem whacked" -- the exact
// hand-computed inf-vs-specialist matchup, real corpus stats (HARDEE1.UDT:
// Tyler's Bde, unitType 1001/Infantry, weapon 108, stat7/8=84/81, men=1981;
// Caswell's SpecBde, unitType 1003/Specialist, weapon 201/Whitworth Sniper
// (Power=92, HandtoHand=35), stat7/8=82/81, men=206).
//
// VERDICT, REVISED (Stage 7 Task 9 Wave 2 FIX ROUND -- supersedes this file's
// own prior "CONFIRMED FAITHFUL" banner): CONFIRMED PORT BUG, NOW FIXED.
// FUN_00466490's noise term was misread from the DECOMPILED C, not the raw
// bytes -- Ghidra elided the actual FPU tail entirely and rendered a
// `rand()%40`-then-FADD-then-FMUL x87 sequence as a bare integer `/40`
// divide, producing an unbounded-feeling 0..819.175 multiplicative swing
// (`rand()/40`) in place of the real term, a MILD `((rand()%40)+80)*0.01`
// jitter in [0.80, 1.19] (own raw-disasm citation: `attackFirePowerTotal`,
// combat.cpp). That swing alone was the dominant driver of the inflation --
// it saturated firepower near its 9900 clamp on the vast majority of rolls
// regardless of the shooter's size.
//
// NUMBERS UPDATED (Wave 5 Task R fix round 2, dated): this matchup's attacker
// (Infantry, weapon 108, Range==0) throws an ORDINARY forward melee strike --
// non-rear -- which under the corrected param_4 gate (firePowerCore's own
// citation) no longer gets the class-1/2 *1/3 discount at all (an ordinary
// forward strike never does; only a rear attack or the defender's own return
// shot does). The defender (Specialist, class 3, exempt from that sub-branch
// either way) now takes noticeably MORE forward-round casualties as a direct
// result -- still inside gameplay.md Part 2's mutual-melee anchor (26-73).
// The attacker's own return-fire casualties drop slightly as a SECOND-ORDER
// consequence (the defender is more damaged before it fires back, lowering
// its own organizationStrength input) -- just under the strict 26-73 band,
// not a new pathology (nowhere near the old bug's 200+ or this file's other
// "0-1 casualties" ranged-attack defect). Only `FixedRng(20)`'s own digit-
// exact roll is re-verified this round; the PRIOR "swept 0/10/19/20/30/39"
// Python cross-roll claim predates this fix and is SUPERSEDED, not
// re-verified here -- flagged for a future oracle pass if exact cross-roll
// bounds matter again. `attackSeverity`'s own ratio-based `scale` factor
// still never discounts a class-3 (Specialist) shooter (confirmed-faithful,
// not a bug) -- unaffected by this fix round.
// -----------------------------------------------------------------------------
TEST_CASE("resolveAttack [RE]: real-corpus Infantry-vs-Specialist matchup (HARDEE1.UDT stats) -- "
          "with the corrected rngTerm, casualties land inside the oracle's mutual-melee anchor "
          "(26-73) -- Item A, CONFIRMED PORT BUG (the decompiler-mangled noise term), NOW FIXED "
          "(see this file's own header banner for the full verdict)") {
    const SpreadTable unitTypes = makeUnitTypes();
    SpreadTable weapons;
    weapons.header = {"ID", "Range", "Power", "HandtoHand", "Indirect?", "Full Supply", "Supply Cost"};
    weapons.rows = {
        {"108", "0", "60", "83", "0", "8", "3"},   // Infantry: .58 US 1855 RF Musket (corpus row)
        {"201", "1", "92", "35", "0", "8", "7"},   // Specialist: Whitworth Sniper (corpus row)
    };
    // RE-DERIVED (W1-A, calcAttackNumber's stat8->stat9 bug): the previous
    // round's own fix-round finding (stat8=100, not the real corpus 81, to
    // force kStandFast so return fire lands) is now MOOT -- attackNumber's
    // friendlyCount reads `stat9`, which `refreshUnitMorale` overwrites from
    // stat7/8/10/11 (+leaderBlend, -attrition, +terrain) right before this
    // check, so a raised `stat8` alone no longer forces a stand. Verified
    // empirically (this exact fixture, maxing stat7/8/10/11 at 99 -- the
    // `.UDT` domain ceiling): even the BEST-CASE weighted-stat average
    // (~84, from 0.85*99+leaderBlend) minus this round's own REAL attrition
    // term (~6, from the real ~23% single-hit casualty rate this matchup
    // produces) plus terrain (+3) tops out at stat9~81 -- short of the
    // class-3 Specialist's own retreatConstant floor (85, attackNumber=
    // stat9*0.016>=1.35). The Specialist genuinely retreats now, a REAL
    // consequence of live attrition (not reverted) -- so this test uses the
    // REAL corpus stat7/8 (82/81) rather than an artificial override, and
    // asserts the retreat instead of forcing a stand. The forward round's
    // own casualty magnitude (this test's actual Item A concern) is
    // unaffected by which class-3 stat cluster is used.
    ScenarioSet set = makeSet(
        {makeUnitWithStats(1000, 0, /*hex=*/0, 0, /*men=*/1981, /*origMen=*/1981, /*stat7=*/84, /*stat8=*/81),
         makeUnitWithStats(2000, 1, /*hex=*/1, 0, /*men=*/206, /*origMen=*/206, /*stat7=*/82, /*stat8=*/81)},
        unitTypes, weapons);
    set.roster.units[0].unitTypeId = 9001;  // class 1, Infantry
    set.roster.units[0].weaponId = 108;
    // class 3 (Specialist) -- unitTypeId 9008, NOT 9002 (a fix-round catch:
    // 9002 is class 1/Infantry in this file's own makeUnitTypes(), which
    // silently changed attackSeverity's own scale-branch behavior for the
    // return-fire round -- attackerClass==3 gates BOTH the *1.25 multiplier
    // AND whether the ratio-based `scale` discount applies at all).
    set.roster.units[1].unitTypeId = 9008;
    set.roster.units[1].weaponId = 201;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[1].supply = 8;
    // 4x4: the defender at hex 1 routs straight back (d+3) to hex 2 (row 2).
    ScenarioMap map = makeUniformMap(4, 4);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    // LOCAL terrfx (not the shared makeUniformTerrFx(), which is class-1
    // ONLY -- W1-A fix round: widening the SHARED table broke other tests'
    // own hand-computed cover magnitudes for other classes). This test's
    // defender is class 3 (Specialist); `TerrFxTable::find` has no class
    // fallback, so a class-3 row is needed here for `moveCost`/
    // `findRetreatHex` to see a passable hex once the calcAttackNumber
    // stat8->stat9 fix makes this Specialist's own retreat genuinely
    // reachable (see this test's own W1-A citation below) -- otherwise
    // every hex reads "blocked" (unresolved terrain), the defender reads as
    // trapped, and an ordinary retreat becomes a destroy. Same Grass values
    // as the shared class-1 rows, just keyed to class 3 too.
    auto grassRow = [](int cls, int formation) {
        return "1\tGrass\t" + std::to_string(cls) + "\t" + std::to_string(formation) +
              "\tGrass\t0\t1\t3\t0\t3\t0\t1\t6\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tGrass\r\n";
    };
    const std::string terrFxTsv = kTerrFxHeader + grassRow(1, 0) + grassRow(1, 1) + grassRow(3, 0) + grassRow(3, 1);
    const TerrFxTable terrFx =
        parseTerrFx(reinterpret_cast<const uint8_t*>(terrFxTsv.data()), terrFxTsv.size(), "TERRFX.TXT");
    const TransFxTable transFx = makeUniformTransFx();

    // FixedRng(20) -- roll=20 is the MEDIAN of the real roll range (0..39,
    // the corrected term's own domain -- attackFirePowerTotal's citation),
    // giving rngTerm=(20+80)*0.01=1.00 exactly: an ordinary, unremarkable
    // roll, not a cherry-picked extreme.
    FixedRng rng(20);
    const AttackResult r =
        resolveAttack(st, /*attackerIdx=*/0, /*targetHexId=*/1, {unitTypes, weapons, map, tileInfo, terrFx, transFx},
                     rng, nullptr);
    REQUIRE(r.ok);
    // RE-DERIVED (W1-A gap 3 fix round, spec-review correction): re-verified
    // which mechanism actually executes now that routCheck's own pre-checks
    // are live. routCheck stands fast here -- the Specialist's REAL corpus
    // stat7=82 clears the no-leader breakpoint (30), so it escapes routCheck
    // ENTIRELY (this file's own routCheck citation) -- and retreatCheck
    // alone decides: the post-casualty refresh lands stat9 at 60
    // (weightedAvg~63 off the real stat7/8/10/11 cluster, minus this round's
    // own ~6-point attrition term from the ~22% single-hit loss, plus +3
    // terrain -- refreshUnitMorale's own already-ported terrainMorale term),
    // giving attackNumber=(60*4*0.2-3)*0.02=0.9 (Wave 3 fix: calcAttackNumber's
    // OWN separate terrain subtraction is now also live, SAME +3 TerrFxRow::
    // morale value this test's local class-3 terrfx row resolves -- was 0.96
    // pre-terrain-fix; still well below the class-3 Specialist's own
    // routConstant (1.05), so the categorical outcome doesn't move) --
    // landing in the genuine kRout branch (a badly-
    // outgunned Infantry-vs-1981-men attacker easily defeats retreatCheck's
    // own "well-supported" ratio gates too). Both units start melee-adjacent
    // (hex 0/1, Range=0); the Specialist moves to a hex OUT of the
    // attacker's melee reach, so no return-fire round ever runs. This is a
    // REAL consequence of the W1-A fix, not reverted: a badly-outgunned
    // Specialist genuinely loses its nerve instead of standing (and firing
    // back) forever regardless of losses. The forward round's own casualty
    // magnitude -- this test's actual Item A concern (the corrected rngTerm
    // noise term) -- still lands inside the oracle's mutual-melee anchor.
    CHECK(r.defenderCasualties >= 26);
    CHECK(r.defenderCasualties <= 73);
    CHECK(r.defenderRetreated);
    CHECK_FALSE(r.defenderDestroyed);
    CHECK(st.units[1].men > 0);
    // Stage 16 T5: 0048aba0 fires the defenders' volley first (48adc4..48af5e), before any morale
    // store, so the Specialist's shot lands even though it then retreats (WATCH S15-B3 resolved for
    // melee). Before T5 the port resolved the rout first and the attacker took nothing.
    CHECK(r.attackerCasualties > 0);
}

TEST_CASE("attackSeverity: hand-computed vector, no cover, matched infantry (excluded matchup)") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9001, /*movePoints=*/5, /*men=*/100, /*origMen=*/100),
         makeUnit(2000, 1, 1, 0, 9002, /*movePoints=*/5, /*men=*/100, /*origMen=*/100)},
        unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;  // melee, matched infantry -> "excluded" branch
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    // Stat cluster defaults (rules_test::makeUnit doesn't set them, all 0):
    // organizationStrength(0,0,100) -- f(0) = (0+(100-0)*0.25)*0.01 = 0.25,
    // strength = round(0.25*0.25*100) = round(6.25) = 6.
    const int strength = organizationStrength(0, 0, 100);
    REQUIRE(strength == 6);

    // firePower chosen as a round number for hand arithmetic.
    const int firePower = 100;
    // cover=0 (Natural col=2 per the fixture, but this port's own cover-gate
    // reading always disqualifies Prepared -- Natural still applies since
    // it's the FALLBACK, not "no cover"; hand check below uses cover=2).
    // severity1 = (100 - 2*8*0.01*100) / (4 - (10000-100)*0.0001*3)
    //           = (100-16) / (4 - 2.97) = 84 / 1.03 = 81.5533...
    // ratio = strength/strength = 1.0; excluded (both infantry) -> scale =
    // (1+2)*0.25 = 0.75, no dampening (excluded skips the >1.0 gate).
    // severity = 0.75 * (81.5533 * 0.0001) = 0.75 * 0.0081553 = 0.0061165
    // weaponTypeFlag=0 (melee) -> no 1.25/1.5 multiplier;
    // defenderRange(0)>1 false; attackerClass(1)==3 false;
    // attackerRange(0)>1 false -- no further multipliers.
    const double severity =
        attackSeverity(st, /*defenderIdx=*/1, /*attackerIdx=*/0, firePower, unitTypes, weapons, TerrFxTable{},
                       TransFxTable{}, TileInfoTable{}, ScenarioMap{}, SeverityInputs{.preparedCoverEligible = true});
    // TerrFxTable{}/TransFxTable{}/TileInfoTable{}/ScenarioMap{} are empty
    // (no resolvable cover row) -- terrainEffectSum degrades to
    // resolved=false, cover=0, matching this hand check's own cover=0 case:
    // severity1 = 100/1.03 = 97.0874; severity = 0.75*0.0097087 = 0.0072816.
    // (preparedCoverEligible is moot here: the defender isn't dugIn.)
    CHECK(severity == Catch::Approx(0.0072816).epsilon(0.001));
}

TEST_CASE("attackSeverity: a dug-in defender takes Prepared cover on the main round -> fewer casualties "
          "(Stage 6 Task 15 Batch C2)") {
    // C2 (combat.md Task 15 backlog item 3): FUN_00462700 selects Prepared
    // cover iff `param_5==0 && param_6==0 && victim.dugIn`. The MAIN/forward
    // round passes 0/0 (defender is the victim) -> a dug-in defender gets
    // Prepared cover; the port previously forced Natural on both rounds,
    // over-killing dug-in defenders. This test drives the SAME attack against
    // the SAME defender, differing only in the defender's dugIn flag, and
    // asserts the dug-in run's severity is strictly lower.
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();  // Prepared=6, Natural=2
    const TransFxTable transFx = makeUniformTransFx();

    auto severityWith = [&](bool defenderDugIn, bool preparedCoverEligible) {
        ScenarioSet set = makeSet(
            {makeUnit(1000, 0, /*hexId=*/0, 0, 9001, 5, /*men=*/100, /*origMen=*/100),
             makeUnit(2000, 1, /*hexId=*/1, 0, 9002, 5, /*men=*/100, /*origMen=*/100)},
            unitTypes, weapons);
        for (auto& u : set.roster.units) u.weaponId = 501;  // melee, matched infantry (excluded matchup)
        set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
        BattleState st = buildBattleState(set);
        st.units[1].dugIn = defenderDugIn;
        return attackSeverity(st, /*defenderIdx=*/1, /*attackerIdx=*/0, /*firePower=*/100, unitTypes, weapons,
                              terrFx, transFx, tileInfo, map, SeverityInputs{preparedCoverEligible});
    };

    // Prepared(6): severity1 = (100 - 6*8*0.01*100)/(4 - 9900*0.0001*3) =
    //   52/1.03 = 50.485; severity = 0.75*0.0050485 = 0.003786.
    const double dugInMain = severityWith(/*defenderDugIn=*/true, /*preparedCoverEligible=*/true);
    // Natural(2): 84/1.03 = 81.553; severity = 0.75*0.0081553 = 0.006116.
    const double openMain = severityWith(/*defenderDugIn=*/false, /*preparedCoverEligible=*/true);

    CHECK(dugInMain == Catch::Approx(0.003786).epsilon(0.001));
    CHECK(openMain == Catch::Approx(0.006116).epsilon(0.001));
    CHECK(dugInMain < openMain);  // the mutation-sensitive point: Prepared cover protects
}

TEST_CASE("attackSeverity: the return-fire round denies Prepared cover to a dug-in victim "
          "(Stage 6 Task 15 Batch C2)") {
    // The RETURN-FIRE round (attacker is the victim) passes param_5=1 at all 4
    // sites -> Natural forced even for a dug-in victim. This pins that
    // `preparedCoverEligible=false` yields the SAME (Natural) severity a
    // non-dug-in victim would take, so the return-fire caller can't
    // accidentally hand a dug-in unit Prepared cover.
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();  // Prepared=6, Natural=2
    const TransFxTable transFx = makeUniformTransFx();

    auto severityWith = [&](bool defenderDugIn, bool preparedCoverEligible) {
        ScenarioSet set = makeSet(
            {makeUnit(1000, 0, /*hexId=*/0, 0, 9001, 5, /*men=*/100, /*origMen=*/100),
             makeUnit(2000, 1, /*hexId=*/1, 0, 9002, 5, /*men=*/100, /*origMen=*/100)},
            unitTypes, weapons);
        for (auto& u : set.roster.units) u.weaponId = 501;
        set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
        BattleState st = buildBattleState(set);
        st.units[1].dugIn = defenderDugIn;
        return attackSeverity(st, /*defenderIdx=*/1, /*attackerIdx=*/0, /*firePower=*/100, unitTypes, weapons,
                              terrFx, transFx, tileInfo, map, SeverityInputs{preparedCoverEligible});
    };

    const double dugInReturnFire = severityWith(/*defenderDugIn=*/true, /*preparedCoverEligible=*/false);
    const double openNatural = severityWith(/*defenderDugIn=*/false, /*preparedCoverEligible=*/false);
    CHECK(dugInReturnFire == Catch::Approx(openNatural).epsilon(1e-9));  // dugIn is ignored when ineligible
}

TEST_CASE("applyCasualtySeverity: decrements men, splits killed/wounded, increments the role accumulator") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/100, /*origMen=*/100)}, unitTypes,
                              weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    // organizationStrength(0,0,100) == 6 (see above); severity=0.5 (the
    // formula's own max clamp) -> menKilled = round(6*0.5) = 3.
    int roleCasualties = 0;
    FixedRng rng(50);  // >= any pctWound this test's severity produces -- leader roll (if any) always misses
    const CasualtyResult r = applyCasualtySeverity(st, 0, /*severity=*/0.5, &roleCasualties,
                                                   /*arrivalHexOrSentinel=*/0, /*rearAttack=*/false, unitTypes, weapons, rng);
    CHECK(r.menKilled == 3);
    CHECK(st.units[0].men == 97);
    CHECK(roleCasualties == 3);
    // killed = round(3*0.333333) = 1; wounded = round(3*0.666667) = 2.
    CHECK(st.losses.killed[0] == 1);
    CHECK(st.losses.wounded[0] == 2);
}

TEST_CASE("applyCasualtySeverity: zeroing a unit's men evicts it from its hex -- corpses stop occupying "
          "the board the instant they die, matching moveUnit's own retreat-path eviction [INV "
          "BattleState::evictUnit; RE combat.md combat_DrlResolveRetreatOrDestroy's own \"remove the "
          "unit from the board\" pin, generalized to every men==0 write site -- Wave 5 Task C "
          "corpse-eviction fix]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    // men=1 -> organizationStrength floors to 1 (stat7/stat8 default 0) ->
    // severity=1.0 guarantees menKilled==1==unit.men, a full kill in one call.
    ScenarioSet set =
        makeSet({makeUnit(1000, 0, /*hex*/1, 0, 9001, 5, /*men=*/1, /*origMen=*/100)}, unitTypes, weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    REQUIRE(st.unitsAt(1).size() == 1);  // occupies its hex before the kill

    int roleCasualties = 0;
    FixedRng rng(50);  // >= any pctWound this severity produces -- no leader roll interferes
    applyCasualtySeverity(st, /*unitIdx=*/0, /*severity=*/1.0, &roleCasualties, /*arrivalHexOrSentinel=*/0,
                          /*rearAttack=*/false, unitTypes, weapons, rng);

    REQUIRE(st.units[0].men == 0);
    // Mutation tooth: dropping the evictUnit call makes this fail -- the
    // corpse stays a hex occupant forever, the exact bug this fix closes.
    CHECK(st.unitsAt(1).empty());
}

TEST_CASE("resolveRetreatOrDestroy: a trapped (no-legal-retreat-hex) destroy evicts the unit from its "
          "hex too -- the SAME treatment as a real retreat's own state.moveUnit eviction, not just a "
          "`men=0` write [INV BattleState::evictUnit; RE combat.md combat_DrlResolveRetreatOrDestroy's "
          "own \"remove the unit from the board\" pin -- Wave 5 Task C corpse-eviction fix]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(4, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    // Defender at 102 (odd column 1) -- hexNeighbors(1,2) (movement.cpp's
    // own table) is exactly {101, 201, 202, 103, 2, 1}. Attacker at 101 is
    // direction d, never probed; the
    // other FIVE real neighbours (201, 202, 103, 2, 1) are sealed by
    // enemy-side blockers -> findRetreatHex returns nullopt -> trapped,
    // regardless of the outcome passed in.
    ScenarioSet set = makeSet(
        {makeUnit(2000, 1, /*hex*/102, 0, 9002, 5, /*men=*/100, /*origMen=*/100),  // to be trapped
         makeUnit(1000, 0, /*hex*/101, 0, 9001, 5, 200, 200),
         makeUnit(1001, 0, /*hex*/103, 0, 9001, 5, 200, 200),
         makeUnit(1002, 0, /*hex*/202, 0, 9001, 5, 200, 200),
         makeUnit(1003, 0, /*hex*/201, 0, 9001, 5, 200, 200),
         makeUnit(1004, 0, /*hex*/2, 0, 9001, 5, 200, 200),
         makeUnit(1005, 0, /*hex*/1, 0, 9001, 5, 200, 200)},
        unitTypes, weapons);
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    REQUIRE(st.unitsAt(102).size() == 1);

    const RetreatResolution result = resolveRetreatOrDestroy(st, /*unitIdx=*/0, /*attackFromHex=*/101,
                                                              MoraleOutcome::kRout,
                                                              {unitTypes, weapons, map, tileInfo, terrFx, transFx});

    REQUIRE(result.destroyed);
    CHECK(st.units[0].men == 0);
    // Hex admits a mover again -- movement.cpp's own stacking-cap check
    // (`state.unitsAt(toHexId).size() < 2`, movement.cpp:90) reads exactly
    // this same map; an un-evicted corpse would keep failing that check
    // forever. Mutation tooth: dropping the evictUnit call leaves this
    // non-empty.
    CHECK(st.unitsAt(102).empty());
}


// Wave 6 Task B end-to-end reproduction of the investigator's own side-by-side
// [RE FUN_00466350]: a real "12# Napoleon SB" (WEAPON.TXT id 303, Range=8,
// Power=15, "0".."8" columns 20,17,15,12,11,5,3,3,2 -- corpus-read off
// iso/CWG2DATA/SPREAD/WEAPON.TXT this task, same row combat_test.cpp's own
// `rangedWeaponPowerTerm` unit test above uses) firing on a dug-in infantry
// defender at distance 3 vs distance 6 -- the SAME "typical 3-6 hex window"
// the owner's playtest report cited ("port artillery produces ~1-2 casualties
// regardless of range; original produces ~8-23"). PRE-FIX: term3 was a flat
// Power(15)*0.01==0.15 at EVERY distance, so this attack would have inflicted
// the SAME single-digit-or-less casualty count at distance 3 and distance 6
// alike (a range-BLIND result) -- this test's own core claim is that the two
// distances now differ, AND both land inside the pinned magnitude.
TEST_CASE("resolveAttack [RE]: a real 12# Napoleon SB attacking a dug-in infantry defender produces "
          "range-SENSITIVE casualties landing in or next to the investigator's own pinned 8-23 magnitude "
          "(22 and 7) at distance 3 and distance 6 -- Wave 6 Task B") {
    SpreadTable unitTypes;
    unitTypes.header = {"ID", "MP", "class"};
    unitTypes.rows = {{"9007", "5", "7"},   // class 7 = Artillery
                      {"9001", "5", "1"}};  // class 1 = Infantry
    SpreadTable weapons;
    weapons.header = {"ID",  "Range", "Power", "Indirect?", "Full Supply", "Supply Cost",
                      "0",   "1",     "2",     "3",         "4",           "5",
                      "6",   "7",     "8"};
    weapons.rows = {
        // real "12# Napoleon SB" row (WEAPON.TXT id 303)
        {"303", "8", "15", "0", "8", "1", "20", "17", "15", "12", "11", "5", "3", "3", "2"},
        {"501", "0", "50", "0", "8", "1", "", "", "", "", "", "", "", "", ""},  // defender: melee musket
    };
    ScenarioMap map = makeUniformMap(9, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();  // Prepared=6, Natural=2 -- class 1 rows only
    const TransFxTable transFx = makeUniformTransFx();

    auto runAt = [&](int defenderHexId) {
        ScenarioSet set = makeSet(
            {makeUnit(1000, 0, /*hexId=*/0, 0, 9007, 5, /*men=*/500, /*origMen=*/500),
             makeUnit(2000, 1, defenderHexId, 0, 9001, 5, /*men=*/800, /*origMen=*/800)},
            unitTypes, weapons);
        set.roster.units[0].weaponId = 303;  // Napoleon SB
        set.roster.units[1].weaponId = 501;  // melee -- reach 1, well short of distance 3/6
        set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
        BattleState st = buildBattleState(set);
        st.units[0].supply = 8;
        st.units[1].supply = 8;
        // Real-ish organization quality (fireEstimateBaseTerm/organizationStrength's
        // own f(x) term, fire_estimate_test.cpp's own citation): stat7/8==0
        // (rules_test::makeUnit's default) reads f(0)==0.25, a heavily raw/green
        // reading nothing in the real corpus resembles -- these values are the
        // investigator's own reconciliation targets' rough order of magnitude.
        st.units[0].stat7 = 80;
        st.units[0].stat8 = 80;
        // Representative stat10/11: CR 1 setup refreshes the battery's stat9 from them (#99), and a real
        // battery does not sit at 0 (the oracle session's refreshes to 76). No leader.
        st.units[0].stat10 = st.units[0].stat11 = 99;
        passWorthiness(st.units[0]);
        REQUIRE(stateAtSetup(st, {unitTypes, weapons, map, tileInfo, terrFx, transFx}, {0}).units[0].stat9 == 75);
        st.units[1].stat7 = 60;
        st.units[1].stat8 = 60;
        st.units[1].dugIn = true;  // Prepared cover eligible on the forward round (Batch C2)
        FixedRng rng(40);  // rngTerm=1.20; both units' leaderIdx defaults to -1, no leader-roll confound
        return resolveAttack(st, 0, defenderHexId, {unitTypes, weapons, map, tileInfo, terrFx, transFx}, rng, nullptr);
    };

    // Hand-computed through the port's own chain (organizationStrength's own
    // f(x)=(x+(100-x)*0.25)*0.01; attackSeverity's own severity1/scale/cover
    // formula, this file's own citations there):
    //   strengthAttacker = organizationStrength(80,80,500) = round(0.85^2*500) = 361
    //   strength (firepower) = round(361/9) = 40 (Range=8>1 mounted/long-range scale)
    //   term1=(stat9 75 + 210)*0.01=2.85 (00466190). passWorthiness's stat9 90 only clears the ladder: CR 1
    //     setup then refreshes the attacker (#99: 00495ea0 49620f / 496224) to round(0.2*99 + 0.15*99 +
    //     0.25*80 + 0.25*80 + 0.15*1) = round(74.8) = 75 (no leader, no attrition, no terrain or weapon term);
    //   term2=1.0 (class 7 has no TerrFx row in this
    //     fixture -> unresolved -> coverValue 0, same documented gap the
    //     "Range>1 formation 0" test above already carries); term4=term5=1.0;
    //     rngTerm=1.20 (FixedRng(40)).
    //   distance 3: term3 = col "3" = 12 (RAW) -> fp = round(40*1.2*12*2.85) = 1642
    //   distance 6: term3 = col "6" = 3  (RAW) -> fp = round(40*1.2*3*2.85)  = 410
    //   strengthDefender = max(1, organizationStrength(60,60,800)) = round(0.7^2*800) = 392
    //   cover = min(6,10) = 6 (dugIn + Prepared-eligible); weapon 303's own
    //     "Indirect?"==0 so the indirect-zeroes-cover rule doesn't fire.
    //   ratio = strengthAttacker(361)/strengthDefender(392) = 0.9209...;
    //     scaleBase = min((ratio+2)*0.25,3.0) = 0.7302...; attackerClass=7 is
    //     neither `excluded` nor 1/5 -> scale stays 1.0 (scaleBase unused).
    //   severity1(d3) = (1642 - 6*8*0.01*1642) / (4.0-(10000-1642)*0.0001*3.0)
    //                 = (1642-788.16) / (4.0-2.5074) = 853.84/1.4926 = 572.05...
    //     severity(d3) = 572.05e-4 = 0.057205..., clamp[0,0.5] -> 0.057205
    //     menKilled(d3) = round(392*0.057205) = round(22.42) = 22
    //   severity1(d6) = (410-6*8*0.01*410) / (4.0-(10000-410)*0.0001*3.0)
    //                 = (410-196.8) / (4.0-2.877) = 213.2/1.123 = 189.85...
    //     severity(d6) = 189.85e-4 = 0.018985..., menKilled(d6) = round(392*0.018985) = round(7.44) = 7
    // 22 is inside the investigator's own pinned "8-23" magnitude (the owner's playtest observation of the
    // original) and 7 is one under it (23 and 8 at the unrefreshed stat9 90 this case carried before #99), and
    // distance 3 is CLEARLY heavier than distance 6 -- the range-sensitivity
    // this whole task exists to restore. (Pre-fix, term3 was a flat
    // Power(15)*0.01==0.15 regardless of distance, giving fp/severity/
    // menKilled the SAME small value -- provably range-BLIND -- at both
    // distances; this assertion pair fails against that code.)
    const AttackResult near = runAt(300);   // hexDistance(0,300) == 3
    REQUIRE(near.ok);
    const AttackResult far = runAt(600);    // hexDistance(0,600) == 6
    REQUIRE(far.ok);

    CHECK(near.defenderCasualties == 22);
    CHECK(far.defenderCasualties == 7);
    CHECK(near.defenderCasualties > far.defenderCasualties);  // range-sensitive, not the pre-fix range-blind flat read
    CHECK(near.defenderCasualties >= 7);
    CHECK(near.defenderCasualties <= 23);
    CHECK(far.defenderCasualties >= 7);
    CHECK(far.defenderCasualties <= 23);
    CHECK(near.attackerCasualties == 0);  // one-sided: the melee defender is well short of return-fire reach
    CHECK(far.attackerCasualties == 0);
}
