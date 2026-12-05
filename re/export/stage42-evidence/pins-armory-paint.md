# Stage 42 pins: Armory painting and art

This file covers what `pc_weap.c` draws, where it draws it, and from which art. The wndproc, the click
table, the help bar and the modals are in pins-armory-screen. The formulas are in pins-armory-logic.
Labels: (bytes), (decomp), (corpus), (oracle capture), (inferred). All coordinates are 640x480
framebuffer pixels. "Port" names the file and function a fact lands in.

Scripts in this folder:
- `lbm_png.py`: decodes a PBM LBM.
- `cap_align.py`: finds a capture's offset.
- `overlay47.py`: draws the pinned rects over capture 47.
- `verify_strip47.py`: pixel checks in capture 47.
- `palette_check.py`: the green palette entries.
- `raw-4ceb10.txt`: the disassembly of `004ceb10`.

## 0. Corrections to the sizing doc and the brief

The sizing pass named the painters by call shape. These are the real jobs (decomp, bytes):

| fn | sizing name | what it is |
|---|---|---|
| `004cc540` (+`004cca60` meters, `004ccb70` strength bar) | "roster/portrait strip" | the selected brigade's **compact stat strip**: the battle unit strip, redrawn from the org record |
| `004cc880` | "roster/portrait strip" | **one weapon card** of the grid |
| `004ccf30` | "weapon grid" | the **WP/HH (or R/AP) stat box**, used by a card and by the selected-weapon slot |
| `004cd3c0` | "selected-brigade panel" | the **three leader slots** (portrait or ratings box) plus the **dismiss buttons** |
| `004cd950` | "selected-brigade panel" | the **leader ratings box**, the Armory's copy of `0049ba10` |
| `004ceb10` | "leader-ratings overlay" | the selected brigade's **expanded stat block**, the Armory's copy of `0049c5e0` |

Other corrections:
- **The toggles the sizing doc left unread (decomp):**
  - Control `0xb` (`DAT_00515498`, init 0) swaps the compact strip (0) and the expanded block (1).
  - Controls `0x1e`/`0x1f`/`0x20` (`DAT_0051549c`/`a0`/`a4`, init 1) swap leader slot 1/2/3 between the
    portrait (1) and the ratings box (0). The init is in `004cdf50`.
- **Strings.** 674, 675 and 676 are help-bar strings only. Their one reader is
  `input_HandleMsgBarCommand` `0042a150`: hover `0xcbf` gives 674 (`005e1290`), `0xcc0` gives 675
  (`5e1294`) and `0xcc1` gives 676 (`5e1298`) (decomp). The painters read **706** "Purchase:" (`005e1310`),
  **718** "Avail:" (`005e133c`), which the sizing inventory lacks, and **424–434** (Infl … FP) (bytes,
  `string_slot.py`).
- **The availability constant.** K at `004ea5a0` is **0.01** (bytes).
- **WEAP_BIG is cut twice.** Neither the sizing doc nor the brief notes it.
  - The Armory cuts its own copy at a 174x22 pitch (§1.3).
  - `ui_LoadWeaponPortraits` cuts a 175x23 table at `0x518a00`. That table has **no reader**: the image
    holds 3 dwords in `[0x518a00,0x5193e0)`, two in the loader (`49a999`, `49a99f`) and one in `0049b760`,
    the terrain table's loop-end bound at `49b865` (bytes, scan; VAs checked with `disasm.off`).
  - **The port has no WEAP_BIG loader.** The sizing doc's reuse table says `battle_hud` loads
    `WEAP_SML`/`WEAP_BIG`, but `battle_hud.cpp` loads only `WEAP_SML.LBM`. The 174x22 cut is new.
- **`00479340` is not used by the Armory.** It is a battle unit's pic index (`g_CombatWeaponPwrTable+0x3d`
  − 1, assert < 0x28). Its callers are `0042f5a0` (the dead 0x3d9 tree) and `0047a660` (callgraph).

## 1. Art

### 1.1 Loads (WM_CREATE, `004cb650`; decomp)

| file | into | cut by | port |
|---|---|---|---|
| `weappart.lbm` | `DAT_005f44e8` | `004ce090`: 26 rects from the table `0x4fe540` into sheet `DAT_00505518` (§1.2) | new constant table; `loadLbm(picsDir/"WEAPPART.LBM")` |
| `weappurc.lbm` | `DAT_005f4164`, the backdrop | none; WM_PAINT copies it whole (0x12c00 dwords) to the framebuffer first | `blitImage(fb, art, 0, 0)` as in `hospital_report_screen.cpp` |
| `weap_big.lbm` | `DAT_005064d0`, `bigWeapBuffer` 0x4b000 | `004ce090`: 63 cells into `DAT_00505bf0` (§1.3) | new |
| (already loaded) `scrnpart.lbm`, `weappart.lbm` | `DAT_005815d0`, `DAT_00582120` | `004554b0` / `00455140`, the battle HUD's slices | `battle_hud.cpp` constants (§9) |
| (already loaded) `weap_sml.lbm` | `DAT_005193e0` | `ui_LoadWeaponPortraits` | `battle_hud.cpp` `kWeapSml*` |
| (already loaded) leader portraits | `DAT_00602870` | `0041de70` | `ui/leader_portrait.h` |
| (already loaded) `mouse01.lbm` | `DAT_00583010` | `00453f70` | new cut (§1.4) |

**Palette.**
- The three WM_CREATE decodes all pass the palette buffer `0x5f41a0` (decomp, `sprite_DecodeImage` reads
  CMAP whenever the pointer is non-null). So **WEAP_BIG's CMAP** is the one that
  `render_SetPaletteRange(0x5f41a0, 10, 0xec)` installs: entries 10–245.
- It differs from WEAPPART, SCRNPART, WEAP_SML, FONTS, MOUSE01 and MAINSCRN in exactly 5 entries:
  **32 and 72–75 are pure green** (0,255,0) (corpus, `palette_check.py`).
