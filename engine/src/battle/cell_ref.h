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

// The fixed grid-cut formula every sheet-cell resolver shares (TileSet,
// ModifierCells, and Task 8's UnitSpriteSet/MapBitsSet): a cell at grid
// address (cellX, cellY) is the (cellW, cellH) rectangle whose pixel origin
// is (cellW*cellX, cellH*cellY) in sheet.
inline CellRef gridCell(const IndexedImage* sheet, int cellX, int cellY, int cellW, int cellH) {
    return CellRef{sheet, cellW * cellX, cellH * cellY, cellW, cellH};
}

}  // namespace cwg2
