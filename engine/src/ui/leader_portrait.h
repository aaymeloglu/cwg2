#pragma once

#include "assets/indexed_image.h"
#include "platform/framebuffer.h"
#include "render/blit.h"

namespace cwg2 {

// CLEADER.LBM/ULEADER.LBM portrait-sheet grid -- CODE-EXACT, from
// ui_LoadLeaderPortrait (0041de70)'s render_RegisterTileCell loop: cell
// 0x2b x 0x36 = 43x54, 14 columns (`iVar6 % 0xe`). Shared between
// briefing_screen.cpp (the pre-battle commander portraits) and
// battle_hud.cpp (Round-3, the per-unit panel portrait keyed off the
// selected unit's leaderId -> .LDR field 11 -- battlefield.md "Leader
// portrait graphic id -- ANSWERED") so both screens resolve the exact same
// sheet cell for a given gfx id.
constexpr int kLeaderPortraitCellW = 43;
constexpr int kLeaderPortraitCellH = 54;
constexpr int kLeaderPortraitCols = 14;

// Blits a 43x54 portrait cell from a CLEADER.LBM/ULEADER.LBM sheet by gfx id
// at a fixed screen origin. Out-of-range ids (never seen in the 213-scenario
// corpus, but a hand-edited scenario could supply one) simply blit whatever
// blitImageRect's own bounds-clipping leaves -- "skip decoration, never
// crash", the same tolerance every other roster cross-reference in this
// codebase gives an unresolved id.
inline void blitLeaderPortrait(IndexedFramebuffer& fb, const IndexedImage& sheet, int gfxId, int dstX,
                               int dstY) {
    const int col = gfxId % kLeaderPortraitCols;
    const int row = gfxId / kLeaderPortraitCols;
    blitImageRect(fb, sheet, col * kLeaderPortraitCellW, row * kLeaderPortraitCellH, kLeaderPortraitCellW,
                 kLeaderPortraitCellH, dstX, dstY);
}

}  // namespace cwg2
