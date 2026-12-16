# Campaign & save lane — campaign flow, army carryover, save/load entry points

Maps the campaign sequencing (Campaign.c / Parse.c / the victory-screen advance),
the between-battles army carryover (Stage 8's core), and both save families
(INI save-set and binary `.scn`/`.sav` container). Addresses and paraphrase
only; no decompiled bodies.

## The campaign flow

Only the `.CMP` flow below is live. The `Data.dat`/`.scn` campaign family
(`g_GameType` 10..15) is a vestige: see "The vestige" under Army carryover.

```
campaign select (Pc_games/Pc_choice, ui lane)
  └─ campaign_StartSelectedGame 004d72d0: chdir campaign dir,
     g_IsCampaignGame=1, battlenum=0, loader_ReadCmpCampaign → g_CampaignInfo (00517a70),
     campaign_ReadBtlFirstBattle 004a6810 (first "#Battle" row of the .BTL),
     read that battle's .SCF metadata → phase 0x3e2
battle 1: loader_ReadNscScenario 00405080 ("<stem>.nsc")
battle plays out (state/combat lanes)
  └─ battle end 004bf710 → 004c0750 → 004c0800: campaign → modal string 651
     (Yes: save_WriteGameIniSet, the only campaign checkpoint) → phase 0x3d7
victory screen 0x3d7 (0042d020, Pc_gener.c wndproc — ui lane, campaign logic plated)
  ├─ battlenum++ ; campaign_ReadBtlNextBattle 004a6590 (outcome 1..5 → next stem + value col)
  ├─ value ≠ 99999 → campaign_ReadEndBattleText 004aa330 (campaign .TXT id lookup)
  ├─ campaign_PickNextBattleName 004aa150 → g_NextBattleName 005178d0
  └─ EC/LC/WC → 0x3db (campaign end, no write-back)
     | >1 token → 0x3e3 (battle choice; 0045a550 then runs the next line)
     | else → 004adf70 → 004ab480 → 0x3d8   (army carryover, below)
0x3d8 hospital report 00401000, done → 004aab80 → 0x3da Armory 004cb650
  └─ command 0 → loader_ReloadRosterDatabase 004aa7d0(&g_NextBattleName) → 0x3e2
battle 2+: 00449ba0 → 004057a0 ("<stem>.nsc", map parts only; the roster is kept)
```

`campaign_FinishBattle` 00458d30 (called from `state_AdvanceTurnLocal`
004c4050, `0042b030` and the modem code) runs its carryover `00458f60`, battle
index `++[0x5f3170]` and autosave `00459a10` only behind
`campaign_IsCampaignGame` 00486960, so none of them runs in a `.CMP` campaign
(`re/export/stage39-evidence/pins-flow.md` G1 and finding 2).

**Resuming a saved campaign/game:** binary family — the load path
(Pc_games `004ddb60`, ui lane) calls save_LoadGameBinary `0049e070` →
save_ReadScnFile (mode 1), whose session block (save_ReadSessionBlock
`0049e2d0`) restores g_CurrentTurn/g_CurrentPlayer/g_CurrentPhase directly.
INI family — the game-select confirm handler `004d6cb0` (also `004dcee0`/
`004dd9f0`, Pc_games) calls save_ReadGameIniSet `0040bfa0` and then expects
g_CurrentPhase back in 0x3a0/0x3a1 (state.md's in-battle turn phases).

The next battle's stem comes from the campaign's `.BTL` (campaign_ReadBtlNextBattle /
campaign_ReadBtlFirstBattle). `data.dat`'s `[Campaign]`/`[Battle]` tables
(loader_ReadDataDat 0047f660, campaign_SelectBattle 00480210,
campaign_FindBattleById 004803e0, with the `campaign_battle_info` asserts
naming the original symbol) map a battle to a `.scn` **DataFile**, but they
serve only the vestigial family: `data.dat` has no row for any `.CMP` battle
stem, and no `.scn` ships (pins-army finding 3).

### btl.md cross-checks (two open questions resolved)

- **Outcome text (#186).** 004a6590 reads the token after the chosen name.
  One value uses atoi. With a literal space, 00475560 picks field 0 for the
  Confederate side and 1 for Union. The number of scenario names is independent.
  99999 skips the text in every shipped branch. Otherwise 0042d020 calls
  004aa330 on the BTL filename. The first matching tab-separated ID in
  `<BTL stem>.txt` supplies the message, with bars converted to newlines by
  00474430. Dialog 0x66 precedes all three routes (choice, interlude, end).
  The CMP key `End_battle_text` has no reader.
- **`#BattleN` rows:** not merely skipped comments — they are the **seek
  markers**: campaign_ReadBtlNextBattle seeks "#Battle%d" for the current
  battle number before matching the row, 004a6810 seeks the first "#Battle".
- **EC / multi-scenario:** handled by the caller: g_NextBattleName is compared
  against end sentinels (0042d020, 004f0ed4/d8/dc region) → campaign-end phase;
  campaign_CountNameTokens > 1 → the Pc_choice battle-choice screen (phase
  0x3e3, 00459f20 lists "hist_indices"/"alt_indices"); the side-dependent pick
  is campaign_PickNextBattleName (loser side via g_CampaignSideFlag ⨯
  g_BattleOutcome <3/>3).

## Army carryover

The campaign army is the roster family's org table `g_OrgTable` (`[0x7d0fc4]`,
0xe8/rec) and leader table `g_LeaderTable` (`[0x7d0d04]`, 0xa0/rec). Battle 1
seeds them in loader_ReadNscScenario 00405080, which in a campaign allocates
them at capacity (3000 orgs, 7000 leaders; `004052ea`/`004053be`). They are
never reloaded: each next battle's `.ORG`/`.LDR` is **merged into them by
id** (org f0, leader f0). Units (`[0x7d0fc0]`, 0xf8/rec) do not carry; they
are re-read from the next `.UDT` and take some fields from their org. `.MRT`
plays no part (it is the overview image, mrt.md). Money does not carry: both
battle loaders zero 0x14 dwords from `0x7d0f70`, which holds the Armory funds
`[0x7d0fa8]` (`4054fc..405510`, `4059b4..4059c8`).

**Deviation #195.** The original allocates 3,000 org records (`004052ea`) and
3,000 org deltas. The append in `004ad770` (`004ada1b..004adbbb`) has no
capacity check. A single side 1 route through All_War reaches 2,232 distinct
orgs at VNAV3H, 3,113 at GGULF1 (battle 14) and 3,146 at HARDEE2 (battle 28).
The port grows the army and continues silently. The #195 regression in
`engine/tests/campaign_corpus_test.cpp` follows the battle table through
JONES1 and checks the accumulated IDs after every reload.

Evidence: `re/export/stage39-evidence/pins-army.md` (where the army lives),
`re/export/stage40-evidence/pins-writeback.md`, `pins-interlude.md` and
`pins-reload.md` (each step, from the bytes). Where pins-army and the Stage 40
pins differ, the Stage 40 pins hold.

The route, in order:

1. **Write-back `004adf70`** (`loader_WriteBackBattleRoster`), called at `42d607` (0x3d7 advance) or `45a6f3`
   (`0045a550`, after a battle choice). For every roster unit `004ae1d0` sets
   org f23 `+0xe0` := unit `+0xd4` (the combat counter), f24 `+0xe4` := 1 and
   f14 `+0x8c` := unit men `+0xbc`. A unit deleted in battle wrote its org at
   the delete (`46c6e4`). Then, per org, a commander, f18 or pool id held by a
   minted leader (`+0x98 != 0`) becomes 99999, and in a regiment-scale battle
   (`[0x4ec18c] == 3`) `004ae0a0` re-aggregates each brigade from its
   regiments. No RNG draw, no resolver (pins-writeback §0–§1).
2. **Leader pass `004ab480`**
   `loader_UpdateLeadersAndWriteHospitalReports` (`42d60c` / `45a6f8`). It re-allocates and zeroes
   the leader delta table `[0x516da0]` (7000 × 0x14) and the org delta table
   `[0x516f40]` (3000 × 0xc), and opens `"%s%d.txt"` (`4eb26c`) with mode `wt`
   (`4ed24c`) for sides 0 and 1 in the campaign directory (`4ab568..4ab59d`).
   Then, in order: heal rolls (`004acc40`: leaders with health 1..98 get
   `rand()%100 − 25`; below 61 a leader goes out of action and `004ad5b0`
   refills his org); the Name/Health/Condition table; promotions (org loop,
   `004ac990`, nine `rand()%3` rating draws per promoted leader); returns to
   duty; temporary commands; deaths and retirements (the org's acting
   commander becomes permanent, and a generically named org is renamed);
   new hospitalisations. Every leader's `+0x94` is cleared on exit (`4ac747`).
   Each section writes report lines to the leader's side's file
   (pins-interlude §2).
3. **Phase 0x3d8**, the Field Hospital Recovery Report, is handled by
   `ui_HospitalReportWndProc` (`00401000`). The screen loads the human
   side's file with `state_ReadHospitalReportFile` (`004013b0`). Done
   (command 3) with `[0x4fe538] == 0` runs growth and enters 0x3da (push at
   `401239`). The battle menu's Hospital Report (`0x9cd9`, Ctrl-H; campaign
   only, then `00486980(1)`, `4d234b..4d2399`) re-opens 0x3d8 during the next
   battle with `[0x4fe538] = 1`: the same file, and done returns to the battle
   through `004ddd40`. The port keeps the text in `CampaignRun::report` and
   saves it (Stage 51, #193; `re/export/stage51-evidence/pins-s51-reports.md` §2).
   DEVIATION (#287, deviations.md row 31): the original's file is on disk
   outside its save, so in battle 1 it shows whatever `%s%d.txt` an earlier
   run of the same .BTL left, and after a load the latest file written; the
   port shows an empty panel in battle 1, and a load shows the text saved with it.
4. **Growth `004aab80`** (`loader_ApplyCampaignGrowth`) adds f23 up the org
   tree without clearing it. `loader_GrowCommanderRatings` (`004ab0f0`) rolls
   u7, u8 and u6 for each commander. `loader_GrowOrgRatings` (`004aae70`) then
   updates f10 and f9 for each org. The draw count comes from f23, halved
   and capped at 20. For higher commands the averaging branches first
   divide by the number of subordinate orgs with units (pins-interlude §3).
   `loader_CountCorpsBrigadesWithUnits` (`004ab390`) matches the corps at
   +0x94. `loader_CountDivisionBrigadesWithUnits` (`004ab3e0`) and
   `loader_CountDivisionRegimentsWithUnits` (`004ab430`) match the division
   at +0x9c. All three exclude orgs with +0xd0 equal to 99999.
5. **The Armory** `ui_WeaponsWndProc` 004cb650 (0x3da). Purchases (`004cf560`)
   set the org weapon `+0x5c/+0x60`; dismissals go through `004cea00`. Its
   effects reach the reload only through `g_OrgTable`. Command 0, unless
   `[0x4fe538]` is set and after prompt 399, calls the reload (pins-reload §9).
6. **Reload `loader_ReloadRosterDatabase` 004aa7d0(&g_NextBattleName)**, single
   caller `4cba8b` (pins-reload §1–§6):
   - next `.org` → **org merge `004ad770`**: same id and type → the update
     arm refreshes f6, f7, f13, f14, f15–f17, f21, and f4 for the non-player
     side, keeping the rest; same id, new type → whole-record replace; new id →
     append. Each arm relinks the commander (and f18) and the pool;
   - next `.ldr` → **leader merge `004ad6b0`**: a minted leader's row is
     replaced by the file's, a real one is kept as is, a new id is appended;
   - port only, DEVIATION #201 (deviations row 32): an available leader who is
     some org's f18 but commands no org and is in no pool gives that f18 up
     (to the org's commander, or 99999), so the fill's tier 5 can place him;
   - resolve; **vacancy fill `004ad4d0`**: every org with commander 99999 goes
     through `004ad5b0`, with no units loaded;
   - free the units, read the next `.udt`; **regeneration `004acd00`**: each
     brigade's regiments are drawn around its carried values (6n − 1 draws
     for n ≥ 2 regiments; none for n ≤ 1);
   - **org→unit copy `004ad3b0`**: weapon, leader, cols 7/8 and 10/11 from the
     unit's org; supply := the weapon's Full Supply. Men, col 9, formation and
     position stay the `.UDT`'s;
   - next `.scf` → `[0x4f6178]`; phase 0x3e2.
7. **Battle 2+ load** (`00449ba0`, campaign and battle number ≠ 0) →
   `004057a0`, which reads only `.SCF`, `.MPF`, `.MHX`, `.MLB` and `.TMD`. The
   merged tables, including orgs and leaders absent from this battle, are the
   roster. `004ae240` rebuilds org f24 (pins-reload §7–§8).

Every draw on this route is `rng_RandCrt` 004df000; the order is
pins-interlude §5 and pins-reload §5.

Port: `rules/campaign_writeback.*` (1), `rules/campaign_interlude.*` (2),
`shell/screens/hospital_report_screen.cpp` (3), `rules/campaign_growth.*`
(4), `shell/screens/armory_screen.cpp` (5), `rules/campaign_army.*`
`reloadRoster` (6), sequenced by `shell/campaign_flow.cpp`.

**The vestige.** `campaign_CarryoverBattleStats` 00458f60 (unit XP and leader
stat and fate rolls on the 0xc8 on-board table), the carry tables
`g_CarryUnitTable`/`g_CarryLeaderTable`/`g_CarryWeaponTable`
(004f39d4/d8/dc, counts 004f39c8/cc/d0), the interlude set A
(004f39bc/c0/c4, counts 004f39b0/b4/b8), `campaign_RestoreBattleTables`
004598d0, the autosave `00459a10` and the campaign unit DB `g_UnitDbTable`
005f3e1c (0x66/rec) belong to the `Data.dat`/`.scn` family. None runs in a
`.CMP` campaign (pins-army findings 1–3):
- `00458f60` and the autosave sit behind `campaign_IsCampaignGame` 00486960
  (`g_GameType` 10..15), which only loads write;
- even if called, `00458f60` loops over `g_NumUnitsOnBoard` `[0x5f4e60]`,
  which only the binary `.scn` loader raises (`45f16e`);
- a full-file literal scan finds only reads, frees and zero stores for the
  carry and A sets, so both are always empty;
- `004598d0` is reached only through the dead 0x3d9 screen's `00459790`.

## Save/load — TWO families

### 1. INI save-set (the shipped SAVEGAME/ corpus; sav.md)

- **Write:** save_WriteGameIniSet 0040b510 writes `<stem>.sav` and dispatches
  per-part writers: save_WriteSafState 00408fd0 (.SAF), save_WriteMhxHexGrid
  004142b0, save_WriteLdrLeaders 00407920, save_WriteUdtUnits 00407be0,
  save_WriteOrgChart 00408070, ai_WriteBattleStats (campsum → `.CPS`).
  save_WriteRecentAutosave 0040b4c0 writes the fixed `recent.sav` from
  state_AdvanceTurnCampaign 004bf710 (per-turn autosave).
- **Read:** save_ReadGameIniSet 0040bfa0 (newscen.c) reads the manifest,
  reallocates the roster tables and re-runs the Task-10 loaders on the
  save-local copies, plus save_ReadSafState 0040a990.

**sav.md cross-check — verdict: agrees, with three sharpenings.**
- `.SAV` 9-key manifest: exact match, written in sav.md's order.
- Save-local vs shared split confirmed *mechanically*: the writer emits
  `maplabel=/terrmod=/mapdesc=` **names only** (no part writer runs for them),
  while maphex/leader/unitdata/org get fresh per-save copies — sav.md's
  "delta over shared map assets" reading is exactly what the code does.
- `.SAF` key set: writer/reader cover sav.md's full list; `overview=` is
  write-only here (read at 004d3ff0, loader.md); the four `r_/u_leader_*`
  keys are absent from the writer too — so their absence in the shipped
  TUTOR files is a property of the format's writer, not of those scenarios.
- `.CPS` "always 0 bytes": the campsum slot is written by ai_WriteBattleStats;
  with battle stats empty at save time it produces the shipped empty files —
  the placeholder is an *output* of a real writer, not a stub.

### 2. Binary `.scn`/`.sav` container (SCENARIO.C) — data-dat.md question resolved

save_WriteScnFile 0041e200 / save_ReadScnFile 0041e500 implement a binary
container: 0xd8 header (save_CreateContainerFile 0049a540, FILES.C — type
name + author fields "Chris 1"/"Chris 2"), a 0x94 section-offset directory
(g_ScnSectionOffsets 006027b0), an 0x80 header block, then per-table sections
(units-on-board PLAYEDIT 004021d0/00402050, unit/leader/weapon DBs, strings),
all through checked primitives save_WriteBytesChecked 00485380 /
save_ReadBytesChecked 00485480. Version magic: **9999 = scenario, 0x1381 =
saved game**; saved games append the Saveload.c session block
(save_WriteSessionBlock 0049ea60 / save_ReadSessionBlock 0049e2d0: turn/phase
globals, AI block, hex-flag grid).

This is the **`.scn` format data-dat.md left open** ("manassa1.scn ... not
found anywhere in the corpus"): the vestigial `Data.dat` campaign family
loads its battles through this loader (0042c4a0 → 0041e500 mode 0). The live
`.CMP` flow never does; it uses the `.NSC` text family ("The campaign flow"
above). The vestige's autosave (`camp%04d.sav`) and the modem checkpoint
(`modm%04d.sav`, 00458960) use the saved-game mode. The File-menu save/load dialog
(save_ShowFileDialog 00420050, filter "Save Games(*.sav)", from
state_ProcessMenuCommand) also feeds this family.

## Dispute-rule edits (documented per convention)

- **loader.tsv 00407be0** `loader_ValidateUdtOrgRefs` → **save_WriteUdtUnits**:
  it opens for write, emits the .UDT header + 35 fields per unit; the
  "Bad .udt entry found" message is the *write-side skip* of units whose org
  id no longer resolves. Callers: save_WriteGameIniSet (0040b510) and the
  unannotated text scenario-set writer 004046d0 (writes a `scenario=` manifest
  with the same part writers; "Cannot Open File For Saving" 004ed230 — left
  for a later pass; resolved in Task 21 — tagged save, scenario-set manifest
  writer; see sweep.tsv). The flip's justification is the shard itself (opens for
  write, emits header + rows), independent of the caller set.
- **ai.tsv** 004aa150/004aa330/004aa710 (drlaibrn.c span tag-only rows) →
  campaign: their strings/callers are the .BTL advance, end-battle text and
  outcome setter, not DRL AI.
- **ui.tsv** reclaims: the 00473600–004748a0 unknown span's campaign helpers
  (00474470/004744b0/00474540); DG_FILE.C 00420050 (the save/load dialog);
  PLAYEDIT.C serializers 00402050/004021b0/004021d0/00402260; and
  0049e070–0049e190 — the "unitbox.c module span" label was wrong there, the
  Saveload.c assert (004fac68) shows unitbox.c ends before 0049e070. The 17
  remaining unknown-span rows got their stale "parked pending Task 18" note
  replaced (they are shared misc utils, Phase 3 triage; done in Task 21 —
  re-tagged util).

**Format docs:** btl.md carries the value-column and `#BattleN` marker
resolutions; data-dat.md carries the `.scn` resolution and its vestige status
(Stage 48, #250).

## Open questions / handoffs

- **Where do `.scn` files come from?** None ship, and the `.CMP` flow never
  reads one: only the vestigial `Data.dat` family names them, and `data.dat`
  has no row for any `.CMP` battle stem (pins-army finding 3, pins-flow G1).
  Whether the CD layout (`common\` tree, install-path config 004a0c60) or the
  editor ("Saving scenario" mode of 0041e200) produced them matters only for
  that family.
- **00486250 triage (worklist `savegame\` referencer):** SUPPORT.C
  type-indexed path resolver — maps a file-type code to its subdir
  (data/savegame/speech/cdpics/cdsound/cdspeech/cdvideo/cdmusic...,
  existence probe via 004a02e0; "Unknown file type of %d" assert) — path
  plumbing, not campaign/save logic; its one caller is FUN_004864c0, the
  file resolver campaign_SetupNextBattle uses to locate the next battle's
  `.scn`. Deliberately left row-less (like 004a0c60 above) for a later
  util/synthesis pass.
- Unidentified .scn sections: 0041f030 (0x44/rec, 005f4e3c), 0041ed70
  (0xd/rec, 005f4e54), 0041f170 block, readers 0041ef10/0041efe0/0041f130/
  0041f1e0/0041f3c0/0041f6c0 — table identities for Task 19 types work.
- g_CampaignSideFlag 004ed15c semantics (side vs historical-variant flag) —
  tentative; affects only the multi-token pick order.
- Echelon 99999 sentinel (00408b70) untouched here — Phase 3/Task 19 as
  planned; the .BTL 99999 is unrelated (end-battle-text id sentinel).
  (Since resolved in Task 19 — see udt.md/org.md: the field is a plain
  UNITTYPE id, no sentinel fallthrough; the "echelon sentinel" reading was
  refuted.)

## Vacant posts after a temporary command (#417)

Plan for the hospital pass: keep the #201 restoration for an available
officer. Check both the single-command case and the overlapping commands
that trigger a cycle on the following reload. Keep the tier scan intact.

On BIGEAST side 0 with the ending history decay, Bull2H ends in a draw
on turn 48 (10751/8370). The trace into Cross3 shows B. Kirby (1081)
temporarily leading both Bee's Brigade (1074) and 2nd Division (1046).
The 4th AL (1075) still names him as permanent commander. Its minted
stand-in is gone after the write-back (`004adfb4..004ae049`, #189).

When Bee recovers, `004ac790` reads his temporary commander at `004ac883`
and sends Kirby back to his permanent post before reinstating Bee. At a
vacancy the original reads a stale index. The port's #201 restoration
gave Kirby the 4th AL while he still led the division. On the next
resolve, the last org naming him (`00408d58`, `00408d80`) is the division,
at row 171 after the regiment at row 75. Filling the Shenandoah Army
command promotes Kirby, then Bee, then tries to promote Kirby again from
the regiment. `004635ba` excludes only the current org. `004ad606` recurses
back to the division before installing any of these replacements.

In the port's recursive vacancy branch, the post being handed back still
counts as one command. If the officer also commands another formation,
leave the vacancy for the normal reload fill (`004ad4d0`). The same run
then reaches Wilder4 and the campaign end in ten battles.

### Skipping a promotion that reopens a vacancy (#417)

Both `00462e60` (at `462edd`) and `004ad5b0` (at `4ad606`) refill a
subordinate's home command before installing the promotion. The
`4635ba` exclusion covers just the current command. Deviation 43 extends
the check to earlier vacancies on this same chain. The leader lane
keeps the existing seniority and tie rules, tests a second candidate,
and checks the later tiers when all remaining promotions would loop.

### Returning to a post already being restored (#424)

The ALL_WAR side 1 trace on 56b3ed1 ends after Dalton4h. Slocumb
(20834) is due back at Cobb’s Bn (20155), where Vaught (20443)
is in command. Vaught’s permanent post at Slocumb’s LA Arty (20067)
is held by Slocumb. The trace repeats these two posts from depth 2.

At `4ac883..4ac932`, the game reads the current commander, finds his
permanent post by field 18, then calls `004ac790` again before writing
either command. Its identity test stops a self-return only. That ordering
would loop on the traced state. The trace comes from the port.

Use the promotion search’s set of posts for this single chain. On a
repeat, unwind and install the pending commanders. Cover two and three
posts and retain the existing vacancy and pool tests. See deviation 44.

Replaying the failing build with only the interlude change reproduces
battles 1–12 and the turn-50 major victory at Dalton4h (14376/64937).
The campaign reaches Resaca5 and finishes at Jones2 after 22 battles.
