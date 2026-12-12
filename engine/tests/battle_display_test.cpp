#include <catch2/catch_test_macros.hpp>

#include "battle_screen_test_util.h"
#include "rules/spotting.h"
#include "rules_test_util.h"

using namespace cwg2;

TEST_CASE("Display accelerators and menu share checks, with one Overview highlight at a time", "[display]") {
    test::Harness h;
    test::installMenuFont(h.ctx);
    BattleScreen screen(test::makeTestModel());
    screen.enter(h.ctx);
    const MenuBar& bar = screen.menuBar();
    auto send = [&](UiEvent event) { screen.handleEvent(h.ctx, event); };
    send(UiEvent::key(UiKey::Enter));
    CHECK_FALSE(bar.checked(0x9c48));
    for (int command : {0x9c55, 0x9cd7, 0x9c76}) CHECK(bar.checked(command));
    send(UiEvent::text('g'));
    send(UiEvent::text('O'));
    send(UiEvent::text('i'));
    send(UiEvent::ctrl('M'));
    CHECK(bar.checked(0x9c48));
    CHECK_FALSE(screen.hud().overviewVisible());
    for (int command : {0x9c55, 0x9cd7, 0x9c76}) CHECK_FALSE(bar.checked(command));
    for (int command : {0x9c48, 0x9c55, 0x9cd7, 0x9c76})
        REQUIRE(test::clickMenuItem(screen, h.ctx, command));
    CHECK_FALSE(screen.model().display.grid);
    CHECK(screen.hud().overviewVisible());
    CHECK(screen.model().display.defended);
    CHECK(screen.model().display.grayout);
    send(UiEvent::key(UiKey::F11));
    constexpr int choices[] = {0x9cda, 0x9cee, 0x9cef, 0x9cf0, 0x9cf1, 0x9cf2};
    for (int command : choices) CHECK_FALSE(bar.checked(command));
    for (int i = 0; i < 6; ++i) {
        CAPTURE(i);
        const auto key = static_cast<UiKey>(int(UiKey::CtrlF2) + i);
        send(UiEvent::key(key));
        send(UiEvent::key(key, false, true));  // ignore repeats
        for (int command : choices) CHECK(bar.checked(command) == (choices[i] == command));
        CHECK(bar.checked(0x9ce5));  // F11 is independent
    }
    for (int i = 5; i >= 0; --i) {
        REQUIRE(test::clickMenuItem(screen, h.ctx, choices[i]));
        CHECK(bar.checked(choices[i]) == (i < 5));
    }
}

TEST_CASE("Hiding the Overview cancels a drag and releases its screen area", "[display]") {
    BattleHud hud;
    hud.resetMinimap(30, 30);
    Camera camera(30, 30);
    const Rect mm = hud.minimapRect();
    REQUIRE(hud.handleEvent(UiEvent::mouseDown(mm.x + 3, mm.y + 3), camera));
    hud.setOverviewVisible(false);
    CHECK_FALSE(hud.minimapFocused());
    CHECK_FALSE(hud.handleEvent(UiEvent::mouseMove(mm.x - 5, mm.y), camera));
    CHECK_FALSE(hud.handleEvent(UiEvent::mouseDown(mm.x + 5, mm.y + 20), camera));
    hud.setOverviewVisible(true);
    CHECK(hud.minimapRect().x == mm.x);
    CHECK(hud.minimapRect().y == mm.y);
    const Rect content = hud.minimapContentRect();
    REQUIRE(hud.handleEvent(UiEvent::mouseDown(content.x + 41, content.y + 35), camera));
    CHECK(camera.scrollCol() == 10);
    CHECK(camera.scrollRow() == 10);
    REQUIRE(hud.handleEvent(UiEvent::mouseDown(content.x, content.y), camera));
    CHECK(camera.scrollCol() == 0);
    CHECK(camera.scrollRow() == 0);
}

