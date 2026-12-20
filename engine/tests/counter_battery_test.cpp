// The counter-battery question 0x6b and 0048e740's duel block (#11; combat.md "Counter-battery question
// and duel").
#include <catch2/catch_test_macros.hpp>

#include <utility>
#include <vector>

#include "battle/battle_model.h"
#include "combat_test_util.h"
#include "rules/attack_steps.h"
#include "rules/attack_test_seam.h"
#include "rules/battle_state.h"
#include "rules/combat.h"
#include "rules/los.h"
#include "rules/movement.h"
#include "rules/rng.h"
#include "rules/rule_tables.h"
#include "rules_test_util.h"

using namespace cwg2;
using namespace cwg2::rules_test;

namespace {

constexpr int kAttackerHex = 200;  // (2, 0)
constexpr int kGunHex = 203;       // (2, 3): distance 3, inside Range 5

// makeWeapons() plus 508 (Range 2), 510 (Range 5, distance Power 1, so a small gun stays under 00475250's
// 0x26ac cap) and 511 (Range 5, Indirect? 1); makeUnitTypes() plus class 10 / 11.
struct DuelFixture : CombatFixture {
    DuelFixture() {
        weapons.rows.push_back({"508", "2", "200", "200", "0", "8", "1", "30", "24", "18", "", "", ""});
        weapons.rows.push_back({"510", "5", "1", "1", "0", "8", "1", "1", "1", "1", "1", "1", "1"});
        weapons.rows.push_back({"511", "5", "200", "200", "1", "8", "1", "30", "24", "18", "12", "6", "3"});
        unitTypes.rows.push_back({"9010", "5", "10", "1"});
        unitTypes.rows.push_back({"9011", "5", "11", "1"});
    }
    RuleTables tables() const { return {unitTypes, weapons, map, tileInfo, terrFx, transFx}; }
};

// A 1000-man gun at kAttackerHex against a 3000-man gun at kGunHex, both healthy and supplied, the
// defender in formation 1 and the attacker spotted: every 0x6b gate passes.
BattleModel duelModel(const DuelFixture& fx, std::vector<CombatUnitSpec> extra = {}) {
    std::vector<CombatUnitSpec> specs = {{1000, 0, kAttackerHex, 9001, 505, 1000}, {2000, 1, kGunHex, 9001, 505, 3000}};
    specs.insert(specs.end(), extra.begin(), extra.end());
    BattleModel model = healthyCombatModel(fx, specs);
    for (auto& u : model.state.units) standInLine(u);
    model.state.units[0].spotted = true;
    passWorthiness(model.state.units[0]);
    return model;
}

int weaponIdxOf(const DuelFixture& fx, const char* id) {
    for (size_t i = 0; i < fx.weapons.rows.size(); ++i)
        if (fx.weapons.rows[i][0] == id) return int(i);
    return -1;
}

int unitTypeIdxOf(const DuelFixture& fx, const char* id) {
    for (size_t i = 0; i < fx.unitTypes.rows.size(); ++i)
        if (fx.unitTypes.rows[i][0] == id) return int(i);
    return -1;
}

int candidate(const DuelFixture& fx, const BattleState& st, int aimedHex = kGunHex) {
    return counterBatteryCandidate(st, 0, aimedHex, kGunHex, fx.unitTypes, fx.weapons);
}

AttackResult attack(const DuelFixture& fx, BattleState& st, AttackOptions opts, Rng& rng) {
    return resolveAttack(st, 0, kGunHex, {fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx},
                         rng, nullptr, opts);
}

AttackResult attack(const DuelFixture& fx, BattleState& st, bool counterBattery, bool withdraw = false) {
    AttackOptions opts;
    opts.counterBattery = counterBattery;
    opts.withdrawArtillery = withdraw;
    FixedRng rng(32767);  // no leader is ever hit
    return attack(fx, st, opts, rng);
}

}  // namespace

