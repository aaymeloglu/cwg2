#pragma once

#include <functional>
#include <string>

#include "ui/widget.h"

namespace cwg2 {

// Labelled on/off toggle. Follows Button's click pattern (a completed down+up
// inside bounds toggles) plus Space while focused. Per style.h, drawCheckbox
// gets only the glyph box; this widget draws its own label beside it and
// hit-tests the whole bounds (label included). onChange fires with the new
// state on every toggle.
class Checkbox : public Widget {
public:
    Checkbox(Rect r, std::string label);

    bool checked() const { return checked_; }
    void setChecked(bool c) { checked_ = c; }   // silent

    std::function<void(bool)> onChange;

    bool focusable() const override { return enabled && visible; }
    bool handleEvent(const UiEvent&) override;
    void render(IndexedFramebuffer&, const WidgetStyle&,
                const FontAtlas&) const override;

private:
    void toggle();

    std::string label_;
    bool checked_ = false;
    bool pressed_ = false;
};

}  // namespace cwg2
