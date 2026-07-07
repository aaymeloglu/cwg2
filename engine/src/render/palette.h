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
// color(0x49), and old color(0x48) reappears at 0x4b.
//
// We deliberately override the decomp's LITERAL semantics here. Taken at face
// value the decompiled body is genuinely lossy, not just "look[ing] lossy": its
// temp aliases entry[3]'s own bytes, so a step maps [A,B,C,D] -> [B,C,A,A] —
// old entry[3]'s color is dropped and old entry[0]'s is duplicated, a period-3
// orbit rather than a permutation. That is the signature of a temp=first;
// shift; last=temp idiom whose three writes the decompiler scheduled out of
// order (the temp store landed on entry[3] before the shift read it). We
// reproduce the intended clean 4-cycle instead. If the Task 22 oracle shows the
// original actually renders the degenerate duplicate-and-drop, then BOTH
// cycleStep AND palette_test.cpp's period-4 assertions must change to match —
// so verify against the oracle both the visible direction AND clean-4-cycle
// vs. degenerate, not direction alone. A step is driven by main_FrameWndProc's
// WM_TIMER at a 1-second period (Task 6 notes).
class PaletteManager {
public:
    void setMaster(const std::array<Color, 256>& pal);
    // Patches the master's [start, start+count) entries from the SAME positions
    // in `pal`. start/count are silently clamped to [0, 256); out-of-range or
    // negative spans just copy less (or nothing).
    void setRange(const std::array<Color, 256>& pal, int start, int count);
    void cycleStep();
    void applyTo(IndexedFramebuffer& fb) const;
    // Unchecked: index must be in [0, 256) — out of range is std::array UB.
    Color color(int index) const;
    // The live 256-entry master, for callers that resolve against the whole
    // palette at once (Win95Style::resolve wants the array, not per-index
    // color()). Reflects setMaster/setRange/cycleStep as they happen.
    const std::array<Color, 256>& master() const { return master_; }

    static constexpr int kCycleFirst = 0x48;
    static constexpr int kCycleLast = 0x4b;

private:
    std::array<Color, 256> master_{};
};

// Index of the palette entry nearest to `c` (Euclidean RGB). Ties are broken
// deterministically toward the lowest index — the scan keeps the first entry
// seen at the minimum distance (strict `<` over an ascending scan). Used by
// Win95Style (Task 12) to resolve chrome colors against the active palette.
uint8_t nearestIndex(const std::array<Color, 256>& pal, Color c);

}  // namespace cwg2
