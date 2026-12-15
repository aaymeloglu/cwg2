#include <algorithm>
#include <filesystem>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

#include "assets/lbm.h"
#include "render/blit.h"
#include "battle_screen_test_util.h"
#include "shell/screens/command_tent_screen.h"
#include "shell/screens/reinforcements_report.h"

using namespace cwg2;

namespace {
const auto data = std::filesystem::path(CWG2_REPO_ROOT) / "engine/data/CWG2DATA";

struct Fixture {
    AppContext ctx;
    BattleModel model;
    SpreadTable types = loadSpreadTable(data / "SPREAD/UNITTYPE.TXT");
    SpreadTable weapons = loadSpreadTable(data / "SPREAD/WEAPON.TXT");
    TileSet tiles = TileSet::load(GameDataPaths{data}, loadTileInfo(data / "SPREAD/TILEINFO.TXT"), false);
    BattleHud hud;
    int offset = 0, presses = 0, closes = 0;
    ReinforcementsReport report{model, types, hud, offset,
                                [&] { ++presses; }, [&] { ++closes; }};

    Fixture() : model(loadScenarioSet(GameDataPaths{data}, data / "SCENARIO/CHAT5.NSC")) {
        model.state.currentSide = 1;
        ctx.paths = GameDataPaths{data};
        hud.resetMinimap(model.set.map.info.xsize, model.set.map.info.ysize);
        hud.attachTileSet(&tiles);
        hud.attachCombatTables(&types, &weapons);
    }
    void click(int x, int y) { report.handleEvent(ctx, UiEvent::mouseDown(x, y)); }
    void finish() { report.update(ctx, 0.121); }
};

bool sameRect(const IndexedFramebuffer& a, const IndexedFramebuffer& b, Rect r) {
    for (int y = r.y; y < r.y + r.h; ++y)
        for (int x = r.x; x < r.x + r.w; ++x)
            if (a.pixel(x, y) != b.pixel(x, y)) return false;
    return true;
}

void checkPage(Fixture& f, int start, int count) {
    REQUIRE(f.report.firstRow() == start);
    const auto& rows = f.report.rows();
    REQUIRE(start + count <= int(rows.size()));
    IndexedFramebuffer fb, expected;
    f.report.render(f.ctx, fb);
    blitImage(expected, loadLbm(data / "PICS/REINFRPT.LBM"), 0, 0);
    const auto font = FontAtlas::carve(loadLbm(data / "PICS/FONTS.LBM"),
                                       {0, 212, 300, 221, 10, 9, 9, "body"});
    for (int i = 0; i < count; ++i)
        font.drawTextPreserveClipped(expected, 192, 94 + 14 * i, rows[start + i].name, 327);
    // Include the next line so an extra row leaking onto this page fails too.
    CHECK(sameRect(fb, expected, {192, 94, 135, 19 * 14}));
}
}  // namespace

TEST_CASE("Reinforcements Report has a battle-preserving accelerator and menu route", "[reinforcements-report]") {
    test::Harness h;
    test::installMenuFont(h.ctx);
    BattleScreen battle(test::makeTestModel());
    battle.enter(h.ctx);
    REQUIRE(battle.menuBar().enabled(0x9ca0));
    battle.handleEvent(h.ctx, UiEvent::ctrl('R'));
    CHECK_FALSE(battle.overlayOpen());
    battle.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    const auto selected = battle.model().selectedUnit;
    const int turn = battle.model().state.turn;
    const auto count = battle.model().state.pendingReinforcements.size();
    battle.handleEvent(h.ctx, UiEvent::ctrl('R'));
    REQUIRE(battle.overlayOpen());
    battle.handleEvent(h.ctx, UiEvent::ctrl('T'));
    battle.handleEvent(h.ctx, UiEvent::mouseDown(592, 440, true));
    CHECK(battle.overlayOpen());
    battle.handleEvent(h.ctx, UiEvent::mouseDown(592, 440));
    CHECK_FALSE(battle.overlayOpen());
    REQUIRE(test::clickMenuItem(battle, h.ctx, 0x9ca0));
    REQUIRE(battle.overlayOpen());
    battle.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));
    CHECK_FALSE(battle.overlayOpen());
    CHECK(battle.model().selectedUnit == selected);
    CHECK(battle.model().state.turn == turn);
    CHECK(battle.model().state.pendingReinforcements.size() == count);
}

