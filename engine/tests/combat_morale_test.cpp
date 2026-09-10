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
#include <vector>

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


// ---------------------------------------------------------------------------
// Stage 8 W1-A gap 3 fix round (spec-review correction): routCheck's own
// FUN_004677a0-based pre-checks are the PRIMARY gate, not an unmodeled
// refinement layered after the ratio -- control reaches the 4:1
// overwhelming-force ratio ONLY once a unit's own stat7 AND stat8 have
// BOTH already fallen below a leader-derived `breakPoint` AND a combined
// leader+stat9+deficit score stays <= 89 (combat.cpp's own routCheck
// citation has the full derivation). No leader (leaderInfluenceValue=0.0)
// gives breakPoint=round((200-0)*0.2-10)=30 -- every test below that needs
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
    // This fixture's own casualty count (~17%, far lighter than T5's ~50% --
    // the five extra blocker units here change the RNG draw sequence)
    // clears either floor with margin regardless.
    st.units[1].stat7 = 99;
    st.units[1].stat8 = 99;
    st.units[1].stat10 = 99;
    st.units[1].stat11 = 99;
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

TEST_CASE("findRetreatHex: an escape hex holding ONE Stack-compatible friendly (infantry retreating "
          "onto an artillery occupant) is a legal retreat destination, not a hard block (issue #9 fix, "
          "mutation-sensitive) [RE 0048a490 + 004dca30]") {
    // Mover (infantry, Stack=1) at (1,1)=101; awayFromHex=(1,0)=100 (the
    // attacker's direction, the facing dir, skipped). hexNeighbors(1,1)
    // (odd column) gives the other five directions as 200, 201, 102, 1, 0.
    // Four are enemy-side hard blocks (200, 201, 1, 0); the fifth (102)
    // holds a FRIENDLY artillery occupant (Stack=2, mover's Stack=1 --
    // different, so stackPairAllowed admits it). Before this fix,
    // findRetreatHex is empty-hex-only (combat.h/combat.cpp's own KNOWN
    // DISCREPANCY note), so 102 only qualifies for the one-ring-deeper
    // fallback queue -- and that next ring is fully sealed too: 102's own
    // neighbours are 101/201/1 (already visited from ring 0), 103 (off this
    // 3x3 map), and 202/2 (additional enemy blocks below). So the OLD code
    // returns nullopt (trapped -> destroyed by resolveRetreatOrDestroy). The
    // FIX admits 102 directly at ring 0, same priority as an empty hex --
    // `0048a490`'s own `FUN_004dca30` gate makes no empty-vs-occupied
    // distinction (combat.md's Stage 8 Task 4 note).
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, /*hex*/101, 0, 9001, 5, /*men=*/100, /*origMen=*/100),  // mover: infantry
         makeUnit(2000, 0, /*hex*/102, 0, 9007, 5, /*men=*/100, /*origMen=*/100),  // friendly artillery (Stack=2)
         makeUnit(3000, 1, /*hex*/200, 0, 9001, 5, /*men=*/50, /*origMen=*/50),    // enemy hard blocks (ring 0)
         makeUnit(3001, 1, /*hex*/201, 0, 9001, 5, /*men=*/50, /*origMen=*/50),
         makeUnit(3002, 1, /*hex*/1, 0, 9001, 5, /*men=*/50, /*origMen=*/50),
         makeUnit(3003, 1, /*hex*/0, 0, 9001, 5, /*men=*/50, /*origMen=*/50),
         makeUnit(3004, 1, /*hex*/202, 0, 9001, 5, /*men=*/50, /*origMen=*/50),    // seals 102's own ring-1
         makeUnit(3005, 1, /*hex*/2, 0, 9001, 5, /*men=*/50, /*origMen=*/50)},
        unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);

    const std::optional<int> hex =
        findRetreatHex(st, /*unitIdx=*/0, /*awayFromHex=*/100, unitTypes, map, tileInfo, terrFx, transFx);
    REQUIRE(hex.has_value());
    CHECK(*hex == 102);
}

