// Tests for rules/movement.h (Stage 6 Task 8): moveCost's TileInfo->TransFx
// bit->TerrFxTable chain (sum across decomposed bits), legalMoves' Dijkstra
// flood-fill (MP budget, enemy-occupied exclusion, stacking-cap exclusion),
// computeMovePath, executeMove's atomic commit (MP spend + vpOwner writes +
// BattleState::moveUnit), and UndoStack's multi-level restore. Scaffolding
// shared with battle_state_test.cpp/turn_test.cpp via rules_test_util.h
// (Task 8's own quality-review duty, see that header's citation).
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <vector>

#include "combat_test_util.h"
#include "corpus_util.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/game_set.h"
#include "gamedata/map.h"
#include "gamedata/roster.h"
#include "gamedata/scenario.h"
#include "gamedata/spread.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "rules/battle_state.h"
#include "rules/movement.h"
#include "rules_test_util.h"

using namespace cwg2;
using cwg2::rules_test::makeSet;
using cwg2::rules_test::emptyWeaponTable;
using cwg2::rules_test::makeTwoRowTerrain;
using cwg2::rules_test::makeUniformMap;
using cwg2::rules_test::makeUnit;
using cwg2::rules_test::TwoRowTerrain;

namespace {

// TERRFX.TXT's real, verbatim header (including the genuine leading space
// on " ID" -- terrfx.cpp's own citation) -- hoisted here since 3 fixtures
// in this file each build their own synthetic TERRFX table (quality-review
// polish: was a repeated inline literal).
const std::string kTerrFxHeader =
    " ID\tName\tClass\tFormation\tDescription\tContig?\tMove\tForm\tAttack\tFlee\tDig In?\tRest\t"
    "Prepared\tNatural\tO-Move \tH-Move\tMorale\tO-Form\tH-Form\tO-digin\tH-digin\tO-Rest\tH-Rest\t"
    "O-Attack\tH-Attack\tO-Defend\tH-Defend\tName\tDescription\r\n";

// TRANSFX.TXT's real, verbatim header -- same hoisting reason as
// kTerrFxHeader above.
const std::string kTransFxHeader = "TerrFX ID\tIndex\tGraphic id\tLOS Block?\tName\t\tComment\r\n";

// UNITTYPE.TXT stand-in: id 9001/9002 both class 1, MP col unused here
// (movePoints comes straight off the UnitRecord's own field, per
// buildBattleState -- "class" is the only column moveCost reads).
SpreadTable makeUnitTypes() {
    SpreadTable t;
    t.header = {"ID", "MP", "Class"};
    t.rows = {{"9001", "5", "1"}, {"9002", "5", "1"}};
    return t;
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
    const std::string kRow0 = "1\tGrass\t1\t0\tGrass\t0\t" + std::to_string(cost) +
                              "\t3\t0\t3\t0\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tGrass\r\n";
    const std::string kRow1 = "1\tGrass\t1\t1\tGrass\t0\t" + std::to_string(cost) +
                              "\t3\t0\t3\t0\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tGrass\r\n";
    const std::string tsv = kTerrFxHeader + kRow0 + kRow1;
    return parseTerrFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TERRFX.TXT");
}

// Like makeUniformTerrFx, but with a row for EVERY class the Stack-pair gate
// tests below use as a MOVER (1 Infantry, 5 Cavalry -- Stage 10 Task 2b's
// own transit/endpoint split tests use Cavalry as the mover, matching
// Radford's real corpus class -- 7 Artillery, 9 Heavy Artillery, 11
// Frigate). moveCost resolves off the MOVER's own class only, never the
// occupant's, so an occupant-only class doesn't need a row here.
// makeUniformTerrFx's single class-1 row would silently block every
// non-infantry MOVER via moveCost's own "no row for this class" fallback
// BEFORE the stack-pair gate ever gets a chance to be the thing under test
// -- this fixture isolates the gate from that confound.
TerrFxTable makeStackTerrFx(int cost = 1) {
    std::string tsv = kTerrFxHeader;
    for (int cls : {1, 5, 7, 9, 11}) {
        for (int formation : {0, 1}) {
            tsv += "1\tGrass\t" + std::to_string(cls) + "\t" + std::to_string(formation) +
                   "\tGrass\t0\t" + std::to_string(cost) +
                   "\t3\t0\t3\t0\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tGrass\r\n";
        }
    }
    return parseTerrFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TERRFX.TXT");
}

// TRANSFX.TXT stand-in: the single-bit "Grass" row (bit 1 -> TERRFX id 1)
// every uniform-map fixture above needs to resolve moveCost's terrain-fx
// bit at all (spec-review fix round: this table, not a name-matching
// heuristic, is the real join -- gamedata/terrfx.h's own citation).
TransFxTable makeUniformTransFx() {
    const std::string tsv =
        kTransFxHeader + "1\t1\t0\t0\tGrass\t\t\"(Base terrain, can accept overlays)\"\r\n";
    return parseTransFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TRANSFX.TXT");
}

// Like makeUniformTerrFx, but the two Formation rows (0=march, 1=line) carry
// DISTINCT Move costs -- terrfx.h/orders.md §1's own 3-axis lookup
// (`gTerrFX[terrainFxId][class][formation]`, assert
// "gTerrFX[id][unit_class][formation].ID==id" 004edcf0), the mechanism a
// wrong initial formation would poison. Stage 7 Task 2's own coupling test
// below proves BattleUnit::formation (now seeded from .UDT field 18, not a
// hardcoded default) is what selects between these two rows.
TerrFxTable makeFormationSensitiveTerrFx(int marchCost, int lineCost) {
    const std::string kRow0 = "1\tGrass\t1\t0\tGrass\t0\t" + std::to_string(marchCost) +
                              "\t3\t0\t3\t0\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tGrass\r\n";
    const std::string kRow1 = "1\tGrass\t1\t1\tGrass\t0\t" + std::to_string(lineCost) +
                              "\t3\t0\t3\t0\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tGrass\r\n";
    const std::string tsv = kTerrFxHeader + kRow0 + kRow1;
    return parseTerrFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TERRFX.TXT");
}

// ---------------------------------------------------------------------------
// Stage 7 Wave 5 Task S: the UNITTYPE.TXT "Stack"-column pair gate
// (FUN_004dca30 + owner ruling, movement.h's own citation on both
// unitStackOf and stackPairAllowed).
//
// UNITTYPE.TXT id/class/Stack per the real corpus (iso/CWG2DATA/SPREAD/
// UNITTYPE.TXT, this task's own corpus-read): 1001 Infantry class1 Stack1,
// 1004 Cavalry class5 Stack1, 1006 Artillery class7 Stack2, 1008 Heavy
// Artillery class9 Stack0, 1010 Frigate class11 Stack0. Reused verbatim
// (same ids) as this file's own unit-type fixture below so (a)'s parse
// assertions read directly off real corpus values, not invented ones.
SpreadTable makeStackUnitTypes() {
    SpreadTable t;
    t.header = {"ID", "MP", "Class", "Stack"};
    t.rows = {
        {"1001", "13", "1", "1"},   // Infantry
        {"1004", "18", "5", "1"},   // Cavalry
        {"1006", "12", "7", "2"},   // Artillery
        {"1008", "6", "9", "0"},    // Heavy Artillery
        {"1010", "14", "11", "0"},  // Frigate (naval)
    };
    return t;
}

}  // namespace

TEST_CASE("moveCost resolves TileInfo -> TransFx bit -> TerrFxTable row") {
    const SpreadTable unitTypes = makeUnitTypes();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/4);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/0, 0, 9001, /*movePoints=*/10)}, unitTypes);
    BattleState st = buildBattleState(set);
    REQUIRE(st.units.size() == 1);

    CHECK(moveCost(st.units[0], unitTypes, map, tileInfo, terrFx, transFx, /*fromHexId=*/0, /*toHexId=*/1) == 4);
}

TEST_CASE("moveCost's formation axis is driven by the unit's SEEDED initial formation "
         "(Stage 7 Task 2: .UDT field 18, not a hardcoded default)") {
    // orders.md §1: gTerrFX is indexed [terrainFxId][class][formation] -- a
    // wrong initial formation poisons turn-1 MP math. This proves
    // buildBattleState's formation seed (roster.h's UnitRecord::formation,
    // .UDT field 18) is what reaches moveCost's terrFx.find lookup, using
    // two Move costs (13 for march/formation 0, 6 for line/formation 1) that
    // would silently pass if the coupling were broken or formation stayed
    // hardcoded at 0.
    const SpreadTable unitTypes = makeUnitTypes();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeFormationSensitiveTerrFx(/*marchCost=*/13, /*lineCost=*/6);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet(
        {
            makeUnit(1000, 0, /*hexId=*/0, 0, 9001, /*movePoints=*/20, 50, 50, /*formation=*/0),
            makeUnit(1001, 0, /*hexId=*/2, 0, 9001, /*movePoints=*/20, 50, 50, /*formation=*/1),
        },
        unitTypes);
    BattleState st = buildBattleState(set);
    REQUIRE(st.units.size() == 2);
    REQUIRE(st.units[0].formation == 0);  // [RE roster.h: field 18 == 0, march]
    REQUIRE(st.units[1].formation == 1);  // [RE roster.h: field 18 == 1, line]

    CHECK(moveCost(st.units[0], unitTypes, map, tileInfo, terrFx, transFx, /*fromHexId=*/0, /*toHexId=*/1) == 13);
    CHECK(moveCost(st.units[1], unitTypes, map, tileInfo, terrFx, transFx, /*fromHexId=*/2, /*toHexId=*/1) == 6);
}

TEST_CASE("moveCost sums the Move cost across EVERY decomposed bit of a multi-bit hex") {
    // A hex that's both "Grass" (bit 1 -> id 1) and "Road" (bit 256 -> id 6)
    // -- the original's own accumulation for an unauthored/decomposed combo
    // (re/export/decomp's 004149e0/00414b30 research, movement.cpp's own
    // citation): SUM each resolved id's own Move value, not pick one. The
    // shared map/tileInfo/transFx pieces that make hexId 1 decompose into
    // BOTH ids live in `rules_test::makeTwoRowTerrain` (hoisted alongside
    // orders_test.cpp's identical fixture, Stage 10 Task 5 quality fold) --
    // only this test's own Move-focused TerrFx rows stay local.
    const SpreadTable unitTypes = makeUnitTypes();
    const std::string terrFxTsv =
        kTerrFxHeader +
        "1\tGrass\t1\t0\tGrass\t0\t3\t3\t0\t3\t0\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tGrass\r\n"
        "6\tRoad\t1\t0\tRoad\t0\t1\t3\t0\t3\t0\t1\t0\t-1\t1\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tRoad\tRoad\r\n";
    const TwoRowTerrain fx = makeTwoRowTerrain(terrFxTsv);

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/0, 0, 9001, /*movePoints=*/10)}, unitTypes);
    BattleState st = buildBattleState(set);

    // hex (0,1) = hexId 1, mask = 1|256, resolves to ids {1,6}, Move 3+1=4.
    CHECK(moveCost(st.units[0], unitTypes, fx.map, fx.tileInfo, fx.terrFx, fx.transFx, /*fromHexId=*/0,
                   /*toHexId=*/1) == 4);
}

