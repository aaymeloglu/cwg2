#include <catch2/catch_test_macros.hpp>

#include <stdexcept>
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

TEST_CASE("sheetPalette returns page 0's decoded CMAP") {
    TileInfoTable t = miniTable();
    IndexedImage sheet;
    sheet.width = 640;
    sheet.height = 480;
    sheet.pixels.assign(640 * 480, 0);
    sheet.palette[7] = Color{10, 20, 30};

    std::vector<IndexedImage> pages;
    pages.push_back(std::move(sheet));
    TileSet ts = TileSet::forTest(t, std::move(pages));

    const auto& pal = ts.sheetPalette();
    REQUIRE(pal[7].r == 10);
    REQUIRE(pal[7].g == 20);
    REQUIRE(pal[7].b == 30);
}

TEST_CASE("sheetPalette throws loudly when page 0 is unavailable") {
    TileInfoTable t = miniTable();
    TileSet ts = TileSet::forTest(t, {});  // no pages supplied at all
    REQUIRE_THROWS_AS(ts.sheetPalette(), std::runtime_error);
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

// --- minimapCellForTileId: the minimap's own third (3px/hex) extraction ---

TEST_CASE("minimapCellForTileId: 3x3 cell rect, addressed like cellForTileId but at kMinimapCellPx") {
    TileInfoTable t = miniTable();
    IndexedImage sheet;
    sheet.width = 640;
    sheet.height = 480;
    sheet.pixels.assign(640 * 480, 0);
    // Fill cell (4,0)'s whole 70x60 body with one distinct index so every
    // possible center sample lands on it, regardless of the exact formula.
    for (int y = 0; y < 60; ++y)
        for (int x = 280; x < 350; ++x) sheet.pixels[size_t(y) * 640 + size_t(x)] = 77;

    std::vector<IndexedImage> pages;
    pages.push_back(std::move(sheet));
    TileSet ts = TileSet::forTest(t, std::move(pages));

    auto c = ts.minimapCellForTileId(5);  // id 5 -> page 0, cellX 4, cellY 0
    REQUIRE(c.has_value());
    CHECK(c->w == TileSet::kMinimapCellPx);
    CHECK(c->h == TileSet::kMinimapCellPx);
    CHECK(c->srcX == 4 * TileSet::kMinimapCellPx);
    CHECK(c->srcY == 0 * TileSet::kMinimapCellPx);
    for (int y = c->srcY; y < c->srcY + c->h; ++y)
        for (int x = c->srcX; x < c->srcX + c->w; ++x)
            CHECK(c->sheet->pixels[size_t(y) * size_t(c->sheet->width) + size_t(x)] == 77);
    REQUIRE_FALSE(ts.minimapCellForTileId(999).has_value());
}

TEST_CASE("minimapCellForTileId: nearest-center-pixel sample, not an average across the source cell") {
    // Split cell (0,1)'s 70x60 body into a left/right half with two DIFFERENT
    // indices. If the downsample averaged (impossible for palette indices
    // anyway) or sampled the wrong point, this would show a blended or
    // uniform result; nearest-center-pixel instead shows each output column
    // picking up whichever half its own sample point falls in.
    TileInfoTable t = miniTable();
    IndexedImage sheet;
    sheet.width = 640;
    sheet.height = 480;
    sheet.pixels.assign(640 * 480, 0);
    for (int y = 60; y < 120; ++y) {   // cell (0,1): x=0..69, y=60..119
        for (int x = 0; x < 35; ++x) sheet.pixels[size_t(y) * 640 + size_t(x)] = 10;   // left half
        for (int x = 35; x < 70; ++x) sheet.pixels[size_t(y) * 640 + size_t(x)] = 20;  // right half
    }

    std::vector<IndexedImage> pages;
    pages.push_back(std::move(sheet));
    TileSet ts = TileSet::forTest(t, std::move(pages));

    auto c = ts.minimapCellForTileId(6);  // id 6 -> page 0, cellX 0, cellY 1
    REQUIRE(c.has_value());
    const IndexedImage& mini = *c->sheet;
    const int w = mini.width;
    // centerSample(i,3,70) = floor((i+0.5)*70/3) = 11, 35, 58 for i=0,1,2 --
    // column 0 lands in the left half, columns 1-2 in the right half.
    CHECK(mini.pixels[size_t(c->srcY) * size_t(w) + size_t(c->srcX) + 0] == 10);
    CHECK(mini.pixels[size_t(c->srcY) * size_t(w) + size_t(c->srcX) + 1] == 20);
    CHECK(mini.pixels[size_t(c->srcY) * size_t(w) + size_t(c->srcX) + 2] == 20);
}

TEST_CASE("minimapCellForTileId shares one decoded minimap sheet across ids on the same page") {
    TileInfoTable t = miniTable();
    IndexedImage sheet;
    sheet.width = 640;
    sheet.height = 480;
    sheet.pixels.assign(640 * 480, 0);

    std::vector<IndexedImage> pages;
    pages.push_back(std::move(sheet));
    TileSet ts = TileSet::forTest(t, std::move(pages));

    auto a = ts.minimapCellForTileId(5);
    auto b = ts.minimapCellForTileId(6);
    REQUIRE(a.has_value());
    REQUIRE(b.has_value());
    CHECK(a->sheet == b->sheet);   // shared decode, no per-tile copy
    CHECK((a->srcX != b->srcX || a->srcY != b->srcY));  // distinct cells

    // minimapCellForTileId's own sheet is NOT the same object as
    // cellForTileId's full-size sheet -- two independently cached tiers.
    auto full = ts.cellForTileId(5);
    REQUIRE(full.has_value());
    CHECK(full->sheet != a->sheet);
}
