#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <set>
#include <vector>

#include "battle_screen_test_util.h"
#include "corpus_util.h"
#include "gamedata/game_set.h"
#include "rules/battle_state.h"
#include "rules/movement.h"
#include "rules_test_util.h"
#include "shell/prefs.h"
#include "shell/screens/battle_screen.h"
#include "shell/screens/battle_screen_test_api.h"
#include "shell/screens/load_save_screen.h"
#include "shell/screens/unit_cycle.h"
#include "shell_test_util.h"
#include "ui/menu_bar.h"

// Stage 45 (#164, #165, #175): the unit queue and Select Next / Previous / Skip / Centre.
// re/notes/stage45-pins-unit-cycling.md.

using namespace cwg2;
using cwg2::test::Harness;
using cwg2::test::clickMenuItem;
using cwg2::test::installMenuFont;
using cwg2::test::pressDigIn;
using cwg2::test::pressHudButton;
using cwg2::test::typeOrderKey;
using cwg2::test::makeSet;

namespace {

// State indices of cycleModel()'s units (roster order).
constexpr int kA = 0;      // Confederate infantry (class 4) at 505
constexpr int kUnion = 1;  // Union infantry at 1010
constexpr int kB = 2;      // Confederate cavalry (class 1) at 2020
constexpr int kC = 3;      // Confederate specialist (class 3) at 808
constexpr int kD = 4;      // Confederate infantry (class 4) at 1505

// makeSet()'s two corps plus three more Confederate units of the one corps. 00449cb0's class passes
// (4 ... 3 ... 1), roster order within a class, queue them A, D, C, B.
BattleModel cycleModel(int firstPlayer = 0) {
    ScenarioSet set = makeSet();
    std::vector<UnitRecord> units = set.roster.units;
    const auto add = [&](int id, int typeId, int hexId) {
        UnitRecord u = units[0];
        u.id = id;
        u.unitTypeId = typeId;
        u.hexId = hexId;
        units.push_back(u);
    };
    add(3, 9002, 2020);
    add(4, 9004, 808);
    add(5, 9001, 1505);
    set.roster = cwg2::test::resolveTestRoster(units, set.roster.orgs);
    set.info.firstPlayer = firstPlayer;
    return cwg2::test::buildFixtureModel(std::move(set));
}

// The Auto-Select Next Unit option off, for the cases that read what an order alone does.
struct ManualHarness : Harness {
    Prefs prefs;
    ManualHarness() {
        prefs.autoSelectNextUnit = false;
        ctx.prefs = &prefs;
    }
};

// The option on (it ships off: Prefs).
struct AutoHarness : Harness {
    Prefs prefs;
    AutoHarness() {
        prefs.autoSelectNextUnit = true;
        ctx.prefs = &prefs;
    }
};

void enterPastModal(BattleScreen& s, Harness& h) {
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
}

int selected(const BattleScreen& s) { return s.model().selectedUnit.value_or(-1); }

// The selection after each of `keys`, in order.
std::vector<int> press(BattleScreen& s, Harness& h, const std::string& keys) {
    std::vector<int> seen;
    for (const char c : keys) {
        s.handleEvent(h.ctx, UiEvent::text(c));
        seen.push_back(selected(s));
    }
    return seen;
}

std::vector<int> queueOf(BattleScreen& s) {
    std::vector<int> q;
    for (const UnitCycle::Entry& e : BattleScreenTestApi::unitCycleForTest(s).entries()) q.push_back(e.unitIdx);
    return q;
}

// Where 004b7660's formula puts the camera for `hexId`.
std::pair<int, int> centredScroll(const BattleScreen& s, int hexId) {
    Camera c = *s.camera();
    c.scrollTo(hexId / 100 - Camera::kHalfSpanX / 2, hexId % 100 - Camera::kHalfSpanY / 2);
    return {c.scrollCol(), c.scrollRow()};
}
std::pair<int, int> scrollOf(const BattleScreen& s) { return {s.camera()->scrollCol(), s.camera()->scrollRow()}; }

// Clicks the Game Controls entry for `cmd` through the shown menu bar.
void clickMenu(BattleScreen& s, Harness& h, int cmd) { REQUIRE(clickMenuItem(s, h.ctx, cmd)); }

bool done(BattleScreen& s, int unitIdx) {
    for (const UnitCycle::Entry& e : BattleScreenTestApi::unitCycleForTest(s).entries())
        if (e.unitIdx == unitIdx) return e.done;
    FAIL("unit " << unitIdx << " is not in the queue");
    return false;
}

// cycleModel() with a dead end at 508 for A (505, MP 5): the column 505..507 stands 5 higher than 508,
// and 508's other neighbours do not resolve. Three steps down leave MP 2, short of the climb back (1 + 5),
// of Form (3) and of Attack (0, never affordable): 0044a670 says spent.
BattleModel deadEndModel() {
    BattleModel m = cycleModel();
    const auto hex = [&](int col, int row) -> MapHex& { return m.set.map.hexes[size_t(col * 30 + row)]; };
    for (const auto& [col, row] : hexNeighbors(5, 8))
        if (!(col == 5 && row == 7)) hex(col, row).u2 = 0;
    for (const int row : {5, 6, 7}) hex(5, row).elevGrid = 5;
    return m;
}

}  // namespace

