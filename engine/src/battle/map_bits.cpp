#include "battle/map_bits.h"

#include "assets/lbm.h"
#include "battle/hex_geometry.h"

namespace cwg2 {

MapBitsSet MapBitsSet::load(const GameDataPaths& paths, bool night) {
    MapBitsSet m;
    const char* filename = night ? "NMAPBITS.LBM" : "MAPBITS.LBM";
    m.sheet_ = std::make_unique<IndexedImage>(loadLbm(paths.picsDir() / filename));
    return m;
}

MapBitsSet MapBitsSet::forTest(IndexedImage sheet) {
    MapBitsSet m;
    m.sheet_ = std::make_unique<IndexedImage>(std::move(sheet));
    return m;
}

std::optional<CellRef> MapBitsSet::counter(int side) const {
    if (!sheet_ || side < 0 || side >= 2) return std::nullopt;
    return gridCell(sheet_.get(), 2 + side, 6, HexGeometry::kCellW, HexGeometry::kCellH);
}

std::optional<CellRef> MapBitsSet::orgMarker(int side, int pos) const {
    if (!sheet_ || side < 0 || side >= 2 || pos < 0 || pos >= 3) return std::nullopt;
    return gridCell(sheet_.get(), side, pos, HexGeometry::kCellW, HexGeometry::kCellH);
}

std::optional<CellRef> MapBitsSet::stackPip(int side, int occ, int n) const {
    if (!sheet_ || side < 0 || side >= 2 || occ < 0 || occ >= 3 || n < 1 || n > 3) return std::nullopt;
    return gridCell(sheet_.get(), side * 3 + (n - 1), 3 + occ, HexGeometry::kCellW, HexGeometry::kCellH);
}

std::optional<CellRef> MapBitsSet::dugInMarker(int side, int occ) const {
    if (!sheet_ || side < 0 || side >= 2 || occ < 0 || occ >= 3) return std::nullopt;
    return gridCell(sheet_.get(), 2 + side, occ, HexGeometry::kCellW, HexGeometry::kCellH);
}

std::optional<CellRef> MapBitsSet::orgMarkerSelected() const {
    if (!sheet_) return std::nullopt;
    return gridCell(sheet_.get(), 4, 7, HexGeometry::kCellW, HexGeometry::kCellH);
}

std::optional<CellRef> MapBitsSet::moveRangeUnreachable() const {
    if (!sheet_) return std::nullopt;
    return gridCell(sheet_.get(), 0, 7, HexGeometry::kCellW, HexGeometry::kCellH);
}

std::optional<CellRef> MapBitsSet::attackRangeIndirectBlind() const {
    if (!sheet_) return std::nullopt;
    return gridCell(sheet_.get(), 1, 7, HexGeometry::kCellW, HexGeometry::kCellH);
}

std::optional<CellRef> MapBitsSet::vpValueSide(int side) const {
    if (!sheet_ || side < 0 || side > 1) return std::nullopt;
    return gridCell(sheet_.get(), 7, side, HexGeometry::kCellW, HexGeometry::kCellH);
}

std::optional<CellRef> MapBitsSet::vpValueOwner(int owner) const {
    if (!sheet_ || owner < 0 || owner > 2) return std::nullopt;
    return gridCell(sheet_.get(), owner == 2 ? 4 : 5 + owner, 0, HexGeometry::kCellW, HexGeometry::kCellH);
}

}  // namespace cwg2
