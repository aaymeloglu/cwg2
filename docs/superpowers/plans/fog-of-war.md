# Fog of war

One lane because the rules, shell and tests share the same battle state.

1. Add observer scans with hexDistance and losBetweenSorted, the viewer
   predicate and turn refresh. Preserve the choices and marks through
   native saves. See spotting.md V1–V3.
2. Carry V3–V4 into the move flood and commit, using admitsAt and the
   existing Undo sync. Reuse the indirect order confirmation and multiplier.
3. Gate map, minimap, unit panels and interactions on V4–V5. Wire V1
   in Options and at fresh battle entry.
4. Cover range, routed observers, LOS, both seats, hidden actions, saves,
   and movement interruption. Run the suite, mutations, campaign comparison
   and annotation checks.
