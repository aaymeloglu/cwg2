// Tests for rules/combat.h (Stage 6 Task 10, Commit B): the LIVE combat
// formula family (combat.md "Live combat formula family", Task 9b) --
//
// Split from the original combat_test.cpp (Stage 8 Task 1, ledger 19) by
// topic -- hexDistance/canAttackHex/checkAttackMpCost/attackEligibilityFrom's
// own pre-fire gating plus resolveAttack's orchestration and presentation
// dispatch.
#include <catch2/catch_test_macros.hpp>

#include "combat_test_util.h"
#include "rules/battle_state.h"
#include "rules/combat.h"
#include "rules/movement.h"  // hexNeighbors -- the hexDistance/hexNeighbors consistency [INV] below
#include "rules/orders.h"  // prepareAttackFormation -- Wave 5 Task T's own attack-cost tests drive it directly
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
// Wave 5 Task D: hexDistance's own permanent invariant/regression coverage.
// The prior "diamond" formula (`max(|dc|, |dr| + |dc|/2)`) silently read 1
// hex LESS than the true axial/cube distance on ~33% of anti-diagonal
// deltas -- a class of bug a plain hand-picked example test can't reliably
// catch (it only fails on the specific deltas where the two formulas
// diverge). These three tests are the mutation guard that class of bug
// lacked: an exhaustive neighbor-consistency sweep (not sampled), symmetry/
// triangle-inequality spot checks, and the investigator's own worked
// example table.
// ---------------------------------------------------------------------------

TEST_CASE("hexDistance [INV]: hexDistance(a,b)==1 exactly when b is a REAL hexNeighbors(a) member, "
          "over every hex pair in a bounded region spanning both column parities -- the mutation "
          "guard the old \"diamond\" formula lacked [RE FUN_00434080/00434190/00434150, Wave 5 Task D]") {
    constexpr int kCols = 10, kRows = 10;  // both parities, several rings, still fast (10,000 pairs)
    for (int col = 0; col < kCols; ++col) {
        for (int row = 0; row < kRows; ++row) {
            const int fromHex = col * 100 + row;
            const auto neighbors = hexNeighbors(col, row);
            for (int nc = 0; nc < kCols; ++nc) {
                for (int nr = 0; nr < kRows; ++nr) {
                    const int toHex = nc * 100 + nr;
                    if (toHex == fromHex) {
                        CHECK(hexDistance(fromHex, toHex) == 0);
                        continue;
                    }
                    const bool isRealNeighbor =
                        std::find(neighbors.begin(), neighbors.end(), std::pair{nc, nr}) != neighbors.end();
                    const int d = hexDistance(fromHex, toHex);
                    if (isRealNeighbor) {
                        CHECK(d == 1);  // every real neighbor reads adjacency
                    } else {
                        CHECK(d != 1);  // no false adjacency (the class of bug this fix closes) either
                    }
                }
            }
        }
    }
}

TEST_CASE("hexDistance [INV]: symmetric, and satisfies the triangle inequality, over a handful of "
          "non-trivial triples spanning both column parities [Wave 5 Task D]") {
    const std::vector<std::array<int, 3>> triples = {
        {101, 302, 506}, {0, 205, 410}, {707, 103, 900}, {55, 63, 78}, {63 * 100 + 36, 70 * 100 + 40, 0}};
    for (const auto& t : triples) {
        const int a = t[0], b = t[1], c = t[2];
        CAPTURE(a, b, c);
        CHECK(hexDistance(a, b) == hexDistance(b, a));
        CHECK(hexDistance(b, c) == hexDistance(c, b));
        CHECK(hexDistance(a, c) == hexDistance(c, a));
        CHECK(hexDistance(a, c) <= hexDistance(a, b) + hexDistance(b, c));
    }
}

TEST_CASE("hexDistance [RE FUN_00434080/00434190/00434150]: from (63,36), eight real-board targets "
          "are all TRUE distance 8, NOT the old formula's 7 -- the investigator's own worked example "
          "[Wave 5 Task D]") {
    const int from = 63 * 100 + 36;
    const std::vector<int> targets = {56 * 100 + 40, 58 * 100 + 41, 60 * 100 + 42, 62 * 100 + 43,
                                      64 * 100 + 43, 66 * 100 + 42, 68 * 100 + 41, 70 * 100 + 40};
    for (const int to : targets) {
        CAPTURE(to);
        CHECK(hexDistance(from, to) == 8);
        // Mutation tooth, made explicit: the OLD "diamond" formula
        // (`max(|dc|, |dr| + |dc|/2)`) reads 7 on every one of these eight
        // pairs -- never 8. Restoring it would flip every CHECK above.
        const int dc = std::abs(to / 100 - from / 100);
        const int dr = std::abs(to % 100 - from % 100);
        CHECK(std::max(dc, dr + dc / 2) == 7);
    }
}

TEST_CASE("withinWeaponReach: Range<=1 (melee AND short/medium) is exact adjacency; Range>1 "
          "(long-range/artillery) is a hex-distance <= Range bound, no slack -- and Range<=1 holds "
          "from a HYPOTHETICAL from-hex (Stage 6 pass 4 move-and-attack) [RE combat_DrlCanWeAttack "
          "00491260 / FUN_00490430, Stage 7 Task 9 Wave 2 fix]") {
    // Hex ids are col*100+row. 505 (col5,row5) and 506 (col5,row6) are
    // neighbours on the odd-q grid; 507 (col5,row7) is 2 hexes away.
    // Melee (Range 0): only exact neighbours are in reach.
    CHECK(withinWeaponReach(505, 506, /*weaponRange=*/0));       // adjacent
    CHECK_FALSE(withinWeaponReach(505, 507, /*weaponRange=*/0));  // 2 hexes -- out of melee reach
    // The move-and-attack case: a melee unit that can't reach 507 from 505 CAN
    // reach it from a hypothetical hex 506 adjacent to it (this is exactly what
    // the shading overlay probes over moveRange_).
    CHECK(withinWeaponReach(506, 507, /*weaponRange=*/0));
    // Range==1 ("medium", e.g. a Specialist's Sharpshooter -- WEAPON.TXT
    // corpus-verified Range=1) is ALSO exact adjacency, not a 2-hex standoff:
    // combat_DrlCanWeAttack's own state_ComputeMovePath walk always ends
    // adjacent to the target regardless of Range<=1's exact value (owner bug
    // #3's own fix).
    CHECK(withinWeaponReach(505, 506, /*weaponRange=*/1));        // adjacent -- in reach
    CHECK_FALSE(withinWeaponReach(505, 507, /*weaponRange=*/1));  // 2 hexes -- out of reach even at Range=1
    // Range>1 (true long-range/artillery, FUN_00490430's own path): the
    // bound is hex-distance <= Range, no "+1" slack (00490430:58's own
    // `distance<=Range` legality gate).
    CHECK(withinWeaponReach(505, 510, /*weaponRange=*/5));        // distance 5 == Range, in reach
    CHECK_FALSE(withinWeaponReach(505, 511, /*weaponRange=*/5));  // distance 6 > Range, out of reach
}

TEST_CASE("canAttackHex: adjacent enemy is legal for a melee (Range=0) unit") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, /*hexId=*/0, 0, 9001), makeUnit(2000, 1, /*hexId=*/1, 0, 9002)}, unitTypes, weapons);
    set.roster.units[0].weaponId = 501;  // melee
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;  // rules_test::makeUnit doesn't author a raw supply field -- defaults to 0
    const ScenarioMap map = makeUniformMap(3, 3);

    const OrderResult r = canAttackHex(st, 0, /*targetHexId=*/1, unitTypes, weapons, map);
    CHECK(r.ok);
}

TEST_CASE("canAttackHex: rejects attacking own side") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9001), makeUnit(1001, 0, 1, 0, 9002)}, unitTypes, weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    const ScenarioMap map = makeUniformMap(3, 3);

    CHECK_FALSE(canAttackHex(st, 0, 1, unitTypes, weapons, map).ok);
}

TEST_CASE("canAttackHex: rejects a hex outside a melee unit's adjacency") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9001), makeUnit(2000, 1, /*hexId=*/202, 0, 9002)}, unitTypes, weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    const ScenarioMap map = makeUniformMap(5, 5);

    const OrderResult r = canAttackHex(st, 0, 202, unitTypes, weapons, map);
    CHECK_FALSE(r.ok);
    CHECK_FALSE(r.reason.empty());
}

TEST_CASE("canAttackHex: a Range==1 (short/medium, e.g. a Specialist's Sharpshooter) attacker "
          "CANNOT fire from 2 hexes away -- owner bug #3, Range==1 is not a standoff distance "
          "[RE combat_DrlCanWeAttack 00491260, Stage 7 Task 9 Wave 2]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    // Hex ids are col*100+row: 505 and 507 are 2 hexes apart on this grid
    // (the SAME pair withinWeaponReach's own test uses).
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, /*hexId=*/505, 0, 9001), makeUnit(2000, 1, /*hexId=*/507, 0, 9002)}, unitTypes, weapons);
    set.roster.units[0].weaponId = 502;  // Range=1 ("medium"/short, per makeWeapons())
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    const ScenarioMap map = makeUniformMap(8, 8);

    const OrderResult r = canAttackHex(st, 0, 507, unitTypes, weapons, map);
    CHECK_FALSE(r.ok);
}

TEST_CASE("canAttackHex: a Range>1 (long-range/artillery) attacker is legal at EXACTLY its Range "
          "distance and illegal one hex beyond -- no '+1' slack, owner bug #6 "
          "[RE FUN_00490430:58 'distance<=Range', Stage 7 Task 9 Wave 2]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, /*hexId=*/505, 0, 9001), makeUnit(2000, 1, /*hexId=*/510, 0, 9002),
         makeUnit(2001, 1, /*hexId=*/511, 0, 9002)},
        unitTypes, weapons);
    set.roster.units[0].weaponId = 505;  // Range=5, artillery (per makeWeapons())
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    const ScenarioMap map = makeUniformMap(8, 12);

    CHECK(canAttackHex(st, 0, 510, unitTypes, weapons, map).ok);        // distance 5 == Range -- legal
    CHECK_FALSE(canAttackHex(st, 0, 511, unitTypes, weapons, map).ok);  // distance 6 > Range -- illegal
}

TEST_CASE("canAttackHex: rejects an out-of-supply attacker") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9001), makeUnit(2000, 1, 1, 0, 9002)}, unitTypes, weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 0;
    const ScenarioMap map = makeUniformMap(3, 3);

    CHECK_FALSE(canAttackHex(st, 0, 1, unitTypes, weapons, map).ok);
}

TEST_CASE("canAttackHex: rejects a unit that has already fired") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9001), makeUnit(2000, 1, 1, 0, 9002)}, unitTypes, weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[0].fired = true;
    const ScenarioMap map = makeUniformMap(3, 3);

    CHECK_FALSE(canAttackHex(st, 0, 1, unitTypes, weapons, map).ok);
}

