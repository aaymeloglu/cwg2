// #333: a human Engineer's bridge through the battle screen (004bc390 case 0 and 0044cda0's tail).
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string>
#include <vector>

#include "battle_screen_test_util.h"
#include "corpus_util.h"
#include "rules/battle_state.h"
#include "shell/battle_restore.h"
#include "shell/prefs.h"
#include "shell/screens/battle_screen.h"
#include "shell/screens/battle_screen_test_api.h"
#include "shell_test_util.h"

using namespace cwg2;
using cwg2::test::Harness;
using cwg2::test::pressDigIn;

namespace {

const std::string kTypes =
    "ID\tGfx id#\tclass\tStack\t3Sizes?\tDescription\tForm Change\tMP\r\n"
    "9001\t1\t4\t1\t0\tInfantry\t1\t5\r\n"
    "9005\t1\t2\t1\t0\tEngineer\t1\t5\r\n"
    "9006\t1\t5\t1\t0\tSlow\t1\t5\r\n";

std::string terrFxRows(int id, const char* name, int unitClass, int move = 1) {
    std::string rows;
    for (const int formation : {0, 1})
        rows += std::to_string(id) + '\t' + name + '\t' + std::to_string(unitClass) + '\t' + std::to_string(formation) +
                "\tTest\t0\t" + std::to_string(move) + "\t3\t0\t3\t" + std::to_string(formation) +
                "\t1\t0\t-1\t2\t0\t0\t3\t1\t0\t0\t-8\t-8\t0\t0\t8\t14\t" + name + "\tTest\r\n";
    return rows;
}

// A River overlay (774) and a Pontoon row (1168), each accepting any code, their TRANSFX words, and
// TERRFX rows whose Dig In? is 1 in formation 1 only, as the shipped River and Pontoon rows. Grass
// costs class 5 (type 9006) 9 MP to enter.
struct RiverHarness : Harness {
    Prefs prefs;
    explicit RiverHarness(bool autoSelect) : Harness(test::kWeaponText, kTypes) {
        prefs.autoSelectNextUnit = autoSelect;
        ctx.prefs = &prefs;
        const char* any = "\t9999999\t9999999\t9999999\t9999999\t9999999\t9999999\t0\r\n";
        test::writeTextFile(dir / "SPREAD" / "TILEINFO.TXT",
                            test::kTileInfoText + "774\t64\tRiver\t0\t0\t0\t9999999\t0\t1" + any +
                                "1168\t8192\tPontoon\t0\t0\t0\t9999999\t0\t1" + any);
        test::writeTextFile(dir / "SPREAD" / "TRANSFX.TXT",
                            test::kTransFxText + "64\t13\t4\t0\tRiver\t\t\r\n" + "8192\t20\t11\t0\tPontoon\t\t\r\n" +
                                "65\t0\t4\t0\tGrass/River\t\t\r\n" + "8257\t0\t11\t0\tGrass/Pontoon/River\t\t\r\n");
        test::writeTextFile(dir / "SPREAD" / "TERRFX.TXT", test::kTerrFxText + terrFxRows(1, "Grass", 2) +
                                                               terrFxRows(13, "River", 2) + terrFxRows(20, "Pontoon", 2) +
                                                               terrFxRows(1, "Grass", 5, /*move=*/9));
    }
};

// State indices (roster order). The queue takes class 4 before class 2: A, B, C, then the Engineer.
constexpr int kEngineer = 0, kUnion = 1, kA = 2, kB = 3, kC = 4;

// makeSet()'s two corps with the Confederate unit an Engineer in formation 1 on a river at 505, plus
// three Confederate infantry. `engineerLast` moves the Engineer to the end of the roster.
BattleModel riverModel(bool withInfantry = true, bool engineerLast = false) {
    ScenarioSet set = test::makeSet();
    std::vector<UnitRecord> units = set.roster.units;
    units[0].unitTypeId = 9005;
    units[0].formation = 1;
    units[1].unitTypeId = 9001;
    if (withInfantry) {
        int id = 3;
        for (const int hex : {707, 909, 1111}) {
            UnitRecord u = set.roster.units[0];
            u.id = id++;
            u.unitTypeId = 9001;
            u.hexId = hex;
            units.push_back(u);
        }
    }
    if (engineerLast) std::rotate(units.begin(), units.begin() + 1, units.end());
    const auto parse = [](const std::string& text, const char* name) {
        return parseSpreadTable(reinterpret_cast<const uint8_t*>(text.data()), text.size(), name);
    };
    set.roster = resolveRoster(units, {}, set.roster.orgs, parse(kTypes, "UNITTYPE.TXT"),
                               parse(test::kWeaponText, "WEAPON.TXT"));
    MapHex& river = set.map.hexes[size_t(5 * 30 + 5)];
    river.u2 = 0x41;
    river.list3 = {774, kNoOverlayId, kNoOverlayId, kNoOverlayId};
    river.u13 = 2100000;
    return test::buildFixtureModel(std::move(set));
}

int selected(const BattleScreen& s) { return s.model().selectedUnit.value_or(-1); }

void enterWithEngineer(BattleScreen& s, Harness& h) {
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(s.devSelectHex(505));
}

}  // namespace