TEST_CASE("0x6b is asked of the higher-Range gun when every gate at 490d54..490e24 passes", "[duel11]") {
    DuelFixture fx;
    BattleModel model = duelModel(fx);
    BattleState& st = model.state;
    auto& gun = st.units[1];
    REQUIRE(candidate(fx, st) == 1);

    SECTION("attacker on the same side: no question (490c00)") {
        gun.side = 0;
        CHECK(candidate(fx, st) == -1);
    }
    SECTION("no Range > 1 unit in the hex (004911e0)") {
        gun.weaponIdx = weaponIdxOf(fx, "501");
        CHECK(candidate(fx, st) == -1);
    }
    SECTION("a short-range attacker never reaches 00490430") {
        st.units[0].weaponIdx = weaponIdxOf(fx, "502");
        CHECK(candidate(fx, st) == -1);
    }
    SECTION("formation 0 needs class 11 or 12 (490de2..490e09)") {
        gun.formation = 0;
        CHECK(candidate(fx, st) == -1);
        gun.unitTypeIdx = unitTypeIdxOf(fx, "9011");
        CHECK(candidate(fx, st) == 1);
    }
    SECTION("the attacker must be within the gun's Range (490e0b)") {
        gun.weaponIdx = weaponIdxOf(fx, "508");  // Range 2 < distance 3
        CHECK(candidate(fx, st) == -1);
    }
    SECTION("the range test reads the aimed hex, before scatter (49055e)") {
        REQUIRE(hexDistance(kAttackerHex, 505) > 5);
        CHECK(candidate(fx, st, /*aimedHex=*/505) == -1);
        REQUIRE(hexDistance(kAttackerHex, 201) <= 5);
        CHECK(candidate(fx, st, /*aimedHex=*/201) == 1);
    }
    SECTION("an unspotted attacker is not asked about (490e1a)") {
        st.units[0].spotted = false;
        CHECK(candidate(fx, st) == -1);
    }
    SECTION("a gun with no supply cannot counterfire (490e24)") {
        gun.supply = 0;
        CHECK(candidate(fx, st) == -1);
    }
}

TEST_CASE("0x6b follows a class 9/10 hex that 0x6a skipped, and picks the second occupant only when its Range "
          "is higher (490cd8, 490d54..490dd0)", "[duel11]") {
    DuelFixture fx;
    SECTION("class 10 beside the gun: no 0x6a, still 0x6b") {
        BattleModel model = duelModel(fx, {{2001, 1, kGunHex, 9010, 501, 500}});
        CHECK_FALSE(canWithdrawArtillery(model.state, 0, kGunHex, fx.unitTypes, fx.weapons));
        CHECK(candidate(fx, model.state) == 1);
    }
    SECTION("two guns: the higher Range answers, a tie keeps the first") {
        BattleModel model = duelModel(fx, {{2001, 1, kGunHex, 9001, 508, 500}});
        auto& st = model.state;
        REQUIRE(st.unitsAt(kGunHex) == std::vector<int>{1, 2});
        st.units[1].weaponIdx = weaponIdxOf(fx, "508");  // Range 2 first
        st.units[2].weaponIdx = weaponIdxOf(fx, "505");  // Range 5 second
        CHECK(candidate(fx, st) == 2);
        st.units[2].supply = 0;  // the chosen gun's gates decide, not the other's
        CHECK(candidate(fx, st) == -1);
        st.units[1].weaponIdx = weaponIdxOf(fx, "505");
        st.units[2].supply = 8;
        CHECK(candidate(fx, st) == 1);
    }
}

TEST_CASE("The computer counterfires while rand()*100 >> 15 is at most 90 (477711..477733)", "[duel11]") {
    FixedRng yes(29818);
    FixedRng no(29819);
    CHECK(aiCounterBattery(yes));
    CHECK_FALSE(aiCounterBattery(no));
}

TEST_CASE("The duel hits the attacker only after a Yes, costs the gun one supply and is suppressed by "
          "withdrawal (48edb1..48edf0, 48f110)", "[duel11]") {
    DuelFixture fx;
    for (const bool counterBattery : {false, true}) {
        BattleModel model = duelModel(fx);
        const AttackResult r = attack(fx, model.state, counterBattery);
        REQUIRE(r.ok);
        CHECK(r.counterBatteryFired() == counterBattery);
        CHECK((r.attackerCasualties > 0) == counterBattery);
        CHECK(model.state.units[1].supply == (counterBattery ? 7 : 8));
    }
    SECTION("an attacker the duel wipes out is destroyed") {
        BattleModel model = duelModel(fx);
        model.state.units[0].men = 1;
        const AttackResult r = attack(fx, model.state, /*counterBattery=*/true);
        REQUIRE(r.ok);
        REQUIRE(model.state.units[0].men == 0);
        CHECK(r.attackerOutcomeKind == CombatOutcomeKind::kSurrenderDestroy);
    }
    SECTION("withdrawal: no duel") {
        BattleModel model = duelModel(fx);
        const AttackResult r = attack(fx, model.state, /*counterBattery=*/true, /*withdraw=*/true);
        REQUIRE(r.ok);
        CHECK_FALSE(r.counterBatteryFired());
        CHECK(r.attackerCasualties == 0);
    }
    SECTION("a flag the order-time gates would not have set is dropped") {
        BattleModel model = duelModel(fx);
        model.state.units[0].spotted = false;
        const AttackResult r = attack(fx, model.state, /*counterBattery=*/true);
        REQUIRE(r.ok);
        CHECK_FALSE(r.counterBatteryFired());
        CHECK(r.attackerCasualties == 0);
    }
    SECTION("short range has no block (0048dee0)") {
        BattleModel model = duelModel(fx);
        model.state.units[0].weaponIdx = weaponIdxOf(fx, "502");
        model.state.units[0].hexId = kGunHex - 1;
        model.state.rebuildUnitIndex();
        AttackOptions opts;
        opts.counterBattery = true;
        FixedRng rng(32767);
        const AttackResult r = attack(fx, model.state, opts, rng);
        REQUIRE(r.ok);
        REQUIRE(r.dispatch == CombatDispatch::kShortNoReturn);
        CHECK(r.attackerCasualties == 0);
    }
}

