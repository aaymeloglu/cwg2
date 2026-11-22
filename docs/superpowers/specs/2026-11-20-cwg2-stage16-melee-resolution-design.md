# CWG2 Stage 16 — Melee Resolution: Design

**Date:** 2026-11-20
**Status:** Draft for the coordinator and Andy. Andy's scope rulings ("Owner
rulings", including his 2026-11-20 rulings on the first draft's two requests)
are binding; everything else is settled here as an engineering decision and
listed in "Engineering decisions" so it can be overruled. **Amendment 1
(2026-11-20)** folds in the reconciled notes (`re/notes/combat.md` "Stage 16 T1
pins — melee and ranged wrapper resolution", which govern over the four lane
files), the Stage 8 W3 decrement re-check (new section and new task T2a), the
wrong-code-comment assignments and the coordinator's review. **Amendment 2
(2026-11-20)** folds in the exact oracle fit
(`re/export/stage16-evidence/oracle-fit/INDEX.md`) and owner rulings 7 (the
fixed roller) and 8 (the two fire terms): new tasks T2b–T2d, a revised T2a, and
the corrections the fit found. The text below is the amended text throughout.
**Parent spec:** `2026-07-04-cwg2-mac-port-design.md`
**Previous stage:** Stage 15 (PR #57), merged at `main @ 05f5f1e`; 1474/1474
tests green.
**Integration branch:** `stage16`, cut from `main @ 05f5f1e`
(worktree `.claude/worktrees/stage16`).

## Rulings requested

None outstanding. Andy ruled on both requests of the first draft on 2026-11-20
(owner rulings 5 and 6).

## Goal, scope, non-goals

**Goal.** Resolve a melee attack as the original's two melee wrappers do:
`0048aba0` (ordinary melee) and `0048c510` (rear or surprise attack), from the
dispatch decision to the end of the last exchange. Success closes #44 (the
inverted second-exchange gate), #46 (melee attacker rout and retreat, including
the `48cd74` quirk) and #47 (the second exchange's morale and rout pass), and the
melee halves of #50 (flat supply order) and #52 (stat7 store). Those two issues
stay open for their ranged halves.

**In scope** (Andy's ruling 1, restated as behaviours; each has a section
below): the `00463840` dispatch with its three outcomes and the three notices;
exchange 1 in each wrapper's own order; the defenders' pre-fire predictor
`00464330`; the attacker's outcome and its consequences, including the full
`00498990` relocation of a lifted attacker; the post-exchange-1 decision
(capture, relocation, or exchange 2); exchange 2; the melee supply order; the
history-stat rule CR 0x18 at its one real site.

**Non-goals.** Everything in "Not in this stage". Two standing limits apply
throughout: the post-rout flee move `00497760` (#45) is not ported, and the
`00467c80` history writer (#42) is not ported, so every history call named
below is recorded and skipped.

### Owner rulings (binding)

1. Scope is **melee only**, ported in full as `0048aba0` and `0048c510` do it
   (the list above).
2. **#45 is out.** Wherever the original calls `00497760`, the port keeps the
   Stage 15 stand-in: the unit stays on the hex the retreat search or the
   relocation chose. Each such call site is recorded as a port bound
   ("Port bounds", below).
3. **The `48cd74` quirk is reproduced** for two defenders: the routed attacker's
   outcome code receives the number of men defender 0 lost, with every later
   effect that value has through the next attack's setup (`00495ea0` seeds the
   attacker's slot from it). For one defender the port stores 0 and records a
   port bound: the original reads the second-attacker slot `0x519e4c`, which
   setup fills only while `[0x4f9ee4]` (the defending side's Yes to the last
   counterfire question, modal `0x6b`) is still 1 and the attacker's hex holds
   two units, and which otherwise keeps whatever an earlier attack left
   (session history; reconciled notes Q9).
4. **Out of scope, listed under "Not in this stage" and drafted as issues at
   close-out:** the ranged wrapper's lack of ordinary return fire (the port's
   `kRangedMutual` return round stays); #53; the ranged halves of #50 and #52;
   #51; #45; #42.
5. **Ranged-ladder notices: yes.** T4 also shows notices 20/21 on the success
   path of a ranged order (`00490430`, call at `490817`: result 1 → 20, result 2
   → always 21). Notice only: the ranged wrappers' ×1.5 forward-fire multiplier
   for result 1 or 2 (`48e1ed`, `48ea9c`) stays out of scope.
6. **Notices during an AI attack.** T4 pins the audience argument of
   `00483e50(0x66, 3, 0, …)` from its bytes. If it cannot, the port shows the
   notice to the human during an AI attack, as it already shows the
   trapped-unit `0x66` notice (engineering decision 17).
7. **Adopt the fixed roller** for every `00466b80` caller (the reseed-to-0
   roller replaces the port's mt19937 stat rolls, the deviation recorded in
   `re/notes/rng.md`), as its own task with every grind line attributed. Andy:
   "Make sure the code is clean and maximally reused as you're doing this" —
   one roller implementation used by every caller, no second copy, no
   per-caller variants, the dead `Rng` plumbing removed. The reseed's knock-on
   effect on the other draws from the original's C runtime stream (for example
   the melee attacker's fire factor becoming effectively fixed at 1.18) is not
   ported this stage (port bound; "Not in this stage").
8. **Include both fire terms**, each after an independent byte re-derivation by
   its task's spec reviewer: (a) `00466190` reads stat9 (`+0x7c` at `4661ae`)
   where the port uses stat8 (`combat.cpp:149`) — every attack, ranged included;
   (b) `00466590` = 1 − 0.25 × min(`+0xcc`, 3), `+0xcc` counting the melee
   attacks the unit received this turn — new per-unit state with its save
   impact.

### What changes for the player

Melee becomes a different fight. In an ordinary melee the defenders now shoot
first, and every unit in the defending hex fires, not only the first; the
attacker then answers with whatever strength it has left, split between two
defenders when the hex holds two. Before any shot, each defender decides
whether it will stand, fall back or break; a defender that has already decided
to go fires weakly and leaves after the exchange even if it took few losses. The
attacker can now be repulsed: it may fall back (with the "The defensive volley
was too much, the attackers withdrew…" notice and two supply points lost) or
break and run, and a broken attacker loses its formation. When the defenders
leave the hex and the attacker held, the attacker moves into the hex. An
ordinary melee is one exchange; a Charge whose attacker held against a defender
who stayed gets a second exchange (today the port does the opposite). Attacking
a column on the march or limbered artillery is now a "surprise attack" with its
own notice: the attacker fires first, as in an attack from behind. Defenders pay
a supply point per melee exchange as attackers do. Loss of organisation and
health becomes a fixed amount for a given situation instead of a dice roll, as
in the original, and units fire a little weaker once worn down (firepower reads
the morale figure stat9) and markedly weaker the more times they have been
assaulted in the same turn (−25 % per assault, down to −75 %). Grinds will
change on every line.

## Evidence and how this spec cites it

Pins come from four independent T1 write-ups under
`re/export/stage16-evidence/t1/`: `V-melee/INDEX.md` (sections M1–M6), `A/INDEX.md`
(Q-A1–Q-A6), `B/INDEX.md` (Q-B1–Q-B5) and `V-ranged/INDEX.md` (V1–V4). The two V
files are unanchored re-derivations; where a V file disagrees with a lane, the V
file's stated resolution wins unless it says it did not walk the point. The
reconciled notes section is `re/notes/combat.md` "Stage 16 T1 pins — melee and
ranged wrapper resolution (2026-11-20)" (on `stage16` after this spec's first
commit, lines ~7617–8499; questions Q1–Q18). **It governs over the four lane
files where they differ**; plans cite it by section and question number. The
adjudications this spec follows: the `00465420` argument inside `00464760` is
the defender's hex; `4960cb` tests class 3 (Specialist); notice ids per ladder
(B1); `[0x4f9ee4]` is the counterfire answer; cell −1 and cell −101 are zero on
shipped data.

Labels used below:

- **PINNED (n)** — bytes-derived in n independent write-ups (n = 2 means a lane
  and a V file agree).
- **SINGLE** — derived from bytes in one write-up only. Every SINGLE claim is a
  re-derivation duty for the implementing task's spec reviewer ("Verification
  design", item e).
- **T-pin** — not pinned yet. The implementing task pins it from bytes before
  coding; if it cannot, the stated fallback applies and a port bound is
  recorded.

Notation shared with the evidence (each is the original's per-attack slot
array set up by CR 1, `00495ea0`; V-melee "Slot layout"):

- **A0**: the attacking unit (slot `0x519e38`). **D[i]**: the defender in slot
  i (`0x519e30+4i`), i = 0 or 1; **D0**, **D1** are slots 0 and 1. **n**: the
  defender count (`0x519e78`), 1 or 2.
- **Decision local**: the wrapper's local variable (`0048aba0` `[esp+0x18]`,
  `0048c510` E−0x10) that the post-exchange decision reads: 0 = attacker held
  and the hex is still occupied, 1 = captured, 2 = relocate (V-melee M4).
- **Defender slot outcome** (the evidence writes DO[i], cells `0x519e40+4i`):
  0 stand, 1 retreat, 2 rout, 5 removed.
- **Attacker slot outcome** (the evidence writes AO, cell `0x519e48`): same
  values; seeded from the attacker's roster outcome code `+0xac`.
- **Defender firepower / attacker firepower** (DF[i] at `0x519e60+4i`, AF at
  `0x519e68`).
- **Broke flag** (`0x519e80+4i`): set for a defender whose pre-fire outcome was
  non-zero.
- **CR n**: case n of the combat-rule dispatcher `00492130`. CR 0x1c and CR 0x1d
  both recompute a unit's stat9 through `00467860` (the port's
  `refreshUnitMorale`); CR 0x18 is the history-stat change (`004685c0(unit, 9)`
  = −3, clamped to [−20, 15]).
- **F** and **H**: the two firepower formulas, `004654d0` (the forward formula)
  and `00465830` (the HandtoHand formula), as in the Stage 12 call-site matrix
  (`combat.md` "Stage 12: firepower cover context"). F's fourth argument and H's
  third argument enable the same scale-down block (×0.1 for a Range > 1 shooter,
  ×1/3 for class 1 or 2); this spec calls it the **scale-down flag**. F's sixth
  argument is the cover mode (0 or 1); H uses mode 1.

## The port today (what is wrong)

`resolveAttack` (`engine/src/rules/combat.cpp:1496-2265`) runs one body for all
four wrappers. For melee (`kMelee`, `kRearAttack`) it differs from the original
as follows (V-melee M1–M6 "Port today", lane A Q-A6):

| Original | Port today |
|---|---|
| `00463840` returns 1 (rear) **or 2 (surprise)**; both run `0048c510` | `checkRearAttack` (`:224`) models only 1 |
| `0048aba0`: defenders fire first; `0048c510`: attacker fires first | attacker fires first in both (`:1711`) |
| every defender fires; F mode 0 with the scale-down flag | only `defenders[0]` fires back (`:1876`), with H |
| one attacker firepower against defender 0, split ×1.5/×0.5 over two defenders; `48b188` second-defender quirk | one firepower per defender (`:1713`) |
| pre-fire `00464330` per defender, scaling its fire and the attacker's severity on it | absent |
| attacker outcome = max(seed `+0xac`, `00464760`), at the wrapper's time, scaling the attacker's fire | `predictBreakOutcome` once before fire (`:1655`), feeding only the VP aggregate and CR 0x18 |
| `00463df0` only when the attacker held, then stat7 ← 1; attacker lifted; `00463f20` only for defenders still at 0 | `routCheck`+`retreatCheck` inside the forward loop, per defender, before return fire (`retreat.cpp:295`) |
| capture on an emptied hex, `00498990` relocation, exchange 2 only for a held Charge on an occupied hex | no capture, no melee relocation, `secondExchangeFires` inverted (`:1826`), "exchange 2" = two decrement re-rolls (`:2005`) |
| attacker supply −1 before morale; defenders −1 too | attacker −1 after morale (`:2036`); defenders none |
| CR 0x18 only on an exchange-2 attacker rout in `0048aba0` (`48c006`) | any `kMelee` whose early prediction is a rout (`:2163`) |

The ranged and short wrappers are untouched by this stage except where a shared
helper's signature changes (each such change is behaviour-neutral for them).

## Design overview

### One melee sequence in its own translation unit

Melee resolution moves out of `combat.cpp` (2267 lines; ledger S11-4) into
`engine/src/rules/melee_resolution.{h,cpp}`. `resolveAttack` keeps the shared
prologue (ladder, formation preparation, undo clear, dug-in clear, dispatch,
Charge price, defender-set fix-up, firepower snapshots) and the shared epilogue
(fired, moved, MP, Charge debit, firepower deltas, morale/VP aggregate, pending
removals). Between them it calls `resolveMeleeAttack(MeleeContext&)` for the two
melee dispatches and keeps its current body for the ranged and short ones.

The two wrappers are **one data-driven sequence**, not two copies:

```cpp
// 00463840's return value; also the combat log's "reason".
enum class MeleeDispatchReason { kOrdinary = 0, kRear = 1, kSurprise = 2 };

// What differs between 0048aba0 and 0048c510 (V-melee M2, lane A Q-A3/Q-A4).
struct MeleeWrapperSpec {
    bool defendersFireFirst;          // 0048aba0 true, 0048c510 false
    bool coverRearState;              // DAT_004ee810: 0 / 1 (48c65c)
    bool attackerScaleDownFlag;       // F arg 4 on the attacker's shot: 0 / 1
    bool secondDefenderReusesFirst;   // 48b188 fcomp quirk: 0048aba0 only
    bool routStoreReadsSlotQuirk;     // 48cd74: 0048c510 only
    bool historyRoutRuleInExchange2;  // CR 0x18 at 48c006: 0048aba0 only
};
```

The sequence is a short list of steps, each a function over a `MeleeContext`
(state, attacker, defender slots, slot outcomes, firepower slots, broke flags,
per-exchange casualty accumulators, wrapper spec, exchange number, tables, RNG,
options, result). The two volleys are two functions (`defendersVolley`,
`attackersVolley`); the spec decides their order. Exchange 2 reuses the same
steps with exchange-2 parameters (formula H, the ×1.25 cavalry term, its own
supply position).

### New and changed types

- `MeleeDispatchReason` (above). `checkRearAttack` becomes
  `classifyMeleeDispatch(state, attackerIdx, targetHex, unitTypes, weapons, mark)`
  returning it, with the marking side effect unchanged (test before mark). The
  ranged path keeps using `reason == kRear` as its rear flag this stage
  ("Not in this stage").
- `FirePowerContext::isReturnFire` is split into `formula` (`kForward` = F,
  `kHandToHand` = H) and `scaleDownFlag` (bool). Today's single bool mixes the
  two: it selects H **and** turns the scale-down flag on. Every existing caller
  passes the equivalent pair (neutral, T3). The melee sequence then sets both
  explicitly per shot from the tables below.
- `attackSeverity` gains the victim's slot outcome (`00462700`'s fourth
  argument; ×1.25 for 1, ×1.5 for 2). Its bool `preparedCoverEligible` and the
  new int travel as a small `SeverityInputs` struct. Ranged callers pass 0
  (their own pre-fire outcomes are "Not in this stage").
- `kLiftedHexId = -1`: the hex a lifted unit carries (`004974c0` writes
  `+0x8c/+0x90/+0x94` = −1). `terrainEffectSum` and `attackNumberCore` read it as
  the original's cell −1 (B7). A unit never leaves `resolveAttack` lifted.
- `AttackResult` gains: `meleeReason`, `defenderPreFireOutcome[2]` (−1 for an
  empty slot), `attackerSlotOutcome` (final attacker slot outcome),
  `captured`, `attackerFinalHexId`, `exchanges` (1 or 2), `defenderSupplyCost`.
  `rearAttack` stays (it equals `meleeReason == kRear` for melee).
- `resolveMoraleOutcome` is split into its two halves: the check
  (`moraleCheck`, unchanged) and `resolveDefenderSlotOutcome(state, idx,
  slotOutcome, …)`, which collapses a rout, runs the `00498be0` resolver for any
  non-zero outcome and returns the updated slot outcome (5 when trapped).
  `resolveMoraleOutcome` becomes the composition, so the ranged and short
  wrappers keep calling it unchanged.
- `chooseAttackerRelocation` / `relocateBrokenAttacker` take the attacker hex
  at setup (`g_ComboAttackerHex`, `0x519e74`) explicitly instead of reading the
  unit's live hex, take the attacker **slot outcome** (an int, so values other
  than 0/1/2 run neither tail), and work for a lifted attacker (B9).

### Neutral commits versus behaviour commits

Behaviour-neutral commits (grinds byte-identical, or identical apart from new
added lines): **T2** (log and grind fields, the `--grind-charge` option, new
runs), **T3** (extraction into `melee_resolution.{h,cpp}`, the
`FirePowerContext` split, the `resolveMoraleOutcome` split, the relocation
signature, the `retreat.h` split), and the **head commit of T5** (`00464330` as
a pure function plus its diagnostics in the log). Every other commit changes
behaviour and carries written grind predictions.

## B1. Dispatch `00463840` and the notices

**Original (PINNED 2; V-melee M1, lane A Q-A1 e).** `0048aba0` calls
`00463840(firstOccupant, attackerHex, targetHex, mark = 1, attacker)` at
`48ac87`; any non-zero result runs `0048c510` with the same arguments (`48ac97`)
and returns. `00463840`:

1. `dir` = `00434230(targetHex, attackerHex)`; the opposite side is `(dir+3) mod 6`.
2. If the first occupant's "attacked from" byte `+0xa4[opposite]` is set, the
   result will be **1** (rear). This test runs **before** the marking.
3. If mark ≠ 0 and the attacker's weapon range class ≤ 1, every occupant gets
   `+0xa4[dir]` ← 1.
4. Result 1 if step 2 hit. Otherwise **2** (surprise) when the first occupant
   has formation `+0xb0 == 0`, outcome code `+0xac == 0` and unit class in
   {1, 2, 7, 8, 9, 10}. Otherwise **0**.

`0048c510` sets `DAT_004ee810` ← 1 (the attack-wide rear state the cover term
reads) and calls CR 3, whose handler `00495a90` is a stub (no question is asked).

**The dispatch unit is the target cell's first occupant** (`48ac73` reads
`[hexrec+0]`), read **before** CR 1 sorts the defender slots. With two units it
can differ from slot 0: in 2FRED1 hex 1411 the cell lists A MD Arty (class 7,
formation 1) first and 7th MA Reg (class 1, formation 0) second, so the
dispatch is ordinary (0) while the Stack sort puts the infantry in slot 0. The
port's `checkRearAttack` already reads `unitsAt(hex)[0]` before
`fixupDefenderSet`; T3 must keep that order and T4 tests the case.

**Notices (reconciled notes Q2, ADJ; Stage 15 T1 pins Q1 tail).** Ids per
ladder: result 1 → body 20 in both ladders (title 382 "NOTICE"); result 2 →
title 385 "SURPRISE ATTACK !!!" with body 21 always in the ranged ladder
(`00490430`, call `490817`), and in the melee ladder body 48 when that
occupant's weapon Range > 1, else 21 (the table is also in `re/notes/orders.md`). In the tail of the melee ladder `00491260`,
**only when the final code is 0** (so never after a flank-probe WARNING, code
−1), after the Specialist target picker (`0x68`) and before the
no-ammunition notice (strings 49/26), the ladder loops over the target
occupants in stack order calling `00463840(occ, DAT_004f9ed4, target, 0,
attacker)` — `DAT_004f9ed4` is the **attack-from hex** (`path[n−2]`, the
approach hex of a move-and-attack), not the attacker's current hex — and stops
at the first non-zero (call at `4915be`): 1 → box
`00483e50(0x66, 3, 0, "NOTICE" (id 382), id 20)`; 2 → title "SURPRISE ATTACK !!!"
(id 385) with body id 48 ("We have caught them limbered up!…") when that
occupant's weapon range class > 1, else id 21. The notice can come from the
second occupant even though the wrapper choice uses the first.

**Port design.**
- `classifyMeleeDispatch` returns the reason; `resolveAttack` maps reason 1 or
  2 to `CombatDispatch::kRearAttack` (the `0048c510` wrapper id, whose clip
  order `buildRearAttack` already ports), 0 to `kMelee`. `result.meleeReason`
  keeps the distinction for the log.
