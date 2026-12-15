#include "shell/screens/select_common.h"

#include <algorithm>

#include "render/blit.h"
#include "render/palette.h"   // nearestIndex
#include "ui/font_atlas.h"
#include "ui/listbox.h"

namespace cwg2 {
namespace {

// 004ff728, 004ff4e0. The raised cut doubles as the on-screen rect.
struct Plate {
    Rect rect;
    int pressedY;
    const char* label;
};
constexpr Plate kPlates[] = {{{10, 371, 86, 27}, 306, "OPTIONS"},
                             {{10, 403, 86, 27}, 338, "BACK"},
                             {{544, 403, 86, 27}, 338, "START"}};

// Each kind-1 widget points at four consecutive cuts in STARTJ.
struct Flag {
    Rect slot;
    std::array<Rect, 3> frames;
    int maskX, maskY;
    ArmySide side;
};
constexpr Flag kFlags[] = {
    {parchment::kFlagSlotConfederate, {{{28, 23, 82, 64}, {114, 23, 82, 64}, {201, 23, 82, 64}}},
     269, 100, ArmySide::Confederate},
    {parchment::kFlagSlotUnion, {{{291, 20, 84, 72}, {381, 19, 84, 72}, {473, 20, 84, 72}}},
     270, 168, ArmySide::Union}
};

int flagAt(const IndexedImage& atlas, int x, int y) {
    for (int i = 0; i < 2; ++i) {
        const auto& f = kFlags[i];
        if (!widgetHit(f.slot, x, y)) continue;
        // 004485e0 tests the fourth cut, including the right and bottom edges.
        const int mx = f.maskX + x - f.slot.x, my = f.maskY + y - f.slot.y;
        if (mx < atlas.width && my < atlas.height && atlas.pixels[size_t(my * atlas.width + mx)] != 0) return i;
    }
    return UiWidgetList::kNone;
}

}  // namespace

Rect SelectControls::buttonRect(int id) {
    return id >= kBtnOptions && id <= kBtnStart ? kPlates[id - 1].rect : Rect{};
}

SelectControls::SelectControls(ArmySide fixedSide) : side_(fixedSide), fixed_(fixedSide != ArmySide::None) {
    for (int id = fixed_ ? kBtnStart : kBtnOptions; id <= kBtnStart; ++id)
        widgets_.add(UiWidgetList::Kind::kButton, buttonRect(id), id, 0);
    if (fixed_) frames_[side_ == ArmySide::Union ? 1 : 0] = 2;
}

int SelectControls::handleEvent(const UiEvent& e, const IndexedImage& atlas) {
    const int plate = widgets_.handleEvent(e);
    if (fixed_ || e.rightButton || plate != UiWidgetList::kNone) return plate;
    const int held = widgets_.capturedMask();
    const int hit = flagAt(atlas, e.x, e.y);
    const int picked = widgets_.handleMaskedEvent(e, hit);
    // 00448660 saves the current cut on press. A drag off restores that cut,
    // while a release off resets to faded without changing the selected side.
    if (e.type == UiEvent::MouseDown && hit >= 0) {
        beforePress_ = frames_[hit];
        frames_[hit] = 2;
    } else if (e.type == UiEvent::MouseMove) {
        if (held >= 0) {
            frames_[held] = hit == held ? 2 : beforePress_;
        } else if (!widgets_.captured()) {
            for (int i = 0; i < 2; ++i)
                if (frames_[i] != 2) frames_[i] = hit == i ? 1 : 0;
        }
    } else if (e.type == UiEvent::MouseUp && held >= 0) {
        if (picked < 0) {
            frames_[held] = 0;
        } else {
            frames_[picked] = 2;
            frames_[1 - picked] = 0;
            side_ = kFlags[picked].side;
            return kSidePicked;
        }
    }
    return UiWidgetList::kNone;
}

void SelectControls::drawPressedArrow(IndexedFramebuffer& fb, const IndexedImage& atlas,
                                      const ListBox& list, const ListSkin& skin) const {
    const int arrow = widgets_.pressedArrow(list);
    if (!arrow) return;
    const Rect bar = skin.gutterRect(list.bounds);
    // 004ff620, cuts 1 and 4. The idle arrows are baked into STARTJ.
    blitImageRect(fb, atlas, arrow < 0 ? 306 : 331, 254, 10, 11, bar.x,
                  arrow < 0 ? bar.y : bar.y + bar.h - 11, true);
}

void SelectControls::render(IndexedFramebuffer& fb, const IndexedImage& atlas) const {
    for (int i = 0; i < 2; ++i) {
        const Flag& flag = kFlags[i];
        const Rect& cut = flag.frames[frames_[i]];
        blitImageRect(fb, atlas, cut.x, cut.y, cut.w, cut.h, flag.slot.x, flag.slot.y, true);
    }
    for (int id = fixed_ ? kBtnStart : kBtnOptions; id <= kBtnStart; ++id) {
        const auto& p = kPlates[id - 1];
        const Rect& r = p.rect;
        const int y = widgets_.pressed(fixed_ ? 0 : id - 1) ? p.pressedY : r.y;
        blitImageRect(fb, atlas, r.x, y, r.w, r.h, r.x, r.y, true);
    }
}

void SelectControls::drawLabels(IndexedFramebuffer& fb, const FontAtlas& font, uint8_t ink) const {
    for (int id = fixed_ ? kBtnStart : kBtnOptions; id <= kBtnStart; ++id) {
        const auto& p = kPlates[id - 1];
        const int shift = widgets_.pressed(fixed_ ? 0 : id - 1) ? 2 : 0;  // 00448210
        parchment::drawCentered(fb, font, p.rect.x + p.rect.w / 2 + shift, p.rect.y + 10 + shift, p.label, ink);
    }
}

namespace parchment {

std::string fitWidth(const FontAtlas& font, const std::string& s, int maxW) {
    if (font.textWidth(s) <= maxW) return s;
    std::string out;
    int w = 0;
    for (char c : s) {
        int gw = font.glyphWidth(static_cast<unsigned char>(c));
        if (w + gw > maxW) break;
        out.push_back(c);
        w += gw;
    }
    return out;
}

void drawCentered(IndexedFramebuffer& fb, const FontAtlas& font, int cx, int y,
                  const std::string& s, uint8_t color) {
    font.drawText(fb, cx - font.textWidth(s) / 2, y, s, color);
}

InstructionLayout instructionLayout(int panelH, int fontHeight, int lineCount) {
    if (lineCount <= 1)
        return {std::max(0, (panelH - fontHeight) / 2), fontHeight};
    int pitch = fontHeight + 2;  // comfortable spacing when it fits
    int block = (lineCount - 1) * pitch + fontHeight;
    if (block > panelH) {
        // Tighten just enough to fit: floor division keeps the block <= panelH.
        // Guard the degenerate panelH < fontHeight (unreachable with real inputs,
        // 79 vs 8): the division would go <= 0 and lines would overlap or invert,
        // so hold pitch at fontHeight and let the block simply overflow a panel
        // too short to hold even one line.
        pitch = std::max(fontHeight, (panelH - fontHeight) / (lineCount - 1));
        block = (lineCount - 1) * pitch + fontHeight;
    }
    return {std::max(0, (panelH - block) / 2), pitch};
}

void drawDescription(IndexedFramebuffer& fb, const FontAtlas& font, const std::string& text) {
    // 004d7d20 and 0045a460 inset the same rect by four, then call 004d5cb0.
    constexpr Rect box{111, 274, 415, 63};
    int y = box.y;
    for (const auto& line : wrapCentered(font, text, box.w)) {
        if (y + font.height() > box.y + box.h) break;
        font.drawTextPreserve(fb, box.x, y, line.text, false);
        y += font.lineAdvance();
    }
}

void drawInstructions(IndexedFramebuffer& fb, const FontAtlas& font, std::span<const char* const> lines, uint8_t ink) {
    const auto lay = instructionLayout(kInstrPanel.h, font.height(), static_cast<int>(lines.size()));
    int y = kInstrPanel.y + lay.topInset;
    for (const char* line : lines) {
        font.drawText(fb, kInstrPanel.x + 12, y, line, ink);
        y += lay.pitch;
    }
}

ThumbColors resolveThumbColors(const std::array<Color, 256>& pal) {
    return {nearestIndex(pal, Color{196, 158, 86}),   // gold face
            nearestIndex(pal, Color{228, 206, 150}),  // gold highlight
            nearestIndex(pal, Color{120, 92, 40})};   // gold shadow
}

}  // namespace parchment
}  // namespace cwg2
