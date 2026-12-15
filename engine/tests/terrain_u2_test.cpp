#include "tile_mask_fixture.h"
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
#include <tuple>
#include <vector>

#include "combat_test_util.h"
#include "corpus_util.h"
#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "rules/ai_planner.h"
#include "rules/movement.h"

using namespace cwg2;
using namespace cwg2::rules_test;

namespace {
// Grass (id 1) Move 2 / Flee 3, Tree (id 4) Move 3 / Flee 2, class 1 both formations.
TerrFxTable grassTreeTerrFx() {
    std::string tsv = kTerrFxHeader;
    for (const auto& [id, move, flee] : {std::tuple{1, 2, 3}, std::tuple{4, 3, 2}}) {
        for (int formation : {0, 1}) {
            std::vector<std::string> c(29, "0");
            c[0] = std::to_string(id); c[1] = "T"; c[2] = "1"; c[3] = std::to_string(formation); c[4] = "T";
            c[6] = std::to_string(move); c[9] = std::to_string(flee); c[11] = "1"; c[27] = "T"; c[28] = "T";
            for (size_t i = 0; i < c.size(); ++i) tsv += (i ? "\t" : "") + c[i];
            tsv += "\r\n";
        }
    }
    return parseTerrFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TERRFX.TXT");
}
// Shipped TRANSFX shape: 1 -> Index 1, 32768 -> Index 4, 32769 (Grass/Tree) -> Index 0 (decompose).
TransFxTable grassTreeTransFx() {
    const std::string tsv = kTransFxHeader + "1\t1\t0\t0\tGrass\t\t\r\n" + kTransFxTreeRow +
                            "32769\t0\t1\t1\tGrass/Tree\t\t\r\n";
    return parseTransFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TRANSFX.TXT");
}
// TILEINFO: tile 1 = Grass (1), tile 2 = Tree (32768) -- the tile-derived mask the port used to read.
TileInfoTable grassTreeTiles() {
    const std::string tsv =
        "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
        "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
        "1\t1\tGrass\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n"
        "2\t32768\tTree\t0\t1\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";
    return parseTileInfo(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TILEINFO.TXT");
}
BattleUnit infantry(int hexId) {
    BattleUnit u;
    u.hexId = hexId; u.unitTypeIdx = 0; u.formation = 0;  // makeUnitTypes row 0: 9001, class 1
    return u;
}
}  // namespace

TEST_CASE("terrainEffectSum decomposes MapHex::u2, not the tile-derived mask (Lane D)", "[stage14][terrain-u2]") {
    const SpreadTable types = makeUnitTypes();
    const TerrFxTable terrain = grassTreeTerrFx();
    const TransFxTable trans = grassTreeTransFx();
    const TileInfoTable tiles = grassTreeTiles();
    ScenarioMap map = makeUniformMap(5, 5);
    hexRef(map, 203).tileId = 2;      // tree tile: effectiveTerrFxMask = 32768 (Tree only)
    hexRef(map, 203).u2 = 32769;      // the original's word: Grass|Tree -> TRANSFX Index 0 -> Grass + Tree
    const BattleUnit u = infantry(202);
    const TerrainEffectSum move = terrainEffectSum(u, types, map, tiles, terrain, trans, 203, &TerrFxRow::move);
    REQUIRE(move.resolved);
    CHECK(move.total == 5);  // Grass 2 + Tree 3 (the port read 3)
    CHECK(terrainEffectSum(u, types, map, tiles, terrain, trans, 203, &TerrFxRow::flee).total == 5);  // 3 + 2
    CHECK(moveCost(u, types, map, tiles, terrain, trans, 202, 203) == 5);
    hexRef(map, 204).u2 = 32768;      // grass TILE but the word says Tree -> Tree only
    CHECK(terrainEffectSum(u, types, map, tiles, terrain, trans, 204, &TerrFxRow::move).total == 3);  // port read 2
    hexRef(map, 204).u2 = 0;  // no modifier, so Move stays zero
    CHECK(terrainEffectSum(u, types, map, tiles, terrain, trans, 204, &TerrFxRow::move).resolved);
    CHECK(moveCost(u, types, map, tiles, terrain, trans, 203, 204) == kBlockedMoveCost);
}

TEST_CASE("#68: a zero terrain word retains the order gates and the hex's modifier", "[terrain-u2][empty68]") {
    const SpreadTable types = makeUnitTypes();
    const auto terrain = grassTreeTerrFx();
    const auto trans = grassTreeTransFx();
    const auto tiles = grassTreeTiles();
    ScenarioMap map = makeUniformMap(5, 5);
    MapHex& target = hexRef(map, 203);
    target.u2 = 0;
    target.terrModIdx = 1;
    map.terrainMods = {TerrainMod{{0, 0, 0, 0, 0}}, TerrainMod{{-2, 3, 4, 5, 6}}};
    const BattleUnit u = infantry(202);
    const auto at = [&](int TerrFxRow::*field, int range = 0) {
        return terrainEffectSum(u, types, map, tiles, terrain, trans, 203, field, TerrainModContext{range});
    };
    CHECK(terrainAllRowsNonZero(at(&TerrFxRow::rest)));
    CHECK(terrainAllRowsNonZero(at(&TerrFxRow::digIn)));
    CHECK(at(&TerrFxRow::morale).total == -2);
    CHECK(at(&TerrFxRow::attack).total == 4);
    CHECK(at(&TerrFxRow::attack, 1).total == 0);
    CHECK(at(&TerrFxRow::coverNatural).total == 5);
    CHECK(at(&TerrFxRow::coverPrepared).total == 6);
    CHECK(at(&TerrFxRow::flee).total == 3);
    CHECK(moveCost(u, types, map, tiles, terrain, trans, 202, 203) == 3);
    target.u2 = 2;  // no translation, so the base record cannot be built
    CHECK_FALSE(at(&TerrFxRow::move).resolved);
    CHECK_FALSE(terrainAllRowsNonZero(at(&TerrFxRow::rest)));
}

TEST_CASE("Retreat admission is unchanged by the u2 decomposition on a tree hex", "[stage14][terrain-u2]") {
    const SpreadTable types = makeUnitTypes();
    ScenarioMap map = makeUniformMap(5, 5);
    hexRef(map, 203).tileId = 2;
    hexRef(map, 203).u2 = 32769;  // Flee Grass 3 + Tree 2 = 5: still in [1,19]
    CHECK(retreatAdmits(infantry(202), types, map, grassTreeTiles(), grassTreeTerrFx(), grassTreeTransFx(), 203));
}

TEST_CASE("AI structure tests read MapHex::u2 (00437190)", "[stage14][terrain-u2]") {
    // FUN_00437190: a neighbour with a gate bit (0x20|0x40) AND a structure bit.
    ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tiles = grassTreeTiles();
    AiMapContext ctx{&map, &tiles, nullptr, nullptr};
    CHECK_FALSE(hexHasNeighborStructure(ctx, 202));
    hexRef(map, 203).u2 = 0x20 | 0x100;  // the word alone carries the bits; no tile does
    CHECK(hexHasNeighborStructure(ctx, 202));
}

TEST_CASE("moveCost's road probe reads MapHex::u2 (00415200 param_1[3])", "[stage14][terrain-u2]") {
    // 1x2 map: hex 1 = (col 0, row 1), hex 0 its side-0 neighbour (directionToward(1, 0) == 0).
    ScenarioMap map = makeUniformMap(1, 2);
    hexRef(map, 0).u2 = 1;
    hexRef(map, 1).u2 = 1 | 0x100;           // the WORD has Grass + Road ...
    hexRef(map, 1).tileId = 1;               // ... the TILE is plain Grass (tile mask 1, no road bit)
    hexRef(map, 1).roadCode = 2100000;       // side 0 digit 1: road toward hex 0
    std::string terrTsv = kTerrFxHeader;
    // Grass id 1: Contig 0, Move 4; Road id 6: Contig 2, Move 0 (class 1, formation 0).
    terrTsv += "1\tGrass\t1\t0\tGrass\t0\t4\t3\t0\t3\t0\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tGrass\r\n";
    terrTsv += "6\tRoad\t1\t0\tRoad\t2\t0\t3\t0\t3\t0\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tRoad\tRoad\r\n";
    const TerrFxTable terrain = parseTerrFx(reinterpret_cast<const uint8_t*>(terrTsv.data()), terrTsv.size(), "TERRFX.TXT");
    const std::string transTsv = kTransFxHeader + "1\t1\t0\t0\tGrass\t\t\r\n" + "256\t6\t2\t0\tRoad\t\t\r\n" +
                                 "257\t0\t2\t0\tGrass/Road\t\t\r\n";
    const TransFxTable trans = parseTransFx(reinterpret_cast<const uint8_t*>(transTsv.data()), transTsv.size(), "TRANSFX.TXT");
    // Seed at hex 1 = Grass 4 + Road 0 = 4 (in [1,19]); road bit present in u2 -> Road id 6 -> Contig 2 replaces it.
    // Red (tile-mask probe, or tile-mask seed): no road bit -> the seed 4 stands.
    CHECK(moveCost(infantry(0), makeUnitTypes(), map, grassTreeTiles(), terrain, trans, 0, 1) == 2);
}

TEST_CASE("scoreEngineerHex reads MapHex::u2 (00436c90:15)", "[stage14][terrain-u2]") {
    // Defend strategy: distance 2 -> 10/(2+1) = 3; a direct-structure bit (0x100) without 0x80000 on an
    // empty hex adds 0x96 = 150 (ai_planner.cpp:791-794). The tile mask (Grass) carries no such bit.
    ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tiles = grassTreeTiles();
    const AiMapContext ctx{&map, &tiles, nullptr, nullptr};
    BattleState state;
    BattleUnit eng = infantry(202);
    state.addUnit(eng);
    CHECK(scoreEngineerHex(state, 0, 204, /*globalStrategy=*/1, ctx) == 3);
    hexRef(map, 204).u2 = 0x100;
    CHECK(scoreEngineerHex(state, 0, 204, /*globalStrategy=*/1, ctx) == 153);
}

TEST_CASE("Shipped BULL1 tree hex 10 sums Grass + Trees (class 1 column)", "[corpus][stage14][terrain-u2]") {
    const auto root = test::corpusDataRoot();
    if (!std::filesystem::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const ScenarioSet set = loadScenarioSet(paths, paths.scenarioDir() / "BULL1.NSC");
    const SpreadTable types = loadSpreadTable(paths.spreadDir() / "UNITTYPE.TXT");
    const TileInfoTable tiles = loadTileInfo(paths.spreadDir() / "TILEINFO.TXT");
    const TerrFxTable terrain = loadTerrFx(paths.spreadDir() / "TERRFX.TXT");
    const TransFxTable trans = loadTransFx(paths.spreadDir() / "TRANSFX.TXT");
    const MapHex* hex = hexAt(set.map, 10);
    REQUIRE(hex);
    REQUIRE(hex->u2 == 32769);                              // T1 corpus pin (laned-impact.log)
    REQUIRE(effectiveTerrFxMask(*hex, tiles) == 32768u);    // the port's former key
    REQUIRE(hex->terrModIdx == 99999);
    BattleUnit u;
    const int idCol = findColumn(types, "ID");
    for (size_t i = 0; i < types.rows.size(); ++i)
        if (cellIntAt(types, int(i), idCol, -1) == 1001) u.unitTypeIdx = int(i);  // class 1 (stage13 pin)
    REQUIRE(u.unitTypeIdx >= 0);
    u.formation = 0;
    CHECK(terrainEffectSum(u, types, set.map, tiles, terrain, trans, 10, &TerrFxRow::move).total == 6);  // 3 + 3
    CHECK(terrainEffectSum(u, types, set.map, tiles, terrain, trans, 10, &TerrFxRow::flee).total == 5);  // 3 + 2
    CHECK(terrainEffectSum(u, types, set.map, tiles, terrain, trans, 10, &TerrFxRow::coverNatural).total == 1);  // 2 -> 1
}
