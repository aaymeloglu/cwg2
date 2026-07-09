#include "ui/win95_style.h"

#include <algorithm>

#include "render/blit.h"
#include "render/palette.h"

namespace cwg2 {

void Win95Style::resolve(const std::array<Color, 256>& pal) {
    face_ = nearestIndex(pal, {192, 192, 192});
    highlight_ = nearestIndex(pal, {255, 255, 255});
    shadow_ = nearestIndex(pal, {128, 128, 128});
    dark_ = nearestIndex(pal, {0, 0, 0});
    selection_ = nearestIndex(pal, {0, 0, 128});
    selectedText_ = nearestIndex(pal, {255, 255, 255});
    text_ = nearestIndex(pal, {0, 0, 0});
    disabledText_ = nearestIndex(pal, {128, 128, 128});
}

void Win95Style::pset(IndexedFramebuffer& fb, int x, int y, uint8_t color) const {
    if (x >= 0 && x < IndexedFramebuffer::kWidth && y >= 0 &&
        y < IndexedFramebuffer::kHeight) {
        fb.putPixel(x, y, color);
    }
}

// Raised 3D edge (classic EDGE_RAISED): silver face, white top+left OUTER,
// black bottom+right OUTER, and — when `inset` — a gray shadow line one pixel
// inside the bottom+right. That inner shadow is what separates a button
// (inset=true) from a flat panel (inset=false).
void Win95Style::drawRaised(IndexedFramebuffer& fb, Rect r, bool inset) const {
    fillRect(fb, r.x, r.y, r.w, r.h, face_);
    hLine(fb, r.x, r.y, r.w, highlight_);                 // top light
    vLine(fb, r.x, r.y, r.h, highlight_);                 // left light
    hLine(fb, r.x, r.y + r.h - 1, r.w, dark_);            // bottom dark
    vLine(fb, r.x + r.w - 1, r.y, r.h, dark_);            // right dark
    if (inset) {
        hLine(fb, r.x + 1, r.y + r.h - 2, r.w - 2, shadow_);
        vLine(fb, r.x + r.w - 2, r.y + 1, r.h - 2, shadow_);
    }
}

// Sunken well (EDGE_SUNKEN): white interior, gray shadow top+left OUTER, white
// bottom+right OUTER, black top+left INNER, silver bottom+right INNER.
void Win95Style::drawSunken(IndexedFramebuffer& fb, Rect r) const {
    fillRect(fb, r.x, r.y, r.w, r.h, highlight_);         // white well interior
    hLine(fb, r.x, r.y, r.w, shadow_);                    // top gray
    vLine(fb, r.x, r.y, r.h, shadow_);                    // left gray
    hLine(fb, r.x, r.y + r.h - 1, r.w, highlight_);       // bottom white
    vLine(fb, r.x + r.w - 1, r.y, r.h, highlight_);       // right white
    hLine(fb, r.x + 1, r.y + 1, r.w - 2, dark_);          // top-inner black
    vLine(fb, r.x + 1, r.y + 1, r.h - 2, dark_);          // left-inner black
    hLine(fb, r.x + 1, r.y + r.h - 2, r.w - 2, face_);    // bottom-inner silver
    vLine(fb, r.x + r.w - 2, r.y + 1, r.h - 2, face_);    // right-inner silver
}

// Dotted 1px focus rectangle (every other pixel), classic dashed selection.
void Win95Style::drawFocusRect(IndexedFramebuffer& fb, Rect r) const {
    for (int i = 0; i < r.w; i += 2) {
        pset(fb, r.x + i, r.y, dark_);
        pset(fb, r.x + i, r.y + r.h - 1, dark_);
    }
    for (int i = 0; i < r.h; i += 2) {
        pset(fb, r.x, r.y + i, dark_);
        pset(fb, r.x + r.w - 1, r.y + i, dark_);
    }
}

void Win95Style::drawPanel(IndexedFramebuffer& fb, Rect r) const {
    drawRaised(fb, r, /*inset=*/false);
}

void Win95Style::drawButtonFace(IndexedFramebuffer& fb, Rect r, bool pressed,
                                bool focused, bool enabled) const {
    if (pressed) {
        // Inverted bevel: black top+left OUTER, white bottom+right OUTER, gray
        // shadow top+left INNER. The widget nudges its label +1,+1 to match.
        fillRect(fb, r.x, r.y, r.w, r.h, face_);
        hLine(fb, r.x, r.y, r.w, dark_);
        vLine(fb, r.x, r.y, r.h, dark_);
        hLine(fb, r.x, r.y + r.h - 1, r.w, highlight_);
        vLine(fb, r.x + r.w - 1, r.y, r.h, highlight_);
        hLine(fb, r.x + 1, r.y + 1, r.w - 2, shadow_);
        vLine(fb, r.x + 1, r.y + 1, r.h - 2, shadow_);
    } else {
        drawRaised(fb, r, /*inset=*/true);
    }
    if (focused && enabled) {
        drawFocusRect(fb, {r.x + 3, r.y + 3, r.w - 6, r.h - 6});
    }
}

void Win95Style::drawSunkenField(IndexedFramebuffer& fb, Rect r) const {
    drawSunken(fb, r);
}

// drawRadio/drawCheckbox Rect semantics (settled here, deferred from Task 11):
// the Rect is the GLYPH BOX only — the small square/circle indicator, ~12x12.
// The owning widget lays out and draws its own label text beside this box; the
// style never sees or reserves label space. Documented on the interface in
// style.h.
void Win95Style::drawCheckbox(IndexedFramebuffer& fb, Rect r, bool checked) const {
    drawSunken(fb, r);  // white sunken square
    if (checked) {
        // A dark X across the interior — cheap, palette-independent, clearly
        // distinct from the unchecked (all-white) interior at every diagonal px.
        int ix = r.x + 3, iy = r.y + 3;
        int n = std::min(r.w, r.h) - 6;
        for (int i = 0; i < n; ++i) {
            pset(fb, ix + i, iy + i, dark_);
            pset(fb, ix + (n - 1 - i), iy + i, dark_);
        }
    }
}

void Win95Style::drawRadio(IndexedFramebuffer& fb, Rect r, bool selected) const {
    // Square approximation of the round Win95 radio (a true circle is a Task 22
    // fidelity nicety, not needed for behavior): sunken frame, dark center dot
    // when selected.
    fillRect(fb, r.x, r.y, r.w, r.h, highlight_);
    hLine(fb, r.x, r.y, r.w, shadow_);
    vLine(fb, r.x, r.y, r.h, shadow_);
    hLine(fb, r.x, r.y + r.h - 1, r.w, highlight_);
    vLine(fb, r.x + r.w - 1, r.y, r.h, highlight_);
    if (selected) {
        int cx = r.x + r.w / 2, cy = r.y + r.h / 2;
        fillRect(fb, cx - 1, cy - 1, 3, 3, dark_);
    }
}

// Track: the classic 50% dither of silver and white the scrollbar gutter uses.
void Win95Style::drawScrollTrack(IndexedFramebuffer& fb, Rect r) const {
    for (int yy = 0; yy < r.h; ++yy) {
        for (int xx = 0; xx < r.w; ++xx) {
            pset(fb, r.x + xx, r.y + yy,
                 ((xx + yy) & 1) ? highlight_ : face_);
        }
    }
}

void Win95Style::drawScrollThumb(IndexedFramebuffer& fb, Rect r) const {
    drawRaised(fb, r, /*inset=*/true);
}

void Win95Style::drawSelectionBar(IndexedFramebuffer& fb, Rect r) const {
    fillRect(fb, r.x, r.y, r.w, r.h, selection_);
}

uint8_t Win95Style::textColor(bool enabled) const {
    return enabled ? text_ : disabledText_;
}

uint8_t Win95Style::selectedTextColor() const { return selectedText_; }

// Engraved rectangle: a shadow outline with a highlight outline one pixel
// down-and-right (the classic EDGE_ETCHED look). The top border is drawn in two
// segments so `labelGap` pixels stay open for the caller's caption; a gap that
// covers the whole width just omits the top line.
void Win95Style::drawGroupBox(IndexedFramebuffer& fb, Rect r, int labelGap) const {
    const int gapStart = r.x + kGroupLabelInset;
    const int gapEnd = gapStart + std::max(labelGap, 0);
    // Top border, broken around the caption. Both the shadow line (at r.y) and
    // the highlight line one pixel below skip the gap.
    for (int line = 0; line < 2; ++line) {
        int y = r.y + line;
        uint8_t c = line == 0 ? shadow_ : highlight_;
        int leftEnd = std::min(gapStart, r.x + r.w);
        hLine(fb, r.x, y, leftEnd - r.x, c);
        if (gapEnd < r.x + r.w) hLine(fb, gapEnd, y, r.x + r.w - gapEnd, c);
    }
    // Left, right, bottom: full etched double-line.
    vLine(fb, r.x, r.y, r.h, shadow_);
    vLine(fb, r.x + 1, r.y, r.h, highlight_);
    vLine(fb, r.x + r.w - 1, r.y, r.h, shadow_);
    vLine(fb, r.x + r.w, r.y, r.h, highlight_);
    hLine(fb, r.x, r.y + r.h - 1, r.w, shadow_);
    hLine(fb, r.x, r.y + r.h, r.w + 1, highlight_);
}

}  // namespace cwg2
