#include <catch2/catch_test_macros.hpp>

#include <array>
#include <string>
#include <vector>

#include "rules/combat.h"
#include "rules/retreat.h"
#include "rules/movement.h"
#include "rules_test_util.h"

using namespace cwg2;

namespace {
// T1's local hand-derived fixture: full 29-field TERRFX rows, parsed to
// populate lookup indices. Tile 2/3 overrides never alter Grass elsewhere.
struct ZocFixture {
    SpreadTable types;
    ScenarioMap map = rules_test::makeUniformMap(5, 6);
    TileInfoTable tiles;
    TransFxTable trans;
    TerrFxTable terrain;
    BattleState state;

    explicit ZocFixture(int move2 = 1, int form = 1, int attack = 2) {
        types.header = {"ID", "Class", "MP", "Stack", "Form Change", "ZOC", "Charge?"};
        types.rows = {{"9001","1","4","1","1","0","1"},
                      {"9002","1","4","1","1","1","1"},
                      {"9003","3","4","1","0","1","0"},
                      {"9004","5","4","1","1","0","1"}};
        const std::string tileTsv = "ID\tTerrFx ID\tDescription\tPage\tX\tY\tOverlay\n"
            "1\t1\tGrass\t0\t0\t0\t0\n2\t2\tOther\t0\t0\t0\t0\n3\t4\tThird\t0\t0\t0\t0\n";
        tiles = parseTileInfo(reinterpret_cast<const uint8_t*>(tileTsv.data()), tileTsv.size(), "TILEINFO.TXT");
        const std::string transTsv = "TerrFX ID\tIndex\tGraphic id\tLOS Block?\tName\n"
            "1\t1\t0\t0\tGrass\n2\t2\t0\t0\tOther\n4\t3\t0\t0\tThird\n";
        trans = parseTransFx(reinterpret_cast<const uint8_t*>(transTsv.data()), transTsv.size(), "TRANSFX.TXT");
        std::string tsv = " ID\tName\tClass\tFormation\tDescription\tContig?\tMove\tForm\tAttack\tFlee\tDig In?\tRest\t"
            "Prepared\tNatural\tO-Move \tH-Move\tMorale\tO-Form\tH-Form\tO-digin\tH-digin\tO-Rest\tH-Rest\t"
            "O-Attack\tH-Attack\tO-Defend\tH-Defend\tName\tDescription\r\n";
        for (int id : {1, 2, 3}) for (int cls : {1, 3, 5}) for (int formation : {0, 1}) {
            std::array<std::string, 29> row;
            row.fill("0");
            row[0] = std::to_string(id); row[1] = "Terrain";
            row[2] = std::to_string(cls); row[3] = std::to_string(formation);
            row[4] = "Terrain"; row[6] = std::to_string(id == 2 ? move2 : 1);
            row[7] = std::to_string(form); row[8] = std::to_string(attack);
            row[9] = "3"; row[10] = "1"; row[11] = "1";
            row[27] = "Terrain"; row[28] = "Terrain";
            for (size_t i = 0; i < row.size(); ++i) tsv += row[i] + (i + 1 == row.size() ? "\n" : "\t");
        }
        terrain = parseTerrFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TERRFX.TXT");
        BattleUnit unit;
        unit.rosterIndex = 0; unit.side = 0; unit.unitTypeIdx = 0; unit.weaponIdx = 0;
        unit.hexId = 101; unit.formation = 1; unit.mp = 4; unit.men = unit.origMen = 100;
        unit.stat7 = unit.stat8 = unit.stat9 = unit.stat10 = unit.stat11 = 90; unit.supply = 8;
        state.currentSide = 0;
        state.addUnit(unit);
    }
    MapHex& hex(int id) { return map.hexes[size_t(id / 100 * 6 + id % 100)]; }
    void setTile(int id, int tileId) { rules_test::setHexTerrain(hex(id), tileId, tiles); }
    void corridor(std::initializer_list<int> ids) {
        for (auto& h : map.hexes) rules_test::setHexTerrain(h, 999, tiles);
        for (int id : ids) setTile(id, 1);
    }
    int add(int hexId, int type = 1, int side = 1, int formation = 1) {
        BattleUnit unit = state.units[0];
        unit.rosterIndex = int(state.units.size()); unit.hexId = hexId;
        unit.unitTypeIdx = type; unit.side = side; unit.formation = formation;
        return state.addUnit(unit);
    }
};
// Complements literal vectors below: every advertised endpoint must commit
// and undo exactly, including occupancy order and all BattleState fields.
void checkExecutableEndpoints(const ZocFixture& f) {
    const BattleState before = f.state;
    const auto range = legalMoves(f.state, 0, f.types, f.map, f.tiles, f.terrain, f.trans);
    for (const auto& [hexId, cost] : range) {
        INFO("endpoint=" << hexId << " raw cost=" << cost);
        if (hexId == before.units[0].hexId) continue;
        const auto path = computeMovePath(f.state, 0, f.types, f.map, f.tiles, f.terrain, f.trans, hexId);
        REQUIRE_FALSE(path.empty());
        CHECK(path.back() == hexId);
        BattleState executed = before;
        UndoStack undo;
        REQUIRE(executeMove(executed, 0, hexId, {f.types, rules_test::emptyWeaponTable(), f.map, f.tiles, f.terrain, f.trans}, &undo).ok);
        CHECK(executed.units[0].hexId == hexId);
        REQUIRE(undo.undoLast(executed));
        CHECK(executed == before);
        CHECK(undo.empty());
    }
    CHECK(f.state == before);
}
} // namespace

