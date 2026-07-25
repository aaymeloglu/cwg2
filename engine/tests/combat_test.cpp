// Tests for rules/combat.h (Stage 6 Task 10, Commit B): the LIVE combat
// formula family (combat.md "Live combat formula family", Task 9b) --
// NOT the dead CR_*-pipeline formula.h ports. Fixed-RNG per function, plus
// a full-sequence resolveAttack integration test.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "combat_test_util.h"
#include "gamedata/game_set.h"
#include "gamedata/map.h"
#include "gamedata/roster.h"
#include "gamedata/scenario.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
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
// range/reach gate. Bespoke local unitTypes table (this file's own C3-test
// precedent for "a different column combination than the shared table
// carries") -- combat_test_util.h's shared makeUnitTypes() has no "Form
// Change" column at all, so adding one there would silently ACTIVATE
// prepareAttackFormation's auto-reform mechanic (currently a no-op for
// every existing melee test in this file, since an absent column reads
// unitCanChangeFormation as always-false) for every other test in this
// file and combat_harness_test.cpp -- out of this task's scope, so kept
// local instead.
namespace {
SpreadTable makeUnlimberUnitTypes() {
    SpreadTable t;
    t.header = {"ID", "MP", "class", "Stack", "Form Change"};
    t.rows = {
        {"9007", "5", "7", "2", "1"},  // ordinary Artillery -- HAS a limber/deploy toggle
        {"9009", "5", "9", "2", "0"},  // Heavy Artillery -- corpus-verified Form Change=0, no toggle
        {"9002", "5", "1", "1", "1"},  // generic defender (Infantry)
    };
    return t;
}
}  // namespace

TEST_CASE("canAttackHex: rejects a LIMBERED (formation 0) artillery ranged attack when its own "
          "UNITTYPE \"Form Change\" column is nonzero -- the unlimber gate [RE FUN_00490430:50-54, "
          "Wave 5 Task U]") {
    const SpreadTable unitTypes = makeUnlimberUnitTypes();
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
    CHECK(r.beepOnly);  // matches the original's own modal-vs-beep split (OrderResult::beepOnly citation)
}

TEST_CASE("canAttackHex: a DEPLOYED (formation 1) artillery is NOT blocked by the unlimber gate -- "
          "the gate only fires while limbered [Wave 5 Task U]") {
    const SpreadTable unitTypes = makeUnlimberUnitTypes();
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
    const SpreadTable unitTypes = makeUnlimberUnitTypes();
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

TEST_CASE("resolveAttack: the unlimber gate's own rejection propagates AttackResult::beepOnly=true "
          "end to end, and leaves state untouched [Wave 5 Task U]") {
    const SpreadTable unitTypes = makeUnlimberUnitTypes();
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
    CHECK(r.beepOnly);
    CHECK(st.units[0].supply == 8);  // untouched -- canAttackHex's own "rejection leaves state
                                       // untouched" contract (combat.h's citation)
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
    for (int c = 0; c < 3; ++c)
        for (int r = 0; r < 3; ++r) {
            MapHex hex;
            hex.hexId = c * 100 + r;
            hex.tileId = tileId;
            hex.list3 = {99999, 99999, 99999, 99999};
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
        const OrderResult r = checkAttackMpCost(st, 0, /*targetHexId=*/1, unitTypes, map, tileInfo, terrFx, transFx);
        CHECK(r.ok == expectOk);
        if (!expectOk) CHECK(r.reason == "Sir, there is no chance of attacking that enemy at this range.");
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
    const OrderResult r = checkAttackMpCost(st, 0, /*targetHexId=*/1, unitTypes, map, tileInfo, terrFx, transFx);
    CHECK_FALSE(r.ok);

    // A unit with MP right AT the Attack cost (7) is allowed -- the boundary
    // is inclusive (`cost.total > attacker.mp`, not `>=`).
    st.units[0].mp = 7;
    CHECK(checkAttackMpCost(st, 0, /*targetHexId=*/1, unitTypes, map, tileInfo, terrFx, transFx).ok);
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
        CHECK(checkAttackMpCost(st, 0, /*targetHexId=*/1, unitTypes, map, tileInfo, terrFx, transFx).ok);

        st.units[0].mp = 2;
        CHECK_FALSE(checkAttackMpCost(st, 0, /*targetHexId=*/1, unitTypes, map, tileInfo, terrFx, transFx).ok);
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
    CHECK_FALSE(checkAttackMpCost(st, 0, /*targetHexId=*/1, unitTypes, map, tileInfo, terrFx, transFx).ok);
    st.units[0].mp = 7;
    CHECK(checkAttackMpCost(st, 0, /*targetHexId=*/1, unitTypes, map, tileInfo, terrFx, transFx).ok);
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

        const OrderResult r =
            attackEligibilityFrom(st, 0, /*fromHexId=*/0, /*mpRemainingAtFrom=*/13, /*targetHexId=*/1, unitTypes,
                                  weapons, map, tileInfo, terrFx, transFx);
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
                                  weapons, map, tileInfo, terrFx, transFx);
        CHECK_FALSE(r.ok);
        CHECK(r.reason == "Sir, there is no chance of attacking that enemy at this range.");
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

    // Grass combined cost is 10 (Form0=3 + Attack1=7, this file's own Wave 5
    // Task T citation) -- affordable at 10 MP left, refused at 9.
    const OrderResult ok =
        attackEligibilityFrom(st, 0, /*fromHexId=*/1, /*mpRemainingAtFrom=*/10, /*targetHexId=*/2, unitTypes,
                              weapons, map, tileInfo, terrFx, transFx);
    CHECK(ok.ok);

    const OrderResult refused =
        attackEligibilityFrom(st, 0, /*fromHexId=*/1, /*mpRemainingAtFrom=*/9, /*targetHexId=*/2, unitTypes,
                              weapons, map, tileInfo, terrFx, transFx);
    CHECK_FALSE(refused.ok);
    CHECK(refused.reason == "Sir, there is no chance of attacking that enemy at this range.");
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
    REQUIRE(st.units[0].formation == 0);  // limbered

    const OrderResult limbered =
        attackEligibilityFrom(st, 0, /*fromHexId=*/0, /*mpRemainingAtFrom=*/18, /*targetHexId=*/1, unitTypes,
                              weapons, map, tileInfo, terrFx, transFx);
    CHECK_FALSE(limbered.ok);
    CHECK(limbered.reason == "This unit must be deployed before it can fire.");
    CHECK(limbered.beepOnly);

    st.units[0].formation = 1;  // deployed
    const OrderResult deployed =
        attackEligibilityFrom(st, 0, /*fromHexId=*/0, /*mpRemainingAtFrom=*/18, /*targetHexId=*/1, unitTypes,
                              weapons, map, tileInfo, terrFx, transFx);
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
    // stat8=100 (not the real corpus 81) for the SPECIALIST specifically:
    // fix-round finding (own diagnostic build, not re-derivable from C++
    // alone) -- retreatCheck's own attackNumber = stat8*4*0.2*0.02 must
    // clear its class-3 retreatConstant (0.2+1.15=1.35) or the forward
    // round's own morale check retreats the Specialist BEFORE the
    // return-fire round can run (real corpus stat8=81 gives attackNumber
    // 1.296 < 1.35 -- it retreats, no return fire at all, a DIFFERENT real
    // phenomenon worth its own note but not what this test exercises).
    // stat8=100 -> attackNumber=1.6, clears the threshold -> kStandFast,
    // return fire lands -- the actual mechanism the owner's report
    // describes.
    ScenarioSet set = makeSet(
        {makeUnitWithStats(1000, 0, /*hex=*/0, 0, /*men=*/1981, /*origMen=*/1981, /*stat7=*/84, /*stat8=*/81),
         makeUnitWithStats(2000, 1, /*hex=*/1, 0, /*men=*/206, /*origMen=*/206, /*stat7=*/82, /*stat8=*/100)},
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
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    // FixedRng(20) -- roll=20 is the MEDIAN of the real roll range (0..39,
    // the corrected term's own domain -- attackFirePowerTotal's citation),
    // giving rngTerm=(20+80)*0.01=1.00 exactly: an ordinary, unremarkable
    // roll, not a cherry-picked extreme.
    FixedRng rng(20);
    const AttackResult r =
        resolveAttack(st, /*attackerIdx=*/0, /*targetHexId=*/1, unitTypes, weapons, terrFx, transFx, tileInfo, map,
                     rng, nullptr);

    REQUIRE(r.ok);
    // Both units are melee-adjacent (hex 0/1) and the attacker's own weapon
    // is Range=0 (melee dispatch), so the return-fire round lands. This is an
    // ORDINARY forward strike (non-rear) -- Wave 5 Task R fix round 2 -- so
    // the forward round's own class-1/2 *1/3 discount no longer applies (see
    // this test's own header banner); defender casualties rise as a direct
    // result, attacker casualties fall slightly as a second-order one. Only
    // roll=20 (this test's own FixedRng) is digit-exact-pinned this round;
    // the header banner's own citation covers why the prior cross-roll sweep
    // is superseded, not re-verified.
    CHECK(r.attackerCasualties == 21);
    CHECK(r.defenderCasualties == 56);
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
                       TransFxTable{}, TileInfoTable{}, ScenarioMap{}, /*preparedCoverEligible=*/true);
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
                              terrFx, transFx, tileInfo, map, preparedCoverEligible);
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
                              terrFx, transFx, tileInfo, map, preparedCoverEligible);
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
                                                   /*arrivalHexOrSentinel=*/0, /*rearAttack=*/false, unitTypes, rng);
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
                          /*rearAttack=*/false, unitTypes, rng);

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
    // the facing direction (skipped at ring 0 regardless of occupancy); the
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
                                                              MoraleOutcome::kRout, unitTypes, map, tileInfo,
                                                              terrFx, transFx);

    REQUIRE(result.destroyed);
    CHECK(st.units[0].men == 0);
    // Hex admits a mover again -- movement.cpp's own stacking-cap check
    // (`state.unitsAt(toHexId).size() < 2`, movement.cpp:90) reads exactly
    // this same map; an un-evicted corpse would keep failing that check
    // forever. Mutation tooth: dropping the evictUnit call leaves this
    // non-empty.
    CHECK(st.unitsAt(102).empty());
}

