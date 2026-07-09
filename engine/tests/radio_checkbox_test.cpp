#include <catch2/catch_test_macros.hpp>

#include "ui/checkbox.h"
#include "ui/radiogroup.h"

using namespace cwg2;

TEST_CASE("radio group enforces single selection") {
    RadioGroup rg;
    rg.addOption({0, 0, 80, 14}, "Confederate");
    rg.addOption({0, 20, 80, 14}, "Union");
    rg.setSelected(0);
    rg.handleEvent(UiEvent::mouseDown(5, 25));
    REQUIRE(rg.selectedIndex() == 1);
}

TEST_CASE("radio onChange fires on change only; label area is hittable") {
    RadioGroup rg;
    rg.addOption({0, 0, 80, 14}, "Confederate");
    rg.addOption({0, 20, 80, 14}, "Union");
    rg.setSelected(0);
    int changes = 0, last = -1;
    rg.onChange = [&](int i) { ++changes; last = i; };
    rg.handleEvent(UiEvent::mouseDown(5, 5));    // re-click current: no change
    REQUIRE(changes == 0);
    rg.handleEvent(UiEvent::mouseDown(60, 25));   // x=60 is over the label, not glyph
    REQUIRE(rg.selectedIndex() == 1);
    REQUIRE(changes == 1);
    REQUIRE(last == 1);
}

TEST_CASE("checkbox toggles on click and space") {
    Checkbox cb({0, 0, 90, 14}, "Music");
    REQUIRE(!cb.checked());
    cb.handleEvent(UiEvent::mouseDown(5, 5));
    cb.handleEvent(UiEvent::mouseUp(5, 5));
    REQUIRE(cb.checked());
    cb.focused = true;
    cb.handleEvent(UiEvent::key(UiKey::Space));
    REQUIRE(!cb.checked());
}

TEST_CASE("a held Space does not flicker the checkbox (auto-repeat ignored)") {
    Checkbox cb({0, 0, 90, 14}, "Music");
    REQUIRE(!cb.checked());
    // Genuine press toggles once; the auto-repeats that follow do not.
    cb.handleEvent(UiEvent::key(UiKey::Space, /*shift=*/false, /*isRepeat=*/false));
    CHECK(cb.checked());
    cb.handleEvent(UiEvent::key(UiKey::Space, /*shift=*/false, /*isRepeat=*/true));
    cb.handleEvent(UiEvent::key(UiKey::Space, /*shift=*/false, /*isRepeat=*/true));
    CHECK(cb.checked());  // still checked — the held key held its state
}

TEST_CASE("checkbox onChange fires; label area is hittable") {
    Checkbox cb({0, 0, 90, 14}, "Music");
    int changes = 0;
    bool state = false;
    cb.onChange = [&](bool v) { ++changes; state = v; };
    cb.handleEvent(UiEvent::mouseDown(80, 7));    // over the label, not the glyph
    cb.handleEvent(UiEvent::mouseUp(80, 7));
    REQUIRE(cb.checked());
    REQUIRE(changes == 1);
    REQUIRE(state);
}