TEST_CASE("Range path and exact execution stop at collapsed one", "[stage13][zoc]") {
    ZocFixture f(3);
    f.corridor({101, 102, 103});
    f.setTile(102, 2);
    f.hex(103).list8 = {7, 0};
    f.state.vpOwner[103] = 1;
    f.state.units[0].dugIn = true;
    for (int mp : {4, 5}) {
        INFO("initial MP=" << mp);
        f.state.units[0].mp = mp;
        const BattleState before = f.state;
        const auto range = legalMoves(f.state, 0, f.types, f.map, f.tiles, f.terrain, f.trans);
        REQUIRE(range.at(101) == 0);
        REQUIRE(range.at(102) == 3);
        CHECK(range.size() == size_t(mp == 4 ? 2 : 3));
        CHECK(range.contains(103) == (mp == 5));
        CHECK(computeMovePath(f.state, 0, f.types, f.map, f.tiles, f.terrain, f.trans, 102) == std::vector<int>{102});
        if (mp == 4) {
            CHECK(computeMovePath(f.state, 0, f.types, f.map, f.tiles, f.terrain, f.trans, 103).empty());
            const std::vector<int> tooLong{102, 103};
            UndoStack undo;
            CHECK_FALSE(previewMovePath(f.state, 0, tooLong, f.types, f.map, f.tiles, f.terrain, f.trans).result.ok);
            auto rejected = f.state;
            CHECK_FALSE(executeMovePath(rejected, 0, tooLong, {f.types, rules_test::emptyWeaponTable(), f.map, f.tiles, f.terrain, f.trans}, &undo).ok);
            CHECK(rejected == before);
            CHECK(undo.empty());
            CHECK(rejected.vpAccrued[0] == 0);
            CHECK(rejected.vpHexValue[0] == 0);
        } else {
            CHECK(range.at(103) == 4);
            CHECK(computeMovePath(f.state, 0, f.types, f.map, f.tiles, f.terrain, f.trans, 103) == std::vector<int>{102, 103});
        }
        for (const auto& [hexId, rawCost] : range) {
            if (hexId == 101) continue;
            INFO("endpoint=" << hexId);
            const std::vector<int> expected = hexId == 102 ? std::vector<int>{102} : std::vector<int>{102, 103};
            auto path = computeMovePath(f.state, 0, f.types, f.map, f.tiles, f.terrain, f.trans, hexId);
            REQUIRE(path == expected);
            const auto preview = previewMovePath(f.state, 0, path, f.types, f.map, f.tiles, f.terrain, f.trans);
            REQUIRE(preview.result.ok);
            CHECK(preview.path == expected);
            CHECK(preview.originHexId == 101);
            CHECK(preview.destinationHexId == hexId);
            CHECK(preview.terrainCost == (hexId == 102 ? 3 : 4));
            CHECK(rawCost == preview.terrainCost);
            const int remainder = mp == 5 && hexId == 102 ? 2 : 0;
            CHECK(preview.resultMp == remainder);
            CHECK(preview.executionDebit == mp - remainder);
            for (bool exact : {false, true}) {
                BattleState executed = before;
                UndoStack undo;
                const auto result = exact ? executeMovePath(executed, 0, path, {f.types, rules_test::emptyWeaponTable(), f.map, f.tiles, f.terrain, f.trans}, &undo)
                    : executeMove(executed, 0, hexId, {f.types, rules_test::emptyWeaponTable(), f.map, f.tiles, f.terrain, f.trans}, &undo);
                REQUIRE(result.ok);
                CHECK(executed.units[0].hexId == hexId);
                CHECK(executed.units[0].mp == remainder);
                CHECK(executed.units[0].movedThisHalf);
                CHECK_FALSE(executed.units[0].dugIn);
                CHECK(executed.vpOwner.at(102) == 0);
                CHECK(executed.vpOwner.at(103) == (hexId == 103 ? 0 : 1));
                CHECK(executed.vpAccrued[0] == 0);  // no move-path award (#76)
                CHECK(executed.vpHexValue[0] == 0);
                if (hexId == 103) {
                    // Union-owned with list8[0] = 7: the 'N' sync committed the move (#76, 45c736..45c784).
                    CHECK(undo.empty());
                    continue;
                }
                REQUIRE(undo.undoLast(executed));
                CHECK(undo.empty()); // exactly one entry for the whole command
                CHECK(executed == before);
            }
        }
        CHECK(f.state == before);
    }
}

