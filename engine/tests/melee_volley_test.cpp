// Stage 16 T5: exchange 1 of the two melee wrappers -- 00464330's pre-fire outcomes and the volleys.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "battle/battle_model.h"
#include "combat_test_util.h"
#include "rules/attack_test_seam.h"
#include "rules/battle_state.h"
#include "rules/combat.h"
#include "rules/movement.h"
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
        const AttackResult r = resolveAttack(st, 0, kDefenderHex, t.unitTypes, t.weapons, t.terrFx, t.transFx,
                                             t.tileInfo, t.map, rng, nullptr);
        REQUIRE(r.ok);
        const bool rolled = std::any_of(r.decrementLog.begin(), r.decrementLog.end(), [](const DecrementRecord& d) {
            return d.source == DecrementSource::kRoutHealth;
        });
        CHECK(rolled == (seed == 0));
        if (seed == 0) CHECK(r.defenderOutcomeKind == CombatOutcomeKind::kRout);
    }
}

namespace {

AttackResult attackOnce(BattleState& st, const CombatFixture& t, const AttackOptions& opts = {}) {
    FixedRng rng(20);
    return resolveAttack(st, 0, kDefenderHex, t.unitTypes, t.weapons, t.terrFx, t.transFx, t.tileInfo, t.map, rng,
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
        const AttackResult r = attackOnce(st, t);
        REQUIRE(r.ok);
        CHECK(st.units[0].men == 0);
        CHECK(st.unitsAt(kAttackerHex).empty());
        CHECK(r.attackerOutcomeKind == CombatOutcomeKind::kSurrenderDestroy);
        CHECK(st.losses.eliminated == before.eliminated);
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
          "[stage16][decision]") {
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
