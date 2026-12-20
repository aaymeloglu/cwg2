#include <catch2/catch_test_macros.hpp>
#include "gamedata/tileinfo.h"
using namespace cwg2;

static std::string kMini =
    "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
    "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
    "440\t1\tCity\t6\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n"
    "not-a-row\t\t\t\t\t\t\t\t\t\t\t\t\t\t\t\r\n"   // skipped: id not int in (0,10000)
    "880\t256\tRail Bridge\t12\t1\t0\t9999999\t99\t1\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";

TEST_CASE("parseTileInfo keeps engine-filtered rows and maps columns") {
    auto t = parseTileInfo(reinterpret_cast<const uint8_t*>(kMini.data()), kMini.size(),
                           "TILEINFO.TXT");
    REQUIRE(t.rows.size() == 2);
    REQUIRE(t.rows[0].id == 440);
    REQUIRE(t.rows[0].page == 6);
    REQUIRE(t.rows[0].cellX == 0);
    REQUIRE(t.rows[0].cellY == 0);
    REQUIRE(t.rows[0].overlayClass == 0);
    REQUIRE(t.rows[1].id == 880);
    REQUIRE(t.rows[1].terrFx == 256);          // the water-route bit 0x100
    REQUIRE(t.rows[1].overlayClass == 1);
}

TEST_CASE("rowForId resolves ids and misses cleanly") {
    auto t = parseTileInfo(reinterpret_cast<const uint8_t*>(kMini.data()), kMini.size(),
                           "TILEINFO.TXT");
    REQUIRE(t.rowForId(880) == 1);
    REQUIRE(t.rowForId(12345) == -1);
}

TEST_CASE("parseTileInfo fills all four list entries like loader_GetSubField: 0 past the last comma, the "
          "defaults only for an absent cell [RE 004131e0 cases 7 9 0xb 0xc, 00475560]",
          "[stage333]") {
    const std::string text =
        "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
        "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
        "486\t64\tRiver\t5\t0\t0\t9999999\t\"2,4\"\t1\t9999999\t1000000\t\"4900009,4009900\"\t"
        "\"9909000,9009009,9009090\"\t2000000\t3000000\t0\r\n"
        "487\t1\tClear\t5\t0\t1\t9999999\r\n";
    const auto t = parseTileInfo(reinterpret_cast<const uint8_t*>(text.data()), text.size(), "TILEINFO.TXT");
    REQUIRE(t.rows.size() == 2);
    const auto& listed = t.rows[0];
    CHECK(listed.basePatterns == std::array<int, 4>{2, 4, 0, 0});
    CHECK(listed.roadPatterns == std::array<int, 4>{9999999, 0, 0, 0});
    CHECK(listed.streamPatterns == std::array<int, 4>{4900009, 4009900, 0, 0});
    CHECK(listed.railPatterns == std::array<int, 4>{9909000, 9009009, 9009090, 0});
    CHECK(listed.coastPattern == 1000000);
    CHECK(listed.wallPattern == 2000000);
    CHECK(listed.fortPattern == 3000000);
    const auto& shortRow = t.rows[1];  // the row stops after Pattern: the record's initial values stay
    CHECK(shortRow.basePatterns == std::array<int, 4>{99, 99, 99, 99});
    CHECK(shortRow.roadPatterns == std::array<int, 4>{5555555, 5555555, 5555555, 5555555});
    CHECK(shortRow.streamPatterns == std::array<int, 4>{5555555, 5555555, 5555555, 5555555});
    CHECK(shortRow.railPatterns == std::array<int, 4>{5555555, 5555555, 5555555, 5555555});
    CHECK(shortRow.coastPattern == 0);
}
