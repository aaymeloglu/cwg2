# Stage 39 pins: campaign flow (gate facts G1–G3, the outcome index, the advance)

Labels: **(bytes)** = read this pass from `Cwg2.exe` with `re/export/stage15-evidence/disasm.py` (root checkout);
**(decomp)** = Ghidra export only; **(corpus)** = shipped data, walked with `btl_walk.py` (this directory);
**(inferred)**. No oracle capture covers a campaign battle (none was ever completed).

Helpers in this directory: `va.py` (strings/dwords/doubles at a VA), `phase_sites.py` (every `push phase; call
state_ChangePhase 0x43cce0`), `string_slot.py` (a `g_ResourceStringCache 0x5e0ab0` slot → RT_STRING id via
`0041a570`'s `push slot; push id; call 0x41cb10` pairs), `btl_walk.py` (emulates the `.BTL` readers over all 17
campaigns), `grade_mirror.py` (the side-absolute vs player-relative grade identity).

## Verdicts

- **G1.** A `.CMP` campaign loads every battle through the `.NSC` text family. The first battle uses
  `loader_ReadNscScenario 00405080("<stem>.nsc")`. Each later battle runs `loader_ReloadRosterDatabase
  004aa7d0(g_NextBattleName)` (`<stem>.org/.ldr/.udt/.scf`) and then `004057a0("<stem>.nsc")`, which reads the map
  parts only. Neither `.scn`/`save_ReadScnFile` nor `Data.dat` is on the path. The `Data.dat` campaign family (`g_GameType` 10..15,
  `004804a0`/`00480210`, `0042c4a0`→`0041e500`) is vestigial: no code writes 10..15. `00458d30`'s carryover and
  autosave block, and the `0x3d9` screen with its `00459790` interlude, are unreachable from a `.CMP` campaign.
  (bytes; corpus: every stem on every path has all five files.)
