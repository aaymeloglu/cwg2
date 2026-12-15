#include "shell/resupply_modal.h"

#include <memory>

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
std::string tierLabel(const SupplyTierOption& o, int pool, bool singleUnit) {
    std::string label = tierName(o.tier);
    label += " - ";
    if (o.limited) return label + "Limited by Enemy";
    if (!o.available) return label + "Full Supply required";
    label += std::to_string(o.cost);
    if (singleUnit && o.cost > pool) label += " lack of supply";
    return label;
}

}  // namespace

ResupplyModal::ResupplyModal(int poolAvailable, std::string prompt, std::array<SupplyTierOption, 5> options,
                             std::optional<SupplyTier> firstAllowed)
    : poolAvailable_(poolAvailable), prompt_(std::move(prompt)), options_(options),
      firstAllowed_(firstAllowed), selectedIndex_(int(firstAllowed.value_or(SupplyTier::kFull))) {}

void ResupplyModal::confirm() {
    confirmed_ = true;
    dismissed_ = true;
}

std::optional<std::vector<UiEvent>> ResupplyModal::advanceOkPress(AppContext&, double dtSeconds) {
    auto held = ok_.advance(dtSeconds);
    if (held) confirm();
    return held;
}

void ResupplyModal::handleEvent(AppContext&, const UiEvent& e) {
    if (ok_.handleEvent(e)) return;
    if (e.type == UiEvent::KeyDown) {
        if (firstAllowed_) {
            // 004bd382: Up/Down and Shift+Tab/Tab send the neighboring
            // row through the click handler. Escape has no command.
            const bool up = e.keycode == UiKey::Up || (e.keycode == UiKey::Tab && e.shift);
            const bool down = e.keycode == UiKey::Down || (e.keycode == UiKey::Tab && !e.shift);
            if (up && selectedIndex_ > 0) selectTier(SupplyTier(selectedIndex_ - 1));
            if (down && selectedIndex_ < int(SupplyTier::kNo)) selectTier(SupplyTier(selectedIndex_ + 1));
            return;
        }
        if (e.isRepeat) return;
        if (e.keycode == UiKey::Escape) {
            dismissed_ = true;
            return;
        }
    }
    if (laidOut_) widgets_.handleEvent(e);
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
        radios->addOption(row, tierLabel(options_[i], poolAvailable_, firstAllowed_.has_value()));
        optionRects_[i] = row;
        y += kRadioRowH;
    }
    radios->setSelected(selectedIndex_);
    radios->onChange = [this](int i) { selectTier(SupplyTier(i)); };
    // The tier rows are body text, not button labels: on the wood skin they
    // must read in the gold body ink (oracle 36-resupply-modal.png shows every
    // row gold), NOT WoodStyle::textColor()'s dark-brown OK-button ink that
    // RadioGroup would otherwise pull. Plain Win95 callers leave it unset.
    if (styleOverride_) radios->setLabelInk(bodyInk_);

    ok_.layout({panel_.x + (kPanelW - kBtnW) / 2, panel_.y + panel_.h - kPad - kBtnH, kBtnW, kBtnH});
    widgets_.setFocus(radios);
    radios_ = radios;
}

void ResupplyModal::selectTier(SupplyTier tier) {
    // 004bd50c: a blocked click leaves the previous selection intact.
    if (!firstAllowed_ || tier >= *firstAllowed_) selectedIndex_ = int(tier);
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

    widgets_.render(fb, style, font);
    ok_.render(fb, style, font);
}

}  // namespace cwg2
