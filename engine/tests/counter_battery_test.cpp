// The counter-battery question 0x6b and 0048e740's duel block (#11; combat.md "Counter-battery question
// and duel").
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <utility>
#include <vector>

#include "battle/battle_model.h"
#include "combat_invariants.h"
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
            CHECK(r.leadersReplaced == int(hit));
            CHECK(r.attackerLeadersKilled == int(hit));
        }
    }
    SECTION("no answer, no guns") {
        BattleModel model = duelModel(fx);
        CHECK(guns(attack(fx, model.state, /*counterBattery=*/false)).empty());
    }
}

TEST_CASE("#472: both leaders in a stack die in one volley", "[leaders472]") {
    DuelFixture fx;
    BattleModel model = duelModel(fx, {{2001, 1, kGunHex, 9001, 505, 500}});
    BattleState& st = model.state;
    const int acting = GENERATE(0, 1);
    st.currentSide = acting;
    st.units[0].side = acting;
    st.units[1].side = st.units[2].side = 1 - acting;
    st.scenarioLevel = 2;
    st.losses.leadersKilled = {3, 4};  // earlier attacks do not enter this report
    st.orgs.resize(2);
    st.leaders.resize(2);
    for (int i : {0, 1}) {
        auto& org = st.orgs[size_t(i)];
        org.side = 1 - acting;
        org.level = 2;
        org.commanderIdx = org.u18LeaderIdx = i;
        st.units[size_t(i + 1)].orgIdx = st.units[size_t(i + 1)].leaderIdx = i;
        st.leaders[size_t(i)].id = 701 + i;
        st.leaders[size_t(i)].side = 1 - acting;
        st.leaders[size_t(i)].health = 90;
    }
    struct FatalWounds : Rng {
        int roll(int lo, int hi) override { return hi == 129 ? hi : lo; }
    } rng;
    const AttackResult r = attack(fx, st, AttackOptions{}, rng);
    REQUIRE(r.ok);
    REQUIRE(r.leadersReplaced == 2);
    CHECK(r.attackerLeadersKilled == 0);
    CHECK(r.defenderLeadersKilled == 2);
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
    CHECK(r.leadersReplaced == 0);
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


// ---- A1: the attacker's stack mate as the second attacker slot (#11 ruling B; combat.md "A1 and
// [0x4f9ee4] persistence" item 6). Unit 2 is a 1000-man Range 0 infantry regiment on the battery's hex.

namespace {

constexpr int kMateIdx = 2;

BattleModel stackedDuelModel(const DuelFixture& fx, std::vector<CombatUnitSpec> extra = {}) {
    std::vector<CombatUnitSpec> specs = {{1001, 0, kAttackerHex, 9001, 501, 1000}};
    specs.insert(specs.end(), extra.begin(), extra.end());
    BattleModel model = duelModel(fx, specs);
    REQUIRE(model.state.unitsAt(kAttackerHex) == std::vector<int>{0, kMateIdx});
    return model;
}

// The gun broken by the forward shot's prediction: no Range > 1 defender stands, so neither attacker slot is
// checked (48f251) and each resolves from its seed.
void gunWillNotStand(BattleState& st) { st.units[1].stat8 = 1; }

}  // namespace

TEST_CASE("A1 exists only on this attack's own Yes from a two-unit hex (49601e..4960b8; DEVIATION #470)", "[a1]") {
    DuelFixture fx;
    SECTION("a Yes from a two-unit hex seeds the stack mate") {
        BattleModel model = stackedDuelModel(fx);
        const AttackResult r = attack(fx, model.state, /*counterBattery=*/true);
        REQUIRE(r.ok);
        CHECK(r.secondAttackerIdx == kMateIdx);
        CHECK(model.state.units[kMateIdx].men < 1000);
    }
    SECTION("no Yes, a withdrawal, or a lone battery: no A1") {
        for (const auto [counterBattery, withdraw] : {std::pair{false, false}, std::pair{true, true}}) {
            BattleModel model = stackedDuelModel(fx);
            model.state.units[kMateIdx].stat9 = 1;  // CR 1's refresh would rewrite it
            const AttackResult r = attack(fx, model.state, counterBattery, withdraw);
            REQUIRE(r.ok);
            CHECK(r.secondAttackerIdx == -1);
            CHECK(model.state.units[kMateIdx].men == 1000);
            CHECK(model.state.units[kMateIdx].stat9 == 1);
        }
        BattleModel lone = duelModel(fx);
        CHECK(attack(fx, lone.state, /*counterBattery=*/true).secondAttackerIdx == -1);
    }
    SECTION("a short attack from a two-unit hex never seeds A1, whatever the answer") {
        BattleModel model = stackedDuelModel(fx);
        auto& st = model.state;
        st.units[0].weaponIdx = weaponIdxOf(fx, "502");
        st.units[0].hexId = st.units[kMateIdx].hexId = kGunHex - 1;
        st.rebuildUnitIndex();
        st.units[kMateIdx].stat9 = 1;
        AttackOptions opts;
        opts.counterBattery = true;
        FixedRng rng(32767);
        const AttackResult r = attack(fx, st, opts, rng);
        REQUIRE(r.ok);
        REQUIRE(r.dispatch == CombatDispatch::kShortNoReturn);
        CHECK(r.secondAttackerIdx == -1);
        CHECK(st.units[kMateIdx].stat9 == 1);
    }
    SECTION("CR 1 refreshes A1's stat9 at setup (49620f / 496224)") {
        BattleModel model = stackedDuelModel(fx);
        gunWillNotStand(model.state);  // no check, so no CR 0x1c at 48f28c either
        model.state.units[kMateIdx].stat9 = 1;
        REQUIRE(attack(fx, model.state, /*counterBattery=*/true).ok);
        CHECK(model.state.units[kMateIdx].stat9 != 1);
    }
}

TEST_CASE("The duel hits both slots: A0 x1.25 and A1 x0.25 of A0's rounded amount; A1's x0.5 reads DO[1] "
          "(48eecb, 48eeeb..48ef36, 48efde)", "[a1]") {
    DuelFixture fx;
    const auto check = [&](BattleModel& model, bool mateHalved) {
        AttackTestSeam seam;
        seam.noLeaderHit = true;
        seam.defenderFirePower = {400};
        AttackOptions opts;
        opts.testSeam = &seam;
        BattleState before = model.state;
        FixedRng quiet(20);
        REQUIRE(attack(fx, before, opts, quiet).ok);
        refreshUnitMorale(before, kMateIdx, fx.tables());  // CR 1 setup refreshes A1 only on the Yes
        opts.counterBattery = true;
        FixedRng rng(20);
        const AttackResult r = attack(fx, model.state, opts, rng);
        REQUIRE(r.ok);
        REQUIRE(r.secondAttackerIdx == kMateIdx);
        REQUIRE(r.defenderPreFireOutcome[0] == 0);
        const int a0Amount = roundHalfAway(400 * 1.25);
        const int a1Amount = roundHalfAway(a0Amount * (mateHalved ? 0.5 : 1.0) * 0.25);
        const auto lost = [&](int victimIdx, int amount) {
            const BattleUnit& victim = before.units[size_t(victimIdx)];
            const double severity = attackSeverity(before, victimIdx, 1, amount, fx.unitTypes, fx.weapons, fx.terrFx,
                                                   fx.transFx, fx.tileInfo, fx.map,
                                                   {.victimSlotOutcome = victim.outcomeCode});
            return roundHalfAway(effectiveStrength(victim) * severity);
        };
        const int a0Lost = lost(0, a0Amount);
        const int a1Lost = lost(kMateIdx, a1Amount);
        CHECK(model.state.units[0].men == before.units[0].men - a0Lost);
        CHECK(model.state.units[kMateIdx].men == before.units[kMateIdx].men - a1Lost);
        CHECK(r.attackerCasualties == a0Lost + a1Lost);
        CHECK(a1Lost > 0);
    };
    SECTION("against a lone gun DO[1] is not this attack's: no halving") {
        BattleModel model = stackedDuelModel(fx);
        check(model, /*mateHalved=*/false);
    }
    SECTION("a seeded mate's losses use its own slot outcome, not A0's (48efee)") {
        BattleModel model = stackedDuelModel(fx);
        model.state.units[kMateIdx].outcomeCode = 1;
        check(model, /*mateHalved=*/false);
    }
    SECTION("with two defenders DO[1] is the second defender's prediction") {
        BattleModel model = stackedDuelModel(fx, {{2001, 1, kGunHex, 9001, 501, 3000}});
        model.state.units[3].stat8 = 1;  // D1, Range 0: predicted to break, never fires
        REQUIRE(model.state.unitsAt(kGunHex) == std::vector<int>{1, 3});
        check(model, /*mateHalved=*/true);
    }
}

TEST_CASE("A1 is checked after A0 against the same gun, each after CR 0x1c (48f25b..48f330)", "[a1]") {
    DuelFixture fx;
    // Count the draws: a check with both slots draws more than one with A0 alone, and A1's rout store lands.
    BattleModel model = stackedDuelModel(fx);
    auto& mate = model.state.units[kMateIdx];
    mate.stat7 = mate.stat8 = 2;  // its check routs it
    mate.stat10 = mate.stat11 = 0;
    AttackOptions opts;
    opts.counterBattery = true;
    FixedRng rng(32767);
    const AttackResult r = attack(fx, model.state, opts, rng);
    REQUIRE(r.ok);
    REQUIRE(r.secondAttackerIdx == kMateIdx);
    // Seeded 0, the mate breaks only through its own check. The outnumbered battery withdraws first.
    REQUIRE(r.attackerBreaks.size() == 2);
    CHECK(r.attackerBreaks[0].unitIdx == 0);
    CHECK(r.attackerBreaks[0].kind == r.attackerOutcomeKind);
    CHECK(r.attackerBreaks[1].unitIdx == kMateIdx);
    CHECK(r.attackerBreaks[1].kind == CombatOutcomeKind::kRout);
    CHECK(model.state.units[kMateIdx].outcomeCode == 2);
    CHECK(model.state.units[kMateIdx].formation == 0);  // 48f450
}

TEST_CASE("A0's rout check lands before A1's, so its side history can tip A1 (48f25b)", "[a1]") {
    DuelFixture fx;
    // Both slots weak and far outnumbered, so routCheck's 4:1 ratio passes for each and its score decides (> 89
    // stands). A0 has no leader and routs. A1's leader (u8 80) leaves A1's score at 57 + stat9 under the duel's
    // org damage, and its history sets stat9 at the check: 32 (routs) or 33 (stands). A0's rout check charges the
    // side -3 history (00467c80) before A1's CR 0x1c, which is the difference.
    const auto run = [&](int mateHistory) {
        BattleModel model = stackedDuelModel(fx);
        auto& st = model.state;
        LeaderState leader;
        leader.u6 = leader.u7 = 60;
        leader.u8 = 80;
        st.leaders.push_back(leader);
        auto& a0 = st.units[0];
        auto& mate = st.units[kMateIdx];
        mate.leaderIdx = int(st.leaders.size()) - 1;
        a0.stat7 = a0.stat8 = 2;
        a0.stat10 = a0.stat11 = 0;
        mate.stat7 = mate.stat8 = 17;
        mate.stat10 = mate.stat11 = 50;
        mate.historyStat = mateHistory;
        const AttackResult r = attack(fx, st, /*counterBattery=*/true);
        REQUIRE(r.ok);
        REQUIRE(r.secondAttackerIdx == kMateIdx);
        REQUIRE(st.units[0].stat7 == 1);  // A0's rout store (48f2a7)
        return st.units[kMateIdx];
    };
    SECTION("at 15, A0's -3 brings A1's stat9 to 32: its rout check routs it and stores stat7 1") {
        const BattleUnit mate = run(15);
        CHECK(mate.stat7 == 1);
        CHECK(mate.outcomeCode == 2);
    }
    SECTION("at 16 A1 holds its rout check even after A0's -3; 00463f20 then routs it without the store") {
        const BattleUnit mate = run(16);
        CHECK(mate.stat7 == 4);
        CHECK(mate.outcomeCode == 2);
    }
}

TEST_CASE("A1's 00498990(1): occupancy 2 refuses the own hex while A0 is still there (4dcaa5, 498a5c..498a7b)",
          "[a1]") {
    DuelFixture fx;
    const auto run = [&](int a0Seed, int a1Seed) {
        BattleModel model = stackedDuelModel(fx);
        auto& st = model.state;
        gunWillNotStand(st);
        st.units[0].outcomeCode = a0Seed;
        st.units[kMateIdx].outcomeCode = a1Seed;
        st.units[kMateIdx].supply = 5;
        const AttackResult r = attack(fx, st, /*counterBattery=*/true);
        REQUIRE(r.ok);
        REQUIRE(r.secondAttackerIdx == kMateIdx);
        return std::pair{r, st};
    };
    SECTION("the battery holds and the mate only retreats: it is forced to rout and hands over all its supply") {
        const auto [r, st] = run(0, 1);
        REQUIRE(r.attackerBreaks.size() == 1);
        CHECK(r.attackerBreaks[0].unitIdx == kMateIdx);
        CHECK(r.attackerBreaks[0].kind == CombatOutcomeKind::kRout);
        CHECK(st.units[kMateIdx].outcomeCode == 2);
        CHECK(st.units[kMateIdx].hexId != kAttackerHex);
        CHECK(st.units[kMateIdx].supply == 0);
        CHECK(r.supplyCaptured[1] > 0);  // 497dad: the flight's in-attack arm
        CHECK(st.units[0].hexId == kAttackerHex);
        // 00462190 weighs the routed mate in both deltas (46231d..46238c, 4625f9..462668).
        const BattleUnit& battery = st.units[0];
        const BattleUnit& mate = st.units[kMateIdx];
        const BattleUnit& gun = st.units[1];
        REQUIRE((mate.men > 0 && gun.men > 0));
        const auto ratio = [](const BattleUnit& u, int menBefore) {
            return CasualtyRatioInput{u.origMen, u.men, menBefore - u.men};
        };
        const MoraleDelta expected =
            comboMoraleAndVp({{battery.men, CombatOutcomeKind::kNone}, {mate.men, CombatOutcomeKind::kRout}},
                             {{gun.men, r.defenderOutcomeKind}}, {ratio(battery, 1000), ratio(mate, 1000)},
                             {ratio(gun, 3000)});
        CHECK(r.defenderMoraleChange == expected.defenderDelta);
        CHECK(r.attackerMoraleChange == expected.attackerPoolDelta);
    }
    SECTION("the battery leaves first: the mate is admitted on its own hex and gives up two supply") {
        const auto [r, st] = run(1, 1);
        REQUIRE(r.attackerBreaks.size() == 2);
        CHECK(r.attackerBreaks[0].unitIdx == 0);
        CHECK(r.attackerBreaks[0].kind == CombatOutcomeKind::kRout);  // forced: the mate was still on the hex
        CHECK(st.units[0].hexId != kAttackerHex);
        CHECK(r.attackerBreaks[1].unitIdx == kMateIdx);
        CHECK(r.attackerBreaks[1].kind == CombatOutcomeKind::kRetreat);
        CHECK(r.attackerBreaks[1].retreatHexId == kAttackerHex);
        CHECK(st.units[kMateIdx].hexId == kAttackerHex);
        CHECK(st.units[kMateIdx].supply == 3);
        CHECK(r.attackerBreaks[0].routFlightsEnd <= r.attackerBreaks[1].routFlightsEnd);
    }
    SECTION("a mate already routed is resolved from its seed with no check, and flees again (R3)") {
        const auto [r, st] = run(0, 2);
        REQUIRE(r.attackerBreaks.size() == 1);
        CHECK(r.attackerBreaks[0].unitIdx == kMateIdx);
        CHECK(r.attackerBreaks[0].kind == CombatOutcomeKind::kRout);
        CHECK(st.units[kMateIdx].hexId != kAttackerHex);
    }
    SECTION("a quiet mate is not resolved") {
        const auto [r, st] = run(0, 0);
        CHECK(r.attackerBreaks.empty());
        CHECK(st.units[kMateIdx].hexId == kAttackerHex);
    }
}

TEST_CASE("The attacker hex's works fall only when both slots broke (48f50d..48f534)", "[a1]") {
    DuelFixture fx;
    fx.tileInfo = abatisTileInfo();
    fx.transFx = abatisTransFx();
    const auto stripped = [&](int a0Seed, int a1Seed) {
        placeAbatis(fx.map, kAttackerHex);
        BattleModel model = stackedDuelModel(fx);
        gunWillNotStand(model.state);
        model.state.units[0].outcomeCode = a0Seed;
        model.state.units[kMateIdx].outcomeCode = a1Seed;
        REQUIRE(attack(fx, model.state, /*counterBattery=*/true).ok);
        return model.state.abatisStrippedHexes == std::vector<int>{kAttackerHex};
    };
    CHECK_FALSE(stripped(2, 0));
    CHECK_FALSE(stripped(0, 2));
    CHECK(stripped(2, 2));
}

TEST_CASE("00462190 weighs each attacker slot on its own (46231d..46238c, 4625f9..462668, 46224a..4622a7)",
          "[a1]") {
    // Two slots of 15 men at Retreat: round(1.5) + round(1.5) = 4 at the low weight, not round(3.0) = 3.
    const MoraleDelta two = comboMoraleAndVp({{15, CombatOutcomeKind::kRetreat}, {15, CombatOutcomeKind::kRetreat}},
                                             {}, {}, {});
    CHECK(two.attackerDelta == -4);
    CHECK(two.defenderDelta == 6);  // high weight: 3 + 3
    const MoraleDelta ratios = comboMoraleAndVp({}, {}, {{100, 50, 3}, {100, 50, 3}}, {});
    CHECK(ratios.defenderDelta == 2 * (roundHalfAway(0.5 * 3) + 3));
}

TEST_CASE("A1 counts in 00462190, 0048f7a0 and the Casualties row", "[a1]") {
    DuelFixture fx;
    BattleModel lone = duelModel(fx);
    BattleModel stacked = stackedDuelModel(fx);
    AttackTestSeam seam;
    seam.noLeaderHit = true;
    seam.defenderFirePower = {400};
    AttackOptions opts;
    opts.testSeam = &seam;
    opts.counterBattery = true;
    FixedRng rngLone(20), rngStacked(20);
    const AttackResult rl = attack(fx, lone.state, opts, rngLone);
    const AttackResult rs = attack(fx, stacked.state, opts, rngStacked);
    REQUIRE((rl.ok && rs.ok));
    REQUIRE(rs.secondAttackerIdx == kMateIdx);
    const int mateLost = 1000 - stacked.state.units[kMateIdx].men;
    const int batteryLost = 1000 - stacked.state.units[0].men;
    REQUIRE(mateLost > 0);
    CHECK(rs.attackerCasualties == batteryLost + mateLost);
    // The casualty-ratio half: one round(lifetime ratio x losses) + losses per attacker slot. Nothing else in
    // the defender's delta differs between the two runs (same defender losses, no attacker breaks).
    REQUIRE(rs.defenderCasualties == rl.defenderCasualties);
    REQUIRE((rs.attackerBreaks.empty() && rl.attackerBreaks.empty()));
    const auto term = [](int lost) { return roundHalfAway(lost / 1000.0 * lost) + lost; };
    const int loneLost = 1000 - lone.state.units[0].men;
    CHECK(rs.defenderMoraleChange - rl.defenderMoraleChange == term(batteryLost) + term(mateLost) - term(loneLost));
    // 0048f7a0: the mate's Firepower-after term moves the row with its losses.
    BattleModel noMate = stackedDuelModel(fx);
    FixedRng rngNoMate(20);
    opts.counterBattery = false;
    const AttackResult rn = attack(fx, noMate.state, opts, rngNoMate);
    REQUIRE(rn.ok);
    CHECK(rs.attackerFirePowerDelta < rn.attackerFirePowerDelta);
}

TEST_CASE("The report's Firepower row sums both attacker slots (4961fd..496280, 48f8a7..48f94e)", "[a1]") {
    DuelFixture fx;
    BattleModel model = stackedDuelModel(fx);
    FixedRng rng(20);
    const StatRollInputs rolls{0, 0, nullptr};
    const LiveRuleTables live{fx.unitTypes, fx.weapons, fx.map, fx.tileInfo, fx.terrFx, fx.transFx};
    AttackStepInputs in{model.state, live, rng, rolls, 0, nullptr, {}, {}, {}};
    const int battery = reportFirepowerSums(in, {}).attacker;
    in.attackerIdx = kMateIdx;
    const int mate = reportFirepowerSums(in, {}).attacker;
    REQUIRE((battery > 0 && mate > 0));
    in.attackerIdx = 0;
    in.secondAttackerIdx = kMateIdx;
    CHECK(reportFirepowerSums(in, {}).attacker == battery + mate);
}

TEST_CASE("A trapped A1 counts in 0048f7a0 (48f93e) and the tail deletes it (48f6ad / 48f6b7); only A0 steps +0xd4 "
          "(48f65b)", "[a1]") {
    DuelFixture fx;
    BattleModel model = stackedDuelModel(fx);
    auto& st = model.state;
    gunWillNotStand(st);
    // A routed mate whose flee target is its own hex: the rout flight deletes it early (4977c9..497855).
    auto& mate = st.units[kMateIdx];
    mate.outcomeCode = 2;
    mate.fleeMode = 2;
    mate.fleeTargetHexId = kAttackerHex;
    const int batteryCounter = st.units[0].combatCounter;
    const int mateCounter = mate.combatCounter;
    const AttackResult r = attack(fx, st, /*counterBattery=*/true);
    REQUIRE(r.ok);
    REQUIRE(r.secondAttackerIdx == kMateIdx);
    REQUIRE(st.units[0].outcomeCode == 0);
    CHECK(mate.outcomeCode == kOutcomeRemoved);
    CHECK(st.removedFromRoster(mate));
    const int batteryLost = 1000 - st.units[0].men;
    const int mateHeld = 1000 - (r.attackerCasualties - r.attackerTrappedStrength - batteryLost);
    CHECK(r.attackerTrappedStrength == organizationStrength(mate.stat7, mate.stat8, mateHeld));
    CHECK(r.attackerTrappedStrength > 0);
    CHECK(st.units[0].combatCounter == batteryCounter + 1);
    CHECK(mate.combatCounter == mateCounter);
}

namespace {

// A one-man mate already routed (+0xac 2: x1.5 severity, 48efee) under the capped 9999 counterfire: the duel's
// casualties zero it (00462a60), so it is neither checked nor resolved.
void makeMateFragile(BattleState& st) {
    st.units[kMateIdx].men = 1;
    st.units[kMateIdx].outcomeCode = 2;
}

AttackResult destroyedMateAttack(const DuelFixture& fx, BattleModel& model) {
    AttackTestSeam seam;
    seam.noLeaderHit = true;
    seam.defenderFirePower = {9999};
    AttackOptions opts;
    opts.testSeam = &seam;
    opts.counterBattery = true;
    FixedRng rng(32767);
    return attack(fx, model.state, opts, rng);
}

}  // namespace

TEST_CASE("An A1 the duel destroys reports kSurrenderDestroy, as A0 does, with no 00498990 entry, and is weighed "
          "so in 00462190 (48f02a, 46231d..46238c)", "[a1]") {
    DuelFixture fx;
    BattleModel model = stackedDuelModel(fx);
    makeMateFragile(model.state);
    const AttackResult r = destroyedMateAttack(fx, model);
    REQUIRE(r.ok);
    REQUIRE(r.secondAttackerIdx == kMateIdx);
    REQUIRE(model.state.units[kMateIdx].men == 0);
    CHECK(r.secondAttackerOutcomeKind == CombatOutcomeKind::kSurrenderDestroy);
    CHECK(std::none_of(r.attackerBreaks.begin(), r.attackerBreaks.end(),
                       [](const auto& b) { return b.unitIdx == kMateIdx; }));
    const std::vector<AttackerSlotOutcome> slots = attackerSlotOutcomes(r);
    REQUIRE_FALSE(slots.empty());
    CHECK(slots.back().unitIdx == kMateIdx);
    CHECK(slots.back().kind == CombatOutcomeKind::kSurrenderDestroy);
    CHECK(slots.back().retreatHexId == -1);
}

TEST_CASE("attackerSlotOutcomes: A0 then A1, each from its last 00498990 entry unless destroyed", "[a1]") {
    using K = CombatOutcomeKind;
    AttackResult r;
    r.attackerIdx = 0;
    CHECK(attackerSlotOutcomes(r).empty());
    // 0048dee0's seeded-2 attacker: an entry, while attackerOutcomeKind stays kNone (48e549).
    r.attackerBreaks = {{0, K::kRout, 101, false, true}};
    REQUIRE(attackerSlotOutcomes(r).size() == 1);
    CHECK(attackerSlotOutcomes(r)[0].kind == K::kRout);
    CHECK(attackerSlotOutcomes(r)[0].retreatHexId == 101);
    // The 48cd74 quirk's tail delete after the kRout entry: destroyed wins.
    r.attackerOutcomeKind = K::kSurrenderDestroy;
    CHECK(attackerSlotOutcomes(r)[0].kind == K::kSurrenderDestroy);
    // A1: its own entry, or its own kind when destroyed; an entry for another unit is nobody's.
    r.attackerOutcomeKind = K::kNone;
    r.secondAttackerIdx = 2;
    r.attackerBreaks.push_back({3, K::kRetreat, 104});
    r.attackerBreaks.push_back({2, K::kRetreat, 103});
    auto slots = attackerSlotOutcomes(r);
    REQUIRE(slots.size() == 2);
    CHECK((slots[1].unitIdx == 2 && slots[1].kind == K::kRetreat && slots[1].retreatHexId == 103));
    r.attackerBreaks.pop_back();
    r.secondAttackerOutcomeKind = K::kSurrenderDestroy;
    slots = attackerSlotOutcomes(r);
    REQUIRE(slots.size() == 2);
    CHECK((slots[1].unitIdx == 2 && slots[1].kind == K::kSurrenderDestroy));
}

TEST_CASE("The attack invariants hold with A1 in every slot outcome (combat_invariants.h)", "[a1]") {
    DuelFixture fx;
    const auto checked = [&](BattleModel& model, const auto& run) {
        const BattleState before = model.state;
        const AttackResult r = run();
        REQUIRE(r.secondAttackerIdx == kMateIdx);
        cwg2::harness::assertAttackInvariants(before, model.state, r, 0, kGunHex);
    };
    for (const auto& [a0Seed, a1Seed] : std::vector<std::pair<int, int>>{{0, 0}, {0, 1}, {1, 1}, {0, 2}, {2, 2}, {1, 2}}) {
        CAPTURE(a0Seed, a1Seed);
        BattleModel model = stackedDuelModel(fx);
        gunWillNotStand(model.state);
        model.state.units[0].outcomeCode = a0Seed;
        model.state.units[kMateIdx].outcomeCode = a1Seed;
        model.state.units[kMateIdx].supply = 5;
        checked(model, [&] { return attack(fx, model.state, /*counterBattery=*/true); });
    }
    SECTION("both checked against the standing gun") {
        BattleModel model = stackedDuelModel(fx);
        model.state.units[kMateIdx].stat7 = model.state.units[kMateIdx].stat8 = 2;
        checked(model, [&] { return attack(fx, model.state, /*counterBattery=*/true); });
    }
    SECTION("A1 deleted early by its flight") {
        BattleModel model = stackedDuelModel(fx);
        gunWillNotStand(model.state);
        auto& mate = model.state.units[kMateIdx];
        mate.outcomeCode = 2;
        mate.fleeMode = 2;
        mate.fleeTargetHexId = kAttackerHex;
        checked(model, [&] { return attack(fx, model.state, /*counterBattery=*/true); });
    }
    SECTION("A1 destroyed by the duel") {
        BattleModel model = stackedDuelModel(fx);
        makeMateFragile(model.state);
        checked(model, [&] { return destroyedMateAttack(fx, model); });
    }
}

