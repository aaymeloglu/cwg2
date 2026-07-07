# Resource lane — PE resource dump (dialogs, menus, strings, accelerators)

Ground-truth byte-level dump of the `Cwg2.exe` PE resource directory. This
**pins** the template→screen guesses that `ui.md` could only infer from module
neighborhoods. Produced by `re/scripts/dump_resources.py` (one-shot, not in CI;
raw output goes to the gitignored `re/export-resources/`). Control ids,
positions (in dialog units), and label text are constants/paraphrase — safe to
commit; no decompiled bodies, no art.

Inventory dumped from `gamefiles/WIN95/Cwg2.exe`:

| type | count | notes |
|---|---|---|
| RT_DIALOG | 52 | all classic **DLGTEMPLATE** (no DLGTEMPLATEEX — verified: no template starts 0x0001,0xFFFF) |
| RT_MENU | 4 | ids 102, 103, 106, 107 — two editor-toggle menu-bar pairs |
| RT_STRING | 39 bundles | ~600 UI strings (ranks, report labels, prompts) |
| RT_ACCELERATOR | 1 | id 107, 57 entries |
| RT_BITMAP | 103 | inventory only |
| RT_GROUP_ICON / RT_ICON | 1 / 2 | inventory only |
| RT_VERSION | 1 | inventory only |

Every one of `ui.md`'s 19 registration-table template ids
(0x67 0x76 0x7c 0x7e 0x7f 0x82 0x83 0x8d 0x94 0x95 0x96 0x9b 0x9c 0x9e 0xa1 0xb8
0xbe 0xc3 0xc4) is present in the dump. All dialogs use the same font
(**MS Sans Serif 8pt**), so one dialog-unit basis applies everywhere (see
"Dialog-unit conversion" below).

## Dialog template → screen (registration table, PINNED)

Reconciliation of `ui.md`'s "proc-module → screen guess" column against the real
resource title. **CONFIRMED** = guess matched; **CORRECTED** = the resource
title contradicts the guess. Template id is the 2nd argument to
`DialogBoxParamA`/`CreateDialogParamA` (the resource id).

