#pragma once

#include <cstdint>

#include "platform/framebuffer.h"
#include "ui/widget.h"

namespace cwg2 {

// How chrome is drawn. Win95Style (Task 12) is the Stage 4 implementation; a
// themed skin can swap in later (GitHub issue #3) without touching widgets.
//
// Text ownership: a style draws chrome only (panels, borders, glyphless button
// faces, wells, selection bars). Widgets draw their own text via FontAtlas,
// asking the style for the ink through textColor()/selectedTextColor() — the
// style never touches a FontAtlas itself. That split keeps a themed skin from
// having to know each widget's label layout.
class WidgetStyle {
public:
    virtual ~WidgetStyle() = default;
    virtual void drawPanel(IndexedFramebuffer&, Rect) const = 0;          // raised dialog body
    virtual void drawButtonFace(IndexedFramebuffer&, Rect, bool pressed,
                                bool focused, bool enabled) const = 0;
    virtual void drawSunkenField(IndexedFramebuffer&, Rect) const = 0;    // edit/list wells
    // For drawRadio/drawCheckbox the Rect is the GLYPH BOX only — just the
    // ~12x12 indicator square/circle. The owning widget lays out and draws its
    // own label text beside the box; the style never reserves label space.
    virtual void drawRadio(IndexedFramebuffer&, Rect, bool selected) const = 0;
    virtual void drawCheckbox(IndexedFramebuffer&, Rect, bool checked) const = 0;
    virtual void drawScrollTrack(IndexedFramebuffer&, Rect) const = 0;
    virtual void drawScrollThumb(IndexedFramebuffer&, Rect) const = 0;
    virtual void drawSelectionBar(IndexedFramebuffer&, Rect) const = 0;   // list highlight
    virtual uint8_t textColor(bool enabled) const = 0;
    virtual uint8_t selectedTextColor() const = 0;
};

}  // namespace cwg2
