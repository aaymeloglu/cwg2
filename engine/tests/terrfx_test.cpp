#include "tile_mask_fixture.h"
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <utility>
#include <filesystem>

#include "corpus_util.h"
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

// Wave 5 Task T's own real-corpus rows for the "Attack" column (col 8 by
// direct header count -- NOT col 9 "Flee"; the task brief that named col 9
// was off by one, corrected against the real header above during this
// task's own read) -- byte-for-byte copied from iso/CWG2DATA/SPREAD/
// TERRFX.TXT for class 1 (Infantry), both formations, ids 1 (Grass), 2
// (Swamp), 4 (Trees), 9 (City): Attack at formation 1 is 7/13/3/10
// respectively, matching this task's own oracle-cited values; Attack is 0
// at formation 0 across all four (a march-formation unit's Attack cost is
// read from the formation-1 row AFTER its own transient reform -- rules/
// combat_eligibility.h's computeAttackMpCostPreview citation -- never from this row directly).
static std::string kAttackCol =
    " ID\tName\tClass\tFormation\tDescription\tContig?\tMove\tForm\tAttack\tFlee\tDig In?\tRest\t"
    "Prepared\tNatural\tO-Move \tH-Move\tMorale\tO-Form\tH-Form\tO-digin\tH-digin\tO-Rest\tH-Rest\t"
    "O-Attack\tH-Attack\tO-Defend\tH-Defend\tName\tDescription\r\n"
    "1\tGrass\t1\t0\t\"Infantry, Column\"\t0\t3\t3\t0\t3\t0\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\t\"Infantry, Column\"\r\n"
    "1\tGrass\t1\t1\t\"Infantry, Line\"\t0\t4\t4\t7\t3\t1\t1\t2\t0\t2\t1\t0\t2\t0\t-5\t-5\t-7\t-7\t1\t2\t4\t7\tGrass\t\"Infantry, Line\"\r\n"
    "2\tSwamp\t1\t0\t\"Infantry, Column\"\t0\t5\t5\t0\t4\t0\t1\t0\t-3\t3\t4\t-3\t4\t2\t0\t0\t-6\t-6\t0\t0\t8\t15\tSwamp\t\"Infantry, Column\"\r\n"
    "2\tSwamp\t1\t1\t\"Infantry, Line\"\t0\t7\t6\t13\t4\t0\t1\t0\t-2\t4\t5\t-2\t3\t1\t0\t0\t-5\t-5\t1\t3\t4\t8\tSwamp\t\"Infantry, Line\"\r\n"
    "4\tTrees\t1\t0\t\"Infantry, Column\"\t0\t3\t1\t0\t2\t0\t1\t0\t2\t1\t1\t0\t1\t0\t0\t0\t0\t0\t0\t0\t0\t-2\tTrees\t\"Infantry, Column\"\r\n"
    "4\tTrees\t1\t1\t\"Infantry, Line\"\t0\t4\t1\t3\t2\t1\t1\t3\t2\t1\t1\t0\t1\t0\t0\t0\t0\t0\t0\t1\t0\t-2\tTrees\t\"Infantry, Line\"\r\n"
    "9\tCity\t1\t0\t\"Infantry, Column\"\t2\t3\t5\t0\t3\t0\t1\t0\t2\t1\t0\t0\t4\t1\t0\t0\t-10\t-10\t0\t0\t9\t16\tCity\t\"Infantry, Column\"\r\n"
    "9\tCity\t1\t1\t\"Infantry, Line\"\t0\t8\t6\t10\t3\t0\t1\t0\t4\t3\t1\t0\t3\t0\t0\t0\t-9\t-9\t1\t2\t5\t9\tCity\t\"Infantry, Line\"\r\n";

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

TEST_CASE("parseTerrFx reads Form/Dig In?/Rest -- Task 8.5's formation/dig-in/rest gates") {
    const TerrFxTable t =
        parseTerrFx(reinterpret_cast<const uint8_t*>(kMini.data()), kMini.size(), "TERRFX.TXT");
    REQUIRE(t.rows.size() == 3);
    // Grass, class 1, formation 0 (Infantry, Column): Form=3, Dig In?=0, Rest=1.
    CHECK(t.rows[0].form == 3);
    CHECK(t.rows[0].digIn == 0);
    CHECK(t.rows[0].rest == 1);
    // Grass, class 1, formation 1 (Infantry, Line): Form=4, Dig In?=1, Rest=1.
    CHECK(t.rows[1].form == 4);
    CHECK(t.rows[1].digIn == 1);
    CHECK(t.rows[1].rest == 1);
    // Road, class 1, formation 0: Form=3 (distinct from Move=1 on the same row).
    CHECK(t.rows[2].move == 1);
    CHECK(t.rows[2].form == 3);
}

