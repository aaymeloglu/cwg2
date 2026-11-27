# Stage 30 pins: #118, #111, #110, #119

Labels: **(bytes)** read this pass from `gamefiles/WIN95/Cwg2.exe` with `re/export/stage15-evidence/disasm.py`;
**(decomp)** Ghidra export only; **(corpus)** an existing corpus test or log; **(inferred)**.
Port source: `/Users/aaymeloglu/git/cwg2-stage29` (branch stage29-77 @ d320996).
Roster: base `[0x7d0fc0]`, count `g_NumUnits [0x7d0bd8]`, stride `0xf8`; `+0xb4` side, `+0xb8` origMen, `+0xbc` men.
Cell: base `0x636340`, stride `0xa8`; `+0x3c` owner (`0x63637c`), `+0x50` occupants (`0x636390`), `+0x60` count (`0x6363a0`).

Suggested order: **#119 first.** With no `aiprefs.txt` the threshold is 0 and every plan is Attack before
either ratio is read, so #118 cannot show up in any grind until #119 lands and the grinds are re-baselined.

---

## #118 `ai_CalcMenRatio` `0043b250`

### What `+0xbc` is
- **Current men** (`BattleUnit::men`, `.UDT` column 20 "men"). `+0xb8` is origMen (column 21).
  - Evidence: dyntrace 2026-07-11. `+0xbc` drops with casualties and `+0xb8` stays fixed
    (`docs/formats/udt.md:28-31`, `re/types.h:82-97`, `re/notes/combat.md:498`, `:4456`).
  - It is the only roster field `00462acb` writes in the casualty closure (`combat.md:8295`).
  - The port field is `battle_state.h:46` `int men; // +0xbc: current strength`. (corpus/dyntrace; offsets bytes)
- Stale contradicting lines, both still saying `+0xbc` = origMen: `re/notes/unitgfx.md:380` and
  `re/notes/battlefield.md:867` (the second has a later correction block at `:953`). Draft D1.

### The function (bytes, `43b250..43b2e1`)
```
ebx = sumA = 0; ebp = sumB = 0
for i in 0 .. [0x7d0bd8]-1:            43b25b jle; 43b28f add esi,0xf8; 43b295 dec ecx
    s = rec[i].+0xb4                    43b27d
    if s == arg1: sumA += rec[i].+0xbc  43b27f..43b283 (esi = rec+0xb4, [esi+8] = +0xbc)
    elif s == arg2: sumB += rec[i].+0xbc 43b288..43b28c
if sumB == 0: return 1000.0             43b298..43b2a4 (0x408f4000_00000000)
return (double)sumA / sumB               43b2ae..43b2d2 fild/fidiv (43b2c9: the Pentium-FDIV-safe
                                          _adj_fdiv path, same quotient)
```
- **No gate in the loop.** It does not test men > 0, `+0xac` outcome, hex, or arrivalTurn.
  - Every record in the roster counts: on-board, pending reinforcements (arrivalTurn != 0), and off-board records.
  - Records deleted by `0046c670` are gone: it shifts the roster down and decrements `[0x7d0bd8]`
    (`combat.md:8929`, bytes in Stage 22).
- Signed int sums. The `sumA == 0` case with `sumB > 0` gives 0.0. Only `sumB == 0` takes the 1000.0 arm.

### Caller and operand order (bytes)
- The only caller is `0043af20` (`--xref`: `call at 0043b048`).
- Arguments: `43b046 push ebx` (other), then `43b047 push edi` (side), so the call is `0043b250(side, other)` = own men / other men.
  - `edi` = the side argument (`43af61`).
  - `ebx` = 1 when side is 0, else 0 (`43af65..43af73`). This is the same pair as `0043b2f0`.
- The result goes to `[esp+0x1c]` (`43b04d fstp [esp+0x24]` with 8 bytes still pushed). Its consumers:
  - The fallback, `43b10a..43b134`: `threshold <= menRatio` → 0 (Attack). Otherwise `1.0 < vpHexRatio([esp+0xc])` → 1, else 0.
  - The two hint arms, `43b0a0..43b0f0` and `43b175..43b1e8`, read the same `[esp+0x1c]`. The port does not model them; it assumes no hint (ai_planner.cpp:186-197).

### Port today
- `computeStrategyCandidate` (`engine/src/rules/ai_planner.cpp:226-241`) computes `(Σ men(side) + 1) / (Σ men(other) + 1)`.
  - The sums run over `state.units` only.
  - It has two callers: `calculateGlobalStrategyFresh` (`:246`) and `calculateGlobalStrategyPersisted` (`:258`).
  - Both are reached from `planAiTurn` `:1147-1149`.
