#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <optional>
#include <string>

#include "combat_test_util.h"
#include "rules/attack_plan.h"
#include "rules/combat.h"
#include "rules/combat_eligibility.h"
#include "rules/orders.h"
#include "rules/presentation.h"

using namespace cwg2;
using namespace cwg2::rules_test;

namespace {
// makeUniformTerrFx()'s class-1 rows plus class-7 rows (both formations) with Attack 4 and
// Morale 0: the ranged MP rung reads a resolved Attack cost, and a class-7 attack number is
// exactly stat9 * 4 * 0.2 * 0.02 = stat9 * 0.016 (no leader, flat map, Morale 0).
TerrFxTable ladderTerrFx() {
    const std::string tsv =
        kTerrFxHeader +
        "1\tGrass\t1\t0\tGrass\t0\t1\t3\t0\t3\t0\t1\t6\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tGrass\r\n"
        "1\tGrass\t1\t1\tGrass\t0\t1\t3\t0\t3\t0\t1\t6\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tGrass\r\n"
        "1\tGrass\t7\t0\tGrass\t0\t1\t3\t4\t3\t0\t1\t6\t2\t0\t0\t0\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tGrass\r\n"
        "1\tGrass\t7\t1\tGrass\t0\t1\t3\t4\t3\t0\t1\t6\t2\t0\t0\t0\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tGrass\r\n";
    return parseTerrFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TERRFX.TXT");
}
struct Ladder {
    ScenarioMap map = makeUniformMap(10, 10);
    TileInfoTable tiles = makeUniformTileInfo();
    TransFxTable trans = treeTransFx();
    TerrFxTable terrFx = ladderTerrFx();
    SpreadTable types = formChangeUnitTypes();  // combat_test_util.h: idx 0..3 as documented there
    SpreadTable weapons = weaponsWithIndirect();  // idx 0 501 R0, 1 502 R1, 2 505 R5, 3 506 R5 indirect
    BattleState state;
    OrderResult eligible(int targetHexId, AttackEligibilityOptions opts = {}) const {
        const BattleUnit& a = state.units[0];
        return attackEligibilityFrom(state, 0, a.hexId, a.mp, targetHexId, types, weapons, map, tiles, terrFx, trans,
                                     opts);
    }
};
// A deployed artillery piece (idx 0) at 202 with weapon `weaponIdx`, stats 90/90/90
// (attack number 1.44), MP 5, supply 8; an enemy infantry (idx 1) at `targetHex`.
Ladder gunVsInfantry(int weaponIdx = 2, int targetHex = 205) {
    Ladder f;
    BattleUnit gun;
    gun.side = 0; gun.hexId = 202; gun.unitTypeIdx = 1; gun.weaponIdx = weaponIdx;
    gun.men = gun.origMen = 100; gun.supply = 8; gun.mp = 5; gun.formation = 1;
    gun.stat7 = gun.stat8 = gun.stat9 = 90;
    f.state.addUnit(gun);
    BattleUnit foe = gun;
    foe.side = 1; foe.hexId = targetHex; foe.unitTypeIdx = 0; foe.weaponIdx = 0;
    f.state.addUnit(foe);
    return f;
}
// An infantry attacker (idx 0, weapon 501, formation 1) at 202 and an enemy at `targetHex`.
Ladder infantryVsInfantry(int targetHex = 203) {
    Ladder f = gunVsInfantry(0, targetHex);
    f.state.units[0].unitTypeIdx = 0;
    return f;
}
void requireRefusal(const OrderResult& r, AttackRefusal code) {
    CHECK_FALSE(r.ok);
    CHECK(r.refusal == code);
    const AttackRefusalFeedback fb = attackRefusalFeedback(code);
    CHECK(r.reason == std::string(fb.text ? fb.text : ""));
}
}  // namespace

