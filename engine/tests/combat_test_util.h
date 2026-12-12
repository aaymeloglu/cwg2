#pragma once

// Shared synthetic-fixture builders for the combat tests -- a uniform grass map
// with a hand-authored TERRFX (Prepared=6, Natural=2) and small UNITTYPE/WEAPON
// tables: the superset rows (infantry, HQ, cavalry, artillery; melee, medium and
// artillery weapons), inert for any test that never joins against them. Lives in
// cwg2::rules_test beside rules_test_util.h's makeSet/makeUnit; combat tests pull
// it in with `using namespace cwg2::rules_test;`.

#include "tile_mask_fixture.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

#include "gamedata/game_set.h"  // ScenarioMap
#include "gamedata/map.h"        // MapHex
#include "gamedata/roster.h"     // LeaderRecord
#include "gamedata/spread.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "rules/battle_state.h"  // BattleUnit
#include "rules/combat.h"        // roundHalfAway, terrainEffectSum
#include "rules/rng.h"

namespace cwg2::rules_test {

// The one scripted, recording Rng (Stage 14 T6 quality fold of four per-file copies):
// returns `values` in order, ignoring (lo, hi) like FixedRng; past the end it repeats
// the last value (an empty script returns lo). Every call's (lo, hi) is recorded in
// `calls`, so a test pins the draw count/order with `calls.size()` or an exact list.
class ScriptedRng final : public Rng {
public:
    explicit ScriptedRng(std::vector<int> values) : values_(std::move(values)) {}
    int roll(int lo, int hi) override {
        calls.emplace_back(lo, hi);
        if (values_.empty()) return lo;
        const size_t idx = next_ < values_.size() ? next_++ : values_.size() - 1;
        return values_[idx];
    }
    std::vector<std::pair<int, int>> calls;

private:
    std::vector<int> values_;
    size_t next_ = 0;
};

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

// makeUnitTypes()'s shape plus UNITTYPE "Form Change" (+0x4c), the column the
// ranged ladder's limber rung and unitCanChangeFormation read. idx 0 = 9001
// infantry (class 1), 1 = 9007 artillery (class 7, Form Change 1), 2 = 9009 heavy
// artillery (class 9, Form Change 0 and Stack 0, corpus-verified: no limber
// toggle), 3 = 9005 cavalry (class 5), 4 = 9002 infantry (class 1).
inline SpreadTable formChangeUnitTypes() {
    SpreadTable t;
    t.header = {"ID", "MP", "class", "Stack", "Form Change"};
    t.rows = {{"9001", "5", "1", "1", "1"}, {"9007", "5", "7", "2", "1"}, {"9009", "5", "9", "0", "0"},
              {"9005", "5", "5", "1", "1"}, {"9002", "5", "1", "1", "1"}};
    return t;
}

// An attacker stat that clears 004651c0 (> 24) and, as stat9, 00464e50
// (90 * 4 * 0.2 * 0.02 = 1.44 before the leader and terrain terms). Fixtures raise
// only the ATTACKER's stats, and only the ones the refusing rung reads.
inline constexpr int kGateReadyStat = 90;

// 00464e50 (worthiness; ranged rung 6, melee rung 5): the attack number is stat9-driven,
// so stat9 >= kGateReadyStat clears the 1.1 / 1.2 threshold on a flat fixture. For a
// fixture attacker that is not about worthiness; never lowers an explicit stat.
inline void passWorthiness(BattleUnit& attacker) { attacker.stat9 = std::max(attacker.stat9, kGateReadyStat); }
// 004651c0 (melee rung 4, Beginner): stat7, stat8 and stat9 must each exceed 24. Raises
// stat7 and stat8 to 25, the smallest passing value (pair with passWorthiness for stat9):
// both also feed organizationStrength and firepower, so the fixture moves as little as
// the rung allows. Use it only where rung 4 refuses the fixture.
inline constexpr int kDifficultyGateStat = 25;
inline void passDifficultyGate(BattleUnit& attacker) {
    attacker.stat7 = std::max(attacker.stat7, kDifficultyGateStat);
    attacker.stat8 = std::max(attacker.stat8, kDifficultyGateStat);
}
// Both melee-ladder stat gates (rungs 4 and 5) for a fixture attacker that is about neither.
inline void passMeleeLadder(BattleUnit& attacker) {
    passWorthiness(attacker);
    passDifficultyGate(attacker);
}
// #103: every selection, the AI driver's included, stores 00467860's refresh into stat9
// (BattleScreenInput::noteSelection), so an attacker the driver selects keeps no hand-set stat9.
// stat7, stat8, stat10 and stat11 at 99, with no leader, full men, no history and Morale-0
// terrain and weapon, refresh to round(0.25*99 + 0.25*99 + 0.15*99 + 0.20*99 + 0.15*1) = 84,
// which clears 004651c0 and, on a flat map, 00464e50 ((4*84 + 1) * 0.004 = 1.348 > 1.2).
inline constexpr int kRefreshReadyInput = 99;
inline constexpr int kRefreshReadyStat9 = 84;
inline void refreshesGateReady(BattleUnit& attacker) {
    attacker.stat7 = attacker.stat8 = attacker.stat10 = attacker.stat11 = kRefreshReadyInput;
}

// The scale-down flag the port derived inside firePowerCore before the Stage 16 FirePowerContext split (the
// twelve-site census in combat.cpp): set iff the OVERALL attacker's weapon Range is 0 (for a HandtoHand shot
// the victim, else the shooter) and the shot is H or a rear-attack forward shot. Tests that predate the split
// pass it so their contexts mean what they meant.
inline bool legacyScaleDownFlag(const BattleState& state, const SpreadTable& weapons, int shooterIdx, int victimIdx,
                                bool handToHand, bool rearShot) {
    const int overallRange = weaponIntCol(state.units[size_t(handToHand ? victimIdx : shooterIdx)], weapons, "Range", 0);
    return overallRange == 0 && (handToHand || rearShot);
}

// Formation 1 (line): not a surprise target (00463840 4639b1). A fixture about an ordinary
// melee uses it on its defender, so T4's surprise case does not change what the test is about.
inline void standInLine(BattleUnit& u) { u.formation = 1; }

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

// makeWeapons() with 501's Power and HandtoHand 0: every melee exchange then costs the casualty
// floor of one man a side, so neither side breaks on casualties.
inline SpreadTable weaponsWithZeroMeleePower() {
    SpreadTable t = makeWeapons();
    for (const char* col : {"Power", "HandtoHand"}) t.rows[0][size_t(findColumn(t, col))] = "0";
    return t;
}

// makeWeapons() plus the CanSee/Can't See columns and an indirect 506 row
// (Range `range`, Indirect? 2, CanSee 100, Can't See 60) at idx 3 -- the
// Stage 14 howitzer shape.
inline SpreadTable weaponsWithIndirect(int range = 5) {
    SpreadTable t = makeWeapons();
    t.header.push_back("CanSee");
    t.header.push_back("Can't See");
    for (auto& r : t.rows) { r.push_back("0"); r.push_back("0"); }
    t.rows.push_back({"506", std::to_string(range), "200", "200", "2", "8", "1", "30", "24", "18", "12", "6", "3",
                      "100", "60"});
    return t;  // idx 3
}

// The original's playable area (originalHexOnMap, 00475620) is col <= W-2, row <= H-2,
// and row >= 1 on odd columns; retreat and flank tests need their destination hexes
// inside it, so size the map one larger than the farthest hex used.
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
            hex.u2 = 1;  // Lane D: the terrain word the rules decompose (Grass, = tile 1's mask)
            hex.list3 = {99999, 99999, 99999, 99999};
            map.hexes[size_t(c) * size_t(rows) + size_t(r)] = hex;
        }
    }
    return map;
}