TEST_CASE("the queue is org, then class pass, then roster order, and the half start selects its head",
          "[stage45][cycle]") {
    Harness h;
    BattleScreen s(cycleModel());
    enterPastModal(s, h);
    CHECK(queueOf(s) == std::vector<int>{kA, kD, kC, kB});
    CHECK(selected(s) == kA);
    CHECK(BattleScreenTestApi::unitCycleForTest(s).front() == kA);  // the front of the same walk
}

TEST_CASE("Next walks the queue forward and wraps, Previous backward, each centring on the pick",
          "[stage45][cycle]") {
    Harness h;
    BattleScreen s(cycleModel());
    enterPastModal(s, h);
    const BattleState& st = s.model().state;
    for (const int unit : press(s, h, "=")) {
        CHECK(unit == kD);
        CHECK(scrollOf(s) == centredScroll(s, st.units[kD].hexId));
    }
    CHECK(s.hud().lastSelected(0) == kD);  // the panel follows (selectUnit's funnel)
    CHECK(press(s, h, "===") == std::vector<int>{kC, kB, kA});  // wraps
    CHECK(scrollOf(s) == centredScroll(s, st.units[kA].hexId));
    CHECK(press(s, h, "-") == std::vector<int>{kB});            // wraps backward
    CHECK(scrollOf(s) == centredScroll(s, st.units[kB].hexId));
    CHECK(scrollOf(s) != centredScroll(s, st.units[kA].hexId));  // the fixture's hexes centre apart
    CHECK(press(s, h, "--") == std::vector<int>{kC, kD});
}

TEST_CASE("accelerator table 107: = N and numpad plus are Next, - P and numpad minus Previous",
          "[stage45][cycle]") {
    Harness h;
    BattleScreen s(cycleModel());
    enterPastModal(s, h);
    CHECK(press(s, h, "=nN+") == std::vector<int>{kD, kC, kB, kA});
    CHECK(press(s, h, "-pP") == std::vector<int>{kB, kC, kD});
}

TEST_CASE("the menu's Select Next / Previous Unit are enabled and dispatch", "[stage45][cycle]") {
    Harness h;
    installMenuFont(h.ctx);
    BattleScreen s(cycleModel());
    enterPastModal(s, h);
    for (const int cmd : {menu_cmd::kSelectNextUnit, menu_cmd::kSelectPreviousUnit}) CHECK(s.menuBar().enabled(cmd));
    clickMenu(s, h, menu_cmd::kSelectNextUnit);
    CHECK(selected(s) == kD);
    clickMenu(s, h, menu_cmd::kSelectNextUnit);
    CHECK(selected(s) == kC);
    clickMenu(s, h, menu_cmd::kSelectPreviousUnit);
    CHECK(selected(s) == kD);
}

TEST_CASE("Next and Previous skip entries flagged done; with every other entry done the selection stays",
          "[stage45][cycle]") {
    Harness h;
    BattleScreen s(cycleModel());
    enterPastModal(s, h);
    UnitCycle& cycle = BattleScreenTestApi::unitCycleForTest(s);
    cycle.setDone(kD, true);
    CHECK(press(s, h, "=") == std::vector<int>{kC});
    CHECK(press(s, h, "-") == std::vector<int>{kA});
    cycle.setDone(kC, true);
    cycle.setDone(kB, true);
    cycle.setDone(kA, true);  // the selection itself: 0044a3e0 returns it, done or not
    CHECK(press(s, h, "=-") == std::vector<int>{kA, kA});
}

TEST_CASE("membership is fixed at the build: a unit that runs out of MP mid-half stays in the cycle (N6)",
          "[stage45][cycle]") {
    Harness h;
    BattleModel m = cycleModel();
    m.state.units[kC].mp = 0;  // no MP at the half start: never queued (Q5)
    BattleScreen s(std::move(m));
    enterPastModal(s, h);
    CHECK(queueOf(s) == std::vector<int>{kA, kD, kB});
    BattleScreenTestApi::modelForTest(s).state.units[kD].mp = 0;
    CHECK(press(s, h, "==") == std::vector<int>{kD, kB});
}

TEST_CASE("DEVIATION row 27: a selection outside the queue, or none, starts from the head", "[stage45][cycle]") {
    Harness h;
    BattleScreen s(cycleModel());
    enterPastModal(s, h);
    REQUIRE(s.devSelectHex(1010));  // the enemy: never in the queue
    CHECK(press(s, h, "=") == std::vector<int>{kA});  // the original deselects and goes dead
    REQUIRE(s.devSelectHex(1010));
    CHECK(press(s, h, "-") == std::vector<int>{kA});
    BattleScreenTestApi::modelForTest(s).selectedUnit.reset();
    CHECK(press(s, h, "=") == std::vector<int>{kA});

    UnitCycle& cycle = BattleScreenTestApi::unitCycleForTest(s);
    cycle.setDone(kA, true);
    REQUIRE(s.devSelectHex(1010));
    CHECK(press(s, h, "=") == std::vector<int>{kD});  // the first not done from the head
    REQUIRE(s.devSelectHex(1010));
    CHECK(press(s, h, "-") == std::vector<int>{kB});  // backward from the head
    for (const int u : {kD, kC, kB}) cycle.setDone(u, true);
    REQUIRE(s.devSelectHex(1010));
    CHECK(press(s, h, "=-") == std::vector<int>{kUnion, kUnion});  // nothing to pick: never deselected
}

