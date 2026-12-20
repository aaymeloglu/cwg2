// Stage 16 T3: characterization tests for the melee path before it moved into rules/melee_resolution,
// each pinning one behaviour no earlier test pinned (plan part A, T3 "Survivors at the base"); T5
// rewrote them for exchange 1 of the wrappers (B3). T7 deletes the exchange-2 decrement re-roll.
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <optional>
#include <vector>

#include "battle/battle_model.h"
#include "combat_test_util.h"
#include "rules/battle_state.h"
#include "rules/attack_test_seam.h"
#include "rules/combat.h"
#include "rules/retreat.h"
#include "rules/rng.h"
#include "rules/rule_tables.h"
#include "rules/stat_roller.h"
#include "rules_test_util.h"

using namespace cwg2;
using namespace cwg2::rules_test;

namespace {

constexpr int kAttackerHex = 202;
constexpr int kDefenderHex = 203;

// Attacker (index 0) at 202 against defender (index 1, in line) at 203; the attacker is in line too, so
// prepareAttackFormation neither reforms nor draws.
BattleModel meleePair(const CombatFixture& t, int attackerType, int attackerWeapon, int attackerMen,
                      int defenderWeapon, int defenderMen) {
    BattleModel model = healthyCombatModel(t, {{1000, 0, kAttackerHex, attackerType, attackerWeapon, attackerMen},
                                               {2000, 1, kDefenderHex, 9001, defenderWeapon, defenderMen}});
    standInLine(model.state.units[0]);
    standInLine(model.state.units[1]);
    return model;
}

void makeRear(BattleState& st) { st.units[1].attackedFromDir.fill(true); }  // 00463840 step 2 hits

AttackResult attack(BattleState& st, const CombatFixture& t, Rng& rng, const AttackOptions& opts = {}) {
    return resolveAttack(st, 0, kDefenderHex, {t.unitTypes, t.weapons, t.map, t.tileInfo, t.terrFx, t.transFx}, rng,
                         nullptr, opts);
}

RuleTables tablesOf(const CombatFixture& t) { return {t.unitTypes, t.weapons, t.map, t.tileInfo, t.terrFx, t.transFx}; }

// The forward shot of the attacker at the defender, applied by hand on `st` in resolveAttack's order
// (firepower with one draw from `rng`, severity, casualties with no leader roll).
struct HandShot {
    int menLost = 0;
    double severity = 0.0;
};
HandShot forwardShotByHand(BattleState& st, const CombatFixture& t, Rng& rng, const FirePowerContext& fire,
                           int difficulty = 0) {
    const int fp = attackFirePowerTotal(st, 0, 1, t.unitTypes, t.weapons, t.terrFx, t.transFx, t.tileInfo, t.map,
                                        rng, fire, difficulty);
    HandShot shot;
    shot.severity = attackSeverity(st, 1, 0, fp, t.unitTypes, t.weapons, t.terrFx, t.transFx, t.tileInfo, t.map,
                                   SeverityInputs{.preparedCoverEligible = true});
    applyCasualtySeverity(st, 1, shot.severity, &shot.menLost, /*arrivalHexOrSentinel=*/-1, false, t.unitTypes, t.weapons, rng);
    return shot;
}

FirePowerContext forwardContext(bool scaleDown, bool coverRearState) {
    return {.scaleDownFlag = scaleDown,
            .coverMode = FirePowerCoverMode::kNaturalForMelee,
            .coverRearState = coverRearState};
}

}  // namespace

