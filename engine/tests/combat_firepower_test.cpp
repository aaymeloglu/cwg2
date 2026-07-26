// Tests for rules/combat.h (Stage 6 Task 10, Commit B): the LIVE combat
// formula family (combat.md "Live combat formula family", Task 9b) --
// NOT the dead CR_*-pipeline formula.h ports. Fixed-RNG per function, plus a full-sequence resolveAttack integration test.
//
// Split from the original combat_test.cpp (Stage 8 Task 1, ledger 19) by
// topic -- attackFirePowerTotal/rangedWeaponPowerTerm's own hand-computed formula terms (mounted-scale, return-fire, rear-attack) plus checkRearAttack's log-marking. Pure file-placement move: no assertion or
// title changes relative to the original.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "combat_test_util.h"
#include "rules/battle_state.h"
#include "rules/combat.h"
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


TEST_CASE("attackFirePowerTotal: hand-computed vector, raw-PE-verified constants") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/100, /*origMen=*/100),
         makeUnit(2000, 1, 1, 0, 9002, 5, /*men=*/100, /*origMen=*/100)},
        unitTypes, weapons);
    set.roster.units[0].weaponId = 501;  // melee, Power=50
    set.roster.units[1].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;  // rules_test::makeUnit doesn't author a raw supply field -- defaults to 0
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();  // Prepared=6, Natural=2
    const TransFxTable transFx = makeUniformTransFx();

    // term1 = (stat8=0 + 210.0) * 0.01 = 2.1
    // term2 = Natural(2) * 0.1 + 1.0 = 1.2 (not rearAttack, attacker not dugIn -> Natural)
    // term3 = Power(50) * 0.01 = 0.5
    // term4 = term5 = 1.0 (no elevation grid / defense-count tracking)
    // strength = organizationStrength(0,0,100) = round(0.25*0.25*100) = 6
    //   (Range=0, not >1 -> no mounted scale; class=1, not 5 -> no cavalry scale)
    // rngTerm = ((rand()%40)+80)*0.01 -- FUN_00466490's OWN raw-disasm-
    //   verified formula (attackFirePowerTotal's own citation has the full
    //   derivation; the decompiled C this port originally trusted was
    //   WRONG). FixedRng(40) ignores the requested [0,39] range and always
    //   returns 40 -> rngTerm = (40+80)*0.01 = 1.20.
    // firePowerD = 6*1*1.20*1*1.2*0.5*2.1 = 9.072
    // Wave 5 Task R fix round 2 (re-derived from raw disasm -- firePowerCore's
    // own citation): the param_4 formation-gate block applies to a forward
    // (non-return-fire) shot ONLY during a REAR attack (0048c510:90); an
    // ORDINARY forward melee strike (0048aba0:144, this test's own shape --
    // not a rear attack) is param_4=0, no discount at all, regardless of
    // class/formation. class != 5 -> no cavalry-in-open term either.
    // firePower = round(9.072) = 9
    FixedRng rng(40);
    const int fp = attackFirePowerTotal(st, /*attackerIdx=*/0, /*defenderIdx=*/1, unitTypes, weapons, terrFx,
                                        transFx, tileInfo, map, /*rearAttack=*/false, rng);
    CHECK(fp == 9);
}