- The notice: one rules predicate `meleeLadderNotice(state, attackerIdx,
  fromHexId, targetHex, …) → optional<NoticeId>` evaluated with mark = 0, in
  occupant order, with `fromHexId` = `AttackPlan::fromHexId` (the port's
  `DAT_004f9ed4`). The shell evaluates it in
  `BattleScreenInput::issueAttackOrderWithChoice`
  (`shell/screens/battle_screen_attack.cpp`) once the plan's code is 0 — that
  is after the Charge consent (which runs inside the ladder's rung 6), after the
  Specialist picker (`resolveOrDeferStackChoice`), and never on the path that
  showed the flank WARNING — and queues it with the existing `NoticeBox`
  immediately before `finalizeAttack`. The AI driver's attack path calls the
  same predicate.
- AI attacks: T4 pins `00483e50`'s audience argument 3 from bytes; if it
  cannot, the notice is shown to the human during an AI attack (owner ruling
  6; engineering decision 17).
- Ranged ladder notice (owner ruling 5): the same predicate, called by the
  ranged eligibility path's success branch with result 2 mapped to id 21
  always; on the ranged path the writer of `DAT_004f9ed4` was not checked by T1
  (reconciled notes Q2), so T4 pins which hex the ranged call passes (the
  attacker's own hex is the expected answer, since a ranged unit does not move
  to attack).

## B2. Exchange-1 setup

**Original (PINNED 2; V-melee "Slot layout", lane A "Slot layout").** CR 1
seeds each defender slot outcome and the attacker slot outcome from the units'
`+0xac`, zeroes the per-exchange casualty accumulators, the firepower slots and
the broke flags, and records the target hex (`0x519e70`) and attacker hex
(`0x519e74`). Defender slot order: the Stack-2 occupant goes to slot 1 when the
hex holds two (the port's `fixupDefenderSet` already does this); a class-3
(Specialist) attacker collapses the target to one defender (also ported). The
second-attacker slot A1 (`0x519e3c`) exists only when `[0x4f9ee4]` — the
defending side's Yes to the last ranged attack's counterfire question (modal
`0x6b`) — is still 1 and the attacker's hex holds two units, which can include
the current melee itself (reconciled notes Q1, Q9). The port has no
counter-battery state, so it does not model A1: its outcome cell `0x519e4c` is
read as 0 everywhere (port bound, per ruling 3).

**Port design.** `MeleeContext` holds these slots. The attacker slot outcome is
seeded from `attacker.outcomeCode`, the defender slots from each defender's
`outcomeCode` (they are overwritten by `00464330` before use).

## B3. Exchange-1 order of events

**Original (PINNED 2; V-melee M2, lane A Q-A2/Q-A4/Q-A6; firepower arguments
also in the Stage 12 matrix).** The two tables give every rule-relevant step in
address order. "Port step" names the port function each maps to. History
calls (`00467c80`), clips (`00403650`), the map marker `004b7ec0` (writes a hex
display field; no RNG, no unit state) and the UI calls are omitted.

**`0048aba0` (ordinary):**

| # | Step (address) | Port step |
|---|---|---|
| 1 | defender firepower DF[i] = F(D[i], A0, scale-down 1, RNG on, mode 0), every defender (`48adc4`) | `attackFirePowerTotal`, formula F, `scaleDownFlag` true, mode 0, cover rear state 0 |
| 2 | CR 0x1d: stat9 refresh for every unbroken defender (`48ade4`) | `refreshUnitMorale` |
| 3 | DO[i] = `00464330(D[i], A0, 1)` (`48ae09`) | `predictDefenderPreFire` (B4) |
| 4 | defenders' volley, i = 0..n−1: amount = DF[i] × (0.25 if DO[i] = 1, 1/6 if 2); severity `00462700(A0, D[i], amount, slot [0x519e48+4i], 1, 0)`; `00462a60(A0, …, leader flag, …, &acc)`; hot-lead `004674e0`/`00467640` on A0 (`48ae31..48af5e`) | `attackSeverity` with victim outcome = attacker slot outcome for i = 0, 0 for i = 1; `applyCasualtySeverity`; `applyHotLeadStatDamage(A0)` |
| 5 | CR 0x1c on A0 (`48af98`) | `refreshUnitMorale(A0)` |
| 6 | per defender: terrain pair `00466870` (health) then `00466730` (org), kind 3, supply −1 if > 0, broke flag ← 1 if DO ≠ 0 (`48afaf..48b001`) | `applyTerrainStatDamage(D, kDefend)`, supply |
| 7 | if some DO = 0: attacker slot outcome ← max(itself, `00464760(A0, D0)`) (`48b014..48b039`) | `predictBreakOutcome` (B5) |
| 8 | AF = F(A0, D0, scale-down 0, RNG on, mode 1) (`48b053`); ×0.5 if every defender broke, ×0.25 if attacker outcome 1, ×1/6 if 2 | formula F, mode 1, cover rear state 0 |
| 9 | attacker's volley, i = 0..n−1: n = 1: amount = AF; n = 2: D0 round(AF×1.5), D1 round(AF×0.5); severity `00462700(D[i], A0, amount, DO[i], 0, 0)` **but for i = 1 the result is discarded (`48b188 fcomp`) and D1 is charged D0's fraction**; `00462a60(D[i], …, 99999, …)`; hot-lead on D[i] (`48b0ff..48b267`) | `attackSeverity` (victim outcome DO[i]); quirk per `secondDefenderReusesFirst` |
| 10 | CR 0x1c on every defender (`48b2ae`) | `refreshUnitMorale` |
| 11 | attacker terrain pair `00466870` (health) then `00466730` (org), kind 4, attacker supply −1 if > 0 (`48b2c6..48b2fe`) | `applyTerrainStatDamage(A0, kAttack)`, supply |
| 12 | post-volley rout check (B6) | |
| 13 | attacker outcome consequences (B8), lift (B7), defender resolution (B7), gate (B10) | |

**`0048c510` (rear or surprise):**

| # | Step (address) | Port step |
|---|---|---|
| 1 | `DAT_004ee810` ← 1 (`48c65c`), CR 3 stub | cover rear state 1 for the whole attack |
| 2 | CR 0x1d on unbroken defenders (`48c717`) | `refreshUnitMorale` |
| 3 | DO[i] = `00464330(D[i], A0, 1)` (`48c73c`); broke flags | B4 |
| 4 | if some DO = 0: attacker outcome ratchet (`48c78e`/`48c7ab`) — **before any fire** | B5 |
| 5 | AF = F(A0, D0, scale-down 1, RNG on, mode 1) (`48c7cd`); same three scalings | |
| 6 | attacker's volley first (`48c879..48c9ce`): same split; **both** defenders' severities stored (no fcomp quirk) | |
| 7 | CR 0x1c on every defender (`48ca15`) | |
| 8 | attacker terrain rolls, attacker supply −1 (`48ca2d..48ca65`) | |
| 9 | DF[i] = F(D[i], A0, scale-down 1, RNG on, mode 0) (`48ca8c`), **from reduced strength** | |
| 10 | defenders' volley (`48cab4..48cbe1`): as `0048aba0` step 4 | |
| 11 | CR 0x1c on A0 (`48cc16`) | |
| 12 | per defender: terrain rolls, supply −1, broke flags re-set (`48cc32..48cc7f`) | |
| 13 | post-volley rout check (B6); attacker outcome consequences with the `48cd74` quirk (B8); lift; defender resolution; gate | |

**Leader-roll gating (PINNED 1, V-melee M2 step 7).** In the defenders'
volley the leader argument starts at 0 and becomes 1 after the attacker's leader
is hit, so later shots in the same volley roll no leader casualty; the
attacker's volley always passes 99999. The port's `applyCasualtySeverity`
argument `arrivalHexOrSentinel` already has these semantics (0 or 99999 roll).

**Port design.**
- `defendersVolley` and `attackersVolley` each loop over the slots in order and
  apply severity, casualties, the leader-roll gate and hot-lead exactly as the
  rows say. The wrapper spec picks the order and the timing of the attacker
  ratchet (step 7 versus step 4).
- **Every defender fires.** The single "primary defender" return shot goes.
- **Formula switch.** Exchange-1 defender shots move from H to F mode 0 with the
  scale-down flag. This is the Stage 12 matrix's documented "first
  original melee/rear F-mode-0 defender shots … remain a separate sequencing
  gap", now closed. H stays for exchange 2 (B11).
- **The attacker's shot is computed once against D0** and split; the scaled
  amounts are fed to `attackSeverity` for each defender.
- **Victim-outcome multiplier.** With pre-fire outcomes ported, `00462700`'s
  ×1.25 / ×1.5 for a victim slot outcome of 1 / 2 (`4629e6..462a00`) is live in
  melee (it was dormant while slots only held `+0xac`; `combat.md` "Stage 6 Task
  15 Batch C"). Capture-confirmed: a5's defender loss is exact only with ×1.25
  for its pre-fire outcome 1 (oracle-fit F2).
- **Supply.** The attacker's −1 and each defender's −1 sit at the rows above
  (melee half of #50). `AttackResult::supplyCost` stays the attacker's; the new
  `defenderSupplyCost` is logged.
- Rounding of each scaled amount (DF × 0.25, AF × 0.5 and so on, before
  `00462700`): **T-pin** (which multiplications are followed by `00475250`).
- Whether either volley loop skips a slot whose unit has 0 men: **T-pin**
  (neither write-up lists a skip). Until pinned, the port keeps its existing
  convention that a unit at 0 men is destroyed and evicted, but it still draws
  that slot's firepower roll, so the draw count follows the bytes.
- The leader roll's rear-attack bonus argument: **T-pin** (`00462a60`'s fifth
  argument is a literal 0 at every melee site; whether `00462b80`'s rear input
  is that argument decides whether the port's current +0.05 on rear melee
  stays). The port follows the pin.

## B4. Defender pre-fire predictor `00464330`

**Original (SINGLE: V-melee M3 "for completeness"; lane A and the Stage 12
notes confirm the call sites and the directed operands, not the thresholds).**
`00464330(U, O, F)`:

1. U's stat8 `+0x78` ≤ 1, stat7 `+0x74` ≤ 1 or stat9 `+0x7c` ≤ 1 → 2.
2. Modifiers (later assignments win): class(U) 5 → retreat +0.1, rout +0.1;
   class 3 or 6 → +0.2/+0.2; class 7 → 0/−0.1; class 9 or 10 → −0.1/−0.2;
   class(O) 3 and class(U) ∉ {4, 2, 3, 6} → −1.0/−0.9; O's weapon range class
   ≤ 1 and class(U) 4 → 0/+1.0.
3. Retreat threshold 1.2 + modifier, rout threshold 0.9 + modifier; F ≠ 0 and
   Charge (`DAT_004ee808`) → both +0.05; U's `+0xac` ≠ 2 and U's supply ≤ 0 →
   both +0.05.
4. r = `00464f70(U, O.hex, U.hex, 3, 0)` (the port's attack number).
5. r ≥ retreat threshold → 0. Otherwise the support ratios — O firing at U in
   mode 1 over U's hex firing at U in mode 0 (> 0.5), O's strength over U's hex
   strength (> 0.75), x87 "strictly greater and ordered" — decide: r < rout
   threshold and a ratio fails → 2; otherwise a ratio fails → 1; else 0. No RNG.

**Port design.** `predictDefenderPreFire(state, unitIdx, opponentIdx, charge,
…, coverRearState)`. It shares two helpers with `retreatCheck` (same class
modifier table, same directed ratio pair): the threshold table becomes one
helper parameterised by base constants and the two extra conjuncts, and the
support-ratio pair becomes one helper used by `retreatCheck`, `predictBreakOutcome`
(with its own direction) and this function — which pays ledger S8-7 (third
caller). It reads `outcomeCode` for the `+0xac ≠ 2` conjunct. Added as a pure
function with tests in T5's neutral head commit, so the log shows its value
before behaviour changes.

## B5. Attacker slot outcome

**Original (PINNED 2; V-melee M3, lane A Q-A2).** Seed: the attacker's
`+0xac` at setup. Only change during exchange 1: if some defender's pre-fire
outcome is 0, the outcome becomes max(itself, `00464760(A0, D0)`) (the
original calls `00464760` twice and keeps the larger; it draws no RNG, so the
two calls agree). Timing: after the defenders' volley, the attacker's CR 0x1c
and its hot-lead damage in `0048aba0`; before any fire in `0048c510`. It scales
the attacker's fire (B3) and gates the post-volley rout check (B6) and the
decision (B10). The defenders' volley in `0048c510` passes it to `00462700` as
the attacker's victim outcome (×1.25 / ×1.5 on the attacker's own losses).

**Port design.** `predictBreakOutcome` already ports `00464760`'s body (V-melee
M3 confirms the defender-hex reading of `00465420`'s argument, disagreement 1
with lane A). The sequence calls it at the wrapper's point with the
`coverRearState` of the wrapper and stores the ratchet in the context. The
early call at `combat.cpp:1655` goes.

## B6. Post-volley rout check `00463df0` and the stat7 store

**Original (PINNED 2 for the stat7 sites: lane A Q-A5 four sites, lane B Q-B2
agrees on the rule; V-melee M2 step 16 / exchange-1 step 14).** Only when the
attacker slot outcome is 0, for **every** defender (exchange 1: no broke-flag
skip): `00463df0(D[i], A0)` non-zero → DO[i] ← 2, stat7 `+0x74` ← 1, then
`004671a0(D, 0, 6)`. No store on `00463f20` routs, pre-fire routs or the
attacker.

**Port design.** A `postVolleyRoutPass` step calls `routCheck` per defender
when the attacker slot outcome is 0; on kRout it sets the slot to 2 and
`stat7 = 1` (melee half of #52). `004671a0(D, 0, 6)` rolls the H-Defend
magnitude through `00466cf0` (decompiled body: kind ≠ 5 → round(N) then
`00466cf0(unit, N, 0)`, stat8 decremented, floor 1; reconciled notes Q12 record
which stat kind 6 rolls as not established). **T-pin:** `004671a0` kind 6 and
`00466cf0` from bytes (which stat, which TERRFX column, draw count and
probability). If pinned, it is ported here through
the existing stat-damage helpers; if not, it is a port bound with a new issue
and the step draws nothing.

## B7. Lift, cell −1 and defender resolution

**Original (PINNED 2: V-melee M2 steps 18–19, lane A Q-A2 "Lift", lane B Q-B1 a;
cell −1 values PINNED by V-ranged V4, lane B conditional).** After the
attacker outcome block, the wrapper lifts the attacker with `004974c0`: its
`+0x8c/+0x90/+0x94` become −1 and its old cell is rebuilt without it; the
attacker hex in `0x519e74` is unchanged. Then, per defender in slot order:
DO = 0 → DO ← `00463f20(D, A0)`; DO = 2 → formation 0, `+0xac` ← 2; DO ≠ 0 →
`00498be0(D, 0, 1)` (may make DO 5); DO = 2 → `00497760(D, 0)`. Each defender is
resolved before the next is checked.

`00463f20` with the attacker lifted reads cell −1 for the attacker's hex: in
`00464f70` the elevation term is elevation(cell −1) − elevation(defender hex)
and the morale terrain term is the terrain record of cell −1. Cell −1 is `.bss`
below the grid, written by nothing that a shipped scenario reaches (the only
overlapping writer is the `.MHX` loader's 500-byte text buffer, and every
shipped first line is 84–97 bytes), so it is all zero: elevation 0, u2 0,
terrain-mod index 0. A zero u2 skips the per-bit loop, the record stays the
all-zero template, and `.TMD` row 0 is overlaid. Ruling: treated as always zero
on shipped data.

The lifted attacker is also the **shooter** of `00463f20`'s direct term
(`004654d0(att, def, 0, 0, 0, 1)`, mode 1): its cover term reads the shooter's
terrain at cell −1, and for a class-5 shooter in formation 0 the cavalry block
reads the cell at (`+0x90`, `+0x94`) = (−1, −1), cell −101 (`0x6320f8..0x63219f`,
`465700..465724`). Reconciled notes Q15 pin cell −101 as zero on shipped data by
the same reference scan as cell −1 (its u2 and terrain-mod index are zero, so
`.TMD` row 0 is overlaid there too).

**Port design.**
- `liftAttacker(ctx)`: `state.moveUnit(attacker, kLiftedHexId)` (evicts it; the
  index then excludes it from occupancy). The setup attacker hex stays in the
  context and is passed wherever the original reads `0x519e74`.
- `terrainEffectSum(…, kLiftedHexId, field)` returns resolved with total = the
  `.TMD` row-0 value for that field (the existing overlay mapping: morale col 0,
  natural cover col 3, prepared col 4, …); `hexAt(kLiftedHexId)` already yields
  null, so elevation is 0. This one rule covers the morale term, the elevation
  term and the shooter cover term with no new parameter on `calcAttackNumber`
  (ledger S11-1).
- Cell −101 (cavalry block) is the same zero cell: the cavalry block of a
  lifted shooter reads `terrainEffectSum(…, kLiftedHexId, …)` like every other
  read of the lifted unit's terrain (Q15; bound: register-indexed grid writes
  were not exhaustively excluded by T1's scan).
- `resolveDefenders(ctx)`: per slot, `retreatCheck` only when the slot is 0
  (with the lifted attacker), then `resolveDefenderSlotOutcome` for a non-zero
  slot. A routed defender's `00497760` is the Stage 15 stand-in (port bound).
- Until T7 replaces it, T6 re-places the attacker on its setup hex right after
  the defender loop (the commonest `00498990` result), documented as an interim.

## B8. Attacker outcome consequences and the `48cd74` quirk

**Original (PINNED 2; V-melee M3 "what happens to the attacker", M5; lane A
Q-A2).** Before the lift, if the attacker slot outcome is non-zero the decision
local becomes 2. If it is 2: formation ← 0 and `+0xac` ← 2 in `0048aba0`
(`48b3e2`/`48b403`); in `0048c510` formation ← 0 (`48cd6d`) and `+0xac` ← the
cell `[0x519e48 + 4·edi]` with edi = the defender count (`48cd74`/`48cd95`):
- two defenders: `0x519e50`, the men defender 0 lost to this exchange's
  attacker volley (a positive count in practice);
- one defender: `0x519e4c`, A1's slot outcome: the stack mate's `+0xac` when
  setup seeded A1 for this melee (the counterfire flag still 1 and two units in
  the attacker's hex), otherwise whatever an earlier attack left (0 from
  program start); session history (reconciled notes Q9).
The slot outcome itself stays 2, so the relocation and its rout tail still run.
In every case the value survives unless the relocation's step 3 overwrites it
with 2. Effects of the surviving value: 0 — not routed for movement; 2 — routed;
5 — the attacker is **deleted** in the wrapper's tail (`48d1fa`/`48d20a`); any
other value — seeds the unit's next attack's slot outcome, which the ratchet
never lowers, so it is treated as broken in every later attack (not routed for
movement, no fire scaling since only 1 and 2 scale). Values 1 and "other" are
rally-proof until the next outcome-2 write, since rally clears only 2.

**Port design.**
- `applyAttackerOutcome(ctx)`: formation 0 and the outcome-code store, with the
  quirk value when `routStoreReadsSlotQuirk`: two defenders → defender slot 0's
  casualty accumulator for this exchange (the port's `menKilled` total for that
  unit in this exchange's attacker volley); one defender → 0 (port bound,
  ruling 3).
- Tail: attacker `outcomeCode == 5` → removed exactly as the original's
  `0046c670` does: evicted, `men = 0`, no casualty tally (no tally precedes this
  deletion in the bytes; **T-pin** for the reviewer to confirm nothing in
  `0046c670` tallies). It joins `removalsPendingThisAttack`'s leader-chain
  handling (ledger S15-D19 marks these four sites reachable once this lands).
- `outcomeCode` already saves as a plain int, and every consumer tests == 2 or
  == 0 as the original does (movement refusal, rally, the idle sweep), so odd
  values behave faithfully with no further change.

## B9. Relocation `00498990` for a lifted attacker

**Original (SINGLE for the steps: lane B Q-B1 b/c; V-melee and lane A confirm
the call sites and the tails).** With the attacker lifted:
1. Step 1: `004dca30(own hex, unit, 1)`. The attacker is not in the cell, so
   count 0 → only the terrain (Flee) test decides; count 1 = a stack-mate →
   side, stack pair, then terrain; count 1 = an enemy → refuse.
2. Step 2: the first of directions 0..5 from the attacker hex whose neighbour is
   adjacent to the defender hex and admitted.
3. Step 3: `+0xac` ← 2, slot ← 2 (no formation write), mode-0 search from the
   attacker hex away from the defender hex; result unchecked.
4. Re-place with `00497550` (no admission; rebuilds the new cell in roster
   order).
5. Slot 1 tail: string 29 notice, supply −2 (or to 0), `00494750`. Slot 2 tail:
   `00497760(att, 1)`. Other values: no tail.

Step 1 **can fail on shipped data** for melee attackers (lane B corpus model):
24 at-start melee units stand on `.TMD`-raised hexes with Flee 56–58 (e.g.
CROSS1 unit 1015 at hex 4127), FRED4 unit 2035 on a river hex (Flee −47), and
the MCDL2 stack 1008/1014 at hex 2519 (same stack tier).

**Port design.** `chooseAttackerRelocation(state, attackerIdx, attackerHex,
defenderHex, …)` with the attacker lifted needs no special case: `admits` sees
the cell without it. `relocateBrokenAttacker(state, attackerIdx, slotOutcome,
attackerHex, defenderHex, …)` runs steps 1–3, re-places with `moveUnit`, then
the tails by slot value (string 29 and supply −2 for 1; the `00497760`
stand-in for 2, with the Stage 15 facing-history clear). The step-3 −1 result
keeps the attacker on its setup hex (ledger S15-B1, now also reachable from
melee). The re-place appends to the port's hex list; the original rebuilds the
cell in roster order — **T-pin** whether any rule reads stack order there
(dispatch, slot order); if one does, re-place in roster order.

## B10. The post-exchange-1 decision

**Original (PINNED 2; V-melee M4, lane A Q-A1 d).** Identical in both wrappers:

| Attacker slot outcome | Target hex after the defender loop | Charge | Result |
|---|---|---|---|
| ≠ 0 | not examined | either | relocation `00498990(0)`; no capture, no exchange 2 |
| 0 | empty | either | **capture**: dug-in ← 0, `00497550(A0, target hex)`; no relocation, no exchange 2 |
| 0 | occupied | no | relocation `00498990(0)` |
| 0 | occupied | yes | `00497550(A0, attacker hex)` (re-place, no admission), then **exchange 2** |

"Empty" is the live cell count after every defender's resolution. Charge is
`param_4 == 3`, fixed at wrapper entry. The capture places the attacker without
any ownership or VP write (`00497550` writes only the hex fields and rebuilds
the cell; lane B Q-B1 b 4); the tail's `0040c920(target)` is the pattern.c fort
overlay refresh with no port counterpart (Stage 14 close-out).

**Port design.** `decideAfterExchange(ctx, allowExchange2)` implements the
table; the second gate (B11) calls it with `allowExchange2 = false`.
`result.captured` and `result.attackerFinalHexId` record the result. The old
`secondExchangeFires` and its two decrement re-rolls are deleted (only after
T2a's oracle replay exists; see "The Stage 8 W3 decrement package").

**T-pins for the T7 spec reviewer (from bytes, before code):**
- **Objective ownership at the advance.** Confirm that neither `00497550` nor
  anything the wrapper calls at the advance site (`48b5f8..48b687` /
  `48cf90..48d01f`) writes hex ownership or VP: the capture also issues history
  calls 0xc and, when the target cell's two dwords `+0x40`/`+0x44` (meaning not
  pinned) are non-zero, 0x13, and the tail calls `0040c920(target)`. If any of
  these turns out to touch ownership or VP (directly or through a callee), the
  advance must do the same through the port's existing ownership writer
  (`movement_flow.cpp`, the `state_ExecuteMoveOrder` counterpart) instead of a
  bare `moveUnit`. Until confirmed, engineering decision 10 is provisional.
- **A defender at 0 men and the capture test.** Confirm what the gate's cell
  count (`[cell+0x60]` at `48b5ea`/`48cf82`) sees for a defender whose men reached
  0 in this exchange: whether `00462a60` or anything before the gate removes a
  0-men unit from the cell (the notes say `00462a60` only subtracts men), and
  what `00463f20`/`00498be0` do with it. If the original keeps it in the cell,
  the port's capture test must count it (engineering decision 12 and port bound
  4 change accordingly).

## B11. Exchange 2

**Original (SINGLE: lane A Q-A3 and Q-A4; V-melee M4/M6 confirm only the entry
condition, the second gate, the absence of a third exchange and the CR 0x18
site).** Entered only from row 4 of the B10 table.

| Step | `0048aba0` | `0048c510` |
|---|---|---|
| re-place attacker on its own hex | `48b922` | `48d2c1` |
| defender firepower and prediction | H(def, att, 1, 1) for unflagged defenders (`48b94a`), CR 0x1d, `00464330` → slot (`48b994`) | CR 0x1d, `00464330` → slot (`48d2fc`) |
| all-broken flag | over unflagged defenders, after the return fire | over all slots, before fire |
| attacker ratchet | `00464760` (`48bba9`), after the return fire | `48d34a`, before fire |
| first volley | defenders → attacker | attacker → defenders |
| defender terrain rolls and supply −1 | `48bb75..48bb83`, unflagged | after the return fire (`48d881..48d88f`) |
| attacker firepower | H(att, D0, 0, 1) (`48bbe4`); ×1.25 for class 5 in formation 0; then ×0.5 / ×0.25 / ×1/6 | `48d385`, scale-down 1; same ×1.25 (`48d3bb`) |
| second volley | attacker → defenders | defenders → attacker, H(def, att, 1, 1) (`48d6a5`) |
| attacker supply −1 (the second) | after both volleys (`48bed2..48bee0`) | between the volleys (`48d673..48d681`) |
| rout check `00463df0` (attacker outcome 0, unflagged) | stat7 ← 1 (`48bf34`) | stat7 ← 1 (`48d8ef`) |
| attacker outcome block | formation 0, `+0xac` ← slot (= 2), **CR 0x18** (`48c006`) | formation 0, `+0xac` ← slot (`48d9ad`); no CR 0x18 |
| lift | `48c0c0` | `48da60` |
| defender resolution (unflagged) | `00463f20` (`48c0f0`), rout store, `00498be0` (`48c194`), `00497760` (`48c1a6`) | `48da90` … `48db47` |
| second gate | `48c1d3..48c2d7`: B10 without the Charge row | `48db75..48dc89` |
| tail | defender loop over all slots | defender loop **skips flagged defenders** (`48dd0a`) |

There is never a third exchange (both V-melee and lane A scanned for back-jumps).

**Port design.** `resolveMeleeAttack` runs the exchange-1 steps, then, when
`decideAfterExchange` says so, an exchange-2 pass built from the same step
functions with: formula H for every shot (scale-down flags as above), the ×1.25
cavalry term on the attacker's firepower, the "unflagged only" filters, the
wrapper's own supply and ratchet positions, and `allowExchange2 = false` at the
end. The exchange-2 rout sites are the four in #47 (`48c121`, `48dabc`,
`48bfcd`, `48d986`). Every row is re-derived by T8's spec reviewer before code
(the whole table is SINGLE), including: which defenders exchange 2's
`00464330` covers, whether the casualty accumulators reset between exchanges,
whether `0048c510`'s exchange-1 tail also skips flagged defenders, and the
exchange-2 clip calls (`video_QueueCombatClip`) if any.

## B12. CR 0x18

**Original (PINNED 2; V-melee M6, lane A Q-A3).** The only CR 0x18 in either
wrapper is `48c006`, in `0048aba0`'s exchange-2 attacker outcome block when the
exchange-2 ratchet produced 2: `historyStat += 004685c0(A0, 9)` (−3), clamped to
[−20, 15].

**Port design.** The site at `combat.cpp:2163` is deleted in T7 (with the other
attacker-outcome changes) and re-added inside exchange 2 in T8, behind
`historyRoutRuleInExchange2`.

## B13. Result, aggregate and presentation

- **Morale/VP aggregate (`00462190`).** The attacker's input becomes the final
  attacker slot outcome (replacing the "escalate-only" estimate,
  `combat.cpp:2199-2217`); the defenders' casualty-ratio inputs stay per real
  defender. How `00462190` weights slot values other than 0/1/2/5 (the quirk
  seed): **T-pin** for T7.
- **`attackerOutcomeKind`.** kRetreat when the final slot outcome is 1 and step 3
  did not run; kRout when it is 2 or step 3 ran; kSurrenderDestroy when its men
  reached 0; kNone otherwise (including slot 0 relocated by step 2 and the odd
  values). `attackerRetreatHexId` keeps its meaning; `attackerFinalHexId` is set
  for every melee.
- **Shell (`presentAttackResult`, `battle_screen.cpp:821`).** Reuses the Stage 15
  ranged-attacker presentation: the string-29 notice for kRetreat, the
  attacker's Retreat/Rout clip through `appendOutcome`, the map redraw from
  state for a moved attacker. The clip order for a surprise attack is
  `buildRearAttack` (the `0048c510` table). New: the B1 notice on the order's
  success path. No new modal type.

## The Stage 8 W3 decrement package, the oracle fit and the fixed roller

Sources: `re/notes/combat.md` "Stage 8 W3" (the package) and "Stage 16 T1 pins"
Q7 ("Oracle check"); the exact fit in `re/export/stage16-evidence/oracle-fit/`
(`INDEX.md`, `f2-table.md`, `dump-diffs.txt`), which governs where it differs
from the Stage 8 text. Labels below are the fit's (PINNED = bytes or exact
integer arithmetic on dump values).

