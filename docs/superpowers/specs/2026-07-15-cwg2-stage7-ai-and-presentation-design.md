# CWG2 Stage 7 — AI Opponent + Combat Presentation: Design

**Date:** 2026-07-15
**Status:** Approved pending user review
**Parent spec:** `2026-07-04-cwg2-mac-port-design.md` (Stage 7: *"Play vs
computer; behavior spot-checked against oracle"*)
**Branch:** `stage7-ai-and-presentation` (cut from main @ 2263cdd, Stage 6 =
PR #6 squash-merged)

## Goal

Three lanes, delivered as three sequential playtestable milestones:

1. **Carryover correctness fixes** — the three Stage 6 checklist items Andy
   answered (stacking class gate, initial formation, FUN_0044a670 closure).
2. **Combat presentation** — combat sounds, the SMK combat-clip sequence,
   unit-action SFX, plus two approved adjacent folds (event speech WAVs,
   endgame result SMKs).
3. **The AI seat** — the computer plays one side of the existing battle
   engine, decision logic ported from the decompilation.

End state: pick a scenario in single-player, fight the computer with combat
sounds and clips playing, to a graded outcome.

## Decisions (brainstorm, 2026-07-15)

1. **AI fidelity bar: exact where readable, STOP on walls.** Every decision
   rule the decomp yields is ported (planner arms, strategy layer, scoring,
   order semantics). For a genuinely unreadable interior after a bounded dig,
   the implementer STOPs and reports; Andy rules per case (grind deeper,
   approximate-with-flag, or descope). Note: roll-for-roll oracle equality is
   already off the table (own-RNG deviation, Stage 6 Decision) — the parent
   spec's bar for this stage is *behavior spot-checked against oracle*.
2. **AI entry: faithful split.** The single-player lane (main menu → scenario
   select → pick flag → briefing → battle) becomes human-vs-AI — the AI takes
   the unchosen side, matching the original. Hotseat stays on the existing
   MULTI PLAYER lane. A dev flag exposes the AI seat for agent self-testing.
3. **Presentation folds: both approved.** Event speech WAVs
   (cmdtent/casrpt/objectiv/night1/night2) and endgame result SMKs
   (winc/losec/winu/loseu) join the presentation lane; they reuse the same
   machinery and their trigger surfaces already exist in the port.
4. **Sequencing: serial milestones (Approach 1).** One implementer at a time
   on the shared worktree; no parallel RE-prep lane. AI RE-prep runs inside
   Milestone 3, before its build tasks.
5. **Computer-vs-computer autoplay: out of scope** (original has it behind
   `ai_CheckAutoLoadAllowed`; the decided scope is the computer playing one
   hotseat side).

## Milestone 1 — Carryover correctness fixes

Small, early, playtestable. All three are Andy-answered facts, not questions.

- **M1a Stacking class gate.** Two infantry CANNOT stack in the original; the
  port's class-agnostic cap-2 (from the 0045e900 cost-99999 reading) is
  wrong. RE dig for the real gate — candidate sites: the move-legality flood
  beyond 0045e900, the input route that offers friendly-hex moves,
  `state_ExecuteMoveOrder` (0045c1e0), the load-time "Too many units per hex"
  check (00405ff0), the friendly-neighbor machinery near FUN_00415960.
  Expected shape: artillery↔non-artillery pairs only — but the dig, not the
  expectation, decides. Fix lands in stepCost/legalMoves + the input route;
  tests cite the pinned gate `[RE]`.
- **M1b Initial formation.** Units start battles in EITHER formation, carried
  by the battle files; the port's formation-0 default in buildBattleState is
  wrong. Decisive method needing no new oracle time: diff .UDT columns
  against the 2026-07-11 dyntrace roster dump's formation bytes (roster
  +0xb0) at pristine turn 1 — the same corpus-diff method that pinned supply
  = .UDT field 14 (43/43). Load the field in buildBattleState; this also
  fixes march-penalty-at-start math. If the dyntrace diff is ambiguous,
  fall back to shard-reading the .UDT loader column consumers before any
  oracle ask.
- **M1c FUN_0044a670 closure.** Doc-only: Andy confirmed fresh units cannot
  move after attacking — the port's MP=0-always is correct (no longer an
  owner-preferred deviation; it is the faithful behavior). Update combat.md;
  keep the conditional-MP RE finding as trivia.

