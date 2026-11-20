#include "shell/screens/battle_hud.h"

#include <algorithm>
#include <cassert>
#include <cctype>
#include <cmath>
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
#include "shell/screens/select_common.h"
#include "ui/font_atlas.h"
#include "ui/leader_portrait.h"

namespace cwg2 {

// gamedata/roster.h's organizationStrength() carries the full derivation --
// hoisted there (Stage 6 Task 8.5 quality-review fold-in) since rules/
// orders.cpp's resupply-cost formula needs the identical computation and
// `cwg2_rules` can't reach into shell/. Task 6: reads BattleUnit's own
// stat7/stat8 (buildBattleState's byte-identical mirror of roster u7/u8,
// combat.md's Dyntrace stat-cluster map) instead of the roster UnitRecord
// directly -- same values, same formula, just sourced from the mutable
// battle-state copy.
//
// REVERTED (Stage 6 Task 11 Step 3b, battle_hud.h's own citation): `u.men`
// (current, casualty-adjusted strength), NOT `u.origMen` (starting/TOE
// strength) -- combat.md's "Dyntrace 2026-07-11" section proved
// `FUN_00475180`'s own `+0xbc` read is the CURRENT-men field, correcting
// the earlier (commit 3046aaa) `+0xb8`/`+0xbc` field-identity swap. Verified
// against the port itself this task, not just re-cited from the RE notes --
// see battle_hud_test.cpp's own scripted-casualty test.
int displayedStrength(const BattleUnit& u) {
    return organizationStrength(u.stat7, u.stat8, u.men);
}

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

// Leader name / org name text ORIGINS (not rects -- FUN_004d5760, the
// preserve-ink text draw, takes no width). CODE-EXACT, FUN_0049aa30 (called
// once per repaint from FUN_00478950, separately from FUN_0049afd0's
// sub-element loop above -- a distinct draw pass, which is why id 0x35b/
// 0x35c above is a red herring for this). Two FUN_004d5760 calls per side:
// the first at (local_d4,0x3f)=(7,63)/(20,63), drawing `iVar3+4` where iVar3
// is FUN_0044b7a0(unitIdx)'s own leader-lookup result (a rank-table row
// instead, offset +4, if a display-mode toggle DAT_005286c8==2 -- that
// toggle isn't modeled here, this port always takes the leader-name branch);
// the second at (local_cc,0x3f)=(113,63)/(126,63), drawing
// `g_UnitDataTable[unitIdx].unk_0x4 + 8` (or +0x30 if another toggle
// DAT_005286d4==2, also not modeled) -- the unit's own org name. Two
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

// --- Stat-bar tiers (Stage 8, issue #8: Morale/Org/Health bars) ---------
// Org/Health: `re/export/decomp/0047a0c0_FUN_0047a0c0.c` (ui_StatBarColorTier,
// re/annotations/functions.d/ui.tsv:277, confidence=confirmed) is CODE-EXACT
// -- a monotonic 3-band threshold on the raw stat value: <0x28 (40) low,
// 0x28-0x3b (40-59) mid, >=0x3c (60) high. These are the REAL cutoffs, not a
// guess (a prior pass's "cutoffs unchased" framing here was wrong -- the
// function had already been opened and confirmed in the very same
// annotations pass that wrote that wording; corrected this fix round, issue
// #8 review). Every index below is a genuine SCRNPART.LBM palette entry (a
// scratch palette dump, this task, same method every other literal in this
// file cites), not an invented RGB: 80 (99,147,35, olive green) is the SAME
// real pixel kTerrainFillIndex above already samples, just under its own
// name for this unrelated use; the low/mid tiers reuse kRedDotIndex/kInkGold
// outright (already-cited real indices) rather than mint redundant new names
// for the same colors.
constexpr uint8_t kBarGoodIndex = 80;   // (99,147,35) -- high tier (>=60)
// kInkGold (126) doubles as the mid tier (40-59); kRedDotIndex (135) as the
// low tier (<40) -- see their own citations above.
//
// Morale is DIFFERENT: `re/export/decomp/0047a030_FUN_0047a030.c`
// (ui_MoraleBarColorSelect, ui.tsv:276) does not read stat9 (morale) at all
// -- it branches on the unit's own UNITTYPE.TXT class + formation state via
// FUN_00464d50/FUN_00464ca0, both of which call FUN_00464e00/FUN_004650b0:
// float10 formulas built from combat_DrlBuildLeaderInfluenceBlock plus two
// unported scale constants (_g_FormulaAttackNumberFriendlyScale/
// FinalScale). **PARTIAL wall, precisely (battlefield.md's own "panel
// review precision" correction -- an earlier draft of this comment said
// "genuine wall", which overstated it the same way the tier-cutoff claim
// above once did): FUN_00464d50 always runs first and only needs the
// leader-influence block's own `+0x70` slot -- already ported
// (leaderInfluenceValue, combat.h's own citation) -- so its `==0` branch
// (UNITTYPE.TXT col12/`+0x58`) IS reproducible today; only the ELSE branch
// (FUN_00464ca0 -> FUN_004650b0, the `+0x6c` slot) is genuinely unported.**
// This port keeps ONE fixed color anyway -- a deliberate call, not a missed
// shortcut: a branch-inconsistent partial reproduction (real colors for
// some unit types, invented for others) is worse than one honest fixed
// color, and doing it properly first needs two currently-unnamed
// UNITTYPE.TXT columns characterized rather than blind index reads. Per
// that fallback: the morale bar's fill uses a SINGLE fixed color (kInkGold,
// reusing this file's own neutral/deferred-state tone -- the same role it
// already plays for the portrait/terrain-thumb/mode-icon placeholder
// frames above) rather than an invented value-based traffic light. Height
// still tracks stat9 proportionally (ui_DrawVerticalBarMeter's own
// stamp-count rule, untouched by this predicate) -- that part IS faithful;
// only the original's colour-encodes-unit/mount-state behavior is left
// unported.
constexpr uint8_t kMoraleBarFixedIndex = kInkGold;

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

// kBarGoodIndex's own citation covers the tier-color sourcing (the REAL
// FUN_0047a0c0 cutoffs: <40 low, 40-59 mid, >=60 high); this just picks
// among the three by value. Org/Health only -- Morale does not use this
// (see kMoraleBarFixedIndex's own citation).
uint8_t statBarTierColor(int value) {
    if (value >= 60) return kBarGoodIndex;
    if (value >= 40) return kInkGold;
    return kRedDotIndex;
}

// Stage 8 (issue #8): a simple color-coded vertical bar meter, built from
// this file's own fillRect/drawFrame primitives -- the PORT-RULE's "port a
// simple bar using the port's existing rect/fill primitives (preferred if
// cheap)" option, since no dedicated bar widget exists anywhere in this
// codebase (a fresh grep at this task's start found none). `value` is a
// clamped 1-99 roster stat (stat7/stat8/stat9); the fill height mirrors
// ui_DrawVerticalBarMeter's own rule (battlefield.md: "stamps ceil(stat9/2)
// 1px rows") -- ceil(value/2), bottom-anchored inside the track, capped to
// the track's own interior height so an oversized rect never overflows its
// frame. An empty (0-value) bar still draws its frame, matching the
// strength-box/portrait/terrain-thumb "always show the frame" convention
// this file already uses for deferred/absent content. `fillColor` is the
// caller's choice, not computed in here -- Org/Health pass statBarTierColor
// (value)'s per-value tier; Morale (fix round, issue #8 review) passes the
// SINGLE fixed kMoraleBarFixedIndex instead, since its color isn't
// value-derived in the original (see that constant's own citation).
void drawStatBar(IndexedFramebuffer& fb, int x, int y, int w, int h, int value, uint8_t fillColor) {
    drawFrame(fb, x, y, w, h, kInkGold);
    const int clamped = std::clamp(value, 0, 99);
    const int interior = h - 2;
    const int fillH = std::min(interior, (clamped + 1) / 2);
    if (fillH > 0) fillRect(fb, x + 1, y + h - 1 - fillH, w - 2, fillH, fillColor);
}

}  // namespace

