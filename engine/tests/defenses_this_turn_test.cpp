// Stage 16 T2d: roster +0xcc (BattleUnit::defensesThisTurn), its 00461fd0 predicate, the wrapper-tail
// increment, the 004c0970 reset, and 00466590's firepower term5.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "battle/battle_model.h"
#include "combat_test_util.h"
#include "corpus_util.h"
#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/scenario.h"
#include "rules/battle_state.h"
#include "rules/combat.h"
#include "rules/defenses_this_turn.h"
#include "rules/fire_estimate.h"
#include "rules/fire_terms.h"
#include "rules/rng.h"
#include "rules/turn.h"
#include "rules_test_util.h"

using namespace cwg2;
using namespace cwg2::rules_test;

namespace {

// One UNITTYPE row per class 1..7 (row index = class - 1).
SpreadTable unitTypesWithClasses() {
    SpreadTable t;
    t.header = {"ID", "class", "Stack"};
    for (int c = 1; c <= 7; ++c) t.rows.push_back({std::to_string(9100 + c), std::to_string(c), "1"});
    return t;
}

// makeWeapons() rows: idx 0 = Range 0, 1 = Range 1, 2 = Range 5.
constexpr int kMeleeWeapon = 0;
constexpr int kMediumWeapon = 1;
constexpr int kRangedWeapon = 2;

BattleUnit unitOf(int unitClass, int weaponIdx, int men) {
    BattleUnit u;
    u.unitTypeIdx = unitClass - 1;
    u.weaponIdx = weaponIdx;
    u.stat7 = u.stat8 = 80;
    u.men = u.origMen = men;
    return u;
}

// Defender 0 (class, weapon, men) and attacker 1 (class, men; melee weapon).
struct Pair {
    SpreadTable unitTypes = unitTypesWithClasses();
    SpreadTable weapons = makeWeapons();
    BattleState st;
    Pair(int defClass, int defWeapon, int defMen, int attClass, int attMen) {
        st.units = {unitOf(defClass, defWeapon, defMen), unitOf(attClass, kMeleeWeapon, attMen)};
    }
    bool counts() const { return defenseCountsThisTurn(st, 0, 1, unitTypes, weapons); }
};

}  // namespace

TEST_CASE("00466590 term5: 1 - 0.25 * min(defensesThisTurn, 3) at Beginner [RE 4665a5..4665fb]", "[stage16][defenses]") {
    BattleState st;
    st.aiControlled = {false, true};
    BattleUnit u;
    u.side = 1;  // the computer's unit on its own half: the -0.125 arm needs difficulty != 0
    st.currentSide = 1;
    REQUIRE(unitIsComputers(st, u));
    const double expected[] = {1.0, 0.75, 0.5, 0.25, 0.25, 0.25};
    for (int n = 0; n < 6; ++n) {
        u.defensesThisTurn = n;
        CHECK(defensesThisTurnTerm(st, u, 0) == expected[n]);
    }
}

TEST_CASE("004756e0: (side == current) == autoplay, autoplay = the current half's seat [RE 4756e0..475733]",
          "[stage22][defenses]") {
    // Every seat layout: hot-seat, one AI seat either way, computer-vs-computer.
    for (const std::array<bool, 2> seats :
         {std::array{false, false}, std::array{false, true}, std::array{true, false}, std::array{true, true}}) {
        for (int current = 0; current < 2; ++current) {
            for (int side = 0; side < 2; ++side) {
                CAPTURE(seats[0], seats[1], current, side);
                BattleState st;
                st.aiControlled = seats;
                st.currentSide = current;
                BattleUnit u;
                u.side = side;
                const bool autoPlay = seats[size_t(current)];
                CHECK(unitIsComputers(st, u) == (side == current ? autoPlay : !autoPlay));
            }
        }
    }
    // One AI seat: exactly the computer's units, whichever half it is.
    BattleState st;
    st.aiControlled = {false, true};
    BattleUnit human, computer;
    computer.side = 1;
    for (int current = 0; current < 2; ++current) {
        st.currentSide = current;
        CHECK_FALSE(unitIsComputers(st, human));
        CHECK(unitIsComputers(st, computer));
    }
    // Hot-seat: the non-current side's units; computer-vs-computer: the current side's.
    st.aiControlled = {false, false};
    st.currentSide = 0;
    CHECK_FALSE(unitIsComputers(st, human));
    CHECK(unitIsComputers(st, computer));
    st.aiControlled = {true, true};
    CHECK(unitIsComputers(st, human));
    CHECK_FALSE(unitIsComputers(st, computer));
}