// ---------------------------------------------------------------------------
// Wave 5 Task U: the unlimber gate. [RE FUN_00490430:50-54, own raw-disasm
// verification this pass -- the ranged-attack branch of
// input_HandleAttackClick, entered only when weapon Range>=2 (the function's
// own entry assert, `if (iVar2 < 2) AssertFail(...)`)]: `if (unit.formation
// ==0 && unitType["Form Change"]!=0) reject code 0xa`, checked BEFORE the
// range/reach gate. Uses combat_test_util.h's formChangeUnitTypes() (a
// separate table from makeUnitTypes(), which has no "Form Change" column:
// adding one there would ACTIVATE prepareAttackFormation's auto-reform for
// every melee test that uses it).

TEST_CASE("canAttackHex: rejects a LIMBERED (formation 0) artillery ranged attack when its own "
          "UNITTYPE \"Form Change\" column is nonzero -- the unlimber gate [RE FUN_00490430:50-54, "
          "Wave 5 Task U]") {
    const SpreadTable unitTypes = formChangeUnitTypes();
    const SpreadTable weapons = makeWeapons();  // 505: Range 5
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, /*hex*/505, 0, /*unitTypeId=*/9007, 5, /*men=*/100, /*origMen=*/100),  // artillery
         makeUnit(2000, 1, /*hex*/510, 0, /*unitTypeId=*/9002, 5, /*men=*/100, /*origMen=*/100)},  // defender
        unitTypes, weapons);
    set.roster.units[0].weaponId = 505;  // Range 5 -- the ranged/artillery branch
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[0].formation = 0;  // limbered
    const ScenarioMap map = makeUniformMap(8, 12);

    const OrderResult r = canAttackHex(st, /*attackerIdx=*/0, /*targetHexId=*/510, unitTypes, weapons, map);
    CHECK_FALSE(r.ok);
    CHECK(r.refusal == AttackRefusal::kLimbered);  // code 10: silent (00490330 bare ret)
}

TEST_CASE("canAttackHex: a DEPLOYED (formation 1) artillery is NOT blocked by the unlimber gate -- "
          "the gate only fires while limbered [Wave 5 Task U]") {
    const SpreadTable unitTypes = formChangeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, /*hex*/505, 0, /*unitTypeId=*/9007, 5, /*men=*/100, /*origMen=*/100),
         makeUnit(2000, 1, /*hex*/510, 0, /*unitTypeId=*/9002, 5, /*men=*/100, /*origMen=*/100)},
        unitTypes, weapons);
    set.roster.units[0].weaponId = 505;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[0].formation = 1;  // deployed
    const ScenarioMap map = makeUniformMap(8, 12);

    CHECK(canAttackHex(st, /*attackerIdx=*/0, /*targetHexId=*/510, unitTypes, weapons, map).ok);
}

TEST_CASE("canAttackHex: Heavy Artillery (class 9, \"Form Change\"==0) is EXEMPT from the unlimber "
          "gate and can attack while LIMBERED -- the exemption is data-driven off UNITTYPE.TXT's own "
          "column, not a hand-rolled class check [Wave 5 Task U]") {
    const SpreadTable unitTypes = formChangeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, /*hex*/505, 0, /*unitTypeId=*/9009, 5, /*men=*/100, /*origMen=*/100),  // Heavy Arty
         makeUnit(2000, 1, /*hex*/510, 0, /*unitTypeId=*/9002, 5, /*men=*/100, /*origMen=*/100)},
        unitTypes, weapons);
    set.roster.units[0].weaponId = 505;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[0].formation = 0;  // limbered -- would reject an ORDINARY artillery unit
    const ScenarioMap map = makeUniformMap(8, 12);

    // Mutation tooth: dropping the `unitCanChangeFormation` check (treating
    // EVERY Range>1 attacker as gated purely on formation==0) would reject
    // this attack too -- this assertion pair is what catches that.
    CHECK(canAttackHex(st, /*attackerIdx=*/0, /*targetHexId=*/510, unitTypes, weapons, map).ok);
}

TEST_CASE("resolveAttack: the unlimber gate's own rejection propagates AttackResult::refusal == kLimbered "
          "end to end, and leaves state untouched [Wave 5 Task U]") {
    const SpreadTable unitTypes = formChangeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, /*hex*/505, 0, /*unitTypeId=*/9007, 5, /*men=*/100, /*origMen=*/100),
         makeUnit(2000, 1, /*hex*/510, 0, /*unitTypeId=*/9002, 5, /*men=*/100, /*origMen=*/100)},
        unitTypes, weapons);
    set.roster.units[0].weaponId = 505;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[0].formation = 0;
    const ScenarioMap map = makeUniformMap(8, 12);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    FixedRng rng(0);
    const AttackResult r = resolveAttack(st, /*attackerIdx=*/0, /*targetHexId=*/510, unitTypes, weapons, terrFx,
                                         transFx, tileInfo, map, rng, nullptr);
    CHECK_FALSE(r.ok);
    CHECK(r.refusal == AttackRefusal::kLimbered);
    CHECK(st.units[0].supply == 8);  // untouched -- canAttackHex's own "rejection leaves state
                                       // untouched" contract (combat_eligibility.h's citation)
    CHECK_FALSE(st.units[0].fired);
    CHECK(st.units[1].men == 100);
}

// ---------------------------------------------------------------------------
// Wave 5 Task T: the Attack MP cost gate (checkAttackMpCost), completely
// unported before this task. TERRFX.TXT's "Attack" column (own real-corpus
// values, byte-copied from iso/CWG2DATA/SPREAD/TERRFX.TXT, SAME source
// terrfx_test.cpp's own kAttackCol fixture uses): class 1 (Infantry), both
// formations, ids 1 (Grass), 2 (Swamp), 4 (Trees), 9 (City), 13 (River).
// A uniform map (every hex the SAME terrain) puts the attacker and target on
// the SAME terrain, so ONE TerrFx table serves both the attacker's own
// reform cost (Form, read at the attacker's own hex) and the target's own
// attack cost (Attack, read at the TARGET hex) -- this task's own worked
// numbers (Swamp Form0=5+Attack1=13=18, City Form0=5+Attack1=10=15, Grass
// Form0=3+Attack1=7=10, Trees Form0=1+Attack1=3=4) all assume this shared-
// terrain setup [RE FUN_00491760, FUN_00490430:55-57].
// ---------------------------------------------------------------------------
namespace {
SpreadTable makeAttackCostUnitTypes() {
    SpreadTable t;
    t.header = {"ID", "MP", "class", "Stack", "Form Change"};
    t.rows = {{"9001", "18", "1", "1", "1"}};  // Infantry, can reform
    return t;
}

SpreadTable makeAttackCostWeapons() {
    SpreadTable t;
    t.header = {"ID", "Range", "Power", "Full Supply", "Supply Cost"};
    t.rows = {{"501", "0", "50", "8", "5"}, {"505", "5", "50", "8", "5"}};  // 501 melee, 505 ranged
    return t;
}

TileInfoTable makeAttackCostTileInfo() {
    static const std::string kTsv =
        "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
        "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
        "1\t1\tGrass\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n"
        "2\t2\tSwamp\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n"
        "3\t4\tTrees\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n"
        "4\t8\tCity\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n"
        "5\t16\tRiver\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";
    return parseTileInfo(reinterpret_cast<const uint8_t*>(kTsv.data()), kTsv.size(), "TILEINFO.TXT");
}

TransFxTable makeAttackCostTransFx() {
    static const std::string kTsv =
        "TerrFX ID\tIndex\tGraphic id\tLOS Block?\tName\t\tComment\r\n"
        "1\t1\t0\t0\tGrass\t\t\r\n"
        "2\t2\t0\t0\tSwamp\t\t\r\n"
        "4\t4\t0\t0\tTrees\t\t\r\n"
        "8\t9\t0\t0\tCity\t\t\r\n"
        "16\t13\t0\t0\tRiver\t\t\r\n";
    return parseTransFx(reinterpret_cast<const uint8_t*>(kTsv.data()), kTsv.size(), "TRANSFX.TXT");
}

// Byte-for-byte real TERRFX.TXT rows, class 1, both formations -- the SAME
// corpus source as terrfx_test.cpp's own kAttackCol fixture.
TerrFxTable makeAttackCostTerrFx() {
    static const std::string kTsv =
        " ID\tName\tClass\tFormation\tDescription\tContig?\tMove\tForm\tAttack\tFlee\tDig In?\tRest\t"
        "Prepared\tNatural\tO-Move \tH-Move\tMorale\tO-Form\tH-Form\tO-digin\tH-digin\tO-Rest\tH-Rest\t"
        "O-Attack\tH-Attack\tO-Defend\tH-Defend\tName\tDescription\r\n"
        "1\tGrass\t1\t0\t\"Infantry, Column\"\t0\t3\t3\t0\t3\t0\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\t\"Infantry, Column\"\r\n"
        "1\tGrass\t1\t1\t\"Infantry, Line\"\t0\t4\t4\t7\t3\t1\t1\t2\t0\t2\t1\t0\t2\t0\t-5\t-5\t-7\t-7\t1\t2\t4\t7\tGrass\t\"Infantry, Line\"\r\n"
        "2\tSwamp\t1\t0\t\"Infantry, Column\"\t0\t5\t5\t0\t4\t0\t1\t0\t-3\t3\t4\t-3\t4\t2\t0\t0\t-6\t-6\t0\t0\t8\t15\tSwamp\t\"Infantry, Column\"\r\n"
        "2\tSwamp\t1\t1\t\"Infantry, Line\"\t0\t7\t6\t13\t4\t0\t1\t0\t-2\t4\t5\t-2\t3\t1\t0\t0\t-5\t-5\t1\t3\t4\t8\tSwamp\t\"Infantry, Line\"\r\n"
        "4\tTrees\t1\t0\t\"Infantry, Column\"\t0\t3\t1\t0\t2\t0\t1\t0\t2\t1\t1\t0\t1\t0\t0\t0\t0\t0\t0\t0\t0\t-2\tTrees\t\"Infantry, Column\"\r\n"
        "4\tTrees\t1\t1\t\"Infantry, Line\"\t0\t4\t1\t3\t2\t1\t1\t3\t2\t1\t1\t0\t1\t0\t0\t0\t0\t0\t0\t1\t0\t-2\tTrees\t\"Infantry, Line\"\r\n"
        "9\tCity\t1\t0\t\"Infantry, Column\"\t2\t3\t5\t0\t3\t0\t1\t0\t2\t1\t0\t0\t4\t1\t0\t0\t-10\t-10\t0\t0\t9\t16\tCity\t\"Infantry, Column\"\r\n"
        "9\tCity\t1\t1\t\"Infantry, Line\"\t0\t8\t6\t10\t3\t0\t1\t0\t4\t3\t1\t0\t3\t0\t0\t0\t-9\t-9\t1\t2\t5\t9\tCity\t\"Infantry, Line\"\r\n"
        "13\tRiver\t1\t0\t\"Infantry, Column\"\t0\t-50\t-50\t0\t-50\t0\t0\t0\t-2\t3\t2\t-3\t2\t0\t0\t0\t2\t2\t0\t0\t2\t4\tRiver\t\"Infantry, Column\"\r\n"
        "13\tRiver\t1\t1\t\"Infantry, Line\"\t0\t-50\t-50\t3\t-50\t0\t0\t0\t-2\t4\t2\t-2\t2\t0\t2\t2\t2\t2\t0\t0\t2\t4\tRiver\t\"Infantry, Line\"\r\n";
    return parseTerrFx(reinterpret_cast<const uint8_t*>(kTsv.data()), kTsv.size(), "TERRFX.TXT");
}

// A uniform map of one terrain type -- the attacker/defender share a
// terrain, matching this task's own "combined Form+Attack" worked numbers
// (see this block's own header). Hex ids follow combat_test.cpp's own
// established "same column, consecutive rows are adjacent" convention.
ScenarioMap makeAttackCostMap(int tileId) {
    ScenarioMap map;
    map.info.xsize = 3;
    map.info.ysize = 3;
    map.hexes.assign(9, MapHex{});
    const TileInfoTable tiles = makeAttackCostTileInfo();
    for (int c = 0; c < 3; ++c)
        for (int r = 0; r < 3; ++r) {
            MapHex hex;
            hex.hexId = c * 100 + r;
            hex.list3 = {99999, 99999, 99999, 99999};
            setHexTerrain(hex, tileId, tiles);  // Lane D: u2 from makeAttackCostTileInfo
            map.hexes[size_t(c) * 3 + size_t(r)] = hex;
        }
    return map;
}
}  // namespace

