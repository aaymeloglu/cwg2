#pragma once

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "rules/orders.h"
#include "shell/screen.h"
#include "shell/button_press_flash.h"
#include "ui/radiogroup.h"
#include "ui/widget.h"

namespace cwg2 {

class Button;

// The resupply ladder's shared modal (Stage 6 Task 8.5): a radio-choice
// dialog reproducing gameplay.md's `36-resupply-modal.png`/`48-…png` --
// "Supply Points Available = <pool>" / a prompt line ("Enter amount to
// resupply:" for the per-unit rest order, "Enter amount to resupply all
// units that did not move this turn" for the end-turn bulk pass -- the SAME
// widget, per this task's own brief ("same ladder widget, build it once"),
// parameterized by `prompt`) / five radio rows ("Over Supply - Full Supply
// required" / "Full Supply - 157" / "Half Supply - 0" / ...) / a gold OK
// button. Modal like NoticeBox (shell/notice.h): swallows every event while
// open, ENTER/Space/click-OK confirm after the OK's press flash, ESCAPE
// cancels (NoticeBox has no cancel path since its only action is
// dismissal; this widget adds one because
// picking a supply tier is a real choice the player can back out of, unlike
// an acknowledgement box).
//
// Layout is deferred to the first render (needs a FontAtlas), same
// lazy-layout contract NoticeBox already establishes -- constructible and
// key-drivable before any render.
class ResupplyModal {
public:
    // `options` in kOver..kNo order (rules/orders.h's own SupplyTierOption
    // array shape, straight from resupplyLadder/aggregateResupplyLadder --
    // this widget is pure presentation, it computes nothing itself).
    ResupplyModal(int poolAvailable, std::string prompt, std::array<SupplyTierOption, 5> options);

    void handleEvent(AppContext&, const UiEvent&);
    void render(AppContext&, IndexedFramebuffer&);
    bool dismissed() const { return dismissed_; }
    // False when Escape cancelled -- the caller must not apply any order in
    // that case. True after OK (click, Enter, or Space) once its flash ends.
    bool confirmed() const { return confirmed_; }

    // The OK press (#280): 004bc930 / 004bde40 call audio_PlayButtonFeedback (00485090) for OK 0x367,
    // so a click, Enter or Space plays Butpress, shows the pressed OK for 60 ms and the normal OK for
    // 60 ms, then confirms. Input that arrives meanwhile is held. The owner plays the sound
    // (`setPressSound`) and ticks the flash: advanceOkPress returns, once it has confirmed, the input
    // held during it, for the owner to handle after closing the modal.
    static constexpr int kOkButtonId = 0x367;  // the OK's control id in 004bc930 / 004bde40
    void setPressSound(std::function<void()> sound) { pressSound_ = std::move(sound); }
    bool okPressActive() const { return okPress_.active(); }
    bool okPressedShowing() const { return okPress_.pressedShowing(); }
    std::optional<std::vector<UiEvent>> advanceOkPress(AppContext&, double dtSeconds);
    SupplyTier selectedTier() const { return options_[size_t(selectedIndex_)].tier; }

    // --- Dev/test seam --- forces the selection to `tier` (SupplyTier's own
    // declaration order IS its row index, kOver=0..kNo=4 -- orders.h's own
    // array-order citation), valid before OR after layout: main.cpp's
    // --resupply dev flag has no pixel coordinates to click a radio row
    // with, so this is the headless equivalent of a player clicking it.
    void selectTier(SupplyTier tier);

    // --- Test seam --- the Nth radio row's screen rect, valid only after
    // the first render() has run layout() (empty Rect{} before that,
    // matching Rect's own default-constructed shape) -- lets a test click a
    // specific tier without duplicating this file's own layout arithmetic.
    Rect optionRect(int index) const;
    // --- Test seam --- the OK button's own screen rect, same post-layout
    // validity contract as optionRect().
    Rect okButtonRect() const { return okRect_; }
    // --- Test seam --- the panel's own screen rect, same post-layout
    // validity contract as optionRect()/okButtonRect().
    Rect panelRect() const { return panel_; }

    // Same per-instance style override NoticeBox::setStyle documents (wood-
    // styled, matching the original's own dialog look) -- borrowed pointer,
    // caller keeps it alive at least as long as this modal.
    void setStyle(const WidgetStyle* style, uint8_t bodyInk) {
        styleOverride_ = style;
        bodyInk_ = bodyInk;
    }

private:
    void layout(AppContext&);
    const WidgetStyle& activeStyle(AppContext& ctx) const;
    void confirm();
    void pressOk();

    int poolAvailable_ = 0;
    std::string prompt_;
    std::array<SupplyTierOption, 5> options_;

    WidgetGroup widgets_;
    Rect panel_{};
    std::array<Rect, 5> optionRects_{};  // populated by layout(); optionRect()'s own backing store
    Rect okRect_{};                       // populated by layout(); okButtonRect()'s own backing store
    RadioGroup* radios_ = nullptr;        // owned by widgets_; selectTier()'s own backing handle
    Button* ok_ = nullptr;                // owned by widgets_; drawn pressed during the flash
    ButtonPressFlash okPress_;
    std::function<void()> pressSound_;
    int selectedIndex_ = 1;  // defaults to Full -- resupplyLadder's own
                             // citation: Full is available whenever the
                             // unit isn't already at capacity, the common
                             // case; Over is the only ever-unavailable rung.
    bool laidOut_ = false;
    bool dismissed_ = false;
    bool confirmed_ = false;
    const WidgetStyle* styleOverride_ = nullptr;
    uint8_t bodyInk_ = 0;
};

}  // namespace cwg2
