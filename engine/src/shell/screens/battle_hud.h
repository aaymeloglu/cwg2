#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "assets/indexed_image.h"
#include "battle/battle_model.h"
#include "battle/camera.h"
#include "battle/tile_set.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/spread.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "rules/battle_state.h"
#include "shell/screen.h"
#include "ui/font_atlas.h"
#include "ui/widget.h"

namespace cwg2 {

// Stage 11 Task 5 (orders.md "1b. Charge" §2, `input_GetSelectedUnitMode`
// 00417bc0): the unit-panel mode/orders icon's own affordance, independent
// of whether Charge is actually ARMED (BattleScreenInput::chargeArmed() is
// the separate on/off half of the icon -- this is "is Charge even a legal
// action for this unit right now"). A free function (not a BattleHud member)
// -- pure over BattleState/SpreadTable, no BattleHud state needed, matching
// rules::isRouted/unitClassOf's own free-function shape -- and independently
// unit-testable without a live BattleHud (charge_screen_test.cpp's own
// citation). The full 00417bc0 ladder, in the pin's own order:
//   1. routed (isRouted) -> kRally iff `mp >= unitFullMp(unit)` (the SAME
//      "fullMP" fullness test manual-Rally's own kNotEnoughMp gate uses),
//      else kNone (a routed-but-not-yet-full unit shows nothing, not a
//      half-lit Rally icon).
//   2. not routed: kNone unless ALL of -- `mp>=2`; UNITTYPE.TXT's own
//      "Charge?" column != 0; class 1 (Infantry) or class 5 (Cavalry) or
//      `formation==1` (mounted/line, ANY class); an enemy-count radius gate
//      that ONLY applies for class 1 (radius 2) or class 5 (radius 4) --
//      `ai_DrlCountEnemiesWithinRange(unit,hex,radius)>=1` -- any OTHER
//      class reaching this rung via the bare `formation==1` arm skips the
//      radius gate entirely (the pin's own "radius is 0 for neither of
//      those" reading -- no radius to fail); `supply>=2`; and an MP
//      threshold that only constrains class 1/5 -- `mp>9` (class 1
//      formation 0, or class 5) or `mp>6` (class 1 formation 1) -- the
//      bare-`formation==1` arm again has no stated threshold beyond the
//      `mp>=2` gate already passed.
//   3. All of the above clear -> kCharge.
enum class UnitPanelMode { kNone, kRally, kCharge };
UnitPanelMode selectedUnitMode(const BattleState& state, int unitIdx, const SpreadTable& unitTypes);

// Unit panel strip selectors (re/notes/unit-panel-strip.md "Selectors"). Each
// returns a WEAPPART.LBM frame index: tier 0..3, +4 at night.
int orgFigurineFrame(int stat7, bool night);     // 0049dc70
int healthFigurineFrame(int stat8, bool night);  // 0049dbb0
int moraleFigurineFrame(int stat9, bool night);  // 0049daf0
// 0049da50: UNITTYPE.TXT "4th dude" (+0x60) for the unit's type, clamped to
// 0..13, +13 at night. 13 is the original's harmless next-row quirk.
int unitTypeCardFrame(const BattleUnit& u, const SpreadTable& unitTypes, bool night);
// FUN_0047a0c0: meter fill cell for a stat, 0 low (<40), 1 mid, 2 high (>=60).
int meterFillTier(int value);
// FUN_0047a030: the morale meter's fill cell, in meterFillTier's terms. 0 when the
// unit fails 00464d50(u, 0.0) (rules::attackNumberClears); else 2 when it is strong
// (UNITTYPE "Charge?" 0: 00464d50(u, 0.2); "Charge?" set: 00464ca0,
// rules::chargeReadyInPlace), else 1. Reads stat9, so after #103's stores.
int moraleFillTier(const BattleState& state, int unitIdx, const SpreadTable& unitTypes, const SpreadTable& weapons);

// The terrain thumbnail cell for a hex (FUN_0049b720; re/notes/unit-panel-strip.md
// "Stage 35 pins"): the TRANSFX row whose TerrFX ID equals the hex's whole u2
// word, first row wins, gives its Graphic id; no row gives cell 0. No bit
// decomposition and no night or side input. A Graphic id outside the 22 cells
// also gives 0 (none ships).
int terrainThumbCell(const MapHex& hex, const TransFxTable& transFx);

// Expanded stat block (ui_DrawUnitStatBlockExpanded 0049c5e0; re/notes/
// unit-panel-strip.md "Expanded view (Stage 32 pins)").
// WEAP_SML.LBM cell for a WEAPON.TXT Graphic ID: id - 1 (loader_ReadWeaponTable
// 00406960), nullopt outside the sheet's 63 cells (the original asserts).
std::optional<int> weaponPictureCell(int graphicId);
// The weapon text branch on Range (0049c770): Range <= 1 puts the name on the
// lower line and shows Power / HandtoHand; Range > 1 puts it on the upper line
// and shows "R <range>" / "AP <power>".
struct WeaponTextLines {
    bool nameOnTop = false;
    std::string upper, lower;  // the right-aligned pair at (+0x8d, +5) / (+0x8d, +0xe)
};
WeaponTextLines weaponTextLines(int range, int power, int handToHand);
// Org (stat7) / Hlth (stat8) underlines: each is drawn when the stat equals
// the rest/dig-in leader cap (rules::restDigInCap). {org, health}.
std::array<bool, 2> statCapUnderlines(const BattleState& state, const BattleUnit& unit);

// Leader box (FUN_0049ba10, the portrait slot with row 0 on; unit-panel-strip.md
// "Leader box" and "Leader box: delta digit strips and the helper"). The record
// is unitLeaderRecordIdx's kAttachedOwnSide pick (0044b220 / 0044b7a0), which the
// name strip's leader slot (0049aa30) also reads. value = I, 0044b220's rescaled
// and blended stat after clamping; delta = I - B, B being 0044b7a0's clamped raw stat. Order
// Infl / Org / Loyl = u6 / u7 / u8. health is the record's raw +0x78, unset with
// no leader (B and I then read 1, as leaderInfluenceValue's 0 -> clamp does).
struct LeaderBoxStats {
    int leaderIdx = -1;  // BattleState::leaders index, -1 = none
    std::array<int, 3> value{1, 1, 1};
    std::array<int, 3> delta{};
    std::optional<int> health;
    // The panel unit's own +0xd4 (BattleUnit::combatCounter), set with or without a leader: 0049ba10
    // passes the unit to the pips (49bf4b), and no leader test precedes the call (bytes: its only early
    // returns, 49bac5..49bb03, test the unit or the panel selection).
    int combatCounter = 0;
};
LeaderBoxStats leaderBoxStats(const BattleState& state, const BattleUnit& unit);

// The compact panel and Armory both read the same leader's +4 and +0x7c.
struct LeaderDisplay {
    std::string_view name;
    int portraitGfxId;
};
std::optional<LeaderDisplay> leaderDisplay(const BattleState& state, const std::vector<LeaderRecord>* records,
                                           int idx);

// The leader box's pips (FUN_0049bf60, bytes 49bf60..49c078; pins-gaps §2.2): v = the counter,
// n = v/2, big = n/5, small = n%5; but v > 20 (49bfb1 cmp edi, 0x14; jle) gives 4 big and no small,
// so 20 draws 2 big pips and 21..40 draw 4.
struct LeaderBoxPips {
    int big = 0;
    int small = 0;
    bool operator==(const LeaderBoxPips&) const = default;
};
LeaderBoxPips leaderBoxPips(int combatCounter);
// x of a delta's first digit cell, relative to the portrait rect (0049ba10.c:63-69):
// +0x31, or +0x2f for d <= -10 (its '-' takes a cell); nullopt at d == 0 (not drawn).
std::optional<int> leaderBoxDeltaX(int delta);

// Leader-rating sabres beside the compact portrait (FUN_0049d7e0, called by
// 0049c080; unit-panel-strip.md "Leader-rating sabres"): v = trunc((4*Infl +
// 3*(Org+Loyl)) * 0.1) * 10 clamped to 0..1000 over the leader box's I values;
// full = v*10/2000 marks, plus a half mark when v - 200*full >= 100.
struct LeaderRatingMarks {
    int full = 0;
    bool half = false;
    bool operator==(const LeaderRatingMarks&) const = default;
};
LeaderRatingMarks leaderRatingMarks(const LeaderBoxStats& box);
// The marks for a rating v, shared with the Armory's sabres (004cd2b0, whose v carries a health factor;
// pins-armory-paint.md §6.3): full = v*10/2000, half when v - 200*full > 99.
LeaderRatingMarks ratingMarksOf(int v);

// Expanded terrain view (FUN_0049b420, row 2 on; unit-panel-strip.md "Row 2
// expanded"): the three text lines over the compact thumbnail, for the unit at
// its own hex. height reads MHX field 6 (hex +0x38, MapHex::elevGrid); cover is
// "Cvr : natural/prepared" (TERRFX cols 13/12 plus the .TMD overlay, E+0x2c then
// E+0x28) and morale "Morale : n" (col 16 plus .TMD col 0), both from
// state_BuildTerrainEffects (00414c40) = terrainEffectSum. cover / morale are
// empty when the lookup misses (the original asserts; the port never invents a
// value). `hex` is the map hex at unit.hexId.
struct TerrainDataText {
    std::string height, cover, morale;
};
TerrainDataText terrainDataText(const BattleUnit& unit, const MapHex& hex, const SpreadTable& unitTypes,
                                const ScenarioMap& map, const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                const TransFxTable& transFx);

// Stage 5 Task 11: the at-start battle HUD -- battlefield.md "Bottom bar" (two
// independently-persistent unit panels + button strip + message bar) and
// "Minimap window" (floating, draggable, click-to-recenter). Geometry below is
// CODE-EXACT from ui_RegisterUiWindows (00440270)'s CreateWindow records for
// GamePhase::Battle (0x3a0/0x3a1) and FUN_0049afd0 ("unitbox.c")'s identical
// per-element id table -- see battle_hud.cpp for the full citation on each
// rect. Chrome art is SCRNPART.LBM: pixel-dumped and compared against both
// PANEL.LBM and the oracle captures (re/oracle/13/17-*.png) for this task --
// SCRNPART.LBM is unambiguously the HUD sheet (portrait/figure/flag cutouts on
// a green colorkey, plus two pre-composed 640-wide button-strip rows), NOT
// PANEL.LBM (a plain wood-bordered document panel used elsewhere). This
// corrects BattleScreen's Task 10 placeholder, which blitted PANEL.LBM as a
// best-effort guess.
//
// Leader name and unit name are two INDEPENDENT text draws, not one
// concatenated field -- FUN_0049aa30 (called once per repaint from
// FUN_00478950, a separate pass from FUN_0049afd0's sub-element loop), see
// battle_hud.cpp's kLeaderNameX/kUnitNameX citation. The 4th sub-element rect
// FUN_0049afd0 dispatches (id 0x35b/0x35c) is a MODE/ORDERS icon
// (FUN_0049af00, sprite_PutSprite over an unpinned frame table), not text --
// an earlier reading of this task mistook it for the name/org rect; corrected
// after spec review.
//
// RESOLVED (Stage 31): the stat sub-rect's compact strip (icon column,
// WEAPPART figurines and type card, pips, meters, strength bar, digit-strip
// numbers) -- re/notes/unit-panel-strip.md, drawUnitPanel().
//
// RESOLVED (Stage 6 Task 11): the rifle/ammo number (battlefield.md "the
// 'ammo' HUD number") IS the live fire-power estimate, `FUN_0049d120`'s own
// second number draw (`combat_FireEstimateForOwnUnit`/`ForEnemyUnit`) --
// rules/fire_estimate.h ports it, drawUnitPanel() below wires it in.
//
// RESOLVED (Round-3): per-unit leader portraits -- .LDR field 11 ->
// LeaderRecord::portraitGfxId, indexing CLEADER.LBM/ULEADER.LBM the same way
// the briefing screen does (ui/leader_portrait.h, shared). Terrain
// thumbnail -- terrain.lbm/nterrain.lbm's 9-column grid, the cell picked by
// terrainThumbCell (FUN_0049b720, Stage 35).
//
// RESOLVED (Task 13 live-session round 2): the g_CurrentPlayer==1 (Union
// turn) button-strip REORDER ui_RegisterUiWindows' own record table
// specifies (TurnDisplay swaps to the left, ButtonBar1/2 to the right) is now
// implemented -- setCurrentSide() drives both the visual sub-blit
// composition and the hit-test rects (buttonRect(index, side)); see
// battle_hud.cpp's "Button strip: side-mirrored composition" citation for how
// the two content blocks (SCRNPART.LBM has no ready-made mirrored row) get
// relocated per side. The minimap's terrain layer is likewise now a real
// per-hex render (attachTileSet()), not a flat placeholder fill -- see
// tile_set.h's own "minimap's own THIRD... cell size" citation for the
// extraction mechanism DRLOverviewWindowClass's own CreateWindow record
// (sizing itself from the map's hex count, mapCols*3+2 x mapRows*3+12)
// already pointed at.
//
// RESOLVED (Stage 8, issue #8; Stage 32): the stat identities stat7=
// Organization, stat8=Health, stat9=Morale and the per-side "Toggle Unit
// Data" view (expandedView()), drawn as the original's expanded stat block
// (0049c5e0). Stage 33: the leader box (row 0, #136) and the expanded terrain
// view (row 2). Still deferred: the leader-box pips (#140).
class BattleHud {
public:
    BattleHud() = default;

