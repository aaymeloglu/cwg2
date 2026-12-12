#pragma once

#include <array>
#include <memory>
#include <optional>
#include <unordered_map>
#include <unordered_set>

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

struct MapReportPaint;

// Hex-outline selection chrome (blue at-rest / white selected friendly / red
// selected enemy — unitgfx.md gap 6) and the VP/objective flag marker (gap
// 5), both drawn in the original from an UNNAMED UI-overlay sheet
// (DAT_005f4e90, loaded by FUN_00454970) via sprite_PutSpriteClipped's
// variable-size sprite-record mechanism — not render_DrawTileCell's fixed
// grid every other CellRef source in this codebase uses. That sheet's source
// .lbm filename was never pinned (round-4 Item 3, re/notes/battlefield.md —
// checked every plausible candidate), but its PIXELS were: a live memory
// dump (round-5b, same doc) recovered the outline ring itself, a complete,
// clean 71x61 hollow gold/tan hexagon (`DAT_005f4e90`'s own registered rect,
// w/h = HexGeometry::kCellW/kCellH + 1 — one px larger than the ordinary
// unit-art cell, presumably to hug the hex's own edge). The port can't ship
// that gitignored dump as a runtime asset, so outline() now serves a
// PROCEDURALLY GENERATED ring instead (generate(), map_renderer.cpp) —
// traced from HexGeometry's own flat-top hex proportions (kXPitch/kCellW/
// kCellH are already a flat-top-hex-consistent set: kXPitch ≈ 3/4*kCellW,
// kCellH ≈ kCellW*sqrt(3)/2, the standard relations) and validated row-by-row
// against the recovered dump — see generate()'s own citation for the exact
// match rate. VP-flag art is UNCHANGED (still no sheet, still nullopt) —
// unrelated to this fix, its own .lbm gap is untouched.
class UnitChromeSet {
public:
    enum class Outline { kBlueAtRest, kWhiteSelected, kRedSelectedEnemy };

    // vpFlag()-only test seam (unchanged from before this task).
    static UnitChromeSet forTest(IndexedImage sheet);
    // outline()-only test seam: a caller-supplied ring sheet, laid out at
    // generate()'s own kOutlineCellW/H pitch (map_renderer.cpp) — used where
    // a test wants to control the exact ring pixels (e.g. proving draw
    // order) rather than exercising generate()'s real geometry.
    static UnitChromeSet forTestOutline(IndexedImage sheet);
    // The real, production ring art (Item 2): draws all three Outline states
    // into a small generated sheet, coloured via nearestIndex against
    // battlefield.md's directly-sampled oracle RGB triples (blue (0,0,245),
    // white (255,255,255), red (234,51,35) — see map_renderer.cpp's own
    // citation).
    static UnitChromeSet generate(const std::array<Color, 256>& palette);

    // Friendly at-rest (blue) / friendly selected (white) / enemy selected
    // (red) hex outline.
    std::optional<CellRef> outline(Outline kind) const;
    // VP/objective flag in the owning side's art. side in [0,2). Placeholder
    // layout: cellX = 3+side, cellY = 0. Still no source .lbm (unrelated gap,
    // untouched by Item 2) — always nullopt outside of forTest().
    std::optional<CellRef> vpFlag(int side) const;

private:
    std::unique_ptr<IndexedImage> sheet_;         // vpFlag only
    std::unique_ptr<IndexedImage> outlineSheet_;  // outline only (generate()/forTestOutline())
};

