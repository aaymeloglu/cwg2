# Stage 26 pins — #97, the after-combat report's Firepower row

2026-11-24. Bytes via `re/export/stage15-evidence/disasm.py` (`Cwg2.exe`); decomp in `re/export/decomp/`.
Each fact is marked **(bytes)**, **(decomp only)** or **(dump)**. The executable check is
`re/export/stage26-evidence/fp_row_check.py` (read-only; output pasted in section 5).

## Summary

- Row value = `after − before`, per side, each a **sum over that side's combat slots** of
  `round(00465a20(unit) × k)`, `k` = 0.01 (0.05 when the scenario `level=` is 3).
- `before` is written by CR 1 setup (`00495ea0`), **after setup refreshes each slot's stat9**
  (`00467860`). `after` is written by `0048f7a0`, after `00462190` and **before** the tail stat9 refresh
  and the tail deletes.
- `00465a20` is **not** the HUD estimate `00465b50` (`fireEstimateForOwnUnit`). The port already has it:
  `unitFireEstimate` (`engine/src/rules/fire_estimate.cpp`).
- The five recorded oracle attacks carry `0x6026ac..b8` and confirm formula, constant, the Range>1 raw
  Power reading and the setup refresh. All five are 1-vs-1, so the sum over slots rests on bytes.

## 1. Writers and readers of `0x6026ac / b0 / b4 / b8`

Method: every abs32 occurrence of each address in `.text`, classified by the opcode bytes before it
(same scan for `0x519e78`, `0x519e7c`, `0x519e30..3c`, `0x6026a0`). **(bytes)**

| global | site | function | op |
|---|---|---|---|
| `6026ac` attacker before | `496274` | `00495ea0` setup | `add [m], eax` — live writer |
| | `48fe14` | `0048fb20` report | `sub eax, [m]` — reader |
| | `424a9b`, `427f25` | `00424950`, `00427ea0` (legacy) | `mov [m], eax` |
| | `429ca4` | `00429a10` (legacy report) | reader |
| `6026b0` defender before | `4961ef` | `00495ea0` | `add [m], eax` — live writer |
| | `48ff91` | `0048fb20` | reader |
| | `424a37` / `429d95` | legacy writer / reader | |
| `6026b4` attacker after | `48f914` | `0048f7a0` | `add [m], eax` — live writer |
| | `48fe0f` | `0048fb20` | `mov eax, [m]` — reader |
| | `429811` / `429c9f` | `004297c0` / `00429a10` legacy | |
| `6026b8` defender after | `48f867` | `0048f7a0` | `add [m], eax` — live writer |
| | `48ff8c` | `0048fb20` | reader |
| | `42983c`, `429861` / `429d90` | legacy | |

- **Zeroing (bytes).** No instruction zeroes any of the four by absolute address. `00495ea0` bulk-zeroes
  `0x6026a0..0x6026e3`: `496142 mov edi, 0x6026a0; 49614d xor eax, eax; 49614f mov ecx, 0x11; 496166 rep
  stosd`, then sets `a0/a4/a8` to −1 (`496168..496174`). It runs only when the setup argument is non-zero
  (`49612d cmp [esp+0x20], ebx; 496131 je 0x496288`). So all four start at 0 for each attack and the two
  `after` globals are still 0 when `0048f7a0` adds to them.
- **Setup is called once per attack (bytes).** `00495ea0` has one caller, `49217d` in `00492130`
  (CR 1, "CR_SETUP_VARAIBLES"). Of the 66 call sites of `00492130`, exactly four push rule 1 (`6a 01`
  directly before the call): `48ad05` (`0048aba0`), `48c64f` (`0048c510`), `48dffe` (`0048dee0`),
  `48e841` (`0048e740`) — one per wrapper, at entry. The only site with a register rule number,
  `496ef5` in `00496e00`, is called with 0x1c/0x1d. `0048aba0`'s forward to `0048c510` (`48ac97`)
  precedes its own CR 1. That the setup argument is 1 at all four is **(decomp only)**
  (`combat_DrlDoCombatRule(1,1,…)`).
- **Legacy path (decomp only).** `00424950`/`00427ea0`/`004297c0`/`00429a10` are the non-DRL combat
  (`/100` of `004c6240`/`004c63b0`). `ui_GenericPanelWndProc` (`0042c660`, phase `0x3df`) picks `0048fb20`
  when `g_ScenarioLoaded != 0`, else `00429a10`. Not the port's path.

