#include "shell/dialog_style.h"

#include <algorithm>
#include <stdexcept>

#include "assets/lbm.h"
#include "render/blit.h"
#include "render/palette.h"
#include "shell/prefs.h"
#include "shell/screen.h"
#include "shell/screens/select_common.h"

namespace cwg2 {

const Win95Style& AppContext::dialogStyle() {
    if (!prefs || !prefs->parchmentDialogs) return style;
    if (!parchmentStyle) parchmentStyle.emplace(paths.picsDir());
    if (!parchmentStyle->available()) return style;
    parchmentStyle->resolve(palette.master());
    return *parchmentStyle;
}

ParchmentStyle::ParchmentStyle(const std::filesystem::path& picsDir) {
    // Blank interior of the document at the top left of PANEL.LBM. Avoid
    // the rolled edge at the right and the wood surrounding the sheet.
    constexpr Rect crop{32, 64, 176, 96};
    IndexedImage panel;
    try {
        panel = loadLbm(picsDir / "PANEL.LBM");
    } catch (const std::runtime_error&) {
        return;  // Incomplete custom data roots keep the classic style.
    }
    if (panel.width < crop.x + crop.w || panel.height < crop.y + crop.h) return;
    paper_.width = crop.w;
    paper_.height = crop.h;
    paper_.palette = panel.palette;
    paper_.pixels.resize(crop.w * crop.h);
    for (int y = 0; y < crop.h; ++y) {
        const auto row = panel.pixels.begin() + (crop.y + y) * panel.width + crop.x;
        std::copy_n(row, crop.w, paper_.pixels.begin() + y * crop.w);
    }
}

void ParchmentStyle::resolve(const std::array<Color, 256>& palette) {
    if (!tile_.pixels.empty() && std::equal(palette.begin(), palette.end(), tile_.palette.begin(),
            [](Color a, Color b) { return packRgba(a) == packRgba(b); })) return;

    const auto gold = parchment::resolveThumbColors(palette);
    face_ = gold.face;
    highlight_ = gold.lite;
    shadow_ = gold.dark;
    dark_ = text_ = nearestIndex(palette, {39, 23, 0});
    disabledText_ = nearestIndex(palette, {110, 70, 34});
    selection_ = nearestIndex(palette, {87, 15, 0});
    selectedText_ = nearestIndex(palette, {255, 231, 103});

    std::array<uint8_t, 256> map{};
    for (size_t i = 0; i < map.size(); ++i) map[i] = nearestIndex(palette, paper_.palette[i]);
    tile_ = paper_;
    tile_.palette = palette;
    for (auto& pixel : tile_.pixels) pixel = map[pixel];
}

void ParchmentStyle::drawPanel(IndexedFramebuffer& fb, Rect r) const {
    if (tile_.pixels.empty() || r.w < 5 || r.h < 5) {
        Win95Style::drawPanel(fb, r);
        return;
    }
    drawFrame(fb, r.x, r.y, r.w, r.h, selection_);
    drawFrame(fb, r.x + 1, r.y + 1, r.w - 2, r.h - 2, selectedText_);
    for (int y = 2; y < r.h - 2; y += tile_.height)
        for (int x = 2; x < r.w - 2; x += tile_.width)
            blitImageRect(fb, tile_, 0, 0, std::min(tile_.width, r.w - 2 - x),
                          std::min(tile_.height, r.h - 2 - y), r.x + x, r.y + y);
}

}  // namespace cwg2
