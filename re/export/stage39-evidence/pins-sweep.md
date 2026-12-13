# Stage 39+ pins: who reads the campaign flags (the battle-engine sweep)

Labels: **(bytes)** = read this pass from `Cwg2.exe` with `re/export/stage15-evidence/disasm.py` or the operand
scan below (root checkout `gamefiles/WIN95/Cwg2.exe`); **(decomp)** = Ghidra export `re/export/decomp/` only;
**(corpus)** = shipped data; **(inferred)**. Owned functions are cited, not re-pinned: pins-flow, pins-screens,
pins-army, pins-armory-size (README).

Helpers in this directory:

- `scan_ranges.py lo:hi …` is a linear sweep of `.text`. It lists every instruction whose memory displacement or
  immediate falls in a range, with its function start (nearest `re/functions.txt` entry) and W (store) or I
  (address taken).
- `scan_reconcile.py sweep.txt lo:hi …` counts every raw little-endian dword in `.text` that falls in the same
  ranges. It prints any raw hit that the sweep did not decode, which catches linear-sweep desync.

## Answer

**A campaign battle runs the same rules engine as a standalone battle.** No combat, AI, movement, turn, morale or
supply code reads `g_IsCampaignGame`, the battle number or `g_CampaignInfo`. Section 3 has the full reader table.

One owned exception touches VP: the outcome grade `00430da0` (pins-flow) reads `g_IsCampaignGame` at `430f70`. It
only adds the battle's killed, wounded and VP into the campaign totals (`g_CampaignKilledBySide` and the rest,
decomp `:121-131`); the grade itself is unchanged.

The two campaign readers in this sweep's scope that touch a battle at all are both outside the rules:

- **The battle's data source.** `00449ba0` loads the map and terrain only, for campaign battle 2 onward. The roster
  is then whatever pins-army's between-battle reload left in memory (§2.3).
- **The battle-end prompt.** `004c0800` asks "save before the campaign screens?" (§2.4).

Everything else that looks campaign-flavoured falls into one of three groups:

- It belongs to a second, unreachable campaign layer (§2.1, §2.2).
- It is the human-side global, which is set in both modes (§2.5).
- It is UI or save code.

**The (a) list is empty** (§4). The 0x66-byte table that campaign.md calls a "third unit layout" is never populated
on the shipped load path (writer set, bytes; no `.scn` on disk, corpus), so campaign battles do not read it. The
readers checked so far sit behind `g_ScenarioLoaded == 0` or on-board-only callers; the rest are (inferred) (§5).

## 0. Headline findings

1. **`g_GameType` never holds 10..15 in a fresh game** (bytes). `campaign_IsCampaignGame` 00486960 is
   `9 < g_GameType < 0x10`. Every write to `0x5f4e70` stores one of the constants -1, 0, 1, 3 or 6. The other
   writes copy a value that already exists: a save (`0040afc6` atoi of `gametype=`, `0049e2d0` fread) or the modem
   peer (`00456cc7`). Only `gametype=0` and `gametype=1` occur in the corpus. The predicate and everything it gates
   are dead in the shipped flow, including `campaign_FinishBattle`'s carryover and autosave. (§2.1)
2. **`campaign_FinishBattle` is also unreachable by call path** (bytes/decomp). Its callers are
   `state_AdvanceTurnLocal` 004c4050, `0042b030` (called only by 004c4050) and the modem dispatcher. Every
   single-player call to 004c4050 is guarded by `g_ScenarioLoaded == 0`: `004b6cd0`, `004b6f00`, `004c1ff0`,
   `004c3ca0`, `00476e60`, and `004d03b0` case 0x9c96. `g_ScenarioLoaded` 004ec244 is only ever stored as 1:
   a raw scan finds 104 references, and the only stores are seven `c7 05 … 01 00 00 00`. `00449ba0` sets it at
   every battle start. (§2.2)
3. **The binary is two campaign systems** (bytes).
   - *Vestige:* `g_GameType` 10–15; the Data.dat `[Campaign]` table (`current_battle_of_campaign` =
     `0x5f3170`, campaign_num `0x5f3160`); the `.scn` container; the on-board 0xc8 table; Combat.c; the camp autosave.
   - *Live:* `g_IsCampaignGame` 005811ac; the `.CMP`/`.BTL` pair; `0042d020`; `00449ba0`; the roster family.
   - This settles the README's Data.dat `[Campaign]` question in favour of "vestige". It also explains why
     campaign.md's carryover reads the dead on-board table.
