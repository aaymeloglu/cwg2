#pragma once

#include <array>
#include <cstdint>

#include "platform/framebuffer.h"
#include "ui/style.h"

namespace cwg2 {

// Win95 chrome drawn with palette indices resolved at screen enter — game
// palettes carry their own grays, so resolve() picks the nearest entries
// (nearestIndex) for the eight system colors the classic 3D look needs:
//   face       192,192,192  (COLOR_BTNFACE — panel/button interior)
//   highlight  255,255,255  (COLOR_BTNHIGHLIGHT — top-left light edge, white well)
//   shadow     128,128,128  (COLOR_BTNSHADOW — inner dark edge, disabled ink)
//   darkShadow   0,  0,  0  (COLOR_3DDKSHADOW — outer dark edge)
//   selection    0,  0,128  (COLOR_HIGHLIGHT — list/selection bar)
//   selText    255,255,255  (COLOR_HIGHLIGHTTEXT)
//   text         0,  0,  0  (COLOR_BTNTEXT)
//   disText    128,128,128  (COLOR_GRAYTEXT)
// resolve() must be called once before any draw; the framebuffer holds indices,
// not RGB, so the whole style is index-based after resolution. Until resolve()
// runs, every color field is 0, so an unresolved style draws all chrome in
// index 0 — a black-on-black blank screen. Screens must resolve() at enter,
// after the palette is installed.
class Win95Style : public WidgetStyle {
public:
    virtual void resolve(const std::array<Color, 256>& palette);

    void drawPanel(IndexedFramebuffer&, Rect) const override;
    void drawButtonFace(IndexedFramebuffer&, Rect, bool pressed, bool focused,
                        bool enabled) const override;
    void drawSunkenField(IndexedFramebuffer&, Rect) const override;
    void drawRadio(IndexedFramebuffer&, Rect, bool selected) const override;
    void drawCheckbox(IndexedFramebuffer&, Rect, bool checked) const override;
    void drawScrollTrack(IndexedFramebuffer&, Rect) const override;
    void drawScrollThumb(IndexedFramebuffer&, Rect) const override;
    void drawSelectionBar(IndexedFramebuffer&, Rect) const override;
    uint8_t textColor(bool enabled) const override;
    uint8_t selectedTextColor() const override;

    // Etched group-box frame (BS_GROUPBOX / DrawEdge EDGE_ETCHED): the engraved
    // double line the Options dialog groups its radios in. `labelGap` pixels of
    // the top border, starting `kGroupLabelInset` in from the left, are left
    // open so the caller can draw the group's caption straddling the line (the
    // style never draws text — style.h). Concrete, not on the WidgetStyle base:
    // only the Options screen (which holds the concrete Win95Style) needs it.
    static constexpr int kGroupLabelInset = 7;
    void drawGroupBox(IndexedFramebuffer&, Rect, int labelGap) const;

private:
    // Raised (button/panel/thumb) or sunken bevel around `r`. `inset` adds the
    // inner shadow line the raised button needs; drawPanel passes false.
    void drawRaised(IndexedFramebuffer&, Rect, bool inset) const;
    void drawSunken(IndexedFramebuffer&, Rect) const;
    void drawFocusRect(IndexedFramebuffer&, Rect) const;
    void pset(IndexedFramebuffer&, int x, int y, uint8_t color) const;

protected:
    // Parchment dialogs share the same button, well and group-box geometry.
    uint8_t face_ = 0, highlight_ = 0, shadow_ = 0, dark_ = 0,
            selection_ = 0, selectedText_ = 0, text_ = 0, disabledText_ = 0;
};

}  // namespace cwg2