TEST_CASE("resolveAttack: the attacker's shot takes the scale-down flag in 0048c510, not in 0048aba0 "
          "(48c7cd F arg 4 = 1; 48b053 = 0)",
          "[stage16][extraction][volley]") {
    // The defender's weapon has Power 0, so the defenders' volley costs the attacker exactly the casualty floor
    // of one man and draws no hot-lead (N 0). The attacker's shot is then replayed by hand in each wrapper's
    // order: 0048aba0 fires after the defenders' volley (the man lost, CR 0x1c on the attacker, the defender's
    // terrain pair), 0048c510 first. FixedRng returns one value, so the draw order does not matter.
    CombatFixture t;
    t.weapons.rows.push_back({"509", "0", "0", "0", "0", "8", "1", "", "", "", "", "", ""});
    const RuleTables tables = tablesOf(t);
    const auto setUp = [&](MeleeDispatchReason reason) {
        BattleModel model = meleePair(t, 9001, 501, 2000, 509, 2000);
        model.state.units[0].formation = 0;  // the scale-down needs a formation-0 shooter (4656c0, #456)
        if (reason == MeleeDispatchReason::kRear) makeRear(model.state);
        if (reason == MeleeDispatchReason::kSurprise) model.state.units[1].formation = 0;  // 4639b1
        return model;
    };
    const auto expected = [&](MeleeDispatchReason reason, bool scaleDown) {
        BattleModel model = setUp(reason);
        BattleState& st = model.state;
        FixedRng rng(20);
        st = stateAtSetup(st, tables, {1, 0});  // CR 1 setup (#99): the defender slot, then the attacker
        refreshUnitMorale(st, 1, tables);  // CR 0x1d on the unbroken defender
        const bool rear = reason != MeleeDispatchReason::kOrdinary;
        if (!rear) {
            applyCasualtySeverity(st, 0, 0.0, nullptr, -1, false, t.unitTypes, t.weapons, rng);  // the floor: one man
            refreshUnitMorale(st, 0, tables);
            applyTerrainStatDamage(st, 1, TerrainDamageClass::kDefend, t.unitTypes, t.map, t.tileInfo, t.terrFx,
                                   t.transFx, kBeginnerNoLog);
        }
        return forwardShotByHand(st, t, rng, forwardContext(scaleDown, /*coverRearState=*/rear)).menLost;
    };
    const auto actual = [&](MeleeDispatchReason reason) {
        BattleModel model = setUp(reason);
        FixedRng rng(20);
        const AttackResult r = attack(model.state, t, rng);
        REQUIRE(r.ok);
        REQUIRE(r.meleeReason == reason);
        REQUIRE(r.attackerSlotOutcome == 0);  // no x0.25 / x1/6 on the attacker's shot
        REQUIRE(r.defenderPreFireOutcome[0] == 0);
        return r.defenderCasualties;
    };
    // The class-1 attacker's x1/3 is what separates the flag's two values.
    REQUIRE(expected(MeleeDispatchReason::kRear, true) < expected(MeleeDispatchReason::kRear, false));
    CHECK(actual(MeleeDispatchReason::kOrdinary) == expected(MeleeDispatchReason::kOrdinary, false));
    CHECK(actual(MeleeDispatchReason::kRear) == expected(MeleeDispatchReason::kRear, true));
    CHECK(actual(MeleeDispatchReason::kSurprise) == expected(MeleeDispatchReason::kSurprise, true));
}

TEST_CASE("resolveAttack: no melee leader roll gets the +0.05 rear bonus (00462a60's fifth argument is 0 at all "
          "eight melee sites, task-time pin)",
          "[stage16][extraction][volley]") {
    // A rear attack (0048c510: the attacker fires first, so its shot sees the pre-attack state). The seam fixes
    // the attacker's amount; the leader roll on the defender is the second draw (after the firepower draw), swept
    // over 0..99. The hits are exactly 00462b80's chance without the bonus.
    const CombatFixture t;
    AttackTestSeam seam;
    seam.attackerFirePower = {3000};
    int hits = 0;
    double severity = 0.0;
    int strength = 0;
    for (int k = 0; k < 100; ++k) {
        BattleModel model = meleePair(t, 9001, 501, 2000, 501, 2000);
        model.state.leaders.assign(1, LeaderState{});
        model.state.units[1].leaderIdx = 0;
        makeRear(model.state);
        if (k == 0) {  // 00462b80 reads the victim's strength after 00462a60 removed the men
            const BattleUnit& d = model.state.units[1];
            severity = attackSeverity(model.state, 1, 0, 3000, t.unitTypes, t.weapons, t.terrFx, t.transFx,
                                      t.tileInfo, t.map, SeverityInputs{.preparedCoverEligible = true});
            const int killed = roundHalfAway(organizationStrength(d.stat7, d.stat8, d.men) * severity);
            strength = organizationStrength(d.stat7, d.stat8, d.men - killed);
        }
        ScriptedRng rng({20, k});
        AttackOptions opts;
        opts.testSeam = &seam;
        const AttackResult r = attack(model.state, t, rng, opts);
        REQUIRE(r.ok);
        REQUIRE(r.dispatch == CombatDispatch::kRearAttack);
        hits += r.leadersCasualty;
    }
    const int chance = int(std::round((strength * 3.0 + 1500.0) / 6000.0 * severity * 100.0));
    REQUIRE(chance > 0);
    REQUIRE(chance < 95);
    CHECK(hits == chance);
}

