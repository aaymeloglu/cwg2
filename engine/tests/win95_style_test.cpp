#include <catch2/catch_test_macros.hpp>

#include "render/palette.h"
#include "ui/win95_style.h"

using namespace cwg2;

static std::array<Color, 256> vgaPalette() {
    std::array<Color, 256> p{};
    p[0] = {0, 0, 0};
    p[7] = {192, 192, 192};
    p[8] = {128, 128, 128};
    p[15] = {255, 255, 255};
    p[1] = {0, 0, 128};
    return p;
}

TEST_CASE("resolve maps chrome colors to nearest palette entries") {
    Win95Style s;
    s.resolve(vgaPalette());
    IndexedFramebuffer fb;
    fb.clear(0);
    s.drawButtonFace(fb, {10, 10, 40, 20}, false, false, true);
    REQUIRE(fb.pixel(20, 15) == 7);   // face = silver
    REQUIRE(fb.pixel(10, 10) == 15);  // top-left highlight = white
    REQUIRE(fb.pixel(49, 29) == 0);   // bottom-right outer shadow = black
}

TEST_CASE("pressed button inverts the bevel") {
    Win95Style s;
    s.resolve(vgaPalette());
    IndexedFramebuffer fb;
    fb.clear(5);  // sentinel: the face fill must overwrite it, so the corner
                  // assertions below are about the bevel, not leftover canvas.
    s.drawButtonFace(fb, {10, 10, 40, 20}, true, false, true);
    REQUIRE(fb.pixel(10, 10) == 0);   // top-left OUTER inverts to darkShadow
    REQUIRE(fb.pixel(49, 29) == 15);  // bottom-right OUTER inverts to highlight
}

TEST_CASE("sunken field has dark top-left, light bottom-right") {
    Win95Style s;
    s.resolve(vgaPalette());
    IndexedFramebuffer fb;
    fb.clear(7);
    s.drawSunkenField(fb, {10, 10, 40, 20});
    REQUIRE(fb.pixel(10, 10) == 8);   // gray shadow top-left
    REQUIRE(fb.pixel(49, 29) == 15);  // white bottom-right
    REQUIRE(fb.pixel(20, 15) == 15);  // well interior = white
}

TEST_CASE("enabled and disabled text use different ink") {
    Win95Style s;
    s.resolve(vgaPalette());
    REQUIRE(s.textColor(true) != s.textColor(false));
    REQUIRE(s.selectedTextColor() == 15);
}

TEST_CASE("selection bar uses the navy highlight color") {
    Win95Style s;
    s.resolve(vgaPalette());
    IndexedFramebuffer fb;
    fb.clear(0);
    s.drawSelectionBar(fb, {10, 10, 40, 12});
    REQUIRE(fb.pixel(20, 15) == 1);  // navy
}

TEST_CASE("checkbox and radio draw a state-dependent, visible glyph") {
    Win95Style s;
    s.resolve(vgaPalette());
    IndexedFramebuffer fb;
    fb.clear(0);
    Rect box{100, 100, 12, 12};

    s.drawCheckbox(fb, box, false);
    uint8_t cbOff = fb.pixel(105, 105);
    REQUIRE(cbOff != 0);  // something drawn (white well interior)
    s.drawCheckbox(fb, box, true);
    REQUIRE(fb.pixel(105, 105) != cbOff);  // check mark differs

    s.drawRadio(fb, box, false);
    uint8_t rbOff = fb.pixel(106, 106);
    REQUIRE(rbOff != 0);
    s.drawRadio(fb, box, true);
    REQUIRE(fb.pixel(106, 106) != rbOff);  // selected dot differs
}