TEST_CASE("findRetreatHex: negative twin -- a same-Stack friendly occupant (infantry onto infantry) "
          "still traps, only a Stack-compatible occupant is admitted (issue #9 negative guard) "
          "[RE 0048a490 + 004dca30]") {
    // Identical geometry/blockers to the positive test above, but hex 102
    // holds a friendly INFANTRY unit (Stack=1, same as the mover) instead of
    // artillery. stackPairAllowed(1,1) is false (same Stack never mixes),
    // so 102 does NOT qualify for direct admission even under the fix; it
    // only queues as 0048a490's own occupancy==1-same-side fallback ring
    // root, and that next ring is fully sealed by the same blockers -- so
    // findRetreatHex still returns nullopt (trapped -> destroyed).
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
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
        findRetreatHex(st, /*unitIdx=*/0, /*awayFromHex=*/100, unitTypes, map, tileInfo, terrFx, transFx);
    CHECK_FALSE(hex.has_value());
}

TEST_CASE("findRetreatHex: a Stack-compatible occupied hex is not deprioritized behind an empty hex at "
          "the same away-distance -- 0048a490's admission gate treats them identically, direction order "
          "is the only tie-break (issue #9 ordering pin) [RE 0048a490 + 004dca30]") {
    // Same base geometry as the "retreats to a hex FARTHER..." test above:
    // defender @ 202 (even col), awayFromHex=302. Away-distances: 201->1,
    // 303->1, 203->2, 103->2, 102->2 -- a three-way tie for farthest, tie-
    // broken by hexNeighbors' own fixed index order: 203 (idx3) before 103
    // (idx4) before 102 (idx5). Hard-block 203 (enemy side) to remove the
    // otherwise-winning tied hex; put a Stack-compatible friendly artillery
    // at 103 (checked SECOND in tie order) and leave 102 (checked THIRD)
    // empty. 0048a490's own admission gate (`FUN_004dca30`) makes no empty-
    // vs-occupied distinction (combat.md's Stage 8 Task 4 note) -- so 103
    // wins here purely because it is reached first in the tie order, NOT
    // because 102 is skipped for being empty. If the port instead preferred
    // empty hexes ahead of stack-compatible ones, 102 would win; it does
    // not.
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(4, 4);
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
        findRetreatHex(st, /*unitIdx=*/0, /*awayFromHex=*/302, unitTypes, map, tileInfo, terrFx, transFx);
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
    // own attackNumber threshold directly to pin one case of each, closing
    // that gap.
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    // calcAttackNumber (combat.cpp:1087-1123): attackNumber =
    // (stat9*4*0.2 - terrainTerm)*0.02 = stat9*0.016 - terrainTerm*0.02 (no
    // leader -> leaderStat=0; elevation stays a hardcoded 0.0 stub, issue #17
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
        st.units[0].stat7 = 100;   // clears retreatCheck's own stat<2 low-org-stat escape hatch (combat.cpp:1161)
        st.units[0].stat8 = 100;   // (this unit's OWN stats -- the opponent's are never read by that gate)
        st.units[0].stat9 = stat9;  // the ONLY term calcAttackNumber's friendlyCount reads (post-fix)
        st.units[1].stat7 = 100;   // opponent: comparably strong (W1-A gap-2 citation above) -- defeats
        st.units[1].stat8 = 100;   // "well-supported" so the attackNumber band actually decides
        return resolveMoraleOutcome(st, /*unitIdx=*/0, /*opponentIdx=*/1, /*awayFromHex=*/st.units[1].hexId,
                                    unitTypes, weapons, terrFx, transFx, tileInfo, map);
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
    map.hexes[0].tileId = 1;
    map.hexes[0].list3 = {99999, 99999, 99999, 99999};
    map.hexes[1].hexId = 100;  // col 1, row 0 -- the OPPONENT's hex
    map.hexes[1].tileId = 2;
    map.hexes[1].list3 = {99999, 99999, 99999, 99999};

    const std::string tileInfoTsv =
        "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
        "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
        "1\t1\tGrass\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n"
        "2\t2\tHills\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";
    const TileInfoTable tileInfo =
        parseTileInfo(reinterpret_cast<const uint8_t*>(tileInfoTsv.data()), tileInfoTsv.size(), "TILEINFO.TXT");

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
    const double usingUnitOwnHex = ((60.0 * 4.0 + 0.0) * 0.2 - 5.0) * 0.02;    // WRONG (the reverted bug)
    const double usingOpponentHex = ((60.0 * 4.0 + 0.0) * 0.2 - 40.0) * 0.02;  // CORRECT (this fix)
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

TEST_CASE("resolveRetreatOrDestroy: BattleUnit::outcomeCode is stamped 2 on a legal-hex kRout, and "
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
        const MoraleOutcomeResult out = resolveMoraleOutcome(st, 0, 1, st.units[1].hexId, unitTypes, weapons,
                                                              terrFx, transFx, tileInfo, map);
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
// Stage 9 Task 9: historyStat accumulator, CR 0x18
// (CR_ATTACKER_UPDATE_HISTORY_STAT). combat.cpp's own resolveAttack citation
// has the full RE trail (raw-disasm-confirmed dead call args, discriminant
// table, live-site census, clamp). CR 0x19 (the defender echo) has no live
// dispatch site anywhere -- not ported, and guarded against below.
// ---------------------------------------------------------------------------

TEST_CASE("resolveAttack: CR 0x18 fires for a kMelee attacker whose own predictBreakOutcome "
          "resolves kRout, decrementing historyStat by exactly 3, and leaves the defender's own "
          "slot untouched (CR 0x19 confirmed dead) [RE 00492130:174-188 (CR 0x18 dispatch), "
          "0048aba0:608 (the ONLY live call site, discriminant 9), FUN_004685c0 case 9 raw-disasm "
          "0x46874d = -3]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(2, 2);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    // Attacker keeps makeUnit's own default org stats (stat7/8/9=0) --
    // predictBreakOutcome's own stat<2 escape hatch (combat.h's own
    // citation, the SAME one retreatCheck/routCheck rely on elsewhere in
    // this file) always resolves kRout for it, regardless of the defender.
    // Weapon 501 (Range=0) -> kMelee dispatch (no attackedFromDir log
    // pre-set, so never kRearAttack).
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/100, /*origMen=*/100),
         makeUnit(2000, 1, 1, 0, 9002, 5, /*men=*/100, /*origMen=*/100)},
        unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[1].supply = 8;
    REQUIRE(st.units[0].historyStat == 0);
    REQUIRE(st.units[1].historyStat == 0);

    FixedRng rng(40);
    const AttackResult r = resolveAttack(st, 0, 1, unitTypes, weapons, terrFx, transFx, tileInfo, map, rng, nullptr);
    REQUIRE(r.ok);
    REQUIRE(r.dispatch == CombatDispatch::kMelee);
    CHECK(st.units[0].historyStat == -3);
    // Mutation guard: CR 0x19 has no live dispatch site -- the defender's
    // own slot must stay exactly 0, not also decrement.
    CHECK(st.units[1].historyStat == 0);
}

