#include "shell/ui_widget_list.h"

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
            // 00447eb0 0x201: the first widget hit takes the capture and the press.
            for (size_t i = 0; i < widgets_.size(); ++i) {
                Entry& w = widgets_[i];
                if (!widgetHit(w.rect, e.x, e.y)) continue;
                captured_ = static_cast<int>(i);
                idledSincePress_ = false;
                w.pressed = true;  // 448445 / 4484fd
                return w.kind == Kind::kArrow ? w.command : kNone;  // 448510: the arrow posts at once
            }
            return kNone;
        case UiEvent::MouseMove:
            // 0x200 to the captured widget: the pressed look follows the pointer (44841c, 448582).
            if (captured_ != kNone) {
                Entry& w = widgets_[static_cast<size_t>(captured_)];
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
            if (w.kind == Kind::kArrow && !idledSincePress_) posted = idle();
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
    if (w.kind != Kind::kArrow) return kNone;
    idledSincePress_ = true;
    // 44855b..4485a6: the repeat is not gated on the pointer, only the pressed look is.
    const int posted = widgetRepeatDue(w.lastRepeatMs, nowMs_, kArrowRepeatMs) ? w.command : kNone;
    w.pressed = widgetHit(w.rect, mouseX_, mouseY_);
    return posted;
}

}  // namespace cwg2