TEST_CASE("attackFirePowerTotal: Arm A stack-target-choice split (\"fish in a barrel\") scales fp "
          "by the DEFENDER's own weapon Range x the choice -- kJustArtillery: x1.25 (Range>=2 "
          "defender) / x0.25 (Range<2 defender); kBothUnits (== kNone's own default too): x0.75 "
          "UNIFORMLY, both ranges -- PRE-FIX-FAIL (today: twoDefenderStack has no effect at all, "
          "every case reads the plain baseline) [RE FUN_0048e740:112-130; constants raw-PE-verified "
          "AND independently cross-checked via a raw x86 capstone disasm of gamefiles/WIN95/"
          "Cwg2.exe VA 0x48eae9-0x48eb4c this task -- file offsets 0xe8e78/0xe8ea0/0xe8ea8; "
          "Wave 5 Task M]") {
    const SpreadTable unitTypes = makeUnitTypes();
    SpreadTable weapons;
    // "1" column on 505 (Wave 6 Task B [RE FUN_00466350]): the attacker sits
    // hex-distance 1 from both defenders (all three units share a column,
    // see below), so its forward term3 now reads THIS raw per-distance value
    // instead of the retired flat Power(50)*0.01==0.5 -- deliberately a
    // different magnitude (10), not a coincidence preserving the old number.
    weapons.header = {"ID", "Range", "Power", "HandtoHand", "Indirect?", "Full Supply", "Supply Cost", "1"};
    weapons.rows = {
        {"505", "5", "50", "50", "0", "8", "1", "10"},  // attacker: Range=5 (>=2, kRangedMutual-eligible)
        {"506", "5", "50", "50", "0", "8", "1", ""},    // defender A ("artillery"): Range=5 (>=2)
        {"501", "0", "50", "50", "0", "8", "1", ""},    // defender B ("non-artillery"): Range=0 (<2)
    };
    // men=900 (not the usual 100) so the post-/9-long-range-scale strength
    // lands on a round number with enough headroom from any .5 rounding
    // boundary at every multiplier below -- see the hand-computed comment.
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, /*unitTypeId=*/9001, 5, /*men=*/900, /*origMen=*/900),   // attacker, class 1
         makeUnit(2000, 1, 1, 0, /*unitTypeId=*/9007, 5, /*men=*/100, /*origMen=*/100),   // defender A, artillery
         makeUnit(2001, 1, 1, 0, /*unitTypeId=*/9002, 5, /*men=*/100, /*origMen=*/100)},  // defender B, non-arty
        unitTypes, weapons);
    set.roster.units[0].weaponId = 505;
    set.roster.units[1].weaponId = 506;
    set.roster.units[2].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    for (auto& u : st.units) u.supply = 8;
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();  // Prepared=6, Natural=2
    const TransFxTable transFx = makeUniformTransFx();

    // The Arm A gate reads ONLY the attacker's own terms (unaffected by
    // WHICH defenderIdx is passed -- every other term is attacker-only) plus
    // the CURRENT defender's own weapon Range, so the pre-gate base fp is
    // IDENTICAL for both defenders:
    // term1 = (0+210)*0.01 = 2.1; term2 = Natural(2)*0.1+1.0 = 1.2;
    // term3 -- RE-DERIVED (Wave 6 Task B [RE FUN_00466350]): all three units
    //   sit at hex 0 (attacker) / hex 1 (both defenders), hexDistance==1,
    //   weapon 505's own Range(5)>1 -> rangedWeaponPowerTerm reads the RAW
    //   "1" column (this fixture's own citation) = 10, NOT Power(50)*0.01.
    //   term3 = 10.
    // term4=term5=1.0.
    // strength = organizationStrength(0,0,900) = round(0.0625*900) = round(56.25) = 56
    //   -> applyMountedLongRangeScale (Range=5>1): round(56/9) = round(6.222) = 6
    // rngTerm = (40+80)*0.01 = 1.20 (FixedRng(40))
    // base firePowerD = 6*1.20*1.2*10*2.1 = 181.44 (identical for both defenders)
    // Just Artillery: defender A (Range>=2) *1.25 = 226.8  -> round 227
    //                 defender B (Range<2)  *0.25 = 45.36  -> round 45
    // Both Units:     defender A *0.75 = 136.08 -> round 136
    //                 defender B *0.75 = 136.08 -> round 136 (SAME as A -- own disasm
    //                   correction: the Range<2 defender is NOT left untouched
    //                   under Both Units, both jump targets converge on the
    //                   SAME 0.75 gate regardless of range, see firePowerCore's
    //                   own citation)
    // No-split baseline (twoDefenderStack=false): round(181.44) = 181, either defender.
    auto fp = [&](int defenderIdx, bool twoDefenderStack, StackTargetChoice choice) {
        FixedRng rng(40);
        return attackFirePowerTotal(st, /*attackerIdx=*/0, defenderIdx, unitTypes, weapons, terrFx, transFx,
                                    tileInfo, map, /*rearAttack=*/false, rng, /*isReturnFire=*/false,
                                    twoDefenderStack, choice);
    };

    CHECK(fp(1, false, StackTargetChoice::kNone) == 181);  // baseline, defender A
    CHECK(fp(2, false, StackTargetChoice::kNone) == 181);  // baseline, defender B

    // Mutation tooth: swapping the 1.25/0.25 pair would make these two equal
    // (or reversed) instead of 227 vs 45.
    CHECK(fp(1, true, StackTargetChoice::kJustArtillery) == 227);
    CHECK(fp(2, true, StackTargetChoice::kJustArtillery) == 45);

    // Mutation tooth: inverting the AI default (making kBothUnits behave
    // like kJustArtillery) would split these into 136/45 or 227/136 instead
    // of the uniform 136/136 both produce.
    CHECK(fp(1, true, StackTargetChoice::kBothUnits) == 136);
    CHECK(fp(2, true, StackTargetChoice::kBothUnits) == 136);
    CHECK(fp(1, true, StackTargetChoice::kNone) == 136);  // kNone == kBothUnits' own default
    CHECK(fp(2, true, StackTargetChoice::kNone) == 136);
}

