// #333: the Engineer's river cases (re/notes/engineering.md "River work").
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <vector>

#include "gamedata/game_set.h"
#include "rules/abatis_strip.h"
#include "rules/battle_state.h"
#include "rules/campaign_writeback.h"
#include "rules/movement.h"
#include "rules/orders.h"
#include "rules/overlay_retile.h"
#include "rules/river_works.h"
#include "rules_test_util.h"
#include "tileinfo_fixture.h"

using namespace cwg2;
using namespace cwg2::tile_test;
using cwg2::rules_test::kBeginnerNoLog;
using cwg2::rules_test::makeSet;
using cwg2::rules_test::makeUnit;

namespace {

constexpr int kEngineerType = 9020, kInfantryType = 9001;

SpreadTable engineerTypes() {
    SpreadTable t;
    t.header = {"ID", "MP", "class", "Stack"};
    t.rows = {{"9020", "5", "2", "2"}, {"9001", "5", "1", "2"}};
    return t;
}

// The bundled tables and one scenario's map, with units placed on it. MCDL1 hex 22 is a grass river
// (u2 0x41, River 773) that takes a bridge; 2FRED1 hex 1405 carries an authored one (u2 0x2041).
struct River {
    GameDataPaths paths{std::filesystem::path(CWG2_REPO_ROOT) / "engine/data/CWG2DATA"};
    TileInfoTable tiles = loadTileInfo(paths.spreadDir() / "TILEINFO.TXT");
    TransFxTable trans = loadTransFx(paths.spreadDir() / "TRANSFX.TXT");
    TerrFxTable terrFx = loadTerrFx(paths.spreadDir() / "TERRFX.TXT");
    SpreadTable unitTypes = engineerTypes();
    SpreadTable weapons = rules_test::makeWeapons();
    ScenarioMap map;
    BattleState st;

    River(const char* stem, std::vector<UnitRecord> units) {
        map = loadScenarioMap(paths, findScenarioManifestByStem(paths, stem)).map;
        for (UnitRecord& u : units) u.weaponId = 501;
        st = buildBattleState(makeSet(units, unitTypes, weapons));
    }
    MapHex& hex(int id) { return *hexAt(map, id); }
    DigInResult digIn(int unitIdx, UndoStack* undo = nullptr) {
        return applyDigIn(st, unitIdx, unitTypes, map, tiles, terrFx, trans, weapons, SupplyTier::kFull,
                          kBeginnerNoLog, undo);
    }
};

// An Engineer in formation 1 (the only one River's Dig In? lets dig) with its full 5 MP.
UnitRecord engineer(int id, int side, int hexId) {
    return makeUnit(id, side, hexId, 0, kEngineerType, 5, 50, 50, /*formation=*/1);
}
UnitRecord infantry(int id, int side, int hexId) { return makeUnit(id, side, hexId, 0, kInfantryType, 5); }

bool sameCell(const MapHex& a, const MapHex& b) {
    return a.tileId == b.tileId && a.list3 == b.list3 && a.u2 == b.u2 && a.u13 == b.u13 && a.roadCode == b.roadCode;
}

unsigned slotMasks(const MapHex& hex, const TileInfoTable& tiles) {
    unsigned masks = 0;
    for (int id : hex.list3) masks |= overlay::maskOf(id, tiles);
    return masks;
}

}  // namespace