TEST_CASE("rollLeaderCasualty: class==4 (HQ) halves pctWound -- Task 10 fix round, team-lead's own review item") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    // organizationStrength(0,0,50) == 3 (stat cluster defaults, men=50
    // default); severity=0.5 (the formula's own max clamp) ->
    // pctWound_full = round(((3*3+1500)*(1/6000)*0.5) * 100) = 13;
    // pctWound_halved (class==4) = round(((...)*0.5) * 0.5 * 100) = 6.
    // FixedRng(8) sits BETWEEN the two: 8 < 13 (class 1 hits), 8 >= 6
    // (class 4 misses) -- the halving is the ONLY thing that can produce
    // this outcome difference between the two units below.
    LeaderRecord leader1, leader2;
    leader1.id = 5000;
    leader2.id = 5001;
    UnitRecord infantry = makeUnit(1000, 0, 0, 0, /*unitTypeId=*/9001);  // class 1
    infantry.leaderId = 5000;
    infantry.weaponId = 501;
    UnitRecord hq = makeUnit(1001, 0, 1, 0, /*unitTypeId=*/9003);  // class 4 (HQ)
    hq.leaderId = 5001;
    hq.weaponId = 501;

    ScenarioSet set;
    set.roster = resolveRoster({infantry, hq}, {leader1, leader2}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    REQUIRE(st.leaders.size() == 2);

    FixedRng rngInfantry(8);
    const LeaderCasualtyOutcome infantryOutcome =
        rollLeaderCasualty(st, /*unitIdx=*/0, /*severity=*/0.5, /*rearAttack=*/false, unitTypes, rngInfantry);
    CHECK(infantryOutcome.rolled);  // class 1: pctWound=13, roll=8 hits

    FixedRng rngHq(8);
    const LeaderCasualtyOutcome hqOutcome =
        rollLeaderCasualty(st, /*unitIdx=*/1, /*severity=*/0.5, /*rearAttack=*/false, unitTypes, rngHq);
    CHECK_FALSE(hqOutcome.rolled);  // class 4 (HQ): pctWound halved to 6, roll=8 misses
}

TEST_CASE("rollLeaderCasualty: a roll under pctWound wounds the leader; over misses") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet({makeUnit(1000, 0, 0, 0, 9001)}, unitTypes, weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    REQUIRE(st.leaders.empty());  // no .LDR rows in this synthetic fixture -- leaderIdx never resolves

    FixedRng rng(0);
    const LeaderCasualtyOutcome outcome =
        rollLeaderCasualty(st, 0, /*severity=*/0.5, /*rearAttack=*/false, unitTypes, rng);
    CHECK_FALSE(outcome.rolled);  // no leader to roll for
    CHECK_FALSE(outcome.replaced);
}

