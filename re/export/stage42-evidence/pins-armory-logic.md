# Stage 42 pins: the Armory's logic, data and money

Labels: **(bytes)** = read this pass with `re/export/stage15-evidence/disasm.py` or `stage39-evidence/va.py`;
**(decomp)** = `re/export/decomp/` only; **(corpus)** = shipped data; **(oracle capture)** = `re/oracle/*.png`;
**(inferred)**. Builds on `stage39-evidence/pins-armory-size.md` (the sizing pass, "SZ"), `stage40-evidence/pins-reload.md`
("PR"), `pins-writeback.md` ("PW"), `pins-interlude.md` ("PI") and `stage41-evidence/pins-gaps.md` ("PG"); facts
pinned there are cited, not re-derived.

Executable evidence: `armory_stock_check.py` (this directory) models `004ae240` + `004ae460` + `004ce1f0`/`004cde90` +
`004ae690`/`004ae650` on `BULL1`'s own files and reproduces **all twelve "Avail:" counts and both price panels of
oracle capture 47** (§12).

## 0. Headline findings

1. **The in-battle money writer is unported, and only part of it matters.** `00494750` has 16 call sites. Eight,
   in three functions, are dead (`004937e0`, `00493a80`, the six in `00494880`: all reached only through `00492130`'s
   dead CR cases), and all eight pass mode 0 or 1 anyway (decomp: literals, or a `bool`), so the weapon arm adds 0
   there whatever their liveness. One is a no-op (`0044cfa0`: supply flag 0, mode 1). The **weapon-cost** arm is live at exactly four
   sites: every casualty (`00462a60`, cost × men lost), the flee-state delete (`00497760` 497829, cost ×
   men/8), the no-path surrender (`00497760` 497c21, reached only by the half-start sweep, cost × men/2) and the wrappers' trapped unit (`00498be0`
   498dc8, destroyed cost × men/8 or surrendered cost × men/2) (§1.2).
2. **Between battles the money is not just weapons.** `00430da0` (the 0x3d7 WM_CREATE, every battle, campaign or
   not) scales the pair ×1.25/×0.75 on an early finish and then **adds each side's leftover supply pool**
   (bytes `430f59..430f6a`). The endgame report reads the same globals after that, so its "Weapon Cost Captured"
   row includes the pool too (§1.3). The port's report shows 0 in both reports today.
3. **Availability is a ceiling, not a rounding**, K = **0.01** (`[0x4ea5a0]`), through `00475280` = the port's
   `ceilAwaySlack` (bytes; capture 47 decides it: 13 × 70% = 9.1 shows "Avail: 10").
4. **`004ae240` is needed by PR 3**, both its zeroing and its marks: without it the standalone mid-battle Armory
   lists almost nothing (227,313 of 233,891 corpus `.ORG` rows have f24 = 0) and the campaign Armory lists brigades
   that fought in earlier battles only (§7).
5. **A purchase reaches the next battle with no new carry code.** The port's `mergeOrgs` keeps a player org's f4,
   `resolveOrgWeapons` re-derives the row, `regenerateRegiments` seeds regiments from it and `copyOrgToUnits` copies
   it. A purchase is lost only when the next `.ORG` changes the org's type (the replace arm) (§5.3).
6. **Dismissal is `00462e60(org, -1)`**, which is `fillOrgCommand` (`004ad5b0`) except that its apply `00463600`
   **does not fill an empty f18**. The port needs that one switch, not a new chain (§6).
7. **#208: prompt 399 never draws.** It is `0047bff0 → ui_MsgBoxCreate(…, -1)` (bytes `4cb9e8`), not `00483e50`.
   The only `00483e50` in the Armory is the tips modal, id 0x66, whose AI auto-answer returns 1 with no draw
   (bytes, jump table `0x477828` case 0x66 → `4776bc`). The Armory draws `rand()` only through dismissals (§10).
8. **#207 item 2 is unreachable.** Menu commands are ignored in phases 0x3d2..0x3e4 (bytes `4d03f1..4d03fd`), so the
   Armory cannot be reopened inside an interlude, and the org-delta table is freshly `calloc`'d before every open
   (`004ab480` between battles, `004ae240` at a battle load). The 0..99 reset only ever clears zeros (§6.4).
9. **String 155 "Re-equip Soldiers" is not the Armory's.** It is help id 0x89c, used only by the dead 0x3d9 screen's
   click 0x37b (`state_BuildPhaseControls` case 0x3d9). The live Armory's purchase button is help 0x820 → string 143
   (§5.4).

## 1. The money `[0x7d0fa8]` and its sibling `[0x7d0fa0]`

### 1.1 Every writer (bytes)

Method: `disasm.py --xref` on every dword `7d0f74..7d0fb0` (the whole zeroed block, 15 addresses), then each hit
decoded, so that indexed stores whose displacement is a neighbour (`[esi*4+0x7d0fa4]` reaching `fa8`) are seen. The
indexed stores into the block are the `.SAF` reader's (base + 4, base + 8 for esi 1, 2), `00462a60`'s `[ebx+0x7d0f78]`
(`462b2c`) and the retreat counters `[reg*4+0x7d0f90]`/`[reg*4+0x7d0f98]` (`497be8`, `497c03`, `498d4b`, `498dbd`;
side index 0/1, so `f90..f9c`). None besides the `.SAF` reader reaches `fa0..faf`.