TEST_CASE("ZOC first occupant owns side; any occupant projects", "[stage13][zoc]") {
    ZocFixture f;
    const int first = f.add(201, 0, 1, 0);
    const int second = f.add(201, 1, 1, 1);
    REQUIRE(f.state.unitsAt(201) == std::vector<int>{first, second});
    CHECK(isZocHex(f.state, 0, 102, f.types, f.map));
    f.state.units[size_t(second)].formation = 0;
    CHECK_FALSE(isZocHex(f.state, 0, 102, f.types, f.map));
    f.state.units[size_t(second)].unitTypeIdx = 2;
    CHECK(isZocHex(f.state, 0, 102, f.types, f.map));
    f.state.units[size_t(first)].side = 0;
    CHECK_FALSE(isZocHex(f.state, 0, 102, f.types, f.map));
    CHECK_FALSE(isZocHex(f.state, 0, 201, f.types, f.map));
    f.state.units[size_t(first)].side = 1;
    f.state.units[size_t(second)].side = 0; // later occupants inherit first's ownership
    CHECK(isZocHex(f.state, 0, 102, f.types, f.map));
    f.state.units[size_t(second)].unitTypeIdx = 0;
    CHECK_FALSE(isZocHex(f.state, 0, 102, f.types, f.map));
    CHECK(isZocHex(f.state, 0, 201, f.types, f.map)); // enemy occupation needs no ZOC
    // No-formation-change alone must not project: ZOC remains a conjunct.
    f.types.rows[0][4] = "0";
    CHECK_FALSE(isZocHex(f.state, 0, 102, f.types, f.map));
    f.types.header[5] = "Missing ZOC";
    CHECK_FALSE(isZocHex(f.state, 0, 102, f.types, f.map));
    CHECK(isZocHex(f.state, 0, 201, f.types, f.map));
}

TEST_CASE("ZOC boundary has no wrapped neighbor", "[stage13][zoc]") {
    ZocFixture f;
    const int projector = f.add(400);
    CHECK_FALSE(isZocHex(f.state, 0, 0, f.types, f.map));
    f.state.moveUnit(projector, 100);
    CHECK(isZocHex(f.state, 0, 0, f.types, f.map));
    for (int invalid : {-1, 500, 6, 99999}) CHECK_FALSE(isZocHex(f.state, 0, invalid, f.types, f.map));
    for (int side : {-1, 2}) CHECK_FALSE(isZocHex(f.state, side, 0, f.types, f.map));
}

