#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "battle_screen_test_util.h"
#include "battle/battle_names.h"
#include "rules/campaign_interlude.h"
#include "rules/combat.h"
#include "rules/org_chart.h"
#include "rules/movement.h"
#include "shell/battle_restore.h"

using namespace cwg2;

namespace {

using Slot = LeaderInfluenceSlot;

// Two brigades in one division. 505 is the carrier, 506 is its sibling.
// The corps headquarters is at 508.
BattleModel makeChart() {
    auto set = test::makeSet();
    set.info.level = 2;
    auto orgs = set.roster.orgs;
    auto units = set.roster.units;
    std::vector<LeaderRecord> leaders;
    for (int i = 0; i < 5; ++i) {
        LeaderRecord leader;
        leader.id = 50 + i;
        leader.name = "Leader " + std::to_string(i);
        leaders.push_back(leader);
        if (i >= 2) {
            OrgRecord org = orgs[0];
            org.id = 100 + i;
            org.orgLevel = i == 2 ? 1 : 2;
            org.divisionOrgId = 102;
            org.brigadeOrgId = i == 2 ? kNoneId : org.id;
            orgs.push_back(org);
        }
        orgs[size_t(i)].leaderId = leader.id;
    }
    units[0].orgNodeId = 103;
    units[0].attachedOrgId = 102;
    units[0].leaderId = 53;
    units[1].leaderId = 51;
    UnitRecord sibling = units[0];
    sibling.id = 3;
    sibling.hexId = 506;
    sibling.orgNodeId = 104;
    sibling.attachedOrgId = kNoneId;
    sibling.leaderId = 54;
    units.push_back(sibling);
    sibling.id = 4;
    sibling.hexId = 508;
    sibling.orgNodeId = 100;
    sibling.leaderId = 50;
    sibling.formation = 1;
    units.push_back(sibling);
    const auto table = [](const std::string& text, const char* file) {
        return parseSpreadTable(reinterpret_cast<const uint8_t*>(text.data()), text.size(), file);
    };
    set.roster = resolveRoster(units, leaders, orgs, table(test::kUnitTypeText, "UNITTYPE.TXT"),
                               table(test::kWeaponText, "WEAPON.TXT"));
    return test::buildFixtureModel(std::move(set));
}

}  // namespace

TEST_CASE("Command bands replay the original HARDEE1 roster across a move and a half reset", "[commanders]") {
    namespace fs = std::filesystem;
    const auto root = fs::path(CWG2_REPO_ROOT);
    const GameDataPaths paths{root / "engine" / "data" / "CWG2DATA"};
    BattleModel m(loadScenarioSet(paths, paths.scenarioDir() / "HARDEE1.NSC"));
    BattleState& s = m.state;
    s.blendCommanders = true;
    s.units.clear();
    s.pendingReinforcements.clear();
    // The session had three extra arrivals. Use the live roster's ids, orgs,
    // attachments and positions for all 49 original records (meta.json).
    for (const auto* file : {"20260731T105605_after-attack-1", "20260731T105725_after-attack-2",
                             "20260731T105914_after-attack-3"}) {
        CAPTURE(file);
        const auto path = root / "re/dumps/dyntrace-oracle-w3" / (std::string(file) + ".roster.bin");
        std::ifstream input(path, std::ios::binary);
        const std::vector<char> bytes((std::istreambuf_iterator<char>(input)), {});
        REQUIRE(bytes.size() >= 49 * 0xf8);
        const auto field = [&](int row, int offset) {
            int n;
            std::memcpy(&n, bytes.data() + row * 0xf8 + offset, sizeof n);
            return n;
        };
        s.units.resize(49);
        for (int i = 0; i < 49; ++i) {
            auto& u = s.units[size_t(i)];
            u.rosterIndex = i;
            u.orgIdx = m.set.roster.orgIndexById(field(i, 4));
            REQUIRE(u.orgIdx >= 0);
            u.attachedOrgIdx = m.set.roster.orgIndexById(field(i, 0xc0));
            u.hexId = field(i, 0x8c);
            u.men = field(i, 0xbc);
        }
        s.rebuildUnitIndex();
        // Attack 2 changed positions but retained the first snapshot.
        if (!std::string_view(file).ends_with("-2")) refreshCommanderBands(s);
        for (int i = 0; i < 49; ++i) {
            CAPTURE(i);
            CHECK(s.units[size_t(i)].hqBand == field(i, 0xdc));
            CHECK(s.units[size_t(i)].commanderNear == bool(field(i, 0xe0)));
        }
    }
}

