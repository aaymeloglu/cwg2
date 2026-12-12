# Battlefield zoom (#275)

## Z1. Controls and centre

Menu command 9cc4 and accelerator Z (menu.md, menu 102, table 107)
go through 004d03b0. With a scenario loaded, toggle g_ZoomHalfFlag and
its check and redraw. 004c3ca0 zone 37f does the same, preceded by
00485090's sound and pressed cut (004c3eaa..004c3ed0, turn-display.md).
The local-play branch does not check autoplay or require a selection.

004bab60 takes the old scroll plus half the integer spans. 004babd0
subtracts half the new spans. 004baac0 then limits the resulting
scroll to map dimensions minus spans, less another two rows at half
zoom. The half spans are 24 by 12 (00454970), versus 13 by 7 at full
zoom. The half-zoom edge scroll in 00484350 can go one row further.
004b7660 centres on units, and like the overview click 00432230 uses
00432290 to leave one extra column and row at half zoom. 00432050
frames the active span in the overview. Tiny maps stay clamped to zero.

## Z2. Geometry

Half-map coordinates at +6c/+70 in 00412c10 are 27*column - 6,
30*row + (even column ? 2 : -13). 00443610/004845f0 subtract the
scroll using strides 27 and 30 less the (3,3) inset from 0043cf20.
00443660 then subtracts (3,5), giving screen coordinates
(27*relativeColumn - 6, 30*relativeRow - 15*(column&1)).
004748d0 dispatches to 00474b60. It uses the stored coordinates
before that last subtraction, strict slack of 8 near and 5 far,
and three row-major candidates followed by the same virtual strips.
00417a50 resolves ties to the last and subtracts four from the
half-cell centre y. Full zoom keeps the port's existing geometry.

## Z3. Art and labels

00442890 dispatches to 00442ec0. 00441cc0 loads HALF1..18 and
NHALF1..18. Modifier sheets HALFMOD/NHALFMOD and unit sheets S1..4
and N1..4 use the same cell indices (unitgfx.md). 00443dd0 registers
HALFBITS/NHALFBIT. Cells are 35 by 30. See 004d9180 for sprites,
0045b110 for VP backgrounds. The 00454970 half outline is **36 by 31**
(the earlier battlefield.md dimensions were transposed). The round-5
oracle hex_outline_halfzoom.png yields the exact 31 left insets. The
right side mirrors them and the caps are filled. 004b9990 draws at y-1.

004b72f0 draws labels at (+3,+6) with 005e0aa0, carved from FONTS
at (0,430), extended (28,440), cells 7 by 10, leading 10 (0049fa20).
004b9420 repeats the half report draws after units. 004b84d0 uses
x+11 for movement, +9 for morale and firepower, y-1/+13 by row.
VP fields use x+1, y+9/-1. 004b8f20 places terrain reports at
x+12, y-1/+13/+20, except terrain morale at x+15, hex ID at +8.
Widths are four, except terrain morale three and VP eight (format
strings 004fcd6c, 004f2e80, 004fcd68).
