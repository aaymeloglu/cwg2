// Stage 16 T5: exchange 1 of the two melee wrappers -- 00464330's pre-fire outcomes and the volleys.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "battle/battle_model.h"
#include "combat_test_util.h"
#include "rules/morale_history.h"
#include "rules/attack_steps.h"
#include "rules/fire_estimate.h"
#include "rules/attack_test_seam.h"
#include "rules/battle_state.h"
#include "rules/combat.h"
#include "rules/movement.h"
#include "rules/orders.h"  // weaponSupplyInfo
#include "rules/presentation.h"
#include "rules/retreat.h"
#include "rules/stat_roller.h"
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
    return resolveAttack(st, 0, kDefenderHex, {t.unitTypes, t.weapons, t.map, t.tileInfo, t.terrFx, t.transFx}, rng,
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

TEST_CASE("Two defenders: the attacker's fire splits x1.5 / x0.5 (48b127/48b168, 48c89d/48c8de); 0048aba0 then "
          "charges the second with the first's fraction (48b188)",
          "[stage16][volley]") {
    // The seam fixes AF, so each defender's loss is round(strength x 00462700(D[i], A0, round(AF x 1.5 or 0.5)))
    // on the state at the attacker's shot. 0048c510 fires first, so that is the setup state. 0048aba0 fires
    // after the defenders' volley and their terrain and supply pair: the attacker has its final men and every
    // decrement logged before the first hot-lead record on a defender has landed.
    const CombatFixture t;
    constexpr int kAf = 600;
    for (const bool rear : {false, true}) {
        CAPTURE(rear);
        BattleModel model = twoDefenderMelee(t, rear);
        BattleState atShot = model.state;
        AttackTestSeam seam;
        seam.attackerFirePower = {kAf};
        seam.noLeaderHit = true;
        AttackOptions opts;
        opts.testSeam = &seam;
        FixedRng rng(20);
        const AttackResult r = runMelee(model.state, t, rng, opts);
        REQUIRE(r.ok);
        REQUIRE(r.exchanges == 1);
        REQUIRE(r.defenderCount == 2);
        REQUIRE(r.defenderPreFireOutcome == std::array<int, 2>{0, 0});
        REQUIRE(r.attackerSlotOutcome == 0);
        if (!rear) {
            atShot.units[0].men = model.state.units[0].men;
            for (const DecrementRecord& rec : r.decrementLog) {
                if (rec.source == DecrementSource::kHotLead && rec.unitIdx != 0) break;
                BattleUnit& u = atShot.units[size_t(rec.unitIdx)];
                (rec.stat == 7 ? u.stat7 : u.stat8) = rec.after;
            }
        }
        const auto severityOf = [&](int defender, int amount) {
            return attackSeverity(atShot, defender, 0, amount, t.unitTypes, t.weapons, t.terrFx, t.transFx,
                                  t.tileInfo, t.map, SeverityInputs{.preparedCoverEligible = true});
        };
        const auto lossOf = [&](int defender, double severity) {
            const BattleUnit& d = atShot.units[size_t(defender)];
            const int strength = organizationStrength(d.stat7, d.stat8, d.men);
            const int loss = roundHalfAway(strength * severity);
            return loss == 0 && strength > 1 ? 1 : loss;
        };
        const double severity0 = severityOf(1, roundHalfAway(kAf * 1.5));
        const double severity1 = rear ? severityOf(2, roundHalfAway(kAf * 0.5)) : severity0;  // 48b188
        const int lost0 = 1000 - model.state.units[1].men;
        const int lost1 = 1000 - model.state.units[2].men;
        CHECK(lost0 == lossOf(1, severity0));
        CHECK(lost1 == lossOf(2, severity1));
        CHECK(lost0 != lossOf(1, severityOf(1, kAf)));  // the fixture separates x1.5 from x1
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
    // A weak attacker (CR 1 setup refreshes its stat9 to 33, #99: stat10/11 0 and a fifth of its original
    // men) five times the defender's strength, against a defender in line whose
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
        model.state.units[0].stat10 = model.state.units[0].stat11 = 0;
        model.state.units[0].origMen = 5 * model.state.units[0].men;
        model.state.units[1].attackedFromDir.fill(true);  // rear: 0048c510
        return model;
    };
    // CR 1 setup on both slots, then CR 0x1d on the defender, as before the ratchet.
    const auto ratchetState = [&](const BattleState& before) {
        BattleState st = stateAtSetup(before, tables, {1, 0, 1});
        REQUIRE(st.units[0].stat9 == 33);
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

TEST_CASE("The lifted attacker's cell -1 is the zero cell: .TMD row 0 over the all-zero template, elevation 0 "
          "(spec B7, Q15)",
          "[stage16][resolution]") {
    CombatFixture t;
    t.map.terrainMods.assign(1, TerrainMod{{5, 1, 2, 3, 4}});
    BattleModel model = healthyCombatModel(t, {{1000, 0, kAttackerHex, 9001, 501, 1000},
                                               {2000, 1, kDefenderHex, 9001, 501, 1000}});
    const BattleUnit& u = model.state.units[0];
    const auto at = [&](int TerrFxRow::*field, int weaponRange = 0) {
        return terrainEffectSum(u, t.unitTypes, t.map, t.tileInfo, t.terrFx, t.transFx, kLiftedHexId, field,
                                TerrainModContext{.weaponRange = weaponRange});
    };
    CHECK(at(&TerrFxRow::morale).resolved);
    CHECK(at(&TerrFxRow::morale).total == 5);
    CHECK(at(&TerrFxRow::move).total == 1);
    CHECK(at(&TerrFxRow::attack).total == 2);
    CHECK(at(&TerrFxRow::attack, 1).total == 0);
    CHECK(at(&TerrFxRow::coverNatural).total == 3);
    CHECK(at(&TerrFxRow::coverPrepared).total == 4);
    CHECK(at(&TerrFxRow::defendDamage8).total == 0);
    CHECK_FALSE(at(&TerrFxRow::morale).allRowsNonZero);
    CHECK(hexAt(t.map, kLiftedHexId) == nullptr);
}

TEST_CASE("004671a0 kind 6 rolls stat8 on 00466cf0: N = |H-Defend| + boost unhalved, N live draws, strict < p, "
          "floor 1 (R5)",
          "[stage16][resolution]") {
    CombatFixture t;
    {  // Grass, class 1, both formations, H-Defend (col 26) 14
        std::string tsv = kTerrFxHeader;
        for (const char* formation : {"0", "1"}) {
            std::vector<std::string> cells(29, "0");
            cells[0] = "1"; cells[1] = "Grass"; cells[2] = "1"; cells[3] = formation; cells[4] = "Grass";
            cells[6] = "1"; cells[9] = "3"; cells[11] = "1"; cells[26] = "14"; cells[27] = "Grass"; cells[28] = "Grass";
            for (size_t i = 0; i < cells.size(); ++i) tsv += (i ? "\t" : "") + cells[i];
            tsv += "\r\n";
        }
        t.terrFx = parseTerrFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TERRFX.TXT");
    }
    const RuleTables tables = tablesOf(t);
    BattleModel model = healthyCombatModel(t, {{2000, 1, kDefenderHex, 9001, 501, 1000}});
    model.state.units[0].stat8 = 40;
    DecrementLog log;
    ScriptedRng rng({0, 64, 65, 99});  // two successes at p 65, then 99 repeats (no more)
    rollRoutHealth(model.state, 0, tables, StatRollInputs{kBeginner, /*timeOfDayBonus=*/2, &log}, rng);
    REQUIRE(rng.calls.size() == 16);  // N = 14 + 2: every draw is live
    CHECK(model.state.units[0].stat8 == 38);
    CHECK(log == DecrementLog{{0, DecrementSource::kRoutHealth, 6, 8, 16, 65, 40, 38}});

    model.state.units[0].stat8 = 3;
    ScriptedRng hits({0});
    rollRoutHealth(model.state, 0, tables, kBeginnerNoLog, hits);
    CHECK(model.state.units[0].stat8 == 1);  // floored
}

TEST_CASE("The post-volley rout pass runs only when the attacker held: 00463df0 then stat7 <- 1 and the kind-6 "
          "roll; an attacker slot outcome of 1 skips it",
          "[stage16][resolution]") {
    // A weak defender (stat7 below 00463df0's breakpoint) against an attacker more than four times its strength:
    // 00463df0 routs it. The attacker's slot outcome is seeded from its +0xac (CR 1), so an outcome code of 1
    // (a quirk value) holds the slot at 1 and the pass does not run.
    const CombatFixture t;
    for (const int seed : {0, 1}) {
        CAPTURE(seed);
        BattleModel model = healthyCombatModel(t, {{1000, 0, kAttackerHex, 9001, 501, 5000},
                                                   {2000, 1, kDefenderHex, 9001, 501, 1000}});
        BattleState& st = model.state;
        standInLine(st.units[0]);
        standInLine(st.units[1]);
        st.units[1].stat7 = st.units[1].stat8 = 20;
        st.units[0].outcomeCode = seed;
        FixedRng rng(20);
        const AttackResult r = resolveAttack(st, 0, kDefenderHex,
                                             {t.unitTypes, t.weapons, t.map, t.tileInfo, t.terrFx, t.transFx},
                                             rng, nullptr);
        REQUIRE(r.ok);
        const bool rolled = std::any_of(r.decrementLog.begin(), r.decrementLog.end(), [](const DecrementRecord& d) {
            return d.source == DecrementSource::kRoutHealth;
        });
        CHECK(rolled == (seed == 0));
        if (seed == 0) {
            CHECK(r.defenderOutcomeKind == CombatOutcomeKind::kRout);
            CHECK(st.units[1].historyStat == -3 - 4);  // side term, then rout
            CHECK(st.units[0].historyStat == 7 + 4 + 3);  // rout check, win, advance
        }
    }
}

namespace {

AttackResult attackOnce(BattleState& st, const CombatFixture& t, const AttackOptions& opts = {}) {
    FixedRng rng(20);
    return resolveAttack(st, 0, kDefenderHex, {t.unitTypes, t.weapons, t.map, t.tileInfo, t.terrFx, t.transFx}, rng,
                         nullptr, opts);
}

// Attacker (index 0, in line, dug in) at 202 against one defender (index 1) at 203, rear or ordinary.
BattleModel decisionPair(const CombatFixture& t, bool rear) {
    BattleModel model = healthyCombatModel(t, {{1000, 0, kAttackerHex, 9001, 501, 3000},
                                               {2000, 1, kDefenderHex, 9001, 501, 3000}});
    standInLine(model.state.units[0]);
    standInLine(model.state.units[1]);
    model.state.units[0].dugIn = true;  // 9001 is infantry: the wrapper's entry clear runs (class not 3/7-10)
    if (rear) model.state.units[1].attackedFromDir.fill(true);
    return model;
}

}  // namespace

TEST_CASE("Spec B10 in both wrappers: a held attacker captures an emptied hex (owner byte, no VP of its own); "
          "on a held hex an ordinary melee relocates, a Charge re-places for exchange 2",
          "[stage16][decision]") {
    const CombatFixture t;
    for (const bool rear : {false, true}) {
        CAPTURE(rear);
        SECTION("capture: the defender breaks before the volleys (00464330: stat <= 1) and leaves; the attacker "
                "advances") {
            BattleModel model = decisionPair(t, rear);
            BattleState& st = model.state;
            st.units[1].stat8 = 1;  // not recomputed by CR 0x1d (stat9 is)
            st.vpOwner[kDefenderHex] = 1;
            const AttackResult r = attackOnce(st, t);
            REQUIRE(r.ok);
            REQUIRE(r.attackerSlotOutcome == 0);
            CHECK(r.captured);
            CHECK(st.units[0].hexId == kDefenderHex);
            CHECK(r.attackerFinalHexId == kDefenderHex);
            CHECK(st.unitsAt(kAttackerHex).empty());
            CHECK(st.vpOwner[kDefenderHex] == 0);  // 00497550 -> 00412950 stores the occupant's side
            CHECK_FALSE(st.units[0].dugIn);
            CHECK(r.exchanges == 1);
        }
        SECTION("held hex, no Charge: 00498990 keeps a lone attacker on its own hex") {
            BattleModel model = decisionPair(t, rear);
            BattleState& st = model.state;
            const AttackResult r = attackOnce(st, t);
            REQUIRE(r.ok);
            REQUIRE(r.attackerSlotOutcome == 0);
            REQUIRE_FALSE(st.unitsAt(kDefenderHex).empty());
            CHECK_FALSE(r.captured);
            CHECK(st.units[0].hexId == kAttackerHex);
            CHECK(r.attackerOutcomeKind == CombatOutcomeKind::kNone);
        }
    }
}

TEST_CASE("The attacker outcome block: 0048aba0 stores +0xac 2; 0048c510 stores the 48cd74 cell -- defender 0's "
          "men lost with two defenders, 0 (port bound) with one",
          "[stage16][decision]") {
    // The attacker's slot is seeded from its +0xac (CR 1) and the ratchet never lowers it, so a seed of 2 makes
    // the slot 2 in either wrapper.
    const CombatFixture t;
    SECTION("0048aba0") {
        BattleModel model = decisionPair(t, /*rear=*/false);
        model.state.units[0].outcomeCode = 2;
        const AttackResult r = attackOnce(model.state, t);
        REQUIRE(r.ok);
        CHECK(r.attackerSlotOutcome == 2);
        CHECK(model.state.units[0].outcomeCode == 2);
        CHECK(model.state.units[0].formation == 0);
        CHECK(r.attackerOutcomeKind == CombatOutcomeKind::kRout);
    }
    SECTION("0048c510, one defender: 0") {
        BattleModel model = decisionPair(t, /*rear=*/true);
        model.state.units[0].outcomeCode = 2;
        const AttackResult r = attackOnce(model.state, t);
        REQUIRE(r.ok);
        CHECK(model.state.units[0].outcomeCode == 0);
        CHECK(model.state.units[0].formation == 0);
        CHECK(r.attackerOutcomeKind == CombatOutcomeKind::kRout);  // the slot stays 2: the rout tail runs
    }
    SECTION("0048c510, two defenders: defender 0's men lost to the attacker's volley") {
        BattleModel model = healthyCombatModel(t, {{1000, 0, kAttackerHex, 9001, 501, 3000},
                                                   {2000, 1, kDefenderHex, 9001, 501, 1000},
                                                   {2001, 1, kDefenderHex, 9001, 501, 1000}});
        for (BattleUnit& u : model.state.units) standInLine(u);
        model.state.units[1].attackedFromDir.fill(true);
        model.state.units[0].outcomeCode = 2;
        const AttackResult r = attackOnce(model.state, t);
        REQUIRE(r.ok);
        REQUIRE(r.dispatch == CombatDispatch::kRearAttack);
        const int lost0 = 1000 - model.state.units[1].men;
        REQUIRE(lost0 > 0);
        CHECK(model.state.units[0].outcomeCode == lost0);
    }
}

TEST_CASE("Odd +0xac values (the 48cd74 quirk): 5 deletes the attacker at the wrapper tail; any other value "
          "relocates it with no tail and survives to seed the next attack",
          "[stage16][decision]") {
    const CombatFixture t;
    SECTION("5: off the board, men 0, no casualty tally (0046c670)") {
        BattleModel model = decisionPair(t, false);
        BattleState& st = model.state;
        st.units[0].outcomeCode = kOutcomeRemoved;
        const LossTotals before = st.losses;
        const int startMen = st.units[0].men;
        const AttackResult r = attackOnce(st, t);
        REQUIRE(r.ok);
        CHECK(st.units[0].men == 0);
        // #172 (plan choice 5, faithful): 004ae1d0 records the men it held at the delete, after the fire.
        CHECK(st.units[0].menAtRemoval == startMen - (r.attackerCasualties - r.attackerTrappedStrength));
        CHECK(st.units[0].menAtRemoval > 0);
        CHECK(st.unitsAt(kAttackerHex).empty());
        CHECK(r.attackerOutcomeKind == CombatOutcomeKind::kSurrenderDestroy);
        CHECK(st.losses.surrendered == before.surrendered);
    }
    SECTION("37: no tail (no supply loss, no facing clear), not routed, the value kept") {
        BattleModel model = decisionPair(t, false);
        BattleState& st = model.state;
        st.units[0].outcomeCode = 37;
        st.units[0].attackedFromDir[3] = true;
        const int supply = st.units[0].supply;
        const AttackResult r = attackOnce(st, t);
        REQUIRE(r.ok);
        CHECK(r.attackerSlotOutcome == 37);
        CHECK(r.attackerOutcomeKind == CombatOutcomeKind::kNone);
        CHECK(st.units[0].outcomeCode == 37);
        CHECK(st.units[0].hexId == kAttackerHex);
        CHECK(st.units[0].supply == supply - 1);  // only the exchange's flat -1
        CHECK(st.units[0].attackedFromDir[3]);
    }
}

TEST_CASE("Spec B10 rows 1 and 3: a broken attacker never captures an emptied hex; on a held hex an ordinary melee "
          "relocates through 00498990, which moves an attacker whose own (lifted) hex refuses it",
          "[stage16][decision][stage43]") {
    const CombatFixture t;
    SECTION("slot 1 (seeded): the defender leaves, yet no capture -- 00498990 withdraws the attacker") {
        BattleModel model = decisionPair(t, false);
        BattleState& st = model.state;
        st.units[0].outcomeCode = 1;
        st.units[1].stat8 = 1;  // breaks before the volleys and leaves (00464330)
        const int supply = st.units[0].supply;
        const AttackResult r = attackOnce(st, t);
        REQUIRE(r.ok);
        REQUIRE(st.unitsAt(kDefenderHex).empty());
        CHECK_FALSE(r.captured);
        CHECK(st.units[0].hexId == kAttackerHex);
        CHECK(r.attackerOutcomeKind == CombatOutcomeKind::kRetreat);
        CHECK(st.units[0].supply == std::max(0, supply - 1 - 2));  // the exchange's -1, then 498b6a's -2
        // #210: the 2 taken go to the Defender cell (498bac, counter 1), on the attacker's men after the fire.
        const WeaponSupplyInfo w = weaponSupplyInfo(st.units[0], t.weapons);
        REQUIRE(w.fullSupply > 0);
        const int taken = std::min(2, std::max(0, supply - 1));
        REQUIRE(taken > 0);
        CHECK(r.supplyCaptured[1] == w.supplyCost * st.units[0].men * taken / w.fullSupply);
    }
    SECTION("slot 0, held hex, own hex refusing the lifted attacker: step 2 moves it beside the defender") {
        CombatFixture blocked;
        setHexTerrain(hexRef(blocked.map, kAttackerHex), -1, blocked.tileInfo);  // unresolved: Flee refuses
        BattleModel model = decisionPair(blocked, false);
        BattleState& st = model.state;
        st.units[1].men = st.units[1].origMen = 600;  // a defender the attacker's predictor does not fear
        const AttackResult r = attackOnce(st, blocked);
        REQUIRE(r.ok);
        REQUIRE(r.attackerSlotOutcome == 0);
        REQUIRE_FALSE(st.unitsAt(kDefenderHex).empty());
        CHECK(st.units[0].hexId != kAttackerHex);
        CHECK(hexDistance(st.units[0].hexId, kDefenderHex) == 1);
        CHECK(r.attackerFinalHexId == st.units[0].hexId);
    }
}

namespace {

// A held Charge: a strong attacker (index 0, in line) against a defender that stands (99s) on a still-held hex.
BattleModel heldChargePair(const CombatFixture& t, bool rear, int attackerType = 9001) {
    BattleModel model = healthyCombatModel(t, {{1000, 0, kAttackerHex, attackerType, 501, 3000},
                                               {2000, 1, kDefenderHex, 9001, 501, 1500}});
    standInLine(model.state.units[0]);
    standInLine(model.state.units[1]);
    if (rear) model.state.units[1].attackedFromDir.fill(true);
    return model;
}

AttackOptions chargeOptions() {
    AttackOptions opts;
    opts.eligibility.charge = ChargeIntent::kAccepted;
    opts.chargeRolls = 0;
    return opts;
}

}  // namespace

TEST_CASE("Exchange 2 (spec B11): a held Charge on a still-held hex fights it in each wrapper, an ordinary melee "
          "never; it charges the attacker a second supply point and there is no third",
          "[stage16][exchange2]") {
    const CombatFixture t;
    for (const bool rear : {false, true}) {
        CAPTURE(rear);
        BattleModel charged = heldChargePair(t, rear);
        const AttackResult rc = attackOnce(charged.state, t, chargeOptions());
        REQUIRE(rc.ok);
        REQUIRE(rc.attackerSlotOutcome == 0);
        CHECK(rc.exchanges == 2);
        CHECK(rc.supplyCost == 2);
        CHECK(charged.state.units[0].supply == 8 - 2);
        int hotLeadOnAttacker = 0;
        for (const DecrementRecord& d : rc.decrementLog)
            if (d.unitIdx == 0 && d.source == DecrementSource::kHotLead) ++hotLeadOnAttacker;
        CHECK(hotLeadOnAttacker == 4);  // one defenders' volley pair per exchange: two exchanges, no third

        BattleModel plain = heldChargePair(t, rear);
        const AttackResult rp = attackOnce(plain.state, t);
        REQUIRE(rp.ok);
        CHECK(rp.exchanges == 1);
        CHECK(rp.supplyCost == 1);
    }
}

TEST_CASE("Exchange 2's attacker shot: x1.25 for a class-5 attacker in formation 0 (48bc1a / 48d3bb)",
          "[stage16][exchange2]") {
    // The seam fixes every amount, so a cavalry attacker mounted (formation 0) and dismounted (1) fire the
    // same; exchange 2's x1.25 for the mounted one is what separates their defenders' losses.
    const CombatFixture t;
    const auto run = [&](int attackerType, int formation) {
        BattleModel model = heldChargePair(t, false, attackerType);
        model.state.units[0].formation = formation;
        AttackTestSeam seam;
        seam.attackerFirePower = {2000, 2000};
        seam.defenderFirePower = {500, 500};
        seam.noLeaderHit = true;
        AttackOptions opts = chargeOptions();
        opts.testSeam = &seam;
        const AttackResult r = attackOnce(model.state, t, opts);
        REQUIRE(r.ok);
        REQUIRE(r.exchanges == 2);
        return r.defenderCasualties;
    };
    CHECK(run(9005, 0) > run(9005, 1));
}

namespace {
// A held Charge against two defenders on a still-held hex: D0 (index 1, 2500 men) stands on 99s; D1 (index 2) stands
// too unless `d1Breaks`, which leaves it few men and low stats so its 00464330 breaks it pre-fire (flagged).
BattleModel heldChargeTwoDefenders(const CombatFixture& t, bool rear, bool d1Breaks, int d0Men = 2500) {
    BattleModel model = healthyCombatModel(t, {{1000, 0, kAttackerHex, 9001, 501, 4000},
                                               {2000, 1, kDefenderHex, 9001, 501, d0Men},
                                               {2001, 1, kDefenderHex, 9001, 501, d1Breaks ? 200 : 1500}});
    for (BattleUnit& u : model.state.units) standInLine(u);
    if (d1Breaks) {
        BattleUnit& d1 = model.state.units[2];
        d1.stat7 = d1.stat8 = d1.stat9 = d1.stat10 = d1.stat11 = 10;
    }
    if (rear) model.state.units[1].attackedFromDir.fill(true);
    return model;
}

// The defenders' hot-lead N per shot, in shot order: exchange 1's D0, D1, then exchange 2's.
std::vector<std::pair<int, int>> defenderHotLeadN(const AttackResult& r) {
    std::vector<std::pair<int, int>> shots;  // (unit, N of the health record)
    for (const DecrementRecord& d : r.decrementLog)
        if (d.unitIdx != 0 && d.source == DecrementSource::kHotLead && d.stat == 8) shots.emplace_back(d.unitIdx, d.n);
    return shots;
}
}  // namespace

TEST_CASE("#125 DEVIATION: a melee defender's retreat check reads the attacker's real hex, not the lifted "
          "cell -1",
          "[stage16][stage32]") {
    // The two-defender fixture with its primary defender at 1500 men, in a plain melee: it holds against the
    // lifted attacker's zero cell (the original's read, AttackTestSeam::originalLiftedRetreatCheck) and breaks
    // against the attacker's real hex (the port's read). Pinned without game data; the oracle replay
    // (melee_oracle_test.cpp) pins it on the dumped attacks.
    const CombatFixture t;
    const auto primarySlot = [&](bool originalRead) {
        BattleModel model = heldChargeTwoDefenders(t, /*rear=*/false, /*d1Breaks=*/true, /*d0Men=*/1500);
        AttackTestSeam seam;
        seam.originalLiftedRetreatCheck = originalRead;
        AttackOptions opts;
        opts.testSeam = &seam;
        const AttackResult r = attackOnce(model.state, t, opts);
        REQUIRE(r.ok);
        REQUIRE(r.defenderPreFireOutcome[0] == 0);
        for (const BattleUnit& u : model.state.units) CHECK(u.hexId != kLiftedHexId);
        return r.defenderSlotOutcome[0];
    };
    CHECK(primarySlot(/*originalRead=*/true) == 0);
    CHECK(primarySlot(/*originalRead=*/false) != 0);
}

TEST_CASE("Two-defender exchange 2: D1 gets its own fraction in both wrappers (48b188 is exchange 1 only)",
          "[stage16][exchange2]") {
    // The hot-lead N is a function of the shot's fraction alone, so equal Ns mean an equal fraction.
    const CombatFixture t;
    for (const bool rear : {false, true}) {
        CAPTURE(rear);
        BattleModel model = heldChargeTwoDefenders(t, rear, /*d1Breaks=*/false);
        AttackTestSeam seam;
        seam.attackerFirePower = {600, 600};
        // Line defenders fire without the x1/3 (4656c0 needs formation 0, #456); held to what lets A0 stand.
        seam.defenderFirePower = {60, 60, 60, 60};
        seam.noLeaderHit = true;
        AttackOptions opts = chargeOptions();
        opts.testSeam = &seam;
        const AttackResult r = attackOnce(model.state, t, opts);
        REQUIRE(r.ok);
        REQUIRE(r.exchanges == 2);
        const auto shots = defenderHotLeadN(r);
        REQUIRE(shots.size() == 4);
        REQUIRE(shots[0].first == 1);
        REQUIRE(shots[1].first == 2);
        REQUIRE(shots[2].first == 1);
        REQUIRE(shots[3].first == 2);
        if (rear)
            CHECK(shots[1].second < shots[0].second);  // x0.5 against x1.5
        else
            CHECK(shots[1].second == shots[0].second);  // exchange 1: D0's fraction (48b188)
        CHECK(shots[3].second < shots[2].second);       // exchange 2: its own
    }
}

TEST_CASE("Two-defender exchange 2: a defender flagged in exchange 1 neither fires nor is shot in exchange 2 (B11), "
          "and only 0048aba0's exchange-2 tail counts its +0xcc (48dd0a skips it in 0048c510)",
          "[stage16][exchange2][stack328]") {
    const CombatFixture t;
    for (const bool rear : {false, true}) {
        CAPTURE(rear);
        const auto run = [&](bool charge) {
            BattleModel model = heldChargeTwoDefenders(t, rear, /*d1Breaks=*/true);
            AttackResult r = attackOnce(model.state, t, charge ? chargeOptions() : AttackOptions{});
            REQUIRE(r.ok);
            REQUIRE(r.defenderPreFireOutcome[0] == 0);
            REQUIRE(r.defenderPreFireOutcome[1] != 0);
            return std::pair{r, model.state.units[2]};
        };
        const auto [rc, d1Charged] = run(true);
        const auto [rp, d1Plain] = run(false);
        REQUIRE(rc.exchanges == 2);
        REQUIRE(rp.exchanges == 1);
        REQUIRE(d1Charged.men > 0);
        CHECK(rc.defenderOutAfterFirst == std::array<bool, 2>{false, true});
        REQUIRE(rp.defenderOutcomeKind == CombatOutcomeKind::kNone);
        REQUIRE(rp.defenderBreaks.size() == 1);
        CHECK(rp.defenderBreaks[0].unitIdx == 2);
        CHECK(rp.defenderBreaks[0].retreatHexId == d1Plain.hexId);
        REQUIRE_FALSE(rc.defenderBreaks.empty());
        CHECK(rc.defenderBreaks[0].unitIdx == 2);
        // Exchange 1 is the same with or without the Charge, so exchange 2 left D1 alone.
        CHECK(d1Charged.men == d1Plain.men);
        CHECK(d1Charged.stat7 == d1Plain.stat7);
        CHECK(d1Charged.stat8 == d1Plain.stat8);
        CHECK(d1Charged.hexId == d1Plain.hexId);
        int d1HotLead = 0, attackerHotLead = 0;
        for (const DecrementRecord& d : rc.decrementLog) {
            if (d.source != DecrementSource::kHotLead) continue;
            if (d.unitIdx == 2) ++d1HotLead;
            if (d.unitIdx == 0) ++attackerHotLead;
        }
        CHECK(d1HotLead == 2);         // exchange 1's pair only: not shot in exchange 2
        CHECK(attackerHotLead == 6);   // D0's and D1's shots in exchange 1, D0's alone in exchange 2
        CHECK(d1Plain.defensesThisTurn == 1);  // the one-exchange tail visits every slot
        CHECK(d1Charged.defensesThisTurn == (rear ? 0 : 1));
        // The +0xd4 step walks the same list (#140): 48c39d steps D1, 48dd58 skips it.
        CHECK(d1Plain.combatCounter == 2);
        CHECK(d1Charged.combatCounter == (rear ? 0 : 2));
    }
}

TEST_CASE("CR 0x18 (48c006) never fires in exchange 1: an attacker seeded at slot 2 runs one exchange and "
          "takes only the regular outcome terms in both wrappers",
          "[stage16][exchange2]") {
    // The slot is seeded from +0xac (2), so the held-attacker conjunct of the exchange-2 gate fails and
    // the outcome block runs once. CR 0x18 lives only in exchange 2; its positive case is below.
    const CombatFixture t;
    for (const bool rear : {false, true}) {
        CAPTURE(rear);
        BattleModel model = heldChargePair(t, rear);
        model.state.units[0].outcomeCode = 2;  // slot 2 from setup: no exchange 2, the outcome block runs once
        const AttackResult r = attackOnce(model.state, t, chargeOptions());
        REQUIRE(r.ok);
        CHECK(r.exchanges == 1);
        CHECK(model.state.units[0].historyStat == -4 - 2);  // rout and repulse, no CR 0x18
    }
}

TEST_CASE("The second gate (48c1d3 / 48db75) captures a hex the defender left during exchange 2",
          "[stage16][exchange2]") {
    // A weak-org attacker with the stronger weapon (507) against a smaller defender that stands through
    // exchange 1 and routs in exchange 2: the held attacker advances at the second gate.
    CombatFixture t;
    t.weapons.rows.push_back({"507", "0", "150", "150", "0", "8", "1", "", "", "", "", "", ""});
    BattleModel model = healthyCombatModel(t, {{1000, 0, kAttackerHex, 9001, 507, 2000},
                                               {2000, 1, kDefenderHex, 9001, 501, 440}});
    standInLine(model.state.units[0]);
    standInLine(model.state.units[1]);
    BattleUnit& a = model.state.units[0];
    a.stat7 = a.stat8 = 50;
    a.stat10 = a.stat11 = 1;
    const AttackResult r = attackOnce(model.state, t, chargeOptions());
    REQUIRE(r.ok);
    REQUIRE(r.exchanges == 2);
    CHECK(r.attackerSlotOutcome == 0);
    CHECK(r.captured);
    CHECK(model.state.units[0].hexId == kDefenderHex);
    CHECK(model.state.vpOwner[kDefenderHex] == 0);
}

TEST_CASE("Exchange 2 fires 00465830 (H, the HandtoHand column); exchange 1 fires 004654d0 (F, Power)",
          "[stage16][exchange2]") {
    // Power 0 and HandtoHand 50 on both sides: an F shot costs only the casualty floor of one man, an H shot
    // real losses. A plain melee (exchange 1 only) leaves the defender one man down; the held Charge's
    // exchange 2 adds its H losses.
    CombatFixture t;
    for (const char* col : {"Power"}) t.weapons.rows[0][size_t(findColumn(t.weapons, col))] = "0";
    const auto defenderLoss = [&](bool charge) {
        BattleModel model = heldChargePair(t, false);
        const AttackResult r = attackOnce(model.state, t, charge ? chargeOptions() : AttackOptions{});
        REQUIRE(r.ok);
        REQUIRE(r.exchanges == (charge ? 2 : 1));
        return r.defenderCasualties;
    };
    CHECK(defenderLoss(false) == 1);
    CHECK(defenderLoss(true) > 2);
}

namespace {
// Grass, class 1, both formations, Flee 3, Rest 1, with the given H-Attack (col 24) and H-Defend (col 26).
TerrFxTable grassWithDamage(int hAttack, int hDefend) {
    std::string tsv = kTerrFxHeader;
    for (const char* formation : {"0", "1"}) {
        std::vector<std::string> cells(29, "0");
        cells[0] = "1"; cells[1] = "Grass"; cells[2] = "1"; cells[3] = formation; cells[4] = "Grass";
        cells[6] = "1"; cells[9] = "3"; cells[11] = "1"; cells[12] = "6"; cells[13] = "2"; cells[16] = "3";
        cells[24] = std::to_string(hAttack); cells[26] = std::to_string(hDefend); cells[27] = "Grass"; cells[28] = "Grass";
        for (size_t i = 0; i < cells.size(); ++i) tsv += (i ? "\t" : "") + cells[i];
        tsv += "\r\n";
    }
    return parseTerrFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TERRFX.TXT");
}
}  // namespace

TEST_CASE("The melee tails refresh stat9 at the final stats: CR 0x1d on each unflagged defender (496e4b skips the "
          "flagged), then CR 0x1c on the attacker (48b726/48b743, 48d0be/48d0db; audit F1)",
          "[stage16][resolution]") {
    // H-Attack / H-Defend 60: the terrain pairs take many points off stat8, so a stat9 not refreshed at the
    // tail visibly lags the final stats.
    CombatFixture t;
    t.terrFx = grassWithDamage(/*hAttack=*/60, /*hDefend=*/60);
    const RuleTables tables = tablesOf(t);
    for (const bool rear : {false, true}) {
        CAPTURE(rear);
        BattleModel model = heldChargeTwoDefenders(t, rear, /*d1Breaks=*/true);
        const AttackResult r = attackOnce(model.state, t);
        REQUIRE(r.ok);
        REQUIRE(r.exchanges == 1);
        REQUIRE(r.defenderPreFireOutcome[0] == 0);
        REQUIRE(r.defenderPreFireOutcome[1] != 0);
        const auto refreshed = [&](int idx) {
            BattleState copy = model.state;
            return refreshUnitMorale(copy, idx, tables);
        };
        const BattleState& st = model.state;
        // The attacker's terrain pair, and in 0048c510 the defenders' too, comes after the last in-attack refresh.
        CHECK(st.units[0].stat9 == refreshed(0));
        CHECK(st.units[1].stat9 == refreshed(1));
        // The flagged D1 retreated: 00498be0's found branch refreshed it at its new hex, so the 496e4b skip is
        // not visible here. A flagged defender ends found (refreshed there) or trapped (0 men, skipped), so
        // the skip has no observable effect in the port; it is kept for fidelity.
    }
}

TEST_CASE("00462190 weighs every defender slot's men by its own final slot outcome (462390..46240e; audit F6)",
          "[stage16][resolution]") {
    const CombatFixture t;
    for (const bool rear : {false, true}) {
        CAPTURE(rear);
        BattleModel model = heldChargeTwoDefenders(t, rear, /*d1Breaks=*/true);
        const BattleState before = model.state;
        const AttackResult r = attackOnce(model.state, t);
        REQUIRE(r.ok);
        const BattleState& st = model.state;
        REQUIRE(r.defenderSlotOutcome[0] == 0);
        REQUIRE(r.defenderSlotOutcome[1] != 0);
        REQUIRE(st.units[2].men > 0);
        const auto ratio = [&](int idx) {
            const BattleUnit& u = st.units[size_t(idx)];
            return CasualtyRatioInput{u.origMen, u.men, before.units[size_t(idx)].men - u.men};
        };
        const auto slot = [&](int i) {
            return DefenderOutcomeInput{st.units[size_t(i + 1)].men, meleeSlotOutcomeKind(r.defenderSlotOutcome[i])};
        };
        const auto morale = [&](const std::vector<DefenderOutcomeInput>& outcomes) {
            return comboMoraleAndVp(st.units[0].men, meleeSlotOutcomeKind(r.attackerSlotOutcome), outcomes,
                                    ratio(0), {ratio(1), ratio(2)});
        };
        const MoraleDelta both = morale({slot(0), slot(1)});
        REQUIRE(both.defenderDelta != morale({slot(0)}).defenderDelta);  // D1's term is not zero here
        CHECK(r.defenderMoraleChange == both.defenderDelta);
        CHECK(r.attackerMoraleChange == both.attackerPoolDelta);
    }
}

TEST_CASE("00462190 reads each unit's men before the port's early removal: a trapped defender (melee and ranged) "
          "and the 48cd74-deleted attacker (records copied at 48b70e / 48d0a6, before the tail's 0046c670)",
          "[stage16][resolution]") {
    // The expected deltas are recomputed with the men the original still holds: start men minus this
    // attack's casualties. A zero there (the port's early removal) would change the deltas.
    const auto expect = [](const BattleState& before, const BattleState& st, const AttackResult& r, int att, int def,
                           CombatOutcomeKind attackerKind, CombatOutcomeKind defenderKind) {
        // Shot losses only: the totals also hold 0048f7a0's trapped-strength add (#93).
        const int attMen = before.units[size_t(att)].men - (r.attackerCasualties - r.attackerTrappedStrength);
        const int defMen = before.units[size_t(def)].men - (r.defenderCasualties - r.defenderTrappedStrength);
        const auto with = [&](int a, int d) {
            return comboMoraleAndVp(a, attackerKind, {{d, defenderKind}},
                                    {st.units[size_t(att)].origMen, a, r.attackerCasualties - r.attackerTrappedStrength},
                                    {{st.units[size_t(def)].origMen, d, r.defenderCasualties - r.defenderTrappedStrength}});
        };
        return std::tuple{with(attMen, defMen), with(st.units[size_t(att)].men, st.units[size_t(def)].men)};
    };
    SECTION("melee: a trapped defender") {
        CombatFixture t;
        BattleModel model = healthyCombatModel(t, {{1000, 0, kAttackerHex, 9001, 501, 4000},
                                                   {2000, 1, kDefenderHex, 9001, 501, 200}});
        for (BattleUnit& u : model.state.units) standInLine(u);
        BattleUnit& d = model.state.units[1];
        d.stat7 = d.stat8 = d.stat9 = d.stat10 = d.stat11 = 10;
        for (auto& h : t.map.hexes) setHexTerrain(h, -1, t.tileInfo);
        setHexTerrain(hexRef(t.map, kAttackerHex), 1, t.tileInfo);
        setHexTerrain(hexRef(t.map, kDefenderHex), 1, t.tileInfo);
        const BattleState before = model.state;
        const AttackResult r = attackOnce(model.state, t);
        REQUIRE(r.ok);
        REQUIRE(r.defenderTrappedDestroyed);
        REQUIRE(r.defenderSlotOutcome[0] == 5);
        CHECK(r.retreatMoves.empty());  // #235: trapped, so no 0044d710 move and no Rout voice
        const auto [held, zeroed] = expect(before, model.state, r, 0, 1, meleeSlotOutcomeKind(r.attackerSlotOutcome),
                                           CombatOutcomeKind::kSurrenderDestroy);
        REQUIRE(held.defenderDelta != zeroed.defenderDelta);
        CHECK(r.defenderMoraleChange == held.defenderDelta);
        CHECK(r.attackerMoraleChange == held.attackerPoolDelta);
    }
    SECTION("ranged: a trapped defender") {
        CombatFixture t;
        BattleModel model = healthyCombatModel(t, {{1000, 0, kAttackerHex, 9001, 505, 4000},
                                                   {2000, 1, kDefenderHex, 9001, 501, 200}});
        for (BattleUnit& u : model.state.units) standInLine(u);
        BattleUnit& d = model.state.units[1];
        d.stat7 = d.stat8 = d.stat9 = d.stat10 = d.stat11 = 10;
        for (auto& h : t.map.hexes) setHexTerrain(h, -1, t.tileInfo);
        setHexTerrain(hexRef(t.map, kAttackerHex), 1, t.tileInfo);
        setHexTerrain(hexRef(t.map, kDefenderHex), 1, t.tileInfo);
        const BattleState before = model.state;
        const AttackResult r = attackOnce(model.state, t);
        REQUIRE(r.ok);
        REQUIRE_FALSE(isMeleeDispatch(r.dispatch));
        REQUIRE(r.defenderTrappedDestroyed);
        const auto [held, zeroed] =
            expect(before, model.state, r, 0, 1, r.attackerOutcomeKind, r.defenderOutcomeKind);
        REQUIRE(held.defenderDelta != zeroed.defenderDelta);
        CHECK(r.defenderMoraleChange == held.defenderDelta);
        CHECK(r.attackerMoraleChange == held.attackerPoolDelta);
    }
    SECTION("melee: the attacker deleted for +0xac 5 (48d20a after 00462190 at 48d0a6)") {
        const CombatFixture t;
        BattleModel model = decisionPair(t, false);
        model.state.units[0].outcomeCode = kOutcomeRemoved;
        const BattleState before = model.state;
        const AttackResult r = attackOnce(model.state, t);
        REQUIRE(r.ok);
        REQUIRE(model.state.units[0].men == 0);
        REQUIRE(r.attackerSlotOutcome == 5);
        const auto [held, zeroed] = expect(before, model.state, r, 0, 1, CombatOutcomeKind::kSurrenderDestroy,
                                           meleeSlotOutcomeKind(r.defenderSlotOutcome[0]));
        REQUIRE(held.defenderDelta != zeroed.defenderDelta);
        CHECK(r.defenderMoraleChange == held.defenderDelta);
        CHECK(r.attackerMoraleChange == held.attackerPoolDelta);
    }
}

TEST_CASE("CR 0x18 at 48c006: an attacker held in exchange 1 whose health exchange 1's terrain pair floors is "
          "routed by exchange 2's ratchet: -3 history in 0048aba0 (clamped at -20), none in 0048c510",
          "[stage16][exchange2]") {
    // H-Attack 60: the attacker's kind-4 health roll (N 30, f = 19) runs after exchange 1's ratchet, taking
    // stat8 from 25 to the floor before exchange 2's ratchet, whose stat < 2 escape (00464760) routs it.
    CombatFixture t;
    t.terrFx = grassWithDamage(/*hAttack=*/60, /*hDefend=*/0);
    t.weapons.rows.push_back({"507", "0", "150", "150", "0", "8", "1", "", "", "", "", "", ""});
    for (const auto& [rear, history, expected] : {std::tuple{false, 0, -3}, std::tuple{false, -19, -20},
                                                  std::tuple{true, 0, 0}, std::tuple{true, -19, -19}}) {
        CAPTURE(rear, history);
        // The attacker stands in exchange 1 on its attack number (a 99s leader lifts it over 1.2); the defender,
        // carrying the stronger weapon, stands on its support ratios.
        BattleModel model = healthyCombatModel(t, {{1000, 0, kAttackerHex, 9001, 501, 3000},
                                                   {2000, 1, kDefenderHex, 9001, 507, 1500}});
        standInLine(model.state.units[0]);
        standInLine(model.state.units[1]);
        if (rear) model.state.units[1].attackedFromDir.fill(true);
        LeaderState leader;
        leader.u6 = leader.u7 = leader.u8 = 99;
        model.state.leaders.push_back(leader);
        BattleUnit& a = model.state.units[0];
        a.leaderIdx = 0;
        a.stat8 = 25;
        a.historyStat = history;
        const AttackResult r = attackOnce(model.state, t, chargeOptions());
        REQUIRE(r.ok);
        REQUIRE(r.exchanges == 2);
        REQUIRE(r.attackerSlotOutcome == 2);
        CHECK(model.state.units[0].outcomeCode == 2);  // exchange 2 stores the slot in both wrappers
        CHECK(model.state.units[0].historyStat == expected - 4 - 2);  // then rout and repulse
    }
}

TEST_CASE("The Charge credit lands before CR 0x18's clamp: unit zero charging from history 15 with 5 rolls and "
          "routed in exchange 2 reaches 15 before the outcome terms (0044d2b0 44d383 before 44d3c2; 48c006; #105)",
          "[stage28][charge-credit-order]") {
    // The CR 0x18 fixture above, with the attacker (unit zero, so the credited unit) at history 15 and a
    // 5-roll Charge. Credited first: clamp(15 + 5 - 3, -20, 15) = 15. Credited after the exchange:
    // clamp(15 - 3) + 5 = 17.
    CombatFixture t;
    t.terrFx = grassWithDamage(/*hAttack=*/60, /*hDefend=*/0);
    t.weapons.rows.push_back({"507", "0", "150", "150", "0", "8", "1", "", "", "", "", "", ""});
    BattleModel model = healthyCombatModel(t, {{1000, 0, kAttackerHex, 9001, 501, 3000},
                                               {2000, 1, kDefenderHex, 9001, 507, 1500}});
    standInLine(model.state.units[0]);
    standInLine(model.state.units[1]);
    LeaderState leader;
    leader.u6 = leader.u7 = leader.u8 = 99;
    model.state.leaders.push_back(leader);
    BattleUnit& a = model.state.units[0];
    a.leaderIdx = 0;
    a.stat8 = 25;
    a.historyStat = 15;
    model.state.moralePool[0] = 100000;
    AttackOptions opts = chargeOptions();
    opts.chargeRolls = 5;
    const AttackResult r = attackOnce(model.state, t, opts);
    REQUIRE(r.ok);
    REQUIRE(r.charged);
    REQUIRE(r.dispatch == CombatDispatch::kMelee);
    REQUIRE(r.exchanges == 2);
    REQUIRE(r.attackerSlotOutcome == 2);
    CHECK(model.state.units[0].historyStat == 15 - 4 - 2);  // then rout and repulse
}

namespace {
// #64's board: D0 (index 1, 2500 men) and D1 (index 2: 400 men, stats 94) both hold before the fire, and
// exchange 1's fire takes D1 under its threshold. Every hex but the attacker's and the target is unresolved,
// so D1's exchange-1 resolution traps it while D0 holds the hex and a Charge goes on.
BattleModel trappedInExchangeOneBoard(CombatFixture& t) {
    for (int col = 0; col < 6; ++col)
        for (int row = 0; row < 6; ++row) {
            const int h = hexIdOf(col, row);
            if (h != kAttackerHex && h != kDefenderHex) setHexTerrain(hexRef(t.map, h), -1, t.tileInfo);
        }
    // Weapon 511 is 501 at a third of the power: the line defenders fire without the x1/3 (4656c0 needs a
    // formation-0 shooter, #456), and the attacker has to stand through exchange 1.
    t.weapons.rows.push_back({"511", "0", "17", "17", "0", "8", "1", "", "", "", "", "", ""});
    BattleModel model = healthyCombatModel(t, {{1000, 0, kAttackerHex, 9001, 501, 4000},
                                               {2000, 1, kDefenderHex, 9001, 511, 2500},
                                               {2001, 1, kDefenderHex, 9001, 511, 400}});
    for (BattleUnit& u : model.state.units) standInLine(u);
    BattleUnit& d1 = model.state.units[2];
    d1.stat7 = d1.stat8 = d1.stat10 = d1.stat11 = 94;
    return model;
}
}  // namespace

TEST_CASE("#64 Two-defender exchange 2: a defender trapped in exchange 1 sits out -- it neither fires nor is shot "
          "nor pays supply, is not placed back, and the tail deletes it (DEVIATION: the original keeps its men, 498cc1..498e53)",
          "[stage24][exchange2]") {
    // D0 (index 1, 2500 men: 1500 broke once its check read the attacker's real hex, #125) and D1 (index 2:
    // 400 men, stats 94 but morale 99) both hold before the fire; exchange 1's
    // fire takes D1 under its threshold. Every hex but the attacker's and the target is unresolved, so D1's
    // exchange-1 resolution traps it while D0 holds the hex and the Charge goes on. In the original D1 is unflagged, so exchange 2 has it fire at full men (48b94a / 48d6a5), take fire
    // and be resolved again; a slot 2 there overwrites +0xac 5 (48c15c / 48dafc) and a found hex places it
    // back undeleted (re/notes/combat.md "Stage 16 T4 port bounds"). Ported as intended: a trapped unit is gone.
    const auto run = [](bool charge) {
        CombatFixture t;
        BattleModel model = trappedInExchangeOneBoard(t);
        const AttackResult r = attackOnce(model.state, t, charge ? chargeOptions() : AttackOptions{});
        REQUIRE(r.ok);
        REQUIRE(r.defenderPreFireOutcome[0] == 0);
        REQUIRE(r.defenderPreFireOutcome[1] == 0);
        int d1HotLead = 0;
        for (const DecrementRecord& d : r.decrementLog)
            if (d.unitIdx == 2 && d.source == DecrementSource::kHotLead) ++d1HotLead;
        return std::tuple{r, d1HotLead, model.state};
    };
    const auto [chargeResult, chargeHotLead, charged] = run(true);
    const auto [plainResult, plainHotLead, plain] = run(false);
    REQUIRE(chargeResult.exchanges == 2);
    REQUIRE(plainResult.exchanges == 1);
    for (const BattleState* st : {&charged, &plain}) {
        const BattleUnit& d1 = st->units[2];
        CHECK(d1.outcomeCode == kOutcomeRemoved);
        CHECK(d1.men == 0);
        CHECK(d1.hexId == kDefenderHex);  // not placed back
        CHECK(st->removalsPendingThisAttack.empty());
        CHECK(st->removedFromRoster(d1));  // the tail deleted it
        const std::vector<int>& left = st->unitsAt(kDefenderHex);
        CHECK(std::find(left.begin(), left.end(), 2) == left.end());
    }
    // Exchange 2 left D1 as exchange 1 did: no hot lead, no stat change. (D0 is trapped in exchange 2 and
    // the attacker takes the hex; D0's tally is the only one exchange 2 adds.)
    CHECK(chargeHotLead == plainHotLead);
    CHECK(charged.units[2].stat7 == plain.units[2].stat7);
    CHECK(charged.units[2].stat8 == plain.units[2].stat8);
    CHECK(charged.units[2].stat9 == plain.units[2].stat9);
    // ... and it sat out: exchange 2's only defender supply is D0's, and D1 fired nothing at the attacker.
    CHECK(chargeResult.defenderSupplyCost == plainResult.defenderSupplyCost + 1);
    CHECK(charged.units[2].supply == plain.units[2].supply);
}

namespace {
// Stage 44: the #64 board with 204 open, D0 (index 1) led by a 99 leader so it holds, and D1 (index 2, 400 men,
// stats 93: pre-fire 0) in march formation, whose TERRFX row alone carries O-/H-Defend `defendDamage`. At 150
// exchange 1's terrain pair takes D1's stat7 and stat8 under 2, so its check routs it (slot 2) after the broke
// flags are written; 00498be0 moves it to 204, its flee target, and 00497760 early-deletes it (497855).
BattleModel earlyDeleteBoard(CombatFixture& t, int defendDamage = 150) {
    std::string tsv = kTerrFxHeader;
    for (const char* formation : {"0", "1"}) {
        std::vector<std::string> cells(29, "0");
        cells[0] = "1"; cells[1] = "Grass"; cells[2] = "1"; cells[3] = formation; cells[4] = "Grass";
        cells[6] = "1"; cells[9] = "3"; cells[11] = "1"; cells[12] = "6"; cells[13] = "2"; cells[16] = "3";
        if (std::string(formation) == "0") cells[25] = cells[26] = std::to_string(defendDamage);  // O-/H-Defend
        cells[27] = "Grass"; cells[28] = "Grass";
        for (size_t i = 0; i < cells.size(); ++i) tsv += (i ? "\t" : "") + cells[i];
        tsv += "\r\n";
    }
    t.terrFx = parseTerrFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TERRFX.TXT");
    const size_t costCol = t.weapons.header.size();  // "Weapon Cost" 7: 497829's capture is visible
    t.weapons.header.push_back("Weapon Cost");
    for (auto& row : t.weapons.rows) {
        row.resize(costCol);
        row.push_back("7");
    }
    for (int col = 0; col < 6; ++col)
        for (int row = 0; row < 6; ++row) {
            const int h = hexIdOf(col, row);
            if (h != kAttackerHex && h != kDefenderHex && h != 204) setHexTerrain(hexRef(t.map, h), -1, t.tileInfo);
        }
    BattleModel model = healthyCombatModel(t, {{1000, 0, kAttackerHex, 9001, 501, 4000},
                                               {2000, 1, kDefenderHex, 9001, 501, 2500},
                                               {2001, 1, kDefenderHex, 9001, 501, 400}});
    for (BattleUnit& u : model.state.units) standInLine(u);
    LeaderState leader;
    leader.u6 = leader.u7 = leader.u8 = 99;
    model.state.leaders.push_back(leader);
    model.state.units[1].leaderIdx = int(model.state.leaders.size()) - 1;
    BattleUnit& d1 = model.state.units[2];
    d1.stat7 = d1.stat8 = d1.stat10 = d1.stat11 = 93;
    d1.formation = 0;
    d1.fleeMode = 2;
    d1.fleeTargetHexId = 204;
    model.state.aiControlled = {true, false};  // [0x4ed15c]: the human side is D1's, so notice 255 shows
    return model;
}
}  // namespace

TEST_CASE("00497760's early delete of a melee defender in exchange 1: the slot sits out a Charge's exchange 2 and "
          "leaves the roster at the tail (DEVIATION #224)",
          "[stage44][exchange2]") {
    const auto run = [](bool charge, int fleeMode = 2) {
        CombatFixture t;
        BattleModel model = earlyDeleteBoard(t);
        model.state.units[2].fleeMode = fleeMode;
        AttackTestSeam seam;
        seam.attackerFirePower = {2000};
        seam.defenderFirePower = {0, 0, 0, 0};
        seam.noLeaderHit = true;
        AttackOptions opts = charge ? chargeOptions() : AttackOptions{};
        opts.testSeam = &seam;
        const AttackResult r = attackOnce(model.state, t, opts);
        REQUIRE(r.ok);
        REQUIRE(r.defenderPreFireOutcome[1] == 0);  // unflagged before the fire
        return std::pair{r, model.state};
    };
    const auto [chargeResult, charged] = run(true);
    const auto [plainResult, plain] = run(false);
    // The same exchange with flee mode 0: D1 routs and flees in place (no path) instead.
    const auto [stayedResult, stayed] = run(false, 0);
    REQUIRE(stayedResult.routFlights.size() == 1);
    REQUIRE(stayedResult.routFlights[0].exit == RoutExit::kFled);
    REQUIRE(chargeResult.exchanges == 2);
    REQUIRE(plainResult.exchanges == 1);
    for (const auto* rs : {&chargeResult, &plainResult}) {
        const AttackResult& r = *rs;
        REQUIRE(r.routFlights.size() == 1);
        CHECK(r.routFlights[0].unitIdx == 2);
        CHECK(r.routFlights[0].exit == RoutExit::kEarlyDelete);
        CHECK(r.routFlights[0].fromHexId == 204);
        REQUIRE(r.routNotices.size() == 1);
        CHECK(r.routNotices[0].bodyStringId == kRoutEarlyDeleteId);
        CHECK(r.routNotices[0].titleStringId == kNoticeTitleId);
        CHECK(r.routNotices[0].side == 1);
        REQUIRE_FALSE(r.defenderBreaks.empty());
        const auto& broken = r.defenderBreaks.front();
        REQUIRE(broken.unitIdx == 2);
        CHECK(broken.retreatMovesEnd == 1);
        CHECK(broken.routFlightsEnd == 1);
        CHECK(broken.routNoticesEnd == 1);
        CHECK(r.defenderSlotOutcome[1] == 2);  // the slot stays 2: exchange 2 never re-resolves it
        CHECK_FALSE(r.defenderDestroyed);      // nobody was trapped or shot to 0
    }
    for (const BattleState* st : {&charged, &plain}) {
        REQUIRE(st->units.size() == 3);  // no slot shifted
        const BattleUnit& d1 = st->units[2];
        CHECK(d1.outcomeCode == kOutcomeRemoved);
        CHECK(d1.men == 0);
        CHECK(d1.hexId == 204);
        CHECK(st->removalsPendingThisAttack.empty());
        CHECK(st->removedFromRoster(d1));
        CHECK(st->units[1].hexId == kDefenderHex);  // D0 held
        CHECK(st->units[1].outcomeCode == 0);
    }
    // 497829: on top of the fire's captures, Weapon Cost 7 x trunc(men / 8) to side 0, on D1's men at the call.
    const int menAtCall = stayed.units[2].men;
    REQUIRE(menAtCall > 0);
    CHECK(plain.losses.weaponCostCaptured[0] - stayed.losses.weaponCostCaptured[0] == 7 * (menAtCall / 8));
    // It sat out exchange 2: no supply, so exchange 2's only defender supply is D0's.
    CHECK(chargeResult.defenderSupplyCost == plainResult.defenderSupplyCost + 1);
    CHECK(charged.units[2].supply == plain.units[2].supply);
}

TEST_CASE("00497760's early delete of a melee defender in exchange 2 writes no broke flag: 0048c510's exchange-2 "
          "tail still steps the removed slot (48dd0a), and it leaves the roster at the tail (DEVIATION #224)",
          "[stage44][exchange2]") {
    // The board at O-/H-Defend 100 with D1 under D0's 99 leader: it holds exchange 1 (stat7/8 53/46) and only
    // the Charge's exchange 2 takes them under 2, routing it from 203 to 204 and the early delete.
    for (const bool charge : {false, true}) {
        CAPTURE(charge);
        CombatFixture t;
        BattleModel model = earlyDeleteBoard(t, /*defendDamage=*/100);
        model.state.units[2].leaderIdx = model.state.units[1].leaderIdx;
        model.state.units[1].attackedFromDir.fill(true);  // 0048c510
        AttackTestSeam seam;
        seam.attackerFirePower = {2000};
        seam.defenderFirePower = {0, 0, 0, 0};
        seam.noLeaderHit = true;
        AttackOptions opts = charge ? chargeOptions() : AttackOptions{};
        opts.testSeam = &seam;
        const AttackResult r = attackOnce(model.state, t, opts);
        REQUIRE(r.ok);
        REQUIRE(r.dispatch == CombatDispatch::kRearAttack);
        REQUIRE(r.defenderPreFireOutcome[1] == 0);
        const BattleState& st = model.state;
        const BattleUnit& d1 = st.units[2];
        CHECK(d1.combatCounter == 2);  // exchange 1's tail, or 48dd0a's list with D1 unflagged
        if (!charge) {
            REQUIRE(r.exchanges == 1);
            CHECK(r.routFlights.empty());  // exchange 1 alone: D1 holds at 203
            CHECK(d1.hexId == kDefenderHex);
            CHECK(r.defenderSlotOutcome[1] == 0);
            continue;
        }
        REQUIRE(r.exchanges == 2);
        REQUIRE(r.routFlights.size() == 1);
        CHECK(r.routFlights[0].unitIdx == 2);
        CHECK(r.routFlights[0].exit == RoutExit::kEarlyDelete);
        CHECK(r.routFlights[0].fromHexId == 204);
        REQUIRE(r.routNotices.size() == 1);
        CHECK(r.routNotices[0].bodyStringId == kRoutEarlyDeleteId);
        CHECK(r.defenderSlotOutcome[1] == 2);
        REQUIRE(st.units.size() == 3);
        CHECK(d1.outcomeCode == kOutcomeRemoved);
        CHECK(d1.men == 0);
        CHECK(st.removalsPendingThisAttack.empty());
        CHECK(st.removedFromRoster(d1));
        CHECK(st.units[1].hexId == kDefenderHex);
        CHECK(st.units[0].combatCounter == 2);
    }
}

TEST_CASE("decideAfterExchange records a melee attacker's 00497760 run: the attacker seeded at slot 2 flees "
          "once, in both wrappers",
          "[stage44]") {
    const CombatFixture t;
    for (const bool rear : {false, true}) {
        CAPTURE(rear);
        BattleModel model = decisionPair(t, rear);
        model.state.units[0].outcomeCode = 2;
        const AttackResult r = attackOnce(model.state, t);
        REQUIRE(r.ok);
        REQUIRE(r.attackerOutcomeKind == CombatOutcomeKind::kRout);
        REQUIRE(r.routFlights.size() == 1);
        CHECK(r.routFlights[0].unitIdx == 0);
        CHECK(r.routFlights[0].exit == RoutExit::kFled);
        CHECK(r.routFlights[0].fromHexId == kAttackerHex);
    }
}

TEST_CASE("#64 and the +0xd4 step: a defender trapped (unflagged) in exchange 1 of a held Charge gains +2 in "
          "0048aba0's exchange-2 tail, and none in 0048c510's (DEVIATION: the original's 48dd58 steps it)",
          "[stage41][counter][exchange2]") {
    for (const bool rear : {false, true}) {
        CAPTURE(rear);
        CombatFixture t;
        BattleModel model = trappedInExchangeOneBoard(t);
        if (rear) model.state.units[1].attackedFromDir.fill(true);
        const AttackResult r = attackOnce(model.state, t, chargeOptions());
        REQUIRE(r.ok);
        REQUIRE(r.dispatch == (rear ? CombatDispatch::kRearAttack : CombatDispatch::kMelee));
        REQUIRE(r.exchanges == 2);
        REQUIRE(r.defenderPreFireOutcome[1] == 0);  // unflagged: the original's 48dd0a would visit it
        const BattleUnit& d1 = model.state.units[2];
        REQUIRE(d1.outcomeCode == kOutcomeRemoved);
        // 0048aba0's exchange-2 tail (48c39d) steps every slot, a removed one included. In 0048c510 the port's
        // flag (DEVIATION #64) drops it from the tail list.
        CHECK(d1.combatCounter == (rear ? 0 : 2));
        CHECK(model.state.units[0].combatCounter == 2);
    }
}

TEST_CASE("#64 0048c510 exchange 2: a defender flagged and trapped in exchange 1 is still deleted (DEVIATION: "
          "the original's exchange-2 tail 48dd0a skips flagged slots, so it never deletes it)",
          "[stage24][exchange2]") {
    CombatFixture t;
    for (int col = 0; col < 6; ++col)
        for (int row = 0; row < 6; ++row) {
            const int h = hexIdOf(col, row);
            if (h != kAttackerHex && h != kDefenderHex) setHexTerrain(hexRef(t.map, h), -1, t.tileInfo);
        }
    BattleModel model = heldChargeTwoDefenders(t, /*rear=*/true, /*d1Breaks=*/true);
    const AttackResult r = attackOnce(model.state, t, chargeOptions());
    REQUIRE(r.ok);
    REQUIRE(r.exchanges == 2);
    REQUIRE(r.defenderPreFireOutcome[1] != 0);  // flagged in exchange 1
    const BattleUnit& d1 = model.state.units[2];
    REQUIRE(d1.outcomeCode == kOutcomeRemoved);  // trapped
    // A regression marker: the port's tail clears every pending removal (resolveAttack), so these hold
    // whenever the trap does; they pin that no 48dd0a-style skip is ever added.
    CHECK(model.state.removalsPendingThisAttack.empty());
    CHECK(model.state.removedFromRoster(d1));
    // Flagged in exchange 1, it gains no +0xd4 in the exchange-2 tail, as in the original (48dd0a skips 48dd58);
    // the attacker gains its +2 (48ddd2).
    CHECK(d1.combatCounter == 0);
    CHECK(model.state.units[0].combatCounter == 2);
}

TEST_CASE("0048f7a0 adds each +0xac 5 slot's effective strength to the report's Casualties counters "
          "(48f87f / 48f891; #93)",
          "[stage25][report]") {
    // The add uses the men the original still holds at the tail: start men minus this attack's shot
    // losses. organizationStrength is 00475180 (combat_DrlEffectiveStrength).
    const auto trappedDefenderBoard = [](CombatFixture& t, int attackerWeapon) {
        BattleModel model = healthyCombatModel(t, {{1000, 0, kAttackerHex, 9001, attackerWeapon, 4000},
                                                   {2000, 1, kDefenderHex, 9001, 501, 200}});
        for (BattleUnit& u : model.state.units) standInLine(u);
        BattleUnit& d = model.state.units[1];
        d.stat7 = d.stat8 = d.stat9 = d.stat10 = d.stat11 = 10;
        for (auto& h : t.map.hexes) setHexTerrain(h, -1, t.tileInfo);
        setHexTerrain(hexRef(t.map, kAttackerHex), 1, t.tileInfo);
        setHexTerrain(hexRef(t.map, kDefenderHex), 1, t.tileInfo);
        return model;
    };
    const auto shotLosses = [](const AttackResult& r) { return r.defenderCasualties - r.defenderTrappedStrength; };
    SECTION("a lone trapped defender, melee and ranged") for (const int weapon : {501, 505}) {
        CAPTURE(weapon);
        CombatFixture t;
        BattleModel model = trappedDefenderBoard(t, weapon);
        const BattleState before = model.state;
        const AttackResult r = attackOnce(model.state, t);
        REQUIRE(r.ok);
        REQUIRE(r.defenderTrappedDestroyed);
        const BattleUnit& d = model.state.units[1];
        REQUIRE(d.men == 0);
        // The men the trap removed land in losses.surrendered (retreat.cpp), independent of the totals.
        const int heldMen = model.state.losses.surrendered[1] - before.losses.surrendered[1];
        REQUIRE(heldMen > 0);
        CHECK(shotLosses(r) == before.units[1].men - heldMen);
        CHECK(r.defenderTrappedStrength == organizationStrength(d.stat7, d.stat8, heldMen));
        CHECK(r.defenderTrappedStrength > 0);
        CHECK(r.defenderCasualties == before.units[1].men - heldMen + r.defenderTrappedStrength);
        CHECK(r.attackerTrappedStrength == 0);
    }
    SECTION("two defenders: the standing primary adds nothing, the trapped second slot adds its strength") {
        CombatFixture t;
        BattleModel model = heldChargeTwoDefenders(t, /*rear=*/false, /*d1Breaks=*/true);
        for (auto& h : t.map.hexes) setHexTerrain(h, -1, t.tileInfo);
        setHexTerrain(hexRef(t.map, kAttackerHex), 1, t.tileInfo);
        setHexTerrain(hexRef(t.map, kDefenderHex), 1, t.tileInfo);
        const BattleState before = model.state;
        const AttackResult r = attackOnce(model.state, t);
        REQUIRE(r.ok);
        REQUIRE(model.state.units[1].men > 0);
        REQUIRE(model.state.units[1].outcomeCode != kOutcomeRemoved);
        const BattleUnit& d1 = model.state.units[2];
        REQUIRE(d1.outcomeCode == kOutcomeRemoved);
        const int heldMen = model.state.losses.surrendered[1] - before.losses.surrendered[1];
        REQUIRE(heldMen > 0);
        REQUIRE(r.defenderBreaks.size() == 1);
        CHECK(r.defenderBreaks[0].unitIdx == 2);
        CHECK(r.defenderBreaks[0].trapped);
        CHECK(r.defenderTrappedStrength == organizationStrength(d1.stat7, d1.stat8, heldMen));
        CHECK(r.defenderTrappedStrength > 0);
    }
    // The outcome code is seeded here; the 48cd74 store itself is covered by the 00462190 test above.
    SECTION("an attacker whose +0xac is 5 is added to the attacker's counter") {
        const CombatFixture t;
        BattleModel model = decisionPair(t, false);
        model.state.units[0].outcomeCode = kOutcomeRemoved;
        const BattleState before = model.state;
        const AttackResult r = attackOnce(model.state, t);
        REQUIRE(r.ok);
        REQUIRE(model.state.units[0].men == 0);
        const BattleUnit& a = model.state.units[0];
        const int heldMen = before.units[0].men - (r.attackerCasualties - r.attackerTrappedStrength);
        CHECK(r.attackerTrappedStrength == organizationStrength(a.stat7, a.stat8, heldMen));
        CHECK(r.attackerTrappedStrength > 0);
        // #103: the deleted attacker is not drawn at the tail, so no store; a refresh at 0 men would add the
        // full attrition term (25).
        BattleState drawn = model.state;
        refreshUnitMorale(drawn, 0, {t.unitTypes, t.weapons, t.map, t.tileInfo, t.terrFx, t.transFx});
        CHECK(a.stat9 != drawn.units[0].stat9);
    }
    SECTION("no slot trapped: nothing is added") {
        const CombatFixture t;
        BattleModel model = decisionPair(t, false);
        const AttackResult r = attackOnce(model.state, t);
        REQUIRE(r.ok);
        REQUIRE_FALSE(r.defenderTrappedDestroyed);
        CHECK(r.defenderTrappedStrength == 0);
        CHECK(r.attackerTrappedStrength == 0);
    }
}

TEST_CASE("The report's Firepower row: each side's slot sum of round(00465a20 x k), after minus before "
          "(00495ea0 4961ef / 496274, 0048f7a0 48f867 / 48f914; #97)",
          "[stage26][report]") {
    const auto term = [](const BattleState& st, const CombatFixture& t, int idx, double k, int men) {
        return roundHalfAway(unitFireEstimate(st, idx, t.unitTypes, t.weapons, 0, men) * k);
    };
    // The state the "before" terms read: CR 1 setup has refreshed the defender slot, then the attacker (#99).
    const auto atSetup = [](const BattleState& st, const CombatFixture& t) {
        return stateAtSetup(st, tablesOf(t), {1, 0});
    };
    SECTION("a sample sums every defender slot; k is 0.05 at scenario level 3; a held-men entry replaces men") {
        CombatFixture t;
        BattleModel model = heldChargeTwoDefenders(t, /*rear=*/false, /*d1Breaks=*/false);
        BattleState& st = model.state;
        FixedRng rng(20);
        const LiveRuleTables tables{t.unitTypes, t.weapons, t.map, t.tileInfo, t.terrFx, t.transFx};
        const StatRollInputs rolls{0, 0, nullptr};
        AttackStepInputs in{st, tables, rng, rolls, 0, nullptr, {}, {}, {}};
        const auto own = [&](int idx, double k) { return term(st, t, idx, k, st.units[size_t(idx)].men); };
        REQUIRE(own(1, 0.01) > 0);
        REQUIRE(own(2, 0.01) > 0);
        FirepowerRowSums sums = reportFirepowerSums(in, {1, 2});
        CHECK(sums.attacker == own(0, 0.01));
        CHECK(sums.defenders == own(1, 0.01) + own(2, 0.01));

        st.scenarioLevel = 3;
        sums = reportFirepowerSums(in, {1, 2});
        CHECK(sums.attacker == own(0, 0.05));
        CHECK(sums.defenders == own(1, 0.05) + own(2, 0.05));
        REQUIRE(own(1, 0.05) != own(1, 0.01));
        st.scenarioLevel = 2;

        // A slot the port zeroed early reads the men the original still holds at 0048f7a0.
        const int held = st.units[2].men;
        st.units[2].men = 0;
        in.menBeforeRemoval.emplace_back(2, held);
        CHECK(reportFirepowerSums(in, {1, 2}).defenders == own(1, 0.01) + term(st, t, 2, 0.01, held));
    }
    SECTION("a trapped defender's after term uses its held men, melee and ranged") for (const int weapon : {501, 505}) {
        CAPTURE(weapon);
        CombatFixture t;
        BattleModel model = healthyCombatModel(t, {{1000, 0, kAttackerHex, 9001, weapon, 4000},
                                                   {2000, 1, kDefenderHex, 9001, 501, 3000}});
        for (BattleUnit& u : model.state.units) standInLine(u);
        BattleUnit& d = model.state.units[1];
        d.stat9 = d.stat10 = d.stat11 = 10;  // breaks; stat7/stat8 stay healthy so its term is not 0
        for (auto& h : t.map.hexes) setHexTerrain(h, -1, t.tileInfo);
        setHexTerrain(hexRef(t.map, kAttackerHex), 1, t.tileInfo);
        setHexTerrain(hexRef(t.map, kDefenderHex), 1, t.tileInfo);
        const BattleState before = atSetup(model.state, t);
        const AttackResult r = attackOnce(model.state, t);
        REQUIRE(r.ok);
        REQUIRE(r.defenderTrappedDestroyed);
        REQUIRE(model.state.units[1].men == 0);
        const int heldMen = model.state.losses.surrendered[1] - before.losses.surrendered[1];
        // The trapped unit is not refreshed after the sample, so its final record gives the sampled term.
        const int after = term(model.state, t, 1, 0.01, heldMen);
        const int beforeTerm = term(before, t, 1, 0.01, before.units[1].men);
        REQUIRE(after > 0);
        CHECK(r.defenderFirePowerDelta == after - beforeTerm);
    }    SECTION("melee samples after ahead of the tail's stat9 refresh (48b716 before 48b726)") {
        // A capture moves the attacker onto the target hex, and the tail refresh then reads that hex's
        // terrain morale. The row holds the stat9 the attacker had on its own hex.
        CombatFixture t;
        BattleModel model = decisionPair(t, /*rear=*/false);
        BattleState& st = model.state;
        st.scenarioLevel = 3;
        st.units[1].stat8 = 1;  // breaks before the volleys and leaves (the B10 capture case)
        setHexTerrain(hexRef(t.map, kAttackerHex), -1, t.tileInfo);
        const BattleState before = atSetup(st, t);
        const AttackResult r = attackOnce(st, t);
        REQUIRE(r.ok);
        REQUIRE(r.captured);
        BattleState atSample = st;
        atSample.moveUnit(0, kAttackerHex);
        atSample.units[0].historyStat = before.units[0].historyStat;  // pre-advance morale
        refreshUnitMorale(atSample, 0, {t.unitTypes, t.weapons, t.map, t.tileInfo, t.terrFx, t.transFx});
        const int sampled = term(atSample, t, 0, 0.05, atSample.units[0].men);
        REQUIRE(sampled != term(st, t, 0, 0.05, st.units[0].men));
        CHECK(r.attackerFirePowerDelta == sampled - term(before, t, 0, 0.05, before.units[0].men));
    }
}

TEST_CASE("CR 1 setup stores a refreshed stat9 for every defender slot, then the attacker, before the Firepower "
          "before sums and any fire, in every wrapper (00495ea0 49618a / 49619f, 49620f / 496224; #99)",
          "[stage27][setup]") {
    // Weapon 501 is a melee (0048aba0), 505 a ranged attack (0048e740). An attack opened by a unit whose
    // stat9 is not its refresh (the healthy fixture's 99; a unit at its load-time value) must run exactly
    // as the same attack with that stat9 already refreshed.
    for (const int weapon : {501, 505}) {
        for (const int staleSlot : {0, 1, 2}) {
            CAPTURE(weapon, staleSlot);
            CombatFixture t;
            const RuleTables tables = tablesOf(t);
            // 90 gunners: a Range > 1 term reads raw Power (200), and a larger battery sits on the 9999 cap.
            BattleModel model = healthyCombatModel(t, {{1000, 0, kAttackerHex, 9001, weapon, weapon == 501 ? 4000 : 90},
                                                       {2000, 1, kDefenderHex, 9001, 501, 1000},
                                                       {2001, 1, kDefenderHex, 9001, 501, 1000}});
            for (BattleUnit& u : model.state.units) standInLine(u);
            model.state.scenarioLevel = 3;  // k = 0.05: one slot's term shows a few points of stat9
            BattleState fresh = stateAtSetup(model.state, tables, {1, 2, 0});
            BattleState stale = fresh;
            stale.units[size_t(staleSlot)].stat9 = model.state.units[size_t(staleSlot)].stat9;
            const auto term = [&](const BattleState& st) {
                return roundHalfAway(unitFireEstimate(st, staleSlot, t.unitTypes, t.weapons, 0) * 0.05);
            };
            REQUIRE(term(stale) != term(fresh));
            if (staleSlot == 0)  // the attacker's shot reads its stat9 (00466190)
                REQUIRE(firePowerDeterministic(stale, 0, 1, t.unitTypes, t.weapons, t.terrFx, t.transFx, t.tileInfo,
                                               t.map, FirePowerContext{}, kBeginner) !=
                        firePowerDeterministic(fresh, 0, 1, t.unitTypes, t.weapons, t.terrFx, t.transFx, t.tileInfo,
                                               t.map, FirePowerContext{}, kBeginner));
            const AttackResult fromStale = attackOnce(stale, t);
            const AttackResult fromFresh = attackOnce(fresh, t);
            REQUIRE(fromStale.ok);
            REQUIRE(fromFresh.ok);
            REQUIRE(isMeleeDispatch(fromStale.dispatch) == (weapon == 501));
            REQUIRE(fromStale.defenderCount == 2);
            REQUIRE(fromFresh.defenderCasualties > 0);
            // The row's "before" terms read the refreshed stat9 ...
            CHECK(fromStale.attackerFirePowerDelta == fromFresh.attackerFirePowerDelta);
            CHECK(fromStale.defenderFirePowerDelta == fromFresh.defenderFirePowerDelta);
            // ... and it is stored, not sampled on the side: the fire and the final records agree too.
            CHECK(fromStale.defenderCasualties == fromFresh.defenderCasualties);
            CHECK(fromStale.attackerCasualties == fromFresh.attackerCasualties);
            CHECK(stale == fresh);
        }
    }
}

TEST_CASE("The Charge credit reaches CR 1 setup: a Charge of 5 rolls from history 0 fights exactly as a free Charge "
          "from history 5 (0044d2b0 44d383 before 44d3c2; #105)",
          "[stage28][charge-credit-order]") {
    // Unit zero (the pricing and credited unit, DAT_005f3168) is the charger here. Credited before the wrapper,
    // both attacks' setup refreshes read history 5, so only the pool and the price differ. Credited after the
    // setup refresh, the first reads history 0 and its stat9 is one lower for the whole attack.
    for (const bool rear : {false, true}) {
        CAPTURE(rear);
        const CombatFixture t;
        const RuleTables tables = tablesOf(t);
        const auto model = [&](int history) {
            BattleModel m = heldChargePair(t, rear);
            m.state.scenarioLevel = 3;  // k = 0.05: the Firepower row shows a point of stat9
            m.state.units[0].historyStat = history;
            m.state.moralePool[0] = 100000;
            return m;
        };
        // One point of stat9 shows in the attacker's shot (00466190) and in its Firepower term.
        BattleModel atFive = model(5);
        BattleModel atZero = model(0);
        const BattleState setupFive = stateAtSetup(atFive.state, tables, {1, 0});
        const BattleState setupZero = stateAtSetup(atZero.state, tables, {1, 0});
        REQUIRE(setupFive.units[0].stat9 == setupZero.units[0].stat9 + 1);
        REQUIRE(firePowerDeterministic(setupFive, 0, 1, t.unitTypes, t.weapons, t.terrFx, t.transFx, t.tileInfo,
                                       t.map, FirePowerContext{}, kBeginner) !=
                firePowerDeterministic(setupZero, 0, 1, t.unitTypes, t.weapons, t.terrFx, t.transFx, t.tileInfo,
                                       t.map, FirePowerContext{}, kBeginner));

        AttackOptions rolled;
        rolled.eligibility.charge = ChargeIntent::kAccepted;
        rolled.chargeRolls = 5;
        AttackOptions free;
        free.eligibility.charge = ChargeIntent::kAccepted;
        free.chargeRolls = 0;
        const AttackResult r = attackOnce(atZero.state, t, rolled);
        const AttackResult f = attackOnce(atFive.state, t, free);
        REQUIRE(r.ok);
        REQUIRE(f.ok);
        REQUIRE(r.charged);
        REQUIRE(r.chargeCost > 0);
        REQUIRE(f.chargeCost == 0);
        CHECK(r.exchanges == f.exchanges);
        CHECK(r.attackerFirePowerDelta == f.attackerFirePowerDelta);
        CHECK(r.defenderFirePowerDelta == f.defenderFirePowerDelta);
        CHECK(r.defenderCasualties == f.defenderCasualties);
        CHECK(r.attackerCasualties == f.attackerCasualties);
        CHECK(atZero.state.units == atFive.state.units);  // history 5 in both; every stat9 store agrees
    }
}

TEST_CASE("An advance shares history with both command levels and the side", "[advance42]") {
    for (int level : {2, 3}) {
        CAPTURE(level);
        BattleState state;
        state.scenarioLevel = level;
        state.units.resize(7);
        state.orgs.resize(7);
        for (size_t i = 0; i < state.units.size(); ++i) {
            state.units[i].orgIdx = int(i);
            state.orgs[i].ancestorIds = {10, 20, 30};
        }
        state.orgs[1].ancestorIds = {10, 21, 31};
        state.orgs[2].ancestorIds = {11, 20, 31};
        state.orgs[3].ancestorIds = {11, 21, 30};
        state.units[4].side = 1;
        state.units[5].arrivalTurn = 2;
        state.units[6].outcomeCode = kOutcomeRemoved;
        applyAdvanceHistory(state, state.units[0], true);
        CHECK(state.units[0].historyStat == 12);
        CHECK(state.units[1].historyStat == (level == 2 ? 5 : 2));
        CHECK(state.units[2].historyStat == 5);
        CHECK(state.units[3].historyStat == (level == 2 ? 2 : 5));
        for (size_t i : {4, 5, 6}) CHECK(state.units[i].historyStat == 0);
    }
}

TEST_CASE("Only VP present before a melee capture earns objective history", "[advance42]") {
    const CombatFixture t;
    for (bool rear : {false, true}) {
        const auto advance = [&](int value) {
            auto model = decisionPair(t, rear);
            auto& st = model.state;
            st.units[1].stat8 = 1;
            st.setVpPair(kDefenderHex, {0, value});
            st.vpRules.attacksToCreate = 1;
            st.vpRules.creationBrigade = st.vpRules.creationRegiment = 10;
            const auto result = attackOnce(st, t);
            REQUIRE(result.captured);
            REQUIRE(st.vpPairAt(t.map, kDefenderHex)[1] > 0);
            return st.units[0].historyStat;
        };
        CHECK(advance(10) - advance(0) == 3);  // no org in this fixture
    }
}

TEST_CASE("A defender earns history for each melee exchange it holds", "[hold42]") {
    CombatFixture t;
    for (const char* col : {"Power", "HandtoHand"}) t.weapons.rows[0][size_t(findColumn(t.weapons, col))] = "0";
    for (bool rear : {false, true}) {
        for (bool charge : {false, true}) {
            CAPTURE(rear, charge);
            auto model = heldChargePair(t, rear);
            auto& state = model.state;
            state.scenarioLevel = 3;
            state.orgs.resize(2);
            state.orgs[0].side = 1;
            state.units[1].orgIdx = 0;
            auto ally = state.units[1];
            ally.hexId = 505;
            ally.orgIdx = 1;
            state.orgs[1].side = 1;
            state.orgs[1].ancestorIds = {10, 20, kNoneId};
            state.addUnit(ally);
            const auto result = attackOnce(state, t, charge ? chargeOptions() : AttackOptions{});
            REQUIRE(result.ok);
            REQUIRE(result.exchanges == (charge ? 2 : 1));
            REQUIRE(result.defenderSlotOutcome[0] == 0);
            CHECK(state.units[1].historyStat == 2 * result.exchanges);
            CHECK(state.units[2].historyStat == result.exchanges);
        }
    }
}

TEST_CASE("Repulse costs the attacker once even after a second exchange", "[repulse42]") {
    CombatFixture t;
    for (const char* col : {"Power", "HandtoHand"}) t.weapons.rows[0][size_t(findColumn(t.weapons, col))] = "0";
    for (bool rear : {false, true}) {
        for (bool charge : {false, true}) {
            auto model = heldChargePair(t, rear);
            const auto result = attackOnce(model.state, t, charge ? chargeOptions() : AttackOptions{});
            REQUIRE(result.ok);
            REQUIRE(result.exchanges == (charge ? 2 : 1));
            REQUIRE_FALSE(result.captured);
            REQUIRE(result.attackerSlotOutcome == 0);
            CHECK(model.state.units[0].historyStat == -2);
        }
    }
}

TEST_CASE("A broken melee attacker pays once and each holding defender earns a win", "[attbreak42]") {
    CombatFixture t;
    t.weapons.rows[0][size_t(findColumn(t.weapons, "Power"))] = "0";
    for (int slot : {1, 2}) {
        auto model = heldChargePair(t, false);
        auto& st = model.state;
        st.units[0].outcomeCode = slot;
        st.addUnit(st.units[1]);
        const auto result = attackOnce(st, t);
        REQUIRE(result.ok);
        REQUIRE(result.attackerSlotOutcome == slot);
        REQUIRE(result.defenderCount == 2);
        CHECK(st.units[0].historyStat == -2 - 2 * slot);
        for (int i : {1, 2}) CHECK(st.units[size_t(i)].historyStat == 1 + 2 * slot);
    }
}

TEST_CASE("A routed melee defender loses history before the attacker advances", "[defbreak42]") {
    const CombatFixture t;
    for (bool rear : {false, true}) {
        auto model = decisionPair(t, rear);
        auto& st = model.state;
        st.units[1].stat8 = 1;
        const auto result = attackOnce(st, t);
        REQUIRE(result.captured);
        REQUIRE(result.defenderSlotOutcome[0] == 2);
        CHECK(st.units[1].historyStat == -4);
        CHECK(st.units[0].historyStat == 4 + 3);
    }
}

TEST_CASE("The rout check uses the wrapper's org level and the losing side", "[rout42]") {
    for (int level : {2, 3}) {
        BattleState st;
        st.scenarioLevel = level;
        st.units.resize(2);
        st.orgs.resize(2);
        st.units[0].orgIdx = 0;
        st.units[1].orgIdx = 1;
        st.units[1].side = st.orgs[1].side = 1;
        st.orgs[0].level = level - 2;
        st.orgs[1].level = level;
        auto& a = st.units[0];
        auto& d = st.units[1];
        for (auto pass : {RoutPass::kOrdinary, RoutPass::kOrdinarySecond, RoutPass::kRear, RoutPass::kRangedDefender}) {
            a.historyStat = d.historyStat = 0;
            applyRoutCheckHistory(st, d, a, pass);
            CHECK(a.historyStat == 11);
            const bool other = pass == RoutPass::kRear || pass == RoutPass::kRangedDefender;
            CHECK(d.historyStat == (other ? -18 : -10));
        }
        a.historyStat = d.historyStat = 0;
        applyRoutCheckHistory(st, a, d, RoutPass::kRangedAttacker);
        CHECK(a.historyStat == -18);
        CHECK(d.historyStat == 15);
        a.historyStat = d.historyStat = 0;
        d.side = st.orgs[1].side = 0;
        applyRoutCheckHistory(st, d, a, RoutPass::kRangedDefender);
        CHECK(a.historyStat == -18);
        CHECK(d.historyStat == -18);
    }
}

TEST_CASE("Leader history follows the victim's echelon, health and influence", "[leader42]") {
    for (int scale : {2, 3}) {
        for (int level = 0; level < 3; ++level) {
            for (bool survived : {false, true}) {
                CAPTURE(scale, level, survived);
                BattleState st;
                st.scenarioLevel = scale;
                st.orgs.resize(2);
                st.units.resize(2);
                auto& victim = st.units[0];
                auto& shooter = st.units[1];
                victim.orgIdx = 0;
                shooter.orgIdx = 1;
                shooter.side = st.orgs[1].side = 1;
                st.orgs[0].level = scale - 2 + level;
                st.orgs[1].level = scale;
                LeaderState leader;
                leader.u8 = 27;
                leader.health = survived ? 1 : 0;
                applyLeaderHistory(st, victim, shooter, leader, false);
                const int deaths[] = {-35, -29, -19}, wounds[] = {-23, -13, -11};
                const int killCredits[] = {28, 24, 20}, woundCredits[] = {14, 12, 10};
                CHECK(victim.historyStat == (survived ? wounds[level] : deaths[level]));
                CHECK(shooter.historyStat == (survived ? woundCredits[level] : killCredits[level]));
            }
        }
    }
}

TEST_CASE("A shared shot reads the struck officer even after a replacement", "[leader42]") {
    CombatFixture t;
    auto model = decisionPair(t, false);
    auto& st = model.state;
    st.scenarioLevel = 2;
    st.orgs.resize(1);
    auto& org = st.orgs[0];
    org.side = 1;
    org.level = 2;
    org.commanderIdx = org.u18LeaderIdx = 0;
    org.poolIdx[0] = 1;
    st.units[1].orgIdx = 0;
    st.units[1].leaderIdx = 0;
    st.leaders.resize(2);
    st.leaders[0].id = 701;
    st.leaders[1].id = 702;
    st.leaders[0].side = st.leaders[1].side = 1;
    st.leaders[0].u8 = 25;
    st.leaders[1].u8 = 99;
    const LiveRuleTables tables{t.unitTypes, t.weapons, t.map, t.tileInfo, t.terrFx, t.transFx};
    ScriptedRng rng({0, 110, 0});
    AttackStepInputs in{st, tables, rng, kBeginnerNoLog, 0, nullptr, {}, {}, {}};
    int lost = 0;
    auto shot = applyShotCasualties(in, 0, 1, 0.2, 0, false, &lost);
    REQUIRE(shot.leaderReplaced);
    REQUIRE(st.units[1].leaderIdx != 0);
    CHECK(st.leaders[0].health == 0);
    CHECK(st.units[1].historyStat == -18);
    CHECK(st.units[0].historyStat == 6);
}

TEST_CASE("A friendly leader hit withholds only the shooter's credit", "[leader42]") {
    BattleState st;
    st.scenarioLevel = 2;
    st.units.resize(2);
    st.orgs.resize(2);
    st.orgs[0].level = 2;
    st.orgs[0].ancestorIds = {1, 2, 3};
    st.orgs[1].ancestorIds = {4, 5, 6};
    st.units[0].orgIdx = 0;
    st.units[1].orgIdx = 1;
    LeaderState leader;
    leader.u8 = 68;
    applyLeaderHistory(st, st.units[0], st.units[1], leader, false);
    CHECK(st.units[0].historyStat == -20);
    CHECK(st.units[1].historyStat == 0);
}

TEST_CASE("Short fire checks the full stack for rout before the first withdrawal", "[shortpass67]") {
    const CombatFixture t;
    for (int seed : {0, 2}) {
        auto model = healthyCombatModel(t, {{1000, 0, kAttackerHex, 9001, 502, 5000},
                                            {2000, 1, kDefenderHex, 9001, 501, 1000},
                                            {2001, 1, kDefenderHex, 9001, 501, 1000}});
        auto& st = model.state;
        for (auto& unit : st.units) standInLine(unit);
        st.units[0].outcomeCode = seed;
        for (int idx : {1, 2}) st.units[idx].stat7 = st.units[idx].stat8 = 10;
        FixedRng rng(20);
        const auto r = resolveAttack(st, 0, kDefenderHex,
                                     {t.unitTypes, t.weapons, t.map, t.tileInfo, t.terrFx, t.transFx}, rng, nullptr);
        REQUIRE(r.ok);
        REQUIRE(r.defenderCount == 2);
        std::vector<int> checked;
        for (const auto& entry : r.decrementLog) {
            if (entry.source == DecrementSource::kFoundBranch) break;
            if (entry.source == DecrementSource::kRoutHealth) checked.push_back(entry.unitIdx);
        }
        REQUIRE_FALSE(r.retreatMoves.empty());
        if (seed == 0) CHECK(checked == std::vector<int>{1, 2});
        else CHECK(checked.empty());
    }
}

TEST_CASE("The second long defender reads the first rout check before break awards", "[longpass67]") {
    const CombatFixture t;
    auto model = healthyCombatModel(t, {{1000, 0, 200, 9001, 505, 5000},
                                        {2000, 1, kDefenderHex, 9001, 501, 1000},
                                        {2001, 1, kDefenderHex, 9001, 501, 1000}});
    auto& st = model.state;
    for (auto& unit : st.units) standInLine(unit);
    st.units[1].stat7 = st.units[1].stat8 = 10;
    st.scenarioLevel = 2;
    st.orgs.resize(1);
    st.orgs[0].level = 2;
    st.orgs[0].side = 1;
    st.units[1].orgIdx = st.units[2].orgIdx = 0;
    AttackTestSeam seam;
    seam.noLeaderHit = true;
    seam.attackerFirePower = {0};
    AttackOptions opts;
    opts.testSeam = &seam;
    FixedRng rng(20);
    const auto r = resolveAttack(st, 0, kDefenderHex,
                                 {t.unitTypes, t.weapons, t.map, t.tileInfo, t.terrFx, t.transFx}, rng, nullptr, opts);
    REQUIRE(r.ok);
    REQUIRE(r.defenderOutcomeKind == CombatOutcomeKind::kRout);
    REQUIRE(r.defenderBreaks.size() == 1);
    auto& second = st.units[2];
    CHECK(second.historyStat == -10 - 8);
    const int stored = second.stat9;
    second.historyStat = -10;
    CHECK(stored == refreshUnitMorale(st, 2, tablesOf(t)));
}

TEST_CASE("Artillery withdrawal quarters fire and moves the standing gun without a break", "[withdraw11]") {
    CombatFixture t;
    auto model = healthyCombatModel(t, {{1000, 0, 200, 9001, 505, 1000},
                                        {2000, 1, kDefenderHex, 9001, 505, 3000}});
    auto& st = model.state;
    for (auto& unit : st.units) standInLine(unit);
    auto& gun = st.units[1];
    gun.supply = 8;
    AttackTestSeam seam;
    seam.noLeaderHit = true;
    seam.attackerFirePower = {400};
    seam.defenderFirePower = {500};
    AttackOptions opts;
    opts.testSeam = &seam;
    opts.withdrawArtillery = true;
    FixedRng rng(20);
    const auto fire = [&]() {
        return resolveAttack(st, 0, kDefenderHex, {t.unitTypes, t.weapons, t.map, t.tileInfo, t.terrFx, t.transFx},
                             rng, nullptr, opts);
    };
    SECTION("the defender gives ground without paying a morale penalty") {
        const double severity = attackSeverity(st, 1, 0, 150, t.unitTypes, t.weapons, t.terrFx, t.transFx,
                                                t.tileInfo, t.map, {});  // 400 x 1.5 x 0.25
        const int expected = roundHalfAway(effectiveStrength(gun) * severity);
        const auto result = fire();
        REQUIRE(result.ok);
        REQUIRE(result.defenderOutcomeKind == CombatOutcomeKind::kRetreat);
        CHECK(result.defenderCasualties == expected);
        CHECK(result.attackerCasualties == 0);
        CHECK(result.attackerMoraleChange == expected);
        CHECK(gun.hexId != kDefenderHex);
        CHECK(gun.historyStat == 0);
        CHECK(gun.supply == 6);
        CHECK(result.supplyCaptured[0] > 0);
        CHECK(result.routFlights.empty());
    }
    SECTION("a trap still destroys the gun") {
        for (auto& h : t.map.hexes) setHexTerrain(h, -1, t.tileInfo);
        for (int hex : {200, kDefenderHex}) setHexTerrain(hexRef(t.map, hex), 1, t.tileInfo);
        const auto result = fire();
        REQUIRE(result.ok);
        CHECK(result.defenderTrappedDestroyed);
        CHECK(result.supplyCaptured[0] > 0);
        CHECK(gun.men == 0);
    }
    SECTION("a rout supersedes withdrawal") {
        gun.stat8 = 1;
        const auto result = fire();
        REQUIRE(result.ok);
        CHECK(result.defenderOutcomeKind == CombatOutcomeKind::kRout);
        CHECK(gun.historyStat < 0);
    }
}
