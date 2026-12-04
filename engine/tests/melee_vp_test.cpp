// Stage 38 A2 (#60): 0045a7b0, the melee VP add. Facts: re/export/stage38-evidence/pins-vp.md §5 (bytes
// 45a7b0..45a895), worked examples from the oracle save TUTOR2.MHX against KERNH.MHX (§7).
#include <catch2/catch_test_macros.hpp>

#include <array>

#include "combat_test_util.h"
#include "rules/battle_state.h"
#include "rules/melee_resolution.h"

using namespace cwg2;
using cwg2::rules_test::hexRef;
using cwg2::rules_test::makeUniformMap;

namespace {

// The shipped Civilwar.ini after 0045ab90 (vp_rules_test checks the loader gives these).
constexpr VpRules kShippedVpRules{.attacksToCreate = 3, .attackRegiment = 3, .attackBrigade = 6,
                                  .creationRegiment = 5, .creationBrigade = 10, .hold = 0.025f};

struct MeleeVpFixture {
    ScenarioMap map = makeUniformMap(4, 4);
    BattleState st;
    explicit MeleeVpFixture(int level, VpRules rules = kShippedVpRules) {
        st.scenarioLevel = level;
        st.vpRules = rules;
    }
    void setMapVp(int hexId, std::vector<int> list8) { hexRef(map, hexId).list8 = std::move(list8); }
    std::array<int, 2> pair(int hexId) const { return st.vpPairAt(map, hexId); }
    int count(int hexId) const { return st.meleeVpCountAt(map, hexId); }
    void attack(int hexId) { addMeleeAttackVp(st, map, hexId); }
};

}  // namespace

TEST_CASE("0045a7b0 on a VP hex: level 3 adds VP_attack_regiment, otherwise VP_attack_brigade, to both slots",
          "[stage38][vp][melee-vp]") {
    SECTION("level 3: TUTOR2 hex 1810's first step, 15,5 -> 18,8") {
        MeleeVpFixture f(3);
        f.setMapVp(102, {15, 5});
        f.attack(102);
        CHECK(f.pair(102) == std::array<int, 2>{18, 8});
        CHECK(f.count(102) == 0);  // a VP hex never counts
        CHECK(hexRef(f.map, 102).list8 == std::vector<int>{15, 5});  // the live state, not the map
    }
    SECTION("level 2") {
        MeleeVpFixture f(2);
        f.setMapVp(102, {15, 5});
        f.attack(102);
        CHECK(f.pair(102) == std::array<int, 2>{21, 11});
    }
    SECTION("one slot zero still counts as a VP hex (sum > 0)") {
        MeleeVpFixture f(2);
        f.setMapVp(102, {0, 4});
        f.attack(102);
        CHECK(f.pair(102) == std::array<int, 2>{6, 10});
    }
    SECTION("no VP total moves") {
        MeleeVpFixture f(2);
        f.st.vpAccrued = f.st.vpHexValue = {197, 271};
        f.setMapVp(102, {15, 5});
        f.attack(102);
        CHECK(f.st.vpAccrued == std::array<int, 2>{197, 271});
        CHECK(f.st.vpHexValue == std::array<int, 2>{197, 271});
        CHECK(f.st.vpFromHexes == std::array<int, 2>{0, 0});
    }
}

// DEVIATION (#170): the original's slot-1 overflow writes 100 into slot 0 and leaves slot 1 above 100
// (45a84e); the port caps each slot at 100.
TEST_CASE("0045a7b0's caps: each slot caps at 100 (DEVIATION #170: the original's slot-1 cap writes slot 0)",
          "[stage38][vp][melee-vp]") {
    SECTION("slot 0 over 100") {
        MeleeVpFixture f(2);
        f.setMapVp(102, {98, 5});
        f.attack(102);
        CHECK(f.pair(102) == std::array<int, 2>{100, 11});
    }
    SECTION("slot 1 over 100 caps slot 1 and leaves slot 0 (the original: 100, 101)") {
        MeleeVpFixture f(3);
        f.setMapVp(102, {5, 98});
        f.attack(102);
        CHECK(f.pair(102) == std::array<int, 2>{8, 100});
    }
    SECTION("slot 1 at exactly 100 is not over") {
        MeleeVpFixture f(3);
        f.setMapVp(102, {5, 97});
        f.attack(102);
        CHECK(f.pair(102) == std::array<int, 2>{8, 100});
    }
    SECTION("both over") {
        MeleeVpFixture f(2);
        f.setMapVp(102, {99, 99});
        f.attack(102);
        CHECK(f.pair(102) == std::array<int, 2>{100, 100});
    }
}

