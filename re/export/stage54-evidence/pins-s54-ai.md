# Stage 54 lane ai: pins (#267, #116)

Tool: `re/export/stage15-evidence/disasm.py` (raw bytes of `gamefiles/WIN95/Cwg2.exe`, capstone), `--xref`
for rel32 calls and abs32 references. Ghidra decompiles under `re/export/decomp/`, `re/export/callgraph.txt`.

## #267: the order the original scans in (none to copy)

- P1. The port's two fallbacks have no live counterpart in the original with a scan order to copy.
  `closestReachableHexToward` stands in for the funnel's walk toward its target (`00476e60` case 3:
  `state_RecomputeMoveRange` → `state_ExtractMovePath` → `00498000`, `00476e60.c:296-346`), which is #230.
  `tryRelocate` stands in for ai.md's 0x75 "rings outward" (`FUN_004c3570`). `004c3570`'s only caller is
  `004c0be0` (`ai_ExecuteOrder`, the non-DRL executor; callgraph line `004c0be0 004c3570`), and it reads
  `g_UnitBattleData` (the legacy table). The DRL funnel instead queues order 8 after an attack when
  MP > 1 (`0x477473`), which repositions through `ai_DrlSelfRepositionUnit` `00435700`, one of #230's movers.
- Ruling taken (issue text): ties go to the lowest hex id. That is `nearestHexInRange` in
  `ai_turn_driver.cpp`.

## #116: order 0x47 and the 15 callers of `00476e60`

- P2. `ai_DrlExecuteOrder` `00475b00`, bytes:
  - 475b6f..475ba0: actions 6/7/9/0xa → `476730` → `00436230` (`ai_DrlRedirectOrder`), then return.
  - 475ba6..475bce: action 3 with type class (`g_UnitTypeTable+0x2c`) ∈ {2,3,4,5,6,0xb,0xc} → `00436230`.
  - 475be1: 0x49 skips the gates.
  - 475bf2: `ai_DrlIsUnitSelectable` 0 → action 1, return.
  - **475c36** `cmp [unit+0xac], 2; jne` → **475c40..475c49** action ← 0x47 in the local and the queue record.
  - Jump table (`476744` addresses, `476764` index bytes, decoded): 5, 0x47, 0x48 → `475d62`.
    `475d62`: 0x48 only, a 0x4c class column test; then if the unit is already selected (`[0x5e1730]`),
    return; else selectable → `004758a0`, else action 1.
- P3. `00436230` bytes 436274..43628b: `cmp [unit+0xac], 2; jne` → action ← 0x47, return. ai.md read this
  field as "`unk_0x9c+0x10` dug-in status"; it is `+0xac`, the outcome code (2 = routed). The sub-handler
  calls and `00436230`'s own call into `00476e60` (`4362f8`) all come after it.
- P4. The turn loop `00475740`: `004757d0` (next order) → **47577f** `00475b00(order)` → **47578d**
  `00476e50(order)` (a bare wrapper, 476e50..476e5d, of `00476e60`) → 47579b `00477630`. So the funnel
  always sees the same record after the executor, with its rewritten action.
- P5. Funnel `00476e60` case 0x46/0x47 (`00476e60.c`, select at 47727c): `input_SelectUnitAndSync`, then
  `0047b6f0(DAT_005e05f0 | DAT_005e05f8, 3 | 7, 0x35d | 0x35e, 0)` by `g_CurrentPlayer`. With
  `g_ScenarioLoaded != 0` `0047b6f0` goes straight to `input_HandleUnitActionClick` `00417d20` (unit-panel-
  strip.md "The flip"), whose routed branch is the manual Rally (orders.md §1a: full MP, pool ≥ cost, then
  `combat_DrlAttemptRally(unit, 0)`, up to 5 rolls, modal 0x70).
- P6. `004758a0` (`ai_DrlSelectAndSyncUnit`) sends the funnel a 0x4a copy (4758c6, 4758f8): select and
  `audio_MusicIdlePump`, nothing else.
- P7. The AI's answer to modal 0x70: `00477660` case 0x70 (477799..4777cd): 6 (Yes) when
  `[0x4ec19c] >> 2 > [0x4fd4cc]`, else 7. `[0x4fd4cc]` is the rally cost just computed (writers 463c6b,
  463d48 in `00463b40`). The `cmp [unit+0xb4], 0` at 4777ab is dead: `sar` at 4777b8 sets the flags the
  `jle` reads. So the pool compared is always `g_SideMoralePool[0]` (Confederate), whichever side the
  computer plays. Case 0x66 (the "already tried" / "too low" notices) answers 1, no window (combat.md
  "`00483e50` audience 3").
- P8. The 15 callers of `00476e60` (raw `--xref 476e60`: 84 call sites, all inside these functions; no abs32
  references):
  - `00436230`: after its own gate (P3).
  - The 11 sub-handlers `00438640 00438780 00438aa0 00439780 00439a90 00439cd0 0043a000 0043a0e0 0043a320
    0043a510 0043a580`: every rel32 caller of each is inside `00436230` (436375..43648e, after 436282), and
    none has an abs32 reference.
  - `004758a0`: 0x4a only (P6).
  - `00476e50`: only caller `00475740` (47578d), with the order `00475b00` has just gated (P4).
  - `00475b00`: its funnel calls (475cac, 475d22, 476172, 4763b1, 47641d, 47666c, 4766e8) are all past
    475c4c, after the gate.
  So no AI path lets a unit routed at its order's dispatch move, attack, rest or dig in. Each of its
  orders (but 0x49) becomes a Rally attempt (P5), answered by P7.

## Rulings (coordinator, 2026-12-10)

- #267 (b): ties go to the hex nearest a second hex (tryRelocate: the order's target; closestReachableHexToward:
  the unit's own hex), then the lowest hex id. The hex id alone stepped every one-hex relocation tie one
  column west (BlackH: (-1,-1) 195, (-1,0) 174 of 376 tie picks), both armies drifted apart, BlackH lost all
  contact on every seed and no-contact battles doubled (11 of 233 to 23 of 232; with (b) 6 of 262).
- #116 (b): every computer order of a routed unit only selects it (the selection P5's 47727c does); the
  computer's Rally (P5, P7) is to be filed. The planner's Stage 10 move-only filter folds into the gate.
