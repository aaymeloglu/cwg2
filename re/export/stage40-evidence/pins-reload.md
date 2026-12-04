# Stage 40 pins: the next battle's load (merge, relink, regeneration, battle-N load, Armory pass-through)

Labels: **(bytes)** = read this pass with `re/export/stage15-evidence/disasm.py` or `stage39-evidence/scan_ranges.py`
(root checkout; `Cwg2.exe` SHA-1 `5d9c0c4a…`); **(decomp)** = `re/export/decomp/` only; **(corpus)** = shipped data,
counted with `reload_corpus.py` (this directory); **(inferred)**.

Builds on `stage39-evidence/pins-army.md` (findings 4, 7–10; §2.2, §5, §6), not re-derived. Record layouts are
pins-army's. Org offsets used below: `+0x00` id f0, `+0x04..+0x53` the f1/f2 strings, `+0x54` f3 type, `+0x58` type
index, `+0x5c` f4 weapon id, `+0x60` weapon index, `+0x64` f5 commander, `+0x68` its index, `+0x6c..+0x80` f6–f11,
`+0x84` f12 side, `+0x88/+0x8c` f13/f14 men, `+0x90/+0x98/+0xa0` f15–f17 ancestor ids with indices `+0x94/+0x9c/+0xa4`,
`+0xa8` f18, `+0xb0..+0xbc` f19 pool (always 4 slots: the loader reads 4 sub-fields, `00406580` case 0x13, decomp),
`+0xc0..` pool indices, `+0xd0` has-a-unit, `+0xd4` f20 level, `+0xd8` f21, `+0xdc` f22, `+0xe0` f23, `+0xe4` f24.
Leader: `+0x78` health f10, `+0x84` f12 commanded org id, `+0x88` its index, `+0x90` f14 out of action, `+0x94` f15,
`+0x98` f16 minted (combat.md "Stage 15 T1 pins", `.LDR` jump table).

Owners cited, not re-read: `004ad5b0` and its tiers (pins-interlude.md); `004adf70`/`004ae1d0`/`004ae0a0`, the
mint flag, leader `+0x84/+0x88/+0x94` (pins-writeback.md); `00449ba0`/`004057a0` against `00405080`
(pins-sweep.md §2.3, pins-flow.md §1.2–1.3).

Dumps: `re/dumps/` holds only `dyntrace-oracle-w3` (standalone-battle attack snapshots). No campaign interlude or
battle-2 load is recorded, so nothing here could be settled from a dump.

## 0. Headline findings

1. **Order inside `004aa7d0`** (bytes, call list `4aa7f1..4aab64`): `.org` → `004ade90` (temp table `[0x516f48]`)
   → **org merge `004ad770`** → free temp; `.ldr` → `004adf00` (temp `[0x517a64]`) → **leader merge `004ad6b0`** →
   free temp; `[0x7d0bd8] = 0` (`4aa904`); resolve `00408b70`; **vacancy fill `004ad4d0`**; clear 100×100 hex
   occupancy; free units, `.udt` → `00405ff0`; resolve; **regeneration `004acd00`**; **org→unit copy `004ad3b0`**;
   resolve; `.scf` → `[0x4f6178]`; `[0x5811b8] = 0`; `004b5660`; phase 0x3e2.
   - The org merge's commander and pool relinks run against the **pre-merge** leader table. A leader new in the
     next `.LDR` is "not found" there, so the org takes the file's id unconditionally.
   - The vacancy fill runs with **zero units** (`g_NumUnits = 0` precedes its resolve), so every org's has-a-unit
     `+0xd0` is 99999 and every leader's attached flag `+0x9c` is 0 when the chain runs.
2. **Org merge field sets, exact** (bytes `4ad7f1..4ad8d2`): see §2.1. The update arm refreshes f6, f7, f13, f14, f21,
   f15, f16, f17, and f4 for the non-player side. Everything else is kept, including f20 level, f12 side, the name,
   the pool, and f18 except where the relink rewrites it.
3. **The relink installs `f18 := commander` with every commander install** (bytes `4ad977..4ad994`,
   `4adafb..4adb33`), in both arms. The file's f18 is never used for an existing org, and is overwritten for a
   copied one.
4. **The two arms relink differently** (bytes):
   - The update/replace arm **keeps** the campaign commander when the file's commander already commands (or is f18
     of) another org.
   - The append arm has no such test. It **takes** the leader from his current org (`004adc20` clears it there),
     and that org becomes vacant. Corpus: 7,143 such takes over the pairwise edges, and 359 on the canonical paths.
     These vacancies are filled by `004ad4d0` before regeneration, and a fill that ends in a mint **draws
     `rand() % 20`**.
5. **`004addd0`'s pool hit returns the literal 1** (bytes `4ade3b`), confirming pins-army draft 3. The relink then
   runs `004adc20(L, 1)` on org index 1, which normally does nothing, and installs L. L stays in the other org's pool.
   Corpus: 80,736 pairwise update-arm installs and 1,206 append-arm installs go through it.
6. **Regeneration, exact** (§5). The spreads are indexed by the brigade's side: f6/f7 ±10/±5; f9/f10 ±4/±2; weapon
   index ±2/±1; men spread 0.5/0.25 of the per-regiment share.
   - The draw order per regiment is f6, f7, f9, f10, weapon, then men. The last regiment draws no men.
   - So a brigade with n ≥ 2 regiments draws **6n − 1** times; n ≤ 1 draws nothing.
   - The running sums take pre-clamp values. `004ad320` balances: once a sum exists, the next draw goes up when the
     running mean is at or below the base, and down otherwise.
