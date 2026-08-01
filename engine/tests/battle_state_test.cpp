// Tests for rules/battle_state.h (Stage 6 Task 5): BattleUnit/BattleState and
// buildBattleState, the mutable per-battle authority built once from an
// immutable ScenarioSet. Field values below are synthetic-but-distinct so
// each assertion can tell which roster column landed in which BattleUnit
// field; the roster<->BattleUnit column mapping itself is combat.md's
// "Dyntrace 2026-07-11" roster live-field map (battle_state.h/.cpp carry the
// same evidence per-field).
#include <catch2/catch_test_macros.hpp>

#include <stdexcept>
#include <string>
#include <vector>

#include "battle/battle_model.h"
#include "gamedata/game_set.h"
#include "gamedata/roster.h"
#include "rules/battle_state.h"
#include "rules/rng.h"
#include "rules_test_util.h"

using namespace cwg2;
using cwg2::rules_test::makeSet;
using cwg2::rules_test::makeUnitWithStats;

TEST_CASE("buildBattleState copies placed units only, raw .UDT order") {
    ScenarioSet set = makeSet({
        makeUnitWithStats(/*id=*/1000, /*side=*/0, /*hexId=*/101, /*arrivalTurn=*/0, /*men=*/50, /*origMen=*/50),
        makeUnitWithStats(/*id=*/1001, /*side=*/0, /*hexId=*/99999, /*arrivalTurn=*/0, 40, 40),  // off-board
        makeUnitWithStats(/*id=*/2000, /*side=*/1, /*hexId=*/303, /*arrivalTurn=*/0, 60, 60),
        makeUnitWithStats(/*id=*/2001, /*side=*/1, /*hexId=*/404, /*arrivalTurn=*/3, 70, 70),  // reinforcement
    });
    BattleState st = buildBattleState(set);
    REQUIRE(st.units.size() == 2);            // placed only
    REQUIRE(st.pendingReinforcements.size() == 1);
    REQUIRE(st.currentSide == 0);             // Confederate opens (orders.md §5a)
    REQUIRE(st.turn == 1);

    // Roster file order preserved among the placed units (the dyntrace
    // lesson: roster index != id-1000, so rosterIndex is the only stable
    // back-reference).
    CHECK(st.units[0].rosterIndex == 0);
    CHECK(st.units[1].rosterIndex == 2);
    CHECK(st.pendingReinforcements[0].rosterIndex == 3);
}

TEST_CASE("BattleUnit fields map the pinned roster columns") {
    ScenarioSet set = makeSet({
        makeUnitWithStats(/*id=*/1000, /*side=*/1, /*hexId=*/512, /*arrivalTurn=*/0, /*men=*/123,
                /*origMen=*/456, /*stat7=*/11, /*stat8=*/22, /*stat9=*/33, /*stat10=*/77,
                /*stat11=*/88, /*supply=*/9, /*dugIn=*/true, /*movePoints=*/14),
    });
    BattleState st = buildBattleState(set);
    REQUIRE(st.units.size() == 1);
    const BattleUnit& u = st.units[0];
    CHECK(u.side == 1);
    CHECK(u.hexId == 512);
    CHECK(u.men == 123);
    CHECK(u.origMen == 456);
    // .UDT cols 7/8/9/10/11 -> roster +0x74/+0x78/+0x7c/+0x84/+0x88
    // (combat.md "Dyntrace 2026-07-11").
    CHECK(u.stat7 == 11);
    CHECK(u.stat8 == 22);
    CHECK(u.stat9 == 33);
    CHECK(u.stat10 == 77);
    CHECK(u.stat11 == 88);
    CHECK(u.supply == 9);       // .UDT col 14 -> roster +0x9c
    CHECK(u.mp == 14);          // .UDT col 15 -> roster +0xa0
    CHECK(u.dugIn == true);     // raw field 26 -> roster +0xd0 (TENTATIVE, map_renderer.cpp precedent)
    // .UDT col 18 -> roster +0xb0 (udt.md field 18, pinned Stage 7 Task 2).
    // This fixture's makeUnitWithStats defaults formation=0 (not passed here).
    CHECK(u.formation == 0);
    CHECK(u.fleeing == false);  // BOUNDED DEAD END, always false at build
    CHECK(u.fired == false);    // always false at build (pre half-start-reset postcondition)
}

