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
written only by the unported `00427f50`. `0044b220` tests the commander's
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

**Out of scope, but seen:** the name strip's leader slot (`0049aa30`) also
reads this gated `0044b7a0` record. For an own-side unit with an attached
org, the original shows the commander's name; the port draws `bu.leaderIdx`
in all cases. This is an issue draft if any shipped .UDT sets field 22.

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

### AI-half gate (#137): `input_CanHumanAct` `004869b0`

```
if (g_AiAutoPlay == 1 && DAT_005e069c != 0) refuse   // 0x5e069c: set only by net code (00456930, 00457200, ...)
if (param && g_AiAutoPlay == 1 && g_LocalPlayerSide != g_CurrentPlayer) refuse
refuse = audio_PlaySfx(0x41b, 1); return 0
```

The first case is a modem game. In a single-machine game the second case
refuses exactly the AI's half (ai.md "Seat encoding": `g_AiAutoPlay` is 1 only
for an AI half, and the local side is the human's). In hotseat
(`g_GameType` 3) `g_AiAutoPlay` is never 1, so nothing is refused. In
computer-vs-computer games `g_AiAutoPlay` is always 1, and the local side keeps
its .bss value 0 (confirmed by the audit's byte scan for `e4 3d 5f 00`: no
computer-vs-computer writer). So side 0's half is not refused. The port's
panel gate (`BattleScreen::panelClicksRefused`) follows that: an AI half is
refused unless both sides are AI and side 0 is playing. The other ported
`004869b0(1)` sites (the map click) still use `aiControlsCurrentSide()`. `0x41b` is outside the SOUNDFX table and plays
nothing (av.md), so the refusal is silent.

Both panel procs call `004869b0(1)` at the top of WM_LBUTTONDOWN (`00478560:68`,
`0044e000`), before the zone hit test. So every left click inside either panel
window is refused during an AI half, wherever it lands. WM_MOUSEMOVE / 0x84
(`input_HandleMouseMessage`) is not gated, and neither are the minimap or the
button bars, which are separate windows. The minimap floats above the panels, so a
click on the minimap where it overlaps a panel reaches the minimap.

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

The inner areas carry 96-102 (`0x408`=96 "Movement Points Remaining" ...
`0x403`=102 "Unit Type"), the mode icon 105 (via `input_GetChargeRallyCursorCmd`),
and the name strips 107 / 108. Those are out of #144's scope.

**Latch.** The left stat click (`0x350`) calls `input_ResetMsgBarText` after
the flip (`00478560:74-75`, `478721-478727`); the right one (`0x351`,
`44e19c-44e1be`) does not (audit). The repaint's `input_RefreshCursorHover`
re-routes the hover with an unchanged area id, so nothing is redispatched. The
bar stays at its default until the pointer enters another area. The portrait
and terrain clicks don't reset the bar. Moving into no area (id -1) resets the
bar to blank (`0044fa80`). The AI status (`00434b70`, strings 662/663/664)
writes the bar directly, so the last write wins over a latched hint (audit).

**Port.** The panel's hover hint is latched when the pointer enters an area,
computed from the first-match table. The inner areas yield no text until their
hints are ported. A left stat-row click clears the hint; a right one doesn't.
Entering no area blanks the bar, the map hint included (BattleScreen then
recomputes its own map hint on the same move). The AI status write
(`setStatusText`) drops the latched hint. The port's half-open rects drop the
inclusive right and bottom edge pixel, as the click zones already do.

### Leader-name click (#144, not ported)

Zone `0x288`, relative to the portrait element: (0xe,0x3b)..(0x68,0x45)
(`0043d060`). The click (`00478560:91-98`) needs:
- `g_EditorMode == 0`;
- `FUN_004d6ba0() == 0`;
- row 0 state == 1 (`DAT_005286c8 != 1` returns).

It opens dialog 124 "Name Change" (an Edit control `0x417`, limit 0x14, plus
Confirm and Cancel) with mode 0. `ui_NameChangeDlgProc` (`0047bbe0`) maps mode
0 to leader = 1 and panel 0 (4/5 for the right panel). On Confirm,
`ui_ApplyNameChange` (`0047bd90`) with leader = 1 writes
`GetDlgItemTextA(0x417)` (at most 0x13 chars) to the **leader table**
`g_LeaderTable + idx*0xa0 + 4`. idx is roster `+0x70` when the attached-org
slot `+0xc0` is 99999, else the org table's `+0x68`.

The roster `+0xc` / org-name write (0x1e chars, then copied to org `+4`) is
the **unit**-name path: zone `0x364` (0x72,0x3b)..(0xcc,0x45), gate row 1
state == 1, mode 1. #144's text conflates the two.

The port's names come from the immutable scenario roster. `save_file.cpp`
serialises no names, and `restoreBattle` rebuilds them from the scenario. So
the rename needs mutable name storage, a save-format bump, and a battle
modal hosting `ui/editbox.h` (the widget exists; only `load_save_screen`
hosts it). Out of this stage.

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
| 24, 25 | R | Army of NE VA (BULL1 2005 at 7520 or BULL2H 2005 at 7720; ambiguous) | 513 | 13 | matched |
| 27, 28 | L | Archer's Bde (GETTY2H 1000, 312) | 513 | 13 | matched |
| 48 | L | Potomac Army (BULL1 1003, 6134) | 33025 | 3 | matched |

Only two shots have hex evidence that doesn't come from the thumbnail:
- Shot 23: `battlefield.md` measured its viewport at cols 63-76, rows 44-51.
  That holds BULL2H 6946 but not BULL1 6134.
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

