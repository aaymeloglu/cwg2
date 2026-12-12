// Stage 21 #61: the Abatis half of 0040c920 (004102b0 -> 00499a90, then 00412950's cell rebuild).
#include <filesystem>
#include <catch2/catch_test_macros.hpp>

#include <vector>

#include "combat_test_util.h"
#include "rules/abatis_strip.h"
#include "rules/battle_state.h"
#include "rules_test_util.h"

using namespace cwg2;
using namespace cwg2::rules_test;

TEST_CASE("stripAbatisAt clears u2 0x80000 and the Abatis overlay only, and records the hex once "
          "[RE 004102b0 004103b4..004103c6, 00499a90]",
          "[stage21][abatis]") {
    ScenarioMap map = makeUniformMap(4, 4);
    const TileInfoTable tileInfo = abatisTileInfo();
    placeAbatis(map, 202);
    placeAbatis(map, 101);
    BattleState st;

    stripAbatisAt(st, map, tileInfo, 202);
    CHECK(hexRef(map, 202).u2 == 1);
    CHECK(hexRef(map, 202).list3 == std::vector<int>{kGrassOverlayTileId, 99999, 99999, 99999});
    CHECK(st.abatisStrippedHexes == std::vector<int>{202});

    stripAbatisAt(st, map, tileInfo, 101);  // the record stays ascending
    stripAbatisAt(st, map, tileInfo, 202);  // a second strip finds no bit: no change, no duplicate
    CHECK(st.abatisStrippedHexes == std::vector<int>{101, 202});
    CHECK(hexRef(map, 101).u2 == 1);
}

TEST_CASE("stripAbatisAt leaves a hex without Abatis untouched, including its overlays [RE 004102b0 entry test]",
          "[stage21][abatis]") {
    ScenarioMap map = makeUniformMap(4, 4);
    const TileInfoTable tileInfo = abatisTileInfo();
    MapHex& hex = hexRef(map, 202);
    hex.list3 = {kGrassOverlayTileId, kAbatisTileId, 99999, 99999};  // the overlay without the bit in u2
    hex.u2 = 0x10 | 1;                                               // this helper clears abatis only
    const MapHex before = hex;
    BattleState st;
    stripAbatisAt(st, map, tileInfo, 202);
    CHECK(hexRef(map, 202).u2 == before.u2);
    CHECK(hexRef(map, 202).list3 == before.list3);
    CHECK(st.abatisStrippedHexes.empty());
}

TEST_CASE("stripAbatisAt repeats 00412950's rebuild: the cell's owner byte from its occupant, roster order; an "
          "empty cell keeps its owner [RE 00412950 412b1d]",
          "[stage21][abatis]") {
    ScenarioMap map = makeUniformMap(4, 4);
    const TileInfoTable tileInfo = abatisTileInfo();
    placeAbatis(map, 202);
    placeAbatis(map, 303);
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    BattleState st = buildBattleState(makeSet({makeUnit(1001, 0, 202, 0, 9001, 5, 200, 200),
                                               makeUnit(1000, 0, 202, 0, 9001, 5, 200, 200)},
                                              unitTypes, weapons));
    REQUIRE(st.applyHexOrder(202, {1, 0}));  // arrival order, not roster order
    st.vpOwner[202] = 1;
    st.vpOwner[303] = 1;

    stripAbatisAt(st, map, tileInfo, 202);
    CHECK(st.vpOwner.at(202) == 0);
    std::vector<int> rosterOrder = st.unitsAt(202);
    CHECK(st.units[size_t(rosterOrder[0])].rosterIndex < st.units[size_t(rosterOrder[1])].rosterIndex);

    stripAbatisAt(st, map, tileInfo, 303);
    CHECK(st.vpOwner.at(303) == 1);
}

TEST_CASE("applyTerrainChanges re-applies the record to a loaded map and refuses a hex without Abatis",
          "[stage21][abatis][save]") {
    const TileInfoTable tileInfo = abatisTileInfo();
    ScenarioMap authored = makeUniformMap(4, 4);
    placeAbatis(authored, 202);
    BattleState st;
    st.abatisStrippedHexes = {202};

    ScenarioMap loaded = authored;
    REQUIRE(applyTerrainChanges(loaded, tileInfo, st));
    CHECK(hexRef(loaded, 202).u2 == 1);
    CHECK(hexRef(loaded, 202).list3 == std::vector<int>{kGrassOverlayTileId, 99999, 99999, 99999});

    st.abatisStrippedHexes = {101};  // plain Grass in the scenario
    ScenarioMap plain = authored;
    CHECK_FALSE(applyTerrainChanges(plain, tileInfo, st));
    st.abatisStrippedHexes = {9999};  // off the map
    CHECK_FALSE(applyTerrainChanges(plain, tileInfo, st));
}