### The `before` terms (`00495ea0`, bytes `49617a..496280`)

```
49617a cmp [0x519e78], ebx ; jle            defender count
496182 mov edi, 0x519e30                    defender slot array
496187 mov ebp,[edi] ; push ebp ; 49618a call 0x467860 ; 49619f mov [ecx+edx*8+0x7c], eax   stat9 refresh
4961a5 cmp [0x4ec18c], 3 ; push eax
4961af call 0x465a20 ; fild ; 4961bf fmul [0x4ea538]   (level == 3: 0.05)
4961c7 call 0x465a20 ; fild ; 4961d7 fmul [0x4ea520]   (else: 0.01)
4961e7 call 0x475250 ; 4961ef add [0x6026b0], eax
4961f5 cmp [0x519e78], ebx ; jg 0x496187
4961ff cmp [0x519e7c], ebx ; jle            attacker count
496207 mov edi, 0x519e38                    attacker slot array
49620f call 0x467860 ; 496224 mov [..+0x7c], eax ; ... 49626c call 0x475250 ; 496274 add [0x6026ac], eax
```

- Slots: every defender slot `0..[0x519e78]-1`, then every attacker slot `0..[0x519e7c]-1`. No gate of
  any kind in the `before` loops (no range check, no `+0xac`, no men test). **(bytes)**
- Each slot's stat9 (`+0x7c`) is recomputed by `00467860` and stored **immediately before** its
  `00465a20` call. `00465a20`'s base term `00466190` reads `+0x7c` (`4661ae`). **(bytes)**
- Constants: `4ea538` = `9a9999999999a93f` = 0.05, `4ea520` = `7b14ae47e17a843f` = 0.01. **(bytes)**

## 2. `00465a20` (bytes `465a20..465b49`)

One argument: the unit index. No target, no hex.

1. `465a3e cmp [unit+0x9c], 0; jne` — supply 0 returns 0.
2. `465a52 call 0x466190` — base term. Difficulty byte `[0x5f3df8]` == 0: `(stat9 + 210) × 0.01`; else
   `(leader +0x68 + stat10 + stat11 + stat9) × 0.01` (decomp of `00466190`; ported as
   `fireEstimateBaseTerm`).
3. Weapon record = `g_WeaponTable + [unit+0x68] × 0xdc`; `ebx` = Range (`+0x8c`). Call
   `00466350(unit, 99999, 0, 99999, p5)` with `p5` = Power (`+0x5c`) when Range > 1, else 99999
   (`465a80..465a9d`). With `param_2` = 99999 the distance branch is dead, so the result is
   Power × 0.01 for Range ≤ 1 and **raw Power** for Range > 1 (decomp of `00466350`).
4. `465aaa call 0x475180` — effective strength, current men (`+0xbc`), stat7, stat8.
5. Range > 1: strength = `round(strength × [0x4ea340])`, 1/9 (`465ab2..465acb`).
6. Class 5 (`unittype +0x2c`) and formation (`+0xb0`) == 1: strength = `round(strength × [0x4ea348])`,
   0.8 (`465aed..465b11`).
7. `465b20..465b2f`: `round(strength × weaponTerm × base)`.
8. `465b37 cmp eax, 0x270f; jle` — cap at 9999 from above only. No floor.

`00475250` (the rounding at every step and at `48f862`/`48f90f`/`4961e7`/`49626c`): compares with 0,
adds or subtracts `[0x4ea3f0]` = 0.5, then jumps to `0x4df1c8` (the CRT double-to-int truncation, by
earlier pin) — round half away from zero (`roundHalfAway`). **(bytes for the ±0.5)** The sibling
`00475280` uses `[0x4ea3f8]` = 0.999999999 and is not the one called here.

### Against the port

`unitFireEstimate` (`fire_estimate.cpp`) is a line-for-line port of the eight steps above (supply gate,
`fireEstimateBaseTerm`, `rangedWeaponPowerTerm(…, Range + 1)`, `organizationStrength`,
`applyMountedLongRangeScale`, `roundHalfAway`, `min(…, 9999)`). I found no difference.

`fireEstimateForOwnUnit` (`00465b50`), which the row uses today, differs from the row's per-slot term
`round(00465a20 × 0.01)` in these ways:

| | row term (original) | `fireEstimateForOwnUnit` |
|---|---|---|
| Range > 1 weapon term | raw Power | Power × 0.01 (so the port's term is ~100× smaller: artillery reads ~0) |
| rounding | product rounded to int, then `× 0.01` rounded again | one rounding of `product × 0.01` |
| bounds | cap 9999 before scaling → at most 100 (500 at level 3); no floor | clamp `[0, 99]` |
| `level=` 3 | `× 0.05` (`4ea4d0` / `4ea538`) | ×5 gate documented but defaulted off |
| elevation factor | none | present in `00465b50` (fixed 1.0 in the port) |

## 3. `0048f7a0` slot loops (bytes `48f7fa..48f954`)

```
48f7fa xor edi,edi ; 48f7fc cmp [0x519e78], edi ; jle 0x48f8a7        defender count
48f808 mov esi, 0x519e30
48f817 mov eax,[esi] ; test eax,eax ; jl skip ; 48f81d cmp [0x7d0bd8], eax ; jle skip   0 <= idx < g_NumUnits
48f826 cmp [0x4ec18c], 3
48f82e call 0x465a20 ; fmul [0x4ea4d0]   (0.05)   /   48f846 call 0x465a20 ; fmul [0x4ea4d8]   (0.01)
48f862 call 0x475250 ; 48f867 add [0x6026b8], eax
48f87f cmp [unit+0xac], 5 ; jne ; 48f889 call 0x475180 ; 48f891 add [0x6026c0], eax    (Stage 25)
48f8a7 … same over 0x519e38 with [0x519e7c] → 48f914 add [0x6026b4], eax ; 48f93e add [0x6026bc], eax
```

- Per-slot gate: only `0 <= idx < g_NumUnits`. **No** skip for `+0xac` == 5, for men == 0, or for a
  retreated or routed unit. A trapped slot is still in the roster with its men (deleted by `0046c670`
  later in the tail), so it contributes a full `after` term. **(bytes)**
- Constants `4ea4d0` = 0.05, `4ea4d8` = 0.01: the same pair as setup. **(bytes)**
- Same slot sets before and after: the counts are written only in setup (`495f0f`, `4960fa`, `496106`
  for `519e78`; `496035`, `496074` for `519e7c`), every other abs32 reference in `.text` is a compare or
  load **(bytes)**. The slot arrays are written by absolute address only in setup (`495fc0`, `4960ef`,
  `496005`, `496086`, and `49611e`/`496124` = −1 when the count is < 1) **(bytes)**; the wrappers take
  `&0x519e30`/`&0x519e38` as loop pointers, and no decompiled wrapper stores through them into the slot
  arrays (they store into the `+0x10`/`+0x30` neighbours) **(decomp only)**. The range check in
  `0048f7a0` only matters for the −1 fill, where the count is already < 1.
- Slot membership (setup, decomp): defenders = the target hex's occupants (class-2 ordering; one slot
  when the attacker is class 3). Attackers = 1; 2 only when `[0x4f9ee4] != 0` (the artillery-duel
  answer) and the attacker's hex holds two units (`496074`).
- Call order in every tail **(bytes)**: `00462190` → `0048f7a0` → `00496e00` (CR 0x1d) + CR 0x1c →
  `0046c670` deletes. `0048aba0`: `48b70e / 48b716 / 48b726 / 48b743 / 48b7e4`, and `48c307 / 48c30f /
  48c31f / 48c33c / 48c3dd`. `0048c510`: `48d0a6 / 48d0ae / 48d0be / 48d0db / 48d185`, and `48dcba /
  48dcc2 / 48dcd1 / 48dcec / 48dd9b`. `0048dee0`: `48e55a / 48e562 / 48e571 / 48e591`. `0048e740`:
  `48f54f`, then `48f557 cmp [0x519e78], 0; jle` skips `48f560 call 0x48f7a0` — no report at all with no
  defender. So `after` reads stat9 **before** the tail refresh.

## 4. The report `0048fb20`

- Attacker cell: `48fe0f mov eax,[0x6026b4]; sub eax,[0x6026ac]`, `sprintf("%d")` (`0x4ed338`), drawn at
  x = `0x7d`, y = `0x23`. Defender cell: `48ff8c mov eax,[0x6026b8]; sub eax,[0x6026b0]`, x = 200,
  y = `0x23`. **(bytes for the arithmetic, decomp for the coordinates)**
