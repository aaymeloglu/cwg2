# Map overlay sprites

## Transparent day and night cells (#152)

The two scheduled overlay draws leave the framebuffer unchanged. The
visible victory-point flags come from MAPBITS (map-objectives.md).

* 0044f41a..0044f437 resolves mouse01.lbm (004f2b54), loads the sheet
  through 004b3400 and stores its base at 005f3dc4.
* 00454970 starts the record count at zero. 004549d4..004549f2 registers
  record 0 at (455,136) and stores its index at 004f2c40. 00454a09..00454a27
  registers record 1 at (530,136) and stores it at 004f2c44. Each cut is
  70 by 60 with transparency enabled. 00454ae8..00454afa binds the six
  records at 005812f0 to 005f3dc4. 004b4950 fills the pointer at +0x20
  of each 0x24-byte record with base + 640 × y + x.
* 00453a98 selects record 1 for TURNTIME flag 1 and 0 otherwise, at
  y minus one. The second argument (often 0x1a) never selects a sprite.
  00451ea0 draws its grid separately. Its 005e1770 bit checks (451f0c,
  451fb0, 45204c) lead to the same two records at y. The selector reads
  [005e01b0] + 16 × turn index + 12 and selects 1 for value 3
  (451f24, 451fc8, 452064). The writer of the latter table remains
  unknown. Neither outcome affects the image.
* 004b46eb..004b4710 skips index zero on these draws. Both cuts have
  4,200 zero bytes in the bundled and CD MOUSE01.LBM. This agrees with
  the two blank slots in the round-5b memory capture (battlefield.md).
  The asset test checks the cuts with an adjacent nonempty ring as a
  control. No additional schedule reader is needed in the renderer.

## Grid and unit masks (#393)

00454a82..00454adc registers MOUSE01 records 4 and 5. The full mask
is (290,137) sized 71 by 61 with 190 nonzero pixels. The half mask is
(370,164) sized 36 by 31 with 96. Both use index 66 for every mark.

004b48d8..004b48ff writes the supplied ink on nonzero pixels. The
third argument is a color, so all four outlines share a mask at each
scale. 004b7a40 uses 0x76 for the grid, 004b9990 uses 0xfc and 0xff
for friendly units and 004b9420 uses 0xfb for the selected enemy.
The latter two routines place the mask one pixel above the tile
(4b9b95, 4b9aa1 and 4b9686, 4b95f9). The port retains its nearest
battle-palette equivalents for the three unit colors. The shipped
MAINSCRN and NMAINSCR CMAPs have green placeholders at 0xfb and 0xfc.

Use the HUD's decoded MOUSE01 and compare the recolored cells pixel
by pixel at both scales. For a missing or undersized HUD sheet use
the same mask's left edge insets, mirrored on the right with filled caps.
