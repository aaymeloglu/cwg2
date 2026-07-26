#pragma once

// Shared synthetic-fixture builders for the combat tests -- a uniform grass map
// with a hand-authored TERRFX (Prepared=6, Natural=2) and small UNITTYPE/WEAPON
// tables. Promoted here (Stage 6 harness quality review) once combat_harness_
// test.cpp became a second consumer of what combat_test.cpp:46-94 had authored:
// the four terrain builders + two header constants were BYTE-IDENTICAL across
// the two files, and the unit-type/weapon tables differed only by the harness's
// extra cavalry/artillery rows. This header carries the SUPERSET tables (infantry
// + HQ + cavalry + artillery, melee/medium/artillery weapons); the extra rows are
// inert for any test that never joins against them. Same "promote shared test
// scaffolding once it has a second consumer" precedent as rules_test_util.h
// (created by Task 8's quality review for the same reason). Lives in
// cwg2::rules_test alongside makeSet/makeUnit; combat tests pull it in with
// `using namespace cwg2::rules_test;`.

#include <cstdint>
#include <string>

#include "gamedata/game_set.h"  // ScenarioMap
#include "gamedata/map.h"        // MapHex
#include "gamedata/spread.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"

namespace cwg2::rules_test {

// UNITTYPE.TXT "class" legend (combat.md corpus-verified): 1=Infantry, 4=HQ,
// 5=Cavalry, 7=Artillery, 3=Specialist. "Stack" (Stage 7 Task 9 Wave 2, item B
// citation): corpus-verified 2 for Artillery/Horse Artillery/Heavy Mortar, 1
// for everything else -- 9007 (class 7, Artillery) carries Stack=2 to match;
// every other row keeps the corpus's own default (1). Superset table -- a
// test references only the ids it authors a unit for; the rest are never
// joined.
inline SpreadTable makeUnitTypes() {
    SpreadTable t;
    t.header = {"ID", "MP", "class", "Stack"};
    t.rows = {{"9001", "5", "1", "1"}, {"9002", "5", "1", "1"}, {"9003", "5", "4", "1"},
              {"9005", "5", "5", "1"}, {"9007", "5", "7", "2"}, {"9008", "5", "3", "1"}};
    return t;
}

// Weapon 501 melee (Range 0), 502 medium (Range 1), 505 artillery (Range 5).
// "Power" is this port's own reading of the raw g_WeaponTable +0x5c column
// (combat.cpp's own citation -- not independently confirmed). "HandtoHand"
// (+0x60, immediately after "Power" in WEAPON.TXT's own header order) is the
// return-fire round's own weapon-power term source (Stage 7 Task 9 Wave 2,
// Item A citation) -- set equal to "Power" here so pre-existing return-fire
// tests keep their prior magnitudes; combat_test.cpp's own Item-A test uses a
// deliberately DIFFERENT value to prove the column split.
//
// 505's own "0".."5" columns (Wave 6 Task B [RE FUN_00466350]): the real
// WEAPON.TXT per-distance accuracy row a Range>1 attacker's FORWARD term3
// now indexes by hex distance (combat.cpp's own `rangedWeaponPowerTerm`
// citation) -- only defined out to Range (5), matching every real corpus
// row's own "no data past Range" shape. Deliberately a DIFFERENT magnitude
// than the retired flat Power(200)*0.01==2.0 reading (a simple decreasing
// curve, RAW/unscaled per the pin) so a test exercising this column proves
// the real per-distance lookup ran, not a coincidence that happens to match
// the old simplification -- combat_test.cpp's own "Wave 5 Task R" test is
// the one this specific shape was chosen for (distance 1 -> 24).
inline SpreadTable makeWeapons() {
    SpreadTable t;
    t.header = {"ID",  "Range", "Power", "HandtoHand", "Indirect?", "Full Supply", "Supply Cost",
               "0",   "1",     "2",     "3",          "4",         "5"};
    t.rows = {
        {"501", "0", "50", "50", "0", "8", "1", "", "", "", "", "", ""},
        {"502", "1", "50", "50", "0", "8", "1", "", "", "", "", "", ""},
        {"505", "5", "200", "200", "0", "8", "1", "30", "24", "18", "12", "6", "3"},
    };
    return t;
}

inline ScenarioMap makeUniformMap(int cols, int rows) {
    ScenarioMap map;
    map.info.xsize = cols;
    map.info.ysize = rows;
    map.hexes.assign(size_t(cols) * size_t(rows), MapHex{});
    for (int c = 0; c < cols; ++c) {
        for (int r = 0; r < rows; ++r) {
            MapHex hex;
            hex.hexId = c * 100 + r;
            hex.tileId = 1;
            hex.list3 = {99999, 99999, 99999, 99999};
            map.hexes[size_t(c) * size_t(rows) + size_t(r)] = hex;
        }
    }
    return map;
}

inline TileInfoTable makeUniformTileInfo() {
    static std::string kTsv =
        "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
        "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
        "1\t1\tGrass\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";
    return parseTileInfo(reinterpret_cast<const uint8_t*>(kTsv.data()), kTsv.size(), "TILEINFO.TXT");
}

inline const std::string kTerrFxHeader =
    " ID\tName\tClass\tFormation\tDescription\tContig?\tMove\tForm\tAttack\tFlee\tDig In?\tRest\t"
    "Prepared\tNatural\tO-Move \tH-Move\tMorale\tO-Form\tH-Form\tO-digin\tH-digin\tO-Rest\tH-Rest\t"
    "O-Attack\tH-Attack\tO-Defend\tH-Defend\tName\tDescription\r\n";
inline const std::string kTransFxHeader = "TerrFX ID\tIndex\tGraphic id\tLOS Block?\tName\t\tComment\r\n";

// Grass, class 1, both formations: Move=1 (cheap so units can be positioned
// adjacently within a small MP budget), Prepared=6, Natural=2 (distinct,
// nonzero cover values so the cover math is testable). DELIBERATELY class-1
// ONLY -- several existing tests key a non-infantry unit's cover/fire-power
// math on `terrainEffectSum` staying UNRESOLVED (falling back to 0) for
// classes this table doesn't cover (W1-A fix round: an earlier attempt to
// extend this table to classes 3/4/5/7 broke those tests' own hand-computed
// magnitudes -- reverted). A test that needs a class other than 1 to
// actually RESOLVE terrain (e.g. so `moveCost`/`findRetreatHex` sees a
// passable hex instead of "blocked") should build its OWN local TerrFxTable
// rather than widen this shared one.
inline TerrFxTable makeUniformTerrFx() {
    const std::string row0 =
        "1\tGrass\t1\t0\tGrass\t0\t1\t3\t0\t3\t0\t1\t6\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tGrass\r\n";
    const std::string row1 =
        "1\tGrass\t1\t1\tGrass\t0\t1\t3\t0\t3\t0\t1\t6\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\tGrass\tGrass\r\n";
    const std::string tsv = kTerrFxHeader + row0 + row1;
    return parseTerrFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TERRFX.TXT");
}

inline TransFxTable makeUniformTransFx() {
    const std::string tsv =
        kTransFxHeader + "1\t1\t0\t0\tGrass\t\t\"(Base terrain, can accept overlays)\"\r\n";
    return parseTransFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TRANSFX.TXT");
}

}  // namespace cwg2::rules_test
