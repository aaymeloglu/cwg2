# CWG2 Stage 5 — Battle Rendering: Design

**Date:** 2026-07-08
**Status:** Approved pending user review
**Parent:** [2026-07-04-cwg2-mac-port-design.md](2026-07-04-cwg2-mac-port-design.md) — stage 5 of 9
**Branch:** `stage5-battle-rendering` (off main @ 186d11b, Stage 4 merged)

## Goal

Parent-spec deliverable: *"Any scenario loads and renders: map, units, info
panels, scrolling."* This is a rendering/loading stage. Point the engine at any
of the 213 shipped scenarios and see a correct, scrollable battlefield with
units on it and the battle HUD around it, matched to the Wine oracle. No
gameplay logic: turns, orders, movement, and combat math are Stage 6.

## Decisions made in brainstorming

1. **Interactivity = inspection-level.** Scrolling (keys + screen-edge) and
   click-to-select a unit so the info panels populate with real roster data.
   Selection is input routing + rendering, not gameplay. No orders.
2. **Oracle: fix first, capture early.** Plan Task 1 applies the diagnosed
   `GamePath` fix and runs a capture session with Andy at the keyboard; all
   rendering tasks build against real ground truth (the Stage 4 pattern —
   the early capture there rescoped three tasks).
3. **HUD scope = the at-start set only.** Everything visible the moment a
   scenario opens (expected: unit info panel, button bars, message bar, turn
   display — the capture pins the exact set), with live data for the selected
   unit. Buttons draw but are inert. Secondary surfaces (command tent,
   weapons/generals panels, unit box, overview minimap) defer to Stage 6+.
4. **Architecture = approach A: faithful outputs, clean mechanism.**
   Transliterate the original's draw order, coordinate math, and palette
   behavior from the decompilation; run them inside our engine's structure
   (screen stack, one 640×480 indexed framebuffer, Stage 4 blit/palette
   primitives, Stage 2 clean data types). Rejected: deriving hex geometry from
   first principles (the original math is already pinned — re-deriving adds
   fidelity risk for nothing) and full transliteration of the WinG
   five-surface/dirty-rect machinery (Windows-shaped noise our simpler present
   path already replaces, proven in Stage 4).

## Ground truth this design rests on

Terrain was fully pinned in Stages 3–4 (docs/formats/tileinfo.md,
re/notes/render.md): TILEINFO `Page/X/Y` → fixed 9×8 grid of 70×60 cells in
`hex{1..18}.lbm`, cell index `(Page*9+X)*8+Y`; overlay tiles from `.MHX`
`list3`; terrain-mod sprites from `.MHX` field 16; water route via TerrFx bit
0x100.

The Stage 5 up-front investigation (re/notes/unitgfx.md, addresses cited
there) retired the parent spec's "sprite/animation format" risk:

- **Unit figures are plain LBM sheets on the same hardcoded grid.** 16 sheets:
  `NORTH1-4`/`SOUTH1-4` (640×480, full zoom) + `N1-4`/`S1-4` (320×240, half
  zoom). North/south = **army side** (Union/Confederate) — two pre-colored
  sheet families, no palette remap. 70×60 cells, 9×8 grid; each sheet carries
  4 unit gfx-classes; a class owns 24 cells = `[state:2]×[facing:4]×[strength
  tier:3]`.
- **Sprite selection is one arithmetic index:**
  `cellIndex = ((((gfxClass*2 + side)*2 + zoom)*2 + state)*4 + facing)*3 + subframe`
  with gfxClass from the unit type's UNITTYPE column (record +0x38), side from
  the unit, zoom full/half, a 2-way placement-state bit, facing 0–3, and a
  strength tier (full/reduced/low) derived from current strength vs a
  type-based threshold.
- **No walk cycles.** Units are static per state; the original animates
  movement by re-blitting along interpolated positions (Stage 6). Unit status
  markers (counter/box fallback, org/leader marker, stack pips, dug-in) are
  cells cut from `MAPBITS.LBM`.
- **Counter-fallback rule:** a unit draws as its side's counter/box (not the
  figure) when it is the selected unit, when the turn-schedule entry says so,
  when the hex is stacked (occupancy 2), or for naval classes 0xb/0xc.
