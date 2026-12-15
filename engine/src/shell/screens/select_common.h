#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>

#include "assets/indexed_image.h"
#include "platform/framebuffer.h"
#include "render/palette.h"  // Color
#include "shell/ui_widget_list.h"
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

// Shared STARTJ controls. The mid-campaign choice has a fixed side and only Start.
class SelectControls {
public:
    explicit SelectControls(ArmySide fixedSide = ArmySide::None);
    static Rect buttonRect(int id);
    ArmySide side() const { return side_; }
    void addList(ListBox& list, const ListSkin& skin, int command) { widgets_.addList(list, skin, command); }
    int update(double dt) { return widgets_.update(dt); }
    void drawPressedArrow(IndexedFramebuffer&, const IndexedImage&, const ListBox&, const ListSkin&) const;
    // Returns a plate id, list command, kSidePicked for a flag, or UiWidgetList::kNone.
    static constexpr int kSidePicked = 5;
    int handleEvent(const UiEvent&, const IndexedImage& atlas);
    void render(IndexedFramebuffer&, const IndexedImage& atlas) const;
    void drawLabels(IndexedFramebuffer&, const FontAtlas&, uint8_t ink) const;

private:
    UiWidgetList widgets_;
    ArmySide side_;
    bool fixed_;
    std::array<int, 2> frames_{};
    int beforePress_ = 0;
};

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
inline constexpr Rect kInstrPanel{104, 267, 432, 79};
void drawInstructions(IndexedFramebuffer&, const FontAtlas&, std::span<const char* const> lines, uint8_t ink);

// The selected battle or campaign description, top left in the gold panel.
void drawDescription(IndexedFramebuffer& fb, const FontAtlas& font, const std::string& text);

// 004ff7c8 and 004ff7e8, also used to paint the choice screen.
inline constexpr Rect kFlagSlotConfederate{70, 22, 82, 64};
inline constexpr Rect kFlagSlotUnion{473, 20, 84, 72};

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
