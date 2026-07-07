#include "render/palette.h"

#include <algorithm>

namespace cwg2 {

void PaletteManager::setMaster(const std::array<Color, 256>& pal) { master_ = pal; }

void PaletteManager::setRange(const std::array<Color, 256>& pal, int start, int count) {
    start = std::clamp(start, 0, 256);
    count = std::clamp(count, 0, 256 - start);
    for (int i = 0; i < count; ++i) master_[start + i] = pal[start + i];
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
