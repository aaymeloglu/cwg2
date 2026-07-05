# Stage 1: Asset Toolkit — Design

**Date:** 2026-07-05
**Status:** Approved
**Parent spec:** `2026-07-04-cwg2-mac-port-design.md` (Stage 1 row of the stage table)

## Goal

Native tools to view any game image, play any sound, and play any cutscene from
the original CD data — and, in building them, the engine's asset layer: the pure
decoders every later stage renders and plays through.

## Corpus facts (measured, not assumed)

| Assets | Count | Format reality |
|---|---|---|
| `PICS/*.LBM` | 173 | All `FORM…PBM ` — PC Deluxe Paint *chunky* 8-bit (not planar ILBM), ByteRun1 RLE, `CMAP` palette; 116 at 640×480, 57 at 320×240 |
| `MUSIC/*.WAV`, `SOUND/*.WAV`, `HISTORY/SOUNDS+TUNES` | 113 | All RIFF PCM; variants: 8-bit mono 11025 Hz (63), 8-bit mono 22050 Hz (35), 8-bit stereo 22050 Hz (14), 16-bit stereo 22050 Hz (1) |
| `VIDEO/*.SMK` | 141 | All SMK2 |

Also learned: `Mouse.clk` and `Data.dat` are text/INI files (Stage 2 work, noted
here because it de-risks that stage).

## Out of scope

- **`HISTORY/` multimedia encyclopedia** — it is a Macromedia Director
  application (`.DXR` movies + `HIST32.EXE` player), a separate 1990s runtime,
  not game data. Excluded from the port. (If ever wanted: ScummVM's Director
  engine plays DXR; we will not rebuild it.) The WAV files under `HISTORY/` still
  count in the corpus tests since our WAV parser should eat them anyway.
- Audio mixing (simultaneous streams) — deferred until gameplay needs it
  (Stage 4+). Stage 1 plays one stream at a time.
- Planar ILBM decoding — zero planar files exist in the corpus; the parser
  rejects non-`PBM ` FORMs with a clear error rather than guessing.

## Decisions

- **Smacker: vendor libsmacker** (small single-purpose C library, LGPL;
  DevilutionX-maintained fork at `github.com/diasurgical/libsmacker`, pinned by
  commit) rather than FFmpeg (huge dependency for one format) or writing our own
  (weeks of Huffman work, no fidelity benefit). It decodes both video and audio
  tracks of SMK2/SMK4. Wrapped behind our own interface so the C API never leaks
  into callers.
- **PBM-LBM and WAV: hand-written parsers.** Both are small, fully understood,
  and belong to the engine's asset layer where headless testability matters.
- **One tool binary** (`cwg2tool`) with subcommands, not three binaries —
  shares platform setup, keeps CMake small.

## Architecture

New library `cwg2_assets` (engine layer 2 in the parent spec), pure functions,
no SDL — same testability contract as `cwg2_platform`:

```
engine/src/assets/
├── lbm.h/.cpp       LbmImage loadLbm(path) → {width, height, pixels (indexed), palette[256]}
├── wav.h/.cpp       WavSound loadWav(path) → {sampleRate, channels, bitsPerSample, samples (bytes)}
└── smk_video.h/.cpp SmkVideo — open(path); dimensions/fps; nextFrame() → indexed pixels + palette;
                     audio() → PCM track info + data. Wraps vendored libsmacker.
third_party/libsmacker/   vendored, pinned; built as part of our CMake
```

Platform additions (`engine/src/platform/`), folding in the Stage 0 review
carryover before the leaky patterns propagate:

```
sdl_raii.h           unique_ptr deleters/wrappers for SDL_Window/Renderer/Texture
                     + per-create error logging (each failure reports its own SDL_GetError)
audio_output.h/.cpp  AudioOutput: open device for (rate, channels, bits), queue PCM,
                     query queued bytes; single stream, SDL queue API
```

The tool (`tools/cwg2tool.cpp`, linking cwg2_platform + cwg2_assets + SDL):

- `cwg2tool view <file.LBM>` — decode into `IndexedFramebuffer`, display in an
  integer-scaled window (reusing `integerScaleFactor`); ←/→ steps through other
  `.LBM` files in the same directory (sorted); Esc/close quits.
- `cwg2tool play <file.WAV>` — plays to completion via `AudioOutput` (headless —
  no window, so Ctrl-C aborts early rather than Esc).
- `cwg2tool video <file.SMK>` — frames to the scaled window at the file's fps,
  audio track through `AudioOutput`, palette updates per frame; Esc quits.
- `cwg2tool info <file>` — dispatch on extension; prints parsed header facts
  (dimensions, palette size, sample format, frame count/fps, audio tracks).
  This is the format-debugging workhorse Stage 2 builds on.
- Unknown extension / parse failure → the parser's loud error, nonzero exit.

`main.cpp` (the Stage 0 test-pattern window) migrates to the RAII wrappers; the
throwaway `fillTestPattern` stays for now — it dies in Stage 4 when real menus
arrive (per parent spec).

## Error handling

Per the parent spec: parsers fail loudly with file, byte offset, and
expected-vs-found; no silent garbage. Decode errors carry enough context to
be pasted into a Stage 2 format investigation. `cwg2tool` exits nonzero with
the parser's message on any failure.

## Testing

- **TDD with hand-built fixtures:** tiny synthetic PBM-LBM (e.g. 4×2, known RLE
  runs, 3-color CMAP) and WAV (a few samples of each variant) constructed as
  byte arrays in the tests — decoders develop red→green without touching the CD.
- **Corpus tests (the parent spec's promise):** locate data via `CWG2_DATA` env
  var, default `<repo>/iso/CWG2DATA`; if absent, tests SKIP (Catch2 SKIP) so the
  repo builds anywhere. Then: all 173 LBMs decode with dimensions in {640×480, 320×240} and a
  pixel buffer matching width×height; all 113 WAVs parse to one of the four known variants and the decoded
  sample buffer length equals the header-declared data-chunk size; all 141 SMKs open, report sane dimensions/fps, and decode their
  first 10 frames. Failures name the file.
- **Manual milestone verification:** view a known PICS backdrop, play a music
  WAV, play a short SMK with audio — screenshots/confirmation as in Stage 0.

## Risks

- **libsmacker fork freshness** — pin a commit; if the fork's CMake doesn't
  integrate cleanly, fall back to compiling its ~3 C files directly into
  cwg2_assets (they have no dependencies).
- **8-bit WAV sign convention** (unsigned PCM) and SMK audio interleaving are
  classic fencepost territory — both covered by fixture tests and by ear in the
  manual milestone.
