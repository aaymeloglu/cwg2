// Tests for rules/fire_estimate.h (Stage 6 Task 11): the panel "ammo"/FP
// number. combat_FireEstimateForOwnUnit (00465b50) / ForEnemyUnit
// (00465df0), ported off re/export/decomp's own two files this task
// (fire_estimate.h/.cpp's own citations) -- NOT the same as
// combat.cpp's `firePowerDeterministic` (a different, leaner formula that
// shares sub-term functions but not the full composition).
#include <catch2/catch_test_macros.hpp>

#include <filesystem>

#include "corpus_util.h"
#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "rules/battle_state.h"
#include "rules/combat.h"  // refreshUnitMorale
#include "rules/fire_estimate.h"
#include "rules_test_util.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::rules_test::makeSet;
using cwg2::rules_test::makeUnit;
using cwg2::test::corpusDataRoot;
using cwg2::test::CorpusRuleTables;
using cwg2::test::loadCorpusRuleTables;

namespace {

// class 1 = Infantry, class 4 = HQ, class 5 = Cavalry (combat.md's own
// corpus-verified legend, combat_test.cpp's precedent).
SpreadTable makeUnitTypes() {
    SpreadTable t;
    t.header = {"ID", "MP", "class"};
    t.rows = {{"9001", "5", "1"}, {"9002", "5", "1"}, {"9003", "5", "4"}, {"9004", "5", "5"}};
    return t;
}

// Weapon 501: melee/short-range infantry musket (Range=0, Power=50).
// Weapon 502: medium-range (Range=1, Power=50). Weapon 503: long-range
// artillery (Range=5, Power=80). Weapon 504: HQ sidearm, Range=0, Power=10
// (oracle 27's Beauregard/McDowell pattern isn't from a Range==0 special
// case though -- see the "leaders/HQ" tests below, gated on supply==0).
SpreadTable makeWeapons() {
    SpreadTable t;
    t.header = {"ID", "Range", "Power", "Indirect?"};
    t.rows = {
        {"501", "0", "50", "0"},
        {"502", "1", "50", "0"},
        {"503", "5", "80", "0"},
        {"504", "0", "10", "0"},
    };
    return t;
}

}  // namespace

// --- Hand-computed vectors -------------------------------------------------
//
// fireEstimateCore's own arithmetic (fire_estimate.cpp):
//   base = (stat9 + 210) * 0.01  // 00466190 at difficulty 0 (Stage 16 T2c)
//   weaponTerm = weaponPower * 0.01
//   elevFactor = 1.0 (no elevation grid -- combat.cpp's own term4 gap)
//   strength = organizationStrength(stat7, stat8, men)
//     [* 1/9 if weaponRange > 1]  [* 0.8 if class==5 && formation==1]
//   product = strength * elevFactor * fatigueTerm(1.0) * weaponTerm * base
//   result = round(product * 0.01), clamped [0, 99]

TEST_CASE("fireEstimateForOwnUnit: hand-computed vector, short-range infantry") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set =
        makeSet({makeUnit(1000, 0, /*hexId=*/0, 0, 9001, /*movePoints=*/5, /*men=*/100, /*origMen=*/100)},
               unitTypes, weapons);
    set.roster.units[0].weaponId = 501;  // Range=0, Power=50
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[0].stat7 = 100;
    st.units[0].stat8 = 100;
    st.units[0].stat9 = 100;

    // strength = organizationStrength(100, 100, 100) = round(f(100)*f(100)*100)
    // where f(x) = (x + (100-x)*0.25)*0.01 -> f(100) = 1.0 exactly -> strength = 100.
    // base = (100 + 210) * 0.01 = 3.10
    // weaponTerm = 50 * 0.01 = 0.50
    // product = 100 * 1.0 * 1.0 * 0.50 * 3.10 = 155.0
    // result = round(155.0 * 0.01) = round(1.55) = 2, clamped [0,99] -> 2
    CHECK(fireEstimateForOwnUnit(st, 0, unitTypes, weapons, 0) == 2);
}

