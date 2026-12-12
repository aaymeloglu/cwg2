#pragma once

#include <memory>
#include <vector>

#include "platform/framebuffer.h"

namespace cwg2 {

class WidgetStyle;
class FontAtlas;

struct Rect {
    int x = 0, y = 0, w = 0, h = 0;
    bool contains(int px, int py) const {
        return px >= x && px < x + w && py >= y && py < y + h;
    }
};

// The rect at which an srcW x srcH image should be drawn to sit centered inside
// `box`, scaled DOWN (never up) to fit with aspect preserved. An image already
// no larger than `box` on both axes keeps its native size (small stays small);
// one that exceeds `box` shrinks by the tighter of the two axis ratios so it
// fits without overflowing. Used for the scenario-select .OVW preview -- see
// scenario_select_screen.cpp for the grounding. Pure geometry (no drawing) so
// it unit-tests directly.
Rect fitRectDownscale(int srcW, int srcH, const Rect& box);

// Keyboard keys the shell cares about — decoupled from SDL keycodes; the app
// loop translates. Extend only when a widget needs a key.
// `Ctrl`: a letter pressed with Ctrl or Cmd held, the letter (uppercase) in
// UiEvent::ch — the original's FCONTROL accelerators (table 107, e.g. Ctrl+T
// End Turn, Ctrl+W Weapon Purchase; #219). main.cpp's mapKey produces it only
// with the modifier held; a bare letter flows through SDL_TEXTINPUT as
// UiEvent::TextChar like any other printable key.
enum class UiKey {
    None, Tab, Enter, Escape, Space, Left, Right, Up, Down,
    Home, End, PageUp, PageDown, Backspace, Delete, Char, Ctrl,
    F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12,
    CtrlF2, CtrlF3, CtrlF4, CtrlF5, CtrlF6, CtrlF7,
};

struct UiEvent {
    enum Type { MouseMove, MouseDown, MouseUp, MouseWheel, KeyDown, TextChar } type;
    int x = 0, y = 0;          // mouse events: framebuffer coordinates
    // KeyDown key. Named `keycode` (not `key`) because the `key()` factory
    // below shares the struct — a member and member function can't share a
    // name in C++.
    UiKey keycode = UiKey::None;
    bool shift = false;
    bool isDouble = false;     // MouseDown: double-click (SDL clicks>=2)
    bool isRepeat = false;     // KeyDown: SDL key auto-repeat (held key)
    char ch = 0;               // TextChar: printable ASCII; KeyDown Ctrl: the uppercase letter
    // MouseWheel notches along the vertical axis: SDL's wheel.y, +up / -down.
    // Carried on (x,y) = the cursor position at the time (SDL wheel events have
    // no position of their own; the app loop fills it from the mouse state) so a
    // WidgetGroup can route the wheel to the widget under the cursor.
    int wheel = 0;
    // MouseDown/MouseUp: true for the right button, false for the left (the
    // default, so the 2-argument factories make a left press or release).
    // These are the only two buttons the shell sees: main.cpp drops the
    // others (mouseButtonEvent, input_util.h). Battle selection is the right
    // press (battlefield.md "Selection model"); the widget layer acts on the
    // left pair only (00447d60's 0x201/0x202), so WidgetGroup::handleEvent
    // passes a right press and release to the screen (see its own comment).
    bool rightButton = false;

