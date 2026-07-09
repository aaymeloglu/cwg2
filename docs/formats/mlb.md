# .MLB — Map Labels

**Corpus:** 213 files in `SCENARIO/`. Tab-separated, CRLF, trailing tab per row, 2 canonical fields (id, text).
**Loader:** `cwg2::loadMapLabels` / `parseMapLabels` (`engine/src/gamedata/map.cpp`), returning `std::vector<MapLabel>` (`engine/src/gamedata/map.h`).

| Col | Name | Type | Meaning | Evidence |
|---|---|---|---|---|
| 0 | `id` | int | label id | referenced from `MHX` field 3's comma sub-list (label ids observed among the resolved values there, alongside a majority resolving as `TILEINFO` ids instead — see mhx.md) |
| 1 | `text` | string | label text drawn on the map | content is human-readable place names (towns, roads, landmarks); Read_Map.wri: "apply text labels to key features. Avoid the temptation to label everything that has a name on your source map" |

## The embedded-CRLF empty-label pattern

A label with empty text is **not** stored as a normal 2-field row with an empty second field. Instead the shipped byte pattern is `id\t\r\n\t\r\n` — i.e. a one-field row (`id`) immediately followed by an orphan line containing a single tab. Measured across the full corpus: **6,935 affected rows across 35 of the 213 `.MLB` files** (e.g. `CHAT1.MLB` id 1011; `CHEAT1.MLB` ids 2, 3, 6, ...).

`parseTable`'s generic conventions (skip blank lines; strip one trailing empty field) turn this into: a 1-field row (just `id`), followed by a row that is entirely one empty field, which the blank-line rule discards. `parseMapLabels` special-cases this: a row of exactly 1 field is accepted as a label with empty `text`, rather than throwing on the "expected 2 fields" check applied to every other row count. This is deliberately read as "a label whose text contains a literal embedded CRLF" (the orphan tab line is what the text field's trailing tab produces once the text itself is empty), not as a corrupt file — zero exceptions found to this pattern across the 35 affected files.

## Stage 3 (Task 19) — how the original engine handles the pattern: it doesn't (and doesn't need to)

`loader_ReadMlbLabels` (`Cwg2.exe` `004136e0`) has **no special-casing for embedded CRLF, and the pattern carries no meaning** — three ordinary mechanics conspire to tolerate it:

1. **Line reading** is a plain `fgets` (`004ddee0`, keeps the `\r\n`), and **every line whose first token doesn't `atoi` into [1,9999] is a non-record**: the *first* such line is captured into a shared header-line buffer (`006258c0` — the same capture convention the `.UDT` loader uses at `004ecc28`; moot for `.MLB`, whose shipped files start directly with data), and later ones are **silently skipped**. The orphan `\t\r\n` line `atoi`s to 0 → skipped.
2. For a record line, the **text is simply the second tab token** (with any stray tabs stripped, `00475020`). On a normal row `id\ttext\t\r\n` the trailing-tab convention isolates the CRLF into a discarded third token, so `text` comes out clean.
3. On an empty-label row `id\t\r\n` there is no trailing-tab separation, so the second token — and hence the stored label text — is the **literal `\r\n` pair**, which draws as nothing.

So the engine reads the affected rows as labels whose text is a bare CRLF; the artifact is tolerated by the numeric-first-token filter, not interpreted. The port's 1-field special case (empty `text`) is behaviorally equivalent — empty vs. CRLF-only text renders identically — and closer to the authoring intent.

**Open questions:** none on the structural or engine side (settled above). The mechanism that produced the `id\t\r\n\t\r\n` byte pattern in the original data (rather than plain `id\t\r\n`) is presumably an editor quirk (e.g. the scenario editor always writes a text field's trailing tab and newline even when the field itself is conceptually "no text, just a blank line placeholder") — an authoring-side note only; the engine, per above, neither notices nor cares.

**Status:** parsed ✓, semantics: full (2 of 2 columns, plus the empty-text quirk documented and its engine handling code-confirmed at `004136e0`).

## Label placement on the map (Stage 5 Task 2, gap 4)

Labels are anchored **per-hex**, not by a separate x/y coordinate table. The
`.MHX` loader (`loader_ReadMhxHexGrid` 00413d10, mhx.md field 9/`u9`) stores
that field's raw value at each hex record's `+0x30+0x18` (99999 = no label on
this hex). A one-time post-load resolver, `FUN_00412950`, walks `g_MapLabels`
(00604d30, `g_NumMapLabels` entries) looking for a label whose `id` equals
that raw value, and caches the matching label's array index at hex record
`+0x30+0x1c`. The renderer, `render_DrawMapLabel` (004b72f0, called from
`FUN_004b71f0`), checks the `+0x18` sentinel and, if set, `sprintf`s the label
text from `g_MapLabels+4` (`DAT_00604d34`, the text field starting after the
4-byte `id`) at the cached `+0x1c` index, then blits it with
`render_CopyPixelRectTransparent` **at the hex's own screen position** (from
`render_HexToScreen` 00484800) plus a fixed vertical offset (`+0xd` px full
zoom / `+3` px half zoom) applied to the y coordinate first, and THEN a
further `(+3, +3)` applied to both coordinates at the actual measure
(`FUN_004b7440`) and blit calls — i.e. the full-zoom draw origin is
`(hexX+3, hexY+0xd+3)` = `(hexX+3, hexY+16)`, not just the `+0xd` y-only
offset this note previously stated (004b72f0's final two call sites both
pass `param_4 + 3, param_5 + 3`, corrected here Stage 5 Task 7). So: field
9's non-sentinel value **is** the `.MLB`
label id for that hex (this is the code-confirmed reading, mhx.md field 9
documents a corpus-join test against `.LDR`/`.UDT` ids that only covered
73.7% of the non-sentinel values — that join is very likely coincidental
small-integer overlap, the same phenomenon flagged for `.MHX` field 18 in
mhx.md, since the render path unconditionally treats the field as a
`g_MapLabels` id lookup key with no other interpretation branch). This
resolves the "no separate anchor table" question: a label simply draws at the
hex that names it in field 9, there is no independent placement field.