| template | ui.md guess | pinned title (resource) | verdict |
|---|---|---|---|
| 0x67 (103) | command tent | **About Civil War Generals II** | CORRECTED — About box (OK button + copyright statics). "Command tent" is a custom-drawn window (dialog 0x80 "Command Tent", 0 controls), not this template. The `0x66`/`0x67` in state.md is a *menu-bar* swap (resources 102/103), unrelated to this dialog template id. |
| 0x76 (118) | terrain-mod (DIALOG.C) | **Edit Terrain Modifiers** | CONFIRMED |
| 0x7c (124) | parameterized prompt | **Name Change** | CONFIRMED (a rename prompt: "Enter new name:" + Confirm/Cancel) |
| 0x7e (126) | startup "hModeless" splash | **(untitled title/splash)** — "CIVIL WAR GENERALS II / Sierra On-Line, Inc. / Copyright (c) 1997" + bitmap `#105` | CONFIRMED — this is the **title/splash** screen. Directly Stage-4 in-scope. |
| 0x7f (127) | DIALOG.C | **(untitled, 7 statics)** — text panel | pinned (info/status panel, no title, no buttons) |
| 0x82 (130) | network game setup | **Chat Mode** | CORRECTED (near guess) — multiplayer chat panel (Local/Remote Machine, Send Text, Exit Chat). MP = out of scope. |
| 0x83 (131) | pc_weap / load_save | **Game Speed Control** | CORRECTED — Scroll/Movement speed sliders (Confirm/Cancel) |
| 0x8d (141) | org editor | **Unit Organization** | CONFIRMED — army-org editor (Corps/Division/Brigade/Regiment lists, Union/Confederate radios, Leader/Move/Create/Delete/Place/Edit/Pool tools) |
| 0x94 (148) | ui.c / drlgraph | **Terrain** | CORRECTED — a tall (31×193 du) 26-button vertical terrain-type palette/toolbar |
| 0x95 (149) | choice/prompt | **Victory Points** | CORRECTED — VP editor (Confederate/Union points, Control/Uncontrolled radios) |
| 0x96 (150) | choice/prompt | **Map Label** | CORRECTED — map-label text prompt |
| 0x9b (155) | scenario dialog (scendlg.c) | **Scenario Setup** | CONFIRMED — scenario editor (First Player/Unit Size/Historical, First/Last Turn date combos, VP/Morale/Supply edits, Save/Load/New/Delete) |
| 0x9c (156) | LOADINFO / drlinit | **Map Size** | CORRECTED — Width/Height prompt (Confirm/Cancel) |
| 0x9e (158) | pc_load_save | **Add/Edit Brigade** | CORRECTED — unit editor (Unit/Weapon Type, Men/Supply/Health/Org/Quality/Exp, Create/Edit/Pool/Delete) |
| 0xa1 (161) | leader/unit find (leadfind.c) | **Create/Edit Leader** | CORRECTED — the **leader editor** (Leader Name, Rank/Branch combos, Confederate/Union side radios, Portrait scrollbar, Influence/Loyalty/Org/Health edits, ID#, Confirm). Matches `ui_LeaderEditDlg`'s control set exactly. |
| 0xb8 (184) | terrain-mod editor proc | **Select a Session** | CORRECTED — MP session picker (Host/Join, list + combo). MP = out of scope. |
| 0xbe (190) | save/load prompt | **Options** | CORRECTED — the **Options** screen (Beginner/Intermediate/Advanced, Full Visibility/LOS/LOF, time-limit radios 5/10/15/20/30 min/none, 2 scrollbars for speed). Directly Stage-4 in-scope. |
| 0xc3 (195) | unit-selection dialog | **(untitled)** — "Waiting for player to join..." + Cancel | CORRECTED — MP wait dialog. MP = out of scope. |
| 0xc4 (196) | unit-selection dialog | **Name Game** | CORRECTED — name-the-game prompt (Edit + OK/Cancel) |

**Score:** 5 confirmed (0x76, 0x7c, 0x7e, 0x8d, 0x9b), 13 corrected, 1 newly
pinned (0x7f had only a module tag, `DIALOG.C`, not a real screen guess). The
corrections mostly reflect that `ui.md`'s guesses came from the *opening proc's*
module, which is often a generic dispatcher (`state_ProcessMenuCommand`
004d03b0) that opens many unrelated dialogs — so module neighborhood was a weak
signal. The resource titles are authoritative.

## Stage-4 shell screens (in-scope) — pinned to templates

The Stage-4 spec's in-scope flow (title → main menu → new-scenario/campaign →
options → load/save → quit) maps to these resources. Several are **not** in
`ui.md`'s LAB_ registration table (their procs were promoted functions or opened
via non-`DialogBoxParamA` paths), so they are newly surfaced here:

| screen (spec) | template | title | key controls |
|---|---|---|---|
| Title / splash | 0x7e (126) | (untitled) | copyright static + bitmap `#105` |
| **Main menu** | **0x65 (101)** | **Game Start Dialog** | 6 buttons: Quit Program, Start a Campaign Game, Start A Modem Game, Start Hot Seat Game, Start Single Player Single Battle, Continue Saved Game |
| Scenario / single-battle select | 0x6c (108) | Battle Selection | Select/Cancel/Info buttons, side toggle (Confederates/Union), description edit |
| Campaign select | 0xba (186) | Campaign | Full/Short Description edits, campaign-file listbox, New/Load/Save/Delete Campaign, Current/Next Battle |
| Army-commander pick (campaign) | 0xb9 (185) | Army Commanders | Confederate/Union commander portraits (scrollbars) + name edits |
| Options | 0xbe (190) | Options | difficulty/visibility radios, time-limit radios, 2 speed scrollbars |
| Generic file open (load/save shell) | 0x99 (153) | File List | Full File Name listbox, Short Description, Historical? Yes/No, Confirm/Cancel |
| Generic description prompt | 0x98 (152) | Description | multi-line edit + Confirm/Cancel |
| Select-item prompt | 0x9a (154) | Select Item | Scenario / Map / Units / Cancel |

**Lead for Task 17 (main menu):** the six `0x65` buttons *are* the top-level
menu. Their command wiring is in the "Game Start Dialog" proc (a promoted
function, not a LAB_ — trace which `ui_*` function loads template 0x65). The
in-scope Stage-4 buttons are Campaign, Hot Seat/Single Battle, Continue Saved,
Quit; Modem is MP (out of scope).

