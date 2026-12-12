#include <catch2/catch_test_macros.hpp>

#include <array>
#include <filesystem>
#include <optional>
#include <utility>
#include <string>
#include <vector>

#include "corpus_util.h"
#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "rules/battle_state.h"
#include "rules/combat_basics.h"
#include "rules/attack_steps.h"
#include "rules/movement.h"
#include "rules/retreat.h"
#include "rules_test_util.h"

using namespace cwg2;

// The rout flight's movement (Stage 44 lane A, #45): fleeStepCost (00414e30's Flee arm), floodFleeRange
// (0045e520 flee 1), fleePath (0045d650) and walkFleePath (0045c1e0 useFlee 1). Pins:
// re/export/stage44-evidence/pins-rout-target.md §4 and its addendum. Stage 49 (#231-#233) adds the ordinary
// moves' share of the same 00414e30 / 0045e520 rules on this fixture: moveCost's road loop and hexside test,
// and the move flood's tie order (re/export/stage49-evidence/pins-s49-movement.md).

namespace {

// Terrain words (MapHex::u2 bits) and their TERRFX ids. Grass costs Flee 2 against Move 3; Rough has a
// Flee (5) dearer than its Move (2); Light costs Flee 1; Road and Abatis are overlays (Contig 1, 888).
constexpr int kGrass = 0x1, kRough = 0x4, kLight = 0x8, kRoad = 0x100, kAbatis = 0x80000;

struct FleeFixture {
    SpreadTable types;
    ScenarioMap map = rules_test::makeUniformMap(8, 9);  // original map: cols 0..6, rows 0..7
    TileInfoTable tiles;
    TransFxTable trans;
    TerrFxTable terrain;
    SpreadTable weapons;  // empty: every weapon column reads its fallback (Range 0)
    BattleState state;

    FleeFixture() {
        types.header = {"ID", "Class", "MP", "Stack", "Form Change", "ZOC", "Charge?"};
        types.rows = {{"9001", "1", "9", "1", "1", "1", "1"}, {"9002", "11", "9", "1", "1", "0", "0"}};  // 1: a frigate
        const std::string transTsv = "TerrFX ID\tIndex\tGraphic id\tLOS Block?\tName\n"
                                     "1\t1\t0\t0\tGrass\n4\t3\t0\t0\tRough\n8\t4\t0\t0\tLight\n"
                                     "256\t6\t0\t0\tRoad\n524288\t15\t0\t0\tAbatis\n";
        trans = parseTransFx(reinterpret_cast<const uint8_t*>(transTsv.data()), transTsv.size(), "TRANSFX.TXT");
        std::string tsv = " ID\tName\tClass\tFormation\tDescription\tContig?\tMove\tForm\tAttack\tFlee\tDig In?\tRest\t"
                          "Prepared\tNatural\tO-Move \tH-Move\tMorale\tO-Form\tH-Form\tO-digin\tH-digin\tO-Rest\tH-Rest\t"
                          "O-Attack\tH-Attack\tO-Defend\tH-Defend\tName\tDescription\r\n";
        // id, contig, move, attack, flee
        const std::array<std::array<int, 5>, 5> rows{{
            {1, 0, 3, 4, 2}, {3, 0, 2, 0, 5}, {4, 0, 3, 0, 1}, {6, 1, 0, 0, 0}, {15, 888, 0, 0, 0}}};
        for (const auto& [id, contig, move, attack, flee] : rows) {
            for (const auto& [unitClass, formation] : {std::pair{1, 0}, {1, 1}, {11, 0}, {11, 1}}) {
                std::array<std::string, 29> row;
                row.fill("0");
                row[0] = std::to_string(id);
                row[1] = row[4] = row[27] = row[28] = "Terrain";
                row[2] = std::to_string(unitClass);
                row[3] = std::to_string(formation);
                row[5] = std::to_string(contig);
                row[6] = std::to_string(move);
                row[8] = std::to_string(attack);
                row[9] = std::to_string(flee);
                for (size_t i = 0; i < row.size(); ++i) tsv += row[i] + (i + 1 == row.size() ? "\n" : "\t");
            }
        }
        terrain = parseTerrFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TERRFX.TXT");
        add(202, 0, 0);
        state.units[0].mp = 9;
    }
    RuleTables tables() const { return {types, weapons, map, tiles, terrain, trans}; }
    MapHex& hex(int id) { return rules_test::hexRef(map, id); }
    int add(int hexId, int side, int formation) {
        BattleUnit unit;
        unit.rosterIndex = int(state.units.size());
        unit.unitTypeIdx = 0;
        unit.weaponIdx = 0;
        unit.side = side;
        unit.hexId = hexId;
        unit.formation = formation;
        unit.men = unit.origMen = 100;
        unit.stat7 = unit.stat8 = unit.stat9 = unit.stat10 = unit.stat11 = 90;
        return state.addUnit(unit);
    }
    FleeReach flood(int budget = 1000, std::optional<FleeAttackHexes> attack = std::nullopt) const {
        return floodFleeRange(state, 0, budget, tables(), attack, FleeMode::kRoutFlight);
    }
};

}  // namespace