7. **What a battle-2+ unit receives** (`004ad3b0`, bytes `4ad3c2..4ad4b9`), all from its own org:
   - weapon id and index, and leader id = the org's commander;
   - cols 7/8 = f6/f7;
   - cols 10/11 = f9/f10;
   - **supply = the weapon's Full Supply**, not `.UDT` col 14.

   Men, col 9, formation and position stay `.UDT`'s.
8. **Contradiction of pins-army finding 9 (corpus).** "Units sit on regiment orgs" holds only for regiment-scale
   battles.
   - Over the 212 stems the 17 campaigns can reach, 145 are brigade scale (`.SCF` `level=2`). There, units sit on
     brigades (level 2) and corps (level 0): 11,254 and 691 units, against 3,838 on regiments.
   - In those battles units take their brigade's carried values straight, with no draw.
   - Regeneration still runs and still draws, because every brigade with regiments is rewritten.
9. **Funds do not carry** (bytes). Both loaders zero 0x14 dwords from `0x7d0f70` (`4054fc..405510`,
   `4059b4..4059c8`), and that block holds the Armory money `[0x7d0fa8]/[0x7d0fac]`. Money not spent at the Armory
   is gone at the next battle load.
   - The weapon stock `[0x516f4c]` is allocated afresh on every Armory open (`004ae552`) and read only by the Armory
     (full-text scan).
   - This corrects pins-army §5: neither needs a campaign-save slot past the interlude.
10. **The Armory's create path sets up nothing the reload reads** (§9). A PR 2 pass-through only has to call
    `004aa7d0(g_NextBattleName)`.
11. **Corpus** (§10): no shipped transition reaches the `0x44a` regiment-count assert, an unresolved unit org (which copies org 0, §6),
    a zero men spread or an unavailable file leader. The replaced-minted leader arm is not reached either, but that
    is a limit of the model, which mints nothing. The update arm takes 86% of next-file org rows pairwise (99.7% of the re-listed ones);
    the type-changed whole-copy arm takes 16,503 pairwise and 1,143 on the canonical paths.
12. **Capacity (corpus):** the union of org ids reachable in `All_War.btl` is 3,147, over the fixed 3,000-record
    org table (`405ce1`) and the 3,000-record org-delta table. The canonical paths peak at 1,886 orgs and 3,488
    leaders (leader capacity 7,000). Issue draft 1.

## 1. `004aa7d0` and its two loaders

- `004ade90(path)` / `004adf00(path)` (decomp; the temp table globals are bytes in §0.1): count rows
  (`loader_CountDataRows`: lines with `atoi` in 1..999999), free and `calloc` the temp table (0xe8 / 0xa0 per row),
  parse it with the battle-1 parsers `loader_ReadOrgChart` / `loader_ReadLdrLeaders`, and store the count
  (`[0x517a60]` / `[0x5170e4]`). So the next file's rows reach the merge parsed exactly as battle 1's are, clamps
  included (f14–f17 to 0/1, org f23 0..40, f24 0/1).
- `00473cd0(&temp)` frees each temp table right after its merge (`4aa879`, `4aa8f6`, bytes).
- The `.udt` is read only after both merges and the vacancy fill. Its row count is asserted `< 3000`
  (`DRL_MAX_UNITS`, `4aa9de`), and `g_NumUnits` is the `.UDT` row count (`4aaa63`).
- Three resolves (`00408b70`, bytes `4aa937`, `4aaa85`, `4aaac8`). Each one re-derives:
  - leader `+0x80` (referenced), `+0x88` and `+0x9c`;
  - org `+0xd0`, the type, weapon and leader indices, and the ancestor indices `+0x94/+0x9c/+0xa4`;
  - leader `+0x84` for every leader an org names.

  The ancestor joins have no `break`, so they take the **last** org with the id. The weapon join breaks, so it
  takes the **first** weapon (decomp `00408b70`: 171–185, 126–134).
- `[0x4f6178]` is re-allocated without freeing the old block (`4aab34..4aab41`, bytes): a leak, nothing to port.
- `004b5660` (decomp) destroys the modeless window `[0x4fc764]` that `004b56a0(0, 3, …)` opened at entry
  (`4aa7f1`). Presentation only.

## 2. Org merge `004ad770` (bytes `4ad770..4adbe2`)

For each next-file org `N`, in file order: search `g_OrgTable[0..g_NumOrgs)` for `+0x00 == N.id`, **first match**
(`4ad7a8..4ad7bd`).

### 2.1 Field sets

| Arm | Test | Writes |
|---|---|---|
| **update** | found, campaign `+0x54 == N.+0x54` (`4ad7f1`) | `+0x6c` f6, `+0x70` f7, `+0x88` f13, `+0x8c` f14, `+0xd8` f21, `+0x90` f15, `+0x98` f16, `+0xa0` f17 (`4ad802..4ad8af`); `+0x5c` f4 only if campaign `+0x84 != [0x4ed15c]` g_CampaignSideFlag (`4ad8b6..4ad8d2`). Then the relinks (§2.2) |
| **replace** | found, type differs | `rep movsd` 0x3a dwords = the whole 0xe8 record from N (`4ad7f6..4ad7fb`). Then the same relinks on the copy |
| **append** | not found | whole record copied to slot `g_NumOrgs` (`4ada1b..4ada41`). Then the append relinks. `++g_NumOrgs` at `4adbbb`, **after** them |

**Kept by the update arm** (no store in `4ad802..4ad8d2`): `+0x04..+0x53` strings; `+0x54` f3; `+0x58`; `+0x5c`
for the player's side; `+0x60`; `+0x74..+0x80` f8–f11; `+0x84` f12; the `+0x94/+0x9c/+0xa4` indices; `+0xa8` f18 and
`+0x64` (unless the relink writes them); the `+0xb0..` pool (the relink only appends); `+0xc0..`; `+0xd0`; `+0xd4`
f20; `+0xdc` f22; `+0xe0` f23; `+0xe4` f24. `+0x60` is stale after an enemy weapon refresh, and the resolve at
`4aa937` re-derives it from `+0x5c`.

