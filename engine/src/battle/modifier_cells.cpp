#include "battle/modifier_cells.h"

#include "assets/lbm.h"
#include "battle/hex_geometry.h"

namespace cwg2 {

ModifierCells ModifierCells::load(const GameDataPaths& paths, bool night) {
    ModifierCells m;
    const char* filename = night ? "NMODIFIR.LBM" : "MODIFIER.LBM";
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
    return CellRef{sheet_.get(), HexGeometry::kCellW * x, HexGeometry::kCellH * y, HexGeometry::kCellW,
                   HexGeometry::kCellH};
}

}  // namespace cwg2