    // Loads SCRNPART.LBM and WEAPPART.LBM (the unit strip's figurines and
    // type cards), plus the panel's deferred-art sheets promoted in
    // Round-3: CLEADER.LBM/ULEADER.LBM (leader portraits, keyed per-unit off
    // .LDR field 11 -- see kLeaderPortraitCellW's citation in
    // ui/leader_portrait.h) and terrain.lbm/nterrain.lbm (the terrain
    // thumbnail -- see terrainThumbCell). Both terrain sheets load; the paint picks
    // one by the turn schedule's night flag (periodNow). CLEADER/ULEADER have NO night
    // siblings (checked the corpus -- no NCLEADER.LBM/NULEADER.LBM ship). Every sheet here
    // is best-effort like every other optional HUD asset (BattleScreen::
    // hudBackground_ precedent) -- a missing one means a flat-fill/frame-only
    // fallback, never a blocked screen.
    void load(const GameDataPaths& paths);

    // Borrowed, not owned -- same lifetime contract as MapRenderer's own
    // tile-set reference (map_renderer.h): the caller (BattleScreen) must
    // keep the TileSet alive at least as long as this BattleHud. Optional:
    // nullptr (the default) means the minimap terrain draws its own flat-fill
    // fallback, matching every other "best-effort art" degrade in this file.
    // Enables the minimap's real per-hex terrain render (tile_set.h's
    // minimapCellForTileId).
    void attachTileSet(const TileSet* tiles) { tiles_ = tiles; }

