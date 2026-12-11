#include "shell/resupply_modal.h"

#include <memory>

#include "ui/button.h"
#include "ui/font_atlas.h"
#include "ui/radiogroup.h"

namespace cwg2 {

namespace {
constexpr int kPad = 16;
constexpr int kPanelW = 300;

// gameplay.md's own verbatim row labels ("Over Supply", "Full Supply", "Half
// Supply", "Qrtr Supply", "No Supply") -- kOver..kNo order, matching
// SupplyTierOption's own array order throughout rules/orders.h.
const char* tierName(SupplyTier t) {
    switch (t) {
        case SupplyTier::kOver: return "Over Supply";
        case SupplyTier::kFull: return "Full Supply";
        case SupplyTier::kHalf: return "Half Supply";
        case SupplyTier::kQrtr: return "Qrtr Supply";
        case SupplyTier::kNo:   return "No Supply";
    }
    return "";
}

// "Full Supply - 157" / "Over Supply - Full Supply required" -- gameplay.md
// `36-resupply-modal.png`'s own verbatim row shape.
std::string tierLabel(const SupplyTierOption& o) {
    std::string label = tierName(o.tier);
    label += " - ";
    label += o.available ? std::to_string(o.cost) : "Full Supply required";
    return label;
}

}  // namespace

ResupplyModal::ResupplyModal(int poolAvailable, std::string prompt, std::array<SupplyTierOption, 5> options)
    : poolAvailable_(poolAvailable), prompt_(std::move(prompt)), options_(options) {}

void ResupplyModal::confirm() {
    confirmed_ = true;
    dismissed_ = true;
}

void ResupplyModal::pressOk() {
    if (pressSound_) pressSound_();  // 00485090's audio_PlaySfx(3,1): Butpress
    okPress_.start(kOkButtonId, [this](AppContext&) { confirm(); });
}

std::optional<std::vector<UiEvent>> ResupplyModal::advanceOkPress(AppContext& ctx, double dtSeconds) {
    std::optional<ButtonPressFlash::Finished> done = okPress_.advance(dtSeconds);
    if (!done) return std::nullopt;
    done->effect(ctx);
    return std::move(done->queued);
}

void ResupplyModal::handleEvent(AppContext& ctx, const UiEvent& e) {
    // BattleScreen already holds input during the flash; this keeps the modal correct on its own (its tests).
    if (okPress_.active()) {
        okPress_.defer(e);
        return;
    }
    if (e.type == UiEvent::KeyDown) {
        // Same discrete-action guard NoticeBox::handleEvent documents: a
        // held key from whatever opened this modal must not immediately
        // dismiss it.
        if (e.isRepeat) return;
        if (e.keycode == UiKey::Enter || e.keycode == UiKey::Space) {
            // 004bc930 posts 0x201 with the override 0x367 (DAT_004fd2f0), so the keys flash the OK too.
            pressOk();
            return;
        }
        if (e.keycode == UiKey::Escape) {
            dismissed_ = true;  // confirmed_ stays false -- caller applies nothing
            return;
        }
    }
    if (laidOut_) widgets_.handleEvent(e);
    (void)ctx;
}

void ResupplyModal::layout(AppContext& ctx) {
    laidOut_ = true;
    const FontAtlas& font = *ctx.menuFont;
    const int textW = kPanelW - 2 * kPad;

    const std::string header = "Supply Points Available = " + std::to_string(poolAvailable_);
    const std::vector<std::string> promptLines = wrapText(font, prompt_, textW);

    const int lineH = font.height() + 2;
    constexpr int kRadioRowH = 16;
    constexpr int kGap = 10;
    constexpr int kBtnW = 72, kBtnH = 22;

    const int headerH = lineH;
    const int promptH = static_cast<int>(promptLines.size()) * lineH;
    const int ladderH = static_cast<int>(options_.size()) * kRadioRowH;
    const int panelH = kPad + headerH + kGap + promptH + kGap + ladderH + kGap + kBtnH + kPad;
    panel_ = {(IndexedFramebuffer::kWidth - kPanelW) / 2, (IndexedFramebuffer::kHeight - panelH) / 2,
             kPanelW, panelH};

    int y = panel_.y + kPad + headerH + kGap + promptH + kGap;
    auto* radios = widgets_.add(std::make_unique<RadioGroup>());
    for (size_t i = 0; i < options_.size(); ++i) {
        const Rect row{panel_.x + kPad, y, textW, kRadioRowH};
        radios->addOption(row, tierLabel(options_[i]));
        optionRects_[i] = row;
        y += kRadioRowH;
    }
    radios->setSelected(selectedIndex_);
    radios->onChange = [this](int i) { selectedIndex_ = i; };
    // The tier rows are body text, not button labels: on the wood skin they
    // must read in the gold body ink (oracle 36-resupply-modal.png shows every
    // row gold), NOT WoodStyle::textColor()'s dark-brown OK-button ink that
    // RadioGroup would otherwise pull. Plain Win95 callers leave it unset.
    if (styleOverride_) radios->setLabelInk(bodyInk_);

    okRect_ = {panel_.x + (kPanelW - kBtnW) / 2, panel_.y + panel_.h - kPad - kBtnH, kBtnW, kBtnH};
    ok_ = widgets_.add(std::make_unique<Button>(okRect_, "OK", [this]() { pressOk(); }));
    widgets_.setFocus(radios);
    radios_ = radios;
}

void ResupplyModal::selectTier(SupplyTier tier) {
    selectedIndex_ = static_cast<int>(tier);
    if (radios_) radios_->setSelected(selectedIndex_);
}

Rect ResupplyModal::optionRect(int index) const {
    if (index < 0 || size_t(index) >= optionRects_.size()) return {};
    return optionRects_[size_t(index)];
}

const WidgetStyle& ResupplyModal::activeStyle(AppContext& ctx) const {
    return styleOverride_ ? *styleOverride_ : static_cast<const WidgetStyle&>(ctx.style);
}

void ResupplyModal::render(AppContext& ctx, IndexedFramebuffer& fb) {
    if (!ctx.menuFont) return;
    if (!laidOut_) layout(ctx);

    const WidgetStyle& style = activeStyle(ctx);
    style.drawPanel(fb, panel_);
    const FontAtlas& font = *ctx.menuFont;
    const int lineH = font.height() + 2;
    const uint8_t ink = styleOverride_ ? bodyInk_ : style.textColor(true);

    int ty = panel_.y + kPad;
    font.drawText(fb, panel_.x + kPad, ty, "Supply Points Available = " + std::to_string(poolAvailable_),
                 ink);
    ty += lineH + 10;  // kGap
    const int textW = kPanelW - 2 * kPad;
    for (const std::string& line : wrapText(font, prompt_, textW)) {
        font.drawText(fb, panel_.x + kPad, ty, line, ink);
        ty += lineH;
    }

    ok_->setHeld(okPress_.pressedShowing());
    widgets_.render(fb, style, font);
}

}  // namespace cwg2