TEST_CASE("Ranged ladder: one literal per 00490430 rung", "[stage15][ladder]") {
    CHECK(gunVsInfantry().eligible(205).ok);
    {
        const auto f = gunVsInfantry();
        requireRefusal(f.eligible(205, {.night = true}), AttackRefusal::kNight);  // 1: 49056d
    }
    {
        auto f = gunVsInfantry();
        f.state.units[0].formation = 0;  // limbered, Form Change 1
        requireRefusal(f.eligible(205), AttackRefusal::kLimbered);  // 2: 490588/4905a3, silent
        f.state.units[0].unitTypeIdx = 2;  // Heavy Artillery: Form Change 0 -- exempt by data
        CHECK(f.eligible(205).ok);
    }
    {
        auto f = gunVsInfantry();
        f.state.units[0].mp = 3;  // Attack 4: 3 - 4 < 0
        requireRefusal(f.eligible(205), AttackRefusal::kNoPath);  // 3: 4905bb
        f.state.units[0].mp = 4;  // 4 - 4 == 0 passes (jns)
        CHECK(f.eligible(205).ok);
    }
    {
        auto f = gunVsInfantry(2, 208);  // distance 6 > Range 5
        requireRefusal(f.eligible(208), AttackRefusal::kOutOfReach);  // 4: 4905c7, No_sir only
        f.state.moveUnit(1, 207);  // distance 5 == Range
        CHECK(f.eligible(207).ok);
    }
    {
        auto f = gunVsInfantry();
        f.state.units[0].supply = 0;
        requireRefusal(f.eligible(205), AttackRefusal::kNoSupply);  // 5: 4905d4
    }
    {
        auto f = gunVsInfantry();
        hexRef(f.map, 203).u2 = 32768;  // TRANSFX Tree between 202 and 205
        CHECK(f.eligible(205).ok);       // Line of Fire off
        requireRefusal(f.eligible(205, {.lineOfFire = true}), AttackRefusal::kLineOfFire);  // 7: 49061e
    }
}

TEST_CASE("Ranged 0xc stands only for a direct weapon (490623 late return, Q13)", "[stage15][ladder]") {
    auto f = gunVsInfantry(/*506 indirect*/ 3);
    hexRef(f.map, 203).u2 = 32768;
    CHECK(f.eligible(205, {.lineOfFire = true}).ok);  // enemy kind 2, spotted: 0xc cleared
    CHECK(indirectTargetEligibility(f.state, 0, 204, f.types, f.weapons, f.map, f.tiles, f.terrFx, f.trans,
                                    {.lineOfFire = true})
              .ok);  // empty aimed hex: the 0x77 consent decides, never 0xc
}

TEST_CASE("Ranged ladder double failures: the earlier rung wins", "[stage15][ladder]") {
    {
        auto f = gunVsInfantry();
        f.state.units[0].formation = 0;
        requireRefusal(f.eligible(205, {.night = true}), AttackRefusal::kNight);  // night + limbered
    }
    {
        auto f = gunVsInfantry();
        f.state.units[0].formation = 0;
        f.state.units[0].mp = 3;
        requireRefusal(f.eligible(205), AttackRefusal::kLimbered);  // limbered + MP
    }
    {
        auto f = gunVsInfantry(2, 208);
        f.state.units[0].mp = 3;
        requireRefusal(f.eligible(208), AttackRefusal::kNoPath);  // MP + reach
    }
    {
        auto f = gunVsInfantry(2, 208);
        f.state.units[0].supply = 0;
        requireRefusal(f.eligible(208), AttackRefusal::kOutOfReach);  // reach + supply
    }
    {
        auto f = gunVsInfantry();
        f.state.units[0].supply = 0;
        hexRef(f.map, 203).u2 = 32768;
        requireRefusal(f.eligible(205, {.lineOfFire = true}), AttackRefusal::kNoSupply);  // supply + Line of Fire
    }
}

TEST_CASE("Dispatch is on weapon Range >= 2, not on distance (00416c10)", "[stage15][ladder]") {
    BattleUnit u;
    const SpreadTable weapons = weaponsWithIndirect();
    u.weaponIdx = 0; CHECK_FALSE(attackUsesRangedLadder(u, weapons));  // Range 0
    u.weaponIdx = 1; CHECK_FALSE(attackUsesRangedLadder(u, weapons));  // Range 1
    u.weaponIdx = 2; CHECK(attackUsesRangedLadder(u, weapons));        // Range 5
    u.weaponIdx = 3; CHECK(attackUsesRangedLadder(u, weapons));        // Range 5, indirect
    // A Range 5 gun attacking an ADJACENT hex takes the ranged ladder: the limber rung,
    // which the melee ladder does not have, refuses it.
    auto f = gunVsInfantry(2, 203);
    f.state.units[0].formation = 0;
    requireRefusal(f.eligible(203), AttackRefusal::kLimbered);
}

