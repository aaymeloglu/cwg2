# CWG2 Stage 15, Part B — Retreat Search and Attacker Relocation (T6, T7): Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Common rules live in part A.** The plan header, the dispatch and environment
rules (`SDKROOT`, own worktree and build directory, `CWG2_DATA`, foreground
builds), the shared gate commands, the mutation-check and grind-comparison
procedures, the ledger-obligations table and the commit conventions are in
`docs/superpowers/plans/2026-11-18-stage15-part-a-common-and-attack-ladder.md`
("Common" section). This part adds only Lane B: T6 (defenders, #38) and T7
(attackers, `00498990`). Every step below obeys part A's common section; where
this part names a command it is the part A command with a narrower filter.

**Goal:** Replace the port's away-sorted breadth-first `findRetreatHex` with a
faithful recursive port of `0048a490` mode 0, port `00498be0`'s trapped rule and
the wrappers' rout collapse for defenders (T6), and replace the port's attacker
search-or-destroy with `00498990`'s relocation (T7).

**Spec:** `docs/superpowers/specs/2026-11-18-cwg2-stage15-ladder-retreat-leaders-design.md`,
Lane B and "T1 amendments" (which govern). **Pins:** `re/notes/combat.md`
"Stage 15 T1 pins" Q4, Q5, Q6, Q8, Q13 (worktree `stage15-t1`, commits
`258e104`, `476e5a5`, `2e1c9b7`), plus the reviewer corrections in
`re/export/stage15-evidence/briefs/plan-drafter-common.md`. Raw windows:
`re/export/stage15-evidence/win_0048a490.txt`, `win_00498be0.txt`,
`win_004dca30.txt`, `t1/raw_498990.txt`, `t1-review/r_498990.s`.

**Dependency:** T2–T5 have landed. T2 moved the eligibility ladder
(`combat.cpp` ~:270-460 at `9d2dd8a`) into `combat_eligibility.cpp`, so every
`combat.cpp` line number below (quoted at `9d2dd8a`) is about 190 lower at
dispatch. **Locate code by function name**; the line numbers only say where to
look first.

---

## Lane B facts this part relies on (verbatim from the pins)

| Fact | Pin |
|---|---|
| Direction numbering = port `hexNeighbors` index (0 N, 1 NE, 2 SE, 3 S, 4 SW, 5 NW) | spec Lane B, `00474650` |
| `d` = `00434230(origin, away)`: first `004337d0` line entry, builder order, skipped entries included, that equals a `004747e0` neighbour of the origin (`00475620` bound); `count == 0` (origin == away) returns 0 after an assert; no match leaves 6 after an assert | Q5 |
| Mode-0 probe order d+3, d+2, d+4, d+1, d+5; `d` never probed; skip off-map (`[0,xsize) x [0,ysize)`) and `g_ComboAttackerHex`; first `004dca30(...,1)` admit returns | Q13 `0048a490` bullet, NOTES.md A |
| Fallback: a probed hex that failed the gate, occupancy exactly 1, occupant same side; after the five probes, recurse in probe order with away = current origin, budget − 1; first non-−1 wins; no visited set | Q13 |
| Budget: `0048ab80` pushes 10; entry with budget < 0 returns −1 (`48a53f`) | Q13 |
| `004dca30`: occupancy 2 → 0 (`4dcaa5`); lone occupant == mover → 1 before any terrain test (`4dcae8..4dcaf4`); else side must match (`4dcb05`), Stack pair; then `00415680(col,row,unit,flag,0)` | Q13 |
| `00498be0`: origin = `g_ComboDefenderHex`, away = `g_ComboAttackerHex`; result == unit `+0x8c` or (== defender hex and mode 0) → trapped; trapped: string 31 if `004748a0(defHex, attHex)` (adjacent) else string 33; removed (`004974c0`), `+0xac` = 5 (`498e1f`), slot outcome 5 (`498e3b`) | Q8, `win_00498be0.txt` 498cb8..498e7b |
| Defender rout sites `48b50e`, `48c121`, `48ce9d`, `48dabc`, `48e4a7`, `48f369`: on slot outcome 2, formation ← 0, (history calls), `+0xac` ← 2, then `00498be0` | Q6, reviewer correction |
| Attacker sites `48b3e2`, `48bfcd`, `48cd6d`, `48d986`, `48f450`; the attacker never uses `00498be0` | Q6 |
| `00498990`: own hex if `004dca30` admits (`4989d9`); else `d = 0..5` neighbours (`004747e0`) adjacent to the defender hex (`004748a0`) that admit, first wins (`4989eb..498a55`); else `+0xac` ← 2 and slot ← 2 (no formation write), mode-0 search `(attacker, attackerHex, defenderHex)`, result unchecked; −1 reaches the `combatrl.c` 0xc35 assert (`498af8`), aftermath undetermined | Q6, `r_498990.s` |

### Q6 site table → port (what T6/T7 wire)

| Original site | Port counterpart | Wired |
|---|---|---|
| `48b50e` (`0048aba0` ex. 1, defender) | `resolveAttack` defender loop → `resolveMoraleOutcome` (`combat.cpp:2391` at `9d2dd8a`), kMelee | T6 |
| `48c121` (`0048aba0` ex. 2, defender) | none: the port has no exchange-2 morale/retreat pass (`combat.cpp:2595-2620`) | no (filed at T10, spec "Not in this stage") |
| `48ce9d` (`0048c510` ex. 1, defender) | same call, kRearAttack | T6 |
| `48dabc` (`0048c510` ex. 2, defender) | none | no (same issue) |
| `48e4a7` (`0048dee0`, defender) | same call, kShortNoReturn | T6 |
| `48f369` (`0048e740`, defender) | same call, kRangedMutual | T6 |
| `48b3e2` (`0048aba0` ex. 1, attacker) | none: melee attacker rout is predictor-only (`:2260-2266`, `:2777`) | no — melee attacker rout is out of scope (owner ruling) |
| `48bfcd` (`0048aba0` ex. 2, attacker) | none | no — melee attacker rout and exchange 2, both out of scope |
| `48cd6d` (`0048c510` ex. 1, attacker; `48cd95` quirk store) | none | no — melee attacker rout out of scope; the quirk value is U |
| `48d986` (`0048c510` ex. 2, attacker) | none | no — melee attacker rout and exchange 2 |
| `48f450` (`0048e740`, attacker) | attacker block `combat.cpp:2634-2657` | T7 (T6 reaches it incidentally, see T6 Step 3) |

So four of the six defender sites and one of the five attacker sites are
wired; the other six have no port pass to attach a collapse to.

### Trapped units today versus Q8

| Q8 says | Port today (`9d2dd8a`) | Change |
|---|---|---|
| trapped when the result is the own hex or the defender hex | `combat.cpp:1901` `trapped = !hex \|\| *hex == unit.hexId` (the port's origin is the unit's hex, so the two tests coincide) | none (comment only) |
| string 31 when adjacent, 33 otherwise | `battle_screen.cpp:970-979` picks by `hexDistance(attackerHexIdAtStart, defenderHexIdAtStart) == 1` | none |
| removed | `evictUnit` (`combat.cpp:1953`) | none |
| `+0xac` = 5 | outcome code untouched (0, or 2 only on the found-rout branch) | **T6 stores 5** |
| strength to `0x7d0f98` (adjacent) / `0x7d0f90` (not) | both into `losses.eliminated` | none (DRAFTING DECISION 7) |

---

## File responsibilities after Part B

| File | Responsibility |
|---|---|
| `engine/src/rules/retreat.cpp` (new, T6) | `retreatHexAdmits` (`004dca30`), the `0048a490` mode-0 core, `00434230`, `findRetreatHex`, `resolveRetreatOrDestroy` (`00498be0`), `resolveMoraleOutcome` with the rout collapse; T7 adds `moraleCheck`, `chooseAttackerRelocation` and `relocateBrokenAttacker` (`00498990`) |
| `engine/src/rules/combat.h` | declarations for the above (they stay in `combat.h`, next to `findRetreatHex`'s current declaration, so no include changes anywhere) |
| `engine/src/rules/combat.cpp` | loses the family (T6 commit 1); T7 replaces the attacker block with two calls |
| `engine/tests/retreat_search_test.cpp` (new, T6) | all Lane B tests |
| `engine/tests/combat_test_util.h` | gains `fleeTerrain` (promoted from `retreat_admission_test.cpp`, second consumer) |

`retreatCheck` and `predictBreakOutcome` stay in `combat.cpp`, so ledger
S8-7's two "well-supported ratio" sites are untouched.

---

## Task 6: Lane B, defenders (#38) — recursive search, `d` by the line rule, trapped handling, defender rout collapse

**Dispatch gate:** T5 merged into `stage15`. Worktree
`/Users/aaymeloglu/git/cwg2/.claude/worktrees/stage15-t6`, branched from the
integrated tip after T5.

**Files:**
- Create `engine/src/rules/retreat.cpp`, `engine/tests/retreat_search_test.cpp`.
- Modify `engine/src/rules/combat.cpp` (cut `findRetreatHex`,
  `resolveRetreatOrDestroy`, `resolveMoraleOutcome`: `:1810-1983` at
  `9d2dd8a`), `engine/src/rules/combat.h` (comments and declarations
  `:1197-1253`), `engine/CMakeLists.txt` (`cwg2_rules` list `:38`,
  `cwg2_tests` list `:104`), `engine/tests/combat_test_util.h`,
  `engine/tests/retreat_admission_test.cpp` (`:27-49` local `fleeTerrain`,
  literals `:82`, `:189`, `:284`), `engine/tests/combat_morale_test.cpp`
  (`:340-381`, `:464-500`, `:954-958`), `engine/tests/attack_grind_test.cpp`
  (`:315-316`, comment only).

**Ledger:** S11-4 (combat.cpp must shrink: this task removes ~174 lines),
S8-7 (untouched: neither ratio site moves or changes), S11-1 (no
`calcAttackNumber` change), S9-2 (no new persisted field; the persisted
`outcomecode=` key gains the value 5, which the parser accepts unvalidated,
`save_file.cpp:154`), S14-1 (`retreatHexAdmits` carries the dead `TileInfoTable`
like its callee `retreatAdmits`; S14-1's trigger is a signature touch of
`moveCost`/`terrainEffectSum`/`AiMapContext`, not met), S14-7 (new code uses
`detail::hexColRow`, never a hand split).

### Step 1 — behaviour-neutral move of the retreat resolver family (own commit)

- [ ] **1.1** Create `engine/src/rules/retreat.cpp` with this header, then
  paste, **verbatim and in order**, the three definitions cut from
  `combat.cpp`: from `std::optional<int> findRetreatHex(const BattleState&
  state, int unitIdx, int awayFromHex,` through the closing brace of
  `MoraleOutcomeResult resolveMoraleOutcome(...)` (`:1810-1983` at
  `9d2dd8a`, ~1620-1793 after T2). `retreatHexAdmits` is **already present
  from T5** immediately before `findRetreatHex` (coordinator ruling on
  DRAFTING DECISION 1): cut it with them, and verify it is identical to the
  reference copy in Step 4.1 (signature, body, comments); any difference is a
  T5 deviation to report, not to fix silently here.

```cpp
#include "rules/combat.h"

#include <algorithm>
#include <array>
#include <optional>
#include <vector>

#include "rules/movement.h"
#include "rules/movement_internal.h"  // detail::hexColRow

// The retreat resolver family, moved out of combat.cpp (Stage 15 T6, ledger
// S11-4): findRetreatHex (0048a490), resolveRetreatOrDestroy (00498be0) and
// resolveMoraleOutcome (the wrappers' slot-outcome orchestration).
namespace cwg2 {
}  // namespace cwg2
```

  The three cut definitions go between the two `namespace cwg2` lines, in
  their current order, byte for byte (this is a pure move; Step 4 replaces
  their bodies). Only the edit in 1.2 differs from the cut text.

- [ ] **1.2** The one textual edit the move needs: `colOf`/`rowOf` are
  file-local to `combat.cpp` (`:33-34`, inside its first anonymous namespace).
  In the pasted `findRetreatHex`, replace

```cpp
    const int col = colOf(unit.hexId);
    const int row = rowOf(unit.hexId);
    const int awayCol = colOf(awayFromHex);
    const int awayRow = rowOf(awayFromHex);
```

  with

```cpp
    const auto [col, row] = detail::hexColRow(unit.hexId);
    const auto [awayCol, awayRow] = detail::hexColRow(awayFromHex);
```

  Nothing else changes. `hexDirection`, `routCheck` and `retreatCheck` are
  already public in `combat.h`; `hexNeighbors`, `hexDistance`,
  `retreatAdmits`, `stackPairAllowed`, `unitStackOf` come from `movement.h`.

- [ ] **1.3** `engine/CMakeLists.txt:38`: in the `add_library(cwg2_rules ...)`
  line, insert `src/rules/retreat.cpp ` immediately after
  `src/rules/combat.cpp ` (T2's `combat_eligibility.cpp` entry, wherever it
  sits, is untouched).

- [ ] **1.4** Build and run the full gates (part A common section), serial and
  parallel. Expected: warning-free; test count **unchanged from the T5 tip**;
  every test passes; all seven grinds byte-identical to the T5 tip (stdout,
  stderr, combat log, ppm).

- [ ] **1.5** Size check: `wc -l engine/src/rules/combat.cpp
  engine/src/rules/retreat.cpp`. Expected: combat.cpp = T5 tip − 174 (±2 for
  blank lines at the cut); retreat.cpp ≈ 190.

- [ ] **1.6** Commit:

```sh
git add -- engine/src/rules/retreat.cpp engine/src/rules/combat.cpp engine/CMakeLists.txt
git commit -m 'refactor(rules): move the retreat resolver family to retreat.cpp' \
  -m 'Behaviour-neutral (ledger S11-4): findRetreatHex, resolveRetreatOrDestroy and resolveMoraleOutcome move verbatim; declarations stay in combat.h.' \
  -m 'Co-Authored-By: <implementing model> <noreply@anthropic.com>'
```

### Step 2 — promote `fleeTerrain` to the shared fixture header (test-only, folded into the Step 4 commit)

- [ ] **2.1** `engine/tests/combat_test_util.h`: add `#include <array>` to the
  includes and append, inside `namespace cwg2::rules_test` after
  `makeUniformTransFx()` (`:177-181`):

```cpp
// {id, class, formation, Move, Flee}; Attack 1 (read only by resolveAttack's MP
// cost), Rest 1, every other numeric column 0. Promoted from
// retreat_admission_test.cpp (Stage 15 T6: retreat_search_test.cpp is the
// second consumer).
inline TerrFxTable fleeTerrain(const std::vector<std::array<int, 5>>& rows) {
    std::string tsv = kTerrFxHeader;
    for (const auto& r : rows) {
        std::vector<std::string> cells(29, "0");
        cells[0] = std::to_string(r[0]);
        cells[1] = "T";
        cells[2] = std::to_string(r[1]);
        cells[3] = std::to_string(r[2]);
        cells[4] = "T";
        cells[6] = std::to_string(r[3]);  // Move
        cells[9] = std::to_string(r[4]);  // Flee
        cells[8] = "1";                   // Attack (only resolveAttack's MP cost reads it)
        cells[11] = "1";                  // Rest
        cells[27] = "T";
        cells[28] = "T";
        for (size_t i = 0; i < cells.size(); ++i) tsv += (i ? "\t" : "") + cells[i];
        tsv += "\r\n";
    }
    return parseTerrFx(reinterpret_cast<const uint8_t*>(tsv.data()), tsv.size(), "TERRFX.TXT");
}
```

- [ ] **2.2** `engine/tests/retreat_admission_test.cpp`: delete the local
  `fleeTerrain` (`:28-49`, the comment line and the function). Its callers
  resolve to the promoted one through the existing `using namespace
  cwg2::rules_test;` (`:25`).

### Step 3 — failing tests

- [ ] **3.1** Create `engine/tests/retreat_search_test.cpp`:

```cpp
// Stage 15 Lane B: the original retreat search 0048a490 (mode 0), its admission
// gate 004dca30, 00498be0's trapped rule, the wrappers' rout collapse (T6) and
// the attacker relocation 00498990 (T7). Facts: re/notes/combat.md "Stage 15 T1
// pins" Q5, Q6, Q8, Q13. Literals were derived by hand from the probe order and
// cross-checked with re/export/stage15-evidence/retreat_sim.py (orig) and
// t1/dir434230_model.py (the 00434230 line rule) on the same 40x40 geometry.
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <initializer_list>
#include <optional>
#include <utility>
#include <vector>

#include "combat_test_util.h"
#include "corpus_util.h"
#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/spread.h"
#include "gamedata/terrfx.h"
#include "gamedata/tileinfo.h"
#include "rules/battle_state.h"
#include "rules/combat.h"
#include "rules/movement.h"
#include "rules_test_util.h"

using namespace cwg2;
using namespace cwg2::rules_test;

namespace {
constexpr int kInfantry = 0;   // makeUnitTypes() idx 0: 9001, class 1, Stack 1
constexpr int kArtillery = 4;  // idx 4: 9007, class 7, Stack 2 -- stack-compatible with infantry

// A uniform Grass board, 40x40 by default (xsize 40, the geometry the research
// models use), so (20,20) = 2020 has its whole neighbourhood on the map.
struct SearchBoard {
    SpreadTable types = makeUnitTypes();
    SpreadTable weapons = makeWeapons();
    ScenarioMap map = makeUniformMap(40, 40);
    TileInfoTable tiles = makeUniformTileInfo();
    TerrFxTable terrain = makeUniformTerrFx();
    TransFxTable trans = makeUniformTransFx();
    BattleState state;

    int add(int typeIdx, int hexId, int side, int formation = 1) {
        BattleUnit u;
        u.rosterIndex = int(state.units.size());
        u.side = side;
        u.hexId = hexId;
        u.unitTypeIdx = typeIdx;
        u.formation = formation;
        u.men = u.origMen = 100;
        u.supply = 6;
        return state.addUnit(u);
    }
    bool onMap(int hexId) const {
        const int c = hexId / 100, r = hexId % 100;
        return c >= 0 && c < map.info.xsize && r >= 0 && r < map.info.ysize;
    }
    // Unresolved terrain (u2 0): retreatAdmits refuses it, and an EMPTY blocked hex
    // is never a fallback root (occupancy 0).
    void block(int hexId) { setHexTerrain(hexRef(map, hexId), -1, tiles); }
    void block(std::initializer_list<int> ids) {
        for (int id : ids) block(id);
    }
    void open(int hexId) { setHexTerrain(hexRef(map, hexId), 1, tiles); }
    void blockNeighbours(int hexId) {
        for (const auto& [c, r] : hexNeighbors(hexId / 100, hexId % 100))
            if (onMap(c * 100 + r)) block(c * 100 + r);
    }
    void blockAllExcept(std::initializer_list<int> keep) {
        for (auto& h : map.hexes) setHexTerrain(h, -1, tiles);
        for (int id : keep) open(id);
    }
    std::optional<int> search(int unitIdx, int awayHex) const {
        return findRetreatHex(state, unitIdx, awayHex, types, map, tiles, terrain, trans);
    }
    bool admits(int unitIdx, int hexId) const {
        return retreatHexAdmits(state, unitIdx, hexId, types, map, tiles, terrain, trans);
    }
};

// A unit routCheck sends to kRout without reading terrain or weapons (the
// combat_morale_test.cpp "routCheck ... routs at the ratio gate" shape). Hand
// trace of combat.cpp routCheck: no leader -> breakPoint round(200*0.2-10) = 30;
// stat7 = stat8 = 10 < 30; combinedScore 0 + stat9 0 - 20 - 20 = -40 <= 89;
// class 1; organizationStrength(50,50,1000) = 391 over (10,10,100) = 11 -> 35.5 > 4.
void makeRouter(SearchBoard& b, int unitIdx, int opponentIdx) {
    b.state.units[size_t(unitIdx)].stat7 = b.state.units[size_t(unitIdx)].stat8 = 10;
    b.state.units[size_t(opponentIdx)].men = b.state.units[size_t(opponentIdx)].origMen = 1000;
    b.state.units[size_t(opponentIdx)].stat7 = b.state.units[size_t(opponentIdx)].stat8 = 50;
}
}  // namespace

TEST_CASE("0048a490 mode 0, open field: d+3 (straight back) wins for all six attacker directions, both "
          "column parities", "[stage15][retreat-search]") {
    // Q13: probe rows d+3, d+2, d+4, d+1, d+5. retreat_sim.py section 1, "orig".
    // The pre-Stage-15 away-sorted search gave 2121/2021/2019/2019/2019/2120 (even
    // origin) and 2220/2121/2119/2119/2119/2219 (odd origin).
    struct Row {
        int origin, d, attacker, expected;
    };
    const std::vector<Row> rows = {
        {2020, 0, 2019, 2021}, {2020, 1, 2120, 1921}, {2020, 2, 2121, 1920},
        {2020, 3, 2021, 2019}, {2020, 4, 1921, 2120}, {2020, 5, 1920, 2121},
        {2120, 0, 2119, 2121}, {2120, 1, 2219, 2020}, {2120, 2, 2220, 2019},
        {2120, 3, 2121, 2119}, {2120, 4, 2020, 2219}, {2120, 5, 2019, 2220},
    };
    for (const Row& r : rows) {
        INFO("origin=" << r.origin << " d=" << r.d);
        SearchBoard b;
        const int u = b.add(kInfantry, r.origin, 1);
        b.add(kInfantry, r.attacker, 0);
        REQUIRE(directionToward(r.origin, r.attacker) == std::optional<int>{r.d});
        CHECK(b.search(u, r.attacker) == std::optional<int>{r.expected});
    }
}

TEST_CASE("0048a490 mode 0, blocked ring: d+3, d+2, d+4, d+1, d+5 in turn, then trapped",
          "[stage15][retreat-search]") {
    // Attacker NE (d = 1) of an even origin: probes 1921 (SW), 2021 (S), 1920 (NW),
    // 2121 (SE), 2019 (N). The old search gave 2019 at the third step (it ranked the
    // two distance-1 hexes by index: N before SE).
    SearchBoard b;
    const int u = b.add(kInfantry, 2020, 1);
    b.add(kInfantry, 2120, 0);
    const std::vector<std::pair<int, std::optional<int>>> steps = {
        {1921, 2021}, {2021, 1920}, {1920, 2121}, {2121, 2019}, {2019, std::nullopt}};
    for (const auto& [blocked, expected] : steps) {
        b.block(blocked);
        INFO("after blocking " << blocked);
        CHECK(b.search(u, 2120) == expected);
    }
}

TEST_CASE("0048a490 fallback: a lone stack-incompatible friend is a root; a lone compatible friend is "
          "itself the destination", "[stage15][retreat-search]") {
    // research example E2b / E2c. Attacker N (d = 0); every other neighbour blocked.
    SECTION("incompatible friend (infantry on infantry): root, its own d+3 admits") {
        SearchBoard b;
        const int u = b.add(kInfantry, 2020, 1);
        b.add(kInfantry, 2019, 0);
        b.blockNeighbours(2020);
        b.add(kInfantry, 2021, 1);
        // Root 2021 is searched with away = 2020, so its d = 0 and its first probe is
        // 2022 (S). The old search gave 2122.
        CHECK(b.search(u, 2019) == std::optional<int>{2022});
    }
    SECTION("compatible friend (artillery, Stack 2): 004dca30 admits it, no recursion") {
        SearchBoard b;
        const int u = b.add(kInfantry, 2020, 1);
        b.add(kInfantry, 2019, 0);
        b.blockNeighbours(2020);
        b.open(2021);
        b.add(kArtillery, 2021, 1);
        CHECK(b.search(u, 2019) == std::optional<int>{2021});
    }
}

TEST_CASE("0048a490 fallback: a two-unit friendly stack is never a root", "[stage15][retreat-search]") {
    // research example E2: occupancy 2 fails 004dca30 (4dcaa5) and the occupancy == 1
    // root test, so the only way out is closed. The old search rooted it and gave 2122.
    SearchBoard b;
    const int u = b.add(kInfantry, 2020, 1);
    b.add(kInfantry, 2019, 0);
    b.blockNeighbours(2020);
    b.add(kInfantry, 2021, 1);
    b.add(kArtillery, 2021, 1);
    CHECK(b.search(u, 2019) == std::nullopt);
    const RetreatResolution r =
        resolveRetreatOrDestroy(b.state, u, 2019, MoraleOutcome::kRetreat, b.types, b.map, b.tiles, b.terrain, b.trans);
    CHECK(r.destroyed);
}

TEST_CASE("0048a490 own-hex loop: the search returns the unit's own hex and 00498be0 treats it as trapped, "
          "even though a later root had an exit", "[stage15][retreat-search]") {
    // research example E3. Friends F1 2021 (S) and F2 2121 (SE) are O's roots in that
    // order; F3 2221 is F2's. Root F1 (d 0) has only F2 as a root; F2 searched with
    // away = F1 (d 4) probes 2220 (blocked), 2120 (blocked), 2221 (F3, root), then 2020
    // = O, whose lone occupant is the mover (4dcae8..4dcaf4) -> returns O. O's second
    // root F2 -> F3 -> 2322 is never reached.
    SECTION("loop back to the origin") {
        SearchBoard b;
        const int u = b.add(kInfantry, 2020, 1);
        b.add(kInfantry, 2019, 0);
        b.blockNeighbours(2020);
        b.blockNeighbours(2021);
        b.blockNeighbours(2121);
        b.add(kInfantry, 2021, 1);
        b.add(kInfantry, 2121, 1);
        b.add(kInfantry, 2221, 1);
        CHECK(b.search(u, 2019) == std::optional<int>{2020});  // the old search gave 2322
        const RetreatResolution r = resolveRetreatOrDestroy(b.state, u, 2019, MoraleOutcome::kRetreat, b.types,
                                                            b.map, b.tiles, b.terrain, b.trans);
        CHECK(r.destroyed);
        CHECK_FALSE(r.retreated);
        CHECK(b.state.units[size_t(u)].men == 0);
        CHECK(b.state.units[size_t(u)].outcomeCode == 5);  // 498e1f
        CHECK(b.state.unitsAt(2020).empty());
        CHECK(b.state.losses.eliminated[1] == 100);
    }
    SECTION("E3b: without F1 the same board exits through F2 and F3 at 2322") {
        SearchBoard b;
        const int u = b.add(kInfantry, 2020, 1);
        b.add(kInfantry, 2019, 0);
        b.blockNeighbours(2020);
        b.blockNeighbours(2021);
        b.blockNeighbours(2121);
        b.add(kInfantry, 2121, 1);
        b.add(kInfantry, 2221, 1);
        CHECK(b.search(u, 2019) == std::optional<int>{2322});
    }
}

TEST_CASE("0048a490 depth budget: entry budget 10 at the origin, an exit beside the 10th friend is found and "
          "beside the 11th is not", "[stage15][retreat-search]") {
    // A straight chain of lone friends south of O, everything else blocked. Friend k
    // (hex 2020 + k) is entered with budget 10 - k; budget 0 still probes (48a53f
    // tests < 0), budget -1 returns -1 at entry.
    SECTION("10 friends, exit 2031 below friend 10 (budget 0)") {
        SearchBoard b;
        b.blockAllExcept({2031});
        const int u = b.add(kInfantry, 2020, 1);
        b.add(kInfantry, 2019, 0);
        for (int k = 1; k <= 10; ++k) b.add(kInfantry, 2020 + k, 1);
        CHECK(b.search(u, 2019) == std::optional<int>{2031});
    }
    SECTION("11 friends, exit 2032 below friend 11 (entered with budget -1)") {
        SearchBoard b;
        b.blockAllExcept({2032});
        const int u = b.add(kInfantry, 2020, 1);
        b.add(kInfantry, 2019, 0);
        for (int k = 1; k <= 11; ++k) b.add(kInfantry, 2020 + k, 1);
        CHECK(b.search(u, 2019) == std::nullopt);
    }
}

TEST_CASE("0048a490 below the root: a fallback can land beside the attacker (research example E4)",
          "[stage15][retreat-search]") {
    // Only O's d+1 flank 2120 holds a (lone, incompatible) friend. Root 2120 is
    // searched with away = O, so its d = 4: first probe 2219 (blocked), second 2119,
    // which neighbours the attacker. Faithful; the old search gave 2220.
    SearchBoard b;
    const int u = b.add(kInfantry, 2020, 1);
    b.add(kInfantry, 2019, 0);
    b.blockNeighbours(2020);
    b.add(kInfantry, 2120, 1);
    b.block(2219);
    CHECK(b.search(u, 2019) == std::optional<int>{2119});
    CHECK(hexDistance(2119, 2019) == 1);
}

TEST_CASE("0048a490: the attacker hex stays excluded below the root even when empty and admissible",
          "[stage15][retreat-search]") {
    // The melee attacker is lifted off its hex before the defender loop (004974c0,
    // Q6), so g_ComboAttackerHex can be empty. Root 2120 (d 4) probes 2219, 2119, 2220
    // (blocked), then 2019 = the attacker hex: skipped, not admitted; then 2121
    // (blocked). Without the exclusion the result would be 2019.
    SearchBoard b;
    const int u = b.add(kInfantry, 2020, 1);
    b.blockNeighbours(2020);
    b.blockNeighbours(2120);
    b.open(2019);
    b.add(kInfantry, 2120, 1);
    CHECK(b.search(u, 2019) == std::nullopt);
}

TEST_CASE("00434230 for a non-adjacent attacker: d comes from the LOS line; the facing hex is never probed",
          "[stage15][retreat-search]") {
    // Q5. 2020 -> 2122 (dc = da = 1, a same-sign vertex line): buildLosLine gives
    // (21,22) skipped, (21,22), spine (20,21), spine (21,21); the first entry that
    // neighbours 2020 is (20,21), so d = 3 (S) even though SE 2121 is equally close
    // (a lowest-index tie-break would pick d = 2). Probes: 2019, 1920, 2120, 1921,
    // 2121. dir434230_model.py and retreat_sim.py (d0 = 3) agree.
    SECTION("open field: first probe N") {
        SearchBoard b;
        const int u = b.add(kInfantry, 2020, 1);
        b.add(kInfantry, 2122, 0);
        CHECK(b.search(u, 2122) == std::optional<int>{2019});
    }
    SECTION("N, NW, NE, SW blocked: d+5 = SE 2121 (d = 2 would give 2021)") {
        SearchBoard b;
        const int u = b.add(kInfantry, 2020, 1);
        b.add(kInfantry, 2122, 0);
        b.block({2019, 1920, 2120, 1921});
        CHECK(b.search(u, 2122) == std::optional<int>{2121});
    }
    SECTION("only the facing hex S is open: never probed, trapped (the old search gave 2021)") {
        SearchBoard b;
        const int u = b.add(kInfantry, 2020, 1);
        b.add(kInfantry, 2122, 0);
        b.block({2019, 1920, 2120, 1921, 2121});
        CHECK(b.search(u, 2122) == std::nullopt);
    }
}

// The single "004dca30 order" case (coordinator ruling C5): T5 introduced it in
// attack_ladder_test.cpp under this title; T6 moves it here (Step 3.3a) with this
// SearchBoard fixture, keeping the title so part A's mutants 16/17 still name it.
TEST_CASE("retreatHexAdmits ports 004dca30 flag 1 (Part B's helper, introduced by T5)",
          "[stage15][retreat-search]") {
    SearchBoard b;
    b.map = makeUniformMap(5, 5);
    const int u = b.add(kInfantry, 202, 0);
    b.block(202);
    CHECK(b.admits(u, 202));            // 4dcae8..4dcaf4: own occupant, terrain never read
    CHECK(b.admits(u, 203));            // empty, Flee 3
    b.block(103);
    CHECK_FALSE(b.admits(u, 103));      // empty, unresolved terrain
    b.add(kInfantry, 302, 1);
    CHECK_FALSE(b.admits(u, 302));      // 4dcb05: lone enemy
    b.add(kInfantry, 201, 0);
    CHECK_FALSE(b.admits(u, 201));      // same Stack
    b.add(kArtillery, 102, 0);
    CHECK(b.admits(u, 102));            // compatible friend on Flee-3 ground
    b.add(kArtillery, 303, 0);
    b.block(303);
    CHECK_FALSE(b.admits(u, 303));      // compatible friend, but 00415680 refuses
    b.add(kInfantry, 101, 0);
    b.add(kArtillery, 101, 0);
    CHECK_FALSE(b.admits(u, 101));      // 4dcaa5: occupancy 2
    CHECK_FALSE(b.admits(u, 502));      // off the 5-wide map: no units, no terrain
}

TEST_CASE("Rout collapse precedes the search: formation 0 changes which neighbour admits",
          "[stage15][retreat-search]") {
    // Q6: formation <- 0 and outcome code <- 2 BEFORE 00498be0. Class 1 Grass: Flee 3
    // in formation 0, Flee 0 in formation 1; hex 203 carries a TMD Flee +1, so it
    // admits in both formations. Attacker E (d = 1): d+3 = 103 admits only after the
    // collapse; without it the search would take d+2 = 203.
    SearchBoard b;
    b.map = makeUniformMap(5, 5);
    b.terrain = fleeTerrain({{1, 1, 0, 3, 3}, {1, 1, 1, 3, 0}});
    b.map.terrainMods = {TerrainMod{{0, 1, 0, 0, 0}}};
    hexRef(b.map, 203).terrModIdx = 0;
    const int u = b.add(kInfantry, 202, 0, /*formation=*/1);
    const int opp = b.add(kInfantry, 302, 1);
    makeRouter(b, u, opp);
    REQUIRE(routCheck(b.state, u, opp, b.types) == MoraleOutcome::kRout);
    REQUIRE_FALSE(retreatAdmits(b.state.units[size_t(u)], b.types, b.map, b.tiles, b.terrain, b.trans, 103));
    REQUIRE(retreatAdmits(b.state.units[size_t(u)], b.types, b.map, b.tiles, b.terrain, b.trans, 203));

    const MoraleOutcomeResult out =
        resolveMoraleOutcome(b.state, u, opp, 302, b.types, b.weapons, b.terrain, b.trans, b.tiles, b.map);
    CHECK(out.kind == CombatOutcomeKind::kRout);
    CHECK(out.retreatHexId == 103);
    CHECK(b.state.units[size_t(u)].hexId == 103);
    CHECK(b.state.units[size_t(u)].formation == 0);
    CHECK(b.state.units[size_t(u)].outcomeCode == 2);
}

TEST_CASE("Trapped defender: removed with outcome code 5; a rout still collapses first, a retreat does not",
          "[stage15][retreat-search]") {
    SECTION("rout: formation-0 Flee is unresolved, so the collapsed unit is trapped") {
        SearchBoard b;
        b.map = makeUniformMap(5, 5);
        b.terrain = fleeTerrain({{1, 1, 1, 3, 3}});  // no formation-0 row: unresolved after the collapse
        const int u = b.add(kInfantry, 202, 0, /*formation=*/1);
        const int opp = b.add(kInfantry, 302, 1);
        makeRouter(b, u, opp);
        const MoraleOutcomeResult out =
            resolveMoraleOutcome(b.state, u, opp, 302, b.types, b.weapons, b.terrain, b.trans, b.tiles, b.map);
        CHECK(out.kind == CombatOutcomeKind::kSurrenderDestroy);
        CHECK(out.retreat.destroyed);
        CHECK(b.state.units[size_t(u)].formation == 0);    // the collapse ran (it is before the search)
        CHECK(b.state.units[size_t(u)].outcomeCode == 5);  // 498e1f overwrites the 2
        CHECK(b.state.units[size_t(u)].men == 0);
        CHECK(b.state.unitsAt(202).empty());
        CHECK(b.state.losses.eliminated[0] == 100);
    }
    SECTION("retreat: no collapse, still code 5 on removal") {
        SearchBoard b;
        b.map = makeUniformMap(5, 5);
        b.terrain = fleeTerrain({{1, 1, 1, 3, 0}});
        const int u = b.add(kInfantry, 202, 0, /*formation=*/1);
        b.add(kInfantry, 302, 1);
        const RetreatResolution r = resolveRetreatOrDestroy(b.state, u, 302, MoraleOutcome::kRetreat, b.types,
                                                            b.map, b.tiles, b.terrain, b.trans);
        CHECK(r.destroyed);
        CHECK(b.state.units[size_t(u)].formation == 1);
        CHECK(b.state.units[size_t(u)].outcomeCode == 5);
    }
}

TEST_CASE("00475620 before 004dca30 (ruling C5): a hex in the port's map but outside the original's playable "
          "area (last column, last row, odd column row 0) is neither a destination nor a root",
          "[stage15][retreat-search]") {
    // originalHexOnMap: col <= W-2, row <= H-2, odd col => row >= 1. On 40x40 the
    // last column is 39 and the last row 39. Without the check the first literal of
    // each section would be the rejected hex.
    SECTION("last column: origin 3820, attacker NW 3720 (d 5); 3921 and 3920 skipped -> S 3821") {
        SearchBoard b;
        const int u = b.add(kInfantry, 3820, 1);
        b.add(kInfantry, 3720, 0);
        CHECK(b.search(u, 3720) == std::optional<int>{3821});
    }
    SECTION("last row: origin 2038, attacker N 2037 (d 0); 2039, 2139, 1939 skipped -> NE 2138") {
        SearchBoard b;
        const int u = b.add(kInfantry, 2038, 1);
        b.add(kInfantry, 2037, 0);
        CHECK(b.search(u, 2037) == std::optional<int>{2138});
    }
    SECTION("odd column row 0: origin 2000, attacker S 2001 (d 3); N off map, 1900 and 2100 skipped -> SW 1901") {
        SearchBoard b;
        const int u = b.add(kInfantry, 2000, 1);
        b.add(kInfantry, 2001, 0);
        CHECK(b.search(u, 2001) == std::optional<int>{1901});
    }
    SECTION("a lone friend on 2100 (odd column row 0) is not a root") {
        // Without the check 2100 would be a root (lone same-side, same Stack) and its
        // d+4 probe 2200 would admit.
        SearchBoard b;
        const int u = b.add(kInfantry, 2000, 1);
        b.add(kInfantry, 2001, 0);
        b.block({1900, 1901, 2101});
        b.add(kInfantry, 2100, 1);
        CHECK(b.search(u, 2001) == std::nullopt);
    }
}

TEST_CASE("Away hex == origin (the half-start forced retreat): d = 0, so N is never probed",
          "[stage15][retreat-search]") {
    // PORT BOUND (DRAFTING DECISION 4, WATCH S15-B5): sweepRoutedUnitsForRally
    // (orders.cpp:734) stands in for the unported 00497760 and passes the unit's own
    // hex; the port then uses Q5's count == 0 value d = 0. Not an original behaviour.
    // Probes: 2021, 2121, 1921, 2120, 1920.
    SECTION("open field: S") {
        SearchBoard b;
        const int u = b.add(kInfantry, 2020, 1);
        CHECK(b.search(u, 2020) == std::optional<int>{2021});  // the old search gave 2019
    }
    SECTION("only N open: trapped") {
        SearchBoard b;
        const int u = b.add(kInfantry, 2020, 1);
        b.block({2021, 2121, 1921, 2120, 1920});
        CHECK(b.search(u, 2020) == std::nullopt);
    }
}

TEST_CASE("HARDEE1 Hall's Bde (2021) at 6856 retreats straight back from 6855 to 6857",
          "[corpus][stage15][retreat-search]") {
    // The HARDEE1 grind teleports Vaughn's Bde (1015, at 6658) to the first empty
    // neighbour of 6856 in direction order (attack_grind.cpp:141-155): 6855 (N), so
    // d = 0 and the first probe is 6857 (S): u2 33025 = Grass+Road+Tree, Flee
    // 3+0+2 = 5 for class 1 formation 1. The old search took 6957 (SE, u2 32769).
    // Both hexes have elevation 5 and terrain Morale 0, so the grind's printed
    // attackNumber is unchanged (attack_grind.cpp:207-208 re-reads the moved hex).
    const auto root = test::corpusDataRoot();
    if (!std::filesystem::exists(root / "CWG2DATA")) SKIP("game data not present at " + (root / "CWG2DATA").string());
    const GameDataPaths paths{root / "CWG2DATA"};
    const auto types = loadSpreadTable(paths.spreadDir() / "UNITTYPE.TXT");
    const auto tiles = loadTileInfo(paths.spreadDir() / "TILEINFO.TXT");
    const auto terrain = loadTerrFx(paths.spreadDir() / "TERRFX.TXT");
    const auto trans = loadTransFx(paths.spreadDir() / "TRANSFX.TXT");
    const ScenarioSet set = loadScenarioSet(paths, findScenarioManifestByStem(paths, "HARDEE1"));
    BattleState state = buildBattleState(set);
    const auto byRoster = [&](int id) {
        for (size_t i = 0; i < state.units.size(); ++i)
            if (set.roster.units[size_t(state.units[i].rosterIndex)].id == id) return int(i);
        return -1;
    };
    const int hall = byRoster(2021);
    const int vaughn = byRoster(1015);
    REQUIRE(hall >= 0);
    REQUIRE(vaughn >= 0);
    REQUIRE(state.units[size_t(hall)].hexId == 6856);
    REQUIRE(state.units[size_t(hall)].formation == 1);
    REQUIRE(state.unitsAt(6855).empty());
    state.moveUnit(vaughn, 6855);
    CHECK(findRetreatHex(state, hall, 6855, types, set.map, tiles, terrain, trans) == std::optional<int>{6857});
}
```

- [ ] **3.2** `engine/CMakeLists.txt:104`: in `add_executable(cwg2_tests ...)`,
  insert `tests/retreat_search_test.cpp ` immediately after
  `tests/retreat_admission_test.cpp `.

- [ ] **3.3** `retreatHexAdmits` is **already present from T5** (declaration
  in `combat.h` immediately before `findRetreatHex`, definition moved into
  `retreat.cpp` by Step 1). Verify that both are identical to the reference
  copies below (the declaration) and in Step 4.1 (the definition); report any
  difference as a T5 deviation. No red stub is needed: the helper is already
  final (part A T5 Step 1 used Part B's red stub only for its own red build).
- [ ] **3.3a** Test placement (ruling C5: one "`004dca30` order" case). T5
  added "retreatHexAdmits ports 004dca30 flag 1 (Part B's helper, introduced
  by T5)" to `engine/tests/attack_ladder_test.cpp` on its `infantryVsInfantry`
  fixture. **Delete that test case from `attack_ladder_test.cpp`** (the whole
  `TEST_CASE` block; nothing else in that file references it) and keep the
  same-titled case of Step 3.1 in `retreat_search_test.cpp`: it asserts every
  check T5's case does (empty Flee 3, unresolved terrain, own hex on
  unresolved terrain, lone enemy, same Stack, compatible friend, occupancy 2)
  plus a compatible friend on refused terrain and an off-map id. Net test
  count change from the move: 0. It is green from the start (the helper is
  final) and stays the guard for part A's mutants 16/17 and this part's M13.

Reference copy of the declaration (as T5 lands it):

```cpp
// 004dca30(col, row, unit, 1): may `unitIdx` end a retreat in `hexId` -- or,
// for the melee ladder's mode != 0 flank probe (T5), stand there? Q13 order:
// occupancy 2 refuses (4dcaa5); a lone occupant that IS the unit admits before
// any terrain test (4dcae8..4dcaf4); another lone occupant must share the
// unit's side (4dcb05) and pass stackPairAllowed; then the Flee rule,
// retreatAdmits (00415680 flag 1). No bounds or attacker-hex test here: an
// off-map id holds no units and retreatAdmits refuses it.
bool retreatHexAdmits(const BattleState& state, int unitIdx, int hexId, const SpreadTable& unitTypes,
                      const ScenarioMap& map, const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                      const TransFxTable& transFx);
```

- [ ] **3.4** Build; run `./engine/build/cwg2_tests '[stage15][retreat-search]'`
  and `CWG2_DATA=/Users/aaymeloglu/git/cwg2/iso ./engine/build/cwg2_tests
  '[corpus][stage15][retreat-search]'`. Expected red (first failing assertion
  per case, old values in brackets):

| Test | First failure |
|---|---|
| open field | origin 2020 d 0: `2121 == 2021` |
| blocked ring | after blocking 1920: `2019 == 2121` |
| lone friend | incompatible section: `2122 == 2022` |
| two-unit stack | `2122 == nullopt` |
| own-hex loop | `2322 == 2020` (E3b passes) |
| depth budget | **passes** (the old 10-ring flood reaches the same depth; this case guards the budget, mutants M9/M10) |
| E4 | `2220 == 2119` |
| attacker hex excluded | `2019 == nullopt` |
| non-adjacent | facing-only section: `2021 == nullopt` (the other two sections pass) |
| `retreatHexAdmits ports 004dca30 flag 1` (moved) | **passes** (helper already final from T5) |
| 00475620 edge | last-column section: `3921 == 3821` (the old search, like T6 without the C5 line, takes the rejected hex) |
| rout collapse | `out.retreatHexId`: `203 == 103` |
| trapped | rout section: `out.kind` is kRetreat-or-kRout, not kSurrenderDestroy; retreat section: `outcomeCode 0 == 5` |
| away == origin | open section: `2019 == 2021` |
| HARDEE1 (corpus) | `6957 == 6857` |

  Record the red log. A compile error or a REQUIRE failure in a precondition
  is not an acceptable red.

### Step 4 — implementation

- [ ] **4.1** `retreat.cpp`: replace the whole file with the final version
  below (the moved `findRetreatHex`, `resolveRetreatOrDestroy` and
  `resolveMoraleOutcome` bodies are replaced; `retreatHexAdmits` is T5's
  code, reproduced verbatim as the reference copy; the `<algorithm>` include
  goes because nothing sorts or finds any more).

```cpp
#include "rules/combat.h"

#include <array>
#include <optional>
#include <vector>

#include "rules/indirect_fire.h"      // originalHexOnMap (00475620)
#include "rules/los.h"                // buildLosLine (004337d0)
#include "rules/movement.h"
#include "rules/movement_internal.h"  // detail::hexColRow

// The retreat resolver family (Stage 15 Lane B; moved out of combat.cpp, ledger
// S11-4): 004dca30, the 0048a490 mode-0 search, 00434230, 00498be0 and the
// wrappers' rout collapse. Facts: re/notes/combat.md "Stage 15 T1 pins" Q5, Q6,
// Q8, Q13.
namespace cwg2 {
namespace {

// 0048ab80 pushes 10; 0048a490 returns -1 on entry with budget < 0 (48a53f).
constexpr int kRetreatSearchBudget = 10;
// Mode-0 probe rows in probe order (48a727, 48a7f8, 48a8bc, 48a98c, 48aa55): body
// esp+0x20 (d+3), +0x68 (d+2), +0x80 (d+4), +0x38 (d+1), +0x50 (d+5). d itself is
// never probed.
constexpr std::array<int, 5> kMode0ProbeOffsets{3, 2, 4, 1, 5};

struct RetreatTables {
    const SpreadTable& unitTypes;
    const ScenarioMap& map;
    const TileInfoTable& tileInfo;
    const TerrFxTable& terrFx;
    const TransFxTable& transFx;
};

// 00434230(origin, away), Q5: the 004747e0 direction of the first 004337d0 line
// entry, in builder order and including skipped entries, that neighbours the
// origin. An adjacent away hex is its own entry 1.
int retreatFacingDirection(int originHex, int awayHex, const ScenarioMap& map) {
    if (const std::optional<int> adjacent = directionToward(originHex, awayHex)) return *adjacent;
    if (originHex == awayHex) return 0;  // count == 0: returns 0 after the drllos.c 0x207 assert
    const auto [col, row] = detail::hexColRow(originHex);
    const auto neighbours = hexNeighbors(col, row);
    for (const LosLineEntry& e : buildLosLine(originHex, awayHex, map.info.xsize)) {
        const int id = e.col * 100 + e.row;  // 00475510
        for (int d = 0; d < 6; ++d) {
            const auto [nc, nr] = neighbours[size_t(d)];
            if (originalHexOnMap(map, nc, nr) && nc * 100 + nr == id) return d;  // 004747e0
        }
    }
    // Port bound (ledger WATCH, Stage 15 close-out): no entry neighbours the origin.
    // The original asserts and leaves d = 6, which indexes past 0048a490's row
    // tables; never observed in Q5's sweeps (212,800 interior and 113,120
    // all-on-map pairs). Treated like the count == 0 return.
    return 0;
}

// 0048a490 mode 0. `excludedHex` is g_ComboAttackerHex (0x519e74), global to the
// whole recursion; below the root "away" is the parent origin (48ab24..48ab60).
// No visited set, no scoring: the first admitted hex in depth-first probe order
// wins, and a loop back to a hex whose lone occupant is the unit returns it.
std::optional<int> searchMode0(const BattleState& state, int unitIdx, int originHex, int awayHex,
                               int excludedHex, int budget, const RetreatTables& t) {
    if (budget < 0) return std::nullopt;
    const int d = retreatFacingDirection(originHex, awayHex, t.map);
    const auto [col, row] = detail::hexColRow(originHex);
    const auto neighbours = hexNeighbors(col, row);
    const int side = state.units[size_t(unitIdx)].side;
    std::vector<int> fallbacks;
    for (const int k : kMode0ProbeOffsets) {
        const auto [nc, nr] = neighbours[size_t((d + k) % 6)];
        if (nc < 0 || nc >= t.map.info.xsize || nr < 0 || nr >= t.map.info.ysize) continue;
        // Ruling C5: 004dca30 starts with 00475620 (4dca49). Applied as a skip, so a hex
        // outside the original's playable area is neither admitted nor a root (no unit
        // can stand there in the original, so the root test never sees one).
        if (!originalHexOnMap(t.map, nc, nr)) continue;
        const int hex = nc * 100 + nr;
        if (hex == excludedHex) continue;
        if (retreatHexAdmits(state, unitIdx, hex, t.unitTypes, t.map, t.tileInfo, t.terrFx, t.transFx)) return hex;
        const std::vector<int>& occupants = state.unitsAt(hex);
        if (occupants.size() == 1 && state.units[size_t(occupants[0])].side == side) fallbacks.push_back(hex);
    }
    for (const int root : fallbacks)
        if (const std::optional<int> found = searchMode0(state, unitIdx, root, originHex, excludedHex, budget - 1, t))
            return found;
    return std::nullopt;
}

// Every wrapper's rout store (Q6): formation <- 0, then (the two history calls,
// unported) the outcome code <- 2, before 00498be0 / 00498990.
void collapseRoutedUnit(BattleUnit& unit) {
    unit.formation = 0;
    unit.outcomeCode = 2;
}

}  // namespace

bool retreatHexAdmits(const BattleState& state, int unitIdx, int hexId, const SpreadTable& unitTypes,
                      const ScenarioMap& map, const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                      const TransFxTable& transFx) {
    const BattleUnit& unit = state.units[size_t(unitIdx)];
    const std::vector<int>& occupants = state.unitsAt(hexId);
    if (occupants.size() >= 2) return false;  // 4dcaa5
    if (occupants.size() == 1) {
        if (occupants[0] == unitIdx) return true;  // 4dcae8..4dcaf4: before any terrain test
        const BattleUnit& occupant = state.units[size_t(occupants[0])];
        if (occupant.side != unit.side) return false;  // 4dcb05
        if (!stackPairAllowed(unitStackOf(unit, unitTypes), unitStackOf(occupant, unitTypes))) return false;
    }
    return retreatAdmits(unit, unitTypes, map, tileInfo, terrFx, transFx, hexId);  // 00415680(..., 1, 0)
}

std::optional<int> findRetreatHex(const BattleState& state, int unitIdx, int awayFromHex,
                                  const SpreadTable& unitTypes, const ScenarioMap& map,
                                  const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                  const TransFxTable& transFx) {
    // 00498be0 498c5c..498c87: 0048ab80(unit, g_ComboDefenderHex, g_ComboAttackerHex, 0).
    const RetreatTables t{unitTypes, map, tileInfo, terrFx, transFx};
    return searchMode0(state, unitIdx, state.units[size_t(unitIdx)].hexId, awayFromHex, awayFromHex,
                       kRetreatSearchBudget, t);
}

RetreatResolution resolveRetreatOrDestroy(BattleState& state, int unitIdx, int attackFromHex,
                                          MoraleOutcome outcome, const SpreadTable& unitTypes,
                                          const ScenarioMap& map, const TileInfoTable& tileInfo,
                                          const TerrFxTable& terrFx, const TransFxTable& transFx) {
    RetreatResolution result;
    if (outcome == MoraleOutcome::kStandFast) return result;

    BattleUnit& unit = state.units[size_t(unitIdx)];
    const std::optional<int> hex =
        findRetreatHex(state, unitIdx, attackFromHex, unitTypes, map, tileInfo, terrFx, transFx);
    // 498c99..498cad: the unit's own hex (+0x8c), or g_ComboDefenderHex in mode 0,
    // means trapped. The port's search origin IS the unit's hex, so one test covers
    // both. A rout's formation and outcome code were already written by the caller.
    if (hex && *hex != unit.hexId) {
        unit.attackedFromDir = {};  // "retreating resets facing history" (00498be0, D)
        state.moveUnit(unitIdx, *hex);
        result.retreated = true;
        result.destinationHexId = *hex;
        return result;
    }

    // Trapped (Q8): removed (004974c0), +0xac 5 (498e1f; slot outcome 5 at 498e3b
    // keeps 00497760 from running). The presenter picks string 31 (adjacent) or 33
    // from the start hexes (battle_screen.cpp trapped-notice block). Both tallies
    // stay in losses.eliminated: Q8's 0x7d0f98 / 0x7d0f90 are not the accumulators
    // state.md maps to the report rows.
    state.losses.eliminated[size_t(unit.side)] += unit.men;
    unit.men = 0;
    unit.outcomeCode = 5;
    state.evictUnit(unitIdx);
    result.destroyed = true;
    return result;
}

MoraleOutcomeResult resolveMoraleOutcome(BattleState& state, int unitIdx, int opponentIdx, int awayFromHex,
                                         const SpreadTable& unitTypes, const SpreadTable& weapons,
                                         const TerrFxTable& terrFx, const TransFxTable& transFx,
                                         const TileInfoTable& tileInfo, const ScenarioMap& map, bool coverRearState) {
    const MoraleOutcome rout = routCheck(state, unitIdx, opponentIdx, unitTypes);
    const MoraleOutcome outcome = rout == MoraleOutcome::kStandFast
                                      ? retreatCheck(state, unitIdx, opponentIdx, unitTypes, weapons, terrFx,
                                                    transFx, tileInfo, map, coverRearState)
                                      : rout;
    // Defender rout sites 48b50e, 48ce9d, 48e4a7, 48f369 (the exchange-2 sites
    // 48c121/48dabc have no port pass): collapse before the search, on the found
    // and the trapped branch alike (Q6).
    if (outcome == MoraleOutcome::kRout) collapseRoutedUnit(state.units[size_t(unitIdx)]);
    const RetreatResolution retreat =
        resolveRetreatOrDestroy(state, unitIdx, awayFromHex, outcome, unitTypes, map, tileInfo, terrFx, transFx);

    MoraleOutcomeResult out;
    out.retreat = retreat;
    if (retreat.destroyed) {
        out.kind = CombatOutcomeKind::kSurrenderDestroy;
    } else if (retreat.retreated) {
        // A legal-hex kRout moves like kRetreat but is a different VIDEO.TXT action
        // (av.md: action 3 Rout vs action 2 Retreat).
        out.kind = outcome == MoraleOutcome::kRout ? CombatOutcomeKind::kRout : CombatOutcomeKind::kRetreat;
        out.retreatHexId = retreat.destinationHexId;
    }
    return out;
}

}  // namespace cwg2
```

  Until T7 the `0048e740` attacker still calls `resolveMoraleOutcome`
  (`combat.cpp:2643` at `9d2dd8a`), so from this commit a routed ranged
  attacker also collapses before its (still port-only) search. That is the
  original's `48f450`/`48f46c` store, so it is faithful; T7 keeps it through
  `relocateBrokenAttacker` and owns its test.

- [ ] **4.2** `combat.h`: replace the comment block above `findRetreatHex`
  (`:1197-1229`, from `// combat_DrlFindRetreatHexSearch (`0048a490`,` to the
  line before the declaration) with:

```cpp
// combat_DrlFindRetreatHexSearch, 0048a490 mode 0, as 00498be0 calls it (Stage
// 15 T6, #38; re/notes/combat.md "Stage 15 T1 pins" Q5, Q13): origin = the
// unit's hex, away = and excluded = `awayFromHex` (g_ComboAttackerHex). d =
// 00434230(origin, away) (adjacent: the hex direction; otherwise the first
// buildLosLine entry that neighbours the origin; origin == away: 0). Probes
// d+3, d+2, d+4, d+1, d+5, never d, skipping off-map hexes and the excluded
// hex; the first retreatHexAdmits hex wins. Failed probes holding exactly one
// same-side unit are fallback roots, searched depth-first in probe order with
// away = the current origin and budget - 1 (10 at the root). No visited set:
// a loop back to the unit's own hex returns that hex, which
// resolveRetreatOrDestroy treats as trapped. nullopt = -1.
```

  and replace the `resolveRetreatOrDestroy` comment (`:1235-1253`) with:

```cpp
// combat_DrlResolveRetreatOrDestroy, 00498be0 (Q8). kStandFast is a no-op.
// Otherwise findRetreatHex; a result that is the unit's own hex, or none,
// means trapped: the unit's men go to losses.eliminated, it is removed from
// the board and its outcome code becomes 5 (498e1f). A found hex moves the
// unit and clears its facing history. The caller has already applied a rout's
// collapse (resolveMoraleOutcome). The surrender (31) vs desertion (33) text
// is the presenter's, keyed on start-hex adjacency (004748a0).
```

  In the `MoraleOutcomeResult`/`resolveMoraleOutcome` comment (`:1273-1288`),
  replace the sentence beginning `kRetreat/kRout mirror the tri-state` through
  `action 2 Retreat) -- kept distinct via the tri-state `outcome` this function
  computes internally.` with:

```cpp
// A kRout first collapses the unit (formation 0, outcome code 2) before
// the search, as every wrapper does (Q6); a legal-hex kRout then moves like
// kRetreat but is a different VIDEO.TXT action (av.md action 3 vs 2).
```

- [ ] **4.3** Directly invalidated existing assertions, each recomputed from
  the probe order. The scan covered the combat, retreat, attrition, ZOC and AI
  suites; `battle_screen_test`, `charge_screen_test`, `ai_battle_e2e_test` and
  `corpus_battle_test` were checked only for retreat-hex literals (none). Any
  other failure must be recomputed from the probe order (or the formation-0
  return fire of DRAFTING DECISION 15), fixed only if the recompute agrees, and
  recorded as a plan deviation; never edit an assertion just to pass:

  `engine/tests/retreat_admission_test.cpp`
  - `:82` and `:189`: `std::optional<int>{203}` → `std::optional<int>{103}`.
    Add above each: `// 202 with the attacker at 302 (d = 1): first probe d+3 = SW 103 (0048a490, Q13).`
  - `:284`: `CHECK(out.retreat.destinationHexId == 203);` →
    `CHECK(out.retreat.destinationHexId == 103);  // d = 1, first probe SW 103`.

  `engine/tests/combat_morale_test.cpp`
  - Replace the whole test case `:340-381` with:

```cpp
TEST_CASE("findRetreatHex: an adjacent attacker E of an even-column defender sends it straight back SW "
          "(0048a490 first probe d+3, Stage 15 #38)") {
    // defender @ (2,2)=202; attacker @ (3,2)=302 = hexNeighbors index 1, so d = 1 and
    // the probes are 103 (d+3), 203 (d+2), 102 (d+4), 303 (d+1), 201 (d+5). The
    // Stage 6 away-sort returned 203 here; direction d (302) is never probed.
    const SpreadTable unitTypes = makeUnitTypes();
    const SpreadTable weapons = makeWeapons();
    const ScenarioMap map = makeUniformMap(4, 4);
    const TileInfoTable tileInfo = makeUniformTileInfo();
    const TerrFxTable terrFx = makeUniformTerrFx();
    const TransFxTable transFx = makeUniformTransFx();

    ScenarioSet set =
        makeSet({makeUnit(2000, 1, /*hex*/202, 0, 9002, 5, /*men=*/100, /*origMen=*/100)}, unitTypes, weapons);
    set.roster.units[0].weaponId = 501;
    set.roster = resolveRoster(set.roster.units, {}, {}, unitTypes, weapons);
    BattleState st = buildBattleState(set);

    const std::optional<int> hex =
        findRetreatHex(st, /*unitIdx=*/0, /*awayFromHex=*/302, unitTypes, map, tileInfo, terrFx, transFx);
    REQUIRE(hex.has_value());
    CHECK(*hex == 103);
}
```

  - Test case `:464-500` keeps its assertion (103). Replace its title with
    `"findRetreatHex: a Stack-compatible friendly hex is admitted at the same priority as an empty "
    "hex -- 0048a490's gate 004dca30 makes no empty-first distinction (issue #9 ordering pin) "
    "[RE 0048a490 + 004dca30]"` and its comment block (`:467-479`) with:

```cpp
    // defender @ 202 (even col), attacker @ 302 (d = 1): probes 103, 203, 102, ...
    // 103 holds a Stack-compatible friendly artillery and is probed first, so it
    // wins although 102 is empty and open; 203 is enemy-held for good measure.
    // If the port preferred empty hexes, 102 would win.
```

  - Test case `:954`: replace the title's first line
    `"resolveRetreatOrDestroy: BattleUnit::outcomeCode is stamped 2 on a legal-hex kRout, and "`
    with `"resolveMoraleOutcome: BattleUnit::outcomeCode is stamped 2 before the search on a kRout, and "`
    (assertions unchanged).

  Unchanged by the recompute (verified, no edit): `combat_morale_test.cpp:423`
  (102), `:461` (nullopt), `:535`/`:540`/`:1095` and
  `combat_dispatch_test.cpp:1354` (201: probes 103, 202, 2 are same-Stack
  friends, then 201 admits), `movement_zoc_test.cpp:296` (102),
  `combat_severity_test.cpp:376` and `retreat_admission_test.cpp:158`
  (trapped), `attrition_test.cpp:477-529` (hex 0 with away = own hex: d = 0,
  first probe hex 1 admits, outcome code stays 2).

- [ ] **4.4** Build; run `[stage15][retreat-search]`, the corpus filter, then
  the full suite serial and parallel. Expected: all green; count **1402** = 1388
  (part A, end of T5) + 13 new cases + the 00475620 edge case; the admission
  case moves from `attack_ladder_test.cpp` (net 0).

### Step 5 — mutations (each against the FULL suite; must fail the named test)

- [ ] Run each mutant below with part A's mutation procedure (edit one site,
  rebuild, full suite, record the failing named assertion, restore, rebuild,
  rerun green); record the matrix in the task's evidence index.

