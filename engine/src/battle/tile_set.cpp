#include "battle/tile_set.h"

#include <stdexcept>
#include <string>

#include "assets/lbm.h"
#include "battle/hex_geometry.h"

namespace {

// TileSet::minimapCellForTileId's own extraction: a nearest-center-pixel
// downsample of one full (70x60) grid cell into a (kMinimapCellPx x
// kMinimapCellPx) cell -- see tile_set.h's own citation for why nearest,
// not averaged. centerSample(i, n, size) is floor((i+0.5)*size/n) done in
// integer math ((2i+1)*size/(2n)), clamped so a rounding edge case can never
// read one pixel past the source cell.
int centerSample(int i, int n, int size) {
    const int s = ((2 * i + 1) * size) / (2 * n);
    return s < size ? s : size - 1;
}

// Builds one page's minimap sheet from its already-decoded full sheet: same
// 9x8 grid, every cell downsampled independently (grid cells are addressed
// the same way regardless of pixel size -- cell_ref.h's gridCell formula).
cwg2::IndexedImage buildMinimapPage(const cwg2::IndexedImage& full) {
    constexpr int kGridCols = 9, kGridRows = 8;  // TileInfoRow's own (page,X,Y) grid
    constexpr int kPx = cwg2::TileSet::kMinimapCellPx;

    cwg2::IndexedImage mini;
    mini.width = kGridCols * kPx;
    mini.height = kGridRows * kPx;
    mini.pixels.assign(size_t(mini.width) * size_t(mini.height), 0);
    mini.palette = full.palette;

    for (int gy = 0; gy < kGridRows; ++gy) {
        for (int gx = 0; gx < kGridCols; ++gx) {
            for (int oy = 0; oy < kPx; ++oy) {
                const int sy = gy * cwg2::HexGeometry::kCellH + centerSample(oy, kPx, cwg2::HexGeometry::kCellH);
                for (int ox = 0; ox < kPx; ++ox) {
                    const int sx =
                        gx * cwg2::HexGeometry::kCellW + centerSample(ox, kPx, cwg2::HexGeometry::kCellW);
                    // A sheet smaller than the 9x8 grid (a test fixture's) leaves the cells it lacks at 0.
                    if (sx >= full.width || sy >= full.height) continue;
                    const uint8_t idx = full.pixels[size_t(sy) * size_t(full.width) + size_t(sx)];
                    mini.pixels[size_t(gy * kPx + oy) * size_t(mini.width) + size_t(gx * kPx + ox)] = idx;
                }
            }
        }
    }
    return mini;
}

}  // namespace

namespace cwg2 {

TileSet TileSet::load(const GameDataPaths& paths, const TileInfoTable& table, bool night, bool halfZoom) {
    TileSet ts;
    ts.halfZoom_ = halfZoom;
    ts.table_ = table;
    ts.paths_ = paths;
    ts.night_ = night;
    ts.lazy_ = true;
    ts.pages_.resize(kShippedPageCount);  // null until pageSheet() decodes one
    ts.minimapPages_.resize(kShippedPageCount);
    return ts;
}

TileSet TileSet::forTest(TileInfoTable table, std::vector<IndexedImage> pages) {
    TileSet ts;
    ts.table_ = std::move(table);
    ts.lazy_ = false;
    ts.pages_.reserve(pages.size());
    for (auto& page : pages) ts.pages_.push_back(std::make_unique<IndexedImage>(std::move(page)));
    ts.minimapPages_.resize(ts.pages_.size());
    return ts;
}

const IndexedImage* TileSet::pageSheet(int page) const {
    if (page < 0 || static_cast<size_t>(page) >= pages_.size()) return nullptr;
    if (!pages_[page]) {
        if (!lazy_) return nullptr;  // defensive: forTest currently never leaves a slot null
        const char* prefix = halfZoom_ ? (night_ ? "NHALF" : "HALF") : (night_ ? "NHEX" : "HEX");
        const std::string filename = prefix + std::to_string(page + 1) + ".LBM";
        pages_[page] = std::make_unique<IndexedImage>(loadLbm(paths_.picsDir() / filename));
    }
    return pages_[page].get();
}

const IndexedImage* TileSet::minimapPageSheet(int page) const {
    if (page < 0 || static_cast<size_t>(page) >= minimapPages_.size()) return nullptr;
    if (!minimapPages_[page]) {
        const IndexedImage* full = pageSheet(page);
        if (!full) return nullptr;
        minimapPages_[page] = std::make_unique<IndexedImage>(buildMinimapPage(*full));
    }
    return minimapPages_[page].get();
}

std::optional<CellRef> TileSet::cellForTileId(int tileId) const {
    const int row = table_.rowForId(tileId);
    if (row < 0) return std::nullopt;
    const TileInfoRow& r = table_.rows[row];
    const IndexedImage* sheet = pageSheet(r.page);
    if (!sheet) return std::nullopt;
    return gridCell(sheet, r.cellX, r.cellY, HexGeometry::width(halfZoom_), HexGeometry::height(halfZoom_));
}

std::optional<CellRef> TileSet::minimapCellForTileId(int tileId) const {
    const int row = table_.rowForId(tileId);
    if (row < 0) return std::nullopt;
    const TileInfoRow& r = table_.rows[row];
    const IndexedImage* sheet = minimapPageSheet(r.page);
    if (!sheet) return std::nullopt;
    return gridCell(sheet, r.cellX, r.cellY, kMinimapCellPx, kMinimapCellPx);
}

const std::array<Color, 256>& TileSet::sheetPalette() const {
    const IndexedImage* sheet = pageSheet(0);
    if (!sheet) throw std::runtime_error("TileSet::sheetPalette: page 0 unavailable");
    return sheet->palette;
}

}  // namespace cwg2