- **G2.** `g_BattleOutcome` is the side-absolute grade from `00430da0`: Confederate VP over Union VP (each floored
  at 1) against 4.0/2.0/0.5/0.25, then an early-finish ±1. 1 means a Confederate major victory, so the value is the
  `.BTL` column index directly. The port's player-relative tier maps to the column as `side == 0 ? tier : 6 − tier`.
  This is exact over every VP pair (`grade_mirror.py`), and the nudge direction agrees (survivor favoured).
  `VictoryWeightP1/P2` (#173) feed neither the grade nor the outcome. (bytes)
- **G3.** At the second click on the 0x3d7 victory screen, the battle number goes up by one and the reader seeks
  `#Battle<n>`. It then prefix-matches the current stem anywhere below that marker and takes column `outcome`.
  `004aa150` resolves the name. An exact `EC`/`LC`/`WC` goes to 0x3db (the campaign end). More than one space token
  goes to 0x3e3 (the choice). Otherwise `004adf70` and `004ab480` run, then 0x3d8 → 0x3da (Armory). The Armory's
  Done button loads the next battle. Campaign totals accumulate once per battle in `00430da0` and are read only
  by the 0x3db end report. Nothing resets them, or the battle history, at campaign start. (bytes)

## Headline findings

1. **The `.CMP` flow and the `Data.dat` flow are two different systems** (§1, §5). Only the `.CMP` one is live.
   `re/notes/campaign.md`'s flow diagram, and `docs/formats/data-dat.md`'s "the campaign flow loads battles only
   through `.scn`", describe the vestige.
2. **`campaign_FinishBattle 00458d30` is off the live path** (§4). The live battle end is `004bf710 → 004c0750 →
   004c0800`. Even where `00458d30` is called (`004c4050`, `0042b030`, modem), its carryover `00458f60`, battle
   index `++[0x5f3170]` and autosave `00459a10` all sit behind `00486960` (`g_GameType` ∈ [10,15]). The endgame
   movie `00458ec0` is called only from `00458d30`, so the original never plays it in a normal battle. The port
   plays it (§8, issue draft B).
3. **The live campaign battle end** is `004c0800` (§4). When `g_IsCampaignGame` is set it shows modal 0x66 with
   string **id 651**: "The smoke has cleared, General. Do you wish to save the game before proceeding to the campaign
   screens and re-equipping your army?" Yes sends `WM_COMMAND 0x9ccf`, which writes the INI save-set
   (`save_WriteGameIniSet`) and then enters 0x3d7. No enters 0x3d7 directly. This is the only campaign checkpoint;
   there is no autosave.
4. **The next battle's army is built inside `004aa7d0`**. It reads the next battle's own `.org/.ldr/.udt` and runs the
   database.c merge helpers. Before that, the advance itself runs `004adf70` (dead leaders' org slots → 99999) and
   `004ab480` (writes the `"%s%d.txt"` hospital report per side; zeroes the org/leader delta tables — see pins-army.md §2.2, which supersedes the earlier "reads"). These belong to the
   army owner and are listed in §6 with their call order only.
5. **The grade is side-absolute** (§2): ratio `[0x7d0fb0]/[0x7d0fb4]`. The early-finish nudge is `push 0` /
   `push 1` into `00475680` (any roster record of that side). It moves the tier toward the Confederates when any
   Confederate record exists, otherwise toward the Union when any Union record exists.
   No live code stores `+0xac == 3`, so "eliminated" (`004c08b0`) means an empty roster for that side, and the
   nudge favours the survivor. Port and original agree except when both sides are eliminated in one half
   (original: no nudge).
6. **`g_BattleOutcome` has three writers** (bytes, all xrefs): `00430da0` via `004aa710` (`4aa722`), the 0x3d7
   painter `004306e0` (`430c53`, the same value again), and the campaign-end screen `004019b0` (`401af2`). The last
   one overwrites it with the **campaign grade**: the mean of the history outcomes against 1.5/2.5/3.5/4.5.
7. **The campaign history** (`[0x7d0fd0]` rows; names at `0x7d0fd4` with stride 0x32; outcomes at `0x7d235c`) is
   keyed by the scenario's `full_filename` (struct `+0x14`, `0x4eb96c`). A repeated name overwrites its slot.
   Corpus: no path plays a `full_filename` twice (`btl_walk.py` searches forward over the state graph). The history is saved as the `.CPS` "campsum" file (`004aa610` writes,
   `004aa490` reads). The `.CPS` reader is the only thing that zeroes the count.
8. **Campaign totals are never reset** (§7). `g_CampaignKilledBySide 4ed170`, `…Wounded 4ed178` and `…Vp 4ed180`
   have three writers: the accumulation (`430f8d..430f99`), the `.SAF` restore (`40ac81/40acbd/40acf9`), and
   nothing else. A second campaign in the same session starts with the first campaign's totals and history
   (issue draft C).
9. **The side is a free choice**, made by the two flag buttons on campaign select. `004d7fb0(side)` writes
   `[0x506f04]` and `g_CampaignSideFlag`. Any campaign can be played from either side. At each load the AI seat is
   the standalone one: `g_GameType = (first_player == g_CampaignSideFlag) ? 0 : 1`
   (`4055de..4055fe`, `405a75..405a95`), never 10/11.
10. **The `.BTL` row match is a prefix match** (`_strnicmp(line, stem, strlen(stem))`). It runs from the
    `#Battle<n>` marker to EOF, and columns come from `strtok("\t")`. Corpus: no wrong-row prefix hit, no empty
    field, no `LC`/`WC`, every value is 99999 (end-battle text never shown), and every stem has
    NSC/SCF/ORG/LDR/UDT. **One dead end:** All West, a Union player who takes a Union Major at battle 9
    (`2Vicks5` → `EC Stones4`), reaches `Stones4` at battle 10. Its row exists only under `#Battle3`, so the original
    raises "Next Battle not found" and continues with uninitialised buffers (issue draft A; filed as #179, ruled a typo: the port reads `EC 3Vicks5`, matching the `#Battle8` copy of the row).
11. **The end-battle text file is `<.BTL stem>.txt`** (`004aa330`). The `.CMP` key `End_battle_text` is not read
    there. `'|'` becomes a newline. Unused in the corpus.
12. **#173 is settled**: `VictoryWeightP1/P2` (`00486b50` → `[0x4ee83c]/[0x4ee840]`, `atol`) scale combat-rule
    morale (CR 0x1a/0x1b) into `[0x5f4e74]/[0x5f4e78]`. Those two have no reader besides the reset `0049f370` and the
    binary session block. They are write-only and do not touch the grade.

---

## 1. G1: which loader each campaign battle uses

### 1.1 Start: `campaign_StartSelectedGame 004d72d0` (bytes `4d7507..4d762c`)

1. `[0x506f04]` (side) < 0, or no campaign selected → modal 0x66, return (decomp; the ids are pins-screens').
2. `g_CampaignSideFlag [0x4ed15c] = [0x506f04]` (`4d743c`).
3. `chdir(loader_BuildDataPath("", 3))`, the campaign dir (`4d7507..4d752b`).
4. `g_CampaignBattleNum [0x5811b4] = 0`, `g_IsCampaignGame [0x5811ac] = 1` (`4d753a`, `4d7547`).
5. `loader_ReadCmpCampaign 004a6980(&g_CampaignInfo 0x517a70, [0x4ff8b8] + idx*0x8bc + 0x9c)` (`4d7568`). The list
   entry stride is 0x8bc; `+0x9c` is the `.CMP` file name.
6. `campaign_ReadBtlFirstBattle 004a6810(local)` (`4d7575`): the first line whose first 7 chars are `"#Battle"`
   (`0x4fb738`). The next line, `strtok("\t")` token 0, is the first stem (decomp; the corpus agrees, `btl_walk.py`).
7. `chdir(BuildDataPath("", 1))` (scenario dir); `strcat(stem, ".scf")` (`0x4ed224`); `[0x4f6178] = alloc(0x8ec)`;
   `loader_ReadScfMetadata 00471f80([0x4f6178], "<stem>.scf")`. That is a one-entry browser buffer, not
   `g_CurrentSaveStem`. Then `[0x5811b8] = 0` (selected entry) and the old dir is restored (`4d75c7..4d7601`).
8. Solo or transport 1/2 → `state_ChangePhase(0x3e2)` (`4d761f`). 0x3e2 is the same briefing phase the scenario
   path uses (`004d8389`, `004d3d89`).

**Does not:** set `g_GameType`, reset `g_CampaignKilledBySide/WoundedBySide/VpBySide`, reset the history count
`[0x7d0fd0]`, or reset `[0x4ed188]` (§7).

### 1.2 Briefing → load: 0x3e2 → `00449ba0` (bytes `449c48..449c93`)

The 0x3e2 wndproc `00449030` submits order-queue command 7 on its start button (decomp `00449030:135-152`); the
callgraph edge is `0044bd20 → 0044d9b0 → 00449a10`. `00449a10` calls `00449ba0([0x5026e8], [0x5811b8])` (decomp).
`00449ba0` splits browser entry `[0x5811b8]`'s SCF `filename=` (`00474f20`) and appends `".nsc"` (`0x4f2744`). It then:
- `state_ChangePhase(0x3a0)` (`449c48`);
- `g_GameType != 3 → g_GameType = 6` (`449c55..449c5e`);
- `g_IsCampaignGame == 0 || g_CampaignBattleNum == 0` → **`loader_ReadNscScenario 00405080`** (`449c8b`), the full load;
  otherwise → **`004057a0`** (`449c7f`).

`004057a0` (bytes `4057a0..405c20`; the next function starts at `00405c20`) reads only the `scenario=`, `mapdesc=`,
`maphex=`, `maplabel=` and `terrmod=` keys. Its string refs are `0x4ed218/1c8/1dc/200/1ec`. It has no `unitdata=`,
`leader=` or `org=` arm: the roster came from `004aa7d0` (§1.3). It still re-seeds the VP pair and runs the same
`g_GameType 6 → 0/1` assignment (`405a75..405a95`).

### 1.3 Each next battle: Armory Done → `loader_ReloadRosterDatabase 004aa7d0(g_NextBattleName)`

The entry is `ui_WeaponsWndProc 004cb650`. On message `0x508`, wparam 0 (`4cb74a` → table `0x4cc090`/`0x4cc0d4`,
case 0 at `4cb9d4`): with `[0x4fe538] == 0` it asks modal 0x66 (via `0047bff0`) with id **399**, "Is your weapon
purchase complete?". No returns. Then `[0x4fe538] == 0` → `push 0x5178d0; call 0x4aa7d0` (`4cba39` → `4cba86`).
(`[0x4fe538] = 1` marks the tent's in-battle Armory visit, `004caeb0` case 0x69. That path returns to the tent
instead.)

`004aa7d0` (bytes, string refs and calls): `<name>.org` (`0x4ed19c`) → `004ade90`, `004ad770`; `<name>.ldr` (`0x4ed1c0`) →
`004adf00`, `004ad6b0`; `g_NumUnits = 0`; `00408b70`; `004ad4d0`; clear cell occupancy; `<name>.udt` (`0x4ed1b0`) → count,
alloc, `00405ff0` read; `00408b70`, `004acd00`, `004ad3b0`, `00408b70`; `<name>.scf` (`0x4ed224`) → `[0x4f6178] =
alloc(0x164e00)`, `00471f80`; `[0x5811b8] = 0`; `004b5660`; **`state_ChangePhase(0x3e2)`** (`4aab5f`). The next battle
then loads through §1.2 with `battlenum ≥ 1` → `004057a0`.

### 1.4 The vestige: `Data.dat` / `.scn` / `00459790`

- `00486960` returns 1 iff `g_GameType [0x5f4e70]` ∈ [10, 15] (bytes `486960..486977`).
- **Every write to `g_GameType`** (bytes; 89 xrefs classified): the constants are −1, 0, 1, 3 and 6 only
  (`401861 4018d5 4055e7 4055fe 405a7e 405a95 40bfec 40c502 40c519 42d65f 42db30 434761 449c5e 44dbb0 44dc9c
  44dd31 44debd 4d07d6 4d163d 4dd23f 4dd27e 4dd2e2 4dd7e8`). The register writes are `004d166a` (0) and
  `004d169b` (1), the menu seat choice. The file and network writes are `0040afc6` (`.SAF gametype=` via
  `0x4df0e0`), `00456cc7` (a modem packet byte) and `0049e346` (`push 4; push 0x5f4e70` in the binary session-block
  reader). **No code produces 10..15**; only a file or packet already carrying the value can.
- `0x3d9` (`0042d6a0`, the armopart screen whose 0x367 button calls `00459790`) is never entered. All seven aligned
  `.text` hits of the dword 0x3d9 disassemble as `cmp dword ptr [0x5f3dc0], 0x3d9` (`42e077 42e446 42f4d0 42f5a8
  42fa18 430096 430366`), plus one misaligned hit at `4a811e`. Every direct store to `g_CurrentPhase` is a constant
  that is not 0x3d9 (`c7 05`: 0x3a0/0x3a1/0x3d3/0x3d7/−1) or a register: `0043cd0e/cde2/ce96` inside
  `state_ChangePhase`, `004b1da5` (the restore after 0x3d3) and `00459a56` (in the dead autosave). It is not in any data
  section, and the saved-phase restore slots (`[0x4ee9dc]`, `[0x4fcd80]`, `[0x4fd2f4]`, initial −1) only replay
  phases that were entered.
- `004ddca0`, the other `0042c4a0`/`004804a0` route, is reached from the 0x3e0 wndproc only when
  `[0x4fe46c] == 0 && [0x4fe460] == 0 && [0x4f2fa4] == 0` (decomp `00449030:114-120`), and from the modem `004582b0`.
  0x3e0 is entered from the tent (`004caeb0` case 0x67, with `[0x4fe46c] = 1`, which only replays), the menu
  (`004d141d`), modem (`00458319`, `004586fd`) and `00459790` (dead). None of these is on the `.CMP` flow.
- `Data.dat`'s two `[Campaign]` sections (the coordinator's corpus note) back this vestige only.

## 2. G2: the outcome index (`campaign_ComputeBattleOutcome 00430da0`, bytes `430da0..430fb8`)

```
c = max(1, [0x7d0fb0]); u = max(1, [0x7d0fb4]); r = c / u          (x87; 0x4ffe2c FDIV-bug path aside)
tier = r > 4.0 ? 1 : r > 2.0 ? 2 : r >= 0.5 ? 3 : r >= 0.25 ? 4 : 5  (0x4ea0e0/e8/f0/f8, bytes 430df2..430e63)
if [0x5f291c] < ui_ComputeTotalTurns 00470410() - 1:                    (430eab..430eb3)
    if 00475680(0):  tier = max(1, tier-1); [7d0fa8] = round([7d0fa8]*1.25); [7d0fac] = round([7d0fac]*0.75)
    elif 00475680(1): tier = min(5, tier+1); [7d0fac] = round([7d0fac]*1.25); [7d0fa8] = round([7d0fa8]*0.75)
[7d0fa8] += [0x4ec194]; [7d0fac] += [0x4ec198]   (not campaign-gated; [7d0fa8]/[7d0fac] = Confed/Union weapons_captured, the Armory money)
if g_IsCampaignGame:                                                    (430f70)
    for s in 0,1: [4ed170+4s] += [7d0f70+4s]; [4ed178+4s] += [7d0f78+4s]; [4ed180+4s] += [7d0fb0+4s]
    campaign_SetBattleOutcome 004aa710(tier)                            (430fa8)
return tier
```

- `00475680(side)` returns 1 iff any of the `g_NumUnits [0x7d0bd8]` roster records (`[0x7d0fc0]`, stride 0xf8,
  `+0xb4` side) has that side (bytes `475680..4756b5`). The arguments are literal `push 0` (`430e94`) and `push 1`
  (`430ea1`).
- `[0x7d0fb4]` is the Union VP slot, not a total (`re/notes/state.md` Task 12 correction; this read agrees). The
  `globals.d/campaign.tsv` name `g_BattleVpTotal` is stale.
- **Column map:** the `.BTL` columns are Confed Major, Confed Minor, Draw, Union Minor, Union Major, which are tiers
  1..5 exactly. `campaign_ReadBtlNextBattle(g_BattleOutcome, …)` (`42d501..42d509`) takes token `(i−1)*2+1` (decomp
  `004a6590`).
- **When it runs:** at WM_CREATE of the 0x3d7 window (`0042d020` msg 1, decomp), so once per entry to 0x3d7. The
  entries are `004c0895` (modal No), and `004d20c7`/`004d05d5` (after a save, gated on `[0x4ed168]`, which WM_CREATE
  clears). Not ruled out: the saved-phase restores `004297c0`/`004bc7c0`/`004bdce0` (`state_ChangePhase` of a phase
  saved on entry to 0x3de/0x3df) would re-enter 0x3d7, and re-accumulate, if those screens can open over it.
  It runs for standalone battles too; only the accumulation is campaign-gated.
- **The port** (`rules/turn.cpp computeBattleOutcome`, `battle_screen.cpp openEndgameReport`) grades
  `own/enemy` for `model_.playerSide`. `grade_mirror.py` checks all 361,201 VP pairs in 0..600: original tier ==
  port tier (side 0) == 6 − port tier (side 1), with 0 mismatches. The nudge: the original's early finish requires
  an empty roster for one side, because `004c08b0` tests `+0xac != 3` and no live code stores 3 (deviation 6, #91).
  So "Confederate records exist" means the Confederates survived, the same as the port's
  `winningSide == playerSide`. A turn-limit end is never early: `004c0750` ends on the turn limit only when
  `ui_ComputeTotalTurns() == g_CurrentTurn` (`4c07cf..4c07dd`, at the end of the 0x3a1 half), and
  `00430da0`'s test is `g_CurrentTurn < total − 1`. They differ only when both sides empty in the same half: the original applies no
  nudge, while the port's `checkBattleEnd` reports own-eliminated first and nudges toward the enemy (inferred; edge).
- **`VictoryWeightP1/P2` (#173):** read once at startup by `00486b50` (`486c47..486cc8`, keys `0x4f9af0`/`0x4f9ae0`
  in `[main]`), stored by `_atol` into `[0x4ee83c]`/`[0x4ee840]`. Their only readers are CR 0x1a/0x1b in
  `combat_DoCombatRule 00422210` (`422977`, `422a79`) and `combat_DrlDoCombatRule 00492130` (`492838`, `49292d`):
  `[0x5f4e74/78] += morale * weight / 100`. `[0x5f4e74/78]` is referenced only there, by the reset `0049f370`
  (`49f5d8`, `49f63e`) and by the binary session block (`49e867`/`49e937` write, `49efe4`/`49f0b4` read). Write-only.
  #173 can close as harmless.

## 3. G3: the battle-to-battle sequence

### 3.1 The 0x3d7 victory screen `0042d020` (bytes `42d4b1..42d645`, decomp for WM_CREATE)

WM_CREATE: `[0x5023a0] = 00430da0()`. On 0x3d7, music is 0xb for a draw, else by `(g_CampaignSideFlag, tier)`: side 0 →
8 (≤2) or 10; side 1 → 9 (≤3) or 7. It then picks the art by side and tier (decomp; art and strings are pins-screens').
**The first click** (`[0x4f0e3c] == 0`) swaps to `<art>2.lbm` (`0x4f0ee0`) and sets `[0x4f0e3c] = 1`. **The second
click:**
- not campaign → `g_GameType = −1`, 0x3d6 (main menu).
- campaign: `g_CampaignBattleNum = g_CampaignBtlBattleIdx = battlenum + 1` (`42d4be..42d4d3`);
  `g_CampaignCurrBattleName 0x517ae4 ← g_CurrentSaveStem 0x4eb958` (struct +0 = the SCF `filename=` value).
- `004a6590(g_BattleOutcome, next, &value)` (`42d509`).
- `value != 99999` (`0x1869f`) → `004aa330(&g_CampaignBtlName 0x517ab4, value)`, shown in modal 0x66 (`42d511..42d560`).
- `004aa150(next)` → `g_NextBattleName 0x5178d0` (`42d57a`).
- 3-byte compare (NUL included, so exact) against `"WC"` `0x4f0edc`, `"LC"` `0x4f0ed8`, `"EC"` `0x4f0ed4` → any
  match → **0x3db** (`42d62e`).
- `campaign_CountNameTokens 004744b0(g_NextBattleName) > 1` → `[0x4ed188] = 1`, clear frame → **0x3e3** (`42d5eb`).
- otherwise `call 004adf70; call 004ab480` → **0x3d8** (`42d607..42d613`).

### 3.2 `campaign_ReadBtlNextBattle 004a6590` (decomp; corpus-emulated)

- The file is `loader_ResolveDataFile(g_CampaignBtlName, 3)` (the `.CMP` `database=` key; empty → `"deantest.btl"`).
- `g_CampaignBtlBattleIdx = max(1, battlenum)`; it seeks the first line whose first `strlen("#Battle%d")` chars equal
  the marker.
- `00474f20` splits the current name to its stem. From the line after the marker **to EOF**, the first line with
  `_strnicmp(line, stem, strlen(stem)) == 0` is the row. **This is a prefix match not bounded by the next marker.**
- `strtok(line, "\t")` (`0x4eb8f8`; runs of tabs collapse). `strtok(NULL)` is called `(i−1)*2+1` times, and that
  token is copied to `next`. The value is the following token: one space-field → `atoi`; several →
  `loader_GetSubField(tok, ' ', g_CampaignSideFlag != 0)`.
- Marker or row missing → error `00483a60("Next Battle not found", fullname)`. It returns without writing
  `next`/`value`, and the caller then uses its uninitialised stack buffers (decomp; issue draft A).

### 3.3 `campaign_PickNextBattleName 004aa150` (bytes `4aa150..4aa1bf`, decomp for the rest)

`won = side==0 ? outcome <= 3 : outcome >= 3` (`4aa156..4aa180`; a draw counts as not lost for both sides).
- **lost:** `g_NextBattleName = token 1` (`campaign_GetNameToken 00474540(next, 1)`, delimiter `" "` at `0x4f6748`).
- **won:** 1 token → it. `t1[:2] == "EC"` → `t2`. `t2[:2] == "EC"` → `t2`. Otherwise the whole field (→ the choice
  screen).

So `EC X` means "the campaign ends if the player loses, else X", and `X Y` means "X if the player loses, else the
player chooses". Both are corpus-real (`btl_walk.py`: 1,447 choice reaches; `EC` the only sentinel).

### 3.4 After the advance

| Branch | Phase | Next |
|---|---|---|
| `EC`/`LC`/`WC` | 0x3db `state_ShowAfterActionReport 004015f0` | WM_CREATE → `004019b0` campaign grade (§3.5) → click → `g_GameType = −1`, 0x3d6 |
| >1 token | 0x3e3 `ui_ChoiceWndProc` (`[0x4ed188] == 1`) | the commit `0045a550` copies the pick to `g_NextBattleName` (`45a6e5`), `004adf70`, `004ab480`, 0x3d8 (`45a6f3..45a6fd`) |
| single | 0x3d8 `state_BuildCasualtyReport 00401000` | done (`[0x4fe538] == 0`) → `004aab80` → 0x3da (`401239`) Armory → Done → `004aa7d0` → 0x3e2 (§1.3; pins-screens agrees) |

Campaign select and the battle choice share phase 0x3e3. `ui_GenericPanelWndProc 0042c660` routes to
`ui_ChoiceWndProc` when `[0x4ed188] != 0` and to the select screen `004d6cb0` otherwise. `004d72d0` treats any
phase other than 0x3e1 as campaign. `[0x4ed188]` is set at `42d5d3` and cleared by the commit (`45a6af`).
The screens themselves (art, strings, buttons, the choice UI) are pins-screens'.

### 3.5 Campaign-end grade `state_ShowBattleResultScreen 004019b0` (bytes `4019e0..401af8`)

`mean = Σ [0x7d235c][0..n) / [0x7d0fd0]`. Then `mean <= 1.5 → 1`, `<= 2.5 → 2`, `< 3.5 → 3`, `< 4.5 → 4`, else 5
(`0x4ea000/008/010/018` = 1.5/2.5/3.5/4.5). **`g_BattleOutcome = grade`** (`401af2`). Music, art and the report
follow from it (`state_FormatBattleReport 00401c40`, the only reader of the campaign totals, `401e73..401f27`). With
`n == 0` the division is 0/0 (unguarded; unreachable after one battle).

### 3.6 `campaign_SetBattleOutcome 004aa710` (bytes `4aa710..4aa7c8`)

`g_BattleOutcome = tier`. It searches the `[0x7d0fd0]` names (stride 0x32 from `0x7d0fd4`) for the current
`full_filename` (`0x4eb96c` = struct `+0x14`, written by `00471f80` from `full_filename=`). Found → overwrite that slot's
outcome. Not found → append. `btl_walk.py` finds no state from which the same `full_filename` is reachable again.

## 4. `campaign_FinishBattle 00458d30` in full (bytes `458d30..458eb5`), and why it is off-path

Order: `g_CurrentPlayer = 0`; `g_AiAutoPlay [0x5f4e58] = 0`; `004d2d10(0, −1)`; `InvalidateRect`.
**`if 00486960()`** (`g_GameType` ∈ [10, 15]): copy the six rank strings (`[0x5e0ab0..ac4]` = ids 1..6, "Brig. General" … "Captain") into the table
`[0x4f38b0..c4]`; `campaign_CarryoverBattleStats 00458f60` (pins-army); `inc [0x5f3170]`;
`campaign_AutosaveCampaign 00459a10`. Then, unconditionally: `video_PlayEndgameSmk 00458ec0`; `g_CurrentPlayer` = 0 for
type 10/13, 1 for type 11; `state_ChangePhase(0x3d7)`.

Callers (`--xref`): `004c41d1` (in `004c4050`), `0042b0a3` (in `0042b030`, under `004c4050`) and `00456fd0`
(modem). **`004c4050` never runs with a battle loaded.** Its seven call sites are `0047737a`, `004b6e93`,
`004b7037`, `004c2152`, `004c3e7b`, `004d0f12` and `00456d73`. The first four are the `je` arm of
`cmp [0x4ec244], 0` (`g_ScenarioLoaded`), whose other arm calls `004bf710` (e.g. `477364..47737a`,
`4b6e7e..4b6e93`). `004c3e7b` and `004d0f12` sit behind the same test (`004c3ca0` and menu `0x9c96`;
`4d0eb2..4d0eb9`). `00456d73` is modem packet 0x13. `00449ba0` sets `g_ScenarioLoaded = 1` for every battle.
So the live advance is `004bf710`, which ends battles through `004c0750 → 004c0800` (`4bf80f`, `4bf88a`) and never
calls `00458d30`.
`00458ec0` has no other caller. **Live campaign end:** `004c0800` (decomp, plus the bytes of `0x9ccf`'s tail
`4d20ba..4d20c7`) is `g_CurrentPlayer = 0`, `g_AiAutoPlay = 0`, `EnableWindow`, redraw; then, if campaign,
`[0x4ed168] = 1` and modal 0x66 id 651 (`string_slot.py 5e1238`). Yes (6) → `SendMessage(main, WM_COMMAND, 0x9ccf)` →
`input_CanHumanAct 004869b0`, which refuses only when `g_AiAutoPlay == 1` in a modem game (`4869b0..4869d5`);
`004c0800` has just zeroed `g_AiAutoPlay`. Then the save dialog → `save_WriteGameIniSet 0040b510` (cancelling skips
the write) → `[0x4ed168]` → 0x3d7. No → 0x3d7.

## 5. The side, the seat, and the campaign-select flags

- The select-screen setup `004d76a0` (shared by phases 0x3e1 and 0x3e3) sets `[0x506f04] = −1` (`4d77e6`). `004d7fb0(side)` (order-queue `0044d9b0`) highlights
  button `[0x506bc8 + side*4]` and writes `[0x506f04] = g_CampaignSideFlag = side` (`4d7fe7..4d7fed`).
  `004d7f90` → `004d72d0([0x506ed8])` is the start. Side 0 is Confederate and 1 is Union, matching the
  `.CMP` `r_`/`u_leader` pair (the art is pins-screens').
- The scenario's sides are fixed (`first_player` 0/1). The player can take either. AI seat: §1.2 / headline 9; the
  per-half auto-play decision is the standalone one (`re/notes/ai.md` "Seat encoding", types 0/1).
- Other writers of `g_CampaignSideFlag`: `.SAF` restore `40af97`; the modem start `4d8364` (also
  `g_IsCampaignGame = 0`); the choice commit `45a66c`; and **hotseat** `4bf864` (`g_GameType == 3` → the flag follows
  `g_CurrentPlayer` every half).

## 6. Calls on the live path that belong to the army owner (order only, interiors not pinned here)

The advance or the choice commit runs `004adf70` (walks units via `004ae1d0`; org slots whose leader `+0x98 != 0` →
99999), then `004ab480` (opens `"%s%d.txt"` from the `g_CampaignBtlName` stem; "Org delta" / "Leader delta" tables;
`004ac790/004ac990/004acac0/004acc40/004ad5b0`). The Armory then runs.
`004aa7d0` runs `004ade90 → 004ad770 → 004adf00 → 004ad6b0 → 00408b70 → 004ad4d0 → (udt) → 00408b70 → 004acd00 →
004ad3b0 → 00408b70`. The interlude tables `campaign_FreeInterludeTablesA 00459700` / `00459880` and
`campaign_ResetUnitsForInterlude` are reached only from `0042d6a0`/`00459790` (dead).

## 7. Campaign-cumulative state: what accumulates, when, who reads

| Global | Written | Read | Reset |
|---|---|---|---|
| `4ed170/174` killed, `4ed178/17c` wounded, `4ed180/184` VP | `00430da0` once per battle (`430f7b..430fa5`), from `7d0f70/78/b0` | `00401c40` (0x3db report), `save_WriteSafState` | `.SAF` read only (`40ac81`, `40acbd`, `40acf9`) |
| `7d0fd0` count, `7d0fd4` names, `7d235c` outcomes | `004aa710` (each battle), `004aa490` (`.CPS` read) | `004019b0`, `00401c40`, `004aa610` (`.CPS` write) | `004aa490` only (`4aa4db`) |
| `5811b4` battlenum | 0 at start (`4d753a`); +1 at each advance (`42d4ce`); −1 on the modem/choice paths | `004a6590`, `00449ba0`, `.SAF` | start |

## 8. Port map

| Behaviour | Lands in |
|---|---|
| Campaign START: side + `.CMP` → first stem (`004a6810`) → briefing → full `.NSC` load | `shell/screens/campaign_select_screen.cpp` (replace the notice stub); `gamedata/campaign.*` (`firstBattle(BattleTable)`, marker-seek order); reuse `briefing_screen` + `ctx.pendingBattle`; the seat as in `scenario_select_screen` (`playerSide` = chosen side) |
| Campaign state (battlenum, side, `.BTL` name, totals, history) | new `gamedata/campaign_state.*` or `rules/` struct, held on `AppContext` |
| Grade → column | `rules/turn.*`: a helper `outcomeColumn(tier, playerSide) = side==0 ? tier : 6-tier` beside `computeBattleOutcome`; `battle_screen.cpp openEndgameReport` stores it |
| Accumulation + history (once per battle, campaign only) | `openEndgameReport` (the WM_CREATE equivalent) |
| Battle-end modal 651 (save before the campaign screens) | `battle_screen.cpp`, before the report; Yes → native save (PR 2) |
| Advance: `#Battle<n>` seek, prefix match, outcome column, pick, sentinel, choice | `gamedata/campaign.*` (pure functions over `BattleTable`, which needs line order and markers kept) |
| End screen grade (mean, 1.5..4.5) | `report_screen` endgame mode, campaign variant |
| Next battle load (roster from `<stem>.org/.ldr/.udt` + merge, then map parts) | `gamedata/game_set.*` (`loadScenarioSet` split: roster parts vs map parts); the merge is PR 2 (pins-army) |
| Endgame movie | DEVIATION or removal: the original never reaches `00458ec0` on the live path (issue draft B) |

## 9. Oracle asks (only what code cannot settle)

None blocks PR 1. Tried: the full static chain above from bytes, the corpus walk, `re/dumps/` (no campaign dump),
and both Wine prefixes (no `camp*.sav`, no campaign `.CPS`). One low-cost confirmation would still help PR 2:
**play Shiloh (2 battles) battle 1 to its end as the Union.** Answer Yes at the "smoke has cleared" prompt and keep
the save set (`.sav/.saf/.cps/.udt/.ldr/.org`). Capture 0x3d7 (both clicks), the casualty screen, the Armory and the
next briefing. This confirms the 651 → save → 0x3d7 → 0x3d8 → 0x3da → 0x3e2 order and gives the first real `.CPS`
history row and carried roster for PR 2's fixtures.

## 10. Out-of-scope issue drafts

**A. All West: a Union Major at battle 9 dead-ends the campaign**
One route, Union side, each battle a Union Major: ShiloD1 → Shil2D5 → VNav3h → Ggulf3h → Ray5 → Jack5 → Champ5 →
Vicks5 → 2Vicks5 (`btl_walk.py`). `2Vicks5`'s Union Major field is `EC Stones4`. A winning Union player gets `Stones4` as battle 10, but its row is
only under `#Battle3`. The original shows "Next Battle not found" and then reads uninitialised `next`/`value`
buffers (`004a6590`, `0042d020`). It is a genuine defect (broken play), so it needs Andy's ruling: likely a
`DEVIATION` that falls back to the row found anywhere in the file, or ends the campaign.

**B. The port plays an endgame movie the original never reaches**
`video_PlayEndgameSmk 00458ec0` has one caller, `00458d30`, which the live battle end (`004c0800`) never calls.
`battle_screen.cpp openEndgameReport` plays `endgameSmkName(...)` before the report. The clips are absent from the
corpus, so nothing is visible today. Remove it, or record it as a deviation.

**C. Campaign totals and history are never reset between campaigns**
`004d72d0` resets neither `4ed170..187` nor `[0x7d0fd0]`. Only a `.SAF`/`.CPS` load does. A second campaign started
in the same session inherits the first campaign's killed/wounded/VP totals and its outcome history, which skews the
end grade (`004019b0`). Quirk or bug: ask Andy (the end grade is wrong, which argues for a deviation).

**D. Annotations and notes describe the vestige as the live flow**
`re/notes/campaign.md` (flow diagram, "both are live"), `docs/formats/data-dat.md` ("only through `.scn`"),
`globals.d/campaign.tsv` (`g_BattleVpTotal` is the Union VP slot; `g_BattleOutcome` names `004019b0` and `004aa710`
but not `004306e0`). Re-point them at §1 of this file.