TEST_CASE("buildBattleState seeds formation from the pinned .UDT column (field 18, roster +0xb0)") {
    // Stage 7 Task 2: corpus-diff of BULL1's dyntrace +0xb0 vector against
    // every .UDT column found field 18 matching 43/43 exact; the loader's
    // own field-18 case (00405ff0, case 0x12 -> piVar6[8] == record+0xb0)
    // independently confirms the same offset (roster.h's UnitRecord::formation
    // citation). This replaces the old formation-0-always default this test
    // file's own prior version documented as unsourced.
    ScenarioSet set = makeSet({
        makeUnitWithStats(/*id=*/1000, 0, /*hexId=*/101, 0, 50, 50, 10, 20, 30, 60, 65, 8,
                          /*dugIn=*/false, /*movePoints=*/18, /*formation=*/1),
        makeUnitWithStats(/*id=*/1001, 0, /*hexId=*/202, 0, 50, 50, 10, 20, 30, 60, 65, 8,
                          /*dugIn=*/false, /*movePoints=*/18, /*formation=*/0),
    });
    BattleState st = buildBattleState(set);
    REQUIRE(st.units.size() == 2);
    CHECK(st.units[0].formation == 1);  // [RE roster.h: field 18 == 1]
    CHECK(st.units[1].formation == 0);  // [RE roster.h: field 18 == 0]
}

TEST_CASE("stacking cap: third unit in a hex is rejected at build") {
    ScenarioSet set = makeSet({
        makeUnitWithStats(1000, 0, /*hexId=*/707, 0, 50, 50),
        makeUnitWithStats(1001, 0, /*hexId=*/707, 0, 50, 50),
        makeUnitWithStats(1002, 0, /*hexId=*/707, 0, 50, 50),  // third unit, same hex -- 00405ff0's cap
    });
    REQUIRE_THROWS_AS(buildBattleState(set), std::runtime_error);
}

TEST_CASE("unitsAt returns roster-order-stable indices into units, matching Placement's contract") {
    ScenarioSet set = makeSet({
        makeUnitWithStats(1000, 0, /*hexId=*/707, 0, 50, 50),
        makeUnitWithStats(1001, 0, /*hexId=*/808, 0, 50, 50),
        makeUnitWithStats(1002, 0, /*hexId=*/707, 0, 50, 50),
    });
    BattleState st = buildBattleState(set);
    REQUIRE(st.units.size() == 3);
    CHECK(st.unitsAt(707) == std::vector<int>{0, 2});
    CHECK(st.unitsAt(808) == std::vector<int>{1});
    CHECK(st.unitsAt(99999).empty());  // never null, per Placement's own contract
}

TEST_CASE("fixed-roll Rng override forces the pinned value") {
    FixedRng rng(100);  // the g_fixed_random hook
    REQUIRE(rng.roll(0, 32767) == 100);
}

TEST_CASE("StdRng stays within the requested inclusive range") {
    StdRng rng(12345);
    for (int i = 0; i < 200; ++i) {
        const int v = rng.roll(3, 9);
        CHECK(v >= 3);
        CHECK(v <= 9);
    }
}

// Stage 9 save/load Task 3 [INV]: continuation equality's own foundation --
// serializing a stream's STATE (not its seed) lets a FRESH, differently-
// seeded engine reproduce the exact future roll sequence of the engine that
// was serialized. Mutation-verified below (swapping deserializeState for a
// fresh reseed must fail this).
TEST_CASE("StdRng::serializeState/deserializeState round-trip: a fresh, "
          "differently-seeded engine reproduces the serialized engine's "
          "exact next 100 rolls") {
    StdRng source(777);
    for (int i = 0; i < 37; ++i) source.roll(0, 32767);  // advance the stream some
    const std::string state = source.serializeState();

    std::vector<int> expected;
    for (int i = 0; i < 100; ++i) expected.push_back(source.roll(1, 6000));

    StdRng restored(999999);  // deliberately a DIFFERENT seed than source's
    REQUIRE(restored.deserializeState(state));
    std::vector<int> actual;
    for (int i = 0; i < 100; ++i) actual.push_back(restored.roll(1, 6000));

    CHECK(actual == expected);
}

