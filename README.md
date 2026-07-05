# Civil War General 2 — Native macOS Port

A from-scratch native macOS rebuild of Sierra's *Civil War Generals 2* (1997),
reimplemented in C++20/SDL2 with game logic recovered from the original binary
via Ghidra. Personal project; original game assets are not distributed and are
gitignored.

## Layout

| Path | Contents |
|---|---|
| `engine/` | The C++20/SDL2 engine (CMake) |
| `tools/` | Asset viewers and format dumpers (from Stage 1) |
| `re/` | Ghidra scripts and exported analysis; the binary project itself is gitignored |
| `docs/` | Design spec, implementation plans, file-format docs, oracle setup |
| `gamefiles/` | Installed game extracted from the CD's InstallShield CABs (gitignored) |
| `iso/` | Raw CD contents (gitignored) |

## Build & run

    brew install cmake ninja sdl2
    cmake -S engine -B build -G Ninja
    cmake --build build
    ctest --test-dir build --output-on-failure
    ./build/cwg2

## Reference oracle

Setup for running the original Windows build under Wine (as a behavior-comparison
oracle) is documented in `docs/oracle/setup.md`.

## Documents

- Design spec: `docs/superpowers/specs/2026-07-04-cwg2-mac-port-design.md`
- Stage 0 plan: `docs/superpowers/plans/2026-07-05-stage0-foundations.md`