TEST_CASE("00412950's terrain word: the base row sets its mask, a Trees base ORs, overlay rows OR their mask, "
          "a later base row overwrites, and the walk ends after the base once slot 0 is empty "
          "[RE 00412950 4129cc..412a5f]",
          "[stage333][river]") {
    Board b;
    SECTION("base then overlays") {
        const auto tiles = table({{.id = 1, .mask = 1, .overlay = 0}, {.id = 774, .mask = 0x40}, {.id = 1168, .mask = 0x2000}});
        b.hex.tileId = 1;
        b.hex.u2 = 0x10000;
        b.hex.list3 = {774, 1168, kNone, kNone};
        overlay::rebuildTerrainWord(b.hex, tiles);
        CHECK(b.hex.u2 == 0x2041);  // the old 0x10000 is gone: the base row sets, not ORs
    }
    SECTION("a Trees base ORs into the old word") {
        const auto tiles = table({{.id = 7, .mask = 0x8000, .overlay = 0}});
        b.hex.tileId = 7;
        b.hex.u2 = 0x10001;
        b.hex.list3 = {kNone, kNone, kNone, kNone};
        overlay::rebuildTerrainWord(b.hex, tiles);
        CHECK(b.hex.u2 == 0x18001);
    }
    SECTION("an overlay row before the base row is overwritten") {
        const auto tiles = table({{.id = 774, .mask = 0x40}, {.id = 1, .mask = 1, .overlay = 0}});
        b.hex.tileId = 1;
        b.hex.list3 = {774, kNone, kNone, kNone};
        overlay::rebuildTerrainWord(b.hex, tiles);
        CHECK(b.hex.u2 == 1);
    }
    SECTION("a second row with the base id overwrites again") {
        const auto tiles = table({{.id = 1, .mask = 1, .overlay = 0}, {.id = 774, .mask = 0x40}, {.id = 1, .mask = 2, .overlay = 0}});
        b.hex.tileId = 1;
        b.hex.list3 = {774, kNone, kNone, kNone};
        overlay::rebuildTerrainWord(b.hex, tiles);
        CHECK(b.hex.u2 == 2);
    }
    SECTION("a base-class row in a slot adds nothing") {
        const auto tiles = table({{.id = 1, .mask = 1, .overlay = 0}, {.id = 5, .mask = 8, .overlay = 0}});
        b.hex.tileId = 1;
        b.hex.list3 = {5, kNone, kNone, kNone};
        overlay::rebuildTerrainWord(b.hex, tiles);
        CHECK(b.hex.u2 == 1);
    }
    SECTION("slot 0 empty stops the walk at the base") {
        const auto tiles = table({{.id = 1, .mask = 1, .overlay = 0}, {.id = 774, .mask = 0x40}});
        b.hex.tileId = 1;
        b.hex.list3 = {kNone, 774, kNone, kNone};
        overlay::rebuildTerrainWord(b.hex, tiles);
        CHECK(b.hex.u2 == 1);
    }
}

TEST_CASE("The works cases: a river comes first, bridged or not, then a fort, then the Abatis "
          "[RE 004bc390 4bc41c..4bc4c2, 004bbf30, 004bbbc0]",
          "[stage333][river]") {
    MapHex hex;
    hex.u2 = 0x41 | 0x10 | 0x80000;
    CHECK(engineerWorkCase(hex) == EngineerWork::kBuildPontoon);
    hex.u2 |= 0x2000;
    CHECK(engineerWorkCase(hex) == EngineerWork::kDismantlePontoon);
    hex.u2 = 0x11 | 0x80000;
    CHECK(engineerWorkCase(hex) == EngineerWork::kRuinFort);
    hex.u2 = 0x80001;
    CHECK(engineerWorkCase(hex) == EngineerWork::kClearAbatis);
    hex.u2 = 1;
    CHECK(engineerWorkCase(hex) == EngineerWork::kBuildAbatis);
    hex.u2 = 0x2001;  // 0x2000 without the river is no bridge case
    CHECK(engineerWorkCase(hex) == EngineerWork::kBuildAbatis);
}

TEST_CASE("00410550 bridges a river hex: the probe leaves the map alone, the build sets 0x2000, places a "
          "Pontoon row and records the hex; 00410760 takes it down again [RE 00410550, 00410760, 004bbf30]",
          "[stage333][river]") {
    River r("MCDL1", {});
    const MapHex authored = r.hex(22);
    REQUIRE(authored.u2 == 0x41);
    const std::vector<MapHex> before(r.map.hexes);
    REQUIRE(canWorkAt(r.map, r.tiles, r.trans, 22));
    CHECK(sameCell(r.hex(22), authored));

    REQUIRE(workRiver(&r.st, r.map, r.tiles, r.trans, 22));
    CHECK(r.hex(22).u2 == 0x2041);
    CHECK(slotMasks(r.hex(22), r.tiles) == 0x2040);
    CHECK(r.st.pontoonEdits == std::vector<int>{22});
    for (size_t i = 0; i < before.size(); ++i)
        if (before[i].hexId != 22) REQUIRE(sameCell(r.map.hexes[i], before[i]));

    REQUIRE(canWorkAt(r.map, r.tiles, r.trans, 22));  // now case 1
    REQUIRE(workRiver(&r.st, r.map, r.tiles, r.trans, 22));
    CHECK(sameCell(r.hex(22), authored));
    CHECK(r.st.pontoonEdits == std::vector<int>{22, 22});
}

