# Stage 44 pins (BODY): `00497760` `combat_DrlExecuteRetreatOrSurrender` and its callers (#45)

One pass over `497760..497ea6` (`disasm.py 497760 497eb0`, identical to `t7-spec/my_497760_full.s`), the six
wrapper sites, `00498990`'s tail, `00497f60` and `004bf710`'s call. Labels: (bytes), (decomp), (corpus),
(inferred). The flee-target choice (`00497eb0` internals beyond §1, `00498650`, `00498710`, `00498810`,
`0044acf0`), the path functions (`0045d5d0`, `0045d650`, `00498000`) and the move (`0045c1e0` with the flee
flag, its MP debit and any draws inside it) are in `pins-rout-target.md`; this file pins only their call sites.

Roster record `[0x7d0fc0] + unit*0xf8`. `edi` = unit, `esi` = record offset, `ebx` = the unit's side `+0xb4`
(loaded at `497799`, callee-saved, rewritten only at `497807`/`497c11`/`497d88` to `p2`) (bytes).

## Headline findings

1. **Three exits** (bytes): early delete (return −1, `497855`), no-path removal (return 0, `497c85`), flight
   (return 1, `497e97`). The early delete is **not gated on `g_AttackInProgress`**: it can run inside an attack.
2. **The early delete deletes at once, mid-attack included** (`497832 call 0046c670`). `0046c670` shifts the
   roster down. The wrappers keep their slot arrays (`0x519e30..`, `0x519e38`) and `0044d2b0`'s `*param_1` as
   roster indices, so after an in-attack early delete every later-indexed slot names the next record. This
   needs Andy's ruling (Q1 at the end).
3. **No path inside an attack is not a removal** (bytes `497b38 cmp [0x4f2794],0; jne 497c92`). The unit takes
   the flight branch with whatever `00498000` returns. So the no-path removal is half-start only, and its
   `7d0f98` arm (`497be8`) and its clip block (`497c29..497c64`) are dead.
4. **The no-path removal's tally reads the wrong unit** (bytes `497bcb..497c03`): `[7d0f90 + side*4] +=
   unit[side].+0xbc`, the men of roster record 0 or 1, not of the routed unit (`eax = ebx = side`, `shl 5; sub;
   [edx+eax*8+0xbc]`). The decomp shows the same (`g_UnitDataTable[iVar6].strength`). `00498be0`'s same tally
   reads the right unit (`498d45`, `498db7`).
5. **`7d0f90` is the report's "Men Deserted" row and `7d0f98` "Men Surrendered"** (bytes, `004306e0`): labels
   `[0x5e0e38]` = slot `0xe2` = id 226 at y `0xd2` (`4307dc`), `[0x5e0e3c]` = id 227 at y `0xe6` (`4307f8`);
   values `7d0f90/94` at y `0xd2` (`430951..430974`), `7d0f98/9c` at y `0xe6` (`43097c..`). This contradicts
   `state.md`'s row table, `report_screen.cpp` and `retreat.cpp:303`. Out of scope: issue draft 1.
6. **`mode` (`p2`) has one live effect: which Supply cell `497dad` credits** (`counter` 0 → `[0x6026cc]`,
   1 → `[0x6026d0]`). It is also passed at `497829`, where the supply flag is 0, so the counter does nothing,
   and at `497c21`, where the sweep always passes 0. Its last reader, the clip-7 choice (`497c43`), is in the
   dead in-attack arm of the no-path block (bytes).
7. **No rules draw in the body** (bytes: no call to `00486aa0` or `004df000` in `497760..497ea6`). The only
   real draws below it are CRT draws (`004df000`) in `00403650` (clip variant, presentation) and in the move
   executor's march-fatigue pair (`pins-rout-target.md`).
8. **Flee state** `+0xe4` (0 none, 1 toward the HQ partner, 2 toward a chosen hex) and `+0xe8` (that hex,
   99999 none) persist across halves and saves (`.UDT` f30/f34, `pins-rout-target.md` headline 1). Within a
   battle only `00497760` and the rally `'Y'` handler `0044c850` write them. `0044c850` stores `edi` into
   `+0xac` (`44c8eb`) and `+0xe4` (`44c904`), both 0 per the decomp, and leaves `+0xe8` (bytes; `004975e0`
   also writes `+0xe4`, `pins-rout-target.md` §5). The automatic half-start rally reaches the same handler:
   on success `00463b40` builds a command through `0044c3d0`, whose type byte is `0x59` `'Y'` (`44c3d0`,
   bytes), and queues it (`463be2`). That `'Y'` applies through `0044c850` is from orders.md. Every unit is at
   (0, 99999) in all five w3 dumps (corpus). The port has neither field.
9. **No recorded behaviour exists.** All five w3 dumps have `+0xac` 0 and (0, 99999) for all 49 units (each
   dump re-counted). Both BULL1 `.sav` fixtures have `outcomecode=0` for all 43 records. The one corpus state
   datum is `TUTOR2.UDT` row 23, routed in mode 2 (`pins-rout-target.md` headline 9): it is a starting state,
   not an outcome. So every claim about behaviour here rests on bytes.

## 1. Control flow of `00497760(unit, mode)` (bytes)

```
A  497777..4977c3  colrow(+0x8c); if 00497eb0(col,row,unit) -> B
                   (00497eb0, 497ece..497f4f: +0xe4 in {0,1} -> 0; else 1 if the hex or one of its 6
                    neighbours (00474650 loop) equals +0xe8)
   497865          0045d5d0(unit, 0, 1000, 0, 1)
   49787a/497887   hq = 0044acf0(unit)   [esp+0x14];  ok = 00498650(hq)   [esp+0x2c]
   4978a3..4978e2  (newx,newy) = colrow(+0x8c); (fx,fy) = +0xe8 == 99999 ? (0,0) : colrow(+0xe8)
   4978e5..497992  four bound asserts (combatrl.c 0xa92..0xa95, 004842c0)