4. **Battle 2 onward loads only map and terrain** (bytes/decomp). `00449ba0` (`449c68..449c8b`) calls
   `004057a0` when `g_IsCampaignGame && g_CampaignBattleNum != 0`, and `loader_ReadNscScenario` otherwise.
   - `004057a0` parses `scenario= mapdesc= maphex= maplabel= terrmod=` and skips `org= leader= unitdata=`.
   - Its post-load block and turn-0 start are the same calls as 00405080's, in the same order.
   - It does not reset `[0x4ed168]`, `[0x4ffa08]` or `[0x515360]`. (§2.3)
5. **The only campaign branch at battle end is a save prompt** (bytes/decomp). `state_EndBattleAndAdvancePhase`
   004c0800 shows string 651, "…Do you wish to save the game before proceeding to the campaign screens and
   re-equipping your army?" On Yes it posts 0x9ccf, the INI save, which then changes phase because `[0x4ed168]=1`.
   On No it goes to phase 0x3d7, like a standalone battle. (§2.4)
6. **`g_CampaignSideFlag` 004ed15c is the human's side in both modes** (bytes).
   - `004d743c` stores it before the scenario/campaign split in `004d72d0`.
   - The side buttons write it through `004d7fb0`. Screen init sets it to 2 (`004d76a0`).
   - In hotseat (`g_GameType == 3`) the turn advance makes it follow the current player (`004bf856..4bf864`).
   - Its 40 readers (combat notices, the retreat class, sprites, music, Armory) are therefore not campaign branches.
     The port's assumption that `00498be0`'s 2-vs-3 selector is "campaign-only" (combat.md, Stage 6) is wrong. (§2.5)
7. **`g_GameType` readers in the turn and AI code treat x and x+10 the same** (bytes). The compare pairs are
   0/10, 1/11 and 2/12 (4/14 in `004b6bc0`), in `004bf710`, `004c4050`, `00489cb0`, `00489ec0`, `00486e00` and
   `004b6bc0`. So no campaign difference exists there even on paper. (§3)
8. **The 0x66 table is not a unit DB** (bytes/inferred). Every reader indexes it as
   `[0x5f3e1c] + cellByte(0x5e176a + cell*0x1c)*0x66 + class + column`. The column groups are 7 bytes wide
   (+0x20/+0x27/+0x2e/+0x35/+0x3c, plus +0x58). The record is chosen by a legacy-map cell byte, probably the terrain
   type (inferred), and the class (`00486870`: class + 4·mounted) picks the column. Its only populating writer is
   `0041f1e0` on the `.scn` path, so it is null in every `.NSC`-loaded battle. (§5)
9. **Campaign UI branches the port will meet in PR 1** (decomp):
   - the Hospital Report menu item, enabled only in a campaign (`0041f880:18`);
   - the first-battle briefing, which shows the campaign's text and name instead of the scenario's
     (`004493b0`, `00449550`, `00449750`);
   - the phase-0x3da (Armory, `ui_WeaponsWndProc` 004cb650 per pins-army §2.2) caption, which uses the campaign fullname (`ai_FormatGameDate` 004c4ab5);
   - `0x9cbe`, the editor's "load .CMP" command. (§3)
10. **No `(a)` branch, so no rules prerequisite for PR 1/PR 2.** The prerequisites are the data path (finding 4,
    port site `buildBattleState`) and the battle-end prompt (finding 5). (§4)

## 1. Method and coverage

Globals swept (bytes): `g_IsCampaignGame 0x5811ac`, `0x5811b0` (campaign list cursor, Pc_games), `g_CampaignBattleNum
0x5811b4`, `0x5811b8` (selected entry), `g_CampaignSideFlag 0x4ed15c`, `g_CampaignInfo 0x517a70..0x518300`, the
carry/A tables `0x4f39b0..0x4f39dc`, `g_UnitDbTable 0x5f3e1c`, `g_NumUnitsInDb 0x5f4148`, and, because
`campaign_IsCampaignGame` keys on it, `g_GameType 0x5f4e70`.

