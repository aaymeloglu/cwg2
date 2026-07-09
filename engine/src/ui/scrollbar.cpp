#include "ui/scrollbar.h"

#include <algorithm>

#include "ui/style.h"

namespace cwg2 {

ScrollBar::ScrollBar(Rect r, bool vertical) : vertical_(vertical) {
    bounds = r;
}

void ScrollBar::setRange(int min, int max, int page) {
    min_ = min;
    max_ = std::max(max, min);
    page_ = std::max(page, 1);
    setValueInternal(value_, /*fireChange=*/false);
}

void ScrollBar::setValue(int v) { setValueInternal(v, /*fireChange=*/false); }

void ScrollBar::setValueInternal(int v, bool fireChange) {
    int clamped = std::clamp(v, min_, max_);
    if (clamped != value_) {
        value_ = clamped;
        if (fireChange && onChange) onChange(value_);
    }
}

void ScrollBar::applyDelta(int d) { setValueInternal(value_ + d, /*fireChange=*/true); }

int ScrollBar::trackStart() const {
    return (vertical_ ? bounds.y : bounds.x) + kArrow;
}

int ScrollBar::trackLen() const {
    return (vertical_ ? bounds.h : bounds.w) - 2 * kArrow;
}

int ScrollBar::thumbLen() const {
    int span = max_ - min_;
    if (span <= 0) return trackLen();
    int len = trackLen() * page_ / (span + page_);
    // On a very short embedded bar the track can be under kMinThumb; clamp the
    // low bound down to trackLen() so lo <= hi (std::clamp is UB otherwise).
    return std::clamp(len, std::min(kMinThumb, trackLen()), trackLen());
}

int ScrollBar::thumbStart() const {
    int span = max_ - min_;
    int travel = trackLen() - thumbLen();
    if (span <= 0 || travel <= 0) return trackStart();
    return trackStart() + (value_ - min_) * travel / span;
}

int ScrollBar::coordOf(const UiEvent& e) const { return vertical_ ? e.y : e.x; }

bool ScrollBar::handleEvent(const UiEvent& e) {
    switch (e.type) {
        case UiEvent::MouseDown: {
            // Task 13's embed pattern forwards events straight here, bypassing
            // WidgetGroup's hit-test, so gate the press ourselves (as Button
            // does). MouseMove/Up stay ungated: capture already scoped them.
            if (!enabled || !bounds.contains(e.x, e.y)) return false;
            int c = coordOf(e);
            int lo = vertical_ ? bounds.y : bounds.x;
            int hi = lo + (vertical_ ? bounds.h : bounds.w);
            if (c < lo + kArrow) {
                applyDelta(-1);                    // near arrow
            } else if (c >= hi - kArrow) {
                applyDelta(+1);                    // far arrow
            } else if (c < thumbStart()) {
                applyDelta(-page_);                // track before thumb
            } else if (c >= thumbStart() + thumbLen()) {
                applyDelta(+page_);                // track after thumb
            } else {
                dragging_ = true;                  // grabbed the thumb
                dragOffset_ = c - thumbStart();
            }
            return true;
        }
        case UiEvent::MouseMove: {
            if (!dragging_) return false;
            int span = max_ - min_;
            int travel = trackLen() - thumbLen();
            if (span > 0 && travel > 0) {
                int newStart = coordOf(e) - dragOffset_ - trackStart();
                // + travel/2 rounds the division to nearest so a drag lands on
                // the value whose thumb position is closest to the cursor.
                int v = min_ + (newStart * span + travel / 2) / travel;
                setValueInternal(v, /*fireChange=*/true);
            }
            return true;
        }
        case UiEvent::MouseUp:
            dragging_ = false;
            return true;
        default:
            return false;
    }
}

void ScrollBar::render(IndexedFramebuffer& fb, const WidgetStyle& style,
                       const FontAtlas&) const {
    if (!visible) return;
    int lo = vertical_ ? bounds.y : bounds.x;
    int hi = lo + (vertical_ ? bounds.h : bounds.w);
    Rect nearArrow{bounds.x, bounds.y,
                   vertical_ ? bounds.w : kArrow,
                   vertical_ ? kArrow : bounds.h};
    Rect farArrow = nearArrow;
    if (vertical_) farArrow.y = hi - kArrow;
    else farArrow.x = hi - kArrow;

    Rect track{vertical_ ? bounds.x : trackStart(),
               vertical_ ? trackStart() : bounds.y,
               vertical_ ? bounds.w : trackLen(),
               vertical_ ? trackLen() : bounds.h};
    style.drawScrollTrack(fb, track);

    Rect thumb{vertical_ ? bounds.x : thumbStart(),
               vertical_ ? thumbStart() : bounds.y,
               vertical_ ? bounds.w : thumbLen(),
               vertical_ ? thumbLen() : bounds.h};
    style.drawScrollThumb(fb, thumb);

    style.drawButtonFace(fb, nearArrow, false, false, enabled);
    style.drawButtonFace(fb, farArrow, false, false, enabled);
}

}  // namespace cwg2
