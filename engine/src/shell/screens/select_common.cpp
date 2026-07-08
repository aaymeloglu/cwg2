#include "shell/screens/select_common.h"

#include <algorithm>

#include "render/blit.h"      // fillRect, hLine, vLine
#include "render/palette.h"   // nearestIndex
#include "ui/font_atlas.h"

namespace cwg2::parchment {

Rect wellInterior(const Rect& well) {
    return Rect{well.x + kFrameInset, well.y + kFrameInset,
               well.w - kFrameInset - kGutter, well.h - 2 * kFrameInset};
}

int visibleRows(const Rect& well) {
    return wellInterior(well).h / kRowH;
}

int scrollToShow(const Rect& well, int top, int row) {
    if (row < top) return row;
    const int vis = visibleRows(well);
    if (row >= top + vis) return row - vis + 1;
    return top;
}

int rowAt(const Rect& well, int top, int x, int y) {
    const Rect in = wellInterior(well);
    // Reject the left gold frame and the gutter (x outside the interior span),
    // the top frame (y above the interior), and the dead zone below the last
    // visible row. Without the visibleRows() guard a click in that dead zone
    // would map to an off-screen/scrolled row the user can't see.
    if (x < in.x || x >= in.x + in.w) return -1;
    if (y < in.y) return -1;
    const int vis = (y - in.y) / kRowH;
    if (vis >= visibleRows(well)) return -1;
    return top + vis;
}

bool inGutter(const Rect& well, int x) {
    const Rect in = wellInterior(well);
    return x >= in.x + in.w;
}

int gutterTop(const Rect& well, int listSize, int y) {
    const Rect in = wellInterior(well);
    const double frac = static_cast<double>(y - in.y) / std::max(1, in.h);
    const int maxTop = listSize - visibleRows(well);
    return std::clamp(static_cast<int>(frac * maxTop), 0, maxTop);
}

// Thumb metrics inside the baked gutter: a fixed-width bar, inset from the
// gutter's left edge, never shorter than a grabbable minimum.
constexpr int kThumbW = 8;         // thumb width
constexpr int kThumbInset = 4;     // x offset into the gutter (past its border)
constexpr int kThumbMinH = 8;      // shortest drawable/grabbable thumb

std::optional<Rect> thumb(const Rect& well, int listSize, int top) {
    const int rows = visibleRows(well);
    if (listSize <= rows) return std::nullopt;
    const int trackY = well.y + kFrameInset;
    const int trackH = well.h - 2 * kFrameInset;
    const int thumbH = std::max(kThumbMinH, trackH * rows / listSize);
    const int maxTop = listSize - rows;
    const int thumbY = trackY + (trackH - thumbH) * top / std::max(1, maxTop);
    return Rect{well.x + well.w - kGutter + kThumbInset, thumbY, kThumbW, thumbH};
}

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

void drawThumb(IndexedFramebuffer& fb, const Rect& t, const ThumbColors& c) {
    fillRect(fb, t.x, t.y, t.w, t.h, c.face);
    hLine(fb, t.x, t.y, t.w, c.lite);            // top highlight
    vLine(fb, t.x, t.y, t.h, c.lite);            // left highlight
    hLine(fb, t.x, t.y + t.h - 1, t.w, c.dark);  // bottom shadow
    vLine(fb, t.x + t.w - 1, t.y, t.h, c.dark);  // right shadow
}

}  // namespace cwg2::parchment
