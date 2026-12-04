# Pins for #55: the unread `0046c670` callers

Labels: **B** = byte-verified (raw disassembly via `re/export/stage15-evidence/disasm.py`, or PE
resources parsed from `gamefiles/WIN95/Cwg2.exe`), **D** = decompiler-only, **I** = inferred.

## 0. Shared facts

- **B** `0046c670` (orgdlg.c by its assert strings) tests `g_EditorMode` `[0x4ec248]` twice
  (`46c6e4`, `46c775`): outside the editor it also calls `004ae1d0(unit)` and `004a7890(unit)`.
  Its tail (`46c7b5 00408b70`, `46c7d0 00412b90`, `46c7df 00449cb0`, `46c7f3..46c7fb
  004c08b0(roster[param].side, 1)` read after the shift, `46c807` editor test, `46c810` set
  `[0x4ed160]`) is already pinned in `re/notes/combat.md` (#83) and ported for the sweep.
- **B** `[0x4ec244]` (`g_ScenarioLoaded`, tentative name) has seven writers and every one stores
  the constant 1 (`449bb2`, `44dab4`, `4d1f36`, `4d6fb6`, `4dd495`, `4dd7bc`, `4dda8f`). It is not
  an editor/play discriminator. `g_EditorMode` `[0x4ec248]` is written only at `4d18dc`/`4d197c`
  (the 0x9cb9 editor toggle).
- The enclosing functions below were checked against the `re/export/decomp/` listing, not
  `callgraph.txt` (which mis-attributes `46c513`: it is not in `0046b2d0`).

## 1. `0046bca2` in `0046b2d0` (`ui_OrgDlgProc`, dialog 0x8d "Unit Organization")

- **D** (call and its two neighbours **B**: `46bc97 call 00408b70; 46bc9f jmp; 46bca2 call
  0046c670`). WM_COMMAND id 0x45e. The selected org (`0046c920`) is read; `unit = org+0xd0`.
  - No unit (99999): enters placement (`DAT_004ffa08 = 1`, `004dc6d0`), no deletion.
  - Has a unit, and (`[0x4ec18c]` == 2 and org `+0xd4` == 1) or (`[0x4ec18c]` == 3 and org `+0xd4`
    == 2): detach only. Unit `+0xc0` = 99999, org `+0xd0` = 99999, commander leader `+0x9c` = 0,
    `00408b70`. This is the `0046bc16` attachment writer named in #54.
  - Has a unit, otherwise: **`0046c670(unit)`**, then org `+0xd0` = 99999.
- **I** What it is: the org editor's "take this org's unit off the map" button (control label not read).

## 2. `0046c5ba` in `0046c560`, called from `46c513`

- **B** `46c513` is in the dialog procedure at `0046c130` (no Ghidra function; decompile shows it
  as `LAB_0046c130`, the proc for dialog 0x8f). Message switch at `46c2ea..46c305`; on WM_COMMAND
  (`46c2ff`) with id 0x45d (`46c475`), a 4-way jump table on the echelon (`46c48e`) resolves the
  selected org through `0046dad0` / `0046db20` / `0046db70` / `0046dbc0`, then `46c513 call
  0046c560(org)`. Id 2 (cancel) closes.
- **D** Dialog 0x8f is opened only from `ui_OrgDlgProc` id 0x45d (three sites), after the "That
  Division has Brigades assigned" / "That Brigade has Regiments assigned" refusals.
- **D** `0046c560`: asserts `org < g_NumOrgs`; if `org+0xd0` is a valid unit index, `0046c670(unit)`
  (`46c5ba`); then compacts `g_OrgTable` (0x3a dwords per record), `g_NumOrgs--`, `00408b70`.
- **I** What it is: the org editor's "delete org" confirmation. It deletes the org row itself, which no
  battle code does.

## 3. `004dc089` in `004db850`, called from `4d9bf4` (`ui_EditUnitDlgProc` `004d9a40`, dialog 0x9e "Add/Edit Brigade")

- **B** `4dc06e cmp [org+0xd8],eax; je 4dc091`, `4dc07e jl`, `4dc080 cmp eax,[g_NumUnits]; jge`,
  `4dc089 call 0046c670`.
- **D** `004db850` is the dialog's apply handler. In edit mode (`DAT_004ffa00 == 0`), after the
  duplicate-name check (`004dc1c0`), if the org's `+0xd8` differs from the value typed in the
  0..99 edit field and the org has a unit on the map, that unit is deleted; then the edited org
  record is written back. (Org `+0xd8` is unnamed; the field is validated to 0..99.)
- **D** The dialog is opened from: `00417010` (map click) and `ui_OrgDlgProc` ids 0x45b (add) and
  0x497 (edit). The map-click path is editor-only: **B** for the `[0x4ffa08] != 0` arm (`41713a cmp
  [0x4ffa08],0; je 417169`, `417143 cmp [0x4ec248],0; jne 417176`, else clear the flag and
  return); **D** for the `[0x4ffa08] == 0` arm at `417169` (`if (g_EditorMode == 0) goto
  LAB_00417320`).
- What it is: scenario-editor unit/org record editing.

## 4. Reachability of 1-3 during a battle

- **B** The Unit Organization dialog is created at `4d1818..4d184b` (menu command 0x9cb6 in
  `state_ProcessMenuCommand` `004d03b0`): gates are `[0x4ec244] != 0` and `[0x5e1750] == 0` (not
  already open). There is **no `g_EditorMode` test** there. `ui_OrgDlgProc` and `ui_OrgDlg`
  (`0046dc10`) contain no `g_EditorMode` test either (**D**, grep of both decompiles).
- **B** (PE resources) Menu item 0x9cb6 exists only in the editor menu (`re/notes/menu.md`: menu
  103's `Editor` popup, "Unit Organization Dialog", Alt-U). But the single accelerator table 0x6b
  (57 entries, loaded once by `LoadAcceleratorsA`, `re/notes/state.md`) contains `fl=0x13
  (VIRTKEY|NOINVERT|ALT) key 'U' -> 0x9cb6`, alongside Alt-S -> 0x9cbc and Alt-T -> 0x9cc5.
  `main_WinMain` (`00434740`) passes that one table to `TranslateAcceleratorA` (**D**).
- Static chain read to the end, no gate found: **D** `main_WinMain` skips `TranslateAcceleratorA`
  only when the modeless dialog `[0x5e1750]` consumed the message (`IsDialogMessageA`) or the chat
  flag `[0x5f44f0]` is set; **D** `main_FrameWndProc` (`004cfb20`) passes every WM_COMMAND (0x111)
  straight to `004d03b0` (`4cff21`); **D** the handler's preamble admits any phase below 0x3b2
  except 0x3b1 and 5..8, and the battle phases are 0x3a0/0x3a1 (`re/notes/state.md`).
- **I** So Alt+U during a battle opens the org editor in the shipped game. The one link not in the
  binary is Windows' own rule (an accelerator whose command has no item in the current menu is
  still sent as WM_COMMAND). From it, ids 0x45e, 0x45d and 0x45b/0x497 reach all three deletions with
  `g_EditorMode == 0`. This is a leftover developer path, not a game feature: nothing in the play
  menu, button strip or `input_*` command set leads there. Not settled from bytes alone; one
  keypress on the oracle settles it if Andy cares.
- **Port:** no counterpart and none wanted. The port has no org editor, no dialog 0x8d/0x8f/0x9e,
  and its roster is fixed for the battle. Recommend recording all three as "editor dialog, not
  ported" in the `removedFromRoster` comment in `engine/src/rules/battle_state.h` and closing that
  part of #55. If Alt+U is confirmed live it is an original defect candidate (a player can delete
  units mid-battle), for Andy's ruling under the deviation rule; it would be a `deviations.md` row,
  not a port.