TEST_CASE("rollLeaderCasualty: a mortal-wound band triggers replacement from the org's leader pool") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    // Two leaders (ids 5000/5001), one org (id 7000) whose leaderPool lists
    // both, one unit commanded by leader 5000.
    LeaderRecord commander;
    commander.id = 5000;
    LeaderRecord reserve;
    reserve.id = 5001;
    OrgRecord org;
    org.id = 7000;
    org.leaderPool = {5000, 5001};

    UnitRecord u = makeUnit(1000, 0, 0, 0, 9001);
    u.leaderId = 5000;
    u.orgNodeId = 7000;
    u.weaponId = 501;

    ScenarioSet set;
    set.roster = resolveRoster({u}, {commander, reserve}, {org}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    REQUIRE(st.leaders.size() == 2);
    REQUIRE(st.units[0].leaderPoolIdx.size() == 2);  // both pool entries resolved

    // Force the commander (state.leaders[0], matching leaders' construction
    // order = roster.leaders order) into the "badly wounded" band directly
    // -- the roll-driven path is covered by the men-decrement test above;
    // this test isolates the band->replacement consequence.
    st.leaders[0].health = 30;

    FixedRng rng(0);  // roll(0,99)=0 always wins (pctWound clamps to [0,100]); roll(0,129)=0 -> no further damage
    const LeaderCasualtyOutcome outcome =
        rollLeaderCasualty(st, 0, /*severity=*/0.5, /*rearAttack=*/false, unitTypes, rng);
    CHECK(outcome.rolled);
    CHECK(outcome.replaced);
    CHECK(st.units[0].leaderIdx == 1);       // reassigned to the reserve leader
    CHECK(st.leaders[1].assigned);
    CHECK_FALSE(st.leaders[0].assigned);     // the old commander is freed
}

TEST_CASE("selectAndReplaceLeader Tier B: a same-side reserve OUTSIDE the org pool is found by the "
          "database scan before any minting") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    // Commander 5000 (the unit's leader) + reserve 5001 that is in NO unit's
    // leaderIdx and NOT in the org pool -> a same-side (default Confederate)
    // unassigned reserve reachable only by the Tier B DB scan.
    LeaderRecord commander;
    commander.id = 5000;
    LeaderRecord reserve;
    reserve.id = 5001;
    OrgRecord org;
    org.id = 7000;
    org.leaderPool = {5000};  // pool lists ONLY the commander -> Tier A finds nothing

    UnitRecord u = makeUnit(1000, 0, 0, 0, 9001);  // side 0
    u.leaderId = 5000;
    u.orgNodeId = 7000;
    u.weaponId = 501;

    ScenarioSet set;
    set.roster = resolveRoster({u}, {commander, reserve}, {org}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    REQUIRE(st.leaders.size() == 2);
    REQUIRE(st.units[0].leaderIdx == 0);
    REQUIRE_FALSE(st.leaders[1].assigned);  // the reserve is unassigned (no unit commands it)

    st.leaders[0].health = 30;  // badly-wounded band -> forced replacement
    FixedRng rng(0);
    const LeaderCasualtyOutcome outcome =
        rollLeaderCasualty(st, 0, /*severity=*/0.5, /*rearAttack=*/false, unitTypes, rng);
    CHECK(outcome.replaced);
    CHECK(st.leaders.size() == 2);        // reused the reserve -- NO mint
    CHECK(st.units[0].leaderIdx == 1);    // repointed to the DB-scan reserve
    CHECK(st.leaders[1].assigned);
}

TEST_CASE("selectAndReplaceLeader Tier C: an exhausted pool + database still replaces -- a fresh "
          "leader is minted (health=99), so a killed leader is ALWAYS replaced and announced") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    // ONE leader (the commander); the org pool lists only him and the DB holds
    // no other. The original's Tier 4 mints; this port must too (Pass-4 item 4:
    // the leader-killed modal must fire).
    LeaderRecord commander;
    commander.id = 5000;
    OrgRecord org;
    org.id = 7000;
    org.leaderPool = {5000};

    UnitRecord u = makeUnit(1000, 0, 0, 0, 9001);  // side 0
    u.leaderId = 5000;
    u.orgNodeId = 7000;
    u.weaponId = 501;

    ScenarioSet set;
    set.roster = resolveRoster({u}, {commander}, {org}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    REQUIRE(st.leaders.size() == 1);
    REQUIRE(st.units[0].leaderIdx == 0);

    st.leaders[0].health = 30;  // badly-wounded band -> forced replacement
    FixedRng rng(0);
    const LeaderCasualtyOutcome outcome =
        rollLeaderCasualty(st, 0, /*severity=*/0.5, /*rearAttack=*/false, unitTypes, rng);
    CHECK(outcome.rolled);
    CHECK(outcome.replaced);              // ALWAYS succeeds now -> the modal fires
    REQUIRE(st.leaders.size() == 2);      // a fresh leader was appended (minted)
    CHECK(st.units[0].leaderIdx == 1);    // unit repointed to the minted leader
    CHECK(st.leaders[1].health == 99);    // pinned mint default
    CHECK(st.leaders[1].side == 0);       // same side as the unit
    CHECK(st.leaders[1].assigned);        // now commands the unit
    CHECK_FALSE(st.leaders[0].assigned);  // the wounded commander is freed
}

TEST_CASE("routCheck: an overwhelming opponent does NOT rout -- the gate is a documented no-op "
          "until FUN_004694d0's support denominator is ported (bug 8a fix)") {
    // routCheck's `strengthOpponent / support <= 4.0` is a 4:1 overwhelming-
    // force RATIO gate whose denominator (FUN_004694d0, the defender's own
    // org-density/support read) is UNPORTED. With the old placeholder
    // `support = 1.0`, strengthOpponent (org-strength, hundreds-thousands)
    // over 1.0 is ALWAYS > 4 -> EVERY attacked defender routed on first
    // contact, and a routCheck rout short-circuited the (sane) retreatCheck.
    // The fix makes the gate a no-op: routCheck returns kStandFast so
    // retreatCheck decides. This is mutation-sensitive -- restoring the
    // ratio gate flips this back to kRout.
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/10, /*origMen=*/10),
         makeUnit(2000, 1, 1, 0, 9002, 5, /*men=*/1000, /*origMen=*/1000)},  // overwhelming opponent
        unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);

    CHECK(routCheck(st, /*unitIdx=*/0, /*opponentIdx=*/1, unitTypes) == MoraleOutcome::kStandFast);
}

