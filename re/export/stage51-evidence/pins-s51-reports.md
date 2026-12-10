# Stage 51 lane B pins: the report's Deserted / Surrendered rows (#227), the in-battle Hospital Report (#193)

One pass over the bytes per function. Disassembly: `re/export/stage15-evidence/disasm.py`.

## 1. #227: who writes Men Deserted `0x7d0f90` and Men Surrendered `0x7d0f98`

`004306e0` reads Men Deserted (226) from `[0x7d0f90]` and Men Surrendered (227) from `[0x7d0f98]` (state.md
report table, Stage 48). The absolute-operand writers are `497be8`, `497c03` (in `00497760`) and `498d4b`,
`498dbd` (in `00498be0`).

### 1.1 `00498be0`, the trapped branch (`498cc1..498e1f`)

- Reached when `0048ab80` finds no hex (`ebp == -1`, `498cb8`), or the found hex is the unit's own `+0x8c`, or
  it is g_ComboDefenderHex `[0x519e70]` in mode 0 (`498c99..498cad`).
- `498cf3..498d14`: `004748a0([0x519e70], [0x519e74])`, the six-neighbour test of the defender hex against the
  attack-from hex (combat.md). Two arms:
  - **adjacent** (`eax != 0`): notice `00483e50(0x66, 3, 0, [0x5e10ac], [0x5e0b28])` (string 31, "had no
    choice but to surrender"); `498d45` reads the unit's men `+0xbc`; **`498d4b` adds them to
    `[0x7d0f98 + 4·side]`, Men Surrendered**; capture mode pushed 2 (`498d3d`, half men).
  - **not adjacent**: notice `[0x5e0b30]` (string 33, "They have all deserted"; sub-id 2 or 3 by
    `498d5a..498d97`'s side test, presentation); `498db7` reads `+0xbc`; **`498dbd` adds them to
    `[0x7d0f90 + 4·side]`, Men Deserted**; capture mode pushed 3 (`498daf`, eighth men).
- `side` (`edx`) is `[esp+0x24]` at both adds = the local stored at `498c76` = the unit's `+0xb4`. The men are
  the unit's own record (`[0x7d0fc0] + edi`, `edi` = unit × 0xf8).
- Both arms then `00494750(unit, supply, 1, mode, ebx)` (`498dc8`), the clips, `004974c0` (`498e0b`), `+0xac`
  = 5 (`498e1f`).
- The tally choice is therefore the same `004748a0` test as the capture mode, which the port already ports as
  `trappedCaptureMode(targetHex, attackFromHex)` (`directionToward`).

### 1.2 `00497760`, the no-path removal (`497b45..497c91`)

- Entry: `497b32` (`0045d650` found no path) then `497b38 cmp [0x4f2794],0; jne 497c92`. g_AttackInProgress
  `[0x4f2794]` is 0 here. A scan of `00497760` (`497760..497fa0`) finds no other jump into `497b45..497bcd`.
- `497bcd cmp [0x4f2794],0; je 497bf1`: always taken. So `497bd6..497bef` (**`497be8`, Men Surrendered**) is
  dead code, as the `497c29` clip block is (the port already calls that one dead).
- Live: `497bfc` reads `[roster + ebx·0xf8 + 0xbc]` and **`497c03` adds it to `[0x7d0f90 + 4·ebx]`, Men
  Deserted**. `ebx` is the side, so the men are roster record `side`'s, not the unit's (DEVIATION #226, already
  recorded).

### 1.3 The port before this stage

`LossTotals::deserted` is never written. The trapped branch (`retreat.cpp`) and the no-path removal
(`rout_flight.cpp`) both add to `LossTotals::eliminated`, which the report shows as Men Surrendered. So Men
Deserted always reads 0, and every trapped or no-path loss shows as surrendered.

Player example: a Union brigade shelled by a battery two hexes off, with no retreat hex, is lost with the
notice "That unit's men could not take any more. They have all deserted." The original's report counts its
men under Men Deserted; the port counted them under Men Surrendered.

The fix (two writes, in the rules lane's files; held for the coordinator): trapped adjacent → `eliminated`
(Surrendered), trapped not adjacent → `deserted`; no-path removal → `deserted`.

### 1.4 Out of scope, seen on the way

- The trapped notice (`battle_screen.cpp`) picks 31/33 by `hexDistance(attackerHexIdAtStart,
  defenderHexIdAtStart) == 1`, while the capture mode (and now the tally) use `004748a0([0x519e70],
  [0x519e74])`. In the original one test picks all three (`498d0a`). They differ for a defender resolved again
  in exchange 2 after it moved (g_ComboDefenderHex is the search origin, not the unit's start hex), so the port
  could show "deserted" over a "surrendered" tally.
- The Leaders Wounded label is id 405 (slot 406, `41bf04`), not 649 (Stage 48 table).

## 2. #193: the in-battle Hospital Report

### 2.1 The menu gate (`004d03b0` case `0x9cd9`, `4d234b..4d23b1`)

- `4d234b cmp [0x5811ac],0; je 4d23f0`: g_IsCampaignGame, else nothing.
- `4d2358 push 1; call 00486980`; zero → `4d23f0`, nothing (the Stage 48 gate, `campaignSideMenuRefused`).
- `004859c0(4, "PM goto ct")` (a debug log), `[0x4f1ef8] = [0x4feca8]`, `004d2d10(0, -1)`, `[0x4fe538] = 1`,
  `state_ChangePhase(0x3d8)` (`4d2399`).
- Accelerator table 107: `0x9cd9` on Ctrl+H (`re/export-resources/accel_107.txt`).
- The menu-state pass `0041f880` greys the item outside a campaign: `EnableMenuItem(hMenu, 0x9cd9,
  g_IsCampaignGame == 0)`.
- Compare `0x9cd8` (`4d22e4`): the same body, gated on `[0x4ec248]` g_EditorMode == 0 instead.

### 2.2 What 0x3d8 shows (`00401000`, `004013b0`)

- WM_CREATE → `state_LoadHospitalScreen` → `004013b0`: `"%s%d.txt"` of the stem of g_CampaignBtlName and
  g_CampaignSideFlag, in the campaign directory. g_CampaignBtlName is the campaign's `.BTL` file name (the two `.BTL` readers
  `004a6810`/`004a6590` open it; they only default it to `deantest.btl` when empty), the same name `004ab480`
  writes under (`4ab55b..4ab588`: `00474f20(0x517ab4)`, `"%s%d.txt"` `0x4eb26c`, mode `"wt"`), so in battle N+1 the panel shows the
  file the interlude after battle N wrote. In battle 1 it shows whatever file is on disk: none, or a stale one
  from an earlier campaign on the same `.BTL`.
- `state_ChangePhase(0x3d8)` plays music id 12 (Grace) as in the interlude (`0043cce0`).
- cmd 3: `audio_StartSample(3,1)` first, then with `[0x4fe538] != 0`: `[0x4fe538] = 0`, `audio_StopSpeech`,
  `004ddd40`, which re-enters the battle phase 0x3a0/0x3a1 (`4ddd67..4ddd7c`). No growth, no Armory.
- Arrows (cmds 1/2) as in the interlude.

### 2.3 Save

The port keeps the text in `CampaignRun::report` (Stage 40), so the campaign save carries both sides' texts (the
original writes both files; hotseat reads the current player's). The original's file is not part of its save
set: it persists on disk across loads and campaigns. Port bound: battle 1 shows an empty panel, and a load shows
the text that was current when the save was taken.