TEST_CASE("a queue emptied mid-half leaves the selection alone", "[stage45][cycle]") {
    Harness h;
    BattleModel m = cycleModel();
    BattleScreen s(std::move(m));
    enterPastModal(s, h);
    auto& model = BattleScreenTestApi::modelForTest(s);
    for (const int u : {kA, kB, kC, kD}) model.state.units[size_t(u)].mp = 0;
    BattleScreenTestApi::unitCycleForTest(s).reset();
    s.update(h.ctx, 0.01);
    CHECK(queueOf(s).empty());
    REQUIRE(s.devSelectHex(808));
    CHECK(press(s, h, "=-") == std::vector<int>{kC, kC});
}

TEST_CASE("a unit leaving the roster rebuilds the queue for the current player and forgets every done flag",
          "[stage45][cycle]") {
    Harness h;
    BattleScreen s(cycleModel());
    enterPastModal(s, h);
    UnitCycle& cycle = BattleScreenTestApi::unitCycleForTest(s);
    BattleState& st = BattleScreenTestApi::modelForTest(s).state;
    cycle.setDone(kD, true);
    st.units[kB].mp = 0;  // spent since the build
    SECTION("one of the player's own") {
        st.units[kC].outcomeCode = kOutcomeRemoved;
        CHECK(press(s, h, "=") == std::vector<int>{kD});  // D's flag is gone (ruling 2: ported)
        CHECK(queueOf(s) == std::vector<int>{kA, kD});   // without C, and without B, now out of MP
    }
    SECTION("DEVIATION row 28: an enemy's delete still builds the current player's queue") {
        st.units[kUnion].outcomeCode = kOutcomeRemoved;
        CHECK(press(s, h, "=") == std::vector<int>{kD});
        CHECK(queueOf(s) == std::vector<int>{kA, kD, kC});
    }
}

TEST_CASE("the next half builds the new side's queue", "[stage45][cycle]") {
    Harness h;
    BattleScreen s(cycleModel());
    enterPastModal(s, h);
    BattleScreenTestApi::unitCycleForTest(s).setDone(kD, true);
    BattleState& st = BattleScreenTestApi::modelForTest(s).state;
    st.currentSide = 1;  // the flip, as TurnController::startNextHalf leaves it
    s.handleEvent(h.ctx, UiEvent::mouseMove(5, 5));
    CHECK(queueOf(s) == std::vector<int>{kUnion});
    st.currentSide = 0;
    ++st.turn;
    s.handleEvent(h.ctx, UiEvent::mouseMove(5, 5));
    CHECK(queueOf(s) == std::vector<int>{kA, kD, kC, kB});
    CHECK(press(s, h, "=") == std::vector<int>{kD});  // the old half's flag did not carry
}

TEST_CASE("Next and Previous are refused on the AI's half and under a modal", "[stage45][cycle]") {
    Harness h;
    installMenuFont(h.ctx);
    BattleScreen s(cycleModel());
    s.enter(h.ctx);
    const int before = selected(s);
    CHECK(press(s, h, "=-") == std::vector<int>{before, before});  // the opening modal owns the keys
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(selected(s) == kA);

    REQUIRE(pressHudButton(s, h.ctx, BattleHud::kMenuButtonIndex));  // leave the bar open for the AI half
    // 004869b0(1): the computer's half.
    BattleScreenTestApi::setAiSide(s, 0, true);
    CHECK(press(s, h, "=-nP") == std::vector<int>{kA, kA, kA, kA});
    clickMenu(s, h, menu_cmd::kSelectNextUnit);
    CHECK(selected(s) == kA);
    // Computer against computer: 004869b0(1) passes side 0's half, and the pick itself returns the
    // selection it was given (N4, g_AiAutoPlay).
    BattleScreenTestApi::setAiSide(s, 1, true);
    CHECK(press(s, h, "=-") == std::vector<int>{kA, kA});
    BattleScreenTestApi::setAiSide(s, 1, false);
    BattleScreenTestApi::setAiSide(s, 0, false);
    CHECK(press(s, h, "=") == std::vector<int>{kD});

    // The resupply ladder owns menu clicks too (004bc930, 004bde40).
    BattleScreenTestApi::setSupplyPoolForTest(s, 0, 10000);  // an affordable rung opens the ladder (#303)
    REQUIRE(typeOrderKey(s, h.ctx, 'r'));
    REQUIRE(s.resupplyModalOpen());
    clickMenu(s, h, menu_cmd::kSelectNextUnit);
    CHECK(selected(s) == kD);
}

