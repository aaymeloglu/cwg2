# CWG2 Stage 6 — Core Gameplay: Design

**Date:** 2026-07-10
**Status:** Approved pending user review
**Parent:** [2026-07-04-cwg2-mac-port-design.md](2026-07-04-cwg2-mac-port-design.md) — stage 6 of 9
**Branch:** `stage6-core-gameplay` (off main @ 20c96b3, Stage 5 = PR #5 merged)

## Goal

Parent-spec deliverable: *"Complete playable battle: turns, orders, movement,
combat, morale — math ported from decompilation."* Point the engine at any
scenario and play it start to finish: issue orders, resolve combat with the
original's formulas, advance turns through both side halves, reach a battle
end, and read the after-action losses report. Hotseat (human plays both
sides); AI is Stage 7. This completes the game loop: title → select →
briefing → battle → report → select.

## Decisions made in brainstorming

1. **Play mode = hotseat both sides.** The full two-half turn machinery
   (phases 0x3a0/0x3a1) runs for real, with the human in both seats. Stage 7's
   AI replaces one seat behind the same interface; nothing else moves.
2. **Battle end is in scope, in full.** Turn-limit and whatever early-out
   conditions the original has, VP-hex capture as live state, victory
   evaluation, and the after-action CONFEDERATE/UNION LOSSES report
   (state.md's 19-head-function writer), then return to scenario select.
3. **Order inventory = everything the original's battle UI offers.** Whatever
   the RE-prep pass finds behind the left-click gesture lane and the button
   strip (expected family: move, attack/bombard, dig-in, mount/dismount,
   undo, end turn). No "core subset" cut.
4. **Math fidelity = exact formulas, own RNG.** Every FORMULA.C float
   constant is extracted instruction-verified and ported exactly; the PRNG
   itself is our own generator behind a seam. This is a deliberate deviation
   from the parent spec's "original PRNG ported in Stage 6" line — Andy's
   call: roll-for-roll oracle comparison isn't practically achievable anyway,
   and a clean injected RNG keeps deterministic tests. Roll *sites and
   semantics* stay faithful (we roll where the original rolls; the
   `g_fixed_random` (`004fdc2c`) force-100 override is ported as the
   deterministic-test hook). Documented as the one math deviation.
5. **Stage 5 backlog riding along:** the "ammo" panel number (it IS a live
   firepower estimate — a combat-lane feature by construction), the org
   big-star display trigger (prime suspect: the order lane; resolve in
   RE-prep, wire or close), and the battle menu bar (mechanism already
   pinned; make it real). **Parked:** the deferred-art pass (figurine cards,
   strength-badge gold plate, mode-icon art, Union flag, VP flag sheet — no
   gameplay dependency; Stage 9 polish) and the dynamic-trace leftovers
   (figurine-sheet `.lbm` provenance, default-viewpoint storage field).
6. **Architecture = approach A: battle-state struct mirroring the on-board
   layout.** At battle start, build a mutable `BattleUnit` per placed unit
   from the immutable roster — exactly what the original's setup pass does
   (`g_UnitBattleData`, 0xc8 stride, distinct from the 0xf8 loader roster).
   Combat/movement/turn code operate on it; gamedata stays a pure parsing
   layer. Rejected: mutating `UnitRecord` in place (pollutes the parser
   layer, breaks shard-offset citation mapping, and Stage 8 save/campaign
   needs the pristine roster) and an accessor facade over the roster (same
   layering problem plus indirection that makes citation review worse).
7. **Porting principle (Andy's rule):** where the original's code is already
   clean, decomposed, and testable, port it literally; where a cleaner,
   more structured implementation produces the same combat outcome, prefer
   that. The CR_* pipeline is the literal case (it is already atomic named
   steps); global-soup plumbing (e.g. `g_CombatAborted`) gets restructured
   into explicit parameters/flags.
8. **Only the Combat.c engine is ported.** combatrl.c (the DRL/networked
   twin) is out of scope with multiplayer, and per combat.md's data-plumbing
   hazard the two engines' layouts are never merged.

## Ground truth this design rests on

- **Combat pipeline fully mapped** (re/notes/combat.md):
  `combat_DoTheCombat` (`00421200`) sequences atomic CR_* steps via
  `combat_DoCombatRule` (`00422210`), branching on `g_CombatType`
  (`004ee800`, 1..0xe): legality gate (`004205c0`) → setup → move-up →
  defender selection → firepower (`00425c30`/`00426c90`) or HTHCF melee
  variant (`00425a30`/`00426d90`) → take-effect casualties (`004231c0`) →
  morale retreat/flee (`00425f80`) → surrender/desertion
  (`00426b40`/`00426a10`) → leader death (`00423af0`) → morale updates →
  retreat resolution (`004207f0`/`00420c10`).
- **Both formulas pinned in shape** (combat.md): firepower = class-dispatched
  (`004c6240` → `004c65a0`/`004c6970`/`004ca010`/`004ca250`), supply-gated,
  a product of stat factors (leaderInfl + exp + quality + morale,
  weaponPower, terrainCover, organization, health, numMen); casualties =
  `pct = (fp − cover·8·fp·k1)/(defStrength·k2)`, clamped, rand-modulated,
  capped at origMen. Exact float constants
  (`_DAT_004ea080/088/6e8/700/708/710` + FORMULA.C interiors
  `004c78a0`/`004c7b10`) are NOT yet extracted — RE-prep owns them.
- **On-board unit struct offsets tabled** (combat.md): side +0x00, class
  +0x08, weaponIdx +0x40, leaderIdx +0x42, hex +0x50, flags +0x54 (bit4
  fired, 0x40 dug-in), men +0x5e, exp/quality/health/org/morale +0x60..64,
  supply +0x68, mounted-ish +0x91. The five-stat cluster originates in
  `.UDT` columns 7-11.
- **Terrain cover source pinned**: hex terrain grid → UNITTYPE record +0x27
  (natural) / +0x2e (dug-in) — the `cover` operand.
- **Loss accumulators mapped, three distinct sets** (combat.md): per-attack
  role totals (`g_AttackerCasualties`/`g_DefenderCasualties`), per-side
  battle totals with a killed/wounded split (assignment unpinned — RE-prep),
  per-side elimination tallies. These feed the after-action report.
- **"Ammo" number reframed** (battlefield.md round 2): a live firepower
  estimate (`FUN_00465df0`/`00465b50`) = strength-badge base
  (`FUN_00475180`, already ported) × weapon range (+0x5c) × terrain/distance
  factor (`FUN_004664c0`, sub-formula not yet decoded — RE-prep) × mounted
  mod, clamped [0,99], gated on runtime flag +0x9c. Leaders/HQ show 0.
- **RNG streams identified** (rng.md): `00486aa0` = game/combat stream,
  `004df000` = per-command-reseeded utility stream; call-site inventory for
  the combat lane is in combat.md.
- **Menu bar mechanism complete** (battlefield.md rounds 4-5):
  `DAT_005f4de8` = menu-bar y-offset (`FUN_004d2d10`, −SM_CYMENU when
  hidden); real menu tree File / Game Controls / Display / Officer's
  Reports / Reports / Help visible in oracle 30. `0x3dd` =
  mid-battle Reinforcements Report (REINFRPT.LBM, `ui_GeneralsWndProc`).
- **Turn/phase lane located but not annotated** (state.md): phases
  0x3a0/0x3a1 side halves, transition graph, `main_IdleTick` fan-out —
  the RE-prep task annotates this lane to Task-2-of-Stage-5 depth.
- **Stage 5 leftovers this stage inherits**: turn modal always shows
  `playerSide` (must become current side); org-star gate uses
  `model.playerSide` as the "current player" proxy (correct only because
  Stage 5 had no turns); `MapBitsSet::orgMarkerSelected()` cell pinned but
  display trigger unknown; VP polarity conflict (`00451ea0` fires on CLEAR
  capture bits vs battlefield.md's side-owned reading); occupancy hard-cap
  2 at load (`00405ff0`) unported; cursor sword/hand shape table unpinned.

## Architecture

New library **`engine/src/rules/`** (`cwg2_rules`): pure game logic — no
SDL, no rendering, no UI includes. Depends only on `gamedata/`. Consumed by
`battle/` (rendering) and `shell/`. Headless-testable throughout, like
Stage 5's SDL-free `BattleScreen`.

| Component | Contents | Original counterpart |
|---|---|---|
| `battle_state.{h,cpp}` | `BattleUnit` (side, class, weaponIdx, leaderIdx, hex, facing, men, exp/quality/health/org/morale, supply, MP, flags fired/dug-in/mounted) + `BattleState` (units, current side, turn index, VP ownership, loss accumulators). Built once by `buildBattleState(const ScenarioSet&)`. Fields carry shard-offset citations. | `g_UnitBattleData` + setup pass |
| `rng.h` | Injected RNG seam: own generator + fixed-roll override | `00486aa0`, `g_fixed_random` |
| `formula.{h,cpp}` | FORMULA.C math with exact extracted constants: firepower dispatch, HTHCF, casualty %, retreat math | `004c5e40`+ |
| `combat.{h,cpp}` | `CombatResolver`: one method per CR_* step, sequencing table per `g_CombatType` family, explicit defender loop + abort flag | `combat_DoTheCombat`/`DoCombatRule` |
| `movement.{h,cpp}` | MP costs per terrain/class, legal destinations, move execution (details from RE-prep) | movement lane |
| `turn.{h,cpp}` | Side halves, turn advance, per-turn resets (fired/MP), day/night, reinforcement arrivals (`arrivalTurn > 0` activates; entry placement + stacking cap per RE-prep), end-condition + victory evaluation | turn dispatch lane |
| `fire_estimate.{h,cpp}` | The panel "ammo" number, reusing `formula.h` terms | `FUN_00465df0`/`00465b50` |

**Data flow:** `ScenarioSet` immutable → `buildBattleState` copies once →
`BattleState` is the single mutable authority for the battle → renderer/HUD
read `BattleUnit`s (an early refactor task re-points Stage 5's
roster-reading `BattleModel`) → UI gestures become order requests →
`rules/` validates and mutates or returns a rejection reason for the
message strip → turn controller advances → end condition → report screen →
shell.

## Turn machinery & orders

- A turn = two side halves (0x3a0/0x3a1 mirror). Each half: turn-start
  modal for the **current** side's commander (fixing the Stage 5
  playerSide-only flag), auto-select of that side's first unit (pinned
  `00449cb0` scan), order issuing, end-turn hands over. After the second
  half: turn++, schedule day/night flip, fired/MP resets, reinforcements
  placed. `BattleState::currentSide` replaces every Stage 5 `playerSide`
  proxy (button-strip layout, org-star gate, panels).
- **Left-click = orders** (lane reserved in Stage 5); right-click selection
  unchanged. The exact gesture grammar, order dispatch, and mode-icon
  behavior are pinned by RE-prep before implementation.
- **Order legality lives in `rules/`; the UI is dumb.** Rejections come
  back as reason strings for the message strip (matching the original's
  hints where captured).
- **Button strip goes live**: end-turn and undo are in scope; zoom
  (half-zoom) stays deferred with its Stage 5 art gap; flag slot per
  RE-prep findings. Undo semantics per the original (pinned, not assumed).
- Cursor/mode feedback per hover/legality; RE-prep gets a bounded attempt
  at the cursor shape-id table (Stage 5 residual); placeholders stay if
  unpinned.
- Big-star trigger resolved in RE-prep (order lane is the prime suspect);
  wire if real, close with citation if not.

## Combat resolution & math

- `CombatResolver` ports the CR_* sequence literally (it is already clean
  atomic steps); global plumbing becomes explicit parameters. Each step
  unit-testable with fixed RNG.
- `formula.{h,cpp}` ports both formulas with **instruction-verified
  constants** (RE-prep FPU pass; spec reviewer re-derives every constant
  independently — the Stage 5 discipline that caught the strength-badge
  origMen swap).
- Supply gate, terrain cover (natural vs dug-in), mounted/dismounted
  modifier, leader influence, and the five-stat cluster all flow from
  already-pinned sources (tables above).
- Morale consequences: retreat/flee/stand-fast, retreat-hex resolution
  (−1/−3 destroyed paths), surrender/desertion, leader-death roll +
  pinned effect, per-unit and per-side morale updates.
- All three loss-accumulator sets kept distinct; killed-vs-wounded split
  pinned in RE-prep.
- `fire_estimate` replaces the Stage 5 placeholder; `FUN_004664c0`'s
  terrain/distance sub-formula decoded to full rigor in RE-prep.

## Battle end, reports, menu bar

- End conditions: turn limit (`battleTurnCount`, already ported) + the
  original's early-outs (RE-prep pins the end-check lane). VP-hex capture
  becomes live state and settles the VP polarity conflict with mechanics.
- Victory evaluation per the original's grading (inputs: VP ownership +
  per-side accumulators; RE-prep pins the formula).
- After-action losses report per state.md's 19-head-function writer:
  field list, backdrop `.LBM`, and layout pinned RE-first (the Task 10.5
  briefing pattern). Flow: end → report → scenario select.
- Menu bar: in-engine drawn menu bar with the pinned tree; toggle shifts
  content by menu height per the pinned `DAT_005f4de8` mechanism. Entries
  whose features exist by end of Stage 6 get wired (quit, end turn,
  display toggles like show-VP `DAT_005f4e4c`, Reinforcements Report
  `0x3dd` if cheap, report views reusing after-action data); the rest
  render greyed-inert with citation comments. Exact tree + original's
  greying pinned in RE-prep.

## Error handling

- `rules/` never throws during play: illegal orders are rejected with
  reasons; formula inputs are clamped where the original clamps.
- Loaders unchanged: fail loudly with file/offset/expected-vs-found.
- Engine-level asset errors surface as in-engine dialogs per parent spec.

## Testing

- **Unit:** per-CR-step tests with fixed RNG; formula tests with
  hand-computed vectors from the extracted constants; movement-cost,
  turn-advance, reinforcement, VP-capture, and end-condition tests.
- **Corpus:** integration battle on BULL1 — scripted order sequence with
  seeded RNG produces a deterministic, asserted outcome; all-scenario
  load-to-battle-state smoke.
- **UI:** `--screenshot` self-verification for every visual change
  (eyeball before claiming it works); new dev flags as needed.
- **Oracle:** qualitative spot-checks (same fixed setup, outcome ranges and
  rule behavior — legality, retreat targets, report fields), not
  roll-for-roll equality (own RNG). Live sessions with Andy at the
  keyboard; lldb read-only after load, never watchpoints.
- **Gates before PR:** build + plain ctest (440 baseline grows),
  LintAnnotations, CheckCoverage --strict ×2, re/scripts unittests,
  clean tree.

## Post-capture addendum (2026-07-11, after plan Task 1)

The Task 1 oracle session (`re/notes/gameplay.md`, AUTHORITATIVE for UI
behavior) surfaced mechanics no prior RE pass had. All are IN SCOPE under
Decision 3 ("everything the original's battle UI offers"):

- **Formation system**: every unit toggles between two formations
  (infantry line/march, cavalry mounted/dismounted — the "mount/dismount"
  candidate was this all along), non-constant MP cost, drives the unit
  sprite's 2-way state dimension. Stage 5's `state=(occCount==2)` reading
  is suspect — RE re-reads it.
- **Supply system**: per-side supply-point pool; three surfaces — the
  "Rest and Resupply" order (Full/Half/Qrtr/No ladder modal), "Dig-in and
  Resupply" (ends movement, shovel, stat effects), and an end-turn bulk
  resupply pass over unmoved units.
- **Flee mode**: broken units autonomously run to the map boundary and
  leave the battle permanently.
- **Leader replacement**: a mortally wounded leader is replaced by his
  second-in-command mid-battle.
- **Per-turn VP accrual**: VP accumulates from held victory hexes each
  turn; reports distinguish current-holding value from accrued VP.
- **Movement-range shading**: reachable hexes render normal, all others
  shaded while a unit is selected (the `MASK*.LBM` family; also the
  runtime stacking gate — full hexes are simply unreachable).
- **Command Tent** (button 4): IN scope — tent screen + return /
  objectives (reuses the briefing screen) / casualty report hotspots.
  **Armory (weapons report) hotspot: DEFERRED** with a not-implemented
  notice (campaign-flavored re-equip screen, mid-battle semantics
  unknown).
- **Combat presentation**: sound → defender animation → attacker
  animation (retreat variant, click-through skippable) → result modal
  showing signed DELTAS (Firepower/Casualties/Morale-VPs/Supply, +
  Leaders Killed when relevant). **Animations: bounded RE attempt at the
  art source; if unpinned, Stage 6 ships sound + result modal + instant
  resolution and animations join the deferred-art backlog (Andy-approved,
  matching the "do not guess" precedent).**
- **Undo**: original is single-level (position+MP, cleared by
  attack/dig-in/rest). **Andy-approved deviation: implement multi-level
  undo with the same clearing conditions if sound; else keep
  single-level.**
- **Hotseat**: the original's hotseat is a "Multiplayer → Hotseat Game"
  session type; all OTHER session types (Email/SIGS/DirectPlay) are
  permanently out of scope (Andy ruling). Port: MULTI PLAYER → hotseat
  battle-select directly.
- Small pins now binding: ENTER = OK on all modals; Cmd/Ctrl-T = end
  turn; region-keyed 3-cursor model (map sword / panel glove / minimap
  arrow — NO attack-affordance cursor); File→New aborts to main menu
  with no report; menu tree extractable from PE MENU resources.

## Post-dyntrace addendum (2026-07-11, after the RE spine + live memory dumps)

A read-only lldb dyntrace against the live oracle (pristine + post-combat
BULL1 dumps; combat.md "Dyntrace 2026-07-11", commits a89b036/8d4419c/
7f55018) overturned two architecture assumptions. These supersede
Decisions 6 and 8's mechanics while keeping their intent:

- **The live combat engine is the DRL/combatrl.c one** — for BOTH human
  and AI orders, standalone play. Combat.c (`combat_DoTheCombat`) is dead
  code once a scenario is loaded (both external entry points gated on
  `g_ScenarioLoaded == 0`). Decision 8's "port Combat.c only" becomes
  **"port the DRL engine's behavior"**: the CR_* step sequence (pinned at
  family level from the Combat.c switch, which combatrl reproduces
  one-for-one) is verified against `combat_DrlDoCombatRule`'s own branch
  structure during Task 10; Task 3's FORMULA.C constants STAND (the DRL
  twins carry numerically identical constants in separately-compiled
  pools — instruction-verified for the casualty formula + one firepower
  variant; Task 9 spot-verifies the rest on the DRL side as it ports).
