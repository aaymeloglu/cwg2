#include <catch2/catch_test_macros.hpp>

#include <memory>

#include "ui/button.h"
#include "ui/combobox.h"
#include "ui/widget.h"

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

TEST_CASE("an open combo in a group closes on an outside sibling click without firing it") {
    // The original Task 13 bug: an open dropdown left stuck open beside a
    // just-executed sibling. The WidgetGroup modal hook (Task 15) fixes it —
    // pinned here with the two real widgets, not stubs.
    WidgetGroup g;
    auto* combo = g.add(std::make_unique<ComboBox>(Rect{10, 10, 120, 18}, 4));
    combo->setItems({"one", "two", "three"});
    bool fired = false;
    g.add(std::make_unique<Button>(Rect{300, 300, 60, 20}, "Go",
                                   [&]() { fired = true; }));

    g.handleEvent(UiEvent::mouseDown(120, 15));  // open via the arrow zone
    REQUIRE(combo->open());

    // Click the button (well outside the combo's expanded bounds). Modal routing
    // delivers this to the combo, which closes and swallows it — the button gets
    // neither the down nor a completed press, so it does not fire.
    g.handleEvent(UiEvent::mouseDown(320, 310));
    g.handleEvent(UiEvent::mouseUp(320, 310));
    REQUIRE(!combo->open());
    REQUIRE(!fired);

    // The next click now reaches the button and fires it.
    g.handleEvent(UiEvent::mouseDown(320, 310));
    g.handleEvent(UiEvent::mouseUp(320, 310));
    REQUIRE(fired);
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
