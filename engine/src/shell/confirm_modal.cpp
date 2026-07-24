#include "shell/confirm_modal.h"

#include <algorithm>
#include <memory>

#include "ui/button.h"
#include "ui/font_atlas.h"

namespace cwg2 {

namespace {
constexpr int kPad = 16;  // panel interior margin, shared by layout() and render()
int linePitch(const FontAtlas& font) { return font.height() + 2; }
}  // namespace

ConfirmModal::ConfirmModal(std::string message, std::string leftLabel, std::string rightLabel)
    : message_(std::move(message)), leftLabel_(std::move(leftLabel)), rightLabel_(std::move(rightLabel)) {}

void ConfirmModal::choose(bool yes) {
    confirmed_ = yes;
    dismissed_ = true;
}

void ConfirmModal::handleEvent(AppContext& ctx, const UiEvent& e) {
    if (e.type == UiEvent::KeyDown) {
        // Discrete action: ignore auto-repeat so the opening keypress can't
        // repeat straight through the box.
        if (!e.isRepeat) {
            if (e.keycode == UiKey::Enter) choose(true);
            else if (e.keycode == UiKey::Escape) choose(false);
        }
        return;  // swallow all keys
    }
    if (laidOut_) widgets_.handleEvent(e);
    (void)ctx;
}

void ConfirmModal::layout(AppContext& ctx) {
    laidOut_ = true;
    const FontAtlas& font = *ctx.menuFont;

    constexpr int kMinPanelW = 360;
    const int lineH = linePitch(font);
    constexpr int kMinBtnW = 72, kBtnH = 22, kGap = 12, kBtnGap = 16, kBtnTextPad = 12;
    // Wave 5 Task M: custom labels (e.g. "Just Artillery") can run longer
    // than "No"/"Yes" -- button width grows to fit either label (both
    // buttons share one width, matching the original's own uniform-width
    // button pair), and the panel widens to fit the pair if that would
    // otherwise overflow it. Every pre-existing "No"/"Yes" caller keeps the
    // exact prior 72px/360px geometry (both labels comfortably under the
    // kMinBtnW floor).
    const int btnW = std::max({kMinBtnW, font.textWidth(leftLabel_) + kBtnTextPad,
                               font.textWidth(rightLabel_) + kBtnTextPad});
    const int pairW = 2 * btnW + kBtnGap;
    const int panelW = std::max(kMinPanelW, pairW + 2 * kPad);
    const int textW = panelW - 2 * kPad;
    lines_ = wrapText(font, message_, textW);  // shared helper, font_atlas.h

    const int bodyH = static_cast<int>(lines_.size()) * lineH;
    const int panelH = kPad + bodyH + kGap + kBtnH + kPad;
    panel_ = {(IndexedFramebuffer::kWidth - panelW) / 2, (IndexedFramebuffer::kHeight - panelH) / 2, panelW,
             panelH};

    const int by = panel_.y + panel_.h - kPad - kBtnH;
    const int leftX = panel_.x + (panelW - pairW) / 2;
    // Oracle-pinned button order (live original, T15): the LEFT button is
    // the "No"-position answer (confirmed()==false), RIGHT is "Yes"
    // (confirmed()==true) -- the reverse of a naive Yes-first layout.
    Rect leftRect{leftX, by, btnW, kBtnH};
    Rect rightRect{leftX + btnW + kBtnGap, by, btnW, kBtnH};
    widgets_.add(std::make_unique<Button>(leftRect, leftLabel_, [this]() { choose(false); }));
    auto* rightBtn = widgets_.add(std::make_unique<Button>(rightRect, rightLabel_, [this]() { choose(true); }));
    widgets_.setFocus(rightBtn);
}

const WidgetStyle& ConfirmModal::activeStyle(AppContext& ctx) const {
    return styleOverride_ ? *styleOverride_ : static_cast<const WidgetStyle&>(ctx.style);
}

void ConfirmModal::render(AppContext& ctx, IndexedFramebuffer& fb) {
    if (!ctx.menuFont) return;
    if (!laidOut_) layout(ctx);

    const WidgetStyle& style = activeStyle(ctx);
    style.drawPanel(fb, panel_);
    const FontAtlas& font = *ctx.menuFont;
    const int lineH = linePitch(font);
    const uint8_t ink = styleOverride_ ? bodyInk_ : style.textColor(true);
    int ty = panel_.y + kPad;
    for (const auto& l : lines_) {
        font.drawText(fb, panel_.x + kPad, ty, l, ink);
        ty += lineH;
    }
    widgets_.render(fb, style, font);
}

}  // namespace cwg2