TEST_CASE("checkAttackMpCost [RE FUN_00491760/FUN_00490430]: a march-formation infantry with 13 MP "
          "reforms then attacks -- affordable on Grass/Trees, refused on Swamp/City -- pre-fix-fail "
          "(the attack term was completely unported before this task)") {
    const SpreadTable unitTypes = makeAttackCostUnitTypes();
    const SpreadTable weapons = makeAttackCostWeapons();
    const TileInfoTable tileInfo = makeAttackCostTileInfo();
    const TerrFxTable terrFx = makeAttackCostTerrFx();
    const TransFxTable transFx = makeAttackCostTransFx();

    // tileId -> {name, expected ok}. Combined cost = Form(formation 0, the
    // attacker's own hex) + Attack(formation 1, the target hex, read AFTER
    // prepareAttackFormation's own reform settles formation to 1): Grass
    // 3+7=10<=13 ok; Trees 1+3=4<=13 ok; Swamp 5+13=18>13 refused; City
    // 5+10=15>13 refused.
    const std::vector<std::tuple<int, const char*, bool>> cases = {
        {1, "Grass", true}, {3, "Trees", true}, {2, "Swamp", false}, {4, "City", false}};
    for (const auto& [tileId, name, expectOk] : cases) {
        CAPTURE(name);
        ScenarioSet set = makeSet(
            {makeUnit(1000, 0, /*hex*/0, 0, 9001, /*movePoints=*/13, /*men=*/100, /*origMen=*/100),
             makeUnit(2000, 1, /*hex*/1, 0, 9001, /*movePoints=*/13, /*men=*/100, /*origMen=*/100)},
            unitTypes, weapons);
        for (auto& u : set.roster.units) u.weaponId = 501;  // melee
        set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
        BattleState st = buildBattleState(set);
        st.units[0].supply = 8;
        const ScenarioMap map = makeAttackCostMap(tileId);

        REQUIRE(prepareAttackFormation(st, 0, unitTypes, weapons, map, tileInfo, terrFx, transFx).ok);
        const OrderResult r = checkAttackMpCost(st, 0, /*targetHexId=*/1, unitTypes, weapons, map, tileInfo, terrFx, transFx);
        CHECK(r.ok == expectOk);
        if (!expectOk) {
            CHECK(r.refusal == AttackRefusal::kNoPath);
            CHECK(r.reason == kNoPathText);
        }
    }
}

TEST_CASE("checkAttackMpCost: a DEPLOYED (formation 1) infantry with 6 MP on Grass is refused -- "
          "Attack=7 exceeds 6 even with no reform to pay -- pre-fix-fail") {
    const SpreadTable unitTypes = makeAttackCostUnitTypes();
    const SpreadTable weapons = makeAttackCostWeapons();
    const TileInfoTable tileInfo = makeAttackCostTileInfo();
    const TerrFxTable terrFx = makeAttackCostTerrFx();
    const TransFxTable transFx = makeAttackCostTransFx();
    const ScenarioMap map = makeAttackCostMap(/*Grass=*/1);

    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, /*hex*/0, 0, 9001, /*movePoints=*/6, /*men=*/100, /*origMen=*/100),
         makeUnit(2000, 1, /*hex*/1, 0, 9001, /*movePoints=*/6, /*men=*/100, /*origMen=*/100)},
        unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[0].formation = 1;  // already deployed -- no reform to pay

    REQUIRE(prepareAttackFormation(st, 0, unitTypes, weapons, map, tileInfo, terrFx, transFx).ok);
    CHECK(st.units[0].mp == 6);  // untouched -- no reform happened
    const OrderResult r = checkAttackMpCost(st, 0, /*targetHexId=*/1, unitTypes, weapons, map, tileInfo, terrFx, transFx);
    CHECK_FALSE(r.ok);

    // A unit with MP right AT the Attack cost (7) is allowed -- the boundary
    // is inclusive (`cost.total > attacker.mp`, not `>=`).
    st.units[0].mp = 7;
    CHECK(checkAttackMpCost(st, 0, /*targetHexId=*/1, unitTypes, weapons, map, tileInfo, terrFx, transFx).ok);
}

TEST_CASE("applyFormationToggle/prepareAttackFormation: River's real Form=-50 sentinel HARD-BLOCKS "
          "a march-formation attacker's reform regardless of MP; a DEPLOYED attacker on the SAME "
          "River hex is governed only by the Attack cost (River Attack==3, formation 1) [RE "
          "FUN_00491760:67, Wave 5 Task T]") {
    const SpreadTable unitTypes = makeAttackCostUnitTypes();
    const SpreadTable weapons = makeAttackCostWeapons();
    const TileInfoTable tileInfo = makeAttackCostTileInfo();
    const TerrFxTable terrFx = makeAttackCostTerrFx();
    const TransFxTable transFx = makeAttackCostTransFx();
    const ScenarioMap map = makeAttackCostMap(/*River=*/5);

    // March-formation (0) attacker with abundant MP: reform is HARD-BLOCKED
    // by River's Form=-50 sentinel, not merely unaffordable -- surfaces as
    // the ordinary "no chance of attacking" rejection.
    {
        ScenarioSet set = makeSet(
            {makeUnit(1000, 0, /*hex*/0, 0, 9001, /*movePoints=*/18, /*men=*/100, /*origMen=*/100),
             makeUnit(2000, 1, /*hex*/1, 0, 9001, /*movePoints=*/18, /*men=*/100, /*origMen=*/100)},
            unitTypes, weapons);
        for (auto& u : set.roster.units) u.weaponId = 501;
        set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
        BattleState st = buildBattleState(set);
        st.units[0].supply = 8;
        REQUIRE(st.units[0].formation == 0);

        const OrderResult r = prepareAttackFormation(st, 0, unitTypes, weapons, map, tileInfo, terrFx, transFx);
        CHECK_FALSE(r.ok);
        CHECK(st.units[0].formation == 0);  // no partial reform
        CHECK(st.units[0].mp == 18);         // nothing charged
    }
    // Already-deployed (formation 1) attacker on the SAME River hex: no
    // reform needed (prepareAttackFormation is a no-op), so only the Attack
    // cost (3) governs -- affordable with 3 MP, refused with 2.
    {
        ScenarioSet set = makeSet(
            {makeUnit(1000, 0, /*hex*/0, 0, 9001, /*movePoints=*/3, /*men=*/100, /*origMen=*/100),
             makeUnit(2000, 1, /*hex*/1, 0, 9001, /*movePoints=*/3, /*men=*/100, /*origMen=*/100)},
            unitTypes, weapons);
        for (auto& u : set.roster.units) u.weaponId = 501;
        set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
        BattleState st = buildBattleState(set);
        st.units[0].supply = 8;
        st.units[0].formation = 1;

        REQUIRE(prepareAttackFormation(st, 0, unitTypes, weapons, map, tileInfo, terrFx, transFx).ok);
        CHECK(checkAttackMpCost(st, 0, /*targetHexId=*/1, unitTypes, weapons, map, tileInfo, terrFx, transFx).ok);

        st.units[0].mp = 2;
        CHECK_FALSE(checkAttackMpCost(st, 0, /*targetHexId=*/1, unitTypes, weapons, map, tileInfo, terrFx, transFx).ok);
    }
}

TEST_CASE("checkAttackMpCost: a RANGED (Range>1) attacker below the Attack cost is refused, at/above "
          "is allowed -- same gate, no reform term (prepareAttackFormation exempts Range>1) [RE "
          "FUN_00490430:55-57, Wave 5 Task T] -- pre-fix-fail") {
    const SpreadTable unitTypes = makeAttackCostUnitTypes();
    const SpreadTable weapons = makeAttackCostWeapons();  // 505: Range 5
    const TileInfoTable tileInfo = makeAttackCostTileInfo();
    const TerrFxTable terrFx = makeAttackCostTerrFx();
    const TransFxTable transFx = makeAttackCostTransFx();
    const ScenarioMap map = makeAttackCostMap(/*Grass=*/1);

    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, /*hex*/0, 0, 9001, /*movePoints=*/6, /*men=*/100, /*origMen=*/100),
         makeUnit(2000, 1, /*hex*/1, 0, 9001, /*movePoints=*/6, /*men=*/100, /*origMen=*/100)},
        unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 505;  // Range 5 -- exempt from reform
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[0].formation = 1;  // deployed (the unlimber gate requires this for a real Range>1 attacker)

    REQUIRE(prepareAttackFormation(st, 0, unitTypes, weapons, map, tileInfo, terrFx, transFx).ok);
    CHECK(st.units[0].mp == 6);  // ranged attackers never reform -- untouched

    // Grass Attack (formation 1) == 7.
    CHECK_FALSE(checkAttackMpCost(st, 0, /*targetHexId=*/1, unitTypes, weapons, map, tileInfo, terrFx, transFx).ok);
    st.units[0].mp = 7;
    CHECK(checkAttackMpCost(st, 0, /*targetHexId=*/1, unitTypes, weapons, map, tileInfo, terrFx, transFx).ok);
}

