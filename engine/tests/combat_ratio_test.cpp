// Directed morale firepower ratio and predictor tests (Stage 12 T4).
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <string>

#include "combat_test_util.h"
#include "rules/battle_state.h"
#include "rules/combat.h"
#include "rules/retreat.h"
#include "rules/stat_roller.h"
#include "rules_test_util.h"

using namespace cwg2;
using namespace cwg2::rules_test;

// ---------------------------------------------------------------------------
// Stage 8 W1-B fix round 2: predictBreakOutcome (combat_DrlPredictBreakOutcome,
// `00464760`, combat.h's own full unpack citation) -- the escalate-only
// predictor comboMoraleAndVp's attacker-outcome input reads for kMelee/
// kRearAttack dispatch. Threshold math derived inline from literal
// constants and calcAttackNumber's own already-pinned formula, not by
// calling comboMoraleAndVp/resolveAttack back.
// ---------------------------------------------------------------------------

namespace {
// attackNumber = ((stat9*4 + leaderStat) * 0.2 - terrainTerm) * 0.02, per
// calcAttackNumber's own already-pinned formula (leaderStat=1: no leader is
// assigned in this section's fixtures and 0044aed0 clamps the slot to [1,99]). `terrainTerm` defaults to
// 3.0 (Wave 3 fix: TerrFxRow::morale, this section's shared
// makeUniformTerrFx() class-1 grass row, resolved at the ATTACKER's own hex
// 0) -- every fixture below whose attacker is unitTypeId 9001 (class 1)
// picks this up; the one exception (the "override does NOT fire" test,
// attacker unitTypeId 9008/class 3, a class this shared TerrFx table has no
// row for) never calls this helper, so it needs no override.
double expectedAttackNumber(int stat9, double terrainTerm = 3.0) {
    return ((double(stat9) * 4.0 + 1.0) * 0.2 - terrainTerm) * 0.02;
}

TerrFxTable stackTerrain() {
    const auto row = [](int unitClass, int formation) {
        // Morale (col 16) 59 holds the attacker's attack number at .42 with stat9 100, so every
        // shooter's 00466190 term1 is 3.1 (Stage 16 T2c): ((100*4 + 1)*0.2 - 59)*0.02 = .424.
        return "1\tGrass\t" + std::to_string(unitClass) + "\t" + std::to_string(formation) +
               "\tGrass\t0\t1\t3\t0\t3\t0\t1\t6\t2\t0\t0\t59\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tGrass\r\n";
    };
    const std::string tsv = kTerrFxHeader + row(1, 0) + row(1, 1) + row(5, 0) + row(5, 1);
    return parseTerrFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TERRFX.TXT");
}
}  // namespace

TEST_CASE("morale ratios: exact and adjacent firepower and strength support caps in both consumers") {
    const SpreadTable types = makeUnitTypes();
    SpreadTable weapons = makeWeapons();
    weapons.rows.push_back({"506", "0", "100", "100", "0", "8", "1", "", "", "", "", "", ""});
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tiles = makeUniformTileInfo();
    TerrFxTable terrain = makeUniformTerrFx();
    for (auto& row : terrain.rows) row.coverNatural = row.coverPrepared = 0;
    // Every shooter's 00466190 term1 is (stat9 100 + 210) * 0.01 = 3.1 (Stage 16 T2c); the
    // attacker's attack number is held at .42 by the terrain Morale term instead of a low stat9:
    // ((100*4 + 1)*0.2 - 59)*0.02 = .424.
    for (auto& row : terrain.rows) row.morale = 59;
    const TransFxTable trans = makeUniformTransFx();
    auto stateFor = [&](int smallerMen, int largeWeaponId) {
        ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, 40, 40),
                                   makeUnit(2000, 1, 1, 0, 9002, 5, smallerMen, smallerMen)}, types, weapons);
        set.roster.units[0].weaponId = largeWeaponId;
        set.roster.units[1].weaponId = 501;
        set.roster = resolveRoster(set.roster.units, {}, {}, types, weapons);
        BattleState st = buildBattleState(set);
        for (auto& u : st.units) u.supply = 8;
        for (auto& u : st.units) u.stat7 = u.stat8 = u.stat9 = 100;  // attackNumber .42: both reach ratios.
        return st;
    };
    auto checkBoth = [&](int smallerMen, int largeWeaponId, MoraleOutcome expected) {
        const BattleState st = stateFor(smallerMen, largeWeaponId);
        CHECK(predictBreakOutcome(st, 0, 1, types, weapons, terrain, trans, tiles, map, kBeginner) == expected);
        CHECK(retreatCheck(st, 0, 1, types, weapons, terrain, trans, tiles, map, kBeginner) == expected);
    };

    // At equal Power=50 and zero cover, shots are round(men*3.1*.5).
    // Direct 40 -> 62; aggregate 19/20/21 -> 29/31/33. The firepower
    // ratios straddle and equal .5, while strengths 19/40..21/40 stay <.75.
    checkBoth(19, 501, MoraleOutcome::kStandFast);
    checkBoth(20, 501, MoraleOutcome::kStandFast);
    checkBoth(21, 501, MoraleOutcome::kRout);

    // Power=100 on unit 0 makes its direct/hex shot 40*3.1=124. The
    // opposite Power=50 shots at men 29/30/31 round to 45/47/48:
    // all stay below half of 124, while strengths are .725/.75/.775.
    checkBoth(29, 506, MoraleOutcome::kStandFast);
    checkBoth(30, 506, MoraleOutcome::kStandFast);
    checkBoth(31, 506, MoraleOutcome::kRout);
}

