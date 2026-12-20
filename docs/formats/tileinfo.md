# SPREAD/TILEINFO.TXT — Terrain Tile Catalog (sprite-cell mapping)

**Corpus:** 1 file (`iso/CWG2DATA/SPREAD/TILEINFO.TXT`), 1318 CRLF lines: header + 1317 data rows, 16 tab-separated columns. 1311 rows carry a valid id (1–1989, 1311 distinct — the exact id set `.MHX` `tileId`/`list3` join against, mhx.md); the remaining 6 are trailing tab-only padding. Ids are **not** contiguous or ordered (a 1944–1990 block is interleaved around rows 945–990), and a stray second header row is embedded mid-file at line 480 whose original column names — `G Page | Graphic X | Graphic Y` — confirm the graphics-coordinate reading below. That header row's own leading token is `479`, which passes the engine's id filter — so it loads as the corpus's **sole id-479 record** (its text fields `atoi` to 0, degenerating to Page/X/Y = 0,0,0): any `.MHX` hex referencing tile 479 would resolve to this garbage row. A handful of id-only placeholder rows (447, 455, 463, …) have every other field empty.
**Loader (engine):** Stage 2 parses it generically via `parseTable`/`SpreadTable` (spread.md). This doc pins the **original engine's** consumption: `loader_ReadTileInfo` `004a10e0` counts rows, allocates `count × 0x70` zeroed bytes at `g_TileInfoTable` (`007d05c4`, count → `g_NumTileInfo` `006258b0`) and row-parses via `loader_ReadTileInfoRows` `004131e0`. Rows whose first field is not an integer in (0, 10000) are skipped (the engine's own filter).

## Columns → engine record (0x70 bytes per row)

`loader_ReadTileInfoRows` (`004131e0`) maps the 16 columns to record offsets by token position:

| Col | Header | Offset | Type | Meaning | Evidence |
|---|---|---|---|---|---|
| 0 | `ID` | `+0x00` | int | public tile id, joined by `.MHX` field 1 (`tileId`) and field 3 (`list3`) | resolved to a **row index** once per map load: `00412950` (newterr.c, via `00412b90`) linear-searches rows for `+0x00 == hex tileId` and caches the index in the hex record (`g_MapHexGrid` `00636340`: base row idx @ hex `+8`, overlay row idxs @ hex `+0x20..`); every later consumer uses the cached index, never the id |
| 1 | `TerrFx ID` | `+0x18` | int | **single-bit terrain-class mask** — all 20 corpus values are powers of two (1…524288/0x80000) | per-hex effective mask = OR of base + overlay rows (`00412950`, via bit-or helper `004740f0`); bit `0x100` tested at draw (`00442890`) to route page-8 tiles to the animated-water compositor; bit `0x8000` special-cased during resolve |
| 2 | `Description` | — | text | authoring label only — the parser has **no case for token 2**; never stored | `004131e0` switch skips case 2; used in this doc's pixel verification |
| 3 | `Page` (orig. `G Page`) | `+0x04` | int | 0-based sheet page, range 0–17: file `hex{Page+1}.lbm` / `nhex{Page+1}.lbm` (and `half{Page+1}`/`nhalf{Page+1}` at half scale) | `render_LoadHexTiles` `00441cc0` matches `+4 == page`; `render_ReloadTileSprite` `00441f70` builds the filename from `+4 + 1` |
| 4 | `X` (orig. `Graphic X`) | `+0x08` | int | cell **column** 0–8 in the sheet's fixed 9×8 cell grid (70 px steps; 35 px in half sheets) | cell-index formula below; corpus max 8 |
| 5 | `Y` (orig. `Graphic Y`) | `+0x0c` | int | cell **row** 0–7 (60 px steps; 30 px in half sheets) | cell-index formula below; corpus max 7 |
| 6 | `Pattern` | `+0x10` | int | 7-digit neighbor-pattern code (digits 0/1/2/9), stored as plain `atoi` | matched by the pattern.c auto-tiler (`00411fb0` via digit-compare helper `00499010`) to pick a row for a hex given its surroundings |
| 7 | `BasePat` | `+0x14` | byte[4] | up to 4 comma-separated one-byte base-pattern codes (default 99) | byte-wise equality test in the `00411fb0` match loop |
| 8 | `Overlay` | `+0x1c` | int | overlay class (0 = base tile) | `== 0` required in `00411fb0`'s base-tile match path |
| 9 | `Road pat` | `+0x20` | int[4] | up to 4 comma-separated 7-digit road patterns (default 5555555 = 0x54C563) | parser case 9; pattern.c matching |
| 10 | `Coast` | `+0x30` | int | 7-digit coast pattern | tested via `00499010` at `00411fb0` |
| 11 | `Stream` | `+0x34` | int[4] | 4 comma subfields (default 5555555) | parser case 0xb |
| 12 | `Rail` | `+0x44` | int[4] | 4 comma subfields (default 5555555) | parser case 0xc |
| 13 | `Wall` | `+0x54` | int | 7-digit wall pattern | parser case 0xd |
| 14 | `Fort` | `+0x58` | int | 7-digit fort pattern | parser case 0xe |
| 15 | `Rocky Knoll` | `+0x5c` | int | 7-digit rocky-knoll pattern | parser case 0xf |

The four list columns (7, 9, 11, 12) are read with `loader_GetSubField` (`00475560`). It keeps only the digits and `-` of each comma-separated piece, so the quoted lists (`"2,4"`) read as numbers. The parser always fills all four entries, and a piece past the last comma reads 0: `9090090` loads as `{9090090, 0, 0, 0}`. The defaults (99 and 5555555) survive only when the row ends before the column, because `strtok` then never reaches it.

