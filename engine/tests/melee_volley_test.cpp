// Stage 16 T5: exchange 1 of the two melee wrappers -- 00464330's pre-fire outcomes and the volleys.
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <optional>
#include <utility>
#include <vector>

#include "battle/battle_model.h"
#include "combat_test_util.h"
#include "rules/attack_test_seam.h"
#include "rules/battle_state.h"
#include "rules/combat.h"
#include "rules/rng.h"
#include "rules/rule_tables.h"
#include "rules_test_util.h"

using namespace cwg2;
using namespace cwg2::rules_test;

namespace {

constexpr int kAttackerHex = 202;
constexpr int kDefenderHex = 203;

RuleTables tablesOf(const CombatFixture& t) { return {t.unitTypes, t.weapons, t.map, t.tileInfo, t.terrFx, t.transFx}; }

// A 1000-man defender (index 1) checked against a 3000-man attacker (index 0): the strength ratio 3 > 0.75,
// so the support ratios fail and only the attack number against the thresholds decides.
BattleModel unsupportedDefender(const CombatFixture& t) {
    BattleModel model = healthyCombatModel(t, {{1000, 0, kAttackerHex, 9001, 501, 3000},
                                               {2000, 1, kDefenderHex, 9001, 501, 1000}});
    standInLine(model.state.units[1]);
    return model;
}

double attackNumberOf(const BattleState& st, const CombatFixture& t) {
    return calcAttackNumber(st, 1, 0, t.unitTypes, t.weapons, t.terrFx, t.transFx, t.tileInfo, t.map, false);
}

// The defender's stat9 whose attack number is the smallest one at or above `floor`.
std::optional<int> stat9AtOrAbove(BattleModel model, const CombatFixture& t, double floor) {
    for (int s9 = 2; s9 <= 99; ++s9) {
        model.state.units[1].stat9 = s9;
        if (attackNumberOf(model.state, t) >= floor) return s9;
    }
    return std::nullopt;
}

}  // namespace

TEST_CASE("predictDefenderPreFire (00464330): stat <= 1 routs; 1.2 / 0.9 thresholds; Charge and the supply "
          "conjunct each add 0.05",
          "[stage16][prefire]") {
    const CombatFixture t;
    const RuleTables tables = tablesOf(t);
    const auto predict = [&](const BattleState& st, bool charge) {
        return predictDefenderPreFire(st, 1, 0, tables, kBeginner, charge, false);
    };
    SECTION("stat7, stat8 or stat9 at 1 routs before anything else (464362..46437a)") {
        for (int BattleUnit::*stat : {&BattleUnit::stat7, &BattleUnit::stat8, &BattleUnit::stat9}) {
            BattleModel model = unsupportedDefender(t);
            model.state.units[1].*stat = 1;
            CHECK(predict(model.state, false) == MoraleOutcome::kRout);
        }
    }
    SECTION("the retreat threshold is 1.2, not retreatCheck's 1.15") {
        BattleModel model = unsupportedDefender(t);
        const std::optional<int> s9 = stat9AtOrAbove(model, t, 1.15);
        REQUIRE(s9);
        model.state.units[1].stat9 = *s9;
        REQUIRE(attackNumberOf(model.state, t) < 1.2);
        CHECK(predict(model.state, false) == MoraleOutcome::kRetreat);
        model.state.units[1].stat9 = *stat9AtOrAbove(model, t, 1.2);
        CHECK(predict(model.state, false) == MoraleOutcome::kStandFast);
    }
    SECTION("Charge (+0.05): an attack number in [1.2, 1.25) stands without it and retreats with it") {
        BattleModel model = unsupportedDefender(t);
        const std::optional<int> s9 = stat9AtOrAbove(model, t, 1.2);
        REQUIRE(s9);
        model.state.units[1].stat9 = *s9;
        REQUIRE(attackNumberOf(model.state, t) < 1.25);
        CHECK(predict(model.state, false) == MoraleOutcome::kStandFast);
        CHECK(predict(model.state, true) == MoraleOutcome::kRetreat);
    }
    SECTION("supply <= 0 adds 0.05 unless the outcome code is 2 (46453f..46455f)") {
        BattleModel model = unsupportedDefender(t);
        model.state.units[1].stat9 = *stat9AtOrAbove(model, t, 1.2);
        REQUIRE(attackNumberOf(model.state, t) < 1.25);
        model.state.units[1].supply = 0;
        CHECK(predict(model.state, false) == MoraleOutcome::kRetreat);
        model.state.units[1].outcomeCode = kOutcomeRouted;
        CHECK(predict(model.state, false) == MoraleOutcome::kStandFast);
    }
    SECTION("under the 0.9 rout threshold: rout; at 0.9: retreat") {
        BattleModel model = unsupportedDefender(t);
        const std::optional<int> s9 = stat9AtOrAbove(model, t, 0.9);
        REQUIRE(s9);
        model.state.units[1].stat9 = *s9;
        CHECK(predict(model.state, false) == MoraleOutcome::kRetreat);
        model.state.units[1].stat9 = *s9 - 1;
        REQUIRE(attackNumberOf(model.state, t) < 0.9);
        CHECK(predict(model.state, false) == MoraleOutcome::kRout);
    }
    SECTION("a well-supported defender stands whatever its attack number") {
        BattleModel model = healthyCombatModel(t, {{1000, 0, kAttackerHex, 9001, 501, 300},
                                                   {2000, 1, kDefenderHex, 9001, 501, 3000}});
        model.state.units[1].stat9 = 20;
        REQUIRE(attackNumberOf(model.state, t) < 0.9);
        CHECK(predict(model.state, false) == MoraleOutcome::kStandFast);
    }
}