TEST_CASE("StdRng::deserializeState on garbage text fails and leaves the "
          "engine unchanged") {
    StdRng rng(42);
    for (int i = 0; i < 10; ++i) rng.roll(0, 100);
    const std::string before = [&] {
        StdRng probe(42);
        for (int i = 0; i < 10; ++i) probe.roll(0, 100);
        return probe.serializeState();
    }();
    // `before` matches rng's own current state exactly (same seed, same
    // roll count) -- captured via a SEPARATE probe engine rather than
    // reading rng's own state before the failed deserialize, so this
    // assertion can't accidentally pass just because deserializeState
    // happened to leave eng_ untouched by construction alone.
    CHECK(rng.serializeState() == before);

    REQUIRE_FALSE(rng.deserializeState("not a valid mt19937 state at all"));
    CHECK(rng.serializeState() == before);  // untouched by the failed parse
}

// Stage 9 save/load Task 3 [INV]: BattleState::rebuildUnitIndex() -- the
// seam a bulk-populated (not addUnit-populated) BattleState needs to make
// unitsAt() consistent again, e.g. save_file.cpp's parseSaveText, which
// fills `units` via plain push_back (this test's own `scrambled` state
// mirrors that shape directly rather than depending on save_file.h).
// Mutation-verified: skip the rebuild call and this test fails (unitsAt
// would stay empty for every hex).
TEST_CASE("rebuildUnitIndex reconstructs unitsAt from units[i].hexId alone, "
          "matching a from-scratch buildBattleState equivalent") {
    ScenarioSet set = makeSet({
        makeUnitWithStats(1000, 0, /*hexId=*/707, 0, 50, 50),
        makeUnitWithStats(1001, 0, /*hexId=*/808, 0, 50, 50),
        makeUnitWithStats(1002, 0, /*hexId=*/707, 0, 50, 50),
    });
    const BattleState reference = buildBattleState(set);  // the ground truth

    // A bulk-populated state: `units` filled directly (parseSaveText's own
    // shape), `unitsByHex_` never touched -- so unitsAt() is stale/empty
    // for every hex until rebuildUnitIndex() runs.
    BattleState scrambled;
    scrambled.units = reference.units;
    REQUIRE(scrambled.unitsAt(707).empty());  // stale before the rebuild

    scrambled.rebuildUnitIndex();

    CHECK(scrambled.unitsAt(707) == reference.unitsAt(707));
    CHECK(scrambled.unitsAt(808) == reference.unitsAt(808));
    CHECK(scrambled.unitsAt(99999).empty());

    // moveUnit's own lockstep bookkeeping keeps working post-rebuild --
    // proving the rebuilt index isn't a one-shot snapshot but the SAME live
    // unitsByHex_ addUnit/moveUnit/evictUnit maintain thereafter.
    scrambled.moveUnit(0, 909);
    CHECK(scrambled.unitsAt(707) == std::vector<int>{2});
    CHECK(scrambled.unitsAt(909) == std::vector<int>{0});
}

// Stage 9 T3 fix round [INV] (coordinator-ruled 76781e4): applyHexOrder/
// multiOccupantHexOrders -- the order-restoring seam rebuildUnitIndex
// alone can't provide (it only reconstructs MEMBERSHIP, always ascending-
// index -- see battle_state.h's own correction on that method). Builds a
// MOVEMENT-FORMED stack where the HIGHER build-index unit (slot 2) arrives
// at the hex FIRST and the lower-index unit (slot 0) arrives second --
// lived order [2, 0], the non-ascending case that's the whole point of
// this seam (an ascending-by-coincidence stack wouldn't distinguish
// "order preserved" from "order silently rebuilt"). Captures it via
// multiOccupantHexOrders(), scrambles the index back to
// rebuildUnitIndex()'s ascending default (LOSING the lived order, same as
// the load path's own unconditional rebuild), then restores it via
// applyHexOrder(). Mutation-verified: skip the applyHexOrder call
// (rebuild only) -> the final CHECK fails (order would read ascending
// [0, 2], not the lived [2, 0]).
TEST_CASE("applyHexOrder restores a movement-formed (non-ascending) stack's lived "
          "order; multiOccupantHexOrders captures exactly the multi-occupant hexes") {
    ScenarioSet set = makeSet({
        makeUnitWithStats(1000, 0, /*hexId=*/707, 0, 50, 50),
        makeUnitWithStats(1001, 0, /*hexId=*/808, 0, 50, 50),
        makeUnitWithStats(1002, 0, /*hexId=*/909, 0, 50, 50),
    });
    BattleState st = buildBattleState(set);
    REQUIRE(st.units.size() == 3);
    st.moveUnit(0, 909);  // slot 0 (built at 707) arrives at 909 AFTER slot 2 was already there
    REQUIRE(st.unitsAt(909) == std::vector<int>{2, 0});  // lived order: 2 first, 0 second -- non-ascending

    // multiOccupantHexOrders: exactly the one 2-occupant hex (808's single
    // occupant, slot 1, is excluded -- nothing to order), sorted by hexId
    // (trivially satisfied here with one entry, but matches the method's
    // own documented contract).
    const auto orders = st.multiOccupantHexOrders();
    REQUIRE(orders.size() == 1);
    CHECK(orders[0].first == 909);
    CHECK(orders[0].second == std::vector<int>{2, 0});

    st.rebuildUnitIndex();  // the load path's own membership-only rebuild -- LOSES the lived order
    REQUIRE(st.unitsAt(909) == std::vector<int>{0, 2});  // now ascending, NOT the lived order anymore

    REQUIRE(st.applyHexOrder(909, orders[0].second));  // restore the lived order
    CHECK(st.unitsAt(909) == std::vector<int>{2, 0});  // back to non-ascending -- the mutation tooth
}

