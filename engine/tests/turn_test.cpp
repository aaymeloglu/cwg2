// Tests for rules/turn.h (Stage 6 Task 7): TurnController::endHalf's pinned
// ordering (end-half/flip/turn-counter+schedule/start-half), MP/fired
// resets, reinforcement arrival (due test, 004dca30 admission, the 00474650
// fallback, retry) via BattleState::addUnit, and isNight's turn_schedule
// reuse. Field-mapping/citation discipline mirrors battle_state_test.cpp.
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <vector>

#include "gamedata/game_set.h"
#include "gamedata/roster.h"
#include "gamedata/scenario.h"
#include "rules/battle_state.h"
#include "rules/combat.h"
#include "rules/movement.h"
#include "rules/turn.h"
#include "rules_test_util.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::rules_test::makeSet;
using cwg2::rules_test::makeUnit;
using cwg2::rules_test::TempDir;
using cwg2::rules_test::writeTextFile;
using cwg2::rules_test::fleeTerrain;
using cwg2::rules_test::hexRef;
using cwg2::rules_test::makeUniformMap;
using cwg2::rules_test::makeUniformTerrFx;
using cwg2::rules_test::makeUniformTileInfo;
using cwg2::rules_test::makeUniformTransFx;

namespace {

// UNITTYPE.TXT with a real "MP" column (spread.md/udt.md col 3): id 9001 ->
// MP 12 (this file's Confederate test units), id 9002 -> MP 7 (Union's).
// Distinct values so a test can tell "refreshed from the type table" apart
// from "left at whatever buildBattleState originally seeded".
SpreadTable makeUnitTypes() {
    SpreadTable t;
    t.header = {"ID", "MP", "Class"};
    t.rows = {{"9001", "12", "1"}, {"9002", "7", "1"}};
    return t;
}

// UNITTYPE.TXT with a real "Stack" column too (Stage 7 Wave 5 Task S,
// movement.h's own unitStackOf/stackPairAllowed citation): id 9001
// (Infantry, Stack 1), 9002 (Cavalry, Stack 1, this file's existing Union
// type -- reused here rather than adding a THIRD land-arm row), 9006
// (Artillery, Stack 2). Real corpus ids/values (this task's own UNITTYPE.TXT
// read), same rationale as movement_test.cpp's makeStackUnitTypes().
// Every row is Class 1 so makeUniformTerrFx resolves its Move column: arrival admission (004dca30
// flag 0, #78) refuses unresolved terrain.
SpreadTable makeStackUnitTypes() {
    SpreadTable t;
    t.header = {"ID", "MP", "Stack", "Class"};
    t.rows = {{"9001", "12", "1", "1"}, {"9002", "7", "1", "1"}, {"9006", "12", "2", "1"}};
    return t;
}

// endHalf's rule tables: a uniform Grass map (12x12, so every hex these tests use is inside
// 00475620's area) and the shared uniform terrain tables. A test that needs other terrain edits its
// own copy.
struct TurnTerrain {
    ScenarioMap map = makeUniformMap(12, 12);
    TileInfoTable tileInfo = makeUniformTileInfo();
    TerrFxTable terrFx = makeUniformTerrFx();
    TransFxTable transFx = makeUniformTransFx();
    SpreadTable weapons = cwg2::rules_test::idOnlyTable();
    RuleTables view(const SpreadTable& unitTypes) const { return {unitTypes, weapons, map, tileInfo, terrFx, transFx}; }
};
RuleTables turnTables(const SpreadTable& unitTypes) {
    static const TurnTerrain terrain;
    return terrain.view(unitTypes);
}

// The six 00474650 neighbours of `hexId` resolve no terrain (u2 0), so the arrival fallback (#78)
// finds nothing there.
void blockNeighbours(ScenarioMap& map, int hexId) {
    const auto [col, row] = hexColRow(hexId);
    for (const auto& [c, r] : hexNeighbors(col, row)) hexRef(map, hexIdOf(c, r)).u2 = 0;
}

}  // namespace

TEST_CASE("closeHalf decays only the ending roster's history before the flip", "[history42]") {
    const SpreadTable unitTypes = makeUnitTypes();
    for (const auto& [before, after] : {std::pair{0, 0}, {1, 0}, {-3, 0}, {25, 21}, {-26, -18}, {100, 84}}) {
        CAPTURE(before);
        BattleState st = buildBattleState(makeSet({makeUnit(1000, 0, 101, 0, 9001),
                                                   makeUnit(1001, 0, 202, 0, 9001),
                                                   makeUnit(2000, 1, 303, 0, 9002)}, unitTypes));
        st.units[0].historyStat = before;
        st.units[0].stat9 = 63;
        st.units[1].historyStat = 10;
        st.units[1].outcomeCode = kOutcomeRemoved;
        st.units[2].historyStat = -50;
        TurnController::closeHalf(st, turnTables(unitTypes), true);
        CHECK(st.units[0].historyStat == after);
        CHECK(st.units[0].stat9 == 63);
        CHECK(st.units[1].historyStat == 10);
        CHECK(st.units[2].historyStat == -50);
        TurnController::startNextHalf(st, turnTables(unitTypes), {});
        TurnController::closeHalf(st, turnTables(unitTypes), false);
        CHECK(st.units[0].historyStat == after);
        CHECK(st.units[2].historyStat == -42);
    }
}

TEST_CASE("endHalf flips currentSide without advancing the turn on the first half's end") {
    const SpreadTable unitTypes = makeUnitTypes();
    ScenarioSet set = makeSet({}, unitTypes);
    BattleState st = buildBattleState(set);
    REQUIRE(st.currentSide == 0);
    REQUIRE(st.turn == 1);

    const EndHalfResult r = TurnController::endHalf(st, turnTables(unitTypes), /*dayHalf=*/false);
    CHECK(st.currentSide == 1);
    CHECK(st.turn == 1);  // unchanged -- the 0x3a0->0x3a1 branch doesn't bump it
    CHECK_FALSE(r.turnAdvanced);
}

TEST_CASE("endHalf increments the turn counter and flags turnAdvanced only on the 0x3a1->0x3a0 transition") {
    const SpreadTable unitTypes = makeUnitTypes();
    ScenarioSet set = makeSet({}, unitTypes);
    BattleState st = buildBattleState(set);

    TurnController::endHalf(st, turnTables(unitTypes), /*dayHalf=*/false);  // Confederate ends -> Union begins
    REQUIRE(st.currentSide == 1);
    REQUIRE(st.turn == 1);

    const EndHalfResult r = TurnController::endHalf(st, turnTables(unitTypes), /*dayHalf=*/false);  // Union ends -> Confederate begins
    CHECK(st.currentSide == 0);
    CHECK(st.turn == 2);
    CHECK(r.turnAdvanced);
}

TEST_CASE("buildBattleState seeds currentSide/firstPlayer from the scenario's first_player (Union opener)") {
    // Antietam and many others open Union (first_player=1). buildBattleState
    // must seed currentSide from ScenarioInfo::firstPlayer, not default to 0.
    const SpreadTable unitTypes = makeUnitTypes();
    ScenarioSet set = makeSet({}, unitTypes);
    set.info.firstPlayer = 1;  // Union opens
    BattleState st = buildBattleState(set);
    CHECK(st.firstPlayer == 1);
    CHECK(st.currentSide == 1);  // Union plays the FIRST half, not side 0
}