namespace {

// Attacker (index 0, in line) at 202; two identical defenders (indices 1 and 2) at 203, in line (ordinary,
// 0048aba0) or with the opposite attacked-from byte set (rear, 0048c510).
BattleModel twoDefenderMelee(const CombatFixture& t, bool rear) {
    BattleModel model = healthyCombatModel(t, {{1000, 0, kAttackerHex, 9001, 501, 4000},
                                               {2000, 1, kDefenderHex, 9001, 501, 1000},
                                               {2001, 1, kDefenderHex, 9001, 501, 1000}});
    for (BattleUnit& u : model.state.units) standInLine(u);
    if (rear) model.state.units[1].attackedFromDir.fill(true);
    return model;
}

AttackResult runMelee(BattleState& st, const CombatFixture& t, Rng& rng, const AttackOptions& opts = {}) {
    return resolveAttack(st, 0, kDefenderHex, t.unitTypes, t.weapons, t.terrFx, t.transFx, t.tileInfo, t.map, rng,
                         nullptr, opts);
}

}  // namespace

TEST_CASE("Exchange 1's draws follow each wrapper's order: 0048aba0 every DF, the defenders' leader rolls, then AF; "
          "0048c510 AF first, then every DF and the defenders' leader rolls",
          "[stage16][volley]") {
    const CombatFixture t;
    using Calls = std::vector<std::pair<int, int>>;
    constexpr std::pair<int, int> kFire{0, 39}, kLeader{0, 99}, kDamage{0, 129};
    const auto drawsOf = [&](bool rear, std::vector<int> script) {
        BattleModel model = twoDefenderMelee(t, rear);
        model.state.leaders.assign(1, LeaderState{});
        model.state.units[0].leaderIdx = 0;  // only the attacker has a leader: only the defenders' volley rolls
        ScriptedRng rng(std::move(script));
        const AttackResult r = runMelee(model.state, t, rng);
        REQUIRE(r.ok);
        return rng.calls;
    };
    SECTION("no leader hit (every roll 99)") {
        CHECK(drawsOf(false, {99}) == Calls{kFire, kFire, kLeader, kLeader, kFire});
        CHECK(drawsOf(true, {99}) == Calls{kFire, kFire, kFire, kLeader, kLeader});
    }
    SECTION("a leader hit on the first defender's shot stops the volley's leader rolls (R3: 48af24)") {
        // Roll 0 hits; the damage roll 0 leaves health 99 (no replacement); D1's shot then rolls nothing.
        CHECK(drawsOf(false, {20, 20, 0, 0, 20}) == Calls{kFire, kFire, kLeader, kDamage, kFire});
    }
}

TEST_CASE("Two defenders: 0048aba0 charges the second with the first's fraction (48b188); 0048c510 splits the "
          "attacker's fire x1.5 / x0.5",
          "[stage16][volley]") {
    const CombatFixture t;
    for (const bool rear : {false, true}) {
        CAPTURE(rear);
        BattleModel model = twoDefenderMelee(t, rear);
        FixedRng rng(20);
        const AttackResult r = runMelee(model.state, t, rng);
        REQUIRE(r.ok);
        REQUIRE(r.defenderCount == 2);
        REQUIRE(r.defenderPreFireOutcome == std::array<int, 2>{0, 0});
        const int lost0 = 1000 - model.state.units[1].men;
        const int lost1 = 1000 - model.state.units[2].men;
        REQUIRE(lost0 > 0);
        if (rear)
            CHECK(lost1 < lost0);  // x0.5 against x1.5 of the same AF
        else
            CHECK(lost1 == lost0);  // identical defenders, the same fraction
        CHECK(r.defenderCasualties == lost0 + lost1);
    }
}

