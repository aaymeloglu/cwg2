#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "assets/indexed_image.h"
#include "platform/framebuffer.h"
#include "render/palette.h"  // Color
#include "ui/widget.h"  // Rect

namespace cwg2 {

class FontAtlas;

// The army the player commands, chosen by clicking one of the two flag pickers.
// Shared by both parchment select screens (battle + campaign): None until the
// first flag click, which is what keeps START gated until a side is chosen.
enum class ArmySide { None, Confederate, Union };

// Control ids for the three embossed plates along the bottom of both select
// screens. Also the buttonRect() key and what the tests use to synthesize
// clicks. Kept 1-based so 0/out-of-range reads back as an empty rect.
enum PlateButtonId {
    kBtnOptions = 1,
    kBtnBack,
    kBtnStart,
};

// Text + palette helpers shared by the parchment select screens and the wood
// load/save screen. The gold-well LIST geometry that used to live here (frame
// inset, gutter, row pitch, hit-testing, scroll math, thumb rect) moved into the
// skinned ListBox and its WellListSkin (Task 22): those screens now host a
// ListBox instead of hand-rolling a list model, so only the non-list helpers —
// the fit-to-width text clip, centred draw, instruction-panel layout, and the
// gold thumb colours — remain shared here.
namespace parchment {

// Longest prefix of `s` whose drawn width fits `maxW`, so a long string can't
// spill past its panel (used by the load/save name field).
std::string fitWidth(const FontAtlas& font, const std::string& s, int maxW);

// Draw `s` centred horizontally about cx at row y.
void drawCentered(IndexedFramebuffer& fb, const FontAtlas& font, int cx, int y,
                  const std::string& s, uint8_t color);

// Layout for the static instruction paragraph inside the gold panel: a top inset
// and a per-line pitch chosen so `lineCount` lines of `fontHeight`px each fit
// inside a `panelH`px-tall panel. The block is vertically centred; a comfortable
// pitch is used when it fits and tightened only if it would overflow. Guarantees
//   topInset + (lineCount-1)*pitch + fontHeight <= panelH
// so the last line never spills past the panel onto the parchment (Task 22).
struct InstructionLayout {
    int topInset;
    int pitch;
};
InstructionLayout instructionLayout(int panelH, int fontHeight, int lineCount);

// Word-wrap `text` to the panel width (minus hInset px of horizontal padding on
// each side) and draw it in `panel`, vertically centred via instructionLayout.
// Lines past what the panel height can hold are dropped and the last shown line
// gets a trailing ellipsis. Used to show a selected battle/campaign's
// description in the gold instruction panel in place of the static welcome text
// (Task 22 FIX: description-update).
void drawParagraph(IndexedFramebuffer& fb, const FontAtlas& font,
                   const Rect& panel, const std::string& text, uint8_t ink,
                   int hInset = 12);

// The two flag pickers, shared by battle select (0x3e1), campaign select (0x3e3) and the
// battle-choice screen (bytes; pins-screens §2.1). The screen slots are 0043d060's hover rects,
// Confederate (0x46,0x16) and Union (0x1d9,0x14), which the Pc_choice paint uses too. Captures 04,
// 05 and 10 put the Confederate flag's left edge at x=70, scaled on the well frames at x=10 and 401.
// STARTJ holds three cuts per flag (faded, half, full, table 0x4f3b98); a chosen side is drawn
// full and an unchosen one faded, so nothing chosen shows both faded (capture 05).
inline constexpr Rect kFlagSlotConfederate{70, 22, 82, 64};
inline constexpr Rect kFlagSlotUnion{473, 20, 84, 72};

// Blit both flags from the STARTJ atlas into their slots, `chosen` full and the other faded.
void drawFlags(IndexedFramebuffer& fb, const IndexedImage& startj, ArmySide chosen);

// The three gold tones for a raised scrollbar thumb, resolved against the live
// palette (same targets as load_save's gold chrome). The parchment ListBox skin
// draws the raised thumb from these (ParchmentListSkin::drawScrollThumb).
struct ThumbColors {
    uint8_t face;
    uint8_t lite;
    uint8_t dark;
};
ThumbColors resolveThumbColors(const std::array<Color, 256>& pal);

}  // namespace parchment
}  // namespace cwg2