The **editor** floating toolbar 0x6a (106, "Floating Tool Bar": Place/Edit
Terrain, Place Unit, Reinforcements, Place Graphics, Place Terrain Modifiers,
Change Unit Formations) and the editor-only dialogs (0x76, 0x8d, 0x94, 0x95,
0x96, 0x9b, 0x9c, 0x9e, 0xa1) are the **out-of-scope editor suites** — noted here
so Stage-4 screens don't accidentally reproduce them.

## Full dialog inventory (all 52)

id (hex/dec) · title · control count:

101 0x65 Game Start Dialog (6) · 103 0x67 About Civil War Generals II (5) ·
104 0x68 About... (3) · 106 0x6a Floating Tool Bar (8) · 108 0x6c Battle
Selection (7) · 116 0x74 Database Filenames (12) · 117 0x75 Dialog (4) ·
118 0x76 Edit Terrain Modifiers (16) · 119 0x77 R.E. Lee: Civil War General (0) ·
120 0x78 Dialog (2) · 121 0x79 Dialog (2) · 122 0x7a Dialog (7) · 123 0x7b
Resupply Amount (8) · 124 0x7c Name Change (5) · 125 0x7d Modem Connection Screen
(23) · 126 0x7e (title/splash) (3) · 127 0x7f (info panel) (7) · 128 0x80 R.E.
Lee: Command Tent (0) · 129 0x81 Roster (2) · 130 0x82 Chat Mode (6) · 131 0x83
Game Speed Control (10) · 135 0x87 Warning (3) · 139 0x8b Add/Edit Unit (31) ·
141 0x8d Unit Organization (59) · 142 0x8e Create (4) · 143 0x8f Delete (4) ·
144 0x90 Rename (6) · 145 0x91 Move (6) · 146 0x92 New/Edit Leader (26) · 147
0x93 Select Leader (12) · 148 0x94 Terrain (26) · 149 0x95 Victory Points (10) ·
150 0x96 Map Label (4) · 152 0x98 Description (3) · 153 0x99 File List (9) · 154
0x9a Select Item (5) · 155 0x9b Scenario Setup (51) · 156 0x9c Map Size (6) · 157
0x9d Find Leader (9) · 158 0x9e Add/Edit Brigade (34) · 160 0xa0 Select Leader
(12) · 161 0xa1 Create/Edit Leader (26) · 162 0xa2 Replacement Pool (16) · 163
0xa3 Turn Selection (4) · 164 0xa4 Find Unit (9) · 184 0xb8 Select a Session (4) ·
185 0xb9 Army Commanders (12) · 186 0xba Campaign (28) · 187 0xbb Full
Description (3) · 190 0xbe Options (45) · 195 0xc3 (MP wait) (2) · 196 0xc4 Name
Game (3).

Note there are **two** leader-editor templates: 0x92 (146) "New/Edit Leader" and
0xa1 (161) "Create/Edit Leader" (near-identical control sets); and two "Select
Leader" (0x93/0xa0). These are variants used by different call sites (find vs.
org-editor context). `ui_FindLeaderDlg` (00418280) and `ui_FindUnitDlg`
(00418ae0) correspond to 0x9d "Find Leader" and 0xa4 "Find Unit", **not** 0xa1 —
another correction to `ui.md`'s 0xa1 guess.

## Menu bars (RT_MENU)

Four menu-bar resources, forming **two editor-toggle pairs** (the "no editor" /
"with editor" variants swapped by `state_ProcessMenuCommand`; ui.md/state.md
note the `0x66`↔`0x67` (=resource 102↔103) swap on command `0x9cb9`):

| id | family | Editor popup? | notes |
|---|---|---|---|
| 102 (0x66) | single-player | no | base in-game menu bar |
| 103 (0x67) | single-player | **yes** — Editor: Scenario Dialog (0x9cbc), Unit Organization Dialog (0x9cb6), Clear All Terrain Mods (0x9cc5) | editor-enabled variant; many items GRAYED |
| 106 | extended (Options-heavy) | no | adds an `&Options` popup (difficulty, music, resupply, time-limit submenus) |
| 107 | extended | **yes** — Editor: Scenario Dialog (0x9cbc), Campaign Dialog (0x9cbe, GRAYED), Unit Organization Dialog (0x9cb6), Clear All Terrain Mods (0x9cc5) | most complete menu bar; accelerator table 107 pairs with it |