TEST_CASE("A second gun still shoots at an attacker the first destroyed: nothing tests its men (48efcc..48f0ac)",
          "[duel11]") {
    DuelFixture fx;
    const auto wear = [&](BattleModel model) {
        model.state.units[0].men = 1;
        const AttackResult r = attack(fx, model.state, /*counterBattery=*/true);
        REQUIRE(r.ok);
        const BattleUnit& a = model.state.units[0];
        CHECK(a.men == 0);
        return std::pair{a.stat7, a.stat8};
    };
    const auto [oneStat7, oneStat8] = wear(duelModel(fx));
    const auto [twoStat7, twoStat8] = wear(duelModel(fx, {{2001, 1, kGunHex, 9001, 505, 3000}}));
    CHECK(twoStat8 < oneStat8);  // the second shot's hot-lead (004674e0 / 00467640)
    CHECK(twoStat7 < oneStat7);
}

TEST_CASE("A second gun rolls the destroyed attacker's leader too (462b46..462b63: no casualty gate)",
          "[duel11]") {
    DuelFixture fx;
    const auto duelDraws = [&](BattleModel model) {
        model.state.units[0].men = 1;
        model.state.leaders.push_back(LeaderState{});
        model.state.units[0].leaderIdx = 0;
        BattleModel quiet = model;
        ScriptedRng quietRng({32767});
        AttackOptions opts;
        REQUIRE(attack(fx, quiet.state, opts, quietRng).ok);
        opts.counterBattery = true;
        ScriptedRng rng({32767});  // every leader roll misses: one draw per shot
        REQUIRE(attack(fx, model.state, opts, rng).ok);
        CHECK(model.state.units[0].men == 0);
        return rng.calls.size() - quietRng.calls.size();
    };
    const size_t one = duelDraws(duelModel(fx));
    CHECK(duelDraws(duelModel(fx, {{2001, 1, kGunHex, 9001, 505, 3000}})) == 2 * one);
}

TEST_CASE("Every Range > 1 slot fires once the gun answered, whatever its formation or supply, and draws "
          "one 004654d0 roll; a Range-1 slot does not (48edbe, 48ee24)", "[duel11]") {
    DuelFixture fx;
    const auto draws = [&](BattleModel& model, bool counterBattery) {
        AttackOptions opts;
        opts.counterBattery = counterBattery;
        ScriptedRng rng({32767});
        const AttackResult r = attack(fx, model.state, opts, rng);
        REQUIRE(r.ok);
        return rng.calls.size();
    };
    SECTION("a second gun in formation 0 with no supply") {
        BattleModel model = duelModel(fx, {{2001, 1, kGunHex, 9001, 505, 500}});
        auto& second = model.state.units[2];
        second.formation = 0;
        second.supply = 0;
        BattleModel quiet = model;
        const size_t base = draws(quiet, false);
        CHECK(draws(model, true) == base + 2);
        CHECK(model.state.units[1].supply == 7);
        CHECK(second.supply == 0);
    }
    SECTION("the attacker's leader is rolled for (00462a60 arg 4 = 99999)") {
        BattleModel plain = duelModel(fx);
        BattleModel quietPlain = plain;
        const size_t shot = draws(plain, true) - draws(quietPlain, false);
        BattleModel led = duelModel(fx);
        led.state.leaders.push_back(LeaderState{});
        led.state.units[0].leaderIdx = 0;
        BattleModel quietLed = led;
        CHECK(draws(led, true) - draws(quietLed, false) == shot + 1);
    }
    SECTION("an infantry slot beside the gun") {
        BattleModel model = duelModel(fx, {{2001, 1, kGunHex, 9001, 501, 500}});
        BattleModel quiet = model;
        const size_t base = draws(quiet, false);
        CHECK(draws(model, true) == base + 1);
        CHECK(model.state.units[1].supply == 7);
        CHECK(model.state.units[2].supply == 8);
    }
}