TEST_CASE("moveCost resolves a REAL multi-bit bridge combo DIRECTLY, staying passable despite "
         "River's own Move=-50 -- the round-2 regression this fix asked for") {
    // A hex that's Grass(1) + River(64) + Major Road(512) -- raw mask 577,
    // a REAL TRANSFX.TXT combo row (Index 22 "Maj Rd Bridge", terrfx_test.
    // cpp's own citation). If this decomposed instead of resolving 577
    // directly, River's own Move=-50 (movement.h's citation) would sum into
    // the total and wrongly block the bridge. Move=3 for id 22/class 1/
    // formation 0 is the REAL TERRFX.TXT value (not synthetic).
    const SpreadTable unitTypes = makeUnitTypes();
    ScenarioMap map = makeUniformMap(3, 3);
    // hex (0,1): base tile 1 (Grass) + River overlay (tile 2) + Major Road
    // overlay (tile 3).
    map.hexes[1].list3 = {2, 3, 99999, 99999};

    TileInfoTable tileInfo;
    {
        const std::string tsv =
            "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
            "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
            "1\t1\tGrass\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n"
            "2\t64\tRiver\t0\t1\t0\t9999999\t99\t1\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n"
            "3\t512\tMajor Road\t0\t2\t0\t9999999\t99\t1\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";
        tileInfo = parseTileInfo(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TILEINFO.TXT");
    }
    rules_test::setHexTerrain(map.hexes[1], 1, tileInfo);  // Lane D: u2 = 1|64|512 = 577

    TerrFxTable terrFx;
    {
        const std::string header =
            kTerrFxHeader +
            // id 13 (River): Move=-50 for class1/formation0 -- would block
            // if this hex ever decomposed instead of resolving directly.
            "13\tRiver\t1\t0\tRiver\t0\t-50\t3\t0\t3\t0\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tRiver\tRiver\r\n"
            // id 22 (Maj Rd Bridge), class1/formation0: real TERRFX.TXT
            // value, Move=3.
            "22\tMaj Rd Bridge\t1\t0\tMaj Rd Bridge\t0\t3\t3\t0\t3\t0\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tMaj Rd Bridge\tMaj Rd Bridge\r\n";
        terrFx = parseTerrFx(reinterpret_cast<const uint8_t*>(header.data()), header.size(), "TERRFX.TXT");
    }

    TransFxTable transFx;
    {
        const std::string tsv = kTransFxHeader +
                                "64\t13\t0\t0\tRiver\t\t\r\n"
                                "577\t22\t0\t0\tGrass/River/Major Road\t\t\r\n";  // direct combo row --
                                                                                 // no row for 1 or 512 alone
        transFx = parseTransFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TRANSFX.TXT");
    }

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/0, 0, 9001, /*movePoints=*/10)}, unitTypes);
    BattleState st = buildBattleState(set);

    // mask = 1|64|512 = 577, resolves DIRECTLY to id 22 (Move=3) -- NOT
    // blocked by River's own -50.
    CHECK(moveCost(st.units[0], unitTypes, map, tileInfo, terrFx, transFx, /*fromHexId=*/0, /*toHexId=*/1) == 3);
}

TEST_CASE("moveCost is blocked when the destination hex's tile id doesn't resolve") {
    const SpreadTable unitTypes = makeUnitTypes();
    ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    rules_test::setHexTerrain(map.hexes[0], 99999, tileInfo);  // no TileInfoTable row for this id
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, 101, 0, 9001)}, unitTypes);
    BattleState st = buildBattleState(set);
    CHECK(moveCost(st.units[0], unitTypes, map, tileInfo, terrFx, transFx, /*fromHexId=*/101, /*toHexId=*/0) ==
         kBlockedMoveCost);
}

TEST_CASE("moveCost treats a NEGATIVE summed Move total as impassable, not a literal cost") {
    // Real shipped data (not synthetic): TERRFX.TXT id 13 (River) carries
    // Move=-50 for most classes -- movement.h's own citation. A literal
    // negative cost would both be nonsensical and hang legalMoves' Dijkstra
    // (this exact bug was caught running this port against real BULL1
    // data).
    const SpreadTable unitTypes = makeUnitTypes();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/-50);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/0, 0, 9001, /*movePoints=*/10)}, unitTypes);
    BattleState st = buildBattleState(set);
    CHECK(moveCost(st.units[0], unitTypes, map, tileInfo, terrFx, transFx, /*fromHexId=*/0, /*toHexId=*/1) ==
         kBlockedMoveCost);
}

TEST_CASE("moveCost is blocked when the summed Move total is exactly ZERO (unlimbered artillery)") {
    // Spec-review fix round: 0045e900/0045c1e0's own callers gate on
    // `0 < cost`, strictly -- corpus-verified every "Unlimbered" artillery
    // formation row carries Move==0 even on plain Grass. The earlier
    // `< 0` threshold let deployed artillery move for free; this is the
    // regression test the fix round asked for.
    const SpreadTable unitTypes = makeUnitTypes();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/0);  // "Unlimbered" formation row shape
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/0, 0, 9001, /*movePoints=*/10)}, unitTypes);
    BattleState st = buildBattleState(set);
    CHECK(moveCost(st.units[0], unitTypes, map, tileInfo, terrFx, transFx, /*fromHexId=*/0, /*toHexId=*/1) ==
         kBlockedMoveCost);
}

TEST_CASE("legalMoves terminates and excludes hexes reachable only through a negative-cost "
         "(impassable) terrain row -- the Dijkstra-hang regression") {
    const SpreadTable unitTypes = makeUnitTypes();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/-50);  // every hex "impassable"
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/202, 0, 9001, /*movePoints=*/5)}, unitTypes);
    BattleState st = buildBattleState(set);

    const auto reached = legalMoves(st, 0, unitTypes, map, tileInfo, terrFx, transFx);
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
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, 101, 0, 9001)}, unitTypesClass2);
    BattleState st = buildBattleState(set);
    CHECK(moveCost(st.units[0], unitTypesClass2, map, tileInfo, terrFx, transFx, /*fromHexId=*/101, /*toHexId=*/1) ==
         kBlockedMoveCost);
}

TEST_CASE("legalMoves floods within the unit's MP budget on a uniform map") {
    const SpreadTable unitTypes = makeUnitTypes();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/1);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/202, 0, 9001, /*movePoints=*/1)}, unitTypes);
    BattleState st = buildBattleState(set);

    const auto reached = legalMoves(st, 0, unitTypes, map, tileInfo, terrFx, transFx);
    // Origin + the 6 direct (col=2, even) neighbors -- rules/movement.cpp's
    // hexNeighbors even-column branch: (col,row-1) (col+1,row) (col+1,row+1)
    // (col,row+1) (col-1,row+1) (col-1,row), i.e. (2,1) (3,2) (3,3) (2,3)
    // (1,3) (1,2) for (2,2) -- corrected parity, Stage 7 Task 9.
    CHECK(reached.size() == 7);
    CHECK(reached.at(202) == 0);
    for (const int hexId : {201, 302, 303, 203, 103, 102}) {
        REQUIRE(reached.count(hexId) == 1);
        CHECK(reached.at(hexId) == 1);
    }
    CHECK(reached.count(200) == 0);  // 2 hex-steps away, exceeds mp=1
    // The cost1 boundary above also stops at zero MP. A cost2 first edge
    // keeps that expansion guard permissive and isolates affordability.
    const auto expensive = legalMoves(st, 0, unitTypes, map, tileInfo,
                                     makeUniformTerrFx(/*cost=*/2), transFx);
    CHECK(expensive.size() == 1);
    CHECK(expensive.at(202) == 0);
}

TEST_CASE("legalMoves excludes an enemy-occupied hex as a move destination") {
    const SpreadTable unitTypes = makeUnitTypes();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/1);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet(
        {
            makeUnit(1000, 0, /*hexId=*/202, 0, 9001, /*movePoints=*/2),
            makeUnit(2000, 1, /*hexId=*/201, 0, 9002, /*movePoints=*/2),  // enemy, direct neighbor
        },
        unitTypes);
    BattleState st = buildBattleState(set);

    const auto reached = legalMoves(st, 0, unitTypes, map, tileInfo, terrFx, transFx);
    CHECK(reached.count(201) == 0);   // enemy-occupied -- never a move target
    CHECK(reached.count(203) == 1);   // an ordinary, unblocked neighbor stays reachable
}

TEST_CASE("legalMoves excludes a hex already at the 2-unit stacking cap") {
    const SpreadTable unitTypes = makeUnitTypes();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/1);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet(
        {
            makeUnit(1000, 0, /*hexId=*/202, 0, 9001, /*movePoints=*/2),
            makeUnit(1001, 0, /*hexId=*/203, 0, 9001, /*movePoints=*/2),  // stacker 1, friendly
            makeUnit(1002, 0, /*hexId=*/203, 0, 9001, /*movePoints=*/2),  // stacker 2, hex now full
        },
        unitTypes);
    BattleState st = buildBattleState(set);

    const auto reached = legalMoves(st, 0, unitTypes, map, tileInfo, terrFx, transFx);
    CHECK(reached.count(203) == 0);   // full friendly hex -- blocked
    CHECK(reached.count(201) == 1);   // an ordinary neighbor stays reachable
}

TEST_CASE("unitStackOf: UNITTYPE.TXT \"Stack\" column parses the real corpus values "
          "[RE UNITTYPE.TXT col 4]") {
    const SpreadTable unitTypes = makeStackUnitTypes();
    BattleUnit u;
    u.unitTypeIdx = 0;  // 1001 Infantry
    CHECK(unitStackOf(u, unitTypes) == 1);
    u.unitTypeIdx = 1;  // 1004 Cavalry
    CHECK(unitStackOf(u, unitTypes) == 1);
    u.unitTypeIdx = 2;  // 1006 Artillery
    CHECK(unitStackOf(u, unitTypes) == 2);
    u.unitTypeIdx = 3;  // 1008 Heavy Artillery
    CHECK(unitStackOf(u, unitTypes) == 0);
    u.unitTypeIdx = 4;  // 1010 Frigate
    CHECK(unitStackOf(u, unitTypes) == 0);
}

TEST_CASE("legalMoves: infantry cannot enter a cavalry-occupied friendly hex "
          "(Stack 1==1) [RE FUN_004dca30 + owner ruling]") {
    const SpreadTable unitTypes = makeStackUnitTypes();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeStackTerrFx(/*cost=*/1);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet(
        {
            makeUnit(1000, 0, /*hexId=*/202, 0, /*unitTypeId=*/1001, /*movePoints=*/2),  // infantry, mover
            makeUnit(1001, 0, /*hexId=*/203, 0, /*unitTypeId=*/1004, /*movePoints=*/2),  // cavalry occupant
        },
        unitTypes);
    BattleState st = buildBattleState(set);

    const auto reached = legalMoves(st, 0, unitTypes, map, tileInfo, terrFx, transFx);
    CHECK(reached.count(203) == 0);   // Stack 1==1 -- refused, not just the class-agnostic cap-2
    CHECK(reached.count(201) == 1);   // an ordinary neighbor stays reachable
}

