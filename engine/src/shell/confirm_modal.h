#pragma once

#include <string>
#include <vector>

#include "shell/screen.h"
#include "ui/widget.h"

namespace cwg2 {

// A modal Yes/No confirmation box -- the same centered, word-wrapped, event-
// swallowing panel as NoticeBox (shell/notice.h), but with two buttons and a
// distinct confirmed()/dismissed() answer. state_ProcessMenuCommand's own
// Exit/New handlers (menu.md) gate on a confirm modal (FUN_00483e50) before
// abandoning the battle; BattleScreen's menu bar drives this one for those two
// items. Enter/Y confirm, Escape/N cancel; both dismiss.
//
// Layout is deferred to the first render (it needs a FontAtlas), exactly like
// NoticeBox, so the box can be constructed and driven through its keys with no
// fonts installed.
class ConfirmModal {
public:
    explicit ConfirmModal(std::string message);

    void handleEvent(AppContext&, const UiEvent&);
    void render(AppContext&, IndexedFramebuffer&);
    bool dismissed() const { return dismissed_; }
    // Meaningful only once dismissed(): true if the user chose Yes.
    bool confirmed() const { return confirmed_; }
    // The prompt text, for test/dev inspection (the caller picks the string).
    const std::string& message() const { return message_; }

    // Wood-styled chrome, per the battle screen's own modal look (WoodStyle,
    // same seam NoticeBox::setStyle exposes). Borrowed pointer; caller keeps it
    // alive at least as long as this modal.
    void setStyle(const WidgetStyle* style, uint8_t bodyInk) {
        styleOverride_ = style;
        bodyInk_ = bodyInk;
    }

private:
    void layout(AppContext&);
    const WidgetStyle& activeStyle(AppContext& ctx) const;
    void choose(bool yes);

    std::string message_;
    std::vector<std::string> lines_;
    WidgetGroup widgets_;
    Rect panel_{};
    bool laidOut_ = false;
    bool dismissed_ = false;
    bool confirmed_ = false;
    const WidgetStyle* styleOverride_ = nullptr;
    uint8_t bodyInk_ = 0;
};

}  // namespace cwg2
