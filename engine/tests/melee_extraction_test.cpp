// Stage 16 T3: characterization tests for the melee path before it moves into rules/melee_resolution.
// Each pins one behaviour of today's resolveAttack that no earlier test pinned (plan part A, T3
// "Survivors at the base"), so the extraction cannot drop it silently. Several pin interim behaviour
// that part B replaces (T5 re-derives the leader roll's rear argument and the volley order; T7 deletes
// the exchange-2 decrement re-roll); those tasks rewrite the test with the pin.
#include <catch2/catch_test_macros.hpp>

#include <vector>

#include "battle/battle_model.h"
#include "combat_test_util.h"
#include "rules/battle_state.h"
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
    return resolveAttack(st, 0, kDefenderHex, t.unitTypes, t.weapons, t.terrFx, t.transFx, t.tileInfo, t.map, rng,
                         nullptr, opts);
}

RuleTables tablesOf(const CombatFixture& t) { return {t.unitTypes, t.weapons, t.map, t.tileInfo, t.terrFx, t.transFx}; }

// The forward shot of the attacker at the defender, applied by hand on `st` in resolveAttack's order
// (firepower with one draw from `rng`, severity, casualties with no leader roll).
struct HandShot {
    int menLost = 0;
    double severity = 0.0;
};
HandShot forwardShotByHand(BattleState& st, const CombatFixture& t, Rng& rng, const FirePowerContext& fire) {
    const int fp = attackFirePowerTotal(st, 0, 1, t.unitTypes, t.weapons, t.terrFx, t.transFx, t.tileInfo, t.map,
                                        rng, fire);
    HandShot shot;
    shot.severity = attackSeverity(st, 1, 0, fp, t.unitTypes, t.weapons, t.terrFx, t.transFx, t.tileInfo, t.map,
                                   /*preparedCoverEligible=*/true);
    applyCasualtySeverity(st, 1, shot.severity, &shot.menLost, /*arrivalHexOrSentinel=*/-1, false, t.unitTypes, rng);
    return shot;
}

FirePowerContext forwardContext(bool scaleDown, bool coverRearState) {
    return {.scaleDownFlag = scaleDown,
            .coverMode = FirePowerCoverMode::kNaturalForMelee,
            .coverRearState = coverRearState};
}

}  // namespace

TEST_CASE("resolveAttack: a rear or surprise melee's forward shot takes the scale-down flag, an ordinary melee's "
          "does not (0048c510 48c7cd F arg 4 = 1; 0048aba0 48b053 = 0)",
          "[stage16][extraction]") {
    const CombatFixture t;
    const auto expected = [&](bool rearAttack, bool coverRearState) {
        BattleModel model = meleePair(t, 9001, 501, 2000, 501, 2000);
        FixedRng rng(20);
        return forwardShotByHand(model.state, t, rng, forwardContext(rearAttack, coverRearState)).menLost;
    };
    const auto actual = [&](MeleeDispatchReason reason) {
        BattleModel model = meleePair(t, 9001, 501, 2000, 501, 2000);
        if (reason == MeleeDispatchReason::kRear) makeRear(model.state);
        if (reason == MeleeDispatchReason::kSurprise) model.state.units[1].formation = 0;  // 4639b1
        FixedRng rng(20);
        const AttackResult r = attack(model.state, t, rng);
        REQUIRE(r.ok);
        REQUIRE(r.meleeReason == reason);
        REQUIRE(r.dispatch == (reason == MeleeDispatchReason::kOrdinary ? CombatDispatch::kMelee
                                                                         : CombatDispatch::kRearAttack));
        return r.defenderCasualties;
    };
    // The class-1 attacker's x1/3 is what separates the two rear contexts.
    REQUIRE(expected(true, true) < expected(false, true));
    CHECK(actual(MeleeDispatchReason::kOrdinary) == expected(false, false));
    CHECK(actual(MeleeDispatchReason::kRear) == expected(true, true));
    CHECK(actual(MeleeDispatchReason::kSurprise) == expected(true, true));
}

