# Stage 9 Task 6 — #12 movement-cost supervised session recipe

> **RETIRED UNUSED (2026-09-08).** The static pin in `re/notes/orders.md`
> ("STATIC PIN (Stage 9, 2026-09-08)") settled every operand this recipe
> was written to observe, and showed the 10-MP anchor was never a movement
> measurement. The Decision-4 exception is closed; do not run this. Kept
> for the record of what was planned and why the address correction in §1
> was right. Note §4/§6's assumption that the gate's second operand is
> `FUN_00415680`'s return is WRONG — it is `FUN_00415200`'s (the
> road/rail id of the step); see the pin.

A step-by-step recipe for the ONE authorized live-breakpoint session that
settles GH #12 (Radford's real 10 MP vs the port's 24 MP for the same
7-hex move). Andy runs this at the keyboard; the coordinator reads along.

## 1. Preamble — authorization, scope, and a correction to the pinned address

**Authorization.** `docs/superpowers/specs/2026-07-31-cwg2-stage9-saveload-and-mobility-design.md`
Decision 4 pre-authorizes, as a ONE-OFF exception to this project's
standing read-only-oracle policy, a single supervised live-debugger
session targeting `FUN_00414b30` (00414b30) to settle GH #12. Everything
else in the project stays read-only-attach-only (`re/scripts/
dyntrace_modal_dump.py` conventions). This exception covers THIS SESSION
ONLY, at the address in §3 below, and ends at the detach in §7 — Task 6
Step 2's "session-exception CLOSED" note in the coordinator's checklist
(§9) is what retires it.

**Correction to the pinned address (read before setting anything).**
`re/notes/orders.md:1557` cites "a live breakpoint at the `FUN_00414b30`
call site (0x415056)". Static verification this session's kit-writing
pass did (`objdump -d -M intel` against the user's own
`gamefiles/WIN95/Cwg2.exe` — the same static-disassembly method this
project already uses, not a live attach) found that **0x415056 is not
inside `FUN_00414b30`**:

- `re/functions.txt`: `00414b30 FUN_00414b30 142` — the function is 142
  (0x8e) bytes, spanning **0x414b30–0x414bbd** (`push esi` at entry,
  `ret` at 0x414bbd; the next function starts cleanly at 0x414bc0).
- 0x415056 disassembles as `mov edi, 0x5020f0` — six bytes before the
  real `call 0x414b30` at **0x41505c** — and is inside the CALLER,
  `state_ComputeHexMoveCost` (00414e30, spans 0x414e30–0x4151f8). It is
  staging a register for the *post-call* copy-back loop, unrelated to the
  `row.Move + X` overwrite logic itself, which lives entirely inside
  `FUN_00414b30`'s body (0x414b4d–0x414b8a).

Coordinator ruling (this session): **break at `FUN_00414b30`'s true entry,
0x414b30**, not 0x415056. Full verification, offset derivation, and the
overwrite-path disassembly are in §4/§6 below. `re/notes/orders.md`'s #12
section will get this correction recorded alongside the observed values
(§9).

**Scope statement.** Breakpoint + `continue` is permitted THIS SESSION
ONLY at address **0x414b30**, and nowhere else. No watchpoints. No
modifying memory or registers. No other breakpoints unless §5's optional
verification step is used (0x414bbd, the `ret`, read-only observation
only — see that section). Detach protocol is §7. If anything about the
target doesn't match what's documented here (wrong bytes at the
breakpoint, function not hit at all, values not where predicted) — STOP
and report; do not improvise a new breakpoint or widen the exception.

## 2. Setup — launch and load the anchor battle

**Launch.** Per `docs/oracle/empty-lists-fix.md` and the majority of this
project's oracle docs, `Cwg2.exe` itself lives under `drive_c/game/`
(`GamePath`), not `drive_c/cwg/` (`CDRootPath`, the SCENARIO/CAMPAIGN data
root) — `docs/superpowers/plans/2026-07-31-oracle-dyntrace-recipe.md`'s
own `cd .../drive_c/cwg` line is stale on this point; don't follow it.