- **The sweep agrees with the raw count.** `scan_ranges.py` found 312 instruction hits and `scan_reconcile.py`
  found 312 raw dwords in those ranges, with no unmatched raw hit.
- **No pointers outside code.** `disasm.py --xref` finds no data-section pointer to `0x5811ac`, `0x5f4e70` or
  `0x5f3e1c`.
- **`g_CampaignInfo` layout.** Field offsets come from `loader_ReadCmpCampaign` 004a6980 (decomp):
  - +0x00 r_leader_name, +0x14 u_leader_name, +0x28 r_leader_gfx_id
  - +0x30 portrait (.MRT), +0x44 database (.BTL)
  - +0x6c curr_battle, +0x70 player_side
  - +0x74 curr_battle_name, +0x88 curr_battle_savename
  - +0x9c campaign, +0xb0 the key at `004f650c`, +0xc4 fullname, +0xec description
  - Nothing addresses 0x517b44..0x518300 directly.
- **Predicate callers.** `campaign_IsCampaignGame` 00486960 (`--xref`) is called from `00429338`, `0042d903`,
  `00458309`, `00458d62`, `00458f6f`, `004597b5`, `00459a17`, `004ddc53` and `004ddcb5`. `00486980` (the human-turn
  gate, §2.5) is called only from `state_ProcessMenuCommand`.
- **`current_battle_of_campaign` is a parameter, not a global** (bytes/decomp). The assert strings `004f887c` and
  `004f88cc` check `campaign_SelectBattle` 00480210's fourth argument. Its value comes from `[0x5f3170]`
  (`004ddc3f`), with campaign_num from `[0x5f3160]`.
  - Writers of `0x5f3170`: `inc` at `00458e6a`, inside the dead `campaign_FinishBattle`, and the session block
    (`0049e750`).
  - Writers of `0x5f3160`: the session block only.
  - Readers: `004ddc30`, `004ddca0`, `00459790` and the modem `00458030`/`004582b0`.
  - All vestige (§2.1). There are no rules readers.

## 2. The pins

### 2.1 `g_GameType` 10..15 is unreachable (bytes)

`campaign_IsCampaignGame` 00486960:
`486960 mov eax,[0x5f4e70]; cmp eax,0xa; jl → 0; cmp eax,0xf; jle → 1`.

Every store to `0x5f4e70`, disassembled at the site (`scan_ranges.py 5f4e70:5f4e74`, W rows):

| Site | Value |
|---|---|
| `00401861`, `004018d5` (`state_ShowAfterActionReport`), `0042d65f` (0042d020), `0042db30` (0042d6a0) | −1 |
| `004055e7`/`004055fe` (00405080), `00405a7e`/`00405a95` (004057a0), `0040c502`/`0040c519` (0040bfa0) | 0, or 1 when `g_ScenFirstPlayer [0x4ec188] != g_CampaignSideFlag` |
| `00434761` (WinMain), `00449c5e` (00449ba0, unless 3), `0040bfec`, `0044dbb0`, `0044dc9c`, `0044dd31`, `0044debd`, `004d07d6`, `004dd23f`, `004dd27e` | 6 |
| `004d163d`, `004dd2e2`, `004dd7e8` | 3 (hotseat) |
| `004d166a`, `004d169b` | 0 and 1 (with `g_LocalPlayerSide` 0x5f3de4) |
| `0040afc6` | `atoi(gametype=)` (`.SAF`) |
| `00456cc7` | modem payload byte `[0x51835c]` |
| `0049e2d0` (`49e346`, push of `&g_GameType`) | fread from a binary session block |

The values leaving the process are written unchanged. `save_WriteSafState` `00409c4e` pushes the raw value into
`gametype=%d`, the modem sender `00458400` copies the raw byte, and `save_WriteSessionBlock` writes the raw dword.
No block read spans `0x5f4e70`. The nearest address-taken globals below it are `0x5f4e58` (4 bytes,
`g_AiAutoPlay`), `0x5f4e44` (an HBITMAP out-parameter) and `0x5f4e20`/`0x5f4e00` (0x14 bytes each). In the corpus,
`gametype=` occurs only in `SAVEGAME/TUTOR1.SAF` (0) and `TUTOR2.SAF` (1).

Scope: a fresh single-player game. A hand-edited save or a modem peer could still inject 10..15, but nothing in
the shipped flow does.

