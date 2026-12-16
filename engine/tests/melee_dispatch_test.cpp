// Stage 16 T4: 00463840's three results (classifyMeleeDispatch) and the wrapper they select.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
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
#include "rules/attack_plan.h"
#include "rules/attack_test_seam.h"
#include "rules/battle_state.h"
#include "rules/combat.h"
#include "rules/melee_resolution.h"
#include "rules/movement.h"
#include "rules/presentation.h"
#include "rules/retreat.h"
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
        const AttackResult r = resolveAttack(st, 0, kDefenderHex,
                                             {t.unitTypes, t.weapons, t.map, t.tileInfo, t.terrFx, t.transFx},
                                             rng, nullptr);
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
        const AttackResult r = resolveAttack(st, 0, kDefenderHex,
                                             {t.unitTypes, t.weapons, t.map, t.tileInfo, t.terrFx, t.transFx},
                                             rng, nullptr);
        REQUIRE(r.ok);
        CHECK(r.defenderIdx == infantryIdx);  // slot 0 after fixupDefenderSet's Stack sort, either way
        CHECK(r.dispatch == (artilleryFirst ? CombatDispatch::kMelee : CombatDispatch::kRearAttack));
        CHECK(r.meleeReason == (artilleryFirst ? MeleeDispatchReason::kOrdinary : MeleeDispatchReason::kSurprise));
    }
}

TEST_CASE("Rear and surprise bonuses on the second defender leave the first unchanged", "[flank67]") {
    const CombatFixture t;
    for (const int weapon : {502, 505}) {
        CAPTURE(weapon);
        const auto run = [&](MeleeDispatchReason reason, int amount) {
            auto st = pairState(t, weapon, {{2000, 1, kDefenderHex, 9001, 501, 2000},
                                            {2001, 1, kDefenderHex, 9001, 501, 2000}});
            if (weapon == 505) st.moveUnit(0, 200);  // Range 5, three hexes away
            standInLine(st.units[0]);
            standInLine(st.units[2]);
            if (reason != MeleeDispatchReason::kSurprise) standInLine(st.units[3]);
            const int dir = directionFromTarget(kAttackerHex);
            if (reason == MeleeDispatchReason::kRear)
                st.units[3].attackedFromDir[size_t(oppositeHexDirection(dir))] = true;
            AttackTestSeam seam;
            seam.attackerFirePower = {amount};
            seam.noLeaderHit = true;
            AttackOptions opts;
            opts.testSeam = &seam;
            FixedRng rng(40);
            const auto r = resolveAttack(st, 0, kDefenderHex,
                                         {t.unitTypes, t.weapons, t.map, t.tileInfo, t.terrFx, t.transFx},
                                         rng, nullptr, opts);
            REQUIRE(r.ok);
            REQUIRE(r.defenderCount == 2);
            CHECK(r.rearAttack == (reason == MeleeDispatchReason::kRear));
            for (const int idx : {2, 3}) CHECK(st.units[idx].attackedFromDir[size_t(dir)] == (weapon == 502));
            return std::pair{st.units[2].men, st.units[3].men};
        };
        const auto ordinary = run(MeleeDispatchReason::kOrdinary, 400);
        const auto boosted = run(MeleeDispatchReason::kOrdinary, 600);
        REQUIRE(ordinary.first > boosted.first);
        REQUIRE(ordinary.second > boosted.second);
        const auto expected = std::pair{ordinary.first, boosted.second};
        CHECK(run(MeleeDispatchReason::kRear, 400) == expected);
        CHECK(run(MeleeDispatchReason::kSurprise, 400) == expected);
    }
}

TEST_CASE("A Specialist marks both occupants when its target choice selects just one", "[flank67]") {
    const CombatFixture t;
    auto st = healthyCombatModel(t, {{1000, 0, kAttackerHex, 9008, 502, 200},
                                     {2000, 1, kDefenderHex, 9001, 501, 2000},
                                     {2001, 1, kDefenderHex, 9007, 505, 2000}}).state;
    for (auto& u : st.units) standInLine(u);
    AttackOptions opts;
    opts.choice = StackTargetChoice::kJustArtillery;
    FixedRng rng(20);
    const auto r = resolveAttack(st, 0, kDefenderHex,
                                 {t.unitTypes, t.weapons, t.map, t.tileInfo, t.terrFx, t.transFx}, rng, nullptr, opts);
    REQUIRE(r.ok);
    CHECK(r.defenderCount == 1);
    CHECK(r.defenderIdx == 2);
    const int dir = directionFromTarget(kAttackerHex);
    CHECK(st.units[1].attackedFromDir[size_t(dir)]);
    CHECK(st.units[2].attackedFromDir[size_t(dir)]);
}