TEST_CASE("parseTerrFx reads Prepared/Natural -- Task 9's casualty-formula cover source") {
    const TerrFxTable t =
        parseTerrFx(reinterpret_cast<const uint8_t*>(kMini.data()), kMini.size(), "TERRFX.TXT");
    REQUIRE(t.rows.size() == 3);
    // Grass, class 1, formation 0 (Infantry, Column): Prepared=0, Natural=-1.
    CHECK(t.rows[0].coverPrepared == 0);
    CHECK(t.rows[0].coverNatural == -1);
    // Grass, class 1, formation 1 (Infantry, Line): Prepared=2, Natural=0.
    CHECK(t.rows[1].coverPrepared == 2);
    CHECK(t.rows[1].coverNatural == 0);
}

TEST_CASE("parseTerrFx reads O-digin/H-digin/O-Rest/H-Rest -- Task 15's rest/dig-in "
          "stat-recovery source columns (struct +0x44/+0x48/+0x4c/+0x50)") {
    const TerrFxTable t =
        parseTerrFx(reinterpret_cast<const uint8_t*>(kMini.data()), kMini.size(), "TERRFX.TXT");
    REQUIRE(t.rows.size() == 3);
    // Grass, class 1, formation 0 (Infantry, Column): O-digin=0/H-digin=0
    // (this formation can't dig in -- Dig In?=0 above), O-Rest=-8/H-Rest=-8.
    CHECK(t.rows[0].digInRecover7 == 0);
    CHECK(t.rows[0].digInRecover8 == 0);
    CHECK(t.rows[0].restRecover7 == -8);
    CHECK(t.rows[0].restRecover8 == -8);
    // Grass, class 1, formation 1 (Infantry, Line): O-digin=-5/H-digin=-5,
    // O-Rest=-7/H-Rest=-7 -- all four distinct from the base Dig In?/Rest
    // legality gates (both 1) on the same row.
    CHECK(t.rows[1].digInRecover7 == -5);
    CHECK(t.rows[1].digInRecover8 == -5);
    CHECK(t.rows[1].restRecover7 == -7);
    CHECK(t.rows[1].restRecover8 == -7);
}

TEST_CASE("parseTerrFx reads O-Form/H-Form/O-Attack/H-Attack/O-Defend/H-Defend -- Stage 8 W3's "
          "per-attack decrement columns (struct +0x3c/+0x40/+0x54/+0x58/+0x5c/+0x60)") {
    const TerrFxTable t =
        parseTerrFx(reinterpret_cast<const uint8_t*>(kMini.data()), kMini.size(), "TERRFX.TXT");
    REQUIRE(t.rows.size() == 3);
    // Grass, class 1, formation 0 (Infantry, Column): O-Form=3/H-Form=1,
    // O-Attack=0/H-Attack=0, O-Defend=8/H-Defend=14.
    CHECK(t.rows[0].formFatigue7 == 3);
    CHECK(t.rows[0].formFatigue8 == 1);
    CHECK(t.rows[0].attackDamage7 == 0);
    CHECK(t.rows[0].attackDamage8 == 0);
    CHECK(t.rows[0].defendDamage7 == 8);
    CHECK(t.rows[0].defendDamage8 == 14);
    // Grass, class 1, formation 1 (Infantry, Line): all six distinct from
    // formation 0's row, and distinct from the dig-in/rest columns already
    // covered above on the SAME row.
    CHECK(t.rows[1].formFatigue7 == 2);
    CHECK(t.rows[1].formFatigue8 == 0);
    CHECK(t.rows[1].attackDamage7 == 1);
    CHECK(t.rows[1].attackDamage8 == 2);
    CHECK(t.rows[1].defendDamage7 == 4);
    CHECK(t.rows[1].defendDamage8 == 7);
}