What the dead gate takes with it (cite owners):

- `campaign_FinishBattle` 00458d30 (pins-flow): the default-name copies, `campaign_CarryoverBattleStats` 00458f60
  (pins-army, already "inert"), `++[0x5f3170]` and `campaign_AutosaveCampaign` 00459a10. Its `g_GameType == 10/11/13`
  tail (`458e7a`) dies too.
- `FUN_00429310` (Combat.c): the "select a corps commander in waiting" succession (`004f0a2c`…`004f093c`). Its only
  callers are Combat.c `00423ee0`/`00427220` (the dead engine, combat.md Dyntrace 2026-07-11) and
  `campaign_RollLeaderFate` 00459590.
- `0042d6a0` (pins-screens), on a click: `42d903 call 00486960; test eax,eax; je 42db30`. Address 42db30 stores
  `g_GameType = -1` and goes to phase 0x3d6. The other arm holds `0042dba0` (`42dafd`, the carry-mirrored leader
  replacement) and the only call to `campaign_RunNextBattleInterlude` 00459790 (`42da1d`). Both are dead with the
  predicate. 00459790's own `004597b5` call only passes the predicate along as an argument.
- `004ddc30` and `004ddca0`, the phase-0x3e0 Data.dat path, also pass the predicate as the first argument to
  `campaign_SetupNextBattle`. `004ddc30`'s only caller is `004dde50` (`4dde8d`), which needs the modem
  (`[0x5e069c] != 0 && [0x5184c8] != 0`). `004ddca0` is reached from the briefing's start button only when the phase
  is 0x3e0 (`00449030`), and in single player only `004ddc30` and `00459790` enter 0x3e0. Backstop (corpus): no
  `.scn` file exists in `iso/` or `gamefiles/`, so the `0042c4a0` → `save_ReadScnFile` load that this path ends in
  has nothing to open. What `save_OpenContainerFile` type 6 resolves to was not read.

### 2.2 The second gate, `g_ScenarioLoaded` (bytes/decomp)

The seven writers of `0x4ec244` all store 1: `00449bb2`, `0044dab4`, `004d1f36`, `004d6fb6`, `004dd495`,
`004dd7bc` and `004dda8f`. The variable is never cleared. A raw byte scan of `.text` for `44 c2 4e 00` finds 104
hits; classified by the preceding opcode, they are:

- `83 3d` cmp imm;
- `39 xx` cmp reg;
- `a1` load;
- `c7 05 … 01 00 00 00` store 1, seven of them.

No `a3`, `89 xx` or `c7 05 … 00 00 00 00` store appears. `00449ba0` sets it at every battle start. Every legacy
entry point checks `== 0`:

- `main_MainWindowProc` click → `0045f350` (combat.md);
- `00481e40` → its own legacy body, or `00474650` when the variable is set;
- each local caller of `state_AdvanceTurnLocal` 004c4050 (finding 2).

So the whole vestige family is off the live path twice over: the on-board table, Combat.c, `FORMULA.C`'s
`004c78a0`/`004c7b10` (reached only from `00460550`) and Ai.c's `ai_CommitOrder`/`ai_ExecuteOrder`.

### 2.3 The campaign branch in battle setup: `00449ba0` (bytes/decomp)

The command-7 path runs `0044d9b0` case 7 → `00449a10` → `00449ba0(…, [0x5811b8])`. It is reached from the
briefing's start button when the phase is not 0x3e0 (`00449030` WM_COMMAND 3, the `else` arm). `004d72d0` ends in
phase 0x3e2 in both modes (`4d761f push 0x3e2`).

`00449ba0`:

1. stores `g_ScenarioLoaded = 1`;
2. changes to phase 0x3a0;
3. sets `g_GameType = 6` unless it is 3;
4. branches at `449c68`: `cmp [0x5811ac],0; je 449c86` and `cmp [0x5811b4],0; je 449c86`; the fall-through calls `004057a0` at `449c7f`, and `449c86` calls `00405080` at `449c8b`:
   - `IsCampaign == 0 || BattleNum == 0` → `loader_ReadNscScenario` 00405080;
   - otherwise → `004057a0`.

`004057a0` against 00405080, non-editor path (decomp diff of the two bodies):

