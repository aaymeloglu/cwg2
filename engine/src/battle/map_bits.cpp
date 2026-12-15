#include "battle/map_bits.h"

#include "assets/lbm.h"
#include "battle/hex_geometry.h"

namespace cwg2 {

MapBitsSet MapBitsSet::load(const GameDataPaths& paths, bool night, bool halfZoom) {
    MapBitsSet m;
    m.halfZoom_ = halfZoom;
    const char* filename = halfZoom ? (night ? "NHALFBIT.LBM" : "HALFBITS.LBM")
                                    : (night ? "NMAPBITS.LBM" : "MAPBITS.LBM");
    m.sheet_ = std::make_unique<IndexedImage>(loadLbm(paths.picsDir() / filename));
    return m;
}

MapBitsSet MapBitsSet::forTest(IndexedImage sheet) {
    MapBitsSet m;
    m.sheet_ = std::make_unique<IndexedImage>(std::move(sheet));
    return m;
}

CellRef MapBitsSet::cell(int col, int row) const {
    return gridCell(sheet_.get(), col, row, HexGeometry::width(halfZoom_), HexGeometry::height(halfZoom_));
}

std::optional<CellRef> MapBitsSet::shellImpact() const {
    if (!sheet_) return std::nullopt;
    return cell(4, 6);
}

std::optional<CellRef> MapBitsSet::counter(int side) const {
    if (!sheet_ || side < 0 || side >= 2) return std::nullopt;
    return cell(2 + side, 6);
}

std::optional<CellRef> MapBitsSet::orgMarker(int side, int pos) const {
    if (!sheet_ || side < 0 || side >= 2 || pos < 0 || pos >= 3) return std::nullopt;
    return cell(side, pos);
}

std::optional<CellRef> MapBitsSet::stackPip(int side, int occ, int n) const {
    if (!sheet_ || side < 0 || side >= 2 || occ < 0 || occ >= 3 || n < 1 || n > 3) return std::nullopt;
    return cell(side * 3 + (n - 1), 3 + occ);
}

std::optional<CellRef> MapBitsSet::dugInMarker(int side, int occ) const {
    if (!sheet_ || side < 0 || side >= 2 || occ < 0 || occ >= 3) return std::nullopt;
    return cell(2 + side, occ);
}

std::optional<CellRef> MapBitsSet::orgMarkerSelected() const {
    if (!sheet_) return std::nullopt;
    return cell(4, 7);
}

std::optional<CellRef> MapBitsSet::moveRangeUnreachable() const {
    if (!sheet_) return std::nullopt;
    return cell(0, 7);
}

std::optional<CellRef> MapBitsSet::attackRangeIndirectBlind() const {
    if (!sheet_) return std::nullopt;
    return cell(1, 7);
}

std::optional<CellRef> MapBitsSet::supply(int side, bool water) const {
    if (!sheet_ || side < 0 || side > 1) return std::nullopt;
    return cell((water ? 5 : 0) + side, 6);
}

std::optional<CellRef> MapBitsSet::vpValueSide(int side) const {
    if (!sheet_ || side < 0 || side > 1) return std::nullopt;
    return cell(7, side);
}

std::optional<CellRef> MapBitsSet::vpOwner(int owner, bool values) const {
    if (!sheet_ || owner < 0 || owner > 2) return std::nullopt;
    return cell(owner == 2 ? 4 : 5 + owner, values ? 0 : 1);
}

}  // namespace cwg2
