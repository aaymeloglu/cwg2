#include "battle/tile_set.h"

#include <stdexcept>
#include <string>

#include "assets/lbm.h"
#include "battle/hex_geometry.h"

namespace cwg2 {

TileSet TileSet::load(const GameDataPaths& paths, const TileInfoTable& table, bool night) {
    TileSet ts;
    ts.table_ = table;
    ts.paths_ = paths;
    ts.night_ = night;
    ts.lazy_ = true;
    ts.pages_.resize(kShippedPageCount);  // null until pageSheet() decodes one
    return ts;
}

TileSet TileSet::forTest(TileInfoTable table, std::vector<IndexedImage> pages) {
    TileSet ts;
    ts.table_ = std::move(table);
    ts.lazy_ = false;
    ts.pages_.reserve(pages.size());
    for (auto& page : pages) ts.pages_.push_back(std::make_unique<IndexedImage>(std::move(page)));
    return ts;
}

const IndexedImage* TileSet::pageSheet(int page) const {
    if (page < 0 || static_cast<size_t>(page) >= pages_.size()) return nullptr;
    if (!pages_[page]) {
        if (!lazy_) return nullptr;  // defensive: forTest currently never leaves a slot null
        const std::string filename = (night_ ? "NHEX" : "HEX") + std::to_string(page + 1) + ".LBM";
        pages_[page] = std::make_unique<IndexedImage>(loadLbm(paths_.picsDir() / filename));
    }
    return pages_[page].get();
}

std::optional<CellRef> TileSet::cellForTileId(int tileId) const {
    const int row = table_.rowForId(tileId);
    if (row < 0) return std::nullopt;
    const TileInfoRow& r = table_.rows[row];
    const IndexedImage* sheet = pageSheet(r.page);
    if (!sheet) return std::nullopt;
    return CellRef{sheet, HexGeometry::kCellW * r.cellX, HexGeometry::kCellH * r.cellY, HexGeometry::kCellW,
                   HexGeometry::kCellH};
}

const std::array<Color, 256>& TileSet::sheetPalette() const {
    const IndexedImage* sheet = pageSheet(0);
    if (!sheet) throw std::runtime_error("TileSet::sheetPalette: page 0 unavailable");
    return sheet->palette;
}

}  // namespace cwg2
