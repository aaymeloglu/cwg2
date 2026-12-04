# Stage 41 pins: the gap pass for campaign PR 2b (experience and growth)

Scope, as Andy split it:
- the per-unit combat counter `+0xd4` and its leader-box pips (#140);
- men at removal (#172);
- the write-back's unit pass and the level-3 brigade aggregate (`004ae1d0`, `004ae0a0`);
- growth `004aab80` (`004ab0f0`, `004aae70`);
- #190 and #191 (both ruled "fix");
- #194 (not yet ruled);
- the delta tables (#202), as far as growth touches them.

Most of it is pinned in `re/export/stage40-evidence/pins-writeback.md` (**PW**) and `pins-interlude.md` (**PI**), with
`pins-reload.md` (**PR**) and `re/notes/unit-panel-strip.md` "Leader box" (**UPS**). This file cites them and pins only
what they leave open.

Labels: **(bytes)** read this pass with `re/export/stage15-evidence/disasm.py`; **(decomp)** `re/export/decomp/`;
**(corpus)** `iso/CWG2DATA`, through a script below; **(pin §)** an earlier pin, not re-read; **(port)** the code on
main 5adfa69; **(inferred)**.

| Script (this directory) | What it does |
|---|---|
| `growth_corpus.py [--detail]` | #194: for every qualifying division or corps commander, the branch each reading takes, and n under a modelled counter. Covers first battles, every stem, and battles 2+ on the canonical paths. `growth_corpus.log` |
| `regen_loss_corpus.py [SEED…]` | The loss growth sees for an **unhurt** unit in battles 2+, against its org's f13 after the reload's regeneration. `regen_loss_corpus.log` |

Both reuse `stage40-evidence/reload_corpus.py` (the merge, regeneration and canonical paths). Each runs in about 10 to 20 seconds.

## 0. Headline findings

1. **The pass found no gap in the growth, write-back or counter logic itself.** Those are pinned. The gaps were:
   - the delta tables' readers (§2.1);
   - one re-read of the pips (§2.2);
   - the port's state (§1, §2.5);
   - three things the corpus had to size: #194 (§3), the dug-in seed (§2.3) and the f13 that growth sees in
     battles 2+ (§2.4).
2. **Growth only adds to the delta tables, and only the Armory reads them later** (bytes, §2.1):
   - `004cd950` reads leader Δu6/Δu7/Δu8/heal;
   - `004ceb10` reads org Δf9/Δf10;
   - `+8` is the Armory's own dismissed flag.

   So for #202, PR 2b only has to **carry** the deltas. The hospital pass fills its part, growth adds to it, and PR 3
   reads the result.
3. **Every port removal keeps its slot, so the end pass can write every slot**, with no removal sequence number.
   Order matters only when two units share an org, and no campaign stem has one (PW finding 7).
   - The trap and surrender path already zeroes men (DEVIATION #64), so **#191's fix falls out**: the unit writes 0.
   - Only the board exit needs a stored "men at removal". The `48cd74` attacker-5 quirk also needs one if it is
     ported faithfully (§2.6).
4. **#190: neither one-line option implements the ruling as Andy worded it** (§2.7).
   - Zeroing f23 at the write-back stops the stale roll count and the ancestor build-up. An org absent from the
     battle still takes its stale loss penalty and its f9 pull at every interlude (PI §3.4: both lie outside the
     draw loop).
   - An f24 gate alone stops all division growth at brigade scale, because no division org ever has f24 there. The
     port also never re-zeroes f24 (`004ae240` is unported).
   - The fix that matches the ruling is "zero f23" plus a "fought" gate on the org loop, with "fought" computed from
     the ended battle's roster.
5. **#194 sizing** (§3):
   - In the first battles, 30 of 62 brigade-scale corps commanders whose corps fought take a different branch under
     the two readings, and 2 of 4 regiment-scale division commanders do.
   - With a counter of 4 per brigade, the differing commanders average n ≈ 14.5 under the faithful reading and
     ≈ 4.9 under the intended one.
   - The faithful behaviour is a **harmless quirk**. It is bounded and breaks nothing, but which senior commanders
     grow fast is decided by their table row. The "intended" reading is not clean either: it gives every
     regiment-scale division commander without an HQ unit the capped n of 20.
6. **Out of scope, found here:**
   - The port seeds `dugIn` (`+0xd0`) from `.UDT` field 26, but the original reads field 25. As a result, the 1,862 shipped units the original starts
     dug in start in the open in the port (bytes, corpus, oracle; §2.3, issue draft 1). The new counter seed sits
     on the same line.
   - At regiment scale in battles 2+, regeneration redraws each regiment's f13. The unit keeps its `.UDT` men, so
     about 95% of **unhurt** regiments show a phantom loss or gain to growth (corpus, §2.4, issue draft 2).

## 1. Fact table

"PW §2" etc. are the pins above. **GAP → §2.x** means pinned this pass. Port sites name existing files and functions,
or **new**.

### 1.1 Where growth runs, and the RNG

| Fact | Pinned | Port site |
|---|---|---|
| Growth runs at the `0x3d8` done (cmd 3): `audio_StartSample(3,1)`; then, when `[0x4fe538] == 0`, `004aab80`; then push `0x3da` (Armory) → `004aa7d0` reload. | PI §1, §4 | `shell/campaign_flow.cpp` `continueAfterHospitalReport`: before `stageBattle(… loadNextCampaignBattle …)`. The headless driver `shell/headless_battle.cpp` `playCampaign` also needs it, straight after `closeEndedBattle` (it has no screen). Both call one new entry, e.g. `growEndedBattle(CampaignRun&)` in **new** `rules/campaign_growth.{h,cpp}`. Growth is a separate job from the hospital pass (CLAUDE.md: split a file with two jobs). |
| `[0x4fe538]` is the in-battle Ctrl-H "Hospital Report" flag. It is 0 on the interlude path. | PI §9 (pins-screens §2.5) | No gate. The port's `HospitalReportScreen` is reached only from the interlude, and Ctrl-H is unwired (PI §11 draft 3). |
| Growth runs **after** the fold. `closeEndedBattle` (vacate, hospital pass, fold) ran at click 2 or the choice commit. | port | Growth writes `run.army` (org f9/f10, leader u6/u7/u8). It reads the parked `run.endedBattle->state` for `+0x88` (`leaderOrgIdx`), `+0x9c` (`attachedCommanders`), org `+0xd0` (`orgHasUnit`) and org `+0x64` (`commanderIdx`). After the fold, the army index equals the state index (`foldBattleIntoArmy` checks the sizes). The fold does not touch f14/f23/f24, so the write-back's army writes survive it (port). |
| RNG: `rng_RandCrt` only. In order: the hospital pass (PI §5 items 1–3); then growth: leaders in table order, `3n` × `rand()%100` (u7, then u8, then u6); then orgs in table order, `n` each (PI §5 items 5–6); then the reload's fill mints and regeneration (PR §12). Nothing draws between the pass and growth (PI §1). | PI §5, PR §12 | `run.endedBattle->rng` (`roll(0,99)`). Growth must leave `endedBattle` parked. `loadNextCampaignBattle` resets it only after `reloadRoster`. The CRT stream bound applies (PI §10.5). |
| Resume: a 651 save resumes at the result screen, so the pass and growth replay from the saved Rng. | PI §1, §9 | No change: growth runs on the same parked Rng. |
| Growth's draws come before regeneration's, so a battle-2+ regeneration result moves **once growth draws anything**. Every shipped f26 and `.ORG` f23 is 0, so n is 0 everywhere, and growth draws nothing, until lane A's counter, lane C's write-back and lane D's growth are all merged. C and D together already move f9/f10 through f14, but add no draws. | (inferred) | The baselines move at integration, not inside lane D. A post-merge task (§4, "Integration") re-records the tests that drive a full reload after a parked battle: `headless_battle_test.cpp` (BULLRUN, 2 battles) and `campaign_flow_test.cpp` (the `closeEndedBattle`/`loadNextCampaignBattle` block). |

### 1.2 Growth's inputs

| Fact | Pinned | Port site |
|---|---|---|
| Scale `[0x4ec18c]` of the fought battle | PI §3 | `InterludeInputs::scenarioLevel` (exists). |
| `lyear` `[0x4ec1d4]` of the fought battle, 0-based from 1861 (indexes the `0x4fb870` T table) | PI §0.8, §3.4 | Add to `InterludeInputs`: `model_.set.info.lastTurn.year`, captured in `BattleScreen::endedBattle()` (`shell/screens/battle_screen.cpp`). |
| Total turns, `00470410` over the fought battle's first and last dates. Fewer than 30 selects the tight clamp. | PI §0.8, §7 | Add to `InterludeInputs`, from `battleTurnCount(paths, info)` (the bound in PI §7). `endedBattle()` has no `ctx`: cache the count in `enter()`. `aiTotalTurns_` is set only when there is an AI seat. |
| T table `0x4fb870`: side 0 is 60 53 46 39 32; side 1 is 55 53 51 49 47 | PI §3.4 (bytes) | A constant in `campaign_growth.cpp`. |
| Org fields read: f6 `+0x6c` (the draw comparand), f9 `+0x78`, f10 `+0x7c`, side `+0x84`, f13 `+0x88`, f14 `+0x8c`, f23 `+0xe0`, level `+0xd4`, ancestor indices `+0x94`/`+0x9c` | PI §3 | `OrgRecord::f6, f9, f10, side, men, f14, f23, orgLevel, corpsOrgId, divisionOrgId` on `run.army.orgs`. 00408b70 resolves ancestor ids by last match (decomp `00408b70` lines 174–181: no break); the port's `firstOrgWithId` uses first match, and the two differ only for duplicate org ids. |
| Leader loop: `o = +0x88` in range, `org[o].+0x64 ==` the id; the scale/level table; `n = value/2`, capped at 20 | PI §3.2, bytes `4aac53..4aae17` (re-read for §3) | `leaderOrgIdx(state, i)` and `state.orgs[o].commanderIdx`. Counts `004ab390`/`3e0`/`430` use `orgHasUnit`. A non-finite quotient rounds to 0 (PI §0.9). |
| `004ab0f0` (u7, u8, u6) and `004aae70` (f10, then f9) | PI §3.3, §3.4 | **New** in `campaign_growth.cpp`. Reuse `roundHalfAway` (`rules/combat_basics.h`). |

### 1.3 The delta tables (#202)

| Fact | Pinned | Port site |
|---|---|---|
| Leader delta `[0x516da0]`, stride 0x14: `+0` heal Δ, `+4/+8/+0xc` Δu6/Δu7/Δu8, `+0x10` newly hospitalised. Org delta `[0x516f40]`, stride 0xc: `+0` Δf10, `+4` Δf9, `+8` dismissed. | PI §2.1 | — |
| Writers: the heal `004acc40` (`+0`, `+0x10`); the promotion `004ac990` (`+4/+8/+0xc`, +1 each); **growth**: `004ab0f0` `add` at `4ab381` (+4 u6), `4ab204` (+8 u7), `4ab2c3` (+0xc u8); `004aae70` `add` at `4aafea` (+0 f10), `4ab0e2` (+4 f9). **Growth reads no delta**, only its own read-modify-write. | PI §2.2, §2.4, §3.3–3.4; GAP → §2.1 | `InterludeReport` gains the deltas (PI §8's `leaderDeltas`/`orgDeltas`). `runHospitalPass` fills heal Δ, the promotion's Δu6..u8 and newly-out. Today it keeps heal and newly-out privately (`healDelta_`, `newlyOut_`) and records no promotion Δ. Growth adds to `run.report`'s deltas. Leader rows include the mints. |
| Readers after growth: **the Armory only** (PR 3). Leaders: `004cd950` (+4, +8, +0xc, +0). Orgs: `004ceb10` (+4, +0). `+8`: `004cd3c0`, `004ce9d0..004ceac0`, `004cdf50`. Nothing reads `+0x10` after `004ab480`. | GAP → §2.1 | Nothing in PR 2b reads them. Keep them on `run.report` until the reload; PR 3 reads them there. |
| Lifetime: zeroed at the start of `004ab480`, at every battle load (`004ae240`) and at a `.SAF` load. They live for one interlude. | PI §2.1, PR §7 | Not saved: there is no save point between 651 and the next battle (PI §9). |

### 1.4 The combat counter `+0xd4` (#140)

| Fact | Pinned | Port site |
|---|---|---|
| Twelve live writers, all in the wrapper tails, each capped at 40. CR 0xf is dead. Melee (`0048aba0`, `0048c510`): each tail defender +2 (the exchange-2 tail skips flagged slots, `48dd0a`); A0 +2. `0048dee0`: each defender +1; A0 +2, ungated. `0048e740`: only the defender at L18 gains +1; A0 gains +1 unless friendly fire. The cap runs even under friendly fire. Order: increment, cap, then delete. | PW §2 (bytes) | A **new** step beside `recordDefensesThisTurn` (`rules/defenses_this_turn.*`), called at `combat.cpp`'s "The wrapper tails' +0xcc increment" with the same `tailDefenders`. Inputs: `result.dispatch`; L18 = the ranged exchange's `attackerOpponentIdx` (a local in `resolveFireExchange`, `combat.cpp`; surface it through `BrokenSides`); `result.friendlyFire`. Within `tailDefenders` (and for A0) it must step **every** slot, whether removed, pending or at 0 men, because the original has no such test. One divergence follows from DEVIATION #64 (row 5): a defender trapped in exchange 1 of a held Charge is unflagged in the original, so `48dd58` gives it +2. The port flags it, and `resolveMeleeAttack`'s narrowing (`!exchange.broke[i]`) drops it from the `0048c510` exchange-2 tail, so it gets no +2. Follow `tailDefenders`: this is part of #64's deviation, and the unit is deleted and records men 0 (#191). Note it in #64's comment. |
| How the counter reaches org f23 at battle end: `004ae1d0` writes `org[unit +0x08].+0xe0` ← `+0xd4`, at each delete and at the end pass over `g_NumUnits`, which includes unarrived reinforcements. At scale 3, `004ae0a0` sets the brigade's f23 to the rounded mean of its regiments. Growth then adds f23 into the ancestors (`+=`). Nothing copies f23 back to a unit. | PW §1, §3, finding 11; PI §3.1 | **New** `writeBackUnits` in `rules/campaign_writeback.{h,cpp}`, called first in `closeEndedBattle` (`rules/campaign_run.cpp`), before `vacateStandIns`, in `004adf70`'s order: units, then orgs. It writes `run.army.orgs[u.orgIdx]` (f23, f24 = 1, f14), then calls `aggregateBrigade` at scale 3. |
| Executable check: `dump_d4.py` gives the counter after a1..a5. | PW §9 | Extend `melee_oracle_test.cpp`. Unit tests cover what no dump covers: `0048dee0`, the L18 defender, the cap, friendly fire and the exchange-2 skip. |

### 1.5 Load, save, pips

| Fact | Pinned | Port site |
|---|---|---|
| `.UDT` f26 → `+0xd4`: `00405ff0` case 0x1a, `40634a mov [ebx+0x44]`. It is 0 in all 15,943 rows of the 213 shipped `.UDT` files, campaign or not. | PW §2; corpus this pass | `makeBattleUnit` (`rules/battle_state.cpp`): `combatCounter = rawIntAt(u.raw, 26, 0)`. Column 26 is also `kDugInFlagsField` today, which is wrong: §2.3, issue draft 1. |
| The save: `.SAF` writes `+0xd4` as `.udt` f26 (`407eb8`). | PW §2 | `shell/save_file.cpp` `writeUnit`/`parseUnit`: `combatcounter=` and `menatremoval=`. A missing key gives the parse default (counter 0, which equals f26 in shipped data). Army org f13/f14/f23/f24 are already in `[armyorg]` (v7). An older v7 build ignores the new keys and loses the counts. Under the version policy in `save_file.h`, that is a coordinator's call, not a forced bump. |
| Pips `0049bf60(?, unit, …)`: `v = unit.+0xd4`; `n = v/2`; `big = n/5`, `small = n%5`; **if `v > 20`, `big = 4`, `small = 0`**. Big pips: 8x8 at x = origin + 10 + 8k. Then x −= 2, and small pips at step 7. All at y = origin + 0x2e. Cells are SCRNPART (0x19f, 0x60) and (0x1a7, 0x60), with the transparent ids `0x4f2db8`/`0x4f2dbc`. The unit is `0049ba10`'s unit argument (esi), not the leader. | UPS "Leader box"; bytes this pass → §2.2 | `BattleHud::drawLeaderBox` (`shell/screens/battle_hud.cpp`), after the four rows. `LeaderBoxStats` gains the panel unit's `combatCounter`. Blit from `sheet_` with `colorKey0`. |

### 1.6 Every roster delete (#172), and what each records

`0046c670` calls `004ae1d0` before the shift, gated only on `[0x4ec248] == 0` (PW §4). The port keeps every slot, so
`writeBackUnits` can write all of `units` and `pendingReinforcements`. Write removed slots first; the order only
matters for orgs named by two units, and there are none in shipped data (PW finding 7). No removal sequence number
is needed.

| Original delete | Port site | Port slot at battle end | What the original records in f14 | Note |
|---|---|---|---|---|
| Wrapper tail, a trapped slot (+0xac 5 from the `00498be0` trap) | `rules/retreat.cpp` trap branch: men = 0, `kOutcomeRemoved` (DEVIATION #64) | men 0 | full men: no `+0xbc` store (PW §4, #191) | **#191 (fix): record 0.** The port's men are already 0. The `DEVIATION (#191)` comment goes at `writeBackUnits`' read of a removed slot's men. |
| Half-start sweep `497fd5` (routed unit fails its rally) | `rules/orders.cpp` `sweepRoutedUnitsForRally` → `resolveRetreatOrDestroy` trap | men 0 | full men | #191, the same path |
| `00497760` surrender `497832` | **not ported** (#45, open) | — | full men | #45 must zero men, or set the stored value to 0 |
| Wrapper tail, the `48cd74` attacker-5 quirk | `rules/melee_resolution.cpp` `if (attacker.outcomeCode == kOutcomeRemoved && attacker.men > 0)`: men = 0 | men 0 | the attacker's men (it was not trapped) | **Needs a call, §2.6** |
| Board exit `44d075` (#76) | `rules/board_exit.cpp` `applyBoardExit`: men = 0, `kOutcomeExited` | men 0 | **men at exit** | Store them in the new `BattleUnit::menAtRemoval`. `men` stays 0 for `menRatio`. |
| Engineer `4bc5f5` (#87) | **not ported** (#87, open) | — | men | — |
| Editor dialogs | not ported (#106) | — | — | — |
| *(not a delete)* casualties reach 0 men | `rules/combat.cpp` `applyCasualtySeverity` evicts from occupancy only; slot and outcome stay (DEVIATION #6) | men 0 | 0, written at the end pass | Same in both |
| *(not a delete)* an unarrived reinforcement | `state.pendingReinforcements` | full men, counter f26 | full men, f24 = 1 | Include it in the pass (PW finding 7) |

### 1.7 The f13/f14 growth reads

| Fact | Pinned | Port site |
|---|---|---|
| `004ae1d0`: `org[f1].f14 ← men`, `f23 ← counter`, `f24 ← 1`. f13 is untouched. | PW §3 | `writeBackUnits` |
| Scale 3, every level-2 org: f13 and f14 become the sums over its level-3 orgs (matched by f17 id, over the whole table); f23 their rounded mean; f24 their OR. A brigade with no regiments is untouched. | PW §3 | `aggregateBrigade`, over `run.army.orgs`. Unit test: McDl 1095 (PW §9). |
| f13 at growth: in battle 1 it is the `.ORG` value, and an unhurt unit's men equal its org's f13 (15,929 of 15,935, corpus this pass). In battles 2+, the merge's update arm refreshes f13/f14 from the file (PR §2.1), and regeneration then redraws every regiment's f13/f14 at every reload (PR §5). | PR §2.1, §5; corpus; GAP → §2.4 | Faithful by construction (`regenerateRegiments`). At regiment scale this gives unhurt units a phantom loss: issue draft 2. |
| An org with no unit keeps f13/f14 from its last load. If it is in this battle's files, that is the file value: f14 == f13 in 217,035 of 217,155 such rows, so loss is 0. If it is absent, the values are stale from an earlier battle: #190's stale loss. | corpus this pass; PI §12.3 | — |
| f13 == 0 gives loss 100 and f9 := 1. One shipped org has it, with no unit. | PI §0.9 | Guard non-finite quotients to 0 |

### 1.8 #190 and #191

| Fact | Pinned | Port site |
|---|---|---|
| #190: growth has no "fought" gate, and f23 is never cleared | PI §12.3, PW finding 10 | Two options with different reach: §2.7 |
| #191: the trap path records full men | PW §4, #191 | The port's slot men is already 0. `writeBackUnits` reads it: `DEVIATION (#191)` there, plus a `deviations.md` row. The `retreat.cpp` comment cross-references it. |

## 2. Gaps pinned this pass

### 2.1 The delta tables' readers (bytes; `--xref 516da0`, `--xref 516f40`)

- **Leader table `[0x516da0]` refs:**
  - `004ab0f0`: `4ab1fc`, `4ab2bd`, `4ab37b`, each an `add`;
  - `004ab480`: alloc `4ab4ba..4ab4e7`, and the `+0x10` read `4ac530 cmp [ecx+eax+0x10], 0`;
  - `004ac990`: `4aca45..4acba3`;
  - `004acc40`: `4acc8c`, `4accd9`;
  - `004ae240`: `4ae244..4ae271`;
  - `004ae3c0`: `4ae3c2..4ae3ef`;
  - `004cd950`: `4cda43` (`[+4]` at `4cda4b`), `4cdb4d` (`+8`), `4cdc57` (`+0xc`), `4cdd50` (`+0` at `4cdd5c`).
  - `4af188` is `cmp eax, 0x516da0`, the end bound of a loop over `0x516d80`. It is not a table reference.
- **`004cd950(leader)`** `sprintf`s each value with `0x4ed338` and draws it with `004d6520` in the olive strip
  `[0x5f44dc]` (≥ 0) or the red strip `[0x5f4d64]` (< 0). These are the leader box's strips (UPS). `004cd3c0`
  calls it.
- **Org table `[0x516f40]` refs:**
  - `004aae70`: `4aafea add [eax+edx]` (+0) and `4ab0e2 add [eax+edx+4]`;
  - `004ab480`: alloc;
  - `004ae240`, `004ae3c0`: zero;
  - `004cd3c0`: `4cd508`, `4cd686`, `4cd7ff`, all `+8`;
  - `004cdf50`: zeroes `+8` for rows 0..99 only (`cmp eax, 0x4b0`, `4cdf66`);
  - `004ce9d0`/`a00`/`a30`/`a60`/`a90`/`ac0` (decomp): read and set `+8` for the three panel orgs
    `[0x515470/74/78]`;
  - `004ceb10`: `4cf0a9` (`+4`) and `4cf192` (`+0`), for the selected org `[0x515478]`.

### 2.2 The pips, `0049bf60` (bytes `49bf60..49c078`)

**Why re-read:** UPS gives it from the decomp with no addresses, and the `v > 20` override looked like a decomp
artefact. It is not:
- `49bfb1 cmp edi, 0x14; jle` (edi = `+0xd4`) → `big = 4; small = 0`.
- So 20 gives 2 big pips, but 21 to 40 give 4. This is a harmless quirk: port it.
- Big pips: `edi = 10`, `add edi, 8`, y `+0x2e` (`49bff3`).
- Then `49c017 sub edi, 2`, and small pips step 7 (`49c053`).
- Origin: the rect table `[0x5f44ec] + slot*0x48` (+8 x, +0xc y) plus `0049ba10`'s offset args. Its only caller is
  `49bf4b`, in `0049ba10`.
- The unit index is the second argument (`esi` at the call), the panel's unit.

### 2.3 `.UDT` field 25 seeds dug-in; the port reads field 26 (bytes, decomp, corpus, oracle)

- `00405ff0` case 0x19 → `piVar6[0x10]` = `+0xd0` (`40633c mov [ebx+0x40]`). Case 0x1a → `+0xd4` (`40634a`).
  ebx/piVar6 is rec+0x90.
- Corpus, all 213 `.UDT` files: f25 is 1 in 1,862 rows and 0 in 14,081; f26 is 0 in all 15,943. The most rows
  set are in `WASH1` (40), `RESACA4H` (40) and `STONES4` (38).
- Oracle: BULL1's Boone's Sharpshooters (id 2006) has f25 = 1, f26 = 0. The 2026-07-11 dyntrace shows its
  `+0xd0` = 1 before the attack ("pre-entrenched", `re/notes/combat.md` "+0xd0 dugInFlags").
- The port: `rules/battle_state.cpp` `kDugInFlagsField = 26` ("tentative"). No unit starts dug in.
- Out of scope (issue draft 1). It touches the same `makeBattleUnit` lines as the counter seed. The fix is one
  constant, but it changes play, so it is not folded in without Andy.

### 2.4 Battles 2+ at regiment scale: an unhurt unit's loss (corpus, `regen_loss_corpus.py`)

- On the canonical paths, regeneration seeded 1, 2 and 3. Every unit on a regiment in a scale-3 battle 2+
  (4,564 units), loss = `100 − round(f20 / f13 × 100)`:
  - seed 1: loss 0 for 215; 1..20 for 1,219; 21..40 (f10 −1) for 676; > 40 (f10 −2) for 269; < 0 (a gain) for
    2,185;
  - seeds 2 and 3 are within 3%.
- At brigade scale (14,150 units on brigades, 892 on corps) and for division units at scale 3 (183), loss is
  always 0.
- **Why** (pins, inferred): regeneration (PR §5 step 7) redraws each regiment's f13 around `b.f13 / n`, spread
  `D[side]` = 50% (Confederate) or 25% (Union). The org→unit copy `004ad3b0` copies no men (PR §6), so the unit
  keeps its `.UDT` f20.
- A negative loss passes both of `004aae70`'s Δ9 bonuses for any n, since `round(n·0.5) > loss` and
  `round(n·0.2) > loss`. That gives f9 +2, plus the re-weight away from T (PI §3.4, inferred).
- **This is the original's behaviour.** A faithful port reproduces it without extra code. Ruling candidate: issue
  draft 2.
- This answers PR §15 item 3 ("whether the regeneration's men draws reach anything"): they reach growth's loss
  ratio, at regiment scale in every battle 2+.

### 2.5 Port state facts (port)

- **No `004ae240`.** f24 is never zeroed or rebuilt at a battle load. `seedArmy` takes the file's f24, and the
  merge's update arm keeps the campaign's. So after the write-back, f24 means "this battle" only if `004ae240` is
  ported (PR §7). Faithful growth does not read f24. Its readers are `004ae0a0` and the Armory (PR 3).
- `OrgState` holds no f13/f14/f23/f24 (PW §8). They live only in `run.army.orgs`, and the write-back writes them
  there.
- `attachedCommanders` (`+0x9c`) is in `campaign_interlude.cpp`'s anonymous namespace. Growth needs it: export it
  next to `orgHasUnit`.
- `InterludeInputs` has no `lyear` and no total turns (§1.2).

### 2.6 The `48cd74` attacker-5 delete: what it records (needs a call)

- The quirk stores D0's men lost into the attacker's `+0xac`. A 5 gets the attacker deleted in the tail
  (`re/notes/combat.md` Q9).
- The original then records the attacker's **full men** in its org (no `+0xbc` store).
- The port zeroes `attacker.men` (`melee_resolution.cpp`). #191's text covers the surrender and trap path, and this
  unit was not trapped.
- Recommendation: faithful, i.e. `menAtRemoval = attacker.men` before the zero. It is the same store the board exit
  needs.
- The alternative (record 0, as #191) needs no store, but extends the deviation.

### 2.7 #190: what each option changes (from PI §3.1, §3.4, §12.3, PW §3, §5, PR §7; inferred where marked)

The ruling: "regrow only formations that fought in the battle just ended."

**Z: zero f23 at the write-back for every org that no roster unit names by f1** (before `aggregateBrigade`).

| Formation | Effect |
|---|---|
| A regiment or brigade that sat out, in this battle's files | Its f14 == f13, so loss and Δ9 are 0. n is 0. **No change.** |
| A regiment or brigade absent from this battle's files, with stale f14 < f13 | n is 0, but **it still takes f10 −1/−2 when the stale loss is > 20/40, and the f9 pull toward T, at every interlude.** Both lie outside the draw loop (PI §3.4). |
| A division or corps | f23 is 0, plus this battle's propagated counts. **No build-up.** |
| A commander of an org that sat out | n is 0, so no change to u6..u8. |
| A level-3 brigade's mean | Idle regiments count as 0, not as their stale value. |

Port: one store in `writeBackUnits`, with no f24 dependency.

**G: Z, plus a "fought" gate in growth's org loop** (skip `004aae70` for an org that did not fight).

- "Fought" means: a roster unit (arrived or not) names the org by f1, or the org is an ancestor (`+0x9c`, `+0x94`,
  or at scale 3 `+0xa4`) of one that does. Compute it from the parked state's units.
- **Do not use f24 for this.**
  - `004ae1d0`, `004ae0a0` and `004ae240` set f24 only on a unit's own org and, at level 3, its brigade. At brigade
    scale no division org ever has a unit (units sit on brigades, 11,251, and corps, 691; PW §3). So division orgs
    and their commanders would never grow.
  - The port's f24 is also stale (§2.5).
- What G adds over Z: an absent formation's stale loss is no longer re-applied.
- G alone, without Z, would still let ancestors build up across battles.

**Recommendation.** G matches the ruling. Z is the smaller change and leaves the stale-loss repeat for formations
absent from the battle's files. Both change draw counts, so the reload's regeneration shifts (§1.1).

## 3. #194, for Andy's ruling

**In player terms.** Between battles, each corps commander (in a brigade-scale battle) or division commander (in a
regiment-scale battle) rolls to raise Influence, Organization and Loyalty. The number of rolls, n, comes from how
often his formation fought. It is either:
- the **total** over his formation, halved and capped at 20 (the "raw" count); or
- the **average** per sub-formation that had a unit, halved (the "averaged" count).

Which one he gets depends on whether some org has a unit, and the bytes pick that org by the **commander's row
number in the leader table** (`4aad2d`, `4aad93`: `org[i].+0xd0`, with `edi` stepping 0xe8 per leader; re-read
this pass because the ruling rests on it). It is almost certainly meant to be his own formation (`org[+0x88]`).

**Worked example (Stones River, `Stones3h`, the first battle of 63_TENN, brigade scale, 81 turns).**
- W.J. Hardee (leader row 178; Influence 84, Organization 83, Loyalty 83) commands Hardee's Corps. All 23 of its
  brigades have units.
- Suppose each brigade ends the battle with a counter of 4 (two melees). The corps total F is then 92, or 96 if a
  unit's f1 names the corps itself.
- **Faithful:** org row 178 is "14th LA Reg", a regiment with no unit in a brigade-scale battle. So Hardee takes
  the raw count: n = min(96/2, 20) = **20** rolls per rating.
- **Intended:** Hardee's Corps itself has a unit, so he takes the average: round(96/23) = 4, so n = **2** (with F = 92, also 4 and 2).
- Expected gain per rating this interlude at a rating of 83: about **+1.5** (n = 20) against **+0.25** (n = 2).
  Over the campaign's two interludes (Stones River → Chickamauga → Chattanooga), that is about **+3** against
  **+0.5**. This is illustrative: it assumes the same branch holds in both battles and that his corps fights in
  both.
- Polk, Crittenden and McCook in the same battle show the same pattern (20 against 2).
- The reverse also happens. In `BlackH` (regiment scale), Farnholme's 1st Division has no HQ unit. Org row 1
  ("11th NC Reg") has one, so the faithful reading gives him n = 2 and the intended one n = 20.

**Counts** (`growth_corpus.log`). "Fought" means the formation had at least one sub-formation with a unit. Counter
c = 4 per unit's org.

| Tables | Scale 2 corps commanders fought | of which differ | Scale 3 division commanders fought | of which differ | Mean n of the differing, faithful / intended |
|---|---|---|---|---|---|
| First battles (12 distinct stems, 17 `.BTL`) | 62 | 30 (23 faithful raw/intent avg, 7 the reverse) | 4 | 2 (faithful avg/intent raw) | scale 2: 14.5 / 4.9; scale 3: 2 / 20 |
| Every campaign stem as a first appearance (214) | 863 | 417 | 324 | 144 | 13.7 / 5.2; 12.8 / 5.8 |
| Battles 2+ on the canonical paths (merged tables) | 1,191 | 694 | 394 | 176 | 14.3 / 4.5; 14.4 / 4.7 |

Expected step per rating per interlude (`step_distribution`, rand taken as uniform):

| n | Rating 50 | Rating 70 | Rating 85 |
|---|---|---|---|
| 2 | +0.69 | +0.45 | +0.22 |
| 20 | +4.4 | +2.8 | +1.3 |

**Limits:**
- c is a model parameter, not corpus. Every shipped `.ORG` f23 and `.UDT` f26 is 0, and no dump covers a battle's
  end.
- The chain's row indices are approximate: the model runs no mints, no fill and no write-back between battles.
- **Commanders whose leader row is past 3000 read beyond the 3000-row org block.** That is 1 in the first battles,
  796 and 90 over all stems, and 259 and 106 in the chain. That memory is undefined, so a faithful port needs a
  rule for it. Suggested: treat it as a zeroed row, i.e. averaged, as rows `g_NumOrgs..2999` are.
- Rows `g_NumOrgs..2999` are zeroed (PI §3.2, `4052e2..405308`), and `+0xd0 = 0` reads as "has a unit", so the faithful reading takes the
  average there: 70 of 166 first-battle corps commanders.
- **The intended reading is not clean either.** It gives the raw count, capped at 20, to every division commander
  whose division has no HQ unit: all 4 fought scale-3 divisions in the first battles.

**Verdict:**
- It does not break play. There is no soft-lock or wrong seat: n ≤ 20, each step is clamped to [−3, 5] ([−2, 3]
  under 30 turns), and ratings stay in 1..99.
- It is a **harmless quirk**: an index slip that decides, by table position, which senior commanders gain a few
  points faster.
- Recommendation: **port it faithfully**, with the past-3000 rule above.
- If Andy prefers a fix, there are two candidate intents:
  - (i) `org[+0x88]`, as #194 states. This gives capped n to most division commanders at regiment scale.
  - (ii) Always take the average. This removes the branch.

## 4. Task list for the plan

**Seam (coordinator, first; touches the shared files once):**
- `BattleUnit::combatCounter` and `BattleUnit::menAtRemoval` (−1 = none; `rules/battle_state.h`).
- `InterludeInputs` gains `lyear` and `totalTurns`. `InterludeReport` gains the leader and org delta vectors
  (`rules/campaign_interlude.h`).
- Declarations: `writeBackUnits`/`aggregateBrigade` (`campaign_writeback.h`); `growArmy` and `growEndedBattle`
  (**new** `campaign_growth.h`).
- `CMakeLists.txt` entries for `campaign_growth.cpp` and its test.
- `deviations.md` rows for #190 and #191, once the #190 option is chosen.

**Lane A, battle side** (`rules/battle_state.cpp`, `rules/defenses_this_turn.*`, `rules/combat.cpp`,
`rules/board_exit.cpp`, `rules/melee_resolution.cpp`, `shell/save_file.cpp`):
1. The counter. Seed it from f26 in `makeBattleUnit`. Add the tail step beside `recordDefensesThisTurn`, per PW §2's
   table: L18 surfaced from `resolveFireExchange`, friendly fire, cap 40, every slot. Tests: `melee_oracle_test`
   against `dump_d4.py`, plus unit tests for the cases no dump covers.
2. Men at removal: `applyBoardExit` stores `menAtRemoval` before the zero, and the attacker-5 site does too if §2.6
   goes faithful.
3. Save keys `combatcounter=` and `menatremoval=`, with a round-trip test.

**Lane B, pips** (`shell/screens/battle_hud.{h,cpp}`):
1. `0049bf60` in `drawLeaderBox`, from the panel unit's `combatCounter` (§1.5, §2.2). Render test: v = 0, 9, 20,
   21, 40.

**Lane C, write-back** (`rules/campaign_writeback.{h,cpp}`, `rules/campaign_run.cpp`):
1. `writeBackUnits`: removed slots first, then the rest of `units` and `pendingReinforcements`, into
   `run.army.orgs[orgIdx]`: f23, f24 = 1, f14 = men (`menAtRemoval` when set). Put `DEVIATION (#191)` at the
   removed-slot read. Then `aggregateBrigade` at scale 3 (`roundHalfAway`). Called first in `closeEndedBattle`.
   Tests: McDl 1095 (`writeback_corpus.py --model`), an exited unit, a trapped unit.
2. #190 Z (zero f23 for orgs no unit names), if Z or G is chosen.

**Lane D, growth** (**new** `rules/campaign_growth.{h,cpp}`, `rules/campaign_interlude.{h,cpp}`,
`shell/campaign_flow.cpp`, `shell/headless_battle.cpp`, `shell/screens/battle_screen.cpp`):
1. #202: `runHospitalPass` records heal Δ, the promotion's Δu6..u8 and newly-out in `InterludeReport`.
2. Inputs: `lyear` and `totalTurns` in `endedBattle()`.
3. `growArmy`: propagation; the leader loop (scale/level table, counts, #194 per the ruling, non-finite → 0);
   `004ab0f0`; the org loop `004aae70` (the T table, loss, Δ9); the deltas added. G's gate if chosen. Reuse
   `leaderOrgIdx`, `orgHasUnit`, `attachedCommanders` (exported), `firstOrgWithId` and `roundHalfAway`. Tests:
   rows hand-computed from PI §3 with a scripted `Rng`; draw counts.
4. Hooks: `continueAfterHospitalReport` and `playCampaign`, between the hospital pass and the reload.

**Integration (after A, C and D merge):**
1. Re-record the baselines that move once growth draws (§1.1).
2. Run one headless chain, e.g. 63_TENN or BULLRUN, and log each battle's end counters and each commander's n.
   This is the only end-to-end check that growth runs with a non-zero n. It also replaces §3's modelled c = 4 with
   measured counters.

Lanes A to D share no file after the seam:
- C reads A's fields, and C's tests set them directly.
- D reads the f23 that C writes, and D's tests set f23 directly.

Lane B is small and can fold into A, in order after A1.

## 5. Issue drafts (outside the agreed scope)

1. **The port seeds dug-in from `.UDT` field 26; the original reads field 25.**
   - `00405ff0` case 0x19 → `+0xd0` (`40633c`). The port's `kDugInFlagsField` is 26, which is always 0.
   - 1,862 units in the shipped scenarios start dug in in the original (BULL1 Boone's Sharpshooters: oracle
     `+0xd0` = 1 at turn 1). None do in the port: its only load-time seed is `makeBattleUnit`. The other
     `dugIn` writes are in-play orders, combat and movement, and the save restores its own flag.
   - Fix: read field 25 (`rules/battle_state.cpp`). Evidence: pins-gaps §2.3.
2. **Ruling: regeneration gives unhurt regiments a phantom loss or gain in campaign growth.**
   - At regiment scale, in battles 2+, `004acd40` redraws each regiment's f13. The unit keeps its `.UDT` men
     (`004ad3b0` copies none).
   - About 20% of unhurt regiment units take a −1/−2 Experience penalty, and about 48% get +2 Quality and a pull
     away from the side's target.
   - Faithful, or measure the loss against the unit's starting men? Evidence: pins-gaps §2.4,
     `regen_loss_corpus.py`. It closes pins-reload §15 item 3.
3. **`004ae240` is not ported: f24 is never rebuilt at a battle load.**
   - The original zeroes every org's f24 at each battle load, then marks the battle's unit orgs (level 2) or
     brigades (level 3) (pins-reload §7). The port keeps the file's f24, or the merge's stale one.
   - PR 3's Armory readers (`004ae460`, `004ae6f0`, `004ae830`) need it. Port it with PR 3.
4. **PR 3 note: `004cdf50` resets the org-delta "dismissed" flag (`+8`) for rows 0..99 only** (`cmp eax, 0x4b0`,
   `4cdf66`).
   - Check whether a later org's flag can survive an Armory reopen.
   - Evidence: pins-gaps §2.1.

## 6. Rulings and choices the plan needs

1. **#194** (Andy): faithful, with a rule for leader rows past 3000; or a fix, (i) or (ii). §3.
2. **#190 option** (plan, under Andy's "fix"): G (recommended) or Z. §2.7.
3. **The `48cd74` attacker-5 record** (coordinator): faithful men (recommended) or 0. §2.6.
4. **Save keys** under v7, or a version bump (coordinator). §1.5.
