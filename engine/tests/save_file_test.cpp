// Tests for shell/save_file.h (Stage 9 Task 2): the pure text
// serializer/parser + file I/O + original-.SAV sniff. No BattleModel/
// BattleScreen needed here -- `SaveGame::state` is a plain `BattleState`,
// so fixtures build one directly via `rules_test_util.h`'s
// `resolveRoster`+`buildBattleState` (the pure rules-layer path
// combat_morale_test.cpp/turn_test.cpp already use), not
// `shell_test_util.h`'s heavier `buildFixtureModel` (which wraps a full
// `BattleModel` this file's own `SaveGame` never needs).
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "battle/battle_model.h"
#include "corpus_util.h"
#include "gamedata/roster.h"
#include "rules/ai_planner.h"
#include "rules/battle_state.h"
#include "rules_test_util.h"
#include "shell/save_file.h"

using namespace cwg2;
using cwg2::rules_test::idOnlyTable;
using cwg2::rules_test::makeUnit;
using cwg2::test::corpusDataRoot;

namespace {

// One org per side (a 2-entry `leaderPool` on the Confederate org so
// `BattleUnit::leaderPoolIdx` has something real to round-trip -- Stage 6
// Task 10's own "resolved once at build time to state.leaders indices"
// mechanism, battle_state.h's own citation), one leader assigned to the
// Confederate unit, one unassigned "reserve" leader, TWO on-board
// Confederate units (the second, `confed2`, exists purely so
// `makeFixtureSave` can form a movement-formed stack -- Stage 9 T3 fix
// round, coordinator-ruled 76781e4), one on-board Union unit, and one
// pending reinforcement (arrivalTurn=1) -- enough surface to exercise
// every BattleState/BattleUnit/LeaderState field family this file's
// writer/parser touch.
// Stage 9 Task 5: split out of `makeFixtureState()` so the "movement-formed
// stack survives the full load path" invariant below can build a
// `BattleModel(set, state, hexOrders)` -- the REAL restore constructor's own
// call shape -- against a `ScenarioSet` whose roster matches the fixture's
// `BattleState`, not just the `BattleState` alone. Pure/deterministic (no
// randomness, no file I/O): calling this twice yields structurally identical
// `ScenarioSet`s, so a caller building `set` here and a caller going through
// `makeFixtureState()`'s own internal call below always agree.
ScenarioSet makeFixtureScenarioSet() {
    LeaderRecord commander;
    commander.id = 5000;
    commander.u6 = 11;
    commander.u7 = 22;
    commander.u8 = 33;
    LeaderRecord reserve;
    reserve.id = 6000;

    OrgRecord confedOrg;
    confedOrg.id = 100;
    confedOrg.side = 0;
    confedOrg.orgLevel = 0;
    confedOrg.corpsOrgId = 100;
    confedOrg.leaderPool = {5000, 6000};
    OrgRecord unionOrg;
    unionOrg.id = 200;
    unionOrg.side = 1;
    unionOrg.orgLevel = 0;
    unionOrg.corpsOrgId = 200;

    UnitRecord confed = makeUnit(/*id=*/1, /*side=*/0, /*hexId=*/505, /*arrivalTurn=*/0,
                                  /*unitTypeId=*/9001, /*movePoints=*/6, /*men=*/100, /*origMen=*/100);
    confed.orgNodeId = confedOrg.id;
    confed.leaderId = 5000;

    UnitRecord unionUnit = makeUnit(/*id=*/2, /*side=*/1, /*hexId=*/1010, /*arrivalTurn=*/0,
                                     /*unitTypeId=*/9001, /*movePoints=*/6, /*men=*/100, /*origMen=*/100);
    unionUnit.orgNodeId = unionOrg.id;

    UnitRecord reinforcement = makeUnit(/*id=*/3, /*side=*/1, /*hexId=*/1010, /*arrivalTurn=*/1,
                                         /*unitTypeId=*/9001, /*movePoints=*/6, /*men=*/50, /*origMen=*/50);
    reinforcement.orgNodeId = unionOrg.id;

    // Slot 3 (build order: confed=0, unionUnit=1, reinforcement is a
    // pendingReinforcement not a `units` slot, confed2=2) -- starts at its
    // OWN hex; `makeFixtureSave` moves `confed` (slot 0) onto it afterward
    // to form the non-ascending stack.
    UnitRecord confed2 = makeUnit(/*id=*/4, /*side=*/0, /*hexId=*/606, /*arrivalTurn=*/0,
                                   /*unitTypeId=*/9001, /*movePoints=*/6, /*men=*/80, /*origMen=*/80);
    confed2.orgNodeId = confedOrg.id;

    ScenarioSet set;
    set.roster = resolveRoster({confed, unionUnit, reinforcement, confed2}, {commander, reserve},
                                {confedOrg, unionOrg}, idOnlyTable(), idOnlyTable());
    return set;
}

BattleState makeFixtureState() { return buildBattleState(makeFixtureScenarioSet()); }

// Hand-mutates a spread of fields across every section family
// (`writeSaveText`'s own section list) so the round-trip below actually
// exercises them, rather than round-tripping a battle that never diverges
// from `buildBattleState`'s own fresh-battle defaults.
SaveGame makeFixtureSave() {
    SaveGame sg;
    // Deliberately NOT `kSaveFormatVersion` (still 1) -- `version` is a
    // plain parsed-not-validated field (save_file.h's own contract), so a
    // fixture stuck at the default would let `saveGamesEqual`'s own
    // `version` comparison pass vacuously (default vs. default) without
    // ever exercising the round-trip.
    sg.version = 2;
    sg.scenarioStem = "BULL1";
    sg.displayName = "MYSAVE1";
    sg.state = makeFixtureState();

    BattleUnit& confedUnit = sg.state.units[0];
    confedUnit.stat9 = 77;
    confedUnit.mp = 3;
    confedUnit.dugIn = true;
    confedUnit.fleeing = true;
    confedUnit.fired = true;
    confedUnit.outcomeCode = 2;
    confedUnit.historyStat = -6;
    confedUnit.attackedFromDir = {true, false, true, false, false, true};
    confedUnit.leaderPoolIdx = {1, 0};  // deliberately swapped vs. build order

    sg.state.pendingReinforcements[0].men = 37;
    sg.state.pendingReinforcements[0].mp = 4;

    // Movement-formed (non-ascending) stack, Stage 9 T3 fix round
    // (coordinator-ruled 76781e4): `confedUnit` (slot 0) arrives at slot
    // 2's hex (606) AFTER slot 2 was already there -- lived order [2, 0],
    // not the ascending [0, 2] a fixture that only ever calls
    // buildBattleState (never moveUnit) could otherwise produce. A stack
    // that HAPPENED to already be ascending wouldn't distinguish "order
    // preserved" from "order silently rebuilt" -- see battle_state.h's own
    // rebuildUnitIndex correction for why this distinction is the whole
    // point of the hexOrders seam. `confedUnit.hexId` is updated to 606 by
    // this call (moveUnit's own contract), so the [unit 0] section's own
    // `hexid` key round-trips the moved value, not the original 505.
    sg.state.moveUnit(0, 606);
    REQUIRE(sg.state.unitsAt(606) == std::vector<int>{2, 0});
    sg.hexOrders = sg.state.multiOccupantHexOrders();

    LossTotals& loss = sg.state.losses;
    loss.killed = {5, 3};
    loss.wounded = {2, 1};
    loss.eliminated = {1, 0};
    loss.deserted = {4, 2};
    loss.leadersLost = {1, 0};
    loss.supplyCaptured = {100, 50};
    loss.weaponCostCaptured = {200, 75};
    loss.leadersKilled = {1, 0};
    loss.leadersWounded = {0, 1};

    sg.state.turn = 3;
    sg.state.currentSide = 1;
    sg.state.firstPlayer = 1;
    sg.state.vpOwner[505] = 0;
    sg.state.vpOwner[1010] = 1;
    sg.state.vpAccrued = {40, 25};
    sg.state.vpHexValue = {40, 25};
    sg.state.supplyPool = {9000, 3800};
    sg.state.leaders[0].health = 42;
    sg.state.leaders[1].health = 77;

    sg.playerSide = 1;
    sg.night = true;
    sg.selectedUnit = 0;
    sg.aiControlled = {false, true};
    sg.rngState = "12345 67890 111";
    sg.aiRngState = "";  // deliberately unset -- must round-trip as empty, not a parse failure

    AiPlan plan;
    plan.globalStrategy = 1;
    AiOrder order1;
    order1.unitNum = 1;
    order1.action = AiAction::kAttack;
    order1.targetHex = 505;
    order1.groupIndex = 0;
    AiOrder order2;
    order2.unitNum = -1;
    order2.action = AiAction::kTerminator;
    order2.skipFlag = true;
    plan.orders = {order1, order2};
    AiGroup group;
    group.active = true;
    group.objectiveHex = 1010;
    group.posture = AiPosture::kRanged;
    group.order = AiGroupOrder::kAttack;
    group.phase0 = {1};
    plan.groups = {group};
    sg.aiPlans[1] = plan;  // side 0's plan stays nullopt -- exercises the optional path too

    return sg;
}

// ---- Field-by-field equality helpers -------------------------------------
// [spec review fix round]: the mutation-verification run on the original
// commit showed the round-trip's text-fixpoint check alone can pass under a
// mutation that CONSISTENTLY drops a field from both write passes -- only a
// per-field check on the parsed struct actually catches that class of bug.
// These give every `writeSaveText`-touched struct family one, so the
// round-trip test below can assert on the WHOLE parsed `SaveGame` against
// the fixture's own (mutated) original rather than a partial hand-picked
// subset. Test-side only (no production code compares two `BattleUnit`s for
// equality today) -- would move to `rules_test_util.h` if a second test file
// ever needs the same comparison, matching this codebase's own "promote
// once there's a second consumer" precedent (combat_test_util.h's header).
bool unitsEqual(const BattleUnit& a, const BattleUnit& b) {
    return a.rosterIndex == b.rosterIndex && a.side == b.side && a.stat7 == b.stat7 && a.stat8 == b.stat8 &&
           a.stat9 == b.stat9 && a.stat10 == b.stat10 && a.stat11 == b.stat11 && a.hexId == b.hexId &&
           a.supply == b.supply && a.mp == b.mp && a.formation == b.formation && a.origMen == b.origMen &&
           a.men == b.men && a.dugIn == b.dugIn && a.fleeing == b.fleeing && a.fired == b.fired &&
           a.movedThisHalf == b.movedThisHalf && a.weaponIdx == b.weaponIdx && a.leaderIdx == b.leaderIdx &&
           a.unitTypeIdx == b.unitTypeIdx && a.arrivalTurn == b.arrivalTurn &&
           a.leaderPoolIdx == b.leaderPoolIdx && a.attackedFromDir == b.attackedFromDir &&
           a.outcomeCode == b.outcomeCode && a.historyStat == b.historyStat;
}

bool leadersEqual(const LeaderState& a, const LeaderState& b) {
    return a.health == b.health && a.assigned == b.assigned && a.side == b.side && a.u6 == b.u6 &&
           a.u7 == b.u7 && a.u8 == b.u8;
}

bool lossTotalsEqual(const LossTotals& a, const LossTotals& b) {
    return a.killed == b.killed && a.wounded == b.wounded && a.eliminated == b.eliminated &&
           a.deserted == b.deserted && a.leadersLost == b.leadersLost && a.supplyCaptured == b.supplyCaptured &&
           a.weaponCostCaptured == b.weaponCostCaptured && a.leadersKilled == b.leadersKilled &&
           a.leadersWounded == b.leadersWounded;
}

template <typename T>
bool vectorsEqual(const std::vector<T>& a, const std::vector<T>& b, bool (*eq)(const T&, const T&)) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (!eq(a[i], b[i])) return false;
    return true;
}

