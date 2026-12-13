#include <catch2/catch_test_macros.hpp>

#include <array>
#include <string>
#include <vector>

#include "rules/board_exit.h"
#include "rules/movement.h"
#include "rules/rng.h"
#include "rules/turn.h"
#include "rules_test_util.h"
#include "shell/battle_restore.h"
#include "shell/save_file.h"

// #76, the board exit: the offer test of 0045c1e0 (45c960..45c9d1) and the 'E' handler 0044cfa0.
// re/export/stage38-evidence/pins-vp.md §6.

using namespace cwg2;
using cwg2::rules_test::hexRef;
using cwg2::rules_test::makeSet;
using cwg2::rules_test::makeUnit;

namespace {

// UNITTYPE with the ZOC column (+0x50) on: 9001 projects in any formation (Form Change 0, 45d860).
SpreadTable zocUnitTypes() {
    SpreadTable t;
    t.header = {"ID", "MP", "class", "Stack", "ZOC", "Form Change"};
    t.rows = {{"9001", "5", "1", "1", "1", "0"}};
    return t;
}

// A 10x10 grass map whose hex `exitHex` is the Confederate supply hex (field 18 {1, 0}) with list8
// `pair`; Confederate units at each of `confed`, Union units at each of `unionHexes`.
struct ExitFixture {
    SpreadTable types = zocUnitTypes();
    SpreadTable weapons = rules_test::emptyWeaponTable();
    TileInfoTable tiles = rules_test::makeUniformTileInfo();
    TerrFxTable terrain = rules_test::makeUniformTerrFx();
    TransFxTable trans = rules_test::makeUniformTransFx();
    ScenarioSet set;
    BattleState state;

    ExitFixture(int exitHex, std::array<int, 2> pair, std::vector<int> confed, std::vector<int> unionHexes = {}) {
        std::vector<UnitRecord> units;
        for (int hex : confed) units.push_back(makeUnit(int(units.size()) + 1, 0, hex, 0, 9001, 10, 100, 100));
        for (int hex : unionHexes) units.push_back(makeUnit(int(units.size()) + 1, 1, hex, 0, 9001, 10, 100, 100));
        set = makeSet(units, types);
        set.map = rules_test::makeUniformMap(10, 10);
        hexRef(set.map, exitHex).list8 = {pair[0], pair[1]};
        hexRef(set.map, exitHex).list18 = {1, 0};
        state = buildBattleState(set);
    }
    RuleTables tables() const { return {types, weapons, set.map, tiles, terrain, trans}; }
    // An executed move of unit `idx` to `dest`, then the offer for it.
    std::optional<int> moveAndOffer(int idx, int dest) {
        const std::vector<int> path =
            computeMovePath(state, idx, types, set.map, tiles, terrain, trans, dest);
        REQUIRE_FALSE(path.empty());
        REQUIRE(executeMovePath(state, idx, path, tables(), nullptr).ok);
        return boardExitOffer(state, idx, path, tables());
    }
};

}  // namespace

TEST_CASE("Board exit restores roster order on a different hex", "[stack101]") {
    ExitFixture f(202, {10, 0}, {101, 303, 202});
    f.state.moveUnit(0, 303);
    REQUIRE(f.state.unitsAt(303) == std::vector<int>{1, 0});
    applyBoardExit(f.state, 2, f.set.map, nullptr);
    CHECK(f.state.unitsAt(303) == std::vector<int>{0, 1});
    CHECK(f.state.hasValidUnitIndex());
}

TEST_CASE("#76 the exit is offered on the mover's own supply hex for its live list8[side]", "[stage38-c]") {
    ExitFixture f(/*exitHex=*/303, {40, 25}, {301});
    CHECK(f.moveAndOffer(0, 303) == 40);  // side 0's value, not side 1's 25

    SECTION("the live value, not the map's (melee and drift rewrite list8)") {
        ExitFixture g(303, {40, 25}, {301});
        g.state.setVpPair(303, {55, 25});
        CHECK(g.moveAndOffer(0, 303) == 55);
    }
    SECTION("a negative value is offered (45c9b0 tests != 0)") {
        ExitFixture g(303, {-30, 0}, {301});
        CHECK(g.moveAndOffer(0, 303) == -30);
    }
}

