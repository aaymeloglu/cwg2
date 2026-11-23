// Stage 21 #61: the Abatis half of 0040c920 (004102b0 -> 00499a90, then 00412950's cell rebuild).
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
    hex.u2 = 0x10 | 1;                                               // a Fort bit: its half is not ported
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

TEST_CASE("applyAbatisStrips re-applies the record to a loaded map and refuses a hex without Abatis",
          "[stage21][abatis][save]") {
    const TileInfoTable tileInfo = abatisTileInfo();
    ScenarioMap authored = makeUniformMap(4, 4);
    placeAbatis(authored, 202);
    BattleState st;
    st.abatisStrippedHexes = {202};

    ScenarioMap loaded = authored;
    REQUIRE(applyAbatisStrips(loaded, tileInfo, st));
    CHECK(hexRef(loaded, 202).u2 == 1);
    CHECK(hexRef(loaded, 202).list3 == std::vector<int>{kGrassOverlayTileId, 99999, 99999, 99999});

    st.abatisStrippedHexes = {101};  // plain Grass in the scenario
    ScenarioMap plain = authored;
    CHECK_FALSE(applyAbatisStrips(plain, tileInfo, st));
    st.abatisStrippedHexes = {9999};  // off the map
    CHECK_FALSE(applyAbatisStrips(plain, tileInfo, st));
}
