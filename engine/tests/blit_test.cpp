#include <catch2/catch_test_macros.hpp>

#include "render/blit.h"
#include "ui/widget.h"

using namespace cwg2;

static IndexedImage patch3x2(uint8_t base) {
    IndexedImage img;
    img.width = 3;
    img.height = 2;
    img.pixels = {base,           uint8_t(base + 1), uint8_t(base + 2),
                  uint8_t(base + 3), uint8_t(base + 4), uint8_t(base + 5)};
    return img;
}

TEST_CASE("blitImage copies pixels at destination") {
    IndexedFramebuffer fb;
    fb.clear(0);
    blitImage(fb, patch3x2(10), 5, 7);
    REQUIRE(fb.pixel(5, 7) == 10);
    REQUIRE(fb.pixel(7, 8) == 15);
    REQUIRE(fb.pixel(4, 7) == 0);
}

TEST_CASE("blitImage clips at framebuffer edges without writing out of bounds") {
    IndexedFramebuffer fb;
    fb.clear(0);
    blitImage(fb, patch3x2(10), 638, 479);
    REQUIRE(fb.pixel(638, 479) == 10);
    REQUIRE(fb.pixel(639, 479) == 11);
    blitImage(fb, patch3x2(20), -1, -1);
    REQUIRE(fb.pixel(0, 0) == 24);  // src(1,1) lands at dst(0,0)
}

TEST_CASE("blitImageRect copies a source sub-rectangle") {
    IndexedFramebuffer fb;
    fb.clear(0);
    blitImageRect(fb, patch3x2(10), 1, 0, 2, 2, 0, 0);
    REQUIRE(fb.pixel(0, 0) == 11);
    REQUIRE(fb.pixel(1, 1) == 15);
}

TEST_CASE("colorKey0 skips index-0 source pixels") {
    IndexedFramebuffer fb;
    fb.clear(7);
    IndexedImage img = patch3x2(0);  // first pixel is 0
    blitImage(fb, img, 0, 0, /*colorKey0=*/true);
    REQUIRE(fb.pixel(0, 0) == 7);
    REQUIRE(fb.pixel(1, 0) == 1);
}

TEST_CASE("fillRect and drawFrame draw and clip") {
    IndexedFramebuffer fb;
    fb.clear(0);
    fillRect(fb, 10, 10, 4, 3, 5);
    REQUIRE(fb.pixel(10, 10) == 5);
    REQUIRE(fb.pixel(13, 12) == 5);
    REQUIRE(fb.pixel(14, 10) == 0);
    drawFrame(fb, 20, 20, 5, 5, 6);
    REQUIRE(fb.pixel(20, 20) == 6);
    REQUIRE(fb.pixel(24, 20) == 6);  // right edge
    REQUIRE(fb.pixel(20, 24) == 6);  // bottom edge
    REQUIRE(fb.pixel(24, 24) == 6);  // corner
    REQUIRE(fb.pixel(22, 22) == 0);  // hollow
    fillRect(fb, 630, 470, 100, 100, 9);
    REQUIRE(fb.pixel(639, 479) == 9);
}

TEST_CASE("hLine and vLine draw and clip against the edges") {
    IndexedFramebuffer fb;
    fb.clear(0);
    hLine(fb, 5, 5, 3, 4);
    REQUIRE(fb.pixel(5, 5) == 4);
    REQUIRE(fb.pixel(7, 5) == 4);
    REQUIRE(fb.pixel(8, 5) == 0);
    vLine(fb, 5, 5, 3, 6);  // overwrites (5,5), extends down
    REQUIRE(fb.pixel(5, 7) == 6);
    REQUIRE(fb.pixel(5, 8) == 0);
    hLine(fb, -2, 10, 5, 3);  // starts off the left edge
    REQUIRE(fb.pixel(0, 10) == 3);
    REQUIRE(fb.pixel(2, 10) == 3);
    vLine(fb, 100, 478, 10, 3);  // runs off the bottom edge
    REQUIRE(fb.pixel(100, 479) == 3);
}