    // Borrowed, same lifetime contract as attachTileSet -- Stage 6 Task 11:
    // the panel's own fire-estimate number (rules/fire_estimate.h) needs a
    // resolved WEAPON.TXT/UNITTYPE.TXT SpreadTable, which BattleScreen
    // already loads once at enter() (unitTypes_/weapons_) for combat
    // resolution; this HUD borrows the same tables rather than loading a
    // second copy. Optional: nullptr (the default) means the FP slot draws
    // nothing, matching every other "best-effort art" degrade in this file.
    void attachCombatTables(const SpreadTable* unitTypes, const SpreadTable* weapons) {
        unitTypes_ = unitTypes;
        weapons_ = weapons;
    }

    // Borrowed, same lifetime contract as attachTileSet: the terrain tables
    // BattleScreen loads at enter(), for the expanded terrain view's Cvr and
    // Morale lines (terrainDataText). Optional: without them (or without the
    // combat tables' UNITTYPE) those two lines are skipped; Height still draws.
    void attachTerrainTables(const TileInfoTable* tileInfo, const TerrFxTable* terrFx,
                             const TransFxTable* transFx) {
        tileInfo_ = tileInfo;
        terrFx_ = terrFx;
        transFx_ = transFx;
    }

    // Which side is currently taking its turn. Stage 6 Task 7: BattleScreen
    // now calls this with model.state.currentSide -- BOTH at enter() (the
    // opening half) and again every time TurnController::endHalf() flips
    // it, matching the plan's "BattleState::currentSide replaces every
    // Stage 5 playerSide proxy" directive. Drives BOTH the button strip's
    // visual composition and its hit-test rects (buttonRect(index, side))
    // -- see battle_hud.cpp's "Button strip: side-mirrored composition"
    // citation. Defaults to 0 (Confederate) so a caller that never calls
    // this gets the same layout the port always rendered before this
    // existed (and matches BattleState::currentSide's own default).
    void setCurrentSide(int side) {
        if (side == 0 || side == 1) currentSide_ = side;
    }
    // Test seam (Stage 6 Task 7): lets battle_screen_test.cpp assert the
    // strip actually re-mirrors after an end-turn, without re-deriving
    // buttonRect's own side-mirror geometry at the call site.
    int currentSide() const { return currentSide_; }

