// Stage 16 T2b (owner ruling 7): 00466b80's reseeded roller (rules/stat_roller.h).
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>

#include "melee_oracle_fixture.h"
#include "rules/stat_roller.h"

using namespace cwg2;
using cwg2::oracle::kOracleF65;

TEST_CASE("statRollSuccesses reproduces 00466b80's reseeded sequence: f(N, 65) for N = 0..30", "[stage16][roller]") {
    // f(N, 65) of the owner's capture (melee_oracle_fixture.h, the one f table of the tests).
    for (size_t n = 0; n < kOracleF65.size(); ++n) {
        INFO("N " << n);
        CHECK(statRollSuccesses(int(n), 65) == kOracleF65[n]);
    }
    // The first fourteen rand() values after srand(0), mod 100 (oracle-fit rng0-table.txt).
    constexpr std::array<int, 14> kMod100 = {38, 19, 38, 37, 55, 97, 65, 85, 50, 12, 53, 0, 42, 81};
    for (size_t i = 0; i < kMod100.size(); ++i) {
        INFO("draw " << i);
        CHECK(statRollValue(int(i)) % 100 == kMod100[i]);
    }
    // f(N, 50): the same values counted against 50 (38 19 38 37 are below, 55 97 65 85 50 are not -- 50 is
    // not below 50 -- 12 is, 53 is not, 0 and 42 are).
    constexpr std::array<int, 13> kF50 = {0, 1, 2, 3, 4, 4, 4, 4, 4, 4, 5, 5, 6};
    for (size_t n = 0; n < kF50.size(); ++n) {
        INFO("N " << n);
        CHECK(statRollSuccesses(int(n), 50) == kF50[n]);
    }
    // Strict comparison: draw 6 is 65 mod 100, so it does not count at p = 65 (f(7, 65) = f(6, 65) = 5).
    CHECK(statRollSuccesses(7, 65) == 5);
    CHECK(statRollSuccesses(7, 66) == 6);
}

TEST_CASE("rollStatDamage applies f(N, p) with the floor at 1 for subtract and no ceiling for add", "[stage16][roller]") {
    CHECK(rollStatDamage(10, 6, 65, StatDamageMode::kSubtract) == 5);   // f(6, 65) = 5
    CHECK(rollStatDamage(3, 6, 65, StatDamageMode::kSubtract) == 1);    // 3 - 5 floors at 1
    CHECK(rollStatDamage(1, 30, 65, StatDamageMode::kSubtract) == 1);   // already at the floor
    CHECK(rollStatDamage(50, 7, 65, StatDamageMode::kAdd) == 55);       // f(7, 65) = 5
    CHECK(rollStatDamage(95, 30, 65, StatDamageMode::kAdd) == 114);     // f(30, 65) = 19, no ceiling here
    CHECK(rollStatDamage(42, 0, 65, StatDamageMode::kSubtract) == 42);  // N = 0: unchanged
    CHECK(rollStatDamage(42, 0, 65, StatDamageMode::kAdd) == 42);
    // A pure function of (N, p): the same call twice gives the same value.
    CHECK(rollStatDamage(80, 13, 50, StatDamageMode::kSubtract) == rollStatDamage(80, 13, 50, StatDamageMode::kSubtract));
}