TEST_CASE("#76 exit gates: list8[side], the side's supply flag, an active mover", "[stage38-c]") {
    SECTION("list8[side] == 0, though the other side's slot is set") {
        ExitFixture f(303, {0, 25}, {301});
        CHECK_FALSE(f.moveAndOffer(0, 303));
    }
    SECTION("the hex is the other side's supply hex") {
        ExitFixture f(303, {40, 25}, {301});
        hexRef(f.set.map, 303).list18 = {0, 1};
        CHECK_FALSE(f.moveAndOffer(0, 303));
    }
    SECTION("the mover does not stand on the destination (45c975)") {
        ExitFixture f(303, {40, 25}, {301});
        CHECK_FALSE(boardExitOffer(f.state, 0, std::vector<int>{302, 303}, f.tables()));
    }
    SECTION("the mover's +0xac is not 0 (retreated, 1)") {
        ExitFixture f(303, {40, 25}, {301});
        f.state.units[0].outcomeCode = 1;
        CHECK_FALSE(f.moveAndOffer(0, 303));
    }
}

TEST_CASE("#76 only the destination step asks: a VP supply hex passed through gives nothing", "[stage38-c]") {
    ExitFixture f(/*exitHex=*/302, {40, 0}, {301});
    // 301 -> 303 steps through 302 (same column).
    const std::vector<int> path = computeMovePath(f.state, 0, f.types, f.set.map, f.tiles, f.terrain, f.trans, 303);
    REQUIRE(path == std::vector<int>{302, 303});
    REQUIRE(executeMovePath(f.state, 0, path, f.tables(), nullptr).ok);
    CHECK_FALSE(boardExitOffer(f.state, 0, path, f.tables()));
    CHECK(f.state.vpAccrued == std::array<int, 2>{0, 0});
    CHECK(f.moveAndOffer(0, 302) == 40);  // stopping on it asks
}

TEST_CASE("#76 no ZOC stop: every move that lands on the exit hex is offered", "[stage38-c]") {
    // Union 9001 at 505 projects ZOC onto its neighbours 504, 506, 404, 405, 604, 605 (odd column). The
    // flag 45c7c0 / 45c960 read is always 0 (45c6ef / 45c88d, 45d0ee; pins-vp.md §6.1, corrected).
    {
        ExitFixture f(605, {40, 0}, {705}, {505});
        for (int hex : {605, 604})
            REQUIRE(isZocHex(f.state, 0, hex, f.types, f.set.map));
        for (int hex : {705, 704, 703})
            REQUIRE_FALSE(isZocHex(f.state, 0, hex, f.types, f.set.map));
    }
    const auto offerAfterMove = [](int origin, int dest) {
        ExitFixture f(dest, {40, 0}, {origin}, {505});
        return f.moveAndOffer(0, dest);
    };
    CHECK(offerAfterMove(604, 605) == 40);  // ZOC into a ZOC exit hex, at full MP
    CHECK(offerAfterMove(705, 605) == 40);  // into a ZOC exit hex
    CHECK(offerAfterMove(703, 605) == 40);  // two steps, the last into ZOC
    CHECK(offerAfterMove(605, 705) == 40);  // out of ZOC onto the exit hex

    // The flag's one live effect, a ZOC-to-ZOC step refused below full MP (45c584..45c5a9), is the move
    // preview's: the direct step is not executed, so nothing is offered for it.
    ExitFixture f(605, {40, 0}, {604}, {505});
    f.state.units[0].mp = 4;  // below UNITTYPE MP 5 (evaluateMoveStep's both-ZOC gate)
    CHECK_FALSE(executeMovePath(f.state, 0, std::vector<int>{605}, f.tables(), nullptr).ok);
    CHECK(f.state.units[0].hexId == 604);
}

