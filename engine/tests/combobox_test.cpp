#include <catch2/catch_test_macros.hpp>

#include "ui/combobox.h"

using namespace cwg2;

TEST_CASE("open on click, select closes and fires") {
    ComboBox cb({10, 10, 120, 18}, /*dropRows=*/4);
    cb.setItems({"one", "two", "three"});
    int sel = -1;
    cb.onSelect = [&](int i) { sel = i; };
    REQUIRE(!cb.open());
    cb.handleEvent(UiEvent::mouseDown(120, 15));   // arrow zone (right 16px)
    REQUIRE(cb.open());
    cb.handleEvent(UiEvent::mouseDown(20, 28 + 1 * ComboBox::kRowHeight + 2));
    REQUIRE(!cb.open());
    REQUIRE(cb.selected() == 1);
    REQUIRE(sel == 1);
}

TEST_CASE("Escape closes without changing selection") {
    ComboBox cb({10, 10, 120, 18}, 4);
    cb.setItems({"one", "two"});
    cb.setSelected(0);
    cb.handleEvent(UiEvent::mouseDown(120, 15));
    cb.handleEvent(UiEvent::key(UiKey::Escape));
    REQUIRE(!cb.open());
    REQUIRE(cb.selected() == 0);
}

TEST_CASE("click outside box and dropdown closes without selecting") {
    ComboBox cb({10, 10, 120, 18}, 4);
    cb.setItems({"one", "two", "three"});
    cb.setSelected(2);
    cb.handleEvent(UiEvent::mouseDown(120, 15));
    REQUIRE(cb.open());
    cb.handleEvent(UiEvent::mouseDown(300, 300));   // far outside everything
    REQUIRE(!cb.open());
    REQUIRE(cb.selected() == 2);
}

TEST_CASE("Up/Down while closed change selection directly") {
    ComboBox cb({10, 10, 120, 18}, 4);
    cb.setItems({"one", "two", "three"});
    cb.setSelected(0);
    int sel = -1;
    cb.onSelect = [&](int i) { sel = i; };
    cb.handleEvent(UiEvent::key(UiKey::Down));
    REQUIRE(!cb.open());
    REQUIRE(cb.selected() == 1);
    REQUIRE(sel == 1);
    cb.handleEvent(UiEvent::key(UiKey::Up));
    REQUIRE(cb.selected() == 0);
}
