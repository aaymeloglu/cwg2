# Battlefield — oracle capture (Stage 5 ground truth)

Battle-screen flow and layout of the original observed live under the Wine
oracle (WineHQ wine-11.0, prefix `~/.wine-cwg2-whq`), 2026-07-08, Andy
driving, coordinator recording. **The GamePath fix worked**: `GamePath=c:\cwg\`
set in both ini copies (backups `*.bak-stage5`); battle/campaign lists
populate (counts as expected: ≈47/≈166/17); the Stage 4 Confederate-flag
crash is gone (it was downstream of the empty list, as diagnosed —
docs/oracle/empty-lists-fix.md). Screenshots in `re/oracle/` (gitignored,
original art): `10-*.png` through `22-*.png`, index below. Text/layout facts
only; no image data. Scenario used: **Bull Run (historical, BULL1), playing
Confederate**; 100×100-class map facts from the same session.

**AUTHORITATIVE for Stage 5 Tasks 5, 7, 9, 10, 10.5, 11, 12** (plan
2026-07-08-stage5-battle-rendering.md, as amended). Facts that contradict
prior RE readings are flagged **[CONTRADICTS …]** and win.

## Flow: select → briefing → battle

```
battle select ──START──▶ BRIEFING SCREEN (new discovery) ──start──▶ battle
```

There is a **pre-battle briefing screen** between select and battle
(11-briefing-screen.png) the Stage 4 capture never reached:

- Left: large wood panel, scrollable long briefing text, title line
  "Historical Battle of Bull Run" — this is the sibling **`.FTD` blob**
  (loader reads it whole; scf.md's `text=` key) displayed with the game font;
  a gold down-arrow scroll button bottom-left.
- Right: smaller wood panel — gold nameplate ("Bull Run"), the TWO commander
  portraits stacked with names beneath ("P.G.T. Beauregard", "Irvin
  McDowell") = `.SCF` `r_leader_name`/`u_leader_name` + `*_gfx_id` portrait
  art; below them the **`.OVW` overview thumbnail**; small gold "start"
  button bottom-right.
- Clicking start enters the battle. (BACK path not probed; capture if it
  matters later.)

### Task 10.5 pin — backdrop art, phase, portrait sheet (Ghidra + pixel measurement, 2026-07-09)

**Phase: NOT a distinct `g_CurrentPhase`.** An early guess pinned `0x3dd`
here from `state_BuildPhaseControls` (`0043d060`)'s recurring bottom-right
"next" click rect `(0x24e,0x1b7)-(0x271,0x1c9)` shared by several `0x3d*`
cases — **wrong**. `0x3dd` routes (`ui_GenericPanelWndProc` `0042c660`) to
`ui_GeneralsWndProc` (`0042c8b0`), which loads `reinfrpt.lbm` and draws its
two portraits **side by side** at `(0x1e6,0x96)`/`(0x21a,0x96)` — a mid-battle
**Reinforcements Report** (the "Go to the Command Tent" button), unrelated to
the briefing. Chasing the real flow instead, it's two DIFFERENT call sites,
not one function gated twice: the scenario list's own START (traced up
through `FUN_004589c0` → `FUN_004dde50` → `FUN_004ddc30`) stages the next
battle (`campaign_SetupNextBattle`) then calls `state_ChangePhase(0x3e0)`
(`004ddc30:13-14`) — re-entering the SAME phase, which is what triggers the
overlay window's WM_CREATE (`FUN_00449030`'s unconditional `FUN_004493b0`
call) and shows the briefing. The briefing's OWN start button is a second,
separate click inside that overlay (`FUN_00449030`'s `WM_COMMAND` id-3
handler, gated on `DAT_004fe46c`/`DAT_004fe460`). In phase 0x3e0 (the
`Data.dat` `.scn` family, which ships no `.scn`) it calls `FUN_004ddca0`:
`campaign_SetupNextBattle` again, then `FUN_0042c4a0` (→ `save_ReadScnFile`
+ `state_ChangePhase(0x3a0)`=Battle), all in the ONE call (`004ddca0:9-16`).
In phase 0x3e2, the shipped scenarios and campaigns, it submits command `G`
type 7 (`4492f7`, `0044c490`): `0044bd20` → `0044d9b0` case 7 → `00449a10` →
`00449ba0` → `00405080` (or `004057a0`) → `004bf710(0)` (turn-display.md
"Computer turns and the HUD"). Neither is a further phase-gated step. Net
result unchanged: two clicks, no distinct `g_CurrentPhase` for the briefing
itself. The briefing is `FUN_00449030`'s own overlay window (a
`GenericWindowClass` child of the ScenarioSelect window, WM_CREATE loads it
unconditionally) drawn by six helpers gated on that same click state —
`FUN_004496e0` (.FTD text), `FUN_00449750` (nameplate — struct+0x14, prints
`ScenarioInfo::fullName`, confirmed = "Bull Run" for BULL2H), `FUN_004497e0`
(.OVW), `FUN_004498b0` (portraits), `FUN_00449950` (leader names) — all
inside `g_CurrentPhase` `0x3e0`/`0x3e2`, never its own phase. The port models
it as its own `GamePhase::Briefing`/`Screen` anyway (matches every other
screen's shape); `game_phase.h`'s `Briefing` comment has the short version.

**No-.FTD fallback (Stage 50, #187).** `00449550` reads the .FTD into `+0x82c`: a campaign's first
battle always through `00471a30` (the .CMP's text=, even when empty), otherwise through `00471b30` only
when the .SCF's text= is non-empty (`4495dd..4495e9`). A failed open shows `00483a60`'s Abort/Retry/Ignore
"File not found" box (string `0x4eb8fc`; the port shows a notice). `+0x82c` was cleared beforehand
(`00471c30` `471c82`, `00471f80` `471fd2`), so `004496e0` then draws description= (`+0x46`, the .CMP's on
a campaign's first battle) in the text panel, and the zero line count `[0x5026f8]` disables both scroll
arrows (`00449340`). A present 0-byte .FTD is a blank panel, not the fallback.
Evidence: `re/export/stage50-evidence/pins-s50-screens.md` §2.

**Backdrop: `FULL_A.LBM`** (`FUN_004493b0`, `loader_ResolveDataFile(s_full_a_lbm_004f2738, 4)` — the string
`full_a.lbm` @`004f2738` in strings.txt, single caller). Decoded and viewed
directly (`cwg2tool info` confirms 640x480; a scratch PPM dump matches the
oracle's two wood panels + gold nameplate + two stacked portrait-outline
boxes exactly, no further doubt). Panel/nameplate/portrait-slot rects
measured off the decoded asset (connected-component scan): left panel outer
frame `{19,11,388,414}`, right panel `{429,11,192,414}`, nameplate
`{442,27,155,20}`, portrait outline slots `{500,57,45,58}` (top) /
`{500,140,45,58}` (bottom).

**Portrait draw origins and leader-name rects: code-exact.**
`FUN_004498b0` calls `render_DrawTileCell` at literal `(0x1f7,0x3f)`=`(503,63)`
for the struct's rebLeaderGfxId slot (CLEADER.LBM, top) and
`(0x1f7,0x90)`=`(503,144)` for unionLeaderGfxId (ULEADER.LBM, bottom) —
Confederate always on top, Union always on bottom (matches Beauregard over
McDowell). `FUN_00449950` draws the two names at literal rects
`(450,126)-(600,140)` and `(450,206)-(600,220)`.

**Portrait sheet: `CLEADER.LBM` (Confederate) / `ULEADER.LBM` (Union).**
Confirmed via `ui_LoadLeaderPortrait` (`0041de70`, strings.txt `cleader.lbm`/
`uleader.lbm` @`004ee2f8`/`004ee2ec`): `render_RegisterTileCell` builds a grid
of `0x2b x 0x36` = 43x54 cells, 14 columns (`iVar6 % 0xe`), so
`col = gfxId % 14, row = gfxId / 14`. Visually verified: `BULL1.SCF`/
`BULL2H.SCF`'s `r_leader_gfx_id=21` crops to a portrait matching Beauregard
(mustache, CSA collar) and `u_leader_gfx_id=39` crops to McDowell (beard,
Union blue) — exact match to 11-briefing-screen.png's two faces.

**`.FTD` rendering: the WHOLE raw blob, word-wrapped — no special "title"
styling.** `FUN_00449550`/`loader_ReadFtdTextScenario` (`00471b30`) reads it
as one NUL-terminated blob (ftd.md); `FUN_004496e0` word-wraps and draws it
starting at the text origin with no separate title pass. The oracle's
apparent "title line" is simply the .FTD's own first line, naturally set off
by a blank line. Confirmed byte-for-byte against `BULL2H.FTD`: stripping
every `\r` and treating only `\n` as a hard break reproduces
11-briefing-screen.png exactly — `...Bull Run\r\r\r\n\r\r\r\n     Union...`
(2 `\n`s after strip) renders as title/BLANK/body; a same-paragraph wrap
point (`...ford.\r\r\r\n     The Rebels...`, 1 `\n`) renders with NO blank
line. `\r` itself carries no layout meaning (ftd.md already suspected this;
now directly verified). **Note:** `ScenarioInfo::fullDescription`
(`scenario.cpp`) currently holds the **`.FTD` filename string** (`text=` is
single-valued per scf.md's 2026-07-06 correction, so `doc.joined("text")`
just returns that one value) — awkward field name for what it holds, but
functionally correct and left as-is (out of this task's scope to rename).

**`.OVW`: RESOLVED, code-exact (Stage 7 playtest Wave 3, supersedes this
section's prior residual).** `FUN_004497e0` resolves and decodes the
scenario's `.OVW` and calls `FUN_004329c0(uVar2, DAT_004f2728,
DAT_004f272c, &DAT_005024e0, 0)`. The two position globals are plain
`.data` ints, read directly off the PE file's raw bytes (not the
decompiler's rendering): **450 / 227**. `FUN_004329c0`'s own body is a
**center-crop into a fixed 150×150 box** (`0x4b`=75 half-centering,
`0x96`=150 clamps, straight per-row pixel copy) — **NOT a scale**,
correcting the "likely scales the thumbnail down" hypothesis below/old.
The code-exact `{450,227,150,150}` box lands within a few px of the old
oracle-measured `{452,244,148,160}`, corroborating both reads. The port
deliberately does NOT replicate center-crop: it reuses `fitRectDownscale`
+ `blitImageScaled` (the same owner-approved aspect-preserving/no-upscale/
centered policy already landed for the scenario-select `.OVW` preview) so
the whole map stays visible — a documented deviation, not a fidelity
claim (briefing_screen.cpp carries the full citation).

**Scroll/start buttons: no baked art found.** `FULL_A.LBM` itself has no
arrow/button sprites (checked the full decode). Both rects are oracle-
measured only (`{35,402,28,29}` down-arrow, `{561,420,46,18}` start); the
port draws a procedural triangle for the arrow. `FUN_00449030`'s own
WM_COMMAND handler confirms LINE-granularity scrolling: wParam 1/2
increment/decrement `DAT_00502600` by exactly 1 per invocation — the port's
scroll button moves exactly 1 line per click to match.

### Task 11 pin — bottom-bar/minimap geometry, chrome art, button-strip resolution (Ghidra + pixel dump, 2026-07-09)

**Geometry: CODE-EXACT**, `ui_RegisterUiWindows` (`00440270`) case `0x3a0`/`0x3a1`'s
`CreateWindow` record table, cross-confirmed by `FUN_0049afd0` ("unitbox.c")'s
identical per-element id dispatch (`0x34a`..`0x35c`). `DAT_005f4de8` (added to
every one of these `y`'s) is NOT an unchased mystery: `FUN_004d2d10`
(ButtonBar2's own "Toggle the Menu Bar" handler) sets it to
`-GetSystemMetrics(SM_CYMENU)` when the menu bar is hidden, 0 when shown;
`FUN_0049f370` (battle-start init) zeros it unconditionally. The port doesn't
wire up menu-bar toggling (button 4 is inert, Stage 5), so 0 — menu shown,
the `FUN_0049f370` start state — is correct, not a placeholder. Cross-check:
the resulting bar spans `y=365..480` = 115px = ~24% of 480, matching this
doc's own "~1/5 screen height" above.

- **Bottom bar**: `{0,365,640,115}`. **Unit1 (left/Confederate) panel**:
  `{0,365,320,74}`. **Unit2 (right/Union) panel**: `{320,365,320,74}`
  (`Unit1WindowClass`/`Unit2WindowClass` records: `x=0`/`0x140`,
  `y=DAT_005f4de8+0x16d`, `w=0x140`, `h=0x4a`).
- **Sub-elements per panel** (relative to the panel's own origin; `style==
  1000` "not a real window" records parented to the panel by their own field
  `0x11`): portrait `{6,4,69,58}` (left) / `{19,4,69,58}` (right); stat+
  figurine column `{77,3,145,60}` / `{90,3,145,60}`; terrain thumbnail
  `{226,4,75,34}` / `{239,4,75,34}`; a **mode/orders icon** `{228,38,74,25}` /
  `{241,38,74,25}` (id `0x35b`/`0x35c` — `FUN_0049afd0` dispatches this one to
  `FUN_0049af00`, a `sprite_PutSprite` over one of six candidate frames keyed
  by `input_GetSelectedUnitMode()`, NOT text — **an earlier reading of this
  task mistook it for the name/org rect**; corrected below). The right panel
  is NOT a mirror of the left (a consistent +13px shift on every field) —
  recorded as-is; cause not chased.
- **Leader name / org name: CODE-EXACT, `FUN_0049aa30`** (called once per
  repaint from `FUN_00478950`, a SEPARATE draw pass from `FUN_0049afd0`'s
  sub-element loop above — this is the actual source of the name/org text,
  not the `0x35b`/`0x35c` rect). Two independent `FUN_004d5760` (preserve-ink
  text) calls per side: leader name at `(7,63)` (left) / `(20,63)` (right) —
  drawing `iVar3+4` where `iVar3` is the leader lookup's own result, or a
  rank-table row at the same offset if a display toggle (`DAT_005286c8==2`)
  is set (not modeled — this port always takes the leader-name branch); org
  name at `(113,63)` / `(126,63)` — drawing
  `g_UnitDataTable[unitIdx].unk_0x4 + 8` (or `+0x30` under another unmodeled
  toggle, `DAT_005286d4==2`). Two independent strings at two independent
  origins.
- **Button strip row**: `y=DAT_005f4de8+0x1b5=437` (the LATER of two
  assignments to the same field for every one of ButtonBar1/ButtonBar2/
  MessageBar/TurnDisplay — `0x1ba` is dead, overwritten by `0x1b5`), height
  taken from the real SCRNPART.LBM pixel data (22px, see below).
- **Button-strip x-spans, CODE-EXACT** for `g_CurrentPlayer==0` (Stage 5 has
  no AI turn yet, so "current player" == `model.playerSide`'s own turn):
  ButtonBar1 `x=3,w=111`; ButtonBar2 `x=114,w=80`; MessageBar `x=194,w=257`;
  TurnDisplay `x=451,w=194`.
- **RESOLVED — the flag plate's exact role** (this doc's old "Open items"
  question): TurnDisplayClass's own 194px width is too wide for "just a
  flag." `ui_ButtonBar1WndProc`'s (`004bad20`) WM_USER `0x503` repaint
  handler draws its icons at `+3`/`+0x28`/`+0x4d` = `+3/+40/+77` (spacing
  37px) — confirms ButtonBar1 holds exactly **3** buttons (dig-in/rest/
  formations, not 5), matching its 111px width. Cross-checked against
  SCRNPART.LBM's own pixel data (see below): TurnDisplay draws the flag AND
  the undo/zoom/end-turn trio as ONE contiguous 4-slot group. Final
  left-to-right button order: **0** dig-in, **1** rest, **2** formations
  (ButtonBar1) — **3** command tent, **4** menu toggle (ButtonBar2) —
  message strip — **5** flag (no hint), **6** undo, **7** zoom, **8** end
  turn (TurnDisplay). Matches this doc's own hint table order exactly.
- **Chrome art: SCRNPART.LBM, not PANEL.LBM.** Both are 640x480 `PBM`s
  (`cwg2tool info`); a scratch PPM dump of each (this task's own version of
  the FULL_A.LBM method above) shows PANEL.LBM is a plain wood-bordered
  document/dialog panel (used elsewhere — Command Tent report, most likely),
  while SCRNPART.LBM is unambiguously the HUD sheet: portrait-frame cutouts,
  boot/figure icons, flag icons, terrain-thumbnail sample art, and two
  pre-composed 640-wide button-strip rows already baked with icons +
  "menu"/"undo"/"turn" text, at source `y=418-439` and `y=450-471` (a
  row-run scan of non-colorkey pixels). This corrects BattleScreen's Task 10
  placeholder, which blitted PANEL.LBM as a best-effort guess.
  **CORRECTION (spec review):** the two rows are **NOT** a Confederate/Union
  side-mirror — a pixel diff is byte-identical from `x≈110` on, differing
  only in ButtonBar1's icon zone (`x≈3-108`); a genuine side mirror would
  move the flag/TurnDisplay group too (see the Union-reorder finding below),
  which this diff rules out. What actually distinguishes the two rows is
  unconfirmed (a UI toggle state — menu-bar shown/hidden is the leading
  candidate, given `DAT_005f4de8`'s own role above — but not chased). The
  port uses row 1 unconditionally; Task 13 should confirm row 2 before using
  it for anything.
- **RESOLVED — the original REORDERS the whole button strip when Union is
  the acting player.** `ui_RegisterUiWindows`' `g_CurrentPlayer==1` branch (a
  second half of the same switch case, not a separate function) is a
  structural mirror: TurnDisplay moves to `x=3,w=191`; MessageBar stays at
  `x=194` (only its width nudges `257→256`, noise); ButtonBar1 moves to
  `x=450,w=111`; ButtonBar2 moves to `x=561,w=80`. Union is reachable today
  (the select screen's flag) — **the port does NOT replicate this reorder**
  (renders the Confederate-turn layout unconditionally for both sides):
  reproducing it needs the button-strip's icon-bearing art relocated along
  with the rects, and SCRNPART.LBM's two candidate rows are not a ready-made
  mirror for it (previous bullet) — decomposing the row into per-group
  sub-blits with confidence wasn't done this task. Documented divergence,
  Task 13 flag.
- **Name+org text: two independent strings, NOT one concatenated field.**
  The earlier "P.G.T. BeauregardPotomac Army" / zero-separator reading (both
  in this doc and the Task 11 port) was wrong — it was based on
  misattributing the `0x35b`/`0x35c` rect as the name/org text (see above);
  the real draw is `FUN_0049aa30`, two separate text calls at fixed origins
  per side. The "zero separator" illusion was specific to that one example
  pair: the org text starts at its own fixed `x`, and "P.G.T. Beauregard"
  happens to be long enough to visually reach it. 17-battle-two-panels-
  vpflag.png shows "Nathan Evans" / "Evans' Brigade" with a real, visible gap
  between the two — confirming two independent elements, not a glued string.
- **Minimap: RESOLVED — procedural per-hex render, not an `.OVW` blit.**
  `DRLOverviewWindowClass`'s own `CreateWindow` record (the
  `g_ScenarioLoaded!=0` branch, i.e. every battle): `x=0x12c=300,y=0x28=40`
  fixed; `w=g_MapInfo*3+2` (map xsize), `h=DAT_00518634*3+0xc` (map ysize).
  **CORRECTION (2026-07-15): `x=300,y=40` is only the CREATE-time coord, NOT
  the on-screen position.** The window is immediately repositioned per phase.
  `FUN_00431bb0` picks a seed by `FUN_00431cc0(phase)`, which is literally
  `return phase == 0x3dd`. Its **index-0** branch (`iVar1==0`, i.e. phase
  **≠ 0x3dd** — the real battle phases `0x3a0`/`0x3a1`, NOT the `0x3dd`
  Reinforcements Report pinned at lines 40-47 above) reads the map window's
  (id `0x67`, MainWindowClass) client rect — `x = mapClientW - overviewW`,
  `y = (mapClientH - overviewH) - 10` — i.e. **flush to the map area's right
  edge, 10px above its bottom (LOWER-RIGHT)**; `FUN_00431ce0` then
  `SetWindowPos`es it there. (The **index-1** branch, phase `== 0x3dd` =
  the Reinforcements Report, instead **centers** it: `x=0x212-w/2`, `y=0xb4`.)
  That lower-right seed matches `13-*.png` and the owner's direct observation;
  the earlier "starts at 300/40 (upper-mid)" pin was wrong. The port seeds
  `minimapRect_` to this lower-right corner in `BattleHud::resetMinimap`
  (`{kScreenW-w, kBarY-h-10, w, h}`).
  Sizing itself from the map's own hex count (not a fixed bitmap dimension)
  only makes sense for a per-hex procedural render — this settles the
  plan's "render terrain cells at minimap scale OR blit the `.OVW`"
  question in favor of the former. Per-hex scale = **3px/hex**; the height
  formula's `+12` (vs. width's `+2`) budgets a title-bar row within the
  window's own height. The port's own terrain layer is a flat placeholder
  fill (Task 13 flag — `TileSet` exposes no per-tile average-color accessor
  yet to do real per-hex art cheaply); the scale/position formula and the
  unit-dot math are real.
- **Minimap per-hex color source: RESOLVED Stage 5 (road-connectivity
  investigation) — it is NOT a per-terrain-type color table, a sampled
  tile pixel, or a fixed palette constant. It is a genuine second render of
  the SAME base+overlay tile art used on the main map, at a third,
  much-smaller pre-extracted cell size.** `FUN_00431da0` (the minimap's
  repaint builder, called from `ui_DRLOverviewWndProc` on messages
  `0x501`/`0x509`) walks every hex column-major (`g_MapHexGrid` stride
  `0x2a` ints, matching the hex-record layout elsewhere in this doc) and for
  each hex: `render_DrawTileCell(0, &DAT_005f5730 + cellIndex*0x28,
  g_OverviewImageBuf, x3, y3, 0x280, &DAT_005e0630)` where `cellIndex =
  (page*9+cellX)*8+cellY` — the **exact same formula** `tileinfo.md`'s
  sprite-cell mapping documents for the main map's `g_TileCellsFull`
  (main.map cell = 70×60px) — then loops the hex's up to 4 overlay ids
  (`piVar10[-4] != 99999` gate, same list3 sentinel) and draws each
  resolved overlay's cell the same way, all before the base tile's next
  hex. So `DAT_005f5730` is a **third scale of the same page/cellX/cellY
  addressed cell table** (alongside `g_TileCellsFull` 70×60 and
  `g_TileCellsHalf` 35×30 — tileinfo.md), sized to 3×3px (the minimap's own
  per-hex pitch), built by the same kind of load-time extraction as
  `render_ExtractTileSprite` just at a third pixel size — meaning the
  minimap shows real base terrain AND real overlays (roads, rail, rivers,
  fences, buildings) at 3px/hex, not a flat fill or a single averaged
  color. Unit dots are drawn afterward by a **separate** pass
  (`FUN_00432390`, called right after the terrain sweep in the same
  `FUN_00431da0`): iterates `g_NumUnits`, resolves each unit's hex via
  `FUN_004321d0`, and stamps a 3×3 `render_DrawTileCell` box in one of
  three fixed palette-index colors (`DAT_004f1128`/`112c`/`1130` — friendly/
  enemy/selected-ish; the exact side↔color assignment wasn't chased further
  this task) at the unit's `(col*3, row*3)` position — confirming the blue/
  red dots this port already implements are a plain color stamp, not tile
  art, and are layered ON TOP of the terrain sweep, matching this port's
  existing draw order. A third call, `FUN_00432570` (unchased this task),
  runs right after and is a plausible fog-of-war/reveal mask candidate for
  Stage 6.
  **Not implemented this task** (would need a real fix, not just notes):
  building this third micro-cell table requires either (a) a true 3×3
  nearest/box-downsample extraction pass added to `TileSet`/`ModifierCells`
  at load time (mirroring `render_ExtractTileSprite`'s two-tier full/half
  extraction with a third tier), or (b) accepting a cheaper approximation
  (e.g. sampling each cell's center pixel or averaging a small window) if
  exact fidelity isn't worth the extra load-time cost — a judgment call for
  whoever picks up Task 13's HUD/minimap art pass (out of this task's
  scope, which owns terrain rendering, not HUD/panel/minimap code).
- **Deferred to Task 13** (RE resisted within this task's budget — each
  sub-element's real paint call bottoms out 2-3 more hops than chased:
  `FUN_0049ba10`/`0049c080`/`0049d120`/`0049b890`/`0049b420` etc., every one
  branching on unit type): the mode/orders icon (`0x35b`/`0x35c`'s unpinned
  frame table), portrait art (no corpus-pinned per-leader graphic id —
  `udt.md`/`ldr.md`'s `u11` candidate is unconfirmed, so even the CLEADER/
  ULEADER.LBM grid from Task 10.5 has nothing reliable to index with
  per-unit), the figurine-strip sprites, the unit's own terrain-thumbnail
  art, the rifle/ammo number (no `.UDT` field pinned — see `udt.md`), and the
  Union-turn button-strip reorder (above). The port draws real data (leader
  name text, org name text, boot number, boxed strength number) but
  frame-only placeholders for the art-only elements.

## Battle-select screen updates (Stage 4 carryover verifies)

| # | observation | result |
|---|---|---|
| S1 | Flag polarity | Clicking a flag fills it with **full color** (unselected = faded). No name-fill or other side effect observed — "name-fill-on-select" does not exist; drop that backlog item. |
| S2 | Selection side effects | Selecting a battle shows its description text in the gold instruction panel AND its **`.OVW` overview thumbnail in the center column between the two wells** (10-battle-select-populated.png). The sepia bridge etching (bottom strip) is the constant backdrop; the center overview area shows only with a selection. |
| S3 | Confederate flag crash | GONE after the GamePath fix. |

## The battle screen (12/13-*.png)

**Opening state:** a modal wood panel over the map: "**Confederate Commander:
Prepare to issue orders.**" / "**Turn 1 out of 48**" with a gold OK button
(12-battle-open-turn-modal.png). OK dismisses; one of the player's units is
then selected/highlighted. (Union-side start would run the Confederate AI
turn first — Stage 6; at-start rendering = this modal.) Turn total 48 =
the `(ltime−ftime) + daySpan×g_NumTurns + 1` formula (scf.md).

**Layout:** map fills the screen; ONE bottom wood bar (~⅕ screen height)
holds the unit panels + button strip; a **floating minimap window** sits
mid-right by default. No top bar, no separate message bar — the message/hint
strip is INSIDE the bottom bar, centered between the button groups.

### Bottom bar (13/16/17/18/21-*.png)

Two **side-by-side unit panels** (left = Confederate-selected unit, right =
Union-selected unit; each persists independently — selecting an enemy unit
fills the right panel and leaves the left alone). Panel contents, left to
right:

- Leader **portrait** with crossed-sabers emblem beside it.
- A narrow stat column: **boot icon + number** (movement points; observed 18,
  13, 12, 9 matching unit types) and **rifle/cartridge icon + number**
  (observed 0, 6, 4, 40, 1).
- **Four figurine slots** (unit-type figures in side colors); the LAST slot
  carries a boxed **strength number** (observed 31, 781, 111, 2625, 147 —
  matches `.UDT` men).
- Below the panel: **name + org text** ("P.G.T. Beauregard" + "Potomac
  Army", "Nathan Evans / Evans' Brigade", "G.H. Pendleton / Pendleton's Bn",
  "A. Porter / Porter's Brigade", "T. Case / Case's Engineers"). **[CORRECTED,
  Task 11 pin below:** these are two INDEPENDENT text elements at two fixed
  origins (`FUN_0049aa30`), not one field concatenated with no separator —
  the original "no separator glyph observed" reading was an artifact of one
  example pair's leader name being long enough to visually reach the org
  text's own origin.]
- Right of each panel: a **terrain thumbnail** (the selected unit's hex
  terrain view; landscape art changes with the unit's terrain).

**Button strip** (bottom edge; left group then message strip then right
group). Hover shows the button's hint in the message strip. Left to right:

| button | hint text (verbatim) |
|---|---|
| 1 | "Dig-in and Resupply this unit" |
| 2 | "Rest and Resupply this unit" |
| 3 | "Change Formations" |
| 4 | "Go to the Command Tent" |
| 5 | "Toggle the Menu Bar" |
| (center) | message/hint strip — contextual, see below |
| flag | Confederate flag plate, **no hint** (side/turn indicator) |
| 6 | "Undo" (labeled `undo`) |
| 7 | "Zoom" |
| 8 | "End This Turn" (labeled `turn`) |

**Button art (Stage 56, #274; `re/export/stage56-evidence/pins-s56-hud.md`).** The windows paint their
buttons from MOUSE01.LBM cuts (00453f70) over their own SCRNPART wood. ButtonBar1's 0x503 repaint
(`004bad20` 4bb2fc..4bb4d5) draws its wood first (`DAT_004f2da8` (3,0x32) 0x6f x 0x17 in phase 0x3a0, else
`DAT_004f2dc0` (0x1c3,0x32) 0x72 x 0x17), then, only in phases 0x3a0/0x3a1 with `DAT_005e1730` a valid unit,
one cut per button at +3/+0x28/+0x4d, +2. Each cut is the normal or disabled one by the pre-check's
silent twin: Dig In `004bb8b0` (58300f / 582112), or for class 2 `004bbbc0` with the Engineer's cuts
(5812df / 5812e5); Rest `004bb690` (5815c3 / 5815cc); Formation `0045db30(unit, 0)` (5815c8 / 5812db). The
normal cuts are 36 wide and the disabled and Engineer cuts 34, all opaque. With no unit selected the three
buttons are bare wood (oracle 12); an inspected enemy leaves them on the own unit (`DAT_005e1730` is the
playing side's selection; oracle 16). ButtonBar2's repaint (`0048a110`) follows on the same events: its wood
`DAT_004f2dac` (0x72,0x32) / `DAT_004f2dc4` (0x236,0x32) 0x50 x 0x17, the Tent 58373e at +3 and the Menu
5811f0 at +0x28; its wood covers the two columns Formation's normal cut runs past ButtonBar1's 0x6f. TurnDisplay's paint (`004c4bb0`) draws Undo as 583008 when
`g_UndoSnapshotPending` is set and the disabled cut 5812e2 (200,0xec) when it is not, at +0x24,+2. The
0x503 is sent on selection (`input_SelectUnit` → `0049de60`), after a move (`state_ExecuteMoveOrder`), after
Dig In and Rest (`004bc690`, `004bb760`) and from `004b70b0` / `004b7120`; the port paints from live state
every frame.

**Message strip contents observed:** "LC - Move selected unit to this
location" (friendly unit selected, hovering open ground); "LC Attack unit,
RC Select unit" (hovering an enemy unit); "LC for Data, RC Select stacked
unit" (hovering own stacked hex). Stage 5 renders the strip + hints;
left-click actions are Stage 6.

### Selection model

- **RIGHT-click selects** (friendly OR enemy). Left-click is the order
  gesture (move/attack) — **not** selection. **[CONTRADICTS the plan's
  left-click assumption — Tasks 10/12 amended.]**
- Repeat right-click on a stacked hex cycles the stack. Clicking an empty
  hex does NOT clear the selection.
- **Hex outlines:** friendly units carry a **blue hex outline at rest**;
  the selected friendly unit's outline turns **white**; a selected enemy
  unit gets a **red** outline; unselected enemy units have no outline.
- Selecting a unit fills its side's bottom panel (see above).

### Unit rendering on the map

- Units draw as **figure groups** (multiple soldiers/cannon/horse figures
  filling the hex) — the 70×60 cells of north/south sheets.
- **Stacked hex (2 units): BOTH units' figures draw, one above the other**,
  regardless of which is the active selection (18-battle-stacked-hex.png).
  **[RESOLVED, Task 2]** unitgfx.md's original reading had `sprite_DrawUnit`
  (004d9180)'s branch direction backwards: `hex.unitOccupancy==2` (stacked)
  is one of several conditions that select the **figure** branch, not the
  box/counter one — the box/counter is the fallback for an ordinary,
  unselected, unstacked unit during a *night* turn-schedule slot only. This
  session was daytime, so the box/counter path was never exercised and both
  units always drew as figures, exactly as observed. No contradiction
  remains; see re/notes/unitgfx.md Q2 / "Task 2 gap resolutions" #7.
- **Dug-in marker:** a **shovel icon** drawn beside the unit's figures
  (16-battle-enemy-selected-dugin.png, Union defender) — present at battle
  start for pre-entrenched units.
- **VP/objective flag markers:** a flag-on-pole sprite (US flag observed by
  Stone Bridge, 17-battle-two-panels-vpflag.png) marks a victory-point
  hex in the owning side's colors. See map-objectives.md for the MAPBITS
  records and map-overlays.md for the transparent 00451ea0 cuts.
- **Map labels render** in gold drop-shadowed text near their anchor
  ("van Pelt farm", "Stone Bridge", "Lookout Hill", "Centreville Rd.",
  "(1 mile to Manassas)", "Lewis Ford") — `.MLB` text confirmed on the map;
  placement mechanism **resolved, Task 2**: hex's own `.MHX` field 9 is the
  label id, drawn by `render_DrawMapLabel` (004b72f0) at the hex's own screen
  position — see docs/formats/mlb.md and re/notes/unitgfx.md gap 4.

### Minimap window (13/14/20-*.png)

- Floating **titled child window**, on by default, mid-right; title = the
  `.MPF` description upper-cased ("BULL RUN (MANASSAS JUNCTION), VA.").
- Title bar **gray when unfocused, BLUE while active/dragging** (Win95
  active-caption behavior); reverts on clicking the main map.
- **Draggable** by title bar; **click inside recenters** the main view;
  no close control.
- Content: whole-map terrain thumbnail with **blue/red unit dots** and a
  **white viewport rectangle**.
- **Known original bug we deliberately do NOT replicate:** at map edges the
  viewport rect drifts outside the minimap (shows below the bottom edge,
  14-battle-edge-scroll-minimap.png). The port clamps the rect inside the
  minimap. (Andy's explicit call.)

### Scrolling & cursor

- Arrow keys scroll **hex by hex** (discrete steps, not smooth). Map stops
  at edges.
- Cursor: **sword over the hex grid, hand over the bottom bar** (and
  presumably other chrome).

### Animation / palette

- **Nothing animates at rest: no water shimmer, no palette cycling
  observed anywhere on the battle screen** (~10 s watch on the Bull Run
  river). **[Resolves the palette.h open question for battle: do NOT enable
  the 0x48–0x4b cycle on the battle screen; render water tiles static.]**
  The anim-tile machinery (TerrFx 0x100) presumably fires on events or in
  other terrain — revisit only if a fidelity diff shows motion we lack.

## Consequences for the port (spec/plan amendments)

1. **DONE (Task 10.5): BriefingScreen** between select-START and battle:
   `.FTD` text + commander portraits (CLEADER.LBM/ULEADER.LBM, confirmed —
   see "Task 10.5 pin" above) + `.OVW` thumbnail + start button.
2. **BattleScreen opens with the turn modal** (existing NoticeBox pattern,
   wood-styled): "<Side> Commander: Prepare to issue orders." + "Turn 1 out
   of N"; OK dismisses and auto-selects the first player unit (matching the
   oracle's post-OK highlight).
3. **DONE (Task 11): Minimap**: titled draggable window, unit dots,
   viewport rect (clamped — intentional divergence), click-recenter,
   focused/unfocused title colors. Terrain layer is a flat placeholder fill
   (see "Task 11 pin" above); the position/scale formula and dot/viewport
   math are real.
4. **DONE (Task 12): Selection = right-click**; left-click inert in Stage 5;
   message strip shows the captured hint strings by hover context. Hit-
   testing itself is `input_PixelToHex` (004748d0) + its only caller
   `input_HitTestUnitsAtPixel` (00417a50) code-exact: row-major/col-major
   scan order, the asymmetric -0xf(near)/+10(far) slack, and nearest-cell-
   CENTER multi-candidate resolution (ties favor the last scan-order
   candidate) — see `battle/hex_geometry.h`'s own citation for the full
   derivation, including the north/west virtual-edge fallback that closes
   the staggered board's true top-left-corner no-hit notch (the shard reads
   that fallback from a data table this port can't recover; recomputing it
   via the same stagger formula at a negative index is algebraically
   equivalent). Repeat right-click on a stack cycles occupants in roster
   order; right-click on an empty hex does not clear the selection, matching
   this doc's "Selection model" above.
5. **Hex outlines** (blue/white/red) are part of unit rendering (Task 9);
   art source **resolved, Task 2**: sprites, not drawn hexagons —
   `render_DrawUnitOutline` (004b9990, friendly blue/white) and the analogous
   red-enemy-outline call in `render_RedrawHexUnits (004b9420)`; see re/notes/unitgfx.md gap 6.
6. **Stacked hexes draw both figures** (Task 9) — at the IDENTICAL
   `render_HexToScreen` position, NOT offset: `004d9180` has no
   per-occupant offset math; visual separation comes entirely from each
   unit type's pre-composed stacked-state sprite art (see the regression
   test map_renderer_test.cpp "stacked hex (2 occupants) draws BOTH
   figures at the hex origin", which corrected this line's original
   "offset vertically" claim; oracle capture 18-battle-stacked-hex.png).
7. **DONE (Task 11): Two unit panels** (Confederate left, Union right,
   independently persistent) + button strip with the exact hint strings
   above. Real data: leader name text and org name text (two independent
   draws, per `FUN_0049aa30` — NOT concatenated), boot (movement) number,
   boxed strength number. Buttons draw (the real SCRNPART.LBM plate art),
   hints render on hover, all actions inert (Stage 6). Portrait/figurine/
   terrain-thumbnail art, the mode/orders icon, and the rifle/ammo number are
   frame-only placeholders; the Union-turn button-strip reorder is NOT
   replicated (fixed Confederate-turn layout for both sides) — see "Task 11
   pin" above for why (RE budget / art-decomposition uncertainty, not
   indifference).
8. **Map labels + VP flags** land in the map render (Tasks 7/9 + RE gaps).
9. **No battle palette cycling / water animation** — `wantsPaletteCycle()`
   = false for BattleScreen; water static (Task 7/10 simplification).
10. **DONE (Task 10.5): battle-select screen fidelity fixes** — center
    `.OVW` preview on selection; full-color selected flag confirmed already
    correct (S1) and the stale "polarity unverified" TODO removed.

## Screenshot index

| file (re/oracle/) | content |
|---|---|
| 10-battle-select-populated.png | select screen: populated wells, .OVW center preview, description |
| 11-briefing-screen.png | briefing: .FTD text, commander portraits, .OVW, start |
| 12-battle-open-turn-modal.png | battle open: turn modal, labels, blue outlines, US flag marker |
| 13-battle-hud-selected-unit.png | post-OK: white outline, bottom bar left panel, minimap |
| 14-battle-edge-scroll-minimap.png | corner scroll clamp + minimap viewport-rect bug |
| 15-battle-friendly-selected.png | blue outline + panel, message strip "LC - Move..." |
| 16-battle-enemy-selected-dugin.png | red outline enemy select, dug-in shovel, two panels |
| 17-battle-two-panels-vpflag.png | both panels filled, VP flag, "LC - Move..." strip |
| 18-battle-stacked-hex.png | stacked hex: both figures drawn; "LC for Data, RC Select stacked unit" |
| 19-battle-extra.png | supplementary battle view |
| 20-minimap-dragged-focused.png | minimap dragged, BLUE focused title bar |
| 21-buttonbar-hint-formations.png | "Change Formations" hint in message strip |
| 22-desktop-fullframe.png | full-frame desktop shot (window chrome context) |
| 29-oracle-union-own-star-selected.png | playing Union: own officer'd unit selected, white outline, small (not giant) corner star |
| 30-oracle-menubar-open.png | playing Union: stacked figures, blue at-rest outline, menu bar visible |

### Task 13 Step 1 pin — pixel-diff harness findings (2026-07-09)

**Harness built and working**: a scratch tool (`compose_frame`, not
committed — session scratchpad only, per the Stage 4 Task 19/22 precedent)
drives the real, production `BattleScreen` headlessly against the real
BULL1 corpus (`loadScenarioSet` → `BattleScreen::enter()` →
`handleEvent(Enter)` to dismiss the modal → synthetic arrow-key events to
scroll → synthetic right-click `MouseDown` events to select a specific hex
→ `render()` → `ctx.palette.applyTo(fb)` → dump PPM). This is byte-for-byte
what `cwg2 --scenario BULL1` shows; a companion Python script downscales
each oracle PNG to 640×480 and does patch-level SSD/cross-correlation
against the render for automated camera-position search. **Gotcha
worth recording**: a synthetic right-click computed at the FINAL desired
scroll can land under the floating minimap window (default `{300,40,...}`)
and get silently eaten by the minimap window instead of a unit select
(since Stage 52 a right press there neither recenters nor drags, #271,
but the minimap still takes it) — the harness scrolls the TARGET hex to near the screen origin
before clicking it, then scrolls to the final composition afterward.

**TILE LAYER — MATCH.** Terrain/stagger parity (Task 7's own "PARITY
CONFIRMED" pin) holds up under fresh, independent scrutiny this task:
rendering wide swaths of BULL1's real corpus map produces coherent roads,
streams, and forests, and — most conclusively — **every map label checked
renders in a geographically sane position relative to its neighbours**:
"van Pelt farm" (id 1036, hex 38,26) sits 4 columns due west of "Stone
Bridge" (id 1037, hex 42,26, same row) exactly as the two appear side by
side in `12-battle-open-turn-modal.png`'s pristine (pre-any-interaction,
modal still open) shot; "Stone Bridge"'s own hex renders our engine's own
river+bridge terrain art directly underneath the label text (screenshotted
during this session, not committed). No stagger/parity/label-offset bug
found. Verdict: **MATCH**, no code change.

> **Wrong (Stage 35, #147):** there is no "Lookout Hill" puzzle. Shots 13 and 23 are BULL2H, where the selected Potomac Army is unit 1015 at (69,46), next to Lookout Hill (68,46). This formula, applied to that unit, gives the shots' camera. See the banner on "Camera-after-OK mystery" below.

**CAMERA CENTRING — IMPLEMENTED (Task 13 Step 1.5 pin; ported commit 88347a1).**
The centring formula and constants are code-exact and now landed in
`BattleScreen::centerCameraOnFirstPlayerUnit()` (`battle_screen.cpp`):
`scrollTo(col - 6, row - 3)`, the `kHalfSpanX=13`/`kHalfSpanY=7` constants
this section derives below. They do NOT reconcile the "Lookout Hill" puzzle
further down — that mismatch is UNCHANGED and still needs the live session;
the port implements the disassembly-verified formula regardless (see that
paragraph's own note, kept intact). `camera.cpp`'s separate `kCenterX`/
`kCenterY` constants (a different, still-zero screen-origin bias, not this
formula) were NOT touched — see this task's report for why.

*Selection + camera call chain, disassembly-verified.* The auto-select/
auto-centre code the oracle exercises is `state_AdvanceTurnCampaign`
(`004bf710`), reached from `loader_ReadNscScenario` (`00405080`) at
scenario load — also the code path active right after the turn-instruction
modal's OK, since the modal display (`FUN_00483e50`) is called earlier in
the SAME function body, before the selection/camera block (confirmed by
reading the whole function). Two calls in that block render with empty
parens in the Ghidra decompilation (`FUN_00449cb0();` / `FUN_004b7660();`)
despite both functions taking explicit params at every other call site in
the binary — a real decompiler artifact at this call site, resolved by
disassembling `004bf710` directly (`ghidra_run.sh` + a scratch
`DumpDisasm.py`, session-scratchpad only, same precedent as Step 1's
`compose_frame`):

```
004bfeff  MOV EAX,[0x005f3164]      ; g_CurrentPlayer (state.tsv: DAT_005f3164)
004bff04  PUSH EAX
004bff05  CALL 0x00449cb0           ; FUN_00449cb0(g_CurrentPlayer)
004bff0d  MOV EAX,[0x005863e0]
004bff12  MOV [0x005e1730],EAX      ; DAT_005e1730 = DAT_005863e0  (selection commit)
...
004bff20  MOV EAX,[0x005e1730]
004bff25  PUSH EAX
004bff26  CALL 0x004b79b0           ; FUN_004b79b0(DAT_005e1730) -> DAT_005f4e98
...
004bff33  MOV EAX,[0x005e1730]
004bff3a  PUSH EAX                  ; param_2 = DAT_005e1730 (unit index)
004bff3d  SHL ECX,0x5 / SUB ECX,EDX ; unit*31
004bff47  MOV EDX,[EAX+ECX*8+0x8c]  ; unit.currentHex (stride 0xf8, field @+0x8c)
004bff4e  PUSH EDX                  ; param_1 = unit.currentHex
004bff4f  CALL 0x004b7660           ; FUN_004b7660(unit.currentHex, DAT_005e1730)
```

`DAT_005e1730` is the already-annotated selected-unit global (`av.tsv`:
`input_SelectUnit`/`input_CycleUnitSelection`/`state_PlayModeSelectUnit` all
read/write it the same way).

*Selection rule — RESOLVED: "first-matching-org's highest-priority class",
not roster order, not literally "the HQ unit."* `FUN_00449cb0(side)`
(`00449cb0.c`) walks `g_OrgTable` (stride `0xe8`) outer-to-inner: for the
FIRST org where `org.side(+0x84) == side` AND `org.flag(+0xd4) ==
(DAT_004ec18c != 2)`, it scans that org's member units (membership tested
via `FUN_0044a350`, an org-chain lookup) in a FIXED, hardcoded
class-priority order — `UNITTYPE.TXT` class **4** ("Infantry HQ") first
(`00449cb0.c:25-49`), then 11 (`:52-74`), 12 (`:75-98`), the combined set
{7,8,9,10} (`:99-123`), then 2, 3, 6, 5, 1 in that order (`:124-243`) — and
records the array index of the FIRST successful match anywhere in that scan
into `DAT_005863e0` (a stride-3 array; index 0 = first hit, never
overwritten after the first write). `state_AdvanceTurnCampaign` then
commits `DAT_005e1730 = DAT_005863e0` unconditionally. For BULL1/
Confederate, the first org matching `side==0` has a class-4 unit — id 1003
"Potomac Army"/Beauregard — matching the oracle exactly. **Port fix**:
`findFirstPlayerUnit()` (`battle_screen.cpp:55`) needs to become "the first
`.ORG`-table-order org matching the player's side, then its
highest-priority-class member (class 4 preferred, falling through
11/12/{7,8,9,10}/2/3/6/5/1)" — not "first roster-order unit of the matching
side," which is what it did before this fix. **IMPLEMENTED, commit 88347a1**
(the Task 13 PR itself) — see the IMPLEMENTED pin above.

> **Wrong (Stage 35, #147):** the formula does explain the capture. Applied to BULL2H unit 1015 at (69,46), it gives scroll (63,43). Neither explanation (a) nor (b) below holds: the frame was the opening one, of a different scenario.

*Centring formula — RESOLVED (code-exact), but insufficient to explain the
Lookout Hill capture.* `FUN_004b7660(hexId, unitIdx)` (`004b7660.c`):
resolves `unitIdx`'s `currentHex` (since `unitIdx != -1` here, `param_1` is
overwritten anyway — the two pushed args carry the same hex redundantly),
splits to (col,row), then:
```
sVar1 = g_ViewportHalfSpanX;  sVar2 = g_ViewportHalfSpanY;              // full zoom
if (g_ZoomHalfFlag != 0) { sVar1 = DAT_005acad8; sVar2 = DAT_005acada; } // half zoom: 24,12 fixed
local_4 = col - (sVar1 >> 1);
local_8 = row - (sVar2 >> 1);
FUN_00432290(&local_4, &local_8);   // clamp to map bounds
state_SetMapScroll(local_4, local_8);
```
`g_ZoomHalfFlag` defaults to 0 (full zoom) at battle open — its only two
writers (`004c3ca0`, `state_ProcessMenuCommand` `004d03b0`) are both the
player-facing Zoom button/menu command, never touched by battle-start init
— so the full-zoom branch is what's live here. `render_ClampViewport`
(`0049fde0`) recomputes `g_ViewportHalfSpanX/Y` dynamically:
```
g_ViewportHalfSpanX = ceil((DAT_005f39a4 + DAT_005f2940) / g_HexStaggerX)
g_ViewportHalfSpanY = ceil((DAT_005f39a8 + DAT_005f452c) / (g_HexStaggerY * 2))
```
with the battle-open values `DAT_005f39a4=0x11=17`, `DAT_005f2940=0x27a=634`
(`0043cf20.c`), `g_HexStaggerX=53`; `DAT_005f39a8=0x1e=30`,
`DAT_005f452c=DAT_005f4de8+0x16a`, and `DAT_005f4de8=0` at battle start
(this doc's own Task 11 pin) so `DAT_005f452c=0x16a=362`,
`g_HexStaggerY=30`. This gives **`g_ViewportHalfSpanX=13`,
`g_ViewportHalfSpanY=7`** at battle open — NOT the `4/4` unitgfx.md's Q5 pin
recorded (that reading was taken in a different, smaller-viewport context;
`render_ClampViewport`'s own formula is what's live during a real battle).
So the real algorithm is **`scrollTo(selectedUnit.col - 6, selectedUnit.row
- 3)`** (13>>1=6, 7>>1=3) — a genuine, non-trivial correction over the
port's current `camera_->scrollTo(u.col, u.row)`
(`battle_screen.cpp:77`/`centerCameraOnFirstPlayerUnit()`, no offset at
all, placing the selected unit at the viewport's top-left corner instead of
roughly centred). **This is a real fix, worth landing regardless of the
paragraph below** — `Camera`'s `kCenterX`/`kCenterY` placeholders
(`camera.cpp`, `hex_geometry.h`) should become "half of
`render_ClampViewport`'s own span formula," not fixed literals.

Applying this exact formula to unit 1003 at (61,34) scrolls to (55,31) —
and this does **not** resolve the puzzle below: the vertical pixel gap
between hex (61,34) and hex (68,46) ("Lookout Hill", 12 rows apart, ~720px
at the confirmed 60px/row full-zoom pitch) is invariant under any pure
scroll translation — centring only redistributes ~9px of headroom around
the selected hex, nowhere near enough to pull a hex 720px away into a
480px-tall viewport. Traced to the actual, disassembly-confirmed original
algorithm, the code **cannot** produce `13-battle-hud-selected-unit.png` as
captured. Two explanations remain, and only the live session can pick
between them: (a) the capture wasn't the pristine "immediately after OK,
before any other input" frame Step 1 assumed (most likely — some scroll
input may have happened in between and wasn't recorded), or (b) something
about the selection/hex resolution differs from what's traced here in a way
this static pass didn't catch. **Queued for Step 2**: with Andy driving,
watch `g_CameraScrollCol`/`g_CameraScrollRow` and `DAT_005e1730` (debugger
watch, or the game's own coordinate readout if any) in the single frame
right after the OK click, before any key/mouse input.

> **Wrong (Stage 35, #147):** the unit identification below is not unique across scenarios. BULL2H unit 1015 is also "Potomac Army" under Beauregard (LDR 1000), with the same stats and MP 18, and its start hex is 6946 = (69,46), beside the "Lookout Hill" label. The shot is BULL2H, so the two hexes the writeup cannot reconcile are one unit's hex and its neighbour.

**CAMERA CENTRING (`kCenterX`/`kCenterY`) — BLOCKED, do not guess [Step 1
original writeup below; superseded by the PARTIAL verdict above but kept
for the evidence chain].** This
was the task's headline goal (battlefield.md's own "Open items" pointed at
13-*.png for exactly this derivation) and it did NOT resolve cleanly.
Evidence chain:
  - `13-battle-hud-selected-unit.png`'s selected unit is unambiguous: WHITE
    hex outline (`(255,255,255)` sampled directly — battlefield.md's own
    "selected friendly unit's outline turns white" rule), boot number 18,
    ammo 0, boxed strength 31, panel text "P.G.T. Beauregard" / "Potomac
    Army". Cross-referenced against BULL1.UDT: **exactly one** unit whose
    leader resolves to "P.G.T. Beauregard" (LDR id 1000) — id 1003,
    `name="Potomac Army"`, `unitTypeId=2001` (UNITTYPE.TXT: "Infantry HQ",
    the mounted-officer class — matches the art), `movePoints(field 15)=18`
    (exact match to the oracle's boot number), `hexId(field 12)=6134` →
    (col 61, row 34). This is a rock-solid unit identification, not a
    guess.
  - The label text visible immediately beside that same white-outlined hex
    in the same screenshot is "Lookout Hill" (confirmed via a zoomed crop —
    unambiguous, not a misread). BULL1.MLB id 1021 = "Lookout Hill";
    scanning every hex for `labelId==1021` finds exactly one match: (col
    68, row 46). The label-scan mechanism itself is trustworthy (see the
    van Pelt farm/Stone Bridge cross-check above, and this session directly
    rendered our own engine near (65,42) and saw "Lookout Hill" appear in
    the expected place, screenshotted, not committed).
  - **The two hexes (61,34) and (68,46) cannot both appear in one 640×480
    viewport.** `dRow=12`; with the CONFIRMED-correct stagger constants
    (`kYHalf=30`, i.e. 60px/row), scrolling the camera to (61,34) directly
    (`Camera::scrollTo(61,34)`, exactly `centerCameraOnFirstPlayerUnit()`'s
    current code) places hex (68,46) at screen y=745 — 265px below the
    480px viewport, off-frame. Empirically confirmed: rendering BULL1 at
    scroll (61,34) shows "Cub Run" (a real, nearby label, hex 63,35) with
    no "Lookout Hill" anywhere in frame.
  - **Conclusion**: this rules out `centerCameraOnFirstPlayerUnit()`'s
    current assumption — `scrollTo(selectedUnit.col, selectedUnit.row)` —
    as the original's actual algorithm; no additive `kCenterX`/`kCenterY`
    constant on top of that formula can reconcile the two hexes (the gap is
    geometric, not a translation). The original's true initial-camera rule
    is unknown: candidates include a scenario-authored default viewpoint
    independent of the selected unit (plausible — Lookout Hill is a
    genuinely significant, literally-named high-ground map feature, a
    sensible place for a scenario designer to default the view to) or some
    other reference entirely. **Do not implement a `kCenterX`/`kCenterY`
    guess from this data** — a wrong guess would look plausible and silently
    corrupt every other camera position. Queued for the Step 2 live
    session: with Andy driving, immediately after clicking OK on the turn
    modal (before ANY other input), note (a) the exact hex the game
    scrolled to/centred on and (b) whether it matches the selected unit's
    own hex at all.
  > **Wrong (Stage 35, #147):** shot 12 belongs to the BULL2H session (shots 13-23). BULL2H places
    Evans' Brigade (1006) at 4126 = (41,26), beside Stone Bridge (42,26), with Bartow's Brigade (1017)
    at (41,27) and Case's Engineers and Pendleton's Bn (both 4129) close by. The pair is most likely
    Evans and Bartow at their start hexes; not checked pixel by pixel.
  - Secondary, WEAKER anecdotal data point (not relied upon): the two
    blue-outlined (i.e. merely at-rest, NOT selected — confirmed by
    sampling `(0,0,245)`, not white) Confederate units next to "Stone
    Bridge" in `12-battle-open-turn-modal.png` were initially assumed to be
    "Evans' Brigade" (historically posted at Stone Bridge) by association
    only; BULL1.UDT's Evans' Brigade (id 1006) is `hexId=6837` → (68,37),
    nowhere near Stone Bridge's (42,26), and no unit at all has an `hexId`
    within a generous 6-hex radius of (42,26). Since the modal is still
    open in this shot, NO unit is selected yet, so this pair's identity was
    never actually confirmed (unlike the white-outline case above) — could
    easily be some other, unnamed Confederate unit legitimately stationed
    there. Recorded for completeness only; do not treat as a second
    confirmed instance of the camera-centring mystery.

> **Stage 35 (#147):** the oracle's selection is BULL2H unit 1015 ("Potomac Army", the same HQ as
> BULL1's 1003). The ported rule picks 1015 in BULL2H and 1003 in BULL1 (`battle_screen_test.cpp`
> "the Confederate opening auto-selects Potomac Army").

**SELECTION LOGIC — IMPLEMENTED (Task 13 Step 1.5 pin; ported commit
88347a1).** Full rule, disassembly evidence, and the exact port fix are
recorded in the CAMERA CENTRING entry above (same
`state_AdvanceTurnCampaign`/`FUN_00449cb0` call chain covers both
questions) — short version: "the first `.ORG`-table-order org matching the
acting side, then its highest-`UNITTYPE.TXT`-class-priority member," not
roster/file order. `BattleScreen::findFirstPlayerUnit()` now implements
this (`battle_screen.cpp`), with ONE pinned deviation from the literal
disassembly: the outer echelon filter (Corps vs. Division, driven at the
real address by `DAT_004ec18c`) is fixed to Corps level unconditionally
rather than reading that global. (The reason first given here — that
`DAT_004ec18c` is a scenario-editor-only setting no battle-load code writes —
is wrong: the scenario `level=` key writes it; see the Stage 15 correction
below. The Corps-level choice stays a recorded deviation pending #42 /
Stage 16.) Its raw static value (0) would algebraically select Division
level, which a direct BULL1.ORG/BULL1.UDT check rules out for the pinned
oracle outcome (unit 1003 "Potomac Army" fails the Division-level ancestry
test and only matches at Corps level). See `findFirstPlayerUnit()`'s own
citation for the full argument. Original Step 1 writeup kept below for the
evidence chain.

**CORRECTION (Stage 15 T1, 2026-11-18): the "no battle-load writer" claim
above is wrong.** `DAT_004ec18c` is the scenario's `.SCF`/`.SAF` `level=`
key. `loader_ReadScfMetadata` (`00471f80`) compares the key with `"level="`
(`0x4ed974`, raw `47213d..47214b`) and stores `atoi(value)` at struct
`+0x834` (`472163 mov [ebp+0x834], eax`). `loader_ReadNscScenario` passes
the struct base `0x4eb958` (`40517c push 0x4eb958; 405181 call 0x471f80`),
and `0x4eb958 + 0x834 = 0x4ec18c`. The `.SAF` reload path writes it too
(`save_ReadSafState` `0040a990`). Corpus: 147 files `level=2`, 68 `level=3`;
BULL1 is 2. Evidence: `re/export/stage15-evidence/hist-gate-findings.txt` §A3,
`hist-raw-level-writer.txt`, `hist-xref-4ec18c-by-function.txt`. What the
`findFirstPlayerUnit` echelon filter should do with the real value (BULL1 = 2)
is Stage 16 work (#42); the deviation above is unchanged until then.

**SELECTION LOGIC — confirmed bug, fix deferred [Step 1 original writeup].**
The oracle's initial
auto-selected unit (id 1003, "Potomac Army"/Beauregard, movement 18 — see
above) is the ARMY-HQ-class unit (`UNITTYPE.TXT` class 4, "Infantry HQ"),
which sits at roster/file position 22 — NOT roster position 19
(id 1000, "Bonham's Bde", the numerically-first Confederate `.UDT` row).
`BattleScreen::findFirstPlayerUnit()` (battle_screen.cpp) currently returns
the first roster-order unit matching `side`/`hexId`/`arrivalTurn` — which
picks id 1000, the wrong unit, confirmed by running the harness with no
selection override (auto-select lands on "Bonham's Bde", not "Potomac
Army"). The likely correct rule is "the HQ/Army-class unit" (or similar),
not "first in file order", but the exact original algorithm wasn't chased
via Ghidra this task (out of Step 1's pixel-diff budget) — **not fixed**;
flagging `findFirstPlayerUnit()` as needing a Task 10/11-style RE pass
before the PR, or explicit confirmation from the live session.

**STRENGTH NUMBER — IMPLEMENTED (Task 13 Step 1.5 pin; ported commits
88347a1, d68c658, 3046aaa).** The panel's boxed strength number is a real
per-unit formula, verified exact against all five corpus pairs below, and
now landed as `displayedStrength()` (`battle_hud.h`/`.cpp`), called from
`render()` in place of the old `std::to_string(unit.men)`.
`UnitRecord::u7`/`u8` (.UDT fields 7/8) are promoted to typed columns
(`roster.h`/`.cpp`) to feed it. `d68c658` adds the min-1 floor clamp
(`FUN_00475180:21-23`) spec review caught was still missing, and corrects
`re/types.h`'s reversed `strength`/`origMen` offsets — surfacing the
men-vs-origMen ambiguity this section's own OPEN QUESTION note (below)
records, resolved by direct disassembly (commit `a919869`) to `origMen`,
not `men`. `3046aaa` lands that: `displayedStrength()` reads `u.origMen`
(the min-1 guard keyed the same way), so the boxed number is a TOE-scaled
badge fixed at the unit's authorized strength, not a live casualty count —
invisible today (every BULL1 corpus pair has `men == origMen` at turn 1)
until Stage 6 combat lets the two diverge. **SUPERSEDED, see the "REVERTED
(Stage 6 Task 11 Step 3b)" note further below** — the `origMen`/`men`
field-identity swap this section's own "CORRECTION" note (below) flags was
itself corrected: `displayedStrength()` reads `u.men` again as of Task 11.

*Painter located*: `FUN_0049d120` (`unitbox.c`, dispatches on the panel
sub-element message id `0x34b`/`0x34e`, inside Task 11's already-pinned
`0x34a..0x35c` id range) draws the four figurine icons, then the boxed
number at the LAST (4th) figurine slot:
```
uVar3 = FUN_00475180(iVar6);                              // iVar6 = unit index
_sprintf((char *)&DAT_005f2950,&DAT_004ed338,uVar3);
FUN_004d6520(&DAT_005f2950, ..., param_4 + 0x73, param_5 + 0x30, 3, 0, 0);
```
(`0049d120.c:121-125`) — `param_4+0x73` is the SAME x-offset the 4th
figurine icon (`local_10[iVar4]`) is drawn at two lines earlier
(`0049d120.c:117-120`), confirming this is the "last figurine slot carries
a boxed strength number" battlefield.md's own Bottom-bar section describes.

*Formula* — `FUN_00475180(unitNum)` (`drlsupp.c:0x33a`, `00475180.c`,
disassembly-confirmed at `00475180`-`0047524a` since the decompiled C's two
`FILD`-based terms are easy to mis-transcribe by hand):
```
displayed = round( f(rec[+0x74]) * f(rec[+0x78]) * rec[+0xbc] )
f(x) = (x + (100.0 - x) * 0.25) * 0.01
if (0 < rec[+0xbc]) and (displayed < 1): displayed = 1   -- FUN_00475180:21-23
```
Data constants `DAT_004ea3d0=100.0`, `DAT_004ea3d8=0.25`, `DAT_004ea3e0=0.01`
— **note**: Ghidra's own `getBytes()` read of that `.rdata` span returned
all-zero (a project/analysis artifact, not the real content); the actual
values were recovered by parsing `gamefiles/WIN95/Cwg2.exe`'s PE section
table directly (RVA→file-offset, then reading the raw bytes), which is
unambiguous and matches the FPU disassembly's arithmetic exactly.
`rec[+0xbc]` is **`origMen`** (starting strength), not `men` (current
strength) [SUPERSEDED: `+0xbc` is current men, per the CORRECTION block
below (2026-07-11 dyntrace) and `docs/formats/udt.md`] — this section's own OPEN QUESTION note below was open when this
paragraph was first written; it's now ANSWERED by direct disassembly, see
below. At turn 1/pre-combat `men == origMen` for every BULL1 pair this
section verifies, so the corpus table further down reads the same either
way — the field identity only matters once Stage 6 combat lets the two
diverge. `rec[+0x74]`/`rec[+0x78]` are integer fields loaded via `FILD` (not yet
named in `types.h` — they sit inside `Cwg2UnitRosterRec`'s `unk_0x4[0x88]`
gap); corpus cross-check below identifies them as **`.UDT` columns 7 and
8** (two of `udt.md`'s five "org/health/quality/exp stat cluster"
candidates — this doesn't yet say which two of the four named stats they
are, only that they're columns 7/8 positionally). `FUN_00475250`, the
helper both `FILD`-product terms funnel through, decompiles as an oddly
duplicated `__ftol()` in both branches — **it rounds to nearest (x87 FISTP
default), it does not truncate toward zero**; the naive truncate reading
(which this task tried first) reproduces only 2 of 5 pairs. A final guard
(`FUN_00475180:21-23`, not in this section's first writeup — added on
spec-review follow-up) floors the result to 1 whenever the record's own
strength/men field is positive but the rounded product is below 1 — a
living unit never displays 0, only a genuinely destroyed one
(`rec[+0xbc] == 0`) does. Implemented (see this section's own IMPLEMENTED
pin above for commit refs).

**OPEN QUESTION — ANSWERED (Task 13 follow-up, direct disassembly
re-check, 2026-07-09): the formula reads `origMen`, not `men`.** Re-ran
`ghidra_run.sh` against the same scratch `DumpDisasm.py` used for the
selection/camera chain, listing `00475180` fresh (disassembly reads raw
instruction bytes off the binary — it is NOT affected by whatever label/
type `re/types.h` currently has applied, unlike a decompile, which was the
whole reason this needed a live re-check rather than another decompile
read):
```
004751f5  FILD dword ptr [ECX + 0x74]     ; u7 (unchanged from the original pin)
004751f8  FLD  double ptr [0x004ea3d0]
004751fe  MOV  ECX,dword ptr [ECX + 0xbc] ; <-- the third multiplicand's load
00475204  FSUB ST0,ST1
00475206  MOV  dword ptr [ESP + 0x4],ECX
...
0047521b  FIMUL dword ptr [ESP + 0xc]     ; integer-multiplies by the value just loaded from +0xbc
...
0047522c  MOV  ECX,dword ptr [0x007d0fc0]
00475232  CMP  dword ptr [ECX + ESI*0x1 + 0xbc],0x0   ; the min-1 floor guard reads the SAME +0xbc field
```
The literal displacement is **`+0xbc`** in both the multiplicand load and
the min-1 floor guard (`FUN_00475180:21-23`) — consistent, not a one-off.
Per `loader_ReadUdtUnits`'s code-confirmed mapping (`00405ff0.c`, cited in
`types.h`'s current, corrected `Cwg2UnitRosterRec`: `.UDT` field 20 "men" →
`+0xb8`, field 21 "origMen" → `+0xbc`), **`+0xbc` is `origMen` — the
unit's starting/authorized strength, not its current casualty-adjusted
strength.** [SUPERSEDED: `+0xbc` is current men, per the CORRECTION block
below (2026-07-11 dyntrace) and `docs/formats/udt.md`] The boxed panel number is a TOE-scaled organization-size badge
computed off `origMen`, and does not move as the unit takes losses in
battle. This is a real behavioral divergence from the port's current
`displayedStrength()` (`battle_hud.cpp`), which uses `unit.men` (current
strength, `+0xb8`) — that was the reasonable-but-wrong guess flagged in
this section's own earlier writeup. **IMPLEMENTED, commit `3046aaa`**:
`displayedStrength()` now reads `u.origMen` (and its min-1 floor guard
keys on `origMen` too), matching this disassembly exactly.

Also re-verified the other two `g_UnitDataTable` reads in the same
function while in the raw bytes, so the whole formula is now
instruction-verified end to end, not just decompile-read: `u7` at
`FILD dword ptr [ECX + 0x74]` (`004751f5`) and `u8` at
`FILD dword ptr [ECX + 0x78]` (`004751dc`) — both match this section's
original pin exactly, no change there.

*Verified exact against all 5 corpus pairs* (`BULL1.UDT`, direct file
parse — `u7`/`u8` are 0-indexed field 7/8 per `udt.md`'s field table):

| unit | u7 | u8 | men | formula (unrounded) | round | oracle |
|---|---|---|---|---|---|---|
| Potomac Army | 80 | 79 | 43 | 30.7934 | 31 | 31 |
| Case's Engineers | 80 | 82 | 200 | 147.05 | 147 | 147 |
| Evans' Brigade | 80 | 78 | 1100 | 780.725 | 781 | 781 |
| Pendleton's Bn | 78 | 83 | 152 | 110.7377 | 111 | 111 |
| Porter's Brigade | 77 | 81 | 3700 | 2625.4506 | 2625 | 2625 |

5/5 exact — not a coincidental fit (the pre-rounding values land within
±0.5 of the target in all five cases, and the formula is derived from the
disassembly, not curve-fit to the data).

**Port fix**: `battle_hud.cpp:363`'s `std::to_string(unit.men)` needs
replacing with `round(((u7*0.75+25)*0.01) * ((u8*0.75+25)*0.01) * unit.men)`.
Needs `UnitRecord`'s columns 7/8 (currently unpromoted `u7`/`u8` per
`udt.md`) plumbed through to the port's roster type. **IMPLEMENTED, commit
88347a1** (the Task 13 PR itself) — see the IMPLEMENTED pin above.

**CORRECTION (Stage 6 Task 4.6 dyntrace, 2026-07-11) — the `+0xb8`/`+0xbc`
swap this section's own "OPEN QUESTION — ANSWERED" paragraph settled
(commit `3046aaa`, badge reads `origMen`, a fixed TOE-size display) is now
itself corrected the other way, on stronger evidence.** A live memory dump
across a real turn-2 attack (Radford's CavBde vs Boone's Sharpshooters,
`re/extracted/dyntrace-2026-07-11/`) shows `+0xbc` — the exact offset
`FUN_00475180`'s disassembly reads as its third multiplicand and its own
min-1 "never show 0 unless destroyed" floor guard — is the field that
DROPS with real combat losses (Radford 676→646, Boone 117→112), while
`+0xb8` stays static across the same attack on both units. The disassembly
this section cites was not wrong about the literal offset (`+0xbc` really
is what `FUN_00475180` reads, re-confirmed byte-for-byte); it was wrong
about which `.UDT` field that offset holds — see `re/types.h`'s corrected
`Cwg2UnitRosterRec` and combat.md's "Dyntrace 2026-07-11" section for the
full reasoning (the min-1 guard only makes semantic sense testing a
mutable current-strength field: a destroyed unit's CURRENT men hits 0, its
static `origMen` never does). **Consequence: the boxed strength badge is
most likely a LIVE casualty-count display, not a fixed TOE badge** — every
BULL1 corpus pair in this section's own table has `men == origMen` at
turn 1 (explicitly noted above), so nothing here actually distinguishes
the two readings; only a multi-turn, post-combat corpus can. **Flagged,
NOT fixed here** (out of scope for a notes-only RE pass): a later engine
task should re-verify `displayedStrength()` (`battle_hud.cpp`, commit
`3046aaa`) against a live post-combat capture and very likely revert it
from `u.origMen` back to `u.men` (`UnitRecord::men`, `.UDT` column 20).

**REVERTED (Stage 6 Task 11 Step 3b).** Confirmed against the port itself
(not just re-cited from this note): `displayedStrength()` now reads
`u.men`, matching the dyntrace's own "live casualty display" reading. A
scripted-casualty fixture (`battle_hud_test.cpp`, Radford's CavBde's own
676→646 drop) shows the badge dropping in step, and every existing corpus
assertion still holds unchanged (BULL1 is turn-1/pre-combat, `men ==
origMen` there, so the switch is invisible on that particular corpus —
exactly as this section predicted). `fire_estimate.cpp`'s own independent
organizationStrength call (Task 11's other new consumer) makes the SAME
`men`-not-`origMen` choice, for the same reasoning plus its own corroborating
evidence (gameplay.md Sec.8's "attacking decreased FP" observation).

**STRENGTH NUMBER — corrects this doc's own earlier claim [Step 1 original
writeup, ratio table kept below — the "not a simple multiplier" framing was
right, the formula above is what it's a multiplier OF].** The Task 11
pin above ("battlefield.md 'Bottom bar'") asserted the bottom panel's boxed
strength number "matches `.UDT` men" — **this is wrong**, checked against
five independent oracle/`.UDT` pairs this task:

| unit | oracle box | raw `.UDT` men (field 20) | ratio |
|---|---|---|---|
| Potomac Army (Beauregard) | 31 | 43 | 0.721 |
| Case's Engineers | 147 | 200 | 0.735 |
| Evans' Brigade | 781 | 1100 | 0.710 |
| Pendleton's Bn | 111 | 152 | 0.730 |
| Porter's Brigade | 2625 | 3700 | 0.709 |

Every oracle value is LOWER than raw `men` by a roughly-consistent
(0.709–0.735) but not exactly constant ratio — not a simple multiplier, not
a different raw `.UDT` field (checked every field of all five raw rows for
an exact match; none exists). `battle_hud.cpp:363` currently draws raw
`unit.men` directly, which is measurably wrong on every data point above.
The real formula (probably a class/type-dependent "men → displayed
strength" conversion in `UNITTYPE.TXT` or a related table) needs Ghidra
chasing — **not fixed this task**; flagged for follow-up RE, this doc's own
Task 11 claim corrected here so it stops being cited as verified.

**HUD LAYER — code-exact, oracle-pixel cross-check inconclusive.** The
bottom-bar/panel/button rects (Task 11 pin above) are Ghidra-code-exact,
not pixel-derived, so they carry their own evidence independent of any
oracle screenshot. Attempted a pixel cross-check anyway and hit a blocker
worth recording: **`13-battle-hud-selected-unit.png`'s four corners are
pure black** (`(0,0,0)`), meaning this capture set includes OS window
chrome (rounded corners at minimum) around the actual game content, not a
clean crop of the 640×480 canvas — so `imageWidth/640, imageHeight/480` is
NOT a safe per-shot scale (compounding Task 10.5's own non-uniform-scale
warning). A minimap-window-based calibration attempt (the minimap's
game-pixel rect is code-exact: `{300,40,242,177}` for BULL1's 80×55 map)
found the minimap's right edge apparently flush with the oracle image's
own right edge, which is geometrically inconsistent with a full 640-wide
capture (there should be a further 98px of visible terrain to its right) —
this calibration wasn't resolved this task. **Do not pixel-diff these
oracle PNGs' HUD chrome against absolute coordinates without first solving
each shot's true content bounding box** (a rounded-corner-aware crop
detection, or another code-exact reference rect for calibration). Verdict:
**MATCH (code-exact provenance, not newly pixel-verified)** — no evidence
of a bug, but also no new pixel confirmation; the calibration blocker is
itself the finding.

**UNIT LAYER — untested this pass (blocked by the same camera-centring
gap).** Composing a scene with a specific selected unit visible alongside
oracle content requires knowing the true camera position, which Step 1
could not pin down (see above). Task 9's draw-order/marker-offset logic is
unchanged from its own Ghidra citations and dedicated unit tests
(map_renderer_test.cpp) — no new evidence for or against it this task.
Known, already-documented divergences (outline/VP-flag chrome absent,
figurine/portrait/terrain-thumbnail art deferred) still apply and were not
re-litigated.

**No code changes made this task.** Every concrete lead (camera centring,
selection logic, strength formula) needs either new Ghidra RE or a
live-session observation before a safe fix — see `docs/superpowers/plans/
2026-07-08-stage5-battle-rendering.md` Task 13 Step 2. Full test suite
re-run clean (405/405) with a clean `git status` at the end of this
session — nothing here changed engine or test code.

**Large-scenario check (GETTY2H)**: no oracle capture exists for a
large-map scenario despite the plan's Step 3-row-7 recommending one — the
screenshot index (10–22 above) is BULL1-only; battlefield.md's "100×100-
class map facts from the same session" line is a leftover pointer with no
corresponding image. Rendered GETTY2H headlessly through the harness as a
structural-only check (loads, scrolls, clamps without crashing) — no
pixel oracle to diff against. Flag for the live session if a large-map
capture is wanted before the PR.

## Road/river/rail connectivity investigation (Stage 5, 2026-07-09/10)

Andy reported roads not connecting between hexes on a live BULL1 run (stubs/
curves with wrong orientations where the original shows continuous roads).
Investigated end-to-end; **did not find a safe, evidence-backed code fix** —
recorded here so the live session doesn't re-walk the same ground.

**Pinned: how the original selects a road/river/rail's art cell — it is
NOT computed at battle-render time.** TILEINFO.TXT rows (`docs/formats/
tileinfo.md`) carry per-row 7-digit connectivity-pattern columns (`Pattern`,
`Road pat`, `Coast`, `Stream`, `Rail`, `Wall`, `Fort`, `Rocky Knoll`) matched
by the pattern.c auto-tiler (`FUN_00411fb0`, digit-compare helper
`FUN_00499010`, wildcard digit `9`) — but this matcher is invoked ONLY from
scenario-editor mutation paths (`FUN_00411bd0`/`FUN_00411d60`, pattern.c,
both `util_AssertFail`-guarded to editor-only param values and both writing
the resolved id back into the LIVE in-memory hex record before any save).
The **battle-render path never calls it**: `render_DrawMapHex` (`00442890`)
reads the hex's already-cached `baseTileRowIdx`/`overlayTileRowIdx` (set
once at scenario load by `FUN_00412950`'s plain `row.id == hex.tileId`
linear search — the same mechanism `TileInfoTable::rowForId` ports) and
blits that exact cell — no neighbor lookup, no pattern re-match. **In other
words: road/river/rail connectivity is baked into the shipped `.MHX`
`tileId`/`list3` overlay ids at map-authoring time**, and a faithful port
only needs the direct id→cell lookup this port already has
(`TileSet::cellForTileId`, `MapRenderer::renderTerrain`'s overlay loop) —
confirmed no runtime auto-tiling is missing from Task 7.

**Empirical check (real BULL1 corpus, current MapRenderer, scratch harness
— not committed, matches the same technique camera.h's Task 7 Step 6 note
already used and pins as a precedent):** rendered several regions of real
BULL1 terrain, including the exact van Pelt farm / Stone Bridge area
12/13/19/22-*.png cover. Roads, rivers, road/river bridges (the white
curved-bridge icon), and a farm's zigzag rail fence all render **fully
connected**, matching the oracle captures closely. This rules out a
general connectivity regression in the current `MapRenderer`/`TileSet`/
`Camera` code — the id-resolution, cell-grid arithmetic (`gridCell`,
shared by `TileSet`/`ModifierCells` since `2e48828`), and column-major
overlap draw order (`HexGeometry`'s odd-column +30px stagger) all check out
against real data.

**Found a genuinely broken-looking case: a railroad line (TILEINFO
`Description`="Rail", page 11, ids ~800-857) running roughly hex(0,40) to
hex(28,54) in BULL1 renders as disconnected, oddly-angled segments** —
visibly different from every road/river case checked (scratch crop, not
committed). Traced as deep as this task's budget allowed without finding a
port-specific cause:
- The raw `.MHX` `list3` values for these hexes match this port's parsed
  values exactly (checked against the raw file directly) — not a parser
  bug.
- `TileInfoTable::rowForId`'s first-id-wins resolution is a non-issue here:
  TILEINFO.TXT has **zero duplicate numeric ids** corpus-wide (checked).
- The individual rail cells, extracted and viewed in isolation (scratch
  `dump_cell` tool, not committed), are short curve pieces that often do
  NOT reach their 70×60 bounding rect's edges — plausibly by design (a
  hex's art doesn't need to fill its rectangular bounding box, only the
  hexagon inscribed in it), which could explain the segmented look as
  shipped-art geometry rather than a port defect — but this isn't provable
  without a live A/B against the original engine.
- Chased the one real, already-documented divergence from the original in
  this area — `MapRenderer::renderTerrain`'s page-8 (`TerrFx&0x100`, water)
  overlay compositing is simplified (skips `render_ComposeAnimTileCell`'s
  soft-edge blend against two unrecovered lookup tables,
  `DAT_005aafb4`/`DAT_005abaf4`) whenever a hex's `.MHX` field 4 is nonzero
  — confirmed BULL1 hex(17,47), a rail-over-stream crossing, has field
  4=11100 (nonzero), so the original *would* take the composite path there
  and this port doesn't. But re-reading `render_ComposeAnimTileCell`
  (`00442c70`) shows the blend only reshapes the WATER overlay's own edges
  against the surrounding base terrain — it runs BEFORE the rail overlay
  draws on top in the same slot loop, and doesn't touch the rail overlay's
  own (already-opaque) pixels. Mechanically this does not explain a broken
  rail line, though it's a real, separate fidelity gap worth closing later
  (needs the two lookup tables recovered from the binary).
- Checked whether the missing `render_DrawMapHex` calls this port doesn't
  implement (`FUN_004b7e20`, `FUN_0045ae60`, `FUN_004b8a20`, `FUN_004b7f80`
  — mostly debug/HUD text overlays gated on unset `DAT_004f2e*` toggles,
  drawing at fixed origins with no camera/HexGeometry offset) could be
  drawing missing "connector" art at hex edges: `FUN_0045ae60` is the one
  candidate with map-relevant drawing (gated on `.MHX` fields 7/8/18 at
  hex-record `+0x30`/`+0x98`), but every BULL1 hex checked along the rail
  line has `field8=[0,0]` (both of `FUN_0045ae60`'s gating flags zero), so
  it would draw nothing at these hexes even if implemented — ruled out as
  this bug's cause with real data, not by assumption.
- No oracle screenshot covers this part of the map (12-22-*.png are all
  the Stone Bridge/Lookout Hill/van Pelt farm area), so there's no ground
  truth to diff against without running the original.

**Recommendation for the live session:** run the real `Cwg2.exe` (Win95)
side by side with `--scenario BULL1` at this rail line
(`hex(7,41)`-`hex(13,45)` is a good short stretch) and screenshot it. If
the original ALSO shows this segmented look, it's shipped-art geometry and
this port already matches it — close as not-a-bug. If the original shows a
continuous line, the fix is almost certainly recovering
`render_ComposeAnimTileCell`'s two blend tables (`DAT_005aafb4`/
`DAT_005abaf4`) from the binary and wiring the page-8 compose path into
`MapRenderer::renderTerrain` for real, since that's the one confirmed,
already-documented divergence in this exact area — even though the
mechanical trace above doesn't yet show how it reaches the rail overlay's
own pixels; a live A/B might reveal a fold-in this task's static analysis
missed (e.g. the compose pass could be re-coloring/darkening the whole
70×60 cell including subsequent overlay draws' destination alpha/ink
state, not just the water overlay's own source pixels — `FUN_00443870`'s
full parameter list wasn't traced this task).

**Not changed this task:** no rendering code touched for this
investigation (the only code change in this task's commit is the
`MapHex::u16`→`terrModIdx` rename, unrelated to connectivity, and the
minimap notes above).

## Round-2 rail connectivity — mechanism confirmed as baked tile art, not a vector overlay (Stage 5, 2026-07-10)

**Capture identification (#156).** Both `24-oracle-union-bar-and-rail.png`
and `25-oracle-rail-connected-getty-area.png` show **BULL2H**. Both right
panels show Irvin McDowell, Army of NE VA. In both UDTs unit 2005 has
leader 15504 and 18 movement points. Its starting hex is 7520 in BULL1
and 7720 in BULL2H. Both MHX records have terrain word 513, so the road
thumbnail (cell 13) alone cannot decide this.

Both minimaps show the same deployment. In screenshot pixels, start at
(784,168) for shot 24 or (784,410) for shot 25. Each map cell spans six
pixels per axis at this scale. Check blue markers in even columns to
avoid the stagger. For example, the blue square at (976,192) in shot 24
and (976,434) in shot 25 gives (32,4). The corresponding opening Union
positions in the two UDTs give the following comparison.

| Unit | Both captures | BULL2H | BULL1 |
|---|---|---|---|
| 2009 Franklin | 3204 | 3204 | 7620 |
| 2010 Boone | 3206 | 3206 | 7616 |
| 2011 Wilcox | 3402 | 3402 | 7816 |
| 2017 Palmer | 3009 | 3009 | 7819 |
| 2001 Schenck | 4625 | 4625 | 7326 |
| 2000 Keyes | 5623 | 5623 | 7327 |
| 2003 Richardson | 6837 | 6837 | 7722 |

Shot 24 shows the road and bridge by the Warrenton Turnpike label.
Shot 25 keeps the panel selection but moves the viewport southwest
to the continuous diagonal rail line with regular crossties across
fields, a road and tree clusters. Hunted for a runtime vector/polyline line-drawer
as the live-session brief hypothesized — **found none**: searched every
decompiled function name and the extracted strings corpus for line-drawing
primitives (Bresenham/DDA/PutPixel-style loops), and re-traced
`render_ComposeMapWindow`'s (`0045d100`) full frame-composition call chain
(the only candidate insertion point between terrain and unit draws,
`FUN_004b7a40`) — that function is the move-range hex-tint overlay, unrelated
to rail.

**Pinned instead: `TILEINFO.TXT`'s `Rail` column (col 12, record `+0x44`,
4 comma sub-fields, 7-digit neighbor-connectivity code) is the exact same
kind of per-tile connectivity pattern as `Road pat`/`Coast`/`Stream`**
already established for roads/rivers above — confirmed by directly reading
the column (e.g. tile 858 = `1001001`, tile 854 = `1000101`). In both maps, MLB label 1011
("Warrenton Turnpike") anchors at 7420 and 1031 at 0236 (MHX field 9).
The label in shot 24 cannot locate the rail in shot 25. Shot 25's
viewport covers part of the previously flagged (0,40)–(28,54) segment.
All 33 rail hexes there have identical MHX field 3 overlay lists in
BULL1 and BULL2H (rail IDs 850, 851, 854, 857, 858 and 859). The later
rail investigation below therefore still applies to this capture.

**Confirmed the auto-tiler cluster is editor-exclusive, closing the loop
the earlier writeup left open.** Traced `FUN_0045ae60`'s sibling gating
fields precisely this time: the loader's per-field switch
(`loader_ReadMhxHexGrid` `00413d10`) shows fields 7/8/18 (checked by the
earlier writeup) land at hex-record `+0x3c`/`+0x40`/`+0x98` — **not** the
bimodal "7-digit code, else 0" fields (11/13/14/15, at `+0x74`/`+0x7c`/
`+0x80`/`+0x84`) mhx.md already flags as the likely per-side connectivity
encoding. Chased every consumer of that second group instead: a 20-function
cluster at `0x4a19f0-0x4a6a00` whose own embedded debug strings name the
source file **`patconn.c`** ("pattern connectivity" — `004a2d80.c:63`,
`004a3140.c:65`, etc.), reached *only* through `FUN_004159f0`'s scenario-
editor tool-mode dispatcher (`switch(DAT_004f237c)`, cases 7/8/9/10/11/13/15
= river/road/rail/wall/fort-family painting tools, each pre-gated by
`FUN_004a19f0`). This is the same kind of editor-only mutation path already
established for `FUN_00411bd0`/`FUN_00411d60` (pattern.c) — the battle-render
lane never reaches `patconn.c` either. **There is no rail-specific vector
renderer anywhere in the binary**; rail connectivity is baked tile art,
selected once at map-authoring time by the same mechanism as roads/rivers,
exactly as the general rule already states.

**Re-examined the flagged BULL1 segment's raw data with this confirmed.**
Dumped all 33 hexes along hex(0,40)-(28,54) carrying a rail id (`list3`
overlay slot in every case) and their `Rail` patterns directly from
`BULL1.MHX`/`TILEINFO.TXT`: the sequence is a rhythmic, clearly hand-
authored chain — id 858 (`1001001`) repeated for the diagonal run,
interleaved every ~3 hexes with an 854/859 (`1000101`/`1101000`) pair at
the row-step "elbows" — not scrambled or mismatched ids. This is evidence
*against* a corrupted-data explanation for the disconnected look in the
port, though it doesn't by itself prove geometric connectivity (that would
need decoding the pattern digit→hex-direction convention from the
neighbor-scan side of `patconn.c`, not done this pass).

**Verdict: Q1 mechanism ANSWERED (baked tile art, not a vector overlay) —
the specific disconnected-look bug at hex(0,40)-(28,54) is UNRESOLVED but
narrowed.** Since the data looks legitimate and the selection mechanism is
proven correct elsewhere (roads/rivers, and now confirmed rail exists as
the same kind of tile), the remaining bug is most likely this port's own
cell-blit/placement code at that specific hex range, or the already-
documented page-8 `render_ComposeAnimTileCell` gap (rail-over-stream
crossing at hex(17,47), still unrecovered — needs `DAT_005aafb4`/
`DAT_005abaf4`). No oracle capture exists yet for hex(0,40)-(28,54)
specifically; recommend a direct render/compare of that exact segment with
the current `MapRenderer` as the next, decisive step (the mechanism
question no longer blocks it).

## Round-2 live-session findings (Stage 5, 2026-07-10): portrait id, "ammo" number, figurine sheet, camera mystery

### Leader portrait graphic id — ANSWERED: `.LDR` field 11

`ldr.md`'s field-11 candidate ("range 0-46, 47 distinct... not corroborated
by a join") is now **corpus-verified, 2 for 2, exact**: it's the leader's
own portrait/graphic id into the same `CLEADER.LBM`/`ULEADER.LBM` 43×54
14-column grid (`col=gfx%14, row=gfx/14`) `ui_LoadLeaderPortrait`
(`0041de70`) already uses for the briefing screen (Task 10.5).

| leader | `.LDR` id | field 11 | `.SCF` supreme-commander gfx id | match |
|---|---|---|---|---|
| P.G.T. Beauregard | 1000 (`BULL1.LDR`) | 21 | `BULL1.SCF` `r_leader_gfx_id=21` | exact |
| Irvin McDowell | 15504 (`BULL1.LDR`) | 39 | `BULL1.SCF` `u_leader_gfx_id=39` | exact |
| J.J. Archer | 10091 (`GETTY2H.LDR`) | 20 | *(no SCF entry — per-unit leader, not supreme commander)* | predicts grid cell (col 6, row 1) |

Two independent, exact corpus matches against a value pinned a different
way (`.SCF`'s own supreme-commander fields) is not coincidental — field 11
is unambiguously the portrait id, for both supreme commanders AND ordinary
per-unit leaders (confirmed the mechanism generalizes via Archer, whose
portrait is visible in `27/28-oracle-gettysburg-*.png` but has no `.SCF`
cross-check since only the two supreme commanders get one). **Port fix**:
promote `LeaderRecord::u11` → `portraitGfxId` (`roster.h`/`.cpp`, `ldr.md`),
and index the already-loaded `CLEADER.LBM`/`ULEADER.LBM` grid per-unit the
same way the briefing screen does, keyed off the selected unit's
`leaderId` → `.LDR` join (already pinned, udt.md field 6).

**Boot number = MP, dynamically confirmed (Stage 6 Task 4.6 dyntrace,
2026-07-11).** The panel's boot number source (record `+0xa0`, cited above)
was already pinned as movement points from static `.UDT` col-15
cross-checks (udt.md). A live dump directly observes the value change with
real play: Radford's CavBde read `18` at turn 2 open, then `8` after a
7-hex cavalry move — a 10-point drop over 7 hexes (~1.4 MP/hex average),
consistent with `state_ComputeHexMoveCost`'s per-hex terrain-weighted cost
(orders.md §3) rather than a flat 1-MP-per-hex model. The point confirmed
here is simply that `+0xa0` is the field that moves, live, with movement —
not a new pin, an independent dynamic confirmation of the existing one.

### The "ammo" HUD number — REFRAMED: it isn't a stored field, it's a live combat-firepower estimate

There is **no `.UDT`/`WEAPON.TXT` field** that reproduces the panel's
second stat-column number (rifle/cartridge icon). Checked every one of 35
`.UDT` fields on 5 corpus rows against the observed values (Archer 18,
Porter 40, Evans 6, Pendleton 4, Beauregard/Potomac Army 0, McDowell 0)
plus every `WEAPON.TXT` column (Full Supply, Range, Supply/Weapon Cost,
per-year availability) for the units' own weapons — no exact or scaled
match anywhere.

*Painter located* (`FUN_0049d120`, same function that draws the boot
number and boxed strength badge, `unitbox.c`): after the boot number
(record `+0xa0`, at `y+7`), a second number is drawn at `y+0x2f`/`x+10`
from `bVar1 ? FUN_00465b50() : FUN_00465df0(unitIdx)` — **not** a table
read. Both functions:

- gate on a per-unit runtime flag (record `+0x9c`; returns 0 immediately
  if unset — matches the leader/HQ-unit-always-shows-0 pattern),
- reuse `FUN_00475180` — **the same formula already pinned for the boxed
  strength badge** — as their base term,
- multiply it by weapon-table lookups (`g_WeaponTable`, range field at
  `+0x5c`), a terrain/distance factor (`FUN_004664c0` against the
  "current"/`g_DefendingUnitNum` unit's hex), and a mounted/dismounted
  modifier (`unittype class==5 && +0xb0==1`),
- clamp the final result to `[0,99]`.

This is architecturally the same family as `combat.md`'s already-pinned
FirePower system (FORMULA.C's `f_fire_power_*`, gated on unit `+0x68`
supply != 0) — a **live, per-frame combat-effectiveness preview against
the nearest/selected enemy**, not stored ammunition. It explains the data
directly: Beauregard/McDowell (HQ leader units, `WEAPON.TXT` "Palmetto
Pistol & Sword", `Range=0`) always show 0; front-line infantry with actual
muskets show nonzero, unit-and-context-dependent values. **Not
implementable as a simple field plumb-through** — the exact terrain/
distance sub-formula wasn't decoded to `combat.md`'s level of rigor this
pass (out of budget); this is a Stage 6 (combat) dependency, not a Stage 5
data gap. Recommend leaving the port's placeholder as-is until Stage 6
ports `FUN_00465df0`/`FUN_00465b50` (or the equivalent) for real, rather
than faking a number from `.UDT` data that was never the source.

### Figurine strip — selection rule ANSWERED, sheet source still a dead end

> **Superseded (Stage 31):** the tier table below is wrong (the three ladders differ) and the sheet is not a dead end: it is WEAPPART.LBM. See `re/notes/unit-panel-strip.md`.

`FUN_0049d120` draws 4 figurine slots via `FUN_0049dc70` (leftmost,
`x+0x20`), `FUN_0049dbb0` (`x+0x3c`), `FUN_0049daf0` (`x+0x58`), and
`FUN_0049da50` (rightmost, `x+0x73` — the "mounted officer" card that also
carries the boxed strength number, per the already-pinned strength-badge
citation above it). All four read `g_UnitDataTable[i].unk_0x4 + N` — this
resolves to **record-absolute offset `N+4`** (`unk_0x4` is itself a field
at row offset `+0x4`, not a separate pointer; confirmed by cross-checking
`FUN_0049da50`'s `unk_0x4+0x5c` against udt.md's independently-pinned
"unitTypeId resolved index @ record `+0x60`" — `0x5c+4==0x60`, exact):

| slot (x-offset) | selector | source (record-absolute) | field | bucketing |
|---|---|---|---|---|
| 1 (`+0x20`) | `FUN_0049dc70` | `+0x74` | `.UDT` field 7 (`u7`) — same input as the strength badge | 4 tiers by value (~0-40/41-60/61-86/87-99), +4 if turn-schedule "night" flag |
| 2 (`+0x3c`) | `FUN_0049dbb0` | `+0x78` | `.UDT` field 8 (`u8`) — same input as the strength badge | same 4-tier+night scheme |
| 3 (`+0x58`) | `FUN_0049daf0` | `+0x7c` | `.UDT` field 9 (`u9`) — one past `u8`; constant `90` in every BULL1 row sampled, so the bucketing wasn't corpus-distinguishable this pass | same 4-tier+night scheme |
| 4 (`+0x73`) | `FUN_0049da50` | `UNITTYPE.TXT` row `+0x60` (col 14, "4th dude") | per-unit-**type**, not per-unit | clamp `[0,13]`, +13 if night |

So the first three figurine icons are literally the same "org/health/
quality" stat cluster (`udt.md` fields 7-9) already known to drive the
boxed strength number, re-used as a 4-tier visual condition indicator per
slot (8 frames each with the day/night doubling); the 4th is a fixed
per-unit-type "class card" art index. This is implementable now for the
*selection logic*, modulo the actual art.

**Sheet source: unresolved, dead end this pass.** The frame-byte tables
(`local_10`/`c`/`8`/`4`, populated per-side from `DAT_004f2d08`..
`DAT_004f2d58`) feed `sprite_PutSprite(frame, &DAT_00582120, ...)`.
`DAT_00582120` is reused identically by an unrelated screen
(`FUN_0042fa10`, same 4-slot/x-offset convention) and by `FUN_00455140`
(a roster/quality-icon strip), confirming it's a shared "unit-class icon
sheet" — but its actual load site (a `loader_ResolveDataFile("*.lbm", ...)`
call that registers `&DAT_00582120`) wasn't found anywhere in the
currently-decompiled shard set. Searched every `.lbm` string referenced by
a function in unitbox.c's address range (`0x499000-0x49e000`): only
`weap_sml.lbm`/`weap_big.lbm` (`ui_LoadWeaponPortraits`, `0049a820` — a
different, combat-report weapon-icon sheet) and `terrain.lbm`/
`nterrain.lbm` turned up. Recommend a fresh Ghidra xref search on the raw
address `0x582120` rather than the decompiled-shard corpus, which
evidently doesn't cover the loader function.

**Bonus, unblocks a separate deferred item**: `terrain.lbm`/`nterrain.lbm`
(day/night pair, same `g_TurnScheduleIndex`-flag selection as the tile
sheets) is confirmed as the unit panel's **terrain-thumbnail** art source
— `FUN_0049b760` ("Unable to allocate terrain portrait buffer",
`unitbox.c:0x1f2`) decodes it and cuts a 9-column grid of 71×30px
(`0x47×0x1e`) cells. Per-unit cell selection (which of the grid's cells a
given hex's terrain maps to) wasn't traced this pass.

### Minimap viewport and the BULL2H opening (#155)

The original paints the white frame in `00432050` after the overview blit
in `004317e0`. It reads the scroll column and row at `43207d..432097`,
bounding the near corner at zero. It adds the active zoom's span to the
scroll at `432099..4320c4` (13 × 7 or 24 × 12, see [map-zoom.md](map-zoom.md)).
The far corner is limited to the last map indices at `4320c6..4320ee`.
Both corners pass through `00432190` at `43211a` and `432146` with zero
offsets. It splits each hex ID and triples each coordinate (`4321a2..4321ca`).
`SetRect` and `FrameRect` at `432171` and `432182` use exclusive right and
bottom bounds. The port keeps the final content clamp in deviations row 1.

Both captures are at 2×. Measure from the first terrain pixel, excluding
the grey client border. The frame coordinates below include both endpoints.

| BULL2H capture in `re/oracle` | Terrain origin | White frame | Native offset | Native size |
|---|---|---|---|---|
| `13-battle-hud-selected-unit.png` | (790,418) | (1168,676)–(1245,717) | (189,129) | 39 × 21 |
| `23-oracle-post-ok-confederate.png` | (788,414) | (1166,672)–(1243,713) | (189,129) | 39 × 21 |

Dividing the native offset by three gives scroll (63,43) in both shots.
The earlier row estimates used the wrong origin. At the same scroll the
old port drew (186,126) at 42 × 33 because it included the renderer's extra
scan cells. The corrected frame starts at (189,129) and measures 39 × 21.
Opening the menu leaves the scroll and span unchanged.

The selected Potomac Army is BULL2H unit 1015 at hex 6946. Centring on
(69,46) gives (63,43). The BULL1 identification and scenario-authored
viewpoint in the historical analysis below were superseded in Stage 35
(#147). See [unit-panel-strip.md](unit-panel-strip.md).

#### Historical measurement (superseded by #147 and #155)

Measured the true camera viewport directly from this capture's own minimap
sub-image, self-calibrated against the minimap's own panel bounds (oracle
px `(788,412)`-`(1267,737)` = the full 80×55 BULL1 map — this sidesteps
the black-corner/window-chrome scale ambiguity the earlier "HUD LAYER"
pixel cross-check got stuck on, since it only uses ratios *within* the
minimap sub-image, never the oracle image's absolute scale). The white
selection rectangle spans hex columns **~63-76, rows ~44-51** (a ~13×7-hex
box — matching `g_ViewportHalfSpanX/Y=13/7`, the already-pinned full-zoom
span, almost exactly).

Reverse-solving that viewport's top-left corner (~hex(63,44)) through the
already-pinned centring formula (`scrollTo(refHex.col-6, refHex.row-3)`)
gives a reference hex of ~(69,47) — matching **"Lookout Hill"**
(`BULL1.MLB` id 1021, anchored at hex(68,46) by the earlier investigation)
within 1 hex, inside this measurement's own pixel-rounding precision.
Beauregard/Potomac Army's own hex (61,34, confirmed via the panel's exact
stat match) is nowhere near this viewport.

**Verdict: confirms explanation (a)** from the earlier investigation's
"BLOCKED, do not guess" writeup — the post-OK camera in this capture uses
a **scenario-authored default viewpoint independent of the selected
unit's position**, run through the same half-span centring formula
already pinned, not a bug in that formula and not an artifact of a stale
capture. This settles the mystery with a pixel measurement instead of a
guess. **Still open**: where the default-view hex is stored. Checked
`.SCF` (12 known keys) and `.MPF` (3 known keys) for a candidate field —
neither has an obvious "default view" key, and hex(68,46)'s own `.MHX` row
shows nothing distinguishing it from its neighbors besides the label
anchor itself. **Do not implement a per-scenario hardcoded guess** (e.g.
special-casing Lookout Hill's hex) — recommend tracing the actual post-OK
call site (`state_AdvanceTurnCampaign` / whatever calls
`FUN_004b7660` right after the modal closes) for a literal hex source
next.

## Round-3 Ghidra chase (Stage 5, 2026-07-10): figurine sheet load site (dead end, now precisely characterized) + camera mystery reframed

Two targeted follow-up chases, both using fresh raw-disassembly/xref work
(`re/scripts/ghidra_run.sh` + scratch `XrefChase.py`/`ByteScan.py`/
`ReadRecords.py`/`RangeScan.py`, session-scratchpad only, same precedent as
the strength-formula/camera-formula sessions above) rather than trusting the
decompiled-shard corpus, since both prior dead ends were flagged as possibly
hitting the corpus's coverage gaps.

### Figurine sprite sheet (`DAT_00582120`) — DEAD END, but now proven structural, not a corpus-coverage gap

> **Wrong (Stage 31):** `FUN_004554b0` loads `weappart.lbm` and `FUN_00455140` slices it into `DAT_00582120`; the xref scan listed that `PUSH 0x582120` caller as a consumer. See `re/notes/unit-panel-strip.md` "The sheet was never a dead end".

**Verdict: cannot be found by static analysis at all; this isn't a "search
harder" gap, it's provably outside what Ghidra's static analysis can
resolve.** Three independent, increasingly strict searches all agree:

1. `getReferencesTo(0x00582120)` — the same technique that already found the
   real loader for the sibling `g_UnitCells` case (`sprite_LoadUnitSprites`
   004d8c30 shows up cleanly as `ADD EAX,0x507430`, a computed-offset write
   inside a loop, confirming this xref technique **does** catch loader
   writers when they exist) — returns **only the 33 known consumer
   `sprite_PutSprite` reads**, in the same 6 functions round-2 already found
   (`FUN_0042fa10`, `FUN_0047ad20`, `FUN_00455140`, `FUN_0049d120`,
   `FUN_004cc540`, plus its sibling sheet `DAT_005815d0` pulls in a 7th,
   `FUN_004cc100`/`ui_ButtonBar1WndProc`/etc.). Zero writers.
2. A **raw 4-byte pattern scan of the entire program image** (`ByteScan.py`
   — searches every memory block, not just instruction operands, so it also
   catches an address sitting as plain data in an untyped lookup table that
   Ghidra never recognized as a pointer) for the literal bytes `20 21 58 00`
   finds the exact same 33 hits and nothing else, anywhere in `.text` or
   `.data`. Repeated for the sibling `DAT_005815d0` (107 hits, same
   pattern — all in the already-known consumer functions, e.g.
   `ui_ButtonBar1WndProc`, `FUN_004554b0`, `FUN_004cca60`, etc.) with the
   same result: **no writer exists as a literal address anywhere in the
   binary.**
3. **Sanity check against a known-working sibling in the exact same address
   region**: `g_UiOverlaySpriteRecords` (`005812f0`, render.tsv-confirmed —
   feeds `render_DrawUnitOutline`, `render_DrawHexGridOverlay`,
   `render_RedrawHexUnits`, i.e. the friendly/enemy unit hex-outline and
   grid-overlay art, indisputably live every frame in normal play) shows the
   **identical signature**: dozens of consumer `PUSH 0x5812f0` reads, zero
   writers of any kind. This proves the "no writer found" result isn't
   specific to the figurine sheet or a fluke of an under-covered corpus
   region — it's a general property of this whole family of
   `sprite_PutSprite`-format record-array globals (`base+idx*0x24`:
   width@+8, height@+0xc, transparency@+0x10, count@+0x1c, pixels@+0x20 —
   render.tsv's own `sprite_PutSprite` 004b4530 citation) clustered in
   `0x580000`-`0x584000`.

**Ruled out "compiled-in static array" directly.** Read the raw PE section
headers of `gamefiles/WIN95/Cwg2.exe` by hand (independent of Ghidra):
`.data` is `VA=0xeb000 VSize=0x2f5420` but `RawSize=0x16400` — i.e. only the
first ~91 KB of this merged 3 MB `.data` block is backed by real file bytes;
the rest (including `0x582120`, which lands at raw-section offset `0x97120`,
far past the `0x16400` boundary) is the PE loader's zero-filled tail, exactly
like BSS. `ReadRecords.py` confirms Ghidra's own loaded image agrees: every
field of the first 12 frame records at both `0x582120` and `0x5815d0` reads
as literal zero (width/height/transparency/count/pixelPtr all `0`). So the
sheet is **not** pixel data baked into the executable — it is genuinely
runtime-populated memory, for a feature the oracle *proves* renders
correctly (see below), by code this static pass cannot locate.

**Why static analysis can't find it, and what would**: since x86 can't
reference a 32-bit address without embedding it as a literal *somewhere*
(even `LEA reg,[base+idx*scale]`-style computed addressing embeds `base` as
an immediate), and no such immediate exists anywhere in the program for
`0x582120`/`0x5815d0`/`0x5812f0`, the destination must be a value that's
never a compile-time constant in the compiled code at all — most plausibly
either (a) a data-driven `{filename, dest}` table read and dispatched by a
fully generic loop where `dest` for this row is *data*, not an instruction
operand (ruled out as **data**, since the byte scan covers `.data`/`.rdata`
too — unless the table itself is populated by yet another indirection), or
(b) the address is simply this build's *deterministic, but not
compile-time-constant*, return value of the game's own allocator
(`FUN_004de010`) for one specific call in a fixed startup sequence — which a
literal-search can never resolve because it's a runtime fact, not a static
one. **This dead end needs dynamic tracing to close** (a debugger hardware
watchpoint on write access to `0x00582120` while running the real game,
e.g. under Wine + gdb, or a DOSBox/86Box debug build) — not another Ghidra
pass. Flagging for whoever picks this up: don't re-run the same static
techniques, they're now proven exhaustive for this address family.

**The feature is real and does render** (worth confirming, since a "dead
loader" reading could otherwise be mistaken for "cut/vestigial content"):
`re/oracle/13-battle-hud-selected-unit.png` and
`23-oracle-post-ok-confederate.png` both clearly show three near-identical
gray-uniformed standing-soldier figurine icons plus a fourth
red-mounted-officer card in the bottom panel, exactly matching round-2's
already-pinned selection rule. So `sprite_PutSprite`'s `Error PutSprite(21)`
assert on a null pixel pointer (which the record's current all-zero state
would trigger) evidently never fires in real play — reinforcing that a real,
successful write happens before first draw; this pass simply couldn't locate
it statically.

### Camera "Lookout Hill" mystery — REFRAMED: the centring formula is fully vindicated; the real question is narrower and different

> **Wrong (Stage 35, #147):** the formula reading below is right; the "relocation" is not. Shots 13 and 23 are BULL2H, where Potomac Army is unit 1015, authored at 6946 = (69,46) next to Lookout Hill (6846). Nothing moved it. The BULL1 facts below (unit 1003 at 6134, hex 6846 empty) are true of BULL1 and irrelevant to these shots.

**Re-verified the pinned disassembly from scratch** (fresh `DumpDisasm.py`
run over `state_AdvanceTurnCampaign`, not trusting the earlier transcript) —
byte-for-byte identical to the citation already in this document:

```
004bfeff  MOV EAX,[0x005f3164]      ; g_CurrentPlayer
004bff05  CALL 0x00449cb0           ; FUN_00449cb0(g_CurrentPlayer)
004bff12  MOV [0x005e1730],EAX      ; DAT_005e1730 = DAT_005863e0 (selection commit)
004bff17  CMP dword ptr [0x005e1730],-0x1
004bff1e  JLE 0x004bff61            ; skip camera entirely if selection == -1
...
004bff33  MOV EAX,[0x005e1730]
004bff3a  PUSH EAX                  ; param_2 = DAT_005e1730 (unit index)
004bff40  MOV EAX,[0x007d0fc0]      ; EAX = g_UnitDataTable
004bff47  MOV EDX,dword ptr [EAX + ECX*0x8 + 0x8c]  ; unit.hexId (record+0x8c)
004bff4e  PUSH EDX                  ; param_1 = unit.hexId
004bff4f  CALL 0x004b7660           ; FUN_004b7660(unit.hexId, DAT_005e1730)
```

No register-provenance surprises, no circular-label trap this time — the
call really is `FUN_004b7660(unit.hexId, unitIdx)`, and `unitIdx` is
provably not `-1` here (the `JLE` guard at `004bff1e` would have skipped the
whole block). Inside `FUN_004b7660` (`004b7660.c:18-20`), since
`param_2 (unitIdx) != -1`, `param_1` is **unconditionally overwritten** by
`g_UnitDataTable[unitIdx].currentHex` (the exact same record-relative `+0x8c`
field, re-read fresh) before the centring math runs — so the two pushed
args really do carry the same value redundantly, exactly as round-2 already
established. **There is no second, hidden call site and no alternate
"default viewpoint" argument anywhere** — checked every caller of
`FUN_004b7660` (22 total) and of `state_SetMapScroll`/`render_ClampViewport`
across the whole binary via xref search; none of them fire between
`loader_ReadNscScenario`'s scenario-load call to `state_AdvanceTurnCampaign(0)`
and the oracle's captured frame.

**The actual new finding: images 13 and 23 are the same situation, and it's
not a camera bug at all.** Both oracle captures show the selected unit's
**white hex-selection outline drawn directly on the Lookout Hill hex**, not
merely "the camera loosely centred nearby" — the mounted-officer figurine,
the boot/strength numbers (18/31), and the panel text
("P.G.T. Beauregard"/"Potomac Army") all match unit 1003 exactly, and that
white outline sits right on the hex under the "Lookout Hill" label. Since
`FUN_004b7660` centres on `g_UnitDataTable[unitIdx].currentHex` — the *same*
field the sprite renderer itself uses to place the unit's own icon — a
camera/sprite mismatch is structurally impossible here: **wherever the
camera centres, the selected unit's own sprite is drawn there too, by
construction.** The formula was never the bug.

**So the real, narrower mystery: unit 1003's live `+0x8c` hexId at the
moment of this call is `(68,46)`, but its *scenario-authored* position is
provably `(61,34)`** — cross-checked two independent ways, not a
mis-decode:

- `BULL1.UDT` row for id `1003` ("Potomac Army"): field 12 (`hexId`,
  code-confirmed at record `+0x8c`, udt.md) = `6134` → col 61, row 34.
- `BULL1.MHX` hex `6134`'s own field 10 (`list10`, the independently-pinned
  "units placed on this hex" field, mhx.md) = `1003,0,` — the **map data
  agrees** with the roster file: unit 1003 starts at (61,34). Hex `6846`
  ("Lookout Hill", `.MLB` id 1021 anchor, confirmed by its own field 9) has
  an **empty** occupant list (`0,0,`) — no unit is scenario-authored to
  start there.
- Ruled out "wrong unit" as an explanation too: no other `BULL1.UDT` row has
  `leaderId=1000` (Beauregard) or `hexId=6846`, and unit 1003's own
  `unitTypeId` (2001, `UNITTYPE.TXT`) is class **4** ("Infantry HQ") — the
  exact class `FUN_00449cb0`'s selection scan checks first, consistent with
  everything else already pinned.

So **something moves the unit (or directly overwrites its live `+0x8c`
hexId) between scenario load and this camera call** — 12 columns/12 rows in
one step, which is far beyond a normal single-turn move (`movePoints=18`
boot number aside, that's a per-turn budget, not a same-turn-zero jump of
this distance) — most plausibly a one-time "HQ initial deployment" pass
specific to class-4/HQ units that isn't yet in the decompiled corpus, rather
than a bug. Checked every function called between the `.UDT` roster load and
the camera block on the `DAT_004ed160==1` (scenario-load) path for a direct
write to record offset `+0x8c` — `loader_ResolveRosterRefs` (00408b70),
`FUN_004ae240`, `FUN_004a6da0`, `FUN_004d9920`, `FUN_0044abe0`,
`FUN_004c08b0`, `FUN_004c0800`, `FUN_004317c0`, `FUN_00412bd0`,
`FUN_004c0070` — none of them reference offset `0x8c` at all. **Do not
implement a per-scenario hardcoded guess or a "scenario-authored default
view field"** (there isn't one — `.SCF`/`.MPF`/`.NSC` were already checked
by round-2 and this pass found no alternate call site that would even read
one). The next productive step is dynamic: a debugger watchpoint on
`g_UnitDataTable[1003]`'s `+0x8c` field (or equivalently, the memory at
`g_UnitDataTable_base + 1003*0xf8 + 0x8c`) during scenario load would show
exactly which function relocates it and why — almost certainly a
class-4/HQ-specific placement rule the port should replicate rather than a
generic bug. Until then, the port's already-IMPLEMENTED formula
(`scrollTo(unit.col-6, unit.row-3)` reading the unit's *live* position, not
a scenario constant) is architecturally correct and needs no further
change — it will automatically track wherever a future HQ-placement fix
puts the unit.

Commit: this note only (`re(battle): battlefield.md — figurine-sheet dead
end re-characterized, camera mystery reframed as HQ-placement, not a
formula bug`).

## Round-4 axis/orientation re-audit (Stage 5, 2026-07-10): global transpose hypothesis REFUTED; minimap unit-spread reframes "HQ-deploy" as general, not HQ-specific

Andy's hypothesis, from fresh screenshots (`port-r4-roads-misaligned.png`,
`port-r4-minimap-terrain-dots.png`): our port's roads fail to join across
hexes while streams join fine, AND our port's minimap unit dots sit
mid-right while the real game's form a line from top-mid running down-left
— suspected to share one root cause, a col/row transpose somewhere in the
grid mapping. Chased this end to end, from the file formats through the
shard code through fresh pixel measurement of the oracle's own captures.
**Verdict: no transpose exists anywhere, in either codebase.** The two
symptoms are real but unrelated, and chasing them turned up a genuinely new,
previously uncharacterized finding about unit placement at battle start.

### 1. The complete col/row→screen chain, shard-cited end to end — no divergence found

Traced every link the live-session brief asked for, reading the actual
decompiled C (not summaries of it):

- **`render_HexIdSplit`** (`00484700.c`): `*col = hexId/100; *row = hexId%100`
  — trivial, unambiguous. `col` is the hexId's coarse (×100) component.
- **`render_HexToScreen`** (`00484800.c`): reads a precomputed per-hex
  `screenX`/`screenY` pair (`g_MapHexGrid[col*100+row].screenX/screenY`) and
  subtracts scroll; the writer of those two fields is still unlocated
  (unitgfx.md's own long-standing open gap), but `state_SetMapScroll`
  (`004845f0`, unitgfx.md Q5 citation) fixes the sign/axis unambiguously:
  `g_ScrollPixelX = 0x35*scrollCol - centerX`, `g_ScrollPixelY =
  0x1e*scrollRow*2 - centerY` — `scrollCol` feeds the X pixel term, `scrollRow`
  the Y term, not swapped.
- **`FUN_00431da0`** (minimap terrain sweep, called from
  `ui_DRLOverviewWndProc`): the OUTER loop runs `DAT_00518634` (=`.MPF`
  `ysize`, already pinned as the minimap window's own *height* divisor —
  "Task 11 pin" above) times, advancing the `g_MapHexGrid` cursor by stride
  `0x2a` (one hex record) per iteration and the minimap draw Y-coordinate
  (`local_58`) by 3 per iteration. The INNER loop runs `g_MapInfo` (=`.MPF`
  `xsize`, the window's *width* divisor) times, advancing the grid cursor by
  stride `0x1068` (=`100×0x2a`, i.e. the "column" stride implied by
  `hexId=col×100+row`) and the draw X-coordinate (`iVar7`) by 3 per
  iteration. So: **ysize-count loop → Y pixel, xsize-count loop → X pixel,
  inner-loop's grid stride matches `col`'s coefficient in the hexId
  formula.** No transpose — `col` drives X, `row` drives Y, exactly as the
  file-format docs already state.
- **`FUN_00432390`** (minimap unit-dot pass, called immediately after the
  terrain sweep from the same `FUN_00431da0`): stamps a 3×3 box at
  `FUN_004321d0`'s resolved `(x,y)` — the same pixel space the terrain sweep
  just built, so it inherits that function's col→X/row→Y mapping by
  construction.
- **`FUN_004b7660`** (camera-centring, already pinned "CAMERA CENTRING —
  RESOLVED" above) and **`render_ClampViewport`** (`0049fde0`): `local_4`
  (=`col`, from `render_HexIdSplit`'s first output) is offset by
  `g_ViewportHalfSpanX >> 1`; `local_8` (=`row`) by
  `g_ViewportHalfSpanY >> 1`. `g_ViewportHalfSpanX` is itself computed from
  `g_HexStaggerX` (53, the horizontal/column pitch) against the viewport's
  pixel *width* terms (`DAT_005f39a4+DAT_005f2940`); `g_ViewportHalfSpanY`
  from `g_HexStaggerY*2` (60, the vertical/row pitch) against the *height*
  terms. Column pitch ↔ width, row pitch ↔ height — consistent, no swap.
- **`input_ScrollMapView`** (`00484350.c`): arrow-key case 1/2 (up/down)
  move `g_CameraScrollRow` by ∓1; case 3/4 (right/left) move
  `g_CameraScrollCol` by ±1. Vertical keys move row, horizontal keys move
  col — matches intuition, not swapped.
- **`input_PixelToHex`** (`004748d0.c`, already ported source-exact per this
  doc's "Consequences" §4): outer loop runs over `local_10` seeded from
  `g_CameraScrollRow` (a ROW range) with inner loop over `iVar6` seeded from
  `g_CameraScrollCol` (a COL range); the grid pointer `piVar4` advances by
  `0x1068` (100 records = one column) as the COL loop steps — the identical
  stride signature `FUN_00431da0` already established for "col = the
  100-record stride axis."

Every one of these seven functions agrees, independently: **`col` is the
hexId's `/100` component and drives the screen/minimap X axis and the
viewport's width-derived half-span; `row` is the `%100` component and drives
the screen/minimap Y axis and the height-derived half-span.** There is no
function anywhere in this chain that reads `col` where the rest read `row`,
or vice versa.

### 2. The port's own code matches this chain exactly (read fresh, not assumed)

Read the actual engine source (not just the notes citing it) end to end:

- `HexGeometry::colOf(hexId) = hexId/100`, `rowOf(hexId) = hexId%100`,
  `absX(col) = kXPitch*col`, `absY(col,row) = kYHalf*(row*2+(col&1))`
  (`engine/src/battle/hex_geometry.h:37-43`) — `col`→X, `row`→Y, literally
  the same formula as `render_HexToScreen`'s citation above.
- `Camera(mapCols, mapRows)` is constructed as
  `Camera(model_.set.map.info.xsize, model_.set.map.info.ysize)`
  (`engine/src/shell/screens/battle_screen.cpp:257`) and
  `hud_.resetMinimap(xsize, ysize)` the same order
  (`battle_screen.cpp:266`) — `.MPF`'s `xsize` (mpf.md: "map width in hex
  columns") feeds `mapCols`, not `mapRows`.
- The minimap terrain/dot draw and `MapRenderer`'s own terrain draw both
  index the flat `.MHX`-order hex vector as
  `hexes[col*mapRows + row]` (`battle_hud.cpp:743,806`;
  `map_renderer.cpp:147,206,233`) — matching mhx.md's own corpus-verified
  file storage order ("column = i/ysize, row = i%ysize" ⇒ `i =
  col*ysize+row`, and `ysize == mapRows` here) exactly, not reversed.
- The minimap dot/terrain draw itself: `dx = content.x + col*kMinimapHexPx`,
  `dy = content.y + row*kMinimapHexPx` (`battle_hud.cpp:807-809,828-830`) —
  same axis assignment as `FUN_00431da0`/`FUN_00432390` above.

No transpose in the port either. Given both chains — seven independent
original-code call sites and four independent port call sites — agree with
each other and with the file-format docs, **the transpose hypothesis is
refuted at the code level**, not merely "not found this pass."

### 3. Pixel cross-check against the oracle's own captures — confirms the code reading, and catches a real calibration win

The live-session brief specifically flagged that the existing "Minimap unit
dots / viewport rect — RE-VERIFIED, no transpose found" pin (a few sections
above) rested on comparing our OWN rendered dots against our OWN `(col,row)`
data (internally consistent, not oracle-verified) plus a verbal description
of the oracle's diagonal direction — a fair critique. Redid this with actual
pixel measurement of the real oracle captures.

**Method**: `13-battle-hud-selected-unit.png` and
`26-minimap-comparison-oracle-vs-port.png` both contain a minimap sub-image
with unit dots in two exact, saturated colors — `(0,0,245)` (blue, matching
this doc's own earlier "sampling (0,0,245)" blue-outline citation) and
`(234,51,35)` (red) — stamped as compact ~6×6px blocks (3×3 native pixels at
this capture's ~2× scale, matching `FUN_004b4b50(...,3,3,...)`'s literal 3×3
stamp size exactly). Extracted every such block via a scratch
connected-component script (session-scratchpad, same precedent as prior
`compose_frame`/`decode_lbm.py` tools), clustered them into per-unit dot
centres, and converted to `(col,row)` using each image's own minimap content
origin/pitch (found by locating the gray title-bar band and the window
border directly in the pixel data — not eyeballed).

**Calibration self-check (this is the load-bearing new evidence): the WHITE
VIEWPORT RECTANGLE, measured the same way, lands at col≈63.5–76.3 /
row≈44.7–51.6 in `13-battle-hud-selected-unit.png`** — matching the
"Camera-after-OK mystery — SETTLED" section's already-published, completely
independently derived range ("hex columns ~63-76, rows ~44-51", reverse-solved
via `scrollTo(refHex.col-6,refHex.row-3)` from `23-oracle-post-ok-
confederate.png`, a DIFFERENT image) to within this measurement's own
rounding. Two unrelated measurement methods on two different screenshots
agree on the same `(col,row)` range for the same real-world camera position.
**Had `col`/`row` been transposed anywhere in this measurement's own
assumptions, this cross-check would not have lined up** — it is strong,
direct, oracle-grounded confirmation that `col→X, row→Y` is correct, not
just internally self-consistent.

**Dot-direction check**: the blue dot cluster runs from `(col≈38,row≈2)` at
its top down to `(col≈26,row≈15)` at its bottom — row increasing as col
decreases, i.e. **exactly the "top-mid running down-left" diagonal** Andy
described from watching the real game. This is the real oracle pixel data,
not a verbal description or our own render, so the earlier pin's weak-evidence
gap is now closed. Also discovered along the way: `13-battle-hud-selected-
unit.png` and `26-minimap-comparison-oracle-vs-port.png`'s oracle halves show
**the same dot pattern** (same cluster shapes, same approximate positions) —
superseding the prior "two independently captured sessions, not a same-instant
comparison" guess with a better explanation: `26-*.png`'s Union-side panel
(McDowell) most likely comes from a **right-click on an enemy unit** during
the SAME Confederate turn-1 session as `13-*.png` (this doc's own "Selection
model" section: right-click selects friendly OR enemy without ending the
turn) — not a separate Union play session.

### 4. New finding: the oracle's dots don't match `.UDT`'s raw hexId data at all — a real, general "deployment" gap, not an HQ-only one

> **Wrong (Stage 35, #147):** the shots are BULL2H, and the "not a scenario mixup" bullet is wrong. The five Bull Run `.UDT`s place their units differently. `BULL2H.UDT`'s start hexes span col 25-78 / row 1-53 (Confederate col 38-78 / row 24-53, Union col 25-77 / row 1-37), which fits the measured dot spread (col 25-79 / row 2-55); `BULL1.UDT`'s span col 59-78 / row 16-43. There is no deployment pass. Round-5 Target 1 below refutes it for BULL1 by dyntrace. §3's calibration (the same viewport measured on two shots) still holds.

Converting the oracle's measured dot `(col,row)` values and comparing
against `BULL1.UDT`'s own `hexId` field (col=hexId/100, row=hexId%100, all
43 rows, both sides, regardless of `arrivalTurn`) turned up something the
transpose investigation didn't expect: **they don't match, at all, for
any unit.** `BULL1.UDT`'s 43 units (side 0: ids 1000-1023; side 1: ids
2000-2018) sit in a tight box, col 59-79 / row 16-43 — Confederate lower
(row 31-43), Union upper (row 16-30), both hugging the map's right edge.
The oracle's measured dots span col 25-79 / row 2-55 — nearly the map's
FULL extent. Ruled out the obvious alternatives before concluding this is
real:

- **Not a scenario mixup**: all five `BULL1`/`BULL2H`/`BULL3`/`BULL4`/`BULL5`
  `.MPF`s share the identical 80×55 map and description string, and all
  five `.UDT`s have exactly 43 rows — so a wrong-file mixup wouldn't even
  change the picture qualitatively. And `13-*.png`'s selected unit already
  has a rock-solid, multi-field identification as `BULL1.UDT` id 1003
  (boot/strength/leader-name all exact matches, established earlier in this
  doc) — the roster really is `BULL1`'s own.
- **Not an `.ORG`-vs-`.UDT` mixup**: `FUN_00432390`'s per-unit stride
  (`iVar4 = iVar4 + 0xf8`) is the already-established 0xf8-byte `.UDT`
  roster record size (unitgfx.md Q2), not an `.ORG` record's — the loop
  really is walking placed units, not command-tree nodes (which in any case
  carry no independent hex field — checked `docs/formats/org.md`, no such
  column).
- **Not a stale/later-turn capture**: `13-*.png` is the pinned, single-input
  "immediately after the turn-1 modal's OK, before any other input" frame
  (same call chain as the disassembly-verified selection/camera block cited
  above in this doc) — this mismatch exists at the very first rendered
  frame, turn 1, before the player has moved anything.

**Port-side confirmation, not just oracle-side**: rendered our OWN engine
(`--screenshot`, BULL1, turn 1, unmodified `af65bae`) and measured its own
minimap dots the same way — they land EXACTLY on the raw `.UDT` positions
(tightly clustered col 59-79/row 16-43, visibly nothing like the oracle's
much wider spread). This matches Round-2's own already-verified "dot math is
an exact match for `.UDT` data" finding (that finding was correct, as far as
it went) but now shows what it actually proves: **the port faithfully draws
whatever position `.UDT` gives it, with no deployment/relocation step at
all** — and the oracle evidence above shows the original does NOT simply
draw units where `.UDT` says.

**This generalizes the Round-3 "camera mystery reframed" finding** (a few
sections above), not contradicts it. That section found ONE unit (id 1003,
Potomac Army/Beauregard) whose live `+0x8c` `currentHex` (68,46, "Lookout
Hill") diverges from its `.UDT`-authored `hexId` (61,34), and guessed "most
plausibly a one-time HQ initial deployment pass specific to class-4/HQ
units" — reasonable from single-unit evidence. The minimap-wide-spread
finding here shows this can't be HQ-specific: dozens of ordinary units on
both sides are affected (the whole 43-unit roster reads as spread across
nearly the full map in the oracle, not just the one HQ). **Broaden the
conclusion: this is a general scenario-start deployment/placement pass,
not an HQ-only rule.** Still unlocated in the decompiled corpus (same class
of gap as the figurine-sheet dead end — `loader_ReadNscScenario`/
`state_AdvanceTurnCampaign`'s own call tree was already checked for a direct
`+0x8c` writer and came up empty; the next step is the same kind of dynamic
watchpoint trace already recommended, just swept across several units'
`+0x8c` fields instead of only unit 1003's).

**Also directly refutes the live-session brief's alternative hypothesis**
("a parsimonious explanation: our axis assignment is wrong somewhere, the
original never relocates anything, and the camera really does center on
(61,34)-as-the-original-numbers-it"): the measured viewport rectangle
(col≈63.5-76.3/row≈44.7-51.6, §3 above) does NOT match what a
(61,34)-centred camera would produce (`scrollTo(61-6,34-3)=(55,31)` predicts
a viewport around col 55-68/row 31-38 — a completely different box, off by
~8-13 hexes on both axes from the measured one). The original's camera
really does land on (68,46)/Lookout Hill, not (61,34) — confirmed twice now,
independently, by two different pixel measurements on two different
screenshots. There is no axis-assignment error to blame this on.

**Port implication (flagged, not fixed — this needs the same dynamic RE
this doc already recommends for the single-unit case, now scoped wider,
before a safe fix is possible)**: `engine/src/gamedata/roster.cpp:53`
(`u.hexId = fieldInt(t, r, 12)`) loads the raw, never-relocated `.UDT`
position for every unit; `BattleScreen::centerCameraOnFirstPlayerUnit()`
(`battle_screen.cpp:148-149`) and the minimap dot draw
(`battle_hud.cpp:807-809`) both consume it as-is. The camera formula itself
needs no change (it already reads `u.hexId` live, so a future deployment fix
upstream of it "just works," per this doc's own existing note) — but
`Unit`/`UnitRecord`'s notion of "starting position" is currently wrong for
what looks like a large fraction of the roster, and the minimap (and,
presumably, the main-map unit layer, Task 9) will keep looking wrong until
whatever deployment algorithm the original runs at scenario load is found
and ported. **Do not guess a deployment algorithm from this data alone** —
same standard this doc already applies to the single-HQ-unit case.

### 5. Road misalignment (`port-r4-roads-misaligned.png`) — transpose ruled out; root cause NOT pinned

Since §§1-2 rule out a transpose anywhere in the codebase, whatever causes
this image's "roads fail to join, streams join fine" look has to be
something else. Examined the image directly rather than assuming the
team-lead brief's framing:

- The image actually shows **two visually distinct linear features**, easily
  conflated at a glance: (a) a clearly continuous, solid tan road crossing
  the stream via a plank/stone bridge icon — reads as correctly joined on
  both banks; (b) a separate diagonal run of short, evenly-spaced tan
  dash-marks in the upper-left, structurally different from (a) — individual
  disconnected strokes, not a continuous stripe. Feature (b)'s look is a much
  closer visual match to a `TILEINFO.TXT` zigzag rail **fence** (`Wall`
  column) than to a `Road`/`Road pat` overlay — this doc's own "Road/river
  connectivity investigation" section already confirmed a farm's zigzag rail
  fence renders correctly as a naturally-segmented pattern in this exact
  engine, which could easily be mistaken for a "broken road" by an eye
  expecting a solid line. Not confirmed (no landmark in the crop pins the
  exact hex — see below), but a plausible, evidence-consistent alternative
  to "connectivity bug."
- Tried to locate this exact scene in the `BULL1` corpus for a same-hex A/B.
  `TILEINFO.TXT`'s `Road/Bridge` family (ids 808-815, 827) appears at
  exactly **one** hex in the whole map: `hexId 6426` (col 64, row 26).
  Rendered the surrounding area with the current build
  (`--scroll 60,23 --screenshot`, af65bae) — the road/river/bridge crossing
  there is fully connected, no dashing, under current code. This specific
  bridge does not reproduce the reported symptom, so either the reported
  scene is somewhere else on the map, or (less likely, given the extensive
  prior connectivity investigation) it's specific to a hex/overlay
  combination not covered by this spot-check.
- The image's own aspect ratio (1314×830) matches the OTHER hand-cropped
  `port-r4-*.png` captures (`giant-star-bug.png` 416×370,
  `panel-numbers.png` 2000×256), not the `--screenshot` dev flag's native
  640×480 — confirming it's a manual crop from a live SDL run, not
  reproducible from the image alone via `--scroll`/`--screenshot`.

**Verdict: transpose is not the cause (none exists, full stop, per §§1-2).
Root cause NOT pinned this pass** — best-supported alternative is a fence
misread as a broken road; a residual possibility is genuine forest-overlay
occlusion of a short road segment, for which the already-flagged, still
-unrecovered page-8 `render_ComposeAnimTileCell` blend-table gap (this doc's
earlier "Road/river/rail connectivity investigation" section) remains the
standing candidate. **Recommend Andy re-capture this exact scene noting the
on-screen scroll position** (or via `--scroll`/`--screenshot` directly) so a
precise hex can be diffed — this investigation could not localize it from
the image alone.

## Round-5 dynamic trace (Stage 5, 2026-07-10): lldb watchpoint/memory-dump session against the real Wine oracle

Live dynamic trace using `lldb` attached to the actual `Cwg2.exe` process
running under `~/.wine-cwg2-whq` (native x86_64 WineHQ "Wine Stable" build
under Rosetta 2 — **not** the GPTK/`wine64` prefix a stale brief pointed at;
`~/.wine-cwg2` was never GamePath-fixed and hasn't been touched since
2026-07-05, `~/.wine-cwg2-whq` is the one every prior successful oracle
capture in this doc actually used). Andy at the keyboard for scenario
navigation; all memory access read-only or watchpoint-based, no engine/build
files touched.

### Target 1 — "deployment pass" hypothesis: REFUTED, with full-roster proof

> **Wrong (Stage 35, #147), the explanation only:** the zero-mismatch BULL1 dump stands. The "measurement error / captures not pristine" explanation below is wrong. The measurements were right and the shots were of **BULL2H**, with the units still at their `.UDT` start hexes (every thumbnail matched a start hex), where Potomac Army (unit 1015) starts at (69,46) by Lookout Hill. See the banner on "Camera-after-OK mystery".

Round-3/4's "HQ auto-deploy"/"general scenario-start deployment pass"
theory (this doc, above) is **wrong**. There is no relocation writer to find
because nothing gets relocated.

**Method**: computed `g_UnitDataTable` (`007d0fc0`, confirmed `void*` — a
real pointer needing dereference, NULL until scenario load) record index for
unit 1003 correctly this time: **array index 22, not 3** — the naive
`id-1000` guess is wrong because `BULL1.UDT`'s file order lists the 19 Union
units (ids 2000-2018) first, *then* the 24 Confederate units (ids
1000-1023); verified directly against the tab-delimited `.UDT` file, not
guessed. Record-22 cross-check against the file (hexId=6134, men=43,
origMen=43, side=0, leaderId=1000) matched exactly, confirming the base
pointer and stride (`0xf8`) once the roster populated (still NULL at the
briefing screen — the actual `.UDT` load happens at the START-click
transition, not the briefing overlay, correcting an implicit assumption in
the original brief).

At the pristine post-turn-1-modal-OK moment (same "P.G.T.
Beauregard/Potomac Army" boot-18/31 selection oracle captures 13/23
documented), **dumped the entire live 43-record roster table and diffed
every unit's live `+0x8c` hexId against `BULL1.UDT`'s raw field-12 value.
Zero mismatches, all 43 units.** The camera/minimap at this moment sits over
~(61,34)/"Bull Run (Manassas Junction), VA." — Beauregard's historically
correct HQ position — not "Lookout Hill." Re-ran the same click-through on
the historical `BULL2H`-family Bull Run scenario afterward; same result
pattern (roster loads raw, no relocation).

**This means Round-3/4's "Lookout Hill (68,46)" conclusion was a
measurement error, not real engine behavior.** Best explanation: the
`13-*.png`/`23-*.png`/`26-*.png` oracle captures that grounded that
conclusion were probably not actually pristine turn-1 frames — most likely
captured after Andy had already played some turns/moved units during that
manual session, which fully explains both the single-unit "relocation" *and*
Round-4's wide minimap-dot-spread finding (accumulated turn-by-turn moves
over a real play session, not a load-time algorithm). No file/session
timestamp exists to confirm this retroactively; it is the only hypothesis
consistent with a 43/43 zero-mismatch fresh-boot diff.

**Port implication: NO CHANGE NEEDED.** `roster.cpp:53`'s raw `.UDT` hexId
load (no relocation) is already correct. This closes the "HQ
auto-deploy"/"general deployment" backlog item as a non-issue, not a missing
feature. `BattleScreen::centerCameraOnFirstPlayerUnit()` and the minimap dot
draw both already consume `u.hexId` as-is, which is exactly right.

### Targets 2/3 — figurine sheet (`DAT_00582120`) / outline chrome
(`DAT_005f4e90`, `g_UiOverlaySpriteRecords` `005812f0`): addressing
mechanism PINNED, source `.lbm` still unidentified, art partially recovered

**The "zero static writer" dead end is now mechanistically explained, not
just re-confirmed.** Both families use the same `sprite_PutSprite` record
layout (`base+idx*0x24`), but the **`pixels@+0x20` field is not a pointer to
an isolated per-sprite buffer** — dumping the live records showed
consecutive same-row entries only tens of bytes apart in address, which is
impossible for independent `w*h`-sized allocations. Solving for it: for
*every* populated record in both families,

```
pixels = sheet_base + y*640 + x
```

fits exactly (`y`/`x` = the record's own registered source-rect fields,
confirmed via two independent same-row and cross-row deltas per family, zero
error). Each family has its **own** `sheet_base` (different heap addresses —
`0x016b4078` for the outline family, `0x01669070` for the figurine family in
this run), consistent with the family-specific "count" fields already
static-pinned (`FUN_00454970`/`FUN_00455ce0`, 6 outline records, in-line
with round-4's Item 3 finding). **This is why no literal address was ever
findable by static analysis**: the writer doesn't embed a constant `pixels`
value anywhere — it computes `sheet_base + y*640 + x` against a
runtime-allocated `sheet_base` (same class of fact as `g_UnitDataTable`'s own
pointer), exactly matching round-3's own prediction ("(b) the address is
this build's deterministic, but not compile-time-constant, return value of
the game's own allocator"). 640 is a real, meaningful stride here, not a
coincidence — it's the same width as every full-screen `.lbm` asset in this
game's library (all ~170 of them are 640×480), consistent with these being
crops out of a full-canvas source sheet decoded once into a 640-wide
runtime buffer, not a purpose-built icon atlas.

**First read attempt was wrong and produced garbage images** — fetched only
`w*h` contiguous bytes per record (treating the per-record width as the true
row stride), which for a 640-wide sheet slices diagonally across unrelated
rows. The resulting PNGs looked like diagonal-shifting horizontal bands, not
recognizable art (visible in the outline family's render — obviously wrong
once viewed at full zoom). **Retracting an earlier in-session claim**: the
first-pass figurine-family render *appeared* to show recognizable
blue-uniformed Union soldier figures, but the same stride math applies there
too (verified: `dy=53` row jump in the figurine records' `pixels` deltas
fits `640*53` exactly, not `20*53`) — that render used the same undersized,
wrongly-strided fetch and its apparent coherence was very likely
coincidental/confirmation bias, not a real decode. **No figurine art has
been correctly recovered yet.**

**Partial correct recovery, outline family only**: the already-captured
bytes for the outline records are genuine correctly-addressed sheet memory,
just organized wrong — re-mapped each already-downloaded byte to its true
`(sheet_base + y*640 + x)` position (no further live access needed) and
recovered whatever partial rows fit inside the original undersized fetch.
Record index 4 — `DAT_005f4e90`'s own "full-zoom hex-outline base"
(registered source rect `(290,137,71×61)`, round-4 Item 3's own citation) —
**shows a real, hollow, gold/tan-colored hex-ring TOP VERTEX** in the
recovered rows (7 of 61 rows recovered; palette indices cluster tightly at
~198-207, a warm gold tone, not colorkey/index-0). This is the first
positive visual confirmation that this record family is genuinely hex-ring
art and not a red herring — round-4's Item 3 had stopped at "NOT confidently
pinned" without ever seeing actual pixels. Indices 0/1 (the two ~70×60
records presumed to be "blue at-rest"/"white selected" per the
`-4`/`-1`-from-base frame-offset citation) show nothing in their own
recovered top rows — consistent with their ring's visible stroke simply
starting lower in a taller/differently-cropped frame, not evidence against
them.

**Source `.lbm` search, offline (no live access needed for this part)**:
wrote a from-scratch IFF/ILBM `BODY` PackBits decompressor (existing
`dump_to_png.py`/scratch tooling only had `CMAP` parsing) and checked the
registered `(290,137,71×61)` rect against every candidate this doc hadn't
already ruled out. Round-4's Item 3 already eliminated `MAPBITS.LBM` (solid
hex fill at index 1, not a ring), `SCRNPART.LBM`, and `MASK0-4.LBM`. This
pass additionally checked the full **`HEX1-18.LBM`/`NHEX1-18.LBM` family
(36 files, never mentioned as checked in round-4)** — the name looked like
the obvious missed lead. **None match**: several (`HEX9/10/13/15/16` and
`NHEX` siblings) do have thin gold-toned content at this exact crop, but
it's decorative insignia/wreath/chevron shapes, not a hex-ring outline —
ruled out on shape, not just absence. **Source file still not identified.**
Per this doc's own standing "do not guess" discipline, not chasing further
candidates blind — the reliable path from here is a live re-dump with
correctly-sized fetches (below), not more static file-by-file guessing.

**Session stability note, for whoever runs this next**: two "crashes" Andy
saw were not real crashes — an `lldb` session left blocked on `continue`
after arming hardware watchpoints (none of which ever fired) leaves the
target process genuinely stopped/frozen under `ptrace`, which looks exactly
like a hang/crash from the game-window side; force-killing the debugger
process brings the tracee down with it. Switching to short, bounded
read-only attach/detach cycles (single batch of `memory read --outfile
... --binary`, no `continue`, no watchpoints) was completely stable across
several cycles. One further process exit happened while this session was
doing pure local (no live access) analysis — not caused by this trace: most
likely Andy's own concurrent play-session actions (he had a left-click-order
experiment queued).

**Concrete next step**: a single short, low-risk, read-only attach that
fetches properly-sized buffers — `(h-1)*640 + w` bytes per record (or
simpler, one bulk contiguous dump per family spanning the full registered
y-range, ~65 rows × 640 for outline, ~240 rows × 640 for figurine) — using
the now-confirmed `sheet_base + y*640 + x` formula, would fully recover both
families' real art in one pass. **Even without ever identifying the source
`.lbm` filename, the extracted pixel buffers are directly usable as
shippable port assets** (per the standing fallback: unpinned source +
recovered pixels is still a pinnable, usable result, not a dead end).
`sheet_base` is per-run/per-allocation and must be re-derived each session
(same same-row/cross-row delta method above) — it is not a fixed address to
hardcode.

Commit: this note only (no engine/build changes — outside this trace's
scope per the coordinating brief).
Co-Authored-By: Claude Fable 5 <noreply@anthropic.com>
Claude-Session: https://claude.ai/code/session_01NsQwD21HomARNd4nqV7WUA

**Commits**: this note only (`re(battle): battlefield.md — axis/orientation
re-audit, transpose hypothesis refuted; minimap unit-spread reframes
HQ-deploy as general, not HQ-specific; road-misalignment root cause not
pinned`). No engine/build code touched (notes-only investigation, per this
task's own scope).

## Open items for the fidelity pass

- Exact panel/button rects: read off the screenshots at implementation time
  (the shots are 1× pixel-exact captures of the 640-wide content? — VERIFY
  scale: the window renders ~1260 px wide in these shots, i.e. 2× Retina
  capture of the 640×480 content — divide by 2 for game pixels).
  **CORRECTION (Task 10.5):** 11-briefing-screen.png (1272x862) is NOT a
  uniform 2× capture — measured against FULL_A.LBM's own decoded pixels, the
  wood panel's outer frame is `x:19-407 -> oracle 18-806` (scale_x ≈ 2.031)
  but `y:11-459 -> oracle 22-852` (scale_y ≈ 1.853). Any rect pulled from
  this particular oracle image by eye needs BOTH axis scales computed
  separately (or better, cross-checked against the decoded asset directly
  via cwg2tool/a scratch PPM dump, not the oracle screenshot alone) — a
  single "divide by 2" will misplace y-coordinates by a few percent.
  **CORRECTION (Task 13 Step 1):** confirmed the same non-uniform-capture
  problem hits the BATTLE screenshots too, worse than expected — see the
  "HUD LAYER" finding above (black corners = window chrome in the capture,
  not just non-uniform scale). Every oracle PNG in this set needs its true
  content bounding box solved before pixel-level rect comparison, not just
  its x/y scale.
- `.OVW` thumbnail scaling: RESOLVED (Stage 7 playtest Wave 3) — the real
  `FUN_004329c0` was chased: it CENTER-CROPS into a fixed 150×150 box at
  {450,227} (globals read off raw PE bytes), applying NO scale. See the
  code-exact pin near the top of this file; the port ships the
  owner-approved scale-to-fit deviation instead.
- Briefing scroll (down-arrow) and start-button art: not found anywhere in
  `FULL_A.LBM` (checked the full decode) — likely a small atlas the
  `FUN_004497e0`/`FUN_00449950`-adjacent code loads that wasn't chased this
  task. The port draws a procedural arrow + plain "start" label instead of
  the real sprites.
- **Camera centring: IMPLEMENTED, commit 88347a1 — see "CAMERA CENTRING"
  finding above.** `scrollTo(col-6, row-3)`, code-exact from
  `FUN_004b7660`/`render_ClampViewport`. The "Lookout Hill" capture-vs-
  formula mismatch this section also documents is STILL UNRESOLVED — the
  live-session probe (Step 2) is still needed for THAT, independent of the
  formula fix landing.
  **Closed (Stage 35, #147):** there was no mismatch. The shots are BULL2H,
  where the selected unit (1015) starts at (69,46); the formula gives (63,43).
- **`BattleScreen::findFirstPlayerUnit()`: IMPLEMENTED, commit 88347a1 —
  see "SELECTION LOGIC" finding above.** Org/class-priority scan per
  `FUN_00449cb0`, with the `DAT_004ec18c` echelon-filter deviation
  documented in the port fix's own citation (that global is a scenario-
  editor-only setting, fixed to Corps level in the port).
- **Bottom-panel boxed strength number: IMPLEMENTED, commits 88347a1,
  d68c658, 3046aaa — see "STRENGTH NUMBER" finding above.**
  `displayedStrength()` now draws `round(f(u7)*f(u8)*origMen)` (floored to
  1 when `origMen > 0`), not raw `men` — `origMen`, not `men`, confirmed by
  instruction-level disassembly (`3046aaa`).
- Terrain stipple/dither patterns visible over open ground in several shots
  (e.g. 16/18): confirm whether that is map art (overlay tiles) or a wine
  rendering artifact — compare against our own TileSet render at Task 7.
- Button icon meanings pinned by hints; the flag plate's exact role
  **RESOLVED, Task 11**: it's the leftmost slot of a 4-slot TurnDisplay
  group (flag + undo + zoom + end-turn), not a standalone element — see
  "Task 11 pin" above.
- Briefing-screen BACK behavior; minimap toggle (can it be hidden?);
  "Toggle the Menu Bar" effect (a Windows menu bar exists in battle?!)
  **RESOLVED, Stage 6 Task 4**: yes — a real Win32 menu bar, full tree +
  handler map extracted from the PE MENU resources, see
  [`menu.md`](menu.md); cross-linked from `state.md`.
  **no large-map (GETTY2H) oracle capture exists — probe/capture in the
  Task 13 live session** if wanted before the PR.
- **NEW (Round-4 axis/orientation re-audit, further down this doc): units'
  live positions at battle start don't match their `.UDT`-authored `hexId`
  for what looks like a large fraction of the roster** (not just the
  already-documented single HQ unit) — the port (`roster.cpp:53`) has no
  scenario-start deployment/relocation pass at all. Needs a dynamic Ghidra
  trace (debugger watchpoint sweep across several units' `+0x8c` field
  during scenario load) before a safe fix is possible; flagged, not fixed.

## Live-session fidelity fixes (2026-07-10)

Andy ran the port and flagged four fidelity gaps against his memory of the
original, cross-checked here against `re/oracle/12/13/17-*.png` and a scratch
`compose_frame` harness (same precedent as Task 13 Step 1's, uncommitted)
that renders the real `BattleScreen` headlessly against the real BULL1
corpus for before/after comparison. A second scratch tool (`dump_lbm`,
uncommitted, `assets/lbm.h`'s `loadLbm()` + a raw PPM dump) decoded
SCRNPART.LBM/PANEL.LBM/FONTS.LBM directly so every pinned index below is
read off real pixel data, not guessed.

**#1/#2 — bottom bar bleed-through + panel maroon fill, ONE root cause,
IMPLEMENTED.** SCRNPART.LBM's source rows y=0..74 (full 640px width) are a
clean, undecorated wood-grain texture — a column scan (every 20px, this
task) found zero colorkey/cutout pixels across the whole width, confirming
this is the real two-panel background art (portrait/figurine cutouts live
lower in the sheet, y>=80, as a separate small-sprite atlas, confirmed by
viewing that region directly). The bar's bleed-through was the SAME root
cause as the maroon fill: panel windows (74px, `kPanelH`) + button strip
(22px) don't union to the parent bar's own code-exact 115px height
(`kBarH`), and SCRNPART.LBM has nothing past source y=471 (a band scan found
the sheet fully colorkey from there to y=480) to explain the remaining
~21px — so the bar's own backdrop is most plausibly just more of the same
wood texture. `BattleHud::render()` now tiles the confirmed-clean 640x74
band down across the bar's full 115px height (one full copy + a 41-row
partial, still inside the clean region) BEFORE the button strip and panel
foreground draw on top — see `battle_hud.cpp`'s `kPanelBgSrcY` citation.

**#3 — turn modal plain gray instead of styled wood dialog, IMPLEMENTED.**
Pixel-sampled `12-battle-open-turn-modal.png` directly (crop + zoom, this
task): a dark-wood interior (target RGB (87,15,0), resolves to the SAME
master-palette index as `battle_hud.cpp`'s own `kWoodFillIndex`=200 — one
wood tone for the whole HUD) framed by a UNIFORM lighter wood-trim border on
all four sides (target (123,51,15), index 100 — not an asymmetric Win95
bevel), with a raised gold bevel OK button (highlight (255,231,103)=127,
face (187,143,79)=11, inset keyline (95,43,7)=99, outer dark edge
(11,7,0)=96, dark-brown label ink (39,23,0)=97) and solid-gold message text
((239,207,87)=126). This is NOT `PANEL.LBM`'s parchment-document look (ruled
out by direct visual comparison — `PANEL.LBM` decodes to a gold parchment
center in a wood frame; the oracle modal has no parchment, just flat dark
wood). New `WoodStyle` (`ui/wood_style.h/.cpp`) implements `WidgetStyle`
with these resolved indices (`nearestIndex` against the live palette, same
mechanism `Win95Style::resolve` uses — not hardcoded literals); `NoticeBox`
gained an opt-in `setStyle(style, bodyInk)` (per-instance, every other
`NoticeBox` call site is untouched) because the real dialog uses two
DIFFERENT inks for its two text roles (gold body vs. dark-brown button
label) and `WidgetStyle` only exposes one `textColor()`. `BattleScreen`
wires its `turnModal_` to a `WoodStyle` member resolved alongside `ctx.style`
in `enter()`. Rendered via `compose_frame` before the Enter-dismiss step and
compared side-by-side against the oracle crop: background tone, border,
button bevel, and both inks all match; the one un-pinned residual is the
panel's exact SIZE (NoticeBox's own word-wrap/centering math, unchanged —
this task's scope was background/border/button/ink, not layout) and the
oracle's own blank-line paragraph break (a pre-existing `turnModalMessage_`
string-construction choice, also out of scope).

**#4 — panel text ink colors, IMPLEMENTED.** Root cause: `FONTS.LBM` bakes
TWO genuinely different text styles at its two carved regions —
`kSmallFontSpec` (source y=35, "list-row" font) is black with a small gold
highlight accent baked into every glyph (a scratch dump found the region is
1420px black / 483px gold(index 127), consistently, across every character
including digits); `kMenuFontSpec` (source y=0, "menu-body" font) is baked
solid gold, no black at all (dominant index 126=(239,207,87), a soft
internal shade ramp, no mixed color). Oracle-sampled digits (boot/ammo/
strength numbers, `13-battle-hud-selected-unit.png`/`17-*.png`) are black —
matching `kSmallFontSpec` exactly; oracle-sampled names and the message
strip are solid gold — matching `kMenuFontSpec` exactly. `battle_hud.cpp`
used to route EVERYTHING (names, message, boot number) through
`ctx.smallFont`, plus an explicit flat-gold override
(`parchment::drawCentered(..., kInkGold)`, `kInkGold`=224 -- an
oracle-unverified guess, see below) for the message strip and the boxed
strength number — both wrong: names/message would come out mostly black
(smallFont's own baked color) or the wrong flat gold (224), and the
strength number was drawn solid-gold when the oracle shows it black like
the boot number beside it. Fix: leader/org names and the message strip now
draw via `ctx.menuFont` + `drawTextPreserve` (matching the real
`FUN_004d5760` preserve-ink mechanism this file otherwise cites, and the
oracle's solid gold); the boxed strength number now draws via `ctx.smallFont`
+ `drawTextPreserve` too, matching the boot number's own mechanism/ink
exactly (only its surrounding frame — a deferred-art placeholder marker for
the not-yet-implemented figurine-slot art, not real box art — stays gold).
Boot number itself needed no change: it already used `ctx.smallFont` +
`drawTextPreserve`, which the font-asset dump confirms was always correct.
Separately, `kInkGold` itself was re-pinned: a scratch pixel-forensics pass
against `12-battle-open-turn-modal.png` and `17-*.png` found the real gold
text ink lands tightest on master-palette index 126 (239,207,87), not 224
(219,175,139, a muted pink-tan) — 224 was visually close enough to go
unnoticed but is measurably wrong; `briefing_screen.cpp`'s matching
`kInkGold=224` comment turns out to be the same unverified guess, but fixing
that file is out of this task's scope (flagged here, not fixed). The
minimap title ink (`ctx.style.selectedTextColor()`, Win95 white-on-gray) was
also checked against the oracle and found already correct — no change.

Commits: bottom bar/panel art + text ink (`battle_hud.cpp`,
`battle_hud_test.cpp`) and the `WoodStyle`/`NoticeBox`/`BattleScreen` turn
modal styling (`ui/wood_style.h/.cpp`, `shell/notice.h/.cpp`,
`shell/screens/battle_screen.h/.cpp`, plus `wood_style_test.cpp`/
`notice_test.cpp` coverage) — see this task's own PR/commit history for
SHAs. Full `ctest` green (420/420: 413 baseline + 7 new — one `battle_hud`
full-bar-height test, five `WoodStyle` tests, one `NoticeBox::setStyle`
test) after every commit.

## Round-2 live-session findings, HUD/minimap/labels (Stage 5 Task 13, 2026-07-10)

> **Wrong (Stage 35, #147):** `23-oracle-post-ok-confederate.png` is BULL2H, not BULL1, and `26-*.png`'s oracle half is inferred to be BULL2H too (Round-4 §3 found its dots match shot 13's; not checked unit by unit). The panel facts taken from shot 23 survive because Potomac Army has the same leader (Beauregard) and stats in BULL1 (1003) and BULL2H (1015). The minimap-dot comparison below compared BULL1 positions against a BULL2H shot.

New oracle evidence this round: `23-oracle-post-ok-confederate.png` (BULL1
Confederate, immediately post-OK), `24-oracle-union-bar-and-rail.png` (Union,
bar mirrored), `26-minimap-comparison-oracle-vs-port.png` (oracle minimap vs.
this port's, side by side), `27/28-oracle-gettysburg-*.png`. A new dev flag,
`--screenshot <path.ppm>`, dumps the live framebuffer headlessly (no SDL
subsystem at all — BattleScreen and everything it touches turns out to need
none of it) and is now the standard self-verification tool for this kind of
work.

**Button-strip mirror — IMPLEMENTED, and the earlier "row 1 unconditional"
reading corrected.** A column scan of SCRNPART.LBM's row 1 (`y=418`, `b>3 ||
g>55` flags any non-wood-texture pixel, since the wood band is a pure R/G
ramp with `b==0` throughout) finds exactly two non-wood blocks: `x=3..190`
(flag+undo+zoom+turn) and `x=452..633` (BB1+BB2's 5 icons) — i.e. row 1 is
baked for the **Union** (`g_CurrentPlayer==1`) arrangement, not Confederate
as this port previously assumed (the earlier "port renders
`g_CurrentPlayer==0` unconditionally" note was therefore backwards: it was
actually rendering Union's layout for both sides, correct by accident for
Union, mirrored for Confederate — exactly the live-session's own "renders
the OPPOSITE for Confederate" symptom). Row 2 (`y=450`) turns out to be the
same content with the flag/undo/zoom icons blanked (colorkey/wood) — most
likely the menu-bar-hidden state `DAT_005f4de8`'s own role already
suggested, still not chased further; still unused.

Fix: `battle_hud.cpp` no longer blits row 1 whole. It sub-blits the SAME two
source content blocks (`kTurnGroupSrc`, `x=2,w=190`; `kBbGroupSrc`, `x=450,
w=190`) into whichever destination slot (`x=3` left / `x=450` right) the
current side's layout wants — Confederate gets BB-content-left/
Turn-content-right (matching `23/27-*.png`), Union gets the swap (matching
`24-*.png`, and behaviorally identical to the old unconditional blit, so
nothing changes visually on that side). `BattleHud::buttonRect(index, side)`
gained a `side` parameter (default 0, so every pre-existing call site still
compiles) driving both hit-test rects and hover hints the same way; the
Union sub-button spacing within the relocated TurnDisplay group is this
port's own judgment call (only the group's own total `x=3,w=191` is
shard-derived, not a per-button breakdown) — cited in `battle_hud.cpp`, not
hidden.

**Button-strip Y — RE-DERIVED against the captures, superseding the
decompiled `DAT_005f4de8+0x1b5=437`.** The strip's bottom edge touches
`y=479` in `23/24/27/28-*.png` — flush with the screen bottom, wood filling
the gap between the panels (ending `y=439`) and the strip, not below it (the
prior code's own bug: wood *below* the strip, map show-through gone but the
strip itself sitting ~20px too high). New value: `kButtonStripY = 480 - 22 =
458`. The literal disassembly value is kept as a citation (not deleted) with
a note that it's presumably keyed to a different reference point than this
port's own sub-blit destination — capture evidence wins for actual pixel
output.

**Minimap unit dots / viewport rect — RE-VERIFIED, no transpose found; the
suspected bug doesn't reproduce under BULL1 turn 1.** `26-*.png`'s "our
port" side (dots starting mid-right, oracle's starting top-mid) reads, at
first glance, like a col/row axis swap. A pixel-for-pixel cross-check
against real BULL1 corpus unit positions (`--screenshot`, side 0, turn 1 —
every one of 13 at-start Confederate units and all 8 Union units) found the
dot math (`content.x + col*3, content.y + row*3`, `battle_hud.cpp`) an EXACT
match for every unit, and the oracle's own described diagonal direction
("top-mid downward-left" = increasing row correlates with DEcreasing col)
matches this port's own `(col,row)` data for BULL1 exactly — not a
transpose. The viewport rect's top-left (col≈54,row≈29) likewise lands where
`centerCameraOnFirstPlayerUnit`'s own pinned scroll target (55,31) predicts.
Most likely explanation for `26-*.png`: its two halves are independently
captured sessions (different turns/scroll state, units having moved), not a
same-instant comparison — comparing dot SHAPE across two different game
states isn't meaningful. Real, separate bug found instead: the existing test
coverage (`hexId=202`→col2,row2, `hexId=707`→col7,row7) only exercised
col==row hexes, where a transpose is UNDETECTABLE (swapping equal values is
a no-op) — closed with a new off-diagonal test
(`battle_hud_test.cpp`, col2/row8 and col8/row3) that DOES fail under a
col/row-swap mutation.

> **Wrong (Stage 35, #147):** the viewport cross-check in the first paragraph tested BULL1 positions against shots of BULL2H. The camera target in the shots is raw-hexId-centred after all, on BULL2H unit 1015 at (69,46). The claims about the dot spread and "Lookout Hill (68,46-ish)" in the paragraph below are wrong for the same reason. The off-diagonal regression test is unaffected.

**REFINED, Round-4 (2026-07-10, "axis/orientation re-audit" section
further down this doc) — same bottom-line verdict (no transpose), on much
stronger evidence, plus a real new finding this paragraph's own method
couldn't have caught.** This paragraph's cross-check compared our port's
render against our OWN `(col,row)` data (tautological) and a verbal
description of the oracle's diagonal (not a pixel measurement) — a fair
gap to flag, and the live-session brief flagged it. Round-4 redid it with
actual pixel-cluster extraction from the real oracle captures
(`13-*.png`/`26-*.png`) and cross-validated the calibration against the
independently-derived Lookout Hill viewport range — same verdict (no
transpose, confirmed harder this time), but ALSO found that the oracle's
dot positions don't match `BULL1.UDT`'s raw `hexId` data at all (not just a
"different session" artifact, as this paragraph guessed) — see Round-4 for
the full evidence chain and the "general deployment pass, not HQ-specific"
finding that falls out of it. This paragraph's own two closing claims are
superseded: the "independently captured sessions" explanation for `26-*.png`
is replaced by "same session, right-click-to-inspect" (Round-4 §3), and the
viewport math cross-check ("(55,31) predicts...") is now shown to describe
the WRONG camera target — the real one is Lookout Hill (68,46-ish), not a
(61,34)-or-similar raw-hexId-centred one (Round-4 §4). The off-diagonal
regression test added here is still good and still passes; nothing about it
needs to change.

**Map-label ink — FIXED: solid gold (menu font), not black+gold (small
font).** `23/27/28-*.png`'s landmark labels ("Lookout Hill", "Chambersburg
Pike", "wheelwright shop") are solid gold letterforms, matching this port's
already-pinned FONTS.LBM two-ink-region finding (`kMenuFontSpec` baked solid
gold, `kSmallFontSpec` black+gold) — but `BattleScreen::render()` was still
passing `ctx.smallFont` to `MapRenderer::renderTerrain`'s label pass. One-line
fix: `ctx.menuFont`. `render_DrawMapLabel` (`004b72f0`) doesn't name which
font/ink it selects in the shard chased so far, so this is matched to the
capture, not a further decompile hop.

**Minimap terrain — IMPLEMENTED: the real third TileSet tier, promoted from
the flat placeholder.** Per this file's own earlier "Minimap per-hex color
source" pin (`FUN_00431da0`, `(page*9+cellX)*8+cellY`, `DAT_005f5730`):
`TileSet` gained `minimapCellForTileId` (`tile_set.h/.cpp`), a per-page
lazily-built 3px/hex sheet — a nearest-CENTER-pixel downsample of the
already-decoded full (70×60) sheet, since a palette-indexed image can't
average indices meaningfully (this port's own judgment call, per the pin's
"cheaper approximation" allowance). `BattleHud::attachTileSet()` wires it in;
`render()` walks the WHOLE map (not just the camera's visible window — a
thumbnail, matching `FUN_00431da0`'s own whole-map sweep) drawing base tile
then up to 4 overlay tiles per hex, same order/gate as `MapRenderer`'s own
terrain pass. Terrain-MOD cells are deliberately NOT given a minimap tier:
the pin's own `FUN_00431da0` walk draws base+overlay only, nothing else.
Self-verified: `--screenshot`'s minimap now shows a recognizable
speckled-forest/road texture matching `26-*.png`'s oracle minimap, not a
flat green fill.

**New finding, NOT fixed this round: the flag-plate icon is still the
Confederate flag on the Union side (art, not position).** Position is now
correct (`24-*.png`'s American flag sits where this port's Union layout puts
its flag slot), but the pixels themselves are whatever SCRNPART.LBM's row 1
bakes into that block — which is the Confederate battle flag regardless of
side, since the port relocates the SAME source pixels rather than swapping
art. A likely fix source was found but not confirmed/wired this round: a
small 4-icon flag row at source `y≈213..228` (~16px tall, ~50px cells) —
Confederate-day, Confederate-night, American-day, American-night, on
sky/night backgrounds — sitting right where `kRedDotIndex`/`kBlueDotIndex`'s
own existing citations ("a Confederate/Union flag-icon pixel") were sampled
from, which is suggestive but not confirmed as the SAME asset the button
strip's flag slot should use (it's a different pixel height than the
strip's own 22px-tall baked flag, so it may be a different UI element
entirely — e.g. a per-unit or minimap-adjacent flag marker). Flagged for a
follow-up RE pass rather than wired on a guess.

Commits: `--screenshot` dev flag (`main.cpp`); button-strip mirror + flush-
bottom Y (`battle_hud.h/.cpp`, `battle_hud_test.cpp`); off-diagonal minimap
dot regression test; map-label font fix (`battle_screen.cpp`); minimap
terrain third tier (`tile_set.h/.cpp`, `tile_set_test.cpp`,
`battle_hud.h/.cpp`, `battle_hud_test.cpp`). Full plain `ctest` green (429/429
— 421 baseline + 8 new) after every commit.

## Round-3 fidelity items (Stage 5, 2026-07-10): leader portraits, terrain
## thumbnail, rail render-debug, Union flag art

### Item 1 — Leader portraits: LANDED

`.LDR` field 11 → `LeaderRecord::portraitGfxId` (already corpus-verified by
Round-2's own pin; this round just promotes it into the typed struct — see
`ldr.md`'s own "Port-side follow-up: LANDED"). The battle unit panel's
portrait plate (`battle_hud.cpp`'s `kLeftLayout.portrait`/`kRightLayout.
portrait`) now blits the real `CLEADER.LBM`/`ULEADER.LBM` cell for the
selected unit's leader — `roster.leaderIndex(unit)` → `leaders[idx].
portraitGfxId` → the same 43×54/14-column grid the briefing screen already
decodes, now shared via a new `ui/leader_portrait.h` (`kLeaderPortraitCellW/
H/Cols`, `blitLeaderPortrait`) both screens include — no duplicated grid math
or loading code. `BattleHud::load()` gained a `night` parameter (default
`false`, every pre-existing call site keeps compiling) and now also loads
`CLEADER.LBM`/`ULEADER.LBM` (best-effort, same tolerance as every other HUD
asset); `BattleScreen::enter()` passes `model_.night`. The pinned portrait
frame (`kInkGold` border) stays as the fallback for an unresolved leader or a
failed sheet load — never silently blank.

**NIGHT variants: confirmed absent.** Checked the corpus directly
(`iso/CWG2DATA/PICS`) for `NCLEADER.LBM`/`NULEADER.LBM` — neither ships (every
other night-paired sheet in the corpus follows the `N`-prefix convention,
e.g. `NTERRAIN.LBM`, `NMAINSCR.LBM`, `NHEX8.LBM`; leader portraits have no
such sibling). So `night` is accepted for API consistency with `TileSet::
load`/the new terrain-thumbnail load below but has no effect on which
portrait sheet loads — cited in `battle_hud.cpp`'s own `load()` comment, not
silently dropped.

Self-verified against `23-oracle-post-ok-confederate.png` (Beauregard, gfx
21), `24-oracle-union-bar-and-rail.png` (McDowell, gfx 39, Union/ULEADER.LBM
side), and `27-oracle-gettysburg-1.png` (J.J. Archer, gfx 20, GETTY2H — a
per-unit leader, not a supreme commander, confirming the mechanism
generalizes) via `--screenshot`: all three portraits match the oracle
pixel-for-pixel by eye. Corpus test (`battle_hud_test.cpp`): selects BULL1
unit 1003 (Beauregard) through the real `loadScenarioSet`/`resolveRoster`
pipeline, renders, and asserts the framebuffer pixel at the portrait rect's
origin+offset equals the SAME offset sampled directly from a fresh
`loadLbm(CLEADER.LBM)` decode (not a hardcoded color literal, so the test
tracks the real asset). Three synthetic tests cover the fallback paths
(unresolved leader, failed sheet load) and the resolved-leader real-blit
case with a distinct fixture fill.

### Item 2 — Terrain thumbnail: LANDED, with a documented cell-selection proxy

> **Wrong (Stage 35, #141):** superseded. The selector is `FUN_0049b720`, a linear search of TRANSFX.TXT for the hex's whole u2 word, returning column 2 "Graphic id" (cell 0 on a miss); the port is `terrainThumbCell` (`re/notes/unit-panel-strip.md` "Stage 35 pins"). The xref chase below missed it because the cell records start at `0x518690`; `0x5186b4` is only `FUN_0049b760`'s loop pointer (+0x24). `0x518690` is the displacement of the `lea` at `0049b5ec` (`FUN_0049b420`) and `0049b9e8` (`FUN_0049b890`). The "oracle-verified BULL1 unit 1003" case was BULL2H unit 1015 at hex 6946 (u2 257, cell 2). Unit 1003's hex (u2 33025, mask 0x8101) is cell 3, the forest road, as oracle 48 shows. The bit table and priority below are deleted.

`terrain.lbm`/`nterrain.lbm`'s grid is CODE-EXACT from `FUN_0049b760`
(`unitbox.c` "Unable to allocate terrain portrait buffer"): 71×30 cells, 9
columns, **22 total** (9+9+4, the last row partial) — the count comes from
the loop's own bound (`puVar4 < &DAT_00518a24`, stride 0x28: `(0x518a24 -
0x5186b4)/40 == 22` exactly), not a guess, and a direct decode of the sheet
(scratch `decode_lbm.py` + per-cell PPM crops, this task) confirms 22
distinct pastoral vignettes (farmland, forest, road+fence, tree-lined major
road, river, stone bridge, town, stone wall, rocks, railroad, plank/pontoon
bridge, cypress swamp, sunken road, a stream ford, harbor, marsh, fort+
cannon, crossroads, artillery/abatis scene, log palisade).

**Cell SELECTOR: not in the decompiled corpus — confirmed by a targeted xref
chase, not assumed.** `FUN_0049b760` only cuts/allocates the grid into
`DAT_005186b4`; `getReferencesTo(0x5186b4)` (fresh Ghidra pass, this task,
same technique the Round-3 figurine-sheet chase used) found that address
written ONLY inside `FUN_0049b760` itself and read NOWHERE else in the
covered binary — the mirror image of the figurine-sheet dead end (there the
WRITER was missing; here the READER is).

**Port fix: a hand-built `TerrFx`-bit → grid-cell table plus a priority
tie-break, TWO ENTRIES ORACLE-VERIFIED against real corpus hexes** (see
`battle_hud.cpp`'s own `kTerrFxCellTable`/`kTerrFxPriority` citations for the
full table and every judgment call):

- bit 8 (`Road`, 256) → cell 2 (dirt road + wooden fence). BULL1 unit 1003's
  own hex (col 61/row 34; base tile 37=Grass, overlay 638=Road, overlay
  432="Tree Overlay"=Trees bit 15 — dumped directly off `BULL1.MHX`/
  `TILEINFO.TXT`, mask `0x8101`) matches `23/27-*.png`'s own thumbnail
  exactly. This also PROVED "highest set bit wins" wrong as a tie-break (an
  earlier attempt picked bit 15/Trees, numerically higher — cell 1, forest —
  which does NOT match the oracle) — `TerrFx`'s bit assignment is
  registration order, not a priority order.
- bit 9 (`Maj Rd/Bridg`, 512) → cell 13 (wide tree-lined major road), NOT
  cell 5 (the obvious-looking stone-arch-bridge vignette this port's first
  guess picked). GETTY2H unit 1000 "Archer's Bde" (col 3/row 12; base tile
  50=Grass, overlay 1146="Major Road", mask `0x201`) matches
  `27-oracle-gettysburg-1.png`'s own thumbnail exactly and disproves the
  first guess.

**Known, documented limitation** (not papered over): TILEINFO.TXT's own
`Description` column shows a single `TerrFx` bit can span visually different
tile families — bit 8 alone covers `Road`, `Road/Bridge`, `Road/Ford`, and
`Special Road` rows (checked corpus-wide) — so this bit-level proxy cannot
always pick the exact right vignette (a hex whose real tile is the
`Road/Bridge` sub-variant of bit 8 still shows cell 2's plain road here, not
a bridge). Resolving that needs either storing `Description` on the shared
`TileInfoRow` (a bigger change outside this task's scope — `tileinfo.md`:
"authoring label only... never stored") or the dynamic trace already flagged
for the cell-selector dead end above. Cell 5 (bridge) is left UNASSIGNED
(no bit maps to it) rather than kept on a guess now known wrong for at least
one confirmed case. The remaining 18 table entries are this port's own
best-effort visual match (TerrFx Description ↔ decoded cell content),
individually unverified.

Implementation: `hexEffectiveTerrFx` (OR of base + overlay `TILEINFO` rows —
reuses `tileinfo.md`'s already-pinned "per-hex effective mask" formula
exactly, not re-derived) feeds `terrainThumbCellIndex` (the priority-ordered
table lookup above). `TileSet` gained a public `infoTable()` accessor so
`BattleHud` can read per-hex `TerrFx` without re-loading `TILEINFO.TXT`.
Frame-only fallback (same `kInkGold` border) stays for "no `TileSet`
attached" or "hex's tile id doesn't resolve" — never a blocked draw.

Self-verified against `23-oracle-post-ok-confederate.png` (BULL1) and
`27-oracle-gettysburg-1.png` (GETTY2H) via `--screenshot`: both thumbnails
match the oracle pixel-for-pixel by eye after the two corrections above.
Tests (`battle_hud_test.cpp`): a synthetic priority-tie-break case
reproducing the exact BULL1 three-bit mask (asserts the Road cell wins, NOT
the Grass or Trees cells a naive reading would pick) and a no-`TileSet`
fallback case.

Commits (Items 1+2, landed together — both promote deferred panel art
through the SAME `BattleHud::load()`/`render()` functions, so splitting them
into separate commits would fragment working code across an artificial
boundary): `LeaderRecord::portraitGfxId` (`roster.h/.cpp`, `ldr.md`,
`corpus_gamedata_test.cpp`); `ui/leader_portrait.h` (new, shared with
`briefing_screen.cpp`); `TileSet::infoTable()` accessor; `battle_hud.h/.cpp`
portrait + terrain-thumbnail blits and their selection helpers;
`battle_hud_test.cpp` (7 new tests: 3 portrait, 2 terrain-thumbnail, 1
corpus). Full plain `ctest` green (436/436 — 429 baseline + 1 LDR corpus
pin + 6 battle_hud) after this commit.

### Item 3 — Rail render-debug: ROOT CAUSE FOUND AND FIXED (camera scroll clamp,
### not a cell/art bug)

**Verdict up front: the rail art, cell extraction, and hex-placement math are
all CORRECT — the "disconnected, oddly-angled" look was never a rendering
bug in `MapRenderer`. It was `Camera::maxScrollRow_`/`maxScrollCol_` clamping
against the FULL 480px screen instead of the ~365px map-visible area above
the battle HUD's own bottom bar**, letting the camera scroll bottom-edge map
content (exactly where BULL1's Manassas Gap RR rail line runs, hex(21,49)-
(28,54)) down UNDER the bar or, for odd-parity columns at the map's last row,
entirely off the 480px framebuffer where nothing could ever draw it — no
scroll position could show it. Scrolling along the line toward the map's
bottom-right corner, segments simply stopped appearing rather than the line
staying visibly continuous, which is exactly the "disconnected" symptom
reported.

**New tooling used to find this**: `--scroll col,row` (new dev flag, composes
with `--screenshot`/`--scenario`/`--side`, `main.cpp`) moves the camera to an
arbitrary hex before the headless dump — `BattleScreen::devCamera()` is the
seam it uses (`battle_screen.h`, dev/debug only, no gameplay path calls it).

**Investigation, in order**:

1. **First identified the label the original round-2 writeup anchored oracle
   24/25 to ("Warrenton Turnpike", hex(74,20)) does NOT carry rail data** —
   direct BULL1.MHX lookup shows hex(74,20)'s own tile/overlays don't resolve
   to any `TILEINFO.TXT` row with a "Rail" `Description`. **Corrected finding:
   oracle 25's filename ("...rail-connected-getty-area.png") is misleading —
   its own minimap viewport box and its "BULL RUN (MANASSAS JUNCTION), VA."
   title bar place it over the SAME broken segment already flagged
   (hex(0,40)-(28,54)), not a different line.** The earlier "different rail
   line" reading was mistaken; this is new, corrected ground truth, not a
   re-check of stale data.
2. **Rebuilt the full rail-hex chain properly** (a proper `TILEINFO.TXT`
   `Description`-contains-"rail" id set, not the earlier ad hoc `[800,857]`
   numeric guess): 33 consecutive hexes, `list3` (overlay) only, ids
   {850,851,854,857,858,859}, an unbroken run hex(0,40) through hex(28,54) —
   confirms Round-2's own "coherent, hand-authored chain" finding.
3. **Decoded all 6 rail cell art pieces directly from `HEX12.LBM`** (page 11,
   scratch `decode_lbm.py` + PPM crops): all 6 are legitimate, well-formed
   track art (2 straight diagonal variants, 4 curve/elbow variants), none
   corrupted or blank — rules out a bad-art-asset explanation.
4. **Built a hand-computed screenX/Y model from `HexGeometry`'s own pinned
   formulas** (`absX`/`absY`/`kOriginBias`, `Camera::pixelOffsetX/Y`) and
   cross-checked it against a real label anchor (`BULL1.MLB` id 1026
   "Manassas Gap RR" → hex(23,51), confirmed by direct `.MHX` field-9 lookup)
   appearing at the exact predicted screen position in a `--scroll`
   screenshot — validates the hand model is trustworthy before using it to
   debug further.
5. **Empirically found a real, reproducible gap** at BULL1 hex(25,52)/
   (26,52) — track visibly absent at their predicted screen position, across
   THREE different `--scroll` positions (ruling out a viewport-boundary
   scan-window artifact, which would vary by position). A tight, minimap-
   and-bar-avoiding crop confirmed it visually: a real gap of plain grass
   between a visible track segment and the forest treeline, not a sampling
   error.
6. **Instrumented `MapRenderer::renderTerrain` directly** (temporary
   `fprintf` in the overlay loop, this task, removed before commit) to print
   the REAL screen position `hexToScreen` computes for these hexes during an
   actual `--scroll` run — found hex(25,52)'s overlay DOES resolve
   (`cellForTileId(858)` succeeds) and DOES get blitted, at `pos=(101,385)`.
   **`y=385` is inside the HUD bottom bar's own band (365-480,
   `battle_hud.cpp`'s `kBarY=365`)** — the cell draws successfully, then the
   bar paints over it later in the same frame. Not a cell-placement bug; a
   visibility bug.
7. **Traced why `--scroll 23,48` produced `y=385` instead of the hand-model's
   predicted `y=265`**: the requested `scrollRow=48` was silently CLAMPED to
   46 by `Camera::scrollTo`'s own bounds check
   (`Camera::maxScrollRow()==46` for BULL1's 55-row map, computed by the
   pre-existing pixel-search loop in `Camera`'s constructor, calibrated
   against the FULL 480px screen). At `scrollRow=46`, odd-column hex(27,54)
   (the rail's own last hex) sits at `y=505` — entirely off the 480px
   framebuffer, not merely under the bar.
8. **Fresh Ghidra disassembly chase (this task) recovered the ORIGINAL's own
   `render_ClampViewport` (`0049fde0`) formula exactly**: `maxScrollCol =
   mapCols - halfSpanX`, `maxScrollRow = mapRows - halfSpanY`, where
   `halfSpanX/Y = ceil((DAT_005f39a4+DAT_005f2940)/kXPitch,
   (DAT_005f39a8+DAT_005f452c)/(kYHalf*2))`. Disassembled the two writer
   functions directly (not assumed): `FUN_004a0250` sets `DAT_005f39a4=17`,
   `DAT_005f39a8=30`; `FUN_0043cf20` sets `DAT_005f2940=0x27a=634` and
   `DAT_005f452c=DAT_005f4de8+0x16a`, which resolves to `362` at the battle-
   open "menu shown" state (`DAT_005f4de8=0`, already pinned — `battle_hud.
   cpp`'s own `kBarY` citation). `ceil(651/53)=13`, `ceil(392/60)=7` —
   **exactly the `kHalfSpanX=13, kHalfSpanY=7` constants this port ALREADY
   used for camera CENTRING** (`BattleScreen::centerCameraOnFirstPlayerUnit`,
   Task 13) but never wired into the max-scroll CLAMP. The Y-axis sum (392)
   is well short of the full 480px screen — direct proof the original's own
   scrollable map height excludes the HUD bar, matching this port's own
   `kBarY=365` almost exactly (392 vs. 365 — close enough, given `kBarY` was
   itself a captured/measured value and this is a load-time formula result,
   not the same quantity measured two different ways).
9. **Ruled out reintroducing the bug an EARLIER version of this exact file
   already fixed** (git history, commit b290634, "pixel-derived visible hex
   range — kills the viewport blind strip"): that fix replaced a DIFFERENT,
   wrong half-span (`ceilDiv(kViewportW/2, kXPitch)=7`,
   `ceilDiv(kViewportH/2, kCellH)=4` — naively halving the raw screen
   dimensions, not the real border+extent formula) with the current pixel-
   search loop, because the wrong 7/4 under-covered the map's true edges.
   `kHalfSpanX/Y=13/7` are the CODE-EXACT values (disassembly-confirmed,
   step 8), not a reversion to the same wrong numbers — verified by keeping
   `visibleHexRange()` (the actual target of that earlier fix, an unrelated
   concern: which hexes to scan for drawing/hit-testing, not which scroll
   positions are legal) completely untouched, and by the new regression
   tests below passing alongside the pre-existing "blind strip" coverage
   test.

**Fix**: `Camera::maxScrollCol_`/`maxScrollRow_` now compute directly as
`mapCols_ - Camera::kHalfSpanX` / `mapRows_ - Camera::kHalfSpanY` (camera.cpp),
replacing the pixel-search loop. `kHalfSpanX/Y` promoted to public `Camera`
constants (camera.h) with the full disassembly citation, and
`BattleScreen::centerCameraOnFirstPlayerUnit` now reads them from `Camera`
instead of keeping its own duplicate local copy.

**Verified**: at the new `maxScrollRow=48` (was 46), BULL1 hex(25,52) now
renders at `y=265` (matching the original hand-model prediction exactly) and
hex(26,52) at `y=235` — both comfortably above the bar. `--screenshot`
confirms the previously-missing segment now renders, and the WHOLE line
(re-screenshotted end to end, col0-28) reads as one continuous diagonal
stroke with regular crosstie ticks, matching oracle 25's own "BULL RUN
(MANASSAS JUNCTION)" capture. Roads/rivers/bridges re-screenshotted at the
default at-start view (unchanged code path) still render fully connected —
no regression. New tests (`camera_test.cpp`): `maxScrollCol/Row are
CODE-EXACT mapDimension-minus-halfSpan` (pins the formula directly against
BULL1's own 80x55 dimensions) and `bottom-edge map content scrolls fully
above the HUD bar at max scroll` (the literal regression pin for the bug:
hex(25,52) must land with its cell bottom `<= 365` at max scroll — this
test FAILS against the pre-fix code, confirmed before committing the fix).
Full plain `ctest` green (438/438 — 436 baseline + 2 new) after this commit.

**Residual, not fixed this task, flagged**: the single ODD-column hex at the
map's absolute last row (BULL1 hex(27,54), the rail line's own final hex)
still lands a little inside the bar band (`y=385`) even at the corrected max
scroll — the `+30` odd-column stagger eats into the `ceil()`'s rounding
margin for that one specific worst-case cell. This is a much smaller residual
(one hex, partially clipped, vs. the prior multi-hex full gap) and may
match the original's own behavior at the literal map edge rather than being
a further port bug — not chased further this task.

**Coverage boundary, spec-review finding, verified harmless but UNTESTED**:
at the new (corrected, larger) max scroll, `pixelToHex` leaves viewport
pixels in `y∈[425,479]` uncovered by any hex body — a brute-force scan over
the visible range at max scroll finds no cell whose slack-inflated rect
(`hex_geometry.cpp`'s `kSlackNear`/`kSlackFar`) reaches that far down, for
either column parity. This is the SAME class of gap
`hex_geometry_test.cpp`'s own "pixelToHex covers every viewport pixel"
test already documents and accepts at the map's TOP-LEFT corner (a jagged
staggered-hex-board edge, not a scan-window bug — that test's own comment
has the full citation) — this fix's larger max scroll just exposes the
mirror-image case at the BOTTOM edge for the first time, since the smaller
pre-fix max scroll never let the camera reach far enough down to surface it.
**Verified harmless**: `BattleHud::coversPoint()` (`battle_hud.h`) claims the
whole `y>=365` band as HUD chrome via `bottomBarRect().contains(x,y)` BEFORE
`BattleScreen` ever routes a click/hover to `pixelToHex` — no live code path
can present a `y∈[425,479]` coordinate to it. **NOT exercised by any test**:
`hex_geometry_test.cpp`'s own full-coverage test deliberately scrolls to the
map's INTERIOR specifically to isolate the top-left corner case from this
kind of scan-window edge behavior, so it would not catch a regression here
if `coversPoint`'s guard were ever weakened or a new caller bypassed it.
Flagged for whoever next touches max-scroll math or the HUD bar rect — no
code change from this finding, since the current guard already makes it a
non-issue in practice.

### Item 4 — Union flag art: investigated, NOT wired (inconclusive, per "do not guess")

Confirmed the candidate 4-icon flag row (`SCRNPART.LBM` source y=213-228,
16px tall, no green colorkey gaps between icons — flush content from x=285
to x=513 inclusive, then colorkey) DOES contain genuine American-flag
artwork: a navy canton with white stars (top-left), red/white horizontal
stripes, on a light sky-blue background — directly decoded (scratch
`decode_lbm.py` + PPM crops, this task) and visually compared against
`24-oracle-union-bar-and-rail.png`'s own strip flag slot (cropped from the
oracle PNG with a from-scratch zlib-based PNG reader, no `PIL`/ImageMagick
available in this environment — `re/scripts`-adjacent scratch `png_read.py`).
The style (waving flag on a pole, sky background, same red/navy/white
palette family) is a strong match.

**NOT wired — the row's internal structure ruled out a simple "4 equal
~50px day/night cells" reading, and no draw-call evidence was found to
resolve it another way.** A full-row crop at 8x zoom shows a repeating
[small pole][FULL flag][small pole][small pole] pattern per flag/lighting
condition, not four clean uniform blocks — consistent with this being a
multi-frame WAVING-flag animation strip (several pole/unfurl phases per
flag), not a static 4-icon day/night grid the earlier "~50px cells" guess
assumed. A boundary scan for background-color transitions (sky vs. night)
found irregular-width regions, not four equal spans, corroborating the
animation-strip reading. Searched the decompiled corpus for any function
referencing this specific sheet region (grep for the row's own y-coordinate
literals near `SCRNPART.LBM`/`scrnpart` references) — no hit; the actual
draw call (which frame it picks, and whether it's even used for the button
strip at all rather than some other UI element) is not in the covered
shard set, the same class of gap as the figurine-sheet/terrain-thumbnail-
selector dead ends above.

**Verdict: CONFIRMED the right art family exists in the sheet, NOT
CONFIRMED which exact sub-rect/frame the original draws for the strip's
flag slot.** Wiring an approximately-guessed crop risks shipping a
half-formed frame (e.g. a bare pole instead of the full flag) — worse than
the current honestly-flagged gap (this file's own "Item 5" comment in
`battle_hud.cpp`, still accurate: pending a confirmed fix). Recommend a
fresh Ghidra xref/string search anchored on the row's own pixel content
(not literals, since none were found) or a dynamic trace of the button-
strip repaint handler as the next step, not another static pixel pass.

## Round-4 unit-chrome/HUD fidelity items (Stage 5, 2026-07-10)

### Item 1 — "giant star" bug: NOT a code bug; blit is pixel-exact, verdict is a design/perception + capture-artifact explanation

`re/oracle/port-r4-giant-star-bug.png` (a repo-owner port screenshot, not a
Wine oracle capture) shows a large gold 3D star that reads as dramatically
oversized next to the officer figure beside it. Reproduced headlessly: a
scratch harness (`compose_frame_star.cpp`, session-scratchpad only, same
precedent as `compose_frame.cpp`) drives the real `BattleScreen` against
BULL1, right-clicks enemy unit id 2002 ("W.T. Sherman"/"Iron Brigade",
hexId 7420, `.UDT` field 22 `attachedOrgId=2001 != 99999` — an enemy unit
with an officer/leader attached, matching the repro instructions exactly),
and screenshots. The composed frame reproduces the same scene (same
"Warrenton Turnpike" map label crossing the star at the same relative
position confirms it's the identical map location) with a visually bold
gold star next to the selected unit.

**Root-cause investigation, not guesswork — the actual blit call was
instrumented directly** (a temporary `stderr` print in `map_renderer.cpp`'s
`blit()` helper, reverted before commit): for this frame, the
selected-org-marker draw logs exactly `src=(280,420,70,60) dst=(366,235)`
— i.e. `MapBitsSet::orgMarkerSelected()`'s own pinned cell (cellX=4,
cellY=7 → 280,420,70,60, `map_bits.h`'s own citation of `00443dd0` line 62's
register-call literal, `0x46=70,0x3c=60`) blitted at the unit's own
`hexToScreen` position — **the same size and mechanism as every other
`MapBitsSet` marker** (org, dug-in, stack-pip, counter). No wrong/huge
source rect, no unclipped destination, no sheet-dimension misuse:
`blitImageRect`'s own clamping (`render/blit.cpp`) was re-derived by hand
against this exact call and is correct. Cropping the destination rect
(366,235)-(436,295) out of the rendered frame shows the star fits fully
inside its own 70x60 box, with the officer figure's remaining visible
slivers at the edges — confirming the two sprites share one 70x60 cell
exactly as `004d9180` draws them (marker drawn AFTER the figure, at the
SAME `pos`, `colorKey0` letting the figure show through where the star
doesn't cover).

**The source art itself is genuinely large-for-its-cell — decoded
`MAPBITS.LBM` directly** (`dump_lbm`/`crop_ppm` scratch tools) and
flood-filled the star's own opaque extent within the sheet: bbox
(285,420)-(343,478), 59x59 px, nearly filling the whole 70x60 cell — a
sharp contrast with the SIX plain `orgMarker(side,pos)` cells (dumped the
same way, `mapbits_grid.png`), each of which holds a small ~16x16 star
tucked in one corner of its own 70x60 cell, mostly colorkey. This is
deliberate source-game asset design (the shard's own `g_UnitOrgMarkerSelected`
register call is a DIFFERENT, dedicated cell from the `g_UnitOrgMarkerTable`
array `sprite_DrawUnit` indexes for the six plain variants, `map_bits.h`'s
own citation) — a bold, "you selected this leader's unit" visual flag, not
a bug in either the original or the port.

**Residual, unresolved measurement gap — flagged, not silently dismissed.**
Calibrating the oracle screenshot's own pixel scale against a fixed,
code-known quantity (the map-label font's cap-height, measured off the
SAME "Turnpike" text visible in both the oracle capture and this session's
own clean 640x480 repro render) gives roughly a 1.4-1.5x LARGER
star-width-to-text-height ratio in the oracle capture than in the repro
(oracle ≈250-280px star / ≈22-23px cap-height ≈ 11-12x; repro's KNOWN-exact
70px star / ≈8px cap-height ≈ 8.75x). This is NOT enough to explain "covers
many hexes" (would need ~4-6x), and a confirmed, independent artifact
exists in the SAME oracle screenshot batch that fully explains scale
distortion of this general size: `port-r4-panel-numbers.png` (also a
repo-owner port screenshot) is 2000x256px for what its own content shows is
the 640x115px bottom bar — a 3.125x horizontal vs. 2.23x vertical scale,
i.e. a NON-uniform aspect distortion that could only come from a resize/
export artifact, not a 1:1 screen capture. Given a confirmed distortion
mechanism already exists in this batch, the ~1.4-1.5x residual gap is most
plausibly more of the same rather than a real, uncaught rendering
difference — but this wasn't independently reproduced at exactly that
ratio, so it's recorded as a residual open question rather than closed
with full certainty.

**Verdict: NOT a code bug.** No fix applied. Regression-strengthened
instead: `map_renderer_test.cpp`'s existing "selected unit with an attached
org draws the selected-org-marker variant" test only sampled one interior
pixel, which would NOT have caught a wrong/huge source-rect regression;
it now fills the WHOLE synthetic 70x60 source cell and asserts the drawn
extent is exactly 70x60 at the hex (last in-bounds pixel present, one past
the right/bottom edge absent) — directly pins the invariant this
investigation confirmed. Full plain `ctest` green (438/438, no new test
cases — an existing one strengthened) after the change.

### Item 2 — strength-badge ink: confirmed ALREADY CORRECT; the real gap is missing box art, not ink

Re-investigated `battle_hud.cpp`'s "black+gold" strength-number ink against
a fresh, direct pixel sample of `re/oracle/27-oracle-gettysburg-1.png`'s
"951" and `re/oracle/23-oracle-post-ok-confederate.png`'s "31" (both
oracle captures, not port screenshots) — **the digit ink is black, not
pale/cream, in both.** A per-pixel histogram of a tight box around each
badge finds pure `(0,0,0)` black as one of the two or three most common
colors in every case (951: 240px; 31: 160px; boot "13": 132px), alongside
a warm gold/cream highlight accent `(≈245,229,116)` baked into the glyph
edges — the SAME two-tone ink family the code's own existing comment
(`battle_hud.cpp`'s "Fidelity fix, live-session finding #4") already cites
as sampled and confirmed against `12/13/17-*.png` for "18"/"31"/"781" in an
earlier round. This round's fresh, independent sample (different oracle
images, RGB-level not palette-index-level) reaches the same conclusion via
a different method: **no ink change needed or made.**

**What actually differs, and why the port screenshot reads as "wrong":**
`port-r4-panel-numbers.png`'s "162"/"100" badges sit directly on the bare
wood bar background with a flat gold OUTLINE (`battle_hud.cpp:700`'s
`drawFrame(..., kInkGold)`), because that's genuinely all the code draws
there today — the comment right above it already says so explicitly ("the
surrounding frame ... stays gold" as "a deferred-art placeholder marker,
not real box art"). The oracle's own badge is NOT a flat-filled box either:
scanning a clean vertical strip through "31"'s frame
(`re/oracle/23-oracle-post-ok-confederate.png`, x=424) shows a genuine
BEVELED plate — a bright top highlight `(227,206,100)`, a two-tone gold
body `(213,182,91)`/`(200,163,79)`, and a dark shadow edge fading through
`(170,120,57)→(91,31,8)→(34,3,1)` before the wood resumes — real baked
sprite art (light-top/dark-bottom emboss), not a solid fill and not a
flat-color border either. Reproducing this convincingly would mean finding
the actual source rect (almost certainly the same still-unlocated
figurine-strip sprite sheet `battlefield.md`'s Task 11 pin already flags as
deferred — "portrait/figurine/terrain-thumbnail art... frame-only
placeholders"), not swapping one flat guess (gold outline) for another
(gold fill + black outline). Guessing a fill color here risks the exact
mistake Round-3 Item 4 (Union flag art) deliberately avoided: shipping a
half-formed approximation of real, unlocated baked art.

**Verdict: NOT an ink bug — no code change.** The badge's remaining
"wrongness" is the pre-existing, already-documented missing box-art gap
(Task 11 pin, `battle_hud.cpp`'s own "deferred-art placeholder" comment),
not something this item's pixel samples justify fixing with a guess. Left
as-is, matching the "don't guess" precedent. No test changes (no behavior
changed); `ctest` unaffected.

### Item 3 — hex-outline chrome sheet (`UnitChromeSet::load()`): bounded attempt, NOT confidently pinned, dead end documented per "do not guess"

**(a) Loader side: confirmed the same zero-writer signature — but with a
clearer mechanistic picture than round-3 had.** `DAT_005f4e90` (the
full-zoom hex-outline sheet reference, `map_renderer.h`'s own citation) and
its half-zoom sibling `DAT_005acde0` are written by `FUN_00454970`
(disassembled fresh, `re/scripts/ghidra_run.sh` + scratch `DumpFunc.py`,
session-scratchpad only). This function makes SIX calls into a shared
allocator, `FUN_00455ce0(table, &counter, x, y, w, h, flag, recSize=0x14)`
— disassembled `FUN_00455ce0` itself too, confirming exactly what it does:
bump-allocate the next slot (stride `0x24=36`, matching round-3's own
`sprite_PutSprite`-record citation) in `table` and write only FIVE dwords
into it — record fields `+0=x, +4=y, +8=w, +0xc=h, +0x10=flag` — leaving
`count@+0x1c` and, critically, `pixels@+0x20` untouched. So the loader
DOES statically register real (x,y,w,h) rect metadata (extracted below) —
round-3's "zero writer" finding was specifically about the `pixels`
field, and this confirms it precisely: the metadata half of the record is
100% static and now-decoded; only the actual pixel-data population is the
genuinely dynamic, statically-unlocatable half round-3 already proved
needs a debugger watchpoint to close. Same underlying dead end, sharper
picture.

The two outline-relevant records `FUN_00454970` registers:
`DAT_005f4e90` (full zoom) ← `(x=0x122=290, y=0x89=137, w=71, h=61)` —
w/h are `g_HexCellWidth/Height + 1` (`0x005f3994`/`96`, the same 70/60
constants `hex_geometry.h` cites); `DAT_005acde0` (half zoom) ←
`(x=0x172=370, y=0xa4=164, w=31, h=36)` — w/h similarly derived from the
half-zoom cell globals set earlier in the same function
(`0x005acad4/6=0x23/0x1e=35/30`, `+1` each). Neither call references a
filename anywhere in the function body (nor does `FUN_00455ce0` — it never
touches a pixel/sheet pointer at all, purely a metadata bump-allocator),
so these coordinates alone don't identify a source `.lbm` — recorded here
so the next pass doesn't have to re-derive them.

**(b) Art side: checked every plausible candidate, none confidently
matches.** `re/export/strings.txt`'s full `.lbm` inventory (79 distinct
names) has no obviously-named candidate beyond what's already
wired — every name is accounted for by an existing loader (portraits,
terrain, HUD chrome, unit sprites, reports, cursors, etc.) except the
`MASK0-4.LBM`/`HMASK*`/`NMASK*`/`NHMASK*` family, the one genuinely
unexplained group and the team's own suggested lead. Decoded and eyeballed
all five `MASK0-4.LBM` (`dump_lbm` scratch tool): `MASK0` is road-segment
art (junction/curve/cross tile pieces, matching the road-connectivity
investigation elsewhere in this doc — unrelated); `MASK2`/`3`/`4` are a
tessellated hex fire/damage-effect texture (dark red/orange/maroon,
covering the whole sheet — plausibly a TerrFx-family overlay, also
unrelated). No hollow ring shape in any of the five.

Re-examined `MAPBITS.LBM`'s full decode (already produced for Item 1) at
`DAT_005f4e90`'s own registered coordinate: `(290,137)` sits almost exactly
on a genuine, non-colorkey (`palette index 1`, confirmed via a raw-index
dump, not just a visually-similar green) **hex-shaped region starting at
roughly `(280,140)`** — a striking 3px proximity given the coordinate came
from an independent disassembly, not a guess. This region matches
unitgfx.md's own citation that `DAT_005f4e90` is "shared with the
hex-zone-grid overlay (frame 0x76)" — i.e. the SAME sheet backs both, so
finding zone-overlay content near this exact coordinate is consistent, not
coincidental. **But the shapes there are SOLID hex fills, not hollow
rings** — a full palette histogram of `MAPBITS.LBM` (every distinct index
and its pixel count) found no candidate blue/white/red region anywhere in
the sheet with enough pixels (150+) to plausibly form a 70x60 hex-outline
stroke; the only sizeable red/blue content is the already-cataloged
flag/dot icons near the star (Item 1). Re-examined `SCRNPART.LBM`'s full
decode too (the coordinate space `FUN_00454970`'s OTHER four records —
`(455,136)`, `(530,136)`, `(181,169)`, `(0,222)` — might plausibly index,
though nothing ties them to that sheet specifically either): matches
round-3's own complete inventory exactly (portrait frames, boot/figure
icons, flag row, terrain-thumbnail samples, two button-strip rows) — no
room left for an uncatalogued ring shape.

**Verdict: NOT confidently pinned — STOPPING per the "do not guess"
instruction.** No `UnitChromeSet::load()` implemented; the gap (no hex
outline renders on selection) stays as-is, honestly absent rather than a
guessed placeholder. What's new for whoever picks this up next: the exact
static metadata (coordinates above) is now decoded, narrowing "find the
loader" to "find what fills `pixels@+0x20` for slot `DAT_005f4e90`" — a
debugger watchpoint on that one dword (same recommendation round-3 already
made for the sibling figurine-sheet dead end) is the concrete next step,
not another static pass; the coordinate proximity to `MAPBITS.LBM`'s
zone-overlay region is a real lead worth checking first under a live
debugger (confirm or rule out whether the SAME decoded `MAPBITS.LBM` bytes
already resident in memory are what gets pointed to, vs. a separate
resource).

## Round-5b: outline ring + figurine cards fully recovered (Stage 5, 2026-07-10, same session as Round-5 above)

Follow-up to Round-5's addressing-mechanism discovery. That pass's first
fetch was undersized (`w*h` bytes instead of a real row-strided read) and
only recovered ~7 of 61 rows of the outline ring, and (after correction)
zero usable figurine rows. Did one more bounded, read-only, watchpoint-free
attach: re-derived fresh record metadata (addresses are per-process, not
fixed — same formula, new session, `sheet_base` happened to land on the
identical addresses as Round-5's session, `0x016b4078`/`0x01669070`, likely
just Wine allocator determinism given an identical startup sequence, not
something to rely on) and did **two full-coverage bulk reads**
(`sheet_base + y0*640`, `(y1-y0)*640` bytes — 67200 bytes for the outline
family's whole used region, 147840 for the figurine family's) instead of
tiny per-record fetches. Detached immediately after, zero live access since.

**Outline family — fully recovered, unambiguous.** Record index 4
(`g_UnitOutlineSheetBase`/`DAT_005f4e90`'s own full-zoom base, source rect
`(290,137,71×61)`) is a **complete, clean, hollow gold/tan hexagon ring**,
pixel-exact to the registered 71×61 bounding box. Index 5 (half-zoom sibling,
`DAT_005acde0`, `(370,164,36×31)`) is the same ring shape at half scale.
This settles round-4 Item 3's "NOT confidently pinned" verdict with real
pixels — the metadata really was hex-outline-ring art, not a red herring.
Indices 0/1 (the two 70×60 records at the `-4`/`-1` frame offsets round-4
attributed to "blue at-rest"/"white selected") recovered as **fully empty**
this session — most likely because those color states are produced by a
runtime palette remap of the SAME base ring (a normal old-engine technique:
draw once, blit through a color-shift LUT) rather than distinct stored
rasters, though this isn't confirmed and is flagged for whoever wires
`UnitChromeSet::load()`. Indices 2/3 are small (24×13/27×19) unidentified
icon fragments, not obviously outline-related.

**Figurine family — fully recovered, rich and unambiguous.** All 100
populated `DAT_00582120` records (20×52 each) decoded into genuine,
detailed, immediately-recognizable art: Confederate (gray) and Union (blue)
standing infantry in day/dusk variants, cavalry, mounted officers on
horseback, and artillery pieces with crews, **each pre-composited onto its
own gold-framed card with a terrain backdrop** — visually an exact match for
the gold-bordered figurine cards in the oracle's unit info panel
(`re/oracle/13-*.png`/`23-*.png` etc., already cited elsewhere in this doc).
Two cells (source x=200, rows y=313/366 — same grid column, different rows)
are solid placeholder fills (`RGB 159,67,95`), not real art — read as a
genuinely-unused design slot, not a capture defect. Because each card
composites a portrait + mount + backdrop + frame in one cell, this may be a
runtime-COMPOSED buffer rather than a crop of one single static source
sheet — checking single-file `.lbm` provenance may not even be a coherent
question for this family.

**Source `.lbm` filename: still not identified for either family.** Checked
`MAPBITS.LBM`/`SCRNPART.LBM`/`MASK0-4.LBM` (round-4) and the full
`HEX1-18.LBM`/`NHEX1-18.LBM` family (Round-5 above) against the outline
ring's coordinates — no match on shape. Not chasing further per this doc's
"do not guess" precedent; the recovered pixels are extracted and usable
regardless of provenance.

**Deliverable**: extracted PNGs (both families, full montages, a written
README covering the addressing formula and known gaps) committed to
`re/extracted/battle-sprites/` (gitignored, same rationale as `re/oracle/`
— derived from Andy's own owned game data, not checked into git history).
Whoever wires `UnitChromeSet::load()`/the figurine panel next should start
there rather than re-deriving any of this.

**Session stability, final note**: this whole recovery (metadata dump,
bulk dump) used only short, bounded, read-only `memory read --outfile
--binary` calls with immediate `detach` — no watchpoints, no `continue`.
Zero process instability across both attach cycles this round, consistent
with Round-5's diagnosis that the earlier "crashes" were caused by
watchpoint sessions left blocked on `continue`, not by attaching per se.

Commit: this note + `re/extracted/battle-sprites/` (gitignored) +
`.gitignore` entry.
Co-Authored-By: Claude Fable 5 <noreply@anthropic.com>
Claude-Session: https://claude.ai/code/session_01NsQwD21HomARNd4nqV7WUA

## Round-6: Stage 5 final fix batch (2026-07-10, same day)

Follow-up live session, playing UNION (the opposite side from every prior
capture in this doc) specifically to probe the org-marker/selection open
questions below. Two new captures:
`29-oracle-union-own-star-selected.png` (a Union officer'd unit selected —
white outline, small corner star unchanged, no giant variant) and
`30-oracle-menubar-open.png` (a stacked Union figure group, blue at-rest
outline, menu bar visible). Both gitignored like every other oracle capture.

### Item 1 — org-marker star gate: IMPLEMENTED

Live evidence, playing Union: the small gold corner star (org/leader
attachment marker) drew ONLY on Union's own officer'd units — enemy
(Confederate) units with an attached org never showed one, selected or not.
Oracle 29 additionally settles the "does selecting swap art" question the
prior Task 9 pass had guessed wrong on: the SAME small star is present
before and after selecting the org-attached unit — no swap to
`MapBitsSet::orgMarkerSelected()`'s big cell, and no star ever grows on
select or after issuing a move/attack order. The viewer flag now resolves as follows.

#### Viewer-side readers (#297)

At 4bf856..4bf864 hotseat copies the active side to 4ed15c. Against the
computer the viewer keeps the chosen army. `BattleScreen::campaignSideFlag`
delegates to `BattleState::viewerSide`, also available to renderers and rules.

- 004b7a40 checks current player against the flag before range shading.
  BattleScreen already gates the range overlays that way.
- 004d9180 tests the attached unit's side against the flag for the commander
  star. Its other test, the commander's leader +0x8c, is 0 in every shipped
  roster and nothing writes it in a battle (unit-panel-strip.md, #368). The
  004b9990 outline follows the active side.
- 004342e0 invokes 00434300 for each side. Outside autoplay both sides spot
  normally. In autoplay the flag side runs the normal scan and its opponent
  sees all flag-side units. See `refreshSpotting` and `initiallySpotted`.
- 00432570 tests the flag for Ready and Commanders on the minimap. Both
  already use `viewerSide` in `highlightUnit`.
- 00461c30 on Enter calls 0044c7e0 to pack a type 0x4b network text record,
  copying the flag's low byte to 502b14. There is no network chat in the port.

**CORRECTED (Stage 6 Task 2) — the "big star" verdict is TRIGGER FOUND, not
closed-no-trigger.** This item's own negative live probe was accurate as far
as it went (ordinary select/move/attack play never fires it), but Stage 6's
RE-prep A read `sprite_DrawUnit`'s (004d9180) actual branch condition fresh
and found a real, reachable trigger this section's live sessions never
entered: the SELECTED (big) `g_UnitOrgMarkerSelected` cell draws instead of
the plain marker iff a leader-reassignment UI mode flag (`DAT_004ffa08`) is
active AND the unit being drawn is the current selection. That flag is set
by the `'C'`-tag order command (`input_ApplyLeaderAssignCommand`, 0044d610)
while dragging a leader onto a unit — a narrow interaction distinct from
ordinary unit selection. See `re/notes/orders.md` §7 and the
`comments.d/render.tsv` 004d9180 plate for the full citation. The item-1
regression tests below are UNCHANGED by this correction (Stage 5's
plain-marker behavior for ordinary selection is still exactly right); this
is additive — a second, narrower trigger exists alongside it, not a
replacement of Stage 5's finding. **`map_bits.h`'s header comment, however,
IS NOW KNOWN-STALE**, not merely unchanged: it still describes
`DAT_004ffa08` (via its "display trigger is unpinned" framing below) as an
unresolved/unmodeled "org info panel" toggle, when this task pins it as the
specific leader-reassignment mode flag. Left as-is here per this task's
no-`engine/`-touch scope — Task 11 (big-star wiring) owns updating that
comment (and the sibling note at line ~2945 below) when it wires the trigger.

**CLOSED (Stage 6 Task 11).** Confirmed Stage 6's own order scope (move/
attack/formation/dig-in/rest, per the stage plan) has no leader-reassignment
gesture, so the trigger stays correctly UNWIRED — `map_bits.h`'s
`orgMarkerSelected()` and `map_renderer.cpp`'s `drawOccupant` comments are
both updated to the PINNED reading above (no longer "unpinned"), closing
this item as "trigger found, documented, correctly out of this stage's
scope" rather than leaving the stale "unpinned" framing in place.

`MapRenderer::drawOccupant` uses the viewer test above and draws the
enlarged cell only for commander placement. The `[viewer297]` tests in
`map_renderer_test.cpp` check both star cells on a selected opponent and
distinguish the outline and star during hotseat, computer and spectator turns.

### Item 2 — hex-outline chrome: IMPLEMENTED (procedurally generated, not loaded)

Round-5b's memory dump recovered the real ring art (a clean 71x61 hollow
gold/tan hexagon, `re/extracted/battle-sprites/hex_outline_fullzoom.png`),
but it's gitignored and the port can't depend on it at runtime, and its
source `.lbm` was never identified (round-4 Item 3). Chose the generate
path: `UnitChromeSet::generate()` (`map_renderer.h`/`.cpp`) draws the ring
procedurally from `HexGeometry`'s own proportions — `kXPitch=53` is already
`≈3/4·kCellW`, `kCellH=60` is already `≈kCellW·√3/2`, the standard flat-top
hex relations, so the ring this draws is the same hexagon shape every other
cell in the renderer implicitly uses, just stroked (1px per row) instead of
filled. Validated with a throwaway row-by-row diff against the round-5b
dump (script not committed, same precedent as `compose_frame`/`dump_lbm`):
the geometrically "clean" values (half-width=71/4=17.75, split at the exact
center row (h-1)/2=30, each row interpolated linearly and rounded half-up)
only matched 37/61 rows; the two integer-tuned values actually shipped
(`kRingHalfWidth=17`, `kRingSplitY=31`) match 52/61 rows exactly,
remaining 9 off by precisely 1px on both edges (never more) — visually
indistinguishable at render scale. **Verdict: MATCH** (close, not
byte-exact; the real rasterizer's precise rounding rule wasn't reverse
engineered, just approximated well).

Colors: `nearestIndex` against three oracle-sampled RGB triples already
recorded elsewhere in this doc — blue `(0,0,245)` (this doc's own
"sampling (0,0,245)" outline citation, independently corroborated by the
"Camera centring/pixel cross-check" section's minimap-dot measurement using
the SAME exact triple), white `(255,255,255)` (the "CAMERA CENTRING"
section's direct sample off 13-battle-hud-selected-unit.png), red
`(234,51,35)` (the same minimap-dot measurement's red stamp — assumed to be
the same canonical UI red the enemy-selected outline uses, by analogy with
blue's already-confirmed dual use; not independently re-sampled off a
selected-enemy-outline crop specifically, so flagged as a well-founded
assumption, not a second direct measurement).

Wired in `BattleScreen::enter()` right after `ctx.palette.setMaster()` (must
follow it — `generate()` needs the live palette). `UnitChromeSet::outline()`
now returns real 71x61 cells; `vpFlag()` is untouched (separate, still
unpinned `.lbm` gap, always `nullopt` outside tests). Test seam split in
two: `forTest()` (vpFlag only, unchanged) and a new `forTestOutline()`
(outline only, at the real 71x61 pitch) — kept as two independent sheets
specifically so generating real ring art can never accidentically make
`vpFlag()` start returning stale/out-of-bounds cells. New test:
"`UnitChromeSet::generate` produces a distinctly-colored, hollow hex ring
per Outline state" (`map_renderer_test.cpp`) — checks cell size/spacing, the
flat top-edge run, a transparent (hollow) center, and each state's own
distinct nearest-index color. The two existing outline tests that used to
share `forTest()`'s 70x60 pitch now use `forTestOutline()` at 71px pitch
(offsets 0/71/142).

Self-verified (`--screenshot`, both sides, BULL1): Confederate capture shows
a crisp white flat-top hex ring around the selected HQ officer and a blue
ring on the neighbouring at-rest stack; Union capture shows the same white/
blue pair PLUS the Item-1 org star on the Union HQ unit and none on the
visible Confederate units. Visually matches oracle 29/30's ring shape and
color scheme (blue at-rest / white selected) directly. Half-zoom
(`DAT_005acde0`) is explicitly OUT of Stage 5 scope, unimplemented — noted,
not silently dropped.

### Item 3 — `battle_hud.cpp` render() split: IMPLEMENTED

Mechanical extract-method, no behavior change: `render()` now dispatches to
`drawBottomBar()` / `drawUnitPanel(side)` / `drawMinimap()`, each the exact
prior inline body with its citation comments moved along. Quality-review
seam from the Task 11 PR, finally paid down. Tests unchanged (behavior-
neutral) — full `ctest` green before and after.

### Item 4 — figurine cards: NOT implemented, verdict confirmed by direct inspection

Looked at the actual extracted card montage
(`re/extracted/battle-sprites/figurines_montage.png`) before deciding, per
the "don't force it" instruction. The rows are NOT one uniform composition:
infantry rows (`fig_0`-ish) are bare standing figures against a plain sky/
grass gradient with NO gold frame at all, while the cavalry/artillery rows
have a distinct gold-bordered nameplate strip along the bottom edge only —
inconsistent enough across the 100 cards that there is no one shared
"backdrop = a known shipped tile + a procedural gold frame" decomposition
to point at. The backdrops themselves (soft sky/grass gradients) don't
resemble `TERRAIN.LBM`'s real overhead hex-terrain art (this port already
has that loaded elsewhere, for the terrain thumbnail) closely enough to
claim they're the same asset cropped differently. **Verdict: leave as the
documented frame-only placeholder** (`battle_hud.h`'s own "Deferred to a
Task 13 fidelity pass" comment) — this genuinely looks like bespoke,
runtime-composited art with no honest self-contained reconstruction, not a
case of under-trying. The strength-badge gold plate (round-4 Item 2's own
verdict: "NOT an ink bug... the badge's remaining wrongness is the
pre-existing missing box-art gap") is unchanged for the same reason — it's
part of the same card art family.

## Stage 8 — unit detail panel field enumeration + port diff (issue #8, 2026-07-31)

**Scope note**: a prior attempt at this investigation stalled chasing a
global's writers. This pass used the string-table shortcut instead (find the
panel's label strings by id, then find the function reading those cache
slots), which cracked it in one sitting — see combat.md's Stage 8 W1-B
section for the method's first outing (the attack-result modal).

### The two panel views, and why they matter

The unit panel has **two distinct display modes**, toggled per-panel by a
byte flag (`DAT_005286c8` for the "Unit Data" half, `DAT_005286d4` for a
separate "Leader Data" half — `ui_DrawStatBlockElement`, `0047a5c0`):

- **value `!=2` (the default): `ui_DrawUnitStatBlock`** (`0049d120`) — a
  compact icon/bar view.
- **value `==2`: `ui_DrawUnitStatBlockExpanded`** (`0049c5e0`, renamed this
  pass from a bare `FUN_` tag) — a dense all-text numeric data sheet. This
  is reached by clicking the stat-block area (message-bar hint id 103,
  "Toggle Unit Data" — `re/export-resources/string_7.txt`).

**Both views were previously attributed to the same function** (the prior
Stage 6 pass's `ui_DrawUnitStatBlock` annotation cited gameplay.md's
`Org 99 Qual 81 Exp 64 / Hlth 99 #Men 43 -> 43 / Mor 91 MP18 SP 8 FP 0`
screenshot pin as *that* function's output). It isn't: matching the
screenshot's field-by-field layout against each function's own draw-call
sequence shows the citation belongs to `ui_DrawUnitStatBlockExpanded`
instead — `ui_DrawUnitStatBlock` draws no text for Org/Qual/Exp/Hlth/Mor/SP
at all (see field table below). Corrected in `re/annotations/functions.d/ui.tsv`
this pass (both rows' evidence updated, no fabrication — the mix-up is
disclosed, not silently fixed).