bool battleStatesEqual(const BattleState& a, const BattleState& b) {
    return vectorsEqual(a.units, b.units, unitsEqual) &&
           vectorsEqual(a.pendingReinforcements, b.pendingReinforcements, unitsEqual) &&
           vectorsEqual(a.leaders, b.leaders, leadersEqual) && a.currentSide == b.currentSide &&
           a.firstPlayer == b.firstPlayer && a.turn == b.turn && a.vpOwner == b.vpOwner &&
           a.vpAccrued == b.vpAccrued && a.vpHexValue == b.vpHexValue && a.supplyPool == b.supplyPool &&
           lossTotalsEqual(a.losses, b.losses);
}

bool aiOrdersEqual(const AiOrder& a, const AiOrder& b) {
    return a.unitNum == b.unitNum && a.action == b.action && a.auxTarget == b.auxTarget &&
           a.targetHex == b.targetHex && a.skipFlag == b.skipFlag && a.groupIndex == b.groupIndex;
}

bool aiGroupsEqual(const AiGroup& a, const AiGroup& b) {
    return a.active == b.active && a.objectiveHex == b.objectiveHex && a.posture == b.posture &&
           a.order == b.order && a.phase0 == b.phase0;
}

bool aiPlansEqual(const AiPlan& a, const AiPlan& b) {
    return a.globalStrategy == b.globalStrategy && vectorsEqual(a.orders, b.orders, aiOrdersEqual) &&
           vectorsEqual(a.groups, b.groups, aiGroupsEqual);
}