TEST_CASE("corpus: BULL1's Next cycle visits every Confederate unit with MP once, from Potomac Army, and wraps",
          "[stage45][cycle][corpus]") {
    namespace fs = std::filesystem;
    const fs::path root = cwg2::test::corpusDataRoot() / "CWG2DATA";
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());
    AppContext ctx;
    const GameDataPaths paths{root};
    ctx.paths = paths;
    BattleModel m(loadScenarioSet(paths, paths.scenarioDir() / "BULL1.NSC"));
    m.playerSide = 0;
    BattleScreen s(std::move(m));
    s.enter(ctx);
    s.handleEvent(ctx, UiEvent::key(UiKey::Enter));
    const BattleState& st = s.model().state;
    const Roster& roster = s.model().set.roster;
    const auto idOf = [&](int unitIdx) { return roster.units[size_t(st.units[size_t(unitIdx)].rosterIndex)].id; };

    std::set<int> expected;  // Q5, and Q7: at level=2 every such unit is queued
    for (size_t i = 0; i < st.units.size(); ++i) {
        const BattleUnit& u = st.units[i];
        if (u.side == 0 && u.arrivalTurn < 1 && u.mp > 0 && !st.removedFromRoster(u)) expected.insert(int(i));
    }
    REQUIRE(expected.size() > 10);
    REQUIRE(idOf(selected(s)) == 1003);  // the head: Potomac Army (the oracle's opening selection)

    std::vector<int> walk{selected(s)};
    for (size_t i = 1; i < expected.size(); ++i) {
        s.handleEvent(ctx, UiEvent::text('='));
        walk.push_back(selected(s));
    }
    CHECK(std::set<int>(walk.begin(), walk.end()) == expected);  // each once
    CHECK(walk == queueOf(s));
    // Org order first: a corps' units are contiguous, Beauregard's own corps leading.
    std::vector<int> corps;
    for (const int unitIdx : walk) {
        const UnitRecord& rec = roster.units[size_t(st.units[size_t(unitIdx)].rosterIndex)];
        const int c = roster.orgs[size_t(roster.orgIndex(rec))].corpsOrgId;
        if (corps.empty() || corps.back() != c) corps.push_back(c);
    }
    CHECK(std::set<int>(corps.begin(), corps.end()).size() == corps.size());
    CHECK(corps.front() == 1000);
    s.handleEvent(ctx, UiEvent::text('='));
    CHECK(idOf(selected(s)) == 1003);  // wraps
    s.handleEvent(ctx, UiEvent::text('-'));
    CHECK(selected(s) == walk.back());
}

// ---- Done marking: 0044a670 at each order's tail (Q9..Q11) ----

TEST_CASE("a move that spends the unit flags it done and Next passes it by; a move that leaves it able "
          "to act does not", "[stage45][tail]") {
    ManualHarness h;
    BattleScreen s(cycleModel());
    enterPastModal(s, h);
    REQUIRE(s.devIssueMove(5, 7).ok);  // two steps: MP 3, a step is still affordable
    CHECK(s.model().state.units[kA].mp == 3);
    CHECK_FALSE(done(s, kA));
    REQUIRE(s.devIssueMove(5, 9).ok);  // two more: 2, then the remainder of 1 collapses to 0
    CHECK(s.model().state.units[kA].mp == 0);
    CHECK(done(s, kA));
    CHECK(selected(s) == kA);  // the marking alone moves no selection (auto-select is its own option)
    CHECK(press(s, h, "====") == std::vector<int>{kD, kC, kB, kD});
    CHECK(press(s, h, "-") == std::vector<int>{kB});
}

TEST_CASE("the Move tail zeroes leftover MP the unit cannot use, and Undo gives it back and clears the flag",
          "[stage45][tail]") {
    ManualHarness h;
    BattleScreen s(deadEndModel());
    enterPastModal(s, h);
    REQUIRE(s.devIssueMove(5, 8).ok);
    const BattleState& st = s.model().state;
    CHECK(st.units[kA].hexId == 508);
    CHECK(st.units[kA].mp == 0);  // 2 left by the move, nothing it could pay for
    CHECK(done(s, kA));
    CHECK(s.devMoveRangePtr()->size() == 1);  // the shading follows the write: only its own hex

    CHECK(press(s, h, "=") == std::vector<int>{kD});
    s.update(h.ctx, 10.0);  // the walk ends
    // Undo 0x9cc3: the unit is restored, selected again and centred on, and its flag clears.
    REQUIRE(pressHudButton(s, h.ctx, BattleHud::kUndoButtonIndex));
    CHECK(st.units[kA].hexId == 505);
    CHECK(st.units[kA].mp == 5);
    CHECK(selected(s) == kA);
    CHECK(s.hud().lastSelected(0) == kA);
    CHECK_FALSE(done(s, kA));
    CHECK(scrollOf(s) == centredScroll(s, 505));
    CHECK(scrollOf(s) != centredScroll(s, st.units[kD].hexId));
}

TEST_CASE("the Formation, Dig In and Rest tails flag a spent unit", "[stage45][tail]") {
    ManualHarness h;
    BattleScreen s(cycleModel());
    enterPastModal(s, h);
    BattleState& st = BattleScreenTestApi::modelForTest(s).state;

    REQUIRE(typeOrderKey(s, h.ctx, 'f'));  // Form 3 of MP 5: 2 left, a step still affordable
    CHECK(st.units[kA].mp == 2);
    CHECK_FALSE(done(s, kA));
    st.units[kA].mp = 3;
    REQUIRE(typeOrderKey(s, h.ctx, 'f'));
    CHECK(st.units[kA].mp == 0);
    CHECK(done(s, kA));

    REQUIRE(press(s, h, "=") == std::vector<int>{kD});
    REQUIRE(pressDigIn(s, h.ctx));
    REQUIRE(st.units[kD].dugIn);
    CHECK(done(s, kD));

    REQUIRE(press(s, h, "=") == std::vector<int>{kC});
    BattleScreenTestApi::setSupplyPoolForTest(s, 0, 10000);  // an affordable rung opens the ladder (#303)
    REQUIRE(typeOrderKey(s, h.ctx, 'r'));
    REQUIRE(s.resupplyModalOpen());
    BattleScreenTestApi::devConfirmResupply(s, h.ctx, SupplyTier::kNo);
    REQUIRE(st.units[kC].mp == 0);
    CHECK(done(s, kC));
    CHECK_FALSE(done(s, kB));
}

