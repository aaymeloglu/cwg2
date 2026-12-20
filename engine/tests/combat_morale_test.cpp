// Tests for rules/combat.h (Stage 6 Task 10, Commit B): the LIVE combat
// formula family (combat.md "Live combat formula family", Task 9b) --
//
// Split from the original combat_test.cpp (Stage 8 Task 1, ledger 19) by
// topic -- routCheck/resolveMoraleOutcome/findRetreatHex's own rout, retreat, and surrender-destroy outcomes. Pure file-placement move: no assertion or
// title changes relative to the original.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <tuple>
#include <vector>

#include "combat_test_util.h"
#include "rules/abatis_strip.h"
#include "rules/attack_steps.h"
#include "rules/attack_test_seam.h"
#include "rules/battle_state.h"
#include "rules/combat.h"
#include "rules/fire_estimate.h"
#include "rules/orders.h"
#include "rules/retreat.h"
#include "rules/rng.h"
#include "rules/stat_roller.h"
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
// Stage 8 W1-A gap 3 fix round (spec-review correction): routCheck's own
// FUN_004677a0-based pre-checks are the PRIMARY gate, not an unmodeled
// refinement layered after the ratio -- control reaches the 4:1
// overwhelming-force ratio ONLY once a unit's own stat7 AND stat8 have
// BOTH already fallen below a leader-derived `breakPoint` AND a combined
// leader+stat9+deficit score stays <= 89 (combat.cpp's own routCheck
// citation has the full derivation). No leader (leaderInfluenceValue=1.0,
// 0044aed0's clamp) gives breakPoint=round((200-1)*0.2-10)=30 -- every test below that needs
// to actually REACH the ratio keeps the checked unit's stat7/stat8 at 10
// (comfortably under 30) unless the test is specifically about the
// pre-checks themselves.
// ---------------------------------------------------------------------------

TEST_CASE("routCheck: a degraded unit (org stats below its own leader-derived breakpoint) with an "
          "overwhelming opponent (4:1+ org-strength ratio) routs at the ratio gate -- bug 8a gap 3 "
          "closed (W1-A), mutation-sensitive [RE 00463df0:35-50 -- combat_DrlEffectiveStrength(opponent)/"
          "combat_DrlSumTroopsInHex(unit.hex) vs _g_FormulaOutnumberedRoutRatio(4.0)]") {
    // RE-DERIVED (W1-A gap 3): the PRIOR no-op reading (this test's own
    // former title) was correct that the OLD placeholder `support=1.0` made
    // every attack a false rout -- but the FIX isn't "the gate never fires,"
    // it's "the gate fires on its own REAL 4:1 threshold" now that
    // `sumTroopsInHex` (W1-A gap 2's own introduction) provides a genuine
    // denominator. `stat7=stat8=10` (no leader, breakPoint=30) keeps this
    // unit BELOW the pre-checks' own escape threshold, so control reaches
    // the ratio: opponent men=1000 vs this unit's own hex men=100 is a
    // genuine 10:1 mismatch (organizationStrength(50,50,1000)=391 vs
    // organizationStrength(50,50,100)=39 -- OPPONENT's own stat7/8=50 is
    // unrelated to the pre-checks, which only read the CHECKED unit's own
    // stats -- ratio~10.0 > 4.0) -> kRout. Mutation guard: reverting the
    // ratio compare (`> 4.0` -> always false, the old no-op) flips this back
    // to kStandFast.
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/100, /*origMen=*/100),
         makeUnit(2000, 1, 1, 0, 9002, 5, /*men=*/1000, /*origMen=*/1000)},  // overwhelming opponent
        unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].stat7 = 10;
    st.units[0].stat8 = 10;
    st.units[1].stat7 = 50;
    st.units[1].stat8 = 50;

    CHECK(routCheck(st, /*unitIdx=*/0, /*opponentIdx=*/1, unitTypes) == MoraleOutcome::kRout);
}

TEST_CASE("routCheck: a degraded unit facing a COMPARABLE opponent (ratio within 4:1) does NOT rout "
          "[RE 00463df0:46-49 -- same ratio gate, below its own cap]") {
    // Opponent shares the SAME low stat7/8=10 cluster as the checked unit
    // (both below the pre-checks' own breakpoint, so this test isolates the
    // ratio specifically): organizationStrength(10,10,150)=16 vs this unit's
    // own hex support organizationStrength(10,10,100)=11, ratio~1.45 <= 4.0.
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/100, /*origMen=*/100),
         makeUnit(2000, 1, 1, 0, 9002, 5, /*men=*/150, /*origMen=*/150)},  // only 1.5x, not overwhelming
        unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].stat7 = 10;
    st.units[0].stat8 = 10;
    st.units[1].stat7 = 10;
    st.units[1].stat8 = 10;

    CHECK(routCheck(st, /*unitIdx=*/0, /*opponentIdx=*/1, unitTypes) == MoraleOutcome::kStandFast);
}

TEST_CASE("routCheck: naval/fixed unit classes (0xb/0xc) are excluded from the ratio's own ESCAPE, "
          "not from routing -- they rout UNCONDITIONALLY once past the pre-checks, even against a "
          "merely COMPARABLE opponent -- mutation-sensitive "
          "[RE 00463df0:35-50 -- the ratio-based `return 0` escape is reachable ONLY inside the "
          "`class != 0xc && class != 0xb` branch; a naval/fixed unit skips that whole branch and "
          "falls straight through to the unconditional `return 2`]") {
    // BUG FIX (W1-A round 3, spec-review correction): a naive read of
    // `if (class != 0xb && class != 0xc) { ratio; if (ratio<=cap) return
    // standFast; } return rout;` looks like naval/fixed classes are
    // EXEMPTED from routing -- the opposite is true: they're exempted from
    // the ratio's own REPRIEVE. Every other class gets a chance to escape
    // via a favorable ratio; a naval/fixed unit never does, once past the
    // pre-checks. This test uses the SAME fixture as the sibling "COMPARABLE
    // opponent does NOT rout" test directly above (men=150 vs 100, ratio
    // ~1.45, well under the 4:1 cap) -- a normal class would stand fast
    // there (see that test), but a class-11 unit routs anyway despite the
    // IDENTICAL non-overwhelming ratio, proving the exclusion is a routing
    // trap, not a routing exemption. Mutation guard: restoring the OLD
    // (inverted) `return kStandFast` here would flip this back to standing.
    SpreadTable unitTypes = makeUnitTypes();
    unitTypes.rows.push_back({"9099", "5", "11", "1"});  // class 11 (0xb) -- excluded from the ratio's escape
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9099, 5, /*men=*/100, /*origMen=*/100),  // class-11 defender
         makeUnit(2000, 1, 1, 0, 9002, 5, /*men=*/150, /*origMen=*/150)},  // only 1.5x -- NOT overwhelming
        unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].stat7 = 10;  // below the pre-checks' own breakpoint -- reaches the class check
    st.units[0].stat8 = 10;
    st.units[1].stat7 = 10;
    st.units[1].stat8 = 10;

    CHECK(routCheck(st, /*unitIdx=*/0, /*opponentIdx=*/1, unitTypes) == MoraleOutcome::kRout);
}

TEST_CASE("routCheck: a healthy unit escapes via stat7's OWN pre-check alone, standing fast even "
          "against an overwhelming opponent -- mutation-sensitive [RE 00463df0:15,25-27 -- the "
          "FUN_004677a0-based breakPoint compare against stat7]") {
    // With no leader (breakPoint=30, this file's own header citation),
    // stat7=99 alone (stat8 stays at the default 0, deliberately -- only
    // ONE of the two needs to clear the breakpoint, per the real OR-shape:
    // `if stat7>=breakPoint return standFast; if stat8>=breakPoint return
    // standFast`) escapes routCheck ENTIRELY -- the SAME overwhelming
    // opponent (men=1000 vs this unit's own men=100, ratio~10:1) that routs
    // the degraded sibling test above never even reaches the ratio here.
    // Mutation guard: deleting the `stat7 >= breakPoint` early return would
    // let this fall through to the ratio and rout instead.
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/100, /*origMen=*/100),
         makeUnit(2000, 1, 1, 0, 9002, 5, /*men=*/1000, /*origMen=*/1000)},
        unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].stat7 = 99;
    st.units[1].stat7 = 50;  // opponent: strong enough that the ratio is genuinely overwhelming
    st.units[1].stat8 = 50;  // (this unit's OWN stat8 stays at makeUnit's default 0 -- deliberately
                              // below the breakpoint too, so ONLY stat7's own check is exercised)

    CHECK(routCheck(st, /*unitIdx=*/0, /*opponentIdx=*/1, unitTypes) == MoraleOutcome::kStandFast);
}

TEST_CASE("routCheck: a healthy unit escapes via stat8's OWN pre-check alone (stat7 stays below the "
          "breakpoint), standing fast even against an overwhelming opponent -- mutation-sensitive "
          "[RE 00463df0:16,28-30 -- the FUN_004677a0-based breakPoint compare against stat8]") {
    // Mirror of the stat7 sibling test above, with the roles swapped --
    // pins the SECOND pre-check independently (stat7=0, below the
    // breakpoint, so ONLY stat8's own check can save this unit). Mutation
    // guard: deleting the `stat8 >= breakPoint` early return would let this
    // fall through to the ratio and rout instead (the stat7 sibling test's
    // own mutation guard doesn't catch this -- stat7 alone escapes there,
    // this line is never reached).
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/100, /*origMen=*/100),
         makeUnit(2000, 1, 1, 0, 9002, 5, /*men=*/1000, /*origMen=*/1000)},
        unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].stat8 = 99;
    st.units[1].stat7 = 50;
    st.units[1].stat8 = 50;

    CHECK(routCheck(st, /*unitIdx=*/0, /*opponentIdx=*/1, unitTypes) == MoraleOutcome::kStandFast);
}

TEST_CASE("routCheck: a higher-quality leader (real .LDR u8 column, Stage 8 W2-D) LOWERS the "
          "breakpoint, making the SAME fixed org-stat cluster escape via the pre-check where a "
          "leaderless unit would not [RE 00463df0:15-16 + FUN_004677a0's own breakPoint formula; "
          "leaderInfluenceValue now reads real u8 data, combat.h's own citation has the full trail -- "
          "supersedes this test's prior leader-HEALTH-based fixture]") {
    // stat7=stat8=25 held FIXED; only the leader's own real u8 column
    // changes. No leader: breakPoint=round((200-0)*0.2-10)=30 -- 25<30, does
    // NOT escape via the pre-check, falls through to the overwhelming ratio
    // -> kRout. High-u8 leader (u8=99): breakPoint=round((200-99)*0.2-10)=
    // round(20.2-10)=10 -- 25>=10, escapes -> kStandFast. A LOWER breakpoint
    // is easier to clear, so a higher-quality leader protects the unit more,
    // not less -- matching the intuitive reading (good leadership steadies a
    // unit's nerve).
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    auto runOnce = [&](int leaderU8) {
        LeaderRecord commander;
        commander.id = 5000;
        commander.u8 = leaderU8;
        UnitRecord def = makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/100, /*origMen=*/100);
        def.weaponId = 501;
        def.leaderId = 5000;
        UnitRecord opp = makeUnit(2000, 1, 1, 0, 9002, 5, /*men=*/1000, /*origMen=*/1000);
        opp.weaponId = 501;

        ScenarioSet set;
        set.roster = resolveRoster({def, opp}, {commander}, {}, unitTypes, weapons);
        BattleState st = buildBattleState(set);
        st.units[0].stat7 = 25;
        st.units[0].stat8 = 25;
        st.units[1].stat7 = 50;  // opponent: strong enough that the ratio is genuinely overwhelming
        st.units[1].stat8 = 50;
        REQUIRE(st.units[0].leaderIdx == 0);      // [INV] fixture wired: commander assigned
        REQUIRE(st.leaders[0].u8 == leaderU8);    // [INV] buildBattleState copied LeaderRecord::u8 through
        return routCheck(st, /*unitIdx=*/0, /*opponentIdx=*/1, unitTypes);
    };

    CHECK(runOnce(0) == MoraleOutcome::kRout);        // no protection, falls through to the ratio
    CHECK(runOnce(99) == MoraleOutcome::kStandFast);  // high-u8 leader lowers the breakpoint below 25
}

TEST_CASE("routCheck: the combined-score gate can ALSO save a unit from an overwhelming ratio even "
          "when stat7/stat8 both stay below the breakpoint -- mutation-sensitive "
          "[RE 00463df0:17-24,31-34 -- leaderInfluenceValue + stat9 + two clamped deltas vs 89]") {
    // stat7=stat8=29 (no leader, breakPoint=30 -- both just under, so
    // neither pre-check fires on its own). combinedScore = leaderRaw(0) +
    // stat9 + min(29-30,0) + min(29-30,0) = stat9 - 2. A high stat9 (95)
    // pushes combinedScore to 93 > 89 -> escapes via the combined-score gate
    // despite the same overwhelming opponent (men=1000 vs 100) the sibling
    // tests above use. A low stat9 (10) keeps combinedScore at 8 <= 89 ->
    // falls through to the ratio -> kRout. Mutation guard: deleting the
    // `combinedScore > 89` early return collapses the high-stat9 case to
    // kRout too.
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    auto runOnce = [&](int stat9) {
        ScenarioSet set = makeSet(
            {makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/100, /*origMen=*/100),
             makeUnit(2000, 1, 1, 0, 9002, 5, /*men=*/1000, /*origMen=*/1000)},
            unitTypes, weapons);
        for (auto& u : set.roster.units) u.weaponId = 501;
        set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
        BattleState st = buildBattleState(set);
        st.units[0].stat7 = 29;
        st.units[0].stat8 = 29;
        st.units[0].stat9 = stat9;
        st.units[1].stat7 = 50;  // opponent: strong enough that the ratio is genuinely overwhelming
        st.units[1].stat8 = 50;
        return routCheck(st, /*unitIdx=*/0, /*opponentIdx=*/1, unitTypes);
    };

    CHECK(runOnce(95) == MoraleOutcome::kStandFast);  // combinedScore 93 > 89
    CHECK(runOnce(10) == MoraleOutcome::kRout);       // combinedScore 8 <= 89, falls through to the ratio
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
    ScenarioMap map = makeUniformMap(4, 5);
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
         makeUnit(2000, 1, /*hex*/102, 0, 9002, 5, /*men=*/400, /*origMen=*/400),    // fresh defender, 5:1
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
    // Fresh defender: healthy org stats so retreatCheck stands. FIX (W1-A,
    // calcAttackNumber's stat8->stat9 bug): attackNumber's friendlyCount now
    // reads `stat9`, which `refreshUnitMorale` OVERWRITES from stat7/8/10/11
    // (+leaderBlend, -attrition, +terrain) right before this check runs --
    // setting `stat9` directly here no longer has any effect (combat.cpp's
    // own refreshUnitMorale citation). All four feeder stats are maxed at 99
    // (the `.UDT` domain ceiling): this defender is badly outnumbered
    // (100 men vs a 2000-man attacker), the same shape combat_harness_test.cpp's
    // T5 needed maxed stats for (that file's own kHealthy citation has the
    // empirical margin trace) -- a lower value left the post-refresh stat9
    // below retreatConstant's own floor (Wave 3 fix: calcAttackNumber's
    // terrain term is now live too -- attackNumber=(stat9*0.8-terrainTerm)*0.02
    // >= 1.15, a stricter floor than the pre-fix stat9*0.016>=1.15 alone).
    // Stage 16 T2b: the stat decrements are now the fixed f(N, p) (no all-miss FixedRng escape),
    // so the defender pays its terrain and hot-lead losses (99 -> 71/69); 400 men (still 5:1, past
    // the 4:1 ratio gate) keeps the post-attack stat9 above the floor, where 100 men (99 -> 60)
    // retreated.
    st.units[1].stat7 = 99;
    st.units[1].stat8 = 99;
    st.units[1].stat10 = 99;
    st.units[1].stat11 = 99;
    st.units[1].supply = 8;

    FixedRng rng(32767);
    passMeleeLadder(st.units[0]);
    const AttackResult r =
        resolveAttack(st, /*attackerIdx=*/0, /*targetHexId=*/102, {unitTypes, weapons, map, tileInfo, terrFx, transFx},
                      rng, nullptr);
    REQUIRE(r.ok);
    CHECK_FALSE(r.defenderDestroyed);          // stood fast -- not routed to destruction
    CHECK_FALSE(r.defenderRetreated);          // and did not flee either
    CHECK(st.units[1].men > 0);                // still on the board
    CHECK(st.losses.surrendered == std::array<int, 2>{0, 0});
}

TEST_CASE("findRetreatHex: an adjacent attacker E of an even-column defender sends it straight back SW "
          "(0048a490 first probe d+3)") {
    // defender @ (2,2)=202; attacker @ (3,2)=302 = hexNeighbors index 1, so d = 1 and
    // the probes are 103 (d+3), 203 (d+2), 102 (d+4), 303 (d+1), 201 (d+5); direction
    // d (302) is never probed. 5x5: 103 and 203 (row 3) are playable.
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set =
        makeSet({makeUnit(2000, 1, /*hex*/202, 0, 9002, 5, /*men=*/100, /*origMen=*/100)}, unitTypes, weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);

    const std::optional<int> hex =
        findRetreatHex(st, /*unitIdx=*/0, /*awayFromHex=*/302, {unitTypes, weapons, map, tileInfo, terrFx, transFx});
    REQUIRE(hex.has_value());
    CHECK(*hex == 103);
}

TEST_CASE("findRetreatHex: an escape hex holding ONE Stack-compatible friendly (infantry retreating "
          "onto an artillery occupant) is a legal retreat destination, not a hard block (issue #9 fix, "
          "mutation-sensitive) [RE 0048a490 + 004dca30]") {
    // Mover (infantry, Stack=1) at (1,1)=101; awayFromHex=(1,0)=100 (N, d = 0).
    // hexNeighbors(1,1) (odd column): probes S 102, SE 201, SW 1, NE 200, NW 0.
    // 200, 201, 1 and 0 are enemy-held; 102 holds a FRIENDLY artillery occupant
    // (Stack=2, mover's Stack=1 -- different, so stackPairAllowed admits it) and is
    // probed first, so 004dca30 admits it directly. 4x4: 102 (row 2) is playable.
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(4, 4);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, /*hex*/101, 0, 9001, 5, /*men=*/100, /*origMen=*/100),  // mover: infantry
         makeUnit(2000, 0, /*hex*/102, 0, 9007, 5, /*men=*/100, /*origMen=*/100),  // friendly artillery (Stack=2)
         makeUnit(3000, 1, /*hex*/200, 0, 9001, 5, /*men=*/50, /*origMen=*/50),    // enemy hard blocks
         makeUnit(3001, 1, /*hex*/201, 0, 9001, 5, /*men=*/50, /*origMen=*/50),
         makeUnit(3002, 1, /*hex*/1, 0, 9001, 5, /*men=*/50, /*origMen=*/50),
         makeUnit(3003, 1, /*hex*/0, 0, 9001, 5, /*men=*/50, /*origMen=*/50),
         makeUnit(3004, 1, /*hex*/202, 0, 9001, 5, /*men=*/50, /*origMen=*/50),    // seals 102's own neighbours
         makeUnit(3005, 1, /*hex*/2, 0, 9001, 5, /*men=*/50, /*origMen=*/50)},
        unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);

    const std::optional<int> hex =
        findRetreatHex(st, /*unitIdx=*/0, /*awayFromHex=*/100, {unitTypes, weapons, map, tileInfo, terrFx, transFx});
    REQUIRE(hex.has_value());
    CHECK(*hex == 102);
}

TEST_CASE("findRetreatHex: negative twin -- a same-Stack friendly occupant (infantry onto infantry) "
          "still traps, only a Stack-compatible occupant is admitted (issue #9 negative guard) "
          "[RE 0048a490 + 004dca30]") {
    // Identical geometry/blockers to the positive test above, but hex 102
    // holds a friendly INFANTRY unit (Stack=1, same as the mover).
    // stackPairAllowed(1,1) is false, so 102 is not admitted; it is 0048a490's
    // occupancy==1-same-side fallback root. Root 102 (away 101, d = 0) probes
    // S 103 (row 3, not playable on 4x4: skipped), then 202, 2, 201, 1,
    // all enemy-held -- so findRetreatHex returns nullopt (trapped -> destroyed).
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(4, 4);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, /*hex*/101, 0, 9001, 5, /*men=*/100, /*origMen=*/100),  // mover: infantry
         makeUnit(2000, 0, /*hex*/102, 0, 9001, 5, /*men=*/100, /*origMen=*/100),  // friendly infantry (Stack=1, same)
         makeUnit(3000, 1, /*hex*/200, 0, 9001, 5, /*men=*/50, /*origMen=*/50),
         makeUnit(3001, 1, /*hex*/201, 0, 9001, 5, /*men=*/50, /*origMen=*/50),
         makeUnit(3002, 1, /*hex*/1, 0, 9001, 5, /*men=*/50, /*origMen=*/50),
         makeUnit(3003, 1, /*hex*/0, 0, 9001, 5, /*men=*/50, /*origMen=*/50),
         makeUnit(3004, 1, /*hex*/202, 0, 9001, 5, /*men=*/50, /*origMen=*/50),
         makeUnit(3005, 1, /*hex*/2, 0, 9001, 5, /*men=*/50, /*origMen=*/50)},
        unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);

    const std::optional<int> hex =
        findRetreatHex(st, /*unitIdx=*/0, /*awayFromHex=*/100, {unitTypes, weapons, map, tileInfo, terrFx, transFx});
    CHECK_FALSE(hex.has_value());
}