- Of everything the Armory blits, only WEAPPART sprite **0x19** uses those indices: 9 pixels, the
  purchase picture's 60 ms press frame, campaign only. The figurines, type cards 0–3 of both sides,
  every SCRNPART cell used, the CLEADER/ULEADER grids, FONTS rows 0..0x2c, WEAP_SML, WEAP_BIG and the
  done cells contain none of them (corpus).
- Rows 460–479 of WEAPPURC are index 0, which the range does not set; it shows black.
- **Port:** install WEAP_BIG's palette for 10..245 with 0 black, as `hospital_report_screen.cpp` does.
  That is faithful and costs nothing.

### 1.2 The WEAPPART sheet `DAT_00505518` (table `0x4fe540`, 5 dwords each: x, y, w, h, keyed; bytes)

| id | src x,y | w x h | keyed | used for |
|---|---|---|---|---|
| 0 | 0,0 | 183x57 | no | weapon card frame |
| 1–4 | 183+26k, 0 | 26x22 | no | type filter buttons, **selected** (inset): infantry, cavalry, artillery, specialist |
| 5–8 | 287+26k, 0 | 26x22 | no | type filter buttons, normal |
| 9 / 10 / 11 | 391 / 448 / 505, 0 | 57x18 | no | "Dismiss": normal / pressed / disabled |
| 0xc / 0xd | 183 / 218, 29 | 35x22 | no | page arrows: prev ← / next → |
| 0xe / 0xf | 253 / 288, 29 | 35x22 | no | pressed arrows: **← / →** (see §8) |
| 0x10 / 0x11 | 0 / 183, 117 | 183x57 | yes | card outline: red (the brigade's current gun) / white (the selected card) |
| 0x12 | 366,118 | 9x4 | no | list-widget thumb |
| 0x13 | 0,420 | 13x58 | no | the scroll strip left of a leader slot |
| 0x14 | 13,420 | 71x58 | no | the leader portrait frame |
| 0x15 | 557,189 | 63x71 | no | price panel, right (hands with money) |
| 0x16 | 557,117 | 63x71 | no | price panel, left (wagon) |
| 0x17 | 0,0 | 182x56 | no | unused: no immediate 0x17 is pushed with the sheet in `004cb4c0..004cfad0`; the register-pushed frames are the computed filter and dismiss choices (bytes) |
| 0x18 / 0x19 | 0 / 66, 56 | 65x60 | no | price panel, middle (purchase): normal / pressed |

### 1.3 WEAP_BIG cells `DAT_00505bf0` (`004ce090`; decomp)

- **Grid:** x = 0, 0xae, 0x15c (while x < 0x20a); inside each column y = 0, 0x16, …, 0x1b8 (while y + 0x16 <
  0x1ce). Cells are **174x22 (0xae x 0x16), opaque (keyed 0)**, max 0x3f. That gives **cell i at
  (174·(i/21), 22·(i%21))**, i < 63.
- **The index** is weapon `+0x74`, which is `Graphic ID − 1` (`004ceaf0`). It is the same index as WEAP_SML,
  so `weaponPictureCell(graphicId)` gives it.
- **The pitch quirk (corpus, harmless).** The art's column separators are at x 174 and 349, so the art
  pitch is 175 and the rows are 22 (index 0 begins at y 462).
  - Column 1 cells take x 174–347: the left separator plus 173 px of art, losing art column 348.
  - Column 2 cells take 348–521: art column 348 and the separator at 349, then 172 px.
  - Column 0 is exact.
  - Capture 47's page 0 shows Graphic IDs ≤ 13 only, so this is bytes and corpus only.
  - Port it faithfully: cut at 174.

### 1.4 The done button (MOUSE01 sheet `DAT_00583010`, `00453f70`; decomp)

- Normal `DAT_005812e6` = MOUSE01 (0x1eb, 8) and pressed `DAT_005812e0` = (0x1eb, 0x1e). Both are 35x18,
  keyed 1.
- This is **not** the hospital screen's done cut (`0x4eb0b8`: (302,37,35,17)). It needs a new constant.

## 2. The root `004cc100` and the paint order

WM_PAINT copies the backdrop, then calls `004cc100` (bytes `4cc100..4cc2bd`: the calls, tests and pushes
below, in this order). Paint runs only while `DAT_005e05dc == 0` and the done flag `DAT_005054f0 == 0`.

1. Price-panel pictures: 0x16 at (0x1ba,0x170), 0x18 at (0x1fc,0x170), 0x15 at (0x23e,0x170). They are
   always drawn.
2. If a brigade is selected (`DAT_00515478 >= 0`):
   1. cards `i = first .. min(first+12, count)−1`, each `004cc880(i)`;
   2. the prev arrow 0xc at (5,0x159) if `first > 0` (`004ce110`);
   3. the next arrow 0xd at (600,0x159) if `first+12 < count` (`004ce140`);
   4. the selected brigade's current gun: the WEAP_BIG cell at (0xcb,0x158) (`004cc9f0(-1,…)`) and its stat
      box `004ccf30(-1, 0x18b, 0x158, 1)`.
3. The filter buttons, `004cd1b0` (§5).
4. The price panels, `004cc300` (§4).
5. The leader slots and the dismiss buttons, `004cd3c0` (§6).
6. If a brigade is selected: when toggle `0xb == 0`, the SCRNPART plate `DAT_004f2cb5` (left compact,
   (0x91,0x99) 145x60) at (0x124,0x16f), then `004cc540` (§7.1). Otherwise `004ceb10` (§7.2).
7. The list widgets, by `FUN_00448120`: lists 0 and 1 only in mode 0 (no type filter), list 2 always (§6.4).
8. Done: `DAT_005812e6` at (600,0x1b9).

- `first` is `DAT_00515488`, a multiple of 12, and `count` is `DAT_00505be0` (the filtered weapon list).
- With no brigade selected, the screen shows only the backdrop, the pictures, the filters, the money
  panel, the leader slots that exist, and done (decomp).
- **Port:** new `ArmoryScreen::render`, in this order.

## 3. The weapon card `004cc880(i)`, the grid and the stat box

### 3.1 Layout (decomp; oracle capture: all 12 cards of capture 47 fit, see `overlay47.py`)

- `s = i − first`. The card origin is **(cx, cy) = (0x18 + 0xcc·(s%3), 0x12 + 0x55·(s/3))**: 3 columns 204
  apart and 4 rows 85 apart.
- Draw order, offsets relative to (cx, cy):

| # | fn | what | where | font / art |
|---|---|---|---|---|
| 1 | `004cc960` | frame sprite 0, then the outline | (0,0) | the outline is 0x10 red if `W[i] == org.weapon` (`+0x60`); **0x11 white if `i == selected`** (`DAT_00515494`). White wins. |
| 2 | `004cc9f0` | WEAP_BIG cell of `W[i]` | (+4,+4) | 174x22 opaque |
| 3 | `004ccbf0` | weapon name, `W+0xc` (WEAPON.TXT col 3, the full name) | (+5,+0x1e), **clipped** to the rect (+5,+0x1e)–(+0x71,+0x28) | `5e0660`, `FUN_004d5760` (preserve ink, kerned, clip) |
| 4 | `004ccc50` | `"%s %d"` (`4f5ff4`) of string 718 "Avail:" and `004ce1f0(W)` | (+8,+0x2a) | `5e0660`, `4d5760`, no clip |
| 5 | `004cccc0` | `"$"` (`4fec78`) at (+0x6f,+0x2a); then `"%d"` of bullet cost `W+0x6c` (col 9 Supply Cost) | right-aligned, `4d5bc0` align 2 at x+0x89, so the right bound is **+0x88**; rect left +0x72 | `5e0660` |
| 6 | `004ccd70` | `"$"` at (+0x6f,+0x1e); then `"%d"` of price `W+0x70` (col 10 Weapon Cost) | same, right bound +0x88 | `5e0660` |
| 7 | `004cce20` | bullet pips, `004cce60(cx+0x69, cy+0x27, W+0x68 Full Supply)` | §3.3 | SCRNPART pips |
| 8 | `004ccf30` | stat box `(i, cx+0x8e, cy+0x1c, 0)` | §3.2 | `5e0660` |

- `W[i]` is `DAT_00506640[i]`, the weapon index of list slot i.
- Name clipping (`FUN_004d5760`, decomp):
  - Draw nothing if `clip.right < cellW + x − 1`.
  - Otherwise draw a glyph, advance, apply the f/j/y kern, and continue while `adv(next) + pen − 1 <=
    clip.right`.
  - Capture 47 shows ".69 Farmer SB Musk", "1842-Palmetto SB M", "US '55-Hrprs Ferry" (oracle capture).
  - **Port:** new `FontAtlas::drawTextPreserveClipped(fb, x, y, s, clipRight)`, beside `drawTextPreserve`.
- The default clip rect `DAT_004fc0a0` is (0,0,639,479) (bytes).

### 3.2 The stat box `004ccf30(i, x, y, raise)` (bytes `4ccf30..4cd106`, decomp for the tail)

- Weapon: `org.weapon` (`+0x60`) when i == −1, else `W[i]`.
- The first line is in the rect (x+2, y+2)–(x+0x23, y+0xc). It is a label at align 0, then `"%d"` at align
  2, so the right edge is x+0x23 (`FUN_004d5c80`). Font `5e0660`.
- The second line is in the rect (x+2, y'+0xe)–(x+0x23, y'+0x18), with **y' = y − 3 when raise != 0**
  (`(raise==0)−1 & 3`).

| `W+0x8c` (col 17 Range) | line 1 | line 2 |
|---|---|---|
| ≤ 1 | `"WP"` (`4fec84`), `+0x5c` (col 5 Power) | `"HH"` (`4fec80`), `+0x60` (col 6 HandtoHand) |
| > 1 | `"R"` (`4fec8c`), `+0x8c` Range | `"AP"` (`4fec88`), **`+0x60` HandtoHand** (`4cd05e`) |

- **Quirk (bytes, no capture).** The card's "AP" reads `+0x60`. The expanded block's "AP" (§7.2) and the
  battle expanded view read `+0x5c` Power. For a 12# Napoleon SB the card shows AP 30 and the panel AP
  15 (corpus).
  - It is harmless: a display mismatch, with no effect on play. Port it faithfully unless Andy rules.
- Corpus: Range > 1 holds exactly for the unit types 1006–1012, so the two branch tests (here Range,
  `004ceb10` unit type) agree on every shipped weapon.
- **Port:** new `drawWeaponStatBox`. For the `4d5c80` align-2 draws, the right edge is the rect's
  `right` itself (pen = right − width). That differs from `drawTextRightAligned(x)`, whose bound is x−1.
  So call it with `right + 1`.

### 3.3 Pips `004cce60(x, y, n)` (decomp; oracle capture)

- Singles (`n % 5`) come first, drawn at x, x−3, x−6, …. Then groups (`n / 5`) continue leftward, 5 apart.
- The cells are SCRNPART 5x12 keyed (port `kPipSingleSrcX` / `kPipFullSrcX`): Confederate single `d98`,
  group `d9c`; Union `da4` / `da0`. The side is `g_CampaignSideFlag`.
- **This runs right to left, singles first.** The battle strip (`0049dd30`) runs left to right, groups
  first.
- Capture 47 confirms it: the brigade's supply f11 = 8 shows singles at 0x13d, 0x13a, 0x137 and a group at
  0x134 over the third single (`verify_strip47.py`, 1.0 matches).
- **Port:** new `drawPipsRightToLeft`. Lift the pip cell constants out of the `battle_hud.cpp` anonymous
  namespace.

## 4. The price panels `004cc300` (trade-in: bytes `4cc373..4cc48e`; money, label and full supply: decomp; all: oracle capture)

| element | text | where | font | condition |
|---|---|---|---|---|
| money | `"$%d"` (`4fec7c`) of `DAT_007d0fa8[g_CampaignSideFlag]` | rect (0x1bc,0x1ac)–(0x1f6,0x1b6), align 2 | `5f28d4`, preserve ink, no kern | always |
| label | string 706 "Purchase:" | rect (0x1dc,0x165)–(0x254,0x16f), align 1 (centred) | `5f28d4` | always |
| trade-in | `"%d"` of \|`004ae690(W[sel], org)`\|, `FUN_004d6520` width **10** at (0x1fc,0x1ac), so right-aligned in 10 cells, ending at 0x238 | digit strip **`5f4124`** (FONTS 0x124,0x19) if ≥ 0 (refund or zero), **`5f4ddc`** (0x16d,0x19) if < 0 | org and card selected |
| trade-in `$` | `"$"` in rect (0x22d−6d, 0x1ac)–(0x237−6d, 0x1b6), align 2, where d = `004cc2d0`, the digit count of \|v\| (1 for 0) | `5f28d4` | same |
| full supply | `"$%d"` of `004ae650(W[sel], org)` | rect (0x240,0x1ac)–(0x27a,0x1b6), align 2 | `5f28d4` | same |

- The trade-in cost shows in the **middle panel**, under the purchase picture.
- Strip inks (corpus):
  - `5f4124`: body 84 (183,199,71) yellow-green, shadow 80.
  - `5f4ddc`: body 138 (255,103,0) orange, shadow 18.
  - The tips text says "a green number means you get a refund", and capture 46 shows a green "$0" at
    open (the selected card is the current gun).
- Capture 47 shows $850, $188518 in orange, and $14883. That is (8−46)·4961 = −188518 for US '55
  Hrprs Ferry against the .69 Farmer, and 3·4961 (oracle capture, corpus BULL1.ORG 1002 men 4961).
- **Port:** new. `drawPanelNumber` (hoisted) with a strip x of 0x124 or 0x16d. The money and labels use
  `kMenuFontSpec` (`5f28d4`) through a rect-aligned preserve draw (`4d5cb0` align 1/2, no kern). The
  pieces that exist are `drawTextRightAligned` and `wrapCentered`.

## 5. Filter buttons and page arrows

- **Filters `004cd1b0`** (bytes `4cd1b0..4cd2a5`):
  - x = 0x52, 0x6d, 0x88, 0xa3 (27 apart), y 0x159.
  - The sprite is `n` if `mode == m_n`, else `n+4`, with (n, m) = (1, 1 infantry), (2, 2 cavalry),
    (3, 4 artillery), (4, 3 specialist).
  - The selected filter shows the inset frame. Capture 47 is mode 0, so all four are normal (oracle
    capture).
- **The arrows** are not drawn at all when paging is impossible: the backdrop shows through (decomp).
  There is no disabled art.

## 6. Leader slots `004cd3c0`, ratings box `004cd950`, sabres `004cd2b0`, lists

### 6.1 Slots (decomp; oracle capture)

| slot | org | strip 0x13 at | portrait / box origin | name clip right | sabre call | dismiss at |
|---|---|---|---|---|---|---|
| 1 | `DAT_00515470` (top) | (5,0x171), **mode 0 only** | (0x15,0x171) | 0x75 | `004cd2b0(0x41,0x192,·)` | (0x15,0x1b8) |
| 2 | `DAT_00515474` | (0x68,0x171), mode 0 only | (0x79,0x171) | 0xd9 | `(0xa5,0x192,·)` | (0x79,0x1b8) |
| 3 | `DAT_00515478` (brigade) | (0xcb,0x171), always | (0xdd,0x171) | 0x13d | `(0x109,0x192,·)` | (0xdd,0x1b8) |

Each slot is drawn only if its org is ≥ 0.

**Portrait view (toggle = 1, the default):**
- Frame sprite 0x14 at the origin.
- Then the portrait cell `leader+0x7c + 0x70·g_CampaignSideFlag` of `DAT_00602870`
  (`render_DrawTileCell`), **at the origin, no inset**.
- Then the leader name `leader+4`, font `5f28d4`, preserve and kerned, at (origin.x, 0x1ac), clipped to
  (origin.x, 0x1ac)–(clip right, 0x1b6).
- Then the sabres.
- Capture 47 confirms the portrait origin, the strips, the clipped "P.G.T. Beaurega" and the sabre column
  (oracle capture).
- **Port:** `blitLeaderPortrait(fb, side sheet, LeaderRecord::portraitGfxId, x, y)`. The sheet comes from
  the campaign side.

**Ratings view (toggle = 0):** `004cd950(leader, origin.x, 0x171, orgDelta[org].dismissed)` (§6.2).

Bytes (`4cd3c0..4cd943`):
- the mode-0 strip gates are at `4cd3d0` and `4cd543`; slot 3's strip is unconditional at `4cd6e4`;
- the toggle tests are at `4cd401`, `4cd574` and `4cd6ec`;
- the portrait blit is `render_DrawTileCell` at the origin (`4cd448..4cd492`, pushes 0x15/0x171);
- the dismiss block is `4cd830..4cd943`.

**Dismiss buttons:**
- They are drawn only when `DAT_004fe538 == 0`, so never mid-battle. Capture 47 has none (oracle capture).
- The sprite is **9** when the gate passes (`004ce9d0`/`a30`/`a90`: not mid-battle, the table exists,
  `orgDelta[org].+8 == 0`), else **0xb** (disabled).
- The gate reads the slot's org with no bounds check, and buttons are drawn even for a missing slot
  (org −1 reads row −1). That is unreachable while a brigade exists (inferred).
- A press draws 10 then 9 (§8). A refused press is SFX 4 only, with no paint.

### 6.2 Ratings box `004cd950(L, x, y, dismissed)` (bytes `4cd950..4cde79`)

This box differs from the battle `0049ba10` in five ways. It shares the plate and the rows.

- **The plate** is SCRNPART `DAT_004f2cae`, the left state-2 portrait plate (0x8a,0x5f), 69x58. It is the
  same for both sides.
- **The rows** are y+5, +0x10, +0x1b, +0x26: Infl / Org / Loyl / Hlth (strings 424–427). The label is
  `4d5bc0` align 2 at x+0x20, font `5e0660`.
- **When not dismissed:**
  - The value is the **raw** leader `+0x68/+0x6c/+0x70/+0x78` (u6/u7/u8/health), not the blended I. It is
    drawn with `4d6520` width 2 at x+0x22 in `5e0640`.
  - The delta is `leaderDelta[L]` `+4/+8/+0xc/+0` (Δu6/Δu7/Δu8/heal). **Hlth has one too.** It is drawn
    only if nonzero, at **x+0x31 always**: there is no +0x2f case for d ≤ −10 (`4cda87`, `4cdb91`, `4cdc9b`,
    `4cdd91`). The strip is olive `5f44dc` if d ≥ 0, red `5f4d64` if d < 0, and the '-' takes the blank
    cell.
- **When dismissed:** `"??"` (`4f101c`) with `4d5bc0` align 2 at x+0x32 replaces each value and delta.
- **There are no pips.**
- **The last line** is at (x, y+0x3b), clipped to x+0x64 / y+0x45, font `5f28d4`. Let c = leader
  `+0x88`, the org the leader commands:
  - if c != 99999 and `org[c].+0xd4 == 2` (brigade): the rank name, `g_RankTable[L+0x64]+4`;
  - otherwise the commanded org's name `org[c]+4`;
  - with c == 99999 this reads org row 99999, out of bounds. It is unreachable for the three chain
    leaders, so the port draws nothing there.
- **Port:** new `drawArmoryLeaderBox`. Reuse the `kLeaderBox*` rows and labels, `kPortraitPlateSrc[0][1]`
  and `drawPanelNumber` with the olive and red strips. The data is `InterludeReport::leaderDeltas` and
  `orgDeltas[].dismissed` (`rules/campaign_interlude.h`).
- There is no capture: it is reachable mid-battle by clicking a portrait, but none was taken.

### 6.3 Sabres `004cd2b0(x, y, v)` (decomp; bytes `004ce370`; oracle capture)

- **The rating** is `v = clamp(ftol(((4·u6 + 3·(u7+u8)) · 0.1) · (health · k)) · 10, 0, 1000)`. It uses
  leader `+0x68/+0x6c/+0x70/+0x78`, and the doubles `0.1` (`4ea7b0`) and k = `0.010101010101010102`
  (`4ea7b8`). The x87 order is `fild sum; fmul 0.1; fild health; fmul k; fmulp`, then `__ftol`
  (truncation) (bytes `4ce370..4ce3d2`).
  - Test vectors: health 99 gives 99·k = 1.0 exactly, so Bonham's 700·0.1 = 70.0 gives v 700 (3 full and a
    half). At health 98 the product is 69.29, so v is 690: 3 full and no half.
  - **The health factor is Armory-only.** The port's `leaderRatingMarks` takes the battle box's I values
    and has no health term.
