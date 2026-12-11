#include "ui/button.h"

#include "ui/font_atlas.h"
#include "ui/style.h"

namespace cwg2 {

Button::Button(Rect r, std::string label, std::function<void()> onClick)
    : label_(std::move(label)), onClick_(std::move(onClick)) {
    bounds = r;
}

bool Button::handleEvent(const UiEvent& e) {
    switch (e.type) {
        case UiEvent::MouseDown:
            if (enabled && bounds.contains(e.x, e.y)) {
                pressed_ = true;
                return true;
            }
            return false;
        case UiEvent::MouseUp: {
            // Capture routes the up here even when released outside; fire only
            // if it lands back inside. Either way the press ends.
            bool wasPressed = pressed_;
            pressed_ = false;
            if (wasPressed && enabled && bounds.contains(e.x, e.y) && onClick_) {
                onClick_();
            }
            return wasPressed;
        }
        case UiEvent::KeyDown:
            if (enabled && (e.keycode == UiKey::Space || e.keycode == UiKey::Enter)) {
                // Click is a discrete action: a held key must not re-fire it.
                // Consume the auto-repeat, act only on the genuine press.
                if (!e.isRepeat && onClick_) onClick_();
                return true;
            }
            return false;
        default:
            return false;
    }
}

void Button::render(IndexedFramebuffer& fb, const WidgetStyle& style,
                    const FontAtlas& font) const {
    if (!visible) return;
    const bool down = pressed_ || held_;
    style.drawButtonFace(fb, bounds, down, focused, enabled);
    int tx = bounds.x + (bounds.w - font.textWidth(label_)) / 2;
    int ty = bounds.y + (bounds.h - font.height()) / 2;
    if (down) { ++tx; ++ty; }  // sunken content follows the inverted bevel
    font.drawText(fb, tx, ty, label_, style.textColor(enabled));
}

}  // namespace cwg2
