# Stage 40 (campaign PR 2): the army carries, and the hospital report

Andy, 2026-12-04: full campaigns including the Armory. PR 1 (playable campaigns, #188) is merged. PR 2 was split
by Andy's ruling: this PR carries the army and adds the hospital report. PR 2b adds experience (#140, #172,
growth). PR 3 is the Armory.

Process of record: `CLAUDE.md`. Pins, committed and cited by section, in `re/export/stage40-evidence/`:
`pins-reload.md`, `pins-interlude.md`, `pins-writeback.md`. Stage 39 pins remain cited where these do not supersede
them (pins-reload §14 and pins-interlude §6 list the corrections).

## Scope

In:
- **The campaign army.** The org and leader tables carry from battle to battle, in table order. Battle 1 seeds them
  from its files.
- **Battle end (result screen, second click).**
  - Fold the ended battle's leader and org state into the army.
  - Clear the posts held by mid-battle stand-ins (`004adf70`'s org pass).
  - Run the hospital pass `004ab480`: heal rolls, the report table, promotions, returns to duty, temporary
    commands, deaths and retirements with the 640 rename, and new hospitalisations.
- **The hospital report screen 0x3d8.** Its done click leads to the Armory pass-through.
- **The Armory pass-through** (pins-reload §9): command 0 runs the reload. There is no Armory screen in PR 2.
- **The reload `004aa7d0`.**
  - The org merge and the leader merge, with the commander and pool relinks.
  - The vacancy fill, with no units.
  - Regeneration of regiments from their brigades.
  - The org→unit copy.
  - Then the briefing.
- **Battles 2+** load only the map parts from files (`004057a0`). The roster is the carried army.
- **Leader state:**
  - the minted flag (`+0x98`);
  - the wounded-this-battle flag (`+0x94`, set at the `00462cf0` sites; closes ledger S15-C3);
  - the home org id (`+0x84`);
  - the mint's name, `"<suffix> Leader #k"`.
- **Save version 7:**
  - the army, both tables whole and in order, as of this battle's load;
  - the new leader fields.
  A battle-2+ save restores the battle from the carried set, not the files.
- **Deviations ruled by Andy:**
  - #189: a death or retirement appoints a proper replacement instead of reinstalling a vacated stand-in.
  - #192: the merge clears a new commander from the spare list he is actually on.

Out:
- **PR 2b:**
  - the per-unit combat counter (#140);
  - men at removal (#172);
  - the write-back's unit pass and the level-3 brigade aggregate (`004ae1d0`/`004ae0a0`);
  - growth `004aab80`;
  - deviations #190 and #191.
- **PR 3:** the Armory screen, purchases, dismissals and funds, and f24 for the Armory's lists.
- **Old saves:** campaign saves from PR 1. Andy has made none, so every v6 campaign save is refused with a notice.
  Standalone v6 saves still load, with the new leader fields defaulted (pins-writeback §9 (a)).
- **Filed, not ported:**
  - #193, the in-battle Hospital Report menu item (Ctrl-H);
  - #194, the growth roll count's org[leader index] read (for PR 2b);
  - #195, org table capacity;
  - #196, the notes rewrite.

  pins-interlude §11 drafts 2 and 4 and pins-reload §17 draft 3 are quirks inside ported code. They are ported
  faithfully, and each site carries a comment.

**PR 2's known gaps, stated in the PR:**
- Formations' ratings do not grow or decline between battles.
- The units' combat counter is not tracked.
- Surrendered and destroyed units are not yet recorded in their formations.

## Design decisions (coordinator)

**One army, two forms; the hospital pass runs on the battle form.**
- `CampaignArmy { std::vector<OrgRecord> orgs; std::vector<LeaderRecord> leaders; }` on `CampaignRun` is the carried
  form, saved in v7. It mirrors `g_OrgTable`/`g_LeaderTable`.
- `BattleState` is the working form during a battle. It is built over the whole army in table order, so army index
  == `BattleState` org and leader index (pins-reload §8).
- At battle end, the order is:
  1. the stand-in vacate, on the parked `BattleState`;
  2. the hospital pass, on the same `BattleState`;
  3. one fold, which copies the battle-mutable fields back to the army index for index and appends any mints.

  Heal and promotions write availability and rank, and the tiers read them between fills. Running on one form
  means nothing has to be resynced mid-pass. Fields `BattleState` does not hold stay on the records; the pass
  reads names and static columns from them.

**The tier chain's two new callers.** Both run the existing Stage 15 tier chain (`rules/leader_replacement.*`) through
an org-index entry whose apply is `004ad510`'s: f18 filled if empty, no unit written. Do not fork the tiers.
- **The hospital pass fill (`004ad5b0`)** runs on the parked `BattleState`, whose units are still present, as
  `g_NumUnits` is not yet zeroed.
- **The reload fill (`004ad4d0`)** builds one transient `BattleState` from the merged army with no units, so has-unit
  is false everywhere. It runs the fill, then folds back.

**#189, "a vacated post is vacant" at every reader.** The original's vacate clears only the ids, and all eight of
`004ab480`'s commander-index reads plus the promotions' f18 index then see the dropped stand-in (pins-interlude
§12.1). The port clears the indices too (`commanderIdx`/`u18LeaderIdx` = −1). As a result:
- deaths and retirements fill the post properly, which is Andy's ruling;
- report lines 632, 633 and 639 no longer name the dropped stand-in;
- promotions skip the vacant post.

One `DEVIATION (#189)` covers all three, and the change to the report text is stated in #189.

**RNG.**
- The interlude and the reload draw from the ended battle's `Rng`, moved onto `CampaignRun` at the result screen's
  second click. The 651 save already carries that state, so a resume replays the same heal, promotion, mint and
  regeneration draws.
- The port matches the order, count and modulus of the original's `rng_RandCrt` draws, not its values (rng.md port
  bound 7).
- A CRT-backed `Rng` (the MSVC LCG hoisted from `stat_roller.cpp`) exists only to test against
  `reload_corpus.py --vector`.

**When the army is snapshotted.** The army saved in a battle-2+ save is the army as of that battle's load, after
regeneration and the copy. Regeneration is random, so it cannot be recomputed. The fold at battle end reads the
live `BattleState`.

## Seam (coordinator, before the lanes fork; it compiles and links with default bodies)

- **`gamedata/roster.h`:** the typed fields of pins-reload §11, declared and defaulted:
  - `OrgRecord`: f6–f11, f13, f14, f21–f24, a fixed four-slot pool, and a mutable name;
  - `LeaderRecord`: f9, f13, f15, minted;
  - `UnitRecord`: stat10, stat11, supply.
- **`rules/battle_state.{h,cpp}`:**
  - `LeaderState`: `minted`, `woundedThisBattle`, `homeOrgId` and `name`. `name` holds a mint's built name;
    a file leader's comes from its record.
  - `UnitRecord`'s typed stats are read in `makeBattleUnit`.
  - `buildBattleState` seeds every new field (`homeOrgId` from `.LDR` f12, the rest from their columns or defaults).
  - The seam owns these seeding edits, so no lane edits `battle_state.cpp`. An existing test must still pass
    unchanged.
- **`rules/campaign_army.h`:**
  - `CampaignArmy`;
  - `seedArmy`;
  - `reloadRoster`, which takes the army, the next stem's files, the player side, the weapons and an `Rng`, and
    returns the units;
  - `mergeOrgs`, `mergeLeaders`, `fillVacancies`, `regenerateRegiments`, `copyOrgToUnits`.
- **`rules/campaign_interlude.h`:**
  - `runHospitalPass(BattleState&, const CampaignArmy&, const InterludeInputs&, Rng&)`, returning
    `InterludeReport{text[2]}`;
  - the org-index tier entry (in `rules/leader_replacement.h`).
- **`rules/campaign_writeback.h`:**
  - `vacateStandIns(BattleState&)`;
  - `foldBattleIntoArmy(CampaignArmy&, const BattleState&)`.
- **`rules/campaign_run.h`:**
  - `CampaignRun::army`;
  - `CampaignRun::endedBattle`, which is transient and parks the ended `BattleState`, its `Rng`, the scenario
    level, and has-unit;
  - `CampaignRun::report`, also transient.
- **`shell/game_phase.h`:** `GamePhase::HospitalReport`. **`shell/screens/hospital_report_screen.h`:** placeholder.
- **`gamedata/game_set.h`:** `loadScenarioSet` split declared as `loadScenarioMap` + `loadCampaignBattleSet`.
- **`engine/CMakeLists.txt`:** every new source and test file listed.

A lane may extend a seam header it owns. A change to a header another lane consumes is told to the coordinator, who
relays it.

## Lanes

Four lanes, each in its own worktree, forked from the seam commit.

### Lane A — army records, merge, regeneration, battle-N load

Files:
- `gamedata/roster.*` (the loaders fill the typed fields)
- `rules/campaign_army.*`
- `rules/rng.*` (CrtRng)
- `gamedata/game_set.*` (the split)
- their tests
- `re/notes/deviations.md` (#192 row)
- `docs/formats/org.md`/`ldr.md` (the typed fields)

Tasks:
- **A1. Typed fields** filled by the loaders from the columns pins-reload §11 names. The pool becomes a fixed four
  slots. Nothing downstream reads `raw` for these any more.
- **A2. `mergeOrgs` / `mergeLeaders`** (pins-reload §2, §3).
  - The update arm's exact refresh and keep sets.
  - The replace and append arms.
  - The commander relink table, including the append arm's take.
  - The pool relink, with its duplicate entries ported faithfully.
  - Leader merge: first match; a minted leader is replaced whole.
  - #192: the pool-hit branch clears the actual holder's slot. `DEVIATION (#192)` at the site.
- **A3. `fillVacancies`** (pins-reload §4): table order, `g_NumOrgs` read live. It calls lane B's army-level tier entry
  with has-unit false. Until lane B merges, the seam's default body is a no-op, and A's tests stub it.
- **A4. `regenerateRegiments` + `copyOrgToUnits`** (pins-reload §5, §6).
  - Brigades in table order; regiments as `0046c0f0` collects them.
  - The draw order and moduli of §12. Pre-clamp sums; `roundHalfAway` (reuse).
  - n == 1 is a straight copy with f8 := 99.
  - The weapon draw is in the compact weapon index: the numeric WEAPON.TXT rows. A new helper, not the SpreadTable
    row.
  - Supply = the weapon's Full Supply.
- **A5. `reloadRoster`** (pins-reload §1): the exact order of merges, resolves, fill, `.UDT` read, regeneration and
  copy.
- **A6. Battle-N load** (pins-reload §8):
  - `loadScenarioSet` splits into `loadScenarioMap` + the roster part; battle 1 and standalone battles call both.
  - `loadCampaignBattleSet(paths, manifest, army, units)` resolves the roster over every army record.
- **A7. Corpus and vector tests:**
  - pin `reload_corpus.py --counts`: KernH → McDl1 and the TOTAL/CAPACITY lines;
  - a CrtRng-seeded digest test against `--vector` for KernH → McDl1.

  The script is the pin author's model, not the original, and two modelling bugs were already found in it. These
  tests prove the port matches the model; lane A's reviewer checks the model against the bytes once.

  If KernH → McDl1's fill mints (A3), the digest cannot pass against the stubbed tier entry. Either gate that test
  for merge, or pick a transition with no mint.

### Lane B — leaders and the hospital pass

Files:
- `rules/leader_replacement.*`
- `rules/campaign_interlude.*`
- `gamedata/branch*` (`targetRankId`)
- their tests
- `re/notes/deviations.md` (#189 row; lane A adds #192 in a different row, so the coordinator merges both)

Tasks:
- **B1. Leader state in battle** (pins-writeback §6):
  - `minted` is set in `tier6Mint`.
  - `woundedThisBattle` is set at the three `00462cf0` bands. Close ledger S15-C3.
  - `homeOrgId` is seeded from `.LDR` f12 and maintained where the port changes which org names a leader.
    `leaderOrgIdx` becomes `firstOrgWithId(homeOrgId)`. In-battle behaviour must not move: the existing replay and
    melee tests stay green.
  - The mint builds its name (pins-interlude §2.7).
- **B2. The org-index tier entry** (pins-interlude §8): an org-index refill with `004ad510`'s apply, on a given
  `BattleState`. Lane A's reload fill builds its transient state and calls it.
- **B3. `runHospitalPass`** (pins-interlude §2, §5):
  - the seven passes, in order, over the parked `BattleState`;
  - the RNG order of §5 items 1–3;
  - the nine condition strings and the 15 sentence ids by resource id;
  - promotions with the BRANCH target rank and nine `% 3` draws, including suppressed lines;
  - the 640 rename predicate;
  - `+0x94` cleared at the end.
  - #189, as in the design decisions: every reader sees a vacated post as vacant. Deaths and retirements fill it
    through B2. `DEVIATION (#189)` at the sites.
  - Report text for both sides. Only the human side's is shown.
  - The leader `+0x9c` attachment flag: check once whether the port's state already reflects the in-play detach.
    Port it faithfully if it does. Otherwise tell the coordinator, who may need a ruling.
### Lane D — the hospital report screen

Files:
- `shell/screens/hospital_report_screen.*`
- `ui/font_atlas.*` (the carve)
- its tests

It consumes only `InterludeReport`'s text, from the seam.

- **D1. `HospitalReportScreen`** (pins-interlude §4, pins-screens §2.5):
  - `hospital.lbm`, music Grace (id 12);
  - the font carve `{0,0x41,0xe0,0x5d,16,14,14}`;
  - the 71,45 to 622,429 panel, 27 lines a page, the +180 tab anchor and the wrap rule;
  - the arrows and done, with the same rules as `CampaignEndScreen`;
  - render tests.
  - Reuse `ReportScreen`'s backdrop and done handling, and `CampaignEndScreen`'s scroll and wrap.
  - The done click calls the shell's continue (lane C's, from the seam).

### Lane C — battle end, flow, save

Files:
- `rules/campaign_writeback.*`
- `rules/campaign_run.*`
- `shell/campaign_flow.*`
- `shell/screens/battle_screen.cpp` (the capture at click 2)
- `shell/save_file.*`
- `shell/battle_restore.*`
- `shell/screens/load_save_screen.cpp`
- `main.cpp` (factory case, headless chain)
- `shell/headless_battle.*`
- their tests

Tasks:
- **C1. `vacateStandIns` and `foldBattleIntoArmy`** (pins-writeback §1 org pass, §6):
  - the vacate clears minted leaders' posts on the `BattleState`, ids and indices (#189);
  - the fold copies the battle-mutable leader and org fields index for index, and appends mints.
  - No unit pass (PR 2b).
- **C2. Flow** (pins-interlude §1 table):
  - At click 2, park the ended battle on `CampaignRun`, capturing the scenario level before `advanceCampaign` moves
    the stem.
  - `kNextBattle`: vacate → hospital pass → fold → `HospitalReport`.
  - `kChoice`: the same, run in `commitCampaignChoice` after the pick.
  - `kCampaignEnd` is unchanged.
  - Hospital done → reload (lane A) → `loadCampaignBattleSet` → briefing.
  - Battle 1 seeds the army from its files.
- **C3. Save v7.**
  - The army sections (`writeNumberedSections`, reuse) and the new leader fields.
  - Battle-2+ restore builds the carried `ScenarioSet` from the saved army and its `.UDT`.
  - The v6 rules from Scope: every v6 campaign save is refused, and a standalone v6 save loads with defaults.
  - Round-trip tests.
- **C4. Headless chain** (#176's driver): `--campaign` runs the fold, the hospital pass and the reload, so a
  three-battle chain exercises the whole carry.
- **C5. E2E:**
  - main menu → Bull Run → battle 1 → 651 No → result → hospital report → briefing 2, with the carried leaders
    visible;
  - save in battle 2 → load → the same army;
  - a 651 save in battle 2, resumed, ends with the same army as the straight-through run. This tests the run-once
    rule and the RNG decision together.

## Verification

- Unit tests per task.
- **Lane A:** the corpus counts and the `--vector` digest. These are the fidelity review for the merge and the
  regeneration.
- **Lane B:** hand-built rows for each `004ab480` section, with a scripted `Rng`, and the rename predicate checked
  against `interlude_corpus.py`'s candidates. The reviewer checks §2's bytes for the content logic, since no dump
  covers the interlude.
- Render tests for the hospital report.
- Mutation checks, scripted, a handful per gate:
  - the update arm's refresh set;
  - the append take;
  - the #192 and #189 fixes;
  - the regeneration n == 1 branch;
  - the heal threshold 61;
  - the promotion gate;
  - the v7 version gate.
- The headless chain over at least three battles, both sides, of two campaigns.

## Order

Seam → lanes A, B, C and D in parallel → one reviewer per lane (fidelity and quality) → merge A, B, C and D into
`stage40-carryover` → whole-stage fidelity audit → PR. Andy merges.
