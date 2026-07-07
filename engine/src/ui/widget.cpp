#include "ui/widget.h"

namespace cwg2 {

Widget* WidgetGroup::hitTest(int x, int y) const {
    // Reverse add-order: the last-added widget draws on top, so it wins.
    for (auto it = widgets_.rbegin(); it != widgets_.rend(); ++it) {
        Widget* w = it->get();
        if (w->visible && w->enabled && w->bounds.contains(x, y)) return w;
    }
    return nullptr;
}

bool WidgetGroup::handleEvent(const UiEvent& e) {
    switch (e.type) {
        case UiEvent::MouseDown: {
            Widget* target = hitTest(e.x, e.y);
            if (!target) return false;
            captured_ = target;
            if (target->focusable()) setFocus(target);
            return target->handleEvent(e);
        }
        case UiEvent::MouseMove: {
            Widget* target = captured_ ? captured_ : hitTest(e.x, e.y);
            if (!target) return false;
            return target->handleEvent(e);
        }
        case UiEvent::MouseUp: {
            Widget* target = captured_ ? captured_ : hitTest(e.x, e.y);
            if (!target) { captured_ = nullptr; return false; }
            bool consumed = target->handleEvent(e);
            captured_ = nullptr;  // release only after delivery
            return consumed;
        }
        case UiEvent::KeyDown:
            if (e.keycode == UiKey::Tab) {
                moveFocus(e.shift ? -1 : +1);
                return true;
            }
            [[fallthrough]];
        case UiEvent::TextChar:
            if (focused_) return focused_->handleEvent(e);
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