TEST_CASE("#76 'E' adds the live value to both accumulators, not pts_from_VPs, and deletes the unit", "[stage38-c]") {
    for (const int value : {40, -30}) {
        INFO("list8 = " << value);
        ExitFixture f(303, {value, 25}, {301, 707});
        f.state.vpOwner[303] = 0;  // already held: no 'N' sync commits the move (movement_flow.cpp)
        f.state.vpAccrued = f.state.vpHexValue = {200, 100};  // the .SCF VP= seed
        f.state.vpFromHexes = {7, 3};
        const LossTotals losses = f.state.losses;
        const std::array<int, 2> pool = f.state.supplyPool;
        UndoStack undo;
        REQUIRE(executeMove(f.state, 0, 303, f.tables(), &undo).ok);
        REQUIRE_FALSE(undo.empty());
        REQUIRE(boardExitOffer(f.state, 0, std::vector<int>{302, 303}, f.tables()) == value);

        const BoardExitResult r = applyBoardExit(f.state, 0, f.set.map, &undo);
        CHECK(r.vp == value);
        CHECK(f.state.vpAccrued == std::array<int, 2>{200 + value, 100});
        CHECK(f.state.vpHexValue == std::array<int, 2>{200 + value, 100});
        CHECK(f.state.vpFromHexes == std::array<int, 2>{7, 3});
        // 0046c670: gone from the roster and the board; 0044cfa0 writes no loss tally and 00494750 no pool.
        const BattleUnit& u = f.state.units[0];
        CHECK(u.outcomeCode == kOutcomeExited);
        CHECK(kOutcomeExited < 0);  // +0xac holds any count >= 0 (the 48cd74 quirk); no collision
        CHECK(u.men == 0);
        CHECK(f.state.removedFromRoster(u));
        CHECK_FALSE(BattleState::occupiesBoard(u));
        CHECK(f.state.unitsAt(303).empty());
        CHECK(f.state.hasValidUnitIndex());
        CHECK(f.state.losses == losses);  // the report's casualty rows read LossTotals alone
        CHECK(f.state.supplyPool == pool);
        CHECK_FALSE(r.sideEliminated);  // 707 is still there
        // 'E' is non-undoable and commits the pending snapshot: the move before it cannot be undone.
        CHECK(undo.empty());
        CHECK_FALSE(undo.undoLast(f.state));
        CHECK(f.state.units[0].hexId == 303);
    }
}

TEST_CASE("#172 the exit keeps the men that left for the battle-end write-back; men still read 0",
          "[stage41]") {
    ExitFixture f(303, {40, 0}, {303, 304});
    f.state.units[0].men = 87;
    REQUIRE(f.state.units[0].menAtRemoval == -1);
    applyBoardExit(f.state, 0, f.set.map, nullptr);
    CHECK(f.state.units[0].menAtRemoval == 87);
    CHECK(f.state.units[0].men == 0);
    CHECK(f.state.units[1].menAtRemoval == -1);  // only the exiting unit
}

TEST_CASE("#76 an exit that empties the side reports it; a reinforcement still due keeps the side", "[stage38-c]") {
    ExitFixture f(303, {40, 0}, {303}, {707});
    CHECK(applyBoardExit(f.state, 0, f.set.map, nullptr).sideEliminated);
    CHECK_FALSE(sideHasLivingUnits(f.state, 0));

    ExitFixture g(303, {40, 0}, {303}, {707});
    BattleUnit due = g.state.units[0];
    due.arrivalTurn = 3;
    g.state.pendingReinforcements.push_back(due);
    CHECK_FALSE(applyBoardExit(g.state, 0, g.set.map, nullptr).sideEliminated);
}

TEST_CASE("#76 an exited unit survives the native save and restore off the board", "[stage38-c][save]") {
    ExitFixture f(303, {40, 0}, {303, 707}, {909});
    f.set.info.firstPlayer = 0;
    applyBoardExit(f.state, 0, f.set.map, nullptr);
    SaveGame save;
    save.version = kSaveFormatVersion;
    save.scenarioStem = "BULL1";
    save.displayName = "EXIT";
    save.state = f.state;
    save.rngState = StdRng(1).serializeState();
    save.aiRngState = StdRng(2).serializeState();
    std::string err;
    const auto parsed = parseSaveText(writeSaveText(save), &err);
    INFO(err);
    REQUIRE(parsed);
    CHECK(parsed->state.units[0].outcomeCode == kOutcomeExited);
    const RestoredBattle restored = restoreBattle(*parsed, f.set, f.tiles);
    const BattleState& st = restored.model.state;
    CHECK(st == f.state);
    CHECK(st.units[0].outcomeCode == kOutcomeExited);
    CHECK(st.units[0].men == 0);
    CHECK(st.removedFromRoster(st.units[0]));
    CHECK(st.unitsAt(303).empty());
}