TEST_CASE("endHalf: when Union opens (firstPlayer=1) the turn rolls over on side 0's (second) half, not side 1's") {
    // Mirror of the Confederate-opener turn-advance test: with Union opening,
    // the first half is side 1's and the SECOND half is side 0's, so turn++
    // must fire when side 0's half ends -- keyed off firstPlayer, not a
    // hardcoded "endingSide == 1".
    const SpreadTable unitTypes = makeUnitTypes();
    ScenarioSet set = makeSet({}, unitTypes);
    set.info.firstPlayer = 1;
    BattleState st = buildBattleState(set);
    REQUIRE(st.currentSide == 1);
    REQUIRE(st.turn == 1);

    // First half (Union) ends -> Confederate's second half begins, turn stays 1.
    const EndHalfResult r1 = TurnController::endHalf(st, turnTables(unitTypes), /*dayHalf=*/false);
    CHECK(st.currentSide == 0);
    CHECK(st.turn == 1);
    CHECK_FALSE(r1.turnAdvanced);

    // Second half (Confederate) ends -> Union's first half of turn 2 begins.
    const EndHalfResult r2 = TurnController::endHalf(st, turnTables(unitTypes), /*dayHalf=*/false);
    CHECK(st.currentSide == 1);
    CHECK(st.turn == 2);
    CHECK(r2.turnAdvanced);
}

// 004c0970 has no side test (#62): both sides' fired flags and MP reset at every half start.
// movedThisHalf is port bookkeeping and stays scoped to the starting side.
TEST_CASE("endHalf resets fired + refreshes MP from UNITTYPE.TXT's MP column for both sides") {
    const SpreadTable unitTypes = makeUnitTypes();
    ScenarioSet set = makeSet(
        {
            makeUnit(/*id=*/1000, /*side=*/0, /*hexId=*/101, /*arrivalTurn=*/0, /*unitTypeId=*/9001,
                    /*movePoints=*/3),
            makeUnit(/*id=*/2000, /*side=*/1, /*hexId=*/303, /*arrivalTurn=*/0, /*unitTypeId=*/9002,
                    /*movePoints=*/3),
        },
        unitTypes);
    BattleState st = buildBattleState(set);
    REQUIRE(st.units.size() == 2);
    st.units[0].fired = true;  // Confederate, side 0
    st.units[0].mp = 0;        // spent this half
    st.units[0].movedThisHalf = true;
    st.units[1].fired = true;  // Union, side 1 -- not acting yet
    st.units[1].mp = 0;
    st.units[1].movedThisHalf = true;

    TurnController::endHalf(st, turnTables(unitTypes), /*dayHalf=*/false);  // Confederate ends -> Union's half starts
    CHECK(st.units[1].fired == false);  // Union: reset
    CHECK(st.units[1].mp == 7);         // Union: refreshed from unit type 9002's MP col
    CHECK(st.units[1].movedThisHalf == false);
    CHECK(st.units[0].fired == false);  // Confederate: reset too (no side test)
    CHECK(st.units[0].mp == 12);        // refreshed from unit type 9001's MP col
    CHECK(st.units[0].movedThisHalf == true);  // port bookkeeping: starting side only
}

TEST_CASE("endHalf places a due reinforcement for the starting side at its own stored hex") {
    const SpreadTable unitTypes = makeUnitTypes();
    ScenarioSet set = makeSet(
        {makeUnit(/*id=*/2001, /*side=*/1, /*hexId=*/404, /*arrivalTurn=*/1, /*unitTypeId=*/9002)}, unitTypes);
    BattleState st = buildBattleState(set);
    REQUIRE(st.units.empty());
    REQUIRE(st.pendingReinforcements.size() == 1);

    const EndHalfResult r = TurnController::endHalf(st, turnTables(unitTypes), /*dayHalf=*/false);  // Union's half starts, turn stays 1
    REQUIRE(st.pendingReinforcements.empty());
    REQUIRE(st.units.size() == 1);
    CHECK(st.units[0].hexId == 404);
    CHECK(st.units[0].side == 1);
    CHECK(st.units[0].arrivalTurn == 0);  // zeroed on arrival (udt.md field 12's own
                                          // citation) -- findFirstPlayerUnit's
                                          // eligibility gate depends on this
    REQUIRE(r.arrivals.size() == 1);
    CHECK(r.arrivals[0].stateIndex == 0);
    CHECK(st.unitsAt(404) == std::vector<int>{0});  // addUnit kept unitsAt coherent
}

TEST_CASE("an arriving reinforcement takes its hex's ownership, with no VP (004c0320 -> 00412950, #63)") {
    const SpreadTable unitTypes = makeUnitTypes();
    ScenarioSet set = makeSet(
        {makeUnit(/*id=*/2001, /*side=*/1, /*hexId=*/404, /*arrivalTurn=*/1, /*unitTypeId=*/9002)}, unitTypes);
    BattleState st = buildBattleState(set);
    st.vpOwner[404] = 0;  // a Confederate unit passed through the entry hex
    TurnController::endHalf(st, turnTables(unitTypes), /*dayHalf=*/false);
    REQUIRE(st.units.size() == 1);
    CHECK(st.vpOwner.at(404) == 1);
    CHECK(st.vpAccrued == std::array<int, 2>{0, 0});
}

TEST_CASE("endHalf leaves a not-yet-due reinforcement pending, for either side") {
    // NOTE: a (side=0, arrivalTurn=1) unit is NOT a "wrong side" case for the
    // FIRST endHalf() call any more -- the ending-side pass (below) checks
    // exactly that (side, turn) pair. Both units here use arrivalTurn=2 so
    // neither the ending-side nor the new-side pass matches this call.
    const SpreadTable unitTypes = makeUnitTypes();
    ScenarioSet set = makeSet(
        {
            makeUnit(2001, /*side=*/1, 404, /*arrivalTurn=*/2, 9002),
            makeUnit(1001, /*side=*/0, 505, /*arrivalTurn=*/2, 9001),
        },
        unitTypes);
    BattleState st = buildBattleState(set);
    REQUIRE(st.pendingReinforcements.size() == 2);

    // Confederate's half ends (ending-side pass, side 0 @ turn 1 -- neither
    // due) -> Union's half starts (new-side pass, side 1 @ turn 1 --
    // neither due).
    const EndHalfResult r = TurnController::endHalf(st, turnTables(unitTypes), /*dayHalf=*/false);
    CHECK(st.pendingReinforcements.size() == 2);  // neither is due yet
    CHECK(r.endingSideArrivals.empty());
    CHECK(r.arrivals.empty());
    CHECK(st.units.empty());
}

