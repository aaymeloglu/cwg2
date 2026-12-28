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
   /wait-loop callers) restarts music when the stream channel goes idle: it
   resets `g_CurrentMusicId` to 99999 and re-asks the same id, so a remapped
   id is remapped again at every tune's end. `004aff50` returns early for an
   id equal to `g_CurrentMusicId`, before the remap. The day id 0x13 remaps
   (Historical) on `g_CurrentPlayer` in hotseat, else `g_CampaignSideFlag`:
   in hotseat a half start in the same period lets the tune finish and the
   next comes from the new current player's family (Stage 48, #159; port:
   `MusicPlayer::continueWithList`).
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
function. This is what lets the parser skip SOUNDFX.TXT's own human-readable
legend (17 `Name = id` rows documenting the unit-type/formation/action code
spaces, e.g. `Infantry = 1001`, `Movement=0`) and `;`-comment rows, while
picking up the real tab-delimited data rows underneath.

**Two separate, differently-thresholded mechanisms compute the row count —
they happen to agree for the shipped file, but not by construction.**
(1) `g_SoundDescRowCount` (`00516cb0`) is set from `loader_CountDataRows`
(`00474dc0`), called *once, before* the parse loop, purely to size the
`FUN_004df330` allocation — its own filter is `0 < atoi(line) < 1000000`.
(2) The parse loop that actually *populates* `g_SoundDescTable` re-opens and
re-reads the same file with its own, tighter filter: a line is stored iff
`0 < atoi(line) < 10000`. Corpus-verified against the shipped
`iso/CWG2DATA/SPREAD/SOUNDFX.TXT` (138 physical lines): every qualifying
line's leading token is well under 10000, so both filters agree at **111**
rows and `g_SoundDescRowCount == 111` exactly matches the populated count at
runtime. This is a corpus fact, not a language guarantee — a modified
SOUNDFX.TXT with a data row whose leading token falls in `[10000,1000000)`
would inflate the *allocation size* and `g_SoundDescRowCount` (mechanism 1)
without the parse loop (mechanism 2) ever storing that row, leaving a
zeroed, unpopulated slot inside the array that `audio_StartSample`'s bounds
check would still consider in-range.

**Record layout** (`g_SoundDescTable` `00516c30`, 0x1c/28-byte stride, one
row per qualifying line, in file order):

| offset | field | values |
|---|---|---|
| `+0x0` | UnitTypeID match | UNITTYPE.TXT id space (1001–1012, 2001–2004), or wildcard `9999` |
| `+0x4` | Formation match | 0 (movement/mounted) / 1 (combat/dismounted), or wildcard `9` — **the same field** `state_ApplyFormationChange` (`0045dc00`) writes at `unit.unk_0x9c+0x14` (orders.md §3b, unitgfx.md — independently confirmed elsewhere in the corpus) |
| `+0x8` | Action code | `0`=Movement, `1`=FormationChange, `2`=Rout, `3`=Attack, `4`=Charge, `5`=Digin, `6`=Rest, `7`=ArtyShellImpact, `8`=misc/system-sound bucket (used only by rows keyed `UnitTypeID=888`, see below) |
| `+0xc` | filename | copied **verbatim** from the row's 4th token, e.g. `Inf_Mv_N.wav` — no id→filename arithmetic, the token *is* the filename, resolved via `loader_ResolveDataFile(...,6)` into `SOUND/` |

Any 5th+ token (a quoted human-readable description, e.g. `Infantry,
movement mode` in the shipped file) is tokenized but never stored.

**`audio_PlayUnitSfx`** (`004aeff0`) linear-scans all 111 rows: match iff
`(row.UnitTypeID==unit's match field OR ==9999) AND (row.Formation==unit's
live formation bit OR ==9) AND (row.Action==param_2 exactly)`; first match
wins. **The id passed downstream is the matching ROW INDEX**, not any table
field — `audio_LoadWavIntoSlot` indexes `g_SoundDescTable+0xc+id*0x1c`
positionally to fetch that row's own filename. (Correction: earlier passes
of this doc labeled the two match fields `weapon/type` — SOUNDFX.TXT's own
legend and data prove they are UnitTypeID and Formation, not weapon.)
**Split confidence**: the overall scan/dispatch mechanism and the Formation
operand (`unit.unk_0x9c+0x14`) are confirmed — the Formation field has an
independent citation (`state_ApplyFormationChange`, orders.md §3b). The
UnitTypeID operand, `g_UnitDataTable[unit].unk_0x4+0x58`, is **probable
only**: it's 4 bytes before unitgfx.md's independently-pinned `unitTypeId`
at absolute `+0x5c` in the same sub-record, and its runtime values match
SOUNDFX.TXT's UnitTypeID domain exactly, but no consumer-side citation ties
`+0x58` itself to `unitTypeId` this pass — unitgfx.md already flags this
sub-record's field layout as a partially-open area.

**Central finding — the six class-keyed `voice acknowledgment` helpers are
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

Note SOUNDFX.TXT's own Action legend has **no `select` code at all** (0–8
covers Movement…ArtyShellImpact/misc) — selection acknowledgment was never
wired into the live SOUNDFX-driven system even in design intent.

### `audio_PlayUnitSfx` — complete caller census (Stage 7 Task 5 fix round)

Every caller of `004aeff0`, pulled from `callgraph.txt` and cross-checked
against each one's own decompiled args (several have args the decompiler
drops from its rendered source — recovered via `objdump` raw disasm where
noted). **All ten are live** — `audio_PlayUnitSfx` itself has no dead-code
issue; only the six class-keyed helpers above are dead. Every SOUNDFX.TXT
Action code 0–7 now has at least one confirmed live call site:

| caller | args (`unit, action, loop`) | Action | notes |
|---|---|---|---|
| `state_ExecuteMoveOrder` (`0045c1e0`) | `(param_1, param_4==0 ? 0 : 2, 0)` | 0=Movement / 2=Rout | **NEW this fix round** — decompiled source shows `audio_PlayUnitSfx();` with args dropped; recovered via `objdump` at `0045c3e0`-`0045c3f3` (`cmp [esp+0x638],0` / conditional `push 0x2`-or-`push 0x0` / `push ebx` / `call 0x4aeff0`; frame math confirms `[esp+0x638]`=`param_4`, matching this function's own assert string order (`Move Unit (%d) from Hex (%d) to hex (%d), fleeing_unit = (%d), attacking_an_enemy = (%d)`, param order confirms `param_4`=`fleeing_unit`), and `ebx` is loaded once from `param_1` at entry and never reassigned before this call). Gated on `FUN_004b79b0(param_1) != 0` (also arg-dropped in the decompile; recovered the same way — it takes the unit number, not zero args) |
| `input_ApplyFormationCommand` (`0044cee0`) | `(*param_1, 1, 1)` | 1=FormationChange | already in av.tsv, tag `'F'` handler |
| `input_ApplyDigInCommand` (`0044cda0`) | `(*param_1, 5, 1)` | 5=Digin | already in av.tsv, tag `'D'` handler |
| `input_ApplyRestCommand` (`0044cbf0`) | `(*param_1, 6, 1)` | 6=Rest | already in av.tsv, tag `'R'` handler. Gated (`44cc2f..44cc51`) on `004b79b0(unit)`, the command's third word == 0 (`0044c330`'s flag; 1 only from the idle-unit sweep at `4c024c`) and `ai_IsAutoPlayEnabled() == 0`: a computer half's Rest is silent. The select-and-sync `004175e0` and 300 ms pause `00485680` (`44cc9e..44ccc1`) carry the same autoplay test. Dig In (`0044cda0`) has none (#307, Stage 56) |
| `input_HandleUnitActionClick` (`00417d20`) | `(DAT_005e1730, 4, 1)` | 4=Charge | unit-box click, caller PC_UNIT1 `0047b6f0` |
| `0048aba0` / `0048c510` / `0048dee0` (live attack wrappers) | `(g_AttackingUnitNum, 3, 1)` | 3=Attack | see combat-sound timing below; `0048e740` does **not** call it (asymmetry, unexplained) |
| `FUN_00490430` (drlcmbt.c, combat lane — not renamed, out of this lane's ownership) | `(DAT_005e1730, 3, 1)` then `(DAT_005e1730, 7, 1)` (two symmetric branches) | 3=Attack, 7=ArtyShellImpact | long-range/artillery duel animation: draws a shell sprite from firer to target, plays Attack at the firing frame, then draws the impact tile and plays ArtyShellImpact |
| `combat_DrlMoveUnitUpToBattleHex` (`00496490`) | same `(unit,3,1)` then `(unit,7,1)` pattern, twice | 3=Attack, 7=ArtyShellImpact | already named, combat.tsv |

**The executor's walk voice and its stop (Stage 53, #262).** The `0045c1e0` row's third argument is
0 (`45c3e8 push 0`), which `004af510` passes to `AIL_set_sample_loop_count`. In Miles, 0 repeats
the sample until it is ended. It is the only `004aeff0` caller that does not pass 1, and `004af7c0`
sets a count of 1 before `AIL_end_sample`. So the Movement or Rout voice loops for the whole walk.
`audio_StopUnitSfx` (`004af080(unit, action)`) runs the same row scan and calls `004af5f0(row)`, which
ends every one of the 4 slots holding that row. The executor calls it with `fleeing ? 2 : 0` at
`45cb64` (the tail every exit reaches except the board exit's Yes) and at `45c9ed` (the destination
step, before modal 0x76). Nothing sounds after the modal: `45ca90`'s `4b0850(unit, 0)` is that function's
stop branch on the dead `0x3e9..` ids, so Stage 38's reading of it as "the movement voice" was wrong.
Port: `SfxPlayer::playLooped`/`stop` (keyed by filename, not row id) and
`BattleScreenInput::startWalkVoice`/`stopWalkVoice`. The M order's voice ends with its animation
(`BattleScreen::endMoveAnimation`). For an approach, `00416c10` builds M at `416ddf`, then
an optional F at `416e7c`, then A. The port resolves and logs combat immediately, but presents its
voices, clips and notices only after the approach stops at `45cb64` (#299). For either a plain move or an
approach, a board-exit question follows the stop at `45c9ed` and precedes any combat cues (#174).
Orders (`44d55f`), retreats (`44d78b`) and flights (`497d68`) share `BattleScreenInput::startWalk`.
Retreats and flights pass `fleeing_unit = 1` and loop the Rout voice over the actual steps.
The presentation queue waits for each voice to stop before the next walk, notice or clip.
A walk of no stepped hex only stops. In the rally sweep, each call at `497fb9` finishes
its flight and notices before `497fdd..497fe4` advances to the next unit. Pins in
`re/export/stage53-evidence/pins-s53-move.md` V1–V6 and C1–C4.

**Movement speed and points (#296).** Both zooms call `004c5ce0`. For a longer-axis
distance `d`, the count is `(d + 7) >> 2` (`4c5d55`, `4c5dcd`), starting at the origin.
A column step advances x by 4 and advances y by 4 whenever accumulated |dy| exceeds
|dx| (`4c5d97..4c5dad`). At full zoom the last of the 15 points for (+53,+30) is
(+56,+28), then the sprite settles on the destination. Row steps take 16 points.
At half zoom (+27,+15) and (0,+30) take 8 and 9. The loops wait for the move slider
byte at `005f3df3` after each point (`4c50b9`, `4c5540`). They advance the point index
by 1 + twice the byte at `005f3e06` (`4c514d`, `4c55d3`), zero at offset 0x16 in the
shipped `WIN95/flags.cfg`. The port keeps the existing 75 ms drawing allowance per hex,
adds the 0–150 ms per point and freezes the step times and voice duration at walk start.
A rendering tick samples the current point, so it can skip points at fast speeds.

**Every start ends the same row first (Stage 55, #298).** `004af510` calls `004af5f0(row)` (`4af544..4af545`)
after its gates and before `audio_LoadWavIntoSlot`, for any loop count. A row never sounds twice at once:
two attacks back to back restart the Attack voice. Port: `SfxPlayer::start`, the slot step shared by
`play` and `playLooped`, calls `stop(name)` first. Port bound: voices are keyed by filename, and 21 files are
shared by several SOUNDFX.TXT rows (`Art_Rs.wav` 8 rows, `HQ_Mv.wav` 4, `Bot_At.wav` 3, ...), so a start of one
such row also ends a copy of another. Pins: `re/export/stage55-evidence/pins-s55-audio.md`.

**`FUN_004b79b0`'s predicate** (gates the move/rout voice above) — read
directly from its own decompiled body, not the `alive/selectable` framing
orders.md/sweep.tsv use for its OTHER call sites: `if DAT_005f3dfb==0 return
1; if g_UnitDataTable[unit].unk_0xd4+0x20 != 0 return 1; if AI autoplay AND
unit.side != g_CampaignSideFlag return 0; if unit.side != g_CurrentPlayer
and NOT autoplay return 0; else return 1`. At *this* call site the shape
reads as roughly `is this the current/local player's own unit moving right now`
(so a remote or AI-driven move doesn't trigger local audio feedback),
gated open by two escape hatches (`DAT_005f3dfb`, an unnamed global, and a
per-unit override at `unk_0xd4+0x20`, a field already known to live in a
combat-touched sub-record per combat.tsv). This is a genuine reading
tension with orders.md's `alive/selectable predicate` / `occupant tests
DEAD` language for the function's *other* call sites in the click lane —
flagged here for that lane to reconcile, not resolved by this pass; both
readings could be correct simultaneously if the same boolean serves
different questions (`should I give feedback` vs `is the target dead`) at
different call sites of a shared low-level check. Not otherwise renamed —
owned by state/render lanes (sweep.tsv), out of this task's scope.

The reject-bark constant `0x41b` (1051) is passed via `audio_PlaySfx(0x41b,1)`
from ~34 call sites across 11 non-audio files (every rejection in
unit-action/move/formation/rest/dig-in/message-box flows) — dead
(`0x41b > 111`, same bounds guard as the six helpers above). The
actually-audible reject/feedback sound is a separate, older direct-row-index
mechanism: `audio_PlaySfx(4,1)` (row 4 = `No_sir.wav`; callers:
`FUN_00490330`'s not-autoplay gate, and `ui_WeaponsWndProc`'s
weapon-reassignment-rejected cases) and `audio_PlaySfx(3,1)` (row 3 =
`Butpress.wav`, button-click feedback, ~9 call sites incl.
`ui_GeneralsWndProc`). Stage 6's deferred-for-lack-of-a-sample-id note is
resolved: the sample exists and plays, just not from the order-rejection
call sites that look like the obvious source.

**Button press feedback, `audio_PlayButtonFeedback` (`00485090`; Stage 50, #255).** Args: pressed
sprite, normal sprite, sprite set, x, y, zone, click-area index. In order: `audio_PlaySfx(3,1)` (Butpress)
unless zone == 0x357 (485108..48511b); the pressed sprite, present, `util_DelayMs(0x3c)` (a GetTickCount
spin, 485980); the normal sprite, present, another 60 ms; return. The caller's action runs after, about
120 ms after the click, and no message is pumped meanwhile. The sprites are MOUSE01.LBM cuts from
00453f70's table (`DAT_00583010`), colour 0 keyed. The pressed/normal pairs, the strip offsets the port
draws them at, and every caller with its gate are in `re/export/stage50-evidence/pins-s50-hud.md`. The
callers:

- ButtonBar1 (`004bad20`): Dig In 0x355 (class 2 4baed2, else 4baf37), Rest 0x356, Formation 0x357
  (pressed and normal, no sound). Each only past the zone's pre-check: no unit selected returns
  silently; then `004869b0`; then 0x355 `004bbf30` (class 2) or `004bb9d0`, 0x356 `004bb500`, 0x357
  `0045d9c0`. A refusal is silent, with no flash and no text: each pre-check first calls a silent twin
  that returns 0 for the same conditions (`004bb9d0` -> `004bb8b0` at 4bb9d9, `004bb500` -> `004bb690`
  at 4bb506, `0045d9c0` -> `0045db30` at 45d9d8, `004bbf30` -> `004bbbc0`), so the pre-checks' own
  0x66 / 0x71 notices (`00483e50`) and `0x41b` never run. The 0x503 repaint picks each button's normal
  or disabled cut from the same twins (battlefield.md "Button art", #274). The menu ids
  0x9c97/8/9 (accelerators D, R, F) post the zone here (004d03b0:413-438), so they flash too. The
  port asks the same pre-checks silently (rules `checkDigIn`/`checkRest`/`checkFormationToggle`, #272)
  and routes the three ids and keys to `pressButtonBar1` (#273).
- ButtonBar2 (`0048a110`, under `004869b0(1)`): Menu 0x359 and Tent 0x35a.
- TurnDisplay (`004c3ca0`): End Turn 0x367 and Zoom 0x37f; Undo 0x380 only when
  `g_UndoSnapshotPending` (4c3f72), else the dead 0x41b. The menu's End Turn (0x9c96) and Undo (0x9cc3)
  do not flash.
- The per-unit and bulk resupply ladders `004bc930` / `004bde40` flash their OK 0x367 (pressed `5815cb`,
  normal `5815c7`). They act on WM_LBUTTONDOWN, and Enter and Space send 0x201 to themselves through SendMessageA
  (4bd4b1, 4be7a2) with the override 0x367 (`DAT_004fd2f0`; the bulk ladder's `DAT_004fd308`, set at
  4be790), so every confirm route flashes. Ported (#280): `ResupplyModal` runs the same
  `ButtonPressFlash` on an OK click, Enter or Space, with the style's pressed face for the MOUSE01 cut;
  `BattleScreen` plays Butpress, ticks it and handles the held input after the confirm.
- Not ported: the Reinforcements Report `0042c8b0` (0x365, 0x366, 0x379, 0x37a; the screen is not
  ported); the after-combat report `0048fb20` and `00429a10` (done 0x367; the port's NoticeBox does not
  flash); `0042d6a0` (0x366, 0x367; dead screen). The Armory's buttons flash through `004cf760` (Stage 42,
  now on the same `ButtonPressFlash`).

The port (`BattleScreen::pressHudButton`, `ButtonPressFlash`) plays Butpress and shows the pressed cut at
the click, the normal cut at 60 ms, and runs the action at 120 ms, holding input and the frame's other
work until then. The action's own unit voice follows (Dig In, Rest, Formation's FormationChange voice).

**Combat-sound timing** (gameplay.md §2's sound-plays-first pin, confirmed):
in `FUN_0048aba0` the sequence is `combat_DrlDoCombatRule(1,...)` →
`FUN_00490290()` → `audio_PlayUnitSfx(g_AttackingUnitNum,3,1)` →
`combat_DrlDoCombatRule(2,...)` → casualty/firepower loops → the first
`video_QueueCombatClip(...)` call. Sound genuinely fires before any combat
math or clip selection runs, at every one of the three structurally-identical
live wrapper functions (`0048aba0`/`0048c510`/`0048dee0`). `0048e740` is
confirmed (full `audio_PlayUnitSfx` caller census, above) to never call it
at all — a genuine asymmetry among the four live wrappers, not a gap in
this pass's read; left unexplained for Task 6.

## Video (Dg_smack.c, Smackw32.dll `Smack*`)

```
intro:    main_RunIntro (004311d0, skeleton)  intro1.smk / intro2.smk (004f10ec)
endgame:  00458d30 → video_PlayEndgameSmk (00458ec0)  winc/losec/winu/loseu.smk
              both → video_PlaySmkByName (00404670)
combat:   drlcmbt/combatrl resolution (0048aba0 0048c510 0048dee0 0048e740
          00497760 00498990 00498be0) → video_QueueCombatClip (00403650)
          then video_PlayQueuedClips (00404260)
              all → video_EnterVideoMode (00403aa0)   hide windows, save palette,
                                                      audio_PauseMusic
                    video_PlaySmkFile   (00403d50)    SmackOpen + own PeekMessage
                                                      pump → video_ServiceSmackFrame
                                                      (00403a80, SmackWait-gated) →
                                                      video_RenderSmackFrame (00404390)
                    video_ExitVideoMode (004040f0)    restore palette/windows,
                                                      audio_ResumeMusic
```

**SmackerWinClass wndproc (Task 8 gap → RESOLVED Task 6)**: `00404510` was
force-promoted to a function and named `video_SmackerWndProc` (row in
`re/annotations/functions.d/ui-dlgprocs.tsv`). Its handlers `video_SmackOnPaint`
(`004044a0`, WM_PAINT blit) and `video_StopPlayback` (`00404380`) have no FUNC
callers — they are reached only from that wndproc.

### VIDEO.TXT semantics (Stage 7 Task 7)

**Structural correction to `docs/formats/spread.md`**: VIDEO.TXT is NOT "not
real tabular data" — it has the same shape as SOUNDFX.TXT (docs/formats/spread.md):
a human-readable legend (22 lines: rows 2–23, `;`-prefixed or blank) followed
by real tab-delimited data, parsed by its own dedicated fopen/fgets/`atoi`/`strtok`
loader (`video_LoadClipTable`, not `SpreadTable`/`loader_ReadSpreadTables`'s
generic column-name path — that function only *resolves the file handle* for
`video_LoadClipTable`). The naive `parseTable` row count spread.md cites (328)
double-counts the legend as "data"; the real qualifying-row count is **306**
(corpus-verified, `0 < atoi(line) < 10000` — same filter shape as SOUNDFX.TXT).

**The legend** (VIDEO.TXT's own rows 12–21, read verbatim) defines every
column's value domain:

| SIDE | UNITTYPE | ACTION | TERRAIN |
|---|---|---|---|
| `0`=confederate | `0`=Inf/Eng | `0`=Attacker fires | `0`=Grass |
| `1`=union | `1`=HQ | `1`=Defender fires | `1`=Woods |
| | `2`=specialist | `2`=Retreat (attacker or defender, whichever is actually retreating) | `2`=Fort |
| | `3`=cav/scout | `3`=Rout | |
| | `4`=arty/hvyarty | `4`=Eat arty shell | |
| | `5`=horse-arty | `5`=Charge | |
| | `6`=mortar | `6`=leaderkilled | |
| | `7`=boats | `7`=destroyenemyunit | |
| | `9`=wildcard | `8`=surrender (unit just got destroyed) | |
| | | `9`=handtohand (defender in charge) | |

**Column layout** (11 named columns for a "typical" row, but the true row
width is *variable*, 6–13 tab-separated fields — 5 fixed metadata columns
plus 1–8 filename columns, exactly matching column 1's own `#Clips` count;
spread.md's earlier "11 Cols" figure was a single-row snapshot, not the true
ceiling — corpus-verified: 0 of 306 rows have a `#Clips` value that disagrees
with their own populated filename-slot count):

| col | name | domain |
|---|---|---|
| 1 | `#Clips` | 1–8, count of filename columns that follow this row |
| 2 | `SIDE` | see legend |
| 3 | `UNITTYPE` | see legend, or `9` wildcard |
| 4 | `ACTION` | see legend |
| 5 | `TERRAIN` | see legend (no wildcard — always exact) |
| 6…6+`#Clips`-1 | clip filenames | `VIDEO/*.smk` names, one row = one *variant set* for this (SIDE,UNITTYPE,ACTION,TERRAIN) combination |

### `video_LoadClipTable` (`00403890`) — record layout

Populates `g_ClipTable` (`007d2510`, the row's TRUE base — see below), a
0x94-byte (37-dword) stride array, `g_ClipTableRowCount` (`007d2500`)
entries (306 for the shipped file). Per row, ascending address order: `+0x0`
SIDE, `+0x4` UNITTYPE, `+0x8` ACTION, `+0xc` TERRAIN, `+0x10` `#Clips`, then
`+0x14…+0x94` up to 8 filename slots (16 bytes/4 dwords each), raw
byte-copied from the token verbatim (no id→name arithmetic, same convention
as SOUNDFX.TXT) with a trailing-newline strip (`util_StripChar(…,10)`) — no
NUL terminator is appended, so filename slots rely on the array's static
zero-init for termination (safe for every shipped name, all ≤12 chars).

**Anchor-address disambiguation (fix round)**: the address that appears
directly in both functions' own disassembly is `007d2520` —
`video_LoadClipTable`'s loop pointer (`piVar6`/`ebx`) and
`video_QueueCombatClip`'s row-stride scan/RNG modulo
(`idivl 0x7d2520(%esi)`). **That address is the row's own `#Clips` field
(row+0x10), not the row base** — raw-disasm-confirmed twice: `video_LoadClipTable`'s
per-token switch stores SIDE/UNITTYPE/ACTION/TERRAIN at `ebx-0x10`/`-0xc`/
`-0x8`/`-0x4` (`ebx`=`0x7d2520`), and `video_QueueCombatClip`'s own scan
pointer (`&DAT_007d2514`=row+0x4=UNITTYPE) reads `[ptr-4]`=SIDE,
`[ptr]`=UNITTYPE, `[ptr+4]`=ACTION, `[ptr+8]`=TERRAIN, `[ptr+0xc]`=`0x7d2520`
=`#Clips` — both land on the same layout relative to the true base
`007d2510`. A reader computing offsets from `007d2520` directly (as an
earlier pass of this doc did) would misalign every field by 0x10 bytes.

### `video_QueueCombatClip` (`00403650`) — the full selection rule

Signature `(unit, hexId, action)`. **Gate**: no-op unless `g_AttackInProgress`
(`004f2794`, set/cleared by `input_ApplyAttackCommand` for the duration of one
attack-command resolution) is nonzero — clips only ever queue inside an active
attack resolution, never elsewhere.

1. **UNITTYPE bucket**: `g_UnitTypeTable[unit's class]+0x2c` (the UNITTYPE.TXT
   `class` column, docs/formats/spread.md) through an 8-way switch onto
   VIDEO.TXT's own UNITTYPE domain: class `1`/`2`→`0` (Inf/Eng), `3`→`2`
   (specialist), `4`→`1` (HQ), `5`/`6`→`3` (cav/scout), `7`/`9`→`4`
   (arty/hvyarty), `8`→`5` (horse-arty), `10`→`6` (mortar), `11`/`12`→`7`
   (boats); any other class value never matches any row (sentinel `99999`).
2. **TERRAIN bucket**: three bit-tests against `g_MapHexGrid[hexId]`'s own
   `unk_0xc` field: bit `0x8000` set → `1` (Woods); else bit `0x10`
   OR bit `0x20000` set → `2` (Fort); else → `0` (Grass). Matches VIDEO.TXT's
   3-value TERRAIN domain exactly (corpus-verified: TERRAIN is *only* ever
   0/1/2 across all 306 rows, 102 of each — a perfectly even split).
   **Source RESOLVED (Stage 7 Task 9)**: `unk_0xc` is MHX field 2 (docs/formats/mhx.md's
   own `u2`), stored VERBATIM by `loader_ReadMhxHexGrid` (`00413d10`) case 2
   (`*(int*)g_MapHexGrid[hex].unk_0xc = atoi(token)`) — direct record offset
   `+0xc`, a DIFFERENT offset space than the `+0x30`-relative sub-struct
   fields 6-9 use (field 7's own VP-ownership store lands at `+0x30+0xc`=
   `+0x3c`, three field-widths away — the two are easily confused but
   code-confirmed distinct). The port's `gamedata::MapHex` already loads this
   verbatim as `u2` (map.h/map.cpp); `gamedata::videoTerrainBucket` takes it
   directly as `hexTerrainFlags`, no new loader work needed. Corpus check
   (213 scenario files, 615,462 hexes): 27.1% Woods / 0.2% Fort / 72.6% Grass
   — fort genuinely rare (74/213 files have any), woods common, corroborating
   the bit-test semantics.
3. **Row match**: linear scan of `g_ClipTable` in file order, first row where
   `row.SIDE == g_UnitDataTable[unit].side` AND (`row.UNITTYPE == bucket` OR
   `row.UNITTYPE == 9` wildcard) AND `row.ACTION == action` (exact, no
   wildcard) AND `row.TERRAIN == bucket` (exact) AND `row.#Clips > 0`.
   No match → silently queues nothing (not every action has a clip for every
   combination).
4. **Variant pick**: on a match, `rng_RandCrt() % row.#Clips` selects ONE of
   that row's filename slots. **This is the CRT `rand()` (seed `004ffe3c`),
   NOT the gameplay-deterministic RNG (`004ffe3c` vs the game-linked copy's
   seed `004f9348`)** — the same non-determinism pattern already found for
   `audio_PlayEventWav`'s scrl* variant pick (Stage 6 timing notes, above).
   **Determinism note for the port**: combat-clip variant selection is a
   side channel outside any replay/lockstep-relevant RNG stream — safe to
   reimplement with any local RNG, but NOT safe to source from the port's
   gameplay RNG if that stream needs to match the original bit-for-bit.
5. **Queue cap**: appends to `g_QueuedClipNames` (`007def80`, 0x20-byte
   stride) at `g_QueuedClipCount`; `util_AssertFail`s if the count would
   exceed 25 (`0x19`).

### Per-wrapper call-site table — selection order and roles

Two working-state globals hold the "who fired / whose hex" identity for the
`video_QueueCombatClip` calls inside a single do_the_combat resolution, set
once by the shared `FUN_00490290` setup helper (called by all four wrappers
right after `combat_DrlDoCombatRule` case 1) and never reassigned within any
wrapper body: `g_ComboAttackerUnit`/`g_ComboAttackerHex` (`00519e38`/`74`) and
`g_ComboDefenderUnits`/`g_ComboDefenderHex`/`g_ComboDefenderCount`
(`00519e30`/`70`/`78`, an array of up to `g_ComboDefenderCount` stacked
defenders).

| wrapper | dispatch (per combat.tsv) | clip sequence (unit, hex, action) |
|---|---|---|
| `0048aba0` melee | `input_HandleAttackClick` weapon range-class `0` (true melee), sub-choice on `DAT_004f4924` | per-defender **Defender-fires** (`defender, e70, 1`) in the casualty loop → optional per-defender **leaderkilled** (`attacker, e70, 6`) → **Attacker-fires** (`attacker, e70, 0` — uses the *defender's* hex, see asymmetry below) → optional **leaderkilled** (`defender, e70, 6`) → per-defender **handtohand** (`defender, e70, 9`) → optional **leaderkilled** (`attacker, e70, 6`) → **Charge**, unconditional, one per resolution (`attacker, e70, 5` — matches VIDEO.TXT's own comment: *"Charge combat: after defender and attacker firing, show the defender's handtohand clip for each unit in the hex, followed by the attacker's charge clip"* — every attack reaching this wrapper is a charge, so both are always queued, not optional) → optional **leaderkilled** (`defender, e70, 6`) |
| `0048c510` rear attack (reached only via `0048aba0`'s internal `combat_DrlCheckRearAttack` redirect, never dispatched directly — but LIVE-reachable for a charge: raw disasm at `48ac93`-`48ac97` shows the redirect forwards all four of `0048aba0`'s own parameters, including `param_4`/the charge selector, unmodified to `0048c510`) | — | **Attacker-fires FIRST** (`attacker, e74, 0`) → per-defender firepower loop (no clip) → optional **leaderkilled** (`defender, e70, 6`) → per-defender **Defender-fires** (`defender, e70, 1`) → optional **leaderkilled** (`attacker, e74, 6`) → **Charge**, unconditional (`attacker, e70, 5`) → optional **leaderkilled** (`defender, e70, 6`) → per-defender **handtohand** (`defender, e70, 9`) → optional **leaderkilled** (`attacker, e70, 6`) — **note the Charge/handtohand order is REVERSED from `0048aba0`** (Charge before handtohand here, handtohand before Charge there); a rear-attack charge plays its charge clip before the handtohand clip, not after |
| `0048dee0` short/no-return-fire | weapon range-class `1` | **Attacker-fires** (`attacker, e74, 0`) → optional **leaderkilled** (`defender, e70, 6`) |
| `0048e740` ranged/artillery, mutual return-fire | weapon range-class `>1` | **Attacker-fires** (`attacker, e74, 0`) → optional **leaderkilled** (`defender, e70, 6`) → per-defender **counter-fire "Attacker-fires"** (`defender[i], e70, 0` — the RETURNING defender takes the "Attacker fires" role for its own counter-shot) → optional **leaderkilled** (`attacker, e74, 6`) |
| `00497760`/`00498990`/`00498be0` retreat/destroy resolution (called by ALL four wrappers, once per unit whose post-combat outcome came back nonzero — confirmed LIVE via callgraph.txt, not the dead Combat.c engine) | — | a trapped defender queues **surrender** (`unit, e70, 8`) then **destroyenemyunit** (`unit, e70, 7`); a defender with a legal hex gets **Retreat** (498f61, action 2 on e70), followed on flight by **Rout** (497cdc, action 3 on e70, #291). Attacker Retreat uses the placement hex (498b38). `00498990` runs once per broken attacker slot after the defenders, A0 then A1 (`48f42f..48f4cf`), so a counterfired battery's stack mate (A1, #11 ruling B) queues its own Retreat (its own placement hex) or flight Rout clip, with its own unit type, after A0's; the attacker leaderkilled clip stays A0's type even for A1's leader (`48f0d9`). The port drives each attacker slot's clip from its `00498990` entry (`AttackResult::attackerBreaks`), which also gives `0048dee0`'s seeded-2 attacker (`00498990(0)` at `48e549`) the Rout clip its `00497760` queues at 497cdc when it flees. Presentation only |

> **Superseded in part by Stage 16 T1 pins (2026-11-20), combat.md Q2/Q16:** `0048c510` runs for
> the surprise attack (`00463840` result 2) as well as the rear attack. `0048e740` has no ordinary
> return fire: the counter-fire clip (`48ee06`, `(defender, e70, 0)`) and its leaderkilled
> (`48f0d9`, `(attacker, e74, 6)`) are inside the counter-battery block, which runs only after the defending side's Yes to modal `0x6b`
> (`[0x4f9ee4] != 0`) and only for a defender with Range > 1; the clip sequences above are
> otherwise unchanged.

> **Stage 52 (#279), the Retreat clip's hex by role.** The two roles reach the Retreat clip through
> different functions. A **defender**'s is queued by `00498be0` on `g_ComboDefenderHex` before the move
> (`498f58..498f61`: `push 2; push [0x519e70]; push esi; call 00403650`), so its terrain is the hex the
> defender broke on, not the hex the search found. `00403650` reads the terrain of the hex it is given.
> Every caller of `00498be0` (the six sites `48b585`, `48c194`, `48cf1c`, `48db35`, `48e51f`, `48f3f0`)
> passes a unit from `g_ComboDefenderUnits` and `param_3 = 1`, so the attacker never reaches it.
> An **attacker**'s is queued by `00498990` after the re-place: `edi` is `00475510(col, row)`
> (`498abf..498ac7`), `00497550(attacker, edi)` places it there (`498b19`), and
> `00403650(attacker, edi, 2)` (`498b38`) follows only when the attacker's slot is still 1 (`498b21`).
> The port keys the defender's clip on `AttackResult::defenderHexIdAtStart` and the attacker's on
> `attackerBreaks[].retreatHexId`.

**Attacker deletion (#474).** The melee wrappers (`48ae7b..48be65`,
`48c85c..48d821`), short shot (`48e19f`, `48e30a`) and duel
(`48ea36..48f0d9`) have no action 8 or 7 call to `00403650`.
Only defenders enter `00498be0`. The attacker path through `00498990`
queues Retreat at `498b38` or calls `00497760`, where the in-attack check
at `497b38..497b3f` skips both `497c3b` and `497c64`. Neither casualty death
nor deletion by `0046c670` adds a clip. A unit that fled before the
`48cd74` tail deletion keeps its Rout at `497cdc`.

**Stacked defenders (#328).** Each of those six defender sites checks the same
slot for a follow-up flight (respectively `48b598`, `48c1a6`, `48cf2f`, `48db47`,
`48e531`, `48f402`, Stage 44 flight pins §7). A standing primary contributes
no outcome clip. A second defender that finds a retreat hex queues its own
Retreat at `498f61` and, on flight, its own Rout at `497cdc`. The port records
breaks in resolution order across exchanges, maps each unit to its own
VIDEO.TXT bucket and terrain e70, then appends the attacker’s outcome.

This confirms gameplay.md §2's observed order (sound → **defender** animation
→ **attacker** animation → result modal) for the common melee case, and
VIDEO.TXT's own legend narrative for the two special cases: a **rear attack**
inverts the order (attacker fires first, ambush-style — the defender never
gets an opening shot) and a **ranged/artillery duel** lets the defender
"return fire" using the SAME `Attacker-fires` action code as the original
attacker (VIDEO.TXT's own comment: *"Arty Duel = attacker fires, defender
eats a shell, then defender fires (if he returned fire), then original
attacker eats a shell"*).

**`Eat arty shell` (ACTION=4) is DEAD data binary-wide (Stage 7 Task 8
review adjudication, 2026-07-16).** The narrative comment above reads as if
a separate eat-shell clip family plays in duels; it does not. Every
`video_QueueCombatClip` call site across all seven live wrapper/coda
functions was enumerated (decompile + objdump immediate-arg cross-check):
only actions 0,1,2,3,5,6,7,8,9 are ever queued — **no call site anywhere
passes ACTION=4**. VIDEO.TXT's ACTION=4 rows (incl. rows 276–278) are dead
data, and the comment's "eats a shell" phrasing is flavor gloss for what
the reused `Attacker-fires` clip visually depicts in a duel. The
per-wrapper call-site table above is the authority; the port's sequence
builder correctly emits no eat-shell steps.

**Unreconciled asymmetry (flagged, not resolved this pass)**: `0048aba0`'s
own first `Attacker-fires` call passes `g_ComboDefenderHex` (`e70`) where the
other three wrappers all pass `g_ComboAttackerHex` (`e74`) for the identical
action — i.e. the melee wrapper's attacker-fires clip is terrain-classified
by the *defender's* hex, not the attacker's own. Read directly off the
decompile at `0048aba0` line 160 vs. the other three wrappers' equivalent
call; not chased further (bounded dig) — Task 8 should treat `0048aba0`'s
melee case as using the defender's hex for both of its fire clips, matching
its own code, rather than "fixing" it to look like the other three.

### `video_PlayQueuedClips` (`00404260`) and the video-mode contract

**Play order / gating**: iterates `g_QueuedClipNames` in queue order (the
order established above); gated on `g_VideoClipsEnabled` (`005f3e09`) AND
`g_VideoForceDisabled` (`005e0668`, see toggle story below) — either one
skips the ENTIRE queue (just clears the count, no video mode entered). Each
name resolves via `loader_ResolveDataFile(…, 7)`; **if resolution fails, the
WHOLE remaining queue is abandoned** (the function returns immediately, mid
video-mode) — this is the mechanism by which a missing asset (see corpus
reconciliation below) can silently truncate a combat's clip sequence. Sets
`g_LastQueuedClipFlag` (`004eb8b4`) before the final clip in the queue.

**`video_EnterVideoMode`/`video_ExitVideoMode` (`00403aa0`/`004040f0`)** — the
exact contract the port must mirror:
- Hides the overview window (`005e0690`) and a second panel window
  (`005f3dd0`, chat/leader/DRL-overview per av.md's existing `ui` corrections)
  if visible, re-activates/re-enables the main frame if it was disabled;
  restored symmetrically on exit.
- Saves the palette range `0x1e..0x2e2` (708 bytes = 236 RGB triples) to a
  fixed backup buffer and the FULL present-size 8bpp framebuffer (`0x12c00`
  dwords = 307200 bytes) to `DAT_005f2924`; both restored verbatim on exit.
  Both call sites (`video_PlayQueuedClips`, `video_PlaySmkByName`) always
  pass `param_1=1`, which additionally **grayscales** the saved framebuffer
  copy — the background visibly desaturates behind the video window while a
  clip plays.
- Loads `vidfram1.lbm` (a bezel/frame graphic) into palette slots `0xd6..0xf6`
  and composites it onto the (now grayscaled) background before creating the
  `SmackerWinClass` window.
- `audio_PauseMusic` + `audio_StopSfxAll` on enter (`403d32`, `403d37`; `004af7b0` jumps to
  `004af630`, which ends all 4 slots); `audio_ResumeMusic` on exit, which restarts no sample. So the Attack
  voice is cut as the clip queue starts, and the walks inside the wrapper (retreat moves, flights) finish,
  Rout voice and all, before it. `00404260` enters video mode only when clips are on, before testing the
  queue count. An empty queue is unreachable with the shipped VIDEO.TXT and WEAPON.TXT.
  `BattleScreen::playCombatClips` stops all effects before playing the first clip (#300).
  See `re/export/stage55-evidence/pins-s55-audio.md`.

**Ranged fire and impact (#308).** `00416c10` routes Range > 1 to `00490430`
(`416c48..416c89`). After the ladder notice (`490817`), the accepted branch
(`490875`) centers on the attacker through `00460370` and `004b7660`, plays
action 3 (`4909b5`), draws the muzzle through `004b4530` (`4909e7`), presents
(`490a17`) and calls `00485680(300)` (`490a24`). Next it centers on the final
hex (`490a39`), draws the burst through `00443730` (`490b72`), plays action 7
(`490b84`) and waits 300 ms (`490bc1`). Only then does it test the target for
question 0x69 (`490bc9`). The indirect-fire confirmation 0x77 precedes both
phases. After a counter-battery Yes (0x6b, `[004f9ee4]` set at `490e4d`), a
second pair runs at `490e6c..4911c7`, before `0048e740`. Its gate
(`490e57..490e66`) also tests `esi`. That register holds the ladder code,
which is 0 on this branch because nothing writes it after `490bc9`, so the
flag alone decides. The pair centers on the final hex (`490e79`) and draws the muzzle there, mirrored:
current player 0 shifts left with `4f2cd4`, player 1 right with `4f2cd8`
(`4910f4..49114a`). It plays action 3 with `[005e1730]`, the attacker's voice
(`490f9b`), and waits 300 ms (`49100a`). Then it centers on the attack-from
hex `[004f9ed4]` (`491023`), which `490509` set to the attacker's `+0x8c`. It
draws the burst there (`491178`), plays action 7 (`49118a`) and waits 300 ms
(`4911c7`). The port queues this pair when `AttackResult::counterBatteryFired()`
(#308). The copy in `00496490` (`49694d`) runs only in network play
(`g_NetPlayerCount >= 2`).

**Ranged panels (#466).** Each center precedes a conditional
`0044a790([005f4d60], unit, 0)`. The first argument redraws the previous
enemy. The second becomes the new defending unit (`005f4d60`) because each
site skips units on the playing side (`005f3164`). This leaves `005e1730`
and the order selection alone. `004b79b0` still gates the panel paint.

* At either muzzle (`4908dd..490960`, `490ec5..490f46`) take occupant 0 of
  the firing hex, switching to occupant 1 only for a stack whose first
  weapon has Range < 2. The final hex must be occupied. The first muzzle
  is friendly and skips the select. The reply shows the enemy gun, even
  when the second of two guns has the longer range.
* At either burst (`490a65..490a99`, `49106b..49109f`) take occupant 0 of
  the impact hex when occupied. The first shows the enemy on the final
  (post-scatter) hex. The reply lands on the attacker's own hex and
  leaves the gun showing.

The port uses the display half of the selection funnel. CR 1 refreshes
the defender slots before use (unit-panel-strip.md, “Ranged order”).
Refreshing during playback could instead invalidate a held question.
When combat commits before playback, the shell saves the original enemy
inspection and occupant indices and restores the combat panel after the
last pair.

- `0044f3f0` loads MOUSE01.LBM into `005f3dc4`. `00454bb0` cuts the keyed
  muzzle sprites through `00455ce0` (`454c18..454ca8`), and `004b4950` binds
  the sheet. From the hex origin, `490aee..490b3e` shifts side 0 right and
  side 1 left. Full zoom uses (16,386) and (86,386), 55 × 67, offset 45.
  Half zoom uses (170,399) and (206,399), 27 × 32, offset 18.
- `00443dd0` registers the keyed burst at cell (4,6) on MAPBITS
  (`445a5c`, (280,360), 70 × 60) and HALFBITS (`445acc`, (140,180), 35 × 30).
  The burst sits on the hex origin (`00484800`, `00443660`).

The screen advances these phases even with clips off. A human stack answer
resolves the shot already shown. Other orders still commit synchronously,
with the visual sequence preceding the walks, clips and report. A frame
advances at most one phase, so a long frame cannot skip the burst.

**Retreat and flight sequence (#304).** Each defender's `00498be0` asks `00483e50`
before `0044d710`. Its trapped arm asks before queuing the surrender or desertion clip.
A routed defender then runs `00497760` before the next defender (`48b585..48b598`,
`48c194..48c1a6`, `48cf1c..48cf2f`, `48db35..48db47`, `48e51f..48e531`, `48f3f0..48f402`).
The supply-train warning follows that flight's walk (`497d68` then `497e58..497e8f`).
The attacker's `00498990` follows the defenders, with its withdrawal notice or its own
`00497760` (`498b21..498bc6`). All precede the wrapper's `00404260` and the report.
The screen queues each animated walk and the clips between the corresponding notices.
See `re/export/stage55-evidence/pins-s55-audio.md` V1 and V4.

**`video_PlaySmkFile` (`00403d50`) — render position and click-skip**: the
clip plays at its **native resolution, centered, unscaled** —
`x = g_PresentWidth/2 - clipWidth/2`, `y = g_PresentHeight/2 - clipHeight/2`
(no `StretchBlt` in the frame path, `video_RenderSmackFrame`/`00404390`).
This is the precise mechanism behind gameplay.md's eyeballed "center of
screen, roughly 1/3 width/height" — it's an exact center-blit at the clip's
own native size, not a fixed fraction of the screen. **Click-through skip is
per-clip, not per-queue**: the private PeekMessage pump breaks on `WM_QUIT`
(`0x12`) or a private message `0x504` (posted by a click, via
`video_SmackerWndProc`/`video_StopPlayback`) — this ends ONLY the current
clip's playback loop; `video_PlaySmkFile` still returns 1 (success) and
`video_PlayQueuedClips`'s loop advances to the next queued name. On the
LAST queued clip only (`g_LastQueuedClipFlag`), after that clip's own
playback ends, the Smacker buffer is zero-filled and blitted once more
(black) before teardown — avoids a residual last-frame flash when the video
window is destroyed.

### The `&Video Clips` toggle (`g_VideoClipsEnabled`, `005f3e09`)

Default **ON** (`1`), set once at first-run init (`FUN_0049f370`, gated by a
run-once flag). **Two UI writers control the SAME global**:
1. Main menu item `0x9c63` (menu_106/107, `&Video Clips`, checked by default)
   → `state_ProcessMenuCommand` (`004d03b0`) case `0x9c63` →
   `video_ToggleClipsPref` (`004d2ce0`, newly named this pass — fills in the
   specific handler menu.md's own row for 0x9c63/4/5 left unspecified
   ("toggles, distinct handler each"); `FUN_004869b0()`, cited in that row's
   gate column, is the shared "is a menu command allowed right now"
   AI-autoplay gate menu.md's table already applies to nearly every menu
   item — not this item's own toggle logic, and menu.md never claimed
   otherwise).
2. Options dialog (`dialog_190`) checkbox control `0x4dc`, labeled `Video
   Clips` → `ui_OptionsDlgProc` (`004d3150`) case `0x4dc`, toggling the flag
   directly (no menu-repaint call, unlike surface 1).

`save_ReadScnFile` (`0041e500`) saves and restores this flag (with several
sibling prefs) around a scenario-file load — a **preserve-across-load guard**,
not a to-disk persistence mechanism; the flag is in-session only.

A SEPARATE global, `g_VideoForceDisabled` (`005e0668`), is set **only** by
the command-line switch `-v` (`FUN_00484970` case `0x76`, parsed from argv by
`FUN_004848f0`) — no in-game UI writes it. It trumps the user toggle: both
`video_PlayQueuedClips` and `video_PlaySmkByName` skip playback whenever it's
nonzero regardless of `g_VideoClipsEnabled`, and the menu paint
(`FUN_0041f880`) force-enables item `0x9c63` without querying its check state
while it's set. This is a developer/debug flag, not a player-facing option.

### Endgame clip selection (`00458d30` → `00458ec0`)

`campaign_FinishBattle` (`00458d30`) calls `video_PlayEndgameSmk` (`00458ec0`,
no arguments — objdump-confirmed, no push before the `call 0x458ec0` at
`458e75`) unconditionally. `00458d30` itself is off the live battle end
(`004bf710 → 004c0750 → 004c0800`; pins-flow headline 2). Inside:
- **SIDE family is cleanly pinned**: `g_LocalPlayerSide == 0` selects the
  confederate pair (`winc.smk`/`losec.smk`); else the union pair
  (`winu.smk`/`loseu.smk`).
- **WIN-vs-LOSE sub-selection is genuinely unpinnable this pass — STOP and
  report**: the decompiled source computes `bVar2 = g_LocalPlayerSide ==
  local_4`, but raw disasm (`458ec0`–`458ed1`) shows `local_4` is a 4-byte
  stack slot the function's own prologue (`subl $0x4,%esp`) reserves and
  **never writes** before reading it via `subl (%esp),%ecx`. This is either
  a latent bug/UB in the shipped 1997 binary (the value is whatever
  happened to be left on the stack by `campaign_FinishBattle`'s own
  preceding calls — `004d2d10` (`458d4a`), the Win32 import `[0x7e1854]`
  (`458d5c`) and `campaign_IsCampaignGame` `00486960` (`458d62`), whose zero
  in every `.CMP` campaign and standalone battle jumps (`458d69 je 0x458e75`)
  past `campaign_CarryoverBattleStats` (`458e65`) and
  `campaign_AutosaveCampaign` (`458e70`); those two run only in the
  vestigial `Data.dat` family, campaign.md "The vestige" and
  `re/export/stage39-evidence/pins-flow.md` headline 2 — genuinely
  path-dependent, not a fixed contract) or evidence the decompiler's stack
  model is wrong here in a way this pass couldn't resolve without runtime
  tracing. **Recommendation for Task 10**: do NOT replicate this read;
  source the win/lose determination from the battle's actual computed
  outcome (`g_BattleVpBySide`/victory-grading machinery, state.md §"Battle
  end, victory grading, VP accrual") instead.

### Corpus reconciliation (306 data rows / 520 filename-slot instances vs. 141 `VIDEO/*.smk` files)

Direct join of every filename referenced across all 306 rows' clip columns
against `iso/CWG2DATA/VIDEO/` (case-insensitive, matching the original's
DOS/Windows-derived case-insensitive filesystem assumption — **the port's
file resolution should be case-insensitive too**, since VIDEO.TXT's own
filenames are mixed-case (e.g. `Ci_ag_1n.smk`) while the shipped files are
all-uppercase):
- **139 distinct filenames referenced**, out of 141 files present (520 total
  filename-slot instances — `sum(#Clips)` across all 306 rows — many names
  reused across several UNITTYPE/TERRAIN rows that share a fallback clip,
  e.g. `Ca_ff_1n.smk`). (Fix round: an earlier pass of this join scanned only
  columns 6–11 (6 filename slots) instead of each row's true width (up to
  column 13, 8 slots), silently dropping the 7th/8th filename on every row
  with `#Clips` > 6 — that's exactly where `Ci_fg_7r.smk`/`Ui_fg_7r.smk`/
  `Ui_fg_8r.smk` live, wrongly flagged "orphaned" below by the undercount.
  Scanning each row's actual field count fixes it.)
- **1 referenced file is genuinely missing from the corpus**: `Us_eg_2o.smk`
  (rows 276–278, SIDE=union UNITTYPE=specialist ACTION=`Eat arty shell`,
  all 3 TERRAIN buckets) — only `US_EG_1O.SMK` ships. **De-fanged (Stage 7
  Task 8 review): those rows are ACTION=4, which no live call site ever
  queues (see the dead-data note above), so the missing file is UNREACHABLE
  in the shipped original** — the `video_PlayQueuedClips`
  abandon-remaining-queue behavior can't trigger through this row in
  practice. Still a citable shipped-content gap, and the port's
  skip-bad-clip-and-continue defense (Task 8's builder + Task 9's resolver)
  stands as general robustness rather than a bug-for-bug necessity.
- **3 files on disk are never referenced by any VIDEO.TXT row**: `intro1.smk`/
  `intro2.smk` (correctly out of scope — those are the title-sequence clips,
  played by `main_RunIntro`/`video_PlaySmkByName` directly, not through the
  combat clip table) and `ud_eg_2o.smk` (an orphaned combat-clip asset —
  likely a superseded variant or cut content; safe to leave unported).
  `ci_fg_7r.smk` (row 45) and `ui_fg_7r.smk`/`ui_fg_8r.smk` (row 198) ARE
  referenced — an earlier pass of this join wrongly listed them as orphans.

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

**Cursor ids (Stage 50, #183).** A screen stores a cursor *id*, not a frame. `input_LoadCursors` registers
45 `{id, frame}` defs (`44f4cf..44f78f`; ids 0x11/0x12 twice, ids 0x0d/0x0f/0x10 on frame 0);
`input_FindCursorDefIndex` (`0044e8b0`) takes the first match or def 0, and `input_OnMouseMove`
(`44e516..44e527`) draws that def's frame. The port's table is `SpriteCursor::frameForCursorId`. The
result screen's ids 0x17/0x19/0x1f/0x21/0x27 (`0042d020`, `[0x583b40]` under UI mode 7) are frames
22/24/30/32/38, one sabre drawn in indices 192..196, so it takes each outcome art's colours (steel and
gold; near-black on REBDEF). The campaign end's `004019b0` writes the same five ids by grade and side
(`401a7a..401ae5`), and `004015f0` hides the sprite cursor at WM_CREATE (`40168a`) until its first
WM_PAINT (`4016ca`). Evidence: `re/export/stage50-evidence/pins-s50-screens.md` §1.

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

## Stage 7 Task 10: event-WAV + endgame-SMK micro-pins

### A1/A4 — `audio_PlayEventWav`'s event-id switch is DEAD in the shipped binary

Exhaustively traced, decompile + raw `objdump` disasm cross-check (not
decompiler-trust alone — every claim below is address-cited):

- `audio_PlayEventWav` (`004afb20`) has exactly **one** caller anywhere in the
  exe: `audio_SpeechCommand` (`004b09c0`), confirmed by both `callgraph.txt`
  and a raw-disasm scan for `call.*4afb20` (4 call sites, all inside
  `004b09c0` itself — `4b09f8`/`4b0a1e`/`4b0aea`/`4b0c0d`).
- `audio_SpeechCommand` itself has exactly **three** call sites in the whole
  exe (raw-disasm-confirmed, `call.*4b09c0`: `43cfa5`, `4d2c5b`, `4d2c99`):
  1. `state_ExitPhase` (`0043cf70`), phase `0x3e0` only: `audio_SpeechCommand
     (-5)` — a mute-flag CLEAR, never a play.
  2. `FUN_004d2c40` (`004d2c40`), the **"&Music"** menu toggle's handler
     (menu id `0x9c65`, verbatim `re/export-resources/menu_106.txt:23` —
     corrects an earlier reading of this row as "Speech"; menu.md's own
     "0x9c63/4/5 | Video Clips / Sound Effects / Music" row was already
     right). Toggling Music OFF→ON calls `audio_SpeechCommand(-2)`
     (replay "whatever event fits the CURRENT phase") — toggling OFF calls
     `audio_StopSpeech()` directly, not through the event system.
  3. `FUN_004d2c80` (`004d2c80`), the army-accent-variant radio buttons
     (menu ids `0x9c89`-`0x9c8b`, setting `DAT_005f3e04` to 0/1/2): calls
     `audio_SpeechCommand(-1)` — replay whatever was last played.
- `audio_SpeechCommand`'s own `param_1>0` branch (an explicit positive event
  id) is never exercised by any of the three callers above — none passes a
  literal positive id anywhere (raw-disasm-confirmed at each call site).
- The phase→event-id switch (`param_1==-2`/`-3` branches) maps phase ranges
  to `cmdtent`/`casrpt`/`camp1`/`camp2`/`eog`/night, matching the filenames'
  own obvious intent — but it is reached ONLY from caller 2's Music-toggle
  edge (`-2`), replaying whatever event fits the phase active AT THE MOMENT
  OF TOGGLING, never on actually entering Command Tent (menu `0x9c74`),
  Casualty Report (`0x9c95`), or Objectives Report (`0x9ca1`) — all three of
  which call `state_ChangePhase()` directly with **zero** audio call
  (menu.md's own rows for these three items, re-confirmed this pass). The
  `-3` branch (a second, near-identical phase switch, used for the
  day/night `scrl1`-vs-`night1`/`night2` coin-flip) has **zero** live
  callers at all — fully dead, not merely under-reached.
- `objectiv.wav`'s id (`0x96`=150) never appears as a literal anywhere in
  the binary and is not a case target of the `-2`/`-3` phase switch either
  — unreachable via any call chain, dead even relative to the other event
  ids above.
- **night2.wav is unreachable even within the dead code.** The one
  live-reachable-in-principle branch (`-2`, gated behind the Music-toggle
  edge) does a straight `if` on the turn-schedule day/night flag and only
  ever picks `night1` (`0x8c`); the 50/50 coin-flip between `night1`/
  `night2` lives in the `-3` branch, which (above) has zero callers.
- **None of the streamed event WAVs exist in the shipped product.**
  `cmdtent`/`casrpt`/`objectiv`/`night1`/`night2`/`camp1`/`camp2`/`eog`/
  `intro`/`scrl1a`-`scrl5h` (19 filenames total — 10 scrl variants + the 9
  named singles; `s_*_wav_004fb*` strings; count corrected in the Task 10
  spec review) are absent from `iso/CWG2DATA/SOUND/` (63 files, all
  unit-action effects) AND from a fresh `hdiutil attach` mount of the actual
  retail `CivilWarGeneral2.ISO` (113 WAVs there — the 50 extra beyond the
  repo's extraction are all `MUSIC/`/`HISTORY/` bonus-disc files, none of
  the 19).
  Cut content, not an extraction gap. `intro.wav` is presumably superseded
  by the shipped `INTRO1.SMK`/`INTRO2.SMK` movies.

**Net: cmdtent.wav/casrpt.wav/objectiv.wav are NOT wired to Command
Tent/Casualty Report/Objectives Report opening in this port.** No citable
trigger exists (the code path is dead) and the assets don't exist in any
available corpus (repo extraction or retail ISO) — wiring a screen-open
call site here would be inventing behavior with nothing to cite, the same
standard the six dead voice-ack helpers (Stage 7 Task 5, above) and dead
`ACTION=4` video data (Stage 7 Task 8, above) were held to.

### The REAL, live per-turn ambience cue (Dawn/Dusk/Night) — supersedes the "night flip" ask

`state_AdvanceTurnCampaign` (`004bf710`, the actual END-TURN path
`input_ApplyEndTurnCommand` reaches, state.md's End-check lane) reads
TURNTIME.TXT's own column-2 raw value for the current `g_TurnScheduleIndex`
row (`*(int*)(&DAT_007d0d20 + g_TurnScheduleIndex*0x14)`, the SAME
`g_TurnTimeTable`/stride/offset `docs/formats/scf.md`'s "TURNTIME.TXT
second-column correction" and `loader.tsv`'s `g_TurnTimeTable` row already
pin) and, for values 1/2/3, fires a **cached-SFX one-shot**
(`audio_StartSample`, `004af510` — the OTHER audio mechanism, not the dead
streamed-speech path above) — args recovered via raw disasm at
`4bfd0e`-`4bfd23` (the decompile drops them, `state_AdvanceTurnCampaign.c:208`
renders a bare `audio_StartSample();`):

| column value | `audio_StartSample(id, loop)` | SOUNDFX.TXT row `id` (file order, misc bucket) |
|---|---|---|
| 1 | `(2, 1)` | row 2 = `Night.wav` ("Night (Both players, start of each night turn)") |
| 2 | `(0, 1)` | row 0 = `Dawn.wav` ("Dawn (Both players, start of Dawn turn)") |
| 3 | `(1, 1)` | row 1 = `Dusk.wav` ("Dusk (Both players, start of Dusk turn)") |
| 0 (all other rows) | — | no cue |

Row-index confirmation: SOUNDFX.TXT's own first three DATA rows (after the
17-row legend, av.md's existing parsing rule), in file order, are literally
`Dawn.wav`/`Dusk.wav`/`Night.wav` with the inline comments quoted above —
matching `audio_StartSample`'s own id argument positionally (av.md's
established "id passed downstream is the matching ROW INDEX" rule, already
proven for rows 3/4=Butpress/No_sir). **All three files ship** (unlike the
16 above). The shipped TURNTIME.TXT's real data checks out semantically:
row 0 "3:00"→1 (Night), row 1 "6:00"→2 (Dawn), rows 2-25 "7:00"-"18:30"→0
(ordinary daytime, half-hour steps), row 26 "19:00"→3 (Dusk), rows 27/28
"20:00"/"24:00"→1 (Night).

This is the mechanism the port wires for the "night flip" ask — live, code-
exact, asset-backed — in preference to the dead/unshipped `night1.wav`/
`night2.wav` pair above. Port: `gamedata/turn_schedule.h`'s
`turnScheduleCueRow` (the column→row translation) +
`gamedata/soundfx.h`'s `kSoundFxDawnRow`/`DuskRow`/`NightRow` (the row
constants, same convention as the existing `kSoundFxButpressRow`/
`kSoundFxNoSirRow`) + `BattleScreen::playTurnScheduleCue` (fired once per
full turn, on `EndHalfResult::turnAdvanced` — see that method's own citation
for why once-per-turn rather than replicating the original's own
twice-possible unconditional per-half read).

### A2/A3 — Endgame SMK: win/lose (already pinned), presentation mode, and the toggle

Re-verified `video_PlayEndgameSmk` (`00458ec0`) directly this pass, no new
reading needed for the SIDE half (already pinned above, "Endgame clip
selection"): `bVar2 = g_LocalPlayerSide == local_4` where `local_4` is a
never-initialized stack slot — raw-disasm-reconfirmed, `sub $0x4,%esp`
reserves it, nothing writes it before the read. SIDE alone
(`g_LocalPlayerSide==0` → confed pair) is code-solid; WIN/LOSE is not — port
sources it from `BattleGrade` instead (unchanged recommendation). NOTE the
DRAW case: the original's selector is a bare win/lose boolean with no third
state, so a Draw grade has NO pinned movie — the port maps Draw→the LOSE
movie as a flagged, unpinned judgment (see `battle_screen.h`'s comment at
the `endgameSmkName` mapping; revisit only if a future pass finds a real
draw branch).

**Presentation mode — confirmed reuse of the existing seam, no extension
needed.** `video_PlayEndgameSmk` calls `video_PlaySmkByName(name, 0, 1)`;
`video_PlaySmkByName` (`00404670`) itself calls `video_EnterVideoMode(1)` →
`loader_ResolveDataFile(name,7)` → `video_PlaySmkFile` →
`video_ExitVideoMode(1)` — the IDENTICAL contract (same `param_1=1`
grayscale flag) `video_PlayQueuedClips` already uses for combat clips, per
this doc's own "video-mode contract" section above. `video_PlaySmkFile`'s
own native-centered-unscaled render (already documented) is caller-agnostic
— it reads the clip's OWN stored width/height, not a caller-supplied size.
The port's `playSmk(..., nativeSize=true)` (`smk_player.h`) already reads
`SmkVideo::width()`/`displayHeight()` dynamically per file, so `ctx.playClip`
is reusable AS-IS for the endgame movie; no seam change needed. (Actual
pixel dimensions of `winc`/`losec`/`winu`/`loseu.smk` were NOT independently
verified this pass — see corpus note below; moot given the dynamic-size
contract.)

**Toggle — confirmed asymmetry.** `video_PlaySmkByName`'s only gate is `if
(DAT_005e0668 == 0)` — `g_VideoForceDisabled`, the `-v` command-line DEV
flag (already pinned, "The `&Video Clips` toggle" section above). The
player-facing `&Video Clips` checkbox (`g_VideoClipsEnabled`) is NOT
consulted anywhere in this call chain — it only gates
`video_PlayQueuedClips` (combat clips). The port has no `-v`-equivalent
dev flag, so the endgame movie call site is unconditional (always attempts
to play, `ctx.prefs->videoClips` NOT checked) — matching a normal
(non-`-v`) launch of the original exactly.

**Corpus: the 4 endgame SMKs are absent, same as the event WAVs above.**
`winc.smk`/`losec.smk`/`winu.smk`/`loseu.smk` are not in `iso/CWG2DATA/
VIDEO/` (141 files, none of the 4) nor in a fresh mount of the retail
`CivilWarGeneral2.ISO` (also exactly 141 `.smk` files, byte-identical
filename set). They are out-of-VIDEO.TXT-table hardcoded strings (this
doc's own "endgame trigger (video)" module-span row, above), so — unlike
the event WAVs — the TRIGGER is real code (`campaign_FinishBattle`
calls `video_PlayEndgameSmk()` unconditionally, though `00458d30` itself is off
the live battle end, pins-flow headline 2); only
the four asset files themselves are missing. The port's call site is wired
regardless (same skip-continue-on-missing-file defense every other clip
already has) — silently inert in this corpus today, not fabricated.

### D — attacker-retreat notice text (micro-check, resolved)

Independent of the above: `combat.md`'s own retreat-notice pin ("State 1
(retreat): shows 'Sir, the defender's men have given up their ground.' via
`FUN_00483e50`") is for ONE hardcoded string, shared by every caller of the
underlying morale-check state machine (`combat.md`'s own three-caller table:
`f_attacker_normal_morale_check`/`f_morale_level_defend`/
`f_defender_stand_fast_check`) — no attacker-worded variant exists anywhere
in the string table (`re/export-resources/string_2.txt:26`, one entry). Since
`0048e740`'s own second (attacker-side) morale check — ported in
`30a5663`'s fix round, `AttackResult::attackerOutcomeKind` — reaches this
SAME shared machinery, the original genuinely shows the defender-worded
text even when the ATTACKER is the one who broke. The port's
`battle_screen.cpp:presentAttackResult` previously gated this modal on
`result.defenderRetreated` alone; fixed to also fire on
`attackerOutcomeKind` ∈ {`kRout`, `kRetreat`}, reusing the SAME string
(bug-for-bug faithful, not a new message).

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
  `audio_StartSample`'s own bounds guard silently rejects every call. See
  the SOUNDFX.TXT semantics section above for the per-base action table,
  the raw-disasm citation, and (fix round) the complete `audio_PlayUnitSfx`
  caller census proving every SOUNDFX.TXT Action code 0–7 has a live
  substitute somewhere in the exe — including move (Action 0) and rout
  (Action 2), both found at `state_ExecuteMoveOrder` (`0045c1e0`) in the fix
  round after an args-dropped decompile hid them from the first pass.
- `FUN_004b79b0`'s predicate reading, recovered directly from its own body
  this pass, sits in tension with orders.md/sweep.tsv's `alive/selectable`
  framing for its other call sites (see the caller-census section above) —
  flagged for the state/orders lane to reconcile, not resolved here.
- Whether the `AIL_*sequence*` (MIDI) path is ever reached (no sequence-load
  call found; handle `004fbae8` origin unknown).
- The command-letter vocabulary of `input_ProcessCommandQueue`'s dispatch:
  the switch shows 13 visible cases — `A B C D E F G K M R T X Y` (only `'A'`
  read closely); full decode is Stage 6 work — it defines the
  savable/replayable action set.
- `00416c10` (mainclik) — a large click-path helper left as a span tag;
  heavy pointer indirection, not characterized.
- **RESOLVED (Stage 7 Task 10)**: `video_PlayEndgameSmk`'s win-vs-lose
  sub-selection reads an uninitialized stack local (see Endgame clip
  selection above) — genuinely unpinnable without runtime tracing (re-
  confirmed this pass, raw-disasm). Not replicated: the port sources
  win/lose from `BattleGrade` instead (`BattleScreen::endgameSmkName`), per
  this file's own "A2/A3" section above.
- **NEW (Stage 7 Task 7), unresolved**: `0048aba0`'s first `Attacker-fires`
  queue call uses the defender's hex (`g_ComboDefenderHex`) where the other
  three do_the_combat wrappers use the attacker's own hex
  (`g_ComboAttackerHex`) for the identical action — asymmetry confirmed
  directly off the decompile, not chased further (bounded dig); Task 8
  should treat it as `0048aba0`'s own real behavior, not a bug to "fix".
- **NEW (Stage 7 Task 7), flagged for the combat lane**: `combat.md`'s prior
  text describes `00497760`/`00498990` as `00498be0`'s (`combat_DrlResolveRetreatOrDestroy`)
  "own callers" — `callgraph.txt` does not support this: all three are
  called directly and independently by each of the four do_the_combat
  wrappers (`0048aba0`/`0048c510`/`0048dee0`/`0048e740`), not nested under
  one another (`00498990` does additionally call `00497760`). Named this
  pass as `combat_DrlExecuteRetreatOrSurrender` (`00497760`, `probable`) and
  `combat_DrlRelocateComboUnit` (`00498990`, `tentative`) based only on what
  tracing their `video_QueueCombatClip` call sites required — their full
  relationship to `combat_DrlResolveRetreatOrDestroy`'s own tri-state outcome
  and to `combat_DrlRoutCheck`/`combat_DrlRetreatCheck` is left for the
  combat lane to reconcile.
