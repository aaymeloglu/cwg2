# Deviations from the original: bugs we fix rather than port

The port follows the original game's behaviour as recovered from the binary, quirks included. The
exception is a genuine defect in the original, i.e. behaviour that breaks play or contradicts the game's
own intent (a soft-lock, the computer playing the wrong side, a destroyed unit that fights on). Andy rules
each one. The port then implements what the original clearly intended and records the deviation here.

This list covers only those rulings. Port bounds (behaviour not yet ported) and approximations are not
deviations; they stay in the stage notes.

**Adding one:** add a row when Andy rules a behaviour an original defect. Cite the addresses. Put a
`DEVIATION (#issue)` comment at the port site, and keep the full analysis in the stage notes.

| # | The original does | The port does | Evidence | Port site | Ruling |
|---|---|---|---|---|---|
| 1 | At map edges, the minimap's viewport rectangle drifts outside the minimap. | Clamps the rectangle inside the minimap. | Observed in the oracle (`14-battle-edge-scroll-minimap.png`); [battlefield.md](battlefield.md), minimap section | `shell/screens/battle_hud.cpp` (`minimapViewportRect`) | Andy, Stage 5 |
| 2 | When a routed unit's surrender in the rally sweep empties a side and the new side is the first player, the nested `004bf710(0)` at `46c810` flips the phase again. It hands the half to the other side and leaves `[0x4ed160]` at 1 until a load, so arrivals and resets are skipped for the rest of the battle. | Ends the battle in both phase cases; the emptied side loses. | `46c810`, `4bf803`, `4bf869`; [orders.md](orders.md) "Stage 23" | `rules/turn.cpp` (`endHalf`) | #83, 2026-11-23 |
| 3 | The same sweep's emptiness check reads `+0xb4` of the record *after* the deleted one (post-compaction), so an emptied side usually goes undetected. | Tests the deleted unit's own side. | `46c7e4..46c7fb`; [orders.md](orders.md) "Stage 23" | `rules/orders.cpp` (rally sweep) | #83, 2026-11-23 |
| 4 | The in-game menu commands `0x9cac` / `0x9cad` set the game type from the picked side without normalising it against the first player, so the computer can end up playing the human's side. | Has no mid-battle side switch. If one is added, it must seat the human on the picked side and the computer on the other. | `004d03b0`; the loader's normalisation `4055e7..4055fe`, `40c502..40c519` | none yet | #89, 2026-11-23 |
| 5 | A defender trapped in exchange 1 of a held Charge keeps its men and has no out flag. In exchange 2 it fires at full strength, is shot at and re-resolved, and can end undeleted with `+0xac` 2. `0048c510`'s exchange-2 tail never deletes a flagged trapped slot. | Zeroes its men at the trap. It sits out exchange 2 as a flagged slot does, and the tail always deletes it. So it always adds its trap-time strength to the report's Casualties (`0048f7a0`, #93), where the original adds nothing once `48c15c`/`48dafc` overwrite its 5 with 2; and `menRatio` (0043b250) counts it. | `498cc1..498e53`, `48b94a`/`48d6a5`, `48c15c`/`48dafc`, `48dd0a`; [orders.md](orders.md) "Stage 24" | `rules/retreat.cpp`, `rules/melee_resolution.cpp` (`resolveDefenders`) | #64, 2026-11-24 |
| 6 | `004c08b0` counts a side as living while any record remains in the roster, so a unit at 0 men from casualties alone keeps its side alive and stays in the battle. | A unit at 0 men is destroyed: evicted at the casualty, and not counted by `sideHasLivingUnits`. | `004c08b0` (`4c08d9..4c08e0`), `00462a60`; [orders.md](orders.md) "Stage 24" | `rules/turn.cpp` (`sideHasLivingUnits`), `rules/combat.cpp` (`applyCasualtySeverity`) | #91, 2026-11-24 |
| 7 | `0048dee0` (the Specialist short-range attack) lifts the attacker off the board before the defender loop, so each defender's retreat check reads the attacker's hex as cell −1: elevation 0 and a zeroed terrain record. | Leaves the attacker on its hex, so each defender's retreat check reads the attacker's real hex. The melee wrappers make the same read and the port still reproduces it there (#125). | `48e440..48e454` (`004974c0`), `48e47b` (`00463f20` → `00464f70`); [combat.md](combat.md) "Stage 27 — #51" | `rules/combat.cpp` (`resolveFireExchange`) | #51, 2026-11-27 |
