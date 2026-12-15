#include "shell/screens/list_skins.h"

#include <algorithm>

#include "render/blit.h"  // fillRect, hLine, vLine

namespace cwg2 {

Rect WoodListSkin::contentRect(Rect b) const {
    // 004ff2e8: 130,179 on the wood panel.
    return {b.x + kContentLeft, b.y + kContentTop, kRowsWidth, kRowsHeight};
}

Rect WellListSkin::gutterRect(Rect b) const {
    const Rect rows = contentRect(b);
    return {rows.x + 195, rows.y, kThumbW, rows.h};
}

Rect WellListSkin::thumbRect(Rect b, int itemCount, int topIndex, int visibleRows) const {
    if (itemCount <= visibleRows) return {};
    const Rect bar = gutterRect(b);
    // 00448c80: the thumb starts below the up arrow and travels h - 33 pixels.
    return {bar.x, bar.y + bar.w + topIndex * (bar.h - 33) / (itemCount - visibleRows), bar.w, bar.w};
}

void WellListSkin::drawSelectionBar(IndexedFramebuffer& fb, Rect row) const {
    // Fill a hair past the content on both sides + up 1px, matching the bar the
    // hand-rolled rows drew (in.x-2, ry-1, in.w+4, kRowH).
    fillRect(fb, row.x - 2, row.y - 1, row.w + 4, kRowHeight, selBar_);
}

Rect ParchmentListSkin::contentRect(Rect b) const {
    // 004ff808/004ff828 and 004f3df8: x=21 or 412, y=129.
    return {b.x + 11, b.y + kContentTop, kRowsWidth, kRowsHeight};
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