namespace {

// 501 melee (Power 50) plus 507, a Range-0 weapon three times as strong, so a small unit can outshoot a large
// one and the 00464760 / 00463f20 fire ratios can sit near 0.5 while the strength ratio stays clear of its gate.
SpreadTable weaponsWithStrongMelee() {
    SpreadTable w = makeWeapons();
    w.rows.push_back({"507", "0", "150", "150", "0", "8", "1", "", "", "", "", "", ""});
    return w;
}

}  // namespace

TEST_CASE("resolveAttack: the melee predictor uses the wrapper's cover rear state (00464760 under DAT_004ee810)",
          "[stage16][extraction]") {
    // A dug-in defender's mode-0 shot at the attacker reads Prepared cover unless the rear state is set, so the
    // fire ratio of 00464760 depends on it. The attacker is five times the defender's strength (worthiness by the
    // 4:1 rule, strength ratio 0.2) with a low stat9 (attack number below 1.2); the defender's men are searched for
    // a size at which the two cover readings disagree.
    CombatFixture t;
    t.weapons = weaponsWithStrongMelee();
    const auto setUp = [&](int defenderMen) {
        BattleModel model = meleePair(t, 9001, 501, 4000, 507, defenderMen);
        BattleState& st = model.state;
        st.units[0].stat9 = 30;
        st.units[1].dugIn = true;
        makeRear(st);
        return model;
    };
    const RuleTables tables = tablesOf(t);
    // 0048c510 ratchets before any fire, after CR 0x1d on the defender (48c717..48c7ab), and only when the
    // defender's 00464330 stood.
    const auto predict = [&](BattleState st, bool coverRearState) -> std::optional<MoraleOutcome> {
        refreshUnitMorale(st, 1, tables);
        if (predictDefenderPreFire(st, 1, 0, tables, kBeginner, false, true) != MoraleOutcome::kStandFast)
            return std::nullopt;
        return predictBreakOutcome(st, 0, 1, t.unitTypes, t.weapons, t.terrFx, t.transFx, t.tileInfo, t.map,
                                   kBeginner, coverRearState);
    };
    int separatingMen = -1;
    for (int men = 100; men <= 800 && separatingMen < 0; men += 10) {
        const BattleModel model = setUp(men);
        const auto withRear = predict(model.state, true), without = predict(model.state, false);
        if (withRear && without && *withRear != *without) separatingMen = men;
    }
    REQUIRE(separatingMen > 0);

    BattleModel model = setUp(separatingMen);
    const MoraleOutcome expected = *predict(model.state, true);
    FixedRng rng(20);
    const AttackResult r = attack(model.state, t, rng);
    REQUIRE(r.ok);
    REQUIRE(r.dispatch == CombatDispatch::kRearAttack);
    CHECK(r.attackerSlotOutcome == static_cast<int>(expected));
}

TEST_CASE("resolveAttack: an ordinary melee attacker takes the defenders' volley's hot-lead pair, then its terrain "
          "pair, and nothing more (one exchange, T7)",
          "[stage16][extraction]") {
    const CombatFixture t;
    BattleModel model = meleePair(t, 9001, 501, 2000, 501, 2000);
    FixedRng rng(20);
    const AttackResult r = attack(model.state, t, rng);
    REQUIRE(r.ok);
    REQUIRE(r.dispatch == CombatDispatch::kMelee);
    REQUIRE(r.exchanges == 1);
    std::vector<DecrementSource> attackerCalls;
    for (const DecrementRecord& rec : r.decrementLog)
        if (rec.unitIdx == 0) attackerCalls.push_back(rec.source);
    using enum DecrementSource;
    CHECK(attackerCalls == std::vector<DecrementSource>{kHotLead, kHotLead, kTerrain, kTerrain});
}

