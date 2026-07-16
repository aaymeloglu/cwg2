#include "ui/radiogroup.h"

#include <algorithm>

#include "ui/font_atlas.h"
#include "ui/style.h"

namespace cwg2 {

namespace {
constexpr int kGlyph = 12;   // radio indicator box, per style.h
constexpr int kLabelGap = 2;
}  // namespace

void RadioGroup::addOption(Rect r, std::string label) {
    if (options_.empty()) {
        bounds = r;
    } else {
        int x0 = std::min(bounds.x, r.x), y0 = std::min(bounds.y, r.y);
        int x1 = std::max(bounds.x + bounds.w, r.x + r.w);
        int y1 = std::max(bounds.y + bounds.h, r.y + r.h);
        bounds = {x0, y0, x1 - x0, y1 - y0};
    }
    options_.push_back({r, std::move(label)});
}

void RadioGroup::select(int i, bool notify) {
    if (options_.empty()) {
        selected_ = -1;
        return;
    }
    i = std::clamp(i, 0, static_cast<int>(options_.size()) - 1);
    bool changed = i != selected_;
    selected_ = i;
    if (changed && notify && onChange) onChange(selected_);
}

void RadioGroup::setSelected(int i) { select(i, /*notify=*/false); }

bool RadioGroup::handleEvent(const UiEvent& e) {
    switch (e.type) {
        case UiEvent::MouseDown:
            for (int i = 0; i < static_cast<int>(options_.size()); ++i) {
                if (options_[i].rect.contains(e.x, e.y)) {
                    select(i, /*notify=*/true);
                    return true;
                }
            }
            return false;
        case UiEvent::KeyDown:
            if (!enabled) return false;   // disabling a focused widget doesn't clear focus
            if (e.keycode == UiKey::Down) { select(selected_ + 1, true); return true; }
            if (e.keycode == UiKey::Up) {
                select(selected_ < 0 ? 0 : selected_ - 1, true);
                return true;
            }
            return false;
        default:
            return false;
    }
}

void RadioGroup::render(IndexedFramebuffer& fb, const WidgetStyle& style,
                        const FontAtlas& font) const {
    if (!visible) return;
    for (int i = 0; i < static_cast<int>(options_.size()); ++i) {
        const Option& o = options_[i];
        Rect glyph{o.rect.x, o.rect.y + (o.rect.h - kGlyph) / 2, kGlyph, kGlyph};
        style.drawRadio(fb, glyph, i == selected_);
        int tx = o.rect.x + kGlyph + kLabelGap;
        int ty = o.rect.y + (o.rect.h - font.height()) / 2;
        const uint8_t ink = labelInk_ ? *labelInk_ : style.textColor(enabled);
        font.drawText(fb, tx, ty, o.label, ink);
    }
}

}  // namespace cwg2
