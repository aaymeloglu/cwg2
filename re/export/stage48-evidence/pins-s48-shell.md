# Stage 48 lane A pins: hotseat side keys, day music, the #83 handover, the retreat Rout voice

Globals: `g_CampaignSideFlag` = `[0x4ed15c]`, `g_CurrentPlayer` = `[0x5f3164]`, `g_GameType` = `[0x5f4e70]`
(3 = hotseat), `g_CurrentPhase` = `[0x5f3dc0]`, `g_NetPlayerCount` = `[0x4f2784]`.

## 1. g_CampaignSideFlag (#253, #159)

Writers (decomp grep, `g_CampaignSideFlag =`):
- `004d72d0` (standalone START) and `004d8290`: `= [0x506f04]`, the side picked at setup (`004d7fb0` writes both on
  a side click). `0045a550` (campaign start): `= [0x503bfc]`, the campaign side. `0040a990`: a save's value.
  `004d76a0`: 2 (outside a battle).
- `004bf710` `4bf856..4bf864`: `cmp [0x5f4e70], 3; jne; mov eax, [0x5f3164]; mov [0x4ed15c], eax`. In hotseat the
  flag is the current player from every half start on. The scenario load runs `004bf710(0)` too (`00405080`,
  `004057a0`, `0040bfa0`: phase 0x3a1, turn 0, current player flipped, so `004bf710` lands on turn 1, the first
  player), so the first half is covered.

So: vs the AI (and with both sides AI) the flag is the picked side, `playerSide`; in hotseat it is the current
player, `state.currentSide`. Port: `BattleScreen::campaignSideFlag()`.

## 2. Overlay side keys (#253)

- **Armory, 0x3da** (tent hotspot 0x69 and Ctrl-W 0x9cd8): every side read is `[0x4ed15c]`: money `4cc30c`
  (`7d0fa8[flag]`, `004cc300`), stock `4cdf71` (`004ae460(flag)`), purchase `4cf5bf` (`004cf560`), lists and labels
  `4cc565`, `4cca60`, `4cce63`, `4cd2b3`, leader rows `4cd473`. Key: the flag. Port `openArmory` took `playerSide`:
  in hotseat on the second player's half it showed the first-picked side's army and money.
- **Ctrl-W gate, 0x9cd8** (`004d03b0` `4d22e4..4d22fd`): `g_EditorMode == 0`, then `00486980(1)`:
  `486980..486994`: `[0x4f2784] == 1` (single player) and `[0x4ed15c] != [0x5f3164]` -> 0; else `004869b0(1)`. The
  same two tests as the tent's menu command 0x9c74 (`4d0a7e..4d0a9b`, `commandTentMenuRefused`). The port tested
  only `aiControlsCurrentSide()`: equal vs the AI and in hotseat, but with both sides AI it refused side 0's half,
  which the original opens when the picked side is 0 (the flag test passes and `004869b0` passes side 0's half,
  deviation 30's reading).
- **Casualty report, 0x3dc** (`0042cdd0` WM_CREATE, `004306e0` draw): no side read in the 0x3dc path. `004306e0`'s
  only `[0x4ed15c]` read is `430ba3`, behind `430b93 cmp [0x5f3dc0], 0x3d7` (the endgame). `42cdd0..42d020`: none.
  No change: the port's mid-battle report reads no side either (`ReportScreen::backdropArtName`/`musicTrack` return
  before `side` for `kMidBattle`).
- **Objectives, 0x3e0** (`0043cce0` case 0x3e0: `ai_FormatGameDate`, music id 2; the briefing draw `004493b0`,
  `00449550`, `004496e0`, `00449750`): `449000..449e00` reads neither `[0x4ed15c]` nor `[0x5f3164]`. No change.

Out of scope (hotseat endgame): the result screen keys its art and music on the flag (`004019b0:63/97`, `0042d020`),
and its text (`004306e0:179`, `430ba3`); at a hotseat battle end the flag is the player whose half `004bf710` last
started, while the port keys the grade and art on `playerSide`.

## 3. Day music (#159)

- `004aff50`: `if (id == g_CurrentMusicId) return;` comes before the remap. Then id 0x13 with Historical
  (`[0x5f3e02] == 1`) -> `(g_CurrentPlayer == 0) + 0xf` in hotseat, else `(g_CampaignSideFlag == 0) + 0xf`. Each call
  plays one tune of the family; `DAT_004fbb20` is the one rotation counter, bumped per call for a multi-tune id.
- `004afef0` (`audio_MusicIdlePump`): when the stream has ended, `g_CurrentMusicId = 99999; audio_PlayMusicId(old)`.
  So the remap runs again at every tune end, on the current player at that moment.
- `0043cce0` cases 0x3a0/0x3a1: id 0xe when TURNTIME column 2 is 1 (night), else 0x13. `004bf710` calls it at
  `4bfc9c` on every half start.