// Stage 10 Task 2b regression guard: a Stack-compatible pair stays a legal ENDPOINT, unchanged by the transit/endpoint split.
TEST_CASE("legalMoves: infantry CAN enter an artillery-occupied friendly hex "
          "(Stack 1 vs 2) [RE FUN_004dca30]") {
    const SpreadTable unitTypes = makeStackUnitTypes();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeStackTerrFx(/*cost=*/1);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet(
        {
            makeUnit(1000, 0, /*hexId=*/202, 0, /*unitTypeId=*/1001, /*movePoints=*/2),  // infantry, mover
            makeUnit(1001, 0, /*hexId=*/203, 0, /*unitTypeId=*/1006, /*movePoints=*/2),  // artillery occupant
        },
        unitTypes);
    BattleState st = buildBattleState(set);

    const auto reached = legalMoves(st, 0, unitTypes, map, tileInfo, terrFx, transFx);
    CHECK(reached.count(203) == 1);   // Stack 1 vs 2 -- allowed
}

TEST_CASE("legalMoves: artillery cannot enter another artillery's hex "
          "(Stack 2==2) [RE FUN_004dca30]") {
    const SpreadTable unitTypes = makeStackUnitTypes();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeStackTerrFx(/*cost=*/1);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet(
        {
            makeUnit(1000, 0, /*hexId=*/202, 0, /*unitTypeId=*/1006, /*movePoints=*/2),  // artillery, mover
            makeUnit(1001, 0, /*hexId=*/203, 0, /*unitTypeId=*/1006, /*movePoints=*/2),  // artillery occupant
        },
        unitTypes);
    BattleState st = buildBattleState(set);

    const auto reached = legalMoves(st, 0, unitTypes, map, tileInfo, terrFx, transFx);
    CHECK(reached.count(203) == 0);   // Stack 2==2 -- refused
}

TEST_CASE("legalMoves: Heavy Artillery (Stack 0) never pairs, as mover into an "
          "occupied hex or as the occupant blocking any mover [RE Stack=0]") {
    const SpreadTable unitTypes = makeStackUnitTypes();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeStackTerrFx(/*cost=*/1);
    const TransFxTable transFx = makeUniformTransFx();

    // Direction 1: Heavy Artillery is the MOVER, trying to enter an
    // infantry-occupied hex (which would otherwise be legal, 1 vs anything
    // nonzero -- but the MOVER's own Stack==0 refuses unconditionally).
    {
        ScenarioSet set = makeSet(
            {
                makeUnit(1000, 0, /*hexId=*/202, 0, /*unitTypeId=*/1008, /*movePoints=*/2),  // HvyArty mover
                makeUnit(1001, 0, /*hexId=*/203, 0, /*unitTypeId=*/1001, /*movePoints=*/2),  // infantry occupant
            },
            unitTypes);
        BattleState st = buildBattleState(set);
        const auto reached = legalMoves(st, 0, unitTypes, map, tileInfo, terrFx, transFx);
        CHECK(reached.count(203) == 0);
    }
    // Direction 2: Heavy Artillery is the OCCUPANT, blocking an infantry
    // mover (occStack==0 refuses regardless of the mover's own Stack).
    {
        ScenarioSet set = makeSet(
            {
                makeUnit(1000, 0, /*hexId=*/202, 0, /*unitTypeId=*/1001, /*movePoints=*/2),  // infantry mover
                makeUnit(1001, 0, /*hexId=*/203, 0, /*unitTypeId=*/1008, /*movePoints=*/2),  // HvyArty occupant
            },
            unitTypes);
        BattleState st = buildBattleState(set);
        const auto reached = legalMoves(st, 0, unitTypes, map, tileInfo, terrFx, transFx);
        CHECK(reached.count(203) == 0);
    }
}

TEST_CASE("legalMoves: the 2-unit stacking cap still refuses a third unit into a "
          "legal (Stack-compatible) 2-stack") {
    const SpreadTable unitTypes = makeStackUnitTypes();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeStackTerrFx(/*cost=*/1);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet(
        {
            makeUnit(1000, 0, /*hexId=*/202, 0, /*unitTypeId=*/1001, /*movePoints=*/2),  // infantry, mover
            makeUnit(1001, 0, /*hexId=*/203, 0, /*unitTypeId=*/1001, /*movePoints=*/2),  // infantry occupant #1
            makeUnit(1002, 0, /*hexId=*/203, 0, /*unitTypeId=*/1006, /*movePoints=*/2),  // artillery occupant #2
        },
        unitTypes);
    BattleState st = buildBattleState(set);

    // Hex 203 already holds a legal (Stack 1 vs 2) 2-stack; a third mover,
    // even one whose Stack pairs fine with EITHER individual occupant, is
    // still refused by the class-agnostic cap-2 -- occupancy==2 is checked
    // BEFORE the occupancy==1 stack-pair predicate ever runs.
    const auto reached = legalMoves(st, 0, unitTypes, map, tileInfo, terrFx, transFx);
    CHECK(reached.count(203) == 0);
    CHECK(reached.count(201) == 1);
}

TEST_CASE("legalMoves: naval exclusivity is preserved under the Stack-pair gate "
          "(two Frigates, Stack 0==0, cannot share a hex)") {
    const SpreadTable unitTypes = makeStackUnitTypes();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeStackTerrFx(/*cost=*/1);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet(
        {
            makeUnit(1000, 0, /*hexId=*/202, 0, /*unitTypeId=*/1010, /*movePoints=*/2),  // Frigate, mover
            makeUnit(1001, 0, /*hexId=*/203, 0, /*unitTypeId=*/1010, /*movePoints=*/2),  // Frigate occupant
        },
        unitTypes);
    BattleState st = buildBattleState(set);

    const auto reached = legalMoves(st, 0, unitTypes, map, tileInfo, terrFx, transFx);
    CHECK(reached.count(203) == 0);
}

// ---------------------------------------------------------------------------
// Stage 10 Task 2b: the Stack-pair gate governs DESTINATIONS only -- a hex a
// single friendly occupant makes incompatible is a real, TRANSITABLE hex
// (the original's own transit gate is the class-agnostic cap-2 alone,
// `state_MoveStepLegalCost` 0045e900, orders.md:183-189), just never a legal
// move ENDPOINT (Andy's own 2026-09-09 "movement should operate like the
// original" ruling, movement.h's own `legalMoves`/`stackPairAllowed`
// citations).
// ---------------------------------------------------------------------------

TEST_CASE("legalMoves/computeMovePath/executeMove: a Stack-pair-incompatible friendly hex is a "
          "legal TRANSIT hex but never a legal ENDPOINT -- the mover may step ACROSS it to reach "
          "a hex beyond, but a move landing directly on it is refused exactly like any other "
          "unreachable destination [RE 0045e900 / orders.md:183-189, Stage 10 Task 2b]") {
    const SpreadTable unitTypes = makeStackUnitTypes();
    const ScenarioMap map = makeUniformMap(6, 6);  // 6 rows: row 4 (hex 204) is not the last row, which 00475620 refuses (#49)
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeStackTerrFx(/*cost=*/1);
    const TransFxTable transFx = makeUniformTransFx();

    // A: cavalry (Stack 1) at 202. B: friendly infantry (Stack 1) at 203 --
    // A's only neighbor toward the target, and (this map's own uniform
    // 1-cost grid geometry) the ONLY hex affordable between A and T within
    // A's 3 MP (two usable steps after the MP1 collapse): every OTHER
    // 2-step route from 202 lands somewhere other than
    // 204 (T), so 203 is the sole candidate transit hex, not just the
    // cheapest one. T: 204, empty, hex-distance 2 from A.
    ScenarioSet set = makeSet(
        {
            makeUnit(1000, 0, /*hexId=*/202, 0, /*unitTypeId=*/1004, /*movePoints=*/3),  // cavalry A
            makeUnit(1001, 0, /*hexId=*/203, 0, /*unitTypeId=*/1001, /*movePoints=*/2),  // infantry B
        },
        unitTypes);
    BattleState st = buildBattleState(set);
    UndoStack undo;

    const auto reached = legalMoves(st, 0, unitTypes, map, tileInfo, terrFx, transFx);
    REQUIRE(reached.count(204) == 1);  // T reachable -- the flood TRANSITS B's hex
    CHECK(reached.at(204) == 2);
    CHECK(reached.count(203) == 0);    // B's own hex is NOT a legal endpoint (Stack 1==1)

    const std::vector<int> path = computeMovePath(st, 0, unitTypes, map, tileInfo, terrFx, transFx, 204);
    REQUIRE(path.size() == 2);
    CHECK(path[0] == 203);  // the cheapest path STEPS THROUGH B's hex
    CHECK(path[1] == 204);

    {
        const BattleState before = st;
        const OrderResult r = executeMove(st, 0, 204, {unitTypes, emptyWeaponTable(), map, tileInfo, terrFx, transFx}, &undo);
        REQUIRE(r.ok);
        CHECK(st.units[0].hexId == 204);                    // A ends at T
        CHECK(st.units[1].hexId == before.units[1].hexId);  // B untouched
        CHECK(st.units[1].men == before.units[1].men);
        REQUIRE(undo.undoLast(st));
        CHECK(st.units[0].hexId == 202);  // back to the clean pre-move state for the block below
    }
    {
        // A move landing DIRECTLY on B's hex is refused -- computeMovePath
        // returns empty for a transit-only `toHexId` exactly like a
        // genuinely unreachable one (movement.h's own citation), so
        // executeMove hits its existing "No path" rejection, no new
        // refusal shape needed.
        const BattleState before = st;
        const OrderResult r = executeMove(st, 0, 203, {unitTypes, emptyWeaponTable(), map, tileInfo, terrFx, transFx}, &undo);
        CHECK_FALSE(r.ok);
        CHECK(r.reason == "No path");
        CHECK(st.units[0].hexId == before.units[0].hexId);  // refused -- state untouched
        CHECK(st.units[1].hexId == before.units[1].hexId);
    }
}

TEST_CASE("legalMoves: a hex already at the 2-unit stacking cap blocks BOTH transit and "
          "endpoint, unlike the Stack-pair gate -- cap-2 IS the original's own transit rule "
          "[RE 0045e900 / orders.md:183-189] (regression guard, Stage 10 Task 2b)") {
    const SpreadTable unitTypes = makeStackUnitTypes();
    const ScenarioMap map = makeUniformMap(6, 6);  // 204 must not be the last row, which 00475620 refuses (#49)
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeStackTerrFx(/*cost=*/1);
    const TransFxTable transFx = makeUniformTransFx();

    // MP3 opens the two-step budget, so the cap itself blocks transit to 204.
    ScenarioSet set = makeSet(
        {
            makeUnit(1000, 0, /*hexId=*/202, 0, /*unitTypeId=*/1004, /*movePoints=*/3),  // cavalry, mover
            makeUnit(1001, 0, /*hexId=*/203, 0, /*unitTypeId=*/1001, /*movePoints=*/2),  // stacker 1
            makeUnit(1002, 0, /*hexId=*/203, 0, /*unitTypeId=*/1006, /*movePoints=*/2),  // stacker 2 -- hex full
        },
        unitTypes);
    BattleState st = buildBattleState(set);

    const auto reached = legalMoves(st, 0, unitTypes, map, tileInfo, terrFx, transFx);
    CHECK(reached.count(203) == 0);  // full hex -- blocked as both transit and endpoint
    CHECK(reached.count(204) == 0);  // T unreachable -- 203 was the only route in (sanity: NOT
                                     // just excluded-as-endpoint-but-still-transitable, like the
                                     // Stack-pair sibling test above)
    CHECK(reached.count(201) == 1);  // an ordinary neighbor stays reachable (sanity floor)
}