TEST_CASE("A bridge deletes the Engineer and selects one unit past the next queued unit; the next roster "
          "record, able to act, is left alone [RE 004bc390 4bc5e6..4bc660, 0044a3e0, 0044cda0 44ce5d]",
          "[stage333][river]") {
    RiverHarness h(/*autoSelect=*/true);
    BattleScreen s(riverModel());
    enterWithEngineer(s, h);
    std::vector<double> holds;
    int redraws = 0;
    h.ctx.redraw = [&] {
        ++redraws;
        CHECK(holds.empty());
        CHECK(s.model().state.pontoonEdits == std::vector<int>{505});
        CHECK(selected(s) == kB);  // second queue pick already stored (4bc604)
        IndexedFramebuffer fb;
        s.render(h.ctx, fb);
    };
    h.ctx.holdAudio = [&](double seconds) {
        CHECK(redraws == 1);
        if (holds.empty()) CHECK_FALSE(s.hud().lastSelected(0));
        else CHECK(s.hud().lastSelected(0) == kB);
        holds.push_back(seconds);
    };
    const int engineerIdx = selected(s);
    REQUIRE(s.model().state.units[size_t(engineerIdx)].hexId == 505);
    REQUIRE(pressDigIn(s, h.ctx));
    const BattleState& st = s.model().state;
    const int engineer = engineerIdx;
    REQUIRE(st.units[size_t(engineer)].outcomeCode == kOutcomeExited);
    CHECK(st.pontoonEdits == std::vector<int>{505});
    CHECK(selected(s) == kB);  // the first pick was A; the second, after the delete, steps on to B
    CHECK(s.hud().lastSelected(0) == kB);
    CHECK_FALSE(BattleScreenTestApi::unitCycleForTest(s).isDone(kB));
    CHECK(st.units[kUnion].mp == 5);
    CHECK(s.undoEmpty());
    CHECK(holds == std::vector<double>{0.300, 0.300});  // 4bc64d, then 44ce55
}

TEST_CASE("After a bridge the next roster record that cannot act loses its MP, and Auto-Select skips the new "
          "selection [RE 0044cda0 44ce5d..44ceb4, 0044a670, 0044a5d0]",
          "[stage333][river]") {
    for (const bool autoSelect : {false, true}) {
        CAPTURE(autoSelect);
        RiverHarness h(autoSelect);
        BattleModel m = riverModel();
        m.state.units[kUnion].unitTypeIdx = 2;  // type 9006: 1 MP buys no step, formation change or attack
        m.state.units[kUnion].mp = 1;
        BattleScreen s(std::move(m));
        enterWithEngineer(s, h);
        REQUIRE(pressDigIn(s, h.ctx));
        CHECK(s.model().state.units[kUnion].mp == 0);
        CHECK(selected(s) == (autoSelect ? kC : kB));
        CHECK(BattleScreenTestApi::unitCycleForTest(s).isDone(kB) == autoSelect);
    }
}

