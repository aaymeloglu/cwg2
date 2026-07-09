#include <array>

#include <catch2/catch_test_macros.hpp>

#include "render/palette.h"

using namespace cwg2;

static std::array<Color, 256> ramp() {
    std::array<Color, 256> p{};
    for (int i = 0; i < 256; ++i) p[i] = {uint8_t(i), uint8_t(255 - i), 0};
    return p;
}

TEST_CASE("setMaster + applyTo installs all 256 entries") {
    PaletteManager pm;
    pm.setMaster(ramp());
    IndexedFramebuffer fb;
    pm.applyTo(fb);
    REQUIRE(fb.palette(0).r == 0);
    REQUIRE(fb.palette(255).r == 255);
    REQUIRE(fb.palette(10).g == 245);
}

TEST_CASE("setMaster forces index 0 (the transparency color-key) to black") {
    PaletteManager pm;
    std::array<Color, 256> pal = ramp();
    pal[0] = Color{0, 255, 0};  // pure-green WinG key as shipped in the art CMAPs
    pm.setMaster(pal);
    REQUIRE(pm.color(0).r == 0);
    REQUIRE(pm.color(0).g == 0);
    REQUIRE(pm.color(0).b == 0);
    // A setRange patch that touches index 0 keeps it black.
    std::array<Color, 256> other = pal;
    other[0] = Color{0, 255, 0};
    pm.setRange(other, 0, 4);
    REQUIRE(pm.color(0).g == 0);
}

TEST_CASE("setRange patches only the start..start+count slice") {
    PaletteManager pm;
    pm.setMaster(ramp());
    std::array<Color, 256> other{};
    for (auto& c : other) c = {9, 9, 9};
    pm.setRange(other, 100, 8);
    REQUIRE(pm.color(99).r == 99);
    REQUIRE(pm.color(100).r == 9);
    REQUIRE(pm.color(107).r == 9);
    REQUIRE(pm.color(108).r == 108);
}

TEST_CASE("cycleStep permutes exactly entries 0x48..0x4b and is a 4-cycle") {
    PaletteManager pm;
    pm.setMaster(ramp());
    auto before = std::array{pm.color(0x48), pm.color(0x49), pm.color(0x4a), pm.color(0x4b)};
    pm.cycleStep();
    REQUIRE(pm.color(0x47).r == 0x47);
    REQUIRE(pm.color(0x4c).r == 0x4c);
    REQUIRE(pm.color(0x48).r != before[0].r);
    pm.cycleStep();
    pm.cycleStep();
    pm.cycleStep();
    REQUIRE(pm.color(0x48).r == before[0].r);
    REQUIRE(pm.color(0x4b).r == before[3].r);
}

TEST_CASE("from6Bit expands VGA 0..63 by <<2") {
    REQUIRE(from6Bit(63, 0, 32).r == 252);
    REQUIRE(from6Bit(63, 0, 32).b == 128);
}

TEST_CASE("nearestIndex finds the closest palette entry") {
    auto p = ramp();
    p[7] = {192, 192, 192};
    REQUIRE(nearestIndex(p, {191, 192, 193}) == 7);
}

TEST_CASE("nearestIndex breaks ties toward the lowest index") {
    auto p = ramp();
    p[3] = {100, 100, 100};
    p[9] = {100, 100, 100};  // exactly as close as p[3]
    REQUIRE(nearestIndex(p, {100, 100, 100}) == 3);
}

TEST_CASE("master() exposes the live array and tracks setMaster/cycleStep") {
    // The whole-array accessor Win95Style::resolve consumes (added for Task 16's
    // screen palette bracket).
    PaletteManager pm;
    std::array<Color, 256> pal{};
    for (int i = 0; i < 256; ++i) pal[i] = {uint8_t(i), 0, 0};
    pm.setMaster(pal);
    REQUIRE(pm.master()[0].r == 0);
    REQUIRE(pm.master()[0x48].r == 0x48);
    pm.cycleStep();  // rotate-left of 0x48..0x4b
    REQUIRE(pm.master()[0x48].r == 0x49);
    REQUIRE(pm.master()[0x4b].r == 0x48);
}
