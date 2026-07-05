# Civil War General 2 — Native macOS Port: Design

**Date:** 2026-07-04
**Status:** Approved pending user review
**Source material:** `CivilWarGeneral2.ISO` (Sierra, 1997), extracted to `iso/` and `gamefiles/`

## Goal

Rebuild Civil War General 2 as a native macOS application. Single-player at full
fidelity: all campaigns, scenarios, AI, music, sound effects, and Smacker cutscenes.
Multiplayer (DirectPlay/SIGS) is out of scope. Gameplay and art are faithful to the
original at 640×480, integer-scaled (nearest-neighbor) to modern Retina displays,
windowed and fullscreen (pillarboxed 4:3). For personal use only — original assets
are never redistributed and never committed to git.

## Approach

**Decompilation-guided reimplementation.** The original `Cwg2.exe` (32-bit x86 PE,
MSVC, 1.4MB) is decompiled with Ghidra. Decompiled output is the authoritative
reference for game rules, combat math, and AI — ported function-by-function where
behavioral fidelity matters. Everything else (windowing, I/O, UI plumbing) is written
as clean idiomatic C++. The engine is C++20 on SDL2, built with CMake.

**Reference oracle:** the original game runs under a Wine-based wrapper
(Whisky/Kegworks/CrossOver) on the development Mac. It is not a deliverable; it is
how we verify rendering and gameplay behavior when the decompilation is ambiguous.

### Rejected alternatives
- **Wine wrapper as the product** — user wants a true native rebuild.
- **Mechanical reconstruction** (compile massaged whole-binary decompiler output
  behind Win32 shims) — maximum fidelity including original bugs, but a permanently
  unreadable codebase; rejected in favor of faithful-where-it-counts.

## Original tech stack (what we replace)

| Original | Role | Replacement |
|---|---|---|
| WinG + GDI | 2D software framebuffer rendering | SDL2 window, 640×480 8-bit indexed framebuffer, palette-converted and integer-scaled each frame |
| Miles Sound System (`Mss32.dll`, `Wail32.dll`) | Audio | SDL2 audio mixer; all shipped audio is plain 8-bit PCM WAV (22050/11025 Hz mono) |
| Smacker (`Smackw32.dll`) | Cutscene video | `libsmacker` (or FFmpeg fallback) |
| DirectPlay + SierraNW/SIGS | Multiplayer | Out of scope — omitted |
| Win32 windows/dialogs/help | UI shell | Reimplemented in-engine; `.hlp`/`.wri` content out of scope except where in-game text needs it |

## Data inventory (from the disc)

- `gamefiles/WIN95/` — `Cwg2.exe`, `Data.dat` (33KB, format unknown), `Mouse.clk`
  (cursors), config files.
- `iso/CWG2DATA/SCENARIO/` — 2,343 files, ~11 extensions per scenario:
  `.MPF` (map, ASCII key=value), `.MHX` (tab-separated text), `.FTD`, `.LDR`,
  `.MLB`, `.NSC`, `.ORG`, `.OVW`, `.SCF`, `.TMD`, `.UDT` (mostly binary, undocumented).
- `iso/CWG2DATA/CAMPAIGN/` — `.CMP`, `.BTL`, `.FTD`, `.MRT` (rosters), `.TXT`.
- `iso/CWG2DATA/PICS/` — IFF ILBM (Deluxe Paint) images.
- `iso/CWG2DATA/MUSIC/`, `SOUND/` — PCM WAV.
- `iso/CWG2DATA/VIDEO/` — Smacker `.SMK`.
- `iso/CWG2DATA/SAVEGAME/`, `SPREAD/` — save data and spreadsheet-like data; these
  formats are reverse-engineered as part of Stage 2 alongside the scenario binaries.

Known-good facts: audio is plain WAV; images are standard ILBM; map files are
human-readable text. The custom binary formats and in-EXE resources (fonts, UI text,
sprites) are the reverse-engineering surface.

## Repository layout

```
cwg2/
├── engine/      C++20 + SDL2 game engine (CMake)
├── tools/       asset viewers & format dumpers
├── re/          Ghidra project, exported decompilation, function notes
├── docs/        this spec + file-format documentation produced in Stage 2
├── gamefiles/   installed game files from the CABs — gitignored
└── iso/         raw disc contents — gitignored
```

## Engine architecture

Three layers, each independently testable:

1. **Platform layer** — SDL2 window; 640×480 8-bit indexed framebuffer converted
   through the active palette and integer-scaled with nearest-neighbor; keyboard/mouse
   input; audio mixer; Smacker playback.
2. **Asset layer** — pure decoders/parsers with no game logic: ILBM, WAV, cursor,
   text formats (`.MPF`, `.MHX`), binary formats (`.BTL`, `.SCF`, `.MRT`, `.TMD`,
   sprites, `Data.dat`). Each parser is exercised against every shipped file.
3. **Game layer** — state machine (menus → setup → battle → campaign), rules engine,
   combat resolution, AI. Logic ported from the annotated decompilation.

## Stages

Each stage ends with a runnable, verifiable deliverable. Review checkpoint between
stages. Stages 1–3 may overlap; 4–9 are sequential.

| # | Stage | Deliverable |
|---|---|---|
| 0 | Foundations | Git repo; CMake/SDL2 skeleton showing scaled 640×480 window; Ghidra auto-analysis of `Cwg2.exe`; original game running under Wine oracle |
| 1 | Asset toolkit | Tools to view any image, play any sound, play any cutscene natively |
| 2 | File formats | Documented, tested parsers for all data formats (docs in `docs/formats/`) |
| 3 | Decompilation map | Annotated Ghidra project: main loop, subsystems, combat & AI routines named; subsystem map document |
| 4 | Engine shell | Title screen and menus navigable; correct palettes, cursors, transitions |
| 5 | Battle rendering | Any scenario loads and renders: map, units, info panels, scrolling |
| 6 | Core gameplay | Complete playable battle: turns, orders, movement, combat, morale — math ported from decompilation |
| 7 | AI | Play vs computer; behavior spot-checked against oracle |
| 8 | Campaigns & saves | Campaign progression with army carryover (`.MRT`); save/load |
| 9 | Polish & packaging | `Civil War General 2.app`: music/SFX wired everywhere, cutscenes, fullscreen, icon |

## Error handling

- Parsers fail loudly: offending file, offset, and expected-vs-found. No silent garbage.
- Engine refuses to start without a valid data path; clear message tells the user
  where to point it.
- Runtime asset errors (missing scenario file, truncated WAV) surface as in-engine
  dialogs, never crashes.

## Testing

- **Asset layer:** exhaustive parse tests over all shipped files (2,343 scenario files
  plus campaigns, pics, audio, video) — parsing must succeed or fail with a documented
  reason for every file.
- **Game layer:** unit tests for combat/rules formulas derived from decompiled code;
  TDD for new logic per superpowers workflow.
- **Fidelity:** side-by-side spot checks against the Wine oracle (screens, battle
  outcomes with fixed setups).

## Risks

- **Sprite/animation format** — no public documentation; likely custom. Biggest
  Stage 2 unknown. Mitigation: Ghidra shows us the loader code.
- **AI decompilation** — hardest code to read; Stage 7 is the schedule risk.
- **Fonts & UI text** — may live in EXE resources or `Data.dat`; extracted in
  Stages 2–3.
- **RNG fidelity** — faithful combat may require replicating the original PRNG;
  identified in Stage 3, ported in Stage 6.
