#include "shell/screens/battle_hud.h"

#include <algorithm>
#include <cassert>
#include <cctype>
#include <cmath>
#include <iterator>
#include <stdexcept>

#include "assets/lbm.h"
#include "battle/hex_geometry.h"
#include "gamedata/roster.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "render/blit.h"
#include "rules/ai_planner.h"
#include "rules/combat.h"
#include "rules/fire_estimate.h"
#include "rules/movement.h"  // terrainEffectSum
#include "rules/orders.h"  // restDigInCap
#include "rules/turn.h"
#include "shell/prefs.h"  // rulesDifficulty
#include "shell/screens/select_common.h"
#include "ui/font_atlas.h"
#include "ui/leader_portrait.h"

namespace cwg2 {

// combat_DrlEffectiveStrength (00475180) on the current, casualty-adjusted men
// (battle_hud_test.cpp's scripted-casualty test).
int displayedStrength(const BattleUnit& u) { return effectiveStrength(u); }

// See battle_hud.h's own citation for the full 00417bc0 ladder this ports.
UnitPanelMode selectedUnitMode(const BattleState& state, int unitIdx, const SpreadTable& unitTypes) {
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size()) return UnitPanelMode::kNone;
    const BattleUnit& unit = state.units[size_t(unitIdx)];

    if (isRouted(unit))
        return unit.mp >= unitFullMp(unit, unitTypes) ? UnitPanelMode::kRally : UnitPanelMode::kNone;

    if (unit.mp < 2) return UnitPanelMode::kNone;
    const int chargeCol = findColumn(unitTypes, "Charge?");
    if (cellIntAt(unitTypes, unit.unitTypeIdx, chargeCol, 0) == 0) return UnitPanelMode::kNone;
    const int cls = unitClassOf(unit, unitTypes);
    if (!(cls == 1 || cls == 5 || unit.formation == 1)) return UnitPanelMode::kNone;

    // The enemy-count radius gate applies ONLY for class 1/5 -- "radius is 0
    // for neither of those" (the pin's own reading): a unit reaching this
    // rung via the bare `formation==1` arm (neither class 1 nor 5) has no
    // radius to fail, so it skips this gate entirely rather than probing
    // countEnemiesWithinRange with a meaningless radius.
    if (cls == 1) {
        if (countEnemiesWithinRange(state, unitIdx, unit.hexId, 2) < 1) return UnitPanelMode::kNone;
    } else if (cls == 5) {
        if (countEnemiesWithinRange(state, unitIdx, unit.hexId, 4) < 1) return UnitPanelMode::kNone;
    }

    if (unit.supply < 2) return UnitPanelMode::kNone;

    // The MP threshold likewise only constrains class 1/5 -- the bare
    // `formation==1` arm (neither class) has no stated threshold beyond the
    // `mp>=2` gate already passed above.
    if (cls == 1) {
        if (unit.formation == 0 && !(unit.mp > 9)) return UnitPanelMode::kNone;
        if (unit.formation == 1 && !(unit.mp > 6)) return UnitPanelMode::kNone;
    } else if (cls == 5) {
        if (!(unit.mp > 9)) return UnitPanelMode::kNone;
    }

    return UnitPanelMode::kCharge;
}