TEST_CASE("resolveAttack: CR 0x18's own clamp only engages at the floor, -20 -- an attacker mid-range "
          "decrements freely, one that would overshoot the floor lands exactly on it, not past it "
          "[RE FUN_0048f760 raw-disasm: `< -0x14` -> exactly -20 (bytes ec ff ff ff), reproduced via "
          "std::clamp]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(2, 2);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    auto runOnce = [&](int startingHistoryStat) {
        ScenarioSet set = makeSet(
            {makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/100, /*origMen=*/100),
             makeUnit(2000, 1, 1, 0, 9002, 5, /*men=*/100, /*origMen=*/100)},
            unitTypes, weapons);
        for (auto& u : set.roster.units) u.weaponId = 501;
        set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
        BattleState st = buildBattleState(set);
        st.units[0].supply = 8;
        st.units[1].supply = 8;
        // Stands in for "N-1 prior CR 0x18 events already accumulated" --
        // the clamp's own boundary behavior doesn't depend on HOW the field
        // got there, only on what the NEXT -3 does to it.
        st.units[0].historyStat = startingHistoryStat;
        FixedRng rng(40);
        const AttackResult r =
            resolveAttack(st, 0, 1, unitTypes, weapons, terrFx, transFx, tileInfo, map, rng, nullptr);
        REQUIRE(r.ok);
        REQUIRE(r.dispatch == CombatDispatch::kMelee);
        return st.units[0].historyStat;
    };

    // -16 - 3 = -19, still within [-20, 15] -- no clamp.
    CHECK(runOnce(-16) == -19);
    // -19 - 3 = -22, floored to -20 -- mutation guard: removing the clamp
    // would land this at -22.
    CHECK(runOnce(-19) == -20);
    // Already at the floor: -20 - 3 = -23, stays clamped at -20.
    CHECK(runOnce(-20) == -20);
}

