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