### The package (byte-pinned)

Every stat decrement goes through `00466b80` (`rollStatDamage`): count the
successes of N trials at chance p (65 at Beginner, 50 at Intermediate, the
formula at Advanced); the stat drops by the count, floor 1.
- **Terrain pair**: `00466870` = **health** (stat8; H-Defend for kind 3,
  H-Attack for kind 4) **called first**, then `00466730` = **org** (stat7;
  O-Defend / O-Attack) (`48afb4/48afc1`, `48b2c6/48b2d6`). N = |round(column ×
  0.5)| plus the day-phase boost (0/4/2) when N > 0. (Amendment 2 corrects the
  first draft, which had the two labels swapped; the port's
  `applyTerrainStatDamage` also rolls org first, `combat.cpp:100`.)
- **Hot-lead pair**: `004674e0` health then `00467640` org. pct = 100s / (4 −
  (50 − 100s) × 0.06) for the shot's `00462700` fraction s; N_health = round(3 ×
  pct), N_org = round(1.5 × pct), plus the boost.
- **Found branch** (`00498be0`): `004671a0(D, 0, 5)` stat8 then `00467340(D, 0,
  5)` stat7, N = round((|v| + boost) × 0.5) with H-/O-Defend (Stage 15).

### The fixed roller (PINNED, oracle-fit F2)

`00466b80` calls **`srand(0)` at `466cb3` before its roll loop on every call**
(reached on every difficulty path), then draws N values from the MSVC LCG
(`seed·0x343fd + 0x269ec3`, returning `(seed >> 16) & 0x7fff`) and counts those
with `rand % 100 < p`. Every call therefore sees the same sequence (first values
mod 100: 38 19 38 37 55 97 65 85 50 12 53 0 42 81 …), and each decrement is a
fixed function **f(N, p)**. At p = 65: N = 0…30 → 0 1 2 3 4 5 5 5 5 6 7 8 9 10
10 11 12 13 13 13 13 13 13 14 15 16 17 17 18 19 19 (`rng0-table.txt`); f(N) = N
for N ≤ 5. The callers call `00466b80` even when N = 0. The port's
`rollStatDamage` instead draws N rolls from the injected gameplay `Rng`
(mt19937), a deviation recorded in `re/notes/rng.md`; owner ruling 7 replaces it.