TEST_CASE("resolveAttack: CR 0x18 does NOT fire for kRearAttack, even though predictBreakOutcome "
          "resolves kRout for the same default-stat attacker -- the live dispatch is 0048aba0/kMelee "
          "ONLY, confirmed absent from 0048c510/kRearAttack by grepping every combat_DrlDoCombatRule "
          "call site in the whole decompiled corpus [RE 00492130's own case-0x18 census; "
          "predictBreakOutcome itself IS shared by both wrappers per combat.h's own citation -- this "
          "guards against gating on that shared computation instead of the dispatch kind]") {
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
    // Pre-mark the OPPOSITE direction into the defender's own log
    // (checkRearAttack's own citation, same mechanism the dedicated
    // kRearAttack dispatch test above uses) so this attack registers as a
    // rear attack rather than plain kMelee.
    st.units[1].attackedFromDir.fill(true);

    FixedRng rng(40);
    const AttackResult r = resolveAttack(st, 0, 1, unitTypes, weapons, terrFx, transFx, tileInfo, map, rng, nullptr);
    REQUIRE(r.ok);
    REQUIRE(r.dispatch == CombatDispatch::kRearAttack);
    CHECK(st.units[0].historyStat == 0);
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
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/2000, /*origMen=*/2000),
         makeUnit(2000, 1, 1, 0, 9002, 5, /*men=*/100, /*origMen=*/100)},
        unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;  // melee
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[1].supply = 8;
    // Healthy org stats so the defender clears retreatCheck's `stat<2` gate
    // and stands fast (isolates THIS test's own concern -- the refresh
    // itself -- from the rout/retreat mechanics test 3 below exercises).
    st.units[1].stat7 = 50;
    st.units[1].stat8 = 50;
    st.units[1].stat9 = 77;  // an arbitrary PRE-attack value the refresh must overwrite
    st.units[1].stat10 = 50;
    st.units[1].stat11 = 50;

    FixedRng rng(32767);
    const AttackResult r = resolveAttack(st, /*attackerIdx=*/0, /*targetHexId=*/1, unitTypes, weapons, terrFx,
                                         transFx, tileInfo, map, rng, nullptr);
    REQUIRE(r.ok);
    REQUIRE(st.units[1].men < 100);  // casualties actually landed -- the attrition term has real input to move
    REQUIRE(st.units[1].men > 0);    // still alive -- stood fast, not destroyed (isolates the refresh from destroy)

    // Independently recompute the formula's expected result from the SAME
    // post-casualty state, matching refreshUnitMorale's own citation.
    // Stage 8 W2 quality review, ledger item 3: shared re-derivation helper
    // (combat_test_util.h) -- no leader resolves here (leaderBlend defaults
    // to 1.0) and this test's weapon table carries no "Morale effect"
    // column (weaponTerm defaults to 0).
    const BattleUnit& def = st.units[1];
    const int expected = expectedRefreshedMorale(def, unitTypes, map, tileInfo, terrFx, transFx);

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
        const int stat9 = refreshUnitMorale(st, /*unitIdx=*/0, unitTypes, weapons, terrFx, transFx, tileInfo, map);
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
        const int stat9 = refreshUnitMorale(st, /*unitIdx=*/0, unitTypes, weapons, terrFx, transFx, tileInfo, map);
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
    const ScenarioMap map = makeUniformMap(4, 5);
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
        lastStat9BeforeGate = st.units[1].stat9;
        const AttackResult r = resolveAttack(st, /*attackerIdx=*/0, /*targetHexId=*/st.units[1].hexId, unitTypes,
                                             weapons, terrFx, transFx, tileInfo, map, rng, nullptr);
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

    const int stat9 = refreshUnitMorale(st, 0, unitTypes, weapons, terrFx, transFx, tileInfo, map);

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
        return refreshUnitMorale(st, 0, unitTypes, weapons, terrFx, transFx, tileInfo, map);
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
        return refreshUnitMorale(st, 0, unitTypes, weapons, terrFx, transFx, tileInfo, map);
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

    // u6=40, deliberately far from LeaderState::health's own default (100)
    // -- if leaderInfluenceValue regressed to reading .health instead of u6,
    // this test's own independent re-derivation (using u6=40) would NOT
    // match the production result (which would then use 100).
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

    const int stat9 = refreshUnitMorale(st, 0, unitTypes, weapons, terrFx, transFx, tileInfo, map);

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
    // Mutation guard: if leaderBlend read `.health` (default 100) instead of
    // u6=40, the helper's own result would land 9 weighted-average points
    // higher (0.15*(100-40)=9, pre-clamp) -- a DIFFERENT final stat9 than
    // `expected`, not just a different intermediate.
    const int expectedWithHealthMutant =
        expectedRefreshedMorale(st.units[0], unitTypes, map, tileInfo, terrFx, transFx, /*leaderBlend=*/100.0);
    CHECK(expected != expectedWithHealthMutant);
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
        return resolveMoraleOutcome(st, 0, 1, st.units[1].hexId, unitTypes, weapons, terrFx, transFx, tileInfo, map);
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
// Stage 8 W1-B fix round 2: predictBreakOutcome (combat_DrlPredictBreakOutcome,
// `00464760`, combat.h's own full unpack citation) -- the escalate-only
// predictor comboMoraleAndVp's attacker-outcome input reads for kMelee/
// kRearAttack dispatch. Threshold math derived inline from literal
// constants and calcAttackNumber's own already-pinned formula, not by
// calling comboMoraleAndVp/resolveAttack back.
// ---------------------------------------------------------------------------