    // Positions the floating minimap window for a mapCols x mapRows map
    // (DRLOverviewWindowClass's own record: x=300,y=40 fixed;
    // w=mapCols*kMinimapHexPx+2, h=mapRows*kMinimapHexPx+kMinimapTitleH --
    // CODE-EXACT). Call once per scenario load (BattleScreen::enter(), once
    // the map size is known) -- resets any prior drag/focus.
    void resetMinimap(int mapCols, int mapRows);

    // 004bf710 clears both panel slots at handover. Within a half, inspecting
    // an enemy changes only the defender panel (0044a790).
    void clearPanelSelections();
    void noteSelection(int side, int stateIdx);
    // Manual-guard, not .at() -- matches noteSelection's own bounds check and
    // every other range check in this file (hoverButtonIndex, buttonRect):
    // an out-of-range side degrades to "no selection" rather than throwing.
    std::optional<int> lastSelected(int side) const {
        if (side < 0 || side > 1) return std::nullopt;
        return lastSelected_[size_t(side)];
    }

    // Minimap drag, click-to-recenter, and button/minimap hover (feeds the
    // message strip's hint text). Buttons are inert this task (Stage 6 wires
    // real actions) -- only messageText() reacts to hover.
    //
    // Returns true when the event's point falls on HUD chrome (the bottom
    // bar OR the live minimap rect, dragging included) -- Task 12's own
    // design call, endorsed over gating BattleScreen's map right-click/hover
    // on the raw rects itself: BattleScreen must not fire its map-hex hit-
    // test when the click/hover is over HUD chrome (the minimap floats over
    // the map and may overlap the bottom bar too -- both period-accurate,
    // both need this same one check). MouseMove always returns a real
    // consumed/not-consumed answer (never swallows the move itself -- the
    // caller still needs hoverX_/hoverY_-independent state like edge-scroll
    // tracking); MouseDown/MouseUp answer the same "was this point HUD
    // chrome" question.
    // The mode-icon hint reads the live selection on entry (0042aef0).
    bool handleEvent(const UiEvent&, Camera& cam, const BattleModel* model = nullptr);

    void render(AppContext&, IndexedFramebuffer&, const BattleModel&, const Camera& cam) const;

