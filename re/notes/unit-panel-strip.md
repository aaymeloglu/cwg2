# Unit panel compact strip: figurines, icons, meters (Stage 31 pins)

Scope: what `ui_DrawUnitStatBlock` (`0049d120`) paints inside the stat sub-rect
`{77,3,145,60}` (left panel) / `{90,3,145,60}` (right panel). All offsets below
are relative to that sub-rect's origin (`DAT_005f44ec[rect] + param_4/param_5`,
battlefield.md Task 11 geometry pin). "Panel 0/1" = left/right panel
(`param_1 == 0x34b` / `0x34e`); the left panel is the Confederate one.

## The sheet was never a dead end

battlefield.md's Round-3 "figurine sheet `DAT_00582120` is runtime-populated by
code outside the corpus" verdict is wrong. `FUN_004554b0` (GAME_DISPLAY.C:0xe9f)
loads `scrnpart.lbm` into `DAT_005e1738` and `weappart.lbm` into `DAT_005e1740`,
slices SCRNPART into `DAT_005815d0`, then calls `FUN_00455140`, which slices
WEAPPART into `DAT_00582120`. The address is passed as a call argument
(`PUSH 0x582120`), so the Round-3 xref scan listed `FUN_00455140` among the
"consumers". `FUN_00455ce0(sheet, &ctr, x, y, w, h, transparent, max)` only
records a rect; `FUN_004b4950(count, sheet, image)` binds the pixels.
`transparent != 0` means colour 0 is transparent (render.md, `sprite_PutSprite`).

## WEAPPART.LBM cells (`FUN_00455140`), all 20x52 (`0x14 x 0x34`), opaque

Six 4-frame groups, x running left to right in 20px steps from 0:

| x | frame table | used for |
|---|---|---|
| 0..79    | `DAT_004f2d18[0..3]` | panel 0, org figurine |
| 80..159  | `DAT_004f2d10[0..3]` | panel 0, health figurine |
| 160..239 | `DAT_004f2d08[0..3]` | panel 0, morale figurine |
| 240..319 | `DAT_004f2d50[0..3]` | panel 1, org figurine |
| 320..399 | `DAT_004f2d48[0..3]` | panel 1, health figurine |
| 400..479 | `DAT_004f2d40[0..3]` | panel 1, morale figurine |

Day row y=`0xbb` (187) fills frames `[0..3]`; night row y=`0xf0` (240) fills
`[4..7]` of the same tables, same x.

Unit-type cards: panel 0 `DAT_004f2d20`, x = 0 + 20k; panel 1 `DAT_004f2d58`,
x = `0x104` (260) + 20k; k = 0..12. Day row y=`0x139` (313) -> frames
`[0..12]`; night row y=`0x16e` (366) -> frames `[13..25]`.

## SCRNPART.LBM cells used by the strip (`FUN_004554b0`)

| table | src x,y | w x h | transparent | role |
|---|---|---|---|---|
| `DAT_004f2ce4/ce8/cec` | `0x228`, `0x5f`/`0x71`/`0x82` | 28x18 / 28x17 / 28x17 | no | panel 0 icon column: boot / blank (supply) / rifleman |
| `DAT_004f2cf0/cf4/cf8` | `0x244`, same ys | same | no | panel 1 icon column |
| `DAT_004f2cfc` / `d00` | `0x260,0x5f` | 3x52 | no | meter frame, panel 0 / 1 (same cell) |
| `DAT_004f2d74/d78/d7c` | `0x266`/`0x269`/`0x26c`, `0x5f` | 3x1 | no | meter fill rows: low / mid / high colour |
| `DAT_004f2d80` / `d84` | `0x270` / `0x274`, `0x5f` | 4x1 | no | strength bar fill: effective / current-men layer |
| `DAT_004f2d9c` / `d98` | `0x266` / `0x26b`, `0x60` | 5x12 | yes | panel 0 supply pip: full group / single |
| `DAT_004f2da0` / `da4` | `0x273` / `0x278`, `0x60` | 5x12 | yes | panel 1 supply pip: full group / single |

## Stat-block plate (`FUN_0049afd0`, `FUN_00478560`, `0044e0be`)

Each panel's WM_CREATE fills its own 4-row table {id, base frame, state},
stride 12 (`DAT_005286c0` for Unit1). `FUN_004554b0` slices
`DAT_004f2cb4[0..3]` as 145x60 (`0x91 x 0x3c`) opaque SCRNPART cells at
x = 0, `0x91`, `0x122`, `0x1b3` on y = `0x99`, and `[4..5]` at x = 0, `0x91`
on y = `0xd5`. The stat-block row's base is `DAT_004f2cb4[0]` for the left
panel (`FUN_00478560`, `ui_Unit1WndProc`) and `[3]` for the right
(`0044e0be`, `movsx byte [0x4f2cb7]`), so by state:

| state | left panel | right panel |
|---|---|---|
| 0 | (0,`0x99`) | (`0x1b3`,`0x99`) |
| 1 compact | (`0x91`,`0x99`) | (0,`0xd5`) |
| 2 expanded | (`0x122`,`0x99`) | (`0x91`,`0xd5`) |

The two compact cells are pixel-identical; each panel uses its own.
`FUN_0049afd0` (`0049afd0.c:113-120`) draws `sprite_PutSprite(base + state)`
at the sub-rect origin before the element's contents, but returns before any
blit when the panel has no unit (`0049aff5-0049b059`), so an empty panel
draws no plate. State is `DAT_005286c8[row*3]`: `FUN_0047b590` resets it to
0; `ui_DrawUnitStatBlock` sets it to 1 (`0049d120`,
`(&DAT_005286c8)[param_2 * 3] = 1`); 2 is the expanded view, whose plate
belongs with the out-of-scope parchment layout.