- **Manifest keys.** It handles `scenario= mapdesc= maphex= maplabel= terrmod=` only. `org=`, `leader=` and
  `unitdata=` are not matched, so `g_OrgTable`, `g_LeaderTable` and `g_UnitDataTable` keep their contents.
  pins-army §2.2 shows who fills them: `loader_ReloadRosterDatabase` 004aa7d0 merges the next stem's `.ORG`/`.LDR`
  into the campaign tables and reads its `.UDT`, from the Armory's command 0.
- **Identical post-load.** The losses block is cleared, the VP seed is applied, the AI strategy is reset to 99999,
  and `g_CurrentPlayer = first_player` is set. Then the same calls run in the same order: `ai_ReadPrefs`,
  `FUN_00412b90`, `loader_ResolveRosterRefs`, `004ae240`, `004a6da0`, `004d9920`, `0044abe0` and `004317c0`. The
  `g_GameType` 6 → 0/1 resolution is the same, and so is the turn-0 start (`0x3a1`, turn 0,
  `g_TurnScheduleIndex = ftime-1`, `state_AdvanceTurnCampaign(0)`).
- **Not done in 004057a0.**
  - `DAT_004ffa08 = 0`.
  - `DAT_004ed168 = 0`, the battle-end save-pending flag. 0042d020 already clears it (`42d0a3`).
  - `DAT_00515360[0] = 0`.
  - The editor-only `loader_ValidateWeaponRefs`.

`loader_ReadNscScenario`'s own campaign reads (`004052ea`, `004053be`) only size the tables. When the game is a
campaign or the editor is on, it allocates `g_OrgTable` at 0xa9ec0 (3000 × 0xe8) and `g_LeaderTable` at 0x111700
(7000 × 0xa0). Otherwise it allocates the row count × stride (+50 leaders). `save_ReadGameIniSet`
(`0040c22e`, `0040c302`) has the same branch. This is capacity only, with no rules effect. The port uses vectors.

### 2.4 The campaign branch at battle end: `004c0800` (bytes/decomp)

`state_EndBattleAndAdvancePhase` runs after `state_CheckBattleEnd`. When `[0x5811ac] != 0`:

1. it sets `[0x4ed168] = 1` and `g_AiAutoPlay = 0`;
2. it calls `00483e50(0x66, 3, 4, "", slot 0x1e2)`. Slot 0x1e2 holds resource 651 (`0041a570:518`
   `FUN_0041cb10(0x28b,0x1e2)`; `rsrc_string.py 651`);
3. on 6 (Yes) it sends WM_COMMAND 0x9ccf and returns.

Case 0x9ccf in `004d03b0` saves the INI set (`save_WriteGameIniSet`). Then, with `[0x4ed168] != 0`, it calls
`state_ChangePhase` (`4d20ba`, decomp; the argument is not shown) and returns. On No, or in a standalone game, the
function calls `state_ChangePhase(0x3d7)`. Port site: the battle-end routing in
`engine/src/shell/screens/battle_screen.cpp` (`checkBattleEnd` → endgame report). This is UI/flow, class (c)/(d).

### 2.5 `g_CampaignSideFlag` is the human's side (bytes)

Writers:

- `004d743c`: `= [0x506f04]`, before the `0x3e1` test. The scenario path continues at `4d7447`.
- `004d7fb0`: the side button. `[0x506f04]` and the flag take the same value.
- `004d76a0`: `= 2` at screen init.
- `0045a550`: the Pc_choice twin of `004d72d0`.
- `004d8290`: the network start.
- `004bf864`: `= g_CurrentPlayer` when `g_GameType == 3`.
- `0040af97`: `.SAF` load.

Readers, all "is this the human's side" tests:

- `00486980`: `g_NetPlayerCount == 1 && flag != g_CurrentPlayer → 0`, else `input_CanHumanAct`.
- `00497760`: the retreat notice audience, at `4977d7` and `497b84`.
- `00498be0`: the destroyed-notice class 2 or 3, at `498d5a`/`498d6d`.
- `sprite_DrawUnit` `4d9453`: the attached-org star.
- `004b79b0` and `004b7a40`: move voice and range tiles.
- `00432570` and `00434300`: overlay marks and autoplay flags.
- `audio_PlayMusicId` `4affac`.
- The battle-result art and reports: `004015f0`, `004019b0`, `004013b0`, `004306e0`, `00430fc0`, `ai_FormatGameDate`.
- `0044c7e0`: the command header byte.
- Load-time game-type resolution in `00405080`, `004057a0` and `0040bfa0`.
- The Armory and database.c: `004cc300`…`004cf560`, `004ad770`, `004ae460`, `004ae6f0`, `004ae830`.
- Pc_choice `00459dc0`.
- The flow functions: 0042d020, `004a6590`, `004aa150`.