- **The marks:** full = v·10/2000, plus a half when v − 200·full > 99.
- **Placement:** x + 2; the first mark at y + 10, then each next 0xb higher. Full marks come first, then
  the half.
- **The cells:** Confederate `d88` full, `d8c` half; Union `d90`/`d94` (`kSabreFullSrc`/`kSabreHalfSrc`).
- Capture 47 checks it. M.L. Bonham (70/72/68, health 99) gives v 700: 3 full at 0x19c/0x191/0x186 and a
  half at 0x17b, all 1.0 matches, while a full sabre in the half's place scores 0.57
  (`verify_strip47.py`). Beauregard and Farnholme give 830 and 810: 4 full each.
- **Port:** new `armorySabreValue(leader)` that feeds the existing marks rule. Factor the
  `full`/`half` split out of `leaderRatingMarks` so both screens share it.

### 6.4 The list widgets (`FUN_004d8aa0`, table `0x4fe748`; type-3 draw `004489c0`; bytes)

- Three widgets: id 0 at (7,371), id 1 at (106,371), id 2 at (205,371). Each is 9x52 and draws from sheet
  `0x505518`.
- The Armory sets `+0x44 = 1`, so the draw only stamps **thumb sprite 0x12 at (x, y + 9 + 30·(pos−min) /
  (max−min))**. It uses C integer division, and draws nothing when `max == min`. There is no background
  restore and no arrow art: the arrows are part of sprite 0x13.