TEST_CASE("the Attack tail flags the attacker", "[stage45][tail]") {
    ManualHarness h;
    BattleModel m = cycleModel();
    m.state.moveUnit(kUnion, 506);  // adjacent to A
    for (BattleUnit& u : m.state.units) u.supply = 8;
    rules_test::passWorthiness(m.state.units[kA]);
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    cwg2::test::selectKeepingStat9(s, [&] { s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter)); });
    REQUIRE(s.devIssueAttack(h.ctx, 5, 6).ok);
    CHECK(done(s, kA));
}

TEST_CASE("an attack that removes its defender rebuilds the queue: older flags go, the attacker keeps its slot "
          "and its flag, and Skip moves on from it", "[stage45][tail]") {
    ManualHarness h;
    BattleModel m = cycleModel();
    // #177: the battle must still be live when the player presses Skip.
    m.state.pendingReinforcements.push_back(BattleUnit{.side = 1, .men = 100, .arrivalTurn = 2});
    m.state.moveUnit(kUnion, 506);
    // The defender has nowhere to go: every neighbour but the attacker's hex is impassable.
    for (const auto& [col, row] : hexNeighbors(5, 6))
        if (col * 100 + row != 505)
            cwg2::test::setHarnessHexTerrain(rules_test::hexRef(m.set.map, col * 100 + row), -1);
    for (BattleUnit& u : m.state.units) u.supply = 8;
    m.state.units[kUnion].stat9 = 1;
    m.state.units[kUnion].men = 20;
    rules_test::passWorthiness(m.state.units[kA]);
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    cwg2::test::selectKeepingStat9(s, [&] { s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter)); });
    BattleScreenTestApi::unitCycleForTest(s).setDone(kC, true);
    REQUIRE(s.devIssueAttack(h.ctx, 5, 6).ok);
    const BattleState& st = s.model().state;
    REQUIRE(st.removedFromRoster(st.units[kUnion]));  // a real 0046c670, visible at the attack's tail
    REQUIRE(st.units[kA].mp == 0);
    CHECK(queueOf(s) == std::vector<int>{kA, kD, kC, kB});
    CHECK(done(s, kA));
    CHECK_FALSE(done(s, kC));
    for (int i = 0; i < 8 && s.turnModalOpen(); ++i) cwg2::test::pressEnter(s, h.ctx);
    REQUIRE(press(s, h, "s") == std::vector<int>{kD});
}

TEST_CASE("on the AI's half a tail zeroes the MP and flags nothing (0044a630 under g_AiAutoPlay)",
          "[stage45][tail]") {
    Harness h;
    BattleScreen s(deadEndModel());
    enterPastModal(s, h);
    BattleScreenTestApi::setAiSide(s, 0, true);
    REQUIRE(s.devIssueMove(5, 8).ok);
    CHECK(s.model().state.units[kA].mp == 0);
    CHECK_FALSE(done(s, kA));
}

TEST_CASE("an order whose own delete rebuilt the queue still flags its unit", "[stage45][tail]") {
    ManualHarness h;
    BattleScreen s(cycleModel());
    enterPastModal(s, h);
    BattleScreenTestApi::unitCycleForTest(s).setDone(kC, true);
    // A unit leaves the roster while A's order runs (a kill, in play), and the order spends A.
    BattleScreenTestApi::modelForTest(s).state.units[kUnion].outcomeCode = kOutcomeRemoved;
    REQUIRE(s.devIssueDigIn().ok);
    REQUIRE(s.model().state.units[kA].mp == 0);
    CHECK(queueOf(s) == std::vector<int>{kA, kD, kC, kB});  // A keeps its slot
    CHECK(done(s, kA));
    CHECK_FALSE(done(s, kC));  // the rebuild forgot the older flag
    CHECK(press(s, h, "=") == std::vector<int>{kD});  // and Next goes on from A's place
}

TEST_CASE("a delete during an order rebuilds the queue with the ordered unit still in its slot",
          "[stage45][tail]") {
    // 0046c670 rebuilds inside the attack wrapper, before 0044d2b0's tail zeroes the attacker's MP; the
    // port's attack has zeroed it already.
    const BattleModel base = cycleModel();
    const SpreadTable unitTypes = parseSpreadTable(reinterpret_cast<const uint8_t*>(cwg2::test::kUnitTypeText.data()),
                                                   cwg2::test::kUnitTypeText.size(), "UNITTYPE.TXT");
    const auto unitsOf = [](const UnitCycle& c) {
        std::vector<int> q;
        for (const UnitCycle::Entry& e : c.entries()) q.push_back(e.unitIdx);
        return q;
    };
    BattleModel m = base;
    UnitCycle cycle;
    cycle.sync(m, unitTypes);
    cycle.setDone(kC, true);
    m.state.units[kD].mp = 0;                         // the attacker, spent by its attack
    m.state.units[kB].mp = 0;                         // another unit out of MP since the build
    m.state.units[kUnion].outcomeCode = kOutcomeRemoved;  // its kill
    SECTION("the order's unit keeps its slot") {
        cycle.sync(m, unitTypes, kD);
        CHECK(unitsOf(cycle) == std::vector<int>{kA, kD, kC});
        CHECK_FALSE(cycle.entries()[2].done);  // and the rebuild forgot the flags
    }
    SECTION("no order in flight: the build's own MP test") {
        cycle.sync(m, unitTypes);
        CHECK(unitsOf(cycle) == std::vector<int>{kA, kC});
    }
    SECTION("a unit that was not queued is not admitted") {
        UnitCycle fresh;
        m.state.units[kUnion].outcomeCode = 0;
        fresh.sync(m, unitTypes);  // built with D at MP 0
        m.state.units[kUnion].outcomeCode = kOutcomeRemoved;
        fresh.sync(m, unitTypes, kD);
        CHECK(unitsOf(fresh) == std::vector<int>{kA, kC});
    }
}