- Differences from the original:
  1. The +1 smoothing. There is no 1000.0 arm.
  2. `state.pendingReinforcements` is excluded, but the original counts their `+0xbc`.
  3. Load-dropped off-board units (hex 99999 with arrivalTurn 0) are in neither vector (`battle_state.cpp:276-279`). The
     original keeps them. **The corpus has 0 of them** (`orders.md:3375`, the `#56 corpus` test), so this is a bound
     and not a behaviour difference.
  4. Removed units (outcome 5) stay in `units` with `men = 0`: `retreat.cpp:278` and `melee_resolution.cpp:440`.
     So they add 0, the same as the deleted record. The #64 DEVIATION (the port zeroes the men of a trapped unit)
     already covers the one case where the original keeps `+0xbc`.
  5. Casualty-only men-0 units add 0 in both.

### Smallest correct change (pick-off)
- In `computeStrategyCandidate`, replace the lambda and the ratio:
  - `sum(s)` = Σ `u.men` over `{&state.units, &state.pendingReinforcements}` where `u.side == s`.
    The `for (const auto* units : {&s.units, &s.pendingReinforcements})` sibling is already in `org_chart.cpp:24`
    and `leader_replacement.cpp:65`; reuse that shape.
  - `menRatio = sumB == 0 ? 1000.0 : double(sumA) / double(sumB)`. A small `menRatio(state, a, b)` next to `vpHexRatio`
    mirrors `0043b2f0`'s helper.
- Inputs: `BattleState` only. No signature change, and the two callers are unchanged.
- Tests:
  - 1000.0 when the other side has 0 men.
  - A pending reinforcement counts.
  - Removed and men-0 units add nothing.
  - Exact ratio with no +1: for example 90/100 against threshold 0.9.
- Fixtures to check: `ai_planner_test.cpp:129` and `ai_turn_test.cpp:238` (threshold 1.0). Most strategy tests force the
  result with ±1e9 thresholds (`ai_planner_test.cpp:435`, `:458`; `ai_turn_test.cpp:1248`) and do not move.
- Attribution needs #119. Today every grind has threshold 0, so `0 <= menRatio` always holds and the change shows nothing.

---

## #111 `00435300` / `00435480` ownership terms

### Where they sit (bytes for the call sites, decomp for the bodies)
- `00435300` has one caller: `00435120` at `4351e1`. Its only caller is `0043b8b0` (decomp `:14`).
  - That is the `+0xc` objective recompute for group orders 6 / 0xe (Attack / AggressiveAttack).
- `00435480` has one caller: `00435210` at `4352d7`. Its only caller is `ai_AssignDefensiveGroupOrder` `0043bbb0`
  (decomp `:17`), in the `+0x28 == 8` (Defend) branch.
- Both wrappers do the same set-up, then call the scorer:
  1. Snapshot the leader unit's roster record.
  2. Zero `+0x60..+0x67`.
  3. Set formation to 0.
  4. `00435660(buf)`: every 6th hex from (2,2), cap 2000.
  5. `state_RecomputeMoveRange(unit, 0, 0xfa | 500, 0, 0)`. This fills the reach table `0x529350`
     (stride 0x10, 99999 = unreachable).
  6. `00435bb0(group)`: the rounded mean (col, row) of the group's units.
  7. Set formation to 1, call the scorer, then restore the record. (decomp)

### `00435300(unit, fallbackHex, list, n)` (bytes, `435300..435472`)
```
best = -1; bestHex = 99999
for h in list[0..n):
    if reach[h] == 99999: continue                     435372
    00437d20(unit, h, 3, buf, &m)                      435398  (all on-map hexes within 3, centre included,
                                                                 cap 2000 -- decomp; so m >= 1)
    score = 0
    for g in buf[0..m):
        score += 00436ba0(unit, g)                     4353d1  ai_ScoreHexDefensiveValue
        o = owner(g)                                   4353fc  [cell(g)+0x3c]
        if unit.side != o and o != 2: score += 0x28    435403..435411
    avg = score / m   (idiv, truncates toward 0)       435421
    if avg > best: best = avg; bestHex = h             435425 jge (strict: first max wins)
return bestHex != 99999 ? bestHex : fallbackHex        435448..435461
```
The ownership term comes **after** the scorer, once per gathered hex. +40 means an *enemy-owned* hex. Unowned (2)
and own hexes add 0.