namespace {

// Stage 11 Task 5: the mode/orders icon's own SCRNPART.LBM cells (orders.md
// "1b. Charge" §2's own pin, sheet_'s coordinate space) -- all 0x4a x 0x19
// (74x25). `none`/`rally` are SIDE-INDEPENDENT (one variant each, at row
// 0x133); the Charge on/off pair is the only side-mirrored family (row
// 0x133 Confederate, row 0x14d Union) -- (0xde,0x14d) is an orphaned
// duplicate bugle cell, unused. Draws the pair for the panel's OWN side
// (panel 0 = Confederate, panel 1 = Union).
Rect modeIconSrcRect(UnitPanelMode mode, bool armed, int side) {
    constexpr int kCellW = 0x4a, kCellH = 0x19;
    constexpr int kRowConfed = 0x133, kRowUnion = 0x14d;
    switch (mode) {
        case UnitPanelMode::kNone:
            return {0, kRowConfed, kCellW, kCellH};
        case UnitPanelMode::kRally:
            return {0xde, kRowConfed, kCellW, kCellH};
        case UnitPanelMode::kCharge:
            return {armed ? 0x94 : 0x4a, side == 1 ? kRowUnion : kRowConfed, kCellW, kCellH};
    }
    return {0, kRowConfed, kCellW, kCellH};
}

// --- Bottom-bar geometry -----------------------------------------------
// CODE-EXACT, ui_RegisterUiWindows (00440270) case 0x3a0/0x3a1's CreateWindow
// record table (dword-indexed at DAT_005f44ec[slot*0x12 + field]; field 2/3/
// 4/5 = x/y/w/h). DAT_005f4de8 (added to every one of these y's) is NOT an
// unchased mystery: FUN_004d2d10 (ButtonBar2's own "Toggle the Menu Bar"
// handler) sets it to -GetSystemMetrics(SM_CYMENU) when the menu bar is
// hidden, 0 when shown; FUN_0049f370 (battle-start init) zeros it
// unconditionally. Menu-bar toggling isn't wired up in this port (button 4 is
// inert, Stage 5), so 0 -- menu shown, the FUN_0049f370 start state -- is
// correct here, not just a placeholder. Cross-check: the resulting bar
// occupies y=365..480 = 115px = ~24% of 480, matching battlefield.md's
// "~1/5 screen height".
constexpr int kBarY = 365;               // DAT_005f4de8(=0) + 0x16d
constexpr int kPanelH = 74;              // Unit1/Unit2 h
constexpr int kBarH = 480 - kBarY;       // panels + button row + wood margin

// Unit1 (left/Confederate) = {0, kBarY, 320, 74}; Unit2 (right/Union) =
// {320, kBarY, 320, 74} -- both records' x/w/h are literal (0x140=320,
// 0x4a=74), y identical to Unit1's.
constexpr int kPanelW = 320;

// Button-strip row Y: RE-DERIVED against the oracle captures (Task 13 live-
// session round 2, 23/24/27/28-*.png) -- the strip's bottom edge touches
// y=479 (flush with the screen bottom; wood fills the panel-to-strip gap
// above it, NOT below the strip). This plainly REVERSES the earlier
// CODE-EXACT-labeled `DAT_005f4de8+0x1b5=437` decompiled value (437+22=459,
// ~20px too high) -- capture evidence supersedes the decomp reading for this
// port's actual pixel output, but the discrepancy itself is UNEXPLAINED (not
// chased further this task): the literal disassembly value is kept below as
// a citation, not deleted, in case a future pass finds the real cause (e.g.
// a coordinate-space offset between the parent bar window and this port's
// own sub-blit destination that wasn't traced). Height (22px) is unaffected
// -- still the real SCRNPART.LBM pixel data (kStripSrcY below).
constexpr int kButtonStripH = 22;
constexpr int kScreenW = 640;
constexpr int kScreenH = 480;
constexpr int kButtonStripY = kScreenH - kButtonStripH;  // 458

// Button x-spans, CODE-EXACT for g_CurrentPlayer==0 (Confederate; Stage 5 has
// no AI turns yet, so "current player" == model.playerSide's own turn):
// ButtonBar1 x=3,w=0x6f=111 (3 buttons; ui_ButtonBar1WndProc's 0x503 repaint
// handler draws its icons at +3/+0x28/+0x4d = +3/+40/+77, spacing 37 --
// confirms 3 buttons, not 5, in this window); ButtonBar2 x=114,w=0x50=80 (2
// buttons, ~40px each); MessageBar x=194,w=0x101=257; TurnDisplay
// x=451,w=0xc2=194. TurnDisplay's own 194px was initially a puzzle (too wide
// for "just a flag") until cross-checked against SCRNPART.LBM's own
// pre-composed button-strip row (rows 418-439 of the sheet): it packs
// flag+undo+icon+"turn" as ONE contiguous group -- resolving battlefield.md's
// open "flag plate's exact role" question: TurnDisplayClass draws the flag
// AND the undo/zoom/end-turn trio as one 4-slot group, not the flag alone.
constexpr Rect kBB1Confed[3] = {{3, kButtonStripY, 37, kButtonStripH},
                                {40, kButtonStripY, 37, kButtonStripH},
                                {77, kButtonStripY, 37, kButtonStripH}};
constexpr Rect kBB2Confed[2] = {{114, kButtonStripY, 40, kButtonStripH},
                                {154, kButtonStripY, 40, kButtonStripH}};
constexpr Rect kMessage{194, kButtonStripY, 257, kButtonStripH};
constexpr Rect kTurnConfed[4] = {{451, kButtonStripY, 48, kButtonStripH},
                                 {499, kButtonStripY, 48, kButtonStripH},
                                 {547, kButtonStripY, 48, kButtonStripH},
                                 {595, kButtonStripY, 50, kButtonStripH}};

// RESOLVED (Task 13 live-session round 2, capture-proven both sides:
// 23/27-*.png Confederate, 24-*.png Union). ui_RegisterUiWindows'
// g_CurrentPlayer==1 branch (the `else` half of the same switch case)
// REORDERS the whole strip -- a structural mirror, not a recolor:
// TurnDisplay moves to x=3,w=0xbf=191; MessageBar stays at x=194 (only its
// width nudges 257->256, noise -- kept at 257 both sides); ButtonBar1 moves
// to x=450,w=111 (same width, same 3 buttons); ButtonBar2 moves to x=561,
// w=80. This port's own sub-button spacing within the relocated TurnDisplay
// group (below) is NOT shard-derived -- only its total x/w is -- so it
// reuses the Confederate group's own per-button widths (48/48/48/50) shifted
// to the new start x; a few px of hover-hint imprecision at the group's own
// tail end is inert (no visible art there to mis-highlight).
constexpr Rect kBB1Union[3] = {{450, kButtonStripY, 37, kButtonStripH},
                               {487, kButtonStripY, 37, kButtonStripH},
                               {524, kButtonStripY, 37, kButtonStripH}};
constexpr Rect kBB2Union[2] = {{561, kButtonStripY, 40, kButtonStripH},
                               {601, kButtonStripY, 40, kButtonStripH}};
constexpr Rect kTurnUnion[4] = {{3, kButtonStripY, 48, kButtonStripH},
                                {51, kButtonStripY, 48, kButtonStripH},
                                {99, kButtonStripY, 48, kButtonStripH},
                                {147, kButtonStripY, 50, kButtonStripH}};

// battlefield.md's verbatim hint table; index 5 (the flag) has none.
constexpr const char* kHints[BattleHud::kButtonCount] = {
    "Dig-in and Resupply this unit",
    "Rest and Resupply this unit",
    "Change Formations",
    "Go to the Command Tent",
    "Toggle the Menu Bar",
    nullptr,
    "Undo",
    "Zoom",
    "End This Turn",
};

// Sub-element rects within each unit panel, relative to the panel's own
// origin -- CODE-EXACT, ui_RegisterUiWindows' 4 sub-records per panel
// (style==1000 "not a real window" entries, parented to Unit1WindowClass/
// Unit2WindowClass by their own field 0x11), cross-confirmed by
// FUN_0049afd0's identical id table (0x34a..0x35c) driving the real paint
// dispatch. Right-panel offsets are NOT a mirror of the left (portrait: x=6
// vs x=19, stat: x=77 vs x=90, etc. -- a consistent +13px shift whose cause
// wasn't chased; recorded as-is, both sides code-exact independently.
//
// CORRECTED (spec review): the 4th rect (id 0x35b/0x35c) is NOT the name/org
// text -- FUN_0049afd0's own dispatch for that id calls FUN_0049af00, which
// draws a MODE/ORDERS icon (sprite_PutSprite over one of six candidate frames
// selected by input_GetSelectedUnitMode() -- DAT_004f2dd8/dd0/dd4/de0/de4/
// de8), not text. That icon sheet isn't pinned (Task 13 flag, same tolerance
// as the portrait/figurine/terrain-thumbnail art below) so this rect gets a
// frame only, like the other deferred-art slots.
struct PanelLayout {
    Rect portrait, stat, terrainThumb, modeIcon;
};
constexpr PanelLayout kLeftLayout{{6, 4, 69, 58}, {77, 3, 145, 60}, {226, 4, 75, 34}, {228, 38, 74, 25}};
constexpr PanelLayout kRightLayout{{19, 4, 69, 58}, {90, 3, 145, 60}, {239, 4, 75, 34}, {241, 38, 74, 25}};

// #144: one panel's message-bar areas in state_BuildPhaseControls' (0043d060)
// registration order; input_HitTestMsgBarAreas returns the first that holds
// the point (unit-panel-strip.md "Toggle hints"). The seven inner stat areas
// (ids 0x400-0x403 and 0x408-0x40a left, 0x404-0x407 and 0x40b-0x40d right)
// come first, with inclusive
// bounds relative to the stat element; their strings 96-102 are not ported,
// so they only shadow the stat block's own area. The element-wide areas
// reuse the click-zone rects (half-open, as the clicks).
enum class PanelHoverKind { kStatInner, kStat, kLeader, kTerrain };
struct PanelHoverArea {
    PanelHoverKind kind;
    int x0, y0, x1, y1;  // kStatInner only: inclusive, stat-element relative
};
constexpr PanelHoverArea kPanelHoverAreas[] = {
    {PanelHoverKind::kStatInner, 0x21, 4, 0x3c, 0x38},  // 0x402
    {PanelHoverKind::kStatInner, 0x3d, 4, 0x59, 0x38},  // 0x401
    {PanelHoverKind::kStatInner, 0x5a, 4, 0x72, 0x38},  // 0x400
    {PanelHoverKind::kStatInner, 0x73, 4, 0x90, 0x38},  // 0x403
    {PanelHoverKind::kStatInner, 3, 4, 0x1f, 0x15},     // 0x408
    {PanelHoverKind::kStatInner, 3, 0x16, 0x1f, 0x25},  // 0x40a
    {PanelHoverKind::kStatInner, 3, 0x26, 0x1f, 0x38},  // 0x409
    {PanelHoverKind::kStat, 0, 0, 0, 0},                // 1000 / 0x3fa
    {PanelHoverKind::kLeader, 0, 0, 0, 0},              // 0x3e9 / 0x3fb
    {PanelHoverKind::kTerrain, 0, 0, 0, 0},             // 0x3eb / 0x3fd
};
constexpr int kPanelHoverAreaCount = int(std::size(kPanelHoverAreas));

// Leader name / org name text ORIGINS (not rects -- FUN_004d5760, the
// preserve-ink text draw, takes no width). CODE-EXACT, FUN_0049aa30 (called
// once per repaint from FUN_00478950, separately from FUN_0049afd0's
// sub-element loop above -- a distinct draw pass, which is why id 0x35b/
// 0x35c above is a red herring for this). Two FUN_004d5760 calls per side:
// the first at (local_d4,0x3f)=(7,63)/(20,63), drawing `iVar3+4` where iVar3
// is FUN_0044b7a0(unitIdx)'s own leader-lookup result (a rank-table row
// instead, offset +4, when row 0's state DAT_005286c8 == 2 -- Stage 33);
// the second at (local_cc,0x3f)=(113,63)/(126,63), drawing
// `g_UnitDataTable[unitIdx].unk_0x4 + 8` (or +0x30, .UDT field 3
// commandStructure, when the unit-data toggle is on -- expandedView(), Stage
// 32) -- the unit's own org name. Two
// INDEPENDENT strings at two INDEPENDENT origins, not one concatenated
// field: the earlier "P.G.T. BeauregardPotomac Army" reading (zero
// separator) was an artifact of that specific pair's leader name being long
// enough to visually reach the org text's own x origin -- 17-battle-two-
// panels-vpflag.png shows "Nathan Evans" / "Evans' Brigade" with a real gap.
constexpr int kLeaderNameX[2] = {7, 20};
constexpr int kOrgNameX[2] = {113, 126};
constexpr int kNameY = 63;

Rect offsetBy(const Rect& r, int dx, int dy) { return {r.x + dx, r.y + dy, r.w, r.h}; }

// --- SCRNPART.LBM source regions ----------------------------------------
// Pixel-dumped (loadLbm + a hand connected-component/row-run scan, this
// task's own version of the FULL_A.LBM method briefing_screen.cpp cites):
// two pre-composed 640-wide button-strip rows live at source y=418-439 and
// y=450-471. CORRECTED (spec review): these are NOT a Confederate/Union
// side-mirror -- a pixel diff of the two rows is byte-identical from x≈110
// on, differing only in ButtonBar1's icon zone (x≈3-108). A genuine side
// mirror would move the flag/TurnDisplay group too (see the Union-reorder
// note above), which this diff rules out; the real explanation (a UI toggle
// state -- menu-bar shown/hidden is the leading candidate, given
// DAT_005f4de8's own role above, but not confirmed) wasn't chased. Row 2
// (y=450) is unused, still unconfirmed.
//
// Row 1 (y=418) turns out, once actually SCREENSHOT-compared against both
// oracle sides (Task 13 live-session round 2), to be pre-composed for the
// g_CurrentPlayer==1 (UNION) arrangement, not g_CurrentPlayer==0 as this
// port previously assumed: a column scan (any pixel with b>3 or g>55 --
// SCRNPART's wood texture is a pure R/G ramp with b==0 throughout) finds
// exactly two non-wood blocks in the row, x=3..190 (flag+undo+zoom+turn) and
// x=452..633 (BB1+BB2's 5 icons) -- i.e. TurnDisplay already sits on the
// LEFT and ButtonBar on the RIGHT in the shipped art, matching the Union
// layout's own x/w numbers above, not the Confederate ones. So blitting this
// row unconditionally (the pre-round-2 code) was rendering the UNION strip
// for BOTH sides -- correct by accident for Union, backwards for Confederate
// (the live-session's own "renders the OPPOSITE for Confederate" finding).
// SCRNPART.LBM has no ready-made mirror for the Confederate arrangement (see
// the byte-diff note above), so this port composes it itself: two sub-blits
// of the SAME two source blocks, swapped into whichever destination slot
// (left at x=3, right at x=450 -- picked to exactly span 640px combined:
// 3+190=193, 450+190=640) the current side's layout wants. For Union this
// reduces to "blit both blocks back to their own source x" -- i.e. behaves
// exactly like the old unconditional full-row blit, so nothing visually
// changes on that side.
constexpr int kStripSrcY = 418;
constexpr int kStripBlockW = 190;
// Padded 1-2px past the measured content on each side (content only, not
// hit-testing -- see kBB1Union/kTurnUnion above for the real button rects):
// harmless, since the padding is more of the same wood texture in both the
// source and every destination slot.
constexpr Rect kTurnGroupSrc{2, kStripSrcY, kStripBlockW, kButtonStripH};
constexpr Rect kBbGroupSrc{450, kStripSrcY, kStripBlockW, kButtonStripH};
constexpr int kLeftSlotX = 3;
constexpr int kRightSlotX = 450;

// Panel body background art (fidelity fix, live-session finding #2: "unit
// panel body is a solid maroon fill instead of real art"). Pixel-dumped
// SCRNPART.LBM (scratch `dump_lbm`, this task) and scanned every column of
// source rows y=0..74 for a colorkey (green) or cutout (black) pixel: NONE
// found across the full 640px width -- the sheet's very first 74 rows are a
// clean, undecorated wood-grain texture with no baked-in portrait/figurine
// cutouts (those live lower in the sheet, y>=80, as a separate small-sprite
// atlas -- confirmed by cropping and viewing that region directly). At
// 640x74 this is EXACTLY two panels' worth of background pre-composed
// side-by-side, matching the button-strip rows' own "pre-composed 640-wide
// row" convention (kStripSrcY above) -- so both panels draw from ONE blit of
// this rect, not a per-side crop.
constexpr int kPanelBgSrcY = 0;

// Colors sampled directly from SCRNPART.LBM's own pixel data (a scratch dump,
// this task) so every literal below is guaranteed to be a real, in-palette
// index rather than an invented RGB guess -- the same safety concern that
// makes every other screen in this codebase either blit real art or reuse
// Win95Style's already-resolved indices.
constexpr uint8_t kWoodFillIndex = 200;    // panel background FALLBACK only (sheet failed to load) -- a background wood pixel, same family kPanelBgSrcY's real art itself samples to
// Minimap terrain FALLBACK only (no TileSet attached, or a given hex's tile
// id doesn't resolve) -- real per-hex terrain now draws via
// TileSet::minimapCellForTileId when attachTileSet() has been called (a
// grass-thumbnail pixel, same role kWoodFillIndex plays for the bar above).
constexpr uint8_t kTerrainFillIndex = 80;
constexpr uint8_t kRedDotIndex = 135;      // pure red (a Confederate flag-icon pixel)
constexpr uint8_t kBlueDotIndex = 149;     // a Union-blue flag-icon pixel
constexpr uint8_t kViewportInk = 255;      // white
// Fidelity fix, live-session finding #4 ("bad font colors -- gold/yellow
// numbers"): re-sampled directly against re/oracle/12/13/17-*.png (a scratch
// pixel-forensics pass, this task) and cross-checked against the master
// palette (MAINSCRN.LBM's CMAP -- confirmed byte-identical to SCRNPART.LBM's
// own, so one nearest-index table serves both). The message strip's and the
// turn modal's gold text both land tightest on index 126 (239,207,87) --
// NOT 224 (219,175,139), a muted pink-tan that was never oracle-verified
// (briefing_screen.cpp's matching comment turns out to be the same
// unverified guess, out of THIS task's scope to fix). 224 was close enough
// visually to go unnoticed but is measurably the wrong index; every previous
// caller of this constant (message strip, and the portrait/terrain-thumb/
// mode-icon deferred-art frame borders, which have no oracle art to compare
// a frame outline against) moves to the corrected value with it.
constexpr uint8_t kInkGold = 126;

// --- Unit panel strip (re/notes/unit-panel-strip.md) --------------------
// Draw offsets are relative to the stat sub-rect origin (0049d120); index
// [0]/[1] = left (Confederate) / right (Union) panel.

// Panel digits: render_BuildFontFixed(FONTS.LBM, x, 0x19, 6, 8), digits 0-9
// then a blank cell. Three strips share the glyph shapes (0049fa20:24-25): black
// at x 0 (DAT_005e0640), olive at 0x92 (DAT_005f44dc) and red at 0xdb
// (DAT_005f4d64), the last two for the leader box's deltas.
constexpr int kDigitSrcY = 0x19, kDigitW = 6, kDigitH = 8, kDigitBlankCell = 10;
constexpr int kDigitStripX = 0, kOliveDigitStripX = 0x92, kRedDigitStripX = 0xdb;

// WEAPPART.LBM (FUN_00455140): opaque 20x52 cells; night rows sit below day.
constexpr int kWeapCellW = 20, kWeapCellH = 52;
constexpr int kFigurineDayY = 0xbb, kFigurineNightY = 0xf0;
constexpr int kCardDayY = 0x139, kCardNightY = 0x16e;
constexpr int kCardsPerRow = 13;
enum Figurine { kOrgFig, kHealthFig, kMoraleFig };
// DAT_004f2d18/10/08 (panel 0), DAT_004f2d50/48/40 (panel 1).
constexpr int kFigurineGroupX[2][3] = {{0, 80, 160}, {240, 320, 400}};
constexpr int kCardBaseX[2] = {0, 0x104};  // DAT_004f2d20 / DAT_004f2d58

// SCRNPART.LBM cells (FUN_004554b0), all opaque except the supply pips.
// Stat-block plate, [side][state - 1]: DAT_004f2cb4[base + state], base 0 left,
// 3 right; state 1 compact, 2 expanded. Opaque.
struct CellXY { int x, y; };
constexpr CellXY kPlateSrc[2][2] = {{{0x91, 0x99}, {0x122, 0x99}}, {{0, 0xd5}, {0x91, 0xd5}}};
constexpr int kPlateW = 0x91, kPlateH = 0x3c;
constexpr int kIconSrcX[2] = {0x228, 0x244};  // DAT_004f2ce4.. / DAT_004f2cf0..
constexpr int kIconW = 28;
struct IconCell { int srcY, h, dstY; };
constexpr IconCell kIconCells[3] = {{0x5f, 18, 4}, {0x71, 17, 0x16}, {0x82, 17, 0x27}};  // boot, supply, rifleman
constexpr int kStripCellSrcY = 0x5f;
constexpr int kMeterFrameSrcX = 0x260, kMeterFrameW = 3, kMeterFrameH = 52;  // DAT_004f2cfc/d00
constexpr int kMeterFillSrcX = 0x266;  // + 3 * tier: DAT_004f2d74/d78/d7c, 3x1
constexpr int kStrengthEffSrcX = 0x270, kStrengthMenSrcX = 0x274, kStrengthW = 4;  // DAT_004f2d80/d84
constexpr int kPipSrcY = 0x60, kPipW = 5, kPipH = 12;
constexpr int kPipFullSrcX[2] = {0x266, 0x273};    // DAT_004f2d9c / DAT_004f2da0
constexpr int kPipSingleSrcX[2] = {0x26b, 0x278};  // DAT_004f2d98 / DAT_004f2da4

// ui_DrawUnitStatBlock draw list.
constexpr int kIconDstX = 3;
constexpr int kMpX = 0, kMpY = 7, kFpX = 10, kFpY = 0x2f;
constexpr int kCardX = 0x73, kCardY = 4, kStrengthNumX = 0x73, kStrengthNumY = 0x30;
constexpr int kFigurineX[3] = {0x20, 0x3c, 0x58};  // org, health, morale
constexpr int kFigurineY = 4;
constexpr int kPipX = 7, kPipY = 0x1a, kPipFullStep = 5, kPipSingleStep = 3;
constexpr int kMeterX[3] = {0x35, 0x51, 0x6d};  // org, health, morale (FUN_0049c3f0)
constexpr int kMeterFrameY = 4, kMeterBaseY = 0x37;
constexpr int kStrengthBarX = 0x88, kStrengthBarBaseY = 0x2e;  // FUN_0049c310
constexpr int kStrengthBarFull = 84;
constexpr int kMovePointsHidden = 20000;  // MP draws only below this

// ui_DrawUnitStatBlockExpanded (0049c5e0) draw list, unit-panel-strip.md
// "Expanded view (Stage 32 pins)". WEAP_SML.LBM (ui_LoadWeaponPortraits
// 0049a820): 63 cells of 128x19, cell i at (128*(i/21), 19*(i%21)), colour 0 keyed.
constexpr int kWeapSmlCellW = 128, kWeapSmlCellH = 19, kWeapSmlRows = 21, kWeapSmlCells = 63;
constexpr int kWeapPicX = 3, kWeapPicY = 4;
constexpr int kWeapNameX = 0x26, kWeapUpperY = 5, kWeapLowerY = 0xe;
constexpr int kWeapNumX = 0x8d;  // align 2
// Labels (STRINGTABLE ids 425, 427-434; small font, align 0) and values (panel
// digits, right-aligned in `width` cells).
struct ExpandedStat {
    const char* label;  // string id in the comment
    int labelX, labelY, valueX, width;
};
constexpr ExpandedStat kOrgStat{"Org", 6, 0x1b, 0x1e, 2};           // 425, stat7
constexpr ExpandedStat kHlthStat{"Hlth", 6, 0x25, 0x1e, 2};         // 427, stat8
constexpr ExpandedStat kMorStat{"Mor", 6, 0x2f, 0x1e, 2};           // 428, stat9
constexpr ExpandedStat kQualStat{"Qual", 0x2e, 0x1b, 0x49, 2};      // 429, stat10
constexpr ExpandedStat kExpStat{"Exp", 0x61, 0x1b, 0x77, 2};        // 430, stat11
constexpr ExpandedStat kMenStat{"#Men", 0x2e, 0x25, 0x4f, 4};       // 431, origMen
constexpr int kMenNowX = 0x73;                                      //      then men
constexpr ExpandedStat kMpStat{"MP", 0x2e, 0x2f, 0x3f, 2};          // 432, movePoints < 20000
constexpr ExpandedStat kSpStat{"SP", 0x51, 0x2f, 0x5f, 2};          // 433, supply
constexpr ExpandedStat kFpStat{"FP", 0x71, 0x2f, 0x7f, 2};          // 434, fire estimate
// Underlines: the value's digit count in '-' at (+0x1d, value y + 4).
constexpr int kUnderlineX = 0x1d, kUnderlineDy = 4;

// Leader box (FUN_0049ba10), relative to the portrait rect origin. Plate: the
// SCRNPART portrait row's state-2 cell, left base 0 / right base 3 of 69x58 cells
// at x = 0x45*i, y 0x5f (004554b0, DAT_004f2cac). Labels are strings 424-427,
// align 2 at +0x20; values w2 at +0x22; Hlth has no delta.
constexpr CellXY kLeaderBoxPlateSrc[2] = {{0x8a, 0x5f}, {0x159, 0x5f}};
// The same row's state-1 cell (1 left, 4 right): the compact portrait's plate,
// drawn by FUN_0049afd0 at the sub-rect origin before FUN_0049c080 blits the
// portrait at +2,+2.
constexpr CellXY kPortraitPlateSrc[2] = {{0x45, 0x5f}, {0x114, 0x5f}};
constexpr int kCellInset = 2;  // the portrait and the terrain thumbnail (FUN_0049b890) sit at +2,+2
constexpr int kLeaderBoxPlateW = 0x45, kLeaderBoxPlateH = 0x3a;
constexpr int kLeaderBoxLabelX = 0x20, kLeaderBoxValueX = 0x22;
constexpr int kLeaderBoxRowY[4] = {5, 0x10, 0x1b, 0x26};  // Infl, Org, Loyl, Hlth
constexpr const char* kLeaderBoxLabels[4] = {"Infl", "Org", "Loyl", "Hlth"};

// Terrain row plate, [side][state - 1]: SCRNPART 75x34 opaque cells at x 0x4b*i,
// y 0x111 (004554b0.c:60-66, DAT_004f2cbc), base 0 left / 3 right, drawn by
// FUN_0049afd0 at the sub-rect origin. The thumbnail covers all but a 2px border.
constexpr CellXY kTerrainPlateSrc[2][2] = {{{0x4b, 0x111}, {0x96, 0x111}}, {{0x12c, 0x111}, {0x177, 0x111}}};
constexpr int kTerrainPlateW = 0x4b, kTerrainPlateH = 0x22;

// Leader-rating sabres (FUN_0049d7e0), relative to the portrait rect origin:
// 18x10 SCRNPART cells, colour 0 keyed (004554b0:91-94 flag 1), [side] = full /
// half (DAT_004f2d88/8c left, DAT_004f2d90/94 right). Drawn at x +0x30 from
// y +0x2e upward, 0xb apart: full marks first, then the half.
constexpr CellXY kSabreFullSrc[2] = {{0x1f0, 0x5f}, {0x216, 0x5f}};
constexpr CellXY kSabreHalfSrc[2] = {{0x1de, 0x5f}, {0x204, 0x5f}};
constexpr int kSabreW = 0x12, kSabreH = 10;
constexpr int kSabreX = 0x30, kSabreFirstY = 0x2e, kSabreStepY = 0xb;

// Expanded terrain view (FUN_0049b420), relative to the terrain rect origin:
// FUN_004d5760 (preserve ink, kerned) at x +7, lines at y +4 / +0xc / +0x14.
constexpr int kTerrainTextX = 7;
constexpr int kTerrainTextY[3] = {4, 0xc, 0x14};  // Height, Cvr, Morale

// FUN_0047a030 picks the morale fill by unit class and formation through an
// unported leader-influence formula (battlefield.md); the port uses the mid
// cell (DAT_004f2d78) for every unit.
constexpr int kMoraleFillTier = 1;

// --- Terrain thumbnail (Round-3 Item 2) ---------------------------------
// terrain.lbm/nterrain.lbm's grid, CODE-EXACT (FUN_0049b760, unitbox.c
// "Unable to allocate terrain portrait buffer"): 71x30 cells (0x47x0x1e), 9
// columns, 22 total (9+9+4 -- the last row partial). The 22 comes from the
// loop's own bound (`puVar4 < &DAT_00518a24`, stride 0x28=40 bytes:
// (0x00518a24-0x005186b4)/40 == 22 iterations exactly), not a guess -- and a
// direct decode of terrain.lbm's grid (scratch decode_lbm.py + PPM crop,
// this task) confirms 22 distinct terrain-family vignettes (farmland,
// forest, road+fence, tree-lined road, river, stone bridge, town, stone
// wall, rocks, railroad, plank bridge, swamp, dirt road, clearing, harbor,
// marsh, fort/cannon, crossroads+stream, road+field, artillery scene,
// palisade), matching battlefield.md's "pastoral road scene thumbnails" pin.
constexpr int kTerrainThumbCellW = 71;
constexpr int kTerrainThumbCellH = 30;
constexpr int kTerrainThumbCols = 9;
// [[maybe_unused]] (Stage 10 Task 12 fold, quality review): only reachable
// inside the assert() below, which NDEBUG (Release) strips entirely --
// leaving the name/derivation comment above intact rather than inlining the
// literal 22 at the one call site.
[[maybe_unused]] constexpr int kTerrainThumbCellCount = 22;

// Round-3 Item 2: the terrain-thumbnail CELL SELECTOR (which of the 22
// cells a given hex maps to) is NOT present anywhere in the decompiled
// corpus. FUN_0049b760 only CUTS/allocates the grid into DAT_005186b4; a
// targeted xref chase this task (getReferencesTo(0x5186b4), same technique
// battlefield.md's Round-3 figurine-sheet chase used) found that address
// written ONLY inside FUN_0049b760 itself and read NOWHERE else in the
// covered binary -- the mirror image of the figurine-sheet dead end (there
// the WRITER was missing; here the READER is).
//
// PROXY (documented judgment call, partially ORACLE-VERIFIED, not fully
// code-derived -- flagged for a future dynamic-trace pass, same class of gap
// as the figurine-sheet consumer): a hand-built TerrFx-bit -> grid-cell table,
// resolved by VISUALLY matching each of TILEINFO.TXT's 20 pinned TerrFx
// Descriptions against a direct decode of every one of terrain.lbm's 22 cells
// (scratch decode_lbm.py + per-cell PPM crops, this task) -- NOT "grid index
// == bit index", which a first attempt tried and disproved (cell 1 is dense
// forest, not "City", TerrFx bit 1's own Description).
//
// TWO entries are ORACLE-VERIFIED against real corpus hexes (dumped directly
// off .MHX/TILEINFO.TXT, not assumed):
//  - bit 8 (Road, 256) -> cell 2 (dirt road + wooden fence): BULL1 unit
//    1003's own hex (col 61/row 34, base tile 37=Grass + overlay 638=Road)
//    matches 23/27-*.png's own thumbnail exactly.
//  - bit 9 (Maj Rd/Bridg, 512) -> cell 13 (wide tree-lined road): GETTY2H
//    unit 1000's own hex ("Archer's Bde", col 3/row 12, base tile 50=Grass +
//    overlay 1146="Major Road") matches 27-oracle-gettysburg-1.png's own
//    thumbnail exactly -- and rules out this port's FIRST guess for bit 9
//    (cell 5, the stone-arch-bridge vignette), which looked like the
//    obvious pick for a bit literally named "Maj Rd/Bridg" but is wrong.
//
// Known limitation, not silently papered over: TILEINFO.TXT's own
// Descriptions show a single TerrFx bit can span visually DIFFERENT tile
// families -- bit 8 alone covers "Road", "Road/Bridge", "Road/Ford", and
// "Special Road" rows (checked corpus-wide, this task) -- so a coarse
// bit-level proxy cannot always pick the exact right vignette (e.g. a
// hex whose actual tile is the "Road/Bridge" sub-variant of bit 8 will
// still show cell 2's plain road, not a bridge). Resolving that would need
// either the Description text itself (tileinfo.md: "authoring label only,
// never stored" -- a bigger, riskier change to the shared TileInfoRow this
// task's scope doesn't cover) or the dynamic trace already flagged above.
// Cell 5 (the stone-arch-bridge vignette) is therefore left UNASSIGNED
// (no bit maps to it) rather than kept on an unverified guess now known
// to be wrong for at least one confirmed case.
constexpr int kTerrFxCellTable[20] = {
    /* bit 0  Grass        (1)      */ 0,
    /* bit 1  City          (2)      */ 6,
    /* bit 2  Water         (4)      */ 16,
    /* bit 3  Swamp         (8)      */ 12,  // shared with Tree/Swamp below
    /* bit 4  Fort          (16)     */ 17,
    /* bit 5  Stream        (32)     */ 18,
    /* bit 6  River         (64)     */ 4,
    /* bit 7  Coast         (128)    */ 15,
    /* bit 8  Road          (256)    */ 2,   // ORACLE-VERIFIED, see above
    /* bit 9  Maj Rd/Bridg  (512)    */ 13,  // ORACLE-VERIFIED, see above
    /* bit 10 City/Rail     (1024)   */ 9,
    /* bit 11 UN-rail Gap   (2048)   */ 19,
    /* bit 12 Wall          (4096)   */ 7,
    /* bit 13 Pontoon       (8192)   */ 11,
    /* bit 14 Sunken Road   (16384)  */ 10,
    /* bit 15 Trees         (32768)  */ 1,
    /* bit 16 Rocky Knoll   (65536)  */ 8,
    /* bit 17 Ruined Fort   (131072) */ 21,
    /* bit 18 Tree/Swamp    (262144) */ 12,
    /* bit 19 Abatis        (524288) */ 20,
};

// Tie-break: a hex's effective mask is an OR of base + overlay TILEINFO rows
// (gamedata::effectiveTerrFxMask, called below), so a hex with a road cut
// through grass under a tree-line decoration has THREE bits set at once.
// Ground truth (dumped directly off BULL1.MHX/TILEINFO.TXT, not assumed):
// unit 1003's own hex has base tile 37 (Grass, bit 0) with overlays 638
// (Road, bit 8) and 432 ("Tree Overlay", TerrFx 32768, bit 15) -- mask
// 0x8101 -- and the oracle's thumbnail shows the ROAD vignette. This RULES
// OUT "numerically highest bit wins" (an earlier attempt: bit 15 > bit 8, so
// it picked cell 1, forest -- wrong) -- TerrFx's bit assignment is
// evidently registration order, not a priority order. The explicit list
// below is this port's own judgment call
// for resolving ties among the remaining categories (constructed/tactical
// overlays outrank water features outrank vegetation outranks bare Grass),
// chosen to be CONSISTENT with the one confirmed data point (Road beats both
// Grass and Trees) rather than derived from it alone -- only the Road-beats-
// Grass-and-Trees relationship is oracle-verified; the rest of the ordering
// is unverified.
constexpr int kTerrFxPriority[20] = {
    8 /*Road*/,        9 /*MajRd/Bridg*/, 14 /*SunkenRoad*/, 11 /*UN-railGap*/,
    10 /*City/Rail*/,  13 /*Pontoon*/,    1 /*City*/,        4 /*Fort*/,
    17 /*RuinedFort*/, 12 /*Wall*/,       19 /*Abatis*/,     7 /*Coast*/,
    6 /*River*/,       5 /*Stream*/,      2 /*Water*/,       18 /*Tree/Swamp*/,
    3 /*Swamp*/,       16 /*RockyKnoll*/, 15 /*Trees*/,      0 /*Grass*/,
};

std::optional<int> terrainThumbCellIndex(uint32_t effectiveTerrFx) {
    for (const int bit : kTerrFxPriority) {
        if (effectiveTerrFx & (1u << bit)) {
            const int cell = kTerrFxCellTable[bit];
            assert(cell >= 0 && cell < kTerrainThumbCellCount);
            return cell;
        }
    }
    return std::nullopt;
}

Rect clampInside(const Rect& outer, Rect r) {
    r.w = std::min(r.w, outer.w);
    r.h = std::min(r.h, outer.h);
    r.x = std::clamp(r.x, outer.x, outer.x + outer.w - r.w);
    r.y = std::clamp(r.y, outer.y, outer.y + outer.h - r.h);
    return r;
}

// Stage 6 Task 8: a "greyed" overlay for the undo button when
// UndoStack::empty(). No baked disabled-state art exists for SCRNPART.LBM's
// pre-composed button-strip row (unlike the widget-style dialogs' own
// ctx.style.drawButtonFace(enabled=false) path -- this HUD strip is a
// straight sub-blit of the sheet, with no per-button state overlay
// mechanism to hook), and orders.md's own citation only pins the ORIGINAL's
// behavior at the boolean level ("the button greys"), not the exact pixel
// treatment. This punches every other pixel of the button's rect to
// framebuffer index 0 (background) -- a modest, honestly-labeled
// placeholder dim effect, not a pinned recreation of the original's own
// greyed art; Task 15's fidelity pass should replace it if the oracle
// capture pins the real look.
void drawDisabledStipple(IndexedFramebuffer& fb, const Rect& r) {
    const int y0 = std::max(0, r.y), y1 = std::min(IndexedFramebuffer::kHeight, r.y + r.h);
    const int x0 = std::max(0, r.x), x1 = std::min(IndexedFramebuffer::kWidth, r.x + r.w);
    for (int y = y0; y < y1; ++y) {
        for (int x = x0 + ((x0 + y) & 1); x < x1; x += 2) fb.putPixel(x, y, 0);
    }
}

// FUN_004d6520: pads `width - len` blank cells on the left, then one cell per
// character; non-digits take the blank cell. Colour 0 is transparent (the
// oracle shows the icon art between the strokes).
// `stripX` picks the digit strip (kDigitStripX and siblings).
void drawPanelNumber(IndexedFramebuffer& fb, const FontAtlas& digits, int x, int y, int value,
                     int width, int stripX = kDigitStripX) {
    const std::string text = std::to_string(value);
    int penX = x + std::max(0, width - int(text.size())) * kDigitW;
    for (const char c : text) {
        const int cell = std::isdigit(static_cast<unsigned char>(c)) ? c - '0' : kDigitBlankCell;
        digits.drawSheetRect(fb, stripX + cell * kDigitW, kDigitSrcY, kDigitW, kDigitH, penX, y);
        penX += kDigitW;
    }
}

// FUN_004d5bc0 align 2 (FUN_004d5cb0): the right bound is x - 1 and the pen
// starts at bound - the glyph-width sum; preserve ink, no kerning.
void drawTextRightAligned(IndexedFramebuffer& fb, const FontAtlas& font, int x, int y, const std::string& s) {
    font.drawTextPreserve(fb, x - 1 - font.textWidth(s), y, s, /*kern=*/false);
}

// FUN_00479fd0 with step -1: (value+1)/2 one-row stamps of a fill cell,
// bottom-up from baseY. Nothing for value <= 0.
void stampVerticalBar(IndexedFramebuffer& fb, const IndexedImage& sheet, int srcX, int w,
                      int value, int x, int baseY) {
    if (value <= 0) return;
    const int rows = (value + 1) / 2;
    for (int i = 0; i < rows; ++i) blitImageRect(fb, sheet, srcX, kStripCellSrcY, w, 1, x, baseY - i);
}

// FUN_0049c310's scale: value * 84 / origMen, 84 when origMen == 0.
int strengthBarValue(int value, int origMen) {
    return origMen == 0 ? kStrengthBarFull : value * kStrengthBarFull / origMen;
}

// Shared shape of the three figurine ladders: tier by inclusive upper bound,
// clamped to 0..3 (the original asserts on out-of-range values).
int figurineFrame(int value, int tier0Max, int tier1Max, int tier2Max, bool night) {
    const int tier = value <= tier0Max ? 0 : value <= tier1Max ? 1 : value <= tier2Max ? 2 : 3;
    return tier + (night ? 4 : 0);
}

}  // namespace

