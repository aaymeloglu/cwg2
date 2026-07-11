# Campaign & save lane — campaign flow, army carryover, save/load entry points

Maps the campaign sequencing (Campaign.c / Parse.c / the victory-screen advance),
the between-battles army carryover (Stage 8's core), and both save families
(INI save-set and binary `.scn`/`.sav` container). Addresses and paraphrase
only; no decompiled bodies.

## The campaign flow

```
campaign select (Pc_games/Pc_choice, ui lane)
  └─ campaign_StartSelectedGame 004d72d0: chdir campaign dir,
     g_IsCampaignGame=1, battlenum=0, loader_ReadCmpCampaign → g_CampaignInfo (00517a70),
     campaign_ReadBtlFirstBattle 004a6810 (first "#Battle" row of the .BTL),
     read that battle's .SCF metadata
battle plays out (state/combat lanes)
  └─ state_AdvanceTurnLocal 004c4050 → campaign_FinishBattle 00458d30
       ├─ campaign_CarryoverBattleStats 00458f60   (army carryover, below)
       ├─ campaign_AutosaveCampaign 00459a10 → camp%04d.sav (binary autosave)
       └─ phase 0x3d7 (campaign summary, state.md's 0x3d* range)
victory screen (0042d020, Pc_gener.c wndproc — ui lane, campaign logic plated)
  ├─ battlenum++ ; campaign_ReadBtlNextBattle 004a6590 (outcome 1..5 → next stem + value col)
  ├─ value ≠ 99999 → campaign_ReadEndBattleText 004aa330 (campaign .TXT id lookup)
  ├─ campaign_PickNextBattleName 004aa150 → g_NextBattleName 005178d0
  └─ sentinel → phase 0x3db (campaign end) | >1 token → 0x3e3 (battle choice) | else 0x3d8
next-battle interlude (0042d6a0 ui driver)
  └─ campaign_RunNextBattleInterlude 00459790:
     campaign_SetupNextBattle 004804a0 / campaign_SelectBattle 00480210
     (data.dat battle table → "scenario\<file>.scn"), phase 0x3e0 screens,
     then 0042c4a0 → save_ReadScnFile 0041e500 loads the battle → phase 0x3a0
```

**Resuming a saved campaign/game:** binary family — the load path
(Pc_games `004ddb60`, ui lane) calls save_LoadGameBinary `0049e070` →
save_ReadScnFile (mode 1), whose session block (save_ReadSessionBlock
`0049e2d0`) restores g_CurrentTurn/g_CurrentPlayer/g_CurrentPhase directly.
INI family — the game-select confirm handler `004d6cb0` (also `004dcee0`/
`004dd9f0`, Pc_games) calls save_ReadGameIniSet `0040bfa0` and then expects
g_CurrentPhase back in 0x3a0/0x3a1 (state.md's in-battle turn phases).

Two sequencing data sources coexist and are **both** live:
- the campaign's `.BTL` names the *next battle stem* per outcome
  (campaign_ReadBtlNextBattle / campaign_ReadBtlFirstBattle);
- `data.dat`'s `[Campaign]`/`[Battle]` tables (loader_ReadDataDat 0047f660,
  Task 10) map a battle id/stem to its `.scn` **DataFile** and date
  (campaign_SelectBattle 00480210, campaign_FindBattleById 004803e0, with the
  `campaign_battle_info` asserts naming the original symbol).

### btl.md cross-checks (two open questions resolved)

- **Value column (btl.md "meaning of 99999 unresolved"):** resolved. 99999 =
  "no end-battle text". Any other value is an **id into the campaign's
  `End_battle_text` `.TXT`** (`id\ttext` rows — exactly 63_TENN.TXT's shape,
  cmp.md): the advance (0042d020) calls campaign_ReadEndBattleText 004aa330
  ("%s.txt") and shows the row in dialog 0x66. Shipped campaigns almost never
  use it, which is why the corpus only shows 99999.
- **`#BattleN` rows:** not merely skipped comments — they are the **seek
  markers**: campaign_ReadBtlNextBattle seeks "#Battle%d" for the current
  battle number before matching the row, 004a6810 seeks the first "#Battle".
- **EC / multi-scenario:** handled by the caller: g_NextBattleName is compared
  against end sentinels (0042d020, 004f0ed4/d8/dc region) → campaign-end phase;
  campaign_CountNameTokens > 1 → the Pc_choice battle-choice screen (phase
  0x3e3, 00459f20 lists "hist_indices"/"alt_indices"); the side-dependent pick
  is campaign_PickNextBattleName (loser side via g_CampaignSideFlag ⨯
  g_BattleOutcome <3/>3).

## Army carryover (Stage 8's core) — it is NOT .MRT

The task brief assumed a ".MRT roster read/write pair"; **mrt.md already
pinned `.MRT` as the 640×480 campaign-overview image** (IFF PBM), and nothing
in this lane touches it as data (loadsave.mrt/default.mrt at 004d7ba0 are the
load/save screen backdrops, state lane). The real carryover mechanism:

1. **In-battle tables** g_UnitBattleData (0xc8/rec, combat.md) and
   g_CombatLeaderTable (0x68/rec) hold the campaign army during play.
   **UNTESTED against Stage 6 Task 4.6's dyntrace finding (2026-07-11,
   cross-link)**: that pass found Combat.c's attack-RESOLUTION engine (the
   one thing that would read g_UnitBattleData's own combat-stat fields) is
   dead code for a real STANDALONE battle — see combat.md's "Dyntrace
   2026-07-11" section, SCOPE note. That dyntrace session never exercised a
   campaign battle, so this line's "hold the campaign army during play"
   claim is NEITHER contradicted NOR independently re-confirmed — it may
   still be exactly right for campaign mode specifically (a real, distinct
   code path from the standalone-scenario one that dyntrace pass tested),
   or campaign battles may turn out to route through the same live
   DRL/roster engine standalone battles do, with THIS line's "in-battle
   tables" framing being the one that's stale. **Stage 8 must retest this
   assumption against a real campaign battle before relying on it** — do
   not assume either the old campaign.md reading or the new combat.md
   dead-code verdict carries over without checking.
