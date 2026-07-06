# Cluster lane — first-cut subsystem worklist (Task 9)

The worklist every Phase 2 lane (Tasks 10–18) starts from. Each later lane
grabs its section, greps the cited anchors, and names functions. Addresses and
paraphrase only; no decompiled bodies.

## How this was built

Three signals, strongest first:

1. **Source-file paths (dominant signal).** `Cwg2.exe` ships with debug
   `assert()` macros that embed the original `D:\gbcw\Game\<MODULE>.C` path as
   `__FILE__`. `strings.txt` therefore hands us the **original 86-module source
   layout** with, per module, the list of functions that contain an assert
   (3rd column). Modules occupy contiguous address ranges, so bucketing
   `functions.txt` by consecutive module-start addresses estimates each
   module's full function count (asserts only mark a subset). This is the spine
   of the clustering — subsystem = which source file a function lives in.
2. **Import families** (`imports.txt` 3rd column) — confirms render/audio/video/
   net/ui boundaries against the module map.
3. **Assert/format strings** — expose struct and table names
   (`gUnitDataTable`, `gUnitTypeTable`, `gTerrFX`, `campaign_battle_info`,
   `num_of_weapons_in_db`) and the combat-rule enum (`CR_ATTACKER_*`), giving
   loader/combat/ai lanes concrete grep targets.

**Address universe (2403 functions in `functions.txt`):**

