# March fatigue (#112)

## Pins from WIN95 Cwg2.exe

1. 45c218/45c22d stores 467860 at the origin. On an admitted, affordable step
   45c5d7..45c64c skips both rolls for retreat (argument 5) and for useFlee
   outside an attack. 45c633 passes cost +34 to 45e100 (health), then
   45c644 passes +30 to 45df00 (organization), before MP debit. The tail
   recomputes morale at 45cbaf/45cbc7. Use the pre-order Undo snapshot.
2. 414e30 seeds from destination terrain. Following a road/rail (415200)
   clears both fields (414f4e..414fc8) and adds each non-stream, non-river
   row's O-Move and H-Move regardless of Contig (414b8f..414bbf). The
   Move/Flee fallback at 41507a does not restore them.
3. 45df31..45df85 and 45e131..45e185 index day, dawn/dusk, night with
   0, 1, 2 (schedule 0, 2/3, 1). Beginner returns before any write.
   Intermediate draws rand % 12 per point, from 4f3fc0 (three rows of
   twelve dwords). Only health uses 4f4050 on autoplay (45e1a7..45e1c6).
   4a1460 returns zero, so 45dfb0 and 45e218 never take the alternate path.
4. Advanced uses live rand % 100 <= trunc(100 * numerator / denominator)
   once per point (45e097..45e0be, 45e295..45e2bc, double at 4ea1a8).
   Denominator is 3*stat11 + 2*leader[6c] + stat10 + origin stat9, plus
   stat7 for health. Numerators by phase are 327/420/513 for health and
   286/368/449 for organization, except 163/245/327 for autoplay with
   at most one network player (45df03..45df46, 45e019..45e088,
   45e103..45e146, 45e1e2..45e286). Both subtract and floor at one
   (45e0d2, 45e2d0). Use the port's live Rng like liveStatRollSuccesses.

## Plan

One movement lane. Read both terrain columns and share roadFollowId (2).
Use the turn schedule bonus and leaderU7For (3–4). Pass the live stream
through normal moves, approaches and attack flights (1). Test order,
thresholds, phase, seats, Undo and rejected moves. Compare campaigns and
grinds at the default difficulty.

## Approach order

00416c10 calls the ladder once at 416d70 and submits the move at 416ddf.
Both 004651c0 and 00464e50 therefore see the original health, organization
and morale. Only the port revalidates on commit. Use those three values
for the duration of that check and restore the move's results before
formation change or any early return.
