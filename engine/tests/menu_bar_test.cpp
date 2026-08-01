// Tests for the battle menu bar widget (ui/menu_bar.h, Stage 6 Task 14):
// the pinned menu-102 tree (verbatim labels/accels/commands from re/notes/
// menu.md), open/close-per-click tracking, wired-item dispatch, and greyed
// items consuming their click inert. The content-shift toggle (first map row
// y) is exercised end-to-end in battle_screen_test.cpp, which owns a Camera.
#include <catch2/catch_test_macros.hpp>

#include <memory>

#include "assets/indexed_image.h"
#include "platform/framebuffer.h"
#include "ui/font_atlas.h"
#include "ui/menu_bar.h"
#include "ui/win95_style.h"

using namespace cwg2;

namespace {

// A solid-ink font sheet (every pixel index 1) -> every glyph carves to the
// full cell width, giving deterministic, nonzero text metrics without a real
// FONTS.LBM (battle_screen_test.cpp's own synthetic-font precedent).
FontAtlas makeFont() {
    IndexedImage sheet;
    sheet.width = 640;
    sheet.height = 32;
    sheet.pixels.assign(size_t(sheet.width) * sheet.height, 1);
    for (auto& c : sheet.palette) c = Color{200, 200, 200};
    return FontAtlas::carve(sheet, kMenuFontSpec);
}

// Center of one dropdown row.
UiEvent clickEntry(const MenuBar& bar, int col, int entry, bool right = false) {
    const Rect r = bar.entryRect(col, entry);
    return UiEvent::mouseDown(r.x + r.w / 2, r.y + r.h / 2, right);
}

UiEvent clickHeader(const MenuBar& bar, int col) {
    const Rect r = bar.headerRect(col);
    return UiEvent::mouseDown(r.x + r.w / 2, r.y + r.h / 2);
}

}  // namespace

TEST_CASE("menu 102 tree is the pinned six-column bar, verbatim") {
    const std::vector<MenuColumn> m = buildBattleMenu102();
    REQUIRE(m.size() == 6);
    CHECK(m[0].title == "File");
    CHECK(m[1].title == "Game Controls");
    CHECK(m[2].title == "Display");
    CHECK(m[3].title == "Officer's Reports");
    CHECK(m[4].title == "Reports");
    CHECK(m[5].title == "Help");

    // File > New / Exit -- verbatim label + accelerator + command id (menu.md).
    const MenuEntry& newItem = m[0].entries[0];
    CHECK(newItem.label == "New");
    CHECK(newItem.accel == "Ctrl-N");
    CHECK(newItem.command == menu_cmd::kNew);
    CHECK(m[0].entries[1].kind == MenuEntry::kSeparator);
    const MenuEntry& exit = m[0].entries.back();
    CHECK(exit.label == "Exit");
    CHECK(exit.accel == "Ctrl-X");
    CHECK(exit.command == menu_cmd::kExit);

    // File > Save Game / Save As / Load Saved Game (Stage 9 T4) -- pinned
    // label<->command PAIRS, not just "the command exists somewhere": a
    // transposed hex literal (kSaveGame's id accidentally landing on the
    // Load row, say) would pass a self-referential lookup that just greps
    // for menu_cmd::kSaveGame wherever it happens to sit, but fails HERE.
    const MenuEntry& saveGame = m[0].entries[2];
    CHECK(saveGame.label == "Save Game");
    CHECK(saveGame.accel == "Ctrl-S");
    CHECK(saveGame.command == menu_cmd::kSaveGame);
    const MenuEntry& saveAs = m[0].entries[3];
    CHECK(saveAs.label == "Save As");
    CHECK(saveAs.accel == "Ctrl-A");
    CHECK(saveAs.command == menu_cmd::kSaveAs);
    const MenuEntry& loadGame = m[0].entries[4];
    CHECK(loadGame.label == "Load Saved Game");
    CHECK(loadGame.accel == "Ctrl-L");
    CHECK(loadGame.command == menu_cmd::kLoadGame);

    // Game Controls > End Turn; Display's checkable "Show Victory Point
    // Locations"; Officer's Reports > Casualty/Objectives.
    CHECK(m[1].entries[0].label == "End Turn");
    CHECK(m[1].entries[0].command == menu_cmd::kEndTurn);
    bool foundVp = false;
    for (const MenuEntry& e : m[2].entries)
        if (e.command == menu_cmd::kShowVpLocations) {
            foundVp = true;
            CHECK(e.label == "Show Victory Point Locations");
            CHECK(e.checkable);
        }
    CHECK(foundVp);
    CHECK(m[3].entries[0].label == "Command Tent");
    CHECK(m[3].entries[1].label == "Casualty Report");
}

TEST_CASE("a hidden bar ignores every event") {
    MenuBar bar;
    FontAtlas font = makeFont();
    bar.layout(font);
    // Not visible: no header hit, no consumption.
    CHECK_FALSE(bar.handleEvent(clickHeader(bar, 0)));
    CHECK_FALSE(bar.menuOpen());
}

