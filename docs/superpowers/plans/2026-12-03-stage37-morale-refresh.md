# Stage 37: the panel's stat9 store (#103) and the morale meter colour (#130)

Scope was agreed with Andy as #103 plus #130. The pins are in `re/notes/unit-panel-strip.md`
"Stage 37 pins". One lane, worktree `/Users/aaymeloglu/git/cwg2-stage37`; tasks run in order.

Coordinator ruling on the port location: reuse `rules::refreshUnitMorale`; no store in the renderer
and none at the head of `resolveAttack` (Stage 28's approach rule restores the stat9 the ladder read).

## Task 1: the selection store
- `BattleScreenInput::noteSelection` stores `refreshUnitMorale` for the selected unit. It is the
  funnel for the right-click (`0044a790`), `devSelectHex`, `aiSelectUnit` (`00476e60`'s per-order
  selection) and `selectFirstPlayerUnit` (`004bf710`). A restored battle reaches it through the
  same opening auto-select, so the save format is unchanged.
- Pins: "The two draw-time stores", "When each unit is drawn", "Executable evidence".
- Tests: corpus opening auto-select gives BULL1 1003 = 77, HARDEE1 1017 = 76 (the original's dumps)
  and BULL2H 1015 = 77 (shot 13's 39-row meter, #147), with every other unit unchanged.
- Churn: screen tests whose stat9 is the value at the order keep it across the selection
  (`selectKeepingStat9`); AI-driver tests give the attacker inputs that refresh gate-ready.

## Task 2: the attack-tail store and the grind
- `rules::resolveAttack` stores the attacker after the tail bookkeeping (the six
  `004175e0(-1, A0)` sites), unless it left the roster. The defender's store is the asynchronous
  `WM_PAINT` only: a port bound.
- `runAttackGrind` refreshes its attacker once before the first attack (the player's selection).
- Pins: the "Attack tail" row, "Where the port should store" 2-3.
- Tests: a `0048e740` attacker's final stat9 is the refresh at its final stats; `melee_oracle_test`
  drives a1 through `resolveAttack` and reads 1018's dumped 75; a2-a5 stay as they are.

## Task 3: the morale fill colour (#130)
- Rules: `00464e00` and `004650b0` (the hex-free attack number and readiness) on one shared
  `(4s + L) * 0.2 * 0.02` core with `attackNumberCore` and `chargeReadiness`; `00464d50` reusing
  `worthinessThreshold` (no strength escape); `00464ca0` sharing `planCharge`'s threshold pick and
  readiness gate.
- HUD: `FUN_0047a030` picks the tier from UNITTYPE `Charge?`; replaces `kMoraleFillTier`.
- Pins: "#130. FUN_0047a030 and its chain", "#130. Evidence".
- Tests: both branches; the 1.1 thresholds (Range > 1; class 5 in formation 0); the 0.3 gate with
  its equality; the tie sums 275/300/325/350 and 225/275; corpus BULL1 1003 high and 2012 / 1006
  mid once selected.

## Task 4: notes, ledger, drafts
- Notes: correct the shot 13 attribution under the pins; record the 0045bd70 gate as unported.
- Ledger: rows fired by `combat.cpp`, `orders.cpp`, `battle_hud.cpp`, `battle_screen_input.h`.
- Issue drafts: the half-start auto-select in rules for headless runs; the enemy panel following
  D0 after an attack; the move-order difficulty gate (`0045bd70`) if unported.

## Mutation checks (scripted)
Drop each store (selection, tail, grind); drop the tail's roster guard; swap the colour tiers;
`>` to `>=` at a tie; swap 1.2 / 1.4 in `00464ca0`; drop the −0.3 gate; invert `Charge?`.

## Review and audit
One lane review, then the whole-stage audit against `0049d120`, `0049c5e0`, the six tail sites and
`0047a030`.