TEST_CASE("findRetreatHex: a Stack-compatible friendly hex is admitted at the same priority as an empty "
          "hex -- 0048a490's gate 004dca30 makes no empty-first distinction (issue #9 ordering pin) "
          "[RE 0048a490 + 004dca30]") {
    // defender @ 202 (even col), attacker @ 302 (d = 1): probes 103, 203, 102, ...
    // 103 holds a Stack-compatible friendly artillery and is probed first, so it
    // wins although 102 is empty and open; 203 is enemy-held for good measure.
    // If the port preferred empty hexes, 102 would win. 5x5: 103 (row 3) is playable.
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet(
        {makeUnit(2000, 1, /*hex*/202, 0, 9002, 5, /*men=*/100, /*origMen=*/100),  // mover
         makeUnit(2001, 0, /*hex*/203, 0, 9001, 5, /*men=*/50, /*origMen=*/50),    // enemy hard block (removes the tie leader)
         makeUnit(2002, 1, /*hex*/103, 0, 9007, 5, /*men=*/50, /*origMen=*/50)},   // friendly artillery, tied 2nd in order
        unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);

    const std::optional<int> hex =
        findRetreatHex(st, /*unitIdx=*/0, /*awayFromHex=*/302, {unitTypes, weapons, map, tileInfo, terrFx, transFx});
    REQUIRE(hex.has_value());
    CHECK(*hex == 103);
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
    ScenarioMap map = makeUniformMap(4, 5);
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
    passMeleeLadder(st.units[0]);
    const AttackResult r = resolveAttack(st, 0, /*targetHex=*/102, {unitTypes, weapons, map, tileInfo, terrFx, transFx},
                                         rng, nullptr);
    REQUIRE(r.ok);
    REQUIRE(r.defenderRetreated);
    REQUIRE(st.units[1].hexId == 201);  // the forced lateral escape hex (F2's own citation)
    // #235: the found branch's 0044d710 move (the melee site); #260: the hex it stepped into.
    CHECK(r.retreatMoves == std::vector<RetreatMove>{RetreatMove{1, {201}}});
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
    // own attackNumber threshold directly to pin one case of each, closing
    // that gap.
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    // calcAttackNumber (attackNumberCore): attackNumber =
    // ((stat9*4 + 1)*0.2 - terrainTerm)*0.02 = stat9*0.016 + 0.004 - terrainTerm*0.02 (no
    // leader -> leaderStat=1, 0044aed0's clamp; elevation stays a hardcoded 0.0 stub, issue #17
    // -- terrain is LIVE as of Wave 3: this fixture's makeUniformTerrFx()
    // class-1 grass row resolves TerrFxRow::morale=+3 at this unit's own
    // hexId 202, so terrainTerm=3 below) -- FIX (W1-A, calcAttackNumber's
    // stat8->stat9 bug): friendlyCount reads `stat9`, not `stat8` (this file's own citation on
    // the fresh-defender-STANDS test above has the full RE trail). This test
    // calls `resolveMoraleOutcome` DIRECTLY, bypassing resolveAttack's own
    // defender loop -- `refreshUnitMorale` (which normally overwrites `stat9`
    // from stat7/8/10/11 right before this check) never runs here, so a
    // directly-set `stat9` is NOT clobbered and drives attackNumber exactly
    // as intended. Class-1 infantry vs class-1 infantry carries no
    // routMod/retreatMod bias (combat.cpp's own class-keyed table), and
    // supply>=1 skips the +0.05 constant bump -- so routConstant==0.85,
    // retreatConstant==1.15 exactly.
    //
    // RE-DERIVED (W1-A gap 2): retreatCheck's own two "well-supported" ratio
    // gates (this file's own citation on retreatCheck's own W1-A gap-2
    // comment) must ALSO fail for a sub-retreatConstant attackNumber to
    // actually retreat/rout -- otherwise the unit stands fast regardless of
    // the band. The opponent needs its OWN comparably-strong stat7/8/men (not
    // makeUnit's default men=50/stat7=8=0) so ratio2 (opponent org-strength
    // vs this unit's own hex support) clears its 0.75 cap -- otherwise a
    // heavily-outmatched default-stat opponent trivially reads as
    // "well-supported" against unit0's own artificially-high stat7/8=100,
    // masking the attackNumber band this test isolates.
    //
    // RE-DERIVED (W1-A gap 3, spec-review correction): `resolveMoraleOutcome`
    // calls `routCheck` FIRST -- but routCheck's own FUN_004677a0-based
    // pre-checks (this file's own routCheck citation has the full trail) are
    // gated on THIS unit's OWN stat7/stat8 vs a leader-derived breakpoint
    // (30 with no leader here), NOT the opponent's strength. unit0's own
    // stat7=stat8=100 (below, needed to clear retreatCheck's OWN direct
    // `stat<2` escape hatch too) ALSO clears routCheck's breakpoint, so
    // routCheck stands fast for BOTH cases below regardless of the
    // opponent's own men/stats -- retreatCheck alone decides, exactly as
    // this test isolates. The opponent's men=100 (not makeUnit's default 50)
    // is still needed for retreatCheck's OWN gap-2 ratio2 gate (immediately
    // above), unrelated to routCheck.
    auto runOnce = [&](int stat9) {
        ScenarioSet set = makeSet(
            {makeUnit(1000, 0, /*hexId=*/202, 0, 9001),
             makeUnit(2000, 1, /*hexId=*/203, 0, 9002, /*movePoints=*/5, /*men=*/100, /*origMen=*/100)},
            unitTypes, weapons);
        for (auto& u : set.roster.units) u.weaponId = 501;  // melee -- irrelevant to retreatCheck's own math here
        set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
        BattleState st = buildBattleState(set);
        st.units[0].supply = 8;    // clears the supply<1 constant bump -- keeps the constants at their bare 0.85/1.15
        st.units[0].stat7 = 100;   // clears retreatCheck's own stat<2 low-org-stat escape hatch
        st.units[0].stat8 = 100;   // (this unit's OWN stats -- the opponent's are never read by that gate)
        st.units[0].stat9 = stat9;  // the ONLY term calcAttackNumber's friendlyCount reads (post-fix)
        st.units[1].stat7 = 100;   // opponent: comparably strong (W1-A gap-2 citation above) -- defeats
        st.units[1].stat8 = 100;   // "well-supported" so the attackNumber band actually decides
        FixedRng rng(50);
        return resolveMoraleOutcome(st, /*unitIdx=*/0, /*opponentIdx=*/1, /*awayFromHex=*/st.units[1].hexId,
                                    {unitTypes, weapons, map, tileInfo, terrFx, transFx}, kBeginnerNoLog, rng);
    };

    // stat9=60 -> attackNumber=(60*0.8-3)*0.02=0.9, in [routConstant 0.85,
    // retreatConstant 1.15) -> retreatCheck's own "stand fast" test fails but
    // the rout test passes -> kRetreat. (Wave 3 fix: 0.9, was 0.96 pre-terrain
    // -- same band either way, so the outcome doesn't move, just the number.)
    const MoraleOutcomeResult retreatCase = runOnce(60);
    REQUIRE(retreatCase.retreat.retreated);  // a legal hex existed on the open 5x5 board -- not trapped
    CHECK(retreatCase.kind == CombatOutcomeKind::kRetreat);

    // stat9=20 -> attackNumber=(20*0.8-3)*0.02=0.26, below routConstant 0.85
    // -> the genuine threshold kRout branch, NOT the stat<2 escape hatch
    // (stat7/stat8 stay healthy at 100 above). (Wave 3 fix: 0.26, was 0.32
    // pre-terrain -- same band either way.)
    const MoraleOutcomeResult routCase = runOnce(20);
    REQUIRE(routCase.retreat.retreated);
    CHECK(routCase.kind == CombatOutcomeKind::kRout);

    // The two kinds are load-bearing downstream (presentation.cpp's own
    // outcome-to-clip mapping, this test's own header citation) -- collapsing
    // them would silently queue the wrong combat clip.
    CHECK(retreatCase.kind != routCase.kind);
}

TEST_CASE("Only a non-routed unit out of supply gets both retreat-check penalties", "[supply67]") {
    const CombatFixture t;
    auto st = healthyCombatModel(t, {{1000, 0, 202, 9001, 501, 200}, {2000, 1, 203, 9001, 501, 200}}).state;
    for (const int outcome : {0, 1, 2}) {
        for (const int supply : {-1, 0, 1}) {
            CAPTURE(outcome, supply);
            st.units[0].outcomeCode = outcome;
            st.units[0].supply = supply;
            const auto thresholds = calcAttackNumberThresholds(st, 0, 1, t.unitTypes, t.weapons, t.terrFx,
                                                               t.transFx, t.tileInfo, t.map);
            const bool raised = supply <= 0 && outcome != 2;
            CHECK(thresholds.routConstant == Catch::Approx(raised ? 0.90 : 0.85));
            CHECK(thresholds.retreatConstant == Catch::Approx(raised ? 1.20 : 1.15));
        }
    }
}

TEST_CASE("calcAttackNumberThresholds [RE]: a resolved TerrFxRow::morale value at the unit's own "
          "hex SUBTRACTS from attackNumber (Wave 3 fix, issue #23 terrain half) -- derived inline "
          "from the pinned combat_DrlCalcAttackNumber formula (combat.md: attackNumber = "
          "((friendlyCount*4+leaderStat)*0.2 - terrainEffects.+0x38 - elevDelta)*0.02), NOT the "
          "hardcoded-0.0 stub it used to be") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TransFxTable transFx = makeUniformTransFx();

    // Two otherwise-IDENTICAL terrain tables for the SAME class-1 unit at the
    // SAME hex -- the only difference is the Morale column (index 16,
    // TERRFX.TXT header) value: 0 (baseline, mirrors an unresolved-terrain
    // hex's own 0-contribution fallback) vs a distinct, nonzero +17 (picked
    // so the expected shift is unambiguous and not confusable with any other
    // fixture in this file).
    auto grassRowWithMorale = [](int morale) {
        return "1\tGrass\t1\t0\tGrass\t0\t1\t3\t0\t3\t0\t1\t0\t-1\t2\t0\t" + std::to_string(morale) +
              "\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tGrass\r\n";
    };
    const std::string zeroTsv = kTerrFxHeader + grassRowWithMorale(0) + grassRowWithMorale(0);
    const std::string penalizedTsv = kTerrFxHeader + grassRowWithMorale(17) + grassRowWithMorale(17);
    const TerrFxTable terrFxZero =
        parseTerrFx(reinterpret_cast<const uint8_t*>(zeroTsv.data()), zeroTsv.size(), "TERRFX.TXT");
    const TerrFxTable terrFxPenalized =
        parseTerrFx(reinterpret_cast<const uint8_t*>(penalizedTsv.data()), penalizedTsv.size(), "TERRFX.TXT");

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hex=*/0, 0, 9001), makeUnit(2000, 1, /*hex=*/1, 0, 9002)},
                              unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].stat9 = 60;  // arbitrary, healthy, non-escape-hatch value -- shared by both computations

    const AttackNumberThresholds baseline =
        calcAttackNumberThresholds(st, 0, 1, unitTypes, weapons, terrFxZero, transFx, tileInfo, map);
    const AttackNumberThresholds penalized =
        calcAttackNumberThresholds(st, 0, 1, unitTypes, weapons, terrFxPenalized, transFx, tileInfo, map);

    // [RE] derived inline from the pinned formula: the ONLY difference
    // between the two terrain tables is Morale=17 vs 0, SUBTRACTED then
    // scaled by 0.02 -- attackNumber must drop by EXACTLY 17*0.02=0.34, no
    // more, no less (isolates this one term from the rest of the formula,
    // which is identical in both calls).
    CHECK(penalized.attackNumber < baseline.attackNumber);
    CHECK(baseline.attackNumber - penalized.attackNumber == Catch::Approx(17.0 * 0.02));
    // routConstant/retreatConstant are class/opponent-keyed, not terrain-keyed
    // -- unaffected by which terrain table was used.
    CHECK(baseline.routConstant == penalized.routConstant);
    CHECK(baseline.retreatConstant == penalized.retreatConstant);
}

TEST_CASE("calcAttackNumberThresholds [RE] fix round (spec-review correction): the terrain term "
          "resolves at the OPPONENT's hex, NOT the unit's own [RE 00464f70:16-28 -- param_3 (unit's "
          "own hex) resolves into local_14/local_8, param_2 (opponent's hex) into local_10/local_c, "
          "and state_BuildTerrainEffects is called with local_10/local_c; both call sites "
          "(00463f20:66-68 retreatCheck, 00464760:45-47 predictBreakOutcome) pass (unitIdx, "
          "opponent's currentHex, unit's own currentHex, ...) in that param order]") {
    // The uniform-terrain test above CAN'T catch a unit-hex/opponent-hex
    // mixup -- every hex on a uniform map resolves to the SAME TerrFxRow, so
    // swapping which unit's hex gets read is invisible there (exactly why
    // this bug survived: every existing fixture before this test was either
    // a uniform synthetic map or a real corpus hex that happened to be
    // Morale=0). This fixture is genuinely NON-uniform: two distinct tile
    // ids, two distinct TerrFxTable rows, two distinct Morale values -- tile
    // 1 (hex 0, the ATTACKER's own hex) resolves Morale=5; tile 2 (hex 100,
    // the OPPONENT's hex) resolves Morale=40. If the code reads the wrong
    // hex, the observed attackNumber matches the WRONG candidate below.
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();

    ScenarioMap map;
    map.info.xsize = 2;
    map.info.ysize = 1;
    map.hexes.resize(2);
    map.hexes[0].hexId = 0;    // col 0, row 0 -- the ATTACKER's own hex
    map.hexes[0].list3 = {99999, 99999, 99999, 99999};
    map.hexes[1].hexId = 100;  // col 1, row 0 -- the OPPONENT's hex
    map.hexes[1].list3 = {99999, 99999, 99999, 99999};

    const std::string tileInfoTsv =
        "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
        "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
        "1\t1\tGrass\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n"
        "2\t2\tHills\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";
    const TileInfoTable tileInfo =
        parseTileInfo(reinterpret_cast<const uint8_t*>(tileInfoTsv.data()), tileInfoTsv.size(), "TILEINFO.TXT");
    setHexTerrain(map.hexes[0], 1, tileInfo);  // tile 1 (Grass): the ATTACKER's hex
    setHexTerrain(map.hexes[1], 2, tileInfo);  // tile 2 (Hills): the OPPONENT's hex

    // TRANSFX.TXT: bitmask 1 -> TerrFx id 1 (Grass), bitmask 2 -> TerrFx id 2
    // (Hills) -- direct, single-bit, tier-1 resolution (terrFxIdsForMask's
    // own citation), same shape makeUniformTransFx() uses for id 1 alone.
    const std::string transFxTsv = kTransFxHeader +
                                  "1\t1\t0\t0\tGrass\t\t\"(Base terrain)\"\r\n"
                                  "2\t2\t0\t0\tHills\t\t\"(Base terrain)\"\r\n";
    const TransFxTable transFx =
        parseTransFx(reinterpret_cast<const uint8_t*>(transFxTsv.data()), transFxTsv.size(), "TRANSFX.TXT");

    auto terrRow = [](int id, int morale) {
        return std::to_string(id) + "\tT" + std::to_string(id) + "\t1\t0\tT" + std::to_string(id) +
              "\t0\t1\t3\t0\t3\t0\t1\t0\t-1\t2\t0\t" + std::to_string(morale) +
              "\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tT" + std::to_string(id) + "\tT" + std::to_string(id) + "\r\n" +
              std::to_string(id) + "\tT" + std::to_string(id) + "\t1\t1\tT" + std::to_string(id) +
              "\t0\t1\t3\t0\t3\t0\t1\t0\t-1\t2\t0\t" + std::to_string(morale) +
              "\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tT" + std::to_string(id) + "\tT" + std::to_string(id) + "\r\n";
    };
    const std::string terrFxTsv = kTerrFxHeader + terrRow(1, 5) + terrRow(2, 40);
    const TerrFxTable terrFx =
        parseTerrFx(reinterpret_cast<const uint8_t*>(terrFxTsv.data()), terrFxTsv.size(), "TERRFX.TXT");

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hex=*/0, 0, 9001), makeUnit(2000, 1, /*hex=*/100, 0, 9002)},
                              unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].stat9 = 60;  // arbitrary, healthy, non-escape-hatch value

    const AttackNumberThresholds actual =
        calcAttackNumberThresholds(st, /*unitIdx=*/0, /*opponentIdx=*/1, unitTypes, weapons, terrFx, transFx,
                                   tileInfo, map);

    // [RE] both candidates derived inline from the SAME pinned formula
    // (combat.md's FUN_00464f70 pin), differing ONLY in which hex's Morale
    // value feeds the terrain term.
    // The leaderless unit's +0x70 slot reads 1 (0044aed0's [1,99] clamp).
    const double usingUnitOwnHex = ((60.0 * 4.0 + 1.0) * 0.2 - 5.0) * 0.02;    // WRONG (the reverted bug)
    const double usingOpponentHex = ((60.0 * 4.0 + 1.0) * 0.2 - 40.0) * 0.02;  // CORRECT (this fix)
    REQUIRE(usingUnitOwnHex != Catch::Approx(usingOpponentHex));  // sanity: the two candidates must differ
    CHECK(actual.attackNumber == Catch::Approx(usingOpponentHex));
    CHECK(actual.attackNumber != Catch::Approx(usingUnitOwnHex));
}

// ---------------------------------------------------------------------------
// Stage 10 Task 6 (issue #23 elevation half) [RE 00464f70:16-26]: the
// elevation term calcAttackNumber's own citation carried as a hardcoded 0.0
// stub since Wave 3. Raw disasm: `uVar3 = opponent.elevGrid - unit's-own
// .elevGrid` (0 when `param_4==7`, indirectFire); THEN, only if the acting
// unit's weapon "Range" is < 2, `uVar3 = abs(uVar3) * uVar3` -- a
// branchless-abs bit-trick (`(x ^ (x>>31)) - (x>>31)`) multiplied back by
// the UNABSOLUTE `uVar3`, i.e. a signed-magnitude SQUARE, not a plain abs
// (the abs() only ever surfaces multiplied by its own signed input). The
// term is then SUBTRACTED in the existing bracket, same place `terrainTerm`
// already sits. All five fixtures below share one attacker/opponent pair on
// a 3x3 uniform map (hex 0 = the unit's own hex, hex 1 = the opponent's),
// differing only in weapon Range and/or the map's `elevGrid` values -- the
// SAME shared TerrFxRow::morale=3.0 terrain term (makeUniformTerrFx) is
// present in every computation and cancels out of every delta assertion
// below, so no fixture needs to zero it.
namespace {
SpreadTable makeElevationTestWeapons() {
    // makeWeapons()'s existing 501 (Range 0)/502 (Range 1) cover the "short
    // range" (<2) arm; this section's own 503 (Range 2) is the only addition
    // needed to exercise the ">= 2" arm (Task 6's fixture (a)).
    SpreadTable t = makeWeapons();
    t.rows.push_back({"503", "2", "50", "50", "0", "8", "1", "", "", "", "", "", ""});
    return t;
}

// hex 0 = the acting unit's own hex, hex 1 = the opponent's (same layout the
// FIX ROUND test above uses) -- elevGrid defaults to 0 for both on a fresh
// makeUniformMap(3, 3); ownElev/opponentElev override just those two hexes.
ScenarioMap makeElevationTestMap(int ownElev, int opponentElev) {
    ScenarioMap map = makeUniformMap(3, 3);
    map.hexes[0].elevGrid = ownElev;    // hex 0
    map.hexes[1].elevGrid = opponentElev;  // hex 1
    return map;
}

BattleState makeElevationTestState(const SpreadTable& unitTypes, const SpreadTable& weapons, int weaponId) {
    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hex=*/0, 0, 9001), makeUnit(2000, 1, /*hex=*/1, 0, 9002)},
                              unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = weaponId;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].stat9 = 60;  // arbitrary, healthy, non-escape-hatch value -- shared by every fixture below
    return st;
}
}  // namespace

TEST_CASE("calcAttackNumber [RE 00464f70:16-26]: weapon Range >= 2 subtracts the RAW signed "
          "elevation delta (opponent's elevGrid minus the unit's own), no abs applied -- opponent "
          "higher lowers attackNumber") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeElevationTestWeapons();
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    const BattleState st = makeElevationTestState(unitTypes, weapons, /*weaponId=*/503);  // Range=2
    const ScenarioMap flatMap = makeElevationTestMap(0, 0);
    const ScenarioMap elevatedMap = makeElevationTestMap(0, 3);  // opponent 3 higher than own

    const double flat =
        calcAttackNumber(st, 0, 1, unitTypes, weapons, terrFx, transFx, tileInfo, flatMap, /*indirectFire=*/false);
    const double elevated = calcAttackNumber(st, 0, 1, unitTypes, weapons, terrFx, transFx, tileInfo, elevatedMap,
                                             /*indirectFire=*/false);

    // [RE] delta = 3 - 0 = 3; Range>=2 skips the abs*self gate entirely, so
    // the raw signed 3 is subtracted, scaled by the final 0.02 -- a drop of
    // exactly 3*0.02, not 9*0.02 (which the Range<2 gate would give).
    CHECK(flat - elevated == Catch::Approx(3.0 * 0.02));
}

TEST_CASE("calcAttackNumber [RE 00464f70:16-26]: weapon Range < 2 squares the elevation delta "
          "(abs(delta)*delta, signed-magnitude square) before subtracting -- opponent 3 higher than "
          "the unit's own hex drops attackNumber by (|3|*3)*0.02") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeElevationTestWeapons();
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    const BattleState st = makeElevationTestState(unitTypes, weapons, /*weaponId=*/502);  // Range=1
    const ScenarioMap flatMap = makeElevationTestMap(0, 0);
    const ScenarioMap elevatedMap = makeElevationTestMap(0, 3);  // opponent 3 higher than own

    const double flat =
        calcAttackNumber(st, 0, 1, unitTypes, weapons, terrFx, transFx, tileInfo, flatMap, /*indirectFire=*/false);
    const double elevated = calcAttackNumber(st, 0, 1, unitTypes, weapons, terrFx, transFx, tileInfo, elevatedMap,
                                             /*indirectFire=*/false);

    // [RE] delta = 3 - 0 = 3; Range<2 -> abs(3)*3 = 9, subtracted, scaled by
    // 0.02 -- a drop of (|3|*3)*0.02 = 0.18, three times steeper than the
    // Range>=2 case above for the SAME raw delta.
    CHECK(flat - elevated == Catch::Approx((3.0 * 3.0) * 0.02));
}

TEST_CASE("calcAttackNumber [RE 00464f70:16-26]: weapon Range < 2's signed square keeps the SIGN of "
          "the delta -- the unit's own hex 3 higher than the opponent's (delta -3) RAISES "
          "attackNumber, it does not drop it the same way as delta +3 above") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeElevationTestWeapons();
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    const BattleState st = makeElevationTestState(unitTypes, weapons, /*weaponId=*/502);  // Range=1
    const ScenarioMap flatMap = makeElevationTestMap(0, 0);
    const ScenarioMap elevatedMap = makeElevationTestMap(3, 0);  // the unit's OWN hex 3 higher

    const double flat =
        calcAttackNumber(st, 0, 1, unitTypes, weapons, terrFx, transFx, tileInfo, flatMap, /*indirectFire=*/false);
    const double elevated = calcAttackNumber(st, 0, 1, unitTypes, weapons, terrFx, transFx, tileInfo, elevatedMap,
                                             /*indirectFire=*/false);

    // [RE] delta = opponent(0) - own(3) = -3; abs(-3)*(-3) = 3*-3 = -9,
    // subtracted -> -(-9) = +9, scaled by 0.02 -- attackNumber RISES by
    // 0.18 (the signed square preserves sign; a plain abs() would have
    // given the SAME -0.18 drop as the +3 case above, which this
    // distinguishes).
    CHECK(elevated - flat == Catch::Approx((3.0 * 3.0) * 0.02));
}

TEST_CASE("calcAttackNumber [RE 00464f70:16-19]: indirectFire (param_4==7) zeroes the elevation "
          "term outright -- a height difference that would otherwise shift attackNumber has NO "
          "effect once indirectFire is set, regardless of weapon Range") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeElevationTestWeapons();
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    const BattleState st = makeElevationTestState(unitTypes, weapons, /*weaponId=*/502);  // Range=1 (would
                                                                                          // square a real delta)
    const ScenarioMap flatMap = makeElevationTestMap(0, 0);
    const ScenarioMap elevatedMap = makeElevationTestMap(0, 3);  // same height difference as fixture (b)

    const double flatIndirect =
        calcAttackNumber(st, 0, 1, unitTypes, weapons, terrFx, transFx, tileInfo, flatMap, /*indirectFire=*/true);
    const double elevatedIndirect = calcAttackNumber(st, 0, 1, unitTypes, weapons, terrFx, transFx, tileInfo,
                                                      elevatedMap, /*indirectFire=*/true);

    // [RE] param_4==7 skips the elevGrid read/subtract entirely (uVar3 stays
    // 0) -- the elevated and flat maps must agree exactly under indirectFire,
    // even though fixture (b) above shows this SAME height difference is
    // NOT a no-op once indirectFire is false.
    CHECK(elevatedIndirect == Catch::Approx(flatIndirect));
}

