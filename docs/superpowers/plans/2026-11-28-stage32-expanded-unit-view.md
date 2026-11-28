# Stage 32: the expanded unit view ("Toggle Unit Data")

Scope agreed with Andy on 2026-11-28: replace the port's gold 3x2 expanded text grid with the original's
`ui_DrawUnitStatBlockExpanded` (`0049c5e0`), plus the org-name swap the same toggle drives. The pins are
in `re/notes/unit-panel-strip.md`, section "Expanded view (Stage 32 pins)".

Out of scope:
- The leader box and its toggle, row 0 ("Toggle Leader Data"): #136.
- The per-paint morale recompute: #103.
- The expanded terrain view, row 2.

There is one lane, worktree `/Users/aaymeloglu/git/cwg2-stage32`. The tasks run in order.

## Task 1: shared rest/dig-in cap helper
- Factor the cap formula `clamp(round(L[+0x6c] * ((origMen-men)*0.5+men)/men * 1.4), 1, 99)` out of
  `applyRestDigInCap` in the orders code into a reusable helper. `applyRestDigInCap` keeps its behaviour.
- Pins: "Underline" in the Stage 32 section; the existing ruling at `applyRestDigInCap`.
- Tests: the helper matches the existing cap values. Existing order tests stay green.

## Task 2: expanded stat block draw
- Load WEAP_SML.LBM (63 cells, 128x19, cell i at (128*(i/21), 19*(i%21)), colour 0 keyed), best-effort
  like the other HUD sheets.
- When a side's unit-data flag is on, draw the following and nothing from the compact strip:
  - the state-2 plate (left (0x122,0x99), right (0x91,0xd5));
  - the weapon picture: cell = WEAPON.TXT Graphic ID - 1, at (+3,+4);
  - the weapon name and the Range<=1 / Range>1 number pair;
  - the nine labels (strings 425-434, small font) and their values (panel digit font, the widths in the
    table, MP only below 20000, #Men = origMen then men);
  - the underline dashes for Org and Hlth when they equal the Task 1 cap.
- Remove the gold 3x2 grid.
- The org-name slot shows `commandStructure` while the flag is on.
- Reuse: `drawPanelNumber`, the plate blit and the small font from Stage 31; the FP estimate the compact
  view already computes.
- Tests: pure helpers for the weapon cell, the number-pair strings, and underline yes/no. A render test of
  BULL1 unit 1003, checked against `re/oracle/48-endturn-resupply-modal-and-full-panel.png` where the
  corpus matches (that unit is the oracle's unit).

## Task 3: notes
- Correct `re/notes/battlefield.md`'s earlier expanded-view table:
  - #Men is origMen and men, not effective strength;
  - Qual is stat10 and Exp is stat11;
  - point to the Stage 32 section.

## Review and audit
- One lane review covering fidelity and quality, then the whole-stage audit against `0049c5e0` and
  `FUN_0049aa30`.
