#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "combat_test_util.h"
#include "corpus_util.h"
#include "gamedata/gamedata_paths.h"
#include "rules/combat.h"
#include "rules/combat_eligibility.h"
#include "rules/indirect_fire.h"

using namespace cwg2;
using namespace cwg2::rules_test;

namespace {
using Calls = std::vector<std::pair<int, int>>;
struct Fx {
    ScenarioMap map = makeUniformMap(10, 10);
    TileInfoTable tiles;
    TransFxTable trans;
    BattleState state;
};
Fx fx(int gunHex, std::vector<std::pair<int, int>> others, std::vector<int> trees = {}) {
    Fx f;
    // X-1: no TILEINFO Tree row -- LOS keys MapHex::u2; this TILEINFO only feeds terrain lookups.
    f.tiles = makeUniformTileInfo();
    f.trans = treeTransFx();
    for (int t : trees) hexRef(f.map, t).u2 = 32768;  // TRANSFX Tree key (P-9/X-1)
    BattleUnit gun;
    gun.side = 0; gun.hexId = gunHex; gun.unitTypeIdx = 4; gun.weaponIdx = 3;
    gun.men = gun.origMen = 100; gun.supply = 8; gun.mp = 5; gun.formation = 1;
    gun.stat7 = gun.stat8 = gun.stat9 = 90;
    f.state.addUnit(gun);
    for (const auto& [hex, side] : others) {
        BattleUnit u = gun;
        u.hexId = hex; u.side = side; u.unitTypeIdx = 0; u.weaponIdx = 0;
        f.state.addUnit(u);
    }
    return f;
}
}  // namespace

TEST_CASE("Scatter candidates: direction order, range limit, attacker hex, original on-map test",
          "[stage14][indirect]") {
    auto open = fx(202, {});
    CHECK(indirectScatterCandidates(open.state, 0, 205, weaponsWithIndirect(5), open.map) ==
          std::vector<int>{204, 305, 306, 206, 106, 105});
    CHECK(indirectScatterCandidates(open.state, 0, 205, weaponsWithIndirect(3), open.map) ==
          std::vector<int>{204, 305, 105});
    auto adjacent = fx(204, {});
    CHECK(indirectScatterCandidates(adjacent.state, 0, 205, weaponsWithIndirect(5), adjacent.map) ==
          std::vector<int>{305, 306, 206, 106, 105});
    auto edge = fx(505, {});
    CHECK(indirectScatterCandidates(edge.state, 0, 805, weaponsWithIndirect(5), edge.map) ==
          std::vector<int>{804, 806, 706, 705});  // col 9 > W-2 is off the original map
    auto oddTop = fx(505, {});
    // Target 301 (odd column, row 1): d0 (3,0) is off 00475620's map (odd column, row 0) and
    // also distance 6; d5 (2,0) is distance 6 > Range 5.
    CHECK(indirectScatterCandidates(oddTop.state, 0, 301, weaponsWithIndirect(5), oddTop.map) ==
          std::vector<int>{400, 401, 302, 201});
    auto oddNear = fx(303, {});
    // From 303 (axial r 1) every neighbour of 301 is within Range 5: d0 (3,0) is distance 3 and
    // dropped ONLY by 00475620's odd-column row>=1 rule; 400 d3, 401 d2, 302 d1, 201 d2, 200 d3.
    CHECK(indirectScatterCandidates(oddNear.state, 0, 301, weaponsWithIndirect(5), oddNear.map) ==
          std::vector<int>{400, 401, 302, 201, 200});
}

