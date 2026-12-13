#pragma once

#include "render/blit.h"
#include "shell/button_press_flash.h"
#include "ui/button.h"

namespace cwg2 {

// 004bc930 / 004bde40 and 0048fb20 use the same MOUSE01 button,
// control 0x367. The HUD owns the sheet for the lifetime of the dialog.
class BattleOk {
public:
    void setSheet(const IndexedImage* sheet) { sheet_ = sheet; }
    void setSound(std::function<void()> sound) { sound_ = std::move(sound); }
    bool active() const { return flash_.active(); }
    bool pressed() const { return flash_.pressedShowing(); }
    Rect rect() const { return rect_; }
    void layout(Rect slot) {
        rect_ = sheet_ ? Rect{slot.x + (slot.w - 35) / 2, slot.y + (slot.h - 18) / 2, 35, 18} : slot;
    }

    bool handleEvent(const UiEvent& e) {
        if (active()) {
            flash_.defer(e);
            return true;
        }
        const bool key = e.type == UiEvent::KeyDown && !e.isRepeat &&
                         (e.keycode == UiKey::Enter || e.keycode == UiKey::Space);
        if (!key && !(e.type == UiEvent::MouseDown && !e.rightButton && rect_.contains(e.x, e.y))) return false;
        if (sound_) sound_();
        flash_.start(0x367, {});  // the owning modal acts on completion
        return true;
    }

    std::optional<std::vector<UiEvent>> advance(double seconds) {
        auto done = flash_.advance(seconds);
        if (!done) return std::nullopt;
        return std::move(done->queued);
    }

    void render(IndexedFramebuffer& fb, const WidgetStyle& style, const FontAtlas& font) const {
        if (sheet_) {
            // 00453f70: 5815c7 normal and 5815cb pressed, keyed on index zero.
            blitImageRect(fb, *sheet_, pressed() ? 0x195 : 0x172, 0x89, 35, 18, rect_.x, rect_.y, true);
        } else {
            Button fallback(rect_, "OK", {});
            fallback.setHeld(pressed());
            fallback.render(fb, style, font);
        }
    }

private:
    Rect rect_{};
    const IndexedImage* sheet_ = nullptr;
    std::function<void()> sound_;
    ButtonPressFlash flash_;
};

}  // namespace cwg2
