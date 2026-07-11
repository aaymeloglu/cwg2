// Tests for rules/movement.h (Stage 6 Task 8): moveCost's TileInfo->TerrFx
// bit->TerrFxTable chain, legalMoves' Dijkstra flood-fill (MP budget,
// enemy-occupied exclusion, stacking-cap exclusion), computeMovePath,
// executeMove's atomic commit (MP spend + vpOwner writes + BattleState::
// moveUnit), and UndoStack's multi-level restore. Scaffolding shared with
// battle_state_test.cpp/turn_test.cpp via rules_test_util.h (Task 8's own
// quality-review duty, see that header's citation).
#include <catch2/catch_test_macros.hpp>

#include <vector>

#include "gamedata/game_set.h"
#include "gamedata/map.h"
#include "gamedata/roster.h"
#include "gamedata/scenario.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "rules/battle_state.h"
#include "rules/movement.h"
#include "rules_test_util.h"

using namespace cwg2;
using cwg2::rules_test::makeSet;
using cwg2::rules_test::makeUnit;

namespace {

// UNITTYPE.TXT stand-in: id 9001/9002 both class 1, MP col unused here
// (movePoints comes straight off the UnitRecord's own field, per
// buildBattleState -- "class" is the only column moveCost reads).
SpreadTable makeUnitTypes() {
    SpreadTable t;
    t.header = {"ID", "MP", "Class"};
    t.rows = {{"9001", "5", "1"}, {"9002", "5", "1"}};
    return t;
}

// A uniform battlefield: every hex is tile id 1 ("Grass", TerrFx bit 1),
// cols x rows in size.
ScenarioMap makeUniformMap(int cols, int rows) {
    ScenarioMap map;
    map.info.xsize = cols;
    map.info.ysize = rows;
    map.hexes.assign(size_t(cols) * size_t(rows), MapHex{});
    for (int c = 0; c < cols; ++c) {
        for (int r = 0; r < rows; ++r) {
            MapHex hex;
            hex.hexId = c * 100 + r;
            hex.tileId = 1;
            hex.list3 = {99999, 99999, 99999, 99999};
            map.hexes[size_t(c) * size_t(rows) + size_t(r)] = hex;
        }
    }
    return map;
}

TileInfoTable makeUniformTileInfo() {
    static std::string kTsv =
        "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
        "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
        "1\t1\tGrass\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";
    return parseTileInfo(reinterpret_cast<const uint8_t*>(kTsv.data()), kTsv.size(), "TILEINFO.TXT");
}

// TERRFX.TXT stand-in: terrain id 1 (Grass), unit class 1, both formations,
// a uniform move cost of `cost` (default 1, so a test's mp budget maps
// directly onto a step count).
TerrFxTable makeUniformTerrFx(int cost = 1) {
    const std::string kHeader =
        " ID\tName\tClass\tFormation\tDescription\tContig?\tMove\tForm\tAttack\tFlee\tDig In?\tRest\t"
        "Prepared\tNatural\tO-Move \tH-Move\tMorale\tO-Form\tH-Form\tO-digin\tH-digin\tO-Rest\tH-Rest\t"
        "O-Attack\tH-Attack\tO-Defend\tH-Defend\tName\tDescription\r\n";
    const std::string kRow0 = "1\tGrass\t1\t0\tGrass\t0\t" + std::to_string(cost) +
                              "\t3\t0\t3\t0\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tGrass\r\n";
    const std::string kRow1 = "1\tGrass\t1\t1\tGrass\t0\t" + std::to_string(cost) +
                              "\t3\t0\t3\t0\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tGrass\r\n";
    const std::string tsv = kHeader + kRow0 + kRow1;
    return parseTerrFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TERRFX.TXT");
}

}  // namespace

TEST_CASE("moveCost resolves TileInfo -> effective TerrFx bit -> TerrFxTable row") {
    const SpreadTable unitTypes = makeUnitTypes();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/4);

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/0, 0, 9001, /*movePoints=*/10)}, unitTypes);
    BattleState st = buildBattleState(set);
    REQUIRE(st.units.size() == 1);

    CHECK(moveCost(st.units[0], unitTypes, map, tileInfo, terrFx, /*toHexId=*/1) == 4);
}

TEST_CASE("moveCost is blocked when the destination hex's tile id doesn't resolve") {
    const SpreadTable unitTypes = makeUnitTypes();
    ScenarioMap map = makeUniformMap(3, 3);
    map.hexes[0].tileId = 99999;  // no TileInfoTable row for this id
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, 101, 0, 9001)}, unitTypes);
    BattleState st = buildBattleState(set);
    CHECK(moveCost(st.units[0], unitTypes, map, tileInfo, terrFx, /*toHexId=*/0) == kBlockedMoveCost);
}

