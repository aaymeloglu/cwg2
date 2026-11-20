# CWG2 Stage 15 — Attack Rejection Ladder, Retreat Search, Leader Replacement: Design

**Date:** 2026-11-18
**Status:** Andy chose the scope, the split and four design rulings during
brainstorming and approved the design ("go for it", 2026-11-18). Awaiting his
review of this written spec. **Andy approved the written spec ("Proceed") and,
after Task 1's pins, ruled on four findings (2026-11-18):** port the melee
flank-probe confirm modal; add the BRANCH/RANK loaders and port the full
leader chain; include the attacker relocation `00498990` in Lane B; file the
post-rout flee move `00497760`, melee attacker rout and the second-exchange
rout pass as new issues. T1's pins are in `re/notes/combat.md` "Stage 15 T1
pins" (commits `258e104`, `476e5a5`); where they replace text below, the
section "T1 amendments" at the end governs. **Implemented (T2-T9) and documented
(T10) on `stage15`; both whole-stage audits returned APPROVED WITH FIXES and the fixes are in
(code at `2e53df7`, 1473 tests; 1474 with a second save fixture, 2026-11-20); the final runs are pending. "Close-out corrections" at the end records where the
text below was superseded.**
**Parent spec:** `2026-07-04-cwg2-mac-port-design.md`
**Previous stage:** Stage 14 (PR #43), merged at `main @ 51635ef`; 1357/1357
tests green, both CI checks passed.
**Integration branch:** `stage15`, cut from fetched `main @ 51635ef`
(worktree `.claude/worktrees/stage15`).

## Goal and approved scope

Andy chose "combat fidelity burn-down" (#42, #39, #38, #41, #27). A read-only
research pass against the original's bytes (`gamefiles/WIN95/Cwg2.exe`, image
base 0x400000) then showed #42 is far larger than filed. Andy's rulings:

| Decision | Choice |
|---|---|
| Split | **Stage 15 = #41 + #39 + #38 + #27.** Stage 16 = #42 with scenario-level threading and the history decay |
| #38 depth | **Fully faithful** search, including the two cases that kill units the port saves today |
| #27 depth | Mint stats **and** the live six-tier replacement chain |
| Ladder extras | Melee worthiness gate, night attack refusal, silent limbered rejection — **all in** |

Success closes #41, #39, #38 and #27.

Research evidence (gitignored, durable):
`re/export/stage15-evidence/` — `NOTES.md` and `win_*.txt` (retreat search,
leader chain), `hist-gate-findings.txt`, `gate-raw-*.txt` (ladder),
`hist-*.txt` (history writer, for Stage 16). The Stage 14 `/private/tmp`
evidence cited by the issues no longer exists; T1 re-records every window this
stage relies on into `re/notes`.

Confidence tags below: **B** = bytes-verified in the research pass,
**D** = decomp-only, **T1** = to be pinned in Task 1 before any code.

## Lane A — attack rejection ladder (#41, #39)

### Defect

The port decides attack rejection in the wrong order, with the wrong feedback,
and in two places. `attackGates` (`combat.cpp:283-304`) checks fired → supply →
occupancy → limber; `canAttackHex` (:309-321) adds reach; `attackEligibilityFrom`
(:370-414) adds reform preview, MP preview and Line of Fire. `resolveAttack`
runs `canAttackHex` (:2080) before `attackEligibilityFrom` (:2131), so supply
and reach win there first. The worthiness gate `00464e50` exists only for
indirect empty-hex targets (:416-446). There is no night gate.

### Original behaviour

**Dispatch (B).** `00416c10` (raw `416c48..416c52`) sends weapon Range ≥ 2 to
the ranged ladder `00490430` and everything else to the melee ladder
`00491260`. The test is on weapon Range, not on distance: a ranged unit
attacking an adjacent hex uses the ranged ladder. The AI issues attacks through
the same function (`00476e60` → `00416c10` at `47743f`).

**Ranged ladder `00490430` (B, raw `490565..490623`), first failure wins:**

| Order | Code | Condition |
|---|---|---|
| 1 | 0xd | night (phase == 1) |
| 2 | 10 | formation 0 and unit type "Form Change" non-zero (limbered) |
| 3 | 1 | MP minus the target hex's terrain cost is negative |
| 4 | 0xb | distance > Range |
| 5 | 3 | supply ≤ 0 |
| 6 | 2 | worthiness gate `00464e50` fails |
| 7 | 0xc | Line of Fire option on and terrain LOS `00433350` fails |

**Melee ladder `00491260`:** 0xd night → 1 (no path) → `00491760` →
`004651c0` (code 2) → `00464e50` (code 2) → supply codes 3 and 6. The call
order is **B**; the contents of `00491760` and `004651c0` are **T1**.

**Worthiness gate `00464e50` (B, raw `464e50..464f6d`).** Threshold 1.1 when
Range > 1, or when the unit is class 5 in formation 0; otherwise 1.2. Pass if
`combat_DrlCalcAttackNumber(unit, hex, fromHex, 4, 0)` is strictly greater than
the threshold. Otherwise fail if `SumTroopsInHex(hex) == 0`; else pass only if
effectiveStrength / sum is strictly greater than 4.0.

**Refusal feedback `00490330` (B, jump table at `4903f4`):**

| Code | Feedback |
|---|---|
| 1 | string 40 |
| 2 | string 41 ("…wouldn't attack a chicken coop.") |
| 3 | string 42 |
| 4 | string 43 |
| 6 | string 44 |
| 7 | string 39 |
| 8 | string 38 |
| 9 | string 45 |
| 10 | **nothing** — no sound, no message |
| 0xd | string 187 ("…No army can fight by night.") |
| 0, 5, 0xb, 0xc, > 13 | No_sir (`audio_PlaySfx(4,1)`) only, skipped under AI autoplay; no message |

### Design

1. **Dispatch on weapon Range ≥ 2**, matching `00416c10`. Where the port
   currently branches on distance or on `range > 1` at the ladder level, it
   uses one predicate, shared by human and AI paths.
2. **One ranged ladder function** producing the original code for the first
   failing rung in the table order above. `attackEligibilityFrom` uses it when
   the weapon is ranged. Both branches of `indirectTargetEligibility` (occupied
   and empty hex) use it too, so the Stage 14 empty-hex branch stops having its
   own order.
3. **One melee ladder function** in the `00491260` order. Rungs whose content
   T1 cannot pin from bytes are not invented: they stay as the port has them
   today, are named in the T1 notes, and get a follow-up issue.
4. **`resolveAttack` no longer pre-empts the ladder.** Its preflight calls the
   same ladder, so precedence is decided once. `canAttackHex` keeps its public
   shape for existing callers but delegates.
5. **Worthiness gate as one helper** with both halves (attack-number test and
   the 4× strength fallback), shared by the ranged ladder, the melee ladder and
   the indirect empty-hex branch. It reuses `calcAttackNumberAtHex`,
   `gamedata::organizationStrength` (`00475180`) and `sumTroopsInHex`
   (`004694d0`). No new trailing default on `calcAttackNumber` (ledger S11-1).
6. **Night rung.** The ladder takes the day/night phase as an input. The shell
   already resolves it (`TurnController::isNight`); the AI driver and the
   headless paths pass it explicitly.
7. **Feedback by code.** A rejection carries its original code. The shell maps
   code → presentation through one table mirroring `00490330`: message modal
   for codes with strings, No_sir only for the default group, nothing for
   code 10. The existing `beepOnly` flag is replaced by this mapping rather
   than extended. AI-issued rejections stay silent, as today.
8. **AI inherits the ladder** through `planAttack` and the driver pre-filter
   (`ai_turn_driver.cpp:268-290`). AI callers pass every option explicitly.

Port-only gates with no original code (invalid index, wrong side, already
fired, occupancy) stay ahead of the ladder, unchanged.

### Tests

- One literal test per rung per ladder, asserting code and feedback kind.
- Double-failure matrix for the ranged ladder: night+limbered, limbered+MP,
  MP+reach, reach+supply, supply+worthiness, worthiness+Line of Fire, each
  asserting the earlier rung wins.
- Dispatch: a Range ≥ 2 unit attacking an adjacent hex takes the ranged ladder.
- Worthiness: stat literals exactly at and just above 1.1 and 1.2 (strict);
  class 5 formation 0 uses 1.1; empty hex fails; populated hex on both sides
  of 4.0.
- Feedback: code 0xb plays No_sir once with no text, for direct and indirect
  occupied targets; code 10 plays nothing; code 0xd shows string 187; code 2
  shows string 41.
- AI planner no longer chooses a target the ladder rejects.
- Mutations: swapped adjacent rungs, `>=` for `>`, 1.1/1.2 selection swapped,
  0xb message restored, code 10 beep restored.

## Lane B — retreat search (#38), fully faithful

### Defect

`findRetreatHex` (`combat.cpp:1810-1885`) is the port's own away-sorted
breadth-first search with a global visited set. Admission is already faithful
(`retreatAdmits`, Stage 14). The search differs from `0048a490` in tie-break,
shape, fallback rule and trap detection, and the port never collapses the
routing unit's formation.

### Original behaviour (B unless tagged)

- **Direction numbering** matches the port's `hexNeighbors` index (0=N, 1=NE,
  2=SE, 3=S, 4=SW, 5=NW), from the table in `FUN_00474650`.