| # | Mutant | Killed by |
|---|---|---|
| M1 | probe order permuted: `kMode0ProbeOffsets{2, 3, 4, 1, 5}` | open field (origin 2020 d 0 expects 2021) |
| M2 | `{3, 2, 1, 4, 5}` (d+1 before d+4) | blocked ring (after 2021: expects 1920) |
| M3 | `d` probed: `{3, 2, 4, 1, 5, 0}` (array size 6) | non-adjacent, facing-only section (expects nullopt); away == origin, only-N section |
| M4 | occupancy `>= 1` for `== 1` in the fallback test | two-unit stack (expects nullopt) |
| M5 | visited set restored (a `std::vector<int>` of every probed hex passed by reference through the recursion, skipping repeats) | own-hex loop (2020 → 2322) |
| M6 | own hex treated as found: `if (hex)` for `if (hex && *hex != unit.hexId)` | own-hex loop (`r.destroyed`) |
| M7 | collapse after the search (move the `collapseRoutedUnit` line below `resolveRetreatOrDestroy`) | rout collapse (103 → 203); trapped rout section |
| M8 | collapse dropped | rout collapse; trapped rout section (`formation == 0`) |
| M9 | `kRetreatSearchBudget = 11` | depth budget, 11-friend section |
| M10 | `kRetreatSearchBudget = 9` | depth budget, 10-friend section |
| M11 | excluded-hex skip removed | attacker hex excluded (expects nullopt) |
| M12 | line rule replaced by "lowest-index neighbour at minimal distance" | non-adjacent, open field (2019 → 1920) and SE section |
| M13 | own-occupant admit removed from `retreatHexAdmits` | `004dca30` order (first CHECK) |
| M14 | `unit.outcomeCode = 5;` removed | trapped, both sections; own-hex loop |
| M15 | count == 0 value changed: `if (originHex == awayHex) return 3;` | away == origin, open section (2021 → 2019) |
| M16 | ruling C5 check removed from `searchMode0` | 00475620 edge, all four sections |

