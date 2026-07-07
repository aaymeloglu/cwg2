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

TEST_CASE("clicking the embedded scrollbar scrolls without changing selection") {
    auto lb = make(20, 8);            // 20 items in 8 rows => scrollbar shown
    lb.setSelected(0);
    int sel = -1;
    lb.onSelect = [&](int i) { sel = i; };
    // Down-arrow of the embedded bar lives in the well's bottom-right corner.
    lb.handleEvent(UiEvent::mouseDown(200, 108));
    lb.handleEvent(UiEvent::mouseUp(200, 108));
    REQUIRE(lb.topIndex() == 1);
    REQUIRE(lb.selected() == 0);      // selection untouched
    REQUIRE(sel == -1);               // onSelect not fired by a scroll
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
