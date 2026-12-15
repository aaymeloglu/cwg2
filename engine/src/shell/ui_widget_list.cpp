#include "shell/ui_widget_list.h"

#include <algorithm>

#include "ui/listbox.h"

namespace cwg2 {

bool widgetHit(const Rect& r, int px, int py) {
    return r.x <= px && r.y <= py && px <= r.x + r.w && py <= r.y + r.h;
}

bool widgetRepeatDue(double& lastMs, double nowMs, double gapMs) {
    if (!(nowMs - lastMs > gapMs)) return false;
    lastMs = nowMs;
    return true;
}

int UiWidgetList::add(Kind kind, const Rect& rect, int command, int firstSprite) {
    widgets_.push_back(Entry{kind, rect, command, firstSprite});
    return static_cast<int>(widgets_.size()) - 1;
}

void UiWidgetList::addList(ListBox& list, const ListSkin& skin, int command) {
    const size_t barIndex = widgets_.size();
    widgets_.push_back({Kind::kScrollbar, skin.gutterRect(list.bounds), kNone, 0, &list, &skin});
    widgets_.push_back({Kind::kRows, skin.contentRect(list.bounds), command, 0, &list, &skin, barIndex});
}

UiWidgetList::Part UiWidgetList::scrollPart(const Entry& w) const {
    // 00448c80. Only a captured thumb continues to track outside the bar.
    if (!widgetHit(w.rect, mouseX_, mouseY_)) return Part::kNone;
    const int y = mouseY_ - w.rect.y;
    if (y < w.rect.w) return Part::kUp;
    if (y > w.rect.h - w.rect.w) return Part::kDown;
    const Rect thumb = w.skin->thumbRect(w.list->bounds, int(w.list->items().size()), w.list->topIndex(),
                                         w.rect.h / w.skin->rowHeight());
    if (thumb.h == 0) return Part::kNone;
    if (mouseY_ < thumb.y) return Part::kPageUp;
    return mouseY_ > thumb.y + thumb.h ? Part::kPageDown : Part::kThumb;
}

int UiWidgetList::pressedArrow(const ListBox& list) const {
    if (captured_ == kNone) return 0;
    const auto& w = widgets_[size_t(captured_)];
    if (w.kind != Kind::kScrollbar || w.list != &list || heldPart_ != scrollPart(w)) return 0;
    return heldPart_ == Part::kUp ? -1 : heldPart_ == Part::kDown ? 1 : 0;
}

int UiWidgetList::trackList(Entry& w) {
    auto& list = *w.list;
    const int count = int(list.items().size());
    if (count == 0) return kNone;
    const int pitch = w.skin->rowHeight();
    const int rows = w.rect.h / pitch;
    const int top = list.topIndex();
    if (w.kind == Kind::kRows) {
        // 0044889c..00448910. Use the old top for selection even on a scroll tick.
        const int row = std::clamp((top * pitch + mouseY_ - w.rect.y) / pitch, 0, count - 1);
        auto& timer = widgets_[w.barIndex].lastRepeatMs;  // 00448960 uses the linked bar's clock
        if ((row < top || row >= top + rows) && widgetRepeatDue(timer, nowMs_, kArrowRepeatMs))
            list.scrollBy(row < top ? -1 : 1);
        return list.selectPointerRow(row) ? w.command : kNone;
    }

    if (!widgetRepeatDue(w.lastRepeatMs, nowMs_, kArrowRepeatMs)) return kNone;
    if (heldPart_ != Part::kThumb && heldPart_ != scrollPart(w)) return kNone;
    const int page = std::max(1, rows - 1);
    switch (heldPart_) {
        case Part::kUp: list.scrollBy(-1); break;
        case Part::kDown: list.scrollBy(1); break;
        case Part::kPageUp: list.scrollBy(-page); break;
        case Part::kPageDown: list.scrollBy(page); break;
        case Part::kThumb: {
            // 00448dc0 rounds to the nearest top row, with the cursor at thumb centre.
            const int travel = w.rect.h - 33;
            if (travel > 0 && count > rows)
                list.scrollBy(((mouseY_ - w.rect.y - 16) * (count - rows) + travel / 2) / travel - top);
            break;
        }
        case Part::kNone: break;
    }
    return kNone;
}

int UiWidgetList::handleMaskedEvent(const UiEvent& e, int hitCommand) {
    if (e.rightButton) return kNone;
    if (e.type == UiEvent::MouseDown) maskedCommand_ = hitCommand;
    if (e.type != UiEvent::MouseUp) return kNone;
    const int pressed = maskedCommand_;
    maskedCommand_ = kNone;
    return pressed == hitCommand ? pressed : kNone;
}

int UiWidgetList::handleEvent(const UiEvent& e) {
    if (e.type != UiEvent::MouseMove && e.type != UiEvent::MouseDown && e.type != UiEvent::MouseUp)
        return kNone;
    if (e.rightButton) return kNone;
    mouseX_ = e.x;
    mouseY_ = e.y;
    switch (e.type) {
        case UiEvent::MouseDown:
            // A fresh press supersedes any capture whose release was lost.
            if (captured_ != kNone) widgets_[size_t(captured_)].pressed = false;
            captured_ = kNone;
            // 00447eb0 0x201: the first widget hit takes the capture and the press.
            for (size_t i = 0; i < widgets_.size(); ++i) {
                Entry& w = widgets_[i];
                if (!widgetHit(w.rect, e.x, e.y)) continue;
                captured_ = static_cast<int>(i);
                idledSincePress_ = false;
                if (w.kind == Kind::kRows) return trackList(w);
                if (w.kind == Kind::kScrollbar) {
                    heldPart_ = scrollPart(w);
                    return kNone;
                }
                w.pressed = true;  // 448445 / 4484fd
                return w.kind == Kind::kArrow ? w.command : kNone;  // 448510: the arrow posts at once
            }
            return kNone;
        case UiEvent::MouseMove:
            // 0x200 to the captured widget: the pressed look follows the pointer (44841c, 448582).
            if (captured_ != kNone) {
                Entry& w = widgets_[static_cast<size_t>(captured_)];
                if (w.list) return idle();
                w.pressed = widgetHit(w.rect, e.x, e.y);
            }
            return kNone;
        default: {  // MouseUp: 0x202 to the captured widget, then the capture clears
            if (captured_ == kNone) return kNone;
            int posted = kNone;
            Entry& w = widgets_[static_cast<size_t>(captured_)];
            // The original's pump ran its idle pass between a real button-down and button-up, so an
            // arrow always had that one 0x505. A press and release batched into one port frame (a
            // trackpad tap) would otherwise lose it: a port artifact, not a quirk (as
            // ArmoryStepper::release).
            if ((w.kind == Kind::kArrow || w.kind == Kind::kScrollbar) && !idledSincePress_) posted = idle();
            if (w.kind == Kind::kRows) posted = w.command;
            heldPart_ = Part::kNone;
            // 448456..44847b: a button posts on the button-up inside. Neither kind here is sticky
            // (+0x34 = 0 in 0x4eb1d0/0x4eb1f8/0x4eb3e0), so both let go of the pressed look.
            if (w.kind == Kind::kButton && widgetHit(w.rect, e.x, e.y)) posted = w.command;
            w.pressed = false;
            captured_ = kNone;
            return posted;
        }
    }
}

int UiWidgetList::update(double dtSeconds) {
    nowMs_ += dtSeconds * 1000.0;
    return idle();
}

int UiWidgetList::idle() {
    // 00447eb0 0x505 goes to the captured widget only; a button (00448400) ignores it.
    if (captured_ == kNone) return kNone;
    Entry& w = widgets_[static_cast<size_t>(captured_)];
    idledSincePress_ = true;
    if (w.list) return trackList(w);
    if (w.kind != Kind::kArrow) return kNone;
    // 44855b..4485a6: the repeat is not gated on the pointer, only the pressed look is.
    const int posted = widgetRepeatDue(w.lastRepeatMs, nowMs_, kArrowRepeatMs) ? w.command : kNone;
    w.pressed = widgetHit(w.rect, mouseX_, mouseY_);
    return posted;
}

}  // namespace cwg2
