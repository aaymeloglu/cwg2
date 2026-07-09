#include "shell/screens/battle_hud.h"

#include <algorithm>
#include <cctype>
#include <stdexcept>

#include "assets/lbm.h"
#include "battle/hex_geometry.h"
#include "render/blit.h"
#include "shell/screens/select_common.h"
#include "ui/font_atlas.h"

namespace cwg2 {

namespace {

// --- Bottom-bar geometry -----------------------------------------------
// CODE-EXACT, ui_RegisterUiWindows (00440270) case 0x3a0/0x3a1's CreateWindow
// record table (dword-indexed at DAT_005f44ec[slot*0x12 + field]; field 2/3/
// 4/5 = x/y/w/h). DAT_005f4de8 (added to every one of these y's) is a bottom-
// bar vertical-origin global whose own initializer wasn't chased this task;
// treated as 0 (fullscreen battle, no separate window chrome) -- the
// resulting bar occupies y=365..480 = 115px = ~24% of 480, matching
// battlefield.md's "~1/5 screen height" exactly, which is the cross-check
// that this assumption is right.
constexpr int kBarY = 365;               // DAT_005f4de8 + 0x16d
constexpr int kPanelH = 74;              // Unit1/Unit2 h
constexpr int kBarH = 480 - kBarY;       // panels + button row + wood margin

// Unit1 (left/Confederate) = {0, kBarY, 320, 74}; Unit2 (right/Union) =
// {320, kBarY, 320, 74} -- both records' x/w/h are literal (0x140=320,
// 0x4a=74), y identical to Unit1's.
constexpr int kPanelW = 320;

// Button-strip row: y = DAT_005f4de8 + 0x1b5 = 437 (the LATER of two
// assignments to the same field in ui_RegisterUiWindows -- 0x1ba is
// overwritten by 0x1b5 for every one of ButtonBar1/ButtonBar2/MessageBar/
// TurnDisplay, so 0x1b5 is the one that sticks). Height taken from the real
// SCRNPART.LBM pixel data (see kStripSrcY below), not a further decomp hop.
constexpr int kButtonStripY = 437;
constexpr int kButtonStripH = 22;

// Button x-spans, CODE-EXACT for g_CurrentPlayer==0 (Stage 5 has no AI turns
// yet, so "current player" == model.playerSide's own turn): ButtonBar1
// x=3,w=0x6f=111 (3 buttons; ui_ButtonBar1WndProc's 0x503 repaint handler
// draws its icons at +3/+0x28/+0x4d = +3/+40/+77, spacing 37 -- confirms 3
// buttons, not 5, in this window); ButtonBar2 x=114,w=0x50=80 (2 buttons,
// ~40px each); MessageBar x=194,w=0x101=257; TurnDisplay x=451,w=0xc2=194.
// TurnDisplay's own 194px was initially a puzzle (too wide for "just a
// flag") until cross-checked against SCRNPART.LBM's own pre-composed
// button-strip row (rows 418-439 of the sheet): it packs flag+undo+icon+
// "turn" as ONE contiguous group -- resolving battlefield.md's open "flag
// plate's exact role" question: TurnDisplayClass draws the flag AND the
// undo/zoom/end-turn trio as one 4-slot group, not the flag alone.
constexpr Rect kBB1[3] = {{3, kButtonStripY, 37, kButtonStripH},
                          {40, kButtonStripY, 37, kButtonStripH},
                          {77, kButtonStripY, 37, kButtonStripH}};
constexpr Rect kBB2[2] = {{114, kButtonStripY, 40, kButtonStripH},
                          {154, kButtonStripY, 40, kButtonStripH}};
constexpr Rect kMessage{194, kButtonStripY, 257, kButtonStripH};
constexpr Rect kTurnGroup[4] = {{451, kButtonStripY, 48, kButtonStripH},
                                {499, kButtonStripY, 48, kButtonStripH},
                                {547, kButtonStripY, 48, kButtonStripH},
                                {595, kButtonStripY, 50, kButtonStripH}};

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
struct PanelLayout {
    Rect portrait, stat, terrainThumb, nameOrg;
};
constexpr PanelLayout kLeftLayout{{6, 4, 69, 58}, {77, 3, 145, 60}, {226, 4, 75, 34}, {228, 38, 74, 25}};
constexpr PanelLayout kRightLayout{{19, 4, 69, 58}, {90, 3, 145, 60}, {239, 4, 75, 34}, {241, 38, 74, 25}};

Rect offsetBy(const Rect& r, int dx, int dy) { return {r.x + dx, r.y + dy, r.w, r.h}; }

// --- SCRNPART.LBM source regions ----------------------------------------
// Pixel-dumped (loadLbm + a hand connected-component/row-run scan, this
// task's own version of the FULL_A.LBM method briefing_screen.cpp cites):
// two near-identical pre-composed 640-wide button-strip rows live at source
// y=418-439 and y=450-471. Row 1 bakes a RED/white (Confederate) flag icon
// into its TurnDisplay group; row 2 the presumed Union counterpart -- picked
// by model.playerSide (Stage 5 has no AI turn to make g_CurrentPlayer diverge
// from it). NOT verified against a live Union-side capture (the oracle
// session only played Confederate) -- Task 13 flag.
constexpr int kStripSrcY[2] = {418, 450};

// Colors sampled directly from SCRNPART.LBM's own pixel data (a scratch dump,
// this task) so every literal below is guaranteed to be a real, in-palette
// index rather than an invented RGB guess -- the same safety concern that
// makes every other screen in this codebase either blit real art or reuse
// Win95Style's already-resolved indices.
constexpr uint8_t kWoodFillIndex = 200;    // panel background (a background wood pixel)
constexpr uint8_t kTerrainFillIndex = 80;  // minimap flat terrain placeholder (a grass-thumbnail pixel)
constexpr uint8_t kRedDotIndex = 135;      // pure red (a Confederate flag-icon pixel)
constexpr uint8_t kBlueDotIndex = 149;     // a Union-blue flag-icon pixel
constexpr uint8_t kViewportInk = 255;      // white
constexpr uint8_t kInkGold = 224;          // briefing_screen.cpp's own ink, shared master-palette convention

Rect clampInside(const Rect& outer, Rect r) {
    r.w = std::min(r.w, outer.w);
    r.h = std::min(r.h, outer.h);
    r.x = std::clamp(r.x, outer.x, outer.x + outer.w - r.w);
    r.y = std::clamp(r.y, outer.y, outer.y + outer.h - r.h);
    return r;
}

}  // namespace

void BattleHud::load(const GameDataPaths& paths) {
    try {
        sheet_ = loadLbm(paths.picsDir() / "SCRNPART.LBM");
        sheetLoaded_ = true;
    } catch (const std::exception&) {
        sheetLoaded_ = false;
    }
}

void BattleHud::resetMinimap(int mapCols, int mapRows) {
    mapCols_ = mapCols;
    mapRows_ = mapRows;
    // DRLOverviewWindowClass's own record (ui_RegisterUiWindows, the
    // g_ScenarioLoaded!=0 branch -- a battle always has a loaded scenario):
    // x=0x12c=300, y=0x28=40 fixed; w=xsize*3+2, h=ysize*3+12.
    minimapRect_ = {300, 40, mapCols * kMinimapHexPx + 2, mapRows * kMinimapHexPx + kMinimapTitleH};
    minimapFocused_ = false;
    minimapDragging_ = false;
}

void BattleHud::noteSelection(int side, int unitIndex) {
    if (side < 0 || side > 1) return;
    lastSelected_[size_t(side)] = unitIndex;
}

Rect BattleHud::bottomBarRect() { return {0, kBarY, kPanelW * 2, kBarH}; }

Rect BattleHud::panelRect(int side) { return {side == 0 ? 0 : kPanelW, kBarY, kPanelW, kPanelH}; }

Rect BattleHud::messageRect() { return kMessage; }

Rect BattleHud::buttonRect(int index) {
    if (index >= 0 && index < 3) return kBB1[index];
    if (index >= 3 && index < 5) return kBB2[index - 3];
    if (index == 5) return kTurnGroup[0];
    if (index >= 6 && index < 9) return kTurnGroup[index - 5];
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
    constexpr int kScreenW = 640, kScreenH = 480;
    Rect r = minimapRect_;
    r.x = std::clamp(x, 0, std::max(0, kScreenW - r.w));
    r.y = std::clamp(y, 0, std::max(0, kScreenH - r.h));
    return r;
}

int BattleHud::hoverButtonIndex() const {
    for (int i = 0; i < kButtonCount; ++i)
        if (buttonRect(i).contains(hoverX_, hoverY_)) return i;
    return -1;
}

std::string BattleHud::messageText() const {
    const int idx = hoverButtonIndex();
    if (idx < 0) return "";
    const char* hint = buttonHint(idx);
    return hint ? hint : "";
}

void BattleHud::handleEvent(const UiEvent& e, Camera& cam) {
    if (e.type == UiEvent::MouseMove) {
        hoverX_ = e.x;
        hoverY_ = e.y;
        if (minimapDragging_) minimapRect_ = clampedMinimapRect(e.x - dragOffsetX_, e.y - dragOffsetY_);
        return;
    }

    if (e.type == UiEvent::MouseDown) {
        const Rect titleBar{minimapRect_.x, minimapRect_.y, minimapRect_.w, kMinimapTitleH};
        if (titleBar.contains(e.x, e.y)) {
            minimapFocused_ = true;
            minimapDragging_ = true;
            dragOffsetX_ = e.x - minimapRect_.x;
            dragOffsetY_ = e.y - minimapRect_.y;
            return;
        }
        const Rect content = minimapContentRect();
        if (content.contains(e.x, e.y)) {
            minimapFocused_ = true;
            const int col = std::clamp((e.x - content.x) / kMinimapHexPx, 0, std::max(0, mapCols_ - 1));
            const int row = std::clamp((e.y - content.y) / kMinimapHexPx, 0, std::max(0, mapRows_ - 1));
            cam.scrollTo(col, row);
            return;
        }
        // battlefield.md: "reverts on clicking the main map" -- any click
        // outside the whole minimap window (title bar or content) drops focus.
        if (!minimapRect_.contains(e.x, e.y)) minimapFocused_ = false;
        return;
    }

    if (e.type == UiEvent::MouseUp) {
        minimapDragging_ = false;
        return;
    }
}

void BattleHud::render(AppContext& ctx, IndexedFramebuffer& fb, const BattleModel& model,
                       const Camera& cam) const {
    // Panel backgrounds first -- everything else this function draws layers
    // on top.
    fillRect(fb, panelRect(0).x, panelRect(0).y, panelRect(0).w, panelRect(0).h, kWoodFillIndex);
    fillRect(fb, panelRect(1).x, panelRect(1).y, panelRect(1).w, panelRect(1).h, kWoodFillIndex);

    // Button strip: the real pre-composed SCRNPART.LBM row for whichever side
    // is acting (see kStripSrcY's citation); a flat wood fallback if the
    // sheet didn't load, matching every other optional-art screen's
    // tolerance.
    const int stripSrcY = kStripSrcY[model.playerSide == 1 ? 1 : 0];
    if (sheetLoaded_) {
        blitImageRect(fb, sheet_, 0, stripSrcY, 640, kButtonStripH, 0, kButtonStripY);
    } else {
        fillRect(fb, 0, kButtonStripY, 640, kButtonStripH, kWoodFillIndex);
    }

    const FontAtlas* font = ctx.smallFont.get();
    if (font) {
        const std::string msg = messageText();
        if (!msg.empty())
            parchment::drawCentered(fb, *font, kMessage.x + kMessage.w / 2, kMessage.y + 2, msg, kInkGold);

        for (int side = 0; side < 2; ++side) {
            if (!lastSelected_[size_t(side)]) continue;
            const int idx = *lastSelected_[size_t(side)];
            if (idx < 0 || size_t(idx) >= model.set.roster.units.size()) continue;
            const UnitRecord& unit = model.set.roster.units[size_t(idx)];
            const Roster& roster = model.set.roster;

            const PanelLayout& layout = side == 0 ? kLeftLayout : kRightLayout;
            const Rect panel = panelRect(side);

            // Leader name + org text, directly concatenated with NO
            // separator glyph -- battlefield.md, confirmed against the oracle
            // pixel-for-pixel ("P.G.T. BeauregardPotomac Army", "Nathan
            // EvansEvans' Brigade": no space, no punctuation between the two).
            std::string nameOrg;
            const int leaderIdx = roster.leaderIndex(unit);
            if (leaderIdx >= 0) nameOrg += roster.leaders[size_t(leaderIdx)].name;
            const int orgIdx = roster.orgIndex(unit);
            if (orgIdx >= 0) nameOrg += roster.orgs[size_t(orgIdx)].name;
            const Rect nameOrgRect = offsetBy(layout.nameOrg, panel.x, panel.y);
            font->drawTextPreserve(fb, nameOrgRect.x, nameOrgRect.y, nameOrg);

            // Boot (movement) number -- rifle/ammo number deferred (no
            // corpus-pinned UDT field; see class doc).
            const Rect statRect = offsetBy(layout.stat, panel.x, panel.y);
            font->drawTextPreserve(fb, statRect.x + 2, statRect.y + 2, std::to_string(unit.movePoints));

            // Boxed strength number (men), where the last figurine slot sits
            // (figurine art itself deferred -- see class doc).
            const Rect strengthBox{statRect.x + statRect.w - 30, statRect.y, 28, statRect.h};
            drawFrame(fb, strengthBox.x, strengthBox.y, strengthBox.w, strengthBox.h, kInkGold);
            parchment::drawCentered(fb, *font, strengthBox.x + strengthBox.w / 2,
                                    strengthBox.y + strengthBox.h / 2 - font->height() / 2,
                                    std::to_string(unit.men), kInkGold);

            // Portrait/terrain-thumbnail plates: frame only (art deferred).
            const Rect portraitRect = offsetBy(layout.portrait, panel.x, panel.y);
            drawFrame(fb, portraitRect.x, portraitRect.y, portraitRect.w, portraitRect.h, kInkGold);
            const Rect thumbRect = offsetBy(layout.terrainThumb, panel.x, panel.y);
            drawFrame(fb, thumbRect.x, thumbRect.y, thumbRect.w, thumbRect.h, kInkGold);
        }
    }

    // --- Minimap window ---
    const Rect mm = minimapRect_;
    const Rect titleBar{mm.x, mm.y, mm.w, kMinimapTitleH};
    if (minimapFocused_) {
        ctx.style.drawSelectionBar(fb, titleBar);
    } else {
        ctx.style.drawButtonFace(fb, titleBar, /*pressed=*/false, /*focused=*/false, /*enabled=*/true);
    }
    if (font && ctx.menuFont) {
        // Title = the .MPF description upper-cased (battlefield.md); the
        // model doesn't currently carry the raw .MPF description text (only
        // the parsed MapInfo fields -- Task 13 flag if a title is wanted
        // pixel-exact), so this draws the scenario's own name as a
        // placeholder title, upper-cased the same way.
        std::string title = model.set.info.fullName;
        for (char& c : title) c = char(std::toupper(uint8_t(c)));
        ctx.menuFont->drawText(fb, titleBar.x + 4, titleBar.y + 2, title, ctx.style.selectedTextColor());
    }

    const Rect content = minimapContentRect();
    fillRect(fb, content.x, content.y, content.w, content.h, kTerrainFillIndex);

    for (const UnitRecord& u : model.set.roster.units) {
        static constexpr int kOffBoard = 99999;
        if (u.hexId == kOffBoard || u.arrivalTurn != 0) continue;
        const int col = HexGeometry::colOf(u.hexId);
        const int row = HexGeometry::rowOf(u.hexId);
        if (col < 0 || col >= mapCols_ || row < 0 || row >= mapRows_) continue;
        const int dx = content.x + col * kMinimapHexPx;
        const int dy = content.y + row * kMinimapHexPx;
        fillRect(fb, dx, dy, kMinimapHexPx, kMinimapHexPx, u.side == 0 ? kRedDotIndex : kBlueDotIndex);
    }

    const Rect vp = minimapViewportRect(cam);
    drawFrame(fb, vp.x, vp.y, vp.w, vp.h, kViewportInk);
}

}  // namespace cwg2
