#pragma once

#include "assets/indexed_image.h"

namespace cwg2 {

// Shared "rectangle inside a decoded sheet" currency for battle art. TileSet
// (Task 6), UnitSpriteSet/MapBitsSet (Task 8), and MapRenderer all resolve a
// tile/cell id to one of these before blitting with
// blitImageRect(fb, *sheet, srcX, srcY, w, h, dstX, dstY, /*colorKey0=*/true)
// — terrain and unit cells are color-0-transparent (render.md, unitgfx.md).
struct CellRef {
    const IndexedImage* sheet = nullptr;
    int srcX = 0, srcY = 0, w = 0, h = 0;
};

}  // namespace cwg2