TEST_CASE("morale ratios: IEEE zero numerator and denominator follow the strict-greater branch") {
    const SpreadTable types = makeUnitTypes();
    SpreadTable weapons = makeWeapons();
    weapons.rows.push_back({"507", "0", "0", "0", "0", "8", "1", "", "", "", "", "", ""});
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tiles = makeUniformTileInfo();
    const TerrFxTable terrain = makeUniformTerrFx();
    const TransFxTable trans = makeUniformTransFx();
    auto check = [&](int weapon0, int weapon1, MoraleOutcome expected) {
        ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, 40, 40),
                                   makeUnit(2000, 1, 1, 0, 9002, 5, 20, 20)}, types, weapons);
        set.roster.units[0].weaponId = weapon0;
        set.roster.units[1].weaponId = weapon1;
        set.roster = resolveRoster(set.roster.units, {}, {}, types, weapons);
        BattleState st = buildBattleState(set);
        for (auto& u : st.units) { u.supply = 8; u.stat7 = u.stat8 = 100; }
        st.units[0].stat9 = 30;
        // Strength ratio 20/40=.5 throughout, so only firepower decides.
        CHECK(predictBreakOutcome(st, 0, 1, types, weapons, terrain, trans, tiles, map, kBeginner) == expected);
        CHECK(retreatCheck(st, 0, 1, types, weapons, terrain, trans, tiles, map, kBeginner) == expected);
    };
    check(507, 507, MoraleOutcome::kStandFast); // 0/0 is unordered; !(NaN > .5).
    check(507, 501, MoraleOutcome::kRout);      // positive/0 exceeds .5.
    check(501, 507, MoraleOutcome::kStandFast); // 0/positive clears .5.
}