TEST_CASE("fireEstimateForOwnUnit: long-range weapon applies the 1/9 strength scale-down") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set =
        makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/900, /*origMen=*/900)}, unitTypes, weapons);
    set.roster.units[0].weaponId = 503;  // Range=5 (>1), Power=80
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[0].stat7 = 100;
    st.units[0].stat8 = 100;
    st.units[0].stat9 = 100;

    // strength = organizationStrength(100,100,900) = 900, then *1/9 (Range>1) ->
    // round(900/9) = 100.
    // base = 3.10, weaponTerm = 0.80.
    // product = 100 * 0.80 * 3.10 = 248.0 -> round(2.48) = 2
    CHECK(fireEstimateForOwnUnit(st, 0, unitTypes, weapons, 0) == 2);
}

TEST_CASE("fireEstimateForOwnUnit: cavalry mounted (formation==1) scales strength by 0.8, "
         "dismounted (formation==0) does not") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set =
        makeSet({makeUnit(1000, 0, 0, 0, 9004, 5, /*men=*/500, /*origMen=*/500)}, unitTypes, weapons);
    set.roster.units[0].weaponId = 501;  // short-range, Power=50
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);

    BattleState dismounted = buildBattleState(set);
    dismounted.units[0].supply = 8;
    dismounted.units[0].stat7 = 100;
    dismounted.units[0].stat8 = 100;
    dismounted.units[0].stat9 = 100;
    dismounted.units[0].formation = 0;
    // strength = organizationStrength(100,100,500) = 500 (no scale, dismounted).
    // base = 3.10, weaponTerm = 0.50. product = 500*0.5*3.10 = 775.0 -> round(7.75) = 8
    CHECK(fireEstimateForOwnUnit(dismounted, 0, unitTypes, weapons, 0) == 8);

    BattleState mounted = dismounted;
    mounted.units[0].formation = 1;
    // strength = round(500 * 0.8) = 400. product = 400*0.5*3.10 = 620.0 -> round(6.20) = 6
    CHECK(fireEstimateForOwnUnit(mounted, 0, unitTypes, weapons, 0) == 6);
    // Mounted reads LOWER than dismounted -- the SAME direction firePowerCore's
    // own cavalry-mounted scale-down already establishes for live combat
    // (combat.cpp, _DAT_004ea348=0.8).
}

TEST_CASE("fireEstimateForOwnUnit: supply==0 gates the whole formula to 0 (a real, separate path "
         "to 0, distinct from the low-weapon-power path below)") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set =
        makeSet({makeUnit(1000, 0, 0, 0, 9003, 5, /*men=*/50, /*origMen=*/50)}, unitTypes, weapons);
    set.roster.units[0].weaponId = 504;  // HQ sidearm
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 0;  // an out-of-supply unit, of any class
    st.units[0].stat7 = 100;
    st.units[0].stat8 = 100;
    st.units[0].stat9 = 100;

    // The gate fires regardless of stat7/stat8/men -- a real code path
    // (fire_estimate.h's own citation, the +0x9c==0 first check both
    // wrappers make), NOT a class==4 special case. It is NOT, however, why
    // the REAL BULL1 corpus's Beauregard/HQ (id 1003, oracle FP 0) reads
    // 0 -- his own supply is 6, nonzero; his zero comes from a low weapon
    // Power value instead (see the corpus test below, which probes the
    // real numbers). Both paths to 0 are real; this test exercises the
    // supply gate specifically since the corpus doesn't happen to.
    CHECK(fireEstimateForOwnUnit(st, 0, unitTypes, weapons, 0) == 0);
}

