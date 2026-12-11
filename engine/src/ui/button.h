#pragma once

#include <functional>
#include <string>

#include "ui/widget.h"

namespace cwg2 {

// Push button: raised face, centered label, fires onClick on a completed
// down+up inside its bounds or on Space/Enter while focused. Disabled buttons
// never fire and never take focus.
class Button : public Widget {
public:
    Button(Rect r, std::string label, std::function<void()> onClick);
    bool focusable() const override { return enabled && visible; }
    bool handleEvent(const UiEvent&) override;
    void render(IndexedFramebuffer&, const WidgetStyle&,
                const FontAtlas&) const override;
    bool pressed() const { return pressed_; }
    // Draws the pressed face whatever the mouse does: an owner's press flash (ResupplyModal's OK).
    void setHeld(bool held) { held_ = held; }

private:
    std::string label_;
    std::function<void()> onClick_;
    bool pressed_ = false;
    bool held_ = false;
};

}  // namespace cwg2
