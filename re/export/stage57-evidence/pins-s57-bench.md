# Stage 57 lane bench: #201 (benched commanders), ported as DEVIATION row 32

No new pins. The paths, the counting tool and the worked example are Stage 56's
(`re/export/stage56-evidence/pins-s56-rules.md` #201, `bench_count.{sh,log}`, `bench_instrument.patch`).
Andy's ruling (issue #201, 2026-12-11): option 2, release the stale claim at the reload.

Facts the port rests on (all from the Stage 56 pins and the existing reload port):
- The reload `004aa7d0` runs the org merge `004ad770`, the leader merge `004ad6b0`, then the vacancy fill `004ad4d0`;
  the new step sits between the leader merge and the fill.
- `00408b70` marks every leader named as an org's commander, f18 or pool slot referenced (408d46/408d6e/408d9a);
  tier 5 `004631d0` skips a referenced leader (`46322b`), one out of action (`46323c`) or with health <= 0 (`463236`).
- Availability is `004adbf0`'s test (not out of action, health > 0), as the merge's relink uses it. A wounded
  leader keeps his f18: the interlude's return `004ac790` reinstates him through it.
- `004ad510` gives a filled org's f18 to the new commander only when the f18 holds 99999, so a vacant org whose
  benched f18 is released gets its new commander as f18.

Evidence:
- `headless_sweep_s57_bench.log`: the sweep with the fix. `headless_sweep_s57_bench_old201.log`: the same build with
  `CWG2_S57_OLD201=1` (`s57trace_201.patch`), byte-identical to `stage56-evidence/headless_sweep_s56.log` below the
  header (and the unmodified build reproduced it before the change).
- `attribute_s57_bench.log` (`attribute_s57_bench.sh`): per run, the number of orgs whose f18 the step changed at each
  reload, and the first differing battle. The proof is the switch: the release only writes f18s, and with it off
  the sweep is byte-identical to s56. "Every changed run's first difference follows a releasing reload" (0
  unattributed) is a consistency check that follows from it. 24 of 34 runs change (review recount); unchanged:
  ALL_WAR_1, BULLRUN, SHILOH, VALLEY, VICKS_1, WILDERN.
- `bench_count.log` (`bench_count.sh` over `bench_instrument_s57.patch`): 0 benched leaders after every reload in
  every campaign and side, and 0 newly benched (Stage 56: 1342 newly benched; ATLANTA 133/127, ALL_WAR 144,
  ALLWEST 118 after the last reload). The instrument's predicate is the release's gate and the release runs just
  before the fill, so this shows the gate has no hole. Re-service, counted by the lane review with a temporary
  instrument sampled at each reload: of 1244 leaders released across the 34 runs, 961 commanded an org again at a
  later reload (474 placed by a reload's fill); ATLANTA_0 112 of 123, ALL_WAR_0 111 of 129, ALLWEST_0 120 of 135.
  The rest were released at the last reload or benched again by the faithful tier-2 path.
- `mutate_s57_bench.py` / `.log`: 9 mutants (each gate conjunct, the new f18 value, the call and its order), all
  killed by `[stage57]`.