// [RE orders.md: STATIC PIN step 3 / FUN_00474650] directionToward(from, to)
// = the index d in hexNeighbors(col(from), row(from)) whose entry equals
// (col(to), row(to)), std::nullopt if `to` isn't one of the six neighbors.
// Derivations below use hexNeighbors' own parity table (rules/movement.cpp:
// 57-64) directly against the STATIC PIN's own corpus anchor (re/notes/
// orders.md "STATIC PIN (Stage 9, 2026-09-08)" step 3: "6837's code
// 2101010 -> sides 0/2/4 = N, SE(=6938), SW(=6738), and 6938's own code has
// side 5 (NW=6837) while 6738's has side 1 (NE=6837)").
//
// 6837 = col 68 (EVEN), row 37. hexNeighbors' even-column branch (movement.
// cpp:59) returns, in order:
//   d=0: (68,36)=6836   d=1: (69,37)=6937   d=2: (69,38)=6938
//   d=3: (68,38)=6838   d=4: (67,38)=6738   d=5: (67,37)=6737
// -> 6938 is d=2 (matches the pin's "side 2 = SE = 6938"); 6738 is d=4
// (matches the pin's "side 4 = SW = 6738").
//
// 6938 = col 69 (ODD), row 38. hexNeighbors' odd-column branch (movement.
// cpp:62) returns, in order:
//   d=0: (69,37)=6937   d=1: (70,37)=7037   d=2: (70,38)=7038
//   d=3: (69,39)=6939   d=4: (68,38)=6838   d=5: (68,37)=6837
// -> 6837 is d=5 (matches the pin's "6938's own code has side 5 (NW=6837)"
// directly).
//
// 6931 is not adjacent to 6938 under either branch above (not in the list),
// so directionToward(6938, 6931) must be nullopt.
TEST_CASE("directionToward resolves the hexNeighbors index toward an adjacent hex, nullopt "
          "when not adjacent [RE orders.md STATIC PIN step 3]") {
    CHECK(directionToward(6938, 6837) == 5);
    CHECK(directionToward(6837, 6938) == 2);
    CHECK(directionToward(6837, 6738) == 4);
    CHECK(directionToward(6938, 6931) == std::nullopt);
}

TEST_CASE("computeMovePath returns the cheapest hex sequence, empty when unreachable") {
    const SpreadTable unitTypes = makeUnitTypes();
    const ScenarioMap map = makeUniformMap(6, 6);  // 400 must not be the last column, which 00475620 refuses (#49)
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/1);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/202, 0, 9001, /*movePoints=*/3)}, unitTypes);
    BattleState st = buildBattleState(set);

    // Direct neighbor: one-hex path. 302 (col3,row2) is a direct hexNeighbors
    // hop from (2,2) under the corrected even-column parity (Stage 7 Task 9;
    // rules/movement.cpp's hexNeighbors).
    CHECK(computeMovePath(st, 0, unitTypes, map, tileInfo, terrFx, transFx, 302) == std::vector<int>{302});
    // Two-step path: (2,2) -[103]-> (1,3) -[3]-> (0,3) -- re-derived via
    // floodFillMoveRange's own Dijkstra (uniform cost=1, mp=3; collapse
    // stops a third step) against the
    // corrected hexNeighbors table; 103 is the unique cost-1 predecessor of
    // 3 within budget.
    CHECK(computeMovePath(st, 0, unitTypes, map, tileInfo, terrFx, transFx, 3) ==
         (std::vector<int>{103, 3}));
    // Unreachable (out of MP budget): empty.
    CHECK(computeMovePath(st, 0, unitTypes, map, tileInfo, terrFx, transFx, 400).empty());
}

TEST_CASE("executeMove commits atomically: relocates the unit, spends MP, flips vpOwner, pushes undo") {
    const SpreadTable unitTypes = makeUnitTypes();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/1);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/202, 0, 9001, /*movePoints=*/3)}, unitTypes);
    BattleState st = buildBattleState(set);
    UndoStack undo;

    const OrderResult r =
        executeMove(st, 0, /*toHexId=*/3, {unitTypes, emptyWeaponTable(), map, tileInfo, terrFx, transFx}, &undo);
    REQUIRE(r.ok);
    CHECK(st.units[0].hexId == 3);
    // 3 - (cost1 + cost1) == 1, but Stage 10 Task 2's own MP==1->0 quirk
    // [RE 0045c1e0_state_ExecuteMoveOrder.c:153-155] fires after the SECOND
    // step (the one that lands mp exactly on 1) -- not a bug, the original
    // writes this unconditionally once per step.
    CHECK(st.units[0].mp == 0);
    CHECK(st.unitsAt(202).empty());
    CHECK(st.unitsAt(3) == std::vector<int>{0});
    // Path is (202)->103->3 under the corrected hexNeighbors parity (Stage 7
    // Task 9; re-derived via floodFillMoveRange's own Dijkstra above).
    CHECK(st.vpOwner.at(103) == 0);
    CHECK(st.vpOwner.at(3) == 0);
    CHECK_FALSE(undo.empty());
}

TEST_CASE("executeMove clears the moved unit's dug-in state (Stage 6 pass 5 item 4)") {
    const SpreadTable unitTypes = makeUnitTypes();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/1);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/202, 0, 9001, /*movePoints=*/3)}, unitTypes);
    BattleState st = buildBattleState(set);
    st.units[0].dugIn = true;  // entrenched before it moves
    UndoStack undo;

    REQUIRE(executeMove(st, 0, /*toHexId=*/3, {unitTypes, emptyWeaponTable(), map, tileInfo, terrFx, transFx}, &undo).ok);
    CHECK_FALSE(st.units[0].dugIn);  // input_ApplyMoveCommand 0044d4e0:22 -- moving un-digs

    // And undo restores the dug-in state along with the position.
    REQUIRE(undo.undoLast(st));
    CHECK(st.units[0].hexId == 202);
    CHECK(st.units[0].dugIn);
}

TEST_CASE("legalMoves/computeMovePath/executeMove all refuse a routed unit outright, state "
          "byte-unchanged [RE 0045bd70:30 -- state_ValidateMoveOrder's own FIRST check, before any "
          "path work, Stage 10 Task 9]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/1);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/202, 0, 9001, /*movePoints=*/3)}, unitTypes);
    BattleState st = buildBattleState(set);
    st.units[0].outcomeCode = 2;  // routed
    UndoStack undo;

    // legalMoves: EMPTY, not even the origin hex -- movement.h's own
    // legalMoves citation on why an empty map is this port's chosen
    // "nothing reachable" shape (the original never runs its own
    // flood-fill for a routed unit at all, so there is no "reached set" of
    // the original's own to match here).
    const auto reached = legalMoves(st, 0, unitTypes, map, tileInfo, terrFx, transFx);
    CHECK(reached.empty());

    // computeMovePath: empty, for any destination (including the unit's own
    // adjacent, ordinarily-reachable neighbor).
    CHECK(computeMovePath(st, 0, unitTypes, map, tileInfo, terrFx, transFx, /*toHexId=*/302).empty());

    const BattleState before = st;  // full snapshot -- BattleState has a defaulted operator==
    const OrderResult r = executeMove(st, 0, /*toHexId=*/302, {unitTypes, emptyWeaponTable(), map, tileInfo, terrFx, transFx}, &undo);
    CHECK_FALSE(r.ok);
    CHECK(r.reason == kRoutedMoveRefusal);
    CHECK(st == before);         // byte-unchanged: no path computed, no MP spent, no undo pushed
    CHECK(undo.empty());
}

TEST_CASE("legalMoves is unaffected by outcomeCode 0 (active) or 1 (retreated) -- only ==2 "
          "(routed) gates [RE 0045bd70:30; outcomeCode==5/destroyed is already excluded elsewhere "
          "by men==0 eviction, not by this gate]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/1);
    const TransFxTable transFx = makeUniformTransFx();

    for (const int outcomeCode : {0, 1}) {
        ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/202, 0, 9001, /*movePoints=*/1)}, unitTypes);
        BattleState st = buildBattleState(set);
        st.units[0].outcomeCode = outcomeCode;
        UndoStack undo;

        const auto reached = legalMoves(st, 0, unitTypes, map, tileInfo, terrFx, transFx);
        CHECK(reached.size() == 7);  // origin + 6 neighbors, same as the plain uniform-map flood test

        REQUIRE(executeMove(st, 0, /*toHexId=*/302, {unitTypes, emptyWeaponTable(), map, tileInfo, terrFx, transFx}, &undo).ok);
        // A completed move keeps outcomeCode exactly as it was -- Stage 10
        // Task 9 deletes the port's prior "a completed move clears
        // outcomeCode" deviation; a RETREATED (1) unit stays retreated.
        CHECK(st.units[0].outcomeCode == outcomeCode);
    }
}

TEST_CASE("executeMove rejects an unreachable destination without mutating state") {
    const SpreadTable unitTypes = makeUnitTypes();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/1);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/202, 0, 9001, /*movePoints=*/1)}, unitTypes);
    BattleState st = buildBattleState(set);
    UndoStack undo;

    const OrderResult r =
        executeMove(st, 0, /*toHexId=*/400, {unitTypes, emptyWeaponTable(), map, tileInfo, terrFx, transFx}, &undo);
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
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/202, 0, 9001, /*movePoints=*/3)}, unitTypes);
    BattleState st = buildBattleState(set);
    UndoStack undo;
    REQUIRE(executeMove(st, 0, 3, {unitTypes, emptyWeaponTable(), map, tileInfo, terrFx, transFx}, &undo).ok);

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
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet(
        {
            makeUnit(1000, 0, /*hexId=*/202, 0, 9001, /*movePoints=*/3),
            makeUnit(1001, 0, /*hexId=*/0, 0, 9001, /*movePoints=*/3),
        },
        unitTypes);
    BattleState st = buildBattleState(set);
    UndoStack undo;

    REQUIRE(executeMove(st, 0, 301, {unitTypes, emptyWeaponTable(), map, tileInfo, terrFx, transFx}, &undo).ok);  // unit A moves
    REQUIRE(executeMove(st, 1, 1, {unitTypes, emptyWeaponTable(), map, tileInfo, terrFx, transFx}, &undo).ok);    // unit B moves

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
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/202, 0, 9001, /*movePoints=*/3)}, unitTypes);
    BattleState st = buildBattleState(set);
    UndoStack undo;
    REQUIRE(executeMove(st, 0, 301, {unitTypes, emptyWeaponTable(), map, tileInfo, terrFx, transFx}, &undo).ok);
    REQUIRE_FALSE(undo.empty());

    undo.clear();
    CHECK(undo.empty());
    CHECK_FALSE(undo.undoLast(st));
}

// ---- Stage 6 Task 12: VP-hex capture award (executeMove's own writer) ----

