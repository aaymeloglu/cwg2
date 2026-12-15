#pragma once

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "rules/orders.h"
#include "shell/screen.h"
#include "shell/battle_ok.h"
#include "ui/radiogroup.h"
#include "ui/widget.h"

namespace cwg2 {


// Rest and Dig In (004bc930) require a choice, initially the highest
// affordable rung. The end-turn ladder (004bde40) has its own defaults.
// Keyboard input works before the first render has laid out the rows.
class ResupplyModal {
public:
    // SupplyTierOption rows are in kOver..kNo order. Omit firstAllowed for bulk.
    ResupplyModal(int poolAvailable, std::string prompt, std::array<SupplyTierOption, 5> options,
                  std::optional<SupplyTier> firstAllowed = std::nullopt);

    void handleEvent(AppContext&, const UiEvent&);
    void render(AppContext&, IndexedFramebuffer&);
    bool dismissed() const { return dismissed_; }
    // False when Escape cancelled bulk resupply -- do not advance the turn in
    // that case. True after OK (click, Enter, or Space) once its flash ends.
    bool confirmed() const { return confirmed_; }

    // The OK press (#280): 004bc930 / 004bde40 call audio_PlayButtonFeedback (00485090) for OK 0x367,
    // so a click, Enter or Space plays Butpress, shows the pressed OK for 60 ms and the normal OK for
    // 60 ms, then confirms. Input that arrives meanwhile is held. The owner plays the sound
    // (`setPressSound`) and ticks the flash: advanceOkPress returns, once it has confirmed, the input
    // held during it, for the owner to handle after closing the modal.
    void setOkSheet(const IndexedImage* sheet) { ok_.setSheet(sheet); }
    void setPressSound(std::function<void()> sound) { ok_.setSound(std::move(sound)); }
    bool okPressActive() const { return ok_.active(); }
    bool okPressedShowing() const { return ok_.pressed(); }
    std::optional<std::vector<UiEvent>> advanceOkPress(AppContext&, double dtSeconds);
    SupplyTier selectedTier() const { return options_[size_t(selectedIndex_)].tier; }

    // Applies the same upper limit as a player selecting a radio row.
    void selectTier(SupplyTier tier);

    // --- Test seam --- the Nth radio row's screen rect, valid only after
    // the first render() has run layout() (empty Rect{} before that,
    // matching Rect's own default-constructed shape) -- lets a test click a
    // specific tier without duplicating this file's own layout arithmetic.
    Rect optionRect(int index) const;
    // --- Test seam --- the OK button's own screen rect, same post-layout
    // validity contract as optionRect().
    Rect okButtonRect() const { return ok_.rect(); }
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

    int poolAvailable_ = 0;
    std::string prompt_;
    std::array<SupplyTierOption, 5> options_;

    WidgetGroup widgets_;
    Rect panel_{};
    std::array<Rect, 5> optionRects_{};  // populated by layout(); optionRect()'s own backing store
    BattleOk ok_;
    RadioGroup* radios_ = nullptr;        // owned by widgets_; selectTier()'s own backing handle
    std::optional<SupplyTier> firstAllowed_;
    int selectedIndex_;
    bool laidOut_ = false;
    bool dismissed_ = false;
    bool confirmed_ = false;
    const WidgetStyle* styleOverride_ = nullptr;
    uint8_t bodyInk_ = 0;
};

}  // namespace cwg2