### Field table

**Compact view (`ui_DrawUnitStatBlock`, `0049d120` — the default, always
shown unless the player has toggled "Unit Data")**, drawn inside the
stat-block sub-rect `{77,3,145,60}` (left panel) / `{90,3,145,60}` (right
panel) — `battlefield.md`'s own Task 11 geometry pin, unchanged:

| field | value source | format | position (rel. sub-rect origin) |
|---|---|---|---|
| MP (movement) | `unit.movePoints` (roster `+0xa0`) | plain decimal text (`FUN_004d6520`) | `x+0,y+7` |
| FP (fire estimate) | `combat_FireEstimateForOwnUnit`/`ForEnemyUnit` | plain decimal text | `x+10,y+0x2f` |
| #Men (strength badge) | `combat_DrlEffectiveStrength` | plain decimal text, boxed | `x+0x73,y+0x30` |
| 4 figurine icons | unit-type + `stat7`/`stat8`/`stat9`-ish tier buckets (`FUN_0049da50`/`daf0`/`dc70`/`dbb0`, unnamed, tentative) | pictogram sprite, NOT digits | `x+0x20/0x3c/0x58/0x73,y+4` |
| **Morale bar** | `stat9` (roster `+0x7c`) | **color-coded VERTICAL BAR**, `ui_DrawVerticalBarMeter` stamps ⌈stat9/2⌉ 1px rows — height ∝ value; color via `ui_MoraleBarColorSelect` is NOT value-based (unit/mount-state gated instead — see "The morale answer" section below, fix round finding) | `x+0x73,y+0x37`-ish (`ui_DrawStatBarTriad`, `0049c3f0`) |
| Organization bar | `stat7` (roster `+0x74`) | color-coded vertical bar (3-tier color, `ui_StatBarColorTier`, REAL cutoffs `<40`/`40-59`/`>=60`, confirmed) | `x+0x35,y+0x37`-ish |
| Health bar | `stat8` (roster `+0x78`) | color-coded vertical bar (same 3-tier helper) | `x+0x51,y+0x37`-ish |
| Supply pips | `unit.supply` (roster `+0x9c`) | pip-icon meter: `supply/5` full-group pips + `supply%5` remainder pips (`ui_DrawSupplyPips`, `0049dd30`) | `x+7..,y+0x1a` |
| Strength fill bar | `strength/origMen` and `effectiveStrength/origMen`, both ×84 | 2-layer vertical bar (`ui_DrawStrengthFillBar`, `0049c310`; corrected Stage 31, `re/notes/unit-panel-strip.md`) | `x+0x88,y+0x2e` |
| Leader name | `roster.leaders[leaderIdx].name` | gold text (`FUN_0049aa30`) | panel-relative, Task 11's own pin |
| Org name | `roster.orgs[orgIndex].name` | gold text (`FUN_0049aa30`) | panel-relative, Task 11's own pin |
| Portrait | leader portrait art | blit | Task 11's own pin |
| Terrain thumbnail | unit's own hex | blit | Task 11's own pin |
| Leader mini-panel (Infl/Org/Loyl/Hlth) | leader stats | **NOT traced** (bounded, prior + this pass) | portrait sub-element, unconfirmed |