TEST_CASE("fleeStepCost charges the Flee column, not Move, and returns Attack alongside", "[stage44][flee]") {
    FleeFixture f;
    f.hex(203).u2 = kRough;
    const auto rough = fleeStepCost(f.state, 0, 202, 203, 9, f.tables(), FleeMode::kRoutFlight);
    CHECK(rough.flee == 5);
    CHECK(moveCost(f.state.units[0], f.types, f.map, f.tiles, f.terrain, f.trans, 202, 203) == 2);
    const auto grass = fleeStepCost(f.state, 0, 202, 302, 9, f.tables(), FleeMode::kRoutFlight);
    CHECK(grass.flee == 2);
    CHECK(grass.attack == 4);
    // The flood prices the edge by Flee too.
    CHECK(f.flood().costAt(203) == 5);
    CHECK(f.flood().costAt(302) == 2);
}

TEST_CASE("fleeStepCost's road loop: the road's Contig, the Abatis +2, and the seed below 1", "[stage44][flee]") {
    FleeFixture f;
    // 203's side 0 faces 202 (directionToward(203, 202) == 0): roadCode type 1, side 0 at 10^5.
    f.hex(203).u2 = kGrass | kRoad;
    f.hex(203).roadCode = 1100000;
    CHECK(fleeStepCost(f.state, 0, 202, 203, 9, f.tables(), FleeMode::kRoutFlight).flee == 1);  // Contig, not the seed's 2
    CHECK(fleeStepCost(f.state, 0, 303, 203, 9, f.tables(), FleeMode::kRoutFlight).flee == 2);  // no road on the side facing 303
    f.hex(203).u2 = kGrass | kRoad | kAbatis;
    CHECK(fleeStepCost(f.state, 0, 202, 203, 9, f.tables(), FleeMode::kRoutFlight).flee == 3);  // 1 + 2
    // A road row whose Contig is 0 folds to 0, below 1: the seed comes back.
    for (auto& row : f.terrain.rows)
        if (row.id == 6) row.contig = 0;
    f.hex(203).u2 = kGrass | kRoad;
    CHECK(fleeStepCost(f.state, 0, 202, 203, 9, f.tables(), FleeMode::kRoutFlight).flee == 2);
}

TEST_CASE("fleeStepCost refuses a land unit across a hexside 00415520 marks", "[stage44][flee]") {
    FleeFixture f;
    // From 203 toward 202 is direction 0, whose digit pair is (6, 1): sides 5 and 0, both water here.
    f.hex(203).u12 = 100001;
    CHECK(arrivalTerrainAdmits(f.state.units[0], f.types, f.map, f.tiles, f.terrain, f.trans, 203));
    const auto refused = fleeStepCost(f.state, 0, 202, 203, 9, f.tables(), FleeMode::kRoutFlight);
    CHECK(refused.flee == 0);
    CHECK(refused.attack == 4);
    CHECK(fleeStepCost(f.state, 0, 303, 203, 9, f.tables(), FleeMode::kRoutFlight).flee == 2);  // direction 1: sides 0 and 1
    // A .TMD row with col 1 > 0 on the hex admits a land unit whatever the digits.
    f.map.terrainMods.resize(1);
    f.map.terrainMods[0].raw = {0, 1, 0, 0, 0};
    f.hex(203).terrModIdx = 0;
    CHECK(fleeStepCost(f.state, 0, 202, 203, 9, f.tables(), FleeMode::kRoutFlight).flee == 3);  // the seed's 2 plus .TMD col 1
}

TEST_CASE("moveCost's road loop folds as fleeStepCost's: Contig, the Abatis +2, the seed below 1", "[stage49][move]") {
    FleeFixture f;
    const auto cost = [&](int from, int to) {
        return moveCost(f.state.units[0], f.types, f.map, f.tiles, f.terrain, f.trans, from, to);
    };
    f.hex(203).u2 = kGrass | kRoad;
    f.hex(203).roadCode = 1100000;
    CHECK(cost(202, 203) == 1);  // the road's Contig, not the seed's Grass 3
    CHECK(cost(303, 203) == 3);  // no road on the side facing 303: the seed
    // An abatis on the road adds 2 to the road's Contig (00414b30: any Contig-888 row), whatever the seed.
    f.hex(203).u2 = kGrass | kRoad | kAbatis;
    CHECK(cost(202, 203) == 3);
    CHECK(cost(303, 203) == 3);  // off the road the abatis row's Move (0) is only summed into the seed
    // A road row whose own Contig is 888 folds to 2, not the seed + 2.
    for (auto& row : f.terrain.rows)
        if (row.id == 6) row.contig = 888;
    f.hex(203).u2 = kGrass | kRoad;
    CHECK(cost(202, 203) == 2);
    // A road row whose Contig is 0 folds to 0, below 1: the seed comes back.
    for (auto& row : f.terrain.rows)
        if (row.id == 6) row.contig = 0;
    CHECK(cost(202, 203) == 3);
}