TEST_CASE("attackFirePowerTotal: isReturnFire reads the weapon's \"HandtoHand\" column, NOT "
          "\"Power\" -- Item A (owner #8), hand-computed vector proving the forward/return-fire "
          "column split [RE FUN_00465830 vs FUN_004654d0, 00466350:10-12, Stage 7 Task 9 Wave 2]") {
    const SpreadTable unitTypes = makeUnitTypes();
    // Deliberately DIVERGENT Power (999) vs HandtoHand (10) so the two
    // firepower readings land at obviously different values -- proof the
    // right column is read for each round, not just "some column changed".
    SpreadTable weapons;
    weapons.header = {"ID", "Range", "Power", "HandtoHand", "Indirect?", "Full Supply", "Supply Cost"};
    weapons.rows = {{"501", "0", "999", "10", "0", "8", "1"}};
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/100, /*origMen=*/100),
         makeUnit(2000, 1, 1, 0, 9002, 5, /*men=*/100, /*origMen=*/100)},
        unitTypes, weapons);
    set.roster.units[0].weaponId = 501;
    set.roster.units[1].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    // Shared factors (same fixture shape as the hand-computed vector above):
    // term1=2.1, term2=1.2 (Natural), term4=term5=1.0, strength=6,
    // rngTerm=(roll%40+80)*0.01 -- FixedRng(40) ignores the requested
    // [0,39] range and always returns 40, giving rngTerm=1.20.
    // Forward (isReturnFire=false): Wave 5 Task R fix round 2 -- an ORDINARY
    // forward melee strike (non-rear, 0048aba0:144's own shape) is param_4=0,
    // no discount, regardless of class/formation (see the hand-computed
    // vector test's own citation). term3 = Power(999)*0.01 = 9.99
    //   firePowerD = 6*1.20*1.2*9.99*2.1 = 181.259... -> round = 181
    // Return-fire (isReturnFire=true): the param_4 gate DOES apply here --
    // 0048aba0:70/0048c510:173 (the defender's own return shot) is param_4=1
    // UNCONDITIONALLY whenever the OVERALL attacking unit's weapon Range==0
    // (both units here carry weapon 501, Range=0, so this holds) -- class=1/
    // formation=0 -> final *1/3. term3 = HandtoHand(10)*0.01 = 0.1
    //   firePowerD = 6*1.20*1.2*0.1*2.1 = 1.8144 -> *1/3 = 0.6048 -> round = 1
    FixedRng rngFwd(40);
    const int fpForward = attackFirePowerTotal(st, /*attackerIdx=*/0, /*defenderIdx=*/1, unitTypes, weapons, terrFx,
                                               transFx, tileInfo, map, /*rearAttack=*/false, rngFwd,
                                               /*isReturnFire=*/false);
    CHECK(fpForward == 181);

    FixedRng rngReturn(40);
    const int fpReturn = attackFirePowerTotal(st, /*attackerIdx=*/0, /*defenderIdx=*/1, unitTypes, weapons, terrFx,
                                              transFx, tileInfo, map, /*rearAttack=*/false, rngReturn,
                                              /*isReturnFire=*/true);
    CHECK(fpReturn == 1);
}

TEST_CASE("attackFirePowerTotal: isReturnFire has NO long-range/9 strength discount (unlike the "
          "forward round) -- Item A [RE FUN_00465830 vs FUN_004654d0:39-41, Stage 7 Task 9 Wave 2]") {
    const SpreadTable unitTypes = makeUnitTypes();
    // A PRIVATE copy of makeWeapons(), not the shared table (Wave 6 Task B):
    // this test isolates the /9 long-range strength discount specifically,
    // deliberately keeping the forward round's own term3 SMALL (distance-1
    // column "2", not the shared fixture's own "24") so the /9 discount stays
    // the ONLY axis driving the forward-vs-return gap this test measures --
    // the shared table's own distinctly-larger distance-1 value (chosen to
    // prove combat_test.cpp's own "Wave 5 Task R" test genuinely changed) would
    // swamp the /9 signal here with an unrelated term3 jump instead.
    SpreadTable weapons = makeWeapons();
    {
        const int col1 = findColumn(weapons, "1");
        REQUIRE(col1 >= 0);
        for (auto& row : weapons.rows)
            if (row[0] == "505") row[size_t(col1)] = "2";
    }
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/900, /*origMen=*/900),
         makeUnit(2000, 1, 1, 0, 9002, 5, /*men=*/100, /*origMen=*/100)},
        unitTypes, weapons);
    set.roster.units[0].weaponId = 505;  // Range=5 -- triggers the forward round's /9 strength scale
    set.roster.units[1].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    // organizationStrength(0,0,900) = round(0.25*0.25*900) = 56.
    // Forward: weaponRange(5)>1 -> strength = round(56/9) = 6 -- the /9 discount fires.
    // Return-fire: no such discount -- strength stays 56, roughly 9x forward's.
    // This is a deliberate SAME-SHOOTER counterfactual (unit 0's own firepower
    // with vs without the /9 discount, Item A's own isolated comparison,
    // unrelated to the param_4 formation-gate block) -- `defenderIdx=0` (self)
    // on the return-fire call, not `1`, so Wave 5 Task R fix round 2's
    // `overallAttackerRange` read (needed to resolve the param_4 gate, see
    // firePowerCore's own citation) sees unit 0's own Range==5 either way and
    // the block stays correctly excluded for BOTH calls, isolating just the
    // /9 discount this test is actually about; using unit 1 (Range==0) as
    // `defenderIdx` here would spuriously satisfy the param_4 gate through a
    // unit this test never intends to represent "the original attacker".
    FixedRng rngFwd(40);
    const int fpForward = attackFirePowerTotal(st, /*attackerIdx=*/0, /*defenderIdx=*/1, unitTypes, weapons, terrFx,
                                               transFx, tileInfo, map, /*rearAttack=*/false, rngFwd,
                                               /*isReturnFire=*/false);
    FixedRng rngReturn(40);
    const int fpReturn = attackFirePowerTotal(st, /*attackerIdx=*/0, /*defenderIdx=*/0, unitTypes, weapons, terrFx,
                                              transFx, tileInfo, map, /*rearAttack=*/false, rngReturn,
                                              /*isReturnFire=*/true);
    CHECK(fpReturn > fpForward * 8);  // return-fire is roughly 9x forward, not merely "bigger"
}