TEST_CASE("A bridge and its removal rebuild only the worked cell's terrain word: the rebuild loop stops "
          "after one cell, so a neighbour's word is left as it was [RE 00410550 4106f5..41074e, "
          "00410760 41090f..410968]",
          "[stage333][river]") {
    River r("MCDL1", {});
    const auto [col, row] = hexNeighbors(0, 22)[0];
    REQUIRE(hexAt(r.map, hexIdOf(col, row)));
    const int near = hexIdOf(col, row);
    const int tampered = r.hex(near).u2 ^ 0x4;
    r.hex(near).u2 = tampered;
    REQUIRE(workRiver(&r.st, r.map, r.tiles, r.trans, 22));
    CHECK(r.hex(near).u2 == tampered);
    REQUIRE(workRiver(&r.st, r.map, r.tiles, r.trans, 22));  // the dismantle
    CHECK(r.hex(near).u2 == tampered);
}

TEST_CASE("Another unit cannot enter the river hex until the bridge is built (cost 5), and cannot again "
          "once it is taken down [RE 00410550, 00410760, 00412950]",
          "[stage333][river]") {
    const auto [col, row] = hexNeighbors(0, 22)[0];
    const int from = hexIdOf(col, row);
    River r("MCDL1", {infantry(1, 0, from)});
    const auto cost = [&] {
        return moveCost(r.st.units[0], r.unitTypes, r.map, r.tiles, r.terrFx, r.trans, from, 22);
    };
    CHECK(cost() == kBlockedMoveCost);  // the river alone stops the unit
    REQUIRE(workRiver(&r.st, r.map, r.tiles, r.trans, 22));
    CHECK(cost() == 5);
    REQUIRE(workRiver(&r.st, r.map, r.tiles, r.trans, 22));
    CHECK(cost() == kBlockedMoveCost);
}

TEST_CASE("A river under a road has no TRANSFX row with 0x2000: the probe and the build refuse and change "
          "nothing [RE 00410550 410564..410597, 00414700]",
          "[stage333][river]") {
    River r("MCDL1", {});
    r.hex(22).u2 = 0x141;
    const MapHex before = r.hex(22);
    CHECK_FALSE(canWorkAt(r.map, r.tiles, r.trans, 22));
    CHECK_FALSE(workRiver(&r.st, r.map, r.tiles, r.trans, 22));
    CHECK(sameCell(r.hex(22), before));
    CHECK(r.st.pontoonEdits.empty());
}

TEST_CASE("The build checks TRANSFX for the word with 0x2000 before placing anything, and the retile sees the "
          "word with 0x2000 set (build) or cleared (dismantle) [RE 00410550 410564..410679, 00410760 41086e]",
          "[stage333][river]") {
    const auto tiles = table({{.id = 1, .mask = 1, .overlay = 0},
                              {.id = 774, .mask = 0x40, .stream = "2100000"},
                              {.id = 1168, .mask = 0x2000}});
    Board b;
    b.hex.tileId = 1;
    b.hex.u13 = 2100000;
    SECTION("no row for 0x2041: refused though a Pontoon row fits") {
        b.hex.u2 = 0x41;
        b.hex.list3 = {774, kNone, kNone, kNone};
        const auto trans = words({0x41});
        CHECK_FALSE(canWorkAt(b.map, tiles, trans, 101));
        CHECK_FALSE(workRiver(nullptr, b.map, tiles, trans, 101));
        CHECK(b.hex.u2 == 0x41);
    }
    SECTION("no row for 0x2040 on a river base tile, where no river overlay is retiled") {
        const auto riverBase = table({{.id = 2, .mask = 0x40, .overlay = 0}, {.id = 1168, .mask = 0x2000}});
        b.hex.tileId = 2;
        b.hex.u2 = 0x40;
        b.hex.list3 = {kNone, kNone, kNone, kNone};
        const auto trans = words({0x40});
        CHECK_FALSE(canWorkAt(b.map, riverBase, trans, 101));
        CHECK_FALSE(workRiver(nullptr, b.map, riverBase, trans, 101));
        CHECK(b.hex.list3 == Slots{kNone, kNone, kNone, kNone});
    }
    SECTION("dismantle: a retile that fails refuses with the cell as it was") {
        b.hex.u2 = 0x2041;
        b.hex.list3 = {774, 1168, kNone, kNone};
        const MapHex before = b.hex;
        CHECK_FALSE(canWorkAt(b.map, tiles, words({0x2041}), 101));
        CHECK_FALSE(workRiver(nullptr, b.map, tiles, words({0x2041}), 101));
        CHECK(sameCell(b.hex, before));
    }
    SECTION("build: the river is put back under 0x2041, the only admitted word") {
        b.hex.u2 = 0x41;
        b.hex.list3 = {774, kNone, kNone, kNone};
        REQUIRE(workRiver(nullptr, b.map, tiles, words({0x2041}), 101));
        CHECK(b.hex.u2 == 0x2041);
    }
    SECTION("dismantle: the river is put back under 0x41, the only admitted word") {
        b.hex.u2 = 0x2041;
        b.hex.list3 = {774, 1168, kNone, kNone};
        REQUIRE(workRiver(nullptr, b.map, tiles, words({0x41}), 101));
        CHECK(b.hex.u2 == 0x41);
        CHECK(b.hex.list3 == Slots{774, kNone, kNone, kNone});
    }
}

