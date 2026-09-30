# Command Tent caption repair

Date: 2026-09-30. Base: merged main `315718fde4803abe6529b8d95c87c36cb3740694`.
Andy approved **“Yes, small caption fix”**: restore original caption placement,
alignment, and font colors, with pixel coverage for both sides and all four
existing captions. This document records that approved design; the spec and
implementation plan must be committed before implementation.

## Confirmed defect and original behavior

`engine/src/shell/screens/command_tent_screen.cpp:147` currently calls
`parchment::drawCentered` with center x=320, y=456, and override ink 224.
`select_common.cpp:25` only centers horizontally. `font_atlas.cpp:105–124`
treats y as the glyph cell's top, not a baseline. The menu font is eight rows
high (`font_atlas.cpp:248–251`), and all four captions occupy rows 456–463.

Both `CCOMMAND.LBM` and `UCOMMAND.LBM` are 640×480. Their wooden strips are
pixel-identical: the caption panel is `(197,439,252,19)`, wood ends at row 459,
and rows 460–479 contain index-zero padding. The palette installer renders
that padding black (`render/palette.cpp:7–16`). For “return to game,” 132 of
240 ink pixels currently land on the padding. All text fits the framebuffer;
this is misplaced text crossing the panel border, not framebuffer clipping.

The original drawing chain pins the correction independently of appearance:

- `re/export/decomp/00440270_ui_RegisterUiWindows.c:333–357`: phase `0x3d2`
  creates the painted tent and its message window at `(197,439)`, size 252×19.
- `004caeb0_ui_CommandTentIdleHandler.c:118–123`: loads the side-specific art
  and saves that same panel rectangle for restoration.
- `0042acc0_input_DrawMsgBarText.c:10–15,42`: selects the tent panel and draws
  menu font `DAT_005f28d4` with color sentinel `-1` at window offset `(20,6)`.
- `00484e80_FUN_00484e80.c:12–17`: adds the window origin and dispatches that
  sentinel to preserve-ink drawing. The resulting origin is **(217,445)**,
  left aligned. `0049fa20_render_LoadFonts.c:20` pins the same menu-font carve.
- Raw `gamefiles/WIN95/Cwg2.exe` confirms the missing hover-handler shard:
  dispatch-table entry `0x4f24c8` points to `0x448e80`; hover-enter at
  `0x448f83–0x448f94` fetches the caption and calls `0x42acc0`; hover-exit
  calls panel restoration `0x42ad60` at `0x448fd1`.

The painted scene is phase `0x3d2`; phase `0x3d5` selects the separate
`cmdmap.lbm` handler. Older notes/comments conflated those phases. Correct
the bounded caption evidence without replacing the port's measured hotspots.

Index 224 is not a stable caption color: Confederate RGB `(59,59,43)` is dark
olive; Union RGB `(198,156,148)` is pale pink. The actual lowercase glyphs use
124 `(215,163,67)` and 126 `(239,207,87)`, identical in FONTS.LBM and both tent
palettes. Preserve-ink drawing retains these gold shades and original j/y
kerning. Nearest-neighbor texture scaling is already enabled; there is no
evidence of a scaling defect in this caption path.

## Approved change and boundaries

Draw the existing hovered caption with
`ctx.menuFont->drawTextPreserve(fb, 217, 445, cap)`. Cite the recovered origin
and draw path beside the local placement constants or call. Remove the
obsolete override constant and the centered-text include if unused. Keep
the full backdrop repaint, which clears prior captions. Existing null-font
handling and asset-load failure behavior continue to apply.

Behavior and test changes are limited to `command_tent_screen.cpp` and
`engine/tests/command_tent_test.cpp`; directly stale phase/hotspot-evidence
comments in `command_tent_screen.cpp` and `.h` may also be corrected, without
changing hit regions, input behavior, or APIs. Add a short correction to the Command
Tent section of `re/notes/menu.md` for its outdated phase/hover uncertainty,
using the pins above; do not broaden this into a hotspot reconstruction.
The quality ledger was read at the base commit: no open row names these
files, and no fold trigger applies. Recheck and quote any applicable row
before expanding the file scope.

A y-only adjustment leaves incorrect alignment and colors. A color-only
adjustment leaves text on the border and padding. The approved local draw
change resolves both causes using the existing font implementation.

Caption strings, hit regions, input routing, global fonts, assets, palette
policy, scaling, and modal behavior are outside this change. The separately
confirmed HQ Flee-versus-Move retreat bug remains a separate investigation
and report; it must not enter this caption patch. Do not launch the app or
send interactive input until Andy is ready.

## Regression contract

The existing eight Command Tent tests never call `enter()` or `render()`;
they cover strings, hover state, hit-testing, routes, Escape/done, and art
filenames. Add real render coverage using the actual FONTS.LBM and each
side's backdrop through normal screen `enter()` and `render()` calls.

For both sides, render an initially unhovered screen and require the exact
backdrop. Drive MouseMove through all four captions and compare framebuffer
pixels against that baseline. Require nonempty text, all changed pixels
inside the independently pinned panel, and these asset-measured results
(bounds inclusive; counts are changed pixels of each original ink index):

| Caption | Ink bounds x/y | Index 124 | Index 126 |
|---|---|---:|---:|
| return to game | 217–302 / 445–452 | 95 | 145 |
| objectives report | 217–316 / 445–452 | 116 | 172 |
| casualty report | 217–307 / 445–452 | 103 | 160 |
| weapons report | 217–306 / 445–452 | 100 | 157 |

Check installed palette RGB values for both ink indices on both sides.
Require unchanged pixels outside the expected caption bounds, including the
border and lower padding. Exercise caption-to-caption transitions in the
same framebuffer and compare with a fresh render of the destination caption
to detect residue. Move to empty space `(320,470)` and require byte-for-byte
restoration to the unhovered baseline in that same framebuffer.

Expected bounds and colors must be test-local evidence pins, not values
read from production placement constants or an expected image generated by
the production caption draw call. Demonstrate that reverting y to 456,
restoring centered alignment, and restoring override color 224 each fail
the intended regression independently. Restore every mutation afterward.

## Delivery and validation gates

Commit this spec and then the implementation plan, both faithful to Andy's
approved scope. A fresh implementer follows the approved design and plan.
Run separate spec-compliance review, then code-quality review; fix findings
and repeat the affected review before preparing the PR. Andy merges the PR.

Implementation validation uses an isolated worktree and its own build with
independently network-fetched dependencies; never copy, clone, or link
another build or `_deps`. Asset-only links to absent `iso`/`gamefiles` paths
are allowed. Set `CWG2_DATA=/Users/aaymeloglu/git/cwg2/iso`; run targeted
regressions and the full engine suite with no corpus skips. Run the project
RE gates: annotation lint, strict coverage for both function lists, and
`python3 -m unittest discover -s re/scripts -p 'test_*.py'`. Builds and suites
run in the foreground and are awaited. Preserve Andy's untracked files;
never delete files created by somebody else. No build is needed for this
spec-only commit.