// Compares every `SaveGame` field this file's writer touches -- the
// round-trip test's own "whole parsed struct vs. the fixture's mutated
// original" assertion.
bool saveGamesEqual(const SaveGame& a, const SaveGame& b) {
    if (a.version != b.version) return false;
    if (a.scenarioStem != b.scenarioStem || a.displayName != b.displayName) return false;
    if (!battleStatesEqual(a.state, b.state)) return false;
    if (a.playerSide != b.playerSide || a.night != b.night || a.selectedUnit != b.selectedUnit) return false;
    if (a.aiControlled != b.aiControlled) return false;
    if (a.rngState != b.rngState || a.aiRngState != b.aiRngState) return false;
    if (a.hexOrders != b.hexOrders) return false;
    for (int side = 0; side < 2; ++side) {
        if (a.aiPlans[side].has_value() != b.aiPlans[side].has_value()) return false;
        if (a.aiPlans[side] && !aiPlansEqual(*a.aiPlans[side], *b.aiPlans[side])) return false;
    }
    return true;
}

}  // namespace

TEST_CASE("round-trip fixpoint: write(parse(write(sg))) == write(sg) [INV]") {
    const SaveGame sg = makeFixtureSave();
    const std::string text1 = writeSaveText(sg);

    std::string err;
    const std::optional<SaveGame> parsed = parseSaveText(text1, &err);
    REQUIRE(parsed.has_value());
    CHECK(err.empty());

    const std::string text2 = writeSaveText(*parsed);
    CHECK(text1 == text2);  // [INV] the fixpoint tooth

    // Full field-by-field comparison against the fixture's own (mutated)
    // original `sg` -- catches both a fixpoint-preserving-but-wrong bug
    // (e.g. two fields silently swapped) AND a field CONSISTENTLY dropped
    // from both write passes (the mutation-verification round found the
    // text-equality check above alone misses that second class -- see
    // `saveGamesEqual`'s own citation).
    CHECK(saveGamesEqual(*parsed, sg));

    // A few individually-named spot checks kept alongside the blanket
    // comparison purely so a real regression's failure message names the
    // field directly rather than only "saveGamesEqual returned false".
    REQUIRE(parsed->state.units.size() == 3);
    REQUIRE(parsed->state.pendingReinforcements.size() == 1);
    REQUIRE(parsed->state.leaders.size() == 2);
    CHECK(parsed->state.units[0].stat9 == 77);
    CHECK(parsed->state.units[0].leaderPoolIdx == std::vector<int>{1, 0});
    REQUIRE_FALSE(parsed->aiPlans[0].has_value());
    REQUIRE(parsed->aiPlans[1].has_value());
    CHECK(parsed->aiPlans[1]->groups[0].posture == AiPosture::kRanged);

    // hexOrders spot check (Stage 9 T3 fix round): the movement-formed
    // stack's lived, non-ascending order [2, 0] at hex 606 -- both the
    // struct-level field AND unitsAt() itself (proving `[stacks]` was
    // actually applied to `parsed->state`, not just carried as inert
    // data -- `parseSaveText`'s own citation on why it applies via
    // applyHexOrder rather than merely storing hexOrders).
    REQUIRE(parsed->hexOrders.size() == 1);
    CHECK(parsed->hexOrders[0].first == 606);
    CHECK(parsed->hexOrders[0].second == std::vector<int>{2, 0});
    CHECK(parsed->state.unitsAt(606) == std::vector<int>{2, 0});
}