| Writer | Sites | What | Port today |
|---|---|---|---|
| Battle loaders `00405080` / `004057a0` | `4054fc..405510`, `4059b4..4059c8` | `rep stosd` 0x14 dwords from `0x7d0f70`: zeroes `7d0f70..7d0fbf`, i.e. both pairs (PR §0.9, re-read) | `BattleState` is built fresh, `LossTotals{}` |
| `.SAF` read `save_ReadSafState` `0040a990` | `40b3aa` (`supply_captured=`, key `4ed794` → `[esi*4+0x7d0f9c]`, esi 1, 2 = `fa0`/`fa4`), `40b3e6` (`weapons_captured=`, key `4ed780` at `40b3ba` → `[esi*4+0x7d0fa4]` = `fa8`/`fac`); `40b422` is `victory_pts=` (key `4ed770`, → `fb0`/`fb4`) | Restore both pairs. **So `supply_captured` is `7d0fa0/fa4` and `weapons_captured` is `7d0fa8/fac`** | `save_file.cpp` `readPairInto` (already) |
| `00494750` | `494865` (weapon arm), `4947a8` (supply arm) | §1.2 | unported |
| `00430da0` | `430ec8..430f6a` | §1.3 | unported |
| Armory purchase `004cf560` | `4cf633` | `+= tradeIn` (§5.1) | new |

Readers (bytes): `.SAF` write `40a6a7/40a6b5`; the report painter `004306e0` (`4309d4/4309da`); the window title
`ai_FormatGameDate` `004c4860` case 0x3da (`4c4abc`, string **679** "Civil War Generals II %s Army Supply = %d", the
campaign name or ""); the Armory's left price panel `004cc300` (`4cc31d`); `004cf560`.

`supplyCaptured` (`7d0fa0`) has only the loaders, the `.SAF` I/O and `00494750`'s supply arm as writers. `00430da0`
and the Armory do not touch it (bytes).

### 1.2 `00494750(unit, count, supplyFlag, mode, counter)` (bytes `494750..49486e`)

- **Capturer** `c = (unit.+0xb4 side == 0) ? 1 : 0` (`49476a cmp [esi+0xb4],1; sbb; neg`): the victim's enemy.
- **Supply arm**, when `supplyFlag != 0`: `v = W.+0x6c × unit.+0xbc men × count / W.+0x68` (signed `idiv`, truncating),
  `W = g_WeaponTable[unit.+0x68]`. Then `7d0fa0[c] += v`, **`g_SupplyPool[c]` `4ec194[c]` += v**, and
  `[0x6026d0] += v` if `counter != 0`, else `[0x6026cc] += v`.
- **Weapon arm** (jump table `0x494870`, mode 1..4): mode 2 → `W.+0x70 × trunc(men / 2)`; mode 3 → `W.+0x70 ×
  trunc(men / 8)` (`cdq; and edx,7; add; sar 3`); mode 4 → `W.+0x70 × count`; mode 1, 0 or any other → 0. Then
  `7d0fa8[c] += that` (`494865`), always (adding 0 for modes 0/1).

