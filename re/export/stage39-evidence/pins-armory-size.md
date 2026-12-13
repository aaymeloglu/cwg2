# Armory sizing (Stage 39+, shallow pass)

This is a sizing inventory, not a set of pins. Addresses and control flow are cited. Arithmetic is
named but not byte-pinned. Labels: (bytes), (decomp), (corpus), (oracle capture), (inferred).
Tools: `re/export/stage15-evidence/disasm.py`, `phase_sites.py` and `va.py` in this folder, the
`re/export/decomp/` files, `re/export/callgraph.txt`, `re/functions.txt`, and the string resources
(every RT_STRING id was dumped with the `rsrc_string.py` walk).

## Verdict

**Medium.** The Armory is one screen, phase `0x3da`, `ui_WeaponsWndProc` `004cb650`. Its code is
source file `pc_weap.c`, which spans `004cb4c0`–`004cfacf`.
- Size: 86 functions, about 17.0 KB, about **5,200 instructions**. The linear sweep gives 5,730
  lines; I subtracted 503 `int3` pad lines. Jump-table bytes inflate the count slightly.
- It also needs about 9 small `database.c` helpers (`004ae460`–`004aea40`, about 1.5 KB).
- On top of the screen there are a tips modal, three yes/no or notice boxes, and a leader-ratings
  overlay. There is no AI use, no net sync and no new file format. The weapon data is `WEAPON.TXT`,
  which the port already reads.
- The game logic is small: a trade-in cost formula, an availability-by-year formula, an 8-line
  "apply purchase" step, and leader dismissal through the already-ported `selectAndReplaceLeader`.
- The bulk of the work is layout and painting:
  - 3 cascading chain-of-command list widgets;
  - a paged 12-card weapon grid with 4 unit-type filters;
  - 3 price panels;
  - 30 click rects and 45 help-bar areas.
- Excluded from the estimate: a second Armory-like screen, phase `0x3d9` (`0042d6a0`, `armopart.lbm`,
  28 functions, 12,061 B, about 3,900 instructions). **No code ever enters it** (see "Dead screen"
  below). Counting it would make the Armory large. It should not be ported.

The full Armory exists only in a campaign. Outside one, the same screen opens mid-battle as a
**view-only** browser:
- The tent hotspot and the Ctrl-W menu item both open it.
- Purchase and dismissal are refused mid-battle.
- Closing it returns to the battle.

## Entry points

| Entry | Site | Sets | Notes |
|---|---|---|---|
| Command Tent "weapons report" hotspot | `ui_CommandTentIdleHandler` `004caeb0`, case `0x69`; push at `004cb27e` | `DAT_004fe46c=1`, `DAT_004fe538=1`, phase `0x3da` | (decomp, bytes). Capture 47 shows this path in a standalone battle (Bull Run) (oracle capture). |
| Menu "Weapon Purchase Screen", Ctrl-W, cmd `0x9cd8` | `state_ProcessMenuCommand` `004d03b0`; push at `004d2332` | `DAT_004fe538=1`, phase `0x3da` | (bytes). Gate: `g_EditorMode==0` and `FUN_00486980`, which refuses a single-player game when `g_CampaignSideFlag != g_CurrentPlayer` (decomp). Correction to `menu.md:170`: the argument there is unknown; it is `0x3da` (bytes). |
| Menu "Hospital Report", Ctrl-H, `0x9cd9`, campaign only | `004d2399` | `DAT_004fe538=1`, phase `0x3d8` | (bytes). Recorded here only to correct `menu.md:171`, which also lacks the argument. |
| Between battles (campaign) | casualty/hospital report wndproc `ui_HospitalReportWndProc` `00401000`, done button (`param_3==3`) with `DAT_004fe538==0` | calls `loader_ApplyCampaignGrowth`, then phase `0x3da` (push at `00401239`) | (decomp, bytes). `0x3d8` is entered from the victory screen (`0042d613`) and from `0045a6fd`. |