TEST_CASE("Hit roll uses CanSee with LOS and Can't See without; a miss scatters with one more draw",
          "[stage14][indirect]") {
    {
        auto f = fx(202, {{205, 1}});
        ScriptedRng rng({99});
        const IndirectShot s = rollIndirectShot(f.state, 0, 205, weaponsWithIndirect(), f.map, f.trans, rng);
        CHECK(s.los);
        CHECK(s.hit);             // 99 < CanSee 100
        CHECK(s.finalHexId == 205);
        CHECK(rng.calls == Calls{{0, 99}});
    }
    {
        auto f = fx(202, {{205, 1}}, {203});
        ScriptedRng rng({60, 4});
        const IndirectShot s = rollIndirectShot(f.state, 0, 205, weaponsWithIndirect(), f.map, f.trans, rng);
        CHECK_FALSE(s.los);
        CHECK_FALSE(s.hit);       // 60 is not < Can't See 60
        CHECK(s.finalHexId == 106);  // candidates[4]
        CHECK(rng.calls == Calls{{0, 99}, {0, 5}});
    }
    {
        auto f = fx(202, {{205, 1}}, {203});
        ScriptedRng rng({59});
        CHECK(rollIndirectShot(f.state, 0, 205, weaponsWithIndirect(), f.map, f.trans, rng).hit);
        CHECK(rng.calls == Calls{{0, 99}});
    }
    {
        auto f = fx(202, {{205, 1}});
        ScriptedRng rng({0});
        // Precondition guard: an invalid attacker index leaves the aimed hex standing, no draw.
        CHECK(rollIndirectShot(f.state, 7, 205, weaponsWithIndirect(), f.map, f.trans, rng) ==
              IndirectShot{205, false, 205, false, 0});
        CHECK(rng.calls.empty());
    }
}

TEST_CASE("Indirect multiplier table 0048e740:136-155", "[stage14][indirect]") {
    CHECK(indirectFireMultiplier(false, true, true) == 0.3);
    CHECK(indirectFireMultiplier(false, false, false) == 0.3);
    CHECK(indirectFireMultiplier(true, true, true) == 1.0);
    CHECK(indirectFireMultiplier(true, true, false) == 0.7);
    CHECK(indirectFireMultiplier(true, false, true) == 0.55);
    CHECK(indirectFireMultiplier(true, false, false) == 0.4);
}

TEST_CASE("Indirect target eligibility: empty allowed, friendly refused, Line of Fire ignored",
          "[stage14][indirect]") {
    auto f = fx(202, {{206, 0}}, {203});
    const auto check = [&](int hex) {
        return indirectTargetEligibility(f.state, 0, hex, makeUnitTypes(), weaponsWithIndirect(), f.map, f.tiles,
                                         makeUniformTerrFx(), f.trans, AttackEligibilityOptions{});
    };
    CHECK(check(205).ok);           // empty, no LOS (tree at 203); stat9 90 -> attack number 1.44 > 1.1
    CHECK_FALSE(check(206).ok);     // friendly-occupied
    const OrderResult far = check(208);  // distance 6 > Range 5 (0xb)
    CHECK_FALSE(far.ok);
    CHECK(far.refusal == AttackRefusal::kOutOfReach);  // 00490330 default: No_sir only
    CHECK(far.reason.empty());
}

TEST_CASE("00464e50 gates an indirect target: the attack number (> 1.1), then the 4x strength fallback",
          "[stage14][stage15][indirect]") {
    // P-10: fx()'s gun is unit type idx 4 = class 7 and makeUniformTerrFx() has class-1 rows only, so
    // the terrain Morale term is unresolved -> 0; flat map; no leader, so the +0x70 slot reads 1
    // (0044aed0's [1,99] clamp). AN = (4 * stat9 + 1) * 0.2 * 0.02.
    const auto run = [](int stat9, bool occupied) {
        auto f = occupied ? fx(202, {{205, 1}}) : fx(202, {});
        f.state.units[0].stat9 = stat9;
        const double an = calcAttackNumberAtHex(f.state, 0, 205, f.state.units[0].hexId, makeUnitTypes(),
                                                weaponsWithIndirect(), makeUniformTerrFx(), f.trans, f.tiles, f.map);
        const OrderResult r = indirectTargetEligibility(f.state, 0, 205, makeUnitTypes(), weaponsWithIndirect(),
                                                        f.map, f.tiles, makeUniformTerrFx(), f.trans,
                                                        AttackEligibilityOptions{});
        return std::make_pair(an, r);
    };
    {
        const auto [an, r] = run(69, false);
        CHECK(an == Catch::Approx(1.108));
        CHECK(r.ok);
    }
    {
        const auto [an, r] = run(68, false);
        CHECK(an == Catch::Approx(1.092));
        CHECK_FALSE(r.ok);
        CHECK(r.reason == "This unit is so beat up, they wouldn't attack a chicken coop.");  // string 41
    }
    CHECK(run(74, false).second.ok);  // 1.188: passes 1.1 (a 1.2 threshold would refuse)
    // Occupied: 00464e50 applies to every target (00490430 rung 6); AN 1.092, strength 86 vs 86.
    CHECK(run(68, true).second.refusal == AttackRefusal::kNotWorthy);
}