TEST_CASE("The report refuses the AI half", "[reinforcements-report]") {
    test::Harness h;
    auto model = test::makeTestModel();
    model.state.aiControlled[0] = true;
    BattleScreen battle(std::move(model));
    battle.enter(h.ctx);
    if (battle.turnModalOpen()) battle.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    battle.handleEvent(h.ctx, UiEvent::ctrl('R'));
    CHECK_FALSE(battle.overlayOpen());
}

TEST_CASE("Both Command Tent masks open the report and return to the tent", "[reinforcements-report]") {
    const char* hint = CommandTentScreen::hotspotCaption(TentHotspot::kReinforcements);
    REQUIRE(hint);
    CHECK(std::string_view(hint) == "Reinforcement Report");
    for (int side : {0, 1}) {
        CAPTURE(side);
        test::Harness h;
        for (const auto name : {"CCOMMAND.LBM", "UCOMMAND.LBM", "C5COLOR.LBM", "U5COLOR.LBM",
                                "REINFRPT.LBM", "FONTS.LBM", "FONT5.LBM", "MOUSE01.LBM"})
            std::filesystem::copy_file(data / "PICS" / name, h.dir / "PICS" / name);
        auto model = test::makeTestModel(side);
        model.state.currentSide = side;
        BattleScreen battle(std::move(model));
        battle.enter(h.ctx);
        battle.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        battle.handleEvent(h.ctx, UiEvent::ctrl('C'));
        REQUIRE(battle.overlayOpen());
        IndexedFramebuffer tent, fb;
        battle.render(h.ctx, tent);
        battle.handleEvent(h.ctx, UiEvent::mouseDown(side ? 406 : 57, side ? 244 : 141));
        battle.handleEvent(h.ctx, UiEvent::mouseUp(side ? 406 : 57, side ? 244 : 141));
        battle.render(h.ctx, fb);
        const auto paper = loadLbm(data / "PICS/REINFRPT.LBM");
        CHECK(fb.pixel(201, 211) == paper.pixels[211 * 640 + 201]);
        CHECK_FALSE(sameRect(fb, tent, {60, 30, 300, 50}));
        battle.handleEvent(h.ctx, UiEvent::mouseDown(592, 440));
        REQUIRE(battle.overlayOpen());
        battle.render(h.ctx, fb);
        CHECK(sameRect(fb, tent, {60, 30, 300, 50}));
        battle.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));
        CHECK_FALSE(battle.overlayOpen());
    }
}

TEST_CASE("CHAT5 Union turn 29 lists only that arrival group and marks its entry hexes", "[reinforcements-report]") {
    Fixture f;
    f.offset = 28;
    f.report.enter(f.ctx);
    const auto& rows = f.report.rows();
    REQUIRE(rows.size() == 18);
    CHECK(std::is_sorted(rows.begin(), rows.end(), [](auto& a, auto& b) { return a.typeId < b.typeId; }));
    CHECK(rows.front().type == "Infantry");
    // 004df390 puts the middle type-1001 slot first on this tied run.
    CHECK(rows.front().name == "Cockerill's Bde");
    auto first = std::find_if(rows.begin(), rows.end(), [](auto& r) { return r.name == "Moore's Bde"; });
    REQUIRE(first != rows.end());
    CHECK(first->men == 2254);
    CHECK(first->hexId == 381);
    IndexedFramebuffer fb;
    f.report.render(f.ctx, fb);
    // 72x98, fitted to 181x247 at (441,192). Odd column 3 shifts up one before scaling.
    CHECK(fb.pixel(449, 396) == 252);
    CHECK(fb.pixel(449, 398) != 252);
    IndexedFramebuffer expected;
    blitImage(expected, loadLbm(data / "PICS/REINFRPT.LBM"), 0, 0);
    const FontAtlas header = FontAtlas::carve(loadLbm(data / "PICS/FONT5.LBM"),
                                               {0, 277, 220, 307, 16, 15, 15, "heading"});
    header.drawTextPreserve(expected, 67, 34, " November 24, 1863  8:00");
    CHECK(sameRect(fb, expected, {67, 34, 340, 16}));
    CHECK(sameRect(fb, expected, {590, 439, 35, 18}));
    checkPage(f, 0, 18);
    f.click(40, 363);
    CHECK(f.presses == 0);
    f.click(489, 151);
    f.finish();
    CHECK(f.offset == 27);
    CHECK(f.report.rows().empty());
    f.report.render(f.ctx, fb);
    CHECK(fb.pixel(449, 396) != 252);
    f.click(450, 184);
    f.report.handleEvent(f.ctx, UiEvent::mouseMove(252, 184));
    f.report.handleEvent(f.ctx, UiEvent::mouseUp(252, 184));
    f.report.render(f.ctx, fb);
    CHECK(sameRect(fb, expected, {440, 180, 180, 12}));
}

