#pragma once

#include <functional>
#include <string>

#include "ui/widget.h"

namespace cwg2 {

// Single-line text field. Sunken well, a caret between characters, printable-
// ASCII input only (0x20..0x7e; control chars are dropped). setMaxLength caps
// the stored length AND truncates any existing text that exceeds the new cap
// (clamping the caret). A readOnly field ignores edits but stays focusable (so a
// later stage can still land focus / scroll it). onChange fires whenever the
// stored text actually changes via a user edit; setText / setMaxLength are
// programmatic and silent. Caret moves are silent.
//
// Event routing note: WidgetGroup delivers TextChar/KeyDown only to the focused
// widget; handleEvent gates on enabled (disabling a focused widget does not
// clear focus) but does not re-check the focused flag before editing — the caret
// rendering is what consults it.
class EditBox : public Widget {
public:
    explicit EditBox(Rect r);

    const std::string& text() const { return text_; }
    int caret() const { return caret_; }    // index in [0, text().size()]
    void setText(std::string t);            // clamps to maxLength; caret to end
    void setMaxLength(int n);               // caps + truncates existing text; silent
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