TEST_CASE("parseTerrFx reads the Attack column [RE TERRFX.TXT \"Attack\", Wave 5 Task T]: real-corpus "
          "Grass/Swamp/Trees/City values at both formations, class 1 (Infantry)") {
    const TerrFxTable t =
        parseTerrFx(reinterpret_cast<const uint8_t*>(kAttackCol.data()), kAttackCol.size(), "TERRFX.TXT");
    REQUIRE(t.rows.size() == 8);
    // formation 0 (march/column): Attack is 0 across the board -- the raw
    // row's own value, never read directly for a march-formation attacker
    // (the Attack-MP rung reads the formation post-reform instead).
    CHECK(t.find(1, 1, 0)->attack == 0);   // Grass
    CHECK(t.find(2, 1, 0)->attack == 0);   // Swamp
    CHECK(t.find(4, 1, 0)->attack == 0);   // Trees
    CHECK(t.find(9, 1, 0)->attack == 0);   // City
    // formation 1 (line/deployed) -- the row every melee attack cost check
    // actually reads (after a march-formation attacker's own transient
    // reform, or directly for an already-deployed one).
    CHECK(t.find(1, 1, 1)->attack == 7);    // Grass
    CHECK(t.find(2, 1, 1)->attack == 13);   // Swamp
    CHECK(t.find(4, 1, 1)->attack == 3);    // Trees
    CHECK(t.find(9, 1, 1)->attack == 10);   // City
}

TEST_CASE("parseTerrFx reads the Morale column [RE TERRFX.TXT \"Morale\" / "
          "+0x38, Stage 7 Wave 8 Task H]: real-corpus Swamp values at both "
          "formations, class 1 (Infantry) -- same style/fixture as Wave 5 "
          "Task T's own Attack-column test above") {
    const TerrFxTable t =
        parseTerrFx(reinterpret_cast<const uint8_t*>(kAttackCol.data()), kAttackCol.size(), "TERRFX.TXT");
    REQUIRE(t.rows.size() == 8);
    // -3/-2 re-verified THIS task directly against the live shipped file
    // (`awk -F'\t' '$1==2 && $3==1' iso/CWG2DATA/SPREAD/TERRFX.TXT`, column
    // 17 by 1-based header count = "Morale") -- not just inherited from
    // kAttackCol's own pre-existing Attack-column citation.
    CHECK(t.find(2, 1, 0)->morale == -3);  // Swamp, formation 0 (column)
    CHECK(t.find(2, 1, 1)->morale == -2);  // Swamp, formation 1 (line)
    // Grass/Trees/City in kMini/kAttackCol are all 0 -- Swamp is the one
    // non-zero corpus anchor in these fixtures, so it's the only pair that
    // actually distinguishes "parsed the right column" from "left at the
    // int default".
}

// [RE TERRFX.TXT:1 header] Hand-written 3-row table exercising the
// "Contig?" column (header col 5, ID/Name/Class/Formation/Description/
// Contig?/Move/...) at three real corpus-shaped values: 0 (no
// road-following applies -- most rows), 2 (Cavalry mounted's own
// road/rail Contig cost, re/notes/orders.md "STATIC PIN (Stage 9,
// 2026-09-08)" step 4 citation), and 888 (the Abatis flat-+2 special
// case, same citation). Round-trips into TerrFxRow::contig -- Stage 10
// Task 1, previously unparsed.
static std::string kContigMini =
    " ID\tName\tClass\tFormation\tDescription\tContig?\tMove\tForm\tAttack\tFlee\tDig In?\tRest\t"
    "Prepared\tNatural\tO-Move \tH-Move\tMorale\tO-Form\tH-Form\tO-digin\tH-digin\tO-Rest\tH-Rest\t"
    "O-Attack\tH-Attack\tO-Defend\tH-Defend\tName\tDescription\r\n"
    "1\tGrass\t1\t0\tInfantry, Column\t0\t3\t3\t0\t3\t0\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tInfantry, Column\r\n"
    "6\tRoad\t5\t0\tCavalry, Column\t2\t3\t3\t0\t3\t0\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tRoad\tCavalry, Column\r\n"
    "24\tAbatis\t1\t0\tInfantry, Column\t888\t3\t3\t0\t3\t0\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tAbatis\tInfantry, Column\r\n";