TEST_CASE("morale ratios: directed two-shooter stack rounds each mode-zero shot and uses attack rear state") {
    const SpreadTable types = makeUnitTypes();
    SpreadTable weapons = makeWeapons();
    weapons.rows.push_back({"506", "0", "52", "52", "0", "8", "1", "", "", "", "", "", ""});
    weapons.rows.push_back({"507", "0", "55", "55", "0", "8", "1", "", "", "", "", "", ""});
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tiles = makeUniformTileInfo();
    const TerrFxTable terrain = stackTerrain();
    const TransFxTable trans = makeUniformTransFx();
    auto stateFor = [&](bool retreat, int cavalryMen) {
        const int stackHex = retreat ? 0 : 1;
        ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5,
                                                    retreat ? 9 : 40, retreat ? 9 : 40),
                                   makeUnit(2000, 1, 1, 0, 9002, 5,
                                            retreat ? 10 : 9, retreat ? 10 : 9),
                                   makeUnit(2001, retreat ? 0 : 1, stackHex, 0, 9005, 5,
                                            cavalryMen, cavalryMen),
                                   makeUnit(3000, 1, 2, 0, 9002, 5, 50, 50)}, types, weapons);
        set.roster.units[0].weaponId = 501;
        set.roster.units[1].weaponId = retreat ? 506 : 501;
        set.roster.units[2].weaponId = retreat ? 507 : 506;
        set.roster.units[3].weaponId = 501;
        set.roster = resolveRoster(set.roster.units, {}, {}, types, weapons);
        BattleState st = buildBattleState(set);
        for (auto& u : st.units) { u.supply = 8; u.stat7 = u.stat8 = u.stat9 = 100; }
        st.units[retreat ? 0 : 1].dugIn = true;
        return st;
    };

    // Predictor: direct A(40,Power50)=64; defender-hex mode-0 shots are
    // infantry 9*3.1*.5*1.12=15.624->16 and cavalry
    // 10*3.1*.52*1.04=16.7648->17. Per-shot sum 33/64 exceeds .5,
    // while round(32.3888)/64=.5 falsely stands. Mode 1 gives 15+12=27
    // and also falsely stands. Strength support is 19/40=.475.
    // Retreat: opponent direct 10*3.1*.52*1.04=16.7648->17;
    // checked-hex infantry remains 16, cavalry Power55 gives
    // 10*3.1*.55*1.04=17.732->18. Direct/aggregate=17/34=.5;
    // round(raw total 33.356) gives 17/33>.5 and falsely routs.
    // Opponent strength / checked-hex strength = 10/19 < .75.
    for (bool retreat : {false, true}) {
        INFO("retreat consumer=" << retreat);
        const BattleState st = stateFor(retreat, 10);
        REQUIRE(st.unitsAt(retreat ? 0 : 1).size() == 2);
        if (retreat) {
            FirePowerContext direct;
            FirePowerContext aggregate;
            aggregate.coverMode = FirePowerCoverMode::kPreparedOrNatural;
            CHECK(roundHalfAway(firePowerDeterministic(st, 1, 0, types, weapons, terrain, trans, tiles, map, direct, 0)) == 17);
            CHECK(roundHalfAway(firePowerDeterministic(st, 0, 0, types, weapons, terrain, trans, tiles, map, aggregate, 0)) == 16);
            CHECK(roundHalfAway(firePowerDeterministic(st, 2, 0, types, weapons, terrain, trans, tiles, map, aggregate, 0)) == 18);
        }
        const auto outcome = [&](const BattleState& value, bool rear) {
            return retreat ? retreatCheck(value, 0, 1, types, weapons, terrain, trans, tiles, map, kBeginner, rear)
                           : predictBreakOutcome(value, 0, 1, types, weapons, terrain, trans, tiles, map, kBeginner, rear);
        };
        CHECK(outcome(st, false) == (retreat ? MoraleOutcome::kStandFast : MoraleOutcome::kRout));
        // Rear state switches dug infantry to Natural: 14.508->15.
        // Predictor 15+17=32 exactly at its cap; retreat 17/(15+18)>.5.
        CHECK(outcome(st, true) == (retreat ? MoraleOutcome::kRout : MoraleOutcome::kStandFast));
        if (retreat) {
            BattleState ordinary = st;
            BattleState rear = st;
            const StatRollInputs rolls = kBeginnerNoLog;
            const RuleTables tables{types, weapons, map, tiles, terrain, trans};
            FixedRng rng(50);
            CHECK(resolveMoraleOutcome(ordinary, 0, 1, 1, tables, rolls, rng).kind ==
                  CombatOutcomeKind::kNone);
            CHECK(resolveMoraleOutcome(rear, 0, 1, 1, tables, rolls, rng, true).kind ==
                  CombatOutcomeKind::kRout);
        }

        // With cavalry men8, predictor adds 13.41184->13, reaching
        // 16+13=29 and standing fast despite unrelated hex2's 50 men.
        // Retreat adds 14.1856->14: 17/(16+14)>.5, so it routs.
        const BattleState lower = stateFor(retreat, 8);
        CHECK(outcome(lower, false) == (retreat ? MoraleOutcome::kRout : MoraleOutcome::kStandFast));
    }
}

