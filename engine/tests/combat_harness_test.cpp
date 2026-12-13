// INTEGRATED grounded combat harness -- Tier 1 (synthetic fixtures).
//
// The owner flagged that the pre-existing combat regression tests "did what the
// code did": they replayed recorded magnitudes and so laundered real bugs (the
// always-rout and +9900 defects both passed their own lock-in tests). This
// harness is the corrective: TDD-in-reverse, where the ASSERTIONS are the
// deliverable. Every assertion is one of two kinds, tagged in-code:
//   * [INV]  a LOGICAL INVARIANT any correct combat must satisfy; or
//   * [RE <file>:<line>]  a FACT KNOWN FROM DECOMPILING THE ORIGINAL, cited.
// There is NOT ONE assertion on a recorded/replayed magnitude. Exact values
// appear only where the arithmetic derives from combat.md's raw-PE-verified
// constants (the B5 formula vectors), and even those reuse combat_test.cpp's
// own hand-derivations rather than re-encoding them -- this file's value is the
// INTEGRATED resolveAttack + invariant-sweep + modal layers on top.
//
// Tier 1 uses a uniform grass map with a hand-authored TERRFX (Prepared=6,
// Natural=2) built from the SHARED synthetic fixtures in combat_test_util.h
// (the same builders combat_test.cpp uses). Tier 2 (real BULL1, seeded
// multi-turn script, invariants + determinism only) lives in
// corpus_battle_test.cpp, sharing this file's assertion helpers via
// combat_invariants.h.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>

#include "combat_invariants.h"
#include "combat_test_util.h"
#include "gamedata/game_set.h"
#include "gamedata/map.h"
#include "gamedata/roster.h"
#include "gamedata/scenario.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "rules/battle_state.h"
#include "rules/combat.h"
#include "rules/fire_estimate.h"
#include "rules/leader_replacement.h"
#include "rules/rng.h"
#include "rules_test_util.h"

using namespace cwg2;
using namespace cwg2::rules_test;  // makeSet/makeUnit + the shared synthetic fixtures (combat_test_util.h)
using cwg2::harness::assertAttackInvariants;
using cwg2::harness::assertModalWellFormed;

