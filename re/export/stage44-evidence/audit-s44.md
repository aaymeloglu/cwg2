# Stage 44 whole-stage audit (#45, the rout flight and surrender)

Audited the stage44-rout tree at 1de951e against the binary. The audit brief is in the coordinator's scratchpad (audit44.md). The suite passes, 2144/2144, and all 34 sweep runs end rc=0.

## Result

No blocking findings and no should-fix findings. No `00497760` branch, call site or flee-field writer is missing or misplaced.

## Notes (no action this stage)

- **N1. The AI's MP stash (bytes and decomp, order path not fully walked).** `0045c1e0` calls `0045d060` at `45c2c2`. On the AI's turn, that can write the stash `[0x4fd4d4]` into a fleeing unit's MP inside an AI attack. Half-start flights are safe. The port keeps no stash. Filed as #237.
- **N2.** The flee flood writes cell `+0x8c = 1` for every hex it pops (`45e728`), probably for the move-range overlay. Not ported; readers not traced.
- **N3.** A save made before Stage 44 loads every unit at (0, 99999). This is disclosed in sav.md and is harmless.
- **N4. Port bound.** After a flight, the attacker's MP is zeroed unconditionally (`combat.cpp` ~:1987). The original's `0044a670` gate would test the flight MP. A routed unit can neither move nor rally on that MP, so play does not change.

## Checked and clean

1. **Callers of `00497760`** (bytes, xref): `48b598`, `48c1a6`, `48cf2f`, `48db47`, `48e531`, `48f402`, `498bc6` and `497fb9`, matching BODY §7.
   - Each guard, mode, counter, lifted state and combat-hex pair matches the port's counterpart.
   - The callers of `00497eb0`, `00498650`, `00498710`, `00498810` and `00498000` are covered, or are out of scope as #229 and #230.
2. **Writers of `+0xe4` / `+0xe8`:**
   - the loader, with its clamps; reinforcements are built the same way;
   - the save, with validation;
   - `'Y'` `0044c850`, which clears the mode and keeps the target, in both the manual rally and the sweep;
   - `00497760`'s blocks C to E and its tail;
   - `004975e0` is #229.
   No campaign carry exists: `004ae1d0` writes only org fields, and the next battle reads its own `.UDT`.
3. **Movement** (bytes):
   - `00414e30`'s Flee and Attack entries, the seed `00414c40`, `00415520`, `00415680` and the road loop `00414b30`;
   - the ZOC and enemy zeros;
   - the flood `0045e520` / `0045e900` with flee, its budget, the combat hexes and the tie order;
   - `0045c1e0`'s own re-flood, its no-path exit and its step loop;
   - that `0045cdd0` and its callees do no org capture;
   - the `004b7660` → stat9 chain and its gates;
   - the empty-path reading of `0045d650`.
   All of these match.
4. **Removal:** both removals go through `removeFromField`, immediately at half start and deferred in an attack (#224). Clean:
   - the leader chain, the mid-battle delete record and `sideHasLivingUnits`;
   - the #84 skip, the #226 tally, and `menBeforeRemoval` into `00462190`;
   - the exchange-1 and exchange-2 broke-flag behaviour (row 24).
5. **Interactions:** clean throughout:
   - the return round, Stage 43's supply credits and indirect friendly fire;
   - the AI driver's live re-reads;
   - the save, which is refused while removals are pending;
   - the sweep's atomic place in `startNextHalf`.
6. **Presentation:** `RoutFlight` and `RoutNotice` are recorded at every call in call order, and no rules state lives only in the shell.
