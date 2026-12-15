#include <catch2/catch_test_macros.hpp>

#include <array>
#include <functional>
#include <string>
#include <vector>

#include "combat_test_util.h"
#include "rules/attack_plan.h"
#include "rules/stat_roller.h"
#include "rules_test_util.h"

using namespace cwg2;
using cwg2::rules_test::kBeginnerNoLog;

namespace {
// T1 literal fixture: overrides apply to complete TSV rows before parsing,
// so the tables' private lookup indices match their public data.
struct FieldOverride { int id, formation, column, value; };
struct ApproachFixture {
    SpreadTable types;
    SpreadTable weapons;
    ScenarioMap map = rules_test::makeUniformMap(5, 6);
    TileInfoTable tiles;
    TransFxTable trans;
    TerrFxTable terrain;
    BattleState state;

    ApproachFixture() {
        types.header = {"ID", "Class", "MP", "Stack", "Form Change", "ZOC", "Charge?"};
        types.rows = {{"9001","1","4","1","1","0","1"},
                      {"9002","1","4","1","1","1","1"},
                      {"9003","3","4","1","0","1","0"},
                      {"9004","5","4","1","1","0","1"}};
        weapons.header = {"ID", "Range", "Full Supply", "Power", "HandtoHand"};
        weapons.rows = {{"501","0","8","0","0"}, {"502","1","8","0","0"},
                        {"503","5","8","0","0"}};
        const std::string tileTsv = "ID\tTerrFx ID\tDescription\tPage\tX\tY\tOverlay\n"
            "1\t1\tGrass\t0\t0\t0\t0\n2\t2\tOther\t0\t0\t0\t0\n3\t4\tThird\t0\t0\t0\t0\n"
            "4\t256\tRoad\t0\t0\t0\t0\n";
        tiles = parseTileInfo(reinterpret_cast<const uint8_t*>(tileTsv.data()), tileTsv.size(), "TILEINFO.TXT");
        const std::string transTsv = "TerrFX ID\tIndex\tGraphic id\tLOS Block?\tName\n"
            "1\t1\t0\t0\tGrass\n2\t2\t0\t0\tOther\n4\t3\t0\t0\tThird\n256\t4\t0\t0\tRoad\n";
        trans = parseTransFx(reinterpret_cast<const uint8_t*>(transTsv.data()), transTsv.size(), "TRANSFX.TXT");
        costs({});
        BattleUnit unit;
        unit.rosterIndex = 0; unit.side = 0; unit.unitTypeIdx = 0; unit.weaponIdx = 0;
        unit.hexId = 101; unit.formation = 1; unit.mp = 4; unit.men = unit.origMen = 100;
        unit.stat7 = unit.stat8 = unit.stat9 = unit.stat10 = unit.stat11 = 90; unit.supply = 8;
        state.currentSide = 0;
        state.addUnit(unit);
    }
    RuleTables tables() const { return {types, weapons, map, tiles, terrain, trans}; }
    void costs(std::initializer_list<FieldOverride> overrides) {
        std::string tsv = " ID\tName\tClass\tFormation\tDescription\tContig?\tMove\tForm\tAttack\tFlee\tDig In?\tRest\t"
            "Prepared\tNatural\tO-Move \tH-Move\tMorale\tO-Form\tH-Form\tO-digin\tH-digin\tO-Rest\tH-Rest\t"
            "O-Attack\tH-Attack\tO-Defend\tH-Defend\tName\tDescription\r\n";
        for (int id : {1, 2, 3, 4}) for (int cls : {1, 3, 5}) for (int formation : {0, 1}) {
            std::array<std::string, 29> row;
            row.fill("0");
            row[0] = std::to_string(id); row[1] = "Terrain";
            row[2] = std::to_string(cls); row[3] = std::to_string(formation);
            row[4] = "Terrain"; row[6] = "1"; row[7] = "1"; row[8] = "2";
            row[9] = "3"; row[10] = "1"; row[11] = "1";
            row[27] = "Terrain"; row[28] = "Terrain";
            for (const auto& o : overrides)
                if (o.id == id && (o.formation == -1 || o.formation == formation))
                    row[size_t(o.column)] = std::to_string(o.value);
            for (size_t i = 0; i < row.size(); ++i) tsv += row[i] + (i + 1 == row.size() ? "\n" : "\t");
        }
        terrain = parseTerrFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TERRFX.TXT");
    }
    MapHex& hex(int id) { return map.hexes[size_t(id / 100 * 6 + id % 100)]; }
    void setTile(int id, int tileId) { rules_test::setHexTerrain(hex(id), tileId, tiles); }
    void corridor(std::initializer_list<int> ids) {
        for (auto& h : map.hexes) rules_test::setHexTerrain(h, 999, tiles);
        for (int id : ids) setTile(id, 1);
    }
    void target(int id) {
        BattleUnit unit = state.units[0];
        unit.rosterIndex = int(state.units.size()); unit.hexId = id; unit.side = 1;
        unit.unitTypeIdx = 0; unit.formation = 1;
        state.addUnit(unit);
    }
    AttackPlanResult plan(int target, int attacker = 0) const {
        return planAttack(state, attacker, target, types, weapons, map, tiles, terrain, trans,
                          AttackEligibilityOptions{});
    }
};

AttackPlan requirePlan(const ApproachFixture& f, int target) {
    const auto before = f.state;
    auto result = f.plan(target);
    INFO(result.result.reason);
    REQUIRE(result.result.ok);
    REQUIRE(result.plan.has_value());
    CHECK(f.state == before);
    return *result.plan;
}
void requireRefusal(const ApproachFixture& f, int target, int attacker = 0) {
    const auto before = f.state;
    const auto result = f.plan(target, attacker);
    CHECK_FALSE(result.result.ok);
    CHECK_FALSE(result.plan.has_value());
    CHECK(f.state == before);
}
// Every value here comes from the literal vectors, never a second preview.
void checkPlan(const AttackPlan& p, int target, int from, const std::vector<int>& path,
               int raw, int debit, int moveMp, bool reform, int formCost, int form,
               int formMp, int attack, int budget) {
    CHECK(p.attackerIdx == 0); CHECK(p.targetHexId == target); CHECK(p.fromHexId == from);
    REQUIRE(p.movement.result.ok);
    CHECK(p.movement.originHexId == 101); CHECK(p.movement.destinationHexId == from);
    CHECK(p.movement.path == path); CHECK(p.movement.terrainCost == raw);
    CHECK(p.movement.executionDebit == debit); CHECK(p.movement.resultMp == moveMp);
    CHECK(p.needsReform == reform); CHECK(p.formationCost == formCost);
    CHECK(p.resultFormation == form); CHECK(p.mpAfterFormation == formMp);
    CHECK(p.attackCostResolved); CHECK(p.attackCost == attack);
    CHECK(p.mpAfterAttackBudget == budget); CHECK(p.finalAttackMp == 0);
}
ApproachFixture alternatives(bool tie) {
    ApproachFixture f;
    f.corridor({101, 102, 103, 201, 202, 203, 303});
    f.state.units[0].formation = 0; f.state.units[0].mp = 6;
    f.setTile(202, 2); f.setTile(203, 3);
    f.costs({{2,-1,6,tie ? 2 : 1}, {2,-1,7,tie ? 1 : 4}});
    f.target(303);
    return f;
}
} // namespace