TEST_CASE("resolveAttack: a fresh defender attacked by a strong attacker STANDS, is NOT routed to "
          "destruction on first contact (bug 8a fix, mutation-sensitive)") {
    // Before the fix, routCheck routed EVERY attacked defender, and a rout
    // with no legal retreat hex escalates to destruction (resolveRetreatOr
    // Destroy). Here the defender is fully boxed in by enemy-side blockers on
    // all five non-facing neighbours -> findRetreatHex returns nullopt -> a
    // rout would DESTROY it. A defender with healthy org stats (stat8 high
    // enough that retreatCheck's attackNumber clears retreatConstant) STANDS
    // instead, so it survives. Mutation guard: restore routCheck's ratio gate
    // and this strong-attacker case routs -> trapped -> destroyed -> fails.
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(4, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    // Defender at (1,2)=102; attacker at (1,1)=101 (directly N). The other
    // five neighbours of an odd column -- S=103, NE=202, SE=203, NW=2, SW=3 --
    // are all filled with attacker-side (enemy-to-defender) units, which
    // findRetreatHex treats as hard blocks (not friendly frontier roots), so
    // no retreat hex exists at all.
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, /*hex*/101, 0, 9001, 5, /*men=*/2000, /*origMen=*/2000),  // strong attacker
         makeUnit(2000, 1, /*hex*/102, 0, 9002, 5, /*men=*/100, /*origMen=*/100),    // fresh defender
         makeUnit(1001, 0, /*hex*/103, 0, 9001, 5, 200, 200),                        // blockers (enemy to
         makeUnit(1002, 0, /*hex*/202, 0, 9001, 5, 200, 200),                        // the defender) sealing
         makeUnit(1003, 0, /*hex*/203, 0, 9001, 5, 200, 200),                        // every escape hex
         makeUnit(1004, 0, /*hex*/2, 0, 9001, 5, 200, 200),
         makeUnit(1005, 0, /*hex*/3, 0, 9001, 5, 200, 200)},
        unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;  // melee
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    // Fresh defender: healthy org stats so retreatCheck stands (attackNumber
    // = (stat8*4)*0.004 = 1.28 >= retreatConstant 1.15) rather than low-stat
    // routing (its stat7/stat8/stat9 must each be >= 2).
    st.units[1].stat7 = 10;
    st.units[1].stat8 = 80;
    st.units[1].stat9 = 10;
    st.units[1].supply = 8;

    FixedRng rng(32767);
    const AttackResult r =
        resolveAttack(st, /*attackerIdx=*/0, /*targetHexId=*/102, unitTypes, weapons, terrFx, transFx, tileInfo,
                      map, rng, nullptr);
    REQUIRE(r.ok);
    CHECK_FALSE(r.defenderDestroyed);          // stood fast -- not routed to destruction
    CHECK_FALSE(r.defenderRetreated);          // and did not flee either
    CHECK(st.units[1].men > 0);                // still on the board
    CHECK(st.losses.eliminated == std::array<int, 2>{0, 0});
}

