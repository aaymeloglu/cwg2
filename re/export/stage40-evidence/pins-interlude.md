# Stage 40 pins: the interlude (heal, report, growth, the 0x3d8 screen)

Scope: `004ab480` with `004acc40`, `004acac0`, `004ac990`, `004ac790`, `004add00`, and `004ad5b0`/`004ad510` as
called from it; the hospital report `0x3d8` (`00401000`, `004013b0`); growth `004aab80` with `004aae70`,
`004ab0f0` and `004ab390`/`3e0`/`430`; what `[0x4ec1d4]` and "total turns" are; the sequence against PR 1.

Labels: **(bytes)** read this pass with `re/export/stage15-evidence/disasm.py` (root checkout);
**(decomp)** Ghidra export only; **(corpus)** `iso/CWG2DATA`, counted with `interlude_corpus.py` (this
directory); **(inferred)**. String ids come from `stage39-evidence/string_slot.py`. Record layouts are pins-army's
(Stage 39) and are not repeated. Owners cited: **pins-writeback** (`004adf70`, `004ae1d0`, leader `+0x94`,
`+0x84/+0x88`, the mint flag `+0x98`, org `+0xe0/+0xe4` readers) and **pins-reload** (`004aa7d0`, the relinks
including `004adca0`, the Armory pass-through).

## 0. Headline findings

1. **The pass is five leader loops and one org loop, in a fixed order** (bytes `4ab480..4ac790`): heal rolls;
   the health table; promotions (org loop); returns to duty; temporary commands; deaths and retirements;
   new hospitalisations. Then every leader's `+0x94` is cleared (`4ac747`). §2.
2. **The heal roll** `004acc40` (bytes): `Δ = rand()%100 − 25`, clamped so health stays in 0..99; `Δ` goes to the
   leader delta `+0`. Health < 61 sets `+0x94`. If the leader was not already out (`+0x90 == 0`) and health < 61:
   `+0x90 = 1`, delta `+0x10 = 1` ("newly hospitalised"), and **`004ad5b0(leader +0x88)`** refills that org, with no
   commander or bounds check. Only leaders with health 1..98 roll (`4ab5b4..4ab5bb`).
3. **Promotions happen here, not only in the Armory.** For each org whose f18 leader (`+0xac`) is eligible,
   `004ac990` promotes that leader one rank when the BRANCH *target* rank index (`+0x12c[side*4 + level]`) is
   senior to his rank index, then draws `rand()%3` nine times, each giving +1 to u6, u7 or u8 (capped 99).
   The draws and the promotion happen **before** the gate that only suppresses the report line
   (regiments in a brigade-scale battle, `4ab7b8`). §2.4. The corpus says this is routine, not rare: the
   files' f18 leaders give 66,987 candidates over 212 stems, 16,404 after the org gates and the leader's
   health/out-of-action (`interlude_corpus.py`; leader `+0x9c` not modelled). Shiloh4H alone: 107, mostly
   regimental commanders whose lines are suppressed. BRANCH column mapping checked: no target lookup misses,
   and the targets read as historical ranks (Union brigade Colonel, Confederate brigade Brigadier Gen).
4. **The org loop's eligibility reads leader `+0x9c`**, the resolver's "commands an org a unit is attached to"
   flag (`00408b70` final pass, decomp). So `+0x9c` changes promotions and growth (§3). It is not "report
   only" (corrects pins-army §1 table and §7.5). Its other leader-table writer is the in-play detach
   (`46bc16..46bc5d`, bytes): unit `+0xc0` := 99999, org `+0xd0` := 99999, leader[org `+0x68`] `+0x9c` := 0.
   The detach leaves the unit's resolved `+0xc4` stale, and the resolver's attachment pass reads `+0xc4`
   (decomp), so any resolver call after a detach (each fill in §2.2/§2.7, the mint) sets the flag again
   (inferred). (`00406beb` and `004bdc12` are other tables: the weapon reader and `[0x7d0fc0]`.)
5. **Deaths and retirements rewire commands and can rename orgs** (bytes `4abd77..4ac4e5`). After a 634/636/637
   line, the org's current commander becomes its permanent commander (`+0x64/+0x68/+0xa8/+0xac`), and when the org's
   name equals `00474170`'s generic name for the departed leader ("Surname's Bde"), the org is renamed for the new
   one (`strncpy` 0x27 at `4ac441`, string 640). The rename writes org `+0x04`, which carries in the campaign.
6. **Growth draw order is leaders first, then orgs** (bytes `4aac53..4aae5e`), after the f23 propagation. Inside
   `004ab0f0` the order is u7 `+0x6c`, u8 `+0x70`, u6 `+0x68`, each with `n` draws compared against **itself**.
   (pins-army 6b listed org growth first.)
7. **The growth `n` for division and corps commanders reads `org[leader index].+0xd0`** (`4aad2d`, `4aad93`:
   `edi` steps 0xe8 per leader, `4aae02`). A quirk: it picks between the averaged and the raw `n`. Issue draft 1.
8. **`[0x4ec1d4]` is `lyear`** of the battle just fought: `0x4eb958 + 0x87c`, written by `loader_ReadScfMetadata`
   from the `lyear=` key (`472367`, key string `4ed910`), 0-based from 1861. **"Total turns"** is
   `ui_ComputeTotalTurns` `00470410` over the same block's first/last dates (`0x4ec1ac`/`0x4ec1cc`, pushed by value
   at `4aae76..4aae97`). Both are the fought battle's: the next `.scf` is read into `[0x4f6178]`, not `0x4eb958`
   (`4aab41..4aab48`). Corpus: lyear ∈ {0,1,2,3}; 134 of 212 stems have < 30 turns.
9. **A divide by zero gives 0, not a trap.** `00475250` rounds with `fistp qword` and returns the low dword
   (`4df1e1..4df1e7`), so ±inf and NaN round to 0 (inferred: x87 invalid masked). Count 0 in `004aab80` gives n = 0.
   f13 == 0 in `004aae70` gives loss 100 and f9 := 1. One shipped org has f13 == 0 (a regiment, Stones*, no unit).
   The zero count is the **common** case, not an edge: 10,095 division/corps commanders over 212 stems have
   count 0 in `004ab390`/`3e0`/`430` before the `+0x9c` and `org[i].+0xd0` gates (corpus, unit ownership
   approximated from `.UDT` f1/f22). So the port's non-finite → 0 guard is exercised in most battles, and its
   correctness rests on the masked-exception inference (§10.2).

