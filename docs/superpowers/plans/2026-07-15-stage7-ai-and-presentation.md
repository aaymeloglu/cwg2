# Stage 7 — AI Opponent + Combat Presentation Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Play a scenario against the computer — the AI plays one side through the same order lanes the human uses — with the combat A/V presentation layer live (combat sounds, SMK combat clips, unit-action SFX, event speech, endgame movies) and the three Stage 6 carryover correctness bugs fixed.

**Architecture:** Three serial milestones. M1: two RE-dig-plus-fix tasks (stacking class gate, initial formation) plus a doc closure. M2: a new one-shot `SfxPlayer` (software-mixed voice slots over the existing `AudioOutput`), spreadsheet-backed sound/clip selection ported from the Sound.c/Dg_smack.c lanes, a pure sequence builder, and a headless-safe clip-playback seam (`BattleScreen` stays SDL-free). M3: "same-lanes AI" — the DRL planner ports as a pure `cwg2_rules` module filling the original's order-queue records; a thin screen-layer driver plays one order per frame tick through the existing human order lanes (`BattleScreenInput`), so every legality gate and all of M2's presentation apply to the AI for free. Mirrors the pinned dispatch: `ai_DrlProcessOrderMessage` (00476e60) → `input_HandleAttackClick` (00416c10), the same entry human clicks use.

**Tech Stack:** C++20, SDL2, CMake, Catch2 v3 (existing); Ghidra 12.1.2 via PyGhidra (`re/scripts/ghidra_run.sh`) for the RE lane; existing `smk_player`/`smk_video` for playback; Wine dyntrace dumps (`re/extracted/dyntrace-2026-07-11/`) already on disk for M1b.

**Spec:** `docs/superpowers/specs/2026-07-15-cwg2-stage7-ai-and-presentation-design.md` — read it first. Decisions that bind this plan: (1) AI fidelity = exact where readable, bounded dig then STOP-and-report on walls, Andy rules per case; (2) entry = faithful split (single-player lane becomes vs-AI on the unchosen side, MULTI PLAYER stays hotseat) + dev flag; (3) presentation folds approved: event speech WAVs + endgame result SMKs; (4) serial milestones, one implementer at a time; (5) computer-vs-computer out of scope.

