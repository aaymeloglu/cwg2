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
handler, gated on `DAT_004fe46c`/`DAT_004fe460`): it calls `FUN_004ddca0`,
which synchronously cascades — `campaign_SetupNextBattle` again, then
`FUN_0042c4a0` (→ `save_ReadScnFile` + `state_ChangePhase(0x3a0)`=Battle) —
all in the ONE call (`004ddca0:9-16`), not a further phase-gated step. Net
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

**`.OVW`: position visually estimated, not code-pinned.** `FUN_004497e0`
resolves and decodes the scenario's `.OVW` and calls `FUN_004329c0(uVar2,
DAT_004f2728, DAT_004f272c, &DAT_005024e0, 0)` — the two position globals
weren't resolved from the decompile. Measured off the oracle instead
(`{452,244,148,160}`, ~centered in the right panel below the portraits).
`BULL2H.OVW` alone is 240x165 — wider than this measured rect — so the
original likely scales the thumbnail down; the port does not (Task 13 flag).

**Scroll/start buttons: no baked art found.** `FULL_A.LBM` itself has no
arrow/button sprites (checked the full decode). Both rects are oracle-
measured only (`{35,402,28,29}` down-arrow, `{561,420,46,18}` start); the
port draws a procedural triangle for the arrow. `FUN_00449030`'s own
WM_COMMAND handler confirms LINE-granularity scrolling: wParam 1/2
increment/decrement `DAT_00502600` by exactly 1 per invocation — the port's
scroll button moves exactly 1 line per click to match.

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
  "A. Porter / Porter's Brigade", "T. Case / Case's Engineers") — leader
  name and unit/org name concatenated with no separator glyph observed.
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
  Stone Bridge, 17-battle-two-panels-vpflag.png) marks what is presumably a
  victory-point hex, in the owning side's colors. **[RESOLVED, Task 2]**
  source field = `g_HexFlagGrid[hex]` low-byte bits `0x10`/`0x20`/`0x30`
  (side-capture flags, same per-hex flag dword driving terrain-fx elsewhere);
  drawn by `render_DrawHexGridOverlay` (00451ea0) via `sprite_PutSprite`; see
  re/notes/unitgfx.md "Task 2 gap resolutions" #5.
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
3. **Minimap in scope** (Task 11): titled draggable window, unit dots,
   viewport rect (clamped — intentional divergence), click-recenter,
   focused/unfocused title colors.
4. **Selection = right-click** (Task 12); left-click inert in Stage 5;
   message strip shows the captured hint strings by hover context.
5. **Hex outlines** (blue/white/red) are part of unit rendering (Task 9);
   art source **resolved, Task 2**: sprites, not drawn hexagons —
   `render_DrawUnitOutline` (004b9990, friendly blue/white) and the analogous
   red-enemy-outline call in `render_RedrawHexUnits (004b9420)`; see re/notes/unitgfx.md gap 6.
6. **Stacked hexes draw both figures** (Task 9), offset vertically.
7. **Two unit panels** (Confederate left, Union right) + button strip with
   the exact hint strings above (Task 11). Buttons draw, hints render on
   hover, actions inert (except Zoom/others = Stage 6; End Turn inert).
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
  single "divide by 2" will misplace y-coordinates by a few percent. Other
  oracle PNGs in this set haven't been checked for the same non-uniformity.
- `.OVW` thumbnail scaling: `BULL2H.OVW` decodes to 240x165, but the
  briefing's own map-thumbnail area measures ~148x160 in the oracle — the
  original likely scales the image down to fit; the port does not (blits at
  native size, clipped). Needs the real `FUN_004329c0` blit call chased (its
  two position globals `DAT_004f2728`/`DAT_004f272c` and whatever scale
  factor it applies, if any) to confirm and fix if wrong.
- Briefing scroll (down-arrow) and start-button art: not found anywhere in
  `FULL_A.LBM` (checked the full decode) — likely a small atlas the
  `FUN_004497e0`/`FUN_00449950`-adjacent code loads that wasn't chased this
  task. The port draws a procedural arrow + plain "start" label instead of
  the real sprites.
- Centring constants for Camera (`kCenterX/kCenterY`): derive from
  13-*.png (selected unit hex vs screen position) during Task 5.
- Terrain stipple/dither patterns visible over open ground in several shots
  (e.g. 16/18): confirm whether that is map art (overlay tiles) or a wine
  rendering artifact — compare against our own TileSet render at Task 7.
- Button icon meanings pinned by hints; the flag plate's exact role
  (turn/side indicator?) unconfirmed.
- Briefing-screen BACK behavior; minimap toggle (can it be hidden?);
  "Toggle the Menu Bar" effect (a Windows menu bar exists in battle?!) —
  probe in the Task 13 live session.
