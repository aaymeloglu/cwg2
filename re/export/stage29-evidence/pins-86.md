# Stage 29 pins: #86 can a unit with `+0xac` ≠ 0 open a ranged attack?

Labels: **(bytes)** = read this pass with `re/export/stage15-evidence/disasm.py`; **(prior bytes)** = pinned
in `re/notes/combat.md` (Q17, Stage 15/16/21/27 sections), not re-read; **(decomp)** = Ghidra export only;
**(data)** = `iso/CWG2DATA/SPREAD/*.TXT`; **(inferred)**.
Scan scripts beside this file: `scan_disp.py` (operands with a given displacement in named functions),
`scan_ac_all.py` → `ac-sites.txt` (every `+0xac` memory operand in every function that references the
roster base `[0x7d0fc0]`).

## Conclusion: (b) it can, on the human path. No static gate blocks it.

A still-routed unit (`+0xac` 2) can be ordered to fire and the order is accepted whenever the ordinary
ladder rungs pass. Nothing on the human order path reads `+0xac`, and the co-written rout state (formation
0, stat7 ← 1) blocks some unit types but not all. What decides it in play is dynamic (the unit must survive
its rout on the board and fail its half-start rally), so one oracle observation would confirm it, but the
code leaves the path open and the wrappers carry explicit handling for a seeded attacker.

The AI is blocked through `ai_DrlExecuteOrder`; its other entry points were not closed (§4).

## 1. Codes and writers of roster `+0xac`

`ac-sites.txt` (bytes) agrees with Q17's writer list:

| value | writers | co-written state |
|---|---|---|
| 0 | Rally `'Y'` `0044c850` (`44c8eb`) only; manual, and the half-start sweep `00497f60` through the same handler | — |
| 2 | defender loops `48b54b 48c15c 48cee0 48dafc 48e4e6 48f381`; attacker blocks `48b403 48bff6 48d9ad 48f46c`; dead CR 8/9 `494f4f 4950cd` | formation `+0xb0` ← 0 just before (e.g. `48f369` then `48f381`, bytes); and where the 2 came from `00463df0`, stat7 ← 1 (seven sites, #52, prior bytes) |
| 2 | `00498990` `498a70` (attacker slot cannot relocate: all six directions refuse, `498a57 cmp edi,6`), `00498be0` `498ea7` (attacker mode, `ebx != 0`, `004748a0 == 0`) | **no formation write, no stat7 write** (bytes for both stores; `498a7b` and `498eae` also set the slot `[0x519e48]`) |
| slot value | `48cd95` in `0048c510` (the Q9 quirk: `[0x519e48 + 4*defenderCount]`, a men count or A1's stale slot) | formation ← 0 (`48cd6d`) |
| 3 | `49710d` (dead CR) | — |
| 5 | `49781b`, `497c7a`, `498e1f` | unit deleted in the tail |

There is no writer of 1 other than the quirk. Nothing clears the field at turn or half start except the
rally (`state_ResetUnitsForNewTurn` `004c0970` has no `+0xac` operand: bytes).

**Which values a ranged-capable unit can hold.** The quirk is in `0048c510`, reached only from `0048aba0`
(attack types 2 and 3), which `00416c10` issues only for a Range 0 weapon (§2). Weapons do not change in
battle, so a quirk value never reaches `0048dee0` or `0048e740`. For #86 the only live value is **2**.

## 2. The human order path, gate by gate

`input_HandleMapClick` `004161e0` → `input_HandleAttackClick` `00416c10` → ladder → `'A'`
`input_ApplyAttackCommand` `0044d2b0` → wrapper.

- **No `+0xac` operand** in `004161e0`, `00416c10`, `00490430`, `00491260`, `0044d2b0`, `00464e50`,
  `004651c0`, `00433350`, `state_ApplyFormationChange` `0045dc00`, `input_ApplyFormationCommand` `0044cee0`,
  `0044c200`, `004c0970` (bytes, `scan_disp.py ac …`; Q17 had the first five).
- The same scan with **any base register** (so a callee handed a unit pointer is covered) over the callees
  of `00416c10`, `00490430`, `00491260` and `0044d2b0` to depth 3, 157 functions, stopping at the three
  wrappers and leaving out the modal, assert and log helpers (`00483e50`, `004842c0`, `00484800`,
  `00485680`, `004df000`, `004aeff0`, `004b4530`): the one hit is `00463840` (`4639c1`), which reads the
  **defender's** `+0xac` for the surprise-attack notice. At depth 4 the path search reaches
  `state_MoveStepLegalCost` (below). (bytes; `closure-d3.txt`) The full transitive closure is not usable
  as a filter: it reaches 1,751 functions through the modal pump.
- `004161e0` play-mode gates before `00416c10`: on-map click, `g_NumUnits >= 1`, phase `0x3a0..0x3a1`,
  `g_AttackInProgress == 0`, a valid selected unit `[0x5e1730]`, the clicked hex's kind (`004752d0`) and
  `004b79b0`. None concerns the unit's state. (decomp, `004161e0:197-307`; the function's lack of a `+0xac`
  operand is bytes.)
- A routed unit is selectable: the unit action click `00417d20` reads the selected unit's `+0xac`
  (`417d51`) and offers Rally when it is 2. (bytes for the operand; decomp for the branch)
- Dispatch in `00416c10` on the weapon's Range (`+0x8c` of the weapon row): **> 1 → `00490430`, command
  type 0 → `0048e740`** (`44d41a`); else `00491260`, then **Range == 1 → type 1 → `0048dee0`** (`44d44e`);
  Range 0 → type 2, or 3 when Charge is armed → `0048aba0`. (decomp `00416c10:27-225`; wrapper sites prior
  bytes, combat.md Q2)

**Ranged ladder `00490430`** (rungs prior bytes, `gate-raw-490430.txt` / `hist-gate-findings.txt` B1):
night → 0xd; `formation == 0 && UNITTYPE Form Change (+0x4c) != 0` → 10; `mp − Attack cost < 0` → 1;
`distance > Range` → 0xb; `supply <= 0` → 3; `00464e50 == 0` → 2; Line of Fire → 0xc.
- MP: `004c0970` gives every roster unit its type's MP at the half start, routed or not (decomp; no `+0xac`
  operand, bytes). The rally sweep `00497f60` runs before it (`4bfede`, prior bytes), so a failed rally's
  flee does not cost the unit its MP for the half.