### The present fit, and what the oracle shows

No parameter was ever tuned. Stage 8 W3 "fitted" the **exchange count**: it read
the melee gate as giving the captured attacks a2–a5 two exchanges, and checked
the observed deltas against two-exchange ceilings under a random-roll reading.
The port built the count in: exchange 1's decrements, then `secondExchangeFires`
(`combat.cpp:1826-1831`, `:2005-2015`) adds a second terrain pair and a second
hot-lead pair (reusing exchange 1's severities) on the primary defender and the
attacker, for every ordinary melee. Men, casualties and supply are applied once.

The exact fit (oracle-fit F1–F4) settles it: **one faithful `0048aba0` exchange
reproduces every stat7/stat8, men and supply value of a2–a5, attacker and
defender, exactly**, with the fixed roller, Beginner (p = 65, the only exact p)
and day phase on both turns (boost 0, the only exact pair). The two-exchange
sequence doubles every term and fails every row not pinned by the floor at 1.
The men losses (attacker 67/48/24/2, defender 81/75/53/31) are exact only in the
**defenders-first** order; "attacker first" (the port's order and `0048c510`'s)
mismatches all four. a5 needs `00462700`'s ×1.25 for victim outcome 1 (the
defender's pre-fire `00464330` result DO0 = 1, stored in the dump's combo
block): the victim-outcome multiplier is **capture-confirmed**. All four attacks
ran `0048aba0` (Hall's Bde was in formation 1 and no opposite attacked-from byte
was set); a2–a4 were ordinary melees (a Charge would have run exchange 2); a5's
order type is not established from the dumps (capture takes the same path).

Corrections to Stage 8: hex 6959 is **Grass + Abatis** by per-bit decomposition
(TRANSFX 524289 has Index 0; Stage 8 read its Graphic id 21 as a TERRFX id):
O-Defend 3, H-Defend 7, natural cover 1 — terrain N 2 (org) / 4 (health),
unchanged. The "a4 attacker exactly at its ceiling, 1 in 75" of amendment 1 was
the fixed roller (f(N) = N for small N), not chance.

Two inputs are inferred, not observed:
- **a3's start.** Between the a2 and a3 dumps lies a turn boundary. Hall's Bde
  must have gained +5 stat7 / +5 stat8 there, so a3 starts from **72/60, 896
  men** (the unique exact solution, `fit-a3-search.txt`), while its supply did
  not rise. +5/+5 = f(7) is what a Rest roll on O-Rest/H-Rest −7 would give (the
  resting Union units show the same); the mechanism for 2021 is **NOT
  ESTABLISHED**.
- **The stat9 at the fire instants** is not in the dumps; the port's
  `refreshUnitMorale` reproduces the dumped stat9 only within 1–2 points
  (`morale_check.py`). So the replay injects firepower rather than computing it.

**Effect on the port.** Deleting exchange 2 halves the port's melee stat
attrition exactly (each doubled term goes) and lands it on the oracle; with the
fixed roller every decrement becomes an exact, predictable value.

### Task T2a — the oracle fixture and replay (revised by amendment 2)

1. Re-derive the per-exchange decrement call sites from bytes in both wrappers
   (the oracle-fit call list for `0048aba0`; the `0048c510` rows by the same
   method), confirming the constants and the health-then-org order.
2. Commit a literal fixture extracted from the owner's dumps (standing owner
   permission: artifacts derived from his dumps may be committed): for a2–a5,
   every participant's fields the sequence reads (men, stat7–stat11, supply,
   formation, dug-in, hex, outcome code, leader, attacked-from bytes) before and
   after each attack, each dump's combo block (slot outcomes, men-lost
   accumulators, raw DF/AF), and a3's inferred start (2021 = 72/60/896, marked
   NOT ESTABLISHED in the fixture). The test runs on the HARDEE1 corpus map
   (`[corpus]`).
3. **Replay test, running the real roller (no solved roll script).** Inject only
   what depends on the original's unknown stream state: each defender's fire
   amount (the stored DF: 1015, 960, 398, 135), the attacker's fire amount (the
   stored AF: 2612, 2656, 2320, 2016; in the original AF's factor is fixed at
   1.18 by the reseed, see "Not in this stage"), and the leader rolls (no leader
   was hit in a2–a5). The injection is a test seam on the melee sequence (a
   firepower override per shot and a leader-roll stub), not a scripted `Rng`.
   Assert exactly, both sides, every attack: men, stat7/stat8 including the floor
   at 1 (a5 defender health), supply (including a5's found-branch −2), hexes (a5:
   defender 6959 → 6958, attacker 6859 → 6959), `+0xac` (0 throughout), the slot
   outcomes (a5 DO0 = 1, AO 0) and **every decrement call's N and result** (the
   oracle-fit table). If any assertion cannot be met by the faithful sequence,
   the task in hand stops and reports; nothing is tuned.
