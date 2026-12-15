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