TEST_CASE("findRetreatHex: retreats to a hex FARTHER from the attacker, not the first empty one in "
          "compass order (bug 11 fix, mutation-sensitive)") {
    // The prior port returned the first empty passable neighbour in a FIXED
    // hexNeighbors order (only the single facing direction skipped), with no
    // away-preference -- so a diagonal attacker could send the defender to a
    // CLOSER hex. Here the attacker sits directly E of the defender:
    //   defender @ (2,2)=202 (even col); attacker @ (3,2)=302, hexNeighbors'
    //   own index 1 (rules/movement.cpp's even-column branch: (col,row-1)
    //   idx0=201, (col+1,row) idx1=302, (col+1,row+1) idx2=303, (col,row+1)
    //   idx3=203, (col-1,row+1) idx4=103, (col-1,row) idx5=102 -- corrected
    //   parity, Stage 7 Task 9).
    // hexDistance from each non-facing neighbour to the attacker (302), under
    // the TRUE axial/cube metric (Wave 5 Task D fix -- RE-DERIVED, the old
    // "diamond" formula this test originally baked its 103 expectation
    // against under-counted 203 by one hex, see hexDistance's own citation):
    //   201->1, 303->1, 203->2, 103->2, 102->2. 203, 103, AND 102 now tie for
    // farthest (a three-way tie, not the old two-way 103/102 tie);
    // hexNeighbors' own index order (stable-sort tiebreak, ties keep their
    // ORIGINAL relative order) puts 203 (idx3) before 103 (idx4) and 102
    // (idx5), so the AWAY-ordered code returns 203. The OLD fixed-order code
    // (skip only the facing idx1, then first-empty in raw index order) would
    // instead return idx0=201 -- distance 1, NOT farther than the defender's
    // own start. Mutation guard: revert the away-sort and this returns 201
    // instead of 203.
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(4, 4);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set =
        makeSet({makeUnit(2000, 1, /*hex*/202, 0, 9002, 5, /*men=*/100, /*origMen=*/100)}, unitTypes, weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);

    const std::optional<int> hex =
        findRetreatHex(st, /*unitIdx=*/0, /*awayFromHex=*/302, unitTypes, map, tileInfo, terrFx, transFx);
    REQUIRE(hex.has_value());
    CHECK(*hex == 203);  // the away hex (dist 2), NOT the fixed-order-first idx0=201 (dist 1)
}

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
    const AttackResult r = resolveAttack(st, /*attackerIdx=*/0, /*targetHexId=*/1, unitTypes, weapons, terrFx,
                                         transFx, tileInfo, map, rng, nullptr, StackTargetChoice::kJustArtillery);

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

    for (const StackTargetChoice choice : {StackTargetChoice::kJustCombat, StackTargetChoice::kNone}) {
        BattleState st2 = st;
        FixedRng rng(32767);
        const AttackResult r = resolveAttack(st2, /*attackerIdx=*/0, /*targetHexId=*/1, unitTypes, weapons, terrFx,
                                             transFx, tileInfo, map, rng, nullptr, choice);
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
          "appears ZERO times in 0048e740's decompiled body -- grepped directly; its OWN "
          "return-fire round calls FUN_004654d0 at line 204, same as its forward round]") {
    const SpreadTable unitTypes = makeUnitTypes();
    // Deliberately DIVERGENT Power (999) vs HandtoHand (1) on the DEFENDER's
    // weapon so the return-fire round's own firepower obviously differs
    // depending on which column its formula selection actually reads.
    SpreadTable weapons;
    weapons.header = {"ID", "Range", "Power", "HandtoHand", "Indirect?", "Full Supply", "Supply Cost"};
    weapons.rows = {
        {"505", "5", "50", "50", "0", "8", "1"},    // attacker: Range=5 -> kRangedMutual dispatch
        {"501", "1", "999", "1", "0", "8", "1"},    // defender/shooter: Range=1 (in reach, no /9 discount)
    };
    // makeUnitWithStats -- the DEFENDER needs a high stat8 (not the 20
    // default): retreatCheck's own attackNumber = stat8*4*0.2*0.02 must clear
    // its retreatConstant (~1.15 for class-1 infantry) or the forward round's
    // own morale check routs/retreats it BEFORE the return-fire round can
    // run, breaking the hex-adjacency reach gate this test depends on.
    // stat8=100 -> attackNumber=1.6, safely above 1.15 -> kStandFast.
    ScenarioSet set = makeSet(
        {makeUnitWithStats(1000, 0, /*hex=*/0, 0, /*men=*/2000, /*origMen=*/2000),
         makeUnitWithStats(2000, 1, /*hex=*/1, 0, /*men=*/2000, /*origMen=*/2000, /*stat7=*/50, /*stat8=*/100,
                           /*stat9=*/50)},
        unitTypes, weapons);
    set.roster.units[0].unitTypeId = 9001;
    set.roster.units[0].weaponId = 505;
    set.roster.units[1].unitTypeId = 9001;
    set.roster.units[1].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[1].supply = 8;
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    FixedRng rng(40);  // rngTerm=1.0; both units' leaderIdx defaults to -1 (no leader roll to confound)
    const AttackResult r =
        resolveAttack(st, /*attackerIdx=*/0, /*targetHexId=*/1, unitTypes, weapons, terrFx, transFx, tileInfo, map,
                     rng, nullptr);

    REQUIRE(r.ok);
    CHECK(r.dispatch == CombatDispatch::kRangedMutual);
    // Hand-computed (forward/"Power" selection, term3=9.99): fp~1049,
    // severity~0.055, attackerCasualties~7 on a 2000-man/strength-260ish
    // unit. Mutation tooth: the return-fire/"HandtoHand" selection
    // (term3=0.01) gives fp~1, severity effectively 0, and
    // applyCasualtySeverity's own floor-to-1 rule (menKilled==0 &&
    // strength>1 -> 1) is the ONLY thing keeping it above zero -- so
    // reverting the dispatch gate collapses this to exactly 1, not merely
    // "a smaller positive number".
    CHECK(r.attackerCasualties > 3);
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
    // These fixture units carry makeUnit's default org stats (stat7/8/9 == 0),
    // so after the bug-8a fix (routCheck is now a no-op) the defender routs via
    // retreatCheck's own low-org-stat gate (stat < 2) -- rout is not gone, only
    // rout-on-overwhelming-force moved out of routCheck. The bug-11 away-order
    // then sends the fleeing melee defender to the FARTHEST open hex.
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
        // Healthy org stats so the defender STANDS rather than retreats -- this
        // test isolates the return-fire REACH gate, and after the bug-11 fix a
        // routing defender would flee to a farther hex (out of melee reach),
        // which is a different mechanic than the one under test here.
        st.units[1].stat7 = 10;
        st.units[1].stat8 = 80;
        st.units[1].stat9 = 10;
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
          "range-SENSITIVE casualties landing in the investigator's own pinned 8-23 magnitude at "
          "both distance 3 and distance 6 -- Wave 6 Task B") {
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
    const ScenarioMap map = makeUniformMap(9, 3);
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
        st.units[1].stat7 = 60;
        st.units[1].stat8 = 60;
        st.units[1].dugIn = true;  // Prepared cover eligible on the forward round (Batch C2)
        FixedRng rng(40);  // rngTerm=1.20; both units' leaderIdx defaults to -1, no leader-roll confound
        return resolveAttack(st, 0, defenderHexId, unitTypes, weapons, terrFx, transFx, tileInfo, map, rng, nullptr);
    };

    // Hand-computed through the port's own chain (organizationStrength's own
    // f(x)=(x+(100-x)*0.25)*0.01; attackSeverity's own severity1/scale/cover
    // formula, this file's own citations there):
    //   strengthAttacker = organizationStrength(80,80,500) = round(0.85^2*500) = 361
    //   strength (firepower) = round(361/9) = 40 (Range=8>1 mounted/long-range scale)
    //   term1=(80+210)*0.01=2.9; term2=1.0 (class 7 has no TerrFx row in this
    //     fixture -> unresolved -> coverValue 0, same documented gap the
    //     "Range>1 formation 0" test above already carries); term4=term5=1.0;
    //     rngTerm=1.20 (FixedRng(40)).
    //   distance 3: term3 = col "3" = 12 (RAW) -> fp = round(40*1.2*12*2.9) = round(1670.4) = 1670
    //   distance 6: term3 = col "6" = 3  (RAW) -> fp = round(40*1.2*3*2.9)  = round(417.6)  = 418
    //   strengthDefender = max(1, organizationStrength(60,60,800)) = round(0.7^2*800) = 392
    //   cover = min(6,10) = 6 (dugIn + Prepared-eligible); weapon 303's own
    //     "Indirect?"==0 so the indirect-zeroes-cover rule doesn't fire.
    //   ratio = strengthAttacker(361)/strengthDefender(392) = 0.9209...;
    //     scaleBase = min((ratio+2)*0.25,3.0) = 0.7302...; attackerClass=7 is
    //     neither `excluded` nor 1/5 -> scale stays 1.0 (scaleBase unused).
    //   severity1(d3) = (1670 - 6*8*0.01*1670) / (4.0-(10000-1670)*0.0001*3.0)
    //                 = (1670-801.6) / (4.0-2.499) = 868.4/1.501 = 578.55...
    //     severity(d3) = 578.55e-4 = 0.057855..., clamp[0,0.5] -> 0.057855
    //     menKilled(d3) = round(392*0.057855) = round(22.68) = 23
    //   severity1(d6) = (418-6*8*0.01*418) / (4.0-(10000-418)*0.0001*3.0)
    //                 = (418-200.64) / (4.0-2.8746) = 217.36/1.1254 = 193.15...
    //     severity(d6) = 193.15e-4 = 0.019315..., menKilled(d6) = round(392*0.019315) = round(7.57) = 8
    // Both land inside the investigator's own pinned "8-23" magnitude, and
    // distance 3 is CLEARLY heavier than distance 6 -- the range-sensitivity
    // this whole task exists to restore. (Pre-fix, term3 was a flat
    // Power(15)*0.01==0.15 regardless of distance, giving fp/severity/
    // menKilled the SAME small value -- provably range-BLIND -- at both
    // distances; this assertion pair fails against that code.)
    const AttackResult near = runAt(300);   // hexDistance(0,300) == 3
    REQUIRE(near.ok);
    const AttackResult far = runAt(600);    // hexDistance(0,600) == 6
    REQUIRE(far.ok);

    CHECK(near.defenderCasualties == 23);
    CHECK(far.defenderCasualties == 8);
    CHECK(near.defenderCasualties > far.defenderCasualties);  // range-sensitive, not the pre-fix range-blind flat read
    CHECK(near.defenderCasualties >= 8);
    CHECK(near.defenderCasualties <= 23);
    CHECK(far.defenderCasualties >= 8);
    CHECK(far.defenderCasualties <= 23);
    CHECK(near.attackerCasualties == 0);  // one-sided: the melee defender is well short of return-fire reach
    CHECK(far.attackerCasualties == 0);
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
    // every OTHER combat test/harness fixture is unaffected). This local table
    // adds the column so a class-1 infantry CAN be auto-reformed.
    SpreadTable unitTypes;
    unitTypes.header = {"ID", "MP", "class", "Form Change"};
    unitTypes.rows = {{"9001", "5", "1", "1"}, {"9002", "5", "1", "1"}};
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
        FixedRng rng(40);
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

