# Map objectives (#109)

## Owner flags

The full and half map painters (00442890 and 00442ec0) call 0045ae60
and 0045b110 after terrain modifiers, before grid and range shading
(004b7a40). With 004f2e1c clear, either nonzero live VP entry enables a
flag unless either supply entry is set. The owner selects the following
MAPBITS cells, registered by 00443dd0 at 70 by 60 or 35 by 30.

| Owner | Full push and record | Half push and record | Registration sites | Cell |
|---|---|---|---|---|
| 0 | 45b0a4 5acee0 | 45b354 58f160 | 4451ea 44525b | 5,1 |
| 1 | 45b0c8 58f190 | 45b378 5ac910 | 445108 445179 | 6,1 |
| 2 (neutral) | 45b0ec 5a8bb0 | 45b39c 5a8be0 | 445026 445097 | 4,1 |

Use MapBitsSet's existing period and zoom selection and the same owner
columns as F11 (row zero, battlefield-reports.md R3).

## Supply and F11

0045ae60 and 0045b110 read both field 18 entries independently. They
paint side 0 then side 1, including on zero-value hexes. The ground
cuts (45aee9 45af39, half 45b199 45b1e9) are columns 0 and 1 of row 6
(444bb6..444d09). The water cuts (45aed8 45af32, half 45b188 45b1e2)
are columns 5 and 6 of that row (443ebd..444028).

0045acf0 uses the same coast test as class 11 in 00415680 after its
range check. Reuse coastLadderAdmits without testing movement cost.

* 45ad20 accepts 1111111 even under a terrain modifier.
* 45ad34..45adcf count water digits around the centre and check
  adjacent pairs matching the centre, including the wrap.
* 45add5..45adf2 reject a positive TMD column 1. A land centre
  with fewer than five water digits and no pair also fails (45adf3).
  A water centre with three or more water digits, or two without a
  pair, passes (45ae0d..45ae42). Otherwise require four (45ae48).

The value branch (45af5e, half 45b20e) still paints column 7 over supply
for each nonzero VP (45af93 45afb8, half 45b243 45b268). Supply suppresses
the owner marker in this mode too (45afd2..45b043, half 45b282..45b2f3).
