# Phase titles (#213, #222)

One shell lane. Give SDL the current screen title after phase changes and test
both human seats, computer turns, overlays and the Armory purchase path.

0041a570 maps cache slots 0x179, 0x197 and 0x1fd to strings 376, 416 and 679.
004c4860 uses 376 in ordinary screens, the tent (0x3d2), end report (0x3d7)
and autoplay. Local game types pass 00486e00. Human battle phases including
the briefing (0x3e0) and casualty report (0x3dc) use 416 with 004704a0's
date, TURNTIME, the current player's supply (4c4a38/4c4a70) and morale
(004ec19c/004ec1a0). The countdown field is empty with the timer off (#263).
Armory (0x3da, 4c4abc) uses the campaign name at 00517b34 or standalone
scenario name at 004eb96c and the same 007d0fa8 balance as the purchase.