TEST_CASE("A retile that fails refuses the build with the cell as it was; a retile that drops an overlay"
          "class without a case takes its bit out of the terrain word [RE 00410550 4106b5..4106d6, 00412950]",
          "[stage333][river]") {
    const auto tiles = table({{.id = 1, .mask = 1, .overlay = 0},
                              {.id = 774, .mask = 0x40, .stream = "2100000"},
                              {.id = 1168, .mask = 0x2000},
                              {.id = 1300, .mask = 0x10000}});
    const auto trans = words({0x41, 0x2041, 0x10041, 0x12041});
    Board b;
    b.hex.tileId = 1;
    b.hex.u2 = 0x10041;
    b.hex.list3 = {774, 1300, kNone, kNone};
    SECTION("the river row no longer fits its code") {
        b.hex.u13 = 2001000;
        const MapHex before = b.hex;
        CHECK_FALSE(canWorkAt(b.map, tiles, trans, 101));
        CHECK_FALSE(workRiver(nullptr, b.map, tiles, trans, 101));
        CHECK(sameCell(b.hex, before));
    }
    SECTION("the Rocky Knoll is not put back") {
        b.hex.u13 = 2100000;
        REQUIRE(workRiver(nullptr, b.map, tiles, trans, 101));
        CHECK(b.hex.list3 == Slots{774, 1168, kNone, kNone});
        CHECK(b.hex.u2 == 0x2041);
    }
}

TEST_CASE("A human Engineer's Dig In on a buildable river builds the bridge and is deleted: men kept for the "
          "org, MP 0, undo cleared [RE 004bc390 4bc5d9..4bc5f5, 0046c670, 004ae1d0]",
          "[stage333][river]") {
    River r("MCDL1", {engineer(1, 0, 22), infantry(2, 0, 121), infantry(3, 1, 306)});
    UndoStack undo;
    undo.push(UndoEntry{});
    const DigInResult result = r.digIn(0, &undo);
    REQUIRE(result.ok);
    CHECK(result.engineerConsumed);
    CHECK_FALSE(result.sideEliminated);
    const BattleUnit& e = r.st.units[0];
    CHECK(e.outcomeCode == kOutcomeExited);
    CHECK(r.st.removedFromRoster(e));
    CHECK(e.men == 0);
    CHECK(e.menAtRemoval == 50);
    CHECK(e.mp == 0);
    CHECK_FALSE(e.dugIn);
    CHECK(r.st.unitsAt(22).empty());
    CHECK(undo.empty());
    CHECK(r.hex(22).u2 == 0x2041);
    CHECK(r.st.pontoonEdits == std::vector<int>{22});
    // 004ae1d0 at the delete: f14 := its men, f23 := its counter, f24 := 1.
    std::vector<OrgRecord> orgs(1);
    r.st.units[0].orgIdx = 0;
    r.st.units[0].combatCounter = 7;
    recordMidBattleDeletes(orgs, r.st);
    CHECK(orgs[0].f14 == 50);
    CHECK(orgs[0].f23 == 7);
    CHECK(orgs[0].f24 == 1);
}

