#include <catch2/catch_test_macros.hpp>

#include <array>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

#include "combat_test_util.h"
#include "corpus_util.h"
#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/spread.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "rules/battle_state.h"
#include "rules/combat.h"
#include "rules/movement.h"
#include "rules/rng.h"
#include "rules_test_util.h"

using namespace cwg2;
using namespace cwg2::rules_test;

namespace {
// {id, class, formation, Move, Flee}; Attack 1 (read only by resolveAttack's MP
// cost), Rest 1, every other numeric column 0.
TerrFxTable fleeTerrain(const std::vector<std::array<int, 5>>& rows) {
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

SpreadTable typesWithNaval() {
    SpreadTable t = makeUnitTypes();           // idx 2 = 9003 class 4 (HQ)
    t.rows.push_back({"9011", "5", "11", "0"}); // idx 6 = naval class 11
    t.rows.push_back({"9012", "5", "12", "0"}); // idx 7 = naval class 12 (no early admit)
    return t;
}

BattleUnit unitOf(int typeIdx, int formation, int hexId, int side) {
    BattleUnit u;
    u.rosterIndex = side;
    u.side = side;
    u.hexId = hexId;
    u.unitTypeIdx = typeIdx;
    u.formation = formation;
    u.men = u.origMen = 100;
    u.supply = 6;
    return u;
}
}  // namespace

TEST_CASE("Deployed HQ on Move0/Flee3 Grass retreats instead of being trapped", "[stage14][retreat]") {
    const SpreadTable types = makeUnitTypes();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tiles = makeUniformTileInfo();
    const TransFxTable trans = makeUniformTransFx();
    const TerrFxTable terrain = fleeTerrain({{1, 4, 0, 3, 3}, {1, 4, 1, 0, 3}, {1, 1, 0, 3, 3}, {1, 1, 1, 3, 3}});
    for (int formation : {0, 1}) {
        INFO("HQ formation=" << formation);
        BattleState state;
        state.addUnit(unitOf(/*HQ*/ 2, formation, 202, 1));
        state.addUnit(unitOf(/*infantry*/ 0, 1, 302, 0));
        CHECK(findRetreatHex(state, 0, 302, types, map, tiles, terrain, trans) == std::optional<int>{203});
    }
}

TEST_CASE("Flee admission ignores Move in both directions", "[stage14][retreat]") {
    const SpreadTable types = makeUnitTypes();
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tiles = makeUniformTileInfo();
    const TransFxTable trans = makeUniformTransFx();
    const BattleUnit hq = unitOf(2, 1, 202, 1);
    CHECK(retreatAdmits(hq, types, map, tiles, fleeTerrain({{1, 4, 1, 0, 3}}), trans, 203));
    CHECK_FALSE(retreatAdmits(hq, types, map, tiles, fleeTerrain({{1, 4, 1, 5, 0}}), trans, 203));
}

TEST_CASE("Flee thresholds 0/1/19/20 with and without TMD column 1", "[stage14][retreat]") {
    const SpreadTable types = makeUnitTypes();
    const TileInfoTable tiles = makeUniformTileInfo();
    const TransFxTable trans = makeUniformTransFx();
    const BattleUnit hq = unitOf(2, 1, 202, 1);
    for (const auto& [flee, tmd, admit] : std::vector<std::tuple<int, int, bool>>{
             {0, 0, false}, {1, 0, true}, {19, 0, true}, {20, 0, false},
             {0, 1, true}, {19, 1, false}, {20, -1, true}, {1, -1, false}}) {
        INFO("Flee=" << flee << " TMD col1=" << tmd);
        ScenarioMap map = makeUniformMap(5, 5);
        map.terrainMods = {TerrainMod{{0, tmd, 0, 0, 0}}};
        hexRef(map, 203).terrModIdx = 0;
        CHECK(retreatAdmits(hq, types, map, tiles, fleeTerrain({{1, 4, 1, 0, flee}}), trans, 203) == admit);
    }
}

TEST_CASE("00415680 coast-code and terrain-mod guards, land and naval", "[stage14][retreat]") {
    const SpreadTable types = typesWithNaval();
    const TileInfoTable tiles = makeUniformTileInfo();
    const TransFxTable trans = makeUniformTransFx();
    const TerrFxTable terrain = fleeTerrain({{1, 4, 1, 0, 3}, {1, 11, 0, 0, 3}, {1, 12, 0, 0, 3}});
    const BattleUnit land = unitOf(2, 1, 202, 1);
    const BattleUnit naval = unitOf(6, 0, 202, 1);
    const BattleUnit naval12 = unitOf(7, 0, 202, 1);
    for (const auto& [code, admit] : std::vector<std::pair<int, bool>>{
             {0, true}, {1111111, false}, {101011, true}, {111100, false},
             {11110, false}, {1101010, false}, {1000000, true}}) {
        INFO("land u12=" << code);
        ScenarioMap map = makeUniformMap(5, 5);
        hexRef(map, 203).u12 = code;
        CHECK(retreatAdmits(land, types, map, tiles, terrain, trans, 203) == admit);
    }
    {
        ScenarioMap map = makeUniformMap(5, 5);
        hexRef(map, 203).u12 = 1111111;
        map.terrainMods = {TerrainMod{{0, 2, 0, 0, 0}}};
        hexRef(map, 203).terrModIdx = 0;  // Flee 3+2 = 5, land mod overrides water
        CHECK(retreatAdmits(land, types, map, tiles, terrain, trans, 203));
        // P-1, raw 415712..41573d: only class 0xb early-admits on hex+0x78 == 0x10f447,
        // so class 12 reaches the naval ladder, where the TMD mod refuses (415843..).
        CHECK_FALSE(retreatAdmits(naval12, types, map, tiles, terrain, trans, 203));
        // P-1, raw 415712..41573d: class 0xb on hex+0x78 == 0x10f447 returns 1 BEFORE
        // the mod read (41581c+), so the mod never refuses it (plan literal corrected).
        CHECK(retreatAdmits(naval, types, map, tiles, terrain, trans, 203));
    }
    // Naval ladder (class 12: no 415712 early admit), no mod, P-1 / orders.md
    // Stage 14 T1 step 7 (415843..4158c6): 1111111 = centre 1, water 6 >= 3 -> admit;
    // 1000000 = centre 1, water 0 -> every admit rung fails -> refuse.
    for (const auto& [code, admit] : std::vector<std::pair<int, bool>>{{1111111, true}, {1000000, false}}) {
        INFO("naval class 12 u12=" << code);
        ScenarioMap map = makeUniformMap(5, 5);
        hexRef(map, 203).u12 = code;
        CHECK(retreatAdmits(naval12, types, map, tiles, terrain, trans, 203) == admit);
    }
    for (const auto& [code, admit] : std::vector<std::pair<int, bool>>{{1111111, true}, {0, false}}) {
        INFO("naval u12=" << code);
        ScenarioMap map = makeUniformMap(5, 5);
        hexRef(map, 203).u12 = code;
        CHECK(retreatAdmits(naval, types, map, tiles, terrain, trans, 203) == admit);
    }
}

TEST_CASE("A genuinely surrounded unit is still destroyed", "[stage14][retreat]") {
    const SpreadTable types = makeUnitTypes();
    ScenarioMap map = makeUniformMap(5, 5);
    for (auto& hex : map.hexes) { hex.tileId = -1; hex.u2 = 0; }  // unresolved terrain: refused
    hexRef(map, 202).tileId = 1;
    hexRef(map, 202).u2 = 1;
    hexRef(map, 302).tileId = 1;
    hexRef(map, 302).u2 = 1;
    const TileInfoTable tiles = makeUniformTileInfo();
    const TransFxTable trans = makeUniformTransFx();
    const TerrFxTable terrain = fleeTerrain({{1, 4, 1, 0, 3}, {1, 1, 1, 3, 3}});
    BattleState state;
    state.addUnit(unitOf(2, 1, 202, 1));
    state.addUnit(unitOf(0, 1, 302, 0));
    const RetreatResolution r = resolveRetreatOrDestroy(state, 0, 302, MoraleOutcome::kRetreat, types, map,
                                                        tiles, terrain, trans);
    CHECK(r.destroyed);
    CHECK_FALSE(r.retreated);
    CHECK(state.units[0].men == 0);
}

TEST_CASE("Deployed artillery (class 7) on shipped Grass Move0/Flee3 retreats", "[stage14][retreat]") {
    // Shipped TERRFX.TXT line 13: Grass (id 1), class 7, formation 1, Move 0, Flee 3 --
    // a terrain-divergences.json row (P-1): ordinary Move refuses, Flee admits.
    const SpreadTable types = makeUnitTypes();  // idx 4 = 9007 class 7 (artillery)
    const ScenarioMap map = makeUniformMap(5, 5);
    const TileInfoTable tiles = makeUniformTileInfo();
    const TransFxTable trans = makeUniformTransFx();
    const TerrFxTable terrain = fleeTerrain({{1, 7, 1, 0, 3}, {1, 1, 1, 3, 3}});
    BattleState state;
    state.addUnit(unitOf(/*artillery*/ 4, /*deployed*/ 1, 202, 1));
    state.addUnit(unitOf(/*infantry*/ 0, 1, 302, 0));
    REQUIRE(moveCost(state.units[0], types, map, tiles, terrain, trans, 202, 203) == kBlockedMoveCost);
    CHECK(findRetreatHex(state, 0, 302, types, map, tiles, terrain, trans) == std::optional<int>{203});
}

namespace {
// A real melee resolveAttack against a deployed HQ (class 4, formation 1, Move 0 /
// Flee 3 on Grass) whose default org stats break it; `surrounded` makes every
// other hex unresolved terrain so no retreat candidate is admitted.
AttackResult attackDeployedHq(bool surrounded, BattleState& st) {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    ScenarioMap map = makeUniformMap(5, 5);
    if (surrounded) {
        for (auto& hex : map.hexes) { hex.tileId = -1; hex.u2 = 0; }
        hexRef(map, 202).tileId = 1;
        hexRef(map, 202).u2 = 1;
        hexRef(map, 302).tileId = 1;
        hexRef(map, 302).u2 = 1;
    }
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = fleeTerrain({{1, 4, 0, 3, 3}, {1, 4, 1, 0, 3}, {1, 1, 0, 3, 3}, {1, 1, 1, 3, 3}});
    const TransFxTable transFx = makeUniformTransFx();
    ScenarioSet set = makeSet({makeUnit(1000, 0, /*hex*/ 302, 0, 9001, 5, 200, 200),
                               makeUnit(2000, 1, /*hex*/ 202, 0, 9003, 5, 200, 200, /*formation=*/1)},
                              unitTypes, weapons);
    for (auto& u : set.roster.units) u.weaponId = 501;  // melee
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    st = buildBattleState(set);
    st.units[0].supply = 8;
    st.units[1].supply = 8;
    FixedRng rng(32767);  // never wins a leader-death roll
    return resolveAttack(st, 0, /*targetHex=*/202, unitTypes, weapons, terrFx, transFx, tileInfo, map, rng, nullptr);
}
}  // namespace

TEST_CASE("resolveAttack: trapped flag follows the real retreat result (surrender gate input)",
          "[stage14][retreat]") {
    // combat.cpp: AttackResult::defenderTrappedDestroyed <- morale.retreat.destroyed; the
    // shell's surrender notice keys off this flag plus adjacency (004748a0), never casualties.
    SECTION("open Grass: the deployed HQ retreats (P-1, #37)") {
        BattleState st;
        const AttackResult r = attackDeployedHq(false, st);
        REQUIRE(r.ok);
        CHECK(r.defenderRetreated);
        CHECK_FALSE(r.defenderDestroyed);
        CHECK_FALSE(r.defenderTrappedDestroyed);
        CHECK(r.defenderRetreatHexId == st.units[1].hexId);
        CHECK(st.units[1].hexId != 202);
        CHECK(st.units[1].men > 0);
    }
    SECTION("genuinely surrounded: destroyed and flagged trapped") {
        BattleState st;
        const AttackResult r = attackDeployedHq(true, st);
        REQUIRE(r.ok);
        CHECK_FALSE(r.defenderRetreated);
        CHECK(r.defenderDestroyed);
        CHECK(r.defenderTrappedDestroyed);
        CHECK(st.units[1].men == 0);
    }
}

TEST_CASE("Shipped HQ 2001/550 deployed on open Grass retreats, not surrenders",
          "[corpus][stage14][retreat]") {
    const auto root = test::corpusDataRoot();
    if (!std::filesystem::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const auto types = loadSpreadTable(paths.spreadDir() / "UNITTYPE.TXT");
    const auto weapons = loadSpreadTable(paths.spreadDir() / "WEAPON.TXT");
    const auto terrain = loadTerrFx(paths.spreadDir() / "TERRFX.TXT");
    const auto trans = makeUniformTransFx();
    const auto tiles = makeUniformTileInfo();
    const auto map = makeUniformMap(5, 5);
    const auto row = [](const SpreadTable& t, int id) {
        for (size_t i = 0; i < t.rows.size(); ++i)
            if (cellIntAt(t, int(i), 0, -1) == id) return int(i);
        return -1;
    };
    REQUIRE(terrain.find(1, 4, 1));
    CHECK(terrain.find(1, 4, 1)->move == 0);
    CHECK(terrain.find(1, 4, 1)->flee == 3);
    for (int formation : {0, 1}) {
        INFO("formation=" << formation);
        BattleState state;
        BattleUnit hq;
        hq.rosterIndex = 0; hq.hexId = 202; hq.side = 1;
        hq.unitTypeIdx = row(types, 2001); hq.weaponIdx = row(weapons, 550);
        hq.men = hq.origMen = 100; hq.stat7 = hq.stat8 = hq.stat9 = 90; hq.supply = 6; hq.formation = formation;
        REQUIRE(hq.unitTypeIdx >= 0); REQUIRE(hq.weaponIdx >= 0);
        state.addUnit(hq);
        BattleUnit a = hq;
        a.rosterIndex = 1; a.hexId = 302; a.side = 0;
        a.unitTypeIdx = row(types, 1001); a.weaponIdx = row(weapons, 101);
        a.men = a.origMen = 1000; a.formation = 1;
        state.addUnit(a);
        CHECK(retreatCheck(state, 0, 1, types, weapons, terrain, trans, tiles, map) == MoraleOutcome::kRetreat);
        const MoraleOutcomeResult out = resolveMoraleOutcome(state, 0, 1, 302, types, weapons, terrain, trans, tiles, map);
        CHECK(out.retreat.retreated);
        CHECK_FALSE(out.retreat.destroyed);
        CHECK(out.retreat.destinationHexId == 203);
        CHECK(state.units[0].men == 100);
    }
}

TEST_CASE("3VICKS2 McPherson 2012 empty neighbours admit retreat", "[corpus][stage14][retreat]") {
    const auto root = test::corpusDataRoot();
    if (!std::filesystem::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const auto types = loadSpreadTable(paths.spreadDir() / "UNITTYPE.TXT");
    const auto tiles = loadTileInfo(paths.spreadDir() / "TILEINFO.TXT");
    const auto terrain = loadTerrFx(paths.spreadDir() / "TERRFX.TXT");
    const auto trans = loadTransFx(paths.spreadDir() / "TRANSFX.TXT");
    const ScenarioSet set = loadScenarioSet(paths, findScenarioManifestByStem(paths, "3VICKS2"));
    const BattleState state = buildBattleState(set);
    int idx = -1;
    for (size_t i = 0; i < state.units.size(); ++i)
        if (set.roster.units[size_t(state.units[i].rosterIndex)].id == 2012) idx = int(i);
    REQUIRE(idx >= 0);
    const BattleUnit& hq = state.units[size_t(idx)];
    REQUIRE(hq.hexId == 4411);
    REQUIRE(hq.formation == 1);
    for (int hex : {4410, 4511, 4512, 4412}) {
        INFO("neighbour=" << hex);
        CHECK(state.unitsAt(hex).empty());
        CHECK(moveCost(hq, types, set.map, tiles, terrain, trans, hq.hexId, hex) == kBlockedMoveCost);
        CHECK(retreatAdmits(hq, types, set.map, tiles, terrain, trans, hex));
    }
}

TEST_CASE("Every shipped TERRFX row: admission follows Flee, 60 rows diverge from Move",
          "[corpus][stage14][retreat]") {
    const auto root = test::corpusDataRoot();
    if (!std::filesystem::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const auto terrain = loadTerrFx(paths.spreadDir() / "TERRFX.TXT");
    const auto trans = loadTransFx(paths.spreadDir() / "TRANSFX.TXT");
    // One synthetic tile per TERRFX id: its TerrFx mask is the first TRANSFX value whose Index is that id.
    std::string tileTsv = "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
                          "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n";
    std::map<int, int> tileForId;
    std::map<int, uint32_t> maskForId;  // Lane D: the terrain word u2 the rules decompose
    for (const TransFxRow& t : trans.rows) {
        if (t.index <= 0 || tileForId.count(t.index)) continue;
        tileForId[t.index] = 100 + t.index;
        maskForId[t.index] = t.rawValue;
        tileTsv += std::to_string(100 + t.index) + "\t" + std::to_string(t.rawValue) +
                   "\tT\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";
    }
    const auto tiles = parseTileInfo(reinterpret_cast<const uint8_t*>(tileTsv.data()), tileTsv.size(), "TILEINFO.TXT");
    SpreadTable types;
    types.header = {"ID", "class"};
    for (int c = 0; c <= 12; ++c) types.rows.push_back({std::to_string(9100 + c), std::to_string(c)});
    int divergent = 0;
    for (const TerrFxRow& r : terrain.rows) {
        if (!tileForId.count(r.id) || terrain.find(r.id, r.unitClass, r.formation) != &r) continue;
        ScenarioMap map = makeUniformMap(3, 3);
        for (auto& h : map.hexes) {
            h.tileId = tileForId[r.id];
            h.u2 = int(maskForId[r.id]);
            h.terrModIdx = 99999;
        }
        BattleUnit u;
        u.unitTypeIdx = r.unitClass;  // row index == class in the synthetic table
        u.formation = r.formation;
        INFO("id=" << r.id << " class=" << r.unitClass << " formation=" << r.formation << " Flee=" << r.flee);
        const bool fleeOk = r.flee >= 1 && r.flee <= 19;
        if (fleeOk != (r.move >= 1 && r.move <= 19)) ++divergent;
        if (r.unitClass == 11 || r.unitClass == 12) continue;  // naval rows need a water coast code (P-1)
        CHECK(retreatAdmits(u, types, map, tiles, terrain, trans, 101) == fleeOk);
    }
    CHECK(divergent == 60);  // terrain-divergences.json, T1-confirmed predicate (P-1)
}
