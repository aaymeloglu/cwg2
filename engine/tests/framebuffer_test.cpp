#include <catch2/catch_test_macros.hpp>
#include "platform/framebuffer.h"

using namespace cwg2;

TEST_CASE("palette defaults to black") {
    IndexedFramebuffer fb;
    Color c = fb.palette(37);
    REQUIRE(c.r == 0);
    REQUIRE(c.g == 0);
    REQUIRE(c.b == 0);
}

TEST_CASE("setPalette stores and returns the color") {
    IndexedFramebuffer fb;
    fb.setPalette(200, {10, 20, 30});
    Color c = fb.palette(200);
    REQUIRE(c.r == 10);
    REQUIRE(c.g == 20);
    REQUIRE(c.b == 30);
}

TEST_CASE("pixels default to index 0 and putPixel round-trips") {
    IndexedFramebuffer fb;
    REQUIRE(fb.pixel(100, 100) == 0);
    fb.putPixel(100, 100, 42);
    REQUIRE(fb.pixel(100, 100) == 42);
}

TEST_CASE("clear fills every pixel") {
    IndexedFramebuffer fb;
    fb.clear(9);
    REQUIRE(fb.pixel(0, 0) == 9);
    REQUIRE(fb.pixel(639, 479) == 9);
    REQUIRE(fb.pixel(320, 240) == 9);
}

TEST_CASE("toRGBA expands indices through the palette, opaque alpha") {
    IndexedFramebuffer fb;
    fb.setPalette(0, {0, 0, 0});
    fb.setPalette(7, {0x12, 0x34, 0x56});
    fb.clear(0);
    fb.putPixel(3, 2, 7);

    std::vector<uint32_t> out;
    fb.toRGBA(out);

    REQUIRE(out.size() == 640u * 480u);
    // RGBA32: R low byte, then G, B, A — 0xAABBGGRR as a little-endian word.
    REQUIRE(out[2 * 640 + 3] == (0xFF000000u | (0x56u << 16) | (0x34u << 8) | 0x12u));
    REQUIRE(out[0] == 0xFF000000u);  // background: black, opaque
}

TEST_CASE("integerScaleFactor picks the largest integer fit, minimum 1") {
    REQUIRE(integerScaleFactor(640, 480) == 1);
    REQUIRE(integerScaleFactor(1280, 960) == 2);
    REQUIRE(integerScaleFactor(1512, 982) == 2);   // 14" MacBook Pro, points
    REQUIRE(integerScaleFactor(3456, 2234) == 4);  // 16" MacBook Pro, pixels
    REQUIRE(integerScaleFactor(500, 400) == 1);    // too small: clamp to 1
}

TEST_CASE("integerScaleFactor scales arbitrary source sizes") {
    REQUIRE(integerScaleFactor(320, 240, 1512, 982) == 4);
    REQUIRE(integerScaleFactor(320, 240, 640, 480) == 2);
    REQUIRE(integerScaleFactor(800, 600, 640, 480) == 1);  // too big: clamp to 1
}