TEST_CASE("applyHexOrder rejects a non-permutation and leaves the hex untouched [INV]") {
    ScenarioSet set = makeSet({
        makeUnitWithStats(1000, 0, /*hexId=*/707, 0, 50, 50),
        makeUnitWithStats(1001, 0, /*hexId=*/707, 0, 50, 50),
    });
    BattleState st = buildBattleState(set);
    REQUIRE(st.unitsAt(707) == std::vector<int>{0, 1});

    CHECK_FALSE(st.applyHexOrder(707, {0}));         // missing an occupant
    CHECK_FALSE(st.applyHexOrder(707, {0, 1, 5}));   // extra/unknown index
    CHECK_FALSE(st.applyHexOrder(707, {0, 0}));      // duplicate, not a real permutation
    CHECK(st.unitsAt(707) == std::vector<int>{0, 1});  // untouched by every rejected call

    CHECK(st.applyHexOrder(707, {1, 0}));  // a genuine permutation IS accepted
    CHECK(st.unitsAt(707) == std::vector<int>{1, 0});
}

// Stage 9 save/load Task 3 [INV]: BattleModel's restore constructor
// (battle/battle_model.h) -- splices an already-final BattleState in
// (skipping buildBattleState entirely, provably: `turn`/`currentSide` below
// are values buildBattleState could never produce from this fixture's
// ScenarioSet on its own) and rebuilds the unit-hex index for it, matching
// the same from-scratch-buildBattleState comparison the rebuildUnitIndex
// test above uses. Mutation-verified: drop the state.rebuildUnitIndex()
// call from BattleModel's restore constructor and this test's unitsAt()
// checks fail (both would read empty).
TEST_CASE("BattleModel's restore constructor splices a BattleState in place of "
          "buildBattleState AND leaves unitsAt() consistent") {
    ScenarioSet set = makeSet({
        makeUnitWithStats(1000, 0, /*hexId=*/707, 0, 50, 50),
        makeUnitWithStats(1001, 0, /*hexId=*/808, 0, 50, 50),
        makeUnitWithStats(1002, 0, /*hexId=*/707, 0, 50, 50),
    });
    BattleState restored = buildBattleState(set);
    // Values a fresh buildBattleState(set) could never produce (turn always
    // starts at 1, currentSide seeds from firstPlayer==0 here) -- proves the
    // constructor below genuinely SPLICES this state rather than quietly
    // rebuilding a fresh one from `set` and discarding it.
    restored.turn = 9;
    restored.currentSide = 1;
    // Bulk-populate a SEPARATE units vector the way save_file.cpp's
    // parseSaveText does (plain push_back, no addUnit) -- so unitsByHex_ is
    // stale/empty going INTO the constructor, same as the real load path.
    BattleState bulkRestored;
    bulkRestored.turn = restored.turn;
    bulkRestored.currentSide = restored.currentSide;
    bulkRestored.units = restored.units;

    BattleModel m(set, std::move(bulkRestored));

    CHECK(m.state.turn == 9);
    CHECK(m.state.currentSide == 1);
    CHECK(m.state.unitsAt(707) == restored.unitsAt(707));
    CHECK(m.state.unitsAt(808) == restored.unitsAt(808));
}