int orgFigurineFrame(int stat7, bool night) { return figurineFrame(stat7, 0x37, 0x41, 0x56, night); }
int healthFigurineFrame(int stat8, bool night) { return figurineFrame(stat8, 0x28, 0x3c, 0x56, night); }
int moraleFigurineFrame(int stat9, bool night) { return figurineFrame(stat9, 0x2d, 0x3c, 0x47, night); }

int unitTypeCardFrame(const BattleUnit& u, const SpreadTable& unitTypes, bool night) {
    const int col = findColumn(unitTypes, "4th dude");  // UNITTYPE +0x60 (spread.md col 14)
    const int card = std::clamp(cellIntAt(unitTypes, u.unitTypeIdx, col, 0), 0, kCardsPerRow);
    return card + (night ? kCardsPerRow : 0);
}

int meterFillTier(int value) {
    if (value >= 0x3c) return 2;
    if (value >= 0x28) return 1;
    return 0;
}

std::optional<int> weaponPictureCell(int graphicId) {
    const int cell = graphicId - 1;
    if (cell < 0 || cell >= kWeapSmlCells) return std::nullopt;
    return cell;
}

WeaponTextLines weaponTextLines(int range, int power, int handToHand) {
    if (range <= 1) return {false, std::to_string(power), std::to_string(handToHand)};
    return {true, "R " + std::to_string(range), "AP " + std::to_string(power)};
}