TEST_CASE("Overview highlights live objectives and visible units at their staggered positions", "[display]") {
    using Choice = BattleModel::Highlight;
    test::Harness h;
    auto m = test::makeTestModel();
    BattleState& s = m.state;
    auto& own = s.units[0];
    auto& enemy = s.units[1];
    const auto& text = test::kWeaponText;
    const auto weapons = parseSpreadTable(reinterpret_cast<const uint8_t*>(text.data()), text.size(), "WEAPON.TXT");
    BattleHud hud;
    hud.load(h.ctx.paths);
    hud.resetMinimap(30, 30);
    hud.attachCombatTables(nullptr, &weapons);
    Camera camera(30, 30);
    IndexedFramebuffer fb;
    const Rect content = hud.minimapContentRect();
    const auto marked = [&](Choice choice, int hex) {
        m.display.highlight = choice;
        hud.render(h.ctx, fb, m, camera);
        const int col = hex / 100;
        return fb.pixel(content.x + col * 3 + 1, content.y + hex % 100 * 3 - (col & 1)) == 250;
    };
    CHECK(marked(Choice::Ready, 505));
    CHECK_FALSE(marked(Choice::Ready, 1010));
    own.mp = 0;
    CHECK_FALSE(marked(Choice::Ready, 505));
    s.setVpPair(505, {0, 10});
    CHECK(marked(Choice::VictoryPoints, 505));
    m.set.map.hexes[5 * 30 + 5].list18 = {1, 0};
    CHECK_FALSE(marked(Choice::VictoryPoints, 505));
    own.supply = 5;
    enemy.supply = 4;
    CHECK_FALSE(marked(Choice::LowSupply, 505));
    CHECK(marked(Choice::LowSupply, 1010));
    enemy.outcomeCode = kOutcomeRouted;
    CHECK(marked(Choice::Fleeing, 1010));
    s.scenarioLevel = 2;
    CHECK(marked(Choice::Commanders, 505));
    CHECK_FALSE(marked(Choice::Commanders, 1010));
    s.scenarioLevel = 3;
    CHECK_FALSE(marked(Choice::Commanders, 505));
    own.attachedOrgIdx = 0;
    CHECK(marked(Choice::Commanders, 505));
    s.fogOfWar = true;
    enemy.spotted = false;
    CHECK_FALSE(marked(Choice::Fleeing, 1010));
    CHECK_FALSE(marked(Choice::LowSupply, 1010));
    auto arrival = own;
    arrival.arrivalTurn = 2;
    arrival.hexId = 1112;
    s.pendingReinforcements.push_back(arrival);
    arrival.side = 1;
    arrival.hexId = 1312;
    arrival.spotted = true;
    s.pendingReinforcements.push_back(arrival);
    rules_test::CombatFixture fx(30, 30);
    const RuleTables tables{fx.unitTypes, fx.weapons, m.set.map, fx.tileInfo, fx.terrFx, fx.transFx};
    refreshSpotting(s, tables);
    CHECK_FALSE(marked(Choice::Reinforcements, 1312));
    CHECK(marked(Choice::Reinforcements, 1112));
    CHECK_FALSE(marked(Choice::Reinforcements, 505));
    CHECK_FALSE(marked(Choice::Commanders, 1112));
    s.fogOfWar = false;
    refreshSpotting(s, tables);
    CHECK(marked(Choice::Reinforcements, 1312));
}

TEST_CASE("Grid and range shading change only the displayed map", "[display]") {
    test::Harness h;
    for (const char* name : {"MAPBITS.LBM", "NMAPBITS.LBM"})
        test::writeMinimalLbm(h.dir / "PICS" / name, 640, 480, 82);
    auto m = test::makeTestModel();
    m.state.units[0].mp = 2;
    BattleScreen screen(std::move(m));
    screen.enter(h.ctx);
    screen.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(screen.devSelectHex(505));
    REQUIRE(screen.devMoveRangePtr());
    const auto before = *screen.devMoveRangePtr();
    IndexedFramebuffer fb;
    screen.render(h.ctx, fb);
    const auto far = hexToScreen(*screen.camera(), 1, 7);
    REQUIRE_FALSE(before.contains(107));
    CHECK(fb.pixel(far.x + 35, far.y + 30) == 83);
    screen.handleEvent(h.ctx, UiEvent::ctrl('M'));
    screen.render(h.ctx, fb);
    CHECK(fb.pixel(far.x + 35, far.y + 30) != 83);
    REQUIRE(screen.devMoveRangePtr());
    CHECK(*screen.devMoveRangePtr() == before);
    const auto hex = hexToScreen(*screen.camera(), 4, 4);
    CHECK(fb.pixel(hex.x + 35, hex.y - 1) != 0x76);
    screen.handleEvent(h.ctx, UiEvent::text('G'));
    screen.render(h.ctx, fb);
    CHECK(fb.pixel(hex.x + 35, hex.y - 1) == 0x76);
}