C  49799d..497a01  if +0xe4 == 2 and (reach[fx,fy] == 99999 [0x529350 + (fx*100+fy)*16, the 1000-MP flood]
                     or owner(newx,newy) != side [cell +0x3c, 0x63637c] or +0xe8 == 99999):
                     +0xe8 = 00498810(side, unit)
   497a07          004afef0 (music pump)
D  497a18..497a63  if +0xe4 == 0: (if hq != 99999 and ok: +0xe4 = 1); if +0xe4 != 1: +0xe4 = 2,
                     +0xe8 = 00498810(side, unit)
E  497a76..497aee  path = 0; if +0xe4 == 1: (if ok: t = 00498710(hq, unit, &n, buf, 0, 1);
                     path = 0045d650(unit, +0x8c, t, &n, buf, 0, 1)); if !path: +0xe4 = 2,
                     +0xe8 = 00498810(side, unit)
   497af4          004afef0
F  497af9..497b3f  if path -> FLIGHT; path = 0045d650(unit, +0x8c, +0xe8, &n, buf, 0, 1); if path -> FLIGHT;
                   if [0x4f2794] != 0 -> FLIGHT; else -> NO-PATH REMOVAL
```

- The owner test in C reads the unit's **current** hex (`newx/newy`, the `newx>=0` assert strings), not the
  target. Pinned as is (bytes); whether it is intended is not settled here.
- The decomp is wrong at E: it shows `state_ExtractMovePath(param_1, hex, uVar5)` with 3 arguments. Bytes:
  `497a9d add esp,8` pops only `hq, unit` and leaves `0, 1, buf, &n` for the 7-argument `0045d650`
  (`497ab2 add esp,0x1c`). Both `0045d650` calls take the same `(unit, hex, target, &n, buf, 0, 1)`.
- Mode 1 never stores its target: `00498710`'s hex is used for the path only (bytes `497aa4`).
- `[0x4f2794]` is `g_AttackInProgress`: 1 around the wrappers in `0044d2b0`, 0 at the half advance
  (`pins-supply.md` lines 87–93, bytes; decomp `0044d2b0`).

## 2. The early delete (B, `4977c9..497864`) (bytes)

Order: notice → `004974c0(unit)` lift (`497802`; `+0x8c/+0x90/+0x94` = −1) → `+0xac` = 5 (`49781b`) →
`00494750(unit, 0, 0, 3, mode)` (`497829`) → `0046c670(unit)` (`497832`) → `00449cb0(side read at 497840)` →
`004afef0` → return −1.

- **Men:** never written; `00494750` reads them intact after the lift. Weapon arm mode 3: the enemy gains
  Weapon Cost × trunc(men/8) (`pins-armory-logic.md` §1.2). Port: `captureWeaponCost(..., kEighthMen)` on the
  men before any zero; then men 0 under DEVIATION #191 (row 20), as the trapped path does.
- **Supply:** supply flag 0, so no capture; `+0x9c` is not read or zeroed. Port: no `captureSupply`.
- **Tallies:** none (no `7d0f9x` store on this path).
- **`00449cb0`** gets `[record now at the deleted slot].+0xb4` (`49783a..497847` reloads after the shift),
  the next record's side: the deviation-row-3 pattern. `00449cb0` is UI selection (port `battle_screen.cpp:40`),
  so harmless.
- **Delete:** `0046c670` shifts the roster, rebuilds every cell, and can end the battle through `004bf710`
  when the side is emptied (#83; S15-D19 lists `497832` as unmapped).
- Port counterparts: `004974c0` = `BattleState::evictUnit` / the lifted hex; `0046c670` = the roster removal
  (`removedFromRoster`, `recordMidBattleDeletes`); `00494750` = `captureWeaponCost`/`captureSupply`.

## 3. The no-path removal (`497b45..497c91`, `[0x4f2794] == 0` only) (bytes)

Order: `004b7ec0(unit, +0x8c, 1)` for UNITTYPE class (+0x2c) 11 or 12 → notice 167 → `00475180(unit)`
(result unused) → `ecx = +0x9c; +0x9c = 0` (`497bc3/497bc5`) → tally `[0x7d0f90 + side*4] += unit[side].men`
(`497c03`; the `7d0f98` arm `497be8` is dead, headline 4) → if `[0x4f9ef8] == 0`: `00494750(unit, ecx, 1, 2,
mode)` (`497c21`: supply capture + Weapon Cost × trunc(men/2)) → clip block (dead) → `004974c0` lift
(`497c6d`) → `+0xac` = 5 (`497c7a`) → return 0. No `+0xbc` store; no delete here: `00497f60` deletes it
(§7). Store order: supply zeroed, tally, capture, lift, outcome. Port today: the half-start stand-in's
trapped arm (`retreat.cpp` `retreatOrDestroy`, `wrapperRolls == nullptr`) credits both captures but puts the
men in `losses.eliminated` ("Men Surrendered").

## 4. The flight (`497c92..497ea6`) (bytes)

1. `+0xa0` MP = `00475250(UNITTYPE[+0x60].+0x30 × [0x4ea540])` (`497caf..497cc4`). `[0x4ea540]` is the double
   `0x3fe5559b3d07c84b` = **0.6667**, not 2/3. `+0x30` is the full-MP column `004c0970` refills from (decomp)
   (port `unitFullMp`). `00475250` rounds half away from zero (port `combat_basics.h`). For integer MP the
   result equals round(2·MP/3).
2. In an attack: `00403650(unit, [0x519e70] g_ComboDefenderHex, 3)` (clip action 3, Rout).
3. `004afef0`; `stop = 00498000(unit, buf, n, 1)` (`497cf6`).
4. UI globals: side == `g_CurrentPlayer` → `[0x5e1730]` = unit, `[0x5e0644]` = hex; else `[0x5f4d60]` = unit,
   `[0x5e0648]` = hex. Then `004b7660(-1, unit)` (camera). Both presentation.
5. If `stop != 99999 && stop != +0x8c`: `0045c1e0(unit, stop, 0, 1, 0, &tmp)` (`497d68`).
6. `004946c0(unit)` (`497d71`): clears `+0xa4..+0xa9` (port `attackedFromDir = {}`).
7. In an attack: `00475180` (unused), `ecx = +0x9c; +0x9c = 0`, `00494750(unit, ecx, 1, 0, mode)` (`497dad`;
   supply only). Not gated by `[0x4f9ef8]`.
8. If `+0xe4 == 1`: `+0xe4 = 2`, `+0xe8 = 99999` (`497dc6`, `497ddb`); then if `hq != 99999` and
   `004748a0(+0x8c, hq.+0x8c) == 0` (not adjacent) and `ok`: `+0xe4 = 1` (`497e1d`). So a mode-1 unit that
   reached its HQ partner, or whose partner is gone, switches to mode 2 with no target.
9. `004c4860` (timer/title refresh; presentation).
10. If `00497eb0` at the new hex: notice 257 (§5). Return 1.

Unit fields written in the flight: `+0xa0`, the move's own writes, `+0xa4..+0xa9`, `+0x9c` (attack only),
`+0xe4`, `+0xe8`. `+0xac` stays 2. Outside an attack the supply is kept.

## 5. Notices and presentation

Strings: slot = (addr − `0x5e0ab0`)/4, id from `0041a570`'s `FUN_0041cb10(id, slot)` (decomp), text from
`re/export-resources/string_*.txt`.

| Site | Title | Body | Gate (bytes) | Audience |
|---|---|---|---|---|
| `4977f9` early delete | 382 "NOTICE" (`5e10ac`) | 255 "A brigade done run back to their farms, General. We'll not see them again for this battle." (`5e0eac`) | `!attack` or side == `[0x4ed15c]` (`4977c9..4977e4`) | 3 |
| `497ba6` no-path removal | 382 "NOTICE" | 167 "Sorry, General. We love our country so much, we are running back to it!" (`5e0d4c`, port `kRoutedMoveRefusal`) | side == `[0x4ed15c]` (`497b7f..497b91`) | 2 |
| `497e8f` flight ends at or next to the target | 383 "WARNING" (`5e10b0`) | 257 "General, the brigade has fled to the supply train. If we do not get control of them quick, they'll run all the way back to their farms." (`5e0eb4`) | none | side == `g_CurrentPlayer` ? 3 : 2 |

- **Audience** (`00483e50`, bytes `483e9e..483fe7`): in an AI game (`00486e00` ≠ 0), audience 2 is shown only on
  the AI's turn (`483ee8..483efd`; `004c0a10` = `[0x5f4e58] == 1`, `g_AiAutoPlay`), audience 3 only on the
  human's turn (`483f43..483f5a` hide on the AI's turn). Not an AI game, no modem: always shown (`483fe7`).
- **`[0x4ed15c]`**: the start screen sets 2, no side yet (`4d76a0`, bytes). The side pick and the save
  reader set it (`4d7fed`, `4d743c`, `4d8364`, `40af97`, bytes; `45a66c` from `DAT_00503bfc`, decomp). Every
  half in hotseat it becomes `g_CurrentPlayer` (`4bf856 cmp [0x5f4e70],3; jne`, `4bf864`, bytes). The loader
  derives the game type by comparing it with the first player (`4055f1`, `40c50c`). So it is the human's
  side, and in hotseat the side whose half it is. `00497f60` (`4bfede`) comes after the player flip, this
  write and the `g_AiAutoPlay` writes (`4bf7f0`..`4bfbdc`). That is by address order inside `004bf710`; its
  branches were not walked.

| Notice | Hotseat | AI game, human's turn | AI game, AI's turn |
|---|---|---|---|
| 255 | always at half start; in an attack only for the current player's unit (a routed attacker) | half start of the human's half; a human attacker | never |
| 167 (half start only) | always | never (audience 2) | never (the swept unit is the AI's, gate fails) |
| 257 | always | the human's unit | the human's unit |

So notice 167 never shows in a single-player game (inferred from the two pinned gates). Harmless; port
faithfully unless Andy says otherwise. The port's `00498be0` trapped notice ignores the audience today
(`battle_screen.cpp` "Not gated on an AI half"): issue draft 3.

- **Clips:** `00403650(unit, defHex, 3)` in an attack's flight (`497cdc`); the no-path block's clips 8/7
  (`497c3b`, `497c64`) are dead. **Other presentation:** `004b7ec0` (class 11/12, no-path only; port
  `retreat.h:99` calls it presentation), `004b7660` (camera, flight), `004afef0` (music pump, 4 sites),
  `004c4860` (after the flight), `00449cb0` (early delete), `004842c0` (asserts only). None is gated on
  visibility inside `00497760` (no `004b79b0` call, unlike `0044c850`).

## 6. RNG

- **Body:** no draw (bytes).
- **Callees.** Method: take the callgraph closure, list the direct callers of `00486aa0`/`004df000` in it, and
  remove the hubs (`004842c0` assert, `00483e50` notice, `004afef0`, `004b7660`, `00449cb0`, `0046c670`,
  `00412950`). That leaves only `00403650` (CRT, `rng_RandCrt() % #Clips`, decomp line 74) and, inside
  `0045c1e0`, `0045df00`/`0045e100`. Those are CRT draws in the march-fatigue pair (unported, #112), made only
  for a flight inside an attack (`45c5ff`, `pins-rout-target.md` headline 8).
- **Why the hubs are excluded:** `004842c0` runs only on a failed bound assert. `00483e50(0x66, …)` answered by
  the AI goes to `00477660`, which returns 1 at `4776bc` with no draw (combat.md "`00483e50` audience 3", bytes).
  `0046c670` draws only through `004bf710`'s end-of-battle notices.
- **Order by branch:** early delete: none. No-path removal: none (its clips are dead). Flight: in an attack,
  one `00403650` draw (`497cdc`) after the MP store and before `00498000`; then whatever the move draws.
- **Port:** clip picks use the clip RNG (`videotable.h:71`), not `rules::Rng`. The melee oracle test replays
  no recorded original stream (`StdRng`/`ScriptedRng`). So porting the body adds no `rules::Rng` draw unless
  the fatigue pair is ported with the move. In the original the clip draw shifts later `00466cf0` CRT draws;
  this is the port's existing clip convention, not new here.

## 7. The callers

| Site | Function | Guard (bytes) | Args | Just before / after | Lifted? | Port stand-in replaced |
|---|---|---|---|---|---|---|
| `48b598` | `0048aba0` ex 1 | `48b58d cmp [slot+0x10],2` | `(D, ebx)` = `(D, 0)` | `00498be0(D,0,1)` `48b585` / next defender slot | yes (`48b4b2` → `48b6cb`) | `resolveDefenderSlotOutcome` → `surrenderRoutedSupply` (`melee_resolution.cpp` `resolveDefenders`) |
| `48c1a6` | `0048aba0` ex 2 | `48c19c` | `(D, ebp)` | `48c194` / next slot | yes (`48c0c0` → `48c2cf`) | same |
| `48cf2f` | `0048c510` ex 1 | `48cf24` | `(D, ebx)` | `48cf1c` / next slot | yes (`48ce46` → `48d063`) | same |
| `48db47` | `0048c510` ex 2 | `48db3d` | `(D, ebp)` | `48db35` / next slot | yes (`48da60` → `48dc76`) | same |
| `48e531` | `0048dee0` | `48e527` | `(D, esi)` | `48e51f` / loop end, then `00498990(0)` `48e54c` | yes (`48e454` → `48e54c`) | `resolveMoraleOutcome` (`attack_steps.cpp` `resolveDefenderMorale`) |
| `48f402` | `0048e740` | `48f3f8` | `(D, esi=0)` (`48f336`) | `00498be0` `48f3f0` (skipped for slot 0, Q7) / next slot | no (`0048e740` never lifts) | same |
| `498bc6` | `00498990` | `498bb4 cmp [slot],2` | `(A, 1)` | `00497550` re-place `498b19` (outcome-1 tail skipped) / return | no: after the re-place | `relocateBrokenAttacker`'s slot-2 arm (`attackedFromDir` clear, `surrenderRoutedSupply`); callers `melee_resolution.cpp` `decideAfterExchange`, `combat.cpp` (`0048e740` block, `0048dee0` seeded tail) |
| `497fb9` | `00497f60` | `+0xac == 2`, side == arg, `00463b40(u,1) == 0` | `(u, 0)` | settle `00466e40`, `00466ff0`, rally `00463b40` / delete when +0x8c == −1 | n/a | `sweepRoutedUnitsForRally` → `resolveRetreatOrDestroy` (`orders.cpp`) |

- The register pushed as `p2` at each wrapper site is the one pushed as `00498be0`'s middle argument, 0 at all
  six (combat.md Stage 15 Q6, `pins-supply.md` §3).
- A trapped defender has slot 5 (`498e3b`), so the guard skips it. In the wrappers the flight runs per slot,
  before the next slot's `00498be0`, so a fled D0 can block or free a hex for D1's search.
- The return value is ignored at every site but `497fc1`.
- **The lifted window (Stage 27):** the four melee sites and `0048dee0`'s run with the attacker off the board.
  `pins-rout-target.md` headline 5 refutes the Stage 27 lead: while `g_AttackInProgress` is set, the flood
  prices a step into either combat hex at 99999 (`45e7c0..45e7d9`), so the flight never enters or stops on
  the vacated hex. The flight must still run inside the window, in slot order, before the relocation.
  Correction (Stage 44 lane C): the hex is never used, but a lifted attacker also projects no ZOC, and the
  flood (`0045e900`) and `00414e30`'s Flee entry both read ZOC. Keeping the `0048dee0` attacker on the board
  would change a defender's flight next to it. DEVIATION 7 covers only the defender's retreat check, so the
  port lifts that attacker around each defender's `00498be0` and `00497760` (`resolveMoraleOutcome`'s
  `liftedIdx`) and re-places it in roster order after.