TEST_CASE("attemptRally [INV]: the self-as-opponent call (combat.h's own disclosure: "
          "attemptRally passes the unit's OWN index as calcAttackNumber's opponentIdx) makes the "
          "elevation term 0 by construction -- a routed unit on a hill has the same rally "
          "attackNumber as on flat ground, all else equal, because opponent.elevGrid and the "
          "unit's own elevGrid are the SAME hex's value either way") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeElevationTestWeapons();
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hex=*/0, 0, 9001)}, unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 502;  // Range=1 -- would square a real, nonzero delta
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].stat9 = 60;

    const ScenarioMap flatMap = makeElevationTestMap(0, 0);
    ScenarioMap hillMap = makeElevationTestMap(0, 0);
    hillMap.hexes[0].elevGrid = 7;  // the unit's own (and therefore also its self-as-opponent) hex

    const double onFlat =
        calcAttackNumber(st, 0, /*opponentIdx=*/0, unitTypes, weapons, terrFx, transFx, tileInfo, flatMap,
                         /*indirectFire=*/false);
    const double onHill =
        calcAttackNumber(st, 0, /*opponentIdx=*/0, unitTypes, weapons, terrFx, transFx, tileInfo, hillMap,
                         /*indirectFire=*/false);

    CHECK(onHill == Catch::Approx(onFlat));
}

TEST_CASE("resolveMoraleOutcome: BattleUnit::outcomeCode is stamped 2 on a kRout, and "
          "NEVER on a plain kRetreat [RE issue #13 A1 pin: 0048aba0:298-303/0048c510:303,613,663/"
          "0048dee0:171/0048e740:363,393 -- every do_the_combat wrapper gates the roster +0xac write on "
          "outcome==2 (kRout) specifically, with an explicit no-write else arm for outcome==1 (kRetreat)]") {
    // Same fixture/threshold shape as the kRout-vs-kRetreat test directly
    // above (retreatCheck alone decides here -- unit0's own stat7=stat8=100
    // clears routCheck's own leader-derived breakpoint, so routCheck stands
    // fast regardless of stat9, that sibling test's own W1-A gap-3 citation
    // has the full trail) -- reused rather than re-derived, this test's own
    // focus is the outcomeCode side effect, not re-proving the threshold
    // split.
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    // FIX (W1-A, calcAttackNumber's stat8->stat9 bug): friendlyCount now
    // reads `stat9` (this file's own citation on the kRout-vs-kRetreat test
    // above has the full trail); `resolveMoraleOutcome` is called directly
    // here too, so a directly-set `stat9` isn't clobbered by refreshUnitMorale.
    // Opponent needs comparably-strong stats too (the sibling test's own
    // W1-A gap-2 citation) so retreatCheck's "well-supported" ratio gates
    // don't override the attackNumber band this test isolates.
    auto runOnce = [&](int stat9) {
        ScenarioSet set = makeSet(
            {makeUnit(1000, 0, /*hexId=*/202, 0, 9001),
             makeUnit(2000, 1, /*hexId=*/203, 0, 9002, /*movePoints=*/5, /*men=*/100, /*origMen=*/100)},
            unitTypes, weapons);
        for (auto& u : set.roster.units) u.weaponId = 501;
        set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
        BattleState st = buildBattleState(set);
        st.units[0].supply = 8;
        st.units[0].stat7 = 100;
        st.units[0].stat8 = 100;
        st.units[0].stat9 = stat9;
        st.units[1].stat7 = 100;
        st.units[1].stat8 = 100;
        FixedRng rng(50);
        const MoraleOutcomeResult out = resolveMoraleOutcome(
            st, 0, 1, st.units[1].hexId, {unitTypes, weapons, map, tileInfo, terrFx, transFx}, kBeginnerNoLog, rng);
        return std::make_pair(out, st.units[0].outcomeCode);
    };

    // kRetreat (stat9=60): outcomeCode stays at its build-time default (0) --
    // the wrapper's own "else" arm never writes it.
    const auto [retreatOutcome, retreatCode] = runOnce(60);
    REQUIRE(retreatOutcome.kind == CombatOutcomeKind::kRetreat);
    CHECK(retreatCode == 0);

    // kRout (stat9=20): outcomeCode becomes 2 -- the exact field
    // map_renderer.cpp's sprite-cell facing override reads.
    const auto [routOutcome, routCode] = runOnce(20);
    REQUIRE(routOutcome.kind == CombatOutcomeKind::kRout);
    CHECK(routCode == 2);
}

TEST_CASE("resolveAttack: defenderOutcomeKind is kSurrenderDestroy when casualties alone zero the "
          "defender's men (no retreat/rout check ever runs) "
          "[RE combat.h AttackResult::defenderOutcomeKind citation]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioMap map = makeUniformMap(3, 3);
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
    passMeleeLadder(st.units[0]);
    const AttackResult r = resolveAttack(st, 0, 1, {unitTypes, weapons, map, tileInfo, terrFx, transFx}, rng, nullptr);
    REQUIRE(r.ok);
    REQUIRE(st.units[1].men == 0);          // the 1-man defender was wiped outright
    CHECK_FALSE(r.defenderRetreated);        // never reached 00498be0 at all
    CHECK(r.defenderDestroyed);
    CHECK(r.defenderOutcomeKind == CombatOutcomeKind::kSurrenderDestroy);
    // Wave 5 Task C corpse-eviction fix: a casualties-alone kill gets the
    // SAME board-removal treatment as the trapped-retreat path -- the
    // defender's hex (1) holds no 0-men corpse; the held attacker captures the emptied hex (spec B10,
    // Stage 16 T7), so the attacker is its only occupant.
    CHECK(r.captured);
    CHECK(st.unitsAt(1) == std::vector<int>{0});
}

TEST_CASE("resolveAttack: attackerOutcomeKind is kSurrenderDestroy when return-fire casualties "
          "alone zero the attacker's men (kMelee dispatch has no SECOND attacker morale check -- "
          "that mechanism is unique to kRangedMutual, see the sibling tests below) "
          "[RE combat.h AttackResult::attackerOutcomeKind citation]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioMap map = makeUniformMap(4, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    // Attacker at 101, defender at 102 (with three friends around it). Stage 16 T5: 0048aba0's defenders
    // fire first (48ae31..48af5e); the defender has healthy stats, so 00464330 lets it stand and fire at
    // full strength. The ATTACKER is the fragile one (men=1); the defender is massively overmatched-the-
    // other-way (men=100000, the SAME clamp-and-ratio mechanism the sibling defender-destroy test above
    // uses) so its shot is decisive enough to wipe the 1-man attacker outright.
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
    st.units[1].supply = 8;  // the defenders' volley needs ammo
    st.units[1].stat7 = st.units[1].stat8 = st.units[1].stat9 = st.units[1].stat10 = st.units[1].stat11 = 99;
    standInLine(st.units[1]);  // an ordinary melee (not a 00463840 surprise target)

    FixedRng rng(32767);  // never wins a leader-death roll
    passMeleeLadder(st.units[0]);
    const AttackResult r =
        resolveAttack(st, 0, /*targetHex=*/102, {unitTypes, weapons, map, tileInfo, terrFx, transFx}, rng, nullptr);
    REQUIRE(r.ok);
    REQUIRE(r.attackerCasualties > 0);  // the defenders' volley actually landed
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
// Stage 9 Task 9: historyStat accumulator, CR 0x18
// (CR_ATTACKER_UPDATE_HISTORY_STAT). Its one live site is 48c006, in 0048aba0's
// exchange 2 (spec B12): Stage 16 T7 deleted the old exchange-1 site; its tests
// (both wrappers, the -20 floor) are in melee_volley_test.cpp. CR 0x19 (the
// defender echo) has no live dispatch site anywhere -- not ported.
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// Stage 7 Task 9 FIX ROUND: attacker-side rout/retreat, unique to 0048e740
// (kRangedMutual). Reviewer-caught spec-review finding, independently
// re-verified against the decompiled wrapper bodies (combat.h's own
// AttackResult::attackerOutcomeKind citation has the full trail) -- the
// original Task 9 pass's "no live attacker rout/retreat mechanic" claim was
// wrong. Gate: PRIMARY DEFENDER's own weapon Range>1 AND its own outcome
// resolved to kNone (still standing).
// ---------------------------------------------------------------------------

TEST_CASE("resolveAttack: kRangedMutual attacker rout -- a standing long-range defender routs a lone "
          "attacker, which 00498990 keeps on its own hex [RE 0048e740 attacker slot, 00498990 step 1]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    // Both artillery-range weapons (Range=5 > 1) so dispatch is kRangedMutual
    // AND the defender's own Range>1 gate (this mechanism's own pinned
    // condition) is satisfied.
    SpreadTable rangedWeapons = weapons;
    rangedWeapons.rows.push_back(
        {"506", "5", "50", "50", "0", "8", "1"});  // Range=5, weak Power (no one-shot kill)
    ScenarioMap map = makeUniformMap(4, 5);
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
    // OPPOSITE: real org stats so it clears the `stat<2` floor AND stands
    // fast. FIX (W1-A, calcAttackNumber's stat8->stat9 bug): attackNumber's
    // friendlyCount now reads `stat9`, which `refreshUnitMorale` overwrites
    // from stat7/8/10/11 (+leaderBlend, -attrition, +terrain) right before
    // this check -- a directly-set `stat9` alone is NOT enough anymore (this
    // file's own refreshUnitMorale citation). All four feeder stats at 100
    // gives a post-refresh stat9 in the mid-to-high 80s (weightedAvg
    // 0.85*100+0.15=85.15, minimal attrition off this weak weapon, +3
    // terrain) -> attackNumber~1.4, safely above retreatConstant 1.15 -- so
    // it reliably STANDS FAST, satisfying this mechanism's own "primary
    // defender's outcome resolved to kNone" gate.
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, /*hex*/101, 0, 9001, 5, /*men=*/200, /*origMen=*/200),
         makeUnit(2000, 1, /*hex*/104, 0, 9002, 5, /*men=*/200, /*origMen=*/200)},
        unitTypes, rangedWeapons);
    for (auto& u : set.roster.units) u.weaponId = 506;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, rangedWeapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[1].supply = 8;
    st.units[1].stat7 = 100;  // defender: clears retreatCheck's floor AND (post-refresh) stands fast
    st.units[1].stat8 = 100;
    st.units[1].stat9 = 100;  // pre-attack value only -- overwritten by the forward round's own refresh
    st.units[1].stat10 = 100;
    st.units[1].stat11 = 100;
    // 00464e50: attacker stat9 only -- stat7/stat8 stay 0 so retreatCheck's
    // `stat7 < 2` floor still routs the attacker once its own check is reached.
    passWorthiness(st.units[0]);

    FixedRng rng(40);  // clean rngTerm; weak weapon keeps severity/casualties modest either way
    const AttackResult r = resolveAttack(st, 0, /*targetHex=*/104,
                                         {unitTypes, rangedWeapons, map, tileInfo, terrFx, transFx}, rng, nullptr);
    REQUIRE(r.ok);
    REQUIRE(r.dispatch == CombatDispatch::kRangedMutual);  // the gating dispatch this mechanism needs
    REQUIRE(st.units[1].men > 0);  // the defender survived casualties -- eligible to "still be standing"
    REQUIRE(r.defenderOutcomeKind == CombatOutcomeKind::kNone);  // and its own morale check confirms it stood fast
    REQUIRE(st.units[0].men > 0);  // the attacker survived return-fire casualties too -- eligible for its own check
    // The attacker's stat7 0 < 2 makes the check a rout (retreatCheck's floor), and
    // 00498990 keeps a lone attacker on its own hex (Q6, Q8): collapsed, not moved,
    // never destroyed. Dropping the attacker block leaves the kind kNone.
    CHECK(r.attackerOutcomeKind == CombatOutcomeKind::kRout);
    CHECK(r.attackerRetreatHexId == 101);
    CHECK(st.units[0].hexId == 101);
    CHECK(st.units[0].formation == 0);
    CHECK(st.units[0].outcomeCode == 2);
}

namespace {
// The kRangedMutual duel of the case above, generalised: Range-5 weapon 506 on every
// unit, the defender (index 1) with stats 100 so it stands fast, the attacker (index 0)
// with stat9 only (worthiness) unless a case sets more. `partnerHex` >= 0 adds a third,
// side-0 unit there (a stack partner when it is the attacker's hex).
struct RangedDuel {
    SpreadTable unitTypes = makeUnitTypes();
    SpreadTable weapons = makeWeapons();
    ScenarioMap map;
    TileInfoTable tileInfo = makeUniformTileInfo();
    TerrFxTable terrFx = makeUniformTerrFx();
    TransFxTable transFx = makeUniformTransFx();
    BattleState st;

    // Every unit carries `weaponId` (default 506; 502 makes an adjacent attack kShortNoReturn). With
    // `ledDefender`, the defender (units[1]) is led by leader 5000, the commander of org 7000.
    RangedDuel(int cols, int rows, int attackerHex, int defenderHex, int partnerHex = -1, int weaponId = 506,
               bool ledDefender = false)
        : map(makeUniformMap(cols, rows)) {
        weapons.rows.push_back({"506", "5", "50", "50", "0", "8", "1"});  // Range 5, weak Power
        std::vector<UnitRecord> units = {makeUnit(1000, 0, attackerHex, 0, 9001, 5, 200, 200),
                                         makeUnit(2000, 1, defenderHex, 0, 9002, 5, 200, 200)};
        if (partnerHex >= 0) units.push_back(makeUnit(1001, 0, partnerHex, 0, 9001, 5, 200, 200));
        for (auto& u : units) u.weaponId = weaponId;
        std::vector<LeaderRecord> leaders;
        std::vector<OrgRecord> orgs;
        if (ledDefender) {
            LeaderRecord commander;
            commander.id = 5000;
            OrgRecord org;
            org.id = 7000;
            org.leaderId = org.u18 = 5000;
            leaders.push_back(commander);
            orgs.push_back(org);
            units[1].leaderId = 5000;
            units[1].orgNodeId = 7000;
        }
        ScenarioSet set;
        set.roster = resolveRoster(units, leaders, orgs, unitTypes, weapons);
        st = buildBattleState(set);
        for (BattleUnit& u : st.units) u.supply = 8;
        BattleUnit& d = st.units[1];
        d.stat7 = d.stat8 = d.stat9 = d.stat10 = d.stat11 = 100;
        passWorthiness(st.units[0]);
    }
    AttackResult attack(int targetHex, int rollValue = 40) {
        FixedRng rng(rollValue);
        return resolveAttack(st, 0, targetHex, {unitTypes, weapons, map, tileInfo, terrFx, transFx}, rng, nullptr);
    }
};
}  // namespace

TEST_CASE("resolveAttack: a stacked routed kRangedMutual attacker reaches 00498990 step 2 and step 3 with the "
          "defender's hex", "[stage15][relocation]") {
    // Attacker 202 with a partner (own hex refused, occupancy 2), defender 204 at distance
    // 2. stat7 0 routs it (retreatCheck's floor). 204's only neighbour beside 202 is 203.
    SECTION("step 2: the defender-adjacent neighbour 203") {
        RangedDuel f(5, 7, 202, 204, 202);
        const AttackResult r = f.attack(204);
        REQUIRE(r.ok);
        REQUIRE(r.dispatch == CombatDispatch::kRangedMutual);
        REQUIRE(r.defenderOutcomeKind == CombatOutcomeKind::kNone);
        CHECK(r.attackerOutcomeKind == CombatOutcomeKind::kRout);
        CHECK(r.attackerRetreatHexId == 203);
        CHECK(f.st.units[0].hexId == 203);
    }
    SECTION("step 3: 203 and 201 unresolved; the search from 202 away from 204 (d 3) takes d+2 = NW 102") {
        RangedDuel f(5, 7, 202, 204, 202);
        setHexTerrain(hexRef(f.map, 203), -1, f.tileInfo);
        setHexTerrain(hexRef(f.map, 201), -1, f.tileInfo);
        const AttackResult r = f.attack(204);
        REQUIRE(r.ok);
        REQUIRE(r.defenderOutcomeKind == CombatOutcomeKind::kNone);
        CHECK(r.attackerOutcomeKind == CombatOutcomeKind::kRout);
        CHECK(r.attackerRetreatHexId == 102);
        CHECK(f.st.units[0].hexId == 102);
        CHECK(f.st.units[0].outcomeCode == 2);
    }
}

// #210: the per-attack Supply cells through 0048e740 (the ranged loop and its attacker block). RangedDuel's
// 506 has Supply Cost 1 and Full Supply 8; the credit is on each victim's men after the attack's fire.
TEST_CASE("resolveAttack: kRangedMutual credits a routed defender's supply to the Attacker cell (498f0d, then "
          "00497760's 497dad) and a withdrawing attacker's 2 to the Defender cell (498bac)",
          "[stage43][relocation]") {
    SECTION("defender rout: the found branch's 2, then the rest (counter 0)") {
        // Six rows, so 104 is on the original map (rows 0..4) and the retreat's flee flood can leave it (#266).
        RangedDuel f(4, 6, 101, 104);
        BattleUnit& a = f.st.units[0];
        a.stat7 = a.stat8 = a.stat10 = a.stat11 = 100;
        BattleUnit& d = f.st.units[1];
        d.stat7 = d.stat8 = 5;
        d.stat10 = d.stat11 = 0;
        const AttackResult r = f.attack(104);
        REQUIRE(r.ok);
        REQUIRE(r.defenderOutcomeKind == CombatOutcomeKind::kRout);
        // #235: the found branch's 0044d710 move (the ranged site); #260: the hexes it stepped into.
        CHECK(r.retreatMoves == std::vector<RetreatMove>{RetreatMove{1, {204}}});
        const int men = f.st.units[1].men;
        const int credit = men * 2 / 8 + men * 6 / 8;  // supply 8: 2 taken, then 6
        CHECK(f.st.units[1].supply == 0);
        CHECK(r.supplyCaptured == std::array<int, 2>{credit, 0});
        CHECK(f.st.supplyPool == std::array<int, 2>{credit, 0});
        CHECK(f.st.losses.supplyCaptured == std::array<int, 2>{credit, 0});
    }
    SECTION("attacker withdrawal: 2 of the 7 left after the flat -1 (counter 1)") {
        RangedDuel f(4, 5, 101, 104);
        BattleUnit& a = f.st.units[0];
        a.stat7 = 10;
        a.stat8 = 80;
        a.stat10 = a.stat11 = 100;
        const AttackResult r = f.attack(104);
        REQUIRE(r.ok);
        REQUIRE(r.attackerOutcomeKind == CombatOutcomeKind::kRetreat);
        REQUIRE(r.defenderOutcomeKind == CombatOutcomeKind::kNone);
        const int credit = f.st.units[0].men * 2 / 8;
        CHECK(f.st.units[0].supply == 5);
        CHECK(r.supplyCaptured == std::array<int, 2>{0, credit});
        CHECK(f.st.supplyPool == std::array<int, 2>{0, credit});
    }
}

TEST_CASE("resolveAttack: a withdrawing kRangedMutual attacker pays the flat attack cost before 00498990's "
          "withdrawal (48ed75..48ed95 precede 48f4bd)", "[stage15][relocation]") {
    // stat7 10, stat8 80, stat10/11 100 with roll 40: routCheck stands fast and
    // retreatCheck returns kRetreat (slot outcome 1). The flat -1 comes first, then the
    // withdrawal takes min(2, what is left): supplyCost is 1 for every supplied attacker.
    for (const auto& [before, after] : std::vector<std::pair<int, int>>{{5, 2}, {3, 0}, {2, 0}}) {
        INFO("supply before=" << before);
        RangedDuel f(4, 5, 101, 104);
        BattleUnit& a = f.st.units[0];
        a.stat7 = 10;
        a.stat8 = 80;
        a.stat10 = a.stat11 = 100;
        a.supply = before;
        const AttackResult r = f.attack(104);
        REQUIRE(r.ok);
        REQUIRE(r.attackerOutcomeKind == CombatOutcomeKind::kRetreat);
        CHECK(r.supplyCost == 1);
        CHECK(f.st.units[0].supply == after);
    }
    SECTION("supply 1: the check reads the post-cost 0 (#50), whose +0.05 on both thresholds "
            "(46453f..46455f) turns the withdrawal into a rout; no -2 on a rout") {
        // stat7 8 (supply 2 still withdraws): with no return fire the attacker keeps its men (#11).
        RangedDuel f(4, 5, 101, 104);
        BattleUnit& a = f.st.units[0];
        a.stat7 = 8;
        a.stat8 = 80;
        a.stat10 = a.stat11 = 100;
        a.supply = 1;
        const AttackResult r = f.attack(104);
        REQUIRE(r.ok);
        CHECK(r.attackerOutcomeKind == CombatOutcomeKind::kRout);
        CHECK(r.supplyCost == 1);
        CHECK(f.st.units[0].supply == 0);
    }
    SECTION("supply 1: the defender's check reads the post-cost 0 too (00463f20 -> 4641cc -> 4657c8): a "
            "supply-0 shooter's direct fire is 0, so ratio1 no longer leaves the defender unsupported") {
        const auto defenderOutcome = [](int supply) {
            RangedDuel f(4, 5, 101, 104);
            BattleUnit& a = f.st.units[0];
            a.stat7 = a.stat8 = 25;
            a.stat10 = a.stat11 = 99;  // CR 1 setup refreshes stat9 from stat7/8/10/11 (#99): 50 here
            a.supply = supply;
            REQUIRE(stateAtSetup(f.st, {f.unitTypes, f.weapons, f.map, f.tileInfo, f.terrFx, f.transFx}, {0})
                        .units[0].stat9 == 50);
            BattleUnit& d = f.st.units[1];
            d.stat7 = d.stat8 = 50;
            d.stat10 = d.stat11 = 40;
            const AttackResult r = f.attack(104);
            REQUIRE(r.ok);
            return r.defenderOutcomeKind;
        };
        CHECK(defenderOutcome(2) == CombatOutcomeKind::kRout);
        CHECK(defenderOutcome(1) == CombatOutcomeKind::kNone);
    }
    SECTION("supply 1: the forward fire reads the pre-cost supply (48ea16), so it kills as many as supply 2") {
        const auto casualties = [](int supply) {
            RangedDuel f(4, 5, 101, 104);
            f.st.units[0].supply = supply;
            const AttackResult r = f.attack(104);
            REQUIRE(r.ok);
            return r.defenderCasualties;
        };
        CHECK(casualties(1) > 0);
        CHECK(casualties(1) == casualties(2));
    }
    SECTION("supply 0: refused (code 3), nothing charged") {
        RangedDuel f(4, 5, 101, 104);
        f.st.units[0].supply = 0;
        const AttackResult r = f.attack(104);
        CHECK_FALSE(r.ok);
        CHECK(r.supplyCost == 0);
        CHECK(f.st.units[0].supply == 0);
    }
}

namespace {
bool hasRoutHealthRecord(const AttackResult& r, int unitIdx) {
    return std::any_of(r.decrementLog.begin(), r.decrementLog.end(), [&](const DecrementRecord& rec) {
        return rec.unitIdx == unitIdx && rec.source == DecrementSource::kRoutHealth && rec.kind == 6 && rec.stat == 8;
    });
}
}  // namespace

