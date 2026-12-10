# Stage 53 lane move pins (#262, #260)

Sources: Ghidra decompilations under `re/export/decomp/` (root checkout) and raw disassembly with
`re/export/stage15-evidence/disasm.py` against `gamefiles/WIN95/Cwg2.exe`.

## §1 #262: the executor's voice and its stop

- **V1. The play.** `0045c1e0` 45c3d4..45c3fb, inside the path-has-steps arm (n >= 2, 45c37f) and after
  `*param_6 = 1`: `004b79b0(unit)`; when nonzero, `push 0` (45c3e8, the loop count), `push 2` if
  `[esp+0x638]` (param_4, fleeing_unit) else `push 0` (45c3ea..45c3f0), `push ebx` (the unit), `call 004aeff0`
  (audio_PlayUnitSfx), then `004afef0` (audio_MusicIdlePump). It runs once, before the step loop.
- **V2. Loop count 0.** `004aeff0(unit, action, loop)` finds the first SOUNDFX row for (type or 9999, formation
  or 9, action) and calls `004af510(row, loop)`, which ends any slot already playing that row (`004af5f0`),
  loads it and calls `AIL_set_sample_loop_count(slot, loop)`. That 0 means "loop until the sample is ended" comes from
  the Miles API contract, not from Cwg2.exe's bytes. Every other `004aeff0` caller passes 1 (av.md caller census), and `004af7c0` sets the count to
  1 before `AIL_end_sample`. So the Movement or Rout voice repeats for as long as the walk lasts. The
  movement clips are short (Inf_Mv_N 0.59 s, HQ_Mv 1.06 s, Cav_Mv_R 1.2 s, Art_Mv_H 1.38 s).
- **V3. The stop, `004af080(unit, action)`.** It runs the same row scan as `004aeff0` and calls
  `004af5f0(row)`. That function ends every one of the 4 slots whose row id matches (`AIL_end_sample`, in-use
  flag cleared). The action is `fleeing ? 2 : 0`, the play's action, so the stop ends the voice V1 started
  (`45cb64..45cb75`, and `45c9df..45c9ed` with `esi = 7` preloaded).
- **V4. Where it stops.**
  - 45cb64: the join of every exit through the tail: after the step loop and `4b0850(unit, 0)` (45ca90),
    and also the no-path arm (45c3c1 `jmp 45cb64`), where nothing was playing.
  - 45c9ed: inside the board-exit test at the step whose hex is the destination (`iVar4 == local_5ec`).
    It runs after that step's `0045cdd0` and before modal 0x76 (45ca4f, human seat, param_4 == 0).
  - The Yes answer returns at 45cb26 without reaching 45cb64; the voice has already stopped.
- **V5. No voice after the board-exit modal.** On No (45ca62) the loop runs to its end. At 45ca90 it calls
  `4b0850(unit, 0)`, which is `audio_PlayUnitSelectVoice`'s second-argument-0 branch:
  `audio_StopLoopingSfx(0x3e9.., 1)` on the dead id family (av.md), so it does nothing. Then 45cb64 stops the
  already-stopped voice. No live sound follows the modal on either answer. This corrects Stage 38's reading
  (held voice, replayed on No, "4b0850 the movement voice").
- **V6. Steps and their time.** In the step loop (45c42f..45ca8a), `0045cdd0` moves the unit one hex per
  stepped path entry (45c6e6 / 45c884), only on a cost != 0 step, so the voice lasts as long as the stepped
  hexes take to walk. `0045cdd0` -> `0045d0c0` -> `render_RedrawDispatch` (004c4d00) slides the figure:
  `004c5ce0` puts a point every 4 px along the longer axis between the two hex origins, which gives
  (d + 7) >> 2 points for a pixel distance d. That is 15 for a column step (53 px) and 16 for a row step
  (60 px) at full zoom. The loop draws every (2 x [0x5f3e06] + 1)th point and calls
  `util_DelayMs([0x5f3df3])` after each one. [0x5f3df3] is the Options and Game Speed move-speed slider,
  0..150 ms (ui.md; the port's `Prefs::moveSpeed`, default 0, not wired into the walk). [0x5f3e06] was not
  read. If it is 0, one hex takes 15-16 frames x the slider's ms plus drawing: drawing time alone at 0
  (fastest), about 2.3 s at 150. The port's fixed kMoveStepSeconds (0.075 s, owner-tuned) matches a slider
  value of about 5 ms.

## §2 #260: the per-step centre

- **C1.** Both arms of the step (MP reaches 0: 45c68b..45c6c7; MP left: 45c829..45c865) read
  `00451d30(D) == 0` (render_IsHexInViewport on the step's hex D, `[esp+0x630]`, stored at 45c455) and
  `004b79b0(unit) != 0`. When both hold they set `[0x5f4e98] = 1`, call `004b7660(D, -1)` and reset
  `[0x5f4e98] = 0`. Then comes `0045cdd0`. No compare of param_5 (`[esp+0x63c]`) or param_4 sits between.
- **C2.** The centre runs only for a cost != 0 step: a zero step goes 45c5ab -> 45c5af -> 45c975, and the
  flight's MP stop (45c5ef `js 45cac7`) leaves the loop before it. So the hexes centred on are the hexes stepped
  into.
- **C3.** `0044d710` (the found branch's retreat move, `0045c1e0(unit, hex, 0, 1, 1)` at 44d785) does no centring
  of its own before the walk, unlike `00497760`'s `004b7660(-1, unit)` (497d3d).
- **C4.** The answer to the #260 comment: the centring is gated by `004b79b0` for param_5 = 1 exactly as for
  any move, the fog test. Under the port's approved all-visible model that test is always true
  (orders.md, the `4b79b0` row), so a retreat move follows the unit.

## §3 Port choices (coordinator rulings: loop plus stop; the snapped-walk bound; the flight's per-step camera)

- (Stage 53 audit) Snapped walks of one batch start in the same frame, so `playLooped`'s stop-first ends an
  earlier same-file walk voice: a routed defender's retreat voice is replaced by its flight's (heard for the
  flight's steps only), and a sweep's same-type flights leave only the last bound. The original's walks are
  sequential (each stopped at `45cb64`). Removed by animating the walks (#296).

- The M order's voice loops (`SfxPlayer::playLooped`). `BattleScreen::endMoveAnimation` ends it at the
  animation's end, at Undo, at the board exit's Yes and at re-entry. A new move's `finishMove` ends a walk
  still in flight. A screen destroyed mid-walk relies on the bound at path x kMoveStepSeconds.
- Retreat moves and flights are snapped. Their Rout voice loops for stepped hexes x kMoveStepSeconds: the
  port's own step time standing in for the animated walk (V6; the slider is #296).
- A walk of no stepped hex presents only the stop (45cb64 runs on every exit): no voice starts.
- `RetreatMove::hexes` and `RoutFlight::hexes` carry the stepped hexes. Both walks re-centre per stepped hex
  (C1 has no fleeing gate), so Stage 44's end-hex-only flight bound is gone; the voice bound is
  hexes.size().
- Port bound: an approach move's walk is animated after its attack has resolved, so its voice overlaps the
  attack's sounds. In the original, 45cb64 ends the walk's voice before the 'A' runs.
- Port bound: slots are keyed by filename rather than row id, so `stop` also ends a voice from another row
  that shares the file.