TEST_CASE("ZOC full allotment and original origin", "[stage13][zoc]") {
    ZocFixture f;
    f.corridor({101, 102, 103, 201, 202});
    const int projector = f.add(201);
    const auto step = [&](MoveStepContext c) {
        return evaluateMoveStep(f.state, 0, f.types, f.map, f.tiles, f.terrain, f.trans, c);
    };
    const BattleState before = f.state;
    REQUIRE(isZocHex(f.state, 0, 101, f.types, f.map));
    REQUIRE(isZocHex(f.state, 0, 102, f.types, f.map));
    auto full = step({101, 102, 101, 4});
    CHECK(full.admission == MoveAdmission::open);
    CHECK(full.terrainCost == 1);
    CHECK(full.resultMp == 3);
    CHECK(step({101, 102, 101, 3}).admission == MoveAdmission::blocked);
    auto above = step({101, 102, 101, 5});
    CHECK(above.admission == MoveAdmission::open);
    CHECK(above.resultMp == 4);
    CHECK(f.state == before);
    for (int mp : {3, 4, 5}) {
        f.state.units[0].mp = mp;
        checkExecutableEndpoints(f);
    }
    f.state.units[0].mp = 4;
    f.state.moveUnit(projector, 202);
    REQUIRE(hexDistance(103, 101) == 2);
    REQUIRE(isZocHex(f.state, 0, 102, f.types, f.map));
    REQUIRE(isZocHex(f.state, 0, 103, f.types, f.map));
    CHECK(step({102, 103, 101, 4}).admission == MoveAdmission::blocked);
    CHECK(step({102, 103, 102, 4}).admission == MoveAdmission::open);
    CHECK(step({102, 103, 102, 4}).resultMp == 3);
    REQUIRE_FALSE(isZocHex(f.state, 0, 101, f.types, f.map));
    CHECK(step({101, 102, 101, 3}).resultMp == 2);
    CHECK(step({101, 102, 101, 3}).admission == MoveAdmission::open);
    CHECK(step({102, 101, 102, 3}).resultMp == 2);
    CHECK(step({102, 101, 102, 3}).admission == MoveAdmission::open);
    checkExecutableEndpoints(f);
    f.state.units[0].mp = 5;
    checkExecutableEndpoints(f);
    const std::vector<int> distant{102, 103};
    CHECK_FALSE(previewMovePath(f.state, 0, distant, f.types, f.map, f.tiles, f.terrain, f.trans).result.ok);
}

TEST_CASE("ZOC one MP checks precede debit", "[stage13][zoc]") {
    ZocFixture f(3);
    f.setTile(102, 2);
    const int projector = f.add(201);
    auto evaluate = [&](int mp) {
        return evaluateMoveStep(f.state, 0, f.types, f.map, f.tiles, f.terrain, f.trans, {101, 102, 101, mp});
    };
    CHECK(evaluate(4).admission == MoveAdmission::open);
    CHECK(evaluate(4).terrainCost == 3);
    CHECK(evaluate(4).resultMp == 0);
    const std::vector<int> path{102};
    const auto preview = previewMovePath(f.state, 0, path, f.types, f.map, f.tiles, f.terrain, f.trans);
    REQUIRE(preview.result.ok);
    CHECK(preview.terrainCost == 3);
    CHECK(preview.executionDebit == 4);
    CHECK(preview.resultMp == 0);
    CHECK(evaluate(1).admission == MoveAdmission::blocked);
    // Keep cost payable so the full-MP refusal cannot hide behind affordability.
    f.setTile(102, 1);
    CHECK(evaluate(1).admission == MoveAdmission::blocked);
    for (const std::string value : {"", "bad", "4junk", "4.5", "0", "-1", "999999999999"}) {
        INFO("invalid configured MP=" << value);
        f.types.rows[0][2] = value;
        CHECK_FALSE(configuredUnitFullMp(f.state.units[0], f.types));
        CHECK(evaluate(4).admission == MoveAdmission::blocked);
    }
    f.types.rows[0][2] = "4";
    CHECK(configuredUnitFullMp(f.state.units[0], f.types) == 4);
    f.types.header[2] = "Missing MP";
    CHECK_FALSE(configuredUnitFullMp(f.state.units[0], f.types));
    CHECK(evaluate(4).admission == MoveAdmission::blocked);
    f.state.moveUnit(projector, 400);
    CHECK(evaluate(1).admission == MoveAdmission::open);
    CHECK(evaluate(1).terrainCost == 1);
    CHECK(evaluate(1).resultMp == 0);
    CHECK(evaluate(0).admission == MoveAdmission::blocked);
    auto unit = f.state.units[0];
    unit.unitTypeIdx = -1;
    CHECK_FALSE(configuredUnitFullMp(unit, f.types));
    unit.unitTypeIdx = 99;
    CHECK_FALSE(configuredUnitFullMp(unit, f.types));
}