TEST_CASE("Reinforcements Report pages consecutive arrivals and resets on a time change", "[reinforcements-report]") {
    Fixture f;
    auto& pending = f.model.state.pendingReinforcements;
    REQUIRE(pending.size() >= 19);
    pending.resize(19);
    for (auto& unit : pending) {
        unit.side = 1;
        unit.arrivalTurn = 29;
    }
    f.offset = 28;
    f.report.enter(f.ctx);
    REQUIRE(f.report.rows().size() == 19);
    checkPage(f, 0, 18);
    f.click(40, 363);
    f.finish();
    checkPage(f, 18, 1);
    f.click(40, 363);
    f.finish();
    checkPage(f, 18, 1);
    f.click(40, 52);
    f.finish();
    checkPage(f, 0, 18);
    f.click(40, 363);
    f.finish();
    f.click(489, 151);
    f.finish();
    CHECK(f.report.rows().empty());
    CHECK(f.report.firstRow() == 0);
    f.click(540, 151);
    f.finish();
    checkPage(f, 0, 18);
}

TEST_CASE("Display highlights overlay scheduled dots without changing the report", "[reinforcements-report]") {
    Fixture f;
    f.offset = 28;
    f.model.display.highlight = BattleModel::Highlight::Reinforcements;
    f.report.enter(f.ctx);
    IndexedFramebuffer fb;
    f.report.render(f.ctx, fb);
    CHECK(fb.pixel(449, 396) == 250);
    f.click(490, 151);
    f.finish();
    CHECK(f.report.rows().empty());
    f.report.render(f.ctx, fb);
    CHECK(fb.pixel(449, 396) == 250);
}

TEST_CASE("Arrow flash delays the action, queues input and clamps to the player's last turn", "[reinforcements-report]") {
    Fixture f;
    auto& pending = f.model.state.pendingReinforcements;
    REQUIRE(pending.size() > 3);
    pending.resize(3);
    for (auto& u : pending) {
        u.side = 1;
        u.arrivalTurn = 3;
    }
    pending[0].men = 2;
    pending[0].origMen = 911;
    pending[1].side = 0;
    pending[1].arrivalTurn = 10;
    pending[2].arrivalTurn = 1;
    f.report.enter(f.ctx);
    REQUIRE(f.report.rows().size() == 1);
    f.click(486, 150);
    f.finish();
    CHECK(f.offset == 0);
    IndexedFramebuffer fb, rest;
    f.report.render(f.ctx, rest);
    f.click(538, 150);
    f.click(539, 151);
    CHECK(f.presses == 2);
    f.report.update(f.ctx, 0.061);
    f.report.render(f.ctx, fb);
    CHECK_FALSE(sameRect(fb, rest, {538, 150, 36, 23}));
    CHECK(f.offset == 0);
    f.report.update(f.ctx, 0.061);
    CHECK(f.offset == 1);
    CHECK(f.presses == 3);
    CHECK(f.report.rows().empty());
    f.finish();
    CHECK(f.offset == 2);
    REQUIRE(f.report.rows().size() == 1);
    CHECK(f.report.rows().front().men == 911);
    // Even the tall CHAT5 overview must leave Done visible and clickable.
    f.click(539, 151);
    f.click(590, 439);
    CHECK(f.closes == 0);
    f.finish();
    CHECK(f.offset == 2);
    CHECK(f.closes == 1);
    CHECK(f.presses == 5);
}