- **`d`** = `FUN_00434230(originHex, awayHex)`, the direction from the origin
  toward the away hex. For a non-adjacent away hex its exact value is **T1**
  (`00434230` / `004337d0` are decomp-only).
- **Probe order (mode 0):** d+3, d+2, d+4, d+1, d+5 (mod 6). Direction `d`
  is never probed.
- **Per probe:** skip if off-map or equal to the attacker's hex
  (`g_ComboAttackerHex`); otherwise if `004dca30(col,row,unit,1)` admits,
  return that hex at once.
- **Depth-first, first admissible wins.** No score, no visited set. Budget is
  depth: entry with budget < 0 returns "none"; `0048ab80` starts at 10 and each
  recursion passes budget − 1.
- **Fallback roots.** A probed hex that failed `004dca30` is recorded as a
  fallback only if its occupancy is exactly 1 and that occupant's side equals
  the unit's side. After all five probes fail, the search recurses into each
  recorded fallback in probe order as
  `search(unit, fallbackHex, away = current origin, mode, budget − 1)`. Below
  the root, "away" is the parent hex; only the attacker-hex exclusion is global.
- **Own-hex means trapped.** `004dca30` returns 1 when the lone occupant is
  the mover, so a path that loops back returns the unit's own hex; `00498be0`
  treats that as trapped, even if a later fallback root had an exit.