TEST_CASE("resolveAttack: a rear melee rolls the defender leader's casualty with the +0.05 rear bonus "
          "(interim; part B T5 pins 00462a60's fifth argument)",
          "[stage16][extraction]") {
    // A class-5 attacker with a Range-0 weapon: the scale-down flag changes nothing for it, so the rear and the
    // ordinary forward shots are equal and only the leader roll's rear bonus separates the two runs. The leader
    // roll is the second draw (after the forward firepower draw); sweeping it over 0..99 counts the hits, so the
    // bonus shows as exactly five more hits.
    const CombatFixture t;
    const auto hits = [&](bool rear, int& casualties) {
        int count = 0;
        for (int k = 0; k < 100; ++k) {
            BattleModel model = meleePair(t, 9005, 501, 2000, 501, 2000);
            model.state.leaders.assign(1, LeaderState{});
            model.state.units[1].leaderIdx = 0;
            if (rear) makeRear(model.state);
            ScriptedRng rng({20, k});
            const AttackResult r = attack(model.state, t, rng);
            REQUIRE(r.ok);
            casualties = r.defenderCasualties;
            count += r.leadersCasualty;
        }
        return count;
    };
    int ordinaryCasualties = 0, rearCasualties = 0;
    const int ordinaryHits = hits(false, ordinaryCasualties);
    const int rearHits = hits(true, rearCasualties);
    REQUIRE(ordinaryCasualties == rearCasualties);
    REQUIRE(ordinaryHits > 0);
    CHECK(rearHits == ordinaryHits + 5);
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
    const auto predict = [&](const BattleState& st, bool coverRearState) {
        return predictBreakOutcome(st, 0, 1, t.unitTypes, t.weapons, t.terrFx, t.transFx, t.tileInfo, t.map,
                                   kBeginner, coverRearState);
    };
    int separatingMen = -1;
    for (int men = 100; men <= 800 && separatingMen < 0; men += 10) {
        const BattleModel model = setUp(men);
        if (predict(model.state, true) != predict(model.state, false)) separatingMen = men;
    }
    REQUIRE(separatingMen > 0);

    BattleModel model = setUp(separatingMen);
    const MoraleOutcome expected = predict(model.state, true);
    FixedRng rng(20);
    const AttackResult r = attack(model.state, t, rng);
    REQUIRE(r.ok);
    REQUIRE(r.dispatch == CombatDispatch::kRearAttack);
    CHECK(r.attackerSlotOutcome == static_cast<int>(expected));
}

TEST_CASE("resolveAttack: a rear melee's defender morale check uses the cover rear state (00463f20 under "
          "DAT_004ee810)",
          "[stage16][extraction]") {
    // The defender's own mode-0 shot at itself (the 00465420 hex total) reads Prepared cover when dug in, unless
    // the rear state is set. The attacker is smaller than the defender (strength ratio under 0.75) but carries the
    // stronger weapon; its men are searched for a size at which the post-shot morale check disagrees between the
    // two readings. The forward shot is replayed by hand on a copy, in resolveAttack's order, to find it.
    CombatFixture t;
    t.weapons = weaponsWithStrongMelee();
    const RuleTables tables = tablesOf(t);
    const auto setUp = [&](int attackerMen) {
        BattleModel model = meleePair(t, 9001, 507, attackerMen, 501, 3000);
        BattleState& st = model.state;
        BattleUnit& def = st.units[1];
        def.dugIn = true;
        def.stat10 = def.stat11 = 1;  // a refreshed stat9 well under the 1.15 threshold
        makeRear(st);
        return model;
    };
    const auto checkAfterShot = [&](int attackerMen, bool coverRearState) {
        BattleModel model = setUp(attackerMen);
        BattleState& st = model.state;
        FixedRng rng(20);
        const HandShot shot =
            forwardShotByHand(st, t, rng, forwardContext(/*rearAttack=*/true, /*coverRearState=*/true));
        applyTerrainStatDamage(st, 1, TerrainDamageClass::kDefend, t.unitTypes, t.map, t.tileInfo, t.terrFx,
                               t.transFx, kBeginnerNoLog);
        applyHotLeadStatDamage(st, 1, TerrainDamageClass::kDefend, shot.severity, kBeginnerNoLog);
        refreshUnitMorale(st, 1, tables);
        return moraleCheck(st, 1, 0, tables, kBeginner, coverRearState);
    };
    int separatingMen = -1;
    for (int men = 200; men <= 2000 && separatingMen < 0; men += 20)
        if (checkAfterShot(men, true) != checkAfterShot(men, false)) separatingMen = men;
    REQUIRE(separatingMen > 0);

    const MoraleOutcome expected = checkAfterShot(separatingMen, true);
    BattleModel model = setUp(separatingMen);
    FixedRng rng(20);
    const AttackResult r = attack(model.state, t, rng);
    REQUIRE(r.ok);
    REQUIRE(r.dispatch == CombatDispatch::kRearAttack);
    const CombatOutcomeKind expectedKind = expected == MoraleOutcome::kRout      ? CombatOutcomeKind::kRout
                                           : expected == MoraleOutcome::kRetreat ? CombatOutcomeKind::kRetreat
                                                                                 : CombatOutcomeKind::kNone;
    CHECK(r.defenderOutcomeKind == expectedKind);
}