The 16 call sites (bytes, pushes read at each; liveness from `re/notes/combat.md` "do_the_combat wrappers dispatch
just six CR cases" and the callgraph):

| Site | Function | Args (unit, count, supply, mode, counter) | Live? | Writes money? |
|---|---|---|---|---|
| `0044d054` | `0044cfa0` | (u, u.supply, 0, 1, 0) | live | no (no-op call; port already notes it, `board_exit.h:48`) |
| `00462b3a` | **`00462a60` casualty** | (u, **men lost**, 0, **4**, 0) | **live** | **cost × men lost** |
| `00493877` | `004937e0` | (u, u.supply, 1, 1, 0) | dead (CR-only) | — |
| `00494142` | `00493a80` | (u, supply, 0, 0, 0) | dead | — |
| `00494a10 … 00495234` (6) | `00494880` | various | dead (CR 8/9 only) | — |
| `00497829` | **`00497760`** flee-state delete (`00497eb0` true: unit +0xe4 ∉ {0,1} and +0xe8 equal to or next to the unit's hex, bytes 497ece/497ef6; corrected by the Stage 42 lane B review) | (u, 0, 0, **3**, p2) | **live** | **cost × men/8** |
| `00497c21` | **`00497760`** no-path surrender/destroy, reached only outside an attack (`[0x4f2794] == 0`, 497b38), gated `[0x4f9ef8] == 0` (the same-side combo flag, combat.md) | (u, u.supply before zeroing, 1, **2**, p2) | **live** | **cost × men/2**, plus supply |
| `00497dad` | `00497760` flee arrival in an attack | (u, u.supply, 1, 0, p2) | live | supply only |
| `00498bac` | `00498990` relocate | (attacker, removed supply, 1, 0, 1) | live | supply only (WATCH S15-B4, `retreat.cpp:406`) |
| `00498dc8` | **`00498be0`** trapped unit | (u, u.supply, 1, **2** surrendered `498d3d` / **3** destroyed `498daf`, p2) | **live** | **cost × men/2 or men/8**, plus supply |
| `00498f0d` | `00498be0` morale-1 retreat, gated `[0x4f9ef8] == 0` | (u, supply taken, 1, 0, …) | live | supply only |

`men` is the victim's current `+0xbc` at the call. In `00498be0` that is before `004974c0` removes the unit; the
port zeroes a trapped unit at the trap, so it must use the men before removal (`orders.md` "the original keeps
+0xbc until the tail").

### 1.3 `00430da0`'s tail (bytes `430e8a..430f6a`; constants by `va.py`)

1. `n = ui_ComputeTotalTurns()`; `a0 = 00475680(0)` (`430e94 push 0`), `a1 = 00475680(1)` (`430ea1 push 1`).
   `00475680(s)` = 1 iff any unit in `g_UnitDataTable[0..g_NumUnits)` has side `s` (decomp). This settles
   `state.md:380`'s "two side arguments Ghidra could not recover".
2. If `g_CurrentTurn < n − 1`:
   - `a0 != 0`: grade − 1 (min 1); `fa8 = round(fa8 × 1.25)` (`[0x4ea100]`), `fac = round(fac × 0.75)` (`[0x4ea108]`);
   - else if `a1 != 0`: grade + 1 (max 5); `fac = round(fac × 1.25)`, `fa8 = round(fa8 × 0.75)`.
   - `round` is `00475250` = `roundHalfAway`.
3. **Always** (not campaign-gated): `fa8 += [0x4ec194]`, `fac += [0x4ec198]` (the leftover supply pools).
4. Then the campaign totals (already ported, `campaign_run.cpp` `recordBattle`).

`0042d020` calls it in WM_CREATE (`42d0ad`) and paints `004306e0` in WM_PAINT (decomp lines 52/70), so the endgame
report shows the settled pair. Capture 60 (BULL1 played to the last turn, no early finish) shows 1041 / 26877,
consistent with "captured weapons + leftover pool" but not checkable without that run's pools.

**Port site:** a pure function beside `computeBattleOutcome` in `rules/turn.*` (the same early-finish branch), called
once from `BattleScreen::openResultScreen` (the 0x3d7 WM_CREATE analog, which already guards the campaign record),
writing `state.losses.weaponCostCaptured`. The 651 save precedes it, as in the original, so a resume at the result
screen settles once. The direction input: the port's `EarlyFinish` (from `winningSide`) equals `a0`/`a1` on every
elimination end where the eliminated side has no unit left in the table (issue draft 2 for the rest).

### 1.4 Where the money lands in the port

| Original | Port |
|---|---|
| `7d0fa8[s]` in battle | `BattleState::losses.weaponCostCaptured[s]` (exists, `battle_state.h:231`) |
| between battles (0x3d7 → 0x3d8 → 0x3da) | the parked `EndedBattle::state.losses.weaponCostCaptured[run.side]` (`campaign_run.h`). Not saved: the original cannot save in 0x3d2..0x3e4 (§0.8) and zeroes it at the next load |
| weapon arm writes | `rules/combat.cpp` `applyCasualtySeverity` (mode 4; it has no weapons table today, so a parameter or a caller-side add); `rules/retreat.cpp` `resolveMoraleOutcome` (`00498be0` trapped branch) and the `00497760` stand-in (`orders.cpp` `sweepRoutedUnitsForRally` → `resolveRetreatOrDestroy`; corrected by the lane B review) for modes 2/3 |
| `00430da0` tail | `rules/turn.*`, called from `battle_screen.cpp` `openResultScreen` |
| purchase | new `rules/armory.*` (§5) |
| report | `report_screen.cpp:138-144`: no change to the row code; its "honest zero" comment goes |

**Tests whose expected values move:** `report_screen_test.cpp:34-35` and `:95-96` are synthetic inputs ("honest
zero"); they stay valid but should feed non-zero pairs. `save_file_test.cpp:140-141` round-trips arbitrary values
(no move). The two `bull1-v1-*.sav` fixtures hold `weapons_captured=0,0` and load as before. Any test that runs a
battle to its end and checks `losses` or the endgame report rows would move (none found by `grep`).

### 1.5 Scope options for Andy (the money is outside the Armory window)

- **(a) Weapon arm + `00430da0` tail.** Four in-battle sites, one settle function. The Armory and both reports get
  the original's money, except that the leftover pool lacks captured supply (the supply arm stays issue draft 1).
  Recommended: the smallest change that makes purchases meaningful; no battle gameplay changes.
- **(b) (a) plus the supply arm.** Also writes "Supply Captured" and the capturing side's **supply pool** in battle,
  which changes battle play (rest, dig-in and resupply affordability, the AI's supply reads) and would move replay or
  differential expectations. A combat change; better as its own stage.
- **(c) Tail only.** Money = leftover supply pool (± scaling of 0). Cheapest; mid-battle money stays $0 (capture 47
  shows $850).

## 2. Cost formulas and the WEAPON.TXT columns

- **Trade-in `004ae690(newW, org)`** (bytes `4ae690..4ae6e6`): `(W[org.+0x60].+0x70 − W[newW].+0x70) × org.+0x88`.
  Positive is a refund (green), negative a cost (red).
- **Full supply `004ae650(w, org)`** (bytes `4ae650..4ae686`): `org.+0x88 × W[w].+0x6c`. The middle and right
  panels are called with the **selected card's** weapon (capture 47: 4961 × 3 = 14883 for US '55, not the current
  Farmer's 1).
- **Columns** (decomp `00406960` cases 8..0x10; corpus: every one of the 182 numeric rows has cols 0..16 non-empty,
  so `strtok`'s collapsing of empty fields never shifts them):

| Offset | Case | Header (`findColumn` name) |
|---|---|---|
| `+0x68` | 8 | `Full Supply` |
| `+0x6c` | 9 | `Supply Cost` (string 676 "Bullet Cost for Full Supply") |
| `+0x70` | 10 | `Weapon Cost` |
| `+0x74` | 0xb | `Graphic ID`, stored **minus 1** |
| `+0x78 + 4y` | 0xc..0x10 | `1861` .. `1865` |

`docs/formats/spread.md` has no offset map for WEAPON (only the UNITTYPE one); this table should go there. The port's
`weaponIntCol` takes a `BattleUnit`; the Armory reads by weapon row, so it belongs in `CompactWeapon`
(`rules/campaign_army.h`), whose index is the original's `g_WeaponTable` index: add `cost`, `bulletCost`,
`avail[5]` and the name/graphic for the layout lane.

## 3. Availability `004ae460(side)` (bytes `4ae460..4ae638`)

1. `date = 004704a0(g_CurrentTurn)`; `y = date[2]` (the struct copy's third dword, `4ae487`); assert `0 <= y < 5`.
2. `count[t]`, one per **unit-type index**, zeroed: for each org in table order with `+0xd4 == 2`, `+0x84 == side`
   (`[0x4ed15c]`), `+0xe4 != 0`: `count[org.+0x58]++` (`4ae500..4ae53d`).
3. `stock = calloc(g_NumWeapons, 4)` (`4ae552`). For each weapon `i` with `W.+4 == side`: `t` = the first unit-type row
   whose id is `W.+8`; **when none matches, `t` keeps the id itself** (`4ae5ab..4ae5d1`; corpus: every weapon's
   UnitType resolves, so unreachable). `stock[i] = 00475280(count[t] × W.+0x78[y] × 0.01)`. Other sides stay 0.
4. `00475280` = `x >= 0 ? (int)(x + 0.999999999) : (int)(x − 0.999999999)` = `ceilAwaySlack` (`rules/combat_basics.h`).
5. **Lifetime:** allocated afresh at every Armory open, never freed (a leak); read by `004ae640` (the cards, "Avail:")
   and changed only by `004cf560` (§5.1). Not read by the reload (PR §9). Port: a member of the Armory model, not saved.

**The year.** `004704a0(n)` copies the battle's first date `[0x4ec1ac]` and steps it `n − 1` times through `00470510`
(decomp): slot + 1; at `g_NumTurns` (TURNTIME rows) slot 0 and day + 1; at `monthDays[month]` (`[0x4ed108]`, 31 28 31
30 31 30 31 31 30 31 30 31, bytes) **day := 1** and month + 1; past 11, month 0 and **year + 1**. The day reset to 1,
not 0, is a quirk that matters only for a battle crossing two month ends (none in the corpus).
- Corpus: only the five `STONES*.SCF` cross a year (Dec 31 1862 → Jan 1863), so their year index depends on the turn.
- Between battles `g_CurrentTurn` is the ended battle's last value. The stores to `[0x5f291c]` (bytes, all 47 refs
  decoded) are `save_ReadSafState` `40aeac`, `save_ReadGameIniSet` `40c52c`, `save_ResetSessionState` `41f0ee`, the
  scenario editor `470f4d`, `0049f370` `49f420` (game start, from `0041a250`/`0041f0b0`), and the turn advances
  `004bf710` `4bf81f` and `state_AdvanceTurnLocal` `4c4151`; none runs in phases 0x3d7..0x3da (inferred from their
  callers: battle phases, loads and menus, and the menu dispatch is off in the interlude, §6.4). The port's `InterludeInputs::lyear` is the `.SCF` `lyear`, which differs for a
  Stones River battle that ended before midnight; the Armory needs the current turn's year, computed with
  `turnScheduleIndex`'s stepping (`gamedata/turn_schedule.*`) plus the month walk above.

Capture 47 (Confederate, 1861, 13 infantry brigades with f24): all twelve cards match, including 9.1 → 10 (§12).

## 4. The org lists (bytes for `004ae830`; decomp for `004ae6f0`/`004ae790`, offsets cross-checked)

| Function | Output, count | Keeps orgs with |
|---|---|---|
| `004ae6f0()` corps | `[0x516db0]`, `[0x5178c0]` | `+0x84 == side`, `+0xd4 == 0`, and some org with `+0xd4 == 2`, `+0x94 == this index`, `+0xe4 != 0` |
| `004ae790(corps)` divisions | `[0x516f50]`, `[0x516f44]` | `+0xd4 == 1`, `+0x94 == corps`, and some org with `+0xd4 == 2`, `+0x9c == this index`, `+0xe4 != 0`. **No side test** (the corps already has one) |
| `004ae830(div, mode)` brigades | `[0x5170f0]`, `[0x5170e0]` | `+0x84 == side`, `+0xd4 == 2`, `+0xe4 != 0`, and by mode: 0 `+0x9c == div`; 1 UNITTYPE class (`+0x2c`) 1; 2 class 5; 3 class 3; 4 class 7; >4 every brigade (`ja` at 4ae88a goes to the include; unreachable; corrected by lane A) |

All in table order. Controls 3/4/5/6 select modes 1/2/4/3: infantry (1001), cavalry (1004), artillery (1006),
specialist (1003). **Engineer 1002, Scout 1005, Horse Artillery 1007 (class 8), Heavy Artillery 1008, Heavy Mortar
1009 and the naval types are in no filter**; their brigades are reachable only through the chain-of-command lists
(corpus: 918 + 352 + 373 + 491 + 89 + 249 level-2 rows). A harmless quirk: port it.

The cascade (decomp): `004ce590(i)` clamps to the corps list, sets `[0x515470]`, rebuilds divisions and calls
`004ce610(0)`; `004ce610(i)` sets `[0x515474]`, rebuilds brigades with the current mode and calls `004ce6a0(0)`;
`004ce6a0(i)` sets `[0x515478]`, rebuilds the cards, **selects the current weapon's card and its page**
(`page = pos − pos % 12`), and in a filter mode re-points the corps and division slots at the brigade's `+0x94`/`+0x9c`.
An empty list sets the slot and those below it to −1. Pressing an active filter again returns to mode 0 at the
remembered corps/division positions.

**The cards** `004cde90` / `004ce1f0` (decomp): weapon `i` is listed for brigade `b` iff `W.+8 == b.+0x54` (type id),
`W.+4 == b.+0x84` and `stock[i] != 0`, **or** `i == b.+0x60` (its current weapon, listed even at stock 0). Compact
order. `[0x5054f8]` maps weapon → card position, `[0x506640]` card → weapon. Pages of 12 (`004ce010`/`004ce050`).

## 5. A purchase, and how it reaches the next battle

### 5.1 `004cf560` (bytes `4cf560..4cf6c2`), control 10

1. Return unless `0 <= sel [0x515494] < cardCount [0x505be0]`.
2. Mid-battle (`[0x4fe538] != 0`): message 681 through `0047bff0`, return.
3. `t = 004ae690(card[sel], brigade)`. If `money[side] + t < 0` (`jns`): message 220, return. Equal is allowed.
4. Button animation; `money[side] += t`.
5. `old = org.+0x60`; `org.+0x60 = card[sel]`; `org.+0x5c = W[card[sel]].+0x00` (the id).
6. `stock[old]++`, `stock[card[sel]]--`; refresh the title (`004c4860`).

There is **no stock test** in the purchase: the card list admits only `stock != 0` or the current weapon, so the stock
never goes below 0. Buying the current weapon costs 0 and nets the stock to 0. The brigade's men, supply and stats
are not touched. Only level-2 orgs can be selected, so only brigades are written.

### 5.2 The port

`armoryPurchase(ArmoryModel&, org, card)` in a new `rules/armory.*`: writes `army.orgs[i].weaponId` (between battles)
and the parked money. `+0x60` need not be stored: the port derives it by `resolveOrgWeapons` (first row with the id),
which equals the original's stored row at every Armory read, because every duplicated id (150, 151, 550, 551) is an
HQ weapon (types 2001–2004) with availability 0 in every year, and no level-2 org in the corpus has an HQ type
(corpus). Mid-battle nothing is written.

### 5.3 To the next battle (PR §2–§6; the port's functions named)

1. `004aa7d0` org merge, update arm (same f3): f4 is refreshed only for the non-player side (`4ad8b6..4ad8d2`), so the
   purchase survives. Port: `mergeOrgs`, `campaign_army.cpp:52` ✓. Replace arm (the next `.ORG` gives the org another
   type): the whole record is the file's, so **the purchase is lost** (faithful).
2. The resolve at `4aa937` re-derives `+0x60` from `+0x5c`, first match. Port: `resolveOrgWeapons` ✓.
3. Regeneration: a brigade with one regiment copies f4/`+0x60` to it; with n ≥ 2 each regiment draws its row around
   the brigade's `+0x60` (±2 side 0, ±1 side 1, same unit type), so the purchase seeds the regiments. Port:
   `regenerateRegiments` ✓.
4. `004ad3b0`: units take their org's weapon id and row, and Full Supply. Port: `copyOrgToUnits` ✓.

So at brigade scale (145 of 212 reachable stems, PR §0.8) units get the bought weapon exactly; at regiment scale
their regiments' draws. **No new carry or save code**: the purchase must only be written to `run.army` before
`reloadRoster` runs, which `continueAfterHospitalReport` already orders.

### 5.4 String 155

"Re-equip Soldiers" is `5e0d18` (slot), read only by `input_HandleMsgBarCommand` case 0x89c (decomp). Help id 0x89c
is added only by `state_BuildPhaseControls` case 0x3d9 (`43e7b1`, bytes), on click 0x37b, the dead screen's button
into 0x3da (SZ "Dead screen"). Not a second re-equip path.

## 6. Dismissal

### 6.1 The handlers (decomp, all six read)

Controls 7/8/9 → gates `004ce9d0`/`004cea30`/`004cea90`: false when `[0x4fe538] != 0` (mid-battle) or the delta table is
null, else `delta[slotOrg].+8 == 0`. A false gate plays SFX 4. A true one animates and calls `004cea00`/`a60`/`ac0`,
which re-test the gate, call `00462e60(slotOrg, -1)`, and set `delta[slotOrg].+8 = 1`. The slots are the corps,
division and brigade panels `[0x515470/74/78]`. The flag is per org, for the rest of the interlude. A slot of −1 (an
empty list) would read `delta[-1]`: unreachable after a battle the player fought (a port bound).

### 6.2 `00462e60(org, -1)` against `004ad5b0(org)` (decomp)

Identical tiers in the same order (`004636b0` + `004637e0`, `004634e0` with its refill recursion, `00463390` +
`004637e0`, `004632a0` + `004637e0`, `004631d0`, mint `00462f90`). The only differences:
- the apply is `00463600(org, -1, L)`: `org.+0x64 = L.id`, `L.+0x84 = org.id`, no unit write (unit −1), resolve.
  `004ad510` also writes `org.+0xa8 = L.id` when it is 99999. **`00463600` never writes f18**;
- the tier-2 refill recurses through `00462e60(L.+0x88, -1)`, so it has no f18 write either.

The dismissed leader is not written: he stays in the org's f18 when he was there, which is the usual case (every
relink install sets f18, PR §0.3). At the next merge a file commander equal to him then hits this org by f18
(`004addd0`) and the replacement is kept (inferred from PR §2.2).

**Can the incumbent be re-picked?** Dismissal is the chain's first caller whose org still has a healthy commander in
action. He cannot be chosen again:
- tiers 1, 3, 4 pick from pools, and a commander is never in a pool: no `.ORG` commander id (f5) appears in any pool
  (f19) in the corpus (0 of 234,923 rows, 215 files), and every pool pick removes the leader from his pool before the
  install (`004637e0`);
- tier 2 skips a leader whose home org is this org (`4635ba`, `leader_replacement.cpp` tier2Subordinate), which the
  incumbent's is;
- tier 5 skips every referenced leader (`46322b`), and the org's commander slot references him;
- the mint is a new row.

So the chain needs no change beyond the apply. After the dismissal he is still referenced through f18 and through the
ended battle's units, so tier 5 cannot pick him for another org in the same interlude either (bytes for the tests,
corpus for the pools).

**Port:** `fillOrgCommand` (`rules/leader_replacement.h`) with an "apply writes f18" switch, false for the Armory.
Which `BattleState` it runs on is a port-design question for the plan: the original's tables at the Armory are the
**post-growth** org/leader tables with the ended battle's units still present (`g_NumUnits` has no writer between the
battle end and `004aa7d0`'s `4aa904`: the only writers are the loaders, `0046c670`, the editor and the reload, bytes
byte-search of `[0x7d0bd8]` stores). The parked `EndedBattle::state` has the units but not growth's leader writes, and
`foldBattleIntoArmy` copies every leader whole (`writeLeader`), so re-folding the parked state after a dismissal
would undo growth's u6–u8. The tiers read rank, health, out-of-action, side, band and branch, not u6–u8, but the fold
does.

### 6.3 The mint's draws (#207, audit N1)

`00462f90` draws `rand() % 20` once (combat.md "RNG order", `463084`, the portrait). A dismissal draws only if its
chain reaches the mint, at the click, between growth and the reload; a tier-2 refill's mint draws inside the
recursion, before the outer apply. The port's chain already draws `roll(0, 19)` there; the Rng is
`run.endedBattle->rng`, the one growth and the reload use.

### 6.4 The reset of rows 0..99 (#207 item 2)

`004cdf50` zeroes `delta[i].+8` for `i < 100` (`cmp eax, 0x4b0`, PG §2.1). It never matters:
- `state_ProcessMenuCommand` dispatches nothing in phases 0x3d2..0x3e4 (bytes `4d03f1 cmp 0x3d2; 4d03f8 cmp 0x3e4;
  jle 4d23fc` = return), so Ctrl-W cannot reopen the Armory from 0x3da, 0x3d8 or the tent (0x3d2);
- the between-battles Armory is left only through the reload, whose load re-allocates the table (`004ae240`);
- the table is `calloc`'d by `004ab480` before the between-battles open and by `004ae240` before any mid-battle one,
  and mid-battle dismissals are refused.

So every `+8` is already 0 at every open. The port may clear the whole column or none. Close #207 item 2.

## 7. `004ae240` at a battle load (bytes `4ae2a0..4ae3b4`, re-read; PR §7)

Callers `004055bc` and `00405a5c` (both loaders). Re-allocates and zeroes both delta tables; zeroes every org's
`+0xe4`; then, if `[0x4ec18c] == 2` (brigade scale), `org[unit.+0x08].+0xe4 = 1` for every unit; otherwise, for each
unit whose org has `+0xd4 == 3`, `org[org.+0xa4].+0xe4 = 1` (its brigade). Every unit in the table, pending
reinforcements included.

**PR 3 needs it.**
- **Between battles**, f24 is these marks, then the write-back's (`004ae1d0` f24 := 1 on every unit's org) and, at
  scale 3, `004ae0a0`'s OR of regiments into brigades. The marks themselves equal the write-back's for the Armory's
  readers (inferred: same unit set, and at scale 3 the brigade gets 1 either way). **The zeroing is what matters**:
  without it a brigade (or a regiment, through the OR) that fought in any earlier battle stays listed and counted.
- **Mid-battle**, the marks are all there is, plus `004ae1d0` at each mid-battle delete (`0046c670`). The `.ORG` value
  is 0 in 97% of rows (corpus), so without `004ae240` a standalone Armory would show almost nothing (capture 47 shows
  13 infantry brigades, reproduced from the marks, §12).

**Port sites:** at every campaign battle build, over `run.army.orgs` (after `seedArmy` for battle 1, after
`reloadRoster` for battle 2+, and on restore, where it is idempotent); for a standalone battle, computed from the
battle's own orgs and units when the Armory opens (OR the orgs of removed units, for `0046c670`'s marks). New:
`rebuildFightFlags(orgs, units, level)`, e.g. in `rules/campaign_writeback.*` beside `recordUnitInOrg`.

## 8. WM_CREATE and `004cdf50` (decomp `004cb650` message 1, `004cdf50`)

In order: the title (`004c4860`, string 679 with the money); the idle hook `[0x4f2908] = 004cb520`; the 0x4b000
`bigWeapBuffer`; `weappart`, `weappurc`, `weap_big`; `004ce090` (card art cells); the three list widgets; palette;
`004cdf50`:
1. zero `delta[0..99].+8` (§6.4);
2. `004ae460(side)` (§3);
3. allocate the two card maps (`g_NumWeapons` dwords each, never freed);
4. `004ce590(0)`: first corps, first division, first brigade (mode 0), its cards, **its current weapon selected**;
5. `004cde90()` again; then **page := 0, mode := 0, selected card := 0** (`[0x515494]`), toggle `0xb` := 0,
   toggles `0x1e..0x20` := 1.

Then the widget positions `[0x515460/64/68] = −17`, paint, and the tips modal (SZ). Nothing else is computed.

**The selection at open is not settled.** `004cdf50` leaves card 0 selected, but the wndproc's prologue (decomp
`004cb650` lines 17..28) re-syncs whenever the widget manager `00447d60` consumes a message: a list position different
from its remembered value (−17 at open) calls `004cf6d0` → `004ce590(pos)`, which re-runs the cascade and selects the
current weapon's card (`004ce6a0`). Which first message `00447d60` consumes is untraced; so the visible start may be
card 0 or the current weapon. Layout lane: trace `00447d60`, or compare an opening screenshot.