TEST_CASE("The result lists each gun that fired, in slot order, for its own counter-fire clip (48ee06, #459)",
          "[duel11]") {
    DuelFixture fx;
    const auto guns = [](const AttackResult& r) {
        std::vector<int> idx;
        for (const auto& shot : r.counterBatteryShots) idx.push_back(shot.gunIdx);
        return idx;
    };
    SECTION("a gun stacked with infantry: the gun, not the primary defender") {
        // 9007 is Stack 2: 495f9d..495fc0 sort it into slot 1 behind the infantry.
        BattleModel model = duelModel(fx, {{2001, 1, kGunHex, 9001, 501, 500}});
        model.state.units[1].unitTypeIdx = unitTypeIdxOf(fx, "9007");
        REQUIRE(candidate(fx, model.state) == 1);
        const AttackResult r = attack(fx, model.state, /*counterBattery=*/true);
        REQUIRE(r.ok);
        CHECK(guns(r) == std::vector<int>{1});
        CHECK(r.defenderIdx == 2);  // Stack-2 (495f9d..495fc0) leaves the gun in slot 1
    }
    SECTION("two guns, both in slot order") {
        BattleModel model = duelModel(fx, {{2001, 1, kGunHex, 9001, 505, 500}});
        const AttackResult r = attack(fx, model.state, /*counterBattery=*/true);
        REQUIRE(r.ok);
        CHECK(guns(r).size() == 2);
        CHECK(guns(r).front() == r.defenderIdx);
    }
    SECTION("a gun whose shot replaces the attacker's leader carries the leaderkilled fact (48f0c3)") {
        // 00462b80's two draws: the wound roll (0..99) hits at 0 and misses at 99; the damage (0..129) kills.
        struct LeaderRng final : Rng {
            bool hit;
            explicit LeaderRng(bool h) : hit(h) {}
            int roll(int lo, int hi) override { return hi == 129 ? 129 : hi == 99 ? (hit ? 0 : 99) : lo; }
        };
        for (const bool hit : {true, false}) {
            CAPTURE(hit);
            BattleModel model = duelModel(fx);
            BattleState& st = model.state;
            st.scenarioLevel = 2;
            st.orgs.resize(1);
            st.orgs[0].side = 0;
            st.orgs[0].level = 2;
            st.orgs[0].commanderIdx = st.orgs[0].u18LeaderIdx = 0;
            st.orgs[0].poolIdx[0] = 1;
            st.units[0].orgIdx = 0;
            st.units[0].leaderIdx = 0;
            st.leaders.resize(2);
            st.leaders[0].id = 701;
            st.leaders[1].id = 702;
            st.leaders[0].side = st.leaders[1].side = 0;
            st.leaders[0].u8 = 25;
            st.leaders[1].u8 = 99;
            AttackOptions opts;
            opts.counterBattery = true;
            LeaderRng rng(hit);
            const AttackResult r = attack(fx, st, opts, rng);
            REQUIRE(r.ok);
            REQUIRE(r.counterBatteryShots.size() == 1);
            CHECK(r.counterBatteryShots[0].attackerLeaderKilled == hit);
            CHECK(r.attackerLeaderReplaced == hit);
        }
    }
    SECTION("no answer, no guns") {
        BattleModel model = duelModel(fx);
        CHECK(guns(attack(fx, model.state, /*counterBattery=*/false)).empty());
    }
}

TEST_CASE("#48: a counterfiring gun's leaderkilled clip keys on the hit, not the replacement (48f078 -> 48f084)",
          "[leader48]") {
    DuelFixture fx;
    // 00462b80's draws: the wound roll (0..99) hits at 0; the damage (0..129) is 0, a graze that leaves
    // the leader above 60 (no band, no replacement).
    struct GrazeRng final : Rng {
        int roll(int lo, int hi) override { return hi == 99 ? 0 : lo; }
    };
    BattleModel model = duelModel(fx);
    BattleState& st = model.state;
    st.leaders.resize(1);
    st.leaders[0].id = 701;
    st.leaders[0].side = 0;
    st.leaders[0].health = 90;
    st.units[0].leaderIdx = 0;
    AttackOptions opts;
    opts.counterBattery = true;
    GrazeRng rng;
    const AttackResult r = attack(fx, st, opts, rng);
    REQUIRE(r.ok);
    REQUIRE(r.counterBatteryShots.size() == 1);
    REQUIRE(st.leaders[0].health == 90);
    CHECK_FALSE(r.attackerLeaderReplaced);
    CHECK(r.attackerLeaderHit);
    CHECK(r.counterBatteryShots[0].attackerLeaderKilled);
}