TEST_CASE("Echelon influence samples distance at half start and formation, attachment and health live",
          "[commanders]") {
    auto s = makeChart().state;
    auto setRatings = [&](int leader, int value) {
        auto& l = s.leaders[size_t(leader)];
        l.u6 = l.u7 = l.u8 = value;
        l.health = 99;
    };
    setRatings(0, 80);
    setRatings(2, 20);
    setRatings(3, 98);
    setRatings(4, 91);
    auto& sibling = s.units[2];
    const auto rating = [&](Slot slot) { return int(leaderInfluenceValue(s, sibling, slot)); };
    CHECK(rating(Slot::kSeverityBias) == 91);  // Beginner
    s.blendCommanders = true;
    refreshCommanderBands(s);
    CHECK(sibling.hqBand == 1);
    CHECK(sibling.commanderNear);
    // 91 + (-11)/2 = 86, then 86 + (-66)/2 = 53.
    CHECK(rating(Slot::kSeverityBias) == 53);
    CHECK(rating(Slot::kMoraleBlend) == 53);
    CHECK(rating(Slot::kBreakpoint) == 53);
    CHECK(leaderBoxStats(s, sibling).delta[0] == -38);
    CHECK(leaderInfluenceValue(s, s.units[0], Slot::kBreakpoint) == 50);  // attached, first blend only
    s.units[3].formation = 0;
    CHECK(rating(Slot::kMoraleBlend) == 56);
    CHECK(rating(Slot::kBreakpoint) == 56);
    CHECK(rating(Slot::kSeverityBias) == 53);
    s.leaders[0].health = 80;  // 80 -> 72
    CHECK(rating(Slot::kSeverityBias) == 51);
    s.moveUnit(3, 514);
    s.moveUnit(0, 502);
    CHECK(rating(Slot::kSeverityBias) == 51);
    refreshCommanderBands(s);
    CHECK(sibling.hqBand == 2);
    CHECK_FALSE(sibling.commanderNear);
    CHECK(rating(Slot::kSeverityBias) == 87);  // 91 + (-19)/4
    s.moveUnit(3, 515);
    refreshCommanderBands(s);
    CHECK(rating(Slot::kSeverityBias) == 91);
}

TEST_CASE("Commander targets use the first occupant and the scenario's subordinate echelon", "[commanders]") {
    auto model = makeChart();
    auto& s = model.state;
    const std::string text = "ID\tMP\r\n9001\t5\r\n";
    const auto types = parseSpreadTable(reinterpret_cast<const uint8_t*>(text.data()), text.size(), "UNITTYPE.TXT");
    s.units[0].mp = 4;
    CHECK_FALSE(reassignableCommander(s, 0, types));
    s.units[0].mp = 5;
    REQUIRE(reassignableCommander(s, 0, types) == 2);
    CHECK_FALSE(reassignCommander(s, 0, 506, types, 1));
    CHECK_FALSE(reassignCommander(s, 0, 1010, types, 0));
    CHECK_FALSE(reassignCommander(s, 0, 508, types, 0));
    s.orgs[4].ancestorIds[1] = 999;
    CHECK_FALSE(reassignCommander(s, 0, 506, types, 0));
    s.orgs[4].ancestorIds[1] = 102;
    s.orgs[4].level = 1;
    CHECK_FALSE(reassignCommander(s, 0, 506, types, 0));
    s.orgs[4].level = 2;
    s.moveUnit(3, 506);
    REQUIRE(s.applyHexOrder(506, {3, 2}));
    CHECK_FALSE(reassignCommander(s, 0, 506, types, 0));
    REQUIRE(s.applyHexOrder(506, {2, 3}));
    s.scenarioLevel = 3;
    CHECK_FALSE(reassignCommander(s, 0, 506, types, 0));
    s.orgs[2].level = 2;
    s.orgs[4].level = 3;
    s.orgs[2].ancestorIds[2] = s.orgs[4].ancestorIds[2] = 102;
    s.orgs[4].ancestorIds[1] = 999;
    s.units[2].mp = 0;
    REQUIRE(reassignCommander(s, 0, 506, types, 0) == 2);
    CHECK(s.units[2].mp == 0);
    CHECK(s.units[2].attachedOrgIdx == 2);
    CHECK(s.units[0].attachedOrgIdx == -1);
}