std::array<bool, 2> statCapUnderlines(const BattleState& state, const BattleUnit& unit) {
    const std::optional<int> cap = restDigInCap(state, unit);
    return {cap && unit.stat7 == *cap, cap && unit.stat8 == *cap};
}

LeaderBoxStats leaderBoxStats(const BattleState& state, const BattleUnit& unit) {
    LeaderBoxStats box;
    const int idx = unitLeaderRecordIdx(state, unit, LeaderPick::kAttachedOwnSide);
    if (idx < 0 || size_t(idx) >= state.leaders.size()) return box;
    const LeaderState& leader = state.leaders[size_t(idx)];
    box.leaderIdx = idx;
    const int raw[3] = {leader.u6, leader.u7, leader.u8};
    for (size_t i = 0; i < 3; ++i) {
        box.value[i] = leaderStatInfluence(raw[i], leader.health);
        box.delta[i] = box.value[i] - std::clamp(raw[i], 1, 99);
    }
    box.health = leader.health;
    return box;
}

LeaderRatingMarks leaderRatingMarks(const LeaderBoxStats& box) {
    // fmul [0x4ea558] (0.1), __ftol (truncates), * 10, clamp 0..1000.
    const int sum = 4 * box.value[0] + 3 * (box.value[1] + box.value[2]);
    const int v = std::clamp(int(double(sum) * 0.1) * 10, 0, 1000);
    LeaderRatingMarks marks;
    marks.full = v * 10 / 2000;
    marks.half = v - 200 * marks.full > 99;
    return marks;
}

std::optional<int> leaderBoxDeltaX(int delta) {
    if (delta == 0) return std::nullopt;
    return delta < -9 ? 0x2f : 0x31;
}

namespace {
// The map hex at `hexId` (col * 100 + row), nullptr off the map.
const MapHex* hexAtId(const ScenarioMap& map, int hexId) {
    const int col = HexGeometry::colOf(hexId), row = HexGeometry::rowOf(hexId);
    const int cols = map.info.xsize, rows = map.info.ysize;
    if (col < 0 || col >= cols || row < 0 || row >= rows) return nullptr;
    const size_t i = size_t(col) * size_t(rows) + size_t(row);
    return i < map.hexes.size() ? &map.hexes[i] : nullptr;
}

std::string terrainHeightLine(const MapHex& hex) { return "Height : " + std::to_string(hex.elevGrid); }  // 004f6d04
}  // namespace