## 1. The sequence against PR 1

Original (bytes):

```
0x3d7 click 2 → advance → g_NextBattleName
  "EC"/"LC"/"WC" (3-byte repe cmpsb vs "EC" 4f0ed4 / "LC" 4f0ed8 / "WC" 4f0edc, 42d57a..42d5b7) → push 0x3db @42d62e   (no write-back)
  >1 token → [0x4ed188]=1 → push 0x3e3 @42d5eb
      0045a550: g_CampaignSideFlag = [0x503bfc] (45a66c; [0x503bfc] was copied from [0x4ed15c] at 459edd,
                so a no-op) → g_NextBattleName = pick → 004adf70 @45a6f3 → 004ab480 @45a6f8 → push 0x3d8
  else → 004adf70 @42d607 → 004ab480 @42d60c → push 0x3d8 @42d613
0x3d8 done (cmd 3): audio_StartSample(3,1); [0x4fe538]==0 → 004aab80 → push 0x3da (decomp 00401000; push @401239)
0x3da command 0 → 004aa7d0 (pins-reload) → 0x3e2
```

No other `rng_RandCrt` draw lies between `004ab480` and `004aab80` on this path. The only candidate,
`audio_SpeechCommand` via `state_ExitPhase`, fires only when leaving `0x3e0` (decomp `0043cf70`). The other
reachable callers are assert and file-error paths (callgraph BFS, this pass).

The 651 save precedes all of it. The original writes the 651 save at the battle-end prompt, before `0x3d7`
(pins-flow). The port's resume (`resumeAtResult` → `openResultScreen` → `recordBattle` once) re-enters the
result screen. A write-back hooked at the **second click** therefore runs exactly once per resume, and the
651 save must hold the **pre-write-back** tables, as the battle state already does.

Where PR 2 hooks in (`shell/campaign_flow.cpp`, `shell/screens/battle_screen.cpp`):

| Step | PR 1 today | PR 2 |
|---|---|---|
| Result click 2 | `CampaignCalls::advance` → `continueCampaign(ctx, column)` | The callback must hand over the ended battle before the screen goes: the `BattleState` (orgs, leaders, units), its `Rng` state, and the fought scenario's `level`, `lyear` and turn count. `advanceCampaign` has already moved `currentStem` by then, so capture these from `model_.set.info` first. Park them on `CampaignRun` as transient state; nothing saves between 651 and the next battle. |
| `kNextBattle` | `stageCampaignBattle(nextStem)` | write-back (pins-writeback) → `004ab480` (§2) → `GamePhase::HospitalReport` |
| `kChoice` | choice screen → `commitCampaignChoice` → `stageCampaignBattle` | Same, but the write-back and `004ab480` run in `commitCampaignChoice`, after `commitBattleChoice`. The parked battle must survive the choice screen. |
| `kCampaignEnd` | `0x3db` | unchanged: no write-back (bytes above) |
| `kNotFound` | abandon | unchanged |
| Hospital done | — | `004aab80` (§3) → Armory pass-through (pins-reload) → reload → briefing |

## 2. `004ab480`: the between-battles leader pass and the report writer

### 2.1 Setup (bytes `4ab480..4ab59d`)