TEST_CASE("endHalf's ending-side pass places a due reinforcement for the ENDING side, "
         "and surfaces it in endingSideArrivals (separate from arrivals)") {
    // ui.tsv:404 (004c0070): state_ArriveReinforcements(g_CurrentPlayer,
    // g_CurrentTurn, <unread 3rd arg>) runs for the ENDING side BEFORE the
    // flip -- a second chance for a reinforcement blocked at this side's own
    // half-start (same turn) to arrive before control passes to the other
    // side. Round-3 spec review: genuinely modal-worthy (the earlier
    // "silent by design" reading is REFUTED -- rules/turn.h's own
    // citation), so it's surfaced in its OWN result field, kept separate
    // from `arrivals` (the new side's own start-half placements) so
    // BattleScreen can show the two as distinct modals in the right order.
    const SpreadTable unitTypes = makeUnitTypes();
    ScenarioSet set = makeSet(
        {makeUnit(/*id=*/1001, /*side=*/0, /*hexId=*/505, /*arrivalTurn=*/1, /*unitTypeId=*/9001)},
        unitTypes);
    BattleState st = buildBattleState(set);
    REQUIRE(st.units.empty());
    REQUIRE(st.pendingReinforcements.size() == 1);
    REQUIRE(st.currentSide == 0);
    REQUIRE(st.turn == 1);

    const EndHalfResult r = TurnController::endHalf(st, turnTables(unitTypes), /*dayHalf=*/false);  // Confederate's half ends
    // Placed by the ENDING-side pass (Confederate) -- turn was still 1
    // (pre-flip, pre-increment) when it ran, matching the unit's own
    // arrivalTurn.
    REQUIRE(st.pendingReinforcements.empty());
    REQUIRE(st.units.size() == 1);
    CHECK(st.units[0].side == 0);
    CHECK(st.units[0].hexId == 505);
    CHECK(st.units[0].arrivalTurn == 0);  // zeroed on arrival, same as any other placement
    REQUIRE(r.endingSideArrivals.size() == 1);
    CHECK(r.endingSideArrivals[0].stateIndex == 0);
    // `arrivals` stays empty: this unit belongs to the side that just
    // finished, not the new side (Union) starting this half.
    CHECK(r.arrivals.empty());
}

TEST_CASE("endHalf's ending-side pass retries a reinforcement blocked at this side's own "
         "half-start, once the blocking hex frees up mid-half (Task 8's moveUnit seam)") {
    // Turn 1's OPENING half never runs an arrival pass at all (bypassed by
    // battle_screen.cpp's own enter(), which calls beginHalfModalSequence
    // directly with an EndHalfResult{} rather than TurnController::endHalf)
    // -- so side 0's earliest REAL half-start pass through endHalf() is
    // turn 2's, reached via TWO endHalf() calls. This fixture therefore uses
    // arrivalTurn=2 (not 1) to land the "blocked at half-start" moment on a
    // half-start pass endHalf() genuinely runs, matching the pointer
    // comment this test replaces (cross-referenced from movement_test.cpp's
    // own executeMove/undo tests, which exercise the SAME BattleState::
    // moveUnit seam this fixture uses as its "a unit moved off the hex"
    // stand-in -- pulling in movement.cpp's full TileInfo/TerrFx/ScenarioMap
    // machinery here just to relocate one unit would be scope creep for a
    // TurnController-focused test file).
    const SpreadTable unitTypes = makeUnitTypes();
    ScenarioSet set = makeSet(
        {
            makeUnit(1000, /*side=*/0, /*hexId=*/707, /*arrivalTurn=*/0, 9001),  // at-start occupant #1
            makeUnit(1001, /*side=*/0, /*hexId=*/707, /*arrivalTurn=*/0, 9001),  // at-start occupant #2, hex full
            makeUnit(1002, /*side=*/0, /*hexId=*/707, /*arrivalTurn=*/2, 9001),  // due turn 2, same (full) hex
        },
        unitTypes);
    BattleState st = buildBattleState(set);
    REQUIRE(st.units.size() == 2);
    REQUIRE(st.pendingReinforcements.size() == 1);
    TurnTerrain terrain;
    blockNeighbours(terrain.map, 707);  // no 00474650 fallback hex either (#78)
    const RuleTables tables = terrain.view(unitTypes);

    // Half 1: Confederate (turn 1) ends -> Union begins, turn stays 1.
    // Neither pass touches this side-0/turn-2 unit (wrong side, wrong turn).
    TurnController::endHalf(st, tables, /*dayHalf=*/false);
    REQUIRE(st.pendingReinforcements.size() == 1);

    // Half 2: Union ends -> Confederate begins, turn advances to 2. The
    // NEW-side (Confederate) start-half pass now matches this unit's
    // (side=0, arrivalTurn=2) -- but hex 707 is STILL full (both at-start
    // occupants haven't moved yet), so it's deferred again, matching
    // gameplay.md's "try again later" framing.
    const EndHalfResult r2 = TurnController::endHalf(st, tables, /*dayHalf=*/false);
    REQUIRE(st.turn == 2);
    CHECK(r2.arrivals.empty());
    REQUIRE(st.pendingReinforcements.size() == 1);
    REQUIRE(st.units.size() == 2);

    // Mid-half: one of hex 707's occupants moves off (Task 8's
    // BattleState::moveUnit -- the mutation seam movement.cpp's executeMove
    // itself calls; using it directly here keeps this fixture scoped to
    // TurnController, not the full movement/terrain machinery).
    st.moveUnit(0, /*toHexId=*/808);
    REQUIRE(st.unitsAt(707).size() == 1);

    // Half 3: Confederate (turn 2) ends -> Union begins, turn stays 2. The
    // ENDING-side (Confederate) pass retries at the SAME turn value (2) the
    // unit is due -- hex 707 now has room, so this time it's placed. This
    // is the exact "blocked at half-start, frees mid-half, placed by the
    // ending-side retry pass" scenario Task 7's turn.h citation and Task 8's
    // own brief both point at.
    const EndHalfResult r3 = TurnController::endHalf(st, tables, /*dayHalf=*/false);
    CHECK(st.pendingReinforcements.empty());
    REQUIRE(r3.endingSideArrivals.size() == 1);
    CHECK(st.units[size_t(r3.endingSideArrivals[0].stateIndex)].hexId == 707);
    CHECK(st.units[size_t(r3.endingSideArrivals[0].stateIndex)].side == 0);
    CHECK(st.unitsAt(707).size() == 2);  // the retried arrival plus occupant #2
}

TEST_CASE("a due reinforcement whose stored hex is full arrives on the first admitting 00474650 neighbour "
          "[RE 004c0320, #78]") {
    const SpreadTable unitTypes = makeUnitTypes();
    ScenarioSet set = makeSet(
        {
            makeUnit(2000, /*side=*/1, 707, /*arrivalTurn=*/0, 9002),  // at-start occupant #1
            makeUnit(2003, /*side=*/1, 707, /*arrivalTurn=*/0, 9002),  // at-start occupant #2, hex full
            makeUnit(2001, /*side=*/1, 707, /*arrivalTurn=*/1, 9002),  // due turn 1, same (full) hex
        },
        unitTypes);
    BattleState st = buildBattleState(set);
    REQUIRE(st.units.size() == 2);
    REQUIRE(st.pendingReinforcements.size() == 1);

    const EndHalfResult r = TurnController::endHalf(st, turnTables(unitTypes), /*dayHalf=*/false);  // Union's half starts
    CHECK(st.pendingReinforcements.empty());
    REQUIRE(r.arrivals.size() == 1);
    // Odd column 7: 00474650 k = 0 is (7, 6).
    CHECK(st.units[size_t(r.arrivals[0].stateIndex)].hexId == 706);
    CHECK(st.unitsAt(706).size() == 1);
}