Equivalent mutants, recorded not run: (a) deleting the `originHex == awayHex`
line — an empty `buildLosLine` (n = 0) matches nothing and falls to the
no-match bound, which also returns 0; (b) dropping the `[0,xsize) x [0,ysize)`
skip — the C5 `originalHexOnMap` line rejects every such hex anyway (it is
strictly tighter), so the bytes' own bounds test is kept for fidelity only.

### Step 6 — grinds (vs the T5 integrated tip)

- [ ] Run the seven grinds (part A common section) and `diff -u` each against
  the T5 tip. **Expected: all seven byte-identical.**

- **HARDEE1 unit 2021:** still stops at 3/8 on a defender retreat. The
  destination changes from 6957 to 6857 (the HARDEE1 corpus test pins it), but
  the GRIND line prints no hex, and the post-move `calcAttackNumberThresholds`
  recompute (`attack_grind.cpp:207-208`) reads the moved hex: 6857 and 6957
  both have elevation 5 and terrain Morale 0 (Grass 0, Road 0, Tree 0), so
  `attackNumber=1.11` is unchanged. Attribution if the line does change: the
  terrain term of `calcAttackNumber` at the new hex, caused by the T6 probe
  order (d = 0 → S first).
- **BULL1 unit 1000:** no break in 5 attacks; no search runs.
- **AI grinds (3VICKS2, BULL1 AI, MALVER2, WASH2, 2VICKS5):** the baseline logs
  have no non-`none` outcome (`grep -h '^ATK' *.log | grep -v
  'out=att:none/def:none'` is empty), so no search and no half-start rally
  sweep run. If the T5-tip logs do show a `def:retreat|rout|destroy`, each
  `toHex=` may change; attribute it by recomputing the probe order for that
  attacker/defender pair (adjacent: d+3 first; ranged: the line rule), and a
  former retreat may become `destroy` (two-unit-stack root, own-hex loop).
  A turn-advancing grind with a routed unit that fails its rally now takes the
  forced retreat with d = 0 (DRAFTING DECISION 4).