## 3. Reader table outside the owned functions

Class key:

- (a) a campaign branch in the battle rules;
- (b) save/load;
- (c) UI/presentation;
- (d) flow, owned elsewhere;
- (h) the human-side test, the same in both modes;
- (p) symmetric `g_GameType` pairs, the same in both modes;
- (v) vestige, unreachable.

| Function | Reads | Campaign difference | Class |
|---|---|---|---|
| `00449ba0` (battle start) | Camp, BNum, GType | loader split (§2.3) | (d), port site `buildBattleState` |
| `004057a0` | GType, Side | the campaign loader itself (§2.3) | (d)/pins-army |
| `loader_ReadNscScenario` 00405080 | Camp ×2, GType, Side | table capacity only | (b)-like, no-op |
| `state_EndBattleAndAdvancePhase` 004c0800 | Camp | save prompt (§2.4) | (c)/(d) |
| `0041f880` (menu enables, via `004d2d10`) | Camp | `EnableMenuItem(0x9cd9, IsCampaign == 0)`: Hospital Report greyed outside a campaign | (c), `ui/menu_bar.cpp` |
| `state_ProcessMenuCommand` 004d03b0 | Camp, Side, `&g_CampaignInfo`, GType W | 0x9cd9 needs Camp (`4d234b`); 0x9cbe loads a `.CMP` (editor); 0x9c95/96/a1/d8/d9/0x9ccf use `00486980` (h) | (c) |
| `004493b0`, `00449550`, `00449750` (briefing panels) | Camp, BNum, CInfo +0x9c/+0xb0/+0xc4 | first campaign battle shows the campaign's name and text instead of the scenario's | (c), briefing screen |
| `004496e0`, `004497e0`, `004498b0`, `00449950`, `00449a10` | `0x5811b8` | selected entry only | (c) |
| `ai_FormatGameDate` 004c4860 | Camp, Side, CInfo +0xc4 | phase-0x3da (Armory) caption: campaign fullname vs `004eb96c` | (c) |
| `state_ReadHospitalReportFile` 004013b0 | CInfo +0x44, Side | report file name from the `.BTL` stem | (c) |
| `state_ShowAfterActionReport` 004015f0, `state_ShowBattleResultScreen` 004019b0, `004306e0`, `00430fc0` | Side | win/defeat art from the human side | (h) |
| `save_WriteSafState` 00408fd0, `save_ReadSafState` 0040a990, `save_ReadGameIniSet` 0040bfa0 | Camp, BNum, Side, GType, CInfo +0x44/+0x9c | `campaigngame=`, `battlenum=`, `campaign_name=`; capacity | (b), pins-army §5 |
| `save_Read/WriteScnFile`, `0041f0b0`, `0041f1e0`, `0041f280`, `0049f370`, `004a0490`, `save_Read/WriteSessionBlock`, `0041ea90` | UDb, NUDb, GType | binary container only | (b)(v) |
| `0042dba0` (leader replacement mirrored into the carry set) | Carry | called only from 0042d6a0 (`42dafd`) | (d)(v), pins-screens/pins-army |
| `004ab480`, `loader_ReloadRosterDatabase` 004aa7d0, `004ad770`, `004ae460`, `004ae6f0`, `004ae830`, `004cc300`…`004cf560` (pc_weap.c) | CInfo +0x44, Side, `0x5811b8` W | between-battle roster and Armory | (d), pins-army §2.2 / pins-armory-size |
| `0045a550`, `00459dc0`, `004d6ae0`/`004d7850` (`0x5811b0`), `004d6ba0`, `004dcee0`, `004dde50`, `004d76a0`, `004d7fb0`, `004d8290`, `0044dbb0`…`0044de40` | Camp/BNum/Side W, GType | start/select screens and the net lobby | (d)/(c) |
| `state_AdvanceTurnCampaign` 004bf710, `state_AdvanceTurnLocal` 004c4050, `ai_CheckAutoLoadAllowed` 00489cb0, `ai_CheckAutoSaveAllowed` 00489ec0, `004b6bc0`, `00486e00`, `0042c4a0` | GType | pairs x/x+10; `== 3` hotseat | (p) |
| `audio_PlayMusicId` 004aff50 | GType `== 3`, Side | hotseat music side | (h) |
| `00457200`, `00458250`, `00458400`, `net_DispatchModemMessage` 00456930 | GType | modem | (d) |
| combat, AI, movement and render readers of `g_UnitDbTable` (§5) | UDb | none (null on the live path) | (v) |
| combat and render readers of `g_CampaignSideFlag` (§2.5) | Side | none | (h) |

