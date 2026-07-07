#pragma once

#include <array>
#include <cstdint>

#include "platform/framebuffer.h"

namespace cwg2 {

// Expands one 6-bit VGA channel triple (0..63) to 8-bit by <<2 — the on-disk
// form of the original's PALETTE.C data (re/notes/render.md "Palette flow").
// The LBM loader does NOT go through this: IFF CMAP chunks are already 8-bit,
// so assets/lbm.cpp copies CMAP bytes verbatim. from6Bit exists only for
// genuinely 6-bit sources such as the game's raw palette resource.
inline Color from6Bit(uint8_t r, uint8_t g, uint8_t b) {
    return {uint8_t(r << 2), uint8_t(g << 2), uint8_t(b << 2)};
}

// Master palette state, mirroring the original's PALETTE.C behavior:
//   render_SetPalette      00483610 — install the 256-entry master once
//   render_SetPaletteRange 004838f0 — patch a [start,count) slice after a
//                                     background swap whose CMAP differs
//   render_CyclePalette    004837b0 — animate entries 0x48..0x4b
//
// Cycle direction (from the 004837b0 decomp): the four entries shift toward
// lower addresses — entry[i] := entry[i+1] — with the first entry wrapping
// around to the last. That is a rotate-left of 0x48..0x4b: color(0x48) takes
// color(0x49), and old color(0x48) reappears at 0x4b. (The decompiled temp
// aliases entry[3]'s slot, which makes the raw output look lossy; the intent
// is a clean 4-cycle, which is what we reproduce. The Task 22 oracle pass
// verifies the visible direction against the original.) A step is driven by
// main_FrameWndProc's WM_TIMER at a 1-second period (Task 6 notes).
class PaletteManager {
public:
    void setMaster(const std::array<Color, 256>& pal);
    void setRange(const std::array<Color, 256>& pal, int start, int count);
    void cycleStep();
    void applyTo(IndexedFramebuffer& fb) const;
    Color color(int index) const;

    static constexpr int kCycleFirst = 0x48;
    static constexpr int kCycleLast = 0x4b;

private:
    std::array<Color, 256> master_{};
};

// Index of the palette entry nearest to `c` (Euclidean RGB). Used by
// Win95Style (Task 12) to resolve chrome colors against the active palette.
uint8_t nearestIndex(const std::array<Color, 256>& pal, Color c);

}  // namespace cwg2
