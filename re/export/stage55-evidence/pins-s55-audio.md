# Stage 55 lane audio pins (#298, #300)

Sources: Ghidra decompilations under `re/export/decomp/` (root checkout) and raw disassembly with
`re/export/stage15-evidence/disasm.py` against `gamefiles/WIN95/Cwg2.exe`.

## §1 #298: a start ends the same row first

- **S1.** `004af510` (audio_StartSample): after the gates (`[0x4fbb10]` sound on, `[0x5f3e03]` sfx on,
  0 <= row <= `[0x516cb0]`, 4af510..4af53e) it pushes the row and calls `004af5f0` (4af544..4af545) before
  `audio_LoadWavIntoSlot` and the AIL start calls. `004af5f0` ends every slot whose row id matches
  (AIL_end_sample, in-use flag cleared). So every start, one-shot (loop 1) or looped (loop 0), first ends the
  copies of that row already playing.
- **S2. Port bound.** The port keys voices by filename, not by row id. 21 filenames are shared by more than one
  SOUNDFX.TXT row (e.g. `Art_Rs.wav` 8 rows, `HQ_Mv.wav` 4, `Bot_At.wav` 3). Two such rows started back to back
  overlap in the original and cut each other in the port.
- **S3.** The stop runs before the load, so in the original a start whose load fails still ends the earlier
  copy. In the port a voice of a name exists only after a successful load of that name, so the port runs the
  stop after its load, at the slot step (`SfxPlayer::start`), with the same result.

## §2 #300: the clips stop every sound; the walks come first

- **V1. Order inside the wrappers.** In all four live wrappers the defenders' retreats
  (`combat_DrlResolveRetreatOrDestroy` `00498be0` -> `0044d710` -> `0045c1e0`) and flights
  (`combat_DrlExecuteRetreatOrSurrender` `00497760`) run before the tail's `video_PlayQueuedClips` (`00404260`):
  decomp lines `0048aba0` 308/310 then 341 (and 662/664 then 695), `0048c510` 309/311 then 342 (669/671, 705),
  `0048dee0` 177/179 then 187, `0048e740` 377/380 then 440. The Attack voice
  (`audio_PlayUnitSfx(attacker, 3, 1)`) comes first in `0048aba0` / `0048c510` / `0048dee0`; `0048e740` has
  none (av.md). None of the four calls `00483e50` or `004b55a0` itself between the voice and `00404260`; the
  nested callees other than `00498be0` / `00497760` were not walked. Each walk's looped Rout voice starts at 45c3f3 and ends at 45cb64 (pins-s53-move.md V1-V4),
  so it is over before the clip queue runs.
- **V2. Video-mode entry ends every sample.** `00404260` returns at once (queue cleared) when
  `g_VideoClipsEnabled` is off or video is force-disabled; otherwise it calls `video_EnterVideoMode(1)`
  before it tests `g_QueuedClipCount` (so with clips on and an empty queue it still stops every sample, and
  never calls `video_ExitVideoMode`; port bound: the port stops only when a clip will play)
  (`00403aa0`), which on success ends with `call 004b0d30` (audio_PauseMusic, 403d32) then `call 004af7b0`
  (audio_StopSfxAll, 403d37). `004af7b0` tail-jumps to `004af630` (audio_StopAllSamples) when sound is on,
  which ends all 4 slots (AIL_end_sample, in-use cleared). `video_ExitVideoMode` (`004040f0`) calls only
  `audio_ResumeMusic`; no sample is restarted.
- **V3. Consequence for the Attack voice.** With clips on it sounds from the attack until the clip queue
  starts, and is then cut. When no unit walks, nothing found blocks in between (V1); the original
  spends only EnterVideoMode's setup time there (copying and greyscaling the frame, loading vidfram1.lbm,
  creating the window). With clips off nothing stops it.
- **V4. Not in scope, found here.** `00498be0` shows its notice (`00483e50(0x66, 3, 0, ...)`, the strings at
  0x5e0b20 / 0x5e0b1c, and the destroyed/surrendered 0x5e0b30 / 0x5e0b28) before the retreat walk
  (`0044d710`) and before the wrapper's clips; `00497760`'s notices (`00483e50` at its board-exit, no-path and flight arms) likewise run inside the wrapper, before `00404260`.
  The port shows those notices after the clips. Reported for filing.

## §3 Port choices

- #298: `SfxPlayer::start` (the slot step shared by `play`, `playLooped` and the test seam) calls `stop(name)`
  first; `playLooped`'s own stop is folded into it.
- #300: `SfxPlayer::stopAll` ports `004af7b0`. `BattleScreen::playCombatClips`, when at least one clip will
  play, first holds for the longest snapped walk's bound (steps x kMoveStepSeconds) while pumping audio
  (`AppContext::holdAudio`, bound in main.cpp), then calls `stopAll`, then plays the clips. The walks are
  snapped and start in one frame (#296), so the longest bound, not the sum, is the hold. The frame on screen
  during the hold is the last one drawn.