namespace {
// attackNumber = ((stat9*4 + leaderStat) * 0.2 - terrainTerm) * 0.02, per
// calcAttackNumber's own already-pinned formula (leaderStat=0, no leader
// assigned, throughout this section's fixtures). `terrainTerm` defaults to
// 3.0 (Wave 3 fix: TerrFxRow::morale, this section's shared
// makeUniformTerrFx() class-1 grass row, resolved at the ATTACKER's own hex
// 0) -- every fixture below whose attacker is unitTypeId 9001 (class 1)
// picks this up; the one exception (the "override does NOT fire" test,
// attacker unitTypeId 9008/class 3, a class this shared TerrFx table has no
// row for) never calls this helper, so it needs no override.
double expectedAttackNumber(int stat9, double terrainTerm = 3.0) {
    return (double(stat9) * 4.0 * 0.2 - terrainTerm) * 0.02;
}
}  // namespace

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

    CHECK(predictBreakOutcome(st, 0, 1, unitTypes, weapons, terrFx, transFx, tileInfo, map) == MoraleOutcome::kRout);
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

    REQUIRE(expectedAttackNumber(100) >= 1.2);
    CHECK(predictBreakOutcome(st, 0, 1, unitTypes, weapons, terrFx, transFx, tileInfo, map) ==
         MoraleOutcome::kStandFast);
    // Mutation guard: dropping this early return (falling through to the
    // ratio checks unconditionally) would hit the ratio1-always->=1.0
    // consequence (this file's own citation below) and return kRout
    // instead.
}