TEST_CASE("predictBreakOutcome: weak defender fire and strength support a low-stat attacker in both bands") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, 1000, 1000),
                               makeUnit(2000, 1, 1, 0, 9002, 5, 50, 50)}, unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    for (auto& u : st.units) u.supply = 8;
    st.units[0].stat7 = st.units[0].stat8 = 100;
    st.units[1].stat7 = st.units[1].stat8 = 10;
    st.units[1].stat9 = 30;

    // organizationStrength: attacker = 1000; defender = round(.325^2*50)=5.
    // Both use weapon 501, equal elevation, no leader, Natural cover 2. Term1 is
    // (stat9 + 210)*.01 (00466190, Stage 16 T2c): attacker 2.4 | 2.8 (stat9 30 | 70),
    // defender 2.4 (stat9 30). Direct = round(1000*2.4|2.8*.5*1.04) = 1248|1456;
    // defender mode-0 shot = round(5*2.4*.5*1.04)=6, so aggregate/direct < .5;
    // strength support=5/1000 < .75. The former attacker-at-each-target
    // aggregate was the same shot as direct (ratio 1) and fails this case.
    for (int stat9 : {30, 70}) {
        st.units[0].stat9 = stat9;
        REQUIRE(expectedAttackNumber(stat9) < (stat9 == 30 ? 0.9 : 1.2));
        CHECK(predictBreakOutcome(st, 0, 1, unitTypes, weapons, terrFx, transFx, tileInfo, map, kBeginner) ==
              MoraleOutcome::kStandFast);

        st.units[1].men = st.units[1].origMen = 10000;
        // Defender strength=round(.325^2*10000)=1056 and mode-0 firepower
        // round(1056*2.4*.5*1.04)=1318. Thus 1318/1248|1456 >.5 and
        // 1056/1000 >.75; both support gates now fail.
        CHECK(predictBreakOutcome(st, 0, 1, unitTypes, weapons, terrFx, transFx, tileInfo, map, kBeginner) ==
              (stat9 == 30 ? MoraleOutcome::kRout : MoraleOutcome::kRetreat));
        st.units[1].men = st.units[1].origMen = 50;
    }
}

TEST_CASE("predictBreakOutcome: attacker's own escape hatch (stat7/8/9 < 2) -> kRout "
          "immediately, even with a strong attackNumber that would otherwise stand fast "
          "[RE 00464760:35-40 -- the SAME {stat7,stat8,stat9}<2 triple retreatCheck's own "
          "unit-side check uses, applied here to the ATTACKER]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, 200, 200), makeUnit(2000, 1, 1, 0, 9002, 5, 200, 200)},
                              unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].stat8 = 20;
    st.units[0].stat9 = 100;  // would otherwise give attackNumber=1.54 (Wave 3: terrain-inclusive;
                              // was 1.6 pre-terrain-fix) >= retreatConstant(1.2) -> kStandFast
    st.units[0].stat7 = 1;    // escape hatch: stat7 < 2

    CHECK(predictBreakOutcome(st, 0, 1, unitTypes, weapons, terrFx, transFx, tileInfo, map, kBeginner) == MoraleOutcome::kRout);
}

TEST_CASE("predictBreakOutcome: attackNumber >= retreatConstant(0.9 default) -> kStandFast, "
          "bypassing the ratio checks entirely [RE 00464760:100-117]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, 200, 200), makeUnit(2000, 1, 1, 0, 9002, 5, 200, 200)},
                              unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    // makeUnit (unlike makeUnitWithStats) leaves stat7/8/9 at 0 -- clear of
    // the escape hatch (>=2) is required on every fixture in this section
    // that isn't specifically testing the escape hatch itself.
    st.units[0].stat7 = 10;
    st.units[0].stat8 = 20;
    st.units[0].stat9 = 100;  // attackNumber = (100*4*0.2-3)*0.02 = 1.54 (Wave 3, terrain-inclusive)
    st.units[0].supply = 8;
    st.units[1].stat7 = st.units[1].stat8 = st.units[1].stat9 = 100;
    st.units[1].supply = 8;

    REQUIRE(expectedAttackNumber(100) >= 1.2);
    // As in the low-stat unsupported fixture, attacker strength is
    // round(.325*.4*200)=26 and defender strength is 200. Term1 (stat9 + 210)*.01:
    // the attacker mode-1 shot is round(26*3.1*.5*1.04)=42, the defender mode-0
    // shot round(200*3.1*.5*1.04)=322 (Natural=2): both 322/42 > .5 and
    // 200/26 > .75 defeat support. Without this early return, attackNumber
    // 1.54 would fall through to kRetreat.
    CHECK(predictBreakOutcome(st, 0, 1, unitTypes, weapons, terrFx, transFx, tileInfo, map, kBeginner) ==
         MoraleOutcome::kStandFast);
}