namespace {

// A uniform grass map (cost-1 everywhere) with ONE victory hex: `vpHexId`
// carries the per-side .MHX field-8 award pair {confAward, unionAward}
// (MapHex::list8). Every other hex has list8 == {} (a non-VP hex, self-
// gating to no award). Mirrors the corpus shape docs/formats/mhx.md's
// field-8 row documents (99.6% of hexes carry 0,0).
ScenarioMap makeVpMap(int cols, int rows, int vpHexId, int confAward, int unionAward) {
    ScenarioMap map = makeUniformMap(cols, rows);
    const int col = vpHexId / 100, row = vpHexId % 100;
    map.hexes[size_t(col) * size_t(rows) + size_t(row)].list8 = {confAward, unionAward};
    return map;
}

}  // namespace

TEST_CASE("VP capture awards the .MHX field-8 per-side value to BOTH accumulators and flips vpOwner") {
    const SpreadTable unitTypes = makeUnitTypes();
    // VP hex at (3,2)=302, a one-step neighbour of (2,2)=202 (even-col
    // neighbour set). Confederate award 50, Union award 25.
    const ScenarioMap map = makeVpMap(6, 6, /*vpHexId=*/302, /*conf=*/50, /*union=*/25);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/1);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, /*side=*/0, /*hexId=*/202, 0, 9001, /*movePoints=*/5)},
                              unitTypes);
    BattleState st = buildBattleState(set);
    REQUIRE(executeMove(st, 0, /*toHexId=*/302, {unitTypes, emptyWeaponTable(), map, tileInfo, terrFx, transFx}, nullptr).ok);

    // The Confederate award landed in BOTH accumulators (the two-line writer),
    // the Union award in neither (only the CAPTURING side is credited).
    CHECK(st.vpAccrued[0] == 50);
    CHECK(st.vpHexValue[0] == 50);
    CHECK(st.vpAccrued[1] == 0);
    CHECK(st.vpHexValue[1] == 0);
    // Ownership flipped to the capturing side (the polarity Task 12 resolved
    // at the writer -- side-owned, not neutral-clear).
    REQUIRE(st.vpOwner.count(302) == 1);
    CHECK(st.vpOwner.at(302) == 0);
}

// #77 integration: the scenario's own map seeds the owner (buildBattleState), so a side earns nothing
// for stepping onto a VP hex it held at load, whether by .MHX field 7 or by starting on it.
TEST_CASE("#77 seeded owner: no step award on a VP hex the side owned at load (field 7 or start hex)") {
    const SpreadTable unitTypes = makeUnitTypes();
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/1);
    const TransFxTable transFx = makeUniformTransFx();

    SECTION("field 7 gives the VP hex to the mover's side") {
        ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/202, 0, 9001, /*movePoints=*/5)}, unitTypes);
        set.map = makeVpMap(6, 6, /*vpHexId=*/302, /*conf=*/50, /*union=*/25);
        set.map.hexes[3 * 6 + 2].u7 = 0;
        BattleState st = buildBattleState(set);
        REQUIRE(st.ownerAt(302) == 0);
        REQUIRE(executeMove(st, 0, 302, {unitTypes, emptyWeaponTable(), set.map, tileInfo, terrFx, transFx}, nullptr).ok);
        CHECK(st.vpAccrued[0] == 0);
        CHECK(st.vpHexValue[0] == 0);
    }
    SECTION("the unit starts on the VP hex (field 7 says unowned), leaves and comes back") {
        ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/302, 0, 9001, /*movePoints=*/10)}, unitTypes);
        set.map = makeVpMap(6, 6, /*vpHexId=*/302, /*conf=*/50, /*union=*/25);
        BattleState st = buildBattleState(set);
        REQUIRE(st.ownerAt(302) == 0);
        const SpreadTable weapons = emptyWeaponTable();
        const RuleTables ctx{unitTypes, weapons, set.map, tileInfo, terrFx, transFx};
        REQUIRE(executeMove(st, 0, 202, ctx, nullptr).ok);
        REQUIRE(executeMove(st, 0, 302, ctx, nullptr).ok);
        CHECK(st.vpAccrued[0] == 0);
    }
    SECTION("control: an unowned VP hex still pays") {
        ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/202, 0, 9001, /*movePoints=*/5)}, unitTypes);
        set.map = makeVpMap(6, 6, /*vpHexId=*/302, /*conf=*/50, /*union=*/25);
        BattleState st = buildBattleState(set);
        REQUIRE(st.ownerAt(302) == kUnownedHex);
        REQUIRE(executeMove(st, 0, 302, {unitTypes, emptyWeaponTable(), set.map, tileInfo, terrFx, transFx}, nullptr).ok);
        CHECK(st.vpAccrued[0] == 50);
    }
}

TEST_CASE("VP award is capture-driven: re-entering an already-owned VP hex earns nothing") {
    const SpreadTable unitTypes = makeUnitTypes();
    const ScenarioMap map = makeVpMap(6, 6, /*vpHexId=*/302, /*conf=*/50, /*union=*/0);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/1);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/202, 0, 9001, /*movePoints=*/10)}, unitTypes);
    BattleState st = buildBattleState(set);

    REQUIRE(executeMove(st, 0, 302, {unitTypes, emptyWeaponTable(), map, tileInfo, terrFx, transFx}, nullptr).ok);  // capture
    CHECK(st.vpAccrued[0] == 50);
    REQUIRE(executeMove(st, 0, 202, {unitTypes, emptyWeaponTable(), map, tileInfo, terrFx, transFx}, nullptr).ok);  // step off
    REQUIRE(executeMove(st, 0, 302, {unitTypes, emptyWeaponTable(), map, tileInfo, terrFx, transFx}, nullptr).ok);  // re-enter
    // Still 50 -- no per-turn/re-occupation farming (state.md capture-driven).
    CHECK(st.vpAccrued[0] == 50);
    CHECK(st.vpHexValue[0] == 50);
}

TEST_CASE("recapturing a VP hex credits the new owner and re-flips ownership (capture on flip)") {
    const SpreadTable unitTypes = makeUnitTypes();
    const ScenarioMap map = makeVpMap(6, 6, /*vpHexId=*/302, /*conf=*/50, /*union=*/25);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/1);
    const TransFxTable transFx = makeUniformTransFx();

    // Confederate unit at 202 (neighbour of 302), Union unit at 303 (also a
    // neighbour of 302 in the odd-col set {(3,2),(3,4),(4,3),(4,4),(2,3),(2,4)}).
    ScenarioSet set = makeSet({makeUnit(1000, /*side=*/0, /*hexId=*/202, 0, 9001, /*movePoints=*/5),
                               makeUnit(2000, /*side=*/1, /*hexId=*/303, 0, 9002, /*movePoints=*/5)},
                              unitTypes);
    BattleState st = buildBattleState(set);
    REQUIRE(executeMove(st, 0, 302, {unitTypes, emptyWeaponTable(), map, tileInfo, terrFx, transFx}, nullptr).ok);  // Confed capture
    CHECK(st.vpOwner.at(302) == 0);
    REQUIRE(executeMove(st, 0, 202, {unitTypes, emptyWeaponTable(), map, tileInfo, terrFx, transFx}, nullptr).ok);  // vacate
    REQUIRE(executeMove(st, 1, 302, {unitTypes, emptyWeaponTable(), map, tileInfo, terrFx, transFx}, nullptr).ok);  // Union recapture

    CHECK(st.vpAccrued[0] == 50);   // Confederate keeps its earlier award (no decrement writer)
    CHECK(st.vpAccrued[1] == 25);   // Union credited on its own capture
    CHECK(st.vpOwner.at(302) == 1);
}

TEST_CASE("undo rolls back a VP-capture award along with position and ownership") {
    const SpreadTable unitTypes = makeUnitTypes();
    const ScenarioMap map = makeVpMap(6, 6, /*vpHexId=*/302, /*conf=*/50, /*union=*/25);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/1);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/202, 0, 9001, /*movePoints=*/5)}, unitTypes);
    BattleState st = buildBattleState(set);
    UndoStack undo;
    REQUIRE(executeMove(st, 0, 302, {unitTypes, emptyWeaponTable(), map, tileInfo, terrFx, transFx}, &undo).ok);
    REQUIRE(st.vpAccrued[0] == 50);

    REQUIRE(undo.undoLast(st));
    CHECK(st.vpAccrued[0] == 0);
    CHECK(st.vpHexValue[0] == 0);
    CHECK(st.units[0].hexId == 202);
    CHECK(st.vpOwner.count(302) == 0);  // 302 was unowned before the move
}

TEST_CASE("a non-VP hex flips ownership but awards no points; a negative field-8 subtracts faithfully") {
    const SpreadTable unitTypes = makeUnitTypes();
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/1);
    const TransFxTable transFx = makeUniformTransFx();

    // Plain grass everywhere (no VP hex): ownership flips, zero award.
    {
        const ScenarioMap map = makeUniformMap(6, 6);
        ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/202, 0, 9001, /*movePoints=*/5)}, unitTypes);
        BattleState st = buildBattleState(set);
        REQUIRE(executeMove(st, 0, 302, {unitTypes, emptyWeaponTable(), map, tileInfo, terrFx, transFx}, nullptr).ok);
        CHECK(st.vpAccrued[0] == 0);
        CHECK(st.vpHexValue[0] == 0);
        CHECK(st.vpOwner.at(302) == 0);
    }
    // A penalty VP hex (mhx.md documents genuine negative field-8 entries) --
    // the writer's unconditional `+=` subtracts, no clamp.
    {
        const ScenarioMap map = makeVpMap(6, 6, /*vpHexId=*/302, /*conf=*/-30, /*union=*/0);
        ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/202, 0, 9001, /*movePoints=*/5)}, unitTypes);
        BattleState st = buildBattleState(set);
        REQUIRE(executeMove(st, 0, 302, {unitTypes, emptyWeaponTable(), map, tileInfo, terrFx, transFx}, nullptr).ok);
        CHECK(st.vpAccrued[0] == -30);
        CHECK(st.vpHexValue[0] == -30);
    }
}

// ---------------------------------------------------------------------------
// Stage 10 Task 2: the cost-model rewrite -- road-following Contig?, climb,
// the [1,19] gate, and the MP==1->0 quirk (re/notes/orders.md "STATIC PIN
// (Stage 9, 2026-09-08)"). All new tests below are tagged [RE orders.md:
// STATIC PIN] per this stage's own house rule.

TEST_CASE("[corpus] moveCost follows Radford's real road: 6938->6837 costs the Major Road row's "
         "Contig (2), not the summed terrain Move [RE orders.md: STATIC PIN steps 3-4]",
         "[corpus]") {
    namespace fs = std::filesystem;
    using cwg2::test::corpusDataRoot;
    const fs::path root = corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const ScenarioSet set = loadScenarioSet(paths, paths.scenarioDir() / "BULL1.NSC");
    const SpreadTable unitTypes = loadSpreadTable(paths.spreadDir() / "UNITTYPE.TXT");
    const TileInfoTable tileInfo = loadTileInfo(paths.spreadDir() / "TILEINFO.TXT");
    const TerrFxTable terrFx = loadTerrFx(paths.spreadDir() / "TERRFX.TXT");
    const TransFxTable transFx = loadTransFx(paths.spreadDir() / "TRANSFX.TXT");
    BattleState st = buildBattleState(set);

    int radford = -1;
    for (size_t i = 0; i < st.units.size(); ++i)
        if (st.units[i].hexId == 6938) radford = int(i);
    REQUIRE(radford >= 0);  // [INV] fixture precondition: Radford (id 1013) is present in BULL1

    // Radford's REAL class (5, Cavalry) and formation (0, march) drive the
    // (id, class, formation) TerrFxTable lookup -- own re-derivation this
    // pass, cross-checked against corpus_battle_test.cpp's identical citation.
    CHECK(moveCost(st.units[size_t(radford)], unitTypes, set.map, tileInfo, terrFx, transFx,
                  /*fromHexId=*/6938, /*toHexId=*/6837) == 2);
}