// Mutable hex by id: col*ysize+row -- rules::hexAt's own positional indexing
// (movement.cpp), not a search by MapHex::hexId (some fixtures, e.g.
// makeBareMap, never set that field).
inline MapHex& hexRef(ScenarioMap& map, int hexId) {
    return map.hexes[size_t(hexId / 100) * size_t(map.info.ysize) + size_t(hexId % 100)];
}

// Lane D: the rules read MapHex::u2, so a fixture that picks a hex's tile also
// derives the matching terrain word from ITS OWN TILEINFO (base tile | list3
// overlays via effectiveTerrFxMask; 0 = no row -> unresolvable terrain). Tests
// that deliberately set u2 != the tile mask (terrain_u2_test, LOS trees) write
// u2 explicitly instead.
inline void setHexTerrain(MapHex& hex, int tileId, const TileInfoTable& tileInfo) {
    hex.tileId = tileId;
    hex.u2 = int(effectiveTerrFxMask(hex, tileInfo).value_or(0));
}

inline TileInfoTable makeUniformTileInfo() {
    static std::string kTsv =
        "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
        "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
        "1\t1\tGrass\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";
    return parseTileInfo(reinterpret_cast<const uint8_t*>(kTsv.data()), kTsv.size(), "TILEINFO.TXT");
}