TEST_CASE("resolveAttack: a kRangedMutual routCheck rout stores stat7 <- 1 and rolls 004671a0(unit, 0, 6); a "
          "retreatCheck rout does not (#52: 48f195, 48f2be)", "[stage17][rout-store]") {
    SECTION("defender (48f195): routCheck fires against a strong attacker") {
        RangedDuel f(4, 5, 101, 104);
        BattleUnit& a = f.st.units[0];
        a.stat7 = a.stat8 = a.stat10 = a.stat11 = 100;
        BattleUnit& d = f.st.units[1];
        d.stat7 = d.stat8 = 5;
        d.stat10 = d.stat11 = 0;
        const AttackResult r = f.attack(104);
        REQUIRE(r.ok);
        REQUIRE(r.defenderOutcomeKind == CombatOutcomeKind::kRout);
        CHECK(hasRoutHealthRecord(r, 1));
        CHECK(f.st.units[1].stat7 == 1);
    }
    SECTION("defender: a retreatCheck rout (stat8 < 2 behind a passing stat7 pre-check) keeps stat7") {
        RangedDuel f(4, 5, 101, 104);
        BattleUnit& d = f.st.units[1];
        d.stat8 = 1;
        const AttackResult r = f.attack(104);
        REQUIRE(r.ok);
        REQUIRE(r.defenderOutcomeKind == CombatOutcomeKind::kRout);
        CHECK_FALSE(hasRoutHealthRecord(r, 1));
        CHECK(f.st.units[1].stat7 > 1);
    }
    SECTION("attacker (48f2be): the attacker's routCheck against the standing Range > 1 defender") {
        RangedDuel f(4, 5, 101, 104);
        BattleUnit& a = f.st.units[0];
        a.stat7 = a.stat8 = 5;
        const AttackResult r = f.attack(104);
        REQUIRE(r.ok);
        REQUIRE(r.defenderOutcomeKind == CombatOutcomeKind::kNone);
        REQUIRE(r.attackerOutcomeKind == CombatOutcomeKind::kRout);
        CHECK(hasRoutHealthRecord(r, 0));
        CHECK(f.st.units[0].stat7 == 1);
    }
}

namespace {
// A kRangedMutual attack on a hex holding two defenders, D0 (units[1], the primary) and D1 (units[2]). The
// attacker's org stats sit below its breakpoint, so routCheck's ratio (opponent strength over the
// attacker's hex) decides it: a full-strength opponent routs it, a 20-man one does not.
struct TwoDefenderVolley {
    RangedDuel f{4, 5, 101, 104};
    TwoDefenderVolley(int d0Weapon, int d1Weapon, int d0Men, int d1Men) {
        std::vector<UnitRecord> units = {makeUnit(1000, 0, 101, 0, 9001, 5, 200, 200),
                                         makeUnit(2000, 1, 104, 0, 9002, 5, d0Men, 200),
                                         makeUnit(2001, 1, 104, 0, 9002, 5, d1Men, 200)};
        ScenarioSet set = makeSet(units, f.unitTypes, f.weapons);
        set.roster.units[0].weaponId = 506;
        set.roster.units[1].weaponId = d0Weapon;
        set.roster.units[2].weaponId = d1Weapon;
        set.roster = resolveRoster(set.roster.units, {}, {}, f.unitTypes, f.weapons);
        f.st = buildBattleState(set);
        for (BattleUnit& u : f.st.units) u.supply = 8;
        for (int i : {1, 2}) {
            BattleUnit& d = f.st.units[size_t(i)];
            d.stat7 = d.stat8 = d.stat9 = d.stat10 = d.stat11 = 100;
        }
        BattleUnit& a = f.st.units[0];
        a.stat7 = a.stat8 = 5;
        passWorthiness(a);
    }
};
}  // namespace

TEST_CASE("Ranged fire scores a break by the second defender alone", "[stack328][stack67]") {
    TwoDefenderVolley v(502, 506, 200, 200);
    auto& second = v.f.st.units[2];
    second.stat7 = second.stat8 = second.stat9 = 1;
    const auto pools = v.f.st.moralePool;
    const auto vp = v.f.st.vpAccrued;
    const auto r = v.f.attack(104);
    REQUIRE(r.ok);
    REQUIRE(r.defenderOutcomeKind == CombatOutcomeKind::kNone);
    REQUIRE(r.defenderBreaks.size() == 1);
    CHECK(r.defenderBreaks.front().unitIdx == 2);
    CHECK(r.defenderBreaks.front().kind == CombatOutcomeKind::kRout);
    CHECK(r.defenderBreaks.front().retreatHexId >= 0);
    REQUIRE_FALSE(r.routFlights.empty());
    CHECK(r.defenderBreaks.front().fled == (r.routFlights.front().exit == RoutExit::kFled));

    // The small losses here round the lifetime-ratio term to zero.
    // Only the second slot contributes a rout bonus and penalty.
    REQUIRE(r.attackerOutcomeKind == CombatOutcomeKind::kNone);
    REQUIRE(r.attackerCasualties == 0);
    REQUIRE(r.defenderCasualties < 10);
    REQUIRE(second.men > 0);
    const int gain = r.defenderCasualties + roundHalfAway(second.men * 0.30);
    const int loss = roundHalfAway(r.defenderCasualties * 0.75) + roundHalfAway(second.men * 0.15);
    CHECK(r.attackerMoraleChange == gain);
    CHECK(r.defenderMoraleChange == -loss);
    CHECK(v.f.st.moralePool[0] == pools[0] + gain);
    CHECK(v.f.st.moralePool[1] == pools[1] - loss);
    CHECK(v.f.st.vpAccrued[0] == vp[0] + roundHalfAway(gain * 0.1));
    CHECK(v.f.st.vpAccrued[1] == vp[1] - roundHalfAway(loss * 0.1));
}

TEST_CASE("resolveAttack: the kRangedMutual attacker check runs against the last standing Range > 1 "
          "defender (#53: 48f22c..48f275)", "[stage17][attacker-check]") {
    SECTION("D0 Range 1, D1 Range 5: checked against D1 (full strength), so routCheck routs it. D0 is out of "
            "return reach, so only CR 0x1c at 48f28c replaces the stale stat9 99; with org stats 28, just below "
            "the breakpoint, stat9 99 would put routCheck's combined score over 89 and stand fast") {
        TwoDefenderVolley v(502, 506, 200, 200);
        v.f.st.units[0].stat7 = v.f.st.units[0].stat8 = 28;
        v.f.st.units[0].stat9 = 99;
        const AttackResult r = v.f.attack(104);
        REQUIRE(r.ok);
        REQUIRE(r.dispatch == CombatDispatch::kRangedMutual);
        CHECK(r.attackerOutcomeKind == CombatOutcomeKind::kRout);
        CHECK(hasRoutHealthRecord(r, 0));
    }
    SECTION("D0 Range 5, D1 Range 1: checked against D0") {
        TwoDefenderVolley v(506, 502, 200, 200);
        const AttackResult r = v.f.attack(104);
        REQUIRE(r.ok);
        CHECK(hasRoutHealthRecord(r, 0));
    }
    SECTION("both Range 5: the last one, D1 -- a 20-man D1 does not rout the attacker, a 20-man D0 does not "
            "spare it") {
        TwoDefenderVolley weakLast(506, 506, 200, 20);
        const AttackResult r1 = weakLast.f.attack(104);
        REQUIRE(r1.ok);
        CHECK_FALSE(hasRoutHealthRecord(r1, 0));
        TwoDefenderVolley weakFirst(506, 506, 20, 200);
        const AttackResult r2 = weakFirst.f.attack(104);
        REQUIRE(r2.ok);
        CHECK(hasRoutHealthRecord(r2, 0));
    }
    SECTION("both Range 5, D1 broken (stat8 1: a retreatCheck rout): checked against the standing D0, a 20-man "
            "unit that does not rout the attacker") {
        TwoDefenderVolley v(506, 506, 20, 200);
        v.f.st.units[2].stat8 = 1;
        const AttackResult r = v.f.attack(104);
        REQUIRE(r.ok);
        REQUIRE(v.f.st.units[2].outcomeCode == 2);
        CHECK_FALSE(hasRoutHealthRecord(r, 0));
    }
    SECTION("D0 Range 1, the only Range > 1 defender D1 broken: no attacker check") {
        TwoDefenderVolley v(502, 506, 200, 200);
        v.f.st.units[2].stat8 = 1;
        const AttackResult r = v.f.attack(104);
        REQUIRE(r.ok);
        REQUIRE(v.f.st.units[2].outcomeCode == 2);
        CHECK(v.f.st.units[2].combatCounter == 1);  // L18 keeps the last gun even when it breaks.
        CHECK(r.attackerOutcomeKind == CombatOutcomeKind::kNone);
        CHECK_FALSE(hasRoutHealthRecord(r, 0));
    }
    SECTION("neither Range > 1: no attacker check") {
        TwoDefenderVolley v(502, 502, 200, 200);
        const AttackResult r = v.f.attack(104);
        REQUIRE(r.ok);
        CHECK(r.attackerOutcomeKind == CombatOutcomeKind::kNone);
        CHECK_FALSE(hasRoutHealthRecord(r, 0));
    }
}

TEST_CASE("moraleCheckWithRoutStore hands its difficulty to retreatCheck (ledger: the 0048e740 attacker check's "
          "difficulty survivor)", "[stage17][attacker-check]") {
    // Org stats 30 stand routCheck fast at the 30 breakpoint. Against a 20-man opponent, retreatCheck's
    // ratio1 depends on term1 (fireEstimateBaseTerm: stat9 + 210 at difficulty 0, the leader/stat sum
    // otherwise), so retreatCheck stands the unit fast at difficulty 0 and routs it at 1.
    RangedDuel f(4, 5, 101, 104);
    BattleUnit& a = f.st.units[0];
    a.stat7 = a.stat8 = 30;
    a.stat9 = 10;
    BattleUnit& opp = f.st.units[1];
    opp.men = 20;
    opp.stat7 = opp.stat8 = opp.stat9 = 30;
    const RuleTables t{f.unitTypes, f.weapons, f.map, f.tileInfo, f.terrFx, f.transFx};
    REQUIRE(routCheck(f.st, 0, 1, t.unitTypes) == MoraleOutcome::kStandFast);
    REQUIRE(retreatCheck(f.st, 0, 1, t.unitTypes, t.weapons, t.terrFx, t.transFx, t.tileInfo, t.map, 0) ==
            MoraleOutcome::kStandFast);
    FixedRng rng(40);
    CHECK(moraleCheckWithRoutStore(f.st, 0, 1, t, StatRollInputs{1, 0, nullptr}, rng, false) ==
          MoraleOutcome::kRout);
    CHECK(f.st.units[0].stat7 == 30);  // a retreatCheck rout: no store
}

// ---------------------------------------------------------------------------
// Stage 8 Task 3: per-attack morale refresh (combat_DrlRecomputeUnitMorale,
// issue #16) -- refreshUnitMorale itself, plus the resolveAttack/orders.cpp
// call sites that make attrition able to rout a unit at all (combat.h's own
// citation has the full RE trail).
// ---------------------------------------------------------------------------

TEST_CASE("refreshUnitMorale: defender stat9 is refreshed after taking casualties, to the formula's "
          "OWN result -- not left at its pre-attack value [RE combat_DrlRecomputeUnitMorale/FUN_00467860]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/2000, /*origMen=*/2000),
         makeUnit(2000, 1, 1, 0, 9002, 5, /*men=*/1000, /*origMen=*/1000)},
        unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;  // melee
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[1].supply = 8;
    // Healthy org stats so the defender clears retreatCheck's `stat<2` gate
    // and stands fast (isolates THIS test's own concern -- the refresh
    // itself -- from the rout/retreat mechanics test 3 below exercises).
    // Stage 16 T2b: every decrement now lands (f(N, p)); a 100-man defender
    // at 50s routed (and its found branch refreshed stat9 again), so the
    // defender is 1000 men at 99s.
    st.units[1].stat7 = 99;
    st.units[1].stat8 = 99;
    st.units[1].stat9 = 77;  // an arbitrary PRE-attack value the refresh must overwrite
    st.units[1].stat10 = 99;
    st.units[1].stat11 = 99;
    standInLine(st.units[1]);  // 0048aba0: the defender's terrain pair precedes the attacker's volley

    FixedRng rng(32767);
    passMeleeLadder(st.units[0]);
    const AttackResult r = resolveAttack(st, /*attackerIdx=*/0, /*targetHexId=*/1,
                                         {unitTypes, weapons, map, tileInfo, terrFx, transFx}, rng, nullptr);
    REQUIRE(r.ok);
    REQUIRE(st.units[1].men < 1000);  // casualties actually landed -- the attrition term has real input to move
    REQUIRE(st.units[1].men > 0);    // still alive -- stood fast, not destroyed (isolates the refresh from destroy)
    REQUIRE(r.defenderOutcomeKind == CombatOutcomeKind::kNone);  // stood fast: no found-branch refresh after it

    // Independently recompute the formula's expected result from the SAME
    // post-casualty state, matching refreshUnitMorale's own citation.
    // Stage 8 W2 quality review, ledger item 3: shared re-derivation helper
    // (combat_test_util.h) -- no leader resolves here (leaderBlend defaults
    // to 1.0) and this test's weapon table carries no "Morale effect"
    // column (weaponTerm defaults to 0).
    // The refresh (CR 0x1c after the attacker's volley, 48b2ae) reads the stats after the defender's
    // terrain pair and the volley's hot-lead pair, its first four records; the records after those
    // four lower stat7/stat8 after it (Stage 16 T2b: every decrement
    // lands, f(N, p)), so the expectation is recomputed at the refresh's stats.
    const BattleUnit& def = st.units[1];
    BattleUnit atRefresh = def;
    int defenderRecords = 0;
    for (const DecrementRecord& rec : r.decrementLog) {
        if (rec.unitIdx != 1 || defenderRecords == 4) continue;
        (rec.stat == 7 ? atRefresh.stat7 : atRefresh.stat8) = rec.after;
        ++defenderRecords;
    }
    REQUIRE(defenderRecords == 4);
    // The holding defender's tail store also reads the win and hold credits.
    const int expected = expectedRefreshedMorale(atRefresh, unitTypes, map, tileInfo, terrFx, transFx,
                                                 1.0, 0, def.historyStat);

    CHECK(def.stat9 == expected);
    CHECK(def.stat9 != 77);  // the pre-attack value was NOT left in place
}

TEST_CASE("refreshUnitMorale: the attacker is refreshed too, and the [1,99] clamp bounds hold at "
          "both extremes [RE combat_DrlRecomputeUnitMorale/FUN_00467860's own tail clamp]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    // Low extreme: every stat at its floor and heavy attrition (men << origMen)
    // drives the raw sum deep negative -- the clamp must still floor at 1.
    {
        ScenarioSet set = makeSet(
            {makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/1, /*origMen=*/10000),
             makeUnit(2000, 1, 1, 0, 9002, 5, /*men=*/1, /*origMen=*/1)},
            unitTypes, weapons);
        for (auto& u : set.roster.units) u.weaponId = 501;
        set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
        BattleState st = buildBattleState(set);
        st.units[0].stat7 = st.units[0].stat8 = st.units[0].stat10 = st.units[0].stat11 = 0;
        const int stat9 = refreshUnitMorale(st, /*unitIdx=*/0, {unitTypes, weapons, map, tileInfo, terrFx, transFx});
        CHECK(stat9 == 1);
        CHECK(st.units[0].stat9 == 1);
    }
    // High extreme: an (unrealistically, deliberately) huge stat cluster and
    // NO attrition (men==origMen) drives the raw pre-clamp sum far past 99 --
    // the clamp must still ceiling at 99. Deliberately past the real
    // [1,99] UDT column domain (rather than merely 99 each, which this
    // formula's own coefficients -- summing to 0.85, not 1.0, once
    // leaderBlend's own unresolved-fallback of 1 is folded in -- would NOT
    // by itself clear past 99 for; this proves the clamp itself fires, not a
    // coincidence of realistic inputs).
    {
        ScenarioSet set = makeSet(
            {makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/500, /*origMen=*/500),
             makeUnit(2000, 1, 1, 0, 9002, 5, /*men=*/1, /*origMen=*/1)},
            unitTypes, weapons);
        for (auto& u : set.roster.units) u.weaponId = 501;
        set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
        BattleState st = buildBattleState(set);
        st.units[0].stat7 = st.units[0].stat8 = st.units[0].stat10 = st.units[0].stat11 = 9999;
        const int stat9 = refreshUnitMorale(st, /*unitIdx=*/0, {unitTypes, weapons, map, tileInfo, terrFx, transFx});
        CHECK(stat9 == 99);
        CHECK(st.units[0].stat9 == 99);
    }
}

TEST_CASE("resolveAttack: repeated attrition eventually crosses retreatCheck's own attackNumber "
          "threshold, breaking a previously-standing unit -- W1-A RE-DERIVATION: the fix couples "
          "attackNumber to the SAME attrition-driven stat9 the low-stat escape hatch always read, so "
          "the THRESHOLD path (not just the stat9<2 escape hatch) now answers to attrition (issue #16 "
          "fix, mutation-sensitive) [RE combat.cpp calcAttackNumber's friendlyCount=stat9, "
          "retreatCheck's threshold compare]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioMap map = makeUniformMap(4, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    // RE-DERIVED (W1-A): this test's ORIGINAL premise -- that attrition could
    // only ever break a unit via retreatCheck's `stat7<2||stat8<2||stat9<2`
    // escape hatch, because the pre-fix `calcAttackNumber` read the static,
    // attrition-immune `stat8` -- no longer holds once `friendlyCount` reads
    // `stat9` (this file's own fresh-defender-STANDS test has the RE trail).
    // `stat9` is now the SAME value both the escape hatch AND the threshold
    // compare read, and the threshold's own floor (RE-DERIVED AGAIN, Wave 3
    // fix: calcAttackNumber's terrain term went live -- this fixture's
    // makeUniformTerrFx() class-1 grass row carries TerrFxRow::morale=+3,
    // SUBTRACTED here, so the floor moved from stat9>=71.875 to
    // stat9>=75.625, i.e. integer stat9>=76 to clear retreatConstant 1.15)
    // is still far ABOVE the escape hatch's own floor
    // (stat9<2) -- so a declining stat9 crosses the threshold and
    // retreats/routs the unit LONG before it could ever reach <2. Empirically
    // verified (a throwaway instrumented run of this exact fixture, printing
    // stat9 every round): with a healthy stat7/8/10/11=90 cluster (weighted-
    // stat average ~80, +3 terrain, initial stat9=90 before the first
    // refresh overwrites it), stat9 grinds down roughly 1 point per ~30-40
    // rounds as `men` slides, crossing retreatConstant's own 72-point floor
    // at round 339 (stat9 71 -> defenderRetreated) -- nowhere near the
    // escape hatch's own <2 floor. The escape hatch is not "gone" (a unit
    // with catastrophic org stats to begin with can still reach it), but
    // attrition-driven decline alone now defeats a unit via the ordinary
    // threshold, which is the actually load-bearing behavior issue #16 asked
    // for ("attrition eventually breaks a unit") and a stronger fix outcome
    // than the pre-fix escape-hatch-only path.
    //
    // A large, weak-firepower attacker chips away at a huge defender over many
    // attacks (weapon 501 melee, Power=50 -> modest severity per hit) so `men`
    // slides gradually below `origMen` without ever wiping the defender
    // outright -- the attrition term climbs attack over attack instead of the
    // unit dying in one hit. Hexes 101/102 -- the SAME adjacent pair the F2
    // regression guard above uses on this same 4x5 map.
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, /*hex*/101, 0, 9001, 5, /*men=*/50, /*origMen=*/50),
         makeUnit(2000, 1, /*hex*/102, 0, 9002, 5, /*men=*/1000, /*origMen=*/1000)},
        unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[1].supply = 8;
    st.units[1].stat7 = 90;
    st.units[1].stat8 = 90;
    st.units[1].stat9 = 90;  // initial value -- overwritten by the FIRST attack's own refresh before ever being read
    st.units[1].stat10 = 90;
    st.units[1].stat11 = 90;

    FixedRng rng(777);
    bool stoodFastAtLeastOnce = false;
    bool attritionBrokeTheUnit = false;
    int lastStat9BeforeGate = 100;
    for (int i = 0; i < 2000 && !attritionBrokeTheUnit; ++i) {
        // Fully heal/reset the attacker each round so casualties keep landing
        // -- isolates the defender's OWN morale grind from the attacker ever
        // being destroyed/retreating (or blocked by the `fired` gate) itself
        // (this test's only concern is the defender's stat9 trajectory).
        st.units[0].men = st.units[0].origMen;
        st.units[0].hexId = 101;
        st.units[0].fired = false;
        st.units[0].supply = 8;
        REQUIRE(st.units[1].men > 0);  // defensive: should not happen (attrition, not annihilation)
        // Isolate attrition from accumulated victory and repulse terms.
        st.units[0].historyStat = st.units[1].historyStat = 0;
        lastStat9BeforeGate = st.units[1].stat9;
        passMeleeLadder(st.units[0]);
        const AttackResult r = resolveAttack(st, /*attackerIdx=*/0, /*targetHexId=*/st.units[1].hexId,
                                             {unitTypes, weapons, map, tileInfo, terrFx, transFx}, rng, nullptr);
        REQUIRE(r.ok);
        // `defenderRetreated` (a genuine kRetreat, or a kRout with a legal
        // escape hex -- both go THROUGH resolveMoraleOutcome, i.e. through
        // retreatCheck's own decision) is the unambiguous signal that
        // attrition broke the unit's morale -- unlike `defenderDestroyed`,
        // which could ALSO mean "casualties alone zeroed the defender" (the
        // per-defender loop's own `else` branch, which never calls
        // retreatCheck at all). This open 4x5 board with only these two
        // units always has a legal retreat hex once retreatCheck decides
        // non-kStandFast, so `defenderRetreated` is the expected shape here,
        // not a trapped destroy.
        if (r.defenderRetreated) {
            attritionBrokeTheUnit = true;
        } else {
            REQUIRE_FALSE(r.defenderDestroyed);  // would mean casualties alone killed it -- not this test's mechanism
            stoodFastAtLeastOnce = true;
        }
    }
    // Sudden-collapse shape: the unit stood fast on earlier attacks (attrition
    // takes several hundred hits to grind stat9 down to the threshold), NOT
    // routed from the very first attack.
    CHECK(stoodFastAtLeastOnce);
    // Attrition alone eventually broke the unit -- the mutation tooth: revert
    // the stat8->stat9 fix and `friendlyCount` goes back to the static,
    // attrition-immune stat8 (permanently >=71.875 here), so the threshold
    // path never fires; with these healthy stats the escape hatch (stat9<2)
    // is unreachable within the max attrition term's own -25 floor either --
    // `attritionBrokeTheUnit` would stay false for all 2000 rounds, failing
    // this check.
    CHECK(attritionBrokeTheUnit);
    // The trend was already well underway heading into the deciding attack
    // (not a coincidence of the very first refresh already being below
    // threshold) -- `lastStat9BeforeGate` is the value the PRIOR round's own
    // refresh left in place, read before the deciding round's resolveAttack
    // call runs.
    CHECK(lastStat9BeforeGate < 90);  // moved meaningfully off its healthy starting value
    // The deciding round's own refresh crossed BELOW retreatConstant's own
    // 76-point floor (Wave 3 fix, terrain term now live -- stat9>=76 ->
    // attackNumber=(stat9*0.8-3)*0.02>=1.15 stands; see the terrain-floor
    // re-derivation above) -- demonstrably the ordinary threshold path, not
    // a coincidence -- while staying FAR above the old escape hatch's own <2
    // floor, proving this is genuinely the threshold mechanism and not a
    // mislabeled escape-hatch trip.
    CHECK(st.units[1].stat9 < 76);  // below the Wave-3-corrected floor (was 72 pre-terrain-fix)
    CHECK(st.units[1].stat9 > 2);
}