2. **Carryover copies** g_CarryUnitTable/g_CarryLeaderTable/g_CarryWeaponTable
   (004f39d4/d8/dc + counts 004f39c8/cc/d0) shadow them; battle events that
   must persist write both (e.g. leader replacement 0042dba0 mirrors every
   store).
3. **At battle end** campaign_CarryoverBattleStats 00458f60 mutates the army:
   - unit XP: one d100 per casualty tick vs XP byte (+0x60), +1 on success,
     **budget 3 per battle (5 once DAT_005f4f1a ≥ 30)**, cap 99
     (campaign_RollUnitExperience 00459080);
   - leader stats +0x2e/+0x33/+0x35: d100 roll of 1/2 *lowers* the stat,
     roll ≥ stat raises it under the same budget (00459100);
   - leader fate roll on +0x3c: wounded (severity negated), or killed/removed
     (0xff/0xfe + flag +0x3f, removal via 00429310) (campaign_RollLeaderFate);
   - fallen leaders' placeholder names replaced from the default-name table
     PTR_004f38b0..c4 (00459320/00459510).
   These are rng_RandGame consumers 00459080/00459100/00459590 — the
   Campaign.c game-stream callers rng.md flagged.
4. **Persistence** is the binary autosave: campaign_AutosaveCampaign 00459a10 →
   `common\savegame\camp%04d.sav` (first free index, campaign_BuildNextCampSavePath).
   On loading the next battle, save_ReadScnFile restores the carryover tables
   from the container and campaign_RestoreBattleTables 004598d0 copies them
   over the live tables (counts → g_NumLeadersInDb 005f290c /
   g_NumWeaponsInDb 005f4150).

A **third unit record layout** surfaced here: the campaign unit DB
g_UnitDbTable 005f3e1c (0x66-byte records, count g_NumUnitsInDb 005f4148,
"in db" assert family) — distinct from the loader roster (0xf8, 007d0fc0) and
the on-board table (0xc8, 005e067c). combat.md's DRL twin hazard extends to a
triple for Stage 8. **Cross-link (Stage 6 Task 4.6, 2026-07-11)**: combat.md's
"Dyntrace 2026-07-11" section found the on-board table (0xc8) dead for a
standalone battle's attack resolution specifically — see that section's SCOPE
note and this file's own §1 note above. Whether that carries into campaign
play, where this section's own text treats the on-board table as live army
storage, is exactly the retest Stage 8 needs to do first, before extending
either verdict to the third (campaign DB) layout.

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
found anywhere in the corpus"): the campaign flow loads battles *only* through
this loader (0042c4a0 → 0041e500 mode 0), never through the `.NSC` text
family. Campaign (`camp%04d.sav`) and modem (`modm%04d.sav`, 00458960)
checkpoints use the saved-game mode. The File-menu save/load dialog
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

**Format docs deliberately not updated:** the btl.md (value column, #BattleN
markers) and data-dat.md (`.scn`) resolutions are recorded here only; the
`docs/formats/` edits are deferred to Task 19's formalization pass (unlike
Task 10's in-commit tmd.md fix, these touch multiple docs and the .scn
finding needs the install-tree verification below first).

## Open questions / handoffs

- **Where do `.scn` files come from?** None ship in the iso capture; the
  campaign flow requires them (`scenario\<DataFile>` paths). Either the CD
  layout (`common\` tree, install-path config 004a0c60:
  ScenarioPath/CampaignPath/SaveGamePath/CDRootPath) holds them, or the
  in-game editor writes them ("Saving scenario" mode of 0041e200). Stage 8
  blocker-grade question: **verify against a real install tree.**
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
- DAT_005f4f1a (carryover budget threshold, <30 → budget 3 else 5): which
  counter is it — battles played? Not pinned.
- The interlude snapshot **A** set (004f39bc/c0/c4 + counts 004f39b0/b4/b8,
  freed by campaign_FreeInterludeTablesA) — who fills it was not located;
  the carryover (B) set 004f39d4.. is the load-bearing one.
- g_CampaignSideFlag 004ed15c semantics (side vs historical-variant flag) —
  tentative; affects only the multi-token pick order.
- Echelon 99999 sentinel (00408b70) untouched here — Phase 3/Task 19 as
  planned; the .BTL 99999 is unrelated (end-battle-text id sentinel).
  (Since resolved in Task 19 — see udt.md/org.md: the field is a plain
  UNITTYPE id, no sentinel fallthrough; the "echelon sentinel" reading was
  refuted.)