// #61 (the Abatis strip). TILEINFO: Grass (1), a Grass-detail overlay (600, TerrFx 1) and the shipped
// Abatis overlay (1096, TerrFx 0x80000).
inline constexpr int kAbatisTileId = 1096;
inline constexpr int kGrassOverlayTileId = 600;
inline constexpr int kGrassAbatisU2 = 0x80001;  // 524289, HARDEE1 hex 6959's word
inline TileInfoTable abatisTileInfo() {
    static const std::string kTsv =
        "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
        "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
        "1\t1\tGrass\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n"
        "600\t1\tGrass detail\t1\t0\t0\t9999999\t99\t1\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n"
        "1096\t524288\tAbatis\t15\t1\t0\t9999999\t1\t1\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";
    return parseTileInfo(reinterpret_cast<const uint8_t*>(kTsv.data()), kTsv.size(), "TILEINFO.TXT");
}
// Hex `hexId` as Grass with both overlays, the Abatis in slot 1.
inline void placeAbatis(ScenarioMap& map, int hexId) {
    MapHex& hex = hexRef(map, hexId);
    hex.u2 = kGrassAbatisU2;
    hex.list3 = {kGrassOverlayTileId, kAbatisTileId, 99999, 99999};
}

inline const std::string kTerrFxHeader =
    " ID\tName\tClass\tFormation\tDescription\tContig?\tMove\tForm\tAttack\tFlee\tDig In?\tRest\t"
    "Prepared\tNatural\tO-Move \tH-Move\tMorale\tO-Form\tH-Form\tO-digin\tH-digin\tO-Rest\tH-Rest\t"
    "O-Attack\tH-Attack\tO-Defend\tH-Defend\tName\tDescription\r\n";
inline const std::string kTransFxHeader = "TerrFX ID\tIndex\tGraphic id\tLOS Block?\tName\t\tComment\r\n";
// The shipped TRANSFX "Tree" row (32768 -> Index 4, LOS Block? 1): an LOS fixture marks a blocking
// hex with u2 = 32768 (P-9/X-1). The Grass TILEINFO such fixtures need is makeUniformTileInfo().
inline const std::string kTransFxTreeRow = "32768\t4\t1\t1\tTree\t\t\r\n";
inline TransFxTable treeTransFx() {
    const std::string tsv = kTransFxHeader + "1\t1\t0\t0\tGrass\t\t\r\n" + kTransFxTreeRow;
    return parseTransFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TRANSFX.TXT");
}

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

// TRANSFX for placeAbatis hexes: Grass, and the Grass + Abatis word resolving to TERRFX id
// `abatisTerrFxId` (1, the Grass row, by default: an attack on the hex then runs as on Grass).
inline TransFxTable abatisTransFx(int abatisTerrFxId = 1) {
    const std::string tsv = kTransFxHeader + "1\t1\t0\t0\tGrass\t\t\r\n" + std::to_string(kGrassAbatisU2) + "\t" +
                            std::to_string(abatisTerrFxId) + "\t0\t0\tGrass+Abatis\t\t\r\n";
    return parseTransFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TRANSFX.TXT");
}

// {id, class, formation, Move, Flee}; Attack 1 (read only by resolveAttack's MP
// cost), Rest 1, every other numeric column 0.
inline TerrFxTable fleeTerrain(const std::vector<std::array<int, 5>>& rows) {
    std::string tsv = kTerrFxHeader;
    for (const auto& r : rows) {
        std::vector<std::string> cells(29, "0");
        cells[0] = std::to_string(r[0]);
        cells[1] = "T";
        cells[2] = std::to_string(r[1]);
        cells[3] = std::to_string(r[2]);
        cells[4] = "T";
        cells[6] = std::to_string(r[3]);  // Move
        cells[9] = std::to_string(r[4]);  // Flee
        cells[8] = "1";                   // Attack (only resolveAttack's MP cost reads it)
        cells[11] = "1";                  // Rest
        cells[27] = "T";
        cells[28] = "T";
        for (size_t i = 0; i < cells.size(); ++i) tsv += (i ? "\t" : "") + cells[i];
        tsv += "\r\n";
    }
    return parseTerrFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TERRFX.TXT");
}