    static UiEvent mouseMove(int x, int y) { return {MouseMove, x, y}; }
    static UiEvent mouseDown(int x, int y) { return {MouseDown, x, y}; }
    // Right-button overload (kept separate from a default argument so every
    // existing 2-arg call site stays an unambiguous left-click).
    static UiEvent mouseDown(int x, int y, bool right) {
        UiEvent e{MouseDown, x, y};
        e.rightButton = right;
        return e;
    }
    static UiEvent mouseUp(int x, int y) { return {MouseUp, x, y}; }
    static UiEvent mouseUp(int x, int y, bool right) {
        UiEvent e{MouseUp, x, y};
        e.rightButton = right;
        return e;
    }
    static UiEvent mouseWheel(int x, int y, int wheel) {
        UiEvent e{MouseWheel, x, y};
        e.wheel = wheel;
        return e;
    }
    static UiEvent key(UiKey k, bool shift = false, bool isRepeat = false) {
        UiEvent e{KeyDown};
        e.keycode = k;
        e.shift = shift;
        e.isRepeat = isRepeat;
        return e;
    }
    static UiEvent text(char c) { UiEvent e{TextChar}; e.ch = c; return e; }
    // Ctrl/Cmd + `letter` (uppercase A-Z).
    static UiEvent ctrl(char letter, bool isRepeat = false) {
        UiEvent e = key(UiKey::Ctrl, false, isRepeat);
        e.ch = letter;
        return e;
    }
};

class Widget {
public:
    virtual ~Widget() = default;
    Rect bounds;
    int id = 0;                // control id from the dialog template, or 0
    bool enabled = true, visible = true, focused = false;

    virtual void render(IndexedFramebuffer&, const WidgetStyle&,
                        const FontAtlas&) const = 0;
    virtual bool handleEvent(const UiEvent&) { return false; }
    // Whether Tab traversal and mouse-down may land focus here. Overrides MUST
    // gate on `enabled && visible` (as the base case implicitly does by
    // returning false): moveFocus trusts focusable() alone and never re-checks
    // enabled/visible, so a widget returning a plain `true` would let Tab focus
    // a disabled or hidden control.
    virtual bool focusable() const { return false; }
    // While true, the widget has drawn a transient overlay (e.g. an open combo
    // dropdown) and the owning WidgetGroup routes EVERY event to it first until
    // it goes false again — a modal capture. The group polls this after each
    // dispatch, so a widget opens its overlay in handleEvent and simply reports
    // isModal()==true; no back-pointer to the group is needed. Default: never
    // modal.
    virtual bool isModal() const { return false; }
};

// Owns widgets; dispatches events (hit-test + capture + focus) and renders
// in add-order (later = on top). Mouse capture follows Win32 SetCapture
// semantics: once a widget captures on MouseDown, later MouseMove/MouseUp route
// to it via captured_ without re-checking visible/enabled, so capture survives
// the captured widget being hidden or disabled mid-drag (it is cleared on
// MouseUp).
//
// Right-button MouseDown is NOT dispatched to widgets at all (Stage 5 Task
// 12): every widget built so far is a left-click control, and the battle
// screen's own right-click selection (battlefield.md) needs the event
// untouched by focus/capture side effects -- see handleEvent's MouseDown
// case. A modal widget's own capture (isModal()) is unaffected: it still
// sees a right-click like any other event once open, matching "the modal
// swallows every event while open".
class WidgetGroup {
public:
    template <typename W>
    W* add(std::unique_ptr<W> w) {
        W* raw = w.get();
        widgets_.push_back(std::move(w));
        return raw;
    }
    bool handleEvent(const UiEvent& e);
    void render(IndexedFramebuffer&, const WidgetStyle&, const FontAtlas&) const;
    Widget* find(int id);
    Widget* focused();
    // Sets focus directly, deliberately bypassing focusable() — this is the
    // programmatic default-focus path (a screen focusing its initial control),
    // so the caller owns eligibility. Tab traversal, which does honor
    // focusable(), goes through moveFocus instead. Pass nullptr to clear focus.
    void setFocus(Widget* w);

private:
    // Topmost visible+enabled widget containing the point, or null. Searches
    // in reverse add-order so the last-added (on top) widget wins overlaps.
    Widget* hitTest(int x, int y) const;
    void moveFocus(int direction);
    std::vector<std::unique_ptr<Widget>> widgets_;
    Widget* focused_ = nullptr;
    Widget* captured_ = nullptr;
    // Set when a dispatched widget reports isModal(); while non-null every event
    // routes here first and normal hit-testing/capture is bypassed. Cleared the
    // moment the widget stops being modal. See Widget::isModal.
    Widget* modal_ = nullptr;
};

}  // namespace cwg2