TEST_CASE("degenerate spans are no-ops") {
    IndexedFramebuffer fb;
    fb.clear(7);
    fillRect(fb, 10, 10, 0, 5, 1);
    fillRect(fb, 10, 10, 5, -3, 1);
    drawFrame(fb, 10, 10, 0, 0, 1);
    drawFrame(fb, 10, 10, -4, 5, 1);
    blitImageRect(fb, patch3x2(1), 0, 0, 0, 2, 20, 20);   // zero width
    blitImageRect(fb, patch3x2(1), 0, 0, 3, -1, 20, 20);  // negative height
    blitImageRect(fb, patch3x2(1), 5, 0, 2, 2, 20, 20);   // src rect fully outside image
    blitImageScaled(fb, patch3x2(1), 20, 20, 0, 4);       // zero dst width
    blitImageScaled(fb, patch3x2(1), 20, 20, 4, -1);      // negative dst height
    REQUIRE(fb.pixel(10, 10) == 7);
    REQUIRE(fb.pixel(20, 20) == 7);
}

TEST_CASE("blitImageScaled at 1:1 matches a plain blit") {
    IndexedFramebuffer fb;
    fb.clear(0);
    blitImageScaled(fb, patch3x2(10), 5, 7, 3, 2);  // dst size == src size
    REQUIRE(fb.pixel(5, 7) == 10);
    REQUIRE(fb.pixel(7, 8) == 15);
    REQUIRE(fb.pixel(4, 7) == 0);
}

TEST_CASE("blitImageScaled upscales via nearest-neighbour") {
    IndexedFramebuffer fb;
    fb.clear(0);
    blitImageScaled(fb, patch3x2(10), 0, 0, 6, 4);  // 2x each axis
    REQUIRE(fb.pixel(0, 0) == 10);  // src(0,0)
    REQUIRE(fb.pixel(1, 1) == 10);  // still src(0,0)
    REQUIRE(fb.pixel(2, 0) == 11);  // src(1,0)
    REQUIRE(fb.pixel(5, 3) == 15);  // src(2,1), the far corner
}

TEST_CASE("blitImageScaled downscales and clips at the framebuffer edge") {
    IndexedFramebuffer fb;
    fb.clear(0);
    // 4x4 solid image scaled to 2x2 stays in-bounds; sampling reads valid texels.
    IndexedImage img;
    img.width = 4; img.height = 4;
    img.pixels.assign(16, 42);
    blitImageScaled(fb, img, 638, 478, 4, 4);  // half hangs off the bottom-right
    REQUIRE(fb.pixel(639, 479) == 42);
    REQUIRE(fb.pixel(637, 477) == 0);  // untouched, outside the dst rect
}

TEST_CASE("blitImageScaled colorKey0 skips index-0 texels") {
    IndexedFramebuffer fb;
    fb.clear(7);
    blitImageScaled(fb, patch3x2(0), 0, 0, 3, 2, /*colorKey0=*/true);
    REQUIRE(fb.pixel(0, 0) == 7);  // src index 0 skipped
    REQUIRE(fb.pixel(1, 0) == 1);
}

TEST_CASE("fitRectDownscale keeps small images native and centered") {
    // 75x60 (Allatoona .OVW) into a 154x144 box: no upscale, centered.
    const Rect r = fitRectDownscale(75, 60, {10, 20, 154, 144});
    REQUIRE(r.w == 75);
    REQUIRE(r.h == 60);
    REQUIRE(r.x == 10 + (154 - 75) / 2);
    REQUIRE(r.y == 20 + (144 - 60) / 2);
}

TEST_CASE("fitRectDownscale shrinks oversized images to fit, aspect preserved") {
    // 270x222 (Hardee/Atlanta .OVW) into 154x144: width is the binding axis.
    const Rect r = fitRectDownscale(270, 222, {0, 0, 154, 144});
    REQUIRE(r.w == 154);
    REQUIRE(r.h == 222 * 154 / 270);  // == 126
    REQUIRE(r.w <= 154);
    REQUIRE(r.h <= 144);
    // Centered inside the box.
    REQUIRE(r.x == (154 - r.w) / 2);
    REQUIRE(r.y == (144 - r.h) / 2);
}

TEST_CASE("fitRectDownscale binds on height for tall images") {
    // 270x258 (the largest shipped .OVW) into 154x144: height binds.
    const Rect r = fitRectDownscale(270, 258, {0, 0, 154, 144});
    REQUIRE(r.h == 144);
    REQUIRE(r.w == 270 * 144 / 258);  // == 150
    REQUIRE(r.w <= 154);
}

TEST_CASE("fitRectDownscale is a safe no-op on a degenerate source") {
    const Rect r = fitRectDownscale(0, 0, {5, 6, 100, 100});
    REQUIRE(r.w == 0);
    REQUIRE(r.h == 0);
    REQUIRE(r.x == 5);
    REQUIRE(r.y == 6);
}