TEST_CASE("Empty final hex: attack resolves with zero defenders", "[stage14][indirect]") {
    auto f = fx(202, {});
    const BattleState before = f.state;
    ScriptedRng rng({0});
    AttackOptions opts;
    opts.indirect = IndirectShot{/*aimed*/ 205, /*hit*/ true, /*final*/ 205, /*los*/ true, /*draws*/ 1};
    const AttackResult r = resolveAttack(f.state, 0, 205,
                                         {makeUnitTypes(), weaponsWithIndirect(), f.map, f.tiles, makeUniformTerrFx(), f.trans},
                                         rng, nullptr, opts);
    CHECK(r.ok);
    CHECK(r.indirect == opts.indirect);
    CHECK(r.defenderIdx == -1);
    CHECK(f.state.units[0].fired);
    CHECK(f.state.units[0].mp == 0);
    CHECK(f.state.units[0].supply == before.units[0].supply - 1);
    CHECK(r.attackerMoraleChange == 0);
    CHECK(r.defenderMoraleChange == 0);
    CHECK(f.state.moralePool == before.moralePool);
    CHECK(f.state.vpAccrued == before.vpAccrued);
    // 48f56f skips the defender loop; the A0 loop still runs with [0x4f9ef8] = 0, so the gun gets +1.
    CHECK(f.state.units[0].combatCounter == before.units[0].combatCounter + 1);
    // No defender, so no exchange draws; the attacker's terrain stat-damage term is
    // unresolved for class 7 on makeUniformTerrFx() (class-1 rows only), so no draw at all.
    CHECK(rng.calls.empty());
}

TEST_CASE("Empty final hex: 0048e740's all-broke test passes with no defender slots and strips the hex's Abatis "
          "(#61: 48f4d5 leaves the flag at 1, 48f505)",
          "[stage21][stage27][abatis][indirect]") {
    auto f = fx(202, {});
    f.tiles = abatisTileInfo();
    f.trans = abatisTransFx();
    placeAbatis(f.map, 205);
    placeAbatis(f.map, 202);
    ScriptedRng rng({0});
    AttackOptions opts;
    opts.indirect = IndirectShot{/*aimed*/ 205, /*hit*/ true, /*final*/ 205, /*los*/ true, /*draws*/ 1};
    const int setupStat9 =
        stateAtSetup(f.state, {makeUnitTypes(), weaponsWithIndirect(), f.map, f.tiles, makeUniformTerrFx(), f.trans}, {0})
            .units[0].stat9;
    REQUIRE(setupStat9 != f.state.units[0].stat9);
    const AttackResult r = resolveAttack(f.state, 0, 205,
                                         {makeUnitTypes(), weaponsWithIndirect(), f.map, f.tiles, makeUniformTerrFx(), f.trans},
                                         rng, nullptr, opts);
    REQUIRE(r.ok);
    REQUIRE(r.defenderIdx == -1);
    // CR 1 setup refreshes the attacker slot with no defender slot (#99: the loop at 4961ff does not read
    // the defender count), and nothing later in 0048e740 refreshes it here.
    CHECK(f.state.units[0].stat9 == setupStat9);
    CHECK(hexRef(f.map, 205).u2 == 1);
    CHECK(hexRef(f.map, 205).list3 == std::vector<int>{kGrassOverlayTileId, 99999, 99999, 99999});
    CHECK(hexRef(f.map, 202).u2 == kGrassAbatisU2);  // the attacker slot did not break
    CHECK(f.state.abatisStrippedHexes == std::vector<int>{205});
}

