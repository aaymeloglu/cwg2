# Stage 43 pins: captured supply (#210)

Labels: **(bytes)** = read this pass with `re/export/stage15-evidence/disasm.py`; **(decomp)** = `re/export/decomp/`
only; **(corpus)** = shipped data; **(dump)** = the HARDEE1 dyntrace session (`re/dumps/dyntrace-oracle-w3/`, and its
scratch dumps in the gitignored `re/extracted/dyntrace-oracle-w3/`); **(inferred)**. Builds on
`stage42-evidence/pins-armory-logic.md` ("PAL"); facts settled there are cited, not re-derived.

Executable evidence: `scratch_supply.py` (this directory) decodes the per-attack counters of a1..a5 and reproduces a5's
**552** from the formula (§4).

## 0. Headline findings

1. **The arm is confirmed by an oracle dump.** In a5, Hall's brigade, the defender, retreats. Its after-attack scratch holds
   `[0x6026cc] = 552`, and `trunc(3 × 737 × 2 / 8) = 552`: Supply Cost 3 × men after casualties 737 × the 2 supply
   taken / Full Supply 8. The same dump rules out the men before casualties (576) and rounding (553). The
   `melee_oracle_test` a5 replay is the differential test for the arm (§4).
2. **The after-combat report's "Supply" row shows captured supply, not ammo spent.** The live report `0048fb20` prints
   `[0x6026cc]` in the Attacker column and `[0x6026d0]` in the Defender column (decomp :115/:131; bytes `48fec5`,
   `49004b`). `00494750`'s `counter` argument picks the column. The port prints `-supplyCost` and 0
   (`battle_screen.cpp:1292`). The dumps show 0/0 for a1..a4, though each attacker paid 1 supply, and 552/0 for a5.
   Oracle captures 33 and 62 also show 0/0. `combat.md:1604` ("Supply = CR 0xd, CONFIRMED") is wrong.
