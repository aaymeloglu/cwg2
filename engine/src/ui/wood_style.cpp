#include "ui/wood_style.h"

#include <algorithm>

#include "render/blit.h"
#include "render/palette.h"

namespace cwg2 {

void WoodStyle::resolve(const std::array<Color, 256>& pal) {
    frame_ = nearestIndex(pal, {123, 51, 15});
    fill_ = nearestIndex(pal, {87, 15, 0});
    highlight_ = nearestIndex(pal, {255, 231, 103});
    face_ = nearestIndex(pal, {187, 143, 79});
    shadow_ = nearestIndex(pal, {95, 43, 7});
    dark_ = nearestIndex(pal, {11, 7, 0});
    text_ = nearestIndex(pal, {39, 23, 0});
    bodyText_ = nearestIndex(pal, {239, 207, 87});
}

void WoodStyle::pset(IndexedFramebuffer& fb, int x, int y, uint8_t color) const {
    if (x >= 0 && x < IndexedFramebuffer::kWidth && y >= 0 &&
        y < IndexedFramebuffer::kHeight) {
        fb.putPixel(x, y, color);
    }
}

// Raised gold bevel, mirroring Win95Style::drawRaised's geometry exactly (see
// its own citation) but recolored: bright highlight_ top+left, dark_
// bottom+right, and -- when `inset` -- a shadow_ keyline one pixel further
// in, which is what the OK button's own oracle crop shows (drawButtonFace
// passes inset=true, matching the visible inner gold border there).
void WoodStyle::drawRaised(IndexedFramebuffer& fb, Rect r, bool inset) const {
    fillRect(fb, r.x, r.y, r.w, r.h, face_);
    hLine(fb, r.x, r.y, r.w, highlight_);
    vLine(fb, r.x, r.y, r.h, highlight_);
    hLine(fb, r.x, r.y + r.h - 1, r.w, dark_);
    vLine(fb, r.x + r.w - 1, r.y, r.h, dark_);
    if (inset) {
        hLine(fb, r.x + 1, r.y + r.h - 2, r.w - 2, shadow_);
        vLine(fb, r.x + r.w - 2, r.y + 1, r.h - 2, shadow_);
    }
}

// No oracle evidence for a sunken wood well anywhere in this dialog (its
// only widget is the raised OK button) -- kept structurally analogous to
// Win95Style::drawSunken, recolored, for WidgetStyle completeness only.
void WoodStyle::drawSunken(IndexedFramebuffer& fb, Rect r) const {
    fillRect(fb, r.x, r.y, r.w, r.h, highlight_);
    hLine(fb, r.x, r.y, r.w, shadow_);
    vLine(fb, r.x, r.y, r.h, shadow_);
    hLine(fb, r.x, r.y + r.h - 1, r.w, highlight_);
    vLine(fb, r.x + r.w - 1, r.y, r.h, highlight_);
    hLine(fb, r.x + 1, r.y + 1, r.w - 2, dark_);
    vLine(fb, r.x + 1, r.y + 1, r.h - 2, dark_);
    hLine(fb, r.x + 1, r.y + r.h - 2, r.w - 2, face_);
    vLine(fb, r.x + r.w - 2, r.y + 1, r.h - 2, face_);
}

// NOT a bevel like Win95Style::drawPanel -- the oracle crop
// (12-battle-open-turn-modal.png) shows a uniform-toned wood-trim border on
// ALL FOUR sides (no light-top/dark-bottom asymmetry) framing a flat darker
// interior, so this is a simple frame-then-inset-fill instead of
// drawRaised's bevel geometry.
void WoodStyle::drawPanel(IndexedFramebuffer& fb, Rect r) const {
    fillRect(fb, r.x, r.y, r.w, r.h, frame_);
    constexpr int kBorder = 4;  // oracle-measured trim thickness, this task
    if (r.w > 2 * kBorder && r.h > 2 * kBorder) {
        fillRect(fb, r.x + kBorder, r.y + kBorder, r.w - 2 * kBorder, r.h - 2 * kBorder, fill_);
    }
}

void WoodStyle::drawButtonFace(IndexedFramebuffer& fb, Rect r, bool pressed,
                               bool focused, bool enabled) const {
    (void)focused;
    (void)enabled;  // no oracle evidence of a focus-rect or disabled look on this button
    if (pressed) {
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
}

void WoodStyle::drawSunkenField(IndexedFramebuffer& fb, Rect r) const { drawSunken(fb, r); }

void WoodStyle::drawRadio(IndexedFramebuffer& fb, Rect r, bool selected) const {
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

void WoodStyle::drawCheckbox(IndexedFramebuffer& fb, Rect r, bool checked) const {
    drawSunken(fb, r);
    if (checked) {
        int ix = r.x + 3, iy = r.y + 3;
        int n = std::min(r.w, r.h) - 6;
        for (int i = 0; i < n; ++i) {
            pset(fb, ix + i, iy + i, dark_);
            pset(fb, ix + (n - 1 - i), iy + i, dark_);
        }
    }
}

void WoodStyle::drawScrollTrack(IndexedFramebuffer& fb, Rect r) const {
    for (int yy = 0; yy < r.h; ++yy)
        for (int xx = 0; xx < r.w; ++xx)
            pset(fb, r.x + xx, r.y + yy, ((xx + yy) & 1) ? highlight_ : face_);
}

void WoodStyle::drawScrollThumb(IndexedFramebuffer& fb, Rect r) const { drawRaised(fb, r, /*inset=*/true); }

void WoodStyle::drawSelectionBar(IndexedFramebuffer& fb, Rect r) const {
    fillRect(fb, r.x, r.y, r.w, r.h, frame_);
}

uint8_t WoodStyle::textColor(bool enabled) const { return enabled ? text_ : shadow_; }

uint8_t WoodStyle::selectedTextColor() const { return highlight_; }

}  // namespace cwg2
