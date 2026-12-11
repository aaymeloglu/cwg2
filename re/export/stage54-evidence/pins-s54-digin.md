# Stage 54 lane digin pins (#272 #281 #273)

Sources: decompiles under the root checkout's `re/export/decomp/`, raw bytes via
`re/export/stage15-evidence/disasm.py` (root checkout). Lasting facts are in `re/notes/orders.md`
("Stage 54"), `re/notes/ai.md` (case 4, `004bb500`) and `re/notes/av.md`.

## P1. Does the AI's Dig In go through the button's gate? Yes.
- `00476e60` case 4 (raw 476f01..477161): `input_SelectUnitAndSync` (476f08), then `004bb9d0`
  (476f16). On pass it builds the 'D' command with `0044c2c0(out, unit, 0x411, 0, 1)` (pushes at
  476f36..476f43: 1, flag `[esp+0x24]`=0, tier `[esp+0x20]`=0x411, ebx=unit, out) and submits.
- Else `004bbf30` (476f82) → 'D' with flag 1 (476f96). Unreachable in effect: `004bb9d0` returns
  `004bbf30(unit)` for class 2 and refuses everyone else before reaching it.
- Else, when UNITTYPE `+0x4c` != 0 (476fff): copy the unit (0x3e dwords), flip its formation
  (47702e..477043), `00414c40` on its hex; `+0x20` != 0 and `0045d9c0(unit, 0)` → formation change
  `0044c200` (4770be).
- Else `004bb500` (4770fc) → 'R' with tier 0x411 (47710c).
- Case 5 (477166..): select, `004bb500` (47717b), 'R' at 0x411 (47718b).
- `00475b00` case 4: an order for a unit with `dugInFlags` != 0 is re-issued as action 5 (Rest),
  so a dug-in unit never reaches case 4's chain. The move tail's Dig In fallback queues an action-4
  order (`0x477574`), which runs the same way: every queued order is fetched by `ai_DrlGetNextOrder`
  and interpreted by `00475b00` before the funnel (`ai_DrlProcessTurn` 00475740; ai.md, Half-turn
  pacing). Ported (ruling (b)) as `AiTurnDriver::issueDigInOrder`; the Engineer step stays with #87.
  The 0x71 retry the port dropped belongs to the non-Drl executor, which battles never run.
- `00475b00` also rewrites a routed unit's order to 0x47 (sync only) before any of this; that gate is
  the ai lane's. Until it lands, a routed unit's refused Dig In reaches the chain: over every
  campaign and side, 190 routed refusals went on to a formation change (all applied) and 147 to a
  refused Rest.
- The handlers ask again: `0044cda0` → `004bb9d0`; `0044cbf0` → `004bb690`. A refused 'D' still runs
  the handler's `0044a670` tail (MP 0, unit-queue done), but no path submits a 'D' that fails its gate
  except an Engineer button press on a routed or dug-in Engineer (P4).

## P2. The pre-checks (`004bb9d0`/`004bb8b0`, `004bb500`/`004bb690`)
Order: `DAT_004ffa08` (leader-reassign mode, not ported); routed `*(unk_0xa4+8) == 2` = roster
`+0xac` = `BattleUnit::outcomeCode`; Dig In only: `dugInFlags` (`+0xd0`) != 0; class 2 → `004bbf30`;
`00414c40` on `g_MapHexGrid[placementCol*100+placementRow]` (`+0x90/+0x94` = decode of `+0x8c`, the
current hex; combat.md) `+0x20` (Dig In?) / `+0x24` (Rest) == 0; `movePoints` (`+0xa0`) == 0;
UNITTYPE `+0x30` (MP) != `movePoints`. `g_EditorMode` (`0x4ec248`, not ported) differs per twin: `004bb8b0` returns 1 only after
the terrain test (4bb97b, before the MP tests); `004bb690` refuses at once (4bb6a9, before routed). Notices 0x71/0x66
and sfx 0x41b sit behind the silent twin, so never show from the buttons.

## P3. Tiers (`004bc7c0`, `004bad20`, `004bc690`, `004bdc60`)
- `004bc7c0(unit, kind, -1)`: stores unit in `DAT_004fcd70`, runs the ladder's modal loop, returns
  `DAT_004fcd7c`. The second argument (0x40 Dig In, 0x80 Rest) is not read.
- Ladder (`004bc930`) writes `DAT_004fcd7c` = 0x410..0x414 = Over/Full/Half/Qrtr/No (port
  `SupplyTier` kOver..kNo; orders.md 1971). Enter/Space = OK (0x367); no Escape/cancel. Default
  rung: last affordable nonzero-cost rung in the order Over, No, Qrtr, Half, Full; none → closes at
  once, returns 0x414.
- `004bad20` Dig In 4baf75..4bafa8 / Rest 4bb11c..4bb145: `eax = WEAPON[unit+0x68]+0x68 + 2;
  cmp eax, [unit+0x9c]; mov eax,0x414; jle skip; call 004bc7c0`. Ladder iff supply < Full Supply + 2.
  Class 2 Dig In: tier 0, flag 1 (4baed2..4baf22), no ladder.
- `004bc690` → `ui_ConsumeSupplyPool(unit, tier)`: 0x414 → cost 0, nothing written; else 0x410 also
  logs, `004bd870` cost, `004bda70` new supply; pool debited unconditionally.
- `004bda70`'s only caller is `004bdc60`, so its "No with 2+ friendly neighbours grants Half" branch is
  unreachable. The port reached it through `resolveGrantTier`; fixed in this lane (`resolveTier` returns
  first for No, as `004bdc60` does; the idle sweep 004c00b0 reaches 004bdc60 through 'R' too).

## P4. Engineer (class 2), the part left to #87
Button: `004bbf30` alone (no routed/dug-in test), then 'D' flag 1 → `0044cda0` asks `004bb9d0`
(routed, dug in, then `004bbf30`) → `004bc390` (works). `004bbf30`/`004bbbc0` = the shared terrain and
MP conjuncts + a per-works-case probe (`00410550`/`00410760`/`004100d0`/`004102b0`/`0040d710`/`0040ca10` (4bbe5e)
called with 0, restored by `00499cb0`); the classification always yields a case (99999 unreachable).
Ported: the shared conjuncts (port checks them through `checkDigIn` for every class). Not ported:
the works probe and the works (#87); a routed or dug-in Engineer's button press (original: flash,
then the handler refuses but its tail zeroes MP; port: silent refusal).

## P5. Menu (`004d03b0:413-438`)
0x9c97/8/9: `004869b0` and `DAT_005e1730 >= 0`, then `DAT_004feca0 = 0x355/0x356/0x357` and
`SendMessage(ButtonBar1, WM_LBUTTONDOWN)`. No `EnableMenuItem` names these ids anywhere in the
decompile (grep of all shards: only `004d03b0`), so they are never greyed.

## Sweep evidence
- `headless_sweep_s54_digin.log` (gate, #272; #281 and #273 leave it unchanged) against s53, attributed in
  `attribution_s54_digin_272.log`; `headless_sweep_s54_digin_chain.log` (the AI's action-4 chain, the
  lane's final sweep; the No-tier fix leaves it unchanged) against the gate sweep, attributed in
  `attribution_s54_digin_chain.log`. Both attributions replay each changed run only up to and including
  its first changed battle: they show the first change is the lane's, not that every later battle's
  difference is.