TerrainDataText terrainDataText(const BattleUnit& unit, const MapHex& hex, const SpreadTable& unitTypes,
                                const ScenarioMap& map, const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                const TransFxTable& transFx) {
    auto effect = [&](int TerrFxRow::*field) {
        return terrainEffectSum(unit, unitTypes, map, tileInfo, terrFx, transFx, unit.hexId, field);
    };
    TerrainDataText text;
    text.height = terrainHeightLine(hex);
    // 004f6cf8 "Cvr : %d/%d": E+0x2c (Natural) is pushed last, so it prints first.
    const TerrainEffectSum natural = effect(&TerrFxRow::coverNatural);
    const TerrainEffectSum prepared = effect(&TerrFxRow::coverPrepared);
    if (natural.resolved && prepared.resolved)
        text.cover = "Cvr : " + std::to_string(natural.total) + "/" + std::to_string(prepared.total);
    if (const TerrainEffectSum morale = effect(&TerrFxRow::morale); morale.resolved)
        text.morale = "Morale : " + std::to_string(morale.total);  // 004f6cec
    return text;
}

void BattleHud::load(const GameDataPaths& paths, bool night) {
    try {
        sheet_ = loadLbm(paths.picsDir() / "SCRNPART.LBM");
        sheetLoaded_ = true;
    } catch (const std::exception&) {
        sheetLoaded_ = false;
    }
    // FUN_004554b0 loads weappart.lbm beside scrnpart.lbm (unit-panel-strip.md).
    // No night sibling ships; the night frames sit on the sheet's lower rows.
    try {
        weapSheet_ = loadLbm(paths.picsDir() / "WEAPPART.LBM");
        weapSheetLoaded_ = true;
    } catch (const std::exception&) {
        weapSheetLoaded_ = false;
    }
    try {
        weapSml_ = loadLbm(paths.picsDir() / "WEAP_SML.LBM");
        weapSmlLoaded_ = true;
    } catch (const std::exception&) {
        weapSmlLoaded_ = false;
    }

    // CLEADER.LBM/ULEADER.LBM: no N-prefixed night siblings ship in the
    // corpus (checked -- iso/CWG2DATA/PICS has NHALF*/NHEX*/NMAINSCR* etc.
    // but no NCLEADER.LBM/NULEADER.LBM), so these load their one variant
    // regardless of `night`, unlike terrainSheet_ below.
    try {
        confedPortraits_ = loadLbm(paths.picsDir() / "CLEADER.LBM");
        confedPortraitLoaded_ = true;
    } catch (const std::exception&) {
        confedPortraitLoaded_ = false;
    }
    try {
        unionPortraits_ = loadLbm(paths.picsDir() / "ULEADER.LBM");
        unionPortraitLoaded_ = true;
    } catch (const std::exception&) {
        unionPortraitLoaded_ = false;
    }

    // terrain.lbm/nterrain.lbm: same g_TurnScheduleIndex day/night sheet
    // selection FUN_0049b760 itself uses (see this file's own terrain-
    // thumbnail citation) -- mirrors TileSet::load's own night parameter.
    try {
        terrainSheet_ = loadLbm(paths.picsDir() / (night ? "NTERRAIN.LBM" : "TERRAIN.LBM"));
        terrainSheetLoaded_ = true;
    } catch (const std::exception&) {
        terrainSheetLoaded_ = false;
    }

    // The expanded terrain lines' own font (kTerrainDataFontSpec), only used here.
    try {
        terrainFont_ = FontAtlas::carve(loadLbm(paths.picsDir() / "FONTS.LBM"), kTerrainDataFontSpec);
    } catch (const std::exception&) {
        terrainFont_.reset();
    }
}

void BattleHud::resetMinimap(int mapCols, int mapRows) {
    mapCols_ = mapCols;
    mapRows_ = mapRows;
    // The overview window's CREATE record (ui_RegisterUiWindows) is x=300,y=40,
    // but that is NOT where it lands: the original immediately repositions it
    // per phase. FUN_00431bb0 picks one of two seeds by FUN_00431cc0(phase),
    // which is literally `return phase == 0x3dd`. The index-0 branch (phase
    // != 0x3dd -- i.e. the real battle phases 0x3a0/0x3a1, NOT the 0x3dd
    // Reinforcements Report, see battlefield.md's own 0x3dd pin) reads the map
    // window's (id 0x67, MainWindowClass) client rect:
    //   x = mapClientW - overviewW, y = (mapClientH - overviewH) - 10
    // -- flush to the map area's right edge, 10px above its bottom -- then
    // FUN_00431ce0 SetWindowPos applies it. (The index-1 branch, phase==0x3dd,
    // CENTERS it instead: x=0x212-w/2, y=0xb4.) That lower-right corner is what
    // re/oracle/13-*.png shows and what the owner sees in the original (the raw
    // 300/40 was a create-time coord, not the on-screen position). The port's
    // map area is the full 640 wide by kBarY tall (above the bottom bar), so:
    const int w = mapCols * kMinimapHexPx + 2;
    const int h = mapRows * kMinimapHexPx + kMinimapTitleH;
    minimapRect_ = {kScreenW - w, kBarY - h - 10, w, h};
    minimapFocused_ = false;
    minimapDragging_ = false;
}

void BattleHud::noteSelection(int side, int stateIdx) {
    if (side < 0 || side > 1) return;
    lastSelected_[size_t(side)] = stateIdx;
}

Rect BattleHud::bottomBarRect() { return {0, kBarY, kPanelW * 2, kBarH}; }

Rect BattleHud::panelRect(int side) { return {side == 0 ? 0 : kPanelW, kBarY, kPanelW, kPanelH}; }

Rect BattleHud::modeIconRect(int side) {
    const Rect panel = panelRect(side);
    return offsetBy((side == 0 ? kLeftLayout : kRightLayout).modeIcon, panel.x, panel.y);
}

Rect BattleHud::messageRect() { return kMessage; }

Rect BattleHud::buttonRect(int index, int side) {
    const bool union_ = side == 1;
    if (index >= 0 && index < 3) return union_ ? kBB1Union[index] : kBB1Confed[index];
    if (index >= 3 && index < 5) return union_ ? kBB2Union[index - 3] : kBB2Confed[index - 3];
    if (index == 5) return union_ ? kTurnUnion[0] : kTurnConfed[0];
    if (index >= 6 && index < 9) return union_ ? kTurnUnion[index - 5] : kTurnConfed[index - 5];
    return {};
}

const char* BattleHud::buttonHint(int index) {
    if (index < 0 || index >= kButtonCount) return nullptr;
    return kHints[index];
}

Rect BattleHud::minimapContentRect() const {
    return {minimapRect_.x + 1, minimapRect_.y + kMinimapTitleH, mapCols_ * kMinimapHexPx,
            mapRows_ * kMinimapHexPx};
}

Rect BattleHud::minimapViewportRect(const Camera& cam) const {
    const Rect content = minimapContentRect();
    const VisibleHexRange vis = cam.visibleHexRange();
    if (vis.colHi < vis.colLo || vis.rowHi < vis.rowLo) return content;
    const Rect raw{content.x + vis.colLo * kMinimapHexPx, content.y + vis.rowLo * kMinimapHexPx,
                   (vis.colHi - vis.colLo + 1) * kMinimapHexPx, (vis.rowHi - vis.rowLo + 1) * kMinimapHexPx};
    return clampInside(content, raw);
}

Rect BattleHud::clampedMinimapRect(int x, int y) const {
    // Clamped to the SCREEN, deliberately not additionally clamped to stay
    // above bottomBarRect(): a floating child window overlapping other
    // chrome when dragged onto it is normal Win95 z-order behavior (the
    // window class this is modeled on -- battlefield.md's "Minimap window"
    // section), not a bug to guard against. It draws last (see render()),
    // so it's always the one on top when overlap happens.
    Rect r = minimapRect_;
    r.x = std::clamp(x, 0, std::max(0, kScreenW - r.w));
    r.y = std::clamp(y, 0, std::max(0, kScreenH - r.h));
    return r;
}

int BattleHud::hoverButtonIndex() const {
    for (int i = 0; i < kButtonCount; ++i)
        if (buttonRect(i, currentSide_).contains(hoverX_, hoverY_)) return i;
    return -1;
}

std::string BattleHud::messageText() const {
    const int idx = hoverButtonIndex();
    if (idx >= 0) {
        const char* hint = buttonHint(idx);
        if (hint) return hint;
    }
    if (!panelHint_.empty()) return panelHint_;
    return mapHint_;
}

int BattleHud::panelHoverAreaAt(int x, int y) const {
    if (!panelWindowAt(x, y)) return -1;
    for (int side = 0; side < 2; ++side) {
        const Rect panel = panelRect(side);
        if (!panel.contains(x, y)) continue;
        const PanelLayout& layout = side == 0 ? kLeftLayout : kRightLayout;
        const int sx = x - panel.x - layout.stat.x, sy = y - panel.y - layout.stat.y;
        for (int i = 0; i < kPanelHoverAreaCount; ++i) {
            const PanelHoverArea& a = kPanelHoverAreas[i];
            bool hit = false;
            switch (a.kind) {
                case PanelHoverKind::kStatInner: hit = sx >= a.x0 && sx <= a.x1 && sy >= a.y0 && sy <= a.y1; break;
                case PanelHoverKind::kStat: hit = offsetBy(layout.stat, panel.x, panel.y).contains(x, y); break;
                case PanelHoverKind::kLeader: hit = offsetBy(layout.portrait, panel.x, panel.y).contains(x, y); break;
                case PanelHoverKind::kTerrain:
                    hit = offsetBy(layout.terrainThumb, panel.x, panel.y).contains(x, y);
                    break;
            }
            if (hit) return side * kPanelHoverAreaCount + i;
        }
        return -1;
    }
    return -1;
}

std::string BattleHud::panelHoverHint(int area) const {
    if (area < 0) return "";
    const int side = area / kPanelHoverAreaCount;
    // 0042ae30: the panel showing the other side's unit has no hint when
    // empty; neither panel has one while its own stat row is expanded
    // (ui_IsUnitDataExpanded 0047bee0).
    if (side != currentSide_ && lastSelected_[size_t(side)].value_or(-1) < 0) return "";
    if (rowExpanded(side, PanelRow::kStat)) return "";
    // string_7.txt 103 / 104 / 106, verbatim.
    switch (kPanelHoverAreas[area % kPanelHoverAreaCount].kind) {
        case PanelHoverKind::kStat: return "Toggle Unit Data";
        case PanelHoverKind::kLeader: return "Toggle Leader Data";
        case PanelHoverKind::kTerrain: return "Toggle Terrain Data";
        case PanelHoverKind::kStatInner: return "";  // strings 96-102, not ported
    }
    return "";
}

