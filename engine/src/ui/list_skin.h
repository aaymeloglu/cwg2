#pragma once

#include <cstdint>

#include "platform/framebuffer.h"
#include "ui/widget.h"  // Rect

namespace cwg2 {

class FontAtlas;

// Pluggable chrome for ListBox. A ListBox with no skin (the default) keeps the
// built-in Win95 sunken-field look, drawn through the WidgetStyle passed to
// render(); setting a skin replaces the well background, the row font/ink/
// selection bar, the list geometry, and the scrollbar thumb, so a screen whose
// list chrome is baked into its background art (the parchment battle/campaign
// wells, the wood load/save well) can host a ListBox without the gray Win95
// field showing through.
//
// Geometry (all in framebuffer pixels): a skin owns the row pitch and the
// content/gutter split, because the baked frame and gutter differ per art.
//   contentRect(bounds) — where rows draw: inside the frame, left of the gutter.
//                         Unconditional (a baked-art gutter is always present),
//                         unlike the Win95 default which only reserves the
//                         scrollbar strip when the list overflows.
//   gutterRect(bounds)  — the scroll strip; a click here jumps the view.
//   thumbRect(...)      — the thumb's on-screen rect, or a zero-size rect when
//                         the list fits without scrolling.
//   rowHeight()         — row pitch.
//
// Scrollbar: a skinned ListBox does NOT embed the arrow ScrollBar widget. Its
// gutter scrolls by proportional jump (a click maps to a first-visible row) and
// by mouse wheel; there is no thumb drag and there are no arrow buttons (both
// belong to baked art it would draw over). The skin draws only the thumb, via
// drawScrollThumb over thumbRect().
class ListSkin {
public:
    virtual ~ListSkin() = default;

    virtual int rowHeight() const = 0;
    virtual Rect contentRect(Rect bounds) const = 0;
    virtual Rect gutterRect(Rect bounds) const = 0;
    virtual Rect thumbRect(Rect bounds, int itemCount, int topIndex,
                           int visibleRows) const = 0;

    virtual void drawWell(IndexedFramebuffer&, Rect bounds) const = 0;
    virtual const FontAtlas& rowFont() const = 0;
    virtual uint8_t rowInk(bool enabled) const = 0;
    virtual uint8_t selectedInk() const = 0;
    virtual void drawSelectionBar(IndexedFramebuffer&, Rect rowRect) const = 0;
    virtual void drawScrollThumb(IndexedFramebuffer&, Rect thumbRect) const = 0;
};

}  // namespace cwg2
