#include "ui/checkbox.h"

#include "ui/font_atlas.h"
#include "ui/style.h"

namespace cwg2 {

namespace {
constexpr int kGlyph = 12;   // checkbox indicator box, per style.h
constexpr int kLabelGap = 2;
}  // namespace

Checkbox::Checkbox(Rect r, std::string label) : label_(std::move(label)) {
    bounds = r;
}

void Checkbox::toggle() {
    checked_ = !checked_;
    if (onChange) onChange(checked_);
}

bool Checkbox::handleEvent(const UiEvent& e) {
    switch (e.type) {
        case UiEvent::MouseDown:
            if (enabled && bounds.contains(e.x, e.y)) {
                pressed_ = true;
                return true;
            }
            return false;
        case UiEvent::MouseUp: {
            bool wasPressed = pressed_;
            pressed_ = false;
            if (wasPressed && enabled && bounds.contains(e.x, e.y)) toggle();
            return wasPressed;
        }
        case UiEvent::KeyDown:
            if (enabled && e.keycode == UiKey::Space) {
                // Toggle is a discrete action: a held Space must not flicker the
                // box. Consume the auto-repeat, act only on the genuine press.
                if (!e.isRepeat) toggle();
                return true;
            }
            return false;
        default:
            return false;
    }
}

void Checkbox::render(IndexedFramebuffer& fb, const WidgetStyle& style,
                      const FontAtlas& font) const {
    if (!visible) return;
    Rect glyph{bounds.x, bounds.y + (bounds.h - kGlyph) / 2, kGlyph, kGlyph};
    style.drawCheckbox(fb, glyph, checked_);
    int tx = bounds.x + kGlyph + kLabelGap;
    int ty = bounds.y + (bounds.h - font.height()) / 2;
    font.drawText(fb, tx, ty, label_, style.textColor(enabled));
}

}  // namespace cwg2