TEST_CASE("attackFirePowerTotal: isReturnFire scales an OUT-OF-SUPPLY shooter by 1/6, it does NOT "
          "hard-zero like the forward round -- Item A [RE FUN_00465830:49-51 vs FUN_004654d0's "
          "own hard zero, _DAT_004ea310=1/6 raw-PE-verified, Stage 7 Task 9 Wave 2]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    // men=2000 (not the usual 100) so the post-/6-scale magnitude clears
    // round-half-away-from-zero's floor to 0 -- a small enough pre-scale
    // firepower would round back down to the SAME 0 either way, which would
    // make this test unable to tell "scaled by 1/6" apart from "hard-zeroed".
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/2000, /*origMen=*/2000),
         makeUnit(2000, 1, 1, 0, 9002, 5, /*men=*/100, /*origMen=*/100)},
        unitTypes, weapons);
    set.roster.units[0].weaponId = 501;
    set.roster.units[1].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 0;  // out of supply
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    FixedRng rngFwd(40);
    const int fpForward = attackFirePowerTotal(st, /*attackerIdx=*/0, /*defenderIdx=*/1, unitTypes, weapons, terrFx,
                                               transFx, tileInfo, map, /*rearAttack=*/false, rngFwd,
                                               /*isReturnFire=*/false);
    CHECK(fpForward == 0);  // forward round hard-zeroes out-of-supply

    FixedRng rngReturn(40);
    const int fpReturn = attackFirePowerTotal(st, /*attackerIdx=*/0, /*defenderIdx=*/1, unitTypes, weapons, terrFx,
                                              transFx, tileInfo, map, /*rearAttack=*/false, rngReturn,
                                              /*isReturnFire=*/true);
    CHECK(fpReturn > 0);  // return-fire round reduces (1/6) but does NOT hard-zero
}

