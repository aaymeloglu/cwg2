// Stage 16 T5: exchange 1 of the two melee wrappers -- 00464330's pre-fire outcomes and the volleys.
#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <vector>

#include "battle/battle_model.h"
#include "combat_test_util.h"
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