TEST_CASE("clicking a header opens its menu; clicking it again closes it") {
    MenuBar bar;
    FontAtlas font = makeFont();
    bar.layout(font);
    bar.setVisible(true);

    CHECK(bar.handleEvent(clickHeader(bar, 1)));  // Game Controls
    CHECK(bar.menuOpen());
    CHECK(bar.openColumn() == 1);

    CHECK(bar.handleEvent(clickHeader(bar, 1)));  // same header -> close
    CHECK_FALSE(bar.menuOpen());
}

TEST_CASE("clicking another header switches the open menu") {
    MenuBar bar;
    FontAtlas font = makeFont();
    bar.layout(font);
    bar.setVisible(true);
    bar.handleEvent(clickHeader(bar, 0));
    REQUIRE(bar.openColumn() == 0);
    bar.handleEvent(clickHeader(bar, 3));
    CHECK(bar.openColumn() == 3);
}

TEST_CASE("a wired item dispatches its command and closes the menu") {
    MenuBar bar;
    FontAtlas font = makeFont();
    bar.layout(font);
    bar.setVisible(true);
    bar.setEnabled(menu_cmd::kEndTurn, true);

    bar.handleEvent(clickHeader(bar, 1));       // open Game Controls
    REQUIRE(bar.openColumn() == 1);
    const bool consumed = bar.handleEvent(clickEntry(bar, 1, 0));  // End Turn (row 0)
    CHECK(consumed);
    const std::optional<int> cmd = bar.consumeCommand();
    REQUIRE(cmd.has_value());
    CHECK(*cmd == menu_cmd::kEndTurn);
    CHECK_FALSE(bar.menuOpen());  // wired dispatch closes the menu
    // consumeCommand clears on read.
    CHECK_FALSE(bar.consumeCommand().has_value());
}

TEST_CASE("a greyed item consumes the click but dispatches nothing and stays open") {
    MenuBar bar;
    FontAtlas font = makeFont();
    bar.layout(font);
    bar.setVisible(true);
    // Leave End Turn greyed (default).
    bar.handleEvent(clickHeader(bar, 1));
    REQUIRE(bar.openColumn() == 1);
    const bool consumed = bar.handleEvent(clickEntry(bar, 1, 0));  // End Turn, greyed
    CHECK(consumed);                       // consumed...
    CHECK_FALSE(bar.consumeCommand());     // ...but inert
    CHECK(bar.menuOpen());                 // and the menu stays open
}

TEST_CASE("clicking a separator is inert and keeps the menu open") {
    MenuBar bar;
    FontAtlas font = makeFont();
    bar.layout(font);
    bar.setVisible(true);
    bar.handleEvent(clickHeader(bar, 0));  // File: entry 1 is a separator
    REQUIRE(bar.openColumn() == 0);
    const bool consumed = bar.handleEvent(clickEntry(bar, 0, 1));
    CHECK(consumed);
    CHECK_FALSE(bar.consumeCommand());
    CHECK(bar.menuOpen());
}

TEST_CASE("a click away from the open menu closes it and is consumed") {
    MenuBar bar;
    FontAtlas font = makeFont();
    bar.layout(font);
    bar.setVisible(true);
    bar.handleEvent(clickHeader(bar, 0));
    REQUIRE(bar.menuOpen());
    // A point well below the dropdown, on the map area.
    const bool consumed = bar.handleEvent(UiEvent::mouseDown(500, 400));
    CHECK(consumed);            // first click closes the menu (Win32 semantics)
    CHECK_FALSE(bar.menuOpen());
}

TEST_CASE("a miss on the bar with nothing open falls through to the map") {
    MenuBar bar;
    FontAtlas font = makeFont();
    bar.layout(font);
    bar.setVisible(true);  // visible, but no dropdown open
    CHECK_FALSE(bar.handleEvent(UiEvent::mouseDown(500, 400)));
}

TEST_CASE("setChecked mirrors a checkable item's tick") {
    MenuBar bar;
    CHECK_FALSE(bar.checked(menu_cmd::kShowVpLocations));
    bar.setChecked(menu_cmd::kShowVpLocations, true);
    CHECK(bar.checked(menu_cmd::kShowVpLocations));
    bar.setChecked(menu_cmd::kShowVpLocations, false);
    CHECK_FALSE(bar.checked(menu_cmd::kShowVpLocations));
}

TEST_CASE("render draws the strip and an open dropdown without escaping bounds") {
    MenuBar bar;
    FontAtlas font = makeFont();
    bar.layout(font);
    bar.setVisible(true);
    bar.setEnabled(menu_cmd::kEndTurn, true);
    bar.handleEvent(clickHeader(bar, 1));  // open a dropdown

    std::array<Color, 256> pal{};
    for (int i = 0; i < 256; ++i) pal[size_t(i)] = Color{uint8_t(i), uint8_t(i), uint8_t(i)};
    bar.resolve(pal);  // white face -> index 255 on this ramp
    Win95Style style;  // passed but ignored (MenuBar draws its own chrome)
    style.resolve(pal);

    IndexedFramebuffer fb;
    fb.clear(0);
    REQUIRE_NOTHROW(bar.render(fb, style, font));

    // The strip (raised panel) drew SOMETHING in the top band.
    int barPixels = 0;
    for (int y = 0; y < MenuBar::kHeight; ++y)
        for (int x = 0; x < IndexedFramebuffer::kWidth; ++x)
            if (fb.pixel(x, y) != 0) ++barPixels;
    CHECK(barPixels > 0);
}