### `00435480(unit, fromHex, list, n, group)` (bytes, `435480..435657`)
```
t = 00435e60(group, fromHex, 10); if t == 99999: t = 00435c80(group)   4354b1..4354c7
best = -1; bestHex = 99999
for h in list[0..n):
    if reach[h] == 99999: continue                     435522
    if dist(fromHex, h) < dist(t, h): continue         435541..43555b (00434080; keeps h no nearer fromHex than t)
    00437bb0(unit, h, 3, buf, &m)                      435577  ai_DrlFindNearbyFriendlyHexes
    score = 0
    for g in buf[0..m):
        score += 004369e0(unit, g)                     4355b4
        if count(g) > 0: score -= 10                   4355dc..4355e5  [cell+0x60], any occupant, own side too
        if unit.side != owner(g): score -= 0x28        4355ee..435601  (owner 2 included)
    avg = score / m (idiv); if avg > best: ...         435611..435625
return bestHex != 99999 ? bestHex : fromHex           435638..435646
```
- Term order per gathered hex: scorer, then occupancy −10, then ownership −40.
- **Divide by zero:** the bytes divide by `m` with no zero check (`43560e`, `435611`).
  - `00437bb0` admits on-map hexes within the radius that are empty or friendly-occupied, and rejects enemy-occupied
    ones (decomp `:50-51`).
  - The centre `h` passed the reach-table test. A hex the unit can reach should not be enemy-occupied, so `m >= 1`.
    (bytes for the division; reach ⇒ not enemy-occupied is inferred)
  - `00437d20` always includes the centre hex, so `00435300` cannot hit this case.

### Port today
- **Neither function, nor either wrapper, exists.**
  - `computeObjectiveHex`'s Attack arm (`ai_planner.cpp:403-424`) is the owner-ruled stand-in for
    `00435120` → `00435300`: the nearest living enemy's hex.
  - `assignDefensiveGroupOrder` (`:331-334`) only maps Naval to Retreat. The order-8 branch (`00435210` → `00435480`,
    then `00436fc0` / `00437020`, which can escalate to 9 / 10) is approximated out. The comment block is at `:313-330`.
- Ported pieces they would reuse:
  - `findNearbyFriendlyHexes` (`00437bb0`, `:810`)
  - the `004369e0` scorer (`:700-780`)
  - `hexDistance` (`00434080`)
  - `ownerAt`
- Unported pieces:
  - `00436ba0` (`ai_ScoreHexDefensiveValue`)
  - `00437d20` (radius gatherer, no friendly filter)
  - `00435660`, `00435bb0`, `00435e60`, `00435c80`
  - the reach-table run with budgets 0xfa / 500 on a record with formation 1 and `+0x60..+0x67` zeroed
  - `00436fc0` / `00437020` (the rest of the order-8 branch)

### Verdict: bigger than a pick-off
There is no counterpart to add the terms to. The smaller options for Andy:
- **(a) Defer #111** until the objective recompute (`0043b8b0` → `00435120` → `00435300`) is a stage of its own.
  Record the terms in `ai.md` now. Nothing changes in the port.
- **(b) Port `00435120` / `00435300` only.** This replaces the Attack-arm nearest-enemy approximation.
  - It needs `00435660`, `00435bb0`, `00437d20`, `00436ba0`, and a reach run with budget 0xfa.
  - `00436ba0` is the largest unknown: it is unported and its body was not opened this pass.
  - It changes AI behaviour in every attack-order group.
- **(c) Port `00435210` / `00435480`, plus `00436fc0` / `00437020`, to make the order-8 escalation real.**
  `00435480` alone has no consumer without them.
- (b) and (c) are each a stage-sized lane. Neither is a pick-off.

---

## #110 `00490430` target owner (`4907b9`, `490bee`)

### The two sites (bytes)
Both sit in the code-0 tail and read the **final** hex: the aimed hex on a hit, the `00461ed0` scatter hex on a miss.
The col / row pair `[esp+0x10]` / `[esp+0x14]` is recomputed from `*edi` after the scatter (`490777..49078e`). On a
hit `490771 jne 490796` keeps the aimed hex.

