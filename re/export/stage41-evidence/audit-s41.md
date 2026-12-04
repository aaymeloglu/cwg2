# Stage 41 whole-stage audit (ee6b43a)

Result: no blocking findings and no should-fix findings. The port matches the bytes end to end.
Filed #208. Two PR 3 notes were added to #207.

## Checked clean (bytes)

1. **Every unit `+0xd4` writer.**
   - The 12 wrapper-tail sites (48b7a4 48b81b 48c39d 48c414 48d143 48d1bc 48dd58 48ddd2 48e5f3 48e65e 48f5c7 48f677), each capped at 40.
   - CR 0xf at 4924b8 is dead: no `00492130` call pushes rule 6 or 0x1f.
   - The `.UDT` f26 load at 40634a.
   - Record copies: the roster shift 46c73f, undo 4d1d65, the AI save/restore 4351fa/4352f0, and the editor copies 4dc51c/4dc6bc/4dcd1d. None changes `+0xd4`.
   - `004ad3b0` and reinforcement arrival write neither `+0xd4` nor `+0xbc`.
2. **Readers.**
   - Unit `+0xd4`: only 0049bf60 (the pips), 004ae1d0 and 407eb8 (`.SAF`), out of 107 displacement accesses classified by script.
   - Org f23/f24 readers: 004aab80, 004ae0a0, 00408070, and the Armory 004ae460/6f0/830 (PR 3).
   - Org f23/f24 writers: 00406580, 004ae1d0, 004ae0a0, 004aab80, 004ae240.
3. **Callers of `004ae1d0`:** 46c6f3 (0046c670) and 4adf82.
   - The 0046c670 callers: the 11 tails, the exit 44d075 (`menAtRemoval`), the sweep 497fd5 (the trap, #191), surrender 497832 (#45, a bound), the engineer 4bc5f5 (#87, a bound) and the editor (#106, a bound).
4. **The interlude chain.** 00401000 cmd 3 runs 4af510, then, when [0x4fe538] == 0, 004aab80 (40122a), then 0x3da.
   - The port runs growth once on each path: next battle, choice, 651 resume (the `[stage41-merge]` test passes), and headless. A campaign end runs none.
   - The RNG order: the pass, then growth (leaders u7/u8/u6 × n, then orgs × n), then the reload.
5. **`004aab80`, `004aae70`, `004ab0f0` and `004ab390/3e0/430`, read in full.** Nothing is omitted beyond the ruled deviations (#190, #194 (ii), #206). Nothing reads f24 or resets the deltas.
6. **The `004adf70` unit pass and `004ae0a0`, in full.** The aggregate running before `vacateStandIns` is equivalent.
7. **The seed and the `.SAF` writer.**
   - Loader table 0x4064f4: field 25 goes to `+0xd0` (40633c) and field 26 to `+0xd4` (40634a), with no clamp.
   - Writer table 0x407fdc: case 25 writes `+0xd0` and case 26 writes `+0xd4`. This independently confirms #205.

## Notes

- **N1.** The Armory window can reach `rand()` between growth and the reload. One path is the AI auto-answer 00483e50 → 00477660, which runs only in an AI context (#208). The other is the dismissal mint 004ceac0 → 00462f90 (PR 3, #207). The human pass-through draws nothing.
- **N2.** Under #194 (ii), the averaged counts feed n directly, so `orgHasUnit`'s two port bounds and `attachedCommanders`' last-resolve bound now reach growth.
- **N3.** f24 goes stale until `004ae240` is ported (#207). Only the Armory reads it.
- **N4.** The documented bounds hold:
  - a killed Range > 1 defender is never L18;
  - the #64 trapped defender gets no 48dd58 +2;
  - duplicate org ids;
  - a T index past the table.
- **N5.** The headless summary sums the pass's promotion deltas with growth's. It is relabelled "interlude".