Owned and only cited: `004d72d0`, `004a6810`, `004a6590`, `004aa150`, `0042d020`, `00430da0` (`430f70`, Camp),
`00458d30`, `00459790`, `0042d6a0`, `00459f20`, `00458f60`, `004598d0`, `00459700`, `00459880`.

## 4. The (a) list: PR-1/PR-2 prerequisites

**There is no (a) item.** No battle rule, AI, combat, turn or movement site branches on campaign mode. Every
reachable reader is (h) or (p), and the one campaign-only rules routine (`00429310`) is (v).

The battle-adjacent work PR 1 must still do comes from this sweep:

1. **Battle start from a carried roster** (§2.3). For battle 2 onward, build the battle from the campaign
   org/leader tables and the next stem's `.UDT` that pins-army's reload produced. Read only `.SCF/.MPF/.MHX/.MLB/.TMD`
   from the manifest, then run the same post-load and turn-0 start. Port site: `rules/battle_state.cpp`
   `buildBattleState` (a `ScenarioSet` whose roster part comes from the campaign database). Battle 1 is a plain
   `loader_ReadNscScenario` load.
2. **Battle-end save prompt** (§2.4): string 651, Yes → INI save, then the summary phase. Site:
   `shell/screens/battle_screen.cpp` battle-end routing. PR 2 if campaign saves land there.
3. **Hospital Report menu enable** (`0041f880`) and its command 0x9cd9 (`004d03b0:1010`). Site: `ui/menu_bar.cpp`.
   The window itself is pins-screens'.
4. **Briefing for campaign battle 1** (`004493b0`, `00449550`, `00449750`) and the phase-0x3da (Armory) caption
   (`ai_FormatGameDate`). Sites: the briefing screen and the report caption.

Not needed: anything gated on `campaign_IsCampaignGame`, the carry tables, `g_UnitDbTable`, and the table-capacity
branch.

## 5. Do campaign battles read the 0x66 table? No (bytes for the writers, corpus, inferred for the readers)

- **Writers** (scan, plus `--xref` with no data refs). `0041f1e0` `41f266` sets it to the result of
  `alloc(n*0x66)` and reads n records from the open container. `0041f0b0` `41f0c4` frees it and stores null.
  `004a0490` `4a0577` stores null at init.
- **Only on the `.scn` path.** `0041f1e0`'s only caller is `save_ReadScnFile` 0041e500 (`88`, decomp). Its callers
  are `0042c4a0` and `save_LoadGameBinary` 0049e070.
  - `0042c4a0` is reached from `004ddca0` (the Data.dat phase-0x3e0 path), `00459790` (dead, §2.1) and the modem.
  - `0049e070` is reached from `004ddb60`. The only writer of a binary save is `save_SaveGameBinary` 0049e0a0, and
    its only caller is the dead autosave.
  - No `.scn` file is shipped (corpus).
  - So the table is null on the `00449ba0` path for the whole session (inferred from the writer set and the corpus).