// ---------------------------------------------------------------------------
// Wave 6 Task C -- attackEligibilityFrom, the ONE composed predicate the
// shading overlay and the click lane now both go through. Reuses this file's
// own Wave 5 Task T fixture (makeAttackCost*, immediately above): Grass
// Form0=3 + Attack1=7 = 10 combined; Swamp/City/Trees give the same shape at
// different magnitudes (that block's own worked-numbers citation).
// ---------------------------------------------------------------------------

TEST_CASE("attackEligibilityFrom [Wave 6 Task C]: adjacent + affordable succeeds; adjacent + "
          "can't-afford-the-reform fails -- pre-fix-fail (the predicate is new this task)") {
    const SpreadTable unitTypes = makeAttackCostUnitTypes();
    const SpreadTable weapons = makeAttackCostWeapons();
    const TileInfoTable tileInfo = makeAttackCostTileInfo();
    const TerrFxTable terrFx = makeAttackCostTerrFx();
    const TransFxTable transFx = makeAttackCostTransFx();
    const ScenarioMap map = makeAttackCostMap(/*Grass=*/1);

    // Adjacent + affordable: Grass combined cost (Form0=3 + Attack1=7 = 10)
    // exactly at the attacker's own live hex (fromHexId == attacker.hexId),
    // mp=13.
    {
        ScenarioSet set = makeSet(
            {makeUnit(1000, 0, /*hex*/0, 0, 9001, /*movePoints=*/13, /*men=*/100, /*origMen=*/100),
             makeUnit(2000, 1, /*hex*/1, 0, 9001, /*movePoints=*/13, /*men=*/100, /*origMen=*/100)},
            unitTypes, weapons);
        for (auto& u : set.roster.units) u.weaponId = 501;  // melee
        set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
        BattleState st = buildBattleState(set);
        st.units[0].supply = 8;
passWorthiness(st.units[0]);
passDifficultyGate(st.units[0]);

        const OrderResult r =
            attackEligibilityFrom(st, 0, /*fromHexId=*/0, /*mpRemainingAtFrom=*/13, /*targetHexId=*/1, unitTypes,
                                  weapons, map, tileInfo, terrFx, transFx, AttackEligibilityOptions{});
        CHECK(r.ok);
    }
    // Adjacent + can't-afford the reform itself (mp=2 < Form0's own 3):
    // refused before the attack-cost term is even reached.
    {
        ScenarioSet set = makeSet(
            {makeUnit(1000, 0, /*hex*/0, 0, 9001, /*movePoints=*/2, /*men=*/100, /*origMen=*/100),
             makeUnit(2000, 1, /*hex*/1, 0, 9001, /*movePoints=*/2, /*men=*/100, /*origMen=*/100)},
            unitTypes, weapons);
        for (auto& u : set.roster.units) u.weaponId = 501;
        set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
        BattleState st = buildBattleState(set);
        st.units[0].supply = 8;

        const OrderResult r =
            attackEligibilityFrom(st, 0, /*fromHexId=*/0, /*mpRemainingAtFrom=*/2, /*targetHexId=*/1, unitTypes,
                                  weapons, map, tileInfo, terrFx, transFx, AttackEligibilityOptions{});
        CHECK_FALSE(r.ok);
        CHECK(r.refusal == AttackRefusal::kNoPath);
        CHECK(r.reason == kNoPathText);
    }
}

TEST_CASE("attackEligibilityFrom [Wave 6 Task C, the owner's screenshot bug]: move-required with "
          "the FULL move+reform+attack combo affordable succeeds; move-OK-but-reform/attack-not "
          "affordable fails -- pre-fix-fail (this is the exact shape the shading overlay used to "
          "get wrong: reach alone said yes, the combined MP cost says no)") {
    const SpreadTable unitTypes = makeAttackCostUnitTypes();
    const SpreadTable weapons = makeAttackCostWeapons();
    const TileInfoTable tileInfo = makeAttackCostTileInfo();
    const TerrFxTable terrFx = makeAttackCostTerrFx();
    const TransFxTable transFx = makeAttackCostTransFx();
    const ScenarioMap map = makeAttackCostMap(/*Grass=*/1);

    // Attacker's LIVE hex (0) is NOT adjacent to the defender (hex 2, two
    // rows down); hex 1 (adjacent to both) is the hypothetical firing
    // position a move-flood would have reached -- attackEligibilityFrom
    // takes it directly as `fromHexId`, with `mpRemainingAtFrom` standing in
    // for "however much MP the flood says is left once the unit reaches
    // hex 1" (battle_screen_input.cpp's own recomputeMoveRange citation).
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, /*hex*/0, 0, 9001, /*movePoints=*/18, /*men=*/100, /*origMen=*/100),
         makeUnit(2000, 1, /*hex*/2, 0, 9001, /*movePoints=*/18, /*men=*/100, /*origMen=*/100)},
        unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
passWorthiness(st.units[0]);
passDifficultyGate(st.units[0]);

    // Grass combined cost is 10 (Form0=3 + Attack1=7, this file's own Wave 5
    // Task T citation) -- affordable at 10 MP left, refused at 9.
    const OrderResult ok =
        attackEligibilityFrom(st, 0, /*fromHexId=*/1, /*mpRemainingAtFrom=*/10, /*targetHexId=*/2, unitTypes,
                              weapons, map, tileInfo, terrFx, transFx, AttackEligibilityOptions{});
    CHECK(ok.ok);

    const OrderResult refused =
        attackEligibilityFrom(st, 0, /*fromHexId=*/1, /*mpRemainingAtFrom=*/9, /*targetHexId=*/2, unitTypes,
                              weapons, map, tileInfo, terrFx, transFx, AttackEligibilityOptions{});
    CHECK_FALSE(refused.ok);
    CHECK(refused.refusal == AttackRefusal::kNoPath);
    CHECK(refused.reason == kNoPathText);
}

TEST_CASE("attackEligibilityFrom [Wave 6 Task C, the unlimber shading gap]: a LIMBERED (formation "
          "0) Range>1 attacker is refused by the unlimber gate regardless of MP; the SAME attacker "
          "DEPLOYED (formation 1) is governed only by the Attack-MP cost -- pre-fix-fail") {
    const SpreadTable unitTypes = makeAttackCostUnitTypes();
    const SpreadTable weapons = makeAttackCostWeapons();  // 505: Range 5
    const TileInfoTable tileInfo = makeAttackCostTileInfo();
    const TerrFxTable terrFx = makeAttackCostTerrFx();
    const TransFxTable transFx = makeAttackCostTransFx();
    const ScenarioMap map = makeAttackCostMap(/*Grass=*/1);

    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, /*hex*/0, 0, 9001, /*movePoints=*/18, /*men=*/100, /*origMen=*/100),
         makeUnit(2000, 1, /*hex*/1, 0, 9001, /*movePoints=*/18, /*men=*/100, /*origMen=*/100)},
        unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 505;  // Range 5 -- unlimber gate applies
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    passWorthiness(st.units[0]);
    REQUIRE(st.units[0].formation == 0);  // limbered

    const OrderResult limbered =
        attackEligibilityFrom(st, 0, /*fromHexId=*/0, /*mpRemainingAtFrom=*/18, /*targetHexId=*/1, unitTypes,
                              weapons, map, tileInfo, terrFx, transFx, AttackEligibilityOptions{});
    CHECK_FALSE(limbered.ok);
    CHECK(limbered.reason.empty());
    CHECK(limbered.refusal == AttackRefusal::kLimbered);

    st.units[0].formation = 1;  // deployed
    const OrderResult deployed =
        attackEligibilityFrom(st, 0, /*fromHexId=*/0, /*mpRemainingAtFrom=*/18, /*targetHexId=*/1, unitTypes,
                              weapons, map, tileInfo, terrFx, transFx, AttackEligibilityOptions{});
    CHECK(deployed.ok);  // Grass Attack(formation1)==7 <= 18
}

TEST_CASE("stackChoiceRequired: Range>=2 attacker + live 2-occupant hex -> kFishInBarrel; class==3 "
          "(Specialist) attacker + live 2-occupant hex -> kSpecialistTarget; a single defender or a "
          "melee non-Specialist attacker -> kNone [RE FUN_00490430:139-144, combat_DrlCanWeAttack "
          "00491260:91-92, Wave 5 Task M]") {
    const SpreadTable unitTypes = makeUnitTypes();
    SpreadTable weapons;
    weapons.header = {"ID", "Range", "Power", "HandtoHand", "Indirect?", "Full Supply", "Supply Cost"};
    weapons.rows = {
        {"505", "5", "50", "50", "0", "8", "1"},  // Range=5 -> kFishInBarrel-eligible
        {"501", "0", "50", "50", "0", "8", "1"},  // melee
    };

    SECTION("Range>=2 attacker on a 2-occupant hex -> kFishInBarrel") {
        ScenarioSet set = makeSet(
            {makeUnit(1000, 0, 0, 0, /*unitTypeId=*/9001, 5, /*men=*/100, /*origMen=*/100),
             makeUnit(2000, 1, 1, 0, /*unitTypeId=*/9002, 5, /*men=*/100, /*origMen=*/100),
             makeUnit(2001, 1, 1, 0, /*unitTypeId=*/9002, 5, /*men=*/100, /*origMen=*/100)},
            unitTypes, weapons);
        set.roster.units[0].weaponId = 505;
        set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
        BattleState st = buildBattleState(set);
        CHECK(stackChoiceRequired(st, /*attackerIdx=*/0, /*targetHexId=*/1, unitTypes, weapons) ==
              StackChoiceModal::kFishInBarrel);
    }

    SECTION("class==3 (Specialist) attacker on a 2-occupant hex -> kSpecialistTarget") {
        ScenarioSet set = makeSet(
            {makeUnit(1000, 0, 0, 0, /*unitTypeId=*/9008, 5, /*men=*/100, /*origMen=*/100),
             makeUnit(2000, 1, 1, 0, /*unitTypeId=*/9002, 5, /*men=*/100, /*origMen=*/100),
             makeUnit(2001, 1, 1, 0, /*unitTypeId=*/9002, 5, /*men=*/100, /*origMen=*/100)},
            unitTypes, weapons);
        set.roster.units[0].weaponId = 501;  // a Specialist's own weapon is always Range 1 in the real corpus
        set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
        BattleState st = buildBattleState(set);
        CHECK(stackChoiceRequired(st, /*attackerIdx=*/0, /*targetHexId=*/1, unitTypes, weapons) ==
              StackChoiceModal::kSpecialistTarget);
    }

    SECTION("a SINGLE defender never triggers either modal, even for a qualifying attacker") {
        ScenarioSet set = makeSet(
            {makeUnit(1000, 0, 0, 0, /*unitTypeId=*/9001, 5, /*men=*/100, /*origMen=*/100),
             makeUnit(2000, 1, 1, 0, /*unitTypeId=*/9002, 5, /*men=*/100, /*origMen=*/100)},
            unitTypes, weapons);
        set.roster.units[0].weaponId = 505;
        set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
        BattleState st = buildBattleState(set);
        CHECK(stackChoiceRequired(st, /*attackerIdx=*/0, /*targetHexId=*/1, unitTypes, weapons) ==
              StackChoiceModal::kNone);
    }

    SECTION("a MELEE non-Specialist attacker on a 2-occupant hex triggers neither modal") {
        ScenarioSet set = makeSet(
            {makeUnit(1000, 0, 0, 0, /*unitTypeId=*/9001, 5, /*men=*/100, /*origMen=*/100),
             makeUnit(2000, 1, 1, 0, /*unitTypeId=*/9002, 5, /*men=*/100, /*origMen=*/100),
             makeUnit(2001, 1, 1, 0, /*unitTypeId=*/9002, 5, /*men=*/100, /*origMen=*/100)},
            unitTypes, weapons);
        set.roster.units[0].weaponId = 501;
        set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
        BattleState st = buildBattleState(set);
        CHECK(stackChoiceRequired(st, /*attackerIdx=*/0, /*targetHexId=*/1, unitTypes, weapons) ==
              StackChoiceModal::kNone);
    }
}

