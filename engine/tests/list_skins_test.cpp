#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "shell/screens/list_skins.h"
#include "ui/font_atlas.h"
#include "ui/listbox.h"
#include "shell/ui_widget_list.h"

using namespace cwg2;

namespace {
// An empty font suffices for geometry/hit-test tests: none of contentRect,
// gutterRect, thumbRect, or MouseDown/Wheel routing touch glyphs.
FontAtlas emptyFont;
ParchmentListSkin makeSkin() {
    return ParchmentListSkin(&emptyFont, /*rowInk=*/34, /*selInk=*/224,
                             /*selBar=*/0, /*tf=*/1, /*tl=*/2, /*td=*/3);
}

// The battle-select historical well, the geometry the skin must reproduce.
constexpr Rect kWell{10, 101, 229, 152};

ListBox makeList(const ListSkin& skin, int items) {
    ListBox lb(kWell);
    lb.setSkin(&skin);
    std::vector<std::string> v;
    for (int i = 0; i < items; ++i) v.push_back("row " + std::to_string(i));
    lb.setItems(v);
    return lb;
}
}  // namespace

TEST_CASE("ParchmentListSkin reproduces the recessed parchment well geometry") {
    auto skin = makeSkin();
    Rect in = skin.contentRect(kWell);
    CHECK(in.x == 21);
    CHECK(in.y == 129);
    CHECK(in.w == 184);
    CHECK(in.h == 110);
    Rect g = skin.gutterRect(kWell);
    CHECK(g.x == 216);
    CHECK(g.w == 11);
    CHECK(g.y == in.y);
    CHECK(g.h == in.h);
}

TEST_CASE("skinned ListBox: a click selects the row under it") {
    auto skin = makeSkin();
    auto lb = makeList(skin, 20);
    // First visible row centre (recessed content top + a few px).
    lb.handleEvent(UiEvent::mouseDown(kWell.x + 30, kWell.y + 28 + 3));
    CHECK(lb.selected() == 0);
    // Second row.
    lb.handleEvent(UiEvent::mouseDown(kWell.x + 30, kWell.y + 28 + 13 + 2));
    CHECK(lb.selected() == 1);
}

TEST_CASE("skinned ListBox: frame and dead-zone clicks select nothing") {
    auto skin = makeSkin();
    auto lb = makeList(skin, 20);
    // Left gold frame (x inside frame, left of the recessed content) at a row y.
    lb.handleEvent(UiEvent::mouseDown(kWell.x + 4, kWell.y + 30));
    CHECK(lb.selected() == -1);
    // Below the last visible row (10 rows from the content top) but inside the well.
    const int deadY = kWell.y + 28 + 10 * 11 + 1;
    REQUIRE(deadY < kWell.y + kWell.h);
    lb.handleEvent(UiEvent::mouseDown(kWell.x + 30, deadY));
    CHECK(lb.selected() == -1);
}

TEST_CASE("Captured scrollbar pages, tracks its thumb outside and leaves selection alone") {
    auto skin = makeSkin();
    auto list = makeList(skin, 30);
    UiWidgetList widgets;
    widgets.addList(list, skin, 10);
    widgets.handleEvent(UiEvent::mouseDown(220, 207));
    widgets.update(0.01);
    CHECK(list.topIndex() == 9);  // page = ten rows minus one
    widgets.handleEvent(UiEvent::mouseMove(220, 238));  // no change from page to arrow
    widgets.update(0.04);
    CHECK(list.topIndex() == 9);
    widgets.handleEvent(UiEvent::mouseUp(220, 238));
    const Rect thumb = skin.thumbRect(kWell, 30, 9, 10);
    CHECK(thumb.y == 174);
    widgets.handleEvent(UiEvent::mouseDown(220, thumb.y + 5));
    widgets.update(0.04);
    widgets.handleEvent(UiEvent::mouseMove(400, 400));
    widgets.update(0.04);
    CHECK(list.topIndex() == 20);
    widgets.handleEvent(UiEvent::mouseUp(400, 400));
    CHECK(list.selected() == -1);
    CHECK(skin.thumbRect(kWell, 30, 20, 10).y == 217);
}

TEST_CASE("Captured rows post on change and release and scroll on the 31 ms timer") {
    auto skin = makeSkin();
    auto list = makeList(skin, 30);
    UiWidgetList widgets;
    widgets.addList(list, skin, 10);
    CHECK(widgets.handleEvent(UiEvent::mouseDown(205, 129)) == 10);
    CHECK(list.selected() == 0);
    CHECK(widgets.handleEvent(UiEvent::mouseMove(205, 129)) == UiWidgetList::kNone);
    CHECK(widgets.handleEvent(UiEvent::mouseMove(440, 242)) == 10);
    CHECK(list.selected() == 10);
    CHECK(list.topIndex() == 1);
    widgets.update(0.031);
    CHECK(list.topIndex() == 1);
    widgets.update(0.001);
    CHECK(list.topIndex() == 2);
    CHECK(widgets.handleEvent(UiEvent::mouseUp(440, 242)) == 10);
    CHECK_FALSE(widgets.captured());
    widgets.handleEvent(UiEvent::mouseDown(218, 238));
    CHECK(widgets.pressedArrow(list) == 1);
    widgets.update(0.02);  // 00448960 just used the linked bar's timer
    CHECK(list.topIndex() == 2);
    widgets.update(0.012);
    CHECK(list.topIndex() == 3);
    widgets.handleEvent(UiEvent::mouseMove(0, 0));
    CHECK(widgets.pressedArrow(list) == 0);
}

TEST_CASE("skinned ListBox wheel scrolling and thumb visibility") {
    auto skin = makeSkin();
    auto list = makeList(skin, 30);
    list.handleEvent(UiEvent::mouseWheel(kWell.x + 30, kWell.y + 30, -1));
    CHECK(list.topIndex() == ListBox::kWheelRows);
    CHECK(skin.thumbRect(kWell, 10, 0, 10).w == 0);
    const Rect top = skin.thumbRect(kWell, 30, 0, 10);
    CHECK(top.x == 216);
    CHECK(top.y == 140);
    CHECK(top.w == 11);
    CHECK(top.h == 11);
}