TEST_CASE("two reinforcements due on one hex in the same pass: the first is placed before the second is "
          "tested [RE 004c0320, #78]") {
    // Both Stack 1: the first takes 707, so the second sees one occupant, fails the stack pair and
    // falls back to k = 0, (7, 6).
    const SpreadTable unitTypes = makeStackUnitTypes();
    ScenarioSet set = makeSet(
        {makeUnit(2001, /*side=*/1, 707, /*arrivalTurn=*/1, 9002), makeUnit(2002, /*side=*/1, 707, 1, 9002)},
        unitTypes);
    BattleState st = buildBattleState(set);
    const EndHalfResult r = TurnController::endHalf(st, turnTables(unitTypes), /*dayHalf=*/false);
    REQUIRE(r.arrivals.size() == 2);
    CHECK(st.units[size_t(r.arrivals[0].stateIndex)].hexId == 707);
    CHECK(st.units[size_t(r.arrivals[1].stateIndex)].hexId == 706);
}

TEST_CASE("the fallback walks 00474650's k order and skips hexes off the original map [RE 004c0320, #78]") {
    // Last column (11 of 12) is outside 00475620's area. Odd column 11, row 5: k = 0..3 are (11, 4),
    // (12, 4), (12, 5), (11, 6) -- all off the original map -- and k = 4 is (10, 5).
    const SpreadTable unitTypes = makeUnitTypes();
    ScenarioSet set = makeSet({makeUnit(2001, /*side=*/1, 1105, /*arrivalTurn=*/1, 9002)}, unitTypes);
    BattleState st = buildBattleState(set);
    const EndHalfResult r = TurnController::endHalf(st, turnTables(unitTypes), /*dayHalf=*/false);
    REQUIRE(r.arrivals.size() == 1);
    CHECK(st.units[size_t(r.arrivals[0].stateIndex)].hexId == 1005);
}

TEST_CASE("a reinforcement no hex admits stays pending and arrives at a later turn once room opens "
          "(+0x98 <= turn) [RE 004c0320, #78]") {
    const SpreadTable unitTypes = makeUnitTypes();
    ScenarioSet set = makeSet(
        {
            makeUnit(2000, /*side=*/1, 707, /*arrivalTurn=*/0, 9002),
            makeUnit(2003, /*side=*/1, 707, /*arrivalTurn=*/0, 9002),
            makeUnit(2001, /*side=*/1, 707, /*arrivalTurn=*/1, 9002),  // due turn 1
        },
        unitTypes);
    BattleState st = buildBattleState(set);
    TurnTerrain terrain;
    blockNeighbours(terrain.map, 707);
    const RuleTables tables = terrain.view(unitTypes);

    TurnController::endHalf(st, tables, /*dayHalf=*/false);  // Union's half starts, turn 1: blocked
    CHECK(st.units.size() == 2);
    REQUIRE(st.pendingReinforcements.size() == 1);
    CHECK(st.pendingReinforcements[0].arrivalTurn == 1);  // kept, not zeroed
    TurnController::endHalf(st, tables, /*dayHalf=*/false);  // Union ends (turn 1), Confederate's turn 2 begins
    REQUIRE(st.turn == 2);
    CHECK(st.pendingReinforcements.size() == 1);

    st.moveUnit(0, /*toHexId=*/303);
    TurnController::endHalf(st, tables, /*dayHalf=*/false);  // Union's half of turn 2: 1 <= 2, and 707 has room
    CHECK(st.pendingReinforcements.empty());
    CHECK(st.unitsAt(707).size() == 2);
}

TEST_CASE("arrival admission reads the Move column at formation 0, and the unit keeps its formation "
          "[RE 004c0320 +0xb0, 00415680 flag 0, #78]") {
    const SpreadTable unitTypes = makeUnitTypes();
    // {id, class, formation, Move, Flee}
    SECTION("Move in range at formation 0 admits a formation-1 unit whose own row would refuse") {
        TurnTerrain terrain;
        terrain.terrFx = fleeTerrain({{1, 1, 0, /*Move=*/1, /*Flee=*/0}, {1, 1, 1, /*Move=*/0, /*Flee=*/0}});
        ScenarioSet set = makeSet({makeUnit(2001, /*side=*/1, 404, /*arrivalTurn=*/1, 9002)}, unitTypes);
        BattleState st = buildBattleState(set);
        REQUIRE(st.pendingReinforcements.size() == 1);
        st.pendingReinforcements[0].formation = 1;
        const EndHalfResult r = TurnController::endHalf(st, terrain.view(unitTypes), /*dayHalf=*/false);
        REQUIRE(r.arrivals.size() == 1);
        CHECK(st.units[0].hexId == 404);
        CHECK(st.units[0].formation == 1);  // restored after the tests
    }
    SECTION("Flee alone does not admit: no hex admits, the unit stays pending") {
        TurnTerrain terrain;
        terrain.terrFx = fleeTerrain({{1, 1, 0, /*Move=*/0, /*Flee=*/3}, {1, 1, 1, /*Move=*/0, /*Flee=*/3}});
        ScenarioSet set = makeSet({makeUnit(2001, /*side=*/1, 404, /*arrivalTurn=*/1, 9002)}, unitTypes);
        BattleState st = buildBattleState(set);
        const EndHalfResult r = TurnController::endHalf(st, terrain.view(unitTypes), /*dayHalf=*/false);
        CHECK(r.arrivals.empty());
        CHECK(st.pendingReinforcements.size() == 1);
    }
}

TEST_CASE("endHalf moves a due reinforcement off a stored hex holding a Stack-incompatible "
          "friendly occupant, even though occupancy is only 1 -- [RE FUN_004dca30] + owner "
          "ruling, orders.md §5c's own citation that state_ArriveReinforcements calls "
          "FUN_004dca30 directly") {
    const SpreadTable unitTypes = makeStackUnitTypes();
    ScenarioSet set = makeSet(
        {
            makeUnit(2000, /*side=*/1, 707, /*arrivalTurn=*/0, /*unitTypeId=*/9002),  // Cavalry, at-start (Stack 1)
            makeUnit(2001, /*side=*/1, 707, /*arrivalTurn=*/1, /*unitTypeId=*/9001),  // Infantry, due turn 1 (Stack 1)
        },
        unitTypes);
    BattleState st = buildBattleState(set);
    REQUIRE(st.units.size() == 1);
    REQUIRE(st.pendingReinforcements.size() == 1);

    const EndHalfResult r = TurnController::endHalf(st, turnTables(unitTypes), /*dayHalf=*/false);  // Union's half starts, turn 1
    // Stack 1 == 1 refuses the stored hex; the 00474650 fallback (#78) takes k = 0, (7, 6).
    REQUIRE(r.arrivals.size() == 1);
    CHECK(st.units[size_t(r.arrivals[0].stateIndex)].hexId == 706);
    CHECK(st.unitsAt(707).size() == 1);
}

TEST_CASE("endHalf places a due reinforcement onto a hex holding a Stack-COMPATIBLE friendly "
          "occupant (1 vs 2), even though occupancy is already 1 -- [RE FUN_004dca30]") {
    const SpreadTable unitTypes = makeStackUnitTypes();
    ScenarioSet set = makeSet(
        {
            makeUnit(2000, /*side=*/1, 707, /*arrivalTurn=*/0, /*unitTypeId=*/9002),  // Cavalry, at-start (Stack 1)
            makeUnit(2001, /*side=*/1, 707, /*arrivalTurn=*/1, /*unitTypeId=*/9006),  // Artillery, due turn 1 (Stack 2)
        },
        unitTypes);
    BattleState st = buildBattleState(set);
    REQUIRE(st.units.size() == 1);
    REQUIRE(st.pendingReinforcements.size() == 1);

    const EndHalfResult r = TurnController::endHalf(st, turnTables(unitTypes), /*dayHalf=*/false);  // Union's half starts, turn 1
    CHECK(st.pendingReinforcements.empty());
    REQUIRE(st.units.size() == 2);
    REQUIRE(r.arrivals.size() == 1);
    CHECK(st.units[size_t(r.arrivals[0].stateIndex)].hexId == 707);
    CHECK(st.unitsAt(707).size() == 2);
}