```
cd ~/.wine-cwg2-whq/drive_c/game
WINEPREFIX=~/.wine-cwg2-whq "$HOME/oracle-wine/Wine Stable.app/Contents/Resources/wine/bin/wine" Cwg2.exe
```

(If that Wine app path has moved, use whatever last worked — same
convention as the dyntrace recipe.)

**Scenario identification.** The anchor is BULL1, Confederate side —
*not* the only "Bull Run" entry in the Battle Selection screen. BULL1.SCF
and BULL2H.SCF share the family name but display **differently**:

| File | `full_filename` (what shows on screen) | `f_historical` |
|---|---|---|
| `BULL1.SCF` | **"Bull Run, Alt 1"** ← pick this one | 0 (Alternates list) |
| `BULL2H.SCF` | "Bull Run " | 1 (Historical Battles list) |

Pick **"Bull Run, Alt 1"** from the Alternates well, play the **Confederate**
side (`first_player=0` in BULL1.SCF; `re/notes/gameplay.md:11`/`:257`
independently confirm "Confederate = first player in BULL1" and that
sessions on this scenario default to playing Confederate). Radford's move
happens in the very first Confederate half of turn 1 — no need to end any
turns first.

**Selecting Radford's CavBde.** Unit id 1013, BULL1's own `.UDT` `hexId`
column = 6938 (column 69, row 38 — the map's `hexId = column×100 + row`
convention, `docs/formats/mhx.md`). It is a Confederate (side 0) cavalry
unit. Left-click to select (per `re/notes/battlefield.md`'s selection-model
notes on this codebase's own click semantics — right-click issues a move
order, left-click selects/re-selects, matching the general Sierra-wargame
convention this project has observed elsewhere). If there are multiple
units stacked or nearby at battle start, Radford's CavBde is the one
sitting at the map position for hex 6938; the roster/unit list should also
name it directly.

**The move.** Right-click hex 6931 (column 69, row 31) as the destination
— a straight 7-step move down column 69 (6938→6937→6936→6935→6934→6933→
6932→6931). Radford's real BULL1 starting MP is 18 (`.UDT` col 15); the
real cost is 10 (dyntrace-verified, `re/notes/orders.md:1499`), so no MP
top-up is needed — this is an ordinary legal move in the original, unlike
the port's current inflated 24-MP model.

## 3. Attach + breakpoint

Find the PID (second terminal), same as the dyntrace kit:

```
pgrep -fi cwg2   # or: pgrep -fi wine, if Cwg2.exe doesn't show separately
```

