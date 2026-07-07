# Font lane — how Cwg2.exe carves and draws bitmap text

Maps the in-engine bitmap font system: two 640×480 font sheets loaded from
`fonts.lbm` / `font5.lbm`, sliced into ~22 named font descriptors, then drawn
glyph-by-glyph into the 8bpp software frame buffer. Addresses and paraphrase
only; no decompiled bodies. This is the ground truth behind
`engine/src/ui/font_atlas.{h,cpp}` (Stage 4, Task 10).

These are **not** the WIN32 dialog fonts (MS Sans Serif 8pt, see
`resources.md`) — those are GDI fonts the dialog editor uses. The fonts here
are hand-drawn pixel glyphs baked into the game's own art, drawn by the
software blitter, and are what all in-frame text uses.

## On disk

- `iso/CWG2DATA/PICS/FONTS.LBM` — 640×480, 8bpp chunky `PBM ` (verified BMHD).
  Loaded into `g_FontSheetMain`.
- `iso/CWG2DATA/PICS/FONT5.LBM` — same format. Loaded into `g_FontSheetAlt`.

Both are resolved via `loader_ResolveDataFile` and decoded by
`sprite_DecodeImage` into 0x4b000-byte (= 640×480) buffers by
`render_LoadFonts` (0049fa20). A one-shot guard (`DAT_004faf80`) means the
sheets load once.

## Sheet coordinate model

Every address into a sheet is `base + row*0x280 + col`, i.e. a fixed **640-byte
row stride** (`render_RowByteOffset` 004b4b10 returns `y * 0x280` while
`g_FrameStride == 0x280`). Palette **index 0 is background/transparent**; any
non-zero index is glyph ink — this is the rule both the width scanner and the
blitters use (`*pixel != 0`). There is no separator color: glyphs sit in a
fixed grid of cells and the *drawn* width of each glyph is measured, not stored
in the art.

## Two carve routines

### render_BuildFont (004d55c0) — proportional

`render_BuildFont(sheet, primaryCol, primaryRow, extCol, extRow, cellW, cellH, lineAdv)`.
Allocates a **0x80c-byte (2060) descriptor** = 515 `int`s:

| ints        | meaning                                              |
|-------------|------------------------------------------------------|
| `[0]`       | `cellW`  — fixed cell width / max glyph advance       |
| `[1]`       | `cellH`  — glyph height **and** vertical row stride   |
| `[2]`       | `lineAdv` — stored, but **unused** by the single-line draw paths (a line-leading hint; see open questions) |
| `[3 .. 258]`| per-glyph drawn width, indexed by char code (256)     |
| `[259..514]`| per-glyph pixel pointer into the sheet (256)          |

Both tables are zeroed first, so any char not filled has width 0 and a NULL
pointer (→ draws nothing, advances 0). Two blocks are then filled:

- **Primary block — printable ASCII.** Chars `0x20`…`0x7e` (space through `~`)
  laid left-to-right in cells `cellW` wide, starting at `(primaryCol,
  primaryRow)`. When the remaining row budget (`0x280` minus consumed) can't
  fit another cell, the pen wraps to the next glyph row (`+cellH*0x280`) and the
  budget resets to a full `0x280`. Each glyph's drawn width is measured by
  `FUN_004d5550` (below). `primaryCol` is **0** in every shipped call, so the
  primary block always starts at sheet column 0.
- **Extended block — accented Latin-1.** Skipped when `extCol == -1`. Otherwise
  the same left-to-right/wrap layout starting at `(extCol, extRow)`, but the
  destination char codes come from the byte list `DAT_004fc078` (a NUL-
  terminated table of high-range codes) rather than being sequential — i.e. it
  scatters accented glyphs to their Latin-1 code points. The shell renders only
  ASCII, so Task 10 does not need this block, but it is implemented for fidelity
  where the list is known (see open questions — exact bytes not yet recovered).

### render_BuildFontFixed (004d6480) — fixed-cell digit strips

`render_BuildFontFixed(sheet, col, row, cellW, cellH)`. A tiny **0x60-byte (24
int)** descriptor: `[0]=cellW`, `[1]=cellH`, then **11** glyphs — widths at
`[2..12]` (all = `cellW`, no measuring), pointers at `[13..23]`. Glyphs are
indexed **0..10 directly**, not by ASCII: these are numeric strips (digits plus
one extra cell) consumed by a specialized number-drawing routine, not general
text. The six `render_BuildFontFixed(g_FontSheetMain, {0,0x49,0x92,0xdb,0x124,
0x16d}, 0x19, 6, 8, 8)` calls are six color variants of one 11×(6×8) strip.
**Not used by the menu shell text path** — recorded here only to explain the
0x19-row region of the sheet.

## Glyph width scanner — FUN_004d5550(charCode, cellPtr, cellW, cellH)