bool BattleHud::handleEvent(const UiEvent& e, Camera& cam) {
    if (e.type == UiEvent::MouseMove) {
        hoverX_ = e.x;
        hoverY_ = e.y;
        // 0044fa80 redispatches only on an area change; leaving every area
        // (-1) resets the bar to blank, whatever it held.
        if (const int area = panelHoverAreaAt(e.x, e.y); area != panelHoverArea_) {
            panelHoverArea_ = area;
            panelHint_ = panelHoverHint(area);
            if (area < 0) mapHint_.clear();
        }
        if (minimapDragging_) minimapRect_ = clampedMinimapRect(e.x - dragOffsetX_, e.y - dragOffsetY_);
        return coversPoint(e.x, e.y);
    }

    if (e.type == UiEvent::MouseDown) {
        const Rect titleBar{minimapRect_.x, minimapRect_.y, minimapRect_.w, kMinimapTitleH};
        if (titleBar.contains(e.x, e.y)) {
            minimapFocused_ = true;
            minimapDragging_ = true;
            dragOffsetX_ = e.x - minimapRect_.x;
            dragOffsetY_ = e.y - minimapRect_.y;
            return true;
        }
        const Rect content = minimapContentRect();
        if (content.contains(e.x, e.y)) {
            minimapFocused_ = true;
            const int col = std::clamp((e.x - content.x) / kMinimapHexPx, 0, std::max(0, mapCols_ - 1));
            const int row = std::clamp((e.y - content.y) / kMinimapHexPx, 0, std::max(0, mapRows_ - 1));
            cam.scrollTo(col, row);
            return true;
        }
        // The rest of the minimap window (its frame) still takes the click.
        if (minimapRect_.contains(e.x, e.y)) return true;
        // battlefield.md: "reverts on clicking the main map" -- any click
        // outside the whole minimap window (title bar or content) drops focus.
        minimapFocused_ = false;

        // A left click on a panel row's own sub-rect toggles that row
        // (state_BuildPhaseControls 0043d060: each zone is the whole element
        // rect; WM_LBUTTONDOWN sends 0x502 with the zone id -> FUN_00478b00).
        // Right-click is reserved for unit selection (battlefield.md's
        // "Selection model"), matching buttonClicked's !e.rightButton gate.
        if (!e.rightButton) {
            for (int side = 0; side < 2; ++side) {
                const PanelLayout& layout = side == 0 ? kLeftLayout : kRightLayout;
                const Rect panel = panelRect(side);
                const struct { Rect rect; PanelRow row; } zones[kPanelRows] = {
                    {layout.portrait, PanelRow::kLeader},
                    {layout.stat, PanelRow::kStat},
                    {layout.terrainThumb, PanelRow::kTerrain}};
                for (const auto& z : zones) {
                    if (offsetBy(z.rect, panel.x, panel.y).contains(e.x, e.y)) {
                        toggleRow(side, z.row);
                        // Only the left stat zone (0x350, 478721-478727)
                        // also resets the message bar; the right one (0x351,
                        // 44e19c-44e1be) does not.
                        if (side == 0 && z.row == PanelRow::kStat) panelHint_.clear();
                        return true;
                    }
                }
            }
        }
        return bottomBarRect().contains(e.x, e.y);
    }

    if (e.type == UiEvent::MouseUp) {
        const bool wasDragging = minimapDragging_;
        minimapDragging_ = false;
        return wasDragging || coversPoint(e.x, e.y);
    }

    return false;
}

void BattleHud::toggleRow(int side, PanelRow row) {
    if (side < 0 || side > 1) return;
    const bool empty = lastSelected_[size_t(side)].value_or(-1) < 0;
    bool& on = rowExpanded_[size_t(side)][size_t(row)];
    on = empty || !on;
}

void BattleHud::toggleAllRows(int side) {
    for (const PanelRow row : {PanelRow::kLeader, PanelRow::kStat, PanelRow::kTerrain}) toggleRow(side, row);
}

void BattleHud::render(AppContext& ctx, IndexedFramebuffer& fb, const BattleModel& model,
                       const Camera& cam) const {
    drawBottomBar(ctx, fb);
    const bool night = nightNow(ctx, model);
    for (int side = 0; side < 2; ++side) drawUnitPanel(ctx, fb, model, side, night);
    drawMinimap(ctx, fb, model, cam);
}

void BattleHud::drawBottomBar(AppContext& ctx, IndexedFramebuffer& fb) const {
    // Bar background first -- everything else this function draws layers on
    // top. Fidelity fix, live-session findings #1 ("bottom bar not flush --
    // map visible below the strip") and #2 ("panel body is a solid maroon
    // fill"): both traced to the same root cause and fixed together. The
    // panel windows (74px) and the button-strip row (22px) don't union to
    // the parent bar's own CODE-EXACT 115px height (kBarH -- see this file's
    // "Bottom-bar geometry" citation), and SCRNPART.LBM has no further
    // content below its two button-strip rows (a scratch scan found the
    // sheet goes fully transparent/colorkey past source y=471) to explain
    // the remaining ~21px -- so the original's parent-window backdrop is
    // most plausibly just more of the SAME wood texture, not a distinct
    // asset. This tiles the confirmed-clean 640x74 wood band (kPanelBgSrcY's
    // citation above) down across the bar's full height: one full copy plus
    // a partial second (74+41=115) is enough, and the second copy is still
    // inside the sheet's own clean region (column-scanned the same way), so
    // no cutout/colorkey pixel from the sprite atlas below it can leak in.
    // The button strip and every panel foreground element still draw AFTER
    // this, unchanged, so they land on top of the real art instead of a flat
    // fill.
    const Rect bar = bottomBarRect();
    if (sheetLoaded_) {
        for (int y = bar.y; y < bar.y + bar.h; y += kPanelH) {
            const int h = std::min(kPanelH, bar.y + bar.h - y);
            blitImageRect(fb, sheet_, 0, kPanelBgSrcY, 640, h, 0, y);
        }
    } else {
        fillRect(fb, bar.x, bar.y, bar.w, bar.h, kWoodFillIndex);
    }

    // Button strip: side-mirrored composition (see the kTurnGroupSrc/
    // kBbGroupSrc citation above) -- two sub-blits of the same two source
    // blocks, swapped into the left/right destination slot per
    // currentSide_. The bar background fill just above already covers the
    // sheet-didn't-load case for this row too.
    //
    // KNOWN GAP (battlefield.md "Round-2 live-session findings... flag-plate
    // icon"): this relocates the SAME source pixels for both sides, so the
    // flag slot inside kTurnGroupSrc still shows the Confederate battle flag
    // on the Union side too -- SCRNPART.LBM bakes only one flag into the
    // strip row, not a per-side pair. Left open pending Item 4's own
    // investigation (not resolved this task).
    if (sheetLoaded_) {
        const int turnDestX = currentSide_ == 1 ? kLeftSlotX : kRightSlotX;
        const int bbDestX = currentSide_ == 1 ? kRightSlotX : kLeftSlotX;
        blitImageRect(fb, sheet_, kTurnGroupSrc.x, kTurnGroupSrc.y, kTurnGroupSrc.w, kTurnGroupSrc.h,
                     turnDestX, kButtonStripY);
        blitImageRect(fb, sheet_, kBbGroupSrc.x, kBbGroupSrc.y, kBbGroupSrc.w, kBbGroupSrc.h, bbDestX,
                     kButtonStripY);
    }

    // Stage 6 Task 8: undo button greys out when UndoStack::empty() --
    // see setUndoEnabled's own citation and drawDisabledStipple's honest
    // placeholder-visual caveat.
    if (!undoEnabled_) drawDisabledStipple(fb, buttonRect(kUndoButtonIndex, currentSide_));

    const FontAtlas* nameFont = ctx.menuFont.get();    // gold-ink names/message (FONTS.LBM kMenuFontSpec)
    // Fidelity fix, live-session finding #4 (gold-ink half -- see
    // drawUnitPanel's own font citation for the black-ink/kSmallFontSpec
    // half of the same finding): re-sampled re/oracle/13/17-*.png
    // pixel-for-pixel (a scratch compose_frame + palette-nearest-index pass)
    // against a scratch dump of FONTS.LBM's own two carved regions.
    // kMenuFontSpec's cells are baked solid gold (a soft internal shade
    // ramp, no black at all) -- matching the oracle's solid-gold message-
    // strip text, which this file used to draw with kSmallFontSpec (wrong:
    // would come out mostly black) or an explicit flat-color override
    // (wrong ink value, see kInkGold's own citation) before this fix.
    // drawTextPreserve (which keeps the sheet's own baked pixel colors) is
    // correct here, matching the real FUN_004d5760 preserve-ink mechanism
    // this whole file otherwise cites.
    if (nameFont) {
        const std::string msg = messageText();
        if (!msg.empty()) {
            const int w = nameFont->textWidthPreserve(msg);
            nameFont->drawTextPreserve(fb, kMessage.x + kMessage.w / 2 - w / 2, kMessage.y + 2, msg);
        }
    }
}

// The strip's selectors test the turn-schedule night flag on every paint
// (unit-panel-strip.md "Selectors"). TurnController::isNight re-reads TURNTIME.TXT,
// so the answer is kept per turn; a missing table reads as day.
bool BattleHud::nightNow(const AppContext& ctx, const BattleModel& model) const {
    if (model.state.turn != nightTurn_) {
        nightTurn_ = model.state.turn;
        try {
            nightValue_ = TurnController::isNight(ctx.paths, model.set.info, model.state);
        } catch (const std::exception&) {
            nightValue_ = false;
        }
    }
    return nightValue_;
}