## 9. The toggles (decomp `004cc100`, `004cd3c0`, `004cf890`)

- **`0x1e`/`0x1f`/`0x20`** → `[0x51549c]`/`[0x5154a0]`/`[0x5154a4]`, default 1: the corps, division and brigade
  leader slots. 1 draws the portrait, the name and a health bar (`004ce370`: `health × 10` clamped 0..1000); 0 draws
  the ratings box `004cd950(leader, …, delta.+8)` with the growth deltas (PG §2.1). The tips text: "click on a
  leader's portrait to see his ratings".
- **`0xb`** → `[0x515498]`, default 0: the selected brigade's panel. 0 draws the figurine strip `004cc540`; 1 draws the
  detail overlay `004ceb10` (the weapon picture, stats and the org deltas `+0`/`+4`). `004cf890` blanks help ids
  0x400..0x403 and 0x408..0x40a while it is 1.

None of them changes any data. Layout lane.

## 10. The done path and #208

Control 0 (bytes `4cb9d4..4cba39`): unless `[0x4fe538]`, `0047bff0(hwnd, string 399, 0, 4)` (MB_YESNO). On 7 (No):
nothing. Otherwise: idle hook off, button animation, painting off (`[0x5054f0] = 1`), then
`loader_ReloadRosterDatabase(&g_NextBattleName)` between battles, or the mid-battle return (§11).