TEST_CASE("refreshUnitMorale: term-level checks for the non-approximated terms "
          "[RE combat.md's own term table -- attrition arithmetic, TERRFX morale, weighted-stat "
          "average, weapon 'Morale effect' column (Stage 8 W2-E extension)]") {
    const SpreadTable unitTypes = makeUnitTypes();
    // Stage 8 W2-E: extend a LOCAL copy of the shared weapon table with a
    // real "Morale effect" value (WEAPON.TXT column 8) on weapon 501 --
    // scoped to this test only (every other test in this file still uses
    // makeWeapons() as-is; findColumn/cellIntAt fall back to 0 when the
    // column is absent, so this mutation doesn't touch any other test's own
    // expected stat9).
    SpreadTable weapons = makeWeapons();
    weapons.header.push_back("Morale effect");
    for (auto& row : weapons.rows) row.push_back("0");
    weapons.rows[0].back() = "-3";  // weapon 501 (this test's attacker) -- e.g. the Farmer Musket tier
    const ScenarioMap map = makeUniformMap(2, 2);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/60, /*origMen=*/100),
         makeUnit(2000, 1, 1, 0, 9002, 5, /*men=*/1, /*origMen=*/1)},
        unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].stat7 = 40;
    st.units[0].stat8 = 20;
    st.units[0].stat10 = 60;
    st.units[0].stat11 = 80;

    const int stat9 = refreshUnitMorale(st, 0, {unitTypes, weapons, map, tileInfo, terrFx, transFx});

    // Attrition term sanity check (this test's own fixture arithmetic, not
    // the shared helper's concern): round((1.0 - men/origMen) * 25.0) =
    // round((1-0.6)*25) = round(10.0) = 10.
    CHECK(roundHalfAway((1.0 - 0.6) * 25.0) == 10);
    // TERRFX morale term sanity check: the fixture's own Grass row resolves.
    const TerrainEffectSum terrainSum = terrainEffectSum(st.units[0], unitTypes, map, tileInfo, terrFx, transFx,
                                                         st.units[0].hexId, &TerrFxRow::morale);
    REQUIRE(terrainSum.resolved);

    // Stage 8 W2 quality review, ledger item 3: shared re-derivation helper
    // (combat_test_util.h). weaponTerm=-3 (RAW/UNSCALED, no round -- an
    // already-int table value); leaderBlend defaults to 1.0 (no leader
    // resolves).
    const int expected = expectedRefreshedMorale(st.units[0], unitTypes, map, tileInfo, terrFx, transFx,
                                                 /*leaderBlend=*/1.0, /*weaponTerm=*/-3);
    CHECK(stat9 == expected);
    // Mutation guard: dropping the weapon term entirely would land 3 higher.
    CHECK(stat9 != expectedRefreshedMorale(st.units[0], unitTypes, map, tileInfo, terrFx, transFx));
}

TEST_CASE("refreshUnitMorale: weaponTerm reads WEAPON.TXT's real 'Morale effect' column by header "
          "name, unscaled and unrounded -- a -3 weapon lands stat9 exactly 3 lower than an "
          "otherwise-identical 0 weapon (Stage 8 W2-E) [RE loader_ReadWeaponTable (00406960) case 7 "
          "-> weapon record +0x64; combat_DrlRecomputeUnitMorale (00467860)'s own direct add, no "
          "scale/round/gate]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const ScenarioMap map = makeUniformMap(2, 2);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    auto runOnce = [&](int moraleEffect) {
        SpreadTable weapons = makeWeapons();
        weapons.header.push_back("Morale effect");
        for (auto& row : weapons.rows) row.push_back(std::to_string(moraleEffect));

        ScenarioSet set =
            makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/100, /*origMen=*/100)}, unitTypes, weapons);
        set.roster.units[0].weaponId = 501;
        set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
        BattleState st = buildBattleState(set);
        st.units[0].stat7 = 50;
        st.units[0].stat8 = 50;
        st.units[0].stat10 = 50;
        st.units[0].stat11 = 50;
        return refreshUnitMorale(st, 0, {unitTypes, weapons, map, tileInfo, terrFx, transFx});
    };

    const int baseline = runOnce(0);
    const int withNegativeThree = runOnce(-3);
    // Same unit, same stats, ONLY the weapon's own "Morale effect" column
    // differs -- the delta must be EXACTLY -3, unscaled and unrounded (a
    // scaled/rounded reading, e.g. round(-3*0.2), would land -1, not -3).
    CHECK(withNegativeThree == baseline - 3);
    // Mutation guard: zeroing the weapon term (reverting to the old TODO/0
    // stub) would make both calls return the SAME value.
    CHECK(withNegativeThree != baseline);
}

TEST_CASE("refreshUnitMorale: historyTerm reads the real historyStat field, scaled by 0.2 and "
          "rounded -- LIVE (Stage 9 Task 9), no longer the permanent 0.0 approximation "
          "[RE combat.h's own historyTerm citation; 004ea1d8=0.2 raw-PE verified this pass, bytes "
          "9a 99 99 99 99 99 c9 3f]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(2, 2);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    auto runOnce = [&](int historyStat) {
        ScenarioSet set =
            makeSet({makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/100, /*origMen=*/100)}, unitTypes, weapons);
        set.roster.units[0].weaponId = 501;
        set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
        BattleState st = buildBattleState(set);
        st.units[0].stat7 = 50;
        st.units[0].stat8 = 50;
        st.units[0].stat10 = 50;
        st.units[0].stat11 = 50;
        st.units[0].historyStat = historyStat;
        return refreshUnitMorale(st, 0, {unitTypes, weapons, map, tileInfo, terrFx, transFx});
    };

    const int baseline = runOnce(0);
    const int withNegativeTen = runOnce(-10);
    // round(-10*0.2) = round(-2.0) = -2 -- an EXACT delta (a raw/unscaled
    // reading, like the weapon term above, would wrongly land -10).
    CHECK(withNegativeTen == baseline - 2);
    CHECK(roundHalfAway(-10 * 0.2) == -2);
    // Mutation guard: reverting to the old hardcoded-0.0 stub would make
    // both calls return the SAME value.
    CHECK(withNegativeTen != baseline);
}

TEST_CASE("refreshUnitMorale: leaderBlend reads the unit's OWN leader's real u6 column (Stage 8 "
          "W2-D), NOT LeaderState::health -- mutation-sensitive [RE combat.h's own leaderInfluenceValue "
          "citation, the +0x68 slot -> u6 mapping traced from combat_DrlBuildLeaderInfluenceBlock "
          "(0044aed0)'s own straight positional record copy]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(2, 2);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    // u6=40, deliberately far from LeaderState::health's own default (99, .LDR f10)
    // -- if leaderInfluenceValue regressed to reading .health instead of u6,
    // this test's own independent re-derivation (using u6=40) would NOT
    // match the production result (which would then use 99).
    LeaderRecord commander;
    commander.id = 5000;
    commander.u6 = 40;
    UnitRecord def = makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/100, /*origMen=*/100);
    def.weaponId = 501;
    def.leaderId = 5000;

    ScenarioSet set;
    set.roster = resolveRoster({def}, {commander}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].stat7 = 40;
    st.units[0].stat8 = 20;
    st.units[0].stat10 = 60;
    st.units[0].stat11 = 80;
    REQUIRE(st.units[0].leaderIdx == 0);  // [INV] fixture wired: commander assigned
    REQUIRE(st.leaders[0].u6 == 40);      // [INV] buildBattleState copied LeaderRecord::u6 through

    const int stat9 = refreshUnitMorale(st, 0, {unitTypes, weapons, map, tileInfo, terrFx, transFx});

    // origMen==men here (fresh unit, no casualties in this test) ->
    // attritionTerm==0 inside the shared helper below -- sanity-checked via
    // the TerrainEffectSum resolving (the helper's own attrition math is
    // exercised directly by the other three call sites' own fixtures).
    // Stage 8 W2 quality review, ledger item 3: shared re-derivation helper
    // (combat_test_util.h), leaderBlend=40 (real u6) instead of 1.0
    // (no-leader default).
    const TerrainEffectSum terrainSum = terrainEffectSum(st.units[0], unitTypes, map, tileInfo, terrFx, transFx,
                                                         st.units[0].hexId, &TerrFxRow::morale);
    REQUIRE(terrainSum.resolved);
    const int expected = expectedRefreshedMorale(st.units[0], unitTypes, map, tileInfo, terrFx, transFx,
                                                 /*leaderBlend=*/40.0);
    CHECK(stat9 == expected);
    // Mutation guard: if leaderBlend read `.health` (99, .LDR f10) instead of
    // u6=40, the helper's own result would land 8.85 weighted-average points
    // higher (0.15*(99-40)=8.85, pre-clamp) -- a DIFFERENT final stat9 than
    // `expected`, not just a different intermediate.
    const int expectedWithHealthMutant =
        expectedRefreshedMorale(st.units[0], unitTypes, map, tileInfo, terrFx, transFx,
                                /*leaderBlend=*/double(st.leaders[0].health));
    CHECK(expected != expectedWithHealthMutant);
}

TEST_CASE("resolveAttack: kRangedMutual attacker morale check is SKIPPED when the primary "
          "defender's own weapon Range is <=1 (the mechanism's own pinned gate) "
          "[RE 0048e740 disasm: bVar2's own defenderWeaponRange>1 test]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioMap map = makeUniformMap(4, 5);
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
    passWorthiness(st.units[0]);

    FixedRng rng(40);
    const AttackResult r =
        resolveAttack(st, 0, /*targetHex=*/104, {unitTypes, weapons, map, tileInfo, terrFx, transFx}, rng, nullptr);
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

// ---------------------------------------------------------------------------
// Stage 8 W1-A gap 2: retreatCheck's two "well-supported" ratio gates
// (00463f20:74-121 raw-disasm-derived, combat.cpp's own retreatCheck
// citation has the full pin). Below retreatConstant, the real function does
// NOT simply fall through to a routConstant-band decision -- it ALSO checks
// (a) the opponent's own firepower estimate against this unit vs this unit's
// own hex's aggregate firepower (cap 0.5), and (b) the opponent's own
// org-strength vs this unit's own hex's aggregate org-strength/support (cap
// 0.75). BOTH must clear their cap for the unit to retreat/rout at all --
// otherwise it stands fast regardless of which band attackNumber lands in.
// ---------------------------------------------------------------------------

TEST_CASE("retreatCheck: well-supported ratio gates override a sub-retreatConstant attackNumber -- "
          "stands fast in BOTH the retreat and rout bands when the opponent can't back up the threat "
          "(gap 2 fix, mutation-sensitive) [RE 00463f20:74-121 -- FUN_004654d0/FUN_00465420 firepower "
          "ratio vs _g_FormulaSeverityCap(0.5), combat_DrlEffectiveStrength/SumTroopsInHex ratio vs "
          "_g_FormulaSeverityDampenFactor(0.75)]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    // Same shape as the kRout-vs-kRetreat threshold test above (stat9=60 ->
    // attackNumber 0.96, the retreat band; stat9=20 -> attackNumber 0.32,
    // the rout band) -- but the opponent here keeps makeUnit's own DEFAULT
    // stats (stat7=stat8=0, men=50), a genuinely weak threat. Both ratio
    // gates clear their caps against unit0's own strong stat7/8=100 hex
    // (empirically verified: a throwaway instrumented probe of this exact
    // fixture at both stat9 values, both resolving to kStandFast/kNone).
    auto runOnce = [&](int stat9) {
        ScenarioSet set = makeSet(
            {makeUnit(1000, 0, /*hexId=*/202, 0, 9001), makeUnit(2000, 1, /*hexId=*/203, 0, 9002)},
            unitTypes, weapons);
        for (auto& u : set.roster.units) u.weaponId = 501;
        set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
        BattleState st = buildBattleState(set);
        st.units[0].supply = 8;
        st.units[0].stat7 = 100;
        st.units[0].stat8 = 100;
        st.units[0].stat9 = stat9;
        // opponent: makeUnit's own defaults (stat7=stat8=0, men=50) -- weak
        FixedRng rng(50);
        return resolveMoraleOutcome(st, 0, 1, st.units[1].hexId, {unitTypes, weapons, map, tileInfo, terrFx, transFx},
                                    kBeginnerNoLog, rng);
    };

    // Mutation tooth: the pre-gap-2 simplified port (attackNumber>=retreatConstant
    // ? kStandFast : attackNumber>=routConstant ? kRetreat : kRout) would give
    // kRetreat/kRetreated here for BOTH calls below -- reverting gap 2 (deleting
    // the wellSupported check, restoring the plain band fall-through) flips
    // both of these from kNone/not-retreated to kRetreat|kRout/retreated.
    const MoraleOutcomeResult retreatBand = runOnce(60);
    CHECK(retreatBand.kind == CombatOutcomeKind::kNone);
    CHECK_FALSE(retreatBand.retreat.retreated);

    const MoraleOutcomeResult routBand = runOnce(20);
    CHECK(routBand.kind == CombatOutcomeKind::kNone);
    CHECK_FALSE(routBand.retreat.retreated);
}

TEST_CASE("sumTroopsInHex: sums organizationStrength across every occupant of a hex "
          "[RE combat_DrlSumTroopsInHex/004694d0 -- trivially combat_DrlEffectiveStrength summed]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, /*hexId=*/0, 0, 9001, 5, /*men=*/100, /*origMen=*/100),
         makeUnit(1001, 0, /*hexId=*/0, 0, 9007, 5, /*men=*/50, /*origMen=*/50),   // same hex, friendly (Stack=2)
         makeUnit(2000, 1, /*hexId=*/1, 0, 9002, 5, /*men=*/200, /*origMen=*/200)},  // different hex -- excluded
        unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].stat7 = 40;
    st.units[0].stat8 = 60;
    st.units[1].stat7 = 20;
    st.units[1].stat8 = 30;

    const int expected = organizationStrength(st.units[0].stat7, st.units[0].stat8, st.units[0].men) +
                        organizationStrength(st.units[1].stat7, st.units[1].stat8, st.units[1].men);
    CHECK(sumTroopsInHex(st, 0) == expected);
    // The excluded-hex unit's own strength must NOT leak in -- mutation
    // guard: summing over ALL units instead of just `unitsAt(hexId)` would
    // inflate this.
    CHECK(sumTroopsInHex(st, 0) != expected + organizationStrength(st.units[2].stat7, st.units[2].stat8,
                                                                   st.units[2].men));
    // An empty hex sums to 0, not an invented floor.
    CHECK(sumTroopsInHex(st, 999) == 0);
}

// ---------------------------------------------------------------------------
// Stage 8 W1-B/W2-A: comboMoraleAndVp (combat_DrlAccumulateComboMoraleAndVp,
// `00462190`, combat.md's own full unpack section) -- the live source behind
// the attack-result modal's "Morale/VPs" row. Term math first (pure function,
// literal weights independently re-derived here, NOT by calling the
// production weight table back), then resolveAttack-level wiring tests.
//
// The four outcome-class-only tests below pass an all-zero casualty-ratio
// input (attackerCasualtyRatio all-0, defenderCasualtyRatios empty) so the
// W2-A ratio half contributes exactly 0 -- these tests stay isolated to the
// outcome-class half's own math, unchanged from W1-B. The ratio half itself
// gets its own dedicated test just below.
// ---------------------------------------------------------------------------

TEST_CASE("comboMoraleAndVp: cross-term math -- attackerDelta = round(defenderMen*high(defenderOutcome)) "
          "- round(attackerMen*low(attackerOutcome)), NOT a zero-sum pair with defenderDelta "
          "[RE 00462190 -- low {kRetreat:0.1,kRout:0.15,kSurrenderDestroy:0.2} (004ea1c8/d0/d8), "
          "high {kRetreat:0.2,kRout:0.3,kSurrenderDestroy:0.4} (004ea1d8/e0/e8), raw-PE-verified; "
          "an EARLIER pass here had the low/high table assignment backwards (claimed a strict "
          "zero-sum), caught by a full raw-disasm cross-check of the second half of the function]") {
    // attackerDelta = round(200 * high(kSurrenderDestroy)=0.4) - round(100 * low(kRout)=0.15)
    //               = round(80) - round(15) = 80 - 15 = 65
    // defenderDelta = round(100 * high(kRout)=0.3) - round(200 * low(kSurrenderDestroy)=0.2)
    //               = round(30) - round(40) = 30 - 40 = -10
    // Mutation guard: a (wrong) strict-negation implementation would print
    // defenderDelta == -65 here instead of the correct -10.
    const MoraleDelta d = comboMoraleAndVp(/*attackerMen=*/100, CombatOutcomeKind::kRout,
                                          /*defenders=*/{{200, CombatOutcomeKind::kSurrenderDestroy}},
                                          CasualtyRatioInput{}, {});
    CHECK(d.attackerDelta == 65);
    CHECK(d.defenderDelta == -10);
}

TEST_CASE("comboMoraleAndVp: kNone contributes ZERO weight (both low and high) regardless of "
          "strength -- a steady unit doesn't feed the term [RE 00462190's own class-compare skips "
          "class 0/3]") {
    // attackerDelta = round(defenderMen=10 * high(kRetreat)=0.2) - round(attackerMen=500 * low(kNone)=0)
    //               = 2 - 0 = 2
    // defenderDelta = round(attackerMen=500 * high(kNone)=0) - round(defenderMen=10 * low(kRetreat)=0.1)
    //               = 0 - 1 = -1
    // Mutation guard: if kNone fell through to a nonzero default weight
    // (e.g. reusing kRetreat's own 0.1/0.2), attackerDelta would read
    // 2-round(500*0.1)=2-50=-48 instead of the expected +2, and defenderDelta
    // would read round(500*0.2)-1=99 instead of -1.
    const MoraleDelta d = comboMoraleAndVp(/*attackerMen=*/500, CombatOutcomeKind::kNone,
                                          /*defenders=*/{{10, CombatOutcomeKind::kRetreat}},
                                          CasualtyRatioInput{}, {});
    CHECK(d.attackerDelta == 2);
    CHECK(d.defenderDelta == -1);
}

TEST_CASE("comboMoraleAndVp: same outcome, same strength on BOTH sides yields EQUAL, BOTH-POSITIVE "
          "deltas -- matching the oracle screenshot's own Attacker +22 / Defender +24 shape, which "
          "a strict zero-sum pair could never produce [RE 00462190's own low/high cross-term pairing]") {
    // Both sides kRetreat, both men=100: each side's own delta is
    // round(100*high(kRetreat)=0.2) - round(100*low(kRetreat)=0.1) = 20-10 = 10,
    // by the SAME symmetric formula on both sides -- so BOTH deltas are +10,
    // not a negated pair. Mutation guard: a (wrong) strict-negation
    // implementation would print defenderDelta == -10 here.
    const MoraleDelta d = comboMoraleAndVp(/*attackerMen=*/100, CombatOutcomeKind::kRetreat,
                                          /*defenders=*/{{100, CombatOutcomeKind::kRetreat}},
                                          CasualtyRatioInput{}, {});
    CHECK(d.attackerDelta == 10);
    CHECK(d.defenderDelta == 10);
}

TEST_CASE("comboMoraleAndVp: both sides kNone (a fully steady attack) -- both deltas land at "
          "exactly 0, for every strength pairing [RE 00462190 -- both weight tables map kNone to "
          "0.0, combat_invariants.h's own A3 invariant mirrors this]") {
    const MoraleDelta d1 = comboMoraleAndVp(137, CombatOutcomeKind::kNone, {{251, CombatOutcomeKind::kNone}},
                                            CasualtyRatioInput{}, {});
    CHECK(d1.attackerDelta == 0);
    CHECK(d1.defenderDelta == 0);
    const MoraleDelta d2 =
        comboMoraleAndVp(0, CombatOutcomeKind::kNone, {}, CasualtyRatioInput{}, {});
    CHECK(d2.attackerDelta == 0);
    CHECK(d2.defenderDelta == 0);
}

TEST_CASE("comboMoraleAndVp: casualty-ratio half (W2-A corrected pin) -- ratioTerm(u) = "
          "round(lifetimeRatio(u)*thisAttackCas(u)) + thisAttackCas(u), each side's OWN ratioSum "
          "dampened by 0.75 while the OPPONENT's is added undampened [RE 00462190.c:164-165 "
          "(attacker write) / :263-264 (defender write); W1-B wrongly declared this half dead -- "
          "combat_DrlApplyCasualtySeverity's (00462a60) own 7th argument, an int* out-param Ghidra "
          "drops from every printed call site, is the writer that grep missed]") {
    // Both outcomes kNone so the (unchanged) outcome-class half contributes
    // exactly 0 -- isolates the ratio half's own arithmetic.
    // attacker: origMen=100, men=80, thisAttackCas=20 -> lifetimeRatio=0.2,
    //           ratioTerm = round(0.2*20)+20 = 4+20 = 24 = atkRatioSum
    // defender: origMen=200, men=160, thisAttackCas=40 -> lifetimeRatio=0.2,
    //           ratioTerm = round(0.2*40)+40 = 8+40 = 48 = defRatioSum
    // attackerDelta = defRatioSum - round(atkRatioSum*0.75) = 48 - round(18) = 48-18 = 30
    // defenderDelta = atkRatioSum - round(defRatioSum*0.75) = 24 - round(36) = 24-36 = -12
    // Mutation guards, both exact (no rounding coincidences at these values):
    //   (a) zeroing the ratio half entirely -> 0/0 instead of 30/-12.
    //   (b) dropping the 0.75 dampen (using ratioSum undampened) ->
    //       attackerDelta = 48-24=24 (not 30), defenderDelta = 24-48=-24 (not -12).
    const CasualtyRatioInput attackerRatio{/*origMen=*/100, /*men=*/80, /*thisAttackCasualties=*/20};
    const std::vector<CasualtyRatioInput> defenderRatios = {{/*origMen=*/200, /*men=*/160, /*thisAttackCasualties=*/40}};
    const MoraleDelta d = comboMoraleAndVp(/*attackerMen=*/999, CombatOutcomeKind::kNone,
                                          /*defenders=*/{{999, CombatOutcomeKind::kNone}}, attackerRatio,
                                          defenderRatios);
    CHECK(d.attackerDelta == 30);
    CHECK(d.defenderDelta == -12);
}

// ---------------------------------------------------------------------------
// Stage 10 Task 8 (closes GH #21): the VP/pool outputs of `00462190` --
// `pool[side] += delta` (raw, unscaled) and `vp[side] += roundHalfAway(delta
// * 10.0 * 0.01)`, defender unconditional, attacker gated `delta<0 ||
// param_1==0` (combat.h's own comboMoraleAndVp citation has the full pin,
// including the `attackerDefenderSameSide` parameter's own `DAT_004f9ef8`
// derivation). `attackerDelta`/`defenderDelta` themselves are UNCHANGED --
// every assertion on them here is a regression guard against the existing
// W1-B/W2-A math, not a new claim.
// ---------------------------------------------------------------------------