TEST_CASE("Approach movement formation attack components", "[stage13][approach]") {
    for (int weapon : {0, 1}) {
        ApproachFixture f;
        f.state.units[0].weaponIdx = weapon; f.state.units[0].formation = 0;
        f.corridor({101, 102, 103}); f.setTile(102, 2); f.setTile(103, 3);
        f.costs({{2,-1,7,2}, {3,1,8,3}, {3,0,8,0}});
        f.target(103);
        f.state.units[0].mp = 6;
        auto p = requirePlan(f, 103);
        checkPlan(p, 103, 102, {102}, 1, 1, 5, true, 2, 1, 3, 3, 0);
        // Exercise the retained exact movement and formation owners too.
        auto executed = f.state;
        UndoStack undo;
        REQUIRE(executeMovePath(executed, 0, p.movement.path, {f.types, f.weapons, f.map, f.tiles, f.terrain, f.trans}, &undo).ok);
        CHECK(executed.units[0].hexId == 102); CHECK(executed.units[0].mp == 5);
        REQUIRE(prepareAttackFormation(executed, 0, f.tables(), kBeginnerNoLog).ok);
        CHECK(executed.units[0].mp == 3); CHECK(executed.units[0].formation == 1);
        FixedRng rng(99);
        REQUIRE(resolveAttack(executed, 0, 103, {f.types, f.weapons, f.map, f.tiles, f.terrain, f.trans},
                              rng, &undo).ok);
        CHECK(executed.units[0].mp == 0);
        f.state.units[0].mp = 5;
        requireRefusal(f, 103);

        f.state.moveUnit(1, 102); f.setTile(101, 2); f.setTile(102, 3);
        p = requirePlan(f, 102);
        checkPlan(p, 102, 101, {}, 0, 0, 5, true, 2, 1, 3, 3, 0);
        f.state.units[0].mp = 4;
        requireRefusal(f, 102);
    }
}

