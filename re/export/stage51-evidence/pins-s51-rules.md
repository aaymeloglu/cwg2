# Stage 51 lane A pins: #258 (coast ladder on ordinary moves), #266 (retreat walks the flee flood)

One pass over the bytes per function. Disassembly via re/export/stage15-evidence/disasm.py; decomp in
re/export/decomp/. Stage 44's pins (re/export/stage44-evidence/pins-rout-target.md §4 and its addendum)
already cover 0045e520, 0045e900, 0045d650, 0045cc20 and the [0x4f40ec] break for the rout flight's call;
the retreat's call differs only in the arguments below.

## P1. 00414e30's legality order (414e99..414ed2)

- 414e99 `call 0x415520` (hexside test), `je 4151dc` on 0.
- 414ea9..414ec8: `call 0x415680(col, row, unit, [esp+0xbc], 0x5020f0)`. `[esp+0xbc]` is 00414e30's
  FOURTH argument (the same slot 41509e tests; 4150ac reads the unit from `[esp+0xb0]`). `0x5020f0` is the
  seed record 00414c40 built for D (Move at +0x10 = 0x502100, Flee at +0x1c = 0x50210c).
- `je 4151dc` on 0: Move and Flee zeroed.
- 414ee8 `call 0x415200`: the road probe, only after both tests pass.

So the order is hexside, then 00415680, then the road loop. 00415680's flag is 00414e30's fourth argument,
not a constant.

## P2. 00415680(col, row, unit, flag, rec) range column (4156c5..4156f3)

- flag != 0: Flee (+0x1c) must be in 1..19 (`jle` / `cmp 0x14; jl`).
- flag == 0: Move (+0x10) must be in 1..19.
- Then the shared coast ladder (4156fd..). The port's terrainAdmits already implements both halves.

## P3. 00414e30's fourth argument and ZOC (41509e)

- `cmp [esp+0xbc], 0; jne 415162` skips the whole ZOC block (4150ac..41515d).
- The enemy-on-D zero (41517a..41518d) and the climb (415192..) are not gated by it.

Fourth argument nonzero therefore means: Flee range plus ladder for legality, and no ZOC zero.

## P4. 0045c1e0's arguments into the flood (45c296..45c2b9)

After the log call (7 pushes, `add esp, 0x1c` folded into 45c2ab), the return address sits at
`esp+0x644`, so `[esp+0x654]` = arg 3 (useFlee) and `[esp+0x658]` = arg 4 (the fifth argument).
Pushes, last first: ecx = arg 3, edx = arg 4, buf, &n, stop, from, unit. So:

    0045d600(unit, from, stop, &n, buf, arg4, arg3)

0045cc20 (45c2e6) sits between the flood and the `n <= 1` test and returns its n argument whatever the
mode (decomp: both arms return the same stack argument; pins-rout-target.md §4, "0045cc20 between"), and
45c2f2..45c37c runs only in a networked game or when attacking (arg 2, 0 here), so 45c37f reads
0045d650's count.

0045d600 (45d600..45d64d): `eax = -1; if (p6 != 0) eax = 0x1e` (45d601..45d610), then
`0045d5d0(unit, 0, eax, p6, p7)` -> `0045e520(unit, 0, budget, mode = p6, flee = p7)`, then
0045d650 with the same arguments (0045d650 reads neither p6 nor p7).

0045e520 passes `mode` to 0045e900 as its sixth argument (decomp, state_MoveStepLegalCost call), and
0045e900 hands it to 00414e30 as the fourth argument. The `-1` budget arm reads UNITTYPE MP when
flee or mode is set; budget 30 bypasses it.

| Caller | 0045c1e0 args | flood |
|---|---|---|
| 00497760's flight (497d68) | (unit, stop, 0, 1, 0) | 0045e520(unit, 0, -1, 0, 1): UNITTYPE MP, ZOC on, Move-column legality |
| 00497760's decision flood (497865) | (not 0045c1e0) | 0045e520(unit, 0, 1000, 0, 1) |
| 00498be0's retreat, 0044d710 (44d785) | (unit, hex, 0, 1, 1) | 0045e520(unit, 0, 30, 1, 1): budget 30, ZOC off, Flee-column legality |

0044d710 (decomp): `dugIn = 0`; formation 0 for classes 2/4/7/8; `0045c1e0(unit, hex, 0, 1, 1, &local)`;
then 0045cc40 and a redraw. 00498be0 ignores its return and sets g_MoraleCheckResult = 0.

## P5. 0045c1e0's walk with the fifth argument set

The walk's per-step 00414e30 (45c4b7..45c505) pushes `[esp+0x63c]` = arg 4 as its fourth argument, so
each step is costed in the same mode as the flood. Then:

- 45c52f `cmp [esp+0x63c], 0; jne 45c5ab`: the loop's own ZOC zero is skipped.
- 45c5ab: a zero Flee is the refusal sound and the next pair (unchanged from Stage 44).
- 45c5d7 `cmp [esp+0x63c], 0; jne 45c5f5`: the `MP - cost < 0` stop is skipped.
- 45c5f5..45c652: every debit (`sub [unit+0xa0], edi` at 45c617 and 45c652) sits behind
  `cmp [esp+0x63c], 0; jne 45c659`. No debit.
- 45c659..45c66a: `if (MP == 1) MP = 0`, NOT gated. A retreating unit with 1 MP left ends with 0.
- The step itself (0045cdd0, the owner write at 45c7b1 / 45c951) runs on both MP arms. 0045cdd0 zeroes
  `[0x4f40ec]` except under fog, where a step that spots a new enemy sets it and the loop leaves at the next
  pair (45c438); the port's all-visible model keeps it 0 (pins-rout-target.md §4, "0045cdd0"), in both modes.
- The board-exit / VP modal needs arg 3 == 0 (45ca54 region); arg 3 is 1 here.
- The Rout voice (45c3e0..45c3f3) sits after the `n <= 1 -> 45cb36` test (45c37f), so a retreat with no
  path plays no voice and takes no step; the tail stat9 store (45cbaf / 45cbc7) still runs.

## P6. Attack hexes

00498be0 runs inside an attack: `[0x4f2794]` (g_AttackInProgress) is 1 around the wrappers in 0044d2b0
(pins-rout-body.md §1, citing pins-supply.md and the 0044d2b0 decomp), so the flood refuses a step into
g_ComboAttackerHex or g_ComboDefenderHex (45e7c0..45e7d9), as for the rout flight at the same wrapper
sites. The port passes the same `{awayFromHex, targetHex}` pair runRoutFlight uses.

## P7. The clip

00498be0 queues the retreat clip before the move with `video_QueueCombatClip(unit, g_ComboDefenderHex, 2)`
(decomp, found branch). The port's RetreatResolution::destinationHexId stays the found hex (what the
search returned); its presentation use is unchanged by this stage.
