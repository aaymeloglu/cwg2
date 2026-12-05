#pragma once

// The unit panel's art cuts and draw helpers, shared by the battle HUD (battle_hud.cpp, whose citations
// these are) and the Armory's painter (shell/screens/armory_paint.cpp), which redraws the same strip,
// leader box and expanded block from the org record (pins-armory-paint.md §0, §9). Hoisted out of
// battle_hud.cpp's anonymous namespace in Stage 42; the values are unchanged.

#include <algorithm>
#include <cctype>
#include <string>

#include "assets/indexed_image.h"
#include "platform/framebuffer.h"
#include "render/blit.h"
#include "ui/font_atlas.h"

namespace cwg2::unit_panel_art {

// Panel digits: render_BuildFontFixed(FONTS.LBM, x, 0x19, 6, 8), digits 0-9
// then a blank cell. Five strips share the glyph shapes (0049fa20:24-25): black
// at x 0 (DAT_005e0640), olive at 0x92 (DAT_005f44dc) and red at 0xdb
// (DAT_005f4d64), the last two for the leader box's deltas; the Armory's
// trade-in reads yellow-green at 0x124 (DAT_005f4124) when >= 0 and orange at
// 0x16d (DAT_005f4ddc) when < 0 (pins-armory-paint.md §4, §9).
inline constexpr int kDigitSrcY = 0x19, kDigitW = 6, kDigitH = 8, kDigitBlankCell = 10;
inline constexpr int kDigitStripX = 0, kOliveDigitStripX = 0x92, kRedDigitStripX = 0xdb;
inline constexpr int kGreenDigitStripX = 0x124, kOrangeDigitStripX = 0x16d;

// WEAPPART.LBM (FUN_00455140): opaque 20x52 cells; night rows sit below day.
inline constexpr int kWeapCellW = 20, kWeapCellH = 52;
inline constexpr int kFigurineDayY = 0xbb, kFigurineNightY = 0xf0;
inline constexpr int kCardDayY = 0x139, kCardNightY = 0x16e;
inline constexpr int kCardsPerRow = 13;
enum Figurine { kOrgFig, kHealthFig, kMoraleFig };
// DAT_004f2d18/10/08 (panel 0), DAT_004f2d50/48/40 (panel 1).
inline constexpr int kFigurineGroupX[2][3] = {{0, 80, 160}, {240, 320, 400}};
inline constexpr int kCardBaseX[2] = {0, 0x104};  // DAT_004f2d20 / DAT_004f2d58

// SCRNPART.LBM cells (FUN_004554b0), all opaque except the supply pips.
// Stat-block plate, [side][state - 1]: DAT_004f2cb4[base + state], base 0 left,
// 3 right; state 1 compact, 2 expanded. Opaque.
struct CellXY {
    int x, y;
};
inline constexpr CellXY kPlateSrc[2][2] = {{{0x91, 0x99}, {0x122, 0x99}}, {{0, 0xd5}, {0x91, 0xd5}}};
inline constexpr int kPlateW = 0x91, kPlateH = 0x3c;
inline constexpr int kIconSrcX[2] = {0x228, 0x244};  // DAT_004f2ce4.. / DAT_004f2cf0..
inline constexpr int kIconW = 28;
struct IconCell {
    int srcY, h, dstY;
};
inline constexpr IconCell kIconCells[3] = {{0x5f, 18, 4}, {0x71, 17, 0x16}, {0x82, 17, 0x27}};  // boot, supply, rifleman
inline constexpr int kStripCellSrcY = 0x5f;
inline constexpr int kMeterFrameSrcX = 0x260, kMeterFrameW = 3, kMeterFrameH = 52;  // DAT_004f2cfc/d00
inline constexpr int kMeterFillSrcX = 0x266;  // + 3 * tier: DAT_004f2d74/d78/d7c, 3x1
inline constexpr int kStrengthEffSrcX = 0x270, kStrengthMenSrcX = 0x274, kStrengthW = 4;  // DAT_004f2d80/d84
inline constexpr int kPipSrcY = 0x60, kPipW = 5, kPipH = 12;
inline constexpr int kPipFullSrcX[2] = {0x266, 0x273};    // DAT_004f2d9c / DAT_004f2da0
inline constexpr int kPipSingleSrcX[2] = {0x26b, 0x278};  // DAT_004f2d98 / DAT_004f2da4

// ui_DrawUnitStatBlock draw list.
inline constexpr int kIconDstX = 3;
inline constexpr int kMpX = 0, kMpY = 7, kFpX = 10, kFpY = 0x2f;
inline constexpr int kCardX = 0x73, kCardY = 4, kStrengthNumX = 0x73, kStrengthNumY = 0x30;
inline constexpr int kFigurineX[3] = {0x20, 0x3c, 0x58};  // org, health, morale
inline constexpr int kFigurineY = 4;
inline constexpr int kPipX = 7, kPipY = 0x1a, kPipFullStep = 5, kPipSingleStep = 3;
inline constexpr int kMeterX[3] = {0x35, 0x51, 0x6d};  // org, health, morale (FUN_0049c3f0)
inline constexpr int kMeterFrameY = 4, kMeterBaseY = 0x37;
inline constexpr int kStrengthBarX = 0x88, kStrengthBarBaseY = 0x2e;  // FUN_0049c310
inline constexpr int kStrengthBarFull = 84;
inline constexpr int kMovePointsHidden = 20000;  // MP draws only below this

// ui_DrawUnitStatBlockExpanded (0049c5e0) draw list, unit-panel-strip.md
// "Expanded view (Stage 32 pins)". WEAP_SML.LBM (ui_LoadWeaponPortraits
// 0049a820): 63 cells of 128x19, cell i at (128*(i/21), 19*(i%21)), colour 0 keyed.
inline constexpr int kWeapSmlCellW = 128, kWeapSmlCellH = 19, kWeapSmlRows = 21, kWeapSmlCells = 63;
inline constexpr int kWeapPicX = 3, kWeapPicY = 4;
inline constexpr int kWeapNameX = 0x26, kWeapUpperY = 5, kWeapLowerY = 0xe;
inline constexpr int kWeapNumX = 0x8d;  // align 2
// Labels (STRINGTABLE ids 425, 427-434; small font, align 0) and values (panel
// digits, right-aligned in `width` cells).
struct ExpandedStat {
    const char* label;  // string id in the comment
    int labelX, labelY, valueX, width;
};
inline constexpr ExpandedStat kOrgStat{"Org", 6, 0x1b, 0x1e, 2};       // 425, stat7
inline constexpr ExpandedStat kHlthStat{"Hlth", 6, 0x25, 0x1e, 2};     // 427, stat8
inline constexpr ExpandedStat kMorStat{"Mor", 6, 0x2f, 0x1e, 2};       // 428, stat9
inline constexpr ExpandedStat kQualStat{"Qual", 0x2e, 0x1b, 0x49, 2};  // 429, stat10
inline constexpr ExpandedStat kExpStat{"Exp", 0x61, 0x1b, 0x77, 2};    // 430, stat11
inline constexpr ExpandedStat kMenStat{"#Men", 0x2e, 0x25, 0x4f, 4};   // 431, origMen
inline constexpr int kMenNowX = 0x73;                                  //      then men
inline constexpr ExpandedStat kMpStat{"MP", 0x2e, 0x2f, 0x3f, 2};      // 432, movePoints < 20000
inline constexpr ExpandedStat kSpStat{"SP", 0x51, 0x2f, 0x5f, 2};      // 433, supply
inline constexpr ExpandedStat kFpStat{"FP", 0x71, 0x2f, 0x7f, 2};      // 434, fire estimate
// Underlines: the value's digit count in '-' at (+0x1d, value y + 4).
inline constexpr int kUnderlineX = 0x1d, kUnderlineDy = 4;

// Portrait row plate, [side][state - 1]: SCRNPART 69x58 opaque cells at x 0x45*i,
// y 0x5f (004554b0, DAT_004f2cac), base 0 left / 3 right, drawn by FUN_0049afd0
// at the sub-rect origin. State 1 (cells 1/4) sits under the compact portrait,
// which FUN_0049c080 blits at +2,+2; state 2 (cells 2/5) under the leader box.
inline constexpr CellXY kPortraitPlateSrc[2][2] = {{{0x45, 0x5f}, {0x8a, 0x5f}}, {{0x114, 0x5f}, {0x159, 0x5f}}};
inline constexpr int kPortraitPlateW = 0x45, kPortraitPlateH = 0x3a;
// Leader box (FUN_0049ba10), relative to the portrait rect origin. Labels are
// strings 424-427, align 2 at +0x20; values w2 at +0x22.
inline constexpr int kLeaderBoxLabelX = 0x20, kLeaderBoxValueX = 0x22;
inline constexpr int kLeaderBoxRowY[4] = {5, 0x10, 0x1b, 0x26};  // Infl, Org, Loyl, Hlth
inline constexpr const char* kLeaderBoxLabels[4] = {"Infl", "Org", "Loyl", "Hlth"};

// Leader-rating sabres: 18x10 SCRNPART cells, colour 0 keyed (004554b0:91-94
// flag 1), [side] = full / half (DAT_004f2d88/8c left, DAT_004f2d90/94 right).
inline constexpr CellXY kSabreFullSrc[2] = {{0x1f0, 0x5f}, {0x216, 0x5f}};
inline constexpr CellXY kSabreHalfSrc[2] = {{0x1de, 0x5f}, {0x204, 0x5f}};
inline constexpr int kSabreW = 0x12, kSabreH = 10, kSabreStepY = 0xb;

// FUN_004d6520: pads `width - len` blank cells on the left, then one cell per
// character; non-digits take the blank cell. Colour 0 is transparent (the
// oracle shows the icon art between the strokes).
// `stripX` picks the digit strip (kDigitStripX and siblings); `digits` is any atlas carved from the
// whole FONTS.LBM.
inline void drawPanelNumber(IndexedFramebuffer& fb, const FontAtlas& digits, int x, int y, int value, int width,
                            int stripX = kDigitStripX) {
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
inline void drawTextRightAligned(IndexedFramebuffer& fb, const FontAtlas& font, int x, int y, const std::string& s) {
    font.drawTextPreserve(fb, x - 1 - font.textWidth(s), y, s, /*kern=*/false);
}

// FUN_00479fd0 with step -1: (value+1)/2 one-row stamps of a fill cell,
// bottom-up from baseY. Nothing for value <= 0.
inline void stampVerticalBar(IndexedFramebuffer& fb, const IndexedImage& sheet, int srcX, int w, int value, int x,
                             int baseY) {
    if (value <= 0) return;
    const int rows = (value + 1) / 2;
    for (int i = 0; i < rows; ++i) blitImageRect(fb, sheet, srcX, kStripCellSrcY, w, 1, x, baseY - i);
}

// FUN_0049c310's scale: value * 84 / origMen, 84 when origMen == 0.
inline int strengthBarValue(int value, int origMen) {
    return origMen == 0 ? kStrengthBarFull : value * kStrengthBarFull / origMen;
}

}  // namespace cwg2::unit_panel_art