// ---------------------------------------------------------------------------
// resolveAttack orchestration: live dispatch, exchange, and presentation
// ---------------------------------------------------------------------------

TEST_CASE("resolveAttack clears the ATTACKER's dug-in state and zeroes its MP "
          "(Stage 6 pass 5 items 3+4)") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9001, /*movePoints=*/5, /*men=*/100, /*origMen=*/100),
         makeUnit(2000, 1, 1, 0, 9002, /*movePoints=*/5, /*men=*/100, /*origMen=*/100)},
        unitTypes, weapons);
    set.roster.units[0].weaponId = 502;  // Range=1 -- no reform, no return-fire round
    set.roster.units[1].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[0].dugIn = true;   // the attacker is entrenched...
    st.units[1].dugIn = true;   // ...and so is the defender (the item-4 clear must NOT touch the defender)
    REQUIRE(st.units[0].mp > 0);  // ...and the attacker still has MP before firing
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    FixedRng rng(32767);
    passWorthiness(st.units[0]);
    passDifficultyGate(st.units[0]);
    const AttackResult r =
        resolveAttack(st, 0, /*targetHex*/1, unitTypes, weapons, terrFx, transFx, tileInfo, map, rng, nullptr);
    REQUIRE(r.ok);
    CHECK_FALSE(st.units[0].dugIn);  // item 4: attacking un-digs the ATTACKER
    CHECK(st.units[0].mp == 0);      // item 3: attacking ends the unit's turn
    CHECK(st.units[1].dugIn);        // the DEFENDER's entrenchment SURVIVES (only the attacker un-digs)
}

TEST_CASE("resolveAttack does NOT clear an ARTILLERY attacker's dug-in state -- class 7 is "
          "excluded from the entry clear (Stage 6 pass 5 item 4 fix round)") {
    // The wrappers gate the dugIn-clear on class NOT in {3,7,8,9,10} (0048aba0:53).
    // A class-7 artillery attacker (9007) keeps its entrenchment -- and thus its
    // Prepared cover -- while firing; the infantry case above still clears.
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9007, /*movePoints=*/5, /*men=*/100, /*origMen=*/100),  // class 7 = Artillery
         makeUnit(2000, 1, 1, 0, 9002, /*movePoints=*/5, /*men=*/100, /*origMen=*/100)},
        unitTypes, weapons);
    set.roster.units[0].weaponId = 505;  // Range 5 -- reaches, and Range>1 has no reform path
    set.roster.units[1].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    passWorthiness(st.units[0]);
    st.units[0].dugIn = true;
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    FixedRng rng(32767);
    const AttackResult r =
        resolveAttack(st, 0, /*targetHex*/1, unitTypes, weapons, terrFx, transFx, tileInfo, map, rng, nullptr);
    REQUIRE(r.ok);
    CHECK(st.units[0].dugIn);     // item 4 fix: artillery KEEPS its entrenchment (and Prepared cover)
    CHECK(st.units[0].mp == 0);   // item 3 still applies to all classes -- the attack ends the turn
}

TEST_CASE("resolveAttack: a legal melee attack reduces the defender's strength, marks fired, clears undo") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/100, /*origMen=*/100),
         makeUnit(2000, 1, 1, 0, 9002, 5, /*men=*/100, /*origMen=*/100)},
        unitTypes, weapons);
    set.roster.units[0].weaponId = 502;  // Range=1 -- no return-fire round (this port's own reading)
    set.roster.units[1].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;  // rules_test::makeUnit doesn't author a raw supply field -- defaults to 0
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    UndoStack undo;
    UndoEntry dummy;
    dummy.unitIdx = 0;
    undo.push(dummy);
    REQUIRE_FALSE(undo.empty());

    FixedRng rng(32767);  // never wins a leader-death roll (pctWound is always < 100)
    passWorthiness(st.units[0]);
    passDifficultyGate(st.units[0]);
    const AttackResult r =
        resolveAttack(st, /*attackerIdx=*/0, /*targetHexId=*/1, unitTypes, weapons, terrFx, transFx, tileInfo,
                     map, rng, &undo);

    CHECK(r.ok);
    CHECK(st.units[1].men < 100);            // defender took casualties
    CHECK(st.units[0].fired);                // fired flag set
    CHECK(st.units[0].movedThisHalf);        // counts as this half's action
    CHECK(undo.empty());                      // attacks clear undo (gameplay.md §5)
    CHECK(r.attackerCasualties == 0);         // Range==1 -- no return-fire round
}

TEST_CASE("resolveAttack: a routed attacker (outcomeCode==2) can still attack -- "
          "input_HandleAttackClick/00416c10 has no +0xac gate, unlike state_ValidateMoveOrder's "
          "own move-order block [RE 00416c10, Stage 10 Task 9 Decision 6]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/100, /*origMen=*/100),
         makeUnit(2000, 1, 1, 0, 9002, 5, /*men=*/100, /*origMen=*/100)},
        unitTypes, weapons);
    set.roster.units[0].weaponId = 502;  // Range=1 -- no return-fire round (this port's own reading)
    set.roster.units[1].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;  // rules_test::makeUnit doesn't author a raw supply field -- defaults to 0
    st.units[0].outcomeCode = 2;  // routed -- attacks must stay eligible regardless
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    FixedRng rng(32767);  // never wins a leader-death roll (pctWound is always < 100)
    passWorthiness(st.units[0]);
    passDifficultyGate(st.units[0]);
    const AttackResult r =
        resolveAttack(st, /*attackerIdx=*/0, /*targetHexId=*/1, unitTypes, weapons, terrFx, transFx, tileInfo,
                     map, rng, nullptr);

    CHECK(r.ok);
    CHECK(st.units[1].men < 100);  // defender took casualties, exactly like the non-routed fixture above
}

TEST_CASE("resolveAttack: a Specialist (class 3) attacker resolves against exactly ONE defender "
          "on a 2-occupant hex, not both -- owner bug #2 [RE combat_DrlSetupCombatVariables "
          "00495ea0:79-89, Stage 7 Task 9 Wave 2]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, /*unitTypeId=*/9008, 5, /*men=*/100, /*origMen=*/100),  // Specialist attacker
         makeUnit(2000, 1, /*hex*/1, 0, 9002, 5, /*men=*/100, /*origMen=*/100),
         makeUnit(2001, 1, /*hex*/1, 0, 9002, 5, /*men=*/100, /*origMen=*/100)},
        unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;  // melee -- keep this test focused on the collapse
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    FixedRng rng(32767);
    passWorthiness(st.units[0]);
    passDifficultyGate(st.units[0]);
    const AttackResult r =
        resolveAttack(st, /*attackerIdx=*/0, /*targetHexId=*/1, unitTypes, weapons, terrFx, transFx, tileInfo, map,
                     rng, nullptr);

    REQUIRE(r.ok);
    // Exactly one of the two occupants took casualties -- the other is
    // completely untouched (100 == 100, not merely "took fewer casualties").
    const bool firstHit = st.units[1].men < 100;
    const bool secondHit = st.units[2].men < 100;
    CHECK(firstHit != secondHit);  // exactly one, never both, never neither
}

TEST_CASE("resolveAttack: an Artillery (Stack==2) occupant stacked with a non-artillery unit is "
          "sorted to the SECOND slot -- the non-artillery occupant is the primary defender -- owner "
          "bug #2 [RE combat_DrlSetupCombatVariables 00495ea0:37-42, Stage 7 Task 9 Wave 2]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    // The ARTILLERY occupant (9007, Stack=2) is listed/placed FIRST (roster
    // index 1) so a naive "insertion order" defenders[0] would wrongly pick
    // it as primary; the non-artillery occupant (9002, Stack=1) is index 2.
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/100, /*origMen=*/100),  // ordinary infantry attacker
         makeUnit(2000, 1, /*hex*/1, 0, /*unitTypeId=*/9007, 5, /*men=*/100, /*origMen=*/100),  // artillery
         makeUnit(2001, 1, /*hex*/1, 0, /*unitTypeId=*/9002, 5, /*men=*/100, /*origMen=*/100)},  // non-artillery
        unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;  // melee -- return-fire round runs, mutual
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[1].supply = 8;
    st.units[2].supply = 8;
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    FixedRng rng(32767);
    passWorthiness(st.units[0]);
    passDifficultyGate(st.units[0]);
    const AttackResult r =
        resolveAttack(st, /*attackerIdx=*/0, /*targetHexId=*/1, unitTypes, weapons, terrFx, transFx, tileInfo, map,
                     rng, nullptr);

    REQUIRE(r.ok);
    // defenderIdx (the primary/return-fire-shooter/result-modal unit) is the
    // NON-artillery occupant (roster index 2), not the artillery one (index 1)
    // -- 00495ea0's own slot-fill sorts Stack==2 to the SECOND slot.
    CHECK(r.defenderIdx == 2);
}