**Key RE inputs:** `re/notes/ai.md` (AI lane structure — the DRL twin family is the LIVE path; the non-Drl Ai.c/Aibrain.c family is dead in real battles, reference only), `re/notes/av.md` (audio/video lanes: Sound.c three channels, Dg_smack.c call chain, voice-id bases), `re/notes/combat.md` (§"Combat animations & attack sound" + the live combat family), `re/notes/orders.md` (order lanes, movement, stacking cost site), `re/notes/gameplay.md` §2 (presentation order: sound → defender anim → attacker anim → result modal), `docs/formats/spread.md` (VIDEO.TXT/SOUNDFX.TXT are only STRUCTURALLY parsed — semantics are this stage's job), `docs/formats/udt.md`, `re/notes/rng.md` (two rand streams — AI strategy flips + leader rolls use the CRT stream `004df000`).

---

## Context primer (read before any task)

- Build: `cmake -B engine/build -S engine && cmake --build engine/build -j`; test: `ctest --test-dir engine/build --output-on-failure` — **plain ctest, no `CWG2_DATA` env var**. 705 tests green at branch cut. Zero-warning build is a gate.
- Annotation gates (green at every commit that touches `re/`): `python3 re/scripts/LintAnnotations.py re/annotations`; `python3 re/scripts/CheckCoverage.py re/functions.txt re/annotations --strict` (2403/2403); same for `re/functions-promoted.txt` (33/33); `python3 -m unittest discover -s re/scripts -p 'test_*.py'` (36 tests, NOT pytest).
- Ghidra cycle: `re/scripts/ghidra_run.sh "$PWD/re/scripts/ApplyAnnotations.py" "$PWD/re/annotations"` then `.../ExportDecomp.py" "$PWD/re/export"`. Never paste decompiled bodies into committed files — addresses, identifiers, constants, paraphrase only. Evidence strings: double quotes = verbatim `strings.txt`; backticks = non-verbatim.
- **Raw-PE-byte verification** for any `.rdata`/`.data` constant (Ghidra in-memory reads give spurious zeros): parse the section table for RVA→file-offset, read the bytes, record BIT PATTERNS not decimals. **Distrust RE-note labels; trust shard comparison directions.** When decompile labels look circular, drop to raw disassembly.
- Tests: every assertion is a logical invariant tagged `[INV]` or a cited decompilation fact tagged `[RE file:line]`. **NO recorded-output assertions** — "the code does what the code does" tests laundered real bugs in Stage 6. New behavior gets mutation-verified teeth (reintroduce the bug, watch it fail). `engine/tests/combat_invariants.h` + `combat_harness_test.cpp` are the model.
- Screens: `BattleScreen` is SDL-free and headless-screenshotable (`./engine/build/cwg2 --data iso/CWG2DATA --scenario BULL1 [--side N] [--select c,r] [--move c,r] [--attack c,r] [--end-turn N] [--screenshot out.png]`). **Self-verify every visual/behavioral change this way and EYEBALL the result.** Anything M2/M3 adds must keep this headless path working (no hard SDL dependency inside `BattleScreen`).
- Rules layering: `cwg2_rules` links PUBLIC `cwg2_gamedata` ONLY (no render/SDL/ui). Runtime state never goes in gamedata. Order lanes live in `rules/orders.{h,cpp}` + `rules/movement.{h,cpp}` + `rules/combat.{h,cpp}`; the screen-side gesture/order dispatch lives in `shell/screens/battle_screen_input.{h,cpp}` (extracted Task 10 Stage 6) and `battle_screen.{h,cpp}`.
- Audio today: `platform/audio_output.{h,cpp}` = single-stream SDL queue (its own comment: "a mixer arrives when gameplay needs simultaneous streams" — that is Task 4). `shell/music_player.{h,cpp}` = looping streamer with a lazy device and a resilience contract (audio failure logs + self-disables, never propagates). **Follow that pattern.**
- Video today: `assets/smk_video.{h,cpp}` decoder + `shell/smk_player.{h,cpp}` `playSmk(path, SDL_Renderer*, pollSkip)` — used by `intro_screen.cpp` via `ctx.renderer`. `ctx.renderer` is null in headless runs; any new playback call must no-op cleanly then.
- Dyntrace dumps for M1b: `re/extracted/dyntrace-2026-07-11/roster.bin` (pristine BULL1 turn 1, 43 units, 0xf8 stride) + `roster_post.bin` + `dyntrace2_roster.py` (the existing parse helper) + `README.md`. Formation lives at roster `+0xb0` (types.h; writer `state_ApplyFormationChange` 0045dc00; **1 = deployed/line, 0 = march** — direction pinned Stage 6 pass 4, labels were once inverted, cite `re/CWG2/types.h` current line).
- Wine oracle policy: none scheduled this stage unless a genuinely code-uninspectable question survives its dig (per `feedback-oracle-discipline`); batch such questions with their dead-end trails for Andy instead of asking ad hoc.
- Workflow per task: fresh implementer, TWO-STAGE review (spec reviewer independently re-derives every shard/data claim — finding an error is success; then quality reviewer for DRY/simplification), polish until APPROVE, commit per task with **explicit `git add <paths>`, never `git commit -a`**. STOP-and-report beats fabricating: if a mechanism isn't pinned, stop, say what's missing, let the coordinator decide.

## File structure (what Stage 7 creates/modifies)

```
re/notes/orders.md                       MOD  Task 1: real stacking gate; Task 2: initial-formation source
re/notes/combat.md                       MOD  Task 3: FUN_0044a670 closure; Task 9: AttackResult plumbing notes
re/notes/av.md                           MOD  Task 5: SOUNDFX semantics + voice bases; Task 7: VIDEO.TXT semantics, clip selection, video-mode, toggle pref
re/notes/ai.md                           MOD  Tasks 11-12: executor arms, order-record decode, planner heuristics
docs/formats/spread.md                   MOD  Tasks 5/7: SOUNDFX.TXT + VIDEO.TXT semantic upgrade
docs/formats/udt.md                      MOD  Task 2: initial-formation column pinned (if .UDT)
re/annotations/functions.d/*.tsv         MOD  Tasks 1,2,5,7,11,12
re/annotations/globals.d/*.tsv           MOD  same

engine/src/shell/sfx_player.{h,cpp}      NEW  Task 4: one-shot SFX, 4 voice slots, software mix
engine/src/gamedata/soundfx.{h,cpp}      NEW  Task 6: SOUNDFX.TXT table + voice-id resolution
engine/src/gamedata/videotable.{h,cpp}   NEW  Task 8: VIDEO.TXT clip-selection table
engine/src/gamedata/aiprefs.{h,cpp}      NEW  Task 13: aiprefs.txt (faithful missing-file zeros)
engine/src/rules/presentation.{h,cpp}    NEW  Task 8: pure combat-presentation sequence builder
engine/src/rules/combat.h                MOD  Task 9: AttackResult carries types/terrain/variant
engine/src/rules/ai_planner.{h,cpp}      NEW  Task 13: DRL planner port -> AiOrder records
engine/src/shell/screens/ai_turn_driver.{h,cpp} NEW Task 14: one order per tick through human lanes
engine/src/shell/screens/battle_screen.{h,cpp}  MOD Tasks 6,9,10,14: SFX hooks, clip seam, event WAVs, AI turn
engine/src/shell/screens/battle_screen_input.{h,cpp} MOD Tasks 1,6: stacking route; order-voice hooks
engine/src/shell/screens/scenario_select_screen.*  MOD Task 15: vs-AI vs hotseat entry
engine/src/shell/screens/report_screen.{h,cpp} MOD Task 10: casrpt/objectiv WAVs, endgame SMK hook
engine/src/shell/app_context.h (or screen.h)   MOD Task 9: playClip seam; Task 4: SfxPlayer handle
engine/src/rules/battle_state.{h,cpp}    MOD  Task 2: formation seeded from scenario data; Task 15: aiSide
engine/src/rules/movement.{h,cpp}        MOD  Task 1: real stacking gate in stepCost/legalMoves
engine/src/main.cpp                      MOD  Tasks 9,15: seam wiring, --ai-side dev flag
engine/CMakeLists.txt                    MOD  new sources + tests
engine/tests/sfx_player_test.cpp         NEW
engine/tests/soundfx_test.cpp            NEW
engine/tests/videotable_test.cpp         NEW
engine/tests/presentation_test.cpp       NEW
engine/tests/aiprefs_test.cpp            NEW
engine/tests/ai_planner_test.cpp         NEW
engine/tests/ai_turn_test.cpp            NEW
engine/tests/movement_test.cpp           MOD  Task 1 stacking gate
engine/tests/battle_state_test.cpp       MOD  Task 2 formation seed
engine/tests/corpus_battle_test.cpp      MOD  Tasks 2,8,13,15 corpus sweeps
```

**Task order & dependencies:** Tasks 1→2→3 (M1, then Andy playtest checkpoint) → 4→5→6→7→8→9→10 (M2, then Andy playtest checkpoint) → 11→12→13→14→15→16 (M3; 13 needs 12, 14 needs 11+13, 15 needs 14). Task 5 blocks 6; Task 7 blocks 8; Task 8 blocks 9. If an RE step fails to pin a load-bearing mechanism, the task STOPs and the plan amends — it does not stall.

---

## Milestone 1 — Carryover correctness fixes

### Task 1: Stacking class gate — RE dig + fix

Andy (2026-07-16): two infantry CANNOT stack in the original. The port's class-agnostic cap-2 (from the 0045e900 `occ>1 && !enemy → cost 99999` reading) is wrong — a class gate exists that reading missed (Andy expects artillery↔non-artillery pairs only, but the dig decides).

**Files:**
- Modify: `engine/src/rules/movement.{h,cpp}`, `engine/src/shell/screens/battle_screen_input.cpp` (friendly-hex move route), `re/notes/orders.md`, annotations tsv
- Test: `engine/tests/movement_test.cpp`

- [ ] **Step 1: Re-read 0045e900 in full** (the Dijkstra step-cost fn orders.md §3a cites). The Stage 6 reading extracted the `occ>1` clause; look for a SECOND clause on the `occ==1` path — a class comparison between the mover and the occupant (UNITTYPE class column, roster `+0x2c`-family reads, or a unit-type table lookup). Also re-read its caller `0045e520` (flood fill) for a post-cost filter.
- [ ] **Step 2: If not there, widen bounded**: `state_ExecuteMoveOrder` 0045c1e0 (validation before the write), the friendly-neighbor machinery near FUN_00415960, `FUN_00415420` (the untraced alternate-cost path orders.md flags), the load-time "Too many units per hex" check 00405ff0 (its class behavior, if any), and the move-command applier `input_ApplyMoveCommand` family. Grep the export for reads of the occupant's class adjacent to occupancy counts.
- [ ] **Step 3: Pin the gate.** Record in orders.md §3a: the exact function+lines, the class pairs allowed (expectation: artillery(7)-family with non-artillery; verify against UNITTYPE.TXT class column values — 1=Inf 2=Engineer 3=Specialist 4=HQ 5=Cavalry 6=Scout 7=Artillery, legend in combat.md), and whether the gate is symmetric (does an infantry move onto artillery differ from artillery onto infantry). **STOP if no class gate is findable in the movement/validation lanes** — report the dead end + what was searched; do NOT invent a gate from Andy's expectation.
- [ ] **Step 4: Failing test** in `movement_test.cpp` (reuse the synthetic-state builders in `engine/tests/rules_test_util.h`):

```cpp
TEST_CASE("stacking: same-class pair is not a legal destination [RE orders.md sec3a <fn>:<line>]") {
    // two synthetic infantry (class 1), adjacent hexes; legalMoves for A
    // must NOT contain B's hex. Then: artillery + infantry per the pinned
    // pair rule — MUST contain it (whichever direction(s) the gate allows).
}
```

Run: `ctest --test-dir engine/build -R movement --output-on-failure` → the same-class case FAILS against current class-agnostic code.
- [ ] **Step 5: Implement** the pinned gate in `stepCost`/`legalMoves` (single home — movement.cpp; the input route in `battle_screen_input.cpp` routes friendly-hex clicks through `moveRange_`, so it inherits the fix — verify, don't duplicate). Check the other `legalMoves`/`stepCost` consumers inherit correctly: `selectApproachHex` (move-and-attack), reachability shading, AI later.
- [ ] **Step 6: All tests green; mutation check** (revert the gate → Step 4 test fails; restore). Headless verify: `--scenario BULL1 --select <inf hex>` screenshot — a same-class-occupied adjacent hex renders shaded/unreachable; an allowed-pair hex doesn't. Eyeball both.
- [ ] **Step 7: Gates + commit**: `git add engine/src/rules/movement.* engine/src/shell/screens/battle_screen_input.cpp engine/tests/movement_test.cpp re/notes/orders.md re/annotations/...` → `git commit -m "fix(rules): stacking requires the original's class gate, not class-agnostic cap-2"`.

### Task 2: Initial formation from the battle files — RE dig + fix

Andy: units start battles in EITHER formation, carried by the battle files. The port's formation-0 default in `buildBattleState` is wrong (also poisons march-penalty-at-start MP math). Formation direction pin: **1 = deployed/line, 0 = march**.

**Files:**
- Modify: `engine/src/rules/battle_state.{h,cpp}`, `docs/formats/udt.md` (if .UDT), `re/notes/orders.md`, annotations tsv
- Test: `engine/tests/battle_state_test.cpp`, `engine/tests/corpus_battle_test.cpp`

- [ ] **Step 1: Corpus-diff method (no oracle time).** Extend `re/extracted/dyntrace-2026-07-11/dyntrace2_roster.py` locally (do not commit changes to gitignored dirs; keep the script edit in the scratchpad if needed) to dump each unit's `+0xb0` formation byte from `roster.bin` (pristine BULL1 turn 1). Diff that 43-value vector against every BULL1.UDT column (the supply pin method — .UDT field 14 matched +0x9c 43/43). If a column matches 43/43, that's the candidate.
- [ ] **Step 2: Cross-verify in the shards** (mandatory even on a 43/43 hit — one scenario could be uniform): find the load-chain writer of roster `+0xb0` (the .UDT loader that fills the roster record; Stage 5/6 loader lane, `00405ff0` region) and confirm it reads the same column. If the dyntrace vector is UNIFORM (all-0 or all-1, no signal), this shard read becomes the primary method. If the field turns out NOT to be .UDT (e.g. UNITTYPE default or .SCF), follow the writer. **STOP if the writer can't be found AND the diff is uniform** — report both dead ends.
- [ ] **Step 3: Failing test** in `battle_state_test.cpp`:

```cpp
TEST_CASE("buildBattleState seeds formation from the scenario data [RE udt.md field N / orders.md]") {
    // synthetic roster row with formation column = 1 -> BattleUnit.formation == 1
    // and a row with 0 -> 0.  March-penalty coupling: MP cost lookup for the
    // march unit uses formation index 0 [RE gTerrFX 3-axis, orders.md sec1].
}
```

Plus a corpus sweep appended to `corpus_battle_test.cpp`: over all 213 scenarios, every seeded formation value ∈ {0,1}, and BULL1's vector equals the dyntrace-derived expectation (cite the dump in a comment; assert the *distribution* facts pinned by RE, not a recorded blob — e.g. `[RE]` the specific units the dump shows in march).
- [ ] **Step 4: Implement** — `buildBattleState` reads the pinned field (rename the `UnitRecord` raw column accessor if it gets a name, per house convention); delete the formation-0 default. Check consumers that assumed 0-at-start: `#340` fixture sets `formation=1` explicitly (fine); march-penalty math now correct at turn 1.
- [ ] **Step 5: Green + mutation check** (re-default to 0 → tests fail). Headless verify: BULL1 units that ship in march render march-facing sprites at turn 1 (`facing = bu.formation`) — screenshot + eyeball vs the formation vector.
- [ ] **Step 6: Gates + commit**: `git commit -m "fix(rules): seed initial formation from scenario data (was formation-0 default)"`.

### Task 3: FUN_0044a670 closure (doc-only) + M1 checkpoint

Andy confirmed fresh units cannot move after attacking → the port's MP=0-always is CORRECT and is the faithful behavior, not an owner-preferred deviation.

**Files:**
- Modify: `re/notes/combat.md` (the conditional-MP backlog item), `engine/src/rules/` comment at the MP-zeroing site if it still says "owner-preferred deviation"

- [ ] **Step 1:** Find the backlog item (grep combat.md for `0044a670`) and the code comment at the attack-MP-zeroing site (grep `engine/src/rules` for `0044a670` / `owner-preferred`). Rewrite both: MP=0-always is confirmed-correct (Andy oracle answer 2026-07-16); keep the FUN_0044a670 conditional-MP RE finding as a trivia note (the original gates the zeroing on `FUN_0044a670==0`, but the observable behavior for fresh units matches MP=0-always).
- [ ] **Step 2:** Gates (LintAnnotations only if tsv untouched — still run all four), commit: `git commit -m "docs(combat): close FUN_0044a670 conditional-MP item — MP=0-always confirmed correct"`.
- [ ] **Step 3: M1 checkpoint** — coordinator reports to Andy for a playtest pass; budget a fix round before starting M2.

---

## Milestone 2 — Combat presentation (sound & video)

### Task 4: One-shot SfxPlayer (platform capability)

**Files:**
- Create: `engine/src/shell/sfx_player.{h,cpp}`
- Test: `engine/tests/sfx_player_test.cpp`
- Modify: `engine/CMakeLists.txt`; `AppContext` gains `SfxPlayer& sfx` (wired in `main.cpp` beside `MusicPlayer`)

Model on the original Sound.c shape (av.md): 4 cached sample slots (`g_SampleSlots` 00516c40), one-shot fire-and-forget. Port shape: **4 voice slots software-mixed into one lazy `AudioOutput`** (all shipped SFX are plain PCM WAV, 8-bit mono 22050/11025 Hz — resample-to-device or open per-dominant-rate; decide from the corpus, cite it). Follow `MusicPlayer`'s pattern exactly: SDL-free header, lazy device on first play, resilience contract (missing file/device failure logs + self-disables, never propagates), `pump()` per frame.

- [ ] **Step 1: Failing tests** — pure helpers first (headless, no SDL), mirroring `music_player`'s tested statics:

```cpp
TEST_CASE("SfxPlayer::mixChunk sums active voices with clamp [INV]") {
    // two synthetic 8-bit voices -> mixed buffer == elementwise sum, clamped
    // to [0,255] for unsigned 8-bit; a finished voice contributes silence.
}
TEST_CASE("SfxPlayer voice allocation: oldest slot steals when 4 busy [RE av.md 4-slot]") { ... }
TEST_CASE("SfxPlayer missing file self-disables without throwing [INV resilience contract]") { ... }
```

- [ ] **Step 2:** Run → FAIL (no such class). **Step 3: Implement** minimal: `play(const std::string& wavName)` resolving via the existing data-path machinery (`GameDataPaths` sound dir + `resolveSibling`), `pump()`, `setEnabled(bool)`, statics `mixChunk`/`chunkSpan`-style pure fns. **Step 4:** green. **Step 5:** manual smoke: a temporary `--sfx <name>` is NOT needed — Task 6 wires real callers; instead add one integration test that constructs SfxPlayer against a temp dir (no SDL init) and exercises the disabled path.
- [ ] **Step 6: Commit**: `git commit -m "feat(shell): one-shot SfxPlayer — 4 software-mixed voice slots, MusicPlayer resilience contract"`.

### Task 5: RE-prep — sound-descriptor table + voice-base semantics

Ghidra-only. Upgrade SOUNDFX.TXT from "structural" to semantic and pin every voice-selection rule Task 6 ports.

**Files:**
- Modify: `re/notes/av.md`, `docs/formats/spread.md` (SOUNDFX section), annotations tsv

- [ ] **Step 1: `audio_LoadSoundTable` (004aee00).** Pin which file it loads (expect `SPREAD/SOUNDFX.TXT` via `loader_ReadSpreadTables` 004a0de0 or a sibling — confirm, don't assume), the `g_SoundDescTable` (00516c30) record layout, and how a sound **id** resolves to a `SOUND/*.wav` filename (SOUNDFX.TXT rows are `"Name = id"` e.g. `Infantry = 1001` — pin whether Name is the wav stem, and what id arithmetic applies).
- [ ] **Step 2: `audio_PlayUnitSfx` (004aeff0).** Pin the unit weapon/type fields it matches against the table and the exact row-selection rule.
- [ ] **Step 3: The six voice-id bases.** Pinned: select 0x3e9=1001 (004b0850), move 0x3fb=1019 (004b0320), combat 0x41c=1052 (004b06a0, keyed on the battle-record type byte — for the port, pin the equivalent ROSTER/unit-type key since `g_UnitBattleData` is the dead layout). Unresolved: 0x3f4=1012 / 0x401=1025 (button-bar 004bf2a0) and 0x408=1032 / 0x40f=1039 (unit box 0047b6f0). The 7-apart spacing (1012→1019, 1025→1032→1039) suggests base+class indexing via `FUN_00486870` (class→offset) — read the four call sites and pin which ORDER each base voices (dig-in? rest? formation? cancel?). Cross-check against SOUNDFX.TXT's names (corpus ground truth). **Bounded: if a base's order stays ambiguous after the call-site read + table cross-check, STOP-and-flag that base** (Task 6 ships the pinned ones; unpinned ones stay silent with a flagged TODO, never guessed).
- [ ] **Step 4:** Pin the combat-sound timing hook: gameplay.md §2 says sound FIRST — confirm from the live attack wrappers (0048aba0/0048c510/0048dee0/0048e740) where `audio_PlayCombatVoice` (or its DRL-side equivalent) is called relative to `video_QueueCombatClip` and the result modal.
- [ ] **Step 5:** Update av.md (voice-base table with verdicts + dead ends), spread.md SOUNDFX semantics, annotations; run all four gates; commit: `git commit -m "re(av): SOUNDFX semantics + unit-voice base map for the SFX port"`.

### Task 6: Sound tables + unit-action SFX + combat sound wiring

**Files:**
- Create: `engine/src/gamedata/soundfx.{h,cpp}`
- Test: `engine/tests/soundfx_test.cpp`; Modify: `engine/tests/corpus_battle_test.cpp`
- Modify: `engine/src/shell/screens/battle_screen.cpp` + `battle_screen_input.cpp` (order-issue hooks), `engine/CMakeLists.txt`

- [ ] **Step 1: Failing tests** — `soundfx.{h,cpp}` parses SOUNDFX.TXT into an id→wav-name table per Task 5's pins:

```cpp
TEST_CASE("SoundFxTable resolves the pinned voice ids [RE av.md voice-base table]") {
    // synthetic table rows; selectVoice(base, unitClass) returns the pinned
    // wav stem; unknown id -> nullopt (loud at call site, no fallback guess).
}
```

Corpus test: every SOUNDFX.TXT id resolves to an existing `SOUND/*.wav` (or document + assert the pinned exceptions); every pinned base+class combination lands on a real file.
- [ ] **Step 2:** Implement parser + `selectVoice`. **Step 3:** Wire callers per Task 5's verdicts: selection voice on unit select, move voice on move order issue, the pinned button-bar/unit-box order voices (formation/dig-in/rest as pinned), combat voice at attack resolution start — **before** the clip/modal sequence (§2 order), via `ctx.sfx.play(...)`. Also revisit the Stage 6 "No, sir" rejection-voice deferral (orders.md §2): if Task 5 pinned the rejection sample id, wire it here.
- [ ] **Step 4:** Green + headless check (`--scenario BULL1 --select ... --move ...` still runs; SfxPlayer disabled headless). Manual smoke with a real run for the ear-check; note observations for Andy's playtest.
- [ ] **Step 5: Commit**: `git commit -m "feat(av): unit-action + combat voices from SOUNDFX table via SfxPlayer"`.

### Task 7: RE-prep — VIDEO.TXT semantics + clip selection + video-mode

Ghidra-only. Upgrade VIDEO.TXT to semantic; pin everything Task 8/9 ports.

**Files:**
- Modify: `re/notes/av.md`, `docs/formats/spread.md` (VIDEO section), annotations tsv

- [ ] **Step 1: `video_LoadClipTable` (00403890).** Pin the parsed columns (11 cols × 328 rows; row 1 is a long quoted comment — pin how the loader skips/consumes it), the in-memory record layout, and the clip-name column(s) → `VIDEO/*.smk` mapping (corpus: 141 SMKs on disk — reconcile 328 rows vs 141 files: variants? duplicates? missing?).
- [ ] **Step 2: `video_QueueCombatClip` (00403650).** Pin the full selection rule: inputs (attacker/defender unit type, hex terrain, result/variant), the row-match logic, how MANY clips queue per attack (defender + attacker per gameplay.md §2; retreat variant — which input selects it), and the queue structure `g_QueuedClipNames` (007def80).
- [ ] **Step 3: `video_PlayQueuedClips` (00404260) + video mode.** Pin play order, the click-through/skip behavior, and `video_EnterVideoMode`/`video_ExitVideoMode` (00403aa0/004040f0) semantics the port must mirror: pause/resume music, palette save/restore, where on screen the clip presents (window rect / centering — gameplay.md observed "center-screen ~1/3 size").
- [ ] **Step 4: The clip toggle.** `DAT_005f3e09` gates playback — find its writers (options dialog? Display menu item? ini pref) and pin what UI surface controls it + its default. Task 9 wires the port equivalent (menu-102 Display item if that's the mapping; else Prefs).
- [ ] **Step 5:** Pin which attack-path call sites queue clips (the wrappers + 00497760/00498990/00498be0 per av.md) — this defines WHERE `AttackResult` needs variant data (retreat clip on retreat outcome etc.).
- [ ] **Step 6:** Update notes + spread.md, gates, commit: `git commit -m "re(av): VIDEO.TXT semantics, combat clip selection + video-mode pins"`.

### Task 8: VideoTable + pure presentation sequence builder

**Files:**
- Create: `engine/src/gamedata/videotable.{h,cpp}`, `engine/src/rules/presentation.{h,cpp}`
- Test: `engine/tests/videotable_test.cpp`, `engine/tests/presentation_test.cpp`; Modify: `engine/tests/corpus_battle_test.cpp`, `engine/CMakeLists.txt`

- [ ] **Step 1: Failing tests** — `VideoTable` parses per Task 7; corpus sweep: every referenced clip name resolves case-insensitively to a shipped `VIDEO/*.smk` (or the pinned documented exceptions), all 141 files accounted for (any never-referenced files listed in a cited comment, not silently ignored).
- [ ] **Step 2:** Implement parser. **Step 3: Failing tests** for the sequence builder — pure function, no SDL/screens:

```cpp
TEST_CASE("buildCombatPresentation: sound -> defender clip -> attacker clip -> modal [RE gameplay.md sec2 + av.md]") {
    // synthetic AttackResult{attackerType, defenderType, terrain, variant}
    // -> ordered PresentationStep list; retreat variant swaps the pinned clip
    // [RE av.md]; toggle-off yields sound+modal only.
}
```

- [ ] **Step 4:** Implement `buildCombatPresentation(const AttackResult&, const VideoTable&, ...)` returning `std::vector<PresentationStep>` (`{Sfx, Clip, Modal}` variants). Green; mutation check (reorder steps → test fails). **Step 5: Commit**: `git commit -m "feat(av): VIDEO.TXT table + pure combat presentation sequence builder"`.

### Task 9: AttackResult plumbing + clip playback in battle

**Files:**
- Modify: `engine/src/rules/combat.h` + `combat.cpp` (AttackResult gains attacker/defender unit-type ids, terrain, variant — populated where the resolver already knows them), `engine/src/shell/screens/battle_screen.cpp`, `engine/src/main.cpp` (seam wiring), `AppContext` (`std::function<void(const std::filesystem::path&)> playClip` — null in headless/tests), `engine/tests/` (combat harness gains field-population invariants)

- [ ] **Step 1: Failing test** — combat harness (`combat_harness_test.cpp` style, `[INV]`): every resolved attack's `AttackResult` carries non-default attacker/defender types + the defender hex terrain + a variant consistent with the outcome (retreat outcome → retreat variant).
- [ ] **Step 2:** Thread the fields through `resolveAttack` (the resolver already reads unit types for class gates and terrain for cover — reuse, don't re-derive). Green.
- [ ] **Step 3:** Wire `BattleScreen`: on attack resolution, run `buildCombatPresentation`; play steps — `ctx.sfx` for sound, `ctx.playClip` for clips (skip when null → headless/tests unchanged; skip when toggle off per Task 7's pin), modal queue last (existing mechanism). `main.cpp` binds `playClip` to a `playSmk`-backed impl with Task 7's video-mode semantics (pause music via existing `MusicPlayer::stop/play` or a pause API if trivial; palette snapshot/restore mirrors the Task-13 overlay precedent in `battle_screen.cpp`).
- [ ] **Step 4:** Clip toggle wired to the pinned surface (menu-102 Display item or Prefs — per Task 7 verdict, faithful default). **Step 5:** Headless gate: full existing ctest green (no SDL regression); real-run smoke: `--scenario BULL1 --select ... --attack ...` with renderer — clips play in pinned order, click skips, palette/music restore. Eyeball + note for Andy.
- [ ] **Step 6: Commit**: `git commit -m "feat(av): combat SMK clips end-to-end — AttackResult plumbing, playClip seam, video-mode semantics"`.

### Task 10: Folds — event speech WAVs + endgame result SMKs

**Files:**
- Modify: `engine/src/shell/screens/command_tent_screen.cpp` (cmdtent.wav), `report_screen.cpp` (casrpt.wav; objectiv.wav on the objectives route), `battle_screen.cpp` (night1/night2 on the night flip), endgame flow (winc/losec/winu/loseu.smk before the endgame report), tests where logic is pure

- [ ] **Step 1:** RE micro-pins (read, don't guess): `audio_PlayEventWav` (004afb20) — confirm which event fires which file and WHEN (night1 vs night2 selection; casrpt on open?); `video_PlayEndgameSmk` (00458ec0) — side×outcome → filename mapping (winc = Confederate win? verify from the caller 00458d30's branch on the grading/side, cite it).
- [ ] **Step 2:** Failing test for the pure mappings (`endgameSmkName(side, outcome)`, `nightWavName(...)` — table fns in a small header, cited); implement; wire the four surfaces through `ctx.sfx`/`ctx.playClip`-style calls (speech WAVs are one-shots through SfxPlayer — they're plain PCM WAVs; if a file exceeds slot assumptions, stream via a second MusicPlayer-shaped channel — decide from the corpus files' sizes, cite).
- [ ] **Step 3:** Green + headless intact; real-run ear/eye check. **Step 4: Commit**: `git commit -m "feat(av): event speech WAVs + endgame result SMKs (approved folds)"`. **Step 5: M2 checkpoint** — report to Andy for the presentation playtest; budget a fix round.

---

## Milestone 3 — The AI seat

### Task 11: RE-prep — DRL executor lane + order records

Ghidra-only. The LIVE executor: `ai_DrlProcessTurn` (00475740) → `ai_DrlGetNextOrder`/`ai_DrlExecuteOrder` → `ai_DrlProcessOrderMessage` (00476e60) → `input_HandleAttackClick` (00416c10). The non-Drl Ai.c family is dead in battles (`g_ScenarioLoaded==0` gate) — reference for shared shapes only; **do NOT assume the twins share data layouts** (ai.md hazard).

**Files:**
- Modify: `re/notes/ai.md`, annotations tsv

- [ ] **Step 1: Executor arms.** Read `ai_DrlExecuteOrder`'s switch arm by arm: pin each action code's meaning (codes observed 2–7, 0x47–0x4c; 0x49 = terminator) — which port order lane each maps to (move/attack/formation/dig-in/rest/resupply/flee/pass). Keep the action-code enum distinct from the `ai_TraceOrder` phase codes (known trap).
- [ ] **Step 2: Order record decode.** The 0x24-byte (9-dword) record: pin the 7 unknown dwords (+0x00,+0x08,+0x0c,+0x10,+0x18,+0x1c,+0x20) from executor reads — expect target hex, secondary unit/group id, priority/score. Cite per-field reads.
- [ ] **Step 3: `ai_DrlProcessOrderMessage` (00476e60).** The order→input funnel: pin how an attack order becomes an `input_HandleAttackClick` call (argument construction, target hex source), how moves route (AUTOMOVE flood/steps? `ai_AutoMoveFindPath` 004821e0 family — pin the cost fn interiors NOW if the AI's path choice depends on them), and the follow-up logic on `g_AiOrderResult` (0x71/0x72/0x75 branches — retry/next/abort semantics).
- [ ] **Step 4: Pacing + turn shape.** Pin how one AI half-turn flows: per-idle-tick one order (main_IdleTick gate `DAT_005f44d4==0`), what starts the AI half (who calls `ai_DrlSetupTurnOrders`), what ends it (terminator order → end-turn command?), how the end-turn/bulk-resupply surfaces behave on an AI half, and where str-656 "Enemy troop movements detected!" fires (its caller + dismissal).
- [ ] **Step 5: `g_AiAutoPlay` (005f4e58) encoding** — on/off vs per-side; plus how the ORIGINAL decides which side is the computer in single-player (the seat-assignment write site) — Task 15 mirrors it.
- [ ] **Step 6:** ai.md update (executor-arm table, record layout, pacing narrative, seat encoding), gates, commit: `git commit -m "re(ai): DRL executor arms, order-record decode, pacing + seat encoding"`.

### Task 12: RE-prep — DRL planner heuristics

Ghidra-only. The schedule risk: `ai_DrlSetupTurnOrders` (004a6e70) + drlaibrn.c (32 fns, ~2 named). Decision 1 binds: exact where readable; bounded dig then **STOP-and-report** per wall — Andy rules grind/approximate/descope per case.

**Files:**
- Modify: `re/notes/ai.md`, annotations tsv

- [ ] **Step 1: Planner skeleton.** Map `ai_DrlSetupTurnOrders`'s call sequence (the DRL mirror of the local path's 4-step 00487720/00487300/00487770/00487070). Name each step's role from its outputs (orders appended? groups built? scores written?).
- [ ] **Step 2: Strategy application.** How `ai_CalculateGlobalStrategy` (0043af20) / `g_AiGlobalStrategy` / group orders reach the DRL planner (shared? DRL-own twin?); the aiprefs knobs' consumption points on the DRL path; the `rand()%100 < changeChance` flip sites and WHICH rand stream (expect CRT 004df000 — cite).
- [ ] **Step 3: Per-decision reads.** For each planner decision the executor consumes: unit-for-order pick, attack-target scoring (`combat_FirePowerAttackCalc` 004c6240 is the LOCAL path's scorer — pin the DRL twin's scorer; guardrail: fire-estimate fns 00465b50/00465df0 are already ported), move-destination choice, dig-in/rest/formation decisions, group/combat-line building ("AI ERROR: Cannot build Combat Line based upon" anchors it). Extract the arithmetic: thresholds, weights, tie-breaks — raw-PE-verify any float constants.
- [ ] **Step 4: pattern.c ONLY as pulled in.** When a planner step calls into pattern.c/pattsupp.c, do a bounded read of that specific callee (role + outputs). If its interior is load-bearing and unreadable, **STOP-and-report**: what it computes (from callers), what was tried, the smallest approximation that would unblock — Andy decides.
- [ ] **Step 5:** ai.md rewrite of the "Opaque boundaries" section into verdicts (pinned rule / approximation-approved / descoped), gates, commit: `git commit -m "re(ai): DRL planner heuristics — decision rules extracted, walls flagged"`.

### Task 13: aiprefs loader + rules-layer AI planner

**Files:**
- Create: `engine/src/gamedata/aiprefs.{h,cpp}`, `engine/src/rules/ai_planner.{h,cpp}`
- Test: `engine/tests/aiprefs_test.cpp`, `engine/tests/ai_planner_test.cpp`; Modify: `engine/tests/corpus_battle_test.cpp`, `engine/CMakeLists.txt`

- [ ] **Step 1: aiprefs — failing tests**:

```cpp
TEST_CASE("aiprefs missing file yields ZEROS for the four unseeded knobs [RE ai.md aiprefs]") {
    // no file -> attackThreshold==0, all three change chances==0,
    // defensiveVpWeight==10, defensiveMoraleWeight==15 (static-initialized pair)
}
TEST_CASE("aiprefs parses the shipped keys [RE ai.md table]") { ... }
```

Implement (`gamefiles/WIN95/aiprefs.txt` is the shipped instance — resolve via the data-path machinery per where the original reads it; Task 11/12 pin the path). Commit separately: `git commit -m "feat(gamedata): aiprefs.txt loader with faithful missing-file behavior"`.
- [ ] **Step 2: AiOrder + planner — failing tests.** `AiOrder` mirrors the pinned 0x24-record fields (cited per field). Planner: `planAiTurn(const BattleState&, const AiPrefs&, Rng&) -> std::vector<AiOrder>` — pure, deterministic given the seam.

```cpp
TEST_CASE("planAiTurn is deterministic under a seeded Rng [INV port-internal anchor]") {
    // same BULL1-built state + StdRng(12345) twice -> identical order vectors
    // (two-runs-equal, NO hardcoded order blob)
}
TEST_CASE("planner emits only orders the rules layer accepts [INV]") {
    // every planned order applied through the real order lanes succeeds or is
    // the pinned retry case [RE ai.md g_AiOrderResult semantics]
}
// + one unit test PER PORTED DECISION RULE with corpus-real inputs, each
// citing its ai.md rule line [RE]; mutation-verify at least the strategy
// threshold and the target-scoring comparison.
```

- [ ] **Step 3:** Implement per Task 12's verdicts — strategy pick, group/unit iteration, per-order decisions, terminator. Approximations (if any were Andy-approved) carry loud `// APPROXIMATION (Andy-approved <date>):` comments. RNG uses the existing seam; strategy-flip + any planner rolls documented as CRT-stream sites.
- [ ] **Step 4:** Corpus sweep: `planAiTurn` runs on every one of the 213 scenarios' opening states without throwing; emitted order counts ≤ the original's MAX_AI_ORDERS bound (0x1450) `[RE ai.md]`. Green + gates + commit: `git commit -m "feat(rules): DRL AI planner port — order records from BattleState"`.

### Task 14: AI turn driver (screen layer) + modal

**Files:**
- Create: `engine/src/shell/screens/ai_turn_driver.{h,cpp}`
- Test: `engine/tests/ai_turn_test.cpp`; Modify: `battle_screen.{h,cpp}`, `engine/CMakeLists.txt`

- [ ] **Step 1: Failing tests** — driver is constructible headless (it drives `BattleScreenInput`/order lanes, no SDL):

```cpp
TEST_CASE("AI half-turn: one order per tick, ends with end-turn [RE ai.md pacing]") {
    // BULL1 state, AI side, seeded planner -> tick() consumes one order each
    // call; after the terminator the driver issues end-turn exactly once.
}
TEST_CASE("AI-played half preserves all combat/movement invariants [INV]") {
    // run a full AI half on BULL1; assertAttackInvariants-style sweep + state
    // snapshot invariants after every order (reuse combat_invariants.h).
}
```

- [ ] **Step 2:** Implement: at AI half-start, show the str-656 modal ("Enemy troop movements detected!" — verbatim from strings.txt, cite the id) via the existing modal queue, run `planAiTurn`, then per frame tick execute one order through the SAME entry points human gestures use (the `BattleScreenInput` order-issue methods / `rules` lane calls it delegates to — reuse, never a parallel apply path); camera-recenter per order (existing move-animation + recenter machinery fires automatically since the orders go through the real lanes); rejected orders follow the pinned `g_AiOrderResult` retry/skip semantics. AI end-turn: bulk-resupply per Task 11's pin (auto-resolved or modal — whatever the original does on an AI half; if the original shows nothing, auto-resolve silently, cited).
- [ ] **Step 3:** Undo interaction: human undo stack must not span the AI half (clear at AI half start `[INV]` — cite the Stage 6 undo-clearing conventions). Selection/panel behavior during AI half: pin from Task 11 (does the original show the AI's selected unit?) — implement as pinned.
- [ ] **Step 4:** Green + mutation check (drop the invariant sweep's order application → fails). Headless run: `--scenario BULL1 --ai-side 1 --end-turn 1 --screenshot` (flag arrives Task 15 — for now drive via test). **Step 5: Commit**: `git commit -m "feat(shell): AI turn driver — one order per tick through the human order lanes"`.

### Task 15: Entry split + end-to-end AI battle

**Files:**
- Modify: `engine/src/shell/screens/scenario_select_screen.*` (+ the main-menu/multiplayer route that reaches it), `engine/src/rules/battle_state.h` (`aiSide` on BattleState or BattleModel — pick the layer that keeps rules pure; the DRIVER cares, the rules don't), `engine/src/main.cpp` (`--ai-side 0|1` dev flag), `engine/tests/corpus_battle_test.cpp`

- [ ] **Step 1:** Wire the faithful split: the single-player lane (main menu → scenario select → flag pick → briefing → battle) sets the AI on the unchosen side (mirroring the original's seat-assignment site per Task 11 Step 5); the MULTI PLAYER lane keeps both-human hotseat exactly as today. `--scenario` alone stays hotseat (existing tests unchanged); `--ai-side N` adds the AI seat headlessly.
- [ ] **Step 2: Failing test** — end-to-end: build BULL1, AI side 1, seeded; alternate human-noop halves (end-turn immediately) and AI halves for 4 turns: invariants hold every order, turn counter advances, no illegal states; then let checkBattleEnd's turn-limit path fire on a short synthetic schedule → battle reaches a graded outcome with an AI seat `[INV]`.
- [ ] **Step 3:** Implement; green; headless screenshot of an AI mid-half (units visibly moved). Real-run smoke vs the entry flow both lanes. **Step 4: Commit**: `git commit -m "feat(shell): vs-AI entry — single-player lane seats the AI on the unchosen side"`.

### Task 16: Fidelity pass + gates + PR

- [ ] **Step 1: Self-audit** — grep the stage's `TODO`/`APPROXIMATION`/`STOP` markers; re-run the seeded AI determinism + presentation tests 3× (flake check); reconcile ai.md/av.md claims against shipped code (stale-note sweep).
- [ ] **Step 2: Oracle batch (only if warranted).** Collect any surviving genuinely code-uninspectable questions (candidates: AI turn pacing/feel vs the original, clip presentation feel, unpinned voice bases) — each with its dead-end trail. Present to Andy as ONE batch; fold verdicts into fix rounds.
- [ ] **Step 3: Andy's M3 playtest** — full vs-AI battles. Budget fix passes (Stage 6 precedent: playtest is the most productive bug source). Every flagged item gets an explicit planned-vs-bug answer.
- [ ] **Step 4: Gates** — build zero-warning; plain ctest ALL green; LintAnnotations; CheckCoverage --strict ×2 (2403/2403, 33/33); re/scripts unittests (36); tree clean.
- [ ] **Step 5: PR to main** (Andy merges; squash like Stages 3-6): deliverable statement, per-task summary, gate results, deviations, deferred backlog carried forward.

---

## Quality fold ledger (durable next-touch record — Task 16's self-audit greps this)

Accumulated fold-into-next-touch items from Tasks 4-10's quality reviews,
reconciled to actual file:line (M2 close, 2026-07-16). Each fires on the
NEXT task that touches the named file; none blocks a PR on its own.

1. DONE (5c4482a). `engine/src/rules/combat.cpp` — the defender-side
   rout/retreat resolution block (~:933-949) and the attacker-side
   kRangedMutual mirror (~:1056-1069) are a near-verbatim 15-line
   orchestration dup (routCheck → retreatCheck → resolveRetreatOrDestroy →
   outcome-kind mapping). Fold: a shared
   `resolveMoraleOutcome(state, unitIdx, opponentIdx, awayFromHex, ...)`
   helper; both call sites are mutation-tooth covered, so behavior-neutral.
2. `engine/src/shell/screens/battle_screen.h` — `endgameSmkName` is a pure
   (side, BattleGrade) → filename mapping placed on BattleScreen, against the
   Task 8 precedent (pure presentation mappings live in rules/presentation.h,
   gamedata-only deps). Fold BEFORE Stage 8's campaign flow consumes it: move
   beside buildCombatPresentation (or beside BattleGrade in rules/turn.h).
3. `engine/src/shell/sfx_player.cpp` (~:150 in the pump) — reimplements
   `MusicPlayer::chunkSpan`'s span arithmetic inline. Fold on next touch of
   either audio player: lift chunkSpan to a shared free function (not a
   method of either class).
4. `engine/src/shell/sfx_player.cpp` + `music_player.cpp` — the lazy
   AudioOutput-open try/catch(log+disable) block is the same ~10-line shape
   in both `play()` methods. Fold with item 3 when either file is touched:
   a shared `openDeviceOrDisable(...)` helper.
5. DONE (e56ccbc). `engine/src/gamedata/soundfx.cpp` (~:31-37) +
   `videotable.cpp` (~:66-73) — the legend-skip data-row gate
   (`atoi in (0,10000)` predicate) is duplicated verbatim. Fold on next touch
   of either: a small `assets/parse_util.h` helper (the `rawIntAt` hoist is
   the precedent).
6. The bounds-check-then-index roster join exists 5× (Task 13 added one):
   `battle/map_renderer.cpp` (~:440 drawOccupant), `shell/screens/
   battle_screen.cpp` (~:449 arrival message), `shell/screens/battle_hud.cpp`
   (~:681 unit panel), `rules/battle_state.cpp` (unitTypeIdOf),
   `rules/ai_planner.cpp` (~:52 groupKey). Fold on next touch of ANY: a
   `resolveUnitRecord(const BattleUnit&, const Roster&)` helper (proposed
   name — no such function exists yet), collapsing all five.
7. DONE (this commit). `rules/ai_planner.cpp`'s APPROXIMATION markers
   drifted into three sub-styles (all substring-greppable via
   "APPROXIMATION", so Task 16's audit still finds them; two at ~:451/:457
   lack attached citations). Standardize to the header's stated one-format
   convention (ai_planner.h:33) on next touch of the file.
8. `shell/screens/ai_turn_driver.cpp` — the bounds-check idiom
   `if (idx < 0 || size_t(idx) >= state.units.size()) return...` appears
   6× in-file (~:21/:143/:223/:260/:281/:306, Task 14). Fold on next touch
   (likely Task 15): a `liveUnit(const BattleState&, int) -> const
   BattleUnit*` free function (nullptr on out-of-range). Related to but
   distinct from item 6's roster-join.
9. `shell/screens/battle_screen.h`'s dev/test seam region is ~260 lines /
   ~40 methods after Task 14 (+~100 this task; still coherently grouped +
   bannered). TRIGGER: Task 16's fidelity pass extracts a
   `BattleScreenTestApi` (or equivalent) consolidation — do not let it ride
   past the Stage 7 PR unexamined. Task 15 adds to this region; keep its
   additions inside the existing banners.
10. Test helpers `runFullHalfSimulatingHuman`/`dismissEnterModal`
   (ai_turn_test.cpp:223/:235, single-copy today): Task 15's end-to-end
   test needs the same human-simulation loop — HOIST to shell_test_util.h
   as part of Task 15 (preempt the 3rd-copy rule, don't fold reactively).
11. `rules/combat.cpp::resolveAttack` is ~380 lines after Wave 2
   (banner-commented, navigable, citation-dense — fine today). TRIGGER:
   the next task adding a dispatch branch extracts the defender-set-fixup
   block (~:1007-1063) into a named helper.
12. `engine/tests/combat_test.cpp` is ~1820 lines / 44 cases after Wave 2
   (no redundancy found). TRIGGER: next unrelated touch splits by topic
   (firepower/severity/morale/dispatch).
13. `engine/tests/menu_flow_e2e_test.cpp:74` `makeScreen()` is a
   hand-maintained subset mirror of main.cpp's factory lambda
   (~main.cpp:832-874) — prose comment ties them, no structural tooth. If
   main.cpp's Briefing/Battle pendingBattle-handoff logic changes, this
   test keeps passing against its stale copy. Fold on next touch of
   EITHER: extract the shared Briefing/Battle handoff cases into a free
   function both call. [Waves 1+3 quality review]
14. `engine/tests/briefing_screen_test.cpp` `writeSolidOvw` duplicates
   ~15 lines of PCX header/palette boilerplate against `writeMinimalOvw`
   (bodies differ). Two copies — below the fold-at-3rd-copy bar; fold if
   a THIRD PCX-fixture writer appears. [Waves 1+3 quality review]
15. `rules/combat.cpp::firePowerCore`/`attackFirePowerTotal` now carry
   3 trailing bools + 1 enum (14 params total) after Wave 5's
   twoDefenderStack/stackChoice additions. Acceptable at 2-3 call sites
   with /*name=*/ comments. TRIGGER: a 4th bool/enum on this pair folds
   the tail into a small FirePowerContext-style struct. [W5 quality]
16. Item 11 UPDATE [W5 quality]: Task M rewrote the defender-set-fixup
   block's logic (~:1240-1305, choice-driven collapse) and resolveAttack
   is ~410 lines — treat item 11 as fired-in-spirit: extract the fixup
   block on the NEXT task touching resolveAttack at all (not just a new
   dispatch arm).
17. Item 12 UPDATE [W5 quality]: combat_test.cpp is 2848 lines/71 cases
   after Wave 5 (+24 cases, six topics; well-bannered, no redundancy).
   Trigger has FIRED — split by topic owed at Task 16's fidelity pass
   (not blocking the Stage 7 PR).
18. Item 6 note [W5 quality]: map_renderer.cpp::drawOccupant (one of the
   5 roster-join sites) got a real body touch (classThresholds) without
   the resolveUnitRecord fold — technically fired, low priority, no 6th
   copy added.
19. Item 17 TIMING ESCALATION [W6 quality]: combat_test.cpp is now
   3168 lines / 76 cases. Task 16 (in progress) IS the fidelity pass
   the split was deferred to — do the by-topic split during Task 16's
   self-audit, do not re-ledger a third time.
20. `engine/tests/battle_screen_test.cpp` fixture boilerplate: the
   confedOrg/unionOrg + roster + buildPlacement + supply-loop shape
   repeats 12x (predates Wave 6; the two Wave-6 siblings are instances,
   not the cause). Fold into a shared org/roster-builder helper on the
   next broad pass over this file's fixtures (Task 16 or later).
   [W6 quality]
21. DONE-if-folded [W8 quality fold-now dispatched]: AiTurnDriver ctor
   11 params → one AiMapContext value member; ai_turn_test.cpp's 16x
   construction sites → makeDriver() helper.
22. `ai_planner.cpp` has 3 inline "nearest living opposing unit" loops
   (computeObjectiveHex ~389-397; bestAdjacentAttackHex lambda
   ~529-536; scoreFriendlyHex's FUN_0043aac0 computation ~640-644) —
   different reference points/returns, each citation-tied; below fold
   bar at 3. TRIGGER: a 4th copy (e.g. redirect-tree port) folds them.
   [W8 quality]
23. CWG2_DATA path-convention split across corpus-gated test files:
   ai_turn_test/ai_battle_e2e default `iso/CWG2DATA`; corpus_test/
   corpus_gamedata_test/corpus_battle_test default `iso` (pre-existing,
   Task 14/15 era). Unify the corpusRoot() helpers at Task 16.
   [W8 spec-review incidental + quality confirm]

Open items now tracked in `docs/superpowers/QUALITY-LEDGER.md` (2026-09-10); this section is history.

## Backlog interactions (do not silently absorb)

Parked items stay parked unless the AI work NEEDS them — flag to Andy before pulling any in: elevation-in-resolution model, WEAPON.TXT range-accuracy array, CR-0x1c per-unit morale, FLEE multi-turn driver (NOTE: if the DRL planner issues flee orders, Task 12 pins what the executor does with them and THAT much gets ported — the autonomous multi-turn driver may finally land here; treat as an expected pull-in, still flag it), half-zoom, art pass, terrain-click readout, "LC for Data" (chase in decomp only if a task touches the click lanes anyway).