TEST_CASE("fireEstimateForOwnUnit: clamps to [0, 99]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set =
        makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/100000, /*origMen=*/100000)}, unitTypes, weapons);
    set.roster.units[0].weaponId = 501;  // Power=50
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[0].stat7 = 100;
    st.units[0].stat8 = 100;
    st.units[0].stat9 = 100;

    // strength = organizationStrength(100,100,100000) = 100000 (f(100)=1.0
    // exactly, no scale-down for a short-range weapon). product =
    // 100000*1.0*1.0*0.50*3.10 = 155000 -> round(1550.0) = 1550, well past
    // 99 -- the clamp must fire.
    CHECK(fireEstimateForOwnUnit(st, 0, unitTypes, weapons, 0) == 99);
}

// --- Enemy variant: the DAT_005e1730==-1 reference gate --------------------

TEST_CASE("fireEstimateForEnemyUnit: no reference (referenceIdx<0) reads 0") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set =
        makeSet({makeUnit(1000, 1, 0, 0, 9001, 5, /*men=*/500, /*origMen=*/500)}, unitTypes, weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[0].stat7 = 100;
    st.units[0].stat8 = 100;
    st.units[0].stat9 = 100;

    CHECK(fireEstimateForEnemyUnit(st, 0, /*referenceIdx=*/-1, unitTypes, weapons, 0) == 0);
}

TEST_CASE("fireEstimateForEnemyUnit: with a valid reference, matches fireEstimateForOwnUnit's own "
         "arithmetic (both variants share the SAME core; Enemy's own fatigueTerm defaults to the "
         "same 1.0 no-discount reading firePowerCore's term5 already carries)") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet({makeUnit(1000, 1, 0, 0, 9001, 5, /*men=*/500, /*origMen=*/500),
                               makeUnit(2000, 0, 1, 0, 9001, 5, 500, 500)},
                              unitTypes, weapons);
    set.roster.units[0].weaponId = 501;
    set.roster.units[1].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[0].stat7 = 100;
    st.units[0].stat8 = 100;
    st.units[0].stat9 = 100;
    st.units[1].supply = 8;

    CHECK(fireEstimateForEnemyUnit(st, 0, /*referenceIdx=*/1, unitTypes, weapons, 0) ==
         fireEstimateForOwnUnit(st, 0, unitTypes, weapons, 0));
}

// --- Calibration: gameplay.md Sec.8's observed rows ------------------------

TEST_CASE("fireEstimateForOwnUnit: enemy distance/adjacency does not move the estimate "
         "(gameplay.md Sec.8's own 'distance irrelevant' observation)") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, 500, 500),
                               makeUnit(2000, 1, 50, 0, 9001, 5, 500, 500)},
                              unitTypes, weapons);
    set.roster.units[0].weaponId = 501;
    set.roster.units[1].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState nearby = buildBattleState(set);
    nearby.units[0].supply = 8;
    nearby.units[0].stat7 = 100;
    nearby.units[0].stat8 = 100;
    nearby.units[0].stat9 = 100;
    const int near = fireEstimateForOwnUnit(nearby, 0, unitTypes, weapons, 0);

    BattleState farAway = nearby;
    farAway.units[0].hexId = 9900;  // relocate, no adjacency to unit 1
    CHECK(fireEstimateForOwnUnit(farAway, 0, unitTypes, weapons, 0) == near);
    // Explained cleanly by this port's own elevFactor default (1.0
    // regardless of hex distance -- fire_estimate.cpp's own citation): no
    // per-hex elevation grid exists, so distance never enters the formula
    // at all in this port, matching the observation for the reason
    // combat.md's own reconciliation already gives (own-hex terrain, not
    // distance, is what the real elevation factor reads -- and this port's
    // simplification collapses to the SAME no-op regardless).
}