TEST_CASE("[corpus] moveCost sums plain terrain when no road exit faces the step: 6938->6937 costs "
         "3 (plain Grass); 6932->6931 costs 6 (Grass 3 + Major Road 0 + Tree 3 -- 6931's real road "
         "exits are N and SW, confirmed NOT S) [RE orders.md: STATIC PIN steps 1/3]",
         "[corpus]") {
    namespace fs = std::filesystem;
    using cwg2::test::corpusDataRoot;
    const fs::path root = corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const ScenarioSet set = loadScenarioSet(paths, paths.scenarioDir() / "BULL1.NSC");
    const SpreadTable unitTypes = loadSpreadTable(paths.spreadDir() / "UNITTYPE.TXT");
    const TileInfoTable tileInfo = loadTileInfo(paths.spreadDir() / "TILEINFO.TXT");
    const TerrFxTable terrFx = loadTerrFx(paths.spreadDir() / "TERRFX.TXT");
    const TransFxTable transFx = loadTransFx(paths.spreadDir() / "TRANSFX.TXT");
    BattleState st = buildBattleState(set);

    int radford = -1;
    for (size_t i = 0; i < st.units.size(); ++i)
        if (st.units[i].hexId == 6938) radford = int(i);
    REQUIRE(radford >= 0);  // [INV]
    const BattleUnit& u = st.units[size_t(radford)];

    // 6938->6937: dir from 6937 toward 6938 is a real adjacency (directionToward
    // test's own even/odd derivation), but 6937 carries no road code at all in
    // the corpus (only the column-69 road hexes 6837.. do) -- the seed (plain
    // Grass Move) stands.
    CHECK(moveCost(u, unitTypes, set.map, tileInfo, terrFx, transFx, /*fromHexId=*/6938, /*toHexId=*/6937) == 3);

    // 6932->6931: 6931 IS a road hex, but its road only exits N (side 0) and
    // SW (side 4) -- verified directly against its own real .MHX roadCode
    // below -- never S (side 3), which is the direction FROM 6931 TOWARD 6932
    // (6932 sits one row further down the SAME column). No road-following
    // applies to this particular step, so the seed (Grass 3 + Major Road's
    // own Move contribution 0 + Tree 3 = 6, corpus-real TERRFX sum) stands.
    const MapHex* h6931 = hexAt(set.map, 6931);
    REQUIRE(h6931 != nullptr);
    static const int kPow10[6] = {1, 10, 100, 1000, 10000, 100000};
    auto sideDigit = [&](int code, int side) { return ((code % 1000000) / kPow10[5 - side]) % 10; };
    CHECK(sideDigit(h6931->roadCode, /*side=*/0) > 0);  // N
    CHECK(sideDigit(h6931->roadCode, /*side=*/4) > 0);  // SW
    CHECK(sideDigit(h6931->roadCode, /*side=*/3) == 0); // S -- the direction toward 6932
    CHECK(moveCost(u, unitTypes, set.map, tileInfo, terrFx, transFx, /*fromHexId=*/6932, /*toHexId=*/6931) == 6);
}

TEST_CASE("moveCost: climb adds the elevation delta when ascending, free when descending; a road "
         "step's Contig gets the SAME climb term added on top [RE orders.md: STATIC PIN step 7]") {
    const SpreadTable unitTypes = makeUnitTypes();

    // Sub-case 1: plain terrain (no road), hex 0 (elev 0) -> hex 1 (elev 2),
    // a direct hexNeighbors adjacency (makeUniformMap(1,2)'s only two hexes).
    {
        ScenarioMap map = makeUniformMap(1, 2);
        map.hexes[1].elevGrid = 2;
        const TileInfoTable tileInfo = makeUniformTileInfo();
        const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/3);
        const TransFxTable transFx = makeUniformTransFx();

        ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/0, 0, 9001, /*movePoints=*/10)}, unitTypes);
        BattleState st = buildBattleState(set);

        // Ascending: seed(3) + (2 - 0) == 5.
        CHECK(moveCost(st.units[0], unitTypes, map, tileInfo, terrFx, transFx, /*fromHexId=*/0, /*toHexId=*/1) == 5);
        // Descending: free -- seed(3) alone, no negative climb term.
        CHECK(moveCost(st.units[0], unitTypes, map, tileInfo, terrFx, transFx, /*fromHexId=*/1, /*toHexId=*/0) == 3);
    }

    // Sub-case 2: a road step WITH a climb -- Contig REPLACES the seed first,
    // then climb adds on top of the (possibly road-overridden) cost, per the
    // pin's own step ordering (step 7 runs after steps 3-4).
    {
        ScenarioMap map = makeUniformMap(1, 2);
        map.hexes[1].elevGrid = 1;  // hex 1 is 1 higher than hex 0
        // hex 1's roadCode: directionToward(1, 0) -- hex1=(col0,row1), EVEN
        // column, hexNeighbors(0,1)'s own index 0 == (0,0) == hex 0
        // (movement.cpp's own even-column table) -- side 0 must be nonzero.
        map.hexes[1].roadCode = 2100000;  // leading digit = type (irrelevant here), side 0 = 1

        TileInfoTable tileInfo;
        {
            const std::string tsv =
                "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
                "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
                "1\t256\tRoad\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";
            tileInfo = parseTileInfo(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TILEINFO.TXT");
        }
        // Lane D: tile 1 is Road (256) in this sub-case's TILEINFO -- the word the rules read.
        for (MapHex& h : map.hexes) rules_test::setHexTerrain(h, 1, tileInfo);
        TerrFxTable terrFx;
        {
            // id 1 "Road" (bit 256, kTerrFxRoadBit), class1/formation0,
            // Contig=2 -- the value moveCost's road-following override reads.
            const std::string tsv = kTerrFxHeader +
                "1\tRoad\t1\t0\tRoad\t2\t3\t3\t0\t3\t0\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tRoad\tRoad\r\n";
            terrFx = parseTerrFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TERRFX.TXT");
        }
        TransFxTable transFx;
        {
            const std::string tsv = kTransFxHeader + "256\t1\t0\t0\tRoad\t\t\r\n";
            transFx = parseTransFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TRANSFX.TXT");
        }

        ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/0, 0, 9001, /*movePoints=*/10)}, unitTypes);
        BattleState st = buildBattleState(set);
        // Contig(2) + climb(1 - 0) == 3.
        CHECK(moveCost(st.units[0], unitTypes, map, tileInfo, terrFx, transFx, /*fromHexId=*/0, /*toHexId=*/1) == 3);
    }
}

TEST_CASE("moveCost applies the [1,19] legality gate on the seed -- narrower than the pre-Stage-10 "
         "'strictly positive' reading [RE orders.md: STATIC PIN step 2]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/0, 0, 9001, /*movePoints=*/30)}, unitTypes);
    BattleState st = buildBattleState(set);

    {
        const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/20);  // seed 20 > 19 -- blocked
        CHECK(moveCost(st.units[0], unitTypes, map, tileInfo, terrFx, transFx, /*fromHexId=*/0, /*toHexId=*/1) ==
             kBlockedMoveCost);
    }
    {
        const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/19);  // seed 19 -- the boundary, legal
        CHECK(moveCost(st.units[0], unitTypes, map, tileInfo, terrFx, transFx, /*fromHexId=*/0, /*toHexId=*/1) == 19);
    }
}

namespace {

// Shared road+contig fixture for the contig==0/888 test below: hex 1 (a
// direct neighbor of hex 0 under makeUniformMap(1,2)'s own even-column
// table) carries a Road bit (256) with roadCode side 0 nonzero, same
// derivation as the climb test's own sub-case 2 above. `contig` is the
// TERRFX row's own Contig? value under test.
struct RoadContigFixture {
    ScenarioMap map;
    TileInfoTable tileInfo;
    TerrFxTable terrFx;
    TransFxTable transFx;
};

RoadContigFixture makeRoadContigFixture(int contig, int move = 3) {
    RoadContigFixture f;
    f.map = ScenarioMap{};
    f.map.info.xsize = 1;
    f.map.info.ysize = 2;
    f.map.hexes.assign(2, MapHex{});
    f.map.hexes[0].hexId = 0;
    f.map.hexes[0].list3 = {99999, 99999, 99999, 99999};
    f.map.hexes[1].hexId = 1;
    f.map.hexes[1].list3 = {99999, 99999, 99999, 99999};
    f.map.hexes[1].roadCode = 2100000;  // side 0 nonzero, matching directionToward(1,0)==0

    const std::string tsv =
        "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
        "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
        "1\t256\tRoad\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";
    f.tileInfo = parseTileInfo(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TILEINFO.TXT");
    for (MapHex& h : f.map.hexes) rules_test::setHexTerrain(h, 1, f.tileInfo);  // Lane D: u2 = Road 256

    const std::string terrFxTsv = kTerrFxHeader + "1\tRoad\t1\t0\tRoad\t" + std::to_string(contig) + "\t" +
                                  std::to_string(move) +
                                  "\t3\t0\t3\t0\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tRoad\tRoad\r\n";
    f.terrFx = parseTerrFx(reinterpret_cast<const uint8_t*>(terrFxTsv.data()), terrFxTsv.size(), "TERRFX.TXT");

    const std::string transFxTsv = kTransFxHeader + "256\t1\t0\t0\tRoad\t\t\r\n";
    f.transFx = parseTransFx(reinterpret_cast<const uint8_t*>(transFxTsv.data()), transFxTsv.size(), "TRANSFX.TXT");
    return f;
}

// Stage 10 Task 4 fixture: a `.TMD`-shaped 72-row table (docs/formats/tmd.md's
// own fixed-72-row shape) with every row zeroed except `idx`, set to `cols`
// (5 values) -- matches the synthetic-map convention every other fixture in
// this file uses (a hand-built table, never loaded from disk).
std::vector<TerrainMod> makeTerrainMods(int idx, std::vector<int> cols) {
    std::vector<TerrainMod> mods(72);
    for (auto& m : mods) m.raw = {0, 0, 0, 0, 0};
    if (idx >= 0 && idx < 72) mods[size_t(idx)].raw = std::move(cols);
    return mods;
}

}  // namespace

TEST_CASE("moveCost: Contig==0 on a road row means 'no override' (the seed stands); Contig==888 "
         "(Abatis) is a flat seed+2 regardless of the seed's own value [RE orders.md: STATIC PIN "
         "step 4, TerrFxRow::contig]") {
    const SpreadTable unitTypes = makeUnitTypes();

    {
        const RoadContigFixture f = makeRoadContigFixture(/*contig=*/0, /*move=*/3);
        ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/0, 0, 9001, /*movePoints=*/10)}, unitTypes);
        BattleState st = buildBattleState(set);
        CHECK(moveCost(st.units[0], unitTypes, f.map, f.tileInfo, f.terrFx, f.transFx, /*fromHexId=*/0,
                      /*toHexId=*/1) == 3);
    }
    {
        const RoadContigFixture f = makeRoadContigFixture(/*contig=*/888, /*move=*/3);
        ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/0, 0, 9001, /*movePoints=*/10)}, unitTypes);
        BattleState st = buildBattleState(set);
        CHECK(moveCost(st.units[0], unitTypes, f.map, f.tileInfo, f.terrFx, f.transFx, /*fromHexId=*/0,
                      /*toHexId=*/1) == 5);
    }
}