TEST_CASE("moveCost refuses a land unit across a hexside 00415520 marks; the move goes round", "[stage49][move]") {
    FleeFixture f;
    const auto cost = [&](int from, int to) {
        return moveCost(f.state.units[0], f.types, f.map, f.tiles, f.terrain, f.trans, from, to);
    };
    // From 203 toward 202 is direction 0, digit pair (6, 1): sides 5 and 0, both water.
    f.hex(203).u12 = 100001;
    CHECK(cost(202, 203) == kBlockedMoveCost);
    CHECK(cost(303, 203) == 3);  // direction 1: digits 1 and 2, one land side
    CHECK(cost(103, 203) == 3);  // direction 5: digits 5 and 6
    const auto reach = legalMoves(f.state, 0, f.types, f.map, f.tiles, f.terrain, f.trans);
    CHECK(reach.at(203) == 6);  // round by 303 or 103: 303 (direction 2 from 202) is queued first (#231)
    CHECK(computeMovePath(f.state, 0, f.types, f.map, f.tiles, f.terrain, f.trans, 203) == std::vector<int>{303, 203});
    // A .TMD row with col 1 > 0 on the hex admits a land unit whatever the digits.
    f.map.terrainMods.resize(1);
    f.map.terrainMods[0].raw = {0, 1, 0, 0, 0};
    f.hex(203).terrModIdx = 0;
    CHECK(cost(202, 203) == 4);  // the seed's Grass 3 plus .TMD col 1
}

TEST_CASE("moveCost applies 00415680's coast ladder after the hexside test (#258)", "[stage51][move]") {
    FleeFixture f;
    const auto cost = [&](const BattleUnit& unit, int from, int to) {
        return moveCost(unit, f.types, f.map, f.tiles, f.terrain, f.trans, from, to);
    };
    const BattleUnit& land = f.state.units[0];
    // 1011111: a water centre with five water sides. Side 0 (facing 202) is land, so the hexside test admits
    // the step; the ladder refuses the hex (centre 1, five water sides). Refused from every side, so the flood
    // does not reach it either.
    f.hex(203).u12 = 1011111;
    CHECK(cost(land, 202, 203) == kBlockedMoveCost);
    CHECK(cost(land, 303, 203) == kBlockedMoveCost);
    CHECK_FALSE(legalMoves(f.state, 0, f.types, f.map, f.tiles, f.terrain, f.trans).contains(203));
    // 0100000: a land centre with one water side, the one facing 202. A land unit stands there; a frigate
    // crosses the water side (hexside admits naval on a 1) but the ladder refuses it a land hex.
    f.hex(203).u12 = 100000;
    CHECK(cost(land, 202, 203) == 3);
    BattleUnit frigate = land;
    frigate.unitTypeIdx = 1;
    CHECK(cost(frigate, 202, 203) == kBlockedMoveCost);
    // ...and admits it onto the water hex.
    f.hex(203).u12 = 1011111;
    CHECK(cost(frigate, 202, 203) == 3);
}

TEST_CASE("[corpus] CHAT1: hex 35 (u12 1011111) is refused to a land unit from 34 (#258)", "[stage51][move][corpus]") {
    namespace fs = std::filesystem;
    const fs::path root = cwg2::test::corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const ScenarioSet set = loadScenarioSet(paths, paths.scenarioDir() / "CHAT1.NSC");
    const cwg2::test::CorpusRuleTables t = cwg2::test::loadCorpusRuleTables(paths);
    const BattleState st = buildBattleState(set);
    REQUIRE(hexAt(set.map, 35));
    REQUIRE(hexAt(set.map, 35)->u12 == 1011111);
    int landIdx = -1;
    for (size_t i = 0; i < st.units.size() && landIdx < 0; ++i)
        if (!isNavalClass(unitClassOf(st.units[i], t.unitTypes))) landIdx = int(i);
    REQUIRE(landIdx >= 0);
    BattleUnit unit = st.units[size_t(landIdx)];
    unit.hexId = 34;
    unit.formation = 0;
    // Only the ladder refuses: Move is in range, and 35's two digits facing 34 hold its one land side.
    const TerrainEffectSum move =
        terrainEffectSum(unit, t.unitTypes, set.map, t.tileInfo, t.terrFx, t.transFx, 35, &TerrFxRow::move);
    REQUIRE(move.resolved);
    REQUIRE(move.total >= 1);
    REQUIRE(move.total <= 19);
    REQUIRE(directionToward(35, 34) == std::optional<int>{0});  // digits 6 and 1: 1 and 0
    CHECK(moveCost(unit, t.unitTypes, set.map, t.tileInfo, t.terrFx, t.transFx, 34, 35) == kBlockedMoveCost);
    CHECK_FALSE(arrivalTerrainAdmits(unit, t.unitTypes, set.map, t.tileInfo, t.terrFx, t.transFx, 35));
}

TEST_CASE("Equal move costs leave the move flood in insertion order, not by hex id", "[stage49][move]") {
    // As the flee flood's: from 202, 303 (direction 2) is queued before 203 (direction 3), both at Move 3,
    // and both border 304; the original pops 303 first (0045e340), a (cost, hexId) heap would pop 203.
    FleeFixture f;
    CHECK(computeMovePath(f.state, 0, f.types, f.map, f.tiles, f.terrain, f.trans, 304) == std::vector<int>{303, 304});
}