- **Readers.** There are 36 instructions in 30 functions, all in the legacy engine family. These were checked:
  - `00481e40`: an explicit `if (g_ScenarioLoaded) return 00474650(…)`, decomp `:9`.
  - `00479450`: its only caller `004793b0` checks `g_ScenarioLoaded == 0` (`:7`).
  - `004520c0`: the call from `00452f80` is under `g_ScenarioLoaded == 0` (`:121`).
  - `004c78a0`/`004c7b10`: their only caller is `00460550`, whose callers `0042bd10`/`0045f350` are gated.
  - `004c65a0`: indexes `g_UnitBattleData` and asserts against `g_NumUnitsOnBoard`, so it is on-board only.
  - `004854d0`: a null-checked free.
  - `004205c0`, `004231c0`, `004245f0`, `00425030`, `00427ea0`: Combat.c.
  - `004c0be0`, `004c1ff0`, `004c32a0`: legacy Ai.c.

  Not individually checked, and (inferred) on the same grounds:
  - `004520c0`'s other callers, `00451a50` and `004532d0`;
  - the `004bad20` arms that reach `004beec0`/`004bf2a0`;
  - the AUTOMOVE readers `004820f0`, `004825b0`, `00482650`, `00482ae0`, `00483050`. Their hub `004821e0` has
    gated callers `004b6cd0`/`004b6f00` and legacy callers `0042b160`, `0042bd10`, `00460550`, `004601a0`.
- **Indexing** (bytes): `004206e8`, `004232da`, `004c799d`, `0048216e`. The record is
  `(char)[0x5e176a + (row + col*0x32)*0x1c]`, a cell byte of the legacy 50-column map (not `g_MapHexGrid` 0x636340).
  The column is `class + 4·mounted` (`00486870` → `[0x504ccc]`) plus a 7-byte group offset. This corrects
  pins-army finding 11's "indexed by unitClass + mountedFlag*4": that selects the column, not the record. Calling the
  record a terrain type is (inferred). `g_NumUnitsInDb` is that row count (`0x5f4148`; written by `save_ReadScnFile`
  `41e71e` and `0049f370` `49f576`).
- **One residual.** `state_IsReinforcementHexLegal` 00447070 is reached through `state_FindReinforcementEntryHex`
  00446f80 ← `state_PlaceDueReinforcements` 00446ae0. orders.md §5c leaves 00446ae0's liveness open. Its loop is
  bounded by the legacy reinforcement table `[0x5f4e3c]`, which `004a0490` also nulls and only the `.scn` path fills
  (inferred). No campaign-specific question remains. The "triple layout" hazard in campaign.md does not apply.

## 6. Oracle asks

None needed for this sweep. What was tried:

- every operand reference to the swept globals, reconciled against the raw dword count;
- every store to `g_GameType` and `g_ScenarioLoaded`, disassembled at the site;
- all callers of the two predicates and of `state_AdvanceTurnLocal`, with their guards;
- the corpus for `gametype=`.

Optional confirmation, if Andy runs a campaign battle anyway: break on `00458d30` and `00449ba0` at the first
battle's end and the second battle's start. Expect `00458d30` never hit, `00449ba0` hit with
`[0x5811b4] == 1` and a call to `004057a0`, and no `camp*.sav` created. A single capture would confirm findings 1, 2
and 4 together.

## 7. Out-of-scope issue drafts

1. **`g_CampaignSideFlag` is the human side: restore the skipped side gates in DRL retreat/destroy notices.**
   The original picks notice class 2 or 3 (`00498be0` `498d5a`) and the retreat-notice audience (`00497760` `4977d7`,
   `497b84`) from `unit.side == humanSide`. Stage 6 dropped both as "campaign-only" (combat.md §DRL retreat). They
   apply to every battle; `model.playerSide` is the port's equivalent. The port today pushes
   `kTrappedSurrenderedText`/`kTrappedDesertedText` with no side test (`shell/screens/battle_screen.cpp`, the
   `defenderTrappedDestroyed` block), and its comment marks `00497760` as unported.
2. **Rename and re-annotate `g_UnitDbTable` / `g_NumUnitsInDb` / `campaign_IsCampaignGame`.** The annotations call
   them a campaign unit DB and the campaign test. The bytes show a legacy per-cell-byte × class table and a
   `g_GameType` 10..15 test that no shipped path reaches. Update `globals.d/campaign.tsv`, campaign.md's "third
   unit layout" and the combat.md cross-links, and mark the vestige family (§2.1) in one place.
3. **`state_PlaceDueReinforcements` 00446ae0 liveness.** This is the last legacy-family function whose
   reachability on the `.NSC` path is unproven (§5). Close it with the same guard and writer argument, or an oracle
   breakpoint.
