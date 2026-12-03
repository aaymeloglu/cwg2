# Stage 34: unit-panel input (#142 charge toggle, #137 AI-half gate, #144 toggle hints)

The scope is fixed by the coordinator's brief: issues #142, #137 and #144. The pins are in
`re/notes/unit-panel-strip.md` under "Stage 34 pins".

Rulings made from the pins:
- **#144, leader-name rename: not ported.** The port's names come from the immutable scenario roster and no
  name is saved. The rename needs mutable name storage, a save-format bump and a new battle modal hosting
  `ui/editbox.h`. It becomes its own issue (scope note in the report). Only the three hover hints are
  ported.
- **#137, computer-vs-computer:** the port gates on `aiControlsCurrentSide()`, as every other ported
  `004869b0(1)` site does. The original lets the local side's half through in a computer-vs-computer
  game (pin "AI-half gate").
- **#142:** the existing clear of the armed flag on every attack attempt stays as it is (ledger
  S15-D27). The row is reset only where the original resets it.

There is one lane, worktree `/Users/aaymeloglu/git/cwg2-stage34`. The tasks share `battle_screen.cpp` and
`battle_hud.*`, so they run in order.

## Task 1: the AI-half panel gate (#137)
- At the HUD forwarding site in `BattleScreen::handleEvent`, a left MouseDown inside either panel
  window during an AI half is consumed silently and not forwarded.
  - A new `BattleHud` predicate answers "is this point a panel window". The floating minimap wins where
    it overlaps a panel.
  - MouseMove, MouseUp, right clicks, the minimap and the button bars are unchanged.
- The mode icon's own `!aiTurn` test becomes redundant and goes.
- Pins: "AI-half gate".
- Tests:
  - during an AI half, a click on a row toggle, the mode icon or a blank panel spot changes nothing;
  - in hotseat (no AI seat) and in the human's own half of a vs-AI game, the same clicks still toggle;
  - during an AI half the minimap click still recenters and panel hover still updates.
- Ledger: fold S15-B11 (strings 31/33 to `rules/presentation.h`).

## Task 2: the charge toggle (#142)
- `BattleScreenInput` gains one bool per side: the charge row at state 2.
- `armCharge` becomes `toggleCharge`, behind the same gate:
  - row clear: arm, play the Charge voice, set the row;
  - row set: disarm silently, clear the row;
  - Rally: the row is unchanged.
- One reset helper clears the row and the armed flag together, the `0042af20` pair. It is called from:
  - `noteSelection`, the one selection funnel;
  - an executed attack (`finalizeAttack` on success, the wrappers' `00490290` / `004175e0`);
  - the formation change, Rest and Dig In applies (`0045dc00`, `0044cbf0`, `0044cda0`);
  - the half change (`finishEndTurn`).
- `clearChargeArmed` (attack attempts) keeps leaving the row alone.
- Pins: "Charge row (#142)".
- Tests:
  - the second click disarms and the third re-arms, with the voice only on arms;
  - after a reselect, an executed attack, a formation change and an end of turn, the first click arms;
  - a refused armed attack leaves the row set, so the next click disarms (the flag is already clear);
  - a routed unit's click leaves the row.

## Task 3: toggle hints (#144)
- `BattleHud` holds a per-panel hover table in the original's registration order, first match wins:
  - the seven inner stat areas, with no text yet (strings 96-102 are a follow-up issue);
  - then stat (103), portrait (104) and terrain (106).
- The hint is latched on entering an area. Gate:
  - a panel that is not the playing side's shows no hint when it is empty;
  - no hint while that panel's stat row is expanded.
- A stat-row click clears the latched hint, the `0x350` `input_ResetMsgBarText`.
- `messageText()` gives the button hint first, then the panel hint, then the map hint. The strings join
  `kHints` as verbatim literals.
- Pins: "Toggle hints (#144)".
- Tests:
  - each hint over its area on both panels;
  - none over an inner stat area;
  - none while the stat row is expanded;
  - none over the other side's empty panel;
  - a stat click clears the hint until the pointer leaves and re-enters.

## Review and audit
- One lane review, then the whole-stage audit against `00417d20`, `00478b00`, `0047b590`/`0047b510`,
  `0042af20`, `00490290`, `004869b0`, `0043d060`, `0042a150`/`0042ae30` and `0044fa80`.
