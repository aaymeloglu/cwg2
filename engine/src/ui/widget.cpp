#include "ui/widget.h"

namespace cwg2 {

Rect fitRectDownscale(int srcW, int srcH, const Rect& box) {
    if (srcW <= 0 || srcH <= 0) return {box.x, box.y, 0, 0};
    int w = srcW, h = srcH;
    if (w > box.w || h > box.h) {
        // Compare the two axis ratios (box.w/w vs box.h/h) via cross-multiply to
        // stay in integer math, then scale by the binding (smaller-ratio) axis
        // and derive the other dimension from it. Aspect is preserved to the
        // nearest pixel; the derived side is guaranteed <= its box limit.
        if (static_cast<long>(box.w) * srcH <= static_cast<long>(box.h) * srcW) {
            w = box.w;
            h = static_cast<int>(static_cast<long>(srcH) * box.w / srcW);
        } else {
            h = box.h;
            w = static_cast<int>(static_cast<long>(srcW) * box.h / srcH);
        }
        if (w < 1) w = 1;
        if (h < 1) h = 1;
    }
    return {box.x + (box.w - w) / 2, box.y + (box.h - h) / 2, w, h};
}

Widget* WidgetGroup::hitTest(int x, int y) const {
    // Reverse add-order: the last-added widget draws on top, so it wins.
    for (auto it = widgets_.rbegin(); it != widgets_.rend(); ++it) {
        Widget* w = it->get();
        if (w->visible && w->enabled && w->bounds.contains(x, y)) return w;
    }
    return nullptr;
}

bool WidgetGroup::handleEvent(const UiEvent& e) {
    // Modal capture: while a widget has an overlay open (isModal()), it sees
    // every event first and nothing else does. It closes itself on an outside
    // click (which is swallowed, not passed to the widget beneath) — this is
    // what deletes the per-screen close obligation ComboBox used to require.
    if (modal_) {
        bool consumed = modal_->handleEvent(e);
        if (!modal_->isModal()) modal_ = nullptr;
        return consumed;
    }
    switch (e.type) {
        case UiEvent::MouseDown: {
            // Right-clicks route to the screen, not to widget focus/capture
            // (see the class comment) -- battlefield.md's selection gesture,
            // Stage 5 Task 12.
            if (e.rightButton) return false;
            Widget* target = hitTest(e.x, e.y);
            if (!target) return false;
            captured_ = target;
            if (target->focusable()) setFocus(target);
            bool consumed = target->handleEvent(e);
            // If the click opened an overlay, take modal ownership. captured_ is
            // dropped so the pending MouseUp routes through the modal path, not
            // to a now-stale capture.
            if (target->isModal()) {
                modal_ = target;
                captured_ = nullptr;
            }
            return consumed;
        }
        case UiEvent::MouseMove: {
            Widget* target = captured_ ? captured_ : hitTest(e.x, e.y);
            if (!target) return false;
            return target->handleEvent(e);
        }
        case UiEvent::MouseUp: {
            // No rightButton guard needed here (unlike MouseDown, above):
            // every widget that reacts to MouseUp at all gates it on its own
            // pressed_/dragging_-shaped state, which only a left MouseDown
            // (captured_ above) can ever set — a bare right MouseUp reaches a
            // widget via hitTest() same as today, but finds nothing armed to
            // react to it. If a future widget ever starts a drag/press state
            // from something OTHER than a left MouseDown, this invariant
            // breaks and MouseUp will need its own guard too.
            Widget* target = captured_ ? captured_ : hitTest(e.x, e.y);
            if (!target) { captured_ = nullptr; return false; }
            bool consumed = target->handleEvent(e);
            captured_ = nullptr;  // release only after delivery
            return consumed;
        }
        case UiEvent::MouseWheel: {
            // The wheel is not focus-bound: it goes to the widget under the
            // cursor (like a hover), independent of capture or keyboard focus.
            Widget* target = hitTest(e.x, e.y);
            if (!target) return false;
            return target->handleEvent(e);
        }
        case UiEvent::KeyDown:
            if (e.keycode == UiKey::Tab) {
                moveFocus(e.shift ? -1 : +1);
                return true;
            }
            [[fallthrough]];
        case UiEvent::TextChar:
            if (focused_) {
                bool consumed = focused_->handleEvent(e);
                // A key press can open an overlay too (e.g. a keyboard-driven
                // dropdown): take modal ownership so the next event routes here,
                // mirroring the MouseDown branch.
                if (focused_->isModal()) {
                    modal_ = focused_;
                    captured_ = nullptr;
                }
                return consumed;
            }
            return false;
    }
    return false;
}

void WidgetGroup::render(IndexedFramebuffer& fb, const WidgetStyle& style,
                         const FontAtlas& font) const {
    for (const auto& w : widgets_) {
        if (w->visible) w->render(fb, style, font);
    }
}

Widget* WidgetGroup::find(int id) {
    for (const auto& w : widgets_) {
        if (w->id == id) return w.get();
    }
    return nullptr;
}

Widget* WidgetGroup::focused() { return focused_; }

void WidgetGroup::setFocus(Widget* w) {
    if (w == focused_) return;
    if (focused_) focused_->focused = false;
    focused_ = w;
    if (focused_) focused_->focused = true;
}

void WidgetGroup::moveFocus(int direction) {
    const int n = static_cast<int>(widgets_.size());
    if (n == 0) return;

    // Start at the currently focused widget. With nothing focused, pick the
    // sentinel so the first step lands on the natural end: index 0 going
    // forward, index n-1 going backward.
    int start = direction > 0 ? -1 : n;
    for (int i = 0; i < n; ++i) {
        if (widgets_[i].get() == focused_) { start = i; break; }
    }

    for (int step = 1; step <= n; ++step) {
        int i = ((start + direction * step) % n + n) % n;
        Widget* w = widgets_[i].get();
        if (w->focusable()) {
            setFocus(w);
            return;
        }
    }
    // No focusable widget anywhere: leave focus untouched.
}

}  // namespace cwg2
