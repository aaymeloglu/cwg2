#include <catch2/catch_test_macros.hpp>
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
using namespace cwg2;

// Mirrors TERRFX.TXT's real, verbatim header (including the genuine leading
// space on " ID" -- terrfx.cpp's own citation) and a handful of real rows,
// hand-copied from the shipped corpus for id 1 (Grass) class 1 (Infantry)
// formation 0/1 and id 6 (Road) class 1 formation 0.
static std::string kMini =
    " ID\tName\tClass\tFormation\tDescription\tContig?\tMove\tForm\tAttack\tFlee\tDig In?\tRest\t"
    "Prepared\tNatural\tO-Move \tH-Move\tMorale\tO-Form\tH-Form\tO-digin\tH-digin\tO-Rest\tH-Rest\t"
    "O-Attack\tH-Attack\tO-Defend\tH-Defend\tName\tDescription\r\n"
    "1\tGrass\t1\t0\tInfantry, Column\t0\t3\t3\t0\t3\t0\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tInfantry, Column\r\n"
    "1\tGrass\t1\t1\tInfantry, Line\t0\t4\t4\t7\t3\t1\t1\t2\t0\t2\t1\t0\t2\t0\t-5\t-5\t-7\t-7\t1\t2\t4\t7\tGrass\tInfantry, Line\r\n"
    "6\tRoad\t1\t0\tInfantry, Column\t0\t1\t3\t0\t3\t0\t1\t0\t-1\t1\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tRoad\tInfantry, Column\r\n";

TEST_CASE("parseTerrFx reads id/class/formation/move despite the leading-space ID header") {
    const TerrFxTable t =
        parseTerrFx(reinterpret_cast<const uint8_t*>(kMini.data()), kMini.size(), "TERRFX.TXT");
    REQUIRE(t.rows.size() == 3);
    CHECK(t.rows[0].id == 1);
    CHECK(t.rows[0].unitClass == 1);
    CHECK(t.rows[0].formation == 0);
    CHECK(t.rows[0].move == 3);
    CHECK(t.rows[1].formation == 1);
    CHECK(t.rows[1].move == 4);
    CHECK(t.rows[2].id == 6);
    CHECK(t.rows[2].move == 1);
}

TEST_CASE("TerrFxTable::find resolves the (id,class,formation) triple, misses cleanly") {
    const TerrFxTable t =
        parseTerrFx(reinterpret_cast<const uint8_t*>(kMini.data()), kMini.size(), "TERRFX.TXT");
    const TerrFxRow* row = t.find(1, 1, 1);
    REQUIRE(row != nullptr);
    CHECK(row->move == 4);

    CHECK(t.find(1, 1, 1)->id == 1);
    CHECK(t.find(99, 1, 0) == nullptr);   // no such terrain id
    CHECK(t.find(1, 99, 0) == nullptr);   // no such unit class for this terrain
}

namespace {
// TileInfoTable's id->row cache is private, populated only by parseTileInfo
// (tileinfo.h's own friend declaration) -- so, matching tileinfo_test.cpp's
// own precedent, these fixtures go through the real parser rather than
// hand-constructing the struct. Rows loosely mirror the real BULL1 example
// cited in terrfx.h's own comment (base tile 37=Grass, overlay 638=Road).
static std::string kTileInfoMini =
    "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
    "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
    "37\t1\tGrass\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n"
    "638\t256\tRoad\t0\t1\t0\t9999999\t99\t1\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";

TileInfoTable tileInfoFixture() {
    return parseTileInfo(reinterpret_cast<const uint8_t*>(kTileInfoMini.data()), kTileInfoMini.size(),
                         "TILEINFO.TXT");
}
}  // namespace

TEST_CASE("effectiveTerrFxMask ORs the base tile's bit with resolving overlays, skips the sentinel") {
    const TileInfoTable info = tileInfoFixture();

    MapHex hex;
    hex.tileId = 37;
    hex.list3 = {638, 99999, 99999, 99999};

    const auto mask = effectiveTerrFxMask(hex, info);
    REQUIRE(mask.has_value());
    CHECK(*mask == (1u | 256u));
}

TEST_CASE("effectiveTerrFxMask is nullopt when the base tile id doesn't resolve") {
    const TileInfoTable info = tileInfoFixture();
    MapHex hex;
    hex.tileId = 12345;
    CHECK_FALSE(effectiveTerrFxMask(hex, info).has_value());
}

TEST_CASE("terrFxIdForBit resolves the oracle-verified Road bit and prioritizes it over Grass") {
    // bit0 (Grass) | bit8 (Road) | bit15 (Trees) set at once -- the exact
    // multi-bit combination battlefield.md's oracle-verified BULL1 hex
    // (unit 1003's own hex, mask 0x8101) carries; Road must win the
    // priority tie-break, matching the oracle's own thumbnail read.
    CHECK(terrFxIdForBit(0x8101) == 6);
    CHECK(terrFxIdForBit(1) == 1);          // Grass alone
    CHECK_FALSE(terrFxIdForBit(0).has_value());  // no bits set
}