TEST_CASE("An indirect order whose aimed hex is not resolveAttack's target is rejected", "[stage14][indirect]") {
    auto f = fx(202, {{205, 1}, {206, 1}});
    const BattleState before = f.state;
    ScriptedRng rng({0});
    AttackOptions opts;
    opts.indirect = IndirectShot{205, true, 205, true, 1};
    const AttackResult r = resolveAttack(f.state, 0, 206,
                                         {makeUnitTypes(), weaponsWithIndirect(), f.map, f.tiles, makeUniformTerrFx(), f.trans},
                                         rng, nullptr, opts);
    CHECK_FALSE(r.ok);
    CHECK(r.reason.empty());
    CHECK_FALSE(r.indirect.has_value());
    CHECK(f.state == before);
    CHECK(rng.calls.empty());
}

TEST_CASE("resolveAttack feeds the indirect multiplier into the forward shot", "[stage14][indirect]") {
    // A hit with LOS is x1.0, a hit without (tree at 203) x0.7 (P-11: 00433350(attacker, final hex));
    // the tree is only an intervening hex, so nothing else in the exchange differs.
    const auto casualties = [](bool blocked) {
        auto f = blocked ? fx(202, {{205, 1}}, {203}) : fx(202, {{205, 1}});
        // CR 1 setup refreshes the gun's stat9 from stat7/8/10/11 (#99): 80 with these. With the fixture's
        // stat10/11 of 0 the refreshed gun is weak enough that both shots round to the same loss.
        f.state.units[0].stat10 = f.state.units[0].stat11 = 99;
        REQUIRE(stateAtSetup(f.state, {makeUnitTypes(), weaponsWithIndirect(), f.map, f.tiles, makeUniformTerrFx(), f.trans},
                             {0}).units[0].stat9 == 80);
        StdRng rng(1);
        AttackOptions opts;
        opts.indirect = IndirectShot{205, true, 205, !blocked, 1};
        const AttackResult r = resolveAttack(f.state, 0, 205,
                                             {makeUnitTypes(), weaponsWithIndirect(), f.map, f.tiles, makeUniformTerrFx(), f.trans},
                                             rng, nullptr, opts);
        REQUIRE(r.ok);
        return r.defenderCasualties;
    };
    CHECK(casualties(false) > casualties(true));
}

TEST_CASE("Scatter onto a friendly hex hits it and flags friendly fire", "[stage14][indirect]") {
    auto f = fx(202, {{205, 1}, {106, 0}});
    const int friendBefore = f.state.units[2].men;
    const int poolBefore = f.state.moralePool[0];
    StdRng rng(1);
    AttackOptions opts;
    opts.indirect = IndirectShot{205, false, 106, true, 2};
    const AttackResult r = resolveAttack(f.state, 0, 205,
                                         {makeUnitTypes(), weaponsWithIndirect(), f.map, f.tiles, makeUniformTerrFx(), f.trans},
                                         rng, nullptr, opts);
    CHECK(r.ok);
    CHECK(r.friendlyFire);
    CHECK(f.state.units[2].men < friendBefore);
    CHECK(f.state.units[1].men == 100);  // the aimed enemy is untouched
    // 00462190's param_1 = comboMoraleAndVp's attackerDefenderSameSide, now TRUE:
    // the attacker pool/VP write survives only when the attacker delta is negative.
    // Both units are side 0, so side 0's pool receives both writes.
    // 00462190:166-175: g_AttackerGlobalMoraleChange is inside the same gate; the ungated
    // attacker delta here is +31, so the reported attacker change is 0.
    CHECK(r.attackerMoraleChange == 0);
    CHECK(r.defenderMoraleChange == -16);
    CHECK(f.state.moralePool[0] - poolBefore == -16);
}

