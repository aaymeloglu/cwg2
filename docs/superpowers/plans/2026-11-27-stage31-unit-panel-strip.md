# Stage 31: unit panel compact strip (figurines, icons, meters)

Scope agreed with Andy 2026-11-27: replace the compact view's port-invented
O/H/M bars and gold strength box with the original's strip; drop the gold box
from the expanded view (its text layout stays). The orders icon is already
ported (Stage 11). The original's expanded parchment view is out of scope.

Pins: `re/notes/unit-panel-strip.md` (every fact below cites it).

One lane: every task touches `engine/src/shell/screens/battle_hud.{h,cpp}` and
`engine/tests/battle_hud_test.cpp`. Tasks run in order.

## Task 1: load WEAPPART.LBM

- `BattleHud::load` also loads WEAPPART.LBM, best-effort like the other sheets
  (missing sheet: the strip draws nothing, no crash). Reuse the existing
  sheet-loading path that loads SCRNPART/NTERRAIN.
- Pins: "The sheet was never a dead end".

## Task 2: digit field

- Draw MP / FP / strength with the fixed 6x8 digit strip at FONTS.LBM (0,0x19),
  right-aligned in a 3/3/4-cell field, at the pinned offsets. Find how
  `ctx.smallFont` gets FONTS.LBM and reuse that image rather than decoding it
  again. If FontAtlas can carve a fixed strip with an existing CarveSpec
  option, use that; otherwise a small helper next to the panel code.
- Pins: "Panel digits", draw list steps 2, 3, 5.

## Task 3: compact strip

- Icon column, the four figurines (selectors + night offset), supply pips,
  three meters, strength bar, in the pinned paint order and offsets, per panel
  (left panel = Confederate tables, right = Union).
- Selectors as pure functions (unit stats in, frame index out), so tests pin
  the ladders without a framebuffer. Type card reads UNITTYPE `+0x60` through
  the already-attached `unitTypes_` table; find the column name the codebase
  already uses for that field.
- Night: the same flag that already picks NTERRAIN in `load(paths, night)`.
- Meter colours: reuse `statBarTierColor`'s cutoffs, mapped to the three SCRNPART
  fill cells; morale keeps its fixed-colour proxy (now the mid cell), with the
  existing citation updated.
- Remove the O/H/M bars, their letters, `drawStatBar` if nothing else uses it,
  and the gold strength frame. In the expanded view keep the strength number
  (same font and field), with no frame.
- Missing WEAPPART or SCRNPART: skip that art, keep the numbers.

## Task 4: notes and tests

- battlefield.md: correct the Round-3 dead-end verdict, the "41/61/87 for all
  three" figurine table and the "horizontal" strength bar, each with a pointer
  to `unit-panel-strip.md`. Keep it short.
- Update the class doc in `battle_hud.h` ("Deferred ... figurine-strip sprites").
- Replace the battle_hud tests that assert the old bars/gold box with tests for:
  selector ladders at each boundary, night offset, type-card clamp, supply pip
  counts/positions, meter heights, strength bar heights, digit right-alignment,
  and the expanded view having no frame.
- Fidelity check: render BULL1 unit 1003's left panel at scenario load and
  compare its strip with `re/oracle/13-battle-hud-selected-unit.png`
  (2x Retina capture). Report the comparison (screenshot side by side).

## Review and audit

One reviewer for the lane (fidelity + quality), then one whole-stage audit
against the binary. Then PR.