## 5. `004bc5f5` in `004bc390` (engineer works; #87)

- Same function as #87, not a neighbour: `004bc390` (PC_BBAR1.C) is the engineer-work executor
  called from `0044ce26` in `input_ApplyDigInCommand` `0044cda0` when `payload[2] != 0`.
- **D** (with **B** on the tail: `4bc5d7 test esi,esi; 4bc5e4 jne 4bc639; 4bc5e6 call 0044a3e0;
  4bc5f5 call 0046c670`). Returns at once in the editor (`g_EditorMode != 0`). The case is chosen
  from the hex's u2 (`+0xc`):
  - case 0: bit 0x40 set and bit 0x2000 clear -> `00410550(col,row,1)` (sets 0x2000);
  - case 1: 0x40 and 0x2000 both set -> `00410760` (removes);
  - case 4: bit 0x10 -> `0040ca10` then `0040d710` (the fort pattern, #82);
  - case 3: 0x80000 (Abatis) -> `004102b0` (remove); case 2: none -> `004100d0` (build Abatis).
  Then unit mp = 0. **Only in case 0** the unit is removed: `DAT_005e1730 = 0044a3e0()` (next
  queued unit), `0046c670(unit)`, re-select, `0044a670`/`0044a630`, redraw.
- **I** Case 0 is "build the 0x2000 work on a 0x40 hex" and the engineer unit is consumed by it;
  most likely a pontoon bridge on a river hex. The bit names are not pinned here.
- Reachable in battle: yes, by the player (engineer button `004bad20` -> `004bbf30`) and the AI
  (`00476e60` -> `004bbf30`), per #87.
- **Port:** no such feature. `applyDigIn` (`engine/src/rules/orders.cpp`) has no engineer branch.
  When #87 is ported, the case-0 removal must make `BattleState::removedFromRoster` true at once
  (so `orgHasUnit` and `referencedLeaders` drop the unit; there is no wrapper tail to defer to, so
  not `removalsPendingThisAttack`) and run the #83 end-of-battle test for the unit's side as
  `0046c670`'s tail does. Same caveat as section 6 about reusing `kOutcomeRemoved`: it also means
  "trapped, men zeroed, counted as a casualty". `004bbf30`'s button gate for case 0 is unread. Add this site to #87's work list; nothing to do in #55 until then.

## 6. `0044d075` in `0044cfa0` (the 'E' command) -- this is "exit the board"

- **B** `0044cfa0`: sets `[0x4f278c] = 1`; adds the hex cell's per-side value (cell `+0x40[side]`, `.MHX`
  list8; field identity **D**) to `g_VpHexValueBySide` and `g_BattleVpBySide` (`44d024..44d045`); `44d054 call 00494750` (`combat_DrlUpdateSupplyPools(unit, unit.supply, 0, 1,
  0)`, **D** for the arguments); `44d05c call 0044a3e0` -> `[0x5e1730]` (next queued unit, -1 if it
  is the same unit, `44d066..44d06a`); **`44d075 call 0046c670(unit)`**; `44d07e 00449cb0(side)`;
  then re-select or redraw; clears `[0x4f278c]`.