// ---------------------------------------------------------------------------
// Wave 5 Task R: the formation==0 gate mis-scoping (owner playtest: ranged
// attacks produce 0-1 casualties while melee is healthy). Root cause [RE
// FUN_004654d0:51-59, decomp/004654d0_FUN_004654d0.c]: the ORIGINAL's
// `param_4`-gated block (the SAME block combat.md's "FUN_004654d0" section
// pins) has TWO sub-branches -- `weaponRangeClass>1 && formation==0 -> *0.1`
// and `class in {1,2} && formation==0 -> *1/3` -- but is only ENTERED at all
// when `param_4 != 0`. Six real call sites, all raw-disasm-read this round
// (widens the prior five-site table by one, see combat.md's own dated
// subsection for the full trail):
//   0048aba0:70 (defender return-shot) param_4=1   0048aba0:144 (forward) param_4=0
//   0048c510:90 param_4=1                          0048c510:173 param_4=1
//   0048dee0:75 (Range==1 wrapper) param_4=0
//   0048e740:76/93 (Range>1 wrapper, main calls) param_4=0
//   0048e740:204 (Range>1 wrapper, NESTED duel/counter-fire call, firer's
//     OWN weapon Range>1 per the enclosing `1 < ...+0x8c...` guard) param_4=1
// The port's prior gate (`attacker.formation == 0` alone, no isReturnFire or
// Range check) mis-mapped this: since `prepareAttackFormation` (orders.cpp)
// faithfully exempts Range>1 attackers from auto-reform, EVERY ranged attack
// stayed at formation 0 forever and took the *0.1 on top of the already-
// applied /9 mounted-scale (applyMountedLongRangeScale) -- roughly a 1/90
// total discount. Fixed gate: `!isReturnFire && attackerWeaponRange==0 &&
// formation==0`, matching the FIVE originally-tabled call sites (all
// Range==0, all non-return-fire in the port's own architecture). The sixth
// call site (0048e740:204) is a genuinely reachable Range>1 param_4=1 case in
// the ORIGINAL -- it is NOT modeled by the port's two-call firePowerCore at
// all (an unanalyzed nested duel/counter-fire structure, combat.md's own
// dated backlog item has the citation) -- so the *0.1 sub-branch is
// unreachable under THIS gate in the port specifically, not "provably dead in
// the original" (that framing was retracted mid-task after this call site
// surfaced).
TEST_CASE("attackFirePowerTotal: a Range>1 attacker in formation 0 still gets the /9 mounted-scale "
          "strength discount but NOT the formation-gate *0.1 -- Wave 5 Task R, [RE FUN_004654d0:51-59 "
          "+ 0048e740:76/93 param_4=0]") {
    const SpreadTable unitTypes = makeUnitTypes();  // 9007: class 7 (Artillery), avoids the class-1/2 branch
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9007, 5, /*men=*/100, /*origMen=*/100),
         makeUnit(2000, 1, 1, 0, 9002, 5, /*men=*/100, /*origMen=*/100)},
        unitTypes, weapons);
    set.roster.units[0].weaponId = 505;  // Range=5, Power=200 (artillery)
    set.roster.units[1].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();  // rows only cover unitClass==1 (Infantry)
    const TransFxTable transFx = makeUniformTransFx();

    // term1=2.1, term4=term5=1.0.
    // term3 -- RE-DERIVED (Wave 6 Task B, [RE FUN_00466350]): unit 0 (hex 0)
    // attacks unit 1 (hex 1), hexDistance(0,1)==1 (adjacent, same-column
    // stagger), weapon 505's own Range(5)>1 -> rangedWeaponPowerTerm reads
    // the RAW "1" distance column, NOT Power(200)*0.01 -- makeWeapons()'s own
    // citation has the full column table; distance-1 = 24 (RAW, unscaled).
    // term3 = 24.
    // term2: this shared fixture's TerrFx rows are keyed (terrainId,
    // unitClass, formation) and only define unitClass==1 -- class 7
    // (Artillery) has no row, so terrainEffectSum returns resolved=false and
    // coverValue defaults to 0 -> term2 = 0*0.1+1.0 = 1.0 (own debug trace,
    // not a claim about real cover for artillery; a fixture-data gap, not a
    // behavior difference this test is about).
    // strength=organizationStrength(0,0,100)=round(6.25)=6; Range=5>1 ->
    // mounted scale: round(6/9)=1 (class=7 != 5, no cavalry scale).
    // rngTerm=(40+80)*0.01=1.20 (FixedRng(40)).
    // firePowerD = 1*1*1.20*1*1.0*24*2.1 = 60.48.
    // Fixed gate requires attackerWeaponRange==0 -- FALSE here (Range=5) ->
    // the whole formation-gate block (including *0.1) is skipped entirely.
    // round(60.48) = 60. (Pre-fix -- the retired flat term3=2.0 reading --
    // this assertion read 5; further back, before Wave 5 Task R, the old
    // `formation==0`-only gate applied an unconditional *0.1: 5.04*0.1=0.504
    // -> round = 1 -- the ORIGINAL TDD red state this test was written
    // against. Both are stale now: this is the genuinely distance-indexed
    // value, not a coincidence of either prior simplification.)
    FixedRng rng(40);
    const int fp = attackFirePowerTotal(st, /*attackerIdx=*/0, /*defenderIdx=*/1, unitTypes, weapons, terrFx,
                                        transFx, tileInfo, map, /*rearAttack=*/false, rng,
                                        /*isReturnFire=*/false);
    CHECK(fp == 60);
}