Attach and **verify the base address before trusting any address in this
doc** — this binary is an old, non-relocated PE (no ASLR observed in any
prior session's dumps, which all use literal addresses successfully), but
verify anyway since this session uses `continue`, unlike the read-only kit:

```
lldb -p <PID>
(lldb) disassemble --start-address 0x414b30 --count 3
```

Expected output (matches the static objdump this recipe was built from):
```
Cwg2.exe`0x414b30:
    push   esi
    mov    ecx, 0x19
    lea    esi, [esp + 0xc]
```

If this does NOT match — STOP, do not set the breakpoint, report back
(possible relocation or a stale/mismatched binary).

Once confirmed:

```
(lldb) br set -a 0x414b30
(lldb) continue
```

`FUN_00414b30` has exactly ONE caller in the whole binary
(`re/export/callgraph.txt`: only `00414e30 00414b30`), so every hit is
genuinely from `state_ComputeHexMoveCost` — there is no risk of the
breakpoint firing from some unrelated code path.

## 4. Per-hit capture — what to read at each stop

At **0x414b30** (function entry, before the `push esi`/`push edi` that
follow), every value orders.md's #12 section names is a bare
`[esp+OFFSET]` read — no further arithmetic. This table was derived by
disassembling `FUN_00414b30` in full and matching every instruction against
the decomp's own `in_stack_XXXXXXXX` names (Ghidra normalizes those names
to "offset from ESP at function entry"; verified instruction-by-instruction,
see the citations):

**Buffer identity (fix round correction — read before the table).** The
caller allocates TWO temp buffers immediately before the call, and the six
offsets split cleanly between them. Traced from the raw disassembly, not
just the decomp: `state_ComputeHexMoveCost` sets `esi` to the master
TERRFX table row for the CURRENT resolved id at 0x415005
(`lea esi,[eax+4*eax+0x60f920]`), verified against that exact row's own id
via the assert at 0x41500c (`cmp [esi],edi`), and copies it — call this
**R1** — at `rep movsd` @0x41503c. It THEN sets `esi = 0x5020f0` (the
persistent running accumulator) and copies a second buffer — **R2** — at
`rep movsd` @0x41504d. Because R1 is allocated (and thus sits at a higher
stack address, closer to the call) *before* R2, working out each
`in_stack_` offset's home buffer relative to `FUN_00414b30`'s entry ESP
gives: **R2 (accumulator copy) spans entry_esp+0x8..+0x6c; R1 (fresh
resolved-row copy) spans entry_esp+0x6c..+0xd0.** `orders.md:1531-1533`'s
original register-trace had R1 and R2 swapped for `in_stack_00000018`/
`in_stack_0000006c` (right field name, wrong buffer) — corrected here and
in orders.md itself (§9's transcription note).

| Read at 0x414b30 | Meaning | Verified against |
|---|---|---|
| `memory read --size 4 --format d $esp+0x18` | **R2 (accumulator)'s own, PRIOR Move field** — the running total this call adds to, not the current row's Move | `mov ecx,[esp+0x20]` @414b61, `mov eax,[esp+0x20]` @414b83 (both post-push, +8) |
| `memory read --size 4 --format d $esp+0x6c` | gate operand 1 — **R1 (the current resolved TerrFxRow)'s own ID field** | `mov ecx,[esp+0x74]` @414b42 |
| `memory read --size 4 --format d $esp+0x78` | **X** — **R1's own Contig? field** (dword-idx 3 of the current row, NOT the accumulator) — the Move/Flee adjustment term, the whole unknown | `mov eax,[esp+0x80]` @414b46 |
| `memory read --size 4 --format d $esp+0xd0` | gate operand 2 — `FUN_00415680`'s return (outside both R1 and R2 — a stable slot from the outer function, unaffected by this correction) | `cmp [esp+0xd8],ecx` @414b4d |
| `memory read --size 4 --format d $esp+0x9c` | context: **R1's own field** (dword-idx 12) that always += into the accumulator regardless of the gate | `mov eax,[esp+0xa4]` @414b8f |
| `memory read --size 4 --format d $esp+0xa0` | context: **R1's own** adjacent field (dword-idx 13) | `mov ecx,[esp+0xa8]` @414b96 |

**This reframes the mechanism itself, not just two labels.** Since
`esp+0x18` is R2's own prior Move value (already cloned into the
function's local scratch at entry, before the gate runs), the write
`DAT_005021e8 = in_stack_00000018 + X` is arithmetically
`accumulatorMove_new = accumulatorMove_old + X` — the SAME
current-plus-X shape as Flee's neighboring `+=`, not a fresh-row value
discarding history. `orders.md`'s "Move is uniquely OVERWRITTEN, unlike
Flee which genuinely accumulates" framing may not hold under this
corrected trace — Move and Flee both gate on the same condition and both
add X to their OWN prior accumulator value when the gate fires. This is
still a static re-derivation (same evidentiary standing as the rest of
this section), not live-confirmed — treat it as a second thing this
session can settle, alongside X's identity and the gate. Watch `0x502100`
(§ below) across hits: if it only ever changes by `+X`/`+2` relative to
its OWN prior value and never jumps to an unrelated row's Move column,
that's confirmation live.

**No global cross-check exists for X or gate operand 1 — this is a
correction to an earlier draft of this recipe, not an omission.** R1 is a
fresh PER-ITERATION copy from the master TERRFX table (`&DAT_0060f920 +
id*0x19`), not a mirror of any persistent global — reading `0x5020f0`/
`0x5020fc` (the accumulator's OWN dword-0/dword-3) at this breakpoint
shows the accumulator's carryover from whatever the PREVIOUS iteration
left there, not X or R1's ID, and comparing the two would produce a false
contradiction at the keyboard. The one cross-check that DOES hold:

```
(lldb) memory read --size 4 --format d 0x502100     # accumulator's own Move field (dword-idx 4, +0x10) — the OUTPUT slot
```

`0x502100` (accumulator Move) is worth reading at EVERY hit even though
it's not one of the six inputs: because the copy-back loop
(`rep movsd` @41506e in the caller) writes this slot at the end of every
call, the value you see here **at hit N+1's entry** is the just-computed
"after" value from hit N — which, per the buffer correction above, should
equal hit N's own `esp+0x18` reading (its OWN prior value) plus X or 2, or
be unchanged on skip. That's how to see whether a given call actually
updated Move without single-stepping through the function.

**What "the write" looks like, for orientation (do not break here —
read-only reference only).** The gate and both write paths, disassembled,
with comments corrected for R1/R2 buffer identity:

```
414b4d: cmp dword ptr [esp+0xd8], ecx      ; gate op2 == gate op1 (R1's ID) ?
414b54: jne 0x414b75
414b56: test eax, eax                      ; X (R1's Contig?) != 0 ?
414b58: je  0x414b75
414b5a: cmp eax, 0x378                     ; X == 888 (0x378) ?
414b5f: je  0x414b7c
414b61: mov ecx,[esp+0x20]                 ; ecx = accumulator's OWN prior Move (R2, not R1)
414b65: add dword ptr [0x5021f4], eax      ; Flee accumulator += X
414b6b: add ecx, eax                       ; ecx = accumulatorMove + X
414b6d: mov dword ptr [0x5021e8], ecx      ; Move = accumulatorMove + X (an accumulation, same shape as Flee)
414b73: jmp 0x414b8f
414b75: cmp eax, 0x378
414b7a: jne 0x414b8f                       ; neither branch --> NO WRITE, Move unchanged
414b7c: add dword ptr [0x5021f4], 0x2      ; Flee accumulator += 2
414b83: mov eax,[esp+0x20]                 ; eax = accumulator's OWN prior Move (R2)
414b87: add eax, 0x2
414b8a: mov dword ptr [0x5021e8], eax      ; Move = accumulatorMove + 2 (the 0x378 fallback)
```

Three possible outcomes per call: (a) accumulate `Move += X` [gate
op1==gate op2 AND X≠0 AND X≠0x378], (b) flat `+2` fallback [X==0x378,
either path], (c) **no write at all** — Move keeps whatever the accumulator
already held [gate mismatch, X≠0x378]. §6 predicts which of these fires
for each hex on Radford's path.

## 5. The walk — order of moves, and what over-firing looks like

`state_ComputeHexMoveCost` (the sole path into this breakpoint) has **ten
callers** (`re/export/callgraph.txt`), not just the move executor:
`state_ValidateMoveOrder` (reachability-overlay probing — fires
*silently* as the mouse hovers, not just on click), `state_MoveStepLegalCost`
(floodfill reachability range), several AI functions, and
`combat_WalkMovePathSpendMp`. **Expect far more than 9 hits** if there's
any mouse movement over hexes, other units' reachability overlays, or AI
turns in between. This is normal — don't chase every hit down.

To keep the walk legible:
1. Do nothing else after loading the battle. Don't click other units,
   don't let the turn advance, don't hover over the map more than
   necessary.
2. Select Radford's CavBde, then move the mouse directly toward hex 6931
   and right-click once — don't hover step-by-step over each intermediate
   hex first if avoidable (each hover pass over the destination likely
   re-triggers the SAME probing sequence via `state_ValidateMoveOrder`,
   which is fine — repeats of the same clean pattern just corroborate the
   reading — but hovering over unrelated hexes/units in between adds noise
   you'll have to filter by eye).
3. **The X value doubles as a hit identifier.** Per §6's predictions,
   six of Radford's nine expected calls carry X=0 (plain Grass), and the
   destination combo hex contributes three more calls with X∈{0,0,2}
   (Grass, Tree, Major Road in some order). A hit with a wildly different
   X, or a `$esp+0x6c` (R1 ID) value outside the small set of terrain ids
   this path touches, is very likely a different unit's own reachability
   scan or an AI action — not part of Radford's path — and can be logged
   and set aside rather than agonized over.
4. Expect the *whole* pattern (both from hover-preview probing AND the
   real committed execution) to repeat at least twice: once for
   `state_ValidateMoveOrder`'s preview probe(s), once for
   `state_ExecuteMoveOrder`'s actual per-step walk during execution. This
   is the "path preview vs execution may fire the function multiple
   times" uncertainty flagged in the task brief — record every hit in the
   table below regardless, in order, and don't discard apparent
   duplicates; they're expected, not an error.

Record every hit, in order, in a table like:

| hit # | esp+0x18 (accumulator's prior Move) | esp+0x6c (R1's ID) | esp+0x78 (X, R1's Contig?) | esp+0xd0 (gate op2) | 0x502100 AFTER (from next hit's pre-read, or single-step) | outcome (accumulate / +2 / skip) |
|---|---|---|---|---|---|---|
| 1 | | | | | | |
| 2 | | | | | | |
| ... | | | | | | |

## 6. Expected-shape table — computed from the corpus, not guessed

Radford is class 5 (Cavalry, `SPREAD/UNITTYPE.TXT`), formation 0 (march,
his real BULL1.UDT starting value) at the moment of this move. Resolving
each destination hex's terrain (BULL1.MHX → SPREAD/TILEINFO.TXT →
SPREAD/TRANSFX.TXT, the same join `re/notes/orders.md`'s #12 section
already validated for the two path endpoints, redone here for the whole
path and cross-checked against each hex's own redundant `u2` bitmask field
— 8/8 exact matches) and then looking up TERRFX.TXT rows for (id, class=5,
formation=0):

| step | destination hex | resolved terrain id(s) | TERRFX Contig? (=X) | TERRFX Move | predicted outcome |
|---|---|---|---|---|---|
| 1 | 6937 | 1 (Grass) | 0 | 3 | **skip** (X=0) — Move stays at whatever the seed set |
| 2 | 6936 | 1 (Grass) | 0 | 3 | skip |
| 3 | 6935 | 1 (Grass) | 0 | 3 | skip |
| 4 | 6934 | 1 (Grass) | 0 | 3 | skip |
| 5 | 6933 | 1 (Grass) | 0 | 3 | skip |
| 6 | 6932 | 1 (Grass) | 0 | 3 | skip |
| 7 (combo, 3 calls) | 6931 | 1 (Grass) | 0 | 3 | skip |
| | | 7 (Major Road) | **2** | 0 | **accumulate OR skip — the one open unknown** (gate op1==op2 decides it; if it fires, Move becomes the RUNNING ACCUMULATOR's own prior value + 2, NOT Major Road's own Move column (0) + 2 — see §4's buffer correction) |
| | | 4 (Tree) | 0 | 3 | skip |

**The whole open question in GH #12 collapses to ONE call**: the Major
Road sub-id at hex 6931. Every other call in this path has X=0, which per
§4's disassembly forces the "no write" branch regardless of the gate
(`X≠0` fails before the gate is even checked) — so those calls are
predicted to leave the accumulator's Move field untouched, at whatever
`state_BuildTerrainEffects` seeded it to for that hex (predicted 3, Grass's
own Move value, if the seed is a simple single-tile lookup as orders.md's
correction describes — but this is itself unverified and worth watching).
X never equals 0x378 (888) anywhere on this path, so the flat "+2 fallback"
branch is not expected to fire at all — if it does, that directly
contradicts this table and should be recorded as-is (§8).

If the Major Road call takes the **accumulate** branch: Move becomes
`accumulatorMove + X`, where `accumulatorMove` going into this call is
whatever the combo hex's seed set it to (the Grass sub-call immediately
before it is predicted to skip, per its own X=0, so the seed value should
still be intact) — predicted `3 + 2 = 5` under the "seed = Grass's own
Move column" assumption in the paragraph above, NOT `0 + 2` (Major Road's
own row.Move is 0, but that field lives in R1 and this call never adds to
it — see §4). If it takes **skip**: Move stays at the combo hex's seed
value (predicted 3). Neither easily sums to the real 10 MP across 7 steps
by itself — that's expected; this table predicts the *shape* of what
fires, not the final port formula. Any mismatch between
predicted and observed shape (e.g. a nonzero X on a plain-Grass hex, a
gate outcome that contradicts the Contig?-column reading) is itself the
finding — record it plainly, don't fit it.

## 7. Detach + wrap

```
(lldb) br delete
(lldb) detach
(lldb) quit
```

Quit the game normally (don't force-kill Wine). This closes the one-off
exception — no further `continue`/breakpoint use is authorized after this
session ends.

Recorded values go into `re/notes/orders.md`'s existing #12 section
(`re/notes/orders.md:1479` onward), following the Stage 8 dyntrace
provenance-marker convention (cite session date, the exact hits table,
and this recipe doc). Include the 0x415056→0x414b30 address correction
in that write-up, not just here — the next reader of orders.md shouldn't
have to re-derive it from this recipe.

## 8. STOP rules

- If observed values contradict §6's predictions (e.g. a plain-Grass hex
  shows a nonzero X, or the Major Road call's gate outcome doesn't match
  either "write" or "skip" as disassembled) — **record BOTH the
  prediction and the observation**, do not adjust the prediction to fit.
  The observation is ground truth; a contradiction means the structural
  inference (Contig? = X) needs re-attack, not silent correction.
- If the breakpoint never fires during the plain move (no hits at all
  between selecting Radford and completing the move) — suspect the
  path-preview-vs-execution split behaves differently than expected, or
  that the move didn't resolve as a single 7-hex path. Try the documented
  alternate: move Radford one hex at a time (6938→6937, confirm a hit,
  then 6937→6936, etc.) instead of one long right-click to 6931.
- If `disassemble --start-address 0x414b30 --count 3` (§3) doesn't match
  the expected bytes — STOP before setting the breakpoint. Don't guess a
  relocated address.
- If anything here needs a different breakpoint than 0x414b30 to work —
  STOP and report; that would be a second correction beyond the one this
  doc already made, and needs the same sign-off treatment, not another
  silent substitution.
- §4's "accumulate, not overwrite" reframing is itself a hypothesis from
  this fix round's static re-trace, not a live-confirmed fact. If
  `0x502100`'s observed deltas don't match `+X`/`+2`/unchanged relative to
  its OWN prior value (e.g. it jumps to a value that only makes sense as
  some OTHER row's raw Move field) — record that plainly too; it would
  mean this correction needs another pass, not that the recipe's
  read-offsets are wrong (those are independently disassembly-verified).

## 9. Coordinator's post-session checklist

- [ ] Transcribe the filled hits table (§5) and the outcome verdicts into
      `re/notes/orders.md`'s #12 section, with the 0x415056→0x414b30
      correction folded in.
- [ ] Note whether §6's predictions held, partially held, or were
      contradicted — this determines how much of Task 7's cost-model port
      can lean on the Contig?-column structural inference vs. needing a
      fresh derivation.
- [ ] Notify Task 7's implementer with the observed X/gate values and the
      corrected address citation.
- [ ] Mark the Decision-4 session exception CLOSED — no further
      breakpoint/continue use is authorized without a new decision.