TEST_CASE("Melee ladder: night is rung 1 (00491260 4912b1)", "[stage15][ladder]") {
    CHECK(infantryVsInfantry().eligible(203).ok);
    requireRefusal(infantryVsInfantry().eligible(203, {.night = true}), AttackRefusal::kNight);
    auto f = infantryVsInfantry();
    f.state.units[0].supply = 0;
    requireRefusal(f.eligible(203, {.night = true}), AttackRefusal::kNight);  // night + supply
    requireRefusal(f.eligible(203), AttackRefusal::kNoSupply);
}

TEST_CASE("indirectTargetEligibility runs the ranged ladder on empty and occupied hexes", "[stage15][ladder]") {
    const auto check = [](const Ladder& f, int hex, AttackEligibilityOptions opts) {
        return indirectTargetEligibility(f.state, 0, hex, f.types, f.weapons, f.map, f.tiles, f.terrFx, f.trans,
                                         opts);
    };
    const auto f = gunVsInfantry(3);
    requireRefusal(check(f, 205, {.night = true}), AttackRefusal::kNight);  // occupied
    requireRefusal(check(f, 204, {.night = true}), AttackRefusal::kNight);  // empty
    requireRefusal(check(f, 208, {}), AttackRefusal::kOutOfReach);          // empty, distance 6
    CHECK(check(f, 204, {}).ok);
}

TEST_CASE("resolveAttack runs the same ladder once, before any mutation", "[stage15][ladder]") {
    {
        auto f = gunVsInfantry(2, 208);
        f.state.units[0].supply = 0;
        const BattleState before = f.state;
        FixedRng rng(0);
        const AttackResult r = resolveAttack(f.state, 0, 208, f.types, f.weapons, f.terrFx, f.trans, f.tiles, f.map,
                                             rng, nullptr);
        CHECK_FALSE(r.ok);
        CHECK(r.refusal == AttackRefusal::kOutOfReach);  // reach (rung 4) precedes supply (rung 5)
        CHECK(r.reason.empty());
        CHECK(f.state == before);
    }
    {
        auto f = gunVsInfantry();
        f.state.units[0].supply = 0;
        const BattleState before = f.state;
        FixedRng rng(0);
        AttackOptions opts;
        opts.night = true;
        const AttackResult r = resolveAttack(f.state, 0, 205, f.types, f.weapons, f.terrFx, f.trans, f.tiles, f.map,
                                             rng, nullptr, opts);
        CHECK(r.refusal == AttackRefusal::kNight);  // night before supply
        CHECK(r.reason == kNightText);
        CHECK(f.state == before);
    }
}

