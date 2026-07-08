#include <catch2/catch_test_macros.hpp>

#include "ui/listbox.h"

using namespace cwg2;

static ListBox make(int items, int visibleRows) {
    ListBox lb({10, 10, 200, visibleRows * ListBox::kRowHeight + 4});
    std::vector<std::string> v;
    for (int i = 0; i < items; ++i) v.push_back("item " + std::to_string(i));
    lb.setItems(v);
    return lb;
}

TEST_CASE("selection follows click; onSelect fires with index") {
    auto lb = make(20, 8);
    int sel = -1;
    lb.onSelect = [&](int i) { sel = i; };
    lb.handleEvent(UiEvent::mouseDown(20, 12 + 2 * ListBox::kRowHeight));
    REQUIRE(lb.selected() == 2);
    REQUIRE(sel == 2);
}

TEST_CASE("arrows move selection and scroll it into view") {
    auto lb = make(20, 8);
    lb.setSelected(7);
    lb.handleEvent(UiEvent::key(UiKey::Down));
    REQUIRE(lb.selected() == 8);
    REQUIRE(lb.topIndex() == 1);              // scrolled to keep 8 visible
    lb.handleEvent(UiEvent::key(UiKey::End));
    REQUIRE(lb.selected() == 19);
    lb.handleEvent(UiEvent::key(UiKey::Home));
    REQUIRE(lb.selected() == 0);
    REQUIRE(lb.topIndex() == 0);
}

TEST_CASE("PageDown/PageUp move by a page; Enter activates selection") {
    auto lb = make(20, 8);
    lb.setSelected(0);
    int act = -1;
    lb.onActivate = [&](int i) { act = i; };
    lb.handleEvent(UiEvent::key(UiKey::PageDown));
    REQUIRE(lb.selected() == 8);              // + one page (visibleRows)
    lb.handleEvent(UiEvent::key(UiKey::PageUp));
    REQUIRE(lb.selected() == 0);
    lb.setSelected(3);
    lb.handleEvent(UiEvent::key(UiKey::Enter));
    REQUIRE(act == 3);
}

TEST_CASE("a held Enter's auto-repeat does not re-activate the selection") {
    auto lb = make(20, 8);
    lb.setSelected(3);
    int calls = 0;
    lb.onActivate = [&](int) { ++calls; };
    lb.handleEvent(UiEvent::key(UiKey::Enter, /*shift=*/false, /*isRepeat=*/false));
    lb.handleEvent(UiEvent::key(UiKey::Enter, /*shift=*/false, /*isRepeat=*/true));
    lb.handleEvent(UiEvent::key(UiKey::Enter, /*shift=*/false, /*isRepeat=*/true));
    CHECK(calls == 1);  // genuine press only; repeats are consumed but inert
}

TEST_CASE("double-click fires onActivate") {
    auto lb = make(5, 8);
    int act = -1;
    lb.onActivate = [&](int i) { act = i; };
    lb.handleEvent(UiEvent::mouseDown(20, 12));
    lb.handleEvent(UiEvent::mouseUp(20, 12));
    UiEvent dbl = UiEvent::mouseDown(20, 12);
    dbl.isDouble = true;
    lb.handleEvent(dbl);
    REQUIRE(act == 0);
}

TEST_CASE("Down from no selection lands on 0") {
    auto lb = make(20, 8);
    REQUIRE(lb.selected() == -1);
    lb.handleEvent(UiEvent::key(UiKey::Down));
    REQUIRE(lb.selected() == 0);      // not 1
}

TEST_CASE("clicking the embedded scrollbar scrolls without changing selection") {
    auto lb = make(20, 8);            // 20 items in 8 rows => scrollbar shown
    lb.setSelected(0);
    int sel = -1;
    lb.onSelect = [&](int i) { sel = i; };
    // Coords derived from the well geometry make() uses (x=10, w=200) and the
    // gutter width, rather than hardcoded pixels: gutter center, a few px above
    // the bottom edge => the bar's far (down) arrow.
    const int bh = 8 * ListBox::kRowHeight + 4;
    int gx = 10 + 200 - ListBox::kScrollW / 2;
    int gy = 10 + bh - 3;
    lb.handleEvent(UiEvent::mouseDown(gx, gy));
    lb.handleEvent(UiEvent::mouseUp(gx, gy));
    REQUIRE(lb.topIndex() == 1);
    REQUIRE(lb.selected() == 0);      // selection untouched
    REQUIRE(sel == -1);               // onSelect not fired by a scroll
}

TEST_CASE("dragging the embedded scrollbar thumb scrolls via the move path") {
    auto lb = make(20, 8);
    lb.setSelected(0);
    int sel = -1;
    lb.onSelect = [&](int i) { sel = i; };
    int gx = 10 + 200 - ListBox::kScrollW / 2;   // gutter center
    lb.handleEvent(UiEvent::mouseDown(gx, 40));   // grab the thumb (in the track)
    REQUIRE(lb.topIndex() == 0);                  // grabbing alone doesn't scroll
    lb.handleEvent(UiEvent::mouseMove(gx, 90));   // drag down: exercises scrollDragging_
    REQUIRE(lb.topIndex() > 0);
    lb.handleEvent(UiEvent::mouseUp(gx, 90));
    REQUIRE(lb.selected() == 0);                  // selection untouched by a drag
    REQUIRE(sel == -1);
}

TEST_CASE("mouse wheel scrolls the view without moving the selection") {
    auto lb = make(20, 8);              // 20 items, 8 rows => overflows
    lb.setSelected(0);
    int sel = -1;
    lb.onSelect = [&](int i) { sel = i; };
    // Wheel down (negative) scrolls toward the bottom by kWheelRows per notch.
    lb.handleEvent(UiEvent::mouseWheel(20, 20, -1));
    REQUIRE(lb.topIndex() == ListBox::kWheelRows);
    REQUIRE(lb.selected() == 0);        // selection untouched
    REQUIRE(sel == -1);                 // onSelect not fired by a scroll
    // Wheel up (positive) scrolls back toward the top.
    lb.handleEvent(UiEvent::mouseWheel(20, 20, 1));
    REQUIRE(lb.topIndex() == 0);
}

TEST_CASE("mouse wheel clamps at both ends and is a no-op when the list fits") {
    auto overflow = make(20, 8);
    overflow.handleEvent(UiEvent::mouseWheel(20, 20, 1));   // already at top
    REQUIRE(overflow.topIndex() == 0);                      // clamps, no wrap
    // Far past the bottom, then clamp at maxTop = 20 - 8 = 12.
    for (int i = 0; i < 10; ++i) overflow.handleEvent(UiEvent::mouseWheel(20, 20, -1));
    REQUIRE(overflow.topIndex() == 12);

    auto fits = make(3, 8);             // 3 items in 8 rows => no scroll
    REQUIRE_FALSE(fits.handleEvent(UiEvent::mouseWheel(20, 20, -1)));
    REQUIRE(fits.topIndex() == 0);
}

TEST_CASE("setItems resets selection and top") {
    auto lb = make(20, 8);
    lb.setSelected(15);
    lb.setItems({"a", "b"});
    REQUIRE(lb.selected() == -1);
    REQUIRE(lb.topIndex() == 0);
}

TEST_CASE("empty list: keys and clicks are safe no-ops") {
    ListBox lb({0, 0, 100, 100});
    lb.handleEvent(UiEvent::key(UiKey::Down));
    lb.handleEvent(UiEvent::mouseDown(5, 5));
    REQUIRE(lb.selected() == -1);
}
