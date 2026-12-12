#include "battle/map_renderer.h"
#include "battle/map_report_paint.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "assets/parse_util.h"
#include "battle/hex_geometry.h"
#include "gamedata/game_set.h"
#include "render/blit.h"
#include "render/palette.h"
#include "rules/battle_state.h"
#include "rules/movement.h"
#include "rules/combat_basics.h"  // effectiveStrength

namespace cwg2 {

namespace {

constexpr int kNoLabel = 99999;     // .MHX field 9 sentinel (mhx.md, mlb.md)
constexpr int kModCellCount = 72;   // .MHX field 16 valid range [0, 72); 99999 = none

// UnitRecord::raw index renderUnits still reads directly off the roster (not
// yet a typed UnitRecord column, and NOT mirrored onto BattleUnit -- it's
// static authored org-attachment data, not mutable battle state, so it stays
// a roster read via rosterIndex, Task 6's "display-only" bucket):
//  - 22 = attachedOrgId (udt.md field 22, fully pinned — just not promoted to
//    a typed roster.h column yet).
// dugInFlags (raw field 26) used to be read here too (a TENTATIVE candidate,
// see rules/battle_state.cpp's own citation on the same field) -- Task 6
// repointed this at BattleUnit::dugIn instead, since dug-in status IS mutable
// battle state; the column constant now lives only in battle_state.cpp.
constexpr size_t kAttachedOrgIdField = 22;

// render_DrawMapLabel (004b72f0): the hex's own screen position gets a fixed
// full-zoom +0xd (13px) vertical offset first, then BOTH the measure call
// (FUN_004b7440) and the actual blit (render_CopyPixelRectTransparent) draw
// at (x+3, y+3) on top of that — i.e. the final full-zoom origin is
// (hexX+3, hexY+13+3) = (hexX+3, hexY+16). The half-zoom variant (+3 instead
// of +13, same trailing +3,+3) is out of scope this stage.
constexpr int kLabelXOffset = 3;
constexpr int kLabelYOffset = 13 + 3;

void blit(IndexedFramebuffer& fb, const CellRef& cell, int x, int y) {
    blitImageRect(fb, *cell.sheet, cell.srcX, cell.srcY, cell.w, cell.h, x, y, /*colorKey0=*/true);
}

// findColumn/cellIntAt: promoted to gamedata/spread.h (Task 13) — a tolerant,
// non-throwing header lookup + cell read, originally local to this file
// (renderUnits' per-occupant hot path can't afford SpreadTable::cellInt's
// throw-on-miss), now shared with BattleScreen's org-priority unit scan.

// sprite_UnitStrengthTier (004d9880): gated on UNITTYPE.TXT's "3Sizes?"
// column (record +0x5c, spread.md) — 0 means the type has no tier art at
// all, always tier 0. When gated in, compares the unit's own strength
// against 1/3 and 2/3 of a PER-CLASS threshold (UNITTYPE.TXT's "class"
// column, record +0x2c, indexed into runtime table DAT_005073e0).
//
// POLARITY — CORRECTED (pass-5 Item 5, owner playtest bug: a defender that
// took casualties APPEARED to gain soldiers, 3 figures -> 5). The prior port
// (and unitgfx.md's Q2 label "tier 0/1/2 = full/reduced/low") had the tier
// polarity BACKWARDS. Reading the actual shard settles it: FUN_00475180
// (004d9880:14, drlsupp.c) returns a value directly proportional to the
// unit's current `strength` (men) — monotonically INCREASING with men — and
// sprite_UnitStrengthTier returns 0 when that value is LOW (iVar1 <= iVar2),
// 1 for the middle band, and 2 when it is HIGH (iVar1 > 2*iVar2). So the
// original maps LOW strength -> tier 0 and FULL strength -> tier 2, i.e. the
// tier index rises WITH strength; the sprite sheet's higher-tier column is
// the fuller figure group. unitgfx.md's "0 = full" label was an inverted
// paraphrase of this code. The port had inherited that inversion, so
// casualties (men down) pushed the tier UP toward 2, whose art is the MOST
// figures — exactly the owner's "casualties added men" report.
//
// DENOMINATOR — CORRECTED (Wave 5 Task G, owner playtest bug: the port drew
// the muzzle-flash sprite — strength-TIER-2's deployed-pose cell, baked into
// SOUTH/NORTH*.LBM's crew+flash art — for an UNDAMAGED but small-for-its-
// class artillery unit, where the original drew the plain no-flash cell).
// Root cause: this function used to compare `men` against 1/3 and 2/3 of the
// SAME unit's own `origMen` — so any undamaged unit (men==origMen) always
// landed at tier 2 no matter how small that unit actually is next to the
// rest of its class. The original's real denominator is CLASS-WIDE, not
// per-unit — see classStrengthThreshold() below (the DAT_005073e0[class]
// builder, FUN_004d9920) for the exact formula this now uses instead.
//
// NUMERATOR — CLOSED (issue #14, Stage 8 Task 5 Part B). Was the port's own
// raw `men`, kept only as a scope decision (Wave 5 Task G's own defect was
// denominator-only, numerator gap left separable). The original's real
// numerator is FUN_00475180's quality-adjusted composite (004d9880:14),
// already recovered and ported as gamedata::organizationStrength
// (combat.md "combat_DrlEffectiveStrength (00475180) IS gamedata::
// organizationStrength — exact match confirmed"). The original genuinely
// pairs that quality-adjusted numerator against THIS raw-men-scaled class
// threshold — an intentional asymmetric design, not a scale mismatch — so
// the caller now passes effectiveStrength(bu) (rules/combat_basics.h) as
// `strength` below, the same helper the combat math calls. Parameter renamed from
// `men` to `strength` since it's no longer literally the men count.
int strengthTier(int sizesGate, int strength, int classThreshold) {
    if (sizesGate == 0) return 0;
    // 004d9880:15-17: `classThreshold / 3` is truncating integer division,
    // and `twoThird` doubles THAT truncated value — not
    // `classThreshold * 2 / 3`, a different (larger-or-equal) number. At
    // strength==twoThird exactly, the original's own two `if`s both miss
    // (neither the `!= 0` guard nor the plain `<` fires) and the default
    // tier-0 return stands — a genuine decompiled quirk, reproduced here
    // rather than smoothed into a cleaner three-way split.
    const int oneThird = classThreshold / 3;
    const int twoThird = oneThird * 2;
    if (oneThird < strength && strength != twoThird && strength <= twoThird) return 1;
    if (twoThird < strength) return 2;
    return 0;
}

// FUN_004d9920 (re/export/decomp/004d9920_FUN_004d9920.c): builds the
// per-class threshold table strengthTier's caller divides by 3 (see
// strengthTier's own citation for context). For every unit in the scenario,
// in roster FILE order (this port's `units`, matching the original's
// `g_UnitDataTable` construction order — ALL units, not just on-board
// occupants, matching the original's unconditional `g_NumUnits` sweep: an
// off-board or pending-reinforcement unit still counts toward "the biggest
// unit of this class in the scenario"):
//
//   class = UNITTYPE.TXT[unit.unitTypeId].class          // record +0x2c
//   if threshold[class] < unit.men:                      // see the +0xbc
//     threshold[class] = round(unit.men * 0.8)            // note below
//
// `0.8` is `_DAT_004ea7e8`, raw-PE-verified this task (gamefiles/WIN95/
// Cwg2.exe, .data file offset 0xe91e8, IEEE754 double bytes
// `9a 99 99 99 99 99 e9 3f`; cross-checked against 6 already-pinned
// combat.md constants at their own file offsets via the identical
// RVA->file-offset PE section-table walk — 100.0/0.25/0.01/3.0/4.0/0.5, all
// 6 exact). The round is FUN_00475250 (combat_DrlRoundToInt, combat.md
// "Stage 6 Task 9b follow-up pass", disasm-verified round-half-away-from-
// zero — std::lround, the SAME helper gamedata::organizationStrength uses).
//
// This is a SEQUENTIAL running max, not "find the true max then scale
// once" — and those are NOT equivalent, because each comparison tests the
// ALREADY-SCALED threshold-so-far against the NEXT unit's RAW men, not
// against the running max itself. Since round(x*0.8) < x for any x>0, a
// later unit with FEWER men than an earlier one can still exceed the
// earlier unit's already-shrunk threshold and overwrite it with a SMALLER
// value than the true class max would give (e.g. a 100-men unit sets the
// threshold to round(100*0.8)=80; a later 90-men sibling of the same class
// then overwrites it to round(90*0.8)=72, even though 100 > 90).
// Order-dependent on roster file order — replicated literally below, not
// "corrected" to a simpler max-then-scale, since that would NOT match the
// decompiled behavior.
//
// Reads `men` (current, mutable strength), not `origMen` — the field this
// function actually loads is roster record `+0xbc`, which this project's
// own settled/dyntrace-corrected offset pin (battle_state.h's origMen/men
// citation; combat.md's "Dyntrace 2026-07-11") maps to `men`, not `origMen`
// (`+0xb8`) — the reverse of this task's own original brief, which assumed
// the OLDER, since-corrected offset reading. Numerically indistinguishable
// from `origMen` for a fresh scenario (men==origMen before any combat), so
// this only matters for a campaign-carryover scenario whose .UDT ships
// men < origMen at the very start — reading the literal `+0xbc` field is
// the one that matches the original there.
//
// Unresolved unit types / unresolved "class" cells are skipped (never
// invented), the same tolerance every other lookup in this file gets.
std::unordered_map<int, int> classStrengthThreshold(const std::vector<UnitRecord>& units,
                                                     const Roster& roster, const SpreadTable& unitTypes,
                                                     int classCol) {
    std::unordered_map<int, int> threshold;
    for (const UnitRecord& u : units) {
        const int typeIdx = roster.unitTypeIndex(u);
        if (typeIdx < 0) continue;
        const int cls = cellIntAt(unitTypes, typeIdx, classCol, -1);
        if (cls < 0) continue;
        int& slot = threshold[cls];  // value-initializes to 0 on first insert
        if (slot < u.men) slot = static_cast<int>(std::lround(u.men * 0.8));
    }
    return threshold;
}

// Hex-outline ring cell size — the round-5b memory dump's own registered
// rect for DAT_005f4e90 (map_renderer.h's own citation): w/h = kCellW/kCellH
// + 1, one px larger than the ordinary 70x60 unit-art cell.
constexpr int kOutlineCellW = HexGeometry::kCellW + 1;   // 71
constexpr int kOutlineCellH = HexGeometry::kCellH + 1;   // 61

// Procedural hex-ring generator (Item 2). HexGeometry's own constants are
// already a flat-top-hex-consistent set — kXPitch=53 ≈ 3/4*kCellW=52.5,
// kCellH=60 ≈ kCellW*sqrt(3)/2=60.6 — so the ring this draws is the SAME
// hexagon every other cell in this renderer is implicitly cut to, just
// stroked instead of filled. Traced as: two straight diagonal edges (one
// pixel per row, `left`/`right`) converging on the left/right points at
// `kRingSplitY`, plus a filled horizontal run on the flat top (`y=0`) and
// bottom (`y=kOutlineCellH-1`) edges — matches the recovered dump's own row
// structure exactly (a continuous top/bottom run, a lone pixel pair every
// other row). `kRingHalfWidth`/`kRingSplitY` are tuned to the ONE existing
// ground truth (the round-5b dump's 71x61 full-zoom ring,
// re/extracted/battle-sprites/hex_outline_fullzoom.png — gitignored, not
// runtime-loadable, but usable for THIS development-time comparison): a
// row-by-row diff against that dump with the geometrically "clean" values
// (half-width=71/4=17.75, split at the true center row (h-1)/2=30, each row
// interpolated linearly between the two and rounded half-up) gave 37/61
// rows exactly matching; these two integer-rounded values instead give
// 52/61 rows pixel-exact and the remaining 9 off by exactly 1px on both
// edges (never more) — visually indistinguishable at render scale, and the
// best fit found without curve-fitting further constants. Verified with a
// throwaway comparison script this session (not committed, same precedent
// as `compose_frame`/`dump_lbm`); battlefield.md records the match rate.
constexpr int kRingHalfWidth = 17;
constexpr int kRingSplitY = 31;

void drawHexRingCell(IndexedImage& img, int originX, uint8_t colorIndex) {
    for (int y = 0; y < kOutlineCellH; ++y) {
        double x;
        if (y <= kRingSplitY) {
            x = kRingHalfWidth * (1.0 - double(y) / kRingSplitY);
        } else {
            x = kRingHalfWidth * (double(y - kRingSplitY) / (kOutlineCellH - 1 - kRingSplitY));
        }
        const int left = static_cast<int>(std::floor(x + 0.5));
        const int right = (kOutlineCellW - 1) - left;
        if (y == 0 || y == kOutlineCellH - 1) {
            for (int px = left; px <= right; ++px) img.pixels[size_t(y) * img.width + (originX + px)] = colorIndex;
        } else {
            img.pixels[size_t(y) * img.width + (originX + left)] = colorIndex;
            img.pixels[size_t(y) * img.width + (originX + right)] = colorIndex;
        }
    }
}

}  // namespace

UnitChromeSet UnitChromeSet::forTest(IndexedImage sheet) {
    UnitChromeSet c;
    c.sheet_ = std::make_unique<IndexedImage>(std::move(sheet));
    return c;
}

UnitChromeSet UnitChromeSet::forTestOutline(IndexedImage sheet) {
    UnitChromeSet c;
    c.outlineSheet_ = std::make_unique<IndexedImage>(std::move(sheet));
    return c;
}

UnitChromeSet UnitChromeSet::generate(const std::array<Color, 256>& palette) {
    // Oracle-sampled RGB triples, battlefield.md: blue (0,0,245) — the
    // friendly at-rest outline, directly sampled off
    // 12-battle-open-turn-modal.png's Confederate units; white (255,255,255)
    // — the selected-friendly outline, sampled off
    // 13-battle-hud-selected-unit.png; red (234,51,35) — the "Camera
    // centring/pixel cross-check" section's minimap-dot measurement, the
    // only directly-measured saturated red anywhere in this doc, used here
    // on the (well-founded, not yet independently reproduced against a
    // selected-enemy-outline crop specifically) assumption that the game's
    // palette has one canonical "red" accent shared by both UI elements —
    // exactly how "blue" is already independently confirmed shared between
    // the minimap dot and the hex outline in that same section.
    static constexpr Color kBlue{0, 0, 245};
    static constexpr Color kWhite{255, 255, 255};
    static constexpr Color kRed{234, 51, 35};

    UnitChromeSet c;
    IndexedImage img;
    img.width = kOutlineCellW * 3;
    img.height = kOutlineCellH;
    img.pixels.assign(size_t(img.width) * size_t(img.height), 0);
    img.palette = palette;

    drawHexRingCell(img, 0 * kOutlineCellW, nearestIndex(palette, kBlue));
    drawHexRingCell(img, 1 * kOutlineCellW, nearestIndex(palette, kWhite));
    drawHexRingCell(img, 2 * kOutlineCellW, nearestIndex(palette, kRed));

    c.outlineSheet_ = std::make_unique<IndexedImage>(std::move(img));
    return c;
}

std::optional<CellRef> UnitChromeSet::outline(Outline kind) const {
    if (!outlineSheet_) return std::nullopt;
    const int cellX = kind == Outline::kBlueAtRest      ? 0
                     : kind == Outline::kWhiteSelected   ? 1
                                                          : 2;
    return CellRef{outlineSheet_.get(), cellX * kOutlineCellW, 0, kOutlineCellW, kOutlineCellH};
}

std::optional<CellRef> UnitChromeSet::vpFlag(int side) const {
    if (!sheet_ || side < 0 || side >= 2) return std::nullopt;
    return gridCell(sheet_.get(), 3 + side, 0, HexGeometry::kCellW, HexGeometry::kCellH);
}

MapRenderer::MapRenderer(const TileSet& tiles, const ModifierCells& mods, const UnitSpriteSet& sprites,
                         const MapBitsSet& mapBits, const UnitChromeSet& chrome,
                         const SpreadTable& unitTypes)
    : tiles_(&tiles),
      mods_(&mods),
      sprites_(&sprites),
      mapBits_(&mapBits),
      chrome_(&chrome),
      unitTypes_(&unitTypes),
      gfxIdCol_(findColumn(unitTypes, "Gfx id#")),
      unitClassCol_(findColumn(unitTypes, "class")),
      stackCol_(findColumn(unitTypes, "Stack")),
      sizesGateCol_(findColumn(unitTypes, "3Sizes?")) {}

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
    // 00451b50 tests viewport membership. Limited visibility hides troops, not terrain.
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
                if (overlayId == kNoOverlayId) continue;
                if (const auto overlay = tiles_->cellForTileId(overlayId))
                    blitImageRect(fb, *overlay->sheet, overlay->srcX, overlay->srcY, overlay->w,
                                 overlay->h, pos.x, pos.y, /*colorKey0=*/true);
            }

            // Terrain-mod cell, drawn last in render_DrawMapHex's per-hex
            // sequence (after the overlay loop, before the hex-decoration
            // calls it also makes — unit/outline/flag layers are Task 9).
            // mhx.md field 16 (MapHex::terrModIdx).
            if (hex.terrModIdx >= 0 && hex.terrModIdx < kModCellCount) {
                if (const auto mod = mods_->cellForIndex(hex.terrModIdx))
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

void MapRenderer::renderUnits(IndexedFramebuffer& fb, const Camera& cam, const BattleModel& model,
                              const std::unordered_map<int, int>* reachableHexes,
                              const std::unordered_set<int>* attackableHexes, bool showVpFlags,
                              const MoveAnimSprite* animSprite,
                              const std::unordered_set<int>* indirectBlindHexes,
                              const MapReportPaint* reports) const {
    const ScenarioMap& map = model.set.map;
    const int mapCols = map.info.xsize;
    const int mapRows = map.info.ysize;
    const VisibleHexRange range = cam.visibleHexRange(1);

    // Wave 5 Task G: the strength-tier denominator is CLASS-WIDE, not
    // per-unit (classStrengthThreshold's own citation) -- computed once per
    // frame here, not per occupant, since it's a scan of the WHOLE roster
    // (`set.roster.units` is immutable for the battle's lifetime, per
    // BattleModel's own "set stays immutable" doc, so this is a pure
    // function of data that never changes mid-battle; recomputing it once
    // per frame rather than caching costs one O(units) pass, negligible next
    // to the sprite blits this same frame already does).
    const std::unordered_map<int, int> classThresholds =
        classStrengthThreshold(model.set.roster.units, model.set.roster, *unitTypes_, unitClassCol_);

    const bool values = reports && reports->reports.active(MapReport::VictoryPoints);

    // Same column-major sweep as renderTerrain (render_ComposeMapWindow's
    // second, unit-drawing pass walks the identical col-outer/row-inner
    // loop as its first, terrain pass — 0045d100 lines 85-123).
    for (int col = range.colLo; col <= range.colHi; ++col) {
        if (col < 0 || col >= mapCols) continue;
        for (int row = range.rowLo; row <= range.rowHi; ++row) {
            if (row < 0 || row >= mapRows) continue;
            const ScreenXY pos = hexToScreen(cam, col, row);
            const int hexId = col * 100 + row;

            // 0045ae60 draws F11 backgrounds independently of Display's VP toggle.
            if (values) {
                const auto vp = model.state.vpPairAt(map, hexId);
                for (int side : {0, 1}) {
                    if (vp[side] == 0) continue;
                    if (auto cell = mapBits_->vpValueSide(side)) blit(fb, *cell, pos.x, pos.y);
                }
                const MapHex* hex = hexAt(map, hexId);
                if ((vp[0] || vp[1]) && hex && !isSupplyHex(*hex, 0) && !isSupplyHex(*hex, 1))
                    if (auto cell = mapBits_->vpValueOwner(model.state.ownerAt(hexId)))
                        blit(fb, *cell, pos.x, pos.y);
            }

            // Movement-range shading (Stage 6 Task 8, gameplay.md §1):
            // drawn BEFORE the VP flag/unit layers below (matching
            // FUN_004b7a40's own "pre-unit hex decoration" ordering) so
            // units and the flag marker still show through/over it, the
            // same way the original layers unit art over the terrain
            // sweep. Every visible hex NOT a key of `reachableHexes` gets
            // the dither overlay -- see map_renderer.h's own citation for
            // why the set itself is the CALLER's job, not recomputed here.
            //
            // FIDELITY GAP, honestly flagged (spec-review fix round): this
            // `blit` draws the tile fully OPAQUE; the oracle capture
            // (31-move-range-shading.png) shows a TRANSLUCENT dither, the
            // terrain still faintly visible underneath. A bounded look at
            // the real draw path (render_DrawTileCell 00443730 ->
            // render_CopyPixelRectTransparent 004437d0 -> the unnamed
            // FUN_00443a00, re/export/decomp) shows the shared ink-table
            // argument (this file's own label-drawing comment already
            // flagged DAT_005f2930 as "isn't pixel-verified yet") threading
            // three call levels deep into a function this pass never named
            // or traced -- porting the real blend needs THAT function's own
            // pixel-level semantics (remap table vs. genuine alpha/dither),
            // not just its address, which is past what one bounded look
            // can responsibly resolve. Solid-opaque stays as the honest
            // placeholder; Task 15's fidelity pass should trace
            // FUN_00443a00 before attempting the real translucent blend.
            //
            // ATTACKABLE-ENEMY EXCLUSION (Stage 6 playtest bug 10): a hex the
            // selected unit can attack is NOT shaded, even though it's never a
            // legal MOVE destination (enemy-occupied hexes are hard-blocked in
            // legalMoves' flood, so they'd otherwise always shade). orders.md
            // §3a: the original's shade tile draws only where the "reached"
            // flag AND the sibling attack/LOS flag (+0x24) BOTH read 0 — so an
            // enemy in weapon reach stays unshaded and reads as attackable, not
            // greyed. `attackableHexes` is the caller's planAttack-derived
            // set (BattleScreenInput, recomputed with the move range).
            if (reachableHexes && reachableHexes->find(hexId) == reachableHexes->end()) {
                const bool attackable = attackableHexes && attackableHexes->count(hexId);
                if (!attackable) {
                    if (const auto shade = mapBits_->moveRangeUnreachable()) blit(fb, *shade, pos.x, pos.y);
                } else if (indirectBlindHexes && indirectBlindHexes->count(hexId)) {
                    // 004b7a40 LAB_004b7be7: mark 2 -> DAT_005a8da0 (P-13).
                    if (const auto blind = mapBits_->attackRangeIndirectBlind()) blit(fb, *blind, pos.x, pos.y);
                }
            }

            // VP/objective flag (0045ae60 / 0045b110, FUN_004b7a40's "pre-unit
            // hex decoration", drawn before the unit loop). A supply hex
            // (.MHX field 18 set for either side, 45ae8d / 45ae98) draws the
            // supply icon instead and never a flag; otherwise a hex with a VP
            // value for either side (field 8) draws the flag of its owner byte
            // (plain mode: owner read at 45b07b; owner 0, 1, 2 = unowned draw
            // 005acee0 / 0058f190 / 005a8bb0 at 45b0a4 / 45b0c8 / 45b0ec;
            // 45afd2 is the value mode's read). The
            // writer polarity (the owner is the side that last stepped in,
            // 0045c1e0) is Stage 6 Task 12's. vpFlag has no production sheet,
            // and neither the unowned sprite (005a8bb0) nor the supply icon has
            // art here: those draw nothing. re/export/stage29-evidence/pins-77.md R1.
            if (showVpFlags && !values) {
                const MapHex* hex = hexAt(map, hexId);
                const bool supply = hex && (isSupplyHex(*hex, 0) || isSupplyHex(*hex, 1));
                // The cell's live list8 (melee and drift change it; a melee-created hex gains its flag).
                const std::array<int, 2> vp = model.state.vpPairAt(hex, hexId);
                const bool objective = vp[0] != 0 || vp[1] != 0;
                if (!supply && objective)
                    if (const auto flag = chrome_->vpFlag(model.state.ownerAt(hexId))) blit(fb, *flag, pos.x, pos.y);
            }

            // Occupants: BattleState's own hex index (Task 6 -- previously
            // game_set.h's Placement, the load-time-only view). Drawn in
            // the cell's list order: moves append, an Engineer's move swaps
            // to the front (0045d430), re-places sort by roster.
            const std::vector<int>& occupants = model.state.unitsAt(hexId);
            const int occCount = static_cast<int>(occupants.size());
            // state_CountHexUnitMatches (004dce70) just counts this hex's
            // occupants — for every unit this renderer draws (arrivalTurn==0,
            // i.e. `placementGate < 1`, per Placement's own doc), sprite_
            // DrawUnit always takes this branch over state_
            // CountPlacementGateMatches's reinforcement-preview path — so the
            // cell selector's "state" bit is exactly "is this hex stacked".
            const int state = (occCount == 2) ? 1 : 0;

            for (const int unitIdx : occupants) {
                // Stage 6 playtest bug 9: the mid-move unit is drawn at its
                // slide hex below, not at its committed BattleState hex — skip
                // it here so it doesn't ALSO paint at the destination it has
                // already (state-wise) reached while the animation replays.
                if (animSprite && unitIdx == animSprite->unitIdx) continue;
                if (!model.state.unitVisible(unitIdx)) continue;
                drawOccupant(fb, model, unitIdx, occCount, state, pos, classThresholds);
            }

            // Stage 6 playtest bug 9: paint the sliding unit at the hex it's
            // currently passing through. computeMovePath never routes through
            // an occupied hex (movement.cpp's stacking gate blocks it), so a
            // transit hex is empty — draw the unit alone (occCount 1 / state 0,
            // no stack pip), the brisk single-figure step the original shows.
            if (animSprite && animSprite->visible && hexId == animSprite->hexId)
                drawOccupant(fb, model, animSprite->unitIdx, 1, 0, pos, classThresholds);

            if (reports) reports->draw(fb, model, hexId, pos, cam.contentTopY());
        }
    }
}

void MapRenderer::drawOccupant(IndexedFramebuffer& fb, const BattleModel& model, int unitIdx,
                               int occCount, int state, ScreenXY pos,
                               const std::unordered_map<int, int>& classThresholds) const {
    // `unitIdx` indexes model.state.units (Task 6) -- position/men/side/stat
    // fields read off the BattleUnit; `u` (the roster record it was built
    // from, via rosterIndex) stays for display-only/authored-only reads
    // (attachedOrgId below has no BattleUnit mirror -- it's static org
    // structure, not mutable battle state).
    const BattleUnit& bu = model.state.units[size_t(unitIdx)];
    const UnitRecord* u = unitRecordOf(bu, model.set.roster);
    const int typeIdx = bu.unitTypeIdx;
    // -1 = unresolved type (bad mod data): skip decoration, never crash —
    // the same tolerance renderTerrain's tile lookups use.
    if (typeIdx < 0) return;

    // "Gfx id#" (col 5, record +0x38) selects the sprite sheet cell
    // (sprite_SelectUnitCell 004d9740:18); "class" (col 2, record +0x2c) is
    // a DIFFERENT column the figure-forcing condition below reads
    // (004d9180:49) — conflating the two was Task 9's original bug (spec
    // review round 1): a unit's Gfx id# and class are independent UNITTYPE
    // columns (e.g. Heavy Arty is Gfx id#=0xb/class=9; Scout is Gfx id#=0xc/
    // class=6), so testing the wrong one force-figures/doesn't force-figure
    // the wrong units entirely. Distinct variable names here so the two
    // reads can't be conflated again. -1 fallback for both (not 0): a
    // genuinely unresolved column must not spuriously coincide with a real
    // gfxClass 0 or class 0 — UnitSpriteSet::cell() already rejects a
    // negative gfxClass, and -1 can't equal 0xb/0xc below either.
    const int gfxId = cellIntAt(*unitTypes_, typeIdx, gfxIdCol_, -1);
    const int unitClass = cellIntAt(*unitTypes_, typeIdx, unitClassCol_, -1);
    const bool selected = model.selectedUnit && *model.selectedUnit == unitIdx;

    // sprite_DrawUnit (004d9180) lines 47-50: figure branch when selected,
    // OR daytime (turn-schedule slot isn't night: model.night, the live art
    // flag BattleScreen keeps per turn, #146), OR the hex is stacked,
    // OR class is 0xb/0xc — the naval ships (Frigate=0xb, Gunboat/Mortar
    // Gunboat=0xc per the "class" column; their Gfx id#s are 0xa/8/9
    // respectively, a different column entirely). unitgfx.md's original
    // "naval = Gfx id# 8/9/0xa" statement is correct for CELL SELECTION
    // (sprites_->cell below) but was wrongly applied to this condition in
    // Task 9's first pass — corrected per spec review.
    const bool figureBranch =
        selected || !model.night || occCount == 2 || unitClass == 0xb || unitClass == 0xc;

    std::optional<CellRef> mainCell;
    if (figureBranch) {
        // facing/tier: RESOLVED (issue #13, Stage 8 Task 5 A1/A2; forced
        // tier0 pin added Stage 10 Task 12b). `sprite_SelectUnitCell`
        // (004d9740:33-41) has ONE atomic branch for a routed unit: when
        // `unk_0xa4+8==2` it sets facing=2 AND subframe/tier=0 TOGETHER and
        // RETURNS EARLY -- it never calls `sprite_UnitStrengthTier` at all
        // for a routed unit, so a routed unit's live strength tier plays no
        // part in cell selection. `unk_0xa4+8` IS `BattleUnit::outcomeCode`
        // (roster +0xac): `unk_0xa4` is Ghidra's name for the field starting
        // at raw record offset +0xa4, so +8 more lands at the SAME +0xac
        // combat.cpp's severity call already reads (cross-documented at
        // combat.md:2262/ai.md:1061). The non-routed path reads
        // `unk_0x9c+0x14`, which IS `BattleUnit::formation` (orders.md §3b).
        // facing==3 (a broken-gun pose per unitgfx.md) is dead content in
        // the original (no writer produces it) -- document-only, never
        // emitted here.
        //
        // The forced tier0 is not cosmetic: every shipped sheet
        // (NORTH1/SOUTH1.LBM et al, Stage 10 Task 12b recon) populates
        // facing2/tier0 with the running/scattering rout pose but leaves
        // facing2/tier1 as a CASUALTY sprite and facing2/tier2 fully BLANK
        // (loader gate 004d8c30:138-142 never extracts facing==2
        // subframe>0 pixels for any class, either side) -- so computing the
        // live tier for a routed unit, as this code used to do, drew a
        // corpse or literally nothing for any routed unit that hadn't
        // already been ground down to tier0.
        int facing;
        int tier;
        if (isRouted(bu)) {
            facing = 2;
            tier = 0;
        } else {
            facing = bu.formation;
            const int sizesGate = cellIntAt(*unitTypes_, typeIdx, sizesGateCol_, 0);
            // classThresholds has no entry for a class no unit in the WHOLE
            // scenario resolved to -- can't happen for THIS unit's own class
            // (it's a member of the scenario itself, so it fed the same scan),
            // but the 0 fallback keeps this a graceful "-> tier 0" rather than a
            // crash if unitClass itself is the -1 "unresolved" sentinel.
            const auto thresholdIt = classThresholds.find(unitClass);
            const int classThreshold = thresholdIt != classThresholds.end() ? thresholdIt->second : 0;
            // effectiveStrength (00475180) is the SAME quality-adjusted
            // composite the combat math uses on CURRENT men (issue #14). BattleUnit
            // carries stat7/stat8 live (combat.cpp mutates them as morale
            // refreshes per-attack), so a unit's tier now moves with attrition,
            // not just casualties to `men` alone.
            const int strength = effectiveStrength(bu);
            tier = strengthTier(sizesGate, strength, classThreshold);
        }
        mainCell = sprites_->cell(gfxId, bu.side, state, facing, tier);
    } else {
        mainCell = mapBits_->counter(bu.side);
    }
    if (mainCell) blit(fb, *mainCell, pos.x, pos.y);

    // Stack-position slot (UNITTYPE.TXT "Stack" column, record +0x34 —
    // spread.md's header-name find this task pins as col 4, between the
    // already-pinned "class"/+0x2c and "Gfx id#"/+0x38 columns) used by the
    // org/dug-in markers only on a stacked hex; 0 otherwise (matches
    // 004d9180's `local_1c` gating on `hex.unitOccupancy==2`).
    const int stackPos = (occCount == 2) ? cellIntAt(*unitTypes_, typeIdx, stackCol_, 0) : 0;

    const int attachedOrgId = u ? rawIntAt(u->raw, kAttachedOrgIdField, kNoneId) : kNoneId;
    // 004d9180:74-77 gates the actual org-marker DRAW (not just the >=99999
    // attachment check above) on `unit.side == g_CampaignSideFlag || <this
    // unit's attached org's leader is assigned>`. Stage 5 Task 9 had no
    // BattleModel equivalent for either half and dropped the gate entirely
    // (every attached-org unit got a marker regardless of side). EMPIRICALLY
    // PINNED this session (live Wine oracle, playing Union: org corner-stars
    // drew ONLY on Union's own officer'd units; enemy-side units never showed
    // one; re/oracle/29-oracle-union-own-star-selected.png) — the simple half
    // of the gate, `unit.side == g_CampaignSideFlag`, IS what's live here.
    // Stage 6 Task 7: `g_CampaignSideFlag`'s real analog is
    // `model.state.currentSide` (the side ACTING right now), not
    // `model.playerSide` (the human's originally-picked army) — in hotseat,
    // "your own officer'd units" means whoever's half is live, and both
    // halves are human, so this gate must follow turn handover the same way
    // the strip/panels do (the plan's "Stage 5 leftovers... org-star gate
    // uses model.playerSide as the 'current player' proxy" item). The
    // leader-assigned fallback half stays unmodeled (still no roster.h
    // "assigned" bit) — an enemy unit whose org leader is otherwise known
    // assigned would, per the shard, ALSO show a marker; never observed this
    // session (every enemy unit selected/hovered stayed marker-free), so
    // dropping that half is a validated simplification, not a guess.
    if (attachedOrgId != kNoneId && bu.side == model.state.currentSide) {
        // Selected-unit (big-star) variant (g_UnitOrgMarkerSelected) is NOT
        // what the oracle shows: oracle 29 selects an org-attached own unit
        // and the SAME small corner star draws, unchanged in size —
        // selecting never swaps to the big variant (also confirmed live: no
        // star ever grows on select, and none appear after a move/attack
        // order either). Always the plain per-side/stack-position cell here.
        //
        // TRIGGER — PINNED, CORRECTLY UNWIRED (orders.md §7, Stage 6 Task 2/
        // 11, corrects the earlier "unpinned" framing): the big-star draw
        // gates on `DAT_004ffa08`, the leader-reassignment UI mode flag
        // ('C'/drag-a-leader-onto-a-unit — `map_bits.h`'s own
        // `orgMarkerSelected()` citation has the full trace). Stage 6's
        // order scope has no leader-reassignment gesture, so `orgCell`
        // below is the ONLY variant this stage ever needs to draw — this is
        // a closed, confirmed reading, not an open gap.
        if (const auto orgCell = mapBits_->orgMarker(bu.side, stackPos)) blit(fb, *orgCell, pos.x, pos.y);
    }

    // Stack-size pips (004d9180:111-128): a TOP-LEVEL check, sibling to —
    // NOT nested inside — the attachedOrgId!=99999 block above (confirmed
    // re-reading the shard for spec review: `local_18->unk_0xc0+0xc` is
    // read and tested unconditionally at line 112-113, after the org-marker
    // `if` already closed at line 110).
    //
    // NOT DRAWN (Stage 6 playtest bug 6, oracle-grounded reversal of the
    // Stage 5 "always draw when stacked" simplification): the original's draw
    // gates on `DAT_004f2e24 != 0`, a "show stack pips" DISPLAY TOGGLE, AND on
    // the unit's org-unit-count field (`unk_0xc0+0xc != 0`). The prior port
    // dropped BOTH gates and drew a pip per occupant on every stacked hex —
    // but MAPBITS' pip cell (g_UnitStackPipsFull) is a grey smoke/burst puff,
    // so a stacked hex spuriously grew one such "fired-upon"-looking puff per
    // unit (owner playtest report; reproduced via `--select 61,36 --move
    // 61,35` on BULL1). The stacked-hex ORACLE (re/oracle/18-battle-stacked-
    // hex.png) is the ground truth: a real 3-unit stack renders as the units'
    // own figures ONLY (two infantry + a cannon) with NO pip overlay — i.e.
    // `DAT_004f2e24` is OFF in normal play. The port models no display-option
    // state, so the faithful default is the observed one: don't draw pips.
    // MapBitsSet::stackPip stays (unit-tested, ready for a future Display
    // menu toggle) — this just stops calling it unconditionally. (`stackPos`
    // is still read by the dug-in marker below and the org marker above.)

    if (bu.dugIn) {
        if (const auto dug = mapBits_->dugInMarker(bu.side, stackPos)) blit(fb, *dug, pos.x, pos.y);
    }

    // Hex-outline chrome, drawn last (render_DrawUnitOutline is
    // sprite_DrawUnit's final call). The original splits blue/white
    // (render_DrawUnitOutline, friendly only) from red (a separate
    // render_RedrawHexUnits call site) across two functions with different
    // gating (order-phase state Stage 5 doesn't model yet); consolidated
    // here into battlefield.md's observed rule directly: friendly
    // unselected -> blue, friendly selected -> white, enemy selected ->
    // red, enemy unselected -> none. "Friendly" is model.state.currentSide
    // (Stage 6 Task 7, same currentSide-vs-playerSide fix as the org-star
    // gate just above): the side that can currently issue orders, not the
    // human's originally-picked army -- during Union's half a Confederate
    // unit reads as the enemy for outline purposes even if the human picked
    // Confederate at select.
    //
    // BLUE at-rest = a HAS-MOVEMENT-REMAINING indicator (pass-5 Item 1, owner:
    // "units without movement shouldn't have a blue box"). PINNED in
    // render_DrawUnitOutline (004b9990:19): the draw is gated on
    // `cVar1 == -1 || 0 < *(unit.unk_0x9c + 4)` — cVar1 is -1 only for the
    // SELECTED unit (the white outline, drawn unconditionally), while the
    // unselected (blue, -4) outline additionally requires `unk_0x9c+4 > 0`.
    // `unk_0x9c+4` == absolute +0xa0 == the current MP pool (combat.md:1461
    // pins `+0x9c+4 == +0xa0`; combat.md:486 pins +0xa0 == current MP, .UDT
    // col 15, dyntrace-confirmed 18->8 after a 7-hex move) == `bu.mp`
    // (battle_state.h). So: selected friendly -> white always;
    // unselected friendly -> blue ONLY while it can still move (mp > 0); a unit
    // that spent all its MP (moved out, or attacked -- pass-5 zeroes MP on
    // attack) loses its blue box, matching the owner. Red selected-enemy is the
    // separate render_RedrawHexUnits path, unchanged.
    std::optional<UnitChromeSet::Outline> outlineKind;
    if (bu.side == model.state.currentSide) {
        if (selected)
            outlineKind = UnitChromeSet::Outline::kWhiteSelected;
        else if (bu.mp > 0)
            outlineKind = UnitChromeSet::Outline::kBlueAtRest;
    } else if (selected) {
        outlineKind = UnitChromeSet::Outline::kRedSelectedEnemy;
    }
    if (outlineKind) {
        if (const auto o = chrome_->outline(*outlineKind)) blit(fb, *o, pos.x, pos.y);
    }
}

}  // namespace cwg2