- The `max` values (count − 1) and `pos` belong to pinsScreen.
- **Port:** new, or the existing `ui/scrollbar` with a custom thumb.

## 7. The selected brigade's stat block

Both views draw relative to the plate origin **P = (0x124, 0x16f)**. Their values come from the **org
record** (stride 0xe8), not the unit roster.

| org field | port `OrgRecord` | shown as |
|---|---|---|
| `+0x6c` | `f6` | Org |
| `+0x70` | `f7` | Hlth |
| morale | `combat_DrlRecomputeOrgMorale(org)` | Mor |
| `+0x78` | `f9` | Qual |
| `+0x7c` | `f10` | Exp |
| `+0x80` | `f11` | supply |
| `+0x88` | `men` (field 13) | the denominator (orig men) |
| `+0x8c` | `f14` | men shown |
| `UNITTYPE[+0x58].+0x30` | | MP |
| `UNITTYPE[+0x58].+0x38` | | Gfx id |
| `+4` | | name |
| `+0x2c` | | field 2, the command-structure string, e.g. "1st/1st Division" |

### 7.1 Compact strip `004cc540` (+`004cca60`, `004ccb70`)

Offsets are from P. The battle strip (`0049d120`) differs where marked **≠**.

| # | element | at | source | notes |
|---|---|---|---|---|
| 1 | icon column boot / blank / rifleman | (+3,+4) (+3,+0x16) (+3,+0x27) | SCRNPART `ce4/ce8/cec` (Conf.), `cf0/cf4/cf8` (Union) | = |
| 2 | MP, w3 | **(+0,+8)** ≠ (battle +7) | UNITTYPE `+0x30`, only if < 20000 | capture "13", 1.0 match at y 0x177 |
| 3 | supply pips | **from (+0x19,+0x1b) right to left** ≠ | `+0x80` | §3.3 |
| 4 | FP, w3 | (+0xa,+0x2f) | `FUN_004ae940(org)` (logic pins) | = |
| 5 | figurines: org, health, morale | (+0x20,+4) (+0x3c,+4) (+0x58,+4) | `+0x6c`, `+0x70`, the morale | the battle tiers, **no night offset** (`004ce8d0/890/800`) |
| 6 | type card | (+0x73,+4) | **UNITTYPE `+0x38` (col 5 Gfx id) clamped 0..3** ≠ (battle col 14, 0..13) | see below |
| 7 | men, w4 | (+0x73,+0x30) | **`+0x8c` raw** ≠ (battle: effective strength) | capture "4961" |
| 8 | name | (+0x20,+0x3d) = (0x144,0x1ac) | `org+4`, font `5f28d4`, kerned, no clip | |
| 9 | meter frames | (+0x35/+0x51/+0x6d, +4) | `cfc` (Conf.) / `d00` | = |
| 10 | meter fills, bottom-up from +0x37 | | `+0x6c`, `+0x70`, morale | **all three use the `0047a0c0` tiers** ≠ (battle morale uses `0047a030`) |
| 11 | strength bar | x +0x88, **base +0x2f** ≠ (battle +0x2e) | men `+0x8c`·84/`+0x88` with `d84`, then `004ce910`·84/`+0x88` with `d80` | 84 when `+0x88 == 0` |