TEST_CASE("With no record after the Engineer, Auto-Select still skips the new selection "
          "[RE 0044cda0 44ce5d: the stale slot's MP is 0]",
          "[stage333][river]") {
    RiverHarness h(/*autoSelect=*/true);
    BattleScreen s(riverModel(/*withInfantry=*/true, /*engineerLast=*/true));
    enterWithEngineer(s, h);
    const int engineer = selected(s);
    REQUIRE(engineer == 4);
    REQUIRE(pressDigIn(s, h.ctx));
    REQUIRE(s.model().state.units[size_t(engineer)].outcomeCode == kOutcomeExited);
    // Roster now Union, A, B, C (indices 0..3): queue A, B, C; first pick A, second B, then Skip -> C.
    CHECK(selected(s) == 3);
    CHECK(BattleScreenTestApi::unitCycleForTest(s).isDone(2));
}

TEST_CASE("A bridge built by a side's last unit ends the battle [RE 0046c670 46c810, DEVIATION #83]",
          "[stage333][river]") {
    RiverHarness h(/*autoSelect=*/false);
    BattleScreen s(riverModel(/*withInfantry=*/false));
    enterWithEngineer(s, h);
    std::vector<double> holds;
    h.ctx.holdAudio = [&](double seconds) {
        CHECK_FALSE(s.overlayOpen());
        holds.push_back(seconds);
    };
    REQUIRE(pressDigIn(s, h.ctx));
    CHECK(holds == std::vector<double>{0.300});  // 4bc64d even without a new selection
    CHECK(s.model().state.units[kEngineer].outcomeCode == kOutcomeExited);
    CHECK(s.overlayOpen());  // the endgame report
}

TEST_CASE("Taking a bridge down keeps the Engineer selected and runs its own order tail [RE 004bc390 case 1]",
          "[stage333][river]") {
    RiverHarness h(/*autoSelect=*/false);
    BattleModel m = riverModel();
    MapHex& river = m.set.map.hexes[size_t(5 * 30 + 5)];
    river.u2 = 0x2041;
    river.list3 = {774, 1168, kNoOverlayId, kNoOverlayId};
    BattleScreen s(std::move(m));
    enterWithEngineer(s, h);
    std::vector<double> holds;
    h.ctx.holdAudio = [&](double seconds) { holds.push_back(seconds); };
    REQUIRE(pressDigIn(s, h.ctx));
    CHECK(holds == std::vector<double>{0.300, 0.300});
    const BattleState& st = s.model().state;
    CHECK(st.units[kEngineer].outcomeCode == kOutcomeActive);
    CHECK(st.units[kEngineer].mp == 0);
    CHECK(s.model().set.map.hexes[size_t(5 * 30 + 5)].u2 == 0x41);
    CHECK(selected(s) == kEngineer);
    CHECK(BattleScreenTestApi::unitCycleForTest(s).isDone(kEngineer));
}

TEST_CASE("A saved bridge is rebuilt when the battle is loaded from the scenario files [#333, battle_restore]",
          "[stage333][river]") {
    AppContext ctx;
    ctx.paths = test::bundledGamePaths();
    const auto manifest = findScenarioManifestByStem(ctx.paths, "MCDL1");
    BattleScreen s(BattleModel(loadScenarioSet(ctx.paths, manifest)));
    SaveGame save = s.buildSaveGame();
    save.scenarioStem = "MCDL1";
    save.displayName = "Bridge";
    save.state.pontoonEdits = {22};
    const RestoredSave restored = restoreSave(ctx.paths, manifest, save);
    CHECK(hexAt(restored.battle.model.set.map, 22)->u2 == 0x2041);
}

TEST_CASE("After a bridge, the next roster record of the Engineer's side that cannot act is flagged done in "
          "the queue [RE 0044cda0 44ce88, 0044a630]",
          "[stage333][river]") {
    RiverHarness h(/*autoSelect=*/false);
    BattleModel m = riverModel();
    // Roster E, U, A, B, C: make A the record after the Engineer by swapping it with U.
    std::swap(m.state.units[kUnion].rosterIndex, m.state.units[kA].rosterIndex);
    m.state.units[kA].unitTypeIdx = 2;  // type 9006 (class 5): queued last, and 1 MP buys nothing
    m.state.units[kA].mp = 1;
    BattleScreen s(std::move(m));
    enterWithEngineer(s, h);
    REQUIRE(pressDigIn(s, h.ctx));
    CHECK(s.model().state.units[kA].mp == 0);
    CHECK(BattleScreenTestApi::unitCycleForTest(s).isDone(kA));
    CHECK(selected(s) == kB);  // queue B, C, E, A: first pick A, then past A to B
}