The flag `DAT_004fe538` means "opened mid-battle":
- The tent and both menu items set it. The between-battles path leaves it at 0.
- Every gate inside the Armory reads it (next section).

## Mid-battle versus campaign behaviour

| Behaviour | Mid-battle (`004fe538 != 0`) | Campaign between battles (`004fe538 == 0`) | Evidence |
|---|---|---|---|
| Purchase or re-equip (control 10 → `004cf560`) | Refused with string **681** ("General, you can't give the boys new guns / whilst they are still shootin' the old ones !…"). Global `005e12ac` is slot `0x1ff`; `0041a570:547` loads id `0x2a9` (681) into it. | Applies the purchase (below) | (decomp) |
| Dismiss leader (controls 7/8/9 → `004ce9d0` / `004cea30` / `004cea90`) | The gate returns false and plays SFX 4 | Allowed when the org's dismiss record `+8 == 0` | (decomp) |
| Dismiss buttons drawn | Not drawn | Drawn (`004cd3c0`, sprites 9/11) | (decomp) |
| Done (control 0) | Clears the flag. If `004fe46c` is set, goes to phase `0x3d2` (back to the tent or battle). Otherwise, if `004fe460`, stops speech and calls `FUN_004ddd40`. | Asks string **399** "Is your weapon purchase complete?" (`005e10f0` = slot 400). If confirmed, calls `loader_ReloadRosterDatabase(&g_NextBattleName)` `004aa7d0`, which ends in phase `0x3e2`. | (decomp) |

**Live campaign chain** (decomp and bytes, for pins-flow):
```
0x3d7 victory screen (0042d020) → 0x3d8 casualty/hospital report → loader_ApplyCampaignGrowth
  → 0x3da Armory → 004aa7d0 → 0x3e2
```

## Dead screen: phase 0x3d9 (`0042d6a0` and its tree)

- **Code.** `0042d6a0` (in `Pc_gener.c`; it loads `armopart.lbm` on WM_CREATE) and the functions
  `0042dba0`–`004304e0` below it (28 functions, 12,061 B).
  - It has its own roster pages (`NUM_ROSTER_UNITS_PER_PAGE`), weapon pages (`NUM_WEAPONS_PER_PAGE`),
    and an assert `puchase_weapons_for_unit_num` at `0042eb30`.
  - Its leader dismissal uses strings 216, 217 and 218. Its four type buttons use click ids
    `0x36a`–`0x36d`.
  - Click `0x37b` goes to `0x3da`. Click `0x367` calls `campaign_ResetUnitsForInterlude` and
    **`campaign_RunNextBattleInterlude` `00459790`, its only caller** (callgraph).
- **Why it is unreachable (bytes):**
  - The dword `0x3d9` occurs in `.text` only as 7 `cmp [g_CurrentPhase]` operands inside this
    tree. The 8th hit, `004a811e`, is a jump displacement.
  - `phase_sites.py` finds no `push 0x3d9; call state_ChangePhase`.
  - Every state_ChangePhase call whose argument is not an immediate takes it from a saved-phase
    global (`004ee9dc`, `004f9efc`, `004fcd80`, `004fd2f4`) or from `g_CurrentPhase` `005f3dc0`.
    None of these can hold `0x3d9` unless `0x3d9` was already current.
  - So `0x3d9` cannot be entered. `ui_GenericPanelWndProc` `0042c660` and `state_BuildPhaseControls`
    `0043d060` still handle it, which looks like a vestigial early Armory.
- **Consequences for sibling files:**
  - `campaign.md:26` ("next-battle interlude (0042d6a0 ui driver)") is a wrong lead.
  - `00459790` looks dead as well. It is one of only two readers of `004f39dc` (`004598b1`; the other
    is `004599e2` in `004598d0`) (bytes).
  - pins-screens owns `0042d6a0` and pins-flow owns `00459790`. Both should confirm before relying
    on either function.

## Inventory

### Windows, controls, art