**#208.** `0047bff0` is `ui_MsgBoxCreate(…, timeout −1)` (decomp), which has no AI branch. A callgraph BFS from
`0047c010` reaches `rand()` only through the fatal-error box `00483a60` (via the cursor code's error report
`0044f350`), not on a normal path. Its message pump calls `main_IdleTick(0)`, whose `ai_ProcessTurn` runs only when
no message box is up (`[0x5f44d4] == 0`, decomp), so nothing draws while 399 is shown. The Armory's one `00483e50` is the tips modal
(`4cb917`, `push 0x66`), shown at most once per run; with the AI answering, `00477660(0x66)` returns 1 (bytes, case
`4776bc`). **So the Armory window draws only through dismissals, which an AI never makes.** The port's both-seats-AI
chain needs no Armory draws. #208 can close.

## 11. The mid-battle view-only entry

| | Tent hotspot (`004caeb0` case 0x69) | Ctrl-W `0x9cd8` (`004d03b0`) |
|---|---|---|
| Reachable | from the tent (0x3d2) | battle phases only: menu commands are ignored in 0x3d2..0x3e4 (§6.4). Gate: `g_EditorMode == 0` and `00486980` (single player: `g_CampaignSideFlag == g_CurrentPlayer`; then `004869b0`'s autoplay tests) |
| Sets | `[0x4fe46c] = 1`, `[0x4fe538] = 1` | `[0x4fe538] = 1`, menu bar hidden (`004d2d10`) |
| Done | `[0x4fe538] = 0`, `[0x4fe46c] = 0`, phase 0x3d2 (back to the tent) | `[0x4fe538] = 0`; if a game is in progress (`[0x4fe460]`): stop speech, `004ddd40` → phase 0x3a0 or 0x3a1 by half |

What differs (decomp): no 399 prompt; purchase → message 681 (§5.1 step 2); dismiss gates false → SFX 4, and
`004cd3c0` draws the dismiss buttons only when `[0x4fe538] == 0`.

What it shows in a standalone battle:
- **Money** = `7d0fa8[g_CampaignSideFlag]`, this battle's captured weapon cost so far, with no scaling or pool
  (capture 45/47: 850). `g_CampaignSideFlag` is the human side in a standalone game (`004d8290` stores `[0x506f04]`,
  the chosen side, at `4d8364`; `004bf710` tracks the current player in game type 3). Port: `model_.playerSide`.
- **Lists and stock** from `004ae240`'s f24 (§7) and the current turn's year (§3); leader deltas all 0 (the tables are
  fresh from the load).
- In a campaign battle the same, with the money also reset at that battle's load.

Port sites: `command_tent_screen.cpp` (replace `armoryNotice()`; return to the tent as the casualty report's
`returnTo` does), `menu_bar.cpp` Ctrl-W (return to the battle).

## 12. Executable evidence: `armory_stock_check.py`

`python3 armory_stock_check.py` (BULL1, side 0, 1861) prints:
```
BULL1 level=2 side=0 year=0 brigades-with-f24 by type: {1001: 13, 1002: 1, 1004: 3, 1005: 1, 1006: 4}
Bonham's Bde men 4961 current .69 Farmer SB Musket
capture 47 Avail match: True [13, 10, 8, 1, 10, 2, 2, 6, 5, 4, 7, 10]
selected US '55-Hrprs Ferry trade-in -188518 full supply 14883
capture 47 price panels match: True
```
Capture 47's middle panel shows `$188518` in red and the right `$14883`. This checks, against the original's screen:
`004ae240`'s scale-2 marks, the brigade gate, K, the ceiling, the year column, the card filter and order (compact
order, stock ≠ 0 or current), the trade-in sign and the full-supply weapon. A port test can pin the same twelve
numbers and two panels from `BULL1`.

