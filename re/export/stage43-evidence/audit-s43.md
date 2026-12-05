# Stage 43 whole-stage fidelity audit (audit43, at 7ef30c0; fix verified at 8300dc2)

**Result:** 0 blocking, 1 should-fix (fixed), 4 notes. The suite passed 2080/2080 before the fix and 2081/2081 after it.

## Should-fix S1 (fixed at 8300dc2, verified by the auditor)

`0048dee0`'s seeded-2 attacker tail is a `497dad` route that had no stand-in. The original's path is:
- `48e549..48e54c` runs `00498990(0)` with no outcome guard;
- for a seeded 2 (#86), that re-places the attacker on its own hex (`498b19`);
- it then runs `00497760(A, 1)` (`498bb4`, `498bc6`), whose in-attack arm hands the defender's side all the attacker's supply (`497d98..497dad`, counter 1).

**Fix.** `relocateBrokenAttacker` now runs there with the attack's presentation unchanged. The A2c invariant and a new test cover it, and a hand-run mutant was killed.

**Verified:**
- the flat −1 (`48e377`) comes before the stand-in;
- the counter is 1;
- the re-place is `00497550` (`498b11`/`498b19`);
- the Firepower "after" sample sees supply 0, as the original does (`48e554`).

## Notes

- **N1.** `state.md:520` and `:658` said the captured-total writers were "NOT LOCATED". Both are corrected.
- **N2.** The melee and `0048dee0` wrappers' `498f0d` read the last `0048e740`'s `[0x4f9ef8]`. This is the constant-0 bound, now in ruling 5's text.
- **N3.** #11's artillery withdrawal (`48f3f0`, `00498be0(def, 0, 1)`) would also credit supply and weapon cost. It is unported with #11, and a comment is posted there.
- **N4.** Which defenders lose supply follows the port's slots, which the unported pre-fire `00464330` decides (#67). Out of scope.

## Checked clean

1. **The callers of `00494750`.** There are 16 call sites by xref:
   - 8 dead (jump table `0x492b30` and the wrapper CR set);
   - 3 with the supply flag 0;
   - 5 live supply sites, each matched to a port site or a recorded bound:
     - `498f0d`: count `≤ 2` → all of it, else 2, read before the store, gated `498efd`;
     - `498dc8`: the whole supply, men before removal, ungated;
     - `498bac`: `< 2` → all of it, else 2, counter 1;
     - `497dad`: the whole supply, zeroed before the call, at every wrapper slot-2 site, plus S1;
     - `497c21`: half-start only, with no pair.
2. **Supply writers near the rout, retreat, trap, withdraw and surrender paths:** each is matched (`498edb`, `498b7c`, `497bbc`, `497d98`). The port makes no extra supply write.
3. **Readers of `4ec194/198`, `7d0fa0/a4` and `6026cc/d0`:** they match pins-supply §3. CR 1 zeroes the pair every attack (`496142..496166`). Every port reader reads live state.
4. **The per-attack pair:**
   - fresh per attack;
   - melee defenders and both Charge exchanges accumulate into `[0]`, the attacker into `[1]`;
   - ranged, short and indirect defenders go into `[0]`, and the ranged attacker into `[1]`;
   - the half-start credit never touches a result.
5. **#211.** `00430da0` (`430e94..430f6a`) and `00475680` (`475680..4756b5`) match `earlyFinishDirection` on every route to the result screen, including the 651 resume and the dev hook.
6. **The save.** `supply_captured=` and `supplypool=` round-trip; the per-attack pair is not saved, as in the original.

**Dump.** `scratch_supply.py` re-run gives 0/0 for a1..a4 and 552/0 for a5; the a5 replay test checks the same values.