**Expanded view (`ui_DrawUnitStatBlockExpanded`, `0049c5e0` — "Toggle Unit
Data")**. **Superseded by `re/notes/unit-panel-strip.md` "Expanded view (Stage
32 pins)"**, which has the full draw list (plate, weapon picture and text,
underlines) and is what the port implements. Corrections to the table below:
#Men's two values are `origMen` (`+0xb8`) then current `men` (`+0xbc`), not
`combat_DrlEffectiveStrength`; Qual = `stat10` (`+0x84`), Exp = `stat11`
(`+0x88`); the view is not all text (a weapon picture sits above the stats).
Original text follows. Same sub-rect, ALL plain decimal text (`FUN_004d6520`/`FUN_004d5bc0`,
the SAME text-sprite machinery MP/FP/#Men already use in the compact view —
no bars, no pips, no pictograms in this view):

| row (y) | field 1 | field 2 | field 3 | field 4 |
|---|---|---|---|---|
| `+0x1b` (27) | **Org** = `stat7` (roster `+0x74`), label+value at `x+6`/`x+0x1e` | **Qual** = `stat10`, label `x+0x2e`/value `x+0x49` | **Exp** = `stat11`, label `x+0x61`/value `x+0x77` | — |
| `+0x25` (37) | **Hlth** = `stat8` (roster `+0x78`), label+value at `x+6`/`x+0x1e` | **#Men**: label `x+0x2e`, TWO values `x+0x4f` (origMen) and `x+0x73` (current men; corrected Stage 32) | — | — |
| `+0x2f` (47) | **Mor** = `stat9` (roster `+0x7c`), label+value at `x+6`/`x+0x1e` | **MP** label `x+0x2e`/value `x+0x3f` | **SP** label `x+0x51`/value `x+0x5f` | **FP** (fire estimate) label `x+0x71`/value `x+0x7f` |

