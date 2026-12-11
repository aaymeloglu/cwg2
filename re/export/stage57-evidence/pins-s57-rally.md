# Stage 57 lane rally: pins (#302)

Builds on `re/export/stage54-evidence/pins-s54-ai.md` P2–P8 (not repeated). Tool:
`re/export/stage15-evidence/disasm.py` (raw bytes of `gamefiles/WIN95/Cwg2.exe`, capstone).

## R1. The gate split (`ai_DrlExecuteOrder` `00475b00`, `ai_DrlRedirectOrder` `00436230`)

- `475b6f..475ba0`: action 6, 7, 9 or 0xa → `476730` → `00436230`, then return. `475ba6..475bce`: action 3
  with type class (`g_UnitTypeTable + 0x2c`, read into `edx` at `475b58`) in {4, 5, 0xc, 2, 3, 6, 0xb} →
  `00436230` (`475bd1`), then return. Nothing before `475b6f` returns (`475b00..475b6c` only loads the
  record, the class and the hex).
- `00436230` `436230..436282`: copies the record and loads the class; the first test is `436274 cmp
  [unit+0xac], 2; jne`, and a routed unit's action becomes 0x47 (`436284`), return. No selectable test.
- The other actions: `475be1` 0x49 skips both gates. `475bf2` `ai_DrlIsUnitSelectable([0x5f3164] =
  g_CurrentPlayer, unit)`; 0 → `475c10` action ← 1, return. Only past that, `475c36 cmp [unit+0xac], 2`
  → `475c40..475c49` action ← 0x47 (local and record).
- `ai_DrlIsUnitSelectable` `00475930`: unit index in range, `side == param_1`, `placementGate == 0` (on the
  board), and `FUN_0044a670(unit) != 0` (MP > 0 and some Attack, Form or neighbour-step cost in 1..MP; the
  port's `unitCanStillAct`, movement.h, with its documented two-unit-cap bound). The port's `state.units`
  holds no pending reinforcement or off-board record, so `placementGate == 0` holds for every port unit.
- The funnel `00476e60` prologue returns when the unit's side is not `g_CurrentPlayer` (unless 0x49), for
  either path; then case 0x47 selects (`47727c`) and rallies (P5). Action 1 breaks with no select.
- The port's `AiAction::kAttackNearbyTarget` (6) and `kMoveToScoredHex` (9) are the original's own action
  numbers (ai_planner.h: "queues the SAME numeric action the original does"), so they take the
  `00436230` path; so does `kAttackAtScoredHex` (0xa). `kNoop` (1), 2, 4, 5, 0x4b, 0x4c, and 3 for any
  other class take the `475bf2` path.

Player terms: a routed battery whose order is "attack the nearest target" (6) always tries to rally. A
routed infantry regiment told to dig in (4) tries only if it could still act this half; one with no MP
left gets action 1, so it is not even selected.

## R2. The cost the 0x70 question names (`[0x4fd4cc]`)

`combat_DrlAttemptRally` `00463b40`, manual path:
- Failure (roll counter reaches 6): `463c4d fild [unit+0xbc]` (men), `fmul [0x4ea2b0]` (5.0), `fmul
  [0x4ea1c8]` (0.1), `call 00475250` (round half away from zero), `463c6b mov [0x4fd4cc], eax`.
- Success at roll r: `463d25 mov eax,[unit+0xbc]; imul eax, ebx`, `fild`, `fmul [0x4ea1c8]` (0.1), `call
  00475250`, `463d48 mov [0x4fd4cc], eax`.
So `[0x4fd4cc] = roundHalfAway(double(men * k) * 0.1)`, k = r on success and 5 on failure. It is also the
number the confirm text shows (pushed at `463c7b` / `463d58`). The port's `ManualRallyPlan::cost` is the
`00463aa0` estimate, `men * roll / 10` truncated (`463b0d..463b18`), which the "too low" gate uses
(`00417d20`: `pool < estimate`). They differ when `men * k % 10 >= 5`, e.g. 15 men at roll 1: estimate 1,
asked 2.

## R3. The answer and its outcomes

- `00477660` case 0x70 (`477799..4777cd`): `mov eax,[0x4ec19c]; sar eax,2; esi = 7; cmp eax,[0x4fd4cc];
  jle 477824; esi = 6`. Yes (6) when `pool[0] >> 2 > [0x4fd4cc]` (signed), else No (7). The side test at
  `4777ab` is dead (#302 body). Ruled (Andy, 2026-12-11): the port compares the computer's own side's pool. The paid Charge's confirm reaches the same case 0x70, so the ruling covers it too (coordinator, Stage 57).
- `463cb4..463cc3` (failure) and `463d85..463d94` (success): `fild result; fcomp 6.0; test ah,0x40; je`
  → return 0 with no command (`463d19`, `463de2`). So a No leaves the unit routed with its MP.
- Yes on failure → 'B' (`0044c430`, payload 5); Yes on success → 'Y' (`0044c3d0`, payload r): the port's
  `commitManualRally`.
- The 'Y' handler's result notice (`0044c850`: `FUN_00483e50(0x66, 0, 0, title 396, format 203)`) is
  audience 0. In an AI game on the computer's turn, `483f28..483f3e` (`00486e00` true, `004c0a10` true,
  `edi == 0`) sets `ebx = 1` with no box: answered silently. The 0x66 refusals (`00417d20`, audience 3) are
  silent too (`483f55`). So nothing is shown on the computer's half.

## R4. The other writers of `[0x4fd4cc]`

`--xref 4fd4cc`: writes at `463c6b`, `463d48` (R2), `0042719c` and `0047b8b4`; reads at `477786` (case
0x6f) and `4777c2` (case 0x70). `0042719c` is in `FUN_00427070`, the dead `Combat.c` morale-boost twin
of `00464a70` (orders.md "Auto-answer verdict"). `0047b8b4` is in `0047b6f0`'s `g_ScenarioLoaded == 0`
branch, which a battle never reaches (`0047b6f0` jumps to `00417d20` first). Neither bears on the Rally.
