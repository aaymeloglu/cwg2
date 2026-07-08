#include "ui/listbox.h"

#include <algorithm>

#include "ui/font_atlas.h"
#include "ui/style.h"

namespace cwg2 {

ListBox::ListBox(Rect r) : scrollbar_({0, 0, 0, 0}, /*vertical=*/true) {
    bounds = r;
    scrollbar_.bounds = {bounds.x + bounds.w - kScrollW - 2, bounds.y + 2,
                         kScrollW, bounds.h - 4};
    // No onChange callback: capturing `this` here would dangle if a ListBox is
    // ever moved/copied. Instead we read scrollbar_.value() back into top_ after
    // forwarding each event (below).
    syncScrollbar();
}

int ListBox::visibleRows() const {
    return std::max(1, (bounds.h - 4) / kRowHeight);
}

bool ListBox::scrollbarShown() const {
    return static_cast<int>(items_.size()) > visibleRows();
}

void ListBox::syncScrollbar() {
    int maxTop = std::max(0, static_cast<int>(items_.size()) - visibleRows());
    scrollbar_.setRange(0, maxTop, visibleRows());
    scrollbar_.setValue(top_);  // silent: no feedback echo
}

void ListBox::setItems(std::vector<std::string> items) {
    items_ = std::move(items);
    selected_ = -1;
    top_ = 0;
    syncScrollbar();
}

void ListBox::scrollIntoView() {
    if (selected_ < 0) return;
    if (selected_ < top_) {
        top_ = selected_;
    } else if (selected_ >= top_ + visibleRows()) {
        top_ = selected_ - visibleRows() + 1;
    }
    int maxTop = std::max(0, static_cast<int>(items_.size()) - visibleRows());
    top_ = std::clamp(top_, 0, maxTop);
    scrollbar_.setValue(top_);  // silent
}

void ListBox::moveSelection(int to, bool notify) {
    if (items_.empty()) {
        selected_ = -1;
        return;
    }
    to = std::clamp(to, 0, static_cast<int>(items_.size()) - 1);
    bool changed = to != selected_;
    selected_ = to;
    scrollIntoView();
    if (changed && notify && onSelect) onSelect(selected_);
}

void ListBox::setSelected(int i) { moveSelection(i, /*notify=*/false); }

bool ListBox::handleEvent(const UiEvent& e) {
    switch (e.type) {
        case UiEvent::MouseDown:
            if (scrollbarShown() && scrollbar_.bounds.contains(e.x, e.y)) {
                scrollDragging_ = true;
                bool r = scrollbar_.handleEvent(e);
                top_ = scrollbar_.value();
                return r;
            }
            if (items_.empty()) return false;
            {
                int contentTop = bounds.y + 2;
                if (e.y < contentTop) return false;
                int k = (e.y - contentTop) / kRowHeight;
                if (k >= visibleRows()) return false;  // partial-row strip below last full row
                int row = top_ + k;
                if (row < 0 || row >= static_cast<int>(items_.size())) return false;
                moveSelection(row, /*notify=*/true);
                if (e.isDouble && onActivate) onActivate(selected_);
                return true;
            }
        case UiEvent::MouseMove:
            if (scrollDragging_) {
                bool r = scrollbar_.handleEvent(e);
                top_ = scrollbar_.value();
                return r;
            }
            return false;
        case UiEvent::MouseUp:
            if (scrollDragging_) {
                scrollDragging_ = false;
                bool r = scrollbar_.handleEvent(e);
                top_ = scrollbar_.value();
                return r;
            }
            return false;
        case UiEvent::KeyDown: {
            if (!enabled) return false;   // disabling a focused widget doesn't clear focus
            if (items_.empty()) return false;
            int n = static_cast<int>(items_.size());
            switch (e.keycode) {
                // From the no-selection (-1) state the first move lands on 0
                // (matching RadioGroup/ComboBox), not on 1.
                case UiKey::Down: moveSelection(selected_ < 0 ? 0 : selected_ + 1, true); return true;
                case UiKey::Up: moveSelection(selected_ < 0 ? 0 : selected_ - 1, true); return true;
                case UiKey::Home: moveSelection(0, true); return true;
                case UiKey::End: moveSelection(n - 1, true); return true;
                case UiKey::PageDown:
                    moveSelection(selected_ < 0 ? 0 : selected_ + visibleRows(), true);
                    return true;
                case UiKey::PageUp:
                    moveSelection(selected_ < 0 ? 0 : selected_ - visibleRows(), true);
                    return true;
                case UiKey::Enter:
                    // Activation is discrete: a held Enter must not re-fire it,
                    // matching Button/Checkbox. Latent today (no live onActivate
                    // consumer) but keeps the widget correct for a future one.
                    if (!e.isRepeat && selected_ >= 0 && onActivate) onActivate(selected_);
                    return true;
                default: return false;
            }
        }
        default:
            return false;
    }
}

void ListBox::render(IndexedFramebuffer& fb, const WidgetStyle& style,
                     const FontAtlas& font) const {
    if (!visible) return;
    style.drawSunkenField(fb, bounds);

    int rowW = bounds.w - 4 - (scrollbarShown() ? kScrollW : 0);
    int rows = visibleRows();
    int textPad = (kRowHeight - font.height()) / 2;
    for (int k = 0; k < rows; ++k) {
        int idx = top_ + k;
        if (idx >= static_cast<int>(items_.size())) break;
        Rect row{bounds.x + 2, bounds.y + 2 + k * kRowHeight, rowW, kRowHeight};
        uint8_t ink;
        if (idx == selected_) {
            style.drawSelectionBar(fb, row);
            ink = style.selectedTextColor();
        } else {
            ink = style.textColor(enabled);
        }
        font.drawText(fb, row.x + 2, row.y + textPad, items_[idx], ink);
    }

    if (scrollbarShown()) scrollbar_.render(fb, style, font);
}

}  // namespace cwg2