- **Site 1, `4907b9..4907d3`**, entered with `esi == 0` (`490796`):
  - owner `== attacker.+0xb4` → `je 490875`, skipping the notice loop.
  - Otherwise `4907d9..4907e1`: `count > 0` → loop over the occupants with
    `00463840(occ, [0x4f9ed4], target, 0, attacker)` (`490817`). A result of 1 shows NOTICE / 20 and a result of 2
    shows SURPRISE / 21 (`49084c..49086d`, modal 0x66). A count of 0 → `jle 490875`.
  - Both arms join at `490875`. From there `ebp` / `ebx` are rewritten before they are read (`4908e8`, `4908f9`).
- **Site 2, `490bee..490c07`**, at `LAB_00490bc9` (`490bcb`: `esi != 0` → `4911cf`, so code 0 only):
  - owner `== side` → `je 490e57`. This skips the fish-in-barrel 0x69, the artillery-retreat 0x6a and the
    counter-battery 0x6b questions.
  - Otherwise:
    1. `490c0d cmp [+0x60], 2; jne`: the 0x69 modal is asked only with 2 occupants.
    2. `004911e0(col, row)` (`490c59`): it returns 0 when `count <= 0` (`49120c jle 49124e; 49124e xor eax,eax`), and
       otherwise 1 when an occupant's weapon Range > 1. A 0 → `je 490e57`.
    3. Only past that come the class 9 / 10 scan and the 0x6a / 0x6b questions.
  - Both arms join at `490e57`.

### What each arm does for an empty final hex: the same thing
- Hostile arm, site 1: the count-0 jump lands on `490875`, the same target as the own-hex `je`.
- Hostile arm, site 2: count != 2, so no 0x69. `004911e0` returns 0, so it jumps to `490e57`, the own-hex target.
  `[0x4f9ee8]` stays at the 0 that `00416c10` reset.
- **So the owner byte has no observable effect on an empty target.** On an occupied target, owner equals the occupant's
  side by the load and move invariant, so it has no effect there either. (bytes; the `0046c670`-free invariant is from
  pins-77 §1)

### Port counterpart
- It is **not** in `combat_eligibility.cpp`. `portOnlyGates` (`:23-35`) is a port-only, pre-ladder refusal of a
  friendly-occupied target. It is not a counterpart of `4907b9` / `490bee`.
- The real counterpart is `BattleScreenInput::finishIndirect` (`shell/screens/battle_screen_attack.cpp:262-285`).
  - `finalOccupants[0].side == attackerSide` → Just Artillery, with no notice and no stack choice.
  - Otherwise it runs `orderLadderNotice` (`combat_eligibility.cpp:232`, an occupant loop) and `stackChoiceRequired`
    (`combat.cpp:155`, `occupants.size() != 2` → none).
  - An empty final hex therefore takes the hostile branch, and both of those calls return nothing. This matches the
    original exactly.
- Direct ranged fire puts its notice in `attack_plan.cpp:99-105` `withNotice`, on an occupied enemy target (portOnlyGates).

### Can owner and occupant disagree in the port (Stage 29 seed)?
- **Occupied hex, rules code: no.**
  - Load: seed field 7, then stamp the occupants (`battle_state.cpp:289-303`).
  - Every placement goes through `placeUnitInRosterOrder` (`:162-164`), which stamps: arrivals (`turn.cpp:88`), the melee
    advance or return (`melee_resolution.cpp:354`, `:359`), the retreat partner (`retreat.cpp:394`) and abatis
    (`abatis_strip.cpp:31`).
  - Moves stamp every path hex (`movement_flow.cpp:295`). The path excludes the origin and includes the destination
    (`movement.h:95`).
  - Retreat stamps (`retreat.cpp:258`).
  - Undo restores the stepped hexes' prior owners and returns the unit to its own hex, which it already owned.
  - Restore re-stamps the occupants (`battle_restore.cpp:183-189`).
- **Exception, tooling only:** `shell/attack_grind.cpp:143` `model.state.moveUnit(*attackerIdx, destHex)` does not
  stamp. In a grind the attacker's new hex can keep the other side's owner. Hand-built test states that call
  `moveUnit` directly can do the same. Draft D2.
- **Empty hex: yes, by design.** The owner is whoever last stood there, and the port has no occupant to read. As shown
  above, this does not matter here.

### Smallest change
- **None needed for behaviour.**
  - Recommend closing #110 with the byte argument above, plus a one-line comment in `finishIndirect` saying that the
    owner read (`4907b9` / `490bee`) and the occupant read agree on every final hex.
  - Do **not** swap to `ownerAt(finalHexId)`: it is behaviour-neutral, and it would expose the grind and test-state
    owner gap (D2).