**Command-id range confirmed:** every menu command id falls in
`0x9c41..0x9cf2` — exactly the `switch` range in `state_ProcessMenuCommand`
(004d03b0, state.md). Sample anchors: File→Exit `0x9c41` (40001), New `0x9c47`,
Save Game `0x9c45`, Load `0x9c46`, Options `0x9cd5`; Game Controls→End Turn
`0x9c96`, Undo `0x9cc3`; Editor→Scenario Dialog `0x9cbc`, Unit Org `0x9cb6`.
The editor-toggle command is `0x9cb9` (state.md). Help→About is `0x9c75`.

The common **File** popup (present in all four) is the shell-relevant one:
`&New` (0x9c47), `&Save Game` (0x9c45), `Save &As` (0x9ccf), `&Load Saved Game`
(0x9c46), `&Options` (0x9cd5, single-player family only), `&Exit` (0x9c41).

## Accelerators (RT_ACCELERATOR id 107)

57 entries, all `cmd` values in the menu-command range (they mirror the menu
shortcuts). Shell-relevant samples: Save As = Ctrl+A (`0x9ccf`, VK 0x41 +
FCONTROL), Next Unit = `+` (`0x9c77`, key 0x3d), Prev Unit = `-` (`0x9c78`, key
0x2d), End Turn = Ctrl+T, Center = C. The accelerators are gameplay-oriented;
Stage-4 shell menus need only the File-menu mnemonics.

## String tables (RT_STRING)

39 bundles (real id = `(bundle_id-1)*16 + index`). Content sampled:
- ids 1–6: officer ranks ("Brig. General", "Maj. General", "Colonel", "Lt.
  Colonel", "Major", "Captain") — feeds the leader-editor Rank combo.
- ids 96–103: unit-stat report labels ("Movement Points Remaining", "Unit's
  Firepower/Supply/Morale/Health/Organization", "Unit Type", "Toggle Unit
  Data").
- ids 115, 127, 67: menu/prompt text ("Exit the Game", "Exit this screen and
  continue", "Save Game").
The strings are mostly gameplay/report labels; the shell screens carry their
text inline in the dialog templates (buttons/statics above), so RT_STRING is a
secondary source for Stage 4. No compression; all Pascal-length UTF-16.

## Dialog-unit → pixel conversion

Every template declares `DS_SETFONT` with **MS Sans Serif, 8pt**. The Win32
rule (MS KB "How To Calculate Dialog Base Units with Non-System-Based Font"):

```
pixelsX = MulDiv(du_x, baseX, 4)
pixelsY = MulDiv(du_y, baseY, 8)
```

where `baseX` = average character width and `baseY` = character height of the
dialog font. For **MS Sans Serif 8pt at 96 DPI the standard bases are
baseX = 6, baseY = 13** (the widely-cited values from `GetTextMetrics` on that
font; a dialog measured with `MapDialogRect` reproduces them). So:

```
pixelsX = du_x * 6 / 4   (= du_x * 1.5)
pixelsY = du_y * 13 / 8  (≈ du_y * 1.625)
```

Sanity check: Options (0xbe) 280×263 du → 420×427 px; Scenario Setup (0x9b)
267×165 du → 400×268 px; main menu (0x65) — both fit a 640×480 shell. Since a
single font drives all templates, one basis (6/13) converts the whole UI.

**Port note (Tasks 10/11):** the FontAtlas that carves MS Sans Serif from the
game's font assets should expose its measured average-char-width / line-height;
feed those as `baseX`/`baseY` into the `MulDiv` conversion rather than
hard-coding 6/13, so a differently-rendered atlas stays pixel-faithful. 6/13 is
the reference to validate against.

## Reproduce

```bash
python3 -m venv /tmp/cwg2-re-venv
/tmp/cwg2-re-venv/bin/pip install pefile
/tmp/cwg2-re-venv/bin/python re/scripts/dump_resources.py \
    gamefiles/WIN95/Cwg2.exe re/export-resources
```

Output (gitignored) is one `.txt` per dialog/menu/string-bundle/accelerator plus
inventory stubs for bitmaps/icons/version.
