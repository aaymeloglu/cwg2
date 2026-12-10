#include "shell/screens/select_common.h"

#include <algorithm>
#include <sstream>
#include <vector>

#include "render/blit.h"
#include "render/palette.h"   // nearestIndex
#include "ui/font_atlas.h"

namespace cwg2::parchment {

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

void drawParagraph(IndexedFramebuffer& fb, const FontAtlas& font,
                   const Rect& panel, const std::string& text, uint8_t ink,
                   int hInset) {
    const int maxW = panel.w - 2 * hInset;
    // Greedy word wrap. Splitting on any whitespace also folds the source's own
    // line breaks and the runs of spaces a verbatim description= concatenation carries into a clean reflow.
    std::vector<std::string> lines;
    std::istringstream iss(text);
    std::string word, cur;
    while (iss >> word) {
        std::string cand = cur.empty() ? word : cur + " " + word;
        if (cur.empty() || font.textWidth(cand) <= maxW) {
            cur = std::move(cand);
        } else {
            lines.push_back(cur);
            cur = word;
        }
    }
    if (!cur.empty()) lines.push_back(cur);
    if (lines.empty()) return;

    // Drop lines past what the panel can hold; mark the truncation with an
    // ellipsis on the last visible line (re-fit so it still fits the width).
    const int fontH = font.height();
    const int maxLines = std::max(1, panel.h / std::max(1, fontH));
    if (static_cast<int>(lines.size()) > maxLines) {
        lines.resize(maxLines);
        lines.back() = fitWidth(font, lines.back() + " ...", maxW);
    }

    const InstructionLayout lay =
        instructionLayout(panel.h, fontH, static_cast<int>(lines.size()));
    int y = panel.y + lay.topInset;
    for (const std::string& line : lines) {
        font.drawText(fb, panel.x + hInset, y, line, ink);
        y += lay.pitch;
    }
}

void drawFlags(IndexedFramebuffer& fb, const IndexedImage& startj, ArmySide chosen) {
    // STARTJ cuts (0x4f3b98): Confederate faded (28,23), full (201,23); Union faded (291,20),
    // full (473,20). The middle cuts (114,23) and (381,19) are not drawn by the port.
    constexpr Rect kConfFaded{28, 23, 82, 64};
    constexpr Rect kConfFull{201, 23, 82, 64};
    constexpr Rect kUnionFaded{291, 20, 84, 72};
    constexpr Rect kUnionFull{473, 20, 84, 72};
    const Rect conf = chosen == ArmySide::Confederate ? kConfFull : kConfFaded;
    const Rect us = chosen == ArmySide::Union ? kUnionFull : kUnionFaded;
    blitImageRect(fb, startj, conf.x, conf.y, conf.w, conf.h, kFlagSlotConfederate.x,
                  kFlagSlotConfederate.y, true);
    blitImageRect(fb, startj, us.x, us.y, us.w, us.h, kFlagSlotUnion.x, kFlagSlotUnion.y, true);
}

ThumbColors resolveThumbColors(const std::array<Color, 256>& pal) {
    return {nearestIndex(pal, Color{196, 158, 86}),   // gold face
            nearestIndex(pal, Color{228, 206, 150}),  // gold highlight
            nearestIndex(pal, Color{120, 92, 40})};   // gold shadow
}

}  // namespace cwg2::parchment