TEST_CASE("Approach multi-step and cavalry exemption", "[stage13][approach]") {
    ApproachFixture f;
    f.corridor({101, 102, 103, 104});
    f.setTile(102, 2); f.setTile(103, 2); f.setTile(104, 3);
    f.costs({{2,-1,6,2}, {3,-1,8,4}});
    f.state.units[0].unitTypeIdx = 3; f.state.units[0].formation = 0;
    f.state.units[0].mp = 8; f.target(104);
    auto p = requirePlan(f, 104);
    checkPlan(p, 104, 103, {102,103}, 4, 4, 4, false, 0, 0, 4, 4, 0);
    f.state.units[0].mp = 7; requireRefusal(f, 104);
    f.state.units[0].mp = 8; f.state.units[0].weaponIdx = 2; f.state.units[0].formation = 1;
    p = requirePlan(f, 104);
    checkPlan(p, 104, 101, {}, 0, 0, 8, false, 0, 1, 8, 4, 4);
    f.state.moveUnit(1, 405); f.setTile(405, 3);
    CHECK(hexDistance(101, 405) == 6);
    requireRefusal(f, 405);
}

TEST_CASE("Planner rejects post-move and post-form one MP", "[stage13][approach]") {
    ApproachFixture f;
    f.corridor({101,102,103}); f.setTile(102, 2);
    f.costs({{2,-1,6,3}, {1,-1,8,1}});
    f.state.units[0].formation = 0; f.target(103);
    const auto movement = previewMovePath(f.state, 0, std::vector<int>{102}, f.types, f.map, f.tiles, f.terrain, f.trans);
    REQUIRE(movement.result.ok); CHECK(movement.terrainCost == 3);
    CHECK(movement.executionDebit == 4); CHECK(movement.resultMp == 0);
    requireRefusal(f, 103);
    f.state.moveUnit(1, 102); f.setTile(101, 2); f.setTile(102, 1);
    f.costs({{2,-1,7,3}, {1,-1,8,1}});
    const auto form = computeAttackFormationPreview(101, 0, 4, 0, 0, f.types, f.weapons, f.map, f.tiles, f.terrain, f.trans);
    REQUIRE(form.ok); CHECK(form.cost == 3); CHECK(form.resultFormation == 1); CHECK(form.resultMp == 0);
    requireRefusal(f, 102);
    CHECK_FALSE(attackEligibilityFrom(f.state, 0, 101, 4, 102, f.types, f.weapons, f.map, f.tiles, f.terrain, f.trans,
                                      AttackEligibilityOptions{})
                    .ok);
}