TEST_CASE("00466590 term5 above Beginner: -0.125 for the computer's unit, -0.25 otherwise [RE 4665b6..4665f5]",
          "[stage22][defenses]") {
    BattleState st;
    st.aiControlled = {false, true};
    BattleUnit human, computer;
    computer.side = 1;
    const double computerArm[] = {1.0, 0.875, 0.75, 0.625, 0.625};
    const double otherArm[] = {1.0, 0.75, 0.5, 0.25, 0.25};
    for (int current = 0; current < 2; ++current) {  // the computer's unit as current and as non-current side
        st.currentSide = current;
        for (int difficulty = 1; difficulty <= 2; ++difficulty) {
            for (int n = 0; n < 5; ++n) {
                CAPTURE(current, difficulty, n);
                human.defensesThisTurn = computer.defensesThisTurn = n;
                CHECK(defensesThisTurnTerm(st, computer, difficulty) == computerArm[n]);
                CHECK(defensesThisTurnTerm(st, human, difficulty) == otherArm[n]);
                CHECK(defensesThisTurnTerm(st, computer, 0) == otherArm[n]);
            }
        }
    }
}

TEST_CASE("00461fd0: which attacks count as a defense [RE 461fd0..462184]", "[stage16][defenses]") {
    // Arm 1: both line classes (1 Infantry, 5 Cavalry) and s_def / s_att <= 2.0.
    CHECK(Pair(1, kMeleeWeapon, 1000, 1, 1000).counts());
    // Strength 80/80 stats: 0.7225 * men rounded, so 800 men -> 578, 400 -> 289, 1010 -> 730, 500 -> 361.
    CHECK(Pair(5, kMeleeWeapon, 800, 1, 400).counts());  // exactly 2.0 passes (`test ah,0x41`: <=)
    // ... above 2.0 falls through to arm 3, where a line class does not count.
    CHECK_FALSE(Pair(1, kMeleeWeapon, 1010, 1, 500).counts());
    // A non-line attacker skips arm 1: artillery (7) on an infantry defender with a melee weapon (HARDEE1 a1).
    CHECK_FALSE(Pair(1, kMeleeWeapon, 1000, 7, 1000).counts());
    // Arm 2: the defender's weapon Range > 1 makes any non-Specialist attacker count at ratio <= 2.0.
    CHECK(Pair(7, kRangedWeapon, 1000, 7, 1000).counts());
    CHECK_FALSE(Pair(7, kRangedWeapon, 3000, 7, 1000).counts());
    // Range 1 is not "> 1" (4620e9 cmp ebp,2; jl): a Range-1 artillery defender skips arm 2.
    CHECK_FALSE(Pair(7, kMediumWeapon, 1000, 7, 1000).counts());
    // A Specialist (3) attacker refuses in arm 2 before arm 3 is reached (HQ defender would count there).
    CHECK_FALSE(Pair(4, kRangedWeapon, 1000, 3, 1000).counts());
    CHECK(Pair(4, kMeleeWeapon, 1000, 3, 1000).counts());
    // A zero-strength attacker refuses in arm 2 (it would count in arm 3) and in arm 1.
    CHECK_FALSE(Pair(4, kRangedWeapon, 1000, 1, 0).counts());
    CHECK(Pair(4, kMeleeWeapon, 1000, 1, 0).counts());
    CHECK_FALSE(Pair(1, kMeleeWeapon, 1000, 1, 0).counts());
    // Arm 3: classes 2, 3, 4 and 6 count whatever the ratio; 1, 5 and 7 do not.
    for (int cls = 1; cls <= 7; ++cls) {
        CAPTURE(cls);
        CHECK(Pair(cls, kMeleeWeapon, 9000, 7, 100).counts() == (cls == 2 || cls == 3 || cls == 4 || cls == 6));
    }
    // An attacker index outside the units refuses (461fdb..461fe9).
    const Pair p(4, kMeleeWeapon, 1000, 1, 1000);
    CHECK_FALSE(defenseCountsThisTurn(p.st, 0, 5, p.unitTypes, p.weapons));
}

