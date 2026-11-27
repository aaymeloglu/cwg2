#include <catch2/catch_test_macros.hpp>

#include <array>
#include <set>

#include "corpus_util.h"
#include "gamedata/gamedata_paths.h"
#include "rules/attack_plan.h"
#include "rules_test_util.h"

using namespace cwg2;
using cwg2::rules_test::kBeginnerNoLog;

TEST_CASE("Real UNITTYPE projector and Grass approach contract", "[corpus][stage13][approach][zoc]") {
    const auto root = test::corpusDataRoot();
    if (!std::filesystem::exists(root / "CWG2DATA"))
        SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const auto types = loadSpreadTable(paths.spreadDir() / "UNITTYPE.TXT");
    const auto weapons = loadSpreadTable(paths.spreadDir() / "WEAPON.TXT");
    const auto tiles = loadTileInfo(paths.spreadDir() / "TILEINFO.TXT");
    const auto terrain = loadTerrFx(paths.spreadDir() / "TERRFX.TXT");
    const auto trans = loadTransFx(paths.spreadDir() / "TRANSFX.TXT");
    const auto rowForId = [](const SpreadTable& table, int id) {
        const int column = findColumn(table, "ID");
        for (size_t i = 0; i < table.rows.size(); ++i)
            if (cellIntAt(table, int(i), column, -1) == id) return int(i);
        return -1;
    };
    // Literal original-table tuples, independently pinned in orders.md:
    // ID, class, MP, Form Change, ZOC. Never derive expectations from a plan.
    for (const auto& expected : std::array<std::array<int, 5>, 5>{{
             {1001,1,13,1,1}, {1002,2,9,1,0}, {1003,3,15,0,1},
             {1004,5,18,1,1}, {1008,9,6,0,1}}}) {
        INFO("UNITTYPE ID=" << expected[0]);
        const int row = rowForId(types, expected[0]);
        REQUIRE(row >= 0);
        CHECK(types.cellInt(row, "class") == expected[1]);
        CHECK(types.cellInt(row, "MP") == expected[2]);
        CHECK(types.cellInt(row, "Form Change") == expected[3]);
        CHECK(types.cellInt(row, "ZOC") == expected[4]);
    }
    std::set<int> rangeOne;
    for (size_t i = 0; i < weapons.rows.size(); ++i)
        if (cellIntAt(weapons, int(i), findColumn(weapons, "ID"), -1) > 0 &&
            cellIntAt(weapons, int(i), findColumn(weapons, "Range"), -1) == 1)
            rangeOne.insert(weapons.cellInt(i, "ID"));
    CHECK(rangeOne == std::set<int>{200,201,202,600,601,602,603});
    for (const auto& expected : std::array<std::array<int, 5>, 4>{{
             {1,0,3,3,0}, {1,1,4,4,7}, {3,0,3,0,8}, {5,0,3,5,10}}}) {
        INFO("Grass class=" << expected[0] << " formation=" << expected[1]);
        const auto* row = terrain.find(1, expected[0], expected[1]);
        REQUIRE(row);
        CHECK(row->move == expected[2]);
        CHECK(row->form == expected[3]);
        CHECK(row->attack == expected[4]);
    }

    auto map = rules_test::makeUniformMap(5, 6);
    // Invalid tile -1 blocks every alternative route without editing assets.
    for (auto& hex : map.hexes) rules_test::setHexTerrain(hex, -1, tiles);
    for (int id : {101,102,103,104}) rules_test::setHexTerrain(map.hexes[size_t(id / 100 * 6 + id % 100)], 1, tiles);
    BattleState state;
    BattleUnit attacker;
    attacker.rosterIndex = 0; attacker.side = 0; attacker.hexId = 101;
    attacker.unitTypeIdx = rowForId(types, 1001); attacker.weaponIdx = rowForId(weapons, 101);
    REQUIRE(attacker.unitTypeIdx >= 0); REQUIRE(attacker.weaponIdx >= 0);
    REQUIRE(weapons.cellInt(attacker.weaponIdx, "Range") == 0);
    attacker.formation = 0; attacker.mp = 13; attacker.supply = 8;
    attacker.men = attacker.origMen = 100;
    attacker.stat7 = attacker.stat8 = attacker.stat9 = attacker.stat10 = attacker.stat11 = 90;
    state.addUnit(attacker);
    auto defender = attacker;
    defender.rosterIndex = 1; defender.side = 1; defender.hexId = 103;
    defender.unitTypeIdx = rowForId(types, 1002); // ZOC0 isolates affordability.
    REQUIRE(defender.unitTypeIdx >= 0);
    state.addUnit(defender);
    const auto before = state;
    const auto one = planAttack(state, 0, 103, types, weapons, map, tiles, terrain, trans, AttackEligibilityOptions{});
    REQUIRE(one.result.ok); REQUIRE(one.plan);
    const auto& p = *one.plan;
    CHECK(p.fromHexId == 102); CHECK(p.movement.path == std::vector<int>{102});
    CHECK(p.movement.terrainCost == 3); CHECK(p.movement.executionDebit == 3);
    CHECK(p.movement.resultMp == 10); CHECK(p.needsReform);
    CHECK(p.formationCost == 3); CHECK(p.resultFormation == 1);
    CHECK(p.mpAfterFormation == 7); CHECK(p.attackCostResolved);
    CHECK(p.attackCost == 7); CHECK(p.mpAfterAttackBudget == 0);
    CHECK(state == before);
    auto executed = state;
    UndoStack undo;
    REQUIRE(executeMovePath(executed, 0, p.movement.path, {types, weapons, map, tiles, terrain, trans}, &undo).ok);
    CHECK(executed.units[0].hexId == 102); CHECK(executed.units[0].mp == 10);
    REQUIRE(prepareAttackFormation(executed, 0, {types, weapons, map, tiles, terrain, trans}, kBeginnerNoLog).ok);
    CHECK(executed.units[0].formation == 1); CHECK(executed.units[0].mp == 7);

    state.moveUnit(1, 104);
    const auto twoBefore = state;
    const auto movement = previewMovePath(state, 0, std::vector<int>{102,103}, types, map, tiles, terrain, trans);
    REQUIRE(movement.result.ok); CHECK(movement.terrainCost == 6);
    CHECK(movement.executionDebit == 6); CHECK(movement.resultMp == 7);
    const auto form = computeAttackFormationPreview(103, 0, 7, attacker.unitTypeIdx,
        attacker.weaponIdx, types, weapons, map, tiles, terrain, trans);
    REQUIRE(form.ok); CHECK(form.cost == 3); CHECK(form.resultMp == 4);
    const auto two = planAttack(state, 0, 104, types, weapons, map, tiles, terrain, trans, AttackEligibilityOptions{});
    CHECK_FALSE(two.result.ok); CHECK_FALSE(two.plan); CHECK(state == twoBefore);

    // Separate real-type projection vector, no affordability gate involved.
    state.moveUnit(1, 201);
    state.units[1].unitTypeIdx = rowForId(types, 1001);
    state.units[1].formation = 1;
    CHECK(isZocHex(state, 0, 102, types, map));
    state.units[1].formation = 0;
    CHECK_FALSE(isZocHex(state, 0, 102, types, map));
    state.units[1].unitTypeIdx = rowForId(types, 1003);
    CHECK(isZocHex(state, 0, 102, types, map));
}