## 8. `00497f60(side)` (bytes, `497f60..497ff0`)

For `ebx` = 0 .. `[0x7d0bd8]`−1 in roster order: if side and `+0xac == 2`: `004afef0`, `00466e40(u)`,
`00466ff0(u)`, `r = 00463b40(u, 1)`; if `r == 0`: `v = 00497760(u, 0)`; if `v == 0` and `+0x8c == −1`:
`0046c670(u)` (`497fd5`). The loop always steps `add esi,0xf8; inc ebx`, so after either delete (`497832`
inside `00497760` for v = −1, or `497fd5`) the next record is skipped (#84, ported). Called only from
`004bfede`, with `g_CurrentPlayer`, when `[0x4ed160] == 0`.

What it replaces in `sweepRoutedUnitsForRally`: the else-arm (`orders.cpp` "Forced retreat/surrender"): the
`resolveRetreatOrDestroy(state, u, own hex, kRout)` call, its `destroyed` count, and the #84 skip and #83
emptiness test keyed on it. Keep: the roster-order walk, the settle pair, `attemptRally(roll 0)` and its
`outcomeCode = 0`. Add: `+0xe4 = 0` on a rally success (headline 8). The forced-retreat result becomes three
outcomes (fled, early delete, no-path removal), and both removals delete and skip.

## 9. Executable evidence

- `re/dumps/dyntrace-oracle-w3`: five `after-attack-N` roster dumps, 49 units each. Every `+0xac` is 0 and every
  `(+0xe4, +0xe8)` is (0, 99999) (script over `*.roster.bin`, stride `0xf8`). No rout, flee or surrender.
- `engine/tests/fixtures/bull1-v1-main-51635ef{,-replaced}.sav`: `outcomecode=0` for all 43 records.
- The melee oracle fixture (a1..a5) has no rout (`pins-supply.md` line 195), so its expected values do not
  move. The replay tests use `StdRng`/`ScriptedRng`. No recorded original RNG stream exists to check draw order
  against.
- **Tests that will change** (from the greps for the stand-ins):
  - `retreat_search_test.cpp`: "resolveDefenderSlotOutcome: slot 0 is a no-op, slot 2 collapses before the
    search, a trapped defender…"; "0048e740 attacker slot: a rout collapses before 00498990…"; "00498990
    step 3: the mode-0 search runs unchecked and forces outcome 2…"; "00498990 by slot outcome…"; "Away hex
    == origin (the half-start forced retreat)…" (its premise goes away); "00498be0 found branch
    (498ec4..498fc0)…" (its 497dad check).
  - `attrition_test.cpp`: "sweepRoutedUnitsForRally: a routed unit that FAILS the rally threshold is forced…"
    and the #84 skip cases (`:1251..:1305`), which reach the delete through the stand-in's trapped arm.
  - `armory_money_test.cpp`: "00497760 (497c21) through the half-start stand-in…".
  - `combat_morale_test.cpp`: "resolveAttack: kRangedMutual credits a routed defender's supply…" and
    "resolveAttack: a seeded-2 0048dee0 attacker hands the defender's side its supply…".
  - `indirect_fire_test.cpp`: "Friendly fire: … a routed friend's …".
  - `combat_invariants.h:215` (`497dad` note); any routed-defender final-hex assertion in the melee tests;
    corpus/headless battles (`headless_battle_test.cpp`, `ai_battle_e2e_test.cpp`, `armory_money_test.cpp`
    corpus case) wherever a rout occurs.

## 10. Scope check

Porting needs pieces the port lacks:

1. **The flee path and move** (`pins-rout-target.md` scope check): a Flee-column step cost, a flee flood and a
   flight walk. That file finds all three are variants of existing code in two movement files.
2. **Flee state:** two `BattleUnit` fields (defaults 0 / 99999, `.UDT` f30/f34), the `'Y'` clear (manual and
   automatic), and the port save (`save_file.cpp`, `docs/formats/sav.md`).
3. **The in-attack early delete** (Q1 below). The port's indices are stable, so it cannot reproduce the
   shift; it needs a ruling.
4. **The return round** (S15-B3): a defender that has fled may be out of reach and fire back less. The
   original has no return round, so this narrows an existing deviation.
5. **`0046c670`'s leader chain** (S15-D19): `497832` and `497fd5` go through the port's existing removal.
   Nothing new.
6. **The "Men Deserted" target of `497c03`** depends on issue draft 1 and Q2.
7. **Half-start notices:** the port's sweep returns counts only, so the shell needs a path to show 255, 167
   and 257 at half start.

The lift is not a scope item: the flight never uses the vacated hex (§7).

Smaller options:
- **(a) Half start only.** Port `00497760` for `00497f60` (`attack == 0`: all three exits) and keep the
  in-attack stand-ins. This avoids Q1, the march-fatigue draws and the return round, but still needs piece 1.
- **(b) Full, with the early delete deferred.** (a) plus the seven in-attack sites. An in-attack early delete
  is queued for the attack's tail (`removalsPendingThisAttack`), subject to Q1.
- In both: if piece 1 proves larger than `pins-rout-target.md` estimates, stop and re-scope.

## Open questions for Andy

**Q1. A routed unit beside its supply train that fights is deleted in the middle of the attack, and the
attack then works on the wrong units.**
In player terms: at dawn a routed Confederate battery fails to rally and flees to the hex next to its supply
train, where notice 257 warns that it may run off the field. It is still routed. The player then has it open
fire, which a routed unit may do. That attack's attacker slot is seeded 2 (#86), so `00498990` runs
`00497760(battery, 1)` (`498bb4` → `498bc6`, bytes). The battery is in mode 2 beside its target, so it is
deleted at once (`497832`, "run back to their farms").

The original remembers units by roster number, and the delete moves every later unit down one number. Say the
battery was unit 12 and the unit after it, unit 13, is an infantry brigade elsewhere. Once the attack returns,
`0044d2b0` runs `0044a670(12)` and the MP zero on the brigade now at number 12 (decomp), so a brigade that
never attacked loses its move. A defender can reach the same delete at the six wrapper sites if its check
routs it again while it is in mode 2 beside its target (whether a routed defender can draw slot 2 again was
not pinned here). In that case the stack's next defender slot is resolved on the record after it.

Recommendation: a genuine bug. Remove the unit at the attack's tail with the other removals, leave every other
unit's identity intact, and record a DEVIATION.

**Q2. A brigade that surrenders at dawn for lack of an escape route adds the wrong men to "Men Deserted".**
Example: Confederate brigade unit 17, 1,800 men, fails to rally and has no path. The original adds the men
of roster unit 0 (say 2,400; for a Union brigade, unit 1) instead of 1,800. Recommendation: a genuine bug
(wrong report figure); add the brigade's own men. This depends on issue draft 1 settling which port total is
"Men Deserted".

## Issue drafts (out of scope)

1. **The report's Men Deserted / Men Surrendered rows read `7d0f90` / `7d0f98`.** `004306e0` draws labels 226/227
   at y `0xd2`/`0xe6` with values `7d0f90/94` and `7d0f98/9c` (bytes `4307dc..43080e`, `430951..430988`).
   `state.md`, `report_screen.cpp` and `retreat.cpp:303` map those rows to other accumulators. Their writers are
   `00498be0` (`498d4b` surrendered, `498dbd` destroyed) and `00497760` (`497c03`).
2. `004975e0` (the "to the rear" prompt): see `pins-rout-target.md` issue draft 1. Not repeated here.
3. **Notice audiences are not ported.** `00483e50`'s audiences 2 and 3, together with `[0x4ed15c]`, hide some
   notices in AI games (bytes `483e9e..483fe7`). The port always shows `00498be0`'s trapped notice
   (`498d54..498d99`, audience 2 or 3).

## Counterparts of every original function touched

| Original | Port counterpart |
|---|---|
| `00497760`, `00497f60` | none (stand-ins: `surrenderRoutedSupply`, `relocateBrokenAttacker` slot 2, `resolveDefenderSlotOutcome` slot 2 in `rules/retreat.cpp`; `sweepRoutedUnitsForRally` in `rules/orders.cpp`) |
| `00497eb0`, `00498650`, `00498710`, `00498810`, `00498000`, `0045d5d0`, `0045d650`, flee `0045c1e0` | none in rules (see `pins-rout-target.md` port map; ordinary moves: `rules/movement_flow.cpp` `executeMovePath`) |
| `0044acf0` | `rules/org_chart.cpp` |
| `004748a0` | `directionToward` (`rules/retreat.cpp` uses it) |
| `00475530` | `hexColRow` |
| `00475250` | the round-half-away helper in `rules/combat_basics.h` |
| `004974c0` | `BattleState::evictUnit` / `kLiftedHexId` |
| `0046c670` | the roster removal (`removedFromRoster`, `recordMidBattleDeletes`, `rules/turn.cpp` `sideHasLivingUnits`) |
| `00494750` | `captureWeaponCost`, `captureSupply` (`rules/combat.h`) |
| `004946c0` | `attackedFromDir = {}` |
| `00475180` | `gamedata` effective strength; result unused here, so no call needed |
| `00466e40`, `00466ff0`, `00463b40` | `statFieldRecovery` ×2, `attemptRally` (`rules/orders.cpp`) |
| `0044c850` (`'Y'`) | `commitManualRally` and the sweep's success arm (`rules/orders.cpp`) |
| `00483e50` | `NoticeBox` + `modalQueue_` (`shell/screens/battle_screen.cpp`); audience routing: none |
| `00403650` | `playCombatClips` / `gamedata/videotable.h` |
| `004b7660` | the camera recenter (`battle_screen.h:771`) |
| `004b7ec0`, `004c4860`, `004afef0`, `00449cb0` | presentation; `00449cb0` = the battle screen's selection pass (`battle_screen.cpp:40`), the others none |
| `004842c0` | none (asserts) |

## Port map

| Piece | Port files |
|---|---|
| Flee fields, defaults, `'Y'` clear | `rules/battle_state.{h,cpp}`, `rules/orders.cpp` (`commitManualRally`, sweep rally success) |
| Save of the flee fields | `shell/save_file.cpp`, `docs/formats/sav.md` |
| The body (§1–4) | new `rules/rout_flight.{h,cpp}` (retreat.cpp already holds `00498be0`/`00498990`); retire `surrenderRoutedSupply` in `rules/retreat.{h,cpp}` |
| Flee path and move | `rules/movement*.{h,cpp}` (per `pins-rout-target.md`) |
| Wrapper defender sites | `rules/melee_resolution.cpp` (`resolveDefenders`), `rules/attack_steps.cpp` (`resolveDefenderMorale`), `rules/retreat.cpp` (`resolveDefenderSlotOutcome`) |
| Attacker site `498bc6` | `rules/retreat.cpp` (`relocateBrokenAttacker`), its callers in `rules/melee_resolution.cpp` and `rules/combat.cpp` |
| Half-start sweep | `rules/orders.{h,cpp}` (`sweepRoutedUnitsForRally`, `RoutedRallyResult`) |
| Notices 255/167/257, titles 382/383 | `shell/screens/battle_screen.cpp` (attack modal queue; the half-start path near `:357`), `rules/combat.h` (`AttackResult` flags) |
| Rulings | `re/notes/deviations.md` |

Lanes that share no file: {battle_state, save_file}, {movement*}, {shell notices}. The body, the wrapper
sites and the sweep all share `retreat.{h,cpp}` or the new file's API, so they form one lane, or two once
the API is fixed.