- **Space (`0x20`) is special:** returns `(cellW >> 2) + 1`. For `cellW == 10`
  this is **3**. Space has no ink in the art, so it must be synthesized.
- **Everything else:** scans the `cellW × cellH` cell, tracks the rightmost
  column index (0-based) holding a non-zero pixel across all rows (default 0 if
  the row/cell is blank), and returns `min(cellW, rightmost + 2)`. The `+2`
  bakes a 1px trailing gap into the advance; the clamp keeps a full-width glyph
  from overrunning its cell. A fully blank non-space cell therefore returns
  width **2**. There is **no separate inter-glyph spacing** — the gap lives
  inside each glyph's advance, so `textWidth = Σ glyphWidth`.

## Draw paths

`FUN_00484e80` is the window-relative text entry: it maps the window origin,
then dispatches on the color argument. `color < 0` (`0xffffffff`) →
**preserve-ink** path `FUN_004d5760`; `color >= 0` → **color-override** path
`FUN_004d59c0`. Both walk the string, look up `desc[c+0x103]` (pixel pointer)
and `desc[c+3]` (advance), blit one glyph, and advance the pen by the glyph
width. Row/height come from `desc[1]`; line wrap advances y by `desc[1]`.

- **Preserve-ink** (`FUN_004d5970`): copies the whole `cellW × cellH` cell;
  where source `!= 0`, dest = **source index** (keeps the art's baked color).
  Adds italic kerning: chars `'f'`(0x66), `'j'`(0x6a), `'y'`(0x79) nudge the pen
  1px left before drawing (and `'f'` 1px after). The message bar
  (`input_DrawMsgBarText` 0042acc0) and the battle-report screen
  (0048fb20) use this path.
- **Color-override** (`FUN_004d5b70`): copies `glyphWidth × cellH`; where source
  `!= 0`, dest = **the passed color**. **No** f/j/y kerning. This is the
  semantics Task 10's `FontAtlas::drawText(fb, x, y, s, color)` implements.

So drawText's `color` argument means: paint every ink pixel of the glyph as that
one palette index; leave index-0 pixels untouched (transparent).

## Fonts the shell uses

`render_LoadFonts` builds 22 descriptors (14 from the main sheet, 7 from the alt
sheet, plus the 6 fixed digit strips). Frequency of use across the decomp
(callers of the draw entry, excluding `render_LoadFonts` itself) picks out the
two general-purpose text fonts, both from the main sheet:

- **`DAT_005f28d4`** — the dominant UI/body font, 29 call sites. Built by
  `render_BuildFont(g_FontSheetMain, 0, 0, 300, 8, cellW=10, cellH=8, lineAdv=10)`
  (0049fa20:20). Used by the message bar and the battle-report labels. →
  **`kMenuFontSpec`**.
- **`DAT_005e0660`** — the list/widget-row font, 16 call sites (the widget text
  cluster 004ccbf0 / 004ccc50 / 004cccc0 / 004ceb10). Built by
  `render_BuildFont(g_FontSheetMain, 0, 0x23, 300, 0x2c, cellW=10, cellH=9,
  lineAdv=9)` (0049fa20:21). → **`kSmallFontSpec`**.

The remaining main-sheet `BuildFont` descriptors are same-size color variants of
these (the sheet bakes the color and the preserve-ink path copies it); the alt
sheet holds the big heading fonts (cellH 15–17). Task 12/17+ can add specs for
those as heading needs arise. Note neither shell font is dramatically "smaller"
than the other — the names are the plan's placeholders; `kMenuFontSpec` is the
h8 body font and `kSmallFontSpec` is the h9 list font.

## Exact values that anchor the tests (sheet-independent)

- `kMenuFontSpec` height = **8**, `kSmallFontSpec` height = **9** (the `cellH`
  args above, 0049fa20:20–21).
- Space advance for both = `(10 >> 2) + 1` = **3** (`FUN_004d5550` space case).
- Blank non-space cell advance = **2**; printable advances measured, clamped to
  `cellW` = 10.
- Primary glyph range = `0x20`…`0x7e`; chars outside it (and outside the
  accented list) have width 0 and draw nothing.

## Open questions

- **Exact bytes of `DAT_004fc078`** (the accented-char code list) are not in the
  string export — it's a binary table. Until recovered, the extended block is
  carved best-effort and the shell (ASCII-only) is unaffected.
- **`lineAdv` (`desc[2]`) consumer.** Stored by BuildFont, ignored by both
  single-line draw paths. Likely a multi-line/paragraph helper reads it; not yet
  located. Captured in the spec for fidelity but not used by drawText.
- **`primaryCol` wrap quirk.** On row wrap the budget resets to a full `0x280`
  rather than `0x280 - primaryCol`; harmless because every shipped BuildFont
  call passes `primaryCol == 0`. Replicated faithfully.