- **Return fire after a defender rout:** a routed defender that is still in
  reach now fires back (and takes the second-exchange terrain decrement) in
  formation 0, so a `cas=att:` or `fp=` value on an ATK line whose defender
  routed may change (DRAFTING DECISION 15). None of the baseline logs has a
  defender rout.

### Step 6a — stale HARDEE1 hex comment

- [ ] `engine/tests/attack_grind_test.cpp:315-316`: in the comment
  `// dyntrace-oracle-w3/): unit 2021 "Hall's Bde" (999 men, defender, hex` /
  `// 6959) is the SAME unit ...`, replace `6959` with `6856` (the shipped
  `HARDEE1.UDT` row for 2021 has field 12 = 6856; 6959 holds unit 1010). The
  T6 HARDEE1 corpus case asserts the same hex. Comment-only; rerun the
  `[corpus]` filter.

### Step 7 — size check and commit

- [ ] `wc -l engine/src/rules/combat.cpp engine/src/rules/retreat.cpp`:
  combat.cpp unchanged from Step 1 (this commit edits only `combat.h` among
  the watched files); retreat.cpp ≈ 210.

```sh
git add -- engine/src/rules/retreat.cpp engine/src/rules/combat.h engine/tests/retreat_search_test.cpp \
  engine/tests/combat_test_util.h engine/tests/retreat_admission_test.cpp engine/tests/combat_morale_test.cpp \
  engine/tests/attack_grind_test.cpp \
  engine/CMakeLists.txt
git commit -m 'fix(rules): port the original retreat search, trapped rule and rout collapse (#38)' \
  -m '0048a490 mode 0 (probe order d+3,d+2,d+4,d+1,d+5, fallback roots of exactly one friend, depth 10, no visited set), 00434230 by the LOS line, 004dca30 as retreatHexAdmits, 00498be0 trapped code 5, rout collapse before the search.' \
  -m 'Co-Authored-By: <implementing model> <noreply@anthropic.com>'
```

