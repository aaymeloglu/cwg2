#include "shell/screens/list_skins.h"

#include <algorithm>

#include "render/blit.h"  // fillRect, hLine, vLine

namespace cwg2 {

Rect WellListSkin::contentRect(Rect b) const {
    // Inside the gold frame, left of the gutter — the old parchment::wellInterior.
    return {b.x + kFrameInset, b.y + kFrameInset,
            b.w - kFrameInset - kGutter, b.h - 2 * kFrameInset};
}

Rect WellListSkin::gutterRect(Rect b) const {
    // The scroll strip: the well's full-height right column (as the old inGutter
    // triggered on x alone for any y in the well). The proportional jump still
    // maps off the CONTENT top/height — the ListBox clamps a click in the frame
    // margins to the ends — so the mapping matches the old gutterTop.
    const Rect in = contentRect(b);
    return {in.x + in.w, b.y, b.x + b.w - (in.x + in.w), b.h};
}

Rect WellListSkin::thumbRect(Rect b, int itemCount, int topIndex,
                             int visibleRows) const {
    if (itemCount <= visibleRows) return {0, 0, 0, 0};  // fits: no thumb
    const int trackY = b.y + kFrameInset;
    const int trackH = b.h - 2 * kFrameInset;
    const int thumbH = std::max(kThumbMinH, trackH * visibleRows / itemCount);
    const int maxTop = itemCount - visibleRows;
    const int thumbY = trackY + (trackH - thumbH) * topIndex / std::max(1, maxTop);
    return {b.x + b.w - kGutter + kThumbInset, thumbY, kThumbW, thumbH};
}

void WellListSkin::drawSelectionBar(IndexedFramebuffer& fb, Rect row) const {
    // Fill a hair past the content on both sides + up 1px, matching the bar the
    // hand-rolled rows drew (in.x-2, ry-1, in.w+4, kRowH).
    fillRect(fb, row.x - 2, row.y - 1, row.w + 4, kRowHeight, selBar_);
}

Rect ParchmentListSkin::contentRect(Rect b) const {
    // The recessed parchment area: below the baked header band + inner-frame top,
    // left of the baked scroll channel. gutterRect()/thumbRect() key off this, so
    // narrowing the right edge here also keeps the row hit region out of the
    // channel while the gutter still owns those clicks.
    return {b.x + kContentLeft, b.y + kContentTop,
            b.w - kContentLeft - kContentRightInset,
            b.h - kContentTop - kContentBot};
}

Rect ParchmentListSkin::thumbRect(Rect b, int itemCount, int topIndex,
                                  int visibleRows) const {
    if (itemCount <= visibleRows) return {0, 0, 0, 0};  // fits: no thumb
    const int trackY = b.y + kTrackTopInset;
    const int trackH = b.h - kTrackTopInset - kTrackBotInset;
    const int thumbH = std::max(kThumbMinH, trackH * visibleRows / itemCount);
    const int maxTop = itemCount - visibleRows;
    const int thumbY = trackY + (trackH - thumbH) * topIndex / std::max(1, maxTop);
    const int thumbX = b.x + b.w - kChannelRightInset - kThumbW;
    return {thumbX, thumbY, kThumbW, thumbH};
}

void ParchmentListSkin::drawScrollThumb(IndexedFramebuffer& fb, Rect t) const {
    fillRect(fb, t.x, t.y, t.w, t.h, thumbFace_);
    hLine(fb, t.x, t.y, t.w, thumbLite_);            // top highlight
    vLine(fb, t.x, t.y, t.h, thumbLite_);            // left highlight
    hLine(fb, t.x, t.y + t.h - 1, t.w, thumbDark_);  // bottom shadow
    vLine(fb, t.x + t.w - 1, t.y, t.h, thumbDark_);  // right shadow
}

void WoodListSkin::drawScrollThumb(IndexedFramebuffer& fb, Rect t) const {
    fillRect(fb, t.x, t.y, t.w, t.h, thumbFill_);
}

}  // namespace cwg2