TEST_CASE("comboMoraleAndVp: VP/pool outputs on the cross-term fixture -- pool[side] += the raw, "
          "unscaled delta; vp[side] += roundHalfAway(delta*10.0*0.01); attacker gate defaults OPEN "
          "(different sides); a half-away rounding case (6.5->7) pinned on the attacker side "
          "[RE 00462190.c:167-172 (attacker) / :268-270 (defender); 10.0 @ 004ea1f8, "
          "g_FormulaSeverityCoverScale=0.01 @ 004ea200]") {
    // Same fixture as the cross-term math test above: attackerDelta=65,
    // defenderDelta=-10 (unchanged -- reasserted here as a regression guard).
    // 65*0.1=6.5 exactly -- roundHalfAway must round AWAY from zero (7, not
    // the banker's-rounding 6 a round-half-to-even implementation would give).
    // -10*0.1=-1.0 is exact, no rounding ambiguity on the defender side here.
    const MoraleDelta d = comboMoraleAndVp(/*attackerMen=*/100, CombatOutcomeKind::kRout,
                                          /*defenders=*/{{200, CombatOutcomeKind::kSurrenderDestroy}},
                                          CasualtyRatioInput{}, {});
    CHECK(d.attackerDelta == 65);
    CHECK(d.defenderDelta == -10);
    CHECK(d.attackerPoolDelta == 65);
    CHECK(d.attackerVp == 7);
    CHECK(d.defenderPoolDelta == -10);
    CHECK(d.defenderVp == -1);
    // Mutation guards: dropping the *10.0 scale would leave attackerVp at
    // roundHalfAway(65*0.01)=1 instead of 7; dropping the *0.01 scale would
    // leave it at roundHalfAway(650)=650 instead of 7.
    CHECK(d.attackerVp != 1);
    CHECK(d.attackerVp != 650);
}

TEST_CASE("comboMoraleAndVp: attacker gate -- CLOSED (no pool/VP write) when attackerDelta>=0 AND "
          "the two sides are the SAME (param_1!=0); OPEN when attackerDelta<0 regardless of side "
          "match; the defender pair is ALWAYS unconditional and pins a defender-side half-away "
          "rounding case (2.5->3) [RE 00462190.c:165 gate `delta<0 || param_1==0`; combat.h's own "
          "`DAT_004f9ef8` pin -- param_1!=0 iff the two combo sides match]") {
    // Reuses the cross-term fixture's own positive attackerDelta=65 --
    // sameSide=true closes the gate (65>=0 and the OR's other operand is
    // false), zeroing BOTH attacker pool/VP fields; the defender pair is
    // untouched by the attacker's own gate.
    const MoraleDelta closed = comboMoraleAndVp(/*attackerMen=*/100, CombatOutcomeKind::kRout,
                                               /*defenders=*/{{200, CombatOutcomeKind::kSurrenderDestroy}},
                                               CasualtyRatioInput{}, {}, /*attackerDefenderSameSide=*/true);
    CHECK(closed.attackerDelta == 65);       // unchanged -- the gate never touches this field
    CHECK(closed.attackerPoolDelta == 0);
    CHECK(closed.attackerVp == 0);
    CHECK(closed.defenderPoolDelta == -10);  // unconditional regardless of the attacker's own gate
    CHECK(closed.defenderVp == -1);

    // A NEGATIVE attackerDelta reopens the gate even with sameSide=true (the
    // `delta<0` half of the OR). Casualty-ratio-only fixture (both outcomes
    // kNone, so the class half contributes 0): attacker ratio
    // {origMen=100,men=100,thisAttackCas=25} -> lifetimeRatio=0 ->
    // atkRatioSum=round(0*25)+25=25; empty defender ratios -> defRatioSum=0.
    // attackerDelta = defRatioSum(0) - round(atkRatioSum*0.75=18.75->19) = -19.
    // defenderDelta = atkRatioSum(25) - round(defRatioSum*0.75=0) = 25.
    // 25*0.1=2.5 exactly -- the defender-side half-away case this task's own
    // spec calls for, pinned unconditionally (no gate on the defender at all).
    const CasualtyRatioInput attackerRatio{/*origMen=*/100, /*men=*/100, /*thisAttackCasualties=*/25};
    const MoraleDelta open = comboMoraleAndVp(/*attackerMen=*/0, CombatOutcomeKind::kNone,
                                             /*defenders=*/{{0, CombatOutcomeKind::kNone}}, attackerRatio, {},
                                             /*attackerDefenderSameSide=*/true);
    CHECK(open.attackerDelta == -19);
    CHECK(open.defenderDelta == 25);
    CHECK(open.attackerPoolDelta == -19);  // delta<0 -> written despite sameSide=true
    CHECK(open.attackerVp == -2);          // roundHalfAway(-19*0.1=-1.9) = -2, away from zero
    CHECK(open.defenderPoolDelta == 25);
    CHECK(open.defenderVp == 3);           // roundHalfAway(2.5) = 3, away from zero (not the "6" a
                                            // round-half-to-even reading of 2.5 would give either)

    // Mutation guard: a gate that only checked `attackerDefenderSameSide`
    // (dropping the `delta<0` clause) would leave `open.attackerPoolDelta`
    // at 0 instead of -19.
    CHECK(open.attackerPoolDelta != 0);
}

TEST_CASE("resolveAttack: attackerMoraleChange/defenderMoraleChange are wired from the SAME "
          "resolved outcome kind and post-attack men resolveAttack already tracks -- Stage 8 W1-B, "
          "reusing the F2/hex-parity forced-retreat fixture above (deterministic hex, "
          "outcome kind itself is the one still-open branch this test derives from, not asserts)") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioMap map = makeUniformMap(4, 5);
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
    // Weapon 502 (Range=1, kShortNoReturn), NOT 501/melee -- fix round 2
    // (predictBreakOutcome citation): kShortNoReturn is one of the two
    // dispatches the predictor is confirmed absent from, keeping this
    // test's own "isolate the DEFENDER-side wiring, attacker stays
    // genuinely inert" claim clean of that separate mechanism (see the
    // kSurrenderDestroy sibling test above for why 501/kMelee stopped
    // being inert here).
    for (auto& u : set.roster.units) u.weaponId = 502;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[1].supply = 8;

    FixedRng rng(32767);
    passMeleeLadder(st.units[0]);
    const AttackResult r = resolveAttack(st, 0, /*targetHex=*/102, {unitTypes, weapons, map, tileInfo, terrFx, transFx},
                                         rng, nullptr);
    REQUIRE(r.ok);
    REQUIRE(r.defenderRetreated);  // same F2 fixture as above -- kRout or kRetreat, never destroyed
    // No return-fire round landed casualties on the attacker here (the
    // defender fled instead of exchanging fire) -- attacker stays kNone.
    REQUIRE(r.attackerOutcomeKind == CombatOutcomeKind::kNone);

    // Independently re-derive the expected deltas from LITERAL weight
    // constants (not by calling comboMoraleAndVp back) and the test's own
    // reads of the resolved outcome kind + actual post-attack men -- this is
    // what makes the assertion a genuine wiring check rather than a
    // tautology. attackerOutcome==kNone -> attacker's own `low` term is 0,
    // so attackerMoraleChange is PURELY the defender's `high` term;
    // defenderMoraleChange is PURELY the negated defender's own `low` term
    // (the attacker's `high` term is also 0, same kNone reason).
    const double defenderHigh = r.defenderOutcomeKind == CombatOutcomeKind::kRout ? 0.3 : 0.2;
    const double defenderLow = r.defenderOutcomeKind == CombatOutcomeKind::kRout ? 0.15 : 0.1;
    // Casualty-ratio half (W2-A, combat.h's own comboMoraleAndVp citation):
    // the attacker took no casualties this attack (comment above -- the
    // defender fled instead of exchanging fire), so its own thisAttackCas is
    // 0 and atkRatioSum == 0 unconditionally. The defender started fresh at
    // origMen==200==its pre-attack men (this test's only attack on it), so
    // its thisAttackCas == 200-st.units[1].men exactly.
    const int defenderOrigMen = 200;
    const int defenderCasualties = defenderOrigMen - st.units[1].men;
    const double defenderLifetimeRatio = double(defenderCasualties) / double(defenderOrigMen);
    const int defRatioSum = int(std::lround(defenderLifetimeRatio * double(defenderCasualties))) + defenderCasualties;
    const int expectedAttackerDelta = int(std::lround(double(st.units[1].men) * defenderHigh)) + defRatioSum;
    const int expectedDefenderDelta =
        -int(std::lround(double(st.units[1].men) * defenderLow)) - int(std::lround(defRatioSum * 0.75));

    CHECK(r.attackerMoraleChange == expectedAttackerDelta);
    CHECK(r.defenderMoraleChange == expectedDefenderDelta);
    // Mutation guard: the fixture's men==200 with either weight pair
    // (0.2/0.1 or 0.3/0.15) rounds to genuinely nonzero values (40/20 or
    // 60/30) -- a dropped/zeroed wiring (e.g. passing origMen or the wrong
    // side's outcome) would not silently match by coincidence. Also NOT a
    // negated pair (expectedAttackerDelta == -2*expectedDefenderDelta here,
    // not -expectedDefenderDelta) -- catches a reintroduced zero-sum bug.
    // defenderCasualties itself must be nonzero here too -- a forced
    // retreat with zero real casualties would make defRatioSum==0 and
    // silently pass even with the ratio half's own wiring dropped.
    CHECK(expectedAttackerDelta != 0);
    CHECK(expectedAttackerDelta != -expectedDefenderDelta);
    CHECK(defenderCasualties != 0);
}

TEST_CASE("resolveAttack: comboMoraleAndVp's pool/VP outputs land in state.moralePool/vpAccrued/"
          "vpHexValue at attacker.side/defender.side respectively -- different sides get DIFFERENT "
          "slots, the untouched side's slots stay exactly 0 -- Stage 10 Task 8 (closes GH #21), "
          "reusing the F2/hex-parity forced-retreat fixture above [RE combat.cpp's own apply-site "
          "citation on comboMoraleAndVp]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioMap map = makeUniformMap(4, 5);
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
    for (auto& u : set.roster.units) u.weaponId = 502;  // kShortNoReturn -- same F2 fixture
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[1].supply = 8;
    // Attacker is side 0, defender side 1 -- both pools/VP totals start at
    // the buildBattleState default (0/0, no .SCF morale= in this synthetic
    // fixture) so any nonzero landing anywhere is attributable to this one
    // attack, not a pre-existing seed.
    REQUIRE(st.moralePool == std::array<int, 2>{0, 0});
    REQUIRE(st.vpAccrued == std::array<int, 2>{0, 0});
    REQUIRE(st.vpHexValue == std::array<int, 2>{0, 0});

    FixedRng rng(32767);
    passMeleeLadder(st.units[0]);
    const AttackResult r = resolveAttack(st, 0, /*targetHex=*/102, {unitTypes, weapons, map, tileInfo, terrFx, transFx},
                                         rng, nullptr);
    REQUIRE(r.ok);
    REQUIRE(r.defenderRetreated);
    REQUIRE(r.attackerOutcomeKind == CombatOutcomeKind::kNone);

    // Independently re-derive the SAME expected deltas the sibling wiring
    // test above derives (identical fixture/RNG -- not calling
    // comboMoraleAndVp back), then apply the SAME roundHalfAway(delta*0.1)
    // scale this task's own comboMoraleAndVp citation pins for the VP half.
    // attacker.side(0) != defender.side(1) here (an attack never targets a
    // friendly hex), so the attacker gate is open (comboMoraleAndVp's own
    // `DAT_004f9ef8` pin) and BOTH sides' pool/VP fields are populated.
    const double defenderHigh = r.defenderOutcomeKind == CombatOutcomeKind::kRout ? 0.3 : 0.2;
    const double defenderLow = r.defenderOutcomeKind == CombatOutcomeKind::kRout ? 0.15 : 0.1;
    const int defenderOrigMen = 200;
    const int defenderCasualties = defenderOrigMen - st.units[1].men;
    const double defenderLifetimeRatio = double(defenderCasualties) / double(defenderOrigMen);
    const int defRatioSum = int(std::lround(defenderLifetimeRatio * double(defenderCasualties))) + defenderCasualties;
    const int expectedAttackerDelta = int(std::lround(double(st.units[1].men) * defenderHigh)) + defRatioSum;
    const int expectedDefenderDelta =
        -int(std::lround(double(st.units[1].men) * defenderLow)) - int(std::lround(defRatioSum * 0.75));
    REQUIRE(r.attackerMoraleChange == expectedAttackerDelta);  // regression guard, matches the sibling test
    REQUIRE(r.defenderMoraleChange == expectedDefenderDelta);
    const int expectedAttackerVp = int(std::lround(double(expectedAttackerDelta) * 0.1));
    const int expectedDefenderVp = int(std::lround(double(expectedDefenderDelta) * 0.1));

    // Attacker (side 0): pool/VP move by the raw delta / its rounded VP.
    CHECK(st.moralePool[0] == expectedAttackerDelta);
    CHECK(st.vpAccrued[0] == expectedAttackerVp);
    CHECK(st.vpHexValue[0] == expectedAttackerVp);
    // Defender (side 1): a DIFFERENT slot, its own delta/VP -- proves the
    // side-indexed write isn't collapsing both sides onto one slot.
    CHECK(st.moralePool[1] == expectedDefenderDelta);
    CHECK(st.vpAccrued[1] == expectedDefenderVp);
    CHECK(st.vpHexValue[1] == expectedDefenderVp);
    // Mutation guard: a side-index swap (writing attacker's delta into slot
    // 1 or vice versa) would fail the two checks above; this fixture's own
    // attacker/defender deltas are provably different values (already
    // asserted `!= -expectedDefenderDelta` and `!= 0` in the sibling test
    // above), so a swap is not silently invisible here either.
    CHECK(st.moralePool[0] != st.moralePool[1]);
}

TEST_CASE("resolveAttack: attackerMoraleChange/defenderMoraleChange are NONZERO (W2-A) even though "
          "current strength is already zeroed by the time the outcome-class half reads it -- casualties "
          "alone destroying the defender now feeds the ratio half's own thisAttackCas=1 (the owner's "
          "oracle case: a previously-silent break/destroy attack now carries a real Morale/VPs swing) "
          "[RE combat.h AttackResult citation, reusing the kSurrenderDestroy fixture above; W1-B's own "
          "version of this test asserted 0/0 here -- superseded by the W2-A ratio-half correction]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/100000, /*origMen=*/100000),
         makeUnit(2000, 1, 1, 0, 9002, 5, /*men=*/1, /*origMen=*/200)},
        unitTypes, weapons);
    // Weapon 502 (Range=1, kShortNoReturn dispatch), NOT 501/melee -- fix
    // round 2 (predictBreakOutcome citation): predictBreakOutcome now runs
    // for kMelee/kRearAttack (a REAL, separate mechanism this test isn't
    // about, demonstrated by its own dedicated tests above). kShortNoReturn
    // is one of the two dispatches the predictor is confirmed absent from
    // (grep over the whole decompiled corpus), so it keeps this test's own
    // narrow claim (the men==0 destroyed-side approximation) isolated from
    // that other mechanism regardless of the attacker's own stat7/8/9
    // (left at makeUnit's own defaults here, unlike the predictor's own
    // dedicated tests, since they don't matter for a dispatch it never
    // runs on).
    for (auto& u : set.roster.units) u.weaponId = 502;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;

    FixedRng rng(32767);
    passMeleeLadder(st.units[0]);
    const AttackResult r = resolveAttack(st, 0, 1, {unitTypes, weapons, map, tileInfo, terrFx, transFx}, rng, nullptr);
    REQUIRE(r.ok);
    REQUIRE(st.units[1].men == 0);
    REQUIRE(r.defenderOutcomeKind == CombatOutcomeKind::kSurrenderDestroy);
    REQUIRE(r.attackerOutcomeKind == CombatOutcomeKind::kNone);  // untouched -- no return-fire round ran

    // Outcome-class half stays 0 both ways (defenderMen==0 by the time it's
    // read, attackerOutcome==kNone) -- exactly W1-B's own original claim.
    // Casualty-ratio half (W2-A): the attacker took no casualties
    // (untouched, atkRatioSum==0). The defender started this attack at
    // men==1 (origMen==200, a pre-existing 199 losses from before this
    // test's own single attack) and was finished off by exactly 1 man this
    // attack (men 1->0) -- thisAttackCas==1, lifetimeRatio==(200-0)/200==1.0,
    // ratioTerm == round(1.0*1)+1 == 2 == defRatioSum.
    const int defRatioSum = 2;
    const int expectedAttackerDelta = defRatioSum;                             // - round(0*0.75) + 0(outcome)
    const int expectedDefenderDelta = -int(std::lround(double(defRatioSum) * 0.75));  // 0(atkRatioSum) - round(1.5) + 0
    CHECK(r.attackerMoraleChange == expectedAttackerDelta);
    CHECK(r.defenderMoraleChange == expectedDefenderDelta);
    CHECK(r.attackerMoraleChange == 2);
    CHECK(r.defenderMoraleChange == -2);
    // Mutation guard: zeroing the ratio half (the W1-B bug) reproduces the
    // old 0/0 numbers exactly -- this test would silently pass under that
    // regression only if BOTH deltas coincidentally landed at 0 again, which
    // they don't here.
    CHECK(r.attackerMoraleChange != 0);
    CHECK(r.defenderMoraleChange != 0);
}

TEST_CASE("resolveAttack: a kMelee attack whose attacker slot outcome is a rout feeds it to the aggregate "
          "(00462190 reads the slot, 0x519e48) and relocates the attacker as a rout (00498990)") {
    const SpreadTable unitTypes = makeUnitTypes();
    SpreadTable weapons = makeWeapons();
    // A one-man defender can still present strong predictive fire: this
    // synthetic high-Power weapon isolates that directed firepower gate.
    weapons.rows.push_back({"508", "0", "1000000", "50", "0", "8", "1", "", "", "", "", "", ""});
    ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    // An overwhelming attacker against a 1-man defender, weapon 501 (melee, kMelee dispatch).
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/100000, /*origMen=*/100000),
         makeUnit(2000, 1, 1, 0, 9002, 5, /*men=*/1, /*origMen=*/1)},  // no attrition term: it stands
        unitTypes, weapons);
    set.roster.units[0].weaponId = 501;
    set.roster.units[1].weaponId = 508;  // still melee; 00465420 sees this shooter's Power.
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    // makeUnit leaves stat7/8/9 at 0 (unlike makeUnitWithStats) -- explicit
    // non-escape-hatch values here so this test exercises the SAME ratio1
    // mechanism this file's own dedicated predictBreakOutcome test proves
    // in isolation, not the (also-real, but separately tested) escape
    // hatch.
    // 004651c0: 25, the smallest Beginner pass; 00464e50 passes on strength.
    st.units[0].stat7 = st.units[0].stat8 = st.units[0].stat9 = kDifficultyGateStat;
    st.units[1].supply = 8;
    standInLine(st.units[1]);  // an ordinary melee (not a 00463840 surprise target)
    // Stage 16 T5: the ratchet runs only when the defender's 00464330 stood (48b014): 99s.
    st.units[1].stat7 = st.units[1].stat8 = st.units[1].stat10 = st.units[1].stat11 = 99;

    // Attacker direct: strength round(.4375*.4375*100000)=19141 and Power 50
    // saturate at 9900. Defender mode-0 shot: floored strength 1,
    // term1 (stat9 0 + 210)*.01=2.1, Power=1000000 -> 10000, Natural=2 -> 1.04;
    // 1*2.1*10000*1.04=21840, also capped 9900. Firepower ratio 1 > .5.
    REQUIRE(predictBreakOutcome(st, 0, 1, unitTypes, weapons, terrFx, transFx, tileInfo, map, kBeginner) ==
            MoraleOutcome::kRout);

    FixedRng rng(32767);
    const AttackResult r = resolveAttack(st, 0, 1, {unitTypes, weapons, map, tileInfo, terrFx, transFx}, rng, nullptr);
    REQUIRE(r.ok);
    REQUIRE(r.dispatch == CombatDispatch::kMelee);
    // Stage 16 T7: the broken attacker relocates; its slot 2 runs 00498990's rout tail.
    CHECK(r.attackerOutcomeKind == CombatOutcomeKind::kRout);

    // The attacker's slot outcome (the ratchet after the defenders' volley) is a rout, and the
    // aggregate reads it: comboMoraleAndVp with kRout for the attacker, recomputed from the result's own
    // inputs, differs from the same call with kNone.
    REQUIRE(r.attackerSlotOutcome == static_cast<int>(MoraleOutcome::kRout));
    const BattleUnit& att = st.units[0];
    const BattleUnit& def = st.units[1];
    const auto aggregate = [&](CombatOutcomeKind attackerOutcome) {
        return comboMoraleAndVp(att.men, attackerOutcome, {{def.men, meleeSlotOutcomeKind(r.defenderSlotOutcome[0])}},
                                {att.origMen, att.men, r.attackerCasualties},
                                {{def.origMen, def.men, r.defenderCasualties}}, /*attackerDefenderSameSide=*/false);
    };
    const MoraleDelta escalated = aggregate(CombatOutcomeKind::kRout);
    REQUIRE(escalated.attackerPoolDelta != aggregate(CombatOutcomeKind::kNone).attackerPoolDelta);
    CHECK(r.attackerMoraleChange == escalated.attackerPoolDelta);
    CHECK(r.defenderMoraleChange == escalated.defenderDelta);
}

TEST_CASE("resolveAttack: the kRangedMutual dispatch never runs predictBreakOutcome -- the real "
          "rout/retreat ladder outcome (kRout via routCheck's own 4:1 overwhelming-force gate) "
          "keeps precedence, unaffected by the predictor [RE 0048e740 confirmed absent of any "
          "FUN_00464760 call site by grep over the whole decompiled corpus]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    // Weapon 505 (Range=5) on BOTH sides -> kRangedMutual dispatch. Weak
    // attacker's own stat7/8=10 (below routCheck's own no-leader
    // breakPoint=30, W1-A's own fixture idiom) so routCheck's overwhelming-
    // force ratio gate is actually reachable for the ATTACKER's own
    // post-return-fire rout/retreat check.
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/100, /*origMen=*/100),
         makeUnit(2000, 1, 1, 0, 9002, 5, /*men=*/1000, /*origMen=*/1000)},
        unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 505;  // Range 5 -- kRangedMutual
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[1].supply = 8;
    st.units[0].stat7 = 10;
    st.units[0].stat8 = 10;
    passWorthiness(st.units[0]);

    FixedRng rng(1);
    const AttackResult r = resolveAttack(st, 0, 1, {unitTypes, weapons, map, tileInfo, terrFx, transFx}, rng, nullptr);
    REQUIRE(r.ok);
    REQUIRE(r.dispatch == CombatDispatch::kRangedMutual);
    // Whatever the real ladder decides for the attacker (kNone if the
    // defender's own Range<=1 or the defender didn't stay kNone; kRout/
    // kRetreat via the attacker-side check above otherwise), comboMoraleAndVp's
    // own attacker input must match `result.attackerOutcomeKind` EXACTLY --
    // no predictor escalation ever applies here. Re-derive independently
    // from literal weight constants + the real outcome kinds/men, exactly
    // like the dispatch-agnostic wiring test above.
    const auto lowOf = [](CombatOutcomeKind k) {
        switch (k) {
            case CombatOutcomeKind::kRetreat: return 0.1;
            case CombatOutcomeKind::kRout: return 0.15;
            case CombatOutcomeKind::kSurrenderDestroy: return 0.2;
            case CombatOutcomeKind::kNone: return 0.0;
        }
        return 0.0;
    };
    const auto highOf = [](CombatOutcomeKind k) {
        switch (k) {
            case CombatOutcomeKind::kRetreat: return 0.2;
            case CombatOutcomeKind::kRout: return 0.3;
            case CombatOutcomeKind::kSurrenderDestroy: return 0.4;
            case CombatOutcomeKind::kNone: return 0.0;
        }
        return 0.0;
    };
    const int attackerClassAdj =
        int(std::lround(double(st.units[1].men) * highOf(r.defenderOutcomeKind))) -
        int(std::lround(double(st.units[0].men) * lowOf(r.attackerOutcomeKind)));
    const int defenderClassAdj =
        int(std::lround(double(st.units[0].men) * highOf(r.attackerOutcomeKind))) -
        int(std::lround(double(st.units[1].men) * lowOf(r.defenderOutcomeKind)));
    // Casualty-ratio half (W2-A): both units started this test fresh at
    // origMen==pre-attack men (100/1000, this test's only attack on either),
    // so each side's own thisAttackCas == origMen - post-attack men exactly
    // -- whether or not the return-fire round actually landed on the
    // attacker falls out of this automatically (0 casualties -> 0 ratioSum).
    const int attackerOrigMen = 100;
    const int defenderOrigMen = 1000;
    const int attackerCasualties = attackerOrigMen - st.units[0].men;
    const int defenderCasualties = defenderOrigMen - st.units[1].men;
    const double attackerLifetimeRatio = double(attackerCasualties) / double(attackerOrigMen);
    const double defenderLifetimeRatio = double(defenderCasualties) / double(defenderOrigMen);
    const int atkRatioSum =
        int(std::lround(attackerLifetimeRatio * double(attackerCasualties))) + attackerCasualties;
    const int defRatioSum =
        int(std::lround(defenderLifetimeRatio * double(defenderCasualties))) + defenderCasualties;
    const int expectedAttackerDelta = defRatioSum - int(std::lround(double(atkRatioSum) * 0.75)) + attackerClassAdj;
    const int expectedDefenderDelta = atkRatioSum - int(std::lround(double(defRatioSum) * 0.75)) + defenderClassAdj;
    CHECK(r.attackerMoraleChange == expectedAttackerDelta);
    CHECK(r.defenderMoraleChange == expectedDefenderDelta);
}

