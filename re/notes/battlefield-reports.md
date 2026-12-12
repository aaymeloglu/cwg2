# Battlefield reports at full zoom

Source is WIN95/Cwg2.exe. The recorded dyntrace fixtures cover attacks and lack
the report toggles or framebuffer. The addresses below identify the executable
branches. The disassembly resolves the variadic arguments Ghidra omitted.

## R1. Menu and keyboard

Live menu 102 (see menu.md) and accelerator 107 pair F2 to F12, unmodified
virtual keys 71 through 7b hex, with the commands below. 004d03b0 sends
them to 00456280. That routine scans a five by four matrix and 004565a0
resolves the flags. The executable data at 004f2df4..004f2e20 initializes
only Labels to 1.

| Screen row | F keys | Hex command IDs in order | Fields |
|---|---|---|---|
| Top | 2, 3, 4 | 9cdc, 9cdd, 9cde | Firepower, natural cover, full MP |
| Middle | 5, 6, 7 | 9cdf, 9ce0, 9ceb | Morale, prepared cover, current MP |
| Bottom | 8, 9, 10 | 9cea, 9ce3, 9ce4 | Terrain morale, height, hex number |
| VP | 11 | 9ce5 | Both live VP values |
| Labels | 12 | 9ce6 | Existing map labels |

A repeated command clears its own flag. Setting a numeric row clears that
row's other flags and VP. Setting VP clears all three rows and Labels.
Setting Labels clears VP. No displaced selections come back when VP is
turned off. 004563fd refreshes every check mark via 00456500. 9ce7 is
absent from the live menu and accelerator table. Display's VP locations
command uses a separate variable at 004f2e28 (00455ff0). The label pass
004b71f0 tests 004f2e20 before visiting labels.

## R2. Text and unit fields

00442890 paints the full-size VP decorations before range shading and
then calls 004b8a20 and 004b7f80. 004b9420 repaints the numbers above
unit sprites. Both use the preserve-ink menu font 005f28d4 via 004d5760,
wrap off, clip 005f2930 (004a0160 reads window 67, 00440270 and 0043cf20
give the default bounds x 3..636, y 3..364). The three rows start at
x+25, y+5/27/49 except hex numbers at x+22. The format strings at
004fcd6c, 004f2e64 and 004fcd68 are %4d, %5d and %8d respectively.

004b7f80 uses the first occupant (cell +50 hex) only, when present and
visible according to 004b79b0. Print unit fields with minimum width four.
F7 reads roster +a0 (004b7ff9), F4 reads UNITTYPE +30 via roster +60
(004b80ce..004b80db), F5 reads roster +7c (004b836e) and F2 calls
00465a20, multiplies by 0.01 (004ea6c0) and calls 00475250
(004b842c..004b8448). No scenario-level scaling applies here.

## R3. Terrain and VP

004b8a20 prints terrain fields with minimum width five. F9 and F10 read
cell +38 hex and +0 even without a selection. F6, F3 and F8 require a
selection. Use the first visible slot zero occupant or, if empty or
hidden, the selected unit. Use the displayed hex in either case.
00414c40 gives prepared cover at +28, natural cover at +2c and morale
at +38 (004b8b64, 004b8c9a and 004b8de1 are the fallback paths).

F11 draws each nonzero VP independently (004b8218, 004b8292) with
minimum width eight, at x+11 and y+27 for side 0, y+8 for side 1.
0045ae60's value mode draws 005ac610 and 005a86c0 for sides 0 and 1
and, off supply hexes, 005acc70, 005a8cc0 or 005aca30 for owners
0, 1 or neutral. 00443dd0 registers them from MAPBITS at cells
(7,0), (7,1), (5,0), (6,0), (4,0). Existing plain-mode supply and
neutral icons are tracked separately in #109.
