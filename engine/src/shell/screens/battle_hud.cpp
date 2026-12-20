#include "shell/screens/battle_hud.h"

#include <algorithm>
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
#include "rules/combat_eligibility.h"
#include "rules/fire_estimate.h"
#include "rules/movement.h"  // terrainEffectSum
#include "rules/orders.h"  // restDigInCap, weaponSupplyInfo
#include "rules/org_chart.h"
#include "gamedata/turn_schedule.h"
#include "shell/prefs.h"  // rulesDifficulty
#include "shell/screens/select_common.h"
#include "ui/font_atlas.h"
#include "ui/leader_portrait.h"
#include "ui/unit_panel_art.h"

namespace cwg2 {

// See battle_hud.h's own citation for the full 00417bc0 ladder this ports.
UnitPanelMode selectedUnitMode(const BattleState& state, int unitIdx, const SpreadTable& unitTypes) {
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size()) return UnitPanelMode::kNone;
    const BattleUnit& unit = state.units[size_t(unitIdx)];

    if (isRouted(unit))
        return unit.mp >= unitFullMp(unit, unitTypes) ? UnitPanelMode::kRally : UnitPanelMode::kNone;

    if (unit.mp < 2) return UnitPanelMode::kNone;
    if (!unitTypeCanCharge(unit, unitTypes)) return UnitPanelMode::kNone;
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

using namespace unit_panel_art;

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
constexpr Rect kTurnConfed[4] = {{451, kButtonStripY, 36, kButtonStripH},
                                 {487, kButtonStripY, 36, 17},
                                 {524, kButtonStripY, 36, 17},
                                 {594, kButtonStripY, 36, 15}};

// RESOLVED (Task 13 live-session round 2, capture-proven both sides:
// 23/27-*.png Confederate, 24-*.png Union). ui_RegisterUiWindows'
// g_CurrentPlayer==1 branch (the `else` half of the same switch case)
// REORDERS the whole strip -- a structural mirror, not a recolor:
// TurnDisplay moves to x=3,w=0xbf=191; MessageBar stays at x=194 (only its
// width nudges 257->256, noise -- kept at 257 both sides); ButtonBar1 moves
// to x=450,w=111 (same width, same 3 buttons); ButtonBar2 moves to x=561,
// w=80. TurnDisplay hit regions use 0043d060 phase 0x349 and inclusive bounds (0044e960).
constexpr Rect kBB1Union[3] = {{450, kButtonStripY, 37, kButtonStripH},
                               {487, kButtonStripY, 37, kButtonStripH},
                               {524, kButtonStripY, 37, kButtonStripH}};
constexpr Rect kBB2Union[2] = {{561, kButtonStripY, 40, kButtonStripH},
                               {601, kButtonStripY, 40, kButtonStripH}};
constexpr Rect kTurnUnion[4] = {{3, kButtonStripY, 36, kButtonStripH},
                                {39, kButtonStripY, 36, 17},
                                {76, kButtonStripY, 36, 17},
                                {146, kButtonStripY, 36, 15}};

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

// 0043d060 registration order. The inner rectangles are relative to the stat
// element and the two names to the portrait. Hover and name clicks include both edges (44e960).
enum class PanelHoverKind { kStatInner, kStat, kLeader, kLeaderName, kUnitName, kTerrain, kMode };
struct PanelHoverArea {
    PanelHoverKind kind;
    const char* hint;
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
};
constexpr PanelHoverArea kPanelHoverAreas[] = {
    {PanelHoverKind::kStatInner, "Unit's Organization", 0x21, 4, 0x3c, 0x38},
    {PanelHoverKind::kStatInner, "Unit's Health", 0x3d, 4, 0x59, 0x38},
    {PanelHoverKind::kStatInner, "Unit's Morale", 0x5a, 4, 0x72, 0x38},
    {PanelHoverKind::kStatInner, "Unit Type", 0x73, 4, 0x90, 0x38},
    {PanelHoverKind::kStatInner, "Movement Points Remaining", 3, 4, 0x1f, 0x15},
    {PanelHoverKind::kStatInner, "Unit's Supply Points", 3, 0x16, 0x1f, 0x25},
    {PanelHoverKind::kStatInner, "Unit's Firepower", 3, 0x26, 0x1f, 0x38},
    {PanelHoverKind::kStat, "Toggle Unit Data"},
    {PanelHoverKind::kLeader, "Toggle Leader Data"},
    {PanelHoverKind::kLeaderName, "Change Leader's Name", 14, 59, 104, 69},
    {PanelHoverKind::kUnitName, "Change Unit's Name", 114, 59, 204, 69},
    {PanelHoverKind::kTerrain, "Toggle Terrain Data"},
    {PanelHoverKind::kMode, ""},  // 0042aef0 resolves the selected unit's mode
};
constexpr int kPanelHoverAreaCount = int(std::size(kPanelHoverAreas));

// Leader name / unit name text ORIGINS (not rects -- FUN_004d5760, the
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
// 32) -- the unit's own name. Two
// INDEPENDENT strings at two INDEPENDENT origins, not one concatenated
// field: the earlier "P.G.T. BeauregardPotomac Army" reading (zero
// separator) was an artifact of that specific pair's leader name being long
// enough to visually reach the unit text's own x origin -- 17-battle-two-
// panels-vpflag.png shows "Nathan Evans" / "Evans' Brigade" with a real gap.
constexpr int kLeaderNameX[2] = {7, 20};
constexpr int kUnitNameX[2] = {113, 126};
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

// The strip buttons' MOUSE01.LBM cuts (00453f70; pins-s50-hud.md, pins-s56-hud.md), 19 rows, colour 0 keyed
// (none of the cuts below has a keyed pixel). ButtonBar offsets use the strip block.
// TurnDisplay offsets use its window origin (004c4bb0).
struct StripCut {
    int srcX, srcY, w;
    bool turnGroup;  // TurnDisplay's block (kTurnGroupSrc), else the ButtonBar block (kBbGroupSrc)
    int dx;
};
constexpr int kStripCutH = 0x13;
// audio_PlayButtonFeedback's (00485090) pressed cuts.
constexpr std::array<std::optional<StripCut>, BattleHud::kButtonCount> kPressedCuts = {{
    StripCut{0x61, 0x52, 0x24, false, 2},    // 0 Dig In 0x355: 58300b (4baf3e)
    StripCut{0x85, 0x52, 0x24, false, 39},   // 1 Rest 0x356: 5815c1 (4bb0e5)
    StripCut{0xa9, 0x52, 0x24, false, 76},   // 2 Formation 0x357: 5815c4 (4bb258)
    StripCut{0xcd, 0x52, 0x24, false, 113},  // 3 Tent 0x35a: 58300e (0048a110)
    StripCut{0xf1, 0x52, 0x24, false, 150},  // 4 Menu 0x359: 58373c (0048a110)
    std::nullopt,                            // 5 the flag: no button
    StripCut{0xeb, 0x101, 0x22, true, 36},   // 6 Undo 0x380: 582110 (4c3fa1)
    StripCut{0x10f, 0x101, 0x22, true, 73},  // 7 Zoom 0x37f: 5815c5 (4c3eb3)
    StripCut{0x115, 0x52, 0x24, true, 143},  // 8 End Turn 0x367: 5811f1 (4c3e0b)
}};
// Dig In for a class-2 unit: 5812da (4baed9), drawn at the same place.
constexpr StripCut kClassTwoDigInCut{0xed, 0x11b, 0x22, false, 2};

// ButtonBar1's resting cuts, [enabled] = {disabled, normal}, as its 0x503 repaint picks them (#274). The window
// draws them at +3/+0x28/+0x4d, +2 (4bb40a..4bb4a6); the normal cuts' strip offsets put the window's origin one
// column left of the block and two rows above the strip.
constexpr StripCut kDigInCuts[2] = {{0x11, 0xcd, 0x22, false, 2}, {0x61, 0x3d, 0x24, false, 2}};  // 582112, 58300f
constexpr StripCut kClassTwoDigInCuts[2] = {{0xc9, 0x11b, 0x22, false, 2},
                                            {0x111, 0x11b, 0x22, false, 2}};                       // 5812e5, 5812df
constexpr StripCut kRestCuts[2] = {{0x35, 0xcd, 0x22, false, 39}, {0x85, 0x3d, 0x24, false, 39}};  // 5815cc, 5815c3
constexpr StripCut kFormationCuts[2] = {{0x59, 0xcd, 0x22, false, 76},
                                        {0xa9, 0x3d, 0x24, false, 76}};  // 5812db, 5815c8
constexpr int kBb1WindowDx = -1, kBb1WindowDy = -2;
// The window's wood, SCRNPART (cut set 005815d0, 004554b0): DAT_004f2da8 (3, 0x32) 0x6f x 0x17 in phase 0x3a0
// (side 0's half, ButtonBar1 on the left), else DAT_004f2dc0 (0x1c3, 0x32) 0x72 x 0x17 (4bb2fc..4bb321).
constexpr Rect kBb1WoodSrc[2] = {{3, 0x32, 0x6f, 0x17}, {0x1c3, 0x32, 0x72, 0x17}};
// ButtonBar2's 0x503 repaint (0048a110), sent with ButtonBar1's on the same events and after it: its wood,
// DAT_004f2dac (0x72, 0x32) 0x50 x 0x17 in phase 0x3a0, else DAT_004f2dc4 (0x236, 0x32), then the Tent 58373e
// at +3, +2 and the Menu 5811f0 at +0x28, +2, unconditionally. Its window starts where ButtonBar1's 0x6f
// ends, so its wood covers the two columns Formation's 36-wide normal cut runs past ButtonBar1's window.
// DAT_004f2dc4's 0x50 columns from 0x236 run 6 past SCRNPART's 640; blitImageRect clips them, leaving the
// strip's own pixels there. What the cutter (00455ce0) does past the sheet is unread.
constexpr int kBb2WindowDx = 110;
constexpr Rect kBb2WoodSrc[2] = {{0x72, 0x32, 0x50, 0x17}, {0x236, 0x32, 0x50, 0x17}};
constexpr StripCut kTentCut{0xcd, 0x3d, 0x24, false, 113};
constexpr StripCut kMenuCut{0xf1, 0x3d, 0x24, false, 150};
// TurnDisplay's disabled Undo, 5812e2 (200, 0xec), drawn by its paint 004c4bb0 when g_UndoSnapshotPending is 0
// (#274). The three normal cuts share the pressed positions.
constexpr StripCut kUndoCut{0xeb, 0xec, 0x22, true, 36};
constexpr StripCut kZoomCut{0x10f, 0xec, 0x22, true, 73};
constexpr StripCut kEndTurnCut{0x115, 0x3d, 0x24, true, 143};
constexpr StripCut kUndoDisabledCut{200, 0xec, 0x22, true, 36};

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

// The strip's, expanded block's, leader box's and sabres' cuts and helpers live in
// ui/unit_panel_art.h (hoisted for the Armory, Stage 42).

constexpr int kCellInset = 2;  // the portrait and the terrain thumbnail (FUN_0049b890) sit at +2,+2
// The leader box's pips (FUN_0049bf60, pins-gaps §2.2; unit-panel-strip.md "Leader box"): 8x8 SCRNPART cells,
// colour 0 keyed, the same for both panels. Big (0x19f, 0x60), id DAT_004f2db8, from +10 stepping 8
// (49bfbd, 49bffb); then the cursor backs up 2 (49c017) and small (0x1a7, 0x60), id DAT_004f2dbc,
// step 7 (49c053). All at y +0x2e (49bff3, 49c04b).
constexpr CellXY kLeaderPipBigSrc{0x19f, 0x60}, kLeaderPipSmallSrc{0x1a7, 0x60};
constexpr int kLeaderPipW = 8, kLeaderPipH = 8;
constexpr int kLeaderPipX = 10, kLeaderPipY = 0x2e;
constexpr int kLeaderPipBigStep = 8, kLeaderPipBackUp = 2, kLeaderPipSmallStep = 7;

// Terrain row plate, [side][state - 1]: SCRNPART 75x34 opaque cells at x 0x4b*i,
// y 0x111 (004554b0.c:60-66, DAT_004f2cbc), base 0 left / 3 right, drawn by
// FUN_0049afd0 at the sub-rect origin. The thumbnail covers all but a 2px border.
constexpr CellXY kTerrainPlateSrc[2][2] = {{{0x4b, 0x111}, {0x96, 0x111}}, {{0x12c, 0x111}, {0x177, 0x111}}};
constexpr int kTerrainPlateW = 0x4b, kTerrainPlateH = 0x22;

// Leader-rating sabres (FUN_0049d7e0), relative to the portrait rect origin: drawn at x +0x30
// from y +0x2e upward, 0xb apart (kSabreStepY): full marks first, then the half.
constexpr int kSabreX = 0x30, kSabreFirstY = 0x2e;

// Expanded terrain view (FUN_0049b420), relative to the terrain rect origin:
// FUN_004d5760 (preserve ink, kerned) at x +7, lines at y +4 / +0xc / +0x14.
constexpr int kTerrainTextX = 7;
constexpr int kTerrainTextY[3] = {4, 0xc, 0x14};  // Height, Cvr, Morale

// --- Terrain thumbnail ----------------------------------------------------
// terrain.lbm / nterrain.lbm (FUN_0049b760): 22 cells of 71x30 (0x47x0x1e),
// 9 to a row, registered at 0x518690 + i*0x28 with sheet rect
// (i%9 * 0x47, i/9 * 0x1e). re/notes/unit-panel-strip.md "Stage 35 pins".
constexpr int kTerrainThumbCellW = 71;
constexpr int kTerrainThumbCellH = 30;
constexpr int kTerrainThumbCols = 9;
constexpr int kTerrainThumbCellCount = 22;

Rect clampInside(const Rect& outer, Rect r) {
    r.w = std::min(r.w, outer.w);
    r.h = std::min(r.h, outer.h);
    r.x = std::clamp(r.x, outer.x, outer.x + outer.w - r.w);
    r.y = std::clamp(r.y, outer.y, outer.y + outer.h - r.h);
    return r;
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

int moraleFillTier(const BattleState& state, int unitIdx, const SpreadTable& unitTypes, const SpreadTable& weapons) {
    if (!attackNumberClears(state, unitIdx, 0.0, unitTypes, weapons)) return 0;  // 47a036..47a043 -> d74
    const bool strong = unitTypeCanCharge(state.units[size_t(unitIdx)], unitTypes)
                            ? chargeReadyInPlace(state, unitIdx, unitTypes)                // 47a06b
                            : attackNumberClears(state, unitIdx, 0.2, unitTypes, weapons);  // 47a076..47a081
    return strong ? 2 : 1;  // d7c (47a091) : d78 (47a09f)
}

int terrainThumbCell(const MapHex& hex, const TransFxTable& transFx) {
    const TransFxRow* row = transFx.find(uint32_t(hex.u2));
    if (!row || row->graphicId < 0 || row->graphicId >= kTerrainThumbCellCount) return 0;
    return row->graphicId;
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

std::optional<LeaderDisplay> leaderDisplay(const BattleState& state, const std::vector<LeaderRecord>* records,
                                           int idx) {
    if (idx < 0 || size_t(idx) >= state.leaders.size()) return std::nullopt;
    if (records && size_t(idx) < records->size()) {
        const LeaderRecord& record = (*records)[size_t(idx)];
        return LeaderDisplay{record.name, record.portraitGfxId};
    }
    // 00462f90 appends replacements to the live table beyond the scenario's .LDR rows.
    const LeaderState& leader = state.leaders[size_t(idx)];
    return LeaderDisplay{leader.name, leader.portraitGfxId};
}

LeaderBoxStats leaderBoxStats(const BattleState& state, const BattleUnit& unit) {
    LeaderBoxStats box;
    box.combatCounter = unit.combatCounter;
    const int idx = unitLeaderRecordIdx(state, unit, LeaderPick::kAttachedOwnSide);
    if (idx < 0 || size_t(idx) >= state.leaders.size()) return box;
    const LeaderState& leader = state.leaders[size_t(idx)];
    box.leaderIdx = idx;
    const int raw[3] = {leader.u6, leader.u7, leader.u8};
    constexpr LeaderInfluenceSlot slots[] = {LeaderInfluenceSlot::kMoraleBlend,
                                              LeaderInfluenceSlot::kSeverityBias,
                                              LeaderInfluenceSlot::kBreakpoint};
    for (size_t i = 0; i < 3; ++i) {
        box.value[i] = int(leaderInfluenceValue(state, unit, slots[i], LeaderPick::kAttachedOwnSide));
        box.delta[i] = box.value[i] - std::clamp(raw[i], 1, 99);
    }
    box.health = leader.health;
    return box;
}

LeaderRatingMarks leaderRatingMarks(const LeaderBoxStats& box) {
    // fmul [0x4ea558] (0.1), __ftol (truncates), * 10, clamp 0..1000.
    const int sum = 4 * box.value[0] + 3 * (box.value[1] + box.value[2]);
    return ratingMarksOf(std::clamp(int(double(sum) * 0.1) * 10, 0, 1000));
}

LeaderRatingMarks ratingMarksOf(int v) {
    LeaderRatingMarks marks;
    marks.full = v * 10 / 2000;
    marks.half = v - 200 * marks.full > 99;
    return marks;
}

LeaderBoxPips leaderBoxPips(int combatCounter) {
    const int n = combatCounter / 2;  // cdq; sub; sar 1: truncates toward 0, as C++ does
    if (combatCounter > 20) return {4, 0};
    return {n / 5, n % 5};
}

std::optional<int> leaderBoxDeltaX(int delta) {
    if (delta == 0) return std::nullopt;
    return delta < -9 ? 0x2f : 0x31;
}

namespace {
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

void BattleHud::load(const GameDataPaths& paths) {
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
    // input_LoadCursors (0044f3f0) loads mouse01.lbm as DAT_005f3dc4, the sheet 00453f70 cuts the
    // buttons' sprites from.
    try {
        mouse01_ = loadLbm(paths.picsDir() / "MOUSE01.LBM");
        mouse01Loaded_ = true;
    } catch (const std::exception&) {
        mouse01Loaded_ = false;
    }

    // CLEADER.LBM/ULEADER.LBM: no N-prefixed night siblings ship in the
    // corpus (checked -- iso/CWG2DATA/PICS has NHALF*/NHEX*/NMAINSCR* etc.
    // but no NCLEADER.LBM/NULEADER.LBM), so these load their one variant
    // in both periods, unlike terrainSheets_ below.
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

    // terrain.lbm / nterrain.lbm: FUN_0049b760 reloads the sheet at every day/night crossing
    // (night-reload.md), so both are kept and drawUnitPanel picks by the paint's night flag.
    for (const bool night : {false, true}) {
        try {
            terrainSheets_[night] = loadLbm(paths.picsDir() / (night ? "NTERRAIN.LBM" : "TERRAIN.LBM"));
            terrainSheetLoaded_[night] = true;
        } catch (const std::exception&) {
            terrainSheetLoaded_[night] = false;
        }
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

void BattleHud::clearPanelSelections() {
    for (int side : {0, 1}) noteSelection(side, -1);
}

void BattleHud::noteSelection(int side, int stateIdx) {
    if (side < 0 || side > 1) return;
    const auto index = size_t(side);
    if (stateIdx < 0) {
        lastSelected_[index].reset();
        rowExpanded_[index] = {};
        panelHint_.clear();
        panelHoverArea_ = -1;
    } else {
        lastSelected_[index] = stateIdx;
        rowExpanded_[index] = savedRows_[index];
    }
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
    if (!overviewVisible_) return {};
    return {minimapRect_.x + 1, minimapRect_.y + kMinimapTitleH, mapCols_ * kMinimapHexPx,
            mapRows_ * kMinimapHexPx};
}

Rect BattleHud::minimapViewportRect(const Camera& cam) const {
    if (!overviewVisible_) return {};
    const Rect content = minimapContentRect();
    // 00432050 uses the scroll and zoom span. FrameRect excludes the far
    // corner, which 4320c6..4320ee caps at the last map indices (#155).
    const int cols = std::clamp(mapCols_ - 1 - cam.scrollCol(), 0, cam.spanX());
    const int rows = std::clamp(mapRows_ - 1 - cam.scrollRow(), 0, cam.spanY());
    const Rect raw{content.x + cam.scrollCol() * kMinimapHexPx, content.y + cam.scrollRow() * kMinimapHexPx,
                   cols * kMinimapHexPx, rows * kMinimapHexPx};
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
    if (minimapRect().contains(hoverX_, hoverY_)) return -1;  // the Overview floats above the bars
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

std::optional<BattleHud::NameTarget> BattleHud::nameTargetAt(int x, int y) const {
    // 43d060 registers the stat row first. The same ordering and inclusive
    // bounds as hover give it the overlap with the names at y=428.
    const int area = panelHoverAreaAt(x, y);
    if (area < 0) return std::nullopt;
    const int side = area / kPanelHoverAreaCount;
    const auto unit = lastSelected(side);
    if (!unit) return std::nullopt;
    const auto kind = kPanelHoverAreas[area % kPanelHoverAreaCount].kind;
    if (kind == PanelHoverKind::kLeaderName && !rowExpanded(side, PanelRow::kLeader)) return NameTarget{*unit, true};
    if (kind == PanelHoverKind::kUnitName && !expandedView(side)) return NameTarget{*unit, false};
    return std::nullopt;
}

int BattleHud::panelHoverAreaAt(int x, int y) const {
    if (!panelWindowAt(x, y)) return -1;
    for (int side = 0; side < 2; ++side) {
        const Rect panel = panelRect(side);
        if (!panel.contains(x, y)) continue;
        const PanelLayout& layout = side == 0 ? kLeftLayout : kRightLayout;
        const int px = x - panel.x, py = y - panel.y;
        const auto inside = [px, py](Rect r) {
            return px >= r.x && px <= r.x + r.w && py >= r.y && py <= r.y + r.h;
        };
        for (int i = 0; i < kPanelHoverAreaCount; ++i) {
            const PanelHoverArea& a = kPanelHoverAreas[i];
            bool hit = false;
            switch (a.kind) {
                case PanelHoverKind::kStatInner:
                case PanelHoverKind::kLeaderName:
                case PanelHoverKind::kUnitName: {
                    const Rect origin = a.kind == PanelHoverKind::kStatInner ? layout.stat : layout.portrait;
                    hit = inside({origin.x + a.x0, origin.y + a.y0, a.x1 - a.x0, a.y1 - a.y0});
                    break;
                }
                case PanelHoverKind::kStat: hit = inside(layout.stat); break;
                case PanelHoverKind::kLeader: hit = inside(layout.portrait); break;
                case PanelHoverKind::kTerrain: hit = inside(layout.terrainThumb); break;
                case PanelHoverKind::kMode: hit = inside(layout.modeIcon); break;
            }
            if (hit) return side * kPanelHoverAreaCount + i;
        }
        return -1;
    }
    return -1;
}

std::string BattleHud::panelHoverHint(int area, const BattleModel* model) const {
    if (area < 0) return "";
    const PanelHoverArea& a = kPanelHoverAreas[area % kPanelHoverAreaCount];
    // 0042a150 bypasses 0042ae30 for the names and for both mode icons.
    if (a.kind == PanelHoverKind::kLeaderName || a.kind == PanelHoverKind::kUnitName) return a.hint;
    if (a.kind == PanelHoverKind::kMode) {
        if (!model || !unitTypes_ || !model->selectedUnit) return "";
        switch (selectedUnitMode(model->state, *model->selectedUnit, *unitTypes_)) {
            case UnitPanelMode::kCharge: return "LC - Order a Charge";        // 0xcb2, 654
            case UnitPanelMode::kRally: return "LC - Rally this Routed Unit";  // 0xcb3, 655
            case UnitPanelMode::kNone: return "";
        }
    }
    const int side = area / kPanelHoverAreaCount;
    if (side != currentSide_ && lastSelected_[size_t(side)].value_or(-1) < 0) return "";
    if (rowExpanded(side, PanelRow::kStat)) return "";
    return a.hint;
}

bool BattleHud::handleEvent(const UiEvent& e, Camera& cam, const BattleModel* model) {
    if (e.type == UiEvent::MouseMove) {
        hoverX_ = e.x;
        hoverY_ = e.y;
        // 0044fa80 redispatches only on an area change; leaving every area
        // (-1) resets the bar to blank, whatever it held.
        if (const int area = panelHoverAreaAt(e.x, e.y); area != panelHoverArea_) {
            panelHoverArea_ = area;
            panelHint_ = panelHoverHint(area, model);
            if (area < 0) mapHint_.clear();
        }
        if (minimapDragging_) minimapRect_ = clampedMinimapRect(e.x - dragOffsetX_, e.y - dragOffsetY_);
        return coversPoint(e.x, e.y);
    }

    if (e.type == UiEvent::MouseDown) {
        // The minimap window takes a right press but does nothing with it. The recenter is WM_LBUTTONDOWN
        // (004317e0 0x201); the title drag is WM_NCLBUTTONDOWN, which 004317e0 passes to 004a8690 and that
        // to DefWindowProc for the caption (0xa1); WM_NCRBUTTONDOWN has no case and does not drag. A right
        // drag would never end anyway, since only the left release ends a drag (#271).
        // Any press inside the window focuses it, as Windows activates a window on any click (not pinned
        // against the binary).
        if (minimapRect().contains(e.x, e.y)) {
            minimapFocused_ = true;
            if (e.rightButton) return true;
            const Rect content = minimapContentRect();
            if (e.y < content.y) {
                minimapDragging_ = true;
                dragOffsetX_ = e.x - minimapRect_.x;
                dragOffsetY_ = e.y - minimapRect_.y;
            } else if (content.contains(e.x, e.y)) {
                // 00432230 -> 00432350 offsets the client click before conversion.
                // Camera also clamps negative coordinates at the north and west edges.
                cam.scrollToFocus((e.x - content.x - 11) / kMinimapHexPx, (e.y - content.y - 5) / kMinimapHexPx);
            }
            return true;  // the frame consumes clicks too
        }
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
                    Rect zone = offsetBy(z.rect, panel.x, panel.y);
                    if (z.row == PanelRow::kStat) ++zone.h;  // includes the top of the name strip
                    if (zone.contains(e.x, e.y)) {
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

    // A right release does not end a minimap drag; only the left one does (#271).
    if (e.type == UiEvent::MouseUp && !e.rightButton) {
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
    savedRows_[size_t(side)][size_t(row)] = on;
}

void BattleHud::toggleAllRows(int side) {
    for (const PanelRow row : {PanelRow::kLeader, PanelRow::kStat, PanelRow::kTerrain}) toggleRow(side, row);
}

void BattleHud::render(AppContext& ctx, IndexedFramebuffer& fb, const BattleModel& model,
                       const Camera& cam) const {
    const int period = periodNow(ctx, model);
    drawBottomBar(ctx, fb, period);
    const bool night = period == 1;
    for (int side = 0; side < 2; ++side) drawUnitPanel(ctx, fb, model, side, night);
    if (overviewVisible_) drawMinimap(ctx, fb, model, cam);
}

void BattleHud::drawBottomBar(AppContext& ctx, IndexedFramebuffer& fb, int period) const {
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
    if (sheetLoaded_) {
        const int turnDestX = currentSide_ == 1 ? kLeftSlotX : kRightSlotX;
        const int bbDestX = currentSide_ == 1 ? kRightSlotX : kLeftSlotX;
        blitImageRect(fb, sheet_, kTurnGroupSrc.x, kTurnGroupSrc.y, kTurnGroupSrc.w, kTurnGroupSrc.h,
                     turnDestX, kButtonStripY);
        blitImageRect(fb, sheet_, kBbGroupSrc.x, kBbGroupSrc.y, kBbGroupSrc.w, kBbGroupSrc.h, bbDestX,
                     kButtonStripY);
    }

    // The cuts the original's windows paint over their wood (#274; the cut tables above). MOUSE01 missing
    // leaves the strip's own art.
    const bool turnOnLeft = currentSide_ == 1;
    const auto stripSlotX = [&](bool turnGroup) {
        if (turnGroup) return buttonRect(5, currentSide_).x;
        return turnOnLeft ? kRightSlotX : kLeftSlotX;
    };
    const auto drawCut = [&](const StripCut& cut) {
        blitImageRect(fb, mouse01_, cut.srcX, cut.srcY, cut.w, kStripCutH, stripSlotX(cut.turnGroup) + cut.dx,
                      kButtonStripY, /*colorKey0=*/true);
    };
    if (mouse01Loaded_ && sheetLoaded_) {
        const int woodSide = currentSide_ == 1 ? 1 : 0;
        const auto drawWood = [&](const Rect& wood, int windowDx) {
            blitImageRect(fb, sheet_, wood.x, wood.y, wood.w, wood.h, stripSlotX(false) + windowDx,
                          kButtonStripY + kBb1WindowDy);
        };
        // ButtonBar1's 0x503 repaint: the window's wood, then, for a selected unit, each button's cut.
        drawWood(kBb1WoodSrc[woodSide], kBb1WindowDx);
        if (buttonBar1Art_) {
            const ButtonBar1Art& art = *buttonBar1Art_;
            drawCut((art.classTwoDigIn ? kClassTwoDigInCuts : kDigInCuts)[art.digIn ? 1 : 0]);
            drawCut(kRestCuts[art.rest ? 1 : 0]);
            drawCut(kFormationCuts[art.formation ? 1 : 0]);
        }
        // Then ButtonBar2's.
        drawWood(kBb2WoodSrc[woodSide], kBb2WindowDx);
        drawCut(kTentCut);
        drawCut(kMenuCut);
    }
    if (sheetLoaded_) {
        const int x = stripSlotX(true);
        // 004554b0 and 004c4bb0. Cover the baked buttons before painting the live cuts.
        if (mouse01Loaded_)
            blitImageRect(fb, sheet_, x, 50, turnOnLeft ? 191 : 194, 23, x, kButtonStripY - 2);
        // 00454b50, 004c4c80. Day, night, dawn, dusk in TURNTIME order.
        constexpr int cells[] = {1, 3, 0, 2};
        const int cell = 4 * currentSide_ + cells[period >= 0 && period < 4 ? period : 0];
        blitImageRect(fb, sheet_, 290 + cell * 28, 213, 28, 16, x + 3, kButtonStripY, true);
    }
    if (mouse01Loaded_) {
        drawCut(undoEnabled_ ? kUndoCut : kUndoDisabledCut);
        drawCut(kZoomCut);
        drawCut(kEndTurnCut);
    }

    // 00485090's pressed sprite (setPressedButton), over the button's resting icon.
    if (pressedButton_ && *pressedButton_ >= 0 && *pressedButton_ < kButtonCount && mouse01Loaded_) {
        const std::optional<StripCut>& listed = kPressedCuts[size_t(*pressedButton_)];
        const std::optional<StripCut> cut =
            *pressedButton_ == kDigInButtonIndex && pressedClassTwoDigIn_ ? kClassTwoDigInCut : listed;
        if (cut) drawCut(*cut);
    }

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
// (unit-panel-strip.md "Selectors"). The schedule lookup re-reads TURNTIME.TXT,
// so the answer is kept per turn; a missing table reads as day.
int BattleHud::periodNow(const AppContext& ctx, const BattleModel& model) const {
    if (model.state.turn != periodTurn_) {
        periodTurn_ = model.state.turn;
        try {
            periodValue_ = turnSchedulePeriod(ctx.paths,
                turnScheduleIndex(ctx.paths, model.set.info, model.state.turn)).value_or(0);
        } catch (const std::exception&) {
            periodValue_ = 0;
        }
    }
    return periodValue_;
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
    // for the unit name, everything else comes off `bu`.
    // An empty panel draws nothing here: FUN_0049afd0 returns before any blit.
    const int idx = lastSelected_[size_t(side)].value_or(-1);
    if (!model.state.unitVisible(idx)) return;
    if (!font) return;
    const BattleUnit& bu = model.state.units[size_t(idx)];
    const Roster& roster = model.set.roster;
    // nullptr on a stale/out-of-range rosterIndex: only the unit-name draw below
    // needs `u`; every other read in this method comes off `bu`.
    const UnitRecord* u = unitRecordOf(bu, roster);
    const LeaderBoxStats box = leaderBoxStats(model.state, bu);
    const auto leader = leaderDisplay(model.state, &roster.leaders, box.leaderIdx);

    // Leader name and unit name: two INDEPENDENT text draws at their own
    // pinned origins (FUN_0049aa30 -- see kLeaderNameX/kUnitNameX's citation
    // above), not one concatenated field. Gold ink (nameFont -- see
    // drawBottomBar's own nameFont citation above), not black.
    if (nameFont) {
        // FUN_0049aa30's leader slot reads the leader box's own record (0044b7a0,
        // leaderBoxStats): the attached org's commander for a current-side unit.
        // With row 0 on it shows that leader's rank name (g_RankTable[+0x64] + 4,
        // RANK.TXT col 1), else the name.
        if (rowExpanded(side, PanelRow::kLeader)) {
            const int rankIdx = leader ? model.state.leaders[size_t(box.leaderIdx)].rankIdx : -1;
            const auto& ranks = model.set.ranks.rows;
            if (rankIdx >= 0 && size_t(rankIdx) < ranks.size() && ranks[size_t(rankIdx)].raw.size() > 1)
                nameFont->drawTextPreserve(fb, panel.x + kLeaderNameX[side], panel.y + kNameY,
                                           ranks[size_t(rankIdx)].raw[1]);
        } else if (leader) {
            nameFont->drawTextPreserve(fb, panel.x + kLeaderNameX[side], panel.y + kNameY, leader->name);
        }
        // 49aea4 reads roster +0xc, even if another unit shares the org.
        if (u)
            nameFont->drawTextPreserve(fb, panel.x + kUnitNameX[side], panel.y + kNameY,
                                       expandedView(side) ? u->commandStructure : u->name);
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

        // 5. Strength: combat_DrlEffectiveStrength (FUN_00475180) on current men.
        const int strength = effectiveStrength(bu);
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
            // The morale colour (FUN_0047a030) needs the combat tables; like FP, it is skipped without them.
            if (unitTypes_ && weapons_) {
                const int moraleTier = moraleFillTier(model.state, idx, *unitTypes_, *weapons_);
                stampVerticalBar(fb, sheet_, kMeterFillSrcX + 3 * moraleTier, kMeterFrameW, bu.stat9, sx + kMeterX[2],
                                 sy + kMeterBaseY);
            }
            stampVerticalBar(fb, sheet_, kMeterFillSrcX + 3 * meterFillTier(bu.stat7), kMeterFrameW, bu.stat7,
                             sx + kMeterX[0], sy + kMeterBaseY);
            stampVerticalBar(fb, sheet_, kMeterFillSrcX + 3 * meterFillTier(bu.stat8), kMeterFrameW, bu.stat8,
                             sx + kMeterX[1], sy + kMeterBaseY);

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
    // Plate: FUN_0049afd0 draws the row's base + state cell at the sub-rect
    // origin, after its no-unit early return (as for the stat plate).
    if (sheetLoaded_) {
        const CellXY plate = kPortraitPlateSrc[side][rowExpanded(side, PanelRow::kLeader) ? 1 : 0];
        blitImageRect(fb, sheet_, plate.x, plate.y, kPortraitPlateW, kPortraitPlateH, portraitRect.x,
                     portraitRect.y);
    }
    if (rowExpanded(side, PanelRow::kLeader)) {
        drawLeaderBox(fb, *font, box, portraitRect.x, portraitRect.y);
    } else {
        // 0049c080 reads the same leader as the name strip (0049d720, 0044b7a0 + 0x7c).
        const bool portraitSheetLoaded = bu.side == 0 ? confedPortraitLoaded_ : unionPortraitLoaded_;
        if (leader && portraitSheetLoaded) {
            const IndexedImage& portraitSheet = bu.side == 0 ? confedPortraits_ : unionPortraits_;
            blitLeaderPortrait(fb, portraitSheet, leader->portraitGfxId,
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

    // Terrain thumbnail (FUN_0049b890): the row's plate, then the hex's cell
    // (terrainThumbCell) at +2,+2 inside the plate's 2px border.
    const Rect thumbRect = offsetBy(layout.terrainThumb, panel.x, panel.y);
    // Plate: FUN_0049afd0 draws row 2's base + state cell at the sub-rect origin,
    // after its no-unit early return.
    if (sheetLoaded_) {
        const CellXY plate = kTerrainPlateSrc[side][rowExpanded(side, PanelRow::kTerrain) ? 1 : 0];
        blitImageRect(fb, sheet_, plate.x, plate.y, kTerrainPlateW, kTerrainPlateH, thumbRect.x, thumbRect.y);
    }
    bool thumbDrawn = false;
    if (transFx_ && terrainSheetLoaded_[night]) {
        if (const MapHex* hex = hexAt(model.set.map, bu.hexId)) {
            const int cell = terrainThumbCell(*hex, *transFx_);
            blitImageRect(fb, terrainSheets_[night], (cell % kTerrainThumbCols) * kTerrainThumbCellW,
                         (cell / kTerrainThumbCols) * kTerrainThumbCellH, kTerrainThumbCellW, kTerrainThumbCellH,
                         thumbRect.x + kCellInset, thumbRect.y + kCellInset);
            thumbDrawn = true;
        }
    }
    // The gold frame is only the fallback for a SCRNPART that failed to load.
    if (!thumbDrawn && !sheetLoaded_) drawFrame(fb, thumbRect.x, thumbRect.y, thumbRect.w, thumbRect.h, kInkGold);
    // Row 2 on: FUN_0049b420 draws the same thumbnail (FUN_0049b890's call),
    // then its three text lines over it (the state-2 plate above differs from
    // state 1 only under the thumbnail).
    if (rowExpanded(side, PanelRow::kTerrain) && ctx.terrainDataFont)
        drawTerrainData(fb, *ctx.terrainDataFont, model, bu, thumbRect.x, thumbRect.y);

    // Mode/orders icon plate (Stage 11 Task 5, orders.md "1b. Charge" §2's
    // own input_GetSelectedUnitMode pin): a 4-cell family blitted from
    // SCRNPART.LBM -- none/charge-off/charge-on/rally-bugle, the charge pair
    // mirrored per side (selectedUnitMode/modeIconSrcRect's own citations
    // have the full ladder/cell layout). Frame-only fallback (art still
    // deferred) when the sheet or the combat tables aren't attached,
    // matching every other best-effort art degrade in this file.
    const Rect modeIconRect = offsetBy(layout.modeIcon, panel.x, panel.y);
    if (sheetLoaded_ && unitTypes_) {
        const std::optional<HeldCharge>& held = heldCharge_[size_t(side)];
        const bool latched = held && held->unitIdx == idx;
        const UnitPanelMode mode = latched ? held->mode : selectedUnitMode(model.state, idx, *unitTypes_);
        const bool armed = held ? latched : chargeArmed_[size_t(side)];
        const Rect src = modeIconSrcRect(mode, armed, side);
        blitImageRect(fb, sheet_, src.x, src.y, src.w, src.h, modeIconRect.x, modeIconRect.y);
    } else {
        drawFrame(fb, modeIconRect.x, modeIconRect.y, modeIconRect.w, modeIconRect.h, kInkGold);
    }
}

void BattleHud::drawTerrainData(IndexedFramebuffer& fb, const FontAtlas& font, const BattleModel& model,
                                const BattleUnit& bu, int tx, int ty) const {
    const MapHex* hex = hexAt(model.set.map, bu.hexId);
    if (!hex) return;  // the original's no-unit path returns at hex == -1
    const TerrainDataText text = unitTypes_ && tileInfo_ && terrFx_ && transFx_
                                     ? terrainDataText(bu, *hex, *unitTypes_, model.set.map, *tileInfo_, *terrFx_,
                                                       *transFx_)
                                     : TerrainDataText{terrainHeightLine(*hex), {}, {}};
    const std::string* lines[3] = {&text.height, &text.cover, &text.morale};
    for (size_t i = 0; i < 3; ++i)
        if (!lines[i]->empty()) font.drawTextPreserve(fb, tx + kTerrainTextX, ty + kTerrainTextY[i], *lines[i]);
}

// FUN_0049ba10 over the state-2 plate (drawUnitPanel): per row the label, the
// value and the delta, then the pips (FUN_0049bf60, after the text).
void BattleHud::drawLeaderBox(IndexedFramebuffer& fb, const FontAtlas& font, const LeaderBoxStats& box, int px,
                              int py) const {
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
    if (!sheetLoaded_) return;
    const LeaderBoxPips pips = leaderBoxPips(box.combatCounter);
    int x = px + kLeaderPipX;
    for (int i = 0; i < pips.big; ++i, x += kLeaderPipBigStep)
        blitImageRect(fb, sheet_, kLeaderPipBigSrc.x, kLeaderPipBigSrc.y, kLeaderPipW, kLeaderPipH, x,
                      py + kLeaderPipY, /*colorKey0=*/true);
    x -= kLeaderPipBackUp;
    for (int i = 0; i < pips.small; ++i, x += kLeaderPipSmallStep)
        blitImageRect(fb, sheet_, kLeaderPipSmallSrc.x, kLeaderPipSmallSrc.y, kLeaderPipW, kLeaderPipH, x,
                      py + kLeaderPipY, /*colorKey0=*/true);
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

namespace {

// 00432570. Fleeing and low supply include visible opponents. Pending
// reinforcements have a map location but no active index in state.units.
bool highlightUnit(const BattleState& state, const BattleUnit& u, BattleModel::Highlight choice,
                   const SpreadTable* weapons) {
    using Highlight = BattleModel::Highlight;
    if (choice == Highlight::Reinforcements) return u.arrivalTurn != 0;
    if (u.arrivalTurn > 0) return false;
    switch (choice) {
        case Highlight::Ready:
            return u.side == state.viewerSide() && u.mp > 0;
        case Highlight::Fleeing:
            return isRouted(u);
        case Highlight::LowSupply: {
            if (!weapons) return false;
            const int full = weaponSupplyInfo(u, *weapons).fullSupply;
            return full > 0 && u.supply <= full / 2;
        }
        case Highlight::Commanders:
            return u.side == state.viewerSide() &&
                   (validOrg(state, u.attachedOrgIdx) ||
                    (validOrg(state, u.orgIdx) &&
                     state.orgs[size_t(u.orgIdx)].level == (state.scenarioLevel == 2 ? 0 : 1)));
        default:
            return false;
    }
}

}  // namespace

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

    drawOverviewContent(fb, model, minimapContentRect());
    const Rect vp = minimapViewportRect(cam);
    drawFrame(fb, vp.x, vp.y, vp.w, vp.h, kViewportInk);
}

void BattleHud::drawOverviewContent(IndexedFramebuffer& fb, const BattleModel& model, Rect content,
                                    std::optional<int> arrivalTurn) const {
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
                // 00431da0 offsets odd columns just like 004321d0's dots.
                const int y = row * kMinimapHexPx - (col & 1);
                const int clip = std::max(0, -y);
                const auto tile = [&](int id) {
                    if (const auto cell = tiles_->minimapCellForTileId(id))
                        blitImageRect(fb, *cell->sheet, cell->srcX, cell->srcY + clip, cell->w, cell->h - clip,
                                     dx, content.y + y + clip, /*colorKey0=*/true);
                };
                tile(hex.tileId);
                for (const int overlay : hex.list3)
                    if (overlay != kNoOverlayId) tile(overlay);
            }
        }
    }

    // 004321d0 shifts odd columns up one pixel. The Overview clips at its own top.
    const auto dot = [&](int col, int row, uint8_t ink, bool outline = false) {
        if (col < 0 || col >= mapCols_ || row < 0 || row >= mapRows_) return;
        const int dx = content.x + col * kMinimapHexPx;
        const int dy = content.y + std::max(0, row * kMinimapHexPx - (col & 1));
        const auto mark = outline ? drawFrame : fillRect;
        mark(fb, dx, dy, kMinimapHexPx, kMinimapHexPx, ink);
    };
    const auto& state = model.state;
    if (arrivalTurn) {
        // 00432390 uses colors 004f1128/2c and outlines ranged arrivals.
        for (const BattleUnit& u : state.pendingReinforcements) {
            if (u.side != state.currentSide || u.arrivalTurn != *arrivalTurn) continue;
            const bool ranged = weapons_ && weaponIntCol(u, *weapons_, "Range", 0) >= 2;
            dot(HexGeometry::colOf(u.hexId), HexGeometry::rowOf(u.hexId), u.side == 0 ? 249 : 252, ranged);
        }
    } else {
        for (const BattleUnit& u : state.units) {
            if (state.removedFromRoster(u) || !state.unitVisible(u)) continue;
            dot(HexGeometry::colOf(u.hexId), HexGeometry::rowOf(u.hexId), u.side == 0 ? kRedDotIndex : kBlueDotIndex);
        }
    }

    // 00431da0: 00432570 highlights OVER normal dots and UNDER the viewport.
    constexpr uint8_t kHighlightInk = 250;  // 004f1134
    if (model.display.highlight == BattleModel::Highlight::VictoryPoints) {
        for (int col = 0; col < mapCols_; ++col) {
            for (int row = 0; row < mapRows_; ++row) {
                const int id = col * 100 + row;
                const MapHex* hex = hexAt(model.set.map, id);
                if (!hex || supplyFlagSum(*hex) > 0) continue;
                const auto vp = state.vpPairAt(hex, id);
                if (vp[0] + vp[1] > 0) dot(col, row, kHighlightInk);
            }
        }
    } else if (model.display.highlight) {
        for (const BattleUnit& u : state.rosterRecords()) {
            if (state.removedFromRoster(u) || !state.unitVisible(u)) continue;
            if (highlightUnit(state, u, *model.display.highlight, weapons_))
                dot(HexGeometry::colOf(u.hexId), HexGeometry::rowOf(u.hexId), kHighlightInk);
        }
    }
}

}  // namespace cwg2
