# Stage 38 pins: victory points (#108 held-hex accrual and drift, #60 melee VP add, #76 board exit)

Labels: **(bytes)** = read this pass from `Cwg2.exe` with `re/export/stage15-evidence/disasm.py`
(root checkout; same file as `/Users/aaymeloglu/.wine-cwg2/drive_c/game/Cwg2.exe`, `cmp` equal);
**(prior bytes: X)** = byte-pinned in file X, not re-read; **(decomp)** = Ghidra export only;
**(corpus)** = shipped data, counted with `vp_corpus.py` (this directory) unless stated;
**(oracle save)** = files the original wrote (`iso/CWG2DATA/SAVEGAME/TUTOR1|2.*`, `~/.wine-cwg2-whq/.../recent.saf`);
**(inferred)**.

Cell record: base `0x636340`, stride `0xa8`, index `col*100+row` (column stride `0x41a0`). `+0x3c` owner
(`0x63637c`), `+0x40/+0x44` list8 (`0x636380/84`, `.MHX` field 8), `+0x50` first occupant roster index,
`+0x60` occupant count (`0x6363a0`), `+0x98/+0x9c` field-18 supply-hex flags (`0x6363d8/dc`), `+0xa4`
(`0x6363e4`). Roster base `[0x7d0fc0]`, stride `0xf8`: `+0x8c` hex, `+0x9c` supply (decomp, pins-55 §6), `+0xac` outcome,
`+0xb4` side. Columns `[0x518630]`, rows `[0x518634]`. Layout from `re/export/stage29-evidence/pins-77.md`.

Helpers in this directory: `vp_corpus.py` (MHX/SCF counts), `rsrc_string.py` (RT_STRING by id),
`scan_cell_refs.py` (linear sweep for absolute references to cell fields).

## Scope

The three issues hold together; nothing here needs a large AI or UI subsystem. Three findings change
the size or the expected deltas, and Andy should see them before the plan:

1. **The `.SCF` `VP=` seed is unported and sits under every grade** (§4). 208 of 213 scenarios seed a
   non-zero VP pair (corpus), and the port starts both sides at 0. Porting #108 without the seed leaves
   every grade wrong. It is a few lines (`buildBattleState`), but every endgame grade in every grind
   changes. Treat it as part of #108.
2. **The board exit has no AI half** (§6). The AI move path asks modal `0x76` like a human move, and the
   AI auto-answer for `0x76` is 7 (No) (`477816`, bytes). So the AI never exits the board, and #76 needs
   no AI work. It does need a human yes/no modal on the move path, a "left the roster" state, and
   no undo after an exit. `00494750` in the exit is a no-op (§6.4), so there is no supply return to port.
3. **Two report rows read VP quantities the port lacks** (§4.3): the mid-battle "Value of Controlled
   Victory Hexes" is a live scan (`00430c70`), and the endgame "Victory Points from Victory Hexes" is a
   third accumulator `[0x7d0fb8]` (accrual only). Both are small, and both are needed for the report
   to agree with the VP the stage makes right. Suggested as in-scope; can be cut to an issue.