TEST_CASE("a selectedUnit of nullopt round-trips as unset, not 0 [INV]") {
    SaveGame sg = makeFixtureSave();
    sg.selectedUnit = std::nullopt;
    const std::string text = writeSaveText(sg);
    std::string err;
    const std::optional<SaveGame> parsed = parseSaveText(text, &err);
    REQUIRE(parsed.has_value());
    CHECK_FALSE(parsed->selectedUnit.has_value());
}

TEST_CASE("truncated save text fails to parse with a non-empty error [INV]") {
    const SaveGame sg = makeFixtureSave();
    const std::string full = writeSaveText(sg);
    // Cut well before the end -- `[session]` declares `units=3`, so chopping
    // the text before the second `[unit N]` section removes a section the
    // declared count promises, the structural-truncation signal this file's
    // header documents as a hard failure (not a lenient missing-key default).
    const size_t cut = full.find("[unit 1]");
    REQUIRE(cut != std::string::npos);
    const std::string truncated = full.substr(0, cut);

    std::string err;
    const std::optional<SaveGame> parsed = parseSaveText(truncated, &err);
    CHECK_FALSE(parsed.has_value());
    CHECK_FALSE(err.empty());
}

// Stage 9 T3 fix round [INV] (coordinator-ruled 76781e4): hard-failure case
// (5) from save_file.h's own header comment -- a `[stacks]` entry whose
// stored order ISN'T a permutation of its hex's real (rebuilt) membership
// is corruption, not a stray edit, so it degrades the whole parse to
// nullopt+err rather than silently falling back to some default order.
TEST_CASE("a [stacks] entry naming a unit that isn't actually on that hex fails to "
          "parse with a non-empty error [INV]") {
    const SaveGame sg = makeFixtureSave();
    std::string text = writeSaveText(sg);

    // The fixture's own [stacks] section reads "hex606=2,0" -- corrupt it
    // to name unit slot 5, which doesn't exist on hex 606 (or at all, in
    // this 3-unit fixture) -- not a permutation of that hex's real
    // 2-occupant membership.
    const std::string original = "hex606=2,0";
    const std::string corrupted = "hex606=2,5";
    const size_t pos = text.find(original);
    REQUIRE(pos != std::string::npos);
    text.replace(pos, original.size(), corrupted);

    std::string err;
    const std::optional<SaveGame> parsed = parseSaveText(text, &err);
    CHECK_FALSE(parsed.has_value());
    CHECK_FALSE(err.empty());
}