### 2.2 Commander relink (`L = N.+0x64`)

Helpers (bytes):

| Address | What it does |
|---|---|
| `004ade50(L, &k)` | first leader with `+0x00 == L` |
| `004adbf0(k)` | available iff `+0x90 == 0 && +0x78 > 0` |
| `004addd0(L, &flag)` | scans orgs 0..n−1 and, per org, checks `+0x64`, `+0xa8`, then pool `+0xb0..+0xbc`. Commander or f18 hit → (index, flag 1) (`4ade27/4ade31`); **pool hit → (1, flag 0)** (`4ade3b`); none → (99999, 0) |
| `004adc20(L, r)` | `r != 99999`: clears org r's `+0x64` and `+0xa8` if equal to L; if L is in r's pool, `004add40` sets that slot's `+0xb0` and `+0xc0` to 99999 |
| `004adca0(P, i)` | writes P into the first 99999 pool slot of org i; drops it if there is none |

Update/replace arm (`4ad8d5..4ad99b`; `ebp` = the found index):

| `004ade50(L)` | `004adbf0` | `004addd0(L)` → (r, flag) | Action |
|---|---|---|---|
| not found | — | — | `+0x64 := L`, `+0xa8 := L` |
| found | unavailable | — | `+0x64 := 99999`, `+0xa8 := 99999` (filled later by `004ad4d0`) |
| found | available | r == this org | nothing |
| found | available | r == 99999 | `004adc20(L, 99999)` (no-op); install L as commander and f18 |
| found | available | flag 0 (pool hit, r = 1) | `004adc20(L, 1)`; install L |
| found | available | another org, flag 1 | **nothing**: an update keeps the campaign `+0x64/+0xa8`; a replace keeps the copied file values |

Append arm (`4ada43..4adb33`; `ebp` = `g_NumOrgs`, the not-found search's exit index):
- Not found → install L.
- Unavailable → 99999 / 99999.
- Otherwise `cmp eax, ebp` (`4ada8c`): `004addd0` scans only `0..g_NumOrgs−1`, and the new record is not counted
  yet, so a flag-1 hit never equals it. A pool hit's literal 1 does when `g_NumOrgs == 1` (a one-org army): the
  arm jumps to `4adb3a`, takes and installs nothing, and the record keeps the file's `+0x64` and `+0xa8` (never
  shipped; corrected in the Stage 40 lane A review). Otherwise the arm runs `004adc20(L, r)` and installs L.
  - With flag 1 that takes L from org r, which is left with `+0x64 = 99999`.
  - With a pool hit (r = 1) the clear lands on org 1.

### 2.3 Pool relink (both arms)

Bytes `4ad99b..4ada14` and `4adb3a..4adbb9`. For each of N's four pool slots P, in slot order, skipping 99999:
call `004adca0(P, org)` iff `004ade50(P)` fails, **or** P is available and `004addd0(P) == 99999` (no org names P).
- In the update arm this appends to the **campaign** pool.
- In the append/replace arms the record already holds N's pool, so a P that passes is written a second time into
  a free slot. That is a **duplicate pool entry**: 162,478 of the 395,627 pairwise pool appends. Attributed on the
  Atlanta and 62_East edges, every one comes from an appended org whose pool leaders are new to the campaign; the
  update and replace arms produced none there.
- Full pools drop P silently.
- Harmless quirk (inferred): `004637e0` clears every slot holding the leader.

## 3. Leader merge `004ad6b0` (bytes `4ad6b0..4ad762`)

For each next-file leader, in file order: search `g_LeaderTable` for `+0x00`, first match.
- Found with `+0x98 != 0`: `rep movsd` 0x28 dwords, the whole file record. That clears the minted flag (f16 is 0
  in every shipped row).
- Found, real: nothing.
- Not found: append and `++g_NumLeaders`.

Duplicate leader ids: the merge and `004ade50` take the **first** row with an id, while `00408b70` joins the
**last** (combat.md). A next file that repeats an id therefore merges only its first row (an append or a keep),
and the relink's availability test reads a different row from the one the battle's joins use. The pairwise corpus
counts 508 repeated `.LDR` rows summed over the edges (id 21012 and kin); no shipped org id repeats.

No other field of a kept leader changes. Health, out-of-action, `+0x94`, the grown u6–u8 and rank all carry.
`+0x84/+0x88/+0x80/+0x9c` are re-derived by the next resolve.

## 4. Vacancy fill `004ad4d0` (bytes `4ad4d0..4ad50a`)

`for i in 0..g_NumOrgs−1: if org[i].+0x64 == 99999 → 004ad5b0(i)`, in table order, reading `g_NumOrgs` live.
- A fill that promotes through tier 2 refills the subordinate org inside its recursion, so that org is no longer
  vacant when the loop reaches it.
- The chain (`004636b0/004634e0/00463390/004632a0/004631d0/00462f90`) and its apply `004ad510` belong to
  pins-interlude.md.
- `004ad510` (decomp) writes org `+0x64` = the leader id, leader `+0x84` = the org id, `+0xa8` = the leader id
  if it was 99999, then resolves. Unlike `00463600` it writes no unit.
- What is specific to this call site:
  - it runs with `g_NumUnits = 0`, so the tiers that test org `+0xd0` see no org with a unit;
  - it runs before regeneration;
  - one `rng_RandCrt() % 20` per mint (combat.md "RNG order", `463084`).
- Vacancies reach it from §2.2's unavailable branch, from the append arm's takes, and from the write-back's
  vacated minted leaders (pins-writeback.md). The 004ab480 interlude fill has already run on the latter
  (pins-interlude.md).