    // --- Bottom-bar geometry, CODE-EXACT (see battle_hud.cpp) ---
    static Rect bottomBarRect();
    // 0 = left/Confederate, 1 = right/Union. Stage 7 Task 6 left this UNWIRED
    // (see modeIconClicked below for the click handler that now fills that gap):
    // the original's SOUNDFX.TXT Action 4 (Charge) is played by
    // input_HandleUnitActionClick (00417d20), called from PC_UNIT1's own
    // unit-info-panel window (ui_Unit1WndProc 00478500, ui.md's window-class
    // table) -- av.md's caller census names it a "unit-box click ack" with
    // no legality gate and no state change of its own, i.e. a UI click
    // gesture on the SAME persistent panel this rect renders, not an order.
    // RESOLVED: Stage 10 Task 12 (orders.md "1a. Manual Rally") gave this
    // click gesture its Rally destination (input_HandleUnitActionClick's
    // own outcomeCode==2 top-level branch); Stage 11 Task 5 (orders.md
    // "1b. Charge") then landed the Charge half of the SAME gesture --
    // BattleScreenInput::toggleCharge() plays SoundFxAction::kCharge (Action 4)
    // on the non-routed branch of this same panel click, so the deferral
    // this comment used to flag no longer applies to either branch.
    static Rect panelRect(int side);
    // The mode/orders icon's screen rect (element 0x35b / 0x35c) for `side`.
    static Rect modeIconRect(int side);
    // True iff this left MouseDown lands on modeIconRect(side): the Rally /
    // Charge click (input_HandleUnitActionClick 00417d20). 0043d060 builds its
    // only zones, 0x35d (left panel) and 0x35e (right), from the unmodified
    // rect of element 0x35b, the mode icon -- not the whole panel, so the
    // portrait / stat / terrain row toggles (handleEvent) never reach it. Pure
    // geometry, like buttonClicked.
    // The minimap window above the icon takes the click (panelWindowAt).
    bool modeIconClicked(const UiEvent& e, int side) const {
        return e.type == UiEvent::MouseDown && !e.rightButton && panelWindowAt(e.x, e.y) &&
               modeIconRect(side).contains(e.x, e.y);
    }
    // #137: true iff (x,y) is inside either unit-panel window. The floating
    // minimap is a window above the panels, so a point under it is not a
    // panel's. BattleScreen refuses a left click here during an AI half
    // (unit-panel-strip.md "AI-half gate").
    bool panelWindowAt(int x, int y) const {
        return !minimapRect().contains(x, y) && (panelRect(0).contains(x, y) || panelRect(1).contains(x, y));
    }
    // #405: true iff the floating Overview takes a mouse event at (x,y): the point is on it, or it is
    // being dragged. It is a popup the frame [005f417c] owns (0x68, style 0x80c04000, 00440270), so it
    // stays enabled when the frame is disabled. Everything else on screen is the frame (its menu bar
    // and client area) or a WS_CHILD of it: the map 0x67, the unit panels 0x74/0x75, ButtonBar1 0x346,
    // ButtonBar2 0x347, the message bar 0x348 and the Turn Display 0x349 (created by 0043c8d0).
    bool overviewTakesMouse(int x, int y) const { return minimapDragging_ || minimapRect().contains(x, y); }
    // #405: forgets the pointer, as when it leaves every hover area (0044fa80 blanks the bar on -1).
    // Every computer-half tick calls it: the disabled strip gets no WM_MOUSEMOVE, so no button or panel
    // hint may stay ahead of the computer's status text (messageText's order).
    void clearHover() {
        hoverX_ = hoverY_ = -1;
        panelHoverArea_ = -1;
        panelHint_.clear();
    }
    struct NameTarget {
        int unitIdx;
        bool leader;
    };
    std::optional<NameTarget> nameTargetAt(int x, int y) const;
    static Rect messageRect();
    // Left-to-right on screen: 0-2 = ButtonBar1 (dig-in/rest/formations),
    // 3-4 = ButtonBar2 (command tent/menu), 5 = the flag plate (no hint,
    // side/turn indicator), 6-8 = TurnDisplay's own button trio (undo/zoom/
    // end turn) -- battlefield.md's table, id-cross-checked against
    // ui_ButtonBar1WndProc's (004bad20) own icon-draw offsets (+3/+40/+77,
    // spacing 37, matching BB1's 3-button/111px-wide record exactly).
    static constexpr int kButtonCount = 9;
    // `side` selects which of the two mirrored layouts (0 = Confederate:
    // ButtonBar groups left, TurnDisplay group right; 1 = Union: reversed --
    // see battle_hud.cpp's own citation) the semantic button at `index`
    // currently occupies on screen; `index`'s own meaning (which physical
    // button it is) does NOT change with side. Defaults to 0 so every
    // pre-existing call site (including static-only test call sites with no
    // BattleHud instance to read currentSide_ from) keeps compiling as the
    // Confederate layout, unchanged.
    static Rect buttonRect(int index, int side = 0);
    static const char* buttonHint(int index);  // nullptr for index 5 (the flag)
    // TurnDisplay's own trio (index 6-8: undo/zoom/end turn -- kButtonCount's
    // own citation). Stage 6 Task 7 wires end-turn; Task 8 wires undo.
    static constexpr int kEndTurnButtonIndex = 8;
    static constexpr int kZoomButtonIndex = 7;
    static constexpr int kUndoButtonIndex = 6;
    // ButtonBar1's own trio (index 0-2 -- kHints' own citation, battle_hud.cpp).
    // Stage 6 Task 8.5 wires all three.
    static constexpr int kDigInButtonIndex = 0;
    static constexpr int kRestButtonIndex = 1;
    static constexpr int kFormationButtonIndex = 2;
    // Index 3 -- "Go to the Command Tent" (kHints' own citation). Stage 6
    // Task 13 wires it to the Command Tent overlay.
    static constexpr int kTentButtonIndex = 3;
    // Index 4 -- "Toggle the Menu Bar" (kHints' own citation; battlefield.md's
    // FUN_004d2d10 ButtonBar2 handler). Stage 6 Task 14 wires it to show/hide
    // the top drop-down menu strip.
    static constexpr int kMenuButtonIndex = 4;