TEST_CASE("BattleState::addUnit keeps units and unitsAt in lockstep") {
    const SpreadTable unitTypes = makeUnitTypes();
    ScenarioSet set = makeSet({}, unitTypes);
    BattleState st = buildBattleState(set);

    BattleUnit u;
    u.hexId = 909;
    u.men = 50;
    u.side = 0;
    const int idx = st.addUnit(u);
    CHECK(idx == 0);
    REQUIRE(st.units.size() == 1);
    CHECK(st.units[0].hexId == 909);
    CHECK(st.unitsAt(909) == std::vector<int>{0});

    BattleUnit u2;
    u2.hexId = 909;
    u2.men = 50;
    const int idx2 = st.addUnit(u2);
    CHECK(idx2 == 1);
    CHECK(st.unitsAt(909) == (std::vector<int>{0, 1}));
}

// --- isNight -----------------------------------------------------------

TEST_CASE("TurnController::isNight reuses turn_schedule's turn->index rotation") {
    TempDir dir{"turn_isnight"};
    fs::create_directories(dir / "SPREAD");
    // 3 rows: index 0 day, index 1 day, index 2 night.
    writeTextFile(dir / "SPREAD" / "TURNTIME.TXT", "7:00\t0\r\n10:00\t0\r\n20:00\t1\r\n");
    GameDataPaths paths{dir.path()};

    ScenarioInfo info;
    info.firstTurn.hour = 1;  // starts on the "10:00" (day) row

    BattleState st;
    st.turn = 1;
    CHECK_FALSE(TurnController::isNight(paths, info, st));  // index 1: day
    st.turn = 2;
    CHECK(TurnController::isNight(paths, info, st));  // index 2: night
    st.turn = 3;
    CHECK_FALSE(TurnController::isNight(paths, info, st));  // index (1+2)%3=0: day, wraps
}

// --- dayPhaseBonus (Stage 9 Task 11) ------------------------------------

TEST_CASE("TurnController::dayPhaseBonus reuses the SAME turn->index rotation isNight does, "
          "but reads the full 0/4/2 day/night/dawn-dusk boost instead of the binary flag") {
    TempDir dir{"turn_dayphasebonus"};
    fs::create_directories(dir / "SPREAD");
    // 4 rows: index 0 day (col1=0), index 1 night (col1=1), index 2 dawn
    // (col1=2), index 3 dusk (col1=3) -- one row per turnScheduleDamageBoost
    // arm (gamedata/turn_schedule.h/.cpp) so every branch is distinguished.
    writeTextFile(dir / "SPREAD" / "TURNTIME.TXT", "7:00\t0\r\n10:00\t1\r\n13:00\t2\r\n16:00\t3\r\n");
    GameDataPaths paths{dir.path()};

    ScenarioInfo info;
    info.firstTurn.hour = 0;  // starts on the day row

    BattleState st;
    st.turn = 1;
    CHECK(TurnController::dayPhaseBonus(paths, info, st) == 0);  // index 0: day
    st.turn = 2;
    CHECK(TurnController::dayPhaseBonus(paths, info, st) == 4);  // index 1: night
    st.turn = 3;
    CHECK(TurnController::dayPhaseBonus(paths, info, st) == 2);  // index 2: dawn
    st.turn = 4;
    CHECK(TurnController::dayPhaseBonus(paths, info, st) == 2);  // index 3: dusk
    st.turn = 5;
    CHECK(TurnController::dayPhaseBonus(paths, info, st) == 0);  // index (0+4)%4=0: day, wraps
}

// ---- Stage 6 Task 12: end conditions (state_CheckBattleEnd port) ----

namespace {

// Two placed units, one per side (ids/hexes distinct) -- the minimal state
// checkBattleEnd's living-unit scan needs.
BattleState twoSideState(const SpreadTable& unitTypes) {
    ScenarioSet set = makeSet({makeUnit(1000, /*side=*/0, /*hexId=*/100, 0, 9001),
                               makeUnit(2000, /*side=*/1, /*hexId=*/200, 0, 9002)},
                              unitTypes);
    return buildBattleState(set);
}

}  // namespace

TEST_CASE("checkBattleEnd: own side eliminated is tested first -> over, enemy wins") {
    const SpreadTable unitTypes = makeUnitTypes();
    BattleState st = twoSideState(unitTypes);
    st.currentSide = 0;
    st.units[0].men = 0;  // Confederate (the side whose half is ending) wiped out

    const BattleEndResult r = TurnController::checkBattleEnd(st, /*totalTurns=*/48);
    CHECK(r.over);
    CHECK(r.reason == BattleEndReason::kOwnEliminated);
    CHECK(r.winningSide == 1);
}

TEST_CASE("checkBattleEnd: own-elimination outranks enemy-elimination when both sides are wiped") {
    const SpreadTable unitTypes = makeUnitTypes();
    BattleState st = twoSideState(unitTypes);
    st.currentSide = 0;
    st.units[0].men = 0;
    st.units[1].men = 0;
    const BattleEndResult r = TurnController::checkBattleEnd(st, 48);
    CHECK(r.reason == BattleEndReason::kOwnEliminated);  // own checked before enemy
}

TEST_CASE("checkBattleEnd: enemy eliminated -> over, current side wins") {
    const SpreadTable unitTypes = makeUnitTypes();
    BattleState st = twoSideState(unitTypes);
    st.currentSide = 0;
    st.units[1].men = 0;  // Union wiped out, Confederate alive
    REQUIRE(st.pendingReinforcements.empty());  // nothing pending -> genuinely eliminated

    const BattleEndResult r = TurnController::checkBattleEnd(st, 48);
    CHECK(r.over);
    CHECK(r.reason == BattleEndReason::kEnemyEliminated);
    CHECK(r.winningSide == 0);
}

// sideHasLivingUnits scans BOTH state.units and state.pendingReinforcements
// (turn.cpp) -- the port of FUN_004c08b0's full-roster status!=3 scan, split
// across the two vectors buildBattleState separates the roster into. A side
// with a reinforcement still due is NOT eliminated even if its on-board units
// are all dead.
TEST_CASE("checkBattleEnd: a side whose on-board units are dead but has a pending reinforcement is NOT eliminated") {
    const SpreadTable unitTypes = makeUnitTypes();
    ScenarioSet set = makeSet(
        {makeUnit(/*id=*/1000, /*side=*/0, /*hexId=*/100, /*arrivalTurn=*/0, /*unitTypeId=*/9001),
         makeUnit(/*id=*/2000, /*side=*/1, /*hexId=*/200, /*arrivalTurn=*/0, /*unitTypeId=*/9002),
         makeUnit(/*id=*/2001, /*side=*/1, /*hexId=*/300, /*arrivalTurn=*/2, /*unitTypeId=*/9002)},
        unitTypes);
    BattleState st = buildBattleState(set);
    REQUIRE(st.pendingReinforcements.size() == 1);  // side 1's reinforcement, due turn 2
    st.currentSide = 0;
    st.units[1].men = 0;  // side 1's only ON-BOARD unit is wiped out...

    // ...but its pending reinforcement (men > 0) keeps it in the battle.
    const BattleEndResult r = TurnController::checkBattleEnd(st, /*totalTurns=*/48);
    CHECK_FALSE(r.over);
}

