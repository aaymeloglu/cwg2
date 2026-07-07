# Cluster lane — first-cut subsystem worklist (Task 9)

The worklist every Phase 2 lane (Tasks 10–18) starts from. Each later lane
grabs its section, greps the cited anchors, and names functions. Addresses and
paraphrase only; no decompiled bodies. **Lane→task numbers below follow the
Phase 2 task list in the plan exactly** (Task 10 loader; Task 11 render & sprite;
Task 12 ui; Task 13 state; Task 14 combat; Task 15 ai; Task 16 audio/video/input;
Task 17 PRNG + CRT; Task 18 campaign & save).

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
| 86 named source modules | `00402050`–`004dde95` | 2140 | classified below; the last module Pc_games.c ends at its final function `004dde50` |
| import thunks + statically-linked CRT | `004dde96`–`004e9540` | 244 | `crt` / `thunk`, low priority |

So **~2140 of 2403 (89%) get a first-cut subsystem tag from the module map**;
19 need a look; 244 are C-runtime/import-stub noise the game lanes can ignore.
The game/runtime split is a **real address, not a round number**: the first
import thunk is `004dde96` (`GetOpenFileNameA`), immediately after Pc_games.c's
last function `004dde50`. The thunk block runs `004dde96`–`004dded2`, then the
statically-linked MSVC CRT begins interleaving at `__fsopen` `004ddf50` and
dominates from there. Everything at/after `004dde96` is the low-priority tail.

## Cluster summary (owning lane ← Task)

Sizes are the bucketed function counts; treat as ±20% (module boundaries are
inferred from assert addresses, not a real symbol table).

