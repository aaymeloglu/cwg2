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

private:
    void layout(AppContext&);  // lazy, on first render

    std::string message_;
    std::vector<std::string> lines_;
    WidgetGroup widgets_;
    Rect panel_{};
    bool laidOut_ = false;
    bool dismissed_ = false;
};

}  // namespace cwg2
