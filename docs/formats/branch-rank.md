# SPREAD/BRANCH.TXT and SPREAD/RANK.TXT — Branch rank bands and the rank ladder

Typed loaders: `cwg2::loadBranchTable` / `parseBranchTable` and `cwg2::loadRankTable` /
`parseRankTable` (`engine/src/gamedata/branch_rank.{h,cpp}`), returning `BranchTable` /
`RankTable`. Tests: `engine/tests/branch_rank_test.cpp`.

## Corpus

One shipped copy of each, in `iso/CWG2DATA/SPREAD/`; `gamefiles/` holds no copy. Both are
CRLF, tab-separated, with a header row. `RANK.TXT` has 13 data rows of 2 cells;
`BRANCH.TXT` has 4 data rows of exactly 30 cells, and no empty cell in either file.

## Loaders

**`loader_ReadRankTable` `00407390`** (raw `re/export/stage15-evidence/plan-c/raw_407390_rank.txt`).
A line is data iff `atoi(line)` is in (0, 10000) (`0040741b test` / `0040741d jle`,
`0040741f cmp 0x2710` / `00407424 jge`). Column 0 → `+0x00` (`00407448`); column 1 → strcpy
`+0x04` (`0040747e`); later columns are tokenised and ignored. Row stride `0x2c`
(`0040748f`). Tokens come from `strtok` on the delimiter at `004eb8f8`, so runs of tabs
collapse; the shipped file has no empty cell, so a non-collapsing reader gives the same rows.
The name keeps the line's trailing `\r` (display only; the port's reader strips it).

**`loader_ReadBranchTable` `004074d0`** (raw `t1/laneC/raw_4074d0.txt`, jump table decoded in
`plan-c/branch_jumptable.txt`). Same `atoi` gate (`0040755b`, `00407563`); column 0 →
`+0x00` (`0040758b`); jump table `004078a4`, index = column − 1, 29 entries
(`004075bb cmp eax,0x1c`). Columns 1–5 strcpy to `+0x04`, `+0x2c`, `+0x54`, `+0x7c`, `+0xa4`.
For echelon level `L` (0 corps … 3 regiment) the six rank columns `6+6L … 11+6L` are Union
max, Confederate max, Union target, Confederate target, Union min, Confederate min, stored at:

| Column | Store | Column | Store |
|---|---|---|---|
| 6+6L Union max | `+0xdc+4L` | 7+6L Conf max | `+0xcc+4L` |
| 8+6L Union target | `+0x11c+4L` | 9+6L Conf target | `+0x10c+4L` |
| 10+6L Union min | `+0x15c+4L` | 11+6L Conf min | `+0x14c+4L` |

So each array is indexed `side*4 + level` with side 0 Confederate (`branchEchelonSlot`).
Row stride `0x18c` (`00407863`). The loader reads lines with `fgets` into a 499-byte buffer;
the shipped header is 537 bytes, so it arrives in two chunks, and the second chunk (starting
inside a header name) has `atoi` 0 and is skipped by the same gate. Data rows are shorter than
the buffer.

The port reads both files with `parseTable` (tab, CRLF), gates rows with the same
`atoi`-in-(0, 10000) test (`legendGatedRowKey`), and requires exactly 2 (RANK) or 30
(BRANCH) cells per data row.

## RANK columns

| Col | Header | Port |
|---|---|---|
| 0 | `Rank ID` | `RankRow::id` |
| 1 | `Name` | `RankRow::raw[1]`; display only, not read by the port |

The row position is the rank **index** (0 = Admiral … 12 = Lieutenant) that `00408b70`
stores in a leader's `+0x64` (`408eb2..408ec7`, first match) and that the leader chain
compares against the BRANCH bands. `RankTable::indexOfId` returns the first matching row,
−1 when none.

## BRANCH columns

| Col | Header | Port |
|---|---|---|
| 0 | `Branch ID` | `BranchRow::id` |
| 1 | `Name` | `raw[1]` |
| 2–5 | `suffix 1` … `suffix 4` (per-echelon org suffix) | `raw[2..5]` |
| 6+6L, 7+6L | Union / Conf max rank | `BranchRow::maxRankId[branchEchelonSlot(1, L)]` / `[branchEchelonSlot(0, L)]` |
| 8+6L, 9+6L | Union / Conf target rank | `BranchRow::targetRankId[branchEchelonSlot(1, L)]` / `[branchEchelonSlot(0, L)]` |
| 10+6L, 11+6L | Union / Conf min rank | `BranchRow::minRankId[branchEchelonSlot(1, L)]` / `[branchEchelonSlot(0, L)]` |

"Max" is the most senior rank (lowest RANK index) allowed for that side and echelon, "min"
the most junior, and "target" the rank the interlude's promotions (`004ac990`) raise a leader
toward, one step per interlude (Stage 40, `re/export/stage40-evidence/pins-interlude.md` §2.4).
The name and the suffixes stay in `raw`. The suffix for level L (`+0x2c + L*0x28`) is
`raw[2+L]`; the interlude's generic org name `00474170` ("Surname's Bde", the 640 rename)
reads it. The mint (`00462f90`) builds a generated name from the same suffix + `" Leader #%d"`
(`OrgState::mintNameSuffix`, seeded at load).

## Resolution

`004a11e0` (raw `t1/laneC/raw_4a1180_branch_rank_resolve.txt`): UNITTYPE `+0x48` = the BRANCH
row whose id equals UNITTYPE `+0x44` (`4a120c..4a1210`), and each max/target/min rank id gets
its RANK row index stored 0x20 bytes later (`4a126f`, `4a12ab`, `4a12e4`), giving the index
arrays at `+0xec` / `+0x12c` / `+0x16c`. Both loops store on every match with no break, so
the **last** match wins, and an unmatched value keeps the zero the table was allocated with.
The port resolves by first match and −1 when unmatched (`indexOfId`); with unique ids, as
shipped, the results are identical.

## Values

RANK ids 1001…1013 at indices 0…12: Admiral, Commodore, Commander, Navy Captain, General,
Lieutenant Gen, Major General, Brigadier Gen (1008, index 7), Colonel, Lieut. Colonel, Major,
Captain, Lieutenant.

BRANCH slots `[C corps, C div, C brig, C reg, U corps, U div, U brig, U reg]`
(`plan-c/branch_rank_survey_output.txt`):

| Branch | `maxRankId` | `minRankId` |
|---|---|---|
| 1001 Infantry | 1005 1006 1007 1008 1005 1007 1008 1009 | 1007 1008 1009 1013 1008 1009 1010 1013 |
| 1002 Cavalry | same as Infantry | same as Infantry |
| 1003 Artillery | 1005 1008 1009 1010 1005 1008 1010 1011 | 1009 1011 1012 1013 1010 1012 1013 1013 |
| 1004 Naval | 1001 1001 1002 1003 1001 1001 1002 1003 | 1002 1003 1004 1004 1002 1003 1004 1004 |

As RANK indices, Infantry max = `4 5 6 7 4 6 7 8`, min = `6 7 8 12 7 8 9 12`. Every BRANCH rank
id resolves in RANK and every max index is ≤ the min index in all 32 slots. UNITTYPE
"Branch" (col 8, `+0x44`) resolves for all 16 rows.

## Consumers

- `buildBattleState` copies each org's band (both sides, the org's own level) and mint rank
  into `OrgState`, and each leader's RANK index into `LeaderState`.
- Those copies are the BRANCH/RANK inputs of the leader replacement chain (`00462e60`
  family, `re/notes/combat.md` "Stage 15 T1 pins" Q9).
