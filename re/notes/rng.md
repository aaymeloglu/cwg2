# PRNG lane — the two `_rand` copies, seeding discipline, and the CRT tail

Resolves the Stage 3 RNG-fidelity question for `Cwg2.exe`. Short answer:
**both** FID-identified `_rand` copies are live gameplay PRNGs with separate
seed words and deliberately different seeding disciplines. The Task 9 / Task 16
working assumption that `004df000` is a "dead/CRT-internal" copy is **wrong**:
it has 26 game callers (vs. 10 for the "game" copy) and is the stream the
command queue deterministically resyncs.

Addresses/constants/paraphrase only; no decompiled bodies. Rows in
`functions.d/crt.tsv` (248: 5 `rng`, 229 `crt`, 14 `thunk`), plate comments on
both rand copies in `comments.d/crt.tsv`.

## Algorithm (identical in both copies)

MSVC VS98 CRT LCG (FID "Library: Visual Studio 1998 Release" on both):

    seed = seed * 0x343fd + 0x269ec3
    return (seed >> 0x10) & 0x7fff        // 0..32767

Grep of all 2389 decomp shards (thunks/degenerate functions export no shard,
hence fewer than the 2403 `functions.txt` entries) for `0x343fd` / `0x269ec3` hits **only**
`00486aa0` and `004df000` — there is no third/custom PRNG in the binary.
Stage 6 can replicate all randomness with one 15-line LCG and two `uint32`
state words.

## Stream 1: `rng_RandGame` `00486aa0` — the synced combat/campaign stream

Game-linked copy (sits inside the SUPPORT.C span, clusters.md:279); seed word
`DAT_004f9348`. Companions: `rng_SrandGame` `00486a90` (writes the seed),
`rng_GetSeedGame` `00486ad0` (reads it — the CRT has no such getter; this is
game code compiled from the same rand.c source).

**Callers (10, callgraph.txt):** Combat.c `004231c0`
(combat_TakeEffectOfBeingShot) / `00423af0` (combat_LeaderDeathCheck),
combatrl.c `00492e90`/`00493a80` (DRL variants), Campaign.c
`00459080`/`00459100`/`00459590`, FORMULA.C `004c78a0`/`004c7b10`, and
`004c9200`. I.e. exclusively combat resolution + campaign/formula math — the
outcomes that must match across machines.

**Seeding (all writers of `DAT_004f9348`):**

- `state_ResetGameState` `00419af0`: `rng_SrandGame((rng_RandCrt()*30000)>>15)`
  — a 0..29999 value drawn from the time-seeded CRT stream at game reset.
- Modem game-setup message type `0x2b`: the message *builder* `004575f0`
  (case 0x2b) draws the same `(rng_RandCrt()*30000)>>15` expression, calls
  `rng_SrandGame` with it, and packs the value into the outgoing message
  bytes (`0051837a..`); the message *dispatcher* `00456930` (Modem03.c region,
  switch on `g_ModemMsgType (00518354)`, case 0x2b) reassembles it from the receive buffer
  (`g_ModemRecvPayload (0051835c)`/`DAT_00518360`) into `_DAT_005037d8` and calls
  `rng_SrandGame`. Message 0x2b also carries the game-type/option bytes
  (`DAT_005f3df8..`) — it is the game-setup handshake, and after it both
  machines share one combat stream.
- No other writers. In particular no per-command or per-battle reseed: within
  a session the combat stream advances only by consumption.

**Diagnostics:** `rng_GetSeedGame`'s sole caller is `0047ec10`, the modem sync
debug logger (GetTickCount-stamped "Sent/Got one packet", "Got a good/Bad"
lines) which dumps the live seed alongside "CurrentUnit/EnemyUnit" state —
the original developers' own desync detector.

## Stream 2: `rng_RandCrt` `004df000` — the per-command-reseeded utility stream

The statically-linked CRT `rand()` (tail region); seed word `DAT_004ffe3c`;
`rng_SrandCrt` `004deff0` is the CRT `srand`.

