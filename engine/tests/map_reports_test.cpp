#include <catch2/catch_test_macros.hpp>

#include "battle/map_report_paint.h"
#include "battle_screen_test_util.h"
#include "rules_test_util.h"

using namespace cwg2;

namespace {

// One pixel per digit, at its ASCII value. Digits advance two and spaces three.
FontAtlas digits() {
    IndexedImage sheet;
    sheet.width = 640;
    sheet.height = 32;
    sheet.pixels.resize(640 * 32);
    for (int ch = '-'; ch <= '9'; ++ch) sheet.pixels[(ch - 32) * 10] = uint8_t(ch);
    return FontAtlas::carve(sheet, kMenuFontSpec);
}

struct ReportFixture {
    rules_test::CombatFixture fx;
    BattleModel model = rules_test::healthyCombatModel(
        fx, {{1000, 0, 101, 9001, 501, 100}, {1001, 0, 101, 9002, 501, 100}, {2001, 1, 303, 9001, 501, 100}});
    FontAtlas font = digits();
    MapReports reports;
    void hideFirstUnit() {
        model.state.fogOfWar = true;
        model.state.currentSide = 1;
        model.state.units[0].spotted = false;
    }

    IndexedFramebuffer paint(int hex = 101, ScreenXY pos = {100, 100}, bool half = false) const {
        IndexedFramebuffer fb;
        MapReportPaint layer{reports, {fx.unitTypes, fx.weapons, model.set.map, fx.tileInfo, fx.terrFx, fx.transFx},
                             font, 0, [this](int i) { return model.state.unitVisible(i); }};
        layer.draw(fb, model, hex, pos, 0, half);
        return fb;
    }
};

}  // namespace

TEST_CASE("Map reports pair every menu entry with its accelerator and maintain one tick per row", "[map-reports]") {
    test::Harness h;
    test::installMenuFont(h.ctx);
    BattleScreen screen(test::makeTestModel());
    screen.enter(h.ctx);
    const MenuBar& bar = screen.menuBar();
    CHECK(bar.checked(0x9ce6));
    auto key = [&](UiKey k) { screen.handleEvent(h.ctx, UiEvent::key(k)); };
    key(UiKey::F2);
    CHECK_FALSE(bar.checked(0x9cdc));  // opening modal
    key(UiKey::Enter);
    constexpr int commands[] = {0x9cdc, 0x9cdd, 0x9cde, 0x9cdf, 0x9ce0, 0x9ceb, 0x9cea, 0x9ce3, 0x9ce4, 0x9ce5, 0x9ce6};
    for (int i = 0; i < 11; ++i) {
        const int cmd = commands[i];
        CAPTURE(i, cmd);
        REQUIRE(bar.enabled(cmd));
        const bool initial = bar.checked(cmd);
        key(static_cast<UiKey>(int(UiKey::F2) + i));
        CHECK(bar.checked(cmd) != initial);
        REQUIRE(test::clickMenuItem(screen, h.ctx, cmd));
        CHECK(bar.checked(cmd) == initial);
    }
    key(UiKey::F2);
    key(UiKey::F5);
    key(UiKey::F9);
    key(UiKey::F12);
    key(UiKey::F3);
    CHECK_FALSE(bar.checked(0x9cdc));
    for (int id : {0x9cdd, 0x9cdf, 0x9ce3, 0x9ce6}) CHECK(bar.checked(id));
    key(UiKey::F11);
    for (int id : commands) CHECK(bar.checked(id) == (id == 0x9ce5));
    key(UiKey::F6);
    CHECK_FALSE(bar.checked(0x9ce5));
    CHECK(bar.checked(0x9ce0));
    CHECK_FALSE(bar.checked(0x9ce6));
    key(UiKey::F11);
    key(UiKey::F12);
    CHECK(bar.checked(0x9ce6));
    CHECK_FALSE(bar.checked(0x9ce5));
}

TEST_CASE("Battle draws the F12 labels and F9 numbers through the live map pass", "[map-reports]") {
    test::Harness h;
    h.ctx.menuFont = std::make_unique<FontAtlas>(digits());
    auto model = test::makeTestModel();
    model.set.map.hexes[4 * 30 + 4].labelId = 1;
    model.set.map.hexes[4 * 30 + 4].elevGrid = 7;
    model.set.labels = buildMapLabels({{1, "9"}});
    BattleScreen screen(std::move(model));
    screen.enter(h.ctx);
    screen.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(screen.camera());
    const auto origin = hexToScreen(*screen.camera(), 4, 4);
    IndexedFramebuffer fb;
    screen.render(h.ctx, fb);
    CHECK(fb.pixel(origin.x + 3, origin.y + 16) == '9');
    screen.handleEvent(h.ctx, UiEvent::key(UiKey::F12));
    screen.handleEvent(h.ctx, UiEvent::key(UiKey::F9));
    screen.render(h.ctx, fb);
    CHECK(fb.pixel(origin.x + 3, origin.y + 16) != '9');
    CHECK(fb.pixel(origin.x + 37, origin.y + 49) == '7');
}