- `loader_BuildDataPath("", 3)` (the campaign directory), `getcwd`, `chdir` into it; restored at the end.
- Re-allocates and zeroes the leader delta table `[0x516da0]` (7000 × 0x14) and the org delta table `[0x516f40]`
  (3000 × 0xc) with `calloc` (`004df330(n, 1)`).
  - Leader delta: `+0` heal Δ, `+4/+8/+0xc` Δu6/Δu7/Δu8, `+0x10` newly hospitalised.
  - Org delta: `+0` Δf10, `+4` Δf9, `+8` dismissed (the Armory's `004cea00`).
  - Readers: this pass, `004aab80`'s callees, and the Armory (`004cd3c0`, `004cd950`, `004cdf50`, `004ce9d0..004ceb10`).
    They are zeroed again at every battle load (`004ae240`) and at `.SAF` load (`004ae3c0` ← `0040bfa0`)
    (bytes, xref scan). So they live for one interlude.
- Opens `"%s%d.txt"` (`4eb26c`) with `"wt"` (`4ed24c`) for d = 0, 1, where the stem is `g_CampaignBtlName`
  (`0x517ab4`) through `00474f20`. That is the campaign `.BTL` stem: `BULLRUN0.TXT`, `BULLRUN1.TXT`. File d gets
  the lines for leaders of side d (`+0x54`). Text mode, so `\n` is written as CRLF.
- Each section header goes to a side's file at most once. Two per-side flags (`[esp+0x30/0x34]`) are set to 1
  before §2.3, §2.4 and §2.5; §2.6/§2.7/§2.8 share §2.5's flags.

### 2.2 Heal rolls (bytes `4ab59f..4ab5d3`, `004acc40` at `4acc40..4accf9`)

For each leader i in table order with health `+0x78` ≠ 99 and > 0:

```
d = rand() % 100 − 25                         4acc43..4acc54 (idiv, rand ≥ 0)
if h + d > 99: d = 99 − h; elif h + d < 0: d = −h
h += d; legacyDelta[i].+0 = d
if h < 61: +0x94 = 1
if +0x90 == 0 and h < 61: +0x90 = 1; +0x94 = 1; delta[i].+0x10 = 1; 004ad5b0(+0x88)
```

- `004ad5b0(org)` (decomp, the same tiers as `00462e60`) uses `004ad510` as its apply step, not `00463600`:
  - org `+0x64` := L id; L `+0x84` := org id;
  - **if org f18 `+0xa8` == 99999, f18 := L id**;
  - no unit write; then `loader_ResolveRosterRefs`.
  - Tier 2's refill recurses through `004ad5b0` itself, so the recursive fill uses `004ad510` too.
  - Only the mint `00462f90` draws, once, `rand()%20` (port: `tier6Mint`).
- `+0x88` is pins-writeback's. The call has no check. A pool leader's `+0x88` is the org whose pool names him
  (port `leaderOrgIdx`), so a wounded pool leader triggers a refill of that org's command (inferred).

### 2.3 Section 1: Name / Health / Condition (bytes `4ab5d5..4ab675`; `004acac0` at `4acac0..4acc3a`)

For each leader with health > 0 **or** `+0x94` ≠ 0: the side's header **620** "Name\tHealth\tCondition\n\n" if
pending, then `004acac0`. The header therefore appears in practice for both sides (any healthy leader qualifies).
`004acac0` writes `"%s\t%d\t%s\n"` (`4fb964`) = name `+0x04`, health (after the roll), condition. It
writes nothing when no row matches. Δ is the leader delta `+0`.

| Health | Other | Condition (id) |
|---|---|---|
| ≤ 0 | `+0x90 == 0` | 619 Died in Combat |
| ≤ 0 | `+0x90 != 0` | 621 Died in Hospital |
| 1..19 | — | 622 Retired From Active Duty |
| 20..49 | Δ < 0 / Δ ≥ 0 | 623 Critical and Deteriorating / 624 Critical, but Stable |
| 50..74 | `+0x90`, Δ < 0 / Δ ≥ 0 | 625 Serious and Deteriorating / 626 Serious but Improving |
| 75..98 | `+0x90 != 0` | 627 Granted Furlough |
| 50..98 | `+0x90 == 0` | none (625/626 need `+0x90`; the 50..74 fall-through reaches 627 only with it clear) |
| 99 | `+0x90 != 0` | 628 Fully Recovered |

Slots: 619..628 are `[0x5e0ab0 + 4*(451..459)]` (`(&g_ResourceStringCache)[0x1c3..0x1cb]`).

### 2.4 Section 2: Promotions, the org loop (bytes `4ab67b..4ab914`; `004ac990` at `4ac990..4acabd`)

For each org o in table order, with L = o `+0xac` (f18, resolved):

- **Eligible** when:
  - scale (`[0x4ec18c]`) == 3: o `+0xd0` ≠ 99999 or L `+0x9c` ≠ 0;
  - scale ≠ 3 and o is a regiment (`+0xd4 == 3`): its brigade `org[o+0xa4]` has `+0xd0` ≠ 99999;
  - scale ≠ 3, other levels: o `+0xd0` ≠ 99999 or L `+0x9c` ≠ 0.
- Then: assert `0 ≤ L < g_NumLeaders` (`4ab755`; f18 resolves in all 233,891 shipped orgs, corpus);
  L health > 0; L `+0x90 == 0`; **`004ac990(L)` returns 1**; and not (o level 3 and scale 2).
- `004ac990(L)`:
  - Reads BRANCH `[0x7d0cd8] + branch*0x18c + 0x12c + 4*(level + side*4)`. `branch` is L `+0x5c` (resolved branch
    index), `side` is L `+0x54`, and `level` is the level of **L's own org** `org[L+0x88].+0xd4`, not o's.
    `+0x12c` is the resolved "target" rank array (`docs/formats/branch-rank.md`; cols 8+6L Union, 9+6L Conf).
  - If target index < L `+0x64`: `+0x64 −= 1`; `+0x60` := RANK row id; then 9 × `rand()%3`: 0 → u6 `+0x68`,
    1 → u7 `+0x6c`, 2 → u8 `+0x70`. Each gains +1 if < 99, with delta `+4/+8/+0xc` += 1. Return 1. Otherwise
    return 0, with no draw.
- On success: if the side's flag is pending, write `"\n\n\n"` (`4f79e8`), `"\t"` + **629** "Promotions\n", and
  `"\n"` + **699** "Name\tUnit\tPromoted To\n\n". Then write `"%s\t%s\t%s\n"` (`4fb8f4`) = L name, o name
  `+0x04`, the new rank's name (RANK `+0x04`).
- Strings 630 and 635 (valour and plain promotion sentences) are loaded but not used here (no reference in
  `4ab480..4ac790`, bytes).

### 2.5 Replacements: returns to duty (bytes `4ab914..4abb57`; `004ac790`, `004add00`)

From here on, the side's header is **700** "\n\n\tReplacements\n\n", once per side, shared by §2.5–§2.8.

The org name used in sentences, **org'**, is the org name when the org is level 2 (`4aba18`), else **701**
"the " + name. o = L `+0x88`; C = o `+0x68` (current commander).

For each leader L with health ≥ 99, `+0x90 != 0`, `0 ≤ +0x88 < g_NumOrgs`, and C ≠ L:

- Write **632** = (rank L, name L, org', rank C, name C).
- Call `004ac790(L)`.
- Set L `+0x90 = 0`.

`004ac790(L)` (bytes) puts L back at his post:

- o2 = the first org with id == L `+0x84`. If there is none, L `+0x84/+0x88` := 99999 and `+0x80` := 0.
- If o2 f18 `+0xa8` ≠ L id:
  - if o2 has a free pool slot (`004add00`: any of `+0xb0..+0xbc` == 99999), call `004adca0(L +0x84, o2)`
    (pins-reload);
  - else L `+0x84/+0x88` := 99999 and `+0x80` := 0.
- Else (L is o2's permanent commander), with T = o2 `+0x68`, find the first org o3 whose f18 == T id.
  - If found: T `+0x84/+0x88` := o3; and if T ≠ L, call `004ac790(T)`, then o2 `+0x64/+0x68` := L.
  - If not found (a minted T has no f18 org, inferred): `004adca0(T id, o2)` if o2 has a free pool slot, else clear T's
    `+0x84/+0x88/+0x80`. **L is not reinstated as commander** here, although 632 says he returns. The next
    reload does not reinstate him either (corrected by the whole-stage audit, #201): its relink `004addd0(L)`
    finds o2 first through o2's f18 (flag 1), and `cmp eax,ebp; je 4ad99b` (`4ad91a`) skips the install, so
    o2 keeps T. L stays o2's f18 with no command and no pool slot, and tier 5 never frees a referenced
    leader: he is benched for good. **Ported as DEVIATION (#201), Andy 2026-12-04:** the port reinstates L
    here (o2 `+0x64/+0x68` := L) and at a post the #189 vacate emptied (deviations row 18).

### 2.6 Replacements: temporary commands (bytes `4abb57..4abd61`)

For each L with `+0x90 != 0`, `+0x94 != 0` and 20 ≤ health < 99, write **633** = (rank C, name C, org',
rank L, name L). There is no state change.

### 2.7 Replacements: deaths and retirements (bytes `4abd61..4ac501`)

For each L, with o = L `+0x88` (asserted in range):

| Case | Writes | Line | Fill |
|---|---|---|---|
| health ≤ 0, `+0x94 != 0` | `+0x90 = 0` | **634** (rank, name, org') mortal wound | none |
| health ≤ 0, `+0x94 == 0`, `+0x90 != 0` | `+0x90 = 0` | **636** perished in hospital | `004ad5b0(o)` |
| 1 ≤ health ≤ 19 | `+0x90 = 0`, **health = 0** | **637** amputation, retired | `004ad5b0(o)` only if o `+0x68` == L |
| otherwise | — | — | — |

After any of the three, with N = o `+0x68` (read after the fill):

- Write **648** "His unit is now led by %s %s.\n" = (rank N, name N).
- **Rename**: g = `00474170(L name, L +0x5c, o level)`. If `strcmp(g, o name) == 0`:
  - g' = `00474170(N name, N +0x5c, o level)`;
  - `strncpy(o +0x04, g', 0x27)`;
  - write **640** = (rank N, name N, g, g').
- o `+0x68` := N, `+0x64` := N id, `+0xac` := N, `+0xa8` := N id. **N becomes the permanent commander (f18).**

`00474170(name, branchIdx, level)` (decomp) builds the last word of the name (`004745e0`: reverse, copy to the
first space, reverse), then `"'s "` (`4f6744`), then the BRANCH suffix string for the level:
`+0x2c + level*0x28` (suffix 1..4: Corps / Div / Bde / Reg for infantry). Its two special cases (level 2 at scale 2,
level 3 at scale 3) read `+0x7c`/`+0xa4`, the same cells. Example: "Gordon's Bde". Corpus: 12–19 rename
candidates per 62_EAST stem.

The **minted** leader's name, which these lines print, is `suffix(level+1) + " Leader #k"` (`4f495c`). k counts
up from 0 until `0041d5a0` finds the name unused (decomp `00462f90`). The port's mint builds no name. The
report needs it, and pins-writeback owns the mint.

### 2.8 Replacements: new hospitalisations (bytes `4ac501..4ac72c`)

For each L with leader delta `+0x10` ≠ 0 (set in §2.2), with o = L `+0x88` and C = o `+0x68`, write:

- **638** = (rank L, name L, org');
- **639** = (org', rank C, name C).

### 2.9 Cleanup (bytes `4ac72c..4ac753`, decomp)

Every leader's `+0x94` := 0, the files are closed, and `chdir` goes back. So `+0x94` is 0 again before
`004aab80` and the next battle.

## 3. `004aab80`: growth (bytes `4aab80..4aae65`, `4aae70..4ab0eb`, `4ab0f0..4ab389`, `4ab390..4ab478`)

### 3.1 Propagation (one pass, table order)

- Scale 2, level-2 org: `org[+0x9c].f23 += f23` (division), then `org[+0x94].f23 += f23` (corps).
- Scale 3, level-3 org: `org[+0x9c].f23 += f23`. That is the **division**, not the brigade; the brigade got
  its mean in the write-back (`004ae0a0`, pins-writeback).
- Neither index is checked. All shipped level-2/3 orgs resolve their ancestors (corpus `anc_bad` = 0).
- The pass is `+=`, and no function here zeroes `+0xe0`. A division's or corps' f23 therefore accumulates across
  interludes unless a writer resets it. That changes `n` from the third battle on. **Dependency on
  pins-writeback** (every `+0xe0` writer).

### 3.2 Leaders (table order), then orgs (table order)

For leader i with o = `+0x88` in range and o `+0x64` == i's id:

| Scale | o level | Extra test | raw |
|---|---|---|---|
| 2 | 1 | i `+0x9c` ≠ 0 | `round(o.f23 / 004ab3e0(o))`: level-2 orgs with `+0x9c == o`, with a unit |
| 2 | 0 | `org[i].+0xd0` ≠ 99999 | `round(o.f23 / 004ab390(o))`: level-2 orgs with `+0x94 == o`, with a unit |
| 3 | 1 | `org[i].+0xd0` ≠ 99999 | `round(o.f23 / 004ab430(o))`: level-3 orgs with `+0x9c == o`, with a unit |
| otherwise | | | `o.f23` |

- "With a unit" means `+0xd0 ≠ 99999`.
- `org[i]` indexes by the **leader** index (§0.7). For i ≥ `g_NumOrgs` it reads a zeroed record: in a
  campaign the org table is calloc'd at 3000 rows (`4052e2..405308`: the exact count only when `g_EditorMode`
  `[0x4ec248]` and `g_IsCampaignGame` `[0x5811ac]` are both 0, else 0xa9ec0 = 3000 × 0xe8), so `+0xd0 == 0`
  reads as "has a unit". Past row 3000 it reads beyond the block (inferred).
- Then `n = raw / 2` (C division, toward zero, `4aade8..4aadeb`), capped at 20 with no floor, and
  `004ab0f0(i, n)` is called.
- After all leaders, every org j gets `004aae70(j, min(f23/2, 20))`.

### 3.3 `004ab0f0(leader, n)`: three blocks, u7, u8, u6

For each stat s in (u7 `+0x6c`, u8 `+0x70`, u6 `+0x68`):

```
sum = 0; repeat n: r = rand()%100; if r==0: sum−=1; if r==1: sum−=2; if s < r: sum+=1      (s re-read each draw)
step = round(sum*0.5); clamp [−3, 5]; if turns < 30: clamp [−2, 3]
s' = clamp(s + step, ≤99 first, then ≥1); delta[+8 / +0xc / +4] += s' − s
```

Health, side and out-of-action are not tested: every commander grows, the AI's included.

### 3.4 `004aae70(org, n)`: f10, then f9

```
sum as above with s = f6 (+0x6c, never written here)
step = round(sum*0.5)
loss = 100 − round(f14/f13 * 100.0)        (x87: fild f14, fidiv f13, fmul 100.0)
if loss > 20: step −= 1; if loss > 40: step −= 1
clamp [−3, 5]; if turns < 30: clamp [−2, 3]
f10 (+0x7c) += step, clamped ≤99 then ≥1; orgDelta[+0] += the applied step
T = [0x4fb870 + (side*5 + lyear)*4]        side = +0x84; side 0 (Confederate) 60 53 46 39 32 | side 1 (Union) 55 53 51 49 47
Δ9 = round((T*(f13 − f14) + f9*f14) / f13) − f9      (integer numerator, x87 divide)
if round(n*0.5) > loss: Δ9 += 1;  if round(n*0.2) > loss: Δ9 += 1
f9 (+0x78) += Δ9, clamped ≤99 then ≥1; orgDelta[+4] += the applied Δ9
```

- Constants (bytes): `0x4ea580` 0.5, `0x4ea588` 100.0, `0x4ea590` 0.2. `round` is `00475250`:
  round half away from zero (`fadd/fsub 0.5` by the sign test at `47525c`), then `fistp` m64, low dword.
- `[0x4ffe2c]` (the FDIV-bug path) is 0 on any modern CPU (inferred). Ignore it.
- f9 drifts toward T for **every** org, including orgs not in the battle: Δ9 ≠ 0 whenever f14 ≠ f13.
- `lyear` is 0..3 in the corpus, so the index stays within each side's five entries (corpus).
- Side 0 is Confederate: BRANCH stores the Confederate columns at the lower offsets and `004ac990` indexes
  them with `side*4` (`docs/formats/branch-rank.md`), and the port's side 0 is Confederate. So the declining
  row is the Confederacy's (inferred from that convention; the table values are bytes).

## 4. The hospital report screen `0x3d8`

pins-screens §2.5 pins the art (`hospital.lbm`), the widgets (up (22,78), down (22,386), done (590,439), commands
1/2/3, hovers 125/126/127, cursors 6/5) and the music (id 12 `Grace.wav`). They are not re-derived here. New or
exact this pass:

- **Text source** (decomp `004013b0`): `"%s%d.txt"` from the `.BTL` stem and `g_CampaignSideFlag`, in the
  campaign directory, opened `"rt"` (`4eb268`). `fgets` 255-byte reads are concatenated into a 300,000-byte
  buffer, so the buffer is the file. A missing file gives an empty panel. **Only the human side's file is shown.**
- **Paint** (bytes `004d5ee0`): `004d5ee0(−1, text, [0x5f4128], fb, rect (71,45)-(622,429) (`4eb248`), align 0,
  skip = scroll)`.
  - Lines start at x = 71. The first is at y = 45, then y += 14 while y + 14 ≤ 429: **27 lines** per page.
  - Skipped lines are measured but not drawn and do not advance y.
  - `\n` ends a line. Wrap is on rect width 551, breaking after a space or `-`; leading spaces after a wrap are
    skipped. The wrap measure adds `advance[ch]` only. That is PR 1's `wrapCentered` rule (`campaign_end_screen`).
  - **Tab** (`4d60e8..4d60fe`): the tab anchor starts at the line start; on `\t`, anchor += 180 and pen = anchor.
    Tab stops are therefore at x = 71 + 180k, regardless of the text before them, which can overlap. Glyph 9 has
    width 0 and no cell (`004d55c0` zeroes widths, only 0x20..0x7e and the extended set are filled), and
    `004d5970` returns on a null cell (`4d5978`).
  - Colour −1 is the preserve-ink glyph blit `004d5970`. This painter applies no f/j/y kerning.
- **Font** `[0x5f4128]` (bytes `49fba6..49fbc5`) = `004d55c0([0x5f4e34] main sheet FONTS.LBM, col 0, row 0x41,
  ext col 0xe0, ext row 0x5d, w 16, h 14, adv 14)`. As a `CarveSpec`: `{0, 0x41, 0xe0, 0x5d, 16, 14, 14}`.
- **Scroll** (`00401260`/`004012d0`/`004012e0`):
  - page = (429 − 45) / 14 = 27;
  - with ≤ 27 lines, both arrows are disabled;
  - otherwise up is enabled iff scroll ≠ 0 and down iff scroll + 27 < lines;
  - commands 1/2 step one line;
  - the same rules as `CampaignEndScreen::canScroll*`.
- **Done** (cmd 3): sample 3, then (interlude) `004aab80` and `0x3da`.
- **Content**: exactly §2.3–§2.8 for the human side, in that order. No oracle capture shows `0x3d8`: capture 45 is
  `0x3dc` (pins-screens D4).

## 5. RNG draw order (`rng_RandCrt` 004df000 only; `rng_RandGame` is not used)

1. `004ab480` §2.2, leaders in table order with health 1..98: one `rand()%100`. If the leader is newly out and the
   fill reaches the mint, one `rand()%20` follows at once, before the next leader's roll.
2. §2.4, orgs in table order: for each eligible org whose f18 leader passes health > 0 and `+0x90 == 0` and is
   promotable, nine `rand()%3`. This also happens for suppressed regiment lines.
3. §2.7, leaders in table order: a 636 fill, or a 637 fill when L still commands, may reach the mint: one
   `rand()%20`.
4. (Hospital screen: no draws.)
5. `004aab80`, leaders in table order: `3n` × `rand()%100` (n for u7, then u8, then u6).
6. `004aab80`, orgs in table order: n × `rand()%100` each.

The CRT seed at this point is whatever the last reseed left. The last reseed is the per-command `srand(tick)` in
`0044bd20` or the `srand(0)` in `00466b80` (`re/notes/rng.md`), so the stream values cannot be reproduced. The port
has no CRT stream object. It reproduces the **order, count and modulus** of the draws through its `Rng`
(`roll(0,99)`, `roll(0,2)`, `roll(0,19)`). That is the same bound every other `rng_RandCrt` site in the port has.
`rand()%100` from 0..32767 is not exactly uniform (0..67 are 1/32768 likelier), which the port's `roll` ignores.

## 6. Corrections to Stage 39 pins

| Stage 39 | Bytes say |
|---|---|
| pins-army 6: heal roll → "below 61 … out of action and refilled" | Also: `+0x94` set below 61 whatever `+0x90` is; the refill is of `+0x88`'s org with no check; heal Δ is clamped and stored as the delta (§2.2). |
| pins-army 6: report = "leader name, org name, rank name" under unresolved headers | That is only the promotions table. Seven sections, nine condition strings, and 15 sentence ids (§2). |
| pins-army 6b: org growth, then leader growth | Leaders first, then orgs (§0.6). |
| pins-army 6b: regiment counter → "its `+0x9c` org" | `+0x9c` is the **division** (§3.1). |
| pins-army 6b: leader n "averaged … halved and capped" | Averaged only in three cases, two gated by `org[leader index]` (§3.2). Leader stats are compared with themselves; no loss terms. |
| pins-army §1 table and §7.5: leader `+0x9c` report-only, #54's writers | `+0x9c` is the resolver's attachment flag (`00408b70`: commander of an org some unit's f22 names). It gates promotions and the growth `n`. |
| pins-screens §2.5: done → `004aab80` | Also `audio_StartSample(3,1)` first. Font carve and tab rule are exact here (§4). |

## 7. Executable evidence

`interlude_corpus.py` (this directory) prints, per campaign battle stem (212 stems over the 17 `.BTL`):

- `level`, `lyear` and turns;
- the heal-roll population;
- f13 == 0 orgs;
- unresolved ancestors;
- zero counts for the averaging helpers;
- promotion and rename candidates.

Totals: level 2/3 = 145/67; lyear {0:14, 1:91, 2:61, 3:46}; 134 < 30 turns; 107 leaders at health 1..98 in
the files; 5 f13 == 0 rows (one org, none with a unit); 0 unresolved ancestors; 10,095 zero counts;
66,987 promotion candidates, 16,404 past the gates the files can evaluate; 30,323 rename candidates.

`total_turns` mirrors `00470410` (365-day years, 0-based stored month/day, `+1` only when ≥ 0). The port's
`battleTurnCount` (`gamedata/turn_schedule.cpp`) uses a real calendar and always adds 1. The two agree
except across 29 February of a leap year and for a negative span (by reading; not run). Reuse it, but note
the bound.

What it can check executably once ported:

- a unit test of `004aae70`/`004ab0f0` against hand-computed rows from these files with a scripted `Rng`;
- the report text layout against §2's strings;
- the rename predicate against the corpus candidates.

No dump covers the interlude. Andy declined oracle sessions, so the content logic rests on bytes, and the
reviewer checks the bytes for §2.

## 8. Port map

| Original | Port |
|---|---|
| `004ab480` + `004acc40`, `004acac0`, `004ac990`, `004ac790`, `004add00` | **New** `rules/campaign_interlude.{h,cpp}`: `runInterlude(BattleState&, Rng&) → InterludeReport{text[2], leaderDeltas, orgDeltas}`. It runs on the ended battle's state (the units are still there, as in the original, and the tiers read them). |
| `004ad5b0` / `004ad510` | **Reuse** `rules/leader_replacement.cpp`'s `replaceOrgLeader` tier chain. Expose an org-index entry with a 004ad510 apply (f18 fill when empty; no unit write) beside `applyReplacement`. Do not fork the tiers. |
| `00462f90` name | Extend `tier6Mint` to build `suffix(level+1) + " Leader #k"` (the report prints it). |
| `00474170`/`004745e0` | New small helper (generic org name); BRANCH suffixes are `BranchRow::raw[2..5]`. |
| `004aab80`, `004aae70`, `004ab0f0`, `004ab390/3e0/430` | **New** `growArmy(BattleState&, GrowthInputs{scale, lyear, totalTurns}, Rng&, deltas&)` in the same file. Reuse `roundHalfAway` (`rules/combat.h`, = `00475250`), with a guard that a non-finite quotient rounds to 0. Reuse `battleTurnCount` for `00470410` (bound in §7). |
| BRANCH target `+0x10c/+0x12c` | Add `BranchRow::targetRankId` (cols 8+6L/9+6L) and resolve to an index as `maxRankId` is. |
| State the tables lack | Leader: name, branch row index (`+0x5c`), `+0x94` (pins-writeback), `+0x84/+0x88` (pins-writeback), `+0x9c` derived (units' `attachedOrgIdx` → that org's commander), subject to §10.4. Org: name (mutable), f6/f9/f10/f13/f14/f23, mutable f18 (`u18LeaderIdx` + id), ancestor indices `+0x94/+0x9c/+0xa4`, `+0xd0` (`orgHasUnit`). |
| `0x3d8` `00401000`/`004013b0` | **New** `HospitalReportScreen` (`GamePhase::HospitalReport`). Reuse `ReportScreen`'s backdrop and done handling, `CampaignEndScreen`'s scroll arrows and `wrapCentered`, and `ui/font_atlas.cpp` (new `kHospitalFontSpec`). The tab-stop painter (anchor + 180) is new; `CampaignEndScreen`'s `004d6130` tab steps differ. Text comes from `InterludeReport.text[side]`, not a file. |
| `shell/campaign_flow.cpp` | The hooks in §1. |

Sizing: about 13 original functions (8 new, 3 reuse with a variant, 2 tiny helpers) and **one new screen**,
plus the table fields above (shared with pins-writeback and pins-reload).

## 9. What the native save must hold

There is no save point between the 651 prompt and the next battle, so the interlude itself is never saved.
Its **results** live in the campaign tables and must be in every battle-2+ save:

- leader: health, `+0x90`, rank `+0x60/+0x64`, u6/u7/u8, `+0x84/+0x88`, and the minted leader's name;
- org: commander `+0x64/+0x68`, f18 `+0xa8/+0xac`, pool slots, **name** (640 rename), f9/f10, f23 (accumulated).

The full-table requirement is pins-writeback/pins-reload's.

- The deltas are not saved; they live for one interlude.
- **The report text for the human side** must be saved. The in-battle "Hospital Report" (`0x9cd9`, Ctrl-H,
  `[0x4fe538]=1`) re-reads the file during the next battle (pins-screens §2.5). The port holds it in memory, so
  the save must carry it. The original's file persists on disk, even across campaigns (a stale file shows in battle 1 of a new campaign).
- The RNG: the 651 save already carries the battle's `Rng` state. The interlude must draw from that `Rng`
  (parked with the ended battle), so a resume replays the same heal and growth rolls.

**Loading a v6 save taken in battle 2+** (no campaign tables, no report text). Options, for Andy:

- (a) Load the battle as a standalone battle, with a notice that the campaign cannot continue.
- (b) Load and continue the campaign, rebuilding the tables from the current battle's files. Under PR 1
  every battle was staged from a fresh scenario, so such a save never held carried tables: (b) loses nothing
  the save had. It only differs from the original, which would have carried growth, health and renames.
- (c) Refuse to load, with a message.

A v6 save of battle 1 (`battleNum == 0`) can be upgraded exactly: its tables are the files plus the saved battle
state (inferred). The report text is empty in either case.

## 10. Open questions (not settled by code)

1. **What writes `+0x94` in battle** (pins-writeback). It decides 634 vs 636 and whether a dead leader is listed
   at all (§2.3 lists health ≤ 0 only with `+0x94`).
2. **Whether the x87 invalid-operation exception is masked** for `004aae70`/`004aab80`'s divides. Tried: no
   `fldcw` that unmasks it on this path (the only `fldcw` in `00475250`'s path sets rounding only, `4df1d7`). The
   Win32 default masks it (inferred).
3. **Exact-half losses.** `round(f14/f13*100)` is computed in x87 extended precision. When 200·f14/f13 is an odd
   integer, the extended and double products can round differently. Neither the corpus nor a dump decides how
   often a battle-end f14 hits this.
4. **Leader `+0x9c` at the interlude.** It is the resolver's value if any resolver call ran after the last
   in-play detach, else the detach's 0 (§0.4). Whether the battle-end write-back calls the resolver is
   pins-writeback's. The port can derive the flag from the units' attached org only if it also keeps the
   stale-index behaviour, or Andy rules the stale re-flag a bug.
5. **The CRT stream.** The brief asks the port to reproduce the `rng_RandCrt` stream. It cannot be reproduced
   from what the port holds (§5): only the order, count and modulus can. Needs a ruling that this bound is
   accepted, as it already is for every other `rng_RandCrt` site (`re/notes/rng.md`, port bound 7).

## 11. Issue drafts (out of scope)

1. **Growth `n` reads `org[leader index].+0xd0`** (`4aad2d`, `4aad93`). Division (scale 3) and corps (scale 2)
   commanders take the averaged or the raw f23 depending on an unrelated org. It is probably meant to be
   `org[+0x88]`. Andy to rule on faithful or intended. It changes the number of draws.
2. **`004ac790` does not reinstate a returning leader whose temporary commander has no f18 org** (§2.5), while 632
   says he returns. The next reload's relink does not mask it (`4ad91a`'s self hit skips the install; the
   earlier "likely masks it" was wrong). Filed as #201; Andy ruled it a defect (2026-12-04): the port reinstates L
   (deviations row 18). Draft 4 and the stale-f18 path stay faithful, open on #201.
3. **In-battle "Hospital Report" (`0x9cd9`, Ctrl-H)** is in the port's menu but not wired. It needs the saved
   report text (§9). Possibly PR 2, otherwise a follow-up.
4. **Wounded pool leaders refill the pool's org** (`004acc40` → `004ad5b0(+0x88)`), displacing its commander.
   Port faithfully; confirm against pins-writeback's `+0x88` before ruling.
5. **`re/notes/combat.md` / state.md**: record that `%s%d.txt` is written by `004ab480` (the "writer not located"
   note in `004013b0`'s plate comment and state.md).

## 12. Addendum: cross-file follow-ups from pins-writeback

### 12.1 The stale commander index after the minted vacate (bytes, `004ab480` one pass)

`004ab480` never reads org `+0x64` (commander id) or `+0xa8` (f18 id). Every `+0x64` hit in `4ab480..4ac790`
is the leader's rank index (`[0x7d0d04]` base), and the only org `+0x64`/`+0xa8` accesses are the stores at
`4ac4bb`/`4ac4de`. So all eight org `+0x68` readers use the index **blindly**:

| Site | Section | Use of org `+0x68` | With the vacated mint's index |
|---|---|---|---|
| `4ab996` | §2.5 | `+0x68 == L` skips the return | ≠ L, so 632 fires for L |
| `4aba06` | §2.5 | C in 632 (rank, name) | 632 names the mint ("… Bde Leader #k") as the man relieved |
| `4abc36` | §2.6 | C in 633 | 633 names the mint as the temporary commander |
| `4abf37` | §2.7, 634 | next commander N | **N = the mint**, then the block writes `+0x68/+0x64/+0xac/+0xa8` := the mint: the vacate is undone, and the mint becomes the permanent commander (f18) |
| `4ac0f1` | §2.7, 636 | N after `004ad5b0(o)` | not stale: the fill writes `+0x64` and its resolver re-derives `+0x68` |
| `4ac2af` | §2.7, 637 | `+0x68 == L` gates the fill | ≠ L, so no fill |
| `4ac2c3` | §2.7, 637 | N | **N = the mint**, reinstated as above |
| `4ac5cc` | §2.8 | C in 639 | 639 names the mint |

- What it reads: a real record. The mint stays in `g_LeaderTable` until pins-reload's merge, which runs
  after the interlude, so the index is in range and the record has health 99, `+0x90 == 0`, a rank and the
  name `suffix + " Leader #k"` (inferred from pins-writeback §1 and the mint's stores).
- The heal-loop fills call the resolver, but it rewrites `+0x68` only on an id match (pins-writeback §1), and
  a 99999 id never matches. So the index stays stale through the whole pass for every org whose `+0x64` was
  vacated, unless that org itself is refilled.
- `004ac790` reached from `4ab996` reads the same index as T (`004ac790`'s "o2 `+0x68`"). For a mint T there is
  normally no org whose f18 is T, so it takes the not-found branch: `004adca0(mint id, o2)` when the pool has
  room. L is not reinstated, and `+0x64` stays 99999 through the reload's relink, whose self hit on L's f18
  skips the install (`4ad91a`, #201); the reload's vacancy fill `004ad4d0` then fills it (§2.5, pins-reload §4). The port reinstates L here (deviations row 18).
- The promotions loop has the same pattern on f18: `4ab6c1`/`4ab6fa` read org `+0xac` with no `+0xa8` test. A mint
  that became f18 through a §2.7 block in an earlier interlude, and was then vacated, is still tested and
  can be promoted (bytes for the read; the frequency is inferred).
- The 634 and 637 rename (640) for a mint N uses the last word of the mint's name: "#k's Bde" (inferred from
  `00474170` and the mint's format; this applies whether or not the index is stale).

**It matters for the port.** `commanderIdx = -1` would give 632, 633 and 639 no C, and give 634 and 637 no N,
where the original names the mint and reinstalls it. The port needs the commander's id and index stored
separately (`commanderId`, and a `commanderIdx` that the vacate leaves alone), and the same for f18
(`u18LeaderId` beside `u18LeaderIdx`). The vacate clears only the ids, as `004adf70` does. Reinstalling a vacated
mint through 634/637 is a candidate for Andy's ruling: it undoes the write-back's vacate. It is not ported as a
deviation without one.

### 12.2 Leader `+0x84/+0x88` write lists (agreement check)

The two files agree, with three gaps on pins-writeback's side:

- `004ad510`: org `+0x64` ← L, L `+0x84` ← org id, f18 `+0xa8` ← L id if 99999, then `00408b70`. Both files say
  this. The resolver then re-derives `+0x88` from `+0x84`.
- `004ac790` writes more than "`+0x84/+0x88` ← 99999 or the org":
  - L `+0x84/+0x88` ← 99999 **and `+0x80` ← 0** (no org with L's `+0x84`, or no free pool slot);
  - T `+0x84/+0x88` ← o3, the first org whose f18 is T (found branch);
  - T `+0x84/+0x88/+0x80` cleared (not-found branch, no free pool slot);
  - **org `+0x64/+0x68` ← L** (found branch, after the recursion);
  - `004adca0` (pins-reload) in the pool branches.
- `+0x88` is written directly here, while pins-writeback has it derived "by first match". The next resolver
  call re-derives it from the `+0x84` written beside it, so the two agree whenever `+0x84` names an org. When
  `+0x84` is 99999, the derivation also gives 99999. No conflict; pins-writeback's row should list `+0x80` and
  the org `+0x64/+0x68` store.

### 12.3 Org f23 is never cleared: is there a growth gate? (bytes)

**There is none.**

- **Propagation** (`4aaba1..4aac4d`): the only tests are scale (`[0x4ec18c]`) and the org's level (`+0xd4`).
  It does not read `+0xe4` (f24) or `+0xd0`.
- **Org loop** (`4aae29..4aae5c`): every org, `004aae70(o, min(f23/2, 20))`, with no test.
- **`004aae70`**: it reads `+0x6c` (f6), `+0x78` (f9), `+0x7c` (f10), `+0x84`, `+0x88` (f13) and `+0x8c` (f14).
  It does not read `+0xd0`, `+0xe0` or `+0xe4`. Its only tests are the draw loop's n > 0, the loss thresholds
  and the clamps.
- **Leader loop**: the leader must be his org's current commander (`+0x64 ==` id, `+0x88` in range), and
  `+0x9c`/`org[i].+0xd0` choose the averaging. None of these is a "fought this battle" test.

So an org that sat out battle N + 1 re-grows at that interlude from its battle-N values:

- n = min(stale f23 / 2, 20) draws against f6 (f10 step);
- the **stale loss** from its old f13/f14 (the write-back refreshes `+0x8c` only for orgs with a unit,
  `004ae1d0`), so a once-mauled idle org keeps taking −1/−2 on f10 every interlude;
- the f9 re-weight toward the `0x4fb870` value, which re-applies the same casualty dilution every interlude;
- its commander's u6/u7/u8 growth from the same stale n.

Ancestors are worse. At each interlude, `+=` adds every brigade's (or regiment's) f23, stale or fresh, into its
division and corps. Their f23 only grows, so their n reaches the cap of 20 after a few interludes and stays there.

**Judgement.** Under the repo rule this is not a soft-lock or a wrong seat. Every step is clamped ([−3, 5] or
[−2, 3], stats 1..99), and the cap bounds n at 20. It does contradict the evident intent: the counter is
"combats this battle" (unit `+0xd4`, pins-writeback), and the Armory treats f24 as "fought this battle". Idle
units gaining or losing experience and morale from a battle they did not fight, repeatedly, reads as an
omitted reset (inferred). It is a **ruling candidate, leaning harmless**.

Evidence for Andy:

1. No writer zeroes `+0xe0` (pins-writeback finding 10, both scans).
2. No growth gate (this section, addresses above).
3. f24 exists and the Armory uses it (pins-writeback finding 11), so the designers had a "fought" flag growth
   did not use.
4. Magnitude per interlude for an idle org with stale f23 = F and stale loss ℓ: up to min(F/2, 20) draws.
   - The f10 step is in [−3, 5], minus 1 if ℓ > 20 and 2 if ℓ > 40, before the clamp.
   - f9 moves by round((T·(f13 − f14) + f9·f14)/f13) − f9, the same amount as last time.
5. **Options:**
   - (a) Port faithfully.
   - (b) Deviation: skip orgs with f24 == 0 in the org loop and the propagation, and skip commanders whose org
     has f24 == 0.
   - (c) Deviation: zero f23 at the write-back for orgs without a unit, which also stops the ancestor
     accumulation, keeping growth otherwise unchanged.
6. The corpus cannot size it: `.ORG` f23 is 0 in every shipped row (pins-writeback), so only campaign play
   creates stale values. Which record the reload's merge keeps decides whether an org present in the next
   battle's files takes the campaign's f23 (pins-reload, "keeps f23/f24").

The fix lives in the write-back or growth, and growth is mine. If Andy rules (b) or (c), it is one gate in
`growArmy` or one store in `writeBackBattle`, plus a `DEVIATION` row.