TEST_CASE("Reassignment prompts, filters orders, cancels and holds the selected new carrier", "[commanders]") {
    test::Harness h;
    test::installMenuFont(h.ctx);
    test::RecordingScreenManager screens;
    h.ctx.screens = &screens;
    Prefs prefs;
    h.ctx.prefs = &prefs;
    SECTION("Intermediate") { prefs.difficulty = Difficulty::Intermediate; }
    SECTION("Advanced") { prefs.difficulty = Difficulty::Advanced; }
    BattleScreen screen(makeChart());
    screen.enter(h.ctx);
    screen.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    const auto& m = screen.model();
    REQUIRE(m.state.blendCommanders);
    REQUIRE(m.state.units[0].hqBand == 1);
    REQUIRE(screen.devSelectHex(506));
    screen.handleEvent(h.ctx, UiEvent::text('A'));
    CHECK(screens.noticeText.starts_with("To reassign commanders"));
    CHECK_FALSE(m.placingCommanderOrg);
    REQUIRE(screen.devSelectHex(505));
    REQUIRE(test::clickMenuItem(screen, h.ctx, 0x9c9f));
    REQUIRE(m.placingCommanderOrg == 2);
    CHECK(screens.noticeText.find("Leader 2 may be reassigned") != std::string::npos);
    screen.handleEvent(h.ctx, UiEvent::text('n'));
    CHECK(m.selectedUnit == 0);
    REQUIRE(screen.camera());
    const auto click = test::leftClickHex(*screen.camera(), 5, 6);
    screen.handleEvent(h.ctx, UiEvent::mouseDown(click.x, click.y, true));
    CHECK_FALSE(m.placingCommanderOrg);
    CHECK(m.state.units[0].attachedOrgIdx == 2);
    // 00417010 leaves the current-side panel selection in place on enemy inspection.
    const auto enemy = test::leftClickHex(*screen.camera(), 10, 10);
    screen.handleEvent(h.ctx, UiEvent::mouseDown(enemy.x, enemy.y, true));
    REQUIRE(m.selectedUnit == 1);
    screen.handleEvent(h.ctx, UiEvent::text('a'));
    screen.handleEvent(h.ctx, test::leftClickHex(*screen.camera(), 5, 4));
    CHECK(m.placingCommanderOrg == 2);
    screen.handleEvent(h.ctx, click);
    CHECK(m.selectedUnit == 2);
    CHECK(m.state.units[0].attachedOrgIdx == -1);
    CHECK(m.state.units[2].attachedOrgIdx == 2);
    CHECK(m.state.units[2].mp == 5);
    CHECK(attachedCommanders(m.state)[2]);
    CHECK(leaderBoxStats(m.state, m.state.units[2]).leaderIdx == 2);
    screen.update(h.ctx, 0.499);
    CHECK(m.placingCommanderOrg == 2);
    screen.update(h.ctx, 0.001);
    CHECK_FALSE(m.placingCommanderOrg);
    auto save = screen.buildSaveGame();
    save.scenarioStem = save.displayName = "Reassigned";
    std::string err;
    auto parsed = parseSaveText(writeSaveText(save), &err);
    INFO(err);
    REQUIRE(parsed);
    const auto restored = restoreBattle(*parsed, m.set, {});
    CHECK(restored.model.state.units[0].attachedOrgIdx == -1);
    CHECK(restored.model.state.units[2].attachedOrgIdx == 2);
}

