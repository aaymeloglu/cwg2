#pragma once

#include <string>

#include "ui/widget.h"

namespace cwg2 {

// Static text. Draws its own ink (style chrome never touches a FontAtlas);
// never focusable. `rightAlign` right-justifies within bounds (for the
// right-hand labels of a two-column dialog); default is left-justified.
class Label : public Widget {
public:
    Label(Rect r, std::string text, bool rightAlign = false);
    void render(IndexedFramebuffer&, const WidgetStyle&,
                const FontAtlas&) const override;

private:
    std::string text_;
    bool rightAlign_;
};

}  // namespace cwg2