**Callers (26, callgraph.txt), subsystem view:** ai — `0043af20`
ai_CalculateGlobalStrategy (the `rand()%100` strategy-flip gate flagged in the
Task 15→17 handoff draws from THIS stream), `0043b420` ai_AssignGroupOrders, `004112a0`,
`00477660`, `004a7bb0`; audio — `004afb20` audio_PlayEventWav, `004b09c0`
audio_SpeechCommand (confirms av.md's stream-separation note); video —
`00403650` video_QueueCombatClip; combat-adjacent — `00461ed0`, drlform.c
`00466b80` (Bernoulli `rand()%100 < pct` loop over n men); ui — `004beec0`;
state — `00419af0`; net — `004575f0` (now `net_BuildModemMessage`; named in
Task 18.5 — see [net.md](net.md)); unclaimed yet — `0045df00`, `0045e100`,
`004611b0`, `00462b80`, `00462f90`, `00466490`, `00466cf0`, `00490430`,
`004aae70`, `004ab0f0`, `004ac990`, `004acc40`, `004ad320`.

**Seeding (all callers of `rng_SrandCrt`):**

- Classic `srand(time)` at startup: `00419bd0` (window/game init) and
  INITEXIT.C `0041a250` both do `rng_SrandCrt(crt_TimeNow(0))`;
  `crt_TimeNow` `004df630` = GetLocalTime packed to a seconds count (CRT
  `time()` shape). `state_ResetGameState` `00419af0` repeats it on reset.
- **Per-command reseed (the determinism mechanism):**
  `input_ProcessCommandQueue` `0044bd20` calls `rng_SrandCrt(record+8)` before
  dispatching most g_CommandQueue record types (letter-tag cases
  A B C D G M R Y); the exceptions E F K T X dispatch without reseeding. The
  command-record builder family `0044c0f0`–`0044c7e0` (one per record type;
  e.g. `0044c490` builds the 'G' record) stamps `GetTickCount()` at record
  offset +8 at creation. Since remote commands arrive with the sender's
  record bytes intact (input_PumpRemoteCommands → ring → same dispatcher),
  both machines execute a reseeded command with the same seed — any
  divergence in utility-stream consumption between commands (sounds played,
  AI ticks) is erased at the next reseeded command type, not necessarily at
  the very next command.
- drlform.c `00466b80` reseeds immediately before its Bernoulli loop with
  **`srand(0)`** (`466cb3 push 0; 466cb7 call 004deff0`, reached on every
  difficulty path; Stage 16 oracle-fit F2, re-derived in T2a). Each stat
  decrement or recovery is therefore a fixed f(N, p) = the count of
  `rand() % 100 < p` over the first N values after srand(0) (f(0..30, 65) =
  0 1 2 3 4 5 5 5 5 6 7 8 9 10 10 11 12 13 13 13 13 13 13 14 15 16 17 17 18 19 19).

### Port (Stage 16 T2b, owner ruling 7)

- `rules/stat_roller.{h,cpp}` is the one roller: `statRollSuccesses(n, p)`
  replays the MSVC LCG from seed 0 on every call, and `rollStatDamage(current,
  n, p, mode)` applies it. Every caller of `00466b80` that the port has goes
  through it: terrain, hot-lead, the found branch and formation fatigue (all
  via `rollStatRecorded`), plus the rest, dig-in and routed-settle recoveries.
  It draws nothing from the port's `Rng`, and the `Rng` parameters that existed
  only to feed it are gone.
- **Remaining deviation (port bound 7):** the original's reseed also resets
  the CRT stream (stream 2) for everything that draws after a decrement or a
  Rest. For example, the melee AF factor `00466490` after an O-Defend N of 2
  reads the fixed post-srand(0) sequence (the oracle's factor 1.18). The port
  keeps its own combat `Rng` for firepower, the leader rolls and the indirect
  scatter, so those draws are not the original's. This is not ported in
  Stage 16.

## Cross-checks against earlier lanes

- av.md's claim "audio_PlayEventWav uses the CRT copy / separate seed word, so
  audio does not drain the gameplay RNG" — **verified** (seed words
  `DAT_004ffe3c` vs `DAT_004f9348`), with the refinement that the CRT copy is
  itself gameplay-relevant (AI strategy), protected instead by the
  per-command reseed (most record types).
- Task 9 clusters.md:279 caller split — verified and completed (10 vs 26).
- The AI-lane handoff question (which `_rand` the strategy flip gate draws
  from — carried in the Task 17 spec, not in ai.md's open-questions list) —
  `ai_CalculateGlobalStrategy` calls `004df000` (CRT stream). Its flip gate
  is therefore reproducible in replay only via the command-record seeds, not
  the battle seed.

## Stage 6 implications

- Implement one LCG, two state words. Never substitute a different RNG where
  outcomes are compared across machines or replays.
- Combat replication: capturing `DAT_004f9348` at battle start plus the
  battle's inputs reproduces combat/leader-death/formula outcomes exactly.
- Full-session replication: additionally capture each command record verbatim
  (the +8 GetTickCount stamp doubles as the utility-stream seed). The
  command queue is the replay seam (av.md); the records already carry all
  needed entropy for the reseeded types (A B C D G M R Y); E F K T X handlers
  execute on whatever stream state precedes them — the original's netplay
  design implies their RNG consumption (if any) is outcome-irrelevant, but
  Stage 6 should verify per handler before relying on record-only replay.
- Modem/network play: port must emit/consume the msg-0x2b seed handshake (or
  an equivalent) to keep stream 1 in sync.
- Neither seed word is "never written" — no fixed-seed determinism shortcut
  exists; both are time-derived at startup.
- `combat_MyRandom` (`004c9200`, stream 1) honors a one-shot `g_fixed_random`
  override (`004fdc2c`, self-clears, forces a roll of 100) set from a
  parameter of both `fire_power_attack_calc` variants — the port must
  replicate it or those fire-power paths diverge (see [net.md](net.md)).

## Open items

- ~~`00466b80`'s `rng_SrandCrt` argument is unrecovered by the decompiler~~
  (Resolved in Stage 16: `push 0` at `466cb3`, so srand(0); see the Port note above.)
- ~~`004c9200` (FORMULA.C-adjacent stream-1 caller) not yet claimed/named by
  any lane; `004575f0`/`00456930` (modem message builder/dispatcher) likewise —
  net-lane candidates, referenced here by address only.~~ (Resolved in
  Task 18.5 — see [net.md](net.md): `004c9200` = `combat_MyRandom` (leaked
  name `f_my_random`), `004575f0`/`00456930` =
  `net_BuildModemMessage`/`net_DispatchModemMessage`.)

## Sweep bookkeeping (functions.d/crt.tsv)

- Coverage target was Task 9's tail count: **244** functions at/after the
  game/runtime boundary `004dde96` (clusters.md:35). The spec's "~150
  pre-named" sweep covers only 146 of those (the tail's FID/import-named
  functions); the other 98 are `FUN_`-named CRT helpers in the same region,
  included so the file aligns with the 244 pre-classification — 96 as
  tag-only `crt` rows at `probable` confidence (region argument only), plus
  the two named `confirmed` rows `rng_SrandCrt` `004deff0` and `crt_TimeNow`
  `004df630`. Pre-named tail rows are `confirmed` (FID match).
- Exclusion: `004e1270` (`entry` → `crt_WinMainCRTStartup`) already claimed by
  seed.tsv — 243 tail rows here.
- Thunks (14): the import jump-thunk block `004dde96`–`004dded2` (11: comdlg/
  WinG/ordinal stubs), `RtlUnwind` `004e81d8` (6-byte jump thunk inside the
  CRT), and the two game-side Ghidra thunks `00402ab0`/`0040c670`.
- Pre-named game-side functions outside the tail are exactly the two thunks
  plus `00486aa0` (`_rand` → `rng_RandGame`) — all covered, so every
  non-`FUN_` name in `re/functions.txt` now has a row.
- Deviation from the Task 17 spec, with cause: the "dead/CRT copy" was to be
  tagged `crt`, but the evidence above shows `004df000` is a live gameplay
  PRNG — both copies and their seed/getter companions are tagged `rng`
  (named rows `rng_RandGame`, `rng_SrandGame`, `rng_GetSeedGame`,
  `rng_RandCrt`, `rng_SrandCrt`; plus `crt_TimeNow`).
