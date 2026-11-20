# CWG2 Stage 15 — Part C: Leader Data, the Leader Chain (#27) and Close-out

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

This is part C of the Stage 15 implementation plan. **Part A**
(`docs/superpowers/plans/2026-11-18-stage15-part-a-common-and-attack-ladder.md`: plan header, the common
section, T2–T5) holds every common rule this part relies on and does not repeat:
approval and dependencies, dispatch requirements and the three verbatim brief
lines, worktree rules, the `SDKROOT` export, the exact shared gates (build, serial
and parallel ctest, the four RE commands, `git diff --check`), the seven grind
commands from `re/export/stage15-evidence/baseline/commands.txt`, the
red/green/mutation procedure, the evidence index layout and the ledger-rows
table. Part B holds T6–T7. Where this part says "the shared gates" or "the seven
grinds" it means part A's text verbatim.

**Goal of part C:** load the leader data the live chain needs (T8), port the live
six-tier replacement chain `00462e60` with its apply step and mint (T9, closes
#27), and close the stage out (T10).

**Inputs every T8/T9 brief carries (in addition to part A's list):**

- Spec `docs/superpowers/specs/2026-11-18-cwg2-stage15-ladder-retreat-leaders-design.md`,
  Lane C and the "T1 amendments → Lane C" section (which governs).
- T1 pins `re/notes/combat.md` "Stage 15 T1 pins" **Q9** and **Q10** and
  "Decision-affecting findings" items 12–19 (T1 branch commits `258e104`,
  `476e5a5`, `2e1c9b7`; integrated into `stage15` before T2).
- Raw windows `re/export/stage15-evidence/t1/laneC/raw_*.txt`,
  `t1-review/r_leaders.s`, and this part's own evidence
  `re/export/stage15-evidence/plan-c/` (made while drafting; all read-only):
  - `raw_407390_rank.txt` — `loader_ReadRankTable` disassembly.
  - `branch_jumptable.txt` — the `004078a4` jump table of `loader_ReadBranchTable`
    decoded to column → offset.
  - `raw_408b70.txt` — `loader_ResolveRosterRefs` disassembly (upgrades the
    `+0x80`/`+0x84`/`+0x88`/`+0x64` resolution from D to B, below).
  - `branch_rank_survey.py` + `_output.txt` — both tables, the slot arrays and
    their RANK indices.
  - `ldr_side_survey.py` + `_output.txt`, `org_unit_survey.py` + `_output.txt` —
    the corpus facts quoted in T8/T9.

**Line numbers.** Every line number below is at `9d2dd8a` (spec head). T2–T7 land
first and will shift them, mostly in `combat.cpp`/`combat.h`. Locate each site by
the function or struct name given beside the number; the number is a hint. Known
shifts: part A's T2 moves the eligibility ladder (−220 lines) out of `combat.cpp`
into `rules/combat_eligibility.cpp`, all of it above the leader block, so the
leader block (`leaderHealthBand` … `rollLeaderCasualty`, :1140-1273 at `9d2dd8a`)
sits near :920-1053 when T9 starts. Part B's T6 moves the retreat family
(`retreatHexAdmits`, `findRetreatHex`, `resolveRetreatOrDestroy`,
`resolveMoraleOutcome`) to `rules/retreat.cpp`; it lies below the leader block and
does not shift it. `leaderInfluenceValue` (:1275-1293) is **not** part of the moved
block (part A's file map says "~:1140-1293"; the move ends at `rollLeaderCasualty`).

## Consistency with parts A and B (the tree T8 starts from)

T8 is cut after T7. Everything below is what part C relies on from the final
parts A and B (`2026-11-18-stage15-part-a-common-and-attack-ladder.md`, "Names this
part introduces" and Tasks 3–5; `2026-11-18-stage15-part-b-retreat.md`, Tasks 6–7).

- **Attack signatures after T5.** `attackEligibilityFrom` and `planAttack` take a
  **required** `const AttackEligibilityOptions&`
  (`{bool lineOfFire; bool night; int difficulty; ChargeIntent charge;}`, part A
  decision 1); `resolveAttack` keeps its shape with `AttackOptions` gaining
  `night` (T3) and feeding the preflight through `eligibilityOptionsOf` (T3/T5).
  **Part C's new and rewritten code calls none of the three except one existing
  call it does not change:** `combat_harness_test.cpp` "harness T7"'s
  `resolveAttack(st, 0, 1, fx.unitTypes, fx.weapons, fx.terrFx, fx.transFx,
  fx.tileInfo, fx.map, rng, nullptr)` (default `AttackOptions{}`: difficulty 0,
  not night, no Charge), kept exactly as T5's census left it. Every other part C
  test drives the chain through `rollLeaderCasualty` / `selectAndReplaceLeader`
  directly, so no part C literal depends on a ladder rung. Calls changed by part C:
  **none.**
- **Gate fixtures after T4/T5.** The worthiness rung `00464e50` and the
  difficulty gate `004651c0` refuse attackers whose stat7/stat8/stat9 are ≤ 24 or
  whose attack number is too low; part A's shared constant is
  `kGateReadyStat` (`combat_test_util.h`, T5 Step 4). "Harness T7" is the only part
  C test that resolves a real attack: its attacker already has
  `kHealthy7`/`kHealthy8` (and whatever T5's census raised to `kGateReadyStat`);
  T9b changes only the defender's org fixture and the leader assertions, never the
  attacker's stats, and its assertions (`leaderIdx == 1`, `commanderIdx`, pool
  slot) do not depend on casualty magnitudes. If T5's census did not raise that
  attacker and the attack is refused, T9b sets the attacker's `stat9 =
  kGateReadyStat` (and `stat7`/`stat8` only if ≤ 24) with the T5 comment, never a
  per-test literal.
- **`004651c0` reads the attacker's leader u7/u8** (via `leaderInfluenceValue`
  `kSeverityBias`/`kBreakpoint`) only at Intermediate/Advanced difficulty. T8 does
  not change u6/u7/u8 and health is not a gate input, so T8c's health default (99)
  and T8b's new leader fields do not interact with the gate. T9b does: a minted
  leader now carries u7 = u8 = 50 (was copied from the outgoing leader), so under
  difficulty 1/2 a unit led by a minted leader faces `160 − sum < 50` /
  `170 − sum < 50` and the Advanced threshold with u7 = 50. The harness attacker has
  no leader (`leaderInfluenceValue` returns 0.0) and runs at difficulty 0; the
  grinds run at difficulty 0 (`attack_grind.cpp` sets `difficulty = 0`; the AI
  grinds use default prefs, Beginner), so no expected test or grind delta comes
  from this. T9b's grind attribution names it if a delta appears.
- **Part B removed `AttackResult::attackerTrappedDestroyed`** (T7 2.3); part C
  never reads it. The leader-replacement presentation part C cites
  (`presentAttackResult`, strings 14/15) is unchanged by T3/T7.
- **Retreat code lives in `rules/retreat.cpp`** (declarations stay in `combat.h`);
  `retreat_search_test.cpp` holds Lane B's tests. Part C does not touch either.

## Facts this part adds to the T1 pins (drafting evidence, bytes-verified)

**F1. `loader_ReadRankTable` `00407390`** (`plan-c/raw_407390_rank.txt`). A line
is data iff `atoi(line)` is in (0, 10000) (`0040741b jle`, `0040741f cmp
0x2710; jge`). Column 0 → `+0x00` (`00407448`); column 1 → strcpy `+0x04`
(`0040747e`); row stride `0x2c` (`0040748f`). Tokens come from `strtok` on the
delimiter at `004eb8f8`, so runs of tabs collapse; the shipped file has no empty
cell, so a non-collapsing reader gives the same rows.

**F2. `loader_ReadBranchTable` `004074d0`** (`t1/laneC/raw_4074d0.txt`,
`plan-c/branch_jumptable.txt`). Same `atoi` gate (`0040755b`, `00407563`);
column 0 → `+0x00` (`0040758b`); jump table `004078a4`, index = column − 1,
29 entries (`004075bb cmp eax,0x1c`). Columns 1–5 strcpy to `+0x04`, `+0x2c`,
`+0x54`, `+0x7c`, `+0xa4`. For echelon level `L` (0 corps … 3 regiment) the six
rank columns `6+6L … 11+6L` are Union max, Confederate max, Union target,
Confederate target, Union min, Confederate min, stored at:

| Column | Store | Column | Store |
|---|---|---|---|
| 6+6L Union max | `+0xdc+4L` | 7+6L Conf max | `+0xcc+4L` |
| 8+6L Union target | `+0x11c+4L` | 9+6L Conf target | `+0x10c+4L` |
| 10+6L Union min | `+0x15c+4L` | 11+6L Conf min | `+0x14c+4L` |

So each array is indexed `side*4 + level` with side 0 Confederate — the slot T1
Q9 uses. Row stride `0x18c` (`00407863`).

**F3. `00408b70` reference resolver** (`plan-c/raw_408b70.txt`, now **B**):

- Every leader's `+0x80` is reset to 0 (`408b8c`) and `+0x88` to 99999
  (`408b98`); every org's `+0xd0` to 99999 (`408bb9`).
- Unit pass: a unit whose `.UDT` f1 or f22 names an org sets that org's `+0xd0`
  (`408c05`, `408c1b`); a unit's leader gets `+0x80 = 1` (`408c9c`).
- Org pass, outer loop over orgs in index order, inner over leaders: a leader
  named by the org's commander `+0x64` (`408d3e`), its `.ORG` f18 slot `+0xa8`
  (`408d60`) or any pool id `+0xb0..+0xbc` (`408d93`) gets `+0x80 = 1`,
  `+0x88 = org index`, `+0x84 = org id` (`408d46..408d58`, `408d6e..408d80`,
  `408d9a..408dac`). The **last** naming org in index order wins.
- Leader pass: `+0x88` = the first org whose id equals `+0x84` (`408e61..408e78`,
  `je` breaks); `+0x5c` = first BRANCH row matching `+0x58` (`408e89..408ea1`);
  `+0x64` = first RANK row matching `+0x60` (`408eb2..408ec7`).
- `00463600` calls it after every apply (`4636a1`), the mint after every append.

**F4. Corpus facts** (215 `.LDR`/`.UDT`/`.ORG` triples):

- `.LDR` f3 equals the side of every unit that names the leader (15,982/15,982),
  of every pool that lists it (67,338/67,338) and of every org commander except
  18 rows (one authored quirk repeated in 18 Tennessee files: org 20089, side 0,
  commander 8500 with f3 = 1).
- Every unit's org commander is the unit's leader (15,982/15,982). No pool lists
  its own org's commander. Every `.ORG` f19 pool has exactly four entries.
- Org ids are unique within every file; 302,271 leaders are named by exactly one
  org and one by two. So "the last naming org" is unambiguous in shipped data.
- `BRANCH.TXT` and `RANK.TXT` exist once each (`iso/CWG2DATA/SPREAD/`); `gamefiles/`
  holds no copy. Every BRANCH rank id resolves in RANK and every max-rank index
  is ≤ the min-rank index in all 32 slots. UNITTYPE "Branch" (col 8, `+0x44`)
  resolves for all 16 rows.
- Grind scenarios, `.LDR` f10 (health) and f14: HARDEE1 3,160 rows, f10 99 ×3,159
  and 80 ×1; BULL1 193 × 99; 3VICKS2 953 × 99; MALVER2 1,234 × 99; WASH2 2,795
  rows, 99 ×2,794 and 59 ×1; 2VICKS5 953 × 99. f14 is 0 in all of them.
- BULL1: 178 orgs, 193 leaders, 43 units; 47 orgs have a unit; 9 orgs have a
  non-empty pool; 4 leaders are named by nothing. Org 0 is Bonham's Bde (id
  1002, level 2, `.ORG` f3 1001 → Infantry, ancestors 1000/1001/1002, f5 = f18 =
  leader 1002, empty pool); leader 1002 (index 2) is side 0, branch 1001, rank
  1008 (index 7), health 99, f14 0.

**F5. BRANCH/RANK values** (`plan-c/branch_rank_survey_output.txt`). RANK ids
1001…1013 at indices 0…12 (1008 = "Brigadier Gen" = index 7). Slots
`[C corps, C div, C brig, C reg, U corps, U div, U brig, U reg]`:

| Branch | `maxRankId` | `minRankId` |
|---|---|---|
| 1001 Infantry | 1005 1006 1007 1008 1005 1007 1008 1009 | 1007 1008 1009 1013 1008 1009 1010 1013 |
| 1002 Cavalry | same as Infantry | same as Infantry |
| 1003 Artillery | 1005 1008 1009 1010 1005 1008 1010 1011 | 1009 1011 1012 1013 1010 1012 1013 1013 |
| 1004 Naval | 1001 1001 1002 1003 1001 1001 1002 1003 | 1002 1003 1004 1004 1002 1003 1004 1004 |

As RANK indices, Infantry max = `4 5 6 7 4 6 7 8`, min = `6 7 8 12 7 8 9 12`.

**F6. Band slot sources, re-read while drafting** (`t1/laneC/raw_463720.txt`,
`raw_4631d0.txt`). `00463720(c, row)` reads side and level from its first argument,
the candidate org (`463751 mov ecx,[esi+0x84]`, `463757 mov edx,[esi+0xd4]`), and the
branch row from its second (`46376b`); tier 3 pushes the casualty org's row
(`4634a3..4634a9`). `004631d0` reads side and level from the casualty org
(`4631fc`, `46320e`). Tier 2's and tier 3's parent compares each sit behind their
own level test (`463568..46358b`; `463424..46346d`), so a level outside the tested
values has no parent test.

## Quality-ledger rows for part C

Quote each row's full ledger text in the brief (part A's rule). Part C's
triggers:

| Row | Part C obligation |
|---|---|
| S9-2 | T8b (org table, unit `orgIdx`, leader chain fields) and T9c (removing `leaderPoolIdx`, `assigned`) are save-format changes; all six points, see T8b Step 6 |
| S9-1 | T8b adds `[org N]`, the fourth numbered-section loop: the shared `writeNumberedSections`/`parseNumberedSections` helper is mandatory in T8b |
| S11-4 | T9a moves the leader code out of `combat.cpp` (it shrinks by the moved lines); no part C task adds a line to `combat.cpp`; T10 re-measures |
| S7-6 | `battle_restore.cpp:27-31` and `battle_state.cpp:61-64` are fold-on-touch sites. T8b/T9c edit `battle_restore.cpp` only at :17-19, :38-42 and after :57, and `battle_state.cpp` only at :23-57, :153-225; reviewers confirm both sites are untouched (touching either makes the fold mandatory) |
| S14-6 | `leader_replacement.cpp` includes `combat.h` only for `unitClassOf`. Record it on the S14-6 row at T10 (third such consumer); no fold this stage |
| S9-5 | Only if `save_file.h` gains more than the new struct members; T8b keeps the header to the version comment |
| S11-1, S8-7, S14-2, S14-3 | Not touched by part C (no `calcAttackNumber` tail, no ratio caller, no eligibility edit) |

## Task 8: Lane C data — BRANCH/RANK loaders, leader and org state, save format, real leader health

**Dispatch gate:** T7 approved and integrated. Worktree
`/Users/aaymeloglu/git/cwg2/.claude/worktrees/stage15-t8`, branched from the
integrated `stage15` tip. Three commits, each with its own gates and grind
comparison: **T8a** loaders (no behaviour change), **T8b** fields, org table and
save format (no behaviour change), **T8c** leader health and side from data (the
only behaviour change in T8).

**Files:**
- Create `engine/src/gamedata/branch_rank.h`, `engine/src/gamedata/branch_rank.cpp`,
  `docs/formats/branch-rank.md`, `engine/tests/branch_rank_test.cpp`.
- Modify `engine/CMakeLists.txt` (`cwg2_gamedata` :33, `cwg2_tests` :104),
  `docs/formats/INDEX.md`, `docs/formats/spread.md` (BRANCH/RANK rows :12/:15 and
  the UNITTYPE offset note "col skips `+0x48`, unused/reserved" :49),
  `docs/formats/ldr.md` (rows f3 :11, f10 :18, f14 :22), `docs/formats/org.md`
  (row 18 :26), `docs/formats/udt.md` (port-rename paragraph :91),
  `docs/formats/sav.md` (native section :35-58).
- Modify `engine/src/gamedata/roster.h` (`UnitRecord` :13-58, `LeaderRecord`
  :61-106, `OrgRecord` :110-161), `roster.cpp` (`parseUnits` :46-73,
  `parseLeaders` :80-102, `parseOrgs` :109-131), `game_set.h` (`Roster` :73-96,
  `ScenarioSet` :144-167), `game_set.cpp` (`resolveRoster` :87-99,
  `loadScenarioSet` :162-202).
- Modify `engine/src/rules/battle_state.h` (`BattleUnit` :17-82, `LeaderState`
  :108-118, `BattleState` :136-186), `battle_state.cpp` (`makeBattleUnit` :23-57,
  `buildBattleState` :153-225).
- Modify `engine/src/shell/save_file.cpp` (whole file), `save_file.h` (:13-15
  comment only), `engine/src/shell/battle_restore.cpp` (:12-90).
- Tests: `engine/tests/battle_state_test.cpp`, `save_file_test.cpp`,
  `combat_invariants.h` (:204-205, :326-327), `combat_morale_test.cpp` (:1687,
  :1723 comments), and the six SPREAD fixture writers listed in T8b Step 5.

**Ledger:** S9-2, S9-1, S7-6 (steer clear), S9-5 (watch).

### T8a — BRANCH.TXT and RANK.TXT loaders

- [ ] **Step 1: Write the failing tests.** Create `engine/tests/branch_rank_test.cpp`:

```cpp
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

#include "assets/parse_util.h"
#include "corpus_util.h"
#include "gamedata/branch_rank.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/spread.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::test::corpusDataRoot;

namespace {

RankTable rankFrom(const std::string& text) {
    return parseRankTable(reinterpret_cast<const uint8_t*>(text.data()), text.size(), "RANK.TXT");
}
BranchTable branchFrom(const std::string& text) {
    return parseBranchTable(reinterpret_cast<const uint8_t*>(text.data()), text.size(), "BRANCH.TXT");
}

// A BRANCH row whose 24 rank cells are 2000 + column index, so every
// column -> slot mapping is distinguishable.
std::string syntheticBranchRow(int id) {
    std::string row = std::to_string(id) + "\tTest\ts1\ts2\ts3\ts4";
    for (int col = 6; col < 30; ++col) row += "\t" + std::to_string(2000 + col);
    return row + "\r\n";
}

const std::string kBranchHeader =
    "Branch ID\tName\tsuffix 1\tsuffix 2\tsuffix 3\tsuffix 4\tUnion Corps max rank\tConf Corps max rank\t"
    "Union Corps target rank\tConf Corps target rank\tUnion Corps min rank\tConf Corps min rank\t"
    "Union Div max rank\tConf Div max rank\tUnion Div target rank\tConf Div target rank\tUnion Div min rank\t"
    "Conf Div min rank\tUnion Brig max rank\tConf Brig max rank\tUnion Brig target rank\tConf Brig target rank\t"
    "Union Brig min rank\tConf Brig min rank\tUnion Reg max rank\tConf Reg max rank\tUnion Reg target rank\t"
    "Conf Reg target rank\tUnion Reg min rank\tConf Reg min rank\r\n";

fs::path spreadFile(const char* name) {
    const fs::path root = corpusDataRoot();
    return GameDataPaths{root / "CWG2DATA"}.spreadDir() / name;
}

}  // namespace

TEST_CASE("parseRankTable keeps data rows in file order behind the atoi gate [RE 00407390]",
          "[stage15][branch-rank]") {
    const RankTable t = rankFrom("Rank ID\tName\r\n1001\tAdmiral\r\n1008\tBrigadier Gen\r\n\r\n");
    REQUIRE(t.rows.size() == 2);  // header: atoi("Rank ID") == 0 (0040741b jle)
    CHECK(t.rows[0].id == 1001);
    CHECK(t.rows[1].id == 1008);
    CHECK(t.rows[1].raw.at(1) == "Brigadier Gen");
    CHECK(t.indexOfId(1008) == 1);
    CHECK(t.indexOfId(1013) == -1);
}

TEST_CASE("RankTable::indexOfId returns the first match [RE 00408b70 408eb5..408ec7]", "[stage15][branch-rank]") {
    const RankTable t = rankFrom("1009\tA\r\n1009\tB\r\n");
    CHECK(t.indexOfId(1009) == 0);
}

TEST_CASE("parseBranchTable maps Union/Confederate columns to side*4+level slots [RE 004078a4]",
          "[stage15][branch-rank]") {
    const BranchTable t = branchFrom(kBranchHeader + syntheticBranchRow(1001));
    REQUIRE(t.rows.size() == 1);
    const BranchRow& b = t.rows[0];
    CHECK(b.id == 1001);
    // Confederate slots 0..3 read cols 7/13/19/25 (max) and 11/17/23/29 (min);
    // Union slots 4..7 read cols 6/12/18/24 (max) and 10/16/22/28 (min).
    CHECK(b.maxRankId == std::array<int, 8>{2007, 2013, 2019, 2025, 2006, 2012, 2018, 2024});
    CHECK(b.minRankId == std::array<int, 8>{2011, 2017, 2023, 2029, 2010, 2016, 2022, 2028});
    CHECK(b.raw.size() == 30);
    CHECK(branchEchelonSlot(1, 2) == 6);
    CHECK(t.indexOfId(1001) == 0);
    CHECK(t.indexOfId(1004) == -1);
}

TEST_CASE("parseBranchTable rejects a data row without exactly 30 cells", "[stage15][branch-rank]") {
    const std::string shortRow = "1001\tInfantry\tCorps\r\n";
    CHECK_THROWS(branchFrom(kBranchHeader + shortRow));
}

TEST_CASE("corpus: every shipped RANK.TXT/BRANCH.TXT parses; one copy of each", "[stage15][branch-rank][corpus]") {
    const fs::path root = corpusDataRoot();
    if (!fs::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    int ranks = 0, branches = 0;
    for (const auto& e : fs::recursive_directory_iterator(root)) {
        if (!e.is_regular_file()) continue;
        const std::string name = e.path().filename().string();
        if (equalsIgnoreCase(name, "RANK.TXT")) {
            ++ranks;
            CHECK(loadRankTable(e.path()).rows.size() == 13);
        } else if (equalsIgnoreCase(name, "BRANCH.TXT")) {
            ++branches;
            CHECK(loadBranchTable(e.path()).rows.size() == 4);
        }
    }
    CHECK(ranks == 1);
    CHECK(branches == 1);
}

TEST_CASE("corpus: RANK.TXT ids 1001..1013 in order", "[stage15][branch-rank][corpus]") {
    const fs::path file = spreadFile("RANK.TXT");
    if (!fs::exists(file)) SKIP("no RANK.TXT at " + file.string());
    const RankTable t = loadRankTable(file);
    REQUIRE(t.rows.size() == 13);
    for (size_t i = 0; i < t.rows.size(); ++i) CHECK(t.rows[i].id == 1001 + int(i));
    CHECK(t.rows[7].raw.at(1) == "Brigadier Gen");
}

TEST_CASE("corpus: BRANCH.TXT rank slots match the shipped file", "[stage15][branch-rank][corpus]") {
    const fs::path file = spreadFile("BRANCH.TXT");
    if (!fs::exists(file)) SKIP("no BRANCH.TXT at " + file.string());
    const BranchTable t = loadBranchTable(file);
    REQUIRE(t.rows.size() == 4);
    using A = std::array<int, 8>;
    const A infMax{1005, 1006, 1007, 1008, 1005, 1007, 1008, 1009};
    const A infMin{1007, 1008, 1009, 1013, 1008, 1009, 1010, 1013};
    CHECK(t.rows[0].id == 1001);
    CHECK(t.rows[0].maxRankId == infMax);
    CHECK(t.rows[0].minRankId == infMin);
    CHECK(t.rows[1].id == 1002);
    CHECK(t.rows[1].maxRankId == infMax);
    CHECK(t.rows[1].minRankId == infMin);
    CHECK(t.rows[2].id == 1003);
    CHECK(t.rows[2].maxRankId == A{1005, 1008, 1009, 1010, 1005, 1008, 1010, 1011});
    CHECK(t.rows[2].minRankId == A{1009, 1011, 1012, 1013, 1010, 1012, 1013, 1013});
    CHECK(t.rows[3].id == 1004);
    CHECK(t.rows[3].maxRankId == A{1001, 1001, 1002, 1003, 1001, 1001, 1002, 1003});
    CHECK(t.rows[3].minRankId == A{1002, 1003, 1004, 1004, 1002, 1003, 1004, 1004});
}

TEST_CASE("corpus: every BRANCH band resolves in RANK with max no junior to min [RE 004a11e0]",
          "[stage15][branch-rank][corpus]") {
    const fs::path branchFile = spreadFile("BRANCH.TXT");
    const fs::path rankFile = spreadFile("RANK.TXT");
    if (!fs::exists(branchFile) || !fs::exists(rankFile)) SKIP("SPREAD tables not present");
    const BranchTable branches = loadBranchTable(branchFile);
    const RankTable ranks = loadRankTable(rankFile);
    for (const BranchRow& b : branches.rows)
        for (size_t slot = 0; slot < 8; ++slot) {
            INFO("branch " << b.id << " slot " << slot);
            const int maxIdx = ranks.indexOfId(b.maxRankId[slot]);
            const int minIdx = ranks.indexOfId(b.minRankId[slot]);
            CHECK(maxIdx >= 0);
            CHECK(minIdx >= 0);
            CHECK(maxIdx <= minIdx);
        }
}

TEST_CASE("corpus: every UNITTYPE.TXT Branch value names a BRANCH row", "[stage15][branch-rank][corpus]") {
    const fs::path branchFile = spreadFile("BRANCH.TXT");
    const fs::path typeFile = spreadFile("UNITTYPE.TXT");
    if (!fs::exists(branchFile) || !fs::exists(typeFile)) SKIP("SPREAD tables not present");
    const BranchTable branches = loadBranchTable(branchFile);
    const SpreadTable types = loadSpreadTable(typeFile);
    REQUIRE(types.rows.size() == 16);
    for (size_t r = 0; r < types.rows.size(); ++r) CHECK(branches.indexOfId(types.cellInt(r, "Branch")) >= 0);
}
```

  Register it in `engine/CMakeLists.txt:104` (append `tests/branch_rank_test.cpp`).

- [ ] **Step 2: Red.** Build. Expected: compile failure `'gamedata/branch_rank.h' file not
  found`. Add the header from Step 3 with stub bodies returning empty tables and
  `-1`, rebuild, and run `./engine/build/cwg2_tests '[stage15][branch-rank]'`.
  Expected failures: `t.rows.size() == 2` (0) and every corpus row-count check.
  Record the red log.

- [ ] **Step 3: Implement.** Create `engine/src/gamedata/branch_rank.h`:

```cpp
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace cwg2 {

// Typed views of SPREAD/RANK.TXT and SPREAD/BRANCH.TXT (docs/formats/branch-rank.md),
// the two tables the live leader-replacement chain reads (00462e60 family,
// re/notes/combat.md "Stage 15 T1 pins" Q9). Only the columns that chain reads are
// named; every row keeps all its cells in `raw`, the roster-record convention.

// RANK.TXT, loader_ReadRankTable (00407390): a line is data iff atoi(line) is in
// (0, 10000) (0040741b/0040741f); col 0 -> +0x00 (00407448), col 1 -> +0x04
// (0040747e), stride 0x2c (0040748f). The row position is the rank index that
// 00408b70 stores in a leader's +0x64 (408eb2..408ec7).
struct RankRow {
    int id = 0;                    // col 0 "Rank ID"
    std::vector<std::string> raw;  // every cell, verbatim
};

struct RankTable {
    std::vector<RankRow> rows;
    // First row whose id equals rankId (00408b70 breaks on the first match); -1 if none.
    int indexOfId(int rankId) const;
};

// The eight per-echelon slots of each BRANCH rank array: side*4 + level, side 0
// Confederate, level 0 corps .. 3 regiment (the index 00462ff3 and 00463751/00463757
// build; 004074d0 stores Confederate cells at +0xcc..+0xd8 and Union at +0xdc..+0xe8).
inline constexpr size_t kBranchEchelonSlots = 8;
constexpr int branchEchelonSlot(int side, int level) { return side * 4 + level; }

// BRANCH.TXT, loader_ReadBranchTable (004074d0): same atoi gate (0040755b/00407563);
// col 0 -> +0x00 (0040758b), stride 0x18c (00407863). The jump table at 004078a4
// (index = col - 1) stores the 24 rank cells as three 8-dword arrays: max at +0xcc,
// a third array at +0x10c (header "target"; no reader in the leader chain, so it
// stays in `raw`) and min at +0x14c.
struct BranchRow {
    int id = 0;                                        // col 0 "Branch ID"
    std::array<int, kBranchEchelonSlots> maxRankId{};  // +0xcc[slot]: cols 7/13/19/25 Conf, 6/12/18/24 Union
    std::array<int, kBranchEchelonSlots> minRankId{};  // +0x14c[slot]: cols 11/17/23/29 Conf, 10/16/22/28 Union
    std::vector<std::string> raw;                      // all 30 cells, verbatim
};

struct BranchTable {
    std::vector<BranchRow> rows;
    // First row whose id equals branchId; -1 if none (branch-rank.md on 004a11e0).
    int indexOfId(int branchId) const;
};

RankTable parseRankTable(const uint8_t* data, size_t size, const std::string& name);
RankTable loadRankTable(const std::filesystem::path& path);
BranchTable parseBranchTable(const uint8_t* data, size_t size, const std::string& name);
BranchTable loadBranchTable(const std::filesystem::path& path);

}  // namespace cwg2
```

  Create `engine/src/gamedata/branch_rank.cpp`:

```cpp
#include "gamedata/branch_rank.h"

#include <optional>

#include "assets/file_bytes.h"
#include "assets/parse_util.h"
#include "assets/table.h"

namespace cwg2 {
namespace {

constexpr size_t kRankCols = 2;    // "Rank ID", "Name"
constexpr size_t kBranchCols = 30; // id, name, 4 suffixes, 24 rank cells

template <typename Row>
int firstIndexOf(const std::vector<Row>& rows, int id) {
    for (size_t i = 0; i < rows.size(); ++i)
        if (rows[i].id == id) return int(i);
    return -1;
}

}  // namespace

int RankTable::indexOfId(int rankId) const { return firstIndexOf(rows, rankId); }
int BranchTable::indexOfId(int branchId) const { return firstIndexOf(rows, branchId); }

RankTable parseRankTable(const uint8_t* data, size_t size, const std::string& name) {
    const Table t = parseTable(data, size, name, '\t');
    RankTable out;
    for (size_t r = 0; r < t.rows.size(); ++r) {
        const std::optional<int> id = legendGatedRowKey(t.rows[r]);  // 0040741b/0040741f
        if (!id) continue;
        requireCols(t, r, kRankCols);
        out.rows.push_back({*id, t.rows[r]});
    }
    return out;
}

RankTable loadRankTable(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseRankTable(bytes.data(), bytes.size(), path.string());
}

BranchTable parseBranchTable(const uint8_t* data, size_t size, const std::string& name) {
    const Table t = parseTable(data, size, name, '\t');
    BranchTable out;
    for (size_t r = 0; r < t.rows.size(); ++r) {
        const std::optional<int> id = legendGatedRowKey(t.rows[r]);  // 0040755b/00407563
        if (!id) continue;
        requireCols(t, r, kBranchCols);
        const std::vector<std::string>& cells = t.rows[r];
        BranchRow row;
        row.id = *id;
        // Per level L the six cells 6+6L..11+6L are Union max, Conf max, Union
        // target, Conf target, Union min, Conf min (jump table 004078a4).
        for (int level = 0; level < 4; ++level) {
            const size_t base = 6 + 6 * size_t(level);
            row.maxRankId[size_t(branchEchelonSlot(1, level))] = parseIntLenient(cells[base]);
            row.maxRankId[size_t(branchEchelonSlot(0, level))] = parseIntLenient(cells[base + 1]);
            row.minRankId[size_t(branchEchelonSlot(1, level))] = parseIntLenient(cells[base + 4]);
            row.minRankId[size_t(branchEchelonSlot(0, level))] = parseIntLenient(cells[base + 5]);
        }
        row.raw = cells;
        out.rows.push_back(std::move(row));
    }
    return out;
}

BranchTable loadBranchTable(const std::filesystem::path& path) {
    const std::vector<uint8_t> bytes = readFileBytes(path);
    return parseBranchTable(bytes.data(), bytes.size(), path.string());
}

}  // namespace cwg2
```

  Add `src/gamedata/branch_rank.cpp` to `add_library(cwg2_gamedata …)` (`engine/CMakeLists.txt:33`).

- [ ] **Step 4: Format docs.** Create `docs/formats/branch-rank.md` with these sections
  (complete text, no placeholders): **Corpus** (one shipped copy of each in
  `iso/CWG2DATA/SPREAD/`, none in `gamefiles/`; RANK 13 data rows, BRANCH 4,
  CRLF, tab-separated, BRANCH rows exactly 30 cells); **Loaders** (F1 and F2 above
  verbatim, including the `strtok` note); **RANK columns** (`Rank ID` → `RankRow::id`,
  `Name` → `raw[1]`, display only, not read by the port); **BRANCH columns** (the F2
  table; `maxRankId`/`minRankId` typed; name, suffixes and the "target" array stay
  in `raw` — the mint's generated name `suffix(level+1) + " Leader #%d"` is not
  displayed by the port, T9); **Resolution** (`004a11e0`, raw
  `t1/laneC/raw_4a1180_branch_rank_resolve.txt`: UNITTYPE `+0x48` = BRANCH row whose
  id equals `+0x44` (`4a120c..4a1210`), and each max/target/min rank id gets its RANK
  row index stored 0x20 bytes later (`4a126f`, `4a12ab`, `4a12e4`); both loops store
  on every match with no break, so the **last** match wins and an unmatched value
  keeps the zero the table was allocated with. The port resolves by first match and
  −1 when unmatched; with unique ids, as shipped, the results are identical);
  **Values** (the F5 tables); **Consumers** (`buildBattleState` org snapshot, T8b;
  the leader chain, T9). In `INDEX.md` add the row
  `| SPREAD/BRANCH.TXT, SPREAD/RANK.TXT | 1 each | [branch-rank.md](branch-rank.md) | parsed ✓ (typed, Stage 15), semantics: full for the columns the leader chain reads (id, max/min rank slots); the rest kept raw |`.
  In `spread.md` link both table rows to `branch-rank.md`, and replace the
  "col9 `+0x4c` (col skips `+0x48`, unused/reserved)" text with "col9 `+0x4c`
  (`+0x48` is the resolved BRANCH row index written by `004a11e0`, `4a1210`)".

- [ ] **Step 5: Green and gates.** Run `[stage15][branch-rank]`, the `[corpus]`
  filter and the shared gates. Expected: previous integrated tip (T7) count + 9
  test cases — **1416** if T7 ends at 1407 — serial and parallel, zero skips. The seven grinds are **byte-identical**
  to the previous tip (no consumer yet).

- [ ] **Step 6: Mutations** (full suite each, per part A):
  Union/Confederate columns swapped in `parseBranchTable` (`base`/`base + 1`) →
  "parseBranchTable maps Union/Confederate columns…" and the corpus slot test;
  min read from the "target" cell (`base + 2`/`base + 3`) → both;
  `indexOfId` returns the last match → "RankTable::indexOfId returns the first match";
  atoi gate removed (header kept as a row) → "parseRankTable keeps data rows…" (3 rows).

- [ ] **Step 7: Commit.**

```sh
git add -- engine/src/gamedata/branch_rank.h engine/src/gamedata/branch_rank.cpp engine/tests/branch_rank_test.cpp engine/CMakeLists.txt docs/formats/branch-rank.md docs/formats/INDEX.md docs/formats/spread.md
git commit -m 'feat(gamedata): typed BRANCH.TXT and RANK.TXT loaders' -m 'Co-Authored-By: <implementer model> <noreply@anthropic.com>'
```

### T8b — Leader, org and unit fields; org table in BattleState; save format

Nothing in T8b changes behaviour: the old leader chain still reads
`leaderPoolIdx`, `assigned`, the derived side and health 100. T8b only adds data.

- [ ] **Step 1: Write the failing tests.** Append to `engine/tests/battle_state_test.cpp`
  (add `#include <array>`, `#include "corpus_util.h"`, `#include "gamedata/branch_rank.h"`
  and `#include "gamedata/gamedata_paths.h"` at the top if absent):

```cpp
namespace {

// UNITTYPE rows with the Branch column (+0x44, spread.md): 9001 -> branch 1001.
SpreadTable unitTypesWithBranch() {
    SpreadTable t;
    t.header = {"ID", "MP", "class", "Stack", "Branch"};
    t.rows = {{"9001", "5", "1", "1", "1001"}};
    return t;
}

// The shipped Infantry BRANCH row's rank slots (branch-rank.md).
BranchTable infantryBranch() {
    BranchRow b;
    b.id = 1001;
    b.maxRankId = {1005, 1006, 1007, 1008, 1005, 1007, 1008, 1009};
    b.minRankId = {1007, 1008, 1009, 1013, 1008, 1009, 1010, 1013};
    return BranchTable{{b}};
}

RankTable shippedRanks() {
    RankTable r;
    for (int id = 1001; id <= 1013; ++id) r.rows.push_back({id, {}});
    return r;
}

}  // namespace

TEST_CASE("buildBattleState snapshots the org table the leader chain reads [RE 00408b70]", "[stage15][leader-data]") {
    LeaderRecord commander;
    commander.id = 5000;
    commander.branchId = 1001;
    commander.rankId = 1008;
    commander.outOfAction = true;
    LeaderRecord reserve;
    reserve.id = 5001;
    reserve.rankId = 1009;

    OrgRecord brigade;
    brigade.id = 120;
    brigade.side = 0;
    brigade.orgLevel = 2;
    brigade.parentOrgId = 9001;  // .ORG f3 = unit-type id (org.md)
    brigade.corpsOrgId = 100;
    brigade.divisionOrgId = 110;
    brigade.brigadeOrgId = 120;
    brigade.leaderId = 5000;
    brigade.u18 = 5000;
    brigade.leaderPool = {99999, 5001, 99999, 99999};
    OrgRecord orphan = brigade;  // no unit names it
    orphan.id = 130;
    orphan.brigadeOrgId = 130;
    orphan.leaderId = 5001;
    orphan.u18 = 99999;
    orphan.leaderPool = {99999, 99999, 99999, 99999};

    UnitRecord u = cwg2::rules_test::makeUnit(1, 0, 101, 0, 9001);
    u.orgNodeId = 120;
    u.leaderId = 5000;

    ScenarioSet set;
    set.roster = resolveRoster({u}, {commander, reserve}, {brigade, orphan}, unitTypesWithBranch(),
                               cwg2::rules_test::idOnlyTable());
    set.branches = infantryBranch();
    set.ranks = shippedRanks();
    const BattleState st = buildBattleState(set);

    REQUIRE(st.orgs.size() == 2);
    const OrgState& o = st.orgs[0];
    CHECK(o.id == 120);
    CHECK(o.side == 0);
    CHECK(o.level == 2);
    CHECK(o.ancestorIds == std::array<int, 3>{100, 110, 120});
    CHECK(o.branchId == 1001);
    CHECK(o.hasUnit);                       // the unit's .UDT f1 names it (408c05)
    CHECK_FALSE(st.orgs[1].hasUnit);
    CHECK(o.u18LeaderIdx == 0);
    CHECK(o.commanderIdx == 0);
    CHECK(o.poolIdx == std::array<int, 4>{-1, 1, -1, -1});  // 99999 slots stay empty
    // Brigade level 2: Confederate slot 2 -> RANK idx 6..8, Union slot 6 -> 7..9.
    CHECK(o.bandMaxRankIdx == std::array<int, 2>{6, 7});
    CHECK(o.bandMinRankIdx == std::array<int, 2>{8, 9});
    CHECK(o.mintRankId == 1009);            // Confederate brigade min rank (00462ff3)

    REQUIRE(st.units.size() == 1);
    CHECK(st.units[0].orgIdx == 0);
    CHECK(st.leaders[0].branchId == 1001);
    CHECK(st.leaders[0].rankId == 1008);
    CHECK(st.leaders[0].rankIdx == 7);
    CHECK(st.leaders[0].outOfAction);
    CHECK(st.leaders[1].rankIdx == 8);
}

TEST_CASE("an org named only by a unit's attached-org field still has a unit [RE 408c1b]", "[stage15][leader-data]") {
    OrgRecord host;
    host.id = 120;
    OrgRecord attached;
    attached.id = 300;
    UnitRecord u = cwg2::rules_test::makeUnit(1, 0, 101, 0, 9001);
    u.orgNodeId = 120;
    u.attachedOrgId = 300;  // .UDT f22
    ScenarioSet set;
    set.roster = resolveRoster({u}, {}, {host, attached}, cwg2::rules_test::idOnlyTable(),
                               cwg2::rules_test::idOnlyTable());
    const BattleState st = buildBattleState(set);
    REQUIRE(st.orgs.size() == 2);
    CHECK(st.orgs[0].hasUnit);
    CHECK(st.orgs[1].hasUnit);
}

TEST_CASE("an org whose branch has no BRANCH row gets no rank band and the sentinel mint rank",
          "[stage15][leader-data]") {
    OrgRecord o;
    o.id = 120;
    o.orgLevel = 2;
    o.parentOrgId = 9001;
    ScenarioSet set;  // no BRANCH/RANK rows: a hand-built fixture
    set.roster = resolveRoster({}, {}, {o}, unitTypesWithBranch(), cwg2::rules_test::idOnlyTable());
    const BattleState st = buildBattleState(set);
    REQUIRE(st.orgs.size() == 1);
    CHECK(st.orgs[0].branchId == 1001);
    CHECK(st.orgs[0].bandMaxRankIdx == std::array<int, 2>{-1, -1});
    CHECK(st.orgs[0].bandMinRankIdx == std::array<int, 2>{-1, -1});
    CHECK(st.orgs[0].mintRankId == 99999);
}

TEST_CASE("corpus: BULL1's org 0 and its commander snapshot [RE 00408b70]", "[stage15][leader-data][corpus]") {
    const std::filesystem::path root = cwg2::test::corpusDataRoot();
    if (!std::filesystem::exists(root / "CWG2DATA")) SKIP("game data not present");
    const GameDataPaths paths{root / "CWG2DATA"};
    const ScenarioSet set = loadScenarioSet(paths, paths.scenarioDir() / "BULL1.NSC");
    const BattleState st = buildBattleState(set);
    REQUIRE(st.orgs.size() == 178);
    REQUIRE(st.leaders.size() == 193);
    int withUnit = 0, withPool = 0;
    for (const OrgState& o : st.orgs) {
        withUnit += o.hasUnit ? 1 : 0;
        withPool += (o.poolIdx != std::array<int, 4>{-1, -1, -1, -1}) ? 1 : 0;
    }
    CHECK(withUnit == 47);
    CHECK(withPool == 9);
    const OrgState& bonham = st.orgs[0];  // "Bonham's Bde"
    CHECK(bonham.id == 1002);
    CHECK(bonham.level == 2);
    CHECK(bonham.ancestorIds == std::array<int, 3>{1000, 1001, 1002});
    CHECK(bonham.branchId == 1001);
    CHECK(bonham.commanderIdx == 2);
    CHECK(bonham.u18LeaderIdx == 2);
    CHECK(bonham.bandMaxRankIdx == std::array<int, 2>{6, 7});
    CHECK(bonham.bandMinRankIdx == std::array<int, 2>{8, 9});
    CHECK(bonham.mintRankId == 1009);
    CHECK(st.leaders[2].branchId == 1001);
    CHECK(st.leaders[2].rankId == 1008);
    CHECK(st.leaders[2].rankIdx == 7);
    CHECK_FALSE(st.leaders[2].outOfAction);
}
```

  Append to `engine/tests/save_file_test.cpp`. First extend the fixture so the new
  fields carry non-default values that a restore still accepts. In
  `makeFixtureScenarioSet()` (:26-72): give `commander` `branchId = 1001`,
  `rankId = 1008`; give `reserve` `rankId = 1009`, `outOfAction = true`; give
  `confedOrg` `leaderId = 5000`, `u18 = 5000` and change its pool to
  `{99999, 6000, 99999, 99999}`; after `set.roster = …` add
  `set.ranks = RankTable{{{1008, {}}, {1009, {}}}};`. In `makeFixtureSave()` (:76-152)
  add after `sg.state.leaders[1].health = 77;`:

```cpp
    sg.state.orgs[0].commanderIdx = 1;          // 00463600 moved the command to the reserve
    sg.state.orgs[0].poolIdx = {-1, -1, -1, -1}; // 004637e0 cleared his pool slot
    sg.state.leaders[1].outOfAction = false;     // mutable +0x90, flipped from its .LDR value
```

  Then add the tests (and `#include "gamedata/branch_rank.h"`, `#include <sstream>`
  is already present):

```cpp
namespace {
// Drops every line a pre-Stage-15 writer did not emit: the [org N] sections and the
// orgs=/orgidx=/branchid=/rankid=/rankidx=/outofaction= keys.
std::string withoutStage15LeaderKeys(const std::string& text) {
    std::istringstream in(text);
    std::string line, out;
    bool inOrg = false;
    while (std::getline(in, line)) {
        if (!line.empty() && line.front() == '[') inOrg = line.rfind("[org ", 0) == 0;
        if (inOrg) continue;
        bool dropped = false;
        for (const char* key : {"orgs=", "orgidx=", "branchid=", "rankid=", "rankidx=", "outofaction="})
            dropped = dropped || line.rfind(key, 0) == 0;
        if (!dropped) out += line + "\n";
    }
    return out;
}
}  // namespace

TEST_CASE("org table, unit org and leader chain fields round-trip [INV]", "[stage15][save]") {
    const SaveGame sg = makeFixtureSave();
    const std::string text = writeSaveText(sg);
    CHECK(text.find("orgs=2\n") != std::string::npos);
    CHECK(text.find("[org 0]\n") != std::string::npos);
    CHECK(text.find("commanderidx=1\n") != std::string::npos);
    CHECK(text.find("poolidx=-1,-1,-1,-1\n") != std::string::npos);
    CHECK(text.find("orgidx=0\n") != std::string::npos);
    CHECK(text.find("rankidx=0\n") != std::string::npos);
    std::string err;
    const auto parsed = parseSaveText(text, &err);
    INFO(err);
    REQUIRE(parsed);
    CHECK(*parsed == sg);
    CHECK(parsed->state.orgs == sg.state.orgs);
    CHECK(parsed->state.leaders[0].rankId == 1008);
    CHECK(parsed->state.leaders[1].rankIdx == 1);
    REQUIRE_NOTHROW(restoreBattle(*parsed, makeFixtureScenarioSet()));
}

TEST_CASE("a save holding a minted leader restores [RE 00462f90 appends to g_LeaderTable]", "[stage15][save]") {
    SaveGame sg = makeFixtureSave();
    LeaderState minted;
    minted.u6 = minted.u7 = minted.u8 = 50;
    minted.rankId = 99999;
    sg.state.leaders.push_back(minted);
    sg.state.units[0].leaderIdx = int(sg.state.leaders.size()) - 1;
    std::string err;
    const auto parsed = parseSaveText(writeSaveText(sg), &err);
    INFO(err);
    REQUIRE(parsed);
    const RestoredBattle restored = restoreBattle(*parsed, makeFixtureScenarioSet());
    CHECK(restored.model.state.leaders.size() == 3);
}

TEST_CASE("a pre-Stage-15 save is seeded with the scenario's org table on restore", "[stage15][save]") {
    SaveGame sg = makeFixtureSave();
    sg.state.orgs[0] = buildBattleState(makeFixtureScenarioSet()).orgs[0];  // the old port never mutated orgs
    sg.state.leaders[1].outOfAction = true;                                  // nor +0x90
    std::string err;
    const auto parsed = parseSaveText(withoutStage15LeaderKeys(writeSaveText(sg)), &err);
    INFO(err);
    REQUIRE(parsed);
    CHECK(parsed->state.orgs.empty());
    CHECK(parsed->state.units[0].orgIdx == -1);
    const RestoredBattle restored = restoreBattle(*parsed, makeFixtureScenarioSet());
    CHECK(restored.model.state.orgs == sg.state.orgs);
    CHECK(restored.model.state.units[0].orgIdx == sg.state.units[0].orgIdx);
    CHECK(restored.model.state.leaders[0].rankIdx == 0);
    CHECK(restored.model.state.leaders[1].outOfAction);
    CHECK(restored.model.state.leaders[0].health == 42);  // saved live values are kept
}
```

  Extend the existing corruption lists. In "save parsing rejects invalid versions,
  counts and runtime domains" (:227-253) add `{"orgs=2", "orgs=-1"}`,
  `{"commanderidx=1", "commanderidx=9999"}` and `{"orgidx=0", "orgidx=9999"}`. In
  "shared restore validates references…" (:255-280) add:

```cpp
        [](auto& s) { s.state.orgs[0].side = 1; },            // an authored org fact changed
        [](auto& s) { s.state.orgs.pop_back(); },              // org table does not match the scenario
        [](auto& s) { s.state.units[0].orgIdx = 1; },          // unit moved to another org
        [](auto& s) { s.state.leaders[0].rankId = 1009; },     // an authored leader fact changed
```

- [ ] **Step 2: Red.** Build. Expected: compile errors for `LeaderRecord::outOfAction`,
  `OrgRecord::u18`, `UnitRecord::attachedOrgId`, `ScenarioSet::branches`/`ranks`,
  `BattleState::orgs`, `OrgState`, `BattleUnit::orgIdx`, `LeaderState::branchId`…
  Add the declarations from Step 3 with `buildBattleState` not yet filling `orgs`
  and the save writer not yet writing them; rebuild; run `[stage15][leader-data]`
  and `[stage15][save]`. Expected failures: `st.orgs.size() == 2` (0),
  `text.find("orgs=2\n")`, and the restore corruptions not throwing.

- [ ] **Step 3: Gamedata fields.** In `roster.h`:

  `UnitRecord`, after `origMen` (:56):

```cpp
    // field 22: attachedOrgId, an .ORG id or 99999 (udt.md). 00408b70 sets that
    // org's +0xd0 "has a unit" index from it as well as from field 1 (408c1b), which
    // the leader chain's tiers 3/4 test.
    int attachedOrgId = 99999;
```

  `LeaderRecord`, after `rankId` (:70) and after `u8` (:104) respectively:

```cpp
    // field 3 -> +0x54 (00407040 jump table, f3 case 0040719a): side, 0 Confederate,
    // 1 Union. Equals the side of every unit and pool that names the leader
    // (stage15-evidence/plan-c/ldr_side_survey_output.txt).
    int side = 0;
```

```cpp
    // field 10 -> +0x78 (f10 case 0040720b): live health (combat.md "Stage 15 T1
    // pins" Q10). 99 in 412,890 of 413,027 corpus rows; no row holds 100. The
    // default only serves hand-built fixtures.
    int health = 99;
    // field 14 -> +0x90 (f14 case 00407243): out-of-action flag. The loader keeps
    // 0 and 1 and stores 0 for any other value (407284..40728f). 00462cf0 sets it
    // when a leader is replaced; the leader chain's tier 5 skips a set flag (Q9).
    bool outOfAction = false;
```

  `OrgRecord`, after `brigadeOrgId` (:152):

```cpp
    // field 18 -> +0xa8: a second leader slot (org.md). 00408b70 joins it against
    // leader ids exactly like field 5 and marks the leader referenced (408d60..408d80);
    // nothing in the leader chain writes it. 99999 = none.
    int u18 = 99999;
```

  `roster.cpp`: in `parseUnits` add `u.attachedOrgId = fieldInt(t, r, 22);` after
  `u.origMen` (:68); in `parseLeaders` add `l.side = fieldInt(t, r, 3);` after
  `l.unitName` (:90), and `l.health = fieldInt(t, r, 10);` and
  `l.outOfAction = fieldInt(t, r, 14) == 1;` after `l.u8` (:95); in `parseOrgs` add
  `o.u18 = fieldInt(t, r, 18);` after `o.brigadeOrgId` (:124).

  `game_set.h`: add `#include "gamedata/branch_rank.h"`. In `Roster` add after
  `leaderIndexById` (:87):

```cpp
    // .ORG/.UDT org id -> index (the same join as orgIndex), for .UDT field 22.
    int orgIndexById(int orgId) const;
    // UNITTYPE.TXT "Branch" (+0x44) for a unit-type id; -1 when the id or the column
    // does not resolve. The leader chain reads an org's branch through its .ORG f3.
    int branchIdOfUnitType(int unitTypeId) const;
```

  and the private member `std::unordered_map<int, int> unitTypeIdToBranchId_;`. In
  `ScenarioSet` add after `labels` (:150):

```cpp
    // SPREAD/BRANCH.TXT and SPREAD/RANK.TXT (004a0de0 loads both unconditionally).
    // buildBattleState copies the rank bands the leader chain needs into each org.
    BranchTable branches;
    RankTable ranks;
```

  `game_set.cpp`: add after `leaderIndexById` (:85):

```cpp
int Roster::orgIndexById(int orgId) const { return lookup(orgIdToIndex_, orgId); }
int Roster::branchIdOfUnitType(int unitTypeId) const { return lookup(unitTypeIdToBranchId_, unitTypeId); }
```

  In `resolveRoster` after `r.unitTypeIdToIndex_ = …` (:94):

```cpp
    if (const int branchCol = findColumn(unitTypes, "Branch"); branchCol >= 0)
        for (const auto& [typeId, row] : r.unitTypeIdToIndex_)
            r.unitTypeIdToBranchId_.emplace(typeId, cellIntAt(unitTypes, row, branchCol, -1));
```

  In `loadScenarioSet` after `const SpreadTable weapons = …` (:196):

```cpp
    set.branches = loadBranchTable(paths.spreadDir() / "BRANCH.TXT");
    set.ranks = loadRankTable(paths.spreadDir() / "RANK.TXT");
```

- [ ] **Step 4: Rules state.** In `battle_state.h`:

  `BattleUnit`, after `unitTypeIdx` (:48):

```cpp
    // roster +0x08: index into BattleState::orgs of this unit's .UDT f1 org (00408b70
    // unit pass). 00462e60 replaces the leader of THIS org (462e67..462e86). -1 when
    // the org does not resolve.
    int orgIdx = -1;
```

  `LeaderState` (:108-118) becomes (the `health = 100` default and the derived
  `side` stay until T8c):

```cpp
// One entry per leader, in .LDR order; a mint (00462f90) appends. Offsets are in
// g_LeaderTable records (stride 0xa0; combat.md "Stage 15 T1 pins" Q9/Q10).
struct LeaderState {
    int health = 100;          // +0x78; initial value 100 is a port assumption until T8c
    bool assigned = false;
    int side = 0;              // derived from commanding units/org pools
    int u6 = 0;                // .LDR influence cluster -> +0x68
    int u7 = 0;                // -> +0x6c: damage probability/rest cap
    int u8 = 0;                // -> +0x70: break-point input
    int branchId = 0;          // +0x58, .LDR f4
    int rankId = 99999;        // +0x60, .LDR f5; 99999 never wins a rank compare
    int rankIdx = -1;          // +0x64, RANK.TXT row (00408b70 408eb2..408ec7); -1 unresolved
    bool outOfAction = false;  // +0x90, .LDR f14; set by 00462cf0
    bool operator==(const LeaderState&) const = default;
};

// One entry per .ORG row, in file order (g_OrgTable, stride 0xe8). 00463600 writes
// commanderIdx (463630) and 004637e0 clears pool slots; every other field is a
// load-time fact buildBattleState copies once, so the leader chain needs no SPREAD
// table at resolve time. Leader indices are into BattleState::leaders; -1 is the
// original's 99999.
struct OrgState {
    int id = 0;                                    // +0x00, .ORG f0
    int side = 0;                                  // +0x84, .ORG f12
    int level = 0;                                 // +0xd4, .ORG f20: 0 corps .. 3 regiment
    std::array<int, 3> ancestorIds{99999, 99999, 99999};  // +0x90/+0x98/+0xa0, .ORG f15-17
    int branchId = -1;                             // UNITTYPE +0x44 of .ORG f3 (+0x58)
    bool hasUnit = false;                          // 0 <= +0xd0 < g_NumUnits (408c05/408c1b)
    int u18LeaderIdx = -1;                         // +0xac, .ORG f18 resolved (408d68)
    // This org's branch row at its own level, indexed by side: BRANCH +0xec / +0x16c
    // [side*4 + level] as RANK indices (004a11e0). Tiers 3/4 read the casualty org's
    // band at the candidate's side (both require equal levels); tier 5 its own side.
    std::array<int, 2> bandMaxRankIdx{-1, -1};
    std::array<int, 2> bandMinRankIdx{-1, -1};
    int mintRankId = 99999;                        // BRANCH +0x14c[side*4 + level] (00462ff3)
    int commanderIdx = -1;                         // +0x64/+0x68, mutable
    std::array<int, 4> poolIdx{-1, -1, -1, -1};    // +0xb0/+0xc0, mutable
    bool operator==(const OrgState&) const = default;
};
```

  `BattleState`: add `std::vector<OrgState> orgs;` after `std::vector<LeaderState> leaders;` (:157).

  In `battle_state.cpp` `makeBattleUnit` replace the block at :47-55 with:

```cpp
    // The unit's own org (roster +0x08). Its replacement-leader pool is copied
    // per unit until T9 reads the per-org pool in BattleState::orgs instead.
    bu.orgIdx = roster.orgIndex(u);
    if (bu.orgIdx >= 0) {
        for (int leaderId : roster.orgs[size_t(bu.orgIdx)].leaderPool) {
            const int idx = roster.leaderIndexById(leaderId);
            if (idx >= 0) bu.leaderPoolIdx.push_back(idx);
        }
    }
```

  Add to the anonymous namespace (after `makeBattleUnit`, before :59), with
  `#include "gamedata/branch_rank.h"` at the top:

```cpp
// The org facts the leader chain reads, copied once (00408b70 resolution, 004a11e0
// BRANCH/RANK indices). hasUnit marks orgs a roster unit names in .UDT f1 or f22.
std::vector<OrgState> makeOrgStates(const ScenarioSet& set) {
    const Roster& roster = set.roster;
    std::vector<bool> hasUnit(roster.orgs.size(), false);
    for (const UnitRecord& u : roster.units)
        for (const int orgIdx : {roster.orgIndex(u), roster.orgIndexById(u.attachedOrgId)})
            if (orgIdx >= 0) hasUnit[size_t(orgIdx)] = true;

    std::vector<OrgState> out;
    out.reserve(roster.orgs.size());
    for (size_t i = 0; i < roster.orgs.size(); ++i) {
        const OrgRecord& o = roster.orgs[i];
        OrgState s;
        s.id = o.id;
        s.side = o.side;
        s.level = o.orgLevel;
        s.ancestorIds = {o.corpsOrgId, o.divisionOrgId, o.brigadeOrgId};
        s.branchId = roster.branchIdOfUnitType(o.parentOrgId);  // f3 is the unit-type id (org.md)
        s.hasUnit = hasUnit[i];
        s.u18LeaderIdx = roster.leaderIndexById(o.u18);
        s.commanderIdx = roster.leaderIndexById(o.leaderId);
        for (size_t k = 0; k < s.poolIdx.size() && k < o.leaderPool.size(); ++k)
            s.poolIdx[k] = roster.leaderIndexById(o.leaderPool[k]);  // 99999 -> -1
        const int row = set.branches.indexOfId(s.branchId);
        const bool echelon = s.level >= 0 && s.level <= 3 && (s.side == 0 || s.side == 1);
        if (row >= 0 && echelon) {
            const BranchRow& b = set.branches.rows[size_t(row)];
            for (int side = 0; side < 2; ++side) {
                const size_t slot = size_t(branchEchelonSlot(side, s.level));
                s.bandMaxRankIdx[size_t(side)] = set.ranks.indexOfId(b.maxRankId[slot]);
                s.bandMinRankIdx[size_t(side)] = set.ranks.indexOfId(b.minRankId[slot]);
            }
            s.mintRankId = b.minRankId[size_t(branchEchelonSlot(s.side, s.level))];
        }
        out.push_back(s);
    }
    return out;
}
```

  In `buildBattleState` replace the leader-copy loop (:177-182) with:

```cpp
    // Copy the static .LDR columns the combat rules and the leader chain read.
    for (size_t i = 0; i < set.roster.leaders.size(); ++i) {
        const LeaderRecord& l = set.roster.leaders[i];
        LeaderState& s = st.leaders[i];
        s.u6 = l.u6;
        s.u7 = l.u7;
        s.u8 = l.u8;
        s.branchId = l.branchId;
        s.rankId = l.rankId;
        s.rankIdx = set.ranks.indexOfId(l.rankId);
        s.outOfAction = l.outOfAction;
    }
    st.orgs = makeOrgStates(set);
```

- [ ] **Step 5: SPREAD fixture writers.** `loadScenarioSet` now requires both files,
  as the original does (`004a0de0` reports "File not found" otherwise). Add to
  `engine/tests/battle_screen_test_util.h` beside `kTurnTimeText`:

```cpp
// SPREAD/BRANCH.TXT and RANK.TXT as shipped (docs/formats/branch-rank.md).
inline const std::string kRankText =
    "Rank ID\tName\r\n1001\tAdmiral\r\n1002\tCommodore\r\n1003\tCommander\r\n1004\tNavy Captain\r\n"
    "1005\tGeneral\r\n1006\tLieutenant Gen\r\n1007\tMajor General\r\n1008\tBrigadier Gen\r\n"
    "1009\tColonel\r\n1010\tLieut. Colonel\r\n1011\tMajor\r\n1012\tCaptain\r\n1013\tLieutenant\r\n";
inline const std::string kBranchText =
    "Branch ID\tName\tsuffix 1\tsuffix 2\tsuffix 3\tsuffix 4\tUnion Corps max rank\tConf Corps max rank\t"
    "Union Corps target rank\tConf Corps target rank\tUnion Corps min rank\tConf Corps min rank\t"
    "Union Div max rank\tConf Div max rank\tUnion Div target rank\tConf Div target rank\tUnion Div min rank\t"
    "Conf Div min rank\tUnion Brig max rank\tConf Brig max rank\tUnion Brig target rank\tConf Brig target rank\t"
    "Union Brig min rank\tConf Brig min rank\tUnion Reg max rank\tConf Reg max rank\tUnion Reg target rank\t"
    "Conf Reg target rank\tUnion Reg min rank\tConf Reg min rank\r\n"
    "1001\tInfantry\tCorps\tDiv\tBde\tReg\t1005\t1005\t1007\t1006\t1008\t1007\t1007\t1006\t1008\t1007\t1009\t1008\t"
    "1008\t1007\t1009\t1008\t1010\t1009\t1009\t1008\t1010\t1009\t1013\t1013\r\n"
    "1002\tCavalry\tCorps\tCavDiv\tCavBde\tCav\t1005\t1005\t1007\t1006\t1008\t1007\t1007\t1006\t1008\t1007\t1009\t"
    "1008\t1008\t1007\t1009\t1008\t1010\t1009\t1009\t1008\t1010\t1009\t1013\t1013\r\n"
    "1003\tArtillery\tCorps\tReserve\tBn\tBtry\t1005\t1005\t1008\t1007\t1010\t1009\t1008\t1008\t1010\t1009\t1012\t"
    "1011\t1010\t1009\t1012\t1011\t1013\t1012\t1011\t1010\t1013\t1012\t1013\t1013\r\n"
    "1004\tNaval\tFlotilla\tSquadron\tBoat\tBoat\t1001\t1001\t1001\t1001\t1002\t1002\t1001\t1001\t1002\t1002\t1003\t"
    "1003\t1002\t1002\t1003\t1003\t1004\t1004\t1003\t1003\t1004\t1004\t1004\t1004\r\n";
```

  Then every test that writes a SPREAD directory for `loadScenarioSet` also writes
  `BRANCH.TXT` and `RANK.TXT` from these constants (two lines each, beside its
  `WEAPON.TXT` write): `battle_screen_test_util.h:127` (`Harness`),
  `battle_screen_test.cpp:977`, `menu_flow_e2e_test.cpp:279`,
  `ai_turn_test.cpp:132`, `ai_battle_e2e_test.cpp:120`, and
  `roster_resolve_test.cpp:129`. That last file has its own `writeFile` and does
  not include `battle_screen_test_util.h`; add these two lines after its
  `WEAPON.TXT` write (a header-less one-row BRANCH file: the `atoi` gate needs no
  header, and the row has the required 30 cells):

```cpp
    writeFile(root / "SPREAD" / "RANK.TXT", "Rank ID\tName\r\n1001\tAdmiral\r\n");
    writeFile(root / "SPREAD" / "BRANCH.TXT",
              "1001\tInfantry\tCorps\tDiv\tBde\tReg" + [] { std::string s; for (int i = 0; i < 24; ++i) s += "\t1005"; return s; }() + "\r\n");
```

  Re-run
  `grep -rn '"SPREAD" / "WEAPON.TXT"' engine/tests` and confirm every hit has the
  two new writes beside it.

- [ ] **Step 6: Save format (S9-2, S9-1).** The six S9-2 points:
  (1) structs — Step 4; (2) writer and (3) parser — below; (4) fixture at
  non-default values — Step 1 (`commanderidx=1`, cleared pool, `outofaction`
  flipped, `rankid`/`rankidx`/`branchid` from the extended scenario);
  (5) equality — `SaveGame::operator==` and `BattleState::operator==` are defaulted
  and `OrgState`/`LeaderState`/`BattleUnit` declare defaulted `operator==`, so the
  new members are compared automatically (the `saveGamesEqual` helper the ledger
  names no longer exists; the fixpoint test uses `*parsed == sg`);
  (6) `BattleScreen::buildSaveGame()` (`battle_screen.cpp:127-138`) copies
  `model_.state` whole, so the new members are populated without an edit —
  reviewers confirm by reading it.

  **Version and compatibility (DRAFTING DECISION 3).** The format stays
  **version 1**. Every addition is a new key or section, which `sav.md:44-47` and
  the Stage 9 `historystat` / Stage 10 `moralepool` precedents keep at version 1.
  A version-1 file written before Stage 15 has no `[org N]` sections; it parses
  to an empty `orgs` and `orgIdx == -1`, and `restoreBattle` seeds the org table,
  every unit's `orgIdx` and the leaders' chain fields from the scenario. That is
  exact for those files: the port before Stage 15 never changed an org's commander
  or pool, a leader's rank, branch or `+0x90`, and a pre-Stage-15 save holding a
  minted leader could not be restored at all (`battle_restore.cpp:19`). Saved live
  values (health, u6/u7/u8, unit leader) are kept as saved.

  In `save_file.cpp`, replace the three hand-written section loops with one helper
  pair (S9-1), placed after `hasSection` (:96-98):

```cpp
// The numbered-section shape every repeated record uses: "[<prefix> <i>]".
template <typename T, typename WriteFn>
void writeNumberedSections(std::ostringstream& out, const std::string& prefix, const std::vector<T>& items,
                           WriteFn write) {
    for (size_t i = 0; i < items.size(); ++i) write(out, prefix + " " + std::to_string(i), items[i]);
}

template <typename T, typename ParseFn>
std::vector<T> parseNumberedSections(const IniDoc& root, const std::string& prefix, int count, ParseFn parse) {
    std::vector<T> out;
    out.reserve(static_cast<size_t>(std::max(count, 0)));
    for (int i = 0; i < count; ++i) out.push_back(parse(root.section(prefix + " " + std::to_string(i))));
    return out;
}

std::string csvJoinInts(const int* begin, const int* end) {
    return csvJoinInts(std::vector<int>(begin, end));
}

template <size_t N>
std::array<int, N> readIntArray(const IniDoc& sec, const char* key, std::array<int, N> fallback) {
    const std::vector<int> v = csvSplitInts(sec.optValue(key, ""));
    if (v.empty()) return fallback;
    if (v.size() != N) throw std::runtime_error(std::string(key) + ": expected " + std::to_string(N) + " values");
    std::array<int, N> out{};
    std::copy(v.begin(), v.end(), out.begin());
    return out;
}
```

  (`csvJoinInts(const std::vector<int>&)` already exists at :46-53; the pointer
  overload sits after it. Add `#include <array>`.)

  `writeUnit`: add `<< "orgidx=" << u.orgIdx << "\n"` after the `unittypeidx` line
  (:121). `parseUnit`: add `u.orgIdx = readInt(sec, "orgidx", u.orgIdx);` after
  `unitTypeIdx` (:150).

  `writeLeader` becomes:

```cpp
void writeLeader(std::ostringstream& out, const std::string& header, const LeaderState& l) {
    out << "\n[" << header << "]\n"
        << "health=" << l.health << "\n"
        << "assigned=" << boolStr(l.assigned) << "\n"
        << "side=" << l.side << "\n"
        << "u6=" << l.u6 << "\n"
        << "u7=" << l.u7 << "\n"
        << "u8=" << l.u8 << "\n"
        << "branchid=" << l.branchId << "\n"
        << "rankid=" << l.rankId << "\n"
        << "rankidx=" << l.rankIdx << "\n"
        << "outofaction=" << boolStr(l.outOfAction) << "\n";
}
```

  `parseLeader`: add after `u8` (:176):

```cpp
    l.branchId = readInt(sec, "branchid", l.branchId);
    l.rankId = readInt(sec, "rankid", l.rankId);
    l.rankIdx = readInt(sec, "rankidx", l.rankIdx);
    l.outOfAction = readBool(sec, "outofaction", l.outOfAction);
```

  New writer and parser after `parseLeader`:

```cpp
void writeOrg(std::ostringstream& out, const std::string& header, const OrgState& o) {
    out << "\n[" << header << "]\n"
        << "id=" << o.id << "\n"
        << "side=" << o.side << "\n"
        << "level=" << o.level << "\n"
        << "ancestorids=" << csvJoinInts(o.ancestorIds.data(), o.ancestorIds.data() + 3) << "\n"
        << "branchid=" << o.branchId << "\n"
        << "hasunit=" << boolStr(o.hasUnit) << "\n"
        << "u18leaderidx=" << o.u18LeaderIdx << "\n"
        << "bandmaxrankidx=" << csvJoinInts(o.bandMaxRankIdx.data(), o.bandMaxRankIdx.data() + 2) << "\n"
        << "bandminrankidx=" << csvJoinInts(o.bandMinRankIdx.data(), o.bandMinRankIdx.data() + 2) << "\n"
        << "mintrankid=" << o.mintRankId << "\n"
        << "commanderidx=" << o.commanderIdx << "\n"
        << "poolidx=" << csvJoinInts(o.poolIdx.data(), o.poolIdx.data() + 4) << "\n";
}

OrgState parseOrg(const IniDoc& sec) {
    OrgState o;
    o.id = readInt(sec, "id", o.id);
    o.side = readInt(sec, "side", o.side);
    o.level = readInt(sec, "level", o.level);
    o.ancestorIds = readIntArray(sec, "ancestorids", o.ancestorIds);
    o.branchId = readInt(sec, "branchid", o.branchId);
    o.hasUnit = readBool(sec, "hasunit", o.hasUnit);
    o.u18LeaderIdx = readInt(sec, "u18leaderidx", o.u18LeaderIdx);
    o.bandMaxRankIdx = readIntArray(sec, "bandmaxrankidx", o.bandMaxRankIdx);
    o.bandMinRankIdx = readIntArray(sec, "bandminrankidx", o.bandMinRankIdx);
    o.mintRankId = readInt(sec, "mintrankid", o.mintRankId);
    o.commanderIdx = readInt(sec, "commanderidx", o.commanderIdx);
    o.poolIdx = readIntArray(sec, "poolidx", o.poolIdx);
    return o;
}
```

  `writeAiPlan` (:220-229) uses the helper for its two loops:
  `writeNumberedSections(out, prefix + " order", plan.orders, writeAiOrder);` and
  `writeNumberedSections(out, prefix + " group", plan.groups, writeAiGroup);`;
  `parseAiPlan` (:231-243) likewise with `parseNumberedSections<AiOrder>(root, prefix + " order", orderCount, parseAiOrder)`
  and `parseNumberedSections<AiGroup>(root, prefix + " group", groupCount, parseAiGroup)`.

  `writeSaveText`: add `<< "orgs=" << save.state.orgs.size() << "\n"` after the
  `leaders=` line (:297), and replace the loops at :315-321 with:

```cpp
    writeNumberedSections(out, "unit", save.state.units, writeUnit);
    writeNumberedSections(out, "reinforcement", save.state.pendingReinforcements, writeUnit);
    writeNumberedSections(out, "leader", save.state.leaders, writeLeader);
    writeNumberedSections(out, "org", save.state.orgs, writeOrg);
```

  `parseSaveText`: add `const int orgCount = readCount(root, sessionSec, "orgs");`
  after `leaderCount` (:389), and replace :420-430 with:

```cpp
        save.state.units = parseNumberedSections<BattleUnit>(root, "unit", unitCount, parseUnit);
        save.state.pendingReinforcements =
            parseNumberedSections<BattleUnit>(root, "reinforcement", reinforcementCount, parseUnit);
        save.state.leaders = parseNumberedSections<LeaderState>(root, "leader", leaderCount, parseLeader);
        save.state.orgs = parseNumberedSections<OrgState>(root, "org", orgCount, parseOrg);
```

  `validateSaveState`: inside the unit loop (:266-273) add
  `require(unit.orgIdx >= -1 && (unit.orgIdx == -1 || size_t(unit.orgIdx) < state.orgs.size()), "unit references an absent org");`
  and after the leader-side loop (:275):

```cpp
    auto leaderRef = [&](int idx) { return idx == -1 || (idx >= 0 && size_t(idx) < state.leaders.size()); };
    for (const auto& org : state.orgs) {
        require(side(org.side) && org.level >= 0 && org.level <= 3, "invalid org side or level");
        require(leaderRef(org.commanderIdx) && leaderRef(org.u18LeaderIdx) &&
                    std::all_of(org.poolIdx.begin(), org.poolIdx.end(), leaderRef),
                "org references an absent leader");
    }
```

  `save_file.h:13-14` comment becomes: "Port-native INI format; not an original
  .SAV/.SAF importer. Additive keys and sections keep this version; restoreBattle
  seeds sections a version-1 file predates (docs/formats/sav.md)."

  `battle_restore.cpp`: add to its anonymous namespace (create one above
  `restoreBattle`):

```cpp
namespace {

// The org and leader facts buildBattleState derives from the scenario; a save must
// carry the same values (the mutable commander, pool, health and +0x90 may differ).
bool sameOrgFacts(const OrgState& a, const OrgState& b) {
    return a.id == b.id && a.side == b.side && a.level == b.level && a.ancestorIds == b.ancestorIds &&
           a.branchId == b.branchId && a.hasUnit == b.hasUnit && a.u18LeaderIdx == b.u18LeaderIdx &&
           a.bandMaxRankIdx == b.bandMaxRankIdx && a.bandMinRankIdx == b.bandMinRankIdx &&
           a.mintRankId == b.mintRankId;
}
bool sameLeaderFacts(const LeaderState& a, const LeaderState& b) {
    return a.side == b.side && a.branchId == b.branchId && a.rankId == b.rankId && a.rankIdx == b.rankIdx;
}

// Unit roster index -> the org buildBattleState resolved for it.
std::vector<int> authoredOrgByRoster(const BattleState& authored, size_t rosterUnits) {
    std::vector<int> out(rosterUnits, -1);
    for (const auto* units : {&authored.units, &authored.pendingReinforcements})
        for (const auto& u : *units)
            if (u.rosterIndex >= 0 && size_t(u.rosterIndex) < out.size()) out[size_t(u.rosterIndex)] = u.orgIdx;
    return out;
}

// A version-1 save written before Stage 15 has no org table (docs/formats/sav.md):
// take the scenario's, which the port then never changed.
void seedPreStage15LeaderChain(BattleState& state, const BattleState& authored, const std::vector<int>& orgOf) {
    state.orgs = authored.orgs;
    for (auto* units : {&state.units, &state.pendingReinforcements})
        for (auto& u : *units) u.orgIdx = orgOf[size_t(u.rosterIndex)];
    for (size_t i = 0; i < authored.leaders.size(); ++i) {
        state.leaders[i].side = authored.leaders[i].side;
        state.leaders[i].branchId = authored.leaders[i].branchId;
        state.leaders[i].rankId = authored.leaders[i].rankId;
        state.leaders[i].rankIdx = authored.leaders[i].rankIdx;
        state.leaders[i].outOfAction = authored.leaders[i].outOfAction;
    }
}

}  // namespace
```

  In `restoreBattle` replace :17-19 with:

```cpp
    BattleState state = save.state;
    require(state.firstPlayer == scenario.info.firstPlayer, "save does not match the scenario's opening side");
    // 00462f90 appends minted leaders after the .LDR rows.
    require(state.leaders.size() >= scenario.roster.leaders.size(), "save leader table does not match the scenario");
```

  Lines :20-57 are unchanged (they read `state`). After the roster-membership loop
  (:49-53) and before the `vpOwner` loop (:54) insert:

```cpp
    const BattleState authored = buildBattleState(scenario);
    const std::vector<int> orgOf = authoredOrgByRoster(authored, scenario.roster.units.size());
    if (state.orgs.empty() && !authored.orgs.empty()) {
        require(state.leaders.size() == authored.leaders.size(), "save leader table does not match the scenario");
        seedPreStage15LeaderChain(state, authored, orgOf);
    }
    require(state.orgs.size() == authored.orgs.size(), "save org table does not match the scenario");
    for (size_t i = 0; i < state.orgs.size(); ++i)
        require(sameOrgFacts(state.orgs[i], authored.orgs[i]), "save org does not match the scenario");
    for (size_t i = 0; i < authored.leaders.size(); ++i)
        require(sameLeaderFacts(state.leaders[i], authored.leaders[i]), "save leader does not match the scenario");
    for (const auto* units : {&state.units, &state.pendingReinforcements})
        for (const auto& unit : *units)
            require(unit.orgIdx == orgOf[size_t(unit.rosterIndex)], "save unit org does not match the scenario");
```

  `BattleModel model(std::move(scenario), state);` (:84) is unchanged and now takes
  the seeded copy. Add `#include "rules/battle_state.h"` if not already pulled in
  through `battle_restore.h`.

  In `docs/formats/sav.md` "Native port saves": add `[org N]` to the section list
  (:39-40) and append: "Stage 15 adds `[org N]` sections (`orgs=` in `[session]`),
  `orgidx=` per unit and `branchid=`/`rankid=`/`rankidx=`/`outofaction=` per leader,
  all version 1. A version-1 file without org sections predates Stage 15; the
  restore boundary seeds those values from the scenario, which the port never
  changed before Stage 15. Leaders past the scenario's `.LDR` rows are minted
  replacements."

- [ ] **Step 7: Green.** Run `[stage15][leader-data]`, `[stage15][save]`, the
  `[corpus]` filter and the shared gates. Expected: T8a tip count + 7 test cases
  (**1423** from 1416; 4 in `battle_state_test.cpp`, 3 in `save_file_test.cpp`); every pre-existing
  test still passes with no assertion edits other than the fixture writers and the
  save-fixture extension above. The seven grinds are **byte-identical** to the T8a
  tip: no rule reads a new field yet.

- [ ] **Step 8: Mutations.** `bandMaxRankIdx` filled from `minRankId` → "buildBattleState
  snapshots the org table…"; `hasUnit` ignores `attachedOrgId` → "an org named only
  by a unit's attached-org field…"; `writeOrg` omits `poolidx` → "org table … round-trip";
  `restoreBattle` skips `sameOrgFacts` → restore corruption `orgs[0].side = 1`;
  seeding skipped → "a pre-Stage-15 save is seeded…"; the `>=` leader-count check
  reverted to `==` → "a save holding a minted leader restores".

- [ ] **Step 9: Commit.**

```sh
git add -- engine/src/gamedata/roster.h engine/src/gamedata/roster.cpp engine/src/gamedata/game_set.h engine/src/gamedata/game_set.cpp engine/src/rules/battle_state.h engine/src/rules/battle_state.cpp engine/src/shell/save_file.h engine/src/shell/save_file.cpp engine/src/shell/battle_restore.cpp engine/tests/battle_state_test.cpp engine/tests/save_file_test.cpp engine/tests/battle_screen_test_util.h engine/tests/battle_screen_test.cpp engine/tests/menu_flow_e2e_test.cpp engine/tests/ai_turn_test.cpp engine/tests/ai_battle_e2e_test.cpp engine/tests/roster_resolve_test.cpp docs/formats/ldr.md docs/formats/org.md docs/formats/udt.md docs/formats/sav.md
git commit -m 'feat(rules): org table and leader chain fields in battle state and saves' -m 'Co-Authored-By: <implementer model> <noreply@anthropic.com>'
```

  The format-doc edits in this commit: `ldr.md` rows f3 (`side`, pinned by the
  `00407040` jump table `+0x54`, read by tier 5 and written by the mint), f10
  (`health`, Q10), f14 (`outOfAction`, `+0x90`, loader clamp `407284..40728f`,
  written by `00462cf0`, read by tier 5), the status line (9 of 19 fields); `org.md`
  row 18 (port name `u18`, now typed, still "role open" beyond the resolver's
  marking); `udt.md` :91 (`attachedOrgId` promoted to a typed column).

### T8c — Leader health and side from `.LDR`

- [ ] **Step 1: Write the failing tests.** Append to `engine/tests/battle_state_test.cpp`:

```cpp
TEST_CASE("leader health and side come from .LDR fields 10 and 3 [RE 00407040 +0x78/+0x54]",
          "[stage15][leader-data]") {
    LeaderRecord commander;
    commander.id = 5000;
    commander.health = 59;  // a scenario-authored wound
    commander.side = 0;
    LeaderRecord unionReserve;
    unionReserve.id = 5001;
    unionReserve.health = 99;
    unionReserve.side = 1;  // named by nothing: the old derivation left it at 0
    UnitRecord u = cwg2::rules_test::makeUnit(1, 0, 101, 0, 9001);
    u.leaderId = 5000;
    ScenarioSet set;
    set.roster = resolveRoster({u}, {commander, unionReserve}, {}, cwg2::rules_test::idOnlyTable(),
                               cwg2::rules_test::idOnlyTable());
    const BattleState st = buildBattleState(set);
    REQUIRE(st.leaders.size() == 2);
    CHECK(st.leaders[0].health == 59);
    CHECK(st.leaders[1].health == 99);
    CHECK(st.leaders[0].side == 0);
    CHECK(st.leaders[1].side == 1);
}

TEST_CASE("corpus: every leader's starting health is its .LDR field 10 (HARDEE1, WASH2) [RE combat.md Q10]",
          "[stage15][leader-data][corpus]") {
    const std::filesystem::path root = cwg2::test::corpusDataRoot();
    if (!std::filesystem::exists(root / "CWG2DATA")) SKIP("game data not present");
    const GameDataPaths paths{root / "CWG2DATA"};
    for (const char* stem : {"HARDEE1", "WASH2"}) {
        INFO(stem);
        const ScenarioSet set = loadScenarioSet(paths, paths.scenarioDir() / (std::string(stem) + ".NSC"));
        const BattleState st = buildBattleState(set);
        REQUIRE(st.leaders.size() == set.roster.leaders.size());
        int not99 = 0;
        for (size_t i = 0; i < st.leaders.size(); ++i) {
            CHECK(st.leaders[i].health == std::stoi(set.roster.leaders[i].raw.at(10)));
            CHECK(st.leaders[i].side == std::stoi(set.roster.leaders[i].raw.at(3)));
            not99 += st.leaders[i].health != 99 ? 1 : 0;
        }
        CHECK(not99 == 1);  // HARDEE1 one leader at 80, WASH2 one at 59
    }
}
```

- [ ] **Step 2: Red.** Expected failures: `st.leaders[0].health == 59` (100) and
  `st.leaders[1].side == 1` (0); the corpus case fails on health (100 ≠ 99).

- [ ] **Step 3: Implement.** In `battle_state.h` `LeaderState` change the first
  three members to:

```cpp
    int health = 99;           // +0x78, live health = .LDR f10 (Q10); 99 matches the corpus and the mint
    bool assigned = false;
    int side = 0;              // +0x54, .LDR f3
```

  and the struct comment's last sentence to "buildBattleState copies every static
  `.LDR` column below; `health` and `outOfAction` then change in play." In
  `battle_state.cpp` `buildBattleState`, add to the leader-copy loop:
  `s.health = l.health;` and `s.side = l.side;`. In the `stampLeaders` lambda
  (:212-221) delete the two side writes (`st.leaders[…].side = bu.side;` at :216
  and the pool loop :218-219), keep the `assigned` write, and replace its comment
  (:205-211) with: "Mark the leaders a unit names as ASSIGNED, the flag the Stage 11
  replacement chain tests (rules/leader_replacement.cpp until T9 replaces it). Side
  comes from `.LDR` f3 above."

  `combat_invariants.h:204-205` and `:326-327`: change `CHECK(l.health <= 100)` to
  `CHECK(l.health <= 99)` with the comment
  `// [RE combat.md Q10] .LDR f10 never exceeds 99 and the mint writes 99; health only drops`.
  `combat_morale_test.cpp:1687` and `:1723`: change "(100)" / "(default 100)" to
  "(99, .LDR f10)" — comments only; the u6 = 40 values stay far from 99.

- [ ] **Step 4: Expected test fallout.** Every hand-built `LeaderRecord` now starts
  at 99 instead of 100. A leader roll gives a different band or kill/wound split
  only when the damage roll is exactly 39 (61 → no effect vs 60 → mortal) or 99
  (1 → wounded vs 0 → killed). The drafting search found no `FixedRng` test that
  drives a leader hit with those values (`FixedRng(39)`/`FixedRng(99)` appear only
  in `orders_test.cpp` rest tests, which roll no leader casualty; the replacement
  tests preset `health = 30` and roll damage 0). `ScriptedRng` sequences and
  seeded `StdRng` fixtures were not ruled out statically; the full-suite run
  settles them. Corpus-data tests already loaded 99-health
  leaders as 100 and now load 99: `corpus_battle_test.cpp`, `attack_grind_test.cpp`,
  `ai_battle_e2e_test.cpp`, `ai_turn_test.cpp`, `stage13_corpus_test.cpp`,
  `charge_test.cpp` (corpus cases). Any of these that fails must be explained by
  that rule (a hit with damage 39 or 99, or HARDEE1's 80 / WASH2's 59 leader) and
  its literal updated with that explanation; never weaken an assertion. Record the
  explanation per failure in the evidence index.

- [ ] **Step 5: Green and gates.** Full gates; expected count T8b tip + 2 (**1425**).

- [ ] **Step 6: Mutations.** health copied as 100 again (`s.health = 100`) → both
  new tests; side derived again (restore the two stamp writes, drop `s.side = l.side`)
  → "leader health and side…" (`side == 1`); invariant bound back to 100 → no test
  needs to fail (record it as an equivalent-for-tests bound, the stronger bound is
  documentation).

- [ ] **Step 7: Grinds.** Expected deltas, and how to attribute them:
  - The health change alters a grind only where a leader casualty lands. Draw
    count does not change (draws 1 and 2 happen as before), so the RNG stream does
    not shift. A delta appears where (a) the damage roll is exactly 39 or 99 for a
    99-health leader, or (b) HARDEE1's 80-health or WASH2's 59-health leader takes
    a hit, or (c) the old chain's Tier A/B `health > 60` candidate test meets WASH2's
    59 leader. After the first changed replacement the new leader's u6/u7/u8 change
    morale, break point and rest caps, so later lines diverge.
  - The side change alters only the old Tier B "any same-side leader" scan, for
    leaders named by nothing (BULL1 has 4): a Union replacement can now pick an
    unreferenced Union leader that previously read side 0.
  - Attribution: for each first-differing line, re-run that grind on two scratch
    builds (never committed): `s.health = 100` restored, and side derivation
    restored. The delta must vanish on exactly one of them. Record which.
  - BULL1 unit 1000 seed 1 and HARDEE1 unit 2021 seed 1 print per-attack lines; the
    AI grinds' combat logs print ATK lines. Both are compared with `diff -u`.

- [ ] **Step 8: Commit.**

```sh
git add -- engine/src/rules/battle_state.h engine/src/rules/battle_state.cpp engine/tests/battle_state_test.cpp engine/tests/combat_invariants.h engine/tests/combat_morale_test.cpp
git commit -m 'fix(rules): start leaders at their .LDR health and side' -m 'Co-Authored-By: <implementer model> <noreply@anthropic.com>'
```

  (Stage any corpus test whose literal changed under Step 4 by its explicit path.)

**T8 size check:** `wc -l engine/src/shell/save_file.cpp engine/src/shell/battle_restore.cpp engine/src/rules/battle_state.{h,cpp} engine/src/gamedata/roster.{h,cpp}` before and after; `save_file.cpp` must not grow by more than the org writer/parser plus the helper (the S9-1 fold removes three loops and the AI pair's two). `combat.cpp` is not touched by T8.

**T8 review focus:** spec reviewer checks every offset/address comment against F1–F3
and Q9/Q10; quality reviewer checks the S9-1 helper is used by all six loops, S7-6
sites untouched, no new `roster.units[rosterIndex]` join (the restore uses
`authoredOrgByRoster`, not the roster), and that `buildSaveGame` needed no edit.

## Task 9: Lane C chain (#27) — `leader_replacement.cpp`, six live tiers, apply, mint

**Dispatch gate:** T8 approved and integrated. Worktree
`/Users/aaymeloglu/git/cwg2/.claude/worktrees/stage15-t9`, branched from the
integrated tip. Three commits: **T9a** behaviour-neutral move (ledger S11-4),
**T9b** the live chain, **T9c** removal of the two superseded fields.

**What the original does (cite in code comments; every row is Q9 unless noted):**

- Trigger: `00462b80` draws `rand()%100` (`462c29`) and, on a hit, `rand()%130`
  (`462c49`), floors health at 0, then calls `00462cf0`; non-zero ⇒
  `00462e60(-1, unit)` (`462ccc`, `462cd9`). The port's `rollLeaderCasualty`
  already matches the formula and both draws.
- `00462cf0` on live health `h`: 1..40 → modal `0x78`, `+0x94 = 1`, `+0x90 = 1`,
  replace; 0 → modal `0x78`, `+0x94 = 1`, replace (no `+0x90`); 41..60 → Yes/No
  modal `0x67`, `+0x94 = 1`, and on Yes `+0x90 = 1` and replace; > 60 → nothing.
  The AI answers `0x67` with Yes (`00477660:23-24`, D). **The `0x67` notice is
  not ported:** the port presents leader casualties after the attack
  (`presentAttackResult`, `battle_screen.cpp:981-996`, strings 14/15), not at the
  point `00462cf0` runs mid-resolution, so the port keeps the AI's answer for both
  seats, as Stage 11 did. The `+0x90` write is ported (tier 5 reads it); `+0x94`
  has no reader in the chain and is not modelled (DRAFTING DECISION 6). T10 drafts
  the follow-up issue for the prompt (coordinator ruling).
- `00462e60(orgArg, unit)`: org = the unit's `+0x08` org when `0 <= unit <
  g_NumUnits`, else `orgArg` (`462e67..462e86`). Tiers in order, first hit wins:
  1 `004636b0` → `004637e0` → `00463600`; 2 `004634e0` → refill
  `00462e60(leader[L]+0x88, -1)` → `00463600` (no `004637e0`); 3 `00463390` and
  4 `004632a0` → `004637e0` → `00463600`; 5 `004631d0` → `00463600`; 6
  `00462f90` → `00463600`.
- Tier predicates, the band rule, `004637e0`, `00463600` and the mint record: Q9's
  "Tier predicates" and "Apply" paragraphs, quoted per function below.
- RNG: no draw in `00462cf0` or tiers 1–5; one `rand()%20` per mint (`463084`), at
  the mint's position, so a tier-2 refill that mints draws inside the recursion
  before the outer apply.

**Port model of `00408b70` (F3).** `00463600` and the mint re-run the resolver,
which rewrites `+0x80` (referenced) and `+0x84`/`+0x88` (the leader's org) from
the org table. The port stores neither. It derives both on demand from
`BattleState` (`leaderOrgIdx`, `referencedLeaders` below), which is exact for
every read the chain makes: each read of `+0x88` (tier 2's exclusion, the refill
target, `004637e0`'s org) is for a leader that some org names, and for a named
leader the resolver's value is "the last naming org in index order"
(DRAFTING DECISION 4). The referenced flag counts units in `state.units` and
`state.pendingReinforcements`; units the port drops at load (off-board,
`arrivalTurn == 0`) are not counted (DRAFTING DECISION 5).

**Files:**
- Create `engine/src/rules/leader_replacement.h`, `engine/src/rules/leader_replacement.cpp`,
  `engine/tests/leader_replacement_test.cpp`.
- Modify `engine/CMakeLists.txt` (`cwg2_rules` :38, `cwg2_tests` :104),
  `engine/src/rules/combat.h` (includes :11-15; declarations :685-733; comments
  :850-853, :876-888), `engine/src/rules/combat.cpp` (leader block :1140-1273;
  `applyCasualtySeverity` :979-1034 stays), `engine/src/rules/orders.cpp`
  (comment :263-266), `engine/src/shell/screens/battle_hud.cpp` (comments
  :885-888, :1032-1033 only), `engine/src/rules/battle_state.{h,cpp}`,
  `engine/src/shell/save_file.cpp`, `engine/src/shell/battle_restore.cpp` (T9c).
- Tests rewritten: `combat_severity_test.cpp` (:442-626), `combat_harness_test.cpp`
  (:372-441), `save_file_test.cpp` (:92, :181, :262 in T9c).

**Ledger:** S11-4 (combat.cpp shrinks), S14-6 (note only), S9-2 (T9c removal),
S7-6 (T9c edits `battle_restore.cpp:41-42`, outside :27-31), S11-1/S8-7 (not touched).

### T9a — Behaviour-neutral move to `rules/leader_replacement.{h,cpp}`

- [ ] **Step 1: Create `engine/src/rules/leader_replacement.h`** containing, moved
  verbatim from `combat.h` with their comments: the `LeaderHealthBand` comment and
  enum and `leaderHealthBand` (:685-696), the `selectAndReplaceLeader` comment and
  declaration (:698-708), and the `rollLeaderCasualty` comment, `LeaderCasualtyOutcome`
  and declaration (:710-733). Header frame:

```cpp
#pragma once

#include "gamedata/spread.h"
#include "rules/battle_state.h"
#include "rules/rng.h"

namespace cwg2 {

// Leader casualty and replacement (00462b80 / 00462cf0 / 00462e60 family,
// re/notes/combat.md "Stage 15 T1 pins" Q9). Split out of combat.cpp (ledger S11-4).
// This header never includes combat.h; combat.h includes it.

// ... the three moved declaration blocks, unchanged ...

}  // namespace cwg2
```

- [ ] **Step 2: Create `engine/src/rules/leader_replacement.cpp`** with the bodies moved
  verbatim from `combat.cpp:1140-1273` (`leaderHealthBand`, the anonymous
  namespace with `leaderEligible`/`assignLeader`, `selectAndReplaceLeader`,
  `rollLeaderCasualty`):

```cpp
#include "rules/leader_replacement.h"

#include <algorithm>
#include <cmath>

#include "gamedata/roster.h"  // organizationStrength
#include "rules/combat.h"     // unitClassOf (ledger S14-6)

namespace cwg2 {

// ... moved bodies, unchanged ...

}  // namespace cwg2
```

  Delete those lines from `combat.cpp` and the moved declarations from `combat.h`;
  add `#include "rules/leader_replacement.h"` to `combat.h` after
  `#include "rules/indirect_fire.h"` (:12) so every existing caller and test
  compiles unchanged. Add `src/rules/leader_replacement.cpp` to
  `add_library(cwg2_rules …)` (`engine/CMakeLists.txt:38`).

- [ ] **Step 3: Gates.** Full gates; the test count is **unchanged** (**1425**) and every
  grind is **byte-identical** to the T8 tip. `git diff -M --stat` shows the moved
  lines; `wc -l engine/src/rules/combat.cpp` falls by the 134 moved lines (record
  before/after for S11-4).

- [ ] **Step 4: Commit.**

```sh
git add -- engine/src/rules/leader_replacement.h engine/src/rules/leader_replacement.cpp engine/src/rules/combat.h engine/src/rules/combat.cpp engine/CMakeLists.txt
git commit -m 'refactor(rules): move leader casualty and replacement to leader_replacement.cpp' -m 'Co-Authored-By: <implementer model> <noreply@anthropic.com>'
```

### T9b — The six live tiers, the apply step and the mint

- [ ] **Step 1: Write the failing tests.** Create `engine/tests/leader_replacement_test.cpp`:

```cpp
// Stage 15 T9: the live leader chain 00462e60 (re/notes/combat.md "Stage 15 T1
// pins" Q9). One test per tier, tier order, the tier-2 refill, the mint and its
// single RNG draw, and the 00462cf0 +0x90 write.
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <stdexcept>
#include <utility>
#include <vector>

#include "combat_test_util.h"
#include "gamedata/branch_rank.h"
#include "gamedata/game_set.h"
#include "rules/battle_state.h"
#include "rules/leader_replacement.h"
#include "rules/rng.h"
#include "rules_test_util.h"

using namespace cwg2;
using namespace cwg2::rules_test;

namespace {

constexpr int kNoId = 99999;
using Pool = std::array<int, 4>;
constexpr Pool kEmptyPool{kNoId, kNoId, kNoId, kNoId};

// UNITTYPE rows with the Branch column (+0x44): 9001 Infantry (1001), 9002 Cavalry (1002).
SpreadTable chainUnitTypes() {
    SpreadTable t;
    t.header = {"ID", "MP", "class", "Stack", "Branch"};
    t.rows = {{"9001", "5", "1", "1", "1001"}, {"9002", "5", "1", "1", "1002"}};
    return t;
}

// The shipped Infantry and Cavalry rank slots (identical, branch-rank.md). As RANK
// indices: Confederate regiment band 7..12, brigade 6..8; Union regiment 8..12.
BranchTable chainBranches() {
    BranchRow inf;
    inf.id = 1001;
    inf.maxRankId = {1005, 1006, 1007, 1008, 1005, 1007, 1008, 1009};
    inf.minRankId = {1007, 1008, 1009, 1013, 1008, 1009, 1010, 1013};
    BranchRow cav = inf;
    cav.id = 1002;
    return BranchTable{{inf, cav}};
}

RankTable chainRanks() {  // RANK.TXT ids 1001..1013 -> indices 0..12
    RankTable r;
    for (int id = 1001; id <= 1013; ++id) r.rows.push_back({id, {}});
    return r;
}

LeaderRecord leaderRec(int id, int rankId, int side = 0, int branchId = 1001, int health = 99) {
    LeaderRecord l;
    l.id = id;
    l.rankId = rankId;
    l.side = side;
    l.branchId = branchId;
    l.health = health;
    l.u6 = l.u7 = l.u8 = 60;
    return l;
}

// .ORG f18 equals f5 in 99.995% of corpus rows, so the f18 slot repeats the commander.
OrgRecord orgRec(int id, int level, std::array<int, 3> ancestors, int commanderId, Pool pool = kEmptyPool,
                 int side = 0) {
    OrgRecord o;
    o.id = id;
    o.orgLevel = level;
    o.corpsOrgId = ancestors[0];
    o.divisionOrgId = ancestors[1];
    o.brigadeOrgId = ancestors[2];
    o.leaderId = commanderId;
    o.u18 = commanderId;
    o.side = side;
    o.parentOrgId = 9001;  // Infantry unit type -> branch 1001
    o.leaderPool.assign(pool.begin(), pool.end());
    return o;
}

UnitRecord unitRec(int id, int orgId, int leaderId, int hexId, int side = 0) {
    UnitRecord u = makeUnit(id, side, hexId, 0, 9001);
    u.orgNodeId = orgId;
    u.leaderId = leaderId;
    u.weaponId = 501;
    return u;
}

// A Confederate corps (100) -> division (110) -> brigades 120 and 130. Brigade
// 120 has regiments 121 and 122, brigade 130 has regiment 131. Org order puts
// regiment 131 before 122 and both brigades after their regiments (the tier-order
// and refill-order mutants depend on it). Units: state 0 in 120, 1 in 121, 2 in
// 122, 3 in 131; orgs 100, 110 and 130 have no unit. Every leader is a commander.
struct Command {
    std::vector<UnitRecord> units{unitRec(1, 120, 5120, 101), unitRec(2, 121, 5121, 102),
                                  unitRec(3, 122, 5122, 103), unitRec(4, 131, 5131, 104)};
    std::vector<LeaderRecord> leaders{leaderRec(5100, 1005), leaderRec(5110, 1006), leaderRec(5120, 1008),
                                      leaderRec(5121, 1009), leaderRec(5122, 1009), leaderRec(5130, 1008),
                                      leaderRec(5131, 1009)};
    std::vector<OrgRecord> orgs{orgRec(100, 0, {100, kNoId, kNoId}, 5100), orgRec(110, 1, {100, 110, kNoId}, 5110),
                                orgRec(121, 3, {100, 110, 120}, 5121),     orgRec(131, 3, {100, 110, 130}, 5131),
                                orgRec(122, 3, {100, 110, 120}, 5122),     orgRec(120, 2, {100, 110, 120}, 5120),
                                orgRec(130, 2, {100, 110, 130}, 5130)};
    OrgRecord& org(int id) {
        for (OrgRecord& o : orgs)
            if (o.id == id) return o;
        throw std::logic_error("no org");
    }
    LeaderRecord& leader(int id) {
        for (LeaderRecord& l : leaders)
            if (l.id == id) return l;
        throw std::logic_error("no leader");
    }
};

struct Chain {
    ScenarioSet set;
    BattleState st;
    int leader(int id) const { return set.roster.leaderIndexById(id); }
    const OrgState& org(int id) const {
        for (const OrgState& o : st.orgs)
            if (o.id == id) return o;
        throw std::logic_error("no org");
    }
};

Chain build(const Command& c) {
    Chain ch;
    ch.set.roster = resolveRoster(c.units, c.leaders, c.orgs, chainUnitTypes(), makeWeapons());
    ch.set.branches = chainBranches();
    ch.set.ranks = chainRanks();
    ch.st = buildBattleState(ch.set);
    return ch;
}

constexpr int kBrigadeUnit = 0;   // state.units index of the unit in brigade 120
constexpr int kRegimentUnit = 1;  // ... in regiment 121

}  // namespace

TEST_CASE("tier 1 (004636b0): own pool, lowest rank id, no health or band test; 004637e0 clears the slot",
          "[stage15][leaders]") {
    Command c;
    c.leaders.push_back(leaderRec(5201, 1012));
    c.leaders.push_back(leaderRec(5202, 1011, 0, 1001, /*health=*/5));  // wounded, and outside the 6..8 band
    c.org(120).leaderPool = {5201, 5202, kNoId, kNoId};
    Chain ch = build(c);
    ScriptedRng rng({});
    REQUIRE(selectAndReplaceLeader(ch.st, kBrigadeUnit, rng));
    CHECK(ch.st.units[kBrigadeUnit].leaderIdx == ch.leader(5202));
    CHECK(ch.org(120).commanderIdx == ch.leader(5202));
    CHECK(ch.org(120).poolIdx == std::array<int, 4>{ch.leader(5201), -1, -1, -1});
    CHECK(ch.st.leaders.size() == 9);  // no mint
    CHECK(rng.calls.empty());          // tiers 1-5 draw nothing
}

TEST_CASE("tier 1 keeps the earliest slot on a rank tie (463704 jle)", "[stage15][leaders]") {
    Command c;
    c.leaders.push_back(leaderRec(5201, 1009));
    c.leaders.push_back(leaderRec(5202, 1009));
    c.org(120).leaderPool = {kNoId, 5201, 5202, kNoId};
    Chain ch = build(c);
    ScriptedRng rng({});
    REQUIRE(selectAndReplaceLeader(ch.st, kBrigadeUnit, rng));
    CHECK(ch.st.units[kBrigadeUnit].leaderIdx == ch.leader(5201));
}

TEST_CASE("tier 2 (004634e0): promotes the senior subordinate commander and refills his org first",
          "[stage15][leaders]") {
    Command c;
    c.leader(5122).rankId = 1008;            // senior to 5121 (1009)
    c.leaders.push_back(leaderRec(5222, 1012));
    c.org(122).leaderPool = {5222, kNoId, kNoId, kNoId};
    Chain ch = build(c);
    ScriptedRng rng({});
    REQUIRE(selectAndReplaceLeader(ch.st, kBrigadeUnit, rng));
    CHECK(ch.st.units[kBrigadeUnit].leaderIdx == ch.leader(5122));
    CHECK(ch.org(120).commanderIdx == ch.leader(5122));
    CHECK(ch.org(122).commanderIdx == ch.leader(5222));  // the refill ran the chain on 122: its tier 1
    CHECK(ch.org(122).poolIdx[0] == -1);
    CHECK(ch.st.units[2].leaderIdx == ch.leader(5122));  // the refill passes unit -1 (Q9, inference)
    CHECK(ch.org(121).commanderIdx == ch.leader(5121));
    CHECK(rng.calls.empty());
}

TEST_CASE("tier 2 takes health 99 and skips 98 (4635c2 cmp 0x63; jl)", "[stage15][leaders]") {
    Command c;
    c.leader(5122).rankId = 1008;
    c.leaders.push_back(leaderRec(5221, 1012));
    c.leaders.push_back(leaderRec(5222, 1012));
    c.org(121).leaderPool = {5221, kNoId, kNoId, kNoId};  // both refills end in tier 1
    c.org(122).leaderPool = {5222, kNoId, kNoId, kNoId};
    SECTION("health 98 is passed over") {
        c.leader(5122).health = 98;
        Chain ch = build(c);
        ScriptedRng rng({});
        REQUIRE(selectAndReplaceLeader(ch.st, kBrigadeUnit, rng));
        CHECK(ch.st.units[kBrigadeUnit].leaderIdx == ch.leader(5121));
    }
    SECTION("health 99 qualifies") {
        c.leader(5122).health = 99;
        Chain ch = build(c);
        ScriptedRng rng({});
        REQUIRE(selectAndReplaceLeader(ch.st, kBrigadeUnit, rng));
        CHECK(ch.st.units[kBrigadeUnit].leaderIdx == ch.leader(5122));
    }
}

TEST_CASE("tier 3 (00463390): first sibling org in index order with an in-band pool leader", "[stage15][leaders]") {
    Command c;
    c.leaders.push_back(leaderRec(5123, 1009));
    c.leaders.push_back(leaderRec(5301, 1007));  // RANK idx 6: senior to the regiment band 7..12
    c.leaders.push_back(leaderRec(5302, 1013));  // idx 12: the band's junior bound
    c.leaders.push_back(leaderRec(5303, 1008));  // idx 7: the band's senior bound
    // Regiment 123 of brigade 120, listed first; 122 keeps a more senior leader.
    c.orgs.insert(c.orgs.begin() + 2, orgRec(123, 3, {100, 110, 120}, 5123, {5301, 5302, kNoId, kNoId}));
    c.org(122).leaderPool = {5303, kNoId, kNoId, kNoId};
    SECTION("the first qualifying sibling wins, not the most senior leader") {
        c.units.push_back(unitRec(5, 123, 5123, 105));
        Chain ch = build(c);
        ScriptedRng rng({});
        REQUIRE(selectAndReplaceLeader(ch.st, kRegimentUnit, rng));
        CHECK(ch.st.units[kRegimentUnit].leaderIdx == ch.leader(5302));
        CHECK(ch.org(121).commanderIdx == ch.leader(5302));
        CHECK(ch.org(123).poolIdx == std::array<int, 4>{ch.leader(5301), -1, -1, -1});  // 004637e0 on 123
        CHECK(ch.org(122).poolIdx[0] == ch.leader(5303));
    }
    SECTION("a sibling with no unit (+0xd0) is skipped") {
        Chain ch = build(c);  // 123 has no unit
        ScriptedRng rng({});
        REQUIRE(selectAndReplaceLeader(ch.st, kRegimentUnit, rng));
        CHECK(ch.st.units[kRegimentUnit].leaderIdx == ch.leader(5303));
    }
}

TEST_CASE("tier 4 (004632a0): same side, level and branch outside the parent; side filters", "[stage15][leaders]") {
    Command c;
    c.leaders.push_back(leaderRec(5140, 1009, /*side=*/1));
    c.leaders.push_back(leaderRec(5401, 1010));
    c.leaders.push_back(leaderRec(5402, 1010, /*side=*/1));
    // A Union regiment listed before 131, with a unit and an in-band Union pool leader.
    c.orgs.insert(c.orgs.begin() + 2, orgRec(140, 3, {200, 210, 140}, 5140, {5402, kNoId, kNoId, kNoId}, /*side=*/1));
    c.units.push_back(unitRec(6, 140, 5140, 106, /*side=*/1));
    c.org(131).leaderPool = {5401, kNoId, kNoId, kNoId};
    Chain ch = build(c);
    ScriptedRng rng({});
    REQUIRE(selectAndReplaceLeader(ch.st, kRegimentUnit, rng));
    CHECK(ch.st.units[kRegimentUnit].leaderIdx == ch.leader(5401));
    CHECK(ch.org(131).poolIdx[0] == -1);
    CHECK(ch.org(140).poolIdx[0] == ch.leader(5402));
}

TEST_CASE("tier 5 (004631d0): the first free leader by index that passes every test", "[stage15][leaders]") {
    Command c;
    c.leaders.push_back(leaderRec(5500, 1012));                   // named by org 131's f18 slot: referenced
    c.leaders.push_back(leaderRec(5501, 1012, /*side=*/1));        // wrong side
    c.leaders.push_back(leaderRec(5502, 1012, 0, 1001, /*health=*/0));
    c.leaders.push_back(leaderRec(5503, 1012));                   // +0x90 set below
    c.leaders.push_back(leaderRec(5504, 1012, 0, /*branchId=*/1002));
    c.leaders.push_back(leaderRec(5505, 1007));                   // idx 6, outside the regiment band
    c.leaders.push_back(leaderRec(5507, 1012, 0, 1001, /*health=*/40));
    c.leaders.push_back(leaderRec(5508, 1008));                   // passes, more senior, later index
    c.leader(5503).outOfAction = true;
    c.org(131).u18 = 5500;
    Chain ch = build(c);
    ScriptedRng rng({});
    REQUIRE(selectAndReplaceLeader(ch.st, kRegimentUnit, rng));
    CHECK(ch.st.units[kRegimentUnit].leaderIdx == ch.leader(5507));
    CHECK(ch.org(121).commanderIdx == ch.leader(5507));
    CHECK(ch.st.leaders.size() == c.leaders.size());  // no mint
    CHECK(rng.calls.empty());
}

TEST_CASE("tier 6 (00462f90): mints 50/50/50 at health 99 and the branch minimum rank, with exactly one draw",
          "[stage15][leaders]") {
    Command c;
    c.leader(5121).health = 30;  // forced band after a 0-damage hit
    Chain ch = build(c);
    ScriptedRng rng({0, 0, 7});  // casualty roll, damage roll, portrait roll
    const LeaderCasualtyOutcome out =
        rollLeaderCasualty(ch.st, kRegimentUnit, /*severity=*/0.5, /*rearAttack=*/false, chainUnitTypes(), rng);
    REQUIRE(out.rolled);
    REQUIRE(out.replaced);
    REQUIRE(ch.st.leaders.size() == 8);
    const LeaderState& minted = ch.st.leaders[7];
    CHECK(minted.u6 == 50);  // 463038..463048
    CHECK(minted.u7 == 50);
    CHECK(minted.u8 == 50);
    CHECK(minted.health == 99);    // 46304f..46305b
    CHECK(minted.side == 0);       // 462fd7
    CHECK(minted.branchId == 1001);  // 462fdb
    CHECK(minted.rankId == 1013);  // Confederate regiment min rank, 462ff3/462ffd
    CHECK(minted.rankIdx == 12);
    CHECK_FALSE(minted.outOfAction);  // 46306b
    CHECK(ch.org(121).commanderIdx == 7);
    CHECK(ch.st.units[kRegimentUnit].leaderIdx == 7);
    CHECK(rng.calls == std::vector<std::pair<int, int>>{{0, 99}, {0, 129}, {0, 19}});  // 462c29, 462c49, 463084
}

TEST_CASE("tier order: every earlier tier wins over every later one (462e8b..462f7c)", "[stage15][leaders]") {
    Command c;
    ScriptedRng rng({});
    SECTION("own pool (1) beats a promotable subordinate (2)") {
        c.leaders.push_back(leaderRec(5201, 1012));
        c.org(120).leaderPool = {5201, kNoId, kNoId, kNoId};
        Chain ch = build(c);
        REQUIRE(selectAndReplaceLeader(ch.st, kBrigadeUnit, rng));
        CHECK(ch.st.units[kBrigadeUnit].leaderIdx == ch.leader(5201));
    }
    SECTION("a promotable subordinate (2) beats a sibling pool (3)") {
        c.leaders.push_back(leaderRec(5202, 1008));  // in the Confederate brigade band 6..8
        c.leaders.push_back(leaderRec(5221, 1012));
        c.org(130).leaderPool = {5202, kNoId, kNoId, kNoId};
        c.org(121).leaderPool = {5221, kNoId, kNoId, kNoId};  // the refill of 121 ends in tier 1, no draw
        c.units.push_back(unitRec(5, 130, 5130, 105));  // brigade 130 needs a unit for tier 3
        Chain ch = build(c);
        REQUIRE(selectAndReplaceLeader(ch.st, kBrigadeUnit, rng));
        CHECK(ch.st.units[kBrigadeUnit].leaderIdx == ch.leader(5121));  // first of two rank-1009 subordinates
    }
    SECTION("a sibling pool (3) beats a same-echelon pool (4)") {
        c.leaders.push_back(leaderRec(5203, 1012));
        c.leaders.push_back(leaderRec(5204, 1010));
        c.org(122).leaderPool = {5203, kNoId, kNoId, kNoId};
        c.org(131).leaderPool = {5204, kNoId, kNoId, kNoId};  // 131 precedes 122 in org order
        Chain ch = build(c);
        REQUIRE(selectAndReplaceLeader(ch.st, kRegimentUnit, rng));
        CHECK(ch.st.units[kRegimentUnit].leaderIdx == ch.leader(5203));
    }
    SECTION("a same-echelon pool (4) beats a free leader (5)") {
        c.leaders.push_back(leaderRec(5204, 1010));
        c.leaders.push_back(leaderRec(5207, 1012));  // free
        c.org(131).leaderPool = {5204, kNoId, kNoId, kNoId};
        Chain ch = build(c);
        REQUIRE(selectAndReplaceLeader(ch.st, kRegimentUnit, rng));
        CHECK(ch.st.units[kRegimentUnit].leaderIdx == ch.leader(5204));
    }
    SECTION("a free leader (5) beats the mint (6)") {
        c.leaders.push_back(leaderRec(5207, 1012));
        Chain ch = build(c);
        REQUIRE(selectAndReplaceLeader(ch.st, kRegimentUnit, rng));
        CHECK(ch.st.units[kRegimentUnit].leaderIdx == ch.leader(5207));
        CHECK(ch.st.leaders.size() == c.leaders.size());
    }
    CHECK(rng.calls.empty());
}

TEST_CASE("a tier-2 refill runs the whole chain and can mint, drawing before the outer apply", "[stage15][leaders]") {
    Command c;
    c.leader(5120).health = 30;
    Chain ch = build(c);
    ScriptedRng rng({0, 0, 3});
    const LeaderCasualtyOutcome out =
        rollLeaderCasualty(ch.st, kBrigadeUnit, 0.5, false, chainUnitTypes(), rng);
    REQUIRE(out.replaced);
    CHECK(ch.st.units[kBrigadeUnit].leaderIdx == ch.leader(5121));
    CHECK(ch.org(120).commanderIdx == ch.leader(5121));
    REQUIRE(ch.st.leaders.size() == 8);
    CHECK(ch.org(121).commanderIdx == 7);           // regiment 121 got the minted leader
    CHECK(ch.st.leaders[7].rankId == 1013);         // regiment min rank: minted for 121, not 120
    CHECK(ch.st.units[kRegimentUnit].leaderIdx == ch.leader(5121));
    CHECK(rng.calls == std::vector<std::pair<int, int>>{{0, 99}, {0, 129}, {0, 19}});
}

TEST_CASE("00462cf0 sets +0x90 on a replacement except at health 0", "[stage15][leaders]") {
    Command c;
    c.leaders.push_back(leaderRec(5201, 1012));
    c.org(121).leaderPool = {5201, kNoId, kNoId, kNoId};  // tier 1: no extra draw
    const auto run = [&](int startHealth, int damage) {
        c.leader(5121).health = startHealth;
        Chain ch = build(c);
        ScriptedRng rng({0, damage});
        const LeaderCasualtyOutcome out = rollLeaderCasualty(ch.st, kRegimentUnit, 0.5, false, chainUnitTypes(), rng);
        return std::pair{out.replaced, ch.st.leaders[size_t(ch.leader(5121))].outOfAction};
    };
    CHECK(run(30, 0) == std::pair{true, true});    // 1..40
    CHECK(run(50, 0) == std::pair{true, true});    // 41..60, the AI's Yes
    CHECK(run(30, 129) == std::pair{true, false}); // 0: replaced, +0x90 untouched
    CHECK(run(99, 0) == std::pair{false, false});  // > 60
}
```

  Register `tests/leader_replacement_test.cpp` in `engine/CMakeLists.txt:104`.

  Rewrite in `engine/tests/combat_severity_test.cpp`:
  - :442-480 "rollLeaderCasualty: a mortal-wound band triggers replacement from the
    org's leader pool": set `org.leaderId = 5000; org.u18 = 5000;` and
    `org.leaderPool = {5001};` (the corpus never lists a commander in his own pool,
    F4); replace `REQUIRE(st.units[0].leaderPoolIdx.size() == 2)` with
    `REQUIRE(st.units[0].orgIdx == 0)`; replace the two `assigned` checks with
    `CHECK(st.orgs[0].commanderIdx == 1);`, `CHECK(st.orgs[0].poolIdx[0] == -1);`
    and `CHECK(st.leaders[0].outOfAction);`. Retitle "rollLeaderCasualty: a forced
    band replaces the leader from the org's own pool (tier 1)".
  - Delete :482-517 (Tier B: no live counterpart; tier 5 is tested in
    `leader_replacement_test.cpp`) and :519-568 (the Tier C stopgap's copied-triad
    assertions; the mint is tested there).
  - :570-626 becomes:

```cpp
TEST_CASE("a minted leader's u7 = 50 caps rest/dig-in at 70 [INV] [RE 00462f90 463038..463048, 466704-46671d]") {
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    LeaderRecord commander;
    commander.id = 5000;
    OrgRecord org;
    org.id = 7000;
    org.leaderId = 5000;
    org.u18 = 5000;  // empty pool, no subordinate, no free leader -> tier 6 mints

    UnitRecord u = makeUnit(1000, 0, 0, 0, 9001);  // side 0, hexId 0, men = origMen = 50
    u.leaderId = 5000;
    u.orgNodeId = 7000;
    u.weaponId = 501;

    ScenarioSet set;
    set.roster = resolveRoster({u}, {commander}, {org}, unitTypes, weapons);
    BattleState st = buildBattleState(set);
    REQUIRE(st.units[0].orgIdx == 0);

    st.leaders[0].health = 30;  // forced band
    FixedRng castRng(0);
    const LeaderCasualtyOutcome outcome =
        rollLeaderCasualty(st, 0, /*severity=*/0.5, /*rearAttack=*/false, unitTypes, castRng);
    REQUIRE(outcome.replaced);
    REQUIRE(st.leaders.size() == 2);
    REQUIRE(st.units[0].leaderIdx == 1);
    REQUIRE(st.leaders[1].u7 == 50);

    // cap = clamp(round(u7 * strengthFactor * 1.4), 1, 99) with strengthFactor =
    // ((50 - 50) * 0.5 + 50) / 50 = 1.0: round(50 * 1.0 * 1.4) = 70 [RE orders.cpp
    // applyRestDigInCap].
    constexpr int kExpectedCap = 70;
    st.units[0].stat7 = 99;
    st.units[0].stat8 = 99;
    st.supplyPool[0] = 10000;
    const ScenarioMap map = makeUniformMap(3, 3);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();
    FixedRng restRng(0);
    const OrderResult r = applyRest(st, 0, unitTypes, map, tileInfo, terrFx, transFx, weapons,
                                    SupplyTier::kFull, restRng, RestDigInStatParams{}, nullptr);
    REQUIRE(r.ok);
    CHECK(st.units[0].stat7 == kExpectedCap);
    CHECK(st.units[0].stat8 == kExpectedCap);
}
```

  (`FixedRng(0)` returns 0 for the portrait draw too; only `u7` is asserted.)

  Rewrite in `engine/tests/combat_harness_test.cpp` "harness T7" (:372-441):
  `org.leaderId = 5000; org.u18 = 5000; org.leaderPool = {5001};`; replace
  `REQUIRE(st.units[1].leaderPoolIdx.size() == 2)` (:423) with
  `REQUIRE(st.units[1].orgIdx == 0)`; replace :438-439 with
  `CHECK(st.orgs[0].commanderIdx == 1);` and `CHECK(st.orgs[0].poolIdx[0] == -1);`.
  `st.units[1].leaderIdx == 1` (:437) stays. The `resolveAttack` call and the
  attacker's stats stay exactly as T5's census left them (see "Consistency with
  parts A and B"); if the attack is refused (`REQUIRE(r.ok)` fails), raise only the
  attacker through `kGateReadyStat`.

- [ ] **Step 2: Red.** The new file does not compile against the T9a signature
  (`selectAndReplaceLeader(BattleState&, int)`). Change only the declaration and
  definition to take `Rng& rng` (unused) and pass `rng` from `rollLeaderCasualty`;
  rebuild; run `[stage15][leaders]`. Expected failures: tier 1 picks 5201 (old Tier
  A takes the first pool entry with health > 60), tier 2/3/4/5 pick the old Tier B
  first same-side unassigned leader, the mint reports u7 = 60 (copied), the
  `rng.calls` checks see two calls, and `outOfAction` stays false. Record the log.

- [ ] **Step 3: Implement.** Replace the body of `leader_replacement.cpp` from
  after `leaderHealthBand` to the start of `rollLeaderCasualty` (the anonymous
  namespace with `leaderEligible`/`assignLeader`, and `selectAndReplaceLeader`)
  with:

```cpp
namespace {

constexpr int kNone = -1;             // the original's 99999 for a leader or org index
constexpr int kRankSentinel = 99999;  // 0x1869f, every tier's initial best rank id

bool validLeader(const BattleState& s, int idx) { return idx >= 0 && size_t(idx) < s.leaders.size(); }
bool validOrg(const BattleState& s, int idx) { return idx >= 0 && size_t(idx) < s.orgs.size(); }

// 00408b70 org pass (408d3e..408dac, B): the leader's +0x88 is the LAST org in
// index order whose commander, .ORG f18 slot or a live pool slot names him. The
// chain reads +0x88 only for leaders an org names, so deriving it here equals the
// stored value (plan DRAFTING DECISION 4).
int leaderOrgIdx(const BattleState& s, int leaderIdx) {
    if (!validLeader(s, leaderIdx)) return kNone;
    int found = kNone;
    for (size_t o = 0; o < s.orgs.size(); ++o) {
        const OrgState& org = s.orgs[o];
        const bool inPool = std::find(org.poolIdx.begin(), org.poolIdx.end(), leaderIdx) != org.poolIdx.end();
        if (org.commanderIdx == leaderIdx || org.u18LeaderIdx == leaderIdx || inPool) found = int(o);
    }
    return found;
}

// 00408b70 +0x80 (reset 408b8c): set when a unit names the leader (408c9c) or an org
// names him as commander, f18 slot or pool entry (408d46/408d6e/408d9a). Units the
// port drops at load are not counted (plan DRAFTING DECISION 5).
std::vector<bool> referencedLeaders(const BattleState& s) {
    std::vector<bool> referenced(s.leaders.size(), false);
    const auto mark = [&](int idx) {
        if (validLeader(s, idx)) referenced[size_t(idx)] = true;
    };
    for (const auto* units : {&s.units, &s.pendingReinforcements})
        for (const BattleUnit& u : *units) mark(u.leaderIdx);
    for (const OrgState& org : s.orgs) {
        mark(org.commanderIdx);
        mark(org.u18LeaderIdx);
        for (int idx : org.poolIdx) mark(idx);
    }
    return referenced;
}

// The casualty org's BRANCH band at its level for `side`, bounds inclusive
// (00463720 4637b0/4637b8; 004631d0 46326c/463274). The senior (max) rank has the
// lower RANK index.
bool rankInBand(const OrgState& casualtyOrg, int side, const LeaderState& l) {
    if (side != 0 && side != 1) return false;
    const int senior = casualtyOrg.bandMaxRankIdx[size_t(side)];
    const int junior = casualtyOrg.bandMinRankIdx[size_t(side)];
    return senior >= 0 && junior >= 0 && l.rankIdx >= senior && l.rankIdx <= junior;
}

// Tier 1, 004636b0 (4636b0..463716): the org's four pool slots; lowest rank id,
// earliest slot on a tie (463704 cmp best,rank; jle skip). No health, flag or band
// test: a wounded or dead pool leader is eligible.
int tier1OwnPool_004636b0(const BattleState& s, int orgIdx) {
    int best = kNone, bestRank = kRankSentinel;
    for (int idx : s.orgs[size_t(orgIdx)].poolIdx) {
        if (!validLeader(s, idx) || s.leaders[size_t(idx)].rankId >= bestRank) continue;
        best = idx;
        bestRank = s.leaders[size_t(idx)].rankId;
    }
    return best;
}

// Tier 2, 004634e0 (4634e0..4635f8): the commander of a directly subordinate,
// same-branch org, health >= 99, not already in this org; lowest rank id, earliest
// org on a tie. A regiment (level 3) never promotes.
int tier2Subordinate_004634e0(const BattleState& s, int orgIdx) {
    const OrgState& org = s.orgs[size_t(orgIdx)];
    if (org.level == 3) return kNone;  // 463520
    int best = kNone, bestRank = kRankSentinel;
    for (size_t c = 0; c < s.orgs.size(); ++c) {
        if (int(c) == orgIdx) continue;  // 463559
        const OrgState& sub = s.orgs[c];
        if (sub.level - org.level != 1) continue;                           // 463563
        // 46356e/46357a/463586: level 0 tests +0x90, 1 +0x98, 2 +0xa0; any other
        // level has no parent test (each compare sits behind its own level check).
        if (org.level >= 0 && org.level <= 2 && sub.ancestorIds[size_t(org.level)] != org.id) continue;
        if (sub.branchId != org.branchId) continue;                          // 4635a1
        const int L = sub.commanderIdx;
        if (!validLeader(s, L) || leaderOrgIdx(s, L) == orgIdx) continue;   // 4635ba
        const LeaderState& l = s.leaders[size_t(L)];
        if (l.health < 99) continue;                                         // 4635c2 cmp 0x63; jl
        if (l.rankId >= bestRank) continue;                                  // 4635cb jge
        best = L;
        bestRank = l.rankId;
    }
    return best;
}

// 00463720 (463720..4637d9): lowest rank id among a candidate org's pool slots inside
// the casualty org's band, read at the candidate's side (463751/463757; the callers
// require equal levels).
int poolPickInBand_00463720(const BattleState& s, int candOrgIdx, const OrgState& casualtyOrg) {
    const OrgState& cand = s.orgs[size_t(candOrgIdx)];
    int best = kNone, bestRank = kRankSentinel;
    for (int idx : cand.poolIdx) {
        if (!validLeader(s, idx)) continue;
        const LeaderState& l = s.leaders[size_t(idx)];
        if (l.rankId >= bestRank) continue;                   // 463789 jle skip
        if (!rankInBand(casualtyOrg, cand.side, l)) continue;  // 4637b0/4637b8
        best = idx;
        bestRank = l.rankId;
    }
    return best;
}

// Tier 3, 00463390 (463390..4634d7): the first org in index order (the casualty's
// own org is not excluded) with a unit, the same level, the same parent one level
// up and the same branch, whose pool holds an in-band leader. A corps never looks.
int tier3SiblingPool_00463390(const BattleState& s, int orgIdx) {
    const OrgState& org = s.orgs[size_t(orgIdx)];
    if (org.level == 0) return kNone;  // 4633bb
    // 463424..46346d: level 1 compares +0x90, 2 +0x98, 3 +0xa0 (each behind its own
    // cmp edi,1/2/3); any other level has no parent test.
    const bool parentTest = org.level >= 1 && org.level <= 3;
    const size_t parent = parentTest ? size_t(org.level - 1) : 0;
    for (size_t c = 0; c < s.orgs.size(); ++c) {
        const OrgState& cand = s.orgs[c];
        if (!cand.hasUnit || cand.level != org.level) continue;              // 463404/46340c, 463418
        if (parentTest && cand.ancestorIds[parent] != org.ancestorIds[parent]) continue;
        if (cand.branchId != org.branchId) continue;                         // 463485
        if (const int L = poolPickInBand_00463720(s, int(c), org); L != kNone) return L;  // 4634a9
    }
    return kNone;
}

// Tier 4, 004632a0 (4632a0..46338e): as tier 3 with the same side instead of the
// same parent, and no corps refusal.
int tier4EchelonPool_004632a0(const BattleState& s, int orgIdx) {
    const OrgState& org = s.orgs[size_t(orgIdx)];
    for (size_t c = 0; c < s.orgs.size(); ++c) {
        const OrgState& cand = s.orgs[c];
        if (!cand.hasUnit || cand.level != org.level) continue;
        if (cand.side != org.side) continue;          // 463328
        if (cand.branchId != org.branchId) continue;  // 463342
        if (const int L = poolPickInBand_00463720(s, int(c), org); L != kNone) return L;
    }
    return kNone;
}

// Tier 5, 004631d0 (4631d0..463297): the first leader by index that nothing
// references, of the org's side, alive, without +0x90, of the org's branch, with a
// real rank in the org's own band. No rank ordering.
int tier5FreeLeader_004631d0(const BattleState& s, int orgIdx) {
    const OrgState& org = s.orgs[size_t(orgIdx)];
    const std::vector<bool> referenced = referencedLeaders(s);
    for (size_t i = 0; i < s.leaders.size(); ++i) {
        const LeaderState& l = s.leaders[i];
        if (referenced[i]) continue;                  // 46322b
        if (l.side != org.side) continue;             // 463231
        if (l.health <= 0) continue;                  // 463236 jle
        if (l.outOfAction) continue;                  // 46323c
        if (l.branchId != org.branchId) continue;     // 463242
        if (l.rankId >= kRankSentinel) continue;      // 463247
        if (!rankInBand(org, org.side, l)) continue;  // 46326c/463274
        return int(i);
    }
    return kNone;
}

// Tier 6, 00462f90 (raw_462f90.txt): appends a new leader (4631a6) and returns its
// index (4631b5). It never fails.
int tier6Mint_00462f90(BattleState& s, int orgIdx, Rng& rng) {
    const OrgState& org = s.orgs[size_t(orgIdx)];
    LeaderState minted;
    minted.side = org.side;          // 462fd7
    minted.branchId = org.branchId;  // 462fdb
    minted.rankId = org.mintRankId;  // 462ff3/462ffd: BRANCH min rank for (side, level)
    minted.rankIdx = (org.side == 0 || org.side == 1) ? org.bandMinRankIdx[size_t(org.side)] : kNone;  // 00408b70
    minted.u6 = minted.u7 = minted.u8 = 50;  // 463038..463048
    minted.health = 99;                      // 46304f..46305b (+0x78; +0x74 is not modelled)
    minted.outOfAction = false;              // 46306b
    // 463084..463098: the portrait id rand()%20, one draw at this point in the
    // stream. The HUD shows names and portraits only for .LDR leaders
    // (battle_hud.cpp), so the value is discarded; the generated name is not built.
    (void)rng.roll(0, 19);
    s.leaders.push_back(minted);
    return int(s.leaders.size()) - 1;
}

// 004637e0: in the org that names L (leader +0x88), every pool slot holding L is
// emptied (the original sets the id to 99999 and leaves the index stale).
void removeFromOrgPool_004637e0(BattleState& s, int L) {
    const int orgIdx = leaderOrgIdx(s, L);
    if (orgIdx == kNone) return;
    for (int& slot : s.orgs[size_t(orgIdx)].poolIdx)
        if (slot == L) slot = kNone;
}

// 00463600 (463600..4636aa): the org's commander becomes L (463630) and, when a
// unit is given, so does that unit's leader (46366f). Nothing is written to the
// outgoing leader; leader +0x84 (463643) and the re-resolve (4636a1) are derived
// on demand (leaderOrgIdx, referencedLeaders).
void applyReplacement_00463600(BattleState& s, int orgIdx, int unitIdx, int L) {
    s.orgs[size_t(orgIdx)].commanderIdx = L;
    if (unitIdx >= 0 && size_t(unitIdx) < s.units.size()) s.units[size_t(unitIdx)].leaderIdx = L;
}

// 00462e60 (462e60..462f87): tiers in order, first hit wins. unitIdx -1 is the
// tier-2 refill, which replaces only the org's commander.
void replaceOrgLeader_00462e60(BattleState& s, int orgIdx, int unitIdx, Rng& rng) {
    if (!validOrg(s, orgIdx)) return;
    const auto takeFromPool = [&](int L) {
        removeFromOrgPool_004637e0(s, L);
        applyReplacement_00463600(s, orgIdx, unitIdx, L);
    };
    if (const int L = tier1OwnPool_004636b0(s, orgIdx); L != kNone) return takeFromPool(L);
    if (const int L = tier2Subordinate_004634e0(s, orgIdx); L != kNone) {
        replaceOrgLeader_00462e60(s, leaderOrgIdx(s, L), -1, rng);  // refill first, no pool removal
        return applyReplacement_00463600(s, orgIdx, unitIdx, L);
    }
    if (const int L = tier3SiblingPool_00463390(s, orgIdx); L != kNone) return takeFromPool(L);
    if (const int L = tier4EchelonPool_004632a0(s, orgIdx); L != kNone) return takeFromPool(L);
    if (const int L = tier5FreeLeader_004631d0(s, orgIdx); L != kNone)
        return applyReplacement_00463600(s, orgIdx, unitIdx, L);  // no pool removal
    applyReplacement_00463600(s, orgIdx, unitIdx, tier6Mint_00462f90(s, orgIdx, rng));
}

}  // namespace

bool selectAndReplaceLeader(BattleState& state, int unitIdx, Rng& rng) {
    if (unitIdx < 0 || size_t(unitIdx) >= state.units.size()) return false;
    const int orgIdx = state.units[size_t(unitIdx)].orgIdx;  // roster +0x08 (462e80)
    if (!validOrg(state, orgIdx)) return false;              // a hand-built unit with no org
    replaceOrgLeader_00462e60(state, orgIdx, unitIdx, rng);
    return true;
}
```

  Add `#include <vector>` to the includes. In `rollLeaderCasualty` replace the
  tail (from `// Commit C:` to `return outcome;`) with:

```cpp
    // 00462cf0 (raw_462cf0.txt): 1..40 sets +0x90 and replaces; 0 replaces without
    // +0x90; 41..60 asks Yes/No (modal 0x67) and sets +0x90 on Yes. The port shows
    // leader casualties after the attack (presentAttackResult, strings 14/15), not
    // here, so it keeps the AI's answer, Yes (00477660), for both seats.
    if (leaderHealthBand(leader.health) != LeaderHealthBand::kNoEffect) {
        if (leader.health > 0) leader.outOfAction = true;
        // `leader` may dangle after this call: a mint appends to state.leaders.
        outcome.replaced = selectAndReplaceLeader(state, unitIdx, rng);
    }
    return outcome;
```

  Header `leader_replacement.h`: replace the moved `LeaderHealthBand` comment with
  "00462cf0's bands on live health (raw_462cf0.txt): 0 and 1..40 replace, 41..60
  replaces on the Yes answer (the port takes the AI's Yes), above 60 nothing."; the
  `selectAndReplaceLeader` comment and declaration with:

```cpp
// 00462e60 for the org of `unitIdx` (BattleUnit::orgIdx, roster +0x08): tiers
// 004636b0, 004634e0 (with its refill), 00463390, 004632a0, 004631d0, then the mint
// 00462f90, each applied by 00463600. The mint draws once from `rng`. Returns false
// only when the unit has no resolved org (hand-built fixtures); otherwise a leader
// is always installed.
bool selectAndReplaceLeader(BattleState& state, int unitIdx, Rng& rng);
```

  and the `rollLeaderCasualty` comment's last sentences with "On a hit … applies
  00462cf0: a replacing band sets +0x90 (except at health 0) and calls
  selectAndReplaceLeader."

  Stale comments (no behaviour): `combat.h:850-853` — replace "The one REACHABLE
  route to a genuine live `u7 == 0` … disclosure)." with "A minted leader carries
  u7 = 50 (00462f90, 463038..463048), so no reachable leader holds u7 == 0."; in
  `combat.h:876-888` replace the sentence pair from "a raw `u7` (e.g. `0`, from a
  minted replacement leader" to "not resolved here." with "the clamp asymmetry is
  inert: every reachable u7 is a `.LDR` value (4..99, ldr.md) or the mint's 50.";
  `orders.cpp:263-266` — replace with "`leaderU7For` returns 0 only for a unit with
  no resolved leader, which shipped data never has (combat.h's no-leader-fallback
  citation); a minted leader carries u7 = 50."; `battle_hud.cpp:885-888` and
  `:1032-1033` — replace "Tier C MINT (combat.cpp)" / "(Tier C, combat.cpp)" with
  "minted leader (00462f90, rules/leader_replacement.cpp)" (comment text only; the
  HUD keeps drawing nothing for a leader past the `.LDR` rows).

- [ ] **Step 4: Green.** `[stage15][leaders]`, the rewritten cases, the corpus
  filter and the shared gates. Expected count: T9a count + 11 new − 2 deleted = T9a + 9 (**1434** from 1425).
  **Fallout rule:** a unit with a leader but no resolved org now gets
  `replaced == false` (the old chain always found or minted someone). List the
  fixtures at risk with
  `grep -l LeaderRecord engine/tests/*.cpp | xargs grep -L OrgRecord` and run each;
  any that asserts a replacement gets an org (`OrgRecord` with the unit's
  `orgNodeId`, `leaderId` = the commander, `u18` = the commander); never weaken
  the assertion. Corpus tests may also shift where a replacement now picks a
  different leader or a mint draws (Step 6 attribution applies).

- [ ] **Step 5: Mutations** (one site each, full suite, named killer):

| Mutant | Must fail |
|---|---|
| tiers 1 and 2 swapped in `replaceOrgLeader_00462e60` | tier order "own pool (1) beats…" |
| tiers 3 and 4 swapped | tier order "a sibling pool (3) beats…" |
| tier 5 before tier 4 | tier order "a same-echelon pool (4) beats…" |
| mint `u7 = 49` | tier 6 test; the [INV] cap test (cap 69) |
| mint `health = 100` | tier 6 test |
| mint draw removed | tier 6 and refill tests (`rng.calls`) |
| tier-2 `l.health < 99` → `l.health <= 99` (requires > 99) | "tier 2 takes health 99…" (99 qualifies) |
| tier-2 `l.health < 99` → `l.health < 98` (>= 98) | "tier 2 takes health 99…" (98 passed over) |
| refill after the apply | tier 2 test (`org(120).commanderIdx`) |
| refill dropped | tier 2 test (`org(122).commanderIdx`) |
| tier 1 `>=` → `>` (last slot wins a tie) | "tier 1 keeps the earliest slot…" |
| `004637e0` skipped | tier 1 test (`poolIdx`) |
| `rankInBand` junior bound exclusive | tier 3 "first qualifying sibling" (5302 at idx 12) |
| `rankInBand` senior bound exclusive | tier 3 "no unit" section (5303 at idx 7) |
| tier 3 picks the most senior across orgs | tier 3 "first qualifying sibling" |
| tier 3 drops `hasUnit` | tier 3 "no unit" section |
| tier 4 drops the side test | tier 4 test |
| tier 5 drops `referenced` | tier 5 test (5500) |
| tier 5 drops `outOfAction` | tier 5 test (5503) |
| mint rank from `bandMaxRankIdx`/`maxRankId` | tier 6 test (`rankId == 1013`) |
| `+0x90` also written at health 0 | "00462cf0 sets +0x90…" (`run(30, 129)`) |

- [ ] **Step 6: Grinds.** Expected deltas and attribution:
  - Every replacement can now pick a different leader (different u6/u7/u8 feed
    morale, break point and rest caps), so any grind line after the first leader
    replacement may differ. Before the first replacement, output is identical.
  - The RNG stream shifts by one draw per mint, including mints inside a tier-2
    refill. BULL1 has non-empty pools in only 9 of 178 orgs (F4), so brigade-level
    replacements usually promote a regiment commander (tier 2) and the refill of
    that regiment often reaches the mint: expect BULL1 shifts after its first leader
    casualty.
  - Attribution, for each grind whose output differs from the T9a tip: rebuild a
    scratch copy (never committed) with the mint draw removed. If output then
    matches the T9a tip up to the first replacement line, and the remaining
    difference disappears when the old chain is restored, the delta is the chain.
    Name the first differing line, the casualty's org, the tier that fired and
    whether a mint drew.

- [ ] **Step 7: Commit.**

```sh
git add -- engine/src/rules/leader_replacement.h engine/src/rules/leader_replacement.cpp engine/src/rules/combat.h engine/src/rules/orders.cpp engine/src/shell/screens/battle_hud.cpp engine/tests/leader_replacement_test.cpp engine/tests/combat_severity_test.cpp engine/tests/combat_harness_test.cpp engine/CMakeLists.txt
git commit -m 'fix(rules): port the live leader replacement chain 00462e60 and its mint (#27)' -m 'Co-Authored-By: <implementer model> <noreply@anthropic.com>'
```

  Stage any corpus test whose literal changed by its explicit path, each with the
  attribution above in the evidence index.

### T9c — Drop the per-unit pool copy and the `assigned` flag

After T9b nothing reads `BattleUnit::leaderPoolIdx` or `LeaderState::assigned`;
`OrgState::poolIdx` and the derived referenced flag replace them.

- [ ] **Step 1: Remove.** `battle_state.h`: delete `leaderPoolIdx` (:50) and
  `assigned` (in `LeaderState`). `battle_state.cpp`: in `makeBattleUnit` keep
  `bu.orgIdx = roster.orgIndex(u);` and delete the pool-copy loop and its comment;
  in `buildBattleState` delete the `stampLeaders` lambda, its comment and its two
  calls (:205-223 at `9d2dd8a`). `save_file.cpp`: delete the `leaderpoolidx=` line
  from `writeUnit` and its `parseUnit` read, and the `assigned=` line from
  `writeLeader` and its `parseLeader` read (old files' keys are ignored as unknown
  keys, `save_file.h:31-34`). `battle_restore.cpp`: delete the pool loop (:41-42).
- [ ] **Step 2: Tests.** `save_file_test.cpp`: delete
  `confedUnit.leaderPoolIdx = {1, 0};` (:92) and the check at :181; replace the
  corruption at :262 with `[](auto& s) { s.state.orgs[0].poolIdx[0] = 9999; },`.
  `grep -rn 'leaderPoolIdx\|\.assigned\|assigned=' engine` must return nothing.
- [ ] **Step 3: Gates.** Count unchanged from T9b (**1434**); grinds byte-identical to the T9b
  tip. S9-2 for a removal: struct, writer, parser, fixture (the swapped pool value
  is gone with the field), equality (defaulted), `buildSaveGame` (whole-state
  copy) — record each.
- [ ] **Step 4: Commit.**

```sh
git add -- engine/src/rules/battle_state.h engine/src/rules/battle_state.cpp engine/src/shell/save_file.cpp engine/src/shell/battle_restore.cpp engine/tests/save_file_test.cpp
git commit -m 'refactor(rules): drop the per-unit leader pool copy and the assigned flag' -m 'Co-Authored-By: <implementer model> <noreply@anthropic.com>'
```

**T9 size check:** record `wc -l` for `combat.cpp` (falls by 134 in T9a, unchanged
after), `combat.h`, `leader_replacement.{h,cpp}`, `battle_state.{h,cpp}`,
`save_file.cpp`, `battle_hud.cpp` (unchanged count).

**T9 review focus:** spec reviewer walks every tier against Q9's predicate list and
the raw windows (`t1/laneC/raw_46*.txt`); quality reviewer checks the tier
functions stay file-local, `leader_replacement.h` never includes `combat.h`, no
stale "Tier A/B/C" or "APPROXIMATION (GH #27" text remains
(`rg -n 'Tier [ABC]|GH #27 stopgap|copied from the\s+outgoing' engine/src`), and the
mutation table was run against the full suite.

## Task 10: Close-out — notes, ledger audit, issue drafts, audits, final runs, PR

Modelled on Stage 14's Task 8 (`docs/superpowers/plans/2026-09-30-stage14-retreat-los-indirect.md:3622-3704`).

**Dispatch gate:** T9 approved and integrated. Docs author worktree
`/Users/aaymeloglu/git/cwg2/.claude/worktrees/stage15-t10` (no build needed for the
notes steps); the auditors use their own worktrees with their own builds.

**Files:** `re/notes/combat.md`, `re/notes/orders.md`, `re/notes/battlefield.md`
(:774-786), `re/notes/implementation.md`, this plan (close-out section appended at
the end of this file; part A's header gets a one-line pointer to it), the spec
(status line), `docs/superpowers/QUALITY-LEDGER.md`; directly stale comments in
files the stage touched, each with its ledger rows briefed first. Drafts (not
committed, not filed) under `/Users/aaymeloglu/git/cwg2/re/export/stage15-evidence/closeout/`.

- [ ] **Step 1: RE notes.**
  - `re/notes/combat.md`: append **"Stage 15 close-out (T10)"** recording, per
    lane, what is ported and where: ranged ladder `00490430` and feedback map
    `00490330` (T3, `rules/combat_eligibility.cpp`), worthiness `00464e50` (T4),
    melee ladder `00491260` with `004651c0`, the Charge rungs and the flank-probe
    confirm (T5), recursive search `0048a490`, the line-rule `d`, trapped handling
    and defender rout collapse (T6), attacker relocation `00498990` and the attacker
    collapse sites (T7), BRANCH/RANK and the leader fields (T8), the live chain
    `00462e60` with tiers, apply and mint (T9). Record the two owner-facing
    changes: the Stage 11 AI Charge fall-through is gone (part A decision 8) and
    the Stage 14 `00464e50` "indirect empty hex only" ruling is superseded (part
    A C2). List the standing deviations and
    bounds with their ledger rows: the Range 1 full-budget rule (Q2, Stage 13);
    the `0x67` question answered Yes for both seats; `+0x94` not modelled;
    off-board units not counted as referencing a leader; minted portrait drawn and
    discarded, no generated name; first-match BRANCH/RANK resolution; and part
    A/B's bounds (the unchecked attacker search). List what stays unported with
    its issue: `00497760`, melee attacker rout incl. `48cd95`, the exchange-2 rout
    pass, `LAB_0048f3ea` (#11). Replace contradicted history in place rather than
    leaving it: the Stage 6/11 leader-replacement text that cites `00424370` as the
    live chain and the "tiered-search internals stay unpinned" item, the Q9 table's
    `00408b70` "D" tags for `+0x80`/`+0x84`/`+0x88`/`+0x64` (now B, F3), and any
    "initial health 100" statement.
  - `re/notes/orders.md`: append **"Stage 15 close-out (T10)"** for the retreat
    search and relocation as implemented and the refusal-feedback map in the shell.
  - `re/notes/battlefield.md:778-783`: correct "a SCENARIO-EDITOR-only UI setting …
    that no code on the real battle-load path ever writes" — the scenario `level=`
    key writes it (`loader_ReadScfMetadata` `00471f80` stores `atoi` at struct
    `+0x834`, raw `472139..472163`; `0x4eb958 + 0x834 = 0x4ec18c`; 147 files
    level 2, 68 level 3, BULL1 2; `hist-gate-findings.txt` A3). Keep the port's
    Corps-level choice as a recorded deviation pending #42/Stage 16.
  - `re/notes/implementation.md`: in the Combat row add `rules/combat_eligibility.cpp`
    (attack ladders), `rules/leader_replacement.cpp` (leader chain, `combat.md`
    Q9/Q10) and `rules/retreat.cpp` (retreat search, `00498be0`, `00498990`); in the unresolved list drop "initial leader
    health" (now `.LDR` f10) and add "the routed unit's flee move `00497760`".

- [ ] **Step 2: Stale-text and size checks.** Run and inspect each hit in context:

```sh
wc -l engine/src/rules/combat.cpp engine/src/rules/combat_eligibility.cpp engine/src/rules/leader_replacement.cpp engine/src/rules/battle_state.cpp engine/src/shell/save_file.cpp engine/src/shell/screens/battle_screen.cpp engine/src/shell/screens/battle_hud.cpp engine/src/shell/screens/battle_screen_input.cpp engine/src/shell/screens/battle_screen_attack.cpp
rg -n 'Tier [ABC]|GH #27 stopgap|00424370|health=100|starts at 100|a port assumption|leaderPoolIdx|\bassigned\b' engine/src re/notes
rg -n 'APPROXIMATION|UNPINNED|unported' engine/src/rules/leader_replacement.cpp engine/src/rules/combat_eligibility.cpp engine/src/rules/combat.cpp
git diff --stat 51635ef..HEAD
```

- [ ] **Step 3: Ledger audit of the complete `51635ef..HEAD` diff (changed hunks,
  not just names).** Record a disposition per row and append **"Stage 15 close-out
  audit at `<head>`"**:
  - **S14-3:** PAID by T2's behaviour-neutral split (cite the commit); re-measure
    `combat_eligibility.cpp`.
  - **S14-2:** PAID by T2's options-struct fold (cite the commit); confirm the AI
    callers pass every field.
  - **S11-4:** re-measure `combat.cpp` (T2 and T9a both shrink it; it must not
    have grown net over the stage), `battle_screen.cpp`, `battle_hud.cpp` (T9b
    comments only); list the new owners with line counts
    (`combat_eligibility.cpp`, `leader_replacement.cpp`, `retreat.cpp`).
  - **S9-1:** PAID by T8b (cite the commit): six loops through
    `writeNumberedSections`/`parseNumberedSections`.
  - **S9-2:** T8b and T9c each touched all six points (cite the evidence lines).
  - **S7-6:** confirm `battle_restore.cpp:27-31` and `battle_state.cpp:61-64`
    unchanged in the diff, or the fold landed completely.
  - **S14-6:** add `engine/src/rules/leader_replacement.cpp` (includes `combat.h`
    for `unitClassOf`) to the row's file list.
  - **S8-7, S11-1:** confirm no third ratio caller and no new `calcAttackNumber`
    tail.
  - **File-list grep (Stage 14 lesson):**

```sh
E=/Users/aaymeloglu/git/cwg2/re/export/stage15-evidence/closeout
mkdir -p "$E"
git diff --name-only 51635ef..HEAD | sort > "$E/stage-files.txt"
rg -o '`(engine|docs|re)/[^`:( ]+' docs/superpowers/QUALITY-LEDGER.md | tr -d '`' | sed 's/:.*//' | sort -u > "$E/ledger-files.txt"
comm -12 "$E/ledger-files.txt" "$E/stage-files.txt"
```

    Brace paths in the ledger (`save_file.{h,cpp}`) do not match literally: expand
    them by hand from the list. The diff covers all three parts' tasks; also
    cross-check it against the union of the three parts' **Files** lists (part A's
    "file-structure map", part B's "File responsibilities after Part B", this
    part's T8/T9 Files) — a file a task's list names but the diff does not touch,
    or the reverse, is reported. Every intersecting row gets an explicit
    disposition, including "next touch" rows on test files (S7-14, S9-3, S9-5's
    `corpus_battle_test` half, S9-6).
  - **New WATCH rows** (IDs continue the S15 series after part A/B's):
    - Off-board units are not counted for the referenced flag
      (`leader_replacement.cpp` `referencedLeaders`; `00408b70` counts every `.UDT`
      row). Bound: their leader is also their org's commander (15,982/15,982), so a
      difference needs that leader promoted by tier 2 and then replaced again.
      Revisit if an oracle shows a tier-5 pick of such a leader.
    - The 41..60 Yes/No (`0x67`) is not asked; both seats get the AI's Yes
      (`leader_replacement.cpp` `rollLeaderCasualty`). Revisit with a mid-attack
      modal owner.
    - `.LDR` f15 / `+0x94` not modelled (no reader in the chain).
    - Tier-2 recursion has no depth guard, as in the original; shipped data cannot
      cycle (F4).
    - Minted leaders: portrait drawn and discarded, no name; the HUD draws no name
      or portrait for them (`battle_hud.cpp` :885-891, :1032-1041).
    - BRANCH/RANK first-match resolution vs `004a11e0`'s last match and zero
      default (note-only; ids unique as shipped).
    Part C's rows above are **S15-C1** (off-board units), **S15-C2** (`0x67` not
    asked), **S15-C3** (`+0x94`), **S15-C4** (no depth guard), **S15-C5** (minted
    portrait/name), **S15-C6** (first-match resolution), in that order. Add the
    rows parts A and B define, text verbatim from their plans:
    - **S15-A1** (part A decision 7): the flank rung's `local_4` analog — rung 9
      runs when the port's chosen approach path enters a friendly-occupied hex;
      the original runs it when no strict-stacking path exists. WATCH.
    - **S15-A2** (part A decision 4): `canAttackHex` is kept as a terrain-free
      partial ladder for its callers. WATCH.
    - **S15-A3** (proposed id; part A decision 9, accepted, which asks for a WATCH
      row): the port evaluates rung 8 (supply − Charge) inside `planAttack` before
      the `0x70` confirm; the original asks `0x70` first. WATCH.
    - **S15-B1..S15-B4**: part B "Close-out inputs for T10" table, verbatim
      (unchecked attacker search / assert aftermath; formation-0 return fire in
      the forward loop; d = 0 for the no-neighbour line; withdrawal callees
      `00403650`/`00494750` not ported).
    - Every further port bound a T2–T7 task recorded under "plan deviations".
  - **Owner-facing changes to earlier rulings** (record in the audit section and
    in the PR body, not as ledger rows): the Stage 11 AI Charge behaviour changed —
    a refused or auto-declined AI Charge now refuses the attack instead of falling
    through to an ordinary attack (part A decision 8 / C3; expect 2VICKS5 deltas);
    Andy's Stage 14 ruling "`00464e50` applies to indirect empty-hex targets only"
    is superseded by the Stage 15 spec (part A C2; T4 flipped
    `indirect_fire_test.cpp:178`).
  - **Stale spec items** to correct in the spec's status/amendment text (one
    sentence each, pointing to the binding text): the original task table (T0–T7)
    is replaced by the amendment table (T0–T10); Lane B's "six defender sites"
    means four wired sites (two are exchange-2 sites with no port pass) and the
    trapped branch ends with outcome code 5, not 2 (coordinator ruling on part B);
    Lane C "Tier 2 (health > 98)" reads as the amendment's ≥ 99; Lane C design item
    3's portrait/name clause resolved as "consumed and discarded" (part C decision
    7); Lane A design item 4's "`canAttackHex` … delegates" resolved as the
    terrain-free subset (part A C6); Lane A item 6's "the shell already resolves
    it" means `TurnController::isNight`, not `BattleModel::night` (part A C7).

- [ ] **Step 4: Draft the issue bodies and comments** (write each file; do not
  file). Full text:

  `closeout/issue-00497760-flee-move.md` — title "Port the post-rout flee move or
  surrender 00497760":

```markdown
`00497760` (`combat_DrlExecuteRetreatOrSurrender`) runs after every rout except a
trapped defender's, and the port has no counterpart.

**Callers (bytes):** after `00498be0` for a routed defender — a trapped defender
leaves with slot outcome 5 (`498e3b`), so the wrappers' `cmp [slot],2` guard skips
the call; inside `00498990` for a routed attacker (outcome 2 → `00497760(attacker, 1)`);
and from `00497f60` at half start (`497fb9`).

**Body (decompiler only, not yet byte-pinned):** a surrender/removal branch
(`00497eb0` test → `004974c0`, roster `+0xac` = 5); a flee-target path
(`00498810`/`00498710`, roster `+0xe4`/`+0xe8`); MP set to
`round(UNITTYPE.MP * _DAT_004ea540)`; a `state_ExecuteMoveOrder` flee move; supply
set to 0 during an attack; removal when no path exists.

**Port today:** a routed unit stays on the retreat-search destination (Stage 15
T6/T7); `orders.h:406-409` records the half-start sweep's use of
`resolveRetreatOrDestroy` as a stand-in. So a routed unit's final hex, and whether
a routed ranged attacker stays put, can differ from the original.

**Evidence:** `re/notes/combat.md` "Stage 15 T1 pins" Q6 and decision item 20;
`re/export/stage15-evidence/t1/`.

**Work:** pin `00497760`, `00497eb0`, `00498810`, `00498710` from bytes first;
then port it at the three call sites. Acceptance: tests for each branch (surrender,
flee move, no-path removal) and grind deltas attributed.
```

  `closeout/issue-melee-attacker-rout.md` — title "Melee attacker rout and retreat
  are unported (including the 48cd95 outcome quirk)":

```markdown
The melee wrappers resolve the attacker's own morale outcome; the port does not.

| Site (formation ← 0, outcome store) | Wrapper | Relocation |
|---|---|---|
| `48b3e2` / `48b403` (stores 2) | `0048aba0` exchange 1 | `00498990(0)` at `48b6cb`, guard `48b6c2` |
| `48cd6d` / `48cd95` | `0048c510` exchange 1 | `48d063`, guard `48d043` |

**Quirk (bytes):** at `48cd74` the attacker's `+0xac` gets
`[0x519e48 + 4*edi]` with `edi` still holding `g_ComboDefenderCount` from the
earlier loop (`48cc78..48cc88`): `[0x519e4c]` (attacker slot 1's outcome, set only
by counter-battery setup) with one defender, `[0x519e50]` (defender 0's
per-exchange accumulator) with two — not 2. Runtime values need a capture.

**Port today:** the melee attacker's outcome feeds only the morale/VP aggregate and
the CR 0x18 history term; there is no formation collapse, no `00498990`
relocation, no string 29 notice ("The attackers withdrew…") and no supply −2.

**Evidence:** `re/notes/combat.md` "Stage 15 T1 pins" Q6 (site table and quirk
paragraph), decision item 9.

**Work:** port the two exchange-1 attacker sites through the Stage 15 `00498990`
relocation; decide the quirk with a capture (oracle request, if code cannot settle
it).
```

  `closeout/issue-exchange2-rout.md` — title "The second melee exchange has no
  morale or rout pass":

```markdown
Both melee wrappers run a second exchange with its own rout sites; the port runs
one morale pass per attack.

| Site | Wrapper | Side |
|---|---|---|
| `48c121` | `0048aba0` exchange 2 | defender (formation collapse, `00498be0`) |
| `48dabc` | `0048c510` exchange 2 | defender |
| `48bfcd` / `48bff6` | `0048aba0` exchange 2 | attacker (`00498990` at `48c2cf`) |
| `48d986` / `48d9ad` | `0048c510` exchange 2 | attacker (`48dc76`) |

**Evidence:** `re/notes/combat.md` "Stage 15 T1 pins" Q6 and decision item 21.

**Work:** pin exchange 2's morale inputs, then add the pass after exchange 1 using
the Stage 15 collapse, search and relocation code. Depends on the melee
attacker-rout issue for the attacker sites.
```

  `closeout/issue-leader-casualty-prompt.md` — title "Ask the mid-attack leader
  casualty questions (00462cf0 modals 0x78 and 0x67)" (coordinator ruling):

```markdown
`00462cf0` runs while the attack resolves, right after the wound roll, and
presents the casualty before the replacement chain runs (raw
`re/export/stage15-evidence/t1/laneC/raw_462cf0.txt`; `re/notes/combat.md`
"Stage 15 T1 pins" Q9):

- health 1..40: modal `0x78`; sets `+0x94` and `+0x90`; replaces.
- health 0: modal `0x78`; sets `+0x94`; replaces.
- health 41..60: Yes/No modal `0x67`; sets `+0x94`; on Yes (6) sets `+0x90` and
  replaces; on No the wounded leader stays in command.
- The AI answers `0x67` with Yes (`00477660`, decompiler only).

**Port today (Stage 15):** no mid-resolution modal. The port shows its leader
notices after the attack (`presentAttackResult`, strings 14/15) and applies the
AI's Yes for both seats, so a human can never keep a leader at 41..60 health in
command. `+0x90` is written as on Yes; `+0x94` (`.LDR` f15) is not modelled (no
reader in the replacement chain). Ledger WATCH S15-C2, S15-C3.

**Work:** a modal owner that can pause `resolveAttack` at this point (or an
equivalent two-phase resolve), the `0x78`/`0x67` texts and buttons, the human No
path, and `+0x94` if a reader is found. Tests: each band, Yes and No, the AI seat.
```

  `closeout/issue-<gap>.md` — one per tier or rung gap a task recorded as
  "not portable with the data the port has" (part C records none: all six tiers
  and the apply step are ported). If none exist, write
  `closeout/no-gap-issues.md` saying so with the tasks checked.

  `closeout/comment-11-artillery-withdrawal.md`:

```markdown
Stage 15 T1 pinned `LAB_0048f3ea` as the defender's artillery withdrawal, the same
unported feature family as this issue (`re/notes/combat.md` "Stage 15 T1 pins" Q7):

- **Writer:** `00490430`, after its code-0 path (`LAB_00490bc9`), when the final hex
  holds a Range > 1 unit (`004911e0`) and no class 9/10 unit: modal `0x6a` (title
  string 388 "Artillery Retreat Question", body string 47 "Defender: Will you
  withdraw your artillery, while the bombardment is just startin'?"). IDYES sets
  `DAT_004f9ee0 = 1` (`490d0a`; 0 at `490d16`). When set, `490d20` skips the
  counter-battery question `0x6b` (string 389/50, `DAT_004f9ee4`). The AI answers
  with one `rng_RandCrt` draw: No when `(r*100) >> 15 < 0x60`, else Yes
  (`00477660`, decompiler only).
- **Readers in `0048e740`:** `48eac2` multiplies forward fire against a Range > 1
  defender by 0.25 (`4ea478`); `48edf2` is this issue's duel gate
  (`DAT_004f9ee4 != 0 && DAT_004f9ee0 == 0`); `48f3dc..48f3ea` sends the last
  Range > 1 defender with outcome 0 to `00498be0(unit, 0, 1)` — an ordinary retreat
  with no formation collapse and no `00497760`.
- The `48f3dc` test is outside `0048e740:196-291` (it runs whether or not the duel
  ran), but the modal, the 0.25 multiplier and the move are one feature. Port: none
  (`combat.cpp` only names the flag).
```

  `closeout/comment-42-history-research.md`:

```markdown
Stage 15 research for this issue (scheduled for Stage 16), from the raw bytes;
evidence in `re/export/stage15-evidence/` (`hist-gate-findings.txt`,
`hist-callsites-table.txt`, `hist-raw-*.txt`).

- **99 call sites** of `00467c80(unit, other, leaderIdx, kind)` (raw scan for
  `e8` rel32 to `0x467c80`, no pointer references), each with its gate:
  `hist-callsites-table.txt`.
- **Side-wide walk:** `00467a60(unit, self, brigade, division, corps, side)` adds to
  every roster unit `i` with `unit[i].side == org[unit.org].side` and roster
  `+0x98` (arrival turn) `== 0`: `side` always, `corps`/`division`/`brigade` when
  `i`'s org shares that ancestor id (raw compare, 99999 matches 99999), `self` for
  the unit itself; then `00467bb0` clamps to [-100, 100]. No morale refresh.
- **Term table:** depends on `kind`, the org level (of `other` when given) and
  `DAT_004ec18c`: value 2 uses levels 0/1/2 with corps/division terms; any other
  value uses levels 1/2/3 with division/brigade terms (the same numbers one echelon
  down; 65 emulated rows, 0 mismatches). Kinds −1/−2 read the casualty leader's live
  health (`+0x78 > 0`) and kinds 0/2 its `+0x70` (u8); Stage 15 now loads that
  health from `.LDR` field 10.
- **`DAT_004ec18c` = the scenario `level=` key:** `loader_ReadScfMetadata`
  (`00471f80`) stores `atoi` at struct `+0x834` (raw `472139..472163`), and the
  struct is `0x4eb958` (`0x4eb958 + 0x834 = 0x4ec18c`); `.SAF` load writes it too
  (`0040a990`). Corpus: 147 files level 2, 68 level 3; BULL1 2. Editor writers also
  exist. So the "no battle-load writer" claim in `battlefield.md` was wrong
  (corrected in the Stage 15 close-out); the port's Corps-level choice in
  `findFirstPlayerUnit` and the `ai_planner.cpp` `groupKey` level assumption both
  need revisiting with this key.
- **Per-turn decay `00467bf0`** (only caller `004bf710` at `4bf776`): for every unit
  of `g_CurrentPlayer` with history ≠ 0, `d = 4 * roundUp(h * 4.0 * 0.01)`
  (`00475280`), `d = min(|d|, |h|)`, `h -= sign(h) * d`. Not in the port.
```

  `closeout/pr-body.md` — title "Stage 15: attack rejection ladder, retreat search
  and leader replacement". Sections: **Summary** (one paragraph per lane, behaviour
  before → after); **Original evidence** (T1 pins Q1–Q13, this plan's F1–F5);
  **Tests and mutations** (counts per task from the evidence indexes, the mutation
  tables' outcomes); **Grinds, T0 → final** (the Step 7 table with each delta's
  task and cause); **Boundaries** (#42 → Stage 16, #11 with the withdrawal pin,
  `00497760`, melee attacker rout, exchange 2, the leader-casualty prompt, fog of
  war); **Changes to earlier behaviour or rulings** (the Stage 11 AI Charge
  fall-through removed, part A decision 8 / C3; the Stage 14 `00464e50` ruling
  superseded, part A C2); **Ledger** (Step 3
  dispositions and new rows); **New issues** (links once filed); then
  `Closes #41`, `Closes #39`, `Closes #38`, `Closes #27` on separate lines, and the
  attribution lines the filing session's instructions prescribe. Numbers come from
  the evidence indexes, never from this plan.

- [ ] **Step 5: Commit the close-out docs** by explicit path:

```sh
git add -- re/notes/combat.md re/notes/orders.md re/notes/battlefield.md re/notes/implementation.md docs/superpowers/QUALITY-LEDGER.md docs/superpowers/plans/2026-11-18-stage15-part-c-leaders-and-closeout.md docs/superpowers/plans/2026-11-18-stage15-part-a-common-and-attack-ladder.md docs/superpowers/specs/2026-11-18-cwg2-stage15-ladder-retreat-leaders-design.md
git commit -m 'docs: close out Stage 15 ladder, retreat search and leader replacement' -m 'Co-Authored-By: <author model> <noreply@anthropic.com>'
```

  Plus any directly stale code
  comment, staged by explicit path with its ledger rows.

- [ ] **Step 6: Whole-stage spec audit.** A fresh full-spec auditor reviews the whole
  `51635ef..HEAD` diff against the spec, its T1 amendments and this plan's three
  parts; builds independently with its own `_deps`; runs the shared gates (serial
  and parallel), the `[corpus]` filter, the four RE commands and all seven grinds;
  explains every grind delta against T0. Findings go to fresh scoped implementers
  and back through this audit.

- [ ] **Step 7: Whole-stage quality audit**, after the spec audit approves: a separate
  fresh auditor does the same runs and checks ledger folds (S9-1 helper used
  everywhere, S11-4 shrink, S7-6 untouched), layering (`leader_replacement.h` and
  `combat_eligibility` never include `combat.h` from headers that `combat.h`
  includes), mutation validity (each mutant failed at its named test, against the
  full suite), warnings, skips and preserved untracked files. Same fix loop.

- [ ] **Step 8: Final runs with T0-vs-final attribution.** On the approved head, in
  the auditor's worktree: shared gates serial and parallel (record the count:
  T0 was 1357), RE gates, all seven grinds. Build the table:

| Grind | T0 sha256 (baseline INDEX.md) | Final sha256 | Delta | Task and cause |
|---|---|---|---|---|

  Every changed row names the first differing line and the task whose evidence
  index already attributed it (T3–T9). A delta no task attributed blocks the PR.

- [ ] **Step 9: Coordinator steps — each needs Andy's go-ahead because it is
  outward-facing.** Delegate rebuilding the root checkout's play binary at the
  approved head without launching it. Then, after Andy approves:

```sh
gh issue create --title "Port the post-rout flee move or surrender 00497760" --body-file /Users/aaymeloglu/git/cwg2/re/export/stage15-evidence/closeout/issue-00497760-flee-move.md
gh issue create --title "Melee attacker rout and retreat are unported (including the 48cd95 outcome quirk)" --body-file /Users/aaymeloglu/git/cwg2/re/export/stage15-evidence/closeout/issue-melee-attacker-rout.md
gh issue create --title "The second melee exchange has no morale or rout pass" --body-file /Users/aaymeloglu/git/cwg2/re/export/stage15-evidence/closeout/issue-exchange2-rout.md
gh issue create --title "Ask the mid-attack leader casualty questions (00462cf0 modals 0x78 and 0x67)" --body-file /Users/aaymeloglu/git/cwg2/re/export/stage15-evidence/closeout/issue-leader-casualty-prompt.md
gh issue comment 11 --body-file /Users/aaymeloglu/git/cwg2/re/export/stage15-evidence/closeout/comment-11-artillery-withdrawal.md
gh issue comment 42 --body-file /Users/aaymeloglu/git/cwg2/re/export/stage15-evidence/closeout/comment-42-history-research.md
git push -u origin stage15
gh pr create --base main --head stage15 --title "Stage 15: attack rejection ladder, retreat search and leader replacement" --body-file /Users/aaymeloglu/git/cwg2/re/export/stage15-evidence/closeout/pr-body.md
gh pr checks --watch --interval 10
```

  Insert the new issue links into `pr-body.md` before `gh pr create`. Do not close
  #41/#39/#38/#27 directly; the PR closes them on merge. Verify the PR head equals
  the audited commit; await both CI checks in the foreground; fix failures through
  a scoped implementer and re-review. Andy squash-merges and decides whether to
  play-test (suggested: a leader casualty in BULL1, a night attack refusal, a
  flank-probe confirm).

## Stage 15 close-out (T10) — documentation checkpoint (2026-11-20)

Code checkpoint: `4234033` on `stage15`, cut from `main @ 51635ef`. T10 commits: `40b4932`
(code/test/comment touch), `4234033` (comment and `sav.md` wording), then the docs commit that
carries this section. T2–T9 each had a spec review and a separate quality review of the committed
head, with fix rounds re-reviewed before the next dispatch. History is linear; T2–T6 were
integrated under new hashes (task-branch hashes in the evidence indexes map as listed below).
The whole-stage spec audit, quality audit, final runs (Steps 6–8) and Step 9 are pending; they
record their own heads. Evidence: `re/export/stage15-evidence/<task>/INDEX.md` (local,
gitignored), T10 in `t10/INDEX.md`, drafts in `closeout/`.

### Task and review provenance

| Task | Commits on `stage15` (task-branch hash) | Tests at tip | Outcome |
|---|---|---|---|
| Design/plan | `70271e8`, `9d2dd8a`, `6b1fd14`, `6cfb6e9`, `fb08c30`, `3b51b26`; rulings `529db01`, `ff836e1`, `1d9a21d`, `47e5c0e`, `f5aa3df`, `99f03ca` | — | Andy approved the spec; rulings after each task bind later tasks |
| T0 baseline | none (`51635ef`) | 1357 | seven grinds recorded (`baseline/INDEX.md`) |
| T1 pins | `41670fb`, `878d99d`, `d057e51`, `d4c9c8d` | 1357 | Q1–Q13 in `combat.md`, `orders.md` |
| T2 split + options (S14-3, S14-2) | `4745e85` (`fa00f6b`), `57cd9e6` | 1357 | behaviour-neutral; 3/3 mutants killed |
| T3 ranged ladder, codes, table (#41) | `83e167b` (`372960b`), `3c8805a` (`0ef4166`), `371a4d5` (`de97afc`), `0f7764b` (`a8e4423`), `c03eddb` (`946c145`) | 1371 | 13a survives (argued equivalent) |
| T4 `00464e50` (#39) | `66e8c1b` (`f426072`), `c47e43d` (`b89bbff`) | 1378 | 10/10 + m11 killed |
| T5 melee ladder, flank, Charge rungs | `d36a241` (`1c8a376`), `7dcfd22` (`d22373f`), `bd012aa` (`db28be6`), `65f90b1` (`b0eef83`) | 1397 | 31 mutants; 19b killed in the fix round |
| T6 retreat search (#38) | `1650cf2` (`03a596c`), `d06296a` (`f6307ea`), `bff0e9f` (`038a433`), `f4454e0` (`968d318`), `23b68ad` (`382f210`) | 1413 | 17 + r1 mutants; MEMO-noaway survives (argued equivalent) |
| T7 attacker relocation `00498990` | `95cc8e6`, `8e73ec4`, `dd29052`, `f7c5f63`, `823c33e`, `78e3504` | 1421 | 21 + X1–X4 killed; decisions 9 and 16 superseded by bytes |
| T8 BRANCH/RANK, org/leader state, saves, health/side | `dcdf513`, `e57de59`, `a87d7d7`, `f8be0ad`, `863537a`, `2e3b6b5`, `020ec2f`, `22139e4` | 1441 | C3 survives (equivalent); 2VICKS5 delta attributed to the side source |
| T9 chain `00462e60`, mint, removals | `7886691`, `2247fb5`, `6c65a2b`, `2a0a88f`, `7ac8a4c`, `b3db854`, `df3bd87`, `96af6e6`, `dd59aee`, `45be2e7`, `ad80643`, `5b33716`, `a2acc7b`, `39a8023`, `64bec6b`, `bb28071` | 1471 | 71 + fix-round mutants; equivalents M10b, M22f, M24e, M24f; model vs port 26,664 runs, 0 mismatches |
| T10 close-out | `40b4932`, `4234033`, docs | 1471 | 0 warnings, serial and parallel green, RE checks green, grinds 31/31 identical to `t9/c/grinds` |

### Deviations from the plan text, folded in

- **Part B decision 9 superseded (T7 spec):** facing history is cleared only for a routed
  attacker (`00497760` `497d71` is the only clear); a withdrawing attacker keeps it.
- **Part B decision 16 superseded (T7 spec):** the flat −1 precedes the relocation; `supplyCost`
  is 1 for every resolved attack; the morale checks still read pre-cost supply (S15-B14).
- **Part B decision 12 replaced (T6):** an exact per-call memo keyed on (origin, away, budget).
- **Part C decision 3 amended (ruling 6 after T8):** save format version 2; a version-1 file is
  seeded only when it has no org table.
- **Part C decision 13 amended (T9 fix round):** the tier-2 refill has a port depth guard
  (`std::logic_error` past `orgs.size()`); the original is unbounded (S15-C4, S15-D18).
- **Part C decision 4 and F3 sharpened (T8/T9 reviews):** every id join is last-match
  (duplicate `.LDR` id 21012 in 18 files); `+0x80`/`+0x88` are derived by leader id;
  `LeaderState::id` added; a mint's id comes from `0041de30`; `00463600` installs the last row of
  the chosen id.
- **Removed units (T9 spec S1):** a unit with outcome 5 drops out of `orgHasUnit` and
  `referencedLeaders`, as `0046c670` + `00408b70` do; other `0046c670` callers unmapped (S15-D19).
- **Clamp (T9b, `2247fb5`):** the `0044aed0` [1,99] clamp sits in `leaderInfluenceValue`; changes
  only leaderless units (none shipped); grinds unchanged.
- **Per task (from each index's "Plan deviations"; details in the indexes):**
  - T2: cut ranges extended by a trailing blank line; 19 census sites matched by call.
  - T3: message codes show the modal only, never the hint strip (T3 review ruling; part A
    item 4 and DRAFTING DECISION 2 said modal and strip); red stub returned `""`; stale
    comments swept beyond the plan's list; open: hint-strip width for port-only texts, mutant
    13a.
  - T4: `kGateReadyStat` introduced in T4; screen test asserts the modal only;
    `formChangeUnitTypes()` hoisted (9009 Stack 0).
  - T5: D1 the flank precondition uses a real strict-stacking flood
    (`strictStackingMoveRange`) bounded by MP, not the "approach enters a friendly hex" stand-in
    (residual bounds in S15-A1; the fix round prices the entry step); D2 no attack refusal
    writes the hint strip; D3 one difficulty field after the fix round (`65f90b1`); D4
    `passDifficultyGate` sets 25; D6/D7 two extra cases; D8 flank fixture changed; D11
    attack-grind expectations changed.
  - T6: four functions moved (`retreatHexAdmits` too); the port adds an on-map test on fallback
    roots; maps resized (4×4 → 5×5, 3×3 → 4×4) where `00475620` now rejects the old
    destinations; the flank probe moved to `retreat.cpp`; exact memo (`23b68ad`).
  - T7: steps 1 and 2 admit through the full `004dca30` (`00475620` first), not bare admission;
    step 2's off-map skip is exact; `movement_internal.h` deleted; `combat_basics.h` created
    (S14-6); `kAttackersWithdrewText` in `presentation.h`.
  - T8: S9-2 fixture hole fixed before commit; red in two phases; `csvJoinInts` array overload;
    last-match org joins (`863537a`); seeded health re-based (`020ec2f`).
  - T9: `LeaderState::id`; the apply installs the last row of the id; `+0x88` in two steps;
    `004637e0` clears in the leader's last naming org; one last-match id map; the clamp in its
    own commit; `unitClassOf` to `combat_basics.h`; citation corrections (tier 2 `46351d`/`46352e`,
    tier 4 `463302`/`46330c`/`463312`); extra cases; T9b split into three commits.
- **Files outside the plan lists:** `movement_internal.h` deleted and `combat_basics.h` added
  (T7 folds); the rest are listed in the ledger audit.
- **Counts:** every task ended at "previous tip + N", with extra cases where rulings or mutants
  needed them (T3 fix rounds +2, T5 +2 and +4, T6 +2 memo cases, T7 fix +2, T8 fix +2, T9b nine
  over the plan's +9, T9c +2, T9 fix round +8); the per-task counts are in the indexes.

### Grinds, T0 → final (`baseline/` vs `t11/b16/grinds`, code at `2e53df7`; re-run at the docs head, 31/31 identical)

| Grind | T0 sha256 | Final sha256 | Delta | Task and cause |
|---|---|---|---|---|
| HARDEE1 unit 2021 seed 1 (stdout) | `9b7d95d7…` | `b5667b2c…` | line 4 (i=3) | audit fix `3a9056e`: Hall's found retreat rolls stat8 16 → 13, stat9 52 → 51, attackNumber 1.11 → 1.09; Vaughn's stat8 60 → 59 (later rolls of the same attack read the shifted stream, S15-B16); still stops at 3/8 |
| BULL1 unit 1000 seed 1 (stdout) | `8a65ef61…` | same | none | — |
| 3VICKS2 ai1 (log, ppm) | `619a1586…`, `affa7ab5…` | same | none | — |
| BULL1 ai0 (log, ppm) | `b4053aa8…`, `ad47b306…` | same | none | — |
| MALVER2 ai1 end1 (log, ppm) | `3e5cff96…`, `fb7e20bf…` | same | none | — |
| WASH2 ai1 end1 (log, ppm) | `15ebee68…`, `84a3cda3…` | same | none | — |
| 2VICKS5 ai0 end1 (log) | `6f1152d1d09011250b64d42bdcb74c28533ddf72fad69d857d5db2ef5de064b8` | `f71946bfbde6831d6bfb8af33af31c20d561e6e2ac5db4915ceeeb46568052a4` | from line 24 | T8c: leader side from f3 (line 24); T9b: the live chain (line 26); audit fix `3a9056e`: Burbridge's found-retreat rolls (line 26 stat9 54 → 53) and the shifted draws after them (lines 29, 30, 32, 33, 36) |
| 2VICKS5 ai0 end1 (ppm) | `3b0f85cda8b889d583e3ce2bdd405cef2eed22613d2037fda879fda9c10afd0c` | `de72500aa4bece81c7a5bf64381115a4ce1dbef2cc72f705516871c64fef24aa` | changed | T8c only |

All stdout of the five AI grinds is empty at both ends.

### Ledger

Dispositions and new rows: `docs/superpowers/QUALITY-LEDGER.md` "Stage 15 close-out audit at
`4234033`".

### Whole-stage audits and their fix round (2026-11-20)

The spec audit and the quality audit (Steps 6 and 7, both at `1f92c53`) returned APPROVED WITH
FIXES; evidence `re/export/stage15-evidence/audit-spec/`, `audit-quality/`, brief
`briefs/audit-fixes.md`.

| Part | Commits | Tests | Content |
|---|---|---|---|
| Lane B (`t11/INDEX.md`) | `c72f40c`, `f445a66`, `af71010` | 1473 | the `00498be0` found branch (supply −2, stat9 refresh, `0044d710`); units trapped by the current attack stay on the leader chain until it ends; S15-B16/B17 |
| The rest (`t10/INDEX.md`, `t10/fix1/`) | `3b2f9a0` seeding fidelity, `2ccc423` Q1/Q2 pins, `761e799` `canAttackHex`/`checkAttackMpCost` deleted, `e3e6ef4` S7-6 fold, `0c440f4` headless prefs / `unitTypeId` / `kNoneId`, `f767d35` transient-member guard, `6bda820` long lines and comment facts, then docs | 1469 | gates green; grinds 31/31 identical to `t9/c/grinds` |

Final round (re-audit at `43be0ae`): `3a9056e` ports the found branch's stat rolls
(`004671a0`/`00467340`), `4e4b26d` adds the end-to-end pending-removal case, `69847b6`/`9a92124` pin
the difficulty and time-of-day threading; 1473 tests; the rolls change the HARDEE1 seeded stdout
and the 2VICKS5 log (`t11/b16/attribution.md`). Not changed in Stage 15: the second-exchange gate
the spec audit found inverted (Stage 11; issue draft, high priority) and the difficulty-2 +15 term
of `00466b80` (S15-B16, issue draft).

### Where this part's Task 10 text was wrong or superseded

- Step 1 `battlefield.md:778-783`: the correction was already made at T1 (`41670fb`); T10 only
  marks the original reason as wrong in place.
- Step 1 "first-match BRANCH/RANK resolution" stands, but the leader rank index is first-match in
  the original too (`408eb2..408ec7`); only `004a11e0`'s BRANCH row and band indices are
  last-match (S15-C6).
- Step 3 S15-C1: extended — removed units drop out faithfully since `45be2e7`.
- Step 3 S15-C4 "no depth guard, as in the original": wrong after the T9 fix round; the row
  records the port guard.
- Step 3 S14-6 "add `leader_replacement.cpp` (includes `combat.h` for `unitClassOf`)": wrong;
  `unitClassOf` moved to `combat_basics.h` (`7886691`) and S14-6 is PAID (`95cc8e6`).
- Step 3 S7-6 "confirm unchanged": not unchanged — `battle_restore.cpp` was rewritten around
  the join; recorded as fired by touch, not folded.
- Step 3 S14-3/S14-2 "cite T2's commit": `4745e85` (the evidence index's `fa00f6b` is the
  task-branch hash).
- Step 4 `issue-00497760-flee-move.md` "Port today" cited `orders.h:406-409` and "Stage 15
  T6/T7": the routed defender stays on its search destination, a routed attacker on its
  `00498990` hex; the citation is now the `sweepRoutedUnitsForRally` comment.
- Step 4 melee draft "no string 29 … no supply −2": true for the melee attacker only; the
  ranged attacker has both since T7.
- Step 4 `issue-<gap>.md`: no tier or rung gap was recorded; `no-gap-issues.md` says so.
- Step 4 adds seven drafts the plan did not list (coordinator brief).
- Step 5's `git add` list omits `re/annotations/functions.d/combat.tsv`; added.

## Self-review (part C)

Spec coverage: Lane C data (T1 amendment "Data") → T8a/T8b; health from f10
(amendment "Leader health") → T8c; tiers, refill, bands, first-org rules, tier 5
flags, mint rank (amendment "Tier predicates") → T9b; trigger and `0x67` (amendment
"Trigger") → T9b with the "not presented" statement; S11-4 move → T9a; S9-2 → T8b,
T9c; spec tests (one per tier, order, refill, mint 50/50/50/99 and one draw, the
rewritten cap test at 70) → T9b; spec mutations (tier order, mint stats, RNG draw,
threshold) → T9b table; close-out content (spec T10 row) → T10.

Names used identically across tasks: `BranchRow`, `BranchTable`, `RankRow`,
`RankTable`, `branchEchelonSlot`, `kBranchEchelonSlots`, `parseBranchTable`,
`loadBranchTable`, `parseRankTable`, `loadRankTable`, `ScenarioSet::branches`/`ranks`,
`Roster::orgIndexById`/`branchIdOfUnitType`, `UnitRecord::attachedOrgId`,
`LeaderRecord::side`/`health`/`outOfAction`, `OrgRecord::u18`, `OrgState` and its
members, `BattleState::orgs`, `BattleUnit::orgIdx`, `LeaderState::branchId`/`rankId`/
`rankIdx`/`outOfAction`, `writeNumberedSections`/`parseNumberedSections`,
`writeOrg`/`parseOrg`, `selectAndReplaceLeader(BattleState&, int, Rng&)`,
`rollLeaderCasualty` (unchanged signature), `leaderHealthBand`.

## DRAFTING DECISIONS (for the coordinator to rule)

**Coordinator ruling (2026-11-18, binding; part A "Coordinator rulings"):** all 14
accepted. Added by the ruling: the unported `0x67` prompt and 41–60 Yes/No get a
T10 issue draft (`issue-leader-casualty-prompt.md`); the `spread.md` UNITTYPE
`+0x48` correction is in T8a Step 4.

1. **How the chain gets its data.** Snapshot, not threading: `loadScenarioSet` loads
   BRANCH/RANK into `ScenarioSet`; `buildBattleState` copies into each `OrgState`
   the casualty-org facts and its branch band at its own level for both sides, and
   into each `LeaderState` the rank id/index, branch and `+0x90`. The chain then
   reads only `BattleState`, so `resolveAttack`'s 74 call sites are untouched. The
   per-org band copy is exact because tiers 3 and 4 compare levels before the band
   test, so only the org's own level is ever indexed. Alternative: keep a BRANCH
   table in `BattleState` (saved as its own sections) and index it as the original
   does.
2. **Default `health` for hand-built records is 99** (`LeaderRecord` and
   `LeaderState`), the value of 412,890 corpus rows and of the mint. Alternative:
   keep 100 for hand-built fixtures (fewer comment edits, but the "port assumption"
   survives in the default).
3. **Saves stay version 1** with restore-time seeding of the org table and leader
   chain fields for files without `[org N]` sections (T8b Step 6). Alternative:
   bump to version 2 and reject older files with "unsupported save version".
4. **Leader `+0x84`/`+0x88` and `+0x80` are derived on demand**, not stored and
   saved per leader. Exact for every chain read (each `+0x88` read is for a leader
   an org names; the resolver's value is then the last naming org), and org ids are
   unique in shipped data. Alternative: store `orgIdx` and `referenced` in
   `LeaderState`, update them in `00463600`/the mint with a ported `00408b70`, and
   save them.
5. **Units dropped at load (off-board, arrival 0) do not count as referencing a
   leader.** Bound and WATCH row in T10. Alternative: keep their static leader
   indices in `BattleState` (one more saved vector).
6. **`+0x94` (`.LDR` f15) is not modelled and the `0x67` question is not asked**;
   both seats take the AI's Yes. Alternative: model `+0x94` for a future reader; add
   a mid-attack modal (out of the spec's scope).
7. **Mint portrait and name.** The draw is consumed and discarded and no name is
   generated, reading spec Lane C item 3 strictly: the port displays names and
   portraits only for `.LDR` leaders and deliberately shows nothing for a minted
   one (`battle_hud.cpp` :885-891, :1032-1041). Alternative: store the portrait id
   in `LeaderState` and teach the HUD to draw it (and generate
   `suffix + " Leader #n"`).
8. **Unresolved branch or rank ids** give empty bands (no tier 3/4/5 candidate) and
   a mint rank of 99999, where the original would read the zero-filled row 0 /
   index 0 (`004a11e0` last-match, no default). Shipped data always resolves.
9. **`loadScenarioSet` requires BRANCH.TXT and RANK.TXT**, as the original does,
   so six test data-directory writers gain two writes. Alternative: load them only
   if present.
10. **Tier functions are file-local** and tested through `selectAndReplaceLeader`
    and `rollLeaderCasualty`. Alternative: expose each tier for direct predicate
    tests.
11. **T8 side change sits in T8c with health**, because switching `LeaderState::side`
    to `.LDR` f3 changes the old Tier B for unreferenced leaders; T8b stays
    byte-identical.
12. **T9c is a separate removal commit** for `leaderPoolIdx` and `assigned` after the
    chain stops reading them. Alternative: remove them inside T9b.
13. **Tier-2 recursion has no depth guard**, as in the original; shipped data cannot
    cycle (each leader is named by at most one org but one, F4).
14. **The close-out section lives in this part** (where T10 is), with a pointer from
    part A's header. Alternative: put it in part A.

## Inconsistencies found while drafting

- `battle_restore.cpp:19` requires `state.leaders.size() == roster.leaders.size()`,
  so any save taken after a mint already fails to restore (latent since Stage 11).
  T8b fixes it.
- Q9's record table tags the `00408b70` offsets `+0x80`/`+0x84`/`+0x88`/`+0x64`
  "D"; the raw window (`plan-c/raw_408b70.txt`) makes them B (F3).
- `docs/formats/spread.md:49` calls UNITTYPE `+0x48` "unused/reserved"; `004a11e0`
  writes the BRANCH row index there (`4a1210`).
- The brief names `game_set.cpp` for the `.LDR` field additions; the `.LDR` parser
  is `roster.cpp` (`game_set.cpp` gains the BRANCH/RANK load and the Roster
  lookups).
- The chain needs `.ORG` field 18 (`00408b70` marks its leader referenced and
  gives him that org); neither the brief nor the spec lists it. T8b adds it.
- Spec Lane C "Tier 2 (health > 98)" and the amendment's "≥ 99" are the same test
  (`cmp 0x63; jl`).

## Name and file conflicts with parts A and B (checked against the final parts)

- **Leader block extent.** Part A's file map gives the T9 leader block as
  "~:1140-1293"; the moved block ends at `rollLeaderCasualty` (:1273).
  `leaderInfluenceValue` (:1275-1293) stays in `combat.cpp` (its callers and
  `leaderU7For` are there). Part C governs; part A's map should read ":1140-1273".
- **`.LDR`/`.ORG`/`.UDT` fields.** Part A's map lists "`.LDR` fields 3, 10, 14"
  for `roster.{h,cpp}`; part C also adds `.ORG` f18 (`OrgRecord::u18`) and `.UDT`
  f22 (`UnitRecord::attachedOrgId`), which the chain needs. An extension, not a
  conflict.
- **S7-6.** Part A says T9 must check `battle_hud.cpp:791-794` if it touches
  leader presentation. T9b edits only comment text at `battle_hud.cpp:885-888` and
  `:1032-1033`, not the :791-794 join, so S7-6 does not fire; the T9 reviewer
  confirms.
- **`combat_test_util.h`.** Part A adds `kGateReadyStat`, part B `fleeTerrain`;
  part C adds nothing to it (its fixture helpers stay local to
  `leader_replacement_test.cpp`, `battle_state_test.cpp`, `save_file_test.cpp`)
  and adds `kRankText`/`kBranchText` to `battle_screen_test_util.h` instead. No
  clash.
- **WATCH ids.** Parts A/B use S15-A1, S15-A2, S15-B1..B4; part C uses
  S15-C1..C6; part A decision 9 asks for a row without an id — T10 proposes
  S15-A3.
- **`LeaderInfluenceSlot` / `leaderInfluenceValue`** are read by part A's
  `004651c0` port; part C does not rename or move them (T9a moves only the leader
  replacement code). No conflict.
- **Test counts.** Part A ends T5 at 1388, part B at T6 1401 and T7 1407; part C:
  T8a 1416, T8b 1423, T8c 1425, T9a 1425, T9b 1434, T9c 1434 (each stated as
  "previous tip + N" in its step).

## Coordinator rulings added after T7 (2026-11-19, binding on T8–T10)

- **Base.** T8 is cut from `stage15` at the T7 integration (`78e3504` plus this
  docs commit): **1421 tests**. Every count in this part is "previous tip + N".
- **Hex ids.** `movement.h` now has public `hexColRow(hexId)` / `hexIdOf(col,row)`;
  `movement_internal.h` is gone. New code never composes `col * 100 + row` by hand.
- **Leaf readers.** `rules/combat_basics.h` holds `weaponIntCol`, `weaponIsIndirect`
  and `roundHalfAway`. If `unitClassOf` is all `leader_replacement.cpp` needs from
  `combat.h` (S14-6 row above), T9a moves `unitClassOf` into `combat_basics.h`
  when that is a verbatim move with no new include cycle, and includes that
  instead; otherwise it records why not.
- **Outcome codes.** Use `kOutcomeActive` / `kOutcomeRouted` / `kOutcomeRemoved`
  (`battle_state.h`) in source; tests pin the raw values.
- **`combat_invariants.h`.** The `supplyCost == 1` invariant is unconditional
  again; its tag `[RE combat.cpp:897-900]` is a dead line reference — whichever of
  T8b/T9 next edits that file changes it to `[RE 0048e740 48ed75..48ed95]`.
- **Leader clamp (WATCH S15-Q9).** T8c/T9b put the `0044aed0` [1,99] leader-slot
  clamp in the one accessor, not at call sites.
- **Comments** carry no process tags ("drafting decision", "ruling C5", task
  numbers) and no history narration; cite the original address.
- **Review shape.** T8 is implemented by one author as three commits (T8a, T8b,
  T8c), each with its own gates and grind comparison recorded under
  `re/export/stage15-evidence/t8/{a,b,c}/`; one spec review and one quality
  review cover the whole of T8.

## Coordinator rulings added after T8 (2026-11-20, binding on T9–T10)

T8 is integrated at `22139e4` (**1441 tests**). Counts below are "previous tip + N".
Grind reference from here on: `re/export/stage15-evidence/t8/c/grinds` (T8's
only grind delta was 2VICKS5; `t6/grinds/c5` is no longer the reference).

**Facts the T8 reviews established (bytes and corpus; evidence `t8-spec/`):**

- **Duplicate `.LDR` ids exist.** Id 21012 appears twice in 18 shipped files.
  `00408b70`'s org pass has no break (`408d3e`, `408d60`, `408d93`, back-edge
  `408dc5`): the org's commander / f18 / pool index is the LAST leader row with
  that id, and EVERY row with that id is marked referenced (`+0x80 = 1`) and
  given `+0x88`/`+0x84`. `OrgState` indices are already last-match
  (`makeOrgStates`, local `lastLeaderRow`). Decision 4's on-demand derivation
  therefore compares leader **ids**, not indices: a leader is referenced if any
  unit's leader, org commander, org f18 or pool slot carries his id; his org is
  the last org in index order naming his id (PEACH4H leader 3047: orgs 113 and
  397 → 397); a leader no org names has `+0x84` = `.LDR` f12 and `+0x88` = the
  first org with that id. `004637e0` finds the org through the leader's `+0x88`.
- **Fold S15-D10 in T9b:** move the last-match id→row map into one `Roster` /
  state accessor used by both `makeOrgStates` and the referenced derivation; no
  third map.
- **The per-unit pool copy is first-match** (`battle_state.cpp:57`) and disagrees
  with `OrgState::poolIdx` for a duplicated id until T9c removes it. T9b's chain
  reads `OrgState::poolIdx` only.
- **Writers to existing rows in the original:** `00462b80` leader health
  (`+0x78`, floor 0 at `462c7c`); `00462cf0` leader `+0x90`/`+0x94`; `00463600`
  org `+0x64` (`463630`), the new leader's `+0x84` (`463643`), the unit's `+0x6c`
  (`46366f`), then `00408b70` again (`4636a1`); `004637e0` pool id ← 99999
  (`46382b`; the stale resolved index is guarded by the id test at `4636dd`,
  `463817`, so `poolIdx = -1` is equivalent). Nothing writes side, branch, rank,
  org level, ancestors or f18 on an existing row. The restore check's mutable set
  (`withSavedMutables`) is already a superset; T9 adds to it only if it adds a
  stored field that play changes.
- **Seeded old saves:** an org's `commanderIdx` may differ from its unit's
  `leaderIdx` (old-port replacements). The chain must not assume they agree.
- **Sides.** The old derivation had 234k of 412k leaders on the wrong side (all
  Union marked Confederate; BULL1 74, not the 4 this plan assumed). **Every grind
  prediction in T9 is made against the T8 head.** 2VICKS5's T8 delta (old Tier B
  picking leaders 303/304, unit-less org commanders) is expected to move again at
  T9b, since tier 5 cannot take a referenced leader. Attribute every T9b grind
  delta leader by leader (casualty, tier, pick), as the T8 spec review did.

**Rulings:**

1. **T9a's first commit carries the T8 leftovers:** `battle_restore.cpp:48-49` and
   `docs/formats/sav.md:68-69` reworded ("an old save of a scenario with no
   `.ORG` rows is not seeded and is rejected if the scenario has leaders; no
   shipped scenario lacks `.ORG` rows"); `battle_state.cpp:92` comment above the
   statement (line > 120 cols); double blank line at
   `battle_state_test.cpp:345-346`; include order at `ai_turn_test.cpp:22`; and a
   restore corruption `s.state.leaders[1].side ^= 1` in "shared restore
   validates…" (reviewer mutant "side treated as mutable" survives today).
2. **T9a:** add an accessor (or rename) for `OrgRecord::parentOrgId`'s
   unit-type reading (S15-D5). Move `unitClassOf` to `combat_basics.h` if that is
   a verbatim move (ruling after T7).
3. **T9b — leader-slot clamp (S15-Q9).** The `0044aed0` [1,99] clamp
   (`44b197..44b209`) moves into the one accessor (`leaderInfluenceValue` or its
   successor) and the two call-site clamps (`combat.cpp:1067`,
   `combat_eligibility.cpp:96`) go. This changes only leaderless units (0 → 1 at
   `combat.cpp:43`, `:1142`, `:1184`, `:1359`), which exist only in hand-built
   fixtures (0 of 15,943 shipped units). Changed fixture expectations are listed
   and explained one by one; if any shipped-data grind byte moves because of the
   clamp, stop and report.
4. **T9b — out of scope, do NOT port (T10 issue drafts):** the health rescale of
   u6/u7/u8 (`0044b8b0`/`0044b8f0`, `stat * (100 + trunc((health − 99)/2)) /
   100`), the attached-org commander override in `0044aed0` (`.UDT` f22), and the
   neighbouring-echelon blend. Leave a port-bound comment at the accessor.
5. **T9b tests** include a Union-side replacement (no test covers Union candidate
   selection today) and a duplicated-id pool case.
6. **T9c — save version (amends decision 3).** T9c removes saved fields, so it
   bumps `kSaveFormatVersion` to 2. A version-1 file still loads: seeding runs iff
   the file is version 1 **and** has no org table (the T8 intermediate format —
   version 1 with org sections — is accepted unseeded, with the removed keys
   ignored). This replaces the emptiness inference (S15-D6). The static `[org N]`
   keys stay serialised this stage (S15-D7 is a WATCH row, not T9c work). Tighten
   `withSavedMutables(LeaderState)` to drop u6/u7/u8 if no test relies on them
   (S15-D11).
7. **Review shape** as for T8: one author, commits T9a / T9b / T9c each with its
   own gates and grind comparison under `re/export/stage15-evidence/t9/{a,b,c}/`;
   one spec review and one quality review for the whole of T9.