| Item | Where | Notes |
|---|---|---|
| Armory wndproc | `ui_WeaponsWndProc` `004cb650` (2,594 B), routed from `0042c660` case `0x3da` | GenericWindowClass. Window registration is in `ui_RegisterUiWindows` `00440270` case `0x3da`. (decomp) |
| Art | WM_CREATE: `weappart.lbm` (also used by the unit strip, FUN_004554b0), `weappurc.lbm` (backdrop), `weap_big.lbm` (into a 0x4b000 `bigWeapBuffer`) | (decomp) |
| Three chain-of-command list widgets | `FUN_004d8aa0(…, &DAT_004fe748, …, 3)` builds them; `FUN_00448160` handles idx 0/1/2. Position changes cascade through `004cf6d0`/`004cf700`/`004cf730` to `004ce590`/`004ce610`/`004ce6a0`. | These are the scroll arrows beside the 3 portraits in capture 47. (decomp, oracle capture) |
| Click table | `FUN_004cf480`: 30 rects at `004fe788` (stride 0x28) post `0x508` with a control id | (decomp) |
| Control ids (wParam of `0x508`) | 0 done; 1/2 page prev/next (`004ce010`/`004ce050`); 3–6 unit-type filter (infantry, cavalry, artillery, specialist → mode 1/2/4/3, filtered by `004ae830`); 7–9 dismiss leader 1–3; 10 purchase; `0xb` toggle `00515498`; `0x12`–`0x1d` the 12 weapon cards (`004cf540`); `0x1e`–`0x20` three toggles, default 1 | (decomp). The meaning of the toggles was not read. |
| Help bar | `state_BuildPhaseControls` case `0x3da`: 45 `input_AddMsgBarArea` areas (ids from `0xcc2`). `FUN_004cf890` swaps help ids by mode, e.g. `0x817` becomes `0xcce` in mode 1. | (decomp) |
| Painting | Root `004cc100`. Price panels `004cc300`. Roster or portrait strip `004cc540`/`004cc880`/`004cca60`/`004ccb70`. Weapon grid `004ccf30`. Selected-brigade panel `004cd3c0` (1,415 B) and `004cd950` (1,322 B). Leader-ratings overlay `004ceb10` (2,416 B). Button press animation `004cf760`. | (decomp, call shape only) |

### Tips modal and its preference

- **When it appears.** At the end of WM_CREATE the wndproc calls
  `FUN_00483e50(0x66,3,4,…, DAT_005e1340)`. That global holds string **721**, the full "Welcome to
  the Armory, General.…(Show these tips again next time?)" text (slot `0x224`; `0041a570:586`).
  It is shown only when `DAT_005f44f4 == 0` and `DAT_004fe53c == 0` (decomp).
- **No button.** A return of 7 (IDNO) runs
  `WritePrivateProfileStringA("main", "hideWPInstructions", "1", <ini path 004ec838>)`. The strings
  `004f3f58`='main' and `004fec3c`='1' were read with `va.py` (bytes). `004ec838` reads as an empty
  string, so it is a runtime buffer that holds the INI path (bytes, inferred).
- **Where the preference is read.** `DAT_005f44f4` is filled once at startup by
  `GetPrivateProfileIntA("main", "hideWPInstructions", 0, …)` in `00486b50:73` (decomp).
- **Once per run.** `DAT_004fe53c` is set to 1 after the first open, so the modal appears at most
  once per run (decomp).

### Strings (RT_STRING ids)

| Group | Ids |
|---|---|
| Help bar | 128–131 "Select Weapons for {Infantry, Cavalry, Artillery, Specialists}"; 133 "Go back to the armory screen"; 134–137 "Purchase Weapons for …"; 138 "Select a weapon to purchase"; 141 "Dismiss this Leader"; 143 "Purchase the Selected Weapon"; 155 "Re-equip Soldiers"; 670 "Purchase Weapons for All Unit Types"; 674 "Selected Brigade's Current Weapon"; 675 "Army Supply"; 676 "Bullet Cost for Full Supply" |
| Labels | 605 and 680 "Weapons"; 706 "Purchase:" |
| Messages | 220 "Purchase it with what? You have squandered your money!" (`005e0e20`, slot `0xdc`); 399 confirm; 681 refused mid-battle; 721 tips |
| Shown before the campaign screens | 651 "The smoke has cleared, General.… before proceeding to the campaign screens and re-equipping your army?" |
| No reader found | 349 "No more units available for purchase" and 350 "Buy it with what? We have squandered our money!" (slots `0x15e`/`0x15f`, globals `005e1028`/`005e102c`). No decomp reader was found, which suggests a cut unit-purchase feature. (decomp) |
| Dead `0x3d9` screen only | 216, 217, 218 |