TEST_CASE("Ordinary ZOC does not gate retreat displacement", "[stage13][zoc]") {
    ZocFixture f;
    f.corridor({101, 102, 201});
    f.state.units[0].mp = 3;
    f.state.units[0].attackedFromDir.fill(true);
    f.add(201);
    const auto before = f.state;
    const std::vector<int> path{102};
    CHECK_FALSE(previewMovePath(f.state, 0, path, f.types, f.map, f.tiles, f.terrain, f.trans).result.ok);
    CHECK(findRetreatHex(f.state, 0, 201, {f.types, SpreadTable{}, f.map, f.tiles, f.terrain, f.trans}) == 102);
    CHECK(f.state == before);
    rules_test::resolveRetreat(f.state, 0, 201, {f.types, SpreadTable{}, f.map, f.tiles, f.terrain, f.trans});
    CHECK(f.state.units[0].hexId == 102);
    CHECK(f.state.units[0].mp == 3);
    CHECK(f.state.units[0].attackedFromDir == std::array<bool, 6>{});
}

TEST_CASE("ZOC missing projector data and invalid stack indices are safe", "[stage13][zoc]") {
    ZocFixture f;
    const int first = f.add(201, 1, 1, 1);
    SECTION("missing Form Change still permits formation one only") {
        f.types.header[4] = "Missing Form Change";
        CHECK(isZocHex(f.state, 0, 102, f.types, f.map));
        f.state.units[size_t(first)].formation = 0;
        CHECK_FALSE(isZocHex(f.state, 0, 102, f.types, f.map));
    }
    SECTION("missing projector row") {
        f.state.units[size_t(first)].unitTypeIdx = 20;
        CHECK_FALSE(isZocHex(f.state, 0, 102, f.types, f.map));
        CHECK(isZocHex(f.state, 0, 201, f.types, f.map));
    }
    SECTION("invalid first index prevents stack projection") {
        // Public units can be stale relative to the index after malformed input.
        f.state.units.pop_back();
        CHECK_FALSE(isZocHex(f.state, 0, 102, f.types, f.map));
        CHECK_FALSE(isZocHex(f.state, 0, 201, f.types, f.map));
    }
    SECTION("invalid later index is skipped without hiding a later valid projector") {
        f.state.units[size_t(first)].unitTypeIdx = 0;
        const int lastValid = f.add(201);
        const int invalid = f.add(201);
        REQUIRE(f.state.applyHexOrder(201, {first, invalid, lastValid}));
        f.state.units.pop_back();
        CHECK(isZocHex(f.state, 0, 102, f.types, f.map));
    }
}

