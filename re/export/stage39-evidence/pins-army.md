# Stage 39+ pins: the campaign army between battles (tables, landing, key)

Labels: **(bytes)** = read this pass from `Cwg2.exe` with `re/export/stage15-evidence/disasm.py` or a full-file
literal / operand scan (`stage38-evidence/scan_cell_refs.py`; root checkout; `gamefiles/WIN95/Cwg2.exe` and the
Wine copy have the same SHA-1, `5d9c0c4a…`); **(decomp)** = Ghidra export `re/export/decomp/` only;
**(corpus)** = shipped data, counted with `army_corpus.py` (below); **(doc)** = `Read_Arm.wri` in the install;
**(inferred)**.

Record layouts used throughout:

- Roster unit `g_UnitDataTable [0x7d0fc0]`, stride 0xf8, count `[0x7d0bd8]`. Fields: `+0x08` org index,
  `+0x64/+0x68` weapon id/index, `+0x6c` leader id, `+0x74/+0x78/+0x7c/+0x84/+0x88` UDT cols 7–11,
  `+0x9c` supply, `+0xbc` current men, `+0xd4` combat counter (#140).
- Org `g_OrgTable [0x7d0fc4]`, stride 0xe8, count `[0x7d0bd4]`. It is allocated once at a fixed
  0xa9ec0 = 3000 × 0xe8 (`405ce1`, bytes). The `.ORG` field → offset map, from `loader_ReadOrgChart` 00406580
  (decomp, `piVar8 = rec+0xe0`) is:

  | Field | Offset | Field | Offset |
  |---|---|---|---|
  | f0 id | +0x00 | f13 | +0x88 |
  | f3 type | +0x54 | f14 | +0x8c |
  | f4 weapon | +0x5c | f15–f17 ancestors | +0x90 / +0x98 / +0xa0 |
  | f5 commander | +0x64 | f18 | +0xa8 |
  | f6 | +0x6c | f19 pool | +0xb0..+0xbc |
  | f7 | +0x70 | f20 level | +0xd4 |
  | f8 | +0x74 | f21 | +0xd8 |
  | f9 | +0x78 | f22 | +0xdc |
  | f10 | +0x7c | f23 (clamped 0..40) | +0xe0 |
  | f11 | +0x80 | f24 (clamped 0/1) | +0xe4 |
  | f12 side | +0x84 | | |

  The resolved indices sit at +0x58 (type), +0x60 (weapon), +0x68 (commander), +0xac (f18) and +0xc0.. (pool).
- Leader `g_LeaderTable [0x7d0d04]`, stride 0xa0, count `[0x7d0ce8]`. Field map in combat.md "Stage 15 T1
  pins". Used here: `+0x54` side, `+0x78` health, `+0x84` commanded org id, `+0x88` org index,
  `+0x90` out of action, `+0x94` flag, and `+0x98`, the **minted** flag (`.LDR` f16). The mint 00462f90 writes 1
  at `463072` (combat.md); f16 is 0 in every shipped `.LDR` row that has the column (corpus).

Helper (this directory): `army_corpus.py PREV NEXT…` diffs the `.ORG/.LDR/.UDT` of two scenario stems by id. The
by-level split and the variant compare in finding 10 are one-off inline runs of the same row reader.

## Answer: which table, which key

**The carry tables are not it.** The campaign army lives in the roster family's **org table `g_OrgTable` and leader
table `g_LeaderTable`**. Neither is reloaded between battles. The next battle's `.ORG` and `.LDR` are **merged into
them by id**: org f0 for orgs and leader f0 for leaders.

The units in `g_UnitDataTable` are **not carried**. They are freed and re-read from the next scenario's `.UDT`, then
take some of their stats from their org. In the shipped campaigns that org is a regiment whose stats are regenerated
from its (carried) brigade (finding 9).

The merged tables survive to turn 1. From the second battle on, the map loader is `004057a0`, which reads only the
map parts and keeps the roster. The gate is `00449ba0`: `g_IsCampaignGame == 0 || g_CampaignBattleNum == 0` →
`loader_ReadNscScenario`, else `004057a0` (decomp). `004057a0` has no store to `[0x7d0fc0]/[0x7d0fc4]/[0x7d0d04]`
or the counts (bytes: the full-file operand scan's hits in 004057a0..00405c20 are reads only).

Battle 1 seeds the tables in `loader_ReadNscScenario` 00405080 (writers `405315`, `4053e4`). When
`g_IsCampaignGame` is set it allocates them at maximum capacity, 0xa9ec0 / 0x111700 (`004052ea`/`004053be`,
pins-sweep), so the merge's appends fit.

- **Match key:** org id and leader id (bytes/decomp: `004ad770` compares `+0x00`, and `004ad6b0` likewise).
- **`.UDT` unit id is not a key.** It is a per-battle slot. In KernH → McDl1–5, all 25–28 shared unit ids point at a
  *different* org (corpus).

The binary-family "carry" set (`g_CarryUnit/Leader/WeaponTable`), `campaign_CarryoverBattleStats` and
`campaign_RestoreBattleTables` are inert for the shipped `.CMP` campaigns (§1, §2.1).

## 0. Headline findings

1. **The carry set (`004f39c8..dc`) and the A set (`004f39b0..c4`) are never filled** (bytes). A full-file literal scan
   for each of the twelve addresses finds only reads, `free`s and zero stores: `00459700`, `00459880`, `004598d0`, and
   reads at `0042dc66..0042dcfd`. No pointer table holds them, and nothing in 0x4f3800..0x4f3a40 is addressed by a
   neighbour. This answers question 4: nobody fills A, and nobody fills B either.
2. **`campaign_CarryoverBattleStats` 00458f60 is dead for `.CMP` campaigns, and gated twice** (bytes).
   - **The gate (pinsFlow and pinsSweep, cited, not re-read).** `campaign_FinishBattle` 00458d30 calls it, the
     autosave and the battle counter `++[0x5f3170]` only behind `campaign_IsCampaignGame` 00486960. That function
     requires `g_GameType` in 10..15, which nothing writes except loads (`0049e346`, `.SAF gametype=` `0040afc6`, a
     modem packet `00456cc7`).
   - Even if called, its loop is empty, for the reasons below.
   - Its loop runs over `g_NumUnitsOnBoard [0x5f4e60]`.
   - The only increment of that count is `inc [0x5f4e60]` at `45f16e`, in `0045f090`. Its other writes are zero
     stores: `40209a`, `402114`, `41f100` and `49f552`, the last storing `ecx` in a block of resets.
   - The only caller of `0045f090` is `402182`, in `save_ReadUnitsOnBoardSection` 00402050. That function's only
     caller is `41e846` in `save_ReadScnFile` 0041e500, the binary `.scn`/`.sav` loader.
   - The shipped campaigns' battles are `.NSC` text scenarios (`SCENARIO/KERNH.NSC` etc., corpus), so the on-board
     table stays empty and the XP/stat/fate rolls never run. Only the 50×50 grid clear at `005e1775` and the two log
     stubs run.
3. **`campaign_RestoreBattleTables` 004598d0 restores nothing.** Its only flag-1 route is
   `00459790 → 0042c4a0(path,1) → 0041e500(path,0,1)`.
   - It copies `g_NumCarryUnits` 0xc8 records into `g_UnitBattleData` (not the 0x66 DB).
   - It *replaces* `g_CombatLeaderTable`/`g_CombatWeaponPwrTable`, and its caller stores the counts into
     `g_NumLeadersInDb` (`41e8a6`) and `g_NumWeaponsInDb` (`41e8d9`).
   - With the carry set empty (finding 1), that path installs **zero units** (`402050`: `ebp` = the restore count
     drives the placement loop at `40211e`) and **zero leaders/weapons** (bytes).
   - The path it loads comes from Data.dat's `[Battle] DataFile` (`*.scn`) via `00480210`. No `.scn` ships, and
     Data.dat has no row for any `.CMP` battle stem (corpus). That route belongs to Data.dat's test campaign (pinsFlow).
4. **The live landing is `loader_ReloadRosterDatabase` 004aa7d0(&g_NextBattleName)** (bytes: single caller `4cba8b`,
   `ui_WeaponsWndProc` 004cb650 command 0, when `[0x4fe538] == 0`). It reads the next stem's `.org`, `.ldr`, `.udt` and
   `.scf` (suffix strings `4ed19c/4ed1c0/4ed1b0/4ed224`, bytes) and ends in phase 0x3e2, the same pre-battle phase
   `campaign_StartSelectedGame` uses for battle 1 (`4d761f`, bytes).
5. **The battle-end write-back is `004adf70`**. It is called from the campaign advance `0042d020` (single next
   battle) and from `0045a550` (battle choice), each followed by `004ab480` and phase 0x3d8 (decomp).

   The between-battle phases are dispatched by `ui_GenericPanelWndProc` 0042c660 (decomp):

   | Phase | Window |
   |---|---|
   | 0x3d7 | `0042d020`, the advance |
   | 0x3d8 | `ui_HospitalReportWndProc` 00401000 |
   | 0x3d9 | `0042d6a0`, armopart.lbm |
   | 0x3da | `ui_WeaponsWndProc` 004cb650, the Armory purchase window |

   For every roster unit, `004ae1d0` writes:
   - org `+0xe0` (f23) ← unit `+0xd4` (the #140 combat counter);
   - org `+0xe4` (f24) ← 1;
   - org `+0x8c` (f14) ← unit `+0xbc` (current men).

   It then vacates org commander, f18 and pool slots held by minted leaders (`+0x98 != 0`). In regiment-scale
   battles (`[0x4ec18c] == 3`) it re-aggregates each brigade from its regiments (`004ae0a0`: sum of +0x88/+0x8c,
   rounded mean of +0xe0, any +0xe4).
6. **`004ab480` is the between-battles leader pass plus the report files** (decomp):
   - Every leader with health 1..98 gets `health += rand()%100 − 25` (clamped 0..99, `rng_RandCrt`, `004acc40`).
   - Below 61 the leader is set out of action and its org is refilled through the vacancy filler `004ad5b0`.
   - It first **(re)allocates and zeroes the two delta tables**:
     - leader deltas `[0x516da0]`: 140000 bytes = 7000 × 0x14;
     - org deltas `[0x516f40]`: 36000 bytes = 3000 × 0xc.
   - It then **writes** the campaign report files `"%s%d.txt"` (`4eb26c`). There is one per side, d = 0/1, and the
     stem comes from `g_CampaignBtlName` via `00474f20`. They go into the **campaign** directory: the path type is 3
     (`4ab48a`), and `loader_BuildDataPath`'s table is spread/scenario/savegame/campaign.
   - **They are written, not read.** The open mode is `"wt"` (`push 0x4ed24c` at `4ab588`, then `call 0x4ddf80`;
     bytes, the string at `4ed24c` is `wt`). This corrects the brief, which said they are read.
   - None ship. `CAMPAIGN/` holds only `<stem>.TXT`, the `End_battle_text` id tables such as `62_EAST.TXT`, which has
     no digit suffix (corpus).
   - (inferred) Their content is leader report lines, one header string per category (`[0x5e11e0]`, `[0x5e11e4]`,
     `[0x5e12f4..fc]`, not resolved). Each line is `"%s %s %s"` at `004fb8f4` = leader name, org name, rank name. The 0x3d8 screen displays them (`state_ReadHospitalReportFile` 004013b0).
   - Read only in part this pass. Its helpers `004acac0` and `004ac990` (the latter draws `rng_RandCrt`) were not
     read, and could hold further leader writes. Roll detail is for the carryover pass.
6b. **Experience growth is `004aab80`** (decomp). It runs on `ui_HospitalReportWndProc` command 3, when
   `[0x4fe538] == 0`, then goes to phase 0x3da. That is after `004adf70`, so it sees the written-back men and counter.
   - First it adds each org's f23 counter into its ancestors:
     - brigade scale (`[0x4ec18c] == 2`): a brigade's counter goes into its division (`+0x9c` index) and its corps
       (`+0x94`);
     - regiment scale: a regiment's counter goes into its `+0x9c` org.
   - **Org growth `004aae70(org, n)`**, n = min(f23/2, 20):
     - **f10 `+0x7c`:** n d100 rolls (`rng_RandCrt`). A roll above f6 gives +1, a 0 gives −1, a 1 gives −2. The sum
       is halved and rounded, then −1 if the loss is over 20% and −1 more if over 40%. Loss = 100 − 100·`+0x8c`/`+0x88`,
       i.e. written-back men against f13. The step is clamped to [−3, 5], or [−2, 3] when total turns < 30. f10 stays
       within 1..99.
     - **f9 `+0x78`:** re-weighted toward a replacement value `T = [0x4fb870 + (side*5 + [0x4ec1d4])*4]`. The table is
       60/53/46/39/32 for side 0 and 55/53/51/49/47 for side 1 (bytes); `[0x4ec1d4]` is unidentified. The new value is
       `(T·(f13 − men) + f9·men) / f13`, +1 if loss < n·0.5 and +1 more if loss < n·0.2. f9 stays within 1..99.
     - The deltas accumulate in the org-delta record: `[org*0xc]` += Δf10, `[+4]` += Δf9.
   - **Leader growth `004ab0f0(leader, n)`**, for each leader commanding its org (org `+0x64` == leader id):
     - n is the org's f23, averaged over its subordinate brigades or regiments (`004ab390`/`004ab3e0`/`004ab430`),
       halved and capped at 20.
     - The same roll scheme moves leader `+0x68/+0x6c/+0x70` (u6/u7/u8), with deltas into the leader-delta record.
   - So **#140's counter and #172's men are the growth inputs.** These are org f9/f10 (unit cols 10/11 via the
     brigade) and the leader ratings. The merge keeps all of them.
6c. **Armory writes (cited for the merge, owned by pins-armory-size)** (decomp):
   - The weapon purchase `004cf560` (in 004cb650) writes org `+0x60` (weapon index) and `+0x5c` (weapon id) for the
     selected org `[0x515478]`.
   - It spends the side's funds, `[0x7d0fa8 + g_CampaignSideFlag*4]`, and moves the weapon stock `[0x516f4c]`.
   - Dismissing a leader (`004cea00`) runs `combat_DrlSelectAndReplaceLeader` and sets org-delta `[+8]` = 1.
   - The merge keeps `+0x5c` for the player's side. It never touches `+0x60`, which the resolver re-derives.
7. **Org merge `004ad770`** (decomp), per next-file org:
   - **Same id and same f3 type** ("update"): the old record is kept. f6, f7, f13, f14, f15–17 and f21 are refreshed
     from the next file. f4 (weapon) is refreshed only when the org's side `!= g_CampaignSideFlag` (inferred: that
     flag is the player's side, pins-flow owns it). **Kept from the campaign:** f8–f11 (+0x74..+0x80), the player
     side's weapon, f22, f23 (combat counter) and f24. f24 is not durable: `004ae240` zeroes `+0xe4` on every org at
     each battle load and sets it for orgs with a unit (decomp; called from `00405080` and `004057a0`).
     For regiment orgs the kept fields are then overwritten by finding 9's regeneration.
   - **Same id, different type:** the whole 0xe8 record is overwritten.
   - **New id:** appended.
   - **Campaign orgs absent from the next file:** stay in the table untouched (Read_Arm.wri's holding corps, doc).
8. **Leader merge `004ad6b0`** (decomp), per next-file leader:
   - Same id and the campaign copy is minted (`+0x98 != 0`): replaced by the file's record.
   - Same id and a real leader: **kept whole**, so health, out-of-action and stats carry.
   - New id: appended.
   - Commanders are then relinked (`004ade50/004adbf0/004addd0/004adc20/004adca0`). The file's commander applies
     unless the leader is unavailable (`+0x90` set or health ≤ 0, giving 99999) or already commands another org.
   - Vacancies are filled by `004ad4d0 → 004ad5b0`, which runs the Stage 15 chain tiers
     `004636b0/004634e0/00463390/004632a0/004631d0/00462f90`.
9. **Units are rebuilt from the next `.UDT`.** `.UDT` men come straight from the file: no org→unit men copy exists.
   - **Regiment regeneration runs after the merge, on the second and later battles only.** `004acd00` and
     `004ad3b0` have one caller, `004aa7d0` (callgraph).
     - `004acd00` calls `004acd40` for every brigade (`+0xd4 == 2`).
     - `004acd40` counts the brigade's regiments with `0046c0f0(brig)`: orgs whose `+0xa4` is the brigade and whose
       `+0xd4 == 3` (decomp).
     - It then **overwrites each regiment org** from the brigade's values:
       - Exactly one regiment: a straight copy of type, weapon, f6, f7, f9, f10, f11, f13 and f14, and f8 := 99.
       - Several regiments: f6, f7, f9 and f10 are drawn around the brigade's value; the weapon is drawn and kept
         only if valid for the type; f11 is capped by the weapon's supply; the men split as f13/n is drawn. All
         draws go through `004ad320`, which uses `rng_RandCrt`.
     - In the shipped data, units sit on regiment orgs and every brigade has regiments. KernH: 31/31 units on
       level-3 orgs, 50/50 brigades with regiments. McDl1: 29/32 units on level 3, the other 3 on levels 1–2
       (corpus).
     - So a unit's stats come from its **brigade**, not its regiment.
   - `004ad3b0` copies into every unit:

     | Unit field | Source |
     |---|---|
     | `+0x64` weapon id | org +0x5c |
     | `+0x68` weapon index | org +0x60 |
     | `+0x6c` leader id | org +0x64 |
     | `+0x74` (col 7) | org +0x6c (f6) |
     | `+0x78` (col 8) | org +0x70 (f7) |
     | `+0x84` (col 10) | org +0x78 (f9) |
     | `+0x88` (col 11) | org +0x7c (f10) |
     | `+0x9c` (supply) | the weapon's full supply, `WEAPON +0x68` |

   - Combined with regeneration, what reaches a regiment unit is drawn around **its brigade's** values:
     - the brigade's carried f9/f10 (cols 10/11) and, for the player's side, its carried weapon;
     - the brigade's freshly refreshed f6/f7 (cols 7/8).

     It does not include men (from `.UDT`), col 9 (from `.UDT`) or the combat counter (decomp).
10. **Corpus, 62_EAST KernH → McDl1..5** (corpus):
    - Every one of KernH's 231 orgs and 249 leaders is in each McDl file. All 231 orgs take the merge's update arm
      (same f3), and McDl adds 35 orgs and 44 leaders.
    - The five McDl outcome variants have **the same ORG/LDR rows by id**, except ORG f21 in 4 rows of McDl4H and
      LDR f17 in 1–3 rows per variant. By `cmp`, McDl2, McDl3 and McDl5's `.ORG` match McDl1's byte for byte, and
      every `.LDR` differs. The variants differ mainly in the `.UDT` (32/28/29/28/25 units).
    - McDl's own f9/f10 differ from KernH's in 137/124 of the shared orgs. That is 10/9 of the 50 brigades, 125/113 of
      the 163 regiments, 1/1 of the 9 corps and 1/1 of the 9 divisions.
      - Brigades: in a campaign KernH's values win, and they are what the regiments are drawn around.
      - Regiments: their own f9/f10, KernH's or McDl's, are overwritten by the regeneration either way.
    - Men (f13/f14 and `.UDT` f20/21) differ in 164/231 orgs and in every shared unit: they are designer-set per
      battle.
11. **`g_UnitDbTable` 005f3e1c is not an army table** (bytes):
    - It is written only by `41f266` (`0041f1e0`, a section of `save_ReadScnFile`), cleared at `41f0c4`, and set to
      null at init (`4a0577`). The default count `[0x5f4148] = 0xb` is set at `49f576`.
    - **Corrected by pins-sweep.** Its readers pick the *record* with a legacy-map terrain byte
      `(char)[0x5e176a + (row + col*0x32)*0x1c] * 0x66`. The value `class + mounted*4` (`FUN_00486870`) picks the
      byte *column* within that record. It is a per-terrain × unit-class table, not a unit-type table.
    - The table is null on the `.NSC` path, and every reader sits behind `g_ScenarioLoaded == 0`, so campaign battles
      never read it. See pins-sweep.md §5.
12. **`camp%04d.sav` does not hold the army, and is never written for `.CMP`.** The never-written part comes from the
    same gametype gate as finding 2 (pinsFlow). The rest is bytes:
    - `campaign_AutosaveCampaign` → `save_SaveGameBinary` writes the binary container. No instruction in
      0041e200–0041f800 or 0049e000–0049f400 touches `g_OrgTable`, `g_LeaderTable` or their counts. The one roster
      reference in that range is a read of the unit table at `49e02b`.
    - (inferred) The state that resumes a campaign is the INI save-set: `.org/.ldr/.udt` copies, and `.SAF` keys
      `campaigngame=`, `battlenum=` and `campaign_name=` (`00408fd0`/`0040a990`, bytes for the strings and their
      users). No resume was traced.
    - The `.CPS` battles-fought list is written by `ai_WriteBattleStats` 004aa610 (count `[0x7d0fd0]`, names
      `0x7d0fd4` stride 0x32, outcomes `0x7d235c`).

## 1. `campaign_CarryoverBattleStats` 00458f60: entry and exit

This is kept short: the function is gametype-gated and dead for `.CMP` (finding 2). It is called once from
`campaign_FinishBattle` (`458e65`, bytes), between the six default-name copies and `++[0x5f3170]` and the autosave.

| Reads | Writes |
|---|---|
| `campaign_IsCampaignGame()` gate | `005e1775 + k*0x1c`, 2500 bytes, cleared |
| `g_NumUnitsOnBoard [0x5f4e60]` (loop bound) | on-board `+0x60` experience (`00459080`) |
| on-board 0xc8 `+0x6c` short (casualty ticks), `+0x78` int (−1 = dead), `+0x42` leader index, `+0x08` class, `+0x5e` strength | combat leader 0x68 `+0x2e/+0x33/+0x35` (`00459100`), `+0x19` name (`00459320`), `+0x3c/+0x34/+0x3f` (`00459590`) |
| combat leader 0x68 `+0x2f`, `+0x19`, `+0x3c`; `g_NumLeadersInDb [0x5f290c]` (asserts); `[0x5f4f1a]` (budget 3/5) | `FUN_00429310(ldr)` on death |
| the six default-name pointers `004f38b0..c4` | — |

It reads and writes **none** of: roster 0xf8, the org or leader tables, `g_UnitDbTable`, or the carry tables
(decomp; confirmed by the operand scan in finding 1).

Callees:

| Address | Name | Role |
|---|---|---|
| `00459ad0` | `campaign_LogSystemInfoStub` | Log stub, called twice. |
| `00459080` | `campaign_RollUnitExperience` | d100 against XP; +1 under budget; cap 99. |
| `00459100` | `campaign_RollLeaderStatDrift` | Three d100 drifts on the 0x68 leader. |
| `00459320` | `campaign_AssignDefaultLeaderName` | Generic name by class. |
| `00459510` | `campaign_IsDefaultLeaderName` | Called by `00459320`. |
| `00459590` | `campaign_RollLeaderFate` | Wound or kill; calls `00429310`. |
| `rng_RandGame` | — | The RNG for all of the above. |

**Port fields and prerequisites for this function: none.** All of its state is the on-board/combat-leader
family, which is empty for a `.CMP` battle (finding 2). Do not list #42, #140 or #54 against it. Porting it would
port dead code.

The battle-end functions that *do* read battle-time state are `004adf70`, `004ae1d0`, `004ae0a0` and `004ab480`.
Their reads, against the port (`engine/src/rules/battle_state.h`):

| Original | Port field | Maintained? |
|---|---|---|
| unit `+0x08` org index | `BattleUnit::orgIdx` | yes |
| unit `+0xbc` men | `BattleUnit::men` | yes. Deleted units: #172 names `004ae1d0` for this. |
| unit `+0xd4` combat counter | — | **no (#140)** |
| org `+0x68/+0xac/+0xc0..` resolved commander/f18/pool | `OrgState::commanderIdx/u18LeaderIdx/poolIdx` | yes (Stage 15) |
| org `+0xd4` level, `+0xa0` brigade id, `[0x4ec18c]` scale | `OrgState::level/ancestorIds`, `BattleState::scenarioLevel` | yes |
| org `+0x88/+0x8c/+0xe0/+0xe4` (004ae0a0 sums) | — | **no**: OrgState has no men or f23/f24 |
| leader `+0x98` minted | — | **no**: the port's mint (`leader_replacement.cpp`, tier 6) sets no flag |
| leader `+0x78` health, `+0x90` out of action | `LeaderState::health/outOfAction` | yes |
| leader `+0x94`, `+0x88` org index, `+0x84` org id | — | **no** |
| leader `+0x9c` attached (report only) | — | partial (#54's attachment writers) |

## 2. The landing

### 2.1 The binary route (`004598d0`), for the record

`0041e500(path, mode, restore)`: arg 3 is the restore flag (`41e837` reads `[esp+0x30]` = arg 3 after three pushes,
bytes).

Callers of `0041e500`, and the flag each passes:

| Call site | Function | Flag |
|---|---|---|
| `0042c4a0` | passes its own arg 2 (`42c4b6`) | arg 2 |
| `0049e070` | `save_LoadGameBinary` | 0 |

Callers of `0042c4a0`:

| Call site | Function | Flag |
|---|---|---|
| `45984b` | `00459790` (the Armory window `0042d6a0` button 0x367) | **1** (`45983c`) |
| `45839a` | `004582b0` (modem) | 0 |
| `4ddcff` | `004ddca0` | 0 |

With flag 1, in order:

1. Units: `402050(fh, n, 1)` zeroes `g_UnitBattleData` and the count, and reads the file's `n` records into a
   temp. It then calls Restore(0). That copies `g_NumCarryUnits` carry records into `g_UnitBattleData[0..k)` and
   returns `k`, and `[0..k)` is copied back over `temp[0..k)` **by position**.
2. Only `k` records are then placed through `0045f090` (`40211e`, `ebp = k`). Records with `+0x78 == −1` are skipped.
3. Leaders: Restore(1) frees `g_CombatLeaderTable`, allocates `g_NumCarryLeaders*0x68` and copies. The caller stores
   the count to `[0x5f290c]`.
4. Weapons: Restore(2) does the same for `g_CombatWeaponPwrTable` and `[0x5f4150]`.

Restore(0) never writes `g_NumUnitsOnBoard`; the k records reach the board only through `0045f090` in step 2.
**Key = record position** in the `.scn` units section. With the carry set always empty, `k = 0`. This route is
unused by the shipped campaigns (findings 1 and 3).

### 2.2 The live route

```
0042d020 (victory advance, one next battle)  or  0045a550 (battle-choice pick)
  ├─ 004adf70   battle-end write-back into g_OrgTable (finding 5)
  ├─ 004ab480   zero delta tables; leader heal/out-of-action roll; write "%s%d.txt" (finding 6)
  └─ phase 0x3d8
ui_HospitalReportWndProc 00401000 (0x3d8), command 3, [0x4fe538] == 0
  ├─ 004aab80   f23 propagation; org growth 004aae70; leader growth 004ab0f0 (finding 6b)
  └─ phase 0x3da
ui_WeaponsWndProc 004cb650 (0x3da, the Armory: purchases 004cf560, dismissals 004cea00), command 0, [0x4fe538] == 0
  └─ loader_ReloadRosterDatabase 004aa7d0(&g_NextBattleName)
       ├─ 004ade90  next .org → new table [0x516f48] (0xe8, count [0x517a60])
       ├─ 004ad770  merge into g_OrgTable by org id (finding 7)
       ├─ 004adf00  next .ldr → new table [0x517a64] (0xa0, count [0x5170e4])
       ├─ 004ad6b0  merge into g_LeaderTable by leader id (finding 8)
       ├─ resolve refs; 004ad4d0 fills vacant commanders (+0x64 == 99999) via 004ad5b0
       ├─ clear hex occupancy (100×100); free g_UnitDataTable; read the next .udt (≤ 2999 rows)
       ├─ resolve; 004acd00/004acd40 brigade→regiment regeneration; 004ad3b0 org→unit copy (finding 9); resolve
       └─ next .scf → [0x4f6178]; 004b5660; phase 0x3e2
… 00449a10 → 00449ba0: campaign && battle number != 0 → 004057a0 (map parts only, roster kept;
                       004ae240 resets org f24) → battle
```

When the in-battle menu items `0x9cd8` and `0x9cd9` open the same window, they set `[0x4fe538] = 1`; the latter
is campaign-only (`state_ProcessMenuCommand`, decomp). Command 0 then returns without reloading. The armopart
window 0x3d9 (`0042d6a0`) is the one whose 0x367 button reaches the dead `00459790` route; its reachability is
pins-screens'.

Answers to the four landing questions:

- **Does the next `.UDT` keep its men and experience, or does the carry overwrite them?** For a unit on a regiment
  org (all but 3 in the sample):
  - Men come from the next `.UDT` (field 20/21), always.
  - Cols 7/8 are drawn around the brigade's f6/f7, refreshed from the next file.
  - Cols 10/11 are drawn around the brigade's **campaign** f9/f10. The next file's values do not win for an
    existing brigade.
  - Col 9 comes from the next `.UDT` itself.
  - The weapon is drawn around the brigade's weapon: the campaign's for the player's side, the next file's for the
    enemy.
  - A unit on a non-regiment org takes that org's values straight (no draw).
  - Experience does carry, but not through campaign.md's rolls, which never run (finding 2).
    - Between battles, `004aae70` grows the campaign org's f9/f10 from the battle's combat counter and losses
      (finding 6b). The brigade's new f9/f10 then seed its regiments' cols 10/11.
    - Leader ratings u6–u8 grow in place in `g_LeaderTable`.
    - Armory purchases set the org weapon (6c).
- **Next-scenario units the carry lacks:** there is no unit carry. Every unit is built from the next `.UDT`. A unit
  whose org is new to the campaign takes that org's file values.
- **Carried units absent from the next scenario:** their orgs and leaders stay in the tables. They are not placed,
  and are available to a later battle that lists them.
- **Counts:** `g_NumOrgs` and `g_NumLeaders` only grow, by appends. `g_NumUnits` = the next `.UDT` row count.
  `g_NumLeadersInDb`/`g_NumWeaponsInDb` are untouched on this route.

## 3. `g_UnitDbTable` (0x66)

Finding 11 covers it. The one filler, `0041f1e0(fh, n)`, allocates `n*0x66`, reads `n` records and sets
`[0x5f3dc8] = 0x14a`. pins-sweep owns its readers. No campaign function touches it: no Armory function, and neither
`campaign_*` set.

## 4. Interlude set A (`004f39b0..c4`)

Nothing fills it (finding 1). `campaign_FreeInterludeTablesA` 00459700 frees three null pointers and zeroes
three zero counts on each interlude. Treat it as a vestige; the same holds for the B carry set.

## 5. What a port campaign save must hold between battles

What it holds (state, not layout):

- **Campaign database**, the whole of both tables:
  - Every org ever loaded (id order irrelevant; the key is the id), with f4 weapon, f8–f11 and f23 at least
    (f24 is rebuilt at load). A full record is safer, because the update arm keeps everything it does not refresh.
  - Order does matter for the RNG. `004acd40` walks orgs in table order, and appends land at the end. Keep the
    original's table order (battle 1's file order, then appends).
  - Every leader ever loaded or minted, including health, out-of-action, the `+0x94` flag, the minted flag, and the
    commanded-org links.
- **Campaign progress:**
  - the `.CMP` stem;
  - the player's side (`g_CampaignSideFlag`, owned by pins-flow);
  - the battle number;
  - the chosen next battle (`g_NextBattleName`), or the pending choice list for 0x3e3;
  - the battles-finished counter `[0x5f3170]`;
  - the battles-fought list with outcomes (`.CPS`);
  - the cumulative killed, wounded and VP by side (`004ed170/178/180`, state.md);
  - the Armory's funds by side, `[0x7d0fa8]` (2 ints), and its weapon stock `[0x516f4c]`. pins-armory-size owns
    their life cycle.
- The two delta tables `[0x516da0]`/`[0x516f40]` are display-only within one interlude. They are rebuilt by
  `004ab480`/`004ae240`, so a save taken outside the interlude does not need them.

What it does not hold:

- units (rebuilt from the next `.UDT`);
- the on-board table, the 0x68 combat-leader and weapon tables, `g_UnitDbTable`, the carry sets A and B, and `0x4f39a8/ac`.
  `0x4f39a8/ac` are only ever saved and loaded by the session block (`49e76a/49e784`, `49eef0/49ef0a`): inert.

## 6. Port map

| Original | Port |
|---|---|
| `004adf70` + `004ae1d0` + `004ae0a0` | New campaign write-back from `BattleState` into a campaign database (org + leader records). It needs the #140 counter and org men/f23/f24 state. Reuse `OrgState` indices; do not add a second org model. |
| `004ab480` heal roll + `004acc40` | Campaign between-battles pass; vacancy fill reuses `selectAndReplaceLeader`'s chain (`rules/leader_replacement.*`). The report text is pins-screens'. |
| `004aab80` → `004aae70` / `004ab0f0` | Experience growth (org f9/f10 and leader u6–u8), after the write-back. Its inputs are the f23 counter and the written-back men. |
| `004aa7d0` | Campaign load of the next stem. Parse with `gamedata/roster.*` `loadOrgs/loadLeaders/loadUnits` (reuse), merge into the campaign DB, then `resolveRoster` (`gamedata/game_set.*`) and `buildBattleState`. |
| `004ad770` / `004ad6b0` | `mergeOrgs` / `mergeLeaders`: pure functions on records, keyed by id, testable on KernH → McDl1. |
| `004acd00`/`004acd40`/`004ad320`/`0046c0f0` | Brigade→regiment regeneration (`rng_RandCrt`), after the merge, battles 2+ only. Needed for unit stats to be right at all, not just for the RNG trace. Detail in the carryover pass. |
| `00449ba0` gate / `004057a0` | The campaign battle-N load: map parts only, roster from the campaign DB. |
| `004ad3b0` | org→unit copy before `buildBattleState`. |
| `00458f60`, `004598d0`, `00459700`, `00459880`, carry tables, `g_UnitDbTable` | **Not ported** (inert for `.CMP`). |

`OrgRecord` (`roster.h`) needs typed f6–f11, f13/f14, f21–f24 for the merge. `LeaderRecord` needs f16 (minted),
or a port-side flag set by the mint.

## 7. Prerequisites for the carry-over PR

1. **#140:** the per-unit combat counter `+0xd4`. `004ae1d0` stores it into org f23. It is the **roll count** for
   all experience growth (`004aab80`: n = min(f23/2, 20)). Without it no unit or leader ever gains experience.
2. **#172:** `004ae1d0` on unit delete and at battle end.
   - The men it writes into org f14 are the **loss ratio** that `004aae70` uses: the f10 penalty and the f9
     replacement dilution. The title's "needed for carry-over" holds through growth.
   - The men themselves do not carry. The merge refreshes f13/f14, brigade totals included, for every re-listed
     org (231/231 in KernH → McDl), and units take men from the next `.UDT`.
3. **The minted-leader flag** (`+0x98`) in the port's mint and leader state (no issue yet; draft below).
4. Leader `+0x94` and the leader→org links `+0x84/+0x88` in `LeaderState` (draft below, with 3).
5. **Not prerequisites:**
   - #42 (historyStat): no reader on this path.
   - #45 (flee/surrender): battle fidelity only; men do not carry.
   - #54: only its attachment flag `+0x9c`, and only for the report text.

## 8. Oracle asks

Code inspection cannot settle one thing: **whether a shipped `.CMP` campaign really goes victory → 0x3d8 →
`004aa7d0`, and never `0042d6a0`'s 0x367 → `00459790`.**

- Tried: both routes traced in bytes; `004aa7d0` has one caller.
- The 0x367 route would install zero units, so if it were live the game would visibly break (finding 3).
- Reachability is owned by pins-flow and pins-screens. If they cannot settle it:
  - Andy plays KernH to the end (any outcome) and continues into McDl.
  - Capture the phase sequence and whether a `camp0000.sav` appears.
  - Dump the `[0x7d0fc4]` record of a **brigade** (level 2) whose f9 or f10 differs between `KERNH.ORG` and
    `MCDL1.ORG` (10 candidates).
    - Do not use a regiment: the regeneration rewrites its f9/f10 with RNG noise.
    - Prefer a brigade with no units in KernH and f13 == f14 in `KERNH.ORG`. Its growth step is then zero (n = 0,
      loss 0, f9 unchanged), so the value is exactly KernH's.
    - The KernH value means the merge ran.
    - The McDl value means it did not.

The roll detail (`004ab480`, `004acd40`) needs no oracle for this pass.

## 9. Issue drafts (out of scope)

1. **campaign.md's "Army carryover" section is wrong for shipped campaigns.**
   - The carry tables are never filled, and `00458f60` is gametype-gated and loops over an empty on-board table.
   - The real carry is the org/leader merge in `004aa7d0`, and the real experience growth is `004aab80`.
   - Rewrite the section and drop the "Stage 8 retest" caveat.
   - Evidence: this file, findings 1–5.
2. **Minted-leader flag.** 00462f90 sets leader `+0x98 = 1` (`463072`). The port's mint does not model it. It is
   read by the battle-end vacate (`004adf70`) and the leader merge (`004ad6b0`). Add it to `LeaderState` with
   the mint. Fold it into the carry-over PR.
3. **`004addd0` quirk.** On a pool-slot match it returns 1 (an org index) without setting the "commands" flag.
   The commander relink in `004ad770` then treats org 1 as the leader's current org. Port faithfully or rule on it
   in the carryover pass (decomp; check the bytes before ruling).
4. **Org f23 (combat counter) is carried, but nothing found copies it back to units.** `004ad3b0` does not, and
   `.UDT` f26 seeds `+0xd4`. Find any reader of org `+0xe0`/`+0xe4` before porting #140's campaign half.
