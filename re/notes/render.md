# Render & sprite lane — WinG pipeline and sprite drawing

Maps `Cwg2.exe`'s graphics stack: the WinG offscreen→screen pipeline, the
palette path, the shared IFF image decoder, and the sprite-cell blitter.
Addresses and paraphrase only; no decompiled bodies. Two tags share one
fragment (`functions.d/render.tsv`): `render` (frame ownership: buffers,
palette, present, backgrounds, fonts) and `sprite` (the reusable per-image
decoder + cell drawing + animation).

## Pipeline: init → compose → present

```
  main_CreateMainWindow (00419810, main lane)
      └─ render_CreateWinGBuffer / render_CreateWinGBufferGlobal (004b28d0 / 004b29b0)
             WinGRecommendDIBFormat → WinGCreateDC → WinGCreateBitmap → SelectObject
             ⇒ five WinG DIB surfaces: 005f4dd8 (composite src), 005e01b4 (screen dst),
               005f451c (overview), 005f4d98, 005f28dc
      └─ render_SetPalette (00483610, called via 00419bd0 post-window-init)
             build 256-entry HPALETTE g_Palette (005f4e6c) ← render_BuildLogicalPalette (004834a0)
             WinGSetDIBColorTable × all five DIBs
             (later patched by render_SetPaletteRange 004838f0 / render_CyclePalette 004837b0)

  COMPOSE (into g_FrameBuffer 005f4170, 640×480×8bpp software buffer)
      render_LoadMainScreen (004a1320)   mainscrn.lbm → g_FrameBuffer, + palette range
      sprite_AnimateHexOverlays (004c5690, ANIM.C)  animated hex sprites → g_FrameBuffer
      render_DrawHexGridOverlay (00451ea0, DISPLAY.C)  zone/grid overlays
      … unit/terrain layers via sprite_PutSprite (004b4530)

  PRESENT
      render_PresentFrame (004547e0)  [19 callers]
          render_RealizePalette (0044fc60)  SelectPalette+RealizePalette
          if g_StretchMode (005f44e4): render_WinGStretchBlt (00483a20) → window size, then GdiFlush
          else:                        render_WinGBitBlt   (004839f0) at 640×480 (no flush)
      render_PresentRect (00454860) / render_PresentFrameRect (004548e0)  sub-rect variants
      render_PresentOverview (004b2630)  overview window (g_OverviewHwnd 00516c2c) ← 005f451c
```

The WM_PAINT handler in `main_MainWindowProc` calls `FUN_0045f080`, which is a
**stub** (empty body) — painting is not done through WM_PAINT. The frame is
composed into the software buffer and pushed by the present functions above,
driven from the idle tick / app-private message 0x501, not from GDI paint.

## Framebuffers and DIB globals

- `g_FrameBuffer` **005f4170** — the 640×480×8bpp *software* composite buffer.
  `mainscrn` is copied in, then every layer (`sprite_PutSprite`, ANIM) writes
  here. This, not a WinG DIB, is where the frame is assembled.
- Five WinG DIB surfaces created by `render_CreateWinGBuffer*`, all palette-set
  together in `render_SetPalette`:
  - **005f4dd8** `g_WinGCompositeDib` — blit **source** in present.
  - **005e01b4** `g_WinGScreenDib` — present **destination** (screen side).
  - **005f451c** `g_WinGOverviewDib` — overview-window target.
  - **005f4d98 / 005f28dc** — roles unconfirmed (map/unit layer DIBs?).
  Open question: exactly how `g_FrameBuffer` reaches `g_WinGCompositeDib`
  (direct WinG DIB pointer alias, or a copy step not yet located).
- `g_Palette` **005f4e6c** (HPALETTE), `g_FrameStride` **00516c24**
  (0x280 screen / 100 overview, chosen by `render_RowByteOffset` 004b4b10),
  `g_StretchMode` **005f44e4**, present size `005e05ec`/`005e060c`.

## Palette flow

6-bit VGA RGB (values 0..63) is the on-disk form; every path converts to 8-bit
by `<<2`. `render_SetPalette` installs the master 256-entry palette once
(PALETTE.C "called once only"), builds the GDI `HPALETTE`, and mirrors it to all
five WinG DIBs via `WinGSetDIBColorTable`. `render_SetPaletteRange` patches an
arbitrary `[start,count)` slice (used after loading a background whose CMAP
differs); `render_CyclePalette` animates entries 0x48..0x4b (color cycling).
Before any present, `render_RealizePalette` does `SelectPalette`+`RealizePalette`
on the destination DC.

## Shared image decoder (the render↔sprite seam)

`sprite_DecodeImage` **004b2e40** is the one image loader — **39 call sites**
across ui/render/sprite/video. It is IFF (ILBM/PBM, `.lbm`/`.pbm`/`.ovw`/`.mrt`):