## Milestone 2 — Combat presentation (sound & video)

All RE pinned (combat.md "Combat animations & attack sound", av.md); this is
a build lane. Sound-first ordering per gameplay.md §2: sound → defender anim
→ attacker anim → result modal.

- **M2a One-shot SFX player** — the missing platform capability (the engine
  has only streaming music). Modeled on the original Sound.c shape: 4 sample
  slots (`g_SampleSlots`), `audio_PlaySfx` semantics, WAVs resolved via the
  existing data-path machinery (all shipped audio is plain PCM WAV). SDL2
  mixing alongside the existing music stream. Headless-safe (no-op without
  audio device) so `--screenshot` tests keep working.
- **M2b Combat sounds**: port `audio_PlayCombatVoice` (004b06a0) —
  unit-class-keyed selection from `g_SoundDescTable` (00516c30, spreadsheet-
  backed via `audio_LoadSoundTable` 004aee00); table parser in gamedata.
- **M2c Unit-action SFX**: move (base 0x3fb) and select (0x3e9) are pinned;
  the four unresolved voice-id bases (0x3f4/0x401/0x408/0x40f — dig-in/rest/
  formation candidates per their call sites 004bf2a0/0047b6f0) get a bounded
  RE dig via the sound-descriptor table + call-site reads; STOP-and-flag any
  that stay opaque rather than guessing a mapping.
- **M2d Combat clips**: VIDEO.TXT parser (gamedata; corpus = spread.md);
  port `video_QueueCombatClip` (00403650) selection — unit type × hex
  terrain × variant — and the queue/play sequence (`video_PlayQueuedClips`
  00404260) as a port-side sequence builder; playback reuses the engine's
  existing SMK path with faithful video-mode semantics per av.md (pause
  music, palette save/restore around playback; `video_EnterVideoMode`/
  `video_ExitVideoMode` 00403aa0/004040f0). Retreat variant included.
  **Plumbing gap to close**: `AttackResult` gains attacker/defender unit
  types + terrain + animation variant (none surfaced by Stage 6's
  instant-resolution combat).
- **M2e Event speech WAVs** (fold): `audio_PlayEventWav` (004afb20) pinned
  set mapped onto existing port surfaces — cmdtent.wav on Command Tent,
  casrpt.wav on casualty report, objectiv.wav on objectives, night1/night2
  on the night flip.
- **M2f Endgame result SMKs** (fold): winc/losec/winu/loseu.smk keyed
  side × outcome (`video_PlayEndgameSmk` 00458ec0), played before the
  endgame report.
- **Clip toggle**: the original gates combat-clip playback on video pref
  `DAT_005f3e09`. Wire it to the menu-102 Display item if that is what the
  pref maps to (settled during implementation RE, not invented); otherwise
  faithful default-on.

## Milestone 3 — The AI seat

### RE-prep (first task of the milestone; ai.md is structure-only)

The live AI is the DRL twin family (Stage 6 Task 4.6 dyntrace):
`ai_DrlProcessTurn` (00475740) → `ai_DrlGetNextOrder`/`ai_DrlExecuteOrder` →
`ai_DrlProcessOrderMessage` (00476e60) → `input_HandleAttackClick` (00416c10),
the same entry human clicks use. A dedicated pass covers:

- drlai.c executor arms + `ai_DrlProcessOrderMessage` decision logic;
- order action-code semantics (2–7, 0x47–0x4c) and the 7 unpinned dwords of
  the 0x24-byte order record (+0x04 action and +0x14 unit_num are pinned);
- drlaibrn.c planner internals (`ai_DrlSetupTurnOrders` 004a6e70, 32 fns,
  ~2 named) — the actual decision heuristics;
- how the strategy layer (`ai_CalculateGlobalStrategy` 0043af20,
  `g_AiGlobalStrategy`, group orders) applies on the DRL path;
- the str-656 "Enemy troop movements detected!" modal trigger site;
- whether `g_AiAutoPlay` (005f4e58) encodes which sides are computer;
- pattern.c/pattsupp.c (49 string-less functions) **only as the planner
  pulls them in** — bounded digs, STOP-and-report per Decision 1.