Spec review, then quality review, on this commit.

---

## Task 7: Lane B, attackers — `00498990` relocation and the attacker collapse site

**Dispatch gate:** T6 merged into `stage15`. Worktree
`/Users/aaymeloglu/git/cwg2/.claude/worktrees/stage15-t7`.

**Files:** modify `engine/src/rules/retreat.cpp`, `engine/src/rules/combat.h`
(new declarations after `resolveMoraleOutcome`, `:1297-1300` at `9d2dd8a`;
delete `AttackResult::attackerTrappedDestroyed` `:1484-1488`),
`engine/src/rules/combat.cpp` (attacker block `:2622-2659` at `9d2dd8a`),
`engine/src/shell/screens/battle_screen.cpp` (`:909-923` retreat notice,
`:952-954`, `:978`), `engine/tests/retreat_search_test.cpp`,
`engine/tests/combat_morale_test.cpp` (`:1310-1319`),
`engine/tests/combat_invariants.h` (`:285-296`),
`engine/tests/battle_screen_test.cpp` (`:1733-1765`, `:1824-1838`).

### The withdrawing attacker: string 29 and supply −2 (coordinator ruling; bytes, `t1-review/r_498990.s`)

After the move `00497550(attacker, hex)` (`498b11..498b1e`), in this order:

| Raw | Effect | Port |
|---|---|---|
| `498b21 cmp [slot+0x519e48], 1; jne 498bb4` | everything below runs only when the attacker's **slot outcome is still 1** — a retreat that kept its own hex or took a step-2 neighbour. A rout (2) and a retreat that reached step 3 (forced to 2 at `498a7b`) skip it | `outcome == kRetreat && !where.searched`, i.e. exactly the cases whose kind is kRetreat |
| `498b2e..498b38` `00403650(attacker, hex, 2)` | not walked (the same callee `00498be0` uses with 7/8 around removal; D-unknown) | not ported (WATCH S15-B4) |
| `498b40..498b53` `00483e50(0x66, 3, 0, [5e10ac], [5e0b20])` | NOTICE modal, class 3, title string 382 "NOTICE", body slot `0x1c` = string **29** (slot `0x5e0b20` − cache base `0x5e0ab0` = 0x70 / 4; id = slot + 1, the same remap as 31/33): "The defensive volley was too much,\nThe attackers withdrew, and the defenders\nwere barely bloodied at all." (`re/export-resources/string_2.txt:27-29`, `re/export/strings.txt:2486`) | presented by the shell when `attackerOutcomeKind == kRetreat` (below) |
| `498b5b..498b67` `00475180(attacker)` | effective strength; result discarded (`ecx` is reloaded at `498b6a`) | nothing |
| `498b6a..498b9e` on roster `+0x9c` (supply): `cmp eax, 2; jl` → if supply ≥ 2: removed = 2, supply −= 2; else removed = supply, supply = 0 | the unit's supply | ported exactly |
| `498b9e..498bac` `00494750(attacker, removed, 1, 0, 1)` | `combat_DrlUpdateSupplyPools` with the amount removed; internals not walked | not ported (WATCH S15-B4) |

Presentation: the port already shows the retreat notice through
`BattleScreen::presentAttackResult`'s modal queue (`battle_screen.cpp:909-923`),
the same slot that carries the trapped strings 31/33 (`:970-979`). Today it
shows string 28 for an attacker kRetreat **and** kRout, on a comment claiming
no attacker-worded string exists; `00498990` shows that claim wrong. After T7:
string 28 only when a defender retreated (`00498be0`); string 29 when the
attacker's kind is kRetreat (outcome still 1); nothing for an attacker kRout
(`00498990` shows nothing; `00497760` is unported). No new result field is
needed: kind kRetreat is exactly the `498b21` condition.

**Wired here:** `48f450`/`48f46c` only (the `0048e740` attacker). Left:
`48b3e2`, `48bfcd`, `48cd6d`, `48d986` — the melee attacker rout is not
resolved by the port at all (its outcome feeds only the predictor and the CR
0x18 history term), the owner ruled melee attacker rout and the second
exchange out of scope, and `48cd6d` additionally stores an undetermined quirk
value (`48cd95`). See the site table above.

**Ledger:** S11-4 (combat.cpp shrinks ~20 lines), S8-7 (`moraleCheck` calls
`retreatCheck`; no third ratio site), S11-1, S9-2 (no field; removing
`attackerTrappedDestroyed` touches no save field — `AttackResult` is not
persisted).

### Step 1 — failing tests

- [ ] **1.1** Append to `engine/tests/retreat_search_test.cpp`:

```cpp
TEST_CASE("00498990 step 1: a lone attacker keeps its own hex, even on refused terrain",
          "[stage15][relocation]") {
    // 4989d9: 004dca30(attackerHex, attacker, 1); the lone occupant is the attacker, so
    // it admits before any terrain test (Q6: a routed or retreating ranged attacker
    // alone in its hex is not moved by the relocation step).
    SECTION("open field") {
        SearchBoard b;
        const int a = b.add(kInfantry, 2020, 0);
        b.add(kInfantry, 2220, 1);
        const AttackerRelocation r =
            chooseAttackerRelocation(b.state, a, 2220, b.types, b.map, b.tiles, b.terrain, b.trans);
        CHECK(r.hexId == 2020);
        CHECK_FALSE(r.searched);
        CHECK_FALSE(r.searchFailed);
    }
    SECTION("own hex and every neighbour unresolved") {
        SearchBoard b;
        const int a = b.add(kInfantry, 2020, 0);
        b.add(kInfantry, 2220, 1);
        b.block(2020);
        b.blockNeighbours(2020);
        const AttackerRelocation r =
            chooseAttackerRelocation(b.state, a, 2220, b.types, b.map, b.tiles, b.terrain, b.trans);
        CHECK(r.hexId == 2020);
        CHECK_FALSE(r.searched);
    }
}

TEST_CASE("00498990 step 2: a stacked attacker takes the first neighbour, in direction order, that is "
          "adjacent to the defender and admits", "[stage15][relocation]") {
    // 4989eb..498a55. Attacker + partner at 2020 (occupancy 2: own hex refused);
    // defender at 2220. The neighbours of 2020 adjacent to 2220 are d 1 = 2120 and
    // d 2 = 2121.
    SearchBoard b;
    const int a = b.add(kInfantry, 2020, 0);
    b.add(kArtillery, 2020, 0);
    b.add(kInfantry, 2220, 1);
    AttackerRelocation r = chooseAttackerRelocation(b.state, a, 2220, b.types, b.map, b.tiles, b.terrain, b.trans);
    CHECK(r.hexId == 2120);
    CHECK_FALSE(r.searched);
    b.block(2120);
    r = chooseAttackerRelocation(b.state, a, 2220, b.types, b.map, b.tiles, b.terrain, b.trans);
    CHECK(r.hexId == 2121);
    CHECK_FALSE(r.searched);
}

TEST_CASE("00498990 step 3: the mode-0 search runs unchecked and forces outcome 2 without a formation write",
          "[stage15][relocation]") {
    // Both defender-adjacent neighbours blocked. 498a5c..498a9a: +0xac <- 2, slot <- 2,
    // then 0048ab80(attacker, 2020, 2220, 0). d = 00434230(2020, 2220) = 1 (line entry
    // (21,20), the first one, neighbours 2020), so the first probe is d+3 = SW 1921.
    SearchBoard b;
    const int a = b.add(kInfantry, 2020, 0, /*formation=*/1);
    b.add(kArtillery, 2020, 0);
    b.add(kInfantry, 2220, 1);
    b.block({2120, 2121});
    const AttackerRelocation r =
        chooseAttackerRelocation(b.state, a, 2220, b.types, b.map, b.tiles, b.terrain, b.trans);
    CHECK(r.hexId == 1921);
    CHECK(r.searched);
    CHECK_FALSE(r.searchFailed);

    const MoraleOutcomeResult out = relocateBrokenAttacker(b.state, a, MoraleOutcome::kRetreat, 2220, b.types,
                                                           b.map, b.tiles, b.terrain, b.trans);
    CHECK(out.kind == CombatOutcomeKind::kRout);  // a retreat became a rout at 498a70
    CHECK(out.retreatHexId == 1921);
    CHECK(out.retreat.retreated);
    CHECK(b.state.units[size_t(a)].hexId == 1921);
    CHECK(b.state.units[size_t(a)].outcomeCode == 2);
    CHECK(b.state.units[size_t(a)].formation == 1);  // no formation write on this path
}

TEST_CASE("00498990 step 3 finds nothing: port bound keeps the attacker on its hex, never destroyed",
          "[stage15][relocation]") {
    // The original hits the CanStackUnitHere assert (combatrl.c 0xc35, 498af8) with an
    // undetermined aftermath; the port keeps the attacker (ledger WATCH).
    SearchBoard b;
    b.blockAllExcept({});
    const int a = b.add(kInfantry, 2020, 0, /*formation=*/1);
    b.add(kArtillery, 2020, 0);
    b.add(kInfantry, 2220, 1);
    const AttackerRelocation r =
        chooseAttackerRelocation(b.state, a, 2220, b.types, b.map, b.tiles, b.terrain, b.trans);
    CHECK(r.searched);
    CHECK(r.searchFailed);
    CHECK(r.hexId == 2020);

    const MoraleOutcomeResult out = relocateBrokenAttacker(b.state, a, MoraleOutcome::kRetreat, 2220, b.types,
                                                           b.map, b.tiles, b.terrain, b.trans);
    CHECK(out.kind == CombatOutcomeKind::kRout);  // 498a70 ran before the search
    CHECK_FALSE(out.retreat.destroyed);
    CHECK(b.state.units[size_t(a)].hexId == 2020);
    CHECK(b.state.units[size_t(a)].men == 100);
    CHECK(b.state.units[size_t(a)].outcomeCode == 2);
}

TEST_CASE("0048e740 attacker slot: a rout collapses before 00498990 (48f450, 48f46c); stand fast is a no-op",
          "[stage15][relocation]") {
    SECTION("rout: formation 0, code 2, stays on its own hex") {
        SearchBoard b;
        const int a = b.add(kInfantry, 2020, 0, /*formation=*/1);
        b.add(kInfantry, 2220, 1);
        const MoraleOutcomeResult out = relocateBrokenAttacker(b.state, a, MoraleOutcome::kRout, 2220, b.types,
                                                               b.map, b.tiles, b.terrain, b.trans);
        CHECK(out.kind == CombatOutcomeKind::kRout);
        CHECK(out.retreatHexId == 2020);
        CHECK(b.state.units[size_t(a)].hexId == 2020);
        CHECK(b.state.units[size_t(a)].formation == 0);
        CHECK(b.state.units[size_t(a)].outcomeCode == 2);
    }
    SECTION("stand fast") {
        SearchBoard b;
        const int a = b.add(kInfantry, 2020, 0, /*formation=*/1);
        b.add(kInfantry, 2220, 1);
        const MoraleOutcomeResult out = relocateBrokenAttacker(b.state, a, MoraleOutcome::kStandFast, 2220,
                                                               b.types, b.map, b.tiles, b.terrain, b.trans);
        CHECK(out.kind == CombatOutcomeKind::kNone);
        CHECK(out.retreatHexId == -1);
        CHECK(b.state.units[size_t(a)].formation == 1);
        CHECK(b.state.units[size_t(a)].outcomeCode == 0);
    }
}

TEST_CASE("00498990 outcome 1 (498b21..498b9e): a withdrawing attacker loses 2 supply, floored at 0; a rout "
          "or a forced step-3 rout does not", "[stage15][relocation]") {
    // cmp eax,2; jl: supply >= 2 -> supply - 2, else 0.
    for (const auto& [before, after] : std::vector<std::pair<int, int>>{{5, 3}, {2, 0}, {1, 0}, {0, 0}}) {
        INFO("supply before=" << before);
        SearchBoard b;
        const int a = b.add(kInfantry, 2020, 0);
        b.add(kInfantry, 2220, 1);
        b.state.units[size_t(a)].supply = before;
        const MoraleOutcomeResult out = relocateBrokenAttacker(b.state, a, MoraleOutcome::kRetreat, 2220, b.types,
                                                               b.map, b.tiles, b.terrain, b.trans);
        CHECK(out.kind == CombatOutcomeKind::kRetreat);  // the shell's string-29 condition
        CHECK(b.state.units[size_t(a)].supply == after);
    }
    SECTION("rout (slot outcome 2): no supply change") {
        SearchBoard b;
        const int a = b.add(kInfantry, 2020, 0);
        b.add(kInfantry, 2220, 1);
        b.state.units[size_t(a)].supply = 5;
        relocateBrokenAttacker(b.state, a, MoraleOutcome::kRout, 2220, b.types, b.map, b.tiles, b.terrain, b.trans);
        CHECK(b.state.units[size_t(a)].supply == 5);
    }
    SECTION("retreat forced to rout by step 3 (498a7b): no supply change") {
        SearchBoard b;
        const int a = b.add(kInfantry, 2020, 0);
        b.add(kArtillery, 2020, 0);
        b.add(kInfantry, 2220, 1);
        b.block({2120, 2121});
        b.state.units[size_t(a)].supply = 5;
        const MoraleOutcomeResult out = relocateBrokenAttacker(b.state, a, MoraleOutcome::kRetreat, 2220, b.types,
                                                               b.map, b.tiles, b.terrain, b.trans);
        CHECK(out.kind == CombatOutcomeKind::kRout);
        CHECK(b.state.units[size_t(a)].supply == 5);
    }
    SECTION("step-2 neighbour: still outcome 1, supply - 2") {
        SearchBoard b;
        const int a = b.add(kInfantry, 2020, 0);
        b.add(kArtillery, 2020, 0);
        b.add(kInfantry, 2220, 1);
        b.state.units[size_t(a)].supply = 5;
        const MoraleOutcomeResult out = relocateBrokenAttacker(b.state, a, MoraleOutcome::kRetreat, 2220, b.types,
                                                               b.map, b.tiles, b.terrain, b.trans);
        CHECK(out.kind == CombatOutcomeKind::kRetreat);
        CHECK(out.retreatHexId == 2120);
        CHECK(b.state.units[size_t(a)].supply == 3);
    }
}
```

- [ ] **1.1a** Presentation (`engine/tests/battle_screen_test.cpp:1733-1765`):
  replace the whole test case "Stage 7 Task 10 [RE]: an ATTACKER rout/retreat
  ..." with:

```cpp
TEST_CASE("Stage 15 T7 [RE 00498990 498b21..498b53]: a withdrawing attacker (kRetreat) shows string 29; an "
          "attacker rout or destroy shows neither retreat notice") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss the opening turn modal

    const std::string kDefenderNotice = "Sir, the defender's men have given up their ground.";
    const std::string kWithdrewNotice = kAttackersWithdrewText;

    AttackResult attackerRetreat;
    attackerRetreat.ok = true;
    attackerRetreat.attackerCasualties = 4;
    attackerRetreat.attackerOutcomeKind = CombatOutcomeKind::kRetreat;
    s.presentAttackResult(h.ctx, attackerRetreat);
    REQUIRE(s.turnModalOpen());
    CHECK(s.arrivalModalMessage() == kWithdrewNotice);

    // 498b21: outcome 2 skips the notice (00497760, unported, owns what a routed
    // attacker shows).
    AttackResult attackerRout = attackerRetreat;
    attackerRout.attackerOutcomeKind = CombatOutcomeKind::kRout;
    s.presentAttackResult(h.ctx, attackerRout);
    REQUIRE(s.turnModalOpen());
    CHECK(s.arrivalModalMessage() != kWithdrewNotice);
    CHECK(s.arrivalModalMessage() != kDefenderNotice);

    AttackResult attackerDestroyed = attackerRetreat;
    attackerDestroyed.attackerOutcomeKind = CombatOutcomeKind::kSurrenderDestroy;
    s.presentAttackResult(h.ctx, attackerDestroyed);
    REQUIRE(s.turnModalOpen());
    CHECK(s.arrivalModalMessage() != kWithdrewNotice);
    CHECK(s.arrivalModalMessage() != kDefenderNotice);
}
```