TEST_CASE("leaderInfluenceValue clamps every slot to [1,99]; a leaderless unit reads 1 "
          "[RE 0044aed0 44b197..44b209]", "[stage15][leaders]") {
    BattleState st;
    LeaderState leader;
    leader.u6 = 0;
    leader.u7 = 150;
    leader.u8 = 50;
    st.leaders = {leader};
    BattleUnit led;
    led.leaderIdx = 0;
    const BattleUnit leaderless;  // leaderIdx -1
    CHECK(leaderInfluenceValue(st, led, LeaderInfluenceSlot::kMoraleBlend) == 1.0);
    CHECK(leaderInfluenceValue(st, led, LeaderInfluenceSlot::kSeverityBias) == 99.0);
    CHECK(leaderInfluenceValue(st, led, LeaderInfluenceSlot::kBreakpoint) == 50.0);
    for (const auto slot : {LeaderInfluenceSlot::kMoraleBlend, LeaderInfluenceSlot::kSeverityBias,
                            LeaderInfluenceSlot::kBreakpoint})
        CHECK(leaderInfluenceValue(st, leaderless, slot) == 1.0);
    CHECK(leaderU7For(st, leaderless) == 1);
}

namespace {
// makeUniformTerrFx()'s Grass rows (H-Rest 0) with the terrain damage columns O-Attack, H-Attack, O-Defend
// and H-Defend set as given.
TerrFxTable grassTerrFx(int oAttack, int hAttack, int oDefend, int hDefend) {
    std::string tsv = kTerrFxHeader;
    for (const char* formation : {"0", "1"}) {
        tsv += std::string("1\tGrass\t1\t") + formation + "\tGrass\t0\t1\t3\t0\t3\t0\t1\t6\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t" +
               std::to_string(oAttack) + "\t" + std::to_string(hAttack) + "\t" + std::to_string(oDefend) + "\t" +
               std::to_string(hDefend) + "\tGrass\tGrass\r\n";
    }
    return parseTerrFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TERRFX.TXT");
}

size_t firstRecord(const AttackResult& r, int unitIdx, DecrementSource source, int kind) {
    const auto it = std::find_if(r.decrementLog.begin(), r.decrementLog.end(), [&](const DecrementRecord& rec) {
        return rec.unitIdx == unitIdx && rec.source == source && rec.kind == kind;
    });
    return size_t(it - r.decrementLog.begin());
}
}  // namespace

TEST_CASE("resolveAttack: 0048dee0 runs the defender terrain pair before its shot, so the Defend columns change "
          "short-range casualties; 0048e740 runs it after the fire (#70: 48e0dc..48e112)", "[stage18][terrain-pair]") {
    const auto casualties = [](int weaponId, int defenderHex, int oDefend, int hDefend) {
        RangedDuel f(4, 5, 101, defenderHex, -1, weaponId);
        f.terrFx = grassTerrFx(0, 0, oDefend, hDefend);
        passDifficultyGate(f.st.units[0]);  // the short-range ladder's 004651c0 rung
        for (BattleUnit& u : f.st.units) u.men = u.origMen = 4000;  // casualties well above the 1-man floor
        f.st.units[1].stat7 = f.st.units[1].stat8 = 30;             // below 00475180's saturation
        const AttackResult r = f.attack(defenderHex);
        REQUIRE(r.ok);
        return std::make_pair(r.dispatch, r.defenderCasualties);
    };
    SECTION("kShortNoReturn: O-/H-Defend 8/14 lower the defender's stat7/stat8 before the shot reads them") {
        const auto [dispatch, withTerrain] = casualties(502, 102, 8, 14);
        REQUIRE(dispatch == CombatDispatch::kShortNoReturn);
        CHECK(withTerrain != casualties(502, 102, 0, 0).second);
    }
    SECTION("kRangedMutual: the pair follows the fire, so the casualties do not depend on it") {
        const auto [dispatch, withTerrain] = casualties(506, 104, 8, 14);
        REQUIRE(dispatch == CombatDispatch::kRangedMutual);
        CHECK(withTerrain == casualties(506, 104, 0, 0).second);
    }
}

TEST_CASE("resolveAttack: the ranged leader roll's rear argument is fixed per wrapper, 1 in 0048dee0 and 0 in "
          "0048e740, whatever the attack's rear flag (#72: 48e26a; 48ea4f, 48ec5a)", "[stage18][leader-rear]") {
    // Adjacent, so 00463840 can mark the attack rear. Every draw is 3. The shot alone leaves 00462b80's
    // chance below 3 points, so the leader is hit only when the rear argument adds its 5 (462bda).
    const auto leaderHits = [](int weaponId, int defenderHex, bool rear) {
        RangedDuel f(4, 5, 101, defenderHex, -1, weaponId, /*ledDefender=*/true);
        REQUIRE(f.st.units[1].leaderIdx >= 0);
        passDifficultyGate(f.st.units[0]);
        if (rear) f.st.units[1].attackedFromDir.fill(true);
        const AttackResult r = f.attack(defenderHex, /*rollValue=*/3);
        REQUIRE(r.ok);
        REQUIRE(r.rearAttack == rear);
        return std::make_pair(r.dispatch, r.leadersCasualty);
    };
    for (const bool rear : {false, true}) {
        INFO("rear=" << rear);
        CHECK(leaderHits(502, 102, rear) == std::make_pair(CombatDispatch::kShortNoReturn, 1));
        CHECK(leaderHits(506, 102, rear) == std::make_pair(CombatDispatch::kRangedMutual, 0));
    }
}

TEST_CASE("resolveAttack: a kShortNoReturn attack ends with CR 0x1d on each defender and CR 0x1c on the attacker "
          "(#71: 00496e00 at 48e571, 48e591)", "[stage18][tail-refresh]") {
    RangedDuel f(4, 5, 101, 102, -1, 502);
    passDifficultyGate(f.st.units[0]);
    const int attackerStat9Before = f.st.units[0].stat9;
    const AttackResult r = f.attack(102);
    REQUIRE(r.ok);
    REQUIRE(r.dispatch == CombatDispatch::kShortNoReturn);
    REQUIRE(f.st.units[1].men > 0);
    // Each stored stat9 is what a refresh of the final state gives; the attacker's moved off its pre-attack value.
    BattleState fresh = f.st;
    const RuleTables tables{f.unitTypes, f.weapons, f.map, f.tileInfo, f.terrFx, f.transFx};
    for (int idx : {0, 1}) {
        INFO("unit " << idx);
        refreshUnitMorale(fresh, idx, tables);
        CHECK(f.st.units[size_t(idx)].stat9 == fresh.units[size_t(idx)].stat9);
    }
    CHECK(f.st.units[0].stat9 != attackerStat9Before);
}

TEST_CASE("resolveAttack: a kRangedMutual attacker ends with its refreshed stat9, the panel's store at the "
          "wrapper tail (#103: 0048e740 48f738 -> 0044a790 -> 0049de60 -> 49d31b)", "[stage37][tail-store]") {
    // 0048e740 has no tail CR 0x1c, and against a Range 0 defender no attacker check (48f251) nor, in the
    // port, a return round: before #103 the attacker kept CR 1 setup's value though its terrain pair, after the
    // fire, lowers stat7 / stat8 (as a1's 1018: 84 / 79 -> 82 / 76, stat9 76 at setup, 75 dumped).
    RangedDuel f(4, 5, 101, 104);
    f.st.units[1].weaponIdx = 0;  // 501, Range 0
    BattleUnit& a = f.st.units[0];
    a.stat7 = a.stat8 = a.stat10 = a.stat11 = 80;
    f.terrFx = grassTerrFx(8, 14, 0, 0);  // O-/H-Attack: the attacker's own pair has something to take
    BattleState atSetup = f.st;
    const RuleTables tables{f.unitTypes, f.weapons, f.map, f.tileInfo, f.terrFx, f.transFx};
    refreshUnitMorale(atSetup, 0, tables);
    const AttackResult r = f.attack(104);
    REQUIRE(r.ok);
    REQUIRE(r.dispatch == CombatDispatch::kRangedMutual);
    REQUIRE(f.st.units[0].men > 0);
    REQUIRE(f.st.units[0].stat8 < 80);  // the attacker's inputs moved after setup
    BattleState fresh = f.st;
    refreshUnitMorale(fresh, 0, tables);
    CHECK(f.st.units[0].stat9 == fresh.units[0].stat9);
    CHECK(f.st.units[0].stat9 != atSetup.units[0].stat9);
}

TEST_CASE("resolveAttack: the kShortNoReturn tail refresh reaches a retreated defender at its final hex "
          "(#71: 00496e00 at 48e571)", "[stage18][tail-refresh]") {
    // The [rout-store] defender routs and retreats. The found branch refreshes it at the hex it left
    // (applyFoundBranch); only the tail refresh reads its destination, here "Woods" (u2 2, TerrFx 2), whose
    // Morale is 13 against Grass's 3.
    const auto run = [](int woodsHex) {
        RangedDuel f(4, 5, 101, 102, -1, 502);
        const std::string transTsv = kTransFxHeader + "1\t1\t0\t0\tGrass\t\t\r\n2\t2\t0\t0\tWoods\t\t\r\n";
        f.transFx = parseTransFx(reinterpret_cast<const uint8_t*>(transTsv.data()), transTsv.size(), "TRANSFX.TXT");
        std::string fxTsv = kTerrFxHeader;
        for (const char* id : {"1", "2"})
            for (const char* formation : {"0", "1"})
                fxTsv += std::string(id) + "\tT\t1\t" + formation + "\tT\t0\t1\t3\t0\t3\t0\t1\t6\t2\t0\t0\t" +
                         (id[0] == '1' ? "3" : "13") + "\t1\t0\t0\t-8\t-8\t0\t0\t0\t0\t0\tT\tT\r\n";
        f.terrFx = parseTerrFx(reinterpret_cast<const uint8_t*>(fxTsv.data()), fxTsv.size(), "TERRFX.TXT");
        if (woodsHex >= 0) hexRef(f.map, woodsHex).u2 = 2;
        BattleUnit& a = f.st.units[0];
        a.stat7 = a.stat8 = a.stat10 = a.stat11 = 100;
        BattleUnit& d = f.st.units[1];
        d.stat7 = d.stat8 = 5;
        d.stat10 = d.stat11 = 0;
        const AttackResult r = f.attack(102);
        REQUIRE(r.ok);
        REQUIRE(r.dispatch == CombatDispatch::kShortNoReturn);
        REQUIRE(r.defenderOutcomeKind == CombatOutcomeKind::kRout);
        REQUIRE(f.st.units[1].men > 0);
        BattleState fresh = f.st;
        refreshUnitMorale(fresh, 1, {f.unitTypes, f.weapons, f.map, f.tileInfo, f.terrFx, f.transFx});
        return std::make_tuple(r.defenderRetreatHexId, f.st.units[1].stat9, fresh.units[1].stat9);
    };
    const int destination = std::get<0>(run(-1));
    REQUIRE(destination >= 0);
    REQUIRE(destination != 102);
    const auto [hex, stored, refreshed] = run(destination);
    REQUIRE(hex == destination);
    CHECK(stored == refreshed);
    CHECK(stored != std::get<1>(run(-1)));  // the Woods Morale really reached the stored value
}

namespace {
// #61: makeUniformTerrFx()'s Grass rows as TERRFX id 1 (Morale 3) and the same rows as id 21 with Morale 4,
// so a Grass + Abatis word resolved to 21 (abatisTransFx(21)) differs from Grass in Morale only.
TerrFxTable grassAndMoraleAbatisTerrFx() {
    std::string tsv = kTerrFxHeader;
    for (const auto& [id, morale] : {std::pair{"1", "3"}, std::pair{"21", "4"}})
        for (const char* formation : {"0", "1"})
            tsv += std::string(id) + "\tT\t1\t" + formation + "\tT\t0\t1\t3\t0\t3\t0\t1\t6\t2\t0\t0\t" + morale +
                   "\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tT\tT\r\n";
    return parseTerrFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TERRFX.TXT");
}

// Abatis on each of `hexes`, resolving as Grass (the duel runs as it would on Grass).
void withAbatis(RangedDuel& f, std::initializer_list<int> hexes) {
    f.tileInfo = abatisTileInfo();
    f.transFx = abatisTransFx();
    for (int hex : hexes) placeAbatis(f.map, hex);
}
bool hasAbatis(ScenarioMap& map, int hexId) { return (uint32_t(hexRef(map, hexId).u2) & kAbatisTerrFxBit) != 0; }

// The [rout-store] pair: a strong attacker and a defender that breaks.
void breakingDefender(RangedDuel& f) {
    BattleUnit& a = f.st.units[0];
    a.stat7 = a.stat8 = a.stat10 = a.stat11 = 100;
    BattleUnit& d = f.st.units[1];
    d.stat7 = d.stat8 = 5;
    d.stat10 = d.stat11 = 0;
}
}  // namespace

TEST_CASE("resolveAttack: a melee capture strips the captured hex's Abatis before the tail refresh, so the "
          "attacker's stat9 reads Grass (#61: 0040c920 at 48b6f6, before 48b743)",
          "[stage21][abatis]") {
    RangedDuel f(4, 5, 101, 102, -1, /*melee=*/501);
    withAbatis(f, {102});
    f.transFx = abatisTransFx(/*Morale 4=*/21);
    f.terrFx = grassAndMoraleAbatisTerrFx();
    breakingDefender(f);
    passMeleeLadder(f.st.units[0]);
    const AttackResult r = f.attack(102);
    REQUIRE(r.ok);
    REQUIRE(isMeleeDispatch(r.dispatch));
    REQUIRE(r.captured);
    REQUIRE(f.st.units[0].hexId == 102);
    CHECK_FALSE(hasAbatis(f.map, 102));
    CHECK(hexRef(f.map, 102).list3 == std::vector<int>{kGrassOverlayTileId, 99999, 99999, 99999});
    CHECK(f.st.abatisStrippedHexes == std::vector<int>{102});
    // The stored stat9 is a refresh on the stripped hex; on the Abatis it would be one point higher.
    BattleState onGrass = f.st, onAbatis = f.st;
    refreshUnitMorale(onGrass, 0, {f.unitTypes, f.weapons, f.map, f.tileInfo, f.terrFx, f.transFx});
    ScenarioMap unstripped = f.map;
    placeAbatis(unstripped, 102);
    refreshUnitMorale(onAbatis, 0, {f.unitTypes, f.weapons, unstripped, f.tileInfo, f.terrFx, f.transFx});
    CHECK(f.st.units[0].stat9 == onGrass.units[0].stat9);
    CHECK(onAbatis.units[0].stat9 == f.st.units[0].stat9 + 1);
}

TEST_CASE("resolveAttack: a melee attack that does not capture strips nothing (#61: 0040c920 only when L == 1)",
          "[stage21][abatis]") {
    RangedDuel f(4, 5, 101, 102, -1, /*melee=*/501);  // the defender's stats 100: it holds
    withAbatis(f, {101, 102});
    passMeleeLadder(f.st.units[0]);
    const AttackResult r = f.attack(102);
    REQUIRE(r.ok);
    REQUIRE(isMeleeDispatch(r.dispatch));
    REQUIRE_FALSE(r.captured);
    CHECK(hasAbatis(f.map, 101));
    CHECK(hasAbatis(f.map, 102));
    CHECK(f.st.abatisStrippedHexes.empty());
}

// #60 (pins-vp.md §5): 0045a7b0 runs once in every melee tail, after 0040c920, captured or not; no ranged
// wrapper calls it.
TEST_CASE("resolveAttack: a melee adds the VP once on its target hex, captured or held; a ranged attack adds none "
          "(#60: 0045a7b0 at 48b704, 48c2fd, 48d09c, 48dcb1)",
          "[stage38][vp][melee-vp]") {
    const VpRules shipped{.attacksToCreate = 3, .attackRegiment = 3, .attackBrigade = 6, .creationRegiment = 5,
                          .creationBrigade = 10, .hold = 0.025f};
    SECTION("a capture") {
        RangedDuel f(4, 5, 101, 102, -1, /*melee=*/501);
        f.st.vpRules = shipped;
        f.st.scenarioLevel = 2;
        hexRef(f.map, 102).list8 = {15, 5};
        breakingDefender(f);
        passMeleeLadder(f.st.units[0]);
        const AttackResult r = f.attack(102);
        REQUIRE(r.ok);
        REQUIRE(isMeleeDispatch(r.dispatch));
        REQUIRE(r.captured);
        CHECK(f.st.vpPairAt(f.map, 102) == std::array<int, 2>{21, 11});
        CHECK(f.st.vpPairs.size() == 1);
        CHECK(f.st.meleeVpCounts.empty());
    }
    SECTION("a held hex, level 3, a non-VP target: the counter") {
        RangedDuel f(4, 5, 101, 102, -1, /*melee=*/501);
        f.st.vpRules = shipped;
        f.st.scenarioLevel = 3;
        passMeleeLadder(f.st.units[0]);
        const AttackResult r = f.attack(102);
        REQUIRE(r.ok);
        REQUIRE(isMeleeDispatch(r.dispatch));
        REQUIRE_FALSE(r.captured);
        CHECK(f.st.meleeVpCountAt(f.map, 102) == 1);
        CHECK(f.st.meleeVpCountAt(f.map, 101) == 0);
        CHECK(f.st.vpPairs.empty());
    }
    SECTION("a ranged attack") {
        RangedDuel f(4, 5, 101, 104);
        f.st.vpRules = shipped;
        hexRef(f.map, 104).list8 = {15, 5};
        breakingDefender(f);
        const AttackResult r = f.attack(104);
        REQUIRE(r.ok);
        REQUIRE(r.dispatch == CombatDispatch::kRangedMutual);
        CHECK(f.st.vpPairs.empty());
        CHECK(f.st.meleeVpCounts.empty());
    }
}

TEST_CASE("resolveAttack: 0048dee0 strips the defender hex when every defender broke, never the attacker's "
          "(#61: 48e5aa..48e699)",
          "[stage21][abatis]") {
    RangedDuel f(4, 5, 101, 102, -1, /*Range 1=*/502);
    withAbatis(f, {101, 102});
    breakingDefender(f);
    const AttackResult r = f.attack(102);
    REQUIRE(r.ok);
    REQUIRE(r.dispatch == CombatDispatch::kShortNoReturn);
    REQUIRE(r.defenderOutcomeKind != CombatOutcomeKind::kNone);
    CHECK_FALSE(hasAbatis(f.map, 102));
    CHECK(hasAbatis(f.map, 101));
    CHECK(f.st.abatisStrippedHexes == std::vector<int>{102});
}

TEST_CASE("resolveAttack: 0048e740 strips the defender hex when every defender broke (#61: 48f4d5..48f505)",
          "[stage21][abatis]") {
    RangedDuel f(4, 5, 101, 104);
    withAbatis(f, {101, 104});
    breakingDefender(f);
    const AttackResult r = f.attack(104);
    REQUIRE(r.ok);
    REQUIRE(r.dispatch == CombatDispatch::kRangedMutual);
    REQUIRE(r.defenderOutcomeKind != CombatOutcomeKind::kNone);
    REQUIRE(r.attackerOutcomeKind == CombatOutcomeKind::kNone);
    CHECK_FALSE(hasAbatis(f.map, 104));
    CHECK(hasAbatis(f.map, 101));
    CHECK(f.st.abatisStrippedHexes == std::vector<int>{104});
}

TEST_CASE("resolveAttack: 0048e740 strips the attacker's hex when its slot broke and keeps a held defender hex "
          "(#61: 48f50d..48f53c)",
          "[stage21][abatis]") {
    RangedDuel f(4, 5, 101, 104);  // the case above the RangedDuel: the attacker routs, kept on 101
    withAbatis(f, {101, 104});
    const AttackResult r = f.attack(104);
    REQUIRE(r.ok);
    REQUIRE(r.dispatch == CombatDispatch::kRangedMutual);
    REQUIRE(r.defenderOutcomeKind == CombatOutcomeKind::kNone);
    REQUIRE(r.attackerOutcomeKind == CombatOutcomeKind::kRout);
    REQUIRE(f.st.units[0].hexId == 101);
    CHECK_FALSE(hasAbatis(f.map, 101));
    CHECK(hasAbatis(f.map, 104));
    CHECK(f.st.abatisStrippedHexes == std::vector<int>{101});
}

TEST_CASE("resolveAttack: the ranged attacker's terrain pair runs after the forward fire and before the defender "
          "morale checks (#73: 48ed5d/48ed6d, 48e34d/48e35d)", "[stage18][terrain-pair]") {
    for (const auto& [weaponId, defenderHex] : std::vector<std::pair<int, int>>{{506, 104}, {502, 102}}) {
        INFO("weapon " << weaponId);
        // The [rout-store] defender: routCheck fires, so its check leaves a kind-6 health record.
        RangedDuel f(4, 5, 101, defenderHex, -1, weaponId);
        f.terrFx = grassTerrFx(6, 6, 0, 0);
        BattleUnit& a = f.st.units[0];
        a.stat7 = a.stat8 = a.stat10 = a.stat11 = 100;
        BattleUnit& d = f.st.units[1];
        d.stat7 = d.stat8 = 5;
        d.stat10 = d.stat11 = 0;
        const AttackResult r = f.attack(defenderHex);
        REQUIRE(r.ok);
        REQUIRE(r.defenderOutcomeKind == CombatOutcomeKind::kRout);
        const size_t attackerPair = firstRecord(r, 0, DecrementSource::kTerrain, 4);
        const size_t defenderCheck = firstRecord(r, 1, DecrementSource::kRoutHealth, 6);
        REQUIRE(defenderCheck < r.decrementLog.size());
        CHECK(attackerPair < defenderCheck);
        CHECK(firstRecord(r, 1, DecrementSource::kHotLead, 3) < attackerPair);
    }
}