## Draw list of `ui_DrawUnitStatBlock` (`0049d120`), in paint order

1. Icon column (`0049d120:0x524-0x526`): boot at (+3,+4), blank at (+3,+0x16),
   rifleman at (+3,+0x27).
2. MP number at (+0,+7), only if `movePoints < 20000`; field width 3.
3. FP number at (+10,+0x2f), field width 3 (Own/Enemy estimate, already ported).
4. Type card at (+0x73,+4): frame `cards[FUN_0049da50(unit)]`.
5. Strength number at (+0x73,+0x30), `combat_DrlEffectiveStrength`, field width 4.
6. Morale figurine at (+0x58,+4): `morale[FUN_0049daf0(unit)]`.
7. Org figurine at (+0x20,+4): `org[FUN_0049dc70(unit)]`.
8. Health figurine at (+0x3c,+4): `health[FUN_0049dbb0(unit)]`.
9. Supply pips `FUN_0049dd30` at y+0x1a: `supply/5` full-group pips from
   x+7 stepping 5, then `supply%5` single pips continuing, stepping 3.
10. Meters `FUN_0049c3f0`: a frame cell at (+0x6d,+4), (+0x51,+4) and
    (+0x35,+4), then fills (below).
11. Strength bar `FUN_0049c310` at (+0x88,+0x2e) (below).

Before step 1, the original writes `combat_DrlRecomputeUnitMorale(unit)` into
stat9 on every paint (`0049d120:0x51f`). The port refreshes morale at the
events that change it (`rules::refreshUnitMorale`); no change this stage.

## Selectors (disassembly-checked; Ghidra's C for the ladders is garbled)

Each reads one record field directly (`[table + idx*0xf8 + off]`), so the
stat identities are exact: `0049dc70` +0x74 = stat7 Org, `0049dbb0` +0x78 =
stat8 Health, `0049daf0` +0x7c = stat9 Morale.

| selector | tier 0 | tier 1 | tier 2 | tier 3 |
|---|---|---|---|---|
| `0049dc70` org     | 0..55 (`<=0x37`) | 56..65 (`<=0x41`) | 66..86 (`<=0x56`) | 87..100 (`<=0x64`) |
| `0049dbb0` health  | 0..40 (`<=0x28`) | 41..60 (`<=0x3c`) | 61..86 (`<=0x56`) | 87..100 (`<=0x64`) |
| `0049daf0` morale  | 0..45 (`<=0x2d`) | 46..60 (`<=0x3c`) | 61..71 (`<=0x47`) | 72..100 (`<=0x64`) |

A value outside 0..100 falls through with the raw value and trips the
`ret_val >= 0` / `< 4` asserts; the port clamps to 0..3. battlefield.md's
older "~0-40/41-60/61-86/87-99 for all three" table is superseded.

`0049da50` (type card): `UNITTYPE.TXT` row `[record+0x60]` (resolved type
index), field `+0x60` (stride 100), clamped to 0..13. The assert wants `< 13`;
13 would select the next row's frame, a harmless quirk.

Night: each selector adds 4 (figurines) or 13 (cards) when
`g_CurrentPhase != 0x3da` and the turn-schedule night flag
(`DAT_007d0d20[g_TurnScheduleIndex*0x14] == 1`) is set: the same flag that
picks `NTERRAIN.LBM`. Phase `0x3da` is the weapons screen, never the battle HUD.

## Meters (`FUN_0049c3f0`, `FUN_00479fd0`, `FUN_0047a0c0`)

`FUN_00479fd0(value, fillCell, x, y, step=-1)` stamps `(value+1)/2` copies
of the fill cell (when `value > 0`), starting at y and moving up one row each:
a bottom-up vertical bar. All three meters start at y+0x37:

- (+0x35) Org: value stat7, colour `FUN_0047a0c0(stat7)`.
- (+0x51) Health: value stat8, colour `FUN_0047a0c0(stat8)`.
- (+0x6d) Morale: value stat9, colour `FUN_0047a030(unit)`.

`FUN_0047a0c0`: `<0x28` -> `d74`, `0x28..0x3b` -> `d78`, `>=0x3c` -> `d7c`
(already ported as `statBarTierColor`'s cutoffs). `FUN_0047a030` is partly
unported (battle_hud.cpp's `kMoraleBarFixedIndex` citation); the port keeps
one fixed cell for the morale fill, now the mid cell `d78`.

## Strength bar (`FUN_0049c310`, disassembly-checked)

Two layers, both through `FUN_00479fd0` at (+0x88,+0x2e), step -1 (vertical):

1. `men * 84 / origMen` (record +0xbc / +0xb8; 84 when origMen == 0), cell `d84`.
2. `combat_DrlEffectiveStrength * 84 / origMen` (84 when origMen == 0), cell `d80`.

battlefield.md's Stage 8 table calls this bar "horizontal"; it is vertical.

## Panel digits (`FUN_004d6520`, `render_BuildFontFixed`)

The three numbers use `DAT_005e0640` = `render_BuildFontFixed(FONTS.LBM,
0, 0x19, 6, 8)`: a fixed 6x8 cell strip of black digits 0-9 plus a blank
11th cell, at FONTS.LBM (0,0x19). `FUN_004d6520(text, font, fb, x, y,
width, ...)` pads `width - len` blank cells on the left (right-aligns in a
`width`-cell field), then draws digit glyphs; non-digits draw the blank cell.
