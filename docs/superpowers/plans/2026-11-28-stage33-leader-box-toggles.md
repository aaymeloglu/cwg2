# Stage 33: the leader box (#136), the expanded terrain view, and the own-hex toggle (#138)

Scope was agreed with Andy on 2026-11-28 as "do #136 and #138". The pins are in
`re/notes/unit-panel-strip.md`: "Leader box" under the Stage 32 section, and all of "Stage 33 pins".

Rulings made from the pins. Each is recorded in the PR.
- #138 shrinks to the click on the selected unit's own hex.
  - The menu ids 0x9c9a/0x9c9b live only in menus that are never loaded, so the port's menu_102 and
    its Ctrl-C binding are correct.
  - FUN_0045f350 never runs in battle.
  - There is no double-click path.
- The olive (positive) delta branch is ported and driven by a unit test, although it is unreachable
  until #54.
- The leader-box pips are out of scope; they need the roster +0xd4 counter, which gets a new issue.
- The name strip's leader slot uses the same gated record as the box. The rank and the name must agree.

There is one lane, worktree `/Users/aaymeloglu/git/cwg2-stage33`. Tasks run in order.

## Task 1: three toggles per side
- Replace the single per-side expanded flag with three per side:
  - row 0, the portrait / leader box;
  - row 1, the stat block (the existing Stage 32 flag);
  - row 2, the terrain thumbnail.
- Each row's click rect flips only its own flag, using the existing `empty || !flag` rule.
- Add a toggle-all entry point that flips all three independently. Rows don't sync.
- Pins: the "Three toggles per panel" table and "Toggle-all".

## Task 2: leader box and name strip
- Add a panel leader-record helper by factoring the record pick out of `leaderInfluenceValue`:
  - use the attached org's commander when attached and on the current side, else `bu.leaderIdx`;
  - B = clamp(raw, 1, 99) and I = clamp(leaderHealthRescale(raw, health), 1, 99).
- With row 0 on, draw in place of the portrait:
  - the leader-box plate;
  - the Infl/Org/Loyl/Hlth labels and values;
  - the deltas from the new olive and red FONTS.LBM strips (`drawPanelNumber` gains a strip-x
    parameter);
  - the rank name in the leader slot.
- The leader slot uses the helper's record in both states.
- Pins: "Leader box: FUN_0049ba10" and "Leader box: delta digit strips and the helper".
- Tests:
  - helper cases: own side vs enemy side with an attached org, and the health rescale;
  - delta placement for 1..9, >= 10 and <= -10;
  - a synthetic olive delta;
  - a render of BULL1 unit 1003's leader box checked against oracle 48: Infl 86 / Org 81 / Loyl 83 /
    Hlth 99, "Brigadier Gen".

## Task 3: expanded terrain view
- With row 2 on, draw the compact thumbnail, then three lines at x+7:
  - Height (elevGrid);
  - Cvr natural/prepared (terrainEffectSum);
  - Morale (terrainEffectSum).
- Font: a new CarveSpec for FONTS.LBM row 0x7d.
- Pass the tile and terrain-effect data into the HUD from BattleScreen. Skip the Cvr/Morale lines
  when the lookup misses.
- No oracle shot exists. Use synthetic tests and a corpus render, and write the expected values from
  the data by hand.

## Task 4: own-hex click
- In handleMapLeftClick's selected-hex case, compare the clicked hex with
  `resolvePanelUnit(currentSide)`'s hex, and on a match call toggle-all on the current side's panel.
  The other unit of a 2-stack also matches.
- No move is issued. Apply the pinned gates where the port has the state: battle phase, no attack in
  progress.
- Test: the click toggles all three rows and leaves the unit unmoved.

## Review and audit
- One lane review, then the whole-stage audit against `FUN_0049ba10`, `0044b220`/`0044b7a0`,
  `FUN_0049b420`, `FUN_0049aa30` and `004161e0`.
