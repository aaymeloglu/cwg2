#include "shell/confirm_modal.h"

#include <memory>

#include "ui/button.h"
#include "ui/font_atlas.h"

namespace cwg2 {

namespace {
constexpr int kPad = 16;  // panel interior margin, shared by layout() and render()
int linePitch(const FontAtlas& font) { return font.height() + 2; }
}  // namespace

ConfirmModal::ConfirmModal(std::string message) : message_(std::move(message)) {}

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

    constexpr int kPanelW = 360;
    const int textW = kPanelW - 2 * kPad;
    lines_.clear();
    std::string line, word;
    auto flushWord = [&]() {
        if (word.empty()) return;
        std::string candidate = line.empty() ? word : line + " " + word;
        if (font.textWidth(candidate) > textW && !line.empty()) {
            lines_.push_back(line);
            line = word;
        } else {
            line = candidate;
        }
        word.clear();
    };
    for (char c : message_) {
        if (c == '\n') { flushWord(); lines_.push_back(line); line.clear(); }
        else if (c == ' ') flushWord();
        else word.push_back(c);
    }
    flushWord();
    if (!line.empty() || lines_.empty()) lines_.push_back(line);

    const int lineH = linePitch(font);
    constexpr int kBtnW = 72, kBtnH = 22, kGap = 12, kBtnGap = 16;
    const int bodyH = static_cast<int>(lines_.size()) * lineH;
    const int panelH = kPad + bodyH + kGap + kBtnH + kPad;
    panel_ = {(IndexedFramebuffer::kWidth - kPanelW) / 2,
              (IndexedFramebuffer::kHeight - panelH) / 2, kPanelW, panelH};

    const int by = panel_.y + panel_.h - kPad - kBtnH;
    const int pairW = 2 * kBtnW + kBtnGap;
    const int leftX = panel_.x + (kPanelW - pairW) / 2;
    Rect yes{leftX, by, kBtnW, kBtnH};
    Rect no{leftX + kBtnW + kBtnGap, by, kBtnW, kBtnH};
    auto* yesBtn = widgets_.add(std::make_unique<Button>(yes, "Yes", [this]() { choose(true); }));
    widgets_.add(std::make_unique<Button>(no, "No", [this]() { choose(false); }));
    widgets_.setFocus(yesBtn);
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