TEST_CASE("A cheaper relaxation re-queues a hex behind the entries already at its new cost", "[stage49][move]") {
    // 201 is queued first from 202 at its seed 3, then reached for 2 by the road through 102 (Contig 1 twice).
    // 302 (Rough, Move 2) was queued at 2 before that, so it pops before 201 and is 301's predecessor. Keeping
    // 201's old place, or ranking by hex id, would pop 201 first and route 301 through 102 and 201.
    FleeFixture f;
    f.hex(102).u2 = kGrass | kRoad;
    f.hex(102).roadCode = 1001000;  // side 2, facing 202
    f.hex(201).u2 = kGrass | kRoad;
    f.hex(201).roadCode = 1000010;  // side 4, facing 102
    f.hex(302).u2 = kRough;
    const auto reach = legalMoves(f.state, 0, f.types, f.map, f.tiles, f.terrain, f.trans);
    CHECK(reach.at(201) == 2);
    CHECK(reach.at(302) == 2);
    CHECK(reach.at(301) == 5);
    CHECK(computeMovePath(f.state, 0, f.types, f.map, f.tiles, f.terrain, f.trans, 301) == std::vector<int>{302, 301});
}

TEST_CASE("The flee flood refuses enemy hexes and runs for a routed unit", "[stage44][flee]") {
    FleeFixture f;
    f.state.units[0].outcomeCode = kOutcomeRouted;
    f.add(204, 1, 0);  // formation 0 with Form Change 1: projects no ZOC, so 203 is not ZOC and only the enemy arm refuses
    CHECK(fleeStepCost(f.state, 0, 203, 204, 9, f.tables(), FleeMode::kRoutFlight).flee == 0);
    CHECK(fleeStepCost(f.state, 0, 203, 204, 9, f.tables(), FleeMode::kRoutFlight).attack == 4);
    const FleeReach reach = f.flood();
    CHECK(reach.costAt(202) == 0);
    CHECK(reach.predAt(202) == 202);
    CHECK(reach.costAt(203) == 2);
    CHECK(reach.costAt(204) == 99999);
    CHECK(reach.costAt(205) == 8);  // around the enemy: 203, 304, 305, 205 (or the mirror)
    CHECK(fleePath(reach, 202, 204).empty());
}

TEST_CASE("The flee flood prices a step into either combat hex at 99999 during an attack", "[stage44][flee]") {
    FleeFixture f;
    CHECK(f.flood().costAt(203) == 2);
    CHECK(f.flood().costAt(302) == 2);
    const FleeReach inAttack = f.flood(1000, FleeAttackHexes{203, 302});
    CHECK(inAttack.costAt(203) == 99999);
    CHECK(inAttack.costAt(302) == 99999);
    CHECK(inAttack.costAt(204) == 6);  // via 303, 304 or 103, 104
}

TEST_CASE("The flee flood's budget: 1000 or UNITTYPE MP; the original map; occupancy 2 refused", "[stage44][flee]") {
    FleeFixture f;
    f.state.units[0].mp = 2;  // the budget -1 reads UNITTYPE MP (9), not the live MP
    const FleeReach full = f.flood(-1);
    CHECK(full.costAt(206) == 8);
    CHECK(full.costAt(207) == 99999);  // 10 > 9
    CHECK(f.flood().costAt(207) == 10);
    // Column 7 and row 8 lie inside the map's bounds but off the original map (00475620 on both hexes).
    CHECK(f.flood().costAt(602) == 8);
    CHECK(f.flood().costAt(702) == 99999);
    CHECK(f.flood().costAt(208) == 99999);
    f.add(203, 0, 0);
    f.add(203, 0, 0);
    CHECK(f.flood().costAt(203) == 99999);
}

TEST_CASE("Equal flee costs leave the flood in insertion order, not by hex id", "[stage44][flee]") {
    // From 202, 303 (direction 2) is queued before 203 (direction 3), both at cost 2. Both border 304: the
    // original pops 303 first, so 304's predecessor is 303; a (cost, hexId) heap would pop 203 first.
    FleeFixture f;
    const FleeReach reach = f.flood();
    CHECK(reach.costAt(304) == 4);
    CHECK(reach.predAt(304) == 303);
    CHECK(fleePath(reach, 202, 304) == std::vector<int>{303, 304});
    CHECK(fleePath(reach, 202, 202).empty());
}

TEST_CASE("walkFleePath: MP 9 over Flee 2,2,2,2,1 ends on the fourth hex", "[stage44][flee]") {
    // TARGET §4: the executor collapses MP 1 to 0, so the fifth step (cost 1) is unaffordable.
    FleeFixture f;
    f.state.moveUnit(0, 201);
    f.hex(206).u2 = kLight;
    f.state.units[0].dugIn = true;
    const FleeReach reach = f.flood();
    REQUIRE(fleePath(reach, 201, 206) == std::vector<int>{202, 203, 204, 205, 206});
    CHECK(walkFleePath(f.state, 0, 206, f.tables(), std::nullopt, FleeMode::kRoutFlight) == 205);
    const BattleUnit& unit = f.state.units[0];
    CHECK(unit.hexId == 205);
    CHECK(unit.mp == 0);
    CHECK(unit.dugIn);  // not 0044d4e0: no dug-in clear
    CHECK_FALSE(unit.movedThisHalf);
    CHECK(f.state.unitsAt(205) == std::vector<int>{0});
    CHECK(f.state.unitsAt(201).empty());
    for (int hex : {202, 203, 204, 205}) CHECK(f.state.ownerAt(hex) == 0);
    CHECK(f.state.ownerAt(206) == kUnownedHex);
}

