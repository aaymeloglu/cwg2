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
`(&DAT_005286c8)[param_2 * 3] = 1`); 2 is the expanded view ("Expanded
view" below).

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

## Expanded view (Stage 32 pins)

Offsets below are absolute roster-record offsets (`[0x7d0fc0] + unit*0xf8 + off`,
from the disassembly; Ghidra's `unk_0x4 + N` is `+N+4`). Text calls are
`FUN_004d5bc0(colour=-1, text, font, fb, x, y, clip=0, align)`: align 0 = left
at x, 1 = centred on x, 2 = right-aligned with the right bound at x-1
(`004d5bc0.c`). Measured in oracle 48 (an exact 2x of a 630x450 crop; stat
plate origin native (70,367), leader plate (-1,368), panel origin (-7,364)),
align-2 text's last ink column is x-2 (the glyph's trailing gap).

### Three toggles per panel, not one

Each panel has rows 0 portrait, 1 stat block, 2 terrain, 3 charge
(`ui_Unit1WndProc` `00478560` WM_CREATE ids 0..3; right panel `0044e000`, rows
4..7). Clicks (`state_BuildPhaseControls` `0043d060`, each zone = the whole
element rect):

| row | left zone / right zone | element | hover id -> string |
|---|---|---|---|
| 0 portrait | `0x35f` / `0x361` | `0x34a` / `0x34d` | `0x3e9` / `0x3fb` -> 104 "Toggle Leader Data" |
| 1 stat block | `0x350` / `0x351` | `0x34b` / `0x34e` | `1000` / `0x3fa` -> 103 "Toggle Unit Data" |
| 2 terrain | `0x360` / `0x362` | `0x34c` / `0x34f` | `0x3eb` / `0x3fd` -> 106 "Toggle Terrain Data" |

Hover strings: `input_HandleMsgBarCommand` (`0042a150`) maps `1000`/`0x3fa` to
cache slot `DAT_005e0c48` (id 103), `0x3e9`/`0x3fb` to `DAT_005e0c4c` (104).
WM_LBUTTONDOWN (gated by `FUN_004869b0(1)`) sends `0x502` with the zone id;
`0x502` calls `FUN_00478b00(row)` (`00478560`, `0044e000`). `0x350` also calls
`input_ResetMsgBarText`. `FUN_00478b00`: `new = 2 - (state == 2)` (1<->2; 0
goes to 2), stored in the row state and in a persisted copy (`DAT_004f6be0/
be4/be8` left rows 0-2, `DAT_004f6bd4/bd8/bdc` right rows 4-6; all initialised
1 in the exe image). WM_CREATE restores the persisted copies when the panel has
a unit, else 0 (`FUN_0047b590` left, `FUN_0047b510` right).

The port has one flag per side (`expandedView_`) toggled by a left click on the
stat rect (`battle_hud.cpp` handleEvent). The original needs two per side for
this scope (row 0, row 1); row 2 (expanded terrain, `FUN_0049b420`) is not
pinned here.

### Name strip text swaps (`FUN_0049aa30`, DRL path)

Positions unchanged (leader name (7|0x14, 0x3f), unit name (0x71|0x7e, 0x3f),
font `DAT_005f28d4`).

- Leader slot: if row 0 state == 2, `g_RankTable[leader+0x64]*0x2c + 4`, the
  rank name (leader +0x64 = resolved RANK.TXT index, `00408b70`); else
  `leader + 4`, the name. `leader` = `FUN_0044b7a0(unit)` (below).
  Oracle 48: "Brigadier Gen" = rank 1008 of P.G.T. Beauregard (BULL1.LDR).
- Unit slot: if row 1 state == 2, roster `+0x34` = .UDT field 3
  `commandStructure` (`00405ff0`: field 2 -> `+0xc`, field 3 -> `+0x34`); else
  `+0xc`, field 2 `name`. Oracle 48: "1st Corps" = BULL1.UDT unit 1003
  "Potomac Army", field 3.

### Stat block: `ui_DrawUnitStatBlockExpanded` (`0049c5e0`)

Called instead of `ui_DrawUnitStatBlock` when row 1 state == 2
(`ui_DrawStatBlockElement` `0047a5c0`). It replaces the compact strip
entirely: no MP/FP/strength numbers at the compact positions, no figurines.
Unit pick and own/enemy flag as in the compact view (`0049c5e0` head; own =
the current player's `DAT_005e1730`). Returns before drawing if
`FUN_004b79b0(unit) == 0` (`0049c68e`): the fog-of-war visibility gate
(true at once when the no-fog byte `DAT_005f3dfb` is 0, else it reads the
visibility record at roster `+0xf4`). A no-op in the port, which is ruled
all-visible (`orders.md`, the `4b79b0` row of the movement table).

Plate: SCRNPART (`0x122`,`0x99`) left / (`0x91`,`0xd5`) right (table above). The
"->" between the #Men values and the column rule are plate art.

Paint order, positions relative to the stat sub-rect origin:

1. Morale refresh: `combat_DrlRecomputeUnitMorale(unit)` -> `+0x7c`
   (`0049c6c8-0049c6e3`), every paint. Issue #103's territory; recorded only.
2. Weapon picture (`0049c719-0049c746`): `render_DrawTileCell(&DAT_005193e0 +
   pic*0x28)` at (+3,+4). `pic = FUN_0049d760(unit)` = weapon `+0x74`, which
   `loader_ReadWeaponTable` stores as WEAPON.TXT col 11 (Graphic ID) **minus 1**
   (`00406960.c:122`); asserts 0..0x3e. Sheet: `ui_LoadWeaponPortraits`
   (`0049a820`) slices **WEAP_SML.LBM** into 63 cells of 128x19, cell i at
   (128*(i/21), 19*(i%21)), transparent flag 1 (colour 0). Weapon record =
   `g_WeaponTable + roster[+0x68]*0xdc`. Oracle 48: graphic 29 -> cell 28 at
   (128,133), exact match at (+3,+4).
3. Weapon text, font `DAT_005e0660` (`render_BuildFont(FONTS.LBM, 0,0x23, 300,
   0x2c, 10,9,9)`; the port's `kSmallFontSpec`). Name = weapon `+0x34`
   (col 4, Nickname), drawn with `FUN_004d5760` (`0049c7ab` / `0049c881`;
   preserve ink, kerned), not `FUN_004d5bc0`; the number pair is
   `FUN_004d5bc0` align 2. Branch on weapon `+0x8c` (col 17, Range), `0049c770`:

   | case | name at | (+0x8d, +5), align 2 | (+0x8d, +0xe), align 2 |
   |---|---|---|---|
   | Range <= 1 | (+0x26, +0xe) | `"%d"` Power `+0x5c` (col 5) | `"%d"` HandtoHand `+0x60` (col 6) |
   | Range > 1 | (+0x26, +5) | `"R %d"` Range `+0x8c` | `"AP %d"` Power `+0x5c` |

   Literals: `004ed338` = `25 64 00` "%d"; `004faba4` = `52 20 25 64 00` "R %d";
   `004fab9c` = `41 50 20 25 64 00` "AP %d". Ghidra drops the sprintf values
   and the align arg 2 of the first two draws (`0049c7d5`, `0049c8a4`,
   `0049c917`, `0049c844`). Oracle 48: "Palmetto & Saber" (Range 0) at
   (+0x26,+0xe), "12" and "93" right-aligned to x+0x8c.
4. Labels, font `DAT_005e0660`, align 0; values, digit font `DAT_005e0640`
   via `FUN_004d6520` (right-aligned in `w` cells). All verified against oracle 48.

   | label (string id, cache addr) | label at | value | value at | w |
   |---|---|---|---|---|
   | Org (425, `005e1130`) | (+6,+0x1b) | stat7 `+0x74` | (+0x1e,+0x1b) | 2 |
   | Hlth (427, `005e1138`) | (+6,+0x25) | stat8 `+0x78` | (+0x1e,+0x25) | 2 |
   | Mor (428, `005e113c`) | (+6,+0x2f) | stat9 `+0x7c` | (+0x1e,+0x2f) | 2 |
   | Qual (429, `005e1140`) | (+0x2e,+0x1b) | stat10 `+0x84` | (+0x49,+0x1b) | 2 |
   | Exp (430, `005e1144`) | (+0x61,+0x1b) | stat11 `+0x88` | (+0x77,+0x1b) | 2 |
   | #Men (431, `005e1148`) | (+0x2e,+0x25) | origMen `+0xb8` | (+0x4f,+0x25) | 4 |
   | | | men `+0xbc` | (+0x73,+0x25) | 4 |
   | MP (432, `005e114c`) | (+0x2e,+0x2f) | movePoints `+0xa0`, only if < 20000 | (+0x3f,+0x2f) | 2 |
   | SP (433, `005e1150`) | (+0x51,+0x2f) | supply `+0x9c` | (+0x5f,+0x2f) | 2 |
   | FP (434, `005e1154`) | (+0x71,+0x2f) | `combat_FireEstimateForOwnUnit` / `ForEnemyUnit` | (+0x7f,+0x2f) | 2 |

   Value reads: `0049ca81`, `0049cb8b`, `0049cc95`, `0049cd2f`, `0049cdcc`,
   `0049ce69`, `0049cec7`, `0049cf64`, `0049d008`, `0049d0a7/0049d0ae`.
   Cache slot = id - 9 for these labels (`(addr - 0x5e0ab0)/4`; `0041a570`
   loads them with `FUN_0041cb10(0x1a9, 0x1a0)`, so the id - 1 rule does not
   hold here). Corpus: BULL1.UDT unit 1003 has
   field 10 = 81 (Qual), 11 = 64 (Exp), 20/21 = 43/43, 15 = 18 (MP), matching
   oracle 48. Supersedes battlefield.md's Stage 8 table: the second #Men value
   is current men, not `combat_DrlEffectiveStrength`; Qual/Exp = stat10/stat11.
5. Underlines (`0049c96e-0049ca34`, draws `0049cad6`, `0049cbe0`):

   ```
   L      = 0044aed0(unit)            // combat_DrlBuildLeaderInfluenceBlock
   f      = ((origMen - men) * 0.5 + men) / men      // 0.5 = _DAT_004ea548
   cap    = clamp(RoundToInt(L[+0x6c] * f * 1.4), 1, 99)  // 1.4 = _DAT_004ea550
   if stat7 == cap: draw strlen(Org text) x '-' at (+0x1d,+0x1f), font 005e0660
   if stat8 == cap: same for Hlth at (+0x1d,+0x29)
   ```

   Both comparisons use the same `L[+0x6c]` (`0049c9b9`, `0049c9da`).
   `DAT_004ffe2c` (0 in the image) selects the plain division; non-zero calls
   `FUN_004de1a7`, the FPU-emulation trampoline already ruled on in
   `orders.cpp` `applyRestDigInCap`. This is that function's cap exactly
   (`00466640`, same 0.5/1.4 values at other addresses): the underline marks a
   stat sitting at the leader cap. The '-' glyph inks one row at y+4 of its
   cell: oracle 48 lines at native y 402 (= +0x23) and 412, x +0x1d..+0x29.
   Oracle check: u7 81, men = origMen -> cap 99; Org 99 and Hlth 99 both
   underlined, Mor (no test) not.

### Leader box: `FUN_0049ba10` (portrait slot, row 0 state 2)

Called instead of `FUN_0049c080` (portrait) when row 0 state == 2
(`FUN_004798a0`). Plate (`FUN_0049afd0`, row 0 base + state): SCRNPART portrait
row, 6 opaque 69x58 cells at x = 0, 0x45, .., y = `0x5f` (`004554b0`, table
`DAT_004f2cac`); left base [0], right base [3] (`0044e000` `DAT_004f2caf`), so
state 2 = (`0x8a`,`0x5f`) left, (`0x159`,`0x5f`) right (same parchment box,
both checked). Positions relative to the portrait rect origin.

```
B = 0044b7a0(unit)   // raw leader record copy, +0x68/+0x6c/+0x70 clamped 1..99, no rescale
I = 0044b220(unit)   // input_BuildSelectedUnitInfo: rescaled, blended, clamped
row y:  Infl +5   Org +0x10   Loyl +0x1b   Hlth +0x26
label   (+0x20, y) align 2, font 005e0660, strings 424 / 425 / 426 / 427
value   (+0x22, y) FUN_004d6520 font 005e0640 w2: I+0x68 / I+0x6c / I+0x70 / B+0x78
delta   (Infl/Org/Loyl only) d = I - B at the same offset; drawn only if d != 0,
        at (+0x31, y) w2, or (+0x2f, y) when |d| > 9 and d < 0;
        font DAT_005f44dc (FONTS.LBM 0x92,0x19: olive digits) if d >= 0,
        DAT_005f4d64 (0xdb,0x19: red digits) if d < 0
pips    FUN_0049bf60, after the text (below)
```

Leader slots: +0x68/+0x6c/+0x70 = .LDR fields 6/7/8 (u6/u7/u8), +0x78 = field
10 health (`loader_ReadLdrLeaders` `00407040`: base `+0x90`, cases 6..10 ->
`-10..-6` dwords). This names the triad: **Infl = u6, Org = u7, Loyl = u8**.
Oracle 48: Beauregard (BULL1.LDR id 1000) f6/f7/f8/f10 = 86/81/83/99 = Infl 86,
Org 81, Loyl 83, Hlth 99; health 99 -> rescale identity -> no deltas, as shown.

`0044b220` vs `0044aed0` (the port's `leaderInfluenceValue`):
- Attached-org commander copy is gated: only if `side == g_CurrentPlayer` or
  that commander's leader `+0x8c` != 0 (`0044b220.c:28-31`).
- First echelon blend also needs the unit's org (`OrgTable[roster+0x8]`)
  `+0xd4` (level) != 0; the second needs level not 0 or 1. Both still need
  difficulty `DAT_005f3df8` != 0, as in `0044aed0` (unported, combat.h PORT
  BOUNDS).
- Same `FUN_0044b8b0` health rescale and 1..99 clamp.

`0044b7a0` has the same attached-commander gate but tests `+0x8c` of
`g_LeaderTable[unit index]`, not the commander's (`0044b805-0044b810`, `edx` =
the unit argument). Leader `+0x8c` = .LDR field 13 (case 0xd -> `piVar6[-1]`),
0 in all shipped data (`docs/formats/ldr.md`). Nothing writes it in a battle
(see "The leader `+0x8c` flag (#368)" below), so the gate is `side == current
side` in both.

#### The leader `+0x8c` flag (#368)

The only writer outside the `.LDR` reader is `00427f50(unit, v)` (a scan of
every `+0x8c` access near a leader-table load finds no other store:
`stage40-evidence/scan_leader_fields.py 8c`). It is unreachable in a
single-machine battle. None of its ten call sites runs once
`g_ScenarioLoaded` is set, outside modem play:

| call site | caller | why it never runs in a battle |
|---|---|---|
| `425c02`, `425f4b`, `426d75`, `426e37` | Combat.c `00425a30`, `00425c30`, `00426c90`, `00426d90` | reached only through `combat_DoCombatRule` `00422210` (combat.md "THE VERDICT") |
| `460d46` (v 0) | legacy move `00460550` | its callers are `0045f350` and the Combat.c `0042bd10` (combat.md "THE VERDICT") |
| `4b1525` (v 0) | corp.c `004b1320` | its only caller is the same `0045f350` (`45fc5b`) |

`0045f350` has three callers. The map click calls it behind
`g_ScenarioLoaded == 0` (`0045eae0.c:111-114`). `ai_CommitOrder` calls it at
`4c21bc` and `4c21d3`; that path is dead in the DRL engine. The modem thunk
`40c670` (← `456e18`, net case 0x18) also calls it. That last path is live
only in modem play, and it writes v = 0.
| `492c67`, `492e64`, `4937c5`, `49461b` (v 1) | `00492bc0`, `00492c90`, `004936e0`, `00494350` | these are `combat_DrlDoCombatRule` (`00492130`) cases 0x20, 0x1f, 0xb and 6. No call passes those rules: the 67 direct calls and the 13 calls through `00496e00` pass 1, 2, 3, 0xd–0xf, 0x12–0x1d (`pinsB-evidence/rule_census_368.log`). The 0xd–0x16 calls sit inside these dead handlers and their dead siblings. |

So the flag keeps its loaded value. `save_WriteLdrLeaders` (`00407920`,
case 0xd → `+0x8c`) writes it back unchanged. The shipped `SAVEGAME`
`TUTOR1.LDR` and `TUTOR2.LDR` hold 0 on every row, including TUTOR2, which
was saved at turn 23 after combat. The campaign leader merge carries the flag
(pins-reload §3), but it stays 0 there too.

The dead writer would have written the wrong record. Its scenario branch
(`427f8b..427fca`) reads `k = roster[unit].+0xc4`, the attached org index
(`408c15`; 0 for an unattached unit, because `004df330` zero-fills the
roster). It bounds `k` by `g_NumUnits`, not `g_NumOrgs`, then writes
`leader[roster[k].+0x70].+0x8c`, which is the leader of unit `k`. The intended
record is `leader[org[k].+0x68]`, the commander that `004d9180` and `0044b220`
test. The HARDEE1 oracle roster `re/dumps/dyntrace-oracle-w3` shows +0xc4 = 0
on every unattached unit. The legacy branch writes `g_CombatLeaderTable
+0x40`. The slip is harmless because the code never runs.

Pips (`FUN_0049bf60`): `v = roster +0xd4`; `n = v/2`; `big = n/5`, `small =
n%5`, but `big = 4, small = 0` when `v > 20`. Big pips: SCRNPART (`0x19f`,
`0x60`) 8x8, transparent (`DAT_004f2db8`), at x = +10, +18, .. (step 8), y +0x2e;
then x -= 2 and small pips (`0x1a7`,`0x60`) 8x8 transparent (`DAT_004f2dbc`),
step 7. Roster `+0xd4` = .UDT field 26 at load (`00405ff0` case 0x1a ->
`piVar6[0x11]`, range 0-10), then incremented by 1 or 2 per combat and capped at
40 (`0048e740:456,483`, `0048aba0`, `0048c510`, `0048dee0`,
`combat_DrlDoCombatRule:127`); no decrement found. Ported in Stage 41 (#140):
`BattleUnit::combatCounter`, stepped by `stepCombatCounters` (`rules/defenses_this_turn.h`) and drawn by
`BattleHud::drawLeaderBox`. The f26 load is a plain atoi with no range check (`40634a`). Oracle 48:
field 26 = 0, no pips.

### Unresolved

- ~~Who sends `0x502` with `wParam 0xffff`~~: pinned, "Stage 33 pins" below.
- ~~Row 2 expanded terrain (`FUN_0049b420`) not read~~: pinned below.
- ~~Whether the persisted toggle copies are saved~~: they are not. Their only
  readers and writers are `00478b00`, `0047b590` and `0047b510`, and no save
  code touches them. They start at 1 with each run of the exe.

## Stage 33 pins

Same conventions as the Stage 32 section: positions are relative to the
element's sub-rect origin (`DAT_005f44ec[idx*0x48] +8/+0xc` plus the panel
offset args, i.e. the port's `layout.<rect>` + panel origin).

### Row 2 expanded: `FUN_0049b420` (terrain slot, row 2 state 2)

Dispatch: `ui_DrawUnitPanelElements` (`0049afd0`) calls `FUN_004793b0` for rows
2/6; when `[0x4ec244]` (`g_ScenarioLoaded`) != 0 it calls `FUN_0049b420` if
`DAT_005286c8[row*3] == 2`, else `FUN_0049b890` (the compact thumbnail), with
the same five args (`004793c8-004793f8`; Ghidra drops them on the call).

Unit pick: as every other element (`49b427-49b4fe`): left `0x34c` = the
selected unit (`DAT_005e1730`) when `g_CurrentPlayer == 0`, else the defender
(`g_DefendingUnitNum`); right `0x34f` mirrored. Hex = roster `+0x8c`
(currentHex). With no unit it reads two uninitialised locals (`49b500/49b504`)
and normally returns at the `hex == -1` test; the port draws nothing. Then
`FUN_004b79b0(unit)` (fog gate; no-op in the port, all-visible).

Draw, in order (`49b52e-49b70b`):

1. **Thumbnail, unchanged.** `render_DrawTileCell(0, &DAT_00518690 + cell*0x28,
   fb, x+2, y+2, 0x280, 0)` with `cell = FUN_0049b720(hex +0xc)`: the identical
   call `FUN_0049b890` makes. The expanded view is the compact thumbnail with
   three text lines over it, not a replacement.
2. Text, all `FUN_004d5760(buf, DAT_005e05c8, fb, x, y, 0, 0)` (preserve ink,
   kerned, as the weapon name in the expanded stat block), at x = +7:

   | y | format (literal) | value |
   |---|---|---|
   | +4 | `"Height : %d"` (`004f6d04`) | hex record `+0x38` (`[8*i + 0x636378]`, stride 0xa8) = MHX field 6, the port's `MapHex::elevGrid` |
   | +0xc | `"Cvr : %d/%d"` (`004f6cf8`) | first `E+0x2c` (Natural), then `E+0x28` (Prepared). Pushes at `49b66f-49b676`: `[ebx+0x28]` first, `[ebx+0x2c]` last, so the first `%d` is `+0x2c` |
   | +0x14 | `"Morale : %d"` (`004f6cec`) | `E+0x38` (TERRFX col 16 Morale) |

   `E = state_BuildTerrainEffects(roster + unit*0xf8, hex record)` (`00414c40`,
   call `49b5a1`): the panel unit's own class and formation at its own hex.
   The Cvr line is skipped when `unit < 0` (`49b66a`), which only the
   uninitialised path can reach.
3. Returns 0. No hover or extra assets.

Font `DAT_005e05c8` = `render_BuildFont(FONTS.LBM, 0, 0x7d, 300, 0x86, 10, 9, 9)`
(`0049fa20:29`). Ink: body 127 (255,231,103), shadow 112 (19,7,0). **No port
carve exists.** `kNameplateFontSpec` is row 0xac: same glyphs (fonts.md), but
recoloured (114 body, 126 shadow), so it can't be reused. This needs a new
`CarveSpec {0, 0x7d, 300, 0x86, 10, 9, 9}`.

Plate (`0049afd0` base+state): terrain row cells `DAT_004f2cbc[0..5]` =
SCRNPART 75x34 (`0x4b x 0x22`) opaque, at x = `0x4b*i`, y = `0x111`
(`004554b0.c:60-66`). The base is [0] left and [3] right (`00478560:34`,
`0044e000:30` `DAT_004f2cbf`). State 1 is cell 1 (`0x4b`,`0x111`) left and
cell 4 (`0x12c`,`0x111`) right; state 2 is cell 2 (`0x96`,`0x111`) left and
cell 5 (`0x177`,`0x111`) right. Pixel check: cell 1 == cell 4 and cell 2 ==
cell 5. Cells 1 and 2 differ only inside the 71x30 inner area at +2,+2, which
the opaque thumbnail covers, so the state-2 plate shows no visible change.
Ported in Stage 33: the port draws the row's plate (state 1 or 2) at the
sub-rect origin when the panel has a unit, then the thumbnail at +2,+2, so the
plate's 2px border shows. That border matches oracle 48 and oracle 17
(left panel) exactly. Since Stage 35 the whole slot, border and thumbnail,
matches oracle 48 (`oracle48-left-terrain-slot.pgm`).

Port mapping: the values are `terrainEffectSum(bu, unitTypes, map, tileInfo,
terrFx, transFx, bu.hexId, &TerrFxRow::coverNatural / coverPrepared / morale)`
(`rules/movement.h`; it already folds in the `.TMD` overlay, cols 0/3/4)
and `MapHex::elevGrid`. `BattleHud` holds only `unitTypes_`/`weapons_`
(`attachCombatTables`) and the TileSet. The terrain tables `tileInfo_`,
`terrFx_` and `transFx_` live on `BattleScreen` and need plumbing into the
HUD. The original asserts when the effects record misses
(combat_eligibility.h). On `resolved == false` the port should skip the
Cvr/Morale lines, which is the never-invent contract. Whether any shipped
unit misses on its own hex was not checked; the assert suggests none does.

Oracle: no shot shows row 2 expanded. Checked the bottom panels of 12-19,
21-28, 43-48 and 60, and the crops 24, 29 and 35. Every shot with a panel
shows the compact thumbnail. Shots 20, 31, 39 and 40 have no panel in frame.

### Toggle-all: `0x502` with `wParam 0xffff`

Handler (`00478560:50-64` left, `0044e000:49-63` right): `0xffff` calls
`FUN_00478b00` on rows 0, 1 and 2 (right: 4, 5 and 6), each **independently**:
`new = 2 - (state == 2)`, written to the live row state and its persisted copy
(`DAT_004f6be0/be4/be8`, `004f6bd4/bd8/bdc`, all 1 in the image). The charge
row is not touched. It then calls `FUN_0047b610(0|1)`: that clears
`g_DefendingUnitNum`/`DAT_005e0648` if the defender is on the current side,
which doesn't happen in normal play, and invalidates that panel. The rows are
not synced. Live states {row0 1, row1 2, row2 1} become {2, 1, 2}. An empty
panel (all 0) goes to all 2. The port needs three flags per side; the
existing row-1 rule `expanded = empty || !expanded` applies per row.

Three senders exist. Two are live in battle, and one is dead.

**1. Map click on the selected unit's hex (live)**, `input_HandleMapClick`
(`004161e0`). The call chain is `main_MainWindowProc` WM_LBUTTONDOWN (0x201)
-> `HandleMapClick(wParam & MK_SHIFT ? 1 : 0)`, and WM_LBUTTONDBLCLK (0x203)
-> `HandleMapClick(1)` (`0045eae0:103-133`). Both messages first pass
`FUN_004869b0(1)`, and the 0x203 path also needs `g_ScenarioLoaded`. The
battle path never reads `param_1`: its only read is `4166ae`, in the editor
branch. So single, shift and double clicks act the same. Gates, in order:

- `DAT_004ffa08 == 0` (leader-assign mode off).
- not editor mode.
- `DAT_004f1264 == 0` and `DAT_004f1268 == 0`.
- `FUN_00475620(col,row)`: the hex is valid.
- `g_NumUnits >= 1`.
- phase in `0x3a0..0x3a1`.
- `g_AttackInProgress (0x4f2794) == 0`.
- the `417a50` pixel hit-test returned non-zero (`41686b`).
- `0 <= DAT_005e1730 < g_NumUnits`.

Then `4752d0(g_CurrentPlayer, -1, col, row)` classifies the hex, and every
branch reaches `41695a`: `if (hexRec+0x0 == DAT_005e0644)`. Hex record `+0x0`
is the hex's own id. `DAT_005e0644` is the hex of `DAT_005e1730`, the current
side's selected unit. Its writers all store
`g_UnitDataTable[DAT_005e1730].currentHex` or the equivalent, and
`input_ResolveClickTarget` (`00417010:115-140`) writes it only for a friendly
right-click; an enemy right-click writes `DAT_005e0648`/`g_DefendingUnitNum`
instead. When the hex matches, it sends `0x502/0xffff` to the panel of
`g_CurrentPlayer`: Unit1 (`DAT_005e05f0`) for 0, Unit2 (`DAT_005e05f8`) for 1
(`416962-4169b9`). It then calls `FUN_0047b610(0|1)` and jumps to `416b72`,
which returns at `416bac` for a friendly hex, so no move is issued.

This hex-identity test is what `orders.md`'s "same-hex-marker" guess was. It
fires for any click on that hex, including the other unit of a 2-stack. The
hint "LC for Data, RC Select stacked unit" (oracle 18) is its hover text.

- **Double-click:** every class has style `0x1023` = CS_VREDRAW | CS_HREDRAW
  | CS_OWNDC | CS_BYTEALIGNCLIENT (`00419de0:10`, one shared WNDCLASS). It
  lacks CS_DBLCLKS (0x0008), so the mouse never delivers 0x203, and the 0x203
  case in `main_MainWindowProc` is unreachable by mouse. #138's "double-click
  (0x203)" doesn't happen. A physical double-click is two 0x201s everywhere,
  so it toggles twice, on the map and on a panel zone alike: no net change.
  That is a harmless quirk; the port matches it by treating each press as a
  click, with no click-count special case.
- **Port:** the selection to compare against is
  `BattleScreenInput::resolvePanelUnit(currentSide)`'s hex
  (`hud_.lastSelected`, always a unit of that side), not
  `model_.selectedUnit`, which can be a right-clicked enemy. The friendly
  branch of `handleMapLeftClick` already excludes `selHex` from moves; that
  case becomes the toggle.

**2. Menu commands 0x9c9a / 0x9c9b (dead in the shipped game).**
`state_ProcessMenuCommand` (`004d1043-004d10da`): gate `FUN_004869b0(1)`,
log "PM change conf window" / "PM change union window", send `0x502/0xffff`
to Unit1 (`0x9c9a`) or Unit2 (`0x9c9b`), then `FUN_0047b610(0|1)`. The target
panel is fixed. It is not chosen per player: Unit1 is the Confederate panel
and Unit2 the Union panel, since each shows the selected unit or the
defender of that side. The phase switch reaches these cases in battle
(`g_CurrentPhase < 0x3b2`).

**No input can send them.** The evidence:
- `LoadMenuA` is called only with 0x66 (102, play) and 0x67 (103, editor)
  (`main_CreateMainWindow` `00419810:49-51`, the editor swap
  `004d03b0:666,694`). No call loads 106 or 107 (imports: `LoadMenuA` only in
  `00419810`/`004d03b0`).
- Oracle 56 shows the live top-level menus "File / Game Controls / Display /
  Officer's Reports / Reports / Help". That is menu 102; 106/107 have an
  "Options" popup.
- The only accelerator table, 107 (0x6b, `00419810:78`), has no entry for
  0x9c9a/0x9c9b. It binds Ctrl-C to 0x9c74 (Command Tent) and Ctrl-A to
  0x9ccf (Save As).
- A byte scan of the whole file for `9a 9c` / `9b 9c` finds:
  - `0x418065`: inside an instruction (`mov ebx,[edx+0x9c]`).
  - `0x7ee5f2`/`0x7ee636`: menu 106.
  - `0x7ef2ae`/`0x7ef2f2`: menu 107.
  - `0x802b46` (`9b 9c` only): bitmap 357's pixel data.

  The resource directory walk confirms each. No code or other resource
  carries the ids.
- The resource instance can be a language DLL (`FUN_00484970`: `edll`/`fdll`/
  `gdll`/`sdll.dll` on a command-line digit). None ships, so the instance is
  the exe.

Menus 106/107, which hold "Toggle &Confederate Data\tCtrl-C" / "Toggle
&Union Data\tCtrl-U" and "Command &Tent\tCtrl-A", are an unreferenced layout
(menu.md "Menus 106/107"). The port's `buildBattleMenu102` and its Ctrl-C =
Command Tent binding match the live game.

**3. `FUN_0045f350:64-72` (dead in battle).** It is reached only from
WM_LBUTTONDOWN when `g_ScenarioLoaded == 0` (`0045eae0:111-114`) and from the
legacy `ai_CommitOrder`; both are dead in battle (combat.md "Dyntrace
2026-07-11"). It mirrors sender 1 for the non-DRL engine. Not ported.

### Leader box: delta digit strips and the helper

`render_BuildFontFixed(FONTS.LBM, x, 0x19, 6, 8, 8)` (`0049fa20:24-25`; six
args pushed, `49fb2b-49fb39`; Ghidra's 5-param signature drops the last,
equal to cellH, so its role is moot): 11 cells of 6x8, cell i at
(x + 6i, 0x19), digits 0-9 then cell 10 blank. The cell table is filled
left to right with no wrap (`004d6480`).

| font | x | ink (body, shadow) | cell 10 |
|---|---|---|---|
| `DAT_005e0640` (values) | 0 | 34 black, 127 | empty |
| `DAT_005f44dc` (d >= 0) | `0x92` | 212 olive (75,103,23), 126 | empty |
| `DAT_005f4d64` (d < 0) | `0xdb` | 132 red (183,0,7), 126 | empty |

All three strips use the same glyph shapes (checked against FONTS.LBM). Colour 0
is transparent, as in `drawPanelNumber`.

`FUN_004d6520` draws `sprintf("%d", d)` of the **signed** delta, so '-' is a
non-digit and takes cell 10, which is empty. The red strip carries no minus
glyph; red alone marks the sign. Width 2 left-pads `2 - len` blank cells. The
digits land at (relative to the portrait rect, row y):

| d | start x | cells drawn | digit ink x |
|---|---|---|---|
| 1..9 | +0x31 | blank, d | +0x37 |
| >= 10 | +0x31 | d1, d2 | +0x31, +0x37 |
| -9..-1 | +0x31 | '-' (blank), d | +0x37 |
| <= -10 | +0x2f | '-' (blank), d1, d2 | +0x35, +0x3b |

Nothing is drawn at d == 0 (`0 < |d|`, `0049ba10.c:63-69`). Port:
`drawPanelNumber` hard-codes `kDigitSrcY` and a strip x of 0. Give it a strip-x
parameter, or a strip descriptor, and pass the signed text.

**Record picker (0044b220 / 0044b7a0 gate).** Both functions copy the unit's
own leader, then replace it with the attached org's commander iff roster
`+0xc0 != 99999` **and** (`unit.side == g_CurrentPlayer` **or** the
`+0x8c` flag is set). The flag is .LDR field 13: 0 in all shipped data, and
no battle code writes it ("The leader `+0x8c` flag (#368)"). `0044b220` tests the commander's
flag; `0044b7a0` tests `g_LeaderTable[unitIdx]`'s, a harmless index slip. In
the port both reduce to:

```
panelLeaderIdx(state, bu) =
    (bu.attachedOrgIdx valid && bu.side == state.currentSide)
        ? state.orgs[bu.attachedOrgIdx].commanderIdx   // -1 = no leader
        : bu.leaderIdx
L = state.leaders[panelLeaderIdx]          // includes minted leaders
B(s) = clamp(L.s, 1, 99)                              // 0044b7a0, no rescale
I(s) = clamp(leaderHealthRescale(L.s, L.health), 1, 99) // 0044b220 at difficulty 0
Infl/Org/Loyl = I(u6/u7/u8), delta = I - B; Hlth = L.health (raw +0x78, no clamp)
rank text (row 0 state 2) = rank name of L.rankIdx
```

This differs from `leaderInfluenceValue` (`0044aed0`) in one way: `0044aed0`
takes the commander on attachment alone, with no side gate. Factor the
record pick out of `leaderInfluenceValue` so both share `leaderHealthRescale`
and the clamp. Don't call it with a slot and expect the gated record. With no
leader (index -1), B and I read 1, as `leaderInfluenceValue`'s 0 -> clamp
does; Hlth has no defined value, so draw the box without it or skip it
(implementer's call; no shipped unit lacks a leader).

**The olive strip is unreachable in the port.** The rescale factor is
`100 + (health - 99)/2`, which is <= 100 for health <= 100. Health is 99 at
most in data (ldr.md f10), never raised, and only lowered by wounds, so
I <= B. Deltas are red, and only for a leader below health 98. Positive
deltas come only from the difficulty != 0 echelon blends (`0044b220` lines
46-111; the first also needs `OrgTable[unit org].level != 0`, the second
`level` not 0/1 and no commander copy). Those are unported everywhere (#54).
Port the olive branch for fidelity anyway; a unit test can drive it
directly.

The compact name strip (0049aa30, +4) and portrait (0049c080 via
0049d720, +0x7c) use the same 0044b7a0 record, including an attached
commander. A replacement created by 00462f90 has both fields immediately
(00463084..0046314d). For rows beyond the scenario roster, use the live
leader table as the Armory does (#203).

### Leader-rating sabres (`FUN_0049d7e0`)

Called only by `FUN_0049c080` (the compact portrait, row 0 state 1), right after
the portrait blit (`render_DrawTileCell` at sub-rect +2,+2). Pinned from #143 and
checked against the decompilation.

- **Rating:** `input_BuildSelectedUnitInfo(unit)` (`0044b220`), then
  `v = trunc((4*Infl + 3*(Org+Loyl)) * 0.1) * 10` (`fmul [0x4ea558]` = 0.1,
  `__ftol`), clamped to 0..1000. Infl/Org/Loyl are `0044b220`'s I values, the
  port's `leaderBoxStats().value`.
- **Count:** `full = v*10/2000`; one half mark when `99 < v - 200*full`.
- **Sprites:** `sprite_PutSprite` of 18x10 SCRNPART cells, transparent flag 1
  (`004554b0:91-94`, colour 0 keyed): left (`param_1` 0) full `DAT_004f2d88`
  (0x1f0,0x5f), half `DAT_004f2d8c` (0x1de,0x5f); right full `DAT_004f2d90`
  (0x216,0x5f), half `DAT_004f2d94` (0x204,0x5f).
- **Placement:** relative to the portrait element's sub-rect (`DAT_005f44ec
  [idx*0x48] +8/+0xc` plus the panel offsets; the port's `layout.portrait` +
  panel origin): x +0x30, y from +0x2e, 0xb up per mark (asserts y >= 0), the
  full marks first, then the half.
- **Oracle 17:** Evans (73/62/64, v 670) shows 3; Porter (81/79/78, v 790)
  shows 3 and a half.
- **Plate and portrait (ported, Stage 33):** `FUN_0049afd0` draws the row's
  base + state cell at the sub-rect origin after its no-unit early returns
  (`0049afd0` head; the first fog branch always blits, the second (`0049afd0.c:125-131`) only when `FUN_004b79b0(DAT_005e1730) != 0`, the current player's own selection, which the port's all-visible ruling makes always true), so the compact slot gets the
  state-1 plate (SCRNPART y 0x5f row, cell 1 (0x45) left / 4 (0x114) right,
  69x58 opaque) only when the panel has a unit. `FUN_0049c080` then blits the
  portrait at sub-rect +2,+2 (`render_DrawTileCell`), then the sabres. The
  port's whole compact slot matches oracle 17 pixel for pixel
  (`oracle17-{left,right}-portrait-slot.pgm`; the minimap window's border
  covers 11x2 pixels of the right slot, left out).

## Stage 34 pins

Panel input: the charge toggle (#142), the AI-half gate (#137), the toggle
hints and the leader-name click (#144). Row-table layout, from WM_CREATE
(`00478560:26-36`, `0044e000` at `44e08f-44e0e9`): `DAT_005286c0[row*3]` =
`{id, plate base, state}`, rows 0-3 left (Unit1, side 0), 4-7 right (Unit2,
side 1). Row 3 / 7 is the charge row: its state is `0x5286ec` / `0x52871c`.

### Charge row (#142): every writer

A raw scan of the exe for immediates in `0x528680..0x528728` (every function
that touches the table, direct or indexed) finds these writers of a row state;
the rest are reads.

| writer | rows | what |
|---|---|---|
| `ui_FlipPanelRowState` `00478b00` (`478b08` lea + store) | any | `new = 2 - (state == 2)`; rows 0-2 / 4-6 also store the persisted copy |
| `ui_ResetUnit1PanelRows` `0047b590` (`47b5ef`, `47b5fc`) | 3 | `= 0` if `g_CurrentPlayer == 1`, else `1`; rows 0-2 = persisted copies, or 0 with no unit |
| `ui_ResetUnit2PanelRows` `0047b510` (`47b56e`, `47b57b`) | 7 | `= 0` if `g_CurrentPlayer == 0`, else `1`; rows 4-6 likewise |
| `0047ad20:53`, `0049c080:48`, `0049d120:58` | the drawn row | `= 1` unless 2; `00479780:37` `= 0` with no hex |

The four draw-time writers only ever get rows 0-2 / 4-6: `ui_DrawUnitPanelElements`
(`0049afd0`, case 3 / 7) and its legacy twin `00478f70` send rows 3 and 7 to
`ui_DrawUnitModeIcon` (`0049af00`), which writes nothing. orders.md §1b's "set
to 1 on a fresh panel select by `0047ad20:53`" is wrong for the charge row; the
writers are the two resets above. A scan widened 0x40 below the table finds
only `0x5286b0`, an unrelated global.

**The flip.** `0x502` with zone `0x35d` flips row 3 only while `g_CurrentPlayer
== 0` (`00478560:60-62`); `0x35e` flips row 7 while it is 1 (`0044e000`).
`input_HandleUnitActionClick` (`00417d20`, reached from WM_LBUTTONDOWN via
`input_HandleUnitBoxClick` `0047b6f0` with row 3 / 7 when `g_ScenarioLoaded`):
- routed (`+0xa4+8 == 2`): the Rally branch sends `0x502` twice or not at
  all (`417d8f`), so the row is unchanged;
- else, only when `movePoints > 1` and `Charge? != 0`: state 1 plays action 4
  and sets the charge flag `DAT_004f4924 = 1`; state 2 sets it to 0; then
  one `0x502`, which flips the row (state 0 would flip to 2 with no arm).
- gate fails: no `0x502`, no change.

The mode icon is drawn from `DAT_004f4924`, never from the row (`0049af00`).

**The resets.** Both reset functions run together in
`input_ResetSelectionUiState` (`0042af20`), which also sets `DAT_004f4924 = 0`.
Its live entry points:
- `input_SelectUnitAndSync` (`004175e0`): a friendly right-click
  (`00417010:141`, any friendly hex, the same unit included); the order applies
  for Rest (`0044cbf0:29`, human side only), Dig In (`0044cda0:25`), formation
  change (`0045dc00:85`), attack (`0044d2b0:60`) and leader assign
  (`0044d610`); Undo, menu `0x9cc3` (`004d03b0:801-812`, audit); the DRL attack wrappers after resolution (`0048aba0:407,760`,
  and `0048c510`, `0048dee0`, `0048e740`); load (`0040bfa0`).
- `state_PlayModeSelectUnit` (`004b6cd0`), `state_NextQueuedUnit` (`0044a3e0`).
- the half change: `state_AdvanceTurnLocal` (`004c4050:276`) and
  `state_AdvanceTurnCampaign` (`004bf710:204`), both **after** the
  `g_CurrentPlayer` flip (`004c4050:49,55`), so the incoming side's row is 1.

The other callers of `0042af20`:
- `0044a540`, the previous-queued-unit pick, via `004b6f00` from menu command
  `0x9c78` "Select Previous Unit" (`004d03b0:314` -> `004b70b0`): a selection,
  live; `004b6f00` itself resets again in phases `0x3a0`/`0x3a1`.
- `0045fdf0`, the legacy right-click select: from WM_RBUTTONDOWN only when
  `g_ScenarioLoaded == 0` (`0045eae0:146`), else from modem message `0x17`
  and AI order `0x4a`. A selection; dead in a single-machine battle.
- `00460550`, the legacy move: both resets (`:181`, `:229`) sit behind
  `DAT_005e069c != 0`, the modem flag. Its live caller, the morale retreat
  (`0042bd10` from `00425f80`), passes `param_3 = 0, param_4 = 1`, which also
  skips its `state_PlayModeSelectUnit` calls. A completed move does not reset.

An enemy right-click (`00417010:122`) calls only `input_SelectUnit` (`0044a790`):
no reset. Also resetting the rows without touching the flag:
- `state_StartSideHalf` -> `0042b160` (both panels);
- each DRL attack wrapper's `00490290(defender)` (`48ad13`, `48c667`, `48e00c`,
  `48e900`; the argument is `[0x519e30]`, `g_ComboDefenderUnits[0]`, pushed at
  `48ad0d`), which resets the panel opposite the defender's side
  (`4902f6-490311`), the attacker's;
- panel WM_CREATE.

`0047b6a0` flips row 3 / 7 back from 2. Its callers `004601a0` (reached from
`004b6cd0` only when `g_ScenarioLoaded == 0`) and `004bf2a0` (reached only on
`004bad20`'s `g_ScenarioLoaded == 0` paths) are legacy, dead in battle.

A refused attack (`combat_DrlCanWeAttack` `00491260` from
`input_HandleAttackClick`) never reaches a wrapper, so the row stays at 2.
Some refusal rungs clear `DAT_004f4924` (`00491260:24,52,58,74`) and others
keep it.

**Port.** One bool per side for "the charge row is at state 2". At click time
the current side's row is always 1 or 2: every reset runs after the player
flip and sets it to 1. State 0 belongs only to the side that is not playing,
whose icon can't be clicked. The click: row clear arms (voice) and sets it; row
set disarms (no voice) and clears it. The Rally branch leaves it. The resets
land where `0042af20` / `00490290` run. The port's selection funnel
`noteSelection`, an executed attack, the formation, Rest and Dig In applies,
Undo, and the half change each reset the row and the flag together. The port's
existing clear of the flag on every attack attempt stays as it is (Stage 11),
and the row is not reset there.

**The computer's Charge (#254, Stage 50).** `00476e60` sets `DAT_004f4924 = 1`
at 477436 when `004373d0` decides to charge, before `input_HandleAttackClick`
(`416c10`). The icon therefore lights for the computer's charger as for the
human's arm: the wrapper's `00490290` (`0048aba0:58`) repaints the panel, and
`0049af00` draws the lit cell while the live mode is 2 (the attacker's MP is
zeroed only by the order's tail). The wrapper's tail (`0048aba0:407,760`,
`004175e0` -> `0042af20`) clears it after the combat's clips and notices; with
the attacker gone `004175e0` returns first and the next selection clears it
(the computer's next order selects first, 4773b1). The refusal rungs clear it
or keep it as for the human (`refusalDisarmsCharge`); a kept flag also lasts
to the next selection.

Port: the HUD holds the computer's Charge apart from the human's arm
(`BattleHud::showComputerCharge`), with the charger and its panel mode at the
decision. `finalizeAttack` sets it again after its reset when the accepted
Charge was the computer's, because the port resolves the melee before
presenting it: the panel keeps the decision's mode while the attacker's MP is
already 0, and the presentation's end has no hook, so the flag lasts to the
next selection (the computer's next order, which waits for the presentation).
Any selection, of either side, ends it, as does a disarming refusal and the
half change. Ending it on the other side's selection is the port's choice: the
original clears the flag only on the playing side's selection (`00417010:141`
-> `004175e0`); the other side's (`00417010:115-124`, `0044a790`) never reaches
`0042af20`, and during the computer's half the original takes no selection
click at all (`ai_IsCurrentOrderUnitSelectable`), while the port takes
right-clicks then. The human's input-layer flag stays
clear throughout.

### AI-half gate (#137): `input_CanHumanAct` `004869b0`

```
if (g_AiAutoPlay == 1 && DAT_005e069c != 0) refuse   // 0x5e069c: set only by net code (00456930, 00457200, ...)
if (param && g_AiAutoPlay == 1 && g_LocalPlayerSide != g_CurrentPlayer) refuse
refuse = audio_PlaySfx(0x41b, 1); return 0
```

The first case is a modem game. In a single-machine game the second case
refuses only side 1's AI half: `g_AiAutoPlay` is 1 only for an AI half (ai.md
"Seat encoding"), but the local side stays 0. Its only writers are modem and net
code (`0041ea90` behind `[0x5e069c]`, `00457200`, `00458250`), the binary-save
load (`0049ea13`/`0049ea23`, by game type) and menu ids `0x9cac`/`0x9cad`, which
nothing posts (Stage 47 review, #252). The port refuses every AI half instead:
deviation 30 (Andy, #252). In hotseat
(`g_GameType` 3) `g_AiAutoPlay` is never 1, so nothing is refused. In
computer-vs-computer games `g_AiAutoPlay` is always 1, and the local side keeps
its .bss value 0 (confirmed by the audit's byte scan for `e4 3d 5f 00`: no
computer-vs-computer writer). So side 0's half is not refused. The port's
panel gate (`BattleScreen::panelClicksRefused`): an AI half is refused unless
both sides are AI and side 0 is playing. The other ported
`004869b0(1)` sites (the map click) still use `aiControlsCurrentSide()`. `0x41b` is outside the SOUNDFX table and plays
nothing (av.md), so the refusal is silent.

Both panel procs call `004869b0(1)` at the top of WM_LBUTTONDOWN (`00478560:68`,
`0044e000`), before the zone hit test. So every left click inside either panel
window is refused during an AI half, wherever it lands. WM_MOUSEMOVE / 0x84
(`input_HandleMouseMessage`) is not gated, and neither are the minimap or the
button bars, which are separate windows. The minimap floats above the panels, so a
click on the minimap where it overlaps a panel reaches the minimap.

In play none of this is reached on a computer half: `004bf710` disables the
frame, the panels' parent, for every computer half, the opening one included,
so the panels get no click and no WM_MOUSEMOVE at all (#405, turn-display.md
"Computer turns and the HUD"). `004869b0(1)` still decides the menu commands'
accelerators; deviation 30 is narrowed to those.

### Toggle hints (#144)

Areas: `state_BuildPhaseControls` (`0043d060`) calls `input_AddMsgBarArea`. The
hit test `input_HitTestMsgBarAreas` returns the **first** registered area
containing the point. Bounds are inclusive: an element area spans
x..x+w, y..y+h (`0043cae0`). Per panel, in registration order, relative to the
stat element origin and inclusive:
- `0x402` (0x21..0x3c, 4..0x38);
- `0x401` (0x3d..0x59);
- `0x400` (0x5a..0x72);
- `0x403` (0x73..0x90), same y;
- `0x408` (3..0x1f, 4..0x15), `0x40a` (3..0x1f, 0x16..0x25) and `0x409` (3..0x1f,
  0x26..0x38).

Right panel: `0x404..0x407` and `0x40b..0x40d`, same offsets. Next come the
element-wide areas: stat (`1000` / `0x3fa`), portrait (`0x3e9` / `0x3fb`), the
leader-name `0x3f3` / `0x3fe` and unit-name `0x3f4` / `0x3ff` strips, terrain
(`0x3eb` / `0x3fd`), and the mode icon (`0x3ea` / `0x3fc`). So the stat
block's own hint shows only where the seven inner areas don't reach: a 3 px
left column, the column at +0x20, the 4 px top band (y 0..3), and the bottom
band below y 0x38.

`input_RouteMsgBarHover` (`0044fa80`) calls `input_HandleMsgBarCommand`
(`0042a150`) only when the area id changes from the last one (`DAT_004f2930`).
The ids `1000, 0x3e9, 0x3eb, 0x3fa, 0x3fb, 0x3fd, 0x400..0x40d` (jump table
`42a9d0`/`42a9e8`, decoded) first pass `input_IsHoverCmdBlocked` (`0042ae30`,
disassembly-read; a 0 return means no hint, `42a295`):
- left panel while `g_CurrentPlayer == 1`, or right panel while it is 0
  (the panel shows the defender): 0 when `g_DefendingUnitNum == -1`;
- otherwise `ui_IsUnitDataExpanded(panel) == 0` (`0047bee0`: row 1 / 5
  state == 2; `cmp eax,1; sbb; neg`), so no hint while that panel's stat
  row is expanded.

A blocked id resets the bar to its default. The strings are cached in
`DAT_005e0c2c..0c5c` = ids 96..108 in order (string_7):
- `1000` / `0x3fa` -> `DAT_005e0c48` = 103 "Toggle Unit Data";
- `0x3e9` / `0x3fb` -> `0c4c` = 104 "Toggle Leader Data";
- `0x3eb` / `0x3fd` -> `0c54` = 106 "Toggle Terrain Data".

**Additional hints (#148).** 0042a150 maps the four tall areas from left to
right to 101, 100, 99 and 102 (organization, health, morale and type).
The three small areas from top to bottom are 96, 98 and 97 (movement,
supply and firepower). These pass the same 0042ae30 check as the toggles.

The names and mode icon bypass that check. 0043d060 registers both name
strips relative to the portrait at y +0x3b..+0x45. The leader strip at
x +0xe..+0x68 has string 107 and the unit strip at +0x72..+0xcc has 108.
For either mode icon 0042a150 replaces 0x3ea/0x3fc via 0042aef0 before
the text switch, so the generic string 105 is unreachable here. The
selected unit's mode (00417bc0) gives 0xcb2 for Charge, 0xcb3 for Rally,
or -1 for no action. The cache pointers at 005e1244 and 005e1248 are
slots 0x1e5 and 0x1e6 from 005e0ab0, loaded by 0041a570 as strings
654 and 655. Resolve the mode only when the pointer enters the area.

**Latch.** The left stat click (`0x350`) calls `input_ResetMsgBarText` after
the flip (`00478560:74-75`, `478721-478727`); the right one (`0x351`,
`44e19c-44e1be`) does not (audit). The repaint's `input_RefreshCursorHover`
re-routes the hover with an unchanged area id, so nothing is redispatched. The
bar stays at its default until the pointer enters another area. The portrait
and terrain clicks don't reset the bar. Moving into no area (id -1) resets the
bar to blank (`0044fa80`). The AI status (`00434b70`, strings 662/663/664)
writes the bar directly, so the last write wins over a latched hint (audit).

**Port.** The panel's hover hint is latched when the pointer enters an area,
computed from the first-match table. A left stat-row click clears the hint; a right one doesn't.
Entering no area blanks the bar, the map hint included (BattleScreen then
recomputes its own map hint on the same move). The AI status write
(`setStatusText`) drops the latched hint. Hover and name clicks include the last pixel.

### Panel names (#149)

One lane in six steps. Resolve and rename the live leader, then the
unit and its own organization. Persist edits in native saves and
check the campaign fold. Build dialog 124 with EditBox and wire both
panel clicks. Use the existing row and window gates and the panel's
last selection. Check Confirm, Cancel, Undo and a save round trip.

- `0043d060` registers name areas relative to the portrait on each
  panel. Leader 0x288 runs from (14,59) to (104,69), unit 0x364 from
  (114,59) to (204,69). `0044e3d0` stores both
  bounds and `0044e960` includes both ends, first match wins. The
  stat row registered first reaches y=428 (`0043cae0`), so the
  overlapping top pixel toggles unit data. The compact unit label
  at `0049aea4` reads roster +0xc even for a shared org.
- `00478560` and `0044e000` call `input_CanHumanAct(1)` first.
  Left modes 0/1 and right modes 4/5 require row 0/1 state 1
  (`4787ed`, `44e275` for leaders). Editor mode and `004d6ba0`
  refuse editing. The latter tests type 3 (hotseat) and 10..15
  (legacy campaign loads, see campaign.md, “The vestige”).
- `0047bbe0` picks the current selection on that side's turn and
  the inspected unit on the other. `0047be60` prefills the edit.
  Both it and `0047bd90` pick the attached commander at org +0x68
  whenever roster +0xc0 is present (`47bdad..47bdd7`), even on
  the opposing side. Otherwise use the unit's own officer.
- The edit limit is 20. `GetDlgItemTextA` includes the terminator in
  the buffer sizes 19 and 30 (`47bdde`, `47be04`), so a leader
  keeps 18 bytes and a typed unit name keeps 20. The unit field at
  +0xc is copied to its own org +4 (`47be27..47be49`). Cancel
  and window close skip both writes. Confirm invalidates one panel
  (`0047b610`), refreshing visible unit morale as for #103.
- A hidden defender selected by an indirect impact (`0048e740`)
  retains its row state (`0047b510`, `0047b590`). `004b79b0` gates
  painting and morale, while the dialog handlers above still open
  on a selected compact row and reveal its name.

**Deviation #450.** The port checks the same visibility rule as the
panel paint before reading either name. An indirect hit can still
select a hidden defender. Clicking either name area on the blank
panel does nothing until the defender becomes visible.

## Stage 35 pins

Scope: the unit panel's terrain thumbnail. #141 covers the cell selector and #134
covers the day/night sheet. Bytes were read with capstone against
`gamefiles/WIN95/Cwg2.exe` (image base 0x400000). Corpus data is `iso/CWG2DATA`.

### Cell selector: `FUN_0049b720` (#141)

It is **not a ladder**. It is a linear search of TRANSFX.TXT, and Ghidra's C
agrees with the bytes here (`0049b720-0049b753`):

```
0049b720  xor edx,edx ; cmp [0x636334],edx ; jle miss      count = DAT_00636334
0049b72a  mov ecx,[0x7d05c0] ; mov eax,[esp+4]              table = DAT_007d05c0, key = arg
0049b734  cmp [ecx],eax ; je hit ; add ecx,0x10 ; inc edx ; cmp edx,[0x636334] ; jl
0049b744  xor eax,eax ; ret                                 miss -> 0
0049b747  shl edx,4 ; mov eax,[0x7d05c0] ; mov eax,[edx+eax+8] ; ret   hit -> row +8
```

- **Input.** There is one input: the hex's terrain word. `FUN_0049b890` pushes
  `[rec*0xa8 + 0x63634c]` (`0049b9c6`), which is `g_MapHexGrid` (`0x636340`) at
  offset +0xc. That is MHX field 2 stored verbatim (`00413d10` case 2;
  `docs/formats/mhx.md` "u2"). `FUN_0049b420` makes the same call. The selector
  has **no night, side or fog input.** Night acts only through which sheet was
  cut (below).
- **Match.** The **whole word** must equal row +0 exactly. There is no bit
  decomposition, priority or masking. The first match in table order wins. If
  nothing matches, the result is cell **0**.
- **Table.** `loader_ReadSpreadTables` (`004a0de0`) allocates `count*0x10`
  bytes into `DAT_007d05c0`, fills it with `loader_ReadTransFx(…, "transfx.txt")`
  (`00413550`) and stores the row count in `DAT_00636334`.
  - `00413550` keeps a line only when `0 < atoi(line) < 999999`. It splits on
    `"\t"` (`strtok`, delimiter at `0x4eb8f8`). Tokens 0..3 go to +0, +4, +8 and
    +0xc. Then it qsorts by +0 ascending (`FUN_004df390`, comparator `004136c0`).
  - So **row +8 = column 2, "Graphic id"**. The same table backs
    `FUN_00414700` (+4 Index, a bsearch) and `FUN_00414750` (+0xc LOS Block).
- **Corpus checks** (309 rows):
  - `strtok` shifts no column among the first four.
  - Graphic id runs 0..21. That fits the 22 cells exactly.
  - The duplicate keys 137 and 1027 have identical rows, so first-match order
    is moot.
  - 40 of 615,462 corpus hexes miss: u2 769 and 1793, 20 each, in CHEAT*/EZRA*
    `.MHX`. They get cell 0.
- **Draw** (`0049b9d6-0049b9f3`): `render_DrawTileCell(0, 0x518690 + cell*0x28,
  g_FrameBuffer, rect.x+2+dx, rect.y+2+dy, 0x280, 0)`. The cell records start at
  `0x518690` (`FUN_0049b760` registers `esi-0x24` with `esi = 0x5186b4`, stride
  0x28). So cell `c` is sheet rect `x = (c%9)*71, y = (c/9)*30, 71x30`.
  The cell address is the `lea` at `0049b9e8` (`8d 04 d5 90 86 51 00`); the
  expanded view `FUN_0049b420` has the same `lea` at `0049b5ec`.
- **Gates before the draw** (`0049b890-0049b975`). These are the ones the
  Stage 33 pin already gives:
  - `g_NumUnits >= 1`.
  - The unit pick:
    - Left panel `0x34c`: selected unit `[0x5e1730]` if player 0 and
      `[0x5e0644] >= 0`, otherwise the defender `[0x5f4d60]` if player 1 and
      `[0x5e0648] >= 0`.
    - Right panel `0x34f`: the same, mirrored.
  - The fog gate `FUN_004b79b0(selected)`, under `[0x5e069c] || FUN_00486e00()`.
    It has no effect in the port.
  - `hex != -1`.

Thumbnail cells (TERRAIN.LBM; NTERRAIN.LBM has the same layout). "Rows" counts
TRANSFX rows carrying that Graphic id. The names are TRANSFX col 4.

| cell | sheet x,y | rows | TRANSFX names (single-bit row first) |
|---|---|---|---|
| 0 | 0,0 | 1 | Grass (farmland and barns) |
| 1 | 71,0 | 2 | Tree, Grass/Tree |
| 2 | 142,0 | 37 | Road, Grass/Road, … (dirt road and rail fence) |
| 3 | 213,0 | 3 | Grass/Road/Tree, Grass/Road/Rail/Tree, Grass/Road/Unfinished/Tree (forest road) |
| 4 | 284,0 | 19 | River, Grass/River, … |
| 5 | 355,0 | 38 | bridge combos (Swamp/Stream/Major Road, Swamp/River/Road, …) |
| 6 | 426,0 | 7 | City, City/Rail, … |
| 7 | 497,0 | 5 | Wall, … |
| 8 | 568,0 | 2 | Rocky knoll, … |
| 9 | 0,30 | 40 | Rail, … |
| 10 | 71,30 | 4 | Sunken Road, … |
| 11 | 142,30 | 15 | Pontoon Bridge, … |
| 12 | 213,30 | 16 | Swamp, tree for swamp, … |
| 13 | 284,30 | 41 | Major road, Grass/Major Road, … |
| 14 | 355,30 | 8 | Stream, Grass/Stream, … |
| 15 | 426,30 | 2 | Water, Grass/Water |
| 16 | 497,30 | 2 | Coast, Grass/Coast |
| 17 | 568,30 | 4 | Fort, … |
| 18 | 0,60 | 13 | Stream+Road combos (fords): Swamp/Stream/Road, … |
| 19 | 71,60 | 35 | Unfinished Rail, … |
| 20 | 142,60 | 4 | Ruined Fort, … |
| 21 | 213,60 | 11 | Abatis, … |

**The Round-3 proxy is superseded.** That is `battle_hud.cpp`
`kTerrFxCellTable`/`kTerrFxPriority`, `battlefield.md` "Item 2" and the proxy note
on `terrfx.h` `effectiveTerrFxMask`.
- Its single-bit table disagrees with TRANSFX for Water (proxy 16, real 15),
  Coast (15 vs 16), Stream (18 vs 14), Ruined Fort (21 vs 20) and Abatis (20 vs 21).
- Applied to every corpus hex's u2, it picks a different cell than TRANSFX for
  96,229 of 615,462 hexes (15.6%).
- Its "oracle-verified BULL1 unit 1003" data point was really **BULL2H** unit
  1015 at hex 6946. That is u2 257, Graphic 2, and the proxy's road cell agreed
  only by coincidence. The next section has the evidence. The test
  `battle_hud_test.cpp` "priority tie-break picks Road over Grass and Trees"
  encodes the wrong mapping: 0x8101 = 33025 gives cell 3, not cell 2.

### Hex 6134 check (#141)

- `BULL1.MHX` row 6134 has u2 **33025**. TRANSFX row `33025 0 3 1
  Grass/Road/Tree` gives Graphic id **3**, so cell 3, sheet (213,0): the forest
  road.
- Oracle 48: the left thumbnail at image (442,740), a 2x capture, matches day
  cell 3 with mean squared RGB error 98. The next-best cell (day 12) scores
  9,788. The margins are similar for shots 16, 22 and 23.
- Shot 48 shows Potomac Army, whose stats are the same in BULL1 1003 and
  BULL2H 1015. The scenario is BULL1, from the map layout around it: a cavalry
  unit at the top (Terry's Scouts 5931), a cavalry stack (6032/6033) and
  artillery and infantry stacks to the lower right (6236/6336). BULL2H's
  neighbourhood of 6946 has none of these. **Match.**

### Oracle shots with a thumbnail (fixture candidates)

Method: every day and night cell was template-matched on both 2x parities of
every `re/oracle/*.png`. Units were identified from the nameplates. Each unit's
hex is its UDT field-12 start hex; the start hexes reproduce every match, so no
unit had moved. **No shot shows an NTERRAIN cell.**

| shot | panel | unit (scenario, hex) | u2 | cell | evidence |
|---|---|---|---|---|---|
| 13, 14, 15, 23 | L | Potomac Army (BULL2H 1015, 6946) | 257 | 2 | matched |
| 16 | L | Pendleton's Bn (BULL2H 1021, 4129) | 1 | 0 | matched |
| 16, 21 | R | Porter's Brigade (BULL2H 2006, 2713) | 289 | 18 | matched |
| 17 | L | Evans' Brigade (BULL2H 1006, 4126) | 32769 | 1 | matched |
| 17, 18, 19 | R | Porter's Brigade (as above) | 289 | 18 | visual only (clipped at image edge) |
| 18, 19, 21 | L | Case's Engineers (BULL2H 1009, 4129) | 1 | 0 | matched |
| 22 | L | Beckham's Bn (BULL2H 1020, 3938) | 33025 | 3 | matched (a second 33025 case) |
| 22 | R | Iron Brigade (BULL2H 2002, 4526) | 513 | 13 | visual only (clipped) |
| 24, 25 | R | Army of NE VA (BULL2H 2005 at 7720) | 513 | 13 | matched |
| 27, 28 | L | Archer's Bde (GETTY2H 1000, 312) | 513 | 13 | matched |
| 48 | L | Potomac Army (BULL1 1003, 6134) | 33025 | 3 | matched |

Independent map evidence for the starting hexes:
- Shot 23: `battlefield.md` measured its viewport at cols 63-76, rows 44-51.
  That holds BULL2H 6946 but not BULL1 6134.
- Shots 24 and 25 show the same BULL2H deployment on the minimap.
  See the marker comparison in battlefield.md, Round-2 rail connectivity (#156).
- Shot 48: the neighbour layout, given above.

Shots 13-22 are attributed to BULL2H because their thumbnails agree with the
units' BULL2H start hexes. Shots 13-15 show the same Potomac Army as shot 23.
Pendleton's Bn and Case's Engineers share hex 4129 only in BULL2H
(BULL5 has Pendleton alone at 4129), which fits shot 18's "stacked hex".

Excluded:
- Shot 26 is an oracle/port composite.
- Shot 35 is a crop that ends about 18px into the right panel's thumbnail
  (Boone's Sharpshooters). Not usable.
- I checked 12, 29, 43-47 and 60 by eye: no thumbnail is in frame (a modal,
  map crops, full-screen reports).
- For the other shots, the matcher found no full cell (best score above 1,000).

Shots 22 and 48 (u2 33025, cell 3) and 16 and 21 (u2 289, cell 18) disagree
with the Round-3 table. Computed on u2, the proxy gives cell 2 (Road) for both
words. The real proxy reads the TILEINFO mask, which I did not recompute for
these hexes.

### Sheet: `FUN_0049b760` (#134)

- **What it reads** (`0049b79d-0049b7bd`): `[0x7d0d20 + g_TurnScheduleIndex*0x14]
  == 1`. That is the TURNTIME row's second column (table at `0x7d0d10`, stride
  0x14, flag at +0x10; `docs/formats/scf.md`). If it is 1, the sheet is
  `nterrain.lbm` (`0x4fab60`); otherwise `terrain.lbm` (`0x4fab54`). The test is
  **`== 1` exactly**, so values 2 and 3 count as day. The port's
  `turnScheduleIsNight` already uses this rule.
- **What it stores** (`0049b7dc-0049b869`): it decodes the sheet into a fresh
  0x4b000 buffer (`sprite_DecodeImage`).
  - For each of the 22 cells it registers the rect `(i%9*0x47, i/9*0x1e,
    0x47x0x1e)` at `0x518690+i*0x28`.
  - It frees the cell's old pixel buffer (`FUN_00473cd0(esi)`), allocates 0x852
    bytes (71x30), copies the cell in, and frees the sheet buffer.
  - So each call **replaces** all 22 cells. It is safe to call again.
- **Callers.** Every caller sets `g_TurnScheduleIndex` first, and
  `FUN_00431570` (`overtil1.lbm`/`noverti2.lbm`, same flag) runs just before it:

| caller | when | index at the call |
|---|---|---|
| `004a0c60` (via `main_WinMain` 00434740) | startup | 6 (placeholder) |
| `loader_ReadNscScenario` 00405080 | scenario load, not editor | `ftime - 1`; then `state_AdvanceTurnCampaign(0)` |
| `004057a0` (via 00449ba0) | second scenario-load path, same block | `ftime - 1`; then the advance |
| `save_ReadGameIniSet` 0040bfa0 | save load | saved index, or saved index − 1 if saved in the first half; then the advance |
| `state_AdvanceTurnCampaign` 004bf710 | turn advance | the new index |
| `state_ProcessMenuCommand` 004d03b0 case 0x9cb9 | editor entry | 7 |

- **The turn-advance gate** (`004bfbe6-004bfc3c`) needs all three of:
  - `ebx == 0`, i.e. the battle did not end (`state_CheckBattleEnd`
    `004c0750`, `4bf814`, or the no-living-units path, `4bf885`).
  - `g_IsSecondHalfOfTurn [0x5f4958] == 0`.
  - `FUN_004c0910() != 0`. That function returns 1 when the flag `== 1`
    differs between schedule rows `idx-1` and `idx` (row `g_NumTurns-1` when
    idx is 0).
  
  The index only moves on the second-to-first half rollover (`4bf82a-4bf850`:
  `idx = (idx+1) % g_NumTurns`). So the sheet changes at the start of the first
  half of a turn whose night flag differs from the previous turn's. The same
  gate reloads `render_LoadHexTiles`, `FUN_004b5370` and `render_LoadMapBits`.
- **Net rule.** Both load paths call the loader one row early: `ftime-1` for a
  scenario, `saved-1` for a first-half save. The advance they then run
  increments the index and corrects the sheet through `004c0910`. After any load
  and any advance, therefore, **sheet = NTERRAIN iff flag(g_TurnScheduleIndex)
  == 1.** That equals the port's `TurnController::isNight` for the current turn.
  - One edge case: a save made in a first half with index 0 reads the slot at
    index −1 (`0x7d0d0c`), but `004c0910` compares row 28 against row 0. No
    shipped scenario starts at index 0 (`ftime` min is 1). This is not worth
    porting. (Stage 36 correction: it is reachable mid-battle, on the 3:00 turn
    before every dawn; see `night-reload.md` "Load paths" and #151.)
- **Oracle.** No shot shows a night thumbnail. This rests on code alone.
- **Palette facts** (for #134). The sheet loader copies raw indices, so the
  sheet must be drawn under the palette of the same period. The CMAPs differ:
  TERRAIN vs NTERRAIN at 69 indices (10-13, 18, 160-245); MAINSCRN vs
  NMAINSCR at 73; TERRAIN vs MAINSCRN at 5; NTERRAIN vs NMAINSCR at 6. The
  original installs the period's palette through `render_LoadMainScreen`
  (`004a1320`), which runs on every advance. The battle-wide night reload is
  #146.

### Port at the start of Stage 35

- **Selector.** `battle_hud.cpp` `terrainThumbCellIndex(effectiveTerrFxMask(hex,
  tiles_->infoTable()))` runs the bit-priority proxy over the TILEINFO
  base+overlay mask and returns nothing on a miss. It is the only src consumer of
  `TileSet::infoTable()`. `effectiveTerrFxMask` stays: tests use it to build
  u2, for example `combat_test_util.h`.
- **Data already present:**
  - `MapHex::u2` (`gamedata/map.h`, field 2, parsed in `map.cpp`).
  - `hexAtId(map, hexId)`.
  - `TransFxTable` / `TransFxTable::find(uint32_t)`, first row wins
    (`gamedata/terrfx.h/.cpp`).
  - `BattleHud::transFx_`, already attached by
    `BattleScreen` → `hud_.attachTerrainTables(&tileInfo_, &terrFx_, &transFx_)`.
- **Missing:** `TransFxRow` has no Graphic id (col 2); `parseTransFx` reads
  `index` and `losBlock` by name.
- **Night.** `BattleHud::load(paths, night)` loads one sheet, picked from
  `model_.night`, which is fixed at battle start (`battle_screen.cpp` ~1700).
  `render()` already computes `night = nightNow(ctx, model)` per paint,
  cached by turn (`TurnController::isNight`) and passed to `drawUnitPanel`.
  The figurines and cards use it, but the thumbnail does not.

## Stage 37 pins

Scope: #103 (the unit panel stores a refreshed stat9 when it draws a unit) and #130 (the compact
morale meter's fill colour, `FUN_0047a030`). Notes only. Bytes via `re/export/stage15-evidence/disasm.py`
(capstone over `gamefiles/WIN95/Cwg2.exe`). Tags: **B** = the decision-relevant instructions were walked
in the bytes cited; **D** = decompilation only; **E** = executable evidence (dumps, or a probe run of the
port's `rules::refreshUnitMorale` linked against the root checkout's `build/libcwg2_*.a`, built 2026-11-27,
before `071a0a5`, so after Stage 28's #54 rescale but before Stage 33; probe sources in the session
scratchpad, not committed). Roster offsets are absolute (`[0x7d0fc0] + idx*0xf8 + off`; Ghidra's
`unk_0x4 + N` is `+N+4`). `g_DefendingUnitNum` = `[0x5f4d60]`, the current player's selection
`DAT_005e1730` = `[0x5e1730]`, `g_CurrentPlayer` = `[0x5f3164]`.

### #103. The two draw-time stores (B)

- **Compact**: `ui_DrawUnitStatBlock` `0049d120`: `49d2ff call 00467860`, `49d31b mov [edx+ecx+0x7c], eax`.
  **Expanded**: `0049c5e0`: `49c6d5 call 00467860`, `49c6e3 mov [ecx+ebp+0x7c], eax`. No condition
  between the gates below and the store, so every paint of a unit stores.
- **Unit pick** (both functions, the same ladder: `49d14a..49d1cd`, `49c600..49c681`): left element
  `0x34b` draws `DAT_005e1730` when `g_CurrentPlayer == 0`, else `g_DefendingUnitNum`; right element
  `0x34e` the mirror. So a panel always shows its own side's unit: the current player's selection on one
  side, `g_DefendingUnitNum` on the other. Exactly these two units are ever drawn.
- **Gates before the store**: `004b79b0(unit)` (`49d1da`, `49c68e`; the fog check, a no-op in the port's
  all-visible ruling), then index range and panel index (`49d1f0..49d240`; `49c6a4..49c6ba`). The panel
  element pass `ui_DrawUnitPanelElements` `0049afd0` (D) also needs `DAT_005e1730 >= 0` and
  `[0x5e0644] >= 0` (selected hex) for the current side's panel, and `g_DefendingUnitNum >= 0`,
  `[0x5e0648] >= 0` and `004b79b0` for the other.
- **Idempotent.** `00467860` does not read `+0x7c` (port body `rules::refreshUnitMorale`,
  `combat.cpp`), so a repaint of an unchanged unit writes the same value. `0049de60` paints twice
  (`49dfff`, `49e044`) to no effect.
- **The store precedes the strip.** `49d31b` runs before the draw list (unit-panel-strip.md "Draw list",
  step 10's meters and `0047a030`), and `49c6e3` before the expanded "Mor" value. The meter height,
  the meter colour (#130) and the FP estimate (`00465b50`/`00465df0`) all read the fresh value.

### #103. When each unit is drawn

**Synchronous (one unit, the one just selected).** `input_SelectUnit` `0044a790` (B): for `unit >= 0`,
`44a7e0` stores it in `DAT_005e1730` when its side (`+0xb4`, `44a7d7`) is the current player, else
`44a7e8` in `g_DefendingUnitNum`. Then `44a87d call 004b79b0`, and `44a8a0 call 0049de60(unit)`.
`0049de60` (D) sends `0x503` to three non-panel windows (ids `0x346` `DAT_005f28f4`, `0x347`
`DAT_005f28fc`, `0x349` `DAT_005f4d7c`; `ui_CreateUiWindow` `0043c8d0`), then calls
`ui_RepaintUnitPanel` on the unit's own side panel (element `0x74` side 0 / `0x75` side 1). So it
paints only the selected unit. Other synchronous callers of `0049de60`: `004b7660` (camera centre,
`4b77ba`, which first sets `[0x5e0644]`) and `00417610` (cycle, `41767a`, `4177a5`). `00460490`
(`460537`, from `004601a0`) also calls `ui_RepaintUnitPanel` directly (its callers were not chased).

**Asynchronous (both panels).** `WM_PAINT` (left `00478560` → `ui_RepaintUnitPanel(hwnd, -1, 0)`; right
`0044e000` → `(-2, 1)`; both skipped while `DAT_005e05dc`, the offscreen-composite flag) and `0x503`
(same handlers). `0x503` is sent with `SendMessageA`, so it repaints synchronously. Its only sender to the
panels is `004d2880` (all chrome windows, both panels included), called from `render_LoadMainScreen`
`004a1320` (callers `004bf710` half start, `004d03b0` menu) and `004d2700` (callers `00440270`,
`state_AdvanceTurnLocal` `004c4050`, `004d2d10`). No attack tail reaches it: the attack path's `0x503`
sends go to `5f28f4`, `5f28fc` and `5f4d7c`, not to the panel handles `5e05f0` / `5e05f8` (Stage 37 audit). The trigger is `InvalidateRect` from `FUN_0047b610`, which every
`input_SelectUnitAndSync` `004175e0` reaches through `input_ResetSelectionUiState` `0042af20`
(`0047b610(0)`, `0047b610(1)`: both panels), plus the `0x502` toggles and OS exposure. `WM_PAINT` repaints `DAT_005e1730` and
`g_DefendingUnitNum` at the next message pump. Its timing cannot be pinned from code. Port bound.

**Rules-inherent moments (no player click involved).**

| Moment | Site | Unit drawn |
|---|---|---|
| Half start | `state_AdvanceTurnCampaign` `004bf710`: `4bff05 call 00449cb0(g_CurrentPlayer)`; `4bff12` `DAT_005e1730 = [0x5863e0]`; `4bff4f call 004b7660(hex, unit)` (→ `0049de60`); `4bff87 call 004175e0(-1, unit)` when unit > -1 and `[0x7d0bd8] > 0` (B) | the auto-selected unit (class-4 HQ first; the port's stand-in is `BattleScreen::findFirstPlayerUnit`, with a Corps-level org filter) |
| Scenario load | `00405080`: `DAT_005e1730 = 0`, `40575f call 004175e0` (D) | roster index 0, drawn only if it is on the current side (BULL1 index 0 is Union 2000: it goes to `g_DefendingUnitNum` with `[0x5e0648] < 0`, so nothing is drawn) |
| AI order | `ai_DrlProcessOrderMessage` `00476e60` calls `004175e0(prev, unit)` before it handles the order (`476f08`, `47716d`, `477277`, `4772c5`, `477398`, `4773b1`) (B xref, D order) | the AI unit being ordered |
| Attack setup | `00490290(D0)` after CR 1 (`48ad13`, `48c667`, `48e00c`, `48e900`) → `0044a790` | D0, already stored by CR 1 setup (#99) with unchanged inputs: no effect |
| Ranged order | `00490430` selects the target during its pre-attack animation (D `:217`, `:259`, `:297`, `:341`), after the worthiness rung (`:65`) | the target, before CR 1 re-stores it: no effect |
| Attack tail | `DAT_005e1730 = A0`, `g_DefendingUnitNum = D0`, then `004175e0(-1, A0)`: `0048aba0` `48b8f7`, `48c4f0`; `0048c510` `48d298`, `48deae`; `0048dee0` `48e722`; `0048e740` `48f738` (pushes `[0x519e38]` unconditionally, `48f730..48f738`) (B) | A0 synchronously; D0 at the next `WM_PAINT` |
| Rout flight (Stage 44) | `00497760`: `497d00..497d34` side == `g_CurrentPlayer` → `DAT_005e1730` = unit, `[0x5e0644]` = hex, else `g_DefendingUnitNum` = unit, `[0x5e0648]` = hex; `497d3d call 004b7660(-1, unit)` → `4b77ba call 0049de60` → `00478950` (`49dfff`, `49e044`) → `0049afd0` when `[0x4ec244]` (`478a5d..478a6a`) → `0047a5c0` (`49b372`) → `0049c5e0` / `0049d120` (`47a601` / `47a608`). `004b7660` returns before the repaint when `[0x5f3e05]` (Auto-Select Next Unit, #165) and `[0x5f4e98]` are both 0 (`4b7672..4b7693`), or the hex fails the fog test (`4b76f6..4b772c`) (B) | the routed unit, before its walk (`497d68`), in an attack and at half start; the port stores in `executeRoutFlight` (port bound: the option at its default 1, the fog test passing) |
| Command tails | `004175e0` after Rest `44ccaf`, Dig In `44ce48`, org capture `44d097`, Attack `44d4c3`, leader assign `44d6d8`, formation `45dee7`, deletion `46cdef`, dig-in effects `4bc660`/`4bc791`, Undo `4d1d95`, map click `4175c8` (xref) | the commanded unit, just after the command's own store |

A command-tail store differs from the command's own store only when something changes the refresh
inputs after that store. The `00467c80` [history credit](history.md) changes those inputs for
Rest (kind `0xf`) and Dig In (`0xe`). The port refreshes again on the corresponding selections.
Move (`0x10`) follows the executor’s last store ([history](history.md#move)).

### #103. Executable evidence

- **Oracle shot 13 (BULL1 1003, meter 39 rows): explained by the half-start store.**
  `re/extracted/dyntrace-2026-07-11/roster.bin` (BULL1, turn 1, turn modal OK'd, no order issued) holds
  43 records with exactly one stat9 that is not 90: index 22, id 1003 = 77. 1003 is the class-4 HQ that
  `00449cb0` picks (battlefield.md Task 13). The port's `refreshUnitMorale` on 1003 at load (hex 6134)
  gives 77 (E), and `(77+1)/2 = 39` rows.
- **HARDEE1 has the same pattern.** `re/extracted/dyntrace-oracle-w3/20260731T105448_baseline.roster.bin`
  (gitignored; the committed `re/dumps` copy starts at after-attack-1) has exactly one non-90 unit:
  index 41, id 1017 = 76. 1017 is the only Confederate class-4 unit (MP 18), and the port's refresh at
  its session hex 7362 gives 76 (E). That 1017 is `00449cb0`'s pick is inferred from the class priority. It
  was not checked that `findFirstPlayerUnit` returns it, and #103 turns that pick into rules state.
- **Attacker 42 (1018) dumped 75 after a1: explained by the attack-tail store.** Baseline to
  after-attack-1, 1018 changes only stat7 84→82, stat8 79→76, stat9 90→75, supply 12→11, MP 12→0 and
  `+0xd4` 0→1. `0048e740` has no CR 0x1c refresh against a Range 0 defender (`48f22c..48f253`), so the
  only later store is `48f738` → `0044a790` → `0049de60` → `49d31b`. The port's refresh at 82/76 gives
  75 (`melee_oracle_test.cpp`, "#99" case, E).
- **1019 (index 43): a selection with no order stores.** Between after-attack-1 and after-attack-2 only
  `+0x7c` changes (90→77). Hex, MP, supply, formation, dug-in and history are all unchanged, so no move,
  formation, Rest, Dig In or attack store happened. The port's refresh at the session hex 7061 gives 77
  (E). Only the panel store fits: the session player selected it.
- **The a2→a3 turn boundary is not evidence either way for AI halves.** Every unit whose stat9 changed
  also took an action that stores: the Confederate Rest (supply +2, history +8 → `4bb859`), or a Union
  move, formation change (`45de1e`), Dig In (`4bc76b`) or ranged attack (supply −1, `+0xd4` +1 → CR 1).
  No unit changed stat9 alone. The AI-order selection store is not shown and not excluded.
- **#68 (2021 "41 vs 39" after a5): not #103.** Stage 28 settled it (orders.md "Stage 28 — #104"). The
  bytes show why no later store is needed. Both credits to the retreating slot's side land before the
  retreat: `48b560 call 00467c80(D, 99999, ebx, 6)` and `48b576 (A0, …, 7)`, then
  `48b585 call 00498be0`, whose move (`0044d710` → `0045c1e0`) stores at `45cbc7` at 6958. The credits
  after the retreat, `48b643` (kind `0xc`), `48b682` (`0x13`) and `48b6ba` (`0xa`), all take `A0` with
  99999, so they reach only the attacker's org. The move's tail store therefore already sees 2021's final
  history 8 and gives 39. The tail's `g_DefendingUnitNum = 2021` repaint would write the same 39. The
  port's remaining point is the history term (#42).

### #103. Readers between a draw and the next authoritative store

The authoritative stores are the move (`45c218`, `45cbaf`), formation (`45de1e`), CR 1 setup (`49618a`,
`49620f`), CR 0x1c/0x1d (`4929bb`, `492a30`), the found branch (`498f82`), Rest (`4bb859`) and Dig In
(`4bc76b`). The decompilation grep of `unk_0x4 + 0x78)` finds 34 files.

- Rest `004bb760`, Dig In `004bc690` and formation `0045dc00` only store; none reads first.
- The in-attack readers (`00463f20`, `00463df0`, `00464330`, `00464760`, `00492130`, `00498be0`, the
  `00468xxx`–`0046axxx` firepower variants, and `00466190` under setup) all run after CR 1 setup has
  stored every slot, so the panel store cannot change them.
- The readers below run before any store and can see a value that only a draw produced:

| Reader | Where | stat9 use | Port |
|---|---|---|---|
| Melee ladder rung 4 | `00491260` → `004651c0` (`4651e8..465234`) | difficulty 0: stat9 > 24; 1 / 2: `(160|170 − s7 − s8 − s9) < L.u8` | `meleeDifficultyGatePasses` (`combat_eligibility.cpp`) |
| Worthiness, both ladders | `00464e50` → `00464f70` (melee rung 5; ranged `00490430` `:65`) | attack number `((4·stat9 + L.u8)·0.2 − terrain − elev)·0.02` > 1.2 (1.1 for Range > 1, or class 5 with formation 0) | `attackWorthy` / `attackNumberCore` |
| Move-order validation | `state_ValidateMoveOrder` `0045bd70` (from `input_HandleMapClick` `004161e0`), `param_5 == 0` → `004651c0` (D `:123`); a fail asks a modal (`00483e50(0x74, …)`) | the difficulty gate above | not checked whether the port has this site |
| Charge affordability | `00464a70` (melee rung 6) | the same attack number against 1.2 / 1.4, then a roll ladder | `planCharge` (`orders.cpp`) |
| Manual Rally | `00463aa0`, `00463b40` | attack number + roll | `planManualRally` |
| AI Charge arm | `00476e60` case 3, after `4773b1`: `004373d0` → `00465a20` → `00466190` | difficulty 0: `(stat9 + 210)·0.01` | `fire_terms.cpp:12` (AI driver path) |
| AI redirect | `ai_DrlShouldAttackNow` `00439660` (stat9 < 0x32), `ai_DrlShouldForceReposition` `00439740` (`00464d50(u, 0.1)`) | gates | not ported (redirect tree) |
| AI group average | `0043bb30` | mean stat9 | `ai_planner.cpp:393` |
| Half-start rally sweep | `00463b40` (auto) | attack number | `sweepRoutedUnitsForRally` |

**Verdict: yes, the draw store changes rules outcomes.** It matters whenever a unit's inputs changed
since its last authoritative store and one of these readers runs on it. The common case is a unit's
first order of the battle, which carries the `.UDT` 90 where the refresh gives about 73–77. Each stat9
point moves the attack number by 0.016, so 90 against 76 is 0.22 at thresholds of 1.1 to 1.4. The
order-time ladder re-runs in `resolveAttack` (`attackEligibilityFrom`, before the #99 refresh at
`combat.cpp:1869`) and in `planAttack`, and both read the carried value today.

### #103. Where the port should store

The original stores for two units only (the selection and `g_DefendingUnitNum`), at selection, at the
attack tail and at each repaint. The port draws from `const BattleModel` (`BattleHud::drawUnitPanel`),
and headless, grind and replay runs never draw, so the renderer is the wrong place. Reuse
`rules::refreshUnitMorale`; it needs no new formula helper.

1. **Selection.** Store in `BattleScreenInput::noteSelection` (`battle_screen_input.h:289`). It is already
   the one funnel for the right-click (`handleMapRightClick`, = `0044a790`), `devSelectHex`,
   `aiSelectUnit` (AiTurnDriver, = `00476e60`'s per-order selection) and `selectFirstPlayerUnit` (half
   start and battle open, = `004bf710`). `BattleScreenInput` holds every table `RuleTables` needs
   (`unitTypes_`, `weapons_`, `tileInfo_`, `terrFx_`, `transFx_`, `model_.set.map`). Also re-select
   after a save is restored (original load paths `40575f`, `405be4`, `40c5c6`).
2. **Attack tail.** In `rules::resolveAttack` (`combat.cpp`), after `recordDefensesThisTurn` and the
   removal clear, store the attacker unless it left the roster (the six `004175e0(-1, A0)` sites above).
   This is the one entry the shell, the AI driver, `attack_grind.cpp:193` and the oracle replay all
   share. It gives 1018's 75 in a1.
   - The `0048e740` tail has no CR 0x1c, so every ranged attacker's final stat9 changes.
   - **D0 belongs to the shell (#131).** Its tail store comes from the asynchronous `WM_PAINT`.
     The rules replay does not need a second store.
     - a1's 2021 = 72 is `0048e740`'s in-loop defender CR 0x1c (`48f15f push 0x1c`, `48f161 call
       00492130`, before `00463df0`). The port's refresh at the post-a1 stats (77/72, 977 men, history 0,
       6959) gives 72 (E).
     - a2–a5 match the port's existing tail refresh.
3. **Grind.** The port has no rules-side selection; `noteSelection` is shell code. `runAttackGrind`
   (`attack_grind.cpp`) picks its attacker by id or `nearestLivingEnemy` and calls `resolveAttack`
   directly, with no selection. It should call `refreshUnitMorale` on its attacker once before the first
   attack, standing in for the player's selection. The tail store covers every later attack.
4. **Not in the renderer, and not at the head of `resolveAttack`.** A head store would break Stage 28's
   approach rule, under which `executeAttackPlan` puts back the stat9 the ladder read before the move.
   A store at selection keeps that rule: the ladder reads the selection value, as `00416c10` does.

**Port bounds and side findings (not in scope).**
- #161 moved 00449cb0 into rules. Both rules-only turns and the opening
  of the attack grind now apply the same queue-head store as the screen.
- #131 follows the primary defender in the shell after combat, as detailed below.
- Once #42 lands, its `00467a60` org-wide credits change a shown unit's inputs without a store, and
  only a repaint updates them. Port bound.

### #130. `FUN_0047a030` and its chain (B)

```
M(u) = 00464e00: n = 4*stat9(+0x7c, 464e1e) + L[+0x70](464e25), int; M = n * 0.2[4ea1d8] * 0.02[4ea308]
C(u) = 004650b0: n = 4*stat7(+0x74, 4650ce) + L[+0x6c](4650d5), int; C = n * 0.2 * 0.02
       L = 0044aed0(u) (464e09, 4650b9); 004650b0 is 13 lines.
00464d50(u, p): base = 1.2 [4ea2f8]; Range(weapon[roster+0x68]*0xdc+0x8c) > 1 (464d8b) -> 1.1 [4ea260];
                class(+0x2c) == 5 and formation(+0xb0) == 0 (464db5, 464dbc) -> 1.1;
                return M > p + base  (464dd9 fcom, test ah,0x41: strict)
00464ca0(u):    t = 1.2 (464ca3/464cab) if class 5 and formation 0 (464cda, 464ce1), else 1.4 (464cea/464cf2);
                if C < t - 0.3 [4ea1e0] -> 0 (464d0d..464d23; equality passes);
                return t < M (464d2c..464d39: strict)
0047a030(u):    a = 00464d50(u, 0.0)                      (47a036..47a043)
                col12 = UNITTYPE[roster+0x60]+0x58        (47a052..47a064)
                b = col12 == 0 ? 00464d50(u, 0.2)          (47a076..47a081: 0x3fc99999:9999999a)
                               : 00464ca0(u)               (47a06b)
                !a -> d74 low (47a0a9); a && !b -> d78 mid (47a09f); a && b -> d7c high (47a091)
```

- `+0x58` is UNITTYPE column 12, `Charge?`: the loader `00406df0` case `0xc` writes `param_1[0x16]` (D),
  and `+0x48` holds the resolved BRANCH index (docs/formats/spread.md), which shifts the columns. So the
  colour means: low, the unit fails the plain attack-number test; mid, it attacks but is not strong (no
  Charge? column: M ≤ base + 0.2; Charge? column: not charge-ready); high, it is.
- `00464ca0` is the hex-free form of the first steps of `00464a70` (`orders.h` `planCharge` doc: same
  1.2 / 1.4 and −0.3, the same readiness-first order). `004650b0` is the port's `chargeReadiness`
  (`00465100`) with `fromHexId == targetHexId` (signed square 0). `00464e00` is `attackNumberCore`'s
  expression with no terrain and no elevation.
- **The slots are both ported.** `+0x6c` = u7 (`LeaderInfluenceSlot::kSeverityBias`) and `+0x70` = u8
  (`kBreakpoint`), `leaderInfluenceValue` (`combat.h`), at difficulty 0 exactly (record, `0044b8b0`
  rescale, clamp 1..99). The difficulty ≠ 0 echelon blends are the existing bound. The issue's "the
  `+0x6c` slot is unported" premise is stale: both branches can be ported today with existing helpers.
- `00464d50` is also called by the AI's `ai_DrlShouldForceReposition` `00439740` with `p = 0.1`, so it
  belongs in rules. The HUD hookup is `battle_hud.cpp`'s `kMoraleFillTier` (the `FUN_0047a030` comment
  near line 452).
- **Precision.** Ties fall at n = 275 / 300 / 325 / 350 for M (thresholds 1.1 / 1.2 / 1.3 / 1.4) and
  n = 225 / 275 for C (t − 0.3). The original runs on x87, the port in double. Under MSVC's default
  53-bit precision control the products round as in double. This was not checked here; `planCharge`
  made the same choice.

### #130. Evidence (E)

- **Oracle 13**: 1003 is class 4, `Charge?` 0, Range 0, u8 83, and M = (4·77 + 83)·0.004 = 1.564 >
  1.4, so a and b both hold and the fill is `d7c` (green), which shot 13 shows. The carried 90 is also
  green, so shot 13 confirms the formula and branch but cannot tell the refresh apart.
- **Corpus at load** (port refresh, probe): BULL1 27 high / 2 mid, HARDEE1 46 high. Units whose colour
  depends on the #103 store, carried 90 against refreshed:
  - BULL1 2012 (68) and 1006 (71): both `Charge?` 1, high → mid.
  - GETTY1 1, SHILOH1 3, MALVER2 3, KENNES1 1; 2VICKS1 and WASH2 0.

  So #130 without #103 draws the wrong colour for those units.

### Sizes

- **#130: small.** Two hex-free helpers (or one shared attack-number core), a tier function in rules and
  the HUD hookup, about 40 lines. Tests: both branches, the 1.1 thresholds (Range > 1; class 5 with
  formation 0), the 0.3 readiness gate, and corpus BULL1 1003 high plus 2012 and 1006 mid after the
  store. No unported dependency. Land it after or with #103.
- **#103: small code, medium churn.** The code is a few lines: the selection funnel, the store at the
  `resolveAttack` tail, re-selection after a restore, and optionally the grind. The churn:
  - Screen tests that hand-set stat9 and then select: `battle_screen_test`, `battle_hud_test`,
    `charge_screen_test`, `indirect_fire_screen_test`, `melee_ladder_screen_test`,
    `order_notice_screen_test`, `ai_battle_e2e_test`.
  - `resolveAttack` tests that read a ranged (`0048e740`) attacker's final stat9: `combat_morale_test`,
    `indirect_fire_test`, `melee_volley_test`, `charge_test`. Unconfirmed: the list comes from a grep, and
    no test was run.
  - AI and HUD screenshot churn: group averages and FP numbers.
  - `melee_oracle_test`'s a1 "not established" note becomes a positive check of 75.

### Stage 37 outcome

- **Shot 13 is BULL2H, not BULL1** (Stage 35, #147). Its 39-row meter is BULL2H 1015, the opening
  auto-select's pick there, whose refresh is also 77. The BULL1 `roster.bin` gate above (1003 = 77) stands
  on its own; both are corpus tests of the opening auto-select (`battle_screen_test.cpp`). The #130 colour
  reasoning for 1003 holds as arithmetic; the corpus test checks it directly.
- **Ported stores.** `BattleScreenInput::noteSelection` (every selection, including the opening
  auto-select, so a restored battle re-stores through it and the save format is unchanged);
  a load's saved selection, re-selected after that auto-select as `0040bfa0` does at `40c5c6` (a second
  store; `BattleScreen::pendingRestoredSelection_`); the AI's per-order selection, made before the order's
  target returns for the cases that select at `4773b1` (3/4/5/6/7/9/0xa/0x46/0x47/0x48/0x4a/0x4c; not 8 or
  0x49), so a no-op order still stores; `rules::resolveAttack` after the tail bookkeeping, for the
  attacker when it has men; `runAttackGrind` once before the first attack.
- **The tail guard is port bound 4, not a match.** Every port removal zeroes the men, so `men > 0` is the
  removal guard. The original would still draw and store a 0-men attacker that was not removed; the port
  evicts it (port bound 4) and skips it. a1 through `resolveAttack` gives 1018's dumped 75, and
  HARDEE1 1019's selection with no order gives the dumped 77 (at its session hex 7061). No
  `resolveAttack` expected value moved and the a2-a5 replay stayed green.
- **Precision settled.** The CRT's FP init (`4dee20`, reached through the initializer pointer at file
  offset `0xfe230`) calls `4e2440` = `_controlfp(0x10000, 0x30000)`, i.e. `_PC_53` under `_MCW_PC`. The
  original therefore runs at 53-bit precision, so the products round as in double, and the tie sums (#130
  Precision above) fall the way the port's tests pin them. Five CRT math helper groups (`fnstcw` at
  `4de0d4`, `4de98e`, `4deadc`, `4dec46`, `4ded97`) OR in `0x33f` (64-bit precision, all exceptions masked)
  around their own x87 sequence and restore the saved word afterwards. `_ftol` (`4df1cf`..`4df1e4`) sets only
  the rounding bits (`or ah, 0x0c`: truncate) around its `fistp` and restores them. None of them is on this
  path. The port's build is an open question: #166 (arm64 floating-point contraction against x87 double
  rounding).
- **Defender panel (#131).** The synchronous `0x503` targets `5f28f4`, `5f28fc` and `5f4d7c`.
  The panel handles `5e05f0` and `5e05f8` receive a later `WM_PAINT`. The shell represents that
  paint at the end of a committed attack. `0048aba0`, `0048c510` and `0048dee0` select the primary
  defender, clearing the panel on removal. `0048e740` leaves the inspected enemy alone on empty
  or friendly impacts. Deletion clears the selection in `004a7890`. A hidden unit fails
  `004b79b0`, so only a visible defender gets the `0049d120` morale store at `49d31b`.
- **Orders during inspection (#131).** `0044a790` retains the playing side's `005e1730` when
  selecting an enemy. ButtonBar1 (`004bad20`), the Orders menu and D/R/F use that unit as the
  panel icons already do. On success `004175e0` returns selection to the acting unit.
- **Known missing store sites (not wired in the port).** The Select Next / Select Previous menu items
  (#164) and the Auto-Select Next Unit option (#165; `DAT_005f3e05`, default 1 in the original, a `false`
  pref in the port that nothing reads) each select a unit, so each would store. Neither exists in the port,
  so neither stores.
- **Move-order difficulty gate unported.** At `0045bd70` the port has only the routed check
  (`0045bd70:30`). The `param_5 == 0` call of `004651c0` (D `:123`; a fail asks the `0x74` modal) has no
  port: `meleeDifficultyGatePasses` is called only from the melee ladder. Outside this stage's scope.

## Panel handover (#131)

`004bf710` clears both `005e1730` and `005f4d60` before its phase flip.
`0042af20` then calls `0047b510` and `0047b590`. Empty panels get zero
live rows. The per-side choices in `004f6bd4..004f6be8` survive and are
copied back on selection. `0047b610` also clears a defender who is now on
the playing side. Only the new queue head fills a panel at handover
(`4bff05..4bff12`). Until the next inspection or attack, the empty
defender blocks hover hints (`0042ae30`).