// #210 (Stage 43 ruling 5): 00498be0's found-branch supply credit (498f0d) is skipped when [0x4f9ef8] is set
// (498efd), so a friendly unit that retreats from a scatter onto its hex loses the 2 but nobody gains them. The
// 00497760's credit (497dad) is not gated: a friend that routs still hands side 1 the rest.
TEST_CASE("Friendly fire: a friend's found branch credits no supply (498efd gates 498f0d); a routed friend's "
          "00497760 still credits the rest (497dad)",
          "[stage43][indirect]") {
    auto f = fx(202, {{205, 1}, {106, 0}});
    BattleUnit& friendUnit = f.state.units[2];
    f.state.supplyPool = {1000, 2000};
    const auto attack = [&] {
        StdRng rng(1);
        AttackOptions opts;
        opts.indirect = IndirectShot{205, false, 106, true, 2};
        const AttackResult r = resolveAttack(f.state, 0, 205,
                                             {makeUnitTypes(), weaponsWithIndirect(), f.map, f.tiles, makeUniformTerrFx(), f.trans},
                                             rng, nullptr, opts);
        REQUIRE(r.ok);
        REQUIRE(r.friendlyFire);
        REQUIRE(f.state.units[2].men * 2 / 8 > 0);  // what 498f0d would credit side 1 (501: Supply Cost 1, Full 8)
        return r;
    };
    SECTION("a retreat: the found branch's 2 go to nobody") {
        friendUnit.stat7 = 10;  // retreatCheck gives way; routCheck stands
        friendUnit.stat8 = 80;
        friendUnit.stat10 = friendUnit.stat11 = 100;
        const AttackResult r = attack();
        REQUIRE(r.defenderOutcomeKind == CombatOutcomeKind::kRetreat);
        CHECK(f.state.units[2].historyStat == -22);  // retreat plus friendly fire
        CHECK(f.state.units[0].historyStat == 0);
        CHECK(f.state.units[2].supply == 6);  // the found branch's -2 still applies (498ee2..498ef7)
        CHECK(r.supplyCaptured == std::array<int, 2>{0, 0});
        CHECK(f.state.supplyPool == std::array<int, 2>{1000, 2000});
        CHECK(f.state.losses.supplyCaptured == std::array<int, 2>{0, 0});
    }
    SECTION("a rout: the found branch's 2 go to nobody, the other 6 to side 1") {
        friendUnit.stat7 = friendUnit.stat8 = 5;
        friendUnit.stat10 = friendUnit.stat11 = 0;
        const AttackResult r = attack();
        REQUIRE(r.defenderOutcomeKind == CombatOutcomeKind::kRout);
        const int rest = f.state.units[2].men * 6 / 8;  // 00494750 on the supply after the -2: 8 - 2
        CHECK(f.state.units[2].supply == 0);
        CHECK(r.supplyCaptured == std::array<int, 2>{rest, 0});
        CHECK(f.state.supplyPool == std::array<int, 2>{1000, 2000 + rest});
        CHECK(f.state.losses.supplyCaptured == std::array<int, 2>{0, rest});
    }
}