TEST_CASE("Name Change follows the live commander on either panel", "[nameleader149]") {
    auto m = makeChart();
    m.state.currentSide = 1;
    REQUIRE(battleLeaderName(m, 0) == "Leader 2");
    REQUIRE(renameBattleLeader(m, 0, "01234567890123456789"));
    CHECK(m.set.roster.leaders[2].name == "012345678901234567");
    CHECK(m.state.leaders[2].renamed);
    CHECK(m.state.leaders[2].name == m.set.roster.leaders[2].name);
    CHECK(m.set.roster.leaders[3].name == "Leader 3");
    REQUIRE(renameBattleLeader(m, 2, ""));
    CHECK(battleLeaderName(m, 2) == "");
    CHECK(m.state.leaders[4].renamed);
    m.state.orgs[2].commanderIdx = -1;
    CHECK_FALSE(battleLeaderName(m, 0));
    CHECK_FALSE(renameBattleLeader(m, 0, "Vacant"));
    m.state.orgs[2].commanderIdx = 5;
    m.state.leaders.emplace_back().name = "New officer";
    REQUIRE(battleLeaderName(m, 0) == "New officer");
    REQUIRE(renameBattleLeader(m, 0, "Jones"));
    CHECK(m.state.leaders.back().name == "Jones");
    CHECK_FALSE(renameBattleLeader(m, -1, "Unknown"));
}

TEST_CASE("Name Change edits the unit and its own org independently of move undo", "[nameunit149]") {
    auto m = makeChart();
    auto& unit = m.state.units[0];
    auto& roster = m.set.roster;
    std::swap(unit.rosterIndex, m.state.units[2].rosterIndex);
    std::swap(roster.units[0], roster.units[2]);
    roster.units[2].name = "Original";
    const auto superior = m.state.orgs[2].name;
    const auto sibling = roster.units[0].name;
    CHECK(battleUnitName(m, 0) == "Original");
    UndoStack undo;
    undo.push({0, unit, {}});
    m.state.moveUnit(0, 504);
    REQUIRE(renameBattleUnit(m, 0, "First Brigade"));
    REQUIRE(undo.undoLast(m.state));
    CHECK(unit.hexId == 505);
    CHECK(unit.nameEdit == "First Brigade");
    CHECK(roster.units[2].name == "First Brigade");
    CHECK(roster.units[0].name == sibling);
    CHECK(roster.orgs[3].name == "First Brigade");
    CHECK(m.state.orgs[3].name == "First Brigade");
    CHECK(m.state.orgs[2].name == superior);
    REQUIRE(renameBattleUnit(m, 0, ""));
    CHECK(unit.nameEdit == "");
    CHECK(battleUnitName(m, 0) == "");
    unit.orgIdx = -1;
    REQUIRE(renameBattleUnit(m, 0, std::string(31, 'u')));
    CHECK(battleUnitName(m, 0) == std::string(29, 'u'));
    unit.rosterIndex = -1;
    CHECK_FALSE(renameBattleUnit(m, 0, "Unknown"));
    CHECK_FALSE(battleUnitName(m, -1));
}

TEST_CASE("Battle panel name clicks edit the displayed unit on either side", "[namepanel149]") {
    test::Harness h;
    test::installMenuFont(h.ctx);
    auto m = makeChart();
    m.state.aiControlled = {false, true};
    m.set.roster.units[1].name = "Right";
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    const auto send = [&](UiEvent e) { s.handleEvent(h.ctx, e); };
    const auto dialog = [&] { return BattleScreenTestApi::nameChangeModal(s); };
    send(UiEvent::key(UiKey::Enter));
    REQUIRE(s.devSelectHex(505));
    REQUIRE(s.devSelectHex(1010));
    REQUIRE(s.hud().lastSelected(0) == 0);
    REQUIRE(s.hud().lastSelected(1) == 1);
    IndexedFramebuffer before, after;
    s.render(h.ctx, before);
    send(UiEvent::mouseDown(20, 428));
    REQUIRE(dialog());
    CHECK(dialog()->text() == "Leader 2");
    s.render(h.ctx, after);
    int changed = 0;
    for (int y = 180; y < 300; ++y)
        for (int x = 100; x < 540; ++x)
            if (before.pixel(x, y) != after.pixel(x, y)) ++changed;
    CHECK(changed > 100);
    send(UiEvent::key(UiKey::Backspace));
    send(UiEvent::text('N'));  // also the Next Unit accelerator
    CHECK(s.model().selectedUnit == 1);
    CHECK(battleLeaderName(s.model(), 0) == "Leader 2");
    BattleScreenTestApi::modelForTest(s).state.units[0].stat9 = 0;
    const int morale = BattleScreenTestApi::refreshedStat9ForTest(s, 0);
    REQUIRE(morale != 0);
    send(UiEvent::key(UiKey::Enter));
    CHECK_FALSE(dialog());
    CHECK(battleLeaderName(s.model(), 0) == "Leader N");
    CHECK(s.model().state.units[0].stat9 == morale);
    CHECK(s.model().set.roster.leaders[3].name == "Leader 3");
    send(UiEvent::mouseDown(353, 428));
    REQUIRE(dialog());
    CHECK(dialog()->text() == "Leader 1");
    send(UiEvent::text('X'));
    send(UiEvent::key(UiKey::Escape));
    CHECK_FALSE(dialog());
    CHECK(battleLeaderName(s.model(), 1) == "Leader 1");
    send(UiEvent::mouseDown(542, 437));
    REQUIRE(dialog());
    CHECK(dialog()->text() == "Right");
    send(UiEvent::text('!'));
    send(UiEvent::key(UiKey::Enter));
    CHECK(battleUnitName(s.model(), 1) == "Right!");
    CHECK(s.model().set.roster.orgs[1].name == "Right!");
}