TEST_CASE("resolveAttack's tail counts a defense for melee and ranged alike; every half start clears all units "
          "[RE 0048aba0 48b766, 0048e740 48f57f, 004c0970 4c09c0]",
          "[stage16][defenses]") {
    CombatFixture fx;
    FixedRng rng(40);
    SECTION("melee: one per attack") {
        BattleModel model = healthyCombatModel(fx, {{1000, 0, 202, 9001, 501, 2000}, {2000, 1, 203, 9001, 501, 2000}});
        BattleState& st = model.state;
        standInLine(st.units[1]);
        REQUIRE(resolveAttack(st, 0, 203, {fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx}, rng,
                              nullptr)
                    .ok);
        CHECK(st.units[1].defensesThisTurn == 1);
        CHECK(st.units[0].defensesThisTurn == 0);  // the attacker never counts
        st.units[0].mp = 99;
        st.units[0].fired = false;
        const AttackResult second =
            resolveAttack(st, 0, 203, {fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx},
                          rng, nullptr);
        INFO(second.reason);
        REQUIRE(second.ok);
        CHECK(st.units[1].defensesThisTurn == 2);
        // 004c0970 walks every unit at the new half's start: the side whose half just ended (0) is
        // cleared as well as the new current side (1).
        st.units[0].defensesThisTurn = 4;
        REQUIRE(st.currentSide == 0);
        TurnController::endHalf(st, {fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx}, /*dayHalf=*/false);
        REQUIRE(st.currentSide == 1);
        CHECK(st.units[0].defensesThisTurn == 0);
        CHECK(st.units[1].defensesThisTurn == 0);
    }
    SECTION("an attack 00461fd0 refuses leaves the count alone") {
        // Infantry on infantry with s_def / s_att far above 2.0 and a melee weapon: arms 1-3 all refuse.
        BattleModel model =
            healthyCombatModel(fx, {{1000, 0, 202, 9001, 501, 2000}, {2000, 1, 203, 9001, 501, 50000}});
        BattleState& st = model.state;
        standInLine(st.units[1]);
        REQUIRE(resolveAttack(st, 0, 203, {fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx}, rng,
                              nullptr)
                    .ok);
        CHECK(st.units[1].defensesThisTurn == 0);
    }
    SECTION("ranged: the gun's target counts when 00461fd0 holds") {
        BattleModel model = rangedGrindModel(fx);
        BattleState& st = model.state;
        st.units[1].men = st.units[1].origMen = 500;  // s_def / s_att near 1
        REQUIRE(resolveAttack(st, 0, 3, {fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx}, rng,
                              nullptr)
                    .ok);
        CHECK(st.units[1].defensesThisTurn == 1);
    }
}

TEST_CASE("term5 scales the shooter's firepower and the enemy fire estimate [RE 004654d0 4655e4, 00465df0 46611f]",
          "[stage16][defenses]") {
    CombatFixture fx;
    BattleModel model = healthyCombatModel(fx, {{1000, 0, 0, 9001, 501, 1000}, {2000, 1, 1, 9001, 501, 1000}});
    BattleState& st = model.state;
    const auto firePower = [&] {
        return firePowerDeterministic(st, 0, 1, fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx, fx.tileInfo, fx.map,
                                      FirePowerContext{}, 0);
    };
    const auto enemyEstimate = [&] { return fireEstimateForEnemyUnit(st, 0, 1, fx.unitTypes, fx.weapons, 0); };
    const auto ownEstimate = [&] { return fireEstimateForOwnUnit(st, 0, fx.unitTypes, fx.weapons, 0); };
    const double fresh = firePower();
    const int freshEnemy = enemyEstimate();
    const int freshOwn = ownEstimate();
    REQUIRE(freshEnemy > 8);
    st.units[1].defensesThisTurn = 3;  // the target's count is not the shooter's term
    CHECK(firePower() == fresh);
    st.units[0].defensesThisTurn = 2;
    CHECK(firePower() == Catch::Approx(fresh * 0.5));
    CHECK(enemyEstimate() == Catch::Approx(freshEnemy * 0.5).margin(1));
    CHECK(enemyEstimate() < freshEnemy);
    CHECK(ownEstimate() == freshOwn);  // 00465b50 has no 00466590 call
}

namespace {
// Shooter / queried unit 0 (side 0, 4000 men) has defended twice, on its own half; unit 1 is side 1.
// Seats {false,false} (hot-seat): unit 0 is not the computer's (term5 .5); {true,false}: it is (.75).
struct SeatFixture {
    CombatFixture fx;
    BattleModel model = healthyCombatModel(fx, {{1000, 0, 0, 9001, 501, 4000}, {2000, 1, 1, 9001, 501, 1000}});
    BattleState& st = model.state;
    SeatFixture() {
        st.units[0].defensesThisTurn = 2;
        REQUIRE(st.currentSide == 0);
    }
};
}  // namespace