- **Camera/scroll model pinned:** staggered hex layout — 53 px column pitch,
  30 px column-parity y offset, 60 px row pitch, −5 px sprite-origin bias
  centering the 70-wide cell on the 53-px column. The original precomputes
  per-hex screen coordinates at load; they are fully recomputable from these
  constants, so the port computes them at map load and the one unlocated
  original function (the coord writer) does not block anything.
- **The editor render path is dead in live play** (`g_ScenarioLoaded == 0`
  branch): ANIM.C's unit path and the `g_UnitBattleData`-reading figure
  drawers are editor-only. The port implements only the live path
  (compositor `FUN_0045d100` → per-unit `FUN_004d9180`).
- **MASK/HMASK sheets are terrain masks, not unit art**; night variants of
  every battle surface exist (`nhex`/`nhalf`/`nmask`/`nmainscr`/`nmapbits`),
  selected by the current turn-schedule entry's night flag. Units have no
  night sheets.

## Prerequisite: the oracle fix (plan Task 1)

Root cause of the Stage 4 empty battle/campaign lists (diagnosis:
docs/oracle/empty-lists-fix.md, high confidence): single-file opens fall back
`GamePath` → `CDRootPath`, but the **list enumerators build their scan
directory from `GamePath` only** — and the prefix left `GamePath=c:\game\`
(exe dir, no `scenario\`) while the data lives under `c:\cwg\`. Fix: set
`GamePath=c:\cwg\` in `drive_c/windows/civilwar.ini` (the file the game reads)
and the `drive_c/game/Civilwar.ini` copy. The Confederate-flag crash is
diagnosed as downstream of the empty list (flag handler dereferences the
current selection); re-verify after the fix.

Task 1 = apply fix + smoke checks (lists show 47 historical / 166 alternate /
17 campaigns) + a capture session with Andy at the keyboard:

- Battle screen at 2–3 known scenarios (one small, one large map), at known
  camera positions, scrolled to each map edge.
- A unit selected (each HUD panel legible), a stacked hex, a dug-in unit, a
  water hex; a night-start scenario if one exists.
- The at-start HUD panel inventory and rectangles.
- Carryover verifies that needed a working list: Confederate/US flag
  faded-vs-full polarity, name-fill-on-select on the select screens, the
  selected-unit-renders-as-counter rule.

## Architecture

New `engine/src/battle/` library (cwg2_battle), plus one new shell screen.
Components, each independently testable:

| unit | one purpose | depends on |
|---|---|---|
| `HexGeometry` | pure math: (col,row)→screen px (53/30 stagger, −5 bias); pixel→hex inverse hit-test (with the original's slack rects); visible-window calculation | nothing |
| `Camera` | (scrollCol,scrollRow) + pixel-offset formulas + edge clamping (port of the original clamp) | HexGeometry, map dims |
| `TileSet` | decode `hex{N}.lbm`/`nhex{N}.lbm`; TILEINFO row → sheet + cell rect; keeps decoded sheets and blits sub-rects (the original's extract-then-free was a memory optimization we don't need — same pixels) | assets (IFF), typed TileInfo |
| `UnitSpriteSet` | decode the 4 full-zoom sheets per side; `cellFor(gfxClass, side, state, facing, tier)` per the pinned index formula (zoom hardwired full this stage) | assets |
| `MapBitsSet` | marker/counter cells from `MAPBITS.LBM`/`NMAPBITS.LBM` | assets |
| `MapRenderer` | the compositor: per visible hex, base tile → up-to-4 overlays → terrain-mod sprite → per-occupant unit (figure or counter fallback + markers + name/strength label), original draw order, into the 640×480 indexed framebuffer via Stage 4 blit primitives; water hexes composite through the anim-tile route with the frame index advanced by the app timer | all of the above, roster |
| `BattleScreen` | shell screen: owns the above + HUD widgets + selection state + input routing (scroll keys VK 0x21–0x28 semantics, edge-scroll, click select); phase-mapped to the in-battle family — entry value 0x3a1, what `loader_ReadNscScenario` 00405080 sets on scenario load (state.md) | shell, ui |

Palette: install the battle palette via `PaletteManager` on enter (screens
invariant from Stage 4: `enter()` resolves style against the live palette
before any chrome draws); the 0x48–0x4b palette cycle runs in battle on the
1 s app timer — direction/behavior gets its oracle verdict in the fidelity
pass (the open note in palette.h).

## Data flow / loading

- **Roster joins the aggregate:** `.UDT`/`.LDR`/`.ORG` parsers exist since
  Stage 2; `ScenarioSet` gains typed roster members plus id→index resolution
  (semantics of `loader_ResolveRosterRefs` 00408b70 — unit→unittype/weapon/
  leader/org by plain linear id search; the refuted "parentOrgId echelon
  constants" myth stays out), unit→hex placement from the UDT (col,row) pair
  gated by its placement flag, and a hex→occupants index.
- **Typed TileInfo:** a typed view (id, TerrFx mask, Page, X, Y, overlay
  class) over the Stage 2 generic SPREAD parser; id→row resolution done once
  per map load (mirroring the original's cached row indices).
- **Sibling resolution goes case-insensitive** (the one Stage 4 backlog item
  battle loading actually touches).
- **Night selection:** the scenario's first turn-schedule entry (TURNTIME row
  at `ftime`) picks day vs night art family once at load. Turn *display* data
  (turn number, date/time string) comes from the same schedule — display
  only, no advancing.
- **Entry paths:** battle-select START → `BattleScreen(scenario, side)`;
  dev flag `--scenario <stem>` (optional `--side`) boots straight into a
  battle, exit 2 with a clear message on a bad stem (mirrors `--data`).
- **Music:** battle-screen cue per `SPREAD/MUSIC.TXT`; ear-check at the
  fidelity pass, per the Stage 4 precedent.

## HUD panels & selection

Panels are in-engine widgets over the battle chrome, Stage 4 screen pattern.
Art: `MAINSCRN.LBM`/`MAINSCR2.LBM` background (which variant, pinned by
capture), `PANEL.LBM`/`SCRNPART.LBM` part sheets. Rectangles come from the
capture plus the panel wndprocs' blit rects in the decomp (`ui_Unit1WndProc`
00478500 family, `ui_MessageBarWndProc` 0042c5a0, `ui_ButtonBar1WndProc`
004bad20, `ui_TurnDisplayWndProc` 004c3c10). Panels read clean roster types —
never the original's three unit-struct layouts (the combat.md hazard stays a
Stage 6 problem).

Selection: left-click → hex hit-test → select an occupant (repeat click
cycles a stack) → panels repopulate → map redraws (selected unit as counter,
per the original's rule — capture-verified). Escape/BACK returns to battle
select via the `previousPhase()` pattern.

## Error handling

- Loud parser/loader throws surface as notice dialogs at the select screen;
  START on a scenario that fails to load is a notice + stay, never a crash.
- A missing/corrupt art sheet at battle load: notice + return to select.
- Listing `problems` keep flowing to notices (Stage 4 behavior).

## Testing

- **Unit tests:** HexGeometry forward/inverse round-trips + pinned pixel
  values; unit cell-index formula against hand-computed cases; TileSet rect
  mapping vs the tileinfo.md formula; roster resolution + placement
  (including the placement gate); camera clamps at all four edges of small
  and large maps; night/day family selection.
- **Corpus test:** all 213 scenarios load through the full Stage 5 aggregate
  (roster + placement + tile resolution) with zero unexplained problems
  (SKIPs on CI without the corpus, per Stage 2 convention).
- **Pixel fidelity:** the Stage 4 render-harness pattern — compose a frame at
  a captured camera position and diff against the oracle screenshot: tile
  layer first, then units, then HUD.
- All existing gates stay green throughout: engine ctest, LintAnnotations,
  36 RE unittests, strict coverage vs BOTH `re/functions.txt` (2403/2403,
  byte-identical) and `re/functions-promoted.txt` (33/33).

## RE-lane prep (early plan task, Stage 4 Tasks 5–6 pattern)

The investigation identified ~a dozen live-path functions that need
named-with-evidence annotation rows: `FUN_004c4d00` (top redraw dispatcher),
`FUN_0045d100` (live map compositor), `FUN_004d9180` (per-unit draw),
`FUN_004d9740` (sprite selector), `FUN_004d9880` (strength tier),
`FUN_004845f0`/`FUN_0049fde0` (scroll setter/clamp), `FUN_00484800` (coord
reader), `FUN_00484700` (hexId→col,row), `FUN_004748d0` (pixel→hex hit-test),
`FUN_00442490` (mask loader), `FUN_00443dd0` (mapbits cutter), plus the
`DAT_*` globals in re/notes/unitgfx.md. The task: annotate + apply +
re-export cycle; reconcile re/notes/unitgfx.md into re/notes/render.md (or
keep it as its own lane note with cross-links); fold the oracle diagnosis
into docs/oracle/setup.md. `re/functions.txt` stays pristine; no decompiled
bodies anywhere in the repo.

## Workflow

Unchanged from Stages 1–4: this spec → writing-plans → subagent-driven
development (fresh implementer per task, two-stage review = spec-compliance
then superpowers:code-reviewer, fix loops until both pass, commit per task),
PR at the end for Andy to merge. Main thread coordinates only; stays on Fable.

## Out of scope (explicit)

Turns/orders/movement/combat and their animations (Stage 6); half-tile zoom
and the overview minimap (art + index formula support them; deferred);
command tent, weapons/generals panels, unit box, after-action surfaces;
the editor render path; multiplayer chat surface; STARTJ palette remap,
pressed-plate button art, and other Stage 4 backlog items battle rendering
does not touch.

## Amendments (2026-07-08, post-capture — re/notes/battlefield.md is authoritative)

The Task 1 capture landed same-day and moved the following (each delta is
Andy-observed ground truth superseding the RE expectation above):

1. **NEW: pre-battle briefing screen** between select-START and the battle
   (never reached by the Stage 4 oracle): `.FTD` briefing text, the two
   `.SCF` commanders with portrait art, the `.OVW` thumbnail, a start
   button. In scope (rendering-only).
2. **Battle opens with a turn modal** ("<Side> Commander: Prepare to issue
   orders." / "Turn 1 out of N"); OK dismisses and auto-selects the first
   player unit.
3. **The minimap IS at-start HUD** (floating titled window, on by default):
   draggable, click-recenters, blue/gray focused/unfocused title bar, unit
   dots + viewport rect. In scope — with the viewport rect **clamped**
   (the original lets it drift off the minimap at map edges; deliberate
   non-replication, Andy's call).
4. **Selection is right-click**, on friendly and enemy units alike; repeat
   click cycles stacks; empty-hex click does not clear. Left-click is the
   Stage 6 order gesture — inert here; the message strip renders the
   captured contextual hints.
5. **Hex outlines are unit-state chrome**: blue = friendly at rest, white =
   selected friendly, red = selected enemy.
6. **Stacked hexes draw both units' figures** (no counter/box was observed
   anywhere — unitgfx.md's counter-fallback reading needs a re-read; oracle
   wins).
7. **HUD = one bottom wood bar**: two side-by-side unit panels (Confederate
   left / Union right, independently persistent) with portrait, movement +
   ammo numbers, figurine strip with strength, name+org text, terrain
   thumbnail; a button strip with pinned hover-hint strings; the message
   strip centered in the bar. No top bar; no separate message bar.
8. **Map labels and VP flag markers render** on the map — both promoted
   from "if pinned" to required (labels are prominent; flags need a new RE
   gap for their source field + art).
9. **No water animation and no palette cycling** on the battle screen —
   the at-rest battle frame is fully static. Water composes as static
   tiles; `wantsPaletteCycle()` stays false. (Resolves palette.h's battle
   question: the cycle simply doesn't show here.)
10. Battle-select gains two small fidelity fixes while being touched for
    wiring: the center `.OVW` preview on selection, and full-color selected
    flags (polarity now pinned; the "name-fill-on-select" backlog item is
    dropped — no such behavior exists).

## Risks & open questions

- **Facing/state-bit semantics** are `probable`, not confirmed (which of 0–3
  is which direction; what flips the placement-state bit). Cheap to pin
  during implementation against capture screenshots; isolated to
  `UnitSpriteSet`/selector code.
- **HUD panel inventory/rects** unconfirmed until the capture (list above is
  the RE expectation). The spec deliberately defines the framework + target
  set, not pixel rects.
- **Water animation timing** (frame advance cadence) and palette-cycle
  behavior are capture-verified at the fidelity pass; both are isolated
  knobs.
- **Oracle fix could surprise** (wine-11 quirk beyond the ini): the
  diagnosis is high-confidence and evidence-based, but if lists stay empty
  after the fix, fall back to the symlink layout variant in
  docs/oracle/empty-lists-fix.md; worst case, Stage 5 proceeds on
  RE-notes-first ordering (terrain before units/HUD) while the oracle is
  debugged — the decision to reorder is Andy's at Task 1.