TEST_CASE("Formation collapse and fatigue run exactly once after successful preflight", "[stage13][approach]") {
    ApproachFixture f;
    f.corridor({101,102}); f.setTile(101, 2);
    // O-Form/H-Form (cols 17/18) differ by formation, as on grass infantry (column 3/1, line 2/0): the
    // fatigue reads the PRE-flip row (0045dc00 rolls 466870/466730 at 45de0a/45de15, 414c40 reading
    // +0xb0 at 414c93, before the flip at 45de30..45de4f).
    f.costs({{2,-1,7,3}, {2,0,17,3}, {2,0,18,1}, {2,1,17,2}, {2,1,18,0}, {1,-1,8,1}});
    f.state.units[0].formation = 0; f.state.units[0].dugIn = true; f.target(102);
    const auto before = f.state;
    for (bool automatic : {false, true}) {
        auto state = before;
        UndoStack undo;
        DecrementLog log;
        const StatRollInputs fatigue{/*difficulty=*/0, /*timeOfDayBonus=*/0, &log};
        const auto r = automatic
            ? prepareAttackFormation(state, 0, f.tables(), fatigue)
            : applyFormationToggle(state, 0, f.tables(), &undo, fatigue);
        REQUIRE(r.ok); CHECK(state.units[0].formation == 1); CHECK(state.units[0].mp == 0);
        CHECK_FALSE(state.units[0].dugIn);
        // One kind-2 pair, health first, from the formation-0 row: H-Form 1 and O-Form 3 give f(1, 65) = 1
        // and f(3, 65) = 3 (the post-flip row would give 0 and 2; a second application 88 / 84).
        CHECK(state.units[0].stat7 == 87); CHECK(state.units[0].stat8 == 89);
        CHECK(log == DecrementLog{{0, DecrementSource::kFormFatigue, 2, 8, 1, 65, 90, 89},
                                  {0, DecrementSource::kFormFatigue, 2, 7, 3, 65, 90, 87}});
        if (!automatic) { REQUIRE(undo.undoLast(state)); CHECK(state == before); CHECK(undo.empty()); }
    }
    rules_test::ScriptedRng rng({0});
    UndoStack undo;
    UndoEntry entry; entry.unitIdx = 0; entry.before = before.units[0]; undo.push(entry);
    auto result = resolveAttack(f.state, 0, 102, {f.types, f.weapons, f.map, f.tiles, f.terrain, f.trans}, rng, &undo);
    CHECK_FALSE(result.ok); CHECK(f.state == before); CHECK(rng.calls.size() == 0);
    CHECK(f.state.units[0].stat7 == 90); CHECK(f.state.units[0].stat8 == 90);
    REQUIRE(undo.undoLast(f.state)); CHECK(f.state == before); CHECK(undo.empty());
}

TEST_CASE("#312: formation changes refresh morale again only for a visible unit", "[stage16][fire-terms]") {
    ApproachFixture f;
    f.corridor({101,102}); f.setTile(101, 2);
    // The same fatigue as above, with Morale (col 16) +4 in column and -4 in line.
    f.costs({{2,-1,7,3}, {2,0,17,3}, {2,0,18,1}, {2,1,17,2}, {2,1,18,0}, {1,-1,8,1}, {2,0,16,4}, {2,1,16,-4}});
    f.state.units[0].formation = 0; f.target(102);
    f.state.fogOfWar = true;
    f.state.units[0].spotted = false;
    int expectedMorale = 72;
    SECTION("human unit") {}
    SECTION("spotted computer unit") {
        f.state.aiControlled[0] = true;
        f.state.units[0].spotted = true;
    }
    SECTION("unspotted computer unit") {
        f.state.aiControlled[0] = true;
        expectedMorale = 80;
    }
    SECTION("full visibility") {
        f.state.aiControlled[0] = true;
        f.state.fogOfWar = false;
    }
    const auto before = f.state;
    REQUIRE(before.units[0].stat9 == 90);
    for (bool automatic : {false, true}) {
        auto state = before;
        UndoStack undo;
        const auto r = automatic ? prepareAttackFormation(state, 0, f.tables(), kBeginnerNoLog)
                                 : applyFormationToggle(state, 0, f.tables(), &undo, kBeginnerNoLog);
        REQUIRE(r.ok); REQUIRE(state.units[0].stat7 == 87); REQUIRE(state.units[0].stat8 == 89);
        // round((87*2.5 + u6 1*1.5 + 89*2.5 + 90*1.5 + 90*2.0) * 0.1) = round(75.65) = 76, no attrition,
        // history or weapon term. The first store gives 80. A visible panel then stores 76 - 4.
        CHECK(state.units[0].stat9 == expectedMorale);
        if (!automatic) { REQUIRE(undo.undoLast(state)); CHECK(state == before); }
    }
}

