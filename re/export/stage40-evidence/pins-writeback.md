# Stage 40 pins: the battle-end write-back and its prerequisites (#140, #172)

Labels: **(bytes)** = read this pass from `Cwg2.exe` (`re/export/stage15-evidence/disasm.py`, or a scan script
below); **(decomp)** = `re/export/decomp/` only; **(corpus)** = shipped data, counted by a script below;
**(dump)** = the recorded HARDEE1 oracle dumps `re/dumps/dyntrace-oracle-w3`; **(prior)** = an earlier pin,
cited and not re-read; **(inferred)**.

Builds on `re/export/stage39-evidence/pins-army.md` findings 5, 6, 6c and §7, which it does not repeat. Record
layouts are as there: unit stride 0xf8 at `[0x7d0fc0]`, org 0xe8 at `[0x7d0fc4]`, leader 0xa0 at `[0x7d0d04]`.

Scripts (this directory; read-only; all run in a few seconds):

| Script | What it does |
|---|---|
| `scan_d4_writers.py [disp…]` | Every based-operand **write** at a displacement, flagged by whether its function names the unit/org table. |
| `scan_disp_access.py disp…` | Every based-operand access (R/W/lea) at a displacement, with table flags. |
| `scan_leader_fields.py disp…` | Leader-record accesses where a leader-table load or the 0xa0 stride is nearby. |
| `scan_cursor.py TABLE field…` | Accesses through a **cursor** register (`table + K`, e.g. `004ae0a0`'s `ecx = org + 0xa0`, then `[ecx+0x40]`), which the displacement scans miss. Self-test: `scan_cursor.py org e0 e4` lists `4ae152`/`4ae15b`. |
| `scan_cr_calls.py [rule…]` | Every `call 00492130` (or `TARGET=0x496e00`) with its pushed rule number. |
| `writeback_corpus.py [--model] [stem…]` | Census over the 212 campaign battle stems, plus a model of the write-back on an unplayed battle. |
| `dump_d4.py` | Unit `+0xd4` in each HARDEE1 dump, against the `.UDT` f26 seed. |

"Every writer/reader" below means: hit by the displacement scan **or** the cursor scan. The residual is an access
through a pointer passed as an argument (e.g. `00408b70` takes the tables as parameters; `00406580`/`00405ff0`
write through `rec + 0x90`/`rec + 0xe0` locals). Those are named from the decomp where they matter.

## 0. Headline findings

1. **`004adf70` is pinned from bytes and the decomp is exact** (§1). It makes no RNG draw and calls nothing but
   `004ae1d0` and `004ae0a0`, so **no resolver runs** after its vacate.
2. **The `+0xd4` counter has twelve live increment sites, all in the four attack-wrapper tails, all capped at 40**
   (§2). The thirteenth site, CR 0xf (`4924b8`, +1 with **no cap**), is dead. Its two callers are `00492c90` (only via
   CR 0x1f) and `00494350` (only via CR 6), and neither rule is ever dispatched (bytes, `scan_cr_calls.py`). That
   corrects `unit-panel-strip.md`, which lists `combat_DrlDoCombatRule:127` among the capped writers.
3. **The dumps confirm the tail rules** (dump): a1 (battery) attacker +1, defender 0; a2–a5 (melee) attacker +2,
   defender +2. Nothing resets the counter at a half or turn boundary. Between a2 and a3, three Union units
   gained +1 each. That is a snapshot, not a replayed attack: it fits ranged attacks per `unit-panel-strip.md`'s
   supply note (prior).
4. **`.UDT` f26 is 0 in all 15,935 campaign unit rows, and `.ORG` f23 is 0 in all 233,090 org rows** (corpus).
   So in shipped play the counter starts at 0 in every battle, and org f23 holds only write-back values.
5. **#172: the delete runs `004ae1d0` before the roster shift, gated only on `g_EditorMode` `[0x4ec248] == 0`**,
   not on the campaign (`46c6e4..46c6f3`, bytes). The order in every wrapper tail is: increment, cap, then
   delete. So a unit deleted by an attack records its **post-increment** counter.
6. **The port zeroes men before the point where the original records them.** It does so in `retreat.cpp` (trap),
   `melee_resolution.cpp` (attacker 5) and `board_exit.cpp` (exit). The original's trap path has **no `+0xbc`
   store** (prior: DEVIATION #64), so it records the trapped unit's full men in org f14. **Ruling candidate**
   (§9, issue draft 1): a surrendered regiment then shows almost no loss to growth.
7. **The loop bound is `g_NumUnits`**, so every roster record writes its org, including **unarrived
   reinforcements** (the port keeps them in `pendingReinforcements`; KernH has 18 of 31). Deleted units wrote at
   their delete. No campaign stem has a permanently off-board unit, an org named by two units, or an
   unresolved or vacant commander, f18 or pool id (corpus). Last-writer-wins and stale indices therefore never arise from shipped
   data.
8. **Leader `+0x94` is a per-battle "wounded" flag.** It is set by `00462cf0` (the in-battle health band, all
   three bands) and by `004acc40` (heal roll < 61), read only by `004ab480`, and **cleared for every leader on
   `004ab480`'s only return path** (`4ac72c..4ac751`, before the single `ret` at `4ac787`; bytes; found by the cursor scan, missed by the decomp grep). It is
   not "not modelled because unread": the original reads it, but only between battles.
9. **Leader `+0x84` is sticky.** `00408b70` writes it only for leaders an org names, and never resets it. `+0x88`
   is re-derived from `+0x84`, first match (decomp, 408b70 leader pass). The port derives `+0x88` from "the last
   org naming this leader", which equals the original only while some org names the leader.
   - After `004adf70` vacates a mint's slot, nobody names the mint, yet its `+0x88` still points at the org.
   - `004ab480 → 004acc40 → 004ad5b0(leader +0x88)` reads it with no resolver in between (bytes: `004ab480`'s calls
     up to `4ab5be`).
   - `+0x84` is `.LDR` f12 at load (`00407040` case 0xc → `piVar6[-3]`, piVar6 = rec+0x90; decomp, consistent
     with the pinned f10 = `+0x78` and f14 = `+0x90`). That is the port's `LeaderRecord::commandId`.
   - **The port needs a stored `homeOrgId` (+0x84), seeded from `commandId`.** This qualifies pins-army §1's row
     "leader `+0x84/+0x88`: no".
10. **Org f23 (`+0xe0`) is never cleared** (bytes, both scans). Its writers are:
    - the `.ORG` load (`00406580`, decomp, clamped 0..40);
    - `004ae1d0`;
    - `004ae0a0` (brigade mean);
    - three `add`s in `004aab80` (growth's ancestor propagation);
    - record copies in the merge.

    So orgs without a unit keep their last counter, `004ae0a0` averages stale regiments, and ancestors accumulate
    across interludes. `004aab80` does not read f24. Whether growth is meant to re-grow idle orgs is
    pins-interlude's question (§9 question 1).
11. **Org f24 (`+0xe4`) is the Armory's "fought this battle" flag.** Its readers are `004ae0a0`, `004ae460` (the
    weapon stock `[0x516f4c]`), `004ae6f0` (the corps list) and `004ae830` (the brigade list), plus the `.ORG`
    writer `00408070`. That answers pins-army issue draft 4 for f24. For f23, the only readers are `004aab80`,
    `004ae0a0` and `00408070`. **Nothing copies f23 back to a unit**: draft 4 is confirmed, and battle N+1's
    counter starts from `.UDT` f26.

## 1. `004adf70`: the write-back (bytes `4adf70..4ae091`)

The decomp is exact. In order:

1. **Units:** `for i in 0 .. [0x7d0bd8)`: `004ae1d0(i)` (`4adf81..4adf91`). Table order is the load order minus
   deleted records (the delete memmoves, `0046c670`). For a fresh `.NSC` load that is the `.UDT` file order
   (inferred: `00405ff0` reads rows sequentially). Caveat (dump): the HARDEE1 session's roster holds 49 records in
   a different order, including ids 2011, 2013 and 2025, which the ISO `HARDEE1.UDT` (46 rows) lacks. So that
   session was not a fresh load of this file, and `dump_d4.py` matches by id.
2. **Orgs,** `for o in 0 .. [0x7d0bd4)`, each iteration doing:
   - `leader[org+0x68].+0x98 != 0` → org `+0x64` ← 99999 (`4adfb4..4adfc6`). **No bounds check** on `+0x68`.
   - `leader[org+0xac].+0x98 != 0` → org `+0xa8` ← 99999 (`4adfda..4adfef`). No bounds check.
   - Four pool slots k (`4ae000..4ae049`): `+0xb0+4k != 99999 && 0 <= +0xc0+4k < [0x7d0ce8] &&
     leader[+0xc0+4k].+0x98 != 0` → `+0xb0+4k` ← 99999.
   - `org+0xd4 == 2 && [0x4ec18c] == 3` → `004ae0a0(o)` (`4ae04b..4ae068`).
   - Only the **ids** are cleared. The indices `+0x68/+0xac/+0xc0..` keep the mint's index until the next
     `00408b70`, which rewrites an index only on a match (decomp, 408b70 org pass).

The unchecked reads are harmless on shipped data (inferred, corpus):
- `+0x68`/`+0xac` are stale only when their id is already 99999 or names a missing id. No campaign `.ORG` has a
  vacant or unresolved commander, f18 or pool id (corpus).
- A stale index that points at a mint re-stores 99999 over 99999, which is a no-op.

**What becomes of a mint.** It stays in `g_LeaderTable`, unnamed, with its `+0x84/+0x88` still on the org.
pins-army finding 8 covers the merge (`004ad6b0`); the stale index is §6 below.

## 2. Unit `+0xd4`: every writer (#140)

Prior pins: `combat.md` Q18 and the rows at 8018/9022/9044; `unit-panel-strip.md` "Leader box". This pass reads
only the gates and caps, which were not pinned. The scans are `scan_d4_writers.py d4` (disp) and
`scan_cursor.py unit d4` (cursor), which found the same sites.

| Site | Function (dispatch) | Who | Step | Gate (bytes) |
|---|---|---|---|---|
| `40634a` | `00405ff0` `.UDT` load, case 0x1a | every row | ← f26 (`mov [ebx+0x44]`, ebx = rec+0x90) | none |
| `48b7a4` | `0048aba0` melee, tail 1 | each defender slot with id ≠ −1 | += ebx = 2 (`48b75c`) | slot ≠ −1 (`48b76b`); `00461fd0` gates only `+0xcc` (`48b77f`) |
| `48b81b` | `0048aba0` tail 1 | A0 | += 2 | `[0x519e38] != -1` (`48b7fc`) |
| `48c39d` | `0048aba0` exchange-2 tail | each defender slot | += ebx = 2 (`48c355`) | slot ≠ −1 |
| `48c414` | `0048aba0` exchange-2 tail | A0 | += 2 | `48c3f5` A0 ≠ −1 |
| `48d143` | `0048c510` (rear/surprise), tail 1 | each defender slot | += edi = 2 (`48d0f4`) | slot ≠ −1 |
| `48d1bc` | `0048c510` tail 1 | A0 | += 2 | `48d19d` A0 ≠ −1 |
| `48dd58` | `0048c510` exchange-2 tail | each defender slot **not flagged** | += 2 | skip flagged (`48dd0a`, prior) |
| `48ddd2` | `0048c510` exchange-2 tail | A0 | += 2 | `48ddb3` A0 ≠ −1 |
| `48e5f3` | `0048dee0` (short, no return) | each defender slot | += 1 | slot ≠ −1 (`48e5b3`) |
| `48e65e` | `0048dee0` | A0 | += 2 | **none** (`48e64c` reads A0 directly) |
| `48f5c7` | `0048e740` (ranged mutual) | defender slot **i == L18 only** | += 1 | `48f5b3 cmp esi,[esp+0x18]` |
| `48f677` | `0048e740` | **A0 only**, and only if `[0x4f9ef8] == 0` (no friendly fire) | += 1 | `48f65b cmp ebx,0x519e38`; `48f663` |
| `4924b8` | CR 0xf in `00492130` | — | += 1, **no cap** | **dead** (0. finding 2) |

Every live site is followed by the cap `if (v > 40) v = 40` (`lea eax,[…+0xd4]; cmp [eax],0x28; jle; mov
[eax],0x28`, e.g. `48b7b9..48b7c5`). In `0048e740` the A0 cap still runs under friendly fire with no increment (`48f669 jne
48f67e`), and A1 skips both steps (`48f661 jne 48f69e`). Then comes the delete when `+0xac == 5` (`46c670`), so
the order per unit is: increment, cap, delete.

L18 (prior, `combat.md` Q13) is the last defender with weapon Range > 1 and final slot outcome 0, or 99999. So
in `0048e740` a defender gains +1 only when it was the one able to return fire. In a1, 2021 (infantry) gained
nothing (dump).

Other writes: record copies only. They are `0046c670`'s roster shift and its last-deleted scratch `0x7d0be0`
(`46c6ee..46c70a`). The `.SAF` save-set writes the counter out as `.udt` f26 (`00407be0` reads `+0xd4` at
`407eb8`) and reads it back through `00405ff0` (prior: pins-army finding 12).

**Readers** (both scans): `0049bf60` (the pips; prior), `004ae1d0`, `00407be0`. Every other `+0xd4` read in a
unit-referencing function is the **org** level (stride ×29 off `[0x7d0fc4]`). Checked by hand: `0044b220`,
`00467c80`, `004a7180`, `00432570`, `004d9920`.

**Port.** Add `BattleUnit::combatCounter`, seeded from `UnitRecord::raw[26]` (no typed field today) in
`makeBattleUnit`.
- Increment it in the wrapper tail beside `recordDefensesThisTurn` (`rules/defenses_this_turn.*`, called at
  `combat.cpp` "The wrapper tails' +0xcc increment"). Reuse its tail-defender list, which already carries the
  `48dd0a` flagged-defender skip.
- The tail needs three more inputs: the dispatch (melee 2/2, `0048dee0` 1/2, `0048e740` L18/A0-only), L18, and
  the friendly-fire flag. The port already has a counterpart for each (`CombatDispatch`, the `0048e740` opponent
  choice, `attackerDefenderSameSide`).
- Save it per unit (`combatcounter=`). #140's pips (`0049bf60`) can then be drawn; they are UI only and not
  needed for PR 2.

## 3. `004ae1d0` (bytes `4ae1d0..4ae23f`) and `004ae0a0` (bytes `4ae0a0..4ae1cc`)

**`004ae1d0(u)`**: `o = unit[u].+0x08` (field-1 org index, not the f22 attachment):
- org `+0xe0` ← unit `+0xd4`;
- org `+0xe4` ← 1;
- org `+0x8c` ← unit `+0xbc`.

It has no gate and no other effect.

**`004ae0a0(b)`** (called on brigades, at level 3 only):
1. An assert (`+0xd4 == 2`, `4ae0c6`).
2. Copy the brigade record to scratch `0x504d78`, and zero scratch `+0x88`, `+0x8c`, `+0xe0` and `+0xe4`.
3. Over **all** orgs, with a cursor at org+0xa0: those with `+0xa0` (f17 brigade id) == the brigade's id and
   `+0xd4 == 3` add `+0x88` (f13), `+0x8c` (f14) and `+0xe0`; `+0xe4 != 0` sets scratch f24 = 1; count n.
4. If n > 0: copy the scratch back over the brigade, then `+0xe0` ← `00475250(sum/n)`. The Pentium-FDIV branch
   `4de738` gives the same quotient.
5. If n = 0, the brigade is untouched.

`00475250`: x ≥ 0 → x + 0.5, else x − 0.5 (`[0x4ea3f0]` = 0.5), then `__ftol`. That is the port's
`roundHalfAway` (`rules/combat_basics.h`).

Consequences (corpus, inferred):
- At level 3, a brigade's f13/f14 become its regiments' sums, so its loss ratio is the regiments'. Its f23 is
  the regiments' rounded mean, idle regiments included (finding 10). Its f24 is 1 if any regiment had a unit.
- The brigade's own unit is overwritten by the aggregate. The only shipped case is McDl1/2/4H unit 1008
  "Campbell's Brigade" on org 1095, which has 4 regiments and none with a unit. Its 1400 men and its counter never
  reach the org. This is a harmless quirk: port it faithfully.
  - **Correction (Stage 41 lane C, corpus):** 1095's regiments (1096, 1097, 1098, 1114) **do** have units in
    MCDL1, MCDL2 and MCDL4H: 1007, 1014, 1006 and 1009, with 337 + 167 + 296 + 323 = 1123 men, equal to their f13.
    So 1095's f24 ends at 1 (the file has 0), and its f13/f14 become 1123. The quirk on unit 1008 still holds:
    its 1400 men and its counter never reach the org.
- At level 2 (145 of 212 stems), units sit on brigade (11,251) or corps (691) orgs and nothing is aggregated.

## 4. #172: the delete (`0046c670`)

Bytes `46c6a4..46c70a`:
1. If unit `+0xc0` (f22) ≠ 99999, the attached org's `+0xd0` ← 99999.
2. If `[0x4ec248] == 0`, call `004ae1d0(u)` (`46c6f3`).
3. Copy the record to `0x7d0be0`.
4. Shift the roster. The rest is prior (Stage 38 pins-vp §6.5).

Its callers are listed in the port's `battle_state.h` removal comment (prior, #55). The live ones are:
- the four wrapper tails;
- the board exit `44d075` (#76);
- `00497760`'s surrender `497832` (#45, unported);
- the half-start sweep `497fd5`;
- the engineer `4bc5f5` (#87).

The editor dialogs are not live.

**Port.** Add a helper `recordUnitInOrg(campaignOrgs, unit, men, counter)` (`004ae1d0`). Removed units reach it
through a new `BattleUnit::menAtRemoval` field, stored at each of the port's three `men = 0` removal sites:
- `retreat.cpp` (trap);
- `melee_resolution.cpp` (attacker 5);
- `board_exit.cpp`;
- and any future #45/#87 removal.

Keying on `removalsPendingThisAttack` would miss a trap with `wrapperRolls` false (`retreat.cpp`).

Because deleted units are absent from the end pass, their write must survive to battle end. The end pass writes
removed slots first, in removal order (a removal sequence number, also saved), with `menAtRemoval` and the slot's
counter. The counter is already post-increment, because the tail step runs before the removal is final. The
remaining roster follows. This keeps the battle state free of campaign tables. Order only matters when two units
share an org, which never happens in shipped data (corpus).

## 5. Org `+0xe0` / `+0xe4`: every reader and writer

| Function | Access | Role |
|---|---|---|
| `00406580` `.ORG` load | W (decomp, via `rec+0xe0`) | f23 clamped 0..40, f24 0/1 (prior) |
| `00408070` `save_WriteOrgChart` | R `4082a6`/`4082ae` | out to `.ORG` f23/f24 (save-set) |
| `004ae1d0` | W `4ae20c`/`4ae219` | write-back |
| `004ae0a0` | R `4ae152`/`4ae15b` (cursor), W `4ae1be` | brigade aggregate |
| `004aab80` | R ×7, W `add` ×3 (`4aabd4`, `4aabfe`, `4aac39`) | growth (pins-interlude) |
| `004ae240` | W `4ae2ed` (cursor), `4ae339`, `4ae39b` | at the next load, zeroes every f24, then sets it on each unit's org at level 2, or at other levels on `org[+0xa4]` (the brigade) of each unit on a level-3 org (pins-reload §7) |
| `004ae460` | R `4ae51d` | Armory weapon stock: player brigades with f24, per type `+0x58` |
| `004ae6f0` (from `004ce590`) | R `4ae745` | Armory: player corps having a brigade with f24 → `[0x516db0]`, count `[0x5178c0]` |
| `004ae830` (from `004cb650`, `004ce610`) | R `4ae87a` | Armory: player brigades with f24 → `[0x5170f0]`, count `[0x5170e0]` |
| `004ad770` merge | record copies | the update arm keeps f23/f24 (prior, pins-army finding 7); the replace and append arms take the next file's (pins-reload) |

`004ab390` does not read f23: it counts level-2 orgs under a corps with `+0xd0 != 99999` (decomp).
`004ab3e0`/`004ab430` have no `+0xe0` hit in either scan, but their bodies were not read. Both are
pins-interlude's to pin. pins-reload §9 cites the three Armory readers. The Armory runs before the reload, so it sees this write-back's f24. The merge only decides what survives until `004ae240` rebuilds f24 (pins-reload §7).

## 6. Leader `+0x98`, `+0x94`, `+0x84/+0x88`

**`+0x98` minted** (writers, both scans and the decomp):
- the `.LDR` load (f16, 0 in all 410,818 campaign rows, corpus);
- the mint `00462f90`. Its record is built on the stack at `esp+0x14` and copied by `46315f..463177`. The record
  holds:
  - `+0x98` = 1 (`463072`), `+0x94` = 0 (`46307d`), `+0x90` = 0 (`46306b`), `+0x8c` = 0 (`463064`);
  - u6/u7/u8 = 50 (`463038..463048`), `+0x74`/`+0x78` = 99 (`46304f..46305b`), `+0x7c` = `rand()%20`;
  - **`+0x80/+0x84/+0x88/+0x9c` are not stored** (stack garbage). The mint's own `00408b70` and then
    `00463600`'s `463643` and re-resolve overwrite `+0x84/+0x88` (prior, combat.md Q9);
- the merge's replacement (`004ad6b0`, pins-reload).

Readers: `004adf70` (×3) and `004ad6b0` `4ad70b`. **Port:** `LeaderState::minted`, set in `tier6Mint`
(`leader_replacement.cpp`), saved.

**`+0x94` wounded this battle** (both scans):
- writers:
  - `.LDR` f15 (0 in the corpus);
  - `00462cf0` `462d65`/`462dce`/`462e3f`. It sets 1 in all three bands: health 1..40 (with `+0x90` = 1),
    health 0, and health 41..60 (`+0x90` = 1 only on a Yes);
  - `004acc40` `4acca0`/`4accd0` (after the heal, health < 61);
  - `004ab480` `4ac747`, which **clears it on every leader** at its end;
  - the mint (0).
- readers: only `004ab480` (`4ab604`, `4abb8b`, `4abda6`).

**Port:** `LeaderState::woundedThisBattle`, set at the port's `00462cf0` sites (Stage 15 S15-C3 said "not
modelled"; that ledger row closes), saved in the battle save, and cleared by the port's `004ab480`
(pins-interlude).

**`+0x84` home org id / `+0x88` org index** (both scans plus the decomp):

| Writer | Kind |
|---|---|
| `00408b70` org pass | +0x84 ← id of the **last** org naming the leader (commander, f18, pool); +0x88 reset to 99999 then re-derived as the **first** org with id +0x84 (decomp, leader pass) |
| `00463600` `463643` | +0x84 ← org id (prior) |
| `004ad510` `4ad553` (from `004ad5b0`) | +0x84 ← org id; also org +0x64 ← leader, +0xa8 ← leader if vacant; then `00408b70` (decomp) |
| `004ac790` (from `004ab480`) | relink; +0x84/+0x88 ← 99999 or the org (pins-interlude) |
| `004931f0` | dead (CR 0x16/0x17 only from `00493a80`, bytes `scan_cr_calls.py`) |
| `004db850` | org editor (prior, orders.md) |

**Port:** add `LeaderState::homeOrgId` (+0x84), seeded from `.LDR` f12 (`LeaderRecord::commandId`), and derive
`+0x88` from it by first match (`firstOrgWithId`, the
existing helper). Maintain it as `00408b70`'s org pass does: wherever the port changes which org names a leader
(`applyReplacement`, the pool clear, the mint, the merge), set every named leader's `homeOrgId` to its last
naming org's id; leave the others. `leaderOrgIdx` then becomes `firstOrgWithId(homeOrgId)`. That equals today's
value for every named leader, so no in-battle behaviour moves (inferred). Save it.

**Stale index after the vacate** (bytes, cursor scan): org `+0x68` is read in the interlude by `004ab480` (8
sites) and the Armory family (`004cd3c0`, `004ce2c0..004ce440`, `004ceb10`, `004d03b0`). After `004adf70` they
see the mint's index under a 99999 id until a resolver runs. The port's `commanderIdx = -1` cannot express that.
pins-interlude and pins-reload must say whether each reader tests `+0x64` first (§9 question 2).

## 7. RNG draw order

None. `004adf70`, `004ae1d0`, `004ae0a0` and the counter increments draw nothing (bytes: their only calls are
`004ae1d0`, `004ae0a0`, `004842c0` assert, `4de738` FDIV, `00475250`). The mint's draw is unchanged
(`rand()%20` at `463084`, then the id; ported).

## 8. Port map

| Original | Port | Reuse / new |
|---|---|---|
| `004adf70` | `writeBackBattle(campaignDb, battleState, scenarioRoster)` in `rules/campaign_writeback.*` (new file: one job) | Unit pass: first the removed slots in removal order (`menAtRemoval`, counter); then `state.units` and `pendingReinforcements` by `rosterIndex`, skipping removed slots. Then the org pass: vacate minted, then `aggregateBrigade` when `scenarioLevel == 3`. |
| `004ae1d0` | `recordUnitInOrg` | New. Called only by the end pass; removals store `menAtRemoval` (§4). |
| `004ae0a0` | `aggregateBrigade` | New. `roundHalfAway` (`combat_basics.h`). Match on f17 id and level 3, over the whole campaign org table. |
| `+0xd4` | `BattleUnit::combatCounter` + tail step | New field; the step sits beside `recordDefensesThisTurn`, reusing its defender list. |
| `+0x98` | `LeaderState::minted` | Set in `tier6Mint`. |
| `+0x94` | `LeaderState::woundedThisBattle` | Set at the `00462cf0` sites. |
| `+0x84/+0x88` | `LeaderState::homeOrgId`; `leaderOrgIdx` → `firstOrgWithId(homeOrgId)` | Reuse `firstOrgWithId`. |
| org f13/f14/f23/f24 | typed `OrgRecord` fields in the campaign DB (shared with pins-reload's merge) | `OrgState` keeps none of them; the write-back writes the DB record, not `OrgState`. |

New state, in total:
- per unit: `combatCounter`, `menAtRemoval` and a removal sequence number;
- per leader: `minted`, `woundedThisBattle`, `homeOrgId`;
- per campaign org: f13, f14, f23, f24 (with pins-reload).

## 9. Native save, executable checks, open questions, issue drafts

**What the native save must hold** for this part:
- in a battle save: per-unit `combatCounter`; for removed units, `menAtRemoval` and the removal order (or their DB
  write); per-leader `minted`, `woundedThisBattle` and `homeOrgId`;
- in the campaign DB: org f13/f14/f23/f24, carried between battles. f23 is not cleared (finding 10), so a
  resume must keep it.

**Loading a v6 save without these** (Andy's ruling). These are options, not a decision.
- **Battle 1.** The DB is the battle's own files, so only the new per-unit/leader fields are missing.
  - (a) Default them: counter = f26, which is 0 in shipped data, so earlier counts are lost; `minted` = the
    leader row is past the `.LDR` row count (exact in battle 1); `woundedThisBattle` = false; `homeOrgId` = the
    last naming org.
  - (b) Reject the save.
- **Battle 2+.** pins-reload's DB tables are also missing.
  - (c) Reject with a message.
  - (d) Load as a standalone battle (drop the campaign).
  - (e) Seed the DB from the current stem's files. This silently loses the carry.

  The recommendation is (a) for battle 1 and (c) for battle 2+.

**Executable checks** (each is the fidelity review for its behaviour):
- `dump_d4.py` gives the expected counter per unit after a1..a5. Extend `melee_oracle_test.cpp`'s "a2-a5
  reproduce the dumps exactly" and the #103 a1 case to compare `combatCounter`.
  - Covered: the `0048e740` attacker +1 with L18 = 99999; the melee wrapper's defender +2 and A0 +2; persistence
    across a half.
  - Not covered by any dump: `0048dee0`, `0048c510` vs `0048aba0` as such, the L18-positive defender +1, the cap
    of 40, friendly fire, and the exchange-2 tails. Those need unit tests against §2's table.
- `writeback_corpus.py --model` is a test vector derived from this reading (inferred), not original evidence. On
  an unplayed McDl1, it resets brigade 1095's f14 to its regiments' sum, and 42 orgs end with f24 set against the
  **file's** f24. The live baseline is the state after `004ae240` (pins-reload), so the f24 count is not a port
  assertion as written. Use the brigade-1095 case as a port unit test of `aggregateBrigade`.
- No oracle dump covers org f14/f23 after a battle. The write-back's output is checked by the second reading
  only.

**Open questions** (code cannot settle them here):
1. Does growth (`004aab80`) intend to re-grow orgs that sat out? f23 is never cleared, and growth does not read
   f24. Tried: both scans for `+0xe0/+0xe4` stores. For pins-interlude.
2. Do the interlude/Armory readers of org `+0x68` test `+0x64 != 99999` first (§6)? Tried: the cursor scan
   lists them; reading them belongs to pins-interlude/pins-reload.

**Issue drafts** (out of scope):
1. **Ruling: a trapped/surrendered unit records full men in its org.** The original's trap path stores no `+0xbc`
   (DEVIATION #64 site), so `004ae1d0` writes the pre-trap men, and growth's loss ratio sees no loss for a regiment
   that surrendered. Port faithfully (a quirk) or record 0 (intent)? Evidence: §4, `retreat.cpp` #64 comment.
2. **`unit-panel-strip.md` / #140 text:** the counter's capped writers are the twelve tail sites. CR 0xf is
   uncapped and dead. Field 26 is 0 in every campaign row, so the pips only appear after combat.
3. **Ledger S15-C3** ("`+0x94` not modelled"): close it when `woundedThisBattle` lands.
