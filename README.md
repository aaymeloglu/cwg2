# Civil War General 2 — Native macOS Port

A from-scratch native macOS rebuild of Sierra's *Civil War Generals 2* (1997),
reimplemented in C++20/SDL2 with game logic recovered from the original binary
via Ghidra. The checkout includes scenarios, campaigns, rule tables and sound
effects. The game still uses the local CD extraction for graphics and music.

## Layout

| Path | Contents |
|---|---|
| `engine/` | The C++20/SDL2 engine (CMake) |
| `engine/data/CWG2DATA/` | 213 scenarios, 17 campaigns, 13 rule tables and 63 sound effects |
| `tools/` | `cwg2tool` — view/play/inspect original assets and game data (LBM/PCX/WAV/SMK, scenarios, campaigns) |
| `re/` | Ghidra scripts and exported analysis; the binary project itself is gitignored |
| `docs/` | Design spec, implementation plans, file-format docs, oracle setup |
| `gamefiles/` | Installed game extracted from the CD's InstallShield CABs (gitignored) |
| `iso/` | Raw CD contents (gitignored) |

## Build & run

    brew install cmake ninja sdl2 git-lfs
    git lfs install && git lfs pull   # the HD videos (engine/data/video_hd, 1.1 GB)
    cmake -S engine -B build -G Ninja
    cmake --build build
    ctest --test-dir build --output-on-failure
    ./run.sh                 # builds if needed, then runs ./build/cwg2
    ./oracle.sh              # the original under Wine (paths for this machine; docs/oracle/setup.md)

CMake links the data under `CWG2DATA` beside the executable. Both `./run.sh` and
`./build/cwg2` use `SCENARIO`, `CAMPAIGN`, `SPREAD` and `SOUND` from
`engine/data/CWG2DATA` by default. Keep `PICS` under `iso/CWG2DATA` for menus
and battles (including headless play) and `MUSIC` for the soundtrack. See the
movie playback requirements below.

`--data` takes a complete CWG2DATA directory and overrides `CWG2_DATA`. Both replace
the entire default tree, including scenarios and campaigns. The executable and
corpus tests accept the absolute path to either `iso/` or `iso/CWG2DATA` in that variable.

`aiprefs.txt`, the computer opponent's
settings, is read from the directory that stands in for the one beside `Cwg2.exe`. That defaults to
the executable's own directory, where the build copies `engine/data/aiprefs.txt` (the shipped
file, with LF line endings). `--exec-dir <dir>` (or `CWG2_EXEC_DIR`) overrides it; a directory without the file
gives the no-file defaults (attack threshold 0, change chances 0). The other dev flags are documented
beside their resolvers in `engine/src/main.cpp`.

The intro and combat movies play directly from `engine/data/video_hd/<STEM>.mp4` (Topaz Starlight
upscales of every `VIDEO/<STEM>.SMK` with matching frame count, 12 fps timing, and AAC audio),
which the build links beside the executable. The original CD's `VIDEO/*.SMK` files are not needed
to run the game. A video that is still a Git LFS pointer is skipped with a message on stderr;
`git lfs pull` fetches them.

## Asset toolkit

    ./build/cwg2tool view  iso/CWG2DATA/PICS/BACKDRP5.LBM   # left/right to browse
    ./build/cwg2tool play  iso/CWG2DATA/MUSIC/DIXIE.WAV
    ./build/cwg2tool video iso/CWG2DATA/VIDEO/CA_EG_1R.SMK
    ./build/cwg2tool info  <any .LBM/.WAV/.SMK/.OVW/.MRT/.NSC/.CMP>
    ./build/cwg2tool info  engine/data/CWG2DATA/SCENARIO/2FRED1.NSC   # scenario summary

Tests for the four bundled directories run without a CD extraction.
Full corpus tests parse every shipped asset (173 LBM, 113 WAV, 141 SMK). They look
for game data via `CWG2_DATA` (default: `iso/`) and skip if absent. Stage 2
adds typed loaders and referential-integrity tests over the full game
database — every scenario, campaign, save, and rule table on the CD (~2,900
files) parses with documented, evidence-cited semantics (see
`docs/formats/INDEX.md`).

## Reference oracle

Setup for running the original Windows build under Wine (as a behavior-comparison
oracle) is documented in `docs/oracle/setup.md`.
Current implementation boundaries and RE entry points are in
[`re/notes/implementation.md`](re/notes/implementation.md).

## Deviations from the original

The port reproduces the original's behaviour, quirks included, except where the original has a
genuine bug. Each bug the port fixes instead of reproducing is listed in
[`re/notes/deviations.md`](re/notes/deviations.md), with its ruling and the addresses it rests on.

## Documents

- Design spec: `docs/superpowers/specs/2026-07-04-cwg2-mac-port-design.md`
- Stage 0 plan: `docs/superpowers/plans/2026-07-05-stage0-foundations.md`
- Stage 1 spec: `docs/superpowers/specs/2026-07-05-stage1-asset-toolkit-design.md`
- Stage 1 plan: `docs/superpowers/plans/2026-07-05-stage1-asset-toolkit.md`
- Stage 2 spec: `docs/superpowers/specs/2026-07-05-stage2-file-formats-design.md`
- Stage 2 plan: `docs/superpowers/plans/2026-07-05-stage2-file-formats.md`
- Format docs: `docs/formats/INDEX.md`
