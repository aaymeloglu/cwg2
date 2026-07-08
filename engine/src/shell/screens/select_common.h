#pragma once

#include <optional>
#include <string>

#include "platform/framebuffer.h"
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

// Geometry + drawing helpers for the gold "well" list boxes shared by the
// parchment select screens. The well ART (BACKDRP5 + STARTJ) is identical on
// both screens, so the frame inset, scrollbar gutter, and row pitch are shared;
// only the per-screen well RECTS differ (battle select has two wells, campaign
// select one) and those stay in each screen. Lifted verbatim from the battle
// select screen when the campaign screen landed (Task 19).
namespace parchment {

inline constexpr int kFrameInset = 12;  // gold border thickness before interior
inline constexpr int kGutter = 20;      // baked scrollbar track on the right
inline constexpr int kRowH = 13;        // list row height (small font h9 + padding)

// The drawable interior of a well: inside the gold frame, left of the gutter.
Rect wellInterior(const Rect& well);

// Rows that fit in a well's interior (its height minus the gold frame).
int visibleRows(const Rect& well);

// Clamp the first-visible row `top` so `row` shows in `well`; returns the new
// top. (Scroll-into-view for a keyboard move or a programmatic selection.)
int scrollToShow(const Rect& well, int top, int row);

// The list row a click at (x,y) lands on: `top` plus how far below the interior
// top it falls. Returns -1 for the gold frame, the scrollbar gutter, or the
// dead zone below the last visible row. Does NOT clamp to the list length — the
// caller rejects rows past the end (only it knows the list size).
int rowAt(const Rect& well, int top, int x, int y);

// Whether x falls in the well's baked scrollbar gutter (right of the interior).
bool inGutter(const Rect& well, int x);

// First-visible row for a proportional gutter click at y, clamped to
// [0, listSize - visibleRows]. The caller guards listSize > visibleRows.
int gutterTop(const Rect& well, int listSize, int y);

// The scrollbar thumb rect inside the baked gutter, or nullopt when the list
// fits without scrolling. The caller fills it with its own thumb colour.
std::optional<Rect> thumb(const Rect& well, int listSize, int top);

// Longest prefix of `s` whose drawn width fits `maxW`, so a long row can't spill
// past the well frame into the gutter.
std::string fitWidth(const FontAtlas& font, const std::string& s, int maxW);

// Draw `s` centred horizontally about cx at row y.
void drawCentered(IndexedFramebuffer& fb, const FontAtlas& font, int cx, int y,
                  const std::string& s, uint8_t color);

}  // namespace parchment
}  // namespace cwg2