// Wave 6 Task B [RE FUN_00466350, raw disasm 0x466350-0x466490]: direct unit
// coverage of `rangedWeaponPowerTerm` itself, isolated from the rest of
// firePowerCore's own arithmetic. Weapon 303 mirrors the REAL WEAPON.TXT
// "12# Napoleon SB" row byte-for-byte (Range=8, Power=15, "0".."8" columns
// 20,17,15,12,11,5,3,3,2 -- corpus-read directly off
// iso/CWG2DATA/SPREAD/WEAPON.TXT this task, not invented), and weapon 502 is
// a Range==1 ("medium") row -- both real corpus shapes, not synthetic
// round numbers, so this test doubles as a corpus cross-check of the pin
// itself. PRE-FIX-FAIL: the retired flat `Power*0.01` reading would answer
// 0.15 for every ranged CHECK below instead of the real per-distance value.
TEST_CASE("rangedWeaponPowerTerm [RE FUN_00466350]: Range<=1 stays flat Power*0.01; Range>1 reads "
          "the RAW \"0\"..\"15\" distance column (real Napoleon SB corpus values); distance>Range "
          "falls back to the RAW Power column") {
    SpreadTable weapons;
    weapons.header = {"ID",  "Range", "Power", "0",  "1",  "2",  "3",
                      "4",   "5",     "6",     "7",  "8"};
    weapons.rows = {
        {"502", "1", "50", "", "", "", "", "", "", "", "", ""},               // medium/short -- always flat
        {"303", "8", "15", "20", "17", "15", "12", "11", "5", "3", "3", "2"},  // real Napoleon SB row
    };
    BattleUnit medium;
    medium.weaponIdx = 0;  // weapon 502
    BattleUnit napoleon;
    napoleon.weaponIdx = 1;  // weapon 303

    // Range<=1 ("medium"/short and melee alike, combat.h's own citation):
    // flat Power*0.01, the SAME reading regardless of `distance` -- the
    // real function's own param_3==0 short-range branch never even calls
    // FUN_00434080 for a distance at all.
    CHECK(rangedWeaponPowerTerm(medium, weapons, /*distance=*/0) == Catch::Approx(0.5));
    CHECK(rangedWeaponPowerTerm(medium, weapons, /*distance=*/99) == Catch::Approx(0.5));

    // Range>1, distance <= Range: the RAW "d" column, NOT distance-1 (the
    // mutation this test's own d==Range boundary case below specifically
    // guards) and NOT *0.01-scaled.
    CHECK(rangedWeaponPowerTerm(napoleon, weapons, /*distance=*/0) == Catch::Approx(20.0));
    CHECK(rangedWeaponPowerTerm(napoleon, weapons, /*distance=*/3) == Catch::Approx(12.0));
    CHECK(rangedWeaponPowerTerm(napoleon, weapons, /*distance=*/6) == Catch::Approx(3.0));
    // distance==Range (the boundary): reads column "8", not the distance>Range
    // fallback -- an off-by-one here (indexing "d-1" instead of "d", or
    // treating the boundary as out-of-range) would read column "7"==3 or the
    // raw Power(15) fallback instead of the real column-8 value 2.
    CHECK(rangedWeaponPowerTerm(napoleon, weapons, /*distance=*/8) == Catch::Approx(2.0));

    // Range>1, distance > Range: RAW Power column, still unscaled (own
    // disasm-verified reachable code in FUN_00466350 itself -- combat.h's own
    // citation notes this is likely unreachable via any LIVE call this port
    // makes, since canAttackHex/withinWeaponReach already gate distance<=Range
    // before firePowerCore runs, but the function itself has no such
    // precondition).
    CHECK(rangedWeaponPowerTerm(napoleon, weapons, /*distance=*/9) == Catch::Approx(15.0));
    CHECK(rangedWeaponPowerTerm(napoleon, weapons, /*distance=*/100) == Catch::Approx(15.0));
}

// The next five tests (Wave 5 Task R, fix round 2) replace two fix-round-1
// tests the spec reviewer caught with a WRONG role assignment (a rear-attack
// vs non-rear-attack ordinary forward strike were conflated, and return
// fire's own always-on-for-melee behavior was asserted backwards). Together
// they pin the corrected rule -- `overallAttackerRange==0 && (isReturnFire ||
// rearAttack)` -- across every axis raw disasm actually distinguishes:
// forward-vs-rear, forward-vs-return, and melee-vs-long-range overall attack
// (see firePowerCore's own citation for the full ten-site trail).

TEST_CASE("attackFirePowerTotal: an ORDINARY (non-rear) forward melee strike does NOT get the "
          "param_4 formation-gate *1/3, even at class 1/formation 0 -- Wave 5 Task R fix round 2 "
          "[RE 0048aba0:144 param_4=0]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/100, /*origMen=*/100),
         makeUnit(2000, 1, 1, 0, 9002, 5, /*men=*/100, /*origMen=*/100)},
        unitTypes, weapons);
    set.roster.units[0].weaponId = 501;  // Range=0 (melee), class 1 (Infantry)
    set.roster.units[1].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    // Same shape as the hand-computed vector test: firePowerD = 9.072.
    // Gate: overallAttackerRange==0 (true) but (isReturnFire=false ||
    // rearAttack=false) is FALSE -- an ORDINARY forward strike is never the
    // defender's return shot and isn't a rear attack -- so the block is
    // skipped regardless of class/formation. round(9.072) = 9.
    FixedRng rng(40);
    const int fp = attackFirePowerTotal(st, /*attackerIdx=*/0, /*defenderIdx=*/1, unitTypes, weapons, terrFx,
                                        transFx, tileInfo, map, /*rearAttack=*/false, rng,
                                        /*isReturnFire=*/false);
    CHECK(fp == 9);
}

TEST_CASE("attackFirePowerTotal: a REAR-ATTACK forward melee strike DOES get the param_4 "
          "formation-gate *1/3 -- Wave 5 Task R fix round 2 [RE 0048c510:90 param_4=1, only reached "
          "via 0048aba0's own rear-attack redirect]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/100, /*origMen=*/100),
         makeUnit(2000, 1, 1, 0, 9002, 5, /*men=*/100, /*origMen=*/100)},
        unitTypes, weapons);
    set.roster.units[0].weaponId = 501;  // Range=0 (melee), class 1 (Infantry)
    set.roster.units[1].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    // Identical fixture to the ordinary-forward test above, `rearAttack=true`
    // is the ONLY difference -- isolates the rear-attack axis specifically.
    // firePowerD = 9.072. Gate: overallAttackerRange==0 && (false ||
    // rearAttack=true) -> TRUE -> class(1) in {1,2} -> *1/3 = 3.024 ->
    // round = 3. (0048c510 -- the wrapper this represents -- is reached ONLY
    // via 0048aba0's own internal rear-attack redirect, combat.md's own
    // dispatch-key citation, so a rear attack always implies Range==0 here.)
    FixedRng rng(40);
    const int fp = attackFirePowerTotal(st, /*attackerIdx=*/0, /*defenderIdx=*/1, unitTypes, weapons, terrFx,
                                        transFx, tileInfo, map, /*rearAttack=*/true, rng,
                                        /*isReturnFire=*/false);
    CHECK(fp == 3);
}

