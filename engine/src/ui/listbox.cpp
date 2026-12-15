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

void ListBox::setSkin(const ListSkin* skin) { skin_ = skin; }

int ListBox::rowH() const { return skin_ ? skin_->rowHeight() : kRowHeight; }

Rect ListBox::contentRect() const {
    if (skin_) return skin_->contentRect(bounds);
    // Win95 default: a 2px sunken border, and the 16px scrollbar strip carved off
    // the right only while the list overflows.
    int rw = bounds.w - 4 - (scrollbarShown() ? kScrollW : 0);
    return {bounds.x + 2, bounds.y + 2, rw, bounds.h - 4};
}

int ListBox::visibleRows() const {
    // Row count is a function of content HEIGHT, which is independent of whether
    // the scrollbar is shown, so this never recurses through scrollbarShown().
    int h = skin_ ? skin_->contentRect(bounds).h : bounds.h - 4;
    return std::max(1, h / rowH());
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

void ListBox::scrollBy(int rows) {
    int maxTop = std::max(0, static_cast<int>(items_.size()) - visibleRows());
    top_ = std::clamp(top_ + rows, 0, maxTop);
    scrollbar_.setValue(top_);  // silent; keeps the embedded bar in sync too
}

bool ListBox::selectPointerRow(int row) {
    if (row < 0 || row >= static_cast<int>(items_.size()) || selected_ == row) return false;
    selected_ = row;
    if (onSelect) onSelect(row);
    return true;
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

// moveSelection clamps into range, so it can never reach the no-selection state
// on a non-empty list; this is the explicit path back to none (used by the
// battle-select cross-list single-selection). Silent, and top_ is left alone.
void ListBox::clearSelection() { selected_ = -1; }

bool ListBox::handleEvent(const UiEvent& e) {
    switch (e.type) {
        case UiEvent::MouseWheel: {
            // Scroll the view (not the selection), clamped at both ends. A
            // positive wheel (up / away) moves the window toward the top.
            if (items_.empty()) return false;
            int before = top_;
            scrollBy(-e.wheel * kWheelRows);
            return top_ != before;
        }
        case UiEvent::MouseDown:
            if (skin_) {
                // Skinned gutter: a click jumps the first-visible row to the
                // click's vertical fraction (no arrows, no drag — the arrow
                // ScrollBar's chrome would draw over the baked gutter art).
                Rect g = skin_->gutterRect(bounds);
                if (g.w > 0 && g.h > 0 && g.contains(e.x, e.y)) {
                    if (scrollbarShown()) {
                        Rect content = contentRect();
                        int maxTop = static_cast<int>(items_.size()) - visibleRows();
                        double frac = static_cast<double>(e.y - content.y) /
                                      std::max(1, content.h);
                        top_ = std::clamp(static_cast<int>(frac * maxTop), 0, maxTop);
                    }
                    return true;
                }
            } else if (scrollbarShown() && scrollbar_.bounds.contains(e.x, e.y)) {
                scrollDragging_ = true;
                bool r = scrollbar_.handleEvent(e);
                top_ = scrollbar_.value();
                return r;
            }
            if (items_.empty()) return false;
            {
                Rect content = contentRect();
                // A skin's content rect excludes the frame and gutter, so reject
                // clicks outside it on the x axis too (the default path is hit-
                // tested by WidgetGroup and only guarded the partial-row strip).
                if (skin_ && (e.x < content.x || e.x >= content.x + content.w))
                    return false;
                if (e.y < content.y) return false;
                int k = (e.y - content.y) / rowH();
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

namespace {
// Longest prefix of `s` whose drawn width fits `maxW`, so a long row can't spill
// past the content into the gutter/frame (only skinned rows are clipped this way;
// the Win95 default relies on the framebuffer clip as before).
std::string fitWidth(const FontAtlas& font, const std::string& s, int maxW) {
    if (font.textWidth(s) <= maxW) return s;
    std::string out;
    int w = 0;
    for (char c : s) {
        int gw = font.glyphWidth(static_cast<unsigned char>(c));
        if (w + gw > maxW) break;
        out.push_back(c);
        w += gw;
    }
    return out;
}
}  // namespace

void ListBox::render(IndexedFramebuffer& fb, const WidgetStyle& style,
                     const FontAtlas& font) const {
    if (!visible) return;

    const FontAtlas& f = skin_ ? skin_->rowFont() : font;
    const Rect content = contentRect();
    const int rh = rowH();

    if (skin_)
        skin_->drawWell(fb, bounds);
    else
        style.drawSunkenField(fb, bounds);

    const int rows = visibleRows();
    const int textPad = (rh - f.height()) / 2;
    for (int k = 0; k < rows; ++k) {
        int idx = top_ + k;
        if (idx >= static_cast<int>(items_.size())) break;
        Rect row{content.x, content.y + k * rh, content.w, rh};
        uint8_t ink;
        if (idx == selected_) {
            if (skin_) skin_->drawSelectionBar(fb, row);
            else style.drawSelectionBar(fb, row);
            ink = skin_ ? skin_->selectedInk() : style.selectedTextColor();
        } else {
            ink = skin_ ? skin_->rowInk(enabled) : style.textColor(enabled);
        }
        // Default path keeps its historical +2px text inset; skinned rows sit at
        // the content edge (the frame is baked art) and are width-clipped.
        int tx = skin_ ? content.x : content.x + 2;
        const std::string txt = skin_ ? fitWidth(f, items_[idx], content.w) : items_[idx];
        f.drawText(fb, tx, row.y + textPad, txt, ink);
    }

    if (skin_) {
        Rect t = skin_->thumbRect(bounds, static_cast<int>(items_.size()), top_, rows);
        if (t.w > 0 && t.h > 0) skin_->drawScrollThumb(fb, t);
    } else if (scrollbarShown()) {
        scrollbar_.render(fb, style, font);
    }
}

}  // namespace cwg2