TEST_CASE("The 00490330 table: one presentation per refusal code", "[stage15][ladder]") {
    using RP = RefusalPresentation;
    const auto kind = [](AttackRefusal c) { return attackRefusalFeedback(c).kind; };
    const auto text = [](AttackRefusal c) { return std::string(attackRefusalFeedback(c).text); };
    CHECK(kind(AttackRefusal::kNone) == RP::kPortGate);
    CHECK(kind(AttackRefusal::kNoPath) == RP::kMessage);            CHECK(text(AttackRefusal::kNoPath) == kNoPathText);
    CHECK(kind(AttackRefusal::kNotWorthy) == RP::kMessage);         CHECK(text(AttackRefusal::kNotWorthy) == kNotWorthyText);
    CHECK(kind(AttackRefusal::kNoSupply) == RP::kMessage);          CHECK(text(AttackRefusal::kNoSupply) == kNoSupplyText);
    CHECK(kind(AttackRefusal::kChargeRefused) == RP::kReasonThenNoSir);
    CHECK(kind(AttackRefusal::kChargeNoSupply) == RP::kMessage);    CHECK(text(AttackRefusal::kChargeNoSupply) == kChargeNotEnoughSupplyText);
    CHECK(kind(AttackRefusal::kChargeLosingHeart) == RP::kMessage); CHECK(text(AttackRefusal::kChargeLosingHeart) == kChargeLosingHeartText);
    CHECK(kind(AttackRefusal::kLimbered) == RP::kSilent);
    CHECK(kind(AttackRefusal::kOutOfReach) == RP::kNoSir);
    CHECK(kind(AttackRefusal::kLineOfFire) == RP::kNoSir);
    CHECK(kind(AttackRefusal::kNoSafeFallback) == RP::kNoSir);
    CHECK(kind(AttackRefusal::kNight) == RP::kMessage);             CHECK(text(AttackRefusal::kNight) == kNightText);
    CHECK(attackRefusalModalText(AttackRefusal::kNone, "") == std::optional<std::string>(kPortGateFallbackText));
    CHECK(attackRefusalModalText(AttackRefusal::kNone, "This unit has already fired") ==
          std::optional<std::string>("This unit has already fired"));
    CHECK(attackRefusalModalText(AttackRefusal::kNight, "") == std::optional<std::string>(kNightText));
    CHECK(attackRefusalModalText(AttackRefusal::kOutOfReach, "") == std::nullopt);
    CHECK(attackRefusalModalText(AttackRefusal::kLimbered, "") == std::nullopt);
    CHECK(attackRefusalModalText(AttackRefusal::kChargeRefused, "") == std::nullopt);
    CHECK(attackRefusalModalText(AttackRefusal::kChargeRefused, kChargeInsufficientMoraleText) ==
          std::optional<std::string>(kChargeInsufficientMoraleText));
    // string_3.txt 40/42 and string_12.txt 187, verbatim, joined with "\n" (orders.h kCharge*Text convention).
    CHECK(std::string(kNoPathText) == "Sir, there is no chance of attacking that enemy.\nTime is too short, they "
                                      "are too far away,\nand the countryside is unforgiving.");
    CHECK(std::string(kNoSupplyText) == "What shall we do, stone them?\nWe have no cartridges!");
    CHECK(std::string(kNightText) == "Sir, I can scarce see my hand, let alone the enemy.\nNo army can fight by "
                                     "night.\nIf you must move us, then so be it.\nI say let them as can, sleep.");
}

TEST_CASE("canAttackHex is the terrain-free subset of the ladders, in ladder order", "[stage15][ladder]") {
    const auto can = [](const Ladder& f, int hex) {
        return canAttackHex(f.state, 0, hex, f.types, f.weapons, f.map);
    };
    {
        auto f = gunVsInfantry(2, 208);
        f.state.units[0].formation = 0;
        requireRefusal(can(f, 208), AttackRefusal::kLimbered);    // limbered + reach
        f.state.units[0].formation = 1;
        f.state.units[0].supply = 0;
        requireRefusal(can(f, 208), AttackRefusal::kOutOfReach);  // reach + supply
    }
    {
        auto f = infantryVsInfantry(205);
        f.state.units[0].supply = 0;
        requireRefusal(can(f, 205), AttackRefusal::kNoSupply);    // melee interim: supply before reach (T5 flips)
    }
}

TEST_CASE("00464e50 threshold: 1.1 for Range > 1 or class 5 in formation 0, else 1.2", "[stage15][worthiness]") {
    CHECK(worthinessThreshold(/*range*/ 5, /*class*/ 7, /*formation*/ 1) == 1.1);
    CHECK(worthinessThreshold(2, 1, 1) == 1.1);
    CHECK(worthinessThreshold(1, 5, 0) == 1.1);  // mounted cavalry
    CHECK(worthinessThreshold(1, 5, 1) == 1.2);
    CHECK(worthinessThreshold(0, 1, 0) == 1.2);
    CHECK(worthinessThreshold(1, 1, 1) == 1.2);
}

TEST_CASE("00464e50 decision is strict at the threshold and at 4.0", "[stage15][worthiness]") {
    // fcom; test ah,0x41; jne: equality fails.
    CHECK_FALSE(worthinessPasses(1.1, 1.1, 0, 0));
    CHECK(worthinessPasses(std::nextafter(1.1, 2.0), 1.1, 0, 0));
    CHECK_FALSE(worthinessPasses(1.2, 1.2, 0, 0));
    CHECK(worthinessPasses(std::nextafter(1.2, 2.0), 1.2, 0, 0));
    // 004694d0 == 0: an empty hex fails once the number fails, whatever the strength.
    CHECK_FALSE(worthinessPasses(0.5, 1.2, 1000, 0));
    // 00475180 / sum > 4.0 (4ea230), strict.
    CHECK_FALSE(worthinessPasses(0.5, 1.2, 400, 100));
    CHECK(worthinessPasses(0.5, 1.2, 401, 100));
    CHECK_FALSE(worthinessPasses(0.5, 1.2, 399, 100));
}

