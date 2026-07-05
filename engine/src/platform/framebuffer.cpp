#include "platform/framebuffer.h"

#include <cassert>

namespace cwg2 {

void IndexedFramebuffer::setPalette(int index, Color c) {
    assert(index >= 0 && index < 256);
    palette_[static_cast<size_t>(index)] = c;
}

Color IndexedFramebuffer::palette(int index) const {
    assert(index >= 0 && index < 256);
    return palette_[static_cast<size_t>(index)];
}

void IndexedFramebuffer::putPixel(int x, int y, uint8_t colorIndex) {
    assert(x >= 0 && x < kWidth && y >= 0 && y < kHeight);
    pixels_[static_cast<size_t>(y) * kWidth + x] = colorIndex;
}

uint8_t IndexedFramebuffer::pixel(int x, int y) const {
    assert(x >= 0 && x < kWidth && y >= 0 && y < kHeight);
    return pixels_[static_cast<size_t>(y) * kWidth + x];
}

void IndexedFramebuffer::clear(uint8_t colorIndex) {
    pixels_.fill(colorIndex);
}

void IndexedFramebuffer::toRGBA(std::vector<uint32_t>& out) const {
    out.resize(pixels_.size());
    for (size_t i = 0; i < pixels_.size(); ++i) {
        const Color& c = palette_[pixels_[i]];
        out[i] = 0xFF000000u | (static_cast<uint32_t>(c.b) << 16) |
                 (static_cast<uint32_t>(c.g) << 8) | c.r;
    }
}

int integerScaleFactor(int srcW, int srcH, int displayW, int displayH) {
    const int sx = displayW / srcW;
    const int sy = displayH / srcH;
    const int s = sx < sy ? sx : sy;
    return s < 1 ? 1 : s;
}

int integerScaleFactor(int displayW, int displayH) {
    return integerScaleFactor(IndexedFramebuffer::kWidth, IndexedFramebuffer::kHeight,
                              displayW, displayH);
}

}  // namespace cwg2
