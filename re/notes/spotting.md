# Limited visibility and spotting

The recorded replay exercises Full Visibility. For the other setting, these
are the live executable's paths in the local Ghidra export.

* **V1 — options.** 004d3700 maps Full Visibility (control 0x4d9) to
  [005f3dfb] == 0. It disables and unchecks Line of Sight (0x4da) in
  that case. 004d3150 enables it when Full Visibility is cleared and
  unchecks and disables it when restored. Line of Sight [005f3dfa] and
  Line of Fire [005f3df9] are independent. 00408fd0 and 0040a990 save
  and restore both visibility choices.
* **V2 — sweep.** 004bf710 calls 004342e0 at the half boundary and after
  arrivals and reset. It calls 00434300 for sides 0 and 1. Full Visibility
  sets every +0xf4. Otherwise each side first clears the opposing marks.
  Each placed (+0x98 < 1) observer marks placed enemies in inclusive
  00434080 hex distance up to UNITTYPE +0x54 (Spot Range), halved with
  integer division for outcome 2. If Line of Sight is enabled 00433350
  must also pass. The side controlled by the computer during autoplay
  instead marks every human unit. The human view stays on the human side
  during that half. 004b79b0 accepts full visibility, a mark, or a unit
  belonging to the viewing side. In hotseat the viewer is the current side.
* **V3 — walk.** 0045cdd0 calls 00434610 on the mover at the old and new
  hexes (45cee4 and 45cf43 return addresses). It recomputes just that
  mover's mark from opposing observers unless g_MoraleCheckResult is set.
  00434500 (return 45cf56) then marks previously unspotted opponents
  in the mover's range. Earlier sightings persist until a sweep. The
  first such discovery on a legal resting hex (004dca30, flag 0,
  return 45cf7a) submits N and sets [004f40ec]. At 0045c1e0 the loop
  reads this after 45c6e6 or 45c884 and stops before another step. The
  N invalidates Undo. A fleeing unit in 00498be0 has the morale result
  set, so its own existing mark survives that movement.
* **V4 — interaction.** 0045d950 and 0045d860 test the first occupant
  with 004b79b0 before treating an enemy as occupied or projecting a
  zone. 0045e900 still counts both occupants in a stack. 00417010 gates
  selection on visibility. 004161e0 at 4168cc..416b7a tries movement
  on an unseen enemy just as on empty ground. 00490430 asks 0x77
  on either when aiming indirectly. 0048e740 uses the final defender's
  mark for its multiplier (combat.md, 48eb98..48ebed).
* **V5 — presentation.** 004d9180, 00432570, 0049afd0, 004b7660 and
  0044d4e0 gate sprites, overview dots, panels and camera with 004b79b0.
  0045c1e0 tests it before the walk voice (45c3e0..45c3f3) and before
  the camera follows each step. 0044cbf0, 0044cda0 and 0044cee0 also
  test it on the order presentation paths.

## Port bounds

Visibility gates units, including animated units. Terrain stays visible
(00451b50 is a viewport check). Sightings and visibility settings travel
as optional fields in native saves. Older saves retain Full Visibility.
The flood can reach an unknown opponent, but a malformed zero sight
range must never place units from both sides in one stack. Execution
backs up to the last legal resting hex, or refuses if none exists.
Flight also keeps its existing physical occupancy check.
An attack may target an unseen enemy, human or computer, as in the original
(#462): none of the 71 004b79b0 call sites lies in 00416c10, 00490430,
00491260, 0048e740 or 00463840, and 00490430 reads the target's +0xf4 only
in its indirect block (490689, 4906f0). A human reaches such a target only
through 004161e0's 416b7a fall-through (orders.md "Unspotted kind 2").
