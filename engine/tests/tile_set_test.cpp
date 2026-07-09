#include <catch2/catch_test_macros.hpp>

#include <string>

#include "battle/tile_set.h"
#include "gamedata/tileinfo.h"

using namespace cwg2;

namespace {

// id 5 -> page 0, cellX 4, cellY 0 (mirrors tileinfo_test.cpp's literal style).
static const std::string kMini =
    "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
    "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
    "5\t1\tWater\t0\t4\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n"
    "6\t1\tWater2\t0\t0\t1\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n"
    "9\t1\tOtherPage\t1\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";

TileInfoTable miniTable() {
    return parseTileInfo(reinterpret_cast<const uint8_t*>(kMini.data()), kMini.size(), "TILEINFO.TXT");
}

}  // namespace

TEST_CASE("cell rect formula: (70*X, 60*Y, 70, 60) on page sheet") {
    TileInfoTable t = miniTable();
    IndexedImage sheet;
    sheet.width = 640;
    sheet.height = 480;
    sheet.pixels.assign(640 * 480, 0);
    sheet.pixels[3 * 640 + 283] = 42;  // inside cell (4,0): x=280..349, y=0..59

    std::vector<IndexedImage> pages;
    pages.push_back(std::move(sheet));
    TileSet ts = TileSet::forTest(t, std::move(pages));

    auto c = ts.cellForTileId(5);
    REQUIRE(c.has_value());
    REQUIRE(c->srcX == 280);
    REQUIRE(c->srcY == 0);
    REQUIRE(c->w == 70);
    REQUIRE(c->h == 60);
    REQUIRE(c->sheet->pixels[3 * 640 + 283] == 42);
    REQUIRE_FALSE(ts.cellForTileId(999).has_value());
}

TEST_CASE("two tile ids on the same page share the same decoded sheet") {
    TileInfoTable t = miniTable();
    IndexedImage sheet;
    sheet.width = 640;
    sheet.height = 480;
    sheet.pixels.assign(640 * 480, 0);

    std::vector<IndexedImage> pages;
    pages.push_back(std::move(sheet));
    TileSet ts = TileSet::forTest(t, std::move(pages));

    auto a = ts.cellForTileId(5);
    auto b = ts.cellForTileId(6);
    REQUIRE(a.has_value());
    REQUIRE(b.has_value());
    REQUIRE(a->sheet == b->sheet);  // shared decode, no per-tile copy
    REQUIRE(a->srcY != b->srcY);    // distinct cells within that shared sheet
}

TEST_CASE("a tile id whose row references an unloaded/out-of-range page yields nullopt") {
    TileInfoTable t = miniTable();
    IndexedImage sheet;
    sheet.width = 640;
    sheet.height = 480;
    sheet.pixels.assign(640 * 480, 0);

    // Only page 0 is supplied; id 9 references page 1, out of the vector's range.
    std::vector<IndexedImage> pages;
    pages.push_back(std::move(sheet));
    TileSet ts = TileSet::forTest(t, std::move(pages));

    REQUIRE_FALSE(ts.cellForTileId(9).has_value());
}