    // BattleScreen calls this whenever its UndoStack's empty() state might have changed (orders.md §4:
    // the TurnDisplay paint reads g_UndoSnapshotPending directly). TurnDisplay's paint (004c4bb0) draws
    // Undo's normal cut 583008 when it is set and the disabled cut 5812e2 (MOUSE01 (200,0xec)) when it is
    // not (#274). Defaults to false, the fresh battle's state.
    void setUndoEnabled(bool enabled) { undoEnabled_ = enabled; }

    // ButtonBar1's resting icons, as its 0x503 repaint (004bad20, 4bb2fc..4bb4d5) picks them. The window's
    // SCRNPART wood comes first (4bb30a..4bb32a); with no unit of the playing side selected
    // (DAT_005e1730 out of range, 4bb350..4bb374) nothing else is drawn, so the three buttons are bare wood
    // (nullopt). Otherwise each button gets its normal or disabled MOUSE01 cut from its pre-check's
    // silent twin: Dig In 004bb8b0, or 004bbbc0 for class 2 with the Engineer's cuts (4bb3c3); Rest
    // 004bb690; Formation 0045db30 (#274). The port asks checkDigIn for every class; 004bbbc0's own
    // works probe for the Engineer belongs to #87. ButtonBar2's repaint (0048a110: its wood, Tent, Menu)
    // follows.
    // BattleScreen pushes it before every paint (BattleScreenInput::buttonBar1Art).
    struct ButtonBar1Art {
        bool classTwoDigIn = false;
        bool digIn = false;
        bool rest = false;
        bool formation = false;
        bool operator==(const ButtonBar1Art&) const = default;
    };
    void setButtonBar1Art(std::optional<ButtonBar1Art> art) { buttonBar1Art_ = art; }
    const std::optional<ButtonBar1Art>& buttonBar1Art() const { return buttonBar1Art_; }

    // audio_PlayButtonFeedback's (00485090) pressed sprite: the MOUSE01.LBM
    // cut its caller names (00453f70's table) drawn over button `index` in
    // place of the strip's resting icon, until cleared (nullopt). Dig In has
    // two: `classTwoDigIn` picks ButtonBar1's class-2 cut (004bad20, 4baed9).
    // BattleScreen's ButtonPressFlash owns the timing; this is render state.
    void setPressedButton(std::optional<int> index, bool classTwoDigIn = false) {
        pressedButton_ = index;
        pressedClassTwoDigIn_ = classTwoDigIn;
    }
    std::optional<int> pressedButton() const { return pressedButton_; }
    bool pressedClassTwoDigIn() const { return pressedButton_ && pressedClassTwoDigIn_; }

    // True iff this MouseDown lands on button `index` in the CURRENT side's
    // mirrored layout -- i.e. buttonRect(index, currentSide_).contains(e.x,
    // e.y), without the caller re-deriving the side-mirror math itself.
    // BattleScreen uses this to dispatch a specific button's action; every
    // index this task doesn't wire (Task 8/8.5/13/14's own buttons) simply
    // has no caller yet.
    bool buttonClicked(const UiEvent& e, int index) const {
        return e.type == UiEvent::MouseDown && !e.rightButton &&
              buttonRect(index, currentSide_).contains(e.x, e.y);
    }

    // DRLOverviewWindowClass's own per-hex scale (ui_RegisterUiWindows) and
    // the title-bar height its own h-formula's "+12" budgets for.
    static constexpr int kMinimapHexPx = 3;
    static constexpr int kMinimapTitleH = 12;
    // 004d03b0 ShowWindow keeps the dragged location for the next restore.
    void setOverviewVisible(bool visible) {
        overviewVisible_ = visible;
        if (!visible) minimapDragging_ = minimapFocused_ = false;
    }
    bool overviewVisible() const { return overviewVisible_; }
    Rect minimapRect() const { return overviewVisible_ ? minimapRect_ : Rect{}; }
    Rect minimapContentRect() const;
    // 00431da0. The report supplies the turn for the 0x509 arrival pass,
    // using the same terrain and Display highlights as the battle map.
    void drawOverviewContent(IndexedFramebuffer& fb, const BattleModel& model, Rect content,
                             std::optional<int> arrivalTurn = {}) const;
    // 00432050 frames the camera scroll and current zoom span at three pixels
    // per hex. Keep the frame inside the minimap content (deviations row 1).
    Rect minimapViewportRect(const Camera& cam) const;
    bool minimapFocused() const { return minimapFocused_; }

    // The hovered button's hint string (battlefield.md's verbatim table) if
    // the mouse is over a button with one; else the latched panel hint
    // (#144, panelHoverHint below) if it has text; otherwise the last
    // map-hover hint BattleScreen supplied via setMapHint() (empty string if
    // none applies). HUD chrome wins where it would overlap the map hint.
    std::string messageText() const;