## 13. Port map

| Original | Port | Reuse / new |
|---|---|---|
| WEAPON +0x6c/+0x70/+0x78.. | `CompactWeapon` gains `bulletCost`, `cost`, `avail[5]` | extend `compactWeapons` |
| `004704a0`/`00470510` year | `yearIndexAtTurn(info, turn, numTurns)` in `gamedata/turn_schedule.*` | new, beside `turnScheduleIndex` |
| `004ae460` stock | `buildArmoryStock(orgs, weapons, side, year)` | new; `ceilAwaySlack` (reuse) |
| `004ae6f0/790/830` + cascade | `armoryCorps/Divisions/Brigades(orgs, unitTypes, side, …)` | new; ancestor index = last org with the id (as `00408b70`) |
| `004cde90`/`004ce1f0` cards | `armoryCards(brigade, stock, weapons)` | new |
| `004ae690`/`004ae650` | `tradeIn`, `fullSupplyCost` | new, two lines each |
| `004cf560` | `armoryPurchase` | new |
| `004cea00` family | `fillOrgCommand(…, writeF18 = false)` + `OrgDelta::dismissed` | reuse with a switch; `InterludeReport::orgDeltas` (exists) |
| `004ae240` | `rebuildFightFlags` | new (§7) |
| `00494750` weapon arm | four sites (§1.4) | new helper `captureWeaponCost(state, unit, men, mode, weapons)` |
| `00430da0` tail | `settleCapturedWeapons` in `rules/turn.*` | new; `roundHalfAway` (reuse) |
| toggles, title, tips, 399, 681, 220 | layout lane | `ConfirmModal`, `showNotice` (reuse) |

