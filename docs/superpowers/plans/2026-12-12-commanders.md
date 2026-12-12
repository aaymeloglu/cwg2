# Commander management

One lane shares the live roster, selection and attachment lookup.
See [commander pins](../../../re/notes/commanders.md).

1. Extend commandingHqUnit to both echelons and capture the two bands at
   entry and each half start (0044abe0). Verify boundaries and movement.
2. Feed leaderInfluenceValue and the panel twin from the same health-scaled
   arithmetic (0044aed0, 0044b220). Check both nonzero difficulties, signed
   rounding, formation, override and raw panel deltas.
3. Route A and menu 0x9c9f through a common prompt, selection mode and
   transfer (004161e0, 0044d610). Reuse originalHexOnMap and unitFullMp.
   Drive the UI through cancel, invalid clicks, transfer and timed feedback.
4. Draw live markers and filter sprites (004d9180). Check stack order,
   reload and campaign readers. Run focused mutations, suites and sweep.
