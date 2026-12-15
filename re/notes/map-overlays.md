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