- [ ] **1.2** Existing resolveAttack-level assertion
  (`combat_morale_test.cpp:1310-1319`, test "resolveAttack: kRangedMutual
  attacker rout/retreat ..."): the lone ranged attacker at 101 now stays.
  **Fixture (part A ruling C1):** after T4 the ranged ladder's worthiness rung
  (`00464e50`) refuses this attacker (stat9 0). The attacker must carry
  `st.units[0].stat9 = kGateReadyStat;` (part A's shared constant,
  `combat_test_util.h`, T5) and **keep stat7/stat8 at 0**: the test's
  mechanism is retreatCheck's `stat7 < 2` floor, so raising stat7/stat8 would
  make the attacker stand. The melee gate `004651c0` does not apply (Range 5
  takes the ranged ladder). If T4's census already added the stat9 line, keep
  it; if it raised stat7/stat8, revert those two. The literals below (101,
  kRout) depend only on the attacker being alone and stat7 < 2, not on stat9.
  Replace `:1310-1319` (from `    // The mutation tooth: without the new block,`
  to `    CHECK(st.units[0].hexId != 101);`) with:

```cpp
    // The attacker's stat7 0 < 2 makes the check a rout (retreatCheck's floor), and
    // 00498990 keeps a lone attacker on its own hex (Q6, Q8): collapsed, not moved,
    // never destroyed. Dropping the attacker block leaves the kind kNone.
    CHECK(r.attackerOutcomeKind == CombatOutcomeKind::kRout);
    CHECK(r.attackerRetreatHexId == 101);
    CHECK(st.units[0].hexId == 101);
    CHECK(st.units[0].formation == 0);
    CHECK(st.units[0].outcomeCode == 2);
```

- [ ] **1.3** `engine/tests/combat_invariants.h:285-296`: replace from
  `    // [INV] AttackResult::attackerOutcomeKind's own citation (Stage 7 Task 9`
  through the closing `    }` of the kRout/kRetreat block with:

```cpp
    // [INV] a kRout/kRetreat attacker outcome comes only from 0048e740's attacker
    // slot (kRangedMutual), and the reported hex is where 00498990 left the
    // attacker -- usually its own hex (Stage 15 T7).
    if (result.attackerOutcomeKind == CombatOutcomeKind::kRout ||
        result.attackerOutcomeKind == CombatOutcomeKind::kRetreat) {
        CHECK(result.dispatch == CombatDispatch::kRangedMutual);
        CHECK(result.attackerRetreatHexId == after.units[size_t(attackerIdx)].hexId);
    }
```

- [ ] **1.4** `combat.h`: after the `resolveMoraleOutcome` declaration
  (`:1297-1300`) add:

```cpp
// routCheck, then retreatCheck when routCheck stands fast: the slot outcome
// every wrapper computes before its rout/retreat stores.
MoraleOutcome moraleCheck(const BattleState& state, int unitIdx, int opponentIdx, const SpreadTable& unitTypes,
                          const SpreadTable& weapons, const TerrFxTable& terrFx, const TransFxTable& transFx,
                          const TileInfoTable& tileInfo, const ScenarioMap& map, bool coverRearState);

// 00498990's destination for the 0048e740 attacker (Q6, Q8; the attacker never
// uses 00498be0 and is never destroyed): (1) its own hex if 004dca30 admits --
// always, for a lone attacker; (2) else the first neighbour, in direction order
// 0..5, that is on the original map (00475620), adjacent to the defender hex
// (004748a0) and admitted; (3) else the mode-0 search (origin = excluded = the
// attacker's hex, away = the defender hex), result unchecked.
struct AttackerRelocation {
    int hexId = -1;
    bool searched = false;      // step 3 ran: 498a70/498a7b force outcome 2 (no formation write)
    bool searchFailed = false;  // step 3 found nothing: port bound, the attacker keeps its hex
};
AttackerRelocation chooseAttackerRelocation(const BattleState& state, int attackerIdx, int defenderHex,
                                            const SpreadTable& unitTypes, const ScenarioMap& map,
                                            const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                            const TransFxTable& transFx);
// 0048e740's attacker slot for a broken attacker (48f450..48f4bd): a rout
// collapses first (48f450 formation, 48f46c outcome code), then 00498990 moves
// it (00497550; the same hex in step 1). kStandFast is a no-op. The kind is
// kRout when the check routed or step 3 forced outcome 2, else kRetreat; only
// that kRetreat case (slot outcome still 1, 498b21) loses min(2, supply)
// supply (498b6a..498b9e) and is announced with string 29 by the shell.
MoraleOutcomeResult relocateBrokenAttacker(BattleState& state, int attackerIdx, MoraleOutcome outcome,
                                           int defenderHex, const SpreadTable& unitTypes, const ScenarioMap& map,
                                           const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                           const TransFxTable& transFx);
// String 29 (slot 0x1c, 00498990 498b40..498b53, NOTICE class 3): shown when
// the 0048e740 attacker withdraws with outcome 1 (attackerOutcomeKind kRetreat).
inline constexpr const char* kAttackersWithdrewText =
    "The defensive volley was too much,\nThe attackers withdrew, and the defenders\n"
    "were barely bloodied at all.";
```

  and add **red stubs** at the end of `retreat.cpp` (before the closing
  namespace) that reproduce today's attacker behaviour:

```cpp
// RED STUBS (Stage 15 T7 step 1.4): today's search-or-destroy, replaced in step 2.
MoraleOutcome moraleCheck(const BattleState& state, int unitIdx, int opponentIdx, const SpreadTable& unitTypes,
                          const SpreadTable& weapons, const TerrFxTable& terrFx, const TransFxTable& transFx,
                          const TileInfoTable& tileInfo, const ScenarioMap& map, bool coverRearState) {
    const MoraleOutcome rout = routCheck(state, unitIdx, opponentIdx, unitTypes);
    return rout == MoraleOutcome::kStandFast ? retreatCheck(state, unitIdx, opponentIdx, unitTypes, weapons, terrFx,
                                                            transFx, tileInfo, map, coverRearState)
                                             : rout;
}
AttackerRelocation chooseAttackerRelocation(const BattleState& state, int attackerIdx, int defenderHex,
                                            const SpreadTable& unitTypes, const ScenarioMap& map,
                                            const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                            const TransFxTable& transFx) {
    AttackerRelocation r;
    r.hexId = findRetreatHex(state, attackerIdx, defenderHex, unitTypes, map, tileInfo, terrFx, transFx).value_or(-1);
    return r;
}
MoraleOutcomeResult relocateBrokenAttacker(BattleState& state, int attackerIdx, MoraleOutcome outcome,
                                           int defenderHex, const SpreadTable& unitTypes, const ScenarioMap& map,
                                           const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                           const TransFxTable& transFx) {
    MoraleOutcomeResult out;
    out.retreat = resolveRetreatOrDestroy(state, attackerIdx, defenderHex, outcome, unitTypes, map, tileInfo,
                                          terrFx, transFx);
    if (out.retreat.destroyed) out.kind = CombatOutcomeKind::kSurrenderDestroy;
    if (out.retreat.retreated) {
        out.kind = outcome == MoraleOutcome::kRout ? CombatOutcomeKind::kRout : CombatOutcomeKind::kRetreat;
        out.retreatHexId = out.retreat.destinationHexId;
    }
    return out;
}
```

- [ ] **1.5** Build; run `[stage15][relocation]` and
  `'resolveAttack: kRangedMutual attacker rout/retreat*'`. Expected red:
  step 1 open (`1921 == 2020`), step 2 (`1921 == 2120`), step 3
  (`r.searched` false), step 3 finds nothing (`-1 == 2020`), slot test rout
  section (`hexId 1921 == 2020`), the updated resolveAttack test
  (`attackerRetreatHexId` ≠ 101), the supply test (`5 == 3`: the stub never
  touches supply), and the presentation test (string 28 shown instead of
  string 29; the `kAttackersWithdrewText` constant from 1.4 makes it compile).

### Step 2 — implementation

- [ ] **2.1** `retreat.cpp`: replace the three red stubs with:

```cpp
MoraleOutcome moraleCheck(const BattleState& state, int unitIdx, int opponentIdx, const SpreadTable& unitTypes,
                          const SpreadTable& weapons, const TerrFxTable& terrFx, const TransFxTable& transFx,
                          const TileInfoTable& tileInfo, const ScenarioMap& map, bool coverRearState) {
    const MoraleOutcome rout = routCheck(state, unitIdx, opponentIdx, unitTypes);
    if (rout != MoraleOutcome::kStandFast) return rout;
    return retreatCheck(state, unitIdx, opponentIdx, unitTypes, weapons, terrFx, transFx, tileInfo, map,
                        coverRearState);
}

AttackerRelocation chooseAttackerRelocation(const BattleState& state, int attackerIdx, int defenderHex,
                                            const SpreadTable& unitTypes, const ScenarioMap& map,
                                            const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                            const TransFxTable& transFx) {
    // g_ComboAttackerHex: 0048e740 never lifts its attacker (Q6), so it is the unit's hex.
    const int attackerHex = state.units[size_t(attackerIdx)].hexId;
    AttackerRelocation out;
    if (retreatHexAdmits(state, attackerIdx, attackerHex, unitTypes, map, tileInfo, terrFx, transFx)) {  // 4989d9
        out.hexId = attackerHex;
        return out;
    }
    const auto [col, row] = detail::hexColRow(attackerHex);
    for (const auto& [nc, nr] : hexNeighbors(col, row)) {  // 4989eb..498a55, d = 0..5
        // 004747e0 returns -1 off the original map. Port bound: that -1 is skipped (the
        // original would pass it on to 004748a0 and 00475530).
        if (!originalHexOnMap(map, nc, nr)) continue;
        const int hex = nc * 100 + nr;
        if (!directionToward(defenderHex, hex)) continue;  // 004748a0
        if (retreatHexAdmits(state, attackerIdx, hex, unitTypes, map, tileInfo, terrFx, transFx)) {
            out.hexId = hex;
            return out;
        }
    }
    // 498a5c..498a9a: 0048ab80(attacker, g_ComboAttackerHex, g_ComboDefenderHex, 0); the
    // result is not checked. Port bound (ledger WATCH): on -1 the original reaches the
    // CanStackUnitHere assert (combatrl.c 0xc35, 498af8) and its aftermath is not
    // determined; the port keeps the attacker on its hex.
    const RetreatTables t{unitTypes, map, tileInfo, terrFx, transFx};
    const std::optional<int> found =
        searchMode0(state, attackerIdx, attackerHex, defenderHex, attackerHex, kRetreatSearchBudget, t);
    out.searched = true;
    out.searchFailed = !found;
    out.hexId = found.value_or(attackerHex);
    return out;
}

MoraleOutcomeResult relocateBrokenAttacker(BattleState& state, int attackerIdx, MoraleOutcome outcome,
                                           int defenderHex, const SpreadTable& unitTypes, const ScenarioMap& map,
                                           const TileInfoTable& tileInfo, const TerrFxTable& terrFx,
                                           const TransFxTable& transFx) {
    MoraleOutcomeResult out;
    if (outcome == MoraleOutcome::kStandFast) return out;
    BattleUnit& attacker = state.units[size_t(attackerIdx)];
    if (outcome == MoraleOutcome::kRout) collapseRoutedUnit(attacker);  // 48f450, 48f46c
    const AttackerRelocation where =
        chooseAttackerRelocation(state, attackerIdx, defenderHex, unitTypes, map, tileInfo, terrFx, transFx);
    if (where.searched) attacker.outcomeCode = 2;  // 498a70 (+0xac), 498a7b (slot); no formation write
    attacker.attackedFromDir = {};  // kept from the pre-T7 port (DRAFTING DECISION 9)
    state.moveUnit(attackerIdx, where.hexId);  // 00497550; a no-op for the own hex
    out.kind = outcome == MoraleOutcome::kRout || where.searched ? CombatOutcomeKind::kRout
                                                                 : CombatOutcomeKind::kRetreat;
    out.retreatHexId = where.hexId;
    out.retreat.retreated = true;
    out.retreat.destinationHexId = where.hexId;
    if (out.kind == CombatOutcomeKind::kRetreat) {
        // 498b21: slot outcome still 1. 00403650(attacker, hex, 2) and the string-29
        // NOTICE come first (the shell presents the string from the kind); 00475180's
        // result is unused. 498b6a..498b9e: supply >= 2 loses 2, else drops to 0. The
        // 00494750(attacker, removed, 1, 0, 1) pool update and 00403650 are not ported
        // (ledger WATCH S15-B4).
        attacker.supply = attacker.supply >= 2 ? attacker.supply - 2 : 0;
    }
    return out;
}
```

  In `combat.h`, replace the first four lines of the `MoraleOutcomeResult`
  comment (`:1273-1276` at `9d2dd8a`, `// The full routCheck -> retreatCheck ->
  resolveRetreatOrDestroy -> outcome-` through `// ledger item 1 -- the two
  call sites were a near-verbatim ~15-line dup).`) with:

```cpp
// The full moraleCheck -> (rout collapse) -> resolveRetreatOrDestroy ->
// outcome-kind orchestration for resolveAttack's defender loop (the four
// defender rout sites; the 0048e740 attacker uses relocateBrokenAttacker).
```

  and DRY the classification in `resolveMoraleOutcome` (the second consumer
  of the routCheck → retreatCheck pair), replacing its first two statements
  with:

```cpp
    const MoraleOutcome outcome = moraleCheck(state, unitIdx, opponentIdx, unitTypes, weapons, terrFx, transFx,
                                              tileInfo, map, coverRearState);
```

- [ ] **2.2** `combat.cpp`: replace the attacker block (`:2622-2659` at
  `9d2dd8a`, from `    // Attacker-side rout/retreat -- Stage 7 Task 9 FIX
  ROUND, `0048e740`'s` through the `    }` that closes the outer `if`) with:

```cpp
    // Attacker-side rout/retreat: 0048e740's attacker slot (48f450..48f4bd), only for
    // kRangedMutual, gated on the PRIMARY defender's weapon Range > 1 and its outcome
    // kNone (still standing), skipped when the attacker is already destroyed. The
    // attacker never goes through 00498be0: relocateBrokenAttacker collapses a rout
    // and runs 00498990, which keeps a lone attacker on its own hex and never destroys
    // it (re/notes/combat.md Stage 15 T1 Q6, Q8). The melee attacker sites (48b3e2,
    // 48bfcd, 48cd6d, 48d986) have no port pass (out of scope, follow-up issue).
    if (result.dispatch == CombatDispatch::kRangedMutual && result.attackerOutcomeKind == CombatOutcomeKind::kNone &&
        primaryDefenderIdx >= 0 && result.defenderOutcomeKind == CombatOutcomeKind::kNone) {
        const int defenderRangeCol = weaponIntCol(state.units[size_t(primaryDefenderIdx)], weapons, "Range", 0);
        if (defenderRangeCol > 1) {
            const MoraleOutcome outcome =
                moraleCheck(state, attackerIdx, primaryDefenderIdx, unitTypes, weapons, terrFx, transFx, tileInfo,
                            map, result.dispatch == CombatDispatch::kRearAttack);
            const MoraleOutcomeResult morale = relocateBrokenAttacker(
                state, attackerIdx, outcome, result.defenderHexIdAtStart, unitTypes, map, tileInfo, terrFx, transFx);
            result.attackerOutcomeKind = morale.kind;
            result.attackerRetreatHexId = morale.retreatHexId;
        }
    }
```

- [ ] **2.3** Remove the now-unreachable `AttackResult::attackerTrappedDestroyed`
  (DRAFTING DECISION 10):
  - Post-T5 shape: T3 replaced `AttackResult::beepOnly` with `refusal` and
    rewrote only the `if (!result.ok)` branch of
    `BattleScreen::presentAttackResult` around `attackRefusalModalText`; T5
    added `dispatchAttackOutcome`, `ModalKind::kFlankWarning` and
    `AttackPlan::flankWarning` around it. None of them touches
    `attackerTrappedDestroyed`, the success-path retreat notice or the
    trapped-notice block, so the anchors below are comment and code text, not
    line numbers (the pre-Stage numbers are given only as a hint).
  - `combat.h`, struct `AttackResult` (pre-Stage :1484-1488): delete the four comment lines `// Symmetric with
    defenderTrappedDestroyed above, ...` through `// trapped branch) -- same
    distinction, same rationale.` and `bool attackerTrappedDestroyed = false;`.
  - `BattleScreen::presentAttackResult`, trapped-notice block (pre-Stage `battle_screen.cpp:978`): delete
    `        if (result.attackerTrappedDestroyed) modalQueue_.push_back(destroyText);`.
  - Same function, the "NARROWED (review round" comment (pre-Stage :952-953): replace
    `    // NARROWED (review round, spec-review catch): gated on` /
    `    // `defenderTrappedDestroyed`/`attackerTrappedDestroyed`, NOT on the`
    with
    `    // NARROWED (review round, spec-review catch): gated on` /
    `    // `defenderTrappedDestroyed` (00498990 never traps the attacker), NOT on the`.
  - `battle_screen_test.cpp:1824-1838`: delete from
    `    // The ATTACKER's own trapped destroy (kRangedMutual's second morale`
    through the second `    CHECK(s.arrivalModalMessage() == kDesertedText);`
    (the defender ranged/melee checks above it stay).
  - Then `grep -rn attackerTrappedDestroyed engine/` must print nothing
    (fix any comment that still names it).

- [ ] **2.3a** `BattleScreen::presentAttackResult`, success path after the
  `zeroDefenderShot(result)` early return (pre-Stage `battle_screen.cpp:909-923`;
  T3/T5 leave it as is): replace from
  `    // Retreat-notice modal BEFORE the result modal (gameplay.md §2's own`
  through `        modalQueue_.push_back("Sir, the defender's men have given up their ground.");`
  with:

```cpp
    // Retreat notices BEFORE the result modal (gameplay.md §2), in the original's
    // order: a defender's retreat (00498be0, string 28), then the 0048e740
    // attacker's withdrawal (00498990 498b21..498b53, string 29, only when its
    // slot outcome is still 1 = kind kRetreat). An attacker rout shows neither
    // (00498990 skips the notice; 00497760 is unported). Corrects the Stage 7
    // Task 10 reading that the attacker reused string 28.
    if (result.defenderRetreated) modalQueue_.push_back("Sir, the defender's men have given up their ground.");
    if (result.attackerOutcomeKind == CombatOutcomeKind::kRetreat) modalQueue_.push_back(kAttackersWithdrewText);
```

- [ ] **2.4** Build; run `[stage15][relocation]`, `[stage15][retreat-search]`,
  `'Stage 15 T7 [RE 00498990*'`, then the full suite serial and parallel.
  Expected: all green; count **1408** = 1402 + 6 (5 relocation cases, the
  supply case; the presentation case replaces an existing one).

### Step 3 — mutations (FULL suite)

- [ ] Run each mutant with part A's procedure and record the matrix.

| # | Mutant | Killed by |
|---|---|---|
| N1 | attacker own-hex-first removed (delete the 4989d9 `if`) | step 1, open field (2020 → 2120); resolveAttack kRangedMutual test (101) |
| N2 | step 2 adjacency test removed | step 2 (2020's N neighbour 2019 is first: expects 2120) |
| N3 | step 2 iterates d = 5..0 | step 2 (2121 before 2120) |
| N4 | step 3 forced outcome 2 removed | step 3 (`kind == kRout`, `outcomeCode == 2`) |
| N5 | step 3 also collapses (`collapseRoutedUnit` when `searched`) | step 3 (`formation == 1`) |
| N6 | search-failed bound destroys (evict, men 0) | step 3 finds nothing (`men == 100`, `!destroyed`) |
| N7 | attacker collapse dropped | slot test, rout section (`formation == 0`) |
| N8 | old search-or-destroy restored (`resolveMoraleOutcome` on the attacker) | resolveAttack kRangedMutual test (`hexId == 101`) |
| N9 | kind ignores `searched` (`kRetreat` for a retreat that searched) | step 3 (`kind == kRout`) |
| N10 | supply floor dropped (`attacker.supply -= 2` unconditionally) | supply test rows {1,0} and {0,0} |
| N11 | supply operand 1 instead of 2 | supply test row {5,3} |
| N12 | supply also charged on a rout / forced rout (guard removed) | supply test, rout and step-3 sections |
| N13 | string 29 gated on `kRout \|\| kRetreat` (or string 28 kept for the attacker) | presentation test (rout must show neither) |

### Step 4 — grinds (vs the T6 integrated tip)

- [ ] Run the seven grinds and `diff -u` each against the T6 tip.

**Expected: all seven byte-identical.** No baseline grind has an attacker
outcome (`out=att:none` on every ATK line; HARDEE1 and BULL1 print
`outcome=none` for the attacker). If the T6-tip logs show `out=att:rout` or
`att:retreat`, the attacker's `toHex=` now equals its start hex when it was
alone (attribute: `00498990` step 1), a defender-adjacent neighbour when it
shared its hex, and never `destroy` from morale; a withdrawing (kRetreat)
attacker's next ATK line shows its supply 2 lower (498b6a), and the combat
log's ATK `supply=` field may read 0 where the withdrawal emptied it.

### Step 5 — size check and commit

- [ ] `wc -l engine/src/rules/combat.cpp engine/src/rules/retreat.cpp
  engine/src/shell/screens/battle_screen.cpp`: combat.cpp ≈ T6 tip − 20;
  retreat.cpp ≈ 300; battle_screen.cpp ≈ − 8 (notice block and trapped line; watched under S11-4, must not
  grow).

```sh
git add -- engine/src/rules/retreat.cpp engine/src/rules/combat.h engine/src/rules/combat.cpp \
  engine/src/shell/screens/battle_screen.cpp engine/tests/retreat_search_test.cpp \
  engine/tests/combat_morale_test.cpp engine/tests/combat_invariants.h engine/tests/battle_screen_test.cpp
git commit -m 'fix(rules): relocate a broken ranged attacker like 00498990' \
  -m 'Own hex first, then a defender-adjacent neighbour, then the unchecked mode-0 search (outcome forced to 2); never destroyed. Rout collapse at 48f450; a withdrawal (outcome 1) loses min(2, supply) and shows string 29. The melee attacker sites stay out of scope.' \
  -m 'Co-Authored-By: <implementing model> <noreply@anthropic.com>'
```

Spec review, then quality review, on this commit.

---

## Close-out inputs for T10 (from Part B)

Ledger rows to add (WATCH):

| Row | Text |
|---|---|
| S15-B1 | `engine/src/rules/retreat.cpp` (`chooseAttackerRelocation`): `00498990` step 3 returning −1 reaches the `combatrl.c` 0xc35 assert (`498af8`) with an undetermined aftermath; the port keeps the attacker on its hex with outcome code 2. Revisit only with an oracle capture of a stacked ranged attacker whose every exit is closed. WATCH (note-only). |
| S15-B3 | `engine/src/rules/retreat.cpp` / `combat.cpp` (`resolveAttack`): the rout collapse (formation 0) runs inside the port's forward defender loop, so a routed defender still in reach fires back and takes the second-exchange decrement in formation 0; in the original all fire precedes the rout stores. Accepted deviation (coordinator ruling on DRAFTING DECISION 15); revisit with any reordering of the defender loop. WATCH. |
| S15-B5 | `engine/src/rules/orders.cpp:734` (`sweepRoutedUnitsForRally` → `resolveRetreatOrDestroy`): the half-start forced rout is a port stand-in for the unported `00497760`; with away = own hex the mode-0 search uses d = 0. Port bound; replace when `00497760` is ported (T10 new issue). WATCH. |
| S15-B4 | `engine/src/rules/retreat.cpp` (`relocateBrokenAttacker`): on a withdrawal (`498b21`) the port applies string 29 and supply −min(2, s) but not `00403650(attacker, hex, 2)` or `00494750(attacker, removed, 1, 0, 1)` (neither walked). WATCH. |
| S15-B2 | `engine/src/rules/retreat.cpp` (`retreatFacingDirection`): when no `004337d0` entry neighbours the origin the original asserts and indexes its row tables with d = 6; the port uses d = 0. Never observed in the Q5 sweeps. WATCH (note-only). |

Notes (`re/notes/combat.md`, Stage 15 close-out): the T6/T7 port bounds above;
the half-start forced retreat now uses the mode-0 search with d = 0 (still a
stand-in for `00497760`); trapped tallies unchanged (Q8 addresses vs
`state.md`); string 29 and supply −2 for a withdrawing attacker not ported
(DRAFTING DECISION 8).

---

## DRAFTING DECISIONS (for the coordinator)

1. **`retreatHexAdmits` arrives in T5, not T6.** *Ruled: T5 introduces it with this exact signature and code; T6 moves it and verifies it is identical (Steps 1.1, 3.3).* Part A's T5 flank probe
   (`0048a490` mode ≠ 0, Q4) needs `004dca30` and lands first. Signature:
   `bool retreatHexAdmits(const BattleState& state, int unitIdx, int hexId,
   const SpreadTable& unitTypes, const ScenarioMap& map, const TileInfoTable&
   tileInfo, const TerrFxTable& terrFx, const TransFxTable& transFx);` —
   declaration and final body exactly as in T6 Steps 3.3 and 4.1, plus the
   "`004dca30` order" test case. Proposal: T5 defines it in `combat.cpp`
   immediately before `findRetreatHex` (with the test in
   `retreat_search_test.cpp`, which T5 then creates); T6 Step 1 moves it with
   the family and T6 skips Step 3.3's stub. Mode ≠ 0 calls it on hexes with no
   bounds check; that is safe (off-map ids hold no units, `retreatAdmits`
   refuses them).
2. **Collapse lives in `resolveMoraleOutcome`, not `resolveRetreatOrDestroy`.**
   `orders.cpp:734` (the half-start forced retreat) also calls
   `resolveRetreatOrDestroy` with kRout, and no pinned store applies there.
   Consequence: from T6 until T7 the `0048e740` attacker (sharing
   `resolveMoraleOutcome`) collapses too, which is its own `48f450` store.
3. **Outcome code 5 on every trapped removal** (`498e1f`), including the
   half-start path. Required, not optional: after the collapse a trapped
   router would otherwise keep code 2 and `sweepRoutedUnitsForRally`
   (`orders.cpp:678`, no `men` guard) would roll stat recovery and rally for a
   removed unit every half. Side effect: an evicted trapped unit also drops
   out of `sweepIdleUnitsForAutoRest` (`orders.cpp:650`), and a unit trapped
   at half start stops being re-swept (today it keeps code 2).
4. **PORT BOUND, not faithful: the half-start forced rout (`orders.cpp:734`).**
   The original runs `00497760` there (deferred to its own issue, filed at
   T10); the port reuses `resolveRetreatOrDestroy` with away = the unit's own
   hex, and the new search then takes Q5's `count == 0` value d = 0 (probes
   S, SE, SW, NE, NW; N never tried; today's code tries N first). Ledger WATCH
   S15-B5; replaced when `00497760` is ported. Baseline check: none of the
   five baseline combat logs (`re/export/stage15-evidence/baseline/*.log`) has
   a routed unit at any half start — every MOV line is `outcomeCode=0->0`,
   every ATK line `out=att:none/def:none`, no Rally line — so the T6
   byte-identical prediction stands for the baseline; it must be re-checked
   against the T5-tip logs (part A decision 8 already expects 2VICKS5 to
   change).
5. **No-match `d`** (no line entry neighbours the origin): port bound d = 0,
   WATCH row S15-B2.
6. **Adjacent away hex → `directionToward`** (no `00475620` bound) instead of
   running the line rule for it too. They differ only when the away hex is
   off the original's playable area (row ysize−1, column xsize−1, odd column
   row 0), where the line rule would hit decision 5.
7. **Trapped tallies unchanged.** Q8 pins `0x7d0f98` (surrender) and
   `0x7d0f90` (desertion); `state.md` maps the report rows to `005f4184`
   (set 3, "Men Surrendered") and `005e066c` ("Men Deserted"). The link
   between the two pairs is not pinned, so both stay in `losses.eliminated`.
8. **REVERSED by the coordinator:** string 29 and supply −2 for the
   withdrawing attacker are in T7 (pin table at the head of T7). Remaining
   bounds: `00403650(attacker, hex, 2)` and the `00494750` pool update are not
   ported (WATCH S15-B4).
16. **Withdrawal supply vs the per-attack −1 (`combat.cpp:2694-2698`).** The
    port charges the withdrawal inside the attacker block, before the flat
    attack cost; the original's relative order is not pinned. The final
    supply is the same either way (both give max(0, s − 3)); only
    `AttackResult::supplyCost` can read 0 instead of 1 when s ≤ 2.
9. **Attacker facing history** is still cleared on relocation (pre-T7 port
   behaviour, inherited from the `00498be0` reading). `00498990` itself does
   not clear it; `00497550` was not walked.
10. **`AttackResult::attackerTrappedDestroyed` is removed** in T7 (unreachable
    once `00498990` replaces the search-or-destroy). Alternative: keep it as
    an always-false field.
11. **Step 2 off-map neighbour:** `004747e0` returns −1 and the original feeds
    that −1 to `004748a0`/`00475530`; the port skips it.
12. **No memoisation of the search.** The faithful search has no visited set,
    so a large friendly blob with no exit and a two-unit origin stack can
    branch up to five ways for 11 levels. The result is a pure function of
    (origin, away, budget) for a fixed state, so a memo would be behaviour-
    neutral, but it is not added (no evidence of a slow case; the loop back to
    a lone origin ends most searches at depth 2).
13. **Declarations stay in `combat.h`** (no new `retreat.h`): every caller
    already includes `combat.h`, and a separate header would need
    `MoraleOutcome`/`MoraleOutcomeResult` from `combat.h` anyway.
14. **`fleeTerrain` promoted to `combat_test_util.h`** (second consumer) rather
    than copied into the new test file (no other test file defines one).
15. **The collapse runs before the port's return fire.** The port resolves
    each defender's morale inside the forward loop, then runs return fire and
    the second-exchange `applyDecrement(kDefend)` (`combat.cpp` ~:2438-2620 at
    `9d2dd8a`); in the original all fire precedes the rout stores. After T6 a
    routed defender still in reach fires back with formation 0, which changes
    its TERRFX row and the class-5 mounted scale (`combat.cpp:651-653`,
    `:749`). This is the pre-existing in-loop ordering deviation
    (`combat.cpp:2366-2376`) newly reaching formation. Options: accept and
    record (proposed), or have return fire read a pre-morale formation
    snapshot. Either way the T6 tests do not depend on it. **Ruled: accept
    and record; ledger WATCH S15-B3 at close-out.**

## Contradictions found in the inputs

- `attack_grind_test.cpp:314-316` (fixed by T6 Step 6a) says Hall's Bde (2021) is at hex 6959; the
  shipped `HARDEE1.UDT` places 2021 at **6856** (6959 holds 1010). The T6
  corpus test asserts 6856.
- The spec's Lane B test "formation is 0 and outcome code is 2 … on both the
  found and the trapped branch" cannot hold after the trapped branch:
  `498e1f` overwrites the code with 5 (Q8). T6 asserts formation 0 and code 5
  there, and proves the before-search order through the destination-change
  test.
- The brief says "defender rout collapse at the six pinned sites"; two of the
  six (`48c121`, `48dabc`) are exchange-2 sites with no port pass, so four are
  wired.

## Coordinator rulings added after T5 (2026-11-19, binding on T6 and T7)

These override task text where they conflict. Part A's trailing ruling
sections also bind (C5 `originalHexOnMap` before every `retreatHexAdmits`
call; comments state current behaviour, address and confidence, with no
history narration; message refusals are modal-only).

**State of the tree at T6's base.** Test count is 1397 (this part assumed
1388), so T6 ends at base + 14 and T7 at T6 + 6; "previous tip + N" is the
binding figure. `combat.cpp` is 2629 lines. `retreatHexAdmits` already exists
immediately before `findRetreatHex` (added by T5) with a test in
`attack_ladder_test.cpp`. The flank probe (`flankHexAdmits`,
`flankFallbackExists`) lives in `rules/attack_plan.cpp`. The shared test
helpers are `passWorthiness`, `passDifficultyGate`, `passMeleeLadder` and
`kGateReadyStat` in `combat_test_util.h`; any test that drives a real attack
must make its attacker pass the ladder with the smallest helper that does
so, without changing what the test is about.