4. **When it can be green.** At T2a the test is written and tagged pending,
   together with a pure check that passes at once: f(N, 65) and the table's N
   values reproduce every observed delta. After T2b (fixed roller) the decrement
   helpers reproduce each row's per-call results in isolation (a unit test over
   the table's (N → decrement) pairs). The full replay needs the defenders-first
   order, `00464330`, the victim multiplier and the supply positions (T5), the
   found branch reached from a pre-fire 1 (T6) and the single exchange plus the
   capture (T7): it must be green in T7's commit that deletes
   `secondExchangeFires`, and T5 and T6 enable its sub-assertions for their
   parts (the per-call N log of exchange 1 from T5; a5's resolution from T6).
5. **T-pin (T2b, carried in T2a's notes): the +5/+5 at the turn boundary.**
   Which original mechanism gives a resting unit +5/+5 = f(7) at the turn
   boundary without resupply: the auto-Rest sweep (`004c00b0` via `004c0070`,
   `orders.md` §5d; port `sweepIdleUnitsForAutoRest`), whose resupply part has
   gates (tier, pool) that may withhold supply, or the settling pair. The port's
   sweep should give +f(7) = +5/+5 under the fixed roller if 2021 qualifies (full
   MP, active, on board); T2b checks this with the fixture and says whether the
   port also resupplies it (the dumps say no). Until pinned, a3 starts from the
   inferred state.

### The fixed roller (owner ruling 7) — task T2b

One implementation, `rules/stat_roller.{h,cpp}`: `int statRollSuccesses(int n,
int p)` counts the successes over the first n values of the MSVC LCG seeded 0
(a precomputed or lazily computed sequence; pure, no state, no `Rng`), and
`rollStatDamage(currentValue, n, p, mode)` applies it with the existing floor
and direction. Every caller uses it: the attack decrements (`applyTerrainStatDamage`,
`applyHotLeadStatDamage`, melee and ranged), the found branch
(`rollFoundBranchStats`), the Rest / Dig In / settle recovery in `orders.cpp`
(`statFieldRecovery`, then the existing `00466640` cap `applyRestDigInCap`), the formation fatigue (`kFormFatigue`), the
kind-6 roll when it lands (B6), and anything else that calls `rollStatDamage`.
No second copy, no per-caller variant. The `Rng&` parameter is removed from
`rollStatDamage` and from every call path where it then carries nothing
(`applyTerrainStatDamage`, `applyHotLeadStatDamage`, `RetreatRollInputs::rng`
if nothing else in the found branch draws, the orders.cpp rest/dig-in helpers).
`applyTerrainStatDamage` rolls health before org (the bytes' order; values do
not depend on it under the fixed roller). `re/notes/rng.md`'s deviation entry is
rewritten: the roller is now exact; what remains a deviation is the reseed's
effect on the rest of the CRT stream (port bound).

Prediction: deterministic. T2's per-decrement log (N, p, before, after) lets
the T2b author predict every stat value on every grind line exactly before
running; every changed line is attributed (stat values move everywhere; the
gameplay stream also shifts, because the old roller consumed `Rng` draws, so
firepower and leader rolls move too, which the prediction states as "stream
shift" per line).

### The two fire terms (owner ruling 8) — tasks T2c and T2d

Each is one derivation plus the dump fit today; the task's spec reviewer
re-derives it from bytes independently before code.
- **T2c — `00466190` reads stat9.** Firepower term1 at difficulty 0 is
  (stat9 + 210) × 0.01 (`+0x7c` read at `4661ae`), not stat8
  (`fireEstimateBaseTerm`, `combat.cpp:149`). At difficulty ≠ 0 the oracle-fit
  saw (leader `+0x68` + stat10 + stat11 + stat9) × 0.01 (not re-derived): the
  reviewer pins both arms and the task ports what is pinned (any arm left
  unpinned keeps today's term and becomes a bound). `fireEstimateBaseTerm` is
  shared with `fire_estimate.cpp` (the HUD estimate and the AI's
  `aiShouldCharge` terms), so this moves every attack (ranged included), the HUD
  numbers and possibly AI Charge decisions; its own commit, every grind line
  attributed.
- **T2d — `00466590`, the defenses-this-turn discount.** term5 = 1 − 0.25 ×
  min(`+0xcc`, 3) at difficulty 0 (`4665ed..4665fb`), where `+0xcc` counts the
  melee attacks the unit received this turn (2021: 0 → 1 → 2 → 3 across a2, a4,
  a5 within one turn; not moved by a1's artillery fire; cleared at the turn
  boundary). At difficulty ≠ 0 the oracle-fit saw −0.125 per defense when
  `004756e0(unit)` is non-zero (not re-derived; same pin-or-bound rule). New
  state: `BattleUnit::defensesThisTurn` (roster `+0xcc`). **T-pin (writers of
  `+0xcc` from bytes):** the tails increment it when `00461fd0(def, att)` returns
  non-zero (`0048aba0`/`0048c510` tails and their exchange-2 tails, `0048dee0`
  `48e599..`, `0048e740` `48f565..`; reconciled notes Q18), and the per-turn
  reset (expected in the turn-start reset `004c0970`, which also zeroes the
  attacked-from bytes): the reviewer pins what `00461fd0` tests (the dumps imply
  that a1's ranged fire did not count) and the reset site, and the port
  increments and resets at the same points. It feeds every F shot's term5 and
  the enemy-variant fire estimate (`fire_estimate.cpp`, which documents the
  missing `00466590` term). Save format: a new `defensesthisturn=` key; following
  the Stage 15 v2 precedent the format becomes **version 3**, and a version-1 or
  -2 file loads the field as 0 (a mid-turn old save loses the count: recorded).
  Own commit (state, save, term), before T5 so T5's diff is the sequence alone.

## Port bounds recorded this stage

Each becomes a ledger row at close-out (no new issue unless noted):

1. Every `00497760` call site in the melee wrappers (`48b598`, `48cf2f`,
   `48c1a6`, `48db47` for defenders; `498bc6` via `00498990` for the attacker):
   the unit stays on the chosen hex (ruling 2; #45).
2. The one-defender `48cd74` value is 0 (ruling 3); the second-attacker outcome
   cell `0x519e4c` reads 0 wherever the wrappers read it (the defenders' volley
   victim outcome for defender 1).
3. Step 3's −1 result keeps the attacker on its setup hex (S15-B1, now reachable
   from melee).
4. A unit reduced to 0 men is evicted at once (existing port convention); the
   original leaves it in the cell, so in the port such a defender counts as
   having left the hex for the capture test. Rare (needs a hit at the 0.5
   severity cap on a one-man unit); not chased.
5. The history calls (`00467c80`, codes 4–0x13), clips, `004b7ec0` markers,
   `0040c920`, `00403650` and `00494750` (S15-B4) are not ported.
6. If T-pins in B6 (kind 6) or B9 (stack order) fail, their fallbacks.
7. **The reseed's knock-on on the CRT stream** (owner ruling 7): in the original
   every `00466b80` call leaves the stream at `srand(0)` + N draws, so the next
   draw (the melee AF factor, fixed at 1.18 after a defender O-Defend N of 2; a
   leader roll; any draw after a Rest) is a fixed value; the port keeps drawing
   them from its own generator. The original also calls `00466b80` with N = 0,
   which in the port has no effect at all.
8. Any difficulty-≠0 arm of `00466190` / `00466590` that T2c / T2d cannot pin
   keeps today's term.
9. A version-1 or -2 save loaded mid-turn starts every unit's
   defenses-this-turn count at 0.

## Save-format impact

No new persistent state. The lift never outlives `resolveAttack` (every path
re-places the attacker; step 3's −1 keeps the hex), so `kLiftedHexId` never
reaches a save, and `validateSaveState`'s hex check stays as is. The odd
`outcomeCode` values from the quirk are already representable (`outcomecode=`
is a plain int, `save_file.cpp:162/191`, with no range check), and they must
round-trip: T7 adds a save/restore test with outcome code 37 and one with 1. The
"attacked from" bytes (`attackedfromdir=`) are already saved; surprise attacks
mark them exactly as rear attacks do. **T2d adds the one new persistent field**,
`BattleUnit::defensesThisTurn` (roster `+0xcc`, key `defensesthisturn=`): the
save format becomes version 3, following the Stage 15 version-2 precedent, and a
version-1 or -2 file loads the field as 0 (port bound 9). Ledger S9-2: all six
touch points (writer, reader, validator, restore, fixture, equality helper).

## AI impact

- **Planning code is left alone, but two of its inputs change.** `ai_planner.cpp`
  estimates melee with fire estimates (`aiShouldCharge`: `unitFireEstimate`,
  `hexFireEstimate`), not with `resolveAttack` or `predictBreakOutcome`, so
  nothing it computes assumed the old resolution. Those estimates share
  `fireEstimateBaseTerm` (`00466190`, T2c: stat9 instead of stat8), and the enemy
  variant gains `00466590`'s defenses discount (T2d), as in the original; AI
  Charge decisions can therefore change at T2c/T2d, and those grind lines are
  attributed there.
- **Execution.** AI attacks go through the same `resolveAttack`, so they get
  the new sequence, captures and relocations. T7 checks that the AI turn driver
  (`shell/screens/ai_turn_driver.cpp`) re-reads the attacker's hex after an
  attack instead of caching it (the Stage 15 ranged relocation already moves
  attackers, so this is expected to hold).
- **Charges** now get exchange 2 when the attacker held, which makes AI Charges
  stronger; the AI's decision rule is unchanged (faithful: the original AI uses
  the same rule against the same resolution).
- **Odd outcome codes.** The port's idle sweep requires outcome code 0
  (`orders.cpp:632`), as the original's AI selectors require `+0xac == 0`; a
  quirk-marked unit is skipped by both.
- **Notices** during AI attacks: B1.

## RNG draw order

The port's gameplay stream stands for the original's CRT `rand()`. **From T2b
on, no stat decrement draws from it**: the fixed roller (owner ruling 7) is a
pure function, so the hot-lead, terrain, found-branch, kind-6 and rest/dig-in
rolls below are listed for the original's order and the call order only. In the
original each of those calls reseeds the CRT stream to 0 and leaves it at
S[N], so the draw that follows (for example AF after the defenders' terrain
pair, factor 1.18 when that pair's org N is 2) is a fixed value; the port keeps
drawing those from its own stream (port bound). The clip calls `00403650` also
consume CRT draws in the original (`re/notes/rng.md`); the port has no clips in
its rules stream. "Leader roll" = `00462a60` → `00462b80` (one draw, a damage
draw on a hit, then the replacement chain's draws, Stage 15 Q9); "hot-lead" =
`004674e0` then `00467640`; "terrain" = `00466870` (health) then `00466730`
(org).

**Before the wrapper** (unchanged this stage): Charge consent, then
`prepareAttackFormation`'s reform draws.

**`0048aba0`, exchange 1:**
1. DF[i]: one draw per defender slot, in slot order (`00466490` inside F).
2. `00464330` per defender: none (PINNED 1).
3. Defenders' volley, per slot: leader roll on the attacker (only while the
   leader flag is 0), then hot-lead on the attacker.
4. Terrain on each defender, in slot order.
5. `00464760` twice: none (PINNED 2).
6. AF: one draw.
7. Attacker's volley, per slot: leader roll on D[i], hot-lead on D[i].
8. Terrain on the attacker.
9. If the attacker slot outcome is 0: `00463df0` per defender, none; on a rout,
   `004671a0(D, 0, 6)` → `00466cf0` draws (T-pin).
10. Defender resolution per slot: `00463f20` none (its F call has the RNG flag
    off); `00498be0` found branch: `004671a0(·, 0, 5)` then `00467340(·, 0, 5)`
    draws (Stage 15); `00497760` not reproduced (port bound).
11. `00498990`: none of its own.

**`0048c510`, exchange 1:** `00464330` (none), ratchet (none), AF (one draw),
attacker's volley (leader roll and hot-lead per slot), terrain on the attacker,
DF[i] (one draw per slot), defenders' volley (leader roll while the flag is 0,
hot-lead on the attacker), terrain per defender, then steps 9–11 as above.

**Exchange 2:** in the B11 table's order; each H call draws once if its RNG
argument is set (T-pin).

**Not pinned — T-pins for the implementing task's spec reviewer:**

| Id | Question | Task |
|---|---|---|
| R1 | CR 1 (`00495ea0`), CR 2 (`00496490`), CR 3, CR 0x1c/0x1d, `00490290`, `004aeff0` draw nothing | T5 |
| R2 | `00462700` draws nothing | T5 |
| R3 | The defenders' volley leader flag: exact reset and set points | T5 |
| R4 | Whether any volley or firepower loop skips a 0-men slot (exchange 1) | T5 |
| R5 | `004671a0` kind 6 / `00466cf0`: which stat, which column, and whether it is the same fixed roller | T6 |
| R6 | Which `00465830` argument gates its `00466490` draw (`465952`) | T8 |
| R7 | Exchange 2's internal order (the whole B11 table is SINGLE) | T8 |
| R8 | Hot-lead and terrain pair call order at the new call sites (no value effect under the fixed roller; kept for the call log) | T5 |
| R9 | The port's existing skip of the leader roll when 0 men die (`applyCasualtySeverity`, an "intentional deviation") versus `00462a60` always rolling | recorded, not changed |

## Verification design

**(a) Neutral first commit (T2).** `AttackResult` gets the fields of the design
overview, filled with what the port knows today: `meleeReason` (today 0 or 1,
plus a diagnostic `meleeReasonOriginal` computed by the full `00463840`
predicate before marking, so T4's predictions can be checked), the attacker's
current predictor value as `attackerSlotOutcome`, `captured` false,
`attackerFinalHexId`, `exchanges` (2 when today's decrement re-roll ran),
`defenderSupplyCost` 0. Pre-fire outcomes print `-` until T5's head commit
fills them. To keep every existing line byte-identical, the combat log writes a
separate line after each melee `ATK` line:

```
MELEE|t1h0|reason=0|reasonOriginal=2|preFire=d0:-,d1:-|ao=0|exch=1|captured=0|attHex=3108->3108|defSupply=0
```

and the grind prints one `GRIND-MELEE|i=…|…` line after each `GRIND|` line.
T2 also records every stat-decrement call of the attack, for every dispatch, in
`AttackResult::decrementLog` (unit, original function, kind, N, p, value before,
value after), printed as one `DEC|` line per call after the `ATK` (and
`GRIND-DEC|` in the grind); with the fixed roller this makes every stat
prediction exact. T2 also adds `--grind-charge` (sets `AttackOptions::charge`, `chargeRolls = 0`;
the grind's supply bypass covers the Charge supply rung), so exchange 2 can be
grinded.

**(b) Melee-heavy runs.** Today only two standard runs contain melee: the
2VICKS5 AI run (7 melee lines, 2 Charges) and — contrary to the brief — the
HARDEE1 grind (Vaughn's Bde 1015 against Hall's Bde 2021, both class 1, weapon
Range 0, formation 1: an ordinary melee, 3 attacks). The BULL1 grind is
`kShortNoReturn` (Specialist). T2 adds, chosen from a corpus scan of adjacent
pairs at start (`.UDT` fields 4, 5, 12, 13, 18, 19 joined with `UNITTYPE`
class and `WEAPON` Range):

| Run | Exercises |
|---|---|
| `--scenario KENNES1 --grind-unit 2012 --grind-attacker 1013 --grind-attacks 8 --grind-seed 1` | Drury's Bn (class 7, formation 0) attacked by an adjacent infantry brigade: **surprise**, `0048c510`, one defender |
| `--scenario KENNES1 --grind-unit 2013 --grind-attacker 1013 --grind-attacks 8 --grind-seed 1` | King's Bde (class 1, formation 0): surprise against infantry |
| `--scenario 2VICKS1 --grind-unit 2012 --grind-attacker 1016 --grind-attacks 8 --grind-seed 1` | hex 3201 holds battery 2009 (class 7, formation 0, listed first in the `.UDT`) and infantry 2012 (class 1, formation 0): **surprise with two defenders** whichever unit the cell lists first (×1.5/×0.5 split; the two-defender `48cd74` path if the attacker routs) |
| `--scenario 2FRED1 --grind-unit 2036 --grind-attacker 1010 --grind-attacks 8 --grind-seed 1` | hex 1411: first occupant A MD Arty (class 7, formation 1), slot 0 after the sort 7th MA Reg (class 1, formation 0): **ordinary** dispatch with two defenders — the dispatch unit differs from slot 0 (B1) |
| `--scenario 3VICKS3H --grind-unit 1001 --grind-attacker 2001 --grind-attacks 8 --grind-seed 1` | Moore's Bde in a two-unit hex, formation 1: ordinary wrapper with **two defenders** (the `48b188` quirk) |
| `--scenario ANTI5 --grind-unit 2010 --grind-attacker 1000 --grind-attacks 8 --grind-seed 1` | Hampton's CavBde (class 5, formation 0) attacking adjacent infantry: the lifted cavalry shooter (cell −101, zero) |
| the HARDEE1 and ANTI5 runs again with `--grind-charge` | exchange 2, including ×1.25 for class 5 formation 0 and CR 0x18 |
| AI runs `--end-turn 1 --ai-ticks 400`: 2VICKS2 `--side 1 --ai-side 0`, HARDEE2 `--side 1 --ai-side 0`, VICKS1 `--side 0 --ai-side 1`, SHILOH1 `--side 1 --ai-side 0`, MCDL1 `--side 0 --ai-side 1`, GETTY1 `--side 1 --ai-side 0` | 9 more melee lines and 4 more Charges in real play (measured at `05f5f1e` while drafting) |

Lifted-attacker step-1 failures (CROSS1 1015 at 4127, FRED4 2035, MCDL2
1008/1014) have no adjacent enemy at start and the grind teleports attackers, so
they are covered by corpus-fixture unit tests, not grinds. The grind's supply
bypass (supply 99) hides supply-order effects; unit tests cover the supply-1
cases. T2 records the new baseline (outputs at the T2 tip) under
`re/export/stage16-evidence/t2/` (gitignored evidence in the root checkout) with
`commands.txt` and an `INDEX.md`.

**(c) Predictions.** Before running any grind, each behaviour task writes the
expected change of every line it touches, from the logged inputs (reason,
pre-fire outcomes, attacker outcome, hex counts, and each `DEC|` call's N and
p), and after running attributes every changed line to a rule, including lines
that change only because the RNG stream moved. From T2b on, every stat value is
predicted exactly from its logged N and p (f(N, p)); only firepower, casualty
and leader values carry stream uncertainty. An unexplained difference blocks the
task.

**(c2) Existing tests that assert rolled stats or statistical bounds** (found by
grepping `engine/tests` for `rollStatDamage`, `applyTerrainStatDamage`,
`applyHotLeadStatDamage`, `statDamageSuccessProbability`, the rest/dig-in and
sweep entry points, and the seed-loop harnesses). T2b rewrites each as an exact
assertion against f(N, p), keeping its intent; the implementer re-greps and
accounts for every hit, including any not listed here.

| Test | Today | Rewrite |
|---|---|---|
| `attrition_test.cpp:56-79` (`rollStatDamage` floor, no ceiling, roll 99 never succeeds) | drive the roller with `FixedRng` values | exact: f(N, p) for chosen N and p (including N ≤ 5 → N, N = 6 → 5 at p 65, p 50 values), floor at 1, the `kAdd` direction |
| `attrition_test.cpp:80-120` (`statDamageSuccessProbability`) | p per difficulty | unchanged (p is not rolled) |
| `attrition_test.cpp:121-300` (`applyTerrainStatDamage` kinds, columns, ×0.5, boost; `applyHotLeadStatDamage` multipliers, zero severity) | `FixedRng(0)` forces every trial to succeed, asserting N | assert the exact decrement f(N, p) and, through the `DEC|`-style call record, N itself; health-before-org order |
| `attrition_test.cpp:376-580` (auto-rest and routed-rally sweeps, settle bonus with the `00466640` cap) | `FixedRng`-forced gains | exact gains f(N, p) then the cap |
| `attrition_test.cpp:581` ("melee's second exchange fires UNCONDITIONALLY", ≥ 2× terrain loss) | encodes the mis-fit | T2b: exact values; T7: one exchange for an ordinary melee, two for a held Charge on an occupied hex |
| `attrition_test.cpp:695` (no attacker hot-lead in `kShortNoReturn`/`kRangedMutual`) | qualitative | exact attacker stats unchanged by hot-lead |
| `retreat_search_test.cpp:879, :953, :979, :1017` (found-branch stat rolls, difficulty and boost threading) | forced or scripted rolls | exact f(N, p) for the found branch's two calls |
| `orders_test.cpp` rest / dig-in / formation-fatigue tests (`:356-640` and any other that asserts a rolled stat) | stat gains/losses via the injected `Rng` where asserted | exact values; drop the `Rng` argument where the signature loses it |
| `battle_screen_test.cpp:2542, :2612` (difficulty threaded into rest / dig-in) | gain under a forced roll | exact gain at p 65 / 50 |
| `attack_grind_test.cpp:292` (`[corpus]` BULL1 stat9 moves) and `:338` (`[corpus]` HARDEE1 Hall's Bde breaks within 10 attacks) | trajectory bounds under mt19937 rolls | T2b re-baselines both as exact trajectories at the T2b tip (the grind seed only drives firepower and leader rolls now); the HARDEE1 one keeps its "breaks in a handful" intent and is re-checked at T5, T6 and T7 — if it no longer breaks within the bound, the task reports with the trajectory rather than tuning |


**(d) Sensitivity mutants (each against the full suite; each must fail a named
test).**

| Task | Mutants |
|---|---|
| T2b | roller seeded 1 instead of 0; `<=` for `<` against p; one caller left on the old `Rng` roller; terrain order org-then-health in the call record; floor at 0 |
| T2c | term1 back to stat8; difficulty-≠0 arm swapped with difficulty 0 |
| T2d | `min(+0xcc, 3)` without the cap; counter not reset at the turn; counter incremented by ranged fire; save drops the field |
| T4 | surprise class set without 7; formation test `!= 1` instead of `== 0`; surprise checked before rear; mark before test; notice id 21 where 48 belongs; ranged ladder showing 48 |
| T5 | volley order swapped in one wrapper; ratchet at the other wrapper's time; split 1.0/1.0; fcomp quirk removed / applied to `0048c510`; only defender 0 fires; H kept for exchange-1 defender shots; victim-outcome multiplier dropped; defender supply −1 removed; attacker −1 after morale; pre-fire threshold 1.15 for 1.2; Charge +0.05 dropped |
| T6 | rout pass run when the attacker outcome is 1; stat7 store on a `00463f20` rout; `00463f20` run for a pre-fire 1; lift skipped (real hex read); zero cell read as unresolved |
| T7 | capture when the attacker outcome is 1; relocation skipped on an occupied ordinary melee; quirk stores 2; quirk 5 not deleted; step 1 admitting the lifted attacker by its own-occupant rule; supply −2 on outcome 2 |
| T8 | exchange 2 for a non-Charge; third exchange allowed; ×1.25 dropped; CR 0x18 in `0048c510`; second gate keeps the Charge row; second supply −1 removed |

**(e) Claims that rest on one derivation** (the task's spec reviewer
re-derives them from bytes before code): `00464330`'s internals (V-melee only;
T5); the two fire terms (`00466190`'s stat9 read and `00466590`'s defenses
discount with the `+0xcc` writers: one derivation plus the dump fit; T2c, T2d);
the fixed roller's sequence (pinned once from bytes and the oracle; T2b
re-checks `466cb3` and the LCG constants); the B11 exchange-2 table (lane A only; T8); `00498990`'s steps for a
lifted attacker and the corpus step-1 failures (lane B only; T7); the
`00497760` outcome-5 paths behind the quirk table (lane A, from Stage 15
evidence; T7); the notice ids and the `00491260` loop (V-melee only; T4); the
`48c510` exchange-2 tail's flagged-defender skip (lane A only; T8).

## Task table

Sequential; each task is cut from the integrated tip, one implementer, then a
spec review, then a quality review.

| Task | Content | Neutral? | Expected grind effect |
|---|---|---|---|
| T0 | Baseline at `05f5f1e` | — | done (`re/export/stage16-evidence/baseline/INDEX.md`) |
| T1 | Pins | — | done (four write-ups; reconciled notes Q1–Q18 on `stage16`) |
| T2 | Log and grind fields, `--grind-charge`, new runs and baseline | yes | existing lines byte-identical; new `MELEE`/`GRIND-MELEE` lines; new baseline |
| T2a | Decrement call-site re-derivation, committed oracle fixture, f(N) check, pending replay test (real roller, injected DF/AF/leader) | yes (tests only) | none |
| T2b | The fixed roller for every `00466b80` caller, `Rng` plumbing removed, terrain health-before-org, test rewrites (c2) | no | every stat value on every line (exactly predictable from `DEC|`); the gameplay stream shifts because the old roller drew from it, so firepower, casualties and leader rolls move on every line after the first decrement |
| T2c | `00466190` term1 reads stat9 (both difficulty arms as pinned) | no | every attack's firepower, ranged included; HUD fire estimates; possibly AI Charge decisions |
| T2d | `+0xcc` defenses-this-turn state (increment, reset, save v3) and `00466590` term5 | no | fire of any unit already assaulted this turn (second and later melee on the same defender: −25 % each, to −75 %); the enemy fire estimate |
| T3 | Extraction into `melee_resolution.{h,cpp}`; `FirePowerContext` split; `resolveMoraleOutcome` split; relocation signature; `retreat.h` split | yes | byte-identical |
| T4 | `00463840` surprise case and the notices | no | lines whose first occupant qualifies for surprise switch to `rearAttack` (the KENNES1 and 2VICKS1 grinds; 2FRED1 does not switch); no draw site is added or removed, but data-dependent draws (leader hits and their damage and replacement draws, stat-roll counts, found-branch rolls) can move once firepower changes |
| T5 | Exchange-1 fire sequence, `00464330`, attacker slot outcome, scalings, supply order | no (head commit neutral) | every melee line; later lines of the same run shift through the RNG stream |
| T6 | Post-volley rout pass with stat7, lift and cell −1, defender resolution | no | melee lines where a pre-fire outcome is non-zero, where the attacker outcome blocks `00463df0`, or where cell −1 moves a retreat check |
| T7 | Attacker outcome consequences, the quirk, relocation, capture, the decision gate | no | melee lines whose attacker outcome is non-zero (withdraw/rout, notice 29, supply −2), captures (2VICKS5 line 26 is the candidate), removal of the two old decrement re-rolls (each doubled decrement goes: melee stat7/stat8 loss halves exactly on both sides, matching the oracle), CR 0x18 removal; T2a replay green |
| T8 | Exchange 2 and CR 0x18 | no | Charge lines only (2VICKS5 lines 16 and 30, the new AI Charges, the `--grind-charge` runs) |
| T9 | Close-out | — | final runs at the tip |

**T2 — verification tooling (neutral).** Add the `AttackResult` fields with
today's values, the `MELEE` log line, the `GRIND-MELEE` line, `meleeReasonOriginal`
(the full `00463840` predicate evaluated before marking, diagnostic only),
`--grind-charge`, and the runs in (b). Record the T2 baseline with an index that
records each run's melee line count, reasons and Charges. Tests: the new log
line's format, `--grind-charge` reaching `resolveAttack` with the flag, and a
check that the existing `ATK`/`GRIND` lines are unchanged.

**T2a — oracle fixture and replay (tests and notes only).** As in "Task T2a —
the oracle fixture and replay", items 1–5. Output: the call-site table, the
committed fixture, the passing f(N) check and the pending replay test. Stop and
report if the f(N) check fails.

**T2b — the fixed roller (owner ruling 7).** As in "The fixed roller":
`rules/stat_roller.{h,cpp}`, every caller switched, dead `Rng` parameters
removed, the terrain pair's health-before-org order, the (c2) test rewrites,
`re/notes/rng.md` updated. The +5/+5 T-pin (T2a item 5) is answered here. After
T2b, T2a's per-call check over the oracle table passes. Prediction: exact per
stat value from T2's `DEC|` lines; full attribution.

**T2c — term1 reads stat9 (owner ruling 8a).** Reviewer re-derives `00466190`
first (both arms). One commit; every grind line attributed, ranged included.

**T2d — defenses this turn (owner ruling 8b).** Reviewer pins `+0xcc`'s writers
and reset and `00466590`'s arms first. Field, increment and reset at the
original's points, term5 in `firePowerCore` and the enemy fire estimate, save
format version 3 with a v1/v2 default of 0, save round-trip test.

Why this order: the fixed roller goes first because it makes every later
prediction exact and the replay needs it; it precedes every melee behaviour task
so T5–T8's diffs carry no roller noise. The two fire terms follow as separate
commits so their effect on ranged lines is attributed apart from the melee
rewrite; T2c before T2d because term5 multiplies term1. All three precede T3's
extraction only because they touch shared code (`firePowerCore`,
`rollStatDamage`) that T3 does not move; T3 could equally run first.

**T3 — extraction (neutral).** Create `melee_resolution.{h,cpp}` and move the
melee path of `resolveAttack` there as one function with today's behaviour;
introduce `MeleeContext` and `MeleeWrapperSpec` (unused flags allowed only if
the next task uses them). Split `FirePowerContext::isReturnFire` into `formula`
and `scaleDownFlag`; split `resolveMoraleOutcome`; give the relocation functions
an explicit attacker hex and an int slot outcome; move the retreat declarations
to `rules/retreat.h` (ledger S15-B7). `combat.cpp` must shrink. Grinds
byte-identical; full suite unchanged.

**T4 — dispatch and notices.** Replace `checkRearAttack` with
`classifyMeleeDispatch`; route reason 2 to the `0048c510` wrapper id (with its
cover rear state and its attacker scale-down flag, as reason 1 already has);
add `meleeLadderNotice` and the shell modal (plus the ranged call if ruled).
T-pin: `00483e50`'s audience 3. Tests: each class in and out of the surprise
set, formation 1, outcome code 2, rear precedence, test-before-mark, a two-unit
hex whose first occupant differs from slot 0 (2FRED1 shape), the notice from the
second occupant, the notice using the attack-from hex of a move-and-attack, no
notice after a flank WARNING, ids 20/21/48.

**T5 — exchange-1 fire.** Head commit (neutral): `predictDefenderPreFire`
(`00464330`) with the shared threshold and ratio helpers (S8-7), and its values in
the log. Body: the two volleys in each wrapper's order with the B3 tables (F for
every exchange-1 shot with explicit scale-down and cover flags, every defender
firing, one attacker firepower split ×1.5/×0.5, the `48b188` quirk), the pre-fire
scaling of each defender's fire, the attacker slot outcome (seed, gated ratchet,
wrapper timing) and its scaling of the attacker's fire, the victim-outcome
severity multiplier, the refresh and decrement positions, the attacker's and
defenders' supply −1 positions. Interims: the old per-defender morale call runs
after both volleys for every defender (replaced in T6); the old
`secondExchangeFires` gate and its two decrement re-rolls stay as they are
(deleted in T7), fed by defender 0's severity from the attacker's volley and the
attacker's severity from defender 0's shot. T-pins R1–R4, R8,
the rounding of scaled amounts, the leader-roll rear argument. Tests: literal
two-defender cases in both wrappers, draw-order tests with a scripted RNG, the
supply-1 attacker and defender cases.

**T6 — exchange-1 defender resolution.** The post-volley rout pass gated on
attacker outcome 0 with stat7 ← 1 and the kind-6 roll (T-pin R5); `liftAttacker`
and the zero-cell rule in `terrainEffectSum`; `retreatCheck` only for slot 0,
`resolveDefenderSlotOutcome` for every non-zero slot, defender by defender; the
interim re-place on the setup hex. Tests: a pre-fire 1 that
retreats although `retreatCheck` would stand; no `routCheck` when the attacker
outcome is 1; stat7 only on a `routCheck` rout; the cell −1 elevation and `.TMD`
row-0 morale term against a hand-computed attack number; the cavalry shooter.

**T7 — attacker outcome, relocation, capture and the gate (one unit).** The
attacker outcome block (formation, outcome store, the `48cd74` quirk with its
two-defender value and one-defender 0), the tail deletion on outcome 5, the
lifted-attacker relocation with its tails, the B10 decision with capture, the
interim for the Charge row (re-place and stop until T8), deletion of
`secondExchangeFires` and its decrement re-rolls, deletion of the old CR 0x18
site, the aggregate's attacker input, the result fields and the shell
presentation. T-pins: stack order on re-place, `0046c670` tallies, `00462190`'s
weights for odd values. Acceptance includes T2a's replay test green
(enabled here at the latest) in the same commit that deletes
`secondExchangeFires`, `attrition_test.cpp:581` rewritten to one exchange, and
the HARDEE1 `[corpus]` acceptance test still passing. T-pins: B10's two (advance
ownership, 0-men defender). Tests: each decision row in both wrappers; corpus
fixtures for CROSS1 1015, FRED4 2035 and the MCDL2 stack as lifted attackers;
the quirk's 0, 2, 5 and "other" values including a save round-trip and the next
attack's seed; the AI driver after a capture.

**T8 — exchange 2.** The B11 pass for Charges in both wrappers, the second gate,
CR 0x18 in `0048aba0` only, no third exchange. T-pins R6, R7 and the B11 list.
Tests: a held Charge on an occupied hex runs exchange 2 in each wrapper; an
ordinary melee never does; the second supply −1; ×1.25; CR 0x18 only on an
exchange-2 attacker rout in `0048aba0`; capture at the second gate.

**T9 — close-out.** Notes (`re/notes/combat.md` "Stage 16 close-out"), ledger
rows and re-measure, issue drafts ("Not in this stage" and any failed T-pin),
updates to #44 #46 #47 #50 #52, whole-stage spec audit, whole-stage quality
audit, final runs, PR.

## Wrong code comments, by task

`re/export/stage16-evidence/t1/notes/wrong-code-comments.md` lists 15 comments
(lines at `05f5f1e`) that the T1 pins contradict. Each is corrected, or deleted
with its code, by the task that touches that code; ranged-only statements that
stay are relabelled as port bounds with the "Not in this stage" item they belong
to.

| Comment | Task |
|---|---|
| `combat.cpp:1805-1828` (`secondExchangeFires`: `0x519e48` read as the defender's outcome; exchange 2 for every un-toggled attack) | T7 (deleted with the code) |
| `combat.h:1378-1384` (`AttackOptions::charge`: "defender still standing" skip) | T7 |
| `combat.cpp:1993-2004` (exchange 2 re-applies the decrements for every melee) | T7 (deleted with the code) |
| `combat.cpp:2017-2022` (attacker check described as the original's; melee attacker sites "no port pass") | T7 (melee half); the ranged half relabelled as a #53 bound |
| `combat.cpp:2073-2079` (`+0xac` ← 2 cited for `0048aba0` only) | T7 (add the `48cd95` store) |
| `combat.h:1264-1270` (`attackerOutcomeKind` only from `0048e740`) | T7 |
| `combat.cpp:2136-2147` (CR 0x18 "the SAME escalate-only predictor … reused") | T7 deletes the site; T8 writes the correct comment at `48c006`'s port |
| `combat.h:929-940` (`00464760`'s result never persisted; only 2 written) | T5 (AO's role) and T7 (the `48cd95` store) |
| `combat.cpp:1840-1848` (melee mutual fire via the reach gate, `defenders[0]` only) | T5 |
| `combat.cpp:2030-2035` (flat −1 "before the defender loop") | T5 (melee order); the ranged sentence rewritten as S15-B14 with Q11's wording |
| `presentation.cpp:65`, `presentation.h:28-34` (`0048c510` = rear only) | T4 |
| `combat.cpp:1833-1837` (return round in every wrapper but `0048dee0`) | T3 (the comment stays with the ranged path; relabelled: `0048e740` has no ordinary return round, a bound under "Not in this stage") |
| `combat.cpp:1897-1911` (`0048e740` "line 76" ordinary return shot) | T3 (same block; `48e9a3` is a dead store that draws one `rand()` per defender) |
| `combat.cpp:1940-1945` (hot-lead "absent from 0048e740's ordinary return round") | T3 (wording); the melee hot-lead positions move in T5 |
| `combat.cpp:1963-1969` (attacker's stat9 never read) | T3 (ranged statement corrected as a #53 bound); the melee refresh positions are T5's |

## Ledger obligations

| Row | This stage |
|---|---|
| S11-4 | `combat.cpp` shrinks (T3 moves melee out); re-measure at T9 |
| S11-1 | No new `calcAttackNumber` parameter (the lifted hex travels as the unit's hex) |
| S8-7 | Paid in T5: the third ratio caller shares one helper |
| S15-B7 | Paid in T3: `rules/retreat.h` |
| S15-D34 | Triggered by T3's touch of `resolveMoraleOutcome`: move the pending-removal list into the resolve call's context and pass the wrapper inputs explicitly |
| S15-B3 | Melee half paid in T5/T6 (all fire before every rout store); ranged half stays WATCH |
| S15-B16 | Its draw-order half is moot after T2b (the found-branch rolls no longer draw from the stream); the difficulty-2 +15 term stays WATCH |
| S15-B14 | Melee half paid in T5; ranged half stays WATCH (#50) |
| S15-B1 | Extended to melee (T7) |
| S15-D19 | The four melee attacker-slot `0046c670` sites become reachable (T7) |
| S15-D33 | `combat.h` include note: apply if T3 touches those includes |
| S15-Q7 | Charge spellings: unify if T8 touches them |
| S9-2 | T2d: save format version 3 for `defensesThisTurn`; all S9-2 touch points |

Implementer briefs quote every open row for the files they touch (ledger rule 1).

## Not in this stage

One line each; each is drafted as an issue at close-out unless an issue
already exists.

- New (owner ruling 7): the `00466b80` reseed's knock-on on the rest of the CRT
  stream (fixed AF factor 1.18 in melee, fixed draws after any decrement or
  Rest); port bound 7.
- New (seen in the fit): the firepower elevation factor `004664c0` ((|d|·d)·0.1
  + 1 for a Range ≤ 1 shooter) is still `term4 = 1.0`.
- New (seen in the fit): roster `+0xd4` (+2 per melee, +1 per ranged fight,
  never cleared) and `+0xd8` aggregate changes are unported (with #42).
- New (seen in the fit): the turn-boundary Rest withheld Hall's Bde's resupply
  while applying its stat recovery; the gate is not identified (T2b T-pin
  covers the stat part only).
- New (seen in the fit): `refreshUnitMorale` reproduces the dumped stat9 only
  within 1–2 points.

- The ranged wrapper `0048e740` has no ordinary return fire; attacker casualties
  come only from the #11 counter-battery duel. The port's `kRangedMutual`
  return round stays (Andy, ruling 4).
- #53: the ranged attacker's morale check opponent and gate.
- #50, ranged half: the flat −1 before the ranged and short wrappers' morale.
- #52, ranged half: stat7 ← 1 at `48f195`, `48f2be`, `48e3db`, with their kind-6
  rolls.
- #51: `0048dee0`'s lift and relocation.
- #45: `00497760`.
- #42: the `00467c80` history writer.
- New: the ranged and short wrappers' own `00464330` pre-fire outcomes (fire
  scaling and the `00462700` victim-outcome multiplier there).
- New: the ranged wrappers call `00463840` per defender inside their
  forward-fire loops (`0048dee0` `48e1ed`, `0048e740` `48ea9c`) and multiply that
  defender's forward fire ×1.5 for result 1 **or 2** (`48e1fa`/`48eaa9`;
  reconciled notes Q2); with mark = 1, `0048dee0` (Range 1) also sets the
  attacked-from bytes. The port calls `checkRearAttack` once per attack and has
  no surprise case there (owner ruling 5 keeps this out).
- New: `00463f20`'s `+0xac ≠ 2` supply conjunct (lane B `464107`) is still read as
  "true" by `calcAttackNumberThresholds` (`combat.cpp:1297`).
- New (seen in passing): `terrainEffectSum` returns unresolved for a hex whose
  u2 is 0, while `00414c40` still overlays that hex's `.TMD` row.
- Ranged-ladder notices 20/21, if Andy rules no.
- The melee ladder's no-ammunition success notice (strings 49/26, `491670..491753`),
  shown after the rear/surprise notice when a target occupant has supply ≤ 0.

## Risks and open questions

1. **Exchange 2 rests on one derivation.** Tried: V-melee confirmed only its
   entry, second gate and CR 0x18 site. Mitigation: T8's spec reviewer
   re-derives the whole table before code; T8 goes last so a wrong row cannot
   leak into exchange 1.
2. **`00464330` rests on one derivation**, and it now decides every melee's
   defender behaviour. Tried: V-melee walked it with a stack trace
   (`stack-464330.txt`); lane A did not. Mitigation: T5's reviewer re-derives it;
   its log values land in T5's head commit before any behaviour depends on them.
3. **Cell −1 and −101 rest on a reference scan** that did not exhaustively
   exclude register-indexed grid writes (reconciled notes Q15). Accepted as
   zero on shipped data per owner ruling 1.
4. **`004671a0` kind 6 (`00466cf0`)** is decompiled only. Plan: B6 T-pin with a
   no-draw fallback and an issue.
5. **Scope growth.** The ×1.25/×1.5 severity multiplier, the formula switch and
   defender supply are not named in the issues but follow from porting the
   wrappers in full (ruling 1). They change casualty sizes noticeably; the grind
   predictions must attribute them separately.
6. **Interim states.** T5 and T6 leave temporary behaviour (morale after both
   volleys; re-place on the setup hex) that T6 and T7 replace. Each interim is
   named in the code and the task notes so a reviewer does not take it as final.
7. **The fixed roller moves every stat trajectory in the game** (attacks,
   Rest, Dig In, settling, formation fatigue), so T2b's test and grind churn is
   large. Mitigation: the `DEC|` log makes every stat value exactly predictable;
   the (c2) list names every test to rewrite. The oracle fit (exact on all 16
   stat rows of a2–a5) is the evidence the roller is right.
8. **RNG drift makes grind diffs large.** From T2b on, every line after the first
   melee of a run can change. Mitigation: the log's per-attack fields let a
   reviewer separate "rule changed" from "stream moved"; the scripted-RNG unit
   tests pin the draw order directly.
9. **One wrong label in the evidence** (V-melee's `00490330` for a site inside
   `00490430`) suggests other labels may need checking. T4's reviewer confirms.

## Engineering decisions (recorded; the coordinator may overrule)

1. Melee moves to `rules/melee_resolution.{h,cpp}` as one sequence parameterised
   by `MeleeWrapperSpec`, not two functions.
2. `CombatDispatch::kRearAttack` keeps its name and now means "the `0048c510`
   wrapper" for rear and surprise; `AttackResult::meleeReason` distinguishes
   them. (Alternative: rename it `kRearOrSurprise`; more churn in presentation
   and tests for no behaviour.)
3. `FirePowerContext::isReturnFire` is split into `formula` and `scaleDownFlag`
   (T3, neutral) rather than adding a third flag.
4. The lifted attacker is modelled by really evicting it and giving it hex −1,
   with one zero-cell rule in `terrainEffectSum`/`attackNumberCore`, rather than
   passing a "lifted" parameter through `calcAttackNumber`.
5. The zero-cell rule also covers the lifted shooter's cover term (`.TMD` row 0
   col 3), extending ruling 1's cell −1 principle from `00464f70` to `004654d0`'s
   terrain read of the same cell.
6. The attacker slot outcome's **computation** lands in T5 (it scales fire and
   gates the ratchet's consumers); its **consequences**, the gate and the
   capture land together in T7, as Andy asked.
7. T6 and T7 are separate tasks (defender side, then attacker side) to keep each
   task reviewable; the gate is not split from the attacker outcome or the
   capture.
8. `00464330` lands as a pure function in T5's neutral head commit so the log
   shows pre-fire outcomes before they change anything.
9. A quirk value of 5 deletes the attacker with no casualty tally (as the bytes
   read), pending the `0046c670` T-pin.
10. **Provisional, T7 T-pin (B10).** A capture moves the attacker with
    `moveUnit` only: no VP or ownership change, as `00497550` reads; the T7
    reviewer confirms from bytes that the advance site's other calls (history
    0xc/0x13, `0040c920`) do not change ownership either.
11. The one-defender `48cd74` value and every other read of `0x519e4c` are 0
    (ruling 3's bound applied consistently).
12. **Provisional, T7 T-pin (B10).** The port keeps evicting a unit at 0 men
    (bound 4) rather than modelling a 0-men unit standing in its cell; the T7
    reviewer confirms from bytes what the gate's cell count sees for such a
    defender.
13. `00463f20`'s `+0xac ≠ 2` conjunct is not changed in `retreatCheck` this stage
    (ranged-visible; listed under "Not in this stage"), while `00464330` honours
    its own copy.
14. The ranged path's rear flag keeps meaning reason 1 only (its reading of
    reason 2 is "Not in this stage").
15. Grind runs use the KENNES1, 2VICKS1, 2FRED1, 3VICKS3H and ANTI5 pairs and six extra
    AI runs; lifted-attacker step-1 failures are unit tests, not grinds.
16. The surprise/rear notice is a rules predicate plus the existing `NoticeBox`,
    shown before resolution; no new modal kind.
17. If T4 cannot pin `00483e50`'s audience argument 3, the notice is shown to
    the human during an AI attack (owner ruling 6).
18. **Replaced by amendment 2.** The oracle replay (T2a) runs the real fixed
    roller and injects only the firepower amounts and leader rolls, through a
    test seam on the melee sequence; no solved roll script.
19. Task order T2 → T2a → T2b → T2c → T2d → T3 … (reasons under T2d in the task
    descriptions).
20. The roller lives in its own `rules/stat_roller.{h,cpp}` with one entry
    point; `rollStatDamage` keeps its name and loses its `Rng&`.
21. The `+0xcc` term lands as its own task (T2d), not inside T5, so its effect on
    ranged and repeated-assault lines is attributed alone.
22. T2's log gains a per-call decrement record (`DEC|`) for every dispatch, so
    T2b's and every later stat prediction is exact.

## Process (standing rules retained)

- The main thread coordinates only. A fresh implementer per task, then a
  spec-compliance review, then a quality review; fix rounds go back to the same
  author as new commits.
- TDD per task; every mutant runs against the **full** suite.
- Each implementer and reviewer builds in its own worktree under
  `.claude/worktrees/` with its own build directory, exports
  `SDKROOT=/Library/Developer/CommandLineTools/SDKs/MacOSX26.5.sdk` for a fresh
  configure, links `gamefiles` into the worktree root for the full suite, and
  runs builds and tests in the foreground.
- Explicit-add commits. No push, issue filing or PR until T9.
- Grinds are compared before and after every task against the integrated tip;
  every difference is attributed.
- Evidence lives in `re/export/stage16-evidence/`; anything a later reader needs
  goes to `re/notes`.
- Oracle sessions only for what bytes cannot settle, with what was tried.
- Andy owns the squash-merge and decides if and when to play-test.