3. **There are five live supply sites. One has no port counterpart.** `497dad` is the flee arrival inside
   `00497760` during an attack. There, the routed unit's whole remaining supply goes to the enemy. The port has no
   `00497760` (#45), so a routed defender keeps its supply minus 2, a routed attacker keeps all of it, and the
   capturer gets nothing. **This needs a ruling (§6).**
4. **The other four sites map onto port code that already exists**, all in `rules/retreat.cpp`:
   - the found branch's −2 (`498f0d`);
   - the trapped unit (`498dc8`);
   - the attacker's withdrawal −2 (`498bac`, WATCH S15-B4);
   - the half-start stand-in's no-path surrender (`497c21`).

   Each port site already writes the unit's supply (or evicts the unit). Only the credit is missing.
5. **Every in-battle reader of the pool already has a port counterpart.** Those are rest, dig-in, bulk resupply, the
   auto-rest sweep, the resupply modals and the battle-end settle. The exception is the AI auto-play tier probe
   `004c00b0`, which the port never ported (it uses `kFull`; issue draft 2). No AI planning code reads the pool or the
   counters (bytes, §3).
6. **`6026cc`/`6026d0` are per-attack and role-indexed, not side-indexed.** CR 1 setup zeroes them every attack
   (`496142..496166`, `rep stosd` of 0x11 dwords from `0x6026a0`). Their only live reader is the report. The
   half-start write (`497c21`) is dead: the next CR 1 zeroes it before anything reads it.

## 1. `00494750`'s supply arm (bytes `494750..4947d3`, re-verified)

- `esi = unit record`. Capturer `c = (unit.+0xb4 == 0) ? 1 : 0` (`49476a cmp [esi+0xb4],1; sbb ecx,ecx; neg ecx`).
- The arm is gated by `supplyFlag != 0` (`494775 cmp [esp+0x1c],ebx; je 4947d5`).
- `W = g_WeaponTable[unit.+0x68]` (stride 0xdc = 220: `lea`/`sub`/`lea` at `49477b..49478d`, ×5, ×9, −1, ×5; base
  `[0x7d0fc8]`).
- **`v = W.+0x6c × unit.+0xbc × count`, then `idiv W.+0x68`** (`494797 mov eax,[ebp+0x6c]; imul eax,[esi+0xbc];
  imul eax,edi; cdq; idiv [ebp+0x68]`). Signed 32-bit, multiply first, truncated toward zero.
- In `CompactWeapon` / WEAPON.TXT terms (PAL §2):
  - `+0x6c` = `bulletCost` = "Supply Cost" (col 9);
  - `+0x68` = `fullSupply` = "Full Supply" (col 8).

  In a battle, `weaponSupplyInfo(unit, weapons)` (`orders.cpp`) already returns both, as `supplyCost` / `fullSupply`.
- Stores, in this order:
  - `7d0fa0[c] += v` (`4947a8`, "Supply Captured");
  - `4ec194[c] += v` (`4947af`, the capturer's pool);
  - then `[0x6026d0] += v` if `counter != 0` (`4947c5`), else `[0x6026cc] += v` (`4947cd`).

  The counter globals are **not** indexed by `c`. The `lea edx,[ecx*4]` at `4947ba` is dead.
- **Zero and negative cases:**
  - `count == 0` or `men == 0`: adds 0.
  - Full Supply is 6..14 in all 182 numeric WEAPON rows (corpus), so the `idiv` cannot fault on shipped data. The
    original has no guard. A port guard (`fullSupply <= 0` → 0, the `resupplyCostFor` idiom) is a port bound.
  - A negative `count` would subtract from the capturer. Unit supply is never negative in the port (`payOneSupply`
    floors at 0; UDT values are ≥ 0), so this is (inferred) unreachable.
  - Overflow: at most 37 × ~10⁴ × 14 ≈ 5.2 × 10⁶, so none.
- The weapon arm follows unchanged (PAL §1.2).
- **Not `resupplyCostFor`.** It has the same shape, `(supplyCost × n × strength) / fullSupply`, but its callers pass
  `effectiveStrength` (`00475180`), while this arm reads raw `+0xbc` men. a5 decides it: men 737 gives 552. The new
  helper reuses `weaponSupplyInfo`, not `resupplyCostFor`'s strength input.

## 2. The 16 call sites

### 2.1 Liveness (bytes, re-verified)

- `004937e0`, `00493a80` and `00494880` are called only from `00492130`:
  - `004937e0` from CR 10 at `4922ac`;
  - `00493a80` from CR 7 at `492232` and CR 0xc at `4922fa`;
  - `00494880` from CR 8 at `49225c`, CR 9 at `492286` and **CR 0x1e at `492a6b`**.
- Every call into `00492130` from the four wrappers (`0048xxxx`, 28 sites, pushes read) passes rule 1, 2, 3, 0x18 or
  0x1c.
- Every wrapper call to `00496e00` (11 sites) passes 0x1d.
- The other callers of `00492130` are DRL helpers reachable only from the dead cases. `00492e90` → `004931f0` hangs off
  `00492130` alone.
- So the eight sites in these three functions are dead. `0044d054` and `462b3a` pass `supplyFlag = 0`. That leaves
  **five live supply sites**.
- **`[0x4f2794]`, which splits `497dad` from `497c21`, is "inside an attack command" (bytes).**
  - `input_ApplyAttackCommand` `0044d2b0` sets it to 1 at entry (`44d2bc`) and clears it at `44d458`, after each
    wrapper call (`44d3c2` → `0048aba0`, `44d41a` → `0048e740`, `44d44e` → `0048dee0`).
  - `0048c510` is reached only from `0048aba0`, and those three wrappers only from `0044d2b0` (callgraph).
  - The attack click `00416c10` also sets it (`416c7f`) and clears it on a refusal (`416d31`).
  - `00497f60`'s only caller is the half advance `004bf710`, outside any attack command, so there it reads 0.
  - So `497dad` is live at every wrapper rout, and `497c21` only at the half-start sweep.

### 2.2 The live sites

`count` is pushed by the caller; `men` is `+0xbc` at the call.

| Site | Path | `count` | Victim → capturer | `counter` | Order around the call |
|---|---|---|---|---|---|
| `498f0d` | `00498be0` found branch, `param_2 == 0` (`498ec0`), `g_MoraleCheckResult == 1` (`498eb3`), gated `[0x4f9ef8] == 0` (`498efd`) | the amount taken: `supply ≤ 2` → all of it, supply ← 0; else 2, supply −= 2 (`498ee2..498ef7`). Read **before** the store; the store precedes the call | the defender → the attacker's side | `ebx = param_2 = 0` (`498f06`) → `6026cc`, the Attacker column | `4946c0`, `00475180` (result unused), supply store, **call**, then the stat rolls, `00467860`, the move. Men unchanged |
| `498dc8` | `00498be0` trapped, not gated | the unit's whole supply `+0x9c` (`498d3f`/`498db1`), **not zeroed** before or after | the defender → the attacker's side | `ebx = param_2 = 0` → `6026cc` | the `7d0f98`/`7d0f90` tally, **call**, clips, `004974c0` removal (hex −1 only; men and supply stay) |
| `498bac` | `00498990` slot outcome 1 (the attacker's withdrawal) | the amount taken: `supply < 2` → all of it, supply ← 0; else 2, supply −= 2 (`498b83..498b9e`). Read before the store; the store precedes the call | the attacker → the defender's side | literal 1 (`498b9e`) → `6026d0`, the Defender column | `00497550` re-place, the clip, the notice, `00475180`, supply store, **call**; then `00497760(A, 1)` only for slot 2 |
| `497dad` | `00497760` flee arrival, `[0x4f2794] != 0` (in an attack, `497d79`), not gated by `4f9ef8` | the whole supply, read and zeroed (`497d98..497da6`): count before, store before the call | the routed unit → its enemy | `p2`: wrapper defenders `(D, 0)` → `6026cc` (combat.md:7823, 9020, 9042); `00498990` attacker `(A, 1)` (`498bbd`) → `6026d0` | the flee move (`0045c1e0` via `497d68`), `4946c0`, `00475180`, supply zero, **call**. The unit stays on the map |
| `497c21` | `00497760` no-path surrender, `[0x4f2794] == 0` (`497b38`, so the half-start sweep `00497f60` only), gated `[0x4f9ef8] == 0` (`497c0a`) | the whole supply, read and zeroed at `497bc3/497bc5` **before** the call | the routed unit of the sweep's side → the other side | `p2 = 0` (`00497f60` pushes 0) → `6026cc`, which nothing reads before the next CR 1 | `00475180`, supply zero, `7d0f90 += men` (always the "destroyed" arm here), **call**, `004974c0` removal, `+0xac = 5` |

All five pass mode 0 except `498dc8` (2/3) and `497c21` (2). Their weapon arms are PAL's.

**Why `param_2 = 0` at all six wrapper calls to `00498be0`.**
- combat.md:9020/9042 confirm `(D, 0, 1)` for `48c194` and `48db35`.
- At every site (`48b585`, `48c194`, `48cf1c`, `48db35`, `48e51f`, `48f3f0`), the register pushed as `param_2`
  (`ebx`/`ebp`/`esi`) is pushed again a few bytes later as `00497760`'s `p2` (`48b598`, `48c1a6`, `48cf2f`,
  `48db47`, `48e531`, `48f402`).
- combat.md:7823 reads that `p2` as 0, and `retreat.cpp:186` records "all six push mode 0".

### 2.3 What the port does at each site today

| Site | Port counterpart | Port today |
|---|---|---|
| `498f0d` | `applyFoundBranch`, `retreat.cpp:220`; store at `:222` | Supply store ported (`> 2 ? −2 : 0`, the same result). No credit |
| `498dc8` | `retreatOrDestroy` trapped branch, `retreat.cpp:~280-305` (`wrapperRolls != nullptr`) | Weapon credit at `:295` on men before the zero; supply untouched; the unit is evicted. No supply credit |
| `498bac` | `relocateBrokenAttacker`, `retreat.cpp:403`; store at `:426` | Supply store ported (`>= 2 ? −2 : 0`). No credit; the comment at `:425` names it WATCH S15-B4 |
| `497dad` | **none** (#45). Stand-ins: a routed defender stays on its `00498be0` hex (`melee_resolution.cpp` `resolveDefenders`, `attack_steps.cpp` `resolveDefenderMorale`); a routed attacker stays on the `00498990` hex, with `attackedFromDir` cleared as the `497d71` stand-in (`retreat.cpp:419`) | The routed unit keeps its supply (defender: supply − 2 after `498f0d`; attacker: all of it). No credit |
| `497c21` | The half-start stand-in: `orders.cpp:735` `sweepRoutedUnitsForRally` → `resolveRetreatOrDestroy` → `retreatOrDestroy` trapped branch with `wrapperRolls == nullptr` | Weapon credit (`kHalfMen`, PAL). Supply neither zeroed nor credited. The zero cannot be observed on an evicted unit (`campaign_writeback` reads no supply), so mirroring it is optional |

- **Same-side gate `[0x4f9ef8]`.** Only `0048e740` writes it (`48e7ce` resets it to 0, `48e882` sets it to 1 when
  attacker and defender share a side; bytes). The port only attacks enemy hexes (combat.md:5008-5022), so the gate
  is constant 0 and `498f0d`/`497c21` always credit. This is the existing port bound (`retreat.cpp:236-238`).
- **#64 interplay.** The original can trap a held Charge's defender twice and credit `498dc8` twice. Under DEVIATION
  #64 the port credits once, the same as for its weapon cost.

## 3. Readers and writers

### 3.1 `7d0fa0`/`7d0fa4` ("Supply Captured")

Writers are the loaders' `rep stosd` (zero), the `.SAF` read (`40b3aa`), and `4947a8` (PAL §1.1, re-checked by
`--xref`). Readers are the `.SAF` write (`40a616/40a624`) and the report painter `004306e0` (`4309a8/4309ae`), the
mid-battle and endgame "Supply Captured" row. Nothing else reads them: not the title (it reads `7d0fa8`), the
Armory, `00430da0` or the AI. Port: `LossTotals::supplyCaptured`; `save_file.cpp` already round-trips
`supply_captured=`; `report_screen.cpp` already paints the row.

### 3.2 `0x6026cc`/`0x6026d0`

| Access | Where | What |
|---|---|---|
| zero | `496142..496166` in `combat_DrlSetupCombatVariables` (CR 1, every attack) | `rep stosd` of 17 dwords from `0x6026a0`, which covers both counters |
| `+=` | `4947c5/4947cd` | the supply arm |
| `+=` | `42a085/42a08d` (`0042a010`) | dead: Combat.c via `00421200`, gated off in battle (combat.md:380-400) |
| read | `48fec5`/`49004b` (bytes), `0048fb20` | **the after-combat report, row 4 "Supply", Attacker/Defender cells**. Label `[0x5e0b8c]` at y 0x50, under Firepower/Casualties/Morale (decomp :111-131); "Supply" is the label in captures 33 and 62 |
| read | `429d55`/`429e4f` (bytes), `00429a10` | the same row in the legacy Combat.c dialog (decomp) |

Nothing else reads them: no AI, title, `.SAF` or VP code. Port: `AttackResult` has no such pair. The modal's Supply row
is `{-supplyCost, 0}` (`battle_screen.cpp:1292`; `combat.md:1604` is the mistaken source). The column is the
**capturer's role**: counter 0 at every defender-victim site, 1 at every attacker-victim site.

### 3.3 `g_SupplyPool` `0x4ec194`/`0x4ec198` (side 0 / side 1)

Method:
- `--xref` of both addresses, each hit decoded and mapped to its function;
- `--xref` of `0x4ec18c`/`0x4ec190` for indexed neighbours (none reach the pool);
- a grep of the whole decomp for `g_SupplyPool` and for `+ 0x83c`/`+ 0x840`, the offsets in the scenario-info struct
  based at `0x4eb958` (combat.md:4778-4790).

| Function | Sites | Use | Port counterpart |
|---|---|---|---|
| `loader_ReadScfMetadata` `00471f80` | base + 0x83c | sets the pool at a battle load | `buildBattleState`, `battle_state.cpp:270` |
| `save_WriteSafState` `00408fd0`:447, `save_ReadSafState` `0040a990` | base + 0x83c | `.SAF` | `save_file.cpp` `supplypool=` |
| `00494750` | `4947af` | the supply arm | new |
| `ui_ConsumeSupplyPool` `004bdc60` | `4bdcc9/4bdcd5` `sub` | rest, dig-in, bulk resupply, auto-rest; cost > pool refuses | `applyResupplyToUnit`, `orders.cpp:188-191`. **Sees the bigger pool** |
| `004bc930` | `4bca44/4bca4b` | shows the current player's pool: the `comb_rpt.lbm` panel, so the rest/resupply modal (role from decomp :187-200) | `ResupplyModal` (`battle_screen_input.cpp:271`, `battle_screen.cpp:314`). **Sees it** |
| `004c00b0` auto-rest sweep | `4c00ea..4c0189` | AI auto-play only: picks the first tier whose cost is below pool/4 (decomp :22-58; the `>> 2` is a signed divide; orders.md:1746) | **Unported**: `ai_turn_driver.cpp:163` always uses `kFull` (issue draft 2) |
| `ai_FormatGameDate` `004c4860` | `4c4943/4c4980/4c4a38/4c4a70` | the window title in battle phases 0x3dd..0x3e0 (decomp :40-76) | no port title (cosmetic) |
| `00430da0` tail | `430f59/430f5e` | money += leftover pool | `settleCapturedWeapons`, `turn.cpp:325`. **Sees it** |
| `004706c0`/`00470e70`/`00470f90`/`004725d0`/`00471310` | | scenario editor and its `.SCF` I/O | none needed |

No AI planner function (`0043xxxx`, `ai_*`) touches the pool, the counters or `7d0fa0`.

## 4. Executable evidence

- **Scratch dumps** (`re/extracted/dyntrace-oracle-w3/*.scratch.bin`, `0x6026a0..0x6026dc`; gitignored, so cite
  them as `melee_oracle_test.cpp`'s `kOracleFirepower` already does, as hand-entered rows):
  - `[0x6026cc]/[0x6026d0]` after a1..a5 = 0/0, 0/0, 0/0, 0/0, **552/0** (`scratch_supply.py`).
  - a5: defender 2021 (roster 38, weapon row 97 ".58 US 1855", FS 8, SC 3) has supply 5 → 4 (the exchange) → 2
    (`498f0d` takes 2). Men are 737 after casualties. 3 × 737 × 2 / 8 = 552.75 → **552**.
  - The dumps do not include the pool or `7d0fa0`.
- **The differential test is the a5 replay** in `melee_oracle_test.cpp` ("a2-a5 reproduce the dumps exactly" and "a5's
  defender resolution"). After porting, a5 must show `losses.supplyCaptured[0] += 552`, `supplyPool[0] += 552` and
  an Attacker-column captured value of 552.
  - a2..a4 must show 0 **in the `originalRead = true` replay** (the "reproduce the dumps" case).
  - In the #125 case (the port's own read), a4's defender retreats to 6958, so that replay credits a non-zero value.
    Its expectation is the formula on that run, not a dump value.
  - a1 (the `#99` test, `kA1Start`) shows 0.
- **Captures 33 and 62** show the Supply row as 0/0 where the port prints −1.
- **Not settleable by dump:**
  - `498dc8`, `498bac` and `497dad` (no dumped attack traps, withdraws or routs);
  - `497c21`.

  These rest on the bytes above. A mutation script over the a5 replay covers the shared helper: men before
  casualties, rounding, the count after the store, the capturer side, and the column.
- **Expected values that move once the arm is ported:**
  - `battle_screen_test.cpp:1561-1647`: the Supply row built from `supplyCost = 2` → "-2" becomes the captured pair.
  - `combat_invariants.h:125`: `supply[0] == -result.supplyCost`, used by `ai_turn_test`, `ai_battle_e2e_test` and
    others. The invariant becomes "Supply cells == the captured pair".
  - `charge_screen_test.cpp:1552`: `state.supplyPool == before.supplyPool` fails whenever the attacker withdraws
    (`498bac` credits side 1) or, under option (b), routs.
  - `melee_oracle_test.cpp`: new checks, no moved ones.
  - `report_screen.cpp:138-141` / `report_screen.h:44-45`: comments only.
  - `armory_money_test.cpp`'s half-start case (the `{0, 66}` weapon credit) is unchanged but should gain a supply check.
  - The corpus headless settle test keeps its inequalities.
  - Only `bull1-v1-main-51635ef-replaced.sav` has `supply_captured=0,0`; neither fixture has `supplypool=`. Both
    still load.
  - Seeded full-battle tests (`headless_battle_test`, `ai_battle_e2e_test` `playBattleToEnd`, the `armory_money_test`
    corpus case) assert structure or inequalities, not literals. A bigger pool or zeroed rout supply can change how
    a battle plays out, but none of them pins a value that would move.

## 5. Port map and lanes

**Helper.** A sibling of `captureWeaponCost`, in `rules/combat.{h,cpp}`. Shape:
`captureSupply(state, victimIdx, count, weapons) → int v`.
- It uses `weaponSupplyInfo` (`orders.h`; `combat.cpp` already includes it) and `victim.men`.
- It credits `losses.supplyCaptured[c]` and `supplyPool[c]` with `c = victim.side == 0 ? 1 : 0`, as
  `captureWeaponCost` computes it.
- It returns `v` so the attack can add it to the per-attack pair.

**The per-attack pair (`6026cc`/`6026d0`).** It lives on `AttackResult`, as an attacker-captured and a
defender-captured field. The attack collects it from the resolutions:
- `RetreatResolution`/`MoraleOutcomeResult` carry the credited `v` back to `melee_resolution.cpp`
  (`resolveDefenders`, the attacker relocation), `attack_steps.cpp` (`resolveDefenderMorale`) and `combat.cpp` (the
  `0048e740` attacker relocation);
- or `BattleState` gets a per-attack scratch pair, cleared by `resolveAttack` as `removalsPendingThisAttack` is.

The plan picks one. The half-start site credits no pair: it is dead in the original.

**Credits by site:**
- `498f0d`: in `applyFoundBranch`, on the count taken, before the store.
- `498dc8`: in the trapped branch, beside `captureWeaponCost`, on the whole supply and the men before the zero.
- `498bac`: in `relocateBrokenAttacker` slot 1, on the count taken.
- `497c21`: in the trapped branch when `wrapperRolls == nullptr`, on the whole supply. Zeroing it is optional.
- `497dad`: only under option (b) of §6.

**Modal.** `buildAttackResultModal`'s Supply row reads the pair. `supplyCost` stays for the combat log.

**Lanes (by file):**
- **A, rules:** `rules/combat.{h,cpp}` (helper and `AttackResult` fields), `rules/retreat.{h,cpp}` (sites),
  `rules/melee_resolution.cpp`, `rules/attack_steps.cpp`, tests (`melee_oracle_test.cpp`, the retreat and charge tests,
  `armory_money_test.cpp`).
- **B, presentation:** `shell/screens/battle_screen.cpp` (the row), `battle_screen_test.cpp`, `combat_invariants.h`,
  and the comments in `report_screen.{h,cpp}`.
- B depends on A's `AttackResult` field names in `combat.h`, so either the plan fixes the names and B starts when A
  lands, or B runs after A in one lane.
- **Overlap with #211:** its `00430da0` direction change touches `turn.*` and `battle_screen.cpp`
  (`openResultScreen`). Lane B shares `battle_screen.cpp` with it, but not the same function.

## 6. Scope check: one ruling needed (`497dad`)

**What happens in the original.** Any unit that routs during an attack runs `00497760`:
- a defender with slot 2, after `00498be0`;
- an attacker whose withdrawal search failed, from `00498990`.

`00497760` moves the unit (the flee) and then hands **all of its remaining supply** to the enemy (`497dad`). The
port has no `00497760` (#45, open), so:
- the routed unit keeps that supply and can keep firing and resting with it;
- the enemy's pool, its Supply Captured total and the between-battles money miss the credit.

**Worked example (player terms).** A Union brigade of 1,500 men has Springfields (Supply Cost 4, Full Supply 8) and 6
rounds left. The Confederates attack it, and it routs:
- Original: the found branch takes 2 rounds (the Confederates gain 4 × 1500 × 2 / 8 = 1,500). The flee takes the
  other 4 (3,000 more). The brigade has 0 rounds and the Confederates gain **4,500**.
- Port, with only the four existing counterparts: the Confederates gain **1,500**, and the brigade runs off with 4
  rounds. With 0 rounds the port refuses its attacks (`kNoSupply`, `combat_eligibility.cpp:61`, 4905d4) and cuts its
  return fire to one sixth (`combat.cpp:412`). With 4 rounds it does neither until it rests.

**Options:**
- **(a) Four sites only.** Port `498f0d`, `498dc8`, `498bac` and `497c21`; leave `497dad` to #45 as a disclosed port
  bound. This is the smallest change, but routs (the common big swing) are under-credited.
- **(b) Recommended: (a) plus zero-and-credit at the two existing rout stand-ins.** This changes no movement:
  - a routed defender that was not trapped: after the found branch, credit and zero the rest, counter 0;
  - a routed attacker in `relocateBrokenAttacker` slot 2: credit and zero all of it, counter 1.

  #45 later replaces the stand-ins together with the flee move. The one inaccuracy is `00497760`'s early delete
  (`00497eb0`: a unit already fleeing that has reached its flee target is deleted with no supply credit). The port
  cannot reach that case today, because it has no flee target.

  Cost: unlike (a), (b) changes the routed unit's own later play (its attacks and return fire, as above). Seeded
  full battles can therefore unfold differently. No test pins their literals (§4), but the headless sweep's numbers
  would move.
- **(c) Port #45 first.** That means the flee move, the surrender, the flee target and the notice. It is a much
  larger change and does not belong in this stage.

**Also in scope, no ruling needed:** the after-combat Supply row (§3.2). It is the counters' only reader, and the
port's row is wrong today with dump evidence. It is about 10 lines.

## 7. Corrections to earlier pins and notes

| Where | Correction |
|---|---|
| PAL §0.1 / §1.2 table | `00494880`'s six sites are reached through CR 8, 9 **and 0x1e** (`492a6b`), all dead |
| PAL §1.2 table, `00498dc8` | `counter` is `param_2 = 0` at all six wrapper calls, not "p2" in general; the unit's supply is not zeroed |
| PAL §1.2 table, `00498f0d` | `(u, taken, 1, 0, 0)`: the `ebx` pushed is 0 on that path (`498ec0`) |
| PAL §16 draft 1 | "five live sites": one of them (`497dad`) has no port counterpart (§6) |
| `combat.md:1604` | The "Supply" row is `[0x6026cc]`/`[0x6026d0]`, the per-attack captured supply by capturer role (`0048fb20`); it is not CR 0xd |
| `battle_screen.cpp:1240-1242` | The same: the "defender's own supply delta is not modeled" premise is wrong |

## 8. Issue drafts (outside this scope)

1. **The AI auto-play end-turn resupply tier is not ported (`004c00b0`).**
   - For an AI auto-play side, `004c00b0` probes `004bd870` at tiers 0x410..0x413. It takes the first whose cost is
     below the pool/4 (signed, truncated), and otherwise 0x414 (decomp; pool reads at bytes `4c00ea..4c0189`).
   - The port always passes `kFull` (`ai_turn_driver.cpp:163`).
   - Once captured supply grows the pool, the gap shows in which tier the AI picks.
2. **The window title's pool readout (`ai_FormatGameDate`, battle phases 0x3dd..0x3e0) has no port counterpart.**
   - The original shows the current player's supply pool in the title (`4c4943`/`4c4980`).
   - The port shows the pool only in the resupply modals. This is cosmetic; it is listed for completeness.