### Logic and data

**Currency: `DAT_007d0fa8[g_CampaignSideFlag]`.** This is the left price panel, `"$%d"` (`004cc300`).
- The save writes this pair as **`weapons_captured=`** (`save_WriteSafState` `00408fd0:2084`) (decomp).
- Captures 45 and 47 come from the same session. Both show Confederate **850**: the "Weapon Cost
  Captured" row and the Armory's $850 panel. So the port's `LossTotals::weaponCostCaptured` is the
  Armory's money (oracle capture, decomp).
- `state.md:391` calls this pair "Supply Captured". That label is wrong; the pair is weapon cost
  captured.
- Writers:
  - `combat_DrlUpdateSupplyPools` `00494750:51`, during battle;
  - `campaign_ComputeBattleOutcome` `00430da0:98–113`, which scales it ×1.25/×0.75 and adds the
    leftover pool;
  - the Armory itself.

  The port has no writer: `report_screen.cpp:133` says the field is unwritten.

**Trade-in cost, `004ae690(newW, org)`:**
`(W[org.weapon].cost@+0x70 − W[newW].cost@+0x70) × org.men@+0x88`. A positive result is a refund.
(decomp)

**Cost to fully supply, `004ae650`:** `org.men × W.bulletCost@+0x6c`. (decomp)

**Availability, `004ae460`, called from the init function `004cdf50`.** For each weapon of the
player's side, the "Avail" count is:
```
round(K × (count of the side's brigade orgs [+0xd4==2, +0xe4!=0] of the weapon's unit type)
        × W.availByYear[+0x78 + 4·year])
```
- `year` is 0..4, taken from the current turn's date through `FUN_004704a0`; an assert enforces
  `year>=0 && year<5`.
- K is the constant at `004ea5a0`; its value was not read.
- The counts are stored in `DAT_00516f4c[weapon]`. (decomp)

**Apply a purchase, `004cf560`:**
1. Refuse if `pool + cost < 0` (string 220).
2. Add the cost to the pool.
3. Set `g_OrgTable[org].+0x60` to the new weapon index and `+0x5c` to `W[new].+0` (the weapon id).
4. Add 1 to the old weapon's stock and subtract 1 from the new weapon's stock.

The writes go to the **org (brigade) roster table**, not to `g_UnitBattleData`. (decomp)

**Org lists:** `004ae830` (filter by mode or type: unit-type class 1/5/3/7) and `004ae6f0`/`004ae790`
(chain-of-command levels). Only orgs of the player's side (`+0x84 == g_CampaignSideFlag`) are
listed. (decomp)

**Dismissal, `004cea00`:** calls `combat_DrlSelectAndReplaceLeader(org, -1)` `00462e60`, then sets
the org's dismiss record `DAT_00516f40[org].+8 = 1`. `DAT_00516f40` is a 3000 × 12-byte block that
`loader_UpdateLeadersAndWriteHospitalReports` (`004ab480`) allocates before the hospital screen.
- The port has the routine as `selectAndReplaceLeader` in `rules/leader_replacement.*`, but it is
  keyed by unit.
- The Armory calls it with an org and unit `-1`, so the port needs an org-keyed entry point.

**Weapon portraits:** `ui_LoadWeaponPortraits` `0049a820` (`weap_sml.lbm`/`weap_big.lbm`) and
`00479340`. (decomp)