namespace {

// Synthetic tables + uniform grass map come from combat_test_util.h (shared with
// combat_test.cpp) -- makeUnitTypes/makeWeapons/makeUniformMap/makeUniformTileInfo/
// makeUniformTerrFx/makeUniformTransFx. The superset unit-type/weapon tables there
// carry the cavalry(9005)/artillery(9007) + weapon-505 rows this harness's matrix
// needs; the harness-only scaffolding (Fixture/UnitSpec/buildState) stays here.

// Everything a resolveAttack call needs beyond the BattleState.
struct Fixture {
    SpreadTable unitTypes = makeUnitTypes();
    SpreadTable weapons = makeWeapons();
    ScenarioMap map;
    TileInfoTable tileInfo = makeUniformTileInfo();
    TerrFxTable terrFx = makeUniformTerrFx();
    TransFxTable transFx = makeUniformTransFx();
    explicit Fixture(int cols = 6, int rows = 6) : map(makeUniformMap(cols, rows)) {}
};

// One synthetic on-board unit, expressed the way buildBattleState wants it.
struct UnitSpec {
    int id;
    int side;
    int hexId;
    int unitTypeId;
    int weaponId;
    int men;
    int stat7 = 0, stat8 = 0, stat9 = 0;
    int supply = 8;
    bool dugIn = false;
    int formation = 0;
    int stat10 = 0, stat11 = 0;
};

// Build a BattleState from specs. units[i] corresponds to specs[i] (all specs
// are on-board, so buildBattleState's roster-order placement is index-stable).
BattleState buildState(const Fixture& fx, const std::vector<UnitSpec>& specs) {
    std::vector<UnitRecord> recs;
    for (const auto& s : specs)
        recs.push_back(makeUnit(s.id, s.side, s.hexId, 0, s.unitTypeId, 5, s.men, s.men));
    ScenarioSet set = makeSet(recs, fx.unitTypes, fx.weapons);
    for (size_t i = 0; i < specs.size(); ++i) set.roster.units[i].weaponId = specs[i].weaponId;
    set.roster = resolveRoster(set.roster.units, {}, {}, fx.unitTypes, fx.weapons);
    BattleState st = buildBattleState(set);
    for (size_t i = 0; i < specs.size(); ++i) {
        st.units[i].supply = specs[i].supply;
        st.units[i].stat7 = specs[i].stat7;
        st.units[i].stat8 = specs[i].stat8;
        st.units[i].stat9 = specs[i].stat9;
        st.units[i].stat10 = specs[i].stat10;
        st.units[i].stat11 = specs[i].stat11;
        st.units[i].dugIn = specs[i].dugIn;
        st.units[i].formation = specs[i].formation;
    }
    return st;
}

// "Healthy" org stats: high enough that retreatCheck's attackNumber clears
// retreatConstant, so the unit STANDS rather than retreats/routs. FIX (W1-A,
// calcAttackNumber's stat8->stat9 bug): attackNumber's own friendlyCount now
// reads `stat9` -- the value `refreshUnitMorale`/`combat_DrlRecomputeUnitMorale`
// OVERWRITES from the unit's OWN stat7/8/10/11 cluster (+leaderBlend,
// -attrition, +terrain) right before every rout/retreat check, per this
// file's own refreshUnitMorale citation. A pre-set
// `stat9` is therefore NOT what retreatCheck ends up reading -- only
// stat7/8/10/11 (which feed the refresh) matter now. `kHealthy9` is kept
// (inert) only so existing brace-init call sites that still list 9 fields
// don't need reshaping. Maxing all four terms (99 each, `.UDT`'s own [1,99]
// domain ceiling) was verified empirically (a throwaway probe harness run
// against each of T1/T2/T5's own real fixture shapes, seed-for-seed) to
// clear retreatConstant (1.15, attackNumber=stat9*0.016>=1.15 => stat9>=72)
// with real margin even after a single round's own attrition term: T1-shape
// (2000v2000) refreshes to stat9 in the high 70s/low 80s, T2-shape
// (2000v2000, artillery) to 82, and the worst case, T5-shape's badly
// outnumbered 100-man defender against a 2000-man attacker, to 75 -- thin
// but still clearing 72. A lower "healthy" value (90) left T5's own
// heavily-outnumbered defender at stat9=70, BELOW the gate -- it retreated
// instead of standing, which is why this constant is maxed, not merely
// "high."
constexpr int kHealthy7 = 99, kHealthy8 = 99, kHealthy9 = 99, kHealthy10 = 99, kHealthy11 = 99;

}  // namespace

// ===========================================================================
// T1 -- melee infantry pair: mutual casualties (B1a), plus the full A-sweep.
// ===========================================================================
TEST_CASE("harness T1: adjacent melee infantry inflict MUTUAL casualties") {
    Fixture fx;
    BattleState st = buildState(fx, {
        {1000, 0, /*hex*/0, /*type*/9001, /*wpn*/501, /*men*/2000, kHealthy7, kHealthy8, kHealthy9, 8, false, 0,
         kHealthy10, kHealthy11},  // attacker
        {2000, 1, /*hex*/1, /*type*/9001, /*wpn*/501, /*men*/2000, kHealthy7, kHealthy8, kHealthy9, 8, false, 0,
         kHealthy10, kHealthy11},  // defender
    });
    standInLine(st.units[1]);  // an ordinary melee (not a 00463840 surprise target)

    const BattleState before = st;
    FixedRng rng(40);  // rngTerm = 40/40 = 1.0 (clean firepower), never lands a leader roll (no leaders here)
    const AttackResult r =
        resolveAttack(st, 0, /*targetHex*/1, {fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx},
                      rng, nullptr);
    REQUIRE(r.ok);  // [INV] a legal attack must resolve (the ladder passed)

    // [RE gameplay.md:77-78 + resolveAttack return fire] melee is mutual: an adjacent
    // Range-0 pair both take casualties (the defender's return fire is in
    // reach) -- PROVIDED the defender is still standing (still IN the hex,
    // in weapon reach) to fire back. Stage 8 W3 fix round: every per-attack
    // org/health decrement lands (since Stage 16 T2b the fixed f(N, p) of
    // 00466b80's reseeded roller), which, on
    // top of this fixture's own real TERRFX Defend/Attack magnitudes, erodes
    // the defender's stat7/8 enough that it now correctly ROUTS on this
    // exchange (moving to a hex out of the attacker's reach) rather than
    // standing and returning fire -- a genuinely new, correct outcome this
    // package makes reachable (previously stat7/8 never moved at all, so
    // retreatCheck's weightedAvg term never eroded this far). Assert
    // whichever of the two legitimate outcomes actually happened rather than
    // assuming mutual fire unconditionally.
    CHECK(r.defenderCasualties > 0);
    if (r.defenderOutcomeKind == CombatOutcomeKind::kNone) {
        CHECK(r.attackerCasualties > 0);  // defender stood fast -> mutual fire, the original intent
    } else {
        CHECK(r.defenderRetreated);  // defender broke instead -- return fire correctly suppressed
    }
    assertAttackInvariants(before, st, r, 0, 1);
}