TEST_CASE("walkFleePath reports the hexes it stepped into, not the path's unaffordable tail (#260)", "[stage53][flee]") {
    // The presentation record of 0045c1e0's step loop: one entry per 0045cdd0 step (45c6e6 / 45c884), each
    // the hex the executor's off-screen centre tests first (45c68b / 45c829). The MP stop (45c5ef) ends it.
    FleeFixture f;
    f.state.moveUnit(0, 201);
    f.hex(206).u2 = kLight;
    std::vector<int> stepped;
    CHECK(walkFleePath(f.state, 0, 206, f.tables(), std::nullopt, FleeMode::kRoutFlight, &stepped) == 205);
    CHECK(stepped == std::vector<int>{202, 203, 204, 205});
    // No path: nothing stepped.
    FleeFixture g;
    stepped.clear();
    CHECK(walkFleePath(g.state, 0, 207, g.tables(), std::nullopt, FleeMode::kRoutFlight, &stepped) == 202);
    CHECK(stepped.empty());
}

TEST_CASE("walkFleePath re-floods with the flight MP and routes around a ZOC-to-ZOC step", "[stage44][flee]") {
    // An enemy line unit at 303 puts 202, 203 and 302 in ZOC, not 204. With MP 9 = UNITTYPE MP the decision
    // flood takes 202 -> 203 (a first ZOC-to-ZOC step). The flight's MP is 6: the executor's own flood
    // (0045d600 -> 0045d5d0(unit, 0, -1, 0, 1), operand the stored MP) refuses that step, so its path to 205
    // is 103, 203, 204, 205, and MP 6 runs out on 204. Walking the decision path would have ended on 205.
    FleeFixture f;
    f.add(303, 1, 1);
    REQUIRE(fleePath(f.flood(), 202, 205) == std::vector<int>{203, 204, 205});
    f.state.units[0].mp = 6;
    REQUIRE(fleePath(f.flood(-1), 202, 205) == std::vector<int>{103, 203, 204, 205});
    CHECK(walkFleePath(f.state, 0, 205, f.tables(), std::nullopt, FleeMode::kRoutFlight) == 204);
    CHECK(f.state.units[0].mp == 0);
    for (int hex : {103, 203, 204}) CHECK(f.state.ownerAt(hex) == 0);
    CHECK(f.state.ownerAt(205) == kUnownedHex);
}

TEST_CASE("walkFleePath's trivial destinations and an unreached stop leave the unit in place", "[stage44][flee]") {
    // 707 is off the original map. 207 costs 10 > UNITTYPE MP 9: the decision flood (1000) reaches it, the
    // executor's own flood does not, so there is no path (n <= 1, 45c37f -> 45cb36) and no step.
    FleeFixture f;
    REQUIRE(f.flood().costAt(207) == 10);
    for (int stop : {202, -1, 99999, 707, 207}) {
        CHECK(walkFleePath(f.state, 0, stop, f.tables(), std::nullopt, FleeMode::kRoutFlight) == 202);
        CHECK(f.state.units[0].hexId == 202);
        CHECK(f.state.units[0].mp == 9);
        CHECK(f.state.vpOwner.empty());
    }
}

TEST_CASE("walkFleePath's own flood excludes the attack's combat hexes", "[stage44][flee]") {
    // Straight down, 202 -> 205 runs through 203. With 203 the attacker's setup hex, the executor's flood
    // routes round it: 303, 304, 305, 205 (8; 303 is queued before 103, 305 before 204), and MP 9 pays 2, 2, 2, 2 (the last
    // remainder 1 collapsing to 0).
    FleeFixture f;
    CHECK(walkFleePath(f.state, 0, 205, f.tables(), FleeAttackHexes{203, -1}, FleeMode::kRoutFlight) == 205);
    CHECK(f.state.units[0].mp == 0);
    CHECK(f.state.ownerAt(203) == kUnownedHex);
    for (int hex : {303, 304, 305, 205}) CHECK(f.state.ownerAt(hex) == 0);
}

TEST_CASE("The flee flood's ZOC operand is the MP less the cost so far", "[stage44][flee]") {
    // An enemy line unit at 304 puts 203 and 303 in ZOC, not 202. 203 -> 303 follows a road (Contig 1) into
    // Rough: 2 + 1 = 3, but that ZOC-to-ZOC step is read with MP 9 - 2 = 7 < 9 (45e785..45e794) and refused,
    // so 303 costs Rough's Flee 5 straight from 202 (no road on that side).
    FleeFixture f;
    f.add(304, 1, 1);
    f.hex(303).u2 = kRough | kRoad;
    f.hex(303).roadCode = 1000010;  // side 4 faces 203
    CHECK(fleeStepCost(f.state, 0, 203, 303, 9, f.tables(), FleeMode::kRoutFlight).flee == 1);
    const FleeReach reach = f.flood();
    CHECK(reach.costAt(203) == 2);
    CHECK(reach.costAt(303) == 5);
    CHECK(reach.predAt(303) == 202);
}