- **B** Its only builder is `0044c260`, called once, at `45caf3` in the move executor `0045c1e0`,
  reached by `45ca59 cmp esi,6; je 45caeb` (the modal answered Yes).
- **B** the modal call: `45ca28..45ca2d` formats a value into `0x5f2950` (`004ddfa0`), then
  `45ca4d push 0x76; 45ca4f call 00483e50` with that buffer, asked only when `[esp+0x638] == 0`
  (`45ca35`). **I** the text is string 406, "Do you wish to exit the board for %d victory points?"
  (`re/export/strings.txt` `0081ed7a`): it is the only victory-point prompt with a `%d` in the
  string table and `re/notes/state.md` already calls it the "mid-battle board-exit flow"; the
  lookup that feeds the format was not traced. Gates on the final hex, from `re/notes/orders.md` (Stage 19 pins, not
  re-derived): cell `+0x40[side]` != 0, cell `+0x98[side]` != 0, unit `+0xac` == 0, modal 0x76
  returns 6; the modal is asked only when the executor's `param_4` (fleeing) is 0.
- So the Ghidra name `input_ApplyOrgCaptureCommand` is wrong in an important way. 'E' is not a
  capture that leaves the unit standing on the hex: the unit **leaves the map** (deleted from the
  roster) in exchange for the hex's VP value. CORRECTION (Stage 38): no supply moves; see the
  `00494750` bullet below. Cell `+0x98`
  (MHX field 18, unpinned in #76) is then very likely the per-side "exit hex" flag (**I**).
- Reachable in battle: yes, on any human move that ends on such a hex and is answered Yes. Whether
  the AI mover can trigger it depends on what it passes as `param_4` (open in #76).
- Corpus (`.MHX` fields 8 and 18, all 215 files): 943 (hex, side) pairs have field 18 set; 908 of
  them also have a non-zero field 8 for the same side, so the gate can pass in every shipped
  scenario (215 of 215 files have at least one). 316 of the 908 are on the outermost row or column
  (others sit one row in, e.g. TUTOR1 hex 1923 on a 0..24 row map). The values are often negative
  (TUTOR2: -30, -75, -50; 2FRED1: -75): leaving costs points there. 3,564 pairs have field 8
  without field 18 (ordinary victory hexes, no exit). This supports reading field 18 as the
  per-side exit flag (**I**).
- **I** "supply returned to the pool" is the reading of the `00494750` call's arguments in the
  decompile; the callee was not read.
  **CORRECTION (Stage 38, bytes):** wrong. With `(unit, supply, 0, 1, 0)` `00494750` changes nothing:
  its only pool write is gated on the third argument (0 here), and `a4 = 1` lands on
  `add [0x7d0fa8 + ecx*4], 0`. The decompile misreads the function as `__fastcall`, shifting the
  parameters. `re/export/stage38-evidence/pins-vp.md` §6.4 (`494750..49486e`). The exit returns no
  supply.
- **Port:** no such feature. `executeMove` (`engine/src/rules/movement_flow.cpp`) awards `list8` VP
  on every ownership flip along the path and the unit stays. #76 tracks the award half; it does
  not say that the unit is removed. For the leader chain the corresponding port state is
  `removedFromRoster` (its readers: `orders.cpp` sweep cursor, `leader_replacement.cpp`
  `orgHasUnit` / `referencedLeaders`, `org_chart.cpp`). But `kOutcomeRemoved` itself means
  "trapped" elsewhere: the trapped branch zeroes the unit's men (`retreat.cpp`), the wrapper tail
  adds its strength to the report's Casualties (`combat.cpp`, Stage 25) and melee treats it as
  surrender/destroy (`melee_resolution.cpp`). An exited unit keeps its men and is not a casualty in
  the original (the record is simply deleted). Those two readers only see attack slots, which an
  evicted unit never is again, but any roster-wide tally (losses, end report, side-has-units) must
  be checked before reusing outcome 5; a separate "left the roster" flag that `removedFromRoster`
  also honours is the safer mapping. Plus the #83 side-empty test (no supply return: see the
  correction above). This belongs in #76,
  not in a leader-chain pick-off: porting the removal without the modal and the final-hex gate
  would delete units the original keeps.

## 7. Summary table

| Site | Function | What | Deletes when | Battle-reachable | Port |
|---|---|---|---|---|---|
| `46bca2` | `0046b2d0` org editor, id 0x45e | remove org's unit from map | org has a unit and it is not the HQ-detach case | only via Alt+U (I) | none; record as editor |
| `46c5ba` | `0046c560` <- `46c513` (dlg 0x8f proc `0046c130`, id 0x45d) | delete org | org has a unit | only via Alt+U (I) | none; record as editor |
| `4dc089` | `004db850` <- `4d9bf4` (dlg 0x9e apply) | edit org/unit record | edit mode, org `+0xd8` changed, org has a unit | editor map click, or via Alt+U (I) | none; record as editor |
| `4bc5f5` | `004bc390` engineer works (#87) | engineer consumed by case-0 work | u2 has 0x40 and not 0x2000 | yes (player and AI) | no feature; `removedFromRoster` state inside #87 |
| `44d075` | `0044cfa0` 'E' apply | unit exits the board for VP | always (the gates are in the builder path `0045c1e0`) | yes (human move + modal Yes; 908 corpus hex/side pairs pass the cell gates) | no feature; `removedFromRoster` state inside #76 |

## Issue drafts / amendments

- **Amend #76:** 'E' removes the unit from the board (`44d075`), and the prompt is string 406 "Do you
  wish to exit the board for %d victory points?". (Corrected, Stage 38: the `44d054` call returns no
  supply; pins-vp.md §6.4.)
  The port's "capture" model (unit stays, VP on every flip) differs in kind, not only in when the
  award lands. Pin cell `+0x98` with that reading in mind.
- **Amend #87:** case 0 (u2 0x40 without 0x2000 -> `00410550`) deletes the engineer unit through
  `0046c670` at `4bc5f5`; cases 1-4 do not.
- **New (low priority, for a ruling):** the accelerator table maps Alt+U / Alt+S / Alt+T to the
  editor commands 0x9cb6 / 0x9cbc / 0x9cc5 in play mode, and the 0x9cb6 handler has no editor gate.
  If live, a player can open the org editor mid-battle and delete units or orgs. Candidate original
  defect; not ported either way.
- **#55 itself** can then close with: three editor sites recorded, two sites handed to #87 and #76,
  and the two rally-sweep sites (`497832`, `497fd5`) left with the `00497760`/`00497f60` work
  (#45, #84), as the issue already says. Nothing in #55 needs engine code in
  Stage 28 on its own.
