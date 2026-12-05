# Stage 43: captured supply (#210) and the early-finish direction (#211)

Scope agreed with Andy on 2026-12-05: #210 and #211 together, with #212 (notes) folded in by the coordinator.

Pins:
- `re/export/stage43-evidence/pins-supply.md` ("SP");
- `re/export/stage43-evidence/pins-early-finish.md` ("EF");
- `re/export/stage42-evidence/pins-armory-logic.md` §1 ("PAL"), corrected by SP §7.

## Rulings

1. **Rout supply (Andy, 2026-12-05, option b of SP §6).**
   - In the original, a unit that routs in an attack runs `00497760`. That function hands all its remaining supply to the enemy (`497dad`).
   - The port has no `00497760` (#45). It credits and zeroes that supply at its two existing rout stand-ins: the routed defender after its found branch, with counter 0; and the routed attacker in `relocateBrokenAttacker` slot 2, with counter 1.
   - There is no movement change. #45 later replaces both stand-ins with the real flight.
   - This is not a deviation: the supply effect is the original's. The port bound (no flee move, so no `00497eb0` early delete) is commented at each site.
2. **Both rosters empty at an early end (coordinator, EF §3, §5).**
   - The original's direction is `00475680(0)`, then `00475680(1)`: favour side 0 if it has a roster record, else side 1, else neither.
   - The port applies this literally, over `sideHasLivingUnits`. When both sides are empty there is no grade nudge and no ×1.25/×0.75 scaling.
   - On every one-sided end this equals the port's `winningSide` today. The both-empty end exists only through deviation 6 (#91).
   - `kTurnLimit` keeps `kNotEarly`.
3. **The after-combat "Supply" row** shows the per-attack captured pair (`0048fb20`), not `-supplyCost` (SP §0.2, dump evidence). `supplyCost` stays for the combat log and the attacker's own ammo.
4. **`497c21`** (the half-start sweep's no-path surrender) credits the pool and Supply Captured. It writes no per-attack pair, because the original's write there is dead. The unit's supply zero is optional, since the unit is evicted.
5. **`[0x4f9ef8]`, the same-side gate (amended by the coordinator during lane A).**
   - The port does keep this flag, as `AttackResult::friendlyFire`: an indirect miss that scatters onto a friendly hex (Stage 14, #10).
   - `498f0d` is gated on it (`498efd`), so the found branch credits nothing under friendly fire.
   - `498dc8` and the rout stand-ins are ungated.
   - `497c21` reads the previous attack's flag, which the port does not keep. It stays the constant-0 bound (`retreat.cpp:236-238`).
   - The melee and `0048dee0` wrappers' `498f0d` read the last `0048e740`'s flag too: the same constant-0 bound (audit N2).
6. **`0048dee0`'s seeded-2 attacker (audit S1).** Its unconditional `00498990(0)` runs `00497760(A, 1)` for a seeded 2, so ruling 1's stand-in (`relocateBrokenAttacker`) runs there too, with no change to the attack's presentation.

## Seam (on `stage43-supply` before the lanes branch)

- `AttackResult::supplyCaptured` (`std::array<int, 2>`, in `rules/combat.h`): index 0 is the Attacker column (`6026cc`), index 1 the Defender column (`6026d0`). Lane A fills it; lane B reads it.

## Lane A: rules (#210)

Files:
- `rules/combat.{h,cpp}`, apart from the seam field's declaration;
- `rules/retreat.{h,cpp}`, `rules/melee_resolution.cpp`, `rules/attack_steps.cpp`;
- tests in `melee_oracle_test.cpp`, the retreat, charge and melee tests, and `armory_money_test.cpp`.

Tasks:
- **A1. The helper.** `00494750`'s supply arm (SP §1) is a sibling of `captureWeaponCost`:
  - the formula is `W.supplyCost × victim men × count / W.fullSupply`, a truncating signed divide;
  - reuse `weaponSupplyInfo` and the capturer rule `captureWeaponCost` already uses;
  - credit `losses.supplyCaptured[c]` and `supplyPool[c]`;
  - return the value, so the caller can add it to the per-attack pair.
- **A2. The four existing sites (SP §2.2, §2.3, §5).** Use each site's count, read before its store:
  - `498f0d`: `applyFoundBranch`;
  - `498dc8`: the trapped branch, on the whole supply and the men before the zero, beside the weapon credit;
  - `498bac`: `relocateBrokenAttacker` slot 1, counter 1;
  - `497c21`: the trapped branch with no wrapper rolls; pool and Supply Captured only.
  - Then remove WATCH S15-B4.
- **A3. The rout stand-ins (ruling 1).** Credit and zero the remaining supply after the found branch's −2 for a routed defender, and in slot 2 for a routed attacker. Use men after casualties.
- **A4. The per-attack pair.** Carry each wrapper site's credit back into `AttackResult::supplyCaptured[counter]`. Pick the plumbing SP §5 offers: either through the resolution results, or a per-attack scratch on `BattleState` cleared where `removalsPendingThisAttack` is.
- **A5. Tests:**
  - the a5 replay credits 552 to side 0's pool, to Supply Captured and to the Attacker column;
  - a2..a4 credit 0 in the `originalRead` replay;
  - each site and each stand-in has a unit test;
  - fix `charge_screen_test.cpp:1552`'s pool equality;
  - `armory_money_test`'s half-start case gains its supply check.
- **Mutation script:** men before casualties, rounding, the count after the store, the capturer side, the column, and a dropped rout stand-in.

## Lane B: presentation and #211

Files:
- `shell/screens/battle_screen.cpp`: `buildAttackResultModal`'s Supply row and `gradeBattle`;
- `rules/turn.{h,cpp}`;
- `battle_screen_test.cpp`, `combat_invariants.h`, `turn_test.cpp`;
- comments only in `report_screen.{h,cpp}`.

Tasks:
- **B1. The Supply row** reads `AttackResult::supplyCaptured`. Update the premise comment at `battle_screen.cpp` ~1240, `combat_invariants.h:125` and `battle_screen_test.cpp:1561-1647` (SP §4).
- **B2. #211 (ruling 2, EF §8).** Derive the direction as `00475680` does over `sideHasLivingUnits`, keeping `kNotEarly` for `kTurnLimit`. Update the `#211` comments on `EarlyFinish` and `settleCapturedWeapons`.
  - Tests in `turn_test.cpp`: both sides wiped gives no nudge and no scaling; one side wiped, with either side current, favours the survivor.
- **Mutation script:** the row's columns swapped, `-supplyCost` restored, the both-empty nudge restored, and the side order.

## Coordinator

- Fold #212's corrections (EF §7) into `re/notes/state.md`.
- Fix `combat.md:1604` and PAL's corrections (SP §7).
- Fold EF's issue draft into a #177 comment.
- File SP §8's drafts: the AI tier probe `004c00b0`, and the title readout.

## Order

The lanes share no file. Merge A, then B. Then:
1. the full suite;
2. the headless sweep, whose numbers will move under ruling 1: record the difference from `headless_sweep_s42.log`;
3. the whole-stage audit;
4. CI's annotation checks;
5. the PR, after asking Andy.