TEST_CASE("A bridge that consumes a side's last unit ends the battle for it [RE 0046c670 46c810, DEVIATION #83]",
          "[stage333][river]") {
    River r("MCDL1", {engineer(1, 0, 22), infantry(2, 1, 306)});
    const DigInResult result = r.digIn(0);
    REQUIRE(result.engineerConsumed);
    CHECK(result.sideEliminated);
}

TEST_CASE("Taking a bridge down keeps the Engineer, zeroes its MP, clears undo and re-sorts the cell by "
          "roster [RE 004bc390 case 1, 00410760, 00412950]",
          "[stage333][river]") {
    River r("2FRED1", {infantry(1, 0, 1405), engineer(2, 0, 1405)});
    REQUIRE(r.hex(1405).u2 == 0x2041);
    REQUIRE(r.st.applyHexOrder(1405, {1, 0}));  // the Engineer stepped in first (0045d492)
    UndoStack undo;
    undo.push(UndoEntry{});
    const DigInResult result = r.digIn(1, &undo);
    REQUIRE(result.ok);
    CHECK(undo.empty());
    CHECK_FALSE(result.engineerConsumed);
    CHECK(r.st.units[1].outcomeCode == kOutcomeActive);
    CHECK(r.st.units[1].men == 50);
    CHECK(r.st.units[1].mp == 0);
    CHECK_FALSE(r.st.units[1].dugIn);
    CHECK(r.hex(1405).u2 == 0x41);
    CHECK(slotMasks(r.hex(1405), r.tiles) == 0x40);
    CHECK(r.st.unitsAt(1405) == std::vector<int>{0, 1});
}

TEST_CASE("Dig In on a river: only formation 1 may (River's Dig In?), the button and the command probe the "
          "build, and the computer's Engineer digs in where it would bridge [RE 004bbf30, 00476e60 476f22]",
          "[stage333][river]") {
    River r("MCDL1", {engineer(1, 0, 22), infantry(2, 1, 306)});
    CHECK(checkDigIn(r.st, 0, r.unitTypes, r.map, r.tiles, r.terrFx, r.trans, DigInCheck::kButton).ok);
    r.st.units[0].formation = 0;
    CHECK_FALSE(checkDigIn(r.st, 0, r.unitTypes, r.map, r.tiles, r.terrFx, r.trans, DigInCheck::kButton).ok);
    r.st.units[0].formation = 1;
    r.hex(22).u2 = 0x141;  // no bridge row: refused before the terrain test
    CHECK(checkDigIn(r.st, 0, r.unitTypes, r.map, r.tiles, r.terrFx, r.trans).reason ==
          "Cannot build or remove works here");
    r.hex(22).u2 = 0x41;

    r.st.aiControlled[0] = true;
    const MapHex before = r.hex(22);
    const DigInResult result = r.digIn(0);
    REQUIRE(result.ok);
    CHECK_FALSE(result.engineerConsumed);
    CHECK(r.st.units[0].dugIn);
    CHECK(sameCell(r.hex(22), before));
    CHECK(r.st.pontoonEdits.empty());
}

TEST_CASE("applyTerrainChanges replays the bridge edits in order on a fresh map and refuses one it cannot make",
          "[stage333][river]") {
    River r("MCDL1", {});
    const ScenarioMap fresh = r.map;
    REQUIRE(workRiver(&r.st, r.map, r.tiles, r.trans, 22));
    REQUIRE(workRiver(&r.st, r.map, r.tiles, r.trans, 121));
    REQUIRE(workRiver(&r.st, r.map, r.tiles, r.trans, 22));
    ScenarioMap loaded = fresh;
    REQUIRE(applyTerrainChanges(loaded, r.tiles, r.st, r.trans));
    for (int id : {22, 121}) CHECK(sameCell(*hexAt(loaded, id), r.hex(id)));
    r.st.pontoonEdits.push_back(0);  // trees, no river
    loaded = fresh;
    CHECK_FALSE(applyTerrainChanges(loaded, r.tiles, r.st, r.trans));
}