- Signed `after − before`, no clamp, no abs, plain `%d` (no `+` on positives). Always drawn.
- Gating is `0048f7a0`'s head **(bytes `48f7a3..48f7ee`)**: `[0x5f3dfc]` == 0 → no report; == 2 and
  `g_AiAutoPlay != 0` → none; == 3 and `g_AiAutoPlay == 0` → none. The `before` sums are computed
  whatever the preference.

## 5. Executable evidence

- `re/dumps/dyntrace-oracle-w3/` (committed) holds only roster, combo and meta. The scratch files below
  are in the gitignored `re/extracted/`; a test fixture would need them (or the table below) promoted.
  I did not copy them. The same session's **scratch** dumps
  are in `re/extracted/dyntrace-oracle-w3/*.scratch.bin`: `0x6026a0..0x6026dc` (lldb command files in
  the same directory give the range), so they contain all four globals. `melee_oracle_test.cpp` does not
  read them.
- `fp_row_check.py` recomputes `round(00465a20 × 0.01)` for the slot units in `combo.bin` from the
  previous dump's roster (before) and the same dump's roster (after), difficulty-0 arm, WEAPON.TXT and
  UNITTYPE.TXT rows indexed by `+0x68` / `+0x60`.

| attack | slots (att / def) | dumped before att/def | dumped after att/def | row | computed before | computed after |
|---|---|---|---|---|---|---|
| 1 | 42 / 38 | 3 / 13 | 3 / 11 | 0 / −2 | **4** / 13 | 3 / 11 |
| 2 | 10 / 38 | 26 / 11 | 22 / 7 | −4 / −4 | **28** / 11 | 22 / 7 |
| 3 | 9 / 38 | 24 / 8 | 21 / 5 | −3 / −3 | 24 / **7** | 21 / 5 |
| 4 | 10 / 38 | 22 / 5 | 19 / 3 | −3 / −2 | 22 / 5 | 19 / 3 |
| 5 | 13 / 38 | 17 / 3 | 17 / 1 | 0 / −2 | 17 / 3 | 17 / 1 |

- `after`: 10 of 10 exact. Attack 1's attacker is artillery (Range 8, Power 12, 116 men): the dumped 3
  needs the raw-Power reading (the ×0.01 reading gives 0). **(dump)**
