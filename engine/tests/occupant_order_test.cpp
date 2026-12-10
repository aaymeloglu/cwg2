// The occupant insert 0045d430 under the move executor's per-step place 0045cdd0 (#234, #102): a mover of
// UNITTYPE class 2 (Engineer) entering an occupied hex swaps with slot 0 (45d492..45d4b6); every other
// mover is appended (45d463..45d471). 0045cdd0's live caller is 0045c1e0's step loop (45c6e6 / 45c884),
// reached from the ordinary move (44d55f), the retreat (44d78b, from 00498be0 at 498fc0) and the rout
// flight (497d68). Pins: re/export/stage49-evidence/pins-s49-occupants.md.
#include <catch2/catch_test_macros.hpp>

#include <vector>

#include "combat_test_util.h"
#include "rules/battle_state.h"
#include "rules/movement.h"
#include "rules_test_util.h"

using namespace cwg2;
using namespace cwg2::rules_test;

namespace {

constexpr int kInfantry = 0, kEngineer = 1, kArtillery = 2;  // type rows below

// Infantry and Engineer are Stack 1, Artillery Stack 2 (the shipped UNITTYPE.TXT values): an Engineer may
// join an Artillery unit and the reverse, two Stack-1 units may not end together.
struct OccupantBoard {
    SpreadTable types;
    SpreadTable weapons;  // empty: every weapon column reads its fallback
    ScenarioMap map = makeUniformMap(10, 10);
    TileInfoTable tiles = makeUniformTileInfo();
    TransFxTable trans = makeUniformTransFx();
    TerrFxTable terrain = fleeTerrain({{1, 1, 0, 1, 1}, {1, 1, 1, 1, 1}, {1, 2, 0, 1, 1}, {1, 2, 1, 1, 1},
                                       {1, 7, 0, 1, 1}, {1, 7, 1, 1, 1}});
    BattleState state;

    OccupantBoard() {
        types.header = {"ID", "MP", "class", "Stack"};
        types.rows = {{"9001", "9", "1", "1"}, {"9002", "9", "2", "1"}, {"9007", "9", "7", "2"}};
    }
    RuleTables tables() const { return {types, weapons, map, tiles, terrain, trans}; }
    int add(int typeIdx, int hexId, int side = 0) {
        BattleUnit u;
        u.rosterIndex = int(state.units.size());
        u.unitTypeIdx = typeIdx;
        u.side = side;
        u.hexId = hexId;
        u.formation = 1;
        u.mp = 9;
        u.men = u.origMen = 100;
        u.stat7 = u.stat8 = u.stat9 = u.stat10 = u.stat11 = 90;
        u.supply = 6;
        return state.addUnit(u);
    }
};

}  // namespace

TEST_CASE("stepUnit: an Engineer entering an occupied hex takes slot 0; any other mover is appended",
          "[stage49][occupants]") {
    SECTION("Engineer onto an Artillery hex: the swap (45d4a2..45d4b6)") {
        OccupantBoard b;
        const int art = b.add(kArtillery, 303);
        const int eng = b.add(kEngineer, 202);
        b.state.stepUnit(eng, 303, b.types);
        CHECK(b.state.unitsAt(303) == std::vector<int>{eng, art});
        CHECK(b.state.unitsAt(202).empty());
    }
    SECTION("Artillery onto an Engineer hex: appended, the Engineer was there first") {
        OccupantBoard b;
        const int eng = b.add(kEngineer, 303);
        const int art = b.add(kArtillery, 202);
        b.state.stepUnit(art, 303, b.types);
        CHECK(b.state.unitsAt(303) == std::vector<int>{eng, art});
    }
    SECTION("Infantry onto an Artillery hex: appended (45d492's class test fails)") {
        OccupantBoard b;
        const int art = b.add(kArtillery, 303);
        const int inf = b.add(kInfantry, 202);
        b.state.stepUnit(inf, 303, b.types);
        CHECK(b.state.unitsAt(303) == std::vector<int>{art, inf});
    }
    SECTION("Engineer onto an empty hex: alone (45d499's count test fails)") {
        OccupantBoard b;
        const int eng = b.add(kEngineer, 202);
        b.state.stepUnit(eng, 303, b.types);
        CHECK(b.state.unitsAt(303) == std::vector<int>{eng});
        CHECK(b.state.units[size_t(eng)].hexId == 303);
    }
    SECTION("A third unit: the old slot 0 goes to the new slot, slot 1 stays (bytes; the cap refuses it in play)") {
        OccupantBoard b;
        const int art = b.add(kArtillery, 303);
        const int inf = b.add(kInfantry, 303);
        const int eng = b.add(kEngineer, 202);
        b.state.stepUnit(eng, 303, b.types);
        CHECK(b.state.unitsAt(303) == std::vector<int>{eng, inf, art});
    }
    SECTION("A step onto the unit's own hex changes nothing") {
        OccupantBoard b;
        const int art = b.add(kArtillery, 303);
        const int eng = b.add(kEngineer, 303);
        b.state.stepUnit(eng, 303, b.types);
        CHECK(b.state.unitsAt(303) == std::vector<int>{art, eng});
    }
    SECTION("moveUnit, the lift and put-back that never reach 0045d430, still appends an Engineer") {
        OccupantBoard b;
        const int art = b.add(kArtillery, 303);
        const int eng = b.add(kEngineer, 202);
        b.state.moveUnit(eng, 303);
        CHECK(b.state.unitsAt(303) == std::vector<int>{art, eng});
    }
}

