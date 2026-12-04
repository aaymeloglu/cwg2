# Stage 41 plan: campaign PR 2b, experience and growth

Andy, 2026-12-04: full campaigns, as a PR sequence. PR 1 (#188) and PR 2 (#204, the army carry and the hospital
report) are merged. This is PR 2b, split off PR 2 by Andy. PR 3 (the Armory) follows.

Process of record: `CLAUDE.md`. Pins, cited by section:
- `re/export/stage41-evidence/pins-gaps.md` ("PG"), the fact table and the gaps pinned this stage;
- `re/export/stage40-evidence/pins-writeback.md` ("PW"), `pins-interlude.md` ("PI") and `pins-reload.md` ("PR").

## Scope

In:
- **The combat counter** (unit `+0xd4`, #140). Seeded from `.UDT` f26. It rises in the wrapper tails (twelve
  writers, cap 40), is saved, and is drawn as the leader box's pips (`0049bf60`).
- **Units that start dug in** (#205): the dug-in seed reads `.UDT` field 25, not 26.
- **Men at removal** (#172): the board exit records the men that left; the `48cd74` attacker-5 delete records its
  men faithfully.
- **The battle-end unit pass** (`004ae1d0`, `004ae0a0`): each unit's men, counter and "fought" flag into its org;
  at scale 3, the brigade's sums and mean.
- **Growth** (`004aab80`): propagation, leaders (`004ab0f0`), orgs (`004aae70`). Drawn from the parked battle's
  Rng, between the hospital pass and the reload.
- **The delta tables** (#202), carried on `InterludeReport` for PR 3. Growth adds to them.
- **Deviations, all ruled by Andy:**
  - #190: only formations that fought regrow (option G, PG §2.7);
  - #191: a surrendered or trapped unit counts as a full loss;
  - #194 (ii): a senior commander's roll count is always the per-formation average;
  - #206 (b): a formation's loss is measured against the men its units started this battle with.

Out:
- **PR 3:** the Armory, and `004ae240` (#207).
- **Not ported yet:** surrender `00497760` (#45) and the engineer delete (#87). When they are ported, each must record
  its men per PG §1.6.
- **No save version bump.** New keys go under v7, and a missing key reads as the default (choice 4 below).

## Rulings and choices (not findings)

1. **#194 (ii), Andy.** For a corps commander (scale 2, org level 0), a division commander (scale 2, level 1, with
   attached units) and a division commander (scale 3, level 1), n is always
   `round(o.f23 / count) / 2`, capped at 20, using PI §3.2's averaged count. The `org[leader index].+0xd0` branch
   (`4aad2d`, `4aad93`) is not ported. A count of 0 gives n = 0. The scale-2 level-1 `+0x9c ≠ 0` test stays: it is
   the leader's own field, not the slip.
2. **#190, option G (coordinator, under Andy's fix).**
   - The write-back zeroes f23 for every org that no unit names by f1, before the brigade aggregate.
   - Growth's org loop skips `004aae70` for an org that did not fight. "Fought" means a unit of the parked battle
     (arrived or not, removed or not) names the org by f1, or the org is an ancestor (`+0x94`, `+0x9c`, or at scale
     3 the brigade `+0xa4`) of one that does.
   - The leader loop needs no extra gate: an idle commander's org has f23 0, so n is 0.
3. **#206 (b), Andy.** `004aae70` reads a port-only pair, `OrgGrowthMen{start, end}` by org index (the write-back
   returns it, and it lives on the parked `EndedBattle::growthMen`), in place of f13 and f14, whenever `start > 0`. Otherwise it falls back to f13/f14, faithfully.
   - The write-back zeroes the pair for every org. Each unit adds its starting men to its org's `growthStart`, and
     its men at the end (`menAtRemoval` when set) to `growthEnd`. Both sides are summed over the same units, so an
     org named by two units is consistent.
   - At scale 3, `aggregateBrigade` replaces a brigade's pair with the sum of its regiments' pairs, over the same
     match as f13/f14 (coordinator ruling during lane C: the same rows as f13/f14). A unit-less or absent regiment
     adds 0 to both sides, so it creates no phantom gain.
   - An org with no unit, and no unit below it at scale 3, keeps the pair at 0 and takes the faithful f13/f14. This
     covers a brigade-scale division or corps. Its file values give f14 == f13, and G already gates out absent
     orgs.
   - f13, f14 and regeneration are unchanged.
4. **#191, Andy.** No new code: the port's trapped or surrendered slot already has men 0 (DEVIATION #64). The
   `DEVIATION (#191)` comment goes at the write-back's read of a removed slot's men.
5. **The `48cd74` attacker-5 delete (coordinator): faithful.** Store `menAtRemoval = attacker.men` before the
   zero (PG §2.6).
6. **Save keys (coordinator):** `combatcounter=`, `menatremoval=` and `menatstart=` on units. Missing keys read
   as the counter 0, menAtRemoval −1, and menAtStart = men. No version bump. The org pair is not saved: it lives
   from the write-back to growth, and no save point falls between them (PI §9).
7. **Rows past 3000:** moot under (ii), since nothing reads `org[leader index]`.

## Design decisions (coordinator)

- **Growth is its own file.** Add `rules/campaign_growth.{h,cpp}` with one entry, `growEndedBattle(CampaignRun&)`,
  called by `continueAfterHospitalReport` (`shell/campaign_flow.cpp`) and the headless `playCampaign`
  (`shell/headless_battle.cpp`), after `closeEndedBattle` and before the reload. It reads the parked
  `run.endedBattle->state` and writes `run.army` and `run.report`'s deltas. It draws from
  `run.endedBattle->rng`. (PG §1.1)
- **The write-back's unit pass is called first in `closeEndedBattle`** (`rules/campaign_run.cpp`), before
  `vacateStandIns`, in `004adf70`'s order. It writes `run.army.orgs` directly, with the army index equal to the
  state index. The fold does not touch f14/f23/f24 or the pair. (PG §1.4, §1.7)
- **Unit order:** removed slots first, then `units`, then `pendingReinforcements` (PG §1.6).
- **Reuse:** `leaderOrgIdx`, `orgHasUnit`, `attachedCommanders` (exported from `campaign_interlude.cpp` beside
  `orgHasUnit`), `firstOrgWithId`, `roundHalfAway`. Non-finite quotients give 0 (PI §0.9).
- **Baselines.** #205 moves standalone baselines, so it lands in the seam with one re-record, and every lane
  forks from that. Each moved test is classed as oracle-backed (must hold or improve) or port-recorded. The
  baselines that drive a full reload after a parked battle move only once A, C and D are all merged (PG §1.1).
  Do not chase them inside a lane. Tests that need two lanes are tagged `[stage41-merge]` and skip until the
  merge, as in Stage 40.

## Seam (coordinator, before the lanes fork)

Commit 1, #205: `kDugInFlagsField` = 25 (PG §2.3), a test that BULL1's Boone's Sharpshooters (id 2006) starts
dug in, a synthetic-row test pinning field 25 → dug in and field 26 → counter, and the one re-record of the
baselines it moves, with each classed.

Commit 2, one that compiles and links with default bodies:
- `BattleUnit::combatCounter` (0), `menAtRemoval` (−1) and `menAtStart` (0) (`rules/battle_state.h`).
- `OrgGrowthMen` and `EndedBattle::growthMen` (port-only; not on `OrgRecord`, so army equality and the save are untouched).
- `InterludeInputs` gains `lyear` and `totalTurns`; `InterludeReport` gains `leaderDeltas` and `orgDeltas` (PI §8
  layout) (`rules/campaign_interlude.h`).
- `attachedCommanders` exported (`campaign_interlude.h`).
- Declarations with stub bodies: `writeBackUnits`, `aggregateBrigade` (`campaign_writeback.h`);
  `growEndedBattle` (new `campaign_growth.{h,cpp}`).
- The two growth hook calls, wired to the stub.
- CMake entries for `campaign_growth.cpp` and `campaign_growth_test.cpp`.
- `deviations.md` rows 19–22 for #190, #191, #194, #206, worded from this plan; lanes refine the evidence column.

## Lanes

Lanes share no file after the seam. C reads A's fields, and C's tests set them directly. D reads what C writes, and
D's tests set it directly.

### Lane A: battle side

Files: `rules/battle_state.cpp`, `rules/defenses_this_turn.{h,cpp}`, `rules/combat.cpp`, `rules/board_exit.cpp`,
`rules/melee_resolution.cpp`, and their tests.

1. **A1, the seed:** `combatCounter` from f26 and `menAtStart` = men, in `makeBattleUnit`, for reinforcements too
   (PG §1.5).
2. **A2, the counter:** the tail step beside `recordDefensesThisTurn`, per PW §2 and PG §1.4: every slot in
   `tailDefenders` and A0, L18 surfaced from `resolveFireExchange`, friendly fire, cap 40, the exchange-2 skip,
   and #64's trapped defender noted. Tests: `melee_oracle_test` against `dump_d4.py`, plus unit tests for
   `0048dee0`, L18, the cap and friendly fire.
3. **A3, men at removal:** the board exit and the `48cd74` attacker-5 site (choice 5).

Mutants: the cap, the L18 gate, friendly fire, the exchange-2 skip, the exit's store.

### Lane B: save keys and pips

Files: `shell/save_file.cpp`, `shell/battle_restore.cpp`, `shell/screens/battle_hud.{h,cpp}`, and their tests.

1. **B1, save keys** (choice 6), with a round-trip test. The restore keeps the saved values.
2. **B2, pips:** `0049bf60` in `drawLeaderBox` from the panel unit's counter (PG §2.2), with the v > 20 jump.
   Render test at v = 0, 9, 20, 21, 40.

Mutants: a dropped key, the pip jump, the big/small split.

### Lane C: the battle-end write-back

Files: `rules/campaign_writeback.{h,cpp}`, `rules/campaign_run.cpp`, and their tests.

1. **C1, `writeBackUnits`:** zero every org's pair. Then, for each unit, `org[orgIdx]` gets f14 = men
   (`menAtRemoval` when set, the removed-slot read carrying `DEVIATION (#191)`), f23 = counter and f24 = 1, and
   the pair gains the unit's start and end men (choice 3). Then G's zeroing (choice 2), then `aggregateBrigade` at
   scale 3 (PW §3), with the pair.
   - Tests: McDl 1095 (`writeback_corpus.py --model`), an exited unit, a trapped unit, an org no unit names, an org
     named by two units, a brigade with one unit-less regiment.
2. **C2:** call it first in `closeEndedBattle`.

Mutants: f14 from `menAtRemoval`, f24, G's zeroing, the pair's sum, the aggregate's mean rounding, the order
(removed first).

### Lane D: growth and the deltas

Files: `rules/campaign_growth.{h,cpp}` (new), `rules/campaign_interlude.{h,cpp}`, `shell/campaign_flow.cpp`,
`shell/headless_battle.cpp`, `shell/screens/battle_screen.cpp`, and their tests.

1. **D1, #202:** `runHospitalPass` records the heal Δ, the promotion's Δu6..u8 and newly-out in
   `InterludeReport`, mints included (PG §1.3).
2. **D2, inputs:** `lyear` and `totalTurns` in `BattleScreen::endedBattle()` (cache the count in `enter()`), and in
   the headless driver (PG §1.2).
3. **D3, `growEndedBattle`:**
   - propagation (PI §3.1);
   - the leader loop, with #194 (ii) and the n cap;
   - `004ab0f0` (u7, u8, u6; PI §3.3);
   - the org loop: G's "fought" gate, then `004aae70` with #206's pair, or f13/f14 when its start is 0 (PI §3.4,
     the T table);
   - each applied step added to the deltas;
   - the RNG order per PG §1.1.
   - Tests: rows hand-computed from PI §3 with a scripted Rng; draw counts; the clamps under 30 turns; a
     brigade-scale division org (pair 0, faithful f13/f14); f13 = 0 as PI §0.9 pins it.
4. **D4, hooks:** the seam's calls get the real entry. Tests: the flow order (pass, growth, reload) on one parked
   Rng; a 651 resume replays growth once (`[stage41-merge]`: it needs B1's keys).

Mutants: #194's averaging, G's gate, the pair read and its fallback, the T index, the < 30 clamp, the draw order (u7 before
u6), the delta adds.

## Integration (coordinator, after A, C and D merge)

1. Merge order A, B, C, D. Enable the `[stage41-merge]` tests, and re-record the baselines that move once growth draws (PG §1.1):
   `headless_battle_test.cpp` (BULLRUN) and the `campaign_flow_test.cpp` reload block. Say why in the commit.
2. Run one headless chain (63_TENN, both sides). Log each battle's end counters, each commander's n and the deltas;
   commit the log as evidence. Rerun the 34-run sweep.
3. Whole-stage audit, then the PR.

## Verification

- `ctest -j8` green, with no `[stage41-merge]` skips after integration.
- Mutation scripts per lane, run by script, a handful per gate.
- One reviewer per lane: fidelity and quality.
- The whole-stage audit against the binary.