TEST_CASE("Exact movement rejects malformed commands without undo or VP writes", "[stage13][zoc]") {
    ZocFixture f;
    const std::vector<std::vector<int>> badPaths{{}, {103}, {102, 101}, {102, 103, 102}, {-1}, {500}};
    UndoStack undo;
    // Existing history must survive a rejected command as well as empty history.
    UndoEntry prior;
    prior.unitIdx = 0; prior.before = f.state.units[0];
    undo.push(prior);
    const BattleState before = f.state;
    for (const auto& path : badPaths) {
        CHECK_FALSE(executeMovePath(f.state, 0, path, {f.types, rules_test::emptyWeaponTable(), f.map, f.tiles, f.terrain, f.trans}, &undo).ok);
        CHECK(f.state == before);
        CHECK_FALSE(undo.empty());
    }
    REQUIRE(undo.undoLast(f.state));
    CHECK(undo.empty());
    CHECK(f.state == before);
    const std::vector<int> path{102};
    for (int idx : {-1, 99}) {
        CHECK(legalMoves(f.state, idx, f.types, f.map, f.tiles, f.terrain, f.trans).empty());
        CHECK(computeMovePath(f.state, idx, f.types, f.map, f.tiles, f.terrain, f.trans, 102).empty());
        CHECK_FALSE(executeMovePath(f.state, idx, path, {f.types, rules_test::emptyWeaponTable(), f.map, f.tiles, f.terrain, f.trans}, &undo).ok);
        CHECK(evaluateMoveStep(f.state, idx, f.types, f.map, f.tiles, f.terrain, f.trans, {101,102,101,4}).admission == MoveAdmission::blocked);
    }
    for (const MoveStepContext c : {MoveStepContext{-1,102,101,4}, {101,500,101,4}, {101,102,-1,4},
                                     {101,102,101,-1}, {101,103,101,4}}) {
        CHECK(evaluateMoveStep(f.state, 0, f.types, f.map, f.tiles, f.terrain, f.trans, c).admission == MoveAdmission::blocked);
    }
    for (int defect = 0; defect < 6; ++defect) {
        f.state = before;
        auto& u = f.state.units[0];
        switch (defect) {
            case 0: u.men = 0; break;
            case 1: u.arrivalTurn = 1; break;
            case 2: u.hexId = 99999; break;
            case 3: u.hexId = 500; break;
            case 4: u.mp = -1; break;
            case 5: u.outcomeCode = 2; break;
        }
        const auto invalid = f.state;
        CHECK(legalMoves(f.state, 0, f.types, f.map, f.tiles, f.terrain, f.trans).empty());
        const auto result = executeMovePath(f.state, 0, path, {f.types, rules_test::emptyWeaponTable(), f.map, f.tiles, f.terrain, f.trans}, &undo);
        CHECK_FALSE(result.ok);
        if (defect == 5) CHECK(result.reason == kRoutedMoveRefusal);
        CHECK(f.state == invalid);
        CHECK(undo.empty());
    }
}

TEST_CASE("Exact path honors supplied route and transit admission", "[stage13][zoc]") {
    ZocFixture f;
    f.corridor({101, 102, 103, 202});
    f.state.units[0].mp = 6;
    const int occupant = f.add(102, 0, 0); // incompatible Stack1: transit only
    const std::vector<int> transitEnd{102};
    CHECK_FALSE(previewMovePath(f.state, 0, transitEnd, f.types, f.map, f.tiles, f.terrain, f.trans).result.ok);
    const std::vector<int> supplied{102, 103, 202};
    const auto before = f.state;
    auto preview = previewMovePath(f.state, 0, supplied, f.types, f.map, f.tiles, f.terrain, f.trans);
    REQUIRE(preview.result.ok);
    CHECK(preview.terrainCost == 3);
    CHECK(preview.executionDebit == 3);
    CHECK(preview.resultMp == 3);
    CHECK(preview.path == supplied);
    CHECK(legalMoves(f.state, 0, f.types, f.map, f.tiles, f.terrain, f.trans).count(102) == 0);
    CHECK(computeMovePath(f.state, 0, f.types, f.map, f.tiles, f.terrain, f.trans, 202) == std::vector<int>{102, 202});
    UndoStack undo;
    REQUIRE(executeMovePath(f.state, 0, supplied, {f.types, rules_test::emptyWeaponTable(), f.map, f.tiles, f.terrain, f.trans}, &undo).ok);
    CHECK(f.state.units[0].mp == 3); // exact supplied three steps, not cheaper two
    CHECK(f.state.vpOwner.at(103) == 0);
    CHECK(f.state.unitsAt(102) == std::vector<int>{occupant});
    REQUIRE(undo.undoLast(f.state));
    CHECK(f.state == before);
    f.add(102, 2, 0); // cap two blocks even transit
    CHECK_FALSE(previewMovePath(f.state, 0, supplied, f.types, f.map, f.tiles, f.terrain, f.trans).result.ok);
    f.state = before;
    f.state.units[size_t(occupant)].side = 1;
    CHECK_FALSE(previewMovePath(f.state, 0, supplied, f.types, f.map, f.tiles, f.terrain, f.trans).result.ok);
}

