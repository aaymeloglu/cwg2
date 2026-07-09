#pragma once

#include <memory>
#include <optional>

#include "assets/indexed_image.h"
#include "battle/battle_model.h"
#include "battle/camera.h"
#include "battle/cell_ref.h"
#include "battle/hex_geometry.h"
#include "battle/map_bits.h"
#include "battle/modifier_cells.h"
#include "battle/tile_set.h"
#include "battle/unit_sprites.h"
#include "gamedata/spread.h"
#include "platform/framebuffer.h"
#include "ui/font_atlas.h"

namespace cwg2 {

// Hex-outline selection chrome (blue at-rest / white selected friendly / red
// selected enemy — unitgfx.md gap 6) and the VP/objective flag marker (gap
// 5), both drawn in the original from an UNNAMED UI-overlay sheet
// (DAT_005f4e90, loaded by FUN_00454970) via sprite_PutSpriteClipped's
// variable-size sprite-record mechanism — not render_DrawTileCell's fixed
// grid every other CellRef source in this codebase uses. Neither that
// sheet's source .lbm filename nor its real sprite-record geometry was
// pinned this task (flagged in Task 2 as a Task 13 fidelity-pass follow-up).
// This class is a deliberate placeholder: it exposes the same fixed
// HexGeometry::kCellW x kCellH grid shape as everything else purely so
// MapRenderer has something concrete to draw and test against today. Task 13
// replaces both the geometry and the load path once the real sheet is
// identified — the cell positions here are NOT pinned, only test-injectable
// (forTest); there is deliberately no load() yet.
class UnitChromeSet {
public:
    enum class Outline { kBlueAtRest, kWhiteSelected, kRedSelectedEnemy };

    static UnitChromeSet forTest(IndexedImage sheet);

    // Friendly at-rest (blue) / friendly selected (white) / enemy selected
    // (red) hex outline. Placeholder layout: cellX = 0/1/2, cellY = 0.
    std::optional<CellRef> outline(Outline kind) const;
    // VP/objective flag in the owning side's art. side in [0,2). Placeholder
    // layout: cellX = 3+side, cellY = 0.
    std::optional<CellRef> vpFlag(int side) const;

private:
    std::unique_ptr<IndexedImage> sheet_;
};

// The terrain compositor (Stage 5 Task 7): base tile -> up to 4 overlay tiles
// -> terrain-mod cell, then a separate map-label pass — matching the live
// draw chain's order (render_ComposeMapWindow 0045d100 -> render_DrawMapHex
// 00442890 -> FUN_004b71f0/render_DrawMapLabel 004b72f0; see map_renderer.cpp
// for the citation behind each ordering decision). The unit layer (Task 9,
// renderUnits) is the per-hex sequel: figure/counter -> org/leader marker ->
// stack pips -> dug-in marker -> hex-outline chrome, matching sprite_DrawUnit
// (004d9180)'s own sub-draw order — see map_renderer.cpp for the citation.
class MapRenderer {
public:
    // Every dependency is borrowed (must outlive the MapRenderer) — the
    // screen that owns them (BattleScreen, Task 10) must keep them alive for
    // exactly as long as it keeps this renderer, matching tiles/mods'
    // existing lifetime contract.
    MapRenderer(const TileSet& tiles, const ModifierCells& mods, const UnitSpriteSet& sprites,
               const MapBitsSet& mapBits, const UnitChromeSet& chrome, const SpreadTable& unitTypes);

    // Draws the terrain + label layers over the camera's visible hex window
    // (padded one cell each side, matching every other consumer of
    // Camera::visibleHexRange) into fb. labelFont may be null — labels are
    // then skipped rather than crashing (a screen that hasn't attached a font
    // yet still gets a valid terrain frame). Never throws: a hex whose
    // tileId/overlay id doesn't resolve in the TileSet is skipped, not fatal
    // — hand-edited scenarios are not corpus-guaranteed, and the corpus
    // itself proves this branch is dead weight for shipped data (see
    // corpus_battle_test.cpp).
    void renderTerrain(IndexedFramebuffer& fb, const Camera& cam, const BattleModel& model,
                       const FontAtlas* labelFont) const;

    // Draws the unit layer over the same visible hex window as renderTerrain
    // (call renderTerrain first — this does not draw terrain). Never throws:
    // a unit whose type doesn't resolve in the roster is skipped, the same
    // graceful-degradation contract as renderTerrain's tile lookups.
    void renderUnits(IndexedFramebuffer& fb, const Camera& cam, const BattleModel& model) const;

private:
    // One occupant's full marker stack (figure/counter -> org marker ->
    // stack pips -> dug-in marker -> hex-outline chrome), matching
    // sprite_DrawUnit's (004d9180) per-unit sub-draw order — see
    // map_renderer.cpp for the citations behind each step. `occCount`/
    // `state` are the hex-level values renderUnits already computed (every
    // occupant of the same hex shares them); `pos` is the hex's own screen
    // origin every layer draws at unmodified.
    void drawOccupant(IndexedFramebuffer& fb, const BattleModel& model, int unitIdx, int occCount,
                      int state, ScreenXY pos) const;

    const TileSet* tiles_;
    const ModifierCells* mods_;
    const UnitSpriteSet* sprites_;
    const MapBitsSet* mapBits_;
    const UnitChromeSet* chrome_;
    const SpreadTable* unitTypes_;

    // The 4 UNITTYPE.TXT column indices renderUnits reads per occupant per
    // frame, resolved once against unitTypes at construction (quality
    // review: SpreadTable::columnIndex linearly scans the header with
    // case-insensitive compares on every cellInt call — too hot a path for
    // that per unit per frame). -1 means the column wasn't found; renderUnits
    // degrades that to "can't resolve this decoration" rather than crashing,
    // the same tolerance a bad tileId gets in renderTerrain.
    int gfxIdCol_ = -1, unitClassCol_ = -1, stackCol_ = -1, sizesGateCol_ = -1;
};

}  // namespace cwg2
