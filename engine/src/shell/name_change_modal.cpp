#include "shell/name_change_modal.h"

#include <memory>
#include <utility>

#include "battle/battle_names.h"
#include "ui/button.h"
#include "ui/dialog_units.h"
#include "ui/font_atlas.h"

namespace cwg2 {
namespace {

// RT_DIALOG 124, scaled for the battle menu font.
constexpr DialogUnits kUnits{10, 16};
Rect control(int x, int y, int w = 0, int h = 0) {
    Rect r = kUnits.toPixels(x, y, w, h);
    r.x += (IndexedFramebuffer::kWidth - kUnits.toPixelsX(186)) / 2;
    r.y += (IndexedFramebuffer::kHeight - kUnits.toPixelsY(71)) / 2;
    return r;
}

}  // namespace

NameChangeModal::NameChangeModal(std::string initial) {
    field_ = widgets_.add(std::make_unique<EditBox>(control(63, 28, 107, 14)));
    field_->setText(std::move(initial));
    widgets_.add(std::make_unique<Button>(control(141, 49, 37, 15), "Confirm", [this] { choose(true); }));
    widgets_.add(std::make_unique<Button>(control(97, 49, 37, 15), "Cancel", [this] { choose(false); }));
    // 47bbe0 handles the title bar close command like Cancel.
    widgets_.add(std::make_unique<Button>(control(174, 2, 10, 10), "X", [this] { choose(false); }));
    widgets_.setFocus(field_);
}

void NameChangeModal::choose(bool confirm) {
    confirmed_ = confirm;
    dismissed_ = true;
}

void NameChangeModal::handleEvent(const UiEvent& e) {
    if (dismissed_) return;
    // 47bbe0 sets a typing limit. An existing longer name can still be
    // confirmed or shortened one character at a time.
    if (e.type == UiEvent::TextChar && text().size() >= kNameEditLimit) return;
    if (e.type == UiEvent::KeyDown && e.keycode == UiKey::Escape) {
        if (!e.isRepeat) choose(false);
        return;
    }
    if (!widgets_.handleEvent(e) && e.type == UiEvent::KeyDown && e.keycode == UiKey::Enter && !e.isRepeat)
        choose(true);
}

void NameChangeModal::render(AppContext& ctx, IndexedFramebuffer& fb, const WidgetStyle& style, uint8_t ink) const {
    if (!ctx.menuFont) return;
    style.drawPanel(fb, control(0, 0, 186, 71));
    const auto label = [&](Rect pos, const char* text) {
        ctx.menuFont->drawText(fb, pos.x, pos.y, text, ink);
    };
    label(control(5, 3), "Name Change");
    label(control(13, 14), "Enter new name:");
    label(control(24, 30), "Name");
    widgets_.render(fb, style, *ctx.menuFont);
}

}  // namespace cwg2