TEST_CASE("checkBattleEnd: a side with no living on-board unit AND no pending reinforcement is eliminated") {
    const SpreadTable unitTypes = makeUnitTypes();
    BattleState st = twoSideState(unitTypes);  // no reinforcements built
    st.currentSide = 0;
    st.units[1].men = 0;  // side 1 fully gone, nothing pending
    REQUIRE(st.pendingReinforcements.empty());

    const BattleEndResult r = TurnController::checkBattleEnd(st, 48);
    CHECK(r.over);
    CHECK(r.reason == BattleEndReason::kEnemyEliminated);
    CHECK(r.winningSide == 0);
}

TEST_CASE("checkBattleEnd: turn limit fires ONLY on the second half at turn == total exactly") {
    const SpreadTable unitTypes = makeUnitTypes();
    BattleState st = twoSideState(unitTypes);  // both sides alive throughout

    // First half (Confederate opens = side 0) never turn-limits, even at the
    // last turn -- the original gates on g_IsSecondHalfOfTurn == 1.
    st.currentSide = 0;
    st.turn = 48;
    CHECK_FALSE(TurnController::checkBattleEnd(st, 48).over);

    // Second half, but not yet the final turn.
    st.currentSide = 1;
    st.turn = 47;
    CHECK_FALSE(TurnController::checkBattleEnd(st, 48).over);

    // Second half AND turn == total -> over, no decisive winner (VP-graded).
    st.currentSide = 1;
    st.turn = 48;
    const BattleEndResult r = TurnController::checkBattleEnd(st, 48);
    CHECK(r.over);
    CHECK(r.reason == BattleEndReason::kTurnLimit);
    CHECK(r.winningSide == -1);

    // Faithful to the original's exact `!=` early-out (over only when EQUAL):
    // overshooting the total does not fire it. Harmless in normal play, where
    // the check runs every half so turn == total always lands exactly.
    st.turn = 49;
    CHECK_FALSE(TurnController::checkBattleEnd(st, 48).over);
}

TEST_CASE("checkBattleEnd: with Union opening (firstPlayer=1) the turn limit fires on side 0's (second) half, not side 1's") {
    // The turn-limit re-key: "second half" is !firstPlayer's, so when Union
    // opens (firstPlayer=1) the final half is side 0's. Mutation-sensitive:
    // the check must NOT fire on side 1's half (the FIRST half) even at the
    // last turn, and MUST fire on side 0's half at turn == total.
    const SpreadTable unitTypes = makeUnitTypes();
    BattleState st = twoSideState(unitTypes);  // both sides alive throughout
    st.firstPlayer = 1;

    // Side 1 (Union) is now the FIRST half -- must never turn-limit, even at
    // the last turn. (This is exactly the half a firstPlayer=0 build WOULD
    // end on -- so this asserts the re-key, not just the old side==1 test.)
    st.currentSide = 1;
    st.turn = 48;
    CHECK_FALSE(TurnController::checkBattleEnd(st, 48).over);

    // Side 0 (Confederate) is the SECOND half -- but not yet the final turn.
    st.currentSide = 0;
    st.turn = 47;
    CHECK_FALSE(TurnController::checkBattleEnd(st, 48).over);

    // Side 0's half AND turn == total -> over, no decisive winner (VP-graded).
    st.currentSide = 0;
    st.turn = 48;
    const BattleEndResult r = TurnController::checkBattleEnd(st, 48);
    CHECK(r.over);
    CHECK(r.reason == BattleEndReason::kTurnLimit);
    CHECK(r.winningSide == -1);
}

TEST_CASE("checkBattleEnd: a huge VP lead never ends the battle (NO VP sudden-death)") {
    const SpreadTable unitTypes = makeUnitTypes();
    BattleState st = twoSideState(unitTypes);  // both alive, turn 1
    st.vpAccrued = {9999, 0};
    st.vpHexValue = {9999, 0};
    CHECK_FALSE(TurnController::checkBattleEnd(st, 48).over);
}

// ---- Stage 6 Task 12: victory grading (campaign_ComputeBattleOutcome port) ----

TEST_CASE("computeBattleOutcome: the five tiers by Confederate/Union VP ratio") {
    // side 0 (Confederate): ratio = confVp / unionVp, no early finish.
    auto grade = [](int conf, int un) {
        return computeBattleOutcome({conf, un}, /*side=*/0, /*currentTurn=*/48, /*totalTurns=*/48,
                                    EarlyFinish::kNotEarly);
    };
    CHECK(grade(100, 10).tier == 1);   // 10.0  > 4.0
    CHECK(grade(100, 40).tier == 2);   // 2.5   > 2.0
    CHECK(grade(100, 100).tier == 3);  // 1.0   draw band
    CHECK(grade(100, 300).tier == 4);  // 0.333 in [0.25,0.5)
    CHECK(grade(10, 100).tier == 5);   // 0.1   < 0.25

    CHECK(grade(100, 10).label == "Major Victory");
    CHECK(grade(100, 40).label == "Minor Victory");
    CHECK(grade(100, 100).label == "Draw");
    CHECK(grade(100, 300).label == "Minor Defeat");
    CHECK(grade(10, 100).label == "Major Defeat");
}

TEST_CASE("computeBattleOutcome: exact threshold boundaries (draw band [0.5,2.0] inclusive)") {
    auto tier = [](int conf, int un) {
        return computeBattleOutcome({conf, un}, 0, 48, 48, EarlyFinish::kNotEarly).tier;
    };
    CHECK(tier(40, 10) == 2);  // ratio 4.0 exactly -> NOT > 4.0, > 2.0 -> tier 2
    CHECK(tier(20, 10) == 3);  // ratio 2.0 exactly -> NOT > 2.0, >= 0.5 -> tier 3 (draw)
    CHECK(tier(10, 20) == 3);  // ratio 0.5 exactly -> >= 0.5 -> tier 3 (draw)
    CHECK(tier(5, 20) == 4);   // ratio 0.25 exactly -> < 0.5, >= 0.25 -> tier 4
}

TEST_CASE("computeBattleOutcome: the VP floor-of-1 clamp (0 VP each -> draw, not a divide-by-zero)") {
    const BattleGrade o = computeBattleOutcome({0, 0}, 0, 48, 48, EarlyFinish::kNotEarly);
    CHECK(o.tier == 3);  // max(0,1)/max(0,1) == 1.0
    CHECK(o.category == OutcomeCategory::kDraw);
}

TEST_CASE("computeBattleOutcome: verbatim headlines incl. the live-pinned Confederate Major Defeat") {
    // side 0, ratio 0.1 -> tier 5 -> the exact string gameplay.md captured.
    CHECK(computeBattleOutcome({10, 100}, 0, 48, 48, EarlyFinish::kNotEarly).headline ==
          "The Confederacy has suffered a Major Defeat");
    // A Confederate win uses the "A %s for the ... player" template.
    CHECK(computeBattleOutcome({100, 10}, 0, 48, 48, EarlyFinish::kNotEarly).headline ==
          "A Major Victory for the Confederate player");
    // A draw is its own template (id 233).
    CHECK(computeBattleOutcome({100, 100}, 0, 48, 48, EarlyFinish::kNotEarly).headline == "A Draw");
}