- Formation rung: a rout through the wrappers leaves formation 0. A routed unit cannot change it back
  through the Formation order: `0045d9c0` returns 0 for `+0xac == 2` (`45d9fe`), as does `0045db30`
  (`45db58`) (bytes for the compares; decomp for the returns); the UI handler `004bad20` calls `0045d9c0`
  before building `'F'` with `0044c200` (decomp, `004bad20:195-204`). So for a type with Form Change ≠ 0
  this rung holds a wrapper-routed unit back.
- **Types with Form Change 0 are exempt by data** (data, `UNITTYPE.TXT`): Specialist (1003), Scout (1005),
  **Heavy Artillery (1008), Frigate (1010), Gunboat (1011), Mortar Gunboat (1012)**. The last four carry
  only Range ≥ 2 weapons (data, `WEAPON.TXT`: 1008 Range 8-15, 1010 9-15, 1011 6-14, 1012 6-10).
- `00464e50` (decomp): passes when `combat_DrlCalcAttackNumber(unit, target, from, 4, 0)` exceeds 1.1
  (Range > 1), or the unit's effective strength over the target hex's troops exceeds
  `g_FormulaOutnumberedRoutRatio`. Dynamic, not a rout gate.
- Can those types rout? `combat_DrlRoutCheck` `00463df0` (decomp) applies to every class; classes 0xb and
  0xc (the ships) only skip its outnumbered-ratio escape, which makes them rout more readily.

**Melee ladder `00491260`** (the Range 1 route to `0048dee0`; rungs prior bytes, combat.md Q1): night;
path; MP budget; **rung 4 `004651c0` "too beat up"**: stat7, stat8 and stat9 must each exceed 24 (Beginner
and Intermediate; Advanced uses a threshold that is at least 14 for stats ≤ 100) (decomp, and Q3 prior
bytes); worthiness; supply.
- Only the Specialist (1003) has Range 1 weapons (data: 7 rows; every other Range ≤ 1 type is Range 0). So
  **`0048dee0` is the Specialist's wrapper** and #86's `48e387` bullet concerns Specialists alone.
