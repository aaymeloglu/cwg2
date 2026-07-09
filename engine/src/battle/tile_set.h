#pragma once

#include <array>
#include <memory>
#include <optional>
#include <vector>

#include "assets/indexed_image.h"
#include "battle/cell_ref.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/tileinfo.h"

namespace cwg2 {

// Terrain hex cells: hex{1..18}.lbm (nhex at night) cut on the fixed 9x8 grid
// of 70x60 cells; a TILEINFO row addresses cell (page, X, Y) -> pixel rect
// (70*X, 60*Y) (docs/formats/tileinfo.md). We keep decoded sheets and blit
// sub-rects — the original's extract-then-free (render_ExtractTileSprite
// 004422c0) was a memory optimization with identical pixel output.
class TileSet {
public:
    // Lazy: a page's sheet is decoded on first use. night selects the nhex
    // family (turn-schedule night flag; docs/formats/tileinfo.md).
    static TileSet load(const GameDataPaths& paths, const TileInfoTable& table, bool night);
    static TileSet forTest(TileInfoTable table, std::vector<IndexedImage> pages);

    std::optional<CellRef> cellForTileId(int tileId);
    // Page 0's CMAP, for palette verification only (the battle master palette
    // source is pinned in Task 10).
    const std::array<Color, 256>& sheetPalette();

private:
    // Ships 18 pages (1..18); forTest may supply fewer — every lookup bounds-
    // checks against pages_.size(), not this constant.
    static constexpr int kShippedPageCount = 18;

    const IndexedImage* pageSheet(int page);

    TileInfoTable table_;
    GameDataPaths paths_;
    bool night_ = false;
    bool lazy_ = false;  // load(): pages_ entries decode on first pageSheet() call
    std::vector<std::unique_ptr<IndexedImage>> pages_;  // index = page, null until loaded
};

}  // namespace cwg2