TEST_CASE("resolveAttack: a Specialist attacker vs an [artillery + non-artillery] stack, choice="
          "kJustArtillery, resolves against the ARTILLERY (the post-sort SECOND slot) -- Arm B "
          "[RE combat_DrlSetupCombatVariables 00495ea0:37-42/79-89, combat_DrlCanWeAttack "
          "00491260:91-98's own DAT_004f9ee8==0 SWAP branch, Wave 5 Task M]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    // Same stack shape as the slot-ordering test above (artillery at roster
    // index 1, non-artillery at index 2), but the ATTACKER is a Specialist
    // (9008, class 3) this time -- BOTH fixups compose: the stack sorts the
    // artillery to slot1, then the Specialist collapse's kJustArtillery
    // choice targets slot1 -- so the resolved defender is the ARTILLERY, not
    // the non-artillery occupant a naive "keep defenders[0]" reading would
    // produce.
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, /*unitTypeId=*/9008, 5, /*men=*/100, /*origMen=*/100),  // Specialist attacker
         makeUnit(2000, 1, /*hex*/1, 0, /*unitTypeId=*/9007, 5, /*men=*/100, /*origMen=*/100),  // artillery
         makeUnit(2001, 1, /*hex*/1, 0, /*unitTypeId=*/9002, 5, /*men=*/100, /*origMen=*/100)},  // non-artillery
        unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;  // melee -- keep this test focused on targeting
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    FixedRng rng(32767);
    AttackOptions opts;
    opts.choice = StackTargetChoice::kJustArtillery;
    passWorthiness(st.units[0]);
    passDifficultyGate(st.units[0]);
    const AttackResult r = resolveAttack(st, /*attackerIdx=*/0, /*targetHexId=*/1, unitTypes, weapons, terrFx,
                                         transFx, tileInfo, map, rng, nullptr, opts);

    REQUIRE(r.ok);
    // Mutation tooth: swapping the collapse back to defenders[0] (the prior,
    // WRONG reading) would resolve against roster index 2 (non-artillery,
    // men stays 100) and leave index 1 (artillery) untouched -- this
    // assertion pair catches exactly that regression.
    CHECK(st.units[1].men < 100);   // the ARTILLERY (roster index 1) took casualties
    CHECK(st.units[2].men == 100);  // the non-artillery occupant (roster index 2) is untouched
    CHECK(r.defenderIdx == 1);
}

TEST_CASE("resolveAttack: a Specialist attacker vs an [artillery + non-artillery] stack, choice="
          "kJustCombat (also the kNone/AI default), resolves against the NON-artillery occupant -- "
          "NEW behavior, PRE-FIX this always targeted the artillery (the old raw rest-state "
          "coincidence) [RE combat_DrlCanWeAttack 00491260:91-98's own DAT_004f9ee8 default-1 "
          "no-swap branch, Wave 5 Task M]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, /*unitTypeId=*/9008, 5, /*men=*/100, /*origMen=*/100),  // Specialist attacker
         makeUnit(2000, 1, /*hex*/1, 0, /*unitTypeId=*/9007, 5, /*men=*/100, /*origMen=*/100),  // artillery
         makeUnit(2001, 1, /*hex*/1, 0, /*unitTypeId=*/9002, 5, /*men=*/100, /*origMen=*/100)},  // non-artillery
        unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;  // melee -- keep this test focused on targeting
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();
passWorthiness(st.units[0]);
passDifficultyGate(st.units[0]);

    for (const StackTargetChoice choice : {StackTargetChoice::kJustCombat, StackTargetChoice::kNone}) {
        BattleState st2 = st;
        FixedRng rng(32767);
        AttackOptions opts;
        opts.choice = choice;
        const AttackResult r = resolveAttack(st2, /*attackerIdx=*/0, /*targetHexId=*/1, unitTypes, weapons, terrFx,
                                             transFx, tileInfo, map, rng, nullptr, opts);
        REQUIRE(r.ok);
        CHECK(st2.units[1].men == 100);  // the ARTILLERY (roster index 1) is untouched
        CHECK(st2.units[2].men < 100);   // the non-artillery occupant (roster index 2) took casualties
        CHECK(r.defenderIdx == 2);
    }
}

TEST_CASE("resolveAttack: a Specialist attacking a hex holding a DEAD artillery + a LIVE infantry "
          "targets the living unit and produces real casualties -- the owner's exact "
          "\"specialist-zero\" repro (Defender Casualties 0, supply still spent) fixed by "
          "corpse-eviction, not by changing the Specialist collapse's own targeting rule [Wave 5 Task C]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, /*unitTypeId=*/9008, 5, /*men=*/100, /*origMen=*/100),  // Specialist attacker
         makeUnit(2000, 1, /*hex*/1, 0, /*unitTypeId=*/9007, 5, /*men=*/1, /*origMen=*/100),  // artillery, dies below
         makeUnit(2001, 1, /*hex*/1, 0, /*unitTypeId=*/9002, 5, /*men=*/100, /*origMen=*/100)},  // living infantry
        unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;  // melee -- keep this test focused on targeting
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    // Kill the artillery outright via the SAME zero-men write site
    // (applyCasualtySeverity) a real earlier combat round would have used --
    // 1 man, severity 1.0 guarantees a full kill (organizationStrength
    // floors to 1 at men>0). Before this fix, the corpse stayed a hex
    // occupant; this simulates exactly that prior-turn kill.
    int dummyRoleCasualties = 0;
    FixedRng rngKill(50);
    applyCasualtySeverity(st, /*unitIdx=*/1, /*severity=*/1.0, &dummyRoleCasualties, /*arrivalHexOrSentinel=*/0,
                          /*rearAttack=*/false, unitTypes, rngKill);
    REQUIRE(st.units[1].men == 0);

    // PRE-FIX-FAIL (evictUnit reverted): unitsAt(1) still returns [artillery,
    // infantry]; the Stack==2 sort puts the artillery in slot1, the
    // Specialist collapse then targets slot1 -- the CORPSE -- and the
    // per-defender loop's own `men<=0` skip silently no-ops the whole round:
    // defenderCasualties==0 while attacker.supply still gets spent (the
    // owner's exact bug). POST-FIX: the dead artillery was evicted the
    // instant it hit 0 men, so unitsAt(1) returns ONLY the living infantry --
    // a single-occupant hex the Specialist collapse has nothing to swap.
    FixedRng rng(32767);
    passWorthiness(st.units[0]);
    passDifficultyGate(st.units[0]);
    const AttackResult r =
        resolveAttack(st, /*attackerIdx=*/0, /*targetHexId=*/1, unitTypes, weapons, terrFx, transFx, tileInfo, map,
                     rng, nullptr);

    REQUIRE(r.ok);
    CHECK(r.defenderIdx == 2);          // targets the LIVING infantry, not the corpse
    CHECK(st.units[2].men < 100);       // real casualties landed
    CHECK(r.defenderCasualties > 0);
    CHECK(r.supplyCost == 1);           // supply spent AND casualties actually happened
}

TEST_CASE("resolveAttack: a kRangedMutual return round uses the FORWARD firepower formula "
          "(FUN_004654d0/\"Power\"), NOT the melee-family return-fire formula "
          "(FUN_00465830/\"HandtoHand\") -- Item 1 fix round, reviewer catch [RE: FUN_00465830 "
          "appears ZERO times in 0048e740's decompiled body -- grepped directly; its ordinary "
          "defender return calls FUN_004654d0 at 0048e9a3]") {
    const SpreadTable unitTypes = makeUnitTypes();
    // Deliberately DIVERGENT Power (50) vs HandtoHand (1) on the DEFENDER's
    // weapon so the return-fire round's own firepower obviously differs
    // depending on which column its formula selection actually reads.
    SpreadTable weapons;
    weapons.header = {"ID", "Range", "Power", "HandtoHand", "Indirect?", "Full Supply", "Supply Cost"};
    weapons.rows = {
        {"505", "5", "0", "0", "0", "8", "1"},   // Range=5 dispatch, minimum forward casualties
        {"501", "1", "50", "1", "0", "8", "1"},  // defender: Range=1, within return reach
    };
    // makeUnitWithStats -- the DEFENDER needs a high stat7/8/10/11 cluster
    // (not the defaults): FIX (W1-A, calcAttackNumber's stat8->stat9 bug):
    // retreatCheck's own attackNumber now reads `stat9`, which
    // `refreshUnitMorale` overwrites from stat7/8/10/11 (+leaderBlend,
    // -attrition, +terrain) right before the forward round's own morale
    // check -- a directly-set `stat9` alone no longer works (this file's own
    // W1-A citation trail lives in combat_morale_test.cpp's fresh-defender-
    // STANDS test). All four feeder stats at 99 (the `.UDT` domain ceiling)
    // clears retreatConstant with real margin, so the defender stands
    // through the forward round instead of routing/retreating BEFORE the
    // return-fire round can run, which would break the hex-adjacency reach
    // gate this test depends on.
    ScenarioSet set = makeSet(
        {makeUnitWithStats(1000, 0, /*hex=*/0, 0, /*men=*/2000, /*origMen=*/2000),
         makeUnitWithStats(2000, 1, /*hex=*/1, 0, /*men=*/300, /*origMen=*/300, /*stat7=*/99, /*stat8=*/99,
                           /*stat9=*/99, /*stat10=*/99, /*stat11=*/99)},
        unitTypes, weapons);
    set.roster.units[0].unitTypeId = 9001;
    set.roster.units[0].weaponId = 505;
    set.roster.units[1].unitTypeId = 9001;
    set.roster.units[1].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[1].supply = 8;
    passWorthiness(st.units[0]);
    st.units[1].dugIn = true;  // mode-0 return shot selects Prepared, not Natural
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    TerrFxTable terrFx = makeUniformTerrFx();
    for (auto& row : terrFx.rows) {
        row.coverPrepared = 100;
        row.coverNatural = 2;
    }
    const TransFxTable transFx = makeUniformTransFx();

    FixedRng rng(40);  // rngTerm=1.0; both units' leaderIdx defaults to -1 (no leader roll to confound)
    const AttackResult r =
        resolveAttack(st, /*attackerIdx=*/0, /*targetHexId=*/1, unitTypes, weapons, terrFx, transFx, tileInfo, map,
                     rng, nullptr);

    REQUIRE(r.ok);
    CHECK(r.dispatch == CombatDispatch::kRangedMutual);
    // The return shooter's forward/"Power" selection (term3=0.5) and
    // mode-0 Prepared=100 give a 3x cover term. Its HandtoHand selection
    // (term3=0.01) gives near-zero firepower, and
    // applyCasualtySeverity's own floor-to-1 rule (menKilled==0 &&
    // strength>1 -> 1) is the ONLY thing keeping it above zero -- so
    // reverting the dispatch gate collapses this to exactly 1, not merely
    // "a smaller positive number".
    CHECK(r.attackerCasualties > 3);
    // The 300-man return shooter keeps both cases below the firepower cap:
    // Prepared mode 0 yields 20 casualties, while a mode-1 caller gives 8.
    CHECK(r.attackerCasualties > 12);
}

namespace {
TerrFxTable makeIntegrationCoverTerrain(int infantryPrepared, int cavalryPrepared) {
    const auto row = [](int unitClass, int formation, int prepared) {
        return "1\tGrass\t" + std::to_string(unitClass) + "\t" + std::to_string(formation) +
               "\tGrass\t0\t1\t3\t0\t3\t0\t1\t" + std::to_string(prepared) +
               "\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tGrass\r\n";
    };
    const std::string tsv = kTerrFxHeader + row(1, 0, infantryPrepared) + row(1, 1, infantryPrepared) +
                            row(5, 0, cavalryPrepared) + row(5, 1, cavalryPrepared);
    return parseTerrFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TERRFX.TXT");
}
}  // namespace