TEST_CASE("attackFirePowerTotal: the DEFENDER's return shot in a melee (Range==0 overall attack) "
          "DOES get the param_4 formation-gate *1/3 -- Wave 5 Task R fix round 2 [RE 0048aba0:70/ "
          "0048c510:173 param_4=1, unconditional whenever the overall attack is melee]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();  // HandtoHand(501) == Power(501) == 50
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/300, /*origMen=*/300),
         makeUnit(2000, 1, 1, 0, 9002, 5, /*men=*/100, /*origMen=*/100)},
        unitTypes, weapons);
    set.roster.units[0].weaponId = 501;  // the overall attacker: Range=0
    set.roster.units[1].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    // firePowerD before the gate = 28.728 (term3 unchanged, HandtoHand==
    // Power==50 for weapon 501). `defenderIdx=1` here plays the ORIGINAL
    // ATTACKER's slot (resolveAttack's own real return-fire calling
    // convention, firePowerCore's own citation) -- its weapon Range==0
    // makes `overallAttackerRange==0`; `isReturnFire=true` alone then
    // satisfies the gate unconditionally, no rearAttack needed. class(1) in
    // {1,2} -> *1/3 = 9.576 -> round = 10.
    FixedRng rng(40);
    const int fp = attackFirePowerTotal(st, /*attackerIdx=*/0, /*defenderIdx=*/1, unitTypes, weapons, terrFx,
                                        transFx, tileInfo, map, /*rearAttack=*/false, rng,
                                        /*isReturnFire=*/true);
    CHECK(fp == 10);
}

TEST_CASE("attackFirePowerTotal: a defender's return shot against a Range>1 (long-range) overall "
          "attack does NOT get the param_4 formation-gate discount -- Wave 5 Task R fix round 2 "
          "[RE 0048e740:76 param_4=0, the ordinary defender-return-shot call inside the Range>1 "
          "wrapper]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/100, /*origMen=*/100),   // the overall attacker: artillery
         makeUnit(2000, 1, 1, 0, 9001, 5, /*men=*/300, /*origMen=*/300)},  // the defender, now returning fire
        unitTypes, weapons);
    set.roster.units[0].weaponId = 505;  // Range=5 -- the overall attack is long-range
    set.roster.units[1].weaponId = 501;  // Range=0 -- irrelevant: the OVERALL attacker's Range gates this
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[1].supply = 8;
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    // Realistic return-fire call: `attackerIdx=1` (the defender, now the
    // shooter), `defenderIdx=0` (the ORIGINAL attacker's slot, resolveAttack's
    // own calling convention). firePowerD before the gate = 28.728 (same
    // shape as the melee-return test above -- unit 1's own strength/terms).
    // `overallAttackerRange` reads unit 0's weapon (Range=5) via `defenderIdx`
    // -> != 0 -> gate FALSE regardless of `isReturnFire` -- round(28.728) =
    // 29, no discount. Guards the `overallAttackerRange` ternary itself (a
    // return-fire call does NOT automatically enter the block; it depends on
    // the ORIGINAL attacker's Range, not the current firer's).
    FixedRng rng(40);
    const int fp = attackFirePowerTotal(st, /*attackerIdx=*/1, /*defenderIdx=*/0, unitTypes, weapons, terrFx,
                                        transFx, tileInfo, map, /*rearAttack=*/false, rng,
                                        /*isReturnFire=*/true);
    CHECK(fp == 29);
}

TEST_CASE("attackFirePowerTotal: a Range>1 (artillery) DEFENDER's return shot in a melee DOES get "
          "the restored *0.1 formation-gate sub-branch -- Wave 5 Task R fix round 2 [RE the "
          "attackerWeaponRange>1 sub-branch, wrongly deleted as dead-in-the-port by fix round 1; "
          "genuinely reachable once the gate correctly includes return fire]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/100, /*origMen=*/100),   // the overall attacker: melee
         makeUnit(2000, 1, 1, 0, 9007, 5, /*men=*/100, /*origMen=*/100)},  // class 7 (Artillery) defender
        unitTypes, weapons);
    set.roster.units[0].weaponId = 501;  // Range=0 -- the overall attack is melee
    set.roster.units[1].weaponId = 505;  // Range=5 -- the DEFENDER'S OWN weapon (unlimbered guns, caught)
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[1].supply = 8;
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();  // rows only cover unitClass==1 -> class 7's own term2 == 1.0
    const TransFxTable transFx = makeUniformTransFx();

    // Realistic return-fire call: `attackerIdx=1` (the artillery defender,
    // now the shooter), `defenderIdx=0` (the original melee attacker's
    // slot). strength=organizationStrength(0,0,100)=round(6.25)=6 (isReturnFire
    // skips the /9 mounted-scale branch entirely -- established Item A
    // behavior, unaffected by this fix). term1=2.1, term2=1.0 (class 7 has no
    // TerrFx row in this fixture, resolved=false -> coverValue=0), term3=
    // HandtoHand(200)*0.01=2.0 (weapon 505's own HandtoHand==Power==200).
    // firePowerD = 6*1.20*1.0*2.0*2.1 = 30.24. Gate: overallAttackerRange
    // (unit 0's own weapon, via `defenderIdx`) == 0 -> TRUE (isReturnFire).
    // attackerWeaponRange (the CURRENT firer -- the artillery defender, unit
    // 1's OWN weapon) == 5 > 1 -> *0.1 = 3.024 -> round = 3. class(7) not in
    // {1,2} -> the *1/3 sub-branch stays inert here, isolating the *0.1 one.
    FixedRng rng(40);
    const int fp = attackFirePowerTotal(st, /*attackerIdx=*/1, /*defenderIdx=*/0, unitTypes, weapons, terrFx,
                                        transFx, tileInfo, map, /*rearAttack=*/false, rng,
                                        /*isReturnFire=*/true);
    CHECK(fp == 3);
}