TEST_CASE("Planner skips cheaper infeasible endpoint", "[stage13][approach]") {
    const auto f = alternatives(false);
    const auto p = requirePlan(f, 303);
    // The approach path: 201 (direction 2 from 101) is queued before 102 (direction 3) at the same cost, so
    // the flood expands it first and 202, then 203, take their predecessors through it (0045e340, #231).
    checkPlan(p, 303, 203, {201,202,203}, 3, 3, 3, true, 1, 1, 2, 2, 0);
    const auto range = legalMoves(f.state, 0, f.types, f.map, f.tiles, f.terrain, f.trans);
    CHECK(range.at(202) == 2); CHECK(range.at(203) == 3);
}

TEST_CASE("Planner feasible ties use hex ID", "[stage13][approach]") {
    const auto f = alternatives(true);
    const auto p = requirePlan(f, 303);
    checkPlan(p, 303, 202, {201,202}, 3, 3, 3, true, 1, 1, 2, 2, 0);  // path: insertion order (#231)
}

TEST_CASE("Planner terrain road climb prices remain distinct", "[stage13][approach]") {
    ApproachFixture f;
    f.corridor({101,102,103}); f.setTile(102, 4);
    f.hex(102).roadCode = 1100000; f.hex(102).elevGrid = 2;
    f.costs({{4,-1,6,3}, {4,-1,5,2}});
    f.state.units[0].unitTypeIdx = 3; f.state.units[0].mp = 10; f.target(103);
    auto p = requirePlan(f, 103);
    checkPlan(p, 103, 102, {102}, 4, 4, 6, false, 0, 1, 6, 2, 4);
    f.hex(102).roadCode = 0;
    p = requirePlan(f, 103);
    checkPlan(p, 103, 102, {102}, 5, 5, 5, false, 0, 1, 5, 2, 3);
}

TEST_CASE("Planner whole-set refusals are pure", "[stage13][approach]") {
    ApproachFixture f;
    f.corridor({101,102,103}); f.target(103);
    SECTION("invalid attacker") { requireRefusal(f, 103, -1); requireRefusal(f, 103, 2); }
    SECTION("invalid target map address") { requireRefusal(f, -1); requireRefusal(f, 500); requireRefusal(f, 106); }
    SECTION("invalid attacker map address") { f.state.moveUnit(0, 500); requireRefusal(f, 103); }
    SECTION("absent attacker") { f.state.units[0].men = 0; f.state.rebuildUnitIndex(); requireRefusal(f, 103); }
    SECTION("wrong side") { f.state.currentSide = 1; requireRefusal(f, 103); }
    SECTION("missing target") { requireRefusal(f, 104); }
    SECTION("friendly target") { f.state.units[1].side = 0; requireRefusal(f, 103); }
    SECTION("dead target") { f.state.units[1].men = 0; f.state.rebuildUnitIndex(); requireRefusal(f, 103); }
    SECTION("fired") { f.state.units[0].fired = true; requireRefusal(f, 103); }
    SECTION("supply") { f.state.units[0].supply = 0; requireRefusal(f, 103); }
    SECTION("unreachable") { f.setTile(102, 999); requireRefusal(f, 103); }
    SECTION("routed approach") { f.state.units[0].outcomeCode = 2; requireRefusal(f, 103); }
    SECTION("ranged deployment before reach") {
        f.state.units[0].weaponIdx = 2; f.state.units[0].formation = 0;
        f.state.moveUnit(1, 405);
        requireRefusal(f, 405);
        CHECK(f.plan(405).result.refusal == AttackRefusal::kLimbered);
        CHECK(f.plan(405).result.reason.empty());
    }
}

TEST_CASE("Repeated plans preserve complete state and semantic fields", "[stage13][approach]") {
    const auto f = alternatives(false);
    const auto before = f.state;
    const auto first = requirePlan(f, 303);
    for (int i = 0; i < 3; ++i) {
        auto p = requirePlan(f, 303);
        checkPlan(p, 303, 203, {201,202,203}, 3, 3, 3, true, 1, 1, 2, 2, 0);
        CHECK(equivalentAttackPlan(first, p)); CHECK(f.state == before);
    }
}