- If Andy wants the read to match the original's form anyway, make it after D2 is fixed. The test is
  `ownerAt(shot.finalHexId) == attackerSide`, at the same site.

---

## #119 grind `aiprefs.txt`

### How the file is found (port)
- `loadAiPrefs(paths)` opens `paths.execDir / "aiprefs.txt"` (`gamedata/aiprefs.cpp:39`). A missing file returns
  `AiPrefs{}` unchanged, which matches `ai_ReadPrefs`: `0043c430` does a bare `fopen`, relative to the CWD.
- `execDir` is meant to be the directory beside `Cwg2.exe` (`gamedata_paths.h:12-22`). Every construction site sets it to
  the data root instead:
  - `main.cpp:452` `GameDataPaths{root, root}`, the headless `--screenshot` / `--ai-side` runner, used by the grind
    script's `a` runs.
  - `main.cpp:723`, the `--scenario` pre-load (manifest lookup only).
  - `main.cpp:925`, **the interactive shell.**
- `root` is `--data` or else `CWG2_DATA` (`main.cpp:179-186`). The file ships only in `gamefiles/WIN95/aiprefs.txt`
  (also `WIN31/`). `iso/CWG2DATA/` has none.
- So **the interactive game has the same fault, not only the grinds.** The original install always has the file
  beside the exe.
- The only reader is `BattleScreen::enter` (`battle_screen.cpp:1671`), and only when a side is AI-controlled.
  - The `g` (`--grind-unit`) runs never build `AiPrefs`, so they cannot change.
  - The `a` runs (`--ai-side`) are the ones affected.

### Missing file versus shipped file (`aiprefs.h`, the shipped file)
| field | no file | shipped |
|---|---|---|
| attackThreshold | 0.0 | 1.0 |
| changeChance | 0 | 50 |
| hqOrderFromGlobalChangeChance | 0 | 50 |
| groupOrderFromHqChangeChance | 0 | 50 |
| defensiveVpWeight | 10 (static init) | 10 |
| defensiveMoraleWeight | 15 (static init) | 15 |

- With no file, a standing strategy or order is never revised: every change chance is 0.
- With the shipped file, the persisted path and the HQ / group revision paths roll `rand() % 100 < 50`. That draws
  the chance RNG and changes AI move sequences, not only the strategy.

### Smallest fix (pick-off)
- One resolver beside `resolveDataArg`: `--exec-dir <dir>`, else `CWG2_EXEC_DIR`, else `root` (today's behaviour).
- Use it at all three `GameDataPaths{root, root}` sites, in a single helper (`resolveGamePaths(argc, argv)`).
- In the grind scripts, add `--exec-dir /Users/aaymeloglu/git/cwg2/gamefiles/WIN95` (or export the env), then re-baseline
  the `a` runs.
  - Stage 29's probe: BULL1-ai0 Attack → Defend, MCDL1-ai1-end1 Defend → Attack.
  - The change-chance draws can move other runs too.
- Optional: a fallback of `root/../gamefiles/WIN95` would make a repo checkout work with no flag. It is repo-layout
  coupling, so it needs Andy's call.
- No test change is needed: `aiprefs_test.cpp` passes explicit paths. A `main`-level resolver test is optional.

---

## Out-of-scope issue drafts

- **D1. Stale `+0xbc` = origMen notes.** `re/notes/unitgfx.md:380` and `re/notes/battlefield.md:867` still describe
  `+0xb8` = men and `+0xbc` = origMen. `re/types.h`, `docs/formats/udt.md:31` and the dyntrace say `+0xbc` = current
  men and `+0xb8` = origMen. Fix: a one-line correction pointer at each site. Notes only.
- **D2. `attack_grind` moves the attacker without the owner stamp.** `shell/attack_grind.cpp:143` calls
  `BattleState::moveUnit`. The original's move executor stamps owner `+0x3c` on every stepped hex (`45c7b1` /
  `45c951`). After a grind move, owner and occupant can disagree. Any owner reader (`0043b2f0` ratio, `00437520`, flags)
  then sees a state the game cannot reach. Fix: use `placeUnitInRosterOrder`, or stamp
  `vpOwner[destHex] = side`, as `movement_flow.cpp:295` does. Grind tooling only.
- **D3. (note for #111, not an issue) `00435480` divides by `m` with no guard** (`435611`). It is safe only while
  every reachable candidate hex is itself admitted by `00437bb0`, meaning empty or friendly. A port should assert
  that rather than invent a skip.