TEST_CASE("term5's seat reaches the live shot: attackFirePowerTotal, forward and HandtoHand "
          "[RE 004654d0 4655e4, 00465830 465902 -> 4665c0]",
          "[stage22][defenses]") {
    SeatFixture f;
    const auto live = [&](std::array<bool, 2> seats, int difficulty, FirePowerFormula formula) {
        f.st.aiControlled = seats;
        FixedRng rng(40);
        FirePowerContext context;
        context.formula = formula;
        return attackFirePowerTotal(f.st, 0, 1, f.fx.unitTypes, f.fx.weapons, f.fx.terrFx, f.fx.transFx,
                                    f.fx.tileInfo, f.fx.map, rng, context, difficulty);
    };
    for (const FirePowerFormula formula : {FirePowerFormula::kForward, FirePowerFormula::kHandToHand}) {
        CAPTURE(formula == FirePowerFormula::kForward);
        const int human = live({false, false}, 1, formula);
        REQUIRE(human > 20);
        CHECK(live({true, false}, 1, formula) == Catch::Approx(human * 1.5).margin(1));  // .5 -> .75
        CHECK(live({true, false}, 0, formula) == live({false, false}, 0, formula));     // Beginner: no seat
    }
}

TEST_CASE("term5's seat reaches the HUD enemy estimate: fireEstimateForEnemyUnit [RE 00465df0 46611f -> 4665c0]",
          "[stage22][defenses]") {
    SeatFixture f;
    const auto enemy = [&](std::array<bool, 2> seats, int difficulty) {
        f.st.aiControlled = seats;
        return fireEstimateForEnemyUnit(f.st, 0, 1, f.fx.unitTypes, f.fx.weapons, difficulty);
    };
    const int human = enemy({false, false}, 1);
    REQUIRE(human > 20);
    CHECK(enemy({true, false}, 1) == Catch::Approx(human * 1.5).margin(1));
    CHECK(enemy({true, false}, 1) > human);
    CHECK(enemy({true, false}, 0) == enemy({false, false}, 0));
}

TEST_CASE("HARDEE1 oracle dumps: 00461fd0 is false for a1's artillery fire on 2021 and true for a2's melee "
          "[RE 461fd0, dumps +0xcc 0 -> 1]",
          "[stage16][defenses][corpus]") {
    namespace fs = std::filesystem;
    const fs::path root = cwg2::test::corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const cwg2::test::CorpusRuleTables tables = cwg2::test::loadCorpusRuleTables(paths);
    BattleModel model(loadScenarioSet(paths, paths.scenarioDir() / "HARDEE1.NSC"));
    const fs::path dumps = fs::path(CWG2_REPO_ROOT) / "re" / "dumps" / "dyntrace-oracle-w3";
    // Each attack's tail reads the post-fire strengths: its own dump's men, stat7, stat8.
    const auto loadDump = [&](const char* dump) {
        std::ifstream f(dumps / (std::string(dump) + ".roster.bin"), std::ios::binary);
        REQUIRE(f);
        const std::vector<char> d((std::istreambuf_iterator<char>(f)), {});
        for (int r = 0; r < 49; ++r) {
            int v[4];
            for (int k = 0; k < 4; ++k) std::memcpy(&v[k], d.data() + r * 0xf8 + std::array{0, 0x74, 0x78, 0xbc}[k], 4);
            if (const auto idx = unitIndexByRosterId(model.state, model.set.roster, v[0])) {
                BattleUnit& u = model.state.units[size_t(*idx)];
                u.stat7 = v[1];
                u.stat8 = v[2];
                u.men = v[3];
            }
        }
    };
    const auto idx = [&](int id) { return *unitIndexByRosterId(model.state, model.set.roster, id); };
    loadDump("20260731T105605_after-attack-1");
    CHECK_FALSE(defenseCountsThisTurn(model.state, idx(2021), idx(1018), tables.unitTypes, tables.weapons));
    loadDump("20260731T105725_after-attack-2");
    CHECK(defenseCountsThisTurn(model.state, idx(2021), idx(1010), tables.unitTypes, tables.weapons));
}

TEST_CASE("every half start clears every unit's attacked-from bytes [RE 004c0970 4c09c7..4c09da]",
          "[stage16][defenses]") {
    CombatFixture fx;
    BattleModel model = healthyCombatModel(fx, {{1000, 0, 202, 9001, 501, 2000}, {2000, 1, 203, 9001, 501, 2000}});
    BattleState& st = model.state;
    st.units[0].attackedFromDir = {true, false, false, true, false, false};
    st.units[1].attackedFromDir = {false, false, true, false, false, true};
    REQUIRE(st.currentSide == 0);
    TurnController::endHalf(st, {fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx}, /*dayHalf=*/false);  // side 1's half starts: side 0's bytes clear too
    CHECK(st.units[0].attackedFromDir == std::array<bool, 6>{});
    CHECK(st.units[1].attackedFromDir == std::array<bool, 6>{});
}