- **A two-unit friendly stack is never a root.** A lone stack-compatible
  friend passes the gate and is itself the destination.
- **Rout collapse.** When a slot's outcome is 2 (rout), the wrappers write
  formation ← 0 and the outcome code **before** calling the resolver
  `00498be0`, whether or not a retreat hex is then found. Defender sites:
  `48b50e`, `48c121`, `48ce9d`, `48dabc`, `48e4a7`, `48f369`. The collapse
  changes which TERRFX row the Flee admission reads. Attacker-side writes go
  through `00498990`; their exact sites are **T1**.
- **Mode ≠ 0** is reached only from `combat_DrlCanWeAttack` (`4914cc`), not
  from combat resolution.

### Design

1. Replace the body of `findRetreatHex` with a recursive port of mode 0:
   fixed probe table, attacker-hex exclusion, occupancy-1 same-side fallback,
   depth 10, own-hex-means-trapped. It reuses `retreatAdmits`,
   `stackPairAllowed` and `unitsAt`. The away-sort and the visited set go.
2. `d` for an adjacent attacker is the hex direction. For a non-adjacent
   attacker it follows whatever T1 pins for `00434230`; the port's current
   `hexDirection == -1` behaviour (skip nothing) is removed.
3. Rout collapse: at each defender rout site in `resolveAttack` /
   `resolveMoraleOutcome`, set formation 0 and `outcomeCode = 2` before the
   search. Attacker-side collapse follows T1.