- A `00463df0` rout sets stat7 ← 1, so rung 4 refuses until stat7 recovers past 24. The half-start settle
  `00466ff0` adds the hex's O-Rest roll to stat7 for each routed unit before its rally roll (prior bytes,
  orders.md Stage 20). So a Specialist routed that way can attack only after several failed rallies; a
  Specialist routed by `498a70` / `498ea7` (no stat7 write) is not held back by rung 4 at all.
- Path rung: `state_MoveStepLegalCost` reads a different TERRFX cost column for a routed unit
  (`45eaa3 cmp [..+0xac], 2` → `[eax+0x1c]` in place of `[eax+0x10]`, bytes); it prices the step, it does
  not refuse it.
- The melee branch of `00416c10` builds its own `'F'` through `0044c200` with no `0045d9c0` call (decomp,
  `00416c10:128-151`); the Specialist has Form Change 0, so that does not arise for `0048dee0`.

## 3. The reachable cases

1. **Heavy Artillery, Frigate, Gunboat, Mortar Gunboat routed as defenders → `0048e740`.** `+0xac` 2,
   formation 0, stat7 1. At the unit's next own half: `00497f60` rolls one rally (`00463b40(unit, 1)`); on
   failure `00497760(unit, 0)` runs and the unit, if it is still on the board, stays at 2 (decomp,
   `00497f60`). `004c0970` restores MP. The player selects it and clicks a target in range: `00490430`'s
   formation rung does not apply (Form Change 0), there is no "too beat up" rung, and the order goes
   through with `[0x519e48]` seeded 2 (`496024` / `49602a`, bytes). This is #86's first bullet.
   `0048e740` also scales the seeded attacker's fire: per attacker slot, after `004654d0`, slot outcome 1 →
   × 0.25 and 2 → × 1/6 (`48ee31..48ee66`, `[esi+0x10]` with `esi` walking `0x519e38`; bytes).
   Shipped rosters (data, all 213 `.UDT`): 113 Heavy Artillery units in 25 scenarios, 11 Frigates in 8,
   57 Gunboats in 25, 25 Mortar Gunboats in 11 (the Vicksburg and Malvern Hill sets among them), every
   one holding a Range ≥ 2 weapon.
2. **Any Range ≥ 2 unit, deployed, that became 2 through `498a70` or `498ea7`** (a withdrawing attacker
   that could not relocate): formation is not written, so a deployed Artillery battery passes the formation
   rung too. Whether the unit then survives `00497760(A0, 1)` on the board was not chased. (bytes for the
   stores; the rest inferred)
3. **Specialist → `0048dee0`**, under the stat7 condition above (414 Specialist units in 149 scenarios, all
   holding a Range 1 weapon; no other unit in the shipped rosters holds one: data). `0048dee0` reads the seed three times:
   forward fire × `[0x4ea478]` for seed 1 and × `[0x4ea480]` for seed 2 (`48e133..48e184`, bytes; the
   two doubles read 0.25 and 0.1666… from the image), and `48e387 cmp [0x519e48], 0` skipping the `00463df0` loop (bytes). The
   wrapper was written for a seeded attacker.

Second attacker slot (`[0x519e7c] == 2`, A1 at `0x519e3c`): seeded from the stackmate's `+0xac` at `4960a2`
when the last counterfire answer is still set (prior bytes). The stackmate did not open the attack, so none
of the gates above apply to it: a routed stackmate seeds A1 = 2 whenever the two-slot setup is taken. That
stays under the port's one-attacker-slot bound (#11) and is not part of this conclusion.

## 4. The AI path

- `ai_DrlExecuteOrder` `00475b00`: for any order other than 0x49, a unit with `+0xac == 2` has its order
  replaced by 0x47 (`475c36 cmp [..+0xac], 2`; `475c40 mov eax, 0x47`; stored at `475c45` / `475c49`)
  (bytes). So an order that arrives through it cannot be an attack by a routed unit.
- `ai_DrlProcessOrderMessage` `00476e60` (the caller of `00416c10` at `47743f`) has no `+0xac` operand
  (bytes) and has 14 other callers in the callgraph besides `00475b00` (`00436230`, `00438640`, `00438780`,
  `00438aa0`, `00439780`, `00439a90`, `00439cd0`, `0043a000`, `0043a0e0`, `0043a320`, `0043a510`,
  `0043a580`, `004758a0`, `00476e50`). Of those only `00436230` tests `+0xac` (`436274`). Whether they are
  reached for a unit `00475b00` already diverted was not traced. **AI: not closed.** The port's planner
  keeps attack actions eligible for a routed unit (`ai_planner.cpp:504-529`, "Decision 6").