TEST_CASE("resolveAttack: cavalry melee forward uses the opponent's prepared cover, while rear forward uses natural") {
    const SpreadTable unitTypes = makeUnitTypes();
    SpreadTable weapons = makeWeapons();
    weapons.rows[0][2] = "5";  // keep both cavalry outcomes below the casualty cap
    weapons.rows[0][3] = "5";
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TransFxTable transFx = makeUniformTransFx();
    auto fire = [&](bool rear, int cavalryPrepared) {
        ScenarioSet set = makeSet(
            {makeUnitWithStats(1000, 0, 0, 0, 2000, 2000, 99, 99, 99, 99, 99),
             makeUnitWithStats(2000, 1, 1, 0, 2000, 2000, 99, 99, 99, 99, 99)}, unitTypes, weapons);
        set.roster.units[0].unitTypeId = 9005;  // class-5 mounted cavalry
        set.roster.units[0].weaponId = 501;    // ordinary melee, Range 0
        set.roster.units[1].unitTypeId = 9001;
        set.roster.units[1].weaponId = 501;
        set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
        BattleState st = buildBattleState(set);
        st.units[0].supply = st.units[1].supply = 8;
        st.units[1].dugIn = true;  // cavalry selector reads the opponent
        if (rear) st.units[1].attackedFromDir.fill(true);

        const TerrFxTable terrFx = makeIntegrationCoverTerrain(6, cavalryPrepared);
        FixedRng rng(40);
        const AttackResult result = resolveAttack(st, 0, 1, unitTypes, weapons, terrFx, transFx, tileInfo,
                                                  map, rng, nullptr);
        REQUIRE(result.ok);
        REQUIRE(result.dispatch == (rear ? CombatDispatch::kRearAttack : CombatDispatch::kMelee));
        REQUIRE(result.defenderCasualties > 0);
        return result.defenderCasualties;
    };

    // Only the cavalry shooter's Prepared column changes; the victim's
    // severity terrain stays class-1. The forward mode-1 cavalry adjustment
    // reads that column while the rear wrapper's coverRearState selects
    // Natural=2 for both shots, even though its per-shot rear flag stays set.
    CHECK(fire(false, -1) > fire(false, 5));
    CHECK(fire(true, -1) == fire(true, 5));
}

TEST_CASE("resolveAttack: melee defender's HandtoHand return uses natural cover even when dug in") {
    const SpreadTable unitTypes = makeUnitTypes();
    SpreadTable weapons;
    weapons.header = {"ID", "Range", "Power", "HandtoHand", "Indirect?", "Full Supply", "Supply Cost"};
    weapons.rows = {{"501", "0", "0", "0", "0", "8", "1"},
                    {"506", "0", "0", "20", "0", "8", "1"}};
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TransFxTable transFx = makeUniformTransFx();
    auto fire = [&](int defenderPrepared) {
        ScenarioSet set = makeSet(
            {makeUnitWithStats(1000, 0, 0, 0, 2000, 2000, 99, 99, 99, 99, 99),
             makeUnitWithStats(2000, 1, 1, 0, 300, 300, 99, 99, 99, 99, 99)}, unitTypes, weapons);
        set.roster.units[0].unitTypeId = 9005;
        set.roster.units[0].weaponId = 501;
        set.roster.units[1].unitTypeId = 9001;
        set.roster.units[1].weaponId = 506;
        set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
        BattleState st = buildBattleState(set);
        st.units[0].supply = st.units[1].supply = 8;
        st.units[1].dugIn = true;
        const TerrFxTable terrFx = makeIntegrationCoverTerrain(defenderPrepared, 6);
        FixedRng rng(40);
        const AttackResult result = resolveAttack(st, 0, 1, unitTypes, weapons, terrFx, transFx, tileInfo,
                                                  map, rng, nullptr);
        REQUIRE(result.ok);
        REQUIRE(result.dispatch == CombatDispatch::kMelee);
        REQUIRE(result.defenderCasualties == 1);  // zero Power leaves only the casualty floor
        return result.attackerCasualties;
    };
    CHECK(fire(6) > 1);      // HandtoHand=20, whereas Power=0 would leave only the floor
    CHECK(fire(6) == fire(100));  // mode 1 reads Natural=2; Prepared does not enter this shot
}

TEST_CASE("resolveAttack: the return-fire round IGNORES the forward rear-attack flag"
          "(Stage 6 Task 15 F2 regression guard)") {
    // F2 (combat.md backlog item 8): raw-disasm of all three return-fire
    // wrappers proved rear-attack is a FORWARD-round-only mechanic -- the
    // return-fire round neither recomputes nor reuses it. This guard runs the
    // SAME attack twice, differing ONLY in whether the defender's own
    // attackedFromDir log makes the FORWARD attack register as a rear attack,
    // and asserts the ATTACKER's return-fire casualties are identical. The
    // defender (the return-fire shooter) is dugIn, so a leaked rear flag WOULD
    // flip its firepower cover term Prepared(6)->Natural(2) and change the
    // number -- the pre-F2 behavior this pins against.
    //
    // Fixture RE-TUNED for Stage 6 Task 15 Batch C (C2 dug-in cover + C3
    // return-fire reach gate). Two mechanics interact here now:
    //   * C3 denies a return-fire round to a defender that ended up OUTSIDE
    //     its own weapon reach of the attacker. A weak melee defender routs and
    //     flees STRAIGHT back to distance 2 (out of melee reach) -> no return
    //     round at all, which would make this guard vacuous.
    //   * C2 gives a standing dug-in defender Prepared cover.
    // The defenders carry makeUnit's default org stats (stat7/8/9 == 0; only the
    // attacker is raised over the melee ladder's gates), so the defender routs regardless of which live mechanism fires first:
    // routCheck (W1-A gap 3, now live) never escapes its own pre-checks with
    // stat7=stat8=0 (well below any leader-derived breakpoint), and even if
    // its own ratio happened to stay under 4.0, retreatCheck's own low-org-
    // stat gate (stat < 2) fires unconditionally regardless -- this test's
    // own point (return fire ignores the rear-attack flag) doesn't depend on
    // WHICH mechanism routs the defender, only that it does. The bug-11
    // away-order then sends the fleeing melee defender to the FARTHEST open
    // hex.
    //
    // RE-DERIVED for the Stage 7 Task 9 hex-parity fix: melee reach
    // (withinWeaponReach, Range<=1) is gated on hexDirection (exact
    // hexNeighbors membership), NOT hexDistance -- so the retreat
    // destination must be a REAL neighbour of the attacker's hex, not just
    // "hex-distance 1" by the coarser metric. Attacker (1,1)=101 (odd col);
    // defender (1,2)=102 (odd col; hexNeighbors idx0=101 is the facing
    // direction, skipped on ring 0). Of defender 102's other 5 neighbours
    // (idx1=201, idx2=202, idx3=103, idx4=2, idx5=1), only 201 and 1 are
    // ALSO true hexNeighbors of the attacker (own re-derivation: the two
    // hexes flanking a shared edge are always the pair of mutual neighbours
    // of two adjacent hexes) -- i.e. still in melee reach after the
    // retreat. Blocking idx3=103 (hex-distance 2, the away-sort's own
    // first choice), idx2=202, and idx4=2 leaves 201 (idx1) as the
    // earliest-ordered open candidate among the remaining hex-distance-1
    // ties, so the away-sort lands the defender there.
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(4, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();  // Prepared=6, Natural=2
    const TransFxTable transFx = makeUniformTransFx();

    auto runOnce = [&](bool markDefenderRear) {
        // Attacker at (1,1)=101; defender at (1,2)=102 (directly S in
        // hexNeighbors' own idx0 sense). The three blockers close off every
        // away-preferred escape hex except (2,1)=201, which is still a real
        // hexNeighbors-neighbour of the attacker -- in melee reach.
        ScenarioSet set = makeSet(
            {makeUnit(1000, 0, /*hex*/101, 0, 9001, 5, /*men=*/200, /*origMen=*/200),
             makeUnit(2000, 1, /*hex*/102, 0, 9002, 5, /*men=*/200, /*origMen=*/200),
             makeUnit(2001, 1, /*hex*/103, 0, 9002, 5, 200, 200),   // blocker idx3=(1,3), farthest by hexDistance
             makeUnit(2002, 1, /*hex*/202, 0, 9002, 5, 200, 200),   // blocker idx2=(2,2)
             makeUnit(2003, 1, /*hex*/2, 0, 9002, 5, 200, 200)},    // blocker idx4=(0,2)
            unitTypes, weapons);
        for (auto& u : set.roster.units) u.weaponId = 501;  // all melee (Range=0)
        set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
        BattleState st = buildBattleState(set);
        st.units[0].supply = 8;
        st.units[1].supply = 8;      // the return-fire shooter needs ammo
        st.units[1].dugIn = true;    // return-fire shooter's firepower cover term is Prepared/Natural-sensitive
        // The attacker is NOT dugIn, so the FORWARD round's own cover term is
        // rear-independent -- isolating the return-fire round as the only place
        // the rear flag could leak into a magnitude.
        if (markDefenderRear) st.units[1].attackedFromDir.fill(true);  // forces result.rearAttack = true

        FixedRng rng(32767);  // never wins a leader-death roll -- keeps the compare clean
        passWorthiness(st.units[0]);
        passDifficultyGate(st.units[0]);
        const AttackResult r =
            resolveAttack(st, 0, /*targetHex=*/102, unitTypes, weapons, terrFx, transFx, tileInfo, map, rng, nullptr);
        REQUIRE(r.ok);
        REQUIRE(r.rearAttack == markDefenderRear);  // the forward flag really did differ between runs
        REQUIRE(r.defenderRetreated);               // the defender fled laterally (still adjacent)
        REQUIRE(st.units[1].hexId == 201);          // (2,1) is the earliest-ordered open hex still in
                                                     // melee reach of the attacker once 103/202/002 are blocked
        REQUIRE(r.attackerCasualties > 0);          // the return-fire round actually inflicted casualties
        return r.attackerCasualties;
    };

    // Post-F2 the return-fire round ignores the forward flag -> equal. (Pre-F2
    // the dugIn shooter's Prepared-vs-Natural cover made these differ.)
    CHECK(runOnce(/*markDefenderRear=*/true) == runOnce(/*markDefenderRear=*/false));
}

TEST_CASE("resolveAttack: a long-range attack out of the defender's return-reach is one-sided "
          "(Stage 6 Task 15 Batch C3)") {
    // C3 (combat.md Task 15 backlog item 1-adjacent): the return-fire round
    // must be gated on the DEFENDER being within its OWN weapon reach of the
    // attacker's hex. The port previously fired the return round for ANY
    // attacker Range != 1, letting a short-range defender hit distant
    // artillery at full effect (oracle: an artillery attack is ONE-SIDED,
    // attacker takes ~0). This drives one artillery attacker (Range=5) against
    // a Range-1 defender, placing the defender first OUT of its reach (distance
    // 3 > 1) then adjacent (distance 1 <= 1), and asserts return fire is denied
    // in the first case and delivered in the second.
    SpreadTable unitTypes;
    unitTypes.header = {"ID", "MP", "class"};
    unitTypes.rows = {{"9007", "5", "7"},   // class 7 = Artillery (no formation *1/3 penalty)
                      {"9001", "5", "1"}};  // class 1 = Infantry
    SpreadTable weapons;
    weapons.header = {"ID", "Range", "Power", "Indirect?", "Full Supply", "Supply Cost"};
    weapons.rows = {{"505", "5", "200", "0", "8", "1"},   // artillery, long reach
                    {"502", "1", "50", "0", "8", "1"}};   // short-range defender

    const ScenarioMap map = makeUniformMap(8, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    auto runVsDefenderAt = [&](int defenderHexId) {
        ScenarioSet set = makeSet(
            {makeUnit(1000, 0, /*hexId=*/0, 0, 9007, 5, /*men=*/2000, /*origMen=*/2000),
             makeUnit(2000, 1, /*hexId=*/defenderHexId, 0, 9001, 5, /*men=*/2000, /*origMen=*/2000)},
            unitTypes, weapons);
        set.roster.units[0].weaponId = 505;  // artillery Range=5
        set.roster.units[1].weaponId = 502;  // infantry Range=1
        set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
        BattleState st = buildBattleState(set);
        st.units[0].supply = 8;
        st.units[1].supply = 8;  // defender has ammo -- if it returns fire, it will inflict casualties
        passWorthiness(st.units[0]);
        // Healthy org stats so the defender STANDS rather than retreats -- this
        // test isolates the return-fire REACH gate, and after the bug-11 fix a
        // routing defender would flee to a farther hex (out of melee reach),
        // which is a different mechanic than the one under test here. FIX
        // (W1-A, calcAttackNumber's stat8->stat9 bug): attackNumber's own
        // friendlyCount now reads `stat9`, which `refreshUnitMorale`
        // overwrites from stat7/8/10/11 right before this check -- all four
        // feeder stats maxed at 99 (combat_morale_test.cpp's own W1-A
        // citation has the margin trail) clears retreatConstant reliably.
        st.units[1].stat7 = 99;
        st.units[1].stat8 = 99;
        st.units[1].stat9 = 99;
        st.units[1].stat10 = 99;
        st.units[1].stat11 = 99;
        FixedRng rng(32767);     // never wins a leader-death roll
        return resolveAttack(st, 0, defenderHexId, unitTypes, weapons, terrFx, transFx, tileInfo, map, rng,
                             nullptr);
    };

    // Defender at hex 300 (col3,row0): hex distance from attacker (col0,row0)
    // is 3, within the artillery's Range=5 (+1 slack) so the attack is legal,
    // but well beyond the defender's own reach (max(Range=1,1)=1) -> NO
    // return-fire round.
    const AttackResult distant = runVsDefenderAt(300);
    REQUIRE(distant.ok);
    CHECK(distant.defenderCasualties > 0);   // the artillery still hits
    CHECK(distant.attackerCasualties == 0);  // one-sided: out-of-reach defender can't answer

    // Defender adjacent (hex 100, col1,row0): distance 1 <= the defender's
    // reach of 1 -> return-fire round runs and inflicts casualties.
    const AttackResult adjacent = runVsDefenderAt(100);
    REQUIRE(adjacent.ok);
    CHECK(adjacent.defenderCasualties > 0);
    CHECK(adjacent.attackerCasualties > 0);  // in reach -> mutual fire preserved
}

TEST_CASE("resolveAttack: rejects an illegal attack and leaves state untouched") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9001), makeUnit(1001, 0, 1, 0, 9002)}, unitTypes, weapons);  // both side 0
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    FixedRng rng(0);
    const AttackResult r =
        resolveAttack(st, 0, 1, unitTypes, weapons, terrFx, transFx, tileInfo, map, rng, nullptr);
    CHECK_FALSE(r.ok);
    CHECK(st.units[1].men == st.units[1].origMen);  // untouched
}