## 14. RNG (this part)

Only dismissals draw (`rand() % 20` per mint, §6.3). Purchases, the stock, the lists, prompt 399 and the tips modal
draw nothing (§10). Order in an interlude: hospital pass → growth → **Armory dismissals, in click order** → reload.

## 15. Oracle asks

None. Tried first: the bytes above, the corpus, captures 45, 47 and 60, and the recorded dumps (`re/dumps/
dyntrace-oracle-w3` holds roster, combo and scratch snapshots only, not the `0x7d0f70` block, so it cannot confirm
the capturer side or cost × men lost). Capture 47 settles the stock and both
panels. The between-battles money (`00430da0`'s pool add) rests on bytes with a single reading; a campaign capture of
the Armory title ("Army Supply = %d") after a battle would confirm it, but nothing in the port depends on an
alternative reading.

## 16. Issue drafts (outside the Armory)

1. **`00494750`'s supply arm is not ported.** Captured supply goes to the capturer's "Supply Captured" (`7d0fa0`), its
   supply pool (`4ec194`) and the `6026cc/6026d0` counters at five live sites (§1.2). The port's pool never grows in
   battle, so rest/dig-in affordability and the between-battles money differ from the original.
2. **`00430da0`'s early-finish direction reads the whole unit table.** It favours side 0 whenever side 0 has any unit
   in `g_UnitDataTable` (pending reinforcements included), before looking at side 1. The port uses `winningSide`.
   Check whether an early end can leave both sides with table units (e.g. an elimination with a reinforcement still
   pending); if so the grade and the money scaling differ.
3. **`state.md:380-395` is stale:** the two `00475680` arguments are `push 0`/`push 1` (bytes `430e94`, `430ea1`), and
   the pair it scales is weapon cost captured, not supply captured. Fold into `state.md`.

## 17. Corrections to the sizing doc and earlier pins

| Where | Correction |
|---|---|
| SZ "Availability" | the rounding is `00475280`, a ceiling (`ceilAwaySlack`); K = 0.01 |
| SZ "Apply a purchase" | no stock test; the card filter guarantees it. Also the refusal is `money + t < 0` |
| SZ "Currency" | between battles the money also holds the leftover supply pool and the early-finish scaling (`00430da0` tail, not campaign-gated), and so does the endgame report row |
| SZ "Control ids" | the toggles' meanings (§9); `0x1e..0x20` are the leader slots, `0xb` the brigade panel |
| SZ "Strings" | 155 belongs to the dead 0x3d9 screen (§5.4) |
| SZ "Done (control 0)" | 399 is asked through `0047bff0` (a plain box), not `00483e50` |
| SZ entry table | Ctrl-W is reachable only from battle phases (menu dispatch skips 0x3d2..0x3e4) |
| #208's premise | 399 does not go through `00483e50`; nothing in the Armory draws except dismissals |
| #207 item 2 | unreachable (§6.4) |
| `report_screen.cpp:138` | the writers are located (§1) |

## 18. Size of this part

- **Functions pinned:** about 30. Logic: `004ae460`, `004ae640/650/690`, `004ae6f0/790/830`, `004cdf50`, `004cde90`,
  `004ce1f0`, `004ce590/610/6a0`, `004ce010/050`, `004cf540`, `004cf560`, the six `004ce9d0..004ceac0`, `004ae240`,
  `004704a0`/`00470510`; the money: `00494750`'s weapon arm at four sites and `00430da0`'s tail.
- **Logic versus layout:** the logic is small and pure (stock, lists, cards, two formulas, purchase, a switch on an
  existing chain, the f24 rebuild, the year walk): on the order of 300 lines with tests. The money (option a) adds a
  helper and four call sites in combat code plus one settle function. Everything else in `pc_weap.c` (painters,
  overlays, widgets, help bar, tips, animations) is the layout lane's.