**The type card (row 6).**
- Its frame is `cards[side][clamp(Gfx id, 0, 3)]`. Infantry gives 0, cavalry 1, artillery 2, and every
  type with Gfx id ≥ 3 shows card 3, the Specialist art (corpus UNITTYPE.TXT).
- That covers horse artillery (3), mortars (4), specialists (5), engineers (6), the HQs (7), the ships, and
  heavy artillery (11) and scouts (12).
- It is a harmless cosmetic quirk. Port it faithfully.

**The strength-bar layer (row 11).**
- `004ce910` gives `round(men · (o + (100−o)·0.25)·0.01 · (h + (100−h)·0.25)·0.01)`, floored at 1 when
  men > 0, with o = `+0x6c` and h = `+0x70` (decomp; logic pins).

**Checked in capture 47** (`verify_strip47.py`, Bull Run, Bonham's Bde: 4961/4961 men, o 80, h 79):
- the bar spans rows 0x175–0x19e;
- the `d80` layer covers 0x181–0x19e (30 rows = eff 3553 → 60/2), and `d84` covers the 12 above.

**Port.** New `drawArmoryCompactStrip`. Reuse:
- `orgFigurineFrame`, `healthFigurineFrame`, `moraleFigurineFrame` with `night = false`;
- `meterFillTier`;
- the hoisted `stampVerticalBar`, `strengthBarValue` and `drawPanelNumber`;
- `kIconCells`, `kFigurineX`, `kMeterX`, `kPlateSrc[0][0]`.

### 7.2 Expanded block `004ceb10` (bytes, `raw-4ceb10.txt`; no capture)

- **Plate:** SCRNPART `DAT_004f2cb6`, the left expanded plate (0x122,0x99), at P for both sides.
- **The weapon:** the WEAP_SML cell `org.weapon+0x74` at (+3,+4), then:

| `W+8` (UnitType) | name `W+0x34` (Nickname), `4d5760` | (+0x8d,+5), align 2 | (+0x8d,+0xe), align 2 |
|---|---|---|---|
| in 1006..1012 | (+0x26,+5) | `"R %d"` `+0x8c` | `"AP %d"` `+0x5c` |
| otherwise | (+0x26,+0xe) | `"%d"` `+0x5c` | `"%d"` `+0x60` |

- **Labels** use `4d5bc0` **align 0**, font `5e0660`. **Values** use `4d6520` in `5e0640`. **Deltas** use
  the olive or red strip, drawn only if nonzero:

| label | label at | value | value at, w | delta |
|---|---|---|---|---|
| Org 425 | (+6,+0x1b) | `+0x6c` | (+0x1e,+0x1b) w2 | |
| Hlth 427 | (+6,+0x25) | `+0x70` | (+0x1e,+0x25) w2 | |
| Mor 428 | (+6,+0x2f) | `004ce4b0` (org morale) | (+0x1e,+0x2f) w2 | |
| Qual 429 | (+0x2e,+0x1b) | `+0x78` | (+0x49,+0x1b) w2 | `orgDelta.f9` (`+4`) at (+0x51,+0x1b) w2 |
| Exp 430 | (+0x61,+0x1b) | `+0x7c` | (+0x77,+0x1b) w2 | `orgDelta.f10` (`+0`) at (+0x7f,+0x1b) w2 |
| #Men 431 | (+0x2e,+0x25) | `+0x88`, then `+0x8c` | (+0x4f,+0x25) w4, (+0x73,+0x25) w4 | |
| MP 432 | (+0x2e,+0x2f) | UNITTYPE `+0x30`, if < 20000 | (+0x3f,+0x2f) w2 | |
| SP 433 | (+0x51,+0x2f) | `+0x80` | (+0x5f,+0x2f) w2 | |
| FP 434 | **(+0x71,+0x2e)** | `004ae940(org)` | **(+0x7f,+0x2e)** w2 | |

- **The underlines:**
  - The cap is `cap = clamp(RoundToInt(L.u7 · ((orig−men)·0.5 + men)/men · 1.4), 1, 99)`. Here L is the
    org's **raw** leader record `+0x6c`, orig is `+0x88` and men `+0x8c`; the constants are 0.5 at
    `4ea7d8` and 1.4 at `4ea7e0`.
  - If Org == cap, a dashes string as long as the value text goes at (+0x1d,+0x1f). If Hlth == cap, the
    same at (+0x1d,+0x29). Both use `4d5bc0` align 0 and `5e0660`.
  - This is the battle rule with the raw leader in place of `0044aed0`.
- **The last line:** the org's `+0x2c` (field 2) at (+0x20,+0x3d) = (0x144,0x1ac), font `5f28d4`,
  kerned.
- **How it differs from the battle view:**
  - FP sits at y +0x2e, not +0x2f.
  - Qual and Exp have deltas.
  - The branch test is the unit type, not Range.
  - The values come from the org.
  - The cap leader is raw.
- **Port:** new `drawArmoryExpandedBlock`. Reuse the `ExpandedStat` table with the FP y changed, plus
  `kWeapSml*`, `kWeapName*`, `kUnderline*`.

## 8. The press animation `004cf760(pressed, normal, sheet, x, y)` (decomp)

1. SFX 3 (Butpress, `kSoundFxButpressRow`).
2. Draw `pressed` at (x,y), map the point through `MapWindowPoints`, present that rect, and wait **60 ms**
   (`util_DelayMs(0x3c)`).
3. Draw `normal`, present, and wait 60 ms.
4. Then the caller's `InvalidateRect` repaints everything.

| caller | pressed, normal | at | when |
|---|---|---|---|
| done (control 0) | MOUSE01 `5812e0`, `5812e6` | (600,0x1b9) | after the confirm (campaign) or directly (mid-battle) |
| prev page `004ce010` | **0xf**, 0xc | (5,0x159) | first > 0 |
| next page `004ce050` | **0xe**, 0xd | (600,0x159) | first+12 < count |
| dismiss 1/2/3 | 10, 9 | (0x15/0x79/0xdd, 0x1b8) | gate passes |
| purchase `004cf560` | 0x19, 0x18 | (0x1fc,0x170) | after both refusals are passed |

- **The arrow quirk (bytes `4ce034`/`4ce036`, `4ce076`/`4ce078`; corpus).** 0xe is the inset ← and 0xf the
  inset →.
  - So pressing prev flashes a **right** arrow for 60 ms, and pressing next flashes a **left** one.
  - It is harmless. Port it faithfully.
- **Refused actions draw nothing extra:**
  - purchase mid-battle shows notice 681, and without money notice 220 (pinsScreen);
  - dismiss mid-battle plays SFX 4;
  - a disabled control is either not drawn (the arrows) or drawn from its own disabled art (dismiss 0xb).
- **Port:** new: a timed pressed frame (60 ms, then 60 ms of the normal frame) before the action. The port
  has no press flash yet; `scenario_select_screen.cpp` only draws a held state.

## 9. Fonts and colours (`render_LoadFonts` `0049fa20`; corpus FONTS.LBM)

| desc | build | Armory use | port |
|---|---|---|---|
| `5f28d4` | BuildFont(0,0, 300,8, 10,8,10) | money, "Purchase:", the `$`s, leader and org names | `kMenuFontSpec` |
| `5e0660` | BuildFont(0,0x23, 300,0x2c, 10,9,9) | card text, the stat box, ratings-box and expanded labels | `kSmallFontSpec` (its 'c' is the closed-'c' defect of fonts.md #24) |
| `5e0640` | Fixed(0,0x19, 6,8) black | the strip's and the boxes' values | `kDigitStripX` |
| `5f44dc` / `5f4d64` | Fixed(0x92 / 0xdb, 0x19) olive / red | deltas | `kOliveDigitStripX` / `kRedDigitStripX` |
| `5f4124` | Fixed(0x124,0x19) body 84, shadow 80 (yellow-green) | trade-in ≥ 0 | **new** strip x 0x124 |
| `5f4ddc` | Fixed(0x16d,0x19) body 138, shadow 18 (orange) | trade-in < 0 | **new** strip x 0x16d |

- **Checked by pixel in capture 47** (`verify_strip47.py`; carve rules from fonts.md):
  - "Purchase:", centred in its rect, matches row 0 (`5f28d4`) 1.0 at the pinned spot, and row 0x23 at
    0.0.
  - Card 0's "Avail: 13" matches row 0x23 (`5e0660`) 1.0 at (+8,+0x2a), and row 0 at 0.19.
  - The filter sprites 5–8 match at 0.95 at the four pinned spots; the selected sprites 1–4 score 0.09
    there.
  - **So fonts.md #24 names the wrong font for its oracle check.** It cites capture 47's "Purchase:" as
    the closed 'c' of `kSmallFontSpec`, but "Purchase:" is `kMenuFontSpec`, whose 'c' is open. Page 0's
    cards have no lowercase 'c'. The defect itself rests on the sheet bytes and stands. See the issue
    draft.
- **All text is preserve-ink** (colour −1). `4d5760` kerns f/j/y; `4d5bc0` and `4d5c80` go through
  `4d5cb0` and do not kern.
- **The shared helpers have to be hoisted.**
  - The digit, plate, figurine, pip, sabre, leader-box and expanded-view constants, and the helpers
    `drawPanelNumber`, `drawTextRightAligned`, `stampVerticalBar` and `strengthBarValue`, all live in
    `battle_hud.cpp`'s anonymous namespace.
  - The Armory needs them in a shared header (new, e.g. `ui/unit_panel_art.h`) so it can reuse rather
    than copy them.

## 10. Render tests against the captures

**The captures.**
- Capture 47 is an exact 2x of native, parity (0,0): native = screen − **(3,2)**. Its visible native area
  is 631x453, so it covers screen x 3..633 and y 2..454.
- Capture 46 is the same, with native = screen − **(3,1)**. That was found by matching sprite 0x15 at 0.94
  (`cap_align.py`).
- Both are cut below screen y ≈ 455. **Done (y 0x1b9 = 441, 18 tall) is cut, and so would the dismiss row
  be.** Both are colour-shifted (L1 ≈ 20 per pixel). Compare by colour→index pairing, as in
  `re/scripts/oracle48_terrain_slot_fixture.py`, not by RGB value.

**The scenario.** It is a Bull Run standalone battle, Confederate, 1861. The capture 47 state:
- org rows 1000/1001/1002 (Beauregard, Farnholme, Bonham's Bde) are identical in BULL1–5 and BLACKH, so use
  BULL1 (corpus);
- Bonham's Bde is selected, with Mode 0 and page 0;
- the selected card is 10 (US '55-Hrprs Ferry);
- the money is $850;
- toggles: 0xb = 0, 0x1e–0x20 = 1.

**Fixtures** (PGM index crops, made by a script beside the oracle48 one; dump-derived, so fine to commit):

| fixture | screen rect | checks |
|---|---|---|
| `oracle47-card0.pgm` | (0x18,0x12) 183x57 | frame, red outline, WEAP_BIG cell 0, clipped name, Avail 13, $8/$1, pips (Full Supply 8), WP 26 / HH 85 |
| `oracle47-card10.pgm` | (0xe4,0x111) 183x57 | the white outline wins over red, US '55 cell 10 |
| `oracle47-leader-slots.pgm` | (5,0x171) 0x11fx0x45 | strips 0x13, frames, portraits at the origin, clipped names, sabres (4 / 4 / 3+half), list thumbs |
| `oracle47-stat-strip.pgm` | (0x124,0x16f) 145x60 + the name row | compact strip: MP +8, pips right to left, bar base +0x2f, card 0, men 4961 |
| `oracle47-prices.pgm` | (0x1ba,0x165) 0xc0 x 0x52, clipped at the capture's right edge (screen x 633) | pictures, "Purchase:", $850, orange 188518 with its `$`, $14883. The right panel's align edge 0x27a lies outside the capture, so check that text by its left part. |
| `oracle47-selected-weapon.pgm` | (0xcb,0x158) 0xe3x22 | WEAP_BIG cell and the raised HH line |
| `oracle46-trade-in.pgm` | (0x1fc,0x1ac) 60x9 | green "0" at open |

**Bytes-only states** (no capture covers them; their tests check the pinned values):
- dismiss buttons;
- the ratings box;
- the expanded block;
- the selected filters;
- the prev arrow;
- R/AP cards;
- WEAP_BIG columns 1–2;
- press frames.

## 11. Size of this part

- **Painters: 25 functions**, about **10.4 KB**: `004cc100`–`004cde7a`, `004ce090`, `004ce110`, `004ce140`,
  `004ceb10`, `004cf760`.
- **About 30 one-line accessors** (`004ce170`–`004ce570`, `004ce7a0`–`004ce910`, `004ceaf0`).
- **Plus one external widget draw,** `004489c0`.
- **About 90% of it is layout.** The logic is:
  - the sabre value (§6.3);
  - the org effective strength `004ce910`;
  - the underline cap (§7.2);
  - the card outline state;
  - the digit count `004cc2d0`;
  - the trade-in sign colour.
- **About 60% has a ported sibling.** The compact strip, the ratings box and the expanded block are close
  siblings of ported battle-HUD views, so the work is mainly hoisting and differences.
- **New:** the card grid, the price panels, the slots, the WEAP_BIG and WEAPPART cuts, and the press
  flash.

## Oracle asks

None are needed: the bytes settle every painter.

One cheap, optional session would turn the bytes-only states into fixtures. It can all be done
mid-battle in a standalone battle, from the tent or Ctrl-W:
- click a portrait (the ratings box);
- click the stat plate (the expanded block);
- click each filter (the selected sprite, and the R/AP cards under artillery);
- page right (the prev arrow, and Graphic IDs in WEAP_BIG columns 1–2).

What I tried first: decomp and bytes for every painter, the 2x alignment of 46 and 47, and the
template and pixel checks in `verify_strip47.py`.

## Open ruling for Andy

**The card's "AP" reads HandtoHand (`+0x60`), and the expanded block's reads Power (`+0x5c`)** (bytes
`4cd05e` and `4cec54`).
- A player comparing guns sees two different AP values for the same artillery piece. For a 12# Napoleon
  SB the card says AP 30 and the brigade panel says AP 15; for a 6# Howitzer, 25 and 8 (corpus
  WEAPON.TXT).
- So it can mislead a purchase. The choice is between porting it faithfully and showing Power on the
  card (a DEVIATION row).

The other quirks are cosmetic and harmless, so they are ported faithfully: the type card's clamp to 3,
the swapped pressed arrows, the WEAP_BIG pitch drift and sprite 0x19's green pixels.

## Issue drafts (outside the Armory PR)

**fonts.md #24: the oracle corroboration names the wrong font.**
- `re/notes/fonts.md` says capture 47's "Purchase:" shows `kSmallFontSpec`'s closed 'c'. But that label is
  drawn in `5f28d4` (`kMenuFontSpec`), which matches the capture 1.0 by pixel, and that font's 'c' is open.
- Correct the note: the closed-'c' defect rests on the FONTS.LBM bytes alone. No capture yet shows a
  `5e0660` lowercase 'c'.