Smallest viable cut, if the stage must shrink: (a) #108 with the seed, the drift, the mutable list8
and removal of the per-step award (#76 part 2); (b) #60, which needs the mutable list8 from (a);
(c) the board exit (#76 part 1) as its own lane or deferred, since only a human answering Yes reaches it.

Out-of-scope findings are issue drafts at the end (the AI's `orig_VP` strategy hint is the big one).

## 0. Headline findings

1. `0045ab90` runs once at startup (WinMain `43475c` → `004a0c60` → `4a0dc1`) and reads six `[main]` keys from
   `<cwd>\civilwar.ini`. Creation values are **halved** at load: shipped 10/20 → 5 (level 3) / 10 (otherwise).
   `VP_hold` is stored as float `0.05 × 0.5 = 0.025f` at `[0x5811a8]`. Missing INI or key → 0 everywhere.
2. `0045a8a0(side)` has exactly one caller, `4bf7bf` in `004bf710`, behind `[0x4ed160] == 0`; the load-time
   re-runs set `[0x4ed160] = 1` first, so **load never accrues**. It runs for the ending side, after the
   ending side's arrivals and **before** the phase flip and `state_CheckBattleEnd`.
3. For each cell with field-18 pair 0 (column-major), it calls the drift `0045a960(col,row,side)` first, then,
   if owner == side, adds the **post-drift** `list8[side]` to three int32 accumulators: `[0x7d0fb0]`
   (victory_pts, grade), `[0x4ec1a4]` (the `.SCF` `VP=` field) and `[0x7d0fb8]` (pts_from_VPs).
4. Drift, day only (TURNTIME column 2 == 0; dawn/dusk 2/3 and night 1 skip), owned (owner != 2), `list8`
   sum > 0: with an enemy first-occupant within hex distance 5, the owner's own slot gains
   `min(5, ceilAway(v × 0.025f))` and becomes 50 if that slot's new value passes 100 (the slot, not the pair's sum: `45aa1c..45aa25`); with no enemy near, both slots
   lose 1, floored at 0. Only hexes the ending side owns change. Exact rounding matters: v = 40 gives +2, not 1.
5. `.SCF` `VP=a,b` is parsed into `[0x4ec1a4]` (struct `+0x84c`, `472241`), and the loader copies it into
   `[0x7d0fb0]` (`405512..405522`) after zeroing `0x7d0f70..0x7d0fbf` (so `[0x7d0fb8]` starts 0). The port
   parses `VP` (`ScenarioInfo::vp`) and never uses it.
6. `[0x4ec1a4]` and `[0x7d0fb0]` have the same battle-time writers (accrual, exit, combat VP); they are equal
   all battle (oracle saves: `VP=197,271` = `victory_pts=197,271`). `[0x7d0fb8]` is accrual only.
7. Report: the endgame VP-hex row is label 666 over `[0x7d0fb8]`; the mid-battle row (phase `0x3dc`) is label
   650 over `00430c70(side)`, a live sum of `list8[side]` over own non-supply VP hexes. The port shows
   `vpAccrued` and `vpHexValue` there.
8. `0045a7b0(targetHex)` is called once per melee (four tails, after `0040c920`, before `00462190`). Non-supply
   hexes only. VP hex (sum > 0): both slots += 3 (level 3) or 6, then a cap with an **original bug**: a slot-1
   overflow writes 100 into slot 0 (`45a84e`). Otherwise `+0xa4`++ and at exactly 3 both slots = 5 / 10.
   No accumulator write. The test is the scenario `level=` (`[0x4ec18c]`), not a unit field.
9. Cell `+0xa4` is `.MHX` **field 20** (loader `41420a`, writer case 0x14). The original's save writes the grid
   back with fields 7, 8 and 20, so list8, owner and the attack counter persist. The shipped TUTOR2 save shows it:
   hex 1904 went from `0,0` to `10,10` with field 20 = 3 (oracle save).
10. Board exit: final hex == destination (and the move not stopped by the ZOC-to-ZOC rule), cell `list8[side] != 0`,
    field-18 `[side] != 0`, unit `+0xac == 0`,
    modal `0x76` (string 406, "%d" = `list8[side]` of that hex) answered 6. Human and AI moves both pass
    `param_4 = 0`. Flee and retreat pass 1, so they never reach the modal. AI turn → auto-answer 7.
11. `0044cfa0` adds `list8[side]` to `[0x4ec1a4]` and `[0x7d0fb0]` only (not `[0x7d0fb8]`), calls
    `00494750(unit, supply, 0, 1, 0)` which **changes nothing**, then deletes the unit (`0046c670`). It writes
    no loss tally.
12. `'E'` is queued, not applied in place: `input_SubmitCommand` enqueues it (`44bcbb` → `0044b930`), and the
    dispatcher `0044bd20` (re-entry guard `[0x4f2810]`, `44bd26`) applies it on its next loop turn, after the `'M'`
    apply has returned. The `'M'` tail therefore still sees the moving unit; the exit deletes it afterwards.
13. Battle-time writers of list8: `0045a7b0`, `0045a960` only (plus the editor). Of `+0xa4`: `0045a7b0` only.

## 1. `0045ab90`: the Civilwar.ini VP constants

| key (string addr) | store | transform | shipped | label |
|---|---|---|---|---|
| `VP_attacks_to_create` (`4f3f60`) | `[0x581190]` `45abc4` | `atoi` | 3 | (bytes) |
| `VP_attack_regiment` (`4f3f44`) | `[0x581194]` `45abf3` | `atoi` | 3 | (bytes) |
| `VP_attack_brigade` (`4f3f30`) | `[0x581198]` `45ac22` | `atoi` | 6 | (bytes) |
| `VP_creation_regiment` (`4f3f18`) | `[0x5811a0]` `45ac51` | `atoi`, then `/2` (`45acb5..45acc6`, `cdq; sub; sar 1`) | 10 → 5 | (bytes) |
| `VP_creation_brigade` (`4f3f04`) | `[0x58119c]` `45ac80` | `atoi`, then `/2` (`45accb..45ace0`) | 20 → 10 | (bytes) |
| `VP_hold` (`4f3efc`) | `[0x5811a8]` float | `atof` (`4df880`), `fst` (`45acac`), `fmul [0x4ea1a0]` (= 0.5f), `fstp` (`45acd1`) | .05 → 0.025f | (bytes) |

- All six: `GetPrivateProfileStringA("main", key, "error", buf, 0x50, 0x4ec838)` (`[0x7e15d8]`, section `4f3f58`
  = "main", default `4ee1c0` = "error") (bytes). A missing INI or key yields "error" → `atoi` 0 / `atof` 0.0
  (inferred, CRT semantics). Then: no creation ever (counter never equals 0 after an increment), attack adds 0,
  drift increment 0. The caps (§5 at 100, §3 the >100 → 50) still run.
- The path `0x4ec838` is built by `00486b50`: `004e01e0(0x4ec838, 100)` then appends `"\civilwar.ini"` (`4f9b24`)
  (bytes `486b78..486bac`). `004e01e0` → `004e0200(0, buf, 100)` reads as `_getcwd` (decomp, inferred). So the INI is
  the **current working directory's**, the same place `aiprefs.txt`'s bare `fopen` resolves (port: `paths.execDir`).
- Call chain: WinMain `00434740` → `434752 call 00486b50` (path), `43475c call 004a0c60` (bytes). `004a0c60` reads the
  six path keys from the same INI (`4a0c62..4a0d26`), then `4a0dc1 call 0045ab90` (bytes). Sole xref of `0045ab90`
  is `4a0dc1` (bytes). So: **once per process**, not per scenario.
- Shipped `[main]` values are the same in `gamefiles/WIN95/Civilwar.ini`, `gamefiles/WIN31/Civilwar.ini` and the
  wine install (corpus; the files differ only in the path keys). The same INI also carries
  `VictoryWeightP1=10`, `VictoryWeightP2=12` (not read by `0045ab90`; unpinned).

## 2. `0045a8a0(side)`: per-half held-hex accrual

- **Caller.** Only `4bf7bf` (bytes, `--xref`). In `004bf710`: `4bf7b0 cmp [0x4ed160],0; jne 4bf7c7`, then
  `4bf7b9 push [0x5f3164]` (g_CurrentPlayer, the side whose half is ending) (bytes). It follows the ending
  side's per-unit loop and `004c0070` arrivals (decomp) and precedes `4bf7c7 cmp [0x5f3dc0],0x3a0`, i.e. the
  flip, `turn++`, `g_TurnScheduleIndex++`, and `state_CheckBattleEnd` in the `0x3a1` arm (bytes; arms from decomp).
  So the last half's accrual counts in the grade, and the drift reads the schedule row of the half that is ending.
- **No load-time accrual.** The three load re-runs set `[0x4ed160] = 1` before calling `004bf710`
  (`405652` then `40567c`; `405b13`, `40c5ab` per `re/notes/orders.md` "Stage 23"/line 3246) (bytes for 405652/40567c).
  `46c810` (unit delete empties a side) also sets it to 1 before its nested call (bytes `46c810..46c81c`). The other
  sites, by enclosing function (`callgraph.txt`): `44d16b` in `0044d0e0` ('T' apply), `477373` in `00476e60` (AI
  executor), `4b6e89` in `004b6cd0`, `4b702d` in `004b6f00`, `4c214b` in `004c1ff0`, `4c47e3` in `004c4050`
  (state_AdvanceTurnLocal), and `4c0006` in `004bf710` itself (bytes for the sites; roles decomp). With
  `[0x4ed160] == 0` each accrues once.
- **A skipped half accrues too.** At the end of `004bf710`, when the new side has no opening unit
  (`4bffe0 cmp [0x5e1730], -1; jne`), it shows notice `0x66` and calls `004bf710(-1)` again (`4bffe9..4c0006`).
  `[0x5e1730]` is the selected unit, set from `00449cb0`'s opening-unit pick (`4bff05 call 00449cb0`,
  `4bff0d..4bff12` copies `[0x5863e0]` into it), not a move queue (bytes). With `[0x4ed160] == 0` that nested call
  accrues and drifts for the side whose half was skipped.
  **Port (Stage 38 lane B):** no auto-skip. When nothing is selectable at a half start,
  `BattleScreen::selectFirstPlayerUnit` only clears the selection; there is no notice and no nested advance. The VP
  effect is nil: the empty half still ends once, through `finishEndTurn` → `closeHalf`, at the same schedule row the
  nested call would read, so it accrues and drifts exactly once either way.
- **Loop** (bytes `45a8a3..45a948`): col `0..[0x518630)-1` outer, row `0..[0x518634)-1` inner (`jl`, exclusive).
  Per cell: `[+0x98] + [+0x9c] != 0` → skip (`45a8e5..45a8ea`). Else `call 0045a960(col, row, side)` (`45a8f3`), then
  owner `[+0x3c] == side` (`45a8fb cmp [ebx-0x60], edi`) → `eax = list8[side]` read **after** the call (`45a900`) and
  `add [side*4 + 0x7d0fb0]`, `add [side*4 + 0x4ec1a4]`, `add [side*4 + 0x7d0fb8]` (`45a903`, `45a90a`, `45a911`).
  int32 adds, no rounding, no sign or list8 gate (a zero-value owned hex adds 0).
- Owner 2 never equals a side, so unowned hexes never accrue.

## 3. `0045a960(col, row, side)` and `0045aa70(owner, col, row, radius)`: drift

`0045a960` (bytes `45a960..45aa67`):
1. Day test: `[0x5e0624]` (g_TurnScheduleIndex) → `cmp [idx*0x14 + 0x7d0d20], 0; jne return` (`45a963..45a977`).
   That dword is TURNTIME.TXT column 2: 0 for 7:00..18:30, 1 night, 2 at 6:00, 3 at 19:00 (corpus,
   `SPREAD/TURNTIME.TXT`). Only 0 passes; dawn and dusk do not.
2. Field-18 pair `!= 0` → return (`45a9a1..45a9ae`); owner `== 2` → return (`45a9b4..45a9bd`);
   `list8[0] + list8[1] <= 0` → return (`45a9c9..45a9d3`).
3. `0045aa70(owner, col, row, 5)` (`45a9d9..45a9de`; `eax` = owner from `45a9b4`).
4. Non-zero (enemy near): for slot `i` in 0,1: only when `i == side` **and** owner `== side` (`45a9f0`, `45a9f4`):
   `inc = 00475280((double)(list8[i] × [0x5811a8]))` (`fild; fmul dword; fstp qword`, `45a9fc..45aa0a`),
   `inc = min(inc, 5)` (`45aa12 cmp eax,5; jle`), `list8[i] += inc`; if the new `list8[i]` `> 100` (`45aa1c add eax,[edi]; mov [edi],eax; cmp eax,0x64`, the slot, not the sum) → `list8[i] = 50`
   (`45aa20..45aa25`). Return.
5. Zero (no enemy near): owner `== side` (`45aa40`) → both slots: `v -= 1`, negative → 0 (`45aa4d..45aa54`, `jns`).
   Owner `!= side` → nothing.

So only hexes owned by the ending side change, and only its own slot grows.

`00475280(x)` (bytes `475280..4752a2`): `x >= 0` → `__ftol(x + 0.999999999)`, else `__ftol(x - 0.999999999)`
(constant `[0x4ea3f8]` = 0.999999999; `__ftol` `4df1c8` sets RC = truncate, `4df1d7 or ah,0xc`). A ceiling away
from zero with a 1e-9 slack. It is **not** `roundHalfAway` (`00475250`).

Exact arithmetic: `[0x5811a8]` = float(0.025) = 0.025000000372529… The product `v × 0.025000000372529` exceeds an
integer by ~1.5e-8 at v = 40k, more than the 1e-9 slack, so v = 40, 80, 120, … get one more than
`v × 0.025` in double would give: 0 → 0, 1..39 → 1, 40..79 → 2, 80..119 → 3, 120..159 → 4, ≥ 160 → 5 (cap)
(script check over v in −300..1000; double and exact agree, so x87 precision mode does not matter) (inferred
from bytes, computed). A port must multiply by `double(0.025f)`.

`0045aa70` (bytes `45aa70..45ab8d`): box `[col-r, col+r] × [row-r, row+r]` clamped to `[0, cols-1] × [0, rows-1]`,
col outer, row inner. Per cell: occupant count `[+0x60] > 0` (`45ab22`), `00434100(c', r', col, row) <= r`
(`45ab30..45ab3c`, signed), and the **first occupant's** side `roster[[cell+0x50]].+0xb4 != owner` (`45ab3e..45ab59`)
→ return 1. Else 0. No routed, MP, or arrival filter: any on-board unit counts (pending reinforcements are not in a
cell). `00434100` on raw (col,row) pairs is the port's `colRowDistance` (`rules/los.cpp`).

## 4. The VP accumulators, the seed, and the report

### 4.1 Globals and every reference (bytes, `--xref`)

| global | name / save key | writers | readers |
|---|---|---|---|
| `0x7d0fb0/b4` | g_BattleVpBySide, `victory_pts=` | load copy `40551d/405522`, `4059d5/da`; accrual `45a903`; exit `44d045`; combat VP `46248e`, `4626dc` (in `00462190`) | grade `00430da4..`, campaign `00430f89`, report "Victory Points" `430a42..430a6a`, save `40a736..40a750` |
| `0x4ec1a4/a8` | `.SCF`/`.SAF` `VP=` (struct `0x4eb958+0x84c`) | `.SCF` parse `472241`; accrual `45a90a`; exit `44d02b`; combat VP `46247e`, `4626cc`; editor `00470c..00471` | load copies `405512`, `40572e` (→ `0x7d24f0`), `4059ca`, `405bbb`; AI `43afc3..43afe0` |
| `0x7d0fb8/bc` | `pts_from_VPs=` | zeroed at load (`4054fc..405510` `rep stosd` 0x14 dwords from `0x7d0f70`; also `4059c8`); accrual `45a911`; `.SAF` read `40b45e` | report endgame row `430a2c..430a31`; save `40a7c1..40a7db` |
| `0x7d24f0/f4` | `orig_VP=` | load copy of `[0x4ec1a4]` `405739/73e`, `405bcd`; `.SAF` read `40ac1f` | save `40a0c5`; AI hint `43af88..43afaa` (issue draft 1) |

Save-key strings: `victory_pts=` `4ed770`, `pts_from_VPs=` `4ed760`, `orig_VP=` `4ed834`, format `%d,%d\n` `4ed954` (bytes).

**`[0x4ec1a4]` and `[0x7d0fb0]` are always equal in battle**: they have the same writer sites and the load sets one
from the other (bytes, table). That accrual and exit add the same register to both is bytes; the combat-VP pair
(`46247e`/`46248e`) uses two `00475250` calls whose operands were not compared, so equality there rests on the saves
(oracle save). Oracle saves agree: TUTOR2 `VP=197,271`, `victory_pts=197,271`,
`pts_from_VPs=226,0`, `orig_VP=0,200`; TUTOR1 (turn 1) `VP=200,300 = orig_VP = victory_pts`, `pts_from_VPs=0,0`;
`recent.saf` (2VICKS1, turn 1) `orig_VP=200,0`, `VP = victory_pts = 200,1` (oracle save).

Port mapping: `vpAccrued` ↔ `[0x7d0fb0]` (grade, "Victory Points"); `vpHexValue` ↔ `[0x4ec1a4]` (equal to it).
**The port lacks** `[0x7d0fb8]` (accrual-only total), the `00430c70` live value, and `[0x7d24f0]`.

### 4.2 The `.SCF` `VP=` seed

- `loader_ReadScfMetadata` `00471f80`: key `"VP="` (`4ed948`, 3-char `repe cmpsb` at `472215..472221`); for field
  `i` = 0,1: `00475560(value, ',', i)` stored at `[ebp + (i+1)*4 + 0x848]` = struct `+0x84c/+0x850` (`47222e..47224b`)
  (bytes). The struct base passed by the loader is `0x4eb958` (prior bytes: `re/notes/battlefield.md` "CORRECTION
  (Stage 15 T1)"), so `VP=a,b` → `[0x4ec1a4] = a`, `[0x4ec1a8] = b`.
- `00405080` (and `004057a0` the same at `4059c8..4059da`): `rep stosd` zeroes `0x7d0f70..0x7d0fbf` (`4054fc..405510`),
  then `[0x7d0fb0/b4] = [0x4ec1a4/a8]` (`405512..405522`) (bytes). Side order is [Confederate, Union]
  (`docs/formats/scf.md`).
- Port: `ScenarioInfo::vp` is parsed (`gamedata/scenario.cpp`); nothing reads it (grep). `buildBattleState` leaves
  `vpAccrued`/`vpHexValue` at 0.
- Corpus: 213 `.SCF`, 208 with a non-zero `VP=`, 22 with both non-zero; most common `200,0` (33), `0,200` (24),
  `0,300` (19). BULL1 `VP=0,200`.

### 4.3 Report rows (`004306e0`)

- VP-hex row label: phase `== 0x3dc` → `[0x5e1234]` (cache slot 481 ← resource 650 "Value of Controlled Victory
  Hexes", `41c44f`), else `[0x5e1270]` (slot 496 ← resource 666 "Victory Points from Victory Hexes", `41c55d`)
  (bytes `43086c..430875`; resource text via `rsrc_string.py`). Value: phase `== 0x3dc` → `[esp+0x44/0x48]` =
  `00430c70(0)`, `00430c70(1)` (`4306ec..4306fd`); else `[0x7d0fb8/bc]` (`430a00..430a31`) (bytes).
- "Victory Points" (230) is `[0x7d0fb0/b4]` in both phases (`430a42..430a6a`) (bytes).
- `00430c70(side)` (bytes `430c70..430cf7`): sum over all cells of `list8[side]` where `list8[0]+list8[1] > 0`,
  field-18 pair `<= 0`, and owner `== side`. Unowned (2) never counts.
- Phase `0x3dc` = the mid-battle report (inferred: label 650 is what `re/notes/gameplay.md` §5 shows on the
  mid-battle casualty report; 666 on the endgame one). BULL1 turn-5 capture: "Victory Points" 129/275 with seed
  0/200 (corpus observation), consistent with the seed.

## 5. `0045a7b0(hexId)`: melee VP add (#60)

Bytes `45a7b0..45a895`:
1. `00475530(hexId, &col, &row)` (util_HexIdToColRow) (`45a7c2`); cell = `col*100 + row`.
2. Field-18 pair `!= 0` → return (`45a7e8..45a7f5`).
3. `list8[0] + list8[1] > 0` (`45a7fb..45a80b`):
   - `add = ([0x4ec18c] == 3) ? [0x581194] : [0x581198]` (`45a80d..45a81e`): level 3 → `VP_attack_regiment` 3,
     else `VP_attack_brigade` 6.
   - `list8[0] += add`; `> 100` → `list8[0] = 100` (`45a824..45a831`).
   - `list8[1] += add`; `> 100` → **`list8[0] = 100`**, return (`45a83b..45a85b`). The slot-1 overflow writes slot 0
     and leaves slot 1 above 100. Copy-paste bug in the original (inferred); needs a ruling (§10).
4. Otherwise: `+0xa4 += 1` (`45a85c..45a863`); `== [0x581190]` (exact `cmp; jne`, `45a869`) →
   `v = ([0x4ec18c] == 3) ? [0x5811a0] : [0x58119c]` (5 / 10), `list8[0] = list8[1] = v` (`45a871..45a88c`).
   After creation the sum is > 0, so the counter never moves again.
- Regiment-vs-brigade is the scenario `level=` key `[0x4ec18c]` (prior bytes: battlefield.md "CORRECTION (Stage 15
  T1)"; corpus 68 files level 3, 147 level 2). Port: `BattleState::scenarioLevel`. Not a unit field.
- Both sides' slots get the same amount. **No accumulator is written** (only `+0x40`, `+0x44`, `+0xa4`; bytes).
- Callers: `48b704`, `48c2fd`, `48d09c`, `48dcb1` only (bytes). The argument is `[0x519e70]`, the attack's target hex
  (`48b6fe` etc.) (bytes). Each sits in a wrapper tail: `00404260`; L == 1 → `0040c920(tgt)`; **`0045a7b0(tgt)`**;
  `00462190(0)`; `0048f7a0`; `00496e00(0x1d…)` (bytes for the order at all four; table in `re/notes/combat.md`
  "Stage 16 T4", step 20). The exchange-1 tails (`48b704`, `48d09c`) run when L != 0, the exchange-2 tails
  (`48c2fd`, `48dcb1`) after exchange 2, so every melee and Charge calls it once (inferred from the tail structure).
  Ranged attacks never call it.
- Port: `rules/melee_resolution.cpp` `resolveMeleeAttack`, right after `stripAbatisAt` (the `0040c920` step) and
  before `reportFirepowerSums` (`0048f7a0`). Nothing between `0045a7b0` and the end of the attack reads list8.

## 6. The board exit ('E', modal `0x76`) (#76)

### 6.1 Gates in `0045c1e0` (bytes `45c960..45cb26`)

- The test at `45c975` (step hex `[esp+0x3c]` `==` destination `param_2`, `jne 45ca62`): the final hex. Both
  owner-write paths reach it (`45c7b1` → `45c817`/`45c824`; `45c951` falls through) (bytes).
- ~~**ZOC stop skips it.**~~ **CORRECTED (Stage 38 lane C review, bytes): there is no ZOC stop before the
  offer.** The original reading: `[esp+0x18]` is set to 1 (`45c575`) when `param_5 == 0` (`45c52f`) and both the
  step's from-hex and the destination are ZOC hexes (`0045d7c0` at `45c547`, `45c569`), and flag `!= 0` jumps to
  `45cad1` / `45cade` past the `45c975` test (`45c7c0..45c7cf`, `45c960..45c96f`). Two misreads:
  (a) `45c455 mov [esp+0x634], ecx`, with one push outstanding, overwrites the `param_2` slot with the step's
  to-hex, so the second `0045d7c0` (`45c553` / `45c569`) tests the step's to-hex, not the destination;
  (b) `45c6ef` / `45c88d mov [esp+0x2c], eax` run right after `call 0045cdd0` with five pushes outstanding, so
  they store into the flag slot `[esp+0x18]`. `0045cdd0` returns `FUN_0045d0c0()` on a straight line, and
  `0045d0c0` ends `45d0ee xor eax, eax`: the flag is always 0 at `45c7c0` / `45c960`, and `45cad1` / `45cade`
  never run. The flag's only live effect is `45c584..45c5a9`: a ZOC-to-ZOC step with less than full MP is
  refused, which the port's move preview already refuses. So every move that lands on the hex reaches `45c975`.
- Edge (reviewer, not ported): `45c5af..45c5d2` sends a refused step straight to `45c975` without moving the
  unit, so the original could ask for a unit that is not on the destination, and on Yes award the `list8` of
  the hex it is actually on (`44cfe2`, `+0x8c`). Unreachable in the port: the preview refuses that path, so
  no move is executed.
- `list8[side] != 0` at that cell (`45c9b0`), field-18 `[side] != 0` (`45c9bd`), unit `+0xac == 0` (`45c9ca`).
  `side` = the mover's `+0xb4` (`45c9a7`).
- Then `004af080(unit, param_4 ? 2 : 0)` (audio_StopUnitSfx, presentation) (`45c9d7..45c9ed`).
- `004ddfa0(0x5f2950, [0x5e1178], list8[side])` (`45ca1a..45ca2d`): sprintf of cache slot `0x1b2`, which `41c101`
  fills from resource **406** "Do you wish to exit the board for %d victory points?" (`push 0x1b2; push 0x196`)
  (bytes; text via `rsrc_string.py`). The `%d` is the same `list8[side]` the handler awards.
- `param_4 == 0` (`45ca35`) → `00483e50(0x76, 3, 4, "", buf)` (`45ca3f..45ca4f`); else the answer stays 7
  (`45c9df mov esi,7`). Answer `== 6` → `45caf3 0044c260(&rec, unit, 1)`, submit (`45cb1e 0044bbd0`), return 1 at
  once (`45cb26`), skipping the move tail (`4b0850` voice, `461020` empty, `47b610` redraw; presentation).

### 6.2 Who reaches the modal

| caller | args `(unit, dest, p3, p4, p5, &out)` | label |
|---|---|---|
| `44d55f` in `0044d4e0` ('M' apply) | `(unit, dest, 0, 0, 0, &out)`, `ebx` = 0 | (bytes) |
| `44d78b` in `0044d710` (retreat) | `(unit, dest, 0, 1, 1, &out)` | (bytes) |
| `497d68` in `00497760` (flee) | `(unit, dest, 0, 1, 0, &out)` | (bytes) |

`0044c130` ('M' builder) is called by the human paths `004161e0`, `00416c10` and by the AI executor `00476e60`
(callgraph, decomp), so **AI moves also pass `param_4 = 0`** and ask the modal.

Audience 3 on an AI game's AI turn is answered by `00477660`, not shown (prior bytes: `re/notes/combat.md`
"`00483e50` audience 3", `483f55`, `4841e7`). `00477660` case `0x76`: jump table `0x477828` entry → `477816
mov esi,7` (bytes). **The AI always declines; the AI never exits the board.** A human sees the modal on the human's
own moves (AI game) and on both sides' moves (no AI; `[0x5e069c] == 0`, shown at `483fe7`, prior bytes). Side effect
of the AI answer: `00477660` sets `g_AiOrderResult [0x4fd4d8] = -1` at entry (`477665`) (bytes); the AI executor
initialises it to -1 as well (`re/notes/ai.md` line 78), so likely inert (inferred).

### 6.3 `0044c260` and `0044cfa0`

- Builder (bytes `44c260..44c2b2`): tag `0x45` at `[0x503000]`, byte `+3` = 2 (0 only when `param_3 == 0`; the caller
  passes 1), `+4` = unit, `+8` = tick (`[0x7e16cc]`), `+0xc` = unit; copies 0x19 dwords to `param_1`. Byte 3 = 2 is the
  non-undoable mark (prior: `re/notes/orders.md` lines 189-210). `input_SubmitCommand` flushes a pending undo
  snapshot first (decomp `0044bbd0`).
- Handler (bytes `44cfa0..44d0df`), in order:
  1. `[0x4f278c] = 1` (busy flag); `[0x5e1730]` = unit.
  2. `00475530(unit.+0x8c)` → cell; `[0x4ec1a4 + side*4] += list8[side]` (`44d024..44d02b`),
     `[0x7d0fb0 + side*4] += list8[side]` (`44d03e..44d045`). **Not** `[0x7d0fb8]`. The value is the cell's live
     list8 (melee and drift may have changed it). Negative values subtract (exit hexes are often negative, pins-55).
  3. `00494750(unit, unit.+0x9c, 0, 1, 0)` (`44d022..44d054`): see 6.4, no effect.
  4. `0044a3e0()` → `[0x5e1730]` (next queued unit); equal to the unit → -1 (`44d05c..44d06a`).
  5. `0046c670(unit)` (`44d075`): delete (prior bytes: pins-55 §0; the side-empty tail `46c810` is ported per #83).
  6. `00449cb0(side)` (`44d07e`); next unit valid → `004175e0(-1, next)` and `004b7660(next.hex, next)`; else
     `00455050(1)`. `[0x4f278c] = 0`.

### 6.4 `00494750(unit, a2, a3, a4, a5)` with `(unit, supply, 0, 1, 0)` is a no-op

Bytes `494750..49486e`: `ecx = (unit.side < 1)` (the other side's index, `49476a..494773`). `a3 != 0` gates the only
pool write (`494775 cmp [esp+0x1c],ebx; je 4947d5`): `a3` = 0, skipped. Then `switch(a4 - 1)` via table `0x494870`
= `{494861, 4947ee, 494818, 494845}`: `a4` = 1 → `494861` with `ebx` = 0 → `add [0x7d0fa8 + ecx*4], 0`. Nothing
changes. Stage 28's "supply back to the pool" (pins-55 §6, decomp reading) is **wrong**; the decomp misreads the
function as `__fastcall`, shifting the parameters.

### 6.5 Classification of `0044cfa0`'s callees

| callee | what | kind |
|---|---|---|
| `00475530` | util_HexIdToColRow | pure |
| `00494750` | supply pools; no-op with these args (6.4) | none |
| `0044a3e0` | state_NextQueuedUnit: next unit for selection | UI / selection |
| `0046c670` | roster delete: org `+0xe0/+0xe4=1/+0x8c = men` (`004ae1d0`), AI index fix-up (`004a7890`), roster shift, `00408b70`, occupancy rebuild `00412b90`, `00449cb0`, side-empty → `[0x4ed160]=1` + `004bf710(0)` | **state** (decomp; tail prior bytes) |
| `00449cb0` | rebuilds g_MoveOrderQueue (HQ next-unit queue) for a side | UI / selection |
| `004175e0` | input_SelectUnitAndSync | UI / selection |
| `004b7660` | scroll the view to a hex / unit | presentation |
| `00455050` | `SendMessage(0x501)` to a window | presentation |

### 6.6 Roster deletion, casualties and reports

`0044cfa0` writes no loss tally; the report rows read the `0x7d0f70..` accumulators, not the roster (`004306e0`,
decomp), so an exited unit is not a casualty. `0046c670` → `004ae1d0` stores the unit's men in its org record
`+0x8c` with `+0xe4 = 1` (decomp): campaign carry-over keeps them (issue draft 3). Roster-wide readers lose the unit
(AI `menRatio` `0043b250`, side-has-units `004c08b0`). The side-empty test after the delete inherits deviation 2
(`re/notes/deviations.md`).

### 6.7 When `'E'` is applied

`0044bbd0` does not dispatch: with `[0x4f2784]` (1 from `4a0d71`) it calls `input_EnqueueCommand` `0044b930`
(`44bcaa..44bcbb`) (bytes). The dispatcher `0044bd20` guards re-entry (`44bd26 cmp [0x4f2810],0`, `44bd3f` set 1) and
loops dequeue → dispatch (`44bd56 call 0044bac0`) (bytes; loop shape decomp). So `'E'` runs after the `'M'` apply
returns. That tail (`44d567..44d5c0`: `00467c80(unit, 99999, 0, 0x10)` history, `0045cc40(dest)`, `004b9420` redraw,
`0044a670(unit)` and maybe MP ← 0) acts on the exiting unit while it is still in the roster (bytes). Order for the
port: move, the move's tail, then the exit. Same for the AI path, though it never answers Yes.

## 7. Other writers of list8 and `+0xa4`; saves

`scan_cell_refs.py 636380 636384 6363e4` (absolute-displacement sweep; pointer-relative writers are not covered,
so this is not exhaustive) (bytes):

| site | function | writes | battle? |
|---|---|---|---|
| `413fdc` | loader `00413d10` case 8 | list8 from `.MHX` field 8 | load |
| `41420a` | loader case 0x14 | `+0xa4` from `.MHX` **field 20** (`docs/formats/mhx.md` `u20`) | load |
| `45a826..45a88c` | `0045a7b0` | list8, `+0xa4` | yes (melee) |
| `45a9c3` (lea) → `45aa1e`, `45aa25`, `45aa50`, `45aa54` | `0045a960` | list8 | yes (drift) |
| `45b565`, `45b59c` | `0045b4f0` (VP dialog `ui_VictoryPointsDlgProc`) | list8 | editor |
| `45b7fe` (lea) → `45b805`, `45b80b` | `0045b7e0`: clears list8 and field 18 | editor (map-tool case 3, `004159f0`, decomp) |

Readers via lea only: `00430c70` (report), `0043b2f0` (AI ratio), `0045a8a0` (accrual). The exit handler reads list8
by absolute index (`44d024`, `44d03e`).

**Saves persist them.** `save_WriteMhxHexGrid` `004142b0` writes field 7 from `+0x3c`, field 8 from `+0x40/+0x44`
and field 20 from `+0xa4` (decomp: `pbVar6 = cell+4`, cases 7, 8, 0x14). Corroborated by the oracle save:
`SAVEGAME/TUTOR2.MHX` (KERNH, level 3) against `SCENARIO/KERNH.MHX`: hex 1904 `0,0`/f20 0 → `10,10`/f20 3; hex 1810
`15,5` → `18,7`; 2014 `15,3` → `19,5`; 2217 `5,5` → `1,0`; field 20 is 0 in all 213 scenario files and 7 cells of
TUTOR2.MHX are 1..3 (oracle save, corpus). Each change fits §3 and §5 (e.g. 1810: +3 both, −1 both, +1 slot 0), but
1904 at level 3 needs a creation of 5 plus later changes, not a direct 10 (open question 3).

## 8. Corpus (213 scenario `.MHX`, `vp_corpus.py`)

- 1,759 non-supply cells with a non-zero list8, in 209 scenarios; 937 field-18 cells (excluded from accrual,
  drift and melee). No negative slot on a non-supply cell; 10 cells with exactly one zero slot; 1,552 with two
  unequal non-zero slots; 10 cells with a slot > 100 (110, 6×200, 2×250, 2×300). Those 10 drop to 50 on the
  first day half their owner ends with an enemy within 5 (§3 step 4), and to 100 / the slot-0 quirk on a melee.
- Initial owner (field 7) of those cells: 717 side 0, 676 side 1, 366 unowned.
- Per-half accrual at load ownership, largest: CROSS3 285/25, TUTORIAL 0/250, CROSS1 226/10; BULL1 45/31.
- Exit gates (field 8 and field 18 for the same side): 908 pairs, all 215 files (prior corpus: pins-55 §6).

## 9. Port map (sites that change; no plan)

| behaviour | port site |
|---|---|
| Mutable per-hex list8 and the `+0xa4` counter (sparse overrides of `MapHex::list8`) | `rules/battle_state.h` `BattleState` (next to `vpOwner`) |
| Every list8 reader switches to the live value | `rules/ai_planner.cpp` (`vpValueOf`, `vpHexRatio`, scorer, objective scans), `battle/map_renderer.cpp` flag gate, the exit gate, the report scan |
| `.SCF` `VP=` seed into both accumulators | `rules/battle_state.cpp` `buildBattleState` |
| `pts_from_VPs` accumulator `[0x7d0fb8]` | `rules/battle_state.h` (new member), zero at build |
| Accrual + drift `0045a8a0`/`0045a960`/`0045aa70` | `rules/turn.cpp` (new function, called once per half for the ending side, after step 1's arrivals) |
| Accrual before the end check | `shell/screens/battle_screen.cpp` `finishEndTurn` and `shell/screens/ai_turn_driver.cpp` `endHalf`: today `checkBattleEnd` runs before `TurnController::endHalf` |
| Day test (column 2 == 0, not `!isNight`) | `gamedata/turn_schedule.h` (raw column-2 value; `dayPhaseBonus` already reads it) |
| `00475280` ceiling-away helper | `rules/combat_basics.h` next to `roundHalfAway` |
| Distance | `colRowDistance` (`rules/los.cpp`) or `hexDistance` (`rules/movement.h`) |
| Civilwar.ini `[main]` VP constants, halving, defaults 0 | new `gamedata/` loader beside `gamedata/aiprefs.cpp` (`paths.execDir`); ship `Civilwar.ini` as `aiprefs.txt` is |
| Melee add `0045a7b0` | `rules/melee_resolution.cpp` `resolveMeleeAttack`, after `stripAbatisAt` |
| Remove the per-step award | `rules/movement_flow.cpp` `executeMovePath` (the `awardVp` block); `UndoEntry::vpAccruedBefore/vpHexValueBefore` (`rules/movement.h`) and the undo restore become unused |
| Board exit gate + modal 0x76 (human only) + 'E' | `rules/movement_flow.cpp` (final-hex gate), `shell/screens/battle_screen.cpp` (yes/no modal), new rules function for `0044cfa0`; AI path: no exit |
| "Left the roster" state | `rules/battle_state.h` `removedFromRoster` and its readers (`orders.cpp` sweep cursor, `leader_replacement.cpp`, `org_chart.cpp`), `ai_planner.cpp` `menRatio`, `sideHasLivingUnits` |
| No undo after an exit | `rules/movement.h` `UndoStack` |
| Report rows: mid-battle live scan `00430c70`; endgame `pts_from_VPs` | `shell/screens/report_screen.cpp`, `battle_screen.cpp` (`in.vpHexValue` / `in.vpAccrued` inputs) |
| Save: per-hex list8 + counter, `pts_from_VPs`, exited units | `shell/save_file.cpp` (`[vp]` section), `shell/battle_restore.cpp` |
| Docs | `re/notes/state.md` ("No per-turn passive tick"), `docs/formats/mhx.md` (field 20 = melee counter; field 8 mutable), `re/export/stage28-evidence/pins-55.md` §6 (`00494750` claim) |

## 10. Open questions and rulings

1. **Ruling: `0045a7b0` slot-1 cap writes slot 0** (`45a84e`). Port faithfully (harmless quirk, reachable only on
   hexes above ~97) or port the intended per-slot cap as a deviation? It affects 10 corpus cells directly and any
   hex that drifts or melees past 100 (drift resets those to 50 first, so it is rare).
2. (Withdrawn after checking: the `'M'` tail does not touch the next roster record, §6.7.)
3. TUTOR2 hex 1904 (`10,10`, counter 3, level 3): direct creation would give 5. A sequence 5 → +3 → +3 → −1 fits,
   but the save cannot prove which. Tried: comparing all changed cells between `SCENARIO/KERNH.MHX` and the save;
   all others fit. Not settleable without the oracle; low value (the bytes are unambiguous).
4. `004e0200` as `_getcwd` is decomp-only (inferred from the call shape and the `"\civilwar.ini"` append). Only matters
   for where the port looks for the INI.
5. The absolute-displacement scan cannot exclude pointer-relative writers of list8 / `+0xa4` in other functions.
   The grid reset `0049a090` writes cells through a template pointer before load (prior: pins-77).
6. Whether the phase-`0x3dc` report is exactly the mid-battle casualty report rests on the label match plus
   `gameplay.md`, not on the phase writer (no immediate `mov [0x5f3dc0], 0x3dc` found; the value is set through a
   register).

## Issue drafts (out of scope)

1. **AI strategy hint from `orig_VP` (`[0x7d24f0]`) is unported.** `0043af20` sets `[0x5df2a8+side*4]` to 1 when
   `orig_VP[side] > 0`, to 0 when `orig_VP[side] == 0` and `orig_VP[other] > 0`, else leaves 99999 (`43af75..43afaa`, bytes), then branches on
   `[0x4ec1a4]` ratios (`43afc3..`). The port assumes the hint never fires (`ai_planner.cpp`), but 208/213 scenarios
   seed a non-zero VP, so it fires in nearly every battle. `orig_VP` is the load copy of `VP=` (`40573a`).
2. **`re/export/stage28-evidence/pins-55.md` §6 and #76's comment say the exit returns supply to the pool.**
   `00494750(unit, supply, 0, 1, 0)` is a no-op (§6.4). Correct the note when #76 lands; check the other
   `00494750` callers' arguments against the bytes, since the decomp shifts its parameters.
3. **Campaign org carry-over on delete.** `0046c670` → `004ae1d0` records the deleted unit's men in its org
   (`+0x8c`, flag `+0xe4 = 1`) for every delete (exit, surrender, engineer). Unported; matters for campaign play.
4. **`VictoryWeightP1/P2` in Civilwar.ini** (10, 12) are not read by `0045ab90`; who reads them is unpinned
   (possibly campaign grading).