TEST_CASE("walkFleePath spends the MP to exactly 0", "[stage44][flee]") {
    // MP 4 over Flee 2, 2: 4 - 2 - 2 == 0 is affordable (45c5ef stops only below 0).
    FleeFixture f;
    f.state.units[0].mp = 4;
    CHECK(walkFleePath(f.state, 0, 204, f.tables(), std::nullopt, FleeMode::kRoutFlight) == 204);
    CHECK(f.state.units[0].mp == 0);
}

TEST_CASE("The flee flood keeps a hex costing exactly its budget", "[stage44][flee]") {
    // 205 Light: 203 2, 204 4, 205 5, 206 7, 207 9 == UNITTYPE MP (45e7ec keeps total <= budget).
    FleeFixture f;
    f.hex(205).u2 = kLight;
    const FleeReach full = f.flood(-1);
    CHECK(full.costAt(207) == 9);
    CHECK(fleePath(full, 202, 207) == std::vector<int>{203, 204, 205, 206, 207});
}

TEST_CASE("fleeStepCost zeroes a ZOC-to-ZOC step more than one hex from the unit, even at full MP", "[stage44][flee]") {
    // 00414e30's ZOC arm: both hexes ZOC and (MP < UNITTYPE MP or distance(D, the unit's hex) > 1).
    FleeFixture f;
    f.add(303, 1, 1);  // projects ZOC
    const RuleTables t = f.tables();
    for (int hex : {202, 203, 304}) REQUIRE(isZocHex(f.state, 0, hex, f.types, f.map));
    REQUIRE(hexDistance(203, 202) == 1);
    REQUIRE(hexDistance(304, 202) == 2);
    CHECK(fleeStepCost(f.state, 0, 202, 203, 9, t, FleeMode::kRoutFlight).flee == 2);  // adjacent, full MP: allowed
    CHECK(fleeStepCost(f.state, 0, 202, 203, 8, t, FleeMode::kRoutFlight).flee == 0);  // below full MP
    CHECK(fleeStepCost(f.state, 0, 203, 304, 9, t, FleeMode::kRoutFlight).flee == 0);  // full MP, but two hexes from the unit
}

TEST_CASE("walkFleePath refreshes stat9 after a walk and on a trivial stop", "[stage44][flee]") {
    // 00467860 stored at entry (45c218) and at the tail (45cbaf); one refresh at the end gives that value.
    for (int stop : {204, 202}) {
        FleeFixture f;
        f.state.units[0].stat9 = -7;
        walkFleePath(f.state, 0, stop, f.tables(), std::nullopt, FleeMode::kRoutFlight);
        BattleState expected = f.state;
        expected.units[0].stat9 = -7;
        refreshUnitMorale(expected, 0, f.tables());
        CHECK(f.state.units[0].hexId == stop);
        CHECK(f.state.units[0].stat9 != -7);
        CHECK(f.state.units[0].stat9 == expected.units[0].stat9);
    }
}

TEST_CASE("The flee flood refuses a naval mover a friendly-occupied hex", "[stage44][flee]") {
    // 0045e900: class 11/12 against any friendly occupant; a land mover may join one (occupancy 2 refused).
    FleeFixture f;
    f.state.units[0].unitTypeIdx = 1;  // a frigate
    f.hex(203).u12 = 1111111;          // all water
    CHECK(f.flood().costAt(203) == 2);
    f.add(203, 0, 0);
    CHECK(f.flood().costAt(203) == 99999);
    f.state.units[0].unitTypeIdx = 0;  // a land mover joins the friend
    f.hex(203).u12 = 0;
    CHECK(f.flood().costAt(203) == 2);
}

TEST_CASE("00415520 reads the naval flag: a frigate crosses water hexsides and not onto a .TMD land hex", "[stage44][flee]") {
    FleeFixture f;
    f.state.units[0].unitTypeIdx = 1;
    f.hex(203).u12 = 1111111;  // every digit 1, the naval flag; 00415680 admits class 11 here outright (415730)
    CHECK(fleeStepCost(f.state, 0, 202, 203, 9, f.tables(), FleeMode::kRoutFlight).flee == 2);
    f.map.terrainMods.resize(1);
    f.map.terrainMods[0].raw = {0, 1, 0, 0, 0};
    f.hex(203).terrModIdx = 0;
    CHECK(fleeStepCost(f.state, 0, 202, 203, 9, f.tables(), FleeMode::kRoutFlight).flee == 0);
}

TEST_CASE("fleeStepCost's Attack entry adds .TMD col 2 for a Range 0 weapon only", "[stage44][flee]") {
    // 00414e30's Attack seed reads 00414bc0 with the unit's weapon Range: col 2 applies at Range 0.
    FleeFixture f;
    f.map.terrainMods.resize(1);
    f.map.terrainMods[0].raw = {0, 0, 7, 0, 0};
    f.hex(203).terrModIdx = 0;
    CHECK(fleeStepCost(f.state, 0, 202, 203, 9, f.tables(), FleeMode::kRoutFlight).attack == 11);  // empty table: Range 0
    f.weapons.header = {"ID", "Range"};
    f.weapons.rows = {{"1", "2"}};
    CHECK(fleeStepCost(f.state, 0, 202, 203, 9, f.tables(), FleeMode::kRoutFlight).attack == 4);
}


// ---- Stage 51 (#266): 00498be0's retreat walks 0045c1e0(unit, hex, 0, 1, 1), the flee flood in retreat mode
// (re/export/stage51-evidence/pins-s51-rules.md P4, P5) ----

