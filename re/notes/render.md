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
sheet and whose `+0x60` flag is set, runs a per-tile post-process (`render_ExtractTileSprite (004422c0)`,
shadow/mask generation — tag-only for now). So TILEINFO's role is *tile
selection / attributes*, and the geometry is the fixed 70×60 grid.

> **Refined in Task 20** (docs/formats/tileinfo.md is now the authoritative
> account; original paragraph above kept for the record): the geometry *is* the
> fixed 9×8 grid of 70×60 cells (35×30 for `half%d.lbm`), but TILEINFO's
> `Page/X/Y` columns (row `+4/+8/+0xc`) are each tile id's **cell-grid
> address** — `cellIndex = (Page*9 + X)*8 + Y` into `g_TileCellsFull`
> (0058f1c0) / `g_TileCellsHalf` (0059bc40) — so the table does pick which
> rectangle a tile draws from. `+4` is the sheet **page** (file
> `hex{Page+1}.lbm`), not a "terrain group". The `render_ExtractTileSprite (004422c0)` post-process is
> **sprite extraction**, not shadow/mask generation: `render_ExtractTileSprite`
> copies the cell into a standalone buffer (70×60 → row `+0x6c`, 35×30 →
> `+0x68`) published into the cell record's `+0x24` draw pointer, after which
> game mode frees the decoded sheets — draws (`render_DrawMapHex` 00442890 →
> `render_DrawTileCell` 00443730) only ever touch the extracted copies. The
> `+0x60` flag is the map-usage selection set by pattern.c `004128b0`
> (ai-lane span) from the 100×100 `g_MapHexGrid`. Newly named:
> `render_ExtractTileSprite` 004422c0, `render_DrawMapHex` 00442890,
> `render_DrawMapHexHalf` 00442ec0, `render_DrawTileCell` 00443730,
> `render_CopyPixelRect` 00443940 (+ transparent twin 004437d0),
> `render_FreeUnusedTileSprites` 00441c60, `render_ReloadTileSprite` 00441f70,
> `render_ComposeAnimTileCell` 00442c70.

Unit direction sprites: `sprite_LoadUnitSprites` builds a per-direction set from
`north%d.lbm`/`N%d.lbm`/`south%d.lbm`/`S%d.lbm` (4 facings) into a 0x4b000
scratch buffer. **Full unit-sprite-sheet cut geometry, cell-index formula, the
live per-unit draw chain, and the unit-status-overlay mapbits banks
(`render_LoadMapBits` 00443dd0) are in re/notes/unitgfx.md** (Stage 5 Task 2) —
that note is the authoritative account of the sprite lane; this file stays
focused on the terrain/WinG/font lanes plus the shared hex-geometry/camera
primitives below.

Fonts: `render_LoadFonts` (0049fa20) loads `fonts.lbm`+`font5.lbm` and carves
~22 named font atlases via `render_BuildFont` (004d55c0, proportional) /
`render_BuildFontFixed` (004d6480, fixed-cell), each a 0x80c descriptor of 256
glyph pixel-pointers into the sheet.

## Open questions / leads

- **Task 20 (TILEINFO lead): resolved** — see the Task 20 refinement note above
  and docs/formats/tileinfo.md for the full row layout (all 16 columns →
  offsets), the `(Page*9+X)*8+Y` cell mapping, and pixel verification. The
  half-tile question is closed: cells are 35×30 (0x23×0x1e, 9×8 grid over the
  320×240 half sheets). Still open from that trace: row field `+0x64` (zeroed
  at load, writer unfound) and the per-digit semantics of the 7-digit pattern
  columns (pattern.c matcher `00411fb0` characterized at mechanism level only).
- **Hex→screen mapping: resolved and named (Stage 5 Task 2).** `render_HexToScreen`
  (00484800, used by `sprite_AnimateHexOverlays` to place per-hex sprites,
  alongside `render_HexIdSplit` 00484700) does no hex math at all — with a
  scenario loaded it returns **precomputed per-hex screen coordinates** stored
  in the `g_MapHexGrid` record (x @ hex `+0x64` = 006363a4, y @ `+0x68` =
  006363a8) minus a scroll offset (`DAT_005f414c`, x) and a y term
  `DAT_005f39a0*DAT_005e068c*-2 + DAT_005e05e0`; pre-scenario it uses the
  `g_HexFlagGrid`-adjacent 7-dword records at 005e1760/005e1764. The scroll
  globals' owner is `state_SetMapScroll` (004845f0), called by
  `render_ClampViewport` (0049fde0, the viewport-span/scroll-clamp function).
  **Who fills the per-hex coordinates (hex `+0x64`/`+0x68`) at map load remains
  unlocated** even after Task 2's pass — grep still finds only readers. This is
  now a **closed, non-blocking** lead: the coordinates are fully recomputable
  from (col,row) via the 53/30 x/y-stagger geometry constants and the same
  centring offsets (re/notes/unitgfx.md Q5 has the full formula), so the port
  does not need to locate the original writer to reproduce the layout.
- **g_FrameBuffer → g_WinGCompositeDib** copy/alias step is not yet located
  (present blits the DIB, but composition writes the software buffer).
- Roles of the two unnamed WinG DIBs (005f4d98, 005f28dc) — likely the map and
  unit-panel layers; confirm from their blit call sites (ui lane will touch
  these via drlovr 00431d20 / chatWind 00461760).
- `render_DrawHexGridOverlay` (00451ea0) is tentative — DISPLAY.C is a 53-fn
  module and only its overlay entry (plus the VP-flag icon draw it also
  contains, unitgfx.md gap 5) is characterized here. The live map compositor
  is `render_ComposeMapWindow` (0045d100, drlmove.c — named in Stage 5 Task 2,
  see re/notes/unitgfx.md); `004b72f0` (drldisp.c) is **not** a compositor —
  Task 2 read and named it `render_DrawMapLabel`, the per-hex `.MLB` text
  label draw (docs/formats/mlb.md).
- The tag-only row `004d5550` (glyph helper) marks cluster membership pending
  a deeper read (`004422c0` was named `render_ExtractTileSprite` in Task 20;
  `004b72f0` was named `render_DrawMapLabel` in Stage 5 Task 2).
- *Task 20 side observations for other lanes:* `.MHX` field 3 (`list3`,
  mhx.md "hidden/alternate tiles") is drawn by `render_DrawMapHex` as up to 4
  stacked **overlay tiles** per hex (resolved row idxs at hex `+0x20..`); and
  the hex terrain-mod index (mhx.md field 16) selects a sprite from a separate
  72-cell array `g_TerrainModCells` (005155a0) drawn after the overlays. **Its
  filler was resolved in Stage 5 Task 2:** `FUN_004b5370` (terrmod.c) loads
  `modifier.lbm`/`nmodifir.lbm` (full, night-gated) and
  `halfmod.lbm`/`nhalfmod.lbm` (half) via `sprite_DecodeImage`, then cuts the
  9-row x 8-col grid of 72 cells via `render_RegisterTileCell`/
  `render_CopyPixelRect` — see re/notes/unitgfx.md "Task 2 gap resolutions" #3
  and the `g_TerrainModCells` globals.d row.