TEST_CASE("Undo reorders even an unrelated stack by roster index", "[stack101]") {
    ZocFixture f;
    const int first = f.add(404);
    const int arrived = f.add(404);
    std::swap(f.state.units[first].rosterIndex, f.state.units[arrived].rosterIndex);
    REQUIRE(f.state.unitsAt(404) == std::vector<int>{first, arrived});
    UndoStack undo;
    const RuleTables tables{f.types, rules_test::emptyWeaponTable(), f.map, f.tiles, f.terrain, f.trans};
    REQUIRE(executeMovePath(f.state, 0, std::vector<int>{102}, tables, &undo).ok);
    CHECK(f.state.unitsAt(404).front() == first);
    REQUIRE(undo.undoLast(f.state));
    CHECK(f.state.unitsAt(404) == std::vector<int>{arrived, first});
    CHECK(f.state.hasValidUnitIndex());
}

TEST_CASE("Movement preserves ordered origin stack on undo and validates terrain", "[stage13][zoc]") {
    ZocFixture f;
    f.add(101, 0, 0);
    const auto before = f.state;
    CHECK(evaluateMoveStep(f.state, 0, f.types, f.map, f.tiles, f.terrain, f.trans,
                           {102,101,101,4}).admission == MoveAdmission::transitOnly);
    f.types.rows[0][3] = "2";
    f.types.rows[1][3] = "1";
    f.state.units[1].unitTypeIdx = 1;
    CHECK(evaluateMoveStep(f.state, 0, f.types, f.map, f.tiles, f.terrain, f.trans,
                           {102,101,101,4}).admission == MoveAdmission::open);
    f.state = before;
    const std::vector<int> path{102};
    UndoStack undo;
    REQUIRE(executeMovePath(f.state, 0, path, {f.types, rules_test::emptyWeaponTable(), f.map, f.tiles, f.terrain, f.trans}, &undo).ok);
    CHECK(f.state.unitsAt(101) == std::vector<int>{1});
    REQUIRE(undo.undoLast(f.state));
    CHECK(f.state.unitsAt(101) == std::vector<int>{0,1});
    CHECK(f.state == before);
    f.setTile(102, 999);
    CHECK_FALSE(previewMovePath(f.state, 0, path, f.types, f.map, f.tiles, f.terrain, f.trans).result.ok);
    for (int cost : {0, -1, 20}) {
        ZocFixture invalid(cost);
        invalid.setTile(102, 2);
        CHECK(evaluateMoveStep(invalid.state, 0, invalid.types, invalid.map, invalid.tiles, invalid.terrain,
                               invalid.trans, {101,102,101,30}).admission == MoveAdmission::blocked);
    }
}

// ---- Stage 45: 0044a670 and the order tails' MP write (stage45-pins-unit-cycling.md Q10, Q11) ----

namespace {
RuleTables tablesOf(const ZocFixture& f, const SpreadTable& weapons = rules_test::emptyWeaponTable()) {
    return {f.types, weapons, f.map, f.tiles, f.terrain, f.trans};
}
bool canAct(ZocFixture& f, int mp) {
    f.state.units[0].mp = mp;
    return unitCanStillAct(f.state, 0, tablesOf(f));
}
}  // namespace

TEST_CASE("0044a670: a unit with no MP can do nothing; one with MP and nothing in reach cannot either",
          "[stage45][tail]") {
    ZocFixture f(/*move2=*/1, /*form=*/0, /*attack=*/0);
    f.corridor({101});  // every neighbour unresolved
    CHECK_FALSE(canAct(f, 0));
    CHECK_FALSE(canAct(f, 4));
    f.corridor({101, 102});
    CHECK_FALSE(canAct(f, 0));  // MP 0 returns before any cost is read
    CHECK(canAct(f, 4));
}