TEST_CASE("[RE TERRFX.TXT:1 header] parseTerrFx reads TerrFxRow::contig from the \"Contig?\" "
          "column -- 0/2/888 round-trip") {
    const TerrFxTable t = parseTerrFx(reinterpret_cast<const uint8_t*>(kContigMini.data()),
                                      kContigMini.size(), "TERRFX.TXT");
    REQUIRE(t.rows.size() == 3);
    CHECK(t.rows[0].contig == 0);
    CHECK(t.rows[1].contig == 2);
    CHECK(t.rows[2].contig == 888);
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

// Real TRANSFX.TXT header + a subset of real rows (spec-review fix round --
// this table, not a name-matching heuristic, is the real bitmask->TERRFX-id
// join). Includes bit=2048 ("Unfinished Rail") -> index 11, the ROW THIS
// PORT HAD WRONG before round 1 (previously guessed id 24 "Un-Rail Gap"
// instead of the corpus-correct id 11 "Un-Rail"); the plain Grass/Stream
// combo (raw=33) whose own Index is 0 (most combo rows); and 577 "Grass/
// River/Major Road" -> Index 22 "Maj Rd Bridge" -- a REAL multi-bit combo
// with a NONZERO Index (round-2 correction: 52 of 309 combo rows are like
// this, not the "never a valid direct id" claim round 1 wrongly
// generalized from the 33 case alone).
static std::string kTransFxMini =
    "TerrFX ID\tIndex\tGraphic id\tLOS Block?\tName\t\tComment\r\n"
    "1\t1\t0\t0\tGrass\t\t\"(Base terrain, can accept overlays)\"\r\n"
    "256\t6\t2\t0\tRoad\t\t\"(overlay: can be placed on grass, swamp or beach)\"\r\n"
    "32768\t4\t1\t1\tTree\t\t\"If tree only, it is base terrain\"\r\n"
    "2048\t11\t19\t0\tUnfinished Rail\t\t\"(overlay: always placed on grass or beach)\"\r\n"
    "33\t0\t14\t0\tGrass/Stream\t\t\r\n"          // multi-bit combo, Index==0
    "577\t22\t5\t0\tGrass/River/Major Road\t\t\"(bridge)\"\r\n";  // REAL nonzero-index combo

TEST_CASE("parseTransFx reads the raw bitmask key and its TERRFX.TXT Index") {
    const TransFxTable t =
        parseTransFx(reinterpret_cast<const uint8_t*>(kTransFxMini.data()), kTransFxMini.size(),
                     "TRANSFX.TXT");
    REQUIRE(t.rows.size() == 6);
    CHECK(t.rows[0].rawValue == 1);
    CHECK(t.rows[0].index == 1);
    CHECK(t.rows[3].rawValue == 2048);
    CHECK(t.rows[3].index == 11);   // the corrected mapping, not the old guess (24)
    CHECK(t.rows[4].rawValue == 33);
    CHECK(t.rows[4].index == 0);    // most combo rows: not a valid direct id
    CHECK(t.rows[5].rawValue == 577);
    CHECK(t.rows[5].index == 22);   // a REAL multi-bit combo WITH a valid direct id (a bridge)
}

TEST_CASE("parseTransFx reads column 2 \"Graphic id\", the terrain thumbnail cell (00413550 row +8)") {
    const TransFxTable t =
        parseTransFx(reinterpret_cast<const uint8_t*>(kTransFxMini.data()), kTransFxMini.size(),
                     "TRANSFX.TXT");
    REQUIRE(t.rows.size() == 6);
    CHECK(t.rows[0].graphicId == 0);   // Grass
    CHECK(t.rows[1].graphicId == 2);   // Road
    CHECK(t.rows[2].graphicId == 1);   // Tree
    CHECK(t.rows[3].graphicId == 19);  // Unfinished Rail
    CHECK(t.rows[4].graphicId == 14);  // Grass/Stream
    CHECK(t.rows[5].graphicId == 5);   // Grass/River/Major Road (a bridge)
}

TEST_CASE("corpus: TRANSFX.TXT's Graphic ids span the thumbnail sheet's 22 cells", "[corpus]") {
    const std::filesystem::path spread = cwg2::test::corpusDataRoot() / "CWG2DATA" / "SPREAD";
    if (!std::filesystem::exists(spread)) SKIP("game data not present at " + spread.string());
    const TransFxTable t = loadTransFx(spread / "TRANSFX.TXT");
    REQUIRE(t.rows.size() == 309u);
    int lo = 99, hi = -1;
    for (const TransFxRow& r : t.rows) {
        lo = std::min(lo, r.graphicId);
        hi = std::max(hi, r.graphicId);
    }
    CHECK(lo == 0);
    CHECK(hi == 21);
    // re/notes/unit-panel-strip.md "Oracle shots with a thumbnail": the words the oracle shots carry.
    const std::pair<uint32_t, int> words[] = {
        {33025, 3},  // Grass/Road/Tree, the forest road
        {257, 2},    // Grass/Road
        {289, 18},   // Grass/Stream/Road, a ford
        {32769, 1},  // Grass/Tree
        {513, 13},   // Grass/Major Road
    };
    for (const auto& [word, cell] : words) {
        CAPTURE(word);
        const TransFxRow* row = t.find(word);
        REQUIRE(row != nullptr);
        CHECK(row->graphicId == cell);
    }
}

TEST_CASE("TransFxTable::find resolves a raw value, misses cleanly") {
    const TransFxTable t =
        parseTransFx(reinterpret_cast<const uint8_t*>(kTransFxMini.data()), kTransFxMini.size(),
                     "TRANSFX.TXT");
    REQUIRE(t.find(256) != nullptr);
    CHECK(t.find(256)->index == 6);
    CHECK(t.find(999999) == nullptr);
}

TEST_CASE("terrFxIdsForMask: tier 2, decomposes a multi-bit mask when the full mask misses "
         "(or hits a combo row whose own Index is 0)") {
    const TransFxTable t =
        parseTransFx(reinterpret_cast<const uint8_t*>(kTransFxMini.data()), kTransFxMini.size(),
                     "TRANSFX.TXT");
    // bit0 (Grass=1) | bit8 (Road=256) | bit15 (Tree=32768) -- the exact
    // multi-bit combination battlefield.md's oracle-verified BULL1 hex
    // (unit 1003's own hex, mask 0x8101) carries. 0x8101 itself has no row
    // in this fixture, so tier 1 (the full-mask direct lookup) misses and
    // this falls through to per-bit decomposition.
    const auto ids = terrFxIdsForMask(0x8101, t);  // 1 | 256 | 32768
    CHECK(ids == std::vector<int>{1, 6, 4});        // Grass, Road, Tree -- ascending bit order

    CHECK(terrFxIdsForMask(1, t) == std::vector<int>{1});          // Grass alone (tier 1: direct hit)
    CHECK(terrFxIdsForMask(2048, t) == std::vector<int>{11});      // the fixed Un-Rail case
    CHECK(terrFxIdsForMask(0, t).empty());                          // no bits set
    // 33 = bit0(Grass=1, present) | bit5(Stream=32, ABSENT from this mini
    // fixture). Tier 1 finds row 33 itself but its Index is 0 (not a valid
    // direct id), so this falls through to tier 2: decomposition finds
    // Grass's own row and silently skips the unresolved Stream bit (never
    // invents an id for it), matching moveCost's own "never invent a
    // missing row's cost" contract.
    CHECK(terrFxIdsForMask(33, t) == std::vector<int>{1});
}

TEST_CASE("terrFxIdsForMask: tier 1, resolves a REAL multi-bit combo (a bridge) directly, "
         "without decomposing or summing") {
    // Round-2 correction: 52 of TRANSFX.TXT's 309 rows are multi-bit combos
    // with a NONZERO Index -- real bridge/ford terrain the original
    // resolves via ONE direct lookup, matching FUN_004147a0's own first
    // move (try the full mask before ever decomposing). raw=577 "Grass/
    // River/Major Road" -> Index 22 "Maj Rd Bridge" is a real TRANSFX.TXT
    // row (this fixture's own citation). A caller that instead decomposed
    // 577 into its 3 bits (1|64|512 -- Grass/River/MajorRoad) would sum
    // River's own Move=-50 into the total and wrongly block the bridge.
    const TransFxTable t =
        parseTransFx(reinterpret_cast<const uint8_t*>(kTransFxMini.data()), kTransFxMini.size(),
                     "TRANSFX.TXT");
    REQUIRE(t.find(577) != nullptr);
    CHECK(t.find(577)->index == 22);
    CHECK(terrFxIdsForMask(577, t) == std::vector<int>{22});  // ONE id, not a 3-bit decomposition
}