TEST_CASE("Supply in melee: the attacker and every defender pay 1 when they have any (48afd9, 48b2f2; the melee half "
          "of #50)",
          "[stage16][volley]") {
    const CombatFixture t;
    BattleModel model = twoDefenderMelee(t, false);
    BattleState& st = model.state;
    st.units[0].supply = 1;
    st.units[1].supply = 1;
    st.units[2].supply = 0;
    FixedRng rng(20);
    const AttackResult r = runMelee(st, t, rng);
    REQUIRE(r.ok);
    CHECK(st.units[0].supply == 0);
    CHECK(r.supplyCost == 1);
    CHECK(st.units[1].supply == 0);
    CHECK(st.units[2].supply == 0);
    CHECK(r.defenderSupplyCost == 1);
}

TEST_CASE("0048c510 ratchets the attacker before any fire (48c78e), so its own outcome scales its shot "
          "(x0.25 / x1/6)",
          "[stage16][volley]") {
    // A weak attacker (stat9 30) five times the defender's strength, against a defender in line whose
    // stronger weapon (507) breaks the attacker's 00464760 fire ratio: the ratchet answers retreat or rout
    // before the attacker fires. The seam fixes the attacker's amount, so the defender's loss is the scaled
    // amount's fraction of its strength.
    CombatFixture t;
    t.weapons.rows.push_back({"507", "0", "150", "150", "0", "8", "1", "", "", "", "", "", ""});
    const RuleTables tables = tablesOf(t);
    const auto setUp = [&](int defenderMen) {
        BattleModel model = healthyCombatModel(t, {{1000, 0, kAttackerHex, 9001, 501, 4000},
                                                   {2000, 1, kDefenderHex, 9001, 507, defenderMen}});
        standInLine(model.state.units[0]);
        standInLine(model.state.units[1]);
        model.state.units[0].stat9 = 30;
        model.state.units[1].attackedFromDir.fill(true);  // rear: 0048c510
        return model;
    };
    const auto ratchetState = [&](BattleState st) {  // CR 0x1d on the defender, as before the ratchet
        refreshUnitMorale(st, 1, tables);
        return st;
    };
    std::optional<BattleModel> found;
    MoraleOutcome ratchet = MoraleOutcome::kStandFast;
    for (int men = 100; men <= 800 && !found; men += 10) {
        BattleModel model = setUp(men);
        const BattleState st = ratchetState(model.state);
        if (predictDefenderPreFire(st, 1, 0, tables, kBeginner, false, true) != MoraleOutcome::kStandFast) continue;
        ratchet = predictBreakOutcome(st, 0, 1, t.unitTypes, t.weapons, t.terrFx, t.transFx, t.tileInfo, t.map,
                                      kBeginner, true);
        if (ratchet != MoraleOutcome::kStandFast) found = std::move(model);
    }
    REQUIRE(found);
    const BattleState st = ratchetState(found->state);
    const int amount = roundHalfAway(3000 * (ratchet == MoraleOutcome::kRetreat ? 0.25 : 1.0 / 6.0));
    const double severity = attackSeverity(st, 1, 0, amount, t.unitTypes, t.weapons, t.terrFx, t.transFx,
                                           t.tileInfo, t.map, SeverityInputs{.preparedCoverEligible = true});
    const BattleUnit& d = st.units[1];
    const int strength = organizationStrength(d.stat7, d.stat8, d.men);
    int expectedLoss = roundHalfAway(strength * severity);
    if (expectedLoss == 0 && strength > 1) expectedLoss = 1;

    AttackTestSeam seam;
    seam.attackerFirePower = {3000};
    seam.noLeaderHit = true;
    AttackOptions opts;
    opts.testSeam = &seam;
    FixedRng rng(20);
    const AttackResult r = runMelee(found->state, t, rng, opts);
    REQUIRE(r.ok);
    REQUIRE(r.dispatch == CombatDispatch::kRearAttack);
    CHECK(r.attackerSlotOutcome == static_cast<int>(ratchet));
    CHECK(r.defenderCasualties == expectedLoss);
}
