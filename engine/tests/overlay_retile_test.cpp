// #333: the overlay retile (004995a0) and its selectors (re/notes/engineering.md "Overlay retile").
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <initializer_list>
#include <string>
#include <vector>

#include "combat_test_util.h"  // makeUniformMap, hexRef
#include "rules/overlay_retile.h"

using namespace cwg2;
using namespace cwg2::overlay;
using cwg2::rules_test::hexRef;
using cwg2::rules_test::makeUniformMap;

namespace {

// One TILEINFO row; every pattern column defaults to all wildcards and BasePat to 0 (any base).
struct Row {
    int id;
    unsigned mask;
    int overlay = 1;
    const char* pattern = "9999999";
    const char* base = "0";
    const char* road = "9999999";
    const char* coast = "9999999";
    const char* stream = "9999999";
    const char* rail = "9999999";
    const char* wall = "9999999";
    const char* fort = "9999999";
};

TileInfoTable table(std::initializer_list<Row> rows) {
    std::string tsv =
        "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
        "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n";
    for (const Row& r : rows)
        tsv += std::to_string(r.id) + '\t' + std::to_string(r.mask) + "\tRow\t0\t0\t0\t" + r.pattern + '\t' +
               r.base + '\t' + std::to_string(r.overlay) + '\t' + r.road + '\t' + r.coast + '\t' + r.stream + '\t' +
               r.rail + '\t' + r.wall + '\t' + r.fort + "\t0\r\n";
    return parseTileInfo(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TILEINFO.TXT");
}

// TRANSFX rows for the given terrain words (00414700 finds a row or answers 99999).
TransFxTable words(std::initializer_list<unsigned> values) {
    std::string tsv = "TerrFX ID\tIndex\tGraphic id\tLOS Block?\tName\t\tComment\r\n";
    for (unsigned v : values) tsv += std::to_string(v) + "\t1\t0\t0\tWord\t\t\r\n";
    return parseTransFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TRANSFX.TXT");
}

constexpr int kNone = kNoOverlayId;
using Slots = std::vector<int>;

// A 3x3 grass map; the tests work on hex 101 (column 1, row 1).
struct Board {
    ScenarioMap map = makeUniformMap(3, 3);
    MapHex& hex = hexRef(map, 101);
};

}  // namespace

TEST_CASE("004990e0 matches sides 1..6 first, then tries centre 1, 2, 3 and 4 by the stream and river bits, "
          "and 0 only without either [RE 004990e0]",
          "[stage333][retile]") {
    const std::array<int, 4> lead1{1100000, 5555555, 5555555, 5555555};
    CHECK(streamMatches(lead1, 100000, 0x20));
    CHECK_FALSE(streamMatches(lead1, 100000, 0));
    CHECK_FALSE(streamMatches(lead1, 10000, 0x20));  // side 1 differs
    const std::array<int, 4> lead2{2100000, 5555555, 5555555, 5555555};
    CHECK(streamMatches(lead2, 100000, 0x40));
    CHECK_FALSE(streamMatches(lead2, 100000, 0x20));
    const std::array<int, 4> lead3{3100000, 5555555, 5555555, 5555555};
    CHECK(streamMatches(lead3, 100000, 0x20));
    CHECK(streamMatches(lead3, 100000, 0x40));
    CHECK_FALSE(streamMatches(lead3, 100000, 0));
    const std::array<int, 4> lead4{4100000, 5555555, 5555555, 5555555};
    CHECK(streamMatches(lead4, 100000, 0));
    CHECK(streamMatches(lead4, 100000, 0x60));
    CHECK_FALSE(streamMatches(lead4, 100000, 0x40));  // river without stream skips centre 4
    const std::array<int, 4> lead0{100000, 5555555, 5555555, 5555555};
    CHECK(streamMatches(lead0, 4100000, 0));
    CHECK_FALSE(streamMatches(lead0, 100000, 0x20));
}

TEST_CASE("004995a0 puts a stream back with the first row whose Stream and Coast columns pass, the city base "
          "making the lead digit 5 [RE 004995a0 499628, 004a4250]",
          "[stage333][retile]") {
    const auto tiles = table({{.id = 1, .mask = 1, .overlay = 0},
                              {.id = 700, .mask = 0x20, .coast = "0999999", .stream = "1100000"},
                              {.id = 701, .mask = 0x20, .stream = "5100000"},
                              {.id = 702, .mask = 0x20, .stream = "1100000"}});
    const auto trans = words({0x21, 0x23});
    Board b;
    b.hex.list3 = {700, kNone, kNone, kNone};
    b.hex.u13 = 1100000;
    b.hex.u12 = 1000000;  // the first row's Coast column wants a lead 0

    SECTION("plain") {
        b.hex.u2 = 0x21;
        REQUIRE(retileOverlays(b.map, tiles, trans, 101));
        CHECK(b.hex.list3 == Slots{702, kNone, kNone, kNone});
        CHECK(b.hex.u13 == 1100000);
    }
    SECTION("on a city base") {
        b.hex.u2 = 0x23;
        REQUIRE(retileOverlays(b.map, tiles, trans, 101));
        CHECK(b.hex.list3 == Slots{701, kNone, kNone, kNone});
        CHECK(b.hex.u13 == 5100000);  // the code is written back
    }
    SECTION("without a TRANSFX row for the word with the stream bit the retile fails") {
        b.hex.u2 = 0x21;
        REQUIRE_FALSE(retileOverlays(b.map, tiles, words({0x23}), 101));
        CHECK(b.hex.list3 == Slots{kNone, kNone, kNone, kNone});  // the caller restores the cells
    }
}

TEST_CASE("004a4250 with no connected side clears the stream bit and overlays and writes a zero code "
          "[RE 004a4250]",
          "[stage333][retile]") {
    const auto tiles = table({{.id = 1, .mask = 1, .overlay = 0}, {.id = 700, .mask = 0x20}});
    Board b;
    b.hex.u2 = 0x21;
    b.hex.list3 = {700, kNone, kNone, kNone};
    CHECK(placeStream(b.hex, tiles, words({0x21}), {1, 0, 0, 0, 0, 0, 0}));
    CHECK(b.hex.u2 == 0x1);
    CHECK(b.hex.list3 == Slots{kNone, kNone, kNone, kNone});
    CHECK(b.hex.u13 == 0);
}

TEST_CASE("004a4c10 places a river overlay; with no connected side it sets the first passing row as the base "
          "tile instead [RE 004a4c10]",
          "[stage333][retile]") {
    const auto tiles = table({{.id = 1, .mask = 1, .overlay = 0},
                              {.id = 800, .mask = 0x40, .stream = "2100000"},
                              {.id = 801, .mask = 0x40, .stream = "2010000"}});
    const auto trans = words({0x41});
    Board b;
    b.hex.u2 = 0x41;
    b.hex.tileId = 5;
    SECTION("connected") {
        REQUIRE(placeRiver(b.hex, tiles, trans, {2, 0, 1, 0, 0, 0, 0}));
        CHECK(b.hex.list3 == Slots{801, kNone, kNone, kNone});
        CHECK(b.hex.u13 == 2010000);
        CHECK(b.hex.tileId == 5);
    }
    SECTION("alone") {
        b.hex.list3 = {800, kNone, kNone, kNone};
        REQUIRE(placeRiver(b.hex, tiles, trans, {2, 0, 0, 0, 0, 0, 0}));
        CHECK(b.hex.tileId == 1);  // any class: the grass row is first
        CHECK(b.hex.u2 == 0x1);
        CHECK(b.hex.list3 == Slots{kNone, kNone, kNone, kNone});
        CHECK(b.hex.u13 == 0);
    }
}

TEST_CASE("004a25a0 takes only road rows on a road hex, checks Fort on a fortified hex, and puts trees back "
          "with a grass base [RE 004a25a0, 00411660, 00411380]",
          "[stage333][retile]") {
    const auto tiles = table({{.id = 1, .mask = 1, .overlay = 0},
                              {.id = 900, .mask = 0x100, .road = "1100000", .fort = "0999999"},
                              {.id = 901, .mask = 0x100, .road = "1100000"},
                              {.id = 951, .mask = 0x8000}});
    const auto trans = words({0x101, 0x111, 0x8101});
    Board b;
    b.hex.u17 = 1000000;
    SECTION("road hex") {
        b.hex.u2 = 0x101;
        REQUIRE(placeRoad(b.hex, tiles, trans, {1, 1, 0, 0, 0, 0, 0}));
        CHECK(b.hex.list3 == Slots{900, kNone, kNone, kNone});
        CHECK(b.hex.roadCode == 1100000);
    }
    SECTION("fortified road hex") {
        b.hex.u2 = 0x111;
        REQUIRE(placeRoad(b.hex, tiles, trans, {1, 1, 0, 0, 0, 0, 0}));
        CHECK(b.hex.list3 == Slots{901, kNone, kNone, kNone});
    }
    SECTION("hex without road bits: the first passing row of any class (004a2c50)") {
        b.hex.u2 = 0x1;
        REQUIRE(placeRoad(b.hex, tiles, words({0x1}), {1, 1, 0, 0, 0, 0, 0}));
        CHECK(b.hex.list3 == Slots{1, kNone, kNone, kNone});
    }
    SECTION("trees") {
        b.hex.u2 = 0x8101;
        b.hex.tileId = 5;
        REQUIRE(placeRoad(b.hex, tiles, trans, {1, 1, 0, 0, 0, 0, 0}));
        CHECK(b.hex.tileId == 1);
        CHECK(b.hex.list3 == Slots{900, 951, kNone, kNone});
    }
}

TEST_CASE("004a2920 leads a city road with 5 and marks a connected city neighbour 3; a major or sunken road "
          "refuses [RE 004a2920, 00474650]",
          "[stage333][retile]") {
    const auto tiles = table({{.id = 1, .mask = 1, .overlay = 0}, {.id = 910, .mask = 0x100, .road = "5300000"}});
    Board b;
    b.hex.u2 = 0x101;
    SECTION("city on side 1") {
        hexRef(b.map, 100).u2 |= 2;
        REQUIRE(placeCityRoad(b.map, b.hex, tiles, {1, 1, 0, 0, 0, 0, 0}));
        CHECK(b.hex.list3 == Slots{910, kNone, kNone, kNone});
        CHECK(b.hex.roadCode == 0);  // not written back
    }
    SECTION("no city") { CHECK_FALSE(placeCityRoad(b.map, b.hex, tiles, {1, 1, 0, 0, 0, 0, 0})); }
    SECTION("major road") {
        hexRef(b.map, 100).u2 |= 2;
        b.hex.u2 = 0x301;
        CHECK_FALSE(placeCityRoad(b.map, b.hex, tiles, {1, 1, 0, 0, 0, 0, 0}));
    }
}

TEST_CASE("0040eb80 accepts the ground pattern one lower and lets only the tile's 9 match in the Coast column "
          "[RE 0040eb80 40ed8e..40eeb9]",
          "[stage333][retile]") {
    const auto tiles = table({{.id = 1, .mask = 1, .overlay = 0},
                              {.id = 520, .mask = 0x80, .pattern = "0000000", .coast = "1011100"},
                              {.id = 521, .mask = 0x80, .pattern = "0000000", .coast = "9011100"}});
    const auto trans = words({0x81});
    Board b;
    b.hex.u2 = 0x81;
    b.hex.u4 = 1111111;
    SECTION("tile wildcard") {
        REQUIRE(placeCoast(b.hex, tiles, trans, {0, 0, 1, 1, 1, 0, 0}));
        CHECK(b.hex.list3 == Slots{521, kNone, kNone, kNone});
        CHECK(b.hex.u12 == 11100);
    }
    SECTION("a 9 in the code is no wildcard") {
        REQUIRE(placeCoast(b.hex, tiles, trans, {9, 0, 1, 1, 1, 0, 0}));
        CHECK(b.hex.list3 == Slots{521, kNone, kNone, kNone});
    }
    SECTION("exact code") {
        REQUIRE(placeCoast(b.hex, tiles, trans, {1, 0, 1, 1, 1, 0, 0}));
        CHECK(b.hex.list3 == Slots{520, kNone, kNone, kNone});
    }
    SECTION("ground pattern neither equal nor one higher (the corpus's 2VICKS1 hex 810)") {
        b.hex.u4 = 1;
        CHECK_FALSE(placeCoast(b.hex, tiles, trans, {1, 0, 1, 1, 1, 0, 0}));
    }
}

TEST_CASE("004995a0 gives rail on a city base lead 3; 004a5600 with no connected side drops the rail "
          "[RE 004995a0 499686, 004a5600]",
          "[stage333][retile]") {
    const auto tiles = table({{.id = 1, .mask = 1, .overlay = 0},
                              {.id = 850, .mask = 0x400, .rail = "3100000"},
                              {.id = 851, .mask = 0x400, .rail = "1100000"}});
    const auto trans = words({0x401, 0x403});
    Board b;
    b.hex.list3 = {851, kNone, kNone, kNone};
    b.hex.railCode = 1100000;
    SECTION("city") {
        b.hex.u2 = 0x403;
        REQUIRE(retileOverlays(b.map, tiles, trans, 101));
        CHECK(b.hex.list3 == Slots{850, kNone, kNone, kNone});
        CHECK(b.hex.railCode == 3100000);
    }
    SECTION("open ground") {
        b.hex.u2 = 0x401;
        REQUIRE(retileOverlays(b.map, tiles, trans, 101));
        CHECK(b.hex.list3 == Slots{851, kNone, kNone, kNone});
    }
    SECTION("no connected side") {
        b.hex.u2 = 0x401;
        REQUIRE(placeRail(b.hex, tiles, trans, {1, 0, 0, 0, 0, 0, 0}));
        CHECK(b.hex.u2 == 0x1);
        CHECK(b.hex.list3 == Slots{kNone, kNone, kNone, kNone});
        CHECK(b.hex.railCode == 0);
    }
}

TEST_CASE("004a6010 and 004a3570 place their overlay, or with no connected side the first passing base tile; "
          "the wall code matches with 9 on either side [RE 004a6010, 004a3570, 004994d0]",
          "[stage333][retile]") {
    const auto tiles = table({{.id = 1, .mask = 1, .overlay = 0},
                              {.id = 860, .mask = 0x800, .rail = "1100000"},
                              {.id = 870, .mask = 0x1000, .wall = "1100000"}});
    Board b;
    b.hex.tileId = 5;
    SECTION("unbuilt rail") {
        b.hex.u2 = 0x801;
        const auto trans = words({0x801});
        REQUIRE(placeUnbuiltRail(b.hex, tiles, trans, {1, 1, 0, 0, 0, 0, 0}));
        CHECK(b.hex.list3 == Slots{860, kNone, kNone, kNone});
        CHECK(b.hex.railCode == 1100000);
        REQUIRE(placeUnbuiltRail(b.hex, tiles, trans, {1, 0, 0, 0, 0, 0, 0}));
        CHECK(b.hex.tileId == 1);
        CHECK(b.hex.u2 == 0x1);
        CHECK(b.hex.list3 == Slots{kNone, kNone, kNone, kNone});
    }
    SECTION("wall") {
        b.hex.u2 = 0x1001;
        const auto trans = words({0x1001});
        REQUIRE(placeWall(b.hex, tiles, trans, {1, 1, 0, 0, 0, 0, 9}));
        CHECK(b.hex.list3 == Slots{870, kNone, kNone, kNone});
        CHECK(b.hex.u15 == 1100009);
        REQUIRE(placeWall(b.hex, tiles, trans, {1, 0, 0, 0, 0, 0, 0}));
        CHECK(b.hex.tileId == 1);
        CHECK(b.hex.u2 == 0x1);
        CHECK(b.hex.list3 == Slots{kNone, kNone, kNone, kNone});
    }
}

TEST_CASE("00410980 takes the first pontoon row whose Stream column passes 004990e0 [RE 00410980]",
          "[stage333][retile]") {
    const auto tiles = table({{.id = 1, .mask = 1, .overlay = 0},
                              {.id = 1168, .mask = 0x2000, .stream = "2100000"},
                              {.id = 1169, .mask = 0x2000, .stream = "2010000"}});
    Board b;
    b.hex.u2 = 0x2041;
    b.hex.u13 = 2010000;
    REQUIRE(placePontoon(b.hex, tiles));
    CHECK(b.hex.list3 == Slots{1169, kNone, kNone, kNone});
    b.hex.u13 = 2001000;
    CHECK_FALSE(placePontoon(b.hex, tiles));
}

TEST_CASE("00411380 sets a trees base on open ground and a trees overlay beside a road; 004118b0 clears "
          "swamp and places swamp trees [RE 00411380, 004118b0]",
          "[stage333][retile]") {
    const auto tiles = table({{.id = 1, .mask = 1, .overlay = 0, .base = "1"},
                              {.id = 950, .mask = 0x8000, .overlay = 0, .base = "1"},
                              {.id = 951, .mask = 0x8000, .base = "1"},
                              {.id = 960, .mask = 0x40000, .base = "1"}});
    Board b;
    b.hex.u5 = 1;
    SECTION("open ground") {
        b.hex.u2 = 0x8001;
        REQUIRE(placeTrees(b.hex, tiles, words({0x8001})));
        CHECK(b.hex.tileId == 950);
        CHECK(b.hex.list3 == Slots{kNone, kNone, kNone, kNone});
    }
    SECTION("beside a road") {
        b.hex.u2 = 0x8101;
        REQUIRE(placeTrees(b.hex, tiles, words({0x8101})));
        CHECK(b.hex.list3 == Slots{951, kNone, kNone, kNone});
    }
    SECTION("BasePat not listed and no ground pattern") {
        b.hex.u2 = 0x8001;
        b.hex.u5 = 7;
        CHECK_FALSE(placeTrees(b.hex, tiles, words({0x8001})));
        b.hex.u4 = 1;  // any ground pattern admits the row
        CHECK(placeTrees(b.hex, tiles, words({0x8001})));
    }
    SECTION("swamp") {
        b.hex.u2 = 0x8009;
        REQUIRE(placeTrees(b.hex, tiles, words({0x48001})));
        CHECK(b.hex.u2 == 0x8001);
        CHECK(b.hex.list3 == Slots{960, kNone, kNone, kNone});
    }
}

TEST_CASE("0040d150 matches Fort with the tile's 9 only, takes any class when the lead digit is 0, and with "
          "a zero code drops the forts first [RE 0040d150, 0040dad0]",
          "[stage333][retile]") {
    const auto tiles = table({{.id = 1, .mask = 1, .overlay = 0, .fort = "0000000"},
                              {.id = 1160, .mask = 0x10, .fort = "2100000"},
                              {.id = 1161, .mask = 0x10, .fort = "2900000"},
                              {.id = 1162, .mask = 0x10, .fort = "0100000"}});
    const auto trans = words({0x11});
    Board b;
    b.hex.u2 = 0x11;
    CHECK(placeFort(b.hex, tiles, trans, {2, 1, 0, 0, 0, 0, 0}, 0x10));
    CHECK(b.hex.list3 == Slots{1160, kNone, kNone, kNone});
    CHECK(placeFort(b.hex, tiles, trans, {2, 9, 0, 0, 0, 0, 0}, 0x10));
    CHECK(b.hex.list3 == Slots{1161, kNone, kNone, kNone});
    CHECK(placeFort(b.hex, tiles, trans, {0, 1, 0, 0, 0, 0, 0}, 0x10));
    CHECK(b.hex.list3 == Slots{1162, kNone, kNone, kNone});
    CHECK_FALSE(placeFort(b.hex, tiles, words({0x1}), {2, 1, 0, 0, 0, 0, 0}, 0x10));
    CHECK(placeFort(b.hex, tiles, words({0x1}), {0, 0, 0, 0, 0, 0, 0}, 0x10));
    CHECK(b.hex.list3 == Slots{1, kNone, kNone, kNone});  // the forts went; the grass row took a slot
}

TEST_CASE("004995a0 reads every code from the cell as it was, drops classes without a case, and leaves an "
          "empty cell alone [RE 004995a0 4995c0, 499628..4996db]",
          "[stage333][retile]") {
    const auto tiles = table({{.id = 1, .mask = 1, .overlay = 0},
                              {.id = 700, .mask = 0x20, .stream = "5100000"},
                              {.id = 800, .mask = 0x40, .stream = "2100000"},
                              {.id = 1088, .mask = 0x10000}});
    const auto trans = words({0x63, 0x1});
    Board b;
    SECTION("stream then river") {
        b.hex.u2 = 0x63;
        b.hex.list3 = {700, 800, kNone, kNone};
        b.hex.u13 = 2100000;
        REQUIRE(retileOverlays(b.map, tiles, trans, 101));
        CHECK(b.hex.list3 == Slots{700, 800, kNone, kNone});
        CHECK(b.hex.u13 == 2100000);  // the stream wrote 5100000; the river read 2100000 from the copy
    }
    SECTION("Rocky Knoll") {
        b.hex.list3 = {1088, kNone, kNone, kNone};
        REQUIRE(retileOverlays(b.map, tiles, trans, 101));
        CHECK(b.hex.list3 == Slots{kNone, kNone, kNone, kNone});
    }
    SECTION("no overlay") {
        const MapHex before = b.hex;
        REQUIRE(retileOverlays(b.map, tiles, words({}), 101));
        CHECK(b.hex.list3 == before.list3);
    }
}
