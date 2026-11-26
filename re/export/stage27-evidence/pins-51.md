# Stage 27 pins: #51 — `0048dee0`'s lift (`004974c0`) and unconditional `00498990(0)`

Labels: **(bytes)** = read from `Cwg2.exe` in this pass (`stage15-evidence/disasm.py`, or the raw dumps in
`stage16-evidence/t1/B/` re-read line by line); **(decomp only)** = Ghidra export, not re-read in bytes;
**(inferred)** = follows from pinned facts; **(model)** = a script or the port's own functions over
`iso/CWG2DATA`, not bytes; **(prior)** = pinned in an earlier stage and not re-read here.

Stage 16 T1 Q14/Q15 (`re/notes/combat.md`) derived most of this once. This pass is the one independent check
of its 1D items and closes what it left open.

## 1. `004974c0(unit)` — everything it writes (bytes, `raw-4974c0.txt`, `raw-412950.txt`)

- `4974ee call 00475530(unit+0x8c, &col, &row)`: the old hex, decoded before the stores.
- `497501`, `49750e`, `49751b`: `+0x8c`, `+0x90`, `+0x94` ← −1. No other store to the record: no facing
  (`+0xa4..+0xa9`), formation (`+0xb0`), `+0xac`, MP, supply, men.
- `49753e call 00412950(col, row, roster, 0x604d30, [0x7d05c4])` on the **old** cell. `00412950` writes only
  that cell:
  - `4129d7` `+0x08` base TILEINFO row; `4129fe`/`412a59` `+0x0c` u2 (recomputed from the tile ids);
    `412a40` `+0x20..` overlay rows. Stage 26 #85 (model): the recompute equals the loaded u2 on all
    615,462 shipped hexes, so no change.
  - `412a97` count `+0x60` ← 0; then for every roster record with `+0x8c == cell.hexId` (`412ab1..412ab9`)
    and `+0x98 == 0` (`412abb`), **in roster order**: index → `+0x50[n]` (`412af8`), id → `+0x58[n]`
    (`412b0d`), count++ (`412b14`), owner `+0x3c` ← that unit's side (`412b1a..412b1d`). An emptied cell
    keeps its owner.
  - `412b64` `+0x4c` label index.
  - Calls: `004afef0` (audio pump, `412985`), `004740f0` (u2 OR helper), `004842c0` (the `newterr.c` 0xef
    assert when a third occupant is found). No fog, spotting, ZOC or redraw call.
- No global is written. `[0x519e74]` (`g_ComboAttackerHex`) keeps the old hex.
- The wrapper, not the helper, clears the UI selection: `48e44a mov [0x5e1730], −1`; the tail re-selects the
  attacker and stores its **final** hex (`48e6ae`, `48e6bd..48e6c4` → `0x5e0644`).

`00497550(unit, hex)` (bytes, `raw-497550.txt`) is the inverse: `+0x8c/+0x90/+0x94` ← hex, col, row
(`49757b..4975a2`), then `00412950` on the **new** cell (`4975c5`). Nothing else.

## 2. `0048dee0`: where the lift sits (bytes, `raw-48dee0.txt` `48e370..48e5b8`)

| site | what |
|---|---|
| `48e387 cmp [0x519e48],0; jne 48e440` | the `00463df0` pass (`48e3b1..48e43a`) runs only when the attacker's slot outcome is 0; **attacker still on the board** |
| `48e440..48e454` | `[0x5e1730]` ← −1; `004974c0([0x519e38])`, on every path |
| `48e46d..48e543` | per defender: slot 0 → `48e47b 00463f20(D, A)` (**attacker lifted**); non-zero → `48e51f 00498be0(D, 0, 1)`; slot 2 → `48e531 00497760(D, 0)` |
| `48e549 xor ebx,ebx; 48e54b push ebx; 48e54c call 00498990` | slot 0, no guard |
| `48e554..48e591` | `00404260`, `00462190(0)`, `0048f7a0`, `00496e00(0x1d,…)`, CR 0x1c on the attacker |