| tag | est funcs | owning lane (Task) | primary modules (funcs) |
|---|---|---|---|
| `ui` | ~576 | Task 12 (ui) | pc_weap(83), scendlg(50), Pc_gener(38), PC_BBAR1(38), PC_UNIT1(37), orgdlg(34), Pc_choice(30), ui.c(29), unitbox(29), DIALOG(27), Dg_corp(26), editdlg(25), leadfind(11) + 14 smaller |
| `combat` | ~295 | Task 14 (combat) | drlform(93), Combat.c(61), combatrl(55), FORMULA(44), drllos(20), drlcmbt(19), terrmod(3) |
| `ai` | ~276 | Task 15 (ai) | newai(78), Aibrain(45), pattern(42), drlaibrn(35), Ai.c(31), drlai(23), AUTOMOVE(15), pattsupp(7) |
| `state` | ~227 | Task 13 (state) | drlmove(33), Pc_battl(32), newterr(27), PROCMAIN(26), drlsupp(25), PLAY06(23), PLAY02(22), PLAY09(18) + 4 smaller |
| `render` | ~182 | Task 11 (render & sprite) | DISPLAY(53), GRAPHICS(39), drlgraph(27), PC_MAINW(22), drldisp(20), PALETTE(9), TEXT(9), drlinit(3) |
| `input` | ~130 | Task 16 (audio/video/input) | unitsel(66), CSPMOUS1(39), MOUSEMSG(15), mainclik(10) |
| `net` | ~121 | **none — assignment pending** (see [net](#net--no-phase-2-lane--assignment-pending)) | patconn(34), Modem03(29), Modem02(26), Network(22), Modem01(10) |
| `loader` | ~96 | Task 10 (loader) | database(51), LOADINFO(22), Parse(14), FILES(9) |
| `util` | ~65 | **no dedicated lane** — absorbed by callers (see [util](#util--no-dedicated-phase-2-lane)) | SUPPORT(65) |
| `audio` | ~42 | Task 16 (audio/video/input) | Sound(42) |
| `campaign` | ~39 | Task 18 (campaign & save) | newscen(27), Campaign(12) |
| `main` | ~37 | Task 8 (done) | INITEXIT(23), GBCW(14) |
| `save` | ~33 | Task 18 (campaign & save) | SCENARIO(26), Saveload(7) |
| `video` | ~13 | Task 16 (audio/video/input) | Dg_smack(13) |
| `sprite` | ~8 | Task 11 (render & sprite) | unitdisp(5), ANIM(3) |

Tags sum to 2140 (the module-region total). `sprite` looks tiny because
per-sprite `.lbm` decode is done by a shared helper called from ~40 `ui`/`render`
modules (every `*.lbm` string below). The sprite half of Task 11's job is to
find that shared decoder + the animation driver, not a big contiguous module —
see the [render vs sprite boundary](#boundary-notes-honest-ambiguity).

---

## Per-subsystem worklists (in Phase 2 task order)

Seed address = module start (grep `re/export/decomp/<addr>_*.c`). "Anchors" =
what to grep in `strings.txt`/`imports.txt` to expand the cluster.

### Task 10 — loader lane (`loader`)

The real file I/O is statically-linked CRT (`__fsopen`/`_fread` at `004ddf50`+),
so **cluster by data-file strings, not by `CreateFileA`** (only 5 Win32
file-API callers exist, all CRT-internal). Cross-reference `docs/formats/`:

| module | seed | reads (format doc) | anchor strings |
|---|---|---|---|
| database.c | `004aa7d0` | in-memory roster DB | asserts `gUnitDataTable[...]`, `gUnitTypeTable[...]`, `num_of_weapons_in_db` |
| LOADINFO.C | `0049f660` | scenario load progress | `draw_pct_loaded_hash`, `DONE_LOADING_FILE_PACKET` |
| Parse.c | `0047f660` | `data.dat` ([data-dat.md](../../docs/formats/data-dat.md)), campaign INI | `[campaign]`, `Data file must begin with [Campaign] section`, `NumOfCampaigns` |
| FILES.C | `0049a460` | generic file helpers | `D:\gbcw\GAME\FILES.C` |

The scenario file-set manifest loader is **`00405080`** (newscen.c
`loader_ReadNscScenario`): it reads the `.NSC` and dispatches per-format parsers
for the documented roster/map formats — [org.md](../../docs/formats/org.md)
[udt.md](../../docs/formats/udt.md) [ldr.md](../../docs/formats/ldr.md)
[mhx.md](../../docs/formats/mhx.md). (Corrected in Task 10 — see
[loader.md](loader.md). This paragraph originally named `004d53f0`, which
builds the same `%s.org/.udt/.ldr/.mhx/.ovw/.saf/.sav/.cps` names only to
`DeleteFileA` them — it is the working-file *cleanup*, now
`loader_DeleteScenarioFiles`, not a loader.) `SCENARIO.C` (`0041e500`
"Loading scenario") is the caller. `aiprefs.txt` parsed at `0043c430`,
`civilwar.ini` at `00486b50`. **Loader/ui boundary:** the *dialog* that picks a
file is ui; the function that *parses the bytes* is loader — split at the
`fopen`.

### Task 11 — render & sprite lane (`render`, `sprite`)

One lane, one fragment (`render.tsv`), two tags.

#### render (`render`)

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

#### sprite (`sprite`)

| module | seed | role |
|---|---|---|
| unitdisp.c | `004d8c30` | per-unit sprite draw (`N%d.lbm`,`S%d.lbm` direction sprites) |
| ANIM.C | `004c5690` | animation driver |

**Primary sprite task = find the shared `.lbm`/PCX decoder** (called from every
module that references a `*.lbm` string — grep `strings.txt` for `.lbm`, ~90
hits across ui/render). It is likely one function in the render/support region;
promote and name it, then the many `load_<x>.lbm` call sites collapse to it.
See [boundary notes](#boundary-notes-honest-ambiguity).

### Task 12 — ui lane (`ui`, largest lane ~576)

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
leader by ID or by name via a radio toggle + edit field), so it is `ui`. Its
inferred span (`00418280`–`0041980f`) also swallows the overview wndproc
`00419110` (the ui handoff below), the `overview.lbm`/`novrview.lbm` loader at
`004196f0`, and `main_CheckDisplayMode` `00419770` (already tagged `main` in
skeleton.tsv) — all ui/main, so the whole-span → ui estimate holds.

Two module names in strings.txt carry no assert refs and are folded into the
neighbor span the lane will already open: **PC_UNIT2.C** into the PC_UNIT1.C
span (`00478950`+) and **PC_BBAR2.C** into the PC_BBAR1.C span (`004bad20`+);
`mapdlg.c` likewise near editdlg. Verify their true start addrs when reached.

**Inherits the three deferred wndprocs from Task 8** (name these first):
`00419110` OverviewWindowClass, `004613d0` ChatWindowClass, `004317e0`
DRLOverviewWindowClass. **Editor sub-cluster** (PLAYEDIT.C, editdlg.c, mapdlg.c)
folded here rather than a separate tag — flag if it grows.

### Task 13 — state lane (`state`)

Turn/phase/unit-state logic reached from the main loop.
**Pull thread from Task 8:** `main_IdleTick` (`004d2e70`) → `net_IdleNetPump (004581f0)`,
`input_EdgeScrollTick (004d2eb0)`, `FUN_004480c0`, `ai_ProcessTurn (004c0a20)`, `input_ProcessCommandQueue (0044bd20)`.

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

The 19-function head report module (`00401000`+, see
[Unclassified](#unclassified--low-priority)) is this lane's to claim/confirm.

### Task 14 — combat lane (`combat`)

The cleanest cluster: `D:\gbcw\Game\Combat.c` + siblings, all around the
`CR_*` combat-rule enum and the `do_the_combat` dispatcher.

| module | seed | role | anchor |
|---|---|---|---|
| Combat.c | `004205c0` | attack/retreat resolution | `do_the_combat`, `can_we_attack_this_hex`, `get_retreat_hex`, `Unknow combat rule #%d` |
| combatrl.c | `00492130` | combat-rule state machine | `CR_ATTACKER_CALC_HTHCF`, `CR_*_UPDATE_UNIT_MORALE` at `00422210`/`00492130` |
| drlform.c | `00461ed0` | DRL fire-power recompute module, parallel to FORMULA.C (93 funcs, biggest) — **not** "formations"; disproved in Task 14, see [combat.md](combat.md) | `DRL_f_fire_power_*`,`Weapon Pwr = %d` (the `HM_*` history-modifier strings live in a neighboring module) |
| FORMULA.C | `004c5e40` | combat math (44 funcs) | `Weapon Pwr`, `HTHCF` |
| drllos.c | `00433440` | line of sight | `D:\Gbcw\Game\drllos.c` |
| drlcmbt.c | `0048a330` | combat display glue | `Attacking Unit Num` |
| terrmod.c | `004b4f40` | terrain combat modifiers | `terrmod=` |

Struct anchor: `s_unit_data[...]`, `g_attacking_unit_num`, `hex_being_attacked`
(< 5050 = the 100×row+col hex id space, matches [mhx.md](../../docs/formats/mhx.md)).
Combat rolls call the game `_rand` (`00486aa0`, see Task 17) — its callers
include Combat.c `004231c0`/`00423af0` and combatrl.c `00492e90`/`00493a80`.

### Task 15 — ai lane (`ai`)

| module | seed | role | anchor |
|---|---|---|---|
| newai.c | `00435660` | strategy selection (78 funcs) | `Calculate Global Strategy`, `AI Strategy will be Attack/Defend`, `gGlobalStrategy[side]` |
| Aibrain.c | `00486fb0` | tactical AI | `D:\gbcw\Game\Aibrain.c` |
| pattern.c | `0040c920` | movement/attack patterns (42) | `D:\Gbcw\Game\pattern.c` |
| drlaibrn.c | `004a6e70` | DRL AI brain | — |
| Ai.c | `004c0ab0` | AI glue (contains `ai_ProcessTurn (004c0a20)` reached from IdleTick, and `ai_DebugLog (004c28f0)` end-of-game hook) | — |
| drlai.c | `004757d0` | DRL AI | — |
| AUTOMOVE.C | `004820f0` | auto-move execution | `D:\gbcw\GAME\AUTOMOVE.C` |
| pattsupp.c | `00499d50` | pattern support | — |

Config: `aiprefs.txt` at `0043c430`. Enemy-eval anchors: `EnemyUnit`,
`s_unit_data[EnemyUnit].unit_type == UNIT_TYPE_ARTILLERY`.

### Task 16 — audio, video & input lane (`audio`, `video`, `input`)

One lane, one fragment (`av.tsv`), three tags — all thin API-wrapping layers.

#### audio (`audio`)

| module | seed | anchor |
|---|---|---|
| Sound.c | `004af1a0` | `MSS32`/`_AIL_*` imports at `004af260`+; `intro.wav`,`scrl*.wav`,`camp*.wav` |

`_SmackSoundUseMSS` at `004af260` ties audio to the Smacker path.

#### video (`video`)

| module | seed | anchor |
|---|---|---|
| Dg_smack.c | `00403650` | `SMACKW32`/`_Smack*` at `00403d50`,`00404390`,`00403aa0`; `intro1.smk`/`intro2.smk` (played by `main_RunIntro` `004311d0`), `winu.smk`/`loseu.smk` |

Also inherits the `LAB_00404510` SmackerWinClass wndproc (Task 8 gap — needs
Ghidra force-promotion, see [Known gap](#known-gap-inherited-from-task-8-uivideo-lanes-must-resolve)).

#### input (`input`)

| module | seed | role |
|---|---|---|
| unitsel.c | `0044a790` | unit selection / click routing (66 funcs) |
| CSPMOUS1.C | `0044e3d0` | mouse cursor + hit regions (`SetCapture`,`load_mouse_cursor_areas`) |
| MOUSEMSG.C | `0042a150` | mouse-message dispatch |
| mainclik.c | `004161e0` | main-window click handling |

Anchors: `GetAsyncKeyState` callers `0047d650 0047e270 004bc930 004bde40`;
`SetCursor`/`LoadCursorA` caller set; `mouse.clk` at `0047f590`,
`mouse01/02.lbm` at `0044f3f0`. Keyboard routing also runs through
`main_MainWindowProc` WM_KEYDOWN (`0045eae0`, Task 8).

### Task 17 — PRNG + CRT triage lane (`rng`, `crt`, `thunk`)

**Two `_rand` copies exist in `re/functions.txt`** — resolve which the game
logic calls:

| addr | where | assessment |
|---|---|---|
| `00486aa0` | inside the SUPPORT.C span (`00483c90`–`00486fb0`, tagged `util`) | **likely the game-linked copy** — `callgraph.txt` shows game callers Combat.c `004231c0`/`00423af0`, Campaign.c `00459100`/`00459590`, combatrl.c `00492e90`/`00493a80`, FORMULA.C `004c78a0`/`004c7b10`, and more |
| `004df000` | CRT tail | statically-linked MSVC `rand` copy; check for callers vs. dead |

Task 17 Step 1: diff the two decomps for the MSVC LCG constants
(`0x343fd`, `0x269ec3`, `>>0x10 & 0x7fff`), confirm `00486aa0` is the live one,
find seeding (`_srand`/`GetTickCount`/`time` callers). (Corrected in Task 17 —
see [rng.md](rng.md): BOTH copies proved live, tagged `rng`; seeding of both
mapped.) Then the CRT sweep: the
~146 non-`FUN_` names ≥ `004dc000` (import thunks → `thunk`, statically-linked
CRT like `_atoi`/`__fsopen`/`memcpy` → `crt`) get tag-only rows in `crt.tsv`.

### Task 18 — campaign & save lane (`campaign`, `save`)

#### campaign (`campaign`)

| module | seed | anchor |
|---|---|---|
| newscen.c | `00405080` | `campaign_name=`, `campaigngame=` |
| Campaign.c | `00459100` | `D:\gbcw\Game\Campaign.c`, `Setting up for next campaign`, `camp%04d.sav` |

Loader handoffs: `.CMP`/`.BTL`/`.MRT` ([cmp.md](../../docs/formats/cmp.md)
[btl.md](../../docs/formats/btl.md) [mrt.md](../../docs/formats/mrt.md));
`deantest.btl` referenced at `004a6590`/`004a6810`; `loadsave.mrt`/`default.mrt`
at `004d7ba0`.

#### save (`save`)

| module | seed | anchor |
|---|---|---|
| SCENARIO.C | `0041e200` | `Loading scenario (%s)`, `Saving saved game (%s)`, `Save Game` |
| Saveload.c | `0049e1e0` | `D:\gbcw\Game\Saveload.c` — reads [sav.md](../../docs/formats/sav.md) (`.sav`/`.saf`/`.cps`) |

`GetSaveFileNameA`/`GetOpenFileNameA` both at `00420050` (DG_FILE.C, ui — the
chooser dialog; the byte serializer is here in save).

---

## Unowned clusters (no Phase 2 lane — flagged to planning) (closed by Task 18.5)

**Closed by Task 18.5 (user-approved 2026-07-06) — see [net.md](net.md):**
both clusters below are now owned; every unclaimed function in their spans
carries a tag-only row, the determinism-relevant machinery (command-record
transport, msg-0x2b seed handshake, packet pump, debug logs) is named, and
SUPPORT.C got four helper names (`util_AssertFail` etc.). DirectPlay/modem
protocol internals remain deliberately unmapped (Stage 3 closes coverage,
not the protocol).

### `net` — no Phase 2 lane / assignment pending (closed by Task 18.5)

New `net` tag (see the DB README vocabulary note). ~121 functions, DPLAYX +
serial-modem multiplayer. **No Phase 2 task in the plan owns it** — Tasks 10–18
have no networking lane. It needs a planning decision (fold into the Task 18
campaign/save lane, or add a dedicated lane). Recorded here so it is not
silently absorbed into `save` just because it writes `modm%04d.sav`.

| module | seed | anchor |
|---|---|---|
| Network.c | `004023d0` | DPLAYX `Ordinal_1` at `00403230`; `CWG2 Player`, `Host/Client player created`, `Undocumented DPlay Error` |
| Modem01/02/03.c | `004a1550`/`0047d490`/`00456930` | `Modem`, `Modem game saved during invalid phase`, `In send/get saved game`, `modm%04d.sav` |
| patconn.c | `004a1a80` | connection state machine (34 funcs) |

Overlap: `chatWind.c` (`ui`, `00461830`) is the multiplayer chat window —
net-adjacent but dialog-driven, kept in `ui`.

### `util` — no dedicated Phase 2 lane

`SUPPORT.C` (`00483c90`, ~65 funcs) is a general helper module (string/list/math
utilities, `civilwar.ini` loader `00486b50`, the end-of-game hooks
`FUN_004859c0`/`FUN_00427990`, and the live `_rand` at `00486aa0`). (Corrected
in Task 17 — see [rng.md](rng.md): BOTH `_rand` copies are live.) No Task
10–18 lane is dedicated to it; these helpers get named opportunistically by
whichever lane reaches them (Task 17 claims the `_rand`), or stay `util`-tagged.
Not a blocker — flagged so it is not mistaken for an omission.

---

## Boundary notes (honest ambiguity)

- **render vs sprite** (both in Task 11). render = the compositor and full-screen
  `.lbm` backgrounds (DISPLAY/GRAPHICS/PALETTE/drlgraph/drldisp/TEXT). sprite =
  the reusable per-image decoder + animation (unitdisp/ANIM + the shared `.lbm`
  loader). They share the WinG DIB target. **Rule for lanes:** if a function
  decodes/blits *one named asset*, it's sprite; if it owns the *frame*
  (offscreen buffer, palette, page flip), it's render. The shared `.lbm`
  decoder is the seam — sprite names it, render calls it.
- **loader vs ui.** File *chooser* dialogs (DG_FILE `00420050`, `GetOpenFileNameA`)
  are ui; byte *parsers* are loader. `pc_load_save.c` straddles both — split at
  `fopen`. (The `.NSC` byte parser is `00405080`; `004d53f0` in this range is the
  working-file cleanup `loader_DeleteScenarioFiles`, not a loader — see
  [loader.md](loader.md).)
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
  `campaign`; **the state lane (Task 13) should claim and confirm it.** Seed
  `00401c40` (the 891-byte report formatter).
- **CRT/thunk tail `004dde96`–`004e9540` (244 funcs).** Import jump-thunks
  (`004dde96`–`004dded2`: `GetOpenFileNameA`, WinG/DPlay stubs → `thunk`) and
  statically-linked MSVC CRT (`_rand`,`_atoi`,`__fsopen`,`memcpy`,`entry` →
  `crt`). Ghidra already names most. **Not game logic; lanes ignore unless an
  anchor points in** (Task 17 traces the CRT `_rand` at `004df000`).
- **Modules with no assert refs** (folded into a neighbor's range, verify start
  addr when the lane opens them): PC_UNIT2.C, PC_BBAR2.C, mapdlg.c.

## `unknown` clusters — none

**No large `FUN_` cluster resisted classification.** The source-file module map
absorbed all 2140 mid-region functions (`00402050`–`004dde95`): every one falls
inside a named `D:\gbcw\Game\<MODULE>.C` span, so each gets a first-cut tag from
its module. The only two unlabeled groups are already accounted for above and are
not "resistant clusters" but structurally identified regions: the 19-function
head report module (strings identify it; state lane to confirm) and the 244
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
- `LAB_00404510` (SmackerWinClass) → **video lane (Task 16)**.

**Action:** the ui (Task 12) / video (Task 16) lanes must either force-promote
these to functions in Ghidra (disassemble-at-address, then re-run the export) or
explicitly exclude them. Until then ~14 real wndprocs are outside the
annotatable set.

**RESOLVED in Stage 4 (Tasks 5–6):** all of these wndprocs were force-promoted
to functions and named on evidence (`re/notes/ui.md` registration tables;
`re/functions-promoted.txt`, guarded by a strict-coverage CI gate). They remain
absent from the pristine `re/functions.txt` by design.