TEST_CASE("moveCost treats a NEGATIVE TerrFxTable Move value as impassable, not a literal cost") {
    // Real shipped data (not synthetic): TERRFX.TXT id 13 (River) carries
    // Move=-50 for most classes -- movement.cpp's own citation. A literal
    // negative cost would both be nonsensical and hang legalMoves' Dijkstra
    // (this exact bug was caught running this port against real BULL1
    // data).
    const SpreadTable unitTypes = makeUnitTypes();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/-50);

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/0, 0, 9001, /*movePoints=*/10)}, unitTypes);
    BattleState st = buildBattleState(set);
    CHECK(moveCost(st.units[0], unitTypes, map, tileInfo, terrFx, /*toHexId=*/1) == kBlockedMoveCost);
}

TEST_CASE("legalMoves terminates and excludes hexes reachable only through a negative-cost "
         "(impassable) terrain row -- the Dijkstra-hang regression") {
    const SpreadTable unitTypes = makeUnitTypes();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/-50);  // every hex "impassable"

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/202, 0, 9001, /*movePoints=*/5)}, unitTypes);
    BattleState st = buildBattleState(set);

    const auto reached = legalMoves(st, 0, unitTypes, map, tileInfo, terrFx);
    CHECK(reached.size() == 1);       // origin only -- nothing else is enterable
    CHECK(reached.count(202) == 1);
}

TEST_CASE("moveCost is blocked when TerrFxTable has no row for the unit's class") {
    const SpreadTable unitTypes = makeUnitTypes();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    // class 1 exists in TerrFx.TXT stand-in, but this unit resolves to class 2.
    SpreadTable unitTypesClass2 = unitTypes;
    unitTypesClass2.rows[0][2] = "2";
    const TerrFxTable terrFx = makeUniformTerrFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, 101, 0, 9001)}, unitTypesClass2);
    BattleState st = buildBattleState(set);
    CHECK(moveCost(st.units[0], unitTypesClass2, map, tileInfo, terrFx, /*toHexId=*/1) == kBlockedMoveCost);
}

TEST_CASE("legalMoves floods within the unit's MP budget on a uniform map") {
    const SpreadTable unitTypes = makeUnitTypes();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/1);

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/202, 0, 9001, /*movePoints=*/1)}, unitTypes);
    BattleState st = buildBattleState(set);

    const auto reached = legalMoves(st, 0, unitTypes, map, tileInfo, terrFx);
    // Origin + the 6 direct (col=2, even) neighbors -- battle/hex_geometry.h's
    // own even-column offsets: (2,1) (2,3) (3,1) (3,2) (1,1) (1,2).
    CHECK(reached.size() == 7);
    CHECK(reached.at(202) == 0);
    for (const int hexId : {201, 203, 301, 302, 101, 102}) {
        REQUIRE(reached.count(hexId) == 1);
        CHECK(reached.at(hexId) == 1);
    }
    CHECK(reached.count(200) == 0);  // 2 hex-steps away, exceeds mp=1
}

TEST_CASE("legalMoves excludes an enemy-occupied hex as a move destination") {
    const SpreadTable unitTypes = makeUnitTypes();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/1);

    ScenarioSet set = makeSet(
        {
            makeUnit(1000, 0, /*hexId=*/202, 0, 9001, /*movePoints=*/2),
            makeUnit(2000, 1, /*hexId=*/201, 0, 9002, /*movePoints=*/2),  // enemy, direct neighbor
        },
        unitTypes);
    BattleState st = buildBattleState(set);

    const auto reached = legalMoves(st, 0, unitTypes, map, tileInfo, terrFx);
    CHECK(reached.count(201) == 0);   // enemy-occupied -- never a move target
    CHECK(reached.count(203) == 1);   // an ordinary, unblocked neighbor stays reachable
}

TEST_CASE("legalMoves excludes a hex already at the 2-unit stacking cap") {
    const SpreadTable unitTypes = makeUnitTypes();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/1);

    ScenarioSet set = makeSet(
        {
            makeUnit(1000, 0, /*hexId=*/202, 0, 9001, /*movePoints=*/2),
            makeUnit(1001, 0, /*hexId=*/203, 0, 9001, /*movePoints=*/2),  // stacker 1, friendly
            makeUnit(1002, 0, /*hexId=*/203, 0, 9001, /*movePoints=*/2),  // stacker 2, hex now full
        },
        unitTypes);
    BattleState st = buildBattleState(set);

    const auto reached = legalMoves(st, 0, unitTypes, map, tileInfo, terrFx);
    CHECK(reached.count(203) == 0);   // full friendly hex -- blocked
    CHECK(reached.count(201) == 1);   // an ordinary neighbor stays reachable
}