TEST_CASE("resolveAttack: the ranged and short wrappers sample the Firepower row's after sums before 0048dee0's "
          "tail refresh (0048f7a0 at 48e562, 48f560; #97)",
          "[stage26][report]") {
    const auto term = [](const RangedDuel& f, const BattleState& st, int idx) {
        return roundHalfAway(unitFireEstimate(st, idx, f.unitTypes, f.weapons, 0) * 0.05);
    };
    // CR 1 setup's stat9 refresh of both slots (#99), which the "before" terms read.
    const auto atSetup = [](const RangedDuel& f) {
        return stateAtSetup(f.st, {f.unitTypes, f.weapons, f.map, f.tileInfo, f.terrFx, f.transFx}, {1, 0});
    };
    SECTION("kShortNoReturn: the attacker cell holds the stat9 it had before the tail's CR 0x1c") {
        RangedDuel f(4, 5, 101, 102, -1, 502);
        f.st.scenarioLevel = 3;
        passDifficultyGate(f.st.units[0]);
        f.st.units[0].men = f.st.units[0].origMen = 20000;  // a term large enough to show one point of stat9
        const BattleState before = atSetup(f);
        const AttackResult r = f.attack(102);
        REQUIRE(r.ok);
        REQUIRE(r.dispatch == CombatDispatch::kShortNoReturn);
        REQUIRE(f.st.units[1].men > 0);
        // No return fire and no attacker refresh between setup and the tail: only the tail moved the
        // attacker's stat9 from its setup value.
        REQUIRE(f.st.units[0].men == before.units[0].men);
        BattleState atSample = f.st;
        atSample.units[0].stat9 = before.units[0].stat9;
        REQUIRE(term(f, atSample, 0) != term(f, f.st, 0));
        CHECK(r.attackerFirePowerDelta == term(f, atSample, 0) - term(f, before, 0));
    }
    SECTION("kRangedMutual (no tail refresh): a surviving defender's cell is its final term minus its first") {
        RangedDuel f(4, 5, 101, 103);
        f.st.scenarioLevel = 3;
        passDifficultyGate(f.st.units[0]);
        const BattleState before = atSetup(f);
        const AttackResult r = f.attack(103);
        REQUIRE(r.ok);
        REQUIRE(r.dispatch == CombatDispatch::kRangedMutual);
        REQUIRE(f.st.units[1].men > 0);
        REQUIRE(f.st.units[1].men < before.units[1].men);
        CHECK(r.defenderFirePowerDelta == term(f, f.st, 1) - term(f, before, 1));
        CHECK(r.attackerFirePowerDelta == term(f, f.st, 0) - term(f, before, 0));
        CHECK(r.defenderFirePowerDelta != 0);
    }
}

// ---------------------------------------------------------------------------
// #86 (combat.md Stage 29): the attacker slot [0x519e48] starts as the attacker's +0xac (CR 1 setup
// 496024/49602a), and the order path has no +0xac gate, so a routed (2) unit can open a ranged or short
// attack. The cases below set the attacker's outcomeCode directly; each pairs with the same attack at 0.
// ---------------------------------------------------------------------------
namespace {
void giveWeapon(RangedDuel& f, int unitIdx, const char* weaponId) {
    for (size_t i = 0; i < f.weapons.rows.size(); ++i)
        if (f.weapons.rows[i][0] == weaponId) f.st.units[size_t(unitIdx)].weaponIdx = int(i);
}
// A kRangedMutual duel whose defender carries Range 1 (out of return reach, so no return round), so the
// 0048e740 attacker check never runs (48f251): the seed alone decides the attacker slot.
RangedDuel uncheckedRangedDuel(int partnerHex = -1) {
    RangedDuel f(5, 7, 202, 204, partnerHex);
    giveWeapon(f, 1, "502");
    BattleUnit& a = f.st.units[0];
    a.stat7 = a.stat8 = a.stat10 = a.stat11 = 100;
    return f;
}
}  // namespace

TEST_CASE("resolveAttack: a routed kRangedMutual attacker whose check does not run takes the attacker block from "
          "its seed: collapsed, kept on its own hex, and its Abatis stripped (#86: 49602a, 48f42f..48f46c, 48f51b)",
          "[stage29][seed]") {
    const auto run = [](int seed) {
        RangedDuel f = uncheckedRangedDuel();
        withAbatis(f, {202, 204});
        f.st.units[0].formation = 1;
        f.st.units[0].outcomeCode = seed;
        const AttackResult r = f.attack(204);
        REQUIRE(r.ok);
        REQUIRE(r.dispatch == CombatDispatch::kRangedMutual);
        REQUIRE(r.defenderOutcomeKind == CombatOutcomeKind::kNone);
        CHECK_FALSE(hasRoutHealthRecord(r, 0));  // no check, so no 48f2be store
        return std::make_tuple(r, f.st, hasAbatis(f.map, 202));
    };
    const auto [r0, st0, abatis0] = run(0);
    CHECK(r0.attackerOutcomeKind == CombatOutcomeKind::kNone);
    CHECK(st0.units[0].formation == 1);
    CHECK(abatis0);
    CHECK(st0.abatisStrippedHexes.empty());

    const auto [r2, st2, abatis2] = run(2);
    CHECK(r2.attackerOutcomeKind == CombatOutcomeKind::kRout);
    CHECK(r2.attackerRetreatHexId == 202);  // a lone unlifted attacker is admitted on its own hex (4989d9)
    CHECK(st2.units[0].hexId == 202);
    CHECK(st2.units[0].formation == 0);  // 48f450
    CHECK(st2.units[0].outcomeCode == 2);
    CHECK_FALSE(abatis2);  // 48f53c
    CHECK(st2.abatisStrippedHexes == std::vector<int>{202});
    // 0048e740's forward fire has no attacker-slot scale (48ee31..48ee66 belongs to the counter-battery shot).
    CHECK(r2.defenderCasualties == r0.defenderCasualties);
    CHECK(r2.defenderCasualties > 0);
}

TEST_CASE("resolveAttack: a routed stacked kRangedMutual attacker is relocated by 00498990 from its seed "
          "(#86: 48f4bd)",
          "[stage29][seed]") {
    for (const int seed : {0, 2}) {
        INFO("seed=" << seed);
        RangedDuel f = uncheckedRangedDuel(/*partnerHex=*/202);
        f.st.units[0].outcomeCode = seed;
        const AttackResult r = f.attack(204);
        REQUIRE(r.ok);
        REQUIRE(r.defenderOutcomeKind == CombatOutcomeKind::kNone);
        // Step 1 refuses the shared hex, step 2 takes 204's other neighbour 203.
        CHECK(f.st.units[0].hexId == (seed == 0 ? 202 : 203));
        CHECK(r.attackerOutcomeKind == (seed == 0 ? CombatOutcomeKind::kNone : CombatOutcomeKind::kRout));
    }
}

TEST_CASE("resolveAttack: a seed of 1 with no check takes 00498990's slot-1 tail (#86: 48f48d, 498b85)",
          "[stage29][seed]") {
    RangedDuel f = uncheckedRangedDuel();
    f.st.units[0].outcomeCode = 1;
    f.st.units[0].formation = 1;
    f.st.units[0].supply = 5;
    const AttackResult r = f.attack(204);
    REQUIRE(r.ok);
    CHECK(r.attackerOutcomeKind == CombatOutcomeKind::kRetreat);
    CHECK(f.st.units[0].supply == 2);  // the flat -1, then -2
    CHECK(f.st.units[0].formation == 1);  // no collapse for a slot of 1
}

TEST_CASE("resolveAttack: the kRangedMutual attacker check starts from the seed: a routed attacker that routCheck "
          "spares stays 2 without 00463f20 (48f30e); a seed of 1 is overwritten by it (48f323)",
          "[stage29][seed]") {
    // The default duel: a standing Range 5 defender, so the check runs. A strong attacker stands fast in both
    // routCheck and retreatCheck.
    const auto run = [](int seed) {
        RangedDuel f(4, 5, 101, 104);
        BattleUnit& a = f.st.units[0];
        a.stat7 = a.stat8 = a.stat10 = a.stat11 = 100;
        standInLine(f.st.units[1]);  // isolate the seed from the 00463840 surprise bonus
        f.st.units[1].men = f.st.units[1].origMen = 500;  // stands even with the lone-target bonus
        a.outcomeCode = seed;
        const AttackResult r = f.attack(104);
        REQUIRE(r.ok);
        REQUIRE(r.defenderOutcomeKind == CombatOutcomeKind::kNone);
        REQUIRE(f.st.units[0].men > 0);
        CHECK_FALSE(hasRoutHealthRecord(r, 0));
        return r.attackerOutcomeKind;
    };
    CHECK(run(0) == CombatOutcomeKind::kNone);
    CHECK(run(1) == CombatOutcomeKind::kNone);
    CHECK(run(2) == CombatOutcomeKind::kRout);
}

TEST_CASE("resolveAttack: 0048dee0 scales its shot by the seeded slot, x0.25 for 1 and x1/6 for 2, rounded "
          "(#86: 48e133..48e184)",
          "[stage29][seed]") {
    // The seam fixes the 004654d0 amount; the scaled amount is what reaches 00462700.
    const auto casualties = [](int seed, int amount) {
        RangedDuel f(4, 5, 101, 102, -1, /*Range 1=*/502);
        passDifficultyGate(f.st.units[0]);
        for (BattleUnit& u : f.st.units) u.men = u.origMen = 4000;
        f.st.units[0].outcomeCode = seed;
        AttackTestSeam seam;
        seam.attackerFirePower = {amount};
        seam.noLeaderHit = true;
        AttackOptions opts;
        opts.testSeam = &seam;
        FixedRng rng(40);
        const AttackResult r =
            resolveAttack(f.st, 0, 102, {f.unitTypes, f.weapons, f.map, f.tileInfo, f.terrFx, f.transFx}, rng,
                          nullptr, opts);
        REQUIRE(r.ok);
        REQUIRE(r.dispatch == CombatDispatch::kShortNoReturn);
        return r.defenderCasualties;
    };
    CHECK(scaleBySlotOutcome(1000, 1) == 250);
    CHECK(scaleBySlotOutcome(1000, 2) == 167);  // 00475250 rounds half away from zero, not _ftol alone
    CHECK(scaleBySlotOutcome(1002, 1) == 251);  // 250.5
    CHECK(scaleBySlotOutcome(1000, 3) == 1000);
    REQUIRE(casualties(0, 1000) != casualties(0, 250));
    CHECK(casualties(1, 1000) == casualties(0, 250));
    CHECK(casualties(2, 1000) == casualties(0, 167));  // 166.67 rounds up
    CHECK(casualties(2, 1003) == casualties(0, 167));  // 167.17 rounds down
    CHECK(casualties(0, 1000) != casualties(0, 167));
}

TEST_CASE("resolveAttack: a seeded 0048dee0 attacker skips the defenders' 00463df0 pass and its store "
          "(#86: 48e387)",
          "[stage29][seed]") {
    // The [rout-store] pair: unseeded, routCheck routs the defender (stat7 <- 1, 004671a0(D, 0, 6)).
    const auto run = [](int seed) {
        RangedDuel f(4, 5, 101, 102, -1, 502);
        breakingDefender(f);
        f.st.units[1].stat7 = f.st.units[1].stat8 = 20;  // still under the breakpoint, above the decrements' reach
        f.st.units[0].outcomeCode = seed;
        const AttackResult r = f.attack(102);
        REQUIRE(r.ok);
        REQUIRE(r.dispatch == CombatDispatch::kShortNoReturn);
        return std::make_pair(r, f.st);
    };
    const auto [r0, st0] = run(0);
    REQUIRE(r0.defenderOutcomeKind == CombatOutcomeKind::kRout);
    CHECK(hasRoutHealthRecord(r0, 1));
    CHECK(st0.units[1].stat7 == 1);
    const auto [r2, st2] = run(2);
    CHECK_FALSE(hasRoutHealthRecord(r2, 1));
    CHECK(st2.units[1].stat7 > 1);
    // 0048dee0 has no attacker block: the seeded attacker is not collapsed and keeps its presentation kind; its
    // 00498990(0) re-places it on its own hex (48e54c).
    CHECK(r2.attackerOutcomeKind == CombatOutcomeKind::kNone);
    CHECK(st2.units[0].hexId == 101);
    SECTION("0048e740 has no such test: a seeded ranged attacker's defender still takes 00463df0 and its store") {
        RangedDuel f(4, 5, 101, 104);
        breakingDefender(f);
        f.st.units[0].outcomeCode = 2;
        const AttackResult r = f.attack(104);
        REQUIRE(r.ok);
        REQUIRE(r.dispatch == CombatDispatch::kRangedMutual);
        CHECK(hasRoutHealthRecord(r, 1));
    }
}

TEST_CASE("resolveAttack: 0048dee0's 00462190 reads the seeded attacker slot (#86: 46231d..46237a)",
          "[stage29][seed]") {
    // Seed 2 with an amount six times the unseeded one gives the same shot; the defender stands either way
    // (stats 100), so only 00462190's attacker input differs.
    const auto run = [](int seed, int amount) {
        RangedDuel f(4, 5, 101, 102, -1, 502);
        passDifficultyGate(f.st.units[0]);
        f.st.units[0].outcomeCode = seed;
        AttackTestSeam seam;
        seam.attackerFirePower = {amount};
        seam.noLeaderHit = true;
        AttackOptions opts;
        opts.testSeam = &seam;
        FixedRng rng(40);
        const AttackResult r =
            resolveAttack(f.st, 0, 102, {f.unitTypes, f.weapons, f.map, f.tileInfo, f.terrFx, f.transFx}, rng,
                          nullptr, opts);
        REQUIRE(r.ok);
        REQUIRE(r.defenderOutcomeKind == CombatOutcomeKind::kNone);
        return r;
    };
    const AttackResult r0 = run(0, 100);
    const AttackResult r2 = run(2, 600);
    REQUIRE(r2.defenderCasualties == r0.defenderCasualties);
    REQUIRE(r2.attackerCasualties == r0.attackerCasualties);
    const auto expected = [&](CombatOutcomeKind attackerOutcome) {
        return comboMoraleAndVp(200, attackerOutcome, {{200 - r0.defenderCasualties, CombatOutcomeKind::kNone}},
                                {200, 200, 0}, {{200, 200 - r0.defenderCasualties, r0.defenderCasualties}});
    };
    REQUIRE(r0.defenderMoraleChange == expected(CombatOutcomeKind::kNone).defenderDelta);
    CHECK(r2.defenderMoraleChange == expected(CombatOutcomeKind::kRout).defenderDelta);
    CHECK(r2.attackerMoraleChange == expected(CombatOutcomeKind::kRout).attackerPoolDelta);
    CHECK(r2.defenderMoraleChange != r0.defenderMoraleChange);
}

TEST_CASE("resolveAttack: a seeded-2 0048dee0 attacker hands the defender's side its supply through 00498990(0)'s "
          "00497760 (48e54c, 498bc6, 497dad; Stage 43 audit S1)",
          "[stage43][seed]") {
    const auto run = [](int seed) {
        RangedDuel f(4, 5, 101, 102, -1, /*Range 1=*/502);
        passDifficultyGate(f.st.units[0]);
        f.st.units[0].outcomeCode = seed;
        f.st.units[0].supply = 5;
        const BattleState before = f.st;
        const AttackResult r = f.attack(102);
        REQUIRE(r.ok);
        REQUIRE(r.dispatch == CombatDispatch::kShortNoReturn);
        return std::make_tuple(r, before, f.st);
    };
    SECTION("seed 2: the whole supply after the flat cost goes to side 1, in the Defender cell") {
        const auto [r, before, after] = run(2);
        const BattleUnit& a = before.units[0];
        const int left = a.supply - r.supplyCost;
        REQUIRE(left > 0);
        const WeaponSupplyInfo w = weaponSupplyInfo(a, RangedDuel(4, 5, 101, 102, -1, 502).weapons);
        REQUIRE(w.fullSupply > 0);
        const int expected = w.supplyCost * after.units[0].men * left / w.fullSupply;
        REQUIRE(expected > 0);
        CHECK(after.units[0].supply == 0);
        CHECK(after.units[0].hexId == 101);
        REQUIRE(r.routFlights.size() == 1);
        CHECK(r.routFlights[0].exit == RoutExit::kFled);
        CHECK(r.supplyCaptured[1] == expected);
        CHECK(after.supplyPool[1] - before.supplyPool[1] == expected);
        CHECK(after.losses.supplyCaptured[1] - before.losses.supplyCaptured[1] == expected);
        CHECK(after.supplyPool[0] == before.supplyPool[0]);
    }
    SECTION("seed 0: nothing is captured from the attacker") {
        const auto [r, before, after] = run(0);
        CHECK(after.units[0].supply == before.units[0].supply - r.supplyCost);
        CHECK(r.supplyCaptured[1] == 0);
    }
}

TEST_CASE("resolveAttack: 0048dee0's defender flees with the attacker lifted, so its ZOC does not stop the flight "
          "(004974c0 48e440; DEVIATION #51 covers only the check)",
          "[stage44]") {
    RangedDuel f(20, 20, 1010, 1011, -1, /*Range 1=*/502);
    f.unitTypes.header.push_back("ZOC");
    for (auto& row : f.unitTypes.rows) row.push_back("1");
    for (auto& row : f.unitTypes.rows)
        if (row[0] == "9002") row[1] = "15";  // the defender's full MP: a flight of round(15 x 0.6667) = 10
    BattleUnit& a = f.st.units[0];
    a.formation = 1;  // projects its ZOC (movement.cpp isZocHex)
    a.stat7 = a.stat8 = a.stat10 = a.stat11 = 100;
    BattleUnit& d = f.st.units[1];
    d.stat7 = d.stat8 = 5;
    d.stat10 = d.stat11 = 0;
    MapHex& supply = hexRef(f.map, 1005);  // behind the attacker: the flight passes it
    supply.list18 = {0, 1};
    const AttackResult r = f.attack(1011);
    REQUIRE(r.ok);
    REQUIRE(r.dispatch == CombatDispatch::kShortNoReturn);
    REQUIRE(r.defenderOutcomeKind == CombatOutcomeKind::kRout);
    REQUIRE(r.routFlights.size() == 1);
    CHECK(r.defenderRetreatHexId == 1012);  // 00498be0: straight back from 1010
    // From 1012 toward 1005 round the two combat hexes (99999 in the flood), the flight ends on 1110, next to
    // the attacker: with it on the board, its ZOC would have sent the path wide (1210).
    CHECK(r.routFlights[0].fromHexId == 1012);
    CHECK(r.routFlights[0].stopHexId == 1110);  // the decision flood also floods with the attack's hexes
    CHECK(r.routFlights[0].toHexId == 1110);
    CHECK(hexDistance(1110, 1010) == 1);
    CHECK(f.st.units[1].hexId == 1110);
    CHECK(f.st.units[0].hexId == 1010);  // re-placed on its hex
    CHECK(f.st.unitsAt(1010) == std::vector<int>{0});
}

TEST_CASE("resolveAttack: 0048e740 never lifts its attacker, so a routed defender's flight goes round its ZOC",
          "[stage44]") {
    // The 0048dee0 board above with Range 5 weapons: the same adjacent attack is kRangedMutual, whose defender
    // flees with the attacker on the board.
    RangedDuel f(20, 20, 1010, 1011);
    f.unitTypes.header.push_back("ZOC");
    for (auto& row : f.unitTypes.rows) row.push_back("1");
    for (auto& row : f.unitTypes.rows)
        if (row[0] == "9002") row[1] = "15";
    BattleUnit& a = f.st.units[0];
    a.formation = 1;
    a.stat7 = a.stat8 = a.stat10 = a.stat11 = 100;
    BattleUnit& d = f.st.units[1];
    d.stat7 = d.stat8 = 5;
    d.stat10 = d.stat11 = 0;
    MapHex& supply = hexRef(f.map, 1005);
    supply.list18 = {0, 1};
    const AttackResult r = f.attack(1011);
    REQUIRE(r.ok);
    REQUIRE(r.dispatch == CombatDispatch::kRangedMutual);
    REQUIRE(r.defenderOutcomeKind == CombatOutcomeKind::kRout);
    REQUIRE(r.routFlights.size() == 1);
    CHECK(r.routFlights[0].fromHexId == 1012);
    CHECK(r.routFlights[0].toHexId == 1210);  // lifted, it would end on 1110 next to the attacker
    CHECK(f.st.units[1].hexId == 1210);
    CHECK(f.st.units[0].hexId == 1010);
}

TEST_CASE("resolveAttack: a seeded-2 0048dee0 attacker at its flee target is early-deleted at the attack's tail; "
          "the roster keeps its indices (DEVIATION #224)",
          "[stage44][seed][stack101]") {
    const auto duel = [](int fleeMode) {
        RangedDuel f(4, 5, 101, 102, /*partnerHex=*/301, /*Range 1=*/502);
        passDifficultyGate(f.st.units[0]);
        f.st.units[0].outcomeCode = kOutcomeRouted;
        f.st.units[0].supply = 5;
        BattleUnit extra = f.st.units[2];
        extra.rosterIndex = 3;
        f.st.addUnit(extra);
        f.st.moveUnit(2, 302);
        f.st.moveUnit(2, 301);
        REQUIRE(f.st.unitsAt(301) == std::vector<int>{3, 2});
        f.st.units[0].fleeMode = fleeMode;
        f.st.units[0].fleeTargetHexId = 101;  // 00497eb0: with mode 2, the target is its own hex
        return f;
    };
    RangedDuel f = duel(2);
    const BattleState before = f.st;
    const AttackResult r = f.attack(102);
    REQUIRE(r.ok);
    REQUIRE(r.dispatch == CombatDispatch::kShortNoReturn);
    REQUIRE(r.routFlights.size() == 1);
    CHECK(r.routFlights[0].unitIdx == 0);
    CHECK(r.routFlights[0].exit == RoutExit::kEarlyDelete);
    REQUIRE(f.st.units.size() == before.units.size());  // no slot shifted under the attack
    CHECK(f.st.units[0].outcomeCode == kOutcomeRemoved);
    CHECK(f.st.units[0].men == 0);
    CHECK(f.st.units[1].side == 1);
    CHECK(f.st.units[1].hexId == 102);
    CHECK(f.st.units[2].hexId == 301);
    CHECK(f.st.removalsPendingThisAttack.empty());  // resolveAttack's tail cleared it
    CHECK(f.st.unitsAt(301) == std::vector<int>{2, 3});
    // 497829 takes no supply: the unit leaves with what the flat cost left it.
    CHECK(r.supplyCaptured[1] == 0);
    CHECK(f.st.units[0].supply == 5 - r.supplyCost);
    // 00462190 still reads the attacker's men (the record is deleted only at the tail), so the Morale/VPs row
    // matches an attacker that fled and stayed (mode 0: no early delete).
    RangedDuel stayed = duel(0);
    const AttackResult rs = stayed.attack(102);
    REQUIRE(rs.routFlights.size() == 1);
    REQUIRE(rs.routFlights[0].exit == RoutExit::kFled);
    CHECK(stayed.st.unitsAt(301) == std::vector<int>{3, 2});
    CHECK(r.attackerMoraleChange == rs.attackerMoraleChange);
    CHECK(r.defenderMoraleChange == rs.defenderMoraleChange);
}


TEST_CASE("Long fire credits a standing opponent when the attacker breaks", "[rangebreak42]") {
    RangedDuel f(5, 7, 202, 204, 202);
    const auto result = f.attack(204);
    REQUIRE(result.ok);
    REQUIRE(result.attackerOutcomeKind == CombatOutcomeKind::kRout);
    REQUIRE(hasRoutHealthRecord(result, 0));
    CHECK(f.st.units[0].historyStat == -3 - 4);
    CHECK(f.st.units[1].historyStat == 6 + 4);
    CHECK(f.st.units[2].historyStat == -3);  // side loss only
}