TEST_CASE("Equivalent attack plans compare every semantic field", "[stage13][approach]") {
    const auto original = requirePlan(alternatives(false), 303);
    CHECK(equivalentAttackPlan(original, original));
    const std::vector<std::function<void(AttackPlan&)>> changes = {
        [](auto& p) { ++p.attackerIdx; }, [](auto& p) { ++p.targetHexId; }, [](auto& p) { ++p.fromHexId; },
        [](auto& p) { ++p.movement.originHexId; }, [](auto& p) { ++p.movement.destinationHexId; },
        [](auto& p) { std::swap(p.movement.path[0], p.movement.path[1]); },
        [](auto& p) { p.movement.path.push_back(204); }, [](auto& p) { ++p.movement.terrainCost; },
        [](auto& p) { ++p.movement.executionDebit; }, [](auto& p) { ++p.movement.resultMp; },
        [](auto& p) { p.needsReform = !p.needsReform; }, [](auto& p) { ++p.formationCost; },
        [](auto& p) { ++p.resultFormation; }, [](auto& p) { ++p.mpAfterFormation; },
        [](auto& p) { p.attackCostResolved = !p.attackCostResolved; }, [](auto& p) { ++p.attackCost; },
        [](auto& p) { ++p.mpAfterAttackBudget; }, [](auto& p) { ++p.finalAttackMp; }
    };
    for (size_t i = 0; i < changes.size(); ++i) {
        INFO("changed field " << i);
        auto changed = original; changes[i](changed);
        CHECK_FALSE(equivalentAttackPlan(original, changed));
        CHECK_FALSE(equivalentAttackPlan(changed, original));
    }
    auto reason = original; reason.movement.result.reason = "presentation only";
    CHECK(equivalentAttackPlan(original, reason));
}

TEST_CASE("Direct attack never relocates to rescue its formation budget", "[stage13][approach]") {
    ApproachFixture f;
    f.corridor({101,102,201}); f.setTile(101, 2);
    f.costs({{2,-1,7,4}}); f.state.units[0].formation = 0; f.state.units[0].mp = 6; f.target(102);
    // Direct Form4 leaves2 and succeeds; making it Form5 collapses the last
    // MP, even though moving to201 for Move1+Form1+Attack2 would succeed.
    checkPlan(requirePlan(f,102), 102,101,{},0,0,6,true,4,1,2,2,0);
    f.costs({{2,-1,7,5}});
    REQUIRE(attackEligibilityFrom(f.state, 0, 201, 5, 102, f.types, f.weapons, f.map, f.tiles, f.terrain, f.trans,
                                  AttackEligibilityOptions{})
                .ok);
    requireRefusal(f,102);
}

TEST_CASE("Attack budget preserves raw negative zero and unresolved semantics", "[stage13][approach]") {
    ApproachFixture f;
    f.corridor({101,102}); f.target(102);
    for (int cost : {-2,0,3}) {
        f.costs({{1,-1,8,cost}});
        auto p = requirePlan(f,102);
        checkPlan(p,102,101,{},0,0,4,false,0,1,4,cost,4-cost);
    }
    // A remainder of one in the attack budget is not a movement debit.
    auto p = requirePlan(f,102); CHECK(p.mpAfterAttackBudget == 1); CHECK(p.finalAttackMp == 0);
    f.setTile(102, 999);  // zero word, no terrain modifier
    p = requirePlan(f,102);
    CHECK(p.attackCostResolved); CHECK(p.attackCost == 0);
    f.hex(102).u2 = 0x100000;  // nonzero word absent from the fixture's TRANSFX table
    p = requirePlan(f,102);
    CHECK_FALSE(p.attackCostResolved); CHECK(p.attackCost == 0);
    CHECK(p.mpAfterFormation == 4); CHECK(p.mpAfterAttackBudget == 4);

    // Movement collapse remains distinct from raw attack budgeting even on
    // successful plans with a resolved, free Attack.
    f.state.moveUnit(1,103); f.setTile(102, 2); f.setTile(103, 1);
    f.costs({{2,-1,6,3}, {1,-1,8,0}});
    p = requirePlan(f,103);
    checkPlan(p,103,102,{102},3,4,0,false,0,1,0,0,0);
}
