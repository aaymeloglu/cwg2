# Current implementation and RE entry points

Player-visible behavior is decided by the original CWG2 oracle. Use captured
runtime evidence and the corresponding binary call paths before choosing among
behavioral alternatives. A passing port test establishes consistency; it does
not establish fidelity by itself.

| Area | Live implementation | Evidence and remaining work |
|---|---|---|
| Combat | `engine/src/rules/combat.cpp`; `rules/combat_eligibility.cpp` (attack ladders `00490430`/`00491260`); `rules/retreat.cpp` (retreat search `0048a490`, `00498be0`, `00498990`); `rules/leader_replacement.cpp` (leader chain `00462e60`) | `combat.md`: "Dyntrace 2026-07-11" establishes the standalone DRL dispatch; "Live combat formula family" identifies formulas and call sites; "Stage 15 T1 pins" Q1-Q13 and "Stage 15 close-out (T10)" cover the ladders, the retreat search and the leader chain. Campaign dispatch remains unverified. |
| Board membership | `engine/src/rules/battle_state.h` | `00498be0 -> 004974c0` removes destroyed units from the original board. The port retains their stable slots/last hex for reports but excludes them from occupancy. |
| Stack order | `BattleState::unitsAt`, `stepUnit`, `placeUnitInRosterOrder` | `combat.md`: rear-attack and defender selection consume occupant order. A move, retreat or rout flight appends the mover, except that an Engineer entering an occupied hex takes slot 0 (`0045d430`, #234); a re-place sorts by roster. The save retains the live list for validation. Deletion, Undo and load restore roster order across all stacks (`00412b90`, #101). |
| Turn and movement | `rules/turn.cpp`, `movement.cpp`, `orders.cpp` | `orders.md`: reinforcement placement, movement costs, rally and resupply; `gameplay.md` contains observed UI behavior. |
| AI | `rules/ai_planner.cpp` | `ai.md`: confirmed scorers, approximated assignment wrappers and unresolved behavior. |
| Save/load | `shell/save_file.cpp`, `shell/battle_restore.h` | `docs/formats/sav.md`: original format and the separate native format. Both UI and CLI use the same validated restore boundary. |

Keep unresolved details explicit: positional stat names, the routed unit's
flee move `00497760`, the persistent flee driver, manual rally/routed movement,
elevation, and AI assignment wrappers still need evidence. Their current notes and local code
comments describe the individual limits; this list is not exhaustive.

Use `docs/oracle/setup.md`'s latest addendum for the working Wine launch path,
and `docs/superpowers/plans/2026-07-31-oracle-dyntrace-recipe.md` for bounded
memory captures. Binary exports and raw captures stay local and gitignored.

Code comments should state current behavior, original addresses, confidence,
and a short evidence reference. Delete superseded explanations. The annotation
coverage gate measures inventory classification, not recovered behavior.