- `sprite_ReadImageDims` **004b2fd0** — scan chunks, read big-endian W/H.
- `sprite_ReadImagePalette` **004b2ea0** — find `CMAP`, copy 256×3 RGB (>>2).
- `sprite_DecodeImageBody` **004b3100** — find `BODY`; uncompressed when the
  header byte @+0x1e == 0, else ByteRun1/PackBits RLE.

This resolves the loader-lane deferrals: **`.OVW`** is decoded by
`render_LoadOverviewImage` (004196f0, overview.lbm/novrview.lbm) and **`.MRT`**
is the same IFF `FORM…PBM` path through `sprite_DecodeImage`. Both are image
decodes owned here, not loader-lane byte parsers (see loader.md).

## Sprite-sheet access pattern (Task 20 groundwork)

There are **two distinct sprite/cell record formats** — do not conflate them:

1. **GRAPHICS.C PutSprite records — stride 0x24.** `sprite_PutSprite`
   (004b4530) and `sprite_PutSpriteClipped` (004b4760) index `base + idx*0x24`;
   each record holds `width@+8`, `height@+0xc`, `transparency@+0x10`
   (0 = opaque block copy, else color-0-transparent), `total-count@+0x1c`,
   and a **pixel-data pointer@+0x20**. So a cell owns its own decoded pixels;
   geometry travels *with* the cell. Framebuffer scanline stride is 0x280 (640).
   This is what unit sprites (`sprite_LoadUnitSprites` 004d8c30) and the ANIM
   overlays use.
2. **drlgraph tile-cell records — stride 0x28.** `render_RegisterTileCell`
   (004436c0) appends `(srcX,srcY,w,h)` offsets into a sheet — cells reference a
   **shared parent sheet by offset**, not their own pixel copy.

**Where cell geometry comes from:** for terrain hex tiles it is **hardcoded** —
`render_LoadHexTiles` (00441cc0) cuts the loaded `hex%d.lbm` sheet into a fixed
grid of **0x46 × 0x3c = 70 × 60** cells stepping to 0x276 wide / 0x1e0 tall.
`TILEINFO.TXT` does **not** supply cell rectangles at draw time; instead, after
cutting, the loader walks `g_TileInfoTable` (loader lane, 0x70-byte rows,
`g_NumTileInfo`) and, for rows whose `+4` (terrain group) matches the current
sheet and whose `+0x60` flag is set, runs a per-tile post-process (`FUN_004422c0`,
shadow/mask generation — tag-only for now). So TILEINFO's role is *tile
selection / attributes*, and the geometry is the fixed 70×60 grid.

Unit direction sprites: `sprite_LoadUnitSprites` builds a per-direction set from
`north%d.lbm`/`N%d.lbm`/`south%d.lbm`/`S%d.lbm` (4 facings) into a 0x4b000
scratch buffer.

Fonts: `render_LoadFonts` (0049fa20) loads `fonts.lbm`+`font5.lbm` and carves
~22 named font atlases via `render_BuildFont` (004d55c0, proportional) /
`render_BuildFontFixed` (004d6480, fixed-cell), each a 0x80c descriptor of 256
glyph pixel-pointers into the sheet.

## Open questions / leads

- **Task 20 (TILEINFO lead):** confirm the exact `g_TileInfoTable` row layout
  and what `+0x60`/`FUN_004422c0` produces (likely shadow or transparency masks
  keyed per tile). The 70×60 full-hex-tile geometry should be cross-checked
  against the half tiles: the second loop in `render_LoadHexTiles` (00441cc0)
  allocates 0x12c00-**byte** (76800 = 320×240) half-tile sheet buffers — note
  this differs from the 0x12c00-**dword** (307200-byte = 640×480) frame copy in
  render_LoadMainScreen, so the same constant means half-res here; the half-tile
  per-cell dimensions still need to be read out separately.
- **Hex→screen mapping** `FUN_00484800` (used by `sprite_AnimateHexOverlays` to
  place per-hex sprites, alongside `FUN_00484700`) — the map-coordinate → pixel
  transform; a state-lane / Task 20 target for pinning scroll offset and hex
  layout math.
- **g_FrameBuffer → g_WinGCompositeDib** copy/alias step is not yet located
  (present blits the DIB, but composition writes the software buffer).
- Roles of the two unnamed WinG DIBs (005f4d98, 005f28dc) — likely the map and
  unit-panel layers; confirm from their blit call sites (ui lane will touch
  these via drlovr 00431d20 / chatWind 00461760).
- `render_DrawHexGridOverlay` (00451ea0) is tentative — DISPLAY.C is a 53-fn
  module and only its overlay entry is characterized here; the main map
  compositor within DISPLAY.C/drldisp.c (004b72f0) is tag-only.
- The tag-only rows (`004b72f0` drldisp seed, `004422c0` tile post-process,
  `004d5550` glyph helper) mark cluster membership pending a deeper read.
