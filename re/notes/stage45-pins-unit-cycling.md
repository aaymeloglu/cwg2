# Stage 45 pins: unit cycling (Select Next / Previous / Skip, Auto-Select Next Unit)

Issues #164, #165, #175. One pass, 2026-12-07. Confidence: **B** = read from raw bytes
(`re/export/stage15-evidence/disasm.py`), **D** = Ghidra decompile only, **R** = resource dump,
**C** = corpus count. Addresses are the original's. Nothing here was run against the oracle; no dump
covers these paths.

Short answer: cycling walks a **per-half queue** (`0x5863e0`), not the roster. The queue holds the acting
side's on-board units that had MP left when it was built, ordered by org, then unit class, then roster
index. Next / Previous start at the current selection, wrap, and skip entries flagged done. There are
**no HUD buttons** for it in the original: menu items and keys only.

## 1. Facts

### The queue

| # | Fact | Addresses | Conf |
|---|---|---|---|
| Q1 | Queue = array of 12-byte entries at `0x5863e0`: `+0` roster index, `+4` unit id (record `+4`), `+8` done flag. Count at `0x58f080`. | `449d84..449daf` | B |
| Q2 | Builder `00449cb0(side)` clears the count, sets entry 0's unit to -1, then fills. Every build zeroes every done flag. | `449cc0`, `449cd0`, `449daf` | B |
| Q3 | Outer loop: orgs in org-table order with org side (`+0x84`) == `side` and org level (`+0xd4`) == `f`, where `f = (scenario level [0x4ec18c] != 2)`. So `level=2` scenarios walk Corps orgs (level 0), `level=3` walk Division orgs (level 1). | `449cb3..449ce1`, `449d02..449d18` | B |
| Q4 | Per org, nine passes over the whole roster in roster order, one per unit class (UNITTYPE `+0x2c` of the type at record `+0x60`): 4, 11, 12, {7,8,9,10}, 2, 3, 6, 5, 1. A class outside that list is never queued. | `449d3d..449d53` (pass 1), flag stores `449db1 449e5a 449f03 449fc1 44a06a 44a113 44a1bb 44a264 44a30d`; class list D (`00449cb0`) | B / D |
| Q5 | Per unit, all of: arrival field `+0x98 <= 0` (on the board), MP `+0xa0 > 0`, side `+0xb4 == side`, and `0044a350(org id, unit, f)`. No test of routed state, strength, supply or fog. | `449d55..449d82` | B |
| Q6 | `0044a350`: take the unit's own org (record `+8`). `f == 0`: false if that org's level is 1, else its Corps ancestor (`+0x90`) == the outer org's id. `f == 1`: false if that org's level is 2, else its Division ancestor (`+0x98`) == the id. | `44a350..44a3c9` | B |
| Q7 | Corpus, 213 scenarios, 15,943 units, each at its own `level=`: Q6 excludes 3 units in total ("Campbell's Brigade" in MCDL1, MCDL2, MCDL4H, a unit on a Brigade-level org in a `level=3` file). Everywhere else every unit passes, so in practice Q3/Q6 set the **order**, not membership. | scratch count over `iso/CWG2DATA/SCENARIO` | C |
| Q8 | Build sites: half start (`4bff05`, then `[0x5e1730] = queue[0]` at `4bff0e`); any unit delete `0046c670` (`46c7df`, `g_CurrentPlayer`); board exit `0044cfa0` (`44d07e`, the exiting unit's side); the immediate rout delete in `00497760` (`497848`, side read from the record now in the deleted slot, `49783a..497847`); load (`40c4dd`); the leader-reassign map click (`41665a`, inside the `DAT_004ffa08` mode); org dialog `0046ad40` (`46bd0e`) and `004d9920` (`4d9c1c`); two sites in `0046ed60` (`46f106`, `46f1fe`: an org-name rebuild, not read further). No other caller (xref scan). `0046c670` itself is called from the eleven attack-wrapper sites (`48b7e4 48b869 48c3dd 48c462 48d185 48d20a 48dd9b 48de20 48e634 48f622 48f6b7`, in `0048aba0`..`0048e740`), the rout paths (`497832`, `497fd5`), board exit (`44d075`), `004bc390` (`4bc5f5`), the org dialog and `004db850`: every unit destroyed, captured or removed in a half rebuilds the queue. | sites B; the conditions around each D | B / D |
| Q9 | Done flag set by `0044a630(unit)` (find the unit, flag = 1; nothing when `g_AiAutoPlay [0x5f4e58] != 0`) and by Skip (`0044a5d0`, the current selection). Cleared by a build (Q2) and by Undo `0x9cc3`. Undo first makes the restored unit the selection (`[0x5e1730] = g_UndoUnitIndex`, `input_SelectUnitAndSync`), then clears that unit's flag (`4d1d9f..4d1dac`), then recentres on it (`004b7660` under `[0x5f4e98] = 1`), so the flag cleared is the undone unit's even when Auto-Select has moved the selection on (implementer's read of `004d03b0:801-829`, D). | `44a630..44a664`, `44a618`; `004d03b0:801-829` | B / D |
| Q10 | `0044a630` callers: the tail of Move `0044d4e0`, Attack `0044d2b0`, Rest `0044cbf0`, Dig In `0044cda0`, Formation `0044cee0`, Rally `0044c850`, Rally-fail `0044ca90`, each only when `0044a670(unit) == 0` (and each zeroes the unit's MP there; the MP write is outside any `g_AiAutoPlay` test, so it holds for the AI's orders too; Dig In's tail runs even when `004bb9d0` refused the order); the two Rally handlers also call it unconditionally at entry; `004bc390:96` (Dig In's helper, PC_BBAR1.C; its delete branch also takes `0044a3e0()` before and after its `0046c670` at `:90-92`, the same shape as board exit, not read further). **The marking does not depend on the Auto-Select option.** | D (`0044d4e0:26-29` and siblings) | D |
| Q11 | `0044a670(unit)` "can it still do anything": 0 if MP == 0; 1 if, on its own hex, the Attack cost (`state_BuildTerrainEffects` `00414c40` result `+0x18`) or the Form cost (`+0x14`) is in `1..MP`; 1 if any of the six neighbours' Move cost (`state_ComputeHexMoveCost` `00414e30(unit, neighbour, own hex, 0)` result `+0x10`) is in `1..MP`; else 0. `terrainEffectSum` is `00414c40` (it needs the unit's own weapon Range for the `.TMD` Attack term, which `00414c40` reads itself). `evaluateMoveStep` (`rules/movement.h`) is **stricter** than `00414e30`: `00414e30` holds the terrain, road, ZOC, enemy-occupation and climb terms (decompile, implementer's read), while `evaluateMoveStep` also applies `0045e900`'s two-unit cap and the stack-pair rule (the latter only downgrades to transit-only, which still counts). So a unit whose only affordable neighbours are full friendly stacks is "spent" in the port and not in the original: a port bound, recorded at `rules::unitCanStillAct`. | D (`0044a670`, `00414e30`) | D |
| Q12 | A delete fixes the selection up: `004a7890(deleted)` (from `0046c670` when not in the editor, before its rebuild) sets `[0x5e1730]` to -1 if it was the deleted unit and decrements it if it was above; the same for `g_DefendingUnitNum [0x5f4d60]`. A deleted selection therefore leaves -1, which is N11's dead state. | `4a790e..4a7957`, `4a7957..` | B |

### Next / Previous (item 1)

| # | Fact | Addresses | Conf |
|---|---|---|---|
| N1 | `0x9c77`: gate `DAT_004ffa08 == 0` (not in leader-reassign mode) and `004869b0(1)`; then `[0x5f4e98] = 1`, `004b7120`, `[0x5f4e98] = 0`. `0x9c78` identical with `004b70b0`. | `4d0b75..4d0c0b`, `4d0c0c..4d0c7e` | B |
| N2 | `004869b0(1)` refuses (plays sfx `0x41b`, returns 0) when `g_AiAutoPlay == 1` and either the modem flag `[0x5e069c]` is set or the local side is not the current player. The local side stays 0 in single-player (#252), so that is side 1's AI half; the port's `BattleScreen::panelClicksRefused()` refuses every AI half (deviation 30). | D (`004869b0`) | D |
| N3 | `004b7120` / `004b70b0`: only in phases `0x3a0..0x3a3` or `0x3d3` call `004b6cd0` / `004b6f00(g_CurrentPlayer, [0x5e1730], 1, 0)`; then always send `0x503` to the three bar windows (`5f28f4 5f28fc 5f4d7c`). | D | D |
| N4 | Pick, next (`0044a3e0`): clears the click toggle `[0x4edd4c]`. If `g_AiAutoPlay != 0` return the current selection. Find the entry whose unit == `[0x5e1730]`; **not found (or empty queue) returns -1**. Else step forward with wrap over the other `count-1` entries and return the first whose done flag is 0. None: return the current selection (even if it is itself done). `0042af20` (selection-UI reset) runs on both found paths. | `44a3f2..44a53a` | B |
| N5 | Pick, previous (`0044a540`): the same walk stepping backward with wrap. Same -1 and same fallback. | D (`0044a540`), flag read `44a5a2` | D |
| N6 | The walk tests **only the done flag**. Side, on-board, MP and org were tested once, at build (Q5). A unit that reached MP 0 without a tail marking it stays in the cycle until the next build. | `44a4bb..44a4c7` | B |
| N7 | Unit found: `[0x5e1730]` = it, `[0x5e0644]` = its hex, `state_RecomputeMoveRange(unit, 0, -1, 0, 0)`, then `input_SelectUnit(previous, unit, 1)`. | D (`004b6cd0:44-58`, `004b6f00`) | D |
| N8 | `input_SelectUnit` `0044a790` with third arg 1: no redraw of the previous unit's hex; if the unit is visible (`004b79b0`) draw its panel `0049de60(unit)` (**the stat9 store of #103/#164**) and call `004b7660(hex, -1)`; then the movement / LOF shading exactly as a first right-click (toggle is 0: class 7..10 in formation 1 gets the LOF shading `00433150`, everything else the move range), gated on the Grayout option `[0x5f3e08]`. | D (`0044a790`), store chain in unit-panel-strip.md "#103" | D |
| N9 | Camera: `004b7660` **always recentres** on the unit's hex (scroll = col - halfSpanX/2, row - halfSpanY/2, clamped by `00432290`), not only when it is off screen. Its early return (option off and `[0x5f4e98] == 0`) is bypassed because N1 sets `[0x5f4e98] = 1`. Fog test `004752d0` / `004b79b0` always passes for an own unit. | `4b7672..4b7693`, D rest | B / D |
| N10 | No sound on a successful Next / Previous. `audio_PlayUnitSelectVoice(previous, 0)` (`004b0850`) fires only on the no-unit branch, for the previously selected unit. (av.md's "unit selection ack" label for the `004b6cd0`/`004b6f00` sites is loose.) | D (`004b6cd0:26-28`) | D |
| N11 | No unit (pick < 0): `[0x5e1730] = -1`, `[0x5e0644] = -1`, the voice of N10, return. With the menu's fourth arg 0 there is no turn advance and no UI reset. The selection is now -1, which is never in the queue, so every further Next / Previous / Skip also finds nothing until the player right-clicks a queued unit. | D (`004b6cd0:20-37`), B for the -1 (`44a475`) | B / D |
| N12 | After the pick, in phases `0x3a0`/`0x3a1`, `0042af20` again (Charge/Rally row reset; the port's `resetCharge`). | D | D |

### UI routes (item 2)

| # | Fact | Addresses | Conf |
|---|---|---|---|
| U1 | Menu: Game Controls > Select Next Unit `0x9c77`, Select Previous Unit `0x9c78`, Skip Unit `0x9c9e`, Center on Current Unit `0x9c8c`. | menu.md; `.rsrc` hits | R |
| U2 | Accelerators (table 107), three per command: Next = `=` (ASCII `0x3d`, the unshifted `+` key), `N` (VK `0x4e`), numpad `+` (VK `0x6b`). Previous = `-` (ASCII `0x2d`), `P` (VK `0x50`), numpad `-` (VK `0x6d`). Skip = `S`. Centre = `C`. All unmodified. resources.md lists only the first of each. | `re/export-resources/accel_107.txt` rows 3, 4, 18, 22, 26, 35, 56 | R |
| U3 | **No HUD button issues them.** The immediate `0x9c78` occurs nowhere in `.text` and `0x9c77` only in Skip (`44a60b`); neither occurs in `.data`/`.rdata` (only menus and the accelerator table in `.rsrc`); `004b7120`/`004b70b0` are called only from the menu switch and the modem dispatcher `00456930`. `004b6cd0` has other direct callers that pass 1 as the fourth argument (end the half when no unit is left): `0047b6f0:135` (returns at `:15` when `g_ScenarioLoaded != 0`), `004beec0:106`, `0045f350:138`, `00460550`, `004bf2a0:128`, `00421200:355`. All are the legacy engine (they index `g_UnitBattleData`, the `g_ScenarioLoaded == 0` table; unit-panel-strip.md "The resets" already classes `00460550` and `004bf2a0` as dead in battle; the gates of `004beec0` and `0045f350` were read from the decompile only, D). The strip's nine buttons are dig-in, rest, formation, tent, menu, flag, undo, zoom, end turn (battlefield.md "button order"). `00417610` "cycle" is the editor's stacked-unit cycle. | imm scan of the whole file; `--xref` | B |
| U4 | Never greyed: no `EnableMenuItem` for these ids in the menu-state pass `0041f880` or anywhere else in the decompile. The only gates are N1/N2/N3. | D (grep of all shards) | D |
| U5 | Skip `0x9c9e` in a battle: gate `DAT_004ffa08 == 0` only (no `004869b0`), then `0044a5d0`: if `g_AiAutoPlay == 0` and the current selection is in the queue, flag it done and `SendMessage(main, WM_COMMAND, 0x9c77)`. Selection not in the queue: nothing at all. | `4d1124..4d114a`, `44a5d0..44a620` | B |
| U6 | Centre `0x9c8c`: `004869b0` and a selection, then `[0x5f4e98] = 1`, `004b7660`. | D (`004d03b0:352-359`) | D |

### Auto-Select Next Unit (item 4) and #175

| # | Fact | Addresses | Conf |
|---|---|---|---|
| A1 | Option byte `[0x5f3e05]`, toggled by `0x9ca8` (`004d2610`) and the Options dialog. **Off as shipped**: startup `0041a250` calls `0049f370` (sets it to 1 at `49f44d`) and then `004855a0`, which reads `flags.cfg`'s 0x1f bytes over `0x5f3df0`; the shipped `gamefiles/WIN95/flags.cfg` has byte 0x15 = 0, the unticked box of `re/oracle/06-options.png` (coordinator's correction, fix round). | imm scan; `flags.cfg` bytes | B |
| A2 | The selection half is one line in seven tails (Move `44d5d4`, Attack `44d494`, Rest `44cd0f`, Dig In `44ce92`, Formation `44cf66`, Rally `44ca57`, Rally-fail `44cbb4`): inside the `0044a670(unit) == 0` block of Q10, `if ([0x5f3e05] && g_AiAutoPlay == 0) SendMessage(main, WM_COMMAND, 0x9c9e)`. That is Skip (U5), which is Next (N1..N12). Rest adds `unit side == current player` and its payload word 2 == 0. So: "the unit just ordered can do nothing more -> Skip". Nothing else. | sites as listed; D for the conditions | B / D |
| A3 | When the unit can still act, no tail advances: Move leaves the selection, Attack re-selects the attacker (`004175e0(-1, sel)`). | D | D |
| A4 | The camera half is separate: `004b7660`'s early return (`4b7672..4b7693`) skips every camera-follow call that does not set `[0x5f4e98]` when the option is off (order starts in the seven tails' heads, rout flight, reinforcement arrival). `00460370` has the same test but is legacy (`g_ScenarioLoaded == 0`). | B | B |
| X1 | #175, `0044cfa0`: `[0x5e1730] = 0044a3e0()` with the exiting unit still selected; if that is the exiting unit itself, -1. Then delete, rebuild the queue, and if not -1 `004175e0(-1, [0x5e1730])` and `004b7660(hex, unit)`. | `44d05c..44d0cf` | B |
| X2 | The index from X1 survives the delete correctly: Q12's fix-up decrements it when the next unit sat after the exiting one. No defect here. The rebuild at `44d07e` then clears every done flag (Q2). | Q12 | B |

## 2. Could not settle from bytes

- Whether the accelerator table is live in every in-battle state (the `TranslateAccelerator` call site and
  its gating were not chased). The command handlers' own gates (N1..N3) are pinned.
- Unit classes outside Q4's list: whether any on-board unit type has one (not checked against UNITTYPE.TXT).
- Q7 covers the shipped scenario files only. A campaign army rebuilt between battles could attach a unit
  to an org level the corpus never shows.
- The exact repaint timing of the side panels after a Next (the asynchronous `WM_PAINT`, already a port
  bound in unit-panel-strip.md).

## 3. Open rulings for Andy (not decided here)

1. **Next / Previous with a selection that is not in the queue (N4, N11).** In player terms: you have a
   unit selected that had no movement left when the queue was last built, and you press `+`. The original
   deselects it, and `+`, `-` and `S` then do nothing until you right-click a unit that is in the queue.
   Worked example: brigade A marches until it is out of movement. Brigade B then destroys an enemy
   regiment; the kill's delete (`0046c670`, Q8) rebuilds the queue without A. You right-click A to look at
   it and press `+`: A is deselected and `+` is dead until you click another unit. The same dead state
   follows when the selected unit itself is removed (Q12). How often: a rebuild happens on every unit
   destroyed, captured, surrendered or exited, so several times a half in a large battle; before the first
   one in a half the case needs a unit that started the half with no movement. Faithful, or start from the
   head of the queue instead?
2. **A delete forgets every Skip (Q2, Q8).** Any unit removed mid-half (destroyed, surrendered, exited)
   rebuilds the queue, so units you skipped come back into the `+` cycle. Reads as a harmless quirk;
   recommend porting faithfully.
3. **The rout rebuild's side (Q8, `497848`).** It rebuilds for the side of the record that slid into the
   deleted slot, usually the routed unit's own side. If that is the enemy's, the player's queue becomes
   the enemy's units and case 1 follows on the next `+`. Same family; recommend rebuilding for the
   current player.

## 4. The port (Stage 45)

What §5 sized is ported, add-ons included except the #165 camera half. Where each piece lives:

- **Queue.** `shell/screens/unit_cycle.{h,cpp}` (`UnitCycle`): `rules/turn.cpp` now owns `unitSelectionOrder` (#161), `00449cb0`'s walk, generalised from
  `BattleScreen::findFirstPlayerUnit`, which remains as the front of the same walk. `sync` rebuilds for the
  current player when the half changes, on a load (`BattleScreen::enter` resets it) and when the number of
  units off the roster changes; nothing else rebuilds (N6). It is called at the top of every event and
  update, so the half-start build precedes the half's first order. The Corps-level org rule is unchanged
  (#42): `level=3` scenarios cycle in Corps order.
- **Deletes.** Every port equivalent of `0046c670` goes through `removeFromField` or the board exit, and an attack's removals are released before `resolveAttack` returns, so the tail sees them (`BattleState::removedFromRoster`). A unit at 0 men by casualties alone stays in the roster, as in the original.
- **Kill rebuild.** The original rebuilds inside the attack wrapper, before the Attack tail zeroes the
  attacker's MP; the port's `resolveAttack` has zeroed it by then. `sync(orderedUnit)` therefore keeps the
  slot of the unit whose order is closing, if it had one. Port bound: whether the original's attacker
  still had MP at the delete is not tracked.
- **Next / Previous / Skip / Centre.** `BattleScreen::cycleSelection`, `skipUnit`, and the four
  `dispatchMenuCommand` cases; keys in `routeEvent`'s `TextChar` branch (numpad plus and minus arrive as
  `+` and `-`). Gates: `aiControlsCurrentSide()` for Next, Previous and Skip (N4's `g_AiAutoPlay`, which also covers side 0's half of a computer-vs-computer game), `panelClicksRefused()` for Centre, and `anyModalOpen()` for all four.
- **Done marking and the MP write.** `rules::unitCanStillAct` (`0044a670`) and `rules::closeUnitOrder`
  (`rules/movement.h`); `BattleScreenInput::closeOrder` at each executed order's end. Only the Move and
  Formation tails gain an MP write: the port's Attack, Rest, Dig In and Rally already zero the MP. The
  attack-time reform and the attack's approach move have no tail of their own. Dig In's tail after a
  refused order (Q10) is not ported: the port's tail runs on executed orders only.
- **Undo.** Reselects the restored unit, clears its flag, recentres (Q9).
- **Board exit (#175).** `BattleScreen::onBoardExitModalDismissed`. The move's own tail waits for the
  modal's answer: No runs it; Yes takes X1's pick instead.
- **Auto-Select (#165, selection half).** `Prefs::autoSelectNextUnit` defaults off, as shipped (A1). An Undo and the half's end drop a pending Skip. The tail records the
  unit (`BattleScreenInput::pendingAutoSkip`) and `BattleScreen::settleAutoSelect` issues the Skip once no
  modal or move animation is in the way, and only if the unit is still the selection. Port bound: the
  original sends the Skip from inside the tail; the port applies an order before its presentation, hence
  the wait. A Rally's success notice (the screen manager's) does not hold it back.
- **Deviations.** Rulings 1 and 3 are deviations.md rows 27 and 28 (coordinator rulings, Andy to confirm);
  ruling 2 is ported faithfully.
- **Headless.** `--campaign BULLRUN --side 1` and `--campaign 62_EAST --side 1` print the same lines
  before and after; the MP write fires 19 times in the BULLRUN run.
- **Not ported.** HUD buttons (none exist, U3); the #165 camera half (A4); the scenario `level` rule
  (#42); the leader-reassign mode gate `DAT_004ffa08`.

## 5. Sizing

**Smallest correct port: the queue, Next, Previous, their keys.** No HUD work. (As sized before the port; §4 has what was done.)

1. Turn `findFirstPlayerUnit` into a queue builder returning the ordered roster indices, and keep
   `findFirstPlayerUnit` as "front of the queue". Option, to be decided with #42: port Q3/Q6's real
   `level` rule in the same change. It changes the opening selection and the cycle order in the 68
   `level=3` scenarios (Division orgs instead of Corps); the existing BULL1/BULL2H test covers `level=2`
   only. Keeping the Corps-level deviation leaves the cycle complete but in Corps order everywhere. Hold the queue plus a done flag per entry on the battle
   screen (shell state; the original's load rebuilds it, Q8, so it need not be saved).
2. Rebuild at the sites the port has: half start, load, any unit removal (the port's `0046c670`
   equivalents, board exit included).
3. Next / Previous per N4, N5, N7..N9, N12: pick, `selectUnit`, `centerCameraOnHex`. Gate per N1..N3
   (`panelClicksRefused`, no modal open).
4. `menu_cmd::kSelectNextUnit` / `kSelectPreviousUnit`, enabled, dispatched; keys `=` `n` numpad-plus and
   `-` `p` numpad-minus.
5. Done marking (Q9, Q10): port `0044a670` (Q11) on top of the two helpers the port already has, about
   fifteen lines in `rules/`, and call it at the end of each order to set the flag. Without it the cycle
   revisits spent units. The original also zeroes the unit's MP in that block; the port's attack path
   already zeroes MP unconditionally (`rules/combat.cpp`, closed by an oracle answer), so only the other
   tails gain that write.
6. Undo clears the unit's done flag (Q9).

Files: `engine/src/shell/screens/battle_screen.{h,cpp}`, `battle_screen_test_api.h`,
`engine/src/ui/menu_bar.h`, `engine/src/rules/movement.{h,cpp}` (`0044a670`), tests in
`engine/tests/battle_screen_test.cpp`. Needs rulings 1 and 2.

**Add-ons.**

| Add-on | What | Size | Files |
|---|---|---|---|
| Skip (`S`, `0x9c9e`) | flag the selection done, then Next (U5) | a few lines on the above | same as above |
| Centre (`C`, `0x9c8c`) | `centerCameraOnHex(selection)` (U6) | a few lines | same |
| #165, selection half | default the pref to true; at the end of each order (move, attack, rest, dig in, formation, rally), when the unit can do nothing more and the human is acting, Skip (A2) | one line per tail once step 5 exists: it is just "issue Skip" | `battle_screen.cpp`, `battle_screen_input.{h,cpp}`, `shell/prefs.cpp` |
| #165, camera half | gate the port's camera-follow calls on the option (A4) | separate, small, touches every follow site (move start, rout flight, arrivals) | `battle_screen.cpp` |
| #175 | on board exit: take Next before the removal, select it after and centre on it (X1, X2) | a few lines on the above | `battle_screen.cpp` (`onBoardExitModalDismissed`) |

## Empty half at the opening selection (#242)

After arrivals, `004bf710` builds the incoming side’s queue and selects its
head (`4bff05..4bff12`). If the selection is -1, `4bffe0..4c0006` calls
`00483e50(0x66,0,0,...)` and then advances again with `004bf710(-1)`.
The local turn path has the same check at `4c47aa..4c47e3`. Audience 0
(`483ec9..483fe7`) shows the notice on human halves, including hotseat.
The title and body pointers at `005e10d8` and `005e10f8` are slots 0x18a
and 0x192 in the cache at `005e0ab0`. Loader `0041a570` maps them to
strings 393 (“ILLEGAL ACTION”) and 401 (“Sir, there are no more troops…”).
The advance bypasses the End Turn resupply question and closes the half
once, including its VP accrual (`4bf7bf`) during play. During scenario
setup (`00405080`, `004057a0`), `[0x4ed160]` stays set through nested
advances. Only the phase and clock advance. There is no closing work,
rally sweep, arrival or movement refresh (`4bf72d`, `4bf7b0`, `4bfecf`,
`004c02d0`, [orders.md](orders.md) Stage 21).

A sweep that has already ended the battle takes precedence over this
check in the port. See [deviation 38](deviations.md).

## Resuming a spent half (#385)

The save loader (`0040bfa0`) sets `[0x4ed160]`, calls `004bf710(0)`, then
clears the flag and restores the saved selection (`40c5c6`). An empty
queue triggers another advance at `4c0006` before that flag clears.
The clock advances while the guards above still suppress scoring,
arrivals and movement refresh. If the other side has a selectable unit,
play resumes on its half. If both queues stay empty, the clock can reach
the turn limit without either player getting another order.

Under [deviation 39](deviations.md), loading a mid-turn save keeps the
saved side, turn and movement points. End Turn closes that half normally.
The next handover uses the ordinary empty-queue check.