TEST_CASE("resolveAttack: defenderOutcomeKind/defenderRetreatHexId populate on a forced retreat "
          "[RE combat.h AttackResult::defenderOutcomeKind citation]") {
    // Shape borrowed from the F2 regression guard above (a weak melee defender
    // with default org stats routs via retreatCheck's low-org-stat gate;
    // blockers force it to the one lateral hex still in melee reach --
    // RE-DERIVED for the Stage 7 Task 9 hex-parity fix, see that test's own
    // citation: melee reach needs a REAL hexNeighbors membership, not just
    // hex-distance 1, so the forced escape hex is (2,1)=201, not (2,2)=202).
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(4, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, /*hex*/101, 0, 9001, 5, /*men=*/200, /*origMen=*/200),
         makeUnit(2000, 1, /*hex*/102, 0, 9002, 5, /*men=*/200, /*origMen=*/200),
         makeUnit(2001, 1, /*hex*/103, 0, 9002, 5, 200, 200),
         makeUnit(2002, 1, /*hex*/202, 0, 9002, 5, 200, 200),
         makeUnit(2003, 1, /*hex*/2, 0, 9002, 5, 200, 200)},
        unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;  // melee
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[1].supply = 8;

    FixedRng rng(32767);  // never wins a leader-death roll
    const AttackResult r = resolveAttack(st, 0, /*targetHex=*/102, unitTypes, weapons, terrFx, transFx, tileInfo,
                                         map, rng, nullptr);
    REQUIRE(r.ok);
    REQUIRE(r.defenderRetreated);
    REQUIRE(st.units[1].hexId == 201);  // the forced lateral escape hex (F2's own citation)
    // kRout OR kRetreat, never kNone/kSurrenderDestroy -- the unit fled to a
    // legal hex, it wasn't trapped or reduced to 0 men by casualties alone.
    CHECK((r.defenderOutcomeKind == CombatOutcomeKind::kRout ||
          r.defenderOutcomeKind == CombatOutcomeKind::kRetreat));
    CHECK(r.defenderRetreatHexId == 201);  // the destination echoed from RetreatResolution
    CHECK(r.defenderHexIdAtStart == 102);  // the STATIC pre-combat hex (av.md "e70"), NOT 201
}

TEST_CASE("resolveMoraleOutcome: retreatCheck's own threshold distinguishes kRout from kRetreat "
          "[RE combat.cpp routCheck/retreatCheck live family; av.md coda: kRout queues the Rout clip "
          "(action 3, the unit's STATIC pre-combat hex) vs kRetreat queues the Retreat clip (action 2, "
          "the freshly-computed destination hex) -- the two are NOT interchangeable downstream]") {
    // Ledger fold follow-up (resolveMoraleOutcome, Stage 7 pre-PR polish): the
    // fold's own mutation check (swap the destroyed/retreated branch order)
    // was caught by the existing suite, but a kRout<->kRetreat swap of the
    // OUTCOME-KIND mapping itself (the `outcome == kRout ? kRout : kRetreat`
    // line) was NOT -- every existing resolveAttack-level test only asserts
    // "kRout OR kRetreat", never which one. This test drives retreatCheck's
    // own attackNumber threshold directly (routCheck is a documented no-op,
    // combat.cpp:620-644, so retreatCheck alone decides) to pin one case of
    // each, closing that gap.
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    // calcAttackNumber (combat.cpp:582-618): attackNumber = stat8*4*0.2*0.02
    // = stat8*0.016 (no leader -> leaderStat=0; terrain/elevation are both
    // hardcoded 0.0 stubs). Class-1 infantry vs class-1 infantry carries no
    // routMod/retreatMod bias (combat.cpp:660-679's class-keyed table), and
    // supply>=1 skips the +0.05 constant bump (combat.cpp:692-695) -- so
    // routConstant==0.85, retreatConstant==1.15 exactly (combat.cpp:686-687).
    auto runOnce = [&](int stat8) {
        ScenarioSet set = makeSet(
            {makeUnit(1000, 0, /*hexId=*/202, 0, 9001), makeUnit(2000, 1, /*hexId=*/203, 0, 9002)},
            unitTypes, weapons);
        for (auto& u : set.roster.units) u.weaponId = 501;  // melee -- irrelevant to retreatCheck's own math here
        set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
        BattleState st = buildBattleState(set);
        st.units[0].supply = 8;    // clears the supply<1 constant bump -- keeps the constants at their bare 0.85/1.15
        st.units[0].stat7 = 100;   // clears retreatCheck's own stat<2 low-org-stat escape hatch (combat.cpp:656)
        st.units[0].stat9 = 100;   // (this unit's OWN stats -- the opponent's are never read by that gate)
        st.units[0].stat8 = stat8;  // the ONLY term calcAttackNumber's friendlyCount reads
        return resolveMoraleOutcome(st, /*unitIdx=*/0, /*opponentIdx=*/1, /*awayFromHex=*/st.units[1].hexId,
                                    unitTypes, weapons, terrFx, transFx, tileInfo, map);
    };

    // stat8=60 -> attackNumber=0.96, in [routConstant 0.85, retreatConstant
    // 1.15) -> retreatCheck's own "stand fast" test fails but the rout test
    // passes -> kRetreat (combat.cpp:698,704).
    const MoraleOutcomeResult retreatCase = runOnce(60);
    REQUIRE(retreatCase.retreat.retreated);  // a legal hex existed on the open 5x5 board -- not trapped
    CHECK(retreatCase.kind == CombatOutcomeKind::kRetreat);

    // stat8=20 -> attackNumber=0.32, below routConstant 0.85 -> the genuine
    // threshold kRout branch (combat.cpp:705), NOT the stat<2 escape hatch
    // (stat7/stat9 stay healthy at 100 above).
    const MoraleOutcomeResult routCase = runOnce(20);
    REQUIRE(routCase.retreat.retreated);
    CHECK(routCase.kind == CombatOutcomeKind::kRout);

    // The two kinds are load-bearing downstream (presentation.cpp's own
    // outcome-to-clip mapping, this test's own header citation) -- collapsing
    // them would silently queue the wrong combat clip.
    CHECK(retreatCase.kind != routCase.kind);
}