// ---- Skip (0x9c9e) and Centre (0x9c8c) ----

TEST_CASE("Skip flags the selection done and selects the next unit; S, and the menu item", "[stage45][skip]") {
    Harness h;
    installMenuFont(h.ctx);
    BattleScreen s(cycleModel());
    enterPastModal(s, h);
    CHECK(s.menuBar().enabled(menu_cmd::kSkipUnit));
    CHECK(press(s, h, "s") == std::vector<int>{kD});
    CHECK(done(s, kA));
    CHECK(scrollOf(s) == centredScroll(s, s.model().state.units[kD].hexId));
    CHECK(press(s, h, "S") == std::vector<int>{kC});
    CHECK(done(s, kD));
    clickMenu(s, h, menu_cmd::kSkipUnit);
    CHECK(selected(s) == kB);
    CHECK(done(s, kC));
    CHECK(press(s, h, "s") == std::vector<int>{kB});  // the last one: flagged, and nothing left to pick
    CHECK(done(s, kB));
    CHECK(press(s, h, "=-") == std::vector<int>{kB, kB});
}

TEST_CASE("Skip with a selection outside the queue flags nothing and starts from the head (row 27); "
          "on the AI's half and under a modal it does nothing", "[stage45][skip]") {
    Harness h;
    installMenuFont(h.ctx);
    BattleScreen s(cycleModel());
    enterPastModal(s, h);
    REQUIRE(s.devSelectHex(1010));
    CHECK(press(s, h, "s") == std::vector<int>{kA});
    for (const int u : {kA, kB, kC, kD}) CHECK_FALSE(done(s, u));

    REQUIRE(pressHudButton(s, h.ctx, BattleHud::kMenuButtonIndex));  // leave the bar open for the AI half
    BattleScreenTestApi::setAiSide(s, 0, true);  // 0044a5d0 under g_AiAutoPlay
    CHECK(press(s, h, "sS") == std::vector<int>{kA, kA});
    clickMenu(s, h, menu_cmd::kSkipUnit);
    CHECK(selected(s) == kA);
    CHECK_FALSE(done(s, kA));
    BattleScreenTestApi::setAiSide(s, 0, false);

    BattleScreenTestApi::setSupplyPoolForTest(s, 0, 10000);  // an affordable rung opens the ladder (#303)
    REQUIRE(typeOrderKey(s, h.ctx, 'r'));
    REQUIRE(s.resupplyModalOpen());
    clickMenu(s, h, menu_cmd::kSkipUnit);
    CHECK(selected(s) == kA);
    CHECK_FALSE(done(s, kA));
}

TEST_CASE("Centre on Current Unit recentres on the selection; C, and the menu item", "[stage45][skip]") {
    Harness h;
    installMenuFont(h.ctx);
    BattleScreen s(cycleModel());
    enterPastModal(s, h);
    CHECK(s.menuBar().enabled(menu_cmd::kCenterOnUnit));
    REQUIRE(press(s, h, "=") == std::vector<int>{kD});
    const std::pair<int, int> centred = centredScroll(s, s.model().state.units[kD].hexId);
    const auto scrollAway = [&] {
        for (int i = 0; i < 4; ++i) s.handleEvent(h.ctx, UiEvent::key(UiKey::Down));
        REQUIRE(scrollOf(s) != centred);
    };
    for (const char key : {'c', 'C'}) {
        scrollAway();
        s.handleEvent(h.ctx, UiEvent::text(key));
        CHECK(scrollOf(s) == centred);
    }
    scrollAway();
    clickMenu(s, h, menu_cmd::kCenterOnUnit);
    CHECK(scrollOf(s) == centred);
    CHECK(selected(s) == kD);  // no selection change

    scrollAway();
    const std::pair<int, int> away = scrollOf(s);
    BattleScreenTestApi::setAiSide(s, 0, true);  // 004869b0
    s.handleEvent(h.ctx, UiEvent::text('c'));
    CHECK(scrollOf(s) == away);
    BattleScreenTestApi::setAiSide(s, 0, false);
    BattleScreenTestApi::modelForTest(s).selectedUnit.reset();  // no selection: nothing
    s.handleEvent(h.ctx, UiEvent::text('c'));
    CHECK(scrollOf(s) == away);
}

// ---- #175: the board exit selects the next unit (0044cfa0, X1, X2) ----

namespace {
// cycleModel() with 506 the Confederate exit hex (field 18 {1, 0}, value 40), already held.
BattleModel exitCycleModel() {
    BattleModel m = cycleModel();
    MapHex& exitHex = m.set.map.hexes[size_t(5 * 30 + 6)];
    exitHex.list8 = {40, 0};
    exitHex.list18 = {1, 0};
    m.state.vpOwner[506] = 0;
    return m;
}
}  // namespace