TEST_CASE("Friendly fire skips 0048e740's attacker +0xd4 step but not its cap [RE 48f663..48f698]",
          "[stage41][counter][indirect]") {
    const auto gunCounter = [](const IndirectShot& shot, int seed) {
        auto f = fx(202, {{205, 1}, {106, 0}});
        f.state.units[0].combatCounter = seed;
        StdRng rng(1);
        AttackOptions opts;
        opts.indirect = shot;
        const AttackResult r = resolveAttack(f.state, 0, 205,
                                             {makeUnitTypes(), weaponsWithIndirect(), f.map, f.tiles, makeUniformTerrFx(), f.trans},
                                             rng, nullptr, opts);
        REQUIRE(r.ok);
        REQUIRE(r.friendlyFire == (shot.finalHexId == 106));
        return f.state.units[0].combatCounter;
    };
    const IndirectShot onEnemy{205, true, 205, true, 1};
    const IndirectShot onFriend{205, false, 106, true, 2};
    CHECK(gunCounter(onEnemy, 5) == 6);
    CHECK(gunCounter(onFriend, 5) == 5);
    CHECK(gunCounter(onFriend, 45) == 40);  // a .UDT f26 past 40 (40634a, unclamped)
}

TEST_CASE("Shipped indirect weapons: Indirect?/CanSee/Can't See columns", "[corpus][stage14][indirect]") {
    const auto root = test::corpusDataRoot();
    if (!std::filesystem::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const auto weapons = loadSpreadTable(paths.spreadDir() / "WEAPON.TXT");
    const auto rowOf = [&](int id) {
        for (size_t i = 0; i < weapons.rows.size(); ++i)
            if (cellIntAt(weapons, int(i), 0, -1) == id) return int(i);
        return -1;
    };
    for (const auto& e : std::vector<std::array<int, 4>>{
             {300, 2, 100, 60}, {301, 2, 100, 75}, {314, 2, 100, 50}, {350, 1, 85, 60}, {351, 1, 90, 70},
             {352, 1, 95, 80}, {451, 2, 100, 75}, {470, 1, 85, 60}, {700, 2, 100, 60}, {752, 1, 95, 80}}) {
        INFO("WEAPON " << e[0]);
        const int r = rowOf(e[0]);
        REQUIRE(r >= 0);
        CHECK(weapons.cellInt(r, "Indirect?") == e[1]);
        CHECK(weapons.cellInt(r, "CanSee") == e[2]);
        CHECK(weapons.cellInt(r, "Can't See") == e[3]);
    }
}

TEST_CASE("Friendly fire penalizes each occupied slot and its formation", "[friendly42]") {
    for (bool friendly : {false, true}) {
        CAPTURE(friendly);
        const int side = friendly ? 0 : 1;
        auto f = fx(202, {{205, 1}, {106, side}, {106, side}});
        auto& st = f.state;
        st.scenarioLevel = 2;
        st.orgs.resize(2);
        st.orgs[0].side = side;
        st.orgs[1].side = 0;
        st.orgs[0].ancestorIds = {10, 11, 12};
        st.orgs[1].ancestorIds = {10, 20, 30};
        st.units[0].orgIdx = 1;
        for (int i : {2, 3}) {
            auto& unit = st.units[size_t(i)];
            unit.orgIdx = 0;
            unit.men = unit.origMen = 2000;
            unit.stat10 = unit.stat11 = 99;
        }
        StdRng rng(1);
        AttackOptions opts;
        opts.indirect = IndirectShot{205, false, 106, true, 2};
        const auto result = resolveAttack(st, 0, 205,
            {makeUnitTypes(), weaponsWithIndirect(), f.map, f.tiles, makeUniformTerrFx(), f.trans},
            rng, nullptr, opts);
        REQUIRE(result.ok);
        REQUIRE(result.defenderCount == 2);
        REQUIRE(result.friendlyFire == friendly);
        REQUIRE(result.defenderOutcomeKind == CombatOutcomeKind::kNone);
        CHECK(st.units[0].historyStat == (friendly ? -20 : 0));
        CHECK(st.units[1].historyStat == 0);
        CHECK(st.units[2].historyStat == (friendly ? -60 : 0));
        CHECK(st.units[3].historyStat == (friendly ? -60 : 0));
    }
}