TEST_CASE("The retreat's flee walk ignores ZOC and keeps the MP, but an MP of 1 still collapses", "[stage51][flee]") {
    // An enemy line unit at 303 puts 202 and 203 in ZOC. With MP 8 < UNITTYPE MP 9 the flight refuses the
    // ZOC-to-ZOC step 202 -> 203 (00414e30's ZOC arm); the retreat's mode skips that arm (41509e), so it walks
    // straight down, debits nothing (45c5d7, 45c608) and writes the owner on each hex.
    FleeFixture f;
    f.add(303, 1, 1);
    f.state.units[0].mp = 8;
    CHECK(fleeStepCost(f.state, 0, 202, 203, 8, f.tables(), FleeMode::kRoutFlight).flee == 0);
    CHECK(fleeStepCost(f.state, 0, 202, 203, 8, f.tables(), FleeMode::kRetreat).flee == 2);
    CHECK(walkFleePath(f.state, 0, 205, f.tables(), std::nullopt, FleeMode::kRetreat) == 205);
    CHECK(f.state.units[0].mp == 8);
    for (int hex : {203, 204, 205}) CHECK(f.state.ownerAt(hex) == 0);
    // 45c659..45c66a is not gated: a retreating unit with 1 MP left ends with 0.
    FleeFixture g;
    g.state.units[0].mp = 1;
    CHECK(walkFleePath(g.state, 0, 203, g.tables(), std::nullopt, FleeMode::kRetreat) == 203);
    CHECK(g.state.units[0].mp == 0);
}

TEST_CASE("A retreat walk at MP 0 or 1 keeps stepping to the end of its path", "[stage51][flee]") {
    // With the fifth argument set nothing in the loop reads the MP (no stop, no debit; 45c5d7, 45c608 / 45c620).
    // MP 0 takes the 45c68b..45c824 arm, which steps and loops on; MP 1 collapses to 0 first (45c665).
    for (int mp : {0, 1}) {
        INFO("mp=" << mp);
        FleeFixture f;
        f.state.units[0].mp = mp;
        CHECK(walkFleePath(f.state, 0, 205, f.tables(), std::nullopt, FleeMode::kRetreat) == 205);
        CHECK(f.state.units[0].mp == 0);
        for (int hex : {203, 204, 205}) CHECK(f.state.ownerAt(hex) == 0);
    }
}

TEST_CASE("The retreat's flee flood has budget 30, not UNITTYPE MP", "[stage51][flee]") {
    // Rough everywhere (Flee 5): 200 -> 206 is six steps, 30, kept (45e7ec keeps total <= budget); 207 is
    // seven, 35, so no path and the unit stays (45c37f). The flight's own flood (UNITTYPE MP 9) does not even
    // reach 202 (10).
    FleeFixture f;
    for (MapHex& hex : f.map.hexes) hex.u2 = kRough;
    f.state.moveUnit(0, 200);
    CHECK(walkFleePath(f.state, 0, 207, f.tables(), std::nullopt, FleeMode::kRetreat) == 200);
    CHECK(f.state.vpOwner.empty());
    CHECK(walkFleePath(f.state, 0, 206, f.tables(), std::nullopt, FleeMode::kRetreat) == 206);
    CHECK(f.state.units[0].mp == 9);
    FleeFixture g;
    for (MapHex& hex : g.map.hexes) hex.u2 = kRough;
    g.state.moveUnit(0, 200);
    CHECK(walkFleePath(g.state, 0, 202, g.tables(), std::nullopt, FleeMode::kRoutFlight) == 200);
}

TEST_CASE("The retreat's flee steps test 00415680 on Flee, the flight's on Move", "[stage51][flee]") {
    // Light with Move 0 for the land class (as an HQ's formation rows have): 00415680 flag 0 refuses it, flag 1
    // (the retreat's mode, 414ea9..414ec8) reads Flee 1 and admits it.
    FleeFixture f;
    for (auto& row : f.terrain.rows)
        if (row.id == 4 && row.unitClass == 1) row.move = 0;
    f.hex(203).u2 = kLight;
    CHECK(fleeStepCost(f.state, 0, 202, 203, 9, f.tables(), FleeMode::kRoutFlight).flee == 0);
    CHECK(fleeStepCost(f.state, 0, 202, 203, 9, f.tables(), FleeMode::kRetreat).flee == 1);
    // ...and the coast ladder still refuses a water hex in either mode.
    f.hex(203).u12 = 1011111;
    CHECK(fleeStepCost(f.state, 0, 202, 203, 9, f.tables(), FleeMode::kRetreat).flee == 0);
}

