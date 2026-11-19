# CWG2 Stage 14 — Retreat Admission, Terrain LOS / Line of Fire, Indirect Fire: Design

**Date:** 2026-09-30
**Status:** Andy approved the anchor, size, scope choices and all three design
sections during brainstorming, approved the written spec ("proceed"), and ruled
on two plan-drafting findings (2026-09-30): `00464e50` applies to indirect
empty-hex targets only; the `00436e90` elevation term is document-only.
Factual corrections from plan drafting are folded in below. **Andy added
tree-hex terrain values to Stage 14 on 2026-09-30** (Lane D below, from T1's
finding that the port builds terrain values from the wrong hex word) and
acknowledged T1's P-17 finding (`00475980` is dead in the original; not
ported). **Execution complete (2026-10-01):** T1–T7 are approved and
integrated at `f70410b` on `stage14-burn-down`. During execution Andy also
ruled that off-map LOS line entries read elevation 5 and are non-blocking,
per the `0049a090` reset (T3). Provenance, deviations, acceptance and grind
deltas are in the plan's "Stage 14 close-out (T8)" section. The whole-stage
audits and PR are pending. The approved design text below is unchanged.
**Parent spec:** `2026-07-04-cwg2-mac-port-design.md`
**Previous stage:** Stage 13 (PR #35) and the Command Tent caption follow-up
(PR #36), merged at `main @ c8d0482`; 1298/1298 tests green, both CI checks passed.
**Integration branch:** `stage14-burn-down`, cut from fetched `main @ c8d0482`.

## Goal and approved scope

Andy asked for an issue burn-down stage. Open issues at start: #3, #10, #11,
#15, #17, #18, #27, #37 (#28 was closed not-planned on 2026-09-30). Elevation/LOS
has no open issue; the Stage 13 spec's "elevation/LOS (#17)" label is wrong
(#17 is AI deep fidelity).

Andy's choices:

| Decision | Choice |
|---|---|
| Anchor / size | #37 + #10 as independent lanes (option a), grown to **Large** by the two choices below |
| #37 depth | Full `00415680` retreat-candidate admission (Flee test, TMD column, then the routine's remaining guards); **keep** the port's current retreat search; file the search differences as a new issue |
| #10 LOS | Port the original terrain line-of-sight routine inside this stage (not an always-true approximation) |
| Line of Fire | Wire the Line of Fire option for human direct fire **and** port the AI's LOS sites |

Success closes #37 and #10 and leaves the port with a faithful, reusable
terrain LOS module. Not bundled: #27, #11, #15, #18, #17, #3 (Andy may rule on
those separately).

## Lane A — #37 retreat-candidate admission

### Defect

`findRetreatHex` (`engine/src/rules/combat.cpp` ~:1800) admits candidate hexes
through ordinary `moveCost`, which reads TERRFX **Move** and rejects a zero seed
before any road override (`movement_cost.cpp` ~:149-159). The original's live
retreat search `0048a490 → 004dca30 → 00415680` passes flag 1, and
`00415680` then reads **Flee** (terrain +0x1c, raw `004156cd`), admits only
`0 < Flee < 20` (`004156d0..004156d7`), and skips the ordinary Move read
(`004156e5`). A deployed HQ on Grass (class 4, formation 1: Move 0, Flee 3)
is therefore falsely trapped and destroyed with the adjacent-attack surrender
message. Sixty shipped terrain rows differ in Move-vs-Flee admission across
classes 1, 2, 4, 5, 7, 8, 10, in both directions (e.g. mobile heavy mortar on
Grass: Move 5, Flee 0). Evidence: `/private/tmp/cwg2-hq-retreat-investigation/INDEX.md`,
`raw-windows.txt`, `terrain-divergences.json`.

### Design

- New pure accessor `retreatAdmits(...) -> bool` beside the movement-cost code
  (`rules/movement_cost.{h,cpp}`), porting `00415680` as called with flag 1:
  1. Sum the Flee column through the established terrain decomposition (parse
     Flee in `gamedata/terrfx.h` if not already exposed), plus the TMD zero-based
     column 1 contribution unconditionally (`00414bc0` writes `0050203c`).
  2. Admit only `0 < Flee < 20`. Move is never read.
  3. Then apply the routine's remaining shore/topology/naval/terrain-mod guards
     in original order, each pinned from bytes in Task 1 with a cited comment.
     A guard needing state the port lacks is stated as an explicit, documented
     boundary — never silently dropped.
- `findRetreatHex` uses `retreatAdmits` for candidate admission only. Search
  order, BFS rings, occupancy/stacking gates and fallback are unchanged.
  Movement execution, ZOC and approach planning are untouched.
- Update the stale OPEN comment near `combat.cpp:1875` and the
  `movement.h:143-146` disclosure.
- File a new GitHub issue for the remaining search differences: original
  five-direction recursive search with budget 10, fallback requiring exactly
  one friendly occupant, and rout-wrapper formation collapse.

### Tests

- Healthy deployed HQ (type 2001, weapon 550) on open Grass vs adjacent
  infantry: retreatCheck 1, legal destination, retreated, not destroyed, men
  unchanged (fails on `c8d0482`). Formation-0 twin unchanged.
- Genuinely surrounded unit still destroyed; the surrender message gate still
  keys off the real destroyed flag and adjacency.
- Positive Move with Flee 0 refused; Flee thresholds 0/1/19/20 with and without
  the TMD contribution; one case per pinned guard; at least one other affected
  class (deployed artillery or engineers).
- Corpus: `3VICKS2` unit 2012's empty neighbours 4410/4511/4512/4412 admitted;
  a sweep over the 60 divergent rows asserts admission follows Flee.
- Mutations: Move substituted for Flee, TMD term dropped, `<=` at either
  threshold — each must fail a named test.

## Lane B — terrain LOS and Line of Fire

### LOS core: `rules/los.{h,cpp}` (pure)

| Function | Original | Contract |
|---|---|---|
| line builder | `004337d0`, `00434190`/`004341e0` | Axial interpolation: `N` = hex distance; for `i = 1..N`, column and axial coordinate each `round(start + delta·i/N)` independently, round half away from zero (recheck `475250` bytes); target included. Six vertex directions (`00434050`) add "spine" pairs (+0xc) that block only if **both** block. Vertex-crossing lines (gcd `00433db0` + `00433f30`) mark the original entry skipped (+0x10) and add two alternatives, **either** blocking. |
| walk | `00433440` (+ `00433750`) | Distance < 2 → visible. Order endpoints high/low by elevation (`MapHex::elevGrid`, hex +0x30+8). Intervening height B = elevation + 1 if the hex blocks LOS. Block if `B > H`; if `L < B < H` block when `(B−L)·d1 > (H−B)·d2`; if `B == H` block when `(H−L)·d1 >= d2` (bytes `433770`). Flat ground: only blocking terrain blocks. |
| block lookup | `00414750` | Exact-match lookup of hex +0xc = `MapHex::u2` (MHX field 2, loaded verbatim) against TRANSFX column 0, returning column 3 "LOS Block?" (parse into `TransFxRow`, `terrfx.h` ~:241). Unmatched key does not block. *T1 correction (P-9): not `effectiveTerrFxMask`, which differs from `u2` on 126,505 corpus hexes.* |
| unit wrapper | `00433350` | Sorts the two hex ids low-first, then hex-to-hex. |
| hex wrapper | `004333f0` | Caller's argument order preserved. *T1 correction (P-7): the line and walk proved reversal-symmetric on every tested pair (5.5M pairs), so order and the unit wrapper's sort are faithful but unobservable.* |

Dropped and documented: debug visualizer (`4f1260/64/68`, `004161e0`:171-198),
the `DAT_005f3dfa == 'c'` early-out (only reachable from a hand-edited save),
`__adj_fdiv`, `00433750`'s unused sixth parameter. Remove the stale "UNPINNED
elevation" text at `ai_planner.cpp` ~:699-735.

### Line of Fire — human

- In `attackEligibilityFrom` (`combat.cpp` ~:359): when the Line of Fire
  preference is on, the attack is ranged (Range > 1; adjacent is always
  visible), the weapon is **not** indirect, and `losUnitToHex(attacker,
  target)` fails, reject with code 0xc. Original order (`00490430`:66-73): only
  after codes 0xd/10/1/0xb/3 and the `00464e50` check.
- 0xc response: No_sir.wav (`audio_PlaySfx(4,1)`), no message (`00490330`
  default branch).
- Attack-range shading (`00433150`): with Line of Fire on, a hex without LOS is
  not attackable; an indirect weapon's no-LOS hex gets the distinct mark 2
  (drawn by `004b7a40` with MAPBITS cell (70, 420); T1 P-13).
  With Line of Fire off, every in-range hex is marked.
- Rules receive a `lineOfFire` flag; the shell passes `prefs.lineOfFire`
  (default on, matching new-game `004d03b0`:683-686). The original round-trips
  the option in its saves; the port keeps it in `prefs.ini` only, and no save
  field is added.
- Shading keeps the port's existing posture of un-shading only targets the
  attack planner accepts (the original marks every in-range hex); LOS and the
  mark-2 distinction feed that planner-accepted set.

### LOS — AI (unconditional in the original; not gated by the preference)

| Original site | Port target |
|---|---|
| `00437f10` fire-richness term (via `00436e90`) | replace the always-true stub at `ai_planner.cpp` ~:694-718 with `losHexToHex(candidateHex, enemyHex)` |
| `00438030` ranged target list | its callers (the redirect tree, `ai_DrlFindBestReachableHex`) are unported (#17), so it has no live port counterpart (`findNearbyEnemyUnits` is `00437e60`); port it only if T1 finds a live consumer, otherwise document as unported |
| `00475980` pre-check (from `ai_DrlExecuteOrder`:206, `00478310`:58) | *T1 correction (P-17): dead in the original — both call sites sit in `ai_DrlExecuteOrder`'s action 6/7 branch, which the function's own entry test diverts to `ai_DrlRedirectOrder` first; Andy acknowledged 2026-09-30: dead in the original; not ported.* |
| `0043ae00` group-ordering count | port only if the port has a corresponding consumer; otherwise document as unported |

Any AI behavior change is compared with before/after grinds. The previously
"UNPINNED" `00436e90` term is map elevation, not LOS: per Andy's ruling, its
comment is corrected and a new issue is filed; AI scoring is not changed for it.

### Tests

- Line-builder golden sets from corpus maps: straight lines, each spine
  direction, a vertex-crossing case, a forward/reverse asymmetry case.
- Elevation block-rule matrix (B > H, interior proportional rule, B == H,
  adjacent), flat-ground blocking by trees/city only, TRANSFX full-row sweep.
- Line of Fire on/off × direct/indirect × adjacent/ranged matrix; No_sir.
- AI: planner no longer picks a blocked target; fire-richness differs when
  LOS blocked; unit-0 pre-check quirk pinned.
- Render test for the shading.
- Mutations: `<` vs `<=`, spine AND→OR, sort removed from the unit wrapper,
  rounding mode changed.

## Lane C — #10 indirect fire (WEAPON `Indirect? != 0`)

Shipped corpus: howitzers and 3" horse artillery have Indirect 2 (CanSee 100,
Can't See 50–75); Coehorn, 10" and 13" mortars have Indirect 1 (CanSee 85–95,
Can't See 60–80). Every gate below tests `!= 0`. The existing mortar-only
cover rule (`Indirect == 1`, `combat.cpp` ~:858) is a separate original test
and is unchanged. Under default Full Visibility (`00434300` marks every unit
spotted, roster +0xf4 = 1) no fog-of-war system is needed; the issue text's
"unspotted enemy" condition reduces to empty-hex targets.

### Targeting and confirm (`00490430`:75-91, `004161e0`:284-307)

- An indirect weapon may target an **empty** hex. Clicking an empty hex still
  attempts a move first; the attack path is taken only when no move was issued
  (pin the precedence in `004161e0` at `LAB_00416b7a` in Task 1; `00475450` is
  an unrelated leader-level helper).
- Empty-hex indirect targets pass `00464e50` (attack number > 1.1, otherwise
  code 2). Per Andy's ruling this gate is applied **only** to indirect
  empty-hex targets; the original applies it to every ranged attack, which the
  port has never modeled — file a new issue for the general case. Friendly-
  occupied targets remain rejected.
- Line of Fire never blocks indirect weapons (0xc cleared for them).
- Empty hex (or unspotted enemy — unreachable under Full Visibility) shows a
  Yes/No modal, empty title, string 407 (slot 0x1b4: "Our fusillade might spook
  a few birds, Sir, but we might better save our shells for an enemy as can
  shoot back! Are you sure you want to attack there?"), button table 4.
  No → code 10, handled silently. AI auto-answers Yes (`00477660` case 0x77)
  without a draw. Modal gets a render test (standing rule).

### Hit roll and scatter (`00490430`:93-108, `00461ed0`)

- One draw: hit iff `rand() % 100 < (losUnitToHex
  ? CanSee : Can't See)` (WEAPON +0x94 / +0x98).
- On a miss, one more draw: candidates are the target's neighbours in
  direction order 0–5 (`004747e0`) that are on the map per the original's own
  `00475620` test (narrower than the port's map bounds; port that test), within
  weapon range of the attacker's hex, and not the attacker's hex; occupancy and
  passability are not checked; result `cand[rand() % n]`. (Behaviour for
  `n == 0` pinned in Task 1.)
- Faithful quirk: both draws happen even if the player then declines (code 10
  is returned after :91-108).
- RNG stream: the original draws from its CRT stream (`rng_RandCrt`). The port
  has a single gameplay stream (`BattleScreen::rng_`) and already places
  CRT-stream combat draws there (precedent `00466b80`). These draws follow that
  precedent, so the gameplay stream's order changes for indirect attacks only;
  T6 records the before/after grind consequence.
- The fish-in-barrel check (Arm A) runs on the **final** hex after scatter, as
  in the original.
- Whether AI ranged attacks reach this roll (and what sets `4f9ef4` on the AI
  path) is pinned in Task 1; if not, the AI is exempt with citation.

### Resolution at the final hex (`0048e740`)

- Empty hex: zero defenders (pin `combat_DrlDoCombatRule` handling in Task 1).
- Friendly-occupied: hit applies; friendly-fire bookkeeping
  (`DAT_004f9ef8`, :50-52) suppresses credit and counters (:170, 310, 465-506).
- Indirect firepower multipliers (`0048e740`:136-155; constants at
  `4ea4b0/b8/c0/c8`), with a `spotted` input fixed true:

| Case | Multiplier |
|---|---|
| miss | ×0.3 |
| spotted, LOS | ×1.0 |
| spotted, no LOS | ×0.7 |
| unspotted, LOS | ×0.55 (ported, unreachable) |
| unspotted, no LOS | ×0.4 (ported, unreachable) |

  The indirect counter-fire multipliers (:245-260) live inside the
  counter-battery block gated by `DAT_004f9ee4` (#11) and are **out of scope**;
  the existing ported forward/return rounds are unchanged.

### Tests

- Empty-hex target: Yes resolves; No returns silently and still consumed the
  CRT draws.
- Fixed-seed hit and miss, with and without LOS (column selection).
- Scatter candidate sets at a map edge, at range limit, excluding the attacker
  hex; friendly-hit bookkeeping.
- Multiplier matrix; AI auto-Yes; corpus checks of the
  howitzer/mortar columns.
- Mutations: wrong column, miss multiplier, each candidate filter, dropped
  declined-shot draws.

## Lane D — terrain-value decomposition from `u2` (added by Andy, 2026-09-30)

### Defect

The original builds every hex's terrain values (`state_BuildTerrainEffects`,
`00414c40`) by decomposing the hex's own terrain word at record `+0xc` —
`MapHex::u2`, MHX field 2, loaded verbatim by `00413d10` case 2 (raw
`414cc6 mov eax,[edx+0xc]` → `call 004147a0`). Every other original
terrain-word reader also reads `+0xc`: road-following `00415200`
(`param_1[3]`), the AI structure/engineer tests `00437190`, `00436c90`,
`00437750`, `00437a70`, and the LOS block lookup `00414750`. The port's
`terrainEffectSum` decomposes `effectiveTerrFxMask(hex, tileInfo)` (base tile
| overlay tiles) instead. On the shipped corpus the two differ on **126,505
of 615,462 hexes in 208 of 213 maps**, in exactly two shapes: `u2 = 32769`
(Grass|Tree; TRANSFX Index 0, so the original decomposes it into Grass + Tree)
vs the port's 32768 (Tree, direct Index 4) on 126,475 hexes, and `u2 = 33281`
(Grass|Major Road|Tree) vs 33280 on 30 hexes. Every tree hex therefore loses
the Grass row in the port: e.g. class 1 formation 0 Move 3 vs the original's 6,
Flee 2 vs 5, Natural 2 vs 1, H-Defend −2 vs 12; class 10 formation 0 Move 0
vs 5 (126,465 tree hexes the original lets mobile heavy mortars enter).
Evidence: `re/notes/orders.md` "Stage 14 T1 fix round: terrain-value
decomposition from u2 (Lane D)", `/private/tmp/cwg2-stage14-t1-evidence/laned-impact.log`.

### Corrected contract

- Every game-rule read of a hex's terrain word uses `MapHex::u2`:
  `terrainEffectSum` decomposes `terrFxIdsForMask(u2, transFx)` (the existing
  `004147a0` port: direct TRANSFX id when Index > 0, else per-bit); the
  `moveCost` road/rail probe, `hexHasNeighborStructure` and `scoreEngineerHex`
  read `u2`; the LOS lookup already does (P-9).
- `u2 == 0` (never present in the shipped corpus; every one of the 96
  distinct shipped values resolves) resolves nothing, so the cost is blocked —
  the original folds an all-zero seed (Move 0, blocked) for the same input.
- `effectiveTerrFxMask` remains only as the HUD terrain-thumbnail proxy
  (Grass is its lowest-priority bit, so no visible change).

### Consumers changed (all through `terrainEffectSum` unless noted)

Movement cost and legality (`moveCost`, `legalMoves`, path search),
retreat admission (`retreatAdmits`, T2), attack MP
(`computeAttackMpCostPreview`), firepower cover and cavalry terms
(`firePowerCore`), `attackSeverity` cover, terrain stat damage
(`applyTerrainStatDamage`), morale (`refreshUnitMorale`, `calcAttackNumber`
terrain term), dig-in/rest/formation-toggle/field recovery (`orders.cpp`),
AI terrain scorers (`terrainFieldAt`), plus the three direct mask reads
above. Rendering, saves and data loading are unchanged (`u2` is already
parsed; saves do not store hexes).

### T2 interaction

Retreat admission is unchanged on shipped data: across every differing hex
and every class/formation, including each hex's own TMD column 1, the Flee
`[1,19]` outcome is identical in 2,530,100 cases. T2 is implemented first and
inherits the corrected key through `terrainEffectSum`.

### Boundaries

No change to the retreat search, LOS, presentation, HUD thumbnail, save
format or loaders. The now-unused `TileInfoTable` parameter of
`terrainEffectSum`/`moveCost` stays in their signatures (a mechanical sweep is
deferred to a new ledger WATCH row filed by T8).

### Tests

- Synthetic: a tree-tile hex whose `u2` is 32769 sums Grass + Tree for Move
  and Flee (and `moveCost` follows); a grass-tile hex whose `u2` is 32768 reads
  Tree only; `u2 == 0` is unresolved/blocked; retreat admission on the
  Grass+Tree hex still admits; the AI structure test reads `u2`.
- Corpus: BULL1 hex 10 (`u2` 32769, tile mask 32768, no TMD), UNITTYPE 1001
  (class 1) formation 0 → Move 6, Flee 5, Natural 1.
- Existing fixtures set `u2` to the mask their own TILEINFO already implies, so
  no existing expectation changes; any corpus expectation that moves is
  explained by a named tree hex.
- Mutations: key reverted to `effectiveTerrFxMask`; `u2 == 0` treated as
  Grass; AI or road probe keyed by the tile mask.
- Grinds change broadly; each delta is proven by a revert build that restores
  byte-identical outputs and by attributing the first divergence to a named
  tree hex.

## Boundaries (explicitly out of scope)

- Turning Full Visibility off (spotting, `00434300/4500/4610`) stays
  unsupported; rules treat every unit as spotted and the preference is
  documented as inert for rules.
- Counter-battery duel (#11) including its indirect counter-fire multipliers,
  `00464e50` for non-indirect ranged attacks (new issue), the `00436e90`
  elevation term (new issue), the `00415680` coast-code guard on
  ordinary movement, the original retreat-search rewrite (new issue),
  #27, #15, #18, #17, #3, original melee/rear exchange sequencing and
  `00464330` pre-fire policy.
- Mandatory quality-ledger triggers still apply wherever their sites are touched
  (notably S7-6, S11-1, S8-7, S10-2, S9-2 if any save field is added, S10-5 for
  the new modal).

## Task structure

| Task | Content | Depends on |
|---|---|---|
| T1 | Notes-only final pins: `00415680` remaining guards; `004161e0` move-first precedence; scatter `n == 0`; empty-hex `combat_DrlDoCombatRule`; AI path through the roll / `4f9ef4`; rounding bytes `475250`; gcd/`00433f30` tie semantics; `00438030` port counterpart. Correct contradicted notes. | — |
| T2 | Lane A (#37) | T1 (guards) |
| T2B | Lane D: terrain values from `u2` (added by Andy 2026-09-30) | T2 |
| T3 | LOS core | T2B |
| T4 | Line of Fire human + shading | T3 |
| T5 | AI LOS sites | T4 |
| T6 | #10 rules: roll, scatter, multipliers, friendly fire, empty-hex resolution | T5 |
| T7 | #10 shell: targeting, modal, AI auto-Yes | T6 |
| T8 | Close-out: ledger audit, docs/notes, new issues, regression grinds, PR | T7 (all) |

Execution is strictly sequential (coordinator decision, 2026-09-30): T2 →
T2B → T3 → T4 → T5 → T6 → T7 → T8, each task branching from the previous
integrated tip of `stage14-burn-down` and comparing its grinds against that
tip.

## Process (standing rules retained)

- Coordinator coordinates only; a fresh implementer per task; separate
  spec-compliance review **then** quality review for every code batch; Codex/GPT
  subagents authorized ([model-policy]).
- Each worktree has its own build and independently network-fetched `_deps`
  (never copied from another worktree); builds/tests run in the foreground and
  are awaited.
- Explicit-path `git add`; never delete files the agent did not create; Andy's
  untracked files (including `engine/.cache/`) and existing worktrees/evidence
  are preserved.
- Meaningful regression checks: full suite serial and parallel, corpus runs,
  RE lint, and before/after grinds for any AI/combat behavior change.
  Mutation-check every named gate.
- No app launch until Andy says ready. One manual play session is recommended
  at the end (new click path, modal, scatter display); Quartz calibration per
  [env-sdl2-compat].
- Andy squash-merges the PR.