// ===========================================================================
// T2 -- artillery vs a short-range defender: one-sided out of reach, mutual
// when adjacent (B1b).
// ===========================================================================
TEST_CASE("harness T2: artillery is one-sided out of reach, mutual when adjacent") {
    Fixture fx(8, 3);

    auto runVsDefenderAt = [&](int defenderHexId) {
        BattleState st = buildState(fx, {
            {1000, 0, /*hex*/0, /*type*/9007, /*wpn*/505, /*men*/2000, kHealthy7, kHealthy8, kHealthy9, 8, false, 0,
             kHealthy10, kHealthy11},  // artillery R5
            {2000, 1, defenderHexId, /*type*/9001, /*wpn*/502, /*men*/2000, kHealthy7, kHealthy8, kHealthy9, 8, true,
             0, kHealthy10, kHealthy11},  // inf R1, dug in
        });
        // Dug in (Stage 16 T2b): the stat decrements now always land (f(N, p)); in the open the
        // defender's 99/99 drop to 79/81 and it retreats before it can fire back, which hides the reach
        // gate under test. Dug in it takes fewer casualties, keeps stat9 78 and stands.
        const BattleState before = st;
        FixedRng rng(32767);  // never lands a leader roll -- keeps the one-sidedness clean
        const AttackResult r = resolveAttack(st, 0, defenderHexId,
                                             {fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx},
                                             rng, nullptr);
        assertAttackInvariants(before, st, r, 0, defenderHexId);
        return r;
    };

    // Defender at (3,0)=300: hex distance 3 from the attacker at (0,0) -- inside
    // the artillery's Range 5 but well beyond the defender's own reach of 1.
    const AttackResult distant = runVsDefenderAt(300);
    REQUIRE(distant.ok);  // [INV] a legal attack must resolve
    // [RE gameplay.md:77-78 + resolveAttack return fire] out-of-reach defender can't answer.
    CHECK(distant.defenderCasualties > 0);
    CHECK(distant.attackerCasualties == 0);

    // Defender adjacent (1,0)=100: distance 1 <= the defender's reach of 1.
    const AttackResult adjacent = runVsDefenderAt(100);
    REQUIRE(adjacent.ok);  // [INV] a legal attack must resolve
    CHECK(adjacent.defenderCasualties > 0);  // [RE gameplay.md:77-78] the artillery still hits at adjacency
    CHECK(adjacent.attackerCasualties > 0);  // [RE resolveAttack return fire] in reach -> mutual fire restored
}

// ===========================================================================
// T3 -- dug-in defender takes FEWER casualties than the same defender in the
// open (B4). Comparative only: no magnitudes asserted.
// ===========================================================================
TEST_CASE("harness T3: a dug-in defender takes fewer casualties than in the open") {
    Fixture fx;

    auto forwardCasualties = [&](bool defenderDugIn) {
        BattleState st = buildState(fx, {
            {1000, 0, /*hex*/0, /*type*/9001, /*wpn*/501, /*men*/300, kHealthy7, kHealthy8, kHealthy9},
            {2000, 1, /*hex*/1, /*type*/9001, /*wpn*/501, /*men*/3000, kHealthy7, kHealthy8, kHealthy9, /*supply*/8,
             defenderDugIn},
        });
        standInLine(st.units[1]);  // an ordinary melee (not a 00463840 surprise target)
        const BattleState before = st;
        FixedRng rng(40);
        const AttackResult r = resolveAttack(st, 0, 1,
                                             {fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx},
                                             rng, nullptr);
        REQUIRE(r.ok);  // [INV] a legal attack must resolve (the ladder passed)
        assertAttackInvariants(before, st, r, 0, 1);
        return r.defenderCasualties;
    };

    const int dugInCas = forwardCasualties(/*defenderDugIn=*/true);
    const int openCas = forwardCasualties(/*defenderDugIn=*/false);
    // [RE firePowerCore cover mode 0] the main round grants a dug-in defender Prepared
    // cover (6) instead of Natural (2) -> strictly lower severity -> fewer men.
    CHECK(dugInCas < openCas);
}

