#include "shell/screens/select_common.h"

#include <algorithm>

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

ThumbColors resolveThumbColors(const std::array<Color, 256>& pal) {
    return {nearestIndex(pal, Color{196, 158, 86}),   // gold face
            nearestIndex(pal, Color{228, 206, 150}),  // gold highlight
            nearestIndex(pal, Color{120, 92, 40})};   // gold shadow
}

}  // namespace cwg2::parchment