TEST_CASE("computeMovePath returns the cheapest hex sequence, empty when unreachable") {
    const SpreadTable unitTypes = makeUnitTypes();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/1);

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/202, 0, 9001, /*movePoints=*/2)}, unitTypes);
    BattleState st = buildBattleState(set);

    // Direct neighbor: one-hex path.
    CHECK(computeMovePath(st, 0, unitTypes, map, tileInfo, terrFx, 301) == std::vector<int>{301});
    // Two-step path: (2,2) -[102]-> (1,2) -[3]-> (0,3), both hex-adjacency
    // steps verified by hand against battle/hex_geometry.h's own odd/even
    // column offsets.
    CHECK(computeMovePath(st, 0, unitTypes, map, tileInfo, terrFx, 3) == (std::vector<int>{102, 3}));
    // Unreachable (out of MP budget): empty.
    CHECK(computeMovePath(st, 0, unitTypes, map, tileInfo, terrFx, 400).empty());
}

TEST_CASE("executeMove commits atomically: relocates the unit, spends MP, flips vpOwner, pushes undo") {
    const SpreadTable unitTypes = makeUnitTypes();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/1);

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/202, 0, 9001, /*movePoints=*/3)}, unitTypes);
    BattleState st = buildBattleState(set);
    UndoStack undo;

    const OrderResult r = executeMove(st, 0, /*toHexId=*/3, unitTypes, map, tileInfo, terrFx, &undo);
    REQUIRE(r.ok);
    CHECK(st.units[0].hexId == 3);
    CHECK(st.units[0].mp == 1);  // 3 - (cost1 + cost1) along the 2-hex path
    CHECK(st.unitsAt(202).empty());
    CHECK(st.unitsAt(3) == std::vector<int>{0});
    CHECK(st.vpOwner.at(102) == 0);
    CHECK(st.vpOwner.at(3) == 0);
    CHECK_FALSE(undo.empty());
}

TEST_CASE("executeMove rejects an unreachable destination without mutating state") {
    const SpreadTable unitTypes = makeUnitTypes();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/1);

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/202, 0, 9001, /*movePoints=*/1)}, unitTypes);
    BattleState st = buildBattleState(set);
    UndoStack undo;

    const OrderResult r = executeMove(st, 0, /*toHexId=*/400, unitTypes, map, tileInfo, terrFx, &undo);
    CHECK_FALSE(r.ok);
    CHECK(st.units[0].hexId == 202);
    CHECK(st.units[0].mp == 1);
    CHECK(undo.empty());
}

TEST_CASE("undoLast restores position, MP, and vpOwner exactly") {
    const SpreadTable unitTypes = makeUnitTypes();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/1);

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/202, 0, 9001, /*movePoints=*/3)}, unitTypes);
    BattleState st = buildBattleState(set);
    UndoStack undo;
    REQUIRE(executeMove(st, 0, 3, unitTypes, map, tileInfo, terrFx, &undo).ok);

    REQUIRE(undo.undoLast(st));
    CHECK(st.units[0].hexId == 202);
    CHECK(st.units[0].mp == 3);
    CHECK(st.unitsAt(202) == std::vector<int>{0});
    CHECK(st.unitsAt(3).empty());
    CHECK(st.vpOwner.count(102) == 0);  // no owner before this move -> erased, not zeroed
    CHECK(st.vpOwner.count(3) == 0);
    CHECK(undo.empty());
}

TEST_CASE("UndoStack is multi-level: undoing restores the most recent action first, across units") {
    const SpreadTable unitTypes = makeUnitTypes();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/1);

    ScenarioSet set = makeSet(
        {
            makeUnit(1000, 0, /*hexId=*/202, 0, 9001, /*movePoints=*/3),
            makeUnit(1001, 0, /*hexId=*/0, 0, 9001, /*movePoints=*/3),
        },
        unitTypes);
    BattleState st = buildBattleState(set);
    UndoStack undo;

    REQUIRE(executeMove(st, 0, 301, unitTypes, map, tileInfo, terrFx, &undo).ok);  // unit A moves
    REQUIRE(executeMove(st, 1, 1, unitTypes, map, tileInfo, terrFx, &undo).ok);    // unit B moves

    REQUIRE(undo.undoLast(st));  // reverts B only
    CHECK(st.units[1].hexId == 0);
    CHECK(st.units[0].hexId == 301);  // A's move untouched

    REQUIRE(undo.undoLast(st));  // reverts A
    CHECK(st.units[0].hexId == 202);
    CHECK(undo.empty());
}

TEST_CASE("UndoStack::clear discards pending entries (the attack/dig-in/rest barrier hook)") {
    const SpreadTable unitTypes = makeUnitTypes();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/1);

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/202, 0, 9001, /*movePoints=*/3)}, unitTypes);
    BattleState st = buildBattleState(set);
    UndoStack undo;
    REQUIRE(executeMove(st, 0, 301, unitTypes, map, tileInfo, terrFx, &undo).ok);
    REQUIRE_FALSE(undo.empty());

    undo.clear();
    CHECK(undo.empty());
    CHECK_FALSE(undo.undoLast(st));
}
