# Stage 52 lane input pins (#271, #270, #279)

Sources: Ghidra decompilations under `re/export/decomp/` (root checkout) and raw disassembly with
`re/export/stage15-evidence/disasm.py` against `gamefiles/WIN95/Cwg2.exe`.

## §1 #271: which window procedures take which mouse buttons

Every decompiled function that calls `DefWindowProcA` or the widget class `00447d60` was searched for the
button messages (0x201..0x209 as `==`/`<` compares, `case` labels, and `switch (param_2 - 0x201)` forms):

| function | button messages handled |
|---|---|
| `0045eae0` main window | 0x200, 0x201, 0x203, **0x204**, **0x206** (switch cases) |
| `004d3b60` (phase 0x3e4 via `0042c660`, a paged click-through screen; not mapped to a port screen) | 0x201 and **0x204** together (`== 0x201 || == 0x204`, line 79) |
| `00419110` strategic overview | `switch (param_2 - 0x201)`: case 0 (0x201) recenters; cases 1, 3, 4 (0x202, 0x204, 0x205) return without action; the rest go to `004a8690` |
| `004a8690` frame proc | 0xa1 (WM_NCLBUTTONDOWN: the title drag); no 0xa4; everything else DefWindowProc |
| `004317e0` live minimap | 0x201 only (recenter, line 93) |
| `00447d60` widget class | 0x200, 0x201, 0x202 |
| `004b1910` message box | 0x201, 0x202 |
| every other window procedure (about 35, incl. `004015f0`, `00404510`, `00431240`, `004cac30`, `004caeb0`, `0042d020`, `0048fb20`) | 0x201 at most |

- **M1.** No function (the 2422 decompiled, which include every promoted window and dialog procedure) compares with or switches on 0x207, 0x208 or 0x209 (WM_MBUTTON*). The other hits for
  those values in the decomp are an assert line number (`00434230`), a string registration table
  (`0041a570`), PeekMessage(0x200, 0x209) bounds in the drains `00486e70` and `004a8f30` (the minimap
  box-button loop, which discards everything until 0x202), and return codes 0x207..0x209 in
  input_PickUnitAtPixel `00417870` (corrected by the Stage 52 audit). A raw scan of the text section for `cmp`/`sub`/`add` immediates 0x207..0x209 finds only stack
  adjustments. So a middle press or release goes to DefWindowProc everywhere and does nothing. Port:
  `mouseButtonEvent` (input_util) drops middle, X1 and X2 for the app loop and the movie skip poll.
- **M2.** 0x205 (WM_RBUTTONUP) is handled nowhere except `00419110`, which swallows it. No original
  consumer acts on a right release, so every left-button release consumer in the port ignores it.
- **M3.** The live minimap's recenter is 0x201 only (`004317e0`, line 93). Its default (line 129) goes to
  `004a8690`, whose `case 0xa1` (WM_NCLBUTTONDOWN) handles hit codes 3, 8 and 9 itself and passes the rest,
  the caption included, to DefWindowProc, which drags. `004a8690` has no 0xa4 (WM_NCRBUTTONDOWN) case, so a
  right press on the caption gets DefWindowProc's default and no drag. A right press on the minimap window
  does nothing there. That covers the press only: `004a8690`'s 0x84 hit test (lines 93..127) returns 2
  (HTCAPTION) on its drawn caption and 3 (HTSYSMENU), 8 or 9 on its boxes, so a right release there reaches
  DefWindowProc as WM_NCRBUTTONUP and may open the system menu (unchecked; the port has no window menus).
  Unpinned: the port focuses the minimap on any press inside its window (Windows activates a window on any
  click; not checked against the binary).

### Release consumers, before and after

| consumer | right release before | after |
|---|---|---|
| `WidgetGroup` MouseUp (Button, Checkbox, ScrollBar, ListBox) | delivered to the captured widget: ended a left hold (released a pressed button, ended a scrollbar drag) | ignored; the capture stays for the left release |
| `UiWidgetList` (hospital report, campaign end arrows) | arrived without the flag, so the existing `rightButton` guard missed it: let go of a held arrow (the issue's example) | ignored by the existing guard |
| `ArmoryScreen` stepper hold | same: the existing `!rightButton` gate missed it and ended a hold | ignored by the existing gate |
| `BattleHud` minimap drag | ended any drag, including one a right press on the title bar started | ignored; a right press no longer starts a drag or recenters (M3), so no drag is left without a release |
| `MenuBar`, modal `ComboBox`, every screen-level handler | no MouseUp handling | unchanged |

Nothing in the port relied on a right release being read as a left one except the minimap's right-press
drag, handled by M3.

## §2 #270: the campaign end screen

`004015f0`: `0x201` runs `004015a0`, then leaves (`g_GameType = -1`, `state_ChangePhase(0x3d6)`); `0x508`
handles the arrows and done; anything else above 0x201 goes to `LAB_0040167b`, DefWindowProc. A right
press does nothing. Port: `CampaignEndScreen::handleEvent` returns on a right press.

## §3 #279: the Retreat clip's hex, by role

- **R1 (defender).** `00498be0` found branch, before the move (`0044d710`): `498f58 push 2; 498f5a mov eax,
  [0x519e70]; 498f5f push eax; 498f60 push esi; 498f61 call 00403650`. The clip is on g_ComboDefenderHex.
- **R2.** All six callers of `00498be0` (`48b585`, `48c194`, `48cf1c`, `48db35`, `48e51f`, `48f3f0`) push
  `1, <mode>, [unit ptr]`, the pointer walking `g_ComboDefenderUnits`: the last assignment before each call
  is `= &g_ComboDefenderUnits` (`0048aba0` lines 288/641, `0048c510` 289/648, `0048dee0` 160,
  `0048e740` 355). So
  `param_3 = 1` and the attacker never reaches `00498be0`.
- **R3 (attacker).** `00498990`: `498abf call 00475510` (col, row to hex id), `498ac7 mov edi, eax`;
  `498b19 call 00497550(attacker, edi)` places it; `498b21 cmp [slot], 1; jne 498bb4`; `498b2e push 2;
  498b36 push edi; 498b37 push eax; 498b38 call 00403650`. The clip is on the hex the attacker was placed
  on, after the move. The port's `relocateBrokenAttacker` sets `retreatHexId = where.hexId`, the hex it
  passes to `placeUnitInRosterOrder` (= 00497550), so `attackerRetreatHexId` is already right.
- Port: the defender's `retreatHexTerrain` reads `defenderHexIdAtStart`; `defenderRetreatHexId` stays for
  the combat log's `toHex`. av.md's coda row is split by role.

### Found while pinning (not ported here)

- **R4.** `00498be0`'s found branch gate is `[0x4ee828] == 1` (`498eb3`), and `[0x4ee828]` is `param_3`,
  which is always 1 (R2). The defender's slot does not enter into it. So a defender whose slot is 2 (rout)
  and whose search found a hex gets the Retreat clip (action 2, on e70) from `00498be0`, and then the Rout
  clip (action 3) from `00497760` when its flight exits (`0048e740`: `00498be0(unit)` then
  `if (slot == 2) 00497760(...)`; same shape in the other wrappers). The port's presentation gives a kRout
  defender only the Rout clip. See the lane report's "To file".