TEST_CASE("0044a670: the Attack and Form costs on the unit's own hex count when they lie in 1..MP",
          "[stage45][tail]") {
    SECTION("Attack (+0x18)") {
        ZocFixture f(1, /*form=*/0, /*attack=*/3);
        f.corridor({101});
        CHECK(canAct(f, 3));
        CHECK_FALSE(canAct(f, 2));
    }
    SECTION("Form (+0x14), with no Form Change capability test") {
        ZocFixture f(1, /*form=*/3, /*attack=*/0);
        f.corridor({101});
        f.state.units[0].unitTypeIdx = 2;  // "Form Change" 0
        f.state.units[0].formation = 0;
        CHECK(canAct(f, 3));
        CHECK_FALSE(canAct(f, 2));
    }
}

TEST_CASE("0044a670: the Attack cost carries the hex's .TMD term for the unit's own weapon Range",
          "[stage45][tail]") {
    ZocFixture f(1, /*form=*/0, /*attack=*/1);
    f.corridor({101});
    f.map.terrainMods = {TerrainMod{{0, 0, 2, 0, 0}}};  // Attack +2, for a Range 0 weapon only (00414bc0)
    f.hex(101).terrModIdx = 0;
    f.state.units[0].mp = 2;
    SpreadTable weapons;
    weapons.header = {"ID", "Range"};
    weapons.rows = {{"1", "0"}, {"2", "5"}};
    f.state.units[0].weaponIdx = 0;
    CHECK_FALSE(unitCanStillAct(f.state, 0, tablesOf(f, weapons)));  // 1 + 2 > MP 2
    f.state.units[0].weaponIdx = 1;
    CHECK(unitCanStillAct(f.state, 0, tablesOf(f, weapons)));        // no term: 1 <= 2
}

TEST_CASE("0044a670: a neighbour counts when the step onto it costs 1..MP (00414e30: terrain, climb, enemy)",
          "[stage45][tail]") {
    ZocFixture f(/*move2=*/3, /*form=*/0, /*attack=*/0);
    f.corridor({101, 102});
    f.setTile(102, 2);  // Move 3
    CHECK(canAct(f, 3));
    CHECK_FALSE(canAct(f, 2));
    f.hex(102).elevGrid = 1;  // the climb adds the rise
    CHECK_FALSE(canAct(f, 3));
    CHECK(canAct(f, 4));
    f.add(102);  // an enemy on it: 00414e30 zeroes the cost
    CHECK_FALSE(canAct(f, 4));
}

TEST_CASE("0044a670 prices neighbouring hexes even when the unit cannot enter", "[tail][engineer87]") {
    ZocFixture f(/*move2=*/1, /*form=*/0, /*attack=*/0);
    f.corridor({101, 102});
    int neighbor = 102;
    SECTION("routed unit") { f.state.units[0].outcomeCode = kOutcomeRouted; }
    SECTION("odd column at row zero") {
        neighbor = 100;
        f.corridor({101, neighbor});
    }
    SECTION("full friendly stack") {
        f.add(102, 1, 0);
        f.add(102, 1, 0);
    }
    CHECK(canAct(f, 2));
    CHECK_FALSE(legalMoves(f.state, 0, f.types, f.map, f.tiles, f.terrain, f.trans).count(neighbor));
}

TEST_CASE("the order tails zero the leftover MP of a unit that can do nothing more, and only then",
          "[stage45][tail]") {
    ZocFixture f(/*move2=*/3, /*form=*/0, /*attack=*/0);
    f.corridor({101, 102});
    f.setTile(102, 2);
    f.state.units[0].mp = 3;
    BattleState before = f.state;
    CHECK_FALSE(closeUnitOrder(f.state, 0, tablesOf(f)));  // the step is affordable
    CHECK(f.state == before);
    f.state.units[0].mp = 2;
    before = f.state;
    CHECK(closeUnitOrder(f.state, 0, tablesOf(f)));
    CHECK(f.state.units[0].mp == 0);
    f.state.units[0].mp = 2;
    CHECK(f.state == before);  // nothing but the MP
    f.state.units[0].mp = 0;
    CHECK(closeUnitOrder(f.state, 0, tablesOf(f)));  // already at 0: spent
}