// The terrain compositor (Stage 5 Task 7): base tile -> up to 4 overlay tiles
// -> terrain-mod cell, then a separate map-label pass — matching the live
// draw chain's order (render_ComposeMapWindow 0045d100 -> render_DrawMapHex
// 00442890 -> FUN_004b71f0/render_DrawMapLabel 004b72f0; see map_renderer.cpp
// for the citation behind each ordering decision). The unit layer (Task 9,
// renderUnits) is the per-hex sequel: figure/counter -> org/leader marker ->
// stack pips -> dug-in marker -> hex-outline chrome, matching sprite_DrawUnit
// (004d9180)'s own sub-draw order — see map_renderer.cpp for the citation.
// Stage 6 playtest bug 9: identifies the one unit currently mid-move so
// renderUnits draws it at the hex it's sliding THROUGH (`hexId`) instead of
// its committed destination. `unitIdx` indexes model.state.units, same space
// renderUnits/drawOccupant already use. Owned by BattleScreen's MoveAnimation
// (battle_screen_input.h) and passed per-frame while a slide is in flight.
struct MoveAnimSprite {
    int unitIdx;
    int hexId;
    bool visible = true;
};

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
    //
    // `reachableHexes` (Stage 6 Task 8, gameplay.md §1's movement-range
    // shading): when non-null, every visible hex whose id is NOT a key of
    // this map gets MapBitsSet::moveRangeUnreachable()'s dither overlay
    // drawn UNDER the unit layer (matching FUN_004b7a40's "pre-unit hex
    // decoration" role, same as the VP flag below) -- the caller
    // (BattleScreen) owns computing/caching this set via rules::legalMoves
    // for whichever unit is selected (recomputed on selection change and
    // after each move, per the plan's own caching directive); nullptr means
    // "no unit selected on the current side" -- no shading drawn at all,
    // matching gameplay.md's "shading follows the selected unit of the
    // CURRENT side" scoping (hotseat: never shades for the side that isn't
    // acting).
    // `attackableHexes` (Stage 6 playtest bug 10): the enemy-occupied hexes
    // the selected unit can currently ATTACK (rules::planAttack). These are
    // excluded from the move-range shading so an attackable enemy renders
    // NORMALLY (visibly attackable), never greyed out — orders.md §3a: the
    // original's shade tile draws only where BOTH the "reached" (move-range)
    // flag AND the sibling attack/LOS flag (+0x24) read 0, so a hex in weapon
    // reach is unshaded even though it's not a legal move destination. nullptr
    // (or empty) means "no attack overlay" — every unreachable hex shades, the
    // pre-bug-10 behavior. Only consulted when `reachableHexes` is non-null
    // (shading is off entirely without a selected current-side unit anyway).
    // `showVpFlags` (Stage 6 Task 14, Display > "Show Victory Point
    // Locations" menu toggle): when false, the per-hex owned-side VP flag is
    // suppressed. Default true = the always-on Stage 6 Task 12 behavior every
    // other caller keeps. NOTE: this gates the CAPTURED-hex ownership flag the
    // port already draws, the closest existing VP rendering -- not an
    // all-objective-locations overlay (the original menu item's fuller intent,
    // which the port doesn't render yet); see battle_screen.cpp's own citation.
    // `animSprite` (Stage 6 playtest bug 9, gameplay.md §1 "Movement
    // animation: hex-by-hex slide (not instant)"): when non-null, the named
    // unit is NOT drawn at its committed BattleState hex — it is drawn at
    // `animSprite->hexId` instead (the hex it currently occupies mid-slide),
    // so a just-issued move visibly steps the sprite along its path rather
    // than teleporting to the destination. The move's STATE outcome is already
    // final at click time (gameplay.md §1 "commits immediately"); this is a
    // presentation-only replay driven by BattleScreen's MoveAnimation. nullptr
    // = no move in flight, every unit draws at its committed hex.
    // `indirectBlindHexes`: 00433150 mark 2 (an indirect weapon's in-range
    // no-LOS target, Line of Fire on): drawn with attackRangeIndirectBlind()
    // instead of being left unshaded. nullptr = no mark-2 hexes.
    // reports supplies the per-frame numeric report, including F11 value-mode art.
    void renderUnits(IndexedFramebuffer& fb, const Camera& cam, const BattleModel& model,
                     const std::unordered_map<int, int>* reachableHexes = nullptr,
                     const std::unordered_set<int>* attackableHexes = nullptr,
                     bool showVpFlags = true, const MoveAnimSprite* animSprite = nullptr,
                     const std::unordered_set<int>* indirectBlindHexes = nullptr,
                     const MapReportPaint* reports = nullptr) const;

private:
    // One occupant's full marker stack (figure/counter -> org marker ->
    // stack pips -> dug-in marker -> hex-outline chrome), matching
    // sprite_DrawUnit's (004d9180) per-unit sub-draw order — see
    // map_renderer.cpp for the citations behind each step. `occCount`/
    // `state` are the hex-level values renderUnits already computed (every
    // occupant of the same hex shares them); `pos` is the hex's own screen
    // origin every layer draws at unmodified. `classThresholds` (Wave 5 Task
    // G) is renderUnits' own once-per-frame classStrengthThreshold() result,
    // threaded through rather than recomputed per occupant.
    void drawOccupant(IndexedFramebuffer& fb, const BattleModel& model, int unitIdx, int occCount,
                      int state, ScreenXY pos, const std::unordered_map<int, int>& classThresholds) const;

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
