#include "battle/map_renderer.h"

#include "battle/hex_geometry.h"
#include "render/blit.h"

namespace cwg2 {

namespace {

constexpr int kNoOverlay = 99999;   // .MHX list3 sentinel (mhx.md field 3)
constexpr int kNoLabel = 99999;     // .MHX field 9 sentinel (mhx.md, mlb.md)
constexpr int kModCellCount = 72;   // .MHX field 16 valid range [0, 72); 99999 = none

// render_DrawMapLabel (004b72f0): the hex's own screen position gets a fixed
// full-zoom +0xd (13px) vertical offset first, then BOTH the measure call
// (FUN_004b7440) and the actual blit (render_CopyPixelRectTransparent) draw
// at (x+3, y+3) on top of that — i.e. the final full-zoom origin is
// (hexX+3, hexY+13+3) = (hexX+3, hexY+16). The half-zoom variant (+3 instead
// of +13, same trailing +3,+3) is out of scope this stage.
constexpr int kLabelXOffset = 3;
constexpr int kLabelYOffset = 13 + 3;

}  // namespace

MapRenderer::MapRenderer(const TileSet& tiles, const ModifierCells& mods)
    : tiles_(&tiles), mods_(&mods) {}

void MapRenderer::renderTerrain(IndexedFramebuffer& fb, const Camera& cam, const BattleModel& model,
                                const FontAtlas* labelFont) const {
    const ScenarioMap& map = model.set.map;
    const int mapCols = map.info.xsize;
    const int mapRows = map.info.ysize;
    const VisibleHexRange range = cam.visibleHexRange(1);

    // render_ComposeMapWindow (0045d100) walks its hex rect COLUMN-MAJOR: the
    // outer loop steps the column (local_20), the inner loop the row
    // (local_c) — see both its bounding-box pass and its draw pass. Cells are
    // 70px wide on only a 53px column pitch, so neighbouring columns overlap
    // and draw order is visible; matching the original's column-major sweep
    // keeps that overlap resolving the same way (a later column's cells paint
    // over an earlier column's, never the reverse).
    //
    // Storage is also column-major (mhx.md field 0: index i -> column =
    // i/ysize, row = i%ysize, verified corpus-wide), so `col*mapRows + row`
    // below is the same indexing corpus_gamedata_test.cpp's orientation check
    // uses.
    //
    // NOT reproduced here: render_ComposeMapWindow's FUN_00451b50 per-hex
    // visibility gate (fog-of-war/reveal state) — Stage 5 has no gameplay
    // state yet (Stage 6), so every hex in the visible window renders
    // unconditionally, matching the "any scenario loads and renders" goal.
    for (int col = range.colLo; col <= range.colHi; ++col) {
        if (col < 0 || col >= mapCols) continue;
        for (int row = range.rowLo; row <= range.rowHi; ++row) {
            if (row < 0 || row >= mapRows) continue;
            const MapHex& hex = map.hexes[size_t(col) * size_t(mapRows) + size_t(row)];
            const ScreenXY pos = hexToScreen(cam, col, row);

            // Base tile (render_DrawMapHex 00442890, first render_DrawTileCell
            // call).
            if (const auto base = tiles_->cellForTileId(hex.tileId))
                blitImageRect(fb, *base->sheet, base->srcX, base->srcY, base->w, base->h, pos.x, pos.y,
                             /*colorKey0=*/true);

            // Up to 4 overlay tiles, file order, 99999 sentinel skipped
            // (list3; mhx.md field 3, code-pinned Stage 3 Task 20 as
            // unconditional stacked overlays). render_DrawMapHex special-
            // cases page-8 TerrFx-0x100 (water) overlay rows through
            // render_ComposeAnimTileCell (00442c70), blending two additional
            // lookup-table layers (DAT_005aafb4/DAT_005abaf4, indexed by an
            // unpinned per-row table) on top of the plain cell. That blend's
            // inputs are all load-time constants (page/cellX/cellY of the two
            // tiles involved) — no frame counter or other time-varying state
            // feeds it — so "animated" was always a misnomer for this path;
            // it is a static per-hex composite, and battlefield.md's ~10s
            // oracle watch confirms zero visible motion or palette cycling on
            // the battle screen. Reproducing the exact blend needs the two
            // unpinned lookup tables (a Task 13 fidelity-pass follow-up); this
            // draws the overlay as an ordinary cell in the meantime — the
            // documented simplification the plan's Task 7 step explicitly
            // allows ("if the static result is just 'draw the cell like any
            // other', say so in a comment and move on").
            for (const int overlayId : hex.list3) {
                if (overlayId == kNoOverlay) continue;
                if (const auto overlay = tiles_->cellForTileId(overlayId))
                    blitImageRect(fb, *overlay->sheet, overlay->srcX, overlay->srcY, overlay->w,
                                 overlay->h, pos.x, pos.y, /*colorKey0=*/true);
            }

            // Terrain-mod cell, drawn last in render_DrawMapHex's per-hex
            // sequence (after the overlay loop, before the hex-decoration
            // calls it also makes — unit/outline/flag layers are Task 9).
            // mhx.md field 16 (MapHex::u16 here; the code-correct rename to
            // terrModIdx is out of this task's assigned file list).
            if (hex.u16 >= 0 && hex.u16 < kModCellCount) {
                if (const auto mod = mods_->cellForIndex(hex.u16))
                    blitImageRect(fb, *mod->sheet, mod->srcX, mod->srcY, mod->w, mod->h, pos.x, pos.y,
                                 /*colorKey0=*/true);
            }
        }
    }

    // Map labels: a SEPARATE pass over the same window, not interleaved into
    // the per-hex terrain loop above. In the original, render_DrawMapHex
    // never calls render_DrawMapLabel at all — labels are drawn by
    // FUN_004b71f0, called once per frame from the post-scroll-blit step
    // (FUN_004505e0/FUN_004502d0) strictly AFTER the terrain sweep completes,
    // immediately before the frame presents. labelFont == nullptr (a screen
    // that hasn't attached a font yet) skips this pass entirely rather than
    // crashing.
    if (!labelFont) return;
    for (int col = range.colLo; col <= range.colHi; ++col) {
        if (col < 0 || col >= mapCols) continue;
        for (int row = range.rowLo; row <= range.rowHi; ++row) {
            if (row < 0 || row >= mapRows) continue;
            const MapHex& hex = map.hexes[size_t(col) * size_t(mapRows) + size_t(row)];
            if (hex.labelId == kNoLabel) continue;
            const std::string* text = model.set.labels.textForId(hex.labelId);
            if (!text || text->empty()) continue;
            const ScreenXY pos = hexToScreen(cam, col, row);
            // render_DrawMapLabel (004b72f0): draws at the hex's own screen
            // position plus the (+3, +16) full-zoom offset above.
            // battlefield.md observed gold text with a drop shadow; the
            // shard's ink table (DAT_005f2930) isn't pixel-verified yet, so
            // this draws a single preserve-ink pass — Task 13 adds the shadow
            // pass once the two ink indices are pinned against the oracle.
            labelFont->drawTextPreserve(fb, pos.x + kLabelXOffset, pos.y + kLabelYOffset, *text);
        }
    }
}

}  // namespace cwg2
