#pragma once

#include <cstdint>

#include "platform/framebuffer.h"
#include "ui/widget.h"

namespace cwg2 {

class FontAtlas;

// How chrome is drawn. Win95Style (Task 12) is the Stage 4 implementation; a
// themed skin can swap in later (GitHub issue #3) without touching widgets.
class WidgetStyle {
public:
    virtual ~WidgetStyle() = default;
    virtual void drawPanel(IndexedFramebuffer&, Rect) const = 0;          // raised dialog body
    virtual void drawButtonFace(IndexedFramebuffer&, Rect, bool pressed,
                                bool focused, bool enabled) const = 0;
    virtual void drawSunkenField(IndexedFramebuffer&, Rect) const = 0;    // edit/list wells
    virtual void drawRadio(IndexedFramebuffer&, Rect, bool selected) const = 0;
    virtual void drawCheckbox(IndexedFramebuffer&, Rect, bool checked) const = 0;
    virtual void drawScrollTrack(IndexedFramebuffer&, Rect) const = 0;
    virtual void drawScrollThumb(IndexedFramebuffer&, Rect) const = 0;
    virtual void drawSelectionBar(IndexedFramebuffer&, Rect) const = 0;   // list highlight
    virtual uint8_t textColor(bool enabled) const = 0;
    virtual uint8_t selectedTextColor() const = 0;
};

}  // namespace cwg2