    // Task 12: BattleScreen calls this once per MouseMove that lands on the
    // map (not on HUD chrome -- see handleEvent's own consumed-bool note)
    // with the context hint battlefield.md's message strip shows for the
    // hovered hex ("LC - Move...", "LC Attack unit, RC Select unit", "LC for
    // Data, RC Select stacked unit"), or "" for no hint. Button hover in
    // messageText() overrides this; BattleScreen also clears it to "" itself
    // whenever the move lands on HUD chrome, so a stale map hint never lingers
    // once the pointer leaves the map.
    void setMapHint(std::string hint) { mapHint_ = std::move(hint); }
    // A direct message-bar write (the AI status, 00434b70's strings
    // 662/663/664): the last write wins, so a latched panel hint gives way
    // and stays away until the pointer enters another area.
    void setStatusText(std::string text) {
        panelHint_.clear();
        mapHint_ = std::move(text);
    }

    // The panel's three click-toggled rows (unit-panel-strip.md "Three toggles
    // per panel"): row 0 the portrait slot (leader box, "Toggle Leader Data"),
    // row 1 the stat block ("Toggle Unit Data", the expanded block 0049c5e0),
    // row 2 the terrain thumbnail ("Toggle Terrain Data", 0049b420). A left
    // MouseDown on a row's own sub-rect flips that row only (handleEvent);
    // toggleAllRows() is the 0x502/0xffff path. All start off (compact),
    // matching the persisted copies' initial 1.
    enum class PanelRow { kLeader = 0, kStat = 1, kTerrain = 2 };
    static constexpr int kPanelRows = 3;
    bool rowExpanded(int side, PanelRow row) const {
        if (side < 0 || side > 1) return false;
        return rowExpanded_[size_t(side)][size_t(row)];
    }
    // Row 1, the Stage 32 "Toggle Unit Data" view.
    bool expandedView(int side) const { return rowExpanded(side, PanelRow::kStat); }
    // 0x502 with wParam 0xffff (00478560:50-64, 0044e000:49-63): each of rows
    // 0-2 is flipped independently by FUN_00478b00, so the rows are not synced.
    // The charge row is not touched.
    void toggleAllRows(int side);

    // Shared MOUSE01 art for the combat report and supply ladders.
    const IndexedImage* buttonSheet() const { return mouse01Loaded_ ? &mouse01_ : nullptr; }

    // Stage 11 Task 5: the shared truth backing the mode/orders icon's ON/OFF
    // half (drawUnitPanel's own citation) -- BattleScreenInput::toggleCharge()/
    // chargeArmed()/clearChargeArmed() are the LOGIC-layer owner; these are
    // the pushed RENDER-state mirror this HUD reads at paint time, same
    // "push, don't pull" convention setUndoEnabled() already establishes for
    // UndoStack's own emptiness. Per side (the arm gesture is scoped to
    // whichever unit that side's own panel currently shows).
    // Any set ends that side's held Charge icon (holdChargeIcon).
    void setChargeArmed(int side, bool armed) {
        if (side != 0 && side != 1) return;
        chargeArmed_[size_t(side)] = armed;
        heldCharge_[size_t(side)].reset();
    }
    bool chargeArmed(int side) const {
        return (side == 0 || side == 1) && chargeArmed_[size_t(side)];
    }
    // 00476e60 sets the computer's Charge before the attack (477436).
    // 0048aba0 paints either side's Charge for the duration of combat.
    // `mode` is the charger's panel mode at the decision, held while the flag is: the original paints the
    // panel at 0048aba0:58 before the combat zeroes the attacker's MP, while the port resolves the melee
    // first and presents it after. It shows only while that side's panel shows `unitIdx`.
    void holdChargeIcon(int side, int unitIdx, UnitPanelMode mode) {
        if (side != 0 && side != 1) return;
        chargeArmed_[size_t(side)] = true;
        heldCharge_[size_t(side)] = HeldCharge{unitIdx, mode};
    }
    // Presentation releases the icon after the final notice. Any selection
    // also releases it, including the computer's (#254). The original clears the
    // flag only on the playing side's selection (00417010:141 -> 004175e0 -> 0042af20); the other side's
    // (00417010:115-124, 0044a790) leaves it, and during the computer's half the original takes no
    // selection click at all (ai_IsCurrentOrderUnitSelectable). The port does take right-clicks then.
    void releaseChargeIcon() {
        for (size_t side = 0; side < 2; ++side)
            if (heldCharge_[side]) setChargeArmed(int(side), false);
    }

private:
    // render()'s three layers, extract-method split (behavior-neutral --
    // quality review flagged render() as a single long function; each
    // helper below is exactly the body render() used to inline, with its
    // own citation comments moved along unchanged). Called in this fixed
    // order from render(): bar background/button-strip/message text, then
    // both unit panels, then the floating minimap window.
    void drawBottomBar(AppContext& ctx, IndexedFramebuffer& fb, int period) const;
    void drawUnitPanel(AppContext& ctx, IndexedFramebuffer& fb, const BattleModel& model, int side,
                       bool night) const;
    // ui_DrawUnitStatBlockExpanded (0049c5e0) at stat sub-rect origin (sx, sy);
    // `fp` is the fire estimate drawUnitPanel computes for both views.
    void drawExpandedStatBlock(IndexedFramebuffer& fb, const FontAtlas& font, const BattleModel& model,
                               const BattleUnit& bu, int side, int sx, int sy, std::optional<int> fp) const;
    // FUN_0049b420's text lines at terrain rect origin (tx, ty).
    void drawTerrainData(IndexedFramebuffer& fb, const FontAtlas& font, const BattleModel& model,
                         const BattleUnit& bu, int tx, int ty) const;
    // FUN_0049ba10 at portrait rect origin (px, py).
    void drawLeaderBox(IndexedFramebuffer& fb, const FontAtlas& font, const LeaderBoxStats& box, int px,
                       int py) const;
    // Turn-schedule period for the current turn,
    // cached per turn because it re-reads TURNTIME.TXT.
    int periodNow(const AppContext& ctx, const BattleModel& model) const;
    void drawMinimap(AppContext& ctx, IndexedFramebuffer& fb, const BattleModel& model,
                     const Camera& cam) const;