TEST_CASE("resolveAttack: an ordinary melee attacker takes the return shot's hot-lead pair, then terrain, then "
          "today's exchange-2 re-roll of both (interim; T7 deletes the re-roll)",
          "[stage16][extraction]") {
    const CombatFixture t;
    BattleModel model = meleePair(t, 9001, 501, 2000, 501, 2000);
    FixedRng rng(20);
    const AttackResult r = attack(model.state, t, rng);
    REQUIRE(r.ok);
    REQUIRE(r.dispatch == CombatDispatch::kMelee);
    REQUIRE(r.exchanges == 2);
    std::vector<DecrementSource> attackerCalls;
    for (const DecrementRecord& rec : r.decrementLog)
        if (rec.unitIdx == 0) attackerCalls.push_back(rec.source);
    using enum DecrementSource;
    CHECK(attackerCalls == std::vector<DecrementSource>{kHotLead, kHotLead, kTerrain, kTerrain, kTerrain, kTerrain,
                                                        kHotLead, kHotLead});
}

TEST_CASE("resolveAttack: the melee predictor reads the attack's difficulty (00466190's arm inside 00464760)",
          "[stage16][extraction]") {
    // As the cover-state case: an attacker five times the defender's strength with a low stat9, the defender
    // carrying the stronger weapon. Difficulty 0 reads stat9 for term1, difficulty 1 the leader and stat10/11,
    // so a defender with stat10/11 of 1 outshoots the attacker only at difficulty 0. The defender's men are
    // searched for a size at which the two readings disagree.
    CombatFixture t;
    t.weapons = weaponsWithStrongMelee();
    const auto setUp = [&](int defenderMen) {
        BattleModel model = meleePair(t, 9001, 501, 3000, 507, defenderMen);
        model.state.units[0].stat9 = 30;
        model.state.units[1].stat10 = model.state.units[1].stat11 = 1;
        return model;
    };
    const auto predict = [&](const BattleState& st, int difficulty) {
        return predictBreakOutcome(st, 0, 1, t.unitTypes, t.weapons, t.terrFx, t.transFx, t.tileInfo, t.map,
                                   difficulty, false);
    };
    int separatingMen = -1;
    for (int men = 100; men <= 600 && separatingMen < 0; men += 10) {
        const BattleModel model = setUp(men);
        if (predict(model.state, 0) != predict(model.state, 1)) separatingMen = men;
    }
    REQUIRE(separatingMen > 0);
    for (const int difficulty : {0, 1}) {
        CAPTURE(difficulty);
        BattleModel model = setUp(separatingMen);
        const MoraleOutcome expected = predict(model.state, difficulty);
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
        FixedRng rng(20);
        const FirePowerContext fire{.coverMode = FirePowerCoverMode::kNaturalForMelee, .difficulty = difficulty};
        return forwardShotByHand(model.state, t, rng, fire).menLost;
    };
    REQUIRE(byHand(0) != byHand(1));
    for (const int difficulty : {0, 1}) {
        CAPTURE(difficulty);
        BattleModel model = rangedGrindModel(t);
        FixedRng rng(20);
        AttackOptions opts;
        opts.eligibility.difficulty = difficulty;
        const AttackResult r = resolveAttack(model.state, 0, 3, t.unitTypes, t.weapons, t.terrFx, t.transFx,
                                             t.tileInfo, t.map, rng, nullptr, opts);
        REQUIRE(r.ok);
        REQUIRE(r.dispatch == CombatDispatch::kRangedMutual);
        CHECK(r.defenderCasualties == byHand(difficulty));
    }
}
