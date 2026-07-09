#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "shell/screens/list_skins.h"
#include "ui/font_atlas.h"
#include "ui/listbox.h"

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
    // Recessed parchment area (Task 22 FIX): {x+kContentLeft, y+kContentTop,
    // w-kContentLeft-kContentRightInset, h-kContentTop-kContentBot} — below the
    // baked header/inner-frame top, left of the scroll channel.
    CHECK(in.x == 22);
    CHECK(in.y == 129);
    CHECK(in.w == 229 - 12 - 27);
    CHECK(in.h == 152 - 28 - 15);
    // 8 rows fit (109 / 13).
    Rect g = skin.gutterRect(kWell);
    CHECK(g.x == in.x + in.w);           // gutter right of the content
    CHECK(g.x + g.w == kWell.x + kWell.w);
    CHECK(g.y == kWell.y);               // full well height (x-only trigger)
    CHECK(g.h == kWell.h);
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
    // Below the last visible row (8 rows from the content top) but inside the well.
    const int deadY = kWell.y + 28 + 8 * 13 + 1;
    REQUIRE(deadY < kWell.y + kWell.h);
    lb.handleEvent(UiEvent::mouseDown(kWell.x + 30, deadY));
    CHECK(lb.selected() == -1);
}

TEST_CASE("skinned ListBox: gutter click jumps the view proportionally") {
    auto skin = makeSkin();
    auto lb = makeList(skin, 30);        // 30 items, 8 visible => overflows
    const Rect in = skin.contentRect(kWell);
    const int gx = kWell.x + kWell.w - WellListSkin::kGutter / 2;
    const int maxTop = 30 - 8;
    lb.handleEvent(UiEvent::mouseDown(gx, in.y + in.h));   // bottom → last page
    CHECK(lb.topIndex() == maxTop);
    lb.handleEvent(UiEvent::mouseDown(gx, in.y));          // top → row 0
    CHECK(lb.topIndex() == 0);
    CHECK(lb.selected() == -1);          // a gutter click only scrolls
}

TEST_CASE("skinned ListBox: wheel scrolls, thumbRect empty only when the list fits") {
    auto skin = makeSkin();
    auto lb = makeList(skin, 30);
    lb.handleEvent(UiEvent::mouseWheel(kWell.x + 30, kWell.y + 30, -1));
    CHECK(lb.topIndex() == ListBox::kWheelRows);
    // A list that fits yields no thumb; an overflowing one yields a real rect.
    CHECK(skin.thumbRect(kWell, /*items=*/5, /*top=*/0, /*visible=*/9).w == 0);
    Rect t = skin.thumbRect(kWell, /*items=*/30, /*top=*/0, /*visible=*/9);
    CHECK(t.w == WellListSkin::kThumbW);
    CHECK(t.h >= WellListSkin::kThumbMinH);
}

// Regression pin (Task 22 FIX: scrollbar-thumb): the parchment thumb must sit in
// the baked STARTJ channel, NOT on the well's right frame border, and must travel
// only between the baked arrow boxes. These are concrete geometry asserts so the
// thumb can't silently drift back onto the frame or over an arrow box.
TEST_CASE("ParchmentListSkin thumb sits in the baked channel, clear of the arrow boxes") {
    auto skin = makeSkin();
    // Channel x: the thumb's right edge is kChannelRightInset (13) px in from the
    // well's right edge, kThumbW (10) wide, so thumbX == right - 23 (== x216 for
    // the historical well). This is the assert that catches a drift back to the
    // frame border, where the pre-fix thumb (x223, on the border) landed.
    const Rect top = skin.thumbRect(kWell, /*items=*/30, /*top=*/0, /*visible=*/9);
    CHECK(top.x == kWell.x + kWell.w - 23);
    CHECK(top.x + top.w == kWell.x + kWell.w -
                               ParchmentListSkin::kChannelRightInset);
    // At topIndex 0 the thumb sits at the track top, below the up-arrow box.
    CHECK(top.y == kWell.y + ParchmentListSkin::kTrackTopInset);

    // At the max topIndex the thumb bottoms out exactly at the track bottom —
    // b.y + (b.h - kTrackBotInset) == y227, one px above the down-arrow box (y228),
    // never over it.
    const int maxTop = 30 - 9;
    const Rect bot = skin.thumbRect(kWell, /*items=*/30, maxTop, /*visible=*/9);
    CHECK(bot.y + bot.h == kWell.y + kWell.h - ParchmentListSkin::kTrackBotInset);
    CHECK(bot.y + bot.h == 227);
}
