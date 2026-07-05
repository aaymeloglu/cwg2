#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace cwg2 {

struct Color {
    uint8_t r = 0, g = 0, b = 0;
};

// 640x480 8-bit indexed framebuffer with a 256-entry palette —
// the same surface model the original game drives through WinG.
// Coordinates are asserted in-bounds in debug builds; callers own clipping.
class IndexedFramebuffer {
public:
    static constexpr int kWidth = 640;
    static constexpr int kHeight = 480;

    void setPalette(int index, Color c);
    Color palette(int index) const;

    void putPixel(int x, int y, uint8_t colorIndex);
    uint8_t pixel(int x, int y) const;
    void clear(uint8_t colorIndex);

    // Expands the indexed pixels through the palette into RGBA32 words
    // (R in the low byte, alpha forced to 255). Resizes `out` as needed.
    void toRGBA(std::vector<uint32_t>& out) const;

private:
    std::array<Color, 256> palette_{};
    std::array<uint8_t, kWidth * kHeight> pixels_{};
};

// Largest integer N such that 640N x 480N fits in (displayW, displayH).
// Never less than 1 — on tiny displays the window simply overflows.
int integerScaleFactor(int displayW, int displayH);

}  // namespace cwg2