// A leader whose own `u7` (the `+0x6c` severity-bias slot the FUN_00466640
// rest/dig-in cap reads, Stage 9 Task 10) sits at its max value. Wired into a
// fixture so that cap -- `clamp(round(leaderU7 * strengthFactor * 1.4), 1,
// 99)`, `strengthFactor` >= ~1 for any unit at or below its starting strength
// -- resolves to 99 and never binds against a baseline stat7/8 a test wants
// to observe in isolation (the cap's own dedicated tests build a LOW-u7
// leader on purpose instead). id 9000 stays clear of every unit id (1000s/
// 2000s) this header's own callers use.
inline LeaderRecord makeCapNeverBindsLeader() {
    LeaderRecord l;
    l.id = 9000;
    l.u7 = 99;
    return l;
}

// The state CR 1 setup leaves (#99: 00495ea0 49618a / 49620f): `st` with the stat9 of each of `slots`
// refreshed and stored, in the order given (the original's is every defender slot, then the attacker).
// For a test's "before" mirror of resolveAttack, or to read a fixture unit's setup stat9.
inline BattleState stateAtSetup(BattleState st, const RuleTables& tables, std::initializer_list<int> slots) {
    for (int idx : slots) refreshUnitMorale(st, idx, tables);
    return st;
}

// Independently re-derives `refreshUnitMorale`'s own expected result
// (combat.md's own term table) WITHOUT calling `refreshUnitMorale` back --
// keeps these tests genuine formula checks, not tautologies. Extracted
// (Stage 8 W2 quality review, ledger item 3 -- the identical weightedAvg/
// attritionTerm/clamp(1,99) core had grown to FOUR copies: orders_test.cpp's
// applyRest test, and three combat_morale_test.cpp tests, two of them new
// this wave each adding one extra term) from the shape those sites already
// shared. `leaderBlend` defaults to `1.0` (combat.h's own "no leader
// resolves -> clamps to 1" citation, `leaderInfluenceValue`'s own no-leader
// return of `0.0` clamped up by the caller); `weaponTerm` defaults to `0`
// (WEAPON.TXT's own "Morale effect" column, RAW/UNSCALED, Stage 8 W2-E --
// `0` when a test's own weapon table carries no such column, matching
// `weaponIntCol`'s own fallback). `historyStat` (Stage 9 Task 9, CR 0x18
// now live) defaults to `0.0` -- every pre-existing caller leaves a fresh
// unit's `BattleUnit::historyStat` at ITS OWN default (0), so the default
// here reproduces prior behavior exactly; a caller with a nonzero
// `unit.historyStat` passes it explicitly, matching this helper's own
// `unit.stat7`-style "read the real field" pattern for every other term.
inline int expectedRefreshedMorale(const BattleUnit& unit, const SpreadTable& unitTypes, const ScenarioMap& map,
                                   const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                   const TransFxTable& transFx, double leaderBlend = 1.0, int weaponTerm = 0,
                                   double historyStat = 0.0) {
    const int weightedAvg = roundHalfAway(0.20 * unit.stat11 + 0.15 * unit.stat10 + 0.25 * unit.stat8 +
                                          0.15 * leaderBlend + 0.25 * unit.stat7);
    const double ratio = unit.origMen > 0 ? double(unit.men) / double(unit.origMen) : 1.0;
    const int attritionTerm = roundHalfAway((1.0 - ratio) * 25.0);
    const TerrainEffectSum terrainSum =
        terrainEffectSum(unit, unitTypes, map, tileInfo, terrFx, transFx, unit.hexId, &TerrFxRow::morale);
    const int terrainMorale = terrainSum.resolved ? terrainSum.total : 0;
    const int historyTerm = roundHalfAway(historyStat * 0.2);
    return std::clamp(weightedAvg - attritionTerm + terrainMorale + historyTerm + weaponTerm, 1, 99);
}

}  // namespace cwg2::rules_test