namespace {
// Shared by the two hexOrders tests below: two movement-formed
// (non-ascending) stacks -- hex 303 gets [2, 0] (slot 2 arrived first),
// hex 404 gets [3, 1] (slot 3 arrived first). A bulk-populated units-only
// copy (parseSaveText's own shape) is what BattleModel's restore
// constructor actually receives; `orders` is what a caller (the load
// path) would thread in as the ctor's hexOrders param.
struct TwoStackFixture {
    ScenarioSet set;
    BattleState bulk;  // units only, no order -- construction input
    std::vector<std::pair<int, std::vector<int>>> orders;  // the correct, captured order
};

TwoStackFixture makeTwoStackFixture() {
    ScenarioSet set = makeSet({
        makeUnitWithStats(1000, 0, /*hexId=*/101, 0, 50, 50),  // slot 0
        makeUnitWithStats(1001, 0, /*hexId=*/202, 0, 50, 50),  // slot 1
        makeUnitWithStats(1002, 0, /*hexId=*/303, 0, 50, 50),  // slot 2
        makeUnitWithStats(1003, 0, /*hexId=*/404, 0, 50, 50),  // slot 3
    });
    BattleState st = buildBattleState(set);
    st.moveUnit(0, 303);  // slot 0 arrives at 303 AFTER slot 2 -- lived order [2, 0]
    st.moveUnit(1, 404);  // slot 1 arrives at 404 AFTER slot 3 -- lived order [3, 1]
    REQUIRE(st.unitsAt(303) == std::vector<int>{2, 0});
    REQUIRE(st.unitsAt(404) == std::vector<int>{3, 1});

    TwoStackFixture fx;
    fx.set = set;
    fx.orders = st.multiOccupantHexOrders();
    fx.bulk.units = st.units;  // membership only -- the parseSaveText shape
    return fx;
}
}  // namespace

// Stage 9 T3 fix round [INV] (coordinator-ruled 76781e4): BattleModel's
// restore constructor threads `hexOrders` through to `applyHexOrder` for
// EVERY entry when all validate -- both movement-formed stacks come out
// in their lived (non-ascending) order, not rebuildUnitIndex()'s
// ascending default. Mutation-verified: comment out the `if (allValid)`
// application loop in battle_model.h -> both CHECKs below fail (ascending
// [0,2]/[1,3] instead of the lived [2,0]/[3,1]).
TEST_CASE("BattleModel's restore constructor applies hexOrders: both movement-formed "
          "stacks come out in their lived, non-ascending order") {
    TwoStackFixture fx = makeTwoStackFixture();
    BattleModel m(fx.set, std::move(fx.bulk), fx.orders);
    CHECK(m.state.unitsAt(303) == std::vector<int>{2, 0});
    CHECK(m.state.unitsAt(404) == std::vector<int>{3, 1});
}

// Stage 9 T3 fix round [INV] (coordinator-ruled 76781e4): ALL-OR-NOTHING --
// one entry in the hexOrders batch naming a unit that isn't actually on
// that hex (a corrupt/hand-crafted bundle; the real gate is save_file.cpp's
// parseSaveText, which rejects this at parse time) must NOT let the OTHER,
// perfectly valid entry apply either -- both hexes fall back to
// rebuildUnitIndex()'s ascending default, never a mix of "one hex restored,
// one hex not". Mutation-verified: change the ctor's two-phase validate-
// then-apply to apply each entry independently (drop the `allValid` gate)
// -> the hex-303 CHECK below flips to PASS on the WRONG basis (the valid
// entry alone would apply), catching a regression back to per-entry
// application.
TEST_CASE("BattleModel's restore constructor hexOrders: one invalid entry blocks the "
          "WHOLE batch, not just its own hex [REQUIRED -- all-or-nothing contract]") {
    TwoStackFixture fx = makeTwoStackFixture();
    std::vector<std::pair<int, std::vector<int>>> badOrders = fx.orders;
    for (auto& [hexId, order] : badOrders)
        if (hexId == 404) order = {3, 99};  // 99 isn't on this hex -- not a permutation

    BattleModel m(fx.set, std::move(fx.bulk), badOrders);
    // Hex 303's entry was VALID on its own, but must still be discarded --
    // ascending [0, 2], not the lived [2, 0].
    CHECK(m.state.unitsAt(303) == std::vector<int>{0, 2});
    CHECK(m.state.unitsAt(404) == std::vector<int>{1, 3});
}
