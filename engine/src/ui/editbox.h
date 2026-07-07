#pragma once

#include <functional>
#include <string>

#include "ui/widget.h"

namespace cwg2 {

// Single-line text field. Sunken well, a caret between characters, printable-
// ASCII input only (0x20..0x7e; control chars are dropped). setMaxLength caps
// the stored length. A readOnly field ignores edits but stays focusable (so a
// later stage can still land focus / scroll it). onChange fires whenever the
// stored text actually changes; caret moves are silent.
//
// Event routing note: WidgetGroup delivers TextChar/KeyDown only to the focused
// widget, so handleEvent does not re-check the focused flag before editing —
// the caret rendering is what consults it.
class EditBox : public Widget {
public:
    explicit EditBox(Rect r);

    const std::string& text() const { return text_; }
    void setText(std::string t);            // clamps to maxLength; caret to end
    void setMaxLength(int n) { maxLength_ = n; }
    void setReadOnly(bool ro) { readOnly_ = ro; }

    std::function<void(const std::string&)> onChange;

    bool focusable() const override { return enabled && visible; }
    bool handleEvent(const UiEvent&) override;
    void render(IndexedFramebuffer&, const WidgetStyle&,
                const FontAtlas&) const override;

private:
    void fireChange();

    std::string text_;
    int caret_ = 0;             // index in [0, text_.size()]
    int maxLength_ = 256;
    bool readOnly_ = false;
};

}  // namespace cwg2