namespace {
const auto spread = std::filesystem::path(CWG2_REPO_ROOT) / "engine/data/CWG2DATA/SPREAD";
}

TEST_CASE("Engineering builds abatis, capture or dismantling cancels the net edit", "[engineering]") {
    const auto tiles = loadTileInfo(spread / "TILEINFO.TXT");
    const auto trans = loadTransFx(spread / "TRANSFX.TXT");
    BattleState state;
    auto map = makeUniformMap(6, 6);
    auto& hex = hexRef(map, 202);
    hex.u5 = 3;
    hex.u2 = 1;
    hex.list3.assign(4, kNoOverlayId);
    const auto clean = map;
    REQUIRE(canWorkAt(map, tiles, trans, 202));
    CHECK(hex.u2 == 1);
    REQUIRE(engineerWorkAt(state, map, tiles, trans, 202));
    CHECK(hex.list3[0] == 1098);
    CHECK(hex.u2 == 524289);
    CHECK(state.abatisBuiltHexes == std::vector<int>{202});
    auto loaded = clean;
    REQUIRE(applyTerrainChanges(loaded, tiles, state, trans));
    CHECK(hexRef(loaded, 202).list3 == hex.list3);
    SECTION("capture") { captureWorks(state, map, tiles, trans, 202); }
    SECTION("dismantle") { REQUIRE(engineerWorkAt(state, map, tiles, trans, 202)); }
    CHECK(state.abatisBuiltHexes.empty());
    CHECK(state.abatisStrippedHexes.empty());
    CHECK(hex.u2 == 1);
    CHECK(hex.list3.front() == kNoOverlayId);
    hex.u2 = 32769;
    CHECK_FALSE(canWorkAt(map, tiles, trans, 202));
    state.abatisBuiltHexes = {202};
    CHECK_FALSE(applyTerrainChanges(map, tiles, state, trans));
    hex.u2 = 1;
    hex.list3 = {1, 2, 3, 4};
    CHECK_FALSE(canWorkAt(map, tiles, trans, 202));
}

TEST_CASE("Captured fort and engineer demolition share the connected ruin pattern and save replay", "[engineering]") {
    const auto tiles = loadTileInfo(spread / "TILEINFO.TXT");
    const auto trans = loadTransFx(spread / "TRANSFX.TXT");
    BattleState state;
    auto map = makeUniformMap(6, 6);
    auto& hex = hexRef(map, 202);
    auto& next = hexRef(map, 203);
    for (MapHex* h : {&hex, &next}) {
        h->u2 = 17;
        h->list3 = {1166, 99999, 99999, 99999};
        h->u17 = 1000000;
        h->u4 = 0;
    }
    auto loaded = map;
    REQUIRE(canWorkAt(map, tiles, trans, 202));
    CHECK(next.u17 == 1000000);
    next.hexId = -1;
    CHECK_FALSE(canWorkAt(map, tiles, trans, 202));
    next.hexId = 203;
    SECTION("capture") { captureWorks(state, map, tiles, trans, 202); }
    SECTION("demolition") { REQUIRE(engineerWorkAt(state, map, tiles, trans, 202)); }
    CHECK(state.ruinedFortHexes == std::vector<int>{202});
    CHECK(hex.u2 == 131073);
    CHECK(next.u2 == 17);
    CHECK(next.u17 > 1000000);
    CHECK(hex.u17 > 2000000);
    REQUIRE(tiles.rowForId(hex.list3[0]) >= 0);
    CHECK(tiles.rows[size_t(tiles.rowForId(hex.list3[0]))].fortPattern == hex.u17);
    REQUIRE(applyTerrainChanges(loaded, tiles, state, trans));
    CHECK(hexRef(loaded, 202).list3 == hex.list3);
    CHECK(hexRef(loaded, 203).list3 == next.list3);
    CHECK_FALSE(applyTerrainChanges(loaded, tiles, state, trans));
}