TEST_CASE("predictBreakOutcome: strong lone defender defeats support and routs a low-stat attacker") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, 200, 200), makeUnit(2000, 1, 1, 0, 9002, 5, 200, 200)},
                              unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].stat7 = 10;
    st.units[0].stat8 = 20;
    st.units[0].stat9 = 30;
    st.units[1].stat7 = st.units[1].stat8 = st.units[1].stat9 = 100;
    st.units[1].supply = 8;  // 200 strength vs attacker's round(.325*.4*200)=26.

    REQUIRE(expectedAttackNumber(30) < 0.9);
    CHECK(predictBreakOutcome(st, 0, 1, unitTypes, weapons, terrFx, transFx, tileInfo, map, kBeginner) == MoraleOutcome::kRout);
}

// RE 00464760:192-223 -- the routConstant-band gate is skipped entirely in the
// [routConstant, retreatConstant) range, converging straight to the
// wellSupported/kRetreat tail. (Note: the CMake test-discovery description above
// intentionally avoids an unmatched '[' in the TEST_CASE name itself -- Catch2's
// catch_discover_tests silently welds all subsequent test names into one bogus
// CTest entry once the cumulative --list-tests output goes bracket-unbalanced.)
TEST_CASE("predictBreakOutcome: attackNumber in the rout..retreat band, "
          "unsupported -> kRetreat not kRout") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, 200, 200), makeUnit(2000, 1, 1, 0, 9002, 5, 200, 200)},
                              unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].stat7 = 10;
    st.units[0].stat8 = 20;
    // RE-DERIVED (Wave 3 fix, issue #23 terrain half): stat9=60 gave
    // attackNumber=0.96 pre-terrain-fix -- a comfortable 0.06 margin above
    // routConstant(0.9). Once calcAttackNumber's terrain term went live
    // (this fixture's attacker sits on this section's shared
    // makeUniformTerrFx() class-1 grass row, TerrFxRow::morale=+3,
    // SUBTRACTED), that exact 0.06 margin is what the terrain term now
    // consumes (3*0.02=0.06), landing EXACTLY on the routConstant boundary --
    // too fragile a fixture to keep (a hairline floating-point rounding
    // difference between this file's own arithmetic and calcAttackNumber's
    // could tip either way). stat9=70 restores a real margin: attackNumber =
    // (70*4*0.2-3)*0.02 = 1.06, comfortably inside [routConstant 0.9,
    // retreatConstant 1.2).
    st.units[0].stat9 = 70;
    st.units[1].stat7 = st.units[1].stat8 = st.units[1].stat9 = 100;
    st.units[1].supply = 8;

    REQUIRE(expectedAttackNumber(70) >= 0.9);
    REQUIRE(expectedAttackNumber(70) < 1.2);
    CHECK(predictBreakOutcome(st, 0, 1, unitTypes, weapons, terrFx, transFx, tileInfo, map, kBeginner) ==
         MoraleOutcome::kRetreat);
}

TEST_CASE("predictBreakOutcome: the override constants (routConstant/retreatConstant -> 0.1/0.2) "
          "fire when the defender is a LONE Specialist and the attacker's own class is not in "
          "{2,3,4,6} -- an attackNumber that would otherwise kRout now clears the LOWERED "
          "retreatConstant and stands fast instead [RE 00464760:66-133, raw-immediate constants "
          "0x9999999a/0x3fb99999 (0.1) and 0x9999999a/0x3fc99999 (0.2), byte-verified]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    // Attacker unitTypeId 9001 (class 1, Infantry -- not in the {2,3,4,6}
    // exclusion set); defender unitTypeId 9008 (class 3, Specialist), the
    // ONLY occupant of its own hex.
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, 200, 200), makeUnit(2000, 1, 1, 0, 9008, 5, 200, 200)},
                              unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].stat7 = 10;
    st.units[0].stat8 = 20;
    st.units[0].stat9 = 30;  // attackNumber=0.42 (Wave 3, terrain-inclusive; was 0.48 pre-terrain-fix)
    st.units[0].supply = 8;
    st.units[1].stat7 = st.units[1].stat8 = st.units[1].stat9 = 100;
    st.units[1].supply = 8;

    REQUIRE(expectedAttackNumber(30) < 0.9);   // fails the DEFAULT routConstant band
    REQUIRE(expectedAttackNumber(30) >= 0.2);  // clears the OVERRIDDEN retreatConstant
    // organizationStrength: attacker round(.325*.4*200)=26; defender 200.
    // Term1 (stat9 + 210)*.01: the attacker mode-1 shot is round(26*2.4*.5*1.04)=32.
    // The lone Specialist's mode-0 shot has no terrain row and is 200*3.1*.5=310.
    // Thus aggregate/direct=310/32 > .5 and strength support=200/26 > .75:
    // without the Specialist override, .42 < default routConstant .9 and
    // the unsupported attacker routs. With it, .42 >= retreatConstant .2.
    CHECK(predictBreakOutcome(st, 0, 1, unitTypes, weapons, terrFx, transFx, tileInfo, map, kBeginner) ==
         MoraleOutcome::kStandFast);
}

