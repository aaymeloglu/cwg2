#pragma once

#include <string>
#include <vector>

#include "shell/screen.h"
#include "ui/widget.h"

namespace cwg2 {

// A modal two-button confirmation box -- the same centered, word-wrapped,
// event-swallowing panel as NoticeBox (shell/notice.h), but with two buttons
// and a distinct confirmed()/dismissed() answer. state_ProcessMenuCommand's
// own Exit/New handlers (menu.md) gate on a confirm modal (FUN_00483e50)
// before abandoning the battle; BattleScreen's menu bar drives this one for
// those two items, with the default "No"/"Yes" labels. Enter/Y confirm,
// Escape/N cancel; both dismiss.
//
// Custom labels (Wave 5 Task M): the combat-choice modal (battle_screen's
// own stackChoiceModal_) reuses this SAME component -- two FORCED-CHOICE
// buttons, no cancel -- with its own pinned string_16 button text instead of
// "No"/"Yes" (constructor's own `leftLabel`/`rightLabel`, defaulted so every
// pre-existing caller is unaffected). confirmed()==false is always the LEFT
// button, true the RIGHT -- unchanged regardless of label text, so a caller
// maps confirmed() to its own domain enum at the dismiss site.
//
// Layout is deferred to the first render (it needs a FontAtlas), exactly like
// NoticeBox, so the box can be constructed and driven through its keys with no
// fonts installed.
class ConfirmModal {
public:
    explicit ConfirmModal(std::string message, std::string leftLabel = "No", std::string rightLabel = "Yes");

    void handleEvent(AppContext&, const UiEvent&);
    void render(AppContext&, IndexedFramebuffer&);
    bool dismissed() const { return dismissed_; }
    // Meaningful only once dismissed(): true if the user chose Yes.
    bool confirmed() const { return confirmed_; }
    // The prompt text, for test/dev inspection (the caller picks the string).
    const std::string& message() const { return message_; }
    // Button labels, for test/dev inspection (Wave 5 Task M) -- "No"/"Yes"
    // for every pre-existing caller, the custom pair otherwise.
    const std::string& leftLabel() const { return leftLabel_; }
    const std::string& rightLabel() const { return rightLabel_; }

    // Wood-styled chrome, per the battle screen's own modal look (WoodStyle,
    // same seam NoticeBox::setStyle exposes). Borrowed pointer; caller keeps it
    // alive at least as long as this modal.
    void setStyle(const WidgetStyle* style, uint8_t bodyInk) {
        styleOverride_ = style;
        bodyInk_ = bodyInk;
    }
    // Stage 42: a wider panel for a long prompt that carries its own line breaks (the Armory's
    // 26-line tips text, string 721; pins-armory-screen.md §5.1). The default is 360 px. Set before
    // the first render.
    void setPanelWidth(int width) { minPanelW_ = width; }
    // The laid-out panel (empty before the first render), for tests.
    Rect panelRect() const { return panel_; }
    size_t lineCount() const { return lines_.size(); }

private:
    void layout(AppContext&);
    const WidgetStyle& activeStyle(AppContext& ctx) const;
    void choose(bool yes);

    std::string message_;
    std::string leftLabel_;
    std::string rightLabel_;
    std::vector<std::string> lines_;
    WidgetGroup widgets_;
    Rect panel_{};
    bool laidOut_ = false;
    bool dismissed_ = false;
    bool confirmed_ = false;
    const WidgetStyle* styleOverride_ = nullptr;
    uint8_t bodyInk_ = 0;
    int minPanelW_ = 360;
};

}  // namespace cwg2