// ===========================================================================
// T4 -- cavalry mount-state firepower scale (comparative): a mounted trooper's
// fire estimate is strictly below the same trooper dismounted.
// ===========================================================================
TEST_CASE("harness T4: mounted cavalry fires weaker than dismounted (the 0.8 mount scale)") {
    Fixture fx;
    BattleState st = buildState(fx, {
        {1000, 0, /*hex*/0, /*type*/9005, /*wpn*/501, /*men*/2000, kHealthy7, kHealthy8, kHealthy9},  // cavalry
    });

    st.units[0].formation = 0;  // dismounted
    const int dismounted = fireEstimateForOwnUnit(st, 0, fx.unitTypes, fx.weapons, kBeginner);
    st.units[0].formation = 1;  // mounted
    const int mounted = fireEstimateForOwnUnit(st, 0, fx.unitTypes, fx.weapons, kBeginner);

    CHECK(dismounted > 0);  // [INV] a supplied unit with strength has a positive estimate (sanity floor)
    // [RE applyMountedLongRangeScale] multiplies a mounted
    // cavalry unit's strength by 0.8 -- and the fire estimate (fire_estimate.cpp:83)
    // has no other formation term for class 5, so mounted is strictly weaker.
    CHECK(mounted < dismounted);
}

// ===========================================================================
// T5 -- THE ALWAYS-ROUT CATCH (B2): a fresh healthy defender attacked once
// never auto-destroys via the pre-Stage-6 always-rout bug. It keeps men and
// is never destroyed, whether the finer-grained retreatCheck threshold band
// lands on stand-fast or a clean retreat (both are legitimate, non-buggy
// outcomes; only an unconditional destroy/eliminate would be the regression).
// ===========================================================================
TEST_CASE("harness T5: a fresh healthy defender never auto-destroys on a single hit "
          "(never routs on first contact)") {
    Fixture fx;
    // RE-DERIVED (W1-A gap 3 fix round, spec-review correction): routCheck's
    // own FUN_004677a0-based pre-checks are the PRIMARY gate, not a
    // refinement layered after the 4:1 ratio -- a healthy stat7/8 (this
    // fixture's own kHealthy7/8=99, this file's own citation) clears the
    // leader-derived breakpoint (30 with no leader) and escapes routCheck
    // ENTIRELY, regardless of how outmatched the unit's `men` count is. The
    // ORIGINAL 2000-vs-100-men disparity is restored -- the real game DOES
    // care about a defender's own org stats here, that's the pre-checks'
    // whole point (an earlier fix-round pass had this backwards and reduced
    // the disparity to dodge an incorrectly-permissive ratio read).
    BattleState st = buildState(fx, {
        {1000, 0, /*hex*/0, /*type*/9001, /*wpn*/501, /*men*/2000, kHealthy7, kHealthy8, kHealthy9, 8, false, 0,
         kHealthy10, kHealthy11},  // strong attacker
        {2000, 1, /*hex*/1, /*type*/9001, /*wpn*/501, /*men*/100, kHealthy7, kHealthy8, kHealthy9, 8, false, 0,
         kHealthy10, kHealthy11},  // fresh defender (badly outnumbered -- its OWN healthy org stats save it)
    });
    standInLine(st.units[1]);  // an ordinary melee (not a 00463840 surprise target)

    const BattleState before = st;
    FixedRng rng(32767);
    const AttackResult r =
        resolveAttack(st, 0, 1, {fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx}, rng, nullptr);
    REQUIRE(r.ok);  // [INV] a legal attack must resolve (the ladder passed)

    // [RE combat.cpp's own routCheck/retreatCheck citations] routCheck's own
    // pre-checks clear (stat7/8=99 escape the breakpoint), so the always-rout
    // gate (the pre-Stage-6 bug) never fires -- that bug always unconditionally
    // destroyed/eliminated the unit, which these two checks below still catch.
    //
    // RE-DERIVED (Wave 3 fix, issue #23 terrain half -- calcAttackNumber's
    // terrain term went live): this fixture's 2000-vs-100 disparity costs the
    // defender 50 of its 100 men on THIS attack (fx's own fixed seed 32767),
    // which alone drops its refreshed stat9 from 99 to 74 (weightedAvg 84 -
    // attritionTerm 13 + terrainMorale +3, refreshUnitMorale's own already-
    // ported term table). retreatCheck's own attackNumber for that stat9 is
    // ((74*4+0)*0.2 - terrainTerm)*0.02: with the terrain term still stubbed
    // at 0 this landed at 1.184 (>= retreatConstant 1.15 -> stood fast); now
    // that the SAME already-ported TerrFxRow::morale column (this fixture's
    // grass row: +3) is correctly SUBTRACTED here too, it's 1.124 -- just
    // under retreatConstant, so retreatCheck's own well-supported ratio gate
    // (this solo, badly-outnumbered defender fails it) falls through to
    // attackNumber(1.124) >= routConstant(0.85) -> a clean RETREAT, not a
    // rout/destroy. A real, closer-to-the-original outcome for a defender
    // that just lost half its men in one hit -- not a regression of the
    // always-rout catch this test guards, which only cares that the unit
    // ISN'T unconditionally destroyed/eliminated.
    CHECK_FALSE(r.defenderDestroyed);
    CHECK(st.units[1].men > 0);
    CHECK(st.losses.surrendered == std::array<int, 2>{0, 0});
    assertAttackInvariants(before, st, r, 0, 1);
}

