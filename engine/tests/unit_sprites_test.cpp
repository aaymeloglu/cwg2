#include <catch2/catch_test_macros.hpp>

#include <vector>

#include "battle/unit_sprites.h"

using namespace cwg2;

namespace {

std::vector<IndexedImage> eightBlankSheets() {
    std::vector<IndexedImage> sheets;
    sheets.reserve(8);
    for (int i = 0; i < 8; ++i) {
        IndexedImage sheet;
        sheet.width = 640;
        sheet.height = 480;
        sheet.pixels.assign(640 * 480, 0);
        sheets.push_back(std::move(sheet));
    }
    return sheets;
}

}  // namespace

TEST_CASE("unit cell rect: class row-pair + facing/sub column layout") {
    UnitSpriteSet us = UnitSpriteSet::forTest(eightBlankSheets());

    auto c = us.cell(/*gfxClass=*/0, /*side=*/0, /*state=*/0, /*facing=*/0, /*tier=*/0);
    REQUIRE(c.has_value());
    REQUIRE(c->srcX == 0);
    REQUIRE(c->srcY == 0);
    REQUIRE(c->w == 70);
    REQUIRE(c->h == 60);

    auto c2 = us.cell(0, 0, /*state=*/1, /*facing=*/2, /*tier=*/1);
    REQUIRE(c2.has_value());
    REQUIRE(c2->srcX == 70 * 7);  // facing 2, sub 1 -> col 2*3+1=7
    REQUIRE(c2->srcY == 60 * 1);  // state 1, class 0 -> row 1

    auto c3 = us.cell(/*gfxClass=*/5, 0, 0, /*facing=*/3, /*tier=*/0);
    // class 5 -> file index 1 within the side; facing 3 (group 9) -> fixed col 7
    REQUIRE(c3.has_value());
    REQUIRE(c3->srcX == 70 * 7);
    REQUIRE(c3->srcY == 60 * ((5 & 3) * 2));
    REQUIRE(c3->sheet == us.sheetForTest(0, /*fileIndex=*/1));
}

TEST_CASE("side selects the sheet family") {
    UnitSpriteSet us = UnitSpriteSet::forTest(eightBlankSheets());

    auto south = us.cell(0, /*side=*/0, 0, 0, 0);
    auto north = us.cell(0, /*side=*/1, 0, 0, 0);
    REQUIRE(south.has_value());
    REQUIRE(north.has_value());
    REQUIRE(south->sheet == us.sheetForTest(0, 0));
    REQUIRE(north->sheet == us.sheetForTest(1, 0));
    REQUIRE(south->sheet != north->sheet);
    // Same geometry, different backing sheet.
    REQUIRE(south->srcX == north->srcX);
    REQUIRE(south->srcY == north->srcY);
}

TEST_CASE("unit cell: out-of-range inputs yield nullopt") {
    UnitSpriteSet us = UnitSpriteSet::forTest(eightBlankSheets());

    REQUIRE_FALSE(us.cell(/*gfxClass=*/16, 0, 0, 0, 0).has_value());
    REQUIRE_FALSE(us.cell(-1, 0, 0, 0, 0).has_value());
    REQUIRE_FALSE(us.cell(0, /*side=*/2, 0, 0, 0).has_value());
    REQUIRE_FALSE(us.cell(0, 0, /*state=*/2, 0, 0).has_value());
    REQUIRE_FALSE(us.cell(0, 0, 0, /*facing=*/4, 0).has_value());
    REQUIRE_FALSE(us.cell(0, 0, 0, 0, /*tier=*/3).has_value());
}

TEST_CASE("unit cell: missing sheet yields nullopt rather than a crash") {
    // Only 4 sheets supplied (side 0 only) — side 1 lookups must fail cleanly.
    std::vector<IndexedImage> sheets = eightBlankSheets();
    sheets.resize(4);
    UnitSpriteSet us = UnitSpriteSet::forTest(std::move(sheets));

    REQUIRE(us.cell(0, 0, 0, 0, 0).has_value());
    REQUIRE_FALSE(us.cell(0, /*side=*/1, 0, 0, 0).has_value());
}
