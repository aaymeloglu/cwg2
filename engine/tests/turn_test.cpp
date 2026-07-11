// Tests for rules/turn.h (Stage 6 Task 7): TurnController::endHalf's pinned
// ordering (end-half/flip/turn-counter+schedule/start-half), MP/fired
// resets scoped to the starting side, reinforcement arrival due/deferral/
// entry-legality via BattleState::addUnit, and isNight's turn_schedule
// reuse. Field-mapping/citation discipline mirrors battle_state_test.cpp.
#include <catch2/catch_test_macros.hpp>

#include <unistd.h>

#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "gamedata/game_set.h"
#include "gamedata/roster.h"
#include "gamedata/scenario.h"
#include "rules/battle_state.h"
#include "rules/turn.h"

namespace fs = std::filesystem;
using namespace cwg2;

namespace {

// Local temp-dir/file helpers (game_set_test.cpp's own pattern, copied
// rather than pulled from shell_test_util.h -- that header drags in
// shell/screen_manager.h, a layering violation for this rules-layer test).
class TempDir {
public:
    explicit TempDir(const std::string& label) {
        static std::atomic<int> counter{0};
        path_ = fs::temp_directory_path() /
                ("cwg2_" + label + "_" + std::to_string(::getpid()) + "_" +
                 std::to_string(counter.fetch_add(1)));
        fs::remove_all(path_);
        fs::create_directories(path_);
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path_, ec);
    }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
    const fs::path& path() const { return path_; }
    fs::path operator/(const std::string& child) const { return path_ / child; }

private:
    fs::path path_;
};

void writeTextFile(const fs::path& p, const std::string& text) {
    std::ofstream f(p, std::ios::binary);
    f << text;
}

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

SpreadTable idOnlyTable() {
    SpreadTable t;
    t.header = {"ID"};
    return t;
}

UnitRecord makeUnit(int id, int side, int hexId, int arrivalTurn, int unitTypeId, int movePoints = 3) {
    UnitRecord u;
    u.id = id;
    u.side = side;
    u.hexId = hexId;
    u.arrivalTurn = arrivalTurn;
    u.unitTypeId = unitTypeId;
    u.movePoints = movePoints;
    u.men = 50;
    u.origMen = 50;
    return u;
}

ScenarioSet makeSet(const std::vector<UnitRecord>& units, const SpreadTable& unitTypes) {
    ScenarioSet set;
    set.roster = resolveRoster(units, {}, {}, unitTypes, idOnlyTable());
    return set;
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

// A "same-half retry" (a reinforcement blocked at its own side's
// half-START, whose stored hex frees up DURING that same half, then gets
// placed by the ending-side pass at half-END) needs a unit to actually
// MOVE off the blocking hex mid-half -- that's Task 8's movement lane, not
// buildable with this file's own BattleState-only fixtures. The due-at-
// end-half case above exercises the same code path (arriveReinforcements
// scoped to the ending side) without needing movement; Task 8's own tests
// should add the full retry scenario once moveUnit exists.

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