TEST_CASE("Battle panel name clicks respect the window, compact row, visibility and play mode", "[namepanel149]") {
    test::Harness h;
    auto m = makeChart();
    m.state.aiControlled = {false, true};
    BattleScreen s(std::move(m));
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(s.devSelectHex(505));
    const auto click = [&](int x, int y, bool right = false) {
        s.handleEvent(h.ctx, UiEvent::mouseDown(x, y, right));
        return BattleScreenTestApi::nameChangeModal(s) != nullptr;
    };
    auto& state = BattleScreenTestApi::modelForTest(s).state;
    SECTION("hotseat") {
        state.aiControlled = {false, false};
        CHECK_FALSE(click(120, 429));
        CHECK_FALSE(click(20, 428));
    }
    SECTION("AI turn") {
        state.aiControlled = {true, false};
        CHECK_FALSE(click(20, 428));
    }
    SECTION("a hidden defender stays selected but neither name is available until spotted") {
        state.fogOfWar = true;
        state.units[1].spotted = false;
        state.units[1].stat9 = 0;
        BattleScreenTestApi::input(s).noteCombatSelection(0, 1);
        REQUIRE(s.hud().lastSelected(1) == 1);
        CHECK_FALSE(click(353, 428));
        CHECK_FALSE(click(453, 429));
        CHECK(state.units[1].stat9 == 0);
        CHECK(s.hud().lastSelected(1) == 1);

        state.units[1].spotted = true;
        REQUIRE(click(353, 428));
        CHECK(BattleScreenTestApi::nameChangeModal(s)->text() == "Leader 1");
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));
        REQUIRE(click(453, 429));
        const auto name = BattleScreenTestApi::nameChangeModal(s)->text();
        s.handleEvent(h.ctx, UiEvent::text('!'));
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        CHECK(battleUnitName(s.model(), 1) == name + "!");
    }
    SECTION("inclusive bounds and left button") {
        CHECK_FALSE(click(19, 428));
        CHECK_FALSE(click(111, 429));
        CHECK_FALSE(click(209, 439));
        CHECK_FALSE(click(211, 429));
        CHECK_FALSE(click(20, 428, true));
        CHECK(click(110, 438));
    }
    SECTION("bottom right unit corner") {
        CHECK(click(210, 438));
    }
    SECTION("stat row wins the overlap") {
        CHECK_FALSE(click(120, 428));
        CHECK(s.hud().expandedView(0));
    }
    SECTION("floating minimap above the name") {
        const Rect map = s.hud().minimapRect();
        CHECK_FALSE(click(map.x + 5, map.y + 2));
        s.handleEvent(h.ctx, UiEvent::mouseMove(25, 416));
        s.handleEvent(h.ctx, UiEvent::mouseUp(25, 416));
        REQUIRE(s.hud().minimapRect().contains(25, 430));
        CHECK_FALSE(click(25, 430));
    }
    SECTION("leader row expanded") {
        CHECK_FALSE(click(30, 390));
        CHECK_FALSE(click(20, 428));
        CHECK(click(120, 429));
    }
    SECTION("unit row expanded") {
        CHECK_FALSE(click(150, 398));
        CHECK_FALSE(click(120, 429));
        CHECK(click(20, 428));
    }
}