Do NOT assume the DRL twins share the local Ai.c/Aibrain.c path's data
layout (ai.md's standing hazard); the non-Drl family is dead in real battles
(only reachable when `g_ScenarioLoaded == 0`) and is reference material, not
a port target.

### Architecture — "same-lanes AI"

- **Planner** ports as a pure rules-layer module (cwg2_rules) that fills the
  original's order-queue records from BattleState — deterministic given the
  Rng seam, no screen dependencies.
- **Executor** is a thin screen-layer driver that plays one order per frame
  tick through the **existing human order lanes** (issueMoveOrder /
  resolveAttack / formation / rest / dig-in) — so the AI turn plays out
  visibly (camera follows, move animations, combat presentation all run) and
  every human-path legality gate (auto-formation-change, stacking, MP)
  applies to the AI for free. This mirrors the pinned dispatch: the original
  AI issues through the same input entry humans use.
- **Details**: str-656 modal at AI-turn start; `aiprefs.txt` loaded
  faithfully **including the missing-file behavior** (no baked defaults —
  with the file missing, attack threshold and the three change chances are 0
  per ai.md); AI rolls route through the existing Rng seam (CRT-stream
  equivalent where the original uses rng_RandCrt 004df000); entry split per
  Decision 2; dev flag for self-testing.

### Oracle policy

Per the standing oracle-discipline rule: only genuinely code-uninspectable
questions, batched, each with its dead-end trail. Anticipated candidates:
AI turn pacing/feel, the AI-turn modal in motion. Everything else (decision
rules, thresholds, order semantics) is decomp/corpus work.

## Testing

House rules in force (Stage 6 harness discipline): every assertion is a
logical invariant `[INV]` or a cited decompilation fact `[RE file:line]`;
NO recorded-output assertions; new behavior gets mutation-verified teeth.

- **Parsers**: VIDEO.TXT + sound-descriptor tables corpus-tested — every
  row parses, all 141 SMK filenames resolve on disk, cited selection rows
  pinned.
- **Selection logic**: clip/voice selection tests cite table rows + shard
  addresses; sequence builder tested on synthetic AttackResults.
- **AI**: seeded-determinism anchor (fixed BattleState + seeded Rng →
  identical order queue; port-internal, labeled as such) + invariant sweep —
  an AI-played turn never produces an illegal state (reuses
  combat_invariants.h / movement invariants); planner unit tests per ported
  decision rule with corpus-real inputs.
- **A/V degrades headless** (no audio device, no window) so existing
  `--screenshot`-based tests and CI stay green.
- **Gates at every commit**: build zero-warning, plain ctest (no CWG2_DATA),
  LintAnnotations, CheckCoverage --strict (functions + promoted), re/scripts
  unittests, tree clean.

## Workflow

Per Stages 5–6: this spec → writing-plans → subagent-driven-development.
Fresh implementer per task; TWO-STAGE review per task (spec reviewer
independently re-derives every shard/data claim from primary sources —
finding an error is success; then quality reviewer per the DRY/simple/reused
directive); polish rounds until APPROVE; commit per task; PR at stage end
(Andy merges). Main thread coordinates only, stays on Fable; subagents on
sonnet. ONE implementer at a time on the shared worktree; explicit
`git add <paths>`, never `git commit -a`. Andy playtests after each
milestone — budget fix passes. Live progress memory `stage7-progress.md`
updated at every task closure with a resume point.

RE method rules in force: raw-PE-byte verification for .rdata/.data
constants (bit patterns, not decimals); distrust RE-note labels, trust shard
comparison directions; STOP-and-report over fabrication; Wine dyntrace =
read-only lldb only (no watchpoints, no continue), WINEPREFIX=~/.wine-cwg2-whq.

## Out of scope / parked

Computer-vs-computer autoplay; the parked deferred backlog (elevation-in-
resolution data model, WEAPON.TXT range-accuracy array, CR-0x1c per-unit
morale, half-zoom, Stage-9 art pass, terrain-click readout) — parked unless
the AI work demonstrably needs an item, in which case it is flagged to Andy
before being pulled in. Campaign progression and saves remain Stage 8;
"SFX wired everywhere" beyond this spec's surfaces remains Stage 9.
