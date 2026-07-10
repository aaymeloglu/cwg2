#include "shell/notice.h"

#include <memory>

#include "ui/button.h"
#include "ui/font_atlas.h"

namespace cwg2 {

namespace {
constexpr int kPad = 16;  // panel interior margin, shared by layout() and render()
// Vertical advance between message lines — one definition for both passes.
int linePitch(const FontAtlas& font) { return font.height() + 2; }
}  // namespace

NoticeBox::NoticeBox(std::string message) : message_(std::move(message)) {}

void NoticeBox::handleEvent(AppContext& ctx, const UiEvent& e) {
    // Dismiss keys work with or without layout — event logic never touches the
    // font. Escape/Enter/Space close the box.
    if (e.type == UiEvent::KeyDown) {
        // Dismiss is a discrete action: a held Enter/Space/Escape must not
        // dismiss-then-reopen (the key that opened the box could otherwise
        // auto-repeat straight through it). Ignore the auto-repeat.
        if (!e.isRepeat && (e.keycode == UiKey::Escape ||
                            e.keycode == UiKey::Enter || e.keycode == UiKey::Space)) {
            dismissed_ = true;
        }
        return;  // swallow all keys
    }
    // Mouse events reach the OK button only after the first render built it.
    if (laidOut_) widgets_.handleEvent(e);
    (void)ctx;
}

void NoticeBox::layout(AppContext& ctx) {
    laidOut_ = true;
    const FontAtlas& font = *ctx.menuFont;

    // Word-wrap the message into a fixed-width panel interior.
    constexpr int kPanelW = 360;
    const int textW = kPanelW - 2 * kPad;
    lines_.clear();
    std::string line;
    std::string word;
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
        if (c == '\n') {
            flushWord();
            lines_.push_back(line);
            line.clear();
        } else if (c == ' ') {
            flushWord();
        } else {
            word.push_back(c);
        }
    }
    flushWord();
    if (!line.empty() || lines_.empty()) lines_.push_back(line);

    // Size and center the panel: message lines + a gap + the OK button.
    const int lineH = linePitch(font);
    constexpr int kBtnW = 72, kBtnH = 22, kGap = 12;
    const int bodyH = static_cast<int>(lines_.size()) * lineH;
    const int panelH = kPad + bodyH + kGap + kBtnH + kPad;
    panel_ = {(IndexedFramebuffer::kWidth - kPanelW) / 2,
              (IndexedFramebuffer::kHeight - panelH) / 2, kPanelW, panelH};

    Rect ok{panel_.x + (kPanelW - kBtnW) / 2, panel_.y + panel_.h - kPad - kBtnH,
            kBtnW, kBtnH};
    auto* button = widgets_.add(std::make_unique<Button>(
        ok, "OK", [this]() { dismissed_ = true; }));
    widgets_.setFocus(button);
}

const WidgetStyle& NoticeBox::activeStyle(AppContext& ctx) const {
    return styleOverride_ ? *styleOverride_ : static_cast<const WidgetStyle&>(ctx.style);
}

void NoticeBox::render(AppContext& ctx, IndexedFramebuffer& fb) {
    if (!ctx.menuFont) return;  // cannot draw without a font (never true in-app)
    if (!laidOut_) layout(ctx);

    const WidgetStyle& style = activeStyle(ctx);
    style.drawPanel(fb, panel_);
    const FontAtlas& font = *ctx.menuFont;
    const int lineH = linePitch(font);
    // setStyle's own citation: the message body's ink is independent of
    // style.textColor() (that one belongs to the OK button's label).
    const uint8_t ink = styleOverride_ ? bodyInk_ : style.textColor(true);
    int ty = panel_.y + kPad;
    for (const auto& l : lines_) {
        font.drawText(fb, panel_.x + kPad, ty, l, ink);
        ty += lineH;
    }
    widgets_.render(fb, style, font);
}

}  // namespace cwg2