TEST_CASE("resolveAttack auto-changes a march-formation melee infantry to LINE before firing, then "
          "resolves the attack (input_HandleAttackClick auto-formation-change)") {
    // The shared makeUnitTypes() carries no "Form Change" column, so its units
    // can never reform and never trigger the auto-change (which is exactly why
    // every OTHER combat test/harness fixture is unaffected). formChangeUnitTypes()
    // adds the column, so its class-1 infantry 9001 and 9002 CAN be auto-reformed.
    const SpreadTable unitTypes = formChangeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();  // "Form" cost 3
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hex*/0, 0, 9001, /*movePoints=*/5, /*men=*/100, /*origMen=*/100),
                               makeUnit(2000, 1, /*hex*/1, 0, 9002, /*movePoints=*/5, /*men=*/100, /*origMen=*/100)},
                              unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;  // melee (Range 0)
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[1].supply = 8;
    REQUIRE(st.units[0].formation == 0);  // starts in march/column

    FixedRng rng(40);  // clean rngTerm (40/40 = 1.0)
    passWorthiness(st.units[0]);
    passDifficultyGate(st.units[0]);
    const AttackResult r =
        resolveAttack(st, 0, /*targetHex*/1, unitTypes, weapons, terrFx, transFx, tileInfo, map, rng, nullptr);
    REQUIRE(r.ok);
    CHECK(st.units[0].formation == 1);  // auto-changed to line before firing
    // Attacking ENDS the unit's turn -- MP is zeroed after the attack resolves
    // (Stage 6 pass 5 item 3). The Form=3 reform cost is still charged first
    // (prepareAttackFormation), but the post-attack MP-zero overwrites the
    // residual, so the observable end state is 0; the Form charge itself is
    // covered independently by orders_test.cpp's prepareAttackFormation cases.
    CHECK(st.units[0].mp == 0);
    CHECK(st.units[1].men < st.units[1].origMen);  // and the attack still landed casualties
}

// ---------------------------------------------------------------------------
// Stage 7 Task 9: AttackResult's new presentation fields (dispatch/indices/
// hex snapshots/outcome kinds) -- the facts rules/presentation.h's
// buildCombatPresentation needs, populated from state resolveAttack already
// touches. Every CHECK below is a mutation tooth: blanking the field under
// test (leaving it at its struct default) fails the assertion.
// ---------------------------------------------------------------------------

TEST_CASE("resolveAttack: presentation dispatch matches the attacker's own weapon range class "
          "[RE presentation.h CombatDispatch citation]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    auto runWithWeapon = [&](int weaponId) {
        ScenarioSet set = makeSet(
            {makeUnit(1000, 0, 0, 0, 9001, 5, 100, 100), makeUnit(2000, 1, 1, 0, 9002, 5, 100, 100)}, unitTypes,
            weapons);
        set.roster.units[0].weaponId = weaponId;
        set.roster.units[1].weaponId = weaponId;
        set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
        BattleState st = buildBattleState(set);
        st.units[0].supply = 8;
        st.units[1].supply = 8;
        passWorthiness(st.units[0]);
        FixedRng rng(40);
        passWorthiness(st.units[0]);
        passDifficultyGate(st.units[0]);
        return resolveAttack(st, 0, 1, unitTypes, weapons, terrFx, transFx, tileInfo, map, rng, nullptr);
    };

    // weapon 501: Range=0 (melee), no prior attackedFromDir log -> kMelee.
    const AttackResult melee = runWithWeapon(501);
    REQUIRE(melee.ok);
    CHECK_FALSE(melee.rearAttack);
    CHECK(melee.dispatch == CombatDispatch::kMelee);

    // weapon 502: Range=1 -> kShortNoReturn.
    const AttackResult shortRange = runWithWeapon(502);
    REQUIRE(shortRange.ok);
    CHECK(shortRange.dispatch == CombatDispatch::kShortNoReturn);

    // weapon 505: Range=5 -> kRangedMutual.
    const AttackResult ranged = runWithWeapon(505);
    REQUIRE(ranged.ok);
    CHECK(ranged.dispatch == CombatDispatch::kRangedMutual);
}

TEST_CASE("resolveAttack: presentation dispatch is kRearAttack when checkRearAttack fires "
          "(melee + rearAttack==true) [RE presentation.h CombatDispatch citation]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9001, 5, 100, 100), makeUnit(2000, 1, 1, 0, 9002, 5, 100, 100)}, unitTypes,
        weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;  // melee
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[1].supply = 8;
    // Pre-mark the OPPOSITE direction into the defender's own log (checkRearAttack's
    // own citation) -- same mechanism checkRearAttack's own dedicated test uses --
    // so this attack registers as a rear attack.
    st.units[1].attackedFromDir.fill(true);

    FixedRng rng(40);
    passWorthiness(st.units[0]);
    passDifficultyGate(st.units[0]);
    const AttackResult r = resolveAttack(st, 0, 1, unitTypes, weapons, terrFx, transFx, tileInfo, map, rng, nullptr);
    REQUIRE(r.ok);
    REQUIRE(r.rearAttack);
    CHECK(r.dispatch == CombatDispatch::kRearAttack);
}

TEST_CASE("resolveAttack: presentation indices/hex snapshots echo attacker/primary-defender "
          "and their pre-combat hexes [RE combat.h AttackResult citation]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, /*hex=*/0, 0, 9001, 5, 100, 100), makeUnit(2000, 1, /*hex=*/1, 0, 9002, 5, 100, 100)},
        unitTypes, weapons);
    set.roster.units[0].weaponId = 502;  // Range=1 -- no return-fire round, keeps this focused
    set.roster.units[1].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;

    FixedRng rng(40);
    passWorthiness(st.units[0]);
    passDifficultyGate(st.units[0]);
    const AttackResult r = resolveAttack(st, /*attackerIdx=*/0, /*targetHexId=*/1, unitTypes, weapons, terrFx,
                                         transFx, tileInfo, map, rng, nullptr);
    REQUIRE(r.ok);
    CHECK(r.attackerIdx == 0);
    CHECK(r.defenderIdx == 1);
    CHECK(r.attackerHexIdAtStart == 0);
    CHECK(r.defenderHexIdAtStart == 1);
}

TEST_CASE("resolveAttack: an unresolved (rejected) attack leaves every presentation field at its "
          "struct default [RE combat.h AttackResult citation]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9001), makeUnit(1001, 0, 1, 0, 9002)}, unitTypes, weapons);  // both side 0 -- illegal
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    FixedRng rng(40);
    const AttackResult r = resolveAttack(st, 0, 1, unitTypes, weapons, terrFx, transFx, tileInfo, map, rng, nullptr);
    REQUIRE_FALSE(r.ok);
    CHECK(r.dispatch == CombatDispatch::kMelee);  // struct default, never touched
    CHECK(r.attackerIdx == -1);
    CHECK(r.defenderIdx == -1);
    CHECK(r.attackerHexIdAtStart == -1);
    CHECK(r.defenderHexIdAtStart == -1);
    CHECK(r.defenderOutcomeKind == CombatOutcomeKind::kNone);
    CHECK(r.attackerOutcomeKind == CombatOutcomeKind::kNone);
    CHECK(r.defenderRetreatHexId == -1);
}
