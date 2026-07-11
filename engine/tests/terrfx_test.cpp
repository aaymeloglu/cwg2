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

// Real TRANSFX.TXT header + a subset of real single-bit rows (spec-review
// fix round -- this table, not a name-matching heuristic, is the real
// bitmask->TERRFX-id join). Includes bit=2048 ("Unfinished Rail") -> index
// 11, the ROW THIS PORT HAD WRONG before this fix (previously guessed id
// 24 "Un-Rail Gap" instead of the corpus-correct id 11 "Un-Rail") -- the
// regression case fix round #1 explicitly asked for.
static std::string kTransFxMini =
    "TerrFX ID\tIndex\tGraphic id\tLOS Block?\tName\t\tComment\r\n"
    "1\t1\t0\t0\tGrass\t\t\"(Base terrain, can accept overlays)\"\r\n"
    "256\t6\t2\t0\tRoad\t\t\"(overlay: can be placed on grass, swamp or beach)\"\r\n"
    "32768\t4\t1\t1\tTree\t\t\"If tree only, it is base terrain\"\r\n"
    "2048\t11\t19\t0\tUnfinished Rail\t\t\"(overlay: always placed on grass or beach)\"\r\n"
    "33\t0\t14\t0\tGrass/Stream\t\t\r\n";  // multi-bit combo row: Index==0, never a valid direct id

TEST_CASE("parseTransFx reads the raw bitmask key and its TERRFX.TXT Index") {
    const TransFxTable t =
        parseTransFx(reinterpret_cast<const uint8_t*>(kTransFxMini.data()), kTransFxMini.size(),
                     "TRANSFX.TXT");
    REQUIRE(t.rows.size() == 5);
    CHECK(t.rows[0].rawValue == 1);
    CHECK(t.rows[0].index == 1);
    CHECK(t.rows[3].rawValue == 2048);
    CHECK(t.rows[3].index == 11);   // the corrected mapping, not the old guess (24)
    CHECK(t.rows[4].rawValue == 33);
    CHECK(t.rows[4].index == 0);    // combo row: not a valid direct id
}

TEST_CASE("TransFxTable::find resolves a raw value, misses cleanly") {
    const TransFxTable t =
        parseTransFx(reinterpret_cast<const uint8_t*>(kTransFxMini.data()), kTransFxMini.size(),
                     "TRANSFX.TXT");
    REQUIRE(t.find(256) != nullptr);
    CHECK(t.find(256)->index == 6);
    CHECK(t.find(999999) == nullptr);
}

TEST_CASE("terrFxIdsForMask decomposes a multi-bit mask into every resolved TERRFX id") {
    const TransFxTable t =
        parseTransFx(reinterpret_cast<const uint8_t*>(kTransFxMini.data()), kTransFxMini.size(),
                     "TRANSFX.TXT");
    // bit0 (Grass=1) | bit8 (Road=256) | bit15 (Tree=32768) -- the exact
    // multi-bit combination battlefield.md's oracle-verified BULL1 hex
    // (unit 1003's own hex, mask 0x8101) carries, PLUS the Tree bit (0x8101
    // | 0x8000 = 0x8101 already includes bit15... use the full 3-bit value
    // directly for clarity).
    const auto ids = terrFxIdsForMask(0x8101, t);  // 1 | 256 | 32768
    CHECK(ids == std::vector<int>{1, 6, 4});        // Grass, Road, Tree -- ascending bit order

    CHECK(terrFxIdsForMask(1, t) == std::vector<int>{1});          // Grass alone
    CHECK(terrFxIdsForMask(2048, t) == std::vector<int>{11});      // the fixed Un-Rail case
    CHECK(terrFxIdsForMask(0, t).empty());                          // no bits set
    // 33 = bit0(Grass=1, present) | bit5(Stream=32, ABSENT from this mini
    // fixture) -- decomposition finds Grass's own row and silently skips
    // the unresolved Stream bit (never invents an id for it), matching
    // moveCost's own "never invent a missing row's cost" contract.
    CHECK(terrFxIdsForMask(33, t) == std::vector<int>{1});
}

TEST_CASE("terrFxIdsForMask never uses a combo row's own Index, even on an exact match") {
    // A hex whose exact combined mask (33) happens to equal an authored
    // TRANSFX combo row's own raw value must NOT resolve via that row's
    // Index==0 -- FUN_004147a0's own `0 < iVar1` gate (terrfx.h's citation)
    // rejects it and falls through to per-bit decomposition instead (which
    // finds bit0/Grass in this fixture and yields {1}, NOT the combo row's
    // own Index==0 -- if the combo row's Index were ever used directly,
    // this would spuriously "resolve" to id 0, an invalid TERRFX.TXT id).
    const TransFxTable t =
        parseTransFx(reinterpret_cast<const uint8_t*>(kTransFxMini.data()), kTransFxMini.size(),
                     "TRANSFX.TXT");
    REQUIRE(t.find(33) != nullptr);
    CHECK(t.find(33)->index == 0);
    CHECK(terrFxIdsForMask(33, t) == std::vector<int>{1});
}