**T6 also does (folds from the T5 reviews):**

- When moving `retreatHexAdmits` to `rules/retreat.cpp`, rewrite its header:
  drop the "(T5)" tag and replace the sentence claiming no bounds test is
  needed with "every caller applies `originalHexOnMap` first".
- Move `flankHexAdmits` / `flankFallbackExists` out of `attack_plan.cpp` to
  sit beside the `0048a490` mode-0 search in `retreat.cpp` (they are mode 1
  of the same routine), and have them use T6's `00434230` direction helper
  instead of `directionToward`. One on-map-then-admit wrapper serves both
  modes. Behaviour must not change for adjacent hexes; state in the report
  whether the direction helper can differ from `directionToward` for the
  flank probe's inputs.
- Move the admission test to `retreat_search_test.cpp` and drop the
  parenthetical from its name.
- `strictApproachExists` comment (`attack_plan.cpp`), bound (a): add that the
  original prices the step with the hex's `+0x1c` value instead of `+0x10`
  when the unit's outcome code is 2 (routed) (`0045e900`, `45eaa3`).
- Comment minors: `charge_screen_test.cpp` (~:771-785) move the
  roster-level-hex rationale to `makeApproachChargeModel`'s header and drop
  "earlier draft"; `movement.h` (~:417) lead `strictStackingMoveRange`'s
  comment with "returns remaining MP per hex"; `combat_eligibility.cpp`
  (~:126) "(DRAFTING DECISION 9)" becomes "ledger WATCH";
  `attack_ladder_test.cpp` (~:19) re-wrap, and (~:501-512) give the no-leader
  block its own section.

## Coordinator rulings added after T6 (2026-11-19, binding on T7)

**State of the tree at T7's base.** Test count is 1413 (T6 landed two more
cases than planned: the memo tests), so T7 ends at base + 6. `combat.cpp` is
2442 lines, `retreat.cpp` 245. The retreat search carries an exact per-call
memo keyed on (origin, away, budget); it replaces drafting decision 12. T7's
"unchecked mode-0 search" for the attacker reuses the same search and memo.

**T7 also does (folds from the T6 reviews):**

- **Hex id helper (pays ledger S14-7).** Promote `hexColRow` to `movement.h`
  and add `hexIdOf(col, row)`; use both in `retreat.cpp`, at the `los.cpp`
  and `indirect_fire.cpp` sites the ledger row names, and in the test
  helpers that split or compose ids by hand (`SearchBoard::onMap`,
  `blockNeighbours`).
- **Outcome codes.** Introduce named constants for `BattleUnit::outcomeCode`
  values 0, 2 and 5 in `battle_state.h` and use them at every writer and
  reader (`retreat.cpp`, `orders.cpp`, the attacker store T7 adds).
- **`searchMode0` bounds.** If the attacker path needs a loop variant, first
  reduce the three overlapping bounds tests to one leading
  `originalHexOnMap` test and name the root predicate `isFallbackRoot`, so
  both share it. Otherwise leave the loop as it is.
- **`retreatFacingDirection`.** Replace its inner neighbour loop with
  `directionToward` if, and only if, that is exact neighbour membership
  (verify by reading it).
- **`resolveRetreatOrDestroy`'s `outcome` parameter** is now only a
  stand-fast guard. Either drop it (callers gate on stand-fast) or correct
  the `combat.h` comment to say the function never collapses and that the
  half-start sweep's units are already routed.
- **`retreatHexAdmits`** is public with an unenforced precondition (every
  caller applies `originalHexOnMap` first). If T7 adds no caller outside
  `retreat.cpp`, make it file-local and expose the checked form
  (`admitsOnOriginalMap`) for tests.
- **Comments.** Remove history narration in the `combat.h` retreat
  declarations and the attacker-side text T7 makes stale, and in
  `battle_state.h` (the outcome-code "FIRST writer … now the SECOND" text).
- Optional: add `CHECK(deep > 10)` at the end of the 300-board equivalence
  test so the own-hex branch count is pinned.

**New-issue candidate for close-out (not T7 work).** The original's on-map
test `00475620` treats the map's last column, last row and odd-column row 0
as off-map, and its move-cost routine `0045e900` refuses moves onto them.
The port's movement allows them (on turn 1 units can reach 14 such hexes in
BULL1, 30 in 2VICKS5, 19 in MALVER2). Evidence:
`re/export/stage15-evidence/t6-spec/edge_probe.txt`.

## Coordinator rulings added after T7 (2026-11-19)

T7 is integrated at `78e3504` (1421 tests). Two drafting decisions in this part
were superseded by bytes found in the T7 spec review:

- **Decision 9 (attacker `attackedFromDir` clear) is superseded.** `00498990` and
  `00497550` never write roster `+0xa4..+0xa9`; only the unported `00497760`
  clears it (`497d71`) for an outcome-2 attacker. The port clears it only for a
  kRout attacker.
- **Decision 16 (flat supply −1 order "not pinned") is superseded.** `0048e740`
  charges the attacker's flat −1 at `48ed75..48ed95`, before the defender loop;
  `0048dee0` at `48e377..48e385`. The port now charges it after the attacker's
  morale check and before the relocation, so `supplyCost` is 1 for every resolved
  attack. **Port bound (WATCH S15-B14, new-issue candidate):** the original's
  defender and attacker morale checks read post-decrement attacker supply; the
  port's read pre-decrement supply. Reach: attackers entering with supply
  exactly 1 (kRangedMutual and kShortNoReturn). Pre-existing, not introduced by
  T7. The supply-1 row of the T7 supply-order test pins the port bound and
  changes when the issue is fixed. The melee wrappers `0048aba0`/`0048c510` have
  not been walked for this.
- Step 1 of the relocation goes through the full `004dca30` (`4989d9` → `4dca49`);
  the plan's bare-admission code was wrong.
- `engine/src/rules/movement_internal.h` was deleted after the `hexColRow`/`hexIdOf`
  fold emptied it; accepted. New file `engine/src/rules/combat_basics.h`
  (`weaponIntCol`, `weaponIsIndirect`, `roundHalfAway`) pays S14-6 for
  `los.cpp`/`indirect_fire.cpp`.

Close-out inputs added by T7 (T10): new-issue candidates — S15-B14 above;
`0048dee0` calls `00498990(0)` unconditionally at `48e54c` after lifting the
attacker at `48e454`; rout stores stat7 ← 1 at `48f195`/`48f2be` unported; the
original runs the attacker check against the last standing Range > 1 defender
(`48f22c..48f275`), the port against the primary defender. WATCH rows S15-B7
(update), B9–B11, B13, B15 and the paid rows (S14-6 partly, S14-7, S15-B8,
S15-B12) are listed in `re/export/stage15-evidence/briefs/t7-quality-fixes.md`.