TEST_CASE("#175 a board exit selects the unit Next would have picked, centres on it, and the rebuild "
          "forgets the done flags", "[stage45][exit]") {
    Harness h;
    BattleScreen s(exitCycleModel());
    enterPastModal(s, h);
    BattleScreenTestApi::unitCycleForTest(s).setDone(kD, true);  // Next from A passes D by
    REQUIRE(s.devIssueMove(5, 6).ok);
    s.update(h.ctx, 10.0);
    REQUIRE(BattleScreenTestApi::boardExitModalOpen(s));
    CHECK(selected(s) == kA);  // the move's tail waits for the answer
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // Yes
    const BattleState& st = s.model().state;
    REQUIRE(st.units[kA].outcomeCode == kOutcomeExited);
    CHECK(selected(s) == kC);
    CHECK(s.hud().lastSelected(0) == kC);
    CHECK(scrollOf(s) == centredScroll(s, st.units[kC].hexId));
    CHECK(scrollOf(s) != centredScroll(s, 506));
    CHECK(queueOf(s) == std::vector<int>{kD, kC, kB});  // rebuilt without the exited unit
    CHECK_FALSE(done(s, kD));                           // 44d07e clears every flag
    CHECK(s.devMoveRangePtr() != nullptr);              // the new selection is shaded
}

TEST_CASE("#175 with no other unit to pick, the board exit leaves nothing selected", "[stage45][exit]") {
    Harness h;
    BattleScreen s(exitCycleModel());
    enterPastModal(s, h);
    for (const int u : {kB, kC, kD}) BattleScreenTestApi::unitCycleForTest(s).setDone(u, true);
    REQUIRE(s.devIssueMove(5, 6).ok);
    s.update(h.ctx, 10.0);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // Yes: 0044a3e0 returns the exiting unit itself
    REQUIRE(s.model().state.units[kA].outcomeCode == kOutcomeExited);
    CHECK_FALSE(s.model().selectedUnit);
    CHECK(s.hud().lastSelected(0).value_or(-1) < 0);
    CHECK(s.devMoveRangePtr() == nullptr);
}

TEST_CASE("#175 No on the board-exit modal keeps the selection and runs the move's tail", "[stage45][exit]") {
    ManualHarness h;
    BattleModel m = exitCycleModel();
    m.state.units[kA].mp = 1;  // the step spends it
    BattleScreen s(std::move(m));
    enterPastModal(s, h);
    REQUIRE(s.devIssueMove(5, 6).ok);
    s.update(h.ctx, 10.0);
    REQUIRE(BattleScreenTestApi::boardExitModalOpen(s));
    CHECK_FALSE(done(s, kA));
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));  // No
    CHECK(selected(s) == kA);
    CHECK(done(s, kA));
}

// ---- #165, the selection half of Auto-Select Next Unit (A1..A3) ----

TEST_CASE("#165 with Auto-Select on, an order that spends the unit skips to the next one once its walk is over",
          "[stage45][auto]") {
    AutoHarness h;
    BattleScreen s(cycleModel());
    enterPastModal(s, h);
    REQUIRE(s.devIssueMove(5, 9).ok);  // four steps: MP 0
    const BattleState& st = s.model().state;
    s.handleEvent(h.ctx, UiEvent::mouseMove(5, 5));
    REQUIRE(s.moveAnimating());
    CHECK(selected(s) == kA);  // not under the walk
    s.update(h.ctx, 10.0);     // the walk ends
    REQUIRE_FALSE(s.moveAnimating());
    s.update(h.ctx, 0.01);
    CHECK(selected(s) == kD);  // Skip: the next unit, centred on
    CHECK(done(s, kA));
    CHECK(scrollOf(s) == centredScroll(s, st.units[kD].hexId));
    REQUIRE(s.devSelectHex(509));  // back to A by hand
    s.update(h.ctx, 0.01);
    CHECK(selected(s) == kA);  // one Skip per order
}

TEST_CASE("#165 an order that leaves the unit able to act advances nothing (A3)", "[stage45][auto]") {
    AutoHarness h;
    BattleScreen s(cycleModel());
    enterPastModal(s, h);
    REQUIRE(s.devIssueMove(5, 7).ok);
    s.update(h.ctx, 10.0);
    s.update(h.ctx, 0.01);
    CHECK(selected(s) == kA);
    REQUIRE(typeOrderKey(s, h.ctx, 'f'));  // Form 3 of MP 3: spent, no walk and no modal
    CHECK(selected(s) == kD);
}

TEST_CASE("#165 with Auto-Select off, a spent unit is flagged and stays selected", "[stage45][auto]") {
    ManualHarness h;
    BattleScreen s(cycleModel());
    enterPastModal(s, h);
    REQUIRE(pressDigIn(s, h.ctx));
    REQUIRE(s.model().state.units[kA].dugIn);
    s.update(h.ctx, 0.01);
    CHECK(selected(s) == kA);
    CHECK(done(s, kA));
    h.prefs.autoSelectNextUnit = true;  // the option is read at each order's tail
    REQUIRE(press(s, h, "=") == std::vector<int>{kD});
    REQUIRE(pressDigIn(s, h.ctx));
    CHECK(selected(s) == kC);
}

