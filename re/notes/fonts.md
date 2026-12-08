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
  ASCII, so this block is **not carved in the port** (`FontAtlas::carve` fills
  only the primary ASCII block); the original behavior is recorded above for when
  a later stage needs accented text (see open questions — exact bytes not yet
  recovered).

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

- **Preserve-ink** (`FUN_004d5760` → per-glyph `FUN_004d5970`): copies the whole
  `cellW × cellH` cell; where source `!= 0`, dest = **source index** (keeps the
  art's baked color). Applies italic kerning, exact rule re-read from the decomp:
  for each char, **before** the blit, if the char is `'f'`(0x66), `'j'`(0x6a), or
  `'y'`(0x79) **and the pen x > 2**, nudge the pen 1px left; then blit and advance
  by the glyph width; then **after** the advance, if the char is `'f'` **and pen
  x > 2**, nudge 1px left again. Net advance: `'f'` −2, `'j'` −1, `'y'` −1, all
  else 0 — so the preserve walk's total advance is **shorter** than `Σ width`
  when the string contains f/j/y. This is the path the message bar
  (`input_DrawMsgBarText` 0042acc0), the battle-report screen (0048fb20), and the
  weapons panel (004ceb10 — 14 preserve-ink draws, zero override) use; it is the
  **default in-frame text path**. → `FontAtlas::drawTextPreserve` /
  `textWidthPreserve` (the `> 2` guard is assumed true, i.e. text not placed in
  the leftmost 2px — true for any normal layout).
- **Color-override** (`FUN_004d59c0` → per-glyph `FUN_004d5b70`): copies
  `glyphWidth × cellH`; where source `!= 0`, dest = **the passed color**. **No**
  f/j/y kerning, so advance = `Σ width`. → `FontAtlas::drawText(fb, x, y, s,
  color)` / `textWidth`.

So the two draw methods differ in three ways: preserve keeps the sheet's baked
index vs. override paints one color; preserve copies the full `cellW` cell vs.
override copies only the measured `glyphWidth`; preserve kerns f/j/y vs. override
does not. Both leave index-0 pixels transparent.

## Fonts the shell uses

`render_LoadFonts` (0049fa20:20–41) builds **22 descriptors**: **9 proportional
`render_BuildFont` on the main sheet** (lines 20, 21, 28–34), **6
`render_BuildFontFixed` digit strips on the main sheet** (lines 22–27), and **7
proportional `render_BuildFont` on the alt sheet** (lines 35–41). (Recounted from
the decomp — an earlier draft mis-tallied this.)

**Font-selection confidence — a heuristic, to reconfirm.** The two picks below
come from a *global* call-frequency scan of the draw-entry callers, which is
dominated by **battle-phase** surfaces, not the shell. Specifically: the message
bar (`input_DrawMsgBarText` 0042acc0) and battle-report paint (0048fb20) are
in-battle; the 004ccbf0 / 004ccc50 / 004cccc0 / 004ceb10 cluster is the
**pc_weap.c weapons panel** (phase 0x3da), **not** the 0x3d6–0x3e4 shell router.
So these are the game's general-purpose UI text fonts, and are a reasonable
default for the shell, but the specific shell-screen tie is **unconfirmed** —
**reconfirm when Tasks 17–19 build the menu/scenario/campaign screens** by
reading which descriptor those states' paint paths pass.

- **`DAT_005f28d4`** — the dominant UI/body font, 29 call sites. Built by
  `render_BuildFont(g_FontSheetMain, 0, 0, 300, 8, cellW=10, cellH=8, lineAdv=10)`
  (0049fa20:20). → **`kMenuFontSpec`**.
- **`DAT_005e0660`** — the list/panel-row font, 16 call sites. Built by
  `render_BuildFont(g_FontSheetMain, 0, 0x23, 300, 0x2c, cellW=10, cellH=9,
  lineAdv=9)` (0049fa20:21). → **`kSmallFontSpec`**.
- **`DAT_005e0618`** — the briefing nameplate title's font (Wave 5 fix). Built
  by `render_BuildFont(g_FontSheetMain, 0, 0xac, 300, 0xb5, cellW=10, cellH=9,
  lineAdv=9)` (0049fa20:30), drawn by `FUN_00449750` (the nameplate paint,
  `battlefield.md`'s own citation) via `FUN_004d5c80(...,DAT_005e0618,...,
  &DAT_004f2718,1)` — center-align mode, `DAT_004f2718` the same
  `kNameplateTextRect` `briefing_screen.cpp` already pins. → **`kNameplateFontSpec`**.
  Row `0xac`'s glyphs verified pixel-identical to row `0x7d`'s (`DAT_005e05c8`,
  0/95 glyphs differ) — a straight recolor of the same art, same as the
  cellH-9 family below — but it is its own carve (own row), not a reuse of
  `kSmallFontSpec` (row `0x23`, a *different* glyph family, see the correction
  just below). `DAT_005e0618` is also read at ~10 other decomp sites (unit/
  leader label lanes: `FUN_00449750`, `FUN_004d89b0`, `FUN_004b22d0`,
  `FUN_0047cb40`, `FUN_004a0300`, `FUN_004a0490`, `FUN_0047cbd0`,
  `FUN_004d4240`, `FUN_00448210`, `FUN_004d7d20`, `FUN_0045a460`,
  `FUN_004b2360`, `FUN_004487b0`) — the port currently substitutes
  `kMenuFontSpec` at those (unaudited) sites; carving `kNameplateFontSpec`
  there too is a deferred follow-up, not done this pass.

The remaining main-sheet `BuildFont` descriptors are **not all safely assumed
same-size color variants of these** — that was too broad a claim. **Two
different same-cell-size (10×9) glyph families exist on the main sheet**:
{row `0x7d` (`DAT_005e05c8`), row `0xac` (`DAT_005e0618`)} are pixel-identical
recolors of each other (0/95 glyphs differ), but {row `0x23`
(`DAT_005e0660`/`kSmallFontSpec`) vs. row `0xd4` (`DAT_005f4144`)} are **not**
— 93 of 95 glyphs differ (verified by direct pixel comparison against the
shipped `FONTS.LBM`), i.e. two distinct h9 glyph designs, not one design in
two colors. **Matching cell dimensions do not imply matching glyph art** —
don't assume identity (or reuse a spec) across rows without checking pixels,
the way `kNameplateFontSpec` was confirmed against `0x7d` above. **Big fonts
live on both sheets**, not just the alt: the main sheet builds cellH 14 (line
28), 15 (lines 32, 33); the alt sheet builds cellH 15–17 (lines 35–41). Task
12/17+ can add specs for those heading fonts as needs arise. Note neither
shell pick is dramatically "smaller" than the other — the names are the plan's
placeholders; `kMenuFontSpec` is the h8 body font and `kSmallFontSpec` the h9
row font.

## Exact values that anchor the tests

### From the decomp (independent of any sheet)

- `kMenuFontSpec` height = **8**, `kSmallFontSpec` height = **9** (the `cellH`
  args above, 0049fa20:20–21).
- Space advance for both = `(10 >> 2) + 1` = **3** (`FUN_004d5550` space case).
- Blank non-space cell advance = **2**; printable advances measured, clamped to
  `cellW` = 10 (`FUN_004d5550`).
- Primary glyph range = `0x20`…`0x7e`; chars outside it (and outside the
  accented list) have width 0 and draw nothing.
- Preserve-path kerning is `'f'` −2, `'j'` −1, `'y'` −1 (`FUN_004d5760`), so
  `textWidthPreserve` < `textWidth` for any string containing f/j/y.

### Measured from the shipped `FONTS.LBM` (sheet-derived)

These read specific pixels of the shipped art, so they double as **carve-origin
pins** — an off-by-one row/column shift would change them.

- **Measured advances, `kMenuFontSpec`**: `'A'`=**8**, `'i'`=**5**, `'W'`=**10**,
  `'f'`=**5**, `'j'`=**6**, `'y'`=**8**, `'.'`=**4**, `' '`=**3**. Combined with
  the kerning above: `textWidthPreserve("f")` = 5−2 = **3**, `"j"` = **5**,
  `"y"` = **7**.
- **Baked ink index of `'A'`** (kMenuFontSpec) = **121**. Rendering `'A'` at the
  origin, the topmost row of ink is at glyph-relative `(2,0)` (columns 0–1 are
  blank); `drawTextPreserve` writes index 121 there, `drawText` writes the passed
  color. Glyph-relative `(0,0)` is background (0). This pins both the carve origin
  and the two draw paths' pixel semantics.

## Open questions

- **Exact bytes of `DAT_004fc078`** (the accented-char code list) are not in the
  string export — it's a binary table. The extended block is **not carved in the
  port**; the original behavior is recorded above. The shell (ASCII-only) is
  unaffected; recovering the bytes is a prerequisite for any later accented-text
  need.
- **`lineAdv` (`desc[2]`) consumer.** Stored by BuildFont, ignored by both
  single-line draw paths. Likely a multi-line/paragraph helper reads it; not yet
  located. Captured in the spec for fidelity but not used by drawText.
- **`primaryCol` wrap quirk.** On row wrap the budget resets to a full `0x280`
  rather than `0x280 - primaryCol`; harmless because every shipped BuildFont
  call passes `primaryCol == 0`. Replicated faithfully.

## GH #24: the carved 'c' glyph is pixel-identical to 'o' (a shipped-asset defect, not a carve bug)

Owner playtest of the Options screen reported every lowercase 'c' rendering as
'o' ("Diffloulty", "Musio", "Sorolling Speed", "Auto-Resolution Switohing").
Investigation (ink-mask pixel comparison directly against the shipped
`FONTS.LBM`, bypassing `FontAtlas::carve` entirely so the carve arithmetic
itself is not in the loop):

- **`kSmallFontSpec` (row `0x23`) and `kNameplateFontSpec` (row `0xac`, and by
  the recolor-twin pin above, row `0x7d`) all carve 'c' as byte-for-byte the
  same ink mask as their own 'o'** — a fully closed ring, no right-side
  opening. **`kMenuFontSpec` (row `0`, h8) does NOT have this problem** — its
  'c' is a distinct, correctly open shape (confirmed both by direct pixel
  dump and by `font_atlas_test.cpp`'s pinned regression test).
- **This is not a carve-arithmetic bug.** The full a-through-t alphabet strip
  was dumped and hand-checked glyph-by-glyph for `kSmallFontSpec`'s wrapped
  row: every other letter (`a,b,d,e,f,g,h,i,j,k,l,m,n,o,p,q,r,s,t`) carves a
  distinct, correct letterform (`b`/`d`/`h` all show the expected ascender
  stem, `e` shows its crossbar distinct from `o`, etc.) — only `c` is
  anomalous. A wrong row/column offset or an off-by-one in the cell walk
  would garble neighboring glyphs too, not just one; it doesn't, so the
  carve is faithfully copying whatever the sheet actually contains at that
  cell.
- **No capture of the original yet shows a lowercase 'c' in this font.**
  Capture 47's (`re/oracle/47-armory-weapons-report.png`) "Purchase:" label is
  `kMenuFontSpec` (row 0, `5f28d4`; a 1.0 pixel match, row `0x23` 0.0), whose
  'c' is open, and that capture's cards have no lowercase 'c'
  (`re/export/stage42-evidence/pins-armory-paint.md`, `verify_strip47.py`;
  #215). The defect rests on the `FONTS.LBM` bytes alone.
- **Why the original never exposed it**: the Options dialog itself
  (`dialog_190`, this issue's screen) is a genuine Win32 GDI dialog (`DS_SETFONT`,
  8pt MS Sans Serif — see `resources.md`) in the original — it never routes
  through this bitmap font system at all. Only the port's (reasonable) choice
  to substitute a bitmap font for that GDI dialog's text exposes a glyph
  defect that was always latent in `FONTS.LBM` but invisible in 1997.
- **Fix applied**: `OptionsScreen` now prefers `ctx.menuFont` (`kMenuFontSpec`)
  over `ctx.smallFont` (`kSmallFontSpec`) for its own chrome/widget text
  (`OptionsScreen::chromeFont`, `options_screen.cpp`) — a font-choice swap, not
  a pixel patch to the shipped asset. Every other font metric this screen uses
  (`height()`, `textWidth()`) is generic, so the swap doesn't otherwise change
  layout. `kNameplateFontSpec`'s copy of the same defect is untouched (out of
  this issue's scope — GH #7, below — and no scenario title in the shipped
  set is known to need a lowercase 'c'; flagged here for whoever eventually
  audits the ~10 `DAT_005e0618` label-lane call sites this file already notes
  as deferred).
- **Tests**: `font_atlas_test.cpp` pins both halves — `kMenuFontSpec`'s 'c' is
  asserted distinct from 'o' (regression guard for the screens that now rely
  on it), and `kSmallFontSpec`/`kNameplateFontSpec`'s 'c' == 'o' is asserted
  too (an `[INV]` pin, so this known original-asset defect isn't later
  mistaken for "already fixed" or silently reintroduced as a regression
  target).

## GH #7: the nameplate title's ink color (dark/heavy on the gold plaque)

`FUN_00449750` (the nameplate paint) calls `FUN_004d5c80(0xffffffff, ...,
DAT_005e0618, g_FrameBuffer, &DAT_004f2718, 1)`. `FUN_004d5c80` is a thin
3-line wrapper that forwards straight to `FUN_004d5cb0` (the wrap-and-draw the
`wrapCentered` doc already cites) with a fixed trailing mode arg; the **first**
argument, `0xffffffff`, is `FUN_004d5cb0`'s **own** color dispatch value —
its line 96 `if (param_1 == -1) { ... }` check — **not** `FUN_00484e80`'s (a
correction: `FUN_00484e80` is a *different*, unrelated window-relative text
entry — `GetWindowRect`/`MapWindowPoints` then its own separate color
dispatch, per this doc's "Draw paths" section above — that never appears in
this call chain; a prior draft of this note mis-attributed the sentinel check
to it). `color < 0` (i.e. the literal `0xffffffff`/`-1` sentinel) selects the
**preserve-ink** path (`FUN_004d5760`), not color-override. So **the original
draws the nameplate title preserve-ink**, keeping row `0xac`'s own baked color
(its whole reason for being a recolor twin of row `0x7d` rather than a reuse
of the same row) — it does **not** paint a fixed override color.

The port's `briefing_screen.cpp` used to call
`nf.drawText(fb, nx, ny, ln.text, kInkDark)` — the color-OVERRIDE path with a
hardcoded ink (34) — which discards row `0xac`'s whole point (being its own
recolor) and forces the same dark ink onto the gold plaque regardless of what
color that row was actually baked with. That is the reported "dark/heavy, hard
to read" bug. **Fix**: `nf.drawTextPreserve(fb, nx, ny, ln.text)`, matching
the original's own `0xffffffff` call exactly — no row/twin change needed, the
existing `kNameplateFontSpec` carve (row `0xac`) is already correct; only the
draw PATH was wrong.