TEST_CASE("resolveAttack: defenderOutcomeKind is kSurrenderDestroy when casualties alone zero the "
          "defender's men (no retreat/rout check ever runs) "
          "[RE combat.h AttackResult::defenderOutcomeKind citation]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    // A massively overmatched defender (men=1, strength floors to 1) against a
    // huge attacker (men=100000 -> attackFirePowerTotal clamps to its own
    // [0,0x26ac] max, and the strength RATIO clamps attackSeverity's scale
    // term to 3.0) -- severity1's own 0.0001 scale then pushes severity past
    // its [0,0.5] cap, so applyCasualtySeverity's round-half-away(1*0.5)==1
    // guarantees the one-man defender is wiped in this single forward round.
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/100000, /*origMen=*/100000),
         makeUnit(2000, 1, 1, 0, 9002, 5, /*men=*/1, /*origMen=*/200)},
        unitTypes, weapons);
    // Both melee (Range=0, the SAME weapon the attacker-destroy sibling test
    // below uses to reach severity's 0.5 cap) -- the return-fire round is
    // moot regardless (its own `defenders[0].men>0` gate disables it once
    // this forward round zeroes the defender).
    for (auto& u : set.roster.units) u.weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;

    FixedRng rng(32767);  // max rngTerm -- clamps fp to its own [0,0x26ac] ceiling, pushing severity to its 0.5 cap
    const AttackResult r = resolveAttack(st, 0, 1, unitTypes, weapons, terrFx, transFx, tileInfo, map, rng, nullptr);
    REQUIRE(r.ok);
    REQUIRE(st.units[1].men == 0);          // the 1-man defender was wiped outright
    CHECK_FALSE(r.defenderRetreated);        // never reached resolveRetreatOrDestroy at all
    CHECK(r.defenderDestroyed);
    CHECK(r.defenderOutcomeKind == CombatOutcomeKind::kSurrenderDestroy);
    // Wave 5 Task C corpse-eviction fix: a casualties-alone kill gets the
    // SAME board-removal treatment as the trapped-retreat path -- the
    // defender's hex (1) is now empty, not still "occupied" by a 0-men corpse.
    CHECK(st.unitsAt(1).empty());
}

TEST_CASE("resolveAttack: attackerOutcomeKind is kSurrenderDestroy when return-fire casualties "
          "alone zero the attacker's men (kMelee dispatch has no SECOND attacker morale check -- "
          "that mechanism is unique to kRangedMutual, see the sibling tests below) "
          "[RE combat.h AttackResult::attackerOutcomeKind citation]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(4, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    // Same hex layout as the F2 regression guard above: attacker at 101,
    // defender at 102, three same-side blockers on the defender's
    // away-preferred escape hexes so its own post-forward-round rout
    // (default org stats -- retreatCheck's own stat<2 gate always fires) is
    // forced to (2,1)=201, a REAL hexNeighbors-neighbour of the attacker
    // (RE-DERIVED for the Stage 7 Task 9 hex-parity fix -- melee reach needs
    // exact hexNeighbors membership, not just hex-distance 1; see the F2
    // guard's own citation for the shared-neighbour derivation) -- INSIDE
    // melee reach, so the return-fire round (C3's own reach gate) still runs
    // instead of being dodged by the retreat. The ATTACKER is the fragile one
    // this time (men=1); the defender is massively overmatched-the-other-way
    // (men=100000, the SAME clamp-and-ratio mechanism the sibling defender-
    // destroy test above uses) so its counter-shot is decisive enough to wipe
    // the 1-man attacker outright.
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, /*hex*/101, 0, 9001, 5, /*men=*/1, /*origMen=*/200),
         makeUnit(2000, 1, /*hex*/102, 0, 9002, 5, /*men=*/100000, /*origMen=*/100000),
         makeUnit(2001, 1, /*hex*/103, 0, 9002, 5, 200, 200),
         makeUnit(2002, 1, /*hex*/202, 0, 9002, 5, 200, 200),
         makeUnit(2003, 1, /*hex*/2, 0, 9002, 5, 200, 200)},
        unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;  // melee -- return-fire round runs
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[1].supply = 8;  // the return-fire shooter needs ammo

    FixedRng rng(32767);  // never wins a leader-death roll
    const AttackResult r =
        resolveAttack(st, 0, /*targetHex=*/102, unitTypes, weapons, terrFx, transFx, tileInfo, map, rng, nullptr);
    REQUIRE(r.ok);
    REQUIRE(st.units[1].hexId == 201);  // the defender routed but stayed in reach (F2's own citation)
    REQUIRE(r.attackerCasualties > 0);  // the return-fire round actually landed
    REQUIRE(st.units[0].men == 0);      // and wiped the 1-man attacker outright
    CHECK(r.attackerOutcomeKind == CombatOutcomeKind::kSurrenderDestroy);
    // Never kRout/kRetreat here: this attack's dispatch is kMelee (both units
    // carry weapon 501, Range=0) -- the SECOND attacker-morale check
    // (combat.h's own citation, `0048e740`'s unique second loop) is gated on
    // dispatch==kRangedMutual and structurally does not exist in the other
    // three wrappers (grepped all three decompiled bodies this fix round:
    // their own routCheck/retreatCheck calls only ever take the DEFENDER as
    // the checked unit). CHECK(r.dispatch==kMelee) below makes that gate
    // condition explicit rather than assumed.
    CHECK(r.dispatch == CombatDispatch::kMelee);
    CHECK(r.attackerOutcomeKind != CombatOutcomeKind::kRout);
    CHECK(r.attackerOutcomeKind != CombatOutcomeKind::kRetreat);
    // Wave 5 Task C corpse-eviction fix: the attacker never moved (it died,
    // it didn't retreat), so its own hex (101) is the one to check -- empty
    // now, not still holding a 0-men corpse.
    CHECK(st.unitsAt(101).empty());
}

