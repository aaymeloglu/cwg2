// Stage 16 T4: 00463840's three results (classifyMeleeDispatch) and the wrapper they select.
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "battle/battle_model.h"
#include "combat_test_util.h"
#include "corpus_util.h"
#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/scenario.h"
#include "rules/battle_state.h"
#include "rules/combat.h"
#include "rules/melee_resolution.h"
#include "rules/rng.h"
#include "rules_test_util.h"

using namespace cwg2;
using namespace cwg2::rules_test;

namespace {

constexpr int kAttackerHex = 202;
constexpr int kDefenderHex = 203;
constexpr int kOppositeHex = 204;  // the defender's neighbour on the far side from 202

BattleState pairState(const CombatFixture& t, int attackerWeapon, std::vector<CombatUnitSpec> defenders) {
    std::vector<CombatUnitSpec> specs{{1000, 0, kAttackerHex, 9001, attackerWeapon, 2000},
                                      {1001, 0, kOppositeHex, 9001, 501, 2000}};
    specs.insert(specs.end(), defenders.begin(), defenders.end());
    return healthyCombatModel(t, specs).state;
}

int directionFromTarget(int attackerHex) {
    const auto [fromCol, fromRow] = hexColRow(attackerHex);
    const auto [toCol, toRow] = hexColRow(kDefenderHex);
    return hexDirection(toCol, toRow, fromCol, fromRow);
}

}  // namespace

TEST_CASE("classifyMeleeDispatch tests the opposite byte before it marks, marks every occupant only for "
          "Range <= 1 and mark != 0, and returns all three reasons",
          "[stage16][dispatch]") {
    const CombatFixture t;
    REQUIRE(directionFromTarget(kOppositeHex) == oppositeHexDirection(directionFromTarget(kAttackerHex)));
    const auto twoDefenders = [&](int attackerWeapon) {
        return pairState(t, attackerWeapon,
                         {{2000, 1, kDefenderHex, 9001, 501, 2000}, {2001, 1, kDefenderHex, 9001, 501, 2000}});
    };
    const int dir = directionFromTarget(kAttackerHex);
    SECTION("first occupant infantry in formation 0: surprise, both occupants marked; then the opposite side: rear") {
        BattleState st = twoDefenders(501);
        CHECK(classifyMeleeDispatch(st, 0, kDefenderHex, t.unitTypes, t.weapons, true) ==
              MeleeDispatchReason::kSurprise);
        CHECK(st.units[2].attackedFromDir[size_t(dir)]);
        CHECK(st.units[3].attackedFromDir[size_t(dir)]);
        CHECK(classifyMeleeDispatch(st, 1, kDefenderHex, t.unitTypes, t.weapons, true) == MeleeDispatchReason::kRear);
    }
    SECTION("a Range-2+ attacker gets the same reason but marks nothing (4638fb)") {
        BattleState st = twoDefenders(505);
        CHECK(classifyMeleeDispatch(st, 0, kDefenderHex, t.unitTypes, t.weapons, true) ==
              MeleeDispatchReason::kSurprise);
        CHECK(st.units[2].attackedFromDir == std::array<bool, 6>{});
        CHECK(st.units[3].attackedFromDir == std::array<bool, 6>{});
    }
    SECTION("mark = 0 marks nothing") {
        BattleState st = twoDefenders(501);
        CHECK(classifyMeleeDispatch(st, 0, kDefenderHex, t.unitTypes, t.weapons, false) ==
              MeleeDispatchReason::kSurprise);
        CHECK(st.units[2].attackedFromDir == std::array<bool, 6>{});
    }
    SECTION("a non-adjacent attacker: ordinary, nothing marked") {
        BattleState st = twoDefenders(501);
        st.moveUnit(0, 0);
        CHECK(classifyMeleeDispatch(st, 0, kDefenderHex, t.unitTypes, t.weapons, true) ==
              MeleeDispatchReason::kOrdinary);
        CHECK(st.units[2].attackedFromDir == std::array<bool, 6>{});
    }
}