TEST_CASE("predictBreakOutcome: the override does NOT fire when the attacker's own class IS in "
          "the {2,3,4,6} exclusion set, even against a lone Specialist defender [RE 00464760:96-101]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    // Attacker unitTypeId 9008 is class 3 (Specialist) -- IN the exclusion
    // set -- against the SAME lone-Specialist-defender fixture as above.
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9008, 5, 200, 200), makeUnit(2000, 1, 1, 0, 9008, 5, 200, 200)},
                              unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].stat7 = 10;
    st.units[0].stat8 = 20;
    st.units[0].stat9 = 30;
    st.units[1].stat7 = st.units[1].stat8 = st.units[1].stat9 = 100;
    st.units[1].supply = 8;

    CHECK(predictBreakOutcome(st, 0, 1, unitTypes, weapons, terrFx, transFx, tileInfo, map, kBeginner) == MoraleOutcome::kRout);
}

TEST_CASE("term5's seat reaches the morale predictors: 00464760's defender-hex shot at difficulty != 0 "
          "[RE 00464760 -> 00465420 -> 004654d0 4655e4 -> 00466590 4665c0]",
          "[stage22][defenses]") {
    const SpreadTable types = makeUnitTypes();
    SpreadTable weapons = makeWeapons();
    weapons.rows.push_back({"506", "0", "100", "100", "0", "8", "1", "", "", "", "", "", ""});
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tiles = makeUniformTileInfo();
    TerrFxTable terrain = makeUniformTerrFx();
    for (auto& row : terrain.rows) row.coverNatural = row.coverPrepared = 0;
    for (auto& row : terrain.rows) row.morale = 59;  // attack number .42, as above: both ratios are reached
    const TransFxTable trans = makeUniformTransFx();
    // Attacker 0 (side 0, Power 50, 40 men) on its own half; defender 1 (side 1, Power 100, 24 men) has
    // defended 3 times. Its mode-0 shot at the attacker over the attacker's direct shot is about 1.2 * term5;
    // strength support 24/40 stays under .75.
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, 40, 40), makeUnit(2000, 1, 1, 0, 9002, 5, 24, 24)},
                              types, weapons);
    set.roster.units[0].weaponId = 501;
    set.roster.units[1].weaponId = 506;
    set.roster = resolveRoster(set.roster.units, {}, {}, types, weapons);
    BattleState st = buildBattleState(set);
    for (auto& u : st.units) u.supply = 8;
    for (auto& u : st.units) u.stat7 = u.stat8 = u.stat9 = 100;
    st.units[1].defensesThisTurn = 3;
    REQUIRE(st.currentSide == 0);
    const auto predict = [&](std::array<bool, 2> seats, int difficulty) {
        st.aiControlled = seats;
        return predictBreakOutcome(st, 0, 1, types, weapons, terrain, trans, tiles, map, difficulty);
    };
    // The computer attacking (seat 0): the defender is not the computer's, term5 .25, ratio ~.3 -> stand.
    // Hot-seat: the non-current defender counts as the computer's, term5 .625, ratio ~.75 -> unsupported.
    CHECK(predict({true, false}, 1) == MoraleOutcome::kStandFast);
    CHECK(predict({false, false}, 1) == MoraleOutcome::kRout);
    // Computer-vs-computer: autoplay on, the non-current defender is not "the computer's" here.
    CHECK(predict({true, true}, 1) == MoraleOutcome::kStandFast);
    // Beginner ignores the seat: -0.25 either way.
    CHECK(predict({true, false}, 0) == MoraleOutcome::kStandFast);
    CHECK(predict({false, false}, 0) == MoraleOutcome::kStandFast);
}
