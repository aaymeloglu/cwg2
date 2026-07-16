# Audio, video & input lane — structure and entry points

Maps `Cwg2.exe`'s three thin platform-facing layers: the Miles Sound System
(MSS/`AIL_*`) wrapper stack in Sound.c, the Smacker (`Smack*`) video player in
Dg_smack.c, and mouse/keyboard routing (CSPMOUS1.C / MOUSEMSG.C / mainclik.c /
unitsel.c). The wrappers are API-thin — evidence is the import call itself —
plus a one-level game-facing layer (event id → WAV, combat result → SMK clip,
click → command record).

Addresses/paraphrase only; no decompiled bodies. Rows in
`functions.d/av.tsv` (168 functions: 42 audio, 13 video, 113 input; 112
named), `globals.d/av.tsv` (27), plate comments in `comments.d/av.tsv`.

## Module spans (worklist from clusters.md, corrected)

| module | span claimed | funcs | notes |
|---|---|---|---|
| Sound.c (`audio`) | `004af080`–`004b0d80` | 40 | starts *earlier* than the clusters.md seed `004af1a0` — `004af080`/`004af110` use the Sound.c slot tables; span *ends* at `004b0d80`, the tail of the old span estimate (`004b0da0`–`004b1080`, 5 fns) is leader/corps logic (Dg_corp.c-ish), left unclaimed (resolved in Task 21 — tagged ui; see sweep.tsv) |
| database.c tail (`audio`) | `004aec30`,`004aee00` | 2 | the music/sound descriptor-table loaders live in database.c but are audio-subsystem by function |
| Dg_smack.c (`video`) | `00403650`–`00404670` | 12 | `004046d0` (end of the old span estimate) is an org-data save writer (caller PROCMAIN `004d03b0`), not video — left unclaimed (resolved in Task 21 — tagged save, scenario-set manifest writer; see sweep.tsv) |
| endgame trigger (`video`) | `00458ec0` | 1 | out-of-span; plays winc/losec/winu/loseu.smk |
| MOUSEMSG.C (`input`) | `0042a150`–`0042af60` | 8 | `0042af70`–`0042b230` (7 fns) are turn-advance sequencing (one calls `ai_SetupTurnOrders`) — phase/state territory, left unclaimed (resolved in Task 21 — tagged state; see sweep.tsv) |
| mainclik.c (`input`) | `004161e0`–`00417d20` | 10 | full span |
| unitsel.c (`input`) | `0044a790`–`0044e000` | 66 | full span; 12 named (command-queue core + selection), 54 span tags |
| CSPMOUS1.C (`input`) | `0044e3d0`–`0044fa80` | 26 | span *ends* at `0044fa80`: `0044fb00`–`00451d30` (13 unclaimed fns + render's `0044fc60`) paint the overview window `005e0690` for `ui_OverviewWndProc` (`00419110`) — ui/render territory, left unclaimed |
| edge scroll (`input`) | `004d2eb0` | 1 | PROCMAIN region; `main_IdleTick` branch per state.md |
| key scroll (`input`) | `00484660`,`00484350` | 2 | SUPPORT.C region; WM_KEYDOWN scancode→dir mapper + map-scroll executor (review fix) |

Net vs. clusters.md expectations: input 113 (est. ~130 — the CSPMOUS1 tail and
MOUSEMSG turn-advance group were mis-estimated into this lane), audio 42
(est. ~42), video 13 (est. ~13).

## Audio (Sound.c, MSS via Mss32.dll `_AIL_*`)

Three playback channels:

1. **Cached SFX** — 4 `g_SampleSlots` (`00516c40`) sample handles.
   `audio_PlaySfx` (`004af790`, 28 callers) → `audio_StartSample` (`004af510`)
   → `audio_LoadWavIntoSlot` (`004af660`, resolves the wav via
   `loader_ResolveDataFile` type 6) → `audio_ReadFileViaAil` (`004af930`).
   Unit-keyed front-end: `audio_PlayUnitSfx` (`004aeff0`) matches unit
   weapon/type fields against `g_SoundDescTable` (`00516c30`, loaded by
   `audio_LoadSoundTable 004aee00` from a spreadsheet data file).
2. **Streamed speech/event WAVs** — `audio_PlayEventWav` (`004afb20`):
   event id → filename (intro/camp1/camp2/eog/casrpt/cmdtent/night1/night2/
   scrl1a–scrl5h/objectiv.wav, strings `004fbcf8`–`004fbdcc`), double
   16000-byte buffers, pumped by `SetTimer(0,100ms,LAB_004afa90)` →
   `audio_StreamService` (`004afa10`). `audio_SpeechCommand` (`004b09c0`) is
   the control façade (play/replay/stop/mute).
3. **Streamed music** — `audio_PlayMusicId` (`004aff50`) picks from
   `g_MusicDescTable` (`00516d3c`, loaded by `audio_LoadMusicTable 004aec30`),
   round-robins multi-tune entries, streams via `audio_PlayMusicFile`
   (`004b0060`, same timer pump). `audio_MusicIdlePump` (`004afef0`, ~40 idle
   /wait-loop callers) restarts music when the stream channel goes idle.
   `audio_PauseMusic`/`audio_ResumeMusic` (`004b0d30`/`004b0d80`) bracket
   video playback.

Init: INITEXIT.C `0041a250` → `audio_InitSoundState` (`004af110`) →
`audio_InitDigitalAudio` (`004af220`, asserts "midi init" happened first —
flag `004fbadc`) → `audio_MssStartup` (`004af260`): `AIL_startup`, wave device
at 44100→22050→11025 Hz (`audio_OpenWaveDevice 004af410`), and
`_SmackSoundUseMSS(g_MssDigDriver)` wiring Smacker audio through MSS.
Shutdown: `audio_Shutdown` (`004af1a0`) ← SUPPORT.C `004854d0`.

**Sequence (MIDI) is vestigial-looking**: `audio_StopSequence`/
`audio_ResumeSequence` (`004afed0`/`004afee0`, handle `004fbae8`) are the only
`AIL_*sequence*` users; callers `00458530`/`004587d0` (Modem03 region). No
sequence-load call surfaced — open question whether MIDI music ever plays.

### SOUNDFX.TXT semantics and the sound-id space (Stage 7 Task 5)

`audio_LoadSoundTable` (`004aee00`) does **not** go through the generic
`loader_ReadSpreadTables`/`SpreadTable` machinery — it's its own
fopen/fgets/`_strtok` parser. Confirmed file identity: `loader_ReadSpreadTables`
(`004a0de0`) resolves `SOUNDFX.TXT` and passes the handle straight into this
function. A physical line counts as data iff `atoi(line)` is in `(0,10000)`
— this is what lets the parser skip SOUNDFX.TXT's own human-readable legend
(17 `"Name = id"` rows documenting the unit-type/formation/action code
spaces, e.g. `Infantry = 1001`, `Movement=0`) and `;`-comment rows, while
picking up the real tab-delimited data rows underneath. Corpus-verified
against the shipped `iso/CWG2DATA/SPREAD/SOUNDFX.TXT`: 138 physical lines,
**111 qualify** as data — `g_SoundDescRowCount` (`00516cb0`) == 111 at
runtime, always (single writer, this function).

**Record layout** (`g_SoundDescTable` `00516c30`, 0x1c/28-byte stride, one
row per qualifying line, in file order):

| offset | field | values |
|---|---|---|
| `+0x0` | UnitTypeID match | UNITTYPE.TXT id space (1001–1012, 2001–2004), or wildcard `9999` |
| `+0x4` | Formation match | 0 (movement/mounted) / 1 (combat/dismounted), or wildcard `9` — **the same field** `state_ApplyFormationChange` (`0045dc00`) writes at `unit.unk_0x9c+0x14` (orders.md §3b, unitgfx.md — independently confirmed elsewhere in the corpus) |
| `+0x8` | Action code | `0`=Movement, `1`=FormationChange, `2`=Rout, `3`=Attack, `4`=Charge, `5`=Digin, `6`=Rest, `7`=ArtyShellImpact, `8`=misc/system-sound bucket (used only by rows keyed `UnitTypeID=888`, see below) |
| `+0xc` | filename | copied **verbatim** from the row's 4th token, e.g. `Inf_Mv_N.wav` — no id→filename arithmetic, the token *is* the filename, resolved via `loader_ResolveDataFile(...,6)` into `SOUND/` |

Any 5th+ token (a quoted human-readable description, e.g. `"Infantry,
movement mode"`) is tokenized but never stored.

**`audio_PlayUnitSfx`** (`004aeff0`, confidence upgraded probable→confirmed)
linear-scans all 111 rows: match iff `(row.UnitTypeID==unit.typeId-ish field
OR ==9999) AND (row.Formation==unit's live formation bit OR ==9) AND
(row.Action==param_2 exactly)`; first match wins. **The id passed downstream
is the matching ROW INDEX**, not any table field — `audio_LoadWavIntoSlot`
indexes `g_SoundDescTable+0xc+id*0x1c` positionally to fetch that row's own
filename. (Correction: earlier passes of this doc labeled the two match
fields "weapon/type" — SOUNDFX.TXT's own legend and data prove they are
UnitTypeID and Formation, not weapon.)

**Central finding — the six class-keyed "voice acknowledgment" helpers are
dead code in the shipped retail build.** `audio_StartSample` (`004af510`)
guards every call with `0 <= id <= g_SoundDescRowCount`, raw-disasm-verified
at `004af538`: `cmp edi,[0x516cb0]; jg <bail>`. This is a **row-index bounds
check** (max 111), not a generic id-validity check. `FUN_00486870` maps unit
class (`unitClass + mountedFlag*4`, values 0–6) to a per-class id in each of
six helpers, and every id in that whole family — `0x3e9`–`0x41f`
(1001–1055) — is provably `>111`. So every `audio_PlaySfx`/`audio_StartSample`
call from these six functions is silently rejected before it ever touches a
sample slot:

| base fn | id range | intended action (from call-site context) | caller |
|---|---|---|---|
| `audio_PlayUnitSelectVoice` (`004b0850`) | `0x3e9`–`0x3f3` (2 switches: not-dug-in by mounted-adjusted class, dug-in by raw class) | unit selection ack | PC_MAINW `00460550`, PLAYMODE `004b6cd0`/`004b6f00`, drlmove `0045c1e0` |
| `audio_PlayUnitMoveVoice` (`004b0320`) | `0x3fb`–`0x400` | move order ack | drlmove `0045dc00`, button-bar `004beec0` |
| `audio_PlayUnitVoice3f4` (`004b0770`) | `0x3f4`–`0x3fa` | Dig-in ("Dig in Unit (%d)") | button-bar `004bf2a0`, `param_2!=0x80` leg |
| `audio_PlayUnitVoice401` (`004b0400`) | `0x401`–`0x407` | Rest ("Rest Unit (%d)") | button-bar `004bf2a0`, `param_2==0x80` leg |
| `audio_PlayUnitVoice408` (`004b04e0`) | `0x408`–`0x40e` | unit-box click ack, not-dug-in leg | PC_UNIT1 `0047b6f0` |
| `audio_PlayUnitVoice40f` (`004b05c0`) | `0x40f`–`0x415` | unit-box click ack, dug-in leg (pairs with 408) | PC_UNIT1 `0047b6f0` |
| `audio_PlayCombatVoice` (`004b06a0`) | `0x41c`–`0x41f` | combat ack, keyed on raw `unitClass` (`FUN_00486870`'s adjusted return is called but discarded — only its bounds-assert side effect is used) | Combat.c `00421200` — **itself the dead Combat.c engine** (combat.md's Dyntrace 2026-07-11 verdict), so doubly dead |

Note SOUNDFX.TXT's own Action legend has **no "select" code at all** (0–8
covers Movement…ArtyShellImpact/misc) — selection acknowledgment was never
wired into the live SOUNDFX-driven system even in design intent.