void BattleHud::load(const GameDataPaths& paths, bool night) {
    try {
        sheet_ = loadLbm(paths.picsDir() / "SCRNPART.LBM");
        sheetLoaded_ = true;
    } catch (const std::exception&) {
        sheetLoaded_ = false;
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
    return mapHint_;
}

bool BattleHud::handleEvent(const UiEvent& e, Camera& cam) {
    if (e.type == UiEvent::MouseMove) {
        hoverX_ = e.x;
        hoverY_ = e.y;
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
        // battlefield.md: "reverts on clicking the main map" -- any click
        // outside the whole minimap window (title bar or content) drops focus.
        if (!minimapRect_.contains(e.x, e.y)) minimapFocused_ = false;

        // Stage 8 (issue #8): a left click over either panel's own stat
        // sub-rect toggles that side's compact-bars/expanded-text view --
        // battlefield.md's Stage 8 section: the original reaches
        // ui_DrawUnitStatBlockExpanded via "message-bar hint id 103, 'Toggle
        // Unit Data'... clicking the stat-block area." Right-click is
        // reserved for unit selection everywhere else in this HUD/map
        // (battlefield.md's "Selection model"), so this gates on left only,
        // matching every other button in this file (buttonClicked's own
        // !e.rightButton gate).
        if (!e.rightButton) {
            for (int side = 0; side < 2; ++side) {
                const PanelLayout& layout = side == 0 ? kLeftLayout : kRightLayout;
                const Rect panel = panelRect(side);
                if (offsetBy(layout.stat, panel.x, panel.y).contains(e.x, e.y)) {
                    expandedView_[size_t(side)] = !expandedView_[size_t(side)];
                    return true;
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

void BattleHud::render(AppContext& ctx, IndexedFramebuffer& fb, const BattleModel& model,
                       const Camera& cam) const {
    drawBottomBar(ctx, fb);
    for (int side = 0; side < 2; ++side) drawUnitPanel(ctx, fb, model, side);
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

void BattleHud::drawUnitPanel(AppContext& ctx, IndexedFramebuffer& fb, const BattleModel& model,
                              int side) const {
    const FontAtlas* font = ctx.smallFont.get();       // black-ink digits (FONTS.LBM kSmallFontSpec)
    const FontAtlas* nameFont = ctx.menuFont.get();    // gold-ink names/message (FONTS.LBM kMenuFontSpec)
    if (!font) return;
    if (!lastSelected_[size_t(side)]) return;
    // `idx` indexes model.state.units (Task 6 -- previously roster.units
    // directly). `u` (the roster record it was built from, via rosterIndex
    // -- same variable name map_renderer.cpp's drawOccupant uses for the
    // identical join) stays for display-only reads (org name); position/
    // men/side/stat reads below come off `bu`.
    const int idx = *lastSelected_[size_t(side)];
    if (idx < 0 || size_t(idx) >= model.state.units.size()) return;
    const BattleUnit& bu = model.state.units[size_t(idx)];
    const Roster& roster = model.set.roster;
    // Ledger S7-6 fix (fold at next touch of this site, paid here): bounds-
    // checked the same way rules::unitTypeIdOf (battle_state.cpp) reads the
    // identical rosterIndex join -- a stale/out-of-range index degrades to
    // "no roster record" (only the org-name draw below needs `u`; every
    // other read in this method comes off `bu`), never a crash. The other
    // seven sites this ledger row's own census names stay OPEN -- this is
    // not the full hoist, just the one site this task's own diff touches.
    const UnitRecord* u =
        (bu.rosterIndex >= 0 && size_t(bu.rosterIndex) < roster.units.size())
            ? &roster.units[size_t(bu.rosterIndex)]
            : nullptr;

    const PanelLayout& layout = side == 0 ? kLeftLayout : kRightLayout;
    const Rect panel = panelRect(side);

    // Leader name and org name: two INDEPENDENT text draws at their own
    // pinned origins (FUN_0049aa30 -- see kLeaderNameX/kOrgNameX's citation
    // above), not one concatenated field. Gold ink (nameFont -- see
    // drawBottomBar's own nameFont citation above), not black.
    if (nameFont) {
        // bu.leaderIdx (Task 6): the same resolution roster.leaderIndex(u)
        // would produce, cached once by buildBattleState instead of
        // re-searching the roster's join table on every repaint. orgIndex
        // has no BattleUnit mirror (org attachment is authored-static, not
        // battle state -- map_renderer.cpp's drawOccupant makes the same
        // call), so that lookup stays on the roster.
        const int leaderIdx = bu.leaderIdx;
        // A minted leader (00462f90, rules/leader_replacement.cpp) points leaderIdx past
        // roster.leaders (state.leaders grew; the roster is immutable) -- such a
        // minted leader has no roster row, so draw no name (its generated name is
        // not built).
        if (leaderIdx >= 0 && size_t(leaderIdx) < roster.leaders.size())
            nameFont->drawTextPreserve(fb, panel.x + kLeaderNameX[side], panel.y + kNameY,
                                       roster.leaders[size_t(leaderIdx)].name);
        const int orgIdx = u ? roster.orgIndex(*u) : -1;
        if (orgIdx >= 0)
            nameFont->drawTextPreserve(fb, panel.x + kOrgNameX[side], panel.y + kNameY,
                                       roster.orgs[size_t(orgIdx)].name);
    }

    // Boot (movement) number -- rifle/ammo number deferred (no corpus-pinned
    // UDT field; see class doc). Fidelity fix, live-session finding #4
    // (black-ink half -- see drawBottomBar's own nameFont citation for the
    // gold-ink/kMenuFontSpec half of the same finding): kSmallFontSpec's
    // cells are baked black with a small gold highlight accent baked into
    // every glyph -- matching the oracle's black "18"/"31"/"781" digits
    // exactly, so drawTextPreserve (which keeps the sheet's own baked pixel
    // colors) is already correct here and needed no change.
    const Rect statRect = offsetBy(layout.stat, panel.x, panel.y);
    font->drawTextPreserve(fb, statRect.x + 2, statRect.y + 2, std::to_string(bu.mp));

    // FP (fire-estimate) number -- battlefield.md "the 'ammo' HUD number",
    // REFRAMED (Stage 6 Task 11) as the live `combat_FireEstimateForOwnUnit`/
    // `ForEnemyUnit` result (rules/fire_estimate.h), drawn at `FUN_0049d120`'s
    // own second-number slot: after the boot number (record +0xa0, at y+7),
    // a second number at y+0x2f/x+10 (battlefield.md's own citation) -- this
    // port places it a proportional second row below the boot number within
    // the SAME statRect (y+22), not a byte-exact pixel offset (this panel's
    // rects are already a port-specific layout, not code-exact throughout).
    // Own vs Enemy selection: `side` here is the PANEL side (whichever unit
    // was last selected FROM that side -- noteSelection()'s own citation,
    // NOT necessarily model.state.currentSide). When this panel shows the
    // currently-acting side's own unit, call the Own variant; otherwise
    // Enemy, with the OTHER panel's own last selection standing in for
    // DAT_005e1730/g_DefendingUnitNum (fire_estimate.h's own citation: no
    // BattleState concept of a persistent "designated target" exists yet,
    // so each side's own HUD panel selection is the best-evidenced
    // substitute -- a reasoned mapping, not a guess). Best-effort like every
    // other HUD element here: unitTypes_/weapons_ unattached draws nothing.
    if (unitTypes_ && weapons_) {
        const bool ownPanel = side == model.state.currentSide;
        const int referenceIdx = lastSelected_[size_t(model.state.currentSide)].value_or(-1);
        const int fp = ownPanel ? fireEstimateForOwnUnit(model.state, idx, *unitTypes_, *weapons_)
                                : fireEstimateForEnemyUnit(model.state, idx, referenceIdx, *unitTypes_, *weapons_);
        font->drawTextPreserve(fb, statRect.x + 2, statRect.y + 22, std::to_string(fp));
    }

    // Boxed strength number -- displayedStrength(), NOT raw men (see its own
    // citation) -- where the last figurine slot sits (figurine art itself
    // deferred -- see class doc). Black digit ink (font/kSmallFontSpec,
    // preserve -- see this method's own font citation above), matching the
    // boot number's own ink exactly; only the surrounding frame (a
    // deferred-art placeholder marker, not real box art) stays gold.
    const Rect strengthBox{statRect.x + statRect.w - 30, statRect.y, 28, statRect.h};
    drawFrame(fb, strengthBox.x, strengthBox.y, strengthBox.w, strengthBox.h, kInkGold);
    const std::string strengthText = std::to_string(displayedStrength(bu));
    const int strengthW = font->textWidthPreserve(strengthText);
    font->drawTextPreserve(fb, strengthBox.x + strengthBox.w / 2 - strengthW / 2,
                           strengthBox.y + strengthBox.h / 2 - font->height() / 2, strengthText);

    // Stage 8 (issue #8): Morale/Organization/Health, in whichever of the two
    // views this side is currently toggled to (expandedView() -- see its own
    // citation). Placed in the middle of statRect, between the boot/FP column
    // (x+2..~30) and the strengthBox above (x+w-30..w) -- this port's own
    // figurine-slot region, currently blank (the 4 figurine icons and mode/
    // tier art are a separate, still-deferred art gap, unrelated to these
    // data-backed fields).
    if (!expandedView_[size_t(side)]) {
        // Compact/default view: three color-coded vertical bars (bar meter's
        // own citation covers height/color) -- Org/Health/Morale, matching
        // the original's own left-to-right bar order (battlefield.md's field
        // table: Mor at x+0x73-ish, Org at x+0x35-ish, Health at x+0x51-ish,
        // i.e. Org, Health, Morale left to right). Single-letter labels below
        // each bar are this port's OWN addition (not in the original, which
        // identifies these by fixed position/icon context alone) -- this
        // port has no icon sheet here, so a letter substitutes for legibility.
        static constexpr int kBarW = 12, kBarGap = 16, kBarH = 44;
        const int barX0 = statRect.x + 34;
        const int barY = statRect.y + 3;
        // Org/Health use the real value-tiered color (statBarTierColor);
        // Morale uses the single fixed color instead (kMoraleBarFixedIndex's
        // own citation) -- see drawStatBar's own citation on why the color
        // is now a caller-supplied argument rather than computed inside it.
        const struct { int stat; const char* label; uint8_t color; } kBars[3] = {
            {bu.stat7, "O", statBarTierColor(bu.stat7)},
            {bu.stat8, "H", statBarTierColor(bu.stat8)},
            {bu.stat9, "M", kMoraleBarFixedIndex}};
        for (int i = 0; i < 3; ++i) {
            const int x = barX0 + i * kBarGap;
            drawStatBar(fb, x, barY, kBarW, kBarH, kBars[i].stat, kBars[i].color);
            font->drawTextPreserve(fb, x + 2, barY + kBarH + 2, kBars[i].label);
        }
    } else {
        // "Toggle Unit Data" view: the same six NEW fields as plain decimal
        // text -- Org/Hlth/Mor (stat7/stat8/stat9, code-confirmed identity,
        // battlefield.md's Stage 8 section) and SP/Qual/Exp (bu.supply/
        // stat10/stat11). NOT a byte-exact reproduction of the original's own
        // 3-row/4-column expanded grid (which also re-draws MP/#Men/FP at yet
        // other positions inside the same sub-rect) -- this port's MP/FP/
        // #Men are already always visible at their own compact-view positions
        // above, so this block only needs to add the fields THIS toggle
        // exists to reveal, in a simple 3-row/2-column grid that fits the
        // same freed-up space the bars use. stat10-vs-stat11 Qual/Exp
        // identity is an OPEN, low-stakes either-way call (battlefield.md:
        // "two candidates, two slots, not corpus-distinguishable... harmless
        // either way") -- labeled stat10=Qual/stat11=Exp here, arbitrarily
        // but consistently with their declared field order.
        //
        // Labels are 2-letter, no separator space (e.g. "Or99") -- the
        // preserve-ink path draws every glyph at its own carved width up to a
        // fixed cellWidth=10px ceiling (font_atlas.cpp's scanGlyphWidth), so
        // a 4-char label+value pair never exceeds 40px even in the
        // synthetic-test worst case (a solid-ink sheet, every glyph at the
        // full 10px); col1 (below) still clears strengthBox's left edge
        // (statRect.x+115) with room to spare. Supply values stay small in
        // practice (u14/initial-supply's own corpus range is 0-14, docs/
        // formats/udt.md) so this budget holds in the real game too.
        // Supply's own label is "SP" (NOT "Su") -- battlefield.md's Stage 8
        // field table (row `+0x2f`) pins the original's oracle-verified label
        // verbatim as "SP" (2 chars either way, so there was no width reason
        // to diverge); corrected this fix round, issue #8 review.
        const int col0 = statRect.x + 32;
        const int col1 = statRect.x + 74;
        const int rowY0 = statRect.y + 2;
        constexpr int kRowH = 14;
        font->drawTextPreserve(fb, col0, rowY0, "Or" + std::to_string(bu.stat7));
        font->drawTextPreserve(fb, col1, rowY0, "Hl" + std::to_string(bu.stat8));
        font->drawTextPreserve(fb, col0, rowY0 + kRowH, "Mo" + std::to_string(bu.stat9));
        font->drawTextPreserve(fb, col1, rowY0 + kRowH, "SP" + std::to_string(bu.supply));
        font->drawTextPreserve(fb, col0, rowY0 + 2 * kRowH, "Ql" + std::to_string(bu.stat10));
        font->drawTextPreserve(fb, col1, rowY0 + 2 * kRowH, "Ex" + std::to_string(bu.stat11));
    }

    // Leader portrait (Round-3 Item 1): real blit when the unit's leader
    // resolves (bu.leaderIdx, Task 6 -- see the name-draw citation above)
    // AND that side's sheet loaded; the pinned frame stays as the missing/
    // unresolved-leader fallback (HQ-less units, a failed load) -- never a
    // silent blank. CLEADER.LBM for Confederate leaders, ULEADER.LBM for
    // Union, keyed off the UNIT's own side (bu.side, Task 6), same
    // convention the briefing screen's rebLeaderGfxId/unionLeaderGfxId
    // split uses.
    const Rect portraitRect = offsetBy(layout.portrait, panel.x, panel.y);
    const int leaderIdx = bu.leaderIdx;
    const bool portraitSheetLoaded = bu.side == 0 ? confedPortraitLoaded_ : unionPortraitLoaded_;
    // A minted leader (00462f90, rules/leader_replacement.cpp) has no roster row -> fall
    // to the pinned placeholder frame below, the same fallback HQ-less units use.
    if (leaderIdx >= 0 && size_t(leaderIdx) < roster.leaders.size() && portraitSheetLoaded) {
        const IndexedImage& portraitSheet = bu.side == 0 ? confedPortraits_ : unionPortraits_;
        blitLeaderPortrait(fb, portraitSheet, roster.leaders[size_t(leaderIdx)].portraitGfxId,
                          portraitRect.x, portraitRect.y);
    } else {
        drawFrame(fb, portraitRect.x, portraitRect.y, portraitRect.w, portraitRect.h, kInkGold);
    }

    // Terrain thumbnail (Round-3 Item 2): real blit when a TileSet is
    // attached AND the unit's own hex resolves a TerrFx (see this file's own
    // terrainThumbCellIndex citation, and gamedata::effectiveTerrFxMask's
    // own citation, for the selection proxy); frame fallback otherwise.
    // Centered in the pinned 75x34 rect
    // (71x30 cell -> 2px inset each side; the rect's own slack isn't
    // shard-derived, so centering is this port's own judgment call, like the
    // Union TurnDisplay spacing above).
    const Rect thumbRect = offsetBy(layout.terrainThumb, panel.x, panel.y);
    bool thumbDrawn = false;
    if (tiles_ && terrainSheetLoaded_) {
        const int col = HexGeometry::colOf(bu.hexId);
        const int row = HexGeometry::rowOf(bu.hexId);
        const int mapCols = model.set.map.info.xsize;
        const int mapRows = model.set.map.info.ysize;
        if (col >= 0 && col < mapCols && row >= 0 && row < mapRows) {
            const MapHex& hex = model.set.map.hexes[size_t(col) * size_t(mapRows) + size_t(row)];
            if (const auto terrFx = effectiveTerrFxMask(hex, tiles_->infoTable())) {
                if (const auto cellIdx = terrainThumbCellIndex(*terrFx)) {
                    const int cx = *cellIdx % kTerrainThumbCols;
                    const int cy = *cellIdx / kTerrainThumbCols;
                    const int dx = thumbRect.x + (thumbRect.w - kTerrainThumbCellW) / 2;
                    const int dy = thumbRect.y + (thumbRect.h - kTerrainThumbCellH) / 2;
                    blitImageRect(fb, terrainSheet_, cx * kTerrainThumbCellW, cy * kTerrainThumbCellH,
                                 kTerrainThumbCellW, kTerrainThumbCellH, dx, dy);
                    thumbDrawn = true;
                }
            }
        }
    }
    if (!thumbDrawn) drawFrame(fb, thumbRect.x, thumbRect.y, thumbRect.w, thumbRect.h, kInkGold);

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
        static constexpr int kNoOverlayId = 99999;  // .MHX list3 sentinel (mhx.md field 3)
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
