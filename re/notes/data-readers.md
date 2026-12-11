# Data roots and copied fields

One lane for #122 and #289. Resolve the executable and corpus paths from the same
environment value, then exercise the three copy sites with repeated and padded values.

Stage 52 text pins §1 identify the final raw value stores in SCF (00471f80,
+0x816), CMP (004a6980, +0xb0) and MPF (004a09e4, +8). Keep IniDoc's
case-insensitive key matching. SCF and CMP descriptions still append.
Data.dat uses a third representation. 0047f660 duplicates each campaign
FullDescription into the array at 0052450c and increments 00524508.
Battle entries go through 0047fcb0 case 5, with count at +12 and slots from +16.