// ---------------------------------------------------------------------------
// Stage 10 Task 4: the `.TMD` terrain-mod overlay inside terrainEffectSum
// [RE 00414bc0 / 00414c40:99-121] -- see movement.h's own citation for the
// six-column-to-field mapping this test suite exercises directly.
// ---------------------------------------------------------------------------

TEST_CASE("terrainEffectSum applies the hex's `.TMD` terrain-mod row as a flat overlay on top of "
         "the summed seed, per the six-column mapping [RE 00414bc0 / 00414c40:99-121]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/5);  // Move seed 5; Attack 0, Prepared 0,
                                                                // Natural -1, Morale 0, DigIn 0, Rest
                                                                // 1, Form 3 (kTerrFxHeader's own
                                                                // literal columns, unaffected by cost)
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioMap map = makeUniformMap(1, 2);
    map.hexes[1].terrModIdx = 3;
    map.terrainMods = makeTerrainMods(3, {7, 1, 2, 3, 4});

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/0, 0, 9001, /*movePoints=*/10)}, unitTypes);
    BattleState st = buildBattleState(set);
    const BattleUnit& u = st.units[0];

    // Move: col1, unconditional -- 5 + 1.
    CHECK(terrainEffectSum(u, unitTypes, map, tileInfo, terrFx, transFx, 1, &TerrFxRow::move).total == 6);
    // Attack: col2, ONLY when weaponRange == 0 -- 0 + 2.
    CHECK(terrainEffectSum(u, unitTypes, map, tileInfo, terrFx, transFx, 1, &TerrFxRow::attack,
                          TerrainModContext{0})
             .total == 2);
    // A real ranged weapon (Range >= 1) -- no Attack overlay, seed stands.
    CHECK(terrainEffectSum(u, unitTypes, map, tileInfo, terrFx, transFx, 1, &TerrFxRow::attack,
                          TerrainModContext{1})
             .total == 0);
    // Unknown range (-1, the default context) -- same as "no overlay",
    // never invented for a caller with no weapon context.
    CHECK(terrainEffectSum(u, unitTypes, map, tileInfo, terrFx, transFx, 1, &TerrFxRow::attack).total == 0);
    // Prepared cover: col4, unconditional -- 0 + 4.
    CHECK(terrainEffectSum(u, unitTypes, map, tileInfo, terrFx, transFx, 1, &TerrFxRow::coverPrepared).total ==
         4);
    // Natural cover: col3, unconditional -- -1 + 3.
    CHECK(terrainEffectSum(u, unitTypes, map, tileInfo, terrFx, transFx, 1, &TerrFxRow::coverNatural).total ==
         2);
    // Morale: col0, unconditional -- 0 + 7.
    CHECK(terrainEffectSum(u, unitTypes, map, tileInfo, terrFx, transFx, 1, &TerrFxRow::morale).total == 7);
    // digIn/rest/form: FUN_00414bc0 never writes those record offsets --
    // untouched by the overlay, seed stands exactly.
    CHECK(terrainEffectSum(u, unitTypes, map, tileInfo, terrFx, transFx, 1, &TerrFxRow::digIn).total == 0);
    CHECK(terrainEffectSum(u, unitTypes, map, tileInfo, terrFx, transFx, 1, &TerrFxRow::rest).total == 1);
    CHECK(terrainEffectSum(u, unitTypes, map, tileInfo, terrFx, transFx, 1, &TerrFxRow::form).total == 3);
}

TEST_CASE("terrainEffectSum: terrModIdx==99999 (the 'no terrain mod' sentinel) and terrModIdx==72 "
         "(one past the [0,71] range) both apply NO overlay, even when a row genuinely exists at "
         "that index in the table [RE 00414c40:99-100's own `iVar5 < 0x48 && -1 < iVar5` check]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/5);
    const TransFxTable transFx = makeUniformTransFx();
    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/0, 0, 9001, /*movePoints=*/10)}, unitTypes);
    BattleState st = buildBattleState(set);
    const BattleUnit& u = st.units[0];

    {
        ScenarioMap map = makeUniformMap(1, 2);
        map.hexes[1].terrModIdx = 99999;
        map.terrainMods = makeTerrainMods(3, {7, 1, 2, 3, 4});  // present, but 99999 never indexes it
        CHECK(terrainEffectSum(u, unitTypes, map, tileInfo, terrFx, transFx, 1, &TerrFxRow::move).total == 5);
    }
    {
        ScenarioMap map = makeUniformMap(1, 2);
        map.hexes[1].terrModIdx = 72;  // one past the [0,71] range check
        std::vector<TerrainMod> mods(73);
        for (auto& m : mods) m.raw = {0, 0, 0, 0, 0};
        mods[72].raw = {7, 1, 2, 3, 4};  // a row genuinely present at index 72 in the table...
        map.terrainMods = mods;
        // ...but the original's own `[0, 0x48)` check rejects index 72
        // regardless of the table's actual size.
        CHECK(terrainEffectSum(u, unitTypes, map, tileInfo, terrFx, transFx, 1, &TerrFxRow::move).total == 5);
    }
}

TEST_CASE("moveCost: a `.TMD` overlay that drives the seed negative still gets moveCost's own "
         "max(0)/[1,19] legality gate applied on top -- never invents a negative cost "
         "[RE orders.md STATIC PIN steps 1-2, movement.h's own terrainEffectSum overlay citation]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/1);  // seed 1
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioMap map = makeUniformMap(1, 2);
    map.hexes[1].terrModIdx = 3;
    map.terrainMods = makeTerrainMods(3, {0, -5, 0, 0, 0});  // col1 = -5: seed 1 + (-5) == -4

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/0, 0, 9001, /*movePoints=*/10)}, unitTypes);
    BattleState st = buildBattleState(set);

    CHECK(moveCost(st.units[0], unitTypes, map, tileInfo, terrFx, transFx, /*fromHexId=*/0, /*toHexId=*/1) ==
         kBlockedMoveCost);
}

TEST_CASE("[corpus] BULL1 hex 2030's real `.TMD` row (terrModIdx 51, col1 == 1) adds exactly 1 to "
         "Radford's Grass Move seed via moveCost, stepping from an adjacent hex whose road/rail "
         "never faces 2030 [RE 00414bc0 / 00414c40:99-121]",
         "[corpus]") {
    namespace fs = std::filesystem;
    using cwg2::test::corpusDataRoot;
    const fs::path root = corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const ScenarioSet set = loadScenarioSet(paths, paths.scenarioDir() / "BULL1.NSC");
    const SpreadTable unitTypes = loadSpreadTable(paths.spreadDir() / "UNITTYPE.TXT");
    const TileInfoTable tileInfo = loadTileInfo(paths.spreadDir() / "TILEINFO.TXT");
    const TerrFxTable terrFx = loadTerrFx(paths.spreadDir() / "TERRFX.TXT");
    const TransFxTable transFx = loadTransFx(paths.spreadDir() / "TRANSFX.TXT");
    BattleState st = buildBattleState(set);

    int radford = -1;
    for (size_t i = 0; i < st.units.size(); ++i)
        if (st.units[i].hexId == 6938) radford = int(i);
    REQUIRE(radford >= 0);  // [INV] same fixture precondition as the sibling BULL1 corpus tests above

    // Hex 2030's own real .TMD row (BULL1.TMD row 51, corpus-verified this
    // pass): {0, 1, 0, 0, 0} -- col1 == 1. Its own roadCode/railCode are both
    // 0 in the corpus, so no road-following ever applies into 2030 no matter
    // which neighbor a step comes from.
    const MapHex* h2030 = hexAt(set.map, 2030);
    REQUIRE(h2030 != nullptr);
    REQUIRE(h2030->terrModIdx == 51);
    REQUIRE(h2030->roadCode == 0);
    REQUIRE(set.map.terrainMods.size() > 51);
    REQUIRE(set.map.terrainMods[51].raw == std::vector<int>{0, 1, 0, 0, 0});

    // Hex 2029 (2030's (col,row-1) neighbor under the even-column table --
    // 2030 == col20/row30) shares 2030's own elevation (5, corpus-verified),
    // so the climb term is zero: the seed is plain Grass Move for Radford's
    // real class/formation (5/Cavalry, 0/march -- 3, the SAME row the
    // sibling BULL1 corpus test above reads) plus the overlay's col1 (1).
    const MapHex* h2029 = hexAt(set.map, 2029);
    REQUIRE(h2029 != nullptr);
    CHECK(h2029->elevGrid == h2030->elevGrid);

    CHECK(moveCost(st.units[size_t(radford)], unitTypes, set.map, tileInfo, terrFx, transFx,
                  /*fromHexId=*/2029, /*toHexId=*/2030) == 4);
}

TEST_CASE("executeMove: the MP==1->0 quirk fires after every step, not a rounding artifact "
         "[RE 0045c1e0_state_ExecuteMoveOrder.c:153-155]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx(/*cost=*/3);
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/202, 0, 9001, /*movePoints=*/4)}, unitTypes);
    BattleState st = buildBattleState(set);
    UndoStack undo;

    // A single 3-cost step: 4 - 3 == 1, which the quirk forces to 0 rather
    // than leaving a "phantom" 1 MP the unit can never actually spend on
    // anything (every real per-hex cost in this table is >= 1).
    const OrderResult r =
        executeMove(st, 0, /*toHexId=*/302, {unitTypes, emptyWeaponTable(), map, tileInfo, terrFx, transFx}, &undo);
    REQUIRE(r.ok);
    CHECK(st.units[0].mp == 0);  // NOT 1

    // Undo restores the pre-quirk MP (4) along with position -- the quirk is
    // an executeMove-time side effect, not baked into moveCost's own return.
    REQUIRE(undo.undoLast(st));
    CHECK(st.units[0].mp == 4);
}