**Before the Armory:** `loader_ApplyCampaignGrowth` (`004aab80`) rolls up the combat
counters and calls `loader_GrowCommanderRatings` (`004ab0f0`) before
`loader_GrowOrgRatings` (`004aae70`). The latter writes `DAT_00516f40`.
These steps belong to campaign carryover (pins-interlude §3).

### Coupling checks

- **AI and net.** All 61 callees outside `pc_weap.c` were mapped to decomp names: 52 named
  functions and 9 Win32 imports. They are render, sprite, list-widget, modal, input, SFX and speech
  stop, `sprintf`, the `database.c` helpers (including `combat_DrlRecomputeOrgMorale` `004aea40`),
  `00462e60`, `004aa7d0` and `0043cce0`. There are no `net_*`, `ai_*` planner or remote-command
  calls; the only `ai_` name is `ai_FormatGameDate`, a date formatter (callgraph). Nothing outside `pc_weap.c` calls
  the Armory helpers `004ae460`, `004ae690` or `004ae830`.
- **Weapon carry table.** None of the 2 `.text` references to `004f39dc` is in Armory code (bytes).

## What the port can reuse

| Need | Existing piece |
|---|---|
| Weapon stats: cost +0x70, bullet cost +0x6c, availability by year +0x78, WP, HH | `WEAPON.TXT` SpreadTable through `weaponIntCol`. The columns are in `docs/formats/spread.md`; only the column-to-offset map for cost, bullet cost and availability has to be confirmed. |
| Figurines, type cards, weapon portraits | `battle_hud` loaders for `WEAPPART.LBM` and `WEAP_SML`/`WEAP_BIG` (`battle_hud.cpp:398`, `:645`) |
| Leader portraits | `ui/leader_portrait.h` |
| Tips modal, purchase-complete, dismiss confirm | `shell/confirm_modal.h` (`ConfirmModal`) |
| Refusal notices (681, 220) | `ScreenManager::showNotice` |
| Scroll lists and buttons | `ui/listbox`, `ui/scrollbar`, `ui/button` (wood style) |
| Leader replacement | `rules/leader_replacement.*` `selectAndReplaceLeader` (needs an org-keyed entry) |
| Entry plumbing | `command_tent_screen.*` (replace `armoryNotice()`), `menu_bar.cpp:72` (Ctrl-W `0x9cd8`) |
| Money display and save key | `LossTotals::weaponCostCaptured`; `save_file.cpp:435` already writes `weapons_captured=` |

## Dependencies on carryover and campaign state

1. **Money.** `weaponCostCaptured` needs its writers ported: `00494750` during battle and
   `00430da0`'s campaign scaling. Without them the Armory always shows $0 and refuses every purchase.
   Owner: pins-flow and pins-army.
2. **Purchases have to survive the roster reload.** The Armory writes `g_OrgTable +0x5c/+0x60`, and
   the done button immediately calls `loader_ReloadRosterDatabase(next battle)`. How the new weapon
   reaches the next battle (carry tables, org merge `004ad770`, or the campaign save) is pins-army's
   question and is not answered here.
3. **Org roster model.** The Armory needs these runtime org fields: side +0x84, echelon +0xd4,
   on-board flag +0xe4, men +0x88, weapon +0x5c/+0x60, chain links (+0x94/+0x9c are used by
   `004aab80`), and `g_CampaignSideFlag`. The port must expose org records with these fields.
4. **Per-org dismiss records `DAT_00516f40`.** They are allocated by `004ab480` and written by
   `004aae70` before the Armory opens.
5. **Date to year index.** This comes from `FUN_004704a0(g_CurrentTurn)` and drives availability.

## Oracle asks

None needed for sizing. Things that could become asks later, if the decomp does not settle them in
full pins:
- the meaning of toggles `0xb` and `0x1e`–`0x20`;
- whether the mid-battle view lists the same orgs as the campaign view.

The oracle has never finished a campaign battle, so the between-battles Armory has no capture. Only
the mid-battle captures 46 and 47 exist.