void BattleHud::drawUnitPanel(AppContext& ctx, IndexedFramebuffer& fb, const BattleModel& model,
                              int side, bool night) const {
    // smallFont also serves the panel digits: drawPanelNumber reads the raw
    // strip at (0,0x19), so its sheet must be the whole FONTS.LBM.
    const FontAtlas* font = ctx.smallFont.get();       // black-ink digits (FONTS.LBM kSmallFontSpec)
    const FontAtlas* nameFont = ctx.menuFont.get();    // gold-ink names/message (FONTS.LBM kMenuFontSpec)
    const PanelLayout& layout = side == 0 ? kLeftLayout : kRightLayout;
    const Rect panel = panelRect(side);
    // `idx` indexes model.state.units; `u` (its roster record) is only read
    // for the org name, everything else comes off `bu`.
    // An empty panel draws nothing here: FUN_0049afd0 returns before any blit.
    const int idx = lastSelected_[size_t(side)].value_or(-1);
    if (idx < 0 || size_t(idx) >= model.state.units.size()) return;
    if (!font) return;
    const BattleUnit& bu = model.state.units[size_t(idx)];
    const Roster& roster = model.set.roster;
    // nullptr on a stale/out-of-range rosterIndex: only the org-name draw below
    // needs `u`; every other read in this method comes off `bu`.
    const UnitRecord* u = unitRecordOf(bu, roster);
    const LeaderBoxStats box = leaderBoxStats(model.state, bu);

    // Leader name and org name: two INDEPENDENT text draws at their own
    // pinned origins (FUN_0049aa30 -- see kLeaderNameX/kOrgNameX's citation
    // above), not one concatenated field. Gold ink (nameFont -- see
    // drawBottomBar's own nameFont citation above), not black.
    if (nameFont) {
        // FUN_0049aa30's leader slot reads the leader box's own record (0044b7a0,
        // leaderBoxStats): the attached org's commander for a current-side unit.
        // With row 0 on it shows that leader's rank name (g_RankTable[+0x64] + 4,
        // RANK.TXT col 1), else the name. A minted leader (00462f90,
        // rules/leader_replacement.cpp) sits past roster.leaders (state.leaders
        // grew; the roster is immutable) and has no generated name, so it draws
        // no name; its rank resolves like any other.
        const int leaderIdx = box.leaderIdx;
        if (rowExpanded(side, PanelRow::kLeader)) {
            const int rankIdx = leaderIdx >= 0 ? model.state.leaders[size_t(leaderIdx)].rankIdx : -1;
            const auto& ranks = model.set.ranks.rows;
            if (rankIdx >= 0 && size_t(rankIdx) < ranks.size() && ranks[size_t(rankIdx)].raw.size() > 1)
                nameFont->drawTextPreserve(fb, panel.x + kLeaderNameX[side], panel.y + kNameY,
                                           ranks[size_t(rankIdx)].raw[1]);
        } else if (leaderIdx >= 0 && size_t(leaderIdx) < roster.leaders.size()) {
            nameFont->drawTextPreserve(fb, panel.x + kLeaderNameX[side], panel.y + kNameY,
                                       roster.leaders[size_t(leaderIdx)].name);
        }
        // FUN_0049aa30: with the unit-data toggle on, the org slot shows roster
        // +0x34, .UDT field 3 (commandStructure).
        if (expandedView(side)) {
            if (u)
                nameFont->drawTextPreserve(fb, panel.x + kOrgNameX[side], panel.y + kNameY, u->commandStructure);
        } else if (const int orgIdx = u ? roster.orgIndex(*u) : -1; orgIdx >= 0) {
            nameFont->drawTextPreserve(fb, panel.x + kOrgNameX[side], panel.y + kNameY,
                                       roster.orgs[size_t(orgIdx)].name);
        }
    }

    // The stat sub-rect: ui_DrawUnitStatBlock (0049d120), in its paint order
    // (unit-panel-strip.md "Draw list"), or with the unit-data toggle on
    // ui_DrawUnitStatBlockExpanded (0049c5e0), which replaces it entirely.
    const Rect statRect = offsetBy(layout.stat, panel.x, panel.y);
    const int sx = statRect.x, sy = statRect.y;

    // FP: the live fire estimate (rules/fire_estimate.h), shown in both views.
    // This panel's side picks Own vs Enemy; the other panel's selection stands
    // in for the original's designated target (fire_estimate.h). Needs the
    // combat tables.
    std::optional<int> fp;
    if (unitTypes_ && weapons_) {
        const bool ownPanel = side == model.state.currentSide;
        const int referenceIdx = lastSelected_[size_t(model.state.currentSide)].value_or(-1);
        const int difficulty = rulesDifficulty(ctx.prefs);  // 00466190's arm
        fp = ownPanel ? fireEstimateForOwnUnit(model.state, idx, *unitTypes_, *weapons_, difficulty)
                      : fireEstimateForEnemyUnit(model.state, idx, referenceIdx, *unitTypes_, *weapons_, difficulty);
    }

    if (expandedView(side)) {
        drawExpandedStatBlock(fb, *font, model, bu, side, sx, sy, fp);
    } else {
        // 0. Plate: FUN_0049afd0 draws base + state at the sub-rect origin first.
        // 1. Icon column: boot, supply, rifleman.
        if (sheetLoaded_) {
            const CellXY plate = kPlateSrc[side][0];
            blitImageRect(fb, sheet_, plate.x, plate.y, kPlateW, kPlateH, sx, sy);
            for (const IconCell& c : kIconCells)
                blitImageRect(fb, sheet_, kIconSrcX[side], c.srcY, kIconW, c.h, sx + kIconDstX, sy + c.dstY);
        }

        // 2. MP, hidden at 20000 and up.
        if (bu.mp < kMovePointsHidden) drawPanelNumber(fb, *font, sx + kMpX, sy + kMpY, bu.mp, 3);

        // 3. FP.
        if (fp) drawPanelNumber(fb, *font, sx + kFpX, sy + kFpY, *fp, 3);

        // 4. Unit-type card. Frame 26 (night, card 13) has no source cell: skipped.
        if (weapSheetLoaded_ && unitTypes_) {
            const int frame = unitTypeCardFrame(bu, *unitTypes_, night);
            if (frame < 2 * kCardsPerRow) {
                const int srcX = kCardBaseX[side] + (frame % kCardsPerRow) * kWeapCellW;
                const int srcY = frame < kCardsPerRow ? kCardDayY : kCardNightY;
                blitImageRect(fb, weapSheet_, srcX, srcY, kWeapCellW, kWeapCellH, sx + kCardX, sy + kCardY);
            }
        }

        // 5. Strength: combat_DrlEffectiveStrength (displayedStrength).
        const int strength = displayedStrength(bu);
        drawPanelNumber(fb, *font, sx + kStrengthNumX, sy + kStrengthNumY, strength, 4);

        // 6-8. Figurines, painted morale, org, health.
        if (weapSheetLoaded_) {
            const struct { Figurine kind; int frame; } figs[3] = {
                {kMoraleFig, moraleFigurineFrame(bu.stat9, night)},
                {kOrgFig, orgFigurineFrame(bu.stat7, night)},
                {kHealthFig, healthFigurineFrame(bu.stat8, night)}};
            for (const auto& f : figs) {
                const int srcX = kFigurineGroupX[side][f.kind] + (f.frame % 4) * kWeapCellW;
                const int srcY = f.frame < 4 ? kFigurineDayY : kFigurineNightY;
                blitImageRect(fb, weapSheet_, srcX, srcY, kWeapCellW, kWeapCellH, sx + kFigurineX[f.kind],
                             sy + kFigurineY);
            }
        }
        if (sheetLoaded_) {
            // 9. Supply pips (FUN_0049dd30): supply/5 full, then supply%5 single.
            int pipX = sx + kPipX;
            for (int i = 0; i < bu.supply / 5; ++i, pipX += kPipFullStep)
                blitImageRect(fb, sheet_, kPipFullSrcX[side], kPipSrcY, kPipW, kPipH, pipX, sy + kPipY,
                             /*colorKey0=*/true);
            for (int i = 0; i < bu.supply % 5; ++i, pipX += kPipSingleStep)
                blitImageRect(fb, sheet_, kPipSingleSrcX[side], kPipSrcY, kPipW, kPipH, pipX, sy + kPipY,
                             /*colorKey0=*/true);

            // 10. Meters (FUN_0049c3f0): frames, then morale, org, health fills.
            for (const int mx : kMeterX)
                blitImageRect(fb, sheet_, kMeterFrameSrcX, kStripCellSrcY, kMeterFrameW, kMeterFrameH, sx + mx,
                             sy + kMeterFrameY);
            const struct { int x, value, tier; } meters[3] = {
                {kMeterX[2], bu.stat9, kMoraleFillTier},
                {kMeterX[0], bu.stat7, meterFillTier(bu.stat7)},
                {kMeterX[1], bu.stat8, meterFillTier(bu.stat8)}};
            for (const auto& mt : meters)
                stampVerticalBar(fb, sheet_, kMeterFillSrcX + 3 * mt.tier, kMeterFrameW, mt.value, sx + mt.x,
                                 sy + kMeterBaseY);

            // 11. Strength bar (FUN_0049c310): current men, then effective strength.
            stampVerticalBar(fb, sheet_, kStrengthMenSrcX, kStrengthW, strengthBarValue(bu.men, bu.origMen),
                             sx + kStrengthBarX, sy + kStrengthBarBaseY);
            stampVerticalBar(fb, sheet_, kStrengthEffSrcX, kStrengthW, strengthBarValue(strength, bu.origMen),
                             sx + kStrengthBarX, sy + kStrengthBarBaseY);
        }
    }

    // Portrait slot: with row 0 on, FUN_004798a0 calls the leader box
    // (FUN_0049ba10) instead of the portrait (FUN_0049c080).
    const Rect portraitRect = offsetBy(layout.portrait, panel.x, panel.y);
    if (rowExpanded(side, PanelRow::kLeader)) {
        drawLeaderBox(fb, *font, box, side, portraitRect.x, portraitRect.y);
    } else {
        // Plate: FUN_0049afd0 draws the row's base + state cell (state 1) at the
        // sub-rect origin, after its no-unit early return (as for the stat plate).
        if (sheetLoaded_) {
            const CellXY plate = kPortraitPlateSrc[side];
            blitImageRect(fb, sheet_, plate.x, plate.y, kLeaderBoxPlateW, kLeaderBoxPlateH, portraitRect.x,
                         portraitRect.y);
        }
        // Leader portrait (Round-3 Item 1): 0049c080 reads the portrait id
        // through FUN_0049d720 = FUN_0044b7a0(unit) + 0x7c, the same gated
        // record as the name strip and the leader box (box.leaderIdx), and blits
        // it at sub-rect +2,+2 (render_DrawTileCell). Real blit when that leader
        // resolves AND that side's sheet loaded. With no portrait the plate stays
        // empty (the original asserts on a missing sprite); the gold frame is only
        // the fallback for a SCRNPART that failed to load. CLEADER.LBM for
        // Confederate leaders, ULEADER.LBM for Union, keyed off the UNIT's own side (bu.side, Task 6), same
        // convention the briefing screen's rebLeaderGfxId/unionLeaderGfxId
        // split uses. A minted replacement leader (00462f90) has no roster row, so it gets
        // the bare plate but still its sabres (its I values are real) -- the same
        // no-portrait gap as before; the original draws both from +0x7c.
        const int leaderIdx = box.leaderIdx;
        const bool portraitSheetLoaded = bu.side == 0 ? confedPortraitLoaded_ : unionPortraitLoaded_;
        // A minted leader (00462f90, rules/leader_replacement.cpp) has no roster row, so
        // no portrait, like an HQ-less unit.
        if (leaderIdx >= 0 && size_t(leaderIdx) < roster.leaders.size() && portraitSheetLoaded) {
            const IndexedImage& portraitSheet = bu.side == 0 ? confedPortraits_ : unionPortraits_;
            blitLeaderPortrait(fb, portraitSheet, roster.leaders[size_t(leaderIdx)].portraitGfxId,
                              portraitRect.x + kCellInset, portraitRect.y + kCellInset);
        } else if (!sheetLoaded_) {
            drawFrame(fb, portraitRect.x, portraitRect.y, portraitRect.w, portraitRect.h, kInkGold);
        }
        // FUN_0049d7e0, after the portrait: the leader-rating sabres.
        if (sheetLoaded_) {
            const LeaderRatingMarks marks = leaderRatingMarks(box);
            int y = portraitRect.y + kSabreFirstY;
            auto sabre = [&](const CellXY& src) {
                blitImageRect(fb, sheet_, src.x, src.y, kSabreW, kSabreH, portraitRect.x + kSabreX, y,
                             /*colorKey0=*/true);
                y -= kSabreStepY;
            };
            for (int i = 0; i < marks.full; ++i) sabre(kSabreFullSrc[side]);
            if (marks.half) sabre(kSabreHalfSrc[side]);
        }
    }

    // Terrain thumbnail (Round-3 Item 2): real blit when a TileSet is
    // attached AND the unit's own hex resolves a TerrFx (see this file's own
    // terrainThumbCellIndex citation, and gamedata::effectiveTerrFxMask's
    // own citation, for the selection proxy). The 71x30 cell goes at sub-rect
    // +2,+2 (FUN_0049b890's render_DrawTileCell), inside the plate's 2px border.
    const Rect thumbRect = offsetBy(layout.terrainThumb, panel.x, panel.y);
    // Plate: FUN_0049afd0 draws row 2's base + state cell at the sub-rect origin,
    // after its no-unit early return.
    if (sheetLoaded_) {
        const CellXY plate = kTerrainPlateSrc[side][rowExpanded(side, PanelRow::kTerrain) ? 1 : 0];
        blitImageRect(fb, sheet_, plate.x, plate.y, kTerrainPlateW, kTerrainPlateH, thumbRect.x, thumbRect.y);
    }
    bool thumbDrawn = false;
    if (tiles_ && terrainSheetLoaded_) {
        if (const MapHex* hex = hexAtId(model.set.map, bu.hexId)) {
            if (const auto terrFx = effectiveTerrFxMask(*hex, tiles_->infoTable())) {
                if (const auto cellIdx = terrainThumbCellIndex(*terrFx)) {
                    const int cx = *cellIdx % kTerrainThumbCols;
                    const int cy = *cellIdx / kTerrainThumbCols;
                    const int dx = thumbRect.x + kCellInset, dy = thumbRect.y + kCellInset;
                    blitImageRect(fb, terrainSheet_, cx * kTerrainThumbCellW, cy * kTerrainThumbCellH,
                                 kTerrainThumbCellW, kTerrainThumbCellH, dx, dy);
                    thumbDrawn = true;
                }
            }
        }
    }
    // The gold frame is only the fallback for a SCRNPART that failed to load.
    if (!thumbDrawn && !sheetLoaded_) drawFrame(fb, thumbRect.x, thumbRect.y, thumbRect.w, thumbRect.h, kInkGold);
    // Row 2 on: FUN_0049b420 draws the same thumbnail (FUN_0049b890's call),
    // then its three text lines over it (the state-2 plate above differs from
    // state 1 only under the thumbnail).
    if (rowExpanded(side, PanelRow::kTerrain)) drawTerrainData(fb, model, bu, thumbRect.x, thumbRect.y);

    // Mode/orders icon plate (Stage 11 Task 5, orders.md "1b. Charge" §2's
    // own input_GetSelectedUnitMode pin): a 4-cell family blitted from
    // SCRNPART.LBM -- none/charge-off/charge-on/rally-bugle, the charge pair
    // mirrored per side (selectedUnitMode/modeIconSrcRect's own citations
    // have the full ladder/cell layout). Frame-only fallback (art still
    // deferred) when the sheet or the combat tables aren't attached,
    // matching every other best-effort art degrade in this file.
    const Rect modeIconRect = offsetBy(layout.modeIcon, panel.x, panel.y);
    if (sheetLoaded_ && unitTypes_) {
        const UnitPanelMode mode = selectedUnitMode(model.state, idx, *unitTypes_);
        const Rect src = modeIconSrcRect(mode, chargeArmed_[size_t(side)], side);
        blitImageRect(fb, sheet_, src.x, src.y, src.w, src.h, modeIconRect.x, modeIconRect.y);
    } else {
        drawFrame(fb, modeIconRect.x, modeIconRect.y, modeIconRect.w, modeIconRect.h, kInkGold);
    }
}

