#include "ui/label.h"

#include "ui/font_atlas.h"
#include "ui/style.h"

namespace cwg2 {

Label::Label(Rect r, std::string text, bool rightAlign)
    : text_(std::move(text)), rightAlign_(rightAlign) {
    bounds = r;
}

void Label::render(IndexedFramebuffer& fb, const WidgetStyle& style,
                   const FontAtlas& font) const {
    if (!visible) return;
    int tx = bounds.x;
    if (rightAlign_) tx = bounds.x + bounds.w - font.textWidth(text_);
    int ty = bounds.y + (bounds.h - font.height()) / 2;
    font.drawText(fb, tx, ty, text_, style.textColor(enabled));
}

}  // namespace cwg2