The slot outcome `[0x519e48]` is the attacker's `+0xac` at setup (`496024 mov eax,[ecx+0xac]`; `49602a mov
[0x519e48],eax`) (bytes). `0048dee0` never writes it.

## 3. `00498990(0)` step 1 and `004dca30(col, row, unit, 1)` (bytes, `raw-498990.txt`, `raw-4dca30.txt`)

`4989a7` decodes `[0x519e74]`; `4989d9 call 004dca30(col, row, &roster[[0x519e38]], 1)`; non-zero →
`498ab5`: re-check (`498aec`), `498b19 00497550(unit, hex)`. Slot 0 takes neither tail (`498b21 cmp
[slot],1`, `498bb4 cmp [slot],2`). Step 2 (`4989eb..498a55`) and step 3 (`498a5c..498ab2`: `+0xac` ← 2,
slot ← 2, `0048ab80(unit, [0x519e74], [0x519e70], 0)`) are as Q14 has them.

`004dca30` for the lifted attacker on its own hex. Each way it returns 0:

| # | site | refusal | reachable for a `0048dee0` attacker? |
|---|---|---|---|
| R1 | `4dca49 00475620` | hex off the map | No. The unit stood there; 0 of 13,332 at-start units are off the `00475620` map (model, Stage 16 scan) |
| R2 | `4dcaa5 cmp eax,2` | two occupants (count from cell `+0x60` through `004dce70`, bytes) | Only if two units entered during the window. The stack cap is 2 and the attacker was one of them, so both would have to be fleeing defenders: R3's path |
| R3 | `4dcafe..4dcb0b` | one occupant of the other side | Not through `00498be0`: the mode-0 search skips `[0x519e74]` at every probe (`48a77c`, `48a849`, `48a914`, `48a9e1`, `48aaaa`, bytes). **Open only through `00497760`** (routed defender's flee, `48e531`): its stop hex comes from `00498000`, which walks the path by MP and tests `004dca30(…,1)` on the stop hex, with no test of `[0x519e74]` (decomp only). The pathfinder was not walked. The port routs through the `00498be0` search only (`retreatOrDestroy`) and has no post-rout flee (#45) |
| R4 | `4dcb19..4dcb67` | stack-mate left on the hex has UNITTYPE `+0x34` 0, or the attacker's is 0, or both equal | No. The same pair test gates every entry (`004dca30` is the gate for moves, arrivals, retreats), so only loader-placed stacks can violate it (inferred). Corpus: the 21 Specialists stacked at start all have a tier-2 mate (model, `lift_window_corpus.py`); the only refused pair in the corpus is MCDL2 1008/1014, both class 1 (model, Stage 16 scan) |
| R5 | `4dcb82 00415680(col,row,unit,1,0)`: Flee `+0x1c` outside 1..19 (`4156c5..4156e5`, prior Stage 14) | terrain, current formation | No on shipped maps (model): Stage 16 scan part 1, no at-start class-3 unit on a Flee-refused hex; part 2, no hex of the 213 maps is enterable by class 3 (Move in 1..19 and coast ladder) yet Flee-refused (`P2 class=3`: only `notEnterable` rows). Class 3 has one formation row (TERRFX form 0; UNITTYPE "Form Change" 0), so formation cannot differ between entry and re-admission: all 414 Specialists (355 on map, 59 reinforcements) have `.UDT` formation 0 (model), and reinforcements enter through the flag-0 gate, so part 2 covers them |
| R6 | `00415680` coast ladder / unresolved terrain | flag-independent | No: identical to the flag-0 test the unit passed to enter (inferred) |

The editor branch (`4dca61..4dca94`, `[0x4ec248] != 0`) is not play.

Weapon Range 1 → only UNITTYPE 1003 (class 3): `WEAPON.TXT` has 7 enabled Range-1 rows, all UnitType 1003
(model, `lift_window_corpus.py`); every roster unit with a Range-1 weapon is class 3 (model, Stage 16 scan:
355 on-map; 414 with reinforcements).

Not covered (bounds): battle-time terrain edits under a standing Specialist (engineer works `004bc390` &
co., #87, unported; the Abatis strip removes Flee 1 from a hex whose defenders all broke); the seed
`+0xac ≠ 0` (Q17, unchanged: 1 → string 29 and supply −2, 2 → `00497760(A, 1)` even when step 1 admits).

## 4. What the lift and re-place change when step 1 admits

1. **The defenders' `00463f20` reads the attacker's hex as cell −1** (bytes): `46416f`/`464178` push both
   units' `+0x8c` to `00464f70`; `464fca mov ebx,[idx*8+0x636378]` reads the opponent cell's elevation
   (`+0x38`), `464fe8` subtracts the checked unit's; `465021..465034` squares it with sign when the checked
   unit's Range ≤ 1; `46504e..465057` builds `00414c40(checked unit, opponent cell)`. With `+0x8c` = −1
   the cell is index −1 (`0x636298..`), zero on shipped data ((prior) Q15). So in every `0048dee0` attack:
   - elevation delta = 0 − elev(defender hex). Every hex of every shipped map has elevation 3..15 (model:
     `.MHX` field 6 over 615,462 hexes), so the delta is −3..−15, and −9..−225 for a defender with Range
     ≤ 1. The port computes elev(attacker hex) − elev(defender hex).
   - opponent-hex terrain term = `.TMD` row 0 col 0 = 0 on all 213 maps (model), instead of the Morale sum
     of the attacker's real hex.
   - The `00463df0` pass before the lift (`48e3bb`) reads the attacker on the board.
2. **Stack order.** The move executor appends an entering unit to the cell list (`45d463..45d471`; a
   class-2 unit entering an occupied cell is swapped to the front, `45d492..45d4b6`) (bytes). The re-place
   rebuilds the cell in roster order (`412af8`). So a Specialist stacked with a tier-2 unit whose list
   order is not roster order comes out of a `0048dee0` attack in roster order. Readers of the order: the
   melee dispatch's first occupant (`48ac73`), the ladders' notice walk ((prior) B9, Q2).
3. Owner byte: rewritten with the attacker's side, which an occupied hex already has ((prior) Stage 26 #77/#79;
   same caveat: campaign battles 2+).
4. Nothing else: no facing, formation, MP, `+0xac`, fog or spotting write (item 1).

## 5. Port today (`engine/src/rules/combat.cpp` `resolveFireExchange`, `rules/retreat.cpp`)

- `kShortNoReturn` never lifts: `resolveDefenderMorale` → `retreatCheck(…, opponentIdx = attacker)` →
  `calcAttackNumber` reads `state.units[opponent].hexId`, the real hex.
- The melee port does lift: `melee_resolution.cpp` `liftAttacker()` = `state.moveUnit(att, kLiftedHexId)`;
  `terrainEffectSum` and `hexAt` already resolve `kLiftedHexId` as the zero cell (`movement_cost.cpp`,
  `movement.h`); the re-place is `placeUnitInRosterOrder` / `relocateBrokenAttacker`.
- `admitsUnit` (`retreat.cpp`) refuses at two occupants, so `chooseAttackerRelocation` on an **unlifted**
  stacked attacker would refuse step 1. It must only be called after the lift.

## 6. Melee wrappers

Same lift and relocation (`48b4b2` → `48b6cb`; `48ce46` → `48d063`), already ported with the lift
(Stage 16). Step 1 can fail there on shipped data ((prior) Q14: class-1 units on `.TMD` Flee 56–58 hexes,
the MCDL2 pair), which is why melee needed steps 2–4 and `0048dee0` does not.

## Evidence files

- `lift_window_corpus.py`, `lift_window_corpus.log` (this directory).
- `stage16-evidence/t1/B/`: `raw-4974c0.txt`, `raw-412950.txt`, `raw-497550.txt`, `raw-498990.txt`,
  `raw-4dca30.txt`, `raw-4dce10-4dce70.txt`, `raw-48dee0.txt`, `own_hex_readmit_scan.cpp`, `scan_output.txt`.
- `raw-windows-51.txt`: the windows disassembled in this pass (`45d440..45d5d0`, `464150..464190`,
  `464f70..465060`, the five `0048a490` probe guards, `496010..496034`).
- Executable evidence looked for: `re/dumps/dyntrace-oracle-w3` (five melee attacks, no Specialist);
  `engine/tests` `kLiftedHexId` cases are unit tests of the zero cell. Neither is a differential test of the
  lifted `00464f70` read. One oracle observation would be: `00464f70`'s return at `464187` during a
  Specialist attack.
