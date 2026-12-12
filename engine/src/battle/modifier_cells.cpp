#include "battle/modifier_cells.h"

#include "assets/lbm.h"
#include "battle/hex_geometry.h"

namespace cwg2 {

ModifierCells ModifierCells::load(const GameDataPaths& paths, bool night, bool halfZoom) {
    ModifierCells m;
    m.halfZoom_ = halfZoom;
    const char* filename = halfZoom ? (night ? "NHALFMOD.LBM" : "HALFMOD.LBM")
                                    : (night ? "NMODIFIR.LBM" : "MODIFIER.LBM");
    m.sheet_ = std::make_unique<IndexedImage>(loadLbm(paths.picsDir() / filename));
    return m;
}

ModifierCells ModifierCells::forTest(IndexedImage sheet) {
    ModifierCells m;
    m.sheet_ = std::make_unique<IndexedImage>(std::move(sheet));
    return m;
}

std::optional<CellRef> ModifierCells::cellForIndex(int idx) const {
    if (!sheet_ || idx < 0 || idx >= kCellCount) return std::nullopt;
    const int x = idx / 8;
    const int y = idx % 8;
    return gridCell(sheet_.get(), x, y, HexGeometry::width(halfZoom_), HexGeometry::height(halfZoom_));
}

}  // namespace cwg2