TEST_CASE("Map reports use live slot zero without a selection, suppressing hidden values", "[map-reports]") {
    ReportFixture f;
    BattleUnit& u = f.model.state.units[0];
    u.stat7 = u.stat8 = u.stat9 = 100;
    u.mp = 2;
    f.model.state.scenarioLevel = 3;
    f.reports.toggle(MapReport::Firepower);
    f.reports.toggle(MapReport::Morale);
    auto fb = f.paint();
    CHECK(fb.pixel(134, 105) == '2');  // estimate 155, round(1.55)
    CHECK(fb.pixel(128, 127) == '1');
    CHECK(fb.pixel(132, 127) == '0');
    f.reports.toggle(MapReport::MaxMp);
    f.reports.toggle(MapReport::RemainingMp);
    fb = f.paint();
    CHECK(fb.pixel(134, 105) == '5');
    CHECK(fb.pixel(134, 127) == '2');
    f.hideFirstUnit();
    fb = f.paint();
    CHECK(fb.pixel(134, 105) == 0);
    CHECK(fb.pixel(134, 127) == 0);
}

TEST_CASE("Terrain reports select the visible occupant or the selected unit on empty and hidden hexes", "[map-reports]") {
    ReportFixture f;
    f.reports.toggle(MapReport::Natural);
    f.reports.toggle(MapReport::Prepared);
    f.reports.toggle(MapReport::TerrainMorale);
    CHECK(f.paint().pixel(137, 105) == 0);
    f.model.selectedUnit = 2;
    auto fb = f.paint(202);
    CHECK(fb.pixel(137, 105) == '2');
    CHECK(fb.pixel(137, 127) == '6');
    CHECK(fb.pixel(137, 149) == '3');
    f.model.state.units[0].unitTypeIdx = -1;
    CHECK(f.paint().pixel(137, 105) == 0);
    f.hideFirstUnit();
    CHECK(f.paint().pixel(137, 105) == '2');
    f.model.state.aiControlled = {false, true};
    f.model.state.units[2].spotted = false;
    CHECK(f.paint(202).pixel(137, 105) == 0);
    f.model.selectedUnit.reset();
    f.model.set.map.hexes[7].elevGrid = 7;
    f.reports.toggle(MapReport::Height);
    CHECK(f.paint().pixel(137, 149) == '7');
    f.reports.toggle(MapReport::HexNumber);
    CHECK(f.paint().pixel(128, 149) == '1');
    CHECK(f.paint().pixel(130, 149) == '0');
    CHECK(f.paint().pixel(132, 149) == '1');
    CHECK(f.paint(101, {100, 309}).pixel(128, 358) == 0);  // one pixel below clip
}

TEST_CASE("F11 reads both changed VP values, omits zero and uses value-mode MAPBITS cuts", "[map-reports]") {
    ReportFixture f;
    f.reports.toggle(MapReport::VictoryPoints);
    f.model.state.setVpPair(101, {15, -3});
    auto fb = f.paint();
    CHECK(fb.pixel(129, 127) == '1');
    CHECK(fb.pixel(131, 127) == '5');
    CHECK(fb.pixel(129, 108) == '-');
    CHECK(fb.pixel(131, 108) == '3');
    f.model.state.setVpPair(101, {0, 0});
    CHECK(f.paint().pixel(132, 127) == 0);
    const auto bits = MapBitsSet::forTest({});
    CHECK(bits.vpValueSide(0)->srcX == 490);
    CHECK(bits.vpValueSide(0)->srcY == 0);
    CHECK(bits.vpValueSide(1)->srcY == 60);
    CHECK(bits.vpOwner(0, true)->srcX == 350);
    CHECK(bits.vpOwner(1, true)->srcX == 420);
    CHECK(bits.vpOwner(kUnownedHex, true)->srcX == 280);
}

TEST_CASE("Half-map reports use the compact offsets and field widths", "[map-zoom][map-reports]") {
    ReportFixture f;
    f.model.state.units[0].mp = 2;
    f.reports.toggle(MapReport::MaxMp);
    f.reports.toggle(MapReport::RemainingMp);
    f.reports.toggle(MapReport::HexNumber);
    f.model.set.map.hexes[1 * f.model.set.map.info.ysize + 1].hexId = 101;
    auto fb = f.paint(101, {100, 100}, true);
    CHECK(fb.pixel(120, 99) == '5');
    CHECK(fb.pixel(120, 113) == '2');
    CHECK(fb.pixel(111, 120) == '1');
    f.reports.toggle(MapReport::VictoryPoints);
    f.model.state.setVpPair(101, {6, 3});
    fb = f.paint(101, {100, 100}, true);
    CHECK(fb.pixel(122, 109) == '6');
    CHECK(fb.pixel(122, 99) == '3');
}