TEST_CASE("fireEstimateForOwnUnit: NOT reconciled -- dug-in and non-cavalry formation have no "
         "effect in this port (gameplay.md Sec.8's own observations, flagged not force-fit)") {
    // Both wrappers' own callgraph (re/export/callgraph.txt) excludes
    // FUN_00466220 (the cover/dug-in term) entirely -- confirmed absent, not
    // merely unread. This test documents the port's own honest behavior
    // (dug-in and infantry-class formation toggles do NOT move the
    // estimate) as a REGRESSION GATE, not a claim of oracle fidelity --
    // fire_estimate.cpp's own header comment sends this to combat.md's Task
    // 15 fidelity backlog for reconciliation (the calibration session's own
    // unit may have been cavalry, where this port DOES show a formation
    // effect -- see the mounted/dismounted test above).
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, 500, 500)}, unitTypes, weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[0].stat7 = 100;
    st.units[0].stat8 = 100;
    st.units[0].stat9 = 100;
    const int baseline = fireEstimateForOwnUnit(st, 0, unitTypes, weapons, 0);

    BattleState dugIn = st;
    dugIn.units[0].dugIn = true;
    CHECK(fireEstimateForOwnUnit(dugIn, 0, unitTypes, weapons, 0) == baseline);

    BattleState formationToggled = st;
    formationToggled.units[0].formation = 1;  // infantry, class 1 -- not the cavalry gate
    CHECK(fireEstimateForOwnUnit(formationToggled, 0, unitTypes, weapons, 0) == baseline);
}

TEST_CASE("fireEstimateForOwnUnit: attacking (a men drop from casualties) lowers the estimate "
         "(gameplay.md Sec.8's own 'attacking decreased FP' observation)") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/500, /*origMen=*/500)}, unitTypes, weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[0].stat7 = 100;
    st.units[0].stat8 = 100;
    st.units[0].stat9 = 100;
    const int before = fireEstimateForOwnUnit(st, 0, unitTypes, weapons, 0);

    st.units[0].men = 300;  // simulate return-fire casualties; origMen stays 500
    const int after = fireEstimateForOwnUnit(st, 0, unitTypes, weapons, 0);
    CHECK(after < before);
    // Only true because this task deliberately reads `men` (current), not
    // `origMen`, for the fire estimate's own organizationStrength call --
    // fire_estimate.cpp's own citation on that choice.
}

// --- Corpus: BULL1's own real turn-1 units, against battlefield.md's own
// live-oracle "ammo" reframe table (Archer 18, Porter 40, Evans 6,
// Pendleton 4, Beauregard/Potomac Army 0, McDowell 0) ------------------------

