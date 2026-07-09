# Wine-oracle empty-list diagnosis (CWG2)

Stage 5 pre-work (2026-07-08): diagnosis of the empty battle/campaign lists +
Confederate-flag crash observed during the Stage 4 capture
(re/notes/shellflow.md). The fix below is applied at Stage 5 plan Task 1;
fold the outcome into docs/oracle/setup.md afterwards.

**Read-only investigation. Nothing in the prefix or repo was modified.**

## Root cause (confidence: HIGH — confirmed in the decompilation)

`GamePath` in the oracle's `Civilwar.ini` is set to `c:\game\` (the exe
directory), but the game's battle-list and campaign-list **enumerators build
their search directory from `GamePath`** — not from `ScenarioPath` /
`CampaignPath` / `CDRootPath`. Because `c:\game\` has no `scenario\` or
`campaign\` subdirectory, the directory scan finds nothing and both lists come
back empty.

### The two path systems in the binary

There are two independent path mechanisms, and the Stage-0 hand-layout satisfied
only one of them:

1. **Single-file open** → `loader_ResolveDataFile` (00473890). Two-stage
   fallback: it first tries `GamePath + subdir + file`, and **if that misses it
   retries with `CDRootPath + subdir + file`**, only popping the
   "file not found → WM_QUIT" dialog if both miss. `GamePath=c:\game\` misses,
   `CDRootPath=c:\cwg\` hits. This is why the menus/art loaded fine — every
   PICS/TITLE/movie file resolved via the CD-root fallback.

2. **Directory enumeration** (the battle/campaign lists) →
   `loader_BuildDataPath` (00473650). It builds `base + subdir + mask` where
   **`base` is copied from `DAT_00528730`, which `FUN_004a0c60` fills with the
   `GamePath` ini value** (verified: in 004a0c60, `GamePath` → `&DAT_00528730`,
   `CDRootPath` → `&DAT_00528800`). There is **no CD fallback here.**
   - Battle list: `FUN_0046f500` calls `loader_BuildDataPath(mask, 1)` →
     `GamePath\scenario\`, `__chdir` into it, `__findfirst("*.scf")`, and for
     each hit parses the text descriptor via `FUN_00471c30`
     (`filename=`, `full_filename=`, `description=`, `f_historical=`, leader
     name/gfx fields). `__chdir` to a nonexistent dir fails → `__findfirst`
     returns -1 → function returns 0 rows.
   - Campaign list: `FUN_00459f20` calls `loader_BuildDataPath(mask, 1)` and
     `(mask, 3)` → `GamePath\scenario\` and `GamePath\campaign\`. Same failure.

The subdir table inside `loader_BuildDataPath`/`loader_ResolveDataFile` is a
fixed array: index 0 `spread\`, 1 `scenario\`, 2 `savegame\`, 3 `campaign\`,
4 `netsaves\`.

### Evidence from the prefix

- `~/.wine-cwg2-whq/drive_c/game/` (= `c:\game\` = `GamePath`) contains the exe
  and DLLs but **no `scenario\` or `campaign\` subdir** (checked all cases).
- `~/.wine-cwg2-whq/drive_c/cwg/` (= `c:\cwg\` = `CDRootPath`/`ScenarioPath`
  parent) contains `SCENARIO\` (213 `.SCF`, 213 `.NSC`) and `CAMPAIGN\`
  (17 `.CMP`). A sample `.SCF`/`.CMP` confirmed the exact text-descriptor format
  the parser reads.
- Filesystem is **case-insensitive** (APFS default), so `scenario` vs
  `SCENARIO` is NOT the problem. Data is present and correctly named.
- The ini schema (`[main]`, `ScenarioPath/CampaignPath/SaveGamePath/TablePath/
  CDRootPath/GamePath`) matches the decomp key strings exactly — no wrong
  section/key names.
- `docs/oracle/setup.md` step 3 confirms only the **five** `d:\cwg\`→`c:\cwg\`
  lines were rewritten (Table/Save/Scenario/Campaign/CDRoot). **`GamePath` was
  left at the WIN95 disc value `c:\game\`** — that omission is the bug.
- The WIN31 disc ini used `GamePath=d:\cwg\` (the data root), i.e. the original
  layout pointed GamePath at the data. The WIN95 install relied on the installer
  copying the descriptor files into `c:\game\scenario\` etc.; the hand-layout
  put everything under `c:\cwg\` instead and never repointed GamePath.

### Which ini file the game actually reads (confidence: MEDIUM-HIGH)

The exe holds a single ini-name string `\civilwar.ini` (no drive). Passed to
`GetPrivateProfileStringA`, a name without a full drive path is resolved in the
**Windows directory**, i.e. `c:\windows\civilwar.ini`
(`~/.wine-cwg2-whq/drive_c/windows/civilwar.ini`). setup.md deliberately keeps a
copy there. Both copies are currently identical, so the safe move is to edit
**both**.

## Confederate-flag crash (confidence: MEDIUM-HIGH — downstream of the empty list)

The battle-select army-picker (flag) handler in the select dialog (0041a570)
acts on the **currently-selected scenario entry** in the ScenarioList buffer
(`DAT_004f6178`, records of `0x8ec` bytes). With zero enumerated entries and no
valid selection index, clicking a flag reads leader-gfx / preview fields from an
invalid/out-of-range record and dereferences garbage → crash. This is a
consequence of the empty list, not an independent bug; it should disappear once
the lists populate and a valid battle can be selected. Re-verify after the fix.

## Fix (execute at the keyboard)

**Recommended — one line.** Set `GamePath` to the data root, matching
`CDRootPath` (and mirroring the WIN31 disc's `GamePath=d:\cwg\`):

Edit BOTH files and change the `GamePath` line:
- `~/.wine-cwg2-whq/drive_c/windows/civilwar.ini`  ← the one the game reads
- `~/.wine-cwg2-whq/drive_c/game/Civilwar.ini`      ← kept in sync

```
GamePath=c:\cwg\
```
(keep the trailing backslash — the path is built as `base + "scenario\" + mask`).