| region | addr range | count | disposition |
|---|---|---|---|
| head / report module | `00401000`–`0040204f` | 19 | game code, source path stripped (see [Unclassified](#unclassified--low-priority)) |
| 86 named source modules | `00402050`–`0045dfff`… | 2155 | classified below |
| import thunks + statically-linked CRT | `004de000`–`004e9540` | 229 | `crt` / `thunk`, low priority |

So **~2155 of 2403 (90%) get a first-cut subsystem tag from the module map**;
19 need a look; 229 are C-runtime/import-stub noise the game lanes can ignore.

## Cluster summary (owning lane ← Task)

Sizes are the bucketed function counts; treat as ±20% (module boundaries are
inferred from assert addresses, not a real symbol table).

| tag | est funcs | owning lane (Task) | primary modules (funcs) |
|---|---|---|---|
| `ui` | ~591 | ui (13) | pc_weap(83), scendlg(50), Pc_gener(38), PC_BBAR1(38), PC_UNIT1(37), orgdlg(34), Pc_choice(30), ui.c(29), unitbox(29), DIALOG(27), Dg_corp(26), editdlg(25), leadfind(11) + 14 smaller |
| `combat` | ~295 | combat (16) | drlform(93), Combat.c(61), combatrl(55), FORMULA(44), drllos(20), drlcmbt(19), terrmod(3) |
| `ai` | ~276 | ai (17) | newai(78), Aibrain(45), pattern(42), drlaibrn(35), Ai.c(31), drlai(23), AUTOMOVE(15), pattsupp(7) |
| `state` | ~227 | state (15) | drlmove(33), Pc_battl(32), newterr(27), PROCMAIN(26), drlsupp(25), PLAY06(23), PLAY02(22), PLAY09(18) + 4 smaller |
| `render` | ~182 | render (11) | DISPLAY(53), GRAPHICS(39), drlgraph(27), PC_MAINW(22), drldisp(20), PALETTE(9), TEXT(9), drlinit(3) |
| `input` | ~130 | input (14) | unitsel(66), CSPMOUS1(39), MOUSEMSG(15), mainclik(10) |
| `net` | ~121 | *(see vocab note; slots into campaign/save or its own lane)* | patconn(34), Modem03(29), Modem02(26), Network(22), Modem01(10) |
| `loader` | ~96 | loader (10) | database(51), LOADINFO(22), Parse(14), FILES(9) |
| `util` | ~65 | util | SUPPORT(65) |
| `audio` | ~42 | audio | Sound(42) |
| `campaign` | ~39 | campaign | newscen(27), Campaign(12) |
| `main` | ~37 | main (done Task 8) | INITEXIT(23), GBCW(14) |
| `save` | ~33 | save | SCENARIO(26), Saveload(7) |
| `video` | ~13 | video | Dg_smack(13) |
| `sprite` | ~8 | sprite (12) | unitdisp(5), ANIM(3) |

`sprite` looks tiny because per-sprite `.lbm` decode is done by a shared helper
called from ~40 `ui`/`render` modules (every `*.lbm` string above). The sprite
lane's real job is to find that shared decoder + the animation driver, not a
big contiguous module — see the [render vs sprite boundary](#boundary-notes).

---

## Per-subsystem worklists

Seed address = module start (grep `re/export/decomp/<addr>_*.c`). "Anchors" =
what to grep in `strings.txt`/`imports.txt` to expand the cluster.

### loader — Task 10 (owns loader)

The real file I/O is statically-linked CRT (`__fsopen`/`_fread` at `004ddf50`+),
so **cluster by data-file strings, not by `CreateFileA`** (only 5 Win32
file-API callers exist, all CRT-internal). Cross-reference `docs/formats/`:

| module | seed | reads (format doc) | anchor strings |
|---|---|---|---|
| database.c | `004aa7d0` | in-memory roster DB | asserts `gUnitDataTable[...]`, `gUnitTypeTable[...]`, `num_of_weapons_in_db` |
| LOADINFO.C | `0049f660` | scenario load progress | `draw_pct_loaded_hash`, `DONE_LOADING_FILE_PACKET` |
| Parse.c | `0047f660` | `data.dat` ([data-dat.md](../../docs/formats/data-dat.md)), campaign INI | `[campaign]`, `Data file must begin with [Campaign] section`, `NumOfCampaigns` |
| FILES.C | `0049a460` | generic file helpers | `D:\gbcw\GAME\FILES.C` |

Scenario file-set loader (builds `%s.org/.udt/.ldr/.mhx/.ovw/.saf/.sav/.cps`
names) lives at **`004d53f0`** (pc_load_save.c range — tagged `ui`, but this is
the loader entry that pulls the documented roster/map formats:
[org.md](../../docs/formats/org.md) [udt.md](../../docs/formats/udt.md)
[ldr.md](../../docs/formats/ldr.md) [mhx.md](../../docs/formats/mhx.md)
[ovw.md](../../docs/formats/ovw.md)). `SCENARIO.C` (`0041e500`
"Loading scenario") is the caller. `aiprefs.txt` parsed at `0043c430`,
`civilwar.ini` at `00486b50`. **Loader/ui boundary:** the *dialog* that picks a
file is ui; the function that *parses the bytes* is loader — split at the
`fopen`.

### render — Task 11

| module | seed | role | anchor |
|---|---|---|---|
| DISPLAY.C | `00451ea0` | main compositor | 18 asserts, largest render module |
| GRAPHICS.C | `004b28d0` | WinG DIB setup | `WinGCreateDC`/`WinGCreateBitmap`/`WinGRecommendDIBFormat` at `004b28d0`,`004b29b0` |
| PALETTE.C | `00483610` | palette / `WinGSetDIBColorTable` | import `WinGSetDIBColorTable` |
| drlgraph.c | `00441cc0` | terrain/hex tile blit | `hex%d.lbm`,`half%d.lbm`,`mask*.lbm` |
| drldisp.c | `004b72f0` | unit-layer display | — |
| PC_MAINW.C | `0045f090` | map-window paint (`main_MainWindowProc` WM_PAINT → `FUN_0045f080`) | see skeleton |
| TEXT.C | `004d5cb0` | font blitting | `font5.lbm`,`fonts.lbm` at `0049fa20` |
| drlinit.c | `004a1320` | graphics init | `mainscrn.lbm` |

WinG blit primitives (`WinGBitBlt`/`WinGStretchBlt`) at `004839f0`/`00483a20`/
`00403aa0` — the low-level offscreen→screen path (SUPPORT/Dg_smack region).

### sprite — Task 12

| module | seed | role |
|---|---|---|
| unitdisp.c | `004d8c30` | per-unit sprite draw (`N%d.lbm`,`S%d.lbm` direction sprites) |
| ANIM.C | `004c5690` | animation driver |

**Primary sprite task = find the shared `.lbm`/PCX decoder** (called from every
module that references a `*.lbm` string — grep `strings.txt` for `.lbm`, ~90
hits across ui/render). It is likely one function in the render/support region;
promote and name it, then the many `load_<x>.lbm` call sites collapse to it.
See [boundary notes](#boundary-notes).

### ui — Task 13 (largest lane, ~591)

Dialog/window modules. All heavy `GetDlgItem`/`SendDlgItemMessageA` users.
Seeds (start addr): pc_weap `004cb650`, scendlg `0046f340`, Pc_gener `0042c8b0`,
PC_BBAR1 `004bad20`, PC_UNIT1 `00478950`, orgdlg `0046c560`, Pc_choice
`00459b30`, ui.c `00448210`, unitbox `0049a820`, DIALOG.C `004b55a0`, Dg_corp
`004b1320`, editdlg `004da5d0`, Pc_games `004dcee0`, Pc_box `0047c010`, drlovr
`00431570`, pc_load_save `004d4240`, CSPUI `0043c740`, pooldlg `00432de0`,
chatWind `00461830`, PLAYEDIT `00402050`, WINDOWS `0041e050`, Pc_cmdtn
`004cb2e0`, leaddlg `0041d860`, leadfind `00418280`, toolbar `00446a40`,
PC_TURND `004c4c80`, DG_FILE `00420050`.

`leadfind.c` (`00418280`, ~11 funcs) is the **leader-find dialog** — its asserts
name dialog-control handles `RadIDHwnd`/`RadNameHwnd`/`EdtFFormHwnd` (search a
leader by ID or by name via a radio toggle + edit field), so it is `ui`, not
`state`. Its inferred span (`00418280`–`0041980f`) also swallows the overview
wndproc `00419110` (the ui handoff below), the `overview.lbm`/`novrview.lbm`
loader at `004196f0`, and `main_CheckDisplayMode` `00419770` (already tagged
`main` in skeleton.tsv) — all ui/main, so the whole-span → ui estimate holds.

**Inherits the three deferred wndprocs from Task 8** (name these first):
`00419110` OverviewWindowClass, `004613d0` ChatWindowClass, `004317e0`
DRLOverviewWindowClass. **Editor sub-cluster** (PLAYEDIT.C, editdlg.c, mapdlg.c)
folded here rather than a separate tag — flag if it grows.

### input — Task 14

| module | seed | role |
|---|---|---|
| unitsel.c | `0044a790` | unit selection / click routing (66 funcs) |
| CSPMOUS1.C | `0044e3d0` | mouse cursor + hit regions (`SetCapture`,`load_mouse_cursor_areas`) |
| MOUSEMSG.C | `0042a150` | mouse-message dispatch |
| mainclik.c | `004161e0` | main-window click handling |

Anchors: `GetAsyncKeyState` callers `0047d650 0047e270 004bc930 004bde40`;
`SetCursor`/`LoadCursorA` caller set; `mouse.clk` at `0047f590`,
`mouse01/02.lbm` at `0044f3f0`.

### state — Task 15

Turn/phase/unit-state logic reached from the main loop.
**Pull thread from Task 8:** `main_IdleTick` (`004d2e70`) → `FUN_004581f0`,
`FUN_004d2eb0`, `FUN_004480c0`, `FUN_004c0a20`, `FUN_0044bd20`.

| module | seed | role |
|---|---|---|
| PROCMAIN.C | `004d03b0` | per-frame processing (`004d2700`,`004d03b0`) |
| PHASECHG.C | `0043d060` | turn-phase transitions |
| PLAYMODE.C | `004b6cd0` | play-mode state |
| drlmove.c | `0045bd70` | unit movement execution |
| moveordr.c | `0044a3e0` | move-order queue |
| drlsupp.c | `004748d0` | supply state (`supply hexes`) |
| newterr.c | `00412950` | terrain/map model (`gTerrFX`, `terrmod=`) |
| vpoints.c | `0045bb90` | victory points |
| Pc_battl.c | `004d6810` | battle session state |
| PLAY02/06/09 | `0042b280`/`00446f80`/`00480630` | gameplay glue |

State-global starting list (from Task 8): `DAT_005e069c` (quit flag),
`DAT_004f2f54` (run gate), `DAT_004ede80` (scroll dir), `DAT_005f417c` (frame
HWND), `DAT_005f4ec4` (map HWND), `DAT_005e1750` (modeless dlg), `DAT_005f4e9c`
/`DAT_005f4158` (hInstance), `DAT_005f4d6c` (HACCEL), `DAT_005f44f0`,
`DAT_005f44d4`, `DAT_005e05dc`, `DAT_005f3e14`/`DAT_005f3e18`. Plus config
globals from asserts: `CurrentPlayer`, `NumOfUnitsOnBoard`, `gNumUnits`,
`NumOfCampaigns`, `current_battle_of_campaign`.

### combat — Task 16

The cleanest cluster: `D:\gbcw\Game\Combat.c` + siblings, all around the
`CR_*` combat-rule enum and the `do_the_combat` dispatcher.

| module | seed | role | anchor |
|---|---|---|---|
| Combat.c | `004205c0` | attack/retreat resolution | `do_the_combat`, `can_we_attack_this_hex`, `get_retreat_hex`, `Unknow combat rule #%d` |
| combatrl.c | `00492130` | combat-rule state machine | `CR_ATTACKER_CALC_HTHCF`, `CR_*_UPDATE_UNIT_MORALE` at `00422210`/`00492130` |
| drlform.c | `00461ed0` | formations + history modifiers (93 funcs, biggest) | `HM_ENEMY_RETREAT`,`HM_LEADER_DEATH_ENEMY`,`Weapon Pwr = %d` |
| FORMULA.C | `004c5e40` | combat math (44 funcs) | `Weapon Pwr`, `HTHCF` |
| drllos.c | `00433440` | line of sight | `D:\Gbcw\Game\drllos.c` |
| drlcmbt.c | `0048a330` | combat display glue | `Attacking Unit Num` |
| terrmod.c | `004b4f40` | terrain combat modifiers | `terrmod=` |

Struct anchor: `s_unit_data[...]`, `g_attacking_unit_num`, `hex_being_attacked`
(< 5050 = the 100×row+col hex id space, matches [mhx.md](../../docs/formats/mhx.md)).

### ai — Task 17

| module | seed | role | anchor |
|---|---|---|---|
| newai.c | `00435660` | strategy selection (78 funcs) | `Calculate Global Strategy`, `AI Strategy will be Attack/Defend`, `gGlobalStrategy[side]` |
| Aibrain.c | `00486fb0` | tactical AI | `D:\gbcw\Game\Aibrain.c` |
| pattern.c | `0040c920` | movement/attack patterns (42) | `D:\Gbcw\Game\pattern.c` |
| drlaibrn.c | `004a6e70` | DRL AI brain | — |
| Ai.c | `004c0ab0` | AI glue (contains `FUN_004c0a20` reached from IdleTick, and `FUN_004c28f0` end-of-game hook) | — |
| drlai.c | `004757d0` | DRL AI | — |
| AUTOMOVE.C | `004820f0` | auto-move execution | `D:\gbcw\GAME\AUTOMOVE.C` |
| pattsupp.c | `00499d50` | pattern support | — |

Config: `aiprefs.txt` at `0043c430`. Enemy-eval anchors: `EnemyUnit`,
`s_unit_data[EnemyUnit].unit_type == UNIT_TYPE_ARTILLERY`.

### campaign — Task 18 (campaign/save/audio/video/rng/util share this task)

| tag | module | seed | anchor |
|---|---|---|---|
| campaign | newscen.c | `00405080` | `campaign_name=`, `campaigngame=` |
| campaign | Campaign.c | `00459100` | `D:\gbcw\Game\Campaign.c`, `Setting up for next campaign`, `camp%04d.sav` |
| save | SCENARIO.C | `0041e200` | `Loading scenario (%s)`, `Saving saved game (%s)`, `Save Game` |
| save | Saveload.c | `0049e1e0` | `D:\gbcw\Game\Saveload.c` — reads [sav.md](../../docs/formats/sav.md) (`.sav`/`.saf`/`.cps`) |
| audio | Sound.c | `004af1a0` | `MSS32`/`_AIL_*` imports at `004af260`+; `intro.wav`,`scrl*.wav` |
| video | Dg_smack.c | `00403650` | `SMACKW32`/`_Smack*` at `00403d50`,`00404390`; `intro1.smk` (played by `main_RunIntro`) |
| util | SUPPORT.C | `00483c90` | broad helpers; `civilwar.ini` loader `00486b50`; end-of-game hooks `FUN_004859c0`/`FUN_00427990` |
| rng | *(no module)* | `004df000` `_rand` | statically-linked CRT `rand`; game RNG wrapper TBD — grep callers of `004df000` to find the game's roll helper |

`rng` currently has **no dedicated module**; the CRT `_rand` at `004df000` is
the only clear anchor. The rng "lane" is really: trace `_rand` callers and name
the game's die-roll wrapper (likely one function in FORMULA.C/combatrl.c).

### net — networking / modem multiplayer (vocabulary addition)

New `net` tag (see [vocab note](#vocabulary-change)). ~121 functions, DPLAYX +
serial-modem multiplayer. No Phase-2 lane is dedicated to it in the current
plan; it should be assigned (candidate: fold into the campaign/save Task 18, or
give it its own lane). Recorded here so it is not silently absorbed into `save`
just because it writes `modm%04d.sav`.

| module | seed | anchor |
|---|---|---|
| Network.c | `004023d0` | DPLAYX `Ordinal_1` at `00403230`; `CWG2 Player`, `Host/Client player created`, `Undocumented DPlay Error` |
| Modem01/02/03.c | `004a1550`/`0047d490`/`00456930` | `Modem`, `Modem game saved during invalid phase`, `In send/get saved game`, `modm%04d.sav` |
| patconn.c | `004a1a80` | connection state machine (34 funcs) |

Overlap: `chatWind.c` (`ui`, `00461830`) is the multiplayer chat window —
net-adjacent but dialog-driven, kept in `ui`.

---

## Boundary notes (honest ambiguity)

- **render vs sprite.** render = the compositor and full-screen `.lbm`
  backgrounds (DISPLAY/GRAPHICS/PALETTE/drlgraph/drldisp/TEXT). sprite = the
  reusable per-image decoder + animation (unitdisp/ANIM + the shared `.lbm`
  loader). They share the WinG DIB target. **Rule for lanes:** if a function
  decodes/blits *one named asset*, it's sprite; if it owns the *frame*
  (offscreen buffer, palette, page flip), it's render. The shared `.lbm`
  decoder is the seam — sprite names it, render calls it.
- **loader vs ui.** File *chooser* dialogs (DG_FILE `00420050`, `GetOpenFileNameA`)
  are ui; byte *parsers* are loader. `pc_load_save.c` straddles both — split at
  `fopen`/`004d53f0`.
- **state vs combat.** `s_unit_data`/`gUnitDataTable` mutation during an attack
  is combat; the same struct read/written during move/supply/phase-change is
  state. drlform.c (formations) leans combat; drlmove.c (movement) leans state.
- **ai vs state.** AUTOMOVE.C and pattern.c execute AI *decisions* through the
  same movement primitives the human uses (drlmove.c). AI = "what to do",
  state = "apply it". Expect cross-calls; tag by the *decision* owner.
- **net vs save.** Modem modules serialize game state to `modm%04d.sav`; that
  is transport, not the local save format — keep `net`.

## Unclassified / low priority

- **Head report module `00401000`–`0040204f` (19 funcs).** Source path stripped
  (no `__FILE__` assert). Strings show it is the **after-action / battle report
  writer**: `Confederate/Union Victory Points`, `Killed`/`Wounded`,
  `CONFEDERATE LOSSES`, `Battles Fought`, `Victory Level`, writes `%s%d.txt`;
  also loads `hospital.lbm`. Tentatively `state` (casualty/VP reporting) or
  `campaign`; **the state lane should claim and confirm it.** Seed `00401c40`
  (the 891-byte report formatter).
- **CRT/thunk tail `004de000`–`004e9540` (229 funcs).** Import jump-thunks
  (`004dde96`+: `GetOpenFileNameA`, WinG/DPlay stubs → `thunk`) and
  statically-linked MSVC CRT (`_rand`,`_atoi`,`__fsopen`,`memcpy`,`entry` →
  `crt`). Ghidra already names most. **Not game logic; lanes ignore unless an
  anchor points in** (e.g. rng traces `_rand` at `004df000`).
- **Modules with no assert refs** (folded into a neighbor's range, verify start
  addr when the lane opens them): PC_UNIT2.C, PC_BBAR2.C, mapdlg.c.

## `unknown` clusters — none

**No large `FUN_` cluster resisted classification.** The source-file module map
absorbed all 2155 mid-region functions (`00402050`–`004ddfff`): every one falls
inside a named `D:\gbcw\Game\<MODULE>.C` span, so each gets a first-cut tag from
its module. The only two unlabeled groups are already accounted for above and are
not "resistant clusters" but structurally identified regions: the 19-function
head report module (strings identify it; state lane to confirm) and the 229
CRT/thunk tail (Ghidra-named runtime, not game logic).

Consequently **the `unknown` tag starts Phase 2 empty.** It is reserved, not
retired: a lane uses it when it opens a module's functions and finds one that
does *not* belong to that module's subsystem (a mis-bucketed function near a
boundary, an inlined helper, or a genuine cross-cutting utility), pending
reassignment. If any lane's actual read contradicts a module→tag call here,
`unknown` is the parking tag until the boundary is re-drawn.

## Known gap inherited from Task 8 (ui/video lanes must resolve)

`main_RegisterWindowClasses` (`00419de0`) registers ~14 window classes whose
wndprocs are `LAB_` labels **absent from `functions.txt`** — Ghidra never
promoted them to functions, so they cannot be annotated as-is:

- Frame wndproc `LAB_004cfb20` (class "Civil War Generals II"), in the gap after
  `FUN_004cf890`.
- Child wndprocs: `LAB_00478500` (Unit1), `LAB_0044df70` (Unit2), `LAB_0042c5a0`
  (MessageBar), `LAB_004bac90` (ButtonBar1), `LAB_0048a080` (ButtonBar2),
  `LAB_004c3c10` (TurnDisplay), `LAB_004cabf0` (CommandTent), `LAB_0042c660`
  (GenericWindow ×2), `LAB_004d4580` (LoadSave), `LAB_0047c2b0` /
  `LAB_004b1910` (MsgBox), `LAB_00431240` (GameIntro).
- `LAB_00404510` (SmackerWinClass) → **video lane**.

**Action:** the ui/video lanes must either force-promote these to functions in
Ghidra (disassemble-at-address, then re-run the export) or explicitly exclude
them. Until then ~14 real wndprocs are outside the annotatable set.
