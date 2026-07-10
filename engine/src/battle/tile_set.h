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

    // Resolving a cell is a read of (possibly cached) sheet data; the lazy
    // decode is a cache-fill implementation detail, so these are const —
    // callers (Task 7's MapRenderer) hold a `const TileSet&`.
    std::optional<CellRef> cellForTileId(int tileId) const;

    // The minimap's own THIRD, much-smaller cell size (battlefield.md
    // "Minimap per-hex color source" pin, Stage 5 road-connectivity
    // investigation): FUN_00431da0 (the minimap repaint builder) addresses a
    // SEPARATELY pre-extracted cell table (DAT_005f5730) at the minimap's
    // 3px/hex pitch via the identical (page*9+cellX)*8+cellY cell-index
    // formula tileinfo.md documents for the full (70x60, g_TileCellsFull) and
    // half (35x30, g_TileCellsHalf) tiers -- i.e. the original builds a real
    // THIRD extraction at load time, not a runtime scale of cellForTileId's
    // own rect. This port lazily builds the equivalent per page, on first
    // request: a plain nearest-sample downsample of the already-decoded full
    // page sheet (a palette-INDEXED image can't average indices meaningfully,
    // so nearest-center-pixel is the natural equivalent of
    // render_ExtractTileSprite's own extraction for a tier this small --
    // battlefield.md's own "sampling each cell's center pixel" judgment
    // call). Same tileId -> (page,cellX,cellY) resolution as cellForTileId
    // (table_.rowForId), so this covers BOTH base tiles and overlay tiles
    // (MapRenderer's renderTerrain routes both through cellForTileId today) --
    // the pin's own FUN_00431da0 walk draws exactly those two per hex (base,
    // then up to 4 overlays) and nothing else; terrain-MOD cells (a separate
    // render_DrawMapHex call, ModifierCells in this port) are NOT part of
    // that walk, so they get no minimap tier.
    static constexpr int kMinimapCellPx = 3;
    std::optional<CellRef> minimapCellForTileId(int tileId) const;

    // Page 0's CMAP, for palette verification only (the battle master palette
    // source is pinned in Task 10). Throws std::runtime_error if page 0 isn't
    // loaded/loadable — unreachable in production (loadLbm throws first);
    // only reachable via test misuse (forTest with no page 0), which should
    // fail loudly rather than hand back a silent all-black palette.
    const std::array<Color, 256>& sheetPalette() const;

    // The parsed TILEINFO.TXT rows this TileSet resolves cells against --
    // exposed so callers that need per-hex terrain-CLASS data (TerrFx), not
    // just cell art, can read it without re-loading/re-parsing the same file
    // (Round-3 Item 2: battle_hud.cpp's unit-panel terrain-thumbnail lookup).
    const TileInfoTable& infoTable() const { return table_; }

private:
    // Ships 18 pages (1..18); forTest may supply fewer — every lookup bounds-
    // checks against pages_.size(), not this constant.
    static constexpr int kShippedPageCount = 18;

    const IndexedImage* pageSheet(int page) const;
    const IndexedImage* minimapPageSheet(int page) const;

    TileInfoTable table_;
    GameDataPaths paths_;
    bool night_ = false;
    bool lazy_ = false;  // load(): pages_ entries decode on first pageSheet() call
    // Mutable: pageSheet() fills a slot on first use even through a const
    // TileSet — the decoded pointer's identity never changes once cached.
    mutable std::vector<std::unique_ptr<IndexedImage>> pages_;  // index = page, null until loaded
    // Same lazy-fill-through-const pattern as pages_ above; built FROM the
    // matching pages_ entry (minimapPageSheet decodes the full page first if
    // needed), so it never outgrows pages_'s own size.
    mutable std::vector<std::unique_ptr<IndexedImage>> minimapPages_;
};

}  // namespace cwg2
