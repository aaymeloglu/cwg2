#pragma once

#include <cstdint>

#include "assets/indexed_image.h"
#include "platform/framebuffer.h"

namespace cwg2 {

// 8-bit indexed drawing primitives over IndexedFramebuffer. All of them clip
// against the framebuffer bounds; negative dstX/dstY are legal and the source
// is cropped accordingly. colorKey0 treats source index 0 as transparent.
// The source rect is likewise clipped to the image: oversized, negative-origin,
// or fully-outside src rects crop safely, and an empty result is a no-op.
void blitImage(IndexedFramebuffer& fb, const IndexedImage& src, int dstX, int dstY,
               bool colorKey0 = false);
void blitImageRect(IndexedFramebuffer& fb, const IndexedImage& src, int srcX, int srcY,
                   int w, int h, int dstX, int dstY, bool colorKey0 = false);
// Nearest-neighbour scaled blit of the whole src image into the dstW x dstH
// destination rect at (dstX, dstY). Clips to the framebuffer; a non-positive
// dst size (or empty source) is a no-op. dstW==src.width & dstH==src.height
// reproduces blitImage exactly (1:1 sampling), so callers can route both the
// scaled and native cases through this one path.
void blitImageScaled(IndexedFramebuffer& fb, const IndexedImage& src, int dstX, int dstY,
                     int dstW, int dstH, bool colorKey0 = false);
void fillRect(IndexedFramebuffer& fb, int x, int y, int w, int h, uint8_t color);
void drawFrame(IndexedFramebuffer& fb, int x, int y, int w, int h, uint8_t color);
void hLine(IndexedFramebuffer& fb, int x, int y, int w, uint8_t color);
void vLine(IndexedFramebuffer& fb, int x, int y, int h, uint8_t color);

}  // namespace cwg2
