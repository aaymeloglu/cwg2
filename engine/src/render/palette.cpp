#include "render/palette.h"

#include <algorithm>

namespace cwg2 {

void PaletteManager::setMaster(const std::array<Color, 256>& pal) {
    master_ = pal;
    // Palette index 0 is the WinG transparency color-key (pure green 0,255,0 in
    // the shipped art CMAPs). The original never displays it — sprites blit it
    // as transparent, and full-screen backgrounds whose bottom rows are index-0
    // padding (e.g. BACKDRP5) are covered by a status bar. Our port blits those
    // backgrounds opaquely, so an uncovered index-0 region would show as literal
    // green. Force it to black on install so it reads as the game's black
    // margin, matching the original's on-screen result.
    master_[0] = Color{0, 0, 0};
}

void PaletteManager::setRange(const std::array<Color, 256>& pal, int start, int count) {
    start = std::clamp(start, 0, 256);
    count = std::clamp(count, 0, 256 - start);
    for (int i = 0; i < count; ++i) master_[start + i] = pal[start + i];
    if (start == 0 && count > 0) master_[0] = Color{0, 0, 0};  // keep the key black
}

void PaletteManager::cycleStep() {
    // Rotate-left of [kCycleFirst, kCycleLast]: each entry takes its successor,
    // the first wraps around to the last (see palette.h for the decomp basis).
    Color first = master_[kCycleFirst];
    for (int i = kCycleFirst; i < kCycleLast; ++i) master_[i] = master_[i + 1];
    master_[kCycleLast] = first;
}

void PaletteManager::applyTo(IndexedFramebuffer& fb) const {
    for (int i = 0; i < 256; ++i) fb.setPalette(i, master_[i]);
}

Color PaletteManager::color(int index) const { return master_[index]; }

uint8_t nearestIndex(const std::array<Color, 256>& pal, Color c) {
    int best = 0;
    long bestDist = -1;
    for (int i = 0; i < 256; ++i) {
        long dr = long(pal[i].r) - c.r;
        long dg = long(pal[i].g) - c.g;
        long db = long(pal[i].b) - c.b;
        long dist = dr * dr + dg * dg + db * db;
        if (bestDist < 0 || dist < bestDist) {
            bestDist = dist;
            best = i;
        }
    }
    return uint8_t(best);
}

}  // namespace cwg2