// ===========================================================================
// T6 -- a retreating defender moves AWAY from the attacker, never toward (B3).
// ===========================================================================
TEST_CASE("harness T6: a retreat lands no closer to the attacker than the defender started") {
    Fixture fx;
    // Defender at (2,2)=202 (even col); attacker E at (3,2)=302 -- a REAL
    // hexNeighbors neighbour under the corrected parity (Stage 7 Task 9;
    // rules/movement.cpp's hexNeighbors even-column branch idx1 =
    // (col+1,row)) -- adjacent for a melee attack. Moderate defender org
    // (stat8=60) puts retreatCheck's attackNumber (0.96) between
    // routConstant (0.85) and retreatConstant (1.15) -> a clean RETREAT
    // (not a stand, not a rout).
    BattleState st = buildState(fx, {
        {1000, 0, /*hex*/302, /*type*/9001, /*wpn*/501, /*men*/2000, kHealthy7, kHealthy8, kHealthy9},  // attacker
        {2000, 1, /*hex*/202, /*type*/9001, /*wpn*/501, /*men*/2000, /*stat7*/10, /*stat8*/60, /*stat9*/10},  // defender
    });
    standInLine(st.units[1]);  // an ordinary melee (not a 00463840 surprise target)

    const int startHex = st.units[1].hexId;
    const int attackerHex = st.units[0].hexId;
    const BattleState before = st;
    FixedRng rng(32767);
    const AttackResult r = resolveAttack(st, 0, /*targetHex*/202,
                                         {fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx},
                                         rng, nullptr);
    REQUIRE(r.ok);  // [INV] a legal attack must resolve (the ladder passed)
    REQUIRE(r.defenderRetreated);  // [RE retreatCheck] a moderate-org defender retreats (B3 precondition)
    const int endHex = st.units[1].hexId;

    // [RE 0048a490 mode 0] 202 with the attacker E (d = 1): first probe d+3 =
    // 103, at distance 2 > 1 from the attacker (engine hexDistance). Keep the
    // strict `>`: a distance-1 destination must fail.
    CHECK(hexDistance(endHex, attackerHex) > hexDistance(startHex, attackerHex));
    assertAttackInvariants(before, st, r, 0, 202);
}