TEST_CASE("A retreat goes round a hexside the flee flood refuses, or stays when it cannot (#266)", "[stage51][flee]") {
    // The attacker at 201; the search from 202 finds 203 straight away. 203's side facing 202 is water
    // (u12 0100001, digits 6 and 1), so 00415520 refuses the direct step; the search never tests a hexside.
    FleeFixture f;
    f.add(201, 1, 1);
    f.state.units[0].supply = 5;
    f.hex(203).u12 = 100001;
    const auto r = resolveDefenderSlotOutcome(f.state, 0, 1, 201, 202, f.tables(), rules_test::kBeginnerNoLog, false);
    REQUIRE(r.morale.retreat.retreated);
    CHECK(r.morale.retreat.destinationHexId == 203);
    CHECK(r.morale.retreat.walked);
    CHECK(f.state.units[0].hexId == 203);
    CHECK(f.state.ownerAt(303) == 0);  // the detour's hex takes the owner write too (#63)
    CHECK(f.state.ownerAt(203) == 0);
    CHECK(f.state.units[0].mp == 9);
    SECTION("no way round: the found-branch effects, then the unit stays") {
        FleeFixture g;
        g.add(201, 1, 1);
        g.state.units[0].supply = 5;
        g.state.units[0].dugIn = true;
        for (MapHex& hex : g.map.hexes) hex.u2 = 0;  // unresolved terrain: no step anywhere
        for (int hex : {201, 202, 203}) g.hex(hex).u2 = kGrass;
        g.hex(203).u12 = 100001;
        const auto s = resolveDefenderSlotOutcome(g.state, 0, 1, 201, 202, g.tables(), rules_test::kBeginnerNoLog, false);
        REQUIRE(s.morale.retreat.retreated);
        CHECK(s.morale.retreat.destinationHexId == 203);
        CHECK_FALSE(s.morale.retreat.walked);
        CHECK(g.state.units[0].hexId == 202);
        CHECK(g.state.units[0].supply == 3);  // 498ee2: the found branch still takes 2
        CHECK_FALSE(g.state.units[0].dugIn);
        CHECK(g.state.ownerAt(203) == kUnownedHex);
        // The found branch still counts as a retreat for the notices, but 0045c1e0 never reaches the Rout
        // voice (45c3e0 is inside the n >= 2 arm), so the move is not listed.
        AttackResult result;
        recordDefenderRetreat(result, 0, s.morale.retreat);
        CHECK(result.defenderRetreated);
        CHECK(result.retreatMoves.empty());
    }
    SECTION("the attacker's hex, empty while it is lifted, is not a way round (45e7c0..45e7d9)") {
        // 0048dee0 lifts its attacker (004974c0) before the defender loop, so 201 is empty. 202's other
        // neighbours are unresolved and 203's side facing 202 is water: the only way round starts at 201,
        // which the flood refuses as g_ComboAttackerHex. The unit stays.
        FleeFixture g;
        for (int hex : {102, 302, 103, 303}) g.hex(hex).u2 = 0;
        g.hex(203).u12 = 100001;
        const auto s = resolveDefenderSlotOutcome(g.state, 0, 1, 201, 202, g.tables(), rules_test::kBeginnerNoLog, false);
        REQUIRE(s.morale.retreat.retreated);
        REQUIRE(s.morale.retreat.destinationHexId == 203);
        CHECK_FALSE(s.morale.retreat.walked);
        CHECK(g.state.units[0].hexId == 202);
        CHECK(g.state.ownerAt(201) == kUnownedHex);
    }
}

TEST_CASE("Only in-attack flight spends march rolls, health first", "[march]") {
    for (int kind : {0, 1, 2}) {
        FleeFixture f;
        auto& unit = f.state.units[0];
        unit.mp = 9;
        for (auto& row : f.terrain.rows) row.moveFatigue7 = row.moveFatigue8 = 1;
        struct Ordered : Rng {
            int draws = 0;
            int roll(int, int) override { return ++draws == 1 ? 11 : 0; }
        } rng;
        std::optional<FleeAttackHexes> attack;
        if (kind != 0) attack = FleeAttackHexes{405, 406};
        const auto mode = kind == 2 ? FleeMode::kRetreat : FleeMode::kRoutFlight;
        REQUIRE(walkFleePath(f.state, 0, 203, f.tables(), attack, mode, nullptr, {1, 0, nullptr, &rng}) == 203);
        CHECK(rng.draws == (kind == 1 ? 2 : 0));
        CHECK(unit.stat8 == (kind == 1 ? 88 : 90));
        CHECK(unit.stat7 == 90);
    }
}

TEST_CASE("March rolls on a continuous road exclude river rows even with zero Contig", "[march]") {
    FleeFixture f;
    const std::string data = "TerrFX ID\tIndex\tGraphic id\tLOS Block?\tName\n"
                             "1\t1\t0\t0\tGrass\n64\t3\t0\t0\tRiver\n256\t6\t0\t0\tRoad\n";
    f.trans = parseTransFx(reinterpret_cast<const uint8_t*>(data.data()), data.size(), "TRANSFX.TXT");
    for (auto& row : f.terrain.rows) {
        row.contig = 0;
        row.moveFatigue7 = 1;
    }
    f.hex(203).u2 = kGrass | kRoad | 0x40;
    f.hex(203).roadCode = 1100000;
    struct Count : Rng {
        int n = 0;
        int roll(int, int) override { ++n; return 0; }
    } rng;
    applyMarchFatigue(f.state, 0, 202, 203, f.tables(), {1, 0, nullptr, &rng});
    CHECK(rng.n == 2);
    f.hex(203).roadCode = 0;
    applyMarchFatigue(f.state, 0, 202, 203, f.tables(), {1, 0, nullptr, &rng});
    CHECK(rng.n == 5);
}