4. The unidentified `LAB_0048f3ea` resolver path in the ranged wrapper
   (outcome-0 defender under `DAT_004f9ee0`) is pinned in T1. If it belongs to
   the unported counter-battery block (#11), it stays out and is noted there.
5. The mode ≠ 0 probe is ported only if T1 shows the melee ladder's
   `00491260` rungs need it; otherwise it is recorded in the notes.

Andy ruled the two unit-killing cases in. The Stage 6 playtest bug 11
(retreating toward the attacker) is not reintroduced at the root: the
original's order never picks an attacker-adjacent hex while a rear hex admits
(exhaustive check in `retreat_sim.py`). Below the root the original can land
beside the attacker; that is faithful and is covered by a test.

### Tests

- Open-field destination literals for all six attacker directions, both column
  parities (hand-derived from the probe order).
- Partially blocked rings: straight-back blocked → rear flank; both rear
  flanks blocked → front flank.
- Lone incompatible friend as fallback root (search continues through it);
  two-unit friendly stack (not a root → trapped when it is the only way out).
- Own-hex loop → trapped.
- Depth budget: exit at depth 10 found, at depth 11 not.
- Fallback landing adjacent to the attacker (research example E4).
- Non-adjacent attacker: facing hex never chosen.
- Rout collapse: formation is 0 and outcome code is 2 before the search, on
  both the found and the trapped branch; a terrain row that admits only in
  formation 0 changes the destination.
- Cross-check: a test-only reference port of the research model
  (`retreat_sim.py`) is **not** added; instead the plan carries its output for
  a fixed set of configurations as literals.
- Mutations: probe order permuted, `d` probed, occupancy `>= 1` for `== 1`,
  visited set restored, own-hex treated as found, collapse after the search.

## Lane C — leader replacement (#27)

### Defect

`selectAndReplaceLeader` (`combat.cpp` ~:1181-1225) mirrors the tier chain of
`00424370`, which works on a different table (`g_CombatLeaderTable`, stride
0x68) and appears dead. Its last-resort mint copies the outgoing leader's
stats (an APPROXIMATION stopgap from Stage 11).

### Original behaviour

Live path (B): the four combat wrappers → `00462a60` →
`combat_DrlRollLeaderCasualty` `00462b80` → (if `00462cf0` returns non-zero)
`combat_DrlSelectAndReplaceLeader` `00462e60`, all on `g_LeaderTable`
(stride 0xa0). Tier order (B for the order, raw `462e8b..462f7c`; **T1** for
each tier's exact predicate):

1. `004636b0` — the org's own 4-slot leader pool, lowest rank id.
2. `004634e0` — promote a subordinate org's commander (health > 98), then
   recursively refill that org.
3. `00463390` — a sibling org's pool (same parent and branch).
4. `004632a0` — any same-side, same-level, same-branch org's pool.
5. `004631d0` — a free leader row (side, branch and rank band match;
   health > 0).
6. `00462f90` — mint. Always succeeds.

`00463600` applies the choice. Tiers 1–5 return existing rows with their real
stats. The mint (B, raw `463038..463048` and surrounding stores) writes fields
6/7/8 = 50/50/50, fields 9/10 = 99/99 (field 10 is live health), a portrait id
from `rng_RandCrt() % 20` (one RNG draw), side/branch/rank from the org and the
BRANCH table, and a generated name. The field mapping 6→+0x68, 7→+0x6c,
8→+0x70 is **D** (`loader_ReadLdrLeaders` `00407040`), corroborated by the
mint's neighbouring stores.

### Design

1. Move leader casualty and replacement out of `combat.cpp` into
   `rules/leader_replacement.{h,cpp}` (ledger S11-4), behaviour-neutral, as the
   first commit of the task.
2. Replace the tier chain with the six live tiers in order, each a small
   function named for its original address, over the port's leader pool, org
   table and leader database. Tier 2's recursive refill is ported as pinned.
3. Mint: `{u6=50, u7=50, u8=50, health=99}` and exactly one draw from the
   gameplay RNG at the original's position in the sequence. The stopgap and its
   APPROXIMATION label are removed. Name and portrait are set only if the port
   already displays them for leaders; otherwise the draw is consumed and the
   value discarded, with a comment.
4. **Leader health 99 vs 100.** Research found live health is .LDR field 10
   (99 in BULL1) where `battle_state.h:109-111` assumes 100. T1 checks this
   against the loader and the corpus. If it holds, the initial value is fixed
   here, because tier 2 tests `health > 98`.
5. Native saves already serialize leader state; any new field follows the
   standing save-format rule (ledger S9-2).

If T1 finds a tier that depends on data the port does not load, that tier is
ported to the extent the data allows, the gap is stated in the notes, and a
follow-up issue is filed. Nothing is invented.

### Tests

- One test per tier: the tier fires when its predicate holds and earlier tiers
  are exhausted, and returns the expected leader with its real stats.
- Tier order: a fixture where two tiers both qualify picks the earlier.
- Tier 2 refill: the promoted commander's org receives its own replacement.
- Mint: 50/50/50, health 99, and the RNG stream advances by exactly one draw.
- The Stage 11 `[INV]` rest-cap test is rewritten for the minted 50 (cap =
  round(50 × 1.0 × 1.4) = 70) instead of the copied value.
- Mutations: tier order swapped, mint stats changed, RNG draw removed,
  health threshold `>= 98`.

## Structure and ledger obligations

| Row | Obligation in this stage |
|---|---|
| S14-3 | Split the eligibility ladder into `rules/combat_eligibility.cpp` as a behaviour-neutral commit before any ladder change (T2) |
| S14-2 | `attackEligibilityFrom` (12 params) and `planAttack` (10 params) fold their trailing parameters into an options struct, since the ladder adds the night input (T2); AI callers pass every field explicitly |
| S11-1 | No third trailing default on `calcAttackNumber` |
| S11-4 | `combat.cpp` (2880 lines) must shrink, not grow: ladder to `combat_eligibility.cpp`, leaders to `leader_replacement.cpp`; re-measure at close-out |
| S8-7 | Checked if the retreat work touches the well-supported ratio |
| S9-2 | Save-format note for any new persisted field |

The close-out audit greps the ledger's file list against the stage diff
(Stage 14 lesson: "next touch" rows on test files get missed).

## Boundaries (explicitly out of scope)

- **#42** and everything it needs: the `00467c80`/`00467a60`/`00467bb0`
  history writer (99 call sites), the per-turn decay `00467bf0`, and threading
  the scenario `level=` key (`DAT_004ec18c`) into rules state, including the
  two regiment-scenario terms the port has switched off (`combat.cpp:948-950`,
  `fire_estimate.cpp:95-100`) and the conflicting level assumptions in
  `findFirstPlayerUnit` and `ai_planner.cpp` `groupKey`. Stage 16. T7 updates
  #42 with the research findings and corrects `battlefield.md`'s "no writer"
  claim.
- The counter-battery duel block (#11).
- The original recursive mode ≠ 0 retreat probe, unless T1 shows the melee
  ladder needs it.
- Fog of war; the ladder keeps "spotted = true".
- Any oracle session. If T1 leaves a question only runtime can settle, it goes
  to Andy with what was tried.

## Task structure

Sequential; each task is cut from the integrated tip.

| Task | Content |
|---|---|
| T0 | Baseline at `51635ef` in its own worktree: build, full suite serial and parallel, RE checks, the seven grinds (HARDEE1, BULL1, 3VICKS2 AI, BULL1 AI, MALVER2, WASH2, 2VICKS5) |
| T1 | Notes-only pins, committed to `re/notes`: `00491760`, `004651c0`, the melee ladder end to end, `00434230` for a non-adjacent away hex, attacker-side collapse sites, `LAB_0048f3ea`, the six leader tiers and `00463600`, leader health field; re-record every raw window this spec cites |
| T2 | Behaviour-neutral: ladder split to `combat_eligibility.cpp`; options-struct fold for `attackEligibilityFrom` / `planAttack`. Grinds byte-identical |
| T3 | Lane A part 1 (#41): Range dispatch, ranged ladder order, single ladder in `resolveAttack`, code-based feedback, night and limbered rungs, melee night rung |
| T4 | Lane A part 2 (#39): worthiness helper, ranged and melee gates, remaining melee rungs as pinned |
| T5 | Lane B (#38): recursive search, `d` for ranged, rout collapse |
| T6 | Lane C (#27): neutral move to `leader_replacement.cpp`, six tiers, mint, health |
| T7 | Close-out: notes, plan close-out, ledger audit and re-measure, new issues, #42 update, whole-stage spec audit, whole-stage quality audit, PR |

Spec amendments from T1 (replaced assumptions, rungs that cannot be pinned)
are folded into this document and the plan before T3 starts, and anything that
changes scope goes to Andy first.

## Process (standing rules retained)

- The main thread coordinates only. A fresh implementer per task, then a
  spec-compliance review, then a quality review; fix rounds go back to the
  same author as new commits.
- TDD per task; every mutant is run against the **full** suite before any
  claim of equivalence.
- Each implementer and reviewer builds in its own worktree with its own
  dependencies, under `.claude/worktrees/`, and runs builds and tests in the
  foreground.
- Explicit-add commits. No push, issue filing or PR until T7.
- Grinds are compared before and after every task against the integrated tip,
  and every difference is attributed to a rule change.
- Evidence lives in `re/export/stage15-evidence/` and, for anything a later
  reader needs, in `re/notes`.
- Andy owns the squash-merge and decides if and when to play-test.

## T1 amendments (2026-11-18)

Task 1 pinned the open items. Each amendment cites its question in
`re/notes/combat.md` "Stage 15 T1 pins". Where an amendment conflicts with a
lane section above, the amendment governs.

### Lane A

- **Melee ladder `00491260`, full order (Q1):** 0xd night → 1 (no path: a
  strict-stacking path probe with a retry) → 1 (`00491760`) → 2 (`004651c0`)
  → 2 (`00464e50`) → 5 or 7 (`00464a70`, only when a Charge is armed) →
  3 (supply ≤ 0) → 6 (supply minus Charge cost ≤ 0) → −1 (flank probe).
  Codes 4, 8 and 9 have no live producer and get no port path.
- **`00491760` (Q2):** for Range 1 the original checks only the target's
  Attack cost; the port keeps its full-budget check (Andy's Stage 13 ruling).
  Recorded as a standing deviation, not changed.
- **`004651c0` (Q3)** is a stat gate keyed on difficulty, over the unit's
  stat7, stat8, stat9 and its leader's u7/u8: Beginner — each stat > 24;
  Intermediate — also `160 − sum < u8`; Advanced — each stat >
  `((4·u7 + stat10 + stat11)/6 − 70)·(−1/3) + 24`, and `170 − sum < u8`; any
  other difficulty value refuses. Difficulty becomes a ladder input, taken
  from `Prefs::difficulty` through the existing `difficultyForRules` path. The
  exact strictness and rounding are as recorded under Q3.
- **Charge rungs (codes 5 / 7):** the plan compares `00464a70` with the
  Stage 11 Charge port and places the existing checks at this ladder position;
  it adds nothing the Charge port already enforces elsewhere.
- **Flank probe and confirm modal (Q4; Andy: port it).** The last melee rung
  runs the mode ≠ 0 branch of `0048a490`: if neither flank hex beside the
  final approach hex admits the attacker, the result is −1 and the shell shows
  the WARNING Yes/No modal (dialog `0x65`, string 10). Yes proceeds with the
  attack; No cancels and plays No_sir. The AI answers No, so it declines such
  attacks. The shell reuses the Stage 14 Yes/No consent modal.
- **Ranged 0xc is not final at once (Q13):** the indirect-fire block in
  `00490430` can clear it. The ranged ladder keeps Stage 14's behaviour for
  indirect weapons; the plan states the exact condition from Q13.
- **Night (Q11):** refused only when TURNTIME column 2 == 1; dawn and dusk are
  allowed. The port's `turnScheduleIsNight` already matches.
- **AI refusals (Q12, decomp-only):** nothing shown, nothing played.
- The ladder's success-path notices (rear-attack and no-ammo notices, the
  Specialist picker `0x68`) are out of scope.

### Lane B

- **`d` for a non-adjacent attacker (Q5):** the direction of the first entry
  of the `004337d0` line, in builder order, that neighbours the origin. The
  port computes it from `buildLosLine`. Test literals use this line rule.
- **Attacker relocation `00498990` (Q6, Q8; Andy: include).** The attacker
  never uses `00498be0`. `00498990` tries, in order: the attacker's own hex;
  a neighbour adjacent to the defender; then a mode-0 search whose result is
  not checked. It applies none of the trapped rules. This replaces the port's
  attacker search-or-destroy (`combat.cpp:2634-2657`). The original's
  behaviour when that unchecked search returns nothing (an internal assert)
  is not determined; the port leaves the attacker in its own hex in that case
  and documents the bound in a ledger row.
- **Trapped defender (Q8):** own hex or the defender hex as the search result
  means trapped; the unit surrenders (string 31) if the attacker is adjacent,
  otherwise deserts (string 33); it is removed either way.
- **Collapse sites (Q6):** the six defender sites are confirmed and the five
  attacker sites are pinned; the plan carries T1's per-site table mapping each
  to `combat.cpp`. Collapse is ported only at sites whose rout the port
  already resolves.
- **Not in this stage (Andy: file as issues):** the post-rout flee move or
  surrender `00497760`, which runs after every rout and is read only in the
  decompiler; melee attacker rout, including the `48cd95` quirk; the second
  melee exchange's own rout sites. Until `00497760` is ported, a routed unit's
  final hex still differs from the original; the notes say so.
- **`LAB_0048f3ea` (Q7)** is the defender's artillery withdrawal (dialog
  `0x6a`, string 47). It stays unported and is recorded on #11.
- The mode ≠ 0 probe is ported after all, as the flank rung in Lane A.

### Lane C

- **Data (Q9; Andy: add the loaders).** Lane C gains a data task before the
  chain: loaders for BRANCH.TXT and RANK.TXT with exhaustive corpus tests and
  format docs under `docs/formats/`; `.LDR` fields 3 and 14; mutable per-org
  leader-pool state in `BattleState`; and the matching native save-format
  change (ledger S9-2).
- **Tier predicates (Q9):** tier 1 takes the lowest rank id with no health
  check; tier 2 requires health ≥ 99 and runs its refill before the apply;
  tiers 3 and 4 take the first org in index order, filtered by the
  BRANCH/RANK rank bands; tier 5 takes the first free leader, with the flags
  recorded under Q9; the mint's rank is BRANCH's minimum rank.
- **Trigger (Q9):** replacement runs as `00462cf0` decides; its flags and the
  `0x67` notice are ported as pinned, the notice only if the port already
  presents leader casualties at that point.
- **Leader health (Q10):** live health is `.LDR` field 10. No corpus row
  holds 100 and 137 rows are not 99, so the port **loads the field** instead
  of hard-coding 100 (`battle_state.h:111`, `battle_state.cpp:176`).

### Task structure (replaces the table above)

| Task | Content |
|---|---|
| T0 | Done: baseline at `51635ef` (`re/export/stage15-evidence/baseline/INDEX.md`) |
| T1 | Done: notes-only pins |
| T2 | Behaviour-neutral: ladder split to `combat_eligibility.cpp`; options-struct fold for `attackEligibilityFrom` / `planAttack` |
| T3 | Lane A, ranged (#41): Range dispatch, ranged ladder order, single ladder in `resolveAttack`, code-based feedback, night and limbered rungs |
| T4 | Lane A, worthiness (#39): `00464e50` helper with both halves, applied to the ranged ladder and the indirect empty-hex branch |
| T5 | Lane A, melee: full `00491260` order, `004651c0` difficulty gate, Charge rungs, supply codes, flank probe and confirm modal |
| T6 | Lane B, defenders (#38): recursive search, `d` by the line rule, trapped handling, defender rout collapse |
| T7 | Lane B, attackers: `00498990` relocation, attacker collapse sites |
| T8 | Lane C, data: BRANCH/RANK loaders, `.LDR` fields 3, 10, 14, per-org pool state, save format, real leader health |
| T9 | Lane C, chain (#27): neutral move to `leader_replacement.cpp`, six tiers, apply step, mint |
| T10 | Close-out: notes, ledger audit and re-measure, new issues (`00497760`, melee attacker rout, second-exchange rout, tier or rung gaps if any), #11 and #42 updates, whole-stage spec and quality audits, PR |

## Plan-drafting amendments (2026-11-18)

Drafting the plan against the code and the T1 pins sharpened or corrected the
items below. Where they conflict with earlier text, these govern. The plan is
in three parts under `docs/superpowers/plans/2026-11-18-stage15-part-{a,b,c}-*.md`;
part A ends with the coordinator's binding rulings.

### Lane A

- **`canAttackHex` cannot delegate to the full ladder** (Lane A design item 4
  is corrected): it has no terrain tables or night input. It stays a
  terrain-free subset of the ladder; `resolveAttack` runs the one full ladder.
  Ledger WATCH S15-A2.
- **`00464e50` applies to every ranged target.** This supersedes Andy's
  Stage 14 ruling that limited it to indirect empty-hex targets; that ruling
  was scoped to Stage 14, and closing #39 is the Stage 15 choice.
- **AI Charge.** By the bytes (T1 Q1, Charge rung), a refused or auto-declined
  AI Charge refuses the attack. The Stage 11 port fell through to an ordinary
  attack. Stage 15 follows the bytes; this changes Stage 11 behaviour.
- **Flank-probe precondition — APPROXIMATION.** The original runs the flank
  probe only when the strict-stacking path search failed and the relaxed
  retry succeeded (`00491260`, rung 9, `local_4 == 1`). The port has no
  strict-stacking path search and picks its own approach (a Stage 13
  deviation), so it runs the probe when the chosen approach path enters a hex
  held by the attacker's side. This gates the WARNING modal and the AI's
  declines. It is labelled APPROXIMATION in code and carried as ledger WATCH
  S15-A1.
- **Refusal texts.** The original strings 40, 41, 42 and 187 replace the
  port's short texts for the ladder codes.
- **Existing fixtures.** Most test units have zero stats, which the new
  worthiness and difficulty rungs refuse. T4 and T5 migrate fixtures through
  one shared helper that raises only the attacker's stats.

### Lane B

- **Trapped branch outcome code.** A trapped router ends with outcome code 5
  (`498e1f`), not 2; the collapse still happens first. This corrects the
  Lane B test bullet "outcome code is 2 … on both the found and the trapped
  branch".
- **Collapse sites wired.** Four of the six defender sites; `48c121` and
  `48dabc` belong to the second melee exchange, which the port does not run.
  Of the five attacker sites only `48f450` (ranged wrapper) is wired; the
  other four wait on the melee-attacker-rout issue.
- **Withdrawing attacker.** When the attacker's slot outcome is still
  "retreat" after relocation, the original shows string 29 and deducts 2
  supply (floor 0), bytes-pinned at `498b21..498bb1`. Ported in T7.
- **On-map test.** `004dca30` first applies the original on-map test
  `00475620`; every probe and fallback root applies `originalHexOnMap`.
- **Half-start forced rout** (`orders.cpp` rout sweep, away hex == own hex):
  the search gets `d = 0`. Its original counterpart is in the deferred
  `00497760` family, so this is a port bound tied to that issue, not a pin.
- **File move.** The retreat family moves to `rules/retreat.cpp`
  (behaviour-neutral first commit of T6).

### Lane C

- **`.ORG` field 18 and `.UDT` field 22** are also needed by the chain and
  are added in the data task.
- **The mid-resolution leader-casualty prompt** (`0x67`, and the 41–60
  Yes/No) is not ported: the port presents leader casualties after the
  attack, so both seats take the AI's Yes. New issue at close-out.
- **Saves stay version 1.** A save without per-org sections has them seeded
  from the scenario on restore. The data task also fixes a latent Stage 11
  bug: a save taken after a mint could not be restored
  (`battle_restore.cpp:19` required the leader count to equal the scenario's).
- **Mint presentation.** The portrait draw is consumed and discarded; no
  generated name, no HUD change.

### Task structure

T8 is three commits (T8a loaders, T8b fields and save format with no
behaviour change, T8c health and side from `.LDR`); T9 is three (T9a neutral
move, T9b the chain and mint, T9c removal of the old pool fields). T5 is one
commit because the rules and the shell's Charge flow cannot be split while
staying buildable.

## Close-out corrections (2026-11-20)

One sentence each; the binding text is named.

- The original task table (T0-T7, "Task structure") is replaced by the amendment table
  (T0-T10) and the plan's three parts.
- Lane B's "six defender sites" means four wired sites (`48b50e`, `48ce9d`, `48e4a7`,
  `48f369`); `48c121` and `48dabc` belong to the unported second exchange, and the trapped
  branch ends with outcome code 5, not 2 (part B coordinator ruling; "Plan-drafting
  amendments", Lane B).
- Lane C "Tier 2 (health > 98)" reads as the amendment's ≥ 99 (`cmp 0x63; jl`, the same test).
- Lane C design item 3's portrait/name clause is resolved as "consumed and discarded" (part C
  decision 7; ledger S15-C5).
- Lane A design item 4's "`canAttackHex` … delegates" is resolved as the terrain-free subset
  (part A C6; ledger S15-A2).
- Lane A item 6's "the shell already resolves it" means `TurnController::isNight`, not
  `BattleModel::night` (part A C7).
- "Saves stay version 1" is superseded: T9c removed saved fields and bumped the save format to
  version 2; a version-1 file without an org table is seeded, one with an org table loads
  unseeded (part C ruling 6 after T8; `docs/formats/sav.md`).
- "T5 is one commit" is superseded: T5 landed as a fixture-helper prep commit, the ladder commit
  and a comment commit, then review fixes (`d36a241`, `7dcfd22`, `bd012aa`, `65f90b1`).
- "Flank-probe precondition — APPROXIMATION" ("the port has no strict-stacking path search") is
  superseded: T5 added a strict-stacking flood bounded by MP (`strictStackingMoveRange`), and
  rung 9 runs when no strict-reachable hex lies within reach of the target; the residual
  bounds are ledger S15-A1.
- Message codes show the original string as the modal only; no attack refusal writes the hint
  strip (T3 review ruling; supersedes part A item 4's "modal and hint strip").
- The tier-2 refill has a port depth guard (the original has none; part C decision 13 amended
  by the T9 review, ledger S15-C4).
- Lane C design item 2 asked for the tier functions to be named for their addresses; the T9
  quality review dropped the address suffixes on purpose (addresses stay in the comments).
- `canAttackHex` (Lane A design item 4, kept as a terrain-free subset) was deleted in the audit
  fix round (`761e799`): it had no caller outside tests.
