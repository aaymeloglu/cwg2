# CWG2 Stage 4 — Engine Shell: Design

**Date:** 2026-07-07
**Status:** Approved pending user review
**Parent spec:** [2026-07-04-cwg2-mac-port-design.md](2026-07-04-cwg2-mac-port-design.md) — Stage 4 deliverable: *"Title screen and menus navigable; correct palettes, cursors, transitions."*
**Branch:** `stage4-engine-shell` (off main at f9c4d03, Stage 3 merge)

## Goal

Launching `cwg2` pointed at the game files plays the intro movies (skippable),
lands on the title/main screen, and lets the user navigate every in-scope menu
screen with correct palettes, the sprite cursor (with per-region shape
changes), and faithful transitions — stopping exactly at the battle-load
boundary (Stage 5).

## Scope

**In:** intro movies → title/main screen → new-scenario flow (scenario
select), campaign select, options, load/save shell, quit. "Load/save shell"
means the screens are navigable (lists render, cancel works); actual save/load
I/O stays in Stage 8.

**Out:** the five editor suites (scenario / leader / org / terrain-mod / unit
editors), all multiplayer screens (out of scope for the whole port), battle
loading and rendering (Stage 5), save/load I/O (Stage 8).

**Dialog look:** the original's Win32 setup dialogs are rebuilt in-engine with
**Win95-faithful chrome**, rendered behind a `WidgetStyle` interface so a
game-art themed skin can come later without layout/behavior changes
([issue #3](https://github.com/aaymeloglu/cwg2/issues/3)).

## Ground truth first

Two early tasks establish per-screen acceptance criteria, replacing the
template→screen guesses in `re/notes/ui.md`:

1. **Oracle flow capture** — record the boot→menu flow in the Wine oracle:
   screenshot per screen, cursor shape per region, transition behavior
   (what fades, what cuts, when palettes swap), menu-bar contents.
2. **PE resource dump** — extract DIALOG templates, menu resources,
   accelerators, string tables, and cursor/icon resources from `Cwg2.exe`.
   Raw dump stays gitignored (like `re/export/`); an evidence-cited findings
   note lands in `re/notes/`. Dialog templates (control IDs, positions in
   dialog units) drive widget layouts directly.

## Engine architecture

New modules, following the existing `engine/src/<area>/` layout and the
parent spec's rule that UI plumbing is clean idiomatic C++ (no Win32 pattern
imitation — no message pump, no click-region tables):

### `engine/src/ui/` — retained-mode widget toolkit

- `Widget` base + Button, ListBox, EditBox, ComboBox, RadioGroup, ScrollBar,
  Label. Hit-testing, focus, and keyboard navigation live in the toolkit.
- Layout comes from the dumped dialog templates via a dialog-unit→pixel
  conversion (font-metric based, per the Win32 rule).
- All drawing goes through a `WidgetStyle` interface; `Win95Style` is the
  only Stage 4 implementation (3D bevels, system-gray chrome).
- `FontAtlas` — carve the ~22 proportional/fixed fonts from `fonts.lbm` +
  `font5.lbm` the way the original does (`render_LoadFonts` 0049fa20,
  `render_BuildFont` 004d55c0 / `render_BuildFontFixed` 004d6480: 256
  glyph pointers per 0x80c descriptor). Menu text rendering depends on this.

### `engine/src/shell/` — screens and phase machine

- `GamePhase` — a named enum; each value documents its original
  `g_CurrentPhase` (005f3dc0) constant (`0x3d2`–`0x3e4` setup/summary range)
  and the annotation evidence, keeping behavior traceable to the DB without
  mirroring the hex values in code.
- `ScreenManager` + `Screen` interface (`enter` / `exit` / `handleEvent` /
  `render`). Enter/exit preserve the teardown-then-build semantics of
  `state_ChangePhase` (0043cce0) / `state_ExitPhase` (0043cf70), including
  the phase-change music trigger (`audio_PlayMusicId` call in the hub).
- One class per in-scope screen. Screens own their widgets; the manager owns
  transitions between screens.

### `engine/src/render/` — palette and composition

- `PaletteManager`: master 256-entry palette; 6-bit VGA→8-bit via `<<2`;
  range patches on background swaps (`render_SetPaletteRange` 004838f0);
  color cycling of entries 0x48–0x4b (`render_CyclePalette` 004837b0).
- Screens compose into the existing 640×480 8-bit framebuffer
  (`engine/src/platform/framebuffer`); present converts through the active
  palette and integer-scales via SDL (existing platform behavior).

### Cursor

- Sprite cursor: 0x2e frames of 32×32 cut from `mouse01.lbm`/`mouse02.lbm`
  (as `input_LoadCursors` 0044f3f0 does); shape selected by hover region;
  SDL system cursor hidden inside the window. There is no separate Win32
  cursor layer in the port — regions that showed a system arrow/wait cursor
  in the original map to the equivalent sprite frames.

### Transitions

- Intro sequence: `intro1.smk` / `intro2.smk` (per `main_RunIntro` 004311d0),
  skippable by key/click.
- Video playback brackets: save palette → play → restore palette, music
  paused/resumed (mirroring `video_EnterVideoMode` 00403aa0 /
  `video_ExitVideoMode` 004040f0), using the existing `SmkVideo` decoder.
- Screen changes: background `.lbm` load + palette-range patch, per the
  oracle capture's observed behavior (fade vs. cut pinned there).

### App loop (`main.cpp`)

SDL event poll → active screen update → compose → present. Replaces the
original PeekMessage pump. Startup order mirrors WinMain where it matters:
data-path validation → asset preload (fonts, cursors, palette) → intro →
title screen.

## RE lane

Batched around one Ghidra re-export cycle (pinned Ghidra 12.1.2,
`re/scripts/ghidra_run.sh`, procedure per `re/README.md`):

1. **Force-promotion pass** — promote the ~30 `LAB_` dialog/window procs
   (tables in `re/notes/ui.md`) to functions, re-export, annotate the
   promoted procs as `ui_<Screen>DlgProc` (suffix reserved in ui.md) with
   evidence. `re/functions.txt` stays pristine. How the strict-coverage
   denominator (2403/2403) accounts for promoted functions is decided in the
   implementation plan — either the gate stays keyed to `functions.txt` or
   it grows with an explicit new baseline; no silent changes.
2. **ApplyAnnotations re-run** — the same batch fixes the 4 cosmetic stale
   `FUN_`/`DAT_` refs in `comments.d` plates.
3. **types.h struct recovery** — turn the struct sketches in
   `re/notes/loader.md` / `re/notes/combat.md` into a Ghidra-applied
   `types.h`, applied in the same re-export cycle.
4. **LintAnnotations.py** — add quote-verbatim and stale-name checks, with
   unit tests extending the 26-test suite.

Ground rules carried forward: `re/export/` stays gitignored; every named
annotation carries evidence.

## Code carryovers (early, before shell work builds on those files)

- Aggregate `Scenario`/`MapData`/`Campaign` loader types with in-library
  MHX↔MPF validation (spec debt flagged "Stage 4 needs it").
- Misc cleanup batch: `from_chars`/toInt dedup; case-insensitive-equals
  dedup (ini/spread); Catch2 throw matchers; `IniDoc` member naming;
  `cwg2::sdl` namespace split; dup-library ld warning; `SmkVideo` fps guard
  + `char`-vs-`SMK_ERROR` portability; audio-clock video pacing.

## Error handling

- Engine refuses to start without a valid data path; the message says where
  to point it (existing `GameDataPaths`).
- Missing/truncated shell assets (a `.lbm`, an `.smk`) surface as an
  in-engine dialog, never a crash.
- Parsers keep failing loudly: file, offset, expected-vs-found.

## Testing

- **Unit (TDD per superpowers workflow):** dialog-unit→pixel conversion;
  widget hit-testing, focus, and keyboard navigation; palette math (6→8-bit,
  range patch, cycling); font-atlas carving against known `fonts.lbm`
  values; `GamePhase` transition semantics (exit-before-enter ordering).
- **CI:** existing 87 engine tests + annotation gates (lint, unit tests,
  strict coverage) stay green at every commit; new tests extend, never
  weaken, the gates.
- **Fidelity:** oracle side-by-side per screen at review checkpoints —
  palette, layout, cursor shapes checked against the oracle capture.

## Task shape (input to the implementation plan)

1. Oracle flow capture + PE resource dump (ground truth).
2. Force-promotion + annotations + stale plates + types.h (one re-export
   cycle).
3. LintAnnotations checks + tests.
4. Code carryovers/cleanups.
5. PaletteManager + FontAtlas.
6. Widget toolkit + Win95Style.
7. Sprite cursor.
8. App loop + phase machine + title screen + intro/transitions.
9. One task per menu screen: main menu, scenario select, campaign select,
   options, load/save shell.
10. Fidelity pass + PR.

Workflow per the established pattern: fresh implementer subagent per task,
two-stage review (spec-compliance, then code-reviewer), fix loops until both
pass, commit per task, PR at the end.