TEST_CASE("0045a7b0 on a non-VP hex counts the attack in +0xa4 and creates the VP hex at exactly "
          "VP_attacks_to_create",
          "[stage38][vp][melee-vp]") {
    for (const auto& [level, created] : {std::pair{3, 5}, std::pair{2, 10}}) {
        INFO("level " << level);
        MeleeVpFixture f(level);
        f.attack(102);
        CHECK(f.count(102) == 1);
        CHECK(f.pair(102) == std::array<int, 2>{0, 0});
        f.attack(102);
        CHECK(f.count(102) == 2);
        CHECK(f.pair(102) == std::array<int, 2>{0, 0});
        f.attack(102);  // TUTOR2 hex 1904 (level 3): field 20 = 3 after a 5,5 creation
        CHECK(f.count(102) == 3);
        CHECK(f.pair(102) == std::array<int, 2>{created, created});
        f.attack(102);  // now a VP hex: the add, and the counter stays
        CHECK(f.count(102) == 3);
        const int add = level == 3 ? 3 : 6;
        CHECK(f.pair(102) == std::array<int, 2>{created + add, created + add});
    }
}

TEST_CASE("0045a7b0 creates only on the exact count: a counter already past it never creates (45a869 jne)",
          "[stage38][vp][melee-vp]") {
    MeleeVpFixture f(3);
    hexRef(f.map, 102).meleeVpCount = 3;  // .MHX field 20 as a save could leave it
    for (int k = 4; k <= 6; ++k) {
        f.attack(102);
        CHECK(f.count(102) == k);
        CHECK(f.pair(102) == std::array<int, 2>{0, 0});
    }
    {  // a negative VP sum takes the counter path too
        MeleeVpFixture g(3);
        g.setMapVp(103, {-5, 3});
        g.attack(103);
        CHECK(g.count(103) == 1);
        CHECK(g.pair(103) == std::array<int, 2>{-5, 3});
    }
}

TEST_CASE("0045a7b0 skips a supply hex of either side (field-18 sum != 0, 45a7e8..45a7f5)", "[stage38][vp][melee-vp]") {
    for (const std::vector<int>& supply : {std::vector<int>{1, 0}, std::vector<int>{0, 1}}) {
        MeleeVpFixture f(2);
        f.setMapVp(102, {15, 5});
        hexRef(f.map, 102).list18 = supply;
        hexRef(f.map, 103).list18 = supply;
        f.attack(102);
        f.attack(103);
        CHECK(f.pair(102) == std::array<int, 2>{15, 5});
        CHECK(f.st.vpPairs.empty());
        CHECK(f.st.meleeVpCounts.empty());
    }
}

TEST_CASE("with no Civilwar.ini (VpRules 0) 0045a7b0 adds 0 and never creates, but still counts and caps",
          "[stage38][vp][melee-vp]") {
    MeleeVpFixture f(2, VpRules{});
    for (int k = 1; k <= 4; ++k) f.attack(102);
    CHECK(f.count(102) == 4);
    CHECK(f.pair(102) == std::array<int, 2>{0, 0});
    f.setMapVp(103, {15, 5});
    f.attack(103);
    CHECK(f.pair(103) == std::array<int, 2>{15, 5});
    f.setMapVp(201, {40, 200});  // a corpus slot above 100: the caps run with an add of 0
    f.attack(201);
    CHECK(f.pair(201) == std::array<int, 2>{40, 100});
}
