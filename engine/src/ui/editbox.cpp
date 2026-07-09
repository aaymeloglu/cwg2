#include "ui/editbox.h"

#include <algorithm>

#include "render/blit.h"
#include "ui/font_atlas.h"
#include "ui/style.h"

namespace cwg2 {

EditBox::EditBox(Rect r) { bounds = r; }

void EditBox::fireChange() {
    if (onChange) onChange(text_);
}

void EditBox::setText(std::string t) {
    if (static_cast<int>(t.size()) > maxLength_) t.resize(maxLength_);
    text_ = std::move(t);
    caret_ = static_cast<int>(text_.size());
}

void EditBox::setMaxLength(int n) {
    maxLength_ = std::max(0, n);
    if (static_cast<int>(text_.size()) > maxLength_) text_.resize(maxLength_);
    caret_ = std::min(caret_, static_cast<int>(text_.size()));
}

bool EditBox::handleEvent(const UiEvent& e) {
    // WidgetGroup shields mouse via hitTest, but routes keys/text to focused_,
    // and disabling a focused widget doesn't clear focus — so gate here too.
    if (!enabled) return false;
    const int n = static_cast<int>(text_.size());
    switch (e.type) {
        case UiEvent::TextChar: {
            if (readOnly_) return false;
            unsigned char ch = static_cast<unsigned char>(e.ch);
            if (ch < 0x20 || ch >= 0x7f) return false;   // printable ASCII only
            if (n >= maxLength_) return true;            // full: consumed, no change
            text_.insert(text_.begin() + caret_, static_cast<char>(ch));
            ++caret_;
            fireChange();
            return true;
        }
        case UiEvent::KeyDown:
            switch (e.keycode) {
                case UiKey::Left:  if (caret_ > 0) --caret_; return true;
                case UiKey::Right: if (caret_ < n) ++caret_; return true;
                case UiKey::Home:  caret_ = 0; return true;
                case UiKey::End:   caret_ = n; return true;
                case UiKey::Backspace:
                    if (!readOnly_ && caret_ > 0) {
                        text_.erase(text_.begin() + (caret_ - 1));
                        --caret_;
                        fireChange();
                    }
                    return true;
                case UiKey::Delete:
                    if (!readOnly_ && caret_ < n) {
                        text_.erase(text_.begin() + caret_);
                        fireChange();
                    }
                    return true;
                default: return false;
            }
        default:
            return false;
    }
}

void EditBox::render(IndexedFramebuffer& fb, const WidgetStyle& style,
                     const FontAtlas& font) const {
    if (!visible) return;
    style.drawSunkenField(fb, bounds);
    int tx = bounds.x + 3;
    int ty = bounds.y + (bounds.h - font.height()) / 2;
    font.drawText(fb, tx, ty, text_, style.textColor(enabled));
    if (focused) {
        int cx = tx + font.textWidth(std::string_view(text_).substr(0, caret_));
        vLine(fb, cx, ty, font.height(), style.textColor(enabled));
    }
}

}  // namespace cwg2