TEST_CASE("resolveAttack routes a surprise attack to the 0048c510 wrapper; a defender in line stays ordinary",
          "[stage16][dispatch]") {
    const CombatFixture t;
    for (const bool inLine : {false, true}) {
        CAPTURE(inLine);
        BattleState st = pairState(t, 501, {{2000, 1, kDefenderHex, 9001, 501, 2000}});
        standInLine(st.units[0]);
        if (inLine) standInLine(st.units[2]);
        FixedRng rng(20);
        const AttackResult r = resolveAttack(st, 0, kDefenderHex, t.unitTypes, t.weapons, t.terrFx, t.transFx,
                                             t.tileInfo, t.map, rng, nullptr);
        REQUIRE(r.ok);
        CHECK(r.dispatch == (inLine ? CombatDispatch::kMelee : CombatDispatch::kRearAttack));
        CHECK(r.meleeReason == (inLine ? MeleeDispatchReason::kOrdinary : MeleeDispatchReason::kSurprise));
        CHECK_FALSE(r.rearAttack);  // the ranged path's rear flag means reason 1 only
    }
}

TEST_CASE("resolveAttack dispatches on the cell's first occupant, before the slot sort (2FRED1 hex 1411 shape)",
          "[stage16][dispatch]") {
    const CombatFixture t;
    const CombatUnitSpec artillery{2001, 1, kDefenderHex, 9007, 501, 2000};
    const CombatUnitSpec infantry{2000, 1, kDefenderHex, 9001, 501, 2000};
    for (const bool artilleryFirst : {true, false}) {
        CAPTURE(artilleryFirst);
        BattleState st = artilleryFirst ? pairState(t, 501, {artillery, infantry}) : pairState(t, 501, {infantry, artillery});
        standInLine(st.units[0]);
        const int artilleryIdx = artilleryFirst ? 2 : 3;
        const int infantryIdx = artilleryFirst ? 3 : 2;
        standInLine(st.units[size_t(artilleryIdx)]);  // the artillery in line, the infantry in formation 0
        FixedRng rng(20);
        const AttackResult r = resolveAttack(st, 0, kDefenderHex, t.unitTypes, t.weapons, t.terrFx, t.transFx,
                                             t.tileInfo, t.map, rng, nullptr);
        REQUIRE(r.ok);
        CHECK(r.defenderIdx == infantryIdx);  // slot 0 after fixupDefenderSet's Stack sort, either way
        CHECK(r.dispatch == (artilleryFirst ? CombatDispatch::kMelee : CombatDispatch::kRearAttack));
        CHECK(r.meleeReason == (artilleryFirst ? MeleeDispatchReason::kOrdinary : MeleeDispatchReason::kSurprise));
    }
}

TEST_CASE("[corpus] 2FRED1 hex 1411 is an ordinary melee; KENNES1 Drury's Bn and King's Bde and 2VICKS1 hex 3201 "
          "are surprise attacks",
          "[stage16][dispatch][corpus]") {
    const std::filesystem::path root = cwg2::test::corpusDataRoot();
    if (!std::filesystem::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const cwg2::test::CorpusRuleTables tables = cwg2::test::loadCorpusRuleTables(paths);
    struct Case {
        const char* scenario;
        int defender, attacker, approachHex;
        MeleeDispatchReason expected;
    };
    // The Stage 16 grind pairs (spec "Verification design" (b)); the approach hex is the one the grind places
    // the attacker on.
    for (const Case& c : {Case{"2FRED1", 2036, 1010, 1410, MeleeDispatchReason::kOrdinary},
                          Case{"KENNES1", 2012, 1013, 509, MeleeDispatchReason::kSurprise},
                          Case{"KENNES1", 2013, 1013, 509, MeleeDispatchReason::kSurprise},
                          Case{"2VICKS1", 2012, 1016, 3200, MeleeDispatchReason::kSurprise}}) {
        CAPTURE(c.scenario, c.defender);
        BattleModel model(loadScenarioSet(paths, paths.scenarioDir() / (std::string(c.scenario) + ".NSC")));
        const std::optional<int> def = unitIndexByRosterId(model.state, model.set.roster, c.defender);
        const std::optional<int> att = unitIndexByRosterId(model.state, model.set.roster, c.attacker);
        REQUIRE(def.has_value());
        REQUIRE(att.has_value());
        const int targetHex = model.state.units[size_t(*def)].hexId;
        if (model.state.units[size_t(*att)].hexId != c.approachHex) model.state.moveUnit(*att, c.approachHex);
        REQUIRE(hexDistance(c.approachHex, targetHex) == 1);
        CHECK(classifyMeleeDispatch(model.state, *att, targetHex, tables.unitTypes, tables.weapons, false) ==
              c.expected);
    }
}