TEST_CASE("[corpus] Radford's REAL 18 MP, on the UNTOUCHED BULL1 turn-1 placement: "
         "computeMovePath follows the anchor road to 6931 at exactly cost 16 THROUGH three "
         "infantry-occupied hexes, none of which is itself a legal endpoint "
         "[RE orders.md: STATIC PIN corpus check, Stage 10 Task 2b]",
         "[corpus]") {
    namespace fs = std::filesystem;
    using cwg2::test::corpusDataRoot;
    const fs::path root = corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const ScenarioSet set = loadScenarioSet(paths, paths.scenarioDir() / "BULL1.NSC");
    const SpreadTable unitTypes = loadSpreadTable(paths.spreadDir() / "UNITTYPE.TXT");
    const TileInfoTable tileInfo = loadTileInfo(paths.spreadDir() / "TILEINFO.TXT");
    const TerrFxTable terrFx = loadTerrFx(paths.spreadDir() / "TERRFX.TXT");
    const TransFxTable transFx = loadTransFx(paths.spreadDir() / "TRANSFX.TXT");
    BattleState st = buildBattleState(set);

    int radford = -1;
    for (size_t i = 0; i < st.units.size(); ++i)
        if (st.units[i].hexId == 6938) radford = int(i);
    REQUIRE(radford >= 0);  // [INV]
    REQUIRE(st.units[size_t(radford)].mp == 18);  // [INV] Radford's real BULL1.UDT movePoints

    // STAGE 10 TASK 2b (closes the GH #15 over-blocking gap Task 2's own
    // sibling test used to isolate via eviction -- see this file's own git
    // history for the prior "ISOLATION" workaround): BULL1's real turn-1
    // placement stations THREE Confederate Infantry (Stack 1, same as
    // Radford's own Cavalry) directly ON three of the anchor road's eight
    // hexes (6837, 6836, 6834) and one Confederate Artillery (Stack 2) on a
    // fourth (6835) -- all corpus-verified, own probe this pass. The
    // infantry hexes now TRANSIT legally (the original's own cap-2-only
    // transit gate, `state_MoveStepLegalCost` 0045e900) but stay refused as
    // ENDPOINTS (Andy's own uniform pair ruling, movement.h's own
    // `legalMoves` citation); the artillery hex was never gated at all
    // (Stack 1 vs 2 always allowed, `stackPairAllowed`) so it is BOTH a
    // legal transit hex AND a legal endpoint. No eviction needed anymore --
    // asserted directly against the real, untouched placement below.

    // [RE orders.md: STATIC PIN corpus check] The pin's own rejected
    // alternative isn't "hex 6932 is unreachable" (team-lead correction --
    // the plan's original wording was imprecise): it's that the STRAIGHT
    // COLUMN PATH ITSELF, walked start to finish with no road, costs 24 >
    // 18 and so is never a viable ROUTE to 6931. Verified here step by step
    // against the real corpus (no road resolves on any of these six
    // intermediate hexes -- masks == 1, plain Grass -- until the final
    // 6932->6931 step, which IS a real road hex but whose own exits are N/
    // SW, not the S-facing direction this approach needs, matching test
    // (b)'s own citation): six Grass steps at 3 plus the final Grass+Major
    // Road+Tree step at 6 (test (b)'s own corpus-verified figure) = 24.
    // MUTATION-VERIFY EXEMPTION: this path is off-road on every one of its
    // 7 steps except the last (6932->6931, which fails its OWN road-digit
    // check per test (b)'s citation), so the "SUM instead of replacing with
    // Contig" mutation (mutation-verify #1) does NOT change this total --
    // it's a by-construction check of the plain seed-summation math, not a
    // road-mutation detector. The 6931 path/legalMoves checks below (and
    // test (a)) remain the operative road-mutation guards.
    {
        const int column[] = {6938, 6937, 6936, 6935, 6934, 6933, 6932, 6931};
        int columnTotal = 0;
        for (int i = 0; i + 1 < 8; ++i) {
            columnTotal += moveCost(st.units[size_t(radford)], unitTypes, set.map, tileInfo, terrFx, transFx,
                                    column[i], column[i + 1]);
        }
        CHECK(columnTotal == 24);
    }

    // computeMovePath does NOT include the origin hex (movement.h's own
    // citation: "the origin hex is NOT included -- every entry is a hex
    // actually STEPPED INTO"), so the real anchor's 9-hex-including-start
    // sequence the pin describes is this 8-entry vector here. This IS the
    // cheapest route to 6931 (Dijkstra), unlike the always-unaffordable
    // straight column above.
    const std::vector<int> expected = {6837, 6836, 6835, 6834, 6833, 6832, 6831, 6931};
    CHECK(computeMovePath(st, radford, unitTypes, set.map, tileInfo, terrFx, transFx, 6931) == expected);

    const auto reached = legalMoves(st, radford, unitTypes, set.map, tileInfo, terrFx, transFx);
    REQUIRE(reached.count(6931) == 1);
    CHECK(reached.at(6931) == 16);

    // Stage 10 Task 2b's own centerpiece: the three infantry-occupied road
    // hexes are real, freely-transited terrain (the path above steps
    // through all three) but never legal MOVE ENDPOINTS (Stack 1==1,
    // `stackPairAllowed` refuses the pair) -- excluded from `legalMoves`'
    // own result set. The artillery-occupied hex (6835, Stack 1 vs 2,
    // always allowed) stays a legal endpoint like any ordinary hex.
    for (const int infantryHex : {6837, 6836, 6834}) CHECK(reached.count(infantryHex) == 0);
    CHECK(reached.count(6835) == 1);

    // [RE orders.md: STATIC PIN corpus check + own re-derivation] 6932 IS
    // reachable too, more cheaply than the full column above, via a HYBRID
    // path: the SAME road for 6 steps to 6832 (cost 12, this test's own
    // `expected` prefix) then ONE step off the road to 6932 (+3). 6832->6932
    // is direction 1 (NE of column 68, an EVEN column) -- and 6832's OWN
    // code (2100100) corroborates no road crosses this edge: it opens only
    // sides 0 and 3 (N/S), not side 1. CORRECTED mechanism (team-lead's
    // original phrasing read the wrong hex's code -- flagged and agreed):
    // moveCost's road-following reads the DESTINATION's (6932's) own
    // MapHex::roadCode at the side facing the SOURCE -- `directionToward
    // (6932, 6832)`, not `directionToward(6832, 6932)` above -- and 6932's
    // roadCode/railCode are BOTH 0 outright (asserted directly against the
    // corpus below): no side digit is ever nonzero regardless of direction,
    // so no road/rail id resolves and the seed (plain Grass, Move=3)
    // stands. 12 + 3 == 15, affordable at 18 MP.
    REQUIRE(reached.count(6932) == 1);
    CHECK(reached.at(6932) == 15);
    {
        CHECK(directionToward(6832, 6932) == 1);  // NE of even column 68, corroborating citation above
        const MapHex* h6832 = hexAt(set.map, 6832);
        REQUIRE(h6832 != nullptr);
        CHECK(h6832->roadCode == 2100100);  // sides 0/3 (N/S) open, not side 1 -- corroborating, not the
                                            // quantity moveCost itself reads for this step (see above)
        const MapHex* h6932 = hexAt(set.map, 6932);
        REQUIRE(h6932 != nullptr);
        CHECK(h6932->roadCode == 0);  // the ACTUAL quantity moveCost reads (destination's own code) -- 0
        CHECK(h6932->railCode == 0);
    }
}

TEST_CASE("legalMoves/executeMove refuse the hexes 00475620 puts off the map: the last column, the last row "
          "and row 0 of odd columns (#49)") {
    // 0045e900 tests both endpoints with 00475620 (45e90e, 45e928): col <= xsize - 2,
    // row <= ysize - 2, and row >= 1 on an odd column. A 6x6 board: column 5 and row 5 are off.
    const SpreadTable unitTypes = makeStackUnitTypes();
    const ScenarioMap map = makeUniformMap(6, 6);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeStackTerrFx(/*cost=*/1);
    const TransFxTable transFx = makeUniformTransFx();
    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/202, 0, /*unitTypeId=*/1004, /*movePoints=*/20)},
                              unitTypes);
    BattleState st = buildBattleState(set);

    const auto reached = legalMoves(st, 0, unitTypes, map, tileInfo, terrFx, transFx);
    CHECK(reached.count(200) == 1);  // row 0 of an even column is on the map
    CHECK(reached.count(404) == 1);  // col 4 = xsize - 2, row 4 = ysize - 2
    CHECK(reached.count(100) == 0);  // row 0, odd column
    CHECK(reached.count(300) == 0);
    CHECK(reached.count(205) == 0);  // the last row
    CHECK(reached.count(502) == 0);  // the last column

    UndoStack undo;
    const OrderResult r = executeMove(st, 0, 300, {unitTypes, emptyWeaponTable(), map, tileInfo, terrFx, transFx}, &undo);
    CHECK_FALSE(r.ok);
    CHECK(st.units[0].hexId == 202);

    // The source endpoint too (45e928): a unit standing on an off-map hex cannot step anywhere.
    st.moveUnit(0, 300);
    const auto fromOff = legalMoves(st, 0, unitTypes, map, tileInfo, terrFx, transFx);
    CHECK(fromOff.count(301) == 0);
    CHECK(fromOff.count(201) == 0);
    CHECK(fromOff.count(401) == 0);
}

TEST_CASE("a completed move stores a refreshed stat9 at the hex the unit ends on; an undo restores the pre-move "
          "value and a refused order stores nothing [RE 0045c1e0 45cbaf / 45cbc7]",
          "[stage28][move-stat9]") {
    // Grass (Morale 0) everywhere; hex 1 also carries Road, Morale +9 here, so the terrain term
    // tells the origin (0) from the destination (9).
    const SpreadTable unitTypes = makeUnitTypes();
    const std::string terrFxTsv =
        kTerrFxHeader +
        "1\tGrass\t1\t0\tGrass\t0\t3\t3\t0\t3\t0\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tGrass\r\n"
        "6\tRoad\t1\t0\tRoad\t0\t1\t3\t0\t3\t0\t1\t0\t-1\t1\t0\t9\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tRoad\tRoad\r\n";
    const TwoRowTerrain fx = makeTwoRowTerrain(terrFxTsv);
    const RuleTables tables{unitTypes, emptyWeaponTable(), fx.map, fx.tileInfo, fx.terrFx, fx.transFx};

    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hexId=*/0, 0, 9001, /*movePoints=*/10)}, unitTypes);
    BattleState st = buildBattleState(set);
    BattleUnit& unit = st.units[0];
    for (int BattleUnit::* stat : {&BattleUnit::stat7, &BattleUnit::stat8, &BattleUnit::stat10, &BattleUnit::stat11})
        unit.*stat = 40;
    constexpr int kStale = 5;
    unit.stat9 = kStale;
    UndoStack undo;

    // Refused (no such hex): nothing is stored.
    REQUIRE_FALSE(executeMove(st, 0, /*toHexId=*/909, tables, &undo).ok);
    CHECK(unit.stat9 == kStale);

    // weightedAvg = round(0.85 * 40 + 0.15 * 1 (no leader)) = 34; no attrition, history or weapon
    // term. At the origin the refresh is 34; on the road hex 34 + 9.
    {
        BattleState atOrigin = st;
        REQUIRE(refreshUnitMorale(atOrigin, 0, tables) == 34);
    }
    REQUIRE(executeMove(st, 0, /*toHexId=*/1, tables, &undo).ok);
    CHECK(unit.hexId == 1);
    CHECK(unit.stat9 == 43);

    // The undo snapshot is the record as it stood before the executor ran.
    REQUIRE(undo.undoLast(st));
    CHECK(unit.hexId == 0);
    CHECK(unit.stat9 == kStale);
}