void BattleHud::drawTerrainData(IndexedFramebuffer& fb, const BattleModel& model, const BattleUnit& bu, int tx,
                                int ty) const {
    if (!terrainFont_) return;
    const MapHex* hex = hexAtId(model.set.map, bu.hexId);
    if (!hex) return;  // the original's no-unit path returns at hex == -1
    const TerrainDataText text = unitTypes_ && tileInfo_ && terrFx_ && transFx_
                                     ? terrainDataText(bu, *hex, *unitTypes_, model.set.map, *tileInfo_, *terrFx_,
                                                       *transFx_)
                                     : TerrainDataText{terrainHeightLine(*hex), {}, {}};
    const std::string* lines[3] = {&text.height, &text.cover, &text.morale};
    for (size_t i = 0; i < 3; ++i)
        if (!lines[i]->empty()) terrainFont_->drawTextPreserve(fb, tx + kTerrainTextX, ty + kTerrainTextY[i], *lines[i]);
}

// FUN_0049ba10, in its paint order: plate, then per row the label, the value and
// the delta. Not ported: the pips (FUN_0049bf60, #140).
void BattleHud::drawLeaderBox(IndexedFramebuffer& fb, const FontAtlas& font, const LeaderBoxStats& box, int side,
                              int px, int py) const {
    if (sheetLoaded_) {
        const CellXY plate = kLeaderBoxPlateSrc[side];
        blitImageRect(fb, sheet_, plate.x, plate.y, kLeaderBoxPlateW, kLeaderBoxPlateH, px, py);
    }
    for (size_t row = 0; row < 4; ++row) {
        const int y = py + kLeaderBoxRowY[row];
        drawTextRightAligned(fb, font, px + kLeaderBoxLabelX, y, kLeaderBoxLabels[row]);
        if (row == 3) {
            if (box.health) drawPanelNumber(fb, font, px + kLeaderBoxValueX, y, *box.health, 2);
            continue;
        }
        drawPanelNumber(fb, font, px + kLeaderBoxValueX, y, box.value[row], 2);
        // The signed delta: '-' is a non-digit and takes the empty blank cell, so
        // only the red strip marks the sign.
        const int d = box.delta[row];
        if (const auto dx = leaderBoxDeltaX(d))
            drawPanelNumber(fb, font, px + *dx, y, d, 2, d > 0 ? kOliveDigitStripX : kRedDigitStripX);
    }
}

// ui_DrawUnitStatBlockExpanded (0049c5e0), in its paint order. Not ported: the
// per-paint morale recompute (#103) and the FUN_004b79b0 early-out (unpinned).
void BattleHud::drawExpandedStatBlock(IndexedFramebuffer& fb, const FontAtlas& font, const BattleModel& model,
                                      const BattleUnit& bu, int side, int sx, int sy,
                                      std::optional<int> fp) const {
    // Plate, state 2.
    if (sheetLoaded_) {
        const CellXY plate = kPlateSrc[side][1];
        blitImageRect(fb, sheet_, plate.x, plate.y, kPlateW, kPlateH, sx, sy);
    }

    // Weapon picture and text (the weapon row is roster +0x68's WEAPON.TXT row).
    if (weapons_) {
        if (const auto cell = weaponPictureCell(weaponIntCol(bu, *weapons_, "Graphic ID", 0)); cell && weapSmlLoaded_)
            blitImageRect(fb, weapSml_, kWeapSmlCellW * (*cell / kWeapSmlRows), kWeapSmlCellH * (*cell % kWeapSmlRows),
                          kWeapSmlCellW, kWeapSmlCellH, sx + kWeapPicX, sy + kWeapPicY, /*colorKey0=*/true);
        const WeaponTextLines lines =
            weaponTextLines(weaponIntCol(bu, *weapons_, "Range", 0), weaponIntCol(bu, *weapons_, "Power", 0),
                            weaponIntCol(bu, *weapons_, "HandtoHand", 0));
        const std::string name = cellStringAt(*weapons_, bu.weaponIdx, findColumn(*weapons_, "Nickname"), "");
        // The name goes through FUN_004d5760 (0049c7ab / 0049c881), which kerns.
        font.drawTextPreserve(fb, sx + kWeapNameX, sy + (lines.nameOnTop ? kWeapUpperY : kWeapLowerY), name);
        drawTextRightAligned(fb, font, sx + kWeapNumX, sy + kWeapUpperY, lines.upper);
        drawTextRightAligned(fb, font, sx + kWeapNumX, sy + kWeapLowerY, lines.lower);
    }

    // Labels and values.
    auto stat = [&](const ExpandedStat& st, std::optional<int> value) {
        font.drawTextPreserve(fb, sx + st.labelX, sy + st.labelY, st.label, /*kern=*/false);
        if (value) drawPanelNumber(fb, font, sx + st.valueX, sy + st.labelY, *value, st.width);
    };
    stat(kOrgStat, bu.stat7);
    stat(kHlthStat, bu.stat8);
    stat(kMorStat, bu.stat9);
    stat(kQualStat, bu.stat10);
    stat(kExpStat, bu.stat11);
    stat(kMenStat, bu.origMen);
    drawPanelNumber(fb, font, sx + kMenNowX, sy + kMenStat.labelY, bu.men, kMenStat.width);
    stat(kMpStat, bu.mp < kMovePointsHidden ? std::optional<int>(bu.mp) : std::nullopt);
    stat(kSpStat, bu.supply);
    stat(kFpStat, fp);

    // Underlines: Org / Hlth sitting at the rest/dig-in leader cap.
    const std::array<bool, 2> underline = statCapUnderlines(model.state, bu);
    const struct { bool on; int value, y; } marks[2] = {{underline[0], bu.stat7, kOrgStat.labelY},
                                                        {underline[1], bu.stat8, kHlthStat.labelY}};
    for (const auto& m : marks)
        if (m.on)
            font.drawTextPreserve(fb, sx + kUnderlineX, sy + m.y + kUnderlineDy,
                                  std::string(std::to_string(m.value).size(), '-'), /*kern=*/false);
}

void BattleHud::drawMinimap(AppContext& ctx, IndexedFramebuffer& fb, const BattleModel& model,
                            const Camera& cam) const {
    const Rect mm = minimapRect_;
    const Rect titleBar{mm.x, mm.y, mm.w, kMinimapTitleH};
    if (minimapFocused_) {
        ctx.style.drawSelectionBar(fb, titleBar);
    } else {
        ctx.style.drawButtonFace(fb, titleBar, /*pressed=*/false, /*focused=*/false, /*enabled=*/true);
    }
    if (ctx.smallFont && ctx.menuFont) {
        // Title = the .MPF description upper-cased (battlefield.md;
        // docs/formats/mpf.md's own field table: "overview-map title, shown
        // over the Overview Map in-game" -- this IS the minimap title
        // verbatim, not a stand-in). MapInfo::description carries it
        // (gamedata/scenario.h) -- model.set.map.info.description.
        std::string title = model.set.map.info.description;
        for (char& c : title) c = char(std::toupper(uint8_t(c)));
        // FIX (playtest bug 5b): clip the caption to the title-bar width the
        // same way the original's Win32 overview window does (GDI clips a
        // caption to the client rect). The minimap window sizes itself from the
        // map's hex count (mapCols*3+2 wide -- DRLOverviewWindowClass, resetMinimap
        // above), so a small map (Allatoona is 25x20 -> a 77px window) can't fit
        // the full name; the old unclipped draw ran the text off the window and
        // off the right of the screen. Drop trailing whole glyphs until it fits
        // (4px left inset + a 2px right pad).
        const int maxTitleW = titleBar.w - 6;
        while (!title.empty() && ctx.menuFont->textWidth(title) > maxTitleW) title.pop_back();
        ctx.menuFont->drawText(fb, titleBar.x + 4, titleBar.y + 2, title, ctx.style.selectedTextColor());
    }

    const Rect content = minimapContentRect();
    // Flat fallback FIRST (kTerrainFillIndex's own citation) -- real per-hex
    // terrain, where attachTileSet() gave us a TileSet and a given hex's tile
    // resolves, draws on top of it below, the same "background fill, real
    // content layers over it" pattern the bar background uses above.
    fillRect(fb, content.x, content.y, content.w, content.h, kTerrainFillIndex);

    // Real minimap terrain: tile_set.h's own citation on minimapCellForTileId
    // -- battlefield.md's pinned FUN_00431da0 walks every hex and draws the
    // BASE tile, then its up-to-4 overlay tiles (list3, 99999 sentinel
    // skipped), all at the minimap's 3px/hex pitch; terrain-MOD cells are NOT
    // part of that walk, so ModifierCells gets no minimap tier here, matching
    // the pin. Storage is column-major (`col*mapRows_ + row` -- same indexing
    // MapRenderer's renderTerrain uses, corpus_gamedata_test.cpp's own
    // orientation check). Whole map, not just the camera's visible window --
    // this is a thumbnail of everything, unlike the main map's viewport-
    // limited sweep.
    if (tiles_) {
        for (int col = 0; col < mapCols_; ++col) {
            for (int row = 0; row < mapRows_; ++row) {
                const MapHex& hex = model.set.map.hexes[size_t(col) * size_t(mapRows_) + size_t(row)];
                const int dx = content.x + col * kMinimapHexPx;
                const int dy = content.y + row * kMinimapHexPx;
                if (const auto base = tiles_->minimapCellForTileId(hex.tileId))
                    blitImageRect(fb, *base->sheet, base->srcX, base->srcY, base->w, base->h, dx, dy,
                                 /*colorKey0=*/true);
                for (const int overlayId : hex.list3) {
                    if (overlayId == kNoOverlayId) continue;
                    if (const auto overlay = tiles_->minimapCellForTileId(overlayId))
                        blitImageRect(fb, *overlay->sheet, overlay->srcX, overlay->srcY, overlay->w,
                                     overlay->h, dx, dy, /*colorKey0=*/true);
                }
            }
        }
    }

    // Task 6: model.state.units (buildBattleState's placed-only subset) --
    // no more manual off-board/reinforcement filter here, since the state
    // build already applied the identical gate (rules/battle_state.h's
    // three-way split).
    for (const BattleUnit& bu : model.state.units) {
        const int col = HexGeometry::colOf(bu.hexId);
        const int row = HexGeometry::rowOf(bu.hexId);
        if (col < 0 || col >= mapCols_ || row < 0 || row >= mapRows_) continue;
        const int dx = content.x + col * kMinimapHexPx;
        const int dy = content.y + row * kMinimapHexPx;
        fillRect(fb, dx, dy, kMinimapHexPx, kMinimapHexPx, bu.side == 0 ? kRedDotIndex : kBlueDotIndex);
    }

    const Rect vp = minimapViewportRect(cam);
    drawFrame(fb, vp.x, vp.y, vp.w, vp.h, kViewportInk);
}

}  // namespace cwg2