## 5. What the port does today

- No rout gate in `combat_eligibility.cpp` (matches the original's ladders).
- `resolveAttack` for ranged and short exchanges takes the attacker's entry outcome as 0: no seed, no
  ×0.25 / ×1/6 scale, the rout-check loop always runs, `BrokenSides::attacker` is true only after a failed
  check (`combat.cpp:1476` and `retreat.cpp:337` state the bound). So a routed Heavy Artillery battery in
  the port fires at full effect and stays where it is; in the original it enters `0048e740` already
  "broken": it passes the all-broke test at `48f51b` (strip at `48f53c` on an Abatis hex) and takes the
  attacker resolution at `48f41a..48f4cf` for a slot outcome ≠ 0 (formation ← 0, `+0xac` ← slot,
  `00498990(slot)`: the `48f42f` relocation #86 names) (prior bytes).
- The melee port does seed (`melee_resolution.cpp:67`).
- The manual-rally and move gates use `isRouted` as the original does.

## 6. Smallest port change (not written)

In the ranged / short exchange entry (`resolveAttack` → `resolveFireExchange`, `rules/combat.cpp`), mirror
`melee_resolution.cpp:67`: take `attackerSeed = attacker.outcomeCode`.
1. `kShortNoReturn` (`0048dee0`): scale the forward shot by 0.25 (seed 1) or 1/6 (seed 2) after
   `004654d0` (`48e133..48e184`); skip the defender `00463df0` loop when the seed ≠ 0 (`48e387`), leaving
   the pre-fire `00464330` slot values for the `48e5aa` strip gate.
2. `0048e740`: initialise `BrokenSides::attacker` from the seed; the attacker check overwrites it only when
   it runs (`48f251`); a slot still ≠ 0 at `48f41a` takes the existing attacker resolution
   (`relocateBrokenAttacker`, the `48f42f` path).
3. Leave slot A1 under the #11 bound, and say so at the site.

`0048e740` scales the seeded attacker's shot as `0048dee0` does (`48ee31..48ee66`, × 0.25 / × 1/6 per
attacker slot, bytes), so item 2 includes that scale. Its other `[0x4ea478]` uses (`48eacc`, `48eb27`,
`48ef30`) are gated on other cells (`[0x4f9ee0]`, `[0x4f9ee8]`, the slot counts) and were not read.

Alternative if Andy prefers not to port it: this is arguably an original oddity (a routed battery may fire
once, at reduced or normal effect, and is then pushed back). That is his ruling, not a notes-only close:
the seed is observable.

## 7. The one oracle observation that would confirm it

Rout a Heavy Artillery battery (or a gunboat) with enemy fire, end the turn, and on that side's next half,
if the unit still shows the routed pose (its automatic rally failed), select it and click an enemy in
range. Expected from the code: the attack runs (no "No, sir"), and afterwards the battery withdraws from
its hex. If the click is refused, something outside the functions listed in §2 gates it.

## Not settled

- `00497760(unit, 0)` at the half start: what it leaves on the board, case by case (unported, #45). The
  conclusion needs only that a routed unit can remain on the board across its own half, which the manual
  Rally button presupposes.
- The AI's other entry points into `00476e60` (§4).
- Case 2's survival through `00497760(A0, 1)`.

## Correction (2026-11-26, implementer, bytes)

§3 case 1 and §6 say `0048e740` scales the seeded attacker's fire at `48ee31..48ee66`. It does not. `esi` is
`0x519e30` (`48edac`, `add esi,4` at `48f120`, loop bound `[0x519e78]`), so `[esi+0x10]` is the **defender's**
slot; the `004654d0` call at `48ee24` has the defender `[esi]` as shooter and `[0x519e38]` as target, its result
goes to `[esi+0x30]` (defender fire), and the whole block sits behind `[0x4f9ee4]` and the defender's Range > 1
(the counter-battery block, #11). The only direct `[0x519e48]` operand in `0048e740` is `48f51b`; the attacker
slot is otherwise reached through `edi`/`ebx` = `0x519e38` at `48f267` (check), `48f42a` (resolution) and
`48f64a` (tail, which reads `+0xac`, not the slot). So `0048e740` has no attacker-seed fire scale. `0048dee0`'s
scale (`48e133..48e184`) stands.
