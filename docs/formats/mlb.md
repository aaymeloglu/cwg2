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

**Open questions:** none on the structural side. The mechanism that produced the `id\t\r\n\t\r\n` byte pattern in the original data (rather than plain `id\t\r\n`) is presumably an editor quirk (e.g. the scenario editor always writes a text field's trailing tab and newline even when the field itself is conceptually "no text, just a blank line placeholder") — not investigated further.

**Status:** parsed ✓, semantics: full (2 of 2 columns, plus the empty-text quirk documented).