TEST_CASE("corpus: BULL1 turn-1 fire estimates against the live-oracle 'ammo' table "
         "(battlefield.md's 'The ammo HUD number' section)",
         "[corpus]") {
    const fs::path root = corpusDataRoot() / "CWG2DATA";
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    const GameDataPaths paths{root};
    const ScenarioSet set = loadScenarioSet(paths, paths.scenarioDir() / "BULL1.NSC");
    BattleState st = buildBattleState(set);
    const SpreadTable unitTypes = loadSpreadTable(paths.spreadDir() / "UNITTYPE.TXT");
    const SpreadTable weapons = loadSpreadTable(paths.spreadDir() / "WEAPON.TXT");

    auto findIdx = [&](int id) -> int {
        for (size_t i = 0; i < st.units.size(); ++i)
            if (set.roster.units[size_t(st.units[i].rosterIndex)].id == id) return int(i);
        return -1;
    };

    // Beauregard/Potomac Army (1003, HQ): oracle FP 0. Probed this task
    // (a scratch print, not committed): supply=6 (NONZERO -- the +0x9c
    // gate does NOT fire here), weapon Power=12, Range=0. strength=31
    // (matches displayedStrength(1003)==31, battle_hud_test.cpp's own
    // corpus pin). product = 31*1.0*1.0*0.12*3.00 = ~11.16 (stat9 90) ->
    // round(0.1116) = 0 -- the zero is the LOW WEAPON POWER (a leader's
    // sidearm, not a real musket) driving the product under the *0.01
    // scale's rounding threshold, NOT the supply gate. The gate is real and
    // separately tested above (a synthetic HQ with supply==0) -- this
    // corpus unit simply doesn't happen to exercise it, a distinction worth
    // recording since the OLD framing ("leaders/HQ always 0 because
    // supply==0") doesn't hold for this specific unit.
    const int hqIdx = findIdx(1003);
    REQUIRE(hqIdx >= 0);
    CHECK(fireEstimateForOwnUnit(st, hqIdx, unitTypes, weapons, 0) == 0);

    // Evans' Brigade (1006): oracle FP 6 -- this port's own value matches
    // EXACTLY (strength=round(f(80)*f(78)*1100), weapon Power=26, Range=0).
    const int evansIdx = findIdx(1006);
    REQUIRE(evansIdx >= 0);
    CHECK(fireEstimateForOwnUnit(st, evansIdx, unitTypes, weapons, 0) == 6);

    // Porter's Brigade (2009): oracle FP 40 (strength = round(f(77)*f(81)*3700), weapon Power=54,
    // Range=0). Since Stage 16 T2c term1 is 00466190's (stat9 + 210) * 0.01 (4661ae), not
    // stat8's, which gave an unexplained 41. With the loaded stat9 (.UDT col 9 = 90) the port
    // reads 43; with stat9 refreshed by 00467860 (refreshUnitMorale: 74) it reads 40, the
    // oracle's value -- the panel's stat9 had been refreshed by one of 00467860's callers
    // (a move refreshes it, oracle-fit F1) before the reading. Evans (stat9 90 -> 71) and the
    // HQ keep 6 and 0 either way.
    const int porterIdx = findIdx(2009);
    REQUIRE(porterIdx >= 0);
    CHECK(fireEstimateForOwnUnit(st, porterIdx, unitTypes, weapons, 0) == 43);
    const CorpusRuleTables t = loadCorpusRuleTables(paths);
    for (const int idx : {hqIdx, evansIdx, porterIdx})
        refreshUnitMorale(st, idx, t.unitTypes, t.weapons, t.terrFx, t.transFx, t.tileInfo, set.map);
    CHECK(st.units[size_t(porterIdx)].stat9 == 74);
    CHECK(fireEstimateForOwnUnit(st, porterIdx, unitTypes, weapons, 0) == 40);
    CHECK(fireEstimateForOwnUnit(st, evansIdx, unitTypes, weapons, 0) == 6);
    CHECK(fireEstimateForOwnUnit(st, hqIdx, unitTypes, weapons, 0) == 0);
}

// --- unitFireEstimate / hexFireEstimate (Stage 11 Task 6, orders.md "AI
// verdict") ---------------------------------------------------------------
//
// unitFireEstimate's own arithmetic (fire_estimate.cpp):
//   if supply==0: return 0
//   base = (stat9+210)*0.01  // 00466190 at difficulty 0 (Stage 16 T2c)
//   weaponTerm = Range<=1 ? Power*0.01 : Power (RAW, unscaled)
//   strength = organizationStrength(stat7, stat8, men)
//     [round(*1/9) if weaponRange>1]  [round(*0.8) if class==5 && formation==1]
//   result = round(strength * weaponTerm * base), cap 9999 (no floor)
//
// makeUnitTypes()/makeWeapons() (this file's own, above): 9001/9002 class 1
// (Infantry), 9004 class 5 (Cavalry); weapon 501 Range=0 Power=50, 503
// Range=5 Power=80.

TEST_CASE("[RE 00465a20] unitFireEstimate: supply==0 gates to 0") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set =
        makeSet({makeUnit(1000, 0, /*hexId=*/0, 0, 9001, /*movePoints=*/5, /*men=*/100, /*origMen=*/100)},
               unitTypes, weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 0;
    st.units[0].stat7 = 100;
    st.units[0].stat8 = 100;
    st.units[0].stat9 = 100;
    CHECK(unitFireEstimate(st, 0, unitTypes, weapons, 0) == 0);
}