So in hotseat: a half start in the same period leaves the tune playing (same id); the next tune, chosen when it
ends, is from the new current player's family, at the next rotation position. A period change, the battle's entry
and the return from an overlay (whose own id replaced 0x13) re-pick at once, on the current player. Vs the AI the
flag is the picked side: unchanged.

Port: `MusicPlayer` plays a family as a list. `campaignSideFlag()` keys the list. A half start in the same period
calls `MusicPlayer::continueWithList`: the playing entry finishes, then the list goes on in the other family at the
next index (the two Historical day lists have the same shape, six entries, tune and Silence alternating; the
shared counter is the shared index). A period change, entry and overlay return keep `playList`.

## 4. The handover on a sweep that empties the side (#236)

`004bf710` after the flip (`4bf7c7..4bf850`) and the flag write (`4bf856`):
- `4bf86b` `state_CheckSideHasLivingUnits` (both sides still have units here), then the night reload
  (`4bfc26..4bfc50`), `render_LoadMainScreen` (`4bfc57`), music (`4bfc9c`), the turn-schedule cue (`4bfcee..4bfd1e`).
- The handover, `4bfda6..4bfe9c`: `"%s Commander: ..."` for `[0x5f3164]`'s side name, `00483e50(0x78, ...)` at
  `4bfe9c`. Shown iff (`4bfd64..4bfda0`) `([0x5e069c] && [0x5f3de4] == current)` or (`00486e00()` vs-AI type and not
  `4c0a10()` autoplay) or (not net and not a vs-AI type). Single player: vs the AI only on the human's half (and never
  with both sides AI, autoplay); in hotseat on every half. The port shows it every half and the AI driver dismisses it
  unseen on the AI's half (`dismissIncomingHandoverModal`), the same audience.
- Then `4bfecf..4bfede`: `[0x4ed160] == 0` -> `00497f60(current)`, the sweep. Its 00497760 notices, and the delete
  that empties the side (`0046c670` -> `004bf710` re-entry, which ends the battle without a second handover: the
  `iVar7 != 0` path skips `LAB_004bfbe6`'s body).

Before all of this, at the top of the same call, the ending side's `004c0070` arrivals ran (`4bf72d`: `[0x4ed160]`
is still 0 then; the sweep's delete sets it later).

So with a human swept side: the ending side's arrivals, the reload, music and cue, the handover, the sweep's notices,
then the end. With an AI swept side: no handover. The port's #83 path returned before the period art, music, cue,
the ending side's arrival notice and the handover; it now runs the same half start and queues the arrivals, the
handover when the swept side is not AI-controlled, then the notices, then the report.

## 5. The Rout voice on 00498be0's retreat move (#235)

- `00498be0` found branch -> `0044d710` (call at `498fc0`) -> `0045c1e0(unit, dest, 0, 1, 1, &tmp)`
  (`44d780..44d78b`: `push eax(&tmp)` param_6; `44d783 push 1` param_5, the no-MP-debit flag; `44d785 push 1`
  param_4; `44d787 push 0` param_3; `push ecx(dest); push edx(unit)`), so param_4 `fleeing_unit`
  (`[esp+0x638]`, read at `45c38a` and `45c3e0`) = 1, pushed at `44d785`.
- `0045c1e0`: `45c2b9` `0045d600` builds the path, count at `[esp+0x10]`; `45c37f cmp [esp+0x10], 1; jle 45cb36`
  skips everything below for a path of one entry or none. `45c38a`: fleeing != 0 skips the attacking-an-enemy
  branch. `45c3d4` `004b79b0(unit)` (visibility); `45c3e0..45c3f3`: `push 0; push (fleeing ? 2 : 0); push unit;
  call 004aeff0`: voice action 2, Rout.
- `004b79b0`: 1 at once when the no-fog byte `[0x5f3dfb]` is 0; the port has no fog (orders.md: approved all-visible
  model), so always visible, as Stage 44 reads it for `00497760`'s flight.
- The path: the found hex is a neighbour of the search origin; the port moves straight to it and computes no path,
  so it takes the count as more than one (the port bound `retreatOrDestroy` already states).
- Every found-branch slot (outcome 1 retreat and 2 rout) takes this move. A routed slot then runs `00497760`, whose
  flight plays the voice again (`497d68`, Stage 44). Callers: the ranged and short wrappers through
  `resolveDefenderMorale` (`attack_steps.cpp`) and the melee wrappers' `resolveDefenders` (`melee_resolution.cpp`).

Port: `AttackResult::retreatMoves` records each found-branch move's unit; the presenter plays the Rout voice for each
before the flights. Port bound: across several defender slots the moves' voices all come before the flights' rather
than interleaved per slot (as the notices already are).