TEST_CASE("#165 the Rest and Attack tails skip once their modals are gone", "[stage45][auto]") {
    AutoHarness h;
    BattleModel m = cycleModel();
    m.state.moveUnit(kUnion, 506);
    for (BattleUnit& u : m.state.units) u.supply = 8;
    rules_test::passWorthiness(m.state.units[kA]);
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    cwg2::test::selectKeepingStat9(s, [&] { s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter)); });
    s.handleEvent(h.ctx, cwg2::test::leftClickHex(*s.camera(), 5, 6));  // A attacks
    REQUIRE(s.model().state.units[kA].fired);
    REQUIRE(s.turnModalOpen());  // the result
    CHECK(selected(s) == kA);
    s.update(h.ctx, 0.01);
    CHECK(selected(s) == kA);  // not under the modal
    for (int i = 0; i < 8 && s.turnModalOpen(); ++i) {
        cwg2::test::pressEnter(s, h.ctx);
        cwg2::test::finishWalks(s, h.ctx);
    }
    REQUIRE_FALSE(s.turnModalOpen());
    CHECK(selected(s) == kD);

    BattleScreenTestApi::setSupplyPoolForTest(s, 0, 10000);  // an affordable rung opens the ladder (#303)
    REQUIRE(typeOrderKey(s, h.ctx, 'r'));
    REQUIRE(s.resupplyModalOpen());
    BattleScreenTestApi::devConfirmResupply(s, h.ctx, SupplyTier::kNo);
    REQUIRE(s.model().state.units[kD].mp == 0);
    CHECK(selected(s) == kC);
}

TEST_CASE("#165 a selection the player changed during the walk is left alone", "[stage45][auto]") {
    AutoHarness h;
    BattleScreen s(cycleModel());
    enterPastModal(s, h);
    REQUIRE(s.devIssueMove(5, 9).ok);
    REQUIRE(s.devSelectHex(808));  // C, picked while A walks
    s.update(h.ctx, 10.0);
    s.update(h.ctx, 0.01);
    CHECK(selected(s) == kC);
    CHECK(done(s, kA));
    CHECK_FALSE(done(s, kC));
}

TEST_CASE("#165 nothing advances on the AI's half", "[stage45][auto]") {
    AutoHarness h;
    BattleScreen s(cycleModel());
    enterPastModal(s, h);
    BattleScreenTestApi::setAiSide(s, 0, true);
    REQUIRE(s.devIssueDigIn().ok);
    BattleScreenTestApi::setAiSide(s, 0, false);  // were a Skip pending, it would fire now
    s.handleEvent(h.ctx, UiEvent::mouseMove(5, 5));
    CHECK(selected(s) == kA);
}

TEST_CASE("#165 the option ships off: with no prefs in the context a spent unit stays selected", "[stage45][auto]") {
    Harness h;
    REQUIRE_FALSE(Prefs{}.autoSelectNextUnit);
    BattleScreen s(cycleModel());
    enterPastModal(s, h);
    REQUIRE(pressDigIn(s, h.ctx));
    s.update(h.ctx, 0.01);
    CHECK(selected(s) == kA);
    CHECK(done(s, kA));
}

TEST_CASE("#165 Undo during the walk takes the order's Skip with it", "[stage45][auto]") {
    AutoHarness h;
    BattleScreen s(cycleModel());
    enterPastModal(s, h);
    REQUIRE(s.devIssueMove(5, 9).ok);  // spends A
    s.handleEvent(h.ctx, UiEvent::mouseMove(5, 5));
    REQUIRE(s.moveAnimating());
    REQUIRE(done(s, kA));
    REQUIRE(pressHudButton(s, h.ctx, BattleHud::kUndoButtonIndex));
    REQUIRE(s.model().state.units[kA].hexId == 505);
    CHECK(selected(s) == kA);
    CHECK_FALSE(done(s, kA));
    s.update(h.ctx, 0.01);
    CHECK(selected(s) == kA);
    CHECK_FALSE(done(s, kA));
}

TEST_CASE("the cycling keys typed into the Save As name field cycle nothing", "[stage45][cycle]") {
    Harness h;
    installMenuFont(h.ctx);
    cwg2::test::RecordingScreenManager rec;
    h.ctx.screens = &rec;
    h.ctx.userSaveDir = h.dir / "SAVEGAME";
    BattleModel m = cycleModel();
    m.set.manifestPath = "SCENARIO/TESTBTL.NSC";
    BattleScreen s(std::move(m));
    enterPastModal(s, h);
    BattleScreenTestApi::unitCycleForTest(s).setDone(kC, true);
    clickMenu(s, h, menu_cmd::kSaveAs);
    REQUIRE(s.overlayOpen());
    const auto* save = dynamic_cast<LoadSaveShellScreen*>(BattleScreenTestApi::overlayForTest(s));
    REQUIRE(save);
    const std::string before = save->nameText();
    CHECK(press(s, h, "npsc=-") == std::vector<int>(6, kA));
    CHECK(save->nameText() == before + "npsc=-");
    CHECK(queueOf(s) == std::vector<int>{kA, kD, kC, kB});
    CHECK_FALSE(done(s, kA));
    CHECK_FALSE(done(s, kD));
    CHECK(done(s, kC));
    CHECK_FALSE(done(s, kB));
}