TEST_CASE("an unknown key inside an existing section is tolerated (forward-compat) [INV]") {
    const SaveGame sg = makeFixtureSave();
    std::string text = writeSaveText(sg);
    const std::string marker = "\n[save]\n";
    const size_t pos = text.find(marker);
    REQUIRE(pos != std::string::npos);
    text.insert(pos + marker.size(), "afutureaddedkey=some value\n");

    std::string err;
    const std::optional<SaveGame> parsed = parseSaveText(text, &err);
    REQUIRE(parsed.has_value());
    CHECK(err.empty());
    CHECK(parsed->scenarioStem == sg.scenarioStem);
    CHECK(parsed->version == sg.version);
}

TEST_CASE("missing [save] section fails to parse [INV]") {
    const std::string text = "[session]\ncurrentturn=1\n";
    std::string err;
    const std::optional<SaveGame> parsed = parseSaveText(text, &err);
    CHECK_FALSE(parsed.has_value());
    CHECK_FALSE(err.empty());
}

TEST_CASE("looksLikeOriginalSav") {
    // Synthetic body matching the ORIGINAL's own flat 9-key .SAV shape
    // [format doc: docs/formats/sav.md's ".SAV -- manifest" table].
    CHECK(looksLikeOriginalSav("savegame=tutor1.saf\nmaphex=tutor1.mhx\n"));
    // This port's own writer output never matches (has `[save]`, no
    // top-level `savegame=` key).
    CHECK_FALSE(looksLikeOriginalSav(writeSaveText(makeFixtureSave())));
    // Neither an original save nor ours.
    CHECK_FALSE(looksLikeOriginalSav("not even valid ini = this line has two equals = signs\n"));
    CHECK_FALSE(looksLikeOriginalSav(""));
}