- Corpus: the merges leave 4,586 new vacancies pairwise and 72 on the canonical paths. The model attributes every
  vacating write to an append-arm take (7,143 / 359 takes; a later relink in the same merge refills some). No shipped
  `.LDR` row is unavailable, and the pool-quirk clear of org 1 never vacates it.

## 5. Regeneration `004acd00` → `004acd40` → `004ad320` (bytes `4acd00..4ad3aa`)

`004acd00`: for every org with `+0xd4 == 2`, in table order, call `004acd40(index)`. One caller, `004aa7d0`.

`004acd40(p)`, brigade `b = org[p]` (bytes):

1. **Constants** (`4acd46..4acda1`; frame decoded against the four pushes):
   - `A = {2, 1}`, the weapon spread;
   - `B = {10, 5}`, the f6/f7 spread;
   - `C = {4, 2}`, the f9/f10 spread;
   - `D = {0.5, 0.25}`, the men fraction (doubles `0x3fe00000`/`0x3fd00000`).

   Each is indexed by `s = b.+0x84` (`4acde7`, `4acf54..4acf70`). The running sums S6, S7, S9, S10 and SM start
   at 0.
2. **n** = `0046c0f0(p)` = the count of orgs with `+0xa4 == p` and `+0xd4 == 3` (bytes `46c117..46c120`).
3. **The collected list** = orgs with `+0xa0 == b.+0x00` and index != p, **no level test**, in table order
   (`4ace28..4ace35`). If its length is not n, assert `0x44a`. The loop walks the first n entries.
