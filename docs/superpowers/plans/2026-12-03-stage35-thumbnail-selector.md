# Stage 35: the terrain thumbnail cell selector (#141) and the oracle 13-23 scenario re-check (#147)

Scope was agreed with Andy as #141 plus #147. #134 (the night sheet) is a later stage: it needs #146,
so `BattleHud::load(paths, night)` is left alone. The pins are in `re/notes/unit-panel-strip.md`
"Stage 35 pins".

There is one lane, worktree `/Users/aaymeloglu/git/cwg2-stage35`. Tasks run in order.

## Task 1: TRANSFX Graphic id
- `TransFxRow` gains `graphicId`, column 2 "Graphic id", read by name in `parseTransFx` like `index` and
  `losBlock`.
- Pins: "Cell selector", the Table bullet (row +8 = column 2).
- Test: the parser reads the column (terrfx_test), and on the corpus 33025 → 3, 257 → 2, 289 → 18.

## Task 2: the selector and the draw
- A pure `terrainThumbCell(const MapHex&, const TransFxTable&)`, exported beside `weaponPictureCell`:
  `find(u2)`'s Graphic id, cell 0 on a miss. A Graphic id outside 0..21 also gives cell 0 (none ships).
- The draw gates on `transFx_` and the terrain sheet instead of `tiles_`. A table miss draws cell 0.
  No table, no sheet, or no hex draws nothing.
- Delete the proxy: `kTerrFxCellTable`, `kTerrFxPriority`, `terrainThumbCellIndex` and their comments,
  and `TileSet::infoTable()` (no other user). `effectiveTerrFxMask` stays for the tests that build u2
  from tiles, with its "presentation proxy" doc corrected.
- Pins: "Cell selector", "Hex 6134 check", "Oracle shots with a thumbnail".
- Tests:
  - rewrite the priority test: u2 0x8101 with a combo row gives that row's cell; a table of single-bit
    rows only gives cell 0 (no decomposition); u2 wins over tileId/list3; a miss draws cell 0;
  - a cell past the first sheet row (18) for the row/column math;
  - corpus: BULL1 1003 → 3, BULL2H 1015 → 2, BULL2H 2006 → 18, BULL2H 1020 → 3, through the real loaders;
  - the "no TileSet" test becomes "no TRANSFX table".
- Mutation check (scripted, `CWG2_DATA` set, non-empty baseline): Index or LOS column for Graphic id,
  miss draws nothing, the TILEINFO mask for u2, bit decomposition.

## Task 3: oracle 48 thumbnail interior (time-boxed)
- Extend the oracle-48 border check to the 71x30 inside, if the capture's colours map one to one onto
  palette indices from evidence other than the asserted cell. Otherwise drop it and say why.

## Task 4: notes and #147
- `battlefield.md` Item 2: mark the proxy superseded and point at the pins.
- #147: shots 13-23 are BULL2H. Potomac Army is BULL2H 1015 at (69,46), next to Lookout Hill (68,46).
  Check each BULL1 citation of shots 13, 23 and 26 against BULL2H's map and add a `> **Wrong
  (Stage 35):**` banner where the conclusion changes (Camera-after-OK, Round-3 camera, Round-4 §3-4,
  Round-5 Target 1, Round-2 HUD, Item 2). Report the measured residual as measured.
- Constants: `Camera::kHalfSpanX/Y` are disassembly-derived; check, don't change.
- Tests and code comments derived from the misattribution: the "unresolved" camera comments in
  `battle_screen.cpp` and `battle_screen_test.cpp`; add a BULL2H corpus case (opening selection 1015,
  scroll (63,43)) if `findFirstPlayerUnit` picks 1015; the oracle 17 portrait test loads BULL1 for a
  BULL2H shot (the leader rows are identical), so switch it to BULL2H 1006/2006.
- Stale proxy text elsewhere: `terrfx.h`, `spread.md`, ledger S14-1, `unit-panel-strip.md` (border
  paragraph), the oracle-48 border fixture header.

## Task 5: ledger folds
- Fired by touching `battle_hud.cpp` / `terrfx.cpp`: S33-1, S33-2, S15-D20. Fold each or record why not.

## Review and audit
- One lane review, then the whole-stage audit against `FUN_0049b720`, `FUN_0049b890` and `00413550`.