- **BattleUnit mirrors the ROSTER record's live fields, not the 0xc8
  on-board struct.** The live data plane is `g_UnitDataTable` (0xf8):
  stats `.UDT` c7-c11 → +0x74/+0x78/+0x7c/[+0x80 gap]/+0x84/+0x88
  (43/43 dump-verified), hexId +0x8c (+0x90/+0x94 col/row mirrors),
  supply +0x9c, current MP +0xa0, formation +0xb0, origMen +0xb8,
  **current men +0xbc** (Stage 5's types.h labels were swapped —
  third-flip settled dynamically), dugIn +0xd0. `g_UnitBattleData` is
  documented but NOT a port target (dead for combat resolution;
  its reinforcement-write twin is vestigial-but-OPEN; campaign scope
  untested — Stage 8 revisits).
- **Reinforcements port from `state_ArriveReinforcements` (004c0320,
  roster-side, wired to the live renderer/camera)** — not the
  board-writing `state_PlaceDueReinforcements` twin.
- Deferred engine follow-up: `displayedStrength()` likely reverts
  origMen→men (badge = live casualty display per +0xbc evidence);
  needs a live multi-turn recheck before the code change (Task 6/11).

## Post-pivot addendum (2026-07-12 — the combat-engine pivot)

A third "which engine is actually live" reversal, found during Task 10's
pre-implementation RE dig and independently verified: the **CR_\* combat
pipeline** (combat.md's pipeline table, ported as Task 9's
`rules/formula.cpp`) is **real but DEAD on the live attack path**. The four
`do_the_combat` wrappers the live attack gesture reaches invoke the CR
dispatcher only for setup/move/rear/history/morale-write — never firepower,
take-effect, casualties, morale-check, surrender, or leader-death. The
shipped game's casualty math is a distinct family (`FUN_00462700` severity →
`FUN_00462a60` mutator → `FUN_00463df0/63f20` retreat), proven by following
the after-action report's numbers back to their sole writer.

