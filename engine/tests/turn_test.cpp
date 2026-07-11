// Tests for rules/turn.h (Stage 6 Task 7): TurnController::endHalf's pinned
// ordering (end-half/flip/turn-counter+schedule/start-half), MP/fired
// resets scoped to the starting side, reinforcement arrival due/deferral/
// entry-legality via BattleState::addUnit, and isNight's turn_schedule
// reuse. Field-mapping/citation discipline mirrors battle_state_test.cpp.
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <vector>

#include "gamedata/game_set.h"
#include "gamedata/roster.h"
#include "gamedata/scenario.h"
#include "rules/battle_state.h"
#include "rules/turn.h"
#include "rules_test_util.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::rules_test::makeSet;
using cwg2::rules_test::makeUnit;
using cwg2::rules_test::TempDir;
using cwg2::rules_test::writeTextFile;

namespace {

// UNITTYPE.TXT with a real "MP" column (spread.md/udt.md col 3): id 9001 ->
// MP 12 (this file's Confederate test units), id 9002 -> MP 7 (Union's).
// Distinct values so a test can tell "refreshed from the type table" apart
// from "left at whatever buildBattleState originally seeded".
SpreadTable makeUnitTypes() {
    SpreadTable t;
    t.header = {"ID", "MP"};
    t.rows = {{"9001", "12"}, {"9002", "7"}};
    return t;
}

}  // namespace

TEST_CASE("endHalf flips currentSide without advancing the turn on the first half's end") {
    const SpreadTable unitTypes = makeUnitTypes();
    ScenarioSet set = makeSet({}, unitTypes);
    BattleState st = buildBattleState(set);
    REQUIRE(st.currentSide == 0);
    REQUIRE(st.turn == 1);

    const EndHalfResult r = TurnController::endHalf(st, unitTypes);
    CHECK(st.currentSide == 1);
    CHECK(st.turn == 1);  // unchanged -- the 0x3a0->0x3a1 branch doesn't bump it
    CHECK_FALSE(r.turnAdvanced);
}

TEST_CASE("endHalf increments the turn counter and flags turnAdvanced only on the 0x3a1->0x3a0 transition") {
    const SpreadTable unitTypes = makeUnitTypes();
    ScenarioSet set = makeSet({}, unitTypes);
    BattleState st = buildBattleState(set);

    TurnController::endHalf(st, unitTypes);  // Confederate ends -> Union begins
    REQUIRE(st.currentSide == 1);
    REQUIRE(st.turn == 1);

    const EndHalfResult r = TurnController::endHalf(st, unitTypes);  // Union ends -> Confederate begins
    CHECK(st.currentSide == 0);
    CHECK(st.turn == 2);
    CHECK(r.turnAdvanced);
}

TEST_CASE("endHalf resets fired + refreshes MP from UNITTYPE.TXT's MP column, scoped to the starting side only") {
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
    st.units[1].fired = true;  // Union, side 1 -- not acting yet
    st.units[1].mp = 0;

    TurnController::endHalf(st, unitTypes);  // Confederate ends -> Union's half starts
    CHECK(st.units[1].fired == false);  // Union: reset
    CHECK(st.units[1].mp == 7);         // Union: refreshed from unit type 9002's MP col
    CHECK(st.units[0].fired == true);   // Confederate: untouched -- not this side's half
    CHECK(st.units[0].mp == 0);
}

TEST_CASE("endHalf places a due reinforcement for the starting side at its own stored hex") {
    const SpreadTable unitTypes = makeUnitTypes();
    ScenarioSet set = makeSet(
        {makeUnit(/*id=*/2001, /*side=*/1, /*hexId=*/404, /*arrivalTurn=*/1, /*unitTypeId=*/9002)}, unitTypes);
    BattleState st = buildBattleState(set);
    REQUIRE(st.units.empty());
    REQUIRE(st.pendingReinforcements.size() == 1);

    const EndHalfResult r = TurnController::endHalf(st, unitTypes);  // Union's half starts, turn stays 1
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
    const EndHalfResult r = TurnController::endHalf(st, unitTypes);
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

    const EndHalfResult r = TurnController::endHalf(st, unitTypes);  // Confederate's half ends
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

    // Half 1: Confederate (turn 1) ends -> Union begins, turn stays 1.
    // Neither pass touches this side-0/turn-2 unit (wrong side, wrong turn).
    TurnController::endHalf(st, unitTypes);
    REQUIRE(st.pendingReinforcements.size() == 1);

    // Half 2: Union ends -> Confederate begins, turn advances to 2. The
    // NEW-side (Confederate) start-half pass now matches this unit's
    // (side=0, arrivalTurn=2) -- but hex 707 is STILL full (both at-start
    // occupants haven't moved yet), so it's deferred again, matching
    // gameplay.md's "try again later" framing.
    const EndHalfResult r2 = TurnController::endHalf(st, unitTypes);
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
    const EndHalfResult r3 = TurnController::endHalf(st, unitTypes);
    CHECK(st.pendingReinforcements.empty());
    REQUIRE(r3.endingSideArrivals.size() == 1);
    CHECK(st.units[size_t(r3.endingSideArrivals[0].stateIndex)].hexId == 707);
    CHECK(st.units[size_t(r3.endingSideArrivals[0].stateIndex)].side == 0);
    CHECK(st.unitsAt(707).size() == 2);  // the retried arrival plus occupant #2
}

TEST_CASE("endHalf defers a due reinforcement whose stored hex is already full") {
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

    TurnController::endHalf(st, unitTypes);  // Union's half starts, turn 1
    CHECK(st.units.size() == 2);                 // still just the two at-start occupants
    CHECK(st.pendingReinforcements.size() == 1);  // deferred, not dropped
}

TEST_CASE("BattleState::addUnit keeps units and unitsAt in lockstep") {
    const SpreadTable unitTypes = makeUnitTypes();
    ScenarioSet set = makeSet({}, unitTypes);
    BattleState st = buildBattleState(set);

    BattleUnit u;
    u.hexId = 909;
    u.side = 0;
    const int idx = st.addUnit(u);
    CHECK(idx == 0);
    REQUIRE(st.units.size() == 1);
    CHECK(st.units[0].hexId == 909);
    CHECK(st.unitsAt(909) == std::vector<int>{0});

    BattleUnit u2;
    u2.hexId = 909;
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
