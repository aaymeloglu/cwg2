// WoodStyle (ui/wood_style.h, Stage 5 Task 13 fidelity fix): the battle
// turn-open modal's real wood-panel/gold-button look, per
// re/oracle/12-battle-open-turn-modal.png. Pattern follows win95_style_test.cpp
// (a synthetic palette with one distinct entry per resolved target, so a
// pixel assertion also proves resolve() picked the right index).
#include <catch2/catch_test_macros.hpp>

#include "render/palette.h"
#include "ui/wood_style.h"

using namespace cwg2;

namespace {
// One synthetic palette entry per WoodStyle::resolve() target (wood_style.h's
// own citation lists the oracle RGBs); indices are arbitrary but distinct so
// a pixel readback identifies exactly which target resolved there.
std::array<Color, 256> woodPalette() {
    std::array<Color, 256> p{};
    p[10] = {123, 51, 15};   // frame_ (outer wood-trim border)
    p[11] = {87, 15, 0};     // fill_ (dark-wood interior)
    p[12] = {255, 231, 103}; // highlight_ (button bevel highlight)
    p[13] = {187, 143, 79};  // face_ (button gold-tan fill)
    p[14] = {95, 43, 7};     // shadow_ (button inset keyline)
    p[15] = {11, 7, 0};      // dark_ (button outer dark edge)
    p[16] = {39, 23, 0};     // text_ (button label ink)
    p[17] = {239, 207, 87};  // bodyText_ (modal message-body ink)
    return p;
}
}  // namespace

TEST_CASE("resolve maps every oracle-sampled target to its nearest palette entry") {
    WoodStyle s;
    s.resolve(woodPalette());
    IndexedFramebuffer fb;
    fb.clear(0);
    s.drawPanel(fb, {10, 10, 40, 30});
    REQUIRE(fb.pixel(10, 10) == 10);   // frame_ at the outer edge
    REQUIRE(fb.pixel(30, 25) == 11);   // fill_ inside the border inset
}

TEST_CASE("drawPanel frames a uniform wood-trim border on all four sides, not a bevel") {
    // The oracle shows the SAME border tone top/left/bottom/right (unlike
    // Win95's light-top/dark-bottom asymmetry) -- wood_style.cpp's own
    // citation on drawPanel.
    WoodStyle s;
    s.resolve(woodPalette());
    IndexedFramebuffer fb;
    fb.clear(0);
    Rect r{10, 10, 40, 30};
    s.drawPanel(fb, r);
    REQUIRE(fb.pixel(r.x, r.y) == 10);                          // top-left
    REQUIRE(fb.pixel(r.x + r.w - 1, r.y) == 10);                // top-right
    REQUIRE(fb.pixel(r.x, r.y + r.h - 1) == 10);                // bottom-left
    REQUIRE(fb.pixel(r.x + r.w - 1, r.y + r.h - 1) == 10);      // bottom-right
    REQUIRE(fb.pixel(r.x + r.w / 2, r.y + r.h / 2) == 11);      // interior
}

TEST_CASE("drawButtonFace is a raised gold bevel: highlight top-left, dark bottom-right") {
    WoodStyle s;
    s.resolve(woodPalette());
    IndexedFramebuffer fb;
    fb.clear(0);
    s.drawButtonFace(fb, {10, 10, 40, 20}, /*pressed=*/false, /*focused=*/false, /*enabled=*/true);
    REQUIRE(fb.pixel(10, 10) == 12);   // highlight_ top-left OUTER
    REQUIRE(fb.pixel(49, 29) == 15);   // dark_ bottom-right OUTER
    REQUIRE(fb.pixel(20, 15) == 13);   // face_ interior
}

TEST_CASE("pressed wood button inverts the bevel") {
    WoodStyle s;
    s.resolve(woodPalette());
    IndexedFramebuffer fb;
    fb.clear(5);
    s.drawButtonFace(fb, {10, 10, 40, 20}, /*pressed=*/true, /*focused=*/false, /*enabled=*/true);
    REQUIRE(fb.pixel(10, 10) == 15);   // top-left OUTER inverts to dark_
    REQUIRE(fb.pixel(49, 29) == 12);   // bottom-right OUTER inverts to highlight_
}

TEST_CASE("bodyTextInk is a distinct gold ink from the button's own dark-brown textColor") {
    // The real dialog uses two different inks for its two text roles --
    // WoodStyle::bodyTextInk's own citation. This is the fact NoticeBox::
    // setStyle's separate `bodyInk` parameter exists to preserve.
    WoodStyle s;
    s.resolve(woodPalette());
    REQUIRE(s.bodyTextInk() == 17);
    REQUIRE(s.textColor(true) == 16);
    REQUIRE(s.bodyTextInk() != s.textColor(true));
}
