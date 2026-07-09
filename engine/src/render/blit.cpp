#include "render/blit.h"

#include <algorithm>

namespace cwg2 {

void blitImageRect(IndexedFramebuffer& fb, const IndexedImage& src, int srcX, int srcY,
                   int w, int h, int dstX, int dstY, bool colorKey0) {
    // Clip the source rect to the image, then clip the destination to the
    // framebuffer, propagating the crop back to the source origin. Everything
    // below the clamps is guaranteed in-bounds, so putPixel never asserts.
    if (srcX < 0) { w += srcX; dstX -= srcX; srcX = 0; }
    if (srcY < 0) { h += srcY; dstY -= srcY; srcY = 0; }
    w = std::min(w, src.width - srcX);
    h = std::min(h, src.height - srcY);

    if (dstX < 0) { w += dstX; srcX -= dstX; dstX = 0; }
    if (dstY < 0) { h += dstY; srcY -= dstY; dstY = 0; }
    w = std::min(w, IndexedFramebuffer::kWidth - dstX);
    h = std::min(h, IndexedFramebuffer::kHeight - dstY);

    if (w <= 0 || h <= 0) return;

    for (int row = 0; row < h; ++row) {
        const uint8_t* srcRow = src.pixels.data() + (srcY + row) * src.width + srcX;
        for (int col = 0; col < w; ++col) {
            uint8_t px = srcRow[col];
            if (colorKey0 && px == 0) continue;
            fb.putPixel(dstX + col, dstY + row, px);
        }
    }
}

void blitImage(IndexedFramebuffer& fb, const IndexedImage& src, int dstX, int dstY,
               bool colorKey0) {
    blitImageRect(fb, src, 0, 0, src.width, src.height, dstX, dstY, colorKey0);
}

void fillRect(IndexedFramebuffer& fb, int x, int y, int w, int h, uint8_t color) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    w = std::min(w, IndexedFramebuffer::kWidth - x);
    h = std::min(h, IndexedFramebuffer::kHeight - y);
    if (w <= 0 || h <= 0) return;
    for (int row = 0; row < h; ++row)
        for (int col = 0; col < w; ++col) fb.putPixel(x + col, y + row, color);
}

void hLine(IndexedFramebuffer& fb, int x, int y, int w, uint8_t color) {
    fillRect(fb, x, y, w, 1, color);
}

void vLine(IndexedFramebuffer& fb, int x, int y, int h, uint8_t color) {
    fillRect(fb, x, y, 1, h, color);
}

void drawFrame(IndexedFramebuffer& fb, int x, int y, int w, int h, uint8_t color) {
    if (w <= 0 || h <= 0) return;
    // Corners are intentionally drawn twice — harmless under opaque writes;
    // revisit if XOR or colorKey composition of frames ever lands.
    hLine(fb, x, y, w, color);
    hLine(fb, x, y + h - 1, w, color);
    vLine(fb, x, y, h, color);
    vLine(fb, x + w - 1, y, h, color);
}

}  // namespace cwg2