TEST_CASE("computeBattleOutcome: side 1 (Union) is the exact mirror of side 0") {
    // The same battle (Confederate 10, Union 100) is a Major Defeat for the
    // Confederate and a Major Victory for the Union -- symmetric thresholds.
    const BattleGrade confed = computeBattleOutcome({10, 100}, 0, 48, 48, EarlyFinish::kNotEarly);
    const BattleGrade unionO = computeBattleOutcome({10, 100}, 1, 48, 48, EarlyFinish::kNotEarly);
    CHECK(confed.tier == 5);
    CHECK(unionO.tier == 1);
    CHECK(unionO.headline == "A Major Victory for the Union player");
    // And a Union major defeat prints the Union template (id 687).
    CHECK(computeBattleOutcome({100, 10}, 1, 48, 48, EarlyFinish::kNotEarly).headline ==
          "The Union has suffered a Major Defeat");
}

TEST_CASE("computeBattleOutcome: the early-finish +/-1 nudge, gated and clamped") {
    // Base: ratio 2.5 -> tier 2, finished early (turn 5 of 48).
    CHECK(computeBattleOutcome({100, 40}, 0, 5, 48, EarlyFinish::kFavorsSide).tier == 1);   // improves
    CHECK(computeBattleOutcome({100, 40}, 0, 5, 48, EarlyFinish::kFavorsEnemy).tier == 3);  // worsens
    CHECK(computeBattleOutcome({100, 40}, 0, 5, 48, EarlyFinish::kNotEarly).tier == 2);     // no change

    // Gate: NOT early (turn 47 of 48; 47 < 47 is false) -> no nudge applied.
    CHECK(computeBattleOutcome({100, 40}, 0, 47, 48, EarlyFinish::kFavorsSide).tier == 2);

    // Clamp: a tier-1 outcome favoured further stays 1; a tier-5 outcome
    // worsened further stays 5.
    CHECK(computeBattleOutcome({100, 10}, 0, 5, 48, EarlyFinish::kFavorsSide).tier == 1);
    CHECK(computeBattleOutcome({10, 100}, 0, 5, 48, EarlyFinish::kFavorsEnemy).tier == 5);
}

// #211: 00430da0 takes the early-finish direction from 00475680(0), then 00475680(1) (430e94, 430ea1):
// side 0 if it has a roster record, else side 1, else neither. earlyFinishDirection asks it of
// sideHasLivingUnits. pins-early-finish.md §1, §3, §8.
TEST_CASE("earlyFinishDirection: both rosters empty gives no nudge and no scaling, whichever side is current "
          "[RE 00430da0 430e94..430ec8, #211]") {
    const SpreadTable unitTypes = makeUnitTypes();
    for (int current = 0; current < 2; ++current) {
        INFO("current side " << current);
        BattleState st = twoSideState(unitTypes);
        st.currentSide = current;
        st.units[0].men = 0;
        st.units[1].men = 0;
        st.turn = 6;  // of 15: early
        // checkBattleEnd still names the non-acting side; the direction does not follow it.
        const BattleEndResult end = TurnController::checkBattleEnd(st, 15);
        REQUIRE(end.reason == BattleEndReason::kOwnEliminated);
        REQUIRE(end.winningSide == 1 - current);
        for (int side = 0; side < 2; ++side) {
            INFO("graded side " << side);
            const EarlyFinish ef = earlyFinishDirection(st, side);
            CHECK(ef == EarlyFinish::kNotEarly);
            // pins-early-finish.md §3's worked example: VP 300 to 200 is a Draw, and stays one.
            const std::array<int, 2> vp = side == 0 ? std::array<int, 2>{300, 200} : std::array<int, 2>{200, 300};
            CHECK(computeBattleOutcome(vp, side, st.turn, 15, ef).tier == 3);
            BattleState settled = st;
            settled.losses.weaponCostCaptured = {1000, 1000};
            settled.supplyPool = {7, 9};
            settleCapturedWeapons(settled, side, 15, ef);
            CHECK(settled.losses.weaponCostCaptured == std::array<int, 2>{1007, 1009});  // unscaled, pool added
        }
    }
}

TEST_CASE("earlyFinishDirection: one side wiped favours the survivor, whichever side is current "
          "[RE 00430da0 430e94..430ec8, #211]") {
    const SpreadTable unitTypes = makeUnitTypes();
    for (int wiped = 0; wiped < 2; ++wiped) {
        for (int current = 0; current < 2; ++current) {
            INFO("wiped " << wiped << ", current " << current);
            BattleState st = twoSideState(unitTypes);
            st.currentSide = current;
            st.units[size_t(wiped)].men = 0;
            st.turn = 6;
            const int survivor = 1 - wiped;
            const BattleEndResult end = TurnController::checkBattleEnd(st, 15);
            REQUIRE(end.over);
            CHECK(end.reason == (wiped == current ? BattleEndReason::kOwnEliminated
                                                  : BattleEndReason::kEnemyEliminated));
            CHECK(end.winningSide == survivor);  // the same side the port favoured before #211
            CHECK(earlyFinishDirection(st, survivor) == EarlyFinish::kFavorsSide);
            CHECK(earlyFinishDirection(st, wiped) == EarlyFinish::kFavorsEnemy);
            BattleState settled = st;
            settled.losses.weaponCostCaptured = {1000, 1000};
            settled.supplyPool = {0, 0};
            settleCapturedWeapons(settled, wiped, 15, earlyFinishDirection(st, wiped));
            std::array<int, 2> expected{};
            expected[size_t(survivor)] = 1250;  // x1.25 [0x4ea100]
            expected[size_t(wiped)] = 750;      // x0.75 [0x4ea108]
            CHECK(settled.losses.weaponCostCaptured == expected);
        }
    }
}

TEST_CASE("earlyFinishDirection: a pending reinforcement is a roster record; with both sides present side 0 "
          "is asked first [RE 00475680, #211]") {
    const SpreadTable unitTypes = makeUnitTypes();
    // Both sides present: 00475680(0) answers first, so side 0 is favoured. Only an elimination end asks.
    const BattleState both = twoSideState(unitTypes);
    CHECK(earlyFinishDirection(both, 0) == EarlyFinish::kFavorsSide);
    CHECK(earlyFinishDirection(both, 1) == EarlyFinish::kFavorsEnemy);

    // Side 1's only on-board unit is gone but a reinforcement is due; side 0 is gone. The reinforcement
    // is a record (orders.md:3277), so side 1 is favoured rather than nobody.
    ScenarioSet set = makeSet(
        {makeUnit(/*id=*/1000, /*side=*/0, /*hexId=*/100, /*arrivalTurn=*/0, /*unitTypeId=*/9001),
         makeUnit(/*id=*/2000, /*side=*/1, /*hexId=*/200, /*arrivalTurn=*/0, /*unitTypeId=*/9002),
         makeUnit(/*id=*/2001, /*side=*/1, /*hexId=*/300, /*arrivalTurn=*/2, /*unitTypeId=*/9002)},
        unitTypes);
    BattleState st = buildBattleState(set);
    REQUIRE(st.pendingReinforcements.size() == 1);
    st.units[0].men = 0;
    st.units[1].men = 0;
    CHECK(earlyFinishDirection(st, 1) == EarlyFinish::kFavorsSide);
    CHECK(earlyFinishDirection(st, 0) == EarlyFinish::kFavorsEnemy);
}

