#pragma once

#include <string>
#include <vector>

#include "shell/screen.h"
#include "ui/widget.h"

namespace cwg2 {

// The in-engine modal message box (the shell's error/boundary dialog — spec
// Error handling). A centered panel with a word-wrapped message and one OK
// button. While it lives it is modal: ScreenManager routes every event here and
// nothing reaches the screen beneath. OK (click), Enter, Space, and Escape all
// dismiss it.
//
// Layout is deferred to the FIRST render (it needs a FontAtlas to wrap text and
// place the button), so a NoticeBox can be constructed and driven through its
// dismiss keys with no fonts installed — which is exactly what the ScreenManager
// tests do. Event handling never depends on layout.
class NoticeBox {
public:
    explicit NoticeBox(std::string message);

    // Always "consumes": a notice swallows every event while open. Mouse events
    // reach the OK button only once laid out; Enter/Space/Escape dismiss even
    // before the first render.
    void handleEvent(AppContext&, const UiEvent&);
    void render(AppContext&, IndexedFramebuffer&);
    bool dismissed() const { return dismissed_; }

    // Opts THIS instance into a non-default look (Stage 5 Task 13 fidelity
    // fix: the battle turn-open modal is a wood-styled dialog in the
    // original, not Win95's plain gray -- see wood_style.h's own citation).
    // Per-instance, not global: every other NoticeBox call site (the shell's
    // generic error/boundary dialogs) leaves this unset and keeps drawing
    // through ctx.style as before. `bodyInk` is separate from `style`'s own
    // textColor() because the real dialog uses two DIFFERENT inks for its
    // two text roles (message body vs. button label) and WidgetStyle only
    // exposes one textColor(), which the button widget itself reads -- see
    // WoodStyle::bodyTextInk()'s own citation. `style` is borrowed, not
    // owned: the caller (BattleScreen) must keep it alive at least as long as
    // this NoticeBox, the same lifetime contract AppContext::style itself
    // already has with every other screen.
    void setStyle(const WidgetStyle* style, uint8_t bodyInk) {
        styleOverride_ = style;
        bodyInk_ = bodyInk;
    }

private:
    void layout(AppContext&);  // lazy, on first render
    const WidgetStyle& activeStyle(AppContext& ctx) const;

    std::string message_;
    std::vector<std::string> lines_;
    WidgetGroup widgets_;
    Rect panel_{};
    bool laidOut_ = false;
    bool dismissed_ = false;
    const WidgetStyle* styleOverride_ = nullptr;
    uint8_t bodyInk_ = 0;
};

}  // namespace cwg2