That makes `GamePath\scenario\` = `c:\cwg\scenario\` (213 `.SCF`) and
`GamePath\campaign\` = `c:\cwg\campaign\` (17 `.CMP`), and also lets
savegame/netsaves/spread resolve on the first probe. `CDRootPath=c:\cwg\` stays
as the resolver's second probe, so nothing else regresses.

**Alternative (equivalent, more faithful to a real WIN95 install).** Leave
`GamePath=c:\game\` and create the missing subdirs under `c:\game\` (symlink to
avoid duplicating ~hundreds of MB):
```bash
cd ~/.wine-cwg2-whq/drive_c/game
ln -s ../cwg/SCENARIO scenario
ln -s ../cwg/CAMPAIGN campaign
ln -s ../cwg/SPREAD   spread
ln -s ../cwg/SAVEGAME savegame
ln -s ../cwg/NETSAVES netsaves
```
Prefer the one-line GamePath edit unless you specifically want the c:\game
layout.

Then relaunch:
```bash
export WINEPREFIX="$HOME/.wine-cwg2-whq"
cd "$WINEPREFIX/drive_c/game"
/opt/homebrew/bin/wine64 Cwg2.exe    # or the WineHQ wine-11 binary used before
```

## <1-minute smoke checks

**Before launching (filesystem sanity — should already pass):**
```bash
ls ~/.wine-cwg2-whq/drive_c/cwg/SCENARIO/*.SCF | wc -l   # expect 213
ls ~/.wine-cwg2-whq/drive_c/cwg/CAMPAIGN/*.CMP | wc -l   # expect 17
grep -i GamePath ~/.wine-cwg2-whq/drive_c/windows/civilwar.ini  # expect c:\cwg\ after edit
```

**In-game after the fix:** go to BATTLES. The two wells should now populate —
roughly **47 "Historical Battles"** (`.SCF` with `f_historical=1`) and
**166 "Alternate Battles"** (the rest); 213 total. CAMPAIGNS should show **17**
entries. If both wells fill, the fix worked; then re-test the Confederate flag
(should no longer crash) and capture a working battle for the Stage 5 fidelity
comparison.