    // FUN_00478b00: new = 2 - (state == 2). An empty panel's row state is 0
    // (FUN_0047b590 / FUN_0047b510), so a toggle there always turns the row on.
    void toggleRow(int side, PanelRow row);
    // #144: the panel message-bar area under (x,y), as side * kPanelHoverAreaCount
    // + index into kPanelHoverAreas (battle_hud.cpp), or -1. The minimap
    // window above a panel is not the panel.
    int panelHoverAreaAt(int x, int y) const;
    std::string panelHoverHint(int area, const BattleModel* model) const;
    int hoverButtonIndex() const;
    Rect clampedMinimapRect(int x, int y) const;
    // The "is this point HUD chrome" predicate handleEvent's return value is
    // built from.
    bool coversPoint(int x, int y) const {
        return bottomBarRect().contains(x, y) || minimapRect().contains(x, y);
    }

    bool sheetLoaded_ = false;
    IndexedImage sheet_;  // SCRNPART.LBM
    bool weapSheetLoaded_ = false;
    IndexedImage weapSheet_;  // WEAPPART.LBM (figurines, type cards)
    bool weapSmlLoaded_ = false;
    IndexedImage weapSml_;  // WEAP_SML.LBM (expanded view's weapon pictures)
    mutable int periodTurn_ = -1;     // see periodNow()
    mutable int periodValue_ = 0;
    const TileSet* tiles_ = nullptr;  // borrowed; see attachTileSet()
    const SpreadTable* unitTypes_ = nullptr;  // borrowed; see attachCombatTables()
    const SpreadTable* weapons_ = nullptr;    // borrowed; see attachCombatTables()
    const TileInfoTable* tileInfo_ = nullptr;  // borrowed; see attachTerrainTables()
    const TerrFxTable* terrFx_ = nullptr;
    const TransFxTable* transFx_ = nullptr;
    bool mouse01Loaded_ = false;
    IndexedImage mouse01_;  // MOUSE01.LBM (the buttons' cuts, 00453f70)
    int currentSide_ = 0;             // see setCurrentSide()
    bool undoEnabled_ = false;        // see setUndoEnabled()
    std::optional<int> pressedButton_;  // see setPressedButton()
    bool pressedClassTwoDigIn_ = false;
    std::optional<ButtonBar1Art> buttonBar1Art_;  // see setButtonBar1Art()

    // Round-3 deferred-art promotions -- see load()'s own citation.
    bool confedPortraitLoaded_ = false;
    IndexedImage confedPortraits_;  // CLEADER.LBM
    bool unionPortraitLoaded_ = false;
    IndexedImage unionPortraits_;   // ULEADER.LBM
    std::array<bool, 2> terrainSheetLoaded_{};
    std::array<IndexedImage, 2> terrainSheets_;  // [night]: terrain.lbm, nterrain.lbm

    std::array<std::optional<int>, 2> lastSelected_{};
    // See setChargeArmed()'s own citation -- pushed render-state, not truth.
    std::array<bool, 2> chargeArmed_{};
    struct HeldCharge {
        int unitIdx;
        UnitPanelMode mode;
    };
    std::array<std::optional<HeldCharge>, 2> heldCharge_{};  // see holdChargeIcon()
    // See rowExpanded()'s citation: [side][row], true = row state 2.
    std::array<std::array<bool, kPanelRows>, 2> rowExpanded_{};
    // 0047b510 / 0047b590 restore these per-side preferences when a panel fills.
    std::array<std::array<bool, kPanelRows>, 2> savedRows_{};
    std::string mapHint_;
    // #144: input_RouteMsgBarHover (0044fa80) redispatches only when the area
    // changes, so the panel hint is computed on entering an area and kept;
    // a stat-row click clears it (0x350's input_ResetMsgBarText).
    int panelHoverArea_ = -1;
    std::string panelHint_;

    int mapCols_ = 0, mapRows_ = 0;
    Rect minimapRect_{300, 40, 0, 0};
    bool overviewVisible_ = true;
    bool minimapFocused_ = false;
    bool minimapDragging_ = false;
    int dragOffsetX_ = 0, dragOffsetY_ = 0;

    int hoverX_ = -1, hoverY_ = -1;
};

}  // namespace cwg2
