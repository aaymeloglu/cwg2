# Stage 53 lane "result" pins: the result screen's side in hotseat (#259), the sweep's flights (#261)

Globals as in `pins-s48-shell.md`: `g_CampaignSideFlag` = `[0x4ed15c]`, `g_CurrentPlayer` = `[0x5f3164]`,
`g_CurrentPhase` = `[0x5f3dc0]`, `g_ScenFirstPlayer` = `[0x4ec188]`, `g_IsSecondHalfOfTurn` = `[0x5f4958]`,
`g_GameType` = `[0x5f4e70]` (3 = hotseat).

## 1. The flag when the result screen reads it (#259)

Readers on the result screen (0x3d7):
- `0042d020` WM_CREATE: `42d0ad` `00430da0` (the grade), then music `42d0cc` (ids 8/10 for flag 0, 9/7 for flag 1,
  11 a draw), art and cursor `42d14c`, `42d1ce` (`[0x583b40]` 0x19/0x17 flag 0, 0x1f/0x21 flag 1, 0x27 a draw).
- `004306e0` WM_PAINT, `430ba3` (behind `430b93 cmp [0x5f3dc0], 0x3d7`): the outcome sentence.
- `00430fc0` (the outcome label, called from `004306e0`): `430fde`, `431047`, `4310e0`,
  `431149` (case 5, `cmp [0x4ed15c], 1`). Case 1 / 5 give "Major
  Victory" (`[0x5e0e70]`) or "Major Defeat" (`[0x5e12a0]`) by flag, cases 2 / 4 "Minor Victory" (`[0x5e0e68]`) or
  "Minor Defeat" (`[0x5e129c]`): the label is the flag side's.
- `00430da0` itself reads no side: it grades side 0's VP (`g_BattleVpBySide`, the first of the pair). Its early-finish
  arm calls `00475680` with 0 and 1 (`430e94`, `430ea1`), side-absolute.

So the tier is side 0's and every side-keyed output picks by the flag. The port grades from a side
(`computeBattleOutcome(vp, side, ...)`, a mirror for side 1) and keys art, music, cursor and text on
`ReportInputs::side`: equivalent when both are the flag.

When the flag is read. `004c0800` (`state_EndBattleAndAdvancePhase`) has two callers (`--xref 4c0800`): `4c07f0`
inside `004c0750`, and `4bf88a` in `004bf710`. `004c0750` has one caller, `4bf80f`. `004bf710`:
- `4bf7c7` phase 0x3a0: phase := 0x3a1, `[0x5f4958]` = 1, current := the non-first player (`4bf7f0` / `4bf7f7`),
  jump to `4bf856`. No end check before the flip.
- `4bf803` phase 0x3a1: `004c0750` (`4bf80f`) with current = the second-half player: `004c08b0(cur, 1)`
  (`4c0784`, current side empty), `004c08b0(cur, 0)` (`4c0798`, the other side empty), then the turn limit behind
  `[0x5f4958] == 1`; any of them -> `4c07f0` `004c0800`. Ended (`ebx` != 0) -> `4bf856` with no flip. Not ended ->
  turn++, current := first player (`4bf825`), phase 0x3a0.
- `4bf856..4bf864`: hotseat -> flag := current.
- `4bf869..4bf88a`: `004c08b0(current, 1)` (current side empty) and not already ended -> `004c0800`.

`004c08b0(s, 1)` returns 1 iff no record of side `s` has `+0xac != 3`; `(s, 0)` iff no record of another side has
(decomp `004c08b0`). After a 0x3a1 advance (current := first player), `004c0750` has just returned 0, so both sides
have records and `4bf869` cannot fire. Hence every end runs `004c0800` with current = the second-half player, and in
hotseat the flag was written to that player (by this call at `4bf864`, or by the half start before it). The 0x3a1
re-entry from a sweep delete (`46c810` -> `004bf710(0)`) is the same: `004c0750` with the swept side current, which
is the second-half player. The 0x3a0 re-entry (deviation 2) flips to the survivor, the second-half player, and
writes the flag before handing the half on. The original does not end there (deviation 2); the port does, and takes
the flag the original holds at that point, the survivor's: a port choice inside the deviation.

Result. Vs the computer (and with both sides AI): the picked side, `playerSide`. Hotseat: `1 - firstPlayer` for
every end. The port's own end points do not all have that side current: `finishEndTurn` tests before its flip
(`checkBattleEnd`, the ending side current), so an end found at the first player's End Turn, or a first-player board
exit (`onBoardExitModalDismissed`), has the first player current, and a sweep end has the swept side current. Port:
`BattleScreen::resultSideFlag()`, read once at the grade (`gradeBattle` -> `endSide_`), and used for the grade, the
early-finish direction, the weapon settlement, the campaign column and `ReportInputs::side`. The column and the
settlement are side-absolute, so only the screen changes.

Player example (hotseat, Confederates first, VP 5/1): the Confederates destroy the last Union unit. The original's
End Turn flips to the Union, writes the flag, finds the Union empty and ends: UNONDEF.LBM, music 9, cursor 0x1f,
"The Union has suffered a Major Defeat". Before this stage the port showed the Confederate win (`playerSide` 0).

`004019b0` (named on the issue) is not this screen: its one caller is `004016ac` in `004015f0`, the campaign end
(0x3db, `re/notes/state.md` "Campaign end"), reached only in a campaign, which is never hotseat. No change.

Port bound: a `004bf710` call in a phase that is neither 0x3a0 nor 0x3a1 (`4bf803 ... jne 4bf856`) flips nothing and
can still reach `4bf88a` with the flag the current player. The port has no such call (its end points are End Turn,
the sweep and the board exit), so it is not modelled.

Other `g_CampaignSideFlag` readers listed on the issue (`004b7a40`, `004d9180`, `00434300`, `00432570`,
`0044c7e0`, `004c4860`) do not feed 0x3d7.

## 2. The sweep's flights after the handover (#261)

`004bf710`: the handover box `4bfe9c` (`00483e50`, modal, call at `4bfea1`; shown per `4bfd64..4bfda0`), then
`4bfecf..4bfede` `00497f60(current)`, the sweep. Each flight in it (`00497760`, `pins-rout-body.md` §4) centres the
camera (`004b7660`) and, when the executor runs (`497d45..497d68`), plays the Rout voice (`0045c1e0`, `45c3e0..45c3f3`)
and only then raises its notice (257, §4 step 10). So the flights' camera and voice follow the handover's dismissal.

Port: the sweep's flights (`RoutedRallyResult::routFlights`) are queued as a non-box entry behind the handover and
before the notices (`QueuedModal::flights`, `runQueuedFlights`). Port bound (as in `presentAttackResult`): every
flight's presentation comes before every notice, not interleaved per unit. With no handover (a sweep end on an AI
half) the entry runs as soon as it reaches the front: after the ending side's arrivals box, or at once.