TEST_CASE("predictBreakOutcome: a non-trivial attacker (stat7/8=10/20, stat9=30, "
          "attackNumber=0.42) against a single-occupant defender hex -> kRout, below "
          "routConstant(0.9) and NOT well-supported [RE 00464760:151-191 -- ratio1 is "
          "structurally >= 1.0 here (combat.h's own inherited-consequence citation: the port's "
          "firePowerDeterministic has no param_6 toggle, so the sum-over-one-occupant term is "
          "identical to the single-target term), always failing its own 0.5 cap]") {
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

    REQUIRE(expectedAttackNumber(30) < 0.9);
    CHECK(predictBreakOutcome(st, 0, 1, unitTypes, weapons, terrFx, transFx, tileInfo, map) == MoraleOutcome::kRout);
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

    REQUIRE(expectedAttackNumber(70) >= 0.9);
    REQUIRE(expectedAttackNumber(70) < 1.2);
    CHECK(predictBreakOutcome(st, 0, 1, unitTypes, weapons, terrFx, transFx, tileInfo, map) ==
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

    REQUIRE(expectedAttackNumber(30) < 0.9);   // fails the DEFAULT routConstant band
    REQUIRE(expectedAttackNumber(30) >= 0.2);  // clears the OVERRIDDEN retreatConstant
    // Mutation guard: reverting the override (leaving routConstant/
    // retreatConstant at their 0.9/1.2 defaults for this exact fixture)
    // reproduces the sibling test above's own kRout verdict instead --
    // proving this assertion is sensitive to the override actually firing,
    // not a coincidence of the fixture's own numbers.
    CHECK(predictBreakOutcome(st, 0, 1, unitTypes, weapons, terrFx, transFx, tileInfo, map) ==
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

    CHECK(predictBreakOutcome(st, 0, 1, unitTypes, weapons, terrFx, transFx, tileInfo, map) == MoraleOutcome::kRout);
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
                                          /*defenderMen=*/200, CombatOutcomeKind::kSurrenderDestroy,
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
                                          /*defenderMen=*/10, CombatOutcomeKind::kRetreat,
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
                                          /*defenderMen=*/100, CombatOutcomeKind::kRetreat,
                                          CasualtyRatioInput{}, {});
    CHECK(d.attackerDelta == 10);
    CHECK(d.defenderDelta == 10);
}

TEST_CASE("comboMoraleAndVp: both sides kNone (a fully steady attack) -- both deltas land at "
          "exactly 0, for every strength pairing [RE 00462190 -- both weight tables map kNone to "
          "0.0, combat_invariants.h's own A3 invariant mirrors this]") {
    const MoraleDelta d1 = comboMoraleAndVp(137, CombatOutcomeKind::kNone, 251, CombatOutcomeKind::kNone,
                                            CasualtyRatioInput{}, {});
    CHECK(d1.attackerDelta == 0);
    CHECK(d1.defenderDelta == 0);
    const MoraleDelta d2 =
        comboMoraleAndVp(0, CombatOutcomeKind::kNone, 0, CombatOutcomeKind::kNone, CasualtyRatioInput{}, {});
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
                                          /*defenderMen=*/999, CombatOutcomeKind::kNone, attackerRatio,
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
                                          /*defenderMen=*/200, CombatOutcomeKind::kSurrenderDestroy,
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
                                               /*defenderMen=*/200, CombatOutcomeKind::kSurrenderDestroy,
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
                                             /*defenderMen=*/0, CombatOutcomeKind::kNone, attackerRatio, {},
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
    const AttackResult r = resolveAttack(st, 0, /*targetHex=*/102, unitTypes, weapons, terrFx, transFx, tileInfo,
                                         map, rng, nullptr);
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
    const AttackResult r = resolveAttack(st, 0, /*targetHex=*/102, unitTypes, weapons, terrFx, transFx, tileInfo,
                                         map, rng, nullptr);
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
    const ScenarioMap map = makeUniformMap(3, 3);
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
    const AttackResult r = resolveAttack(st, 0, 1, unitTypes, weapons, terrFx, transFx, tileInfo, map, rng, nullptr);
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

TEST_CASE("resolveAttack: a kMelee attack where predictBreakOutcome fires changes the aggregate "
          "deltas, even though attackerOutcomeKind correctly stays kNone -- fix round 2's own "
          "wiring [RE combat.cpp's own aggregateAttackerOutcome citation; mutation: pinning the "
          "predictor's own local to kNone unconditionally reproduces the pre-fix-round-2 numbers "
          "and fails this test]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    // Same overwhelming-attacker-vs-1-man-defender shape as the
    // kSurrenderDestroy fixture above, but weapon 501 (melee, kMelee
    // dispatch) this time -- the SAME fixture that first surfaced this
    // mechanism (fix round 1's own kMelee attempt at that test).
    ScenarioSet set = makeSet(
        {makeUnit(1000, 0, 0, 0, 9001, 5, /*men=*/100000, /*origMen=*/100000),
         makeUnit(2000, 1, 1, 0, 9002, 5, /*men=*/1, /*origMen=*/200)},
        unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;  // melee -- kMelee dispatch
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    st.units[0].supply = 8;
    // makeUnit leaves stat7/8/9 at 0 (unlike makeUnitWithStats) -- explicit
    // non-escape-hatch values here so this test exercises the SAME ratio1
    // mechanism this file's own dedicated predictBreakOutcome test proves
    // in isolation, not the (also-real, but separately tested) escape
    // hatch. No return-fire round runs in this fixture (the 1-man defender
    // dies outright in the forward round), so nothing overwrites these
    // before comboMoraleAndVp reads the attacker's outcome.
    st.units[0].stat7 = 10;
    st.units[0].stat8 = 20;
    st.units[0].stat9 = 30;

    FixedRng rng(32767);
    const AttackResult r = resolveAttack(st, 0, 1, unitTypes, weapons, terrFx, transFx, tileInfo, map, rng, nullptr);
    REQUIRE(r.ok);
    REQUIRE(r.dispatch == CombatDispatch::kMelee);
    REQUIRE(st.units[1].men == 0);
    REQUIRE(r.defenderOutcomeKind == CombatOutcomeKind::kSurrenderDestroy);
    // The REAL outcome stays kNone -- the predictor's own escalation is
    // aggregate-input-only and must never touch this field.
    REQUIRE(r.attackerOutcomeKind == CombatOutcomeKind::kNone);

    // Independently re-derive: predictBreakOutcome(attacker=100000 men,
    // stat9=30 -> attackNumber=0.42 (Wave 3, terrain-inclusive; was 0.48
    // pre-terrain-fix) < routConstant(0.9), single-occupant
    // defender hex -> not well-supported, this file's own
    // predictBreakOutcome test above) returns kRout, so
    // aggregateAttackerOutcome escalates from kNone to kRout for THIS
    // call's own comboMoraleAndVp input. defenderMen is 0 (destroyed) by
    // the time comboMoraleAndVp reads it, so the outcome-class half's own
    // defender-data terms are both 0 regardless (unchanged from W1-B):
    //   attackerClassAdj = round(0*high(kSurrenderDestroy)) -
    //                       round(100000*low(kRout)=0.15) = 0 - 15000 = -15000
    //   defenderClassAdj = round(100000*high(kRout)=0.3) -
    //                       round(0*low(kSurrenderDestroy)) = 30000 - 0 = 30000
    // Casualty-ratio half (W2-A): attacker untouched (no return-fire round
    // ran) -> atkRatioSum==0. Defender: same fixture shape as the destroy
    // test above (men 1->0, origMen=200) -> thisAttackCas==1,
    // lifetimeRatio==1.0, ratioTerm==round(1.0*1)+1==2==defRatioSum.
    const int defRatioSum = 2;
    const int expectedAttackerDelta = defRatioSum + (-15000);                          // defRatioSum - round(0*0.75) + attackerClassAdj
    const int expectedDefenderDelta = -int(std::lround(double(defRatioSum) * 0.75)) + 30000;  // 0 - round(1.5) + defenderClassAdj
    CHECK(r.attackerMoraleChange == expectedAttackerDelta);
    CHECK(r.defenderMoraleChange == expectedDefenderDelta);
    CHECK(r.attackerMoraleChange == -14998);
    CHECK(r.defenderMoraleChange == 29998);
}

TEST_CASE("resolveAttack: the kRangedMutual dispatch never runs predictBreakOutcome -- the real "
          "rout/retreat ladder outcome (kRout via routCheck's own 4:1 overwhelming-force gate) "
          "keeps precedence, unaffected by the predictor [RE 0048e740 confirmed absent of any "
          "FUN_00464760 call site by grep over the whole decompiled corpus]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(3, 3);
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

    FixedRng rng(1);
    const AttackResult r = resolveAttack(st, 0, 1, unitTypes, weapons, terrFx, transFx, tileInfo, map, rng, nullptr);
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
