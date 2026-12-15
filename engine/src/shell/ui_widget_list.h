#pragma once

// The original's ui.c widget class, as the campaign end and hospital report screens use it
// (re/export/stage50-evidence/pins-s50-widgets.md, "W"; #199).

#include <vector>

#include "ui/widget.h"

namespace cwg2 {

// 00447d00: the widget hit test, inclusive on every edge (x <= px <= x+w, y <= py <= y+h), so one
// pixel wider than Rect::contains on the right and bottom (W2). It ignores the enabled flag.
bool widgetHit(const Rect& r, int px, int py);

// 004485b0(w, gap): when more than `gapMs` has passed since `lastMs`, stamps `lastMs` = `nowMs` and
// returns true (W5).
bool widgetRepeatDue(double& lastMs, double nowMs, double gapMs);

// A list of kind 0 buttons and kind 5 arrows with the original's single mouse capture (00447d60 →
// 00447eb0, W3). A left press captures the first widget hit in add order, enabled or not: the
// screen gates its commands (the WndProcs' 0x508 handlers do) and draws a disabled widget as the art
// beneath it (00448380).
// - kButton (00448400, W4): pressed while held over it; posts its command on the button-up inside.
// - kArrow (004484d0, W5): posts on the press, then once more per update() while held whenever more
//   than 31 ms has passed since its last repeat, wherever the pointer is. Its timer starts at "never"
//   and the press does not stamp it, so the first update after a press repeats at once.
// Each call returns the command it posted, or kNone; no call posts more than one.
class UiWidgetList {
public:
    enum class Kind { kButton, kArrow };
    static constexpr int kNone = -1;
    static constexpr double kArrowRepeatMs = 0x1f;  // 004485b0(w, 0x1f) at 44855f

    // Adds a widget at `rect` posting `command`, drawn with sprite `firstSprite` (+1 while pressed).
    // Returns its index.
    int add(Kind kind, const Rect& rect, int command, int firstSprite);

    // A left mouse event; right-button events are not the widgets' (00447d60 takes 0x201/0x202 only).
    int handleEvent(const UiEvent& e);
    // Kind 1 (00448660) and kind 4 (00448e80) require a release on the captured mask.
    int capturedMask() const { return maskedCommand_; }
    int handleMaskedEvent(const UiEvent& e, int hitCommand);
    // One frame: the clock advances by `dtSeconds`, then main_IdleTick's 0x505 (004480c0) goes to the
    // captured widget at the last pointer position.
    int update(double dtSeconds);

    const Rect& rect(int i) const { return widgets_[static_cast<size_t>(i)].rect; }
    bool pressed(int i) const { return widgets_[static_cast<size_t>(i)].pressed; }  // +0x24
    // 00448210: the sprite an enabled widget draws, its first plus +0x24.
    int sprite(int i) const { return widgets_[static_cast<size_t>(i)].firstSprite + (pressed(i) ? 1 : 0); }
    bool captured() const { return captured_ != kNone || maskedCommand_ != kNone; }

private:
    struct Entry {
        Kind kind;
        Rect rect;
        int command;
        int firstSprite;
        bool pressed = false;        // +0x24
        double lastRepeatMs = -1e9;  // +0x2c, zero at creation: timeGetTime() is far past it
    };
    int idle();  // 0x505 to the captured widget

    std::vector<Entry> widgets_;
    int maskedCommand_ = kNone;
    int captured_ = kNone;  // [0x5024d8]
    int mouseX_ = 0, mouseY_ = 0;  // the cached pointer [0x5f3e14], [0x5f3e18]
    double nowMs_ = 0;
    bool idledSincePress_ = false;
};

}  // namespace cwg2