**The genuinely live substitutes**, which is what Stage 7 Task 6 should
actually port:
- **Combat voice**: the live attack wrappers (`0048aba0`/`0048c510`/`0048dee0`)
  call `audio_PlayUnitSfx(g_AttackingUnitNum, 3, 1)` directly (Action 3,
  Attack) — this is real, in-range, and works.
- **Move/charge/digin/rest/rout/formation-change**: the same
  `audio_PlayUnitSfx(unit, actionCode, loop)` front-end, keyed on SOUNDFX.TXT's
  real Action codes. No move-voice call site was found this pass (the dead
  `audio_PlayUnitMoveVoice` appears to be the *only* attempt at a move bark);
  worth a targeted search in Task 6 before assuming silence is correct.
- **"No, sir" rejection**: **also a dead-vs-live split**. The reject-bark
  constant `0x41b` (1051) is passed via `audio_PlaySfx(0x41b,1)` from ~34
  call sites across 11 non-audio files (every "can't do that" rejection in
  unit-action/move/formation/rest/dig-in/message-box flows) — also dead
  (`0x41b > 111`). The **actually-audible** reject/feedback sound is a
  separate, older direct-row-index mechanism: `audio_PlaySfx(4,1)` (row 4 =
  `No_sir.wav`; callers: `FUN_00490330`'s "not autoplay" gate, and
  `ui_WeaponsWndProc`'s weapon-reassignment-rejected cases) and
  `audio_PlaySfx(3,1)` (row 3 = `Butpress.wav`, button-click feedback, ~9
  call sites incl. `ui_GeneralsWndProc`). Stage 6's "deferred for lack of a
  sample id" note is resolved: the sample exists and plays, just not from
  the order-rejection call sites that look like the obvious source.

**Combat-sound timing** (gameplay.md §2's "sound first" pin, confirmed):
in `FUN_0048aba0` the sequence is `combat_DrlDoCombatRule(1,...)` →
`FUN_00490290()` → `audio_PlayUnitSfx(g_AttackingUnitNum,3,1)` →
`combat_DrlDoCombatRule(2,...)` → casualty/firepower loops → the first
`video_QueueCombatClip(...)` call. Sound genuinely fires before any combat
math or clip selection runs, at every one of the three structurally-identical
live wrapper functions (`0048aba0`/`0048c510`/`0048dee0`; `0048e740` queues
clips but has no `audio_PlayUnitSfx` call in this pass's read — worth a
second look in Task 6).

## Video (Dg_smack.c, Smackw32.dll `Smack*`)

```
intro:    main_RunIntro (004311d0, skeleton)  intro1.smk / intro2.smk (004f10ec)
endgame:  00458d30 → video_PlayEndgameSmk (00458ec0)  winc/losec/winu/loseu.smk
              both → video_PlaySmkByName (00404670)
combat:   drlcmbt/combatrl resolution (0048aba0 0048c510 0048dee0 0048e740
          00497760 00498990 00498be0) → video_QueueCombatClip (00403650)
          then Combat.c 00421200 / drlcmbt → video_PlayQueuedClips (00404260)
              all → video_EnterVideoMode (00403aa0)   hide windows, save palette,
                                                      audio_PauseMusic
                    video_PlaySmkFile   (00403d50)    SmackOpen + own PeekMessage
                                                      pump → video_ServiceSmackFrame
                                                      (00403a80, SmackWait-gated) →
                                                      video_RenderSmackFrame (00404390)
                    video_ExitVideoMode (004040f0)    restore palette/windows,
                                                      audio_ResumeMusic
```

Combat clips are chosen per unit type × hex terrain (`video_QueueCombatClip`)
from the table loaded by `video_LoadClipTable` (`00403890`, ←
`loader_ReadSpreadTables 004a0de0`), names queued at `g_QueuedClipNames`
(`007def80`), playback gated on video pref `DAT_005f3e09`.

**SmackerWinClass wndproc (Task 8 gap → RESOLVED Task 6)**: `00404510` was
force-promoted to a function and named `video_SmackerWndProc` (row in
`re/annotations/functions.d/ui-dlgprocs.tsv`). Its handlers `video_SmackOnPaint`
(`004044a0`, WM_PAINT blit) and `video_StopPlayback` (`00404380`) have no FUNC
callers — they are reached only from that wndproc.

## Input

### Message flow

```
main_MainWindowProc (0045eae0, skeleton)  map window
  ├─ WM_KEYDOWN → input_ScrollKeyToDir (00484660)  arrow/home/end/pgup/pgdn
  │     scancodes → dir 1..8 → input_ScrollMapView (00484350): moves the view
  │     origin 005e0688/005e068c, phase-gated, clamps to map bounds, redraws.
  │     Same sink for edge scroll: main_PostDeferredScrollKey re-posts
  │     004ede80 as WM_KEYDOWN (SUPPORT.C addresses, claimed by this lane)
  ├─ WM_NCHITTEST/WM_MOUSEMOVE → input_HandleMouseMessage (0044f840)
  │     HTCLIENT → input_ShowSpriteCursor (0044f1d0)  [game draws own cursor]
  │     move → cache pos (005f3e14/18) → input_OnMouseMove (0044e4f0)
  │              ├─ input_CursorIdForUiMode → input_ShapeCursor (0044f350)
  │              ├─ input_DrawCursorSprite (0044ef60)
  │              └─ input_RouteMsgBarHover (0044fa80)
  │                    → input_HandleMsgBarCommand (0042a150, MOUSEMSG.C)
  │                      phase-gated status text on hwndMessage (005f2918)
  └─ WM_LBUTTON*/WM_RBUTTON* → mainclik.c:
        input_ResolveClickTarget (00417010)  phase gate 0x3a0/0x3a1/0x3d3,
                                             AI-autoplay branch
        input_HandleMapClick     (004161e0)  → input_SubmitCommand (0044bbd0)

main_IdleTick (004d2e70, skeleton/state.md fan-out)
  ├─ input_EdgeScrollTick (004d2eb0)   screen edge → deferred scroll dir 004ede80
  └─ input_ProcessCommandQueue (0044bd20)   gated DAT_005f44d4==0
```

### The command queue (unitsel.c) — the determinism seam

Player actions are not executed inline: clicks build 100-byte letter-tagged
records (`input_SubmitCommand 0044bbd0` → `input_EnqueueCommand 0044b930`)
into the 100-slot ring `g_CommandQueue` (`00583b50`, head `00583b44`, tail
`005862c8`). `input_ProcessCommandQueue` (`0044bd20`) drains it per idle tick,
first merging **remote** records from the modem/network layer
(`input_PumpRemoteCommands 0044ba30` ← Network.c `00402700`, named
`net_ReceiveRecord` in Task 18.5 — see [net.md](net.md)), then
dispatching on the letter tag (switch on `'A'`…). Blocking waits use
`input_WaitCommandQueueDrain` (`0044ba00`: music pump + edge scroll + queue).
For the port this queue is where inputs serialize — replay/netplay hooks
belong here, not in the wndprocs.

### Sprite cursor (CSPMOUS1.C)

The in-game cursor is a game-drawn sprite (Task 12 decision: this is input;
Win32 dialog cursors stay ui). `input_LoadCursors` (`0044f3f0`) builds a
0x2e-frame 32×32 sheet from `mouse01.lbm`/`mouse02.lbm` (← INITEXIT
`0041a310`); leaked original names in error strings: `load_mouse_cursors`,
`SetupMouseShape` (`0044f2a0`), `ShapeCursor` (`0044f350`). Three
rect-registry tables drive hit-testing, all assert-named: click areas
(`g_MouseClickAreas`, max 0x96), cursor areas (`g_MouseCursorAreas`, max
0x30), msg-bar areas (`g_MsgBarAreas`, max 0x32); registered by
`state_BuildPhaseControls` (`0043d060`) and cleared by `state_ExitPhase`
(`0043cf70`) — the tables are rebuilt per phase.

**Addendum 2026-07-07 (Task 14, from the decomp): exact sheet grid.** The
0x2e frames are cut from **mouse02.lbm only**. `input_LoadCursors` decodes both
files, but mouse01.lbm lands in a *separate* shared 640×480 scratch buffer
(`DAT_005f3dc4`) reused by the overview / battle-result screens — it is not part
of the cursor sheet. The builder `FUN_004b4460(0x2e, mouse02, 0x68, 0x20, 0x20,
1, …)` packs 32×32 cells left-to-right across the 640-wide image, wrapping to a
new 32px band when the next cell would overflow (640/32 = **20 cells per band**),
starting at row **0x68 (104)**. So frame `f` is at `(32·(f%20), 104 + 32·(f/20))`
— 3 bands (rows 104/136/168), the last holding frames 40–45; frames 42–45 are
blank padding (the `input_DefineCursorShape` calls only map up to frame 0x29=41).
Transparency is palette index 0 (`sprite_PutSprite` 004b4530 skips source 0 when
the sheet's transparency flag is set). **No hotspot table**:
`input_DrawCursorSprite` (0044ef60) blits with the cell top-left AT the mouse
position; the per-shape record fields it reads (+8/+0xc) are cell width/height
for edge clipping, not a hotspot offset — every shape anchors at (0,0).

### Corrections / handoffs to other lanes

- **`mouse.clk` is NOT cursor data** (clusters.md listed it as an input
  anchor): `0047f590` (Modem02.c assert path) *appends a click/message log* to
  the file `mouse.clk` — `fwprintf("Time = %d [Hexnum %d] Msg = %s
  CurrentPlayer…", GetTickCount()-base, …)`. It is modem-lane debug logging;
  left unclaimed for the net lane. (Named in Task 18.5:
  `net_AppendMouseClkLog` — see [net.md](net.md).)
- `GetAsyncKeyState` callers `0047d650`/`0047e270` are Modem02.c (abort-key
  polling during modem waits) — net lane. `004bc930`/`004bde40` (also
  `SetCursorPos`) are PC_BBAR1 scroll-button repeaters, already ui-owned —
  left ui per the dispute rule (they are widgets, not routing).
- FUNC wndprocs `00419110`/`004613d0`/`004317e0` stay ui (checked: overview/
  chat/DRL-overview panels, not pure input). The overview-paint cluster
  `0044fb00`–`00451d30` inside the nominal CSPMOUS1 span serves
  `ui_OverviewWndProc` and is left for ui/render.
- `0042af70`–`0042b230` (nominal MOUSEMSG span) are turn-advance sequencing
  (`0042af70` calls `ai_SetupTurnOrders`); left for the state lane.

## Stage 6 determinism notes (timing sources)

- Audio streaming and speech are pumped by **`SetTimer(0,…,100ms)`**
  (`LAB_004afa90` → `audio_StreamService`) — WM_TIMER-driven, not tick-counted.
- Video frame pacing is **`SmackWait`** inside a private PeekMessage pump
  (`video_PlaySmkFile`) — playback blocks the main loop.
- `GetTickCount` appears in the modem click-logger (`0047f590`) and modem
  timing, not in the audio path.
- `audio_PlayEventWav` calls `_rand()` for the scrl* army-variant pick when
  `DAT_005f3e04 == 2` — **resolved**: callgraph shows `004afb20` calls the CRT
  copy `004df000` (seed `004ffe3c`), NOT the game-linked copy `00486aa0` (seed
  `004f9348`) that clusters.md attributes combat/campaign rolls to. Identical LCGs,
  separate seed words — the audio path does **not** drain the gameplay RNG
  stream. What remains for Task 17: who `srand`s each seed word (answered in
  Task 17 — see [rng.md](rng.md) §Seeding).

## Open questions

- **RESOLVED (Stage 7 Task 5)**: the six class-keyed unit-voice id bases
  (`0x3e9`/`0x3fb`/`0x3f4`/`0x401`/`0x408`/`0x40f` + combat `0x41c`) are all
  dead code — their ids exceed `g_SoundDescRowCount` (111), so
  `audio_StartSample`'s own bounds guard silently rejects every call. See the
  "SOUNDFX.TXT semantics" section above for the per-base action table, the
  live substitute mechanism (`audio_PlayUnitSfx` + direct row indices 3/4),
  and the raw-disasm citation.
- No move-voice live call site was found this pass (see above) — worth a
  second look before Stage 7 Task 6 assumes move orders are silently voiced.
- Whether the `AIL_*sequence*` (MIDI) path is ever reached (no sequence-load
  call found; handle `004fbae8` origin unknown).
- The command-letter vocabulary of `input_ProcessCommandQueue`'s dispatch:
  the switch shows 13 visible cases — `A B C D E F G K M R T X Y` (only `'A'`
  read closely); full decode is Stage 6 work — it defines the
  savable/replayable action set.
- `00416c10` (mainclik) — a large click-path helper left as a span tag;
  heavy pointer indirection, not characterized.
