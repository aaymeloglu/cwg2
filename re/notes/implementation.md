# Current implementation and RE entry points

Player-visible behavior is decided by the original CWG2 oracle. Use captured
runtime evidence and the corresponding binary call paths before choosing among
behavioral alternatives. A passing port test establishes consistency; it does
not establish fidelity by itself.

| Area | Live implementation | Evidence and remaining work |
|---|---|---|
| Combat | `engine/src/rules/combat.cpp` | `combat.md`: "Dyntrace 2026-07-11" establishes the standalone DRL dispatch; "Live combat formula family" identifies formulas and call sites. Campaign dispatch remains unverified. |
| Board membership | `engine/src/rules/battle_state.h` | `00498be0 -> 004974c0` removes destroyed units from the original board. The port retains their stable slots/last hex for reports but excludes them from occupancy. |
| Stack order | `BattleState::unitsAt` | `combat.md`: rear-attack and defender selection consume occupant order. Saves must preserve arrival order. |
| Turn and movement | `rules/turn.cpp`, `movement.cpp`, `orders.cpp` | `orders.md`: reinforcement placement, movement costs, rally and resupply; `gameplay.md` contains observed UI behavior. |
| AI | `rules/ai_planner.cpp` | `ai.md`: confirmed scorers, approximated assignment wrappers and unresolved behavior. |
| Save/load | `shell/save_file.cpp`, `shell/battle_restore.h` | `docs/formats/sav.md`: original format and the separate native format. Both UI and CLI use the same validated restore boundary. |

Keep unresolved details explicit: positional stat names, initial leader health,
the persistent flee driver, manual rally/routed movement, elevation, and AI
assignment wrappers still need evidence. Their current notes and local code
comments describe the individual limits; this list is not exhaustive.

Use `docs/oracle/setup.md`'s latest addendum for the working Wine launch path,
and `docs/superpowers/plans/2026-07-31-oracle-dyntrace-recipe.md` for bounded
memory captures. Binary exports and raw captures stay local and gitignored.

Code comments should state current behavior, original addresses, confidence,
and a short evidence reference. Delete superseded explanations. The annotation
coverage gate measures inventory classification, not recovered behavior.