TEST_CASE("An ordinary move puts an Engineer in front of the Artillery it joins; Undo restores both hexes",
          "[stage49][occupants]") {
    OccupantBoard b;
    const int art = b.add(kArtillery, 303);
    const int eng = b.add(kEngineer, 302);
    UndoStack undo;
    REQUIRE(executeMove(b.state, eng, 303, b.tables(), &undo).ok);
    CHECK(b.state.unitsAt(303) == std::vector<int>{eng, art});
    REQUIRE(undo.undoLast(b.state));
    CHECK(b.state.unitsAt(303) == std::vector<int>{art});
    CHECK(b.state.unitsAt(302) == std::vector<int>{eng});
}

TEST_CASE("An ordinary move appends a non-Engineer to the Artillery it joins", "[stage49][occupants]") {
    OccupantBoard b;
    const int art = b.add(kArtillery, 303);
    const int inf = b.add(kInfantry, 302);
    REQUIRE(executeMove(b.state, inf, 303, b.tables(), nullptr).ok);
    CHECK(b.state.unitsAt(303) == std::vector<int>{art, inf});
}

TEST_CASE("An Engineer passing through an occupied hex leaves its order as it was", "[stage49][occupants]") {
    // 0045d540 removes slot 0 by shifting slot 1 down (45d57f..45d595), so the per-step insert and removal
    // in the transit hex cancel: the port's one move to the destination gives the same lists.
    OccupantBoard b;
    const int art = b.add(kArtillery, 303);
    const int eng = b.add(kEngineer, 302);
    REQUIRE(executeMovePath(b.state, eng, std::vector<int>{303, 304}, b.tables(), nullptr).ok);
    CHECK(b.state.unitsAt(303) == std::vector<int>{art});
    CHECK(b.state.unitsAt(304) == std::vector<int>{eng});
}

TEST_CASE("A rout flight ending on a friendly Artillery hex puts the Engineer in front", "[stage49][occupants]") {
    OccupantBoard b;
    const int art = b.add(kArtillery, 304);
    const int eng = b.add(kEngineer, 302);
    CHECK(walkFleePath(b.state, eng, 304, b.tables(), std::nullopt, FleeMode::kRoutFlight) == 304);
    CHECK(b.state.unitsAt(304) == std::vector<int>{eng, art});
}

TEST_CASE("A rout flight through an occupied hex leaves its order as it was", "[stage49][occupants]") {
    // walkFleePath steps hex by hex: 0045cdd0 inserts into D (45cfd4) before removing from S (45d03e), and
    // 0045d540 keeps the rest in order, so passing through a hex leaves it as it was.
    SECTION("an Engineer passing a lone Artillery") {
        OccupantBoard b;
        const int art = b.add(kArtillery, 303);
        const int eng = b.add(kEngineer, 302);
        REQUIRE(fleePath(floodFleeRange(b.state, eng, -1, b.tables(), std::nullopt, FleeMode::kRoutFlight), 302, 304) ==
                std::vector<int>{303, 304});
        CHECK(walkFleePath(b.state, eng, 304, b.tables(), std::nullopt, FleeMode::kRoutFlight) == 304);
        CHECK(b.state.unitsAt(303) == std::vector<int>{art});
        CHECK(b.state.unitsAt(304) == std::vector<int>{eng});
    }
    SECTION("an Artillery passing a lone Engineer") {
        OccupantBoard b;
        const int eng = b.add(kEngineer, 303);
        const int art = b.add(kArtillery, 302);
        REQUIRE(fleePath(floodFleeRange(b.state, art, -1, b.tables(), std::nullopt, FleeMode::kRoutFlight), 302, 304) ==
                std::vector<int>{303, 304});
        CHECK(walkFleePath(b.state, art, 304, b.tables(), std::nullopt, FleeMode::kRoutFlight) == 304);
        CHECK(b.state.unitsAt(303) == std::vector<int>{eng});
        CHECK(b.state.unitsAt(304) == std::vector<int>{art});
    }
}

TEST_CASE("A retreat onto a friendly Artillery hex puts the Engineer in front", "[stage49][occupants]") {
    // Attacker N of 303 (d = 0); every neighbour but S (304) is closed, and 304 holds a stack-compatible
    // friend, so 004dca30 admits it (retreat_search_test's "compatible friend" board).
    OccupantBoard b;
    const int eng = b.add(kEngineer, 303, 1);
    b.add(kInfantry, 302, 0);
    for (const auto& [c, r] : hexNeighbors(3, 3))
        if (hexIdOf(c, r) != 304) setHexTerrain(hexRef(b.map, hexIdOf(c, r)), -1, b.tiles);
    const int art = b.add(kArtillery, 304, 1);
    const RetreatResolution r = resolveRetreat(b.state, eng, 302, b.tables());
    REQUIRE(r.retreated);
    CHECK(b.state.unitsAt(304) == std::vector<int>{eng, art});
}