TEST_CASE("attackWorthy composes calcAttackNumberAtHex, organizationStrength and sumTroopsInHex",
          "[stage15][worthiness]") {
    const auto worthy = [](const Ladder& f, int hex, int fromHex) {
        return attackWorthy(f.state, 0, hex, fromHex, f.types, f.weapons, f.map, f.tiles, f.terrFx, f.trans);
    };
    {
        auto f = gunVsInfantry();                         // class 7, Range 5: threshold 1.1
        f.state.units[0].stat9 = 69;                       // AN = 69 * 0.016 = 1.104
        CHECK(worthy(f, 205, 202));
        CHECK(worthy(f, 204, 202));                        // the number alone passes an empty hex
        f.state.units[0].stat9 = 68;                       // AN = 1.088
        CHECK_FALSE(worthy(f, 204, 202));                  // empty hex fails
        CHECK_FALSE(worthy(f, 205, 202));                  // 86 / 86 = 1.0
        f.state.units[0].men = 402;                        // strength lround(0.855625 * 402) = 344 = 4.0 * 86
        CHECK_FALSE(worthy(f, 205, 202));
        f.state.units[0].men = 403;                        // 345 / 86 > 4.0
        CHECK(worthy(f, 205, 202));
    }
    {
        // fromHexId is the elevation term's own hex (DAT_004f9ed4): Range >= 2 subtracts the raw
        // signed delta, so standing 10 higher adds 10 * 0.02 = 0.2.
        auto f = gunVsInfantry();
        f.state.units[0].stat9 = 68;                       // 1.088 from 202 (flat)
        hexRef(f.map, 302).elevGrid = 10;
        CHECK_FALSE(worthy(f, 204, 202));
        CHECK(worthy(f, 204, 302));                        // 1.288
    }
    {
        // Class 5 in formation 0 takes 1.1 even at Range 0; formation 1 takes 1.2.
        auto f = infantryVsInfantry();
        f.state.units[0].unitTypeIdx = 3;                  // 9005 cavalry; ladderTerrFx has no class-5 row: Morale 0
        f.state.units[0].stat9 = 70;                       // AN = 1.12
        f.state.units[0].formation = 0;
        CHECK(worthy(f, 204, 202));
        f.state.units[0].formation = 1;
        CHECK_FALSE(worthy(f, 204, 202));
    }
}

TEST_CASE("Ranged rung 6 applies 00464e50 to every target, occupied included", "[stage15][worthiness]") {
    auto f = gunVsInfantry();
    f.state.units[0].stat9 = 60;  // AN 0.96; 86 / 86
    requireRefusal(f.eligible(205), AttackRefusal::kNotWorthy);
    auto ind = gunVsInfantry(3);
    ind.state.units[0].stat9 = 60;
    requireRefusal(indirectTargetEligibility(ind.state, 0, 205, ind.types, ind.weapons, ind.map, ind.tiles,
                                             ind.terrFx, ind.trans, {}),
                   AttackRefusal::kNotWorthy);  // occupied aimed hex
    requireRefusal(indirectTargetEligibility(ind.state, 0, 204, ind.types, ind.weapons, ind.map, ind.tiles,
                                             ind.terrFx, ind.trans, {}),
                   AttackRefusal::kNotWorthy);  // empty aimed hex: AN 0.96, no troops
}

TEST_CASE("Ranged double failures around rung 6", "[stage15][worthiness]") {
    {
        auto f = gunVsInfantry();
        f.state.units[0].stat9 = 60;
        f.state.units[0].supply = 0;
        requireRefusal(f.eligible(205), AttackRefusal::kNoSupply);  // supply + worthiness
    }
    {
        auto f = gunVsInfantry();
        f.state.units[0].stat9 = 60;
        hexRef(f.map, 203).u2 = 32768;
        requireRefusal(f.eligible(205, {.lineOfFire = true}), AttackRefusal::kNotWorthy);  // worthiness + Line of Fire
    }
}