Runtime-only record fields (never read from the file): `+0x60` map-used flag (set by pattern.c `004128b0` for every row the current 100×100 map references as base or overlay), `+0x64` (zeroed at initial load, role unpinned), `+0x68` pointer to the extracted 35×30 half-tile pixels, `+0x6c` pointer to the extracted 70×60 full-tile pixels.

## The sprite-cell mapping (the Task 20 question)

`Page`/`X`/`Y` are **cell-grid coordinates, not pixel rects**. Cell geometry is hardcoded (Task 11's finding stands): `render_LoadHexTiles` (`00441cc0`) cuts every sheet into a fixed 9×8 grid of 70×60 (`0x46×0x3c`) cells — 72 per page, 1296 total across the 18 pages — registered consecutively into `g_TileCellsFull` (`0058f1c0`, 0x28-byte records; half-scale twins at 35×30 in `g_TileCellsHalf` `0059bc40`). A TILEINFO row addresses its cell as:

```
cellIndex = (Page*9 + X)*8 + Y          # 00442890, 004422c0, 00442c70
pixel rect in hex sheet  = (70·X, 60·Y, 70, 60)
pixel rect in half sheet = (35·X, 30·Y, 35, 30)
```

So TILEINFO **does** determine which rectangle each tile id draws from — as a grid address — while the rectangle's size/origin arithmetic never leaves the code.

**Load-time extraction.** After cutting, `render_ExtractTileSprite` (`004422c0`) runs for every map-used row (`+0x60`) of the current page: it copies the row's cell out of the sheet into a standalone buffer (`0x1068` = 70×60 bytes → row `+0x6c`; `0x41a` = 35×30 → `+0x68`, via `render_CopyPixelRect` `00443940`) and publishes that buffer into the cell record's `+0x24` draw pointer. In game mode the decoded 640×480 sheets are then **freed** — the per-tile copies are the only draw source (which is why unused tiles need no memory, the point of the `+0x60` selection). `render_FreeUnusedTileSprites` (`00441c60`) garbage-collects copies when the map changes; `render_ReloadTileSprite` (`00441f70`) re-decodes one page on demand if a needed copy is missing in game mode.

**Draw path.** `render_DrawMapHex` (`00442890`) reads the hex's cached base row index, asserts it `< gNumTiles` (drlgraph.c 0x1ce), computes `cellIndex` from the row's `Page/X/Y`, and blits via `render_DrawTileCell` (`00443730`) → `render_CopyPixelRectTransparent` (`004437d0`, all terrain cells are registered color-0-transparent). Up to 4 overlay rows draw on top the same way (page-8 rows with `TerrFx` bit 0x100 are first composited through `render_ComposeAnimTileCell` `00442c70`), then the hex's terrain-mod cell (`g_TerrainModCells` `005155a0`, indexed by mhx.md field 16) and unit layers. `render_DrawMapHexHalf` (`00442ec0`) is the zoomed-out twin over the 35×30 cells. Sheet variant selection (`hex%d` vs `nhex%d`) comes from the current turn-schedule entry (`007d0d20 + idx*0x14` field == 1), not from TILEINFO.

## Pixel verification

Rects implied by `(70·X, 60·Y, 70, 60)` were cropped from the shipped sheets with a scratch IFF-PBM decoder and eyeballed (images not committed):

| Row (id) | Description | Page → sheet | X,Y → rect | Result |
|---|---|---|---|---|
| 440 | City | 6 → `HEX7.LBM` | 0,0 → (0,0,70,60) | complete hexagonal city tile (buildings, roads), exactly framed |
| 472 | Water | 6 → `HEX7.LBM` | 4,0 → (280,0,70,60) | full water hex, exactly framed |
| 880 | Rail Bridge | 12 → `HEX13.LBM` | 1,0 → (70,0,70,60) | rail-bridge overlay sprite centered on color-0 (transparent) background |
| 1160 | Fort | 16 → `HEX17.LBM` | 0,0 → (0,0,70,60) | fort earthworks hex outline, exactly framed |

All four frame a coherent sprite matching the row's `Description`.

## Reconciliation with Task 11 (render.md)

Task 11's reading — geometry hardcoded 70×60, "TILEINFO = selection/post-process only" — is **refined, not overturned**: the grid geometry is indeed code-fixed and `+0x60` is indeed a selection flag, but `Page/X/Y` are the tile-id → sheet-cell mapping (so TILEINFO does pick each tile's rectangle, by grid address), and the "post-process" `FUN_004422c0` is sprite **extraction** (standalone pixel copies enabling sheet freeing), not shadow/mask generation. Half-tile cell size is confirmed 35×30.

## Open questions

- `+0x64` runtime field: zeroed at initial load, no writer found in the traced paths.
- The 7-digit pattern codes' per-digit semantics (7 slots ≈ 6 hex sides + center, echoing mhx.md's bitfield-shaped fields) are not decoded; the pattern.c matcher (`00411fb0` and its ~60 sibling functions on `g_TileInfoTable`) is characterized only at the mechanism level (auto-tile row selection).
- `nhex`/`nhalf` ("N-") sheet trigger: pinned to turn-schedule entry field == 1, but what that field encodes (night turns?) is a state-lane question.
- Pages hold 72 cells but some pages have up to 78 rows — multiple rows can share a cell (variants differing only in pattern columns); not corpus-audited.

**Status:** parsed ✓ (Stage 2, spread.md); semantics: **full** — all 16 columns named (15 stored + `Description` confirmed ignored), record offsets, cell-mapping formula, and the load/extract/draw pipeline code-pinned Stage 3 with pixel verification.