TEST_CASE("[corpus] the real TUTOR1.SAV is recognized as an original save") {
    const std::filesystem::path root = corpusDataRoot();
    if (!std::filesystem::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const std::filesystem::path savPath = root / "CWG2DATA" / "SAVEGAME" / "TUTOR1.SAV";
    if (!std::filesystem::exists(savPath)) SKIP("no TUTOR1.SAV at " + savPath.string());

    std::ifstream in(savPath, std::ios::binary);
    REQUIRE(in.good());
    std::ostringstream buf;
    buf << in.rdbuf();

    CHECK(looksLikeOriginalSav(buf.str()));
}

TEST_CASE("writeSaveFile/loadSaveFile round-trip through the filesystem, Prefs::save's idiom") {
    const rules_test::TempDir tmp{"save_file"};
    const std::filesystem::path path = tmp / "sub" / "MYSAVE1.sav";  // exercises create_directories
    const SaveGame sg = makeFixtureSave();

    REQUIRE(writeSaveFile(path, sg));
    REQUIRE(std::filesystem::exists(path));

    std::string err;
    const std::optional<SaveGame> loaded = loadSaveFile(path, &err);
    REQUIRE(loaded.has_value());
    CHECK(err.empty());
    CHECK(writeSaveText(*loaded) == writeSaveText(sg));
}

// --- Stage 9 Task 5: anchor invariant B -------------------------------------
// [INV] a movement-formed (non-ascending) stack survives the FULL load path.
//
// `makeFixtureSave()`'s own fixture already forms one via `moveUnit` (a
// second unit arrives at slot 2's own hex 606 AFTER slot 2 was already
// there -- lived order [2, 0], REQUIRE'd there). `parseSaveText` itself
// already re-applies that order onto `SaveGame::state` internally
// (`save_file.cpp`'s own `[stacks]` parsing citation), so a test that only
// checked `parsed->state.unitsAt(606)` right after parsing would NOT
// exercise the trap this test exists to catch: `BattleModel`'s restore
// constructor calls `state.rebuildUnitIndex()` UNCONDITIONALLY at its own
// top (battle_model.h's own citation) -- which flattens the stack back to
// ascending order regardless of what `parseSaveText` had already
// established -- and only re-applies the real order from its OWN third
// parameter, `hexOrders`. This test therefore drives the SAME two-step
// sequence `LoadSaveShellScreen::doLoad()` performs (parseSaveText ->
// BattleModel(set, state, hexOrders)), exactly as the T5 brief specifies,
// so it's the tooth that actually catches a caller forgetting to thread
// `hexOrders` through.
//
// MUTATION-VERIFIED (manual, per the Stage 8 scoping amendment -- wiring is
// silently-wrongable, no exemption): constructing `BattleModel(std::move(
// set), parsed->state)` here instead (dropping the third argument, letting
// the constructor's own default `{}` bite) makes the CHECK below fail --
// `unitsAt(606)` reads back `[0, 2]` (rebuildUnitIndex's own ascending-index
// order) instead of the lived `[2, 0]`. Reverted after confirming the
// failure.
TEST_CASE("save/load: a movement-formed (non-ascending) stack survives the FULL load path -- "
          "parseSaveText -> BattleModel(set, state, hexOrders), exactly as doLoad() performs it [INV]") {
    const SaveGame sg = makeFixtureSave();
    REQUIRE(sg.state.unitsAt(606) == std::vector<int>{2, 0});  // [INV] fixture precondition

    const std::string text = writeSaveText(sg);
    std::string err;
    const std::optional<SaveGame> parsed = parseSaveText(text, &err);
    REQUIRE(parsed.has_value());

    // A fresh, structurally-matching ScenarioSet -- makeFixtureScenarioSet()'s
    // own citation on why calling it a second time (independent of
    // makeFixtureSave()'s internal call) is safe.
    ScenarioSet set = makeFixtureScenarioSet();
    const BattleModel restored(std::move(set), parsed->state, parsed->hexOrders);
    CHECK(restored.state.unitsAt(606) == std::vector<int>{2, 0});
}

TEST_CASE("loadSaveFile on a missing path fails without throwing") {
    const rules_test::TempDir tmp{"save_file_missing"};
    std::string err;
    std::optional<SaveGame> loaded;
    REQUIRE_NOTHROW(loaded = loadSaveFile(tmp / "does_not_exist.sav", &err));
    CHECK_FALSE(loaded.has_value());
    CHECK_FALSE(err.empty());
}