TEST_CASE("004654d0's x0.1 needs the gun in formation 0 (465699): a deployed class-11 gun counterfires harder "
          "than the same gun limbered", "[duel11]") {
    DuelFixture fx;
    const auto casualties = [&](int formation) {
        BattleModel model = duelModel(fx);
        auto& gun = model.state.units[1];
        gun.unitTypeIdx = unitTypeIdxOf(fx, "9011");  // asked in either formation
        gun.weaponIdx = weaponIdxOf(fx, "510");
        gun.men = 300;  // survives the forward shot; its deployed fire stays under the cap
        gun.formation = formation;
        const AttackResult r = attack(fx, model.state, /*counterBattery=*/true);
        REQUIRE(r.ok);
        REQUIRE(r.counterBatteryFired());
        return r.attackerCasualties;
    };
    const int limbered = casualties(0);
    const int deployed = casualties(1);
    CHECK(limbered > 0);
    CHECK(deployed > 3 * limbered);
}

TEST_CASE("The duel's amount: DO[0]'s outcome scale and x0.5, the lone-artillery x1.5 and the indirect LOS "
          "term (48ee31..48efc8)", "[duel11]") {
    DuelFixture fx;
    // A run without the duel leaves the attacker as the block finds it: the forward shot and the terrain pair
    // come first, and the attacker's own check changes neither men nor stat7 / stat8.
    // `gunSlot` is the firing defender's slot; the x0.5 reads DO[0], the attacker slot's index (48eecb).
    const auto check = [&](BattleModel& model, double expectedMultiplier, size_t gunSlot = 0) {
        AttackTestSeam seam;
        seam.noLeaderHit = true;
        seam.defenderFirePower = {400};
        AttackOptions opts;
        opts.testSeam = &seam;
        BattleState before = model.state;
        FixedRng quiet(20);
        const AttackResult q = attack(fx, before, opts, quiet);
        REQUIRE(q.ok);
        REQUIRE(q.attackerCasualties == 0);
        opts.counterBattery = true;
        FixedRng rng(20);
        const AttackResult r = attack(fx, model.state, opts, rng);
        REQUIRE(r.ok);
        REQUIRE(r.counterBatteryFired());
        const int outcome = r.defenderPreFireOutcome[gunSlot];
        const double half = r.defenderPreFireOutcome[0] != 0 ? 0.5 : 1.0;
        const int amount = roundHalfAway(scaleBySlotOutcome(400, outcome) * half * expectedMultiplier);
        const BattleUnit& victim = before.units[0];
        const double severity = attackSeverity(before, 0, 1 + int(gunSlot), amount, fx.unitTypes, fx.weapons,
                                               fx.terrFx, fx.transFx, fx.tileInfo, fx.map,
                                               {.victimSlotOutcome = victim.outcomeCode});
        CHECK(r.attackerCasualties == roundHalfAway(effectiveStrength(victim) * severity));
        return outcome;
    };
    SECTION("a standing gun: x1.5 only") {
        BattleModel model = duelModel(fx);
        CHECK(check(model, 1.5) == 0);
    }
    SECTION("the x0.5 reads DO[j], not the firing gun's DO[i]: a breaking second gun beside standing infantry") {
        BattleModel model = duelModel(fx, {{2001, 1, kGunHex, 9001, 505, 3000}});
        auto& st = model.state;
        st.units[1].weaponIdx = weaponIdxOf(fx, "501");  // D0: Range 1, stands, never fires
        st.units[2].stat8 = 1;                           // D1: the gun, predicted to break
        REQUIRE(st.unitsAt(kGunHex) == std::vector<int>{1, 2});
        CHECK(check(model, 1.5, /*gunSlot=*/1) != 0);
    }
    SECTION("a gun predicted to break: its outcome scale and x0.5") {
        BattleModel model = duelModel(fx);
        model.state.units[1].stat8 = 1;
        CHECK(check(model, 1.5) != 0);
    }
    SECTION("an indirect gun without line of sight to the attacker's hex: x0.7") {
        for (int hex : {201, 202}) hexRef(fx.map, hex).elevGrid = 20;
        BattleModel model = duelModel(fx);
        model.state.units[1].weaponIdx = weaponIdxOf(fx, "511");
        REQUIRE_FALSE(losUnitToHex(model.state, 1, kAttackerHex, fx.map, fx.transFx));
        CHECK(check(model, 1.5 * 0.7) == 0);
    }
}

