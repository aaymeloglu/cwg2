# Stage 43 pins: the early-finish direction (#211)

## Headline

- **`00475680(s)` is the elimination test without its status filter.** `00475680(s)` asks whether the
  roster holds any record of side `s`. The elimination test `004c08b0(s, 1)` scans the same table,
  bound and `+0xb4` field, and adds a `+0xac != 3` filter. Nothing live stores 3 there (#91). (bytes)
- **So a side the original has just declared eliminated gives `00475680 == 0`.**
  - `00430da0` runs only at the 0x3d7 WM_CREATE, and every live entry to 0x3d7 passes `004c0800`.
  - `004c0800` fires on an elimination (`004c08b0`) or on the turn limit, and the turn limit is never early.
  - On an early end, therefore, `a0`/`a1` pick the survivor, the same side as the port's `winningSide`.
  - Stage 39 reached the same conclusion in `pins-flow.md` headline 5; this pass confirms it from the bytes.
- **#211's example cannot happen.** A pending reinforcement is a roster record. It keeps its side alive
  in `004c08b0`, and also in the port's `sideHasLivingUnits`, so no elimination fires while one is due.
- **The one difference: both rosters empty when `00430da0` runs.**
  - Original: `a0 = a1 = 0`, so there is no nudge and no ×1.25/×0.75 scaling. (bytes, `430e94..430ec8`)
  - Port: `checkBattleEnd` returns `kOwnEliminated` with `winningSide = 1 − currentSide`. That nudges the grade and
    scales the money toward the side that was not acting.
  - The case comes mostly from deviation 6 (#91), where the original would keep the battle going. Recommendation
    for the coordinator: give no nudge when both sides are empty. This is a coordinator call, not settled (§5).
- **Measured: never exercised.** Instrumented headless runs played 251 campaign battles and 426 standalone battles.
  All 677 ended on the turn limit, with no elimination and no early end, so this set makes no comparison at all
  (§6).

## 1. `00475680(side)` in full (bytes `475680..4756b5`)

- `ecx = 0`; `if [0x7d0bd8] (g_NumUnits) <= 0 → return 0` (`475682..475688`).
- `edx = [0x7d0fc0] (g_UnitDataTable) + 0xb4`; compare `[edx]` (record `+0xb4`, side) with the argument; match →
  `return 1` (`47568a..47569c`, `4756b0`).
- Stride `0xf8`, bound `g_NumUnits` re-read each pass (`47569e..4756ab`). No match → `return 0`.
- **No skip of any kind.** It reads no status (`+0xac`), no men (`+0xbc`) and no placement field.
  - A removed unit is not skipped; it is simply gone. `0046c670` deletes the record, shifts the table down and
    decrements `g_NumUnits` (combat.md:8932).
  - A unit at 0 men from casualties alone counts (deviation 6, #91).
  - A reinforcement not yet arrived counts: reinforcements are roster records placed by `004c0320` (orders.md:1575ff;
    "a pending reinforcement … counts as a record", orders.md:3277). (decomp, notes)
- Callers (`--xref`): only `430e96` and `430ea3`, which are `push 0` (`430e94`) and `push 1` (`430ea1`).

**`004c08b0(s, mode)` for comparison** (bytes `4c08b0..4c090b`). It uses the same table, bound and `+0xb4`:
- `mode != 0` returns 0 at the first record with side `== s` and `[rec+0xac] != 3` (`4c08d9..4c08e2`), and 1
  otherwise. So it returns 1 when side `s` is eliminated.
- `mode == 0` returns 0 at the first record with side `!= s` and `+0xac != 3` (`4c08e7..4c08ee`). So it returns 1
  when the enemy of `s` is eliminated.
- Without status 3, `004c08b0(s,1) == !00475680(s)` exactly.

## 2. Every route to 0x3d7, and the table when `00430da0` runs

**Only 0x3d7 runs `00430da0`.** Its one caller is `42d0ad`, in `0042d020`'s WM_CREATE (bytes, `--xref`). The
generic window procedure `0042c660` hands phase 0x3d7 to `0042d020`; 0x3d6, the net exit, goes to `004dcee0`
instead (decomp). So a net end through 0x3d6 never grades.

**What enters 0x3d7.** A scan of `.text` for the immediate `d7 03 00 00` finds every `push 0x3d7` and every
`c7 05` store into `[0x5f3dc0]`. Register writers of the phase are listed in pins-flow.md:149; besides
`state_ChangePhase`'s own stores, the only one is `004b1da5`, which restores a phase saved before 0x3d3, so it only
re-enters a phase already entered.

| Site (instruction) | Function | Live in a battle? |
|---|---|---|
| `4c0895` | `004c0800`: not a campaign, or 651 answered No | yes |
| `4d20c7` | the `0x9ccf` save tail, gated on `[0x4ed168]` (`4d20ba`) | yes, only after `004c0800` |
| `4d05d5` | a second save path (`0040b510` at `4d0565`), gated on `[0x4ed168]` (`4d05c8`) | yes, only after `004c0800` |
| `458ea6` | `00458d30` campaign_FinishBattle | no: its callers run with no battle loaded, except the modem `456fd0` (pins-flow §4) |
| `459a34` | `00459a10`, called only from `00458d30` | no |

`4b3373` also holds the immediate, but it is an assert's line number, not a phase.

`[0x4ed168]` writers (bytes): `405547` (=0, load), `42d0a3` (=0, 0x3d7 WM_CREATE) and `4c0849` (=1, `004c0800`).
`004c0800` has two callers (`--xref`): `4c07f0` (in `004c0750`) and `4bf88a` (in `004bf710`).

**Nothing writes the roster between the trigger and `42d0ad`.** Read in decomp:
- `004c0800`: menus (`004d2d10`), the modal, then the save.
- `state_ChangePhase`'s 0x3d7 arm: `ai_FormatGameDate`, `state_ActivatePhaseScreen`, the phase store and three pumps.
  Their own bodies were not read.
- `42d097..42d0a8` (bytes): writes only `5f4e48`, `4ed168` and `4f0e3c`.

| Trigger | Bytes | `g_CurrentTurn` | Early possible? | Table at `00430da0` |
|---|---|---|---|---|
| A1. Own side eliminated, at the second-half end | `4bf803..4bf80f` → `4c077c..4c078e` | not advanced | yes | own side has 0 records |
| A2. Enemy eliminated, at the second-half end | `4c0790..4c07a2` | not advanced | yes | enemy has 0 records |
| A3. Turn limit | `4c07a4..4c07e9`: `[0x5f4958]==1`, `00470410(...) == g_CurrentTurn`, phase `!= 0x3b1` | `== n` | **no** (`n < n−1` is false) | anything |
| B. New current player eliminated, after the flip | `4bf869..4bf88a` | not advanced on a first-half end; after a second-half end, A has already tested both sides | yes | new player has 0 records |
| C. `0046c670` tail (a delete empties a side) | `46c7e4..46c81c`: nested `004bf710(0)` with `[0x4ed160]=1` | reaches A or B | yes | as A or B (deviations 2 and 3 cover the tail's own defects) |
| D. Modem end | `456fd0 → 00458d30`; packet 10 goes to 0x3d6 (`net.md`) | — | — | not ported: the port has no network |

In every row, units at 0 men that were never deleted, and pending reinforcements, are records. They keep their side
out of A1, A2 and B, so a side that row reports as eliminated has neither. Units still on the map are records too.
The other side may hold any mix.

**Both rosters empty (inference; reachability not pinned).**
- If both sides' last records have been deleted before A1 or B runs, `00430da0` reads `a0 = a1 = 0`.
- Whether a mutual last-unit kill gets there depends on the order of the deletes and on what `46c7f3` reads after
  the first one:
  - if the record that shifts into the deleted slot belongs to the other side, the tail misses (deviation 3), both
    deletes complete, and the end-turn test finds both rosters empty;
  - if the tail notices, the nested `004bf710` reaches 0x3d7 inside the combat call. Win32 delivers WM_CREATE
    synchronously, so the second unit would still be a record and would be favoured.
- The port cannot reproduce that ordering. It has no mid-combat end (#177), and its both-empty state comes mainly
  from deviation 6, which the original never reaches.

## 3. Direction: original against port

| Trigger | Original (`a0`, then `a1`) | Port (`winningSide`) | Same? | Label |
|---|---|---|---|---|
| A1 / B, one side empty | the survivor | `kOwnEliminated` → the enemy (the survivor) | yes | bytes |
| A2, one side empty | the survivor | `kEnemyEliminated` → the current side (the survivor) | yes | bytes |
| A3 turn limit | not early | `kNotEarly` | yes | bytes |
| #83 sweep end, 0x3a1 arm | the survivor | the survivor | yes | bytes |
| #83 sweep end, 0x3a0 arm (port-only end, deviation 2) | the battle goes on | the survivor | intended | deviation |
| Board exit (the port ends at once, deviation 3) | the survivor, when the end comes | `1 − side` (the survivor) | yes | bytes |
| Port-only end by casualties (deviation 6) | the battle goes on | the survivor | intended | deviation |
| **Both rosters empty** | **no nudge, no scaling** | `1 − currentSide` favoured | **no** | bytes (outcome); inference (reachability) |

**Worked example.** A Confederate player is on turn 6 of a 15-turn battle with VP 300 to 200 (ratio 1.5, a Draw).
On their own half, their last brigade and the Union's last brigade both go to 0 men in one melee. The player clicks
End Turn.

- **Port today:** the Confederates are the current side and are found eliminated first, so the Union counts as the
  winner.
  - The result is a **Minor Defeat**.
  - If each side had captured $1,000 of weapons, the Union's becomes $1,250 and the Confederates' $750, before the
    leftover supply is added.
- **Original, if both rosters are empty when `00430da0` runs:** there is no nudge. The result is a **Draw**, and
  each side keeps its $1,000.
- **Original, in this exact case:** casualties alone leave both records in the table (deviation 6), so the battle
  goes on.

## 4. The grade

- **Mirroring is correct.** The original's tier is side-absolute (pins-flow headline 5). `a0` moves it one step
  toward the Confederates (tier − 1, minimum 1); `a1` moves it toward the Union (+1, maximum 5).
  - For a Union player, the port grades Union/Confederate, which mirrors as `6 − T`. The boundaries mirror exactly:
    a ratio of 4.0 is tier 2, and its inverse 0.25 is tier 4.
  - `kFavorsEnemy` with a Confederate winner gives `6 − T + 1`, the mirror of `T − 1`, and the clamps mirror too.
  - The money (`favoured = 1 − side`) matches `fa8 ×1.25`.
- **The gate is the same.** The original tests `g_CurrentTurn < n − 1` and the port `state.turn < totalTurns − 1`.
  Both read the same turn on every original trigger above (bytes, from where `4bf81f`'s increment falls).
  - Port-only ends are the one exception. On the #83 0x3a0 arm (deviation 2) the port reads the advanced turn, an
    end the original never reaches.
- **So the grade differs only where the direction does: when both rosters are empty.**

## 5. Bug or quirk?

- **Nothing here makes the original reward the side that lost.** Whenever exactly one side is empty, the original
  favours the survivor.
- **Both rosters empty:** the original gives no nudge, which rewards neither side and is not a defect. Matching it
  is a fidelity fix.
- **Not settled:** most of the port's both-empty ends exist only because of deviation 6, and there the original has
  no answer of its own. The recommendation is "no nudge", which extends `00475680` literally over the port's roster
  analogue. The alternative is to keep the current tie-break and favour the non-acting side. The coordinator, or
  Andy, picks.

## 6. Executable evidence

A scratch copy of `engine/` was instrumented with one `fprintf` in `BattleScreen::gradeBattle`. It printed the end
reason, `currentSide`, `winningSide`, turn and total, `sideHasLivingUnits(0/1)`, and per side the living units, the
0-man units by outcome (casualties, removed, exited) and the pending units. The copy was built at
`/private/tmp/claude-501/s/528306310216/scratchpad/ef211` and was not committed.

| Run | Battles | Elimination ends | Early ends | Both empty |
|---|---|---|---|---|
| `--campaign`, all 17 campaigns × 2 sides, `--max-battles 64` | 251 | 0 | 0 | 0 |
| `--play-to-end`, all 213 scenarios × seeds 1 and 2 | 426 | 0 | 0 | 0 |

- The campaign output is byte-identical to `re/export/stage42-evidence/headless_sweep_s42.log`.
- No side was wiped out in these 677 runs, so the headless drivers never exercise the branch. Elimination ends
  belong to human play.
- The both-empty case needs a unit test (§8), not a sweep.

## 7. #212: corrections to `re/notes/state.md:381-395`

1. "whose integer side arguments Ghidra could not recover": they are `push 0` (`430e94`) and then `push 1`
   (`430ea1`). The side-0 test comes first.
2. "returns 1 iff any roster unit has side == param_1": correct. Add the bytes (`475680..4756b5`, table `7d0fc0`,
   bound `7d0bd8`, `+0xb4`, stride 0xf8, no status filter). It equals `!004c08b0(s,1)` because `+0xac == 3` is
   never stored.
3. "Pinning the two args … is a bounded T15 item; the port models the direction as an explicit `EarlyFinish`
   caller input": the args are now pinned. The caller input equals the survivor on every single-side end; when
   both rosters are empty, the original gives no nudge (this file).
4. "scales the per-side 'Supply Captured' totals `DAT_007d0fa8`/`fac`": `7d0fa8`/`7d0fac` hold **Weapon Cost
   Captured**, the Armory money. Supply Captured is the sibling `7d0fa0`. The scaling is `roundHalfAway`
   (`00475250`) of ×1.25 for the favoured side and ×0.75 for the other (pins-armory-logic §1.3). It is not
   campaign-gated.
5. "a genuine 'Supply Captured = base accumulator + leftover pool ±25%' … the base accumulator's own writer stays
   NOT LOCATED, so this scales zeros for now": replace with this. **Weapon Cost Captured** is the in-battle weapon
   captures, scaled by ±25% on an early finish, plus the leftover supply pool `[0x4ec194]`/`[0x4ec198]`, which is
   added unscaled. The writer is located: `00494750`'s weapon arm (pins-armory-logic §1.1–1.2), ported in Stage 42
   (`rules/combat.cpp`, `settleCapturedWeapons`).

## 8. Port map

- **`rules/turn.{h,cpp}`:** derive the direction as `00475680` does, over the port's roster analogue
  `sideHasLivingUnits` (living units plus pending reinforcements; a deleted unit's `men` is 0).
  - Favour side 0 if it has a unit, else side 1 if it has one, else give no nudge.
  - Do **not** scan raw `state.units`: removed and exited units stay there at 0 men and would read as present.
  - Update the comments on `EarlyFinish` and `settleCapturedWeapons` (their "#211" lines).
- **`shell/screens/battle_screen.cpp` `gradeBattle`:** take the direction from the derivation above.
  - Keep `kNotEarly` for `BattleEndReason::kTurnLimit`. The dev hook (`devOpenEndgameReport`) and the resume
    path's defensive fallback both pass `kTurnLimit` with both sides alive, and a direction taken from the state
    alone would nudge them toward side 0.
  - `settleCapturedWeapons` is unchanged; it takes the `EarlyFinish` it is given.
  - The resume-at-result path re-derives through `gradeBattle`, so it follows automatically.
- **Tests:** add to `engine/tests/turn_test.cpp` (next to "both sides are wiped") and to `armory_money_test.cpp`:
  - both sides wiped: no nudge and no scaling;
  - one side wiped, with either side current: the survivor is favoured.

## Issue drafts (out of scope)

1. **An own-side elimination in the first half ends one half earlier in the port.**
   - On a first-half end (0x3a0), `004bf710` skips `004c0750` (`4bf7c7..4bf801`) and tests only the new current
     player (`4bf869..4bf88a`). A first player who loses its last record in its own half therefore hands the
     second player a full half, and the battle ends at that half's End Turn (`4c0790` arm).
   - The port ends at the first player's End Turn: `checkBattleEnd` runs both arms every half. The turn and the
     direction are the same, but the second player's half is missing. It gains VP accrual only if the tail missed
     the emptied side; otherwise `[0x4ed160]` stays 1. Related to #177; fold it in there rather than filing it
     separately.