- `before`: 7 of 10 exact (corrected in review: attack 3 defender computes 7 against 8, unit 38 at its previous tail's stat9 63). The other two misses are the two attackers still carrying the load-time stat9 = 90
  in the previous dump (units 42 and 10). The dumped values need stat9 ≤ 81 (unit 42) and 68..78
  (unit 10); their post-attack stat9 are 75 and 70. That is what the setup refresh at `49620f` predicts.
  **(dump, consistent with; I did not run `refreshUnitMorale` on the dump state)**
- Not settled by the dumps: every attack is one attacker against one defender, so the sum over two
  slots, the trapped-slot term and the level-3 constant rest on bytes alone. The dumps cannot tell the
  pre-tail-refresh stat9 from the post-refresh one (the roster is read after the tail).

## 6. Port delta

Today (`engine/src/rules/combat.cpp`, `resolveAttack`; one code path for melee and ranged):

- `attackerFireBefore` / `defenderFireBefore` = `fireEstimateForOwnUnit` of the attacker and of
  `defenders[0]` only, sampled right after `fixupDefenderSet`, with whatever stat9 the units carry (the
  port has no CR 1 stat9 refresh).
- `attackerFirePowerDelta` / `defenderFirePowerDelta` = the same function minus that, sampled after
  `resolveMeleeAttack` / `resolveFireExchange` return. For melee that is **after** the tail refresh
  (`melee_resolution.cpp`, "Every tail's stat9 refresh"); for `kShortNoReturn` it is before the tail
  refresh (correct order); a trapped unit already has men 0.
- Empty target hex (indirect shot): both deltas 0 (`primaryDefenderIdx < 0` for the defender; the
  attacker's is computed). The original shows no report at all there (`48f557`). Whether the port's
  shell shows the modal for that case was not checked.
- Renderer: `battle_screen.cpp` `buildAttackResultModal` (`signedField`, same as `%d`) and
  `combat_log.cpp`. No change needed there.

Sample moment of `before`. The port samples after `prepareAttackFormation`, the dug-in clear and
`fixupDefenderSet`, before any exchange step. The original samples in CR 1, after the dug-in clear
(`48acec`) and before `00490290`, `004aeff0` (audio) and CR 2 (`combat.md` Q3 item 2). Of the fields
`00465a20` reads (supply, men, stat7, stat8, stat9, formation, weapon, class), the port writes none
between its sample point and the first exchange step, so the moment matches except for stat9. One
existing port bound touches it: the Charge credit to `historyStat` is applied before the wrapper in the
original (`0044d2b0`) and after the exchange in the port, and `00467860` reads it.

Early zero-outs in the port (checked: every `men = 0` under `engine/src/rules`): the trapped branch
(`retreat.cpp`, pushed at `attack_steps.cpp` and `melee_resolution.cpp`) and the `48cd74` attacker
(`melee_resolution.cpp`). Both push to `menBeforeRemoval`. Neither they nor `evictUnit` write stat7,
stat8, stat9, supply or formation. A unit at men 0 from casualties gives `00475180` = 0 on both sides.
So `aggregateMen` is sufficient for change 3.

Minimal changes:

1. Per-slot term = `roundHalfAway(unitFireEstimate(...) × k)`, `k` = 0.05 when
   `state.scenarioLevel == 3`, else 0.01. Reuse `unitFireEstimate`; drop `fireEstimateForOwnUnit` from
   the row.
2. Defender column = sum over every entry of `defenders` (the `fixupDefenderSet` result, not
   `tailDefenders`), before and after. Attacker column = the attacker (one slot; the second attacker
   slot `0x519e3c` is an existing port bound).
3. `after` men for a slot the port zeroed early = `aggregateMen(idx)` (the existing lambda over
   `in.menBeforeRemoval`), as Stage 25 did for Casualties. `unitFireEstimate` reads `unit.men`, so it
   needs a men argument or an overload. No `+0xac` gate: a code-5 slot contributes its full term.
4. stat9 at `before`: see "Scope question" below.
5. Melee: sample `after` before the tail refresh (inside `resolveMeleeAttack`, ahead of the tail
   refresh block), or the row picks up the tail's stat9.
6. Tests: `combat_invariants.h` bounds each cell by 99; the new bound is 100 per slot (500 at level 3).
   The table in section 5 gives five oracle rows.

## Scope question: CR 1's stat9 refresh is not in the port

`00495ea0` stores `00467860` into `+0x7c` for every slot at setup (`49618a`/`49619f` defenders,
`49620f`/`496224` attackers) **(bytes)**. I found no port call site: `refreshUnitMorale` is called from
the exchange steps, the tails, `orders.cpp` and `retreat.cpp`, never at attack setup; `re/notes/` does
not mention `49618a`/`49620f`. It is not display-only: the forward shot's base term and the morale
checks read stat9.

Dump support: in attack 1 (`0048e740`, artillery unit 42 against infantry unit 38, Range 0) the attacker's
stat9 goes 90 → 75 with no men lost. On that path the wrapper's own CR 0x1c sites are the defender
loops (`48ed45`, `48f161`), the counter-battery block (`48f0fa`) and the attacker check (`48f28c`), the
last two needing a Range > 1 defender. CR 1 is the remaining writer. **(dump, by elimination; other
writers of `+0x7c` outside the wrapper were not enumerated)**

Options for the row:

- **(a) Port the CR 1 store** (refresh and store stat9 for every defender slot, then every attacker
  slot, at setup). The row is then right on every path. Combat numbers move for any unit whose stat9 was
  stale at attack time. Larger than #97.
- **(b) Row-only**: compute `before` with a refreshed stat9 on a copy, store nothing. Wrong wherever the
  port does not refresh that slot again before `after`: the attacker in `kRangedMutual` without the
  port's return round or attacker check, and the attacker in `kShortNoReturn` (its tail refresh follows
  the sample). There `after` would use the stale stat9 against a refreshed `before`. Attack 1 is that
  case (it happens to round to the oracle's 0: 3 − 3).
- **(c) Leave stat9 as carried**: `before` is off by the stale gap. Attacks 1 and 2 would read
  4 and 28 instead of 3 and 26, so the rows would be −1 and −6 against the oracle's 0 and −4.

## Open

- The scope question above.
- The dumps do not cover two-slot sums, a trapped slot, or level 3; those rest on bytes.
- Whether the shell shows a report for an empty-hex indirect shot (the original does not).