TEST_CASE("resolveAttack: the melee predictor reads the attack's difficulty (00466190's arm inside 00464760)",
          "[stage16][extraction]") {
    // As the cover-state case: an attacker five times the defender's strength with a low stat9, the defender
    // carrying the stronger weapon. Difficulty 0 reads stat9 for term1, difficulty 1 the leader and stat10/11,
    // so an attacker with stat10/11 of 1 fires far weaker at difficulty 1. The defender's men are searched for
    // a size at which the two readings disagree.
    CombatFixture t;
    t.weapons = weaponsWithStrongMelee();
    // A rear attack: 0048c510 ratchets before any fire (after CR 0x1d on the defender), when the defender's
    // 00464330 stood.
    const RuleTables tables = tablesOf(t);
    const auto setUp = [&](int defenderMen) {
        BattleModel model = meleePair(t, 9001, 501, 3000, 507, defenderMen);
        model.state.units[0].stat9 = 30;
        model.state.units[0].stat10 = model.state.units[0].stat11 = 1;  // term1 2.4 at difficulty 0, 0.32 at 1
        makeRear(model.state);
        return model;
    };
    const auto predict = [&](BattleState st, int difficulty) -> std::optional<MoraleOutcome> {
        refreshUnitMorale(st, 1, tables);
        if (predictDefenderPreFire(st, 1, 0, tables, difficulty, false, true) != MoraleOutcome::kStandFast)
            return std::nullopt;
        return predictBreakOutcome(st, 0, 1, t.unitTypes, t.weapons, t.terrFx, t.transFx, t.tileInfo, t.map,
                                   difficulty, true);
    };
    int separatingMen = -1;
    for (int men = 100; men <= 600 && separatingMen < 0; men += 10) {
        const BattleModel model = setUp(men);
        const auto d0 = predict(model.state, 0), d1 = predict(model.state, 1);
        if (d0 && d1 && *d0 != *d1) separatingMen = men;
    }
    REQUIRE(separatingMen > 0);
    for (const int difficulty : {0, 1}) {
        CAPTURE(difficulty);
        BattleModel model = setUp(separatingMen);
        const MoraleOutcome expected = *predict(model.state, difficulty);
        FixedRng rng(20);
        AttackOptions opts;
        opts.eligibility.difficulty = difficulty;
        const AttackResult r = attack(model.state, t, rng, opts);
        REQUIRE(r.ok);
        CHECK(r.attackerSlotOutcome == static_cast<int>(expected));
    }
}

TEST_CASE("resolveAttack: a ranged attack's forward shot reads the attack's difficulty", "[stage16][extraction]") {
    // rangedGrindModel: a gun (Range 5) three hexes from a large target. The forward shot by hand with the
    // difficulty in its context gives the defender's casualties at each difficulty, and they differ.
    const CombatFixture t;
    const auto byHand = [&](int difficulty) {
        BattleModel model = rangedGrindModel(t);
        standInLine(model.state.units[1]);  // isolate the difficulty term from surprise
        FixedRng rng(20);
        const FirePowerContext fire{.coverMode = FirePowerCoverMode::kNaturalForMelee};
        return forwardShotByHand(model.state, t, rng, fire, difficulty).menLost;
    };
    REQUIRE(byHand(0) != byHand(1));
    for (const int difficulty : {0, 1}) {
        CAPTURE(difficulty);
        BattleModel model = rangedGrindModel(t);
        standInLine(model.state.units[1]);  // isolate the difficulty term from surprise
        FixedRng rng(20);
        AttackOptions opts;
        opts.eligibility.difficulty = difficulty;
        const AttackResult r = resolveAttack(model.state, 0, 3,
                                             {t.unitTypes, t.weapons, t.map, t.tileInfo, t.terrFx, t.transFx},
                                             rng, nullptr, opts);
        REQUIRE(r.ok);
        REQUIRE(r.dispatch == CombatDispatch::kRangedMutual);
        CHECK(r.defenderCasualties == byHand(difficulty));
    }
}
