# Orders lane — input, movement, formation, supply, undo, turn halves

Stage 6 RE-prep A. Traces the live order/input lanes Stage 6 implements: click
gesture → order dispatch, movement legality/execution/shading, the FORMATION
and SUPPLY systems the Task 1 capture surfaced, undo, and the turn-half
sequence. Cross-checked against `gameplay.md` (the Task 1 oracle capture,
authoritative for UI behavior) throughout; disagreements are called out and
resolved from disassembly, not guessed. Addresses/paraphrase only, no
decompiled bodies — evidence convention: double quotes = verbatim
`strings.txt` citations, backticks = non-verbatim. Rows land in
`functions.d/{av,state,ui,sweep}.tsv`, `globals.d/{state,render}.tsv`,
`comments.d/{render,state}.tsv`.

## 1. The command queue — every order's real dispatch mechanism

Both mouse gestures and button clicks ultimately build a **25-dword command
record** (one letter tag byte + payload) and hand it to
`input_SubmitCommand` (`0044bbd0`), which either flushes it straight to
`input_EnqueueCommand` (`0044b930`, → `net_SendRecord` even in solo play —
single-player commands loop back through the same "network record" pipe
multiplayer uses) or stashes it as the pending **undo snapshot** first (§4).
`input_ProcessCommandQueue` (`0044bd20`, a `main_IdleTick` branch) drains the
100-slot ring and dispatches on the tag byte via a `switch('A'..'Y')`. This
switch **is** the order-type inventory:

| tag | builder | handler | order |
|---|---|---|---|
| `'A'` 0x41 | `input_BuildAttackCommand` `0044c0f0` (called from `input_HandleAttackClick` `00416c10`, §2) | `input_ApplyAttackCommand` `0044d2b0` | attack — dispatches to the three live `do_the_combat` DRL wrappers (combat.md; the ONLY combat engine reachable in a real battle, Task 4.6 dyntrace) |
| `'B'` 0x42 | `input_BuildRallyFailCommand` `0044c430` | `input_ApplyRallyFailCommand` `0044ca90` | **RESOLVED (Stage 8 Task 5 A1 probe)** — failed-Rally consequence: ends the unit's MP and applies a side-indexed VP/morale delta, but does NOT clear the unit's own `+0xac` outcome code (see `'Y'` row) |
| `'C'` 0x43 | `input_BuildLeaderAssignCommand` `0044c720` | `input_ApplyLeaderAssignCommand` `0044d610` | assign a commander to a subordinate and end big-star mode (§7) |
| `'D'` 0x44 | (inline) | `input_ApplyDigInCommand` `0044cda0` | dig-in-and-resupply (§3c) |
| `'E'` 0x45 | `input_BuildOrgCaptureCommand` `0044c260` | `input_ApplyOrgCaptureCommand` `0044cfa0` | the board exit (Stage 38, #76; `re/export/stage38-evidence/pins-vp.md` §6): built after the "exit the board for %d victory points?" modal (`0x76`) on a move ending on the mover's field-18 exit hex with a nonzero `list8[side]` (`0045c1e0` `45c975..45cb1e`). The handler adds the cell's live `list8[side]` (`.MHX` field 8) to `[0x4ec1a4]` and `[0x7d0fb0]` (`44d024..44d045`) and deletes the unit (`0046c670`, `44d075`). Not a capture on entry: the Stage 6 "VP transfer on entry" reading is wrong |
| `'F'` 0x46 | (inline) | `input_ApplyFormationCommand` `0044cee0` | change formation (§3b) |
| `'G'` 0x47 | — | `FUN_0044d9b0` | unpinned, not traced this pass |
| `'K'` 0x4b | — | `FUN_00461bd0` | chat/message (net lane, out of scope) |
| `'M'` 0x4d | `input_BuildMoveCommand` `0044c130` | `input_ApplyMoveCommand` `0044d4e0` | move (§3) |
| `'N'` 0x4e | `input_BuildNoopSyncCommand` `0044c790` | *(no case — falls through as a no-op)* | built by `state_ExecuteMoveOrder` on a mid-path hex-ownership change; purpose (net keepalive?) unpinned |
| `'R'` 0x52 | (inline) | `input_ApplyRestCommand` `0044cbf0` | rest-and-resupply (§3c) |
| `'T'` 0x54 | `FUN_0044c1a0` | `input_ApplyEndTurnCommand` `0044d0e0` | end turn (§5) |
| `'X'` 0x58 | — | `FUN_0044cd50` | unpinned, not traced this pass |
| `'Y'` 0x59 | `input_BuildRallyCommand` `0044c3d0` | `input_ApplyRallyCommand` `0044c850` | **RESOLVED (Stage 8 Task 5 A1 probe)** — successful-Rally consequence: same VP/morale delta as `'B'`, PLUS clears the unit's own `+0xac` outcome code to 0 (roster field `combat.cpp`/`map_renderer.cpp` pin as 0=active/2=routed/3=killed/5=destroyed) — this is the ONLY writer of `+0xac==0` in the whole corpus |

**Exit on an attack approach (#174).** `00416c10` submits M, optional F and A in order.
M passes zero for `useFlee` (`44d53b`, `44d558..44d55f`), so the same exit offer as a plain move
applies at `45c960..45cb26`. Yes submits E at `45cb1e`. The dispatcher guards re-entry at
`44bd26..44bd3f` and dequeues at `44bd56`, so E follows A. `0044cfa0` reads the current hex
at `44cfe2` with no outcome check. The award at `44d024..44d045` can differ from the offer if
combat changes the hex or its value. The port snapshots the offer before resolving combat, presents
the question after the walk (#299), and applies an accepted exit after combat presentation.

`'G'`/`'X'` remain **bounded dead ends**: identified as real order tags with
real handlers, but their exact semantics weren't chased this pass (scope was
the gameplay.md-surfaced mechanics — dig-in, rest, formation, move, attack,
end-turn, undo). Next step for whoever picks these up is a fresh read of
`FUN_0044d9b0`/`0044cd50`.

**`'B'`/`'Y'` RESOLVED, Stage 8 Task 5 A1 probe** (issue #13's reset-semantics
question): both are reached from `input_HandleUnitActionClick` (`00417d20`,
`av.tsv`'s own citation) via `combat_DrlAttemptRally` (`00463b40`) — a
routed-unit UI action (Rally cursor, `input_GetSelectedUnitMode`
`00417bc0`/`input_GetChargeRallyCursorCmd` `0042aef0`'s mode 1), NOT an
automatic per-turn or per-move reset. `combat_DrlAttemptRally` loops up to 5
attempts comparing `combat_DrlCalcAttackNumber()` against a per-call
threshold; the first attempt clearing it breaks out (SUCCESS →
`input_BuildRallyCommand`/`'Y'`/`input_ApplyRallyCommand`, which clears
`+0xac`); exhausting all 5 (FAILURE → `input_BuildRallyFailCommand`/`'B'`/
`input_ApplyRallyFailCommand`, which does NOT clear `+0xac`). Confirmed
`state_ResetUnitsForNewTurn` (`004c0970`) does NOT clear `+0xac` either — it
only clears the adjacent `+0xa4..+0xa9` `attackedFromDir` log and the `+0xa0`
MP field, one byte short of `+0xac`. So in the original, a routed unit stays
posed/marked until the player successfully Rallies it — there is no
automatic clear. This port implements neither the Rally UI action nor the
`state_ValidateMoveOrder` (`0045bd70:30`) move-block the outcome code also
gates — see the new GH deferral issue for that pair.

### 1a. Manual Rally (Stage 10 Task 10 pin)

Full bounded RE pin for `rules::applyManualRally` (Task 11) and the
unit-panel click (Task 12). Builds on the Task 7 `g_SideMoralePool` pin
(`combat.md`) and the `'B'`/`'Y'` resolution above; every value below is
raw-PE-verified, not just Ghidra-decompile-read (Ghidra drops every pushed
argument at all 3 builder call sites — see "payload[1]" below).

**Flow** (`input_HandleUnitActionClick` `00417d20`, `outcomeCode==2`
top-level branch, `av.tsv`'s own row):

1. **Precondition A — full MP.** `unit.movePoints (+0xa0) >= UNITTYPE[unit's
   type].MP (g_UnitTypeTable+0x30)`. `UNITTYPE.TXT`'s own header names column
   3 `MP` (`head -1 iso/CWG2DATA/SPREAD/UNITTYPE.TXT`: `ID Description class
   MP Stack ...`, columns 0-indexed, `+0x2c`=col2/`class`, `+0x30`=col3/`MP`,
   per `docs/formats/spread.md`'s existing offset map) — this RE-notes file's
   own descriptive name for the field is **`fullMP`** (an RE-notes label
   only, NOT a port symbol — `grep -rn fullMP engine/src` is empty; the
   port reads this UNITTYPE column BY NAME, `findColumn(unitTypes, "MP")`,
   at `engine/src/rules/orders.cpp:643` and `engine/src/rules/turn.cpp:23`).
   `fullMP` is already used twice elsewhere in this file: the ZOC-allowance
   threshold (`orders.md:376`, `unitType+0x30`) and, decisively,
   `FUN_004c00b0`'s (the idle-unit auto-rest/resupply sweep) own "untouched
   this half" discriminator (`orders.md:1297`,
   `movePoints(+0xa0)==UNITTYPE[unitTypeId].fullMP(g_UnitTypeTable+0x30)`
   verbatim), corroborated by a 4th independent reader this pass
   (`state_ComputeHexMoveCost`, `00414e30:183`,
   `*(int*)(...+0x60)*100+0x30+g_UnitTypeTable`) and the corpus's own `MP`
   column distribution (6-21 across all 16 unit types — a plausible base
   move allowance, never fractional/boolean-shaped). Since `movePoints` is
   only ever reset UP TO the type's `MP` value (`state_ResetUnitsForNewTurn`)
   and only decreases afterward, `movePoints>=MP` is equivalent in practice
   to `movePoints==MP` — **Rally requires the unit to be fully idle this
   half** (the SAME discriminator `FUN_004c00b0`'s idle sweep uses),
   consistent with Rally ending the unit's MP unconditionally on either
   outcome (step 6). On failure: modal `FUN_00483e50(0x66,3,0,DAT_005e10ac,
   DAT_005e0dcc)` — title id **382** "NOTICE" (`string_24.txt`, Task 9's own
   citation), text id **199** (`string_13.txt`) **"Sir, you already tried
   that once.\nThe men just will not do it."** (a reused/generic string, not
   a dedicated "not enough MP" message — the literal text, not a
   paraphrase).
2. **Precondition B — pool affordability.** `g_SideMoralePool[unit.side] >=
   combat_DrlCalcRallyCost(unit)` (`00463aa0`, formula below). On failure:
   `_sprintf(&buf, DAT_005e0dd4, cost, pool)` then
   `FUN_00483e50(0x66,3,0,DAT_005e10fc,&buf)` — title id **402**
   (`string_26.txt`) **"Morale in camp is too low for that, General."**,
   format id **201** (`string_13.txt`) **"%d Army morale points are needed.
   You have %d.\nUnable to rally"** (`%d`#1=cost, `%d`#2=pool — matches the
   decompiled call's own arg order, `iVar1`=cost then `iVar2`=pool).
3. Both clear → `combat_DrlAttemptRally(unit, 0)` (`00463b40`, the manual
   5-attempt path — see below).

**`combat_DrlCalcRallyCost` (`00463aa0`) — full derivation, CONFIRMED this
pass** (raw disasm `0x463aa0`-`0x463b33`): `roll=1`; loop while
`combat_DrlCalcAttackNumber(unit, unit.currentHex[+0x8c], -1, 7, roll) <=
threshold` (`FUN_00463a00(unit)` — the already-pinned per-class table, 0.95
HQ/Cav/Scout / 1.1 artillery-family / 1.05 else, NOT re-derived here),
`roll++`, capped at 5 on exhaustion — the identical ladder SHAPE
`combat_DrlAttemptRally`'s own real-roll loop uses (same
`combat_DrlCalcAttackNumber`/threshold pairing), but a **separate simulated
ladder**, not a readback of the real attempt: `combat_DrlCalcRallyCost` is
called once, up front, purely to estimate a displayable/checkable cost;
`combat_DrlAttemptRally` then re-rolls its own independent ladder when the
player actually commits. **The estimate and the real charge can differ** —
a genuine original-game quirk (not a decompilation artifact), disclosed for
Task 11 rather than silently reconciled. Cost formula, raw-confirmed
integer arithmetic: `cost = (strength[+0xbc] * roll) / 10` — `imul
eax,edi(=roll) ; cdq ; idiv ecx(=0xa)` at `0x463b0d-0x463b18`, a **signed
truncating integer division**, then `fild`+`combat_DrlRoundToInt` (a no-op
on an already-integer dividend). This is the exact same `strength*n/10`
shape `input_ApplyRallyCommand`/`input_ApplyRallyFailCommand` use for their
own pool debit (`strength*payload[1]/-10`, opposite sign) — confirming
`payload[1]` and `combat_DrlCalcRallyCost`'s `roll` are the same *kind* of
quantity (a roll count), even though their concrete values can diverge
per-attempt as noted above.

**`combat_DrlAttemptRally` (`00463b40`) — the roll loop and both command
builds.** Two call shapes, distinguished by `param_2`:

- `param_2==0` (the **manual** path, `input_HandleUnitActionClick`'s only
  caller): `roll=1`; loop up to 5 tries, same
  `combat_DrlCalcAttackNumber`-vs-`FUN_00463a00`-threshold test as the cost
  ladder; first try clearing the threshold breaks out with `roll` = that
  try's ordinal (1-5). **On success** (`roll<=5`): confirm modal
  `_sprintf(&buf, DAT_005e0dd8, cost)` / `FUN_00483e50(0x70,3,4,
  DAT_005e10c0,&buf,cost)` — title id **387** (`string_25.txt`) **"Morale
  Boost Question"**, format id **202** (`string_13.txt`) **"You might talk
  them into reforming, General, but\n it will take %d Army morale points to
  do it.\nDo you wish to try?"** (`cost` here is
  `combat_DrlRoundToInt(strength[+0xbc]*roll*0.1)` — FPU, using the SAME
  `roll` about to become `payload[1]`, raw double `_DAT_004ea1c8`=**0.1**,
  file offset `0xe8bc8`, bytes `9a 99 99 99 99 99 b9 3f` — matches the apply
  handler's own integer `strength*roll/10` in magnitude); on modal Yes
  (result == `6` — raw double `_DAT_004ea2b8`=**6.0**, file offset
  `0xe8cb8`, i.e. Win32 `IDYES`) → `input_BuildRallyCommand` (`'Y'`,
  `0044c3d0`) → `input_SubmitCommand`. **On failure** (`roll` reaches 6,
  clamped): confirm modal `_sprintf(&buf, DAT_005e0de0, unitName[+0xc],
  cost)` / `FUN_00483e50(0x70,3,4,DAT_005e10c0,&buf)` — SAME title (387,
  "Morale Boost Question"), format id **204** (`string_13.txt`) **"%s still
  doesn't want to fight.\nYour glib tongue may impress them, however.\nSpend
  %d Army Morale Points to gain 5 morale points?"** (`%s`=unit name pointer
  `g_UnitDataTable[unit].unk_0x4+0xc`, `%d`=`cost` =
  `combat_DrlRoundToInt(strength[+0xbc]*5.0*0.1)`, raw double
  `_DAT_004ea2b0`=**5.0**, file offset `0xe8cb0` — **Ghidra's decompile
  shows both of these `_sprintf` calls with NO extra arguments at all**;
  the args are real, pushed in raw bytes, just dropped by the decompiler —
  recovered via Capstone disassembly of the raw `.text` bytes, not trusted
  from the pseudocode); on modal Yes → `input_BuildRallyFailCommand`
  (`'B'`, `0044c430`) → `input_SubmitCommand`.
- `param_2!=0` (the **automatic** path, sole caller
  `combat_DrlSweepRoutedUnitsForRally` `00497f60` with `param_2=1`, the
  per-half-start routed-unit sweep, `sweep.tsv`'s own row): ONE roll, no
  loop, no modal — on success, straight to `input_BuildRallyCommand`
  (`'Y'`); on failure, returns 0 with **no fail-command built at all**
  (`sweepRoutedUnitsForRally` treats a 0 return as "did not rally" and
  forces `combat_DrlExecuteRetreatOrSurrender` instead — no morale-pool
  charge, no message, for an automatic attempt that fails).

**`payload[1]`, resolved (raw push recovery at all 3 call sites — Ghidra
drops every argument to `FUN_0044c3d0`/`FUN_0044c430` at every call site,
rendering bare `FUN_0044c3d0();`/`FUN_0044c430();`).** cdecl push order at
each site is `(param_4=1, param_3, param_2=esi, param_1=&destBuffer)`
(pushed right-to-left, so last-pushed `param_1` reads first). Inside the
builder (`0044c3d0`/`0044c430`, both identical layout, static staging
buffer 25 dwords): dword-index 0 = tag byte (`0x59`/`0x42`) + undoable-bit
flag byte (index0 byte+3); index 1 = `param_2` (unit id); index 2 =
`GetTickCount()`; index 3 = `param_2` again (unit id, duplicated); index 4
= `param_3`. `input_ProcessCommandQueue` hands each apply handler
(`0044c850`/`0044ca90`) a pointer 3 dwords into this record (past the
tag/flag dword and the unread tick dword) — so `input_ApplyRallyCommand`'s
`*param_1` is this builder's index-3 unit id (matches `g_UnitDataTable[*
param_1].side` needing a small valid index) and **`param_1[1]` is this
builder's index-4, i.e. `param_3`**:

| call site | `param_3` (→ `payload[1]`) | meaning |
|---|---|---|
| auto/single-roll `'Y'` (`0x463ba9`-`0x463bba`) | constant `0` | no pool cost/credit for an automatic rally |
| manual-success `'Y'` (`0x463d9a`-`0x463da3`) | `ebx` = the loop's own success ordinal, 1-5 | the roll count that cleared the threshold |
| manual-failure `'B'` (`0x463ccb`-`0x463cda`) | constant `5` | fixed, NOT the live loop counter (which reads 6 at exhaustion) |

`param_4` is the constant `1` at all 3 sites — the record's own undoable-bit
byte (`index0`'s byte+3, orders.md §4's convention) never takes the
`param_4==0` branch that would clear it to `0`; it stays `2` (non-undoable)
on every Rally command, in every outcome. **Rally never takes the
`input_SubmitCommand` undo-snapshot path** — grouped with Attack/Dig-in/Rest
(never observed clearing the bit), not Move/Formation (which do).

**Apply handlers — effects table** (`0044c850`='Y', `0044ca90`='B', both
already annotated `av.tsv` rows; this pass resolves their shared
`payload[1]` per above):

| effect | `'Y'` (success) | `'B'` (failure) |
|---|---|---|
| `g_SideMoralePool[unit.side]` | `+= strength[+0xbc]*payload[1]/-10` | same formula |
| roster `historyStat` (`+0xd8`, `unk_0xd4+4`) | `+= payload[1]*4` | same |
| `movePoints` (`+0xa0`) | `= 0` unconditionally | `= 0` unconditionally |
| `outcomeCode` (`+0xac`) | `= 0` (cleared — the ONLY writer of `+0xac==0` in the corpus, `av.tsv`'s own citation) | untouched (stays routed) |
| roster `+0xe4` (`unk_0xd4+0x10`) | zeroed (`+0xe4..+0xe7` all 4 bytes) | untouched |
| Visible unit (#318) | Centre the map (0044c8bb..0044c8cf), then play SOUNDFX row 7 for classes 11/12, otherwise 6 for side 0 or 5 for side 1 (visibility recheck at 0044c96c). | Centre the map (0044cafc..0044cb10), no sound. |
| result modal | id **396** (`string_25.txt`) title **"Out of Flee"** / format id **203** (`string_13.txt`) **"To the flag, boys!\nShow them what you are made of !\n\n%s has rallied and will reform."** (`%s`=unit name, same `unk_0x4+0xc` field) | none |
| `fired`/`formation` | untouched by either handler (only the fields listed above are written) | untouched |

Both handlers call 004b79b0 before 004b7660(-1, unit). Visibility follows
Full Visibility ([005f3dfb] zero), spotting (unit +0xd4 + 0x20), or the
viewer's own side. The computer uses the same test. Use BattleState::unitVisible
in the shared Rally commit, independently of the result notice.

Neither handler is Combat.c/DRL-side — both are plain `input_Apply*`
handlers off `input_ProcessCommandQueue`'s switch, confirming Rally is a
pure input/order-layer mechanic, not a combat-resolution one.

**Stage 44 correction (#45; `re/export/stage44-evidence/pins-rout-target.md` headline 1).** The
reading below is wrong. `+0xe4` is the rout flight's persistent flee mode: 0 none yet, 1 heading for
the HQ partner, 2 heading for a supply hex. `+0xe8` is the mode-2 target hex (99999 none). Both are
`.UDT` fields 30 and 34 (loader `00405ff0`, writer `00407be0`) and persist across halves and saves.
Within a battle only `00497760`, `004975e0` and `'Y'` (`44c904`, mode only) write them. Ported as
`BattleUnit::fleeMode` / `fleeTargetHexId` (`rules/rout_flight.cpp`).

**Roster `+0xe4` (`unk_0xd4+0x10`), identified, with a persistence caveat.**
Grepping every `unk_0xd4+0x10`/`unk_0xd4[0x10]` site in the corpus
(`004975e0`, `00497eb0`, `00497760_combat_DrlExecuteRetreatOrSurrender`)
shows this is a **retreat-outcome resolution flag**, values `0`=unresolved/
idle, `1`=a legal retreat hex was found (the unit will be moved there),
`2`=trapped (no legal retreat hex — falls to the surrender/destroy branch,
`FUN_00498810`). It is written by `FUN_004975e0`/
`combat_DrlExecuteRetreatOrSurrender` while resolving a routed unit's
retreat destination, and IS consumed within the same call that sets it
(its sibling dword at `+0xe8`, `unk_0xd4+0x14`, holds the candidate
hex/path value, `99999` sentinel = none found) — so it behaves as scratch
space across one completed resolution pass. But `00497760`'s own entry
check (`:71-108`) re-tests `== 2` from a PRIOR call before doing any new
work (`if (*flag==2 && (no-path-now || ...)) { ...surrender/destroy... }`,
`:71-79`), and **the ONLY writer that resets this flag to `0` anywhere in
the corpus is `input_ApplyRallyCommand`'s (`0044c850`) own `'Y'`-success
zero-write** — nothing else clears it. So a unit left at `2` (trapped, but
not yet actually destroyed/surrendered on that same pass, if that's
reachable) COULD carry the flag across calls/turns rather than it being
guaranteed same-pass-only scratch; **not disproven this pass, only
untested**. Either way, `'Y'` zeroing it is defensive: a unit that just
un-routed has no retreat resolution that should still matter, so this flag
is reset to its idle baseline alongside the outcome code it's bundled with
in the same write block. **Not a state the port needs to model** — Task 11
has no equivalent "retreat destination scratch" concept and doesn't need
one, regardless of how the cross-call persistence question above resolves;
this is IDENTIFIED, not disclosed-unpinned.

**NOTE (not part of the binding pin):** both apply handlers (`0044c850`/
`0044ca90`) carry a SECOND, redundant `movePoints=0` write later in their
bodies, guarded by `FUN_0044a670(*param_1)==0` (an outcome-code recompute
call) — harmless (movePoints is already 0 by then from the unconditional
write above) but worth knowing about if a future pass greps for `movePoints
=0` sites and finds two per handler.

**MP consequence & undo — confirmed.** Both handlers set `movePoints = 0`
UNCONDITIONALLY (quoted above; no branch skips it on either outcome) — a
Rally attempt, win or lose, always ends the unit's half. Neither handler
touches `formation` or the FIRED status bit. Per the undoable-bit finding
above (`param_4` always `1`, byte+3 always `2`), Rally is grouped with
Attack/Dig-in/Rest — orders.md §4 didn't find an explicit `g_UndoSnapshotPending`-clearing
write inside any of those three either (four call-site interiors were left
unread), so the ORIGINAL's exact barrier mechanism for that group is still
open, not just for Rally. **Port decision** (extending §4's own "Andy"
directive, not a freshly-observed Rally-specific clear site): treat Rally
as an undo barrier — clear any pending multi-level undo snapshot when a
Rally command is applied — matching the port's existing Attack/Dig-in/Rest
treatment, since Rally shares their exact undoable-bit signature.

**Port implications for Task 11/12 (binding values):**

- Precondition A: `unit.movePoints >= unitTypes.cell(typeRow, "MP")` (the
  port's own `findColumn(unitTypes, "MP")` pattern, `orders.cpp:643`/
  `turn.cpp:23` — NOT a `fullMP` member; that's this RE-notes file's own
  descriptive name for the column, not a port symbol). Equivalently, since
  `movePoints` never exceeds that column's value,
  `unit.movePoints == unitTypes.cell(typeRow, "MP")`.
- Precondition B: `g_SideMoralePool[unit.side] >= calcRallyCost(unit)`,
  `calcRallyCost = (strength * rollForCost) / 10` (integer division),
  `rollForCost` from the SAME 1-5 threshold ladder `attemptRally`'s own
  single-roll already ports (`combat.h`/`combat.cpp`'s `calcAttackNumber`),
  run as its own independent simulation (disclose the estimate-vs-actual
  divergence rather than silently reusing one roll for both).
- The real attempt: reuse the port's existing single-roll `rules::attemptRally`
  predicate up to 5 times, tracking the successful ordinal (1-5) as
  `rollCount`.
- On success: `pool[side] += strength*rollCount/-10`; `historyStat +=
  rollCount*4`; `movePoints=0`; `outcomeCode=0`.
- On failure (5 misses): `pool[side] += strength*5/-10`; `historyStat +=
  5*4`; `movePoints=0`; `outcomeCode` untouched (stays routed).
- Automatic per-half rally (already ported per GH #20/#21) keeps its
  existing zero-cost, single-roll, no-modal behavior — `rollCount` passed
  as `0` there is the original's own value, not a port simplification.
- Undo: treat Rally as a barrier order (clears pending undo), matching
  Attack/Dig-in/Rest.
- Modal strings (5, all resource-string-cache-verified, `slot=(addr-
  0x5e0ab0)/4`, id via `0041a570_FUN_0041a570.c`'s own `FUN_0041cb10(id,
  slot)` calls, block `id/16+1`): NOTICE(382)/"already tried"(199); "Morale
  in camp is too low..."(402) title / "%d Army morale points..."(201);
  "Morale Boost Question"(387) title / "You might talk them..."(202) and
  "%s still doesn't want to fight..."(204); "Out of Flee"(396) title /
  "To the flag, boys!..."(203).

### 1b. Charge (Stage 11 Task 2 pin)

Full bounded RE pin for the Charge order (GH #25's "HTHCF close-assault
toggle"), re-verifying every claim in `docs/superpowers/specs/
2026-09-10-cwg2-stage11-charge-design.md`'s "What is already pinned"
section against the shards and raw bytes. Same conventions as §1a: every
number cites its line; raw-PE reads are marked. **Two of the brainstorm's
claims came back wrong — both are load-bearing for Task 6 (AI) and are
called out prominently below, not just in the Unpinned list.**

**Flow.**

1. **Arm gesture** — `input_HandleUnitActionClick` (`00417d20:29-41`, the
   NON-routed branch, entered only once the routed/Rally branch at the top
   of the function has already been ruled out): `movePoints(+0xa0) > 1` AND
   `UNITTYPE[type].col12 != 0` (`g_UnitTypeTable+0x58`, 0-indexed column 12,
   header `Charge?`, `docs/formats/spread.md:46-55`) → the charge row's own
   state `(&DAT_005286c8)[param_2]`, `param_2` = 3 (left panel) or 7
   (right), the row this click is called with (Stage 33: rows 0-2 are the
   portrait/stat/terrain toggles; the charge row is set to `1` for the
   current side by `ui_ResetUnit1PanelRows`/`ui_ResetUnit2PanelRows`, not by
   `0047ad20:53` -- unit-panel-strip.md "Stage 34 pins") `==1` → `audio_PlayUnitSfx(unit,4,1)` (SOUNDFX action 4 =
   Charge) + `DAT_004f4924=1`; `==2` → `DAT_004f4924=0`; either way
   `SendMessageA(hwnd,0x502,...)`, whose zone-0x35d/0x35e handler flips the
   row via `ui_FlipPanelRowState(3)`. So the click toggles: state 1 arms, state 2
   disarms. Ported in Stage 34 (#142). Read whole and confirmed
   verbatim against the brainstorm's citation — no correction.
2. **Cursor/mode affordance** — `input_GetSelectedUnitMode` (`00417bc0`,
   read whole): routed (`outcomeCode==2`) → mode 1 iff `movePoints >=
   UNITTYPE.MP` (the Rally cursor, §1a's `fullMP`). Not routed → mode 2
   (charge cursor) iff `movePoints>=2`, `Charge?`, class∈{1,5} or
   `formation==1`, `ai_DrlCountEnemiesWithinRange(unit,hex,class==1?2:
   class==5?4:0)>=1` (only when that radius is nonzero — class-1-formation-1
   and class-5-formation-1 both skip the enemy-count gate; radius is 0 for
   neither of those, so in practice the gate always applies for classes
   1/5), `supply>=2`, and `movePoints > 9` (class 1 formation 0, or class 5)
   or `> 6` (class 1 formation 1); else mode 0. Confirmed verbatim.
3. **Attack click (#114).** No weapon with Range ≥ 1 can issue a Charge.
   All four direct calls to `input_BuildAttackCommand` are in
   `input_HandleAttackClick` (`00416c10`). The builder copies nine dwords
   unchanged (`44c0f1..44c10e`). The caller loads weapon Range into EBX
   at `416c48` and compares it with 2 at `416c4f..416c52`.

   | Range | How the caller sets payload[2] | Builder call |
   |---|---|---|
   | ≥ 2 | 0 from ESI (`416c24`, `416cbe`) | `416cf6` |
   | 1 | EBX still holds Range after the optional move and formation commands. `416eac..416eaf` selects 1 (`416ed3`). | `416ee7` |
   | 0 | `416f2d..416f38` reads the Charge flag at `004f4924`. Clear selects 2 (`416f43`), set selects 3 (`416f9a`). | `416f57`, `416fb7` |

   Range 1 still runs the melee legality checks below, including the extra
   supply check for an armed Charge. A successful order always becomes a
   short attack. The debit and credit require payload[2] = 3 at
   `44d32a..44d332`, before any wrapper clears the flag. The Range 1 supply
   and pricing tests in `charge_test.cpp` cover both sides of this distinction.
4. **Legality gate** — `combat_DrlCanWeAttack` (`00491260`, read whole):
   `:66-77`, `DAT_004f4924!=0` → `FUN_00464a70(unit,targetHex,
   DAT_004f9ed4,1,&roll)` (`DAT_004f9ed4` = the penultimate move-path hex,
   `:47`); nonzero → clears the flag, becomes the refusal code. `:78-84`:
   ordinary `supply-1<0` gate (code 3, unconditional, both branches) THEN a
   SEPARATE `supply-DAT_004f4924-1<0` gate (code 6) — for an ordinary
   attack (`DAT_004f4924==0`) this duplicates the first gate exactly; for a
   charge (`=1`) it demands one extra point. Confirmed verbatim, including
   the "duplicate for ordinary attacks, +1 for charge" shape.
5. **Affordability** — `FUN_00464a70` (`combat_DrlCheckAttackMoraleAffordable`,
   00464a70, read whole; **STAGE 10's OWN NAME FOR THIS FUNCTION WAS
   MISLABELED — see "CORRECTION 1" below**): `threshold = 1.2` (class==5 &&
   formation==0) else `1.4` (raw doubles, both `.rdata`-immediate, not
   independently re-verified this pass — same encoding shape as the 3
   raw-PE-confirmed constants below); `an=combat_DrlCalcAttackNumber(unit,
   hex,fromHex,4,0)`; `ready=FUN_00465100(unit,hex,fromHex)`
   (`combat_DrlCalcChargeReadiness`, below); `ready < threshold-0.3` → 7;
   `an>threshold` → 0 (**free charge** — see CORRECTION note in §5's port
   rules); `troopsInHex==0` → 0; `effStr/troopsInHex > 6.0` → 0; ladder
   `roll=1..5` via `combat_DrlCalcAttackNumber(...,4,roll)` until
   `>threshold`, none clears → 7; `cost = g_UnitDataTable[DAT_005f3168]
   .strength * roll / 5` (integer division — the unit-zero quirk, below);
   `pool[side] < cost` → modal `0x66` (title 382, body 36) → 5; `cost>0` →
   confirm modal `0x70` (title 387, body 37, arg=cost) → IDYES(6):
   `*rollOut=roll`, return 0; declined → 5; `cost==0` falls through → 7 (the
   function's own trailing `return 7`, easy to miss — see §5's free-charge
   note). Every branch confirmed verbatim against the brainstorm; no
   corrections to the control flow itself.
6. **Apply** — `input_ApplyAttackCommand` (`0044d2b0`, read whole):
   `payload[2]==3` (`:23-32`) → `pool[g_CurrentPlayer] +=
   g_UnitDataTable[DAT_005f3168].strength * payload[8] / -5`;
   `g_UnitDataTable[DAT_005f3168].unk_0xd4+4 (historyStat) += payload[8]`;
   `DAT_004f4924=1` (re-armed unconditionally, regardless of the
   just-applied attack's own outcome — confirmed, no clear-on-attack site
   anywhere in this function); THEN dispatches to `FUN_0048aba0(unit,
   currentHex,targetHex,3)` — the SAME melee wrapper `payload[2]==2`
   (ordinary melee) uses, just with `param_4=3`. Confirmed verbatim.
7. **Combat** — `combat_DrlSetupCombatVariables` (`00495ea0:195`,
   `g_HthcfMode = DAT_004f4924`) and `0048aba0:42-43`
   (`g_HthcfMode=(param_4==3); DAT_004f4924=g_HthcfMode;`) confirmed
   verbatim. `0048aba0:329`: `if (DAT_00519e48!=0 || (local_14==0 &&
   g_HthcfMode==0)) goto <force second exchange>` — confirmed verbatim,
   matching combat.md's own corrected polarity (see the CORRECTION note
   added to combat.md by this pass). The rear-attack redirect `0048c510`
   (reached via `combat_DrlCheckRearAttack` from `0048aba0`, so a charge
   CAN land here) is symmetric, not an exception: `0048c510:41-42`
   (`DAT_004f4924=(param_4==3); g_HthcfMode=(param_4==3);`) and
   `0048c510:330` (`if (DAT_00519e48!=0 || (local_10==0 &&
   g_HthcfMode==0)) goto <force second exchange>`) both confirmed verbatim,
   byte-identical in shape to `0048aba0`'s own — **CORRECTION (Stage 11 T4
   spec review, 2026-09-10): combat.md previously stated `0048c510` has no
   `g_HthcfMode` conjunct at its second-exchange gate; that cited a
   different, later `local_10` decision (`0048c510:679-691`, a post-skip
   rout-recheck) by mistake, now fixed in combat.md's own two affected
   sections.** No practical port change: an ordinary un-toggled attack still
   has `g_HthcfMode==0`, forcing both wrappers' second exchange to fire
   unconditionally either way. `0048e740:38-39`/`0048dee0:34-35` both
   zero `g_HthcfMode`/`DAT_004f4924` unconditionally at entry — confirmed,
   a charge is melee-only by construction.

   > **Superseded by Stage 16 T1 pins (2026-11-20), combat.md Q7:** the `goto` target is not
   > "force second exchange": it sets the local to 2, which sends the attacker through
   > `00498990(0)` and skips exchange 2. `DAT_00519e48` is the attacker's outcome. Exchange 2
   > runs only for a Charge whose attacker's outcome is 0 and whose target hex is still
   > occupied, in both wrappers; an ordinary attack never has one.

8. **AI** — see "AI verdict" below; **CORRECTION 2, the brainstorm's second
   AI site is dead code.**

**Raw-PE verification (`gamefiles/WIN95/Cwg2.exe`, image base `0x400000`,
15-line Python section-table reader per the standing convention).**

| VA | section | file offset | value | matches brainstorm? |
|---|---|---|---|---|
| `0x4ea1e0` | `.rdata` | `0xe8be0` | `0.3` | yes |
| `0x4ea2b8` | `.rdata` | `0xe8cb8` | `6.0` | yes |
| `0x4ea118` | `.rdata` | `0xe8b18` | `4.0` | yes |
| `0x5f3168` | `.data` | beyond raw size (`0x16400`) | BSS, zero-filled | yes |

`0x5f3168` (`DAT_005f3168`, the roster-index used to price and credit every
charge) is corpus-EXHAUSTIVELY confirmed BSS-only: a full `objdump -d -M
intel` of the whole binary finds exactly SIX references to this address in
the entire `.text` section — `mov edx,[0x5f3168]` at `44d347`/`44d371`
(inside `input_ApplyAttackCommand`/nearby), `mov ecx,[0x5f3168]` at
`464be1`, `mov eax,[0x5f3168]` at `4759fa`, and `push 0x5f3168` (address, not
value) at `49e5a6`/`49ed1f` — the latter two inside `save_ReadSessionBlock`
(`0049e2d0`) and `save_WriteSessionBlock` (`0049ea60`) respectively, the
session-block save/load pair that also round-trips the neighboring
`DAT_005f3170` battle-turn counter. **Zero write instructions anywhere** —
matches the brainstorm's claim exactly. Since nothing ever initializes it
away from its BSS zero, `DAT_005f3168` is unconditionally roster slot 0 in
every real session: the charge is priced and credited off unit 0's own
`strength`/`historyStat`, never the charging unit's — a genuine original-game
quirk, not a decompilation artifact, and `0044d2b0:27`'s `historyStat +=
payload[8]` lands on that same unit 0.

**CORRECTION 1 — the existing `combat_DrlCheckAttackMoraleAffordable`
annotation (`sweep.tsv`, Stage 10 Task 7) and its cross-referenced
`g_SideMoralePool` global row (`globals.d/combat.tsv`) mislabel this
function's `payload[2]==3` sub-type as "surrender"/"compel surrender."
It is the Charge order, not surrender.** `re/export-resources/string_3.txt`
ids 36/37 — the exact two strings `00464a70` raises via this gate — read,
verbatim: id 36 *"You can not talk those boys into chargin' now. Give 'em
some time to recover, or win some real victories and raise the Army's
morale."*; id 37 *"They will do it for you, Sir, but you need to put your
silver tongue to work. (%d Army morale points needed to charge)."* Both
explicitly name "charge," never "surrender." This pass corrects the
stale wording in both annotation rows (function-name-adjacent evidence
text only — the function's own name, `combat_DrlCheckAttackMoraleAffordable`,
was already accurate and is kept) and updates the two stale `FUN_0047b6f0`
references the rename below required touching anyway.

**CORRECTION 2 — `ai_DrlExecuteOrder`'s own order-types-6/7 charge block
(`00475b00:398-430`, the brainstorm's "AI site A") is UNREACHABLE DEAD
CODE, not a live AI charge site.** Traced the function's own control flow
top to bottom: `ai_DrlExecuteOrder`'s FIRST live statement
(`local_40==6||7||9||10`) redirects to `ai_DrlRedirectOrder` and RETURNS,
before `local_4c=local_40` and the dispatch `switch` are even reached; no
assignment anywhere in the function's body (grepped every `local_40 =`) sets
it back to 6 or 7 before that switch. So the switch's own `case 6: case 7:`
arm, and every downstream `local_4c==6||7` check inside this function
(`:183`, `:254`, `:399`, `:479`) — INCLUDING the charge-decision block the
brainstorm cited — can never execute: any order arriving with type 6 or 7
is intercepted and diverted before local_40/local_4c can hold that value at
the switch. This is independently corroborated by the port's OWN
pre-existing RE work, not just this pass's fresh trace: `re/notes/ai.md`
(Stage 7 Task 12b) already documents "`6`, `7` ... planner-intent
codes — redirected before the switch, DEAD in-switch" for this exact
function, and `engine/src/rules/ai_planner.h`'s `AiAction` namespace
comment independently states "6/7/9/10 are PLANNER-INTENT-but-executor-dead
codes ... never directly executed — always resolved through
[ai_DrlRedirectOrder] before submission." `ai_DrlRedirectOrder`
(`00436230`, read whole) confirms the real destination: for order type 6/7
it dispatches by unit CLASS to one of `ai_DrlRedirectInfantry67` /
`ai_DrlRedirectCavalry67` / `ai_DrlRedirectEngineer` /
`ai_DrlRedirectSpecialist` / `ai_DrlRedirectScout` /
`ai_DrlRedirectArtillery67`. A corpus-wide grep for every caller of
`FUN_00464a70`, `FUN_004373d0`, and every reader/writer of `DAT_004f4924`
finds NONE of these six redirect handlers among them — the charge machinery
is untouched by any of them. **This means `ai_DrlProcessOrderMessage`
(`00476e60`) is the ONLY live AI charge site in the whole binary** — see
"AI verdict" below. (As a secondary, now-moot note: the brainstorm's own
citation of this dead block also mis-transcribed its comparison — the raw
bytes are `iVar3*0x96 < iVar1*100` (an INTEGER comparison, `0x96`=150
decimal, not a `0.96` floating ratio as the design spec's prose has it),
equivalent to `groupLeaderFireEstimate < unitFireEstimate * 2/3`. Recorded
for the historical record only; it does not matter which reading is right
since the block never runs.)

**AI verdict.** `ai_DrlProcessOrderMessage` (`00476e60:266-277`, read in
context): when `FUN_004752d0(...)==2` (`state_ClassifyHexOccupant`,
below — the target hex holds an enemy relative to the querying side) AND
`FUN_004373d0(unit,targetHex)!=0` (`ai_DrlShouldCharge`, below) →
`DAT_004f4924=1`, THEN `input_HandleAttackClick()` directly — bypassing the
panel-click gesture entirely (no `0047ad20`/panel-flag involvement, no SFX).
Confirmed verbatim, and confirmed live: `ai_DrlProcessOrderMessage` is
reached from `ai_DrlRedirectOrder`'s own live sub-handler paths (e.g.
`ai_DrlShouldAttackNow!=0` builds an order-type-3 record and calls
`ai_DrlProcessOrderMessage` directly, `00436230:32-42`) and is the function
orders.md §2 already dyntrace-verified (Stage 6 Task 4.6) as "**the exact
same** `FUN_00416c10` human clicks use" for AI attacks generally. `FUN_
004373d0` (`ai_DrlShouldCharge`, read whole): `supply<4` → 0 (no charge);
`own=FUN_00465a20(unit)` (`combat_DrlUnitFireEstimate`); `def=
FUN_00465370(firstHexOccupant)` (`combat_DrlHexFireEstimateSum`); `def<1` →
1 (charge); class==5&&formation==0 (mounted cavalry) → 1 unconditionally;
`own/def > 4.0` (`_DAT_004ea118`, raw-PE-confirmed above) → 1; else 0.
`combat_DrlUnitFireEstimate` (`00465a20`, read whole): `supply==0` → 0;
`FUN_00466190()` (unopened this pass — a global/day-phase multiplier, same
family as the boost table combat.md's Stage 8 turn-schedule pin already
covers) × `FUN_00466350(unit,99999,0,99999, Range>1 ? weaponRangeCol :
99999)` (unopened, a per-target fire-capability roll) × effective strength
(`combat_DrlEffectiveStrength`, scaled ×`_DAT_004ea340` if Range>1, further
×`_DAT_004ea348` if class==5&&formation==1), `combat_DrlRoundToInt`, capped
at 9999. `combat_DrlHexFireEstimateSum` (`00465370`, read whole): sums
`combat_DrlUnitFireEstimate` over every occupant of the unit's own current
hex. Confirmed verbatim (the design spec's Task 6 brief cites this same
function family as `fireEstimateBaseTerm` — this pass supplies the real
names).

**Auto-answer verdict (the computer's answer to the Charge confirm 0x70).**
`FUN_00477660` case `0x70` (`477799..4777cd`) answers Yes when
`g_SideMoralePool[0] >> 2 > DAT_004fd4cc`. The side test at `4777ab` is
dead, so the Confederate pool decides for either side. The Rally and the
Charge share this answer. `combat_DrlCheckAttackMoraleAffordable`
(`00464a70`), which raises the Charge's 0x70, never writes `DAT_004fd4cc`.
Its writers are `combat_DrlAttemptRally` (`463c6b`, `463d48`, the Rally
question's cost), `0047b6f0`'s `g_ScenarioLoaded == 0` branch (`47b8b4`,
never reached in a battle) and `FUN_00427070` (`42719c`, the dead
`Combat.c` twin of `00464a70`, whose own 0x70 does write it). So the
original answers a computer's Charge against the STALE cost of the last
Rally question asked by either side (0 if none this session), not the
Charge's own cost.

Port: `BattleScreenInput::issueAttackOrderWithChoice` answers with
`computerAcceptsMoraleSpend(state, attacker side, plan.cost)`. That uses the
attacker's own pool, a deviation (#302, deviations.md row 33, shared with
the computer's Rally), and the Charge's own just-computed cost, a
deviation (#319, deviations.md row 34).

**`combat_DrlCalcChargeReadiness`'s first term IS `stat7` (Organization) —
confirmed, brainstorm's citation correct.** `FUN_00465100` (read whole):
`((*(int*)(g_UnitDataTable[unit].unk_0x4+0x70) * 4 + leaderBlock+0x6c) *
g_FormulaAttackNumberFriendlyScale - abs(elev)*elev) *
g_FormulaAttackNumberFinalScale`, `elev = elevGrid[targetHex] -
elevGrid[fromHex]` (`g_MapHexGrid[..].unk_0x30+8`, the Stage 10 T6
elevation pin). `unk_0x4+N` is a POINTER-INDIRECT read (`unk_0x4` is a
field holding a pointer to the unit's own .UDT sub-record, sitting 4 bytes
into the outer roster struct), so `unk_0x4+N` lands at ABSOLUTE roster
offset `N+4` — the exact convention already established by
`combat_DrlRecomputeUnitMorale` (`00467860`, `combat.tsv`: "store the
result at `g_UnitDataTable[unitIdx].unk_0x4+0x78` (**absolute roster
+0x7c**, .UDT col 9 stat9)") and by the march-fatigue pair
`state_DrlApplyMarchOrgFatigue`/`HealthFatigue` (`0045df00`/`0045e100`,
`state.tsv`: `0045df00` writes `unk_0x4+0x70` and is documented "subtracts
... from **roster +0x74 (org)**"; `0045e100` writes `unk_0x4+0x74`,
"roster +0x78 (health)"). So `unk_0x4+0x70` = absolute `+0x74` = **stat7,
Organization** — exactly what the brainstorm's own parenthetical said. (An
earlier draft of this pin mis-paired the offsets against `battlefield.md`'s
row table without applying this same `+4` shift and wrongly flagged this as
a correction; reverted per spec review, citing the two pre-existing pins
above as the calibration.) `leaderBlock+0x6c` (the u7 slot, `av.tsv` row
`0044aed0`) was not independently re-verified this pass (already pinned via
a different task's own citation).

**Strings** (`re/export-resources/string_3.txt`, block 3 = ids 32-47;
titles from `string_24.txt`/`string_25.txt`; slot=(addr-0x5e0ab0)/4, id via
`0041a570`'s own `FUN_0041cb10(id,slot)` calls, method per §1a — every slot
below independently recomputed and matched against the cited line of
`0041a570`, not copied from the brainstorm):

| slot | addr | id | line | text |
|---|---|---|---|---|
| `0x23` | `DAT_005e0b3c` | 36 | `0041a570:71` | "You can not talk those boys into chargin' now. Give 'em some time to recover, or win some real victories and raise the Army's morale." |
| `0x24` | `DAT_005e0b40` | 37 | `0041a570:72` | "They will do it for you, Sir, but you need to put your silver tongue to work. (%d Army morale points needed to charge)." |
| `0x26` | `DAT_005e0b48` | 39 | `0041a570:71` (code 7) | "Sir, these lads might have charged for you earlier today, but they are losing heart. Try again when the Army's morale is higher." |
| `0x27` | `DAT_005e0b4c` | 40 | `0041a570:70` (code 1) | "Sir, there is no chance of attacking that enemy. Time is too short, they are too far away, and the countryside is unforgiving." |
| `0x28` | `DAT_005e0b50` | 41 | `0041a570:71` (code 2) | "This unit is so beat up, they wouldn't attack a chicken coop." |
| `0x29` | `DAT_005e0b54` | 42 | `0041a570:72` (code 3) | "What shall we do, stone them? We have no cartridges!" |
| `0x2b` | `DAT_005e0b5c` | 44 | `0041a570:74` (code 6) | "Sir, cartridges are too low to last through a charge. If we go in in line, we can get off one more good volley." |
| `0x2c` | `DAT_005e0b60` | 45 | `0041a570:75` (code 9) | "Sir, we cannot engage the enemy in this formation. Form the men up proper, and watch what they can do." (not a Charge-specific refusal — `input_HandleAttackClick`'s own attack-formation auto-fix, `combat.md`'s Dyntrace 2026-07-11 section, usually pre-empts this) |
| `0x17f` | `DAT_005e10ac` | 382 | `0041a570:` (id/slot pair `0x17e,0x17f`) | "NOTICE" |
| `0x184` | `DAT_005e10c0` | 387 | `0041a570:` (id/slot pair `0x183,0x184`) | "Morale Boost Question" |

Refusal-code → string mapping (`FUN_00490330`, read whole): 1→40, 2→41,
3→42, 6→44, 7→39 (default/no-code case, `ai_IsAutoPlayEnabled()==0` only, a
plain SFX 4 — no string); code 5 = "modal already shown by `00464a70`
itself," plays no additional string. Confirmed verbatim against the
brainstorm.

**Mode icon.** `ui_DrawUnitModeIcon` (`0049af00`, read whole) and its sheet
loader (`004554b0:109-115`, all `0x4a`×`0x19` cuts of `SCRNPART.LBM` via
`DAT_005815d0`) confirmed verbatim: mode 1 → `dd8`; mode 2,
`param_2==3` → armed?`dd4`:`dd0`; mode 2, else → armed?`de4`:`de0`; else →
`de8`. **`param_2==3` resolved**: sole caller is `ui_DrawUnitPanelElements`
(`0049afd0:104`, `ui_DrawUnitModeIcon(msgId,param_1,...)` where `param_1` is
this function's own panel-element loop index, called only for `param_1∈
{3,7}`); a mirroring guard (`:94-96`, `bVar3` true for `param_1==7 &&
g_CurrentPlayer==0` or `param_1==3 && g_CurrentPlayer==1`) SKIPS the icon
draw for the "wrong" slot given the current player — so in practice exactly
one of {3,7} ever actually calls `ui_DrawUnitModeIcon` per render, and it is
always the one matching `g_CurrentPlayer`. **Practical port rule: draw the
on/off pair for the CURRENT player's own side; `param_2==3` itself is an
internal coincidence of the panel-element loop, not something the port
needs to reproduce structurally.**

Dumped `SCRNPART.LBM` (ILBM/PBM, 640×480, ByteRun1-compressed, 256-color;
scratch Python reader, session scratchpad only) rows `0x133`-`0x165`, x
`0`-`0x128`, at 4× scale. Visually: **`de8` (0,0x133)** is bare wood-panel
background, no sprite — the "no mode" cell, matching its code role
(`else` fallback with no armed distinction). **`dd0`/`dd4`** (row 1, i.e.
y=`0x133`) both show the SAME artwork — charging infantry with a
Confederate battle flag under a bright sky — `dd0` in full bright color,
`dd4` visibly darker/desaturated (a pressed/"armed" look); **`de0`/`de4`**
(row 2, y=`0x14d`) are the identical pair with a Union flag instead. This
resolves the row/column split cleanly: the ROW (y=`0x133` vs `0x14d`)
selects Confederate-flag vs Union-flag artwork (which, per the `param_2==3`
mirroring above, always lines up with `g_CurrentPlayer`'s actual side, never
both at once), and the COLUMN within a row (`dd0` vs `dd4`, `de0` vs `de4`)
is the bright/dark "off vs armed" pair the code already established.
**`dd8`/`ddc` resolved**: both cells show the identical art — a brass
bugle/horn, no side distinction — confirming `dd8` (mode 1, Rally) is a
single universal icon with no armed toggle drawn, matching
`ui_DrawUnitModeIcon`'s own mode-1 branch (no `DAT_004f4924` check at all).
`ddc` is a genuine dead cell: a corpus-wide grep for `DAT_004f2ddc` (the
loader's own name for this cut) finds ZERO other references anywhere —
cut from the sheet at load time but never read by any code this corpus
contains. Left unpinned as to WHY it exists (likely a leftover from an
earlier, side-differentiated Rally-icon design that was simplified to one
shared icon); not chased further.

**Clips — already played, no gap.** `av.md`'s own melee/rear-attack clip
table (already pinned, not amended by this pass) has the Charge clip
(`attacker, e70, 5`) and handtohand clip (`defender, e70, 9`) firing
UNCONDITIONALLY on every attack that reaches `0048aba0`/`0048c510` — per
VIDEO.TXT's own comment, quoted in `av.md`: *"Charge combat: after defender
and attacker firing, show the defender's handtohand clip for each unit in
the hex, followed by the attacker's charge clip"* — the original's own
audio/video engine names ALL melee combat "Charge combat," not just the
HTHCF-toggled variant. The port's `engine/src/rules/presentation.cpp`
already emits `VideoAction::kCharge` (`:57`, marked `// unconditional`) and
`VideoAction::kHandToHand` (`:53`/`:81`) for the melee dispatch, matching.
**Verdict: no gap keyed on the HTHCF flag specifically exists or should be
added — Task 5 does not touch clip logic.**

**Port implications (binding values, Task 3-6):**

- `chargeReadiness`/`planCharge` per `combat_DrlCheckAttackMoraleAffordable`'s
  control flow above, unchanged from the design spec's own Task 3 brief —
  every branch this pass re-verified matches, including the readiness
  formula's first term: it reads `stat7`/Organization (confirmed above),
  so Task 3 reuses the port's existing `stat7` getter — no new roster
  field needed.
- The free-charge path (`an>threshold`, `troopsInHex==0`, or
  `effStr/troopsInHex>6.0`) returns `kNone`/`cost=0`/`needsConfirm=false`
  with the armed flag left SET in the original (§5's own citation) — the
  design spec's Task 3 brief already has this right; this pass found no
  code path that clears `DAT_004f4924` on any of these three returns
  (`00491260`/`00464a70` both read whole, confirmed).
- AI (Task 6): implement `aiShouldCharge` from `ai_DrlShouldCharge`
  (`004373d0`) exactly as ported above; do NOT port anything from
  `ai_DrlExecuteOrder`'s dead `:398-430` block (CORRECTION 2) — there is
  nothing there to port, it never runs. `combat_DrlUnitFireEstimate`/
  `combat_DrlHexFireEstimateSum` need `FUN_00466190`/`FUN_00466350`
  (both unopened this pass) or an honestly-disclosed approximation if the
  port's existing fire-estimate helpers don't already cover them.
- Auto-answer (Task 6): use the CHARGE's own cost, not a port-side replica
  of the `DAT_004fd4cc` staleness bug (see that verdict above).
- Annotation renames this pass made (functions.d): `00465100` →
  `combat_DrlCalcChargeReadiness` (probable — SHAPE-derived; the roster
  first term is `stat7`/Organization, confirmed above); `00465a20` →
  `combat_DrlUnitFireEstimate` (probable); `00465370` →
  `combat_DrlHexFireEstimateSum` (probable); `004373d0` →
  `ai_DrlShouldCharge` (probable); `004752d0` → `state_ClassifyHexOccupant`
  (probable — returns 0=empty/1=friendly/2=enemy relative to the caller's
  own side/unit); `0047b6f0` → `input_HandleUnitBoxClick` (probable — the
  PC_UNIT1 click handler; delegates straight to `input_HandleUnitActionClick`
  once `g_ScenarioLoaded!=0`, i.e. in every real battle; its own
  design-time-only body, `DAT_005f4f30`/`DAT_005f4f34`/`FUN_004caab0`, is
  UNRELATED to Charge and was not re-characterized this pass beyond what the
  existing `g_SideMoralePool` annotation already says).

**Unpinned, left for later passes:**

- `FUN_00466190`/`FUN_00466350` (inside `combat_DrlUnitFireEstimate`) — the
  day-phase multiplier and the per-target fire-capability roll; not opened
  this pass, needed for Task 6's port to be exact rather than approximated.
- `ai_DrlRedirectInfantry67`/`ai_DrlRedirectCavalry67`/etc.'s own bodies —
  confirmed (corpus-wide grep) that NONE of them touch the charge machinery,
  but their own actual order-emission logic (what DO they do for a
  Charge?-eligible unit, if not charge?) was not read this pass; possibly
  relevant to a future AI-quality pass, not blocking Task 6.
- `DAT_004ffe2c` (the `__adj_fdiv_m32i` alternate-division branch inside both
  `combat_DrlCheckAttackMoraleAffordable` and `ai_DrlShouldCharge`) — the
  SAME uncharacterized flag `combat.md`'s open item 4 already flags for the
  attrition formula; not independently chased here.
- `0047b6f0`'s own design-time-only body (`FUN_004caab0`, the `DAT_005f4f30`/
  `DAT_005f4f34` pair) — confirmed dead once `g_ScenarioLoaded!=0` (the
  existing `g_SideMoralePool` annotation's own reading, re-confirmed this
  pass) but not otherwise characterized; irrelevant to Charge.
- The Charge cursor's own bitmap identity (`0xcb2`) — out of scope per the
  design spec (filed as "the port's cursor is a placeholder pair").

## 2. Move gesture — click → dispatch chain

Confirms Stage 5's `input_PixelToHex` (`004748d0`)/`input_HitTestUnitsAtPixel`
(`00417a50`) pin and closes the "left-button branch" the Stage 5 residual
left unexplored. `main_MainWindowProc` (`0045eae0`) routes by Win32 message,
**not by target** — this is the whole gesture grammar:

| input | handler | role |
|---|---|---|
| `WM_LBUTTONDOWN` (no Ctrl) | `input_HandleMapClick(0)` `004161e0` | **order lane** — move/attack |
| `WM_LBUTTONDOWN` (Ctrl) / `WM_LBUTTONDBLCLK` | `input_HandleMapClick(1)` | same, alternate mode param |
| `WM_RBUTTONDOWN` (no Ctrl) | `input_ResolveClickTarget(0)` `00417010` | **selection lane** (Stage 5 Task 12) |
| `WM_RBUTTONDOWN` (Ctrl) / `WM_RBUTTONDBLCLK` | `input_ResolveClickTarget(1)` | same, alternate mode |

`input_HandleMapClick`'s live-play branch (editor mode off) reads the click's
hex via `input_HitTestUnitsAtPixel`, classifies it with `FUN_004752d0`
(0/1/2-ish tri-state: empty/attackable/friendly-reselect) gated by
`FUN_004b79b0` (visibility predicate; Stage 13 correction, not an alive test),
and on the move branch (`iVar7==1`) calls `state_ValidateMoveOrder`
(`0045bd70`, §3 below) with sound feedback; on success it builds and submits
the `'M'` move command. The attack branch calls `FUN_00416c10` (mainclik.c
— **resolved, Stage 6 Task 4.6 dyntrace, renamed `input_HandleAttackClick`**:
validates via `combat_DrlCanWeAttack` then builds/submits the tag-`'A'`
attack command via `input_BuildAttackCommand` (`0044c0f0`) — the SAME entry
point `ai_DrlProcessOrderMessage` (`00476e60`) uses for AI-issued attacks;
see combat.md's "Dyntrace 2026-07-11" section for the full dispatch trace
and its engine-verdict consequence). `input_PickUnitAtPixel` (`00417870`) is the **message-strip hint
classifier**, not a gesture handler: it returns one of eight small integer
codes (0x206-0x20d) that key the hint-string table Stage 5 already pinned
("LC - Move...", "LC for Data, RC Select stacked unit", etc.) — confirmed by
its own body reading the same hit-test/occupancy/side data the hint strings
describe.

### Cursor-shape table — BOUNDED, resolved structurally

The Stage 5 residual (sword/hand/arrow) is REGION-KEYED, exactly matching
gameplay.md §3's live finding ("THREE shapes total, region-keyed, NOT
target-keyed"). `input_OnMouseMove` (`0044e4f0`) → `input_CursorIdForUiMode`
(`0044e6c0`) looks up the mouse position against `g_MouseCursorAreas`
(`005f4d94`, already-annotated 0x10-stride rect+cursor-id records
registered per-phase by `state_BuildPhaseControls`), each area carrying ONE
fixed cursor id in its own record — there is no code path anywhere in this
chain that varies the cursor by *what* is under the pointer within a
registered area. The battle screen registers exactly the 3 areas gameplay.md
observed (map/panel/minimap); their concrete cursor-id → bitmap mapping
(`g_CursorShapeDefs`, `005f450c`) is a separate, already-pinned table.
**Verdict: the region-keyed model is code-exact and closes the residual; the
literal per-shape bitmap identities were not re-derived (Stage 5 already has
them) — no further RE needed here.**

## 3. Movement lane

### Legality / reachability — `state_ValidateMoveOrder` (`0045bd70`, drlmove.c)

Called BOTH silently (to probe reachability for the shading overlay, §3a)
and with sound feedback (the actual click, `param_7!=0`). Computes a path
via `state_ComputeMovePath` (`0045d600`), walks it hex-by-hex summing
`state_ComputeHexMoveCost` (`00414e30`, below) against the unit's current MP
(`unit.unk_0x9c+4`), applies the **ZOC block** (`state_IsZocHex` `0045d7c0`
tested on BOTH the from-hex and the to-hex, then compared against a
full type MP allotment (`UNITTYPE.MP`, `unitType+0x30`)), and on ANY failure
(no path, ZOC block, insufficient MP, partial-path-only) plays
`audio_StartSample(4,1)` — **this is the "No, sir" rejection voice**
(gameplay.md §1's "audio is the active rejection"; visual feedback is purely
the shading overlay itself, §3a, matching the capture's "no visual change on
reject"). **Exception**: on the no-path-found branch specifically, if the
unit's equipped weapon's range column (`g_WeaponTable` row `+0x8c`) is `>1`
AND the unit is in formation state 1 (`unit.unk_0x9c+0x14==1`, §3b), the
function shows a MODAL (`FUN_00483e50`) instead of playing the rejection
sound — a ranged unit in that formation state gets a dialog, not a voice
line, for this specific rejection path. The modal's exact wording wasn't
resolved this pass (string IDs only, not decoded text) — bounded, left for
whoever chases the full rejection-modal text inventory.

### MP cost — `state_ComputeHexMoveCost` (`00414e30`, newterr.c)

Assert `"gTerrFX[id][unit_class][formation].ID==id"` (`004edcf0`) pins the
**exact lookup axes**: the terrain-fx table `gTerrFX` is indexed
`[terrainFxId][unitType.class(+0x2c)][unit.formation(+0xb0)]` — MP cost is a
function of terrain × unit class × **FORMATION**, not a flat per-terrain
constant. This is the mechanism behind gameplay.md §4's non-constant
13→10→6→0 formation-toggle-MP-cost observation: **it isn't the formation
toggle's own cost that varies — the whole terrain-cost TABLE has a formation
axis**, and ordinary movement through the same terrain differs by formation
too. The result struct's `+0x10` field is the normal-movement cost, `+0x1c`
the **Flee** cost, not an attack-approach/night column (Stage 13 raw/corpus
pin below). Ordinary attack approaches use Move, exactly like ordinary moves. `state_ComputeHexMoveCost` also
applies the same ZOC test as `state_ValidateMoveOrder`.

### Move executor — `input_ApplyMoveCommand` (`0044d4e0`) → `state_ExecuteMoveOrder` (`0045c1e0`)

Assert `"Move Unit (%d) from Hex (%d) to hex (%d), fleeing_unit = (%d),
attacking_an_enemy = (%d)"` (`004f4174`) — this ONE function is shared by
ordinary moves, **flee-mode autonomous pathing**, and attack-approach
movement (its own params name all three). Per hex stepped: recomputes cost
via `state_ComputeHexMoveCost`, decrements the unit's MP, **writes the
stepped-into hex's owner-side byte** (`g_MapHexGrid[hex].unk_0x30+0xc =
unit.side`) — the VP-hex-ownership writer, unconditional, immediate, no
message (matches gameplay.md §9's "flag art flips IMMEDIATELY... No sound,
no message"; full VP-accrual/report semantics are RE-prep C's Task 4), and
re-centers the camera (`FUN_004b7660`, Stage 5's "CAMERA CENTRING —
RESOLVED") after EVERY hex step whenever `render_IsHexInViewport` (`00451d30`,
a viewport-membership test) says the destination hex just fell outside the
visible viewport (`FUN_004b79b0` visibility check also gates it). **Correction**:
this gate is IDENTICAL in both the MP-exhausted branch and the MP-remaining
continuation branch — it is a per-step "did the unit just leave the
viewport" check, not an MP-exhaustion-specific event; it reproduces
gameplay.md §1's combined "recenter-on-edge + recenter-at-end" behavior as
one uniform rule (the final step recenters too, simply because it's also a
step). On stepping into a hex carrying an ENEMY org
marker it issues `input_BuildOrgCaptureCommand` (`'E'`, §1/§3). MP feedback
updates only at path end (per-hex panel updates were not observed live and
the code confirms: the panel repaint call sits after the loop, not inside
it).

### Stacking gate — enforced INSIDE reachability, not as an error path

Confirms gameplay.md §12 exactly, at the code level. The Dijkstra step-cost
helper `state_MoveStepLegalCost` (`0045e900`) returns 99999 (infinite/
blocked) when a candidate hex already holds 2 units UNLESS
`state_IsEnemyOccupiedHex` (`0045d950`) — "hex occupied by a living enemy" —
excepts it; there is no separate "too many units" runtime rejection message.
(The `"Too many units per hex"` string `00405ff0` remains a **load-time**
scenario-authoring check only, per Stage 5's own citation — unchanged.)

**Stage 7 Task 1 full re-read — no infantry/mover-vs-occupant CLASS gate
exists; ground-truth conflict flagged, not implemented.** Andy's playtest
report ("two infantry cannot stack") sent this task back into
`state_MoveStepLegalCost`'s full body looking for a second, class-keyed
clause on top of the occupancy>1 cap above. A fresh read of the WHOLE
function (not just the previously-extracted clause) finds exactly one
class-conditioned branch, and it is NOT an infantry gate:

- **The clause**: before the already-pinned `occupancy>1 && !enemy` check,
  the function reads the MOVER's own UNITTYPE class (`+0x2c`, the same
  column combat.md's legend pins) and, iff (a global mode flag,
  `DAT_004f40f8`, is nonzero) OR (the mover's class is `0xb`/`0xc` —
  **Frigate/Gunboat**, combat.md's own class-legend identities, i.e. the two
  NAVAL classes) AND the candidate hex already has ANY occupant
  (`occupancy>0`, not `>1`) AND that occupant is friendly (same side) —
  returns blocked. This is a real, code-exact class rule, but its class set
  is `{11,12}` (naval/fixed), it keys on the MOVER's own class only (never
  compares against the occupant's class), and land classes — infantry
  (class 1) included — never trip it while `DAT_004f40f8==0`.
- **`DAT_004f40f8` traced to ground — CORRECTED (fix round)**: three writer
  sites read this pass, but only TWO are set/probe/reset sites: `FUN_
  0043a810` (an alternate-positioning/retreat-hex chooser) and `combat_
  DrlCanWeAttack` (`00491260`, the attack-approach reachability probe) each
  set it to 1, run a single `state_ComputeMovePath`/path-probe call, then
  reset it to 0 immediately after — a "strict stacking" MODE flag scoped to
  attack-approach path-probing. The THIRD site, `FUN_00498be0` (`DRL_
  combat_rule_check_morale_for...`, the morale-break retreat lane), is NOT
  a set/probe/reset site — its one `DAT_004f40f8` reference
  (`00498be0.c:84`) is a RESET to 0 only, guarding the call immediately
  after it (`FUN_0044d710`, line 86) — a defensive "make sure the flag is
  down" before that call, not a probe of its own. `FUN_0044d710` itself is
  the REAL retreat-move executor (confirmed reading its body fresh:
  clears `dugInFlags`, applies a class-conditioned formation-state clear
  for classes `{2,4,7,8}`, then calls `state_ExecuteMoveOrder` directly at
  line 22) — i.e. the morale-break retreat lane's `DAT_004f40f8=0` exists
  to guarantee the flag is off before the ACTUAL move executes (defensive,
  not exploratory), not a second path-probing use of the flag.
  `input_ApplyMoveCommand`'s (`0044d4e0`) own call chain into `state_
  ExecuteMoveOrder` never touches this global, so an ordinary click-to-move
  gesture always evaluates the clause above with `DAT_004f40f8==0` — only
  the mover-is-naval branch can ever fire for a real player move.
- **Widened per this task's Step 2 bounded list** — all read fresh this
  pass, none reads the OCCUPANT's class anywhere: `state_ExecuteMoveOrder`
  (`0045c1e0`, the move-order write path — applies MP/ZOC/viewport-recenter
  logic, no stacking-class read at all), `input_ApplyMoveCommand`
  (`0044d4e0`), `FUN_00415960` (the enemy-neighbor-count supply-pool
  gate — a hex tri-state classification loop, no class read),
  `loader_ReadUdtUnits`'s "Too many units per hex" load-time check
  (`00405ff0` — a flat `occupancy>1` scenario-authoring gate, class-
  agnostic, confirmed unchanged), and `FUN_004752d0` (the click tri-state
  empty/attackable/friendly-reselect classifier — side-only, no class read).
  The ONLY class read anywhere in the whole movement/validation lane is the
  MOVER's own class in the one clause above.
- **Verdict**: no mover-vs-occupant class-pair gate is findable in the
  movement/validation lanes. The single class-conditioned stacking rule
  that DOES exist (naval/fixed exclusivity, `{11,12}`) doesn't touch
  infantry and isn't an artillery pairing rule either — it contradicts, not
  confirms, the "two infantry cannot stack" ground truth this task set out
  to encode. gameplay.md's own §12 capture (a class-agnostic 2-cap, no
  per-class variation noted) is consistent with what this re-read finds for
  ordinary movement, and matches the port's current Stage 6 behavior
  unchanged. Per this task's own STOP condition ("the pinned gate
  contradicts Andy's ground truth... report, don't ship"): **not
  implemented** — flagged back to Andy/the coordinator rather than guessed
  at. If Andy's observation stands, the likely next move is either (a) a
  live-session re-check of exactly which unit types/scenario produced the
  "two infantry can't stack" observation (possibly two DIFFERENT classes
  were involved, or a naval/fixed unit was misidentified as infantry), or
  (b) a fresh RE pass at a currently-unread site outside this task's bounded
  list.

**Round 2 — click-classification lane swept too; still no occupant-class
read anywhere. Context found for the "arty+non-arty" phrase (it's an
EXAMPLE, not a whitelist), but the underlying "two infantry can't stack"
oracle observation remains unexplained by any code path read so far.** The
coordinator pointed this task at `input_HandleMapClick`/click-dispatch (§2
above) on the theory that the original might decide "issue a move" vs.
"open unit data / stay inert" for a friendly-occupied hex based on the
mover/occupant CLASS PAIR, upstream of `state_MoveStepLegalCost` entirely
(which would explain why the flood-fill's own cost function is
class-agnostic — the illegal gesture would never reach it). Read fresh, in
full, this round: `input_HandleMapClick` (`004161e0`), `input_
PickUnitAtPixel` (`00417870`, the hint-string picker), `input_
ResolveClickTarget` (`00417010`, right-click/selection lane),
`input_BuildMoveCommand` (`0044c130`), `FUN_00416c10` (the attack/approach
click handler), and — not previously read as raw disassembly, only
paraphrased via this file's own §3 summary — `state_ValidateMoveOrder`
(`0045bd70`) itself.

- **`input_HandleMapClick`**: the tri-state classifier `FUN_004752d0`
  (re-read this round too) returns EMPTY(0)/FRIENDLY(1)/ENEMY(2) purely by
  SIDE comparison — no class read anywhere in that function. The dispatch
  on its result (`iVar7==1` → build+submit an `'M'` move command via
  `state_ValidateMoveOrder`+`input_BuildMoveCommand`; `iVar7==2` with a
  living occupant → `FUN_00416c10`, the attack path) never reads either
  unit's class before choosing move-vs-attack-vs-inert. A friendly hex
  ALWAYS attempts a move (subject to `state_ValidateMoveOrder`'s legality,
  which bottoms out in the already-fully-read `state_MoveStepLegalCost`) —
  there is no separate "class pair says redirect to data panel" branch.
  (Superseded: the kind-1 branch calls `0045cd40`, the Stack-pair test, first;
  see "RESOLVED (#15)" below.) The
  one non-move outcome for a friendly hex is a same-hex-marker check
  (`g_MapHexGrid[hex].unk_0x0 == DAT_005e0644`) that posts a Windows UI
  message instead of building a command — this is a distinct special hex
  marker (looks like an org/HQ-panel trigger, not a class-pair gate) and
  fires on hex identity, not on what's occupying it.
  (Stage 33: `DAT_005e0644` is the selected unit's own hex, so this is the
  click on the selected unit's hex that toggles that player's panel views;
  unit-panel-strip.md "Stage 33 pins".)
- **`input_PickUnitAtPixel`** (the hint-string/cursor-text picker, not a
  gesture handler — confirmed again): DOES read the CURRENTLY-SELECTED
  unit's own class, but only to flag it naval/fixed (`class==0xb||0xc`,
  the SAME set as the movement-lane clause above) for a ranged-weapon hint
  variant, and separately switches the hint from "Move" (`0x206`) to
  "Data/select-stacked" (`0x207`) when a friendly hex already has 2
  occupants AND (the selected unit is one of them OR the hex's LOS/attack
  flag is set). That occupancy-2 condition is class-agnostic and is fully
  explained by the ALREADY-PINNED cap-2 rule: once a hex hits 2 occupants
  it's unreachable for a third unit of ANY class, so the hint naturally
  stops offering "Move" there — this is a downstream consequence of the
  existing gate, not an independent class-based one. This is also almost
  certainly the real mechanism behind the "LC for Data, RC Select stacked
  unit" hover string (`strings.txt` `00821274`) — a full-stack friendly hex
  reads as "Data" because the flood-fill already excludes it from
  `moveRange_`, not because of any per-unit-pair class test.
- **`input_ResolveClickTarget`** (right-click/selection lane): handles
  cycling through a hex's occupants (both friendly and enemy) via the
  hex's `+0x24` alternate-occupant-index field; reads SIDE via
  `FUN_004752d0` for its own branch dispatch, never class. This is the
  "RC Select stacked unit" mechanism — again, occupant-count based, not
  class-based.
- **`input_BuildMoveCommand`**: a pure 25-dword record writer (tag byte,
  target hex, mode flags) — no legality logic of any kind, class or
  otherwise; legality is already resolved by its caller before this runs.
- **`FUN_00416c10` — trigger condition CORRECTED (fix round)**: this
  function's own body has TWO attacker-self unit-type-table reads gating
  its post-attack formation follow-up (`00416c10:128-132`), not one — the
  class column (`+0x2c != 5`, not-Cavalry, as before) AND a `+0x4c` column
  read (`!= 0`) on the same selected unit, ANDed with the formation-state
  check. `+0x4c` is the SAME offset this file's own §3b already identifies
  as the "can change formation" capability column (from `state_
  ApplyFormationChange`'s independent gate) and the same offset `FUN_
  00415420` reads in an unrelated terrain-blend context — plausible same
  identity by column-offset correlation, but NOT independently re-derived
  in `FUN_00416c10`'s own context this pass, so flagged as an open
  cross-reference, not a confirmed re-read. Both reads are self-referential
  (the SAME selected/attacking unit, `pppppuVar5`/`DAT_005e1730` — never
  the target), so the "no occupant-class comparison" conclusion is
  unchanged; only the count/description of the attacker-self reads was
  incomplete.

  **The dispatch condition that reaches this function from `input_
  HandleMapClick` was also wrong and is the more significant fix.** Re-
  deriving the `LAB_00416b7a` guard (`004161e0:301-306`) directly: it
  reads `if (((iVar7!=2) || occupant-visible) && ((iVar7==1) || (weapon-
  range-field==0))) return 0; FUN_00416c10();`. Evaluating this for each
  hex-classification value `iVar7` retains from the earlier `FUN_
  004752d0` call: when `iVar7==1` (**FRIENDLY hex**), BOTH conjuncts are
  unconditionally true (`iVar7!=2` is true, and `iVar7==1` is true) —
  the whole guard is always true, so the function ALWAYS returns 0 first.
  **A friendly-hex move failure can NEVER reach `FUN_00416c10`** — the
  previous "reached when a friendly-hex move fails and the mover has a
  ranged weapon" characterization was wrong on the friendly-hex premise
  itself. The two cases that DO reach it via this fallback (tracing the
  `joined_r0x00416b1a` gotos back to their own branches, where `iVar7`
  keeps whatever value the earlier classification gave it): (a) `iVar7==0`
  (an EMPTY target hex) with a failed move, reaching `FUN_00416c10` only
  when the selected unit's weapon-range field (`+0x90`, the same
  weapon-table offset the hint picker reads) is nonzero — a ranged unit's
  failed empty-hex move is retried as an attack-approach; (b) `iVar7==2`
  (an enemy-occupied hex) whose occupant tests DEAD at the guard's own
  fresh `FUN_004b79b0` re-check — that case falls through to `FUN_
  00416c10` unconditionally, independent of weapon range, since the first
  conjunct alone is already false. Net: `FUN_00416c10` is an
  empty-hex/dead-occupant attack-approach fallback, never a friendly-
  occupied-hex one — reinforcing, not weakening, the "no stacking-class
  gate here" verdict (a friendly hex's move failure has NO fallback path
  into this function at all, ranged weapon or not).
- **`state_ValidateMoveOrder`** (`0045bd70`, read fresh as raw decompile
  this round, not just paraphrased): computes the path via
  `state_ComputeMovePath`, walks it summing `state_ComputeHexMoveCost`
  against remaining MP, applies ZOC, and plays the rejection sound on
  failure — exactly matching this file's existing §3 "Legality" summary.
  Confirmed no DIRECT `DAT_004f40f8` token anywhere in its own body.
  **CORRECTED (fix round) — the "never touches that flag" isolation claim
  was overstated.** At `0045bd70:58`, `state_ValidateMoveOrder`
  conditionally calls `combat_DrlCanWeAttack` — itself one of the two
  confirmed set/probe/reset `DAT_004f40f8` writers above — when `param_4
  ==0` (ordinary, non-attack-approach move mode) AND `param_3!=0`, where
  `param_3` was reassigned earlier in the function (`0045bd70:52-54`) to
  `state_BuildTerrainEffects(...)+0x18`, an "attack-approach required for
  this terrain" flag read off the destination hex. So an ORDINARY move
  validation CAN indirectly exercise the flag via this nested call when
  the target terrain demands an attack-approach path. Net behavior is
  still unchanged from the earlier claim's bottom line — `combat_
  DrlCanWeAttack` always resets the flag to 0 before returning, so it is
  reliably back at 0 before any actual move step executes — but the
  mechanism is "indirect exercise via a nested call, always cleaned up
  before use" rather than "never touched." The coordinator's specific
  "does the click-time path builder run the flood with the strict
  naval-exclusivity flag SET (left on) for the move itself" question is
  still answered NO: the flag is never left set across an actual move.
- **On the "arty+non-arty" phrase's real origin** (traced to the Stage 6
  pass-4/commit `556a67e` history, not this file previously): it was the
  IMPLEMENTER's own paraphrase of Andy's verbal description of one EXAMPLE
  of a legal stack while fixing an over-blocking pass-3 "friendly hex is
  always inert" input bug — the commit message explicitly says "no
  class-pair rule is pinned" at that time. The later, separate "(c1) Two
  infantry CANNOT stack" finding (Stage 6 PR carryover, an oracle answer
  from Andy testing the ACTUAL original executable) is the real ground
  truth this task chases; it was never itself tied to a specific
  artillery-pairing claim — "likely arty↔non-arty pairs only" was this
  project's own speculation about WHAT the gate might be, not something
  Andy stated the gate must be. That speculation is not supported by
  anything read in either lane so far.
- **Verdict, Round 2** (superseded by "RESOLVED (#15)" below): the click-classification lane is now exhausted the
  same way the movement lane was — every function in the click→dispatch
  chain was read in full and NONE of them compares the mover's class
  against the occupant's class. The only class reads anywhere in either
  lane remain: (a) the mover's own naval/fixed-class check (`state_
  MoveStepLegalCost`, `input_PickUnitAtPixel`'s hint variant), and (b) the
  attacker's own not-Cavalry formation check (`FUN_00416c10`). No
  code-inspectable site produces "two same-class (or two infantry
  specifically) units cannot stack." Per Andy's own "oracle sessions are
  ONLY for what code inspection can't settle" rule (this file's own
  standing directive), this has now crossed that line: two full lanes are
  code-inspected and empty. **STOP, second time, with the full trail above**
  — the next move needs Andy's input, either (a) a controlled live retest
  in the original (exact unit classes, formations, MP, and hex/ZOC state
  recorded, to rule out a misattributed rejection — e.g. an out-of-range
  hex, a ZOC block, or a third unit already on the hex, any of which would
  look like "can't stack" without being a class gate), or (b) pointing this
  dig at a specific site outside both bounded lists above (e.g. combat-side
  retreat/displacement code, campaign/org-level restrictions, or scenario
  `.MHX`-level per-hex stacking rules) if Andy is confident the observation
  was clean.

**STATUS (Stage 7 Task 1, end of this dig round).**

- **Pinned positives**: `state_MoveStepLegalCost` (`0045e900`) has a real,
  code-exact mover-class-conditioned rule — the mover's own class in
  `{0xb,0xc}` (Frigate/Gunboat, the naval/fixed classes) requires the
  candidate hex to have ZERO friendly occupants, stricter than the general
  cap-2. That rule's own bypass, the mode flag `DAT_004f40f8`, is now fully
  pinned across all three writer sites, correctly distinguished by role:
  two genuine set/probe/reset sites (`FUN_0043a810`'s alternate-hex/retreat
  chooser and `combat_DrlCanWeAttack`'s `00491260` attack-approach probe,
  each setting it to 1 only transiently around a single path-probe call
  before resetting to 0) plus one defensive reset-only site
  (`FUN_00498be0`'s morale-break retreat lane, which merely zeroes the
  flag as a guard immediately before `FUN_0044d710` — the real retreat-move
  executor, which calls `state_ExecuteMoveOrder` directly — never itself
  setting or probing it). Net effect unchanged: a "strict stacking" mode
  scoped to attack-approach path-probing, never left set across an actual
  move (ordinary OR retreat), whether reached directly by an original
  writer or indirectly — `state_ValidateMoveOrder` (`0045bd70:58`) can
  itself trigger `combat_DrlCanWeAttack`'s set/probe/reset cycle when an
  ordinary move's destination terrain demands an attack-approach path, but
  that nested call always cleans the flag back to 0 before returning.
- **Two exhaustive negatives**: (1) the movement/validation lane —
  `state_MoveStepLegalCost`, `state_FloodFillMoveRange` (`0045e520`),
  `state_ExecuteMoveOrder` (`0045c1e0`), `input_ApplyMoveCommand`
  (`0044d4e0`), `FUN_00415960`, `loader_ReadUdtUnits`'s load-time check
  (`00405ff0`), `FUN_004752d0`, `state_IsEnemyOccupiedHex` (`0045d950`),
  `FUN_00415420`; (2) the click-classification lane —
  `input_HandleMapClick` (`004161e0`), `input_PickUnitAtPixel` (`00417870`),
  `input_ResolveClickTarget` (`00417010`), `input_BuildMoveCommand`
  (`0044c130`), `FUN_00416c10`, `state_ValidateMoveOrder` (`0045bd70`). Every
  function in both lists was read in full this pass; none of them ever
  compares the MOVER's class against the OCCUPANT's class.
- **Three corroborations that the original's runtime rule is
  class-agnostic cap-2**: (a) `state_MoveStepLegalCost`'s own
  already-pinned second clause (`occupancy>1 && !enemy` → blocked, no class
  term); (b) gameplay.md §12's live oracle capture, itself already
  class-agnostic (no per-class variation observed); (c) `input_
  PickUnitAtPixel`'s "Move"→"Data" hint switch at `occupancy==2`, which is
  fully explained as a downstream consequence of (a) — a full hex is
  unreachable for a third unit of ANY class, so the hint naturally stops
  offering "Move" there, with no separate class test of its own.
- **556a67e provenance note**: the "arty+non-arty pairs" phrasing traces to
  commit `556a67e`'s message (Stage 6 pass-4 item 1), where it was the
  implementer's paraphrase of ONE EXAMPLE Andy gave while describing an
  unrelated over-blocking input bug — that commit explicitly states "no
  class-pair rule is pinned" at the time. The later, separate "(c1) two
  infantry cannot stack" oracle finding never itself specified a
  unit-pairing shape; "likely arty↔non-arty pairs only" was this project's
  own speculation, not an owner assertion, and nothing read in either lane
  supports that specific shape.
- **ORACLE-PENDING (Stage 7 Task 1): Andy retest — see stage7 batch.**

**RESOLVED (#15): the human path's Stack-pair site is `0045cd40`.** The two verdicts above, and Stage 7
Wave 5 Task S's sweep, missed one call in `input_HandleMapClick`. The decompile shows it as a bare
`FUN_0045cd40()`. The chain, from bytes:

- **Kind 1.** `004161e0` `416a0e..416a2c`: when `004752d0` classes the clicked hex as kind 1 (its first
  occupant is the mover's side), the first call is `0045cd40(selected [0x5e1730], hex)` at `416a20`.
  - On 0, `416a2c je 416b7a` → `416bac cmp kind,1; je 416bfb` → return. That is a silent refusal: no No_sir,
    no modal, and neither `00475450` (leader levels) nor `state_ValidateMoveOrder` runs.
  - On 1, the click goes on to `00475450` (`416a3f`) and `0045bd70` (`416a65`) as before.
- **`0045cd40`** returns `00475a20(unit, hex) == 1` (`45cd4a..45cd5c`). Its modal arms for 2, 3 and 4
  (`45cd5d..45cdc8`) are dead, because `00475a20` returns only 0 or 1 (`475af3 cmp eax,1; sbb; inc`).
- **`00475a20`** checks three things, in order:
  - the hex is not −1 (`475a29`);
  - its 00414c40 seed record's Move `+0x10` is > 0 (`475ac1..475acd`);
  - `004dca30(col, row, unit, 0)` admits it (`475aeb`).
- **`004dca30` flag 0** adds:
  - `00475620` playable (`4dca49`);
  - fewer than 2 occupants (`4dcaa5`);
  - a lone occupant that is the unit itself is admitted (`4dcaea`);
  - a lone occupant of the other side is refused (`4dcb05`);
  - the Stack pair: both UNITTYPE `+0x34` nonzero and different (`4dcb2c..`);
  - `00415680(col, row, unit, 0, 0)`, the Move range [1,19] and the coast ladder.
- **Empty hexes (kind 0)** never reach `0045cd40`.

Probable cause of the miss (inferred, not recorded): the Stage 7 sweep listed direct `004dca30` callers,
and `00475a20` sits in drlai.c's range, so `475aeb` reads as AI movement. The full caller list (`--xref 004dca30`, 31 sites;
`--xref 00475a20`, 6 sites):

| site(s) | function | role |
|---|---|---|
| `475aeb` via `0045cd40` `45cd4a` | `00475a20` ← `004161e0` `416a20` | **human click on a kind-1 hex (the #15 site)** |
| `45cf75` | `0045cdd0` (the step) | human and AI walks: under fog, the first sighting stops the walk only on an admitted hex (spotting.md V3; the port's `spotOnStep`) |
| `475aeb` via `476228`, `477d1b`, `477f36`, `478284` | `00475a20` ← `00475b00`, `00477b90`, `00477e50`, `004780d0` | AI executor and combat-line builder |
| `491c0d` (via `00475a20`) | `00491b00` ← combat (`491a77`, `4940bc`, `49491e`, `494c47`) | combat retreat hex |
| `4365d6`, `439509`, `439617` | `00436540`, `00439400`, `00439580` | AI redirect tree |
| `43c262`, `43c2c9`, `43c330`, `43c397`, `43c3fc` | `0043c120` | AI adjacent free hex |
| `47658f` | `00475b00` | AI "dance" (actions 6/7) |
| `48a5d4`..`48aabb` (8) | `0048a490` | retreat search / flank fallback |
| `4981a5`, `4983b5`, `4985d8` | `00498000`, `00498220`, `00498430` | move stop along a path: AI (`0043xxxx`, funnel `47750f`), rout flight (`497cf6`) and **voluntary withdrawal** (`004975e0` `4976f2`); AI walk; AI |
| `4987c7`, `4988a5`, `4988dc` | `00498710`, `00498810` | flee targets for the rout flight (`00497760`) and for the **voluntary withdrawal** (`004975e0` `4976ab`/`4976b9`), which `0045bd70` starts on modal 0x74 Yes (a human click); the port's `stopHexAlongPath`, HQ-leg and `supplyFleeTarget` apply `admitsAt` flag 0 there |
| `4989d9`, `498a45`, `498aec` | `00498990` | combo relocation |
| `4c03e8`, `4c0423` | `004c0320` | reinforcement arrival |
| `4176d8` | `00417610` (param 0) | editor stacked-unit relocate (caller `00415f63`) |

`004dcba0` (`004165d9`) is an inlined copy of `004dca30` over the placement buffer at `0x5072e0`. Its
caller is `004161e0`'s `g_EditorMode != 0` branch, so it is editor only.

**Port.** `evaluateMoveStep` marks a hex with one friendly occupant that fails `stackPairAllowed` as
transit-only, and `legalMoves`/`computeMovePath`/`previewMovePath` refuse it as a destination. For every
hex the flood reaches, that equals `0045cd40`:

- the flood's `00475620` test covers playability;
- the cap of 2 covers the occupant count;
- kind 1 covers the side;
- `moveCost`'s `stepAdmits` has already applied `00415680` flag 0 to the same 00414c40 seed for the hex.
  That covers the Move > 0 test and the Move range [1,19] with the coast ladder.

**The click (#455).** `BattleScreenInput`'s friendly-hex click applies `0045cd40` itself: `admitsAt` with
flag 0. 00475a20's Move > 0 test lies inside that flag's Move range [1,19]. A refusal is silent. An
admitted hex goes to `issueMoveOrder`, the port's `0045bd70` call with the feedback flag set, because kind 1
skips the `416958` clear. That call moves the unit, or plays No_sir with the refusal hint, as on an empty
hex.

`0045bd70`'s NOTICE 0x66 arm (`45be14..45be53`: no path, the feedback flag, weapon Range > 1 at `45be40`,
formation 1 at `45be4a`; title 382 "NOTICE", body string 668) is ported in `issueMoveOrder` for both click
kinds (#455).

- **"No path" is bounded by MP.** For the click, `0045bd70` passes `0045d600` a zero flag, so its budget is
  −1 (`45d601`). `0045e520` reads that as the unit's current MP `+0xa0` (`45e612..45e631`) and drops a step
  whose running total exceeds it (`45e7ec..45e7fa`). `0045d650` then returns count 0 for an unreached hex
  (`45d6b6`). The port's `computeMovePath` is bounded the same way (subject to movement.h's disclosed
  collapse-to-1 difference).
- **Who can get it.** Weapon Range > 1 belongs to artillery (classes 7–10) and ships (classes 11/12, Range
  6–15). Ships have no formation-1 TERRFX rows and Form Change 0, so only a deployed battery qualifies. Its
  Unlimbered rows have Move 0 on every terrain (the CD's TERRFX.TXT is identical), so it has no path
  except onto a hex whose `.TMD` column 1 adds Move (`00414bc0`, `docs/formats/tmd.md`; a ford).
- **Kind 1.** `0045cd40` refuses a friendly-held hex for a deployed battery unless the hex is such a ford.
  On a ford it admits (`00415680`'s Move range [1,19] includes the column-1 term). The NOTICE then shows
  when the battery's MP is short of the ford's Move. A probe over the 213 bundled scenarios moved each
  scenario's first deployed-battery candidate beside every free ford (column 1 in 1..19): 3,343 probes,
  `admitsAt` admitted all of them, `computeMovePath` found none at MP 0 and all at MP 20
  (`re/export/pinsA-evidence/ford_probe.cpp`, `.log`).
- **Kind 0.** A deployed battery with `Indirect?` 0 keeps the feedback flag (the clear at `41690a..416958`
  needs `Indirect?` != 0), so its click on any empty hex it cannot reach shows string 668 (`0041a570` slot
  0x1f2): "General, this battery is not equipped with weapons capable of indirect fire attacks. ...".
- **Unspotted kind 2.** A hex whose first occupant is an unseen enemy (`004b79b0` 0 at `4168f7`) takes
  the kind-0 path. Its flag clear skips the `Indirect?` test (`416901 je 41693c`), so every formation-1
  unit validates silently. After a failed move, `416ba0`/`416baa je 416be5` calls `00416c10` for every
  weapon. The port computes the same flag and fall-through in `handleMapLeftClick`. The attack treats the
  unseen enemy as any target: `00416c10`, `00490430` and `00491260` never call `004b79b0`, and `00490430`'s
  target `+0xf4` reads (`490689`, `4906f0`) sit in the indirect block, so the port's eligibility has no
  visibility gate either.

`0045bd70`'s routed arm (`45bda9..45bdc4`) runs before any path work and ignores the feedback flag:
`00483e50(0x66, 3, 0, 382 "NOTICE", 167 "Sorry, General. We love our country so much, we are running back
to it!")`, return 0, no No_sir. The port stashes it in `issueMoveOrder` like the battery NOTICE. Either
NOTICE returns 0 to `004161e0`, which then reaches `416b7a`; the port holds that attack until the NOTICE is
dismissed (`takeDeferredAttack`).

**The attack after the 0x74 question (#463).** `45c183..45c1cf` asks 0x74 only with the feedback
flag set and a path found. Yes submits the withdrawal move (`004975e0`, `49771f..497747`) if possible.
Either answer returns 0 to the click, so `416b7a` runs after the walk. For kind 2, `416b98..416baa`
reads the clicked hex's first occupant again and goes to the attack if still unseen. Otherwise
`416bac..416be3` admits only a non-friendly click with an indirect weapon. The attack (`416be6`)
therefore uses the unit's new hex after a withdrawal. Formation 0 with Form Change ends silently
at `00490430` code 10 for an indirect weapon. Class 12 boats with Form Change 0 can still fire.
The port holds the click through the question, walk and any board-exit offer. It drops the order
if the unit exits, so the next unit cannot inherit that click.

### 3a. Movement-range shading — MECHANISM RESOLVED (corrects the MASK*.LBM hypothesis)

**The plan's MASK0-4/HMASK/NMASK/NHMASK hypothesis is WRONG** — cross-checked
against disassembly per the standing "shard vs capture disagree → drop to
raw disassembly" rule. `unitgfx.md`'s own Q3 section had ALREADY confirmed
this (round-4 fidelity pass, pre-dating this task): `render_LoadTerrainMasks`
(`00442490`) loads MASK0-4/HMASK0-4 as **terrain** TerrFx-page overlay art
(MASK0 = road-segment pieces, MASK2-4 = a tessellated hex fire/damage
texture) and they are "Not in the unit path" at all — confirmed independently
again this pass (no caller of the mask sheets anywhere near the
move-range/selection code).

**The real mechanism**: `state_FloodFillMoveRange` (`0045e520`, drlmove.c) —
a Dijkstra/priority-queue flood-fill from the selected unit's current hex,
budget = remaining MP or a class-derived allowance. Its open list (`0045e340`)
keeps equal costs in insertion order, so ties go to the hex queued first
(addendum A0 to `re/export/stage44-evidence/pins-rout-target.md`; ported for
ordinary moves in Stage 49, #231). Per-hex step cost via
`state_MoveStepLegalCost` (the Stacking gate rule above lives here too). Writes an
accumulated-cost grid AND marks each reached hex's
`g_MapHexGrid[hex].unk_0x6c+0x20` **"reached" flag** (a 4-byte record,
`{1,0,0,0}`). The render-side reader is `g_MoveRangeUnreachableTile`/
`g_MoveRangeUnreachableTileHalf` (**MAPBITS.LBM**, not MASK*.LBM — registered
by `render_LoadMapBits` `00443dd0`, the SAME loader/sheet as the org markers,
dug-in shovel, stack pips, and the big-star cell, §7) — drawn by the
per-hex decoration pass (`FUN_004b7a40`) whenever the reached flag (or the
sibling attack/LOS flag at `+0x24`, written by the artillery/naval LOS-range
setter `FUN_00433150`) reads 0. This retroactively explains why the tile is
named the way it is in MAPBITS' own layout — it's one more small UI marker
cell in the general-purpose HUD-marker sheet, not a dedicated fullscreen
mask overlay.

**PORT DIVERGENCE (Stage 6 playtest bug 10, deliberate — T-backlog):** the
`+0x24` attack/LOS un-shade flag above is written ONLY by `FUN_00433150`, for
the artillery/naval classes, and it marks that unit's firing FAN (a range of
reachable-to-fire hexes), NOT enemy-occupied hexes. For an ordinary
infantry/cavalry unit the original writes no `+0x24` at all, so a
melee-adjacent enemy stays SHADED in the original — only the reached
(move-range) flag un-shades for those classes. The port instead un-shades
EVERY `canAttackHex` target (any enemy-occupied hex the selected unit can
attack) for ALL classes, so it un-greys MORE than the original for melee.
This is an intentional generalization taken to satisfy the owner's playtest
report ("attackable enemy units shouldn't be greyed on your turn") — the port
has no LOS-fan setter and no per-class attack-flag machinery, so keying the
un-shade off the already-ported `canAttackHex` predicate is the closest
faithful analog. A future fidelity pass that ports `FUN_00433150`'s LOS-fan
could narrow this back to arty/naval-only + the true firing fan if the
melee-stays-shaded behavior turns out to matter. Implemented in
`BattleScreenInput::recomputeMoveRange` (attackable set) →
`MapRenderer::renderUnits` (shading exclusion).

**PASS 4 REFINEMENT (playtest pass 4, owner's rule — authoritative):** the
un-shade set is now **MOVE-AND-ATTACK reachability**, not current-position
reach. The owner's rule: "the shading should only be atop opposing units that
CAN'T be 'moved to and attacked' that turn." A cavalry with full movement was
greying every enemy except the single adjacent one, even though it could
clearly move next to the others and attack them this turn. So an enemy hex is
un-shaded iff the selected unit can attack it from its CURRENT hex **OR** from
any hex in its move range — i.e. `∃ h ∈ moveRange_ with the enemy within the
unit's weapon reach of h`. `moveRange_` **already contains the current hex**
(`floodFillMoveRange` seeds `reached[unit.hexId]=0`), so it IS `moveRange_ ∪
{current}` — the implementation loops over `moveRange_` alone, with no separate
current-position probe. Attacking after a move costs NO
move points (attack spends supply, not MP — combat.md CR-0xd; the original
allowed Radford's move+attack), so every reachable hex qualifies as a firing
position; there is no "must retain MP to attack" gate. The
position-independent `canAttackHex` gates are kept GLOBAL: a unit that has
already fired or is out of supply can't attack from anywhere → the whole set
empties. The reach test is factored into `rules::withinWeaponReach` (the
position half of `canAttackHex`, extracted so it can be evaluated from
hypothetical move-destination hexes); `canAttackHex` now calls the SAME
predicate, so the forward-gate and the shading overlay never diverge.

Entry wrapper `state_RecomputeMoveRange` (`0045d5d0`) is the single
re-entry point: called from `input_SelectUnit` (`0044a790`) on selecting a
unit (only for "ordinary" movement classes — naval/artillery classes 7-10/
0xb/0xc instead get the LOS-range setter `FUN_00433150`, per
`input_SelectUnit`'s own class-branch), and again from
`state_ExecuteMoveOrder` after each stepped hex and from
`state_ApplyFormationChange` after a formation toggle (since formation
shifts the `gTerrFX` lookup, §3b) — this is the code source of gameplay.md
§1's "Shading recomputes live" observation, exactly.

### 3b. FORMATION system

Order writer: `state_ApplyFormationChange` (`0045dc00`, drlmove.c), assert
`"Change Formation (%d)"` (`004f42a4`), reached via `input_ApplyFormationCommand`
(`'F'`, `0044cee0`) which plays `audio_PlayUnitSfx(unit,1,1)` first (note:
this is the unit-flavored sample player, distinct from the plain
`audio_PlaySfx(0x41b,1)` rejection sound `state_ApplyFormationChange` itself
plays on any of its three rejection branches below).

- **Pre-check** (`0045d9c0`, asked by the Formation button, 'F' and menu 0x9c99): it calls its silent
  twin `0045db30` first (45d9d8), which returns 0 for the leader-reassign mode (`DAT_004ffa08`), a routed
  unit (`+0xac == 2`), the type's `+0x4c` 0, a terrain Form below 1, MP 0, or MP short of the Form cost.
  ButtonBar1's repaint asks the same twin for the button's icon (4bb485). The port's `checkFormationToggle`
  has every test but the leader-reassign one (routed added in Stage 56, #306). The applier `0045dc00` has
  only its own gates (`+0x4c`, the Form cost resolved, at least 1, within MP) and no routed test: the 'F'
  handler `0044cee0` calls it at 44cf29 with no pre-check, and the attack click's reform (`00416c10`,
  416e31..416e7c) has none either, so a routed unit in column still reforms to attack. The port's
  `applyFormationToggle` keeps only the applier's gates; `issueFormationToggle` asks `checkFormationToggle`
  first, as its callers (the button, the AI chain) come through `0045d9c0`.
- **Morale after a formation change (#312).** Both a direct order and the reform before an
  attack (00416e31..00416e7c, command builder 0044c200 writes 0x46) enter 0045dc00 at 0044cf29.
  Its first store (0045de1e..0045de2c) uses the old formation. After the flip (0045de30..0045de4f)
  the tail calls 004175e0 at 0045dee7. Selection (004175f6 → 0044a790) redraws the panel
  at 0044a8a0 only if 004b79b0 reports the unit visible. That draw (0049de60) stores morale
  again at 0049d31b or 0049c6e3 using the new formation (00414c93). This includes visible
  computer units. An unspotted opposing unit under fog keeps the first value.
- **Capability gate**: unit-type column `+0x4c` ("can change formation")
  must be nonzero, else a rejection modal (no MP spent).
- **MP cost**: `state_BuildTerrainEffects`'s own `+0x14` field —
  terrain-context-dependent, NOT a flat constant. Combined with §3's
  `gTerrFX[...][formation]` finding, this means BOTH the toggle's own cost
  AND every subsequent movement hex's cost are formation-sensitive — the
  observed 13→10→6→0 trajectory is this field read three times as terrain
  context (and MP remaining) change between toggles, not a special-cased
  decreasing-cost rule.
- **Storage**: a 2-way boolean at `unit.unk_0x9c+0x14`. **This resolves the
  Stage 5 Task 9 vs live-capture contradiction** the plan flagged: that same
  field is what `unitgfx.md`'s `sprite_SelectUnitCell` cellIndex formula
  reads as sprite `facing` (0..3, an `unk_0x9c+0x10==2` override aside) —
  Stage 5 Task 9's `state` axis (`004dce70`, keyed on hex-occupancy-match
  count) is a COMPLETELY INDEPENDENT dimension of the same cellIndex. Both
  readings are correct; they were never in real conflict, just two different
  axes of one 6-dimensional index (`gfxClass×side×zoom×state×facing×
  subframe`). See `unitgfx.md`'s CORRECTED note (§facing row) and the
  `state_ApplyFormationChange` annotation row's own evidence.
- **Class flavoring**: folded entirely into the same 0/1 storage — cavalry
  mounted/dismounted is "Change Formation" too (gameplay.md §4's "Mount/
  dismount = Change Formations for cavalry, CONFIRMED"); the on-board combat
  struct's parallel `mountedFlag` field (`g_UnitBattleData+0x91`, combat.md)
  is a separate mirror this same function's debug fallback path references
  directly, tying the roster-side 0/1 flag and the on-board mounted flag
  together as one system, class-flavored by the unit-type table rather than
  by separate code paths.
- **FP coupling**: on success, calls two stat-effect appliers
  (`FUN_00466870(unit,2)`/`FUN_00466730(unit,2)`, discriminant 2) — the
  code-level source of gameplay.md §8's "Formation change: FP DROPPED by 1
  per toggle" observation (exact arithmetic not chased — Task 3/9's FORMULA
  pass owns exact constants).
- **Hotkeys**: F/R/Z dispatch was not separately traced (menu-tree/
  accelerator extraction is RE-prep C's Task 4 Step 5) — the ORDER-ISSUE
  side (this section) is what Stage 6 needs; the accelerator table mapping
  is cosmetic wiring RE-prep C already owns.
- **Side effects**: clears `dugInFlags`, recomputes the move range
  (`state_RecomputeMoveRange`, §3a).
- **Initial value — pinned Stage 7 Task 2.** This section previously traced
  only the ORDER WRITER (the runtime toggle above), leaving the load-time
  SOURCE of `unit.unk_0x9c+0x14` (roster `+0xb0`) unpinned; Stage 6's
  `battle_state.h` flagged this as an open item and defaulted every unit to
  0 (march/dismounted) at battle start. Resolved by a corpus-diff +
  shard-writer pair: `.UDT` field 18 (`docs/formats/udt.md`'s own field-18
  row) matches `re/extracted/dyntrace-2026-07-11/roster.bin`'s pristine
  BULL1 turn-1 `+0xb0` vector **43/43 exact** (6 of 43 units start
  deployed/mounted, the rest march/dismounted — no other `.UDT` column
  matches), and independently, `loader_ReadUdtUnits` (`00405ff0`)'s own
  field-18 case (`case 0x12`) writes `piVar6[8]` — `piVar6` is
  `record_base+0x90` as an `int*`, so `piVar6[8]` = `+0x90 + 8*4` = `+0xb0`,
  the SAME offset the dyntrace dump reads. Both legs agree, zero
  discrepancy. The port's `buildBattleState` now seeds `BattleUnit::formation`
  from this column instead of hardcoding 0 — the old default silently
  poisoned turn-1 `gTerrFX[...][formation]` MP math (§3 above) for any
  scenario shipping a pre-deployed unit.

### 3c. SUPPLY system

**Per-side pool globals**: `g_SupplyPoolConfederate` (`004ec194`),
`g_SupplyPoolUnion` (`004ec198`) — matches gameplay.md's observed
2105→1371 draw-down exactly (two independent pools, one per side).

**Shared decrement**: `ui_ConsumeSupplyPool` (`004bdc60`, PC_BBAR1.C) —
dispatches a ladder-tier-encoded amount (magic constants `0x410`/`0x414`
seen at the two call sites; the Full/Half/Qrtr/No tiers gameplay.md's modal
shows are almost certainly more values of this same encoding, not
individually enumerated this pass) to `FUN_004bd870`/`FUN_004bda70` (the
per-unit stat-buff appliers common to both surfaces below), then subtracts
the returned cost from the acting unit's side's pool. (The tier codes, which surfaces ask the
ladder, and `0x414` doing nothing: "Stage 54" at the end of this file.)

**Three resupply surfaces, one shared writer pair**:

| surface | order handler | effect writer |
|---|---|---|
| dig-in-and-resupply | `input_ApplyDigInCommand` `0044cda0` ('D') | `ui_ApplyDigInEffects` `004bc690` |
| rest-and-resupply | `input_ApplyRestCommand` `0044cbf0` ('R') | `ui_ApplyRestEffects` `004bb760` |
| end-turn bulk resupply | (§5, `input_ApplyEndTurnCommand` chain) | not separately traced this pass — bounded, see §5 |

Both `ui_ApplyDigInEffects`/`ui_ApplyRestEffects` share the assert
`"move_cost==1"` (`004fd364`) gating on `state_BuildTerrainEffects`'s
`+0x20` (dig-in) / `+0x24` (rest) field, call `ui_ConsumeSupplyPool` with the
chosen amount, then the SAME pair of stat-effect appliers
(`FUN_00466a80`/`004669a0`) with a **1-vs-0 discriminant** distinguishing
dig-in from rest — i.e. dig-in and rest are the same underlying
"resupply+buff" operation with a mode bit, matching gameplay.md's framing of
both as variants of one supply-point-consuming action. Dig-in additionally
sets `dugInFlags=1`; rest does not. Both end the unit's MP. The buff itself
(WHICH fields go up, and how) is now **RESOLVED and implemented** — the
`FUN_00466a80`/`004669a0` appliers write a binomial per-point recovery to
stat7/stat8 from distinct TERRFX recovery columns and recompute stat9 via the
fire estimate; see **§9's "Per-unit dig-in/rest stat effects — RESOLVED"**
for the full formula, the 0/1 discriminant, and the deferred leader-cap TODO.

**End-turn bulk pass**: gameplay.md §6's "Enter amount to resupply all units
that did not move this turn" modal precedes the handover in
`input_ApplyEndTurnCommand`'s dispatch chain, but the ladder-driving code
that iterates "all units that did not move" wasn't isolated this pass — it's
presumably a loop over the move-order queue (`g_MoveOrderQueue`, §1/§5)
calling the same `ui_ConsumeSupplyPool`/stat-effect pair per unmoved unit,
by analogy with the two per-unit surfaces, but this is inference, not a
confirmed read. **Bounded dead end** — flagged for Task 7/8.5's
implementation pass to re-derive if the exact loop matters for fidelity.

**UPGRADED to CONFIRMED (Stage 6 Task 4.6 dyntrace, 2026-07-11) — the
MECHANISM (not the exact Ghidra loop, which remains open) is now
empirically verified, not inferred.** A live roster dump taken across
Andy's own "Full Supply" end-turn choice (a real BULL1 turn 1→2
transition) shows 27 of 43 roster records changing at least one of
`+0x74`/`+0x78`/`+0x9c`(supply)/`+0xd8` between the two dumps, in exactly
the pattern this section predicted: **every Confederate (the side ending
its turn) unit that did NOT move or attack this turn** shows a uniform
three-field bundle — `+0x74`/`+0x78` (the `.UDT` cols 7/8 stat pair, see
combat.md's field map) up 5-8, `+0x9c` (supply) up exactly `+2`, `+0xd8`
set to `8` — while the ONE Confederate unit that DID move+attack this
turn (Radford's CavBde) shows none of that bundle (its `+0x74`/`+0x78`
instead reflect the separate per-turn decay combat.md's Dyntrace section
documents, uncompensated). Union (the side NOT ending its turn) records
show smaller, inconsistent deltas and no `+0x9c`/`+0xd8` change at all —
confirming this is a per-SIDE end-turn action, not a blanket per-unit one.
**RESOLVED (Stage 8 W3, 2026-07-31 oracle dyntrace)** — it is not a loop
over `g_MoveOrderQueue` at all. See §5d below: `FUN_004c00b0`, dispatched
from `state_AdvanceTurnCampaign` at half-end, walks the roster directly
and auto-issues a synthetic tag-`'R'` Rest-and-Resupply command (the same
command a player's manual Rest order builds) for every unit whose
movePoints still equal its full type allotment — i.e. every unit that
took no MP-costing action this half. See combat.md's Stage 8 W3 section
for the full per-record oracle validation.

## 4. Undo

**Mechanism lives inside `input_SubmitCommand` itself**, not a separate
subsystem. Every command tag encodes an "undoable" bit (byte+3 of the
25-dword record, set to 0 or 2 by the builder per its own `param_5`/mode
arg). When a command is submitted with that bit clear:

1. If a snapshot is ALREADY pending (`g_UndoSnapshotPending`, `004f2788`
   nonzero), `input_SubmitCommand` flushes the STALE pending command as a
   real queued command first (recursive self-call) — this IS the
   single-level depth gameplay.md §5 observed: selecting/moving unit B after
   unit A discards A's undo by pushing A's already-issued command through,
   not by an explicit "clear."
2. The NEW command is stashed into `g_UndoCommandSnapshot` (`00586260`, the
   25-dword record).
3. A **full copy of the affected unit's roster record** (0x3e=62 dwords, one
   whole `Cwg2UnitRosterRec`) is stashed into `g_UndoUnitSnapshot`
   (`005862e0`) / `g_UndoUnitIndex` (`00586264`) — **undo restores the
   ENTIRE unit record**, not a hand-picked position+MP subset (the original
   is simpler than a bespoke undo stack: it snapshots everything and
   restores everything).
4. `g_UndoSnapshotPending` is set to 1.

**Restore**: menu command `0x9cc3` (`state_ProcessMenuCommand`, PROCMAIN.C)
— gated on `g_UndoSnapshotPending`; if clear, plays a rejection sound
(matches the greyed-button-is-inert behavior). If set: memcpy's
`g_UndoUnitSnapshot` back over `g_UnitDataTable[g_UndoUnitIndex]`,
reselects that unit, clears its "done" flag in the move-order queue
(`g_MoveOrderQueue`), re-centers the camera, clears
`g_UndoSnapshotPending`. Dispatched from the TurnDisplay strip's undo button
(hit-area `0x380`, `ui_TurnDisplayButtonClick` `004c3ca0`) which posts this
same `0x9cc3` WM_COMMAND; the button's greyed/enabled paint frame
(`ui_DrawTurnDisplayButtons` `004c4bb0`) reads `g_UndoSnapshotPending`
directly, so the port can drive its own undo-button enable state off one
boolean.

**Exhaustive clearing-condition set** (Andy's "prefer multi-level, cleared
on the same barriers" port directive needs this list):

- A snapshot is only ever TAKEN for commands built with the undoable bit
  clear. Reading each builder: `input_BuildMoveCommand` ('M') and
  `state_ApplyFormationChange`'s formation toggle ('F', built inline) both
  clear the bit (undoable) when their own `param_5`/sound-enabled arg is 0
  — i.e. the SAME mode argument that also gates sound feedback controls
  undo-snapshotting, matching gameplay.md §5's "Formation changes are also
  undoable." Attack ('A'), dig-in ('D'), and rest ('R') were NOT observed
  clearing that bit at their inline build sites (their command tag byte is
  set with the flag byte left at its default nonzero value in every call
  site read this pass) — consistent with gameplay.md's "attacks CANNOT be
  undone" and "Dig in and resupply / Rest and resupply CLEAR the undo
  stack": those orders never take a NEW snapshot, and since move/formation's
  own snapshot only survives until the NEXT undoable-bit-clear command is
  submitted (point 1 above) OR the explicit undo restore clears it, issuing
  a non-undoable order does not by itself null the flag out — **but the
  live capture is unambiguous that the button greys after dig-in/rest, so
  there is likely an explicit clear at one of the four unread interiors
  (`FUN_00466a80`/`004669a0`/`FUN_004bd870`/`004bda70`) or inside
  `ui_ApplyDigInEffects`/`ui_ApplyRestEffects` themselves that this pass's
  read of their bodies didn't surface as a `g_UndoSnapshotPending` write —
  re-check when implementing Task 8 if the single-clear-site model above
  doesn't reproduce gameplay.md §5 exactly.**
  **Answered (Stage 38 audit, bytes):** `input_SubmitCommand`'s entry (`0044bbd0`, `44bbd5..44bc04`) flushes
  the pending snapshot for *any* submitted command, so 'D' and 'R' commit the move before them and the button
  greys; no separate clear is needed. The move path's 'N' sync (`45c784` / `45c924`, #76) commits a move the
  same way.
- Explicit clear sites (confirmed, `DAT_004f2788` write instructions): (a)
  `input_SubmitCommand`'s own flush-then-refresh sequence; (b) the undo
  restore handler itself, after restoring.

**Port directive** (Andy, gameplay.md): prefer full multi-level undo
(a stack), cleared by the same barrier orders (attack/dig-in/rest per the
above), falling back to the original's faithful single-level model only if
the clearing semantics prove unsound for a stack — this note's job was to
pin the ORIGINAL's exact single-level mechanism and clearing set as the
port's design input, done above.

## 5. Turn-half sequence

State machine and phase graph are `state.md`'s domain (0x3a0/0x3a1
`g_CurrentPhase`, `state_ChangePhase`, `state_AdvanceTurnLocal`/
`state_AdvanceTurnCampaign`); this section adds the order-dispatch entry
point plus the previously-untraced half-start/half-end internals (resets,
reinforcement placement, turn-counter increment, day→night) `state.md`'s
existing transition graph didn't cover at working depth.

**End-turn command**: `input_ApplyEndTurnCommand` (`0044d0e0`, tag `'T'`),
reached from the TurnDisplay strip's end-turn button (hit-area `0x367`,
`ui_TurnDisplayButtonClick` `004c3ca0`) which — when a scenario is loaded —
builds and submits the `'T'` command (`FUN_0044c1a0`) rather than calling
`state_AdvanceTurnLocal` directly; `input_ApplyEndTurnCommand` itself calls
`state_AdvanceTurnCampaign(-1)`, so the LOCAL/hotseat vs CAMPAIGN turn-advance
split state.md already documented is entered through the command queue like
every other order, not as a special direct call. In email/net transport
mode the same handler additionally packages the save file and manages the
turn-handover UI (not relevant to hotseat).

### 5a. `state_AdvanceTurnLocal` (`004c4050`) — the transition itself

Already well-pinned by `state.md`; this task adds the exact site of two
items the plan flagged as open:

- **Turn counter increment — CONFIRMED, matches the plan's empirical pin.**
  `g_CurrentTurn` is incremented in the SAME branch that flips
  `g_CurrentPhase` `0x3a1 → 0x3a0` and `g_CurrentPlayer` `1 → 0` — i.e.
  exactly when the FIRST player's (side 0/Confederate in BULL1) half BEGINS,
  not when it ends. The `0x3a0 → 0x3a1` branch (Confederate half ending,
  Union half beginning) does NOT touch `g_CurrentTurn`.
- **Day→night flip — the schedule-index rotation is the SAME event.**
  `g_TurnScheduleIndex = (g_TurnScheduleIndex + 1) % 0x1d` executes in that
  identical branch, one statement after the turn-counter bump. There is no
  separate "flip to night now" trigger or explicit sheet-reload call inside
  `state_AdvanceTurnLocal` itself — the flip is entirely PASSIVE: every
  night-aware consumer already reads `g_TurnScheduleIndex`-indexed data live
  (e.g. `render_LoadMapBits`'s `&DAT_007d0d20[idx]==1` night-sheet check,
  already documented in `unitgfx.md`/`tileinfo.md`), so the next redraw or
  asset (re)load after this rotation naturally picks up the new day/night
  state with no dedicated code path to find or port.

`state_StartSideHalf` (`0042af70`) is called AFTER `state_ChangePhase`, for
the NEW `g_CurrentPlayer` (the side whose half is beginning);
`state_EndSideHalf` (`0042b570`) is called at the very TOP of
`state_AdvanceTurnLocal`, BEFORE the phase/side flip, for the CURRENT
(about-to-end) `g_CurrentPlayer`.

### 5b. Half-start resets — `state_ResetUnitsForNewTurn` (`004c0970`, already annotated)

Called from `state_StartSideHalf`. Per roster unit: clears status-flag bits
(`+0xf0 &= 0xffffd75e` — includes the FIRED flag among the cleared bits),
replenishes movement points (`+0xa0 = UNITTYPE[typeIdx].MP`, `g_UnitTypeTable
+0x30` — the primary evidence udt.md already cites for column 15 =
movePoints), and zeroes a small cluster of other per-turn fields
(`+0xcc`, `+0xa4..+0xa9`). This is the fired/MP reset the plan asked for;
no further RE needed, the existing row already carries full evidence.

### 5c. Reinforcement placement

**Driver (on-board half of a two-mechanism picture — see the CORRECTED/SCOPED
note below before implementing)**: `state_PlaceDueReinforcements` (`00446ae0`),
called from BOTH half functions — `state_StartSideHalf` (mode=1: arrival modals
shown, for the incoming side) and `state_EndSideHalf` (mode=0: silent, for the
outgoing side). Scans on-board units (`g_UnitBattleData`) for the given side with an
active reinforcement-area assignment (`unk_0x98 != -1`) whose arrival turn
(`unk_0x94`) matches the turn being processed. See the correction below for
`state_ArriveReinforcements` (`004c0320`) — a SEPARATE roster-side function
with its OWN, independent entry-hex-search calls (`FUN_004dca30`/
`FUN_00474650`, not the `state_FindReinforcementEntryHex`-family helpers
below), and the stronger candidate for the mechanism actually visible to
the player.

- **Entry-hex source**: a per-side table of "reinforcement areas"
  (`DAT_005f4e3c`, 0x44-byte stride, side 0 = areas 0-4, side 1 = areas 5-9),
  each holding a list of candidate entry hexIds. `state_FindNearestReinforcementArea`
  (`00447400`) picks the nearest area (Euclidean distance from the unit's
  predefined home position) that has at least one legal candidate hex;
  `state_FindReinforcementEntryHex` (`00446f80`) then walks that area's
  candidate list, testing each with `state_IsReinforcementHexLegal`
  (`00447070`, terrain/ownership/occupancy checks) until one passes.
  **CORRECTED (Stage 6 Task 7 spec review)**: the paragraph above reads
  `00447400` as a pipeline step of `state_PlaceDueReinforcements` (`00446ae0`)
  — that specific call edge was never individually confirmed. `state.tsv`'s
  own row for `00447400` records it as "Also called from combat's
  morale/retreat lane (`00425f80`) and two other sites — a shared
  nearest-area utility, **not reinforcement-specific at the call-site
  level**." `state_FindReinforcementEntryHex` (`00446f80`) and
  `state_IsReinforcementHexLegal` (`00447070`) ARE reinforcement-specific
  (PLAY06.C module span, own path asserts) and this pipeline description of
  THEM stands; only `00447400`'s membership in this specific chain is
  unconfirmed. This does not change the port's own posture (rules/turn.cpp
  ports the pinned OUTER shape and defers the un-RE'd nearest-area fallback
  regardless of which function turns out to supply it) — it corrects the
  narrative's attribution, not the implementation.
- **Stacking-overflow / entry-blocked rule**: if NO candidate hex in the
  chosen area passes, `state_FindReinforcementEntryHex` returns failure and
  the unit is simply not placed this call — `state_PlaceDueReinforcements`
  increments the unit's per-turn delay counter (`unk_0x92+2`) and (on the
  local player's own turn) shows a rejection modal keyed by the specific
  failure code. This is the code-level source of the entrance-road-blocked /
  try-again-later deferral family — the unit is retried on a later call
  (next half-start/half-end pass), not force-stacked or dropped.
- **Placement write + arrival modal**: on success, the unit's position is
  written and the hex redrawn, then an arrival-modal string is built
  (concatenating from `DAT_005f2950`/`DAT_004ed214`) and shown via
  `FUN_00483e50`. **The exact `"%s (%s), %s has arrived."` format string
  gameplay.md §6b captured is real (confirmed present in `strings.txt`,
  address `0081ef14`), but its `strings.txt`-reported referencing function
  (`0041a570`) is a FALSE ATTRIBUTION** — see the CAUTION below. The
  REAL builder/shower is `state_PlaceDueReinforcements` itself, confirmed by
  reading its actual body, not by a string xref.
- **Whether the modal is genuinely per-formation** (gameplay.md's "one modal
  PER arriving formation") or shows one combined string for the whole
  half's arrivals wasn't disambiguated with full confidence from the
  decompiled string-concatenation code alone — flagged as a minor residual
  open item, not expected to affect Task 7's implementation (either way the
  DATA needed — which units arrived, with what name/org/type — is available
  from the same loop).

**CAUTION — `strings.txt` string-reference noise (a genuine RE finding, not
a guess).** All five `"has arrived"` strings, `"Reinforcement Report"`, the
`"entrance road is blocked"` string, and the `"no more troops"` string are
attributed by `strings.txt`/`ExportDecomp.py`'s reference scan SOLELY to
`0041a570` — a large (500+ call) sequential remap-table function
(`FUN_0041cb10(a,b)` pairs, likely a legacy string/resource-ID migration
table) that provably never touches those addresses as operands (independently
verified via a raw Ghidra disassembly dump at every cited instruction site —
each is a plain `CALL 0041cb10` with small integer immediates, nothing else).
This is a stale/low-confidence auto-analysis reference artifact, not a real
code path. Documented in `comments.d/state.tsv`'s `0041a570` `pre` row so a
future pass doesn't re-chase it; the real callers (`state_PlaceDueReinforcements`,
`state_ShowReinforcementsReport`) were found by reading PLAY06.C's actual
functions instead.

**CORRECTED/SCOPED (Stage 6 Task 4.6 final round, 2026-07-11 fix) — a
SECOND, parallel reinforcement mechanism exists on the roster, and it is
the one demonstrably wired to the live renderer.** The "Driver" framing
above is incomplete: `state_PlaceDueReinforcements` writes ONLY
`g_UnitBattleData` (re-confirmed reading its body fresh this pass — every
write site, `unk_0x92`/`unk_0x55`/`unk_0x44`/`unk_0x84` offsets, sits inside
the on-board `Cwg2UnitBattleRec`; it never touches `g_UnitDataTable`) and
its own "hex redrawn" step (`FUN_0045f1a0`, an on-board hex-occupancy-list
writer at `DAT_005e1774`-family arrays; `FUN_00486050`, an on-board
sprite-cell picker; `FUN_004532d0`, an on-board-only redraw) is part of the
SAME self-contained on-board rendering subsystem `combat.md`'s Dyntrace
section documents as parallel to the live one — the same PC_MAINW.C-cluster
machinery `FUN_0045f350`/`FUN_00460550` use for combat.

A SEPARATE function, **`state_ArriveReinforcements`** (`004c0320`,
already annotated `state.tsv`, upgraded this pass), does the roster-side
equivalent: reads/writes `g_UnitDataTable`'s own placement fields
(`+0x98`/`+0x9c`/`+0xb0`-range scratch use during the placement-legality
probe), and on success calls **`render_RedrawHexUnits`** (`004b9420`,
already `confirmed` in render.tsv as the live single-hex redraw used by
selection/move/hover) — the CONFIRMED-live roster-based renderer — then
re-centers the camera (`FUN_004b7660`, battlefield.md's own "CAMERA
CENTRING" pin) and shows its own arrival modal. `state_ArriveReinforcements`
is called (via a thin wrapper, `FUN_004c02d0`) from `state_AdvanceTurnCampaign`
(`004bf710`) **directly beside `state_ResetUnitsForNewTurn`** (`004c0970`,
§5b above, already confirmed roster-based) — i.e. it sits in the same
turn-start sequence as the other confirmed-live per-turn roster resets, not
off in a separate, unreached corner.

**CORRECTED/EXPANDED (Stage 6 Task 7 spec review) — TWO wrappers, not one.**
`004c02d0` (`ui.tsv:406`) is confirmed: "gated on `DAT_004ed160==0`, calls
`state_ArriveReinforcements(param_1,g_CurrentTurn,1)` **then**
`state_ResetUnitsForNewTurn(param_1)`/`FUN_0044abe0`, then
`state_CheckSideHasLivingUnits`/`ai_SetupTurnOrders`" — i.e. this IS the
mode=1 (arrival-modal-shown) start-half pass, for `param_1` (the side whose
half is beginning), and it PINS the arrivals-then-resets ordering directly
(not inferred). A SECOND, sibling wrapper, `004c0070` (`ui.tsv:404`), also
called from `state_AdvanceTurnCampaign`, is characterized separately: "calls
`state_ArriveReinforcements(g_CurrentPlayer,g_CurrentTurn,0)` then
`FUN_004c00b0`/`input_WaitCommandQueueDrain`/`FUN_004c0040`" — mode=0
(SILENT, no arrival modal), reading the live `g_CurrentPlayer` rather than
taking an explicit side parameter, consistent with running BEFORE
`state_AdvanceTurnLocal`'s own side flip (i.e. for the side whose half is
ABOUT TO END, at the turn value still in effect). Net picture: every
half-transition runs a SILENT reinforcement pass for the ending side first,
then the flip, then a VISIBLE (modal) pass + resets for the new side. Ported
in `engine/src/rules/turn.cpp`'s `TurnController::endHalf` (Stage 6 Task 7).

**REFUTED (Stage 6 Task 7 round-3 spec review) — the mode=0/mode=1 silent-
vs-visible story above is WRONG; the `0`/`1` trailing arguments are NOT a
mode flag.** A full read of `state_ArriveReinforcements`'s (`004c0320`)
decompiled body settles it: its recovered signature is TWO parameters
(side, turn) — the third argument both wrappers pass is never referenced
anywhere in the function body (a vestigial call-site literal, not consumed).
Worse for the mode theory: **both of the function's outcome branches
(placed vs. not-placed) call the identical `FUN_00483e50(0x66, 0, 0, ...)`
with hardcoded arguments** — there is no branch inside
`state_ArriveReinforcements` that varies its own modal-showing behavior on
anything the caller passed. Whatever gates the arrival modal's real
on-screen visibility (session-2-observed AI-half arrivals plausibly showing
no modal, per gameplay.md's own "no per-side prepare-modal in AI mode" note)
lives INSIDE `FUN_00483e50` itself — untraced this pass; candidates spotted
in a bounded look: `DAT_005e069c`, a `g_LocalPlayerSide != g_CurrentPlayer`-
shaped comparison, and `g_AiAutoPlay` (turn/network/AI-driven-side gating,
not a reinforcement-specific concept at all). `FUN_00483e50`'s own `param_2`
is a literal `0` from BOTH call sites here regardless of which wrapper
called it, consistent with "not the mode source."
**Corrected net picture**: `004c0070` and `004c02d0` are two call sites of
the SAME `state_ArriveReinforcements` body, one before the side flip (for
the ending side, at the turn value still in effect) and one after (for the
new side, followed by resets) — this half of the "two passes, different
timing" picture stands, verified independently by the callgraph re-walk.
What does NOT stand is any claim about one being silent and the other
visible by DESIGN; the dual identical downstream `FUN_00483e50` calls are
if anything evidence the ORIGINAL shows a modal for both passes' placements
(gated by the untraced AI/turn logic above, not wrapper identity).
**Hotseat visibility is therefore OPEN, leaning toward "both passes are
modal-visible in a hotseat session"** (no AI/network turn is active to
suppress either) — Task 7's port now surfaces BOTH passes' placements as
arrival-modal-worthy for exactly this reason (see `EndHalfResult`'s own
citation in `engine/src/rules/turn.h`). A future live-session cross-check
(Task 15) should confirm whether a same-half retry (a unit blocked at its
own side's half-start, freed later in that same half) genuinely produces a
second, distinct arrival modal in hotseat play.

**Both functions are genuinely reachable on an ordinary turn transition —
this is NOT the same "one dead, one live" shape combat resolution turned
out to have.** `state_AdvanceTurnLocal` (`004c4050`) — the confirmed
turn-flip driver, §5a — calls `state_AdvanceTurnCampaign` (`004bf710`)
directly (callgraph edge `004c4050 -> 004bf710`), so `state_ArriveReinforcements`'s
call tree is reachable from the same turn-advance event as
`state_StartSideHalf`/`state_EndSideHalf`'s call to `state_PlaceDueReinforcements`.
No `g_ScenarioLoaded`-style gate was found proving `state_PlaceDueReinforcements`
unreachable the way it proved `combat_DoTheCombat` unreachable — it appears
to genuinely execute, every turn-half, in a real battle.

**Verdict, appropriately hedged**: `state_ArriveReinforcements` is the
far stronger candidate for "what the player actually sees arrive" — it is
the only one of the two directly wired to the confirmed-live renderer and
camera. `state_PlaceDueReinforcements`'s on-board writes are STRUCTURALLY
consistent with being vestigial (same on-board-world shape as the dead
combat engine, same PC_MAINW.C-cluster helpers), but that is an inference
from the structural parallel, NOT independently proven the way the combat
verdict was — no evidence was found (or looked for, in the time available)
that anything downstream reads `g_UnitBattleData`'s reinforcement-updated
position/occupancy fields, but the negative wasn't exhaustively chased
either. **Left OPEN for whoever implements Task 7's reinforcement
machinery**: port against `state_ArriveReinforcements`'s roster mechanics as
the primary model (it drives the confirmed-live renderer), but its own
entry-hex-search interior (`FUN_004dca30`/`FUN_00474650`) was NOT read this
pass — only `state_PlaceDueReinforcements`'s parallel on-board search
(`state_FindNearestReinforcementArea`/`state_FindReinforcementEntryHex`/
`state_IsReinforcementHexLegal`, the bullets above) has its area-table/
nearest-area/per-hex-legality mechanics documented in this file. Whoever
implements Task 7 needs a fresh read of `state_ArriveReinforcements`'s own
two functions to confirm whether the roster path's placement RULES
(area table, distance metric, legality tests) match this section's
on-board-side description or differ — assumed similar by structural
analogy only, not verified. If Task 7's fidelity pass ever finds a
reinforcement visually double-placed, mis-selected, or a second modal,
`state_PlaceDueReinforcements`'s parallel on-board pass is the first place
to look.

**Reinforcements Report dialog** (state.md's Officer's Reports menu item,
gameplay.md §10): `state_ShowReinforcementsReport` (`00447650`) — a
separate, on-demand list/browser of units due to arrive for the current
player, distinct from the automatic per-half placement above.

### 5d. Half-boundary automatic sweeps — RESOLVED (Stage 8 W3, closes the
###     §3c "exact iterating loop" bounded dead end and combat.md's Stage 8
###     W3 open item 2)

`state_AdvanceTurnCampaign` (`004bf710`) runs TWO per-side, roster-wide
sweeps at every half boundary, one on each side of the phase/player flip
(the flip itself is `state.md`/§5a's already-pinned `g_CurrentPhase`
0x3a0↔0x3a1 branch):

**Before the flip, for the ENDING `g_CurrentPlayer`**: `FUN_004c0070`
(`ui.tsv`, already characterized) calls `state_ArriveReinforcements(...,
mode=0)` then **`FUN_004c00b0`** — named this pass **the idle-unit
auto-rest/resupply sweep**. Its own sole caller is `FUN_004c0070`; its own
body (`re/export/decomp/004c00b0_FUN_004c00b0.c`) is a straight-line
per-unit roster walk (`for i in 0..g_NumUnits`, stride `0xf8`) qualifying
each unit on ALL of:

- `side (+0xb4) == g_CurrentPlayer`
- `outcome (+0xac) == 0` (active — not routed/killed/destroyed)
- **`movePoints (+0xa0) == UNITTYPE[unitTypeId].fullMP (g_UnitTypeTable+0x30)`**
  — the discriminator: the unit's move allotment is untouched, i.e. it
  neither moved, attacked, rested, nor dug in this half (each of those
  order appliers ends the unit's half by zeroing `movePoints`, confirmed
  read directly in `input_ApplyAttackCommand`/`0044d2b0`:53 and
  `input_ApplyRestCommand`/`0044cbf0`:36, the identical tail pattern)
- **`(g_NetPlayerCount<2 || g_AiAutoPlay==0) && arrivalTurn/+0x98 == 0`** —
  ANDed, not ORed (`004c00b0`:69-74 raw-disasm-verified this fix round):
  `arrivalTurn==0` (already arrived on-board, not a pending off-board
  reinforcement) is required in EVERY game; the leading disjunction only
  matters in a networked game where this side is currently on AI-autoplay,
  in which case it evaluates false and the WHOLE clause is false — no unit
  of that side qualifies for the sweep at all that half. (An earlier draft
  of this note rendered the two conjuncts as OR, which would incorrectly
  let not-yet-arrived reinforcements into auto-rest in any normal,
  non-networked game — corrected, spec review issue 4.)

On qualify: builds (`FUN_0044c330`, which writes `DAT_00502cc0._0_1_ =
0x52` — ASCII `'R'`, the exact `input_ApplyRestCommand` tag) and submits
(`input_SubmitCommand`) a synthetic Rest-and-Resupply order for that unit,
at a ladder-tier amount (`local_d8`, the same `0x410..0x414` magic tiers
this file's §3c already documented from `ui_ConsumeSupplyPool`) taken from
**`DAT_005154d4`** — which `input_ApplyEndTurnCommand` (`0044d0e0`:19)
stashes directly from the player's OWN choice in the "Enter amount to
resupply all units that did not move this turn" end-turn modal
(gameplay.md §6). For AI-autoplay non-network sides only, `FUN_004c00b0`
probes `004bd870(-1, tier)` in order Over, Full, Half, Quarter (#221).
The first cost strictly below the acting side's pool divided by four wins
(signed truncation, `4c00ea..4c0189`). Equality goes to the next tier.
If no tier qualifies, the sweep uses No Supply. The cost probe counts
the same active, on-board, full-MP units as the sweep. Over costs Full for
each underfilled unit, even though its individual preview disables Over. After the per-unit loop, one
unconditional tag-`'X'` (`0x58`, `FUN_0044c3a0`) command is submitted —
an unrelated end-of-pass signal, not itself part of recovery (not chased
further).

**Net effect**: this is not a separate bulk formula. It is the game
auto-issuing each idle unit's own manual Rest order, so the stat7/stat8/
supply write-side is IDENTICAL to §9's already-validated `ui_ApplyRestEffects`
→ `FUN_004669a0`/`FUN_00466a80` → `combat_DrlRollStatDamage` (mode=1)
binomial chain — no new formula for the build task to implement, only the
auto-trigger condition above.

**After the flip, for the NEW `g_CurrentPlayer`** (about to begin its
half): **`FUN_00497f60(sideParam)`** — named this pass **the routed-unit
rally/settle sweep** — walks the roster for units of `side==param_1` with
`outcome (+0xac) == 2` (routed), and for each: calls the retreat-settling
pair `combat_DrlApplyRestSettlingHealthRecover`/`OrgRecover` (`00466e40`/
`00466ff0`, `combat.tsv`, already named — reads the SAME O-Rest/H-Rest
TERRFX columns as the rest sweep above but is a DIFFERENT, smaller
mechanism scoped only to routed units, not idle ones), then attempts one
rally roll via **`combat_DrlAttemptRally(unitIdx, 1)`** — this resolves
that function's own previously-open item (`sweep.tsv:272`: "the param_2!=0
branch... its caller is NOT input_HandleUnitActionClick... left open" —
it is `FUN_00497f60`), and on rally failure forces the retreat/surrender
resolution (`combat_DrlExecuteRetreatOrSurrender(unitIdx, 0)`), with a
final `FUN_0046c670` cleanup if the unit ends up off-board
(`currentHex==-1`). Called immediately before `FUN_004c02d0` (the
arrival-modal + `state_ResetUnitsForNewTurn` + AI-order-setup wrapper for
the incoming side) — i.e. a routed unit gets one automatic rally chance
right before its own side's half properly starts.

**Validated against the owner's oracle** (`re/extracted/dyntrace-oracle-w3/`,
after-attack-2 → after-attack-3 roster dumps, `re/scripts/
dyntrace_decode_morale.py`): idle units (1003/1005/1016/1017/1019-1021)
show `movePoints` unchanged (already full) across the boundary and picked
up the stat7/stat8/supply bump; units that acted this half (1018, 1010)
show `movePoints` at 0 during the SAME window (spent by firing/attacking,
per `input_ApplyAttackCommand`'s own MP-zeroing tail) with stat7/stat8/
supply completely flat — correctly excluded — and only pick up a FRESH
full `movePoints` value from the following `state_ResetUnitsForNewTurn`
call, with no stat change at all (matches "1018 stayed 82/76" exactly).
Unit 1009's own decline (`movePoints 5→0`, stat7/8/9/supply falling) is
the SEPARATE, additive per-attack organization/health wear mechanic
(`combat.md`'s Stage 8 W3 per-attack decrement section) — 1009/1010 are
independently identified as the attacking Confederate melee units in that
SAME oracle session, not evidence against this sweep.

**`DAT_004ed160`** gates both `FUN_004c0070`'s call site and (per
`ui.tsv:406`'s existing row) `FUN_004c02d0`'s — its own condition is left
HONESTLY OPEN, unpinned this pass (no existing global annotation; likely
an editor/replay-suppress flag given its other known gate sites).

**Day/night coupling — `combat_DrlTurnScheduleDamageBoost` (`00466610`) is
now FULLY PINNED, not just this section's own rest/dig-in reader.** The
SAME `DAT_007d0d20` field-0 code this function reads (0=day→+0, 1=night→+4,
else=dawn/dusk→+2 — this section's own timeOfDayBonus citation above) is
read a THIRD time, independently, inside `state_AdvanceTurnCampaign` itself
(`004bf710`:206: `if (field∈{1,2,3}) audio_StartSample()`) — the
already-documented Night/Dawn/Dusk turn-cue trigger (av.md/unitgfx.md,
Stage 7 Task 10). All three consumers (this rest/dig-in bonus, the
per-attack damage boost in `combat.md`'s Stage 8 W3 section, and the audio
cue) read the identical table the identical way: a single day-phase state
code, not three separate unrelated structures. The port already carries
this data (`turn_schedule.h`, Stage 6) — the boost is portable as a real
lookup, not an approximated constant.

**Port-rule**: at half-end, before the MP-replenish reset, for every unit
on the ending side that is active, on-board, and still at full movePoints
this half, auto-apply the existing rest-variant stat buff
(`applyRestDigInStatBuff`/`refreshUnitMorale`, discriminant 0) at the
ladder-tier amount the player chose in the end-turn resupply modal
or the tier the computer selects with its quarter-pool budget
(`004c00b0`, #221).
Separately, for every routed unit on the side about to begin its half,
auto-apply the terrain settle bonus then one `combat_DrlAttemptRally`
single-roll attempt before forcing retreat/surrender — this reuses the
existing manual Rally mechanism (GH #20), auto-fired once per routed unit
per half-start rather than player-clicked. TERRFX columns needed: 21/22
(O-Rest/H-Rest) are ALREADY ported (`gamedata/terrfx.h`'s
`restRecover7`/`restRecover8`, this file's §9); 23-26 (O/H-Attack,
O/H-Defend, the per-attack decrement components) are NEW this Stage 8 W3
pass and still need adding to `TerrFxRow` — see `combat.md`'s Stage 8 W3
section for their exact column identities and the build task's own note.

**BUILD TASK LANDED (Stage 8 W3, 2026-07-31 — port-status update).** Both
sweeps are ported: `rules::sweepIdleUnitsForAutoRest` and
`rules::sweepRoutedUnitsForRally` (`engine/src/rules/orders.h`/`orders.cpp`),
wired into `BattleScreen::devApplyBulkResupply` (idle sweep, ending side,
shared by the human bulk-modal-confirm path and `AiTurnDriver`) and
`BattleScreen::finishEndTurn` (routed sweep, incoming side, right after
`TurnController::endHalf`'s own flip) — standalone functions called around
`TurnController::endHalf` rather than folded into its own signature, so
none of that function's 8+ pre-existing call sites needed touching. (Superseded by Stage 21, #80: the routed sweep now runs inside `endHalf` through its
`beforeNewSideStart` hook, before the arrivals and resets.) The
automatic rally roll is `rules::attemptRally` (`combat.h`/`combat.cpp`);
GH #20 is now PARTIALLY landed (comment posted on the issue) — the
automatic single-roll path works, the player-driven 5-attempt manual Rally
UI action/command pair and the rout move-block both remain unported. One
disclosed approximation: `attemptRally`'s own `calcAttackNumber` call has
no live opponent to supply at half-start (the original's own call-site
arguments were dropped by the decompiler here) — this port passes the
unit's own index as the opponent, degrading the terrain term to the unit's
own hex rather than inventing an unverified reference.

## 6. Stat-block writer (unit panel numeric layout)

Matches gameplay.md §6's captured layout ("Org 99 Qual 81 Exp 64 / Hlth 99
#Men 43 -> 43 / Mor 91 MP18 SP 8 FP 0").

Draw chain: `ui_RepaintUnitPanel` (`00478950`, PC_UNIT1.C, per-side repaint
driver) → `ui_DrawUnitPanelElements` (`0049afd0`, unitbox.c, the 4-slot
sub-rect loop battlefield.md's Task 11 pin already geometry-pinned: portrait
0/4, stat-block 1/5, terrain-thumbnail 2/6, mode-icon 3/7) → element 1/5
`ui_DrawStatBlockElement` (`0047a5c0`) → (live play)
`ui_DrawUnitStatBlock` (`0049d120`, the actual numeric painter) or a
figurine-card alt view (`0049c5e0`) per a per-panel display-mode toggle.

`ui_DrawUnitStatBlock` draws, in order: MP (`unit.unk_0x9c+4`, text sprite),
the **fire-estimate result** (`combat_FireEstimateForOwnUnit` `00465b50`
for the panel's own unit, `combat_FireEstimateForEnemyUnit` `00465df0` for
an enemy — named Stage 6 Task 3; the exact two addresses combat.md/
battlefield.md already flag as the fire-estimate ("ammo") decode targets for
RE-prep B/Task 11 — confirms this stat-block slot IS the FP readout gameplay.md
calls out), and **strength** (`#Men`, via `FUN_00475180` — explicitly the
SAME strength function Task 11's plan brief says the battle_hud badge must
reuse, not duplicate). The five-stat cluster (Org/Qual/Exp/Hlth/Mor) is
rendered as small **numeral-glyph sprites**, not text — four frame-indexed
`sprite_PutSprite` calls (`FUN_0049da50`/`0049daf0`/`0049dc70`/`0049dbb0`)
into a shared sheet (the same base array Round-5b's dump identified backing
the figurine cards — cell sub-regions, not full cards). Three more calls
(`FUN_0049dd30`/`0049c3f0`/`0049c310`) paint the remaining stat rows; their
interiors weren't individually characterized this pass.

**Leader mini-panel** (Infl/Org/Loyl/Hlth, gameplay.md's "Infl 86 / Org 81 /
Loyl 83 / Hlth 99") — **NOT traced this pass, bounded dead end.** Element
0/4 of the same 4-slot loop (`FUN_004798a0`, the "portrait" sub-element) is
the likely home given its rect position, but this wasn't confirmed by
reading its body; flagged for whoever implements the leader mini-panel
(Task 13/report-adjacent).

## 7. Big-star verdict — TRIGGER FOUND (corrects Stage 5 Round-6)

Stage 5 Round-6 left `g_UnitOrgMarkerSelected`'s trigger as "closed-no-
trigger" (never fired across two live sessions). **That verdict is
incomplete, not wrong about what it observed** — the trigger IS real and
reachable, just far narrower than "select an org-attached unit."

`sprite_DrawUnit` (`004d9180`) draws the SELECTED (big) org-marker cell
instead of the plain `g_UnitOrgMarkerTable` cell iff: `DAT_004ffa08 != 0`
AND the unit being drawn is `DAT_005e1730` (the current selection) AND
`g_EditorMode == 0`. `DAT_004ffa08` is the **leader-reassignment UI mode
flag**. The A command (004d1238) sets it after instruction 658.
A valid left click submits C. `input_ApplyLeaderAssignCommand` (0044d610)
moves the attachment, selects its new carrier, holds for 500 ms and
clears the flag (see commanders.md). Neither Stage 5's
sessions nor gameplay.md's session ever entered that interaction mode
(ordinary move/attack/select play), which is exactly why the big star was
never observed live despite the code path being real and reachable.

See `comments.d/render.tsv`'s new `004d9180` plate for the full citation;
`battlefield.md` and `unitgfx.md` are updated below.

## 8. Screenshot / evidence index

No new oracle captures this task (Ghidra/notes-only per the task brief);
all citations above are against `gameplay.md`'s existing Task 1 captures and
fresh disassembly via `re/scripts/ghidra_run.sh` + `ExportDecomp.py`.

## 9. Stage 6 Task 8.5 addendum — formation MP cost, dig-in/rest legality,
##    and the resupply-cost formula (previously open items, now resolved)

Implementing the formation/dig-in/rest/supply-pool orders required chasing
three items this file's earlier sections left open. Addresses/paraphrase
only, no decompiled bodies, same convention as the rest of this file.

**Formation-toggle MP cost and dig-in/rest legality — pinned via
TERRFX.TXT's own column layout, not further disassembly.** §3's own
`gTerrFX[id][class][formation]` axis pin, combined with a straight read of
TERRFX.TXT's real header (`spread.md`'s own column list), settles §3b's
"state_BuildTerrainEffects's own +0x14 field" and §3c's "+0x20 (dig-in)/
+0x24 (rest) field" citations exactly: the result record is one dword per
column, in header order, starting at Move's own already-pinned `+0x10`
(col 7) — Move=+0x10, **Form=+0x14 (col 8)**, (Attack=+0x18, Flee=+0x1c
positionally follow the same pattern but are NOT independently confirmed
by any consumer — spread.md's own TERRFX.TXT row flags this distinction
and a live tension with orders.md's own earlier "+0x1c = attack-approach/
alternate-mode cost" reading of a DIFFERENT struct; not resolved here),
**"Dig In?"=+0x20 (col 11)**, **"Rest"=+0x24 (col 12)**. Corpus-checked
against real `TERRFX.TXT` rows (id 1/Grass, classes 1-5, both formations):
"Dig In?"/"Rest" are boolean-shaped (0/1) matching the "assert
move_cost==1" legality-gate framing exactly; "Form" carries real varying
small integers (2-10 range) matching the formation-toggle's own observed
non-constant MP trajectory. Ported as new typed `TerrFxRow` fields
(`form`/`digIn`/`rest`, `gamedata/terrfx.h`/`.cpp`) and a shared
`terrainEffectSum` resolution helper (`rules/movement.h`, generalizing
`moveCost`'s own terrain-id walk via pointer-to-member) — `rules/orders.cpp`
is the first non-`moveCost` consumer.

**The resupply-ladder cost formula — pinned by reading the previously-
unread interiors `ui_ConsumeSupplyPool` (`004bdc60`) dispatches to.**
§3c flagged `FUN_004bd870`/`FUN_004bda70` (PC_BBAR1.C) as unread beyond
their call signature; a fresh decompile read this task settles both:

- `FUN_004bda70` (the WRITER): reads the unit's own current supply
  (matching the roster `+0x9c` field's own dyntrace pin, combat.md) and
  `g_WeaponTable`'s own `+0x68` field (a per-weapon capacity value) —
  corpus-cross-checked by hand against `BULL1.UDT`/`WEAPON.TXT`: unit 2006
  "Boone's Sharpshooters"' weapon 601 carries WEAPON.TXT's own **"Full
  Supply" column = 8**, EXACTLY matching that unit's own dumped initial
  `+0x9c` value (8, combat.md's Dyntrace section); unit 1013 "Radford's
  CavBde"'s weapon 252 carries Full Supply = 10, again an exact match. This
  upgrades udt.md/combat.md's own "same RANGE as WEAPON.TXT's Full Supply
  column" framing to an exact per-unit SOURCE: `g_WeaponTable+0x68` IS the
  unit's own supply-count CAPACITY, not merely a same-range coincidence.
  The function's own switch on the ladder-tier constant (`0x410`=Over,
  `0x411`=Full, `0x412`=Half, `0x413`=Qrtr, `0x414`=No — §3c's own "magic
  constants 0x410/0x414" now fully enumerated) computes a NEW supply value
  per tier: Over = capacity+2 (auto-downgrades to Full if not yet at
  capacity), Full = capacity, Half/Qrtr = `max(current, capacity>>1 or
  >>2)` (i.e. a NO-OP, explaining gameplay.md's own "Half Supply - 0"/
  "Qrtr Supply - 0" observations whenever current supply already meets
  that threshold), No = unchanged.
- `FUN_004bd870` (the COST computer): the same tier/deficit SHAPE, but
  accumulates `weapon.SupplyCost (g_WeaponTable+0x6c) * deficit *
  FUN_00475180(unit)` (the SAME strength formula `battle_hud.cpp`'s
  `displayedStrength()` already implements — confirmed by identical call
  shape) `/ weapon.FullSupply (+0x68)`, integer-truncated. This is the
  full formula behind gameplay.md's own "Full Supply - 157"/"Full Supply -
  200" observations — not independently re-derived from those two samples
  (neither observed unit/context was identifiable with full confidence
  from the capture alone), but grounded directly in the decompiled
  arithmetic rather than guessed.

**Enemy limits on supply (#391).** `00415960` takes the unit's side
and tests all six neighbors (`00474650`), skipping off-map coordinates
(`00475620`). It counts each hex where `004752d0` returns 2. That classifier
returns 0 for empty and otherwise 2 minus the equality of first occupant
side and unit side. Thus an enemy stack counts once, friendly units never
count, and spotting is irrelevant. The ladder (`004bc930`), pricing
(`004bd870`) and supply write (`004bda70`) use this same count.

Three or more enemy hexes prevent all resupply. At exactly two, the
pricing and grant functions use opposite comparisons with Half (`0x412`).

- `004bd870` first downgrades Over to Full below capacity, then caps
  Over and Full at Half for pricing.
- `004bda70` first raises a Quarter request to Half, then downgrades
  Over to Full below capacity. It grants a Full request in full. No
  bypasses both functions at `004bdc60`.

For example, an empty unit of capacity 8 with two enemy neighbors
can choose Quarter and receive 4 supply for the price of 2. A computer
order for Full receives 8 for the price of 4. `enemyNeighborCount`,
`resolvePriceTier` and `resolveGrantTier` in `rules/orders.cpp` preserve
that distinction. The shared `hexNeighbors` supplies the coordinate walk.

**`supplyPool`'s own INITIAL value — RESOLVED (Stage 6 dyntrace
2026-07-12).** A read-only lldb dyntrace at PRISTINE BULL1 turn 1 (before
any order was issued) read `g_SupplyPoolConfederate` (`004ec194`) = 10000,
`g_SupplyPoolUnion` (`004ec198`) = 40000 — an EXACT match to `BULL1.SCF`'s
own `supply=10000,40000` key, which scf.md already documents and already
parses as `ScenarioInfo::supply`, `[Confed,Union]`. The pool's own initial
value is simply the scenario's authored `.SCF` supply pair, no derived
formula involved. Ported: `buildBattleState` (`rules/battle_state.cpp`)
wires `st.supplyPool` straight from `set.info.supply`; corpus-verified
(`corpus_battle_test.cpp`) against all 213 scenarios' own `.SCF` values,
plus an explicit BULL1 10000/40000 regression pin. The earlier draft of
this section's own zero-init placeholder (battle_state.h) is gone.

**Search history, preserved for the record** (the first pass's own bounded
search, before the dyntrace closed it — the reasoning stays useful: it
explains why the obvious `.SCF` match was initially DISCARDED, and the
`FUN_00494750` lead is a real, separate finding about the pool's WRITER
during play, distinct from its INITIAL value):

- The first pass compared `BULL1.SCF`'s own `supply=10000,40000` against
  gameplay.md's captured "Supply Points Available = 2105" and concluded it
  didn't match. **That was a red herring, not a contradiction**: 2105 is
  the pool MID-BATTLE (turn 2, after real play had already spent some of
  the opening 10000 via ordinary resupply activity — orders.md §3c's own
  "2105→1371 draw-down" citation was itself always describing an
  in-progress pool, never claimed to be the opening value). The dyntrace's
  own pristine-turn-1 read is what settles the ambiguity the first pass
  couldn't: no order had been issued yet, so 10000/40000 is unambiguously
  the TRUE opening value, and 2105 sits downstream of it by an amount this
  note never fully accounted for (some combination of AI-side draws and/or
  human draws before that specific capture point — not separately isolated,
  and no longer needed now that the init question itself is closed).
- Summing candidate per-unit quantities across BULL1's 24 Confederate
  roster rows (`.UDT` × `WEAPON.TXT` join, by hand) — sum of "Full Supply"
  (212), sum of "Supply Cost" (88), sum of "Weapon Cost" (848), sum of
  `men` (36637) — was the first pass's attempt to reproduce 2105 from
  first principles; moot now the real source is known to be the plain
  `.SCF` key, not a derived sum, but left here so a future reader doesn't
  re-walk the same dead ends.
- **`FUN_00494750` — a real, SEPARATE finding, not about the initial
  value.** The only function in the exported decomp corpus that WRITES
  either `g_SupplyPoolConfederate`/`g_SupplyPoolUnion` outside the scenario
  EDITOR (`ui_ScenEditInitNewScenario`/`ui_ScenEditApplySettings`/
  `FUN_00471310` — all editor-dialog `_atoi` writes) is `FUN_00494750`: it
  computes `weapon.SupplyCost(+0x6c) * unit.strength * <a param> /
  weapon.FullSupply(+0x68)` — the EXACT SAME formula shape this task's own
  `resupplyCostFor` implements — and conditionally ACCUMULATES it into the
  side's pool. Every call site read this pass (`combat_DrlCheckMoraleForRetreat`,
  `combat_DrlTakeEffectOfBeingShot`, `input_ApplyOrgCaptureCommand`, several
  more unnamed `FUN_*` sites) is a COMBAT/ORDER-EVENT call, not a scenario-
  open initialization loop — this is the pool's own IN-PLAY WRITER story
  (how the pool gains/loses points DURING a battle, beyond the resupply-
  order draw-downs this port already implements), now known to be separate
  from the (closed) initial-value question. Left OPEN as its own item:
  whether this port needs to model `FUN_00494750`'s own in-play
  accumulation (morale/retreat/being-shot side-effects on the pool) is a
  fidelity question for a future pass, not this task's own scope. Reliably
  mapping each call site's positional decompiler args back to the callee's
  own `param_3`/`param_4`/`param_5` slots still needs a register-level
  disassembly pass, not a decompiler-text read, if anyone picks this up.

**Per-unit dig-in/rest stat effects (Org/Qual/Exp/Hlth/Mor "going up") --
RESOLVED (Stage 6 Task 15), implemented in `rules/orders.cpp`
`applyRestDigInStatBuff`.** `ui_ApplyRestEffects` (`004bb760`) and
`ui_ApplyDigInEffects` (`004bc690`) both call the SAME two stat-effect
appliers with a 0/1 discriminant (rest=0, dig-in=1): `FUN_004669a0` writes
roster `+0x74` (.UDT col 7 = `BattleUnit::stat7`) and `FUN_00466a80` writes
`+0x78` (col 8 = `stat8`). Per field:

```
N = abs(terrainFX recovery amount)     // state_BuildTerrainEffects result dword:
      REST : +0x74 <- terrainFX+0x4c (O-Rest, TERRFX col 21) ; +0x78 <- +0x50 (H-Rest, col 22)
      DIGIN: +0x74 <- terrainFX+0x44 (O-digin, col 19)        ; +0x78 <- +0x48 (H-digin, col 20)
if N > 0: N += timeOfDayBonus          // FUN_00466610: 0 day / 4 night / 2 twilight
gain = 0; for i in 1..N: if rng()%100 < P: gain += 1   // FUN_00466b80 = binomial(N, P)
field += gain
```

`P` (per-point success prob) is difficulty-driven via `FUN_00466b80`'s
INLINE immediates: difficulty 0 (default) → 65, 1 → 50; difficulty 2 takes a
leader-quality FPU branch (.rdata constants) left UNPINNED — the port
defaults it to 65 (`restDigInSuccessProbability`, a documented TODO). The
`+0x44/+0x48/+0x4c/+0x50` recovery columns were PROMOTED into `TerrFxRow`
(`gamedata/terrfx.h`: `digInRecover7`/`digInRecover8`/`restRecover7`/
`restRecover8`) via the SAME `+0x10`-stride dword-per-numeric-column pattern
that placed Move/Form/DigIn/Rest/Prepared/Natural; corpus-cross-checked
(Grass infantry O-Rest=-8/H-Rest=-8 → N=8, matching the live-oracle REST
session Bonham Org 80→86 / Hlth 79→85, a binomial(8, 0.65) sample). N is
threaded through the port's existing Rng seam (`rules/rng.h`), NOT `std::rand`.

The third field, roster `+0x7c` (.UDT col 9 = `stat9`), is NOT binomial: it
is fully RECOMPUTED by `FUN_00467860` (named `combat_DrlRecomputeUnitMorale`,
Stage 8 Task 2 morale RE-verify, issue #16) from the freshly-buffed
stat7/stat8/stat10/stat11 + a leader-quality term + terrain support
(`TerrFxRow::morale`) + combat-history + a weapon-table term, minus a
strength-attrition term, clamped [1,99]. **CORRECTION (Stage 8 Task 2): this
is NOT the same function as the Task 11 fire/readiness estimate
(`fireEstimateForOwnUnit`/`combat_FireEstimateForOwnUnit`, `00465b50`, the
"FP-estimate 26→29" panel number)** -- the prior "==" claim in this slot was
wrong. `00465b50` is opponent-dependent (reads the global defending unit,
calls the real elevation-factor function against that enemy's hex) and
produces an on-demand UI estimate; `FUN_00467860` takes a single unit index,
never reads a defender, never calls the elevation-factor function, and
produces the PERSISTED per-unit morale scalar CR 0x1c/0x1d write on every
attack. See `combat.md`'s "CR 0x1c/0x1d dispatch topology +
`FUN_00467860` full unpack" section for the full term table, the raw-PE-
verified coefficients, and the PORT-RULE for Task 3.

**RECONCILED (Stage 8 Task 3):** `rules/orders.cpp`'s `applyRestDigInStatBuff`
own stat9 write (this section's own `+0x7c` recompute) previously called
`fireEstimateForOwnUnit` here -- the SAME now-corrected "==" claim this
section's own CORRECTION paragraph above disproved. Task 3 reconciled the two
call sites: `applyRestDigInStatBuff` now calls the SAME `rules::
refreshUnitMorale` (combat.h/combat.cpp, the CR 0x1c/0x1d port-side home)
the per-attack morale refresh uses -- one function backs both the rest/dig-in
recompute and the per-attack refresh, matching this file's own "stat9 is
fully RECOMPUTED by FUN_00467860" reading for BOTH call sites, not just the
per-attack one.

**RESOLVED (Stage 9 Task 10): the leader/strength cap `FUN_00466640`
(`combat_DrlRestDigInLeaderStrengthCap`, annotations' own citation has the
full disasm trail) that clamps BOTH fields DOWN afterward is now fully
pinned and ported.** Formula: `cap = clamp(combat_DrlRoundToInt(leaderU7 *
strengthFactor * K), 1, 99)`, `strengthFactor = ((origMen - men) * 0.5 +
men) / men`, then `if stat7 > cap: stat7 = cap` and `if stat8 > cap: stat8 =
cap`, INDEPENDENTLY. **Correction to the prior "unpinned" framing:** of the
two cap constants this section previously called unpinned, `_DAT_004ea268`
(the `0.5` in `strengthFactor`) turned out to ALREADY be pinned elsewhere —
it is `g_FormulaSeverityCap`, the SAME global the Stage 8 W3 terrain-
decrement component (`combat.cpp`'s own `kFormulaSeverityCap`) already
raw-PE-verified as `0.5` — not a second unknown constant at all. Only `K`
(`_DAT_004ea300`) needed a fresh raw-PE read this pass: `1.4` (one-off PE
section-table reader, `re/scripts`, not committed per convention; file
offset `0xe8d00`). The leader `+0x6c` offset identity resolves to
`LeaderRecord::u7` (the SAME slot `statDamageSuccessProbability`'s
difficulty-2 arm already reads via `leaderU7For`) — objdump confirms
`combat_DrlBuildLeaderInfluenceBlock` IS called with `unitIdx` (the
"dropped call arg" Ghidra's decompile shows as empty parens is real in the
bytes: `push esi(=unitIdx); call 0x44aed0`). The `DAT_004ffe2c`-gated
alternate branch (`FUN_004de1a7`) is confirmed this pass to be a shared
FPU-emulation-library trampoline (switches on `in_EAX & 0x3f` into
ST0-7/`swi(6)` trap handlers, ~10 unrelated callers project-wide) — not
gameplay logic, so the port takes the normal branch always, matching the
SAME `DAT_004ffe2c`/`FUN_004de1a7` pair already on record at
`applyHotLeadStatDamage`. Ported: `rules::applyRestDigInCap` (`orders.cpp`),
called from `applyRestDigInStatBuff` AND `sweepRoutedUnitsForRally`'s
settle-bonus pair (`FUN_00466e40`/`FUN_00466ff0` are real
`FUN_00466640` callers too, per the callgraph — not just
`FUN_004669a0`/`FUN_00466a80`). The "rarely binds" empirical read stands
(only already-very-high-stat units hit it) and is now backed by a live
formula rather than an absent one.

**Leaderless-case framing, corrected (spec review, this pass):** the leaderU7
input can NEVER be a raw 0 from the real source in the original —
`combat_DrlBuildLeaderInfluenceBlock` (`0044aed0`)'s own tail unconditionally
clamps all three of its output slots to `[1,99]` before returning, and a
load-time-leaderless unit is structurally unreachable in shipped data (corpus
census: 0 of 15,943 units carry the `99999` sentinel; even a default/unset
leader-index resolves to `g_LeaderTable[0]`, a real record, not an empty
one). Since Stage 15 (`2247fb5`) the port's `leaderInfluenceValue` applies
the same `[1,99]` clamp (`44b197..44b209`) to every slot, so a leaderless unit
reads 1, and the Stage 15 mint (`00462f90`) writes 50/50/50 instead of the old
Tier C default of 0. A live `u7 == 0` is no longer reachable in the port.

**Still deferred:** (2) the difficulty-2
FPU P branch; (3) twilight (+2) time-of-day, since the port's
`TurnController::isNight` schedule flag is binary (the rest order's shell
call site wires night=+4 from that real flag; the dig-in call site defaults
to +0 as `BattleScreenInput` has no `GameDataPaths` handle).

## Movement cost model gap — Move/Flee use conditional overwrite, not summation (GH #12, Stage 8 dig)

`state_ComputeHexMoveCost` (00414e30) resolves the destination hex's terrain
id(s) via the SAME TRANSFX join the port already has right, then calls
`FUN_00414b30` (00414b30) ONCE PER RESOLVED ID -- **including the single-id
case, not just multi-bit combos** -- threading a running 25-dword
terrain-effects accumulator (`DAT_005020f0`; offsets match terrfx.h's
established Move+0x10 / Form+0x14 / ... / H-Move+0x34 map).

Inside `FUN_00414b30`, **Move (+0x10) is WRITTEN as `newRow.Move + X` -- an
overwrite, not `+=`** -- gated on a two-value equality test plus a nonzero
check, with a flat `+2` fallback when the value equals `0x378` (888 -- the
same value already flagged as coinciding with TERRFX's Abatis "Contig?"
column). Flee (+0x1c) uses the SAME X but genuinely accumulates. Every other
field does plain `+=`, so Move is uniquely special.

**CORRECTION (Stage 9 Task 6 kit-writing fix round, static re-trace against
raw disassembly, not yet live-verified) -- the "overwrite, unlike Flee"
framing above does not survive a corrected buffer trace.** The
REGISTER-LEVEL FOLLOW-UP paragraph below had the caller's two temp buffers
swapped: `in_stack_00000018` (the operand added to X) is the RUNNING
ACCUMULATOR's own prior Move field, not "newRow"'s. Since that accumulator
value was already cloned into the function's local scratch before the gate
runs, `DAT_005021e8 = in_stack_00000018 + X` is arithmetically
`accumulatorMove_new = accumulatorMove_old + X` -- the SAME
current-plus-X shape Flee uses, not a fresh value discarding history. Move
and Flee both gate on the identical condition and both add X to their OWN
prior accumulator value when it fires; the earlier "Move is uniquely
special, overwritten not accumulated" reading is likely wrong, though this
needs the live session (`docs/superpowers/plans/
2026-08-01-stage9-mvcost-session-recipe.md`) to confirm by watching
`DAT_005020f0+0x10` move by exactly `+X`/`+2` relative to its own prior
value across hits, never jumping to an unrelated row's raw Move column.

**Why this matters:** the port's `terrainEffectSum`/`moveCost`
(rules/movement.cpp) treats a single resolved id as safe ("no accumulation
needed, just read the row"), but every resolved id -- single or combo --
passes through this call in the original. Anchor arithmetic (Radford's
col-69 path 6938->6931, BULL1, dyntrace-captured at 10 MP): the port's model
gives 6 plain-Grass hexes (TERRFX id 1, class 5/Cavalry, formation 0,
Move=3) = 18, plus the destination combo hex (Grass+Major Road+Trees, ids
1/7/4, summed 3+0+3 = 6) = **24** -- matching the port's own current output
exactly. But **18 alone already exceeds the real 10**, so the gap can NOT be
confined to combo-hex decomposition: the single-id path must also diverge,
which only this `FUN_00414b30` finding explains.

**RULED OUT this dig.** (a) ROAD/PIKE for this anchor path: BULL1.MHX +
TILEINFO/TRANSFX confirm only the two path ENDPOINTS (6938, 6931) carry a
Major Road overlay; the five intermediate hexes (6932-6937) are plain Grass
with no road bit -- cross-checked two ways (TILEINFO's TerrFx column and
MHX's own redundant `u2` bitmask, which agree with the port's
effectiveTerrFxMask for all 8 hexes). A road-corridor bonus is not the
mechanism here, whatever it explains elsewhere. (b) FORMATION LOOKUP:
`state_ComputeHexMoveCost` keys the row lookup on the unit's formation
exactly as the port's `TerrFxTable::find` does -- no missing discount.
(c) Incidental: `state_MoveStepLegalCost` (0045e900) reads the **Flee**
column (+0x1c) instead of Move (+0x10) when the mover is in retreat/flee
mode -- irrelevant to ordinary moves, but relevant to the rally/retreat
mechanic (GH #20).

**REGISTER-LEVEL FOLLOW-UP** (`objdump -d -M intel` pass). `FUN_00414b30`
takes exactly ONE argument (a scratch output-buffer pointer) -- the
`in_stack_XXXXXXXX` reads Ghidra's decompiler invents are NOT separate call
arguments; they are raw physical-stack-address peeks into the CALLER's frame,
exploiting a fixed relationship between `FUN_00414b30`'s entry ESP and two
temp buffers `state_ComputeHexMoveCost` allocates immediately before the call
(a fresh copy of the resolved TerrFxRow, then a copy of the running
accumulator). **This is a fragile, non-reentrant calling convention -- a
distinct decompiler hazard class from the by-address out-params this stage
already documented, and worth checking for elsewhere in this codebase.**
Register-traced, ORIGINAL (SUPERSEDED, buffers swapped -- see the
CORRECTION above and the fix-round evidence below): ~~`in_stack_00000018`
= the resolved row's own Move field; `in_stack_0000006c` = the RUNNING
ACCUMULATOR's own ID field (never written by this function, so it is
whatever seeded the accumulator).~~

**CORRECTED, with the buffer-identity evidence.** The caller
(`state_ComputeHexMoveCost`) builds these two temp buffers back-to-back
immediately before the call, and they land at different `in_stack_`
ranges relative to `FUN_00414b30`'s entry ESP:
- **R1** (the CURRENT resolved TerrFxRow, fresh from the master table)
  is set up first: `esi` is pointed at `&DAT_0060f920 + id*0x19` at
  `0x415005` (`lea esi,[eax+4*eax+0x60f920]`), verified against that
  exact row's own id via the assert at `0x41500c` (`cmp [esi],edi`), and
  copied via `rep movsd @0x41503c`. R1 occupies `entry_esp+0x6c ..
  entry_esp+0xd0`.
- **R2** (the RUNNING ACCUMULATOR, `DAT_005020f0`) is set up second
  (`mov esi,0x5020f0 @0x415041`, copied via `rep movsd @0x41504d`), and
  because it's allocated AFTER R1 it sits at the LOWER stack range: R2
  occupies `entry_esp+0x8 .. entry_esp+0x6c`.

So the correct attribution is the REVERSE of the original reading:
`in_stack_00000018` (`entry_esp+0x18`, inside R2's range) = the RUNNING
ACCUMULATOR's own, PRIOR Move field; `in_stack_0000006c`
(`entry_esp+0x6c`, the FIRST byte of R1) = the CURRENT resolved
TerrFxRow's own ID field. `FUN_00414b30`'s own initial self-copy
(`lea esi,[esp+0xc]` at `0x414b36`, esp having had one push so far =
`entry_esp+8` = R2's own start) corroborates: the function's local
working copy is cloned from R2/the accumulator, not R1 -- consistent
with the write later in the function updating the ALREADY-ACCUMULATOR-
sourced Move slot, not a fresh row value.

CORRECTION to an earlier reading: `state_BuildTerrainEffects()`, which
appears to take zero args where it seeds the accumulator, actually receives
**(unit pointer, DESTINATION hex pointer)** -- traced from the real pushes,
not the printed call. So the seed is a terrain-effects computation for the
destination hex via a simpler/single-tile path, and the per-id decomposition
loop only refines Move/Flee/O-Move/H-Move on top of it.

**STILL OPEN (the reason the anchor number is not yet reproducible).**
`in_stack_00000078` (X, the Move/Flee adjustment term) lands by offset math
at **R1's** (the CURRENT resolved TerrFxRow's, NOT the accumulator's --
see the buffer-identity correction above) dword-index 3; IF the runtime
record's leading four dwords mirror TERRFX.TXT's own numeric column order
(ID/Class/Formation/Contig? -- the only four numeric columns before
"Move"), then X is the CURRENT RESOLVED ID's own **Contig?** value (for a
single-id hex this coincides with "the destination hex's Contig?"; for a
combo hex it's per-sub-id, matching each iteration's own resolved row --
this is what the session recipe's §6 predicted-shape table actually looks
up, per resolved id, and it is unaffected by the buffer-identity fix since
it was always reading TERRFX.TXT's own Contig? column for the right row).
That is a structural inference from offset arithmetic, NOT a verified
read -- medium confidence, explicitly not pinned.
The other gate operand (`in_stack_000000d0`, compared against the
accumulator's ID) is `FUN_00415680`'s return value -- called once before the
per-id loop with the accumulator pointer, the attack/mode flag, the unit
pointer, and the destination hex's col/row; its own argument trace reached
hand-arithmetic depth where transcription error became a real risk, and the
dig stopped there rather than report a number it could not stand behind.

**ADDRESS CORRECTION (Stage 9 Task 6 kit-writing pass):** the call site
cited immediately below, 0x415056, disassembles to `mov edi, 0x5020f0` --
staging a register for the POST-call copy-back, six bytes before the real
`call 0x414b30` at 0x41505c -- inside the CALLER (`state_ComputeHexMoveCost`,
spans 0x414e30-0x4151f8), not inside `FUN_00414b30` itself
(0x414b30-0x414bbd, confirmed via `re/functions.txt`'s size column and a
static objdump pass against the user's own `gamefiles/WIN95/Cwg2.exe`).
The session actually used/planned (`docs/superpowers/plans/
2026-08-01-stage9-mvcost-session-recipe.md`) breaks at `FUN_00414b30`'s
TRUE ENTRY, **0x414b30**, where every value below is a bare
`[esp+OFFSET]` read with no further arithmetic. Treat "0x415056" in the
paragraph below as the historical citation that motivated the session,
not the address actually used.

**NEXT STEP (concrete, bounded, needs a tool this project's read-only oracle
policy currently forbids):** a live breakpoint at the `FUN_00414b30` call
site (0x415056) dumping both temp buffers plus the two gate values for (a) a
plain-Grass destination hex and (b) hex 6931 (the Grass+Major-Road+Trees
combo on the anchor path), compared against the known real MP costs, would
settle X and the gate in one session. Static disassembly has reached
diminishing returns. NOTE the house rule: read-only attach/dump only, never
watchpoints or continue-under-debugger (the Stage 6 freeze precedent) -- so
this needs either a policy exception with the owner's supervision, or a
different instrument (e.g. an instrumented replay of the move in a scratch
harness once X's candidate identity can be tested against several captured
moves at once).

**BLAST RADIUS once pinned:** rules/movement.cpp's `moveCost`/
`terrainEffectSum`, `stepCost`, `legalMoves`, `computeMovePath`,
`executeMove`'s per-step spend; the two compensating MP overrides in
`engine/tests/corpus_battle_test.cpp` (the 18-vs-24 citations); ai_planner's
reachability shading; and combat.h's `checkAttackMpCost` (tuned around the
inflated leftover-MP assumption) -- expect previously-unaffordable
move+attack combinations to become affordable, requiring fixture
re-derivation.

### STATIC PIN (Stage 9, 2026-09-08) — the whole cost model, read from the shards; the supervised session is NOT needed

**Headline 1 — the "10 MP for a 7-hex move" anchor was never a movement
measurement.** The 18→8 MP delta comes from `roster.bin` (pristine turn 1)
vs `roster_post.bin`, and the post dump was taken after a **TURN-2**
attack (this file's own dyntrace README and combat.md's "Dyntrace
2026-07-11" section both say: Radford "moved one hex and attacked" Boone at
7030 on turn 2, after the Union AI's turn 1 and the end-of-turn resupply).
MP resets to the type allotment (18) at each new turn
(`state_ResetUnitsForNewTurn`, §above), so the post-dump 8 is
`18 − (turn-2 one-hex move) − (melee attack charge)`, and the turn-1
6938→6931 approach is invisible in it. The melee attack charge is the
TERRFX **Attack** column at the DEFENDER's hex
(`combat_MoveUnitUpIntoBattleHex` 0048a330 → `FUN_00415420` 00415420,
whose returned record's Move slot is `BuildTerrainEffects(unit, hexBeingAttacked).Attack`;
7030 is plain Grass, class 5/formation 0 Attack = **10**), which alone
accounts for the dump's 18→8 difference by itself. **Stage 13 correction:**
that arithmetic does not establish a free approach. The live M command passes
`0,0,0` into the executor, which charges each Move step. The dumps do not
isolate the starting MP and execution boundaries of that turn-2 command;
they cannot override the byte-pinned charged path. GH #12's premise ("real
spend 10 vs port 24") remains VOID: there is no captured per-step cost for
that turn-1 path at all. See the Stage 13 pin below for the complete chain.
`corpus_battle_test.cpp`'s two MP overrides are compensating for a number
that was never real.

**Headline 2 — the model is fully static-derivable (all four open
questions closed from `re/export/decomp` + corpus, no live values).**
`state_ComputeHexMoveCost(unit, D=dest hex rec, S=src hex rec, bypassFlag)`,
for one step S→D:

1. **Seed** = `state_BuildTerrainEffects(unit, D)` (00414c40): start from
   the default record `DAT_004edb10`, then for every id resolved from D's
   own mask (`D+0xc` = `MapHex::u2`, MHX field 2 loaded verbatim by
   `00413d10` case 2; raw `00414cc6 mov eax,[edx+0xc]` → `call 004147a0`;
   `FUN_004147a0` tries the whole mask as a direct TRANSFX id
   first, else decomposes per bit — exactly `terrFxIdsForMask`), fold the
   TERRFX row (id, class `UNITTYPE+0x2c`, formation `unit+0xb0`) via
   `FUN_004149e0`: **Move/Form/Attack/Flee/Prepared/Natural/O-*/H-* all
   `+=`** (the port's SUM is right for those); `Rest` (+0x24) is
   zeroed if the row's Rest is 0; ~~**`Dig In?` (+0x20) and `Morale`
   (+0x38) are NEVER folded** (they keep the default record's value — the
   port's Task 8.5 SUM for DigIn is a small disclosed divergence, see
   follow-ups).~~
   **CORRECTION (Stage 10, 2026-09-09):** both halves of that sentence
   were wrong, re-derived directly against `re/export/decomp/00414c40_
   state_BuildTerrainEffects.c:33-41` and `re/export/decomp/004149e0_
   FUN_004149e0.c:40-64` this pass. **Morale IS summed**: `004149e0`'s
   `_DAT_00502190 = _DAT_00502190 + in_stack_000000a4;` (R2 accumulator
   +0x38 += R1 row +0x38) is right there in the function, just emitted OUT
   OF ORDER — AFTER the `+0xcc` (`_DAT_005021b8`) store a few lines above
   it in the decompiler's listing, which is why the original static-pin
   pass, reading top-to-bottom and stopping once it hit fields it
   recognized, missed it. A decompiler-hazard lesson: read EVERY store in
   a function before concluding a field is untouched; emission order is
   not field order. **`Dig In?` and `Rest` are ALL-ROWS BOOLEANS, not
   left alone and not summed**: `00414c40:40-41` sets `_DAT_00501fdc = 1;
   _DAT_00501fd8 = 1;` (Rest, Dig In? — record offsets +0x24/+0x20)
   immediately AFTER copying the all-zero default record `DAT_004edb10`
   (confirmed all-zero at raw PE file offset 0xebf10, `gamefiles/WIN95/
   Cwg2.exe`) into the accumulator — i.e. the seed STARTS true, not
   "keeps the default record's value" (that value happens to be 0, but
   the two fields are immediately forced to 1 regardless, so the old
   reading's premise was backwards). `004149e0:44-46,62-64` then zeroes
   each field when THAT ROW's own Dig In?/Rest value is 0 (`if
   (in_stack_0000008c == 0) _DAT_00502178 = 0;` for Dig In?, the same
   shape for Rest at `in_stack_00000090`/`_DAT_0050217c`) and never adds
   to either. Net: a hex whose folded rows are e.g. `{1, 0}` refuses
   (any zero row wins), matching neither "never folded" nor a sum. The
   port's Task 8.5 SUM was therefore a REAL divergence (not the
   "disclosed" no-op the old text implied) — closed by Stage 10 Task 5
   (`terrainAllRowsNonZero`, `engine/src/rules/movement.h`/`.cpp`, gating
   `applyDigIn`/`applyRest` in `engine/src/rules/orders.cpp`). See
   Follow-up (a) below, now closed.
   **CORRECTION (Stage 14 T1, 2026-09-30):** the earlier claim that `D+0xc`
   is "the same bitmask the port's `effectiveTerrFxMask` reproduces" is
   FALSE on the corpus. Over all 213 scenario `.MHX` files (615,462 hexes),
   `u2 != effectiveTerrFxMask(hex)` on 126,505 hexes in 208 files, in exactly
   two shapes: `u2=32769` (Grass|Tree, TRANSFX Index 0 → the original
   decomposes to Grass + Tree) vs port mask `32768` (Tree, direct Index 4),
   126,475 hexes; and `u2=33281` (Grass|Major Road|Tree) vs port `33280`
   (no TRANSFX row), 30 hexes. The original therefore sums the Grass row
   into every one of those tree hexes' seeds (e.g. class 1 formation 0 Move
   3+3=6 vs the port's 3). This was a PRE-EXISTING port divergence in every
   `terrainEffectSum` consumer (movement cost, terrain combat terms);
   ~~NOT changed by Stage 14 (owner decision pending)~~ **FIXED in Stage 14:
   Andy added it as Lane D on 2026-09-30, and T2B (`eed7722`, review fold
   `50c8e0c`) makes every rule read `u2`** — see "Stage 14 T1 fix round:
   terrain-value decomposition from u2 (Lane D)" and "Stage 14 close-out"
   below (evidence `/private/tmp/cwg2-stage14-t1-evidence/u2-vs-mask.log`). It does not
   change any retreat-admission (Flee `[1,19]`) outcome on shipped data —
   checked for every class/formation of both shapes. The Stage 14 LOS
   block lookup keys `u2` directly (combat.md "Stage 14 T1 pins", P-9).
   Then the `.TMD` terrain-mod overlay (`FUN_00414bc0`) if `terrModIdx`
   is valid, then `Move = max(Move, 0)`. The `.TMD` overlay itself never
   touches Dig In?/Rest — Stage 10 Task 4's own column-to-field mapping
   (`docs/formats/tmd.md`) covers exactly which six fields it writes;
   not duplicated here.
2. **Hexside, then legality.** First `00415520(U, D, S)` at `414e9e`: a land
   unit may not cross a side of D whose two `u12` digits facing S
   (table `0x4edc48[d]`) are both water, unless D's `.TMD` col 1 > 0
   (bytes in the addendum to `re/export/stage44-evidence/pins-rout-target.md`;
   ported for Flee in Stage 44 and for Move in Stage 49, #232, `hexsideAdmits`).
   Then `FUN_00415680(col,row, unit, fleeFlag, seed)`: the seed's
   Move (or Flee when fleeing) must be in **[1, 19]**, else blocked; then a
   coast/water 7-digit-pattern rule (hex `+0x78` = `MapHex::u12`, MHX field
   12, digit-split by `FUN_00499de0`).
   ~~mainly gates naval classes 11/12 and returns 1 for ordinary land hexes.
   (Unported; note only.)~~
   **CORRECTED (Stage 14 T1, 2026-09-30, raw `415680..415953` read to the
   function end):** the land ladder is NOT "returns 1": it REFUSES
   water-coded land hexes (e.g. land, Flee 3: `u12=1111111` refuses,
   `0011110` refuses via the 5/0 wrap pair, `1101010` refuses). The whole
   routine is pinned in "Stage 14 T1: retreat-candidate admission
   (`00415680`, flag 1)" below and is PORTED for the retreat search only
   (Stage 14 T2 `retreatAdmits`); the ordinary-movement use (flag 0) is
   ported in `moveCost` since Stage 51 (#258, `stepAdmits`).
3. **Road-following** (`FUN_00415200(D, S)` 00415200): find the direction
   `dir` ∈ 0..5 such that `neighbor(D, dir) == S` (`FUN_00474650`, the
   same 18-int parity table as `FUN_004747e0`). Split D's `.MHX` **field
   11** (hex record `+0x74`, the road 7-digit code: LEADING digit = road
   type — 1 Road, 2 Major Road as the BULL1 rows show — and the six
   following digits are sides 0..5, side k = digit at 10^(5−k)) — if the
   side-`dir` digit is > 0, return the TERRFX id of the road bit present
   in D's mask (probe order 0x100 Road → 0x200 Major Road → 0x4000 Sunken
   Road → 0x2 City, via `FUN_00414700` = TRANSFX bit→Index bsearch); else
   split **field 14** (`+0x80`, the rail code) the same way and return the
   rail id (0x400 Rail / 0x800 Un-Rail); else 0. Verified on the corpus:
   6837's code 2101010 → sides 0/2/4 = N, SE(=6938), SW(=6738), and 6938's
   own code has side 5 (NW = 6837) while 6738's has side 1 (NE = 6837) —
   three hexes mutually consistent under this decoding.
4. **The per-id loop runs ONLY when step 3 returned a road/rail id.** Save
   Move/Flee, zero Move, Flee, O-Move, H-Move; strip Stream (0x20) and
   River (0x40) from D's mask; for each remaining resolved id call
   `FUN_00414b30` with R1 = that TERRFX row, R2 = the accumulator: if
   `R1.ID == roadId && R1.Contig != 0`: `Move = R2.Move + Contig`,
   `Flee += Contig` (Contig = row dword 3 = the TERRFX **"Contig?"**
   column — the layout is ID/Class/Formation/Contig?/Move… 25 dwords, Move
   at +0x10 as terrfx.h already had, so dword 3 is Contig? by
   construction, not inference); **any** row whose Contig is 888 (Abatis),
   the road's or not, adds 2 instead (bytes `414f09..415099`; Stage 49,
   #233: an abatis on a road costs Contig + 2, a road row whose own Contig
   is 888 gives 2); O-Move/H-Move `+=` unconditionally. After the loop: `if Move < 1:
   Move = saved seed Move` (same for Flee). Net effect: **a step that
   follows a road costs that road row's Contig? value INSTEAD of the
   summed terrain Move** (Cavalry mounted: 2 on Road/Major Road/Sunken
   Road, 3 on Rail, vs 3 on Grass); everything else costs the seed.
   ("Overwrite vs accumulate" was a false dichotomy: the accumulator is
   zeroed first, so `R2.Move + X` IS `X`.)
5. **ZOC** (fourth argument/bypassFlag == 0 only): if both S and D are enemy-ZOC hexes
   (`state_IsZocHex` twice) and (`unit.MP < UNITTYPE fullMP` or
   `distance(D, unit.currentHex) > 1`) → Move and Flee = 0. The original
   origin is the unit record +0x8c, not S. Stage 13 pins the complete
   predicate below; T4 implements the bounded all-visible rule.
6. **Enemy-occupied D** → Move = 0. `Move < 0 → 0`.
7. **Climb penalty**: `if Move != 0 && D.elev > S.elev: Move += D.elev −
   S.elev` (`+0x38` = `.MHX` field 6 `elevGrid`, mhx.md). Descending is
   free of this increment. The port's `movement_cost.cpp` applies the uphill
   increment; Stage 13 preserves that terrain-cost owner.

Per-step MP spend (`state_ExecuteMoveOrder` 0045c1e0) is exactly this
record's Move (Flee when fleeing), with the quirk `MP == 1 → 0` after each
step. The flood fill (`state_FloodFillMoveRange` 0045e520) sums the same
per-step values against the MP budget.

**Corpus check of what the port must now reproduce.** Radford (class 5,
formation 0, 18 MP) at 6938 on BULL1: the straight column-69 path
6938→6931 has NO road on the six intermediate hexes (`.MHX` field 11 = 0,
masks = 1) and costs 6×3 + (3+0+3) = 24 > 18 — unaffordable in the
original too. The Major Road runs 6938 →NW 6837 → N 6836…6832 → 6831 →NE
6931 (codes 2001001 / 2101010 / 2100100×5 / 2010100 / 2100010, all
mutually consistent), 8 road-following steps at Contig 2 = **16 ≤ 18**,
no climbs (elev 6,6,6,6,6,5,5,5,5). So the original reaches 6931 on turn
1 via the road at 16, which is the tooth Task 7 should pin (a
`computeMovePath` over the real map yields the 8-hex road route at 16, and
the six-hex column route is not reachable at 18). Independent qualitative
corroboration: `re/oracle/31-move-range-shading.png`'s reachable region
visibly extends as a corridor along the road.

**Closed by this pin (the four "STILL OPEN" items above):** X = Contig?
(by layout); the gate's other operand = `FUN_00415200`'s return (the
`in_stack_000000d0` slot is the caller's `-0xb0` local, the dword
immediately after R1, set from that call's result inside the loop — not
`FUN_00415680`'s return as the session recipe assumed; `FUN_00415680`
returns only 0/1 and is the legality gate); the buffer identities (R2 =
accumulator at entry+0x8, R1 = row at entry+0x6c, cross-checked against
the caller's own `auStack_178`/`aiStack_114` layout); and the "single-id
path must diverge" inference (it doesn't — the anchor was wrong).
**The Stage 9 Decision-4 supervised live-breakpoint session is therefore
unnecessary and is retired unused; no live values were taken.**

**Follow-ups (not #12):** ~~(a) `Dig In?`/`Morale` never folded in the seed
(port sums DigIn);~~ **CLOSED by Stage 10 Task 5** (2026-09-09) — see
Headline 2 step 1's own CORRECTION above: Morale is summed (a
decompiler-emission-order miss, not an unfolded field), and Dig In?/Rest
are all-rows booleans, not left alone and not summed; the port's Task 8.5
SUM was the real divergence, now fixed (`terrainAllRowsNonZero` gates
`applyDigIn`/`applyRest`). (b) `FUN_00415680`'s coast-pattern legality and
the [1,19] range gate; (c) the ZOC full-MP rule; (d) the move-and-attack
approach-step debit. **CLOSED within Stage 13's approved boundary:** T1 pins
(c)/(d), T4 implements ZOC, and T5/T6 share complete approach planning and
charged execution. The free-approach hypothesis is superseded. See the T1
matrix and Stage 13 close-out below for the explicit fidelity limits.


### Stage 13 T1 verified ZOC / approach execution pin (2026-09-29)

This is a notes-only static pin, not an implementation or oracle result.
Read the complete 13 requested shards, their symbol/address caller census,
and the adjacent path, formation, retreat and terminal-attack shards. Raw
`objdump -d --x86-asm-syntax=intel` inspection covers the entire executable,
including the requested 414e30–415680, 416c10–417000, 44d4e0–44d780 windows
and full executor/formation/caller ends. Local reproducible artifacts are in
`/private/tmp/cwg2-stage13-t1-evidence/`: `census.txt`,
`caller-census.txt`, `raw-callers.txt`, `full.asm`, `pe-mapping.txt`.
These are read-only derivatives of the original evidence, not committed exports.

**PE mapping independently derived from the section table:** ImageBase
400000; `.text` VA 401000, virtual length e858b, raw offset 400, raw length
e8600; `.rdata` VA 4ea000/raw e8a00; `.data` VA 4eb000/raw e9400
(raw length 16400, virtual length 2f5420). Thus text file offset is
`VA - 401000 + 400`; do not map zero-filled `.data` virtual tail to file
bytes. Roster record stride f8: type index +60, weapon index +68, actual
hex +8c, MP +a0, formation +b0, side +b4. A decompiler expression
`unk_0x4 + N` means absolute `N+4` (stat7/8/9 = +74/+78/+7c).
UNITTYPE stride 64: class +2c, MP +30, Form Change +4c, ZOC +50.

**One caller/operand matrix.** `U` is roster pointer; `S/D` are adjacent
source/destination map records; `O` is U.currentHex; `M` is live or substituted
MP; `F` is UNITTYPE.MP. “None” under writes means no roster MP write.
The port-counterpart column records T1's prescriptions, implemented by T4–T6
as summarized in the close-out below; it is not a list of pending work.

| Address / all direct call sites | Operands, read state and order | MP budget / writes | Port counterpart / boundary |
|---|---|---|---|
| 45d7c0; calls 4150e6,41510a,45c077,45c099,45c547,45c569 | `(side,hex)`; occupied queried hex first (45d950), then six neighbors (474650→45d860). Side is U+b4; first occupant owns the occupation test. | None | `isZocHex`; all visible, valid-map neighbors only |
| 45d860; call 45d82c | `(side,col,row)`; occupancy>0, first occupant side != side, first occupant visible; then ANY occupant: ZOC!=0 AND (formation==1 OR FormChange==0). No second-occupant side/visibility retest. | None | Preserve this grouping, not any-enemy-projector aggregation |
| 4b79b0; 71 raw direct calls listed below | `(unitIdx)`; no-fog byte 5f3dfb==0 immediately true; otherwise visibility record +f4, autoplay/campaign/current-player branches. This is visibility, not an alive test. | None | Approved all-visible model; no persistent FOW |
| 414e30; calls 4358fd,44a757,45c034,45c505,45ea95,4765fc,4918e1,4980f2,498315,498527 | `(U,D,S,bypass)`; terrain seed and legality, road override, if bypass==0 distance(D,O) and source ZOC then destination ZOC; block if both AND (M<F OR distance>1); enemy D block, negative clamp, climb last | Returns effects Move +10/Flee +1c; no MP write | Pure `moveCost` stays terrain; shared ordinary step gate adds state. Retreat never routed through new ordinary API |
| 45e520; call 45d5e9 | `(unit,redraw,budget,mode,excludeEnemy)`; origin is unchanged; before 45e900 set U.MP=savedMP−raw cumulative cost; after edge restore savedMP. Enemy terminal edge uses 415420. | Raw cumulative <= budget; **no one-MP collapse in flood** | Range/path retain raw costs but stop expansion at executor-exhausted MP; explicitly differs from original permissive flood |
| 416c10; calls 4169f9,416be6,47743f | `(target)`; Range>1→490430 direct only; Range<=1→491260 path to enemy and penultimate approach; path length>2→M; then conditional F; then A | Budget before commands, M→F→A writes in that order | One planner for human/AI/highlighting; no second selector |
| 415420; calls 45ea58,48a404 | `(U,D,S)`; D.Attack; if <1 AND FormChange!=0, read S.Form then copy U and set copied formation=1; reread D.Attack; if still<1 return Move0, else Move=Form+Attack; clamp negative to0 | Terminal path cost, no live MP/form write | Attack/form previews owned above movement; terminal enemy is not an ordinary move destination |
| 491760; call 4913fb | `(unit,target,pathLength,pathIncludingOriginAndTarget)`; Range>0 early target.Attack budget only; Range0 subtract ordinary approach edges excluding target, optional Form at penultimate/current hex, temporarily formation1, Attack at target, restore formation | Local signed remainder; no live MP substitution/collapse. Range0 optional form: class!=5, formation0, FormChange!=0, positive Form required | Complete feasibility for Range0 **and 1**, using actual post-move/post-form MP; preserve Range>1 no approach |
| 44c130; calls 416b3f,416ddf,477238,47753c,49771f | `(out,unit,penultimateHex,1,1)` at attack caller. Writes tag M, header byte3=2 when last arg nonzero; payload dwords unit,dest,1 | Metadata does not suppress debit | Planner stores exact route; no replay engine added |
| 44bd20; calls 44ba18,4c0058,4cffb9,4d2ea0 | case M reseeds from record+8, copies payload three dwords; calls 44d4e0 at44bf8e | No special attack-M mode | Shell keeps current RNG pipeline; planner has no RNG |
| 44d4e0; call44bf8e | payload unit,dest; clears dug-in; at44d55f pushes `&out,0,0,0,dest,unit` in reverse cdecl order; payload[2] not an executor suppression flag | Calls ordinary executor; post-handler may zero residual MP if44a670 finds nothing payable | Ordinary approach charged |
| 45c1e0; calls44d55f,44d78b,497d68 | `(unit,dest,skipTail,useFlee,suppress)`; computes path, per edge calls414e30 with **suppress as fourth argument**, selects effects+1c when useFlee; extra ZOC test under suppress==0 | ordinary subtract at45c652; MP==1→0 at45c665–66a. suppress skips affordability/debit but not the final one-MP write | Exact-path preflight then commit; charged approach; preserve separate existing displacement |
| 48a330; call496d2a (496490 wrapper) | `(unit,from,battleHex)`; pushes U,D=battleHex,S=from into415420 | subtract returned Move from U.MP; 1→0; negative warns and clamps0 | This is terminal battle move-up, **not the preceding ordinary approach**. Port retains existing final attack MP=0 policy/exchange order |

Visibility's complete raw direct-call census (addresses of CALL instructions):
4168f7,4169ec,416acf,416ba0,417281,417396,4323f7,4325db,44a87d,
44c8bb,44c96c,44cafc,44cc2f,44cc88,44cdcd,44ce34,44cef7,44d2d0,
44d519,45c3d4,45c698,45c836,45cc7a,45d3a1,45d8bc,45d9aa,45ddcd,
49acd4,49af1f,49b04f,49b258,49b518,49b953,49bab0,49baee,49c17a,
49c1ac,49c319,49c3fc,49c68e,49d1da,49d20f,4b7722,4b785e,4b7fd2,
4b80a6,4b8347,4b8415,4b8522,4b85f6,4b8897,4b8965,4b8b12,4b8b58,
4b8c48,4b8c8e,4b8d8f,4b8dd5,4b9012,4b9058,4b9148,4b918e,4b928f,
4b92d5,4b94a3,4b9790,4b981a,4bff26,4c4d23,4c5243,4d9285.
The symbol census distinguishes executable calls from comments mentioning an
address (e.g. 4c0be0 is not itself a raw caller of 416c10).

**Raw discriminators:** executor stack base after prologue is entrySP−628;
arguments unit/dest/skipTail/useFlee/suppress are at +62c/+630/+634/+638/+63c.
45c455 overwrites the +630 destination argument slot with the next path hex
(after its outstanding push); ESI holds the prior path hex. Thus45c547/569
test actual adjacent source/destination, not the final requested endpoint.
45c4b7 pushes +63c as the fourth414e30 argument;45c511 selects Flee via+638.

**Cost-function discriminators:** 4150ba loads `[U+8c]`, 4150c2/c3 pushes it and
`[D]` for distance at4150c4; 4150e4/e5 pushes `[S]`, `[U+b4]`;
415108/109 pushes `[D]`, `[U+b4]`. 41514b compares `[type+30]` with
`[U+a0]`, `jg` blocks; 415151 compares distance to2, `jl` allows.
Thus equality M==F is allowed, M>F also allowed for distance<=1. It is
not “must equal full MP.” 415158/15d zeros both Move/Flee; enemy check
41517a follows; 4151bc reads D+38 minus S+38 for climb only if Move>0.
45d8ab tests first-occupant side before45d8bc visibility; 45d905 reads
+50, 45d90c tests formation1, 45d918 tests +4c==0. No grouping ambiguity.

**Edges:** 474650 writes out-of-map neighbor coordinates before returning
−1. 45d7c0 ignores that return, and 45d860 does not bounds-check its grid
index. This original fixed-grid edge/padding read is not a safe logical-map
contract. The port skips invalid neighbors and returns false for invalid
queried hexes, with no wrap or phantom projector. Movement45e900 separately
validates both endpoints with475620 before any cost. This is a disclosed
bounds-safety boundary, not a claim that original edge memory was empty.

**Hypothetical versus committed state:** 45d600 calls45d5d0→45e520 then
45d650 extracts predecessors; neither relocates U or collapses remainder1.
45bd70 subtracts costs into a local remainder (no collapse); its secondary
ZOC check uses that local spent MP. 491760 likewise subtracts into a local
budget, changes only live formation temporarily, then restores it. Its Move
calls therefore still see the original live MP/origin, unlike flood probes.
The executor reads spent live MP and relocates after each committed step;
its +8c operand is then the latest actual hex. The bounded port supplies an
explicit command origin and execution-consistent hypothetical MP to all
ordinary planning/preflight steps; it does not pretend these original callers
shared a single state transition. Above-full type MP can expose further
original flood/executor disagreement; fixed command-origin restriction wins
in the port. No alternate original path/fallback engine is added.

For initial MP4 and terrain step costs3,1: original flood admits raw total4
(and MP3 after cost3 is **not** the state: the residual is1); executor pays3,
collapses1→0, arrives at the first hex, then cannot pay1. Port range returns
first hex with **raw cost3**, its execution/preflight says **MP0/debit4**,
and excludes the second endpoint. MP5 with costs3,1 produces2 then0;
raw total4, debit5. MP1 with cost1 produces0 and is legal absent the ZOC
full-MP gate. With both endpoints ZOC and F4, initial1 is blocked **before**
any debit; initial4 with cost3 is allowed then ends0. A rule “one MP always
gets one step” would contradict the comparison order.

**Formation:** M executes in starting formation; F is enqueued after M when
class!=5, formation!=1, FormChange!=0; A follows. 45dc00 reads Form at the
unit's then-current approach hex/pre-change formation, subtracts at45dde9,
compares remainder1 at45ddfc and writes0 at45de01, applies formation fatigue once, and flips formation. 491760's budget
instead subtracts raw Form without collapse. Port auto-reform and manual
formation share applyFormationToggle; T5 added the confirmed
one-MP collapse there and exposes resultMp in the existing preview. Both
callers change at that boundary, with a manual/automatic fixture each.
No fatigue or RNG happens on rejected preflight; successful auto-reform
applies existing fatigue once through its current owner.

**Retreat is not an approach:** 498be0→44d710 sets classes2/4/7/8 formation0,
then calls45c1e0(unit,dest,0,1,1,&out) at44d78b: Flee selection and
suppression. 497760 instead passes0,1,0 at497d68: Flee
selection alone does not imply suppression. 44d4e0 passes0,0,0. Neither
M header byte3 nor payload[2]==1 changes those literals. No free-approach
hypothesis survives this chain.

**Independent corpus/layout check:** tab-separated numeric-ID rows in
`iso/CWG2DATA/SPREAD/{UNITTYPE,TERRFX,WEAPON}.TXT` (section/comment rows
excluded; weapon IDs legitimately repeat across UnitType): 16 UNITTYPE
rows; MP range6..21; ZOC/FormChange each0/1. IDs1001 Infantry class1
MP13 Form1 ZOC1;1002 Engineer class2 MP9 Form1 ZOC0;1003 Specialist
class3 MP15 Form0 ZOC1;1004 Cavalry class5 MP18 Form1 ZOC1;1008 Heavy
Artillery class9 MP6 Form0 ZOC1. Other ZOC1 IDs1006/1007 (classes7/8),
all other IDs ZOC0. Text nonnumeric Description occupies 40 bytes in the
binary UNITTYPE record, explaining class+2c/MP+30/Form+4c/ZOC+50.
TERRFX has480 numeric rows, terrain IDs1..24, classes1..12, formations0/1;
string columns are not dwords: binary numeric layout ID/Class/Formation/
Contig/Move/Form/Attack/Flee puts Move+10, Form+14, Attack+18, Flee+1c.
Grass(id1) tuples (Move,Form,Attack,Flee): class1 form0=(3,3,0,3),
class1 form1=(4,4,7,3), class3 form0=(3,0,8,3), class5 form0=(3,5,10,3),
class5 form1=(5,6,10,3). WEAPON has182 numeric rows, actual Range set
{0,1,5,6,7,8,9,10,12,14,15}; Range1 IDs200,201,202,600,601,602,603
are Specialist weapons. Range0 direct and approach use491760's composite
budget; Range1 takes the same move/formation command lane but491760's
Range>0 early exit budgets only target Attack; Range>1 never approaches.
The approved port intentionally requires complete execution affordability
for Range1 too; it does not replicate that underbudgeting inconsistency.

**Remaining bounded differences:** deterministic lowest
raw path cost then lowest hex ID among fully feasible candidates replaces
491260's path-to-target/penultimate selection and its occupancy fallback
(DAT_4f40f8). All-visible and safe map edges are explicit above. Port attack
completion still zeroes MP under its existing Stage7 owner ruling; this pin
does not change exchange ordering or reproduce terminal battle movement.
T4 replaced the old unmodeled-ZOC and ambiguous bypass comments. T5 corrected
the post-form preview/budget and Flee-column comments; no Flee consumer was
added. T6 removed selectApproachHex and the move-then-undo rejection lane.
These were implementation follow-ups to notes-only T1, now completed.

### Stage 13 T4 movement implementation

`movement.cpp` now owns the strict named UNITTYPE.MP accessor, shared axial
hex distance and all-visible `isZocHex`. `movement_flow.cpp` owns one immutable
ordinary step evaluator, used by range, predecessor paths and exact-path
preflight. Both-ZOC steps require remaining MP **at least** configured full
MP and destination distance at most one from the fixed command origin.
Entering or leaving ZOC alone does not require a resolved allotment. Enemy
occupation and cap-two block transit; incompatible friendly pairs remain
transit-only under the existing owner ruling. Terrain/road/climb resolution
stays in `movement_cost.cpp`; retreat/displacement keeps that pure reader.

The T1 bounded differences are now implemented: raw costs still rank and
label paths, but hypothetical MP collapses one to zero after each debit and
zero cannot expand. The original flood did not perform that collapse. The
fixed command origin also remains fixed in above-full-MP synthetic cases,
where original execution's live relocation could loosen a later gate.
`previewMovePath` validates the entire supplied route, including repeated
hexes and endpoint admission, before `executeMovePath` writes VP or state.
Execution uses exactly that route and one undo entry; undo also restores the
original stored stack order when a mover leaves and returns to a stack.
Ordinary attack approaches remain charged; T5/T6 subsequently integrated
the shared approach planner and exact-path executor, described below.

The hand-derived local ZOC tests preserve the T1 29-field parsed terrain
recipe and explicit unit types. Two older movement fixtures needed MP3 in
place of MP2 to retain their named two-step transit/path assertions after
MP1 collapse; the cap-two sibling received the same correction so its
passing transit refusal still isolates the cap rather than exhausted MP.

Task 4's HARDEE1/2021/8-attacks/seed1 and BULL1/1000/5-attacks/seed1
headless checkpoints retained byte-identical stdout and stderr against the
immutable `ae046b1` baseline. They exercise the existing combat/displacement
lane; the focused movement vectors above, rather than output equality,
establish the changed ordinary-movement eligibility and debit behavior.

### Stage 13 close-out: implemented contract at `5fb36b8`

T4 (`547ce77`), T5 (`f29c15a`) and T6 (`6f47f03`) implement the independent
T1 pin above. All-visible ZOC preserves first-occupant ownership and the
any-occupant projector grouping. Both-ZOC movement needs remaining MP at
least UNITTYPE.MP and destination distance at most one from the fixed command
origin. Planning carries actual remaining MP, including each debit's 1→0
collapse, while raw terrain cost ranks paths. This intentionally differs
from original raw flood budgeting and the executor's relocating live origin.
Invalid queried hexes/neighbors are safely rejected/skipped rather than
reproducing the original unchecked fixed-grid reads (`0045d7c0/0045d860`).

`rules/attack_plan.cpp::planAttack` is the sole approach selector. It previews
each candidate's exact path and complete ordinary attack eligibility, then
chooses minimum (raw path cost, hex ID) among feasible candidates. Original
`00491260` instead uses a path to the enemy, its penultimate hex and fallback
machinery; that path engine remains outside scope. An already-in-reach attack
uses its current hex only; Range>1 stays direct only. Range0 and Range1 both
budget movement, needed formation and target Attack using actual post-move
and post-form MP. This deliberately improves on `00491760`'s Range1 early
target-Attack-only check, despite the original M→F→A command lane charging
the other components too.

The four cost concepts remain separate:

| Concept | Original evidence and current port contract |
|---|---|
| Affordability | `00491760` and `00415420` read costs without a live debit. The port exposes raw Attack budget/remainder separately from committed MP. |
| Ordinary approach movement | `00416c10` → M → `0044d4e0:44d55f` passes executor flags `0,0,0`; `0045c652/0045c665` subtract Move and collapse 1→0. `executeMovePath` charges each accepted step, with total execution debit potentially greater than raw terrain cost. |
| Terminal attack move-up | `0048a330` → `00415420` charges the terminal battle edge, including its conditional Form term. This is distinct from approach movement. The port retains its existing successful final attack MP=0 policy; no terminal move-up reconstruction is claimed. |
| Retreat/displacement | `00498be0` → `0044d710:44d78b` passes `0,1,1`; `00497760:497d68` passes `0,1,0`. Flee selection and debit suppression are separate operands. Ordinary approach execution has neither suppression nor a new displacement gate. |

Manual and automatic formation now share `mpAfterDebit` through
`applyFormationToggle`, including the `0045dde9/0045ddfc/0045de01` collapse.
Pure preflight rejects before formation fatigue or RNG; successful fatigue
runs once in the existing order. Shading, the Specialist picker probe,
human orders and existing AI orders consume the same ordinary planner.
Charge is evaluated at its chosen approach before movement, after any human
stack choice. Ordinary shading does not promise Charge affordability or
consent. Yes revalidates the exact plan, attacker/ordered targets/unit-zero
payer snapshots and all Charge terms; stale routes or prices require a new
order. Exact-path preflight precedes movement, VP, undo, animation and logs.
Rejected/declined orders preserve gameplay and actual RNG; pending UI/arm
clearing follows its existing owner. No move-then-undo rejection contract or
second approach selector remains.

### Stage 13 T6: accepted Charge price before casualties

The stand-fast regression exposed a real timing defect: unit zero with 100
men and three rolls quotes 60; return fire leaves 99, and the old port reread
then charged 59. Original `0044d35e` reads absolute roster `+0xbc`,
`0044d365` multiplies by rolls, `0044d36a` divides by −5, `0044d36c` debits
the pool, and `0044d383` adds unit-zero history, all before `0044d3c2` calls
`0048aba0`. The quote reads `+0xbc` at `00464bf9` and divides by 5 at
`00464c09`. Shards `0044d2b0:23–35` and `00464a70:54–63` agree with the
independent raw pin in
`/private/tmp/cwg2-stage13-t6-price-evidence/price-pin.txt`; T6 spec review
independently disassembled both sites. No oracle was needed.

`resolveAttack` now captures the applicable local cost after successful
preflight and before exchanges, then reuses it at the existing result/pool
write. Movement and reform do not change men. Accepted 60 remains 60 after
the casualty; a separate unit-zero payer with 97 men still costs 58, and
free Charge costs 0. The history credit remains at the port's existing late
bookkeeping site because `refreshUnitMorale` reads history during combat.
The old source claim of timing equivalence was false: commuting pool adds
does not justify sampling strength after casualties or moving history across
its reader. Price sampling is corrected; full original write/exchange timing
is not reconstructed.

Both normal `0048aba0` and rear `0048c510` HTHCF conjuncts remain covered
independently, including §1b's Stage 11 T4 correction. Stage 12 #22 still
covers existing callers only: the original first defender forward-family
shot and second attacker HandtoHand shot are not separate port exchanges;
the existing HandtoHand return has different timing. `00464330` pre-fire
policy remains unported. See combat.md's Stage 12 matrix and Stage 13
checkpoint, and the implementation plan's close-out for exact task hashes,
61 mutation records, test counts and pending full-stage audits.

> **Superseded by Stage 16 T1 pins (2026-11-20), combat.md Q2/Q7:** the conjunct's polarity is
> inverted in the port (exchange 2 is Charge-only), and `0048c510` is also the surprise-attack
> wrapper (`00463840` result 2), not only the rear one.

## Stage 14 T1: retreat-candidate admission (`00415680`, flag 1) — PINNED, raw-verified

Read to the function end from raw bytes (`415680..415953`; evidence
`/private/tmp/cwg2-stage14-t1-evidence/raw-pins.txt` "Q1"), decompile
`00415680_FUN_00415680.c` agrees. Signature `(col, row, unit*, fleeFlag,
seed*)`; the live retreat search `0048a490 → 004dca30` passes `fleeFlag=1`
and `seed=0` (`004dca30` last line), so the seed is always rebuilt by
`state_BuildTerrainEffects(unit, hex)` (`00414c40`, `4156bd`).

1. **Seed.** `00414c40` folds every TERRFX row resolved from hex `+0xc`
   (`MapHex::u2`, see the Stage 14 correction in "Headline 2" step 1) for
   the unit's class (`UNITTYPE+0x2c`) and formation (`unit+0xb0`), then —
   only when `0 <= terrModIdx < 0x48` (`414da4..414dab`) — calls `00414bc0`
   with the `.TMD` row pushed as five stack ints. Raw push order
   (`414db4..414dd9`) puts col 0 at `[esp+0x6c]` and col 1 at `[esp+0x70]`
   inside `00414bc0`, whose `_DAT_0050203c += in_stack_00000070` therefore
   adds **TMD col 1 to Flee (+0x1c)** (and to Move +0x10) unconditionally.
   An unresolved terrain triple asserts (`util_AssertFail` `newterr.c`
   0x52a/0x52b: release MessageBox, Ignore continues on garbage) — port
   bound: refuse.
2. **Flee range** (`4156c5..4156e5`): `fleeFlag != 0` → read `+0x1c`; refuse
   unless `1 <= Flee <= 19` (`jle`/`cmp 0x14; jl`); then `4156e3 test edx;
   jne 4156fd` skips the Move (`+0x10`) read entirely.
3. **Naval early admit** (`4156fd..41573d`): `UNITTYPE[unit+0x60]+0x2c ==
   0xb` and hex `+0x78 == 0x10f447` (1111111) → return 1.
4. **Coast code** (`41574a..415779`): `FUN_00499de0(local[7], 7, hex+0x78)`
   writes `d[i] = (code / 10^(6-i)) % 10`, i.e. `d[0]` = the leading
   (millions) digit = centre, `d[1..6]` = sides 0..5. Hex `+0x78` is MHX
   **field 12** (`00413d10` case `0xc` stores `unk_0x6c+0xc`), port
   `MapHex::u12`. Corpus: every digit of every `u12` over 615,462 hexes is
   0 or 1 (`corpus-check.log`).
5. **Counts** (`415780..41580c`): `water` = number of `d[1..6] == 1`;
   `pair` set when some `k in 2..6` has `d[k] == d[k-1] == centre` for
   centre 1 (`415788..4157a2`) or centre 0 (`4157a7..4157c0`) — the
   `ecx > &d[1]` test excludes `k = 1`; then the 6/1 wrap
   `d[6] == d[1] == centre` only if no pair yet (`4157d0..415807`).
6. **Naval** = class `0xc` or `0xb` (`41581c..415830`). `mod` = `terrModIdx
   != 99999 && g_TerrainMods[terrModIdx].col1 > 0` (`[idx*20 + 0x7d05d4]`,
   `jle` = strictly positive) — **no bounds check** beyond `!= 99999`
   (the seed's own `< 0x48` bound is separate). Port bound: an index
   outside `map.terrainMods` is "no mod" (never reached on the corpus:
   12,074 modded hexes, 0 out of table).
7. **Naval ladder** (`415843..4158c6`): mod → 0; centre 0 && water <= 4 &&
   !pair → 0; centre 1 && water >= 3 → 1; centre 1 && water >= 2 && !pair
   → 1; water >= 4 → 1; else 0.
8. **Land ladder** (`4158c7..415953`): mod → 1; centre 1 && water >= 2 &&
   !pair → 0; centre 0 && water <= 3 → 1; centre 0 && water <= 4 && !pair
   → 1; water <= 2 → 1; else 0.

Literal vectors (land class 4, Flee 3, no mod unless stated): `u12` 0 admit
(pair of zeros), 1111111 refuse, 0101011 admit (water 4, no pair), 0111100
refuse (zero pair d5/d6), 0011110 refuse (wrap-only pair d6/d1), 1101010
refuse (centre 1, water 3, no pair), 1000000 admit (water 0); 1111111 with
TMD col1 +2 admit (mod, Flee 5). Naval class 11, Flee 3: 1111111 admit
(early), 0 refuse (water 0 < 4).

Corpus (`corpus-check.log`): every TERRFX row's Flee parses from header
"Flee" (col 9; 480 data rows, 0 non-numeric); the rows where
`(1<=Move<=19) != (1<=Flee<=19)` number exactly **60**, set-equal to
`terrain-divergences.json`, classes {1,2,4,5,7,8,10}. `3VICKS2` unit 2012
(hex 4411, formation 1): neighbours 4410/4511/4512/4412 all have
`u12 = 0`, `terrModIdx = 99999`, Flee sums 3 (investigation
`scenario.stdout`) → centre 0, water 0, pair → admitted by the full
predicate.

## Stage 14 T1: empty-hex left-click precedence (`004161e0` live branch) — PINNED

Raw `416886..416c07` (decompile `004161e0:216-310`). `00475450` is NOT the
dispatcher: it is drlsupp.c "check leader levels" (trace strings
`004f0330`/`004f0310`): when the selected unit's leader block `+0x78 < 61`
it asks modal `0x67` (Yes replaces the leader) and returns 0 on No. Ported
by #457; see "#457: `00475450`" below.

`kind = FUN_004752d0(currentPlayer, -1, col, row)`: 0 empty, 1 own side,
2 other side. `esi` (passed as `state_ValidateMoveOrder`'s `param_7`, the
"sound/feedback" flag) starts 1 (`416891`) and is **cleared** at `416958`
when the selected unit's `formation (+0xb0) == 1` AND either the hex is an
unspotted kind-2 hex, or it is kind 0/1/spotted-2 with weapon `Indirect?
(+0x90) != 0` (`416903..41693a`; kind 1 skips the clear).

- kind 2 and spotted (`004b79b0`) → `input_HandleAttackClick` directly.
- kind 1 → `FUN_0045cd40` stacking check, `00475450`, `state_ValidateMoveOrder`
  (with `esi`) and the `'M'` command; never reaches an attack
  (`416bac..416bb1`).
- kind 0 (or unspotted 2) → `00475450`; if it returns non-zero,
  `state_ValidateMoveOrder(sel, hex, 0, 0, 0, &out, esi)`; on success the
  move is submitted and the click ends (`416b72 test ebx; jne`). On a
  failed validation **or** a 0 from `00475450`, `LAB_00416b7a` calls
  `input_HandleAttackClick(hex)` only when kind is an unspotted 2, or
  weapon `+0x90 != 0`; otherwise it returns.

`state_ValidateMoveOrder` plays No_sir (`audio_StartSample(4,1)`) on every
failure only when `param_7 != 0`, and the no-path + `Range > 1` +
formation-1 branch shows modal `0x66` instead — both suppressed here for a
deployed indirect unit because `esi == 0`. Consequence: a deployed
(formation 1) indirect battery clicking an empty hex gets a **silent** move
attempt, then the indirect attack path; an undeployed indirect unit gets the
normal No_sir rejection and then `00490430`, which returns code 10
(`formation == 0 && UNITTYPE "Form Change" (+0x4c) != 0`, `00490430:50-53`)
— silent (`00490330` case 10).

### #457: `00475450` (`state_DrlCheckLeaderLevels`) — PINNED (B), PORTED

Bytes `475450..475500`; callers (`--xref`) only `416a3f` (kind 1, after `0045cd40`) and `416aec`
(kind 0, and kind 2 when `004b79b0` reports it unspotted), both with `[0x5e1730]` (the selected
unit) as the one argument read (`475463`; the pushed `[0x5f3164]` is unread).

- `0044aed0(unit)` (`4754a9`) builds the influence block at `0x5028e0`: a 40-dword copy of the
  unit's leader record (`44aefe..44af17`), or of its attached org's commander's (roster `+0xc0 !=
  99999`, `org[+0xc4].+0x68`, `44af19..44af54`). `0044b8b0` reads its `+0x78` (`44b8b5`) and
  writes only `+0x68/+0x6c/+0x70`; the blends write the same three (`0x502948/4c/50`). So `+0x78`
  is that record's health.
- `cmp [eax+0x78], 0x3d; jge` (`4754b1`): health 61 and up returns 1 with no box.
- Under 61: `00483e50(0x67, 3, 4, [0x5e10ac], [0x5e0b64])` (`4754b7..4754cf`): audience 3,
  buttons 4 (Yes/No), title slot `0x17f` (382 "NOTICE"), body slot `0x2d` (`41a78c..41a784`:
  `41cb10(0x2e, 0x2d)`, so id 46 "Sir, you are too wounded to move anywhere…").
- IDYES (`cmp eax,6`, `4754d7`): `00462e60(-1, unit)` (`4754e4`; a valid unit makes `462e62..462e80`
  take the unit's own org, roster `+0x08`) and returns 1. No `+0x90` or `+0x94` write. Otherwise
  it returns 0, and both callers skip `0045bd70` (`416a4b` / `416af8`) to `416b72`/`416b7a`.
- Computer: no AI order path calls it (AI moves submit `'M'` directly); a map click needs a human
  half, where audience 3 always shows. `00477660` would answer 6 (`4776c5`) if it were reached.

Port: `moveLeaderQuestionDue` (`rules/leader_replacement.cpp`, through `unitLeaderRecordIdx`'s
0044aed0 pick) and `BattleScreenInput::moveClick` / `resolveMoveLeaderQuestion` / `submitMoveClick`,
at the original's points: kind 1 after `admitsAt` (`0045cd40`) and before `issueMoveOrder`
(`0045bd70`), kind 0 and an unseen enemy's hex before `issueMoveOrder`. So the question comes before
any `0045bd70` refusal (No_sir, NOTICE 167 / 668, the 0x74 offer), and a No reaches 416b7a's
fall-through (an indirect weapon, or an unseen enemy) directly. The question box is the #48
`kLeaderQuestion` modal with string 46; its title is not drawn. A unit with no resolved leader is
not asked (the original would read whatever record index `-1` gives). An attached org's wounded
commander is asked about; Yes replaces him (DEVIATION #460, below). Undo keeps the replacement: the
original's one snapshot is taken when `0045bd70` submits the `'M'`, after the Yes, so it already
holds the new leader; the port's deeper undo levels (an earlier formation toggle's) carry the unit's
`leaderIdx` forward, as they do its `nameEdit`. An unseen enemy's hex asks too (`416aa5..416aec`):
Yes goes to `0045bd70`, No to 416b7a's attack.

#### Yes replaces the wounded attached commander (#460)

**Original.** Yes calls `00462e60(-1, unit)` (`4754e4`), which takes the unit's own org (roster
`+0x08`, `462e62..462e80`) whatever record the block read. When the wounded leader is the attached
org's commander, the colonel is replaced instead, the commander stays at the same health, and every
later move click asks again. Andy ruled this a bug (#460, option b).

**Port.** `replaceMoveQuestionLeader` (`rules/leader_replacement.cpp`), called from
`resolveMoveLeaderQuestion`:
- No attached org, or one that is the unit's own (MCDL2 and MCDL4H's Campbell's Brigade carries its
  own org): `selectAndReplaceLeader`, the original's `00462e60(-1, unit)`.
- Otherwise the attached org goes through the same tiers as `00462e60(org, -1)`: `fillOrgCommand`
  with `writeF18` false, so `00463600` applies with no unit and never writes f18. No `+0x90` or
  `+0x94` write, as before.
- **The HQ unit follows.** Every roster record (placed or pending) whose own org is the attached
  org and whose leader was the outgoing commander then takes the new commander. Evidence that a
  unit's leader is its own org's commander: 15,943 of 15,943 units in the shipped scenarios
  (`.UDT` f6 = `.ORG` f5 of its f1 org); from battle 2 on `004ad3b0` copies org `+0x64` into the
  unit's leader (pins-reload §6); and `00463600` writes the unit it is given (`46366f`). The corpus
  has one such case: MCDL1's 42nd VA Reg carries Campbell's Brigade, whose own unit (1008) leads
  with the same commander. Without the follow, clicking that unit would ask about the wounded man
  and its Yes would replace the fresh commander. The other 3,148 attached orgs in the corpus have
  no unit of their own, so no unit holds the outgoing commander (corpus survey:
  `re/export/fix460-evidence/hq_corpus.py`). A unit of the attached org whose leader had already
  diverged (an earlier tier-2 refill) keeps him, and a unit of another org never follows.
- **The tier-2 refill keeps the original's unit -1.** 3,094 of 3,151 attached orgs have an empty
  pool (2,269 divisions, 825 brigades), so tier 1 misses and tier 2 runs next: it promotes a
  subordinate commander when one is at health 99 or more. The refill of his org passes unit -1
  (`462ec8`), so that org's unit keeps the promoted man as its leader (for an attached brigade,
  possibly the carrier's own colonel, who is then also the commander it carries). This is the chain's behaviour for every caller and is not
  changed here.
- Undo restores only the moved unit and carries its `leaderIdx` forward; orgs and other units are
  not in the snapshot, so the replacement survives an undo.

Tests: `leader_replacement_test.cpp` and `leader_question_screen_test.cpp`, tag `[fix460]`.
Mutations: `re/export/fix460-evidence/mutate_460.py`.

## Stage 14 T1 fix round: terrain-value decomposition from u2 (Lane D) — PINNED; PORTED (T2B `eed7722`)

Added to Stage 14 by Andy on 2026-09-30 (plan Task 2B, spec "Lane D").
Evidence: `/private/tmp/cwg2-stage14-t1-evidence/laned-impact.log`
(`tools/laned.py`), `u2-vs-mask.log`, `raw-pins.txt`.

**Original rule.** `state_BuildTerrainEffects` (`00414c40`) passes hex
`+0xc` (raw `414cc6 mov eax,[edx+0xc]`) to `FUN_004147a0`, which returns the
direct TRANSFX id when `0 < 00414700(mask) < 99999` (TRANSFX Index), else
one id per set bit in the fixed probe order 1, 2, 4, …, 0x1000, 0x20000,
0x4000, 0x8000, 0x10000, 0x2000, 0x40000, 0x80000 (`00414700(bit)`); each
id's TERRFX row for (class, formation) is folded by `004149e0` (sums;
Dig In?/Rest all-rows booleans), then the `.TMD` overlay (`00414bc0`). Hex
`+0xc` is `MapHex::u2` (`00413d10` case 2, verbatim `atoi`). The other
original readers of the terrain word read the same `+0xc`: road-following
`00415200` (`param_1[3]`, bits 0x20/0x40 stripped, then 0x100/0x200/0x4000/
0x2 and 0x400/0x800 probes), AI `00437190:10`, `00436c90:15`,
`00437750:27-36`, `00437a70:43`, and LOS `00414750` (combat.md P-9). No
original rule reads the TILEINFO-derived mask.

**Port divergence (pre-T2B state, as found by T1; fixed at `eed7722`).** `terrainEffectSum` (`movement_cost.cpp:34`) and the
`moveCost` road probe (`:173`) read `effectiveTerrFxMask(hex, tileInfo)`;
`ai_planner.cpp:670` (`hexHasNeighborStructure`) and `:776`
(`scoreEngineerHex`) likewise. `battle_hud.cpp:1059` (terrain thumbnail) is a
presentation proxy, not a rule. Every `terrainEffectSum` caller inherits the
key: `moveCost`; `retreatAdmits` (T2); `computeAttackMpCostPreview`,
`firePowerCore` (cover, cavalry), `attackSeverity`, `applyTerrainStatDamage`,
`refreshUnitMorale`, `calcAttackNumber` (`combat.cpp:131,325,514,700,849,
1272,1392`); `statFieldRecovery`, `computeFormationToggleCost`, `applyDigIn`,
`applyRest` (`orders.cpp:214,436,539,573`); `terrainFieldAt`
(`ai_planner.cpp:652`).

**Corpus impact.** 126,505 of 615,462 hexes in 208 of 213 maps (max 1,649
per map, CHAT*), two shapes only: `u2 = 32769` → original ids {Grass 1,
Tree 4} vs port {Tree 4} (126,475 hexes); `u2 = 33281` → {Grass, Major
Road 7, Tree} vs {Major Road, Tree} (30). Both differ only by the Grass bit,
so the bit-test readers (road probe, AI structure tests, HUD) are
behaviour-identical on shipped data; only the summed values change. Per
class/formation deltas (port → original, `u2 = 32769`): e.g. class 1 form 0
Move 3→6, Form 1→4, Flee 2→5, Natural 2→1, O-Defend 0→8, H-Defend −2→12;
class 5 form 1 Move 5→10, Attack 4→14; class 10 form 0 Move 0→5; class 9
form 0 Move 0→99; Morale and the Dig In?/Rest booleans are unchanged (full
table in `laned-impact.log`). Ordinary-movement admission changes only for
class 10 formation 0 (126,465 hexes). Grind scenarios: HARDEE1 1,174,
BULL1 967, 3VICKS2 624 affected hexes. All 96 distinct shipped `u2` values
resolve through `004147a0` (no assert, no zero word).

**Retreat (T2) interaction — proven unaffected.** For every differing hex,
every class/formation pair that resolves, with that hex's own TMD col 1
added: 2,530,100 cases, Flee `[1,19]` outcome identical in all (0
differences). T2 needs no change; it inherits the corrected key.

**Corrected rule.** Rules read `MapHex::u2`; `effectiveTerrFxMask` stays for
the HUD thumbnail only. Data is already loaded (`map.cpp:19`); saves do not
store hexes; rendering uses `tileId`/`list3`. No stop-and-ask condition.

## Stage 14 close-out (T8): retreat admission and Lane D as implemented (2026-10-01)

**Retreat-candidate admission vs movement execution (#37; T2 `3509a5c`,
tests `548406a`, quality fold `343752a`).** `retreatAdmits`
(`movement.h` ~:273, `movement_cost.cpp` ~:153) ports `00415680` as the
live retreat search calls it with flag 1. It sums Flee
(`TerrFxRow::flee`, TERRFX col 9) through `terrainEffectSum`, adds `.TMD`
col 1 when `0 <= terrModIdx < 0x48`, and admits only `1 <= Flee <= 19`.
Move is never read. It then applies the early naval admit (class 11 on
`u12 == 1111111`), the coast-code count/pair logic and the naval or land
ladders exactly as pinned above. It reuses `resolveUnitClass` (S10-2) and
`isNavalClass`. `findRetreatHex` (`combat.cpp` ~:1865) uses it **only for
candidate admission**. Search order, rings, occupancy and stacking gates,
and the fallback are unchanged. Movement execution is untouched: ordinary
`moveCost`, `legalMoves`, ZOC, approach planning, and the retreating
unit's actual relocation. The original's separate Flee road, Contig and
slope execution path (`00414e30`/`0045c1e0` with useFlee) has no port
counterpart, and the port still moves a retreating unit directly. Port
bounds: a `terrModIdx` outside `map.terrainMods` means no mod; an
unresolved Flee triple is refused (`00414c40` asserts).

Plan deviation, settled by a coordinator ruling and recorded in the plan
close-out: the plan's T2 literal expected the naval class 11 to be
REFUSED on `u12 = 1111111` with a TMD col 1 mod. The raw bytes
`415712 cmp [UNITTYPE+0x2c], 0xb` … `41573d mov eax,1; ret` admit class
0xb on all-water **before** the mod read. The test therefore asserts that
class-11 early admit, and it uses class 12 to exercise "mod → refuse" on
the naval ladder.

Not ported at Stage 14 (Lane A boundary; follow-up issue drafted at T8): the
original search `0048a490` is a **five-direction recursive search with budget
10**. It uses its own direction permutation table, and its fallback recursion
goes only through a hex holding **exactly one** friendly occupant. The original
rout wrappers also collapse formation before calling the resolver. **Ported in
Stage 15 T6** (#38), replacing the Stage 14 away-sorted BFS; see "Stage 15
close-out (T10)" below. The `00415680` coast guard on ordinary movement (flag
0) is ported since Stage 51 (#258).

**Lane D (T2B `eed7722`, review fold `50c8e0c`; added by Andy
2026-09-30).** Every rule now reads the hex terrain word `MapHex::u2`.
`terrainEffectSum` decomposes `terrFxIdsForMask(u2, transFx)`
(`movement_cost.cpp:43`). The `moveCost` road probe reads `u2` (`:224`).
`hexHasNeighborStructure` (`ai_planner.cpp:672`) and `scoreEngineerHex`
(`:757`) do too. `effectiveTerrFxMask` remains only as the HUD
terrain-thumbnail proxy (`battle_hud.cpp:1059`). Every tree hex
(`u2 = 32769`/`33281`) gets back its Grass row, e.g. class 1 formation 0
Move 3→6. Grinds diverge from the Stage 14 baseline because of it (plan
close-out table). Retreat admission is unchanged on shipped data (2,530,100
cases). `TileInfoTable` is now unread by the rules but stays in the
`terrainEffectSum`/`moveCost`/`retreatAdmits`/`AiMapContext` signatures:
`(void)tileInfo;`, with a ledger WATCH row to sweep it at the next
signature touch.

**Empty-hex click precedence (T7).** This is implemented as pinned in
"Stage 14 T1: empty-hex left-click precedence". `00475450`'s
leader-level question is ported since #457 (the section above).

## Stage 15 T1: refusal code → feedback map (`00490330`) — PINNED (2026-11-18)

Evidence and tags as in combat.md "Stage 15 T1 pins" (**B** bytes, **D**
decomp only). Producers are the two ladders (combat.md Q1, Q13); the
presenter is `00490330(code)` (`gate-raw-490330*.txt`, B), called only from
`00416c10` at `416d3c` (ranged) and `416ff3` (melee).

`00490330`: `dec eax; cmp eax,0xc; ja default` (`490334..490338`), so 0, −1
and anything above 13 take the default arm. Default (`490341..49035a`, B):
`if (!ai_IsAutoPlayEnabled()) audio_PlaySfx(4, 1)` — No_sir, skipped during
an AI half. Message arms (B): `004b55a0(1, g_ResourceStringCache[slot])`,
no autoplay test of their own.

| Code | Produced by | Arm | Human half | AI half |
|---|---|---|---|---|
| 0xd | both ladders, night (Q11) | string 187 "…No army can fight by night." (`5e0d9c`) | message | silent (below) |
| 10 | ranged: limbered with Form Change; or the indirect `0x77` modal declined | bare `ret` (`4903f3`) | nothing | nothing |
| 1 | ranged: MP; melee: no path, or `00491760` | string 40 | message | silent |
| 0xb | ranged: distance > Range | default | No_sir | nothing |
| 3 | both: supply ≤ 0 | string 42 | message | silent |
| 2 | both: worthiness `00464e50`; melee also `004651c0` | string 41 | message | silent |
| 0xc | ranged: Line of Fire (`DAT_005f3df9`) and `00433350` fails, direct weapon | default | No_sir | nothing |
| 5 | melee: Charge, after `00464a70`'s own modal (pool short, or confirm declined) | default | No_sir **after** that modal | nothing |
| 7 | melee: Charge readiness / ladder exhausted / zero cost | string 39 | message | silent |
| 6 | melee: supply − Charge ≤ 0 | string 44 | message | silent |
| −1 | melee: mode-1 probe (combat.md Q4), after WARNING `0x65` (string 10) was not answered Yes | default | No_sir | `0x65` auto-answered No, then nothing |
| 4, 8, 9 | **no producer** (combat.md Q1) | strings 43, 38, 45 | — | — |
| 11, 12 | no producer | default | — | — |

**Success-path notices (Stage 16 T1 pins, 2026-11-20; combat.md Q2).** On code 0 both ladders
call `00463840(occ, DAT_004f9ed4, target, 0, attacker)` for each target occupant in stack order
(ranged pushes `4907e7..490816`; on the ranged path the writer of the attack-from hex `DAT_004f9ed4`
was not checked), stop at the first non-zero result, and show `00483e50(0x66, 3, 0, title, body)`:

| Ladder | Call | `00463840` = 1 (rear) | `00463840` = 2 (surprise) |
|---|---|---|---|
| ranged `00490430` (`490796` code 0, hostile target `4907cc`) | `490817` | title 382 "NOTICE", body **20** "The attack is coming from behind…" | title 385 "SURPRISE ATTACK !!!", body **21** "We have caught 'em with their britches down boys, have at 'em!" (always) |
| melee `00491260` | `4915be` | NOTICE / **20** | SURPRISE / **48** "We have caught them limbered up!…" when that occupant's weapon Range > 1 (`491644`), else **21** |

Slots → ids: 0x13 ← 20, 0x14 ← 21, 0x2f ← 48, 0x17f ← 382, 0x182 ← 385 (`0041a570`, `41a654`,
`41a660`, `41a7a4`, `41bd61`, `41bd97`). The melee ladder then starts a separate scan from occupant zero
on code 0 (`491670..4916ce`). The first supply ≤ 0 selects the body by that occupant's
weapon Range (`49170c`). Range > 1 gets string 49 (`491716..491729`), otherwise string 26
(`49173b..491753`). Both use title 382 and audience 3. The port queues these notices in order
for the human attacker before the approach or attack. An AI attacker sees neither (#68).

**Correction to §1b (line ~606).** Code 5 is not silent: it maps to the
default arm (`490404` → `490341`), so the human hears No_sir after
`00464a70`'s own modal.

**Message arms during an AI half (Q12; D).** `004b55a0` →
`00483e50(0x66, audience 0, 0, "", text)`. In `00483e50`, when
`FUN_00486e00()` is true (`g_GameType` ∈ {0, 1, 2, 10, 11, 12}, the AI game
types) and the game is not networked (`DAT_005e069c == 0`), audience 0 during
an AI half (`ai_IsAutoPlayEnabled()`, i.e. `g_AiAutoPlay`, ai.md "Seat
encoding") sets "AI answers" and no window: `00477660(0x66)` returns 1 and
nothing is shown. During a human half, or in hotseat (`g_GameType` 3), the
window is shown. So **an AI-issued attack that is refused shows nothing and
plays nothing**, whatever the code; the `0x65` WARNING is answered 7 (No)
(`00477660`, D) and therefore always refuses. Under computer-vs-computer
every half is an AI half. `00483e50`'s branch tangle was read in the
decompiler only; the default arm's autoplay test and the jump table are B.

**Port mapping (Stage 15 close-out; the T1-time `rejectHint` funnel is
replaced).** A rejected attack carries `AttackRefusal` (`rules/movement.h`).
One table, `attackRefusalFeedback` (`rules/presentation.h`), mirrors this
map; `BattleScreenInput::presentRefusalCue` plays the sound half and
`BattleScreen::presentAttackResult` opens the modal half. No attack refusal
writes the hint strip. AI-issued refusals present nothing. The `0x65`
WARNING is a port modal (`ModalKind::kFlankWarning`); the AI answers No.

## Stage 15 close-out (T10): retreat search, relocation and refusal feedback as implemented

Everything below is in `engine/src/rules/retreat.cpp` (declarations in `combat.h`) unless
named otherwise. Facts and raw windows: `combat.md` "Stage 15 T1 pins" Q4, Q5, Q6, Q8, Q13
and the close-out section at the end of `combat.md`.

- **Admission (`004dca30` flag 1).** `admitsOnOriginalMap` applies `00475620` (col and row
  ≥ 0, col ≤ xsize−2, row ≤ ysize−2, row ≥ 1 on odd columns) and then the Stage 14
  `retreatAdmits` test. Every retreat and flank probe goes through it.
- **Search (`0048a490` mode 0, as `00498be0` calls it through `0048ab80`).**
  `findRetreatHex`: d = `00434230(origin, away)` (`retreatFacingDirection`: the hex direction
  when adjacent, else the first `004337d0` line entry that neighbours the origin, 0 when
  origin == away). Probes d+3, d+2, d+4, d+1, d+5 (never d), skipping off-map hexes and the
  excluded hex; the first admitted hex wins. Failed probes holding exactly one same-side unit
  are fallback roots, searched depth-first with away = the current origin and budget − 1 (10
  at the root, −1 below 0). No visited set; a loop back to the unit's own hex returns it and
  counts as trapped. The port adds an on-map test on roots (the original has none) and an
  exact per-call memo keyed on (origin, away, budget).
- **Defender (`00498be0`).** `resolveMoraleOutcome` collapses a rout first (formation 0,
  `outcomeCode` 2 — the wrappers' stores at `48b50e`, `48ce9d`, `48e4a7`, `48f369`), then
  searches. Found (audit fix `c72f40c`, gated on the wrapper flag `[0x4ee828] == 1`, `498eb3`):
  supply −2 floored at 0; the `004671a0` (stat8) then `00467340` (stat7) terrain rolls on the
  left hex's Defend columns (`3a9056e`; difficulty and time-of-day boost threaded from
  `resolveAttack` as `RetreatRollInputs`, `StatRollInputs` since Stage 16 T2b); the `00467860` stat9 refresh at the hex being left;
  `0044d710`'s dug-in clear and formation 0 for classes 2/4/7/8; then the move. Not ported: the
  difficulty-2 +15 term of the rolls (S15-B16) and `00494750`/`00403650` (S15-B4). Trapped:
  `outcomeCode` 5 (`498e1f`), the unit is removed, string 31 (adjacent attacker) or 33
  (ranged); it stays on the leader chain until the attack ends (`removalsPendingThisAttack`).
- **Attacker (`00498990`, `0048e740` only).** `relocateBrokenAttacker`: formation 0 and code 2
  on a rout (`48f450`, `48f46c`); then `chooseAttackerRelocation` — step 1 the attacker's own
  hex, step 2 the first neighbour d = 0..5 that is adjacent to the defender and admitted,
  step 3 the mode-0 search from the attacker's hex away from the defender (code 2). 00498990
  never removes the attacker; a routed attacker's `00497760` (`498bc6`) then flees or
  early-deletes it. A withdrawal (`498b21`, slot outcome 1) shows string 29 and loses
  min(2, supply). The flat attack cost −1 is charged before the relocation.
- **The rout flight (`00497760`, Stage 44).** `executeRoutFlight` (`rules/rout_flight.cpp`) runs
  after every rout's `00498be0`/`00498990` inside an attack, and for each failed rally in the
  half-start sweep (`00497f60` `497fb9`). Three exits: the early delete at the flee target
  (notice 255, `497829`'s capture; inside an attack the roster removal waits for the tail,
  DEVIATION #224), the no-path removal (half start only: notice 167, supply and half-men
  capture, DEVIATION #226) and the flight (MP × 0.6667 toward the flee target, `497d71`'s facing
  clear, the supply to the enemy inside an attack, notice 257). The sweep counts both removals
  as destroyed and skips the next record (#84). See pins-rout-body.md and deviations rows 24-26.
- **Flank probe (`0048a490` mode 1, melee rung 9).** `flankFallbackExists` admits the target
  hex itself first (`48a5cf`), then the d+1 and d+5 neighbours of the attack-from hex, through
  the same admission. Rung 9 runs when no strict-stacking approach reaches the target
  (WATCH S15-A1 for the port's approach choice).
- **Refusal feedback in the shell.** The `00490330` map above is one table
  (`attackRefusalFeedback`); see "Port mapping" in the Stage 15 T1 section.
- **Bounds (ledger).** S15-B1 (step 3 finds nothing: the original asserts and moves to −1, the
  port keeps the hex), S15-B2 (no line entry neighbours the origin: d = 0), S15-B3 (collapse
  before the port's return fire; a trapped defender does not fire back), S15-B4 (`00403650`
  and `00494750` not ported, attacker and defender side), S15-B5 (half-start stand-in, which
  never ends own-hex trapped), S15-B14 (flat −1 after the port's morale checks), S15-B16
  (the rolls' difficulty-2 +15 term and draw position), S15-B17 (the on-map test on fallback roots is a port addition).
- **Unported (new-issue drafts):** `00497760` after every rout, the melee attacker sites, the
  exchange-2 sites, `0048dee0`'s unconditional `00498990(0)` at `48e54c`, the rout stores of
  stat7 ← 1 (`48f195`, `48f2be`), and movement onto hexes `00475620` rejects.

## Stage 19 (#62 #63 #49)

- **#62, `state_ResetUnitsForNewTurn` (`004c0970`).** No side test: every roster unit gets
  `+0xf0 &= 0xffffd75e` (fired among the bits), `+0xa0` ← UNITTYPE `+0x30` MP (no arrival or men
  condition), `+0xcc` ← 0, `+0xa4..+0xa9` ← 0. `resetUnitsForNewTurn` now resets fired and MP for
  both sides; `movedThisHalf` (port bookkeeping) stays starting-side. Readers of the other side's
  MP/fired: none in the rules (eligibility reads the attacker; the auto-rest sweep runs for the
  ending side before the flip; the outline renderer filters on the current side). Only the HUD's MP
  figure for a selected enemy changes.
- **#63, ownership on placements.** Two routes:
  - `00497550` → `00412950` (capture, Charge re-place, `00498990` relocation): `412b1d` stores each
    occupant's `+0xb4` in cell `+0x3c`, no VP (Stage 16 B10 (1)). `placeUnitInRosterOrder` does it.
  - Reinforcement arrival, `004c0320`: zeroes `+0x98`, then calls `00412950` on the arrival cell
    directly (found by the lane review). `arriveReinforcements` now ends in `placeUnitInRosterOrder`.
  - Retreat, `0044d710` → `0045c1e0(unit, dest, 0, 1, 1)` (`44d78b`): each step writes `+0x3c`
    (`45c7b1`/`45c951`) after an `'N'` no-op sync (`input_BuildNoopSyncCommand` `0044c790`) when the
    owner changes on a cell with `+0x40` non-zero, which awards nothing. The VP capture `'E'`
    (`0044c260` at `45caf3`) runs only at the final hex, when cell `+0x40[side]` ≠ 0, cell
    `+0x98[side]` ≠ 0, unit `+0xac` = 0, and modal `0x76` returns 6; the modal is asked only when
    `fleeing_unit` = 0, else the result stays 7. A retreat passes 1: owner only. The port walks the
    flee flood's path and writes the owner on every stepped hex (Stage 51, #266: see "Stage 51:
    00414e30's legality and the retreat's flee walk" below).
- **#49, `0045e900` and `00475620`.** Both endpoints are tested first (`45e90e`, `45e928`; 99999 on
  failure). `evaluateMoveStep` applies `originalHexOnMap` to both, so legal moves, paths, the
  approach flood, the executor and the HUD's reachable shading all refuse them.
- **Grind attribution** (`origin/main` vs each commit; HARDEE1 and BULL1 grinds, AI seats on
  3VICKS2, BULL1, 2VICKS5, MALVER2, WASH2): #62 changes only the HUD MP digits in the 2VICKS5 and BULL1
  screenshots. #63 changes nothing (arrival included). #49: 2VICKS5 t1h1 Lindsey's Bde moves 4623→4524 (mp 9) instead
  of 4623→4622 (last row); the reachable shading on the last column goes in the WASH2 and 2VICKS5
  screenshots.
- **Issue drafts (not filed):**
  1. The port's move executor awards list8 VP on every ownership flip along the path; the original's
     `'E'` award is final-hex only, behind the `+0x40`/`+0x98`/`+0xac` gates and modal `0x76`.
  2. `00412950` also runs at scenario load (battlefield.md "baseTileRowIdx"); whether it seeds
     occupied cells' owner byte at load (over `.MHX` field 7) is unchecked. The port has no load-time
     ownership. (Pinned in Stage 26: it does; #77.)
  3. `reinforcementHexHasRoom` lacks `004dca30`'s `00475620` entry test (`4dca49`) and the `00474650`
     neighbour fallback of `004c0320`; with #49, a reinforcement stored on an off-map edge hex would
     arrive and never move. Stage 15's edge probe found none in HARDEE1, BULL1, 2VICKS5, MALVER2; the
     rest of the corpus is unchecked.
  4. `00412950` is also called from `00417610` and `004161e0` (deployment?); not chased. (Stage 26: both editor only; #79.)
- **Review.** One reviewer for the stage (lane review and audit): (a)–(d) above confirmed from bytes;
  the arrival site and two vacuous #49 tests fixed in the branch.

## Stage 20 (#65 #78)

- **#65, routed settle `00466e40` / `00466ff0`.** Sole caller `00497f60` (callgraph), the port's
  `sweepRoutedUnitsForRally`. `00466e40` reads TERRFX effect `+0x50` and adds to `+0x78` (stat8,
  `466fcf`); `00466ff0` reads `+0x4c` and adds to `+0x74` (stat7, `46717f`). Both: N = |amount|,
  plus `00466610` when N > 0 (`466efa..466f03`); d = (leader `+0x70` − 30.0 [`4ea388`]) × 0.025
  [`4ea390`] (`466f10..466f19`), the 0044aed0 `+0x70` slot (`kBreakpoint`, clamped [1,99]); m = 2.0
  (prologue `466e43`/`466e4b`), 2.5 when difficulty byte `[0x5f3df8]` = 0 (`466f2d`), else 3.0 when
  `0044acf0(unit)` is a unit within 3 hexes (`00434080` ≤ 3) in formation 1 (`466f96`). N' =
  `00475250`(N·d·m) for `00466e40` (`466fa5..466fad`), N·m·d for `00466ff0` (`467155..46715d`); then
  `00466b80(unit, N', 1)` (N' ≤ 0 draws nothing) and `00466640`. So a leader `+0x70` ≤ 30 (or no
  leader: the slot reads 1) gives no settle recovery at all. Port bound: the 3.0 arm needs
  `0044acf0` (org-chart lookup: org `+0x94` or `+0x9c` by `[0x4ec18c]`, then `+0xd0`), unported, the
  same predicate as #56's +15; the port used 2.0 there until Stage 23 (#56, below).
- **#78, `state_ArriveReinforcements` `004c0320`.** Callers `004c0070` (ending side, before the
  flip) and `004c02d0` (new side), as ported. Due: side matches, `+0x98` ≤ turn and `+0x98` ≠ 0 (the
  port tested `== turn`, so a deferred unit never arrived later). Per due unit, in roster order:
  formation `+0xb0` is saved and zeroed around the tests and restored after; `004dca30(col, row,
  unit, 0)` = `00475620` on-map, occupancy (`state_CountHexUnitMatches` counts on-board units only:
  2 refuses; 1 needs the same side and a stack pair), then `00415680` flag 0: Move (effect `+0x10`)
  in [1,19] and the coast/naval tail (flag 1, retreat, reads Flee `+0x1c` instead). On refusal,
  `00474650(col, row, k)` for k = 0..5; the first neighbour that admits replaces `+0x90`/`+0x94`/
  `+0x8c`. If none admits, `+0x98` is kept and the unit retries at the next pass. Admitted:
  `+0x98` ← 0, `00412950` on the cell. Each arrival is on the board before the next unit is tested.
- **Corpus scan** (213 scenarios, 2611 pending units): none stored off the original map, none on a
  hex whose formation-0 Move is outside [1,19]. 439 share their stored hex with an earlier same-side,
  same-turn reinforcement or an on-board unit; 30 of them are at least the third, so they were never
  placed before this stage.

## Stage 21 — #80 the routed rally sweep runs before the new side's arrivals (2026-11-22)

- `004bf710` after the flip and turn++ (`0x3a0`/`0x3a1` block): `4bfecf cmp [0x4ed160],0; jne 4bfee6`,
  `4bfed8 push [0x5f3164]; 4bfede call 00497f60` (the routed rally/settle sweep), then
  `4bfee6..4bfeee push 0; push [0x5f3164]; call 004c02d0` (arrivals `004c0320`, then
  `state_ResetUnitsForNewTurn` `004c0970`, then `0044abe0`; its own `DAT_004ed160 == 0` gate). The block
  sits inside `if (state_CheckBattleEnd() == 0)`. The code between the flip and `4bfecf` is UI, phase,
  date and the day-phase cue; it does not change the board.
- `DAT_004ed160` is set to 1 around the turn-advance re-runs at scenario and save load (`00405080`,
  `0040bfa0`, `004057a0`, reset to 0 after), and by unit delete `0046c670` at `46c810` (`004c08b0(side, 1)`
  returns 1 = no unit of that side left, and `[0x4ec248] == 0`), which then calls `004bf710(0)` and never
  clears it. `00497f60` reaches `0046c670` at `497fd5`, so a sweep surrender that empties the new side
  re-enters the advance and skips `004c02d0`. Not modelled (#83; ported in Stage 23). The same loop does `inc ebx` (`497fe3`)
  after the delete with no compensation for the roster shift, so it skips the next unit (#84).
- Port: `TurnController::endHalf` takes a `beforeNewSideStart` hook called between the turn++ and the
  arrivals; `BattleScreen::finishEndTurn` passes `sweepRoutedUnitsForRally` with its roll inputs read inside
  the hook (after turn++). Consequences: a forced retreat now competes for a due reinforcement's stored hex
  before the arrival does (and can free it), and the reset that follows refills the mp of every unit, so
  the 'Y' handler's mp zero on a sweep rally is unobservable.

## Stage 22 — #84 the rally sweep skips the record after a deleted unit (2026-11-23)

- `00497f60` (`497f60..497ff0`): `ebx` = roster index, `esi` = record offset, bound `[0x7d0bd8]`
  (`g_NumUnits`) re-read each pass (`497fe4`). Per record: `+0xb4 == side` and `+0xac == 2`, then
  `00466e40`, `00466ff0`, `00463b40(ebx, 1)`; on 0, `00497760(ebx, 0)`; on 0 and `+0x8c == -1`,
  `497fd5 call 0046c670(ebx)`. Every path ends at `497fdd add esi, 0xf8; 497fe3 inc ebx`.
- `00497760` deletes the unit itself on one path: `497eb0` non-zero (`4977c3`) → `4974c0`, `+0xac = 5`
  (`49781b`), `497832 call 0046c670(edi)`, return -1 (`497855`), so the sweep does not delete again. On the
  trapped path it stores `+0xac = 5` after `4974c0` (`497c7a`) and returns 0 (`497c85`), and the sweep
  deletes. Either way one record is deleted per iteration.
- `0046c670` shifts every later record down one slot. So after a delete the record that followed the
  deleted one sits at `ebx` and is never visited: no settle, no rally roll, none of its draws. Two deletes
  in a row each skip their own next record.
- Port: `sweepRoutedUnitsForRally` walks `state.units` by `rosterIndex` (arrivals are appended out of
  roster order) and, when the forced retreat destroys the unit (`kOutcomeRemoved`), skips the next roster
  record. That is the next roster index not already `kOutcomeRemoved`; a pending reinforcement, an
  off-board unit or an other-side unit counts as a record, takes the skip, and is not swept anyway.
  PORT BOUND: only outcome 5 is read as deleted from the roster; a unit at men 0 by casualties alone is
  taken to stay. The `497eb0` path of `00497760` is unported (#45), so the port deletes only through the
  trapped path.
- Not ported (#83, parked): the `0046c670` tail. `46c7e4..46c7fb` reads `+0xb4` of record `param_1` after
  the shift (the next record's side; the deleted unit's own stale record only when it was last, since the
  compaction never writes the last slot). When `004c08b0(thatSide, 1)` finds no unit of that side with
  `+0xac != 3`, `46c810` sets `[0x4ed160] = 1` and calls `004bf710(0)`. That nested advance flips the phase
  again (`4bf803`). From `0x3a1` it runs `4c0750` with the new side as current, which ends the battle on
  own-side elimination (`4c0800`). From `0x3a0` it hands the half to the other side (`4bf869` tests that
  side and finds units), and the flag stays 1 until a load (`405744`, `405bd8`, `40c5b9` are the only
  clears). While it is 1, `004bf710` skips `004c0070`, `0045a8a0`, the sweep and `004c02d0`'s arrivals and
  resets (`4c02d0`).

## Stage 23 — #83 sweep delete ends the battle (2026-11-23)

- Ruling (c), Andy: a rally-sweep delete that leaves the swept side with no living unit ends the
  battle at once. `sweepRoutedUnitsForRally` sets `RoutedRallyResult::sideEliminated`; the
  `beforeNewSideStart` hook returns it; `endHalf` skips `004c02d0` (arrivals, resets) and reports
  `kOwnEliminated` for the new side, the other side winning (the `0x3a1` arm: `4c0750` with the new
  side current, `4c0800`); `finishEndTurn` opens the endgame report before the combat-log line, cue
  and modals. Only a sweep delete triggers it, not a bare emptiness check in `endHalf`.
- DEVIATION (original bug, not ported): from `0x3a0` (the new side is the first player) the nested
  `004bf710(0)` at `46c810` flips again (`4bf803`), hands the half to the other side (`4bf869` finds
  units) and leaves `[0x4ed160]` at 1 until a load. The port ends the battle in both phase cases.
  In that case the turn has already advanced, so the report and its early-finish gate read the new
  turn (never past the total: `checkBattleEnd`'s turn-limit test runs first).
- DEVIATION (same bug): `46c7e4..46c7fb` reads `+0xb4` of the record after the deleted one (post
  compaction), so an emptied side whose next record is the other side's goes undetected. The port
  tests the deleted unit's own side.
- `[0x4ec248]` (the `46c810` conjunct) is `g_EditorMode` (state.md, tentative name), 0 in battle.
- Audit: the record now at the deleted slot counts toward its own side, so `46c7fb` can only return 1
  when the deleted unit was the roster's last record (the stale copy) and its side is empty; the
  Stage 22 wording ("the record after must belong to an emptied side") describes a case that cannot
  happen. In practice the original almost never detects the elimination.
- DEVIATION (#91, ruled 2026-11-24; was a port bound): the living test is `sideHasLivingUnits` (men > 0). `004c08b0` tests `+0xac != 3`,
  and nothing live stores 3 (only `49710d` in `00497040`, reached from undispatched `00492130` cases),
  so the original asks "any record of the side left". A side whose only remaining units are
  casualties-only men-0 units ends here and continues there. Pre-existing (`checkBattleEnd` too).
- Out of scope: `0046c670`'s tail also fires on combat deletes (a mid-half battle end). That belongs
  to #55.
- Mutation check: `re/export/stage23-evidence/mutate_83.py` (8 mutants, all killed).


## Stage 23 — #56 pins: 0044acf0 and the +15 / ×3.0 terms (2026-11-23)

Bytes via `re/export/stage15-evidence/disasm.py`. `0044acf0` re-read (`44acf0..44ad72`): agrees with the
#56 pin (org index at record `+0x08`; dword `[0x4ec18c] == 2` → `+0x94`, else `+0x9c`; valid and `!= org`
→ `org[anc].+0xd0`, else 99999). No org-table dump exists (`re/dumps/` holds BULL1 roster dumps only,
every unit arrived and on-board), so nothing below is settled by data beyond the corpus counts.

- **Unresolved ancestor → index 0.** `00406580` writes the raw ids only (+0x90/+0x98/+0xa0, cases 15-17).
  Each reader caller allocates zeroed first (`004df330` = `HeapAlloc(…, HEAP_ZERO_MEMORY)`; `4052f2..405339`,
  `405ce6..405d0e`, `40c250..40c27c`). `00408b70` resets only org `+0xd0` (`408bb0..408bc5`) and stores
  +0x94/+0x9c/+0xa4 only under `cmp; jne` (`408ddb..408e03`). So no match leaves **0**, kept across
  re-resolves (`0046c670`; orgs are not compacted): `0044acf0` returns `org[0].+0xd0`, or 99999 if the
  unit's own org is index 0. Corpus at each scenario's own `level=` (146 at 2, 67 at 3): never reached.
- **Corpus result at load.** Level 2: 9,189 units get a partner; 693 get 99999 because their org is the
  corps; 2,068 get 99999 because no unit names the corps org. Level 3: 2,597 / 152 / 1,244. The partner is
  always the f1 (HQ) unit, never an f22 attachment, and 1,401 partners are not-yet-arrived reinforcements.
- **`00434080(a, b)`**: `00475530` split (truncating `/100`, `%100`); `00434190` y = row + `(W-col)/2`
  (`(W-col-1)/2` for odd width `[0x518630]`); `00434150` gives `|dx+dy|` for same-sign deltas, else
  `max(|dx|,|dy|)`. Symmetric, and equal to the port's `hexDistance` (`rules/movement.h`) for
  `0 <= col < W` (audit fuzz: they differ at `col == W` for odd W, off the map). **Hex −1 is not special-cased**: it is (col 0, row −1) and gives a finite distance,
  ≤ 3 only near the (0,0) corner. Hex 99999 is never within 3. Neither site gates on arrival.
- **Where +0x8c is −1.** `004974c0` sets it (and +0x90/+0x94 to −1). Its call sites are `48b4b2 48c0c0`
  (`0048aba0`), `48ce46 48da60` (`0048c510`), `48e454` (`0048dee0`), `497802 497c6d` (`00497760`) and `498e0b`
  (`00498be0`, the trapped removal = port `retreat.cpp` `evictUnit`). Which unit the wrapper sites clear
  (they push `[0x519e38]`) is not read, so whether the port's casualties-only eviction (`combat.cpp`
  men 0) maps to −1 is OPEN. The port's `evictUnit` keeps the last `hexId`.
- **Not-yet-arrived units.** `00405ff0` stores `.UDT` col 12 raw at `+0x8c` (udt.md); `004c0320` places from
  the decoded `+0x90/+0x94`. So a pending partner is measured from its entry hex, with its `.UDT` col-18
  formation. Port: `pendingReinforcements[].hexId` / `.formation`.
- **Formation = record `+0xb0`** of the partner (`466c4e`, `466f84`, `467134`: `cmp [..+0xb0],1`, stride
  0xf8). Port `BattleUnit::formation` (1 = line for infantry, mounted for cavalry).
- **`00466b80` +15** (`466bf6..466c58`): difficulty 2, flag ≠ 0, partner in `[0, 99999)`,
  `00434080(partner.+0x8c, unit.+0x8c)` ≤ 3 (`cmp eax,3; jg`), partner `+0xb0 == 1`. `00466cf0` has the same
  gate (`466d6e`), but both its callers pass 0.
- **Flags at each call** (the `push` just before it):

  | caller | site | roller, flag | port |
  |---|---|---|---|
  | `00466730` / `00466870` terrain | `46683c` / `46696e` | b80, 0 | `applyTerrainStatDamage` |
  | `004674e0` / `00467640` hot lead | `4675ee` / `46774e` | b80, 0 | `applyHotLeadStatDamage` |
  | `004669a0` / `00466a80` rest, dig-in | `466a5e` / `466b5c` | b80, **1** | `statFieldRecovery` |
  | `00466e40` / `00466ff0` settle | `466fc0` / `467170` | b80, **1** | `statFieldRecovery` (settle) |
  | `004671a0` / `00467340` kind 5 | `4672bc` / `46745c` | b80, **1** | `rollFoundBranchStats` |
  | `004671a0` kind ≠ 5 | `4672dd` | cf0, 0 | `rollRoutHealth` |

  Kind 5 is passed only by `00498be0` (`498f69`; `00467340`'s only caller is `498f79`). The wrapper calls
  `48b36f 48bf58 48ccf4 48d90f 48e3fa 48f1b2 48f2df` all pass kind 6. Kind 5 is a damage roll that is
  subtracted, so there the +15 makes the damage larger. The port's `StatDamageMode` is the flag.
- **Settle ×3.0** (`466f05..466f96`, `4670b5..467146`): m = 2.0 (`466e4b`, `466ffb`); difficulty 0 → 2.5;
  otherwise m = 3.0 under the same partner, distance and formation test as `00466b80` (same argument
  order). It runs just before the settle's own `00466b80(unit, N', 1)`, so at difficulty 2 one test gives
  both the ×3.0 and the +15.
- **Port pieces.** `level=` is `Scenario::level` and is not carried into the rules (see #42's Corps-level
  convention). `Roster::orgIndexById` is first-wins, but no corpus `.ORG` repeats an id. Finding the
  partner means taking the highest `rosterIndex` that is not `removedFromRoster`, with f1 or f22 equal to
  the ancestor org. The original's search also covers load-dropped units (only in `ScenarioSet::roster`);
  the port searches `units` and `pendingReinforcements`. `orgHasUnit` (`rules/leader_replacement.cpp`) is
  the sibling walk. Deletes keep roster order.
- **Ported** (#56): `commandingHqUnit` / `commandingHqNearInLine` (`rules/org_chart.cpp` since Stage 24), the
  level as `BattleState::scenarioLevel` (not saved; `restoreBattle` takes the scenario's). The test feeds
  the `00466b80` flag-1 callers (`statFieldRecovery` rest, dig-in, settle; `rollFoundBranchStats`) and the
  settle ×3.0 (`settleScaledN`). Mutation check: `re/export/stage23-evidence/mutate_56.py`.
- **Port bounds.**
  - Load-dropped units (off-board, not pending) are not searched, so a partner the original finds among
    them is none here. The corpus has none (0 dropped): the port's counts at load equal the pin above
    exactly, 1,401 pending partners included (`corpus_battle_test.cpp`, "#56 corpus").
  - A casualties-only men-0 unit keeps its last `hexId` in the port (`evictUnit`), and in the original it
    keeps its `+0x8c` (Stage 24 below: no wrapper `004974c0` site clears it), so both measure it there.
  - A partner trapped earlier in the same attack: measured from hex −1 (Stage 24 below).
  - `orgHasUnit` still counts f1 only; folding it onto this walk would change its result (ledger S23-1).


## Stage 24 — #91 trapped partner at hex −1, #64 trapped defender in exchange 2 (2026-11-24)

Bytes via `re/export/stage15-evidence/disasm.py` (needs `/opt/homebrew/bin/python3.14` for capstone).

- **Wrapper `004974c0` sites lift the attacker.** `48b4b2`, `48c0c0` (`0048aba0`), `48ce46`, `48da60`
  (`0048c510`) and `48e454` (`0048dee0`) each push `[0x519e38]` = `g_ComboAttackerUnit` (av.md), on a path
  every outcome reaches (`48b3b9 je 48b49a`; `48b44c jmp 48b49a`). So no live site clears a defender's
  `+0x8c` except `00498be0`'s trapped path (`498e0b`) and `00497760` (`497802`, `497c6d`). The Stage 23
  open item is closed: a casualties-only men-0 defender keeps its hex in the original.
- **Men-0 reach** (audit-checked). `00462a60` subtracts `00475250(00475180 × severity)` from `+0xbc` with no
  floor. `00475180` is men × f(+0x70) × f(+0x74), f(s) = (25 + 0.75s)/100 (`4ea3d0` 100.0, `4ea3d8` 0.25,
  `4ea3e0` 0.01), so each factor is ≤ 1 for s ≤ 99 (`00466640` caps). Every `00462a60` caller takes severity
  from `00462700`, clamped at 0.5 (`462a36`). So men reach 0 only from men 1 at the 0.5 clamp, never below
  (the bump to 1 at `462ab5` needs effective strength > 1). The wrapper bodies (`48aba0..48f754`) hold no
  `+0xbc` displacement, but callees act on men 0 through `00475180`: `00461fd0` returns 0 early (feeds `+0xcc`
  only), and `00463f20` (run when DO 0) divides by `00465420` and `SumTroopsInHex`, both 0 for a lone men-0
  defender, so it can send the unit to `00498be0` (read from the decompilation, not run). So a men-0 unit
  stays in the roster unless that path removes it, and `004c08b0` counts it as living. **The port evicts it at
  0 men** (`combat.cpp` `applyCasualtySeverity`; `occupiesBoard` needs men > 0) and treats it as destroyed
  with no check (`melee_resolution.cpp` `resolveDefenders`, port bound 4). Switching `sideHasLivingUnits`
  alone would leave an off-board unit that keeps its side alive and cannot be attacked, so the living test
  is unchanged. **Ruling (Andy, 2026-11-24, option (b)):** this is an original defect. A 0-man unit is
  destroyed; the port's eviction and `men > 0` living test are the intended behaviour. Recorded as a
  deviation (`turn.cpp` `sideHasLivingUnits`); no code change.
- **Ported (#91 partner half).** `BattleState::recordHexId` gives −1 for a unit in
  `removalsPendingThisAttack` (trapped, not yet deleted by the tail), else `hexId`.
  `commandingHqNearInLine` measures both units from it. `hexDistance(−1, h)` equals the pinned `00434080`
  for every on-map `h` at even and odd widths (`org_chart_test.cpp`, "#91"): within 3 only for
  `h` ∈ {0, 1, 2, 100, 101, 102, 200, 201, 300, 301}.
- **DEVIATION (#64, original defect, not ported).** The trapped path keeps `+0xbc` and sets no out flag
  (`498e3b` writes slot 5, not `0x519e80`). In a held Charge's exchange 2 the original then fires the trapped
  unit at full men (`48b94a`/`48d6a5`), shoots at it, and re-predicts it (`48b994`), evaluating it from
  `+0x8c` −1 and `+0x90/+0x94` (−1, −1) (`00465830`, `00464330`, `00463f20`, `00463df0`; `00466870`,
  `00466730`, `00462700`, `00467860`). On DO 2, `48c15c`/`48dafc` overwrite `+0xac` 5 with 2, so the tail
  (`48c3d3`/`48dd91`, `== 5`) does not delete it. A found hex is reached by a move from −1 (`0044d710` →
  `0045e520`, whose flood fill decodes −1 as (0, −1) and indexes off the grid); whether it lands is
  UNSETTLED. The likelier end state is an undeleted record at −1 with `+0xac` 2, counted as living.
  Separately, `0048c510`'s exchange-2 tail (`48dd0a`) skips flagged slots, so a flagged trapped unit is
  never deleted. A destroyed unit that fights on and stays in the roster contradicts the game's intent
  (Andy's 2026-11-23 rule). The port zeroes the men at the trap and sits the slot out of exchange 2 as a
  flagged slot: no shot, no prediction, no fire, no supply. The ×1.5 / ×0.5 split and "every defender
  broke" still see two slots, as they do for a flagged one. The tail deletes it.
  `00462190` reads the original's men through `menBeforeRemoval` (Stage 16). Tests:
  `melee_volley_test.cpp`, "#64".
- Mutation check: `re/export/stage24-evidence/mutate_s24.py` (7 mutants, all killed; `trap-not-pending` only
  by `retreat_search_test.cpp`'s direct pending-list check). No test drives a trap through `resolveAttack` to
  a later roll that reads −1 (QUALITY-LEDGER S24-1).
- Audit leads (not ported): `00497760`, run in the window for a routed defender, reads its HQ partner's
  `+0x8c` through `0044acf0` (`49787a` → `00498650`/`00498710`), so a partner trapped earlier in the attack
  reads −1 there too; the port should use `recordHexId` when #45 ports it. `0048f7a0` adds each `+0xac` 5
  slot's effective strength to the casualty counters when the after-combat report is on (`[0x5f3dfc]`),
  which the port does not (filed as an issue).


## Stage 25 — #93 trapped strength in the report's Casualties (2026-11-24)

Bytes via `re/export/stage15-evidence/disasm.py`; decomp `0048f7a0`, `0048fb20`.

- **`0048f7a0`** is called once from each wrapper tail, after `00462190`: `48b716`, `48c30f` (`0048aba0`),
  `48d0ae`, `48dcc2` (`0048c510`), `48e562` (`0048dee0`), `48f560` (`0048e740`). It returns early unless the
  report preference `[0x5f3dfc]` is on (2 and 3 also test `g_AiAutoPlay`). Over the defender slots, then the
  attacker slots (`[0x519e7c]` of them), it adds the Firepower row's per-slot term, and for a slot whose
  `+0xac` is 5 (`48f87f cmp [..+0xac], ebp`) adds `00475180` (effective strength, current men) to
  `g_DefenderCasualties` (`48f891 add [0x6026c0], eax`) or `g_AttackerCasualties`. It then runs the dialog.
- **Readers.** Every other access to the two counters is a `+=` (casualty application, the morale and
  desertion checks, `00493940`/`004937e0`). They are read only by the report dialogs `0048fb20` (`48ffd1`,
  rows at `0048fb20:111/127`) and the legacy `00429a10`. So the add is display-only; it does not reach
  `00462190`, which ran before it.
- **Ported.** `resolveAttack` adds `organizationStrength(stat7, stat8, men)` for each slot with
  `outcomeCode == kOutcomeRemoved`, men from `menBeforeRemoval` (the port zeroes a trapped unit at the trap;
  the original keeps `+0xbc` until the tail). The adds are kept as `AttackResult::defenderTrappedStrength` /
  `attackerTrappedStrength` and included in the Casualties totals, after the `00462190` ratio. Every push to
  `menBeforeRemoval` is a code-5 path: the trapped branch of `00498be0` (`retreat.cpp`, melee and ranged)
  and the `48cd74`-quirk attacker (`melee_resolution.cpp`). The port adds whatever the report preference
  is; with the report off nothing reads the counters.
- **Port bound.** Under the #64 deviation the port measures the trapped slot at trap time; in the
  original's held-Charge exchange 2 the trapped unit fights on and `48c15c`/`48dafc` can overwrite its 5
  with 2, in which case `0048f7a0` adds nothing for it. Not ported (the deviation removes that path).
- Tests: `melee_volley_test.cpp`, "0048f7a0 adds each +0xac 5 slot's effective strength". The A1
  conservation invariant (`combat_invariants.h`) subtracts the add. Mutation check:
  `re/export/stage25-evidence/mutate_s25.py` (with #40; 10 mutants, all killed). The Firepower row's per-slot term in
  the same loops (`48f867`, `48f914`; `00465a20` reads men) is filed as #97.

## Stage 26 — #97 the report's Firepower row; `00412950` callers, load pass and u2 recompute (#79 #85 #77) (2026-11-24)

Bytes via `re/export/stage15-evidence/disasm.py`; evidence and scripts in `re/export/stage26-evidence/`
(`pins-97.md`, `pins-412950.md`).

### #97 Firepower row

- **Cells.** `0048fb20` prints `[0x6026b4] − [0x6026ac]` for the attacker (`48fe0f`) and
  `[0x6026b8] − [0x6026b0]` for the defender (`48ff8c`), plain `%d`, no clamp.
- **Before** is written only in CR 1 setup `00495ea0`: `4961ef` (defender slots), `496274` (attacker
  slots), after the bulk zero of `0x6026a0` (`496142..496166`). **After** is written only in `0048f7a0`
  (`48f867`, `48f914`). Both walk the same slot arrays with no per-slot gate (no skip for `+0xac` 5, men 0
  or a retreat).
- **Term.** `round(00465a20(unit) × k)`, `k` = 0.01, or 0.05 when `[0x4ec18c]` (scenario `level=`) is 3.
  `00465a20` is the port's `unitFireEstimate`, not `fireEstimateForOwnUnit` (`00465b50`).
- **Order.** Every tail runs `00462190` → `0048f7a0` → the stat9 tail refresh → the `0046c670` deletes.
  So "after" reads stat9 before the tail refresh, and a trapped slot still holds its men. `0048e740` skips
  `0048f7a0` with no defender (`48f557`).
- **Dumps.** The `dyntrace-oracle-w3` scratch dumps (`re/extracted/`, gitignored) cover `0x6026a0..dc`.
  `fp_row_check.py` recomputes the terms from the rosters for the five attacks: after 10 of 10, before 7
  of 10. Rows (attacker/defender): 0/−2, −4/−4, −3/−3, −3/−2, 0/−2. All five are one slot a side; the
  slot sum, the trapped slot and `k` = 0.05 rest on bytes.
- **Setup stat9 refresh (#99).** `00495ea0` stores `00467860` into `+0x7c` for each slot just before its
  "before" sample (`49618a`/`49619f`, `49620f`/`496224`). Ported in Stage 27 (section below, which also
  corrects how the three "before" misses of `fp_row_check.py` are read).
- **Ported.** `reportFirepowerSums` (`attack_steps.cpp`): per side, the slot sum of the term, men from
  `menHeldAtTail` (`menBeforeRemoval`). `resolveAttack` samples before at setup and after on return;
  `resolveMeleeAttack` samples after ahead of its tail refresh. One attacker slot (existing bound).
- **Port bounds.** For an empty-hex indirect shot the
  original shows no report (`48f557`); the shell also shows none (`battle_screen.cpp`, the
  `defenderIdx < 0` case), though the result's attacker cell can be non-zero.
- Tests: `melee_volley_test.cpp`, "The report's Firepower row"; `combat_morale_test.cpp`, "the ranged and short wrappers sample the Firepower row's after sums". Mutation check:
  `re/export/stage26-evidence/mutate_s26.py` (10 mutants, all killed).

### `00412950`: callers (#79), load pass (#77), u2 recompute (#85)

- **Load pass.** `loader_ReadNscScenario` `00405080` reads the `.MHX` (`4051fa`) and `.UDT` (`4054cd`),
  then calls `00412b90` (`40556f`), which runs `00412950` over all 100×100 cells (`412b93..412bbb`). The
  occupant loop (gates `+0x8c == cell`, `+0x98 == 0`: `412ab1..412abb`) stores the unit's side at
  `412b1d`. `.MHX` field 7 is stored raw at cell `+0x3c` (`413fa1`) earlier in the file loop. (Stage 29
  correction: before that, `00412bd0` → `0049a090` resets every cell's owner to 2 at `49a19a`, so 2 is
  the reset value, not only a field-7 value.) So at
  the start of a single battle or campaign battle 1 an occupied hex belongs to its occupant and an empty
  hex keeps field 7 (0, 1, or 2 =
  unowned). The save loader `0040bfa0` does the same (`40c492`). Campaign battles 2+ load through
  `004057a0` (`405a1d`), which has no `.UDT` read; the roster state at that call was not chased.
- **Corpus** (`owner_corpus.py`): field 7 is 0 / 1 / 2 on 13,269 / 13,737 / 588,456 hexes. 12,480 of
  12,869 occupied hexes already agree with their occupant; the pass rewrites 389 hexes in 21 maps, 2 of
  them VP hexes (CHANCE5 1409 and 1817).
- **`+0x3c` is not `+0x98[side]`.** Cell `+0x98` is `.MHX` field 18, a static per-side flag; its only
  writers are the loader (`4141b6`), the editor (`45b5cb..45b5e2`) and the grid reset `0049a090` (Stage 29:
  it is the side's supply hex; see "Stage 29 — #77"). The port's `vpOwner` stands in
  for both: `ai_planner.cpp`'s `0043ba70` and `004369e0` readers use it for `+0x98`, and the flag art and
  `0043b2f0` reader assume it holds VP hexes only (the originals gate on list8). Seeding `vpOwner` at
  load needs those readers split first (`MapHex::list18` is parsed and unread). Not ported; #77 holds
  the reader table.
- **Callers (#79).** 42 call sites in 41 functions (`caller-table.txt`). Placement: `00497550`,
  `004974c0`, `004c0320` (modelled). Battle-time terrain edits: `0040ca10`, `0040d710`, `004100d0`,
  `004102b0`, `00410550`, `00410760` and helpers. All-cells `00412b90`: 4 load sites, 7 editor sites,
  the unit deletion `0046c670` (`46c7d0`) and the Undo command `0x9cc3` (`4d1d84`). The rest are editor
  only: the pattern functions reached through `004159f0` (behind `g_EditorMode != 0`: `4166a5`,
  `417100`), `004161e0` (site `41664b`, gates `4163fb` and `g_EditorMode` at `416408`) and `00417610`
  (sites `41775a`/`417777`, editor tool 0x10). Given the load pass, an occupied hex always has owner ==
  occupant side, so every unmodelled battle-time call rewrites the owner it already had. No port change.
  This rests on the load pass: in a campaign battle 2+ (`004057a0`, roster state unchased) the first
  `0046c670` → `00412b90` could be a real owner write.
- **Lead (decomp only).** Undo restores the unit record and reruns `00412b90`, which cannot un-own the
  hexes the undone move passed through; the port's undo reverts them.
- **u2 recompute (#85).** `u2_corpus.py` compares the `00412950` recompute with the loaded field 2 on
  every hex: 0 differences over 213 scenario maps (615,462 hexes) and the 2 save maps. Dropping the
  overlay arm gives 206,977 mismatches, so the check is not vacuous. On 126,505 hexes the base TerrFx is
  0x8000 and the function keeps the loaded u2. Nothing to port.

## Stage 27 — #99 CR 1 setup refreshes every slot's stat9 (2026-11-26)

Bytes via `re/export/stage15-evidence/disasm.py`; mutation script in `re/export/stage27-evidence/`.

- **Loops.** `00495ea0`, inside the setup-argument gate (`49612d cmp [esp+0x20], ebx; 496131 je 0x496288`),
  after the bulk zero of `0x6026a0` (`496142..496174`). Defenders `496187..4961fb`: for each slot
  `0..[0x519e78]-1` of `0x519e30`, `49618a call 00467860`, `49619f mov [roster+idx*0xf8+0x7c], eax`, then
  that slot's `00465a20` term into `0x6026b0` (`4961ef`). Attackers `49620c..496280`: the same over
  `0x519e38` and `[0x519e7c]` (`49620f`, `496224`, `496274`). No per-slot gate (no men, `+0xac` or range
  test). The attacker loop does not read the defender count, so an empty-hex shot still refreshes the
  attacker. Nothing else in the function reads `+0x7c`.
- **`g_HthcfMode`.** `[0x4ee808]` is saved (`49613c`), zeroed (`496160`) and restored (`496282`) around
  both loops. Its only reader in `0046xxxx` is `46451d` (`00464330`); `00467860`'s callees (`0044aed0`,
  `00414c40`, `00475250`) and `00465a20`'s (`00466190`, `00466350`, `00475180`) hold none (checked one
  level down), so the zeroing does not reach the refresh or the term.
- **Once per attack, every wrapper.** `00495ea0` has one caller, `49217d` (CR 1: jump table `0x492b30[0]` =
  `0x492169`), which passes CR's second argument through (`492175`). The four CR 1 sites all push
  `1, 1`: `48ad05` (`0048aba0`), `48c64f` (`0048c510`), `48dffe` (`0048dee0`), `48e841` (`0048e740`). So
  the setup argument is 1 by bytes (Stage 26 had it from the decompilation), and melee, rear, short and
  ranged attacks all refresh.
- **`00467860`** is `refreshUnitMorale` (leader `+0x68` blend, the weighted stat average, attrition,
  terrain Morale at the unit's hex, `0.2 x` history, weapon Morale effect, clamp 1..99).
- **Ported.** `resolveAttack` refreshes every entry of `defenders`, then the attacker, just ahead of the
  "before" sample: after `00463840`, the dug-in clear and the slot fixups, before any exchange step. One
  site covers the four wrappers. Port bounds: the attacker loop's second iteration (`[0x519e7c] == 2`,
  slot A1 at `0x519e3c`) also stores a refreshed stat9 and is not ported (the one-attacker-slot bound,
  #11 / #86); the Charge credit to `historyStat` still lands after the exchange (`0044d2b0` credits it
  before the wrapper, so the original's setup refresh already reads it; #105).
- **Dumps (`dyntrace-oracle-w3`).** `melee_oracle_test.cpp` now runs the port's refresh on each attack's
  start state: the "before" sums come out 10 of 10 (3/13, 26/11, 24/8, 22/5, 17/3), and the a2-a5 replay
  gives the dumped rows −4/−4, −3/−3, −3/−2, 0/−2 (a2 read −6/−4 before the port). The "10 of 10" is 9
  terms from dumped start rows plus 1 (defender 38 in attack 3) from the inferred `kA3InferredStart`.
  The "#99 before sums" test case calls the refresh itself, so it checks the formula; the site in
  `resolveAttack` is covered by the a2 replay row and by the `melee_volley_test.cpp` and
  `indirect_fire_test.cpp` cases. The dumps are consistent with the setup store and do not single it
  out. How the three Stage 26 misses read now:
  - Defender 38 in attack 3 was never a refresh miss: `fp_row_check.py` used the after-attack-2 record,
    and a turn boundary lies between (the fixture's `kA3InferredStart`, stat7/stat8 72/60). From that row
    the term is 8 with or without a refresh.
  - Attacker 10 (attack 2) moved before attacking, and `0045c1e0` (the move) stores `00467860` into
    `+0x7c` at two sites (`45c218`/`45c22d`, `45cbaf`/`45cbc7`; which branch each is was not read). The
    replay skips the move, so its row needs the setup refresh; the session did not. The port's move
    does not refresh stat9 (`movement.cpp` has no call; #104).
  - Attacker 42 (attack 1) is 76 at setup from its baseline stats. Its dumped 75 after the attack is the
    refresh at its post-attack stat7/stat8 (82/76). `0048e740` does not refresh the attacker again there:
    the attacker check needs a standing Range > 1 defender (`48f22c..48f253`; unit 38's weapon is Range
    0). So the 75 is a later store, and Stage 26's "CR 1 is the remaining writer" does not hold.
  - The unit panel is such a store: `0049d120` (`49d2ff call 00467860`, `49d31b mov [..+0x7c], eax`) and
    the expanded view `0049c5e0` (`49c6d5`, `49c6e3`) recompute and store stat9 whenever they draw a
    unit. Not ported (#103); which units they draw, and when, was not chased.
  So the dumps are consistent with the setup refresh and do not single it out. It rests on the bytes.
- **#68.** The replay's stat9 for 2021 after a5 is unchanged (41 against the dumped 39). The port's refresh
  on the dumped final record (history 8) at its final hex 6958 gives 39, and 40 at 6959: the dump holds a
  refresh taken after the retreat and after the history writes, which the found branch (`498f90`, before
  the move) does not give. Consistent with the panel store (#103); not established.
- **Fixtures that moved.** Ten tests carried a hand-set stat9 the setup refresh now replaces: the fixture
  was given refresh inputs that hold the intended value, or the pinned numbers were recomputed (each
  site has a `#99` comment). The Stage 26 Firepower tests take their "before" from a refreshed copy
  (`stateAtSetup`, `combat_test_util.h`).
- **Grinds** (the Stage 16 seeded set, before and after): 8 of 10 runs change, each from its first attack,
  where a load-time stat9 of 90 becomes the refreshed value (BULL1: 104 defender casualties to 101;
  HARDEE1: 28 attacker casualties to 27); later lines carry that difference. 2FRED1, 2VICKS1 and the two
  AI runs (no attack in 400 ticks) are unchanged.
- Tests: `melee_volley_test.cpp` "CR 1 setup stores a refreshed stat9…" (each slot, melee and ranged),
  `indirect_fire_test.cpp` (the attacker with no defender slot), `melee_oracle_test.cpp` (the dumped
  sums and rows). Mutation check: `re/export/stage27-evidence/mutate_s27.py` (8 mutants, all killed).

## Stage 28 — #104 the move stores a refreshed stat9 (2026-11-26)

Bytes via `re/export/stage15-evidence/disasm.py` (re-read for this entry: the two store sites, the
fatigue readers and the three callers).

- **Entry store, `45c218` / `45c22d`.** `0045c1e0`'s prologue (`45c1e0..45c211`: frame, `ebx` = the unit
  index, `ebp` = index x 0xf8) runs straight into `45c218 call 00467860; 45c22d mov [ebp+ecx+0x7c], eax`.
  No branch precedes it, so every call stores a refresh at the hex the unit starts on.
- **Tail store, `45cbaf` / `45cbc7`.** `45cbae push ebx; 45cbaf call 00467860; 45cbc7 mov
  [ebp+ecx+0x7c], eax`, after the `004af080` call (`45cb75`) and the conditional `0045d5d0` call
  (`45cb95..45cbab`, which joins at `45cbae`). So it reads the final hex and every stat change the move
  made. Two exits skip it: the Yes branch of the board exit (#76; it returns at `45cb26`/`45cb35`, pins-vp §6) and `45cc0a xor eax, eax` (the
  return that reports no move).
- **March fatigue (#112).** The entry value feeds the Advanced checks at `45e1ee` and
  `45e004`. See [march-fatigue.md](march-fatigue.md) for the gates and tables.
- **Callers.** `0045c1e0` has three: `44d55f` (`0044d4e0`, the M command), `44d78b` (`0044d710`, the
  retreat move from `00498be0`'s found branch) and `497d68` (`00497760`'s flee). The tail store runs for
  all three.
- **Ported.** `executeMovePath` refreshes the mover's stat9 after the undo snapshot is taken, so an undo
  restores the pre-move value and a refused order stores nothing. The one-click approach
  (`executeAttackPlan`) puts back the stat9 the ladder read: `00416c10` runs the ladder once (`416d75`),
  then submits M, F and A, and A's CR 1 setup store (#99) overwrites M's before any reader. The port's
  `resolveAttack` re-runs the ladder, so it must see the same value. If that port-only second ladder then
  refuses (the move has committed), the move's own store is put back: the original has no such refusal.
- **Retreat follow-on.** `retreatOrDestroy` refreshes at the destination after `moveUnit`: `00498be0`'s own
  store at `498f90` (origin hex, rolled stats) is overwritten by the move's tail store with no reader in
  between. This settles #68's a5 defender 2021 in the oracle replay: the dumped 39 is the store at 6958,
  one below the found branch's 40 at 6959; the remaining point of the old 41 is the history term (#42).
  The replay now checks every unit's stat9. The half-start stand-in (`00497760`, `497d68`) also refreshes.
- Tests: `movement_test.cpp` "a completed move stores a refreshed stat9…", `retreat_search_test.cpp` (the
  found branch and the stand-in), `melee_oracle_test.cpp` (2021 now checked).

## Stage 28 — #105 the Charge credit lands before the wrapper (2026-11-26)

Bytes via `re/export/stage15-evidence/disasm.py` (`0044d2b0..44d3ca`, and `--xref 5f3168`).

- **Gate.** `44d32a cmp [esi+8], 3; jne 44d394` (payload[2] == 3, the Charge order) and `44d330 test edi,
  edi; je` (`edi` = 1 unless `44d2fc..44d328` found payload[2] != 0 and `004748a0(payload[1], unit +0x8c)`
  returned 0).
- **Debit and credit.** The unit index is `[0x5f3168]` (`44d347`, re-read at `44d371`). The pool is
  `0x4ec19c`, or `0x4ec1a0` when `[0x5f3164]` != 0 (`44d334..44d342`). `44d35e` reads that unit's `+0xbc`
  (men), `44d365 imul [esi+0x20]` (payload[8], the rolls), `44d36a idiv -5`, `44d36c add [pool], eax`.
  Then `44d383 add [roster + idx*0xf8 + 0xd8], ecx` with `ecx` = payload[8]: historyStat += rolls,
  unclamped. `44d38a` arms `0x4f4924` (the Charge flag).
- **Wrapper after.** `44d394..44d3c2`: for payload[2] in {2, 3} (and `edi`), `44d3c2 call 0048aba0`. So the
  debit and the credit both precede the wrapper and its CR 1 setup refresh (`49618a` / `49620f`, #99),
  the exchange, CR 0x18's clamp (`48c006`) and the tail refreshes.
- **Which unit.** `0x5f3168` is never stored. Its six references are the two reads here, `464be1` (the
  quote), `4759fa` (the AI's LOS) and the save pair `49e5a6` / `49ed1f`, which only round-trips it (the
  table under "Stage 11", above, has the same six). So the credit goes to roster unit 0, not the
  charger. This is a harmless quirk and stays faithful. The new order is only visible when unit 0 is in
  the attack's slots (as the charger or as a defender). Otherwise the credit reaches unit 0's next refresh in either order.
- **Ported.** `resolveAttack` applies the debit and the credit right after the price sample, before the
  defender fixups and the #99 setup refresh. The gate is unchanged (melee or rear dispatch). The pool
  debit moved with it. Nothing between the two sites reads `moralePool`, and the pool's other write is an
  add, so the move only changes the credit's readers. This supersedes the Stage 13 T6 line "the history
  credit remains at the port's existing late bookkeeping site" and the Stage 27 port bound (#105).
- **Consequences in play.** When unit 0 charges, every stat9 store of the attack reads history + rolls:
  the setup refresh (and so the exchange's stat9 reads and the "before" Firepower sum), and the tail
  refresh, so the stored stat9 is no longer one refresh behind its history. In exchange 2 a routed unit 0
  is clamped after the credit: history 15 with 5 rolls ends at 15, not 17.
- **Moved numbers.** None (suite green, nothing re-pinned). The `charge_test.cpp` cases price off an
  off-board unit 0; `melee_volley_test.cpp`'s `heldChargePair` charges with unit 0 but with 0 rolls. Nothing
  in `melee_resolution.cpp` or `attack_steps.cpp` reads `result.charged` or `result.chargeCost`, which are
  now set before the exchange.
- Tests (`[charge-credit-order]`): `melee_volley_test.cpp` "The Charge credit reaches CR 1 setup…" (a
  5-roll Charge from history 0 fights exactly as a free Charge from history 5, melee and rear; this one
  sees the setup store), `melee_volley_test.cpp` "The Charge credit lands before CR 0x18's clamp…" (unit 0
  charges from history 15 with 5 rolls and routs in exchange 2: 15, where the old order gave 17), and
  `charge_test.cpp` "the Charge credit lands before CR 1 setup…" (unit 0's final stat9 is the refresh at
  history 5, 13; the old order left 12).

## Stage 28 — #55 the other `0046c670` callers (2026-11-26, notes only)

Pins: `re/export/stage28-evidence/pins-55.md` (one pass, labelled B/D/I). No behaviour change; the caller
map is also in the comment on `BattleState::removedFromRoster` (`battle_state.h`).

- `46bca2` (`0046b2d0`, org editor id 0x45e), `46c5ba` (`0046c560` from `46c513`, delete-org dialog 0x8f)
  and `4dc089` (`004db850`, Add/Edit Brigade dialog 0x9e): editor dialogs, not ported. In play they are
  reachable only through the Alt+U accelerator, which maps to 0x9cb6 with no editor gate (#106). Andy confirmed
  in the oracle (2026-11-27) that it opens the editor mid-battle, and ruled it an original defect: DEVIATION
  row 8 in [deviations.md](deviations.md).
- `4bc5f5` (`004bc390` case 0): the engineer unit is consumed by its work. Belongs to #87.
- `44d075` (`0044cfa0`, the 'E' command): the unit exits the board for VP. Belongs to #76. (Corrected,
  Stage 38: no supply goes back to the pool; `00494750(unit, supply, 0, 1, 0)` is a no-op,
  `re/export/stage38-evidence/pins-vp.md` §6.4. Ported as `kOutcomeExited`, `rules/board_exit.h`.)
- `497832`: `00497760`'s own delete (flee or surrender, after a rout from `00498be0` / `00498990` and from
  the half-start sweep). Belongs to #45. `497fd5`: the half-start sweep `00497f60`; its slot skip is
  ported (#84).
- **Caution.** An exited (`44d075`) or consumed (`4bc5f5`) unit keeps its men and is not a casualty. It
  needs its own "left the roster" state, honoured by `removedFromRoster`, distinct from
  `kOutcomeRemoved`. Elsewhere outcome 5 means trapped: `retreat.cpp` zeroes its men, the wrapper tail
  adds it to the report's Casualties (Stage 25) and melee treats it as surrender or destroy.

## Stage 28 — grinds and mutation check (2026-11-26)

- **Grinds.** The 21-run Stage 16 set (`re/export/stage28-evidence/grinds_s28.sh`: the seven T0 commands and
  the fourteen Stage 16 ones), run at `origin/main`, after #54 (`3973ae7`), after #104 (`a144cfb`) and after
  #105 (`a94f520`), each from its own worktree and build. All 21 exit 0 at every point. Diffs in
  `grinds_s28.log`. At `origin/main` the seeded runs match Stage 27's "after" on attack 1 (BULL1 101
  defender casualties, HARDEE1 27 attacker casualties).
  - **#54: one line.** 2VICKS5-ai0-end1, Moore's Bde's melee on Ransom's Bde: the defender's stat9 is 70,
    not 71. Its leader is read at health 92 (u6 75 → 72); a probe found no other leader below 98 read in
    the set (combat.md, Stage 28 #54).
  - **#104: two lines and seven screenshots.** 2VICKS1 (defender 2012) and KENNES1 (defender 2013) end on a
    retreat at attack 4. The defender's stat9 is now the move's store at its new hex, one lower
    (47 → 46, 46 → 45), and the logged attack number drops with it (1.02 → 1.00, 0.98 → 0.96). Nothing
    follows, since the grind stops on the retreat. Seven AI screenshots (2VICKS2, 2VICKS5, BULL1, GETTY1,
    MALVER2, SHILOH1, WASH2) differ only in small strips of the HUD (y 372..397), with every combat log
    unchanged: a drawn stat9 after AI moves. Which of the two #104 stores each shows was not split.
  - **#105: no change.** Every Charge in the set has 0 rolls (`--grind-charge` passes `chargeRolls` 0; all
    six AI `CHARGE` lines log `rolls=0`), so the credit is 0.
- **Mutation check.** `re/export/stage28-evidence/mutate_s28.py` has 18 mutants, all killed (log in
  `mutate_s28.log`; the last run is the record). Each filter had a green, non-empty baseline.
  - #54 (5): no rescale, no halving, pivot 100, floor halving, rescale after the clamp.
  - #104 (7): the move without its store, the store at the origin (before or after the undo snapshot), the
    retreat without its store, the store before the retreat move, the approach that keeps the move's
    stat9 (killed only by the shell tests), and the approach refused after its move without re-storing it.
  - #105 (6): the credit at the old site, after the setup refresh, or after the "before" sample; the credit
    to the attacker; no credit; the credit clamped to [-20, 15].

## Stage 29 — #77 the owner byte split from the supply flag, and seeded at load (2026-11-26)

Pins: `re/export/stage29-evidence/pins-77.md` (not re-derived here). Scope: #77 option 1, the pick-off.

- **Split.** `BattleState::vpOwner` is now only the cell owner byte `+0x3c`, read through `ownerAt` (no
  entry = 2, unowned; exact, since no battle-time writer stores 2). Cell `+0x98[side]` (`.MHX` field 18) is
  the side's supply hex: static in battle, read from the map (`isSupplyHex`, `supplyFlagSum` in
  `gamedata/map.h`). `004c0320` does not write it (`4c0488` is roster `+0x98`, arrivalTurn).
- **Readers** (`ca48a9c`):
  - `004369e0` (`scoreFriendlyHex`): the VP term is skipped when `[+0x98] + [+0x9c] > 0` (`436b02`); the
    owner is not read.
  - `0043ba70` (Defend objective in `computeObjectiveHex`): own supply hex (`43babb`) with a positive own
    VP value (`43bad9`); no owner read. Bound: the port takes the nearest match (column-major on ties) and
    falls back to the group's hex; the original takes the first match in its scan, also requires the
    `00415680` admission (`43bacd`) and returns 99999 when none. Only 30 of 426 (map, side) pairs have a
    candidate, so the Defend objective is mostly the group's own hex.
  - `00437520` (`findWeakEnemyObjectiveHexes`): every map hex column-major; owner `!=` side (2 passes),
    VP sum `> 0`, supply sum `<= 0`, cap 2000. The port's "unoccupied" filter is kept, explicitly its own
    approximation (the original has no occupancy test).
  - `0045ae60` (VP flag): drawn only on a hex with a VP value for either side and no supply flag, by owner.
    `vpFlag` has no production art; owner 2's sprite and the supply icon are #109.
  - `0043b2f0` (`vpHexRatio`, `2acf6c9`; coordinator ruling, since the seed made the old entry count
    count about 13k field-7 hexes that weigh 0): `0043b2f0(side, other)` (`43b01f` push ebx = other,
    `43b020` push edi = side). Over every cell, column-major: owner `== a` adds `list8[a]`
    (`43b355..43b35a`), else owner `== b` adds `list8[b]` (`43b35e..43b367`), each side's own value;
    unowned adds nothing. `sumA / sumB` by `fild`/`fidiv`, or 1000.0 when `sumB == 0` (`43b394..43b3a0`).
    Consumption, unchanged in the port (`43b10a..43b134`): `[0x5de3c4]` (attackThreshold, float) `<=` the
    men ratio gives Attack, else `1.0 >=` the ratio gives Attack, else Defend. The persisted path's third
    arm (`43b1d1..43b1e8`) reads the same pair. Not ported here: `ai_CalcMenRatio` `0043b250` is also an
    exact `sumA / sumB` (roster `+0xbc` over every roster record, 1000.0 when 0), where the port uses
    `(men + 1) / (men + 1)` over living units (issue draft).
  - `movement_flow.cpp`'s per-step award unchanged (#76): seeded, it fires on fewer steps, never more.
- **Seed** (`a1e0c13`): `buildBattleState` stores field 7 where it is 0 or 1 (`413fa1`), then each at-start
  on-map unit's side on its hex (`412b1d`, via `00412b90` at `40556f`). `MapHex::u7` defaults to 2.
  Corpus test (`corpus_battle_test.cpp`): 213 maps, field 7 13,269 / 13,737 / 588,456; 389 hexes in 21
  maps differ from field 7 after the seed; CHANCE5 1409 and 1817 go 0 → 1. Matches `owner_corpus.py`.
- **Restore.** Field 7, then the saved `vpowner=` entries, then each on-board unit's hex. A save written
  since the seed holds every owned hex, so this is the identity on it (every port mover writes the owner:
  the move's steps, retreat, `placeUnitInRosterOrder`; the melee lift goes off the board; the grind
  tool's `attack_grind.cpp:143` setup move is the exception). Bound for an older save: a start
  hex whose occupant differed from field 7 and has since been vacated reads field 7. No format change.
- **Not done** (bounds): the per-half accrual `0045a8a0` and value drift `0045a960` (#108, which needs the
  seeded owner); the remaining `+0x3c` readers `00435300` / `00435480` (#111) and `00490430` (#110).
- **Grinds** (`re/export/stage29-evidence/grinds_s29.sh`, log `grinds_s29.log`; all 21 exit 0):
  - Readers: six AI logs and screenshots move (BULL1, GETTY1, MALVER2, MCDL1, SHILOH1, WASH2). A probe
    reverting only the `00437520` scan reproduces main: the weak-objective scan now sees unowned VP hexes.
    Units still move (same MOV count, MCDL1 one more); they head for those hexes instead of an attack,
    so GETTY1, MCDL1, SHILOH1 and WASH2 each lose one attack and its DEC lines.
  - Seed: four AI runs move one move each (BULL1, MALVER2, MCDL1, WASH2); four more change only the end-
    of-half VP (VICKS1 side 1 251 → 1, 2VICKS2 40 → 37, 2VICKS5 67 → 64, GETTY1 2 → 0), as the step award
    no longer pays for hexes the side owned at load. A probe skipping the seed reproduces the readers
    logs, and the strategy is the same in all 10 planner calls, so the moves are the `00437520` scan's.
  - R2 (`2acf6c9`): no change in the 21 runs. The grinds read no `aiprefs.txt` (it lives in the install
    directory, not `CWG2DATA`), so attackThreshold is 0 and every plan is Attack before the ratio is read.
    A probe with the shipped `aiprefs.txt` (threshold 1.0) through a scratch data directory: two runs flip.
    BULL1-ai0 side 0 (men 0.90, ratio 1.72, the old count 1.0) goes Attack → Defend and its 9 moves
    become rests; MCDL1-ai1-end1 side 1 (men 0.56, ratio 0.72, old 1.05) goes Defend → Attack (4 moves,
    2 attacks). One of the 10 plans sees a negative ratio (−0.89): `list8` holds negative values.
- **Mutation check.** `re/export/stage29-evidence/mutate_s29_77.py`, 25 mutants, all killed, each filter
  with a green non-empty baseline (`mutate_s29_77.log`; two first-run BUILD FAILs were the mutants'
  unused variables, fixed and rerun). Readers (11): `0043ba70` without the supply or VP gate, with the
  other side's flag, or reading the owner; `004369e0` without its gate or gated on the owner; `00437520`
  excluding owner 2, without the `00475620` board test or without the supply gate; the flag without the supply or VP gate. Seed (8): no field
  7, field 7 storing 2, no stamp, stamp before field 7, pending units stamping; restore without the
  baseline, with the baseline over the save, or without the stamp. R2 (6): an entry count, the other
  side's value, unowned hexes counted for the other side, `(a + 1) / (b + 1)`, 1.0 for a zero sum, the
  arguments swapped.

## Stage 51: 00414e30's legality and the retreat's flee walk (#258, #266)

Pins: re/export/stage51-evidence/pins-s51-rules.md.

- **Legality order (414e99..414ed2).** 00414e30 runs 00415520 (hexside), then
  `00415680(col, row, unit, flag, 0x5020f0)` on D's seed record, then the road probe 00415200. The
  flag is 00414e30's own fourth argument, not a constant: 0 (Move in 1..19 plus the coast ladder)
  for ordinary moves and the rout flight, 1 (Flee in 1..19 plus the ladder) for a caller passing a
  nonzero mode. The same fourth argument skips the ZOC zero (41509e `jne 415162`). Ported as
  `stepAdmits` (movement_cost.cpp), shared by `moveCost` (#258) and `fleeStepCost`.
- **The retreat's walk (#266).** 00498be0's found branch moves the unit through 0044d710 ->
  `0045c1e0(unit, hex, 0, 1, 1)` (44d785). The fifth argument goes to 0045d600 as its sixth
  (45c296..45c2b9), which sets budget 30 (45d601..45d610) and is 0045e520's mode, hence 0045e900's
  and the walk's 00414e30 fourth argument (45c4b7): legality on Flee, no ZOC. In the walk the same
  argument skips the loop's ZOC zero (45c52f), the `MP - cost < 0` stop (45c5d7) and every debit
  (45c608 / 45c620); the `MP == 1 -> 0` collapse (45c659..45c66a) is not gated. The attack's two
  hexes are excluded (g_AttackInProgress). No path (n <= 1, 45c37f): no step and no Rout voice (the
  voice at 45c3e0 is inside the n >= 2 arm); the found-branch effects before 0044d710 stand. The
  00497760 flight passes 0 (budget -1, Move legality, ZOC on, debits). Ported as `FleeMode`
  (movement.h) through `fleeStepCost`, `floodFleeRange` and `walkFleePath`; `retreatOrDestroy`
  walks with `FleeMode::kRetreat`. In the Stage 51 sweep, 52 of 7216 retreats took more than one
  step: a found hex two or three hexes off, or a road that makes the two-hex way round cheaper than
  the direct step; each crossed hex takes the owner write.
- **The retreat's camera (#260, Stage 53).** Both step arms (45c68b..45c6c7, 45c829..45c865) test
  `00451d30(D) == 0 && 004b79b0(unit)` and then call `004b7660(D, -1)` under `[0x5f4e98] = 1`, before
  `0045cdd0`. No param_5 (or param_4) compare sits in between, so the retreat walk follows the unit like
  any move; `004b79b0` is the fog test (always true here, all-visible). Only a cost != 0 step reaches the
  centre (a zero step jumps 45c5ab -> 45c975; the flight's MP stop exits at 45c5ef), so the centred hexes
  are the stepped ones. 0044d710 centres nothing before the walk (00497760 does, 497d3d). Ported:
  `walkFleePath`'s `stepped` -> `RetreatResolution::walkedHexes` -> `AttackResult::retreatMoves`, and
  `BattleScreen::presentAttackResult` re-centres per stepped hex (`recenterCameraIfHexOutsideViewport`).

## Stage 54 — the Dig In / Rest pre-checks and the ladder's supply gate (#272 #281, 2026-12-10)

**Pre-checks.** `004bb9d0` (Dig In; silent twin `004bb8b0`) refuses, in order: the leader-reassign
mode `DAT_004ffa08`; routed (`+0xac` == 2); dug in (`+0xd0` != 0); then class 2 hands over to
`004bbf30` (Engineer works; its works probe in `004bbbc0` is #87's); the terrain's Dig In?
(`00414c40` `+0x20`) 0; MP 0; MP != the type's full MP (UNITTYPE `+0x30`, so any MP spent refuses).
`004bb500` (Rest; twin `004bb690`) is the same without the dug-in test, on Rest (`+0x24`). The
`0x66`/`0x71` notices and the `0x41b` cue never fire from the buttons: each pre-check calls its twin
first. The 'D' handler `0044cda0` asks `004bb9d0` again, the 'R' handler `0044cbf0` asks `004bb690`,
and the AI asks them before submitting (`00476e60` case 4 at 476f16, case 5 at 47717b). Port:
`rules::checkDigIn` / `checkRest`, asked by `applyDigIn` / `applyRest`.

**Tiers.** The ladder codes are `0x410` Over, `0x411` Full, `0x412` Half, `0x413` Qrtr, `0x414` No
(`SupplyTier`). `004bad20` sets `tier = 0x414` and asks the ladder (`004bc7c0(unit, 0x40|0x80, -1)`;
the second argument is not read) only when the weapon's Full Supply (`WEAPON +0x68`) + 2 exceeds the
unit's supply (`+0x9c`): Dig In 4baf75..4bafa8, Rest 4bb11c..4bb145 (`cmp full+2, supply; jle`).
A class-2 Dig In carries tier 0 with works flag 1 (4baed2..4baf22) and asks nothing. The AI passes
`0x411` for both orders. `ui_ApplyDigInEffects` (`004bc690`) and `ui_ApplyRestEffects` (`004bb760`)
hand the tier to `ui_ConsumeSupplyPool` (`004bdc60`), which does nothing for `0x414` and otherwise
debits `004bd870`'s cost and writes `004bda70`'s new supply. `004bda70` has no other caller, so its
two-enemy branch that grants Half for a No request (`0x412 < param_2`) is unreachable. Port:
`resupplyLadderAsked`, `BattleScreen::orderWithResupply`; `resolveTier` grants and charges nothing for
No, for every caller (the Dig In and Rest appliers, the end-of-half sweep, the ladder's preview).

**The ladder (`004bc930`).** Enter and Space are OK: they SendMessageA 0x201 with the override 0x367
(`DAT_004fd2f0`, 4bd4b1; the bulk ladder `004bde40` uses `DAT_004fd308`, 4be790..4be7a2), so they too run
the OK's press flash (`00485090`, av.md, #280); there is no cancel. Its default rung is the last
affordable rung with a nonzero cost in the order Over, No, Qrtr, Half, Full; when no rung qualifies it
closes at once and returns `0x414`.

### Single-unit supply ladder (#303)

On creation, `004bc930` stores the acting side's signed pool in `004fd2e4`.
Each cost from `004bd870` must be nonzero and no greater than the pool.
Over also requires at least Full supply. Two adjacent opponents
(`00415960`) rule out Over and Full, three or more rule out every refill.
The last qualifying row in the scan above sets the selection (`004fcd7c`).
The smallest qualifying command sets the upper limit (`004fd2e8`).
For a single unit these coincide because Over can qualify only when
Full and all lower rows cost zero.

Up and Shift+Tab move toward that limit, Down and Tab toward No.
The click handler rejects a higher row even when the player clicks it
directly (`004bd382..004bd50c`). Lower rows remain selectable at zero
cost. The labels use strings 174–183, 652 and 653. When the list has no
qualifying row the window gives notice 667 (three or more opponents),
696 (two), or 697 (otherwise) and returns No without waiting for OK.

`004bdc60` subtracts the cost from the unit's side without a balance
check. The human input limit above prevents an overdraft here. The
computer submits Full directly (`00476e60`), so a cost of 50 against
10 points leaves −40. A later single-unit ladder compares costs against
that signed balance and exits at No before displaying the header
(string 170, signed decimal). The end-turn dialog is separate (`004bde40`).

**Deviation 40 (#303).** The computer requests Full for Dig In
(`476f22`), Rest after a failed Dig In (`47710c`) and direct Rest
(`47718b`). The port keeps that request if the resolved price fits,
including the two-enemy price at Half. Otherwise it uses the best
affordable lower rung or No Supply. For example, a unit at 3/8 paying
10 per point with a pool of 10 takes Half and leaves zero. With a pool
of 9 the unit rests or digs in without taking supply. The computer's
end-turn tier selection (`004c00b0`) retains its own quarter-pool budget.

### Opening and half-start selection (#161)

004bf710 runs 00449cb0 at 4bff05, installs queue[0] at 4bff0e and
selects it at 4bff87. The panel path 0044a790 → 0049de60 → 0049d120
stores stat9 at 49d31b. The rules-only turn and grind now apply the
same selection as the screen. The screen waits for handover and arrival
notices and then reselects a saved unit on restore (40c5c6). CLI battles
already use BattleScreen. The queue retains the Corps-level scope in
stage45-pins-unit-cycling.md Q3/Q6.

## Voluntary withdrawal (#163, #229)

- The two call sites of `0045bd70` are map clicks on friendly and empty or unseen hexes
  (`416a65`, `416b0e`, rel32 scan). Both push zero for argument five and ESI for
  feedback. AI orders and attack approaches submit their moves directly.
- After the routed and no-path exits, `45c183..45c1cf` tests `004651c0` with the
  selected unit's live stats, as for melee. Failure rejects the requested move.
  With feedback enabled it first asks `00483e50(0x74, 3, 4, ..., string 189)`.
  Only answer 6 calls `004975e0`. A deployed indirect gun's silent validation
  can still fall through to the empty-hex shot (`416958`, `416b7a`).
- `497626..49764b` floods with Move, budget 1000, ZOC on, then checks the HQ
  partner and reach around it. The ordinary flood can reach an enemy as a terminal
  hex (`0045e900`, `00415420`, `45e742`). `497654..497683` sets a zero mode to 1
  for a reachable partner or 2 otherwise. The new mode survives a failed path.
- `49769f..4976d4` calls `00498710` for mode 1 or `00498810` otherwise, then
  `0045d650`. Unlike a rout, it neither switches a failed HQ leg to supply
  nor writes the supply target. The supply search shares deviation #225.
- `4976e2..497747` uses `00498000(..., 0)` with current MP and submits a normal
  move to the stop. The original decision path uses raw costs. Only execution
  collapses the last MP (`45c665`). See deviation 42 below. For example, on five one-point steps toward supply,
  5 MP pays four steps and the unit remains active. The port validates the
  walked prefix under its ordinary stacking and first-contact rules.

### Empty terrain words (#68)

`00414c40` copies the 25-word template at `004edb10` and sets the Rest and
Dig In fields to 1 (`414c6d..414c72`). `414cc6..414ccc` passes the hex's
+0xc word to `004147a0`. Zero has no terrain bits, so the count check at
`414cd8` jumps past the fold to `414d97`. A modifier index from 0 through
71 still reaches `00414bc0` at `414dec`. The order gates stay set and
the modifier can supply the entire movement cost. A nonzero terrain word
with a missing translation remains unresolved in the port.

### One-point stops on occupied hexes (#407)

The AI lane shares the correction in `ordinaryMovePath` between computer
orders and voluntary withdrawal. Test both callers, including adjacent
blocked stops, a compatible stack and backtracking to the origin.

- `00498000` (`49807e..498206`, called at `47750f` and `4976f2`)
  charges raw costs and checks stacking only at the planned stop.
  `45c665..45c66a` collapses a remaining point to zero. The zero branch
  still calls `0045cdd0` at `45c6e6`. The discovery branches rejoin at
  `45cfc3` and place the unit through `0045d430` at `45cfd4`, without
  another stop check on the shortened path.
- Deviation 42. Starting on 505 with 5 MP toward 515 on one-point terrain,
  the planned stop is 510. If a friendly unit of the same stacking class
  occupies 509, the shortened route would end in an illegal stack. Apply
  `mpAfterDebit` to the ordinary stop walk before its existing admission
  check, so it backs up to 508. Normal execution charges three steps and
  leaves 2 MP. The decision flood and rout flight still use raw costs.
