# Briefing and Objectives widgets (#269)

`004493b0` loads six MOUSE01 cuts from `004f2500` for the briefing or
`004f2578` for phase `0x3e0` (Objectives). The first four cuts match.
The last two change from Start (42 × 19) to Done (35 × 17). Both screens
use the same hit boxes. `00449500` builds these records, prepending each.

| Table | Command | Kind | x, y, width, height | First cut |
| --- | --- | --- | --- | --- |
| 004f26b8 | 1 up | 5 | 30, 29, 27, 35 | 0 |
| 004f26e0 | 2 down | 5 | 30, 373, 27, 35 | 2 |
| 004f2690 | 3 start or done | 0 | 560, 392, 42, 19 | 4 |

`00449030` passes mouse input to `00447d60`. Use the existing
`UiWidgetList` for inclusive capture, release and repeats as in Hospital
Report (Stage 50 widget pins W2–W5). Dispatch commands 1 and 2 one line
at a time within the bounds tested by `00449000` and `00449010`.
`00449340` disables arrows at those limits. A disabled arrow shows the
backdrop (`00448380`). Command 3 starts the battle or closes Objectives.