// #80: 004bf710 runs 00497f60 (the routed rally sweep) after the flip and turn++ and before
// 004c02d0's arrivals and resets (gate 4bfecf, call 4bfede, 004c02d0 at 4bfeee). endHalf's
// beforeNewSideStart hook is that slot; BattleScreen::finishEndTurn passes the sweep. These stand
// the sweep's forced retreat in with a direct move so the arrival competition is deterministic.
TEST_CASE("endHalf runs beforeNewSideStart on the flipped state, before arrivals and resets [RE 004bf710, #80]") {
    const SpreadTable unitTypes = makeUnitTypes();
    ScenarioSet set = makeSet(
        {
            makeUnit(1000, /*side=*/0, 303, /*arrivalTurn=*/0, 9001),
            makeUnit(2000, /*side=*/1, 505, /*arrivalTurn=*/0, 9002),
            makeUnit(1001, /*side=*/0, 808, /*arrivalTurn=*/2, 9001),  // Confederate, due turn 2
        },
        unitTypes);
    BattleState st = buildBattleState(set);
    TurnController::endHalf(st, turnTables(unitTypes), /*dayHalf=*/false);  // Confederate ends -> Union's half, turn 1
    REQUIRE(st.currentSide == 1);
    REQUIRE(st.pendingReinforcements.size() == 1);

    bool ran = false;
    TurnController::endHalf(st, turnTables(unitTypes), /*dayHalf=*/false, [&](BattleState& s) {
        ran = true;
        CHECK(s.currentSide == 0);                     // after the flip
        CHECK(s.turn == 2);                            // after turn++
        CHECK(s.pendingReinforcements.size() == 1);    // before 004c02d0's arrivals
        s.units[0].mp = 0;                             // undone by the reset that follows
        return false;
    });
    CHECK(ran);
    CHECK(st.pendingReinforcements.empty());
    CHECK(st.units[0].mp == 12);
}

TEST_CASE("a routed unit retreating into a due reinforcement's stored hex takes it first; the "
          "reinforcement falls back to a neighbour [RE 004bf710 00497f60 before 004c02d0, #80]") {
    const SpreadTable unitTypes = makeStackUnitTypes();
    ScenarioSet set = makeSet(
        {
            makeUnit(2000, /*side=*/1, 708, /*arrivalTurn=*/0, 9002),  // Cavalry, Stack 1: the "routed" unit
            makeUnit(2001, /*side=*/1, 707, /*arrivalTurn=*/1, 9001),  // Infantry, Stack 1, due turn 1
        },
        unitTypes);
    BattleState st = buildBattleState(set);
    REQUIRE(st.pendingReinforcements.size() == 1);

    const EndHalfResult r = TurnController::endHalf(st, turnTables(unitTypes), /*dayHalf=*/false, [](BattleState& s) {
        s.moveUnit(0, /*toHexId=*/707);  // the sweep's forced retreat
        return false;
    });
    REQUIRE(r.arrivals.size() == 1);
    CHECK(st.units[0].hexId == 707);
    // Stack 1 + 1 refuses 707; the 00474650 fallback (#78) takes k = 0, (7, 6).
    CHECK(st.units[size_t(r.arrivals[0].stateIndex)].hexId == 706);
}

TEST_CASE("a routed unit leaving a due reinforcement's stored hex frees it before the arrival "
          "[RE 004bf710 00497f60 before 004c02d0, #80]") {
    const SpreadTable unitTypes = makeStackUnitTypes();
    ScenarioSet set = makeSet(
        {
            makeUnit(2000, /*side=*/1, 707, /*arrivalTurn=*/0, 9002),  // Cavalry, Stack 1: the "routed" unit
            makeUnit(2001, /*side=*/1, 707, /*arrivalTurn=*/1, 9001),  // Infantry, Stack 1, due turn 1
        },
        unitTypes);
    BattleState st = buildBattleState(set);

    const EndHalfResult r = TurnController::endHalf(st, turnTables(unitTypes), /*dayHalf=*/false, [](BattleState& s) {
        s.moveUnit(0, /*toHexId=*/303);  // the sweep's forced retreat
        return false;
    });
    REQUIRE(r.arrivals.size() == 1);
    CHECK(st.units[size_t(r.arrivals[0].stateIndex)].hexId == 707);
}

TEST_CASE("endHalf: a hook reporting the new side eliminated skips 004c02d0's arrivals and resets (#83)") {
    const SpreadTable unitTypes = makeUnitTypes();
    ScenarioSet set = makeSet(
        {
            makeUnit(1000, /*side=*/0, 303, /*arrivalTurn=*/0, 9001),
            makeUnit(2000, /*side=*/1, 505, /*arrivalTurn=*/0, 9002),
            makeUnit(1001, /*side=*/0, 808, /*arrivalTurn=*/2, 9001),  // Confederate, due turn 2
        },
        unitTypes);
    BattleState st = buildBattleState(set);
    TurnController::endHalf(st, turnTables(unitTypes), /*dayHalf=*/false);  // Confederate ends -> Union's half, turn 1
    REQUIRE(st.pendingReinforcements.size() == 1);
    st.units[0].mp = 0;
    st.units[1].fired = true;

    const EndHalfResult r = TurnController::endHalf(st, turnTables(unitTypes), /*dayHalf=*/false, [](BattleState&) { return true; });
    CHECK(r.battleEnd.over);
    CHECK(r.battleEnd.reason == BattleEndReason::kOwnEliminated);
    CHECK(r.battleEnd.winningSide == 1);
    CHECK(r.arrivals.empty());
    CHECK(st.pendingReinforcements.size() == 1);
    CHECK(st.units[0].mp == 0);
    CHECK(st.units[1].fired);
}

TEST_CASE("Half selection refreshes just the first eligible unit, including a late roster insertion", "[half161]") {
    auto types = makeUnitTypes();
    types.rows[1][2] = "4";
    auto state = buildBattleState(makeSet({makeUnit(1, 0, 101, 0, 9001), makeUnit(2, 0, 202, 0, 9002),
                                           makeUnit(3, 0, 303, 0, 9002), makeUnit(4, 1, 404, 0, 9001)}, types));
    state.orgs.resize(2);
    for (int side : {0, 1}) {
        auto& org = state.orgs[size_t(side)];
        org.side = side;
        org.level = 0;
        org.id = org.ancestorIds[0] = 100 + side;
    }
    for (auto& unit : state.units) {
        unit.orgIdx = unit.side;
        unit.mp = 5;
        unit.stat9 = -1;
    }
    std::swap(state.units[1].rosterIndex, state.units[2].rosterIndex);
    const auto tables = turnTables(types);
    auto expected = state;
    refreshUnitMorale(expected, 2, tables);
    REQUIRE(autoSelectForHalf(state, tables) == 2);
    CHECK(state == expected);
    state.units[2].mp = 0;
    CHECK(autoSelectForHalf(state, tables) == 1);
    state.units[0].mp = state.units[1].mp = 0;
    CHECK_FALSE(autoSelectForHalf(state, tables));
    TurnController::endHalf(state, tables, false);
    REQUIRE(state.currentSide == 1);
    const int stored = state.units[3].stat9;
    CHECK(stored != -1);
    CHECK(stored == refreshUnitMorale(state, 3, tables));
}
