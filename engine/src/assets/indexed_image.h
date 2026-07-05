#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "platform/framebuffer.h"  // Color

namespace cwg2 {

// 8-bit indexed image with palette — produced by both the LBM and PCX
// decoders, consumed by viewers and (later) the renderer.
struct IndexedImage {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> pixels;       // width*height palette indices, row-major
    std::array<Color, 256> palette{};  // unset entries are black
};

}  // namespace cwg2
