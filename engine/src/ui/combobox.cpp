#include "ui/combobox.h"

#include <algorithm>

#include "render/blit.h"
#include "ui/font_atlas.h"
#include "ui/style.h"

namespace cwg2 {

ComboBox::ComboBox(Rect field, int dropRows)
    : field_(field), dropRows_(std::max(1, dropRows)) {
    bounds = field_;
}

int ComboBox::rowsShown() const {
    return std::min(dropRows_, static_cast<int>(items_.size()));
}

void ComboBox::updateBounds() {
    if (open_) {
        bounds = {field_.x, field_.y, field_.w,
                  field_.h + rowsShown() * kRowHeight};
    } else {
        bounds = field_;
    }
}

void ComboBox::setItems(std::vector<std::string> items) {
    items_ = std::move(items);
    if (selected_ >= static_cast<int>(items_.size())) {
        selected_ = items_.empty() ? -1 : static_cast<int>(items_.size()) - 1;
    }
    updateBounds();
}

void ComboBox::select(int i, bool notify) {
    if (items_.empty()) {
        selected_ = -1;
        return;
    }
    i = std::clamp(i, 0, static_cast<int>(items_.size()) - 1);
    bool changed = i != selected_;
    selected_ = i;
    if (changed && notify && onSelect) onSelect(selected_);
}

void ComboBox::setSelected(int i) { select(i, /*notify=*/false); }

bool ComboBox::handleEvent(const UiEvent& e) {
    switch (e.type) {
        case UiEvent::MouseDown:
            if (open_) {
                int top = dropTop();
                bool inDrop = e.x >= field_.x && e.x < field_.x + field_.w &&
                              e.y >= top && e.y < top + rowsShown() * kRowHeight;
                if (inDrop) {
                    select((e.y - top) / kRowHeight, /*notify=*/true);
                }
                open_ = false;   // any click while open closes it
                updateBounds();
                return true;
            }
            if (field_.contains(e.x, e.y)) {   // field body or arrow zone opens
                open_ = true;
                updateBounds();
                return true;
            }
            return false;
        case UiEvent::KeyDown:
            if (!enabled) return false;   // disabling a focused widget doesn't clear focus
            if (open_) {
                if (e.keycode == UiKey::Escape || e.keycode == UiKey::Enter) {
                    open_ = false;   // Enter keeps current selection
                    updateBounds();
                    return true;
                }
                return false;
            }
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

void ComboBox::render(IndexedFramebuffer& fb, const WidgetStyle& style,
                      const FontAtlas& font) const {
    if (!visible) return;
    style.drawSunkenField(fb, field_);
    int ty = field_.y + (field_.h - font.height()) / 2;
    if (selected_ >= 0) {
        font.drawText(fb, field_.x + 3, ty, items_[selected_],
                      style.textColor(enabled));
    }

    // Arrow-button zone with a small downward triangle.
    Rect arrow{field_.x + field_.w - kArrowW, field_.y, kArrowW, field_.h};
    style.drawButtonFace(fb, arrow, false, false, enabled);
    int ax = arrow.x + arrow.w / 2, ay = arrow.y + arrow.h / 2 - 2;
    uint8_t ink = style.textColor(enabled);
    for (int i = 0; i < 4; ++i) hLine(fb, ax - (3 - i), ay + i, 2 * (3 - i) + 1, ink);

    if (open_) {
        int top = dropTop();
        int rows = rowsShown();
        Rect well{field_.x, top, field_.w, rows * kRowHeight};
        style.drawSunkenField(fb, well);
        int pad = (kRowHeight - font.height()) / 2;
        for (int k = 0; k < rows; ++k) {
            Rect row{field_.x + 1, top + k * kRowHeight, field_.w - 2, kRowHeight};
            uint8_t rowInk;
            if (k == selected_) {
                style.drawSelectionBar(fb, row);
                rowInk = style.selectedTextColor();
            } else {
                rowInk = style.textColor(enabled);
            }
            font.drawText(fb, row.x + 2, row.y + pad, items_[k], rowInk);
        }
    }
}

}  // namespace cwg2