4. **n == 0:** return. **n == 1** (`4ace6e..4acf29`): copy b's `+0x6c, +0x70, +0x78, +0x7c, +0x80, +0x88, +0x8c,
   +0x58, +0x54, +0x60, +0x5c` into the regiment, and set `+0x74` f8 := 99. No draws.
5. **n ≥ 2**, regiment i = 0..n−1 in collected order (`4acf7c..4ad308`):
   1. `+0x58`, `+0x54` := b's.
   2. f6 := draw(b.f6, i, B[s], S6); S6 += f6. f7 := draw(b.f7, i, B[s], S7); S7 += f7.
   3. f9 := draw(b.f9, i, C[s], S9); S9 += f9. f10 := draw(b.f10, i, C[s], S10); S10 += f10.
      All four sums take the value **before** the clamp (`4acfea..4ad06b`).
   4. Clamp f6, f7, f9, f10 to 1..99 (`4ad06f..4ad108`).
   5. w := draw(b.+0x60, i, A[s], **0**). Sum 0 means always the symmetric form.
      - If `0 < w < g_NumWeapons [0x7d24ec]` and `W[w].+8 == b.+0x54`: `+0x60 := w`, `+0x5c := W[w].+0`
        (`4ad123..4ad168`).
      - Otherwise `+0x60/+0x5c` := b's. Index 0 can never be drawn.
   6. f11 := b.f11, capped at `W[+0x60].+0x68` Full Supply (`4ad188..4ad1c5`).
   7. Men spread `m := round(b.f13 / n × D[s])` (`4ad1d7..4ad207`).
      - Last regiment (`n − i == 1`): f13 := b.f13 − SM.
      - Otherwise: f13 := draw(round(b.f13 / n), i, m, SM).
      - SM += f13, before the clamp (`4ad298`).
   8. f14 := round(b.f14 / b.f13 × f13) (`fild/fidiv/fimul`, `4ad286..4ad2c9`).
   9. Clamp f13 ≥ 1 and f14 ≥ 1.

   f8 is **not** written for n ≥ 2.
6. **`004ad320(base, i, spread, sum)`** (bytes `4ad320..4ad3aa`):
   - `sum != 0 && i != 0`: `sign = round(sum / i) <= base ? +1 : −1`, then `base + sign × (rand() % spread)`.
   - Otherwise: `base + rand() % (2·spread + 1) − spread`.
   - `rand` = `004df000`, `rng_RandCrt`, 0..32767.
7. **Rounding** is `00475250` (bytes): `x ≥ 0 → x + 0.5`, `x < 0 → x − 0.5`, then `__ftol` truncates. That is half
   away from zero, the port's `roundHalfAway` (`rules/combat_basics.h`).
   - The divisions are x87. The `[0x4ffe2c]` branches are the Pentium FDIV workaround and give the same quotient.
   - (inferred) Under the CRT's default 53-bit precision, IEEE double in the port matches.
8. **Weapon index space.** `g_WeaponTable` holds the `WEAPON.TXT` rows whose `atoi` is 1..9999, compacted in file
   order (`00406960`, decomp; the count is `loader_CountDataRows`). That is 182 rows.
   - Fields: `+0x00` ID, `+0x04` Side, `+0x08` UnitType (col 2), `+0x68` Full Supply (col 8).
   - **The port's weapon index is a SpreadTable row index, comment rows included. It is not this index.**
   - The draw tests UnitType only, not side. No same-type weapon of the other side lies within ±2 of any row
     (corpus), so side never crosses.
   - Weapon ids 150, 151, 550 and 551 are duplicated, and the resolve takes the first.
9. **Hazards** (corpus: all zero over every shipped transition):
   - `m == 0` with n ≥ 3 gives `rand() % 0`, an integer divide by zero;
   - `b.f13 == 0` gives a divide by zero in step 8;
   - the collected list disagreeing with n (assert `0x44a`);
   - a brigade side other than 0/1, which would index past the constant arrays.

## 6. Org→unit copy `004ad3b0` (bytes `4ad3b0..4ad4cd`)

For each unit, org = `org[unit.+0x08]`. The `0x4b5` range assert cannot fire: `00408b70` writes `+0x08` only on a match
(the join is the LAST org with the id; no `break`), the `.UDT` loader never writes it, and the unit table is calloc'd
(`4aaa1b`), so an unresolved unit reads org 0 and copies its fields (Stage 40 lane A review):

| Unit field | Source |
|---|---|
| `+0x64` weapon id | org `+0x5c` |
| `+0x68` weapon index | org `+0x60` |
| `+0x6c` leader id | org `+0x64` |
| `+0x74` col 7 | org `+0x6c` f6 |
| `+0x78` col 8 | org `+0x70` f7 |
| `+0x84` col 10 | org `+0x78` f9 |
| `+0x88` col 11 | org `+0x7c` f10 |
| `+0x9c` supply | `W[unit.+0x68].+0x68` Full Supply |

The final resolve re-derives the unit's weapon and leader indices from these ids.

## 7. `004ae240` (both battle loaders; bytes `4ae2a0..4ae3b1`)

- Frees, re-allocates and zeroes both delta tables (7000 × 0x14 and 3000 × 0xc).
- Zeroes `+0xe4` f24 on every org.
- Then, by `[0x4ec18c]`:
  - `== 2` (brigade scale): `org[unit.+0x08].+0xe4 = 1` for every unit.
  - Otherwise: for every unit whose org is level 3, `org[org.+0xa4].+0xe4 = 1`. That marks the unit's
    regiment's **brigade**.

This refines pins-army finding 7 ("sets it for orgs with a unit").

## 8. Battle 2+: `00449ba0` → `004057a0` against the port's load

pins-sweep.md §2.3 and pins-flow.md §1.2 pin the gate and the diff:
- `004057a0` reads only `scenario=` (`.SCF` → the scenario info), `mapdesc=` (`.MPF`), `maphex=` (`.MHX`),
  `maplabel=` (`.MLB`) and `terrmod=` (`.TMD`), plus TILEINFO.
- Its post-load is `00405080`'s.

Two things are new this pass (bytes):
- `00405080` stores `[0x4ed168] = 0` (`405547`) and `004057a0` does not. `[0x4ed168]` is the "battle over" flag
  `004c0800` sets, and `0042d020` already zeroes it (`42d0a3`), so a battle-2 load starts with it clear.
- `0044abe0` is editor-gated in `00405080` and ungated in `004057a0`. `loader_ValidateWeaponRefs` is editor-only.
  No campaign difference.

So battle 2+ reads from files only the map parts above. The roster is what `004aa7d0` left:
- the merged org and leader tables, **including orgs and leaders absent from this battle**;
- the `.UDT` units as rewritten by `004ad3b0`.

`004d9920` then raises the per-side mint counters to the largest leader id in the **whole** campaign table.

**The port today.** `loadScenarioSet` (`gamedata/game_set.cpp`) reads the manifest, `.SCF`, `.MPF`, `.MHX`, `.TMD`,
`.UDT`, `.LDR`, `.ORG` and `.MLB`. `stageCampaignBattle` (`shell/campaign_flow.cpp`) builds
`BattleModel(loadScenarioSet(…))` for every battle. To take a carried roster:
1. Split `loadScenarioSet` into its map part (manifest, info, map, terrain mods, labels, branches, ranks,
   vpRules, manifestPath) and its roster part. Battle 1 and standalone battles keep calling both.
2. Add `loadCampaignBattleSet(paths, manifest, army)`, which runs the map part, then:
   - `units = loadUnits(.UDT)` plus the `004ad3b0` copy from the post-regeneration army orgs;
   - `set.roster = resolveRoster(units, army.leaders, army.orgs, unitTypes, weapons)`, with every army record in
     table order;
   - `buildPlacement`.
3. `BattleModel(set)` → `buildBattleState` is unchanged. `makeOrgStates` and the leader copy run over the whole
   army, as the original's tables do. `nextMintedLeaderId` already scans every leader, matching `004d9920` over the
   campaign table.
4. `stageCampaignBattle` calls `reloadRoster` then `loadCampaignBattleSet` when `battleNum ≥ 1`. That is the same
   point in the flow as the original's Armory exit before 0x3e2.
5. `restoreBattle` (`shell/battle_restore.cpp`) validates against `buildBattleState(scenario)`: weapon and type
   joins, org equality, leader prefix. For battle 2+ it must be handed the carried `ScenarioSet` rebuilt from the
   save (§13), not the files.

## 9. The Armory pass-through (`ui_WeaponsWndProc` 004cb650)

**Create path** (message 1, decomp):
- `ai_FormatGameDate`;
- the idle hook `[0x4f2908]`;
- the 0x4b000 `bigWeapBuffer`, the `weappart`/`weappurc`/`weap_big` art and the list widgets;
- `004cdf50`:
  - zeroes org-delta `+8` (the dismiss flag) for orgs 0..99 only (`iVar1 < 0x4b0` with stride 0xc);
  - `004ae460` builds the weapon stock `[0x516f4c]`, a fresh `calloc` at `004ae552`, from the side's brigades with
    `+0xe4 != 0` and the year;
  - the selection and toggle globals;
- the tips modal (string 721, `hideWPInstructions`), once per run.

**Command 0** (decomp, bytes for the flag): unless `[0x4fe538]`, ask string 399. On anything but No:
`[0x4f2908] = 0`, the button animation, `[0x5054f0] = 1` (painting off), then `004aa7d0(&g_NextBattleName)`.

**What the reload reads that the window sets up: nothing** (bytes):
- The absolute operands of `004aa7d0` and every merge, relink, regeneration and copy function are listed in this
  pass. They are the org, leader, unit, weapon, rank and branch tables and counts, the temp tables,
  `[0x4ed15c]`, `[0x4ffe2c]`, `[0x7d24ec]`, `[0x4f6178]`, `[0x5811b8]` and the progress-window globals.
- None of `[0x516f4c]`, `[0x7d0fa8]`, `[0x4fe538]` or the delta tables.
- Full-text scans:
  - `[0x516f4c]` is touched only by `004ae460`, `004ae640` and `004cf560`;
  - `[0x7d0fa8]` only by the `.SAF` I/O, `004306e0`, `00430da0`, `00494750`, `004c4860`, `004cc300` and `004cf560`;
  - `[0x4fe538]` only by the menu/tent entries, `00401000` and the Armory.

The Armory's lasting effects reach the reload only through `g_OrgTable`: purchases (`+0x5c/+0x60`) and dismissals
(`00462e60` on org commanders).

The traffic in the other direction is org f24 `+0xe4`, which the Armory reads (pins-writeback.md §5):
- `004ae460` builds the stock from the player's brigades with f24 set (`4ae51d`);
- `004ae6f0` lists the corps with such a brigade (`4ae745`);
- `004ae830` lists those brigades (`4ae87a`).

At the Armory, f24 is still the write-back's value: `004ae1d0` sets it, and `004ae0a0` ORs the regiments' flags into
their brigade. The reload's update arm keeps f24, and the replace and append arms copy the file's 0/1. `004ae240`
then rebuilds it at the next battle load (§7).

So PR 2 needs f24 in the army only for PR 3's readers. It is in §11's field list and the §13 save.

**A PR 2 pass-through must:** on entering 0x3da in the interlude, run the reload for the next stem immediately.
That stands for command 0 with `[0x4fe538] == 0` and the 399 prompt answered Yes. Nothing else.

**What can wait for PR 3:**
- the window, its art and the tips modal with its INI key;
- prompt 399;
- the stock;
- purchases (org weapon, funds) and dismissals (org-keyed `selectAndReplaceLeader`, org-delta `+8`);
- the 100-org dismiss-flag reset.

Funds keep accumulating in battle and in `00430da0`, and are zeroed by the next battle load (§0.9), so skipping
the Armory loses only that interlude's spending.

## 10. Executable evidence: `reload_corpus.py`

`reload_corpus.py --counts` (about 45 s) models §2–§6 from the bytes. It reads f19 as `loader_GetSubField`
`00475560` does (decomp): only digits and `-` survive, so the 117 files' quoted pool lists read as numbers. An
unresolved `+0xa4` keeps its previous value (0 fresh from a file), as in `00408b70`. It walks the 17 campaigns with
`btl_walk.py`'s readers and the #179 ruling applied (as `campaign_corpus_test.cpp` pins `--counts --fix179`).
- **pair** lines: every unique (prev → next) edge each side can reach. Prev's `.ORG/.LDR` stand in for the
  campaign table: pristine, no write-back, heal or growth.
- **cum** lines: one canonical path per campaign and side (the player's major victory each time, the first
  token of a choice), merged cumulatively from battle 1's files.
- **TOTAL** and **CAPACITY** lines close the output.

A test can pin any line. KernH → McDl1 (side 0), from the pair model:

| Count | Value |
|---|---|
| org rows | 266: update 231, append 35, replace 0 |
| commander installs, update arm | 226 already this org's, 4 new leader, 1 free |
| commander installs, append arm | 34 new leader, 1 free |
| pool | 6 appended, 1 duplicate |
| leaders | 249 kept, 44 appended |
| vacancies | 0 |
| brigades | 57: 11 with one regiment, 46 with more |
| draws | **1010** |
| units | 32, 29 on level 3 |

Totals over all pairwise edges:

| Count | Pair | Canonical paths |
|---|---|---|
| org update / replace / append | 5,869,536 / 16,503 / 908,530 | 278,995 / 1,143 / 23,939 |
| commander: this org | 5,002,104 | 238,663 |
| commander: free install | 292,611 | 19,912 |
| commander: pool-quirk install | 80,736 | 4,625 |
| commander: kept (other org) | 113,340 | 6,454 |
| append arm takes | 7,143 | 359 |
| new vacancies | 4,586 | 72 |
| pool appends / duplicates / dropped (full) | 395,627 / 162,478 / 13,764 | 11,593 / 5,632 / 1,869 |
| unavailable / assert 0x44a / unit org unresolved / zero spread / unresolved f17 on a regiment | 0 | 0 |

The table is the faithful mode (`--counts`). The port implements #192 and pins `--counts --fix192`
(`campaign_corpus_test.cpp`), which differs only in the commander and pool rows: canonical this org / free /
pool hit / kept 239,249 / 19,958 / 3,871 / 6,576 and pool 12,574 / 5,632 / 1,219; pairwise pool
395,987 / 162,478 / 13,404. The other rows are equal in both modes.

`reload_corpus.py --vector PREV NEXT SEED [SIDE]` runs the pair merge and then the regeneration with
`srand(SEED)`. It prints the draw count, a SHA-1 of every regenerated regiment and every unit after
`004ad3b0`, and the first rows. KernH → McDl1, seed 1, side 0:

```
draws 1010, regiments 187
regiment digest ecd16e5fabe19f20837b52f2a678f29f584f470c
unit digest     a821eb64bcde5830ec22e8fd26c4d4c7fb42a48f
```

This is a model of the bytes, not a recording of the original. It becomes the fidelity check for regeneration
once a reviewer has checked `draw`/`regenerate` against §5. A port test seeds a CRT-backed `Rng` the same way and
compares the digests.

## 11. Port fields

`OrgRecord` (`gamedata/roster.h`) has id, name, f3, f4, f5, f12, f15–f17, f18, f19 and f20. Add these typed fields
for the merge and the regeneration:
- `f6..f11` (`+0x6c..+0x80`);
- `men` f13 and `f14` (`+0x88/+0x8c`);
- `f21` (`+0xd8`), `f22` (`+0xdc`), `f23` (`+0xe0`, clamp 0..40) and `f24` (`+0xe4`, 0/1).

`leaderPool` becomes a fixed `std::array<int, 4>`, filled with 99999. The loader always stores 4, and `004adca0`
and `004add40` index slots. The DB copy must not rely on `raw`, which goes stale once a merge or regeneration writes
a field.

`LeaderRecord` has id, name, unitName, f3, f4, f5, u6–u8, f10, f11, f12 and f14. Add:
- `f9` (`+0x74`; the mint writes 99);
- `f13` (`+0x8c`);
- `f15` (`+0x94`, pins-writeback);
- `minted` f16 (`+0x98`).

A kept leader carries the whole record, so the DB record must hold every field `buildBattleState` reads.

`UnitRecord` needs typed `stat10`, `stat11` and `supply` (cols 10, 11, 14; today `makeBattleUnit` reads them from
`raw`). The `004ad3b0` copy can then write them with `weaponId`, `leaderId`, `u7` and `u8`.

## 12. RNG draw order (this part)

All draws are on `rng_RandCrt` (`004df000`). The CRT stream is reseeded from command records in battle
(`re/notes/rng.md`), so "reproducing the stream" means the same draws in the same order with the same moduli,
from whatever state the interlude left. It cannot mean the original's seed (port bound 7).

1. Org merge, leader merge, the resolves, the loaders and `004ad3b0`: **no draws**. None of them is among
   `004df000`'s 26 callers.
2. `004ad4d0`, orgs in table order: each vacant org's chain draws `rand() % 20` once per mint. A tier-2 refill's
   mint draws inside the recursion, before the outer apply.
3. `004acd00`, brigades in table order, each with n ≥ 2 regiments, regiments in collected (table) order:
   `rand() % 21|11` (f6), `% 21|11` (f7), `% 9|5` (f9), `% 9|5` (f10), `% 5|3` (weapon). Then, unless last,
   `% (2m+1)` or `% m` (men).
   - Each pair is side 0|1.
   - From i ≥ 1 with a non-zero running sum, the stat draws use `% spread` (10|5, 4|2), not the symmetric modulus.
     The weapon draw is always symmetric.
4. Nothing else draws before `004057a0`'s post-load.

The port draws through `Rng::roll(lo, hi)` (`rules/rng.h`), backed by `std::mt19937`. `rand() % k` maps to
`roll(0, k − 1)` and the symmetric form to `roll(base − s, base + s)`. A CRT-backed `Rng` (the MSVC LCG, hoisted
from `stat_roller.cpp`'s step) is needed to test against `--vector`. Which `Rng` object the campaign uses is open
(§15).

## 13. What the native save must hold (campaign database)

**The campaign army, both tables whole, in table order:**
- every org ever merged, with §11's typed fields, the pool and the name;
- every leader, with §11's fields.

Table order is load-bearing: regeneration and the vacancy fill walk it, and appends land at the end.

- **In battle 1:** derivable from the battle's own files. The save may store it or rebuild it.
- **In battle 2+:** the army **as of this battle's load**, after regeneration and the copy.
  - The battle's own mutable leader and org state is already in `BattleState`.
  - The snapshot lets restore rebuild the carried `ScenarioSet` (units = `.UDT` plus `004ad3b0` from the snapshot,
    deterministic) and lets the battle-end write-back fold the battle into the army.
  - Regeneration is random, so the snapshot cannot be recomputed from the files.
- **Between battles** (a resume at the 651 prompt or the result screen): the same snapshot. The write-back has not
  run yet (pins-interlude.md owns the run-once rule).
- **Not needed:** the delta tables (`004ae240` rebuilds them at every load), the stock and the funds (§0.9), unit
  records, `+0x80/+0x88/+0x9c/+0xd0` and the other resolved indices.

This is a new version (7): an older build would load a battle-2 campaign save from the files and silently lose the
army.

**Loading a v6 save** (Andy's ruling):
- **Battle 1 (`battleNum == 0`): compatible.** The army is battle 1's files, which is what the v6 battle was built
  from.
- **Battle 2+ or at a battle end.** PR 1 built that battle from the files, so the battle itself restores as it does
  today. Only the army is missing. Options:
  - **(a) Seed the army from this battle's files, as if it were battle 1, and carry from there.** No error. Earlier
    battles' carry is lost, but PR 1 never applied any. The table order differs from a true run: no absent orgs from
    earlier battles. Recommended: least code, and the v6 save never held more.
  - **(b) Replay the merges along the saved history** from battle 1's files: no write-back, heal, growth or
    regeneration noise. This restores membership and table order, but its values are an approximation presented as
    carried state, and the in-progress battle still comes from the files. More code, and false precision.
  - **(c) Refuse to continue the campaign** with a notice ("saved before army carryover"). The battle could still
    be offered standalone.
  - **(d) Finish the battle, then end the campaign.**

## 14. Contradictions of Stage 39 pins

| Pin | Correction | Evidence |
|---|---|---|
| pins-army finding 9: "units sit on regiment orgs" | Only in level-3 battles. 145 of 212 reachable stems are brigade scale, with units on levels 2 and 0, and take brigade values without a draw. | corpus §0.8 |
| pins-army finding 7: f24 "set for orgs with a unit" | At regiment scale it marks the unit's regiment's brigade (`+0xa4`), level-3 units only. | bytes §7 |
| pins-army finding 7: the commander relink | Every install also sets f18. The update arm keeps the campaign commander when the file's commander holds another org. The append arm takes him. | bytes §2.2 |
| pins-army §5: the save holds funds `[0x7d0fa8]` and stock `[0x516f4c]` | Funds are zeroed at every battle load. Stock is rebuilt at every Armory open. | bytes §0.9 |

Everything else in findings 4, 7–10 and §2.2 stands, including the KernH → McDl merge counts, which
`reload_corpus.py` reproduces (231 update, 35 append, 249/44 leaders).

## 15. Open questions

1. **Which `Rng` drives the between-battle draws** (the vacancy-fill mints, regeneration, and the interlude's heal
   and growth). The original uses one CRT stream that the port does not model (rng.md port bound 7).
   - Tried: rng.md, `stat_roller` (srand(0) per call) and `ai_turn_driver.h`'s `chanceRng`.
   - The options are a campaign-owned CRT-backed `Rng` saved with the run, or the battle's `rng_`. A coordinator
     or Andy decision. The RNG is not something the code can settle.
2. **The largest org count any path reaches.** `All_War.btl`'s union of reachable org ids is 3,147, over the
   3,000-record org and org-delta tables. Its canonical path peaks at 1,886.
   - Tried: the union and the canonical path. Enumerating every path is exponential.
   - It decides only whether issue draft 1 is reachable, not the port.
3. Whether the regeneration's men draws reach anything. Regiment f13/f14 never reach units here. They feed
   `004ae0a0` (pins-writeback), the growth loss ratio and the Armory's cost formulas. Owners: pins-writeback and
   pins-interlude.

No oracle question: §2–§7 rest on bytes, and the corpus covers the shapes.

## 16. Port map

| Original | Port | Reuse / new |
|---|---|---|
| `004aa7d0` | `reloadRoster(CampaignArmy&, nextStem files, playerSide, weapons, Rng&) → std::vector<UnitRecord>` in a new `rules/campaign_army.*` | New driver. Parse with `loadOrgs/loadLeaders/loadUnits` (reuse) |
| `004ad770` + `004ade50/004adbf0/004addd0/004adc20/004add40/004adca0` | `mergeOrgs(army, nextOrgs, playerSide)` | New; pure on records; the quirks of §2.2–2.3 kept |
| `004ad6b0` | `mergeLeaders(army, nextLeaders)` | New |
| `004ad4d0` → `004ad5b0` | `fillVacancies(army, Rng&)`, in table order, no units | pins-interlude ports `004ad5b0`. The tiers exist on `BattleState` in `rules/leader_replacement.*`; the call needs an army-level entry with has-unit false |
| `004acd00/004acd40/004ad320/0046c0f0` | `regenerateRegiments(army, compactWeapons, Rng&)` | New. `roundHalfAway` (reuse). A compact weapon list helper (ID, UnitType, Full Supply over the numeric rows) is new |
| `004ad3b0` | `copyOrgToUnits(army, units, compactWeapons)` | New, about 15 lines |
| `004ae240` f24 | at battle build, over the army | Writer for pins-writeback / Armory readers |
| `00449ba0` / `004057a0` | `loadScenarioSet` split; `loadCampaignBattleSet`; `stageCampaignBattle` branch on `battleNum` | Reuse the map loaders, `resolveRoster`, `buildPlacement`, `buildBattleState` |
| CRT draws | `CrtRng : Rng` (MSVC LCG) | Hoist `stat_roller.cpp`'s LCG step |
| save | v7 `[armyorg i]`/`[armyleader i]` sections; `restoreBattle` given the carried set | `writeNumberedSections`/`parseNumberedSections` (reuse) |
| `004b5660`, the temp-table frees, the `[0x4f6178]` leak | not ported | — |

## 17. Issue drafts (out of scope)

1. **Org table capacity.** The original allocates 3,000 orgs (`405ce1`) and 3,000 org-delta records. The merge
   appends without a bound check.
   - `All_War.btl`'s reachable org-id union is 3,147, so some long path may overflow the original's heap.
   - The port has no fixed cap. Decide whether to cap, warn or ignore once open question 2 is answered.
2. **`004addd0` pool-hit quirk** (pins-army draft 3, now with counts). It returns org 1 instead of the holder, so
   the commander relink installs L while L stays in another org's pool (81,942 pairwise installs).
   - A later chain run can then hand L a second command.
   - Rule: port it faithfully as a quirk, or treat it as a bug with a `DEVIATION`.
3. **Duplicate pool entries** from §2.3. Inferred harmless. Port faithfully unless a reviewer finds a reader that
   double-counts.
4. **campaign.md's "Army carryover" rewrite** (pins-army draft 1) should take this file's §0–§7.

## 18. Sizing (functions and state)

- **New functions:** `mergeOrgs` (with 6 relink helpers), `mergeLeaders`, `fillVacancies`, `regenerateRegiments`
  (with the draw helper and `0046c0f0`'s count), `copyOrgToUnits`, `reloadRoster`, `loadCampaignBattleSet`, a
  compact weapon index, `CrtRng`, and the save v7 writer/reader plus the v6 path.
- **New state:**
  - `CampaignArmy { std::vector<OrgRecord> orgs; std::vector<LeaderRecord> leaders; }` in `CampaignRun`;
  - the typed fields of §11 on `OrgRecord` (12 ints and a fixed pool), `LeaderRecord` (4) and `UnitRecord` (3);
  - the campaign `Rng`.
- **Touched:** `loadScenarioSet` (split), `stageCampaignBattle`, `restoreBattle` (carried set),
  `save_file.*` (v7). The army-level entry into the Stage 15 chain is pins-interlude's.
- **Tests:**
  - a corpus test pinning `reload_corpus.py --counts` lines, or at least KernH → McDl1 and the TOTAL zeros;
  - a seeded `--vector` digest test against `regenerateRegiments` + `copyOrgToUnits`;
  - save round-trips for v7 and the chosen v6 path.