This supersedes Decision 7's mechanics (the CR_\* literal port) without
changing its intent (port the live combat behavior faithfully). Concretely:
- **Task 9's `formula.cpp` is retained** as documented dead-but-verified RE
  (git tag `s6-formula-cr-pipeline-port`) — not deleted; it's an exact port
  of real, if unreachable, functions, and hedges against this finding itself
  reversing.
- **Task 9b** (new) reverse-engineers the live family to Task-3/9 rigor
  before Task 10's `CombatResolver` builds on it.
- **Task 10** ports the live family. Salvageable from Task 9/gamedata:
  `organizationStrength`, `TerrFxRow` cover columns, `terrainEffectSum`, the
  `Rng` seam, and the cover-gate functions if their condition matches the
  live severity calc.
- **Bonus for Task 13:** the report's data source, a dead end in Task 4's
  notes, is now pinned — `state_FormatBattleReport` reads
  `DAT_004ed170..17c` ← `campaign_ComputeBattleOutcome` ← `DAT_007d0f70/78`
  ← `FUN_00462a60`.

The stage's own review discipline produced this: the CR_\* pipeline had been
"confirmed" against DRL twins, but nobody had verified those twins were
*reached* from the live entry points until Task 10's dig grepped the actual
wrappers — the same pattern that retired Combat.c in Stage 5, recurring one
layer deeper.

## Workflow (proven Stages 3-5)

Plan via superpowers:writing-plans, executed subagent-driven: **Task 1 =
RE-prep** annotating the turn/order/combat/movement lanes and closing the
named gaps (FORMULA.C constants, `g_CombatType` meanings, killed/wounded
split, gesture grammar, undo semantics, end-check + victory lane, report
writer fields, menu tree, big-star trigger, `FUN_004664c0`, cursor table
bounded attempt) before any implementation. Fresh implementer per task;
two-stage review (spec reviewer independently re-verifies every shard/data
claim; then quality reviewer enforcing Andy's standing directive — DRY,
simple, reused, convolution treated as a bug-fixing tax); polish until
APPROVE; commit per task; PR at the end for Andy's
merge. Live progress memory file updated after every task closure. Main
thread on Fable, coordination only; subagents on sonnet.