This is exactly the layout `orders.md` §6/`gameplay.md` §6 already had pinned
from a real oracle screenshot (`Org 99 Qual 81 Exp 64 / Hlth 99 #Men 43 -> 43
/ Mor 91 MP18 SP 8 FP 0`) — this pass supplies the missing draw-chain
citation (it's `0049c5e0`, not `0049d120`) and the per-field roster offsets.
Every value draw in this function is a `_sprintf(&scratch, "%d")` whose
3rd (value) argument Ghidra drops from the printed call (this stage's known
by-address-arg hazard) — Org/Hlth/Mor's arguments are recovered by position
(the same `unk_0x4+0x70/+0x74/+0x78` reads `ui_DrawStatBarTriad` performs
immediately before each pair, in the compact view's own morale/org/health
bars); Qual/Exp/#Men's-2nd-value were not traced past the drop this pass
(bounded — `stat10`/`stat11` in some order for Qual/Exp, by elimination).
Labels are real STRINGTABLE strings: `re/export-resources/string_27.txt`
id 425 "Org", id 427 "Hlth", id 428 "Mor", id 429 "Qual", id 430 "Exp", id
431 "#Men"; `string_28.txt` id 432 "MP", id 433 "SP", id 434 "FP" —
`g_ResourceStringCache` slots 416/418/419/420/421/422/423/424/425
respectively. **Caution for future string-cache lookups past id ~405**: the
simple `slot = id − 1` rule this stage's fast route otherwise relies on
(confirmed for ids 1–~405 by reading `FUN_0041a570`'s literal call list)
stops holding once the loader's own id list starts skipping/reordering
ids — slot is really "the Nth `FUN_0041cb10` call in literal source order",
which only equals `id−1` while the id list has no gaps. Recompute by
counting calls for any id beyond that range, as done here.

### The morale answer

**The original displays morale TWICE, in two different formats, depending
on which panel view is active:**

1. **Default/compact view: a color-coded vertical BAR**, not a number.
   `ui_DrawStatBarTriad` (`0049c3f0`) reads `stat9` directly and feeds it to
   `ui_DrawVerticalBarMeter` (`00479fd0`), which stamps ⌈stat9/2⌉ single-pixel
   rows of one palette-index sprite, i.e. a solid bar roughly `stat9/2`
   pixels tall, colored via `ui_MoraleBarColorSelect` (`0047a030`). **Fix
   round (issue #8 review, 2026-07-31): opened.** `ui_MoraleBarColorSelect`
   does NOT read `stat9`/morale at all — it branches on the unit's own
   `UNITTYPE.TXT` class + formation state via `FUN_00464d50`/`FUN_00464ca0`,
   both of which call `FUN_00464e00`/`FUN_004650b0` (float10 formulas built
   from `combat_DrlBuildLeaderInfluenceBlock` plus the unported
   `_g_FormulaAttackNumberFriendlyScale`/`FinalScale` constants) — a
   mount/weapon-readiness predicate keyed off unit/mount state.
   **PARTIAL wall, precisely (review-round correction — an earlier draft
   said "genuinely walled", which overstated it, the same failure mode as
   the tier-cutoff claim this review round also corrected):**
   `ui_MoraleBarColorSelect` ALWAYS calls `FUN_00464d50`, which needs only
   the leader-influence block's `+0x70` slot — **already ported** (see
   combat.h's own `leaderInfluenceValue` citation). It then branches on
   `UNITTYPE.TXT` col12 (`+0x58`): the `== 0` branch reuses that same
   already-ported path, so it IS reproducible today; only the ELSE branch
   (`FUN_00464ca0` → `FUN_004650b0`) needs the block's `+0x6c` slot, which
   is genuinely unported. The port keeps ONE fixed colour as a deliberate
   call: a branch-inconsistent partial reproduction (real colours for some
   unit types, invented for others) is worse than one honest fixed colour,
   and doing it properly first needs two currently-unnamed UNITTYPE columns
   characterised rather than blind index reads. So: **the ORIGINAL's morale bar is value-proportional
   in HEIGHT but its COLOR encodes unit/mount state, not stat9** — the port
   (`engine/src/shell/screens/battle_hud.cpp`) accordingly uses a single
   fixed color for the morale bar's fill (height stays value-proportional,
   which IS faithful) rather than a value-based traffic light, which would
   have been invented. Org/Health's own tier colors (`ui_StatBarColorTier`,
   `0047a0c0`) are a SEPARATE, unrelated function with real, CODE-EXACT
   cutoffs — see the field table above and its own citation
   (`re/annotations/functions.d/ui.tsv:277`, confidence=confirmed): `<0x28`
   (40) low, `0x28-0x3b` (40–59) mid, `>=0x3c` (60) high. An earlier pass's
   "cutoffs unchased" framing on the port side was wrong — `ui_StatBarColorTier`
   had already been opened and confirmed in the same annotations pass that
   wrote that wording; corrected this fix round.
2. **"Toggle Unit Data" expanded view: a plain raw NUMBER**, `"Mor" + stat9`
   (0–99), drawn with the exact same decimal-text machinery as MP/SP/FP/#Men
   — see the expanded-view table above. This is the format the oracle
   screenshot pin (`orders.md`/`gameplay.md`) actually shows.

**So: no band/word conversion exists anywhere — morale is always the raw
`stat9` value (1–99, clamped), either as a bar's height or as literal
digits.** Both views read/write the exact same field: `stat9` is the SAME
absolute roster `+0x7c` slot `combat_DrlRecomputeUnitMorale` (Stage 8 Task 2
pin, `combat.tsv`) writes on every CR 0x1c/0x1d dispatch, and which the
port's own `rules::refreshUnitMorale` (`combat.cpp:1240-1298`) already
writes to `BattleUnit::stat9` this stage's attrition work. **The port
already has the live data the panel needs — it's a pure presentation gap,
not a data gap.**

**Correction to `docs/formats/udt.md`'s standing hypothesis.** That file's
"Hypothesis: cols 7-11 are the org/health/quality/exp/morale stat cluster"
section guesses the column ORDER as *experience, quality, health,
organization, morale* (cols 7→11) — derived from the OLD `Combat.c`
on-board-struct read order, which Stage 6's own Dyntrace section separately
found to be dead code on the real (DRL) combat path. This pass's direct
trace of `ui_DrawStatBarTriad`/`ui_DrawUnitStatBlockExpanded` — LIVE code,
reading the SAME field `combat_DrlRecomputeUnitMorale`'s CR-dispatched
write targets — gives a DIFFERENT, code-confirmed assignment for three of
the five: **`stat7` = Organization, `stat8` = Health, `stat9` = Morale**
(matching each field's own on-panel LABEL, not just its position). Qual and
Exp are `stat10`/`stat11` in an unresolved order (two candidates, two
slots, not corpus-distinguishable without a further disassembly pass —
bounded, flagged for whoever next touches `udt.md`). Recommend `udt.md`'s
hypothesis section get a follow-up correction pass; not done here (out of
this notes-only pass's remit — a `docs/formats/` edit wasn't requested and
risks scope creep past the panel question).

### Port diff — `engine/src/shell/screens/battle_hud.cpp`'s `drawUnitPanel` (~:674)

| field | original has it? | port has it? |
|---|---|---|
| Leader name | yes (both views' shared header) | **yes** (`nameFont->drawTextPreserve`, `:711`) |
| Org name | yes | **yes** (`:715`) |
| MP (movement) | yes, both views | **yes** (`:728`) |
| FP (fire estimate) | yes, both views | **yes** (`:753`) |
| #Men (strength) | yes, both views | **yes** (`displayedStrength()`, `:764`) |
| Leader portrait | yes | **yes** (blit, `:782`) |
| Terrain thumbnail | yes | **yes** (blit, `:813`) |
| 4 figurine/tier icons | yes (compact view) | **no** — frame-only placeholder (pre-existing, documented deferral) |
| **Morale** (bar in compact view, number in expanded view) | **yes, in both views** | **no — absent entirely.** No bar, no number, no toggle |
| Organization stat | yes (bar + expanded number) | **no** |
| Health stat | yes (bar + expanded number) | **no** |
| Quality stat | yes (expanded view only, per this pass's trace) | **no** |
| Experience stat | yes (expanded view only) | **no** |
| Supply (SP) | yes (pip meter, compact; number, expanded) | **no** |
| Strength fill bar | yes (compact) | **no** (the boxed `#Men` number substitutes for this today) |
| "Toggle Unit Data" interaction | yes (a click zone over the stat block) | **no** — no second view exists to toggle to |
| Leader mini-panel (Infl/Org/Loyl/Hlth) | yes (separate sub-element, not traced this pass) | **no** |

This confirms GH issue #8 exactly: the port's stat block is MP/FP/#Men only
— every other stat-block field the original shows (Morale foremost, but also
Organization/Health/Quality/Experience/Supply) is missing, in either format.

### PORT-RULE — what to add

**Minimum fix for issue #8 (morale specifically)**: add a `"Mor"` label +
`bu.stat9` decimal readout to `drawUnitPanel`, in the SAME visual language
already used for MP/FP/#Men (`font->drawTextPreserve`, black digit ink,
`kSmallFontSpec`) — this is a one-line, zero-new-data change; `stat9` is
already live on `BattleUnit` (`rules::refreshUnitMorale` keeps it current
every attack, this stage's own attrition work). Suggested placement: a new
row below the existing MP/FP column, inside `statRect` — the port's rects
are already a port-specific layout (not byte-exact throughout, per this
file's own Task 11 "HUD LAYER" note), so exact pixel placement is a judgment
call, not a citation.

**Fuller fix (matches the original's "Toggle Unit Data" expanded view)**:
add all nine fields — Org(`stat7`)/Qual(`stat10` or `stat11`)/Exp(the
other one)/Hlth(`stat8`)/#Men(current + effective, already computed)/
Mor(`stat9`)/MP/SP(`bu.supply`)/FP — as plain decimal text in the 3-row
grid the expanded-view table above lays out. All data already exists on
`BattleUnit`/`UnitRecord` except Qual/Exp's exact stat10-vs-stat11
assignment (open, harmless either way for a first cut — both are unlabeled
numbers today regardless of which is which).

**Honest opens, not invented**:
- Whether to replicate the original's TWO-VIEW toggle (compact bars vs.
  expanded numbers) or just ship one merged view showing everything as
  numbers (simpler, arguably more readable, loses the original's "quick
  glance" bar/pip aesthetic) is a design call for the build task, not
  settled here.
- The compact view's color-coded bar rendering (`ui_DrawVerticalBarMeter`)
  and the strength fill bar (`ui_DrawStrengthFillBar`) are real, cited,
  low-priority nice-to-haves — not required to close issue #8, which is
  specifically about morale being unreadable/absent.
- Qual/Exp's stat10-vs-stat11 identity: unresolved, would need a further
  disassembly pass past `ui_DrawUnitStatBlockExpanded`'s dropped sprintf
  args (bounded out this pass).
- Leader mini-panel (Infl/Org/Loyl/Hlth): still completely untraced (two
  passes now); out of scope for the morale-focused ask, flagged again for
  whoever picks up the leader-data half of the panel.

No STOPs this pass — the string-table route resolved the whole
investigation in one sitting, per the brief's own time-box steer.

### Combat and supply OK buttons (#313)

00453f70 registers MOUSE01.LBM rectangles (370,137) and (405,137),
both 35 × 18, at 5815c7 and 5815cb. Both supply dialogs (004bc930,
004bde40) and the combat report (0048fb20, variant 00429a10) use
control 0x367. Enter and Space send WM_LBUTTONDOWN in 0048fb20.
The hit invokes 00485090, with Butpress followed by the pressed and
normal frames for 60 ms each. Input that arrives during either frame
waits for the action. Other notices retain their own controls.
