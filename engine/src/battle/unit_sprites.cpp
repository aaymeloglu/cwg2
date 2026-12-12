#include "battle/unit_sprites.h"

#include <string>

#include "assets/lbm.h"
#include "battle/hex_geometry.h"

namespace cwg2 {

UnitSpriteSet UnitSpriteSet::load(const GameDataPaths& paths, bool halfZoom) {
    UnitSpriteSet us;
    us.halfZoom_ = halfZoom;
    us.sheets_.resize(2 * kSheetsPerSide);
    for (int side = 0; side < 2; ++side) {
        const std::string prefix = halfZoom ? (side == 0 ? "S" : "N") : (side == 0 ? "SOUTH" : "NORTH");
        for (int file = 0; file < kSheetsPerSide; ++file) {
            const std::string filename = prefix + std::to_string(file + 1) + ".LBM";
            us.sheets_[side * kSheetsPerSide + file] =
                std::make_unique<IndexedImage>(loadLbm(paths.picsDir() / filename));
        }
    }
    return us;
}

UnitSpriteSet UnitSpriteSet::forTest(std::vector<IndexedImage> sheets) {
    UnitSpriteSet us;
    us.sheets_.reserve(sheets.size());
    for (auto& sheet : sheets) us.sheets_.push_back(std::make_unique<IndexedImage>(std::move(sheet)));
    return us;
}

const IndexedImage* UnitSpriteSet::sheetFor(int side, int fileIndex) const {
    if (side < 0 || side >= 2 || fileIndex < 0 || fileIndex >= kSheetsPerSide) return nullptr;
    const size_t idx = static_cast<size_t>(side) * kSheetsPerSide + static_cast<size_t>(fileIndex);
    if (idx >= sheets_.size() || !sheets_[idx]) return nullptr;
    return sheets_[idx].get();
}

const IndexedImage* UnitSpriteSet::sheetForTest(int side, int fileIndex) const {
    return sheetFor(side, fileIndex);
}

std::optional<CellRef> UnitSpriteSet::cell(int gfxClass, int side, int state, int facing, int tier) const {
    if (gfxClass < 0 || gfxClass >= 16) return std::nullopt;
    if (state < 0 || state >= 2) return std::nullopt;
    if (facing < 0 || facing >= 4) return std::nullopt;
    if (tier < 0 || tier >= 3) return std::nullopt;

    const IndexedImage* sheet = sheetFor(side, gfxClass / kClassesPerSheet);
    if (!sheet) return std::nullopt;

    const int row = state + (gfxClass & 3) * 2;
    const int col = (facing < 3) ? (facing * 3 + tier) : 7;
    return gridCell(sheet, col, row, HexGeometry::width(halfZoom_), HexGeometry::height(halfZoom_));
}

}  // namespace cwg2
