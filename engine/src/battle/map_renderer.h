#pragma once

#include "battle/battle_model.h"
#include "battle/camera.h"
#include "battle/modifier_cells.h"
#include "battle/tile_set.h"
#include "platform/framebuffer.h"
#include "ui/font_atlas.h"

namespace cwg2 {

// The terrain compositor (Stage 5 Task 7): base tile -> up to 4 overlay tiles
// -> terrain-mod cell, then a separate map-label pass — matching the live
// draw chain's order (render_ComposeMapWindow 0045d100 -> render_DrawMapHex
// 00442890 -> FUN_004b71f0/render_DrawMapLabel 004b72f0; see map_renderer.cpp
// for the citation behind each ordering decision). The unit layer is Task 9.
class MapRenderer {
public:
    // tiles/mods are borrowed (must outlive the MapRenderer) — the screen that
    // owns them (BattleScreen, Task 10) must keep them alive for exactly as
    // long as it keeps this renderer.
    MapRenderer(const TileSet& tiles, const ModifierCells& mods);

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

private:
    const TileSet* tiles_;
    const ModifierCells* mods_;
};

}  // namespace cwg2
