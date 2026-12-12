#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <optional>
#include <string>
#include <vector>

#include "combat_test_util.h"
#include "rules/attack_plan.h"
#include "rules/combat.h"
#include "rules/retreat.h"
#include "rules/combat_eligibility.h"
#include "rules/orders.h"
#include "rules/presentation.h"

using namespace cwg2;
using namespace cwg2::rules_test;

namespace {
// makeUniformTerrFx()'s class-1 rows (Attack `infantryAttack`, default 0) plus class-7 rows
// (both formations) with Attack 4 and Morale 0: the ranged MP rung reads a resolved Attack
// cost, and a class-7 attack number is exactly stat9 * 4 * 0.2 * 0.02 = stat9 * 0.016 (no
// leader, flat map, Morale 0).
TerrFxTable ladderTerrFx(int infantryAttack = 0) {
    const std::string a = std::to_string(infantryAttack);
    const std::string tsv =
        kTerrFxHeader +
        "1\tGrass\t1\t0\tGrass\t0\t1\t3\t" + a +
        "\t3\t0\t1\t6\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tGrass\r\n"
        "1\tGrass\t1\t1\tGrass\t0\t1\t3\t" + a +
        "\t3\t0\t1\t6\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tGrass\r\n"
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
        f.state.units[0].formation = 0;
        requireRefusal(f.eligible(208), AttackRefusal::kLimbered);  // limbered + reach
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
        const AttackResult r = resolveAttack(f.state, 0, 208, {f.types, f.weapons, f.map, f.tiles, f.terrFx, f.trans},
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
        opts.eligibility.night = true;
        const AttackResult r = resolveAttack(f.state, 0, 205, {f.types, f.weapons, f.map, f.tiles, f.terrFx, f.trans},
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
    CHECK(kind(AttackRefusal::kNoPath) == RP::kMessage);
    CHECK(text(AttackRefusal::kNoPath) == kNoPathText);
    CHECK(kind(AttackRefusal::kNotWorthy) == RP::kMessage);
    CHECK(text(AttackRefusal::kNotWorthy) == kNotWorthyText);
    CHECK(kind(AttackRefusal::kNoSupply) == RP::kMessage);
    CHECK(text(AttackRefusal::kNoSupply) == kNoSupplyText);
    CHECK(kind(AttackRefusal::kChargeRefused) == RP::kReasonThenNoSir);
    CHECK(kind(AttackRefusal::kChargeNoSupply) == RP::kMessage);
    CHECK(text(AttackRefusal::kChargeNoSupply) == kChargeNotEnoughSupplyText);
    CHECK(kind(AttackRefusal::kChargeLosingHeart) == RP::kMessage);
    CHECK(text(AttackRefusal::kChargeLosingHeart) == kChargeLosingHeartText);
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
    // string_3.txt 40/42 and string_12.txt 187, verbatim, joined with "\n" (presentation.h kCharge*Text convention).
    CHECK(std::string(kNoPathText) == "Sir, there is no chance of attacking that enemy.\nTime is too short, they "
                                      "are too far away,\nand the countryside is unforgiving.");
    CHECK(std::string(kNoSupplyText) == "What shall we do, stone them?\nWe have no cartridges!");
    CHECK(std::string(kNightText) == "Sir, I can scarce see my hand, let alone the enemy.\nNo army can fight by "
                                     "night.\nIf you must move us, then so be it.\nI say let them as can, sleep.");
    // string_1.txt 10 and string_2.txt 28/29, verbatim.
    CHECK(std::string(kFlankWarningText) ==
          "Sir, if we do not capture the enemy position,\nthe brigade has no safe place to fall back,\n"
          "and will surely break and run.\nAre you sure you want the boys to\ncarry out this attack?");
    CHECK(std::string(kDefenderRetreatedText) == "Sir, the defender's men have given up their ground.");
    CHECK(std::string(kAttackersWithdrewText) ==
          "The defensive volley was too much,\nThe attackers withdrew, and the defenders\n"
          "were barely bloodied at all.");
}

TEST_CASE("Port-only gates run ahead of both ladders: wrong side, already fired, friendly target",
          "[stage15][ladder]") {
    {
        auto f = infantryVsInfantry();
        f.state.units[1].side = 0;  // the target hex holds a friend
        const OrderResult r = f.eligible(203);
        CHECK_FALSE(r.ok);
        CHECK(r.refusal == AttackRefusal::kNone);
        CHECK(r.reason.empty());
    }
    {
        auto f = gunVsInfantry();
        f.state.units[0].fired = true;
        const OrderResult r = f.eligible(205, {.night = true});  // ahead of rung 1
        CHECK_FALSE(r.ok);
        CHECK(r.refusal == AttackRefusal::kNone);
        CHECK(r.reason == "This unit has already fired");
    }
    {
        auto f = infantryVsInfantry();
        f.state.currentSide = 1;  // not the attacker's half
        CHECK(f.eligible(203).refusal == AttackRefusal::kNone);
        CHECK_FALSE(f.eligible(203).ok);
    }
}

TEST_CASE("A Range 1 weapon takes the melee ladder: two hexes away is no path, not a standoff shot",
          "[stage15][ladder]") {
    auto f = infantryVsInfantry(204);  // distance 2
    f.state.units[0].weaponIdx = 1;    // 502, Range 1
    requireRefusal(f.eligible(204), AttackRefusal::kNoPath);
    f.state.moveUnit(1, 203);  // adjacent
    CHECK(f.eligible(203).ok);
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

TEST_CASE("Melee ladder: one literal per 00491260 rung", "[stage15][melee]") {
    using CI = ChargeIntent;
    CHECK(infantryVsInfantry().eligible(203).ok);
    requireRefusal(infantryVsInfantry().eligible(203, {.night = true}), AttackRefusal::kNight);   // 1
    requireRefusal(infantryVsInfantry(205).eligible(205), AttackRefusal::kNoPath);               // 2: not adjacent
    {
        auto f = infantryVsInfantry();
        f.state.units[0].formation = 0;  // needs the Form 3 reform
        f.state.units[0].mp = 2;
        requireRefusal(f.eligible(203), AttackRefusal::kNoPath);                                 // 3: 00491760
    }
    {
        auto f = infantryVsInfantry();
        f.state.units[0].stat7 = 24;
        requireRefusal(f.eligible(203), AttackRefusal::kNotWorthy);                              // 4: 004651c0
    }
    {
        auto f = infantryVsInfantry();
        f.state.units[0].stat9 = 70;  // AN 1.06; strength 86 vs 86
        requireRefusal(f.eligible(203), AttackRefusal::kNotWorthy);                              // 5: 00464e50
    }
    {
        auto f = infantryVsInfantry();  // moralePool[0] == 0 < cost 40
        const OrderResult r = f.eligible(203, {.charge = CI::kArmed});
        CHECK_FALSE(r.ok);
        CHECK(r.refusal == AttackRefusal::kChargeRefused);                                       // 6: code 5
        CHECK(r.reason == kChargeInsufficientMoraleText);  // 00464a70's own modal (string 36)
    }
    {
        auto f = infantryVsInfantry();
        f.state.units[0].stat7 = 60;  // readiness 0.96 < 1.4 - 0.3
        requireRefusal(f.eligible(203, {.charge = CI::kArmed}), AttackRefusal::kChargeLosingHeart);  // 6: code 7
    }
    {
        auto f = infantryVsInfantry();
        f.state.units[0].supply = 0;
        requireRefusal(f.eligible(203), AttackRefusal::kNoSupply);                               // 7
    }
    {
        auto f = infantryVsInfantry();
        f.state.moralePool[0] = 1000;  // paid Charge clears: the flag stays set
        f.state.units[0].supply = 1;
        CHECK(f.eligible(203).ok);  // ordinary: 1 - 0 - 1 == 0
        requireRefusal(f.eligible(203, {.charge = CI::kArmed}), AttackRefusal::kChargeNoSupply);  // 8: 1 - 1 - 1 < 0
        f.state.units[0].supply = 2;
        CHECK(f.eligible(203, {.charge = CI::kArmed}).ok);
    }
    {
        // kAccepted (resolveAttack replaying an accepted Charge): rung 6 is not re-run, rung 8 still applies.
        auto f = infantryVsInfantry();  // pool 0 would refuse rung 6
        CHECK(f.eligible(203, {.charge = CI::kAccepted}).ok);
        f.state.units[0].supply = 1;
        requireRefusal(f.eligible(203, {.charge = CI::kAccepted}), AttackRefusal::kChargeNoSupply);
    }
    {
        // Rung 5 reads the elevation at the attack-from hex (DAT_004f9ed4). 202 is not adjacent
        // to 204, so planAttack approaches (cheapest: 203).
        auto f = infantryVsInfantry(204);
        f.state.units[0].stat9 = 79;  // AN at a flat approach: 79 * 0.016 - 0.06 = 1.204 > 1.2
        CHECK(planAttack(f.state, 0, 204, f.types, f.weapons, f.map, f.tiles, f.terrFx, f.trans, {}).result.ok);
        for (int hex : {203, 104, 304, 105, 205, 305}) hexRef(f.map, hex).elevGrid = -1;  // every approach 1 lower
        CHECK(planAttack(f.state, 0, 204, f.types, f.weapons, f.map, f.tiles, f.terrFx, f.trans, {}).result.refusal ==
              AttackRefusal::kNotWorthy);  // 1.204 - 0.02 = 1.184: elevation read at the attack-from hex
    }
}

TEST_CASE("Melee ladder double failures: the earlier rung wins", "[stage15][melee]") {
    using CI = ChargeIntent;
    requireRefusal(infantryVsInfantry(205).eligible(205, {.night = true}), AttackRefusal::kNight);  // 1 + 2
    {
        auto f = infantryVsInfantry(205);
        f.state.units[0].stat7 = 24;
        requireRefusal(f.eligible(205), AttackRefusal::kNoPath);  // 2 + 4
    }
    {
        auto f = infantryVsInfantry(205);
        f.state.units[0].supply = 0;
        requireRefusal(f.eligible(205), AttackRefusal::kNoPath);  // 2 + 7
    }
    {
        auto f = infantryVsInfantry();
        f.state.units[0].formation = 0;
        f.state.units[0].mp = 2;
        f.state.units[0].stat7 = 24;
        requireRefusal(f.eligible(203), AttackRefusal::kNoPath);  // 3 + 4
    }
    {
        auto f = infantryVsInfantry();
        f.state.units[0].stat7 = 24;  // also readiness 0.384: rung 6 would say 7
        requireRefusal(f.eligible(203, {.charge = CI::kArmed}), AttackRefusal::kNotWorthy);  // 4 + 6
    }
    {
        auto f = infantryVsInfantry();
        f.state.units[0].stat9 = 70;
        f.state.units[0].stat7 = 60;
        requireRefusal(f.eligible(203, {.charge = CI::kArmed}), AttackRefusal::kNotWorthy);  // 5 + 6
    }
    {
        auto f = infantryVsInfantry();
        f.state.units[0].stat7 = 60;
        f.state.units[0].supply = 0;
        requireRefusal(f.eligible(203, {.charge = CI::kArmed}), AttackRefusal::kChargeLosingHeart);  // 6 + 7
    }
    {
        auto f = infantryVsInfantry();  // pool 0
        f.state.units[0].supply = 0;
        CHECK(f.eligible(203, {.charge = CI::kArmed}).refusal == AttackRefusal::kChargeRefused);  // 6 + 7
    }
    {
        auto f = infantryVsInfantry();
        f.state.moralePool[0] = 1000;
        f.state.units[0].supply = 0;
        requireRefusal(f.eligible(203, {.charge = CI::kArmed}), AttackRefusal::kNoSupply);  // 7 + 8
    }
}

TEST_CASE("004651c0 per difficulty: strict at 24, at t and at u8", "[stage15][melee]") {
    // Beginner: each of stat7, stat8, stat9 > 24.
    CHECK(meleeDifficultyGatePasses(0, 25, 25, 25, 0, 0, 0.0, 0.0));
    CHECK_FALSE(meleeDifficultyGatePasses(0, 24, 25, 25, 0, 0, 0.0, 0.0));
    CHECK_FALSE(meleeDifficultyGatePasses(0, 25, 24, 25, 0, 0, 0.0, 0.0));
    CHECK_FALSE(meleeDifficultyGatePasses(0, 25, 25, 24, 0, 0, 0.0, 0.0));
    // Intermediate: also (160 - sum) < u8, strict (setl).
    CHECK_FALSE(meleeDifficultyGatePasses(1, 50, 50, 50, 0, 0, 0.0, 10.0));  // 10 < 10 fails
    CHECK(meleeDifficultyGatePasses(1, 50, 50, 50, 0, 0, 0.0, 11.0));
    CHECK_FALSE(meleeDifficultyGatePasses(1, 24, 68, 68, 0, 0, 0.0, 99.0));  // the > 24 tests still apply
    // Advanced: u7 75, stat10 51, stat11 51 -> 4*75 + 51 + 51 = 402 -> t = (67 - 70) * (-1/3) + 24 = 25.0 exactly.
    CHECK_FALSE(meleeDifficultyGatePasses(2, 25, 26, 26, 51, 51, 75.0, 99.0));  // 25 > 25 fails
    CHECK_FALSE(meleeDifficultyGatePasses(2, 26, 26, 26, 51, 51, 75.0, 92.0));  // 170 - 78 = 92 < 92 fails
    CHECK(meleeDifficultyGatePasses(2, 26, 26, 26, 51, 51, 75.0, 93.0));
    // Any other difficulty refuses (4651df).
    CHECK_FALSE(meleeDifficultyGatePasses(3, 90, 90, 90, 90, 90, 90.0, 90.0));
    CHECK_FALSE(meleeDifficultyGatePasses(-1, 90, 90, 90, 90, 90, 90.0, 90.0));
}

TEST_CASE("The melee ladder reads the difficulty and the leader block (rung 4 alone)", "[stage15][melee]") {
    SECTION("leader u8") {
        auto f = infantryVsInfantry();
        BattleUnit& u = f.state.units[0];
        u.stat7 = u.stat8 = u.stat9 = 50;
        u.men = 1000;
        // Rung 5 passes on strength: lround(0.390625 * 1000) = 391 > 4 * 86, so a refusal here is rung 4.
        CHECK(f.eligible(203, {.difficulty = 0}).ok);
        requireRefusal(f.eligible(203, {.difficulty = 1}), AttackRefusal::kNotWorthy);  // 160 - 150 = 10 < 0 fails
        LeaderState leader;
        leader.u8 = 11;
        f.state.leaders.push_back(leader);
        f.state.units[0].leaderIdx = 0;
        CHECK(f.eligible(203, {.difficulty = 1}).ok);  // 10 < 11
        f.state.leaders[0].u8 = 10;                    // 10 < 10 fails again
        const BattleState before = f.state;
        FixedRng rng(0);
        AttackOptions opts;
        opts.eligibility.difficulty = 1;
        const AttackResult r = resolveAttack(f.state, 0, 203, {f.types, f.weapons, f.map, f.tiles, f.terrFx, f.trans},
                                             rng, nullptr, opts);
        CHECK(r.refusal == AttackRefusal::kNotWorthy);  // AttackOptions::eligibility.difficulty reaches the preflight
        CHECK(f.state == before);
    }
    SECTION("no leader: u8 clamps to 1") {
        // 0044aed0 clamps u8 to [1, 99]: without a leader Intermediate reads u8 = 1, so
        // 160 - sum < 1 needs a sum of 160 (54/53/53); 159 (53/53/53) fails.
        auto g = infantryVsInfantry();
        BattleUnit& v = g.state.units[0];
        v.stat8 = v.stat9 = 53;
        v.stat7 = 53;
        v.men = 1000;  // rung 5 passes on strength
        requireRefusal(g.eligible(203, {.difficulty = 1}), AttackRefusal::kNotWorthy);
        v.stat7 = 54;
        CHECK(g.eligible(203, {.difficulty = 1}).ok);  // 160 - 160 = 0 < 1
    }
}

TEST_CASE("resolveAttack's preflight reads every AttackOptions::eligibility field", "[stage15][melee]") {
    const auto resolve = [](Ladder f, AttackOptions opts, int hex) {
        FixedRng rng(0);
        return resolveAttack(f.state, 0, hex, {f.types, f.weapons, f.map, f.tiles, f.terrFx, f.trans}, rng, nullptr,
                             opts);
    };
    {
        AttackOptions opts;
        opts.eligibility.night = true;
        CHECK(resolve(infantryVsInfantry(), opts, 203).refusal == AttackRefusal::kNight);
    }
    {
        auto f = gunVsInfantry();
        hexRef(f.map, 203).u2 = 32768;  // TRANSFX Tree between 202 and 205
        AttackOptions opts;
        opts.eligibility.lineOfFire = true;
        CHECK(resolve(f, opts, 205).refusal == AttackRefusal::kLineOfFire);
    }
    {
        // eligibility.charge is the intent: kAccepted runs rung 8 only; kArmed (00464a70 not
        // yet run) is refused with no reason and the state untouched.
        auto f = infantryVsInfantry();
        f.state.units[0].supply = 1;
        AttackOptions opts;
        opts.eligibility.charge = ChargeIntent::kAccepted;
        CHECK(resolve(f, opts, 203).refusal == AttackRefusal::kChargeNoSupply);
        f.state.units[0].supply = 8;
        const BattleState before = f.state;
        opts.eligibility.charge = ChargeIntent::kArmed;
        FixedRng rng(0);
        const AttackResult armed = resolveAttack(f.state, 0, 203, {f.types, f.weapons, f.map, f.tiles, f.terrFx,
                                                 f.trans}, rng, nullptr, opts);
        CHECK_FALSE(armed.ok);
        CHECK(armed.reason.empty());
        CHECK(armed.refusal == AttackRefusal::kNone);
        CHECK(f.state == before);
        opts.eligibility.charge = ChargeIntent::kNone;
        CHECK(resolve(f, opts, 203).ok);
    }
}

TEST_CASE("planAttack reports the cheapest reachable approach's own rung, not 'no path'", "[stage15][melee]") {
    auto f = infantryVsInfantry(205);  // 202 -> 204 costs 2 (Move 1), 204 borders 205
    f.state.units[0].supply = 0;
    const auto planned = planAttack(f.state, 0, 205, f.types, f.weapons, f.map, f.tiles, f.terrFx, f.trans, {});
    CHECK_FALSE(planned.result.ok);
    CHECK(planned.result.refusal == AttackRefusal::kNoSupply);  // rung 7 at the approach
    f.state.units[0].mp = 0;  // no approach reachable at all
    CHECK(planAttack(f.state, 0, 205, f.types, f.weapons, f.map, f.tiles, f.terrFx, f.trans, {}).result.refusal ==
          AttackRefusal::kNoPath);
}

TEST_CASE("The Charge intent can change the chosen approach (re-plans must reuse it)", "[stage15][melee]") {
    // Attacker 202 -> target 204; cheapest approach 203 sits 2 lower. Readiness there:
    // (70*4*0.2 - |2|*2) * 0.02 = 1.04 < 1.1 -> rung 6 code 7; the attack number there
    // ((99*4*0.2 - 3 - 4) * 0.02 = 1.444) still clears rung 5. A flat approach keeps
    // readiness 1.12 and the number 1.524 > 1.4 (a free Charge).
    auto f = infantryVsInfantry(204);
    f.state.units[0].stat7 = 70;
    f.state.units[0].stat9 = 99;
    hexRef(f.map, 203).elevGrid = -2;
    const auto plain = planAttack(f.state, 0, 204, f.types, f.weapons, f.map, f.tiles, f.terrFx, f.trans, {});
    REQUIRE(plain.result.ok);
    CHECK(plain.plan->fromHexId == 203);
    const auto armed = planAttack(f.state, 0, 204, f.types, f.weapons, f.map, f.tiles, f.terrFx, f.trans,
                                  {.charge = ChargeIntent::kArmed});
    REQUIRE(armed.result.ok);
    CHECK(armed.plan->fromHexId != 203);
    CHECK_FALSE(equivalentAttackPlan(*plain.plan, *armed.plan));
}

TEST_CASE("Flank probe (rung 9): no friend-free approach and no admissible flank warns", "[stage15][melee]") {
    // Attacker A (MP 3: two Move-1 steps, mpAfterDebit collapses the last 1) at 806 ->
    // target 809. The only approach within two steps is 808, through 807 held by a
    // Stack-2 friend (artillery, compatible with the Stack-1 attacker): the
    // strict-stacking flood reaches no hex beside 809 (local_4 = 1).
    // From 808, d = S: flanks d+1 = SW 709 and d+5 = SE 909, both bordering 809.
    const auto setup = [](std::vector<int> enemyFlanks, int rows) {
        Ladder f = infantryVsInfantry(809);
        f.map = makeUniformMap(10, rows);
        f.state.moveUnit(0, 806);
        f.state.units[0].mp = 3;
        BattleUnit friendGun = f.state.units[0];
        friendGun.hexId = 807; friendGun.unitTypeIdx = 1; friendGun.weaponIdx = 2;
        f.state.addUnit(friendGun);
        for (int hex : enemyFlanks) {
            BattleUnit foe = f.state.units[1];
            foe.hexId = hex;
            f.state.addUnit(foe);
        }
        return f;
    };
    const auto plan = [](const Ladder& f) {
        return planAttack(f.state, 0, 809, f.types, f.weapons, f.map, f.tiles, f.terrFx, f.trans, {});
    };
    {
        const auto f = setup({709, 909}, 11);
        const auto planned = plan(f);
        REQUIRE(planned.result.ok);
        CHECK(planned.plan->fromHexId == 808);
        CHECK(planned.plan->flankWarning);
        // Stage 16 T4: rung 9's -1 skips the notice block (4915be), so the plan carries none even when
        // 00463840 would answer for the target from the attack-from hex.
        auto surprise = f;
        surprise.state.units[1].attackedFromDir.fill(true);
        REQUIRE(orderLadderNotice(surprise.state, 808, 809, LadderKind::kMelee, f.types, f.weapons, f.map));
        const auto flankPlan = plan(surprise);
        REQUIRE(flankPlan.plan);
        CHECK(flankPlan.plan->flankWarning);
        CHECK_FALSE(flankPlan.plan->ladderNotice);
    }
    {
        const auto f = setup({909}, 11);  // SW 709 open grass (Flee 3) admits
        const auto planned = plan(f);
        REQUIRE(planned.result.ok);
        CHECK_FALSE(planned.plan->flankWarning);
    }
    {
        auto f = setup({709, 909}, 11);
        f.state.moveUnit(2, 101);  // 807 now empty: the strict probe reaches 808, rung 9 never runs
        const auto planned = plan(f);
        REQUIRE(planned.result.ok);
        CHECK_FALSE(planned.plan->flankWarning);
    }
    {
        auto f = setup({709, 909}, 11);
        f.state.units[0].supply = 0;  // rung 7 fails first: code 3, no flank result (4914be: code must be 0)
        CHECK(plan(f).result.refusal == AttackRefusal::kNoSupply);
    }
    {
        // 00475620: on a 10-row map, row 9 is off the original's playable map
        // (row <= H-2) though the port's map holds it. Both flanks are empty Flee-3 grass
        // that the terrain rule alone would admit; the on-map test refuses them.
        const auto f = setup({}, 10);
        const auto planned = plan(f);
        REQUIRE(planned.result.ok);
        CHECK(planned.plan->flankWarning);
        CHECK(f.state.unitsAt(709).empty());
        CHECK(retreatAdmits(f.state.units[0], f.types, f.map, f.tiles, f.terrFx, f.trans, 709));
        CHECK_FALSE(admitsOnOriginalMap(f.state, 0, 709, {f.types, f.weapons, f.map, f.tiles, f.terrFx, f.trans}));
    }
}

TEST_CASE("Flank probe: a friend-free approach that cannot afford the entry into the target is no strict path",
          "[stage15][melee]") {
    // 10-row map: both flanks of 808 (709, 909) are in row 9, off 00475620's map, so rung 9
    // warns whenever the strict probe fails. Class-1 Attack 3 at the target 809 (0045e900
    // prices the last step with 00415420's Attack term inside the MP budget). Through the
    // friend gun at 807: 806 -> 807 -> 808 costs 2. Friend-free: 806 -> 707 -> 708 -> 808
    // (or -> 709 / 909) costs 3. MP 5 leaves 3 >= 3 through the friend but 2 < 3 on every
    // friend-free route: reachable, not affordable -> the strict probe fails and rung 9
    // warns. MP 6 leaves 3 on the friend-free route: the strict probe succeeds, no warning.
    for (int mp : {5, 6}) {
        INFO("mp=" << mp);
        Ladder f = infantryVsInfantry(809);
        f.map = makeUniformMap(10, 10);
        f.terrFx = ladderTerrFx(/*infantryAttack=*/3);
        f.state.moveUnit(0, 806);
        f.state.units[0].mp = mp;
        BattleUnit friendGun = f.state.units[0];
        friendGun.hexId = 807; friendGun.unitTypeIdx = 1; friendGun.weaponIdx = 2;
        f.state.addUnit(friendGun);
        const auto planned = planAttack(f.state, 0, 809, f.types, f.weapons, f.map, f.tiles, f.terrFx, f.trans, {});
        REQUIRE(planned.result.ok);
        CHECK(planned.plan->fromHexId == 808);
        CHECK(planned.plan->flankWarning == (mp == 5));
    }
}

namespace {
// One unit (index 0) led by leader 0, for the hex-free attack number and readiness (#130). makeUnitTypes()
// rows: 0 = class 1, 3 = class 5. makeWeapons() rows: 0 = Range 0, 2 = Range 5. Health 99 leaves the
// leader's u7 / u8 as given (0044b8f0), so n = 4 stat + slot exactly.
BattleState inPlaceUnit(int unitTypeIdx, int weaponIdx, int formation, int stat7, int u7, int stat9, int u8) {
    BattleState st;
    LeaderState leader;
    leader.u7 = u7;
    leader.u8 = u8;
    st.leaders = {leader};
    BattleUnit u;
    u.unitTypeIdx = unitTypeIdx;
    u.weaponIdx = weaponIdx;
    u.formation = formation;
    u.stat7 = stat7;
    u.stat9 = stat9;
    u.leaderIdx = 0;
    st.addUnit(u);
    return st;
}
}  // namespace

TEST_CASE("00464e00 / 004650b0: the hex-free attack number and readiness, (4 stat + slot) * 0.2 * 0.02 "
          "(464e1e, 464e25; 4650ce, 4650d5)", "[stage37][charge-colour]") {
    const BattleState st = inPlaceUnit(0, 0, 1, /*stat7=*/70, /*u7=*/10, /*stat9=*/80, /*u8=*/20);
    CHECK(attackNumberInPlace(st, 0) == 340 * 0.2 * 0.02);
    CHECK(chargeReadinessInPlace(st, 0) == 290 * 0.2 * 0.02);
}

TEST_CASE("00464d50: attackNumberInPlace > margin + the worthiness base, strict, with no strength escape "
          "(464d8b, 464db5/464dbc, 464dd9)", "[stage37][charge-colour]") {
    const SpreadTable types = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    // n = 4 stat9 + u8. In double, n * 0.2 * 0.02 is exactly the threshold's double at n = 275, 300 and
    // 325 (strict: fails) but one ulp above 1.4 at n = 350 (passes). The original's x87 rounds each product
    // the same way: the CRT's FP init (4dee20, from the initializer pointer at file offset 0xfe230) calls
    // 4e2440, _controlfp(0x10000 _PC_53, 0x30000 _MCW_PC), so it runs at 53-bit precision.
    const auto clears = [&](int unitTypeIdx, int weaponIdx, int formation, int n, double margin) {
        const BattleState st = inPlaceUnit(unitTypeIdx, weaponIdx, formation, 0, 0, n / 4, n % 4 + 4);
        REQUIRE(4 * st.units[0].stat9 + n % 4 + 4 == n + 4);
        return attackNumberClears(st, 0, margin, types, weapons);
    };
    // n here is the sum less 4 (u8 = n % 4 + 4 keeps the leader slot above the clamp's 1).
    SECTION("base 1.2: class 1 with a Range 0 weapon, and class 5 in formation 1") {
        CHECK_FALSE(clears(0, 0, 1, 296, 0.0));  // 300: 1.2, not above
        CHECK(clears(0, 0, 1, 297, 0.0));
        CHECK_FALSE(clears(3, 0, 1, 296, 0.0));
        CHECK_FALSE(clears(0, 0, 1, 321, 0.2));  // 325: 1.3 against 1.4
        CHECK_FALSE(clears(0, 0, 1, 345, 0.2));  // 349
        CHECK(clears(0, 0, 1, 346, 0.2));        // 350: 1.4000000000000001 > 1.4
    }
    SECTION("base 1.1: weapon Range > 1, or class 5 in formation 0") {
        CHECK_FALSE(clears(0, 2, 1, 271, 0.0));  // 275: 1.1, not above
        CHECK(clears(0, 2, 1, 272, 0.0));
        CHECK_FALSE(clears(3, 0, 0, 271, 0.0));
        CHECK(clears(3, 0, 0, 272, 0.0));
        CHECK_FALSE(clears(3, 0, 0, 321, 0.2));  // 325: 1.3, not above 0.2 + 1.1
        CHECK(clears(3, 0, 0, 322, 0.2));
    }
}

TEST_CASE("00464ca0: the hex-free head of 00464a70, readiness gate then threshold < attack number "
          "(464ca3..464cf2, 464d0d..464d23, 464d2c..464d39)", "[stage37][charge-colour]") {
    const SpreadTable types = makeUnitTypes();
    CHECK(chargeThreshold(5, 0) == 1.2);
    CHECK(chargeThreshold(5, 1) == 1.4);
    CHECK(chargeThreshold(1, 0) == 1.4);
    const auto ready = [&](int unitTypeIdx, int formation, int c, int n) {
        const BattleState st = inPlaceUnit(unitTypeIdx, 0, formation, c / 4, c % 4 + 4, n / 4, n % 4 + 4);
        return chargeReadyInPlace(st, 0, types);
    };
    // Each sum is 4 more than its first argument's (the slot is kept off the clamp), so c 271 is 275 and
    // n 346 is 350.
    SECTION("threshold 1.4 (class 1): readiness 1.1 at c = 275 meets 1.4 - 0.3 (1.0999999999999999)") {
        CHECK(ready(0, 1, 271, 346));        // c 275, n 350
        CHECK_FALSE(ready(0, 1, 270, 346));  // c 274: 1.096, losing heart
        CHECK_FALSE(ready(0, 1, 271, 345));  // n 349: 1.396
    }
    SECTION("threshold 1.2 (class 5 in formation 0): readiness 0.9 at c = 225") {
        CHECK(ready(3, 0, 221, 297));        // c 225, n 301
        CHECK_FALSE(ready(3, 0, 220, 297));  // c 224
        CHECK_FALSE(ready(3, 0, 221, 296));  // n 300: 1.2, not above
    }
}

// #153: every refusal code on both ladders. Only 00491260's four stores to [0x4f4924] disarm
// (4912c9 night, 491416 / 49143d code 2, 491477 codes 5 and 7); 00490430 never writes it.
TEST_CASE("#153: refusalDisarmsCharge, every code on both ladders", "[charge-153]") {
    using R = AttackRefusal;
    const R all[] = {R::kNone,     R::kNoPath,        R::kNotWorthy,  R::kNoSupply,   R::kChargeRefused,
                     R::kChargeNoSupply, R::kChargeLosingHeart, R::kLimbered, R::kOutOfReach,
                     R::kLineOfFire, R::kNight,       R::kNoSafeFallback};
    for (const R code : all) {
        CAPTURE(int(code));
        const bool melee = code == R::kNight || code == R::kNotWorthy || code == R::kChargeRefused ||
                           code == R::kChargeLosingHeart;
        CHECK(refusalDisarmsCharge(LadderKind::kMelee, code) == melee);
        CHECK_FALSE(refusalDisarmsCharge(LadderKind::kRanged, code));
    }
}