TEST_CASE("[RE 00465a20/FUN_00466350] unitFireEstimate: Range>1 scales strength by 1/9 and reads "
         "the weapon's flat Power column RAW/unscaled") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set =
        makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/90, /*origMen=*/90)}, unitTypes, weapons);
    set.roster.units[0].weaponId = 503;  // Range=5, Power=80
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[0].stat7 = 100;
    st.units[0].stat8 = 100;
    st.units[0].stat9 = 100;

    // strength = organizationStrength(100,100,90) = 90 (f(100)=1.0 exactly)
    //   -> applyMountedLongRangeScale: Range>1 -> round(90/9) = 10
    // weaponTerm = rangedWeaponPowerTerm(unit, weapons, distance=6>Range) = 80 (RAW, no *0.01 --
    //   the traced FUN_00466350 5th-argument reduction, fire_estimate.cpp's own citation)
    // base = (100+210)*0.01 = 3.10
    // result = round(10 * 80 * 3.10) = round(2480.0) = 2480
    CHECK(unitFireEstimate(st, 0, unitTypes, weapons, 0) == 2480);
}

TEST_CASE("[RE 00465a20] unitFireEstimate: mounted cavalry (class 5, formation 1) scales strength "
         "by 0.8") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set =
        makeSet({makeUnit(1000, 0, 0, 0, 9004, 5, /*men=*/100, /*origMen=*/100)}, unitTypes, weapons);
    set.roster.units[0].weaponId = 501;  // Range=0, Power=50
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[0].stat7 = 100;
    st.units[0].stat8 = 100;
    st.units[0].stat9 = 100;
    st.units[0].formation = 1;

    // strength = organizationStrength(100,100,100) = 100 -> class==5 && formation==1 -> round(100*0.8) = 80
    // weaponTerm = 50 * 0.01 = 0.5 (Range<=1)
    // base = 3.10
    // result = round(80 * 0.5 * 3.10) = round(124.0) = 124
    CHECK(unitFireEstimate(st, 0, unitTypes, weapons, 0) == 124);
}

TEST_CASE("[RE 00465a20] unitFireEstimate: caps at 9999, no floor") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set =
        makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/100000, /*origMen=*/100000)}, unitTypes, weapons);
    set.roster.units[0].weaponId = 501;  // Range=0, Power=50
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[0].stat7 = 100;
    st.units[0].stat8 = 100;
    st.units[0].stat9 = 100;

    // strength = organizationStrength(100,100,100000) = 100000; weaponTerm = 0.5; base = 3.10
    // product = 100000 * 0.5 * 3.10 = 155000 -> capped at 9999
    CHECK(unitFireEstimate(st, 0, unitTypes, weapons, 0) == 9999);
}

TEST_CASE("[RE 00465370] hexFireEstimate sums unitFireEstimate over every occupant of the hex") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set =
        makeSet({makeUnit(1000, 0, /*hexId=*/303, 0, 9001, 5, /*men=*/100, /*origMen=*/100),
                makeUnit(1001, 0, /*hexId=*/303, 0, 9001, 5, /*men=*/50, /*origMen=*/50)},
               unitTypes, weapons);
    set.roster.units[0].weaponId = 501;
    set.roster.units[1].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    for (BattleUnit& u : st.units) {
        u.supply = 8;
        u.stat7 = 100;
        u.stat8 = 100;
        u.stat9 = 100;
    }

    // unit0: strength=100, weaponTerm=0.5, base=3.10 -> round(155.0) = 155
    // unit1: strength=organizationStrength(100,100,50)=50 -> round(77.5) = 78 (round-half-away)
    REQUIRE(unitFireEstimate(st, 0, unitTypes, weapons, 0) == 155);
    REQUIRE(unitFireEstimate(st, 1, unitTypes, weapons, 0) == 78);
    CHECK(hexFireEstimate(st, 0, unitTypes, weapons, 0) == 233);
    CHECK(hexFireEstimate(st, 1, unitTypes, weapons, 0) == 233);  // same hex, same sum regardless of which occupant is passed
}