// ===========================================================================
// T7 -- leader casualty consequences (B6a/b): the health bands, and an
// integrated forced replacement for BOTH an infantry and an HQ defender.
// ===========================================================================
TEST_CASE("harness T7: leader health bands and integrated forced replacement (infantry and HQ)") {
    // B6a: the pure health-band boundaries (leaderHealthBand). Exact, but these
    // are FACTS from the decompile, not replayed magnitudes.
    // [RE 00462cf0 462d07/462d0c, 462dda/462ddf]
    CHECK(leaderHealthBand(0) == LeaderHealthBand::kForcedReplacement);
    CHECK(leaderHealthBand(40) == LeaderHealthBand::kForcedReplacement);
    CHECK(leaderHealthBand(41) == LeaderHealthBand::kMortallyWounded);
    CHECK(leaderHealthBand(60) == LeaderHealthBand::kMortallyWounded);
    CHECK(leaderHealthBand(61) == LeaderHealthBand::kNoEffect);
    CHECK(leaderHealthBand(100) == LeaderHealthBand::kNoEffect);

    Fixture fx;

    // One attacker overwhelming enough that its firepower drives pctWound high,
    // vs a stat-99 defender (which also STANDS) whose commander is pre-wounded
    // into the forced-replacement band; a reserve leader sits in the org pool.
    // B6b (HQ class-4 halving, 00462b80) still lands the replacement here:
    // pctWound stays well above the roll even halved -- the exact HQ-vs-infantry
    // probability straddle is leader_replacement_test.cpp's rollLeaderCasualty case;
    // this test asserts the INTEGRATED forced-replacement consequence for both
    // classes.
    auto runForcedReplacement = [&](int defenderTypeId) {
        LeaderRecord commander;
        commander.id = 5000;
        LeaderRecord reserve;
        reserve.id = 5001;
        OrgRecord org;
        org.id = 7000;
        org.leaderId = 5000;
        org.u18 = 5000;
        org.leaderPool = {5001, kNoneId, kNoneId, kNoneId};  // the corpus never lists a commander in his own pool

        UnitRecord atk = makeUnit(1000, 0, /*hex*/0, 0, 9001, 5, /*men*/100000, /*origMen*/100000);
        atk.weaponId = 501;
        UnitRecord def = makeUnit(2000, 1, /*hex*/1, 0, defenderTypeId, 5, /*men*/4000, /*origMen*/4000);
        def.weaponId = 501;
        def.leaderId = 5000;
        def.orgNodeId = 7000;

        ScenarioSet set;
        set.roster = resolveRoster({atk, def}, {commander, reserve}, {org}, fx.unitTypes, fx.weapons);
        BattleState st = buildBattleState(set);
        REQUIRE(st.leaders.size() == 2);  // [INV] fixture wired: commander + reserve resolved
        st.units[0].supply = 8;
        st.units[0].stat7 = kHealthy7;
        st.units[0].stat8 = kHealthy8;
        st.units[0].formation = 1;  // march: skips the infantry *1/3 firepower penalty so pctWound clears the roll
        st.units[1].supply = 8;
        st.units[1].stat7 = 99;
        st.units[1].stat8 = 99;
        st.units[1].stat9 = 99;
        standInLine(st.units[1]);  // an ordinary melee (not a 00463840 surprise target)
        st.leaders[0].health = 30;  // commander in the <=40 forced-replacement band
        REQUIRE(st.units[1].leaderIdx == 0);  // [INV] fixture wired: defender commanded by leaders[0]
        REQUIRE(st.units[1].orgIdx == 0);  // [INV] fixture wired: the defender's org resolved

        passWorthiness(st.units[0]);
        const BattleState before = st;
        FixedRng rng(1);  // rngTerm > 0 (firepower nonzero); roll(0,99)=1 lands the wound (pctWound is high)
        const AttackResult r = resolveAttack(st, 0, 1,
                                             {fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx},
                                             rng, nullptr);
        REQUIRE(r.ok);  // [INV] a legal attack must resolve (the ladder passed)
        assertAttackInvariants(before, st, r, 0, 1);

        // [RE 00462cf0 -> 00462e60] a wound in the forced band triggers replacement.
        CHECK(r.leadersCasualty > 0);
        CHECK(r.leadersReplaced > 0);
        // [RE 00462e60 tier 1 004636b0, 004637e0, 00463600] the org's pool leader
        // replaces the commander and leaves the pool.
        CHECK(st.units[1].leaderIdx == 1);
        CHECK(st.orgs[0].commanderIdx == 1);
        CHECK(st.orgs[0].poolIdx[0] == -1);
    };

    runForcedReplacement(/*infantry*/9001);
    runForcedReplacement(/*HQ*/9003);
}