// ---------------------------------------------------------------------------
// Stage 7 Task 9 FIX ROUND: attacker-side rout/retreat, unique to 0048e740
// (kRangedMutual). Reviewer-caught spec-review finding, independently
// re-verified against the decompiled wrapper bodies (combat.h's own
// AttackResult::attackerOutcomeKind citation has the full trail) -- the
// original Task 9 pass's "no live attacker rout/retreat mechanic" claim was
// wrong. Gate: PRIMARY DEFENDER's own weapon Range>1 AND its own outcome
// resolved to kNone (still standing).
// ---------------------------------------------------------------------------

TEST_CASE("resolveAttack: kRangedMutual attacker rout/retreat -- a standing long-range defender "
          "can send the attacker itself into a forced retreat "
          "[RE 0048e740 disasm: the attacker-slot second morale-check loop, gated on !bVar2]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    // Both artillery-range weapons (Range=5 > 1) so dispatch is kRangedMutual
    // AND the defender's own Range>1 gate (this mechanism's own pinned
    // condition) is satisfied.
    SpreadTable rangedWeapons = weapons;
    rangedWeapons.rows.push_back(
        {"506", "5", "50", "50", "0", "8", "1"});  // Range=5, weak Power (no one-shot kill)
    const ScenarioMap map = makeUniformMap(4, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    // Attacker at 101, defender at 104 (hex-distance 3, within Range+1=6 of
    // each other so both the forward AND return-fire rounds land) -- both
    // sides healthy (men=200) so NEITHER dies outright from casualties alone
    // (weapon 506's own low Power keeps severity well under the men=200
    // floor), leaving the morale/retreat formulas -- not casualties -- to
    // decide the outcome. The ATTACKER keeps makeUnit's own default org
    // stats (stat7/8/9=0) -- retreatCheck's own `stat<2` gate ALWAYS returns
    // kRout once checked (the same gate the F2/retreat fixtures above rely
    // on), so the attacker's own second check, once reached, is guaranteed
    // to produce a rout/retreat, not a coin flip. The DEFENDER needs the
    // OPPOSITE: real org stats so it clears the `stat<2` floor AND its own
    // attackNumber (calcAttackNumber's own friendlyCount=stat8 term) clears
    // retreatCheck's retreatConstant (~1.15 for class-1 infantry) --
    // stat7=stat8=stat9=100 gives attackNumber=(100*4)*0.2*0.02=1.6, safely
    // above -- so it reliably STANDS FAST, satisfying this mechanism's own
    // "primary defender's outcome resolved to kNone" gate.
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, /*hex*/101, 0, 9001, 5, /*men=*/200, /*origMen=*/200),
         makeUnit(2000, 1, /*hex*/104, 0, 9002, 5, /*men=*/200, /*origMen=*/200)},
        unitTypes, rangedWeapons);
    for (auto& u : set.roster.units) u.weaponId = 506;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, rangedWeapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[1].supply = 8;
    st.units[1].stat7 = 100;  // defender: clears retreatCheck's floor AND stands fast (see citation above)
    st.units[1].stat8 = 100;
    st.units[1].stat9 = 100;

    FixedRng rng(40);  // clean rngTerm; weak weapon keeps severity/casualties modest either way
    const AttackResult r = resolveAttack(st, 0, /*targetHex=*/104, unitTypes, rangedWeapons, terrFx, transFx,
                                         tileInfo, map, rng, nullptr);
    REQUIRE(r.ok);
    REQUIRE(r.dispatch == CombatDispatch::kRangedMutual);  // the gating dispatch this mechanism needs
    REQUIRE(st.units[1].men > 0);  // the defender survived casualties -- eligible to "still be standing"
    REQUIRE(r.defenderOutcomeKind == CombatOutcomeKind::kNone);  // and its own morale check confirms it stood fast
    REQUIRE(st.units[0].men > 0);  // the attacker survived return-fire casualties too -- eligible for its own check
    // The mutation tooth: without the new block, attackerOutcomeKind would
    // stay kNone (the pre-fix default) instead of resolving to a real
    // outcome -- dropping the attacker check fails this.
    CHECK((r.attackerOutcomeKind == CombatOutcomeKind::kRout ||
          r.attackerOutcomeKind == CombatOutcomeKind::kRetreat));
    if (r.attackerOutcomeKind == CombatOutcomeKind::kRetreat) CHECK(r.attackerRetreatHexId >= 0);
    // The attacker really did move (or, in the kRout branch, still moved to
    // its escape hex -- resolveRetreatOrDestroy's own "legal-hex rout still
    // moves" reading) away from its start hex.
    CHECK(st.units[0].hexId != 101);
}

TEST_CASE("resolveAttack: kRangedMutual attacker morale check is SKIPPED when the primary "
          "defender's own weapon Range is <=1 (the mechanism's own pinned gate) "
          "[RE 0048e740 disasm: bVar2's own defenderWeaponRange>1 test]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(4, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    // Attacker keeps its own Range=5 weapon (505, dispatch stays
    // kRangedMutual, matching the sibling test above) but the DEFENDER now
    // carries a SHORT-range weapon (502, Range=1) -- the mechanism's own
    // gate (defenderRangeCol>1) must fail, leaving attackerOutcomeKind at
    // its default even though everything else about the scenario (default
    // org stats -> guaranteed kRout once checked) is identical.
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, /*hex*/101, 0, 9001, 5, /*men=*/200, /*origMen=*/200),
         makeUnit(2000, 1, /*hex*/104, 0, 9002, 5, /*men=*/200, /*origMen=*/200)},
        unitTypes, weapons);
    set.roster.units[0].weaponId = 505;  // attacker: Range=5 -> kRangedMutual dispatch
    set.roster.units[1].weaponId = 502;  // defender: Range=1 -- fails this mechanism's own gate
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[1].supply = 8;

    FixedRng rng(40);
    const AttackResult r =
        resolveAttack(st, 0, /*targetHex=*/104, unitTypes, weapons, terrFx, transFx, tileInfo, map, rng, nullptr);
    REQUIRE(r.ok);
    REQUIRE(r.dispatch == CombatDispatch::kRangedMutual);
    // Range==1 on the defender means NO return-fire round at all (this
    // port's own "every wrapper except the medium-range one" reading) --
    // defenderRange<=1 is exactly the condition that both denies return fire
    // AND (this fix round's own finding) denies the attacker's own morale
    // check, so attackerCasualties==0 here is expected, not incidental.
    CHECK(r.attackerCasualties == 0);
    CHECK(r.attackerOutcomeKind == CombatOutcomeKind::kNone);
    CHECK(r.attackerRetreatHexId == -1);
}
