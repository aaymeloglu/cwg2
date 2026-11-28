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

Positions unchanged (leader name (7|0x14, 0x3f), org name (0x71|0x7e, 0x3f),
font `DAT_005f28d4`).

- Leader slot: if row 0 state == 2, `g_RankTable[leader+0x64]*0x2c + 4`, the
  rank name (leader +0x64 = resolved RANK.TXT index, `00408b70`); else
  `leader + 4`, the name. `leader` = `FUN_0044b7a0(unit)` (below).
  Oracle 48: "Brigadier Gen" = rank 1008 of P.G.T. Beauregard (BULL1.LDR).
- Org slot: if row 1 state == 2, roster `+0x34` = .UDT field 3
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
0 in all shipped data (`docs/formats/ldr.md`); its only runtime writer is
`FUN_00427f50` (attached-org system, unported). With the port's data the gate
reduces to `side == current side` in both.

Pips (`FUN_0049bf60`): `v = roster +0xd4`; `n = v/2`; `big = n/5`, `small =
n%5`, but `big = 4, small = 0` when `v > 20`. Big pips: SCRNPART (`0x19f`,
`0x60`) 8x8, transparent (`DAT_004f2db8`), at x = +10, +18, .. (step 8), y +0x2e;
then x -= 2 and small pips (`0x1a7`,`0x60`) 8x8 transparent (`DAT_004f2dbc`),
step 7. Roster `+0xd4` = .UDT field 26 at load (`00405ff0` case 0x1a ->
`piVar6[0x11]`, range 0-10), then incremented by 1 or 2 per combat and capped at
40 (`0048e740:456,483`, `0048aba0`, `0048c510`, `0048dee0`,
`combat_DrlDoCombatRule:127`); no decrement found. The port has no counterpart
(combat.h "roster +0xd4 counter"). Oracle 48: field 26 = 0, no pips.

### Unresolved

- Who sends `0x502` with `wParam 0xffff` (toggles rows 0-2 together) is not
  pinned.
- Row 2 expanded terrain (`FUN_0049b420`) not read.
- Whether the persisted toggle copies are saved with a game is not checked.