TEST_CASE("attackFirePowerTotal: a DAMAGED attacker's firepower reads CURRENT men, not origMen "
          "(Stage 6 Task 15 F1 regression guard)") {
    // Same fixture as the hand-computed vector above, but the attacker is
    // ALREADY damaged: men=50 of an origMen=100. combat.md's Task 15 item 10
    // (2026-07-11 dyntrace: current men live at roster +0xbc, FUN_00475180/
    // organizationStrength reads the CURRENT-men field) settles that the live
    // engine feeds current men into the organization-strength term -- origMen
    // (starting TOE) only masks the divergence while a unit is turn-1-fresh
    // (men==origMen), which is why the fresh-unit vectors above never caught
    // it. This test pins the DAMAGED case so the men reading can't silently
    // regress back to origMen.
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/50, /*origMen=*/100),
         makeUnit(2000, 1, 1, 0, 9002, 5, /*men=*/100, /*origMen=*/100)},
        unitTypes, weapons);
    set.roster.units[0].weaponId = 501;  // melee, Power=50
    set.roster.units[1].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();  // Prepared=6, Natural=2
    const TransFxTable transFx = makeUniformTransFx();

    // Identical terms to the fresh-unit vector (term1=2.1, term2=1.2,
    // term3=0.5, term4=term5=1.0; rngTerm=(roll+80)*0.01 -- FixedRng(40)
    // ignores the requested [0,39] range and always returns 40, giving
    // rngTerm=1.20, the SAME as the fresh-unit vector above) -- ONLY the
    // strength input differs:
    //   CURRENT men:  strength = organizationStrength(0,0,50)  = round(0.25*0.25*50)  = round(3.125) = 3
    //   origMen (bug): strength = organizationStrength(0,0,100) = round(0.25*0.25*100) = round(6.25)  = 6
    // firePowerD = strength*1*1.20*1*1.2*0.5*2.1. This is an ORDINARY forward
    // melee strike (non-rear) -- Wave 5 Task R fix round 2 -- so the param_4
    // formation-gate block does NOT apply (see the hand-computed vector
    // test's own citation), no *1/3:
    //   men:     3 * 1.20*1.2*0.5*2.1 = 4.536 -> round = 5  (correct)
    //   origMen: 6 * ...                = 9.072 -> round = 9  (the men-vs-origMen bug this test guards)
    FixedRng rng(40);
    const int fp = attackFirePowerTotal(st, /*attackerIdx=*/0, /*defenderIdx=*/1, unitTypes, weapons, terrFx,
                                        transFx, tileInfo, map, /*rearAttack=*/false, rng);
    CHECK(fp == 5);
}

TEST_CASE("checkRearAttack: a second attack from the opposite side answers true, and marks the log") {
    const SpreadTable weapons = makeWeapons();
    const SpreadTable unitTypes = makeUnitTypes();
    // Defender at (1,1); attacker A comes from the N neighbor (1,0),
    // attacker B (a second unit) comes from the S neighbor (1,2) --
    // hexNeighbors' own fixed layout puts N/S as opposite indices 0/1.
    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/100, 0, 9001),   // attacker A @ (1,0)
                               makeUnit(1001, 0, /*hexId=*/102, 0, 9001),   // attacker B @ (1,2)
                               makeUnit(2000, 1, /*hexId=*/101, 0, 9002)},  // defender @ (1,1)
                              unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);

    // First attack, from A (N side) -- not a rear attack (log starts empty).
    CHECK_FALSE(checkRearAttack(st, 0, 101, weapons));
    CHECK(st.units[2].attackedFromDir != std::array<bool, 6>{});  // something got marked

    // Second attack, from B (S side, the opposite of A's direction) -- IS a
    // rear attack.
    CHECK(checkRearAttack(st, 1, 101, weapons));
}