TEST_CASE("Only a lone long-range defender takes the extra ranged fire multiplier", "[lone67]") {
    CombatFixture t;
    // The short wrapper runs Defender terrain damage before firing. Keep strength fixed here.
    for (auto& row : t.terrFx.rows) row.defendDamage7 = row.defendDamage8 = 0;
    // Keep the class fixed. 48eb59 tests the weapon's Range, independently of 00462700's severity.
    const auto check = [&](int shooter, int target, bool stacked, bool rear, int expectedFire) {
        CAPTURE(shooter, target, stacked, rear, expectedFire);
        std::vector<CombatUnitSpec> defenders{{2000, 1, kDefenderHex, 9001, target, 2000}};
        if (stacked) defenders.push_back({2001, 1, kDefenderHex, 9001, 501, 2000});
        auto st = pairState(t, shooter, defenders);
        for (auto& u : st.units) standInLine(u);
        st.units[2].attackedFromDir.fill(rear);
        const double severity = attackSeverity(st, 2, 0, expectedFire, t.unitTypes, t.weapons, t.terrFx,
                                                t.transFx, t.tileInfo, t.map, {});
        const int expectedKills = roundHalfAway(effectiveStrength(st.units[2]) * severity);
        AttackTestSeam seam;
        seam.attackerFirePower = {400};
        seam.defenderFirePower = {0};
        seam.noLeaderHit = true;
        AttackOptions opts;
        opts.testSeam = &seam;
        FixedRng rng(20);
        const auto r = resolveAttack(st, 0, kDefenderHex,
                                     {t.unitTypes, t.weapons, t.map, t.tileInfo, t.terrFx, t.transFx}, rng, nullptr, opts);
        REQUIRE(r.ok);
        CHECK(2000 - st.units[2].men == expectedKills);
    };
    check(505, 505, false, false, 600);
    check(505, 505, false, true, 900);
    check(505, 505, true, false, 300);
    check(505, 502, false, false, 400);
    check(502, 505, false, false, 400);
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

TEST_CASE("The order notices use the original bodies and titles 382 and 385", "[stage16][notice]") {
    CHECK(std::string(ladderNoticeTitle(382)) == "NOTICE");
    CHECK(std::string(ladderNoticeTitle(385)) == "SURPRISE ATTACK !!!");
    CHECK(std::string(ladderNoticeBody(20)) ==
          "The attack is coming from behind.\nDefender: brace yourself for heavy casualties.");
    CHECK(std::string(ladderNoticeBody(21)) == "We have caught 'em with their britches down boys, have at 'em!");
    CHECK(std::string(ladderNoticeBody(48)) == "We have caught them limbered up!\nButcher them, men!");
    CHECK(std::string(ladderNoticeBody(26)) == "The defenders have no ammunition,\nand are looking for a hole to hide in.");
    CHECK(std::string(ladderNoticeBody(49)) == "The cannons being attacked cannot return fire.\nThe unit has no shells.");
    CHECK(ladderNoticeTitle(20) == nullptr);
    CHECK(ladderNoticeBody(382) == nullptr);
}

TEST_CASE("The melee ammunition notice uses the first empty occupant's weapon range", "[notice]") {
    const CombatFixture t;
    for (const int attackerWeapon : {501, 505}) {
        CAPTURE(attackerWeapon);
        BattleState st = pairState(t, attackerWeapon, {{2000, 1, kDefenderHex, 9001, 501, 2000},
                                                      {2001, 1, kDefenderHex, 9007, 505, 2000}});
        const auto notice = [&] { return orderAmmunitionNotice(st, st.units[0], kDefenderHex, t.weapons); };
        CHECK_FALSE(notice());
        st.units[3].supply = 0;
        if (attackerWeapon == 505) {
            CHECK_FALSE(notice());  // ranged orders never issue this notice
        } else {
            CHECK(notice() == LadderNotice{382, 49});
            st.units[2].supply = -1;
            CHECK(notice() == LadderNotice{382, 26});
        }
    }
}

TEST_CASE("orderLadderNotice: rear gives NOTICE/20 in both ladders; surprise gives 21, or 48 in the melee ladder when "
          "that occupant's weapon Range > 1; the ranged ladder gives 21 always",
          "[stage16][notice]") {
    const CombatFixture t;
    for (const int occupantWeapon : {501, 505}) {
        for (const LadderKind ladder : {LadderKind::kMelee, LadderKind::kRanged}) {
            CAPTURE(occupantWeapon, int(ladder));
            BattleState st = pairState(t, 501, {{2000, 1, kDefenderHex, 9001, occupantWeapon, 2000}});
            const LadderNotice expectedSurprise{
                385, ladder == LadderKind::kMelee && occupantWeapon == 505 ? 48 : 21};
            CHECK(orderLadderNotice(st, kAttackerHex, kDefenderHex, ladder, t.unitTypes, t.weapons, t.map) ==
                  expectedSurprise);
            standInLine(st.units[2]);
            CHECK_FALSE(orderLadderNotice(st, kAttackerHex, kDefenderHex, ladder, t.unitTypes, t.weapons, t.map));
            st.units[2].attackedFromDir[size_t(oppositeHexDirection(directionFromTarget(kAttackerHex)))] = true;
            CHECK(orderLadderNotice(st, kAttackerHex, kDefenderHex, ladder, t.unitTypes, t.weapons, t.map) ==
                  LadderNotice{382, 20});
        }
    }
}

TEST_CASE("orderLadderNotice walks the occupants in cell order and stops at the first non-zero; the second occupant "
          "can produce it; nothing is marked",
          "[stage16][notice]") {
    const CombatFixture t;
    const int opposite = oppositeHexDirection(directionFromTarget(kAttackerHex));
    SECTION("[artillery in line, infantry in formation 0]: surprise from the second") {
        BattleState st = pairState(t, 501, {{2001, 1, kDefenderHex, 9007, 501, 2000},
                                            {2000, 1, kDefenderHex, 9001, 501, 2000}});
        standInLine(st.units[2]);
        const BattleState before = st;
        CHECK(orderLadderNotice(st, kAttackerHex, kDefenderHex, LadderKind::kMelee, t.unitTypes, t.weapons, t.map) ==
              LadderNotice{385, 21});
        CHECK(st == before);
    }
    SECTION("[infantry attacked from behind, artillery in formation 0]: rear from the first") {
        BattleState st = pairState(t, 501, {{2000, 1, kDefenderHex, 9001, 501, 2000},
                                            {2001, 1, kDefenderHex, 9007, 501, 2000}});
        standInLine(st.units[2]);
        st.units[2].attackedFromDir[size_t(opposite)] = true;
        CHECK(orderLadderNotice(st, kAttackerHex, kDefenderHex, LadderKind::kMelee, t.unitTypes, t.weapons, t.map) ==
              LadderNotice{382, 20});
    }
}

TEST_CASE("orderLadderNotice reads the direction from the attack-from hex, through 00434230 for a distant attacker",
          "[stage16][notice]") {
    const CombatFixture t(12, 12);
    BattleState st = pairState(t, 501, {{2000, 1, kDefenderHex, 9001, 501, 2000}});
    standInLine(st.units[2]);
    SECTION("the approach hex of a move-and-attack, not the attacker's own hex") {
        st.units[2].attackedFromDir[size_t(oppositeHexDirection(directionFromTarget(kOppositeHex)))] = true;
        CHECK(orderLadderNotice(st, kOppositeHex, kDefenderHex, LadderKind::kMelee, t.unitTypes, t.weapons, t.map) ==
              LadderNotice{382, 20});
        CHECK_FALSE(orderLadderNotice(st, kAttackerHex, kDefenderHex, LadderKind::kMelee, t.unitTypes, t.weapons,
                                      t.map));
    }
    SECTION("a gun three hexes away: the line-of-sight direction") {
        const int gunHex = 503;
        const int dir = hexFacingDirection(kDefenderHex, gunHex, t.map);
        REQUIRE(hexDistance(gunHex, kDefenderHex) == 3);
        st.units[2].attackedFromDir[size_t(oppositeHexDirection(dir))] = true;
        CHECK(orderLadderNotice(st, gunHex, kDefenderHex, LadderKind::kRanged, t.unitTypes, t.weapons, t.map) ==
              LadderNotice{382, 20});
    }
}

TEST_CASE("planAttack carries the ladder notice on a code-0 plan, melee and ranged", "[stage16][notice]") {
    const CombatFixture t;
    const auto plan = [&](BattleState& st) {
        return planAttack(st, 0, kDefenderHex, t.unitTypes, t.weapons, t.map, t.tileInfo, t.terrFx, t.transFx, {});
    };
    SECTION("melee on a surprise target: {385, 21}; in line: none") {
        BattleState st = pairState(t, 501, {{2000, 1, kDefenderHex, 9001, 501, 2000}});
        standInLine(st.units[0]);
        passMeleeLadder(st.units[0]);
        const AttackPlanResult surprise = plan(st);
        REQUIRE(surprise.plan);
        CHECK(surprise.plan->ladderNotice == LadderNotice{385, 21});
        standInLine(st.units[2]);
        const AttackPlanResult ordinary = plan(st);
        REQUIRE(ordinary.plan);
        CHECK_FALSE(ordinary.plan->ladderNotice);
    }
    SECTION("ranged (a Range-5 gun three hexes away) on a target attacked from behind: {382, 20}") {
        BattleModel model = rangedGrindModel(t);
        BattleState& st = model.state;
        standInLine(st.units[1]);
        const int dir = hexFacingDirection(3, 0, t.map);
        st.units[1].attackedFromDir[size_t(oppositeHexDirection(dir))] = true;
        const AttackPlanResult ranged =
            planAttack(st, 0, 3, t.unitTypes, t.weapons, t.map, t.tileInfo, t.terrFx, t.transFx, {});
        REQUIRE(ranged.plan);
        CHECK(ranged.plan->ladderNotice == LadderNotice{382, 20});
    }
}

TEST_CASE("[corpus] 00498990 step 1 can refuse a lifted melee attacker on shipped data (lane B Q-B1 corpus "
          "model): CROSS1 1015 at 4127, FRED4 2035, the MCDL2 stack 1008/1014 at 2519",
          "[stage16][decision][corpus]") {
    const std::filesystem::path root = cwg2::test::corpusDataRoot();
    if (!std::filesystem::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const cwg2::test::CorpusRuleTables tables = cwg2::test::loadCorpusRuleTables(paths);
    struct Case {
        const char* scenario;
        int rosterId;
    };
    // While a lone unit stands in its cell, step 1 admits it (the lone occupant is the unit); lifted, the cell
    // no longer holds it and the Flee test (or, for the stack, the stack-pair test against its mate) decides,
    // which these units fail, so 00498990 goes on to step 2 or 3.
    for (const Case& c : {Case{"CROSS1", 1015}, Case{"FRED4", 2035}, Case{"MCDL2", 1008}, Case{"MCDL2", 1014}}) {
        CAPTURE(c.scenario, c.rosterId);
        BattleModel model(loadScenarioSet(paths, paths.scenarioDir() / (std::string(c.scenario) + ".NSC")));
        const std::optional<int> idx = unitIndexByRosterId(model.state, model.set.roster, c.rosterId);
        REQUIRE(idx.has_value());
        const int hex = model.state.units[size_t(*idx)].hexId;
        const RuleTables t = tables.view(model.set.map);
        const auto [col, row] = hexColRow(hex);
        const int defenderHex = hexIdOf(hexNeighbors(col, row)[0].first, hexNeighbors(col, row)[0].second);
        if (model.state.unitsAt(hex).size() == 1)  // a stacked unit fails step 1 either way (4dcaa5)
            CHECK(chooseAttackerRelocation(model.state, *idx, hex, defenderHex, t).hexId == hex);
        model.state.moveUnit(*idx, kLiftedHexId);
        CHECK_FALSE(admitsOnOriginalMap(model.state, *idx, hex, t));
        // 00498990 still re-places the lifted attacker somewhere on the board (step 2, step 3, or the port
        // bound S15-B1 keeping its hex when step 3 finds nothing).
        relocateBrokenAttacker(model.state, *idx, 0, hex, defenderHex, t);
        const int placed = model.state.units[size_t(*idx)].hexId;
        CHECK(placed != kLiftedHexId);
        const std::vector<int>& there = model.state.unitsAt(placed);
        CHECK(std::find(there.begin(), there.end(), *idx) != there.end());
    }
}

TEST_CASE("Short and long fire apply each defender's prediction before the shot", "[prediction67]") {
    CombatFixture t;
    for (auto& row : t.terrFx.rows) row.defendDamage7 = row.defendDamage8 = 0;
    for (int weapon : {502, 505}) {
        CAPTURE(weapon);
        auto st = pairState(t, weapon, {{2000, 1, kDefenderHex, 9001, 501, 2000},
                                        {2001, 1, kDefenderHex, 9001, 501, 2000}});
        for (auto& u : st.units) standInLine(u);
        auto& second = st.units[3];
        second.stat8 = 1;  // 464362: forced pre-fire rout
        const auto losses = [&](int idx, int amount, int prediction) {
            const double severity = attackSeverity(st, idx, 0, amount, t.unitTypes, t.weapons, t.terrFx,
                                                    t.transFx, t.tileInfo, t.map, {.victimSlotOutcome = prediction});
            return roundHalfAway(effectiveStrength(st.units[idx]) * severity);
        };
        const int firstLoss = losses(2, weapon == 502 ? 401 : 301, 0);
        const int secondLoss = losses(3, weapon == 502 ? 201 : 150, 2);  // round once after both factors
        AttackTestSeam seam;
        seam.attackerFirePower = {401};
        seam.noLeaderHit = true;
        AttackOptions opts;
        opts.testSeam = &seam;
        FixedRng rng(40);
        const auto result = resolveAttack(st, 0, kDefenderHex,
                                          {t.unitTypes, t.weapons, t.map, t.tileInfo, t.terrFx, t.transFx},
                                          rng, nullptr, opts);
        REQUIRE(result.ok);
        CHECK(result.defenderPreFireOutcome == std::array<int, 2>{0, 2});
        CHECK(result.defenderCasualties == firstLoss + secondLoss);
        CHECK(2000 - st.units[2].men == firstLoss);
        CHECK(result.defenderOutcomeKind == CombatOutcomeKind::kNone);
        REQUIRE(result.defenderBreaks.size() == 1);
        CHECK(result.defenderBreaks.front().unitIdx == 3);
        CHECK(result.defenderBreaks.front().kind == CombatOutcomeKind::kRout);
    }
}

TEST_CASE("Only short fire retains a retreat prediction when the later check would stand", "[prediction67][rangebreak42]") {
    CombatFixture t;
    for (auto& row : t.terrFx.rows) row.defendDamage7 = row.defendDamage8 = 0;
    for (const int weapon : {502, 505}) {
        CAPTURE(weapon);
        auto st = healthyCombatModel(t, {{1000, 0, kAttackerHex, 9001, weapon, 3000},
                                         {2000, 1, kDefenderHex, 9001, 501, 1000}}).state;
        for (auto& u : st.units) standInLine(u);
        st.units[1].historyStat = -55;  // morale 73: above 1.15 but below 1.20
        AttackTestSeam seam;
        seam.attackerFirePower = {0};
        seam.defenderFirePower = {0};
        seam.noLeaderHit = true;
        AttackOptions opts;
        opts.testSeam = &seam;
        FixedRng rng(40);
        const auto result = resolveAttack(st, 0, kDefenderHex,
                                          {t.unitTypes, t.weapons, t.map, t.tileInfo, t.terrFx, t.transFx},
                                          rng, nullptr, opts);
        REQUIRE(result.ok);
        REQUIRE(result.defenderPreFireOutcome[0] == 1);
        CHECK(result.defenderOutcomeKind == (weapon == 502 ? CombatOutcomeKind::kRetreat : CombatOutcomeKind::kNone));
        CHECK(st.units[1].historyStat == (weapon == 502 ? -57 : -55));
        CHECK(st.units[0].historyStat == (weapon == 502 ? 2 : 0));
    }
}

TEST_CASE("One forward draw feeds both defenders and only short fire carries the first bonus", "[shared67]") {
    CombatFixture t;
    t.weapons = weaponsWithIndirect();
    for (auto& row : t.terrFx.rows) row.defendDamage7 = row.defendDamage8 = 0;
    for (int weapon : {502, 505, 506}) {
        CAPTURE(weapon);
        auto st = pairState(t, weapon, {{2000, 1, kDefenderHex, 9001, 501, 2000},
                                        {2001, 1, kDefenderHex, 9001, 501, 2000}});
        if (weapon != 502) st.moveUnit(0, 200);
        standInLine(st.units[0]);
        standInLine(st.units[3]);  // only the first defender is surprised
        st.units[2].spotted = true;
        st.units[3].spotted = false;
        AttackTestSeam seam;
        seam.attackerFirePower = {400, 7};  // consuming the second entry would change the loss
        seam.noLeaderHit = true;
        AttackOptions opts;
        opts.testSeam = &seam;
        if (weapon == 506) opts.indirect = IndirectShot{kDefenderHex, true, kDefenderHex, true, 1};
        const auto loss = [&](int idx, int amount) {
            const auto severity = attackSeverity(st, idx, 0, amount, t.unitTypes, t.weapons, t.terrFx,
                                                 t.transFx, t.tileInfo, t.map, {});
            return roundHalfAway(effectiveStrength(st.units[idx]) * severity);
        };
        // Short carries 400 x 1.5. Long starts each slot at 400 x .75.
        // Only the unspotted second defender takes the additional .55 factor.
        const int first = loss(2, weapon == 502 ? 600 : 450);
        const int second = loss(3, weapon == 502 ? 600 : weapon == 505 ? 300 : 165);
        ScriptedRng rng({20});
        const auto result = resolveAttack(st, 0, kDefenderHex,
                                          {t.unitTypes, t.weapons, t.map, t.tileInfo, t.terrFx, t.transFx},
                                          rng, nullptr, opts);
        REQUIRE(result.ok);
        REQUIRE(result.defenderCount == 2);
        // Long fire rolls both defender estimates before the single shared shot.
        CHECK(std::count(rng.calls.begin(), rng.calls.end(), std::pair{0, 39}) == (weapon == 502 ? 1 : 3));
        CHECK(2000 - st.units[2].men == first);
        CHECK(2000 - st.units[3].men == second);
    }
}

TEST_CASE("Long fire discards the first roll against a single defender", "[shared67]") {
    CombatFixture t;
    const auto loss = [&](int estimate, int forward) {
        auto st = pairState(t, 505, {{2000, 1, kDefenderHex, 9001, 501, 2000}});
        st.moveUnit(0, 200);
        standInLine(st.units[0]);
        standInLine(st.units[2]);
        ScriptedRng rng({estimate, forward});
        AttackTestSeam seam;
        seam.noLeaderHit = true;
        AttackOptions opts;
        opts.testSeam = &seam;
        const auto result = resolveAttack(st, 0, kDefenderHex,
                                          {t.unitTypes, t.weapons, t.map, t.tileInfo, t.terrFx, t.transFx},
                                          rng, nullptr, opts);
        REQUIRE(result.ok);
        REQUIRE(std::count(rng.calls.begin(), rng.calls.end(), std::pair{0, 39}) == 2);
        return result.defenderCasualties;
    };
    CHECK(loss(0, 39) == loss(39, 39));
    CHECK(loss(0, 39) > loss(0, 0));
}

TEST_CASE("The defending computer answers withdrawal only in the top four percent", "[aiwithdraw11]") {
    ScriptedRng rng({31457, 31458, 32767});
    CHECK_FALSE(aiWithdrawArtillery(rng));
    CHECK(aiWithdrawArtillery(rng));
    CHECK(aiWithdrawArtillery(rng));
    CHECK(rng.calls == std::vector<std::pair<int, int>>{{0, 32767}, {0, 32767}, {0, 32767}});
}

TEST_CASE("A heavy neighbor blocks the artillery question for the entire hex", "[aiwithdraw11]") {
    CombatFixture t;
    auto st = pairState(t, 505, {{2000, 1, kDefenderHex, 9001, 501, 1000},
                                {2001, 1, kDefenderHex, 9007, 505, 1000}});
    const auto ask = [&] { return canWithdrawArtillery(st, 0, kDefenderHex, t.unitTypes, t.weapons); };
    REQUIRE(ask());
    auto& cls = t.unitTypes.rows[0][size_t(findColumn(t.unitTypes, "class"))];
    for (int heavy : {9, 10}) {
        cls = std::to_string(heavy);
        CHECK_FALSE(ask());
    }
    cls = "1";
    st.units[0].side = 1;
    CHECK_FALSE(ask());
    st.units[0].side = 0;
    st.units[0].weaponIdx = st.units[2].weaponIdx;
    CHECK_FALSE(ask());
}
