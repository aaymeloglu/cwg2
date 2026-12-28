# Combat lane — the attack-resolution pipeline

Maps `Cwg2.exe`'s combat resolution from order to casualties. Two parallel
engines share one math library:

- **Combat.c** (`004205c0`+) — the local/hotseat resolution engine.
- **combatrl.c** (`00492130`+) — the DRL/networked twin (`DRL_*` debug strings).
  Same CR_* control flow, but a **different data layout** — see the DRL
  data-plumbing hazard below; do not assume it shares the on-board struct.
- **FORMULA.C** (`004c5e40`+) — shared fire-power / HTHCF / retreat math.
- **drlcmbt.c** (`0048a330`+) — combat-display glue; four `do_the_combat`
  wrapper entries.
- **drlform.c** (`00461ed0`+) — **DRL fire-power recompute** (`DRL_f_fire_power_*`),
  *not* "formations" as clusters.md guessed. Placed, not fully mapped.
- **drllos.c** (`00433150`..`00434230`) line-of-sight — ~~placed as a
  module-seed tag only~~ **fully pinned Stage 14 T1** (line builder
  `004337d0`, walk `00433440`/`00433750`, wrappers `00433350`/`004333f0`,
  attack-range mark `00433150`); see "Stage 14 T1 pins" at the end of this
  file.
- **terrmod.c** (`004b4f40`) — was a module-seed tag; named in Task 19 as
  `ui_TerrainModDlgApply` (the scenario editor's terrain-mod apply: writes
  `g_TerrainMods[gCurTerrMod]` from 5 edit controls and stamps the hex's
  terrmod-index slot — see tmd.md/mhx.md field 16).

Addresses/paraphrase only; no decompiled bodies. Rows in
`functions.d/combat.tsv`, `globals.d/combat.tsv`, `comments.d/combat.tsv`.

## UNITTYPE class-number legend (quality-review addition — read this before any `class==N` below)

Every `unit.class`/`iVarN==N` comparison in this file reads UNITTYPE.TXT's
own "class" column (`g_UnitTypeTable[...]+0x2c` — the SAME column
`sprite_UnitStrengthTier`/the naval-cell test read, unitgfx.md's own
Stage 5 Task 9 column-correction citation, "UNITTYPE.TXT column 2,
'class'" -- 0-indexed, this file's own established convention). Ground
truth, read directly off the corpus (`iso/CWG2DATA/SPREAD/UNITTYPE.TXT`),
not guessed or inferred from behavior:

| class | name(s) | source rows |
|---|---|---|
| 1 | Infantry | `1001` |
| 2 | Engineer | `1002` |
| 3 | Specialist | `1003` |
| 4 | HQ (Infantry/Cavalry/Artillery/Naval HQ — all share class 4) | `2001-2004` |
| 5 | Cavalry | `1004` |
| 6 | Scout | `1005` |
| 7 | Artillery | `1006` |
| 8 | Horse Artillery | `1007` |
| 9 | Heavy Artillery | `1008` |
| 10 (`0xa`) | Heavy Mortar | `1009` |
| 11 (`0xb`) | Frigate | `1010` |
| 12 (`0xc`) | Gunboat / Mortar Gunboat | `1011`/`1012` |

**Corrects several mislabeled parentheticals found this pass**: class 3 is
Specialist, NOT cavalry (cavalry is class 5) — three sites below fixed;
class 2 is Engineer, NOT artillery (artillery is class 7) — three sites
below fixed. The NUMBERS in all six sites were already decomp-correct
(read straight from the live comparison); only the English label attached
to each number was wrong. Class 0xb/0xc's Frigate/Gunboat identity was
already correctly pinned in unitgfx.md and is repeated here for a single
authoritative source.

## The pipeline (Combat.c engine), order -> casualties

`combat_DoTheCombat` (`00421200`) is the entry. It does **no formula arithmetic**
(that lives in the CR_* steps and FORMULA.C) — it **sequences** the resolution
and does the loss bookkeeping, by calling `combat_DoCombatRule` (`00422210`)
with CR_* step codes. `combat_DoCombatRule` is a `switch(rule)` over the CR_*
enum (1..0x23); each arm is one atomic step whose original name is embedded in
its debug string. The chain:

| # | step (evidence) | address | what it does |
|---|---|---|---|
| 1 | order/legality | `combat_CanWeAttackThisHex` `004205c0` | can we attack this hex? class/terrain/adjacency/range/supply gate; rv 0=ok |
| 2 | CR 1 setup | `combat_SetupCombatVariables` `00424950` | CR_SETUP_VARAIBLES; loads attacker/defender into combat globals |
| 3 | CR 2 move up | `combat_MoveUnitUpToBattleHex` `00425030` | CR_MOVE_UNIT_UP_TO_BATTLE_HEX |
| 4 | CR 3/4 select | `combat_AnswerRearAttackQuestion` `00425340`, `combat_SelectUnitsToAttack` `00425390` | rear-attack question; pick defenders in target hex |
| 5 | CR 6/0xb fire power | `combat_CalculateDefenseFirePower` `00425c30`, `combat_AttackFirePowerCalc` `00426c90` | set g_DefenderFirePower / g_AttackerFirePower (ranged) |
| 5' | CR 0x1f/0x20 HTHCF | `combat_CalculateDefenseHthcf` `00425a30`, `combat_AttackHthcfCalc` `00426d90` | melee/charge variant (g_HthcfMode=1) |
| 6 | CR 7/0xc **take effect** | `combat_TakeEffectOfBeingShot` `004231c0` | **the casualty formula + `_rand`** (see below) |
| 7 | CR 8/9/0x1e morale | `combat_CheckMoraleForRetreatOrFlee` `00425f80` | retreat/flee/stand-fast morale checks |
| 8 | CR 0xa/0x23 leave-field | `combat_DefenderSurrenderCheck` `00426b40`, `combat_DefenderDesertionCheck` `00426a10` | surrender / desertion |
| 9 | CR 0x16/0x17 leader | `combat_LeaderDeathCheck` `00423af0` | leader-death roll (`_rand`) |
| 10 | CR 0x1a-0x1d morale upd | (inline in `combat_DoCombatRule`) | update unit morale (+0x64) and per-side global morale |
| 11 | retreat resolution | `combat_GetRetreatHex` `004207f0`, `combat_FindRetreatHexes` `00420c10` | move a broken unit to a retreat hex; rv -1/-3 no-retreat/destroyed |

Which CR_* steps fire, and in what order, branches on **g_CombatType**
(`g_CombatType (004ee800)`, values 1..0xe) inside `combat_DoTheCombat` — ranged fire vs
melee/charge vs artillery-duel take different arms. See the full table below
(Stage 6 Task 3).

`combat_LoopThroughDefendersWithRule` (`00426eb0`) + `combat_ShortCircuitCheck`
(`00426e60`) are the helper pair that applies a rule to every defender in the
hex and aborts the sequence when `g_CombatAborted` (`004ee838`) is set.

## CR_* rule enum — the full table (Stage 6 Task 3, ANSWERED)

> **SUPERSEDED ON THE LIVE PATH — read "Stage 6 Task 9b: the LIVE combat
> formula family" first.** Everything below this banner through the "DRL
> data-plumbing hazard" section is correct, instruction-verified RE of
> `combat_DoCombatRule`'s CR_* pipeline (`Combat.c`) AND its DRL twin
> `combat_DrlDoCombatRule` (`combatrl.c`) -- but the Stage 6 Task 10 dig
> (below, 2026-07-11) and the coordinator's independent cross-check proved
> that the four LIVE `do_the_combat` wrappers (`0048aba0`/`0048dee0`/
> `0048e740`/`0048c510`, the only combat entry points a real battle ever
> reaches) dispatch just six of these CR_* cases (`1`/`2`/`3`/`0x18`/`0x1c`/
> `0x1d` -- setup/move-up/rear-attack-stub/history/morale-write) and NEVER
> the casualty/firepower/morale-trigger/retreat-hex steps this table names.
> The functions THIS table documents (`combat_DrlTakeEffectOfBeingShot`, the
> four DRL `Fp*` firepower twins, `combat_DrlCheckMoraleForRetreat`,
> `combat_DrlLeaderDeathCheck`, ...) are real, correctly-RE'd, DRL-prefixed,
> and completely unreachable from a real attack. This table is preserved
> below for its RE value (tag `s6-formula-cr-pipeline-port` if you need to
> reference the pre-supersession port target) but **do not port it as the
> live casualty engine** -- port the "Stage 6 Task 9b" section instead. See
> that section's own banner for the live replacement of every mechanic this
> table's cases describe.

`combat_DoCombatRule`'s `switch(rule)` names every case in its own debug
string (read directly from `00422210`'s decompiled C — a `switch` with an
embedded string literal per arm is not a printf-argument-conflation risk,
so this table is high-confidence without needing raw disasm). NOTE: this is
a **different numbering space** from `g_CombatType` below — CR rule `5` is
unused (no case in the switch; `g_CombatType==5` is a *combat type*, not a
CR rule number). Do not conflate the two enumerations when porting.

| CR # | name | handler | note |
|---|---|---|---|
| 1 | `CR_SETUP_VARAIBLES` | `combat_SetupCombatVariables` | |
| 2 | `CR_MOVE_UNIT_UP_TO_BATTLE_HEX` | `combat_MoveUnitUpToBattleHex` | |
| 3 | `CR_ANSWER_REAR_ATTACK_QUESTION` | `combat_AnswerRearAttackQuestion` | |
| 4 | `CR_SELECT_UNITS_TO_ATTACK` | `combat_SelectUnitsToAttack` | |
| 6 | `CR_DEFENSE_CALC_FIRE_POWER` | `combat_CalculateDefenseFirePower` | |
| 7 | `CR_ATTACKER_TAKE_EFFECT_OF_BEING_SHOT` | `combat_TakeEffectOfBeingShot(g_DefenderFirePower, g_AttackingUnitNum, 0)` | attacker takes the defender's fire |
| 8 | `CR_MORALE_CHECK_DEFENDER_POSSIBLE_RETREAT_OR_FLEE` | `combat_CheckMoraleForRetreatOrFlee(unit,0,1)` | |
| 9 | `CR_MORALE_CHECK_ATTACKER_POSSIBLE_RETREAT_OR_FLEE` | `combat_CheckMoraleForRetreatOrFlee(unit,0,0)` | attackers can break too |
| 0xa | `CR_DEFENDER_SURRENDER_CHECK` | `combat_DefenderSurrenderCheck` | shares its trigger fn with 0x23, see below |
| 0xb | `CR_ATTACK_CALC_FIRE_POWER` | `combat_AttackFirePowerCalc` | |
| 0xc | `CR_DEFENDER_TAKE_EFFECT_OF_BEING_SHOT` | `combat_TakeEffectOfBeingShot(g_AttackerFirePower, g_DefendingUnitNum, 1)` | defender takes the attacker's fire |
| 0xd | `CR_UPDATE_SUPPLY_REDUCTION` | inline: `unit.supply -= 1` | per-attack ammo consumption |
| 0xe | `CR_UPDATE_NUM_OF_DEFENSES_THIS_TURN` | inline | increments `defenses` counter; gated by an origMen(attacker)<=origMen(defender) comparison unless autoplay |
| 0xf | `CR_UPDATE_NUM_OF_OFFENSES_IN_GAME` | inline | increments `offenses`; sets the "has fired" flag bit (`flags\|=4`) when `param_3==0` |
| 0x10 | `CR_UPDATE_ATTACKER_UNIT_VALUES` | `combat_RecalculateUnitValues(unit,0)` | |
| 0x11 | `CR_UPDATE_DEFENDER_UNIT_VALUES` | `combat_RecalculateUnitValues(unit,1)` | |
| 0x12 | `CR_DEFENDER_ORG_HEALTH_UPDATE_FOR_...` | `FUN_004c8df0`/`FUN_004c8c40` -> `FUN_004285c0` | interiors not named this pass |
| 0x13 | `CR_ATTACKER_ORG_HEALTH_UPDATE_FOR_...` | same pair, attacker role | |
| 0x14 | `CR_ATTACKER_ORG_HEALTH_UPDATE_FR_...` | `FUN_004c9430`/`FUN_004c9270` -> `FUN_004285c0` | different interiors than 0x12/0x13; consumes `DAT_004ee860/864` (the take-effect `pct_casualties` double, split hi/lo) |
| 0x15 | `CR_DEFENDER_ORG_HEALTH_UPDATE_FR_...` | same pair, defender role | extra `__ftol` snap when `g_CombatType` is 10 or 7 |
| 0x16 | `CR_ATTACKER_LEADER_DEATH_CHECK` | `combat_LeaderDeathCheck(unit,0,...)` | |
| 0x17 | `CR_DEFENDER_LEADER_DEATH_CHECK` | `combat_LeaderDeathCheck(unit,1,...)` | |
| 0x18 | `CR_ATTACKER_UPDATE_HISTORY_STAT` | `FUN_004c8fa0` -> `historyStat +=` | |
| 0x19 | `CR_DEFENDER_UPDATE_HISTORY_STAT` | same, defender role | |
| 0x1a | `CR_ATTACKER_UPDATE_GLOBAL_MORALE` | `FUN_004c9d40` -> `g_AttackerGlobalMoraleChange +=`, and a weighted morale accumulator (`_DAT_005f4e74`/`78`, scaled by `DAT_004ee83c`/`840` percent) | inactive in live attacks (see state.md, VictoryWeightP1) |
| 0x1b | `CR_DEFENDER_UPDATE_GLOBAL_MORALE` | same pair, defender role (or `-strength/10` when called from the loop-through-defenders path, `DAT_004ee8a0!=0`) | |
| 0x1c | `CR_ATTACKER_UPDATE_UNIT_MORALE` | `FUN_004c8330` -> `unit.morale =` | |
| 0x1d | `CR_DEFENDER_UPDATE_UNIT_MORALE` | same, defender role | |
| 0x1e | `CR_DEFENDER_STAND_FAST_CHECK` | `combat_CheckMoraleForRetreatOrFlee(unit,1,1)` | |
| 0x1f | `CR_DEFENDER_CALC_HTHCF` | `combat_CalculateDefenseHthcf` | |
| 0x20 | `CR_ATTACKER_CALC_HTHCF` | `combat_AttackHthcfCalc` | |
| 0x21 | `CR_DEFENDER_RETREAT_ARTILLERY_QUESTION` | `FUN_00427fe0` | artillery-only combat types (9/0xd/0xe) |
| 0x22 | `CR_DEFENDER_ARTILLERY_DUEL_QUESTION` | `FUN_004281b0` | artillery-only, type 9 specifically |
| 0x23 | `CR_DEFENDER_DESERTION_CHECK` | `combat_DefenderDesertionCheck` | shares its trigger fn with 0xa, see below |

## g_CombatType (`004ee800`) — the full 1..0xe table (Stage 6 Task 3, ANSWERED)

Read from `combat_DoTheCombat`'s (`00421200`) branch structure directly (raw
disasm not needed — this is pure control flow, no FPU precision at stake).
Three families, by which CR_* steps fire:

**Family A — ranged fire (+ optional charge follow-up): types `{1, 2, 5}`.**
Pre-checks (surrender CR 0xa, then defender retreat/flee CR 8) -> CR 6/7
(defense fire power + attacker takes effect) -> CR 0xf/9 (offense counter +
attacker morale check) -> CR 0xb/0xc (attack fire power + defender takes
effect). **Type 5 only**: an extra retreat-check + stand-fast pass (CR
10/0x1e) followed by the HTHCF pair (CR 0x1f/0x20) and a SECOND take-effect
(CR 7/0xc) — i.e. **type 5 is "ranged fire immediately followed by a
melee/charge exchange"**, matching FORMULA.C's `g_HthcfMode` toggle. Types 1
and 2 stop after the first exchange (their exact distinction — e.g.
artillery-vs-infantry ranged vs infantry-vs-infantry ranged — wasn't
disambiguated further this pass). Then CR 0x10/0x11 (recalc unit values)
and CR 8 (final defender retreat/flee) close out all three.

**Family B — artillery duel: types `{9, 0xd, 0xe}`.** CR 0xb (attack fire
power; types 9/0xe additionally snapshot it into `g_AttackerFirePower`
immediately) -> CR 0x21 (**artillery retreat question**) -> CR 0x23
(desertion) -> a chain of defender loops: CR 0xe (defenses counter), CR 0xc
(take effect), CR 0x12 (org/health update), CR 0x23 again (desertion) -> CR
0x22 (**artillery duel question**, type 9 only, gated by `DAT_004ee880`) ->
CR 0xf (offense counter) -> CR 8 (defender retreat/flee). **When
`DAT_004ee880` is set** (a "duel accepted" flag from CR 0x22's question),
the DEFENDER ALSO fires back symmetrically: CR 6/7 (defense fire power +
attacker takes effect) run a second time — this is the literal "duel"
mechanic: an artillery exchange where both sides can shoot, gated by an
in-combat player choice (CR 0x22's modal). This family is the source of the
`_DAT_004ea070`(1.5×)/`_DAT_004ea078`(0.5×) firepower pre-adjustments in
`combat_TakeEffectOfBeingShot` (type `0xe` and the `DAT_004ee87c` artillery
flag respectively).

**Family C — default/melee mix: types `{3, 4, 6, 7, 8, 0xa, 0xb, 0xc}`, plus
a distinct sub-path for type `10`.** CR 0xb (attack fire power); types
`{3,6,7,10}` snapshot `g_AttackerFirePower` immediately (ranged-flavored),
types `{4,8,0xb,0xc}` do not (HTHCF-flavored — their attacker fire power
comes from CR 0x20 instead). Close-combat types `{4,8,0xb,0xc,10}` skip the
morale pre-check and go straight to CR 0x23 (desertion) then CR 0xc (take
effect); types `{4,8,0xc,10}` additionally run CR 0x12 (org/health update)
here. Types `{4,0xb,8,0xc}` then terminate early (no HTHCF pair, no second
exchange). The remaining types `{3,6,7}` (and `10` via its own branch) run
CR 10/8 (retreat/flee check) -> CR 6/7 (defense fire power + take effect) ->
CR 0xf (offense counter); **types `{7,6}` additionally** run the FULL
melee-follow-up sequence identical to family A's type-5 tail (CR
9/10/0x1e/0x1f/0x20 then a second CR 7/0xc exchange) — i.e. **7 and 6 are
"melee/charge" combat types in their own right**, structurally the same
tail as type 5's ranged-then-melee combo, just reached via a different
entry gate. All types close with CR 0x18/0x19 (history stat), CR
0x1a-0x1d (global + unit morale update), and CR 8 (final defender
retreat/flee) via the shared tail at `LAB_00421b67`/`LAB_00421b87`.

**Player-issuable vs internal.** `g_CombatType` is set by whichever
`combat_CanWeAttackThisHex`/order-dispatch path chose it before calling
`combat_DoTheCombat` — not traced to its own setter this pass (bounded; the
type-selection LOGIC, e.g. "type 5 when attacker+defender are both
in-range AND melee-capable", lives upstream of `combat_DoTheCombat` and
wasn't chased). What IS confirmed: types **`{9, 0xe}`** are load-bearing on
`DAT_004ee880`/`DAT_004ee87c` (artillery-duel-specific globals) and type
`0xe` additionally requires the shooter's side to equal `g_CurrentPlayer`
(an assert fires otherwise) — consistent with these being types the game
itself selects for artillery-vs-artillery engagements rather than
something a player picks directly from a menu. No CR-side evidence
distinguishes a "player-issuable" bit on the type value itself; this is a
bounded item for whoever wires the attack-dispatch call site (orders.md
§2's `FUN_00416c10`, "still only address-tagged").

The DRL/networked engine reproduces this CR_* sequence one-for-one in combatrl.c
(`combat_Drl*`) and shares the FORMULA.C math — but it does **not** share the
combat engine's data layout (see next section).

## DRL data-plumbing hazard (Stage 6 must not merge the two engines' structs)

The two engines operate on **different in-memory unit arrays with different
struct layouts**, even though they run the identical resolution logic. Verified
in the `00493a80` (`combat_DrlTakeEffectOfBeingShot`) shard:

- The Combat.c engine reads/writes the **on-board** array `g_UnitBattleData`
  (`005e067c`, 200-byte/0xc8 stride) — the offset table below.
- The DRL/combatrl.c engine reads/writes the **loader roster**
  `g_UnitDataTable` (`007d0fc0`, 0xf8 stride) *directly*, at **different
  offsets for the same logical fields**, and with **different field widths**:

| field | Combat.c (`g_UnitBattleData`, 0xc8) | DRL (`g_UnitDataTable`, 0xf8) |
|---|---|---|
| current strength (men) | +0x5e, `short` | +0xbc, `int` (this table had it right from the start — see the "Dyntrace 2026-07-11" section's roster live-field map below for the full men/origMen history: a later pass swapped it, this pass's dynamic evidence swapped it back; if this row and `re/types.h` ever disagree again, the Dyntrace section is the tiebreaker, not this table) |
| current hex | +0x50 | +0x8c |
| side | +0x00, `byte` (0=Confed) | +0xb4, `int` |
| flags / dug-in | +0x54 (bit 0x40) | +0xd0 (`!= 0` test) |

So a Stage 6 port cannot use one `UnitRecord` shape for both paths: the local
engine works on a compacted on-board copy, the network engine on the full
roster record. The stat globals `g_CombatWeaponPwrTable`/`g_CombatLeaderTable`
likewise belong to the on-board path; the DRL path resolves stats off the
roster record. **Superseded by the Dyntrace 2026-07-11 section immediately
below**: "reconcile both layouts before porting" is no longer the right
instruction — one of the two layouts belongs to a dead engine. Port the DRL/
roster layout only.

## Dyntrace 2026-07-11 — engine-dispatch verdict, roster live-field map (Stage 6 Task 4.6)

A live read-only lldb session against the Wine oracle (`~/.wine-cwg2-whq`,
BULL1, Confederate) dumped the roster (`g_UnitDataTable`, 43×0xf8), the
on-board array (`g_UnitBattleData`, 43×0xc8), and the weapon/leader stat
tables, twice: pristine turn 1 (no orders issued) and again after a real
turn-2 attack — Radford's CavBde (id 1013) moved one hex and attacked
Boone's Sharpshooters (id 2006) at hex 7030, result modal Attacker
FP−1/Cas 15/MoraleVPs−7/Supply 0, Defender 0/5/+12/0 — plus the Union AI's
own unobserved turn-1 attacks and Andy's end-of-turn "Full Supply" bulk
resupply choice. Screenshot: `re/oracle/62-dyntrace-combat-result-radford-boone.png`.
Raw dumps + the analysis script live in `re/extracted/dyntrace-2026-07-11/`
(gitignored per convention — the corpus is local, this section carries the
conclusions).

**SCOPE (Stage 6 Task 4.6 final round, 2026-07-11 fix) — read this before
any "dead code" claim below.** Everything this section tested is a
**standalone BULL1 battle's combat-RESOLUTION path** (attack orders). Two
scope boundaries this section's first draft did not state clearly enough:

1. **Reinforcement placement is a DIFFERENT on-board consumer, and it is
   NOT proven dead.** `state_PlaceDueReinforcements` (`00446ae0`) genuinely
   writes `g_UnitBattleData` every turn-half in a real battle — it is
   reachable, unlike `combat_DoTheCombat`, which has no `g_ScenarioLoaded`-
   style gate proving it unreachable. A separate, roster-side function
   (`state_ArriveReinforcements`, `004c0320`) is the stronger candidate for
   what the player actually sees, but this was NOT independently proven the
   way the combat-resolution verdict below was. See orders.md §5c's
   CORRECTED/SCOPED note for the full picture — **do not read anything below
   as covering reinforcement placement.**
2. **Campaign battles are UNTESTED.** This dyntrace's one live session was a
   standalone BULL1 scenario. `campaign.md`'s own "Army carryover" section
   treats `g_UnitBattleData` as live infrastructure for campaign play
   ("In-battle tables `g_UnitBattleData`... hold the campaign army during
   play") — that claim is NOT contradicted or verified by anything here.
   Stage 8 must retest this dyntrace's combat-resolution verdict against a
   real campaign battle before assuming it carries over; see campaign.md's
   own cross-link to this section.

What IS proven, and stated with full confidence below: `combat_DoTheCombat`/
`combat_DoCombatRule` (Combat.c's attack-RESOLUTION engine specifically) has
no reachable caller during a standalone battle once `g_ScenarioLoaded` is
set, and the empirical board dump shows zero pinned combat-relevant fields
changed across a real attack. That verdict stands, scoped to exactly that.

### THE VERDICT: the DRL/combatrl.c engine is the ONLY combat-RESOLUTION engine reachable during a standalone battle

This was Task 3's standing open question ("which engine actually runs in
single-player") and the "DRL data-plumbing hazard" section above left it as
"reconcile both before porting." It doesn't need reconciling — traced from
the actual dispatch chain (`re/export/decomp/`, a fresh full-binary
decompilation export), not inferred from the empirical dumps alone (though
the dumps corroborate it byte-for-byte, below):

- **Human attacks.** `main_MainWindowProc` (`0045eae0`) WM_LBUTTONDOWN →
  `input_HandleMapClick` (`004161e0`, orders.md §2) → its attack branch calls
  `FUN_00416c10` (mainclik.c; orders.md flagged this as "still only
  address-tagged" — resolved this pass, renamed **`input_HandleAttackClick`**):
  validates via `combat_DrlCanWeAttack` (`00491260`), then builds and submits
  a tag-`'A'` command via `FUN_0044c0f0` (renamed **`input_BuildAttackCommand`**
  — stamps byte `0x41`='A', undo-bit byte+3=2/non-undoable, matching orders.md
  §1/§4's existing "attacks cannot be undone" pin exactly) → `input_SubmitCommand`.

  **Attack-time auto-formation-change (Stage 6 pass 4, owner bug: "units in the
  wrong formation can attack").** The gate the owner observed is NOT a rejection —
  it is an AUTO-CORRECT, and it lives HERE in `input_HandleAttackClick`, not in
  `combat_DrlCanWeAttack`. Read directly (`00416c10:128-153`): once
  `combat_DrlCanWeAttack` returns 0 (legal), and BEFORE the `'A'` command is
  built, the handler inserts a formation-change command for an attacker matching
  `unitType[+0x2c "class"] != 5  &&  unit.unk_0x9c[+0x14 formation] != 1  &&
  unitType[+0x4c "Form Change"] != 0`: it calls `FUN_0044c200`
  (**`input_BuildFormationCommand`**, stamps tag byte `0x46`='F') then
  `input_SubmitCommand`, THEN builds+submits the `'A'` attack. So a NON-cavalry,
  melee-range attacker that can reform and is not already in formation 1 is
  auto-shifted to formation 1 (line/deployed) before it fires — the original
  never lets infantry attack from march, it silently reforms them. Corroborated
  by `FUN_00491760` (the move-and-attack MP-budget sub-check inside
  `combat_DrlCanWeAttack`), which, for Range0, temporarily sets `unk_0x9c[+0x14]=1` for that unit
  set and budgets `state_BuildTerrainEffects +0x14` (TerrFxRow "Form").
  **Stage13 correction:** Range1 also gets the queued reform but this helper
  early-returns on Range>0 after target Attack affordability alone. Original
  budget omits that Range1 Form/approach cost; the port deliberately requires
  complete feasibility. Actual F subtracts Form and collapses remainder1 to0;
  planning must use that resulting MP before any live fatigue/RNG. Ordinary
  approach M is charged, not suppressed (orders.md Stage13 caller matrix). There is
  NO standalone "wrong formation" reject code. Formation-value direction pinned by
  this: formation **1** is DEPLOYED (infantry line, cavalry mounted), **0** MOBILE
  (infantry march, cavalry dismounted) — the auto-change targets 1, and
  firePowerCore's `formation==0` *1/3 infantry discount is the marching-column
  penalty (both consistent with 0=march, not 0=line). Cavalry (class 5) is EXEMPT
  (dismounted (0) is its fighting stance; 1=mounted carries the *0.8 fire scale).
  Ported as `rules::prepareAttackFormation` (orders.{h,cpp}), invoked from
  `resolveAttack` after legality / before the undo clear.
  - OPEN (backlog): the RANGED/artillery attack branch (`00416c10:31`, weapon
    range > 1 → `FUN_00490430`) is a SEPARATE path that does NOT auto-insert this
    'F' command. Whether artillery gets its own auto-unlimber before firing (the
    "must be unlimbered to fire" rule) was NOT chased this pass — `FUN_00490430`
    unread. The port's `prepareAttackFormation` exempts range>1 accordingly
    (no artillery auto-change), matching the melee-branch pin, pending that dig.
- **AI attacks.** `ai_ProcessTurn` (`004c0a20`)'s own pre-existing annotation
  already documented the gate this pass closes the loop on: "when
  `g_ScenarioLoaded` uses DRL path `ai_DrlProcessTurn`" (`00475740`) →
  `ai_DrlGetNextOrder`/`ai_DrlExecuteOrder` (`004757d0`/`00475b00`) →
  `ai_DrlProcessOrderMessage` (`00476e60`) → **the exact same**
  `FUN_00416c10` human clicks use.
- **Both paths converge on the identical queue entry.** `input_ProcessCommandQueue`'s
  (`0044bd20`) `'A'` case is `input_ApplyAttackCommand` (`0044d2b0`, already
  `confirmed` in av.tsv) — read in full this pass: it dispatches on a
  sub-type param to exactly the three `do_the_combat` DRL wrappers combat.tsv
  already flagged (`FUN_0048aba0`/`0048dee0`/`0048e740`, drlcmbt.c, own debug
  string `"D:\Gbcw\Game\drlcmbt.c"`), each of which calls
  `combat_DrlDoCombatRule` (`00492130`) repeatedly and reads/writes
  `g_UnitDataTable` fields throughout (`.currentHex`, `.side`, `.dugInFlags`,
  `.unk_0x9c`/`.unk_0xd4` sub-records) — **never once** `g_UnitBattleData` or
  `combat_DoTheCombat`. Confidence on these three wrappers upgraded
  `tentative` → `confirmed`.
- **`combat_DoTheCombat` (`00421200`, Combat.c) has exactly two EXTERNAL
  entry points in the whole binary**: `FUN_0045f350` and `FUN_00460550`
  (both PC_MAINW.C, both read/write `g_UnitBattleData`, the on-board
  struct — a fully separate, self-contained movement+combat subsystem
  parallel to the DRL one). (`combat_DoCombatRule`, `00422210`, is a
  DIFFERENT claim — it's `combat_DoTheCombat`'s own internal CR_* dispatcher,
  called many times per attack from inside `combat_DoTheCombat`'s own body
  as it walks the CR_* sequence, plus a further ~dozen call sites from the
  individual CR_* step handlers themselves per the callgraph — that's
  Combat.c's normal internal control flow, not a separate live-reachability
  question. All of Combat.c is reachable only through the two external
  entry points below.) Both are gated OFF during real battle play:
  - `main_MainWindowProc`'s WM_LBUTTONDOWN (0x201) case calls `FUN_0045f350`
    **only when `g_ScenarioLoaded == 0`** (`0045eae0.c:111-114`) — i.e. NOT
    during an active battle (`g_ScenarioLoaded` is set by the "New Scenario"
    command and battlefield.md's own Task-11 pin already established
    `g_ScenarioLoaded != 0` as "every battle"). Once a scenario is loaded,
    the SAME message instead calls `input_HandleMapClick` — the DRL path
    above.
  - `FUN_0045f350`'s only other caller is `ai_CommitOrder` (`004c1ff0`) —
    the legacy, non-Drl "Ai.c" order committer (`ai_GetNextOrder`/
    `ai_ExecuteOrder`/`ai_ApplyOrder`/`ai_CommitOrder`). `ai_ProcessTurn`'s
    own dispatcher only reaches THAT family when `g_ScenarioLoaded == 0`
    (the `else` branch of the exact same gate quoted above) — the identical
    condition, so this second caller is dead in a live battle too, for the
    same reason.
  - `FUN_00460550` is reached from inside `FUN_0045f350` itself (so it
    inherits the same gate) and from `FUN_0042bd10` (a Combat.c-internal
    morale/retreat helper, `00425f80`/`0042bb90` callers — itself only
    reachable through the Combat.c call tree, so it adds no new live path).
  - **`combat_DoTheCombat` is therefore dead code for the shipped tactical-
    battle experience Stage 6 ports** — most plausibly an earlier-generation
    single-player implementation, superseded end-to-end by the DRL engine
    once `g_ScenarioLoaded` flips true at scenario open, left in the binary
    but structurally unreachable from that point on. This is a real,
    non-obvious fact about the shipped game, not a guess: it required
    reading `main_MainWindowProc`'s and `ai_ProcessTurn`'s own dispatch
    bodies, not just the combat functions themselves.
- **CORRECTS `ai.tsv`'s existing `004c1ff0` (`ai_CommitOrder`) row and
  `comments.d/ai.tsv`'s `004c0be0` (`ai_ExecuteOrder`) plate comment**, both
  of which described `FUN_0045f350` as "the shared combat_DoTheCombat path
  humans use" — per the above, it is neither shared with the live human
  path (that's `input_HandleAttackClick`/DRL) nor live at all during a real
  battle. Corrected in the tsv rows (old reading preserved in the diff, not
  deleted, per this project's correction convention).

**Consequence for Tasks 5/9/10**: the rules-skeleton port must model
`Cwg2UnitRosterRec` (0xf8, the DRL/roster layout) as the ONE live unit
record shape for COMBAT RESOLUTION. The on-board `Cwg2UnitBattleRec` (0xc8)
stays documented (RE completeness, and FORMULA.C's math — shared by both
engines per the existing pin — is easiest to cross-check against its
offsets since that's how Task 3 originally read the firepower formulas) but
is not itself a port target for ATTACK resolution specifically: nothing in
real play ever populates or consumes it FOR THAT PURPOSE (scoped —
`state_PlaceDueReinforcements` genuinely does write it for reinforcement
placement, a different subsystem entirely; see the SCOPE note above and
orders.md §5c; not re-litigated here). This also answers Task 4.6 item 7
(whether Combat.c builds a temporary per-combat on-board array at some
OTHER address than `005e067c`): moot for attack resolution — the
combat-resolution engine never runs, so there is no temporary combat array
to find (this does not bear on the reinforcement-placement question,
which uses the SAME `005e067c` array, not a temporary one). And it resolves the
long-standing "hidden fresh-battle roster-to-board builder" search
(udt.md's "Stage 6 Task 3 update", combat.md's old "Stat-plumbing writer"
section immediately below): the search for a function copying roster stats
into `g_UnitBattleData` was a **correctly negative result for the wrong
reason** — the earlier framing assumed the copy must exist somewhere
unfound; it does not exist because the combat-resolution engine that would
have consumed it never runs in a live battle (scoped claim — this is about
the STAT CLUSTER specifically, `+0x60..0x64`, the thing Combat.c's firepower
formulas read; it is NOT a claim that nothing ever writes ANY field of
`g_UnitBattleData`, which `state_PlaceDueReinforcements` demonstrably does
for reinforcement placement — see the SCOPE note above). `loader_ReadUdtUnits`
populating `g_UnitDataTable` directly (already pinned) is the WHOLE
population story for a fresh battle's COMBAT stats; no second mechanism was
ever missing for that purpose.

### Empirical corroboration (byte-level)

- **`g_UnitBattleData` (on-board, `005e067c`) is untouched by the same
  attack that visibly mutates the roster.** Pre/post board dumps (43×0xc8 =
  8600 bytes) differ in exactly 6 bytes, all inside already-documented
  `unk_` gap ranges (record 0's `unk_0x1[7]`/`unk_0x9[0x37]` span, record
  21's `unk_0x44[0xc]` span, offset `0x4c` — between `leaderIdx` and
  `currentHex`, corrected from an earlier miscomputation this pass that
  mislocated it inside `unk_0x9[0x37]`) — zero bytes changed inside any
  PINNED field (side/class/weaponIdx/leaderIdx/currentHex/flags/strength/stat
  cluster/supply/offenses/defenses/historyStat/mountedFlag). This is
  exactly what the combat-RESOLUTION dead-code verdict predicts and is
  inconsistent with any live COMBAT consumer touching this struct, pinned or
  not — corroborates the dispatch trace above independently. **Scoped**: no
  reinforcement was due either turn this dump pair spans, so this dump
  cannot and does not speak to `state_PlaceDueReinforcements`'s own writes
  (`currentHex`/occupancy fields) — see the SCOPE note above; a future dump
  timed around a real arrival would be needed to observe those.
- **`g_UnitDataTable` (roster, `007d0fc0`) mutates at precisely the fields
  the DRL wrappers/CR_* pipeline touch**, detailed field-by-field below.

### Roster live-field map (`Cwg2UnitRosterRec`, 0xf8 stride) — cols 7-11 CONFIRMED, several new pins

All 43 roster records cross-checked against `BULL1.UDT` (not a 2-unit
sample):

| roster offset | field | evidence this pass |
|---|---|---|
| `+0x74` | `.UDT` col 7 (stat cluster) | **43/43 exact** |
| `+0x78` | `.UDT` col 8 | **43/43 exact** |
| `+0x7c` | `.UDT` col 9 | **42/43 exact** — the one exception (id 1003 "Potomac Army", pre-dump 77 vs UDT 90) is explained below, not a mapping miss |
| `+0x80` | (unrelated) | 0 on every sampled record both dumps; still unidentified, confirmed NOT part of the stat cluster |
| `+0x84` | `.UDT` col 10 | **43/43 exact** |
| `+0x88` | `.UDT` col 11 | **43/43 exact** |
| `+0x8c` | `.UDT` col 12 hexId | 43/43 (already pinned, udt.md) |
| `+0x90`/`+0x94` | (col,row) decode of `+0x8c` | 43/43 (already pinned) |
| `+0x9c` | **supply count (SP)** — NEW pin, upgrades orders.md's "+0x9c gate" | see below |
| `+0xa0` | current MP | 43/43 vs `.UDT` col 15 (already pinned, udt.md); dump delta18→8 spans turn1 pristine to turn2 post-attack; not a seven-hex movement measurement (orders.md Stage13 pin) |
| `+0xb0` | formation (2-way bool) | already pinned, orders.md §3b; dynamically confirmed — see below |
| `+0xb4` | side | already pinned |
| `+0xb8` | **origMen** (static) | **CORRECTED this pass** — see types.h |
| `+0xbc` | **strength** (current, mutable) | **CORRECTED this pass** — see types.h |
| `+0xd0` | dugInFlags | already pinned; dynamically confirmed (Boone 1→0, see below) |
| `+0xd4`, `+0xd8`, `+0xa8` | combat-state shards | OPEN, see below |

Column-mapping exception explained: id 1003 is the same unit battlefield.md's
Task 13 pin identifies as the auto-selected Confederate HQ unit
("Potomac Army"/Beauregard) — its `+0x7c` had already drifted from the
UDT-authored baseline (77 vs 90) by the time of the FIRST (pristine turn-1)
dump, i.e. before any order was issued this session, consistent with
per-turn decay (next paragraph) already having ticked once for this
specific unit during whatever the engine does between scenario load and the
first dump point. The mapping itself reads 100% exact on every OTHER field
of every OTHER unit; this is a baseline-drift artifact, not a mismatch.

**`+0x9c` = supply, not a boolean gate — upgrades orders.md's own "the
`+0x9c` gate — ANSWERED" section.** That section (fire-estimate lane) reads
`unit+0x9c == 0` as an "is this unit on-board/order-tracked" validity check
and left the dword's own semantics untraced. The dump shows `+0x9c` is a
genuine small-integer supply count (values 6/8/10/12/14 across the corpus —
the same range as WEAPON.TXT's "Full Supply" column udt.md's own col-12
refutation cites) that DECREASES by exactly 1 on Radford (attacker, 10→9)
matching combat.md's own CR 0xd (`CR_UPDATE_SUPPLY_REDUCTION: unit.supply -=
1`) to the letter, and separately receives the end-turn bulk-resupply
bump (below). So `unit+0x9c == 0` is exactly the same "Out of supply" test
combat.md's FORMULA.C section already documents for the ON-BOARD struct's
`+0x68` (`combat_FirePowerAttackCalc`'s supply gate) — this is its roster
equivalent, now fully named rather than a bare validity dword. Boone
(defender) also drops 8→6 (−2, not the flat −1 the attacker's CR 0xd alone
would predict) — plausibly a defender-side supply cost from the same
attack or an interaction with the dug-in-loss event below; not
individually decomposed this pass, noted as a minor open residual on an
otherwise-solid pin.

**RESOLVED (Stage 6 Task 5 spec review, 2026-07-11): the initial-value
source is `.UDT` field 14.** udt.md's field-14 row (`u14`, "record +0x9c")
previously read "no engine consumer identified" — that consumer is this
same supply count, and the load-time source column is field 14 itself
(the loader writes column 14 straight into +0x9c, same as every other
sequentially-loaded field; udt.md's own range note for field 14, "range
0-14, 12 distinct," is the pre-play spread of initial supply values,
consistent with the 6/8/10/12/14 corpus range this section already
documents). Corpus-diff-verified 43/43 exact against
`re/extracted/dyntrace-2026-07-11/roster.bin`: every one of BULL1's 43
units' pristine-dump `+0x9c` byte equals its own `.UDT` field-14 value.
udt.md's field-14 row and "col 14 still open" note are updated to match.

**`+0xb0` formation — dynamically confirmed, not new, NOT side-exclusive
(corrected, Stage 6 Task 4.6 fix round).** Several records flip `0→1`
between the two dumps — exactly matching orders.md §3b's existing "2-way
formation boolean" pin, not a new "fired" flag as first suspected
mid-analysis. Most are Union (side 1: ids 2000/2001/2003/2008/2009/2011/
2012/2013), but TWO Confederate (side 0) records flip the same way —
id 1004 "Early's Brigade" and id 1012 "Shields' Bn" — so this is not a
Union-exclusive pattern; an earlier writeup of this section overstated
that. The Union AI made unobserved turn-1 attacks/moves in this same
session (per the coordinator's own capture notes), and formation-toggle is
a normal side effect of mounted/dismounted cavalry combat (orders.md §3b's
"class flavoring" note) — plausibly explaining the Union majority, but the
two Confederate flips are NOT independently explained (Early's Brigade and
Shields' Bn weren't the attacker/defender in the observed Radford/Boone
fight, and no other order against them was captured this session) — left
OPEN rather than guessed. No correction needed to the `+0xb0` = formation
identity itself; recorded as an independent dynamic confirmation of an
existing pin, with the side-exclusivity claim withdrawn.

**`+0xd0` dugInFlags — dynamically confirmed.** Boone's Sharpshooters
(the defender, pre-entrenched per battlefield.md's own
"16-battle-enemy-selected-dugin.png") shows `+0xd0: 1→0` across the attack
— the defending unit's dug-in status is cleared by being successfully
attacked, consistent with the existing `!= 0` test semantics (types.h);
not previously observed changing live.

**`+0xd4`/`+0xd8`/`+0xa8` — OPEN, combat-state shards, not chased to a
confident name this pass.** On the two combatants only: Boone (defender)
`+0xa8: 0→1`, `+0xd0: 1→0` (above), `+0xd4: 0→4`; Radford (attacker)
`+0xd4: 0→3`, `+0xd8` (a signed int32) `0→-2`. Separately, the SAME `+0xd8`
field reads `0→8` on numerous OTHER (uninvolved, unmoved) units after the
end-turn bulk resupply (next section) — so `+0xd8` is evidently a small
per-turn state/outcome code whose value space includes at least
`{-2, 0, 8}`, shared between a "just fought" outcome and a "just
resupplied" outcome, not a flag exclusive to either. Plausible candidates
(untested): a per-unit "last CR_* outcome" or "history-stat discriminant"
mirror (combat.md's CR 0x18/0x19 history-stat step takes a discriminant
argument in the same small-int range) or a formation/state-transition code
tied to `state_ExecuteMoveOrder`'s own `local_14` result codes (orders.md
§3, values 0/1/2 — not an exact match to 8/−2 but the same shape of "small
outcome code" idiom this codebase reuses often). Left open rather than
guessed; a future pass with a wider corpus (more distinct combat outcomes:
a retreat, a surrender, an artillery duel) would disambiguate quickly.

### Per-turn `+0x7c` decay — a fatigue/readiness mechanic, OPEN mechanism

Every unit whose `+0x7c` (`.UDT` col 9, one of the five combat stat-cluster
bytes) started at the corpus baseline of 90 dropped by 5-22 over the two
turns spanned by this dump pair (30 of 43 records changed; the other 13
already sat below 90 at the first dump and were not independently
re-checked against a THIRD dump, so whether they decay identically isn't
confirmed). No corresponding mechanism was chased in Ghidra this pass —
recorded as an empirical fact (a real per-turn or per-side-half stat drift
exists on this field) for whoever next touches FORMULA.C's org/health
recovery lane (`combat_MoveAffectOnOrg`/`OnHealth`, combat.md's own
"FORMULA.C interiors" section) to check whether this is the SAME
mechanism read backwards (recovery framed as decay, or vice versa) or a
genuinely separate readiness stat. Flagged, not resolved.

### End-turn bulk resupply — CONFIRMED (upgrades orders.md §3c from inference)

orders.md §3c's "End-turn bulk pass" was previously a **bounded dead end**:
"the ladder-driving code that iterates 'all units that did not move this
turn' wasn't isolated ... this is inference, not a confirmed read." This
dump pair directly observes the effect Andy's "Full Supply" choice at his
end-of-turn modal produced: 27 of 43 records changed at least one of
`+0x74`/`+0x78`/`+0x9c`/`+0xd8` between the dumps, and the pattern matches
orders.md's own prediction exactly — **units that moved or attacked this
turn were excluded**: Radford (id 1013, moved+attacked) shows `+0x74`/`+0x78`
DROPPING (−15/−20, the per-turn decay above, uncompensated) and `+0xd8`
going to the combat-outcome value (−2, above) rather than the resupply
value (+8); the other Confederate (side 0) records that DIDN'T move this
turn universally show `+0x74`/`+0x78` up 5-8, `+0x9c` (supply) up exactly
+2, and `+0xd8` set to 8 — a clean, consistent three-field resupply
signature applied uniformly to every eligible unit. This is now an
empirically CONFIRMED mechanism (still without the exact Ghidra loop
isolated — that remains open — but no longer "inference"): end-turn bulk
resupply targets exactly the units with no move/attack this turn, and
grants a fixed `(+74:+Δ, +78:+Δ, +9c:+2, +d8:=8)` bundle keyed off the
chosen supply tier. Union (side 1, not the side ending its turn) records
show smaller, less consistent `+0x74`/`+0x78` deltas and no `+0x9c`/`+0xd8`
change at all — consistent with the resupply pass being scoped to the
side whose turn is ending, matching orders.md's own framing of this as a
per-side end-turn action.

### DRL/Combat.c constants cross-check — CONFIRMED (Stage 6 Task 4.6 fix round, spec review)

Since the engine verdict above means Task 9's exact-math port must be
implemented against the DRL/combatrl.c side (`combat_Drl*`), not the
Combat.c side these constants were originally read from (below), the
reviewer cross-checked whether the DRL functions actually share the SAME
numeric constants or merely the same shape. They do, exactly:

- **`combat_DrlTakeEffectOfBeingShot`** (`00493a80`) is a structural twin of
  `combat_TakeEffectOfBeingShot` (`004231c0`): the same `k1=0.01` double-applied
  at two `FMUL` sites, the same `k2=0.4`, the same `2.5×` menKilled amplifier
  — but the constants live in a **separate, independently-compiled data
  pool** (`004ea520`/`004ea528`/`004ea530` for the DRL side vs
  `004ea080`/`004ea088`/`004ea0a0` for the Combat.c side): numerically
  identical values, identical operation order, different addresses. Two
  copies of the same formula, not one shared memory location.
- **`combat_DrlFpCavDismounted`** (`0046a8f0`) is the same twin relationship
  to `combat_FpCavDismountedAttack` (`004ca010`): the same constant signature
  (`0.01`×5, `1.1`, `0.8`, plus a `combat_MyRandom`-equivalent roll), its own
  separately-compiled constant pool.

**Consequence for Task 9**: the exact-arithmetic derivations in this file's
`FORMULA.C constants`/`Casualty formula`/`four firepower variants` sections
below were read off the Combat.c side (the side that was easiest to
raw-disassemble at the time), but since the values are numerically identical
between the two engines, Task 9 does NOT need to re-derive them from the
DRL side's own instruction stream — reuse these constants directly, just
apply them against the roster (`Cwg2UnitRosterRec`) field offsets from the
live-field map above rather than the on-board (`Cwg2UnitBattleRec`) offsets
these sections cite.

**⚠ CAVEAT Task 9 MUST NOT skip: this cross-check is a 2-function spot-check,
not an exhaustive audit.** Only `combat_DrlTakeEffectOfBeingShot` and
`combat_DrlFpCavDismounted` — the two DRL functions with the clearest
DRL/Combat.c naming symmetry — were actually opened and diffed this pass.
The other three firepower variants (`combat_FpInfDefendAndCavalry`,
`combat_FpInfAttackAndCavalry`, `combat_FpInfCharge`) and their own DRL
twins were NOT individually checked; "the values are numerically identical
between the two engines" is asserted only for the two pairs above and
extrapolated to the rest by naming-symmetry pattern, not verified
instruction-by-instruction. **Before Task 9 ships a constant it hasn't
personally re-derived from the DRL side, spot-check it against its DRL twin
the same way this pass did** — if a future pass finds a DRL-side constant
that numerically diverges from its Combat.c twin, that overrides this note
for that one constant specifically.

**UPGRADED to a full audit (Stage 6 Task 9).** The 2-function spot-check
above is superseded — Task 9 independently re-verified every remaining
constant pair by reading the raw PE file bytes directly at BOTH the
Combat.c-side and DRL-side data addresses (bypassing Ghidra's decompiler
entirely, sidestepping the "double k1"-style float-rendering risk rather
than just working around it), for every formula `rules/formula.{h,cpp}`
ports:

| formula | Combat.c addr | DRL twin addr | verdict |
|---|---|---|---|
| casualty formula | `004231c0` | `00493a80` | CONFIRMED (pre-existing pin, not re-litigated) |
| firepower: inf-defend/cav | `004c65a0` | `00468eb0` | CONFIRMED (raw PE bytes, all 4 constants identical) |
| firepower: inf-attack/cav | `004c6970` | `004690c0` | CONFIRMED (raw PE bytes; chained integer heightFactor op-order identical) |
| firepower: cav-dismounted | `004ca010` | `0046a8f0` | CONFIRMED (pre-existing pin; independently RE-confirmed via raw PE bytes + full FPU disassembly this task) |
| firepower: inf-charge (ex-WeapHthcf) | `004ca250` | `0046ab00` | CONFIRMED (raw FPU instruction-stream disasm — decompiled C elides the final multiply chain on BOTH sides, a shared FPU-stack-passthrough artifact; op-order + all 3 constants identical) |
| surrender/desertion trigger | `004c9b70` | `0046a490` | CONFIRMED (raw PE bytes: ratio threshold 2.0 identical both sides) |
| leader-death check | `00423af0` | `00492e90` | CONFIRMED (raw PE bytes: all 4 base-factor/scale constants identical) |
| morale-value core | `004c88c0` | `00469af0` | CONFIRMED (raw PE bytes: stat-scale + final-scale constants identical) — NEW pin this task, see "Morale check dispatch" below |
| morale threshold: attacker-normal | `004c7e40` | not located this pass | not independently checked (reuses `kBodyScaleDefend`, itself confirmed) |
| morale threshold: morale-level-defend | `004c81a0` | `00469950` | structural match confirmed (debug-string family, branch shape); threshold reuses `kBodyScaleAttack` (confirmed) |
| morale threshold: stand-fast | `004c8010` | `004697b0` | structural match confirmed; own DRL-side `_DAT_` address not extracted (threshold constant `1.15` confirmed Combat.c-side only) |

No divergence found in any pair — every constant that WAS extracted from
both sides is bit-for-bit identical. Method: a scratch PE-header parser
(uncommitted per convention) computing each `_DAT_xxxxxx`/`004ea...`
address's RVA→file-offset directly and reading the raw 8-byte little-endian
double, cross-checked against a scratch Ghidra FPU-instruction disassembly
dump for the two functions (`combat_FpInfCharge`/`FUN_0046ab00`) whose
decompiled C elides the arithmetic entirely.

**Fix round (spec review) — the constants held, two SHAPE bugs did not.**
The audit above verified every constant BIT PATTERN correctly, but the
first implementation pass mischaracterized two things that aren't
constants: (1) the cover Prepared-vs-Natural SELECTION CONDITION (collapsed
two distinct call-site gates — casualty formula's `param_3`/`g_CombatType`
gate, firepower-defend's rear-attack gate — into one bare `unit.dugIn`
check; corrected in "UDT/UNITTYPE column findings" above and the "cover"
paragraph of the Casualty formula section); (2) `applyCasualties`' `pct`
clamp (added an uncited defensive LOWER bound the original doesn't have —
only the upper bound is a real clamp, the lower-bound check is assert-only;
corrected in the since-removed `rules/formula.cpp` (PR #30; recoverable at
tag `s6-formula-cr-pipeline-port`), unreachable with real corpus cover
ranges). Both are reminders that a verified constant doesn't imply a
verified CONDITION around it — the surrounding branch shape needs the same
re-read-the-raw-decompile discipline as the float bytes do.

## FORMULA.C constants — instruction-verified (Stage 6 Task 3, ANSWERED)

Extracted by raw disassembly of the four firepower variants and
`combat_TakeEffectOfBeingShot` (`re/scripts/ghidra_run.sh` + a session-scratch
disassembly/data dump, uncommitted per convention — not the decompiler's
float rendering, which is provably unreliable here: see the "double
`k1`" note below). All are IEEE-754 **doubles** (8-byte, `FMUL double ptr
[...]`/`FADD double ptr [...]` operands throughout — there is no `float`
(4-byte) FORMULA.C math anywhere in this lane). FPU intermediates are the
native x87 80-bit extended stack (`float10` in the decompiler's own
rendering); only the final `FSTP` to a memory double, and the subsequent
`__ftol`-style truncation (`CALL 004df1c8`, truncate-toward-zero, standard
`(int)` cast semantics), narrow the result. A modern SSE2/ARM double-only
port will differ from the original at the low-order-bit level in rare
cases; Andy-accepted deviation, not chased further (the exact-bit-pattern
citation convention the removed `formula.h` established, Task 9).

| symbol | address | hex (LE bytes) | decimal | used by |
|---|---|---|---|---|
| `k1` (casualty cover-discount / global scale) | `_DAT_004ea080` | `7b 14 ae 47 e1 7a 84 3f` | **0.01** | `combat_TakeEffectOfBeingShot` — **twice** (see below) |
| `k2` (casualty denominator scale) | `_DAT_004ea088` | `9a 99 99 99 99 99 d9 3f` | **0.4** | `combat_TakeEffectOfBeingShot` |
| menKilled amplifier | `_DAT_004ea0a0` | `00 00 00 00 00 00 04 40` | **2.5** | `combat_TakeEffectOfBeingShot` — **NEW, not in any prior pass's shape notes** |
| stat-sum percent scale | `_DAT_004ea700` | `7b 14 ae 47 e1 7a 84 3f` | **0.01** | all four firepower variants (leader/exp/quality/morale sum, weapon power, org, health — reused ~4-5× per variant, always the same constant); ALSO the final scale in `combat_FpInfAttackAndCavalry`'s chained integer heightFactor (`(10-abs(Δ)*Δ)*10`, then `*0.01` with this constant — not a dedicated `0.1` literal, see the variant below) |
| cover scale | `_DAT_004ea708` | `7b 14 ae 47 e1 7a 94 3f` | **0.02** | `combat_FpInfDefendAndCavalry` only |
| cover bias | `_DAT_004ea6e8` | `00 00 00 00 00 00 f0 3f` | **1.0** | `combat_FpInfDefendAndCavalry` only |
| body-term scale (defend/cavalry) | `_DAT_004ea710` | `33 33 33 33 33 33 f3 3f` | **1.2** | `combat_FpInfDefendAndCavalry` |
| body-term scale (attack/dismounted/charge) | `_DAT_004ea718` | `9a 99 99 99 99 99 f1 3f` | **1.1** | `combat_FpInfAttackAndCavalry`, `combat_FpCavDismountedAttack`, `combat_FpInfCharge` (ex-`combat_WeapHthcf`, see rename below) |
| men-count scale (dismounted/charge) | `_DAT_004ea790` | `9a 99 99 99 99 99 e9 3f` | **0.8** | `combat_FpCavDismountedAttack`, `combat_FpInfCharge` |
| fire-estimate elevation-factor scale | `_DAT_004ea1c8` | `9a 99 99 99 99 99 b9 3f` | **0.1** | `combat_FireEstimateElevationFactor` (`004664c0`, also in both live formulas, #68) |
| fire-estimate elevation-factor bias | `_DAT_004ea208` | `00 00 00 00 00 00 f0 3f` | **1.0** | `combat_FireEstimateElevationFactor` (`004664c0`) |

**The "double `k1`" finding (a real arithmetic fact, not a decompiler
artifact).** `combat_TakeEffectOfBeingShot`'s decompiled C shows `_DAT_004ea080`
used twice — once inside the numerator, once multiplying the whole
quotient — and the file-header "globals overlap" warning made that look
like a possible mislabeling. **Raw disassembly confirms it is real**: two
separate `FMUL double ptr [0x004ea080]` instructions (`00423564` and
`0042358c`), both against the identical 8-byte address. See the exact
casualty formula below.

## Casualty formula (`combat_TakeEffectOfBeingShot` `004231c0`) — exact arithmetic, ANSWERED

> DEAD on the live path — port the "Live combat formula family" (Stage 6
> Task 9b) section / Salvage map below instead
> (`combat_DrlAttackSeverity`/`combat_DrlApplyCasualtySeverity`).

Instruction-verified end to end (raw disasm `00423548`-`004237af`; every
constant above confirmed by its own `FMUL`/`FADD`/`FDIVP`/`FSUBP` site).
**Corrects the prior SHAPE-only note**: the amplifier constant (2.5) and
the double use of `k1` were not previously captured.

```
cover8 = cover * 8                                     // int, cover from the terrain/UNITTYPE cover lookup
X      = firePower - cover8 * firePower * k1           // k1 = 0.01           (00423564)
raw    = X / (numThem * k2)                             // k2 = 0.4            (00423570/0042357f FDIVP)
pct_casualties = raw * k1                                // k1 = 0.01 AGAIN     (0042358c)
clamp pct_casualties to [0.0, 1.0]

rawMenKilled    = origMen(unitBeingShot) * pct_casualties * 2.5     // _DAT_004ea0a0 (00423639) -- NEW constant
cappedMenKilled = min( origMen(unitBeingShot), trunc(rawMenKilled) )
unitStrength(+0x5e) -= cappedMenKilled
```

`firePower` = the precomputed `g_AttackerFirePower`/`g_DefenderFirePower`
(role-dependent, per the CR 7/0xc dispatch already documented). `numThem`:
when the DEFENDER is being shot (`param_3!=0`), `numThem = DAT_004ee858`
("num of men being attacked" — total defenders' current strength, set by
`combat_SelectUnitsToAttack`); when the ATTACKER is being shot by return
fire (`param_3==0`), `numThem = origMen(g_AttackingUnitNum)` (the
attacker's own starting strength, via `FUN_00486a10`). `origMen(unit)` =
`FUN_00486a10(unit)` = `(health * strength) / 100`, floored to 1 if
strength>0 (an "effective men" figure, NOT the roster's raw `origMen`
column — a distinct, smaller, health-derated quantity; do not conflate
with `UnitRecord::origMen`). `cover` is the terrain+UNITTYPE cover byte
(natural `+0x27` or prepared/dug-in `+0x2e`), selected by the FULL gate at
`00423558`-ish (lines 58-65 of the raw decompile): Natural applies when
`param_3==0` (attacker taking return fire) OR `g_CombatType==10` OR the
unit isn't dug in; Prepared applies only when ALL THREE of (defender being
shot AND `combatType!=10` AND dug in) hold — NOT a bare dug-in test (Task 9
fix round correction; an earlier port pass dropped the `param_3`/
`g_CombatType` legs of this gate). **SUPERSEDED source table for the live
engine** — see the "UDT/UNITTYPE column findings" section below, itself
superseded by TERRFX.TXT's `Prepared`/`Natural` columns per the Dyntrace
verdict; the CONDITION documented here stays correct for both engines
(Task 9 fix round: confirmed identical gate shape on the DRL casualty twin
`00493a80`), only the underlying TABLE the cover byte comes from changed.

Two pre-adjustment passes run on `firePower` before the formula above
(not fully bit-traced this pass, shape confirmed from decompiled C, which
is trustworthy here — no printf-argument conflation at these sites): (a) a
rear-attack/artillery-class multiplier (×1.5 `_DAT_004ea070` when
`g_CombatType==0xe` and the shooter is the opposing player's own unit; ×0.5
`_DAT_004ea078` when `DAT_004ee87c` — an artillery-duel flag — is set and
the unit's class is 2 [quality-review fix: class 2 is Engineer per
UNITTYPE.TXT's own class column, NOT artillery -- artillery is class 7, see
the class-number legend near this file's own top; the "artillery-duel flag"
framing may still be correct behaviorally, only the class-name label was
wrong]); (b) when the DEFENDER is being shot,
`firePower` is divided by `DAT_004ee858` (spread across all defenders in
the hex) then re-multiplied by the per-unit `firePower` — an
"average-then-reapply" normalization whose net effect on a single
defender in a 1-unit hex is a no-op, and whose effect with multiple
defenders needs revisiting if Task 9 sees stacked-defender test failures.

## Killed-vs-wounded split — ANSWERED (Stage 6 Task 3)

> DEAD on the live path — the live split is `combat_DrlApplyCasualtySeverity`'s
> deterministic 1/3-killed 2/3-wounded rule (NOT this 6-way random roll), see
> the "Live combat formula family" (Stage 6 Task 9b) section instead.

Immediately after `cappedMenKilled` is finalized, one `rng_RandGame()` roll
(`00486aa0`) drives a **6-way randomized split** (raw asm `00423650`-`004236d5`,
mirrored `004236dd`-`00423746` for the opposite side):

```
rollIdx = round(roll * 6 / 32768)                        // 0..5, uniform
killedFrac   = (rollIdx + 28) / 100                       // 28%..33%
woundedFrac  = (72 - rollIdx) / 100                        // 67%..72%  (always sums to 100%)
killed  = trunc(cappedMenKilled * killedFrac  * k1)        // k1=0.01, the "(rollIdx+28)*0.01" multiply
wounded = trunc(cappedMenKilled * woundedFrac * k1)        // k1=0.01, the "(72-rollIdx)*0.01" multiply
```

**Confederate**: `killed -> _DAT_005e1754`, `wounded -> _DAT_005f413c`.
**Union**: `killed -> _DAT_005e1758`, `wounded -> _DAT_005f4140`. (Resolves
the prior "which is which" open question: the SMALLER ~30% share is killed,
the LARGER ~70% share is wounded — matches Civil War casualty-ratio
convention and the live casualty-report numbers, e.g. gameplay.md's
104 killed / 209 wounded ≈ 33%/67%.) `g_AttackerCasualties`/
`g_DefenderCasualties` (set 1) get `killed+wounded+1` added, confirming the
existing "+1" note was correct and is not a rounding artifact.

## FORMULA.C interiors — named (Stage 6 Task 3, ANSWERED)

`004c78a0`/`004c7b10` are **NOT** casualty-roll modulators (correcting the
prior open-question framing) — their own enter-trace debug strings name
them exactly: `004c78a0` = **`f_move_affect_on_org`**, `004c7b10` =
**`f_move_affect_on_health`**. Both compute a post-move organization/health
RECOVERY delta (not a combat input): read a per-unit-type/terrain "org
recovery" byte (`g_UnitDbTable[...][class+0x3c]` for org, `+0x35` for
health), adjust for the turn-schedule index (day/night-ish, `+2` or `×3`
tiers, capped at 12), then loop that many times rolling `rng_RandGame()`
(scaled to a 0..11 decile) into a small lookup table (`DAT_004fd838` normal
/ `DAT_004fd868` autoplay-alt, both `{0,0,0,0,1,1,1,1,1,1,1,2}`-shaped),
summing and clamping to `[0,99]`; the result is negated if a per-unit
"retreating" bit (`unk_0x55[0]&4`) is set together with a global
`DAT_005f3df8` context flag. Called from movement, not from
`combat_TakeEffectOfBeingShot` — out of scope for the casualty formula
itself, but relevant to `rules/movement.cpp`'s post-move stat drift if
Stage 6 wants it (not required by the plan; noting for completeness).
`004c9200` stays `combat_MyRandom` (Task 18.5) — its roll table
(`DAT_004fd810`) is now dumped: `{80,90,90,100,100,100,100,110,110,120}`
(10 entries, index = `round(roll*10/32768)`), i.e. a **±20% noise factor
centered at 100**, consumed as `combat_MyRandom()*0.01` in the two
random-modulated firepower variants below.

## The four firepower variants — exact arithmetic (Stage 6 Task 3, ANSWERED)

> DEAD on the live path for casualty/damage resolution — port the "Live
> combat formula family" (Stage 6 Task 9b) section / Salvage map instead.
> (Their DRL twins remain relevant to the fire-ESTIMATE panel, a separate
> pre-attack display concern — Task 11 territory, not this section.)

All four read the on-board stat block (`g_UnitBattleData+unit*0xc8`) and the
two derived stat tables (`g_CombatWeaponPwrTable`/`g_CombatLeaderTable`,
stride `0x68`, power/influence at `+0x2e`). Every multiply chain below is
instruction-verified (order matters for byte-exact float rounding — this is
literally what "operation order" means for the port). `combat_FirePowerAttackCalc`
(`004c6240`) dispatches on unit class to the four; supply-gated
(`unit+0x68==0` -> 0, "Out of supply") before any of this runs.

**`combat_FpInfDefendAndCavalry` (`004c65a0`)** — infantry/cavalry
defending:
```
statTerm  = (leaderInfl + experience + quality + morale) * 0.01
coverTerm = cover * 0.02 + 1.0
weaponTerm = weaponPower * 0.01
bodyTerm  = (((health * 0.01) * men) * 1.2) * (organization * 0.01)
firePower = trunc( bodyTerm * weaponTerm * coverTerm * statTerm )     // this exact left-to-right order
```

**`combat_FpInfAttackAndCavalry` (`004c6970`)** — infantry/cavalry
attacking (no cover term; adds a terrain-HEIGHT delta term instead):
```
heightChg = terrHeight(hexTo) - terrHeight(hexFrom)      // DAT_005e176b byte grid, 0 if hexFrom<0
heightIntTerm = (10 - abs(heightChg)*heightChg) * 10      // INTEGER arithmetic throughout (signed-quadratic penalty/bonus)
heightFactor = (double)heightIntTerm * 0.01                // g_FormulaStatPct AGAIN -- NOT a dedicated 0.1 literal; the FILD/FMUL
                                                             // is chained onto the *10 int result, so port the int step literally
                                                             // (fold-to-0.1 is float-identical here but is not what the game does)
statTerm  = (leaderInfl + experience + quality + morale) * 0.01
weaponTerm = weaponPower * 0.01
bodyTerm  = ((organization * 0.01) * 1.1 * (health * 0.01)) * men
firePower = trunc( bodyTerm * heightFactor * weaponTerm * statTerm )
```
Note the body-term multiply ORDER differs from the defend variant (constant
`1.1` applied to `organization` early here, vs `1.2` applied last to the
whole product in the defend variant) — this is a real, instruction-verified
asymmetry, not a copy-paste-equivalent restatement; port both literally.

**`combat_FpCavDismountedAttack` (`004ca010`)** — dismounted cavalry
attacking (random-modulated):
```
rollTerm  = combat_MyRandom() * 0.01                       // 0.8..1.2 noise
statTerm  = (leaderInfl + experience + quality + morale) * 0.01
bodyTerm  = ((organization * 0.01) * 1.1 * (health * 0.01)) * (men * 0.8)   // _DAT_004ea790
weaponTerm = weaponPower * 0.01
firePower = trunc( rollTerm * statTerm * bodyTerm * weaponTerm )
```

**`combat_FpInfCharge` (`004ca250`, RENAMED — see below)** — the
melee/charge/HTHCF variant:
```
menRatio  = trunc(attackerMen / numMenBeingAttacked)  as a double, or 1.0 if numMenBeingAttacked==0
rollFactor = trunc( combat_MyRandom() / 100 )               // 0..5 roll -> {0,0,1,1,1} (roughly 50/50 zero-out)
statTerm  = (leaderInfl + experience + quality + morale) * 0.01
bodyTerm  = ((organization * 0.01) * 1.1 * (health * 0.01)) * (men * 0.8)
weaponTerm = weapHthcf(+0x36, NOT "Weapon Pwr" +0x2e -- a DIFFERENT column) * 0.01
firePower = trunc( statTerm * bodyTerm * weaponTerm * rollFactor * menRatio )
```

**RENAME (Stage 6 Task 3, corrects a prior misnaming).** `004ca250`'s
existing name `combat_WeapHthcf` was sourced from an INTERNAL debug-print
label ("Weap hthcf = %d", one of its stat dumps). Its own enter-trace debug
string — the reliable function-identity signal used everywhere else in this
file — is **`f_fire_power_inf_charge`** (`004fe3dc`), matching the sibling
`f_fire_power_*` naming family. Renamed to `combat_FpInfCharge` in
`functions.d/combat.tsv`; `combat_WeapHthcf` should not be used in Stage 6
code.

## rand call-site inventory (game `_rand` = 00486aa0)

Combat-lane callers of `00486aa0` (from `callgraph.txt`):

| addr | function | role of the roll |
|---|---|---|
| `004231c0` | `combat_TakeEffectOfBeingShot` | casualty randomization + the killed/wounded 6-way split roll (Combat.c) |
| `00423af0` | `combat_LeaderDeathCheck` | leader-death/wound chance roll, PLUS a second roll sizing the wound (Combat.c) |
| `00492e90` | `combat_DrlLeaderDeathCheck` | leader-death chance (combatrl.c) |
| `00493a80` | `combat_DrlTakeEffectOfBeingShot` | casualty randomization (combatrl.c) |
| `004c78a0` `combat_MoveAffectOnOrg`, `004c7b10` `combat_MoveAffectOnHealth` | FORMULA.C, movement-context stat recovery, NOT combat inputs (Stage 6 Task 3, ANSWERED — see below) | post-move org/health regen rolls |
| `004c9200` `combat_MyRandom` | FORMULA.C | the ±20%-noise roll consumed by `combat_FpCavDismountedAttack`/`combat_FpInfCharge` (Task 18.5 name `f_my_random`; `g_fixed_random` `004fdc2c` override forces a roll of 100 — see [net.md](net.md)) |

Non-combat callers `00459080/00459100/00459590` are Campaign.c (Task 18).
`004df000` (CRT `rand`) has separate callers — Task 17 confirms `00486aa0` is
the live game copy. (Task 17 outcome: BOTH copies are live; `00486aa0` is the
game/combat stream, `004df000` the per-command-reseeded utility stream — see
[rng.md](rng.md).)

## The on-board unit struct (`g_UnitBattleData`, s_unit_data)

Combat reads/writes the **on-board** unit array at `g_UnitBattleData (005e067c)`
(`g_UnitBattleData`), **200-byte (0xc8) stride** — distinct from the loader's
roster `g_UnitDataTable` (`007d0fc0`, 0xf8 stride). (Task 18: a third layout
exists — the campaign unit DB `g_UnitDbTable` `005f3e1c`, 0x66/rec, serialized
in the binary `.scn`/`.sav` container — see [campaign.md](campaign.md).)
Battle-record offsets
observed (for Stage 6 / Task 19 types.h):

| off | field | off | field |
|---|---|---|---|
| +0x00 | side (0=Confederate) | +0x60 | experience |
| +0x08 | unit class (0/1/2/3) | +0x61 | quality |
| +0x40 | weaponIdx (word) | +0x62 | health |
| +0x42 | leaderIdx (word) | +0x63 | organization |
| +0x50 | current hex | +0x64 | morale |
| +0x54 | flags (bit4=fired, 0x40=dug-in) | +0x68 | supply count |
| +0x5e | current strength (men, word) | +0x6c/+0x6e | offenses/defenses count |
| +0x91 | mounted/dismounted flag (orders.md §3b: one system with the roster's formation bit) | +0x80 | history-stat accumulator |
| +0x55[0] bit 4 (0x4) | "retreating"-ish context flag (read by `combat_MoveAffectOnOrg`/`OnHealth`) | +0x55[0] bit 0x100 | "leader-death-processed" flag (set by `combat_CheckForAndReplaceLeader`) |

**Stat-plumbing writer (the roster-to-board copy) — REFRAMED (spec review,
Stage 6 Task 3 fix round).** The plan's Step 4 asked for "the loader that
fills `g_UnitBattleData` +0x60..64 from the roster" so the UDT cols 7-11
positional identity could be pinned exactly. The search and its negative
result stand (grepped every decompiled shard touching BOTH
`g_UnitDataTable` and `g_UnitBattleData` in the same function body — no
hits; the reviewer independently re-verified this is a genuine negative,
not a missed literal xref) — **but the interpretation needs correcting.**

Three mechanisms, not two, are now distinguished:

1. **SAVE/CAMPAIGN loads — confirmed mechanism.** `save_ReadUnitsOnBoardSection`
   (`00402050`)/`save_WriteUnitsOnBoardSection` (`004021d0`), driven by
   `save_ReadScnFile`/`save_WriteScnFile` (`0041e500`/`0041e200`) and
   `campaign_RestoreBattleTables` (`004598d0`), read/write the on-board
   array as its own section of the binary `.scn`/`.sav` container
   (campaign.md §2). This is real and load-bearing for campaign play and
   for resuming a saved game.
2. **Fresh standalone-battle population — OPEN, and now known to be a
   genuinely hidden path, not a missing-search problem.** The coordinator
   confirmed empirically (2026-07, both the shipped iso corpus AND a live
   Wine install tree — `~/.wine-cwg2-whq/drive_c/cwg/SCENARIO/` — checked
   directly): **zero `.scn` files exist anywhere**, only the text-family
   `.UDT`/`.ORG`/`.LDR`/etc. per scenario (matching campaign.md's own
   long-standing "Where do `.scn` files come from?" open item — now
   answered in the negative: nowhere, for fresh battles).
   `SAVEGAME/` holds exactly `TUTOR1.SAV`, `TUTOR2.SAV`, and a `recent.sav`
   — no per-scenario container. **Yet the original demonstrably loads and
   plays a fresh BULL1 battle from the text corpus alone** (gameplay.md's
   entire capture session). So a roster-to-board population path
   necessarily exists in `Cwg2.exe` for the fresh-battle case — this
   pass's negative grep just didn't find it, most likely because (by
   analogy with the sprite-sheet pixel writers this project has hit
   before) the builder takes the on-board array's base as a **parameter**
   passed down a call chain, rather than referencing `g_UnitBattleData`
   by its literal address — invisible to a literal-symbol grep, findable
   only by tracing forward from the battle-open call site or by a
   live read-only memory dump at battle-start (a dyntrace item the
   coordinator is scheduling).

   **RESOLVED (for the STAT CLUSTER / combat-resolution consumer
   specifically), Stage 6 Task 4.6 (2026-07-11 dyntrace, SCOPED in the fix
   round) — the search was correctly negative because the premise was
   wrong, not because the builder was hidden.** The "Dyntrace 2026-07-11"
   section above traces the actual attack-order dispatch chain end to end
   (`input_HandleAttackClick`/`ai_DrlProcessOrderMessage` →
   `input_ApplyAttackCommand` → `combat_DrlDoCombatRule`) and finds
   `combat_DoTheCombat`/Combat.c — the consumer this item's Step 4 asked
   about, the one that would read a roster→board stat-cluster copy — is
   dead code once `g_ScenarioLoaded` goes true, which happens before the
   player ever reaches the turn-order UI. A live board dump taken pre/post
   a real attack confirms this at the byte level: zero pinned combat-side
   on-board fields changed. **There is no fresh-battle roster-to-board
   STAT population path to find, hidden or otherwise, for the combat engine
   — this item's original question is closed, not just bounded.**
   `loader_ReadUdtUnits` populating `g_UnitDataTable` (already pinned, no
   further mechanism needed) is the entire population story for a fresh
   battle's combat stats. **This is NOT a claim that `g_UnitBattleData` is
   universally unread/unwritten** — `state_PlaceDueReinforcements`
   (`00446ae0`) demonstrably writes it every turn-half for reinforcement
   placement, a genuinely separate consumer this item never asked about;
   see the top-of-section SCOPE note and orders.md §5c. Not claiming
   anything about whether that write is itself consumed downstream — open.
3. **Level-editor `.scn` authoring** (`save_WriteScnFile`'s "Saving
   scenario" mode) is a plausible SOURCE of `.scn` files in principle, but
   is now moot for Stage 6's fresh-battle path given (2) — not chased
   further.

**Corrected guidance for Task 5/9 (this pass's original advice to "extract
from the corpus .scn/.sav files" was WRONG and is withdrawn — no such
files exist to extract from):** Task 5's `buildBattleState`-from-roster
design stands as originally planned in the Stage 6 spec. The exact
cols-7-11 → stat mapping stays the sequential-columns hypothesis (five
consecutive UDT columns onto five consecutive battle-struct bytes,
matching cardinality via the firepower formula's consumer side) **pending
the live memory-dump confirmation** referenced above — Task 5 Step 1's own
STOP-and-flag instruction is the right gate if that dump hasn't landed by
the time Task 5 starts. `TUTOR1.SAV`/`TUTOR2.SAV` are noted as the only
shipped binary-container corpus (2 files) — useful for Stage 8's campaign
work, not a substitute for the missing fresh-battle builder here.

**RESOLVED, Stage 6 Task 4.6 (2026-07-11 dyntrace) — the live memory-dump
confirmation landed; Task 5 Step 1's STOP gate can be lifted.** See the
"Dyntrace 2026-07-11" section above for the full corpus-wide (43/43,
42/43) verification: the sequential-columns hypothesis is CONFIRMED
exactly — `.UDT` cols 7/8/9/10/11 → roster `+0x74`/`+0x78`/`+0x7c`/`+0x84`/
`+0x88` (`+0x80` sits unused between cols 9 and 10, still unidentified but
confirmed not part of the cluster). **This is the ROSTER offset mapping,
not the on-board `g_UnitBattleData+0x60..64` one the plan's Step 4
originally asked for** — per the engine-dispatch verdict above, the roster
IS the live struct, so this is the mapping Task 5's `buildBattleState`
actually needs; the on-board offsets stay documented for completeness
only. Positionally-to-named-stat identity (which of experience/quality/
health/organization/morale is column 7 vs 8 vs …) is still open — this
pass pins WHERE each column lands in memory, not WHICH named stat each
position is, since no roster-side consumer that reads them by individual
name (vs. as a block) was traced this pass either.

**Supply (+0x68 on-board / `+0x9c` roster) initial source, mounted
(`+0x91` on-board) initial value** — the on-board half of this question is
now moot (dead struct); the roster half is answered for the LIVE value
(`+0x9c` = supply count, confirmed above) but its INITIAL/load-time source
still wasn't independently re-derived this pass — plausibly just
`loader_ReadUdtUnits` writing a fixed or weapon-derived default at load,
not chased. No evidence found that contradicts udt.md's existing reading
of col 12 as unrelated (hexId, already resolved) or of a separate
supply-source column; left open. Mounted/dismounted initial value is
roster `+0xb0` (formation, confirmed above, not on-board `+0x91`); its
load-time default source is likewise not re-derived this pass.

## UDT / UNITTYPE / WEAPON column findings (cross-pollination)

- **UDT cols 7-11 "stat cluster" (udt.md open question) resolved to FIVE stats.**
  The fire-power formula reads five distinct per-unit stat bytes:
  **experience, quality, health, organization, morale**. That is exactly the
  five candidate columns 7-11 the doc flagged as "four named stats
  (org/health/quality/exp), one slot unaccounted." The unaccounted fifth is
  **morale**. (Combat reads them from the *battle* struct offsets above, but
  they originate in the UDT stat cluster.)
- **UDT col-15 (movement points) is NOT a combat input.** Combat firepower/
  casualties never read a movement-points field; col-15 stays a movement/state
  value (state lane), consistent with udt.md's "current MP" lead. Combat is not
  the consumer that pins it.
- **WEAPON "Weapon Pwr" and leader "Ldr Infl" confirmed as combat inputs.**
  Unit weaponIdx(+0x40) indexes a weapon table (`g_CombatWeaponPwrTable`
  `005f4514`, stride 0x68, power at +0x2e); leaderIdx(+0x42) indexes a leader
  table (`g_CombatLeaderTable` `005f44c8`, influence at +0x2e). **ANSWERED
  for CAMPAIGN/SAVE loads, REFRAMED for fresh battles (Stage 6 Task 3, fix
  round).** These are **NEITHER** a runtime derived/compacted view of the
  loader's `g_WeaponTable`/`g_LeaderTable`, **NOR** the same records — for
  the campaign-carryover/save-resume path, they are **their own
  independently-serialized binary tables**, reallocated directly from the
  `.scn`/`.sav` container's own sections by `campaign_RestoreBattleTables`
  (`004598d0`: mode 1 reallocs `g_CombatLeaderTable` sized `count*0x68`
  from a carryover source `004f39d8`, mode 2 reallocs
  `g_CombatWeaponPwrTable` sized `count*0x68` from `004f39dc`) and
  re-linked post-load by `save_RelinkUnitWeaponPtrs` (`0041ffc0`) —
  confirmed mechanism, reviewer-reproduced. **But this is the SAME open
  question as the on-board stat block above**: no `.scn` files exist for
  fresh standalone battles (confirmed empirically against both the iso
  corpus and a live install tree — see "Stat-plumbing writer" above), so
  for a fresh BULL1-style battle these tables must ALSO be populated by
  the same not-yet-found fresh-battle builder — there is nothing to
  "extract from `.scn`" because no `.scn` exists to extract from (this
  pass's original advice here is withdrawn). Whether that hidden builder
  derives `+0x2e`/`+0x36` from `WEAPON.TXT`/`.LDR` directly (making the
  0x68-stride table a fresh-load-time compaction after all, contradicting
  the "independently serialized" reading above for THIS path specifically)
  or from some other embedded default is exactly what the pending live
  memory-dump confirmation should resolve alongside the cols-7-11 mapping.
- **UNITTYPE combat-modifier columns feed terrain cover.** Terrain type per hex
  (grid `DAT_005e176a`/`DAT_005e176c`, stride 0x1c, indexed `row*0x32+col`)
  selects into the unit-type record (`FUN_00486870` base, stride 0x66) at +0x27
  (natural cover) or +0x2e (prepared/dug-in cover). That "cover" value is the
  `cover` operand in the casualty formula. This is the UNITTYPE "combat-modifier
  flags" columns (spread.md) in action.

  **SUPERSEDED for the live engine (Stage 6 Task 9, corrected in the fix
  round).** The above is the Combat.c-side reading (`g_UnitDbTable`/
  `FUN_00486870`-based) — dead code for combat resolution per the Dyntrace
  2026-07-11 verdict above. The DRL firepower-defend twin (`FUN_00468eb0`,
  read directly this task) sources `cover` from `state_
  BuildTerrainEffects`'s OWN result struct at `+0x28` (Prepared)/`+0x2c`
  (Natural) — the SAME `+0x10`-stride terrain-effects record `moveCost`/
  `applyFormationToggle` already resolve, one column past `Rest`'s own
  `+0x24`. TERRFX.TXT's real header confirms this exactly: column 12
  "Prepared" then column 13 "Natural", landing at `+0x28`/`+0x2c` by the
  SAME one-dword-per-column pattern already established for Move/Form/Dig
  In?/Rest. So `cover` is a TERRAIN property (TERRFX.TXT), not a unit-type
  property (UNITTYPE.TXT).

  **TWO DIFFERENT SELECTION CONDITIONS, not one shared `dugIn` test** (the
  fix-round correction — an earlier pass of this port collapsed both call
  sites into a single `unit.dugIn` check, dropping real gates on both
  sides):
  - **Casualty formula** (`combat_TakeEffectOfBeingShot`/`00493a80`, this
    section's own citation above): Natural when `param_3==0` (attacker
    taking return fire) OR `g_CombatType==10` OR not dug in; Prepared only
    when defender-being-shot AND `combatType!=10` AND dug in.
  - **Firepower-defend formula** (`combat_FpInfDefendAndCavalry`/
    `FUN_00468eb0`, the "four firepower variants" section above): Prepared
    only when dug in AND NOT a rear attack (`combat_
    AreWeAttackingFromTheRear`'s own result, `DAT_004ee810` — this file's
    "Rear-attack question" section); Natural otherwise. A rear attack
    strips prepared cover regardless of dug-in status.

  Ported as `rules/terrfx.h`'s `TerrFxRow::coverPrepared`/`coverNatural`
  fields; the live selection gates are in `rules/combat.cpp`'s
  `firePowerCore`/`attackSeverity`. The dead CR-pipeline pair
  `coverForCasualty`/`coverForFirepower` (`rules/formula.h`, two functions,
  not one — Task 9 fix round) was removed in PR #30 and is recoverable at tag
  `s6-formula-cr-pipeline-port`; see `docs/formats/spread.md`'s TERRFX.TXT
  row for the corpus citation. Task 10 owns threading real
  `param_3`/`g_CombatType`/rear-attack context through the CR pipeline to
  call these correctly — neither condition is derivable from `BattleUnit`
  alone.

## Where losses go — four accumulator sets (they are not the same counter)

A porter sees casualties written to four distinct groups of globals (a
desertion-specific fourth set added Stage 6 Task 3, below); they count
different things and coexist:

1. **Per-combat, keyed by combat role** — `g_AttackerCasualties` (`006026bc`)
   and `g_DefenderCasualties` (`006026c0`), rowed. `combat_TakeEffectOfBeingShot`
   adds this attack's men-lost to the *attacker* total when the attacker is the
   one being shot (param_3==0) and to the *defender* total when the defender is
   (param_3!=0); `combat_DoTheCombat` also adds an eliminated attacker's whole
   remaining strength to `g_AttackerCasualties`. These are the running totals for
   the current attack's bookkeeping (role-based, not side-based).
2. **Per-side battle totals, two sub-totals each** — Confederate
   `_DAT_005f413c`(wounded)/`_DAT_005e1754`(killed), Union
   `_DAT_005f4140`(wounded)/`_DAT_005e1758`(killed). **ANSWERED (Stage 6
   Task 3):** which is which, and the exact 6-way randomized split
   producing them, are pinned in "Killed-vs-wounded split" above. Cumulative
   across the battle; these feed the after-action CONFEDERATE/UNION LOSSES
   report (state lane, RE-prep C).
3. **Per-side elimination tally** — Confederate `_DAT_005f4184`, Union
   `_DAT_005f4188`. `combat_DoTheCombat` adds here *only* on the unit-eliminated
   path (attacker that cannot retreat, `combat_GetRetreatHex` == -1): the whole
   remaining strength of the destroyed unit, keyed by side. So an eliminated
   attacker's men land in set 1 (`g_AttackerCasualties`), set 2 (its side pair),
   and set 3 (its side elimination tally) at once. **The same set 3 globals
   also receive a defender's SURRENDERED strength** (Stage 6 Task 3 —
   `combat_DefenderSurrenderCheck`, see below): surrender is bookkept as a
   form of elimination, not a fourth counter. No report row reads it.
4. **Per-side desertion tally.** Confederate `_DAT_005e066c`, Union
   `_DAT_005e0670`. Written only by `combat_DefenderDesertionCheck` (CR 0x23,
   dead on the live path, below), keyed by side, the whole deserting unit's
   remaining strength. No report row reads it.

The casualty report's Men Deserted and Men Surrendered rows read `0x7d0f90` and
`0x7d0f98` (`004306e0`), not sets 3 and 4. Their live writers are `00498be0`'s
trapped branch (Surrendered from an adjacent attack hex, `498d4b`; Deserted
otherwise, `498dbd`) and `00497760`'s no-path removal (Deserted, `497c03`); the
port keeps them in `LossTotals::surrendered` and `LossTotals::deserted` (Stage 51,
#227; state.md report table).

So: set 1 = this-attack role totals (rowed), set 2 = per-side battle report
totals (killed/wounded, ANSWERED), set 3 = per-side "units wiped out" subset
of set 2 that also catches surrendered units, set 4 = per-side desertion
tally. Only set 1 is a per-combat counter; sets 2-4 are cumulative per-side.
Sets 3 and 4 feed no report row.

## Surrender & desertion — one shared trigger, ANSWERED (Stage 6 Task 3)

> DEAD on the live path — CR 0xa/0x23 never dispatched; the live
> replacement is `combat_DrlResolveRetreatOrDestroy` (`00498be0`), see the
> "Live combat formula family" (Stage 6 Task 9b) follow-up section instead.

`combat_DefenderSurrenderCheck` (CR 0xa, `00426b40`) and
`combat_DefenderDesertionCheck` (CR 0x23, `00426a10`) call the **identical**
condition function, `FUN_004c9b70` — its own enter-trace debug string names
it **`f_surrender_check`**. Renamed `combat_SurrenderCheck` in
`functions.d/combat.tsv`. Trigger (all three must hold):

```
orgOffset = max(0, 17 - organization)
hltOffset = max(0, 17 - health)
(leaderLoyalty + morale) <= (orgOffset + hltOffset + 110)      // low loyalty/morale + stat damage
AND numUs > 0                                                    // numUs/numThem via FUN_004c7d40, a nearby-unit count per hex
AND trunc(numThem / numUs) > 2                                   // integer division; effectively 3:1+ outnumbered
```

**The surrender/desertion distinction is purely presentational, not a
different trigger**: the SAME condition fires both; which label/accumulator
applies depends entirely on WHICH CR step invoked it (CR 0xa mid-pipeline
= "surrender", feeding the set-3 elimination tally + a distinct modal
string `DAT_005e0b34`; CR 0x23 near the pipeline's tail = "desertion",
feeding the NEW set-4 tally + modal string `DAT_005e0b30`). Both remove the
unit from the battle (`FUN_00427220`) and update history stats (CR 0x18/
0x19) identically otherwise.

## Retreat, morale, flee, leader-death, leader-replacement (Stage 6 Task 3)

**Morale check dispatch** — `combat_CheckMoraleForRetreatOrFlee`
(`00425f80`) calls `FUN_00423120`, itself a thin dispatcher to one of three
FORMULA.C morale functions (`FUN_004c7e40`/`FUN_004c81a0`/`FUN_004c8010`,
chosen by the `param_3`/`param_4` role flags) that returns a tri-state result
into `DAT_004ee828`: **0 = no morale event**, **1 = must retreat**, **2 = a
distinct "critical" state** reached either via a failed retreat lookup
(`combat_GetRetreatHex` returning `-3`, "no legal retreat hex" — i.e. state
2 in this function is a UNIT-TRAPPED/TO-BE-DESTROYED outcome, not
"voluntary flee") or via the function's own second branch. Both non-zero
states set `g_CombatAborted = 1` (short-circuits the remaining CR steps for
this attack).

**Interiors ANSWERED (Stage 6 Task 9, was "not bit-traced this pass" —
resolved reading the plain decompiled C, no raw disasm needed).** All three
share one core, `FUN_004c88c0` (own debug string `can_attack_calc` — a
misleading label reused from elsewhere, not renamed since Task 18.5's own
naming pass didn't reach it; DRL twin `FUN_00469af0`/`DRL_can_attack_calc`,
constants CONFIRMED identical via raw PE bytes this task):

```
if unit.unitClass == 2 (Engineer, NOT artillery -- quality-review fix,
                          see the class-number legend near this file's top):
    val = (leaderInfl + morale*3) * 0.25        // _DAT_004ea758 / DRL 004ea238
else:
    heightChg = terrHeight(hexTo) - terrHeight(hexFrom)   // 0 if hexFrom==-1
    sign = heightChg < 0 ? -1 : 1
    termodMoraleBoost = per-hex .TMD "Morale" boost, 0 if none applies
    val = (leaderLoyalty + morale*3) * 0.25 - (heightChg*heightChg*sign) - termodMoraleBoost
val = val * 0.02                                  // g_FormulaCoverScale, reused a 3rd time
```

then each of the three callers compares `val` against its OWN threshold
(sequential `if`s, not `else if` — `val == threshold` exactly falls through
to state 2):

| caller | debug string | threshold | DRL twin (constants confirmed) |
|---|---|---|---|
| `FUN_004c7e40` | `f_attacker_normal_morale_check` | `kBodyScaleDefend` (1.2, reused) | not located this pass |
| `FUN_004c81a0` | `f_morale_level_defend` | `kBodyScaleAttack` (1.1, reused) | `FUN_00469950` |
| `FUN_004c8010` | `f_defender_stand_fast_check` | `_DAT_004ea738` (1.15, NEW constant) | `FUN_004697b0` (structural match confirmed; own DAT_ address not extracted this pass) |

`state = 0` if `val>threshold`; `state = 1` if `1.0<val<threshold`; else
`state = 2`. Formerly ported as `rules/formula.h`'s `moraleCheckValue`/
`moraleOutcome` (Task 9; dead on the live path, removed in PR #30, tag
`s6-formula-cr-pipeline-port`). Two residual open items, explicitly NOT invented: (a) no `.TMD`
gamedata parser exists yet, so `termodMoraleBoost` is a caller-supplied
scalar (0 by default) rather than internally resolved; (b) no per-hex
terrain-HEIGHT source exists in `gamedata/` yet (`DAT_005e176b`'s own byte
grid, Combat.c-side — the DRL twin reads an equivalent `unk_0x30+8` field on
`g_MapHexGrid`, also not yet exposed), so `heightChg` is likewise
caller-supplied.

- **State 1 (retreat):** shows "Sir, the defender's men have given up
  their ground." (gameplay.md's exact retreat-notice modal, now pinned to
  this exact branch) via `FUN_00483e50`; re-queries
  `combat_GetRetreatHex`; on success (`>=0` and hex changed) applies
  `combat_UnitRetreatOrg`/`combat_UnitRetreatHealth` stat penalties and
  physically moves the unit (`FUN_0042b770`); on `-3` (now trapped) falls
  into the destroy-in-place path (below); on `-1`/`-2` (no-retreat variants)
  shows a distinct rejection modal and aborts without moving the unit.
- **State 2 / trapped / destroyed-in-place:** health-band-gated (see leader
  section below re: `combat_CheckForAndReplaceLeader`'s OWN independent
  health bands — this is a different "2" from that function's return
  value, same numeric coincidence, do not conflate) — shows a modal, marks
  the unit's flags bit `0x100` ("processed"), zeroes supply, finds a
  reinforcement-area fallback slot, and removes the unit from the board via
  the same retreat-resolution helper as a normal destroy.

**Stage 44 resolution (#45; `re/export/stage44-evidence/pins-rout-target.md` headline 1,
`pins-rout-body.md`).** The persistent driver is roster `+0xe4` (flee mode: 0 none, 1 toward the HQ
partner, 2 toward a supply hex) and `+0xe8` (the mode-2 target), `.UDT` f30/f34, plus the half-start
sweep `00497f60`, which runs `00497760` for every routed unit that fails its rally. Each run flees
2/3 of full MP (0.6667) toward the target; a unit already at its target is removed with "A brigade
done run back to their farms" (string 255). Ported in `rules/rout_flight.cpp`. The dead end below
is history.

**FLEE mode — BOUNDED DEAD END this pass (persistent multi-turn state not
located).** gameplay.md §13 describes a unit that, once triggered,
autonomously walks toward the map boundary over MULTIPLE turns and then
permanently exits with "A brigade done run back to their farms, General.
We'll not see them again for this battle." The exact combat-time TRIGGER
(a morale threshold distinct from ordinary retreat) and the PERSISTENT
per-turn autonomous-pathing driver were searched for but not conclusively
found this pass: checked `combat_CheckMoraleForRetreatOrFlee`'s full
control flow (above — its own states are immediate-resolution retreat/
destroy, not a flag that survives to a later turn), `FUN_00423120`'s three
morale-formula callees (interiors unread), and `FUN_0042bd10`'s return-code
branch (`local_4==2` selects a different retreat-org/health path but isn't
obviously a "start fleeing" flag). Given `state_ExecuteMoveOrder`
(`0045c1e0`, orders.md §3) is explicitly shared by "ordinary moves, flee-mode
autonomous pathing, and attack-approach movement" per its own assert
string, the flee DRIVER is almost certainly a turn-half-scoped mover in
PLAY06.C/state.md's lane, not Combat.c — bounded item for whoever
implements Task 7's turn machinery or takes a fresh RE pass at
`state_StartSideHalf`/`state_EndSideHalf`'s full body. The flee-START
modal wording also stays unpinned (only the EXIT modal was captured live).

**Leader-death chance** (`combat_LeaderDeathCheck` `00423af0`) — exact
arithmetic:
```
baseFactor = 0.5                    // DAT_005f3df8 == 0 (normal combat context)
           = 1.0                    // DAT_005f3df8 == 1 (_DAT_004ea090)
           = 0.75                   // DAT_005f3df8 == other (_DAT_004ea0a8)
chanceWounded = baseFactor * pct_casualties * 100.0     // _DAT_004ea0b0; pct_casualties is the CALLER's own casualty fraction, passed in
roll = round(rng_RandGame() * 100 / 32768)                // 0..99
[class-3 exception: class==3 units require roll>=95 to even be eligible for this check on one specific role branch; not fully characterized. Quality-review fix: class 3 is Specialist per UNITTYPE.TXT's own class column (iso/CWG2DATA/SPREAD/UNITTYPE.TXT), NOT cavalry (cavalry is class 5) -- see the class-number legend near this file's own top]
if roll < trunc(chanceWounded):
    leaderHealth(+0x3c on g_CombatLeaderTable) -= round(rng_RandGame() * 130 / 32768)   // 0..129, can floor-clamp a healthy leader straight to a mortal band
    floor leaderHealth at 0
```
So the wound chance scales directly with THIS ATTACK's casualty percentage
(a heavier casualty exchange is proportionally more likely to also wound
the leader) — matching combat.md's original hypothesis, now exact.

**Leader replacement — ANSWERED (Stage 6 Task 3).** Unconditionally called
after the wound roll: `FUN_00423ee0`, own debug string
**`check_for_and_replace_leader`** — renamed `combat_CheckForAndReplaceLeader`.
Three health bands on the POST-wound leader health byte:
- **`<=0` (dead)** or **`1-40` (badly wounded)**: forced replacement,
  increments a per-side leader-casualty tally (`_DAT_005f416c`
  Confederate/`_DAT_005f4174` Union — NEW, un-rowed before this pass) and
  shows a modal (side-dependent wording/sound).
- **`41-60` ("mortally wounded")**: shows a CONFIRM modal (`FUN_00483e50`
  mode `0x67`) — this is gameplay.md's exact captured text, "The defending
  general received mortal wound, and has been replaced by his
  second-in-command." — the outcome string for the player choosing to
  replace (return code `6`); declining leaves the leader in place
  (`local_c=1`, a "pending" outcome the caller doesn't otherwise act on
  this pass).
- **`61-100`**: no effect, no notice.

**Superseded (Stage 15).** This section first read the Combat.c helpers
`FUN_00423ee0` (`check_for_and_replace_leader`) and `FUN_00424370`
(`select_a_replacement_leader`: second-in-command field, rank+branch scan,
looser scan, mint), and the port's first chain (Pass-4 "Tier A/B/C":
per-unit pool copy `leaderPoolIdx`, a same-side scan, a mint copying the
outgoing triad, a computed `assigned` flag and a side derived from
referencing units) was modelled on `00424370`. The live wrappers run a
different chain: `00462a60` → `00462b80` (wound roll) → `00462cf0` (bands,
`+0x90`/`+0x94`) → `00462e60` (six tiers, apply, mint), pinned from the bytes
in "Stage 15 T1 pins" Q9/Q10 below. Stage 15 ports that chain in
`rules/leader_replacement.cpp` and removes `leaderPoolIdx` and `assigned`;
the bands are 1-40 / 0 forced, 41-60 asked (`0x67`, the leader's owner; #48
below Q9), 61-99 no effect (leader health never exceeds 99, `.LDR` f10). See
"Stage 15 close-out (T10)" at the end of this file.

### Leader-modal band→string mapping — superseded (#48)
The bodies are pinned from `00462cf0`'s bytes in "Stage 15 T1 pins" Q9 (the #48 paragraph): 0 →
14 / 15, 1-40 → 17 / 16, 41-60 → the `0x67` question 18 / 19, chosen by the struck unit's side
against `g_CurrentPlayer`. The earlier reading here (41-60 → 14, inferred from wording) was wrong.

### Leaders Killed in the after-combat report (#472)

`00495ea0` clears 17 dwords starting at `6026a0` on CR 1 setup
(`496142..496166`), including both kill counters. On health zero (`462c87..462c8c`)
`00462b80` compares the struck unit's side to the current player
(`462c8e`). It increments `6026d4` for that player (`462c96`) or
`6026d8` for the other (`462c9e`), alongside the battle kill total for
the same side. The replacement decision follows at `462ccc`. A wounded
leader replaced with health remaining only contributes to the wound
counters (#481).

`0048fb20` tests the sum (`48fdea..48fdf6`) and prints the counts in
the Attacker (`48ff53`) and Defender (`4900df`) columns. Friendly fire
therefore counts against the attacking player too. The port takes the
change in each side's battle kill total over this exchange.

### Result-modal OK button position (Pass-4 modal-chrome backlog)
The port centers the OK button along the modal's bottom edge; oracle 33 seats it
bottom-RIGHT (gold button). Cosmetic; not adjusted this pass.

## Fire estimate — the panel "ammo"/FP number, decoded (Stage 6 Task 3)

Per orders.md §6's own citation, `combat_FireEstimateForOwnUnit`
(`00465b50`) is the SELF (own unit) estimate and
`combat_FireEstimateForEnemyUnit` (`00465df0`) the ENEMY estimate — this
note adopts that existing pin rather than re-deriving roles from parameter
shape (the two functions are near-mirror images, differing in which unit
index is the "queried" one and which is the fixed reference —
`g_DefendingUnitNum` `005f4d60` for the self variant, `DAT_005e1730` the
globally-selected unit for the enemy variant — a sensible "compare me
against the current target"/"compare this target against my selection"
symmetry).

**The `+0x9c` gate — ANSWERED, then FULLY PINNED (Stage 6 Task 4.6
dyntrace, 2026-07-11).** Both functions' FIRST action is `if
(unit_record + 0x9c == 0) return 0`. This is the SAME base offset orders.md
already pins as the start of an embedded sub-record whose further fields
are MP (`+0x9c+4` = `+0xa0`, udt.md col 15) and formation
(`+0x9c+0x14` = `+0xb0`). The dword AT `+0x9c` itself was read as an "is
this unit actually on-board/order-tracked" validity check with untraced
bit-level semantics — **this pass names it exactly**: a live dump shows
`+0x9c` is a genuine small-integer **supply count** (values in the 6-14
range across the BULL1 corpus, the same range as WEAPON.TXT's "Full
Supply" column), that decreases by 1 on an attacking unit (matching CR
0xd, `CR_UPDATE_SUPPLY_REDUCTION`, exactly) and increases via the
end-turn bulk resupply pass (below). So the gate is not a generic
validity check — it's the SAME "Out of supply" test combat.md's
FORMULA.C section documents for the on-board struct's `+0x68`
(`combat_FirePowerAttackCalc`'s supply gate), just named on its roster
counterpart. See combat.md's "Dyntrace 2026-07-11" section for the full
roster field map and the corpus-wide verification.

**Structure** (both functions share this shape):
1. `+0x9c` gate (above).
2. A per-unit base term (`FUN_00466190`) — not traced, becomes the initial
   factor.
3. A 6-hex "support/stacking" scan around the OTHER reference unit's
   position, comparing against `g_MapHexGrid`'s org-marker cell
   (`00636340`) — sets an "isolated" flag when NO match is found across 6
   candidate hexes.
4. A weapon-range branch: compares a hex-distance-ish quantity
   (`FUN_00434080(hexFrom,hexTo)`) against the weapon's min/max range
   columns (`g_WeaponTable`-adjacent, `+0x5c`/`+0x68`-derived); calls
   `FUN_00466350` (an ammo/accuracy-by-range-band lookup — very plausibly
   `WEAPON.TXT`'s 16-column ranged-artillery accuracy table, spread.md) with
   either the live hex pair or `0x1869f` (100000, a "no range limit"
   sentinel) depending on the branch.
5. **Unconditionally IF the "isolated" flag from step 3 was set** (self
   variant) or **always when the weapon-range branch didn't already cover
   it** (enemy variant): calls `combat_FireEstimateElevationFactor`
   (`004664c0`) — the elevation-factor term, see below.
6. Multiplies the base/support/range/elevation terms together, scales by a
   mount-state-dependent multiplier (`_DAT_004ea340`/`348`, gated on
   `unittype[+0x2c]==5 && +0xb0==1` — cavalry mounted, matching the
   formation system), applies a supply-tier gate (`DAT_004ec18c==3`), and
   clamps the result to `[0, 99]`.

**CLOSED (Stage 6 Task 11, engine/src/rules/fire_estimate.cpp).** The port
read both decompiled bodies directly (`re/export/decomp/00465b50_
combat_FireEstimateForOwnUnit.c`/`00465df0_combat_FireEstimateForEnemyUnit.c`)
rather than re-deriving from this section's own shape-level prose, settling
what was open above:
- Step 2's base term (`FUN_00466190`) is the SAME address `combat.cpp`'s
  `firePowerCore` already calls for its own term1 — `(stat8 + 210.0) *
  0.01`, raw-PE-verified there. NOT a different, untraced function.
  **SUPERSEDED (Stage 16 T2c):** the term reads stat9 at difficulty 0 (`4661ae`) and
  (u6 + stat10 + stat11 + stat9)·0.01 otherwise — see "Stage 16 T2c" below.
- Step 4's `FUN_00466350` is likewise the SAME address as `firePowerCore`'s
  own term3. STALE as of Stage 7 Wave 6 Task B: `firePowerCore`'s own term3
  now ports the per-distance accuracy array (`rangedWeaponPowerTerm`,
  combat.cpp) — see this file's own "RESOLVED (Stage 7 Wave 6 Task B)" note
  a few hundred lines below. `fire_estimate.cpp`'s two wrappers still keep
  the flat "Power" column reading — they have no live target/distance to
  index the array by at all, a genuinely different (and still bounded)
  simplification, not the same open item anymore.
- The panel estimates omit step 3's adjacency scan and step 5's elevation gate.
  They have no target hex or map and retain a factor of 1.0. The combat
  formulas have both hexes and read the map (#68).
- Step 6's supply-tier gate constant is `_DAT_004ea2b0 = 5.0`
  (raw-PE-verified this task, sanity-checked against three already-known
  constants). `DAT_004ec18c` itself has no named `rules/` source (the SAME
  open item `combat.cpp`'s `attackSeverity` "local10" already carries) —
  defaulted OFF for the same reason.
- **NOT the SAME composition as `combat_DrlAttackFirePowerTotal`
  (`FUN_004654d0`, `attackFirePowerTotal`/`firePowerDeterministic`)** —
  a callgraph check (`re/export/callgraph.txt`) proves neither wrapper
  calls `004654d0`; they share sub-term FUNCTIONS with it (00466190,
  00466350, the elevation factor, `organizationStrength`, the SAME mounted/
  long-range strength scale-ups) but the fire-estimate composition omits
  the cover term (`FUN_00466220`, absent from both wrappers' own
  callgraphs — confirmed, not merely unread) and `firePowerDeterministic`'s
  own `rngTerm`/param_4-gated post-multipliers/cavalry-in-the-open cover
  adjustment entirely, while adding its own final `_DAT_004ea200` percent
  scale and the `_DAT_004ea2b0` supply-tier gate that `firePowerDeterministic`
  doesn't have.
- Corpus calibration (BULL1 turn-1, `fire_estimate_test.cpp`): Evans'
  Brigade (1006) matches the oracle's own FP 6 EXACTLY; Porter's Brigade
  (2009) is one off (41 vs oracle 40) — **SUPERSEDED (Stage 16 T2c):** with term1
  from stat9 Porter reads 43 at the loaded stat9 90 and 40 at a refreshed stat9
  (any of 69..75; the port's 00467860 gives 74), see "Stage 16 T2c"; Beauregard/Potomac Army (1003, HQ)
  reads 0 — NOT via the `+0x9c` supply gate (his own supply is 6, nonzero)
  but from a low weapon Power value (12) driving the product under the
  final `*0.01` scale's rounding threshold — correcting the earlier
  "leaders/HQ always 0 because supply==0" framing for this specific unit
  (the supply gate is still real and separately exercised by a synthetic
  test).
- gameplay.md Sec.8's "distance irrelevant" observation is explained
  cleanly (elevation factor is a fixed no-op here, so distance never enters
  the formula at all); the "dug-in: FP gained 1" and "formation change: FP
  dropped by 1" (non-cavalry) observations are NOT explained by either
  wrapper's own pinned arithmetic (no cover/dugIn term exists in either
  callgraph at all) — flagged to the Task 15 fidelity backlog below, not
  force-fit; the calibration session's own unit may have been cavalry
  (where this port DOES show a formation effect, the mounted/dismounted
  0.8 strength scale) rather than infantry.

**Live firepower elevation, term 4 (#68).** Both `004654d0` (`4655c4..4655da`)
and `00465830` (`4658e2..4658f8`) pass the shooter, its current hex and
its opponent's current hex to `004664c0`. The two reads at `466508` and
`46652c` use `00636378` (MHX field 6, hex record +0x38). Set d to **shooter
minus target** elevation. The shooter's weapon Range at +0x8c selects
d for Range > 1 and abs(d) × d otherwise (`466555..466568`). The factor
is 1.0 plus that signed value times 0.1 (`46656f..46657c`, constants
`004ea208` and `004ea1c8`). For a two-level rise this gives 0.6 at Range 1
and 0.8 at Range 2. The port shares the delta calculation with `00464f70`,
whose two hexes are passed in reverse order and whose mode 7 bypass
applies only to the attack number. Both deterministic predictions and
rolled shots use the factor. The panel estimates remain separate.

**Reconciliation with gameplay.md §8's "enemy distance is irrelevant"
observation — VERDICT: the factor is real but was likely never EVALUATED
against a changing distance in that session, not fictional.** Two
mutually-consistent, instruction-verified reasons: (a)
`combat_FireEstimateElevationFactor` computes an ELEVATION delta between
two hexes, not a hex-distance/range —
if the observed unit and its reference hex stayed on comparable elevation
terrain as it moved closer to the enemy (plausible on Bull Run's relatively
flat approach ground), the factor would legitimately stay at `1.0`
regardless of how close the unit got; (b) the call is CONDITIONAL (step 5
above) — gated on the 6-hex "isolated" scan (self variant) or the weapon-
range branch's fallthrough (enemy variant), so a supported unit (2+
friendlies nearby, matching a typical front-line stack) may skip the call
entirely on the self-estimate path. Either explains the observation without
contradicting the code. Task 11's calibration tests should exercise an
ISOLATED unit on sloped terrain specifically to distinguish these two
explanations if exactness matters.

## Combat-result modal — quantity mapping (Stage 6 Task 3)

**The exact modal-BUILDER function was NOT located this pass (bounded dead
end)** — Ghidra's xref search for the four row-label strings
("Firepower"/"Casualties"/"Morale/VPs"/"Supply", `00818ed4`-`00818f14`) and
"Leaders Killed" (`0081c4e8`) attributes them all to `0041a570`, the SAME
stale sequential-remap-table false-attribution artifact orders.md already
documented for the reinforcement-arrival strings (a 500+-call legacy
resource-id migration function, provably not a real caller per that note's
own disassembly check) — a raw-instruction reference search (this pass,
`getReferencesTo` via a scratch Ghidra script) reproduces the same false
result, confirming it's the identical noise pattern rather than a new
finding. Whoever implements Task 10's presentation layer should search by
a different method (e.g. grep the `drlcmbt.c`/PC_*.c region for a function
building four sequential delta rows, or trace forward from the
`combat_DoTheCombat` return site).

**The SEMANTIC mapping is nonetheless well-evidenced from the CR_* pipeline
already fully traced above**, without needing the exact builder address:

| row | confidence | source |
|---|---|---|
| "Firepower" | **HYPOTHESIS — NOT instruction-confirmed** | Best-evidenced guess is a before/after diff of the unit's own fire-estimate number (`combat_FireEstimateForOwnUnit`/`ForEnemyUnit`, below) across the attack — consistent with the small deltas observed live (−1/0, 0/−7) vs. the much larger raw firepower values used internally. Flag as an explicit hypothesis in Task 10's implementation comment, not a settled data source. |
| "Casualties" | CONFIRMED | `g_AttackerCasualties`/`g_DefenderCasualties` (set 1) — directly the killed+wounded+1 this attack added (CR 7/0xc are fully traced above). |
| "Morale/VPs" | Historical lead | CR 0x1a/0x1b add weighted morale changes to `005f4e74`/`78`. The live wrappers skip these cases. See the Task 10 correction below and state.md on VictoryWeightP1 (#173). |
| "Supply" | CONFIRMED (corrected Stage 43) | `[0x6026cc]` (Attacker column) / `[0x6026d0]` (Defender column), the supply captured this attack by capturer role (`0048fb20`, bytes `48fec5`/`49004b`). CR 1 zeroes both every attack (`496142..496166`); `00494750`'s supply arm adds to the cell its `counter` argument picks. The dumps show 0/0 for a1..a4 and 552/0 for a5 (`re/export/stage43-evidence/pins-supply.md` §3.2, §4). The earlier reading here, CR 0xd's `unit.supply -= 1`, is the attacker's ammo cost, which the row does not show. |
| "Leaders Killed" | CONFIRMED | Per-side deaths at health zero, as pinned above (#472). |

## Rear-attack question (Stage 6 Task 3, trigger ANSWERED in the fix round)

> DEAD on the live path — CR 3/`combat_AnswerRearAttackQuestion` is a
> confirmed no-op on every live wrapper (`FUN_00495a90`); the live
> rear-attack determination is `combat_DrlCheckRearAttack` (`00463840`),
> see the "Live combat formula family" (Stage 6 Task 9b) section instead.

`combat_AnswerRearAttackQuestion` (CR 3, `00425340`) calls
`combat_AreWeAttackingFromTheRear` (`00422d00`, RENAMED — own enter/exit-trace
debug string "are_we_attacking_from_the_rear (1) rv=%d" `004ef294`,
correctly self-attributed, not the `0041a570` noise pattern) and stores the
result in `DAT_004ee810` — consumed by `combat_TakeEffectOfBeingShot`
(`FUN_00427900`, "a_rear_attack") as a boolean gate.

**Trigger — a pincer/flanking mechanic, not a single-attack geometric
test.** Every on-board unit carries a 6-slot "attacked-from directions" log
(`g_UnitBattleData+0x70`, one byte per hex-direction 1-6, already used
elsewhere for the offense/defense-this-turn counters). Each attack computes
its hex direction (1..6) and that direction's OPPOSITE (`(dir+3)%6`,
wrapped to 6 for a 0 result); for every defender in the target hex, if the
OPPOSITE direction is already logged (this unit was attacked from the far
side at some earlier point in the battle), the CURRENT attack answers
"yes, this is a rear attack." Otherwise the current direction is recorded
into the log's first empty slot (skipped when the attacker is class
`unitClass==2` — Engineer, NOT artillery [quality-review fix, see the
class-number legend near this file's top; artillery is class 7] — such
attacks don't count toward a unit's facing history) and the answer is "no." **In short: land two attacks on opposite
sides of the same stack within one battle, and the second one triggers the
rear-attack bonus/question.** Modal wording still not observed live and not
chased from strings.txt this pass — bounded, left for whoever needs the
exact question/rejection text (RE-prep C, or gameplay.md's own capture if a
future session lands one).

## Combat animations & attack sound — PINNED, cross-referenced (Stage 6 Task 3)

> **Attack-sound bullet SUPERSEDED (Stage 7 Task 5, av.md's SOUNDFX.TXT
> semantics section).** `audio_PlayCombatVoice` is DEAD in the shipped
> build, twice over: its computed ids (`0x41c`-`0x41f` = 1052-1055) all
> exceed `g_SoundDescRowCount` (111), so `audio_StartSample`'s own bounds
> guard (raw-disasm-verified) silently rejects every call it makes; and its
> only caller, `combat_DoTheCombat`/Combat.c `00421200`, is itself the dead
> Combat.c engine per this file's own Dyntrace 2026-07-11 verdict below —
> never reached by a real battle. The LIVE attack sound is
> `audio_PlayUnitSfx(g_AttackingUnitNum, 3, 1)` (SOUNDFX.TXT Action 3,
> Attack), called directly from the four live `do_the_combat` wrappers
> (`0048aba0`/`0048c510`/`0048dee0` confirmed; `0048e740` does not call it —
> asymmetry noted, not yet explained) at the same point in the sequence this
> bullet originally described — right before the CR/animation sequence, and
> before `video_QueueCombatClip`. See av.md for the full per-Action-code
> caller census (every SOUNDFX.TXT action 0-7 has a confirmed live
> `audio_PlayUnitSfx` call site somewhere in the exe) and the raw-byte
> bounds-check citation. The animation-source bullet below is unaffected.

**Not a dead end** — both halves of gameplay.md §2's presentation sequence
were already fully pinned by prior stages; this pass's job is to confirm
and cross-link, not re-derive. [av.md](av.md) owns the addresses and
mechanism detail; the two facts that matter for Task 10:

- **Animation source = pre-rendered Smacker (`.SMK`) video clips**, not
  sprite-sheet composited art (closes the plan's "sprite sheets? .SMK?
  runtime-composed?" question decisively in favor of `.SMK`). Queued per
  unit-type × hex-terrain by `video_QueueCombatClip` from the four
  `do_the_combat` display wrappers, played via `video_PlayQueuedClips` —
  see av.md's Video section for the full call chain and clip-table source
  (`video_LoadClipTable`, backed by `VIDEO.TXT`, spread.md).
- **Attack sound selection — SUPERSEDED, see banner above.** ~~`audio_PlayCombatVoice`, unit-class-keyed,
  called from `combat_DoTheCombat` right before the animation/CR sequence —
  matches gameplay.md's "a SOUND plays first, unit-type-flavored" (av.md's
  Audio section, `Unit voice acknowledgments` paragraph).~~ Live mechanism is
  `audio_PlayUnitSfx(unit, 3, 1)` from the four live wrappers — same timing
  (sound before animation/CR sequence), different function.

Given both the art source and the sound-selection mechanism are pinned,
**Stage 6 Task 10 does NOT need to fall back to instant-resolution-only**
per the plan's contingency — a small implementation task (queue + play the
same `.SMK` clips via the port's own video path, or a documented deferred-
art substitute if SMK playback isn't ported this stage) can be scoped
instead.

**SCOPE DECISION — DEFERRED TO STAGE 7 (owner, 2026-07-15).** Combat clip
playback + combat sounds + unit-action SFX are the OPENING PRESENTATION TASK
of Stage 7, not Stage 6. Everything needed is already pinned, so this is an
implementation task, not an RE one: the `VIDEO.TXT` clip-selection table
(spread.md / `video_LoadClipTable`), all 141 `.SMK` clips, and a reusable
`playSmk` path exist; `audio_PlayCombatVoice`'s unit-class-keyed selection is
decoded above. The one plumbing gap to close THEN (not now): `AttackResult`
must carry attacker/defender unit types + terrain + the animation variant so
the clip/voice can be selected — none of which the current instant-resolution
combat surfaces. Until Stage 7, Stage 6 presents combat as the modal sequence
only (retreat notice → leader-replacement modal → aligned result table), which
is the full TEXTUAL presentation gameplay.md §2 pins; the animation/sound layer
is the deferred visual half. This supersedes the earlier "scope call pending
for the coordinator" note — the call is made.

## For the ai lane (Task 15)

The AI attacks through the **same** `combat_CanWeAttackThisHex` /
`combat_DoTheCombat` path the human uses (ai decides target + issues the order;
combat resolves it). `g_AttackingUnitNum`/`g_HexBeingAttacked` are the handoff
globals. AI fire-power *estimation* likely calls the FORMULA.C `f_fire_power_*`
functions directly to score candidate attacks — worth grepping ai modules for
callers of `004c6240`/`004c65a0`.

**SUPERSEDED for the live engine** by the Dyntrace 2026-07-11 verdict above —
`combat_CanWeAttackThisHex`/`combat_DoTheCombat` are the dead Combat.c path.
The live legality check is `combat_DrlCanWeAttack` (`00491260`) and the live
resolution entry is `input_ApplyAttackCommand`'s wrapper dispatch, both cited
in the Dyntrace section. Not re-chased for the AI lane specifically this pass.

## Stage 6 Task 10 dig (2026-07-11) — the do_the_combat WRAPPERS bypass most of
## `combat_DrlDoCombatRule`'s own switch; the CR_* pipeline table above does
## NOT describe the live casualty/firepower/retreat resolution path

**Read this before porting `rules/combat.cpp` as "one method per CR_* step."**
Task 10's own brief asked for two DRL-side verifications before hard-coding
the CR sequencing table: (a) check the per-`g_CombatType`-family step order
against `combat_DrlDoCombatRule`'s (`00492130`) own branch structure, (b) find
the DRL twin of the rear-attack mechanism. Both were done this pass, straight
off a fresh `re/export/decomp/` pull (no Wine session needed — pure static
read). (b) resolved cleanly (below). (a) surfaced something much bigger.

### (b) Rear-attack — DRL twin found, and it is NOT `combat_DrlDoCombatRule` case 3

CR 3 (`CR_ANSWER_REAR_ATTACK_QUESTION`)'s DRL handler is `FUN_00495a90`
(own debug string `DRL_combat_rule_rear_attack_question`) — read directly:
it is a **no-op**, logging only its own entry/exit trace strings. It never
calls anything resembling `combat_AreWeAttackingFromTheRear` and never
touches `DAT_004ee810` (the flag `combat_TakeEffectOfBeingShot`'s Combat.c
casualty formula and the DRL firepower-defend twin `FUN_00468eb0` both read
via the shared getter `FUN_00427900`, own debug string `a_rear_attack`).

The REAL rear-attack determination in the live engine happens **before any
CR_* step runs**, called directly by the `do_the_combat` wrapper: **`FUN_00463840`**
(params: defending unit, attack-from hex, hex-being-attacked, a constant `1`,
attacking unit). It:

1. Computes the attack's hex direction `d` (`FUN_00434230(hexBeingAttacked,
   attackFromHex)`) and looks up its opposite via an inline `{3,4,5,0,1,2}`
   table (the same `(d+3)%6` idiom `combat_AreWeAttackingFromTheRear`
   documents on the dead engine).
2. Reads `g_UnitDataTable[defender].unk_0x9c[opposite(d) + 8]` — i.e. roster
   offset **`+0xa4`, one byte per hex-direction 0-5 (`+0xa4..+0xa9`)** — the
   DRL-side twin of the on-board `g_UnitBattleData+0x70` 6-slot
   attacked-from-directions log. **This is a new, more precise pin than the
   Dyntrace 2026-07-11 section's OPEN `+0xa8`/`+0xd4`/`+0xd8` candidates**
   (`+0xa8` sits one byte inside this 6-byte span, hence the near-miss).
   Nonzero → returns `1` ("rear attack").
3. Regardless of (2)'s result, when the attacker's weapon range-class column
   (`g_WeaponTable[...][+0x8c]`) is `<2` (short-range/melee-flavored) and the
   defender's hex is occupied, marks `unk_0x9c[d + 8] = 1` (the CURRENT
   direction, not the opposite) on **every unit stacked in the defender's
   hex** — the log-write half of the mechanic. Long-range attacks never log
   a facing direction, mirroring the dead engine's "skipped for artillery"
   rule but gated on a weapon column instead of unit class here.
4. A third path (not chased further — out of scope for rear-attack
   specifically): if (2) was `0`, a class-and-state check (defender's
   `unk_0x9c+0x14`==0 formation AND `unk_0x9c+0x10`==0 AND unit class in
   `{1,2,7,8,9,10}`) returns `2`. `FUN_0048aba0` (below) routes BOTH
   non-zero returns to the same alternate path, so `2` also forces the
   "rear attack" cover treatment — plausible reading (not confirmed): a
   second, non-facing-based condition for stripping prepared cover
   (unformed/undecided defenders of certain classes caught in the open).
   `unk_0x9c+0x10` (`+0xac`) recurs elsewhere in the wrapper bodies as a
   small per-unit outcome code (2, 5, ...) set after morale/retreat
   resolution — **CONFIRMED, Stage 6 Task 9b follow-up pass below**: `0`/
   `1`/`2` from `combat_DrlRoutCheck`/`combat_DrlRetreatCheck` (steady/
   retreat/rout), escalated to `5` by `combat_DrlResolveRetreatOrDestroy`
   when no legal retreat hex exists (destroyed/surrendered). NOT the same
   field as the Dyntrace's OPEN `+0xd8` note — that one stays open, this is
   a genuinely different offset (`+0xac` vs `+0xd8`) with its own confirmed
   identity now.

   > **Superseded by Stage 16 T1 pins (2026-11-20), Q2:** return 2 is pinned (`4639b1`,
   > `4639c1`, `4639ca..4639e6`) and is the **surprise attack** (order-time notice string 21,
   > or 48 in the melee ladder when that occupant's Range > 1); it runs the whole `0048c510`
   > resolution (volley order, predictor timing, supply position), not only a cover change.

`FUN_0048aba0` (a `do_the_combat` wrapper, see below) calls
`FUN_00463840(g_DefendingUnitNum, g_AttackFromHex, g_HexBeingAttacked, 1,
attackingUnit)` immediately after computing `g_DefendingUnitNum`, and — this
is the actual dispatch, not CR 3 — **if the return is nonzero, hands the
entire attack off to a fourth, previously-unflagged `do_the_combat` wrapper,
`FUN_0048c510`**, which explicitly sets `DAT_004ee810 = 1` right after its own
CR 1 (setup, which itself zeroes `DAT_004ee810` — confirmed reading
`combat_DrlSetupCombatVariables`/`00495ea0`) — forcing every downstream
cover/firepower read of that flag to see "rear attack: yes" for the whole
resolution. If `FUN_00463840` returns `0`, `FUN_0048aba0` continues its OWN
inline body instead, and `DAT_004ee810` stays `0` (never touched again on
that path) — "rear attack: no." `combat.tsv`'s existing `0048aba0`/`0048dee0`/
`0048e740` rows ("drlcmbt.c... four do_the_combat wrapper entries") only
named three of the four; `0048c510` is the fourth, own trace string
`do_the_combat` shared with the other three, own debug string confirms the
family. `combat_DrlDoCombatRule` case 3's no-op status is real but is a red
herring for where the rear-attack logic actually lives — the CR dispatcher
is bookkeeping/tracing here, not the control-flow spine the Combat.c-side
table implies.

**Consequence for Task 10**: `combat_AreWeAttackingFromTheRear`/CR 3 stays
documented for completeness (dead-engine RE value) but the port's
`rearAttack` context flag should be computed by porting `FUN_00463840`'s
logic directly (a `BattleUnit` 6-byte direction log, e.g. alongside
`fired`/`dugIn`, roster `+0xa4` citation), called by the equivalent of the
`do_the_combat` wrapper dispatch point, not by a `CR_ANSWER_REAR_ATTACK_QUESTION`
resolver method — there is no such live step to port faithfully; a
literal CR-3 method would be a faithful port of dead code.

### (a) THE BIG ONE — the `do_the_combat` wrappers do not call the CR_*-dispatched
### casualty/firepower/morale/retreat handlers AT ALL for the live path

Grepping all four wrapper bodies (`0048aba0`, `0048dee0`, `0048e740`,
`0048c510` — full text read this pass, ~700-780 lines each) for every
`combat_DrlDoCombatRule(N, ...)` call site finds **only** cases `1` (setup),
`2` (move-unit-up), `3` (rear-attack, `0048c510` only, confirmed no-op
above), `0x18` (history-stat, `0048aba0` only, once), and `0x1c`
(attacker-unit-morale-write, called several times per wrapper, once per
affected unit). **Cases 6/7/8/9/0xa/0xb/0xc/0xd/0xe/0xf/0x10-0x17/0x19-0x23
— i.e. every firepower calc, take-effect-of-being-shot, morale-check,
surrender/desertion check, and leader-death check — are never dispatched
through `combat_DrlDoCombatRule` by any of the four live entry points.**
Confirmed independently by grepping all four wrapper files for the DRL
handler function names directly (`combat_DrlTakeEffectOfBeingShot`, the four
`combat_Fp*`/DRL-firepower-twin addresses, `combat_DrlCheckMoraleForRetreat`,
`combat_DrlLeaderDeathCheck`, `combat_DrlCalculateDefenseHthcf`/
`AttackHthcfCalc`, `combat_DrlGetRetreatHex`, `combat_DrlCheckAndReplaceLeader`)
— **zero matches, in any of the four files.**

So what actually computes casualties when a player clicks attack? Read
directly (not inferred): each wrapper's post-CR-2 body calls a **different,
previously-uncharacterized function pair** per defender:

- **`FUN_00462700`** (`combat_DrlDoCombatRule`-adjacent, called with a
  shooter/target hex pair, a firepower-ish int, and role flags) — computes a
  single clamped `float10` "severity" ratio: reads `state_BuildTerrainEffects`
  Prepared/Natural cover (the SAME `+0x28`/`+0x2c` fields the firepower-defend
  DRL twin `FUN_00468eb0` reads, capped at 10), both units' UNITTYPE class and
  weapon range-class column, a `FUN_00475180`-based strength ratio (attacker
  vs defender "effective men", the same canonical-strength reader Task 11's
  own citation names), a supply-tier gate (`DAT_004ec18c==3`), and a
  class/weapon-range branch selecting one of two near-identical
  ratio-plus-bias formulas — all against a **previously-unpinned constant
  cluster in the `_DAT_004ea1c0`-`_DAT_004ea268` range**, wholly disjoint
  from the `_DAT_004ea080`/`004ea6e8`-`004ea790` cluster Task 3/9
  instruction-verified for `combat_TakeEffectOfBeingShot`/the four `Fp*`
  variants. **No `rng_RandGame()`/`00486aa0` call anywhere in this function.**
- **`FUN_00462a60`** — takes that severity ratio and applies it: `menKilled =
  round(currentStrength * severity)` (floored to 1 if severity>0 and
  strength>1), `unit.strength -= menKilled`, adds `menKilled` to
  **`g_AttackerCasualties`/`g_DefenderCasualties`** (combat.md's existing
  set-1 accumulators — same globals, confirming this IS the live mutation
  path, not a cosmetic/animation-only number), a killed/wounded split via
  TWO MORE new constants (`_DAT_004ea270`/`_DAT_004ea278`) into **a
  previously-unseen per-side array pair, `DAT_007d0f70`/`DAT_007d0f78`** —
  distinct addresses from the Dyntrace/Task-3-pinned per-side battle totals
  (`_DAT_005e1754`/`005f413c`/`005e1758`/`005f4140`) — relationship between
  the two NOT reconciled this pass (possibly set-2's real writer, possibly a
  third bookkeeping set; needs a dyntrace or further static trace) —
  **RESOLVED** two paragraphs below, "Which casualty accumulators does a
  live, reachable consumer actually read?": `DAT_007d0f70`/`78` (named
  `g_BattlePendingLossesBySide`/`WoundedBySide`) ARE the live pair,
  confirmed by `campaign_ComputeBattleOutcome`'s own read; the OLD set is
  dead-pipeline-only. No
  6-way randomized killed/wounded split roll — this split looks
  deterministic (`menKilled * constant`, no `_rand` call in this function
  either).
- **`FUN_00463df0`/`FUN_00463f20`** — a DIFFERENT, self-contained
  retreat/rout trigger, own trace strings `"rout_mod_is"`/`"retreat_mod_is"`/
  `"rout_constant_is"`/`"retreat_constant_is"`/`"attack_number_is"` (own
  debug strings, high-confidence citation). Class-keyed modifier table
  (classes 3/5/6/7/9/10 get distinct rout/retreat bias terms, plus an
  opponent-is-class-3-Specialist penalty [quality-review fix: class 3 is
  Specialist per UNITTYPE.TXT, not cavalry -- cavalry is class 5, see the
  class-number legend near this file's own top] and a short-weapon-range/
  class-4-HQ bonus), its own constant set (`_DAT_004ea2e0`/`004ea2e8`/`004ea290`,
  reusing `_DAT_004ea268`/`004ea1f0` from the severity cluster above),
  compared against `FUN_00464f70`'s own "attack number." Tri-state return
  (0/1/2) — shape-similar to Task 9's ported `moraleOutcome` (0=none,
  1=retreat-ish, 2=destroy-ish) but **NOT the same function, NOT the same
  constants, NOT `combat_DrlCheckMoraleForRetreat`/`FUN_004c88c0`'s twin**
  Task 3/9 instruction-verified. `FUN_00463df0` (the simpler of the two,
  called from the "select who broke" loop) additionally excludes UNITTYPE
  classes `0xb`/`0xc` from one of its gates and consults
  `FUN_004694d0`/`00475180` (org/strength) against `_DAT_004ea230`.

None of the four wrappers call `combat_DrlCanWeAttack`'s own defender-
selection either (`DAT_00519e30..e80`, the per-defender working-set arrays
every wrapper reads from the very top of its post-CR-2 body, are already
populated by the time each wrapper runs) — most likely populated by
`combat_DrlCanWeAttack` (`00491260`) at click-validation time, before
`input_ApplyAttackCommand` even submits the queued command (per the Dyntrace
section's own dispatch trace) — not independently confirmed this pass
(bounded; `combat_DrlCanWeAttack` itself not opened).

**What this means for `rules/formula.{h,cpp}` (Task 9, already merged) and
`rules/combat.{h,cpp}` (this task):** Task 9's port targets real functions
that ARE structurally confirmed identical between Combat.c and their DRL
twins (`combat_DrlTakeEffectOfBeingShot`, the four DRL `Fp*` firepower
variants, `combat_DrlCheckMoraleForRetreat`'s core, `combat_DrlLeaderDeathCheck`)
— that confirmation stands, unchanged. What's NEW this pass: **those DRL
twin functions, despite existing, being DRL-prefixed, and being reachable
from `combat_DrlDoCombatRule`'s switch, are themselves never invoked by any
of the four `do_the_combat` wrapper entry points** — the same "confirmed
real, but not on the reachable path" pattern the original Combat.c
dead-code verdict established one layer up, now recurring one layer deeper,
inside the confirmed-live combatrl.c cluster itself. The functions that DO
run when a player clicks attack (`FUN_00462700`/`FUN_00462a60` for
casualties, `FUN_00463df0`/`FUN_00463f20` for retreat/rout) are a
**third, separate, previously-unRE'd formula family** with its own constant
pool, not yet instruction-verified, not yet named, and not covered by
Task 9's `formula_test.cpp` vectors. **STOP-and-report filed to the
coordinator (Task 10, 2026-07-11)** rather than porting the CR_*-pipeline
table's casualty/firepower/morale math as if it were live — doing so would
build a CombatResolver that cites real, verified function pairs while
computing a different game than the shipped one. `CR_UPDATE_SUPPLY_REDUCTION`
(CR 0xd, `unit.supply -= 1`) and the CR-1/2/`0x18`/`0x1c` steps that ARE
dispatched stay safe to port as documented — only the casualty/firepower/
morale-trigger/retreat-hex math needs a fresh instruction-level pass over
`FUN_00462700`/`FUN_00462a60`/`FUN_00463df0`/`FUN_00463f20` (and the
sibling severity/mutator pairs inside `0048dee0`/`0048e740`/`0048c510`,
not yet individually diffed against `0048aba0`'s — a spot check found the
same `FUN_00462700`/`FUN_00462a60` pair reused verbatim in all four, but
`0048dee0`/`0048e740`'s own additional per-wrapper branches weren't fully
read this pass) before `rules/combat.cpp` can port the real mechanic with
the same confidence Task 9 achieved for the (apparently unreachable) CR
pipeline math.

### Independent cross-check (coordinator review, 2026-07-11) — CONFIRMS the finding

Two follow-up checks, both requested by the coordinator before accepting the
STOP:

1. **Indirect-dispatch check.** Every reference to `combat_DrlDoCombatRule`
   (67 total, via Ghidra's reference manager, not text grep — catches
   function-pointer/data-table refs a decompile grep would miss) is typed
   `UNCONDITIONAL_CALL`; none are computed/data references. Raw-disassembled
   all 13 call sites to `FUN_00496e00` (`combat_DrlLoopThroughDefendersWithRule`
   — own debug string "DRL_loop_through_defenders_with_...", the DRL twin of
   `combat_LoopThroughDefendersWithRule`) — the sites the decompiler renders
   as a bare `FUN_00496e00()` (no visible args) all push rule `0x1d`
   (`CR_DEFENDER_UPDATE_UNIT_MORALE`) as the true first argument. So the
   complete, instruction-verified set of CR_* rules the four live wrappers
   ever dispatch — direct or via the loop helper — is exactly `{1, 2, 3
   (stub, one wrapper), 0x18, 0x1c, 0x1d}`. No indirect dispatch anywhere.

   > **SUMMARY CORRECTED (Stage 8 Task 2 fix round, spec review) — "all 13
   > push 0x1d" overclaimed; the instruction-level spot checks behind it
   > were sound, only this rollup was wrong.** Of the 13 real call sites to
   > `FUN_00496e00`/`combat_DrlLoopThroughDefendersWithRule`, only **11**
   > sit inside the four live `do_the_combat` wrappers (`0048aba0`x4,
   > `0048c510`x4, `0048dee0`x2, `0048e740`x1) — objdump-reconfirmed this
   > round, every one pushes `0x1d`. The other **2** sites are inside
   > `combat_DrlTakeEffectOfBeingShot` (`00493a80:155-156`, file offsets
   > `0x494003`/`0x494019`) and push `0x15`/`0x17`
   > (`CR_DEFENDER_ORG_HEALTH_UPDATE_FR`/`CR_DEFENDER_LEADER_DEATH_CHECK`,
   > not `0x1d`) — NOT part of the "all 13 push 0x1d" claim.
   > Net conclusion is UNCHANGED and still correct: `combat_DrlTakeEffectOf
   > BeingShot` is dead on the live path (its only caller is
   > `combat_DrlDoCombatRule` via CR 7/0xc, neither in the live-dispatched
   > set), so its own 2 misfiled call sites don't affect the live
   > `{1,2,3,0x18,0x1c,0x1d}` set above, which stands as originally stated —
   > just not because "all 13 push 0x1d."
2. **Which casualty accumulators does a live, reachable consumer actually
   read?** Grepped every reference to both candidate accumulator pairs.
   The OLD (Task-3-pinned) `_DAT_005e1754`/`005f413c`/`005e1758`/`005f4140`
   are referenced ONLY by `combat_TakeEffectOfBeingShot` (dead Combat.c),
   its DRL twin `combat_DrlTakeEffectOfBeingShot` (confirmed unreachable
   above), and save-game session serialization (read/write, not live
   population). The NEW `DAT_007d0f70`/`DAT_007d0f78` (written by
   `FUN_00462a60`, the live mutator this section names) are read by
   **`campaign_ComputeBattleOutcome`** (`00430da0`, lines 113/115:
   `DAT_004ed170[side] + DAT_007d0f70[side]`, `DAT_004ed178[side] +
   DAT_007d0f78[side]`) — the battle-outcome grading function, unambiguously
   live in every real battle. It reads the NEW pair this section surfaced
   and never touches the OLD one. This is independent confirmation that the
   CR_*-pipeline's casualty bookkeeping is not what the live game's own
   grading consumes — the STOP verdict above stands.

Caveat: `state.md`'s own "Report writer" section already flags the
mid-battle/endgame casualty report's 10-row TEXT as a pre-written file whose
producing writer was never located (a pre-existing bounded dead end,
independent of this finding) — `campaign_ComputeBattleOutcome` is the
grading consumer, not proven to be that report-text writer itself, but it is
the strongest live consumer found and it corroborates the same direction as
everything else in this section.

## Live combat formula family — exact arithmetic (Stage 6 Task 9b, ANSWERED)

The fresh instruction-level pass the "dig" section above asked for. Every
constant below is read from the raw PE file bytes directly (this task's own
method, `re/scripts/scratch_dump_doubles.py`-style RVA→file-offset parse,
uncommitted per convention — the SAME technique Task 9's fix rounds used,
chosen over the decompiler's own float rendering for the same reason Task 3's
"double k1" finding established). None of these four functions carries its
own enter/exit-trace debug string (unlike almost everything else in this
file) — names below are SHAPE-derived, flagged as such, not leaked strings.

**Live per-attack call sequence** (quality-review addition — the single
ordered list Task 10 needs, previously stitched across the dig/formula/
follow-up sections; each step links its own subsection below or in the
follow-up pass further down this file):

1. **Rear-attack determination** — `combat_DrlCheckRearAttack` (`00463840`,
   see the "Task 10 dig" section above), called by `0048aba0` right after
   `g_DefendingUnitNum` is computed; redirects the WHOLE attack to `0048c510`
   on a nonzero return.
2. **Per-defender severity** — `combat_DrlAttackSeverity` (`00462700`,
   immediately below), called once per defender in the loop `FUN_00496e00`
   drives (CR `0x1d` dispatch only).
3. **Apply casualties** — `combat_DrlApplyCasualtySeverity` (`00462a60`,
   below), decrements the defender's strength and writes the live
   accumulators.
4. **Leader death** — `combat_DrlRollLeaderCasualty` (`00462b80`, pinned in
   the "Stage 6 Task 9b follow-up pass" section further down), called
   conditionally from step 3.
5. **Rout/retreat check** — `combat_DrlRoutCheck`/`combat_DrlRetreatCheck`
   (`00463df0`/`00463f20`, below), run per unit after the defender loop.
6. **Resolve retreat-or-destroy** — `combat_DrlResolveRetreatOrDestroy`
   (`00498be0`, pinned in the follow-up pass), consumes step 5's tri-state
   result, moves the unit or destroys it if no legal retreat hex exists.

### `FUN_00462700` — live casualty "severity" ratio (named `combat_DrlAttackSeverity`)

Called once per defender from each `do_the_combat` wrapper's post-CR-2 body.
**Spec-review fix round (coordinator, 2026-07-12): this subsection's
original signature and role labels were INVERTED** — corrected below,
verified directly against the decompile (`00462700`, param order confirmed
by BOTH the function body's own field reads and both `0048aba0` call
sites, not by name/debug-string). Real signature: `(defenderUnit,
attackerUnit, firePower, weaponTypeFlag, coverGateA, coverGateB)` — SIX
params, not five (the prior draft's own signature comment dropped the
6th). `param_1` is the DEFENDER (the unit this hit's casualties apply
back to — its OWN cover/`dugInFlags` are read at `00462700:23-26`, and it
is what `combat_DrlApplyCasualtySeverity` decrements next); `param_2` is
the ATTACKER (its weapon's indirect/`+0x90` flag cancels cover at
`00462700:40-43`; the strength ratio below is attacker/defender). No
`rng_RandGame()` call anywhere in this function — the live casualty
severity is **deterministic** given its inputs.

```
cover = min(10, state_BuildTerrainEffects(defender)'s own +0x28 (Prepared) if
             (param_5==0 && param_6==0 && defender.dugInFlags!=0) else +0x2c (Natural))
```
**A THIRD distinct cover-selection condition** — neither `coverForCasualty`'s
(`param_3==0 || combatType==10 || !dugIn` → Natural) nor `coverForFirepower`'s
(`rearAttack || !dugIn` → Natural) gate from Task 9's `formula.{h,cpp}`. This
function tests its OWN two integer params (`param_5`/`param_6` — the 5th
and 6th, NOT `param_4`/`param_5`; `param_4` is the weapon-type flag used in
the multiplier chain below) directly — not `FUN_00427900`'s rear-attack
getter, not `g_CombatType`. What the four wrappers' own call sites pass
into these two params was NOT confirmed with full confidence this pass
(one grepped call site shows a single trailing literal `1`, not `0`/`0` —
see the follow-up section's own "un-widened thread" note below); a
Task-10-time raw-disasm pass over 2-3 call sites is still needed before
treating the exact condition as pinned.

```
weaponIndirect = WEAPON[attacker].+0x90 == 1                  // gates cover to 0 below
if weaponIndirect && cover>0: cover = 0
strengthDefender = FUN_00475180(defender)                      // organizationStrength badge
strengthAttacker = FUN_00475180(attacker)
FP = firePower                                                  // param_3, the ORIGINAL value --
                                                                  // used TWICE below, unmodified
severity1 = (FP - cover*8.0*_DAT_004ea200*FP)                   // 8.0=_DAT_004ea210, 0.01=_DAT_004ea200
            / (4.0 - (10000.0 - FP) * 0.0001 * 3.0)             // denominator uses FP -- the ORIGINAL
                                                                  // firePower, NOT the cover-adjusted
                                                                  // numerator (spec-review fix: the prior
                                                                  // draft wrongly reused the cover-adjusted
                                                                  // value here) -- simplifies to
                                                                  // FP*(1-cover*0.08) / (1.0 + FP*0.0003)
                                                                  // _DAT_004ea230/004ea218/004ea220/004ea228
```
Ratio-scale term (`local_20`, default `1.0`) — a nested branch, not just a
trailing `*0.75` gate: the OUTER condition excludes three matchups (both
class-1 [infantry-vs-infantry], both class-5 [cavalry-vs-cavalry], or both
long-range weapons); INSIDE that outer branch, `local_20` is computed (with
the extra `*0.75` dampening step available) ONLY when the attacker's class
is 1 or 5 — otherwise `local_20` stays at its `1.0` default. In the
excluded (mirror-matchup) case, `local_20` is computed unconditionally, no
dampening step. Both arms use the SAME ratio arithmetic:
```
ratio = strengthAttacker / strengthDefender
scale = (ratio + 2.0) * 0.25                                    // 2.0=_DAT_004ea1c0, 0.25=_DAT_004ea238
if scale > 3.0: scale = 3.0                                     // 3.0=_DAT_004ea228 (reused)
if [outer-condition branch] && attackerClass in {1,5} && scale > 1.0: scale *= 0.75   // 0.75=_DAT_004ea1f0
```
Supply-tier term (`local_10`, default `1.0`), gated on a global supply-
tier flag (`DAT_004ec18c==3`, not yet independently named):
```
if DAT_004ec18c == 3:
    local_10 = 3000.0 / (strengthDefender * 2.0 + 1000.0)       // 3000.0=_DAT_004ea248, 1000.0=_DAT_004ea240
```
Final combination + weapon-type/class multipliers + clamp:
```
severity = local_10 * scale * (severity1 * 0.0001)              // 0.0001 = _DAT_004ea220 reused a 3rd time
if weaponTypeFlag == 1: severity *= 1.25                        // _DAT_004ea250
if weaponTypeFlag == 2: severity *= 1.5                         // _DAT_004ea258
if defenderWeaponRange>1 && attackerClass in {1,5}: severity *= 1.1   // _DAT_004ea260 -- DEFENDER's
                                                                        // own weapon range, not the
                                                                        // attacker's (spec-review fix)
if attackerClass == 3: severity *= 1.25                          // _DAT_004ea250 reused
if attackerWeaponRange>1 && defenderWeaponRange>1: severity *= 1.5   // _DAT_004ea258 reused -- BOTH
                                                                        // long-range
severity = min(severity, 0.5)                                    // _DAT_004ea268 -- NOT 1.0 like the
                                                                   // dead engine's pct_casualties clamp
return severity
```
Every constant above independently re-verified via raw PE bytes this task
(`_DAT_004ea1c0`=2.0, `004ea200`=0.01, `004ea210`=8.0, `004ea218`=10000.0,
`004ea220`=0.0001, `004ea228`=3.0, `004ea230`=4.0, `004ea238`=0.25,
`004ea240`=1000.0, `004ea248`=3000.0, `004ea250`=1.25, `004ea258`=1.5,
`004ea260`=1.1, `004ea268`=0.5, `004ea1f0`=0.75) — a wholly disjoint pool
from the `004ea080`-`004ea790` cluster Task 3/9 verified for the dead
CR-pipeline math, confirming the "dig" section's own framing: this is a
genuinely separate, previously-unRE'd formula, not a variant reading of the
same constants.

**Stage 6 Task 15 Batch C -- `param_4` and the two cover params PINNED by a
raw machine-byte probe (supersedes the earlier "not confirmed" flags on both):**
- **`param_4` is the VICTIM's `+0xac` state code, NOT a weapon-type flag.**
  Recovered from the raw bytes: `+0xac` is loaded plainly into the value pushed
  as `param_4` (`mov eax,[ecx+0xac]` at `0x495fd8`/`0x496024`, pushed at
  `0x48ae83`; all 12 `call 0x462700` sites pass the victim's `+0xac`). It is a
  per-unit STATE code (0=active, 2=retreated, 3=killed, 5=destroyed). Nothing in
  the binary writes `+0xac==1`, and `+0xac` is not a UDT column, so it is 0 at
  battle start -- the `if(param_4==1) *1.25` and (state-2-only) `*1.5`
  multipliers above are **DORMANT in normal play**. The Range-derived
  `weaponTypeFlag` the port had invented was a fabrication and is DELETED (fix
  C1 / backlog item 2). The class/range multipliers below `weaponTypeFlag`
  (`*1.1`/`*1.25`/`*1.5` keyed on defender-range/attacker-class) are genuine and
  kept.
- **`param_5`/`param_6` (the cover gate) PINNED per round.** MAIN/forward round
  (defender is victim): `param_5=0 && param_6=0` at all 6 sites (incl.
  `0048e740`'s `xor ebx,ebx` = 0) -> a dug-in defender takes Prepared cover.
  RETURN-FIRE round (attacker is victim): `param_5=1` at all 4 sites -> Natural
  forced. Ported as `attackSeverity`'s `preparedCoverEligible` param (fix C2 /
  backlog item 3).

### `FUN_00462a60` — live casualty mutator (named `combat_DrlApplyCasualtySeverity`)

Signature `(unit, severity [passed as a double via two ints], role flag
(0=defender/else=attacker), *casualtyAccumulator, arrivalHexOrSentinel)`.
Fully deterministic — no RNG call.
```
strength = FUN_00475180(unit)                                    // organizationStrength badge
menKilled = FUN_00475250(strength * severity)                    // FUN_00475180/00475250 pair;
                                                                    // combat_DrlRoundToInt is ROUND-
                                                                    // HALF-AWAY-FROM-ZERO (add/sub a
                                                                    // 0.5 bias then truncate via
                                                                    // 004df1c8, spec-review fix -- NOT
                                                                    // plain FISTP-default round-to-even;
                                                                    // matches std::lround, see the
                                                                    // follow-up section below
if menKilled == 0 && strength > 1: menKilled = 1                 // floor-to-1 only when strength>1,
                                                                    // NOT strength>0 like effectiveMen()
*casualtyAccumulator += menKilled
unit.strength -= menKilled
if role==defender: g_DefenderCasualties += menKilled
else:              g_AttackerCasualties += menKilled              // SAME set-1 globals combat.md's
                                                                    // "Where losses go" section already
                                                                    // pins -- confirms this write path
                                                                    // is live bookkeeping, not cosmetic
killed  = FUN_00475250(menKilled * 0.333333)                      // _DAT_004ea270 -- 1/3, ROUNDED not truncated
wounded = FUN_00475250(menKilled * 0.666667)                      // _DAT_004ea278 -- 2/3, ROUNDED not truncated
g_BattlePendingLossesBySide[unit.side]  += killed                  // DAT_007d0f70
g_BattlePendingWoundedBySide[unit.side] += wounded                 // DAT_007d0f78
combat_DrlUpdateSupplyPools(unit, menKilled, 0, 4, 0)             // an org/history-stat side-effect,
                                                                    // not opened this pass (bounded)
if arrivalHexOrSentinel==0 || ==99999: combat_DrlRollLeaderCasualty(...)   // conditional follow-up
```
**Resolves the "dig" section's own open item**: `_DAT_004ea270`=0.333333,
`_DAT_004ea278`=0.666667 (both raw-PE-verified this task) — the live
killed/wounded split is a **fixed 1/3-killed, 2/3-wounded ratio**, ROUNDED
(not the dead engine's 6-way `rng_RandGame()`-randomized 28-33%/67-72%
split Task 3/9 instruction-verified and ported into
`applyCasualties`/`kCasualtyK1` etc.). **`g_BattlePendingLossesBySide`/
`g_BattlePendingWoundedBySide` (`DAT_007d0f70`/`DAT_007d0f78`) are
confirmed live** by the "Independent cross-check" section above
(`campaign_ComputeBattleOutcome`'s own battle-grading read) — these, not
`_DAT_005e1754`/`005f413c`/`005e1758`/`005f4140`, are the report-feeding
accumulators a Task 12/13 port needs.

### `FUN_00463df0`/`FUN_00463f20` — live rout/retreat trigger (named `combat_DrlRoutCheck`/`combat_DrlRetreatCheck`)

Own trace strings (`"rout_mod_is"`/`"retreat_mod_is"`/`"rout_constant_is"`/
`"retreat_constant_is"`/`"attack_number_is"`, high-confidence citation, per
the "dig" section) confirm the naming direction; neither has its own
enter/exit debug string, so the FUNCTION names are still shape-derived.

**`FUN_00463df0`** (the simpler pre-check, `(unit, opponent)`; called from a
"who broke" selection loop before the fuller check below runs) — a pure
integer/threshold gate, no float formula of its own beyond one ratio compare:
```
if unit's own +0x70/+0x74 stat pair hasn't dropped from its "recent" high-water
   mark by more than the caller-visible amount (iVar4/iVar5 deltas, both
   clamped to <=0): return 0                                       // no rout
if (neighborCount(+0x70 field) + ownStat(+0x78) + delta5 + delta4) > 0x59 (89):
    return 0                                                       // too well-supported to rout
if unit's own UNITTYPE class NOT in {0xb, 0xc} (naval/fixed classes excluded):
    if FUN_00475180(opponent) / FUN_004694d0(unit.currentHex) <= _DAT_004ea230 (4.0):
        return 0
return 2                                                            // rout triggered
```
**`FUN_00463f20`** (the fuller check, `(unit, opponent)`) — class-keyed rout/
retreat bias table, then a threshold compare against `FUN_00464f70`'s own
"attack number" (**RESOLVED, quality-review fix**: this sub-formula was
pinned in the same Task 9b pass and named `combat_DrlCalcAttackNumber` —
see the "Live combat formula family" section below for the exact
arithmetic; the "NOT opened this pass" note below was stale, left over from
an earlier draft written before that pinning):
```
if any of unit's own +0x74/+0x70/+0x78 stats < 2: return 2          // trivially broken --
                                                                       // Task 10 fix round (2026-07-12):
                                                                       // these are `unk_0x4`-RELATIVE
                                                                       // offsets (raw decompile:
                                                                       // `unk_0x4+0x74/0x70/0x78`), NOT
                                                                       // absolute roster offsets -- the
                                                                       // SAME +0x4 translation trap this
                                                                       // file's own combat_DrlEffective
                                                                       // Strength citation already hit
                                                                       // once. Translated to ABSOLUTE
                                                                       // roster offsets (+the unk_0x4
                                                                       // base): +0x78/+0x74/+0x7c =
                                                                       // stat8/stat7/stat9 -- verified
                                                                       // against the roster live-field
                                                                       // map above, confirmed exact
                                                                       // match to rules/combat.cpp's own
                                                                       // `{stat7,stat8,stat9}` port
                                                                       // (Task 10 fix round, team-lead's
                                                                       // own "verify the field offsets"
                                                                       // review item -- CONFIRMED correct,
                                                                       // not a bug).
class = unit's own UNITTYPE class column                            // quality-review fix: class names
                                                                       // below per the class-number
                                                                       // legend (UNITTYPE.TXT ground
                                                                       // truth) -- corrects "cavalry"
                                                                       // mislabels a prior draft carried
                                                                       // over from class 3
routMod, retreatMod = (0.1, 0.1) if class==5 (Cavalry) else
                       (0.2, 0.2) if class in {3,6} (Specialist, Scout) else
                       (0.0, -0.1) if class==7 (Artillery) else
                       (-0.1, -0.2) if class in {9,10} (Heavy Artillery, Heavy Mortar) else
                       (0.0, 0.0)                                   // default
if opponent.class==3 (Specialist -- NOT cavalry, class 5 is cavalry) and
   class NOT in {2,3,4,6} (Engineer, Specialist, HQ, Scout):        // opponent-is-Specialist penalty
    routMod, retreatMod = (-1.0, -0.9)
if opponent's own weapon range-class < 2 and class==4 (HQ):          // short-range-vs-HQ bonus
    routMod, retreatMod = (0.0, 1.0)
routConstant    = routMod + 0.85                                    // _DAT_004ea2e0
retreatConstant = retreatMod + 1.15                                 // _DAT_004ea2e8
if unit's own outcome code (+0xac, unk_0x9c+0x10 -- the SAME per-unit
   0/1/2/5 outcome-code field this file names elsewhere, spec-review fix:
   NOT "formation"/"mounted", see the follow-up section's own +0xac note)
   != 2 (not already marked rout) and unit.supply(+0x9c)<1 (under-supplied):
    routConstant += 0.05; retreatConstant += 0.05                   // _DAT_004ea290 (both terms)
attackNumber = combat_DrlCalcAttackNumber(unit, opponent.currentHex, unit.currentHex, 3, 0)   // RESOLVED
                                                                       // below, "Live combat formula
                                                                       // family" section (00464f70)
if attackNumber >= retreatConstant: return 0                        // strong enough, no retreat
[further FP-ratio (vs 0.5=_DAT_004ea268) and org/strength-ratio (vs
 0.75=_DAT_004ea1f0) threshold checks against attackNumber vs routConstant --
 shape read, not walked branch-by-branch this pass]
return 0 | 1 | 2                                                    // tri-state, shape-similar to
                                                                       // Task 9's moraleOutcome but a
                                                                       // DIFFERENT function/constants
```
Reuses `_DAT_004ea268`(0.5)/`_DAT_004ea1f0`(0.75) from the severity cluster
above — the same constant POOL, corroborating these four functions as one
cohesive, previously-unRE'd family rather than four unrelated one-offs.

**GAP 2 CLOSED (Stage 8 W1-A) — the "shape read, not walked branch-by-
branch" ratio-gate structure above, now fully raw-disasm-derived
(`00463f20:74-121`).** The port's own prior reading ("below retreatConstant
but at/above routConstant retreats, further below routs") was a
SIMPLIFICATION — the real structure gates retreat/rout behind an ADDITIONAL
"is this unit actually outmatched" pair of ratio checks, not attackNumber
alone. **Stage 12 qualification:** the firepower calls below can read the
attack-wide rear state (`DAT_004ee810`) for cover/cavalry, even though they
have no per-shot rear-bonus argument. The final comparison is written in
the original x87 strict-greater polarity; unordered `0/0` is treated as
under-cap on the ordinary division path (full byte pin below):

```
if attackNumber >= retreatConstant: return kStandFast
fpNumerator   = FUN_004654d0(opponent, unit, 0,0,0,1)                   // mode 1; internal round and upper cap
fpDenominator = sum over occupants o of unit's own hex:
                  FUN_004654d0(o, unit, 0,0,0,0)                         // mode 0; each term rounds/caps first
ratio1 = fpNumerator / fpDenominator                                     // vs _g_FormulaSeverityCap (0.5)
strengthOpponent = combat_DrlEffectiveStrength(opponent)
hexSupport       = combat_DrlSumTroopsInHex(unit.currentHex)
ratio2 = strengthOpponent / hexSupport                                   // vs _g_FormulaSeverityDampenFactor (0.75)
if not(ratio1 > 0.5) and not(ratio2 > 0.75): return kStandFast            // includes unordered; ANY band
if attackNumber < routConstant: return kRout
return kRetreat
```

The `wellSupported` check runs UNCONDITIONALLY once attackNumber is below
retreatConstant (`00463f20:100-121`, a second pass after the rout-band
short-circuit at `:78-99`) — a unit whose own hex is well-supported stands
fast even in the ROUT band, not just the retreat band. Either ratio alone
exceeding its cap is sufficient to defeat "well-supported" (the rout-band
branch, `:86-98`, returns `kRout` the moment EITHER ratio fails, without
requiring both).

**STAGE 12 CORRECTION (2026-09-29):** the account immediately below describes
the loop shape; this pass corrected its old "only two callers" and
mode-0-as-"forward-round" shorthand. `00464330` is a third live caller,
and mode 0 selects the prepared-or-natural cover branch of `00466220`. See "Stage 12:
firepower cover context (#22)" below for the full caller census, directed
operands, and rear-state binding.

**`FUN_00465420` (bounded dig, previously unpinned) is now resolved: a pure
firepower-summation helper**, byte-identical role to `combat_DrlSumTroopsInHex`
but for firepower instead of org-strength — it calls `FUN_004654d0` (`combat_
DrlAttackFirePowerTotal`) once per occupant of the hex passed as its own
`param_2`, always with `param_6=0` (prepared-or-natural selector, no cavalry-cover
adjustment per FUN_004654d0's own `param_6`-gated block), and sums the
already-rounded-and-clamped per-occupant results — mechanically identical to
`combat_DrlSumTroopsInHex`'s own do-while shape, just substituting the
firepower function for `combat_DrlEffectiveStrength`. **Stage 12 T4 update:**
the shared internal `hexFirePowerAgainst` now implements this operation:
occupants are shooters against one supplied target, mode 0, rounded and
upper-capped individually before summation. `FirePowerContext` carries the
sixth-argument mode and attack-wide rear state, including the cavalry gate.
Its three original callers are `FUN_00463f20`, `FUN_00464330`, and
`FUN_00464760`; the first and third have ported morale consumers, while
`00464330`'s pre-fire policy remains unported.

`FUN_004677a0` (bounded dig, referenced by `combat_DrlRoutCheck`'s own
high-water-mark checks, NOT `retreatCheck`) was also raw-disassembled this
pass while tracing the same constant pool: its own 2nd parameter (`param_2`,
a "unit stat" value the caller passes) is used ONLY in a debug trace call
(`FUN_00473cf0`) — the real computation
(`round((_DAT_004ea3a0 - leaderInfluenceBlock(unit).+0x70) *
_g_FormulaAttackNumberFriendlyScale - _DAT_004ea1f8)`) never reads it. This
means the 2nd parameter is provably DEAD, and the function's real behavior
depends entirely on a THIRD, still-unnamed leader-influence-block column
(`+0x70`, distinct from the already-pinned `+0x68` leader-blend slot
`refreshUnitMorale` reads and the `+0x6c` `leaderIdx` field
`combat_DrlRollLeaderCasualty` reads) — this column is `routCheck`'s own
concern (Stage 8 W1-A gap 3), not gap 2's; not otherwise chased further here.

### `FUN_00464f70` — the "attack number" `combat_DrlRetreatCheck` compares against (named `combat_DrlCalcAttackNumber`, quality-review addition — was tsv-only, now in prose)

```
friendlyCount = unit's own +0x78 stat + param_5 (a caller-supplied adjustment,
                0 at combat_DrlRetreatCheck's call site)
elevationDelta = opponent.elevGrid - unit's-own.elevGrid                    // 0 if param_4==7 (indirect fire)
if weapon Range < 2: elevationDelta = abs(elevationDelta) * elevationDelta  // signed-magnitude SQUARE,
                                                                              // NOT abs(elevationDelta) alone
                                                                              // (Range>=2 leaves it a RAW
                                                                              // signed delta, unmodified)
attackNumber = ((friendlyCount * 4 + leaderTable stat) * 0.2                // g_FormulaAttackNumberFriendlyScale,
                                                                              // 004ea1d8
               - terrainEffects.+0x38
               - elevationDelta)
              * 0.02                                                        // g_FormulaAttackNumberFinalScale,
                                                                              // 004ea308
```
`elevationDelta` is zeroed when `param_4==7` (indirect fire — no facing/
elevation penalty for that mode). When the attacker's weapon is short-range
(Range < 2) it is folded through a bit-trick abs() (`(x ^ (x>>31)) -
(x>>31)`) and then multiplied BACK by the un-absoluted delta — `abs(x) * x`,
a signed-magnitude square that keeps the delta's original sign, not a plain
`abs(x)` (Stage 10 Task 6 correction: an earlier prose pass here wrote this
term as a bare `abs(elevationDelta)`, which is wrong on two counts — it
drops the sign for Range<2, and it wrongly applies to Range>=2 too, where
the original applies no abs() at all and subtracts the raw signed delta).
Both constants raw-PE-verified this task. Feeds `combat_DrlRetreatCheck`'s
threshold compare above.

**BUG FIX (Stage 8 W1-A, issue: attrition never breaks units).** The
"+0x78" above is `unk_0x4`-RELATIVE (raw decompile: `00464f70:30`'s own
`g_UnitDataTable[unitIdx].unk_0x4 + 0x78`) — the SAME `unk_0x4`-relative
translation trap `combat_DrlRetreatCheck`'s own "Field identity VERIFIED"
note (above, this file's `FUN_00463df0`/`FUN_00463f20` section) already
flags for ITS OWN triple. Translated the same way here: an ABSOLUTE roster
offset (+the `unk_0x4` base itself), `+0x78` relative = `+0x7c` absolute =
**`stat9`**, NOT `stat8` (`+0x78` absolute). `rules/combat.cpp`'s own
`calcAttackNumber` read `unit.stat8` here — the port's own in-code comment
carried a stale, uncorrected `+0x4` translation (never independently
re-verified against this section once the SIBLING function's own escape-
hatch triple got its translation fix) — `stat8` is a static roster column
casualties never touch, while `stat9` is the exact value
`combat_DrlRecomputeUnitMorale`/`refreshUnitMorale` overwrites every attack
from the unit's own attrition term. Reading `stat8` made retreatCheck's
threshold path permanently deaf to attrition (a unit ground from 117 men to
1 kept the same attackNumber the whole battle) — the actual reported bug.
Fixed to `unit.stat9`.

**PORTED (Stage 8 Wave 3, issue #23 terrain half).** `terrainEffects.+0x38`
above was a hardcoded `0.0` stub in `rules/combat.cpp`'s `calcAttackNumber`
through Stage 8 W1-A/W2 — this pass ports it for real. `+0x38` is the SAME
`state_BuildTerrainEffects` accumulator slot `combat_DrlRecomputeUnitMorale`
(`FUN_00467860`) reads at that exact offset, already identified above (this
file's "Live combat formula family" section) as **`TerrFxRow::morale`,
TERRFX.TXT column 16 "Morale"** — already-ported gamedata (Stage 7 Wave 8
Task H), read here via the SAME `terrainEffectSum` walk
`refreshUnitMorale`/`moveCost`/`applyRestDigInStatBuff` already use.

**FIX ROUND (spec-review correction): resolved at the OPPONENT's hex, NOT
the unit's own.** `00464f70:16-28`'s own raw reads: `param_3` (the unit's
own hex) resolves into `local_14/local_8`; `param_2` (the OPPONENT's hex)
resolves into `local_10/local_c`; `state_BuildTerrainEffects` is then called
with `local_10/local_c` — the opponent's hex — while `param_1` (the acting
unit) still supplies the class/formation context. Both call sites
(`00463f20:66-68` `combat_DrlRetreatCheck`, `00464760:45-47`
`combat_DrlPredictBreakOutcome`) pass `combat_DrlCalcAttackNumber(unitIdx,
opponent's currentHex, unit's own currentHex, ...)` in that param order,
independently confirming the convention — not a single-site ambiguity. The
`elevationDelta` term two lines below correctly differences BOTH hexes
(opponent's minus unit's own), so this is a local-variable mixup isolated to
the terrain term specifically inside the ORIGINAL function, between two
separate accumulator/grid reads — not a bug to "fix straight"; the bytes are
the behavior this port reproduces. This makes the term genuinely DIFFERENT
from `refreshUnitMorale`'s own use of the SAME column, which resolves at the
unit's OWN hex — two distinct formulas reading the same TERRFX.TXT column at
two distinct hexes, by design-or-bug in the original, both cited here.

Same raw column, opposite sign from `refreshUnitMorale`'s own use of it
(there it's ADDED into `stat9`; here it's SUBTRACTED from `attackNumber`) —
a genuinely dual-signed use of one TERRFX.TXT column across two distinct
formulas, confirmed by two independent raw-disasm reads (`00464f70:27-32`
here, `00467860`'s own citation above), not an inconsistency to "fix".
Unresolved terrain still contributes 0 (never invent a value, the same
convention every other `terrainEffectSum` caller uses).

**PORTED (Stage 10 Task 6, closes issue #23's elevation half and issue
#17).** `elevationDelta` was a hardcoded `0.0` stub through Stage 9 — no
per-hex height source existed in `gamedata/` yet. `MapHex::elevGrid`
(Stage 10 Task 1's static pin, the SAME hex-record `+0x38` this section's
terrain term reads at a DIFFERENT offset within the same record —
`elevGrid` is field 6 / record offset `+0x30+8`, `TerrFxRow::morale`'s
accumulator is a wholly separate `+0x38` on the `state_BuildTerrainEffects`
RESULT struct, not the hex record itself) now supplies it directly:
`elevationDelta = opponent.elevGrid - unit's-own.elevGrid`, using the SAME
opponent/own hex resolution the terrain term above already established
(`param_2`/`local_10,local_c` = opponent, `param_3`/`local_14,local_8` =
the unit's own) — just subtracted in the OTHER direction (opponent minus
own, not own minus opponent). Zeroed under `indirectFire` (`param_4==7`),
matching `attemptRally`'s pre-existing self-as-opponent disclosure
(`combat.h`'s own citation): passing the unit's own index as `opponentIdx`
there makes `opponent.hexId == unit.hexId`, so the term is 0 by
construction, not by the indirect-fire gate.

**Signed-square quirk (raw-disasm-confirmed, not a bug to "fix straight"):**
the branchless-abs bit-trick at `00464f70:25` (`(x ^ (x>>31)) - (x>>31)`,
`abs(x)`) is immediately multiplied back by the UN-absoluted `uVar3` on the
SAME line — `abs(x) * x`, a signed-magnitude square, not a plain `abs(x)`.
This only fires when the ACTING unit's own weapon (`param_1`, i.e. `unit`
in the port, read via the pre-existing `weaponIntCol(unit, weapons,
"Range", 0)`) has WEAPON.TXT "Range" < 2 — Range >= 2 skips the gate
entirely and subtracts the raw signed delta, unmodified (no abs at all).
Port: `rules/combat.cpp`'s `calcAttackNumber`, mutation-tested (plain
`abs()` instead of the signed square, swapped opponent/own operands, and a
dropped Range gate were each confirmed to break the corresponding new
`combat_morale_test.cpp` fixture). `re/scripts` corpus grind
(`--grind-unit 2021 --scenario HARDEE1 --grind-seed 1 --grind-attacks 8`,
the defender/attacker pair Hall's Bde/Vaughn's Bde) produced a
byte-identical before/after trace for this task: both units' LIVE battle
hexes (6855/6856, not their `.UDT` starting hexes 6856/6658 — they had
already moved by the time the grind loop's attacks begin) resolve to the
SAME `elevGrid` (5), so the term is legitimately 0 for this specific pair,
not a sign the port change had no effect.

**`param_5` — the Rally ladders' own roll-count term, PORTED (Stage 10 T11
fix round, closes the T11 review's own DISCLOSED GAP).** `friendlyCount =
unit's own +0x78 stat + param_5` (this section's own pseudocode block above
already named `param_5` as "a caller-supplied adjustment, 0 at
combat_DrlRetreatCheck's own call site" — this pass identifies what supplies
a NONZERO value). Both Rally functions push their own roll counter into this
slot at every `combat_DrlCalcAttackNumber` call, objdump/Capstone-confirmed
(Ghidra's decompile drops these arguments at every call site in this family,
the same hazard already flagged throughout this section):

- `combat_DrlCalcRallyCost` (`00463aa0`, cost-estimate ladder): loop body
  `463aca: push edi(=roll)` / `463ad0: push 0x7` / `463ad2: push -0x1` /
  `463adb: push ecx(=unit's own hexId)` / `463adc: push esi(=unit)` /
  `463add: call 0x464f70` — cdecl right-to-left, so the FIRST-pushed `edi`
  (the loop's own `roll`, init 1) lands as the LAST parameter, `param_5`.
- `combat_DrlAttemptRally` (`00463b40`) manual loop (`param_2==0`,
  `0x463bf9`-`0x463c3d`, `ebx`=roll, init 1, `<6` bound): identical shape,
  `463c0c: push ebx` / `463c12: push 0x7` / ... / `463c1f: call 0x464f70`.
- `combat_DrlAttemptRally`'s AUTOMATIC single-roll branch (`param_2 != 0`,
  the fallthrough when `463b5d: cmp dword ptr [esp+0xdc],0` / `463b65: je
  0x463bf9` does NOT take the manual branch, i.e. `0x463b6b`-`0x463b87`):
  the SAME shape but with a literal `463b6d: push 0x0` in the `param_5`
  slot — confirms the automatic per-half-start attempt
  (`orders::sweepRoutedUnitsForRally`) contributes NO roll bonus, unlike the
  manual ladder's `1..5`.

All three call shapes ALSO push a literal `0x7` immediately after the roll
counter — `param_4==7`, i.e. `indirectFire=true` — meaning every Rally
formula evaluation (cost estimate, manual attempt, automatic attempt alike)
runs with the elevation term forced to 0 by the indirect-fire gate, on top
of (not instead of) the pre-existing self-as-opponent zeroing
(`opponent.hexId==unit.hexId` already makes the elevation delta 0 by
construction — the two reasons coincide, not conflict). Net effect:
`attackNumber(roll) = attackNumber(0) + roll * 4.0 * FriendlyScale(0.2) *
FinalScale(0.02) = attackNumber(0) + roll * 0.016` for the Rally family
specifically — the mechanism behind the Rally ladders' own "a later roll is
more likely to succeed than an earlier one" shape. Ported in
`rules::calcAttackNumber`'s new trailing `rallyRollBonus` parameter (default
0, so every pre-existing non-Rally caller is unaffected) and
`rules::attemptRally`'s now-required `roll` parameter; `rules::rallyCost`/
`rules::planManualRally` (`orders.cpp`) feed their own `1..5` loop counters
through it, `orders::sweepRoutedUnitsForRally` feeds a literal `0`.

### `0048c510` vs `0048aba0`/`0048dee0`/`0048e740` — independently verified (Task 9b)

Per this task's own brief ("four do_the_combat wrappers... not yet
independently re-verified"): `0048c510` read in full this pass (786 lines,
diffed structurally against `0048aba0`'s 774). Near-identical body — same
call sequence, same `FUN_00462700`/`FUN_00462a60`/`FUN_00463df0`/`FUN_00463f20`
pairing, same CR-1/2/0x18/0x1c/0x1d dispatch set — confirming the "dig"
section's own reading (`0048c510` unconditionally sets `DAT_004ee810=1`
right after CR 1, `0048aba0` does not) is the ONLY behaviorally-significant
difference: `0048c510` is the "this IS a rear attack" entry point, `0048aba0`
the "determine via `FUN_00463840`" entry point. `0048dee0`(256 lines)/
`0048e740`(520 lines) are shorter (fewer defender-loop variants, per the
"dig" section's own note) but call the identical `FUN_00462700`/`FUN_00462a60`
pair with the same argument shape at every site grepped this pass — no
divergent formula found in any of the four.

> **Superseded by Stage 16 T1 pins (2026-11-20), Q4/Q10:** `DAT_004ee810` is not the only
> behavioural difference. `0048c510` fires the attacker first, runs the attacker predictor
> before any fire, charges the attacker's supply before the return volley, passes p4 = 1 to the
> attacker's firepower, has no `48b188` fraction reuse, stores `[0x519e48+4*edi]` at `48cd95`,
> and has no CR 0x18 (only `0048aba0` exchange 2 dispatches it; CR 3 is `0048c510`'s alone). It
> is reached for the surprise attack (`00463840` result 2) as well as the rear attack.

### Leader-death — RESOLVED below (was: NOT reached from any of the four wrappers, OPEN, Task 9b)

> **RESOLVED — see "Stage 6 Task 9b follow-up pass" further down this
> file.** The grep this subsection describes was a real, honestly-bounded
> dead end at the time — but it searched only the four WRAPPER bodies
> directly. The live leader-death writer is `combat_DrlRollLeaderCasualty`
> (`00462b80`), which DOES read `g_LeaderTable` through the SAME roster
> `leaderIdx` field, `+0x6c` (`00462b80:28`, spec-review fix — a prior
> draft of this note wrongly claimed a different field/access path; it's
> the identical `+0x6c` this subsection's own grep targeted). The grep
> still missed it because the read happens inside a NESTED CALLEE, not in
> any of the four wrapper bodies themselves: `combat_DrlRollLeaderCasualty`
> is called directly from `combat_DrlApplyCasualtySeverity` (`00462a60`,
> this file's own live casualty mutator) — not from any CR_* dispatch or
> the `FUN_00496e00` loop helper this subsection correctly ruled out. See
> the follow-up section for the full pinned formula. **Quality-review fix:
> FLEE's own persistent multi-turn driver is NOT resolved by this or the
> `combat_DrlResolveRetreatOrDestroy` follow-up below — that section is a
> single-attack retreat/rout/destroy resolution, not the autonomous
> multi-turn walk-to-the-boundary mechanic gameplay.md §13 describes. FLEE
> REMAINS the bounded dead-end this file's own "FLEE mode" note (above,
> `state.md`/PLAY06.C lane) already documents — not this combat path.**

Grepped all four wrapper bodies for `combat_DrlLeaderDeathCheck` (`00492e90`),
`combat_DrlCheckAndReplaceLeader` (`004931f0`), and any literal reference to
the leader-table offset pattern (`+0x6c`, the `leaderIdx` field every other
DRL formula in this file reads) — **zero matches in any of the four wrapper
bodies**, direct or via the `FUN_00496e00` defender-loop helper (whose
**11 wrapper-side call sites** are instruction-resolved to rule `0x1d` only,
per the CORRECTED "Independent cross-check" section above; NOTE the caveat
from that correction — of the helper's 2 remaining corpus-wide sites, both
in the dead `combat_DrlTakeEffectOfBeingShot` `00493a80:155-156`, one pushes
`0x17` = `CR_DEFENDER_LEADER_DEATH_CHECK`, so a leader-death rule genuinely
DOES route through this helper there — but only from dead code, so the
no-live-wrapper-leader-death conclusion stands). This grep result stands
(it's correct as far as it went) — what it missed is documented in the
follow-up section below.

### `FUN_00498be0` — RESOLVED below (was: a SECOND morale-adjacent function, relationship to `FUN_00463df0`/`FUN_00463f20` NOT reconciled, OPEN, Task 9b)

> **RESOLVED — see "Stage 6 Task 9b follow-up pass" further down this
> file.** `FUN_00498be0` (named `combat_DrlResolveRetreatOrDestroy` there)
> IS the live consumer of `combat_DrlRoutCheck`/`combat_DrlRetreatCheck`'s
> tri-state return value (passed in as its own third argument, mirrored
> into `g_MoraleCheckResult` as this subsection already found) — confirmed,
> not just suspected. It is also the actual retreat-hex mover (via
> `combat_DrlFindRetreatHex`/`combat_DrlFindRetreatHexSearch`, resolving
> this file's separate "retreat-hex choice" bounded dead end) and the live
> replacement for the whole dead surrender/desertion CR family, as this
> subsection's own reading already suspected.

Own debug string `DRL_combat_rule_check_morale_for_...` — the SAME string
family as `combat_DrlCheckMoraleForRetreat`'s (`00494880`) own trace string,
yet a DIFFERENT address, called directly by all four `do_the_combat`
wrappers (unlike `00494880`, which is only CR-8/9-dispatched and therefore
itself unreached per this section). Reads/writes `g_MoraleCheckResult`,
`unk_0x9c+0x10..0x13` (a 4-byte outcome-code span already flagged OPEN in
the Dyntrace 2026-07-11 section), calls `FUN_0048ab80` (a retreat-hex
resolver, not opened this pass) and, on a "no legal retreat hex" outcome,
writes the per-side elimination-ish accumulators `DAT_007d0f90`/`DAT_007d0f98`
(a THIRD accumulator pair, distinct from both the dead engine's set-3
`_DAT_005f4184`/`88` and the live set-2 replacement `g_BattlePendingLossesBySide`/
`WoundedBySide` (`DAT_007d0f70`/`78`) this section already named) and queues
surrender/desertion-flavored combat
clips (`video_QueueCombatClip(...,7)`/`(...,8)`). This strongly resembles
the LIVE surrender/desertion/retreat-resolution consolidation point — i.e.
the live replacement for CR 8/9/0xa/0x21/0x23's whole dead-engine family,
not just morale — its exact relationship to `FUN_00463df0`/`FUN_00463f20`
(consumes their return value as its own third argument, per the RESOLVED
banner above) is now pinned. **CORRECTED (Stage 7 Task 7 review,
2026-07-16): `00497760`/`00498990` are NOT callers of `FUN_00498be0`** —
callgraph.txt has no edge from either into `00498be0`; all three are called
independently and directly by the four `do_the_combat` display wrappers
(the only edge among the trio is `00498990`→`00497760`, a sibling call).
This section's earlier "own callers" framing predated that sweep. Their
video-queueing roles (combat clips actions 7/8) and per-wrapper call
positions are pinned in av.md's Video section (Stage 7 Task 7); their
full behavioral characterization beyond that remains this lane's open
loose end.

## Combat pipeline reachability

Standalone battles dispatch through the live DRL family in
`engine/src/rules/combat.cpp` (see the scoped oracle verdict above).
The original binary also contains these inactive formula families:

| Inactive original function family | Original addresses | Live replacement |
|---|---|---|
| Casualty formula | `004231c0` / `00493a80` | `combat_DrlAttackSeverity` and `combat_DrlApplyCasualtySeverity` |
| Infantry/cavalry firepower variants | `004c65a0` and DRL twins | `FUN_004654d0` and its role-specific helpers |
| Morale formula | `004c88c0` / `00469af0` | `combat_DrlRoutCheck`, `combat_DrlRetreatCheck`, `combat_DrlResolveRetreatOrDestroy` |
| Surrender/desertion test | `004c9b70` / `0046a490` | `00498be0`'s trapped-unit branch |
| Leader death formulas | `00423af0` / `00492e90` | `combat_DrlRollLeaderCasualty` (`00462b80`) |

The inactive CR-pipeline formulas are not part of the port or its test suite.
Cover selection follows the live call sites, and effective strength uses
`00475180`'s organization-strength calculation. Campaign combat dispatch
has not been independently verified by the standalone BULL1 oracle capture.

## Stage 6 Task 9b follow-up pass — the two remaining OPEN items, RESOLVED

A second instruction-level pass over the two items the section above left
open (`combat_DrlResolveRetreatOrDestroy`'s exact role, and whether a live
leader-death writer exists), plus the wrapper dispatch key and the
`combat_DrlEffectiveStrength`/`organizationStrength` cross-check the
original Task 9b brief also asked for. Method unchanged: raw PE-file byte
reads for every constant (`re/scripts/`-adjacent scratch parser, uncommitted
per convention, RVA→file-offset via the actual PE section table — NOT
Ghidra's in-memory read, which the "double `k1`" precedent already proved
unreliable here), cross-checked against raw disassembly (`objdump -d -M
intel`) at every point the decompile's own argument count looked suspicious
(a running pattern across this whole family — see below).

### Leader death — LIVE writer FOUND: `combat_DrlRollLeaderCasualty` (`00462b80`)

The prior pass's grep (for `combat_DrlLeaderDeathCheck`/
`combat_DrlCheckAndReplaceLeader`/the roster `leaderIdx +0x6c` field pattern)
came back empty not because the live mechanism avoids those names/fields —
**spec-review fix: it DOES read the SAME `+0x6c` roster field**
(`00462b80:28`) — but because that grep only searched the four wrapper
bodies directly, and this read happens inside a nested callee one level
down. It's a wholly separate function, called directly
from `combat_DrlApplyCasualtySeverity` (`00462a60`) on every casualty-
causing hit (`if (arrivalHexOrSentinel==0 || ==99999): combat_DrlRollLeaderCasualty(...)`,
the call the prior pass flagged as "not opened this pass"). Raw-disasm-
verified (`00462b80`-`00462c49`, every constant cross-checked against the
raw PE bytes):

```
strength = combat_DrlEffectiveStrength(unit)
pctWound = ((strength*3.0 + 1500.0) * (1.0/6000.0) * severity)   // 3.0=_DAT_004ea228 (reused
                                                                    // from the severity cluster),
                                                                    // 1500.0=_DAT_004ea280,
                                                                    // 1/6000≈_DAT_004ea288
if rearAttack: pctWound += 0.05                                   // _DAT_004ea290 (reused)
if defender.UNITTYPE class == 4: pctWound *= 0.5                  // _DAT_004ea268 (reused, the
                                                                    //  severity cap constant)
pctWound = round(pctWound * 100.0)                                 // _DAT_004ea298
if rng_RandCrt() % 100 < pctWound || DAT_00519e90 (force-wound debug flag) != 0:
    leader = g_LeaderTable[unit.leaderIdx]                         // stride 0xa0; leaderIdx read from
                                                                    //  the SAME roster +0x6c field as
                                                                    //  everywhere else in this file
    leader.health -= rng_RandCrt() % 0x82                          // +0x78, clamped to >=0
    if leader.health == 0: g_BattleLeadersKilledBySide[unit.side]++
    else:                  g_BattleLeadersWoundedBySide[unit.side]++
    combat_DrlLeaderHealthBandCheck(unit, leaderIdx)                // DRL/live twin of
                                                                       // combat_CheckForAndReplaceLeader
                                                                       // (00423ee0) -- SAME three health
                                                                       // bands (dead/badly-wounded-forced/
                                                                       // confirm-modal/no-effect), own
                                                                       // message globals, no separate
                                                                       // casualty-counter write (already
                                                                       // done above)
    if a replacement is due: combat_DrlSelectAndReplaceLeader(unit, leaderIdx)  // tiered candidate
                                                                                   // search, terminates in
                                                                                   // FUN_00463600 (apply)
```
`rng_RandCrt()` (raw disasm confirms `call 0x4df000`) is a DIFFERENT RNG
than `rng_RandGame()` (`00486aa0`) the dead pipeline's own leader-death
roll uses — worth flagging for Task 10's RNG-seam design (`Rng` interface
citation in `rules/rng.h`) since it means leader-wound rolls consume a
DIFFERENT stream than casualty-split rolls in the original engine (though
the live casualty split itself turned out to be RNG-free, per the section
above — so in practice only ONE live RNG stream matters for combat:
leader-wound rolls via `rng_RandCrt`). **Verdict: leader death/wound IS
live, fully pinned, ready to port** — not the dead pipeline's
`leaderDeathChanceWounded`/`leaderDeathRoll`/`leaderWoundAmount` at all,
a completely disjoint formula and constant pool.

### `combat_DrlResolveRetreatOrDestroy` (`00498be0`) — role RESOLVED, and it also answers the retreat-hex dead end

Read directly (raw disasm not needed — straight-line, no signature
ambiguity). It shares its enter-trace debug string with the DEAD
`combat_DrlCheckMoraleForRetreat` (`00494880`) but is a genuinely separate,
live-reachable function at a different address (own citation above). Every
`do_the_combat` wrapper calls it once per unit whose `combat_DrlRoutCheck`/
`combat_DrlRetreatCheck` outcome code came back nonzero, passing that
tri-state value in as its third argument (mirrored into `g_MoraleCheckResult`,
already-pinned):

```
hex = combat_DrlFindRetreatHex(unit, fromHex, attackFromHex, sideFlag)  // 0048ab80, see below
trapped = (hex == unit.currentHex) || (hex == attackFromHex && sideFlag==0)
if not trapped:
    if outcome == RETREAT (1):
        pay a supply cost via combat_DrlUpdateSupplyPools (a retreat-count-keyed
            amount, capped after the 2nd retreat this battle -- roster's own
            4-byte retreat-count field at unk_0x9c+0)
        if hex != unit.currentHex:
            queue a retreat combat clip; clear fired/interrupt flags;
            clear the unit's 6-byte attacked-from-direction log (unk_0x9c+8..+0xd,
                the SAME log combat_DrlCheckRearAttack writes -- retreating
                resets facing history)
            MOVE the unit to hex (FUN_0044d710)
    # outcome==ROUT(2) with a legal hex found: only the abort-mid-resolution
    # bookkeeping (DAT_00519e48=2) runs, no move -- not fully walked this pass
else:
    # TRAPPED: no legal retreat hex exists -- escalate to destruction
    roster.+0xac outcome code forced to 5 (a FOURTH state beyond the 0/1/2
        combat_DrlRoutCheck/RetreatCheck tri-state -- "destroyed", not
        "routed")
    tally g_BattleDestroyedBySide[side] += unit.strength     // one message branch
      OR g_BattleSurrenderedBySide[side] += unit.strength    // the other (branch selector:
                                                                 an occupancy check on the
                                                                 attack-from hex, not fully
                                                                 characterized which real-world
                                                                 condition selects which -- bounded)
    combat_DrlUpdateSupplyPools(...); queue two combat clips (unit-destroyed +
        opposite-side surrender/desertion flavor); remove the unit from the board
```

**This single function is the live replacement for the ENTIRE dead
`surrenderOrDesertionCheck`/CR-0xa/0x21/0x23 family** the salvage map above
already suspected — confirmed this pass, not just hypothesized.

**Retreat-hex choice, RESOLVED**: `combat_DrlFindRetreatHex` (`0048ab80`) is
a trivial forwarder to `combat_DrlFindRetreatHexSearch` (`0048a490`, own
citation), a genuine recursive search: examine the 5 hex directions other
than the one facing the attacker (same opposite-direction table idiom as
`combat_DrlCheckRearAttack`), first legal EMPTY hex wins immediately
(`FUN_004dca30`, a move-legality/ZOC gate, not opened this pass — bounded);
a hex occupied by a FRIENDLY unit is queued as a fallback root for a
recursive re-search one ring further out, up to a 10-ring budget (letting a
unit retreat "through" a friendly-held hex); returns "no hex" only when that
whole budget is exhausted. Not a single-hex geometric pick — a small
flood-fill. Good enough to port with high confidence; the exact tie-break
order among the 5 candidate directions is shape-read, not individually
walked arm-by-arm this pass (bounded, low-risk — ties are rare on a real
board).

### The four wrappers' dispatch key — RESOLVED: weapon range-class, NOT `g_CombatType`

`g_CombatType` (`004ee800`) is referenced by **zero** of the four live
wrappers (grepped all four bodies directly) — it plays NO role in which
wrapper runs. The REAL dispatch key, traced end to end from
`input_HandleAttackClick` (`00416c10`) through `input_BuildAttackCommand`
(`0044c0f0`) into `input_ApplyAttackCommand` (`0044d2b0`): the attacking
unit's weapon range-class column (`g_WeaponTable[+0x8c]`, the SAME column
`combat_DrlAttackSeverity`/`combat_DrlCheckRearAttack` read internally).
`input_HandleAttackClick` reads it once and picks the order's attack-
subtype field accordingly: `>1` (long-range) → subtype `0` →
`0048e740`; `==1` → subtype `1` → `0048dee0`; `==0` (true melee) →
subtype `2` or `3` → `0048aba0` (sub-choice on `DAT_004f4924`, a flag not
independently named this pass), after any needed pre-move
(`input_BuildMoveCommand`, when the path length exceeds 2 steps). `0048c510`
is reached ONLY via `0048aba0`'s own internal `combat_DrlCheckRearAttack`
redirect, never directly from `input_ApplyAttackCommand`. Subtype `3`
additionally carries a side-indexed VP/morale delta (`strength*arg/-5`,
already cited in av.tsv) — the "surrender" sub-type, gated by the same
`DAT_004f4924` flag `input_HandleAttackClick` sets. `g_CombatType` itself
is written and read extensively elsewhere (menu/HUD combat-type display,
the dead `combat_DoTheCombat`/`combat_DoCombatRule` pair) but is confirmed
dead specifically for live wrapper selection.

### `combat_DrlEffectiveStrength` (`00475180`) IS `gamedata::organizationStrength` — exact match confirmed

Resolves the salvage-map table's own "`effectiveMen`... NOT what any live
function reads... `organizationStrength` BADGE" note precisely: raw disasm
of `combat_DrlEffectiveStrength` confirms it reads TWO roster fields
(`+0x70`/`+0x74`, both a 0-100 "fatigue"-shaped stat) through
`f(x) = ((100-x)*0.25 + x) * 0.01`, multiplies `f(stat7)*f(stat8)*strength`,
and rounds via `combat_DrlRoundToInt`. `engine/src/gamedata/roster.cpp`'s
existing `organizationStrength(stat7, stat8, origMen)` — `f(x) = (x +
(100-x)*0.25) * 0.01`, `round(f(stat7)*f(stat8)*origMen)` — is the
IDENTICAL formula (commutative rewrite of `f`), same constants (`100.0`/
`0.25`/`0.01`, all raw-PE-verified this pass at `_DAT_004ea3d0`/`3d8`/`3e0`),
same floor-to-1 clamp, and — new this pass — the SAME rounding behavior:
`combat_DrlRoundToInt` (`00475250`) is round-half-away-from-zero (raw disasm
`00475250`-`004752a0`: add/subtract a `0.5` bias — `_DAT_004ea3f0`, also
raw-PE-verified — before truncating via the shared `004df1c8` helper),
matching `std::lround`. **This is a genuine, confirmed, zero-risk salvage**:
Task 10 can call the ALREADY-PORTED `organizationStrength()` directly
everywhere this section's pseudocode writes `combat_DrlEffectiveStrength(...)`
— no new port work needed for this piece. (Distinct from `effectiveMen()`,
also already ported and also real, just for a different, simpler
"health*strength/100" quantity nothing in this live family reads.)

### One un-widened thread: the cover-gate's `param_5`/`param_6` identity at each call site

> **WIDENED / RESOLVED (Stage 6 Task 15 Batch C2).** The raw-disasm pass this
> section asked for landed: the MAIN/forward round passes `param_5=0 &&
> param_6=0` at all 6 sites (incl. `0048e740`'s `xor ebx,ebx` = 0) -> Prepared
> cover for a dug-in defender; the RETURN-FIRE round passes `param_5=1` at all 4
> sites -> Natural forced. Ported as `attackSeverity`'s `preparedCoverEligible`
> param. The original-draft body below is preserved for the RE trail (it had
> only the ONE `param_5=1` main-round site and left the return-fire values
> open); the STOP-and-report at its end is now discharged.

`combat_DrlAttackSeverity`'s cover-selection gate is `param_5==0 &&
param_6==0` required for Prepared cover — SIX total params, confirmed
against the function body directly (spec-review fix: an earlier draft of
this note, and the section's own original signature comment, mislabeled
these as `param_4`/`param_5`; `param_4` is the separate weapon-type flag
used in the multiplier chain, see the corrected section above). Re-checked
against a wrapper call site this pass, the readings are informative but
incomplete: `0048aba0`'s FIRST per-defender casualty call (the main
attacker-fires round, grepped directly this pass) passes a single visible
trailing literal `1` in the 5th argument slot — `combat_DrlAttackSeverity
(DAT_00519e38, piVar10[-0xc], iVar8, piVar10[-6], 1)` — meaning `param_5=1`
there, which ALONE already rules out Prepared cover on that call regardless
of `param_6` (elided/not shown at this site). The SECOND per-defender loop
(the return-fire round, same wrapper) passes only 3-4 visible args at its
own call sites — `param_4`, `param_5`, AND `param_6` all elided/defaulted
there, decompiler noise consistent with this whole family's running
"elided register argument" pattern (`combat_DrlApplyCasualtySeverity`'s own
`param_7` surprise is the sharpest prior example). Whether the return-fire
round's elided `param_5`/`param_6` actually carry `0`/`0` (enabling
Prepared cover for the counter-battery/return-fire hit specifically) is NOT
resolved with confidence this pass. **STOP-and-report**: a raw-disasm pass
over 2-3 of `combat_DrlAttackSeverity`'s own call sites (not just the
function body, already disasm-verified) is needed before Task 10 treats
the exact Prepared-vs-Natural condition as pinned to the same confidence as
the rest of this family — bounded, flagged rather than guessed.

### `FUN_004654d0` — the live attack firepower TOTAL (named `combat_DrlAttackFirePowerTotal`, Task 10 addition, 2026-07-12; UPGRADED to raw-PE-verified, Task 10 Commit B fix round, 2026-07-12)

The salvage map above cites this function as `combat_DrlAttackSeverity`'s
`param_3` (firePower) source but the quality-review pass never gave it its
own pinned arithmetic — closed here (own trace string `"total_FP_is"`).
**Every constant below is now raw-PE-byte-verified** (team-lead's Commit-B
guardrail: a scratch RVA→file-offset double reader — pure Python, no Ghidra
needed for the byte read itself, PE section table parsed directly —
uncommitted per convention, sanity-checked against three ALREADY-known
constants, `004ea200`/`004ea1c0`/`004ea228`, all three exact, before trusting
the new reads). Signature `(attacker, defender, _, weaponRangeFlag, elevGate,
coverGate)`:

```
term1 = FUN_00466190(attacker)     // "morale-ish" term: (stat+0x78 + 210.0)*0.01
                                     // in the normal (non-autoplay, DAT_005f3df8==0)
                                     // branch -- _DAT_004ea368=210.0, raw-PE-verified.
                                     // The autoplay branch sums FOUR stat fields instead,
                                     // not relevant to human hotseat play
term2 = FUN_00466220(attacker, defender, coverMode)   // STAGE 12 CORRECTION: cover*0.02+1.0,
                                     // mode 0 reads TERRFX Prepared/Natural via
                                     // FUN_00427900()==0 && SHOOTER.dugInFlags!=0;
                                     // mode 1 uses Natural or returns 1.0.
                                     // CONFIRMED (not just shape-similar) to be the
                                     // raw 00466220:4662b7/466308/466326 reads
                                     // 004ea308 (0.02), not 004ea1c8 (0.1).
                                     // 004ea208 remains the additive 1.0 bias;
                                     // 004ea1c8 is still used in OTHER terms.
term3 = FUN_00466350(attacker, defender, 0, 99999, 99999)   // weapon-power/range-accuracy
                                     // term: short-range weapon -> flat weapon+0x5c*0.01;
                                     // long-range -> a per-distance-band accuracy lookup off
                                     // an unexplored g_WeaponTable array (+0x9c, stride 4,
                                     // still unported -- the 16-column accuracy-by-range-band
                                     // array's distance-to-band-index mapping is a genuine
                                     // remaining gap). +0x5c/+0x8c CORPUS-VERIFIED this round
                                     // (team-lead's guardrail) against WEAPON.TXT's own real
                                     // header columns "Power"/"Range": every infantry small-arm
                                     // (muskets/rifles/pistols) shows Range=0; every artillery
                                     // piece (6#/12# Howitzer, 12# Napoleon, Coehorn/10"/13"
                                     // Mortar) shows Range=5-14 -- matching the dispatch-key
                                     // family's own >1/==1/==0 split exactly. "Indirect?"
                                     // (the +0x90 candidate the severity section's own
                                     // weaponIndirect gate reads) also corpus-checks: mortars
                                     // (Coehorn/10"/13") show Indirect?=1, howitzers Indirect?=2,
                                     // direct-fire guns/rifled cannon (12# Gun, 3" Ordnance
                                     // Rifle, James Rifle) Indirect?=0 -- the real-world direct/
                                     // indirect split these weapon TYPES have.
                                     //
                                     // RESOLVED (Stage 7 Wave 6 Task B, raw objdump 0x466350-0x466490):
                                     // the "still unported" 16-column array above IS now ported, for
                                     // firePowerCore's own term3 (combat.cpp's `rangedWeaponPowerTerm`,
                                     // combat.h's own citation has the full pin). The distance-to-band-
                                     // index mapping this note called an "open gap" turns out to be
                                     // trivial -- the array is indexed by the RAW hex distance (`d`),
                                     // NOT a band/bucket of it: `weapon[+0x9c + d*4]` when `d<=Range`,
                                     // read UNSCALED (no `*0.01`, unlike the short-range flat branch).
                                     // `d>Range` falls back to the flat Power column, also unscaled --
                                     // likely unreachable via any live call (canAttackHex's own
                                     // distance<=Range legality gate already forbids it) but ported
                                     // faithfully since FUN_00466350 itself has no such precondition.
                                     // fire_estimate.cpp's OWN two wrappers (00465b50/00465df0) still
                                     // keep the flat simplification -- they have no live target/distance
                                     // to index by at all (fire_estimate.h's own citation) -- so this
                                     // resolution is scoped to firePowerCore's term3 specifically, not
                                     // FUN_00466350 in general.
elevFactor = combat_FireEstimateElevationFactor(attacker, attackerHex, defenderHex)   // already pinned above
supportTerm = FUN_00466590(attacker)   // "defenses this turn" fatigue discount, clamped [0,3],
                                     // scaled + biased (own constant per autoplay branch,
                                     // not independently raw-PE-verified this round -- Task
                                     // 10's own port defaults this term to 1.0, no per-attack
                                     // defense-count tracking exists in BattleState yet)
strength = organizationStrength(attacker)   // FUN_00475180, ALREADY PORTED (salvage-confirmed)
                                     // STALE (flagged Stage 6 Task 11 quality review): this
                                     // pseudocode elides WHICH strength field feeds
                                     // organizationStrength's third argument. combat.cpp's own
                                     // port (`attackFirePowerTotal`/`firePowerCore`,
                                     // `attackSeverity`, `applyCasualtySeverity`,
                                     // `rollLeaderCasualty`, `calcAttackNumber` -- lines 224/327/
                                     // 328/391/462/548) passes `origMen` throughout. But
                                     // `FUN_00475180` has NO men/origMen branch of its own --
                                     // it's a pure 3-arg formula, and the "Dyntrace 2026-07-11"
                                     // section's own live evidence (the SAME tiebreaker Task 11's
                                     // strength-badge revert relied on) proved the ORIGINAL
                                     // ENGINE's own call sites pass CURRENT men (+0xbc), not
                                     // origMen (+0xb8) -- see "combat_DrlEffectiveStrength IS
                                     // gamedata::organizationStrength" above, which only confirms
                                     // the FORMULA SHAPE matches, not which field the live
                                     // combat call sites pass. This makes combat.cpp's own
                                     // origMen calls a KNOWN DIVERGENCE from the original for any
                                     // unit that has taken casualties (fresh/turn-1 units mask it
                                     // since men==origMen there) -- Task 15 fidelity backlog item
                                     // 10 below is the CODE FIX, not just this note.
if weaponRangeFlag > 1: strength = round(strength * _DAT_004ea340)          // 1/9, raw-PE-verified
if attackerClass==5 && attacker.formation==1: strength = round(strength * _DAT_004ea348)  // 0.8
rngTerm = ((rng_RandCrt() % 40) + 1 + 79) * 0.01   // FUN_00466490 -- CRT stream, NOT rng_RandGame.
                                     // CORRECTED (Stage 7 Task 9 Wave 2 fix round, item #8): the
                                     // line above superseded a WRONG reading (`rng_RandCrt()/40`,
                                     // an unbounded-feeling 0..819.175 multiplicative swing) that
                                     // this file itself carried for the whole Stage 6/7 port --
                                     // ⚠ DO NOT TRUST FUN_00466490's DECOMPILED C
                                     // (`iVar1 = rng_RandCrt(); return iVar1 / 0x28;`). Ghidra
                                     // elided the function's entire FPU tail and rendered the
                                     // `idiv`'s REMAINDER (edx) as if the quotient (eax) fed a
                                     // plain C `/` -- the SAME class of x87-stack elision this
                                     // file's own "double k1" precedent already warned about, just
                                     // not caught here until a fix round independently re-disasmed
                                     // it. Raw instruction bytes (own verification, `objdump -d -M
                                     // intel --start-address=0x466490 --stop-address=0x4664b8`,
                                     // cross-checked at both of the function's own real call sites,
                                     // 0x465659 inside FUN_004654d0 and 0x465952 inside
                                     // FUN_00465830, both gated on the confirmed-always-1 elevGate):
                                     //   call 0x4df000 (rng_RandCrt)     ; eax = rand()
                                     //   cdq ; mov ecx,0x28 ; idiv ecx   ; edx = rand()%40 (the
                                     //                                     REMAINDER, not eax)
                                     //   inc edx                         ; edx = (rand()%40)+1
                                     //   fild dword ptr [esp]            ; load as float
                                     //   fadd qword ptr [0x4ea370]       ; += 79.0 (raw-PE-verified
                                     //                                     this round, sanity-
                                     //                                     checked against 3
                                     //                                     already-known constants)
                                     //   fmul qword ptr [0x4ea200]       ; *= 0.01 (already-known k1)
                                     // Real range [0.80, 1.19], mean ~0.995 -- a MILD ~±20% jitter
                                     // around 1.0, not a wild 0-819x swing. CONDITIONAL on the
                                     // caller's own elevGate flag at the real call site -- THAT part
                                     // of the old reading was correct: elevGate is CONFIRMED always
                                     // 1 at all 8 real call sites across the four `do_the_combat`
                                     // wrappers (Stage 7 Task 9 Wave 2's own audit, no exceptions),
                                     // so "always evaluated" stands as a CONFIRMED reading now, not
                                     // a guess -- corrects the salvage map's blanket "the live
                                     // formulas are RNG-free" claim, which never traced this
                                     // function, in the term-SHAPE direction, not the gate direction
firePower = strength * supportTerm * rngTerm * elevFactor * term2 * term3 * term1
if weaponRangeFlag != 0:
    if weaponRangeClass>1 && attacker.formation==0: firePower *= g_FireEstimateElevScale   // 0.1, confirmed above
    if attackerClass in {1,2} && attacker.formation==0: firePower *= _DAT_004ea350          // 1/3, raw-PE-verified
if attackerClass==5 && attacker.formation==0 && coverMode != 0:
    cover = TerrFxRow(attacker's own hex).Prepared or .Natural
            // Prepared iff FUN_00427900()==0 && OPPONENT.dugInFlags!=0;
            // the main cover term uses SHOOTER.dugInFlags instead.
    term = 1.2 - (cover*50.0 - 50.0)*0.1, clamped to [0.7, 1.3]   // _DAT_004ea2f8=1.2,
                                     // _DAT_004ea358=50.0 (reused twice), g_FireEstimateElevScale
                                     // (0.1, confirmed above); clamp bounds _DAT_004ea330=0.7/
                                     // _DAT_004ea360=1.3 -- BOTH match the literal 0.7/1.3
                                     // already visible in the plain decompiled C, corroborating
                                     // the address mapping independently of the raw-byte read
    firePower *= term
if attacker.supply(+0x9c) == 0: firePower = 0
return min(round(firePower), 0x26ac)   // 9900 -- a clamp, not yet cross-checked against
                                     // combat_DrlAttackSeverity's own severity clamp (0.5)
```

**Remaining precision gaps (Task 10's own port, Commit B):** `weaponRangeFlag`/
`elevGate`/`coverGate`'s own real caller-supplied trigger values were not
traced to a concrete source this round (Task 10 always evaluates every
gated block rather than silently assuming "off" — the same "don't assume
determinism" posture as the RNG term); the long-range accuracy-by-range-band
array (`+0x9c`, 16 columns) stays unported, falling back to the
short-range `+0x5c` "Power" reading in both branches; `supportTerm`'s own
scale/bias constants weren't independently raw-PE-verified this round
(defaulted to a 1.0 no-op, no per-attack defense-count tracking exists in
`BattleState` yet). None of these are silently guessed — each is cited at
its own call site in `rules/combat.cpp`.

### Open/bounded items Task 10 must respect (quality-review consolidation)

The individually-scattered STOP/bounded notes above and elsewhere in the
LIVE family, gathered in one place so Task 10 doesn't have to hunt for
them:

1. **`combat_DrlAttackSeverity`'s cover-gate call-site values** — see "One
   un-widened thread" directly above. Which of `param_5`/`param_6` the
   return-fire round actually passes is not resolved; a raw-disasm pass
   over 2-3 call sites is needed before trusting the exact Prepared-vs-
   Natural condition on that specific round.
2. **`combat_DrlResolveRetreatOrDestroy`'s destroyed-vs-surrendered
   branch selector — RESOLVED (Stage 8, owner report: a surrounded unit
   forced to retreat vanished with no message).** The "occupancy check on
   the attack-from hex" is `FUN_004748a0(g_ComboDefenderHex,
   g_ComboAttackerHex)`, read directly this pass (`re/export/decomp/
   004748a0_FUN_004748a0.c`): a trivial 6-neighbor membership loop over
   `FUN_004747e0` (the same directional-neighbor helper `combat_Drl
   CheckRearAttack`/`combat_DrlFindRetreatHexSearch` already use) — i.e. a
   plain hex-ADJACENCY test, not an occupancy check. `iVar2==1` (adjacent
   — a melee/rear-attack) takes the `g_BattleSurrenderedBySide` branch,
   string_2.txt id 31 ("The brigade had no choice but to surrender."),
   ALWAYS class 3. `iVar2==0` (not adjacent — a ranged/artillery attack)
   takes the `g_BattleDestroyedBySide` branch, string_3.txt id 33 ("That
   unit's men could not take any more.\nThey have all deserted."), class 2
   or 3 by a `side==g_CampaignSideFlag && g_CampaignSideFlag!=g_CurrentPlayer`
   check. Both branches call `FUN_00483e50`, which decides whether the
   human sees the message. The two message-id/title lookups (`DAT_005e0b28`
   → slot `0x1e` → resource id `0x1f`(31); `DAT_005e0b30` → slot `0x20` →
   resource id `0x21`(33); both against `DAT_005e10ac`/title resource id
   `0x17e`(382) "NOTICE") were resolved via `0041a570`'s own
   `FUN_0041cb10(resourceId, slot)` remap table and the RT_STRING blocks
   `id = resourceId/16 + 1` (`string_2.txt`/`string_3.txt`), the same
   `g_ResourceStringCache` (`005e0ab0`) slot-indexing scheme `av.md`'s
   "str-656" section already established (`DAT_005exxxx` symbols in this
   family are cache SLOTS, not the string data itself — Ghidra just failed
   to resolve them to an array index).
   **Audience (#181).** `498d54..498d9b` selects 2 for desertion when the
   unit belongs to the viewer and the opponent is acting, otherwise 3.
   `g_CampaignSideFlag` is the viewer in standalone battles too
   (`4bf856..4bf864` in hotseat, Stage 39 pins §7). The flight checks
   at `4977d7` and `497b84` already use `BattleState::viewerSide()`.
   The screen uses the same value via `campaignSideFlag()`. Against a
   computer, `483ec9..483efd` displays audience 2 only on computer halves
   and `483f55..483f7a` displays 3 only on human halves. Local hotseat
   displays both (`483f81..483fe7`). Thus when a computer attack traps
   your defender, you see its desertion at range but no adjacent surrender
   notice. The combat report has its own setting.
   **NARROWED (review round)**: gated on `AttackResult::defenderTrappedDestroyed`
   (`combat.h`, set from `RetreatResolution::destroyed`; Stage 15 removed the
   attacker twin `attackerTrappedDestroyed`, since `00498990` never removes the
   attacker), NOT on the coarser
   `defenderOutcomeKind`/`attackerOutcomeKind == kSurrenderDestroy`. That
   outcome kind ALSO covers the port's OTHER destroy site
   (`applyCasualtySeverity`'s own `evictUnit` call, casualties alone
   zeroing a unit's men) — reading `combat_DrlApplyCasualtySeverity`
   (`00462a60`) directly shows it only decrements strength/tallies
   casualties, no modal, no board removal of its own, and
   `combat_DrlResolveRetreatOrDestroy` is reached ONLY when a real
   rout/retreat morale check trips (the wrappers' own `piVar10[4]!=0`
   gate) — so there is no RE evidence the original announces a unit
   reduced to 0 men by casualties alone, only the morale-driven trapped
   case. `AttackResult::defenderOutcomeKind`'s own citation is UNCHANGED
   and still correct for the video-clip queue (both destroy origins ARE
   presentation-equivalent there, per av.md's clip table) — only this NEW
   notice needed the finer split, hence the two new dedicated fields
   rather than overloading the existing outcome-kind enum.
   Tests: `engine/tests/battle_screen_test.cpp`, the `[RE
   combat_DrlResolveRetreatOrDestroy/00498be0]` TEST_CASE (adjacent vs
   non-adjacent text selection, both defender- and attacker-side, via the
   new trapped-only fields) and the `[INV]` TEST_CASE right after it
   (ordinary retreat/rout, a plain survivable attack, AND a
   casualties-alone destroy — the third scenario added this round — all
   stay free of the destroy text; the retreat scenario now drains the
   WHOLE modal queue via a small `drainAllModals` helper and asserts an
   exact queue depth, not just the first modal, per the mutation-tooth fix
   below). Mutation-verified by hand, TWICE this round:
   (1) reverting the gate to a bare `defenderOutcomeKind/
   attackerOutcomeKind != CombatOutcomeKind::kNone` (the review's own
   catch — the FIRST-modal-only version of the `[INV]` test let this
   escape, since the spurious destroy text queued BEHIND the retreat
   notice as modal #2) now correctly fails 1 test case / 1 assertion
   (`retreatModals.size()` 3 vs the expected 2);
   (2) reverting the gate to the coarser `== kSurrenderDestroy` (undoing
   this round's narrowing) now correctly fails 1 test case / 1 assertion
   (`silentModals.size()` 2 vs the expected 1, the casualties-alone
   scenario). Both reverts were applied by hand, confirmed to fail
   exactly the intended assertion with the rest of the suite green, then
   restored and confirmed byte-identical before committing.
   **Empirical**: `--grind-unit` (BULL1, defender 2000 "Hunt's Battalion",
   attacker 1015 "Holmes' Brigade", seed 42) reaches a real morale break
   (retreat) on attack 2 in practice, confirming the rules pipeline this
   notice sits downstream of is genuinely live — but the harness halts at
   the FIRST non-`kNone` outcome by design (`attack_grind.cpp`'s own
   `if (defenderBroke || attackerBroke) { ...; break; }`), so it cannot be
   driven on to a genuinely-TRAPPED destroy without hand-placed board
   positions; not cheaply stageable via that CLI. The shell-level notice
   itself is verified at the same tier the pre-existing retreat-notice/
   leader-modal tests already use for this same function (a constructed
   `AttackResult` through `BattleScreen::presentAttackResult` directly),
   since `--grind-unit` never reaches the shell layer at all (it calls
   `resolveAttack` directly, bypassing `BattleScreen` entirely).
3. **`combat_DrlFindRetreatHexSearch`'s 5-direction tie-break order** —
   the recursive retreat-hex search's candidate-direction iteration order
   is shape-read, not verified arm-by-arm. Low risk (ties are rare on a
   real board) but not instruction-confirmed.
4. **`combat_DrlUpdateSupplyPools`'s `param_6`-keyed switch (cases
   1/2/3/4)** — see its own tsv row; the non-`case 4` branches (2 and 3)
   aren't individually characterized, only cited by shape.
5. **`combat_DrlSelectAndReplaceLeader`'s tiered candidate-search
   internals** (`FUN_004636b0`/`004634e0`/`00463390`/`004632a0`/
   `004631d0`/`00462f90`) — the entry point and its terminal "apply"
   step (`FUN_00463600`) are pinned; the individual tiers between them
   are not.

None of these block a first Task 10 pass (each has a pinned, portable
default reading) — they're precision gaps, not shape gaps.

## Stage 6 Task 15 fidelity backlog (grep-able deferred items, Task 10 Commits B-E)

Consolidated here, one place, so the PR write-up and Task 15's own oracle
session don't have to re-derive them from scattered code comments. NONE of
these block Task 10's own port (each has a cited, defensible default) --
they are Task 15's own oracle-comparison and follow-up-RE punch list.

1. **The firePower gate conditions are UN-TRACED, ported as ALWAYS-ON, not
   confirmed** (`rules/combat.cpp`'s `attackFirePowerTotal`). `combat_Drl
   AttackFirePowerTotal`'s own `weaponRangeFlag`/`elevGate`/`coverGate` params
   gate several sub-terms at their REAL call sites -- this port could not trace
   those call sites' actual argument values this pass (the "elided register
   argument" decompiler pattern this whole family exhibits). **Team-lead's own
   correction (2026-07-12, Commit B guardrail follow-up) stands: "always-on" is
   NOT a confirmed reading, it is the OTHER unverified guess from "always-off"**
   -- swapping "assume RNG-free" for "assume every gate fires" was the wrong
   lesson to draw from the RNG-seam finding. If the real conditions are
   genuinely conditional, this port's exact firepower numbers diverge from the
   original in EITHER direction depending on which gate is actually live.
   Needs: a raw-disasm pass over 2-3 real call sites to pin the true trigger
   conditions, not just the formula shape.
   **REFRAME (Stage 7 Task 9 Wave 2 fix round, item #8's own resolution):**
   `elevGate` is now CLOSED -- raw disasm at all 8 real call sites across the
   four `do_the_combat` wrappers (0x465659/0x465952 and the six more sites the
   Wave 2 report's own call-site table lists) shows a literal `1`, no
   exceptions, so "always evaluated" is a CONFIRMED reading for that one gate,
   not a guess. What was actually wrong turned out NOT to be a gate-condition
   question at all -- it was the NOISE TERM'S OWN SHAPE (`rng_RandCrt()/40`,
   an unbounded-feeling 0..819.175 swing) being misread from a decompiler bug
   in `FUN_00466490` itself (see this section's own corrected `rngTerm` line
   and its DO-NOT-TRUST banner, above) -- the actual term is a mild
   `((rand()%40)+80)*0.01` jitter in [0.80,1.19]. That was the real root cause
   of the "casualties seem whacked" owner report (#8), now fixed in
   `rules/combat.cpp`. `weaponRangeFlag`/`coverGate` threading STAYS open (not
   resolved by this fix round) but is confirmed a non-factor for the
   casualty-magnitude complaint specifically -- checked directly against the
   real Radford/Boone dyntrace reconciliation (see this section's own
   reconciliation table, below) using the CORRECTED rngTerm: neither of
   `weaponRangeFlag`'s own two gated conditions (`weaponRange>1`,
   `attackerClass in {1,2}`) fire for either Radford (class 5, weapon Range 0)
   or Boone (class 3, weapon Range 1) regardless of the gate's true value, so
   this specific reconciliation doesn't move whether or not the gate is
   threaded correctly. A future pass should still thread it properly for
   other matchups where it WOULD matter (e.g. a dismounted-formation
   infantry/engineer attacker).

   **Reconciliation, honest framing (corrected, spec-review fix round -- an
   earlier draft of this note overclaimed a digit-exact Radford/Boone
   reproduction that does not hold; see below).** The LOAD-BEARING proof for
   item #8 is the corrected term's own full-roll-range sweep against a
   synthetic Infantry-vs-Specialist matchup (`combat_test.cpp`'s own [RE]
   integration test): casualties land at oracle order-of-magnitude (21-31,
   inside gameplay.md Part 2's 26-73 mutual-melee anchor) across the ENTIRE
   corrected-term roll range (0-39), independently reproduced by the
   reviewer. A DIGIT-EXACT reproduction of the real captured Radford/Boone
   attack (CavBde id 1013 vs Sharpshooters id 2006, result modal Attacker
   Cas 15 / Defender Cas 5) is **NOT derivable from the committed corpus
   alone** -- a first attempt at hand-computing it landed close (14-15 /
   6, depending on the exact roll) using a SUBSTITUTE hex the port's own
   `hexNeighbors` considers adjacent, but that substitution was WRONG (see
   the adjacency-table finding immediately below) and the reviewer's own
   independent sweep with the real captured hex and synthetic terrain
   readings gave 6-9, not 14-15 -- the two attempts don't agree closely
   enough to call this "reproduced," only "same order of magnitude." The
   exact roll/terrain state of that one historical attack isn't recoverable
   from what's committed; treat any specific digit-match claim for THAT
   attack as unverified, not as additional evidence for #8 -- the roll-range
   sweep already carries the burden of proof on its own.

   **THE 6931 ADJACENCY FINDING -- CONFIRMED, Wave-2-blocking, not yet
   fixed (spec-review fix round, bounded check).** Radford's OWN raw
   post-combat roster record (`re/extracted/dyntrace-2026-07-11/
   roster_post.bin`, re-parsed directly this pass: `+0x8c`=6931, AND the
   independent col/row mirror fields `+0x90`/`+0x94` = 69/31, agreeing with
   each other -- not a parse artifact) places it at hex 6931 after its move,
   immediately before the successful melee attack on Boone at hex 7030
   (which stayed put, `+0x8c` unchanged 7030→7030 both dumps). **This port's
   own `hexNeighbors` (`rules/movement.cpp:36-43`) does NOT consider
   (69,31)/(70,30) adjacent** -- but the attack happened for real, so the
   ORIGINAL's own neighbor definition must. Pinned the original's own
   neighbor-computation function, `FUN_004747e0` (`004747e0`), directly --
   a plain 18-int lookup table (`local_48[0..17] = {0,1,1,0,-1,-1, -1,0,1,
   1,1,0, -1,-1,0,1,0,-1}`, no FPU involved, no decompiler-ambiguity risk):
   col-delta = `local_48[dir]` (direction 0-5, parity-independent); row-delta
   = `local_48[dir + (col&1)*6 + 6]` (parity-DEPENDENT, the low bit of the
   COLUMN selecting a different 6-entry sub-table). Reconstructing both
   parities' full 6-direction delta sets and diffing against the port's own
   `hexNeighbors`:

   | | original (FUN_004747e0) | this port's `hexNeighbors` |
   |---|---|---|
   | even col | {(0,-1),(1,0),(1,1),(0,1),(-1,1),(-1,0)} | {(0,-1),(0,1),(1,-1),(1,0),(-1,-1),(-1,0)} |
   | odd col | {(0,-1),(1,-1),(1,0),(0,1),(-1,0),(-1,-1)} | {(0,-1),(0,1),(1,0),(1,1),(-1,0),(-1,1)} |

   The port's EVEN-column delta SET is byte-for-byte the original's ODD-
   column set, and vice versa -- **the port's parity branch is inverted**
   (uses the "odd" formula when col is even and vice versa), which is
   exactly consistent with what put Radford's real, captured, successful
   attack outside the port's own adjacency test: (70,30) is even, and the
   port's own even-column neighbor set is missing the (-1,+1) delta the
   ORIGINAL's even-column set has (the delta that produces (69,31)).
   **Caveat, not yet resolved**: the SET match is confirmed; the per-index
   ORDERING within each 6-slot return (which direction is "slot 0" etc.) has
   NOT been independently verified to swap the same clean way -- anything
   downstream that depends on `hexNeighbors`' own return-index meaning (e.g.
   `combat.h`'s `kOppositeDir` table, the rear-attack facing-history log,
   `findRetreatHex`'s away-from-attacker ordering) needs its own check
   before any fix lands, not just a parity-condition flip. **STOP, not
   fixed this pass** -- this is a foundational hex-topology bug with a
   blast radius far beyond combat (movement, ZOC, LOS, retreat-hex search,
   the AI planner's own neighbor-based helpers all route through the SAME
   `hexNeighbors`) and needs its own scoped task, not a fold-in here. The
   84d3906 exact-adjacency reach fix (Stage 7 Task 9 Wave 2, item C) is
   itself unaffected in its OWN correctness (Range<=1 legitimately needs
   exact adjacency per `combat_DrlCanWeAttack`'s own pinned behavior) but
   inherits whatever wrong/right adjacency `hexNeighbors` produces -- once
   this is fixed, that reach fix's own behavior changes (correctly) with it,
   no code change needed there.

   **NOW FIXED (Stage 7 Task 9, scoped follow-up fix round).** Reconciled all
   three anchors as ONE consistent system rather than flipping a parity
   condition on a guess:
   - **Anchor 1 (rendering, Stage 5 pixel test)**: real. Its OWN conclusion
     ("some fixed half of the columns get the +30 offset") was never in
     doubt; what was wrong was that throwaway, never-committed test
     harness's own uncross-checked LABEL of which physical columns it had
     just observed as "odd" -- a labeling slip, not a rendering bug.
   - **Anchor 2 (this port's game-logic read)**: real and, on this pass,
     DOUBLY confirmed -- `FUN_004747e0` (rear-attack direction, retreat-hex
     search, artillery scatter) AND `FUN_00474650` (the movement pathfinding
     flood-fill `state_ComputeMovePath`/`combat_DrlCanWeAttack` actually
     route combat-reach legality through) share a BYTE-IDENTICAL 18-int
     lookup table. Two independently decompiled call sites, zero FPU/
     decompiler-elision risk, one answer.
   - **Anchor 3 (the real captured attack)**: real, and the SUBSTITUTION
     flagged last pass (asserting 6930 instead of trusting the captured
     6931) is now understood as unnecessary -- 6931 was always the right
     hex, this port's own table just had the wrong parity.
   - **The resolution**: transcribed `FUN_004747e0`'s `local_48` table
     PER-DIRECTION (not just as a set) into `hexNeighbors`
     (`rules/movement.cpp`) and `HexGeometry::absY` (`battle/hex_geometry.h`,
     EVEN columns now get the +30, matching the game-logic table); re-derived
     `kOppositeDir` (`rules/combat.cpp`) as the clean `(d+3)%6` rotation the
     corrected per-index ordering implies, replacing the old non-uniform
     `{1,0,5,4,3,2}` (itself a symptom of having been tuned against the
     wrong table). A NEW permanent `[INV]` test
     (`hex_geometry_test.cpp`, "hexNeighbors and HexGeometry agree on visual
     adjacency") pins the two systems against each other directly --
     mutation-verified: reverting EITHER `HexGeometry::absY`'s parity OR
     `hexNeighbors`' parity branch independently trips 288 of its 1728
     assertions. This is the missing tooth that let the mismatch ship
     undetected through three stages; it's permanent so it can't happen again.
   - **Fallout swept**: every test whose fixture encoded a specific hex
     under the old parity was re-derived against the corrected table (not
     patched to force the old numbers) -- movement flood/shading
     (`movement_test.cpp`, `map_renderer_test.cpp`), retreat-away ordering
     (`combat_test.cpp`'s `findRetreatHex` guard, `combat_harness_test.cpp`
     T6), rear-attack facing (the F2 regression guard), adjacency-based
     reach (the Wave 2 fix's own tests), camera/geometry pins
     (`hex_geometry_test.cpp`, `camera_test.cpp`), and the resupply
     congestion-count fixture (`orders_test.cpp`). The AI planner's
     neighbor-based helpers (`countEnemiesWithinRange`, `bestAdjacentAttackHex`)
     were checked and don't encode parity-sensitive fixtures, so they needed
     no change. Full plain `ctest`: 849/849 passing, zero build warnings.
   - **A second, independent bug surfaced during the fallout sweep and is
     now also fixed**: the BULL1 corpus determinism test
     (`corpus_battle_test.cpp`) bound its "radford" local to whoever occupies
     hex 6834 -- which, per direct re-parse of `BULL1.UDT`, is a DIFFERENT
     unit (id 1004, "Early's Brigade"). Radford's CavBde (id 1013) actually
     starts at hex 6938; its real `.UDT` `movePoints` column is 18, matching
     the dyntrace's own pre-move MP exactly. This mix-up predates this fix
     round and was masked by both units looking similar enough to the old
     (wrong-parity) fixture's needs. Corrected the binding; the real 7-hex,
     straight-down-column-69 path from 6938 to 6931 now matches this file's
     own "Radford's 7-hex move" citation exactly (own re-derivation this
     pass) -- strong independent corroboration that the corrected
     `hexNeighbors` table is right.
   - **Newly surfaced at the time, OUT OF SCOPE for this fix round** (this
     port's own terrain move-cost model summed Radford's real 7-hex path to
     24 MP, not the dyntrace's apparent spend of 10 (18->8) -- a
     hex-topology-INDEPENDENT gap in the terrain Move-field combination
     rule, already flagged above via this file's own "T15 DEFERRED ITEM"
     comment, the `FUN_004149e0`/`FUN_00414b30` Move-field-is-not-a-plain-sum
     finding). **RESOLVED (Stage 10 Tasks 2/2b/3, closes #12).** The "10"
     was never a movement measurement: it came from a TURN-2 dump (one-hex
     move + a melee Attack charge at 7030, whose Grass/class-5/formation-0
     Attack column alone accounts for the whole 18-to-8 drop), captured
     AFTER Radford's real turn-1 approach already happened. The real
     turn-1 route is the 8-step Major Road 6938->6837->...->6832->6831->6931,
     each step costing the road row's `Contig?` value (2) = 16 MP -- well
     inside the real 18, no override needed. The ported `moveCost` (STATIC
     PIN, `orders.md` 2026-09-08: terrain seed -> `[1,19]` gate ->
     road-following `Contig?` replaces the seed -> climb penalty) lands
     Radford at 6931 with `mp == 2` (18-16), matching this real path exactly;
     `corpus_battle_test.cpp`'s three compensating `mp = 30` top-ups are
     gone. See GH #12's Stage 10 closure comment for the full derivation.
   **`attackSeverity`'s own `param_5`/`param_6` cover gate -- RESOLVED (Stage 6
   Task 15 Batch C2, see item 3).** The `weaponRangeFlag`/`elevGate`/`coverGate`
   firepower gates above remain open.
   **PARTIAL fix landed for the return-fire REACH question (Stage 6 Task 15
   Batch C3):** `resolveAttack`'s return-fire round is now gated on the DEFENDER
   being within its OWN weapon reach (hex distance vs the defender's Range) of
   the attacker's hex -- a behavioral range-reach gate that restores artillery
   one-sidedness (a distant artillery attacker takes zero return fire from a
   short-range defender, matching the oracle) while keeping melee mutual. This
   is NOT the full WEAPON.TXT per-distance-band range-accuracy array (`+0x9c`,
   16-col), which stays UNPORTED -- the firepower model still reads a flat
   "Power" column regardless of distance band. That accuracy array is the
   remaining open piece of this item.
   **Deferred consistency item (reach-threshold asymmetry):** the two reach
   checks this port carries use DIFFERENT bounds. `canAttackHex`'s forward
   legality rejects at `dist > range + 1` (reach = `range + 1`, a deliberately
   generous bound -- combat.cpp:110's own citation), while the C3 return-fire
   gate admits at `hexDistance <= max(range, 1)` (no `+1` slack --
   combat.cpp:822-823). Neither is pinned to the original's exact return-reach
   (that stays with the future `+0x9c` accuracy model), so the two are left
   INTENTIONALLY unreconciled rather than forcing a matching `+1` onto the
   return gate on a guess -- flagged so a future accuracy-model pass reconciles
   both against the real per-distance-band data together, not piecemeal.

   > **Superseded by Stage 16 T1 pins (2026-11-20), Q16:** for a Range > 1 attacker
   > (`0048e740`) there is no ordinary return round to gate: the attacker takes casualties only
   > in the counter-battery block (`48effd`/`48f044`), entered after the defending side's "yes"
   > to modal `0x6b` and per defender with Range > 1. The reach gate stays meaningful for melee.

   **`weaponRangeFlag` (`param_4`) gate -- RESOLVED (Wave 5 Task R, 2026-07-23),
   supersedes "remain open" above for THIS gate specifically** (`coverGate`/
   firepower `param_6` was still untouched at this Wave 5 checkpoint; Stage 12
   T3 later ported its mode semantics). Owner playtest: ranged attacks
   (weapon Range>1, e.g. artillery) produced 0-1 casualties while melee stayed
   healthy. Root cause: `rules/combat.cpp`'s prior gate on this block was
   `attacker.formation == 0` alone (no `param_4`/`isReturnFire` reading at
   all) — since `prepareAttackFormation` (`orders.cpp`) faithfully exempts
   Range>1 attackers from auto-reform, EVERY ranged attack sat at formation 0
   forever and took the block's `*0.1` on top of the already-applied `/9`
   mounted-scale (`applyMountedLongRangeScale`) — roughly a 1/90 total
   discount.

   `FUN_004654d0`'s block (`decomp/004654d0_FUN_004654d0.c:51-59`) is only
   ENTERED when `param_4 != 0`. Raw-disasm read of every real call site —
   SIX total, widening the pre-fix five-site table by one that surfaced
   mid-task and forced a retraction (see below):

   | call site | `param_4` | weapon Range at the firer |
   |---|---|---|
   | `0048aba0:70` (defender return-shot onto the attacker) | 1 | 0 (melee wrapper) |
   | `0048aba0:144` (attacker's own forward strike) | 0 | 0 |
   | `0048c510:90` | 1 | 0 (rear-attack wrapper, melee only) |
   | `0048c510:173` | 1 | 0 |
   | `0048dee0:75` (the Range==1 wrapper's only call) | 0 | 1 |
   | `0048e740:76`/`93` (the Range>1 wrapper's two MAIN calls) | 0 | >1 |
   | `0048e740:204` (NESTED duel/counter-fire call, inside the Range>1 wrapper) | **1** | **>1** |

   The first six rows are the originally-tabled set and are exactly what an
   earlier draft of this note (mid-task, now retracted) generalized into
   "`param_4=1` implies Range==0, so the block's `weaponRangeClass>1 -> *0.1`
   sub-branch is provably dead in the original." **That generalization is
   FALSE** — the seventh row, `0048e740:204`, is a real counterexample:

   ```
   if (((DAT_004f9ee4 != 0) &&
       (1 < *(int *)(*(int *)(g_UnitDataTable[*piVar9].unk_0x4 + 100) * 0xdc + 0x8c + g_WeaponTable)))
       && (DAT_004f9ee0 == 0)) {
       ...
       iVar7 = FUN_004654d0(*piVar9,DAT_00519e38,DAT_004f9ee4,1,1);
   ```

   The outer guard reads `*piVar9`'s OWN weapon Range (`+0x8c`, the same
   column this section's own `FUN_004654d0` pin already confirms) and
   requires it `>1`; `*piVar9` is then passed as `param_1` (the firer) of
   this very call with `param_4=1`. So `param_4=1` and firer-Range>1 hold
   SIMULTANEOUSLY here — a real, reachable case in the original where the
   `*0.1` sub-branch WOULD fire (if that Range>1 firer is also at
   formation 0), inside what looks like a nested artillery-duel/counter-fire
   structure (`0048e740_FUN_0048e740.c:196-291`) that is **UNANALYZED**:
   `DAT_004f9ee4`/`DAT_004f9ee0`/`DAT_00519e38`'s exact roles in this block
   were not traced this pass, and are NOT guessed at here — see the
   backlog item below.

   **Fix landed anyway, correctly scoped (SUPERSEDED — see fix round 2
   immediately below):** the "matches the SIX originally-tabled rows exactly"
   framing above, the `!isReturnFire && attackerWeaponRange==0 &&
   attacker.formation==0` gate, and the "*0.1 sub-branch is dead in this port"
   conclusion were all WRONG — spec review caught a real role-assignment
   error (the fix conflated "the defender's return shot" with "not
   `isReturnFire`") before this landed on `main`. Left in place for the RE
   trail rather than deleted; do not port against this paragraph.

   **weaponRangeFlag gate — FIX ROUND 2 (Wave 5 Task R, 2026-07-23, same
   day): the role assignment above was BACKWARDS, re-derived from raw
   objdump disasm, now cross-validated 10/10 with zero exceptions.**
   Spec review traced `DAT_00519e38 = g_AttackingUnitNum` (the OVERALL
   attacker) and the `DAT_00519e30` array (the defender(s)) directly from
   `combat_DrlSetupCombatVariables.c:53`/`26-51`, then cross-checked against
   `FUN_004654d0`/`FUN_00465830`'s OWN bodies (`param_1`/each function's
   first param is always the FIRER — its own weapon/class/supply are what's
   read inside). That flips the fix-round-1 table's own labels: `0048aba0:70`
   is the **DEFENDER's** shot (not "forward"), `0048aba0:144` is the
   **ATTACKER's** own forward strike (not "return-fire"). Re-reading every
   site with firer roles resolved this way, PLUS objdump raw disasm (own
   verification, `objdump -d -M intel --start-address=<fn> --stop-address=
   <next fn> gamefiles/WIN95/Cwg2.exe`, register-level since the decompiler
   elides these functions' own call arguments) for a previously-unread
   SECOND round each of `0048aba0`/`0048c510` run ONLY in HTHCF mode
   (`g_HthcfMode`, set when the order's own subtype is 3 — a rare, still-
   unmodeled attack-order variant) — **CORRECTION (Stage 11 Task 2 pin,
   `orders.md` §1b): "run ONLY in HTHCF mode" describes when this
   investigation FOUND these twelve call sites (while tracing the
   HTHCF/subtype-3 variant), not when the second-exchange BLOCK containing
   them actually fires at runtime.** The "Build task landed" section below
   (Stage 8 W3 fix round) settles that separately, with the OPPOSITE
   practical effect: `0048aba0`'s second exchange is forced to fire
   whenever `g_HthcfMode==0` (an ORDINARY, un-toggled attack) via its own
   `local_14==0 && g_HthcfMode==0` OR-clause, and ~~`0048c510`'s second
   exchange has no `g_HthcfMode` conjunct at all and always fires.~~
   **CORRECTION (Stage 11 T4 spec review, 2026-09-10): `0048c510` DOES carry
   the identical `g_HthcfMode` conjunct at its own true second-exchange gate
   (`0048c510:330`, `local_10==0 && g_HthcfMode==0` — byte-identical in
   shape to `0048aba0:329`; both wrappers also set `DAT_004f4924`/
   `g_HthcfMode` from `param_4==3` at entry, `0048c510:41-42` mirroring
   `0048aba0:42-43`). The "no conjunct" reading below mis-cited a DIFFERENT,
   LATER `local_10` decision (`0048c510:679-691`, a post-skip rout-recheck
   after the exchange has already run, not the exchange gate itself) — see
   the "Build task landed" section's own corrected bullet for the full
   re-read.** The port rule is UNCHANGED by this correction — an ordinary,
   un-toggled attack still has `g_HthcfMode==0`, which still forces
   `0048c510`'s second exchange to fire via the SAME OR-clause shape
   `0048aba0` uses, so `secondExchangeFires` stays unconditional for both
   wrappers; only the stated RATIONALE for `0048c510` was wrong. Since
   `secondExchangeFires` is ported unconditional for melee/rear (that same
   section's own conclusion), these twelve rows' "HTHCF, non-rear"/"HTHCF,
   REAR" context labels describe the call sites the way this sub-section's
   own read reached them — they do NOT mean the calls are exclusive to a
   Charge/HTHCF attack. Every ordinary melee/rear attack this port resolves
   reaches this exact SAME second round of calls too (subtype 3 is one way
   in, but not the only way the second exchange fires). Now that Stage 11
   Task 2 has pinned Charge/HTHCF end to end (`orders.md` §1b): subtype 3
   IS the Charge order (`input_ApplyAttackCommand`'s `payload[2]==3`,
   `0044d2b0:23-32`), so "a rare, still-unmodeled attack-order variant" is
   itself now stale — it is modeled, Stage 11. — this round calls
   `FUN_00465830`, NOT `FUN_004654d0`, but `00465830_FUN_00465830.c:40-47`
   carries the
   IDENTICAL `param_3`-gated block (own constants, own structure, same
   `_g_FireEstimateElevScale`/`_DAT_004ea350`) — TWELVE real call sites
   (eleven fit the rule with zero exceptions; `0048e740:204` is the one
   documented deliberate exclusion), zero
   exceptions to ONE rule:

   | call site | role | context | gate value |
   |---|---|---|---|
   | `0048aba0:70` | defender's shot | round 1, non-rear | 1 |
   | `0048aba0:144` | attacker's shot | round 1, non-rear | 0 |
   | `0048c510:90` | attacker's shot | round 1, REAR | 1 |
   | `0048c510:173` | defender's shot | round 1, REAR | 1 |
   | `0048dee0:75` | attacker's shot | Range==1 wrapper, no return round | 0 |
   | `0048e740:76` | defender's shot | Range>1 wrapper, ordinary return | 0 |
   | `0048e740:93` | attacker's shot | Range>1 wrapper, main | 0 |
   | `0048e740:204` | Range>1 defender's shot | NESTED duel call (excluded, see below) | 1 |
   | `0048aba0` round 2 (objdump `0x48b94a`) | defender's shot | HTHCF, non-rear | 1 |
   | `0048aba0` round 2 (objdump `0x48bbe4`) | attacker's shot | HTHCF, non-rear | 0 |
   | `0048c510` round 2 (objdump `0x48d385`) | attacker's shot | HTHCF, REAR | 1 |
   | `0048c510` round 2 (objdump `0x48d6a5`) | defender's shot | HTHCF, REAR | 1 |

   > **Superseded by Stage 16 T1 pins (2026-11-20), Q7:** the claim above that every ordinary melee reaches
   > the second round is reversed. `[0x519e48]` is the attacker's outcome, and the force branch at `48b6a3` sends the attacker to `00498990(0)`
   > with **no** exchange 2; exchange 2 (`48b913` / `48d2b4`) runs only for a Charge whose
   > attacker's outcome is 0 and whose target hex is still occupied. The four "round 2" rows are
   > Charge-only.

   (Twelve rows: the `0048e740:204` nested call is the one deliberate
   exception, discussed on its own below — the OTHER eleven fit a single
   rule perfectly.) Also grepped (Issue 1, spec review): FOUR more
   `FUN_004654d0` callers outside the four wrappers — `FUN_00464760:52`,
   `FUN_00463f20:73`, `FUN_00465420:18`, `FUN_00464330:79` — each a
   morale/retreat-threshold ESTIMATE helper (not a casualty-applying round)
   with a literal `param_4=0`, consistent with the rule below and not
   independently traced further.

   **The rule** (excluding the `0048e740:204` nested call): `param_4=1` iff
   the OVERALL attacking unit's own weapon Range==0 AND (this shot is the
   DEFENDER's return fire OR this shot happens during a REAR attack).
   `rules/combat.cpp`'s corrected gate: `overallAttackerRange==0 &&
   (isReturnFire || rearAttack)`. `overallAttackerRange` needs its own read
   (not just `attackerWeaponRange`) because a return-fire call puts the
   DEFENDER — now the shooter — in the `attacker` parameter slot;
   `attackerWeaponRange` there is the defender's OWN weapon, not the
   original attacker's. `defenderIdx` holds the original attacker's index
   during a return-fire call (`resolveAttack`'s own real calling convention,
   `attackFirePowerTotal(state, shooterIdx, attackerIdx, ...)`) — read via
   `state.units[defenderIdx]` when `isReturnFire`. The ranged-side fix (a
   Range>1 ATTACKER never eats this block) is UNCHANGED by fix round 2: for
   a forward Range>1 attack, `overallAttackerRange` reads the real attacker's
   own Range directly and is `>0`, so the gate is false regardless of
   `rearAttack`.

   **The `weaponRangeClass>1 -> *0.1` sub-branch is RESTORED** (fix round 1
   deleted it as dead-in-the-port; that was wrong under the corrected gate).
   It's genuinely reachable: a Range>1 unit (e.g. dug-in artillery) forced to
   defend against a melee (Range==0) assault fires its return shot through
   this SAME gate, with ITS OWN weapon Range and formation — the gate's
   `overallAttackerRange==0` requirement is about the OVERALL attacker, not
   the current firer, so a Range>1 DEFENDER can still trigger the `*0.1` on
   its own return shot. `combat_test.cpp`'s own dedicated test proves this
   (an artillery-class defender's return shot in a melee gets `*0.1`).

   **Resolves the OLD note's "provably dead in the original" retraction
   more precisely, and corrects Issue 3 (a separate, pre-existing
   `combat.cpp` comment near `resolveAttack`'s own return-fire call site had
   cited `0048e740:204` for kRangedMutual's ORDINARY return-fire round — that
   citation was WRONG, now fixed to `0048e740:76`):** the port's
   `firePowerCore` DOES model `0048e740`'s ordinary defender-return-shot call
   (`0048e740:76`) — it's exactly the `kRangedMutual` return-fire call
   `resolveAttack` already makes (`useReturnFireFormula=false` there, since
   `0048e740` reuses `FUN_004654d0`'s shape even for its return round, unlike
   `0048aba0`/`0048c510`). What the port does NOT model is the SEPARATE,
   NESTED `0048e740:204` call — see backlog item 15 below, corrected to match.

   > **Superseded by Stage 16 T1 pins (2026-11-20), Q16:** `0048e740:76` (`48e9a3`) is a dead
   > store: its result in `0x519e60+4i` is never read, though each call draws one `rand()`. It
   > is not a return round, so the port's `kRangedMutual` return round models nothing in the
   > original; the nested `:204` call (`48ee24`) is the only defender fire at the attacker.

   Regression coverage (`combat_test.cpp`, Wave 5 Task R fix round 2): five
   dedicated tests — an ordinary (non-rear) forward melee strike gets NO
   discount; a rear-attack forward strike DOES; the defender's return shot
   in a melee DOES (unconditionally); a defender's return shot against a
   Range>1 overall attack does NOT (guards the `overallAttackerRange`
   ternary); a Range>1 defender's return shot in a melee DOES get the
   restored `*0.1`. Plus re-derived expected values in FIVE pre-existing
   tests that had silently baked in one bug shape or another (the
   hand-computed vector test, the HandtoHand-column test, the mounted-`/9`
   counterfactual test — adjusted to keep isolating its OWN axis rather than
   spuriously tripping this gate — the damaged-attacker test, and the
   real-corpus Infantry-vs-Specialist integration test, whose own historical
   cross-roll sweep claim is now flagged superseded rather than re-verified).
   Mutation-tested: reverting to fix round 1's gate breaks 7 tests; dropping
   the `rearAttack` disjunct breaks the rear-attack test; dropping the
   `overallAttackerRange`/`defenderIdx` ternary breaks both the Range>1-
   return-fire-no-discount test and the artillery-defender-`*0.1` test.

2. **RESOLVED (Stage 6 Task 15 Batch C1) -- weaponTypeFlag was a FABRICATION;
   deleted.** The prior worry was that `attackSeverity`'s `param_4`-gated
   `*1.25`/`*1.5` multipliers might be INVERTED. A raw-disasm probe over the
   machine bytes settled it differently and more decisively: `param_4` is NOT
   weapon-derived at all. It is the VICTIM's roster field `+0xac`, a per-unit
   STATE code (0=active, 2=retreated, 3=killed, 5=destroyed), loaded plainly
   (`mov eax,[ecx+0xac]` at `0x495fd8`/`0x496024`, pushed as `param_4` at
   `0x48ae83`; all 12 `call 0x462700` sites pass the victim's `+0xac`). Nothing
   writes `+0xac==1`, and `+0xac` is not a UDT column, so it is 0 at battle
   start -- the original's `if(param_4==1) *1.25` and (victim-already-state-2-
   only) `*1.5` are DORMANT in normal play. The port had INVENTED a Range-
   derived flag (melee->0/medium->1/long->2) firing those multipliers on every
   ranged attack -- pure casualty inflation with no original basis. Deleted from
   `attackSeverity` (`rules/combat.cpp`). The class/range multipliers that
   remain (`*1.1` defender-long-range + attacker inf/cav; `*1.25` attacker
   class-3; `*1.5` both-long-range) ARE genuinely recovered (this section's
   FUN_00462700 pseudocode, lines 1965/1968/1969) and kept.
3. **RESOLVED (Stage 6 Task 15 Batch C2) -- the cover gate now selects Prepared
   per round.** A raw-disasm probe pinned FUN_00462700's cover gate
   (`param_5==0 && param_6==0 && victim.dugIn` -> Prepared) at both rounds'
   call sites: the MAIN/forward round (defender is the victim) passes `param_5=0
   && param_6=0` at all 6 sites (incl. `0048e740` where `ebx` is `xor ebx,ebx`
   = 0), so a dug-in defender gets Prepared cover; the RETURN-FIRE round
   (attacker is the victim) passes `param_5=1` at all 4 sites, forcing Natural.
   `attackSeverity` now takes a `preparedCoverEligible` param (true = main
   round) and selects Prepared iff eligible AND `victim.dugIn`. The prior port
   forced Natural on BOTH rounds, under-protecting (over-killing) dug-in
   defenders. This closes the "un-widened thread" for the SEVERITY cover gate
   specifically (the firepower-side gates in item 1 remain open).
4. **RESOLVED (Stage 44, #45) -- FLEE mode's driver.** It is roster `+0xe4`/`+0xe8` and the
   half-start sweep `00497f60`, which runs `00497760`; see the "Stage 44 resolution" paragraph above
   "FLEE mode — BOUNDED DEAD END". `BattleUnit::fleeing` is retired (lane B); the port's state is
   `fleeMode` / `fleeTargetHexId` and the flight is `rules/rout_flight.cpp`.
5. **"Morale/VPs" row -- CORRECTED (Task 10 polish round): the previous
   note in this slot had the CR number AND the address backwards.** Read
   directly off `re/export/decomp/00492130_combat_DrlDoCombatRule.c`'s own
   `switch` body this pass (not re-derived from the pre-Task-10 CR enum
   table by number alone, the mistake that produced the wrong prior
   reading):
   - **CR `0x1a`** (`CR_ATTACKER_UPDATE_GLOBAL_MORALE`, case body at line
     204) calls `FUN_0046a660(...)` and updates both global morale change
     and a separate weighted counter (state.md, VictoryWeightP1). The live
     wrappers dispatch only `{1,2,3,0x18,0x1c,0x1d}` (Task 10 dig), so
     neither 0x1a nor its defender counterpart 0x1b contributes to this row.
   - **CR `0x1c`** calls `00467860(unitIdx)` to update per-unit morale at
     roster offset `+0x7c` (see the next section). The live combat VP
     writer is `00462190` (state.md, VP accrual mechanism).

### CR 0x1c/0x1d dispatch topology + `FUN_00467860` full unpack (Stage 8 Task 2, issue #16 RE-verify)

Issue #16's investigated root cause (a unit attacked repeatedly shrinks
forever but never routs, modal Morale row 0/0) named CR 0x1c/0x1d as an
attacker/defender PAIR dispatched "after every attack," equated
`FUN_00467860` with `fireEstimateForOwnUnit`/`00465b50`, and left the
write-back clamp, the unitIdx-selection semantics, the dispatch ordering,
and `FUN_00467860`'s own terms (elevation, weapon-table, strength-ratio) as
unverified. This pass raw-read the dispatcher, both wrapper-side dispatch
mechanisms, and `FUN_00467860`'s full body, and raw-PE-verified every
numeric constant it touches. Two of the issue's own claims do not survive
contact with the bytes -- both corrections below, not silently blended in.

**(a) CR 0x1c and CR 0x1d are the IDENTICAL operation -- there is no
attacker/defender distinction in the dispatcher itself.** Read directly off
`combat_DrlDoCombatRule`'s switch body (`00492130:242-264`): both cases run
`uVar5 = FUN_00467860(param_2); *(undefined4*)(g_UnitDataTable[param_2]
.unk_0x4+0x78) = uVar5;` -- byte-identical code, only the enter-trace debug
string differs. The write-back is an UNCONDITIONAL plain store at the CR
dispatch site (no clamp there); the `[1,99]` clamp lives entirely inside
`combat_DrlRecomputeUnitMorale` (`FUN_00467860`)'s own tail (two compares,
`00467860:58-63`). `unk_0x4+0x78` is the same `+4` `unk_0x4`-relative
translation this file already established (item 5 above, and the "Roster
live-field map" section) -- absolute roster `+0x7c`, `.UDT` col 9, `stat9`.
So "which unit gets refreshed" is determined ENTIRELY by which unitIdx the
CALLER happens to pass as `param_2` -- the `CR_ATTACKER_UPDATE_UNIT_MORALE`/
`CR_DEFENDER_UPDATE_UNIT_MORALE` names are debug-log labels for two
call-sites, not two behaviors.

**(b) In practice, CR 0x1c and CR 0x1d are NOT a matched pair -- 0x1c
refreshes BOTH the attacker and every defender directly; 0x1d's only
live-reachable path ALSO only ever targets defenders.** Full-body reads of
all four `do_the_combat` wrappers plus objdump verification:

- **CR 0x1c** is dispatched EXPLICITLY, with full visible args, at multiple
  points in every wrapper: once for the single attacker
  (`combat_DrlDoCombatRule(0x1c, g_ComboAttackerUnit, ...)`, e.g.
  `0048aba0:121/354/478/714`) and once per defender in an explicit loop over
  `g_ComboDefenderUnits[]` (`combat_DrlDoCombatRule(0x1c, *piVar10, ...)`,
  e.g. `0048aba0:213/576`). Both the attacker-call and the defender-loop
  recur at multiple points per wrapper invocation (after the main round's
  casualty application, again after the return-fire/second round's, and
  again in the final post-resolution cleanup pass right before
  `input_SelectUnitAndSync` hands off to the result UI -- this LAST call is
  the one most likely feeding the combat-result modal's Morale row).
- **CR 0x1d** is reached from exactly ONE class of call site in the entire
  decompiled corpus: `combat_DrlLoopThroughDefendersWithRule` (`FUN_00496e00`,
  now named/promoted -- see its own `combat.tsv` row), which loops the SAME
  per-hex `g_ComboDefenderUnits[]` array and dispatches whatever CR number
  the caller gave it once per defender. **CORRECTED (Stage 8 Task 2 fix
  round, spec review): NOT all 13 real call sites to this helper push
  `0x1d`.** 13 total call sites exist; **11** of them sit inside the four
  live `do_the_combat` wrappers (`0048aba0`x4, `0048c510`x4, `0048dee0`x2,
  `0048e740`x1) and render as bare zero-visible-arg calls in the decompile
  (dropped args) -- objdump-reconfirmed this round, all 11 push `0x1d`. The
  other **2** sites are inside `combat_DrlTakeEffectOfBeingShot`
  (`00493a80:155-156`) and push `0x15`/`0x17` instead, NOT `0x1d` (see the
  "Independent cross-check" section's own corrected banner, above) -- but
  those 2 sites don't matter for THIS section's own conclusion, since
  `combat_DrlTakeEffectOfBeingShot` is dead on the live path regardless (see
  the bullet below). So CR 0x1d, on every path that can actually fire, still
  only ever targets a defender, never the attacker.
- There IS one direct, fully-visible `combat_DrlDoCombatRule(0x1d, param_2,
  ...)` call elsewhere, inside `combat_DrlTakeEffectOfBeingShot`
  (`00493a80:165`) -- but that function is itself DEAD on the live attack
  path (this file's own "Independent cross-check" section already
  established none of the four live wrappers ever call it; it's only
  reachable via CR 7/0xc, which are not in the dispatched `{1,2,3,0x18,
  0x1c,0x1d}` set). Even setting reachability aside, that call site is
  gated behind `DAT_004f9eac!=0 && FUN_00494320(param_2)==7` (the shot
  unit's own UNITTYPE class == 7, Artillery, per this file's own
  class-number legend) and sits inside an artillery-specific forced-retreat
  block (clears `unk_0x9c+0x14..0x17`, dispatches CR 0x19, then 0x1d, then
  immediately calls `combat_DrlGetRetreatHex` and relocates/destroys the
  unit) -- i.e. even if it WERE live, it would not be a general "defender
  morale refresh," it would be one step inside an artillery-only
  redeployment routine.

  **Net correction to issue #16's premise:** the real "refresh morale after
  every attack" mechanic is carried entirely by CR 0x1c's own explicit
  attacker + per-defender dispatch (and echoed, redundantly but harmlessly
  since the operation is idempotent, by CR 0x1d's per-defender dispatch via
  the loop helper) -- NOT by a matched attacker/defender CR-0x1c/0x1d pair.
  For the port, a single "refresh this unit's stat9" call, invoked once for
  the attacker and once per defender per round, reproduces the real
  mechanic; modeling CR 0x1c and 0x1d as textually distinct rules is not
  necessary and would be over-fitting the debug-label names.

**(c) Ordering relative to casualties and the rout/retreat check --
CORRECTED to be wrapper-accurate (Stage 8 Task 2 fix round, spec review).**
The DEFENDER half of the pattern is as originally stated and holds in every
wrapper: casualties are computed first (the `combat_DrlAttackSeverity`/
`combat_DrlApplyCasualtySeverity` pair, this file's "Live combat formula
family" section), THEN CR 0x1c is dispatched once per defender, THEN that
round's rout/retreat checks run (`combat_DrlRoutCheck`/
`combat_DrlRetreatCheck`, `FUN_00463df0`/`FUN_00463f20`) reading the
JUST-REFRESHED defender `stat9` directly (their own "any of unit's own
`+0x74`/`+0x70`/`+0x78`" trivially-broken gate translates to roster
`+0x78`/`+0x74`/`+0x7c` = stat8/stat7/**stat9**, this file's existing
citation). **The ATTACKER half does NOT hold in every wrapper -- `0048aba0`
interleaves the attacker's own CR 0x1c per round (before that round's own
rout/retreat checks, as originally written), but `0048dee0` does not: its
ONLY attacker CR-0x1c call (`0048dee0:193`) sits in the final
post-resolution cleanup pass, strictly AFTER both the rout-check loop
(:136-155) and the retreat-check loop (:159-185; :156-158 are its
immediate prep statements) have already resolved.**
This is harmless, not a live bug: both `combat_DrlRoutCheck` and
`combat_DrlRetreatCheck` take `(defenderUnit, attackerUnit)` and read the
stat8/stat7/stat9`<2` escape-hatch off `param_1` ONLY (`00463df0`'s own
`combat_DrlBuildLeaderInfluenceBlock(param_1)`/stat reads;
`00463f20:22-24`'s own three-stat compare) -- neither check ever reads the
attacker's own `stat9`, so the attacker's CR-0x1c timing genuinely does not
affect any live outcome in the original. One earlier CR-0x1d-via-loop-helper
call in `0048aba0` (line 76) fires BEFORE that round's own casualties are
applied -- a stale pre-casualty echo whose result gets overwritten by the
later post-casualty CR-0x1c calls before any rout check reads it, so it does
not change the port-relevant ordering either.

**Port implication:** the port's own "refresh attacker stat9 once per round,
before that round's outcome check" placement (PORT-RULE below) is a SAFE
SIMPLIFICATION, not a literal port of any one wrapper's own attacker timing
-- the original's own timing for the attacker is inconsistent across
wrappers and provably inconsequential (nothing ever gates on the attacker's
own `stat9` in that window). Do not later "correct" the port toward
`0048dee0`'s own late-attacker-refresh timing on the theory that it's more
faithful -- there is no attacker-stat9-reading gate in the original for it
to be faithful TO.

**(d) All four live wrappers dispatch CR 0x1c** (`0048aba0`/`0048c510`/
`0048dee0`/`0048e740` all contain explicit `combat_DrlDoCombatRule(0x1c,
...)` call sites) -- the mechanic is not melee/rear/ranged-specific.

**(e) `FUN_00467860` is NOT `fireEstimateForOwnUnit`/`00465b50` -- corrects
orders.md's prior "==" claim.** Full side-by-side read: `00465b50`
(`combat_FireEstimateForOwnUnit`) is opponent-DEPENDENT -- it reads the
global `g_DefendingUnitNum`, calls `combat_FireEstimateElevationFactor`
against that REAL enemy's hex, dispatches on weapon range-class to a
melee-vs-ranged firepower core (`FUN_00466350`), and applies mount/HQ-escort
bonuses; it takes no defender parameter because it reads the global
directly, and it produces the UI's on-demand "FP-estimate" panel number.
`FUN_00467860` (renamed `combat_DrlRecomputeUnitMorale`, single `unitIdx`
param, no defender argument anywhere in its body, no call to
`combat_FireEstimateElevationFactor` or any other elevation function) is
opponent-INDEPENDENT: it recomputes a persisted per-unit morale/readiness
scalar from the unit's OWN stat cluster, terrain support, combat history,
and leader quality. These are two distinct, unrelated formulas that happen
to share a `[[0 or 1],99]`-ish clamp shape -- not the same function, not a
wrapper, not a twin. `orders.md`'s `+0x7c` row is corrected to point here.

**`combat_DrlRecomputeUnitMorale` (`FUN_00467860`) full term table** (every
numeric constant raw-PE-verified this pass, one-off PE section-table
reader, `re/scripts`, not committed per convention):

| term | source | coefficient (raw-PE) |
|---|---|---|
| stat11 | roster `+0x88` (`.UDT` col 11) | `2.0` (`004ea1c0`) |
| stat10 | roster `+0x84` (`.UDT` col 10) | `1.5` (`004ea258`) |
| stat8 | roster `+0x78` (`.UDT` col 8) | `2.5` (`004ea398`) |
| leader-blend | `combat_DrlBuildLeaderInfluenceBlock(unitIdx)`'s own `+0x68` slot | `1.5` (`004ea258`, reused) |
| stat7 | roster `+0x74` (`.UDT` col 7) | `2.5` (`004ea398`, reused) |

The five terms above are summed, multiplied by the weighted-average
constant `0.1` (`004ea1c8`), and rounded -- **the five coefficients sum to
exactly `10.0`**, i.e. this term is a clean weighted average
(`0.20*stat11 + 0.15*stat10 + 0.25*stat8 + 0.15*leaderBlend + 0.25*stat7`),
not a coincidental sum. That weighted average then has three more terms
applied:

- **minus** `round((1.0 - strength/origMen) * 25.0)` (`004ea208`=`1.0`,
  `004ea3a8`=`25.0`) -- the attrition term: as a unit's current `strength`
  falls below its `origMen` baseline, this SUBTRACTS more from the final
  score. This is the mechanism issue #16 needs -- repeated casualties drive
  `stat9` down over time, exactly as the escape-hatch rout gate
  (`stat9<2`) requires.
- **plus** `state_BuildTerrainEffects(unit)`'s own `+0x38` field -- this is
  **`TerrFxRow::morale`, TERRFX.TXT column 16 "Morale"**
  (`gamedata/terrfx.h`, already pinned and ALREADY PORTED by Stage 7 Wave 8
  Task H for the AI's defensive-value scorers) -- no new RE or new gamedata
  needed for this term; the port can read the same `TerrFxRow` it already
  loads.
- **plus** `round(historyStat * 0.2)` (`004ea1d8`=`0.2`, the SAME constant
  the "Live combat formula family" section's `combat_DrlCalcAttackNumber`
  already reuses) where `historyStat` is roster `unk_0xd4+4`, the same
  accumulator CR 0x18/0x19 (`CR_*_UPDATE_HISTORY_STAT`) increment -- a live,
  already-tracked roster field, no gap.
- **plus** `g_WeaponTable[weaponId].+0x64` (100 decimal, NOT the `+0x8c`
  range-class column) -- a genuinely NEW weapon-table column, added
  UNSCALED. Not corpus-named against `WEAPON.TXT`'s own header this pass
  (bounded, bookkept below); its org-level twin (next paragraph) uses the
  SAME column the SAME way, corroborating it's a real, intentional term and
  not a decompiler artifact.

> **NAMED (Stage 8 W2-E, 2026-07-26): this is `WEAPON.TXT` column 8, "Morale
> effect"** (`iso/CWG2DATA/SPREAD/WEAPON.TXT:1`'s own header row).
> `loader_ReadWeaponTable`'s (`00406960`) own token-walk case 7 writes it to
> weapon record `+0x64` (`param_1[0x19]`, confirmed against this function's
> own `param_1 = param_1 + 0x37` row-advance = the same `0xdc`-byte/`0x37`-
> dword stride already pinned above) -- independently corroborated by
> `combat_DrlRecomputeUnitMorale`'s (`00467860`) own read at that exact
> offset (raw-disasm: `*(int*)(*(int*)(roster.unk_0x4+0x64)*0xdc+100+
> g_WeaponTable)` -- the roster's OWN `weaponId` field happens to also sit
> at a `+0x64`-relative offset in a DIFFERENT struct, dereferenced first to
> reach `g_WeaponTable`, an offset-number coincidence between two unrelated
> structs, not a self-reference). Corpus distribution: -4..+4, median 0;
> common/obsolete infantry small arms reliably -1..-4 (the Farmer Musket's
> own -4, the US1822/1842/Palmetto "Common" tier's own -3); standard rifles
> 0; rare late-war upgrades +1..+4. Ported via `rules::weaponIntCol` (this
> file's own existing `WEAPON.TXT`-by-header-name reader, already used by
> every other weapon-table read in `combat.cpp`) -- `weaponTerm =
> weaponIntCol(unit, weapons, "Morale effect", 0)`, RAW/UNSCALED, matching
> the original's own direct add with no round/gate. No longer an
> approximation.

Final: `clamp(1, 99, weightedAvg - attritionTerm + terrainMorale +
historyTerm + weaponTerm)`.

**The two symbol names Ghidra shows inside this function --
`g_FireEstimateElevScale` (`004ea1c8`=`0.1`) and `g_FireEstimateElevBias`
(`004ea208`=`1.0`) -- are a Ghidra symbol-overlap artifact, NOT an elevation
dependency.** This function calls no elevation function and reads no
hex/map elevation field anywhere in its body; the values are simply the
SAME `0.1`/`1.0` doubles `combat_FireEstimateElevationFactor` (`004664c0`)
uses for an unrelated purpose, reused here as a generic weighted-average
scale and a generic `(1.0 - ratio)` bias. **STOP-condition resolved: no
elevation-grid dependency exists in this formula.** (Confirmed twice over --
see the org-level twin's identical `0.1` scale at a wholly separate address,
next.)

**Org-level twin, `combat_DrlRecomputeOrgMorale` (`FUN_004aea40`,
database.c) -- independent corroboration of the whole formula shape.**
Same 5-coefficient structure, raw-PE-confirmed IDENTICAL constants at
different addresses (`2.0`/`1.5`/`2.5`/`1.5`/`2.5` scaled by `0.1`, at
`004ea5c0`/`b8`/`b0`/`b8`/`b0`/`c8`), reading `g_OrgTable`'s own
`+0x78`/`+0x7c`/`+0x70`/`+0x6c` stat quad and `g_LeaderTable[org's own
leaderId at +0x68]`'s own `+0x68`, plus the SAME `g_WeaponTable[+0x64]`
column (indexed via the org's own weaponId at `+0x60`) -- but its attrition
term is a hardcoded `round(0,0)=0` no-op (orgs have no strength/origMen
pair). No live caller chased this pass (org-level morale display/
consumption is out of Task 2's scope) -- flagged for whoever surfaces
org-level morale next.

**Leader-blend term (`combat_DrlBuildLeaderInfluenceBlock`, `FUN_0044aed0`,
unitsel.c, RETAGGED input->combat and promoted this pass) -- open residual,
bounded, not a data gap.** Builds a 40-dword blended leader-stat snapshot
(base-copy of `g_LeaderTable[unit's own leaderIdx]`, optionally overwritten
by the unit's org's own designated leader, optionally further blended with
one or two adjacent units' own leaders per an echelon-neighbor count),
clamping three parallel output slots (`+0x68`/`+0x6c`/`+0x70`) to `[1,99]`
each. `combat_DrlRecomputeUnitMorale` reads the `+0x68` slot; the rest/
dig-in cap `FUN_00466640` (orders.md's own citation) separately reads the
`+0x6c` slot. Which `g_LeaderTable` column each of the three corresponds to
(before blending) is NOT individually named this pass -- `g_LeaderTable` is
fully loaded gamedata already (no missing subsystem), this is a bounded
"which column" naming gap, safe to defer past Task 3.

> **UPDATE (Stage 8 W2-D, 2026-07-26): the slot->column naming gap is
> RESOLVED for structural purposes (the semantic identity of each column --
> influence vs. organization vs. loyalty -- stays open).** Direct read of
> `0044aed0`'s own body (`re/export/decomp/
> 0044aed0_combat_DrlBuildLeaderInfluenceBlock.c`): the base-copy is a
> straight 0x28-dword (40-dword) positional loop copy of ONE
> `g_LeaderTable` record (indexed by the roster's own per-unit leader-index
> field, `unk_0x4+0x6c` = absolute roster `+0x70`, inside `re/types.h`'s
> still-unnamed `unk_0x4[0x88]` blob -- the same value this port's
> `UnitRecord::leaderId`/`BattleUnit::leaderIdx` already carry, NOT the
> leader RECORD's own internal `+0x6c` slot two paragraphs up) into a
> 40-dword scratch buffer -- no reordering. `combat_DrlCalcAttackNumber`
> (`00464f70:29-31`) independently corroborates this by reading
> `combat_DrlBuildLeaderInfluenceBlock(unitIdx)+0x70` directly. Since
> `ldr.md`'s own 19-field `.LDR` schema has `id` (1 dword) + two
> variable-length strings (`name`/`unitName`) + `u3`/`branchId`/`rankId` (3
> dwords) BEFORE the triad (fields 0-5), and those fields must occupy
> exactly dwords 0-25 of the 0xa0-byte in-memory record for the triad
> (fields 6/7/8) to land at dwords 26/27/28 (`+0x68`/`+0x6c`/`+0x70`) as
> observed, the slot mapping is: `+0x68`->`u6` (field 6), `+0x6c`->`u7`
> (field 7), `+0x70`->`u8` (field 8) -- by POSITION, not by re-deriving
> which physical attribute each column represents. `gamedata::LeaderRecord`
> now carries `u6`/`u7`/`u8` (roster.h/.cpp); `LeaderState` copies them
> through at `buildBattleState` time (battle_state.h/.cpp). `combat.cpp`'s
> `leaderInfluenceValue` reads `u6` for `refreshUnitMorale`'s `+0x68`
> consumer and `u8` for `calcAttackNumber`/`routCheck`'s `+0x70` consumer
> (`LeaderInfluenceSlot` parameter, combat.h's own citation has the full
> trail) -- REAL data, replacing the prior `LeaderState::health`-based
> stand-in. `u7`'s own `+0x6c` slot now has TWO live port-side consumers:
> `statDamageSuccessProbability`'s difficulty-2 arm (Stage 8 W3) and, as of
> Stage 9 Task 10, the rest/dig-in cap `FUN_00466640`
> (`combat_DrlRestDigInLeaderStrengthCap`, `orders::applyRestDigInCap` --
> orders.md's own citation has the full pin), its ORIGINAL, first-in-the-
> binary reader, now ported too.
>
> **Still APPROXIMATED, not fabricated:** the attached-org wholesale
> override (gated on roster `unk_0xc0`, `re/types.h`'s unnamed
> `unk_0xc0[0x10]` blob -- its own "attached org id" semantics have never
> been RE'd to an address-level standard, and bridging it to this port's
> `UnitRecord::orgNodeId` would be an unverified guess, not a citation) and
> the echelon-neighbor blend (gated on roster `unk_0xd4+8`/`+0xc` counts
> this port doesn't track, needing a new adjacency hex scan). Both are
> real, confirmed mechanisms in `0044aed0`'s own body (this section's first
> paragraph) -- left unported and explicitly disclosed here rather than
> silently dropped or guessed at.

**PORT-RULE for Task 3:** call a NEW port-side function (NOT
`fireEstimateForOwnUnit` -- see the correction above) that replicates
`combat_DrlRecomputeUnitMorale`'s own terms -- weighted stat7/8/10/11
average + leader-blend term (may start as a documented approximation until
the leader-blend port lands) + `TerrFxRow::morale` (already available) +
historyStat term (already tracked) + the still-unnamed weapon-table `+0x64`
term (may start as a documented `0`-omitted TODO) - attrition term (the
load-bearing piece for issue #16), clamp `[1,99]`, and write the result to
`stat9`. Call it ONCE for the attacker and ONCE per defender, in each
round, immediately AFTER that round's casualty application
(`applyCasualtySeverity`) and BEFORE that round's rout/retreat-outcome
check (`resolveMoraleOutcome`/`retreatCheck`) -- this ordering is what makes
the escape-hatch gate see fresh post-casualty `stat9` values. A single
"refresh unit X's stat9" call suffices for both the attacker-role and
defender-role dispatch; there is no need to model CR 0x1c and CR 0x1d as
textually distinct operations (see (b) above). **The attacker-refresh-
before-outcome-check placement above is a safe simplification, not a
literal port of any one wrapper's own attacker timing** (see (c)'s own
`0048dee0` counterexample) -- do not later "correct" the port toward a
late-attacker-refresh timing on the theory that it's more faithful; no
attacker-stat9-reading gate exists in the original for it to be faithful
to, so refreshing the attacker early (alongside the defenders, before the
outcome check) is strictly simpler and behaviorally equivalent.

**Free-ride check (not chased further, per Task 2's own scope-fence):**
this pass's read of `combat_DrlRoutCheck`/`combat_DrlRetreatCheck` did not
touch the routCheck denominator question (port `combat.cpp:1081-1096`,
"Stage 6 bug 8a") -- no incidental settlement to record; that item stays
exactly where the Stage 6 backlog left it.

6. **Resolved.** `firePowerCore` reads the MHX elevation for term 4 (#68)
   and the unit's defense count for term 5 (`00466590`).
7. **RESOLVED (Stage 7 Task 9 fix round, 2026-07-16) -- confirmed by a direct
   full-body read of `0048e740`'s decompiled source (not just body-length/
   shape), plus a NEW finding this same read surfaced.** The return-fire
   dispatch inference stands: `0048aba0`/`0048c510`/`0048e740` each contain a
   visible second severity/casualty loop with roles swapped (return fire);
   `0048dee0` does not. Confirmed line-by-line this pass, closing the prior
   Task 15 spot-check item.

   > **Superseded by Stage 16 T1 pins (2026-11-20), Q16 and Q1:** `0048e740`'s roles-swapped
   > casualty loop is the counter-battery block, not an ordinary return round; and
   > `DAT_00519e7c` is 2, not 1, when setup takes the `[0x4f9ee4] != 0` branch with two units in
   > the attacker's hex (`496074`), so the attacker loop below can run twice.

   **NEW finding, independently re-verified against all four wrappers'
   decompiled bodies (grepped every `combat_DrlRoutCheck`/`RetreatCheck` call
   site in each): `0048e740` uniquely carries a SECOND rout/retreat check,
   run against the ATTACKER, that the other three wrappers structurally do
   not have.** After the defender's own per-defender rout/retreat resolves
   (a loop over `&DAT_00519e30`/`DAT_00519e78`, tracking `bVar2` = "does a
   defender with weapon Range>1 remain in outcome-code 0, i.e. still
   standing"), a SECOND loop over `&DAT_00519e38`/`DAT_00519e7c` (the
   attacker-slot array, `DAT_00519e7c` set to exactly 1 unconditionally by
   `combat_DrlSetupCombatVariables`/`00495ea0:57`) runs
   `combat_DrlRoutCheck`/`RetreatCheck` against the ATTACKER, gated on
   `!bVar2` -- i.e. only when a long-range (Range>1) defender held its
   ground. A resolved retreat/rout is then applied via `FUN_00498990`
   (structurally the attacker-side sibling of `combat_DrlResolveRetreatOrDestroy`/
   `00498be0` -- own local 6-direction immediate-neighbor retreat-hex search,
   not the same recursive friendly-hex-through search `00498be0`/
   `combat_DrlFindRetreatHexSearch` uses, but the SAME category of behavior:
   on retreat, find a hex, move, queue the Retreat clip; on rout/trapped,
   destroy/surrender). The OTHER three wrappers (`0048aba0`/`0048c510`/
   `0048dee0`) call `combat_DrlRoutCheck`/`RetreatCheck` ONLY with the
   defender as the checked unit (`FUN_00463df0(*piVar10,DAT_00519e38)` --
   defender=self, attacker=opponent) -- zero counter-examples found grepping
   all three bodies. This also lines up with av.md's own VIDEO.TXT legend
   comment ("Arty Duel = attacker fires, defender eats a shell, then
   defender fires..., then original attacker eats a shell") -- the duel
   narrative already hinted the attacker's own fate is in play, not just its
   casualties.

   **Port (Stage 15):** `resolveAttack` runs this second check for
   `dispatch==kRangedMutual`, gated on the PRIMARY defender's weapon Range>1
   and `defenderOutcomeKind==kNone` (the original uses the last standing
   Range>1 defender, `48f22c..48f275`; the same unit when there is one
   defender). A broken attacker goes through `relocateBrokenAttacker`
   (`rules/retreat.cpp`): formation 0 and outcome 2 on a rout (`48f450`,
   `48f46c`), then `00498990` (own hex, then a hex adjacent to both, then the
   mode-0 search) — never the defender's `00498be0`, and never removed. The
   earlier port reused `resolveRetreatOrDestroy` for the attacker
   (search-or-destroy); that reading of `00498990` was wrong and is replaced.
   Unported: `00497760` after an outcome-2 attacker (it can remove the unit
   and has its own notice).

8. **RESOLVED (Stage 6 Task 15 Batch A F2, 2026-07-12) -- outcome: the
   original does not reuse the forward-only rear firepower multiplier or
   leader-roll flag on the return-fire round; passing `false` addressed
   those effects.** This historical fix does not describe the distinct
   attack-wide cover rear state pinned in Stage 12 below: a rear-wrapper
   defender return shot still reads `DAT_004ee810=1` through `00427900`.
   Raw-disasm read of all three return-fire wrappers (`0048aba0`/
   `0048c510`/`0048e740`) settled the three-way question (recompute /
   reuse / ignore) for that forward-only rear effect as **ignore**:
   - `combat_DrlCheckRearAttack` (`FUN_00463840`) is called AT MOST ONCE per
     wrapper, and only in the FORWARD per-defender loop. `0048c510` never
     calls it at all; `0048aba0`/`0048e740` call it once each in the forward
     round (`0048e740:102`, `0048aba0:46`).
   - The rear flag (`0048e740`'s `_DAT_004f9eec` global; `0048aba0`'s `iVar5`
     local, consumed immediately at `:47` then reused as a loop counter) is
     neither recomputed nor read anywhere in the return-fire section.
   - None of the callees read that flag as a hidden global -- grepped
     `_DAT_004f9eec` in severity (`00462700`), the cover term (`00466220`),
     the leader roll (`00462b80`), apply-casualty (`00462a60`), and firepower
     (`004654d0`): zero hits in each. `00466220` and F's cavalry block
     instead call `00427900`, which reads the *separate* `DAT_004ee810`.
   - The original's rear bonus is a FORWARD-round firepower MULTIPLIER
     (`0048e740:103` `if (_DAT_004f9eec != 0) fp *= _DAT_004ea498`), applied
     in the wrapper, not inside any callee. The return-fire round applies no
     such multiplier, and passes `rearAttack=0` to apply-casualty's own
     leader roll in BOTH rounds (`FUN_00462a60` `param_6`, the arg forwarded
     to `FUN_00462b80`, is `0` at every wrapper call site).
   Fix landed: `resolveAttack`'s return-fire calls now pass `/*rearAttack=*/
   false` to `attackFirePowerTotal` and `applyCasualtySeverity` instead of
   reusing `result.rearAttack`. The `false` is correct for forward-only
   effects; Stage 12 requires a separate attack-wide cover rear value,
   including on return shots. Did NOT move the #339 anchor (that scenario's
   forward attack is not a rear attack, so `result.rearAttack` was already
   false -- the change is a no-op there but corrects the pincer case). NOTE
   (separate, still-open, do NOT conflate): the port's rear model even in the
   FORWARD round differs in SHAPE from the original -- the original applies a
   flat firepower multiplier (`_DAT_004ea498`), whereas the port uses rear to
   disqualify Prepared cover + add `+0.05` to the leader wound, and the port
   passes `result.rearAttack` (not `0`) to the FORWARD leader roll where the
   original passes `0`. Those are backlog item 1/forward-round fidelity
   questions, deliberately untouched by F2 (which is scoped to the return-fire
   direction only). combat.h's `resolveAttack` doc note updated to match.

   > **Superseded in part by Stage 16 T1 pins (2026-11-20), Q16:** only two of the three are
   > return-fire wrappers. `0048e740` has no ordinary return round (`48e9a3` is a dead store); its
   > only defender fire at the attacker is the counter-battery block. The rear-flag conclusion is
   > unaffected. `00463840`'s result also feeds `0048e740`'s `0x4f9eec` (Q2).

9. **The fire-estimate panel number (`rules/fire_estimate.cpp`, Stage 6
   Task 11) does NOT explain gameplay.md Sec.8's own "dug-in: FP gained 1"
   or "formation change: FP dropped by 1" (non-cavalry) observations.**
   Neither `combat_FireEstimateForOwnUnit`'s (`00465b50`) nor
   `ForEnemyUnit`'s (`00465df0`) own callgraph includes `FUN_00466220`
   (the cover/dug-in term `firePowerCore` uses for live combat) or ANY
   dugIn read at all -- confirmed absent by reading the decompiled bodies
   directly, not merely unread by a prior pass. The ONLY formation effect
   this port's own pinned arithmetic produces is the cavalry-mounted 0.8
   strength scale (class==5 && formation==1) -- infantry/other-class
   formation toggles have zero effect on the estimate in this port. Two
   live possibilities, neither confirmed: the calibration session's own
   unit was cavalry (where this port's own effect WOULD show, just via a
   different mechanism than "dug-in/cover"), or the panel painter calls a
   THIRD function this pass's callgraph read didn't find. Needs either a
   fresh live oracle session isolating an infantry unit's dug-in/formation
   toggle specifically, or a fresh Ghidra pass confirming `FUN_0049d120`'s
   own call to `00465b50`/`00465df0` is really the ONLY source for that
   panel number.
10. **RESOLVED (Stage 6 Task 15 Batch A F1, 2026-07-12).** All six
    `combat.cpp` `organizationStrength(...)` call sites were switched from
    `origMen` to CURRENT `men` (`attackFirePowerTotal`/`firePowerCore`,
    `attackSeverity`'s `strengthDefender`/`strengthAttacker`,
    `applyCasualtySeverity`, `rollLeaderCasualty`, `routCheck`'s
    `strengthOpponent`). A dedicated DAMAGED-unit regression test was added
    (`combat_test.cpp`, "a DAMAGED attacker's firepower reads CURRENT men")
    that fails on `origMen` and passes on `men`; the scripted-battle
    determinism anchor (#339) was re-recorded (attacker men 1876->1907,
    killed {248,15}->{238,15}, wounded {496,30}->{475,30}, leadersKilled
    {1,0}->{0,0} -- the weaker return fire at the defender's reduced strength
    no longer lands the leader-death roll). Re-recorded values remain
    PORT-INTERNAL, NOT oracle-verified: items 1/2/3/6 (gate conditions,
    weaponTypeFlag polarity, return-fire cover, elevation/defense sources)
    still gate the absolute magnitudes, which await the live oracle session
    (N1). **Still OPEN under this item (c): oracle-validate a damaged-unit
    attack specifically** against the live game -- the static fix and its
    regression guard are done, but Task 11's corpus calibration only ever
    exercised turn-1-fresh units, so the men-vs-origMen reading itself is not
    yet oracle-confirmed, only RE-confirmed (the 2026-07-11 dyntrace,
    Radford 676->646). ALSO RESOLVED (Batch A fold-in, 2026-07-12):
    `rules/orders.cpp`'s own `effectiveStrength` (resupply-cost multiplicand,
    line 18) was switched `origMen`->`men` too. This is the SAME confirmed
    `FUN_00475180` bug, not a design-open consistency question: that function
    unconditionally reads `.strength` (roster +0xbc = current men,
    `re/types.h:144`) with no men/origMen branch, so the resupply-cost path
    (`FUN_004bd870`/`004bda70` -> `FUN_00475180(uVar7)`, orders.cpp's own
    citation) reads current men in the original, decisively evidenced by the
    same decompile as the six combat sites. Guard added (`orders_test.cpp`,
    "applyRest cost reads a DAMAGED unit's CURRENT men") -- a damaged unit
    resupplies cheaper; fails on `origMen`, passes on `men`, mutation-checked.
    Orders/supply-UI lane only -- does NOT touch combat determinism or #339,
    no re-record. Original write-up follows for history:

    `combat.cpp`'s own `organizationStrength(...)` calls used `origMen`
    (starting strength), but the original engine's own live combat calls
    use CURRENT `men`. `FUN_00475180` has no men/origMen branch of its
    own -- it's a pure 3-arg formula -- so WHICH field feeds it is entirely
    a property of each call SITE. The "Dyntrace 2026-07-11" section's own
    live evidence (a real turn-2 attack, Radford's CavBde 676->646 men)
    proved the original's own call sites read CURRENT men (+0xbc), not
    origMen (+0xb8) -- the SAME tiebreaker Stage 6 Task 11's strength-badge
    revert (`battle_hud.cpp`'s `displayedStrength()`) already acted on for
    the PANEL's own call. `combat.cpp` itself was NOT touched by that
    revert (deliberately out of Task 11 Step 3b's stated scope) and still
    passes `origMen` at every one of its own `organizationStrength` call
    sites: `attackFirePowerTotal`/`firePowerCore` (line 224),
    `attackSeverity`'s `strengthDefender`/`strengthAttacker` (327/328),
    `applyCasualtySeverity` (391), `rollLeaderCasualty` (462),
    `calcAttackNumber` (548). **Consequence: live combat resolution is
    divergent from the original for any unit that has already taken
    casualties this battle** -- a fresh/turn-1 unit has `men==origMen` so
    the divergence is invisible (masking it in every current test,
    including the scripted-battle determinism gate, which was baselined
    against this divergent behavior since its own attacker/defender start
    fresh). Task 15 should: (a) switch all six call sites above from
    `origMen` to `men`; (b) re-record `corpus_battle_test.cpp`'s scripted-
    battle determinism test's asserted values (they will change, by
    design -- the fix corrects behavior the old numbers baselined
    incorrectly, not a regression); (c) oracle-validate a damaged-unit
    attack specifically (a unit that already lost men attacking or
    defending again) against the live game, since Task 11's own corpus
    calibration only exercised turn-1-fresh units and can't distinguish
    the two readings either.

11. **`routCheck`'s overwhelming-force RATIO gate is DEFERRED (Stage 6 playtest
    bug 8a) -- its support denominator `FUN_004694d0` is UNPORTED; the whole
    function is now a no-op.** `combat_DrlRoutCheck` (`00463df0`) ends with
    `if (FUN_00475180(opponent) / FUN_004694d0(unit.currentHex) <= 4.0)
    stand; else rout` (this file's own pseudocode, line ~2067) -- a 4:1
    overwhelming-FORCE ratio: attacker org-strength over the DEFENDER's own
    comparable-magnitude org-density/support read. `FUN_004694d0` has no ported
    source, and the prior port placeholdered the denominator as `1.0`, which
    made the ratio ALWAYS > 4 -> **every attacked defender routed on first
    contact**, and a routCheck rout SHORT-CIRCUITS `retreatCheck` (the sane,
    nuanced check) in `resolveAttack`. Owner found this by play (every defender
    broke on contact). Rather than INVENT the missing denominator, `routCheck`
    now returns `kStandFast` unconditionally so `retreatCheck` alone decides.
    **Rout is NOT gone** -- `retreatCheck` still produces rout paths (its low-
    org-stat gate `stat < 2`, and its below-`routConstant` branch); only rout-
    on-overwhelming-FORCE is deferred until `FUN_004694d0` is RE'd. The excluded-
    class (`0xb`/`0xc`) and high-water-mark reads inside routCheck are moot
    while it's a no-op and return alongside the denominator when it lands.
    Guard: `combat_test.cpp` "routCheck ... does NOT rout" (overwhelming
    opponent -> `kStandFast`, mutation-sensitive) + "a fresh defender ... STANDS,
    is NOT routed to destruction" (boxed-in defender with healthy stats
    survives). Re-recorded #340: Boone now STANDS (retreatCheck) instead of
    routing -> attacker men 2049->2065, killed[0] 190->185, wounded[0] 381->370.

    **GAP 3 CLOSED (Stage 8 W1-A, fix-round spec-review correction).** The
    FIRST W1-A pass got the gate topology backwards -- it read the
    `FUN_004677a0` high-water-mark pre-checks as an unmodeled REFINEMENT
    layered after the ratio and defaulted them permissive (always falling
    through to the ratio). Spec review raw-PE-verified the real structure
    and found this wrong: **the pre-checks are the PRIMARY gate** -- control
    reaches the 4:1 ratio ONLY once a unit's own `stat7` AND `stat8` have
    BOTH already fallen below a leader-derived `breakPoint`, AND a combined
    leader+stat9+deficit score stays `<= 89`. The permissive-default reading
    measurably over-routed: against real BULL1 cross-side pairs it routed
    ~25.7% that the real pre-checks would have protected (34% of lone units
    majority-exposed). Full corrected structure (`00463df0`'s own raw
    disasm):
    ```
    breakPoint = FUN_004677a0(unit) = round((200.0 - leaderInfluenceValue) * 0.2 - 10.0)
                                                                    // _DAT_004ea3a0=200.0,
                                                                    // g_FormulaAttackNumberFriendlyScale=0.2 (reused),
                                                                    // _DAT_004ea1f8=10.0 -- all raw-PE-verified
    if stat7 >= breakPoint: return kStandFast                      // 00463df0:15,25-27
    if stat8 >= breakPoint: return kStandFast                      // 00463df0:16,28-30
    combinedScore = leaderInfluenceValue + stat9 + min(stat8-breakPoint,0) + min(stat7-breakPoint,0)
    if combinedScore > 89: return kStandFast                       // 00463df0:17-24,31-34
    if unitType class in {0xb, 0xc}: return kRout                  // naval/fixed -- NO ratio-based escape at all
    if organizationStrength(opponent) / sumTroopsInHex(unit.hex) <= 4.0: return kStandFast
    return kRout
    ```
    `FUN_004677a0`'s own 2nd parameter (a "unit stat," stat7 for one call
    site and stat8 for the other) is confirmed dead -- used ONLY in a debug
    trace call, never in the arithmetic -- so both calls return the
    IDENTICAL `breakPoint`. The `min(...,0)` clamps on the combined-score
    terms are provably no-ops on the only path that reaches that line (both
    pre-checks above already established `stat7`/`stat8 < breakPoint`, so
    each delta is already negative) -- kept for a literal read against the
    decompile, not because they still branch anything.

    **BUG FIX (W1-A round 3, spec-review correction -- missed on the FIRST
    two passes over this exact function).** The class-exclusion's own
    POLARITY is inverted from a naive read of `00463df0:35-50`:
    ```
    if ((class != 0xc) && (class != 0xb)) {
        ratio = combat_DrlEffectiveStrength(opponent) / combat_DrlSumTroopsInHex(unit.currentHex);
        if (ratio <= 4.0) return 0;    // kStandFast
    }
    return 2;                          // kRout
    ```
    The ratio-based ESCAPE (`return 0`) is reachable ONLY inside the
    `class != 0xb && class != 0xc` branch -- a naval/fixed unit SKIPS that
    whole branch (the ratio is never even computed for it) and falls
    straight through to the unconditional `return 2`. Naval/fixed classes
    are excluded from the ratio's own REPRIEVE, not from routing -- the
    opposite of what the pseudocode's earlier "excluded" phrasing implied,
    and what this port's own code read TWICE (both the initial gap-3 commit
    and its own re-guard fix round) before a third spec-review pass caught
    it. Fixed to the fall-through shape above; the dedicated
    `combat_morale_test.cpp` test demonstrates a class-11 unit routing
    UNCONDITIONALLY against a merely comparable (non-overwhelming) opponent
    -- the same opponent a normal class would stand fast against -- proving
    the exclusion is a routing trap, not an exemption.

    **`leaderInfluenceBlock.+0x70`** (the raw input `breakPoint`'s own
    formula subtracts from 200, and the combined score adds directly) is a
    THIRD parallel output slot of `combat_DrlBuildLeaderInfluenceBlock`'s own
    40-dword blend -- distinct from that SAME block's own `+0x68`
    (`refreshUnitMorale`'s leaderBlend) and `+0x6c` (a rest/dig-in-cap input,
    `FUN_00466640`'s own citation, this file's "Leader-blend term" section
    above) -- **NEITHER of which is the ROSTER's own unrelated `leaderIdx`
    field** (a different structure entirely; a Task-3/W1-A-era draft of this
    section's own port comment wrongly conflated the leader-influence
    block's `+0x6c` with the roster's `leaderIdx`, now corrected). `ldr.md`'s
    own "influence/organization/loyalty/body cluster" section: `.LDR`
    columns 6/7/8 are STATISTICALLY IDENTICAL (same range 4-99, same
    distinct count 45) and plausibly this exact influence/organization/
    loyalty triad -- **RESOLVED for slot mapping (Stage 8 W2-D, this file's
    own "Leader-blend term" section above has the full disasm trail):**
    `0044aed0`'s own straight positional 40-dword record copy places
    `+0x68`->`u6`, `+0x6c`->`u7`, `+0x70`->`u8` by dword position (not a
    re-derivation of which physical attribute each column represents --
    "which of the three is influence/organization/loyalty" stays open, a
    SEPARATE question from "which column feeds which +offset slot," which
    this pass answered). This port's `leaderInfluenceValue(state, unit,
    LeaderInfluenceSlot)` (combat.h's own citation) now reads the unit's OWN
    leader's real `u8` for `+0x70` (this `routCheck` breakPoint input and
    `calcAttackNumber`'s own leaderStat) and real `u6` for `+0x68`
    (`refreshUnitMorale`'s leaderBlend) -- replacing the prior
    `state.leaders[unit.leaderIdx].health`-based stand-in with real `.LDR`
    data. The attached-org override and echelon-neighbor blend those real
    slots also incorporate in the original stay an APPROXIMATION (unported
    -- combat.h's own citation has the full disclosure): this reads the
    unit's OWN leader's value only, never the attached-org/blended one.

    Guard: six `combat_morale_test.cpp` tests, each independently mutation-
    verified (a degraded unit below its own breakpoint routs at a genuinely
    overwhelming 10:1 ratio; a degraded unit facing a comparable ~1.5:1
    ratio stands; a class-11 unit stands despite an overwhelming ratio; a
    healthy unit escapes via stat7's own pre-check alone; a healthy unit
    escapes via stat8's own pre-check alone; a healthier leader lowers the
    breakpoint enough to flip a fixed-stat unit from routing to standing;
    the combined-score gate alone can save a unit the ratio would otherwise
    rout) plus the BULL1 corpus grind test (`corpus_battle_test.cpp`), which
    -- once re-verified against the corrected topology -- breaks its real
    defender via `retreatCheck`'s own threshold, not routCheck's ratio
    (Boone's real `stat7`/`stat8=99` override clears the breakpoint
    permanently, so routCheck stands fast throughout that whole grind).
12. **`findRetreatHex` now prefers the FARTHER hex from the attacker (Stage 6
    playtest bug 11).** `combat_DrlFindRetreatHexSearch` (`0048a490`) is a small
    flood-fill; the prior port returned the FIRST empty passable neighbour in a
    FIXED compass order `{N,S,NE,SE,NW,SW}` (only the single facing direction
    skipped), with NO away-preference -- so a diagonal attacker sent ~a third of
    retreats to a hex CLOSER to the attacker (owner found this by play). Fix:
    order the six neighbour directions by hex-distance to `awayFromHex`
    (attacker), largest first (off-map neighbours sort last), then take the
    first empty passable hex in that order; the facing direction is still
    skipped on ring 0 (the original's behaviour), deeper rings still handle a
    sealed ring 0. Reuses the existing `hexDistance` + `hexNeighbors`. The exact
    5-direction tie-break the original uses ~~is STILL this file's own OPEN item
    (shape-read, not walked branch-by-branch)~~ (Stage 14 close-out: the
    original is a five-direction recursive search with budget 10 — not
    ported, a deliberate Lane A boundary tracked by the Stage 14 retreat-search
    follow-up issue; see "Stage 14 close-out" at the end of this file) -- the away-ordering is a
    behaviourally-correct default, not a claim about the original's precise
    selection order. Guard: `combat_test.cpp` "findRetreatHex ... retreats to a
    hex FARTHER from the attacker" (mutation-sensitive). Did NOT move #340
    (Boone stands -> findRetreatHex not invoked for her).
13. **The combat-result modal's "Firepower" row is the per-side OWN-FIRE-
    ESTIMATE before/after delta -- a HYPOTHESIS, oracle-plausible but not
    instruction-confirmed (Stage 6 playtest bug).** The prior modal was single-
    column and printed `AttackResult::firePower` RAW -- `attackFirePowerTotal`'s
    CLAMPED internal per-hit TOTAL (`[0, 0x26ac]`, 9900 saturating for big
    units), never a per-side delta -- and never showed the attacker's own
    casualties. The modal is now TWO columns (Attacker | Defender) x four rows:
    **Firepower** = `fireEstimateForOwnUnit` (`00465b50`) after-minus-before
    delta per side (snapshotted in `resolveAttack` around the casualty
    application; small signed values matching the owner's oracle -1/-3 capture)
    -- this is the DOCUMENTED Task 3/10 hypothesis for what that row shows, NOT
    a pinned reading; **Casualties** = per-side men lost (attacker = return-fire
    role total, defender = forward role total, both already in `AttackResult`);
    **Morale/VPs** = `moraleVpDelta`, always 0 (per-unit morale CR `0x1c`/
    `combat_DrlRecomputeUnitMorale` UNPORTED, item 5 and its own "CR 0x1c/0x1d
    dispatch topology" follow-up section, Stage 8 Task 2 -- fully unpacked,
    still unwired pending Task 3) shown both sides; **Supply** = attacker's
    flat per-attack ammo cost (defender's own supply delta not modeled --
    `UpdateSupplyPools` `param_6` internals unopened, item 4-adjacent). Layout
    Layout: **RESOLVED (Pass-4 item 3, 2026-07-15).** The modal is now a genuine
    aligned TABLE (oracle 33): `BattleScreen::buildAttackResultModal` produces a
    `ModalTable` (headers + label/cell rows + "Leaders Killed" footnote) and
    `NoticeBox::setTable` right-aligns each numeric cell at a computed x (the
    `report_screen` `drawRightAligned` idiom), bypassing `wrapText` entirely --
    so the pixel columns line up under the proportional shell font. The earlier
    "wrapText collapses spaces" caveat was only half the cause: even verbatim, a
    proportional font misaligns space-padded cells. `formatAttackResultModal` now
    renders the SAME table to the byte-identical padded string the guards parse.
    Guards: `battle_screen_test.cpp` "combat-result modal is two-column ..." plus
    the new "renders as an aligned ModalTable" case; harness `combat_invariants.h`
    A4 unchanged (still parses the string form).

14. **Attacker-retreat resolver quirk NOT replicated (Stage 7 Task 9 review
    adjudication, 2026-07-16; low priority, oracle-checkable).** The original
    resolves the ATTACKER's rout/retreat (ranged-mutual only, item 7) via
    `FUN_00498990` — its own 6-immediate-neighbor fixed-compass search — and
    on total local blockage UPGRADES a retreat outcome to critical(2) before
    delegating to `FUN_00497760`'s broader legal-path check. The port reuses
    its single `resolveRetreatOrDestroy` for both sides (documented at
    `combat.h`). Reviewer ruling: survive-or-destroy verdicts converge in the
    overwhelming majority of cases; the divergence is confined to
    locally-crowded artillery duels where the INTERMEDIATE classification
    (and thus which video clip plays, Rout vs Retreat) can differ. Oracle
    check if ever cheap: crowded-battlefield artillery duel — does the
    original show Rout where the port shows Retreat?

15. **`0048e740:196-291` — a nested duel/counter-fire block, UNANALYZED,
    UNPORTED (Wave 5 Task R, 2026-07-23; call-site citation CORRECTED fix
    round 2, same day — a pre-existing, separate `combat.cpp` comment near
    `resolveAttack`'s own return-fire call site had mis-cited this SAME
    block's own `:204` line for `0048e740`'s ORDINARY return-fire round; that
    citation now correctly points at `:76` instead, see item 1's own dated
    subsection).** Surfaced while fixing item 1's `weaponRangeFlag` gate:
    inside the Range>1 wrapper (`0048e740`), guarded by `DAT_004f9ee4 != 0 &&
    DAT_004f9ee0 == 0` plus a per-defender check that THAT defender's own
    weapon Range>1, the block issues a SECOND `FUN_004654d0` call
    (`0048e740:204`) with the Range>1 defender as the firer and `param_4=1`.
    Reads like an artillery-vs-artillery counter-battery mechanic (a Range>1
    defender firing back within the same combat resolution, distinct from
    the ORDINARY return-fire round `0048e740:76` already represents), but
    this is a SHAPE READ, not a traced one: `DAT_004f9ee4`/`DAT_004f9ee0`/
    `DAT_00519e38`'s exact roles were not resolved this pass and are NOT
    guessed at here. **Fix round 2 correction:** this is NOT the only
    reachable case for the `weaponRangeClass>1 -> *0.1` sub-branch anymore —
    item 1's corrected gate restores that sub-branch as genuinely reachable
    via the ORDINARY melee-return-fire path too (a Range>1 defender returning
    fire against a Range==0 melee attacker, `0048aba0:70`/`0048c510:173`,
    now ported and tested). What remains true: this port's `firePowerCore`
    has no THIRD call context and does not model this SPECIFIC nested
    `:204` sub-mechanic at all (it DOES model `0048e740:76`, the ordinary
    return call, via the existing `isReturnFire` architecture) — whoever
    ports the nested duel mechanic must carry the `*0.1` sub-branch (and its
    own gate) with it separately.

    > **Superseded by Stage 16 T1 pins (2026-11-20), Q16:** the roles are resolved:
    > `DAT_004f9ee4` = the defending side answered Yes to "Artillery Duel Question" (modal
    > `0x6b`), `DAT_004f9ee0` = it chose to withdraw its artillery (modal `0x6a`), both decided
    > at order time in `00490430`; `0x519e38[]` is the attacker slot array. There is no ordinary
    > return round at `:76`; this block is the only defender fire at the attacker.

**Commit E's own determinism test (`corpus_battle_test.cpp`) is a
PORT-INTERNAL replayability anchor -- fixed seed in, stable state out,
genuinely valuable for catching Tasks 11-15's own regressions -- NOT an
oracle-verified-fidelity claim.** Its exact asserted numbers flow through
items 1/2/3/6 above (the always-on gate assumption, the weaponTypeFlag
polarity risk, the return-fire cover default, the elevation/defense-count
no-ops); the RETREAT/ROUT SHAPE and the ACCUMULATOR BOOKKEEPING are real
and load-bearing (a genuine consequence of Commit C's leader-casualty
wiring produced the leader-death this test asserts on), but the CASUALTY
MAGNITUDES themselves are not confirmed against the shipped game. Andy's
Task 15 live oracle session is where that comparison happens; if the
numbers move when items 1/2/3/6 get resolved, that is progress, not a
regression.

### `combat_DrlAccumulateComboMoraleAndVp` (`FUN_00462190`) full unpack — the REAL live Morale/VPs modal source (Stage 8 W1-B, 2026-07-26)

**SUPERSEDES this file's own "Task 15 fidelity backlog" item 5** ("no live
VP-accumulator write path has actually been found reachable from a real
attack"). That verdict was correct about the function it was looking at
(CR `0x1a`'s own `FUN_0046a660`, confirmed dead) but incomplete: a
*different* function, unconditionally called by all four `do_the_combat`
wrappers (`0048aba0:346/700`, `0048c510:347/710`, `0048dee0:188`,
`0048e740:441` — all six raw call sites confirmed by `objdump`, none of
them behind a CR-dispatch gate), aggregates a per-side morale swing AND
bumps the VP globals in the same breath. This is the function the
combat-result modal's Morale/VPs row actually reads
(`g_AttackerGlobalMoraleChange`/`g_DefenderGlobalMoraleChange`, direct
reads, no arithmetic, per `FUN_00429a10`'s own body). Named
`combat_DrlAccumulateComboMoraleAndVp`; only reached with `g_ComboDefenderCount
> 0` (its own entry gate, `0462198`-`04621a2`).

**Method note (house habit from the routCheck polarity bug):** the whole
function's control flow was cross-checked byte-for-byte against
`objdump -d -M intel gamefiles/WIN95/Cwg2.exe` (`0x462190`-`0x462480`+),
not just read off the decompile. Every numeric constant below was also
independently read straight off the PE file's `.rdata` section bytes (a
one-off Python struct-unpack over `gamefiles/WIN95/Cwg2.exe`, RVA→file-offset
via the section table, not committed per the repo's raw-PE convention), not
trusted from Ghidra's decompiled `_DAT_*` labels.

**Struct-copy decompiler artifact, resolved:** the function opens with what
the decompile renders as a 62-hop `pCVar8 = pCVar8->unk_0x4` linked-list
chase, once for the attacker unit and once per defender. The raw bytes show
this is really a single `rep movsd` (`ecx=0x3e`) — a flat 0xf8-byte memcpy
of the unit's WHOLE `Cwg2UnitRosterRec` (sizeof `0xf8`, `re/types.h`) into
local stack scratch. So every "chased" field the function reads is just
`roster[unitId] + 4*index` — cross-checked against this repo's own already-
pinned roster offsets: index 45 (`0xb4`) = `side` (0=Confederate), index 46
(`0xb8`) = `origMen`, index 47 (`0xbc`) = `strength` (current men) — all
three EXACT matches against `re/types.h`'s existing `Cwg2UnitRosterRec` pins,
not fresh guesses.

**Term table** (constants raw-PE-verified this pass; ✓ = already a named
global, reused as-is):

| term | meaning | value | address |
|---|---|---|---|
| `g_FormulaSeverityDampenFactor` ✓ | dampens the attacker-side ratio-sum | `0.75` | `004ea1f0` |
| `g_FormulaSeverityCoverScale` ✓ | final VP scale (paired below) | `0.01` | `004ea200` |
| new: VP raw-scale | final VP scale (paired above, `0.01*10.0=0.1` net) | `10.0` | `004ea1f8` |
| `g_FireEstimateElevScale` ✓ | `low` outcome-class 1 (Retreat) weight | `0.1` | `004ea1c8` |
| new | `low` outcome-class 2 (Rout) weight | `0.15` | `004ea1d0` |
| `g_FormulaAttackNumberFriendlyScale` ✓ | `low` outcome-class 5 (Destroyed) weight | `0.2` | `004ea1d8` |
| `g_FormulaAttackNumberFriendlyScale` ✓ (reused) | `high` outcome-class 1 (Retreat) weight | `0.2` | `004ea1d8` |
| new | `high` outcome-class 2 (Rout) weight | `0.3` | `004ea1e0` |
| new | `high` outcome-class 5 (Destroyed) weight | `0.4` | `004ea1e8` |

The `high` table is EXACTLY 2x the `low` table (`0.1/0.15/0.2` vs
`0.2/0.3/0.4`) — a clean, evidenced relationship, not a coincidence. **This
is NOT a fixed "attacker table" vs "defender table" split** (an earlier
version of this section claimed exactly that, and got corrected during this
same pass — see the "Cross-term assignment, self-corrected" note below):
which table applies to which side's OWN data depends on which global is
being WRITTEN, not on attacker/defender identity.

**Cross-term assignment, self-corrected before this section shipped.** The
first read of this function's control flow raw-disassembled only the FIRST
half (the block feeding `g_AttackerGlobalMoraleChange`) and, seeing
attacker-data weighted by the low table (subtracted) and defender-data
weighted by the high table (added), assumed the SECOND half (feeding
`g_DefenderGlobalMoraleChange`) mirrored that SAME table-per-data-source
pairing with the sides swapped — i.e. that the two writes were a strict
negation of each other. A follow-up raw-disasm pass over the SECOND half
specifically (`0x462566`-`0x462666`, prompted by a test assertion that
didn't match) found the pairing is actually per WRITE TARGET, not per data
source: **the SECOND half applies the LOW table to the DEFENDER's own data
(subtracted) and the HIGH table to the ATTACKER's own data (added)** —
i.e. the opposite of a naive "same tables, sides swapped" mirror. Confirmed
at `0x462582`-`0x4625d6` (defender data, `DAT_00519e40`/`local_134`,
constants `004ea1c8`/`d0`/`d8` = the LOW table, `sub edi,eax`) and
`0x4625f9`-`46265e` (attacker data, `DAT_00519e48`/`local_324`, constants
`004ea1d8`/`e0`/`e8` = the HIGH table, `add edi,eax`). This is exactly the
kind of thing this wave's own house habit (double-check a polarity/pairing
assumption against raw bytes rather than pattern-matching from one half)
exists to catch — caught here before any code shipped, not after.

**The "outcome-class" driving the weight table is the SAME per-unit
tri-state/escalated code this file already has fully pinned elsewhere**
(`combat_DrlRoutCheck`/`combat_DrlRetreatCheck`'s `0`=steady/`1`=retreat/
`2`=rout result, written to roster `+0xac` a.k.a. `unk_0x9c+0x10`, escalated
to `5`=destroyed by `combat_DrlResolveRetreatOrDestroy` when no legal
retreat hex exists — this file's own "CR 0x1c/0x1d dispatch topology"
section and the `combat_DrlResolveRetreatOrDestroy` row already document
this enum). **CORRECTED (Stage 8 W1-B fix round, spec review):** the prior
version of this passage claimed `FUN_00464760` "refreshes" BOTH
`DAT_00519e48` (attacker scratch) AND `DAT_00519e40` (defender scratch, one
int per stacked defender) as "a mirrored copy of that same roster field."
That is wrong for the defender half — every real call site
(`0048aba0:144-145`/`494-495` etc.) passes `FUN_00464760`'s result to
`DAT_00519e48` ONLY; `DAT_00519e40` is refreshed by the FULL
`combat_DrlRoutCheck`/`combat_DrlRetreatCheck` ladder instead (their own
already-pinned per-defender dispatch), never by this predictor. Own debug
strings `rout_constant_is`/`retreat_constant_is`/`attack_number_is`
(`004f4990`/`97c`/`968` — the SAME three strings `combat_DrlRetreatCheck`
uses, confirming it's a sibling pre-check in the same family, not an
unrelated function).
**Also corrected:** the prior version claimed `FUN_00464760`'s `1` return
value gets "written straight back into `unit.unk_0xa4+8` (roster `+0xac`)"
at `0048c510:256`/`615` etc., framing it as a correction to this file's own
"nothing writes `+0xac==1`" claim (from the `weaponTypeFlag` fabrication
writeup). Re-read directly against those three sites (`0048c510:256`/`615`,
`0048aba0:607`): the persist-to-roster write at every one of them sits
INSIDE an `if (DAT_00519e48 == 2)` guard — only the value `2` (rout) is
EVER persisted to `+0xac` from this site; `1` (retreat) never is. The
"nothing writes `+0xac==1`" claim stands UNCORRECTED and UNTOUCHED — this
was a genuine over-claim on this pass's own part, not a real second data
point against it. What DOES stand from this investigation: `FUN_00464760`
writes its own result to `DAT_00519e48` UNCONDITIONALLY (the escalate-only
ratchet, `DAT_00519e48 <= predictorResult`) — that scratch slot is what
feeds `combat_DrlAccumulateComboMoraleAndVp`'s own attacker-outcome input,
regardless of whether the value ever reaches the persisted roster field.
Proposed name for `FUN_00464760`, added to `functions.d/combat.tsv` this
pass: `combat_DrlPredictBreakOutcome` (a cheap pre-check, run before the
full `combat_DrlRetreatCheck`, that can shortcut to a 0/1/2 verdict without
the full threshold ladder — bounded, not fully walked branch-by-branch
this pass; not this task's scope). Also pinned this round: the 6th call
site's own `param_1` (`0048e740`'s `DAT_004f9ef8`, previously untraced) is
a same-side/friendly-combo edge flag — initialized `0` at `0048e740:40`
and set `1` only when `attacker.side == defender.side` at `0048e740:51`
(a friendly-fire/self-combo guard for that wrapper's own combo setup, not
a per-round escalation toggle).

> **Superseded by Stage 16 T1 pins (2026-11-20), Q6/Q9:** `0048c510`'s exchange-1 store at
> `48cd95` writes `[0x519e48 + 4*edi]` with `edi` = the defender count, i.e. D0's men lost (two
> defenders) or A1's slot outcome (one defender), not 2. And the ratchet is not unconditional:
> it runs only when some defender's pre-fire `00464330` outcome is 0 (`48b003`, `48c77d`), and
> keeps the larger value (`48b01c cmp eax,[0x519e48]; jl`).

**Port-side attacker casualty-timing note (non-blocking; combat.h's own
predictBreakOutcome citation carries the short version of this).** The
port's `predictBreakOutcome` always evaluates a PRE-return-fire-casualty
attacker, while the original `0048aba0`'s own first call site can already
be post-return-fire in some rounds — inherited from the port's
forward-then-return-fire round ordering (an earlier stage's choice), not
introduced by this function. This is distinct from the calcAttackNumber
stat9-refresh timing note above (this file's own "Ordering relative to
casualties and the rout/retreat check" section, §3480-3511) — that note is
about WHEN the attacker's own `stat9` gets refreshed relative to the
rout/retreat checks within a single wrapper's round, while this note is
about WHICH casualty state (pre- vs post-return-fire) the attacker is in
when `predictBreakOutcome`/`FUN_00464760` itself runs. Two separate timing
questions about two separate functions, not a restatement of the same one.

**The "ratio-sum" half of the formula is DEAD CODE in practice.** The
per-unit "base value" arrays the ratio loops read (`DAT_00519e50`/`58`) are
written to `0` by `combat_DrlSetupCombatVariables` (`00495ea0:46,54`) and
by NOTHING ELSE anywhere in the decompiled corpus (grepped the full
`re/export/decomp/` tree) — no other writer exists. Since the ratio term is
`round(casualtyFraction * baseVal) + baseVal` and `baseVal` is always `0`,
every unit's ratio-loop contribution is identically `0`. **Net: the live,
observable morale/VP swing is carried ENTIRELY by the outcome-class-weighted
strength term** — the dampen factor, the ratio ("ratioSum") ordering, and
the whole `combat_DrlAttackSeverity`-shaped casualty-fraction sub-computation
are real, carefully-coded, and completely inert on the shipped game's live
path (the same "confirmed real, never live" pattern this file already
documents for the CR `0x1a` pipeline and several other functions).

**Full confirmed formula** (attacker = the single combo attacker unit,
defenders = the `g_ComboDefenderCount`-many stacked defenders; `low`/`high`
keyed off each unit's own outcome-class {1,2,5} → 0 for classes {0,3};
`sumHigh`/`sumLow` below sum over the `g_ComboDefenderCount`-many
defenders):

```
low  = {1: 0.1, 2: 0.15, 5: 0.2}
high = {1: 0.2, 2: 0.3, 5: 0.4}

// g_AttackerGlobalMoraleChange += this:
attackerDelta = sum_over_defenders(round(defender_i.strength * high[defender_i.outcomeClass]))
               - round(attacker.strength * low[attacker.outcomeClass])
               // ratio-sum term is always 0, see above

// g_DefenderGlobalMoraleChange += this:
defenderDelta = round(attacker.strength * high[attacker.outcomeClass])
               - sum_over_defenders(round(defender_i.strength * low[defender_i.outcomeClass]))
               // NOT -attackerDelta -- the two writes are NOT a zero-sum
               // pair (see the "Cross-term assignment, self-corrected" note
               // above). Both can be positive simultaneously, e.g. a
               // mutual engagement where both sides carry a nonzero
               // outcome class -- this is the shape that actually explains
               // the oracle screenshot's Attacker +22 / Defender +24 (a
               // strict negation could never show both sides positive).

vp_attacker = round(attackerDelta * 0.1); vp_defender = round(defenderDelta * 0.1)
```

> **SUPERSEDED (Stage 8 W2-A, 2026-07-26).** The "ratio-sum half is DEAD
> CODE" verdict two paragraphs up, and the "ratio-sum term is always 0"
> comments inside the formula block just above, are WRONG. The grep that
> produced that verdict searched for writers of `DAT_00519e50`/`58` by
> literal name and found none besides the setup-time zero -- but it missed
> `combat_DrlApplyCasualtySeverity`'s (`00462a60`) own 7th argument: an
> `int*` accumulator Ghidra DROPS from every printed call site's argument
> list (a genuine decompiler artifact, not a code-reading mistake -- the
> function's own decompiled signature shows 7 params and `*param_7 =
> *param_7 + iVar4`, but all 11 real call sites in the corpus print only 5-6
> args). Raw-disasm-verified this pass (`objdump -d -M intel
> gamefiles/WIN95/Cwg2.exe`) at all 11 call sites (VAs `48aee1`/`48b1f1`/
> `48ba7a`/`48bdd3`/`48c958`/`48cb64`/`48d574`/`48d78b`/`48e278`/`48ec66`/
> `48f044`): 4 push the literal address `0x519e58` directly (the
> `combat_DrlApplyCasualtySeverity(g_ComboAttackerUnit,...)` call sites --
> return-fire-round casualties applied to the single combo attacker), and
> the other 7 `lea eax,[<defender-slot-ptr>+0x20]` off the CURRENT
> per-defender loop pointer into `g_ComboDefenderUnits` (base `0x519e30`),
> landing on `DAT_00519e50[i]` (`+0x20` = 8 ints past that defender's own
> slot) -- the per-defender-loop casualty-application call sites. So
> `DAT_00519e58`/`DAT_00519e50[i]` DO accumulate each unit's own this-attack
> men-lost, live, on every real attack. The ratio-sum half is NOT dead.
>
> **Corrected formula** (replaces the "ratio-sum term is always 0" comments
> above; `thisAttackCas(u)` = the SAME per-unit accumulation
> `combat_DrlApplyCasualtySeverity`'s own 7th arg performs;
> `origMen(u)`/`men(u)` = roster `+0xb8`/`+0xbc`, `men(u)` read POST this
> attack's own casualty application):
>
> ```
> ratioTerm(u)  = round(lifetimeRatio(u) * thisAttackCas(u)) + thisAttackCas(u)
>   where lifetimeRatio(u) = (origMen(u) - men(u)) / origMen(u)
> atkRatioSum   = ratioTerm(attacker)                     // DAT_00519e7c-many units, ==1 on the modeled path
> defRatioSum   = sum_over_defenders(ratioTerm(defender_i))  // g_ComboDefenderCount-many
>
> // g_AttackerGlobalMoraleChange += this (00462190.c:164-165):
> attackerDelta = defRatioSum - round(atkRatioSum * 0.75)   // g_FormulaSeverityDampenFactor, 004ea1f0
>               + sum_over_defenders(round(defender_i.strength * high[defender_i.outcomeClass]))
>               - round(attacker.strength * low[attacker.outcomeClass])
>
> // g_DefenderGlobalMoraleChange += this (00462190.c:263-264):
> defenderDelta = atkRatioSum - round(defRatioSum * 0.75)
>               + round(attacker.strength * high[attacker.outcomeClass])
>               - sum_over_defenders(round(defender_i.strength * low[defender_i.outcomeClass]))
> ```
>
> The `0.75` dampen is ALWAYS applied to the WRITING side's own ratioSum
> (attacker's own ratioSum when writing `g_AttackerGlobalMoraleChange`,
> defender's own when writing `g_DefenderGlobalMoraleChange`), never the
> opponent's -- confirmed by tracing which local (`local_3e4` vs `local_3e8`)
> each of the two nearly-identical loop blocks feeds into the `0.75`-scaled
> term at `:164`/`:263` respectively (the SAME loop-block shape is reused
> twice with the roles of `DAT_00519e50`/`58` swapped between the two
> passes). This mirrors the outcome-class half's own own-side/opponent-side
> asymmetry (own data at `low`, opponent's at `high`) with a structurally
> parallel own-side/opponent-side split for the ratio half (own ratioSum
> dampened, opponent's ratioSum full weight).
>
> Ported in `rules::comboMoraleAndVp` (combat.h/combat.cpp, `CasualtyRatioInput`
> struct); `resolveAttack` threads the attacker's own
> `(origMen, men, result.attackerCasualties)` plus one `CasualtyRatioInput`
> per REAL defender its own per-defender loop processed (summed, matching
> `defRatioSum`'s own sum-over-defenders shape) -- never a fabricated
> per-unit split of an aggregate total. `g_ComboAttackerCount`'s own
> annotation (`00519e7c`) documents a friendly-combo edge case (two units
> both acting as "attacker") this port's single-attacker model doesn't
> represent; out of scope, not fabricated. See `re/annotations/functions.d/
> combat.tsv`'s own `00462190` entry and `re/annotations/globals.d/
> combat.tsv`'s `00519e50`/`58`/`7c` entries for the annotation-DB side of
> this correction.
>
> **Decompiler-hazard method note (this pass's own contribution to house
> habits):** Ghidra can drop an `int*`/by-address out-parameter from a
> function's call sites' PRINTED argument list while still showing the full
> parameter count in the callee's OWN decompiled signature -- the mismatch
> (7 params in the signature, 5-6 printed at every call site) is itself the
> tell. A "no writers found" verdict from grepping a global's name is only
> as good as the grep's ability to see every writer; an out-param a
> decompiler drops from call-site text is invisible to that grep even
> though the write is real. When a "confirmed dead" claim rests on a
> corpus-wide grep for writers of a specific global, cross-check the
> READING function's own callees for a signature/call-site argument-count
> mismatch before trusting the grep.

Both sides also unconditionally bump a side-indexed pair at `004ec19c`
(`(&DAT_004ec19c)[side] += delta`, raw, unscaled) — confirmed by `objdump`
to receive the SAME `delta` value with no further transform. **CORRECTED
(Stage 10 Task 7, 2026-09-09): this pair is neither unnamed nor
un-consumed.** Named `g_SideMoralePool`, it is the same per-side pool the
manual Rally UI gates and debits — see this file's own "Per-side morale
pool `g_SideMoralePool` (`004ec19c`/`004ec1a0`) — Stage 10 Task 7 pin"
section below for the full accessor table, its life-cycle, and why the
prior "unconsumed anywhere traced" verdict was a false negative (every
consumer reaches it through a route this section's own grep didn't cover
at the time).

**Write-gate polarity, double-checked against raw bytes per this wave's
house habit (`0x46242e`-`0x462432`):** `add esi,edi` (esi = the computed
attacker delta) then `js` (jump-if-negative) straight to the write block;
the fall-through path is `cmp param_1,0 / jne <skip>`. So the write fires
when **`delta<0 OR param_1==0`** — exactly matching the decompile's `if
((iVar4 < 0) || (param_1 == 0))`, confirmed correct, no polarity bug.
**The defender-side write has NO such guard at all** (`00462264`-`462271`
region, unconditional) — a genuine, confirmed asymmetry, not a decompiler
omission (re-read the raw bytes at the second half's own write site,
`0x462442`-`0x46247e`, to confirm: no test/jcc gates it). At the 6 real call
sites, `param_1` is a raw immediate `0` at 5 of 6 (`0048aba0` both,
`0048c510` both — confirmed `xor ebx,ebx` immediately precedes the second
call's `push ebx` in both `0048c510` and `0048dee0` — and `0048dee0`'s
sole call); only `0048e740`'s single call site pushes a global
(`DAT_004f9ef8`, not traced this pass) instead of a literal. **So on the
overwhelming majority of the live path (5/6 call sites, 3 of the 4
wrappers unconditionally), BOTH sides write unconditionally** — the
`iVar4<0` clause only has a chance to matter for `0048e740`'s
ranged-mutual/artillery-duel dispatch, and only when that global happens to
be nonzero.

**Display convention.** `FUN_00429a10` reads
`g_AttackerGlobalMoraleChange`/`g_DefenderGlobalMoraleChange` directly with
no arithmetic (git blame of the WM_PAINT msg-0x503 branch, `:108-109`/
`:116-117`) — the modal shows the RAW signed accumulator value. The oracle's
positive `22`/`24` alongside a negative Firepower row is simply what a raw
signed value happened to be for that attack, not evidence of a builder-side
negate/abs transform — and per the corrected cross-term formula above, both
sides landing positive simultaneously is the EXPECTED shape for a mutual
engagement (both sides carrying a nonzero outcome class), not a coincidence
or a sign-convention question. Both globals are RESET to `0` at each attack's setup
(`combat_DrlSetupCombatVariables`'s bulk-zero of the `0x6026a0`-`dc` block,
already pinned) and accumulate across however many times this function runs
during that one attack's resolution — given the near-universal
`param_1==0`/unconditional-write finding above, this collapses to "one net
value per side per resolved attack" for the port's purposes.

**VP double-count DIVERGENCE CHECK — verdict: NOT a double-count. PORTED
(Stage 10 Task 8, closes GH #21, 2026-09-10) — see this file's own
"`comboMoraleAndVp` VP/pool accrual ported" section below the Task 7 pin
for the full port shape.** The port's existing VP accounting
(`rules/movement.cpp`'s Stage 6 Task 12 hex-capture award, `battle_state.h`'s
`vpAccrued`/`vpOwner`) already mirrors the ORIGINAL's `input_
ApplyOrgCaptureCommand` (`0044cfa0`) writer — a hex/org-CAPTURE-triggered
award into `g_VpHexValueBySide`/`g_BattleVpBySide`. `combat_
DrlAccumulateComboMoraleAndVp`'s own VP writes hit the SAME TWO globals but
from a COMPLETELY DIFFERENT trigger (per-attack combat severity, no hex
capture involved) — in the original, these are two genuinely independent,
additive sources feeding one pair of accumulators, not two paths computing
the same event twice. Porting this function's VP writes would therefore be
adding a currently-missing, real revenue source to the port's existing
`vpAccrued`, not duplicating the hex-capture one — but it is OUT OF SCOPE
for W1-B, because the modal row itself never reads the VP globals at all
(`FUN_00429a10` only reads the two `GlobalMoraleChange` scalars, confirmed
above) — left as an explicit follow-up backlog item at the time (combat-
severity VP accrual), since ported by Task 8 (this file's own section
below the Task 7 pin has the full port shape and the resolved `param_1`
finding).

### Per-side morale pool `g_SideMoralePool` (`004ec19c`/`004ec1a0`) — Stage 10 Task 7 pin (2026-09-09)

**Bounded RE pin, notes-only, no source change.** This section pins the
full life-cycle of the per-side pool `combat_DrlAccumulateComboMoraleAndVp`
writes into (previous section) and the manual Rally UI gates/debits
(`re/notes/orders.md` §5d already documents the Rally command handlers
themselves) — needed before Task 8 (port `combat_DrlAccumulateComboMoraleAndVp`
as `BattleState::moralePool`) and Task 11 (port the Rally cost gate/debit)
can proceed.

**Layout.** `004ec19c`/`004ec1a0` (`int[2]`, `[0]`=Confederate, `[1]`=Union)
is part of the scenario-info struct at base `g_CurrentSaveStem` (`004eb958`)
— confirmed both by `loader_ReadScfMetadata`'s (`00471f80`) own header-comment
offset table (`+0x844`/`+0x848`) and independently by address arithmetic
(`004ec19c - 004eb958 = 0x844`). Contiguous neighbors in the same struct,
all already-pinned per-side pairs:

| offset | field | address | globals.d lane |
|---|---|---|---|
| `+0x830` | `g_ScenFirstPlayer` (int) | `004ec188` | loader.tsv |
| `+0x838` | `DAT_004ec18c` (supply-tier flag, unnamed) | `004ec18c` | — |
| `+0x83c`/`+0x840` | `g_SupplyPoolConfederate`/`Union` | `004ec194`/`004ec198` | state.tsv |
| `+0x844`/`+0x848` | **`g_SideMoralePool[0]`/`[1]` (this pin)** | `004ec19c`/`004ec1a0` | combat.tsv |
| `+0x84c`/`+0x850` | `g_VpHexValueBySide[0]`/`[1]` | `004ec1a4`/`004ec1a8` | campaign.tsv |

The `.SCF`/`.SAF` INI format mirrors this ordering exactly: `supply`,
`morale`, `VP` are consecutive `[int,int]` keys (`docs/formats/scf.md`),
so the in-memory layout is a direct struct-of-the-parsed-fields, not a
coincidence.

**Address-extent sweep (Step 1).** `grep -rn "DAT_004ec19c\|DAT_004ec1a0\|4ec19c\|4ec1a0" re/export/decomp
re/annotations re/notes` finds exactly 12 accessor functions (every hit
classified below). A raw-`.text` scan of the PE (`gamefiles/WIN95/Cwg2.exe`,
searching for the little-endian immediates `9c c1 4e 00` and `a0 c1 4e 00`
and mapping each hit VA to its containing function via `re/functions.txt`)
finds hits in the SAME 12 functions and no others — 15 raw hits for `19c`
(2 apiece in `00462190`/`00477660`/`004c4860`, 1 apiece in the other 9),
8 for `1a0` (2 in `004c4860`, 1 apiece in the other 6; functions that only
ever index `19c` via `(&DAT_004ec19c)[side]` pointer arithmetic never emit
a literal `1a0` immediate, as expected). **No hidden LITERAL-addressed
accessor exists.** A genuinely hidden accessor DOES exist, but it is
BY-ADDRESS (a runtime pointer + a compile-time offset, `param_1+0x844`) —
see "Initial value / reset" below; neither the symbol grep nor the
raw-immediate-byte scan can find that class of access by construction,
since no absolute address is ever encoded at the write site. This is a
one-line general lesson for future pins of struct-embedded globals: a
by-address hidden writer is only found by cross-referencing a candidate
struct base's own field-offset documentation (here, `loader_ReadScfMetadata`'s
own header comment) against the target's computed offset from that base,
not by any grep or byte scan.

**Accessor table.**

| Function | VA | Op | Formula | Side index |
|---|---|---|---|---|
| `combat_DrlAccumulateComboMoraleAndVp` (`00462190`) | `:168` (write, VA `0x462454`) | `+=` | raw `delta`, unscaled; gated `delta<0 \|\| param_1==0` | first copied **attacker** struct's own `.side` (`iStack_32c`, see below) |
| `combat_DrlAccumulateComboMoraleAndVp` (`00462190`) | `:265` (write, VA `0x462442`-ish) | `+=` | raw `delta`, unscaled; unconditional | first copied **defender** struct's own `.side` (`iStack_13c`) |
| `input_ApplyRallyCommand` (`0044c850`) | `:10` | `+=` | `strength * payload[1] / -10` | `g_UnitDataTable[unit].side` |
| `input_ApplyRallyFailCommand` (`0044ca90`) | `:8` | `+=` | `strength * payload[1] / -10` | `g_UnitDataTable[unit].side` |
| `input_ApplyAttackCommand` (`0044d2b0`) | `:24-26` | `+=` | `strength * payload[8] / -5`, surrender sub-type (`payload[2]==3`) only | `g_CurrentPlayer` |
| `input_HandleUnitActionClick` (`00417d20`) | `:6-10` | read | compared against `combat_DrlCalcRallyCost` (`00463aa0`) | clicked unit's own `.side` |
| `combat_DrlCheckAttackMoraleAffordable` (`00464a70`) | `:54-58` (block) / `:59-65` (confirm) | read | `:54` `strength(DAT_005f3168) * rollCount / 5`; `:55` blocks unconditionally if pool short; `:59-65` else confirm-prompts, commits `rollCount` to the out-param on IDYES | attacking unit's own `.side` |
| `ui_ScenEditApplySettings` (`00470f90`) | `:117-123` | write | `_atoi` of two dialog fields (design-time) | literal (Union field, then Confederate field) |
| `FUN_00471310` | `:104-108` | write | `_atoi` of two dialog fields (design-time, sibling wizard page) | literal |
| `ui_ScenEditInitNewScenario` (`00470e70`) | `:47-48` | write | `= 0` (design-time "New Scenario" init) | literal |
| `ui_ScenEditDlg` (`004706c0`) | `:114-117` | read | `sprintf` display (design-time) | literal |
| `ai_FormatGameDate` (`004c4860`) | `:47-74` | read | title-bar readout, alongside `g_SupplyPoolConfederate`/`Union` | literal |

`FUN_00477660` is NOT itself a gameplay reader of this pool (correction
below) — it is the AI message-answer dispatcher (`FUN_00483e50`'s
autoplay auto-answer), and its `case 0x70` happens to consult
`g_SideMoralePool[0]` (Confederate slot, hardcoded) while auto-answering
`combat_DrlCheckAttackMoraleAffordable`'s own confirm modal.

Plus the BY-ADDRESS hidden accessors (below): `loader_ReadScfMetadata`
(`00471f80`, write), `save_WriteSafState` (`00408fd0`, read-for-serialize),
`save_ReadSafState` (`0040a990`, write).

**`00462190`'s side index, resolved from raw disasm (Task 8's own input).**
Ghidra's `iStack_32c`/`iStack_13c` are struct-copy artifacts, exactly as
flagged by this file's own decompiler-hazard method note above. Tracing
the stack frame (`objdump -d -M intel --start-address=0x462190
--stop-address=0x462700`, tracking `esp`'s cumulative displacement from
the prologue's `sub esp,0x3f0` + 4 pushes = `0x400`) shows `iStack_32c`
(`esp+0xd4`, canonical `esp-0x32c`) and `iStack_13c` (`esp+0x2c4`,
canonical `esp-0x13c`) are never independently assigned by any scalar
`mov [esp+X],...` anywhere in the function — they are READ-ONLY at their
one use each (`0x46243c`, `0x46268a`). Both fall inside a `rep movsd`
struct-copy destination range instead: the FIRST copy loop
(`0x4621b8`-`0x4621f8`) copies `g_ComboAttackerUnit`-based
`Cwg2UnitRosterRec` records (source base `00519e38`, count
`g_ComboAttackerCount`/`00519e7c`, stride `0xf8` = `sizeof
(Cwg2UnitRosterRec)`) to a destination starting at `esp+0x20` (canonical
`esp-0x3e0`, matching Ghidra's `local_3e0` declaration exactly);
`iStack_32c` at canonical `esp-0x32c` is `0xb4` bytes into that FIRST
copied record — and `re/types.h:141-142` already pins
`Cwg2UnitRosterRec::side @ +0xb4`. So `iStack_32c` IS
`g_ComboAttackerUnit[0].side`: the attacker block indexes by the actual
attacking unit's own side (`g_ComboAttackerCount` is always `1` on the
modeled path per this file's own `00519e7c` annotation, so this is simply
"the attacker's side" in the normal case). The SECOND copy loop
(`0x462203`-`0x462248`) copies `g_ComboDefenderUnits`-based records (source
base `00519e30`, count `g_ComboDefenderCount`/`00519e78`) to a destination
starting at `esp+0x210` (canonical `esp-0x1f0`, matching `local_1f0`);
`iStack_13c` at canonical `esp-0x13c` is `0xb4` bytes into THAT first
copied record, so it is `g_ComboDefenderUnits[0].side` — the FIRST stacked
defender's own side, not a per-defender re-derivation. Since every unit
stacked in one hex necessarily shares that hex's occupying side, using
defender slot `0` as the side index is safe in practice (all real
defenders in the loop share the same `.side`), but it is a genuine
by-address indexing choice a name-only reading could not have confirmed
without this raw-disasm trace — recorded here for Task 8's port of
`combat_DrlAccumulateComboMoraleAndVp` as `BattleState::moralePool`: index
the port's own per-side accumulator by `attacker.side` / `defender.side`
respectively (which is what a natural port would do anyway), not by
`g_CurrentPlayer` or any other candidate index — this raw-disasm pass
forecloses those alternatives.

**Initial value / reset — the hidden by-address writer.** The raw `.data`
bytes at file offset `0xea59c`/`0xea5a0` (VA `0x4ec19c`/`0x4ec1a0`, inside
`.data`'s raw-initialized region, not BSS) are `00 00 00 00` — link-time
zero, like every neighboring field in this struct. **But this pool is
seeded from the `.SCF`/`.SAF` `morale=[int,int]` INI key at every real
scenario load**, via a write this pin's Step 1 sweep structurally cannot
see: `loader_ReadScfMetadata` (`00471f80`) parses the INI file into
whatever buffer its caller passes as `param_1`, storing the `morale=` key's
two values at `*(int*)(param_1+0x844)`/`+0x848` (`:292-306` of that
shard) — no `DAT_004ec19c` symbol appears anywhere in this function or its
caller's decompile, because the address is computed at runtime from a
parameter, not baked in as an immediate. Its 4 call sites split into two
groups: `loader_ReadNscScenario` (`00405080:153`) and `FUN_004057a0`
(`:129`, same `newscen.c` module span, tentative/uncharacterized —
structurally a sibling scenario-metadata reader, not individually named
this pass, out of this task's scope) both call it with `param_1
=&g_CurrentSaveStem` — i.e. THIS global, confirmed live. `loader_ReloadRosterDatabase`
(`004aa7d0:291`) and `campaign_StartSelectedGame` (`004d72d0`, its own call
site shows a decompiler-dropped-argument artifact, `loader_ReadScfMetadata();`
with an empty printed arg list — same class of hazard as this file's
`combat_DrlApplyCasualtySeverity` out-param note above, not chased further
since the surrounding code plainly reuses the same `DAT_004f6178` buffer)
both pass `DAT_004f6178`, a `FUN_004de010`/`FUN_004df330`-allocated
scenario-BROWSER buffer (stride `0x8ec`, used throughout `0046f...`/`0044.9...`
UI code for a scrollable scenario-picker list) — a DIFFERENT memory
address, so these two call sites do NOT touch `g_SideMoralePool` at all;
they populate a preview copy for the browse list. `docs/formats/scf.md`'s
own corpus check (`engine/tests/corpus_gamedata_test.cpp`) confirms all
213 shipped `.SCF` files carry a `morale=` key with exactly 2 fields, so
in practice this seed always fires with a real, designer-authored value on
every real scenario load — the theoretical "key absent, field keeps
whatever `g_CurrentSaveStem` last held" case (the function only
NUL-zeroes a handful of OTHER byte/string fields at entry — `:36-51` of
that shard — never this int pair) cannot occur on the shipped content.
Neither `state_ResetUnitsForNewTurn` (`004c0970`) nor
`state_AdvanceTurnCampaign` (`004bf710`) touch this pair (absent from both
the symbol grep and the raw-byte scan) — the pool is NOT reset per turn or
per half; it accumulates for the whole battle session once loaded.

**Persistence.** The pool round-trips through the player's mid-battle
Save/Load Game feature via the SAME `morale=` `.SAF` key.
`save_WriteSafState` (`00408fd0:483-489`) serializes
`*(int*)(param_1+0x844)`/`+0x848` — called from `save_WriteGameIniSet`
(`0040b510:201`) with `param_1=&g_CurrentSaveStem`, so this writes the
LIVE, possibly Rally/combat-mutated current value, not a load-time
snapshot. `save_ReadSafState` (`0040a990:270-291`) restores it the same
way (an inline re-implementation of the same key-match/offset-write shape,
not a call to `loader_ReadScfMetadata` itself) — called from
`save_ReadGameIniSet` (`0040bfa0:120`) with the same base. No fields are
unpinned here: initial value, reset, and persistence are all settled with
citations, not left as an "unpinnable, recommend load-time reset" case.

**Port implications for Task 8 / Task 11.** `BattleState::moralePool`
(the port's name for this pair, per the plan's Decision 2) must: (1) be
seeded from `Scenario::morale[side]` — already parsed and corpus-verified
by the port's own `engine/src/gamedata/scenario.h:47` (`std::vector<int>
morale`) — at battle start, matching the original's scenario-load seed;
(2) NOT be reset at any turn/half boundary; (3) accumulate
`combat_DrlAccumulateComboMoraleAndVp`'s raw, unscaled delta every attack
(Task 8), indexed by `attacker.side`/`defender.side` per the raw-disasm
result above; (4) be debited by the Rally apply/fail handlers' `strength *
rollCount / -10` (Task 11) and gated by `combat_DrlCalcRallyCost`'s
(`00463aa0`, named this pass, `probable`; Task 10 owns its full formula
derivation) cost estimate before allowing a Rally click; (5) if the port
ever adds mid-battle save/load, persist this field the same way
`Scenario`'s other fields already round-trip — no NEW serialization
concept is needed, this is the same `morale` field already in
`Scenario::morale`, just mutated in place during a battle rather than only
read once at load; (6) **a third live consumer this pass surfaced, NOT
currently modeled by the port at all** (spec-review fix round,
2026-09-09): the original gates the ATTACK order's own surrender sub-type
(payload subtype `3`, selected by `input_HandleAttackClick`'s own
`DAT_004f4924` toggle) behind an affordability check against this SAME
pool — see the corrected accessor-table row for `combat_DrlCheckAttackMoraleAffordable` above and
the GH-issue paragraph immediately below. This is a disclosed gap, not
Task 8/11 scope unless the coordinator folds it in.

> **Follow-up issue text (paste as-is):** The original CWG2 gates a
> player-initiated ATTACK order's "surrender" sub-type (attack payload
> subtype `3`, selected by `input_HandleAttackClick`'s (`00416c10`) own
> `DAT_004f4924` toggle) behind an affordability check against the
> per-side morale pool (`g_SideMoralePool`/`004ec19c`, `re/notes/combat.md`'s
> Stage 10 Task 7 pin) — a mechanic the port does not currently implement
> at all. The gate is `combat_DrlCheckAttackMoraleAffordable` (`00464a70`, called from `combat_DrlCanWeAttack`,
> `00491260:72`, itself reached from `input_HandleAttackClick`): it computes
> `cost = strength(DAT_005f3168) * rollCount / 5` where `rollCount` (1-5)
> is the smallest roll clearing a `combat_DrlCalcAttackNumber`-based
> threshold (`combat_DrlCheckAttackMoraleAffordable:44-53`); if `pool[attacker.side] < cost` it
> BLOCKS the attack unconditionally (`:54-58`, a plain acknowledge-only
> modal, no player choice); otherwise, when `cost>0`, it raises a Yes/No
> CONFIRM modal and only commits on the player's confirmation (`:59-65`),
> writing `rollCount` into the submitted attack command's own `payload[8]`
> — which `input_ApplyAttackCommand`'s (`0044d2b0:24-26`) surrender-subtype
> handler then re-debits from the SAME pool as `strength(DAT_005f3168) *
> payload[8] / -5`. The port's attack-order path
> (`engine/src/rules/combat.cpp`) has no equivalent cost check, confirm
> prompt, or debit for this attack sub-type — the "compel surrender" attack
> option and its morale-pool cost are entirely unmodeled. Needs a new UI
> confirm flow plus a new attack-order code path, not just a data change;
> tracking as its own follow-up rather than folding into Task 8 (ports
> `combat_DrlAccumulateComboMoraleAndVp`) or Task 11 (ports the Rally
> cost gate/debit), since it's a third, independent consumer of the pool.

**Unpinned, explicitly:** none for this pool's own life-cycle. The one
open, out-of-scope item is `FUN_004057a0`'s own full characterization
(name/role beyond "a `loader_ReadScfMetadata(&g_CurrentSaveStem,...)`
caller in the `newscen.c` module span") and `campaign_StartSelectedGame`'s
own decompiler-dropped-argument artifact at its `loader_ReadScfMetadata()`
call site — neither affects this pin's own conclusions (both are already
excluded/included correctly above on independent evidence), but a future
pass characterizing either function should re-confirm this section's
"does/doesn't touch `g_CurrentSaveStem`" verdicts against a fresh read.

### `comboMoraleAndVp` VP/pool accrual ported (Stage 10 Task 8, closes GH #21, 2026-09-10)

The VP half of `00462190` (this file's own "VP double-count DIVERGENCE
CHECK" above, previously left as an explicit follow-up backlog item since
it was confirmed NOT a double-count against the port's existing hex-capture
VP source, `rules/movement.cpp`) is now ported, alongside the per-side
morale pool this file's own Task 7 pin (immediately above) documents.
`engine/src/rules/combat.h`'s own `comboMoraleAndVp` citation carries the
full formula pin; summarized here for this section's own record.

**`param_1`'s meaning, resolved.** The Task 7 pin above left `param_1` at
the `FUN_00462190` call site inside `0048e740` (the kRangedMutual/
artillery-duel wrapper) as "a global, `DAT_004f9ef8`, not traced this
pass." It didn't need a fresh trace — that shard already shows it:
`0048e740_FUN_0048e740.c:40` initializes `DAT_004f9ef8 = 0` at function
entry, and `:51` sets it to `1` only when `g_ComboDefenderUnits[0].side ==
g_ComboAttackerUnit[0].side` — a same-side ("friendly-fire"/mutual
artillery duel) combo flag, not an opaque unknown. The other 5 of 6 real
call sites push a literal `0` (`0048aba0`/`0048c510`, both dispatches,
`0048dee0`'s sole call). Since this port's `resolveAttack` only ever
targets an enemy-occupied hex (attacker.side != defender.side is an
invariant of every attack the port models, on every dispatch), `param_1`
is 0 at every call this port makes on every real path — so the attacker
gate (`delta<0 || param_1==0`) collapses to unconditionally TRUE for every
attack the port resolves. The port still implements the general formula
faithfully (`comboMoraleAndVp`'s own `attackerDefenderSameSide` parameter)
rather than hardcoding "always open" — the real call site
(`combat.cpp`'s apply site) passes the literal same-side comparison
(`attacker.side == primaryDefender.side`), which is always false in
practice, matching this finding exactly rather than assuming it.

**SUPERSEDED (Stage 14 #10, T6 `59a9938`/`8100ee5`):** the "only ever
targets an enemy-occupied hex" invariant above no longer holds. An indirect
miss can scatter onto a friendly-occupied hex (P-12), so `resolveAttack`
now passes `AttackResult::friendlyFire` as the same-side flag; on friendly
fire the attacker pool/VP write survives only for a negative delta, and the
reported `AttackResult::attackerMoraleChange` is the gated
`attackerPoolDelta` (`00462190:166-175` gates `g_AttackerGlobalMoraleChange`).
For every non-friendly attack the gate is still always open. See "Stage 14
close-out" at the end of this file.

**Port shape.** `MoraleDelta` gained `attackerPoolDelta`/`defenderPoolDelta`
(raw, unscaled -- `BattleState::moralePool[side] +=`) and `attackerVp`/
`defenderVp` (`roundHalfAway(delta * 10.0 * 0.01)` -- `vpHexValue[side]`/
`vpAccrued[side] +=`), computed and zeroed-when-gated INSIDE
`comboMoraleAndVp` itself so the apply site (`combat.cpp`, where
`comboMoraleAndVp` is called) is a plain "add these to state" with no
re-derivation of the gate. `attackerDelta`/`defenderDelta` themselves stay
completely unchanged (a regression guard, not a new claim) -- gating them
too would be behaviorally inert given the always-open finding above, so
the port doesn't re-derive an always-true gate a second time.

## Wave 5 Task M (2026-07-23) — the combat-choice modal: "fish in a barrel"
## (Arm A) / Specialist target picker (Arm B), and a corrected effect table

Two real, player-facing two-button dialogs, both gated on a live-occupancy==2
target hex (`state.unitsAt`'s LIVE, corpse-evicted count — Wave 5 Task C),
both answered through the SAME shared global, `DAT_004f9ee8`. Ported as
`StackTargetChoice`/`StackChoiceModal` (`rules/combat.h`).

**Arm A — the ranged "fish in a barrel" split** [RE `FUN_00490430:139-144`]:
gated on the attacker's own weapon Range>=2 (the function's own entry asserts
`Range>2` — `if (iVar2<2) AssertFail("range>2")` — so this whole call site is
unreachable below Range 2). String `string_2` entry 23 ("General, should we
target the enemy battery?\nOr blast 'em all, like fish in a barrel?"),
buttons via `FUN_00483e50(0x69,3,0x276b,...)`.

**Arm B — the Specialist target picker** [RE `combat_DrlCanWeAttack`
`00491260:91-98`]: gated on the attacker's own UNITTYPE class==3
(Specialist). String `string_2` entry 24 ("Which unit shall our
sharpshooters harass, Sir?"), buttons via `FUN_00483e50(0x68,3,0x276a,...)`.
Feeds the existing Specialist single-defender collapse (`00495ea0:79-89`,
this file's "Stage 7 Task 9 Wave 2, owner bug #2" section above) — the
collapse's OLD default (before this task) read `DAT_004f9ee8`'s raw,
never-set `.data` rest-state byte (0, RVA 0xf9ee8) as if it were the modal's
own intended default. It coincidentally matched the SWAP-to-artillery
branch, but that was an artifact of the port never running the modal's own
side-effect code, not the real default — see the paragraph below.

**Shared flag semantics, both dialogs.** Both call sites write
`DAT_004f9ee8 = 1` UNCONDITIONALLY first, then conditionally write it back
to 0 — Arm A: `if (iVar2 != 0x92b) DAT_004f9ee8 = 0;` (0x92b = the SECOND/
left-hand button); Arm B: `if (iVar2 == 0x929) DAT_004f9ee8 = 0;` (0x929 =
the FIRST/right-hand button, shared control id across both dialogs' own
tables). So a REAL click's baseline is always 1 ("stays 1" = the
left-hand/default button in both dialogs), never the rest-state 0 the
un-clicked global happens to hold — `StackTargetChoice::kNone` now
reproduces that same "stays 1" baseline, not the old rest-state coincidence.

**AI defaults** [RE `FUN_00477660`, the AI message-answer dispatcher]: case
`0x69` (Arm A) returns `0x92b` — the SAME "stays 1" value, i.e. "Both
Units". Case `0x68` (Arm B) returns `0x92a` — also "stays 1" for that
dialog's own flag reading, i.e. "Just Combat" (the collapse's no-swap
branch, targeting the non-artillery occupant). Both AI defaults are
therefore the SAME code path a human's un-clicked baseline would take —
deterministic, no RNG, no modal.

**Button-table corroboration** [RE `FUN_0047d0b0`, the button-table
dispatcher `FUN_00483e50` calls — cases `0x276a`/`0x276b`]: both tables
declare their FIRST button at the shared control id `0x929` ("Just
Artillery" in both dialogs' own string_16 rows, #247/#249) and their SECOND
button at the dialog-specific id (`0x92a`/`0x92b`, "Just Combat"/"Both
Units", #250/#248) — exactly the value `FUN_00477660` returns as the AI's
own default in each case. The oracle screenshot places Arm A's slot-2
("Both Units") on screen-LEFT; since Arm B's table declares the IDENTICAL
slot-1/slot-2 pattern, its own slot-2 ("Just Combat") reads as screen-LEFT
too by the same structural parity — i.e. BOTH dialogs lay out
[default/AI-answer button] LEFT, ["Just Artillery"] RIGHT. Ported via
`ConfirmModal`'s own `confirmed()==false` (LEFT) / `confirmed()==true`
(RIGHT) convention, matching its pre-existing "No LEFT / Yes RIGHT" idiom.

**The corrected Arm A effect table** [RE `FUN_0048e740:112-130`, the
Range>1 wrapper's own forward per-defender loop]. First implementation pass
(team-lead's own brief) read the table as: Just Artillery → Range>=2
defender x1.25 / Range<2 defender x0.25; Both Units → Range>=2 defender
x0.75 / Range<2 defender **x1.0 (untouched)**. That last cell is WRONG.
Re-derived this task two independent ways — a goto-trace of the decompiled
C, AND a raw x86 disassembly (capstone, `gamefiles/WIN95/Cwg2.exe`, VA
`0x48eae9`-`0x48eb4c`) — both agree:

```
range>=2 (ebp>1, ebp = defender's own weapon Range):
  if (numDef==2 && flag==0) fp *= 1.25            ; _DAT_004ea4a0
  jmp 0x48eb31                                     ; straight to the shared tail below
range<2 (ebp<=1):
  if (numDef==2 && flag==0) fp *= 0.25            ; _DAT_004ea478
  (falls through, no jump, into the SAME 0x48eb31 tail)
0x48eb31 (the SHARED tail BOTH range arms reach when numDef==2):
  if (flag != 0) fp *= 0.75                        ; _DAT_004ea4a8 -- UNCONDITIONAL on range
```

So the real table is:

| choice | Range>=2 defender | Range<2 defender |
|---|---|---|
| Just Artillery (`flag==0`) | x1.25 | x0.25 |
| Both Units (`flag!=0`, AI/no-click default) | x0.75 | **x0.75** |

Both range arms converge on the IDENTICAL `flag!=0 -> x0.75` gate at
`0x48eb31` — the Range<2 arm reaches it via an unconditional `jmp` (Arm A's
own `if (numDef==2) { ...; goto LAB_0048eb31; }`), the Range>=2 arm reaches
it by straight fallthrough (`cmp ebp,1 / jg 0x48eb31` skips the Range<2
block entirely, landing directly in the tail). There is no code path where
a Range<2 defender's fp escapes this gate while `flag!=0` — the x1.0
reading has no basis in the actual jump targets. Constants raw-PE-verified
(file offsets, `_DAT_004ea478`=0.25 @ 0xe8e78, `_DAT_004ea4a0`=1.25 @
0xe8ea0, `_DAT_004ea4a8`=0.75 @ 0xe8ea8) — all three MATCH the original
brief's own citations; only the CONTROL-FLOW reading of which cell the
0.75 gate covers was wrong. Ported in `firePowerCore` (`combat.cpp`), see
that function's own inline citation for the exact port-side gate; tested
in `combat_test.cpp`'s "Arm A stack-target-choice split" case (hand-computed
exact values, mutation teeth on both the 1.25/0.25 swap and a Both-Units-
vs-Just-Artillery inversion).

## Wave 6 Task A (2026-07-25) — the choice modal must not fire ahead of
## eligibility; Arm A is decomp-faithful, Arm B is a DELIBERATE divergence

Owner repro: a LIMBERED artillery piece attacking a live 2-stack got the
Arm A "fish in a barrel" modal, and only THEN, after the human answered, was
the attack rejected by the unlimber gate (Wave 5 Task U) — a doomed attack
still showed the choice. Port bug: `resolveOrDeferStackChoice`
(`battle_screen_input.cpp`) called `stackChoiceRequired` with no eligibility
check at all. Fixed via `BattleScreenInput::attackWouldExecute`: probes
`canAttackHex`/`prepareAttackFormation`/`checkAttackMpCost` — the exact three
calls `resolveAttack` itself makes, in the exact same order — on a throwaway
copy of the battle state, and only offers the modal when all three pass.

**Arm A (`FUN_00490430`) — decomp-faithful.** The function's own gate order
is busy/unlimber/MP/range/supply (`:47-63`) → an early `return` on any
failure (`:131-134`, `iVar1` set, no dialog) → the modal trigger only at
`:139-144`. The ORIGINAL never shows Arm A's picker for a doomed Range>=2
attack either — `attackWouldExecute`'s probe just makes the port match that.

**Arm B (`combat_DrlCanWeAttack`, `00491260`) — DELIBERATE divergence,
corrected after a spec-review catch on this task.** A direct decomp read of
`00491260:78-98` (reviewer, this task) shows the Specialist modal trigger at
`:91-98` fires UNCONDITIONALLY on `class==3 && occupancy==2` — only the
"busy" and "no move-path" early rejections run before it. An MP-shortfall or
move-up-reachability failure sets the function's own `iVar1` result but does
NOT skip the modal: the picker still shows, and the attack rejects
AFTERWARD, once the human has already answered. So the ORIGINAL genuinely
does show a doomed Specialist picker in the MP-short/move-blocked cases —
this port's `attackWouldExecute` probe is *more restrictive* there, not
decomp-symmetric with Arm A.

**Coordinator ruling (owner-principle, binding):** keep the uniform
suppression for BOTH arms anyway. The owner's own stated principle behind
this task ("clearly I shouldn't [see the modal] since no attack is
possible") covers Arm B exactly as much as Arm A, even though Arm B's own
source function doesn't structurally enforce it. This is a documented,
deliberate port-side simplification/improvement, not a fidelity claim about
`00491260`'s own control flow — flagged here so a future RE pass doesn't
"fix" `attackWouldExecute` back into decomp-symmetry with `00491260` and
reintroduce the doomed-picker UX the owner explicitly rejected.

Regression test: `battle_screen_test.cpp`'s Wave 6 Task A section, "a
class-3 Specialist attacker on a live 2-stack whose attack fails on MP
(not busy/no-path) does NOT open the Specialist picker either -- deliberate
port divergence from 00491260:78-98's own unconditional trigger" — mutation:
removing `attackWouldExecute`'s gate from `resolveOrDeferStackChoice`
reopens the modal, failing the test.

## Stage 8 Task 4 (2026-07-26) — `0048a490`'s retreat-hex admission is a
## SINGLE UNIFORM gate, not an empty-first / stack-fallback split (issue #9)

Re-read of `re/export/decomp/0048a490_combat_DrlFindRetreatHexSearch.c` (the
`param_4==0` search-mode branch, `:56-138`) to settle the ordering question
this task's own brief raised. Per candidate direction, in the fixed 5-
direction table order (skipping the direction back toward `param_3`, the
away-from hex): `FUN_004dca30(candCol, candRow, pCVar7, 1)` is called and,
if it returns nonzero, the function returns THAT hex IMMEDIATELY (`:60-63`
and its four sibling blocks) — there is no branch anywhere in this function
that inspects `unitOccupancy` BEFORE calling `FUN_004dca30`. `FUN_004dca30`
(`re/export/decomp/004dca30_FUN_004dca30.c`) is itself the general
"can-enter" gate: passability (`FUN_00475620`), then occupancy-count
(`state_CountHexUnitMatches`) — 2 occupants (cap) -> false; for exactly 1
occupant, first a self-hex check (`:25-28`, the occupant IS the mover's own
unit -> trivially `true`), THEN a side/faction compare (`:29-31`,
`if (param_3[0x2d] != local_44) return false;` — CONFIRMED, not just
structural: `param_3` is `int*` so `param_3[0x2d]` reads dword-index 0x2d =
byte offset 0xb4 into the mover's roster record, and `re/types.h:142` already
pins `Cwg2UnitRosterRec::side` at exactly `@0xb4` from independent evidence
(loader.md/combat.md's own DRL data-plumbing offset table) — so this branch
is the mover-vs-occupant SIDE check, mismatched sides reject outright, and
mirrors this port's external `side==mover.side` condition exactly, per the
Stage 7 movement.h:133-139 factoring precedent), THEN the Stack-column
compare (`:32-42`, `param_3[0x18]` mover vs the occupant's `local_98`),
same-Stack -> false, different-Stack -> falls through; 0 occupants trivially
clears this whole stage — then a final terrain check (`FUN_00415680`). So an
EMPTY hex and a STACK-COMPATIBLE same-side occupied hex pass this exact same
gate and are indistinguishable to `combat_DrlFindRetreatHexSearch`'s caller
— **there is no empty-first preference**. The only ordering that exists is
the fixed direction-table order per ring (see the SEPARATE port-side
away-distance-sort note below — a deliberate replacement, not a tie-break
*for* this same open item).

The `unitOccupancy==1 && side==mover.side` check further down in each
direction's block (`:64-69` etc.) only runs as a FALLBACK, and only reaches
there at all when `FUN_004dca30` already returned false (i.e., the hex is
occupied but Stack-INCOMPATIBLE, or blocked by terrain/cap) — it queues that
hex as a root for one more ring of recursive search
(`combat_DrlFindRetreatHexSearch(unit, thatHex, currentHex, 0, depth-1)`,
`:127-138`), it does NOT admit the hex directly. Confirms the existing pin
(combat.h ~:604-617, combat.cpp ~:1268-1272): `FUN_004dca30` is exactly
`stackPairAllowed`+cap-2+passability, called uniformly on every hex offered
by the direction table, whether currently empty or occupied.

**Occupancy admitted:** `state_CountHexUnitMatches` returning 2 (cap
already full) is an unconditional `false` inside `FUN_004dca30` regardless
of Stack — matches this port's existing cap-2 handling elsewhere
(`movement.cpp`'s `stepCost`). No different cap-2 arithmetic appears in this
function; the Stack-pair compare only runs in the 1-occupant case.

**Two DISTINCT ordering deviations, not one** (fix-round clarification —
these were previously conflated in this same section): (1) `0048a490`'s own
fixed 5-direction permutation table (`local_78`'s hand-built index sets,
`:19-49`) has an ambiguous exact tie-break shape within the ORIGINAL's own
algorithm — ~~combat.md's own OPEN item, "bounded, shape-read, not walked
branch-by-branch," unrelated to this task and NOT resolved here~~ (Stage 14
close-out: no longer an open RE question — the original's five-direction
recursive search with budget 10 and its exactly-one-friendly fallback are
recorded as an unported search difference, tracked by the Stage 14
retreat-search follow-up issue; see "Stage 14 close-out" at the end of this
file). (2) This
port's `findRetreatHex` does not implement that permutation table at all; it
walks `hexNeighbors`' fixed order re-sorted by AWAY-DISTANCE from the
attacker, a DELIBERATE, playtest-driven divergence from the original's own
direction scheme (Stage 6 playtest bug 11, documented in full at
`combat.cpp:1238-1246` — without it, a diagonal attacker could retreat a
defender CLOSER to itself). Item (2) is a wholesale replacement of the
original's ordering, not a "tie-break policy" answering item (1)'s
ambiguity — the two are independent questions and this task's own
admission-gate finding (no empty-vs-occupied preference) holds regardless of
which of the two orderings is in effect, since neither empty nor
Stack-compatible-occupied candidates get special-cased by either scheme.

**Port fix (`findRetreatHex`, `combat.cpp`):** admit an occupied candidate
directly (return it, same priority as an empty hex — the away-distance sort
is the only ordering) when `occ.size()==1 && side==mover.side &&
stackPairAllowed(unitStackOf(mover), unitStackOf(occupant)) && passable`.
The existing "same-side occupied -> queue as a deeper-ring frontier root"
fallback is UNCHANGED (still fires when the direct-admission test fails —
matches `0048a490`'s own fallback shape) and untouched by this task; a
`occ.size()==2` (or incompatible-Stack) same-side hex still only gets the
one-ring-deeper fallback treatment, never direct admission.

## Stage 8 W3 — the per-attack org/health decrement package (the break-speed fix)

Investigation triggered by the owner's oracle dyntrace (2026-07-31,
`re/extracted/dyntrace-oracle-w3/`): a paused-modal, 5-real-attack capture of
Hall's Bde (HARDEE1 id 2021, defender, hex 6959) that PROVED live per-attack
stat7/stat8 decrement fires, refuting a prior static sweep's dead-code
verdict. This section is the full resolution: the dead alternative, the real
mechanism (two additive components, each firing a wrapper-dependent number of
times per attack), full validation against all 5 real attacks on BOTH roles
(defender AND all 5 real attackers, corrected from an initial wrong-unit
misread), and everything still open.

### The dead alternative — `FUN_004971a0` ("DRL_set_new_org_and_health")

`FUN_004971a0` does the same conceptual job (roster `+0x74`/`+0x78` org/
health, floor-clamp at 1, `[0,99]` clamp variant) and IS what a naive
Ghidra-decompile-only sweep finds first — but it is confirmed **dead on
every live path**, by an exhaustive raw-`objdump` census, not just a
plausibility argument. All 7 raw call sites to `004971a0` trace to
`combat_DrlDoCombatRule` (`00492130`) cases 0x12/0x13/0x14/0x15, or to
`combat_DrlCheckMoraleForRetreat` (`00494880`, cases 8/9), or to
`combat_DrlTakeEffectOfBeingShot` (`00493a80`, cases 7/0xc). Every single
literal argument at all 76 calls to `combat_DrlDoCombatRule` in the whole
binary (63 direct + 13 via `combat_DrlLoopThroughDefendersWithRule`) was
enumerated this pass: CR 6, 7, 8, 9, 0xa, 0xb, 0xc never appear anywhere, as
literals or as a traceable computed value. The prior sweep's *conclusion*
(dead) was right; its *chain* was garbled — it had followed a DIFFERENT,
unrelated non-DRL dispatcher's forwarders (`FUN_004c8df0`/`004c8c40`), not
the live `combat_DrlDoCombatRule`. `combat_DrlDoCombatRule` case 6
(`CR_DEFENSE_CALC_FIRE_POWER`) calls `FUN_00494350`
(`combat_DrlCalculateDefenseFirePower`), which itself directly calls CR
0x12/0xe/0xf/0xd with literal args — a real, plausible-looking chain into
`004971a0` — but `FUN_00494350` has exactly ONE caller in the whole binary
(case 6's own body), and CR 6 is never dispatched by anything. Dead end,
confirmed to the instruction.

### The real mechanism — two additive components, both drlform.c

Neither has an enter/exit debug trace pair (unlike most of drlform.c), which
is likely why a Ghidra-decompile-first sweep never surfaced them; found this
pass by exhaustively censusing every `sub`/`add` instruction in the whole
`.text` section against roster `+0x74`/`+0x78` with the `g_UnitDataTable`
base pointer (`0x7d0fc0`), then Ghidra-decompiling each hit directly (raw
`objdump` alone mis-parsed a couple of stack offsets in this family — the
same "dropped/mangled args" hazard flagged for the DRL functions generally;
resolving via the project's existing Ghidra project rather than hand-parsed
bytes was the fix).

**Component 1 — terrain-based, `combat_DrlApplyTerrainOrgDamage`/
`HealthDamage` (`00466730`/`00466870`)**. Signature `(unitIdx,
severityClass)`. Reads `state_BuildTerrainEffects(unit, unit's OWN current
hex)` and picks a raw magnitude by `severityClass` — 2 → `O-Form`/`H-Form`
(TERRFX cols 17/18, `+0x3c`/`+0x40`, used only by `state_ApplyFormationChange`
0045dc00's formation-toggle cost, not a combat path); 3 → `round(O-Defend *
0.5)`/`round(H-Defend * 0.5)` (cols 25/26, `+0x5c`/`+0x60`, the DEFENDER
role); 4 → `round(O-Attack * 0.5)`/`round(H-Attack * 0.5)` (cols 23/24,
`+0x54`/`+0x58`, the ATTACKER role, `g_ComboAttackerUnit`). `0.5` is
`g_FormulaSeverityCap` (`004ea268`). N = `abs(raw)`, `+
combat_DrlTurnScheduleDamageBoost()` (`00466610`) when N>0. Result fed to
`combat_DrlRollStatDamage` (`00466b80`, mode 0) and subtracted from the
stat, floor-clamped at 1.

**Component 2 — casualty-severity-based, `combat_DrlApplyHotLeadOrgDamage`/
`HealthDamage` (`00467640`/`004674e0`, own debug strings
`DRL_f_org_hot_lead for unit#`/`DRL_f_health_hot_lead for unit#`)**. Found
while chasing a residual gap in Component 1's own validation (below) — a
SECOND, independent, ADDITIVE stat cost, called immediately after
`combat_DrlApplyCasualtySeverity` in every per-hit resolution step across all
four `do_the_combat` wrappers. Signature `(unitIdx, casualtySeverityRatio)`
— the SAME per-hit severity ratio `combat_DrlApplyCasualtySeverity` computes
for casualties, NOT terrain. Formula (raw-PE-confirmed constants this pass):

**The two twins are NOT formula-identical** — spec-review catch, reviewer
read both decompiles side by side (`004674e0:31` vs `00467640:32`): the
DENOMINATOR computation (the `pct /= (...)` step, when `DAT_004ffe2c==0`) is
byte-identical between the two, both using `g_FormulaSeveritySatDenomWeight`
(3.0). But the FINAL scaling multiply differs — health's own final term
uses `g_FormulaSeveritySatDenomWeight` again (3.0, `004ea228`), while org's
own final term uses a DIFFERENT constant, `g_FormulaSeverityLongRangeBonus`
(1.5, `004ea258`, raw-PE-confirmed this pass) — objdump-confirmed at
`004674e0:0x4675ae` (`fmul qword ptr [0x4ea228]`) vs `00467640:0x46770e`
(`fmul qword ptr [0x4ea258]`). Using one shared pseudocode with a single
final multiplier (this section's own prior text) would DOUBLE the org
decrement relative to the real bytes. Per-stat forms:

```
# shared by both (identical):
pct = casualtySeverityRatio * g_FormulaPercentScale        [100.0, 004ea298]
if DAT_004ffe2c == 0 (normal branch):
    pct = pct / (g_FormulaOutnumberedRoutRatio              [4.0,  004ea230 -- SAME global
                  - (50.0 [004ea358] - pct)                  combat_DrlRoutCheck's own
                    * g_FormulaAttackNumberFinalScale         4x-outnumbered gate uses]
                    [0.02, 004ea308 -- SAME global
                     combat_DrlCalcAttackNumber uses]
                    * g_FormulaSeveritySatDenomWeight [3.0, 004ea228])
else:
    pct = FUN_004de1a7(casualtySeverityRatio)   -- uncharacterized alternate branch,
                                                    DAT_004ffe2c not chased (possible
                                                    night-combat flag, unconfirmed)

# HEALTH (004674e0) final multiplier:
N_health = round(pct * g_FormulaSeveritySatDenomWeight [3.0, 004ea228]) + boost when N>0

# ORG (00467640) final multiplier -- DIFFERENT constant:
N_org = round(pct * g_FormulaSeverityLongRangeBonus [1.5, 004ea258]) + boost when N>0

delta = combat_DrlRollStatDamage(unit, N, 0)
stat -= delta, floor-clamp at 1
```

**Shared roll, `combat_DrlRollStatDamage` (`00466b80`)**. Signature
`(unitIdx, N, mode)`. Percent chance `p`: difficulty byte `DAT_005f3df8`==0
→ 65 (the owner's confirmed Beginner setting); ==1 → 50; ==2 → `rearAttackBonus
(15 if mode!=0 AND a recent-attack hex-direction check via FUN_00434080 AND
the other unit's formation==1, else 0) - 20 + round((LeaderRecord::u7 * 2.0
[g_FormulaSeverityRatioBias, 004ea1c0] + stat10 [roster +0x84] + stat11
[roster +0x88]) * 0.25 [g_FormulaSeverityRatioScale, 004ea238])`. **Leader
input correction**: this is `LeaderRecord::u7` (the port's already-flagged
ambiguous influence/organization/loyalty cluster field, `engine/src/gamedata/
roster.h`), read via `combat_DrlBuildLeaderInfluenceBlock`'s (`0044aed0`)
blended `+0x6c` output slot — NOT a weapon field (this investigation's own
first-pass misread, corrected here). `roster.h`'s own comment that this
field's "sole reader... stays unported" is **superseded**: it has a second,
live reader. Then: `rng_SrandCrt()` reseed (every single call — see the CRT
policy note below), N independent `rng_RandCrt()%100<p` trials, returns the
success count (0..N) — the final stat delta, hard-capped at N regardless of
p or difficulty. Same roller (mode 1, restore direction) is also called by
the Rest/DigIn order appliers `FUN_004669a0`/`FUN_00466a80` (`gamedata/
terrfx.h`'s own citation) and by a candidate retreat-settling pair (below).

**Boost, `combat_DrlTurnScheduleDamageBoost` (`00466610`)** — deterministic,
not random: 0/4/2 keyed by `*(int*)(&DAT_007d0d20 + g_TurnScheduleIndex*0x14)`
(field 0 of a per-turn-schedule record) being 0/1/other. **FULLY PINNED
(Stage 8 W3 follow-up, 2026-07-31)**: this is the SAME day-phase code
`orders.md` §9 already reads as its own rest/dig-in `timeOfDayBonus` (0
day / 4 night / 2 twilight — identical numbers, identical field), and the
SAME field `state_AdvanceTurnCampaign` (`004bf710`:206) reads a third time
to gate the Night/Dawn/Dusk audio cue (`if (field∈{1,2,3})
audio_StartSample()`, av.md/unitgfx.md's already-documented Stage 7 Task
10 turn-cue pin). Three independent consumers, one table, one semantics —
not three separate unrelated structures as this row previously framed it,
and NOT the key to a separate unresolved mechanism: the turn-boundary
auto-recovery dispatch (below) does not read this table at all — its own
dispatch site was found directly (`orders.md` §5d). Upgraded from "unchased
table key, approximate as constant" to **fully portable**: the port
already carries this data (`turn_schedule.h`, Stage 6), so this boost can
be a real lookup rather than an approximated constant. The same table
ALSO surfaces in `ai_DrlEmitGroupOrders`'s own Rest-forcing overrides
(`ai.tsv`) — a fourth, AI-side consumer of the identical day-phase code,
left uncross-referenced in detail here (out of this section's own scope).

### Firing count per attack — depends on wrapper AND outcome; per-EXCHANGE, not per-role

Terminology fix (spec-review catch): "1×"/"2×" below counts EXCHANGES (a
resolved attacker-vs-defender fire event), not individual function calls —
every exchange fires BOTH a defender-role call and an attacker-role call
(one terrain-pair call + one hot-lead-pair call each), so a "1× exchange"
wrapper still makes 2 terrain-pair calls and 2 hot-lead-pair calls total
(one per role), and a "2× exchange" wrapper makes 4 of each.

**Melee (`0048aba0`, and its rear-attack redirect `0048c510`, structurally
identical) is CONDITIONAL, not a flat 2×.** Full-body read: the first
exchange (defender return-fire pre-step + attacker's main fire, both roles'
terrain+hot-lead pairs) always runs. A local outcome flag (`local_14` in the
decompile, initialized 0) then gates the SECOND exchange (`0048aba0:458-577`
— another defender return-fire step + attacker main fire, both roles again):
`local_14` is set to 1 on a successful hex-capture move-in, or forced to 2
(`LAB_0048b6a3`) when the defender's retreat/rout/destroy outcome code
(`DAT_00519e48`) is nonzero; the whole second-exchange block
(`if (local_14 != 0) { ... }`, `:343-347`) is **skipped** only when
`DAT_00519e48==0` (defender still standing) AND the hex is still occupied
(no capture) AND `g_HthcfMode==0` — i.e. skipped specifically when the fight
resolved with the defender steady, in place, and hand-to-hand-combat-factor
mode off. **STALE POLARITY, CORRECTED below (Stage 8 W3 fix round, "Build
task landed" section): this paragraph's own `g_HthcfMode` conjunct is
backwards — the skip is actually gated on `g_HthcfMode!=0`, not `==0`; see
that section for the raw-disasm re-read and the resulting port rule
(`secondExchangeFires` unconditional).** `0048c510` has the identical gate
shape (`:611-703`, same `local_14` pattern). **All 4 real melee attacks in
the owner's oracle
(a2/a3/a4/a5) happen to land in the 2-exchange branch** — confirmed by their
tuples fitting the 2× ceiling below, not by re-reading `local_14`'s runtime
value directly — so the oracle validates the 2× case; the 1× (skipped
second exchange) case is a real code path this table must still name.

**`0048dee0` (short/single-defender) and `0048e740` (long-range, mutual
fire) are flat, unconditional 1× exchange** — no `local_14`-style outcome
gate found in either body (confirmed by a full-body read of both this
round). `0048e740` additionally runs its own internal return-fire sub-step
within that single exchange (both roles' pairs still fire only once each).

> **Superseded by Stage 16 T1 pins (2026-11-20), Q7, Q16:** `DAT_00519e48` is the
> **attacker's** outcome, not the defender's, and the gate's polarity is the reverse of both
> readings here: an ordinary melee has **one** exchange; the second runs only for a Charge
> (`[0x4ee808] != 0`) whose attacker's outcome is 0 and whose target hex is still occupied. The
> supply deltas in the same dumps show one exchange in each of a2–a5 (Stage 16 Q7 "Oracle
> check"), so the four "2×" rows below are wrong and the component fit built on them needs
> redoing. `0048e740` has no return-fire sub-step outside the counter-battery block.

| Wrapper | Kind | Exchange count | Terrain-pair calls (component 1) | Hot-lead-pair calls (component 2) |
|---|---|---|---|---|
| `0048aba0` (melee, primary) | direct dispatch, weapon range-class ≤1 | **1× or 2×**, conditional on `local_14` (above) | 2 or 4 (1 defender-role + 1 attacker-role call per exchange) | 2 or 4, same gating |
| `0048c510` (rear-attack redirect of `0048aba0`) | reached only via `combat_DrlCheckRearAttack` | 1× or 2×, same `local_14` gate | 2 or 4 | 2 or 4 |
| `0048dee0` (short/single-defender) | direct dispatch, range-class ==1 | 1×, unconditional | 2 (1 defender-role + 1 attacker-role) | 2 |
| `0048e740` (long-range, mutual fire) | direct dispatch, range-class >1 | 1×, unconditional | 2 | 2, **PLUS the duel block below when its own gate opens** |

Full-body reads of `0048aba0` (772 decompiled lines) show the terrain pair's
calls sit at 2 of the 4 documented `CR 0x1c` recurrence points in that
wrapper (the other 2 are morale-only refreshes, no stat cost) — one pair of
recurrence points per exchange, matching the conditional-2× structure above.

**Validated-vs-general-rule framing**: the table above states the general
control-flow shape, instruction-verified; the owner's 5-attack oracle
validates the 2×-melee and 1×-arty rows specifically (below) — it does not
independently exercise the 1×-melee (`local_14==0`) branch or the duel
block's own repeat-fire path.

### Counter-battery/artillery duel block (`0048e740:~206-296`) — DOES decrement stats, corrected

**Prior text here was WRONG** (spec-review catch) — it claimed the duel
block "does NOT call either decrement component." Re-reading the inner loop
directly (`:269-271` in the decompile, bounded by `DAT_00519e7c` =
`g_ComboAttackerCount`): after `combat_DrlAttackSeverity`/
`combat_DrlApplyCasualtySeverity` resolve casualties for that iteration, the
SAME loop body calls `FUN_004674e0(*piVar10,...)` /
`FUN_00467640(*piVar10,...)` — the HOT-LEAD pair (component 2), once per
attacking sub-unit stacked in the combo. **Corrected scope**: the duel loop
replays casualties AND the hot-lead (component 2) decrement per stacked
sub-unit — it does NOT replay the terrain pair (component 1, confirmed
absent from this loop body). GH issue #11's text and comments were checked
(`gh issue view 11/21/22/23 --comments`) — the wrong "casualties-only" scope
note was never posted there (it only existed in this file's prior draft and
in chat), so no GitHub correction was needed.

Gated on `DAT_004f9ee4!=0 AND the DEFENDER's own weapon Range column
(WEAPON.TXT col 17, `g_WeaponTable+0x8c`) >1 AND DAT_004f9ee0==0`. **Still
confirmed irrelevant to the owner's 5-attack sequence specifically**: both
real weapons involved (Vaughn's Bde's .54 Lorenz, id 108, Range=0; Hall's
Bde's .58 US 1855, id 508, Range=0) are basic infantry muskets — the
Range>1 gate never opens for this fight — and `g_ComboAttackerCount`/
`g_ComboDefenderCount` are both 1 in every one of the 5 real `combo.bin`
dumps, so even if the gate DID open there'd be no multi-unit repeat. Real,
separate GH #11 territory when it eventually gets ported: model it as
casualties AND hot-lead-component org/health, repeated per stacked
attacking sub-unit — NOT terrain-component org/health, which this loop
never touches.

### Validation against the owner's 5-attack oracle (Beginner, p=65% flat)

> **Superseded by Stage 16 T2a (2026-11-20; "Stage 16 T2a — per-exchange decrement call sites and the
> oracle fixture" at the end of this file):** the decomposition below assumes two exchanges per melee and
> a random 65 % roller. The exact fit is ONE `0048aba0` exchange per attack with `00466b80` reseeding
> `srand(0)` on every call (a fixed f(N, p)); the two-exchange split and the stat-decrement tuning built on
> it are wrong in every row.

**Attacker identity correction, mid-investigation**: the initially-assumed
attacker (unit 1015) never actually attacked (a port-grind auto-pick leaked
into the framing) — its stat7/stat8 genuinely never move across all 5 real
dumps, which turned out to be a SEPARATE, fully-explained result (below), not
evidence about the mechanism. The real 5 attackers, decoded directly from
`re/extracted/dyntrace-oracle-w3/*.roster.bin`/`*.combo.bin`: a1=unit 1018
(116-man artillery, stationary), a2+a4=unit 1010 (1874 men, melee), a3=unit
1009 (1935 men, melee), a5=unit 1013 (1471 men, melee, the attack that broke
Hall's Bde and advanced into its vacated hex).

**Defender (Hall's Bde, hex 6959, TERRFX row 21 via the Grass+Abatis-overlay
TRANSFX combo join — `Grass` tile terrfx bit 1 OR `Abatis` overlay tile 1096's
bit 524288 = 524289, which TRANSFX.TXT resolves DIRECTLY to id 21, matching
the hex's own recorded bitmask field exactly; class 1 infantry, formation 1
line, never dug in, O-Defend=4/H-Defend=8 for `(21,1,1)`) — component 1 alone**:

| Attack | Wrapper (inferred) | Exchanges (defender-role terrain-pair calls) | Ceiling org / health | Observed Δ7/Δ8 | Fits? |
|---|---|---|---|---|---|
| a1 (1018, arty) | `0048e740` (weapon Range=8) | 1× | [2,6] / [4,8] | 6 / 9 | org exact-edge; health over by 1 |
| a2 (1010) | `0048aba0` (melee) | 2× | [4,12] / [8,16] | 10 / 17 | org yes; health over by 1 |
| a3 (1009) | `0048aba0` | 2× | [4,12] / [8,16] | 6 / 15 | yes, both |
| a4 (1010, 2nd) | `0048aba0` | 2× | [4,12] / [8,16] | 12 / 21 | org at ceiling; health over by 5 |
| a5 (1013, breaking round) | `0048aba0` | 2× | [4,12] / [8,16] | 14 / 18 | over by 2, over by 2 |

Component-1-only: 3/5 org and 2/5 health inside the hard ceiling; every
residual is an OVERSHOOT (component 1 alone under-produces), consistent in
direction and rough size with an additive Component 2 contribution scaled by
each attack's own casualty severity (a2/a4's larger casualty counts —
Vaughn's... no, 1010's own men-lost being the largest of the five — line up
with the largest residuals). Component 2's numeric closure was NOT completed
this pass (see Open items).

**All 5 real attackers, own terrain, component 1 — FULLY VALIDATES**:

| Attacker | Attack | Own hex used | TERRFX row (id,class,form) | O/H-Attack | Exchanges (attacker-role terrain-pair calls) | Observed Δ7/Δ8 | Fits? |
|---|---|---|---|---|---|---|---|
| 1018 (arty) | a1 | 6762 (stationary) | (1,7,1) Grass | 3/6 | 1× | 2/3 | yes |
| 1010 | a2 | **6960** (destination, post-move) | (1,1,1) Grass | 1/2 | 2× | 6/9 | yes |
| 1010 | a4 | 6960 (already there) | (1,1,1) Grass | 1/2 | 2× | 4/6 | yes |
| 1009 | a3 | 7059 (Grass+Road+Tree-overlay combo, TRANSFX Index==0 → per-bit decomposition, sum of ids 1+6+4) | O=1,H=3 | 2× | 5/7 | yes |
| 1013 | a5 | 6859 (fired from here, moved into 6959 after) | (1,1,1) Grass | 1/2 | 2× | 1/2 | yes |

Every attacker tuple fits. **Ordering note for the port**: using the
attacker's ORIGIN hex (pre-move) instead of its destination gives a hard
N=0 contradiction for every melee attacker checked — the terrain lookup must
happen AFTER the move-to-adjacent step, not before.

**Attacker-side terrain asymmetry, exact (not just empirical)**: unit 1015
(the initially-misidentified non-attacker) sits on Trees terrain (tile
225/221, TerrFx id 4), formation 0 (March). TERRFX row `(4,1,0)`: O-Attack=0,
H-Attack=0 EXACTLY. Since the raw magnitude gates on `>0` before any boost is
added, N=0 unconditionally — its stat7/stat8 staying flat across all 5 dumps
is a guaranteed zero baked into this specific terrain/formation combination,
not a coincidence. **Port implication: do not model the attacker-side
decrement as symmetric with the defender's without checking the attacker's
own terrain/formation** — it can and does legitimately produce zero.

### Open items — honestly labeled, not chased further this pass

1. **Component 2's numeric constants are pulled (above) but per-attack
   severity-ratio values were NOT reconstructed statically** — the port
   computes its own casualty severity ratio natively and should feed it to
   this formula directly rather than needing a static reconstruction;
   empirical closure happens via the port's own grind + the owner's next
   oracle comparison, per the coordinator's own steer.
2. **RESOLVED (Stage 8 W3 follow-up, 2026-07-31 oracle dyntrace) — the
   turn-boundary auto-recovery mechanism's dispatch site is `FUN_004c00b0`,
   called from `state_AdvanceTurnCampaign` (`004bf710`, confirmed the best
   lead this section named) via `FUN_004c0070` (before the phase flip, for
   the ending side).** It is NOT a bulk formula distinct from the Rest
   order — it is the game auto-issuing each idle unit's own manual
   Rest-and-Resupply command (tag `'R'`, same builder `input_ApplyRestCommand`
   uses), qualified on `movePoints == UNITTYPE.fullMP` (untouched this half)
   plus active/on-board/side checks. The retreat-settling pair
   `combat_DrlApplyRestSettlingHealthRecover`/`OrgRecover` (`00466e40`/
   `00466ff0`) remain correctly characterized as their OWN, separate,
   smaller mechanism — their sole caller `FUN_00497f60` is a per-SIDE sweep
   over ROUTED units specifically (not "a per-unit... not a bulk sweep" as
   this section previously read; it IS a bulk (per-side) sweep, just
   scoped to routed units rather than idle ones), called from the SAME
   `state_AdvanceTurnCampaign`, AFTER the phase flip, for the incoming
   side, immediately before the arrival/reset wrapper `FUN_004c02d0`. It
   was NOT `ai_SetupTurnOrders` (a red herring, downstream of
   `FUN_004c02d0`, unrelated to either sweep) and it does NOT read
   `DAT_007d0d20`/`g_TurnScheduleIndex` at all — that table's own triple
   appearance (boost function, `ai_DrlEmitGroupOrders`, and now also the
   Night/Dawn/Dusk audio cue inside this same `state_AdvanceTurnCampaign`)
   is fully resolved above as three/four unrelated day-phase consumers, not
   a clue toward this dispatch. Full mechanism, qualification rule, and
   oracle cross-validation: `orders.md` §5d. `combat_DrlRollStatDamage`
   (`00466b80`) needs no new characterization here — the auto-issued Rest
   command reuses its already-pinned mode=1 restore path unchanged.
3. **A movement-fatigue pair was found and named while censusing every
   roster `+0x74`/`+0x78` writer** (`state_DrlApplyMarchOrgFatigue`/
   `HealthFatigue`, `0045df00`/`0045e100`, `state.tsv`) — gated behind
   `state_ExecuteMoveOrder` (real unit movement), confirmed NOT a
   contributor to this specific fight (Hall's Bde never moves during its
   5-attack sequence) or to a stationary defender generally. A genuine,
   distinct mechanic, out of scope here, flagged for whichever task owns
   movement costs next.
4. **`DAT_004ffe2c`** (component 2's alternate-branch gate, calls
   `FUN_004de1a7` instead of the normal division) — not characterized,
   possibly a night-combat flag; unconfirmed.

### Port-rule summary (build-task spec, roster.h note for the build task)

Both components, both roles, per-stat final-multiplier distinction
(health uses `g_FormulaSeveritySatDenomWeight` 3.0, org uses
`g_FormulaSeverityLongRangeBonus` 1.5 — NOT one shared multiplier, above);
exchange count per wrapper per the corrected table above — melee
(`0048aba0`/`0048c510`) is CONDITIONAL (1 or 2 exchanges, gated on the
`local_14` outcome flag), short/long-range (`0048dee0`/`0048e740`) are flat
1-exchange; terrain lookup uses the acting unit's hex AFTER any
move-to-attack step; all three `combat_DrlRollStatDamage` difficulty arms
(65/50/formula, the formula arm needs the leader-u7 correction above); the
deterministic 0/4/2 boost is now FULLY PINNED AND PORTABLE (Stage 8 W3
follow-up, above) — a real `turn_schedule.h` lookup, not an approximated
constant; floor-clamp at 1 on every write, no exceptions found across any
of the 6 stat-writing functions this investigation touched;
`rng_SrandCrt()` reseed-per-call means `combat_DrlRollStatDamage`'s RNG
stream must be isolated from the port's continuous replay stream
(VariantRng precedent — a reseed-per-call source desyncs a stream expecting
monotonic advancement); GH #11's counter-battery duel block ports as
casualties PLUS the hot-lead (component 2) decrement per stacked attacking
sub-unit — it does NOT touch the terrain (component 1) decrement, and its
Range>1 gate never opens for the owner's 5-attack oracle; the
turn-boundary auto-recovery mechanism (open item 2) is RESOLVED — see
`orders.md` §5d for its own port-rule (auto-trigger condition only, reusing
the existing Rest-order stat formula, no new formula to build). TERRFX
columns: 21/22 (O-Rest/H-Rest) are ALREADY ported (`gamedata/terrfx.h`,
`orders.md` §9); 23-26 (O/H-Attack, O/H-Defend, this section's own
decrement components) are NEW and still need adding to `TerrFxRow` for the
build task. `engine/src/gamedata/roster.h`'s `LeaderRecord::u7` comment
needs a one-line update noting `combat_DrlRollStatDamage` as a second live
reader (build task's touch, not this investigation's — notes-only this
pass).

**BUILD TASK LANDED (Stage 8 W3, 2026-07-31 — port-status update).** All of
the above is now ported (`engine/src/rules/combat.h`/`combat.cpp`,
`gamedata/terrfx.h`/`terrfx.cpp`), with two corrections the build task's own
first-code-contact against the raw decompiles caught, superseding this
section's own prior text:

1. **The firing-count table's "2 hot-lead-pair calls" reading is WRONG for
   `0048dee0`/`0048e740`'s ordinary exchange** — a direct grep of all four
   wrapper decompiles for the hot-lead pair's own attacker-indexed call
   (`g_ComboAttackerUnit` as the unitIdx argument) found it ZERO times in
   either file outside `0048e740`'s own separately-gated counter-battery
   duel block (already correctly scoped to GH #11, unaffected). Only
   `0048aba0`/`0048c510` (melee/rear) fire BOTH roles' hot-lead pair every
   exchange; `0048dee0`/`0048e740`'s own ordinary exchange fires the
   DEFENDER-role pair only. The terrain component (component 1) is
   unaffected — both roles fire unconditionally in every wrapper as this
   section already said.
2. **The "VariantRng precedent... isolated CRT stream" plan above was NOT
   followed** — `combat_DrlRollStatDamage` is the SAME original function
   `orders.cpp`'s pre-existing `applyRestDigInStatBuff` already calls
   through the port's single `rules::Rng` seam (the one already threaded
   through `resolveAttack` for firepower/casualty/leader rolls); giving the
   new decrement callers a SEPARATE stream would fork one original function
   into two inconsistent port-side representations, and (unlike
   `VariantRng`'s own cosmetic-only carve-out) this roll is genuinely
   gameplay-affecting, so it belongs on the replay-critical stream, not a
   cosmetic-isolated one. Reuses the existing seam instead; `rng.md`'s own
   "one deliberate generator deviation" project-wide simplification already
   covers not bit-replicating the original's per-call CRT reseed.

3. **FIX ROUND, mandatory reconciliation (2026-07-31, team-lead-flagged
   polarity contradiction between this build task's own first reading and a
   notes reviewer's independent read of the SAME bytes) — "melee's
   CONDITIONAL second exchange" is corrected to "melee/rear-attack's second
   exchange fires UNCONDITIONALLY, for this port specifically."** A
   line-by-line re-read of BOTH gate sites settles it:
   - `0048aba0` (melee): `if ((DAT_00519e48 != 0) || (local_14 == 0 &&
     g_HthcfMode == 0)) goto <force local_14 = 2>`, reached only inside the
     `DAT_00519e48 == 0` (defender standing) branch. This build task's OWN
     first draft of this section read the skip condition as "outcome==0 AND
     occupied AND `g_HthcfMode==0`" — backwards on the LAST conjunct only:
     the bytes show the goto (which FORCES the exchange to fire) triggers
     specifically when `g_HthcfMode == 0`, not when it's nonzero. Skip is
     reachable only in the single remaining case: defender stands fast, hex
     still occupied, AND `g_HthcfMode != 0`.
   - ~~`0048c510` (rear-attack): `if ((DAT_00519e48 != 0) || (local_10 == 0))
     goto <force local_10 = 2>` — NO `g_HthcfMode` conjunct at all (matching
     the reviewer's own independent nit that this wrapper's second gate point
     omits it). `local_10 == 0` is true whenever hex-capture hasn't already
     set it to 1, making this OR unconditionally true whenever local_10
     hasn't already gone nonzero — i.e. the rear-attack wrapper's second
     exchange ALWAYS fires, no real gate at all.~~ **CORRECTION (Stage 11 T4
     spec review, 2026-09-10): this cited the WRONG `local_10` site.**
     `0048c510`'s TRUE second-exchange gate is `0048c510:330`:
     `if ((DAT_00519e48 != 0) || ((local_10 == 0 && (g_HthcfMode == 0))))
     goto <force local_10 = 2>` (`local_10=1` set at `:322` on a successful
     hex-capture move-in, the SAME shape as `0048aba0:317-329`) — it DOES
     carry the `g_HthcfMode` conjunct, byte-identical to `0048aba0`'s own
     gate. The `local_10 == 0` (no conjunct) text above was quoting a
     DIFFERENT, LATER occurrence of the same `local_10`/`DAT_00519e48`
     pattern (`0048c510:679-691`) — a post-skip rout/relocation recheck
     that runs AFTER the exchange decision is already resolved, not the
     exchange gate itself. (`0048aba0` has the exact same later, no-conjunct
     recheck at its own `local_14`, `0048aba0:672-684` — so the two
     wrappers are symmetric there too; it was never a real HTHCF-related
     asymmetry, just a mis-cited line.) Net effect on the port: NONE — an
     ordinary un-toggled attack still has `g_HthcfMode==0`, which still
     forces `0048c510`'s real gate to fire via the identical OR-clause
     `0048aba0` uses, so both wrappers' second exchange still fires
     unconditionally for this port. Only the "no real gate at all" framing
     was wrong; the practical conclusion below (`secondExchangeFires`
     unconditional) was already right for the correct reason.
   - `g_HthcfMode` traces to `DAT_004f4924`
     (`combat_DrlSetupCombatVariables`'s `g_HthcfMode = DAT_004f4924`
     assignment; `0048aba0`'s own `g_HthcfMode = (param_4==3)` reading of the
     SAME flag via `input_ApplyAttackCommand`'s dispatch, `param_1[2]`
     sourced from whichever of `input_HandleAttackClick`'s 4
     `input_BuildAttackCommand` call sites fired) — a PLAYER-TOGGLED
     per-unit action-panel UI state (`input_HandleUnitActionClick`
     00417d20:35-41, gated on a UNITTYPE capability column, plays its own
     confirm SFX when engaged) that `input_ResetSelectionUiState` (0042af20)
     zeroes on every fresh unit selection. An ORDINARY, un-toggled attack
     therefore has `g_HthcfMode == 0` at attack time — sufficient BY ITSELF
     to force `0048aba0`'s own second exchange via its OR-clause, regardless
     of the defender's outcome. This port models no UI/BattleUnit field for
     this toggle at all (a genuine, disclosed gap) — treating it as
     always-false (the honest "no special mode engaged" default every
     ordinary attack this port resolves actually has) collapses BOTH
     wrappers' gates to "always fires." This reconciles the oracle exactly:
     Hall's Bde stood fast (outcome kNone) on an ordinary, un-toggled attack
     sequence, and the 2-exchange branch fired anyway — the outcome was
     never the real gate; the (unmodeled, honestly-defaulted-false) toggle
     was. Ported as `secondExchangeFires = (dispatch==kMelee ||
     dispatch==kRearAttack)`, unconditional — see `engine/tests/
     attrition_test.cpp`'s own updated tests for the byte-derived assertion
     and the kShortNoReturn/kRangedMutual asymmetry's own mutation tooth.

   > **Superseded by Stage 16 T1 pins (2026-11-20), Q7:** this reconciliation reads the
   > `goto` as "force exchange 2". The bytes (`48b5c6..48b6de`) show the forced branch is
   > `L = 2` → `hist 0xa` → `00498990(0)` → tail, and `48b6d3 cmp L,0; je 48b913` enters exchange
   > 2 only when L stayed 0, i.e. AO = 0, hex occupied **and** `[0x4ee808] != 0` (Charge).
   > `DAT_00519e48` is the attacker's outcome (setup `49602a`), not "defender standing". So the
   > port rule `secondExchangeFires` unconditional (and its Stage 11 refinement) is inverted.
   > The oracle never showed a second exchange: supply fell by exactly 1 per side in every melee
   > (Stage 16 Q7 "Oracle check"), so "the 2-exchange branch fired anyway" was a mis-fit.

**Acceptance result — the headline**: `--grind-unit 2021 --grind-attacks 60`
against HARDEE1 (Hall's Bde, the SAME unit this section's own oracle
capture used), seed=1: pre-W3 tip (`e2e0016`) breaks the defender at attack
29; post-W3 (this build task, after the fix round above) breaks it at
attack 3 — comfortably inside the oracle's own "~5" target and the bounded
band `engine/tests/attack_grind_test.cpp`'s own `[corpus]` acceptance test
asserts (a bounded band, not this exact recorded round, precisely because
this fix round moved the exact number once already). **Forward-looking
note**: the second-exchange gate's own polarity is now considered SETTLED
(raw-disasm-verified both gate sites end to end, this section's own fix-
round citation) — if a future pass observes the break-round number shift
again, the first suspect should be open item 4 (`DAT_004ffe2c`, component
2's own uncharacterized alternate branch, a SEPARATE severity-model axis
from the exchange-count gate), not a re-litigation of the gate polarity
settled here.

## Stage 9 Task 9: the historyStat accumulator (CR 0x18) -- PARTIAL pin, PORTED

The Stage 8 close-out audit flagged `refreshUnitMorale`'s `round(historyStat
* 0.2)` term as a hardcoded-0 disclosed approximation. This section pins CR
0x18 (`CR_ATTACKER_UPDATE_HISTORY_STAT`) -- the accumulator that field is
named after -- and ports it. It does NOT fully resolve `historyStat`: the
roster slot turns out to have more live writers than CR 0x18 alone (see
"DISCLOSED GAP" below), found by an address-extent xref on the field rather
than a text grep for `combat_DrlDoCombatRule(0x18` call sites -- exactly the
by-address out-param hazard this stage's own house rules warn about.

**The write, `00492130:174-188` (`combat_DrlDoCombatRule` case 0x18):**

```
iVar4 = FUN_004685c0(param_2,param_3,param_4,DAT_004ee860,DAT_004ee864,DAT_004ee868,DAT_004ee86c);
*(int *)(pCVar1[param_2].unk_0xd4 + 4) = *(int *)(pCVar1[param_2].unk_0xd4 + 4) + iVar4;
FUN_0048f760(param_2);
```

`historyStat` = roster `unk_0xd4+4` (offset `+0xd8`, roster record `g_UnitDataTable`, `param_2` = the unit index). `FUN_004685c0` ("DRL history modifier") is a pure discriminant->constant lookup table, NOT a formula: `switch(discriminant) { case 1: -5; case 2: (side==g_CurrentPlayer)?1:0; case 3: (side!=g_CurrentPlayer)?-2:0; case 4: leader-derived; case 5,0xf: 5; case 6: 8; case 7: 3; case 8: -8; case 9: -3; case 10: -1; case 0xb: 1; case 0xc,0xd: 2; case 0xe: -1; }`.

**Raw-disasm confirms the dead call args (dropped-args hazard check, this
pass).** The call site pushes 7 arguments (`param_2` [unit], `param_3`
[discriminant], `param_4` [0xffffffff], and two `.rdata` doubles split
hi/lo, `DAT_004ee860/864`/`DAT_004ee868/86c`), but `FUN_004685c0`'s own
decompiled signature shows only 2 params. Disassembly of `0x4685c0`-
`0x4687ef` end to end (`objdump -d -M intel`, this pass) confirms it: the
function reads exactly `[esp+0x10]` (discriminant, jump-table index) and
`[esp+0x14]` (unit num, used only for the leader-derived case 4 and debug
logging) -- no other stack offset is ever touched. The extra doubles and
`0xffffffff` are genuinely dead at this call site, not lost/dropped
information a careful read would need to recover.

**The clamp, `FUN_0048f760` (called immediately after every CR 0x18/0x19
write):**

```
if (*(int *)pbVar1 < -0x14) { *pbVar1 = -20; return; }   // pbVar1 = &historyStat
if (0xf < *(int *)pbVar1) { *pbVar1 = 15; }
```

`historyStat` is clamped to `[-20, 15]` after every write. Ported via
`std::clamp`.

**The ONE live dispatch site in the whole engine: `0048aba0:594-609`**
(kMelee wrapper only):

```
if (DAT_00519e48 != 0) {
    local_14 = 2;
    if (DAT_00519e48 == 2) {
      g_UnitDataTable[g_ComboAttackerUnit].formation = 0;
      *(int *)(g_UnitDataTable[g_ComboAttackerUnit].unk_0xa4 + 8) = DAT_00519e48;   // roster +0xac, BattleUnit::outcomeCode -- NOT ported by this task, see below
      combat_DrlDoCombatRule(0x18,g_ComboAttackerUnit,9,0xffffffff,0,0xbff00000);
      ...
```

`DAT_00519e48` is `FUN_00464760` (`predictBreakOutcome`, combat.h's own
citation)'s own escalate-only scratch -- the SAME attacker-rout predictor
`resolveAttack`'s own `earlyPredictedOutcome` already computes for the
Morale/VPs aggregate row. `DAT_00519e48==2` == `MoraleOutcome::kRout`.
Discriminant is the LITERAL constant `9` at this call site -> `case 9: -3`
(raw-disasm-confirmed at `0x46874d`: `mov edi, 0xfffffffd`). So the live
mechanism reduces to: **when a kMelee attacker's own `predictBreakOutcome`
resolves `kRout`, `historyStat -= 3` (clamped to `[-20, 15]`)**.

Grepping all four live `do_the_combat` wrappers (`0048aba0`/`0048c510`/
`0048dee0`/`0048e740`) for every `combat_DrlDoCombatRule(0x18,...)` /
`(0x19,...)` call site: exactly ONE `0x18` hit (`0048aba0:608`, above),
ZERO `0x19` hits anywhere. CR 0x19 (the defender echo) is confirmed dead on
the live path, matching the Stage 8 W2 census's `{1,2,3,0x18,0x1c,0x1d}`
live rule set. Other `combat_DrlDoCombatRule(0x18/0x19,...)` call sites DO
exist in the decompiled corpus (`00494880_combat_DrlCheckMoraleForRetreat`,
`004931f0_combat_DrlCheckAndReplaceLeader`) but those two functions are
themselves confirmed dead on the live path (grepped by name in all four
wrapper bodies -- zero matches, the SAME census the "Independent
cross-check" section above already ran for this exact function list).

**Ported** (`rules/combat.cpp`'s `resolveAttack`, right after the CR 0xd
supply-decrement block -- the same relative position the original's own
instruction sequence has): `if (dispatch==kMelee && earlyPredictedOutcome
== kRout) attacker.historyStat = clamp(attacker.historyStat - 3, -20, 15);`.
This reuses `earlyPredictedOutcome`, so it inherits that computation's own
already-disclosed simplification (single, pre-return-fire-casualty
evaluation vs the original's two-round escalate-only ratchet into
`DAT_00519e48`) -- not a new gap, the same one `comboMoraleAndVp`'s own
consumer of `earlyPredictedOutcome` already carries.

**Consumer (already documented, re-verified this pass):**
`combat_DrlRecomputeUnitMorale` (`00467860`, `refreshUnitMorale`) reads
`historyStat` and adds `round(historyStat * 0.2)`. `004ea1d8` = `0.2`
RAW-PE VERIFIED this pass (one-off PE section-table reader, `.rdata`
section, file offset `0xe8bd8`, bytes `9a 99 99 99 99 99 c9 3f` = IEEE754
double `0.2` exactly).

**DISCLOSED GAP -- roster `unk_0xd4+4` has other live writers this task
does NOT port.** Found by grepping every `unk_0xd4 + 4` / `unk_0xd4[4]`
xref in the decompiled corpus (not discoverable via a
`combat_DrlDoCombatRule(0x18` text grep -- exactly the by-address
out-param hazard this stage's house rules call out):

- `input_ApplyAttackCommand` (`0044d2b0:29-30`) adds `param_1[8]` directly
  to `g_UnitDataTable[DAT_005f3168].unk_0xd4+4`, gated on attack-command
  subtype `param_1[2]==3` (the HTHCF/charge melee subtype,
  `g_HthcfMode`'s own trigger -- this file's own §"close-assault toggle"
  pin, ~:3343-3344 set-when-subtype-3 + ~:5244-5254 DAT_004f4924 trace;
  the toggle itself is GH #25's tracked unported surface). This is the
  CENTRAL live attack dispatcher, unambiguously live -- but
  `input_BuildAttackCommand` (`0044c0f0`) just bulk-copies the caller's
  stack args into the command struct without revealing what populates
  field 8; tracing it further means walking `input_HandleAttackClick`'s UI
  layer, unexported/elided from this dig's own bounded scope. A wall, not
  silently dropped.
- `input_ApplyRallyCommand` (`'Y'`, `0044c850:29-30`) and
  `input_ApplyRallyFailCommand` (`'B'`, `0044ca90:17-18`) both add
  `param_1[1]*4` to the SAME slot -- the manual, player-driven 5-attempt
  Rally command pair (orders.md's own resolved `'Y'`/`'B'` rows). This pair
  is ALREADY tracked as unported separately (GH #20, `battle_state.h`'s own
  `outcomeCode` citation: "the player-driven 5-attempt manual Rally UI
  action/command pair... stays unported"), distinct from the AUTOMATIC
  half-start rally sweep (`rules::attemptRally`, Stage 8 W3) that IS
  ported. Porting THIS write would mean porting the whole manual Rally
  UI/command flow first -- out of this task's own bounded scope.

`historyStat` is therefore a PARTIAL, honestly-labeled port (the CR 0x18
term only) -- same disclosed-approximation posture the weapon term used
before it was named (this file's own Stage 8 W2-E section). Whoever next
touches the manual Rally UI/command pair (GH #20) or traces
`input_HandleAttackClick`'s attack-subtype-3 field-8 origin should also
wire that write into `historyStat` at the same time.

**Later status.** Stage 10 T11 ported the `'Y'`/`'B'` write, and Stage 11 T4
ported the subtype-3 Charge write. Stage 14 T1 then found a **fourth** live
writer that this list missed: `FUN_00467c80` → `FUN_00467a60`, an
org-blended credit. It adds per-echelon terms into `unk_0xd4+4` for every
same-org unit and is keyed on the `DAT_004ec18c` echelon setting. It is
called from every combat wrapper (`0048aba0`, `0048c510`, `0048dee0`,
`0048e740`) and from `input_ApplyMoveCommand`/`ApplyRestCommand`/
`ApplyDigInCommand` and `ui_ConsumeSupplyPool`. It is unported, and a
follow-up issue is drafted at the Stage 14 close-out. So `historyStat` is
still a partial port.

**Also NOT ported by this task** (same `0048aba0:594-609` block, deliberately
out of scope): `g_UnitDataTable[g_ComboAttackerUnit].formation = 0` and the
roster `+0xac` write (`BattleUnit::outcomeCode`, already flagged unported
"RE trivia" at `combat.cpp`'s own `attacker.mp = 0` citation, the
`unk_0x9c+0x10`/`+0xac` coincidence note -- same absolute offset, different
base-pointer arithmetic in the two decompiled functions that reach it).

## Stage 12: firepower cover context (#22)

Pin dated 2026-09-29. This is an **original-game operand and call-site pin**,
not an implementation claim. Evidence is the complete decompiled bodies of
`004654d0`, `00465830`, `00466220`, `00465420`, `00464760`, `00463f20`,
`00427900`, and all four live `0048*` wrappers, checked against their raw
instructions. An `rg` census over all `re/export/decomp/*.c` also found
`00464330`: a third, live original aggregate consumer whose *pre-fire
defender-outcome policy* has no direct port counterpart. It is disclosed
below, outside this stage's two **ported** morale-ratio consumers.

### Call-site and port matrix

`A` is `g_ComboAttackerUnit`; `D` is the current/first
`g_ComboDefenderUnits` entry; `U` is the unit being evaluated by a morale
helper and `O` its opponent. `hex(X)` means each occupant of X's current hex
is the shooter. F = `004654d0` forward formula; H = `00465830` HandtoHand
formula. Mode is the sixth argument of F, or H's fixed cover mode 1.
`R=0/1` is `DAT_004ee810` as read by `00427900` **during the attack**;
`R` affects F's mode-0 cover selector and its separate mode-1 cavalry
selector, while H's mode-1 helper does not consult it. Every row marked live
is reached on an appropriate wrapper path, subject to that wrapper's normal
survival/exchange/occupancy gates. Addresses are the raw `call` instructions,
not approximate decompiler line numbers.

| Call address | Status/context | Family | Shooter | Target | Mode | Rear source | Port counterpart |
|---|---|---|---|---|---:|---|---|
| `48adc4` | live melee, first defender return | F | D | A | 0 | R=0 | **no separate port call**; existing melee return uses H mode 1 |
| `48b053` | live melee, first attacker shot | F | A | D | 1 | R=0 | `resolveAttack` forward shot |
| `48b94a` | live melee, second defender shot | H | D | A | 1 fixed | R=0, unused | existing melee return uses H; exchange timing differs |
| `48bbe4` | live melee, second attacker shot | H | A | D | 1 fixed | R=0, unused | **no separate port call** |
| `48c7cd` | live rear wrapper, first attacker shot | F | A | D | 1 | R=1 | `resolveAttack` forward shot, `kRearAttack` |
| `48ca8c` | live rear wrapper, first defender return | F | D | A | 0 | R=1 | **no separate port call**; existing rear return uses H mode 1 |
| `48d385` | live rear wrapper, second attacker shot | H | A | D | 1 fixed | R=1, unused | **no separate port call** |
| `48d6a5` | live rear wrapper, second defender shot | H | D | A | 1 fixed | R=1, unused | existing rear return uses H; exchange timing differs |
| `48e129` | live Range==1, attacker shot only | F | A | D | 1 | R=0 | `resolveAttack` `kShortNoReturn` forward shot |
| `48e9a3` | live Range>1, ordinary defender return | F | D | A | 0 | R=0 | `resolveAttack` `kRangedMutual` return shot |
| `48ea16` | live Range>1, attacker shot | F | A | D | 1 | R=0 | `resolveAttack` `kRangedMutual` forward shot |
| `48ee24` | live Range>1, nested counter-battery | F | D | A | 0 | R=0 | **deferred GH #11**; no port call |
| `46490f` | live `00464760` predictor direct | F | A | D | 1 | attack R (0 or 1) | `predictBreakOutcome` direct term |
| `46549c` via `46492d` | live predictor aggregate | F | hex(D) | A | 0 | attack R (0 or 1) | `hexFirePowerAgainst` in `predictBreakOutcome` |
| `4641cc` | live `00463f20` retreat direct | F | O | U | 1 | attack R (0 or 1) | `retreatCheck` direct term |
| `46549c` via `4641ea` | live retreat aggregate | F | hex(U) | U | 0 | attack R (0 or 1) | `hexFirePowerAgainst` in `retreatCheck` |
| `4645fc` | live `00464330` pre-fire direct | F | O | U | 1 | attack R (0 or 1) | **unported pre-fire policy** |
| `46549c` via `46461a` | live pre-fire aggregate | F | hex(U) | U | 0 | attack R (0 or 1) | **unported pre-fire policy** |

> **Superseded by Stage 16 T1 pins (2026-11-20), Q16:** row `48e9a3` is not an "ordinary
> defender return": its result is never read (a dead store that draws one `rand()` per
> defender), so the port's `kRangedMutual` return shot has no original counterpart; `48ee24`
> (counter-battery) is the only defender fire at a ranged attacker. Rows `48b94a`, `48bbe4`,
> `48d385`, `48d6a5` are exchange-2 calls and run only in a Charge (Q7, Q8).

`00465420` has precisely the three callers listed above (`00463f20`,
`00464330`, `00464760`). The four wrappers call `00464330` in their
pre-fire defender loops: `0048aba0:82/430`, `0048c510:67/418`,
`0048dee0:59`, `0048e740:87` in the exported C. Its direct/aggregate
direction matches `00463f20`, but its thresholds and Charge conjunct are
its own policy; this stage does not invent a port counterpart. Its presence
does not turn the two ported ratio functions into a generic policy engine.
The nested `48ee24` call is inside `0048e740:196-291`, guarded by the
counter-battery conditions already recorded above; GH #11 remains deferred.

The original melee/rear wrappers have first defender F-mode-0 shots and
later H-mode-1 exchange calls. The port's existing `resolveAttack` return
round selects H for melee/rear dispatch and does not model the earlier F shot
as a separate exchange. The H rows above identify the formula family used
by that return round, not a one-for-one exchange sequence. Stage 12 wires
cover through existing port callers; reconstructing the omitted original
melee exchange sequencing is outside this stage.

The raw pushes settle Ghidra's dropped arguments: `48ee1b..48ee24` pushes
F's arguments 6..1 as `0,1,1,DAT_004f9ee4,A,D`; thus the nested call has
mode **0**, not an unknown trailing default. `48adb1..48adc4` and
`48ca79..48ca8c` similarly push `0,1,1,0,A,D`; `48e98b..48e9a3` pushes
`0,1,0,DAT_004f9ee4,A,D`. Every F call above was checked for six pushes,
and every H call for four. `465514..465517` forwards F's sixth argument
to `00466220`; `46585c..465860` passes literal 1 from H. H does not have
F's class-5, formation-0 cavalry adjustment, uses its own strength/supply
rules, and must not be selected merely because the shooter is a defender.

### Cover operands, rear lifetime, and constants

The PE image base is `0x400000`. Its `.rdata` section has RVA `0xea000`
and raw file offset `0xe8a00`, derived from the PE section table; each
constant's file offset is `0xe8a00 + (VA - 0x4ea000)`. Independent 8-byte
IEEE-754 reads give:

| VA | File offset | Value | Use |
|---|---:|---:|---|
| `004ea308` | `0xe8d08` | `0.02` | cover factor at `4662b7/466308/466326` |
| `004ea208` | `0xe8c08` | `1.0` | cover additive bias |
| `004ea1c8` | `0xe8bc8` | `0.1` | **separate** cavalry multiplier at `465766` |
| `004ea2f8` | `0xe8cf8` | `1.2` | cavalry base at `46576c` |
| `004ea358` | `0xe8d58` | `50.0` | cavalry product/subtraction at `46575a/465760` |
| `004ea330` | `0xe8d30` | `0.7` | cavalry lower bound |
| `004ea360` | `0xe8d60` | `1.3` | cavalry upper bound |

`00466220` looks up the **shooter's** own terrain effects. In mode 0 it
returns `1 + 0.02 * Prepared` iff `DAT_004ee810==0` **and the shooter** has
nonzero `dugInFlags`; otherwise `1 + 0.02 * Natural`. In mode 1 it returns
`1 + 0.02 * Natural` only when shooter's weapon Range `<1` and class `!=3`;
otherwise it returns exactly `1.0`. Its second unit argument is not read by
this helper. The separate F-only cavalry block runs iff shooter class 5,
formation 0, and F mode nonzero. It also looks up the **shooter's** terrain
(`465722`), but chooses Prepared iff rear getter returns 0 and the
**opponent's** `dugInFlags` are nonzero (`465737..46574f`), then multiplies
by `clamp(1.2 - (cover*50 - 50)*0.1, 0.7, 1.3)`. Do not reuse the main cover
value for this selector. The `0.1` remains correct here and in the other
terms that actually read `004ea1c8`.

`00427900` logs and returns `DAT_004ee810`. Its live writers form an
attack-wide lifetime: CR 1 in each wrapper invokes `00495ea0` via `00492130`
and resets it to 0 (`49630b`); the rear wrapper `0048c510` sets it to 1
immediately afterward (`48c65c`), before every predictor, pre-fire helper,
return shot, and retreat check. `0048aba0` redirects to that wrapper after
`combat_DrlCheckRearAttack` and **before** its own setup/predictor calls.
The normal melee and Range==1/>1 wrappers leave the reset value 0. The
other direct writers are in the dead Combat.c pipeline:
`00424950` setup clears (`424b51`) and `00425340` rear-question writes
(`425370`). A raw `.text` disassembly sweep for literal `[0x4ee810]`
references found these four direct writes and read sites; no
per-return-shot clear exists in the wrapper bodies.
This flag is separate from the wrapper's forward-only rear severity/leader
bonus state (`DAT_004f9eec` in the ranged wrapper, etc.). A rear-attack
defender return shot has **R=1** for mode-0 firepower cover even though the
port correctly suppresses its separate forward-only rear multiplier.

### Directed aggregation and zero denominators

Raw `465420..4654cf` shows `00465420` iterating the supplied hex's
occupants. At `46549b`, EDX (the occupant) is pushed as F argument 1;
at `465493`, EBX (the helper's first parameter) is pushed as F argument 2;
`46546e` pushes the fixed sixth argument 0. Each `004654d0` call rounds its
own value via `00475250` and caps values **above** `0x26ac` (9900) at
`4657f8..465809`, then the loop adds that returned integer at `4654ab`.
There is no separate final aggregate round/cap and no lower-bound clamp
instruction in F's return tail. The existing port's `[0,9900]` clamp is
equivalent for ordinary nonnegative valid-data firepower, but it is not a
literal account of that tail.

At `46490f/46492d`, `00464760` compares **aggregate/direct**: sum of
each defender-hex occupant firing at the attacker in mode 0, divided by
the attacker firing at the primary defender in mode 1. At
`4641cc/4641ea`, `00463f20` compares **direct/aggregate**: opponent
firing at the checked unit in mode 1, divided by each occupant of that
unit's hex firing at the unit in mode 0. `00464330` uses the same directed
operands as `00463f20`. The strength ratios remain, respectively,
`defenderHexStrength/attackerStrength` in the predictor and
`opponentStrength/unitHexStrength` in retreat. Before Stage 12 T4, the port's
`predictBreakOutcome` instead summed **attacker** shots at each defender:
its denominator was one of its numerator's summands, causing the erroneous
`>=1` diagnosis formerly in `combat.h`. The original has different shooters,
targets, and cover modes, so that proof does not apply. This correction
alone does not promise every supported fixture passes the 0.5 gate.

The normal x87 division path does not guard zero denominators (`fidiv` at
`46497d/4649fb` in the predictor, `46423e/4642bc` in retreat). A positive
numerator over zero yields `+Inf`, which is over either finite cap and
defeats support. Zero over zero yields unordered NaN. After `fcomp`, both
functions use `fnstsw ax; test ah,0x41` (`464992..464997` and
`464a10..464a15`; `464253..464258` and `4642d1..4642d6`). The tested
bits are x87 C0/C3: they are set for less/equal **and for unordered**;
only a strict greater-than result has neither bit. Thus a NaN ratio
continues like an under-cap ratio in the original branch, and a second
under-cap (or unordered) ratio can yield stand-fast. Translating this to
plain C++ `ratio <= cap` makes 0/0 fail the gate, a real polarity error.
The `DAT_004ffe2c!=0` division-helper branch is a separate CPU-compatibility
path; the instructions above establish the ordinary `==0` path.

### Binding for implementation tasks

T3 must represent the cover's attack-wide rear state separately from its
existing `FirePowerContext::rearAttack` non-cover/forward-shot flag. The
mode-0 prepared selector and F cavalry selector use the attack-wide state.
`resolveAttack` can derive it from the already-selected rear dispatch and
pass it to **both** forward and defender shots; mode-1 H does not use it.
The predictor is invoked in the port only after `checkRearAttack` selects
the dispatch, matching the original redirect/setup/set order. T3's planned
`!context.rearAttack` cover predicate therefore needs a distinct
`!context.coverRearState` (or equivalently named) predicate; leave
forward-only multipliers controlled by the existing flag. T3's two direct
deterministic terms keep mode 1 until T4; their cover-rear input still
needs the attack-wide value when F's cavalry gate applies.

T4's `hexFirePowerAgainst` must receive that same cover-rear state and use
mode 0 for every occupant. Thread it from `resolveAttack` to
`predictBreakOutcome`, and from `resolveAttack` through
`resolveMoraleOutcome` to `retreatCheck` (including the ranged-mutual
attacker-side morale call, whose rear state is 0). Standalone callers use
an explicit non-rear context. No persistent `BattleState` field or change
to `calcAttackNumber`'s positional tail is required. T4's plan currently
constructs the aggregate context without this state and describes a
simple `<=` support check; amend both prescriptions for the verified rear
and NaN behavior. Preserve the two distinct ratio orders and policies.

### Stage 12 T3 implementation checkpoint

The forward-family core now accepts the explicit zero/nonzero cover mode.
Mode 0 uses Prepared only for a non-rear, dug-in shooter; mode 1 uses
Natural only for Range < 1 and class != 3. The main cover coefficient is
`004ea308 = 0.02`, and a failed terrain lookup contributes zero. The
separate forward-family cavalry block requires mode 1, class 5, formation
0, and uses the **opponent's** dug-in flag with the attack-wide rear state
to choose cover from the **shooter's** hex. The HandtoHand family skips
that block. Live forward shots use mode 1; ordinary ranged defender
shots use mode 0; HandtoHand shots use fixed mode 1. `coverRearState`
tracks rear dispatch for both live directions while `rearAttack` retains
the forward-only effects. The live wrapper rounds and caps only above
`0x26ac`; the focused boundary uses ordinary nonnegative fixture inputs.

The two existing deterministic morale-ratio call sites are explicitly
left on mode 1 in this checkpoint. Their direction, aggregate, and rear
threading are T4 work, so this checkpoint does not close GH #22 or claim
the predictor escape is repaired. The direct firepower regression values
shift because the old natural-cover factor `1 + 2*0.1 = 1.2` becomes
`1 + 2*0.02 = 1.04`; Range > 1 mode-1 shots instead have factor 1.0.

### Stage 12 T4 implementation checkpoint

`retreatCheck` computes its firepower ratio as the opponent's mode-1 shot
against the checked unit divided by mode-0 shots from each checked-hex
occupant against that same unit. `predictBreakOutcome` computes defender-hex
mode-0 shots against the attacker divided by the attacker's mode-1 shot
against the primary defender. Both direct and aggregate terms round and
upper-cap each shot at 9900 before division. Both ratio gates use strict
`!(ratio > cap)`, preserving the x87 unordered acceptance of `0/0`;
positive/zero fails. The strength ratios and each consumer's threshold
policy remain distinct. `resolveAttack` forwards rear dispatch into the
predictor and both morale paths; standalone calls default to non-rear.
An empty aggregate is unreachable for these valid live-unit calls: the
predictor's defender and retreat's checked unit each occupy the hex being
aggregated. The helper still returns zero if given an empty hex.
The focused tests cover exact and adjacent 0.5/0.75 caps, directed stacked
shooters, per-shot rounding, prepared/natural and cavalry mode differences,
and zero-firepower cases. The unported `00464330` pre-fire policy remains
outside this task.

### Stage 12 close-out status

The T5 integration tests exercise live forward mode 1, ordinary ranged
defender mode 0, existing melee/rear HandtoHand returns, and rear cover
state through the predictor and morale paths. The first original melee/rear
F-mode-0 defender shots identified above remain a separate sequencing gap;
these tests do not claim to add that exchange. The third original aggregate
consumer `00464330` and nested counter-battery GH #11 were deferred.
See the term 4 (#68) and term 5 pins for the later elevation and support
work. Earlier Task 10/Wave 5 statements about an untraced
cover gate describe their historical checkpoints; the Stage 12 T3/T4
checkpoints above describe the current cover and ratio behavior.


## Stage 13: approach preflight and Charge price checkpoint

At reviewed code checkpoint `5fb36b8`, the new `planAttack` composes complete
ordinary eligibility with exact movement previews. Shading, the pre-picker
probe and human/AI execution share it. Range0/1 approaches select the cheapest
fully feasible (raw cost, hex ID) endpoint, not the original penultimate-path
engine. Movement uses all-visible ZOC, a fixed command origin and hypothetical
MP with the executor's 1→0 collapse, safely skipping invalid map neighbors.
These bounded differences from original visibility, raw flood budgeting and
edge reads are detailed in orders.md's Stage 13 caller matrix. Range1 now
requires the whole move/form/Attack budget rather than `00491760`'s original
target-Attack-only precheck; Range>1 remains direct only.

Approach movement is charged (`0044d4e0:44d55f` → `0045c1e0`, flags 0,0,0).
Budgeting is read-only and remains distinct from that debit, from original
terminal attack move-up (`0048a330` → `00415420`), and from retreat's Flee/
suppression flags (`0044d710:44d78b`, 0,1,1). The port's final attack MP=0
policy is unchanged. Manual and automatic reform share the pinned MP1
collapse; complete attack preflight now precedes reform fatigue/RNG. Rejected
or declined orders preserve gameplay and actual RNG; stale Charge consent
rejects before exact-path movement or committed logs/animation.

T6 (`6f47f03`) also fixes price sampling: 100 men/three rolls quotes 60,
whereas the old post-return-fire reread of 99 men debited 59. Original
`0044d35e` loads unit-zero absolute roster `+0xbc`, `0044d365` multiplies,
`0044d36a` divides by −5, `0044d36c` debits and `0044d383` adds history,
before `0044d3c2` calls `0048aba0`. Quote instructions `00464bf9` and
`00464c09` read strength and divide by 5. Independent raw evidence:
`/private/tmp/cwg2-stage13-t6-price-evidence/price-pin.txt`; independently
rechecked in the T6 spec review's `price-apply-raw.txt` and
`price-quote-raw.txt`. No oracle was used.

The port captures one local pre-exchange cost and reuses it for the result
and existing pool write. Accepted 60 survives the casualty; separate payer
97 still costs 58, free Charge 0. History remains at its existing late write
because `refreshUnitMorale` reads it during combat. The old claim that late
strength sampling was timing-equivalent is superseded: neither history
writes nor strength reads commute across the exchange. Full original timing
is not reconstructed by this bounded fix.

Both normal `0048aba0` and rear `0048c510` HTHCF guards have independently
killed mutants at their intended fatigue assertions; the rear conjunct is
§1b Charge's Stage 11 T4 correction, not an absent guard. This preserves the
**existing** port exchange. Stage 12 #22 is closed for existing callers only:
the original first defender forward-family shot and second attacker
HandtoHand shot remain unmodeled as separate exchanges, and the current
HandtoHand return has different timing. Original `00464330` pre-fire policy
remains unported. No Stage 13 test or grind equality claims otherwise.

The implementation plan's close-out records the actual 1297/1297 and
1,370,575-assertion checkpoint, 61 rebuilt killed mutations, repeated corpus/
Stage 13 runs and unchanged grind streams. Whole-stage spec/quality audits,
root play build and final PR/CI checks are still pending at this documentation
checkpoint; these are T7 code results, not future audit results.

## Stage 14 T1 pins — terrain LOS, Line of Fire, indirect fire (2026-09-30)

Notes-only. Binary `gamefiles/WIN95/Cwg2.exe` sha256 `fefd2c9a…b161`;
disassembly via capstone with the PE section map (`.rdata` VA `0x4ea000` →
file `0xe8a00`). All raw windows: `/private/tmp/cwg2-stage14-t1-evidence/
raw-pins.txt`; corpus checks `corpus-check.log`, `u2-vs-mask.log`,
`scatter-n0.log`, `los-symmetry.log`, `callsite-census.log`. The binding
code-level prescriptions live in the Stage 14 plan's "Verified prescriptions"
section (P-1..P-17); this section is the evidence of record.

### Rounding `00475250` (P-6)

`fldz; fcomp [esp+4]; fnstsw; fld [esp+4]; test ah,0x41; jne +` — C0|C3
are set when `0 < x` or `0 == x`, so `x >= 0` takes the `jne` to
`fadd [4ea3f0]` (+0.5) and `x < 0` falls through to `fsub [4ea3f0]`; both tail
into `__ftol` (`4df1c8`: `fnstcw; or ah,0x0c; fldcw; fistp qword; fldcw`
= truncate toward zero). Round half away from zero. `4ea3f0` = 0.5
(`000000000000e03f`); `4ea3f8` = 0.999999999 belongs to the sibling
`00475280` (ceiling-ish), unused by LOS. `00433eb0(a, d, i, N)` and
`00433ef0` both compute `a + round(i*d/N)` (`fild i; fimul d; fidiv N` or
`__adj_fdiv`; `fstp qword` then `00475250`). For map-sized ints the
quotient's distance from a half-integer is ≥ 1/(2N), far above double
epsilon, so the exact integer `roundDivHalfAway` is equivalent.

### Line builder `004337d0` (P-7)

Entries are 0x14 bytes at `005f4f50`: `+0` col, `+4` row (filled by
`00433e30` → `004341e0`), `+8` axial, `+0xc` spine, `+0x10` skipped; count
`DAT_004f126c`. `00434190` axial = `(W-col)/2 + row` (W even) or
`(W-col-1)/2 + row` (W odd), `W = g_MapInfo` (map columns); `004341e0` is
its C-truncating inverse. `00434150(dc, da)` = `max(|dc|,|da|)` unless both
strictly positive or both strictly negative, then `|dc+da|` (cube distance).

1. Main entries `i = 1..N`: col `c0 + round(dc*i/N)`, axial
   `a0 + round(da*i/N)`, spine 0 (`433877..4338df`).
2. Extra entries only when `N % 2 != 1 && dc && da && dc+da`
   (`4338e1..43390d`).
3. Vertex directions `00434050`: `2dc+da == 0 || da == dc || dc+2da == 0`.
   For odd `i` (`43393f..433aa8`): main entry `i-1` gets skipped=1; push
   spine `(col idx |dc|<=|da| ? i-1 : i, axial idx i)`; then if
   `|dc| < |da|` push spine `(i, i)` else push spine with col idx `i` and
   axial `a0 + trunc(da*i/N)` (`433a79 idiv ebx`).
4. Otherwise `g = 00433db0(dc, da)` (true gcd by downward search; 0 if
   either is 0) and `00433f30(dc, da, g)` must be non-zero: it returns 0 when
   `g < 1`; or `sign(da)==sign(dc)` and `((|dc|+|da|)/g)` is odd; or signs
   differ, `|dc|` even, `(|da|/g)` odd and `|dc| < |da|` (`433fdc jle`); or
   signs differ, `|da|` even, `(|dc|/g)` odd and `|da| < |dc|` (`434033
   jge`). `004752b0` sign maps 0 to +1. Then `step = N/(2g)`; for
   `k = 1..2g`, `i = k*step`, odd `k` only: main entry `i-1` skipped; push
   `(col i, axial same-sign ? i-1 : i)`, then `(same-sign || |dc|<=|da|) ?
   (col i-1, axial i) : (col i, axial i-1)` (`433c02 jge`), spine 0.

Golden lines (hand-derived, emulator-confirmed, identical for W=10 and W=9
because the two axial conventions differ by a constant):
- 202→602: `(3,2,s0,skip)(4,2)(5,2,s0,skip)(6,2)(3,2,s1)(3,3,s1)(5,2,s1)(5,3,s1)`
  (dc=4, da=-2, N=4, vertex `dc+2da==0`).
- 201→205 (vertical, dc=0): `(2,2)(2,3)(2,4)(2,5)`, no extras.
- 202→306 (crossing, dc=1, da=3, N=4, g=1, `00433f30`=1, step 2):
  `(2,3)(3,5,skip)(3,5)(3,6)(3,4)(2,4)`. W=10: a0=6, a1=9; i=1 col
  2+round(.25)=2, axial 6+round(.75)=7, row 7+(2-10)/2=3; i=2 col 3, axial
  8, row 8+trunc(-7/2)=5; i=3 col 3 axial 8 → (3,5); i=4 (3,6). k=1, i=2:
  entry 2 skipped; push (col idx 2 → 3, axial idx 1 → 7) = (3,4); push
  (col idx 1 → 2, axial idx 2 → 8) = (2,4).

**Reversal symmetry (corrects the spec's "not guaranteed symmetric").**
An independent emulator (`tools/los_ref.py`) compared the non-skipped
entry structure (singles + spine pairs, endpoints excluded) of A→B against
B→A for every pair at distance ≤ 20 on 49×64, 90×86 and 25×20 maps
(5,488,225 pairs): **0 differences**; no spine entry ever coincides with an
endpoint (10×12 sweeps, W 9/10); 990,000 random elevation/blocking walks on
a 10×10 map: walk(A,B) == walk(B,A) in every case. The `00433350` sort is
therefore observationally neutral; ported for fidelity, its mutation is an
equivalent mutant.

### Walk `00433440` / `00433750` (P-7)

`'c'` save flag early-out; distance `< 2` → visible. High/low endpoints by
elevation (`hex+0x38` = `MapHex::elevGrid`), tie → the first argument is
high. For each non-skipped entry with `d1 = dist(high, e) != 0` and
`d2 = dist(low, e) != 0`: `B = elev(e) + (00414750(hex+0xc) ? 1 : 0)`.
Non-spine: `H < B` blocks; `L < B` calls `00433750(H, B, L, d1, d2, N)`.
Spine: the first of the pair is evaluated the same way; if it does not block
the partner is skipped; if it blocks, the partner (asserted spine,
`drllos.c` 0x9f) is evaluated without the d≠0 filter and blocks on its own.
`00433750` (raw `433750..4337c8`): visible if `d1 == 0 || d2 == 0`; if
`H == B`: block iff `(B-L)*d1 >= d2`; else block iff `(B-L)*d1 > (H-B)*d2`
(`imul`; `cmp eax,ebx; jle` visible); sixth argument unused; `H == L`
asserts `HH != LH`.

**Off-map line entries (Stage 14 T3 fix round, owner ruling 2026-10-01).**
The walk reads every entry as `g_MapHexGrid[col*100+row]`
(`0x636340 + idx*0xa8`; elevation `+0x38` at `0x636378`, terrain word `+0xc`
at `0x63634c`, raw `43357d..4335a4`) with no bounds check. The grid is a
fixed 100×100 array (`0x636340..0x7d05c0`, in the zero-initialised tail of
`.data`, whose raw size `0x16400` ends far below it). Before every scenario
load `00412bd0` (callers include `loader_ReadNscScenario` and
`save_ReadGameIniSet`) zeroes occupancy over all 100×100 records and calls
`0049a090`, which rewrites every record (raw `49a156..49a26a`, 100 rows per
column, `+0x41a0` per column, up to `0x7d05c0`): `49a193 mov [edi+0x38], 5`
(elevation 5), `+0x30 = 0`, `+0x3c = 2`, `+0x10..+0x1c`, `+0x48`, `+0x94` =
99999; `+0xc` is **not** written. The MHX load then overwrites only the
map's own hexes. So an off-map entry reads elevation 5 and a terrain word
that is 0 in a fresh process (no TRANSFX row, so it never blocks) or whatever
a previously loaded map left in that record. Row −1 at column `c` addresses
`(c−1, 99)`. On all 33 shipped map sizes (xsize ≤ 90, ysize ≤ 98) the line
builder's off-map entries are only row −1 or row == ysize (55.5M lines
checked: no off-map column, no negative index), so every one is a reset
record; off-map entries occur only on spine pairs, often mixed with an
on-map partner. Port (`rules/los.cpp` `entryHeight`): off-map ⇒ elevation 5,
non-blocking, read through `hexAt(map, col*100+row)` (the same addressing);
pairs stay aligned exactly as above, and line-entry distances use the raw
(col, row) form of `00434100`. **Port bound:** a stale terrain word from a
previously loaded map in the same original session is not reproduced.
Corpus (213 maps, 170,029,030 pairs at distance 2..10, 92,800 with an
off-map entry): 0 differences from this model; skipping off-map entries
instead differed on 2,128 pairs (e.g. `2MAN3` 5700→5900, `WASH2` 100→300);
a stale blocking word would change 8,558 pairs.

### Block lookup `00414750` (P-9) — REPLACES the effective-mask key

`00414750(mask)` bsearches `DAT_007d05c0` (stride 0x10, count
`DAT_00636334`) and returns `row+0xc != 0`. `loader_ReadTransFx` strtok-
parses columns 0..3 into `+0/+4/+8/+0xc`, so `+0xc` is TRANSFX col 3 "LOS
Block?". The key passed by the walk is hex `+0xc` (raw `433595..4335a4`:
`mov ecx,[ecx*8+0x63634c]`), i.e. `MapHex::u2` verbatim — NOT the port's
`effectiveTerrFxMask`, which differs on 126,505 corpus hexes (orders.md
"Headline 2" correction); for LOS the difference flips 30 hexes (`u2=33281`
blocks; port mask 33280 has no row). Shipped TRANSFX: 309 keyed rows, 34
with LOS 1, 0 blank cells (the 3 blank lines have no key and are skipped by
`0 < atoi < 999999`); duplicate keys 137 and 1027 carry equal LOS values.

### Wrappers (P-7)

`00433350(unit, hex)`: `local_18 = unit.currentHex`; swap if `hex <
currentHex` (`FUN_00484330`); `004333f0(lowCol, lowRow, highCol, highRow)`.
`004333f0` builds the line in caller order (debug flag 1) then walks.

### Attack-range mark `00433150` (P-13) — mark 2 IS distinct

Clears `+0x90` (hex `unk_0x6c+0x24`) map-wide (`00433e80`), then for hexes
within the weapon Range (UNITTYPE "Spot Range", `+0x54`, when Range < 2):
`DAT_005f3df9 == 0` → 1; else `00433350(unit, hex)`; a 0 with weapon
`+0x90 != 0` becomes 2. Readers: only `004b7a40` (plus the debug
visualiser writes in `004161e0`/`004337d0`). On the artillery/naval branch
(`LAB_004b7be7`) it draws `g_MoveRangeUnreachableTile` for mark 0, nothing
for mark 1, and **a distinct overlay `DAT_005a8da0`** for mark 2 —
registered by `render_LoadMapBits` (`00443dd0:232`) as MAPBITS.LBM rect
(70, 420, 70, 60) (half-zoom `DAT_005acaf0` (35, 210, 35, 30)), the cell to
the right of the shade tile (port `gridCell(sheet, 1, 7)`). Callers of
`00433150`: `0x44ab0b`/`0x44ab79` (`input_SelectUnit`) and `0x4d1b58`
(menu command).

### Click path and `00490430` (P-2, P-10, P-14, P-15, P-5)

Click precedence: orders.md "Stage 14 T1: empty-hex left-click precedence".
`00490430` order (raw `4905db..490796`): codes 0xd, 10, 1, 0xb, 3, then
`00464e50(attacker, target, attackerHex)` (code 2), then `00433350` with
`DAT_005f3df9` (code 0xc). Only for 0 or 0xc and weapon `+0x90 != 0`: kind
(`004752d0`) 0, or 2 with spotted `+0xf4 == 0` → modal
`FUN_00483e50(0x77, 3, 4, "" (DAT_004ed22c), string 407 (DAT_005e1180 =
slot 0x1b4))`, result `6 → 0`, else `10` (`sub eax,6; cmp eax,1; adc esi,-1;
and esi,0xa`); kind 2 spotted → 0 (0xc cleared). Then unconditionally
`DAT_004f9ef4 = 0`, `p = los ? WEAPON+0x94 : +0x98`, `rand() % 100 < p` →
hit (`idiv 0x64; cmp edx,ebp; jge`); on a miss `*target = 00461ed0(...)`.
Both draws happen before code 10 is returned. Only then, for code 0, the
rear-attack modal loop and the shell animation, and at `LAB_00490bc9` the
fish-in-barrel `0x69` modal when the **final** hex holds two units.

`00464e50` (raw `464e50..464f6c`): threshold 1.2, 1.1 when Range > 1 or
class 5 formation 0; `combat_DrlCalcAttackNumber(att, target, attHex, 4, 0)
> threshold` (strict, `fcom; test ah,0x41; jne`) passes; else
`combat_DrlSumTroopsInHex(target) == 0` FAILS (code 2, string 41). The
attack number does not read the target's occupants (stat9, leader +0x70,
terrain Morale for the attacker at the target hex, signed elevation delta
for Range ≥ 2), so an empty hex passes or fails purely on that number.

String 407 (RT_STRING block 26, lang 1033, 151 UTF-16 chars, LF only, 4th
line leading space): "Our fusillade might spook a few birds,\nSir, but we
might better save our shells\nfor an enemy as can shoot back!\n Are you sure
you want to attack there?"; loaded by `0041a570:471` `FUN_0041cb10(0x197,
0x1b4)` into `g_ResourceStringCache[0x1b4]` = `005e1180`.

### Scatter `00461ed0` (P-3)

Candidates: `004747e0(target, d)` for d = 0..5 (that function already
returns -1 for a neighbour failing `00475620`: col ≤ W−2, row ≤ H−2, odd col
⇒ row ≥ 1), distance from the attacker's current hex ≤ Range and ≠ that hex;
result `cand[rand() % n]`. `n < 1` asserts (`drlform.c` 0x2c); release
`util_AssertFail` → `00483a60` MessageBox (Abort/Retry/Ignore): Abort shuts
down, Retry hits `int3`, Ignore returns and `rand() % 0` faults. Brute force
over all 33 shipped map sizes, every on-map attacker/target pair with
1 ≤ distance ≤ R for the shipped indirect ranges {5,6,8,10}: minimum
candidate count 1, zero cases 0 — unreachable.

### Resolution `0048e740` (P-4, P-11, P-12)

- Forward multiplier LOS: raw `48eb74..48eb81` pushes `[0x519e70]`
  (`g_ComboDefenderHex`, the final hex) then `[0x519e38]`
  (`g_ComboAttackerUnit`): `00433350(attacker, finalHex)`. Table
  (`48eb98..48ebed`): miss ×0.3 (`4ea4b0`); spotted & LOS ×1; spotted &
  !LOS ×0.7 (`4ea4b8`); !spotted & !LOS ×0.4 (`4ea4c0`); !spotted & LOS
  ×0.55 (`4ea4c8`); spotted = defender roster `+0xf4`. The second LOS call
  (`48ef70`, `00433350(defender, g_ComboAttackerHex)`) is inside the
  `DAT_004f9ee4` counter-battery block (#11), out of scope.
- Zero defenders (`combat_DrlSetupCombatVariables` sets count = hex
  occupancy and `g_ComboDefenderUnits[0] = -1`): attacker dug-in cleared
  unless class 3/7/8/9/10 (:45-47); CR 1, `FUN_00490290(-1)` no-op, CR 2;
  attacker fire power computed against slot -1 and unused;
  `video_QueueCombatClip(attacker, attackerHex, 0)` (Attacker-fires) still
  queued (:95) and played by `video_PlayQueuedClips`; every defender loop
  skipped; `FUN_00466870/00466730(attacker, 4)` terrain damage; supply −1
  if > 0; the attacker morale block is skipped (it needs a held ranged
  defender); `FUN_0040c920(g_ComboDefenderHex)` (pattern.c fort/0x80000
  overlay refresh) is called vacuously — no port counterpart;
  `FUN_00462190` (Morale/VPs) and the after-combat report `FUN_0048f7a0`
  are both gated on `g_ComboDefenderCount > 0` — **no report or
  Morale/VPs modal**; attacker roster `+0xd4` counter +1 (cap 40) when
  `DAT_004f9ef8 == 0`; `g_DefendingUnitNum` unchanged (guarded by
  `g_ComboDefenderUnits != -1`). Fired/MP handling is in
  `input_ApplyAttackCommand` (`0044d2b0`) after the wrapper, identical to a
  populated attack. Before the wrapper, `00490430` played the shell
  animation (unit sfx 3, shell sprite, 300 ms, impact tile, unit sfx 7).
- Friendly fire `DAT_004f9ef8` (= first defender on the attacker's side,
  :50-52) gates: `FUN_00467c80(attacker, defender, cas)` credit
  (:170-172), the rout credit (:310-312), the rout/retreat attribution pair
  (:364-366, :370-372), the attacker `+0xd4` counter (:482-484; cap 40 at
  :487), adds an extra `FUN_00467c80(defender, 99999)` (:465-467), and the
  end-of-attack `g_DefendingUnitNum` selection (:506-508); it is also
  pushed as
  `00462190`'s `param_1`. `FUN_00467c80` → `FUN_00467a60` is an org-blended
  `historyStat` (`unk_0xd4+4`) writer that the port has never ported for any
  attack (a fourth, previously unrecorded live writer — see the "DISCLOSED
  GAP" list above); roster `+0xd4` is the unported OPEN shard of the
  2026-07-11 dyntrace; the port has no persistent `g_DefendingUnitNum`.
  Only `00462190`'s gate has a port counterpart (`comboMoraleAndVp`'s
  `attackerDefenderSameSide`), already faithful.

### AI path (P-5, P-8, P-16, P-17)

See ai.md "Stage 14 T1: AI LOS sites". Summary: AI attacks call
`input_HandleAttackClick` (`00416c10`) directly from
`ai_DrlProcessOrderMessage` (`00476e60:277`) and only for a kind-2 hex, so
`00490430` (0xc under the shared `DAT_005f3df9`, the roll and scatter)
applies to AI ranged/indirect shots; `00477660` case 0x77 answers 6 without
a draw, and is reached only with Full Visibility off.

### WEAPON column identity

`loader_ReadWeaponTable` (`00406960`) case 0x11 → `+0x8c` (col 17 Range),
0x12 → `+0x90` (Indirect?), 0x13 → `+0x94` (CanSee), 0x14 → `+0x98` (Can't
See) — confirms `combat.cpp`'s `+0x90 == "Indirect?"` reading. Corpus: 20
indirect rows (ids 300/301/314/350/351/352/451/470/471/472 and their
700/800-series twins), all with non-blank cols 0..20; the 121 rows with a
blank CanSee/Can't See are all non-indirect (strtok collapse is harmless).

## Stage 14 close-out (T8) — implemented behavior and boundaries (2026-10-01)

Records what the port now does. The T1 pins above are the evidence of record.
Stage commits (all on `stage14-burn-down`, each approved by a spec review and
then a quality review): T3 LOS core `a56748d`→`6fe62a6`; T4 Line of Fire
`449e0ce`/`4b05ca8`/`f8df665`; T5 AI LOS `9817c6f`/`1cfaef7`/`2b8e29c`; T6
indirect rules `59a9938`/`8100ee5`/`86229bd`; T7 indirect shell
`7b03096`/`775e4b9`/`b4902ce`/`2fede07`/`f70410b`. Retreat admission and
Lane D are in orders.md "Stage 14 close-out".

**LOS module (`rules/los.{h,cpp}`, pure; no `TileInfoTable`, X-1).**
`buildLosLine` ports `004337d0` (axial interpolation, rounding `00475250`
as integer round-half-away, vertex spine pairs, crossing alternatives);
`losHexToHex` ports `004333f0` + walk `00433440`/`00433750` (endpoints
under distance 2 are visible, high/low by `MapHex::elevGrid`,
`B = elev + losBlock`); `losBetweenSorted`/`losUnitToHex` port `00433350`'s
low-id-first sort, which is observationally neutral (reversal symmetry,
P-7; its mutation is a recorded equivalent mutant). The block lookup
`00414750` reads `MapHex::u2` against TRANSFX col 3 "LOS Block?"
(`TransFxRow::losBlock`), never `effectiveTerrFxMask` (P-9). Off-map line
entries follow Andy's 2026-10-01 ruling (Option A): they read the
`0049a090` reset record, elevation 5 and non-blocking, through
`hexAt(map, col*100+row)`, so pairs stay aligned. Corpus: 0 differences
from that model over 170,029,030 pairs. **Port bound:** the original can
also read a stale terrain word that a previously loaded map left in an
off-map record. The port does not reproduce that. It would change 8,558
corpus pairs only after a second scenario load in the same original
session (ledger WATCH row). The `'c'` save-flag early-out, the debug
visualiser and `00433750`'s unused sixth argument are not ported.

**Line of Fire (human and AI attack execution, preference-gated).**
`attackEligibilityFrom(..., bool lineOfFire)` rejects with code 0xc
(`{ok=false, reason="", beepOnly=true}`) only when the flag is on,
`Range > 1`, and `attackRangeMark` gives `kNone`. The check runs after the
gates, reach, reform and MP previews, matching the original order (0xd/10/1/
0xb/3, `00464e50`, 0xc; see the follow-up issue on precedence below). An
indirect weapon is never blocked. Its no-LOS in-range hex is mark 2
(`AttackRangeMark::kIndirectBlind`) and is drawn with MAPBITS cell
(70, 420) (`map_renderer.cpp` `indirectBlindHexes`, P-13). The shell passes
`lineOfFireForRules()` = `prefs.lineOfFire`. When no prefs are bound (as in
headless runs) it falls back to `Prefs{}.lineOfFire`, which defaults to on.
That value reaches `planAttack`, `recomputeMoveRange`'s shading and
`finalizeAttack`'s `AttackOptions::lineOfFire`. The rules default (`false`)
is used only by direct rules callers such as `attack_grind`. Feedback is
No_sir only, through `rejectHint`'s single funnel (`00490330` default
branch). Because AI attacks go through the same shell seam
(`00416c10`→`00490430`, P-5), AI ranged attacks are also subject to 0xc.
Line of Fire is a preference (`prefs.ini`), not a save field.

**AI planner LOS (unconditional).** `scoreFriendlyHex`'s ranged branch, the
`00437f10` richness loop, counts an in-range enemy only if
`losHexToHex(candidate, enemy)` (`ai_planner.cpp` ~:702). This uses caller
order and is not tied to the preference. The candidate-elevation term of
`00436e90` is map elevation (`MapHex::elevGrid`), not LOS. By owner ruling
it is document-only (`kElevationTermUnported = 0`); a follow-up issue tracks
it. Still unported: `00438030` (redirect-tree consumer only), `0043ae00`
(group member sort; the port has no member sort), and the LOS-aware
`004369e0` scorer on its other callers (decision 9
`ai_DrlBestAdjacentAttackHex` `00436540`, `0043bbb0` via `00436fc0`/`00437020`,
`00438780` via `00439400`, `00435210` via `00435480`). The port's
`bestAdjacentAttackHex` keeps its nearest-enemy approximation (comment
drafted for #17). `00475980`/`00478310` are dead in the original (P-17,
acknowledged by Andy) and are not ported.

**Indirect fire (#10; `rules/indirect_fire.{h,cpp}`; WEAPON `Indirect? != 0`
via `combat.h` `weaponIsIndirect`).**
- Targeting: `indirectTargetEligibility` ports `00490430`'s ladder at the
  aimed hex. An occupied aimed hex delegates to `attackEligibilityFrom` with
  Line of Fire off. An empty hex passes the gates with `allowEmptyTarget`.
  An empty hex out of reach is 0xb, No_sir only. The MP preview follows.
  Then comes `00464e50` (P-10): the `calcAttackNumberAtHex(..., aimedHex)`
  mode-4 number must exceed 1.1 (Range > 1, or class 5 formation 0) or 1.2,
  otherwise string 41. A friendly-occupied aimed hex is refused. (At Stage 14
  the port applied `00464e50` to indirect empty-hex targets only, by owner
  ruling; Stage 15 T4 applies it, with the strength fallback, to every ranged
  target, as the original does.)
- Click path (`004161e0`, P-2): `handleMapLeftClick` first tries a move,
  silent when the unit is a deployed indirect unit. It falls through to
  `issueAttackOrder`→`issueIndirectFireOrder` only for the acting side's
  own battery. A limbered gun whose weapon has Form Change gets code 10 and
  is silent.
- Consent: a human empty-hex target opens `ModalKind::kIndirectFire` through
  the S10-5 modal fold. It shows string 407, an empty title and button
  table 4 (`kIndirectEmptyHexConfirmText`). The roll runs whatever the
  answer: No still uses up the draws and returns silently (code 10). The AI
  answers Yes without a draw (`00477660` case 0x77). A stale consent (the
  unit or state changed) is rejected without a roll.
- Roll and scatter: `rollIndirectShot` makes one draw, a hit when
  `roll(0,99) < (LOS ? CanSee : Can't See)`. On a miss it makes a second
  draw `roll(0, n-1)` over `indirectScatterCandidates`. Those are the
  target's `004747e0` neighbours in direction order that pass
  `originalHexOnMap` (`00475620`), are within weapon Range of the
  attacker's hex, and are not that hex; occupancy and passability are not
  checked. `n == 0` cannot happen on shipped maps (P-3).
- CRT-stream draws: the original draws from `rng_RandCrt`. The port has a
  single gameplay stream, so these draws land on `BattleScreen::rng_`,
  following the `00466b80` precedent. The stream order therefore changes
  for indirect attacks only. The T7 grinds attribute their deltas to this
  (MALVER2, WASH2, 2VICKS5).
- Resolution: `resolveAttack` takes `AttackOptions::indirect`, checks
  legality at the aimed hex, and resolves at `finalHexId`. Fish-in-barrel
  (`stackChoiceRequired`/`opts.choice`) is decided on the final hex (P-14).
  When the final hex belongs to the attacker's own side there is no modal
  and the result is Just Artillery (`00490430:138-140`). The forward
  multiplier `indirectFireMultiplier(hit, spotted, losUnitToHex(
  attacker, finalHex))` is ×0.3 on a miss, ×1 / ×0.7 for a hit on a spotted
  defender with or without LOS, and ×0.55 / ×0.4 on an unspotted one (P-11).
  `spotted` is each defender slot's own mark after any scatter
  (`48eb98..48ebed`); it is always set under Full Visibility. An empty final hex resolves with zero defenders: no return fire,
  no report, no Morale/VPs modal, and the attacker-fires clip still plays
  (P-4, `zeroDefenderShot`). Friendly fire (P-12) sets `friendlyFire`,
  keeps the ordinary return-fire and rout steps, and gates
  `attackerMoraleChange` and the pool/VP accrual. `AttackResult::indirect`
  carries the shot.

  > **Superseded by Stage 16 T1 pins (2026-11-20), Q16:** `0048e740` has no ordinary return
  > fire; "keeps the ordinary return-fire" describes the port's round, which has no original
  > counterpart outside the counter-battery block.

**Full Visibility.** With the preference on, `00434300` marks every unit
(roster `+0xf4 = 1`), so every defender is spotted. With it off
(`BattleState::fogOfWar`, [005f3dfb]), the port runs the spotting of
`00434300/4500/4610` (spotting.md), and the unspotted branches are live:
the `0x77` consent on an unspotted aimed hex and the ×0.55/×0.4
multipliers.

**Unported, documented (follow-up issues drafted at T8):**
- Counter-battery duel #11, including its indirect counter-fire multipliers
  (`0048e740:245-260`) and the second LOS call
  `00433350(defender, g_ComboAttackerHex)` (`48ef70`), stays out of scope.
  The forward and return rounds are unchanged.
- `00464e50` for ordinary (non-indirect) ranged attacks: **ported in Stage 15
  T4** (#39) for every ranged target, superseding the Stage 14 owner ruling
  that limited it to indirect empty-hex targets. When the number fails on a
  **populated** hex the original does not reject outright: it passes if
  `00475180(attacker) / 004694d0(target) > 4.0` (`_DAT_004ea230`, raw
  `464f2a..464f59`), so the T1 "`== 0` FAILS" wording above covers the
  empty case only.
- The original's No_sir-only feedback for ranged 0xb, and its rejection
  precedence 1 (MP) / 0xb (reach) / 3 (supply). **Ported in Stage 15 T3**
  (#41): the ranged ladder runs in `00490430` order and 0xb plays No_sir
  only, on the indirect occupied-hex path too. (At Stage 14 the port showed
  the "no chance … at this range" modal and checked supply, then reach, then
  MP.)
- The `00467c80`→`00467a60` org-blended `historyStat` writer is unported for
  every attack. The friendly-fire gates on it, on the `+0xd4` counter and on
  `g_DefendingUnitNum` therefore have no port counterpart.
- The original's retreat search (five-direction recursive, budget 10,
  exactly-one-friendly fallback, rout-wrapper formation collapse): **ported in
  Stage 15 T6** (#38); see orders.md "Stage 15 close-out (T10)".

## Stage 15 T1 pins — attack ladders, retreat search, rout collapse, leader chain (2026-11-18)

Notes-only. Binary `gamefiles/WIN95/Cwg2.exe` (sha256 `fefd2c9a…d993b161`,
image base 0x400000), capstone 5 from system `python3`. Evidence
(gitignored): `re/export/stage15-evidence/` (research pass: `NOTES.md`,
`win_*.txt`, `gate-raw-*.txt`, `hist-gate-findings.txt`) and this task's
`re/export/stage15-evidence/t1/` (`raw_<addr>.txt` from `t1/fn.py`, which
disassembles from an address to the next decomp shard; `scan_rout_sites.py`;
`dir434230_model.py`; Lane C under `t1/laneC/`). Tags: **B** = the
decision-relevant instructions were walked in the raw window cited; **D** =
decompiler reading only; **M** = model-compared (Python model, not bytes);
**U** = unresolved. Port lines are at `70271e8`. The refusal code → feedback
map is in orders.md "Stage 15 T1: refusal code → feedback map".

Roster offsets are absolute (`[0x7d0fc0] + unit*0xf8 + off`); Ghidra's
`unk_0x4 + N` reads land at `N + 4`. Port names: `+0x74` stat7, `+0x78`
stat8, `+0x7c` stat9, `+0x84` stat10, `+0x88` stat11, `+0x8c` hexId, `+0x9c`
supply, `+0xa0` mp, `+0xac` outcomeCode, `+0xb0` formation
(`battle_state.h:23-33`).

### Q1. Melee ladder `00491260` `combat_DrlCanWeAttack`, end to end (B, `t1/raw_491260.txt`)

Signature `(unit, targetHex, int* pathLen, int* path, int* rollOut)`. The
code lives in `esi`. Every write to it, in address order: `491403` (result
of `00491760`), `491420` (2), `491447` (2), `491471` (result of `00464a70`),
`491494` (3), `4914b2` (6), `4914e7` (−1). Early returns: `4912c3` (0xd) and
`49136d` (1). Nothing else writes `esi`; the tail exits at `4916d0`,
`491731` and `491756` return `esi`.

| # | Raw | Condition | Code | Side effects |
|---|---|---|---|---|
| 1 | `4912b1..4912d9` | `[0x7d0d20 + g_TurnScheduleIndex*0x14] == 1` (night; Q11) | 0xd | clears `DAT_004f4924` (Charge armed) |
| 2 | `4912da..491379` | `state_ComputeMovePath(unit, +0x8c, target, pathLen, path, 0, 0)` with the strict-stacking flag `DAT_004f40f8 = 1` (orders.md §2 stacking pin); if `*pathLen <= 0` (`491342 jg`) it retries with the flag 0; if that also gives `<= 0` | 1 | a successful retry sets `local_4 = [esp+0x18] = 1` (`49137a`): the only path passes through a friendly-occupied hex |
| — | `491382..4913e2` | asserts Range ≤ 1 (`drlcmbt.c` 0xc08) and `path[n-1] == target` (0xc09) | — | `DAT_004f9ed4 = path[n-2]` (`4913ec..4913f0`), the attack-from hex |
| 3 | `4913e5..491407` | `00491760(unit, target, n, path) != 0` (Q2) | 1 | skips every later rung |
| 4 | `491409..491420` | `004651c0(unit) == 0` (Q3) | 2 | clears `DAT_004f4924`; skips rung 5 (`491425 jne 491481`) |
| 5 | `491429..491447` | `00464e50(unit, target, DAT_004f9ed4) == 0` (worthiness, Q13) | 2 | clears `DAT_004f4924` |
| 6 | `491450..491477` | only if `DAT_004f4924 != 0`: `00464a70(unit, target, DAT_004f9ed4, 1, rollOut)` (Charge affordability, orders.md §1b) | its return, 5 or 7 | non-zero clears `DAT_004f4924`; 0 (including the free charge) keeps it set |
| 7 | `491485..491494` | `supply - 1 < 0` (`dec; jns`), i.e. supply ≤ 0 | 3 | — |
| 8 | `49149d..4914b2` | `supply - DAT_004f4924 - 1 < 0`: equals rung 7 for an ordinary attack, supply ≤ 1 for an armed charge | 6 | — |
| 9 | `4914b7..4914e7` | only if `local_4 == 1` and code 0: `r = 0048ab80(unit, DAT_004f9ed4, target, 1)` (mode 1, Q4); `r == -1` or `004748a0(r, target) == 0` | −1 | — |

The four `DAT_004f4924` clears (rungs 1, 4, 5, 6) are the only refusal writes of the flag; codes 1, 3,
6 and −1 (a −1 reaches 00490330 only once its 0x65 prompt is declined) keep it armed for the retry. Ported (Stage 47, #153)
as `refusalDisarmsCharge`, applied by the shell's `rejectLadderRefusal`; the port-only gates and stale
rejections keep it too.

Tail, after the code is final:

- `4914ec..491564`, for **every code that reaches the tail** (all but the
  early 0xd and 1 returns): attacker UNITTYPE class
  (`+0x2c`) == 3 (Specialist) and target occupancy (`grid+0x6363a0`) == 2 →
  modal `0x68` (title string 386 "Multi unit attack Question", body string 24,
  buttons `0x276a`); `DAT_004f9ee8 = 1`, then 0 if the answer is `0x929`.
  The port deliberately shows this picker only after eligibility (combat.md
  "Wave 6 Task A", Arm B); unchanged here.
- `491564..491670`, code 0 only: for each target occupant in stack order,
  `00463840(occ, DAT_004f9ed4, target, 0, attacker)`; the first result 1 shows
  modal `0x66` NOTICE / string 20 ("attack is coming from behind"), the first
  result 2 shows "SURPRISE ATTACK !!!" (385) / string 21, or string 48 ("caught
  them limbered up") when that occupant's Range > 1; then the loop stops.
- `491670..491753`, code 0 only: the first target occupant with supply ≤ 0
  shows NOTICE / string 49 (its Range > 1: "cannons … no shells") or string
  26 ("defenders have no ammunition"). Return 0.

**Codes 4, 8 and 9 are never produced by the live engine (B, by
enumeration).** The full `esi` write list above, the two early returns, the
return values of every callee that feeds `esi` (`00491760` 0/1, `004651c0`
0/1, `00464e50` 0/1, `00464a70` 0/5/7 — all nine `ret` sites in
`t1/raw_464a70.txt`), and the whole of `00490430` produce none of them.
`00490430` (`t1/raw_490430.txt`, `490430..4911d8`) has a single exit,
`4911cf mov eax, esi`, and its every `esi` write is `490436` (0), `490577`
(0xd), `4905aa` (0xa), `4905c0` (1), `4905cd` (0xb), `4905dd` (3), `4905fc`
(2), `49061e` (0xc), `4906a8` (0), `4906bb..4906be` (the `0x77` answer: 0 or
0xa) and `4906fa` (0). `00490330` has exactly two callers,
`416d3c` (ranged) and `416ff3` (melee) (`t1/xref_lane_a.txt`). The string
slots of codes 4/8/9 (`5e0b58` = 43, `5e0b44` = 38, `5e0b60` = 45) are
referenced only by `00490330` and by `00427640` ("show combat error message"),
the presenter of the `Combat.c` engine that the 2026-07-11 dyntrace found
not to be the live standalone path (callers: `45c3b1` pushes 0; `45f871` and
`46077f` pass the code of `combat_CanWeAttackThisHex` `004205c0`, whose only
`mov reg, imm` code constants are 9, 2, 3 and 6; whether those callers are
ever reached was not established here). So the `00490330` arms 4, 8 and 9
have no producer on the live attack path. The spec's "code 4 = no place to fall back to" is the
mode-1 probe below, and it is code −1, not 4.

**Port mapping (at T1; superseded — Stage 15 T5 ports the nine rungs in this order in
`combat_eligibility.cpp` `meleeLadder`, rung 9 in `attack_plan.cpp`; see "Stage 15 close-out
(T10)").** Then: `attackGates` `combat.cpp:283-304` (fired, supply,
occupancy, limber), `canAttackHex` :309-321 (adds reach), `attackEligibilityFrom`
:370-414 (reform, MP, Line of Fire), `resolveAttack` runs `canAttackHex`
(:2080) before `attackEligibilityFrom` (:2131). Rung 2 = the port's path
reachability (movement); rung 3 = `checkAttackMpCost` / the MP preview; rung
4 has no port counterpart; rung 5 exists only for indirect empty hexes
(:416-446); rung 6 = `planCharge`/`chargeReadiness` (Stage 11); rungs 7/8 =
the port's supply gate (one test, and supply is checked before MP today); rung
9 has no port counterpart.

### Q2. `00491760` move-and-attack MP budget (B, `t1/raw_491760.txt`; confirms orders.md:2583)

Inputs `(unit, target, n, path)`; `path[0]` is the unit's hex and
`path[n-1]` the target. Returns 1 (refuse, code 1) or 0. Budget `mp =
roster+0xa0`.

- `4917f9`: weapon Range (`WEAPON+0x8c`) > 0 (in this ladder: Range 1) →
  `mp - TERRFX(unit, target).+0x18 < 0` (`sub; jns`) → 1, else 0. Nothing
  else.
- Range 0: for `i = 0 .. n-3` (`ebp = n-2` iterations, skipped when
  `n-1 <= 1`, `491851 jle`): `mp -= 00414e30(unit, path[i+1], path[i], 0).+0x10`
  (ordinary step cost; the last edge into the target is excluded).
- `4918f3..4919ad`: if class ≠ 5, formation (`+0xb0`) == 0 and UNITTYPE
  "Form Change" (`+0x4c`) ≠ 0: form hex = `path[n-2]` when `n > 2`
  (`49192f jle`), else the unit's own col/row (`+0x90/+0x94`);
  `mp -= TERRFX(form hex).+0x14`; a Form cost `<= 0` (`49199f jg`) forces
  `mp = -1`; formation is set to 1 for the next lookup.
- `4919b8`: if `mp >= 0`: `mp -= TERRFX(path[local_c]).+0x18` (`local_c` is
  `n-1`, so the target) and `mp < 0` → 1; `mp < 0` before this also → 1.
- `491a26..491a31`: the remainder goes to `DAT_00519e24`; formation is
  restored. No live MP is spent.

No correction to orders.md:2583. Port: `computeAttackMpCostPreview` /
`checkAttackMpCost` (`combat.cpp:329-368`) and `planAttack`'s approach preview
model the Range-0 budget. For Range 1 the port **deliberately** requires the
full move + Form + Attack budget instead of `00491760`'s Attack-only early
exit (approved Stage 13 deviation, orders.md "Stage 13 T4" and "Stage 13
close-out", ~2685 and ~2757), and it picks the approach hex itself (lowest
raw path cost, then hex id) where the original uses `state_ComputeMovePath`'s
penultimate hex. A faithful rung 3 for Range 1 would reverse that ruling;
see the findings.

### Q3. `004651c0` "too beat up" gate (B, `t1/raw_4651c0.txt`)

Switch on the byte `DAT_005f3df8` (the Beginner/Intermediate/Advanced
difficulty, menu.md:149; combat.md:1353's "combat context" wording names the
same byte). The leader block is `combat_DrlBuildLeaderInfluenceBlock`
`0044aed0(unit)`: `+0x6c` = u7, `+0x70` = u8 (after its attached-org and
adjacency blending). Returns 1 = pass, 0 = code 2 (string 41).

- 0 (Beginner) `4651e8..465234`: pass iff stat7 > 24 and stat8 > 24 and
  stat9 > 24 (`cmp 0x18; jg`; each test returns 0 on failure, in that order).
- 1 (Intermediate) `465235..4652aa`: the same three tests, then
  `(160 - stat8 - stat9 - stat7) < u8` (`0xa0`, `setl`, strict).
- 2 (Advanced) `4652ab..465367`: `t = ((u7 * 4.0 + stat10 + stat11) * (1/6)
  - 70.0) * (-1/3) + 24.0` (`4ea230` = 4.0, `4ea310` = 0.16667, `4ea318` =
  70.0, `4ea320` = −0.33333, `4ea328` = 24.0); pass iff stat7 > t, stat8 > t
  and stat9 > t (`fcomp; test ah,0x41; je` continues, so equality fails), and
  `(170 - stat7 - stat9 - stat8) < u8` (`0xaa`, `setl`).
- Any other value (`4651df`): returns 0 (refuse).

Port inputs: `BattleUnit::stat7/stat8/stat9/stat10/stat11`; u7/u8 =
`leaderInfluenceValue(…, kSeverityBias / kBreakpoint)` (`combat.cpp:1275-1293`,
own leader only, the disclosed approximation of `0044aed0`'s blending);
difficulty = `AttackOptions::difficulty` (`combat.h:1610`) / `Prefs::difficulty`.
The port had no counterpart of this gate at T1; Stage 15 T5 ports it
(`meleeDifficultyGatePasses`, melee rung 4). Second caller: `state_ValidateMoveOrder`
`0045bd70` at `45c18e` refuses a move (modal `0x74`) when it fails; not
chased.

### Q4. The mode ≠ 0 search reached from `4914cc` (B, `win_0048a490.txt` `48a5b4..48a726`; `t1/raw_416c10*.txt`)

Call: `0048ab80(unit, DAT_004f9ed4, target, 1)` → `0048a490(…, mode 1,
budget 10)`, so origin = the attack-from hex and away = the enemy target, and
`d = 00434230(origin, target)` is exact (adjacent). Mode ≠ 0 does, in order:

1. `48a5cf`: `004dca30(target, unit, 1)` admits → return target (an
   enemy-held target never admits: `4dcafe` side test, or occupancy 2).
2. `48a5ed`, `48a636`: the origin's neighbours `d+1` (table `+0x38`) and
   `d+5` (`+0x50`), no bounds or attacker-hex checks; the first that admits is
   returned.
3. `48a67f..48a704`: if the target has occupancy 1 and a same-side occupant,
   `0048ab80(unit, target, neighbour(target, d), 2)`; else −1.

Both flank hexes are adjacent to the target, so the `004748a0(r, target)`
test at `4914db` always passes for a found `r`. **What it decides:** a melee
attack whose only approach path enters friendly-occupied ground (rung 2's
retry) and whose final approach hex has no admissible flank hex returns −1.
`00416c10` (`416d7a..416d9f`) then raises modal `0x65` (buttons 4, title
string 383 "WARNING", body string 10: "Sir, if we do not capture the enemy
position, the brigade has no safe place to fall back, and will surely break
and run. Are you sure you want the boys to…"). IDYES (6) clears the code to
0 and the attack proceeds; any other answer passes −1 to `00490330`, whose
default arm plays No_sir unless `ai_IsAutoPlayEnabled()`. The AI auto-answer
for `0x65` is 7 (`00477660`, D), so an AI-issued attack in this situation is
always refused, silently. Admission is `004dca30` flag 1 (the Flee column,
orders.md "Stage 14 T1"), with the attacker's current formation.

Port at T1: no counterpart. It is a confirm rung inside the melee ladder, not a
pure refusal, so spec Lane B item 5 needed a decision (see the findings
below). Stage 15 T5 ports it: `flankFallbackExists` (`rules/retreat.cpp`) and the
`0x65` WARNING modal; the AI answers No (WATCH S15-A1 for the approach).

### Q5. `00434230(origin, away)` for a non-adjacent away hex (B for the scan, M for the closed form; `win_00434230.txt`, `t1/dir434230_*.py`)

`434243`: `004337d0(origin, away, 0)` builds the line in **caller order**
(the third argument only gates the debug visualiser, `004337d0:28,150,172`,
D). `434261..43429e`: for list entries `k = 0 .. count-1` in builder order
(main entries `i = 1..N`, then every pushed spine/crossing entry in push
order; **skipped entries are not skipped**), id = `col*100 + row`
(`00475510`); for `d = 0..5`, `004747e0(origin, d) == id` → return `d`. The
first entry that is an origin neighbour wins. With no match the loop leaves
`d = 6`, the `i < gNumLosHexes` assert fires (`drllos.c` 0x207) and 6 is
returned; with `count == 0` (origin == away) it returns 0 after the assert.
`004747e0` returns −1 for a neighbour failing `00475620` (col ≤ W−2,
row ≤ H−2, odd col ⇒ row ≥ 1), so an off-map main entry is passed over.

Closed form (M; 212,800 interior pairs on 40×40/39×40 at distance ≤ 9, and
113,120 all-on-map pairs on 20×20/19×20; `dir434230_model_output.txt`,
`dir434230_edges_output.txt`): `d` is the direction of main entry 1, except
(a) on the same-sign vertex lines `dc == da` (axial, `dc ≠ 0`), where entry 1
is 2 hexes away and `d` is the direction of the first spine entry
`(dc 0, da sign)`, i.e. straight N or S; and (b) 112 edge pairs whose entry 1
fails `00475620`, where a later entry decides. No interior or edge case
returned 6. The modelled `d` is always one of the origin neighbours at
minimal distance to the away hex (105,600 of 105,600 pairs at distance
2..9, `dir434230_mincheck_output.txt`), which is the candidate set
`retreat_sim.py` section 2 enumerates, so that section's all-candidates
claims stand. But 86,400 of those pairs have a tie, and there the line rule,
not any distance rule, picks `d`; a port or a test literal that breaks the tie
otherwise (e.g. lowest index) picks a different `d` on many of them.

Port: `buildLosLine` (`rules/los.cpp:85-129`) keeps the original's entry
order and keeps skipped entries in the list, so `d` is computable from
existing code: iterate `buildLosLine(origin, away, xsize)` and return the
first `d` whose `004747e0`-numbered neighbour (port `hexNeighbors` plus the
`originalHexOnMap` `00475620` bound) equals `col*100+row`. Corner left U: an
entry `(0, -1)` would encode as −1 and match an off-map neighbour; not
observed in the sweeps.

### Q6. Rout formation collapse and the attacker side (B, `t1/scan_rout_sites_output.txt`, `t1/raw_48b*.txt`, `t1/raw_48f3b0_48f480.txt`)

Linear sweep of `48aba0..48f600` for every store to roster `+0xb0`/`+0xac`
and every call to `00498be0`/`00498990`/`00497760`: 11 formation stores,
each paired with an `+0xac` store, and no others.

**Defender sites (confirmed).** `48b50e` and `48c121` (`0048aba0`, first and
second exchange), `48ce9d` and `48dabc` (`0048c510`), `48e4a7` (`0048dee0`),
`48f369` (`0048e740`). Each is in the defender loop (base `0x519e30`), on
slot outcome == 2 only (`cmp eax,2; jne`): formation ← 0 (a zero register),
then the two history calls, then `+0xac` ← the outcome (2) — except `48f369`,
where `+0xac` (`48f381`) precedes the history calls (`48f39d`, only when `DAT_004f9ef8 == 0`, and `48f3d2`) —
then `00498be0(unit,
0, 1)` (`48b585`, `48c194`, `48cf1c`, `48db35`, `48e51f`, `48f3f0`; the
middle push is the same zero register), then `00497760` if the outcome is 2.
Outcome 1 (retreat) reaches the same resolver call without the two stores.

**Attacker sites (pinned; `t1/raw_48b300_48b420.txt`,
`t1/raw_attacker_sites_2_3_4.txt`, `t1/raw_relocate_guards.txt`).** All
write `g_ComboAttackerUnit` (`0x519e38`), guarded on its outcome slot
`0x519e48 == 2`; formation ← `esi` = 0 (`xor esi,esi` at `48b3b1`, `48bf98`,
`48cd38`, `48d951`; `edi` = 0 at `48f450`):

| Site | Wrapper | Guard | Writes | Resolver |
|---|---|---|---|---|
| `48b3e2` / `48b403` | `0048aba0` exchange 1 | `[0x519e48] == 2` (`48b3c8`) | formation ← 0, `+0xac` ← 2 | `00498990(0)` at `48b6cb`, when `local_14 == 2` |
| `48bfcd` / `48bff6` | `0048aba0` exchange 2 | same | same | `00498990` at `48c2cf` |
| `48cd6d` / `48cd95` | `0048c510` exchange 1 | same | formation ← 0; **`+0xac` ← `[0x519e48 + 4*edi]`** (`48cd74`), see below | `48d063` |
| `48d986` / `48d9ad` | `0048c510` exchange 2 | same | same | `48dc76` |
| `48f450` / `48f46c` | `0048e740` | attacker slot outcome == 2, in the attacker loop (base `0x519e38`, count `DAT_00519e7c`) | same | `00498990(slot)` at `48f4bd`, for outcome 1 or 2 |

**Quirk at `48cd74` (B).** `edi` there still holds the earlier per-defender
loop's counter (`48cc78 inc edi; 48cc79 cmp [0x519e78],edi`, then `48cc88 jne
48cd38` when the attacker outcome is non-zero), i.e. `g_ComboDefenderCount`.
So the attacker's `+0xac` gets `[0x519e4c]` (attacker slot 1's outcome, set
only in counter-battery setup, `00495ea0:69`) with one defender, or
`[0x519e50]` (defender 0's per-exchange accumulator, zeroed by `00495ea0:46`)
with two — not 2. Decomp `0048c510:256` shows the same `(&DAT_00519e48)[iVar10]`.
The values at runtime are U (they need a capture); the formation collapse is
unaffected. The other four sites store 2 (`48b403` `edx = 2`; `48bff6`,
`48d9ad` `ebx = [0x519e48]`; `48f46c` `ebp = [slot+0x10]`). Relocation
guards: `48b6c2`, `48c2c6`, `48d043`, `48dc56` all `cmp [esp+0x18], 2; jne`
then `push 0; call 00498990`.

> **Superseded by Stage 16 T1 pins (2026-11-20), Q9:** two defenders is settled from code
> (`[0x519e50]` = D0's men lost to this attack; 5 gets the attacker deleted in the tail). One
> defender reads A1's slot, seeded only while the last ranged attack's counterfire flag is still
> set and an attacker hex holds two units: session history, not settleable by one capture.

`0048dee0` has no attacker store and calls `00498990` unconditionally
(`48e54c`). The attacker never goes through `00498be0`. Order inside the melee
wrappers (`48b3b1..48b6d3`): attacker store → `004974c0(attacker)` lifts the
attacker off its hex (`48b4b2`; the hex is cleared, `currentHex = -1`) →
defender loop with the `00498be0` calls → advance into an emptied hex
(`00497550`) when the attacker outcome is 0 → `00498990`. `0048e740` never
lifts the attacker: the eight `004974c0` callers (`t1/xref_4974c0.txt`) include
the four other wrappers but no address in `48e740..48f600`.

**`00498990(slot)` relocation (B, `t1/raw_498990.txt`).**
1. `4989d9`: `004dca30(attackerHex, attacker, 1)` admits → keep that hex.
   With the attacker still on its hex (`0048e740`) and alone, the
   own-occupant rule admits without a terrain test, so **the relocation step
   leaves a routed or retreating ranged attacker on its own hex**. In the
   melee wrappers the hex is empty or holds the stack partner, so the Flee
   admission (with the collapsed formation for a rout) decides.
2. `4989eb..498a55`: else neighbours `d = 0..5` of the attacker hex that are
   adjacent to the defender hex (`004748a0`) and admit; the first wins.
3. `498a5c..498ab2`: else `+0xac` ← 2 and slot outcome ← 2 (**no formation
   write**), `0048ab80(attacker, attackerHex, defenderHex, 0)` (mode 0). The
   result is not checked for −1 or for the own hex: a −1 decodes to (0, −1),
   fails `004dca30`, and hits the `CanStackUnitHere` assert (`combatrl.c`
   0xc35) before `00497550` (U: what Ignore then does).
4. `00497550` moves the unit (to the same hex in case 1); outcome 1 →
   NOTICE / string 29 ("The attackers withdrew…"), supply −2 (floored at 0)
   and a supply-pool update; outcome 2 → `00497760(attacker, 1)`.

**`00497760` `combat_DrlExecuteRetreatOrSurrender` runs after every rout
except a trapped defender's, and is not pinned here (D only).** A trapped
defender leaves `00498be0` with slot outcome 5 (`498e3b`), so the wrappers'
`cmp [slot],2` guard skips the call; a routed attacker reaches it inside
`00498990`. Its other caller is `00497f60` (the half-start routed sweep,
`497fb9`). Its decomp
shows a surrender/removal branch (`00497eb0` test → `004974c0`, `+0xac` 5),
a flee-target path (`00498810` / `00498710`, roster `+0xe4/+0xe8`, orders.md
§1a's "retreat-outcome resolution flag"), MP set to
`round(UNITTYPE.MP * _DAT_004ea540)`, a `state_ExecuteMoveOrder` flee move,
supply ← 0 during an attack, and removal when no path exists. So the final
hex of any routed unit — and whether a routed ranged attacker really stays —
depends on this function. The port has no counterpart (the `orders.h`
`sweepRoutedUnitsForRally` comment calls it unported). U.

**Port mapping (Stage 15 close-out; the T1-time mapping is superseded).**
Defender: `resolveAttack` → `resolveMoraleOutcome` (`rules/retreat.cpp`)
collapses a rout (formation 0, `outcomeCode` 2) before the search, then
`resolveRetreatOrDestroy` → `findRetreatHex` (the `0048a490` mode-0 search);
the trapped branch overwrites the code with 5 (`498e1f`) and removes the unit.
Attacker: only the `0048e740` attacker has a pass — `relocateBrokenAttacker`
collapses a rout and runs `00498990` (never removes; string 29 and supply −2
on a withdrawal). The melee attacker's outcome still feeds only the morale/VP
aggregate and the CR 0x18 history term: no collapse, `outcomeCode`, notice,
supply −2 or relocation (new-issue draft at the close-out).

Per site (the port has one morale pass per attack; exchange 2 re-applies
only the stat decrements):

| Original site | Port counterpart |
|---|---|
| `48b50e` (`0048aba0` ex. 1, defender) | `resolveMoraleOutcome` (kMelee), collapse then search |
| `48c121` (`0048aba0` ex. 2, defender) | none — no exchange-2 morale/retreat pass |
| `48ce9d` (`0048c510` ex. 1, defender) | `resolveMoraleOutcome` (kRearAttack), collapse then search |
| `48dabc` (`0048c510` ex. 2, defender) | none |
| `48e4a7` (`0048dee0`, defender) | `resolveMoraleOutcome` (`kShortNoReturn`, Range 1), collapse then search |
| `48f369` (`0048e740`, defender) | `resolveMoraleOutcome` (kRangedMutual), collapse then search |
| `48b3e2`, `48bfcd` (`0048aba0` attacker) | none (predictor only) |
| `48cd6d`, `48d986` (`0048c510` attacker) | none (predictor only) |
| `48f450` (`0048e740` attacker) | `relocateBrokenAttacker`: collapse on a rout, then `00498990` |

### Q7. `LAB_0048f3ea` and `DAT_004f9ee0` (B, `t1/raw_48f3b0_48f480.txt`, `490c80..490dd0`)

`DAT_004f9ee0` = **the defender withdraws its artillery**. References
(`t1/xref_lane_a.txt`): zeroed by `00416c10` before `00490430` (`416c58`) and
copied into the attack command (`416ca7`); restored from the command by
`input_ApplyAttackCommand` (`44d3d7`); written in `00490430` at `490d0a` (1)
and `490d16` (0); read in `0048e740` by the instructions at `48eac0` and `48edf0` (operand addresses `48eac2`, `48edf2`), and at `48f3de`.
Writer: after the code-0 path of `00490430` (`LAB_00490bc9`), when the final
hex holds a Range > 1 unit (`004911e0`) and no class 9/10 unit, modal `0x6a`
(audience 2, buttons `0x270f`, title string 388 "Artillery Retreat Question", body string 47 "Defender: Will you
withdraw your artillery, while the bombardment is just startin'?"); IDYES →
1. When it is 1, `490d20 jne 490e57` skips the counter-battery question
(`0x6b`, title 389 "Artillery Duel Question", body string 50, `DAT_004f9ee4`), so the two flags are exclusive. AI
answer (`00477660` case `0x6a`, D): one `rng_RandCrt` draw, 7 (No) when
`(r*100) >> 15 < 0x60`, else 6.

Readers in `0048e740` (addresses B, semantics D): `:108` (instruction at `48eac0`) multiplies the forward fire power
against a Range > 1 defender by 0.25 (`4ea478`); `:204` (instruction at `48edf0`) is the #11
duel gate `DAT_004f9ee4 != 0 && DAT_004f9ee0 == 0`; `:358` (`48f3dc..48f3ea`)
sends the defender at index `local_18` (the last Range > 1 defender, `:53-61`
and `:322`) with outcome 0 to `00498be0(unit, 0, 1)` — the withdrawal moves
the battery through the ordinary retreat resolver, without formation collapse
or `00497760`.

**Not inside the #11 block.** The `48f3dc` test sits in the defender
resolution loop that starts at `48f346`, after the duel block
(`0048e740:196-291`, entered at `48edf0`) has ended; it is reached whether or
not the duel ran. But the mechanic (the modal, the 0.25 multiplier and the
withdrawal) is one feature that is wholly unported, and #11's issue text
already names `DAT_004f9ee0` as an unpinned gate term. Port: no counterpart
(`combat.cpp:2508` only mentions the flag). It stays out of Stage 15 with
#11; the pin above should be added to #11.

### Q8. `00498be0` and `00498990` consumption of the search (B, `t1/raw_498c60_498cd0.txt`, `win_00498be0.txt`)

`00498be0(unit, mode, check)`; every caller passes `mode = 0`, `check = 1`.
`498c5c..498c87`: `0048ab80(unit, g_ComboDefenderHex (0x519e70),
g_ComboAttackerHex (0x519e74), mode)` — origin is the defender hex, away the
attacker hex. `498c99..498cad`: result == `unit+0x8c` **or** (result ==
`g_ComboDefenderHex` and mode == 0) → −1 (trapped). A result elsewhere
retreats (D for this branch's details): modal string 28 ("the defender's men have given up their
ground"; string 29 when `mode != 0`), supply −2 (to 0 below 3) when
`mode == 0`, retreat clip, facing
history cleared, morale recomputed, `0044d710` move with `DAT_004f40f8 = 0`.

Trapped: naval classes 0xb/0xc get `004b7ec0`. Then `004748a0(defenderHex,
attackerHex)` (`498d0a`; `498d14 je` → string 33 path, B): **not adjacent** → string 33 ("deserted"), the unit's
strength to `g_BattleDestroyedBySide`; **adjacent** → string 31 ("had no
choice but to surrender"), to `g_BattleSurrenderedBySide`. Both remove the
unit (`004974c0`), set `+0xac = 5` and its slot outcome 5. Port:
`resolveRetreatOrDestroy` (`rules/retreat.cpp`: trapped when the search finds no hex or
returns the unit's own hex) matches the own-hex rule; the presenter keys off `destroyed`
(battle_screen trapped notice), matching the adjacency selector.

`00498990` (Q6) applies **none** of these rules: own hex first, then
attacker-hex neighbours beside the defender, then a mode-0 search whose
result is used unchecked.

### Q11. Night rung (B, `t1/raw_491260.txt` `4912b1`, `t1/raw_490430.txt` `490565`, `t1/raw_turntime_loader.txt`)

Both ladders test `[0x7d0d20 + g_TurnScheduleIndex(0x5e0624)*0x14] == 1`
(`cmp …,1; jne`). `loader_ReadTurnTimeTable` `00470580` fills 0x14-byte rows
from `g_TurnTimeTable` `0x7d0d10`: the time string at `+0`, the row index at
`+0xc`, and the second column's `atoi` at `+0x10` (`47066d mov [ebp+0x10],eax`;
`470675 add ebp,0x14`). So the test reads TURNTIME column 2 of the row at
`g_TurnScheduleIndex` (0-based). Shipped `SPREAD/TURNTIME.TXT`: 1 at 3:00,
20:00 and 24:00; 2 at 6:00; 3 at 19:00; all others 0 (av.md:770 agrees). Only 1 refuses: dawn (2) and dusk (3) are
allowed. Port: `turnScheduleIsNight` (`gamedata/turn_schedule.cpp:21-25`,
`fieldInt(t, idx, 1) == 1`) via `TurnController::isNight`
(`rules/turn.cpp:196-199`) is exactly this test.

### Q13. Windows the spec relies on, re-walked (B)

- **Dispatch `00416c10`** (`t1/raw_416c10_head.txt`, `416c48..416c52`): `ebx =
  WEAPON[+0x8c]` (Range) of the selected unit; `cmp ebx,2; jl 416d4f` → melee
  `00491260` (`416d70`), else `00490430` (`416c89`). Confirmed.
- **Ranged `00490430`** (`t1/raw_490430.txt`, `490565..490623`): 0xd night
  (`49056d`), 10 formation 0 and Form Change ≠ 0 (`490588`, `4905a3`), 1
  `mp - TERRFX(target).+0x18 < 0` (`4905bb jns`), 0xb `distance > Range`
  (`4905c7 cmp [esp+0x2c],ebp; jle`), 3 supply ≤ 0 (`4905d4 jg`), 2
  `00464e50(unit, target, DAT_004f9ed4)` == 0, 0xc `00433350` == 0 and
  `DAT_005f3df9` ≠ 0. **Sharpened:** `490623 cmp esi,0xc; je 490630` — 0xc
  does not return at once (B). With an indirect weapon (`DAT_004f9ef0`) the
  `0x77` block can overwrite it (Stage 14 "Click path"); with a direct weapon
  it is returned through `490796 jne 490bc9` → `490bcb jne 4911cf` →
  `4911cf mov eax,esi` (B). The distance is `00434080(DAT_004f9ed4,
  target)` (`490559`), with `DAT_004f9ed4` = the unit's own hex here.
- **Worthiness `00464e50`** (`t1/raw_464e50.txt`, `464e50..464f6d`): 1.2
  (`0x3ff33333_33333333`), replaced by 1.1 (`0x3ff19999_9999999a`) when Range
  > 1 (`464e96 jle`) or class 5 and formation 0 (`464eb9`, `464ec0`);
  `00464f70(unit, target, fromHex, 4, 0)`; `fcom; test ah,0x41; jne` →
  strictly greater passes; `004694d0(target) == 0` fails; `00475180(unit) /
  sum` compared with 4.0 (`4ea230`), strictly greater passes. Confirmed.
- **`00490330` jump table `4903f4`** (`gate-raw-490330*.txt`): `dec eax; cmp
  eax,0xc; ja default`; 1→40, 2→41, 3→42, 4→43, 5 default, 6→44, 7→39, 8→38,
  9→45, 10 → bare `ret` (`4903f3`), 11/12 default, 13→187; codes 0, −1 and
  > 13 take the default. Confirmed; full map in orders.md.
- **`0048a490`** (`win_0048a490.txt`): rows at body `esp+0x20` d+3, `+0x38`
  d+1, `+0x50` d+5, `+0x68` d+2, `+0x80` d+4 (only the store at `48a49b` precedes
  the four pushes at `48a49f..48a4a2`, so its `esp+0x10` is body `esp+0x20`;
  the stores at `48a4b9..48a53b` come after them and are already in body
  offsets); `48a53f`: budget < 0 → −1; mode 0
  probes d+3, d+2, d+4, d+1, d+5, each skipped off-map or on
  `g_ComboAttackerHex`, `004dca30(…,1)` admits → return; else occupancy == 1
  and same side → fallback; recursion `search(unit, fallback, origin, 0,
  budget−1)` in fallback order, first ≠ −1 wins. Confirmed (the recursion
  passes a literal mode 0).
- **`004dca30`** (`win_004dca30.txt`): occupancy 2 → 0 (`4dcaa5`); occupancy
  1 and occupant id (`roster+0`) == mover id → 1 (`4dcae8..4dcaf4`), **before**
  any terrain test; else side must match (`4dcb05`), both UNITTYPE Stack
  (`+0x34`) non-zero and different; then `00415680(col, row, unit, flag, 0)`.
  Confirmed.


### Q9. Live leader casualty and replacement chain (B unless tagged; `t1/laneC/`)

All windows in `re/export/stage15-evidence/t1/laneC/` (`raw_<addr>.txt`, made by `t1/fn.py`,
which disassembles from each address to the start of the next decomp shard). Globals read from
the bytes: `g_UnitDataTable` ptr `7d0fc0` (stride 0xf8), `g_OrgTable` `7d0fc4` (stride 0xe8),
`g_LeaderTable` `7d0d04` (stride 0xa0), `g_UnitTypeTable` `7d0d0c` (stride 0x64),
`g_BranchTable` `7d0cd8` (stride 0x18c = 99 dwords), `g_RankTable` `7d0ce0` (stride 0x2c),
`g_NumUnits` `7d0bd8`, `g_NumOrgs` `7d0bd4`, `g_NumLeaders` `7d0ce8`. Sentinel `0x1869f` = 99999.
Every table below is **bytes-verified** unless tagged.

**Record offsets this chain uses** (leader offsets from the `.LDR` jump table, Q10; resolver
offsets from `loader_ResolveRosterRefs` `00408b70`, decomp-only at T1; the rows marked B
were read from the bytes in plan part C (F3) and the T8/T9 reviews):

| Table | Offset | Meaning | Source |
|---|---|---|---|
| roster | `+0x08` | org index (from `.UDT` f1; LAST org with the id, no break in `408bfc..408c2e`; `+0xc4` from f22 `+0xc0` the same, `408c0d..408c15`. No corpus `.ORG` repeats an id; #218, Stage 56) | 408b70 (B); read at 462e80 (B) |
| roster | `+0x6c` / `+0x70` | leader id (`.UDT` f6) / resolved leader index | 463600 writes `+0x6c` (B); 462b80 reads `+0x70` (B) |
| org | `+0x00` | org id | B |
| org | `+0x58` | resolved UNITTYPE index (`.ORG` f3 — the port's `OrgRecord::parentOrgId` is this unittype id; every BULL1 row holds 1001 etc.) | 408b70 (D) |
| org | `+0x64` / `+0x68` | commander leader id (`.ORG` f5) / resolved index | 463600 writes `+0x64` (B); 4634e0 reads `+0x68` (B) |
| org | `+0x84` | side (`.ORG` f12) | B |
| org | `+0x90` / `+0x98` / `+0xa0` | corps / division / brigade ancestor ids (`.ORG` f15-17) | B |
| org | `+0xb0..+0xbc` / `+0xc0..+0xcc` | 4 pool leader ids (`.ORG` f19) / resolved indices | B |
| org | `+0xd0` | unit index that maps to this org (99999 if none); written on EVERY org whose id matches, so a duplicated org id marks each copy (not ported: the corpus repeats no id) | 408b70 (B, `408c05`/`408c1b`, F3) |
| org | `+0xd4` | level 0 corps … 3 regiment (`.ORG` f20) | B |
| unittype | `+0x44` / `+0x48` | Branch id / resolved BRANCH row index | `004a11e0` writes `+0x48` (B, below) |
| leader | `+0x54` `+0x58` `+0x60` | side / branch id / rank id (`.LDR` f3/f4/f5) | B (407040) |
| leader | `+0x64` | resolved RANK index (position in RANK.TXT) | 408b70 (B, leader pass `408eb2..408ec7`, F3) |
| leader | `+0x78` | live health (`.LDR` f10) | B |
| leader | `+0x80` | "referenced" flag: reset to 0 (`408b8c`), set 1 on every row whose id a unit leader field (`408c9c`), org commander, org f18 slot or org pool (`408d46`/`408d6e`/`408d9a`) carries; no break, so duplicate ids are all marked | 408b70 (B, F3; Stage 15 T8/T9) |
| leader | `+0x84` / `+0x88` | current org id / org index: the org pass gives `+0x84` the id of the LAST naming org (`408d46..408dac`), the leader pass sets `+0x88` to the first org with that id (`408e61..408e78`) | 463600 writes `+0x84` (B); 408b70 (B, F3; Stage 15 T9) |
| leader | `+0x90` / `+0x94` | out-of-action flags (`.LDR` f14/f15; loader clamps to 0/1) | B (407040 tail 407284..) |
| branch row | `+0xcc` / `+0x10c` / `+0x14c` | max / target / min rank **id**, 8 dwords each, index `side*4+level` (side 0 Confederate) | `loader_ReadBranchTable` 004074d0 (B: only these 24 dword stores) |
| branch row | `+0xec` / `+0x12c` / `+0x16c` | the same three arrays as **RANK indices** | `004a11e0` (B, below) |

**Branch/rank index resolver `004a11e0`** (raw `raw_4a1180_branch_rank_resolve.txt`,
`4a11e0..4a131f`, B): for every unittype, `+0x48` = index of the BRANCH row whose id equals
`+0x44`; then for every branch row and every RANK row r, each of the 8 dwords at `+0xcc` /
`+0x14c` / `+0x10c` equal to `rank[r].id` gets `r` stored 0x20 bytes later (`mov [eax+0x20],edx`
at `4a126f`, `4a12ab`, `4a12e4`). So the band arrays at `+0xec` / `+0x16c` hold rank indices
(0 = Admiral … 12 = Lieutenant). An earlier fixed-displacement scan found no writer for these
offsets; this loop writes them through a walking pointer.

#### `00462a60` → `00462b80` casualty roll (raw `raw_462a60.txt` tail, `raw_462b80.txt`)

- `462b46..462b63`: `462b80(unit, severity, rear)` is called only when the 7th argument is 0
  or 99999 (B). This is the tail of `00462a60`, after `00494750`.
- `462b80`: `chance = round(100 * ((S*3.0 + 1500.0) * (1/6000) * severity [+0.05 if rear]
  [*0.5 if class == 4]))`, with `S = 00475180(unit)` (effective strength) and the constants at
  `4ea228/280/288/290/268/298` = 3.0, 1500.0, 1.6667e-4, 0.05, 0.5, 100.0 (`consts_462b80.txt`).
  The rounding is `00475250`.
- **RNG draw 1** `462c29` `rng_RandCrt()%100`. Hit iff `chance > roll` (`462c36 cmp chance,
  roll; jg`), or the debug force flag `DAT_00519e90 != 0` (its only writer is `484a47`).
- **RNG draw 2** `462c49` `rng_RandCrt()%130`, only on a hit: `leader[roster+0x70].+0x78 -=`
  that value, floored at 0 (`462c77 jge`). Health 0 counts a kill: `+1` to a player-relative
  counter (`6026d4` or `6026d8`) and to `7d0f80[side]`. Otherwise it counts a wound
  (`6026dc/6026e0`, `7d0f88[side]`).
- `462ccc`: `462cf0(unit, leaderIdx)` is non-zero ⇒ `462e60(-1, unit)` (`462cd9 push -1`). The
  function returns the hit leader's index, or 99999 if no casualty. `004df000` is `rng_RandCrt`
  (`raw_4df000.txt`, the CRT LCG on `4ffe3c`, the same stream as `00466b80`; rng.md Stream 2).

#### `00462cf0` band check (raw `raw_462cf0.txt`)

On `h = leader+0x78`:
- `1 <= h <= 40` (`462d07 jl` / `462d0c jg`): modal `0x78`; sets `+0x94 = 1` and `+0x90 = 1`;
  returns 1.
- `h == 0`: modal `0x78`; sets `+0x94 = 1`; returns 1.
- `41 <= h <= 60` (`462dda` / `462ddf`): Yes/No modal `0x67`; sets `+0x94 = 1`. On IDYES(6)
  it also sets `+0x90 = 1` and returns 1.
- `h > 60`: returns 0.

The AI auto-answer for `0x67` is 6 (`00477660:23-24`, D), so under AI control the 41..60 band
always replaces.

**#48 (2026-12-19, B).** The calls are `00483e50(msg, audience, buttons, title, body)`; each
band compares the struck unit's side (`roster+0xb4`) with `g_CurrentPlayer` (`[0x5f3164]`,
`462d27`, `462d99`, `462dfa`). Bodies are string-cache slots (`0x5e0ab0 + 4*slot`, loaded by
`0041a570` as `41cb10(id, slot)`: slots `0xd..0x12` ← ids 14..19 at `41a60c..`, slot `0x181` ← 384
at `41bd85`).

| Band | Box | Not the acting side | Acting side | Title |
|---|---|---|---|---|
| 0 | `0x78`, audience 1, buttons 0 | `0x5e0ae4` 14 "The defending general received mortal wound…" | `0x5e0ae8` 15 "The attacking general fell to a lucky shot…" | `0x5e10ac` 382 NOTICE |
| 1..40 | `0x78`, audience 1, buttons 0 | `0x5e0af0` 17 "…gravely wounded…" | `0x5e0aec` 16 "…carried back to the field hospital…" | 382 |
| 41..60 | `0x67`, audience 2 / 3, buttons 4 (Yes/No) | `0x5e0af4` 18 "Sir, our leader is badly wounded…" (audience 2) | `0x5e0af8` 19 "Sir, your wounds are too severe…" (audience 3) | `0x5e10b4` 384 "Leader Replacement Question" |

`00477660`'s jump table (`477828 + 4*(msg - 0x63)`) sends `0x67` to `4776c5` (6, IDYES) and `0x78`
to `4776bc` (1), both without a draw, so the 41..60 answer above is now B. The answer is compared
at `462e3c` (`cmp eax,6`), `+0x94` is written at `462e3f`, and only then does `462e46` branch
(`jne`), so a No still sets it; only `+0x90` and the replacement follow IDYES. Audience 2 shows on computer halves and 3 on human halves (#228 table),
so in a one-human game the box reaches exactly the leader's owner when that owner is human, and
`00477660` answers for a computer owner; hotseat shows every box. The `+0x94` readers are the
interlude's temporary-command and departure passes (`campaign_interlude.cpp`, pins-writeback §6).

The wrappers roll leaders (`00462a60` at `48aee1`/`48b1f1`, `48ba7a`/`48bdd3`, `48c958`/`48cb64`,
`48d574`/`48d78b`, `48e278`, `48ec66`/`48f044`) before their `00498be0` calls (`48b585`, `48c194`,
`48cf1c`, `48db35`, `48e51f`, `48f3f0`) and the clip queue (`00404260` at `48b6e4`, `48c2dd`, `48d07c`,
`48dc8f`, `48e554`, `48f544`), after `00490430`'s shot animation. The leaderkilled clip flag is set
whenever `00462a60` returns a leader, not 99999 (`48af1c`; `48f078` -> `48f084`, read at
`48f0c3..48f0d9`): on any hit, whatever the band or the `0x67` answer. The port's
`AttackResult::{attacker,defender}LeaderHit` carry it (#48); it used to key on the replacement. The
counterfiring gun's per-gun flag (`CounterBatteryShot::attackerLeaderKilled`, the same `48f084` write)
keys on the hit too.

Port (#48): `rollLeaderCasualty` reports each band reached as a `LeaderCasualtyEvent`
(`AttackResult::leaderCasualties`, in volley order) and takes a human owner's answer from
`AttackOptions::leaderReplacementAnswers` (Yes, marked unanswered, when none is left); a computer
owner answers Yes, and so does each owner when both seats are computer. The bytes show audience 2
drawn on a computer half when `00486e00` and `004c0a10` are true (`483edf..483efd`); whether
`00486e00` is true with two computer seats is unverified, so the port follows the #11 precedent.
With a human seat, `BattleScreenInput::commitAttack` resolves the order on a copy of the state,
live map and stream; an unanswered human question holds the order (`PendingLeaderQuestion`, a
`HeldAttack` as the 0x6a / 0x6b questions hold theirs), the
screen plays the shot (or the approach walk, with input held), after a counter-battery Yes the
gun's answer (`490e57..4911c7` run before the wrapper call), a melee or short-range order's Attack
voice (`audio_PlayUnitSfx(A, 3)` precedes CR 2 in `0048aba0` / `0048c510` / `0048dee0`; played once,
not again with the result), the volley's earlier `0x78` notices (each with `00483e50`'s 30 s
auto-Enter, `4840c7..4840eb`) and then the Yes/No box (title not
rendered, the Charge precedent), and each answer resolves again from the untouched state and
stream. A computer order waits like the `0x6a` question (#11). The `0x78` notices now come before
the retreat notices; 41..60 has no notice. Both seats computer: no copy is made. A headless
sweep with the copy forced on for every attack matched main (`re/export/leader48-evidence/`).

#### `00462e60(orgArg, unit)` select and replace (raw `raw_462e60.txt`, `462e60..462f87`)

- Entry `462e67..462e86`: if `0 <= unit < g_NumUnits`, then `org = roster[unit]+0x08` and the
  first argument is ignored. Otherwise `org = orgArg`. **The `-1` from 462b80 is a placeholder
  org argument**, overwritten from the unit.
- Tier order, first non-99999 wins:

  | Tier | Call | Then |
  |---|---|---|
  | 1 | `4636b0(org)` | `4637e0(L)`, then `463600(org,unit,L)` |
  | 2 | `4634e0(org)` | `462e60(leader[L]+0x88, -1)` (recursive refill **first**), then `463600(org,unit,L)`. **No `4637e0`.** |
  | 3 | `463390(org)` | `4637e0(L)`, then `463600` |
  | 4 | `4632a0(org)` | `4637e0(L)`, then `463600` |
  | 5 | `4631d0(org)` | `463600` (no pool removal) |
  | 6 | `462f90(org)` (mint) | `463600` if not 99999; the mint never returns 99999 |

- `4637e0(L)` (`raw_4637e0.txt`, B): in the org at `leader[L]+0x88`, every pool slot whose id
  (`+0xb0+4k`) != 99999 and whose index (`+0xc0+4k`) == L gets its **id** set to 99999. The index
  slot is left stale, which is harmless because tier 1 tests the id.

#### Tier predicates

`band(org, ownBranchRow, L)` below means `branch[ownBranchRow].+0xec[i] <= leader[L].+0x64 <=
branch[ownBranchRow].+0x16c[i]`, both bounds inclusive. Here `i = cand.side*4 + cand.level`
taken from the **candidate** org (`463751/463757`), and `ownBranchRow = unittype[org.+0x58].+0x48`
of the **casualty's** org (`46376b`, the second argument).

- **Tier 1 `004636b0`** (`4636b0..463716`): scans the org's 4 pool slots, k = 0..3. It takes slot
  k if id != 99999, `0 <= index < g_NumLeaders`, and `leader.+0x60 < best` (`463704 cmp best,rank;
  jle skip`, strict). The result is the lowest rank **id** (most senior), first slot on a tie.
  **No health, flag or band test.** A dead or wounded pool leader is eligible.
- **Tier 2 `004634e0`** (`4634e0..4635f8`):
  - Returns 99999 if `org.level == 3` (`463520`).
  - Otherwise it scans every org c ≠ org (`463559`) in index order with all of:
    - `c.level - org.level == 1` (`463563`).
    - c's parent field equals `org.+0x00`: level 0 tests `c.+0x90`, 1 tests `c.+0x98`, 2 tests
      `c.+0xa0` (`46356e/46357a/463586`).
    - `unittype[c.+0x58].+0x44 == unittype[org.+0x58].+0x44` (same branch id, `4635a1`).
  - On such an org it takes leader `L = c.+0x68` (c's commander) if:
    - `leader[L].+0x88 != org` (`4635ba`).
    - `leader[L].+0x78 >= 99` (`4635c2 cmp 0x63; jl skip`, i.e. `> 98`).
    - `leader[L].+0x60 < best` (`4635cb jge skip`, strict).
  - Lowest rank id wins; the earliest org wins a tie. `c.+0xd0` is not tested.
- **Tier 3 `00463390`** (`463390..4634d7`):
  - Returns 99999 if `org.level == 0` (`4633bb`).
  - Otherwise it scans orgs c in index order (**c == org is not excluded**) with all of:
    - `0 <= c.+0xd0 < g_NumUnits` (`463404/46340c`).
    - `c.level == org.level` (`463418`).
    - The same parent at the level above: level 1 tests `+0x90`, 2 tests `+0x98`, 3 tests
      `+0xa0` (`463434/46344d/463466`).
    - The same branch id (`463485`).
  - Then `L = 463720(c, ownBranchRow)` (`4634a9`). The **first org** with any L != 99999 returns;
    there is no comparison across orgs.
  - `00463720` (`463720..4637d9`) scans c's 4 pool slots: id != 99999, `leader.+0x60 < best`
    (`463789 jle skip`, strict), and `band` (`4637b0 jg skip`, `4637b8 jl skip`). The result is
    the lowest rank id inside the band, earliest slot on a tie. No health test.
- **Tier 4 `004632a0`** (`4632a0..46338e`): as tier 3, without the level-0 refusal and without
  the parent test. It requires `c.+0xd0` valid, `c.level == org.level`,
  `c.+0x84 == org.+0x84` (same side, `463328`) and the same branch id (`463342`). Then
  `463720(c, ownBranchRow)`, first org wins, c == org not excluded.
- **Tier 5 `004631d0`** (`4631d0..463297`): scans leaders in index order and returns the
  **first** with all of:
  - `+0x80 == 0` (`46322b`).
  - `+0x54 == org.+0x84` (side, `463231`).
  - `+0x78 > 0` (`463236 jle skip`, strict).
  - `+0x90 == 0` (`46323c`).
  - `+0x58 == unittype[org.+0x58].+0x44` (branch, `463242`).
  - `+0x60 < 99999` (`463247`).
  - `branch[unittype[org.+0x58].+0x48].+0xec[i] <= +0x64 <= ...+0x16c[i]`, with `i = org.side*4
    + org.level` of the casualty's own org (`46326c jg skip`, `463274 jge take`).

  There is no rank ordering.
- **Tier 6 mint `00462f90`** (`raw_462f90.txt`): the mint builds a 0x28-dword stack record R at
  `esp+0x14` and stores:

  | Address | Store |
  |---|---|
  | `462fd7` | `R+0x54` = `org.+0x84` (side) |
  | `462fdb` | `R+0x58` = `unittype[org.+0x58].+0x44` (branch id) |
  | `462ff3/462ffd` | `R+0x60` = `branch[row].+0x14c[side*4+level]` (the **min** rank id for that side and echelon) |
  | `463038..463048` | `R+0x68`, `+0x6c`, `+0x70` = 0x32 (50) |
  | `46304f..46305b` | `R+0x74`, `+0x78` = 0x63 (99) |
  | `463064`, `46306b`, `46307d` | `R+0x8c`, `+0x90`, `+0x94` = 0 |
  | `463072` | `R+0x98` = 1 |
  | `463084..463098` | **RNG draw 3**: `R+0x7c` = `rng_RandCrt() % 20` (portrait id) |
  | — | `R+0x2c` = branch name (`row+4`) |
  | — | `R+4` = per-level branch suffix (`row + 0x2c + level*0x28`) + `" Leader #%d"` (format `4f495c`), retried with ebp = 0,1,… until `0041d5a0` reports the name unique (asserts at 99999) |
  | — | `R+0` from `0041de30` (per-side id counter) |

  Then `rep movsd` 0x28 dwords to `g_LeaderTable[g_NumLeaders]`, `++g_NumLeaders` (`4631a6`),
  `00408b70` (re-resolve), and the function returns the old count (`4631b5`). Neither `0041d5a0`
  nor `0041de30` draws RNG (`../../win_0041d5a0.txt`: only `call 475020`). The mint leaves
  `+0x5c/+0x64/+0x80/+0x84/+0x88/+0x9c` unwritten. `00408b70` (D) resets or re-derives every one
  of them (`+0x80 = 0`, `+0x88 = 99999` at entry, rank and branch indices, `+0x9c`).
- **Apply `00463600(org, unit, L)`** (`463600..4636aa`):
  - `org.+0x64 = leader[L].+0x00` (`463630`).
  - `leader[L].+0x84 = org.+0x00` (`463643`).
  - If `0 <= unit < g_NumUnits`: `roster[unit].+0x6c = leader[L].+0x00` (`46366f`).
  - Then `00408b70(...)` (`4636a1`).
  - Nothing is written to the outgoing leader. Its `+0x80` falls back to 0 on re-resolve unless
    something else still names it.

**Tier-2 refill semantics (B for the call order, inference for the consequence).** The refill
runs before the parent apply, with `unit = -1`. It therefore rewrites only the subordinate org's
commander `+0x64`. The subordinate org's own units keep `roster+0x6c` = the promoted leader. So
after a tier-2 promotion the promoted leader commands the casualty's org **and** still leads the
subordinate's units. The refill runs the full six-tier chain (it can itself promote with tier 2,
recursing down to level 3, and it can mint).

**RNG order (B):**
1. Draw 1, the casualty roll (`462c29`).
2. Draw 2, the wound amount (`462c49`), only on a hit.
3. No draws in `462cf0` or tiers 1-5.
4. One draw per mint (`463084`), only when tiers 1-5 fail for that org.

A tier-2 refill that ends in a mint draws during the recursion, before the outer apply. A chain
therefore draws 1, 2, or 2 + (number of mints along the refill path). Everything is on the
`rng_RandCrt` stream.

**Port mapping (Stage 15 close-out; the T1-time mapping at `70271e8` — `selectAndReplaceLeader`
in the `00424370` shape with Tier A/B/C, the per-unit `leaderPoolIdx` copy, the computed
`assigned` flag, a side derived from referencing units and no BRANCH/RANK — is superseded).**
- `rollLeaderCasualty` (`rules/leader_replacement.cpp`) ports 462b80: the formula, draw 1
  `roll(0, 99)` with the strict `roll < chance`, draw 2 `roll(0, 129)`, the floor at 0 and the
  kill/wound split. Missing: the debug force flag and the player-relative counters.
- `leaderHealthBand` ports 462cf0's three bands; the replacement sets `+0x90` for health 1..60.
  (#48 since asks a human owner `0x67` at 41..60, and Stage 40 models `+0x94`; Q9's #48 paragraph.)
- `selectAndReplaceLeader` → `replaceOrgLeader` ports 00462e60: tiers 1-5 and the mint in order,
  the tier-2 refill (with the port’s active vacancy check, deviation 43), `00463600`'s apply
  (installs the last row of the chosen id), `004637e0`'s pool clear and the mint
  (`00462f90`: 50/50/50, health 99, the BRANCH minimum rank for the org's side and level, id from
  `0041de30`, one portrait draw discarded).
- Data: `ScenarioSet` loads `BRANCH.TXT`/`RANK.TXT` (`gamedata/branch_rank.{h,cpp}`);
  `BattleState::orgs` (`OrgState`) holds the org table with its mutable commander and pool;
  `LeaderState` holds `.LDR` f0 id, f3 side, f4 branch, f5 rank (and index), f10 health and f14
  `+0x90`. `+0x80` and `+0x88` are derived on demand by leader id (`referencedLeaders`,
  `leaderOrgIdx`); org `+0xd0` is the load-time fact with removed units dropped (`orgHasUnit`).

### Q10. Leader live health (B; `t1/laneC/ldr_*`)

- **`.LDR` reader `00407040` jump table** at `407340`, 17 entries, index = field − 1. Field 0, the
  id, is stored before the loop at `407105` (`[ebx-0x90]`). Fields > 17 hit `ja 407278` and are
  skipped, so field 18 is never stored. Decoded by `ldr_jumptable.py` → `ldr_jumptable.txt`
  (B):
  - f1 → strcpy `+0x04`; f2 → strcpy `+0x2c`.
  - f3 → `+0x54`, f4 → `+0x58`, f5 → `+0x60`.
  - f6 → `+0x68`, f7 → `+0x6c`, f8 → `+0x70`.
  - **f9 → `+0x74`, f10 → `+0x78`**, f11 → `+0x7c`.
  - f12 → `+0x84`, f13 → `+0x8c`, f14 → `+0x90`, f15 → `+0x94`, f16 → `+0x98`, f17 → `+0x9c`.

  This upgrades the f6/7/8 → `+0x68/+0x6c/+0x70` mapping from D to **B**.
- **Live health is `+0x78` = `.LDR` field 10** (B):
  - 462b80 subtracts from it.
  - 462cf0 bands it.
  - Tier 2 requires it `>= 99`; tier 5 requires it `> 0`.
  - The mint writes 99 to both `+0x74` (f9) and `+0x78` (f10).
- **Corpus** (`ldr_survey.py` → `ldr_survey_output.txt`; 215 files, 413,027 rows):
  - Field 10 is 99 in 412,890 rows, 80 in 84, 59 in 19, 70 in 7, plus 24 other values in 27 rows
    (0×3, 5…93), all in `SAVEGAME/TUTOR2.LDR`. **No row holds 100.**
  - Field 9 is 99/80/59/70 only.
  - Fields 9 and 10 differ only in `SAVEGAME/TUTOR2.LDR` (28 rows, `ldr_f9_ne_f10.txt`), the
    saved mid-battle state. Field 10 moves in play and field 9 does not, which fits field 10
    being live health.
  - BULL1.LDR: field 10 = 99 in all 193 rows.
  - 109 rows in 104 files start wounded (80/70/59 in both fields): 108 in
    `SCENARIO` (five STONES files have 2 rows each) plus 1 in
    `SAVEGAME/TUTOR1.LDR`.
  - Fields 14/15 (`+0x90/+0x94`) are 1 only in TUTOR2 (16/19 rows).
- **Port (Stage 15 T8c):** `buildBattleState` copies `.LDR` field 10 into `LeaderState::health`
  (the default 99 serves hand-built fixtures only); no leader starts at 100. A pre-Stage-15 save
  (version 1, no org table) is re-based on load: `max(0, f10 - (100 - saved))`
  (`docs/formats/sav.md`).

### Decision-affecting findings (Stage 15 T1)

Each item contradicts or sharpens the spec
(`docs/superpowers/specs/2026-11-18-cwg2-stage15-ladder-retreat-leaders-design.md`);
the proposed amendment is one line. The spec itself is not edited here.

**Lane A — ladders**

1. Melee ladder has nine rungs, not six (Q1): Charge affordability `00464a70`
   (5/7) sits between worthiness and supply, `00491760` gives code 1 like the
   path rung, and the mode-1 probe gives −1 last. *Amend:* "Melee ladder
   `00491260`: 0xd night → 1 no path → 1 `00491760` → 2 `004651c0` → 2
   `00464e50` → 5/7 `00464a70` (Charge armed only) → 3 supply ≤ 0 → 6 supply −
   charge ≤ 0 → −1 mode-1 probe (only when the strict-stacking path failed)."
2. Codes 4, 8 and 9 are unreachable in the live engine (Q1). *Amend:* "Codes
   4/8/9 have no producer; their `00490330` arms are mapped for completeness
   only and need no rung."
3. The mode ≠ 0 probe is a **confirm rung** of the melee ladder (Q4): code −1
   raises WARNING modal `0x65` (string 10, Yes/No); Yes proceeds, No plays
   No_sir; the AI auto-answers No. *Amend Lane B item 5 / Boundaries:* "Port
   the mode-1 probe as the melee ladder's last rung with the `0x65` confirm
   (AI: refuse silently), or record it as an explicit deferral — owner
   decision."
4. `004651c0` is a difficulty-keyed stat gate (Q3). *Amend:* "`004651c0`:
   Beginner stat7/8/9 > 24; Intermediate also `160 − stat7 − stat8 − stat9 <
   u8`; Advanced stat7/8/9 > `((4·u7 + stat10 + stat11)/6 − 70)·(−1/3) + 24`
   and `170 − … < u8`; other difficulty values refuse." The ladder therefore
   needs the difficulty as an input as well as the night flag.
5. Ranged 0xc does not short-circuit (Q13): `490623` lets 0 and 0xc into the
   indirect `0x77` block. Already ported (Stage 14), but the "first failure
   wins" table needs the note. *Amend:* "Ranged rung 7 (0xc) is returned only
   after the indirect-weapon block, which can clear it."
6. The melee tail raises notices on success (rear-attack strings 20/21/48 and
   the no-ammunition strings 26/49) and the Specialist picker `0x68` on any
   code (Q1). *Amend:* "Out of scope for Stage 15: the ladder's success-path
   notices and the `0x68` picker timing (Wave 6 Arm B divergence stands)."

**Lane B — retreat search and rout**

7. `d` for a non-adjacent away hex (Q5): the direction of the first
   `004337d0` line entry, in builder order and including skipped entries,
   that is an origin neighbour. *Amend item 2:* "For a non-adjacent attacker,
   `d` = first `buildLosLine(origin, attackerHex)` entry that is a
   `004747e0` neighbour of the origin; usually main entry 1, the straight N/S
   spine entry on `dc == da` vertex lines." The line-derived `d` is always
   one of the minimal-distance neighbours that `retreat_sim.py` section 2
   enumerates, but about 82 % of non-adjacent pairs have a tie there, so any
   non-adjacent-attacker test literal must take `d` from the line rule, not
   from a distance tie-break.
8. The attacker never goes through `00498be0` (Q6, Q8). `00498990` keeps the
   attacker on its own hex when it admits, else a neighbour of its hex that is
   adjacent to the defender, else a mode-0 search used unchecked; it has no
   own-hex trap and never destroys. A routed or retreating **ranged** attacker
   alone in its hex is not moved by the relocation step (what `00497760`
   then does to a routed one is unpinned, item 20). *Amend item 3:* "Attacker side:
   formation 0 on attacker rout at the five pinned sites and `+0xac` 2 at
   four of them (`48cd95` stores the indexed slot, item 9), then
   `00498990` (own hex → attacker-hex neighbour adjacent to the defender →
   mode-0 search); the port's search-and-destroy of the ranged attacker
   (`combat.cpp:2634-2657`) is replaced."
9. Melee attacker rout/retreat is unported (Q6), and `0048c510` exchange 1
   stores `[0x519e48 + 4*g_ComboDefenderCount]` rather than 2 into the
   attacker's `+0xac` (`48cd74`, an original quirk): the port never collapses,
   routs or relocates the melee attacker and shows no string 29 / supply −2.
   *Amend:* "Melee attacker outcome 1/2: port `00498990` (lift, return to own
   hex under Flee admission, rout state) — in Stage 15 or a filed follow-up,
   owner decision."
10. Rout collapse precedes the search on both branches (Q6), and `00498be0`
    retreats use origin = defender hex, away = attacker hex, with the trap rule
    `result == own hex || (result == defender hex && mode == 0)` (Q8).
    Confirms the spec; no amendment.
11. `LAB_0048f3ea` is the **artillery withdrawal** (`DAT_004f9ee0`, modal
    `0x6a`, string 47), outside the #11 duel block in address terms but the
    same unported feature family (Q7). *Amend item 4:* "`LAB_0048f3ea` =
    defender artillery withdrawal; stays out with #11, and #11 gains the
    withdrawal pin (modal `0x6a`, ×0.25, `00498be0` move)."

20. **`00497760` (the routed unit's flee move or surrender) follows every
    rout except a trapped defender's** (slot outcome 5 at `498e3b` skips the
    guard) — after `00498be0` for a defender, inside `00498990` for an
    attacker, and from `00497f60` (`497fb9`) at half start — and is unported and unpinned (Q6, D only). A routed unit's
    final hex is therefore not decided by the retreat search alone. *Amend
    Lane B / Boundaries:* "`00497760` is out of Stage 15 scope and gets a
    follow-up issue; the T5 rout tests assert the search destination only,
    not a routed unit's final hex" (or pin it in T1 follow-up, owner
    decision).
21. Exchange 2 of the melee wrappers has its own defender and attacker rout
    sites (`48c121`, `48dabc`, `48bfcd`, `48d986`) and the port has no
    exchange-2 morale pass. *Amend:* "Collapse is ported at the exchange-1
    sites the port has; the exchange-2 morale/retreat pass stays a
    documented gap (follow-up issue)."
22. Rung 3 for Range 1 (Q2): the original's `00491760` checks only the
    target's Attack cost; the port deliberately checks the full budget
    (Stage 13 ruling). *Amend Lane A item 3:* "The melee ladder's rung 3 keeps
    the Stage 13 full-budget rule for Range 1 (recorded deviation)."

**Lane C — leaders** (details in Q9/Q10)

12. Tier 1 picks the lowest rank id (`.LDR` f5) with no health or assigned
    test. *Amend:* "Tier 1 `004636b0`: lowest rank id among the org's 4 pool
    slots (id ≠ 99999), earliest slot on a tie, no health/assigned test."
13. Tier 2 requires health ≥ 99 (same as the spec's > 98), excludes a
    leader already in this org, takes the lowest rank id over all directly
    subordinate same-branch orgs, and refills **before** applying with
    `unit = −1`. *Amend:* "Tier 2: refill `462e60(leader.org, −1)` (full
    chain) before the apply; the refill changes only the subordinate org's
    commander."
14. Tiers 3/4 return the first org in index order with any in-band pool
    leader; tier 3 refuses level 0 and tests the parent at the level above;
    tier 4 tests side instead; both need the org to have a unit. *Amend:*
    "Tiers 3/4 as pinned in combat.md Q9; both need BRANCH.TXT rank bands and
    RANK.TXT indices."
15. Tier 5 takes the first leader by index with unreferenced flag 0, `.LDR`
    f14 (`+0x90`) 0, `.LDR` f3 side, health > 0, branch match and rank in band.
    *Amend:* "Tier 5 `004631d0` as pinned; needs `.LDR` f3/f14 and the
    referenced flag."
16. The mint's rank is the BRANCH **min** rank id for the org's side and
    level, and the spec's 50/50/50, 99/99 and one `% 20` draw are confirmed.
    *Amend:* "Mint rank id = BRANCH min rank for (side, level); one draw per
    mint, and a tier-2 refill can add mints inside the recursion."
17. Data the port lacks: BRANCH.TXT, RANK.TXT, a mutable per-org table
    (commander, shared pool, leader → org), `.LDR` f3 side and f14 flag, and
    the `+0x80` referenced flag. *Amend design item 2:* "T6 loads BRANCH/RANK,
    adds per-org mutable state to `BattleState` (save note, S9-2) and loads
    `.LDR` f3/f14; tiers whose data is still missing get a follow-up issue."
18. Leader health (Q10): live health is `.LDR` field 10 (`+0x78`); the corpus
    has no 100 and 137 rows that are not 99. *Amend design item 4:*
    "Initialise `LeaderState::health` from `.LDR` field 10 (`battle_state.cpp:176`),
    not from a constant."
19. The band check `00462cf0` sets `+0x90/+0x94`, which tier 5 reads, and
    asks the human Yes/No for health 41..60 (modal `0x67`; AI answers Yes).
    *Amend:* "Model `+0x90` as set by `00462cf0` and loaded from `.LDR` f14;
    the 41..60 human question stays the AI answer (replace) unless the owner
    wants the modal."

## Stage 15 close-out (T10) — what is ported, where, and what is not (2026-11-20)

Branch `stage15` from `51635ef`. Raw-byte facts are in "Stage 15 T1 pins" above (Q1-Q13) and in
plan part C's F1-F6 (`docs/superpowers/plans/2026-11-18-stage15-part-c-leaders-and-closeout.md`);
per-task evidence under `re/export/stage15-evidence/t2` … `t9` (local, gitignored).

**Lane A — attack ladders (#41, #39).**
- `rules/combat_eligibility.{h,cpp}` (split out of `combat.cpp`, `4745e85`): `attackEligibilityFrom`
  dispatches on weapon Range ≥ 2 (`00416c10`) to the ranged ladder `00490430` (0xd night, 10
  limbered, 1 Attack MP, 0xb reach, 3 supply, 2 worthiness, 0xc Line of Fire for direct weapons)
  or the melee ladder `00491260` (0xd, 1 reach, 1 `00491760` reform + MP, 2 `004651c0`, 2
  `00464e50`, 7/5 `00464a70` when a Charge is armed, 3 supply, 6 supply − Charge). Rung 9 (code
  −1, the `0048a490` mode-1 flank probe and its `0x65` WARNING) is `planAttack`'s
  (`rules/attack_plan.cpp`). One options struct `AttackEligibilityOptions` (S14-2).
- `00464e50` worthiness with the strength fallback (`attackWorthy`), on every ranged
  target and on the melee ladder (T4, T5). `004651c0` reads the difficulty byte and the leader
  block; `leaderInfluenceValue` clamps every slot to [1, 99] (`44b197..44b209`, `2247fb5`).
- Refusal codes (`AttackRefusal`, `rules/movement.h`) and one feedback table
  (`attackRefusalFeedback`, `rules/presentation.h`) mirroring `00490330`; AI refusals present
  nothing (Q12).

**Lane B — retreat search and relocation (#38).** `rules/retreat.cpp`: `admitsOnOriginalMap`
(`004dca30` flag 1 with `00475620`), `findRetreatHex` (`0048a490` mode 0 with `00434230`'s d, an
exact per-call memo), the rout collapse before the search at the four wired defender sites, the
trapped branch (outcome 5, `498e1f`), the found branch's effects (audit fix `c72f40c`: supply −2
floored at 0; the `004671a0` stat8 then `00467340` stat7 rolls on the left hex's Defend columns,
N = round((|v|, plus the `00466610` time-of-day boost when v ≠ 0) × 0.5) draws through the ported `00466b80`,
floor 1, audit fix `3a9056e`; the `00467860` stat9 refresh, which now reads the rolled stats;
`0044d710`'s dug-in clear and formation 0 for classes 2/4/7/8; all before the move. Only the
difficulty-2 +15 term of `00466b80` is a bound, S15-B16), and `relocateBrokenAttacker` / `chooseAttackerRelocation` (`00498990`, the
`0048e740` attacker only). A unit trapped during an attack stays on the leader chain until the
attack ends (`BattleState::removalsPendingThisAttack`, `f445a66`), as the wrappers delete it only
at their tail. Details: `orders.md` "Stage 15 close-out (T10)".

**Lane C — leader replacement (#27).** `gamedata/branch_rank.{h,cpp}` (BRANCH/RANK loaders,
`00407390`/`004074d0`); `BattleState::orgs` and the `LeaderState` chain fields (T8);
`rules/leader_replacement.{h,cpp}`: `rollLeaderCasualty` (`00462b80` + `00462cf0`),
`selectAndReplaceLeader` (`00462e60`: tier 1 `004636b0`, tier 2 `004634e0` with the refill, tier
3 `00463390`, tier 4 `004632a0`, tier 5 `004631d0`, mint `00462f90`; apply `00463600`, pool
clear `004637e0`). Leader health starts at `.LDR` f10 and side at f3 (T8c).

**Findings the tasks made after T1 (they supersede the plan text).**
- Part B drafting decision 9 is superseded by the bytes: `00498990` and `00497550` never write
  `+0xa4..+0xa9`; only the unported `00497760` clears facing history (`497d71`). The port clears
  it only for a routed attacker.
- Part B drafting decision 16 is superseded: `0048e740` charges the attacker's flat −1 at
  `48ed75..48ed95`, before the defender loop (`0048dee0` at `48e37e..48e385`). The port charges
  it after the attacker's morale check and before the relocation (`supplyCost` is 1 for every
  resolved attack); the morale checks still read pre-cost supply (WATCH S15-B14).

  > **Sharpened by Stage 16 T1 pins (2026-11-20), Q11:** "before the defender loop" means before
  > the morale loop; the decrement follows the forward-fire loop (`48ea4a..48ecfe`), which reads
  > the pre-cost supply, so the faithful order is forward fire → −1 → morale.

- Leader id joins are LAST-match: `00408b70`'s org pass and unit join have no break, and `.LDR`
  id 21012 appears twice in 18 shipped files (CHAMP1 org 98 pool slot 1 → row 1039, not 340).
  One `Roster` id→row map, last-wins, serves every join. Every row with a referenced id is
  marked referenced.
- `LeaderState::id` (`.LDR` f0) exists so `+0x80` and `+0x88` can be derived by id. A mint's id
  comes from `0041de30` (per-side counters `004ed154`/`004ed158`, static 40000/80000, raised to
  the side's largest id at load by `004d9920`, incremented before use at `41de3e`/`41de54`). The
  original's counter lives for the whole process; the port recomputes it from the saved rows,
  which equals it for a fresh process.
- `00463600` installs the last row holding the chosen id (`463630`/`46366f` write the id, the
  re-resolve `4636a1` picks the last row); `004637e0` clears the slot in the leader's last naming
  org (`4637f1`).
- The tier-2 refill recursion (`462ec8..462edd`) has no bound in the original. The port counts
  refills and throws `std::logic_error` past `orgs.size()`: a PORT guard, reachable only from a
  corrupt or hand-edited save (WATCH S15-D18).
- A unit with outcome 5 is deleted from the original's roster by `0046c670` (every wrapper tests
  `+0xac == 5`, e.g. `48b7da`/`48b7e4`) and `00408b70` re-runs, so org `+0xd0` and leader `+0x80`
  change in play. The port drops such units from `orgHasUnit` and `referencedLeaders`
  (`45be2e7`); other `0046c670` callers are unmapped (WATCH S15-D19).
- Save format version 2 (`7ac8a4c`): no per-unit `leaderpoolidx=` or per-leader `assigned=`. A
  version-1 file is seeded from the scenario only when it has no org table (pre-Stage-15); its
  leader health is re-based `max(0, f10 − (100 − saved))`, which converts the value but cannot
  undo a decision the old port took on the 100 scale; such a file holding a Stage 11 minted
  leader is rejected. A version-1 file with an org table (the interim format) loads unseeded.
  `docs/formats/sav.md` has the rules.

**Owner-facing changes to earlier behaviour or rulings.**
- The Stage 11 AI Charge fall-through is gone (part A decision 8 / C3): a refused or
  auto-declined AI Charge refuses the attack instead of becoming an ordinary attack. No grind
  moved (no AI Charge was refused in any of the seven grinds, T5 evidence).
- The Stage 14 ruling "`00464e50` applies to indirect empty-hex targets only" is superseded
  (part A C2): it applies to every ranged target (`indirect_fire_test.cpp` worthiness case
  flipped in T4).

**Standing deviations and bounds (ledger rows in `docs/superpowers/QUALITY-LEDGER.md`).**
- Range 0 and 1 melee keep the Stage 13 complete move + Form + Attack budget (Q2; orders.md
  "Stage 13 T4").
- The `0x67` question (health 41..60) is asked of a human owner since #48 (S15-C2 paid).
  `+0x94` (`.LDR` f15) is modelled since Stage 40 (`LeaderState::woundedThisBattle`; S15-C3 paid).
- Units dropped at load (off-board) do not count as referencing a leader (S15-C1).
- BRANCH row and band rank indices resolve first-match where `004a11e0` takes the last match
  with no default (S15-C6; ids are unique as shipped).
- The flank rung's approach and bounds (S15-A1), `canAttackHex` as a terrain-free subset
  (S15-A2), rung 8 before the `0x70` confirm (S15-A3).
- Retreat bounds S15-B1..B5, S15-B14, S15-B16 (the difficulty-2 +15 term of the found-branch
  rolls, and their draw position inside the defender loop) and S15-B17 (the on-map
  test on fallback roots is a port addition); see `orders.md` close-out.
- The trapped notice is shown for the primary defender only (S15-D31). (S15-D27, the armed Charge
  flag cleared by every attack order, is fixed by Stage 47, #153: see Q1's rung table.)
- Spec Lane C design item 2 asked for tier functions named for their addresses; the T9 quality
  review dropped the address suffixes on purpose (the addresses stay in the comments).
- `canAttackHex` and `checkAttackMpCost` were deleted in the audit round (`761e799`; S15-A2).
- Not ported (port bound at `leaderInfluenceValue`): the u6/u7/u8 health rescale
  (`0044b8b0`/`0044b8f0`), the attached-org commander override (`.UDT` f22) and the
  neighbouring-echelon blend in `0044aed0`. **SUPERSEDED (Stage 16 T2d):** the attached-org
  override is ported (see "Stage 16 T2d" below); the rescale and the blends stay port bounds.

**Unported (new-issue drafts at the close-out).** The Stage 11 second-exchange gate, which the
whole-stage spec audit found inverted (`0048aba0` `48b68a..48b6de`: exchange 2 runs only in Charge
mode with no capture; the port runs it for every melee except a stand-fast Charge); `00497760`
(post-rout flee or surrender), the Advanced-difficulty +15 term of `00466b80` (needs `0044acf0`), the
melee attacker rout sites including the `48cd95` quirk, the exchange-2 morale pass, the
mid-attack leader questions (`00462cf0` modals `0x78`/`0x67`), the defender's artillery
withdrawal `LAB_0048f3ea` (#11), `0048dee0`'s unconditional `00498990(0)` (`48e54c`), the rout
stores stat7 ← 1 (`48f195`, `48f2be`), the attacker check against the last Range > 1 defender
(`48f22c..48f275`), movement onto hexes `00475620` rejects, the leader-rating rescale and
attached-org override, and the other `0046c670` callers.

**History corrected in place at this close-out:** the Combat.c `00424370` replacement text and the
Pass-4 Tier A/B/C port description; the `attackerTrappedDestroyed` mention; the attacker
"search-or-destroy" port fix; the Stage 14 `00464e50` empty-hex-only statements; the Q6 port
mapping table; the Q9 record table's `00408b70` tags (now B); the Q9 port mapping and data table;
the Q10 port verdict ("health 100").

## Stage 16 T1 pins — melee and ranged wrapper resolution (2026-11-20)

Notes-only. Binary `gamefiles/WIN95/Cwg2.exe` (sha256 `fefd2c9a…d993b161`, image base
0x400000), capstone 5 from system `python3`. Evidence (gitignored) under
`re/export/stage16-evidence/t1/`: lane **A** (melee wrappers `0048aba0`/`0048c510`, `A/INDEX.md`),
lane **B** (ranged wrappers `0048dee0`/`0048e740`, helpers `00498990`, `004974c0`, `004dca30`,
`B/INDEX.md`), and two independent, unanchored re-derivations, **V-melee** and **V-ranged**
(`V-melee/INDEX.md`, `V-ranged/INDEX.md`), each ending with its disagreements with the lane.
This section is the reconciled account; the lane files hold the raw windows and scripts.

Tags: **2D** = two derivations agree (a lane and its verifier, each from its own bytes);
**1D** = one derivation (named); **ADJ** = the lanes disagreed and the bytes were re-disassembled
for this section (`re/export/stage15-evidence/disasm.py`); **MODEL** = the port's own pinned
routines run over the shipped corpus; **U** = not established. Port lines are at `05f5f1e`.

Conventions. Roster `[0x7d0fc0] + unit*0xf8`; offsets as in "Stage 15 T1 pins" (`+0x74` stat7,
`+0x78` stat8, `+0x7c` stat9, `+0x8c` hex, `+0x90/+0x94` col/row, `+0x9c` supply, `+0xa4..+0xa9`
attacked-from bytes, `+0xac` outcome code, `+0xb0` formation, `+0xbc` men, `+0xd0` dug in).
UNITTYPE `[0x7d0d0c] + type*100`, class at `+0x2c` (1 Infantry, 2 Engineer, 3 Specialist, 4 HQ,
5 Cavalry, 6 Scouts, 7 Artillery, 8 Horse Artillery, 9 Heavy Artillery, 10 Mortar, 11/12
naval/fixed). WEAPON `[0x7d0fc8] + weapon*0xdc`, Range at `+0x8c`. **Map cell** =
`0x636340 + (100*col + row)*0xa8`: `+0x0c` u2, `+0x38` elevation, `+0x40/+0x44` two dwords
read by the capture's history test (meaning not pinned), `+0x50/+0x54` occupant roster
indices, `+0x58/+0x5c` occupant ids, `+0x60` occupant count, `+0x94` terrModIdx. (Lane A and
V-melee wrote the same cells from base `0x636380`/`0x636390`, i.e. 0x40/0x50 lower offsets.)
`hist(u, v, k)` = `00467c80(u, v, 0, k)` (the event/history credit). "AO" = the attacker's slot
outcome `[0x519e48]`; "DO[i]" = defender `i`'s slot outcome `[0x519e40+4i]`; "L" = the wrappers'
exchange-state local (`0048aba0` `[esp+0x18]` canon 0x18; `0048c510` canon 0x1c).

### Q1. Slot arrays and setup `00495ea0` (2D: A, V-melee, B, V-ranged)

Both melee wrappers reach setup through `00492130(1, 1, …)` (`48ad05` / `48c64f`; jump table
`0x492b30[0]` → `492169` → `call 495ea0` with arg 1); `0048dee0` and `0048e740` through
`push 1` (`48e841` in `0048e740`). Four parallel arrays, stride 4, array stride 0x10; index 0/1 =
defenders, 2 = attacker A0, 3 = second attacker A1:

| Base | idx 0 / 1 (defenders) | idx 2 (A0) | idx 3 (A1) | Seeded by setup |
|---|---|---|---|---|
| `0x519e30` unit ids | `519e30` / `519e34` | `519e38` | `519e3c` | target-hex occupants (`495fc0`); A0 = `[0x6027a8]` (`496005`); A1 the attacker hex's other unit (`496086`) |
| `0x519e40` slot outcome | `519e40` / `519e44` | **`519e48`** (AO) | `519e4c` | **each unit's roster `+0xac`** (`495fde`, `49602a`, `4960a2`) |
| `0x519e50` men-lost accumulator | `519e50` / `519e54` | `519e58` | `519e5c` | 0 (`495fd2`, `49600d`, `49608e`); `00462a60` adds the men removed through its last argument (`462abf mov eax,[esp+0x38]; 462ac3 add [eax],edi`) |
| `0x519e60` firepower | `519e60` / `519e64` | `519e68` | `519e6c` | 0 (`495fea`, `49603f`) |
| `0x519e80` "out" flag | `519e80` / `519e84` | `519e88` | `519e8c` | 0 (`495fe4`) |

Scalars: `0x519e70` defender hex (= `param_3`, `495f02`), `0x519e74` attacker hex (A0 `+0x8c`,
`495f38`), `0x519e78` defender count (target cell `+0x60`, `495f0f`), `0x519e7c` attacker count (1,
or 2 in the A1 branch, `496035`/`496074`).

- **A1** exists only when `[0x4f9ee4] != 0` (`49601e`) and the attacker's hex holds two units
  (`49601e..4960b8`). Otherwise `0x519e3c/0x519e4c` are never written by setup: `.data` raw size
  ends at `0x501400`, so the cell is zero-fill at load and afterwards keeps its last value.
- **Defender slot**: UNITTYPE `+0x34` ≠ 2 → slot 0; == 2 with two occupants → slot 1
  (`495f9d..495fc0`). Two units both ≠ 2 would both land in slot 0 (seen in passing).
- **Specialist collapse** (ADJ, item 2 of "Disagreements"): `4960cb cmp [type+0x2c],3; jne 496110`
  — class 3 = **Specialist**, not artillery. With two defenders and `[0x4f9ee8] == 0`
  (`4960db`) slot 1 is copied over slot 0 (`4960e4..4960f4`); the count is set to 1 in both
  branches (`4960fa`, `496106`).
- **Seed**: AO = A0's `+0xac` at attack start (`496024 mov eax,[att+0xac]; 49602a mov
  [0x519e48],eax`), DO[i] = each defender's `+0xac`, A1's slot = its `+0xac`.
- `[0x4ee808]` (Charge) after setup: setup saves, zeroes and restores it, then (arg ≠ 0) sets
  `[0x4ee808] = [0x4f4924]` (`4963b1..4963be`); the wrapper wrote `(param_4 == 3)` to both cells
  first (`48ac39`/`48ac3e`; `48c5a0..48c5b5`). No writer of either is reachable before the gates
  (A static closure, V-melee writer sweep), so **Charge at every gate = `param_4 == 3`**.
- `[0x4ee810]` (attack-wide rear flag): setup zeroes it (`49630b`); only `0048c510` sets it to 1
  (`48c65c`).

**Port today:** `resolveAttack` (`engine/src/rules/combat.cpp:1496`) has no slot arrays and never
reads the attacker's or defenders' `outcomeCode` (`grep outcomeCode rules/combat.cpp` is empty);
`fixupDefenderSet` (`combat.cpp:1480`, called at `:1619`) does the slot ordering and the
Specialist collapse. **Port needs:** per-attack slot outcomes seeded from `outcomeCode` for the
defenders, the attacker and (when it exists) A1; A1 itself only with the counter-battery state
(Q16).

### Q2. Dispatch `00463840` and the order-time notices (2D; notice ids ADJ)

`0048aba0` has one caller, `0044d3c2` in `0044d2b0` (attack command), with
`(attacker, attacker+0x8c, targetHex, type)` for `type ∈ {2, 3}`; type 0 → `0048e740`
(`44d41a`), type 1 → `0048dee0` (`44d44e`). Type 3 is the Charge, whose price the caller paid
before the call (`44d334..44d38a`). `0048c510` has one caller, `48ac97` in `0048aba0`, same four
arguments, taken when `48ac87 call 00463840(def0, attackerHex, targetHex, 1, attacker)` returns
non-zero (`48ac8f test eax,eax; je 48aca7`); `0048aba0` returns right after (`48ac9c..48aca6`).
`def0` is the target cell's first occupant (cell `+0x50`, stored to `0x5f4d60`).

`00463840(def, attHex, tgtHex, mark, attacker)` (`raw-463840.txt` in A and V-melee):

1. `dir = 00434230(tgtHex, attHex)` (`463892`); `opp(dir)` from the local table {3,4,5,0,1,2}
   (`463843..46387f`).
2. `4638b2 cmp byte [def + 0xa4 + opp(dir)], 0; je` → non-zero sets `ebx = 1`.
3. Only when `mark != 0` (`4638f3`) and the attacker's weapon Range ≤ 1 (`4638fb cmp esi,1;
   jg 46398e`): every target-hex occupant gets `byte [occ + 0xa4 + dir] = 1` (`463963`). The test
   in 2 is made **before** this marking.
4. `46398e test ebx,ebx; je 46399c` → **return 1** (rear attack, a pincer from the opposite
   side). Takes precedence.
5. Else **return 2** (`4639e8`) when `def +0xb0 == 0` (`4639b1`, formation 0: march / limbered),
   `def +0xac == 0` (`4639c1`) and class ∈ {1, 2, 7, 8, 9, 10} (`4639ca..4639e6`): the
   **surprise attack**. Cavalry, HQ, Specialists and Scouts never qualify.
6. Else **return 0** (`4639f5`).

**Both 1 and 2 run `0048c510`**; 0 runs `0048aba0`'s own body. `0048c510` also issues CR 3
(`48c6c9`), whose handler `00495a90` is a stub (two log calls, `xor eax,eax; ret`): no question
is asked.

**Notices (ADJ).** The wrappers show none. The two order-time ladders call `00463840(occ, DAT_004f9ed4, target, 0, attacker)`
(`4907e7..490816` pushes; on the ranged path the writer of `DAT_004f9ed4` was not checked)
for each target occupant and stop at the first non-zero result, then call
`00483e50(0x66, 3, 0, title, body)`:

| Ladder | Call | Result 1 | Result 2 |
|---|---|---|---|
| ranged `00490430` (code-0 branch, `490796 test esi,esi; jne 490bc9` not taken; hostile target `4907cc`) | `490817` | `49084c`: title 382 "NOTICE" (`0x5e10ac`), body **20** "The attack is coming from behind…" (`0x5e0afc`) | `49085a`: title 385 "SURPRISE ATTACK !!!" (`0x5e10b8`), body **21** "We have caught 'em with their britches down boys, have at 'em!" (`0x5e0b00`), always |
| melee `00491260` (code 0, combat.md Q1) | `4915be` | `4915f3`: NOTICE / **20** | `491601..491668`: SURPRISE / **48** "We have caught them limbered up!…" (`0x5e0b6c`) when that occupant's weapon Range > 1 (`491644 cmp [..+0x8c],1; jle 491655`), else **21** |

String slots → ids from `0041a570`'s `0041cb10(id, slot)` pushes (`push slot; push id`):
`41a654/41a656` slot 0x13 ← id 20, `41a660/41a662` slot 0x14 ← id 21, `41a7a4/41a7a6` slot 0x2f ←
id 48, `41bd61/41bd66` slot 0x17f ← id 382, `41bd97/41bd9c` slot 0x182 ← id 385; texts from
`re/export-resources/string_2.txt`, `string_4.txt`, `string_24.txt`, `string_25.txt`.

**The ranged wrappers also consume the result** (re-read for this section; neither lane
covered it). `00463840` has nine callers (`--xref`): four in `00438d6a..0043926a` (not walked),
`48ac87`, the two ladders, and one per ranged wrapper, inside the per-defender forward-fire loop:
`0048dee0` `48e1ed` and `0048e740` `48ea9c`, both `00463840(D[i], [0x519e74], [0x519e70], 1, A0)`
(`48ea86..48ea9b`). The result goes to `0x4f9eec` (`48e1f5`, `48eaa4`) and **any non-zero result
(1 or 2) multiplies that defender's forward fire ×1.5** (`0x4ea498`): `48e1fa test eax,eax; je
48e20c` / `48eaa9 cmp eax,ebx; je 48eabb` (`ebx` = 0 from `48ea4f`, not written in the loop);
`48e202`/`48eab1 fmul [0x4ea498]`. With mark = 1 the attacked-from bytes are set when the
attacker's Range ≤ 1, i.e. by `0048dee0` (Range 1) and never by `0048e740`. So the surprise case
(2) also boosts ranged and short-range fire, per defender.

**Port (#67).** The melee dispatch reads the first occupant. The short and
ranged loops read each defender in the final hex, using `00434230` from
the target toward the shooter even at a distance. Only the short wrapper
marks the hex. Both apply the bonus after the shooter's slot scale and
before `00462700`, rounding the product (`48e20c..48e21e`, `48ebed..48ec16`).
The rear flag records any rear hit. A surprise gets the same multiplier
without setting that flag. The leader and return shots retain their own
arguments. See Shared forward fire below for the amount carried between slots.

### Q3. `0048aba0` exchange 1, order of events (2D: A, V-melee)

Notation: `462700(victim, shooter, amount, victimOutcome, isAttackerVictim, 0)` returns the
casualty fraction; `462a60(victim, frac, isAttacker, leaderFlag, 0, &acc)` removes
`round(men*frac)` (at least 1 when `00475180(victim) > 1`, `462aaf..462aba`) from `+0xbc`;
`4654d0(shooter, target, p3, p4, p5, p6)` is firepower and draws one `rand()` iff `p5 != 0`
(`465652 cmp [esp+0x60],0` = arg 5 at frame depth 0x4c; `465659 call 00466490` →
`466493 call 004df000`; the only earlier exit, `4654ed`/`4654f9`, is for an out-of-range target
index).

1. `48acec`: attacker `+0xd0` ← 0 unless class ∈ {3, 7, 8, 9, 10} (`48acd3..48acea`).
2. `48ad05` CR 1 (Q1); `48ad13 00490290(D0)`; `48ad25 004aeff0(attacker, 3, 1)`; `48ad3c` CR 2.
3. **DF[i] = `4654d0(D[i], A0, 0, 1, 1, 0)`** for every defender (`48adc4`, store `48adcc`):
   one `rand()` per defender.
4. `48ade4 00496e00(0x1d, …)`: CR 0x1d (stat9 refresh) for every defender whose out flag is 0.
5. **DO[i] = `00464330(D[i], A0, 1)`** for every defender (`48ae09`, store `48ae11 mov
   [edi-4],eax`, `edi` walking `0x519e40`): the defenders' outcomes are first decided here,
   **before either volley** (ADJ, item 3).
6. **Defenders' volley** (`48ae31..48af5e`): amount = DF[i] ×0.25 if DO[i] = 1 (`48ae3e`), ×1/6
   if 2 (`48ae5c`); `00403650(D[i], tgt, 1)` clip; `48ae96 frac = 462700(A0, D[i], amount,
   [0x519e48+4i], 1, 0)` — for `i = 1` that reads slot 3 `0x519e4c`, not AO; frac > 0.1 →
   `004b7ec0(A0, tgt, 0)`; **`48aee1 462a60(A0, frac, 1, leader, 0, &0x519e58)`: the attacker
   loses men first**; `004674e0`/`00467640(A0, frac)` (hot-lead pair); leader hit →
   `hist(A0,99999,-2)`, `hist(D[i],A0,-1)`. Then `00403650(A0, tgt, 6)` if a leader was hit.
7. `48af98` CR 0x1c(A0): attacker stat9 refreshed after its casualties.
8. Defender loop `48afa8..48b001`: `00466870(D,3)`, `00466730(D,3)` (terrain pair), **defender
   supply −1 if > 0**; DO[i] = 0 → "all broken" cleared, else out flag `[0x519e80+4i]` ← 1
   (`48aff0`).
9. **AO ratchet**, only if some DO[i] = 0 (`48b003 test esi,esi; jne 48b03e`): `48b014
   t = 00464760(A0, D0)`; `48b01c cmp eax,[0x519e48]; jl 48b03e`; `48b031`/`48b039` AO ←
   `00464760(A0, D0)`. `00464760` draws no `rand()` (its `4654d0` call has p5 = 0, Q5), so both
   calls return the same value: **AO = max(seed, `00464760(A0, D0)`)**. Opponent is always D0.
10. **AF = `4654d0(A0, D0, 0, 0, 1, 1)`** (`48b053`, store `0x519e68`): computed after the
    attacker took the defenders' casualties (one `rand()`). ×0.5 if every defender is broken
    (`48b071`), ×0.25 if AO = 1 (`48b098`), ×1/6 if AO = 2 (`48b0bf`) (constants `0x4ea490`,
    `0x4ea478`, `0x4ea480`).
11. **Attacker's volley** (`48b0ff..48b267`), one AF against D0 for everyone:
    - one defender: `462700(D0, A0, AF, DO[0], 0, 0)`;
    - two defenders: D0 gets `round(AF×1.5)` (`48b127`), D1 `round(AF×0.5)` (`48b168`). **Quirk
      `48b188`:** D1's `462700` result is compared and popped (`fcomp qword [esp+0x28]`), never
      stored, then `jmp 48b1b3`, so D1 is charged with **D0's casualty fraction** still in that
      slot (2D).
    - frac > 0.1 → `004b7ec0(D[i], tgt, 0)`; `48b1f1 462a60(D[i], frac, 0, 99999, 0,
      &0x519e50+4i)`; hot-lead pair on D[i]; leader handling. Then `00403650(D0, tgt, 6)`.
12. `48b2ae` CR 0x1c(D[i]) for every defender.
13. `48b2c6 00466870(A0,4)`, `48b2d6 00466730(A0,4)`, **attacker supply −1 if > 0**
    (`48b2de..48b2fe`).
14. Only if AO = 0 (`48b300 cmp [0x519e48],0; jne 48b3b1`), every defender:
    `48b333 00463df0(D[i], A0)` ≠ 0 (`48b33b test eax,eax; je`) → DO[i] ← 2 (`48b341`), **stat7 ← 1**
    (`48b352`), `004b7ec0(D[i], tgt, 0)`, `004671a0(D[i], 0, 6)`, `hist(A0,D[i],5)`,
    `hist(D[i],99999,4)`.
15. Attacker outcome block `48b3b1..48b498` (Q6).
16. `48b49a..48b4b2`: `[0x5e1730]` saved, set −1; **`004974c0(A0)` lifts the attacker** (Q14).
17. Defender resolution `48b4cd..48b5c0`: **only DO[i] = 0** (`48b4cd cmp [ebp+0x10],ebx; jne
    48b4e7`) → `48b4dc DO[i] = 00463f20(D[i], A0)` (the lifted attacker as opponent, Q15).
    DO = 0 → `hist(D,99999,0xb)`; DO = 2 → formation ← 0 (`48b50e`), `hist 8`/`9`, `+0xac` ← 2
    (`48b54b`); other non-zero → `hist 6`/`7`; non-zero → `48b585 00498be0(D[i], 0, 1)`; then
    DO = 2 (re-read) → `48b598 00497760(D[i], 0)`.
18. Decision from `48b5c6` (Q7).

So in `0048aba0` the defenders fire first and the attacker fires at its post-casualty strength.
Defender outcomes: `00464330` before both volleys (final for DO ≠ 0), `00463df0` after both
volleys only when AO = 0, `00463f20` after the lift only for DO = 0.

**Port today:** `resolveAttack` fires the attacker first, per defender with its own
`attackFirePowerTotal` (`combat.cpp:1711-1718`; no single-AF split, `twoDefenderStack` is
`kRangedMutual`-only, `:1667`), runs that defender's morale (`resolveMoraleOutcome`,
`:1785-1788`, = `routCheck` then `retreatCheck`, `rules/retreat.cpp:286-293`) inside the same
loop, and then only `defenders[0]` returns fire (`combat.cpp:1875-1981`). No `00464330`, no
DO/AO firepower scaling, no `00463df0`-only-if-AO-0 gate, no lift. **Port needs:** the order
above: DF for every defender, `00464330` before fire, defenders first, single AF against D0 with
the 1.5/0.5 split (and the `48b188` reuse if fidelity is wanted), every defender firing, morale
after both volleys.

### Q4. `0048c510` exchange 1, order of events (2D: A, V-melee)

1. `48c636` dug-in clear (same exemptions); `48c64f` CR 1; **`48c65c [0x4ee810] ← 1`**;
   `00490290(D0)`, `004aeff0`, `48c690` CR 2, `48c6c9` CR 3 (stub).
2. `48c717 00496e00(0x1d)`.
3. **DO[i] = `00464330(D[i], A0, 1)`** (`48c73c`), before any fire; out flags and "all broken"
   (`48c74f..48c77b`).
4. **AO ratchet before any fire** (`48c78e`/`48c7ab`/`48c7b3`), same shape and condition.
5. **AF = `4654d0(A0, D0, 0, 1, 1, 1)`** (`48c7cd`; p4 = 1 here, 0 in `0048aba0`), scaled
   ×0.5 / ×0.25 / ×1/6 as in Q3.
6. `48c85c 00403650(A0, attackerHex, 0)`.
7. **Attacker's volley first** (`48c879..48c9ce`): 1.5×/0.5× split for two defenders, both
   results stored (`48c913 fstp`; no `fcomp` quirk here — 1D V-melee); `48c958 462a60(D[i], frac,
   0, 99999, 0, &0x519e50+4i)` for every defender — **the defenders lose men first**.
8. `48ca15` CR 0x1c(D[i]).
9. `48ca2d`/`48ca3d 00466870/00466730(A0,4)`, **attacker supply −1** (`48ca45..48ca65`), before
   the defenders fire.
10. **DF[i] = `4654d0(D[i], A0, 0, 1, 1, 0)`** (`48ca8c`), after the defenders' casualties.
11. **Defenders' volley** (`48cab4..48cbe1`): DF scaled by DO; `48cb19 462700(A0, D[i], amount,
    [0x519e48+4i], 1, 0)`; `48cb64 462a60(A0, frac, 1, leader, 0, &0x519e58)`.
12. `48cc16` CR 0x1c(A0).
13. `48cc32..48cc7f`: defenders' terrain pair `(D,3)`, **defender supply −1**, out flags.
14. AO = 0 only: `48ccb4 00463df0(D[i], A0)` → DO ← 2, **stat7 ← 1** (`48ccd3`); the clip at
    `48ccd7` uses D0, not D[i].
15. Attacker outcome block `48cd38..48ce2c` (Q6, Q9).
16. `48ce46 004974c0(A0)`; `48ce61..48cf58` defender resolution as Q3 step 17 (`48ce70`
    `00463f20`, `48cf1c 00498be0`, `48cf2f 00497760`); the `hist` calls here pass A0, not 99999,
    as second unit (`48ceaf`, `48cec5`, `48cef7`, `48cf0d`; 1D V-melee).
17. Decision from `48cf5e` (Q7).

Differences from `0048aba0`, all decision-relevant: volley order (attacker first), the AO
ratchet before any fire, AF's p4 = 1 (the rear flag), the attacker's supply −1 before the return
volley, `[0x4ee810] = 1` for the whole resolution, no `48b188` quirk, the `48cd74` store (Q9),
and no CR 0x18 in exchange 2 (Q10).

**Port today:** `kRearAttack` uses the same code path as `kMelee` (`combat.cpp:1711-1981`) with
the rear flag passed to firepower (`:1716-1718`); `kRearAttack` is selected for case 1 only.
**Port needs:** the order above for both `00463840` cases.

### Q5. `00464330` and `00464760` internals (1D V-melee; the `00465420` argument ADJ)

**`00464760(A, D)`** (the attacker predictor, `raw-464760.txt`):
1. A `+0x78` ≤ 1 (`4647a0`), `+0x74` ≤ 1 (`4647aa`) or `+0x7c` ≤ 1 (`4647b4`), each `jle 464a5f`
   → **return 2** (`464a5f mov eax,2`).
2. lo = 0.9, hi = 1.2 (`464763..46477b`); if class(D) = 3, D's hex holds one unit and class(A) ∉
   {2, 3, 4, 6} (`464825..464861`) → lo = 0.1, hi = 0.2.
3. r = `00464f70(A, D.hex, A.hex, 4, 0)` (`4648b4..4648c9`).
4. r ≥ hi → **return 0** (`4648e9..4648fb`).
5. fpA = `4654d0(A, D, 0, 0, 0, 1)` (`46490f`, p5 = 0: no `rand()`), inc = `00465420(A, D.hex,
   0, 0, 0)` (`46492d`), sA = `00475180(A)`, sD = `004694d0(D.hex)`.
6. r < lo: inc/fpA > 0.5 or sD/sA > 0.75 → **return 2**.
7. Otherwise inc/fpA > 0.5 or sD/sA > 0.75 → **return 1**, else **0** (`464a55`). Each test is
   "strictly greater and ordered" (`test ah,0x41`), so 0/0 fails and x/0 passes.

The `00465420` argument is **D's hex** (ADJ, item 1): `464785 mov esi,[esp+0x2c]` is arg 1 (A);
`4647be mov ebp,[esp+0x38]` is arg 2 (D); `4647db lea ebx,[eax*8]` makes `ebx = D*0xf8`, which
nothing writes before `464924 mov ecx,[eax+ebx+0x8c]; push ecx; push esi; call 00465420`. So
`00465420(A, D.hex, 0, 0, 0)` = the occupants of the defender's hex firing at the attacker.

**Supply gate (#67).** `00463f20` skips both supply adjustments if the
checked unit has +0xac = 2 (`464107..46410e`) or +0x9c > 0 (`464114..46411b`).
Otherwise `464121` and `46412f` add 0.05 (`004ea290`) to the rout and
retreat thresholds. The pre-fire check uses the same predicate
(`46453f..46455f`) with its own base constants.

**`00464330(U, O, F)`** (the defender pre-fire predictor, `raw-464330.txt`): U `+0x78`/`+0x74`/
`+0x7c` ≤ 1 → 2 (`464362..46437a`). modR = modT = 0; class(U) = 5 → 0.1/0.1; class(U) ∈ {3, 6} →
0.2/0.2; class(U) = 7 → 0/−0.1; class(U) ∈ {9, 10} → −0.1/−0.2; class(O) = 3 and class(U) ∉ {2,
3, 4, 6} → −1.0/−0.9; O's Range ≤ 1 and class(U) = 4 → 0/1.0 (later assignments win,
`4643d8..4644c6`). retreatThr = 1.2 + modR, routThr = 0.9 + modT; F ≠ 0 and Charge → both +0.05
(`464504..464532`); U `+0xac` ≠ 2 and U supply ≤ 0 → both +0.05 (`46453f..46455f`). r =
`00464f70(U, O.hex, U.hex, 3, 0)`; r ≥ retreatThr → 0; r < routThr and (`4654d0(O, U, 0,0,0,1)`
/ `00465420(U, U.hex, 0,0,0)` > 0.5 or `00475180(O)` / `004694d0(U.hex)` > 0.75) → 2; the same
pair → 1; else 0. No `rand()`.

**Port today:** `predictBreakOutcome` (`combat.cpp:1376`) matches `00464760`'s body, run once
before any fire for both melee dispatches (`:1654-1660`), and feeds only the VP aggregate and
CR 0x18 (`:2163`, `:2196-2210`). `00464330` is unported (Stage 12 matrix, "unported pre-fire
policy"). **Port needs:** `00464330` for every defender of every wrapper before fire, and
`predictBreakOutcome` at each wrapper's point as the ratchet into AO.

### Q6. The attacker's outcome AO and its consequences (2D)

AO at the decision = `max(A0 +0xac at entry, 00464760(A0, D0))`, the second term only when some
DO[i] was 0 after `00464330`; nothing else writes `[0x519e48]` before the gate (absolute writers
`48b039 48bbce 48c7b3 48d36f 49602a 498eae`; indexed `498a7b` in `00498990`, after the gate;
`00498be0`'s `498eae`/`498e6c` need arg 2 ≠ 0 and every wrapper passes 0, `48b583`/`48cf1a`).
There is no `00463df0`/`00463f20` check on a melee attacker: all eight call sites pass
`(defender, attacker)`. Outcome block (`48b3b1..48b498`, `48cd38..48ce2e`):

| AO | Stores | History | Then |
|---|---|---|---|
| 0 | none | — | lift; Q7 decides advance / relocation / exchange 2 |
| 1 | none | `hist(A0,99999,6)`, `hist(D,…,7)` for unflagged defenders | L ← 2 (`48b3c4`/`48cd46`); `hist 0xa`; `00498990(0)`: relocation, then string 29 NOTICE "The defensive volley was too much, The attackers withdrew…", supply −2 floored at 0 (`498b6a..498b9e`), `00494750` pool update |
| 2 | formation ← 0 (`48b3e2`/`48cd6d`); `+0xac` ← 2 (`48b403`) / **← `[0x519e48+4*edi]`** in `0048c510` (`48cd95`, Q9) | `hist 8`, `hist 9` on unflagged defenders (`0048aba0` passes 0x1869f as second unit, `0048c510` A0) | L ← 2; `hist 0xa`; `00498990(0)` → relocation, then `00497760(A0, 1)` (`498bc6`) |
| other (only a seeded value) | none | as 1 | as 1 but `00498990` runs neither tail (no notice, no supply loss, no `00497760`); no AF scaling |

Then, unconditionally, the lift (`48b4b2`/`48ce46`) and the defender resolution. `00497760`
writes `+0xac` only as 5, on its two trapped paths (`49781b` after `00497eb0 != 0`, then
`0046c670` deletes the unit at `497832`; `497c7a`, deleted by the tail) — 1D A
(`re/export/stage15-evidence/t7-spec/my_497760_full.s`). The wrapper tail deletes any attacker
with `+0xac == 5` (`48b859 → 48b869`, `48d1fa → 48d20a`; exchange-2 tails `48c452 → 48c462`,
`48de10 → 48de20`) and adds `+0xd4 += 2` capped at 40 (`48b81b`, `48d1bc`).

**Port today:** no melee attacker outcome: no formation/`+0xac` store, no `00498990`, no notice
or supply −2 (`combat.cpp:2017-2022` "the melee attacker sites … have no port pass"); the
predictor feeds only the aggregate. **Port needs:** AO as above with its stores, history, the
relocation and `00497760` (#45) for each value.

### Q7. After exchange 1: the decision and the gate bytes (2D)

L's writers before the gate (A `espslots-*.txt`, V-melee `stack-*.txt`): entry 0 (`48aba3` /
`48c513`), 2 when AO ≠ 0 (`48b3c4` / `48cd46`), 1 after the capture (`48b628` / `48cfc0`), 2 on the
force (`48b6aa` / `48d03b`). Gate, `0048aba0` (copy in `0048c510` `48cf5e..48d076`):

```
48b5c6 cmp [0x519e48],0 ; jne 48b6a3      AO != 0: force L = 2 (no capture test)
48b5ea cmp [cell+0x60],0 ; jne 48b68a     hex still occupied: skip the capture
   capture: +0xd0 <- 0; 00497550(A0,[0x519e70]); L = 1; hist(A0,…,0xc);
            cell +0x40 + cell +0x44 != 0 -> hist(A0,…,0x13)
48b68a cmp [0x519e48],0 ; jne 48b6a3
48b693 cmp L,0          ; jne 48b6c2      captured: no force
48b69a cmp [0x4ee808],0 ; jne 48b6c2      Charge: no force, L stays 0
48b6a3 hist(A0,…,0xa); L = 2
48b6c2 cmp L,2 ; jne 48b6d3 ; push 0 ; call 00498990
48b6d3 cmp L,0 ; je 48b913                exchange 2 (else the tail at 48b6e4)
```

`0048c510`'s compares are `48cf5e cmp [0x519e48],0`, `48cf82 cmp [cell+0x60],0` and
`48d032 cmp [0x4ee808],0`; it moves `hist 0xa` behind its `L == 2` test (`48d043 cmp L,2; jne 48d06b`; `00498990(0)`
at `48d063`); the runs that get it are the same. The hex test reads the cell's live count after
every defender's `00498be0` and the lift.

| AO after exchange 1 | Target hex | Charge | Result (both wrappers) |
|---|---|---|---|
| ≠ 0 | not tested | any | `hist 0xa`, **`00498990(0)`**, no exchange 2, tail; no advance even if the hex emptied |
| 0 | empty | any | **advance**: A0 into the target hex (`00497550`, `48b623` / `48cfbb`), dug-in cleared, `hist 0xc` (+`0x13`); no relocation, no exchange 2; the tail calls `0040c920(defHex)` |
| 0 | occupied | no | `hist 0xa`, **`00498990(0)`** (normally back to its own hex, Q14), no exchange 2 |
| 0 | occupied | **yes** | **exchange 2** (`48b913` / `48d2b4`) |

After exchange 2 the second gate (`0048aba0` `48c1d3..48c2d7`, `0048c510` `48db75..48dc89`) is
the same capture test followed by a force **without** the Charge conjunct (`48c297 cmp
[0x519e48],0; jne 48c2a7; 48c2a0 cmp L,0; jne 48c2c6`): AO ≠ 0 → `00498990(0)`; hex empty →
advance into `[0x602694]` (= `param_3` = `[0x519e70]`); else `00498990(0)` (`48c2cf` / `48dc76`).
There is never a third exchange (`0048c510`'s `48dc7e cmp L,0; je 48deca` is dead; `48deca` is a
bare return).

**Oracle check (the owner's 2026-07-31 dumps, `re/extracted/dyntrace-oracle-w3/*.roster.bin`;
V-ranged `w3-roster-extract.txt`).** Each melee exchange costs the attacker and every defender 1
supply (Q11), so two exchanges would show −2 on each side. Observed supply (`+0x9c`) across the
melee attacks on Hall's Bde 2021: a2 attacker 1010 8 → 7, defender 8 → 7; a3 attacker 1009 8 → 7,
defender 7 → 6; a4 attacker 1010 7 → 6, defender 6 → 5; a5 attacker 1013 8 → 7, defender 5 → 2
(−1 for the exchange, −2 for the retreat's found branch; the defender moved 6959 → 6958 and the
attacker 6859 → 6959, the advance into the emptied hex). **Every melee had exactly one
exchange**, and a5 shows the capture rule. This confirms the gate reading against play and
contradicts the Stage 8 W3 "2×" decomposition (see the pointer in "Firing count per attack").

**Port today:** `secondExchangeFires` (`combat.cpp:1829-1831`) runs its exchange 2 for every
`kMelee`/`kRearAttack` except a Charge whose defender stood with the hex occupied — the inverse —
and its exchange 2 is two `applyDecrement` calls (`:2005-2015`). There is no advance anywhere
in `rules/` and no melee `00498990`. **Port needs:** the table: advance on AO = 0 and empty hex;
`00498990(0)` on AO ≠ 0 or (AO = 0, occupied, not a Charge); a real exchange 2 only for a Charge
with AO = 0 and the hex occupied, then the Charge-less second gate.

### Q8. Exchange 2 (1D A; not re-derived by V-melee)

Entered only with AO = 0, Charge, hex occupied. Order:

| Step | `0048aba0` | `0048c510` |
|---|---|---|
| re-place A0 on its own hex | `48b922 00497550(A0,[0x519e74])` | `48d2c1` |
| defender firepower / prediction | `00465830(D, A0, 1, 1)` → `0x519e60+4i` for unflagged defenders (`48b94a`), `00496e00(0x1d)`, `00464330(D, A0, 1)` → DO (`48b994`) | `00496e00(0x1d)`, `00464330` → DO (`48d2fc`) |
| "all broken" | over unflagged defenders, after the return volley (`48bb48..`) | over all slots, before fire (`48d321..`) |
| AO ratchet | `00464760(A0, D0)` (`48bba9`), after the return volley | `48d34a`, before fire |
| first volley | **defenders → A0** (`48b9c0..48baf7`) | **A0 → defenders** (`48d48b..48d5ea`) |
| defender supply −1 | `48bb75..48bb83` (unflagged; with `00466870/00466730(D,3)`) | after the return volley, `48d881..48d88f` |
| attacker firepower | `00465830(A0, D0, 0, 1)` (`48bbe4`); ×1.25 if class 5 and `+0xb0 == 0` (`48bc1a..48bc46`); ×0.5 all broken; ×0.25 / ×1/6 by AO | `48d385`, same incl. ×1.25 (`48d3bb`) |
| second volley | A0 → defenders (`48bcea..48be49`) | defenders → A0 (`48d6d1..48d808`), DF from `00465830(D, A0, 1, 1)` (`48d6a5`) |
| attacker supply −1 (second) | `48bec0..48bee0`, after both volleys | `48d661..48d681`, between the volleys |
| `00463df0` raise (AO = 0, unflagged) | `48bf16`; stat7 ← 1 (`48bf34`); `004b7ec0` is called with **D0** (`48bf42`), not the loop unit | `48d8d1`; stat7 ← 1 (`48d8ef`); loop unit |
| attacker outcome | L ← 2 (`48bfa6`); if 2: formation ← 0 (`48bfcd`), `+0xac` ← `[0x519e48]` (= 2, `48bff6`), **CR 0x18** (`48c006`), `hist 8/9`; else `hist 6/7` | L ← 2 (`48d95f`); if 2: `48d986`, `+0xac` ← `[0x519e48]` (`48d9ad`), `hist 8/9`; **no CR 0x18** |
| lift | `48c0c0` | `48da60` |
| defender resolution | unflagged: `48c0f0 00463f20`; rout: `48c121`, `48c15c`; `48c194 00498be0`; `48c1a6 00497760` | `48da90`, `48dabc`, `48dafc`, `48db35`, `48db47` |
| second gate, `00498990` | Q7 (`48c2cf`, guard `48c2c6`) | Q7 (`48dc76`, guard `48dc56`) |
| tail | defenders (all slots ≠ −1): `00461fd0` → `+0xcc`++, `+0xd4 += 2` cap 40, `+0xac == 5` → `0046c670` (`48c3dd`); A0 `+0xd4 += 2`, `+0xac == 5` → `0046c670` (`48c462`) | the defender loop **skips flagged defenders** (`48dd0a`); A0 `48de20` |

The out flags come only from `00464330` (`48aff0`, `48c76e`): a defender routed in exchange 1
by `00463df0`/`00463f20` keeps flag 0 and is processed again in exchange 2 (seen in passing).
The exchange-2 morale reads the state exchange 1 left (casualties, the terrain pairs, both
supply decrements, collapsed formations, re-seeded DO).

**Port today:** `combat.cpp:2005-2015` (two decrements, for the wrong set of attacks); no fire,
morale, rout, second supply −1 or ×1.25. **Port needs:** this table for the Charge-only
exchange 2, reusing `resolveMoraleOutcome` (`rules/retreat.cpp:295`) and the attacker relocation
(`rules/retreat.cpp:363`).

### Q9. The `48cd74` quirk (2D for `edi`; the one-defender residue U)

```
48cd74  mov ebx, dword ptr [edi*4 + 0x519e48]
48cd95  mov dword ptr [eax + edx*8 + 0xac], ebx      ; A0
```

`edi`: `48cc07 xor edi,edi`; the defender loop `48cc32..48cc7f` (`48cc78 inc edi; 48cc79 cmp
[0x519e78],edi; jg 48cc32`) exits with `edi = count`; the calls inside (`00492130`, `00466870`,
`00466730`) save and restore `edi`; `48cc81 cmp [0x519e48],0; jne 48cd38`; nothing between
`48cd38` and `48cd74` writes `edi`. The other route into `48cd38` (out of the `00463df0` loop,
which writes `edi`) needs AO to change inside that loop, and no writer is in its closure. So
**`edi` = defender count**:

- **two defenders:** `+0xac` ← `[0x519e50]` = D0's men lost to this attack (the attacker's
  volley fired first, step 7 of Q4): a men count, positive in practice. Settled from code.
- **one defender:** `+0xac` ← `[0x519e4c]` = A1's slot outcome: written
  only by setup's A1 branch (`4960a2`), `0048e740`'s attacker loop for its second attacker
  (`48f2a7` ← 2, `48f323` ← its outcome) and `00498990` step 3 with slot 1 (`498a7b`, called with
  slot 1 only from `48f4bd`). Setup seeds A1 whenever `[0x4f9ee4]` (the last ranged attack's
  counterfire answer, Q16) is still 1 and the current attacker's hex holds two units — which
  includes the current melee itself (then the cell is the stack mate's `+0xac`, usually 0).
  Otherwise the cell keeps the last value any such attack left (0 from program start). Session
  history: not settleable from code or by one capture.

The slot AO itself stays 2, so `00498990` runs its outcome-2 tail and `00497760(A0, 1)`; those
overwrite `+0xac` only when the attacker is trapped (2 at `498a70`, or 5 and deletion). Otherwise
the stored value persists until a Rally or the next outcome-2 write (Q17):

| Stored | Effect |
|---|---|
| 0 | not routed for movement (`0045bd70` refuses only `== 2`, `45bda9`); next setup seeds AO 0 |
| 1 | as 0 for movement; next attack seeds AO 1 (withdrawing from the start: ×0.25 fire, `hist 6`, string 29 and supply −2 through `00498990`); as a defender `00464330` overwrites the seed |
| 2 | the intended value |
| 5 | **the attacker is deleted** in the tail (`48d1fa cmp [..+0xac],5; jne` → `48d20a call 0046c670`): two defenders and D0 lost exactly 5 men |
| other (≥ 3, ≠ 5) | not routed; next setup seeds AO with it: the ratchet (`jl`) never lowers it, so every later attack treats the unit as broken (L = 2, `hist 6`), fire not scaled; it suppresses `00463840` case 2 for that unit as a defender (`4639c1`) and, in `0048dee0`, skips the `00463df0` loop (`48e387`) |

**Port today:** no store (no melee attacker pass). **Port needs:** an owner ruling: reproduce
`+0xac ← [0x519e50]` for two defenders and `← A1's slot` (0 unless the port carries the
counter-battery state across attacks) for one, or normalise to 2 and record the deviation.

### Q10. CR 0x18 placement (2D)

The only CR 0x18 in either melee wrapper is `48c004 push 0x18; 48c006 call 00492130` in
`0048aba0`'s **exchange-2** attacker block, behind `48bf9a cmp [0x519e48],0; je` and `48bfae cmp
[0x519e48],2; jne`: `00492130(0x18, A0, 9, −1, 0, −1.0)` → case 0x18 (`4926a6`): `A0 +0xd8 +=
004685c0(A0, 9)` (−3) then the clamp `0048f760`. Exchange 1 has none (`48b3c8..48b44c`);
`0048c510` has none (its `00492130` modes are 1, 2, 3, 0x1c). In game terms: a Charge, the
attacker held in exchange 1, the defender still held the hex, and the attacker routed in
exchange 2 (on the `0048aba0` path only).

**Port today:** `combat.cpp:2163-2164` applies historyStat −3 whenever `kMelee` and the single
pre-fire prediction is a rout. **Port needs:** only on that exchange-2 rout, `0048aba0` path.

### Q11. Flat supply −1, melee and ranged order (#50)

| Wrapper | Attacker −1 (if > 0) | Position | Tag |
|---|---|---|---|
| `0048aba0` ex. 1 | `48b2de..48b2fe` | after both volleys and the attacker's terrain pair; **before** the `00463df0` raise, the attacker block, `00463f20`, the gate and `00498990` | 2D |
| `0048c510` ex. 1 | `48ca45..48ca65` | after the ratchet and the attacker's volley; **before** the defenders' volley and all morale | 2D |
| `0048aba0` ex. 2 | `48bec0..48bee0` | second −1, after both volleys | 1D A |
| `0048c510` ex. 2 | `48d661..48d681` | second −1, between the volleys | 1D A |
| `0048e740` | `48ed75..48ed95` (`mov eax,[att+0x9c]; test; jle; dec; mov`) | after the forward-fire loop (`48ea4a..48ecfe`), CR 0x1c per defender and `00466870/00466730(att,4)`; before the duel, every morale check and `00498990` | 2D |
| `0048dee0` | `48e365..48e385` | after the forward fire, CR 0x1c per defender and the attacker's terrain pair; before the `00463df0` loop, the lift, `00463f20` and `00498990` | 1D B (Stage 15 close-out cites `48e37e..48e385`) |

No backward jump crosses any of them. No Charge cost inside the wrappers (the price is the
caller's, `44d334..44d38a`); a Charge reaching exchange 2 pays −1 twice. Defenders pay −1 in each
melee exchange (Q3 step 8, Q4 step 13) and in `0048e740` only in the duel (`48f110..48f11e`).

The forward fire reads the **pre**-cost supply in every wrapper: `0048aba0` AF `48b053`,
`0048c510` AF `48c7cd`, `0048e740` `48ea16`, `0048dee0` `48e129`, and the ranged forward fire is
computed **once against D0 and reused for every defender** (`48ea51 fild [0x519e68]` inside the
loop; 2D). `004654d0` tests the SHOOTER's supply (`4657c8 cmp [ecx+esi+0x9c],0`, `esi` =
arg 1 × 0xf8 from `465530`; 1D B). Reads after the −1 (1D B, `cg_9c_*.txt`, direct calls to
depth 2): `00463f20(def, att)` reads the defender's supply (`464114`) and the attacker's as
shooter (`4641cc` → `4657c8`); the `0048e740` attacker check reads the attacker's (`464114`) and
its hex occupants' (`00465420`); `00498be0` −2 on the defender; `00498990` −2 on a slot-1
attacker. `00463df0`, `00467860`, `004671a0`, `00467340`, `00462700`, `00462a60` read none.

**Port today:** one −1 for every resolved attack, after the forward loop, the in-loop defender
morale, the return round and the ranged attacker check (`combat.cpp:2030-2040`), so every
morale check reads pre-cost supply (WATCH S15-B14), in melee too. **Port needs:** all forward
fire, then the −1, then all morale; for `0048c510` the −1 also precedes the defenders' volley;
a second −1 inside the Charge exchange 2. "−1 before the defender loop" is wrong: it would zero
a supply-1 attacker's forward fire, which the original computes before the decrement. The
port's per-defender fire-then-morale loop has to be split.

### Q12. stat7 ← 1 (#52)

Every store is `mov [unit+0x74], 1` on the branch where **`00463df0` returned non-zero**:

| Site | Wrapper | Unit | Condition | Tag |
|---|---|---|---|---|
| `48b352` | `0048aba0` ex. 1 | defender | AO = 0 (`48b300`), `00463df0(D, A0) != 0` (`48b33b`) | 2D |
| `48ccd3` | `0048c510` ex. 1 | defender | `48cc81`, `48ccbc` | 2D |
| `48bf34` | `0048aba0` ex. 2 | defender | same, unflagged only (`48bf08`) | 1D A |
| `48d8ef` | `0048c510` ex. 2 | defender | `48d89f`, `48d8d9` | 1D A |
| `48e3db` | `0048dee0` | defender | AO (= the attacker's entry `+0xac`) = 0 (`48e387 jne 48e440`) and `00463df0 != 0` (`48e3c3`) | 1D B |
| `48f195` | `0048e740` | defender | `00463df0(D, A) != 0` (`48f17a test; je 48f1ee`) | 2D |
| `48f2be` | `0048e740` | attacker slot unit | the attacker loop runs (Q13) and `00463df0(A, D_L18) != 0` (`48f2a3`) | 1D B |

None on the `00463f20` rout path, none for a pre-fire `00464330` 2, none for a melee attacker,
none in `00498990`, `00498be0`, `004974c0`, `00497550`, `00463df0`, `00463f20`, `004671a0`,
`00467860` (depth 0, literal displacement). Each store is followed by `004b7ec0(unit, hex, 0)` and
`004671a0(unit, 0, 6)` (which stat kind 6 rolls is U). A later `00498be0` found branch rolls stat7
down floored at 1 (`00467340`, `4674a7`), so the net value is 1. Consumers: `00464760` returns 2 at
once for an attacker with `+0x74 ≤ 1` (`4647aa`), `00464330` likewise for the checked unit
(`464362..46437a`), and `00463f20` reads the checked unit's stat7/8/9 at `463f52..463f6a`.

**Port today:** `moraleCheck` (`rules/retreat.cpp:286-293`) runs `routCheck` then `retreatCheck`
with no store; the found branch rolls stat7 (`rules/retreat.cpp:194-216`). **Port needs:** stat7
← 1 exactly when `routCheck` fires, at the sites above, before the found-branch roll; not in
`collapseRoutedUnit` (which also covers `retreatCheck` routs).

### Q13. The `0048e740` attacker check and the stat9 refresh (#53; 2D for the gate and opponent)

L18 = `[esp+0x18]`: `48e88c` ← 99999; `48e8a3..48e8e0` ← index of the last defender with Range > 1
(`48e8cc cmp [weapon+0x8c],esi(1); jle`), before any fire; `48f23d` ← index of the last defender
with Range > 1 **and** final slot outcome 0. Morale loop `48f14a..48f24b` per defender: CR 0x1c
(`48f161`); `00463df0(D, A)` → 2, stat7 ← 1, …; if the slot ≠ 2 → slot = `00463f20(D, A)`; then
`48f22c cmp [Range],ebp(1); jle 48f241` and `48f235 cmp [edi+0x10],0; jne` → `ebx` = 0, L18 = i.

Gate `48f251 test ebx,ebx; jne 48f336`: the attacker loop runs iff some defender has Range > 1
and final outcome 0. Opponent `ebp = &defender[L18]` (`48f26c..48f275`), the last such defender.
The loop `48f27c..48f330` runs once per **attacker slot** (`[0x519e7c]`, 2 only with A1),
against that one opponent: **CR 0x1c on the attacker (`48f28c`)**, `00463df0(A, opp)` → slot 2,
stat7 ← 1 (`48f2be`), `004b7ec0(A, attHex, 0)`, `004671a0(A, 0, 6)`, `hist 4`/`5`; if the slot ≠
2 → slot = `00463f20(A, opp)` (`48f31b`). A seeded AO of 2 survives a zero `00463df0`
(`48f30e cmp [edi+0x10],2; je 48f326`). `00463f20` reads the CHECKED unit's stat9 (`463f66`), so
the refresh at `48f28c` matters. `0048dee0` has no attacker check (its `00463df0`/`00463f20`
calls, `48e3bb`/`48e47b`, are `(defender, attacker)`).

Port differences (two defenders D0 = primary, D1): D0 Range ≤ 1 and D1 Range > 1 standing →
the original checks against D1, the port not at all; both Range > 1 and standing → original D1,
port D0; D0 broken and D1 standing with Range > 1 → original D1, port none; the port skips a
destroyed attacker (the original has no such test); "standing" in the port is `kNone` from its
own loop, in the original the slot after `00463df0`/`00463f20` (a pre-fire 2 that `00463df0` did
not override stays 2).

If the loop is skipped, `48f42f` reads the seed directly: 1 → history and `00498990`; 2 →
formation 0, `+0xac` 2, `00498990` → `00497760(A, 1)`; the history calls at `48f473`/`48f494`
then index the defender slots with L18, which is 99999 when no defender has Range > 1 (an
out-of-array read at `0x519e30 + 4*99999`; 2D).

**Port today:** `combat.cpp:2023-2028`: `kRangedMutual`, attacker not destroyed, primary
defender `kNone` with Range > 1 → `moraleCheck(attacker, primary)`; the attacker's stat9 is
refreshed only after the return round (`:1972`). **Port needs:** gate on "some defender with
Range > 1 and final outcome 0", opponent = the last such defender in slot order, one check per
attacker slot, CR 0x1c on the attacker immediately before.

### Q14. The lift, `00498990`, and `0048dee0`'s unconditional `00498990(0)` (#51)

**`004974c0(unit)`** (2D B, V-ranged): `00475530(unit+0x8c, &col, &row)`; `+0x8c/+0x90/+0x94` ←
−1 (`4974fc..49751b`); `00412950(col, row, …)` rebuilds the old cell from every roster unit with
`+0x8c == cell+0x00` and `+0x98 == 0`, in roster order. Nothing else in the record, no global;
`[0x519e74]` keeps the old hex. The wrappers clear `[0x5e1730]` (UI selection) around it. Lifts:
`48b4b2`, `48c0c0`, `48ce46`, `48da60`, `48e454`; **`0048e740` never lifts** before its morale
calls (its lifts happen inside `00498be0`/`00497760`/`00498990`).

**`00498990(slot)`** (1D B, `raw-498990.txt`; agrees with Stage 15 Q6): locals `L1/L0` =
`[0x519e74]` decoded; unit `[0x519e38+4*slot]`; it tests the SLOT outcome `[0x519e48+4*slot]`
and never reads `+0xac`.
1. `4989d9 004dca30(L1, L0, unit, 1)` admits → keep the attacker hex.
2. `4989e9..498a55`: directions 0–5 of `[0x519e74]` adjacent to `[0x519e70]` (`004748a0`), the
   first that admits (the locals are overwritten even for a refused neighbour).
3. `498a5c..498ab2`: `+0xac` ← 2 (`498a70`), slot ← 2 (`498a7b`), **no formation write**;
   `0048ab80(unit, [0x519e74], [0x519e70], 0)`; the result is not tested.
4. `498ab5..498b19`: re-check `004dca30`; on failure the `combatrl.c` 0xc35 assert, then fall
   through; `00497550(unit, hex)` (writes `+0x8c/+0x90/+0x94`, rebuilds the new cell only).
   A −1 search result decodes to (0, −1): `+0x8c` = −1 and `00412950` returns at its bounds
   test, so **the unit is left off the board**.
5. Slot 1 tail (`498b21`): `00403650(unit, hex, 2)`, NOTICE string 29 (`[0x5e0b20]`, slot 28 ← id
   29 at `41a6c0..41a6c4`), `00475180`, supply `s ≥ 2 ? s−2 : 0` (`498b85`), `00494750`.
6. Slot 2 tail (`498bb4`): `00497760(unit, 1)`. Other values: neither tail.

**`004dca30(col, row, unit, 1)`** (1D B): off-map → refuse (`00475620`); count 2 → refuse; count 1
→ own id admits at once, else enemy refuse, else the UNITTYPE `+0x34` stack pair (0 or equal →
refuse); then `00415680(col, row, unit, 1, 0)` (Flee 1..19, Move skipped; Stage 14 pin). So an
**unlifted** attacker alone on its hex is admitted without a terrain test; a **lifted** one is
judged on terrain (Flee, with its current formation), the stack-mate pair, or refused by an enemy
occupant.

**`0048dee0`** (1D B for the order; 2D for the lift): forward fire → CR 0x1c per defender →
`00466870/00466730(att,4)` → supply −1 → if AO = 0: `00463df0` for every defender (stat7) → lift
(`48e440..48e454`) → per defender `00463f20` if its slot is 0 (lifted attacker as opponent), then
that defender's `00498be0`/`00497760` (`48e46d..48e543`) → **`48e549 xor ebx,ebx; push ebx;
48e54c call 00498990`**, no guard → `00404260`, `00462190(0)`, `0048f7a0` → CR 0x1c on the
attacker (`48e567..48e596`) → tail.

Corpus result (MODEL, B `own_hex_readmit_scan.cpp`, all 213 shipped scenarios, the port's
pinned `retreatAdmits`/`terrainEffectSum`/`stackPairAllowed`/`originalHexOnMap`): weapon Range 1
is carried only by class 3 (355 units); a lifted Specialist always passes step 1 on its own hex
(no refused at-start hex, no hex enterable but Flee-refused, no refused stack pair) unless an
enemy now stands there. The defenders' search cannot put one there (`0048a490` mode 0 skips
`[0x519e74]` at `48a77c`, `48a849`, `48a914`, `48a9e1`, `48aaaa`); whether a routed defender's
`00497760` flee can end there is U. So step 1–4 leave a Specialist where it was.

**Seed caveat (2D for the seed):** the slot outcome at `48e54c` is the attacker's `+0xac` at
attack start, not 0, and `0048dee0` never writes it. A seed of 1 would give string 29 and supply
−2; 2 would give `00497760(att, 1)`; any other non-zero value skips the `00463df0` loop and both
tails. Whether a unit with `+0xac ≠ 0` can reach an attack is U (Q17).

**Melee attackers** (lifted, Q7) **can** fail step 1 on shipped data (MODEL): `.TMD` rows with a
large col 1 give Flee 56–58 (> 19) — e.g. CROSS1 unit 1015 (class 1) at hex 4127 (terrModIdx 70);
CROSS5 1002/1003/1004, PREP3 2007/2013, PREP5 1000/1002/1006/1008/1015, SHILOH1–5/SHILOD1
2004/2002, TUTORIAL 2002 (25 Flee-refused melee units with FRED4 2035 at hex 2118, Flee −47); and
the MCDL2 class-1 stack 1008/1014 at hex 2519 is refused on the stack pair. So melee needs steps
2–3, the forced rout of step 3 and the off-board −1 case. Classes 7, 9 and 10 (Flee 0 on most
terrain) are `0048e740` attackers: unlifted, admitted alone by the own-occupant rule.

**Port today:** no lift; `chooseAttackerRelocation`/`relocateBrokenAttacker`
(`rules/retreat.cpp:328-389`) implement steps 1–3 for the unlifted `0048e740` attacker only
(`admits`, `rules/retreat.cpp:40`, sees the attacker in its own cell); a −1 result keeps the hex
(WATCH S15-B1); no `00403650`, `00494750`, `00497760`. `kShortNoReturn` never relocates.
**Port needs:** for `0048dee0`, at least the seed caveat recorded as a bound (the relocation is
a no-op on shipped data); for melee, the full `00498990` on a lifted attacker (steps 1–4, the
forced rout, the −1 case, `00497760`).

### Q15. Hex cell −1 (and −101) (ADJ, item 5)

After a lift, `00463f20(def, att)` runs `00464f70(def, att+0x8c = −1, def+0x8c, 3, 0)`
(`46416f..464182`; no sign test): `00475530(−1)` gives (0, −1), cell index −1 =
**`0x636298..0x63633f`**. `00464f70` reads its elevation (`464fca`, `0x6362d0`), subtracts the
defender hex's (then the signed square when the defender's Range < 2, `465021..465034`), and
builds the terrain record `00414c40(def, cell −1)` (`46504e..465057`; u2 at `0x6362a4`, terrModIdx
at `0x63632c`). `4641cc 4654d0(att, def, 0,0,0,1)` makes the lifted attacker the shooter: its
`004664c0` elevation factor reads cell −1, and for a **class-5 shooter in formation 0** with arg 6
≠ 0 (`4656d8 cmp edi,5`, `4656e8 cmp [..+0xb0],0`, `4656f5 cmp [esp+0x64],0`) it builds
`00414c40(att, cell(+0x90,+0x94))` = cell −101 = **`0x6320f8..0x63219f`** (`465700..465724`).

Where: the melee wrappers' `00463f20` after their lifts (`48b4b2 → 48b4dc`, `48c0c0 → 48c0f0`,
`48ce46 → 48ce70`, `48da60 → 48da90`) and `0048dee0` (`48e454 → 48e47b`). **Never in
`0048e740`.**

Values, **zero on shipped data**:
- Both ranges are `.data` above its raw size (`0x501400`): zero at load.
- A reference scan of `.text` operands and data words in `[0x631000, 0x636340)` (`t1/notes/scanrefs.py`,
  output `t1/notes/scanrefs-631000-636340.txt`) finds only: `413db9 mov edi,0x636140` (the `.MHX` loader's buffer
  copy), the global `0x636334` (written `4a0e5f`; it is cell −1's `+0x9c`, read by none of the
  readers above), and `00412c60`'s bases `0x632204`/`0x63220c`, whose stores are gated to column
  ≥ 0 and row ≥ 0 (`412ce6`, `412d00`, `412d13`); `.rsrc`/`.data` words in the range are bitmap
  bytes, not code pointers. Register-indexed grid writes were not exhaustively excluded (bound).
- `00413d10` reads each `.MHX` line with `fgets(buf, 0x1f3, fp)` (`413d6f..413d75`) and copies the
  first line whose `atoi` is ≤ 0 or ≥ 10000 (`413d92..413d9b`) verbatim, `strlen+1` bytes, to
  `0x636140` (`413da1..413dc6`, once per load). Cell −1 begins at buffer offset 0x158 (344). In all
  215 shipped `.MHX` files that line is 84–97 bytes (no shipped line exceeds 112), so the copy
  never reaches cell −1; cell −101 is below the buffer.

With zeros (consequences 1D B): elevation term `−elev(defender hex)`; `00414c40` with u2 = 0 skips
the per-bit loop and both asserts and overlays `.TMD` row 0 (terrModIdx 0 passes
`414da4..414dab`), so the opponent-hex morale term is that scenario's `.TMD` row 0 col 0. The
same holds for cell −101 (fields `+0x0c` at `0x632104`, `+0x94` at `0x63218c`). V-ranged's
`0x6320ec` for cell −101 is an arithmetic slip (101 × 0xa8 = 0x4248).

**Port today:** `calcAttackNumber` / `attackNumberCore` (`combat.cpp:1112`, `:1063-1091`) use the
attacker's real hex for the elevation delta and the opponent-hex terrain term; the firepower
elevation factor is a 1.0 no-op (Stage 12). **Port needs:** where a melee or `0048dee0` defender's
retreat check runs after the lift, treat the opponent hex as an all-zero cell (elevation 0,
`.TMD` row 0 overlay), and the same for a dismounted cavalry attacker's shooter terrain; or record
the bound (owner ruling).

**Ruled (Andy, 2026-11-27): original defect for both readers.** `0048dee0` is DEVIATION row 7 (#51) and the
melee wrappers row 9 (#125); see "Stage 32 — #125".

### Q16. `0048e740` has no ordinary return fire; the counter-battery block (2D; flags 1D V-ranged)

Every instruction that applies casualties to an attacker-slot unit is `00462700` at `48effd` and
`00462a60` at `48f044`, both inside the counter-battery block (closure scans: B `cg_bc_nonduel.txt`,
V-ranged `closure-48e740-bc.txt`, 1,543 functions, only `00462acb` writes roster `+0xbc`). The
block (`48eda6..48f131`) is entered per defender only when `[0x4f9ee4] != 0` (`48edb1`), that
defender's Range > 1 (`48edbe..48edea`) and `[0x4f9ee0] == 0` (`48edf0`); it computes
`4654d0(D, A, [0x4f9ee4], 1, 1, 0)` (`48ee24`, stored `48ee2e`), scales by DO, hits **every
attacker slot** (`48ee9b` loop over `[0x519e7c]`; ×0.5 if that slot's outcome ≠ 0, stack and
LOS terms), and charges the defender −1 supply (`48f110..48f11e`). Its clips are `48ee06`
`(defender, e70, 0)` and `48f0d9` `(attacker, e74, 6)`: av.md's "counter-fire" clip and its
leaderkilled are inside the block.

**The `48e9a3` call is a dead store that consumes `rand()` (ADJ, item 6).** `48e983..48e9b4`:
for each defender `4654d0(D, [0x519e38], [0x4f9ee4], 0, 1, 0)` (pushes `48e98b..48e9a2`) →
`48e9ab mov [esi-4],eax` = `0x519e60+4i`. No instruction reads that value before the next
setup zeroes it (absolute xrefs: the melee wrappers' own loops, setup `495fea`, and `0048e740`'s
duel write `48ee2e`; every `±0x30` operand in `48e740..48f754` is `48e988`, `48ee2e` or a stack
slot). Arg 5 = 1, so each call draws one `rand()` (`465652` → `466490` → `004df000`, LCG at
`0x4ffe3c`); the forward fire `48ea16` (arg 5 = 1) draws one more, after them.

**The flags are decided at order time by the defending side** (1D V-ranged; the `0x6b` arm and
the AI bodies re-read here). `00416c10` (the single attack entry for human and AI, `416c4f`
Range ≥ 2) zeroes `0x4f9ee0/ee4/ee8/ef0` (`416c58..416c79`) and calls the ranged ladder
`00490430`; the command record copies them (`416ca5..416cdd`) and `0044d2b0` restores them before
the call (`44d3d6`, `44d3de`). In `00490430`, after every rejection passes:
1. friendly target → no questions (`490c00`); two target units → modal `0x69` (title 386, body 23)
   sets `0x4f9ee8` (`490c31`/`490c45`).
2. `004911e0` = 0 (no target unit with Range > 1) → no questions (`490c59`).
3. No class-9/10 unit in the hex (`490cc4`, `490cc9`) → modal **`0x6a`** "Artillery Retreat
   Question" (string 388; body 47 "Defender: Will you withdraw your artillery, while the
   bombardment is just startin'?"): IDYES → `0x4f9ee0 = 1` (`490d0a`), else 0 (`490d16`).
4. If not withdrawn (`490d20`): `0x4f9ee4 = 0` (`490d34`); the target unit with the higher Range;
   it must be in formation 1 or class 11/12 (`490de2..490e06`), the attacker within its Range
   (`490e0b`), the attacker spotted (`+0xf4`, `490e1a`), the defender with supply > 0
   (`490e24 cmp [ebx+0x9c],0; jle 490e57`) → modal **`0x6b`** "Artillery Duel Question" (string
   389; body 50 "Defender: Should we counterfire the enemy's battery?") via `490e40 call
   00483e50(0x6b, 2, 4, …)`; `490e48 cmp eax,6; jne` → **`490e4d [0x4f9ee4] = 1`**.

Who answers (`00483e50`, audience 2): human attacks the AI → `00477660` auto-answers: `0x6a` →
`4776e0`: `rand()*100 >> 15 > 0x5f` → 6 (withdraw, 1310/32768 ≈ 4.0 %), else 7; `0x6b` →
`477711`: `≤ 0x5a` → 6 (counterfire, 29819/32768 ≈ 91.0 %), else 7 (bodies re-read; the jump-table
mapping is 1D V-ranged). AI attacks the human → the box is shown to the human defender. Hotseat
→ shown. Modem → the remote defender's answer. AI vs AI: U.

`0x4f9ee0 = 1` also scales the attacker's fire on that defender ×0.25 (`48eabb`/`48eac0`) and
sends the defender at index L18 with outcome 0 to `00498be0(def, 0, 1)` after combat
(`48f3dc..48f3f0`). `0x4f9ee4 = 1` is also arg 3 of every `4654d0` call in the wrapper and makes
setup seed A1 when the attacker's hex holds two units (Q1), so the counter-battery fire hits
**both** units. Lane A's reading of `[0x4f9ee4]` as "the second unit also fires" is superseded:
it is the counterfire answer. During a melee it holds the last ranged attack's answer (only
`416c5e`, `44d3de` on the type-0 path, `490d34` and `490e4d` write it).

**Captured evidence (1D V-ranged, from `re/extracted/dyntrace-oracle-w3/`):** attack a1, artillery
1018 (Range 8) on infantry 2021 (Range 0): defender men 999 → 977, **attacker men 116 → 116**,
attacker supply 12 → 11, defender supply unchanged. Consistent with "no counter-battery block
when the defender's Range ≤ 1"; no capture exercises a Range > 1 defender.

**Port:** see "Counter-battery question and duel (#11)" at the end of this file, and "A1 and
`[0x4f9ee4]` persistence" for the second attacker slot.

### Q17. The `+0xac` lifecycle (writers 1D V-ranged; the order-path readers 2D)

Roster `+0xac` writers (V-ranged `writes-0xac-all.txt`): **0** only by Rally `0044c850` at
`44c8eb` (manual, and the automatic half-start rally routed through the same handler, per
orders.md); **2** by the wrappers' defender loops (`48b54b 48c15c 48cee0 48dafc 48e4e6 48f381`), the
attacker blocks (`48b403 48bff6 48d9ad 48f46c`), `00498990` (`498a70`), `00498be0` (`498ea7`) and
the dead DRL CR 8/9 (`00494f4f`, `004950cd`); **`[0x519e48+4*edi]`** at `48cd95` (Q9); **3** by
`00497040` (dead CR cases); **5** by `00497760` (`49781b`, `497c7a`) and `00498be0` (`498e1f`). Whole-
record copies (`46c73f` removal shift, the AI planner's snapshot restore `4351fa`/`4352f0`,
`4d1d65`, save load) move values without changing them. Nothing resets it at turn or half start
apart from the rally.

Readers: the **order-acceptance path has none** — `00416c10`, `00490430`, `00491260` have no
`+0xac` operand (2D: B `cg_scan.py --depth 0`, V-ranged), nor `0044d2b0` or `00476e60`
(V-ranged). Moves refuse a routed unit (`0045bd70`, `45bda9 cmp [..+0xac],2`, string 167); the
unit action click sends routed units to Rally (`417d57`); button predicates and AI planners test
it. **The resolution path does read it:** the setup seeds (`495fde`, `49602a`, `4960a2`),
`00463840` case 2 (`4639c1`), `00463f20`'s skip at `464107`, `00464330`'s supply term
(`46453f`), and `0045c1e0` inside `00497760`'s tree (`45c9ca`, whose unit is not pinned). Whether
a routed unit has the AP the ladders demand is U, so whether a seeded AO of 2 occurs in play is
U.
**Settled in Stage 29 (#86):** it can, on the human path; the ranged and short seeds are ported (see that
section).

**Port today:** `outcomeCode` (`rules/battle_state.h:80`, `isRouted` `:95`); automatic rally
`rules/orders.cpp:660-692`, manual `:831`; the combat path writes it (`rules/retreat.cpp:150`, `:266`,
`:373`) but never reads it. **Port needs:** the setup seeds from `outcomeCode`; no routed-unit
attack refusal that the original lacks.

### Q18. Post-fire tails (1D: A for melee, B for ranged)

- Melee (both wrappers, after the gate): `40c920(defHex)` when L = 1, `45a7b0`, `00462190`,
  `0048f7a0`; defenders `00461fd0` → `+0xcc`++, `+0xd4 += 2` cap 40, `+0xac == 5` → `0046c670`
  (`0048c510` skips flagged defenders); attacker `+0xd4 += 2` cap 40, `+0xac == 5` → `0046c670`.
- `0048dee0` (`48e599..48e646`): defenders `00461fd0` → `+0xcc`++, `+0xd4`++ cap 40, `+0xac == 5`
  → `0046c670`; attacker `+0xd4 += 2` (`48e64c..48e68a`); all defender slots non-zero →
  `0040c920(defHex)` (`48e68a..48e699`).
- `0048e740`: defender resolution `48f336..48f414` (2 → formation 0 `48f369`, `+0xac` 2 `48f381`,
  history 9 only when `[0x4f9ef8] == 0`; `00498be0`; the withdrawal; `00497760`); attacker
  resolution `48f41a..48f4cf` per slot with outcome ≠ 0 (2 → formation 0 `48f450`, `+0xac` ←
  slot `48f46c`; `00498990(slot)` `48f4bd`); `0040c920` on all-broken sides (`48f4d5..48f541`);
  `00404260`, `00462190([0x4f9ef8])`, `0048f7a0`; defenders `+0xcc`++, `+0xd4`++ only for index
  L18 (`48f5b3`), `+0xac == 5` → `0046c670` (`48f622`); attacker slots `+0xd4`++, `+0xac == 5` →
  `0046c670` (`48f6b7`). No attacker CR 0x1c after relocation (unlike `0048dee0`).

**Port today:** the aggregate (`combat.cpp:2176-2215`), deletions via
`removalsPendingThisAttack`; `+0xcc`, `+0xd4` and `0040c920` unported. **Port needs:** nothing new
for Stage 16 beyond the `+0xac == 5` attacker deletion that follows from Q6/Q9.
(`0040c920` unported: superseded by Stage 21 (#61), its Abatis half is ported.)

### Disagreements adjudicated (re-disassembled for this section)

1. **`00465420` argument inside `00464760`.** Lane A: "`attacker+0x8c`, unit register not
   traced". V-melee: the defender's hex. **V-melee is right** (`464785`, `4647be`, `4647db`,
   `464924`; Q5).
2. **The class tested at `4960cb`.** Lane A: "an artillery-class attacker". V-melee: class 3,
   Specialist. **V-melee is right**: `cmp [type+0x2c],3`, and class 3 is the Specialist (Q1).
3. **Defender outcomes first decided pre-fire by `00464330`.** Lane A's finding 3 ("both
   originals resolve all defender morale after both volleys") omits it; V-melee says they are.
   **V-melee is right on substance** (`48ae09`/`48ae11`, `48c73c`; `48b4cd`/`48ce61` re-check only
   DO = 0); lane A records the seeding itself in its Q-A1(c) and Q-A6 row 2, so this corrects
   the finding's wording, not lane A's data.
4. **Surprise-attack notice ids.** Lane A listed only "caught them limbered up" (48). V-melee:
   21, or 48 in `00491260` when that occupant's Range > 1 — **right on the ids**, but it
   attributed the `490817` call to `00490330`; `490817` is inside the ranged ladder `00490430`
   (`00490330` is the refusal presenter, `490330..49035a`). Per ladder: `00490430` result 2 →
   always 21; `00491260` → 48 if Range > 1, else 21; result 1 → 20 in both (Q2). The existing
   Stage 15 Q1 text is right for the melee ladder.
5. **Is hex cell −1 provably zero?** Lane B: values not established, needs a capture. V-ranged:
   zero on shipped data. **V-ranged is right for shipped data** (Q15: bss, the only writer near
   it is the `.MHX` line buffer, shipped lines ≤ 97 bytes against a 344-byte offset; the
   reference scan was re-run here), with the bounds stated there. Cell −101 (not covered by
   either lane) is zero by the same scan.
6. **Does the `48e9a3` call consume `rand()`?** Lane B: "result never read" (silent on RNG).
   V-ranged: one `rand()` per defender. **V-ranged is right** (`465652` tests arg 5, which the
   pushes at `48e98b..48e9a2` set to 1; the only earlier exit needs an invalid target index; Q16).
7. **`[0x4f9ee4]`'s meaning** (found while reconciling). Lane A: "the last ranged attack also
   fired the second unit of the stack". **V-ranged is right**: `490e4d` sets it after modal
   `0x6b` (the counterfire question) is answered Yes (`490e2d..490e4d` re-read); setup's A1 is
   the attacker's stack mate as a casualty target.

### Decision-affecting findings (Stage 16 T1)

1. **#44 is confirmed and sharpened.** Exchange 2 runs only for a Charge whose attacker's
   outcome is 0 and whose target hex is still occupied after exchange 1; an ordinary melee
   never has one. The owner's 2026-07-31 dumps agree (supply −1 per side in every melee, and
   the advance in a5), so the Stage 8 W3 "2×" fit, and the stat-decrement tuning built on it,
   were mis-decomposed. A hex emptied in exchange 1 is captured (the attacker advances) when AO = 0;
   every other melee sends the attacker through `00498990(0)`. The port has the gate inverted,
   no advance, no melee relocation and no attacker outcome (Q6, Q7).
2. **`0048c510` is also the surprise attack.** `00463840` returns 2 for an unrouted
   Infantry/Engineer/artillery-class first defender in formation 0, and both non-zero results
   run `0048c510`; the port sends case 2 to `kMelee`. The wrappers differ in volley order,
   predictor timing, AF's rear flag, supply position, the `48b188` quirk, the `48cd74` store and
   CR 0x18 (Q2, Q4). This widens Stage 16 or needs a scope ruling.
3. **Defender morale has three stages**: `00464330` before any fire (final when non-zero; it
   scales the defender's own fire), `00463df0` after both volleys only when AO = 0, `00463f20`
   after the lift only for DO = 0. The port has one per-defender check before the return round
   (Q3).
4. **AO = max(seed `+0xac`, `00464760(A0, D0)`)**, the predictor running only when some
   defender's pre-fire outcome is 0; no `00463df0`/`00463f20` on a melee attacker. #46 is the
   predictor's value, and reproducing it needs `00464330` (Q5, Q6).
5. **The `48cd74` store** is settled for two defenders (D0's men lost; 5 deletes the attacker,
   other values leave it permanently "broken" as an attacker) and is session history for one
   defender (A1's slot, 0 unless counter-battery state carried over). Owner ruling: reproduce or
   normalise (Q9).
6. **CR 0x18 belongs only to `0048aba0`'s exchange-2 attacker rout**; the port applies it to
   every `kMelee` with a predicted rout (Q10).
7. **#50:** the faithful order is all forward fire, then −1, then all morale (and in `0048c510`
   before the return volley; a second −1 in the Charge exchange 2); "−1 before the defender
   loop" would zero a supply-1 attacker's forward fire. The port's fire/morale loop must be
   split (Q11).
8. **#52:** stat7 ← 1 goes with `00463df0` returning non-zero (seven sites, four of them 1D),
   never with `00463f20`, pre-fire or attacker-melee routs; in `0048dee0` only when the seed is
   0 (Q12).
9. **#53:** one check per attacker slot against the last defender with Range > 1 and final
   outcome 0, after a CR 0x1c refresh of the attacker; the port's comment that the attacker's
   stat9 is never read is wrong (Q13).
10. **#51:** `0048dee0`'s `00498990(0)` is a board no-op on shipped data (MODEL) but its tails
    key on the seeded `+0xac`; the lift before it feeds the defenders' retreat checks cell −1
    (all zero on shipped data). Melee attackers can fail step 1 on shipped data, so the melee
    port needs `00498990` in full (Q14, Q15).
11. **`0048e740` has no ordinary return fire.** The attacker takes casualties only in the
    counter-battery block, which needs the defending side's "yes" to modal `0x6b` (the AI says
    yes ≈ 91 %, withdraws ≈ 4 % at `0x6a`). The `48e9a3` shots are dead but draw `rand()`. The
    port's `kRangedMutual` return round had no counterpart; the counter-battery port (#11)
    removed it (Q16, "Counter-battery question and duel").
12. **Two-defender fire**: one AF against D0 split ×1.5/×0.5 in melee, the ranged forward fire
    computed once and reused; every melee defender fires; `0048aba0` charges D1 with D0's
    fraction (Q3, Q11). Fidelity ruling if two-unit hexes matter.

### Open after T1

- **The Stage 8 W3 stat-decrement fit** ("Validation against the owner's 5-attack oracle")
  assumed two exchanges for a2–a5. The supply deltas in the same dumps show one (Q7, "Oracle
  check"), so that fit's component split is wrong; the one-exchange budget (one terrain pair per
  role, one hot-lead pair per volley, the `004671a0(…,6)` roll after a `00463df0` raise, the
  found-branch rolls for a5) was not re-fitted to the stat7/stat8 deltas here.
  **Re-fitted in Stage 16 T2a** (end of this file): one exchange and the fixed roller fit every row.
- `[0x519e4c]`'s value for a one-defender `48cd74` store: session history (Q9); a capture at
  `48cd74` settles one session only.
- `00497760` (#45): its flee destination (whether it can end on a lifted attacker's hex), its
  `+0xac` paths beyond the two 5-stores, and `0045c1e0`'s `+0xac` test.
- Whether a unit with `+0xac ≠ 0` can attack (the AP refresh of a routed unit was not traced).
- Who answers modals `0x6a`/`0x6b` in AI-vs-AI play.
- Which stat `004671a0(unit, 0, 6)` rolls (only kind 5 is pinned).
- Exchange-2 internals (Q8), the `00497760` 5-paths, the `00498990` step list for a lifted
  attacker, the corpus MODEL, the stores `48e3db`/`48f2be`, the Q11 supply read table and the
  `0048dee0`/`0048e740` tail tables are one derivation each.
- What the `0xc35` assert's Ignore does on the −1 relocation path; `00497550` leaving a moved
  `0048e740` attacker listed in its old cell.
- Cell −1/−101: register-indexed grid writes not exhaustively excluded; a non-shipped `.MHX` with
  a first non-hex line of 357+ characters loaded earlier in the same process would change cell
  −1; save-written `.mhx` files were not measured.
- `+0xcc`, `+0xd4`, `0040c920`, `0x4f9ef8` bookkeeping: seen, not mapped.
- The grind predictions (A Q-A6) were not re-run; every line also shifts because the port's
  exchange-2 decrements and return round draw RNG the original does not.

## Stage 16 T2a — per-exchange decrement call sites and the oracle fixture (2026-11-20)

Labels as in the T1 pins. Raw windows: `re/export/stage16-evidence/t2a/pins/` (capstone over
`gamefiles/WIN95/Cwg2.exe`, sha256 `fefd2c9a…b161`, via `re/export/stage15-evidence/disasm.py`).

### Decrement call sites, exchange 1 (B, both wrappers)

`[0x519e30 + 4i]` is D[i], `[0x519e38]` is A0, `[0x519e78]` the defender count (Q1). Each
hot-lead pair is `004674e0` (health, `+0x78`) then `00467640` (org, `+0x74`), both on the victim of
the shot with the stored `00462700` fraction; each terrain pair is `00466870` (health) then
`00466730` (org) with the kind pushed as an immediate.

| Wrapper | # | Sites | Unit | Call | Loop |
|---|---|---|---|---|---|
| `0048aba0` | 1 | `48aefc`, `48af14` | A0 (`[0x519e38]`) | hot-lead pair, per defender shot (the defenders' volley) | over i, back-edge `48af58` |
| | 2 | `48afb4`, `48afc1` (`push 3`) | D[i] (`[edi]`, `edi = 0x519e30`) | terrain pair, kind 3 | over i, `48b001` |
| | 3 | `48b208`, `48b21d` | D[i] (`[ebx]`) | hot-lead pair (the attacker's volley) | over i, `48b261` |
| | 4 | `48b2c6`, `48b2d6` (`push 4`) | A0 | terrain pair, kind 4 | once |
| `0048c510` | 1 | `48c96f`, `48c984` | D[i] (`[ebx]`) | hot-lead pair (the attacker's volley first) | over i, `48c9c8` |
| | 2 | `48ca2d`, `48ca3d` (`push 4` at `48ca25`) | A0 | terrain pair, kind 4 | once |
| | 3 | `48cb7f`, `48cb97` | A0 | hot-lead pair, per defender shot (the defenders' volley) | over i, `48cbdb` |
| | 4 | `48cc38`, `48cc46` (`push 3`) | D[i] (`[ebp]`, `ebp = 0x519e30`) | terrain pair, kind 3 | over i, `48cc79` |

The found branch `00498be0` (a5's defender) adds `004671a0(D, 0, 5)` (stat8, `498f6d`) then
`00467340(D, 0, 5)` (stat7, `498f79`). Health before org at every pair. The `0048aba0` rows agree
with oracle-fit F3's call list.

### Constants (B)

- `004674e0`: N = round(3·pct) (`4675ae fmul [0x4ea228]` = 3.0); `00467640`: N = round(1.5·pct)
  (`46770e fmul [0x4ea258]` = 1.5); pct = 100s / (4 − (50 − 100s)·0.02·3). The boost (`00466610`,
  `4675d3`) is added only when N > 0; the call to `00466b80` is made even with N = 0 (`4675ea push 0`,
  `4675ee call`).
- `00466870`/`00466730`: N = |round(col × 0.5)| (`fmul [0x4ea268]` = 0.5) + boost when N > 0.
- `00466b80`: p = 65 when `[0x5f3df8]` = 0 (`466bc9..466bd5`), the caller's p otherwise; then
  `466cb3 push 0; 466cb7 call 004deff0` (`srand`: `4deff4 mov [0x4ffe3c], eax`) on every path
  (difficulty ≠ 2 jumps to `466cb3` from `466bf0`), then N calls of `004df000` counting
  `rand % 100 < p` (`466cd4 cmp edx, ebx; jge`: strict). `004df000` is the MSVC LCG: the `lea/shl`
  chain at `4df005..4df015` is seed·214013 + 0x269ec3 (214013 = 0x343fd), result
  `(seed >> 16) & 0x7fff` (`4df021..4df026`). So every decrement is f(N, p); for p = 65,
  f(0..30) = 0 1 2 3 4 5 5 5 5 6 7 8 9 10 10 11 12 13 13 13 13 13 13 14 15 16 17 17 18 19 19.

### Session facts of the capture (oracle-fit F1; arithmetic)

Beginner (p = 65); day phase on both turns (boost 0; only the (0, 0) boost pair fits); a1 and a2 in
one Confederate half; a full turn boundary (the Union half) between the a2 and a3 dumps; a3–a5 in
the next Confederate half. All four melee attacks are ordinary `0048aba0` (2021 is in formation 1
throughout, no rear byte set at the opposite direction), one defender and one attacker each, no
Charge in a2–a4 (a5 undetermined: the capture path is the same). **No leader hit is inferred, not
pinned:** the leader reference (`+0x6c`) is unchanged in every dump. The replay skips the leader rolls
(`AttackTestSeam::noLeaderHit`: no roll, no draw, so `leadersCasualty` does not count them; a skip, not a
scored miss).

### The fixture (`engine/tests/melee_oracle_fixture.h`, generated)

Generated by `re/scripts/dyntrace_oracle_fixture.py` from the committed dumps
`re/dumps/dyntrace-oracle-w3/20260731T105605_after-attack-1` .. `20260731T110132_after-attack-5`
(roster records, combo block; copied from the gitignored `re/extracted/dyntrace-oracle-w3/`):
`python3 re/scripts/dyntrace_oracle_fixture.py > engine/tests/melee_oracle_fixture.h`, and
`--check engine/tests/melee_oracle_fixture.h` diffs the committed header (run by
`re/scripts/test_dyntrace_oracle_fixture.py`).
It holds: the participants' roster rows in every dump; each dump's combo block (slot outcomes,
men-lost accumulators, the raw DF/AF); every unit's hex at each attack instant (the port's HARDEE1
start positions differ from the session's); the 34 `00466b80` calls of a2–a5 in call order with N,
before, after and (hot-lead) the shot's severity; `kOracleF65`. The generator asserts that every
chain of calls takes the before-dump values to the after-dump values and that the severities give
the combo block's men losses (attacker 67/48/24/2, defender 81/75/53/31). The test
`[stage16][oracle]` re-checks the chains from the header (f(N) per call, the floor at 1, 8 calls per
exchange, the found branch only in a5).

**a3's start is inferred, NOT ESTABLISHED.** 2021 starts a3 at stat7 72 / stat8 60 / men 896: the
a2 dump (67/55) plus +5/+5 at the turn boundary, the unique exact solution of the a3 replay
(oracle-fit `fit-a3-search.txt`). +5 = f(7, 65), the deterministic Rest gain the resting Confederate
units (side 0, 1000–1008/1016/1017/1019–1021) show — a cross-side analogy, since 2021 is Union — but
2021's supply did not rise (7 → 6 is a3's own −1). Two more fields of the start are inferred or stale:
- `historyStat` (`+0xd8`) = **10, inferred**: each defence adds +2 (a2 0 → 2, a4 12 → 14) and 2021 reads
  12 after a3, so 12 − 2. It matters: CR 0x1d (`48ade4`) refreshes the defender's stat9 with
  round(0.2·h) before `00464330` decides the pre-fire outcome (0 for h = 2, 2 for h = 10).
- stat9 = 63 is the after-attack-2 value and **known stale**: the boundary refreshed stat9 roster-wide
  (every unit showing the initial 90 changed), so the value at a3's start is unknown.

**Rows that are not attack-instant values** (do not tune T5–T7 against them): a2's attacker 1010
starts from its after-attack-1 row, before its move 6961 → 6960: stat9 90 is the unrefreshed initial
value (the four units that moved in that window without attacking refreshed to 73–77: 1009 77, 1011
75, 1012 76, 1013 73) and its move points were 13 minus the move. a3's attacker 1009 carries the
pre-boundary stat9 77 (its MP 13 is right: the boundary reset it). `0048aba0` steps 5–6 read A0 before
its own CR 0x1c refresh at step 7.

**Units left out of the replay.** The session's roster holds 49 units, the shipped `HARDEE1.UDT` 46:
2011 (6850), 2013 (7050) and 2025 (7251) exist only in the session. None is adjacent to any hex the four
attacks touch (the nearest, 2025, is hex distance 8 from 6958). Excluding them is safe because the
resolution path reads only the target stack, the six neighbours of the hexes involved (the retreat
search) and the attacker–defender distance; the side-wide leader scans are stubbed by `noLeaderHit`.

**T-pin open for T2b (spec T2a item 5): the +5/+5 at the turn boundary.** Which original mechanism
gives a resting unit +5/+5 without resupply: the auto-Rest sweep (`004c00b0` via `004c0070`,
orders.md §5d; port `sweepIdleUnitsForAutoRest`), whose resupply part has gates (tier, pool), or
the settling pair. T2b checks the port's sweep against the fixture under the fixed roller; until
then the replay keeps the inferred start.

**The Stage 8 W3 two-exchange decomposition is superseded** ("Validation against the owner's
5-attack oracle" above; Q7 "Oracle check"): one exchange and the fixed roller reproduce every
stat7/stat8 delta of a2–a5 exactly; two exchanges double every row.

### The replay tests (staged)

`engine/tests/melee_oracle_test.cpp` holds the visible f(N) check and three hidden replay tests
(`[.][oracle-replay-t5]`, `[.][oracle-replay-t6]`, `[.][oracle-replay]`), enabled by T5, T6 and T7.
They run the real sequence on the HARDEE1 corpus map with every unit placed from the fixture and
inject only what depends on the original's unknown stream state, through `AttackOptions::testSeam`
(`AttackTestSeam`: the raw DF then AF per shot in the faithful firing order, and no leader roll).

## Stage 16 T2b — the fixed roller ported for every caller (2026-11-21)

Raw windows: `re/export/stage16-evidence/t2b/pins/` (the `45dc00` window and the `466730`/`466870`
xrefs). Constants as in the T2a "Constants" section, reproduced from the LCG by
`t2b/lcg_check.py` before any code changed.

- **The port.** `rules/stat_roller.{h,cpp}` holds `00466b80` as one pure function of (N, p):
  `statRollSuccesses` replays the MSVC LCG from srand(0) on every call, and `rollStatDamage(current,
  n, p, mode)` applies it (floor 1 when subtracting, no ceiling when adding). `rollStatRecorded`
  (state, unit, stat, N, p, mode, source, kind, log) is the one body every caller shares: terrain
  (`00466730`/`00466870`), hot-lead (`004674e0`/`00467640`), found branch (`004671a0`/`00467340`),
  formation fatigue, and through `statFieldRecovery` the rest and dig-in recoveries
  (`004669a0`/`00466a80`) and the routed settle (`00466e40`/`00466ff0`). Each caller keeps only its
  own N. None of them draws from the game `Rng`; the remaining deviation is the reseed's knock-on on
  the CRT stream (port bound 7, [rng.md](rng.md)).
- **UNPORTED: the routed-settle N scaling** (T2b spec review S1; follow-up issue draft in the T2b
  evidence INDEX). `00466e40`/`00466ff0` scale N by m × (leader `+0x70` − 30) × 0.025 before
  calling `00466b80` mode 1: m = 2.5 at difficulty 0, else 3.0 when the rear check fires and 2.0
  otherwise. The constants are `4ea388` = 30 and `4ea390` = 0.025, at `466f05..466fb4`. The port's
  settle uses the plain recovery N, so its value is not the original's even with the fixed roller.
- **WATCH (S15-B16), two items.** (1) The difficulty-2 +15 term of p is taken as false for the
  rest, dig-in and settle recoveries too. But `0044acf0` is a unit lookup, not the combat
  opponent, so the term can fire there at difficulty 2 (within 3 hexes, `00434080`, in formation 1).
  (2) For T6: `004671a0`/`00467340` with kind ≠ 5 (the 8 kind-6 calls in the wrappers,
  `48b36f`…`48f2df`) go to **`00466cf0`, a second roller with no srand**. It enters its loop at
  `466e09` directly, so it draws from the live CRT stream, and its difficulty-2 p is
  (stat10 + stat11) × 0.5 − 20.
- **Health before org at every terrain pair.** `48afb4`/`48afc1` (defender, kind 3),
  `48b2c6`/`48b2d6` (attacker, kind 4) and `45de0a`/`45de15` (formation change, kind 2) each call
  `00466870` (health) before `00466730` (org). The port's terrain helper now records the pair in
  that order. Under the fixed roller the order changes no value, only the `DEC|` order.
- **S15-B16:** the draw-order half is moot, because no decrement draws. The difficulty-2 +15 term
  stays WATCH.
- **The formation change `0045dc00` (Q: the human toggle).** Its one caller is `44cf29`, the 'F'
  handler `0044cee0`, which serves both the human toggle and the auto-reform the attack click
  queues. After the MP debit and the remainder-1 collapse (`45dde9..45de01`) it runs
  `00466870(unit, 2)` (`45de0a`) and `00466730(unit, 2)` (`45de15`) unconditionally, **before the
  formation flip** (`45de30..45de4f`; `414c40` reads `+0xb0` at `414c93`), so the fatigue reads the
  pre-change formation's O-Form/H-Form row. On grass infantry, column→line that is 3/1, not the line
  row's 2/0. Since the T2b fix round the port rolls before the flip too. The only
  skip in the function is `[0x4ec248]` (`g_EditorMode`) at `45dcd4`, and neither pushed argument
  (`1, 0`) gates the pair. **So a human formation toggle pays the kind-2 fatigue like the
  auto-reform.** The port now applies it: `applyFormationToggle` takes a required
  `StatRollInputs`, and `BattleScreenInput::issueFormationToggle` passes the Prefs difficulty and
  the day-phase boost.
  - **Not ported; handed to T2c (coordinator ruling, 2026-11-21):** `45de1e` `push esi; call
    00467860` (the stat9 recompute, the port's `refreshUnitMorale`), and `45de26..45de2c` store
    its result at `+0x7c`. This happens after the fatigue pair, on every successful change, so the
    human toggle and the attack-time reform both get it. Window:
    `re/export/stage16-evidence/t2b/pins/45dc00-fatigue-window.txt`. Porting it means threading
    `weapons` (WEAPON.TXT, which `refreshUnitMorale` reads) into `applyFormationToggle` and
    `prepareAttackFormation` and their callers.
- **The +5/+5 at the a2/a3 turn boundary (T2a's T-pin): answered for the stats only; the resupply
  half is STILL OPEN.** Under the
  fixed roller, the port's idle auto-Rest sweep (`sweepIdleUnitsForAutoRest`, `004c00b0` via
  `004c0070`) was run on 2021 with the after-attack-2 values on the a3 board (hex 6959, full MP,
  side 1). It reads O-Rest = H-Rest = −7 there, so N = 7 and f(7, 65) = 5: 67/55 → **72/60, exactly
  the inferred a3 start** (`kA3InferredStart`). The stat half of the mechanism is therefore
  consistent with the auto-Rest sweep. **The supply half is not:** at tier Full the sweep also
  resupplies 2021 from 7 to 8 (weapon Full Supply 8, cost 167), but the dumps keep supply 7 (a3's
  own −1 takes it to 6). The gate that withheld the resupply (the side's tier `DAT_005154d4`, the
  pool, or a different mechanism) is not identified. This is the spec's "Not in this stage" row.
  The replay keeps the inferred start (probe: `t2b/probe/five-five.txt`).

## Stage 16 T2c — 00466190 term1, the 00467860 input gap, the formation-change refresh (2026-11-21)

Windows: `re/export/stage16-evidence/t2c/pins/` (`466190-full.txt`, `467860.txt`, `44aed0.txt`,
`44b8b0.txt`, `45dc00-stat9-window.txt`, `PINS.md`).

- **`00466190` both arms (PINNED).** `466193 cmp byte [0x5f3df8],0; 46619f jne 4661cb`.
  Difficulty 0: `4661ae fild [roster+0x7c]` (stat9), `4661b2 fadd [4ea368]` (210.0), `4661b8 fmul
  [4ea200]` (0.01). Difficulty 1 and 2 alike: `4661cc call 0044aed0(unit)`, `4661d9 mov eax,[eax+0x68]`
  (the block's u6 slot, clamped [1, 99] at `44b197..44b209`), `+ [roster+0x84]` (stat10), `+0x88`
  (stat11), `+0x7c` (stat9), as an integer sum; `4661fe fmul [4ea200]`. No 210 bias on that arm.
- **`00467860` (the port's `refreshUnitMorale`) matches term by term (PINNED):** round((stat7·2.5 +
  blk+0x68·1.5 + stat8·2.5 + stat10·1.5 + stat11·2.0)·0.1) (`4679a7..4679f3`; `4ea398` 2.5, `4ea258`
  1.5, `4ea1c0` 2.0, `4ea1c8` 0.1) − round((1 − men/origMen)·25) (`467a04..467a2f`, `+0xbc/+0xb8`,
  `4ea3a8` 25.0) + terrain Morale (`00414c40(...)+0x38`) + round(hist·0.2) (`46794f..467966`) + weapon
  `+0x64` (`4679b0`); clamp [1, 99]; `00475250` = ±0.5 then truncate.
- **Why the port's stat9 differs from the dumps by 1–5 (`oracle-fit/morale_check.py`):** the
  `+0x68` input, not the formula. `0044aed0` copies the unit's own leader record (`44af08..44af17`,
  roster `+0x70`), then, when roster `+0xc0` (.UDT f22, attached org id) is not 99999, copies the
  leader at `g_OrgTable[roster+0xc4].+0x68` (the attached org's commander) over it (`44af19..44af54`;
  no difficulty gate), then rescales u6/u7/u8 by the leader's health (`0044b8b0`: v·(100 +
  trunc((health − 99)/2))/100, identity at health 99). Both neighbour-echelon blends are skipped at
  difficulty 0 (`44af7e`, `44b0c7`: `cmp byte [0x5f3df8],0; je`). With the override, every one of the
  46 dump units present in HARDEE1.UDT reproduces its dumped stat9 in every refreshed dump a1–a4
  (`t2c/pins/P-b-override-check.txt`). Oracle units 2011, 2013 (attached, +0xc0 60313) and 2025
  are in the HARDEE1 dumps but not in the port's HARDEE1 roster, so the T2d [corpus] test covers
  46 of the dumps' 49 units and must say so. The port reads the own
  leader only (`leaderInfluenceValue`); porting the override needs a BattleUnit mirror of roster
  `+0xc4` (a state/save touch) — coordinator decision, recorded in the T2c evidence.
  - **What the override replaces (PINNED):** the WHOLE 40-dword leader record — `44af3f mov ecx,0x28;
    44af54 rep movsd` into the scratch block `0x5028e0`, the same straight copy as the own-leader copy
    at `44af03..44af17`. So every slot comes from the commander: u6 `+0x68`, u7 `+0x6c`, u8 `+0x70`
    and the health `+0x78` that `0044b8b0` then reads (`44af63`, called on whichever record was
    copied; `44b8b5..44b8eb` rescale `+0x70`, `+0x6c`, `+0x68` by `+0x78`). Every
    `leaderInfluenceValue` consumer (refreshUnitMorale u6; statDamageSuccessProbability's
    difficulty-2 p and the rest/dig-in cap u7; calcAttackNumber and routCheck u8) is affected.
  - **Runtime writers of roster `+0xc0/+0xc4` (PINNED, `t2c/pins/c0c4-writers-all.txt`,
    `c0c4-contexts.txt`; a full .text scan for stores with displacement 0xc0/0xc4):** load —
    `00406309` (the .UDT loader `00405ff0`, f22 case: `[ebx+0x30]`, ebx = record + 0x90; **CORRECTED (T2d):** `00406c9c`/`00406cad`, cited here before, lie in `00406960` loader_ReadWeaponTable and store weapon-record fields) and `00408c15` (`loader_ResolveRosterRefs`); **runtime —
    `0044d610` `input_ApplyLeaderAssignCommand`** (the `'C'` order, run from the command queue at
    `44be46`): `44d63b`/`44d651` set the source unit's `+0xc0`/`+0xc4` to 99999, `44d67e`/`44d68b`
    set the target unit's to the org's id and index, then it re-runs `loader_ResolveRosterRefs`;
    **`0046bc16`** (function `0046ad40` in functions.txt; the decomp shard
    `0046b2d0_ui_OrgDlgProc.c` lines 317-320 shows the same store) stores 99999 into a unit's
    `+0xc0`; **`004165ba`** (`input_HandleMapClick`, the leader-assign map click) stores
    `DAT_005072e4` into a unit's `+0xc0`. The other 0xc0/0xc4 stores are org-table pool slots
    (`433100`, `4addbe`, `[0x7d0fc4]`) or stack frames. **So the attachment changes during a battle:**
    the override needs a saved field. Coordinator ruling (2026-11-21): not ported in T2c; it is the
    binding first commit of T2d (field saved in save format v3), with the 46-unit stat9 test, the
    u7/u8 consumer test and a save/load round trip. The health rescale (`0044b8b0`, identity at the
    corpus health 99) and the difficulty != 0 neighbour blends (`44af7e..44b0a3`, `44b0c7..44b191`)
    stay recorded port bounds.
- **`0045dc00` refreshes stat9 (PORTED, T2c):** `45de1e call 00467860`, `45de26..45de2c mov
  [unit+0x7c],eax`, after the kind-2 fatigue pair and before the flip, so the terrain Morale term reads
  the pre-change formation's row. One caller (`44cf29`), so the human toggle and the attack-time
  reform both get it; `applyFormationToggle` now calls `refreshUnitMorale` there and the undo snapshot
  restores stat9.
- **`00466190` ported (T2c, owner ruling 8a):** `fireEstimateBaseTerm(state, unit, difficulty)` is
  the one base term (firePowerCore term1, 00465b50/00465df0/00465a20); difficulty is threaded once
  per entry point (`FirePowerContext::difficulty` from resolveAttack's StatRollInputs; a required
  parameter on retreatCheck/predictBreakOutcome/moraleCheck and the estimates; Prefs in the shell).
  Corroboration: BULL1's live-oracle panel (HQ 0, Evans 6, Porter 40) is reproduced exactly when the
  panel units' stat9 is the refreshed value (Porter 74); stat8 gave Porter 41.
- **Known limit (T2c):** only difficulty 0 is exercised by the grinds, the corpus tests and the
  oracle fixture; the difficulty != 0 arm of `00466190` (and its threading through resolveAttack,
  the morale checks and the estimates) is covered by unit tests only
  (`combat_firepower_test.cpp`, `[stage16][fire-terms]`). For T5-T7.


## Stage 16 task-time pins (2026-11-21)

Every T-pin the Stage 16 spec leaves to task time, settled in one pass per function from
instruction bytes (`re/export/stage15-evidence/disasm.py`, capstone, over `gamefiles/WIN95/Cwg2.exe`).
Raw windows, closure outputs and scan scripts are in `re/export/stage16-evidence/pins/` (gitignored).
Labels: **PINNED** = bytes, with addresses; **NOT ESTABLISHED** = stopped, with what a capture needs.
Each conditional is quoted as compare, jump, target and the direction taken. Pins answered before
this pass are cited, not redone: R8 for exchange 1 (T2a "Decrement call sites"), the +5/+5 (T2b),
`00466190` both arms (T2c `pins/PINS.md`), `00466590` difficulty 0 (oracle-fit F4; re-read below).
The spec's R9 is "recorded, not changed" and is not a pin.

### R1. CR 1/2/3, CR 0x1c/0x1d, `00490290`, `004aeff0`: RNG draws (Task: T5)

Method: direct-call closure from each body with the CRT treated as leaves, hits on `004df000`
(rand), `004deff0` (srand), `00466490`, `00466b80`, `00466cf0`, `00403650`; the UI entry points
(`4842c0` assert box, `483a60`, `483da0`, `483e50`, `419d10`) as leaves (`pins/R1-closures*.txt`).
Case bodies from `0x492b30` (V-melee `jt-492130.txt`; `pins/cr-cases.txt`).
- Every case exits through the shared tail `492b0a..492b2c` (two `427990` log calls, `xor eax,eax`).
- **CR 1** `492169` → `00495ea0`: closure 28 functions, no draw. **PINNED: none.**
- **CR 3** `4921ba` → `00495a90` (stub): closure 2. **PINNED: none.**
- **CR 0x1c** `492969` / **CR 0x1d** `4929de`: each calls `427990` (log), `4842c0`, `00467860`;
  `00467860`'s closure is 17 functions, no draw. `00496e00` (the CR 0x1d loop) adds only log and
  assert calls around `492130(0x1d)`. **PINNED: none.**
- **`004aeff0`** (audio_PlayUnitSfx): no draw once `419d10`/`483a60` are leaves. **PINNED: none.**
- **CR 2** `49218f` → `00496490` then `00485680`. `00485680`: no draw (only the `419d10` UI exit).
  **`00496490` and `00490290`: NOT ESTABLISHED.** Neither body calls a draw site directly
  (`490290..490310`: `0044a790(-1, D0, 0)`, `0047b510`, `0047b610`; `00496490` calls in
  `pins/cr-cases.txt`), but both call `0044a790` (input_SelectUnit), whose static closure reaches
  `rand` through the move-range recompute (`0045d5d0 → 0045e520 → 0045e900 → 0045fdf0 →
  004611b0`, a speech pick that returns at `4611b8` unless the modem flag `[0x5e069c]` is set) and,
  over-approximated, through `004b09c0` (speech) and paths into end-turn code. These are
  audio/selection-side draws of the same class as the clip draws (port bound 7). Port: draws
  nothing at these points. A capture would read the CRT seed `[0x4ffe3c]` immediately before
  `48ad13` and after `48ad3c` in one melee (non-modem game): equal seeds settle "none".

### R2. `00462700` draws nothing (Task: T5) — PINNED

Closure 15 functions; the only hit is the assert via `00475180`. No `rand`, no srand.

### R3. The defenders' volley leader flag (Task: T5) — PINNED

`00462a60(unit, sev, side, arg4, arg5, &acc)` calls the leader roll `00462b80` only when arg4 is 0
or 99999: `462b46 test ecx,ecx; je 462b53` (0 → roll), `462b4f cmp ecx,0x1869f; jne 462b6b`
(other values → no roll, returns 99999). Arg4 at the defenders' volley is a register:
- `0048aba0` ex. 1: `esi` ← 0 at `48ae1c` (before the loop), ← 1 at `48af24` when `00462a60`
  returned ≠ 99999 (`48af1c cmp ebp,0x1869f; je 48af54` not taken). Never reset inside the loop.
- `0048c510` ex. 1: `ebx` ← 0 at `48ca9f`, ← 1 at `48cba7` on a hit.
- Exchange 2: `48b9ab`/`48babd` and `48d6bc`/`48d7ce` (R7 below).
- Attacker's volley: literal `push 0x1869f` (`48b1e7`, `48c94e`, `48bdc9`, `48d56a`): always rolls.
So the first shot rolls; after the first leader hit the remaining shots of that volley do not. The
same register selects the `00403650(A0, tgt, 6)` clip after the loop (`48af64 test esi,esi; je`).
Port today: `applyCasualtySeverity`'s `arrivalHexOrSentinel` (0/99999 roll) has these semantics.

### R4. Zero-men slots in exchange 1 (Task: T5) — PINNED: no skip

Every exchange-1 loop in both wrappers is bounded only by `i < [0x519e78]` (DF `48adae..48add5`,
`00464330` `48adf9..48ae1a`, defenders' volley `48ae31..48af5e`, terrain `48afaf..48b001`,
attacker's volley `48b0ff..48b267`; `0048c510` `48c71f..48cc90`). A scan of both exchange-1
windows finds no `+0xbc` operand and no `00475180` call (`pins/ex1-*.txt`). `004654d0` draws
before any men test (T1 Q3). `00462a60` on a 0-men victim removes 0 (`00475180` returns 0 when
`+0xbc` ≤ 0, `475232..475246`) but still calls `00462b80` (a draw). Exchange 2 likewise (R7).

### R5. `004671a0` kind 6 and `00466cf0` (Task: T6) — PINNED

`004671a0(unit, role, kind)` (`pins/raw-4671a0.txt`):
- `414c40(unit, cell(unit))` terrain record; `467262 cmp [esp+0x1c],0; je 46726e`: role ≠ 0 →
  record `+0x58` (H-Attack), role 0 → `+0x60` (**H-Defend**). Absolute value (`467271..467274`).
- `46728a test ebx,ebx; jle 467295`: value > 0 → + `00466610` (day-phase boost).
- `467295 cmp [esp+0x20],5; jne 4672c3`: kind 5 → N = round(v × 0.5), `00466b80(unit, N, 1)`
  (the fixed roller). **Any other kind → N = round(v) = v (no halving), `00466cf0(unit, N, 0)`.**
- Result subtracted from **stat8 `+0x78`** (`4672fa`), floor 1 (`467307 cmp [eax],1; jge`).
- All 7 kind-6 sites pass role 0: `48b36f`, `48ccf4`, `48e3fa`, `48f1b2`, `48f2df` (`push 0`),
  `48bf58` (`edi` = 0 from `48bee2`), `48d90f` (`ebx` = 0 from `48d89d`). So kind 6 = H-Defend
  health roll of the routed unit's own hex.

`00466cf0(unit, N, flag)` (`pins/raw-466cf0.txt`): p = 65 at difficulty 0 (`466d40 mov ebx,0x41`),
50 at difficulty 1 (`466d4b cmp byte [0x5f3df8],1; jne`), at difficulty 2 p = round((stat10 +
stat11) × 0.5) − 20 + (15 when flag ≠ 0 and the `0044acf0` unit is within 3 hexes in formation 1;
flag is 0 here). **No srand**: the loop `466e13..466e26` draws N values from the live CRT stream
(`rand() % 100 < p`, `466e20 cmp edx,ebx; jge` = strict) and returns the count; N = 0 draws nothing.
This is not the fixed roller (T2b WATCH item 2 agrees). In `0048aba0` ex. 1 the last reseed before
the first kind-6 call is the attacker's terrain pair `00466730(A0,4)` (`48b2d6`), so its draws
continue a fixed stream position, the same class as port bound 7 (draws in between not enumerated).

Port needs (T6): stat8 −= successes of N live draws from the game `Rng` at p, floor 1, with N =
|H-Defend of the unit's hex| + boost (when > 0). The spec's "Fixed roller" list and its RNG section
(kind-6 "rolls … listed for the original's order only") are wrong for kind 6: it draws N times.

### R6, R7, R8 (exchange 2), B11 list (Task: T8)

See "R7. Exchange 2" below (re-derivation of T1 Q8; no row of Q8 is wrong).

### Rounding of scaled amounts (Task: T5, T8) — PINNED

Every scaling of a firepower amount is followed by `call 00475250` on the product before the next
scaling or use; no bare `fistp`/`_ftol`. Exchange 1: `0048aba0` DO ×0.25 `48ae3e/48ae47`, ×1/6
`48ae5c/48ae65`; AF ×0.5 `48b071/48b07a`, ×0.25 `48b098/48b0a1`, ×1/6 `48b0bf/48b0c8`; split ×1.5
`48b127/48b130`, ×0.5 `48b168/48b171`. `0048c510`: `48c7eb/48c7f4`, `48c812/48c81b`, `48c839/48c842`,
`48c89d/48c8a6`, `48c8de/48c8e7`, `48cac1/48caca`, `48cadf/48cae8`. Exchange 2: R7. `00475250`:
`475252 fcomp` against 0; x ≥ 0 → +0.5, else −0.5, then `_ftol` (truncate): round half away from
zero (`pins/raw-475250.txt`). AF is rounded after each successive factor (×0.5, then ×0.25 …).
One defender: the attacker's amount is the scaled AF itself (`48b194` pushes `edi`).

### The leader roll's rear argument (Task: T5) — PINNED: never set in melee

`00462a60` passes its **fifth** argument through as `00462b80`'s third (`462b53 mov eax,[esp+0x34]`
= arg5; pushes `462b5f..462b62` = unit, severity, arg5). `00462b80` adds 0.05 (`[0x4ea290]`) to the
chance only when that argument is non-zero (`462bda cmp [esp+0x28],0; je 462c00`). Chance =
round(100 × [sev × (3·eff + 1500)/6000 (+0.05)] × (0.5 when the victim unit's class is 4, `462c00 cmp
ecx,4`)); hit when chance > `rand()%100` (`462c36 cmp [esp+0x10],edx; jg 462c49`), or when
`[0x519e90]` ≠ 0 (`462c3c`). Arg5 at all 11 call
sites (`pins/leader-arg-sites.txt`): **0 at all 8 melee sites** (`48aed3`, `48b1e3`, `48ba6c`,
`48bdc5`, `48c94a`, `48cb56`, `48d566`, `48d77d`), 0 in the counter-battery block (`48f036`), `ebx`
in `0048e740`'s forward loop (`48ec5a`), and **1 at `0048dee0`'s forward shot (`48e26a`)**.
Port today: `combat.cpp` passes `result.rearAttack` to the forward shot's leader roll, and
`rollLeaderCasualty` adds 0.05 (`leader_replacement.cpp:335`). Port needs: rearAttack = false at
every melee shot (the +0.05 on rear melee goes).

### B10 (1). Ownership at the advance (Task: T7) — PINNED: ownership yes, VP no

The hex owner byte is cell `+0x3c` (`state_ExecuteMoveOrder` writes `[idx*8+0x63637c]` at
`45c7b1`/`45c951`, the stored `esi` loaded from the mover's `+0xb4` at `45c79a`; port
`BattleState::vpOwner`). The VP award is `0044cfa0` (`'E'` command; writes
`0x4ec1a4`, `0x7d0fb0` at `44d02b`/`44d045`), built only by `45caf3 call 0044c260` in the move
executor. The advance site calls `00497550(A0, target)` (`48b623`/`48cfbb`), `00467c80` (hist 0xc,
0x13), and the tail calls `0040c920(target)`.
- `00497550` (`pins/raw-497550.txt`) writes `+0x8c/+0x90/+0x94`, then `4975c5 call 00412950(col,
  row, roster, 0x604d30, [0x7d05c4])`.
- **`00412950` rebuilds the cell and, for every roster unit with `+0x8c == cell` and `+0x98 == 0`,
  stores that unit's side `+0xb4` into the owner byte: `412b1a mov eax,[edi+0x28]` (`edi` = record
  + 0x8c, so `+0xb4`), `412b1d mov [esi+0x63637c],eax`** (`pins/raw-412950.txt`). An empty cell
  keeps its owner (the store is inside the occupant loop `412ab1..412b30`).
- Closures of `00497550`, `00467c80`, `0040c920` (UI leaves; `pins/advance-closures.txt`): no call
  of `0045c1e0`, `0044c260` or `0044cfa0`; the only write to `0x63637c` is `412b1d`; no write to
  `0x4ec1a4/a8`, `0x7d0fb0/b4`.

So **the capture sets the target hex's owner to the attacker's side and awards no VP**. Port needs:
the advance sets `vpOwner[target] = attacker.side` without `awardVp`.
This contradicts spec B10 / engineering decision 10 ("no ownership write"). The same rebuild runs
for every `00497550` placement (retreat destinations from `00498be0`, the `00498990` re-place and
relocation) and for `004974c0`'s old-cell rebuild, so each such destination takes its occupant's
side; whether the port's retreat moves do this was not checked (decision for the coordinator).

### B10 (2). A defender at 0 men and the capture test (Task: T7) — PINNED: counted

The gate reads cell `+0x60` (`48b5ea`, `48cf82`). Its writers (`pins/writers-cell60.txt`):
`00412950` (zeroes `412a97`, counts `412b14` every roster unit on the hex with `+0x98 == 0`, no
men test), `00406450` (loader), and the move executor's `45d4c4`/`45d5c3`. `00462a60` only
subtracts men (`462acb`). `0046c670` (the only deletion) is called by the wrappers only in their
tails, after the gate (`48b7e4`, `48b869`, `48c3dd`, `48c462`, `48d185`, `48d20a`, `48dd9b`,
`48de20`), and before the gate only inside `00497760` (a trapped rout, `497832`). So a 0-men
defender stays in the cell and **is counted** unless its own outcome moved it: with DO = 0 it goes
to `00463f20` (its strength ratio uses `00475180` = 0), with DO ≠ 0 to `00498be0`. Port: the
eviction at 0 men (port bound 4) makes such a hex capturable when the original's is not; spec
bound 4 is confirmed as stated.

### B9. Stack order on re-place (Task: T7) — PINNED: re-place in roster order

`00497550` → `00412950` rebuilds the destination cell's occupant lists (`+0x50` roster indices at
`412af8`, `+0x58` ids at `412b0d`) in roster order. Two readers of that order: the dispatch reads
the first occupant `48ac73 mov ecx,[eax*8+0x636390]` (cell `+0x50`[0]) for `00463840`, and setup
`495f71..495fc0` walks the occupants in order, placing each in slot 0 unless its UNITTYPE `+0x34`
== 2 with two occupants (slot 1; `495fa1 cmp eax,2; jne 495fb6`, `495fa6 cmp [0x519e78],2`), so when
neither unit is stack type 2 the later occupant overwrites D0. Port needs: after a re-place (and
the capture), order the destination's occupants by roster (unit) index.

### `0046c670` tallies (Task: T7) — PINNED: none

`0046c670` (`pins/raw-46c670.txt`): clears the attached org's `+0xd0` (`46c6dd`), copies the record
to `0x7d0be0` (`46c70a`), shifts the roster down (`46c73f`), `dec [0x7d0bd8]`, then `004a7890`,
`00408b70`, `00412b90` (rebuild every cell), `00449cb0`, `004c08b0(side, 1)`. No write to the
casualty tallies (`0x6026bc/c0`, `0x7d0f70..0x7d0f9c`) or VP cells in it or in those callees'
closures (UI and `004bf710` as leaves; `pins/cl-*.txt`). The men of a deleted unit are not
tallied. (The trapped paths tally before deleting: `00498be0` `498d4b`/`498dbd`, `00497760`
`497be8`/`497c03`, into `0x7d0f90/98`.)

### `00462190` weights for odd slot values (Task: T7) — PINNED: weight 0

Attacker slots (`462322..46238c`, over `[0x519e7c]` slots): three independent equality tests,
`cmp [ebp],1; jne` → −round(men × 0.1), `cmp [ebp],2; jne` → −round(men × 0.15), `cmp [ebp],5;
jne` → −round(men × 0.2). Defender slots (`4623a4..46240e`): ==1 → +round(men × 0.2), ==2 → ×0.3,
==5 → ×0.4 (constants `0x4ea1c8..0x4ea1e8`). The second half (`46257c..462668`, the other side's
credit) repeats the tests with the roles swapped: defender slots −0.1/−0.15/−0.2, attacker slots
+0.2/+0.3/+0.4, again only `== 1/2/5`. In both halves any other value (0, 3, 4, 6+, a men count from the
`48cd74` quirk) adds nothing. Note the attacker loop includes A1's slot `0x519e4c` when
`[0x519e7c]` = 2.

### Local battle notices (#228)

`00483e50` decides who sees a notice before opening it. In local hotseat
all audiences show (`483f81..483fe7`). In computer games, `004c0a10` reads
autoplay for the acting half. The display branches are `483ec9..483efd`
for 2, `483f14..483f1e` for 1 and `483f35..483f7a` for 0 and 3.

| Audience | Human half | Computer half | Queued notices |
|---|---|---|---|
| 0 | Yes | No | Arrivals (`4c062d`), handover (`4bfe98`), refusal via `004b55a0` |
| 1 | Yes | Yes | Leader casualties `0x78` (`00462cf0`, strings 14..17) |
| 2 | No | Yes | Desertion of the viewer's defender (#181), flight notices tagged 2, `0x67` for the non-acting side's leader (#48) |
| 3 | Yes | No | Defender retreat and surrender (`00498be0`), other desertion, attacker withdrawal (`00498990`), flight notices tagged 3, `0x67` for the acting side's leader (#48) |

`00497760` tags 255 as 3, 167 as 2 and 257 by side (`4977f9`, `497ba6`,
`497e58..497e8f`, Stage 44 flight pins §5). A retry arrival at the end
of a half belongs to the side before the flip (`4bf72d`). An arrival
after the sweep belongs to the incoming side (`004c02d0`). Filtering
before enqueueing preserves that distinction. The AI waits for any box
that remains. The report table follows its own `0048f7a0` preference.

### `00483e50` audience 3 (Task: T4) — PINNED: not shown to the human during an AI attack

`00483e50(msg, audience, …)` (`pins/raw-483e50.txt`); `ebp` = show the box, `ebx` = AI answers.
In an AI game (`00486e00` true): AI's turn (`004c0a10` ≠ 0) and audience 3 (`483f55 cmp edi,3;
jne`) → `ebx` = 1, no display; human's turn → `483f64..483f7a` → `ebp` = 1, shown. With `ebp` = 0
and `ebx` = 1 the box goes to `00477660(0x66)` (`4841e7`), which returns 1 at `4776bc` (no draw,
no UI). Not an AI game: no modem flag (`[0x5e069c]` = 0) → always shown (`483fe7`); modem → shown
only on the acting player's machine (`483fa2..483fb6`). So the order-time notice (`00483e50(0x66,
3, …)`) is shown to a human attacker only. Port needs: no notice on AI attacks (owner ruling 6's
fallback is not needed).

Ranged ladder `DAT_004f9ed4` (B1, T4): `00490430` writes it at entry from the attacker's own hex
(`490502 mov ecx,[ecx+0x8c]`, `490509 mov [0x4f9ed4],ecx`; all refs `pins/refs-4f9ed4.txt`). PINNED.

### `+0xcc` writers, reset, `00461fd0`, `00466590` arms (Task: T2d) — PINNED

- **Writers** (`pins/writes-0xcc-all.txt`): the six wrapper tails `inc [rec+0xcc]` (`48b78f`,
  `48c388`, `48d12d`, `48dd42`, `48e5de`, `48f5ac`), each behind `00461fd0(D[i], A0) != 0`
  (pushes `push A0; push D`, e.g. `48b773/48b774`); `492445` in CR 0xe (dead: reached only from
  CR 6, never dispatched); the loaders `00406ccf`, `004076ae` (not walked); the reset `4c09c0`.
- **Reset**: `state_ResetUnitsForNewTurn` `004c0970` zeroes `+0xcc` (`4c09c0`) for **every**
  roster unit, both sides, at each half start (the loop `4c0987..4c09e9` has no side test; it also
  clears `+0xf0` bits, refills MP `+0xa0`, zeroes `+0xa4..+0xa9`). Callers `42af9a`, `4c02f0`.
- **`00461fd0(D, A)`** (`pins/raw-461fd0.txt`) returns 1 when: (a) class(D) ∈ {1, 5} and class(A)
  ∈ {1, 5} (`46207a..462094`), eff(A) ≠ 0 (else 0), and eff(D)/eff(A) ≤ 2.0 (`4620cf fcomp
  [0x4ea1c0]; test ah,0x41; je 4620e9`: > 2 falls on); else (b) D's weapon Range ≥ 2 (`4620e9 cmp
  ebp,2; jl 462150`), class(A) ≠ 3 (else 0), eff(A) ≠ 0 (else 0), ratio ≤ 2.0; else (c) class(D) ∈
  {2, 3, 4, 6} (`462150..46216e`). eff = `00475180`. It does not test the attack type: an
  infantry/cavalry pair counts in a ranged wrapper too. The dumps' a1 (artillery on infantry 2021)
  fails (a) on class(A) and (c) on class(D) 1: consistent.
- **`00466590(unit)`** (`pins/raw-466590.txt`): c = min(`+0xcc`, 3) (`4665ac cmp esi,3; jle`).
  Difficulty 0 (`4665b6 cmp byte [0x5f3df8],0; je 4665ed`) → 1 − 0.25c. Difficulty ≠ 0: `004756e0(unit)`
  ≠ 0 → 1 − 0.125c (`4665d4 fmul [0x4ea378]` = −0.125), else 1 − 0.25c. `004756e0` = "the unit's
  side is the computer's": 0 when `[0x4f2784]` > 1 (`4756e0 cmp; jle`; meaning not pinned); else
  1 when side == current player and AI turn, or side ≠ current player and not AI turn.
- Callers of `00466590` pass the **shooter**: `4655e4` in F (`ebx` = arg1), `465902` in H (`edi` =
  arg1), and `46611f` (not walked; the fire-estimate family). So term5 is in both formulas.
Port needs: increment at each tail with `00461fd0`'s test (ranged tails included); reset every
unit's count at every half start. The port's `resetUnitsForNewTurn` (`turn.cpp:21`) filters on
`currentSide`; the original does not (see "Out of scope").

### R7. Exchange 2, both wrappers, re-derived (Task: T8)

Windows: `pins/ex2-48aba0.txt` (`48b6c2..48c50b`), `pins/ex2-48c510.txt` (`48d03b..48deca`),
`pins/gate1-48aba0.txt`, `pins/gate1-48c510.txt`, `pins/raw-465830.txt`. Notation: H(a, b, p3, p4) =
`00465830`; "unflagged" = out flag `[0x519e80+4i]` == 0; slot arrays as in T1 Q1. Every Q8 row was
re-read at its address. CONFIRMED = Q8 holds. ADDED = a step Q8 left out. CORRECTED = Q8 was wrong.
No row of Q8 is wrong. The additions are below.

**`0048aba0`, entered at `48b6de je 48b913` (L == 0)**

| # | Step (address) | Status |
|---|---|---|
| 1 | `48b922 00497550(A0, [0x519e74])` re-place | CONFIRMED |
| 2 | DF[i] = H(D[i], A0, 1, 1) → `0x519e60+4i` (`48b94a`, store `48b952`), unflagged only (`48b937 cmp [esi],0; jne 48b955` skips flagged) | CONFIRMED |
| 3 | `48b96e 00496e00(0x1d, −1, 0, −1.0)` (CR 0x1d) | CONFIRMED |
| 4 | DO[i] = `00464330(D[i], A0, 1)` (`48b994`, store `48b99c`), unflagged only (`48b983 cmp [edi],0; jne 48b99f`) | CONFIRMED |
| 5 | Defenders' volley `48b9c0..48baf7`, unflagged only (`48b9c0 cmp [ebx+0x20],0; jne 48baed`). amount = DF; DO = 1 → round(DF × 0.25) (`48b9ca cmp [ebx−0x20],1; jne 48b9ea`, `48b9e0 call 00475250`); DO = 2 → round(DF × 1/6) (`48b9ea cmp …,2; jne 48ba08`, `48b9fe call 00475250`). Clip `48ba14 00403650(D[i], tgt, 9)`. `48ba2f 00462700(A0, D[i], amount, [0x519e48+4i], 1, 0)` (for i = 1 it reads `0x519e4c`, as in exchange 1). frac > 0.1 (`48ba34 fcom [0x4ea488]`; `48ba43 test ah,0x41; jne 48ba5f`) → `004b7ec0(A0, tgt, 0)`. `48ba7a 00462a60(A0, frac, 1, esi, 0, &0x519e58)`. Hot-lead `48ba95 004674e0(A0, frac)`, then `48baad 00467640(A0, frac)`. | CONFIRMED; ADDED detail |
| 6 | Leader flag `esi`: 0 at `48b9ab`; ← 1 at `48babd` when `00462a60` returns ≠ 99999 (`48bab5 cmp ebp,0x1869f; je 48baed`). After the loop, `esi` ≠ 0 → `48bb10 00403650(A0, tgt, 6)`. | ADDED |
| 7 | `48bb33` CR 0x1c(A0) | ADDED |
| 8 | Per unflagged defender (`48bb48 cmp [edi+0x50],ebx; jne 48bb8c`): `48bb52 00466870(D,3)`, `48bb5f 00466730(D,3)`, supply −1 if > 0 (`48bb7e test; jle 48bb85; dec`). DO == 0 → all-broken `esi` ← 0 (`48bb85 cmp [edi+0x10],ebx; jne`; `esi` = 1 at `48bb2b`). **No out-flag write in this loop**, so a defender that exchange 2's `00464330` broke stays unflagged. | CONFIRMED; ADDED (no flag write) |
| 9 | Ratchet only when `esi` == 0 (`48bb98 test esi,esi; jne 48bbd3`): `48bba9 00464760(A0, D0)`; `48bbb1 cmp eax,[0x519e48]; jl 48bbd3`; `48bbce` AO ← `00464760(A0, D0)` again | CONFIRMED |
| 10 | AF = H(A0, D0, 0, 1) (`48bbe4`, store `48bbf4 0x519e68`). ×1.25 when class(A0) = 5 (`48bc1a cmp [type+0x2c],5; jne 48bc48`) and `+0xb0` == 0 (`48bc21 cmp; jne 48bc48`); ×0.5 when `esi` ≠ 0 (`48bc48 test; je 48bc6a`); ×0.25 when AO = 1 (`48bc6a cmp; jne`); ×1/6 when AO = 2 (`48bc91 cmp; jne`). The four multiplications are sequential and each result goes through `00475250` (round) before the next. | CONFIRMED; ADDED rounding |
| 11 | Clip `48bcc9 00403650(A0, tgt, 5)`; local `[esp+0x24]` ← 0 (`48bcce`, three pushes outstanding) | ADDED |
| 12 | Attacker's volley `48bcea..48be49`, unflagged only (`48bcea cmp [ebx+0x50],0; jne 48be3f`). n = 2: D0 gets round(AF × 1.5) (`48bd18`, `48bd21 00475250`); D1 gets round(AF × 0.5) (`48bd59`, `48bd62`). n = 1: AF. `48bd89 00462700(D[i], A0, amount, DO[i], 0, 0)`. **Result stored for every slot** (`48bd8e fstp [esp+0x28]`, then `fld`/`fcomp`): **no `48b188`-style quirk in exchange 2.** `48bdd3 00462a60(D[i], frac, 0, 99999, 0, &0x519e50+4i)`. Hot-lead `48bdea 004674e0(D[i])`, then `48bdff 00467640(D[i])`. A leader hit sets `[esp+0x24]` ← 1 (`48be1a`). After the loop, that flag → `48be65 00403650(D0, tgt, 6)`. | CONFIRMED; ADDED (no quirk) |
| 13 | CR 0x1c for **every** slot (`48be7c..48be9e`, no flag test) | ADDED |
| 14 | `48bea8 00466870(A0,4)`, `48beb8 00466730(A0,4)`, attacker supply −1 if > 0 (`48bed9..48bee0`) | CONFIRMED (Q8 listed only the −1) |
| 15 | Only when AO == 0 (`48bee4 cmp [0x519e48],edi; jne 48bf98`) and the defender is unflagged (`48bf08 cmp [ebx+0x50],edi; jne`): `48bf16 00463df0(D[i], A0)` ≠ 0 (`48bf1e test; je 48bf88`) → DO ← 2 (`48bf23`), stat7 ← 1 (`48bf34`), `004b7ec0(D0, tgt, 0)` (`48bf42` loads `[0x519e30]`), `48bf58 004671a0(D[i], 0, 6)`, then `hist 4` and `hist 5` | CONFIRMED |
| 16 | AO ≠ 0 (`48bf9a cmp; je 48c0a6`) → L ← 2 (`48bfa6`). AO == 2 (`48bfae cmp; jne 48c05a`) → formation ← 0 (`48bfcd`), `+0xac` ← `[0x519e48]` (`48bff6`), `48c006` CR 0x18 `(0x18, A0, 9, −1, 0, −1.0)`, `hist 8`, `hist 9` for unflagged defenders. Otherwise `hist 6`, and `hist 7` for unflagged defenders. | CONFIRMED |
| 17 | `48c0c0 004974c0(A0)` (lift) | CONFIRMED |
| 18 | Defender resolution for unflagged defenders (`48c0d9 cmp [ebx+0x50],ebp; jne 48c1c3`): DO == 0 (`48c0e2 cmp; jne 48c0fb`) → `48c0f0 00463f20` → DO. DO == 2 → formation 0 (`48c121`), `+0xac` ← DO (`48c15c`). DO ≠ 0 → `48c194 00498be0(D, 0, 1)`. Then DO == 2 (`48c19c cmp; jne`) → `48c1a6 00497760(D, 0)`. | CONFIRMED |
| 19 | Second gate. `48c1d3 cmp AO,0; jne 48c2a7` forces. `48c1f7 cmp [cell+0x60],0; jne 48c297`. Capture: `+0xd0` ← 0, `48c230 00497550(A0, [0x602694])`, L ← 1, `hist 0xc`, cell `+0x40 + +0x44` ≠ 0 → `hist 0x13`. `48c297 cmp AO,0; jne 48c2a7`; `48c2a0 cmp L,0; jne 48c2c6`; `48c2a7` L ← 2 and `hist 0xa`; `48c2c6 cmp L,2; jne 48c2d7` → `48c2cf 00498990(0)`. No exchange-3 test. | CONFIRMED |
| 20 | Tail `48c2d7..`: `00404260`; L == 1 → `0040c920(tgt)`; `0045a7b0`; `00462190(0)`; `0048f7a0`; `48c31f 00496e00(0x1d, 1, 0, −1.0)`; `48c33c` CR 0x1c(A0). Then every slot whose id ≠ −1 (`48c361 cmp eax,−1; je`; **no flag test**): `00461fd0` → `+0xcc`++, `+0xd4` += 2 capped at 40, `+0xac` == 5 → `48c3dd 0046c670`. Then A0: `+0xd4` += 2 capped at 40, `+0xac` == 5 → `48c462 0046c670`. | CONFIRMED; ADDED the CR 0x1d / 0x1c calls |

**`0048c510`, entered at `48d076 je 48d2b4` (L == 0)**

| # | Step (address) | Status |
|---|---|---|
| 1 | `48d2c1 00497550(A0, [0x519e74])` | CONFIRMED |
| 2 | `48d2d6 00496e00(0x1d, −1, 0, −1.0)`; DO[i] = `00464330(D[i], A0, 1)` (`48d2fc`, store `48d304`), unflagged only (`48d2eb cmp [edi],0; jne 48d307`). **No DF computed here.** | CONFIRMED |
| 3 | All-broken `edi` (1 at `48d31a`) over **all** slots `0x519e40..` (`48d32c cmp [eax],0; jne`, no flag test). This is equivalent to "unflagged only", because a flagged slot holds its non-zero exchange-1 outcome. | CONFIRMED |
| 4 | Ratchet when `edi` == 0 (`48d339 test; jne 48d374`): `48d34a`; `48d352 cmp; jl`; store `48d36f` | CONFIRMED |
| 5 | AF = H(A0, D0, **1**, 1) (`48d385`, store `48d395`). ×1.25 (`48d3bb cmp …,5`, `48d3c2 cmp +0xb0,0`), ×0.5 (`48d3e9`), ×0.25 / ×1/6 (`48d40b`, `48d432`). Each step goes through `00475250`. | CONFIRMED |
| 6 | Clip `48d46a 00403650(A0, tgt, 5)`. Attacker's volley first, `48d48b..48d5ea`, unflagged only (`48d48b cmp [ebx+0x50],0; jne`). 1.5 / 0.5 split, each rounded with `00475250` (`48d4c2`, `48d503`). Every slot's result is stored (`48d52f fstp`): no quirk. `48d574 00462a60(D[i], frac, 0, 99999, 0, &0x519e50+4i)`. Hot-lead `48d58b 004674e0(D[i])`, then `48d5a0 00467640(D[i])`. A leader hit → `48d606 00403650(D0, tgt, 6)`. | CONFIRMED; ADDED |
| 7 | CR 0x1c for every slot (`48d61d..48d63f`, no flag test) | ADDED |
| 8 | `48d649 00466870(A0,4)`, `48d659 00466730(A0,4)`, attacker supply −1 (`48d673..48d681`), between the volleys | CONFIRMED (adds the terrain pair) |
| 9 | DF[i] = H(D[i], A0, 1, 1) (`48d6a5`, store `48d6ad`), unflagged only (`48d692 cmp [esi],0; jne`), **from post-casualty strength** | CONFIRMED |
| 10 | Defenders' volley `48d6d1..48d808`, unflagged only. DO scaling with `00475250` (`48d6f1`, `48d70f`). Clip `48d725 00403650(D[i], tgt, 9)`. `48d740 00462700(A0, D[i], amount, [0x519e48+4i], 1, 0)`. `48d78b 00462a60(A0, frac, 1, edi, 0, &0x519e58)`, with leader flag `edi` 0 at `48d6bc` and ← 1 at `48d7ce` on a hit. Hot-lead `48d7a6 004674e0(A0)`, then `48d7be 00467640(A0)`. A hit → `48d821 00403650(A0, tgt, 6)`. | CONFIRMED; ADDED |
| 11 | `48d83f` CR 0x1c(A0) | ADDED |
| 12 | Unflagged defenders (`48d854`): `48d85e 00466870(D,3)`, `48d86b 00466730(D,3)`, supply −1 (`48d881..48d88f`). No all-broken update and no flag write. | CONFIRMED |
| 13 | AO == 0 (`48d89f cmp; jne 48d951`), unflagged (`48d8c3`): `48d8d1 00463df0` → DO ← 2 (`48d8de`), stat7 ← 1 (`48d8ef`), `004b7ec0(D[i], tgt, 0)` (loop unit, `48d8fd`), `48d90f 004671a0(D[i], 0, 6)`, `hist 5`, `hist 4` | CONFIRMED |
| 14 | AO ≠ 0 → L ← 2 (`48d95f`). AO == 2 → formation 0 (`48d986`), `+0xac` ← `[0x519e48]` (`48d9ad`, **not indexed**: no `48cd74` quirk in exchange 2), `hist 8`, `hist 9` for unflagged defenders. No CR 0x18. | CONFIRMED |
| 15 | Lift `48da60`. Unflagged resolution: `48da90 00463f20`, `48dabc` formation 0, `48dafc +0xac`, `48db35 00498be0(D,0,1)`, `48db47 00497760(D,0)` | CONFIRMED |
| 16 | Second gate. `48db75 cmp AO,0; jne 48dc4e`. `48db99 cmp [cell+0x60],0; jne 48dc3e`. Capture `48dbd2 00497550(A0,[0x602694])`, L ← 1, `hist 0xc` / `0x13`. `48dc3e cmp AO,0; jne 48dc4e`; `48dc47 cmp L,0; jne 48dc56`; `48dc4e` L ← 2; `48dc56 cmp L,2; jne 48dc7e` → `hist 0xa`, `48dc76 00498990(0)`. `48dc7e cmp L,0; je 48deca` is dead: L ∈ {1, 2} here. | CONFIRMED |
| 17 | Tail: `00496e00(0x1d,1,0,−1.0)` (`48dcd1`), CR 0x1c(A0) (`48dcec`). The defender loop **skips flagged slots** (`48dd0a cmp [ebp+0x50],ebx; jne 48dda3`) and ids of −1 (`48dd16`): `00461fd0` → `+0xcc`++, `+0xd4` += 2 capped at 40, `+0xac` == 5 → `48dd9b 0046c670`. Then A0: `48de20`. | CONFIRMED |

### R6. Which argument of `00465830` gates its draw (Task: T8) — PINNED

The frame is `sub esp,0x34` plus four pushes, so arg1 is at `[esp+0x48]` and arg4 at `[esp+0x54]`.
`46594b cmp dword [esp+0x54],0; je 46595b` skips `465952 call 00466490`, so **arg 4 gates the draw**.
When it is skipped, the random factor is the 1.0 stored at entry (`46583b`, frame `+0x1c`). Arg 3
(`[esp+0x50]`, `465967 cmp; je 4659cb`) gates the scale-down block: ×0.1 when the weapon range is > 1
and the formation is 0 (`465986`/`465990`), ×1/3 for class 1 or 2 in formation 0 (`4659a8..4659c5`). The
result is rounded with `00475250` and capped at 9900 (`4659fe cmp eax,0x26ac`). Other terms seen in
passing: class 5 in formation 1 multiplies men by round(men × 0.8) (`465919..465949`), and supply 0
gives ×1/6 (`4659d4`).

| H call | Args (arg1, arg2, p3, p4) | Draws |
|---|---|---|
| `48b94a` (0048aba0, DF) | D[i], A0, 1, 1 | one per unflagged defender |
| `48bbe4` (0048aba0, AF) | A0, D0, 0, 1 | one |
| `48d385` (0048c510, AF) | A0, D0, 1, 1 | one |
| `48d6a5` (0048c510, DF) | D[i], A0, 1, 1 | one per unflagged defender |

"One" means the direct `00466490` site. The draw-free status of H's other callees (`00466190`,
`00466220`, `00466350`, `004664c0`, `00466590`, `00475180`) was not closure-proven, because a
static closure from `00475180` escapes into the UI/assert tree. This is the same standing as F's
"one draw" in T1 Q3.

### R8. Pair order at the exchange-2 sites (Task: T8) — PINNED

Health then org at every pair. Each hot-lead pair uses the victim and that shot's stored fraction.
- `0048aba0`: hot-lead on A0 `48ba95`/`48baad` (per defender shot); terrain (D[i], 3)
  `48bb52`/`48bb5f`; hot-lead on D[i] `48bdea`/`48bdff`; terrain (A0, 4) `48bea8`/`48beb8`; on a rout,
  `004671a0(D[i], 0, 6)` `48bf58`.
- `0048c510`: hot-lead on D[i] `48d58b`/`48d5a0`; terrain (A0, 4) `48d649`/`48d659`; hot-lead on A0
  `48d7a6`/`48d7be`; terrain (D[i], 3) `48d85e`/`48d86b`; on a rout, `004671a0(D[i], 0, 6)` `48d90f`.

### B11 list (Task: T8)

- **Which defenders exchange 2's `00464330` covers — PINNED: unflagged only** (`48b983`,
  `48d2eb`). Out flags are written only by exchange 1 (`48aff0`, `48c76e`). Exchange 2 writes none,
  so every exchange-2 "unflagged" filter means "not broken pre-fire in exchange 1". A defender broken
  in exchange 1 by `00463df0`/`00463f20`, or by exchange 2's `00464330`, is still processed.
- **No reset between exchanges — PINNED.** Between the exchange-1 gate and the exchange-2 volleys
  (`gate1-*.txt`, `48b913..48b9c0`, `48d2b4..48d48b`) the only slot-array writes are DF (unflagged),
  DO (unflagged), AO and AF. The men-lost accumulators `0x519e50..0x519e5c` keep their exchange-1
  totals, and exchange 2's `00462a60` calls add to them. The out flags keep exchange 1's values. A
  flagged defender's DF slot keeps its exchange-1 value, unused.
- **`0048c510`'s exchange-1 tail does NOT skip flagged defenders — PINNED.** The loop at `48d0fe`
  tests only id == −1 (`48d101 cmp eax,−1; je 48d18d`). Only its exchange-2 tail skips them
  (`48dd0a`). `0048aba0`'s tails skip neither (`48b766`, `48c361`). In passing: a flagged defender
  that `00498be0` trapped (`+0xac` 5) in a `0048c510` exchange 2 is not deleted by that tail, and gets
  no `+0xcc`/`+0xd4`.
- **Exchange-2 clips — PINNED.** `0048aba0`: `00403650(D[i], tgt, 9)` per defender shot, `(A0, tgt, 6)`
  after a leader hit in the defenders' volley, `(A0, tgt, 5)` before the attacker's volley,
  `(D0, tgt, 6)` after a leader hit in it. `0048c510`: `(A0, tgt, 5)`, `(D0, tgt, 6)`, `(D[i], tgt, 9)`,
  `(A0, tgt, 6)`, in its volley order.
- **Leader flag — PINNED.** In the defenders' volley, `00462a60` arg 4 is a register that starts at 0
  before the loop and becomes 1 after the first hit (`48b9ab`/`48babd`, `48d6bc`/`48d7ce`). In the
  attacker's volley it is always 99999 (`48bdc9`, `48d56a`). This matches exchange 1.
- **Scaling and quirk — PINNED.** DO 1 → ×0.25 and DO 2 → ×1/6 on DF. AF: ×1.25 for class 5 in
  formation 0, then ×0.5 when all are broken, then ×0.25 / ×1/6 by AO, then the 1.5 / 0.5 split for
  two defenders. **No fcomp quirk** in either wrapper's exchange 2: D1 gets its own fraction.
- **Rounding — PINNED.** Every multiplication of a firepower amount in exchange 2 (DO scaling,
  ×1.25, ×0.5, AO scaling, the split) is followed by `call 00475250` on the product (round half
  away from zero, T2c P-b) before the next multiplication. None uses `fistp`/`_ftol`.
- **0-men slots — PINNED: no skip.** No loop in either exchange 2 tests `+0xbc`. The filters are the
  out flag and, in the tails, id == −1.

### Contradictions with the spec (B1–B13)

1. **B10 / engineering decision 10:** the advance writes hex ownership (via `00412950`), not VP.
2. **B6, "The fixed roller" list and "RNG draw order":** kind 6 is `00466cf0`, which draws N live
   CRT values (no srand), on stat8 with N = |H-Defend| + boost, not halved.
3. **T2d text:** `+0xcc` is not "melee attacks received"; it counts attacks (any wrapper) passing
   `00461fd0`'s class/strength test, and it is reset for all units at every half start.
4. **B1 / engineering decision 17:** audience 3 is pinned; the notice is not shown during AI attacks.
5. **T1 Q18** (read by T2d and T7): "`0048c510` skips flagged defenders" holds only for its
   exchange-2 tail (`48dd0a`); its exchange-1 tail tests only id == −1 (`48d101`).

### Out of scope, seen in passing

- `0048dee0` passes 1 as `00462a60` arg5 (`48e26a`): +0.05 leader chance on every short-range shot.
- `00462b80` treats a missed leader roll as a hit when `[0x519e90]` ≠ 0 (`462c3c`; writer not traced).
- `004c0970` resets fired flags, MP, `+0xcc` and attacked-from bytes for all units each half; the
  port's `resetUnitsForNewTurn` touches only the current side.
- Every `00497550`/`004974c0` cell rebuild sets the owner byte (retreats, relocations).
- `0046c670` calls `004c08b0(side, 1)` and, when it returns non-zero (and not editor mode), sets
  `[0x4ed160]` and calls `004bf710(0)` (`46c7fb..46c81c`).
- `00466cf0` at a difficulty outside 0–2 would read an uninitialised local as p (`466d47`).
- `004756e0`'s gate `[0x4f2784]` > 1 → 0 (meaning not pinned).
- In a `0048c510` exchange 2 a flagged defender trapped by `00498be0` is not deleted by that tail.
- `00466590`'s third caller `0046611f` and the `+0xcc` loader writes were not walked.

## Stage 16 T4 port bounds (2026-11-21)

- Direct ranged order on a two-unit hex: the original shows the 490817 notice before the
  fish-in-barrel `0x69` question (`LAB_00490bc9`). The port follows that order for direct and
  indirect orders (#308, PR #402).
- The ranged ladder's hostile-hex test (`4907cc`) reads the target cell's owner side; the port
  reads the first occupant's side (the direct ladder already refuses a friendly target; an
  indirect scatter onto a friendly-occupied hex skips the notice like the original).
- The notice (`NoticeBox` with a title) is shown to a human attacker only; the AI's turn
  auto-answers `00483e50` audience 3 with no draw (task-time pin), so the AI path never pends.
- A defender trapped by `00498be0` keeps its men and its slot until the wrapper tail in the original:
  the trapped path (`498cc1..498e53`) tallies its men, lifts it and writes `+0xac` <- 5 and the slot <- 5,
  with no `+0xbc` store; deletion waits for the tail's `+0xac == 5` test. The port zeroes its men and
  evicts it at the trap (`retreat.cpp` `retreatOrDestroy`). Consequences in the original that the port
  does not reproduce (Lane B review L5; whole-stage audit F4, `re/export/stage16-evidence/audit/INDEX.md`):
  - In a held Charge's exchange 2, an UNFLAGGED defender trapped in exchange 1 fights again at full men
    (H at `48b94a`/`48d6a5`), takes fire and the terrain pair, and is resolved again; with slot 2 the
    `+0xac` <- 2 (`48c15c`/`48dafc`) overwrites the 5, and a found retreat places it back, so the tail
    no longer deletes it (derived from the walked sites, not run). The port's copy has 0 men in exchange 2.
  - In a 0048c510 Charge that reaches exchange 2, a FLAGGED defender trapped in exchange 1 is never
    deleted (the exchange-2 tail `48dd0a` skips flagged slots).
  - `00462190` reads the trapped defender's men before the tail; the port's 0 weighs nothing (F6's
    outcome term and the casualty-ratio lifetime ratio).
  Reachable only with two defenders and a held Charge (the first two) or a trap (the third).
  Stage 24 (#64): the first two are original defects, not ported; see orders.md "Stage 24".
- Ranged and short scoring (#67). The calls before `48f560` and `48e562` use the same
  defender loops as melee (`462390..46240e`, `46257c..462668`). Each slot contributes
  separately, including a broken second unit behind a standing first unit. Keep the
  per-defender resolutions through the tail, reuse `menHeldAtTail` and `comboMoraleAndVp`,
  and check both pools and both VP writes while retaining the primary for presentation.
- `00462190` reads each unit's men as its record copies hold them (`48b70e` / `48c307` / `48d0a6` /
  `48dcba`), before the tail's `0046c670`: the port zeroes a trapped defender at the trap and the
  `48cd74`-deleted attacker at the tail, so it keeps their men in `AttackStepInputs::menBeforeRemoval`
  for the aggregate (melee and ranged).
- The oracle replay's a5 stat9 is left out. Attacker 1013: the residual 1 point (after the history term)
  is the unported capture strip of the Abatis bit (audit F3: `0040c920` -> `004102b0` clears u2 `0x80000`
  on hex 6959 before the tail refresh at `48b743`; TERRFX Morale Abatis 1 -> Grass 0). Defender 2021
  (41 vs 39): NOT ESTABLISHED; the order of the found branch matches (the refresh at `498f90` before the
  move, no later refresh); the working explanation is #42 history writes after `498f90`.
  (Attacker 1013 left out: superseded by Stage 21 (#61), now compared; defender 2021 still left out.)


## Stage 16 T2d — the attached-org override, `+0xcc` defenses this turn, `00466590` term5 (2026-11-21)

- **`0044aed0` attached-org override (PORTED, T2d).** `BattleUnit::attachedOrgIdx` mirrors roster
  `+0xc4` (built from .UDT f22 = `+0xc0` through `orgIndexById`, -1 for 99999). `leaderInfluenceValue`
  reads `orgs[attachedOrgIdx].commanderIdx`'s whole record instead of the own leader when attached
  (`44af19 cmp [unit+0xc0],99999`; `44af25..44af54` copy leader `org[+0xc4].+0x68`), re-resolved per call.
  No guard on the commander in the bytes (`44af25..44af44` index the leader table with whatever org
  `+0x68` holds); the port reads a commanderless attached org as no leader (1 in every slot). Not
  reachable from data: 3,151 attached units over the 213 scenarios, 0 with a commanderless org at
  build time, and `applyReplacement` (00463600) only writes rows of real leaders. Exact check
  (`attached_org_test.cpp`, `[corpus]`): every one of the 46 HARDEE1 dump units present in the port
  reproduces its dumped stat9 in a3 and a4 with the override and WITHOUT `0044b8b0`'s health rescale
  (identity at the scenario's health), and the dump's `+0xc4` equals the port's `attachedOrgIdx` for
  every unit. Port bounds kept: `0044b8b0`'s rescale (`44af63`); the difficulty != 0 blends; the
  writers `0044d610`/`0046bc16`/`004165ba` (no feature yet).
- **`+0xcc`, `00461fd0`, `00466590`: see "Stage 16 task-time pins", subsection "`+0xcc` writers,
  reset, `00461fd0`, `00466590` arms" above (the pins of record).** Lane A's independent read agrees
  and adds only:
  - `0048c510` has two tails: the `48dd0a` loop (inc `48dd42`) **skips a defender whose out flag
    `[0x519e80+4i]` is set** (`48dd0a cmp [ebp+0x50],ebx; jne`); the `48d0fe` loop (inc `48d12d`) visits
    every slot, as both `0048aba0` tails do. Each of the six tails ends in its own `ret` (`48b912`,
    `48c50b`, `48d2b3`, `48dec9`, `48e73d`, `48f753`), so a defender gains at most 1 per attack.
  - `00406ccf` lies in `00406960` (loader_ReadWeaponTable) and `004076ae` in the branch-table loader:
    neither stores roster `+0xcc`. The roster's load-time writer is the .UDT loader's **f24** case
    (`40632b`, `[ebx+0x3c]`, ebx = record + 0x90), which a displacement-0xcc scan cannot see; f24 is 0
    in all 15,943 corpus units, so every unit starts at 0.
  - `46611f` is in `00465df0` (the enemy fire estimate) and passes the queried unit (`esi`).
  - Dump check: 2021's `+0xcc` reads 0, 1, 1, 2, 3 over a1..a5 (reset at the a2/a3 boundary, then
    +1 per melee).
- **Port (T2d).** `BattleUnit::defensesThisTurn`; `defenseCountsThisTurn` / `recordDefensesThisTurn`
  (`rules/defenses_this_turn.*`), called once in resolveAttack's common tail with its defender set
  (the `48dd0a` flag skip applies once the melee path carries the out flags); `defensesThisTurnTerm`
  (`rules/fire_terms.*`) in firePowerCore term5 and the enemy fire estimate; the zeroing in
  `resetUnitsForNewTurn` ahead of its side filter. Port bound: the −0.125 arm (no rules-side
  "computer's unit" predicate; every difficulty uses −0.25). Ported in Stage 22 (#66, below).
- **Attacked-from bytes cleared at each half start (PORTED, T2d, plan decision 18).** `004c0970`
  `4c09c7..4c09da` zero `+0xa4..+0xa9` for every unit (same loop, no side test); the oracle shows it
  (2021's byte 3 cleared across the a2/a3 boundary). `resetUnitsForNewTurn` clears `attackedFromDir`
  beside `defensesThisTurn`, ahead of its side filter.

## Stage 22 — `004756e0`, the computer's-unit test behind term5's −0.125 arm (#66, 2026-11-23)

Raw bytes (`004756e0..475733`, `004665b6..4665fb`); constants from the PE: `[0x4ea378]` = −0.125,
`[0x4ea380]` = −0.25, `[0x4ea208]` = 1.0.
- **`00466590`**: c = min(roster `+0xcc`, 3). `4665b6 cmp byte [0x5f3df8],0; je 4665ed` sends difficulty 0 to
  1 − 0.25c. Otherwise `4665c0 call 004756e0(unit)`; non-zero (`4665ca je 4665ed` falls through) gives
  1 − 0.125c (`4665d4`), and zero gives 1 − 0.25c (`4665f5`). Call sites by E8 scan: `4655e4` (F), `465902`
  (H), `46611f` (`00465df0`, the enemy estimate; its callers are `0049c5e0`/`0049d120`). `004756e0` has one
  caller, `4665c0`. The AI planner's estimates (`00465b50`, `00465a20`) never reach it.
- **`004756e0(unit)`**: `4756e0 cmp [0x4f2784],1; jle` gives 0 when the count is > 1. Otherwise s = roster
  `+0xb4` (side; stride 0xf8, `4756f0..4756fc`). If s == `[0x5f3164]` (g_CurrentPlayer), it returns
  `[0x5f4e58]` != 0 (`47570b..475719`). If s != current, it returns `[0x5f4e58]` == 0 (`475722..475730`).
  The `47571a` re-compare is dead (same operands). In closed form: **(side == current) == (autoplay != 0)**.
- **`[0x4f2784]`** (g_NetPlayerCount): .data, initial 0. Writers: 2 in `0044dbb0` (`44dbc9`, host) and
  `0044dc80` (`44dca6`, join), both called only from `ui_SelectSessionDlgProc` (004b5900); 1 in `0044dcd0`
  (`44dd3b`, net session end) and `004a0c60` (`4a0d71`, game init). The session dialog (0xb8) opens only
  from `004dcee0`'s case 0x378, the multiplayer front end (`DialogBoxParamA(.., 0xb8, ..)`). Hot-seat is
  `004d03b0`'s case 0x9cab, which only stores `g_GameType = 3` and writes no net count. So the count is > 1
  only inside a modem/network/PBM session. Every single-machine game type (0–3, 10–12) runs
  004756e0's side test.
- **`[0x5f4e58]`** (g_AiAutoPlay), single-machine writers: `0042c4a0` (the unshipped `.scn` start), `004bf710` /
  `004c4050` (per half, and the opening half through `00405080`; ai.md "Seat encoding"), and the resets in `004c0800` (battle end), `00458d30`
  (campaign finish), `0049f370` (a reset to 0; not identified, callers `0041a250`/`0041f0b0`) and
  `0044de40` (quit to menu, reached from 0044d0e0's abort path). The rest (`0041ea90`, `00456870`,
  `00456930` at `456d78`, `00457200`, `00457da0`, `004a1780`) are classified as modem/net code from their
  bodies (game types 4/5, `DAT_005184ac`, net_SendModemMessage); their callers were not walked. None of
  the single-machine writers sets it between half start and a firepower call, so autoplay = "the computer plays
  the current half". No oracle dump was taken above Beginner, so this arm has no differential test.
- **Meaning.** A one-AI game works out to "this unit is the computer's". In computer-vs-computer
  (autoplay 1 on both halves) it means "the unit is the current side's". In hot-seat (game type 3,
  autoplay always 0) it means **the non-current side's units**: there, at difficulty != 0, the defender
  returning fire (H, or F on a ranged return) takes −0.125 and the attacker −0.25.
- **Port (#66).** `BattleState::aiControlled` holds the static seats (moved from BattleModel and SaveGame;
  the save key `aicontrolled=` is unchanged). `unitIsComputers` (`rules/fire_terms.*`) ports 004756e0
  with autoplay = `aiControlled[currentSide]`. `defensesThisTurnTerm(state, unit, difficulty)` takes the
  −0.125 arm. Its two callers (firePowerCore, used by the live shots and the morale predictors'
  shots, and fireEstimateForEnemyUnit) pass their own difficulty. The `[0x4f2784]` gate is not ported:
  the port has no network play.

## Stage 17 — the ranged and short morale order (#50, #52, #53) and the whole-stage audit (2026-11-22)

Ported from the Stage 16 T1 pins Q11–Q13 (no re-derivation). `resolveFireExchange` now runs all forward
fire, then the attacker's flat −1, then the defender morale loop; every ranged and short check goes
through `moraleCheckWithRoutStore` (routCheck → stat7 ← 1 and `004671a0(unit, 0, 6)`; otherwise
retreatCheck); the `0048e740` attacker check is gated on and run against the last defender with Range > 1
and outcome 0, after CR 0x1c on the attacker. The lane reviewer re-checked the three 1D pins against raw
bytes (`48e3db`: `edi` = 1 at `48e3ac`; `48f2be`: `esi` = 1 at `48f270`; `0048dee0` −1 at `48e365..48e385`,
no backward jump across it): all hold, so those three are now 2D.

Facts derived at task time (1D, `t1/V-ranged/raw-48e740.txt`):
- The morale loop `48f14a..48f24b` has no men (`+0xbc`) test: a defender killed by fire is still checked
  (what `00463df0`/`00463f20` return at 0 men is U). Port bound: such a defender counts as broken. Since
  Stage 41 this also decides the `+0xd4` L18 step (`stepCombatCounters`): the original can give a killed
  Range > 1 defender the +1 (`00463f20` has no `+0xbc` read; `4641b4` returns 0 before any strength term).
- `48f0fa` is CR 0x1c inside the counter-battery block, on the stale A1 cell when one slot attacks
  ("Counter-battery question and duel", step 6); `0048e740` has no tail refresh of the attacker.
- Constants (raw PE): `[0x4ea478]` = 0.25, `[0x4ea480]` = 1/6 (the `0048dee0` entry-`+0xac` fire scale,
  `fmul` at `48e14c` / `48e173`), `[0x4ea498]` = 1.5 (A1 below).

Grind attribution (`origin/main` vs each commit; the Stage 16 baseline command set): #50 and #52 change
nothing (no ranged routCheck rout and no supply-1 attacker occurs). #53 lowers the attacker's reported
stat9 in 10 ranged attacks (MALVER2-ai1-end1 4, WASH2-ai1-end1 3, 2VICKS5-ai0-end1 3; by 1–14): the new
CR 0x1c before the check now reads the attacker after its terrain pair. No casualty or outcome changes.

Audit findings, none needed for #50/#52/#53 (1D, the auditor's reading of `my_48e740.s`, `raw-48e740.txt`,
`my_48dee0.s`); issue drafts unless noted:
- **A1 (#67, ported).** In `0048e740`, `48eb50..48eb5c` requires exactly one
  defender (`[00519e78] == 1`) with weapon Range > 1 (`ebp`). `48eb62`
  multiplies the forward amount by 1.5 (`004ea498`). This stacks with
  `48eab1` before the final rounding, independently of the both-long-range
  multiplier inside `00462700`. The short wrapper and return shot skip it.
- **A2.** `0048dee0` `48e0dc..48e112`: the defender terrain pair `00466870/00466730(D, 3)` runs before the
  forward shot (`48e129`); only the hot-lead pair follows it (`48e28f`/`48e2a4`). The port runs terrain
  after the shot, so short-range casualties on a non-zero O-/H-Defend hex differ (stat7/8 feed the
  severity strength ratio and the men-killed count). `0048e740` runs it after the fire, as the port does.
- **A3.** `0048dee0` `48e567..48e596`: after `00498990`, `00496e00(0x1d, 1, 0, …)` refreshes every
  defender's stat9 at its final hex, then CR 0x1c on the attacker; the port's `kShortNoReturn` path has
  neither (the melee path has the equivalent). Low impact.
- **B1.** The leader roll's rear argument (`00462a60` arg 5, +0.05 at `462bda`): `0048e740` passes 0
  (`ebx` zeroed at `48ea4f`, `48ec5a`), `0048dee0` a literal 1 (`48e26a`); the port passes
  `result.rearAttack`. (Already noted under "The leader roll's rear argument (Task: T5)"; no issue yet.)
- **B2.** The attacker terrain pair runs before the −1 and every morale check (`48ed5d`/`48ed6d`;
  `48e34d`/`48e35d`); the port runs it after the morale loop and the return round, so the defender checks
  read the attacker's pre-pair stat7/stat8 (routCheck's ratio via `00475180(opponent)` at
  `463eb3..463ecf`, `checkedUnitUnsupported` ratio2, the shooter strength). Recorded in ledger S15-B3.
- **C1.** The `0048dee0` entry-`+0xac` fire scale (`48e133..48e184`): same unknown as Q17; recorded in the
  `resolveMoraleOutcome` port-bound comment.
- **C2.** The pre-fire `00496e00(0x1d)` (`48e9c3`, `48e0a4`) has no effect in the port today (the post-fire
  refresh overwrites it first); its only consumer would be `00464330` (#67).
- **C3.** The ranged tails also call `0040c920` (the abatis strip): `0048dee0` `48e68a..48e699` when every
  defender slot broke, `0048e740` `48f4d5..48f541` when either side all broke. (Addition to #61.)
- **C4.** `0x4f4924` (the armed Charge flag) is zeroed on entry to both ranged wrappers (`48e7c7`,
  `48df69`), i.e. by an executed ranged attack only: `00490430` never writes it, so a refused ranged
  or indirect order keeps it (Stage 47, #153; `refusalDisarmsCharge`).

## Stage 18 — the ranged wrappers' remaining order fixes (#70, #71, #72, #73) (2026-11-22)

Ported from the Stage 17 audit findings A2, A3, B1, B2 (above). The coordinator re-read each against
`objdump` of the exe (`0048dee0`, `0048e740`); all hold, so they are now 2D. The lane review and the
whole-stage audit each walked both wrappers again and found the stage faithful (the audit also confirmed
that CR 0x1c and 0x1d in `00492130` both just call `00467860` and ignore params 3–6, and that `00466b80`
reseeds on every call, so pair-versus-pair order changes only the decrement-log order). No oracle dump
covers a ranged or short-range attack, so these rest on the bytes.

Original pins:
- **#70 (A2).** `48e0dc..48e112`: one loop over every defender slot, `00466870(D, 3)` then
  `00466730(D, 3)`, no men test, before the single `004654d0` call at `48e129`. Only the hot-lead pair
  (`48e28f`/`48e2a4`) sits in the per-defender fire loop.
- **#71 (A3).** `48e567`: `00496e00(0x1d, 1, 0, −1.0)`, then `48e591` `00492130(0x1c, att, 0, −1, 0,
  −1.0)`. `00496e00` runs CR 0x1d on each defender slot whose out flag `[0x519e80+4i]` is 0 (`496e4b`);
  `0048dee0` never writes that array, so every slot is refreshed. Port: 0-men units skipped (the melee
  tails' port bound 4).
- **#72 (B1).** `48e26a` pushes 1 as `00462a60` arg 5; `0048e740` pushes `ebx` at `48ec5a`, and no
  instruction between `48ea4f` (`xor ebx, ebx`) and `48ec5a` writes `ebx`.
- **#73 (B2).** `48ed5d`/`48ed6d` follow the defender CR 0x1c pass (`48ed22..48ed53`) and precede the −1
  at `48ed75`; `48e34d`/`48e35d` follow the CR 0x1c pass (`48e312..48e343`) and precede the −1 at
  `48e365`. The port's counter-battery block (`48eda6..48f131`, #11) runs after the pair.

Both wrappers compute the shot once against D0, as recorded under the Stage 16 T1 supply-order
facts. See Shared forward fire below for the second slot.

Grind attribution (`origin/main` vs each commit; the Stage 16 baseline command set):
- #73: WASH2 t1h1 ranged attack 0→136, attacker casualties 3→2 (the port's return round reads the
  attacker after its terrain pair); side-1 men +1.
- #71: the reported attacker stat9 of the three short-range attacks is now refreshed (2VICKS5 att 57:
  90→74; WASH2 att 43: 90→79; BULL1 grind att 2006: 90→81 on every line). No casualty or outcome change.
- #72: BULL1 grind (short-range Specialist): a leader hit in attack 3 (stat9 57→55, same casualties),
  then attacks 4–5 follow from it.
- #70: 2VICKS5 att 57's casualties 31→29 (and the knock-on pool changes); BULL1 grind casualties fall
  in every attack (113→104 in attack 1), stat9 of attack 5 46→47.

## Stage 21 — #61 abatis strip (`0040c920` → `004102b0`) (2026-11-22)

Scope: the Abatis half of `0040c920` only. Its Fort half (u2 bit `0x10` → `0040ca10(col, row, 1)`, then
`0040d710(col, row, 1)`, asserting at pattern.c line 0x1c on failure) is a neighbour tile-pattern
rewrite and stays unported (separate issue). Corpus: none of the six abatis `u2` values below carries
`0x10`, so the Fort half never runs on a hex this strip touches in the shipped maps.

**`0040c920(hex)`** (`util_HexIdToColRow`, then `004740d0(+0xc, 0x10)` for the Fort half): when
`004740d0(+0xc, 0x80000)` is non-zero it calls `004102b0(col, row, 1)` (assert at pattern.c line 0x21
on a 0 return). `+0xc` is `MapHex::u2`.

**`004102b0(col, row, 1)`**: returns 0 unless u2 has `0x80000`. Copies the hex record (0x2a dwords) to
`local_498` and its six `00474650` neighbours to `local_3f0` (never read again). Clears the bit
(`00474140(+0xc, 0x80000)`, stored back to `+0xc`), then `00499a90(hexRec, 0x80000)`. With param_3 = 1
it runs `00412950` once per record in `local_498 .. local_3f0`, a 42-dword span: the captured hex only.

**`00499a90(hexRec, bit)`**: for each of the four overlay slots at `+0x10..+0x1c` (`MapHex::list3`) that
is not 99999, if `TILEINFO[+0x20 + 4i].terrFx` (the cached row index of that overlay, types.h
`overlayTileRowIdx`) has the bit, the slot becomes 99999; any change calls `00499bf0(hexRec)`
(re-render). The Abatis overlay art goes with the bit. TILEINFO ids 1096..1102 are the Abatis tiles
(TerrFx `0x80000`, Overlay 1).

**`00412950(col, row, …)` after the strip** rebuilds the cell twice over:
- u2: walking TILEINFO rows in order, the base row (`row.id == hex+4`) sets u2 to its TerrFx (a `0x8000`
  TerrFx is ORed into the current u2 instead), and each Overlay != 0 row matching a list3 slot ORs its
  TerrFx in; the walk stops after the base row when slot 0 is 99999.
- occupants: the cell's list in roster order and the owner byte (`412b1d`) from each occupant (see
  Stage 19 #63).

Corpus check (`re/export/stage21-evidence/abatis_corpus.py`, log beside it; gitignored like the earlier
stage evidence; over all 213 scenario `.MHX` and `SPREAD/TILEINFO.TXT`, rows parsed as `atoi` reads them): 3,795 hexes carry `0x80000`, with u2 one of 524289, 524545, 524801, 525313,
525569, 540673. In every one the bit comes from an Abatis overlay and never from the base tile, the
loaded u2 equals the `00412950` recompute, and recompute(stripped list3) equals `u2 & ~0x80000`. So
the u2 half of `00412950` is a no-op relative to clearing the bit. The occupant half matches the port
at every strip site: in melee the attacker has just been placed by `00497550` → `00412950`
(`placeUnitInRosterOrder`); at a ranged defender hex every broken defender has left; at the `0048e740`
attacker hex a relocated attacker was placed the same way. One case is not covered: a stacked partner
left behind when the attacker relocates elsewhere has its owner byte written. The port mirrors the
rebuild (`placeUnitInRosterOrder` on the first occupant) whenever it strips, so that case is covered
too.

**Call sites** (verified against `objdump` of the exe):
- `0048aba0`: `48b6e4 00404260`; `48b6e9..48b6ee` L == 1 → `48b6f6 0040c920([0x519e70])`; then
  `45a7b0`, `00462190(0)` `48b70e`, `0048f7a0`, the tail refresh `48b726 00496e00(0x1d…)`,
  `48b743 00492130(0x1c, A0…)`. **The strip is before the refresh.** The other three melee tails have
  the same order, each behind `cmp L, 1`: `48c2ef` (refresh `48c31f`/`48c33c`), `0048c510` `48d08e`
  (`48d0be`/`48d0db`) and `48dca1` (`48dcd1`/`48dcec`). L == 1 is the port's `AttackResult::captured`
  (either gate's advance).
- `0048dee0`: `esi` ← 1 at `48e589`; `48e5aa..48e5af` clears it when any defender slot outcome
  `[0x519e40 + 4i]` is 0, over `i < [0x519e78]`; `48e68a test esi; je` → `48e694 0040c920([0x519e70])`.
  **This is after the tail refresh** (`48e571`, `48e591`), so the strip does not reach this attack's
  stat9. With no defender slots the test is vacuously true.
- `0048e740`: `48f4d5..48f4f9`, the same all-non-zero test over the defender slots → `48f505
  0040c920([0x519e70])`; then `48f50d..48f530` the same test over the attacker slots `[0x519e48 + 4i]`,
  `i < [0x519e7c]` → `48f53c 0040c920([0x519e74])`. Two independent strips, defender hex first. This
  wrapper has no tail refresh. A count of 0 leaves the flag at 1, so an indirect shot whose final hex is
  empty strips that hex.
- `[0x519e70]` is g_ComboDefenderHex (for an indirect shot, the final hex); `[0x519e74]` is
  g_ComboAttackerHex (the attacker's hex at setup).

**Port.** `BattleState::abatisStrippedHexes` (sorted) is the canonical record; the battle's live map
(`BattleModel::set.map`) carries the effect, so every reader of `u2` and `list3` (terrain sums, the road
probe, LOS, the AI, the clip bucket, the renderer and the HUD) is unchanged. `resolveAttack` takes the
map writable (`LiveRuleTables`); `stripAbatisAt` writes the record and the map together. `restoreBattle`
re-applies the record to the freshly loaded map (save format 4). Undo cannot span a strip:
`resolveAttack` clears the undo stack before any strip site. Ranged: a defender killed by fire counts as
broken (the existing port bound of the ranged morale loop); an attacker destroyed by the port's return
round has no slot outcome and is not stripped.

**Port bound (the ranged gates are not exact; Q17).** `combat_DrlSetupCombatVariables` seeds the attacker
slot `[0x519e48]` from the attacker's `+0xac` (`496024`/`49602a`). `0048e740` overwrites it only inside its
attacker check (`48f2a7`/`48f323`), which runs only when a Range > 1 defender stood (`48f251`). So a routed
attacker, or a two-unit attacker slot (`[0x519e7c]` == 2), can pass `48f51b` and strip its hex at `48f53c`
where the port strips nothing. The same seed makes `48e387` skip `0048dee0`'s `00463df0` loop, so its
defender slots keep their pre-fire `00464330` values for the `48e5aa` gate. The port tests the outcomes it
resolves (entry `+0xac` 0, one attacker slot). This extends the Q17 bound (whether a unit with a non-zero
`+0xac` can attack is U); issue to be filed by the coordinator. Mutation checks: `re/export/stage21-evidence/mutate.py`
(11 mutations of the gates, the hexes, the overlay clear, the cell rebuild and the restore; all killed).
(Ported in Stage 29, #86, except the two-slot case.)

## Stage 27 — #51: `0048dee0`'s lift and unconditional `00498990(0)` (2026-11-26)

Pins, labels and evidence: `re/export/stage27-evidence/pins-51.md`. This is the independent check of Stage 16 T1
Q14's one-derivation items (`004974c0`, `00498990`, `004dca30` re-read in bytes; they stand) and the answer to
#51's open question.

**Conclusion.** The relocation is a no-op on shipped data (two conditions below: the #45 flee and a non-zero
seed). The lift is not: it changes every `0048dee0` defender's retreat check, and it re-sorts a stacked
attacker's hex. So #51 does not close on notes alone.

**Ruling (Andy, 2026-11-27): original defect, not ported.** The lifted read is a cell −1 read of zeroed memory,
which makes the defender's elevation term −elev(own hex) (squared for Range ≤ 1). The port keeps reading the
attacker's real hex in `0048dee0`'s retreat checks: DEVIATION row 7 in [deviations.md](deviations.md). Whether
the ruling also covers the melee port's `kLiftedHexId` read is #125. The seeded tail (`48e54c` → `00497760` for a
seeded 2) moves to #45 with the flee.

- **`004974c0` only lifts** (bytes): `+0x8c/+0x90/+0x94` ← −1, then `00412950` on the old cell (occupant list
  in roster order, count, owner from each remaining occupant, u2 and label index recomputed to the same
  values). No facing, formation, MP, `+0xac`, fog or global write. `00497550` is the inverse on the new cell.
- **Step 1 of `00498990(0)` does not fail for a `0048dee0` attacker on shipped data.** `004dca30(own hex,
  attacker, 1)` refuses on: off-map; two occupants; an occupant of the other side; a stack-mate whose
  UNITTYPE `+0x34` is 0 or equal to the attacker's; Flee outside 1..19; the coast ladder. Range 1 is carried
  only by class 3 (WEAPON.TXT: all 7 Range-1 rows are UnitType 1003; model). For class 3: no shipped hex is
  enterable yet Flee-refused, no at-start Specialist stands on a refused hex, and all 21 stacked Specialists
  have a tier-2 mate (model). The defenders' `00498be0` search skips the attacker's hex at all five mode-0
  probes (bytes). So the attacker is re-placed on its own hex and slot 0 takes neither tail.
- **One refusal stays open, and it belongs to #45:** a routed defender's `00497760` flee (`48e531`, run while
  the attacker is lifted) picks its stop hex through `00498000`, which does not test `g_ComboAttackerHex`
  (decomp only). If it stops on the vacated hex, step 1 refuses and step 2 or 3 moves the attacker. The port
  resolves a routed defender through the same `00498be0` search as a retreat (`retreatOrDestroy`, which
  excludes the attacker's hex) and has no post-rout flee, so this cannot differ until #45 is ported; #45 must
  then run inside the lifted window.
- **The lift itself is visible in every `0048dee0` attack** (bytes for the reads; zero cell (prior) Q15): each
  defender's `00463f20` at `48e47b` runs after the lift, so `00464f70` reads the attacker's hex as cell −1:
  elevation 0 against a defender hex elevation of 3..15 (every shipped hex; squared with sign for a defender
  with Range ≤ 1), and an opponent-hex terrain term of `.TMD` row 0 col 0 = 0 (all 213 maps). No recorded dump
  covers it (`re/dumps/dyntrace-oracle-w3` holds five melee attacks; the `kLiftedHexId` tests are unit tests
  of the zero cell); `00464f70`'s return at `464187` during a Specialist attack would. The `00463df0`
  pass (`48e3bb`) runs before the lift. This is Q15's "Port needs" for `0048dee0`, still unported: the port's
  `kShortNoReturn` retreat check reads the attacker's real hex. The melee port already has it
  (`melee_resolution.cpp` `liftAttacker`, `kLiftedHexId`).
- **Stack order:** the move executor appends an entering unit (`45d471`; a class-2 unit goes to the front,
  `45d492..45d4b6`, ported as `BattleState::stepUnit` in Stage 49, #234), and the re-place rebuilds in roster
  order, so a stacked Specialist's hex is re-sorted by a short-range attack. The port re-places in roster order too (`placeUnitInRosterOrder`), after each
  defender rather than once (DEVIATION #51). A non-roster order only lasts until the next rebuild of that cell:
  `00412b90` calls `00412950` for every cell on deletion (`46c7d0`), Undo (`4d1d84`) and load
  (`40c492`). The occupant store at `412af8` follows roster order (Stage 27 pins §1).
  `sortStacksByRoster` applies this to all stacks, including reinforcements appended out of order
  (#101). In-attack deletions use the wrapper tail, after temporary lifts and re-placements.
- **Seed** (`496024`/`49602a`, bytes): unchanged from Q14/Q17. An attacker entering with `+0xac` 1 or 2 takes
  the matching `00498990` tail even though step 1 admits; whether such a unit can attack is still U.
- **Port change (not written):** in `resolveFireExchange` (`rules/combat.cpp`), `kShortNoReturn` only: rout
  checks with the attacker on the board; `state.moveUnit(attacker, kLiftedHexId)`; retreat checks and
  `resolveDefenderSlotOutcome` per defender; then `relocateBrokenAttacker(state, attacker, 0,
  attackerHexAtStart, defenderHex, t)` (steps 1–4 on the lifted unit, roster-order re-place, no tail for
  slot 0). `chooseAttackerRelocation` must not be called on an unlifted stacked attacker: `admitsUnit`
  refuses at two occupants.
- Melee (`48b4b2` → `48b6cb`, `48ce46` → `48d063`): same lift and relocation, already ported; step 1 can fail
  there on shipped data (Q14).

## Stage 28 — #54 part 1: `0044b8b0`, the leader health rescale (2026-11-26)

For part 2, see [commander reassignment and influence](commanders.md).

Pins: `re/export/stage28-evidence/pins-54.md` (bytes via `re/export/stage15-evidence/disasm.py`; one pass).

- **Formula.** `0044b8f0(stat, health)` (`44b8f0..44b90d`): `stat * (100 + (health − 99) / 2) / 100`, both
  divisions signed and truncating (`cdq; sub; sar` and `idiv`). Identity at health 98..100; factor 91 at 80,
  80 at 59, 51 at 0. `0044b8b0(block)` applies it to block `+0x70`, `+0x6c` and `+0x68`, each from block
  `+0x78` (health), and writes nothing else.
- **Order in `0044aed0`** (`44aed0..44b218`): copy the unit's own leader record to the scratch `0x5028e0`
  (`44aef7..44af17`) → attached-org commander override (`44af19..44af54`) → **rescale of that scratch by its
  own health, `44af5e push; 44af63 call 0044b8b0`** (the join of both paths: unconditional, once per call, no
  difficulty or side gate) → the two blends (part 3; each neighbour record is copied to a stack block and
  rescaled by its own health first, `44afd9`, `44b147`) → clamp `[1, 99]` (`44b197..44b209`) → return. The
  rescale acts on copies; `g_LeaderTable` keeps the raw ratings and the scratch is refilled on every call.
- **Ported.** `leaderHealthRescale` (`rules/combat.cpp`), applied in `leaderInfluenceValue` to the selected
  record (own leader, or the attached org's commander) before the clamp. `LeaderState::health` is block
  `+0x78` (`.LDR` f10, the wound roll, 99 on a mint; Q10). No state or save change. Every port reader of the
  block goes through that accessor (reader table in the pins, section 6).
- **Still the port bound (part 3).** At difficulty ≠ 0: the first blend (`44af7e..44b0a3`) when roster `+0xdc`
  > 0 and `0044acf0` finds a unit; the second (`44b0c7..44b191`) when roster `+0xe0` > 0, the unit is not
  attached, and `0044ade0` finds a unit with an in-range `+0xc4`. At difficulty 0 the block is exactly
  record, rescale, clamp.
- **Display twin.** `0044b220` (`input_BuildSelectedUnitInfo`; callers `49bb12`, `49d837`, unit-panel draws)
  builds the same block into `0x502840` with the same rescale placement (`44b366`, and `44b45c`/`44b68b` on
  the neighbours); its override and blends carry extra conditions (decomp only). `0049ba10` prints its three
  slots beside the difference from `0044b7a0`'s raw block (copy, override, clamp; no rescale, no blend). The
  port's HUD has no rating readout.
- **Readers of the block not ported:** the morale-bar colour (`00464e00`, `004650b0`), the march fatigue pair
  (`0045df00`, `0045e100`; `+0x6c`), `00475450` "check leader levels" (`+0x78` < 61 → modal 0x67), the
  expanded stat block `0049c5e0`.
- **Evidence.** No dump holds `g_LeaderTable` or the scratch, and the HARDEE1 dumps only exercise the
  identity (no unit reads the one wounded leader), so the 46-of-46 stat9 check is unchanged and does not
  test this. The formula rests on the bytes. Corpus smoke case: STONES1 unit 2035 reads its attached
  commander S.S. Fry (80/80/80, health 80) as 72 in every slot.
- **Tests** (`attached_org_test.cpp`, `[stage28][leader-health]`): the helper's discriminating table (99@80
  → 90, 99@98 → 99, 99@97 → 98, 99@0 → 50, 1@80 → 0); the accessor (own leader and attached commander with
  different healths, 1@80 clamped back to 1, the stored rating unchanged, the top clamp); a wounded leader
  lowering a refreshed stat9 by 2; the STONES1 case.
- **Grinds** (the 21-run Stage 16 set, `re/export/stage28-evidence/grinds_s28.sh` / `grinds_s28.log`,
  `origin/main` → `3973ae7`): one line changes. In 2VICKS5-ai0-end1, Moore's Bde's melee on Ransom's Bde
  (unit 21) logs the defender's stat9 as 70, not 71. A temporary probe (reverted) found the only reads of
  a leader below health 98 in the set: unit 21's leader 753 at health 92 (factor 97: u6 75 → 72, u7 73 → 70,
  u8 70 → 67). When that leader was wounded was not traced. The other 20 runs are unchanged.

## Stage 29 — #86: the attacker slot seeded from `+0xac` in the ranged and short exchanges (2026-11-26)

Pins: `re/export/stage29-evidence/pins-86.md` (with its correction at the end). Labels as there.

**Conclusion (b).** The human order path has no `+0xac` gate (`004161e0`, `00416c10`, both ladders, `0044d2b0`
and their callees to depth 3: one hit, the defender read at `4639c1`). A routed (2) Heavy Artillery battery,
Frigate, Gunboat or Mortar Gunboat (Form Change 0, so the ranged ladder's formation rung does not hold it) can
fire, and a Specialist can open a short attack once its stat7 clears rung 4. This is the original's behaviour,
not a defect, so it is ported faithfully. This settles Q17's open item ("whether a unit with a non-zero
`+0xac` can attack"). The AI is diverted at `475c36` (`ai_DrlExecuteOrder`: order → 0x47 for `+0xac` 2); Stage 54 closed
its other entry points into `00476e60` (ai.md "Order 0x47: a routed unit's Rally").

**Seed** (bytes): `00495ea0` `49600a..49602a`: `[0x519e38]` ← `[0x6027a8]` (A0), `[0x519e48]` ← A0 `+0xac`.

**`0048dee0`** (bytes):
- `48e129` `004654d0` once; `48e133 cmp [0x519e48],1` → × `[0x4ea478]` = 0.25, `48e15f cmp [0x519e48],2` → ×
  `[0x4ea480]` = 1/6, each through `00475250` (round half away). Constants read from the image this pass.
- `48e387 cmp [0x519e48],0; jne 48e440`: a non-zero seed skips the whole `00463df0` pass (and its `48e3db`
  stat7 ← 1, `004671a0(D, 0, 6)` store). The per-defender `48e46d` step then runs `00463f20` for a slot of 0;
  nonzero pre-fire `00464330` values (`48e0d1`) survive (#67).
- `00462190(0)` at `48e55a` weighs the attacker slot (`46231d..46237a`: 1, 2, 5), which `0048dee0` never
  writes, so it reads the seed.
- `48e54c 00498990(0)` with a seeded slot takes the slot-1 or slot-2 tail. That call and the lift before it
  are #51's (awaiting a ruling): not ported here.

**`0048e740`** (bytes):
- No attacker-seed fire scale (the pins' `48ee31..48ee66` is the counter-battery shot of a defender, keyed on
  the defender's slot; #11).
- Attacker check `48f27c..48f330` when `48f251` passes: `00463df0` non-zero → slot 2 and the store
  (`48f2a7`, `48f2be`); `48f30e cmp [slot],2; je` skips `00463f20`, else `48f323` slot ← `00463f20`. A seed of
  2 stays 2; a seed of 1 is overwritten.
- Attacker resolution `48f42f..48f4cf` for a non-zero slot, from the check or the seed: 2 → formation 0
  (`48f450`), `+0xac` ← slot (`48f46c`); `00498990(slot index)` (`48f4bd`).
- `48f50d..48f53c`: every attacker slot non-zero → `0040c920([0x519e74])`.

**Port** (`resolveFireExchange`, `rules/combat.cpp`): `attackerSlot` starts at the attacker's `outcomeCode`.
Short: `fireShot(..., shooterSlotOutcome)` scales by `scaleBySlotOutcome` (`rules/attack_steps.h`, now shared
with the melee volleys); `routCheckRuns` false skips routCheck and its store for the defenders; the aggregate's
attacker input is `meleeSlotOutcomeKind(seed)`. Ranged: `moraleCheckWithRoutStore(..., slotBefore)` gives the
`48f30e` rule; a non-zero slot takes the existing collapse and `relocateBrokenAttacker`; `BrokenSides::attacker`
follows it. A lone unlifted battery is admitted on its own hex by `00498990` step 1, so it does not move: the
withdrawal in play is `00497760(A, 1)` (#45, unported); a stacked one is moved by step 2 or 3.

Bounds kept: A1 (`[0x519e7c]` == 2, seeded from the stack mate at `4960a2`) only on this attack's own
counter-battery Yes (#11 ruling B, DEVIATION #470); an
attacker destroyed by the port's return round takes no attacker block (no such round in the original); the
`0048dee0` attacker tail (#51). See the later #67 pre-fire pins.

**Tests** (`engine/tests/combat_morale_test.cpp`, `[stage29]`): each case against the same attack at seed 0.
No existing test number moved. **Mutation check** `re/export/stage29-evidence/mutate_s29_86.py`: 10 mutants
(seed 0, no short scale, scale on ranged, swapped constants, truncating scale, no `48e387` skip, skip on ranged,
no `48f30e`, attacker block only after a check, aggregate ignores the seed), all killed. **Grinds** (21-run
set, `grinds_s29_86.sh` / `.log`): no output changes; a probe found no attack in the set opening with a
non-zero `+0xac`, so the set does not exercise it.

## Stage 30 — #110: `00490430`'s target-owner read (`4907b9`, `490bee`) (2026-11-26)

Closed with no behaviour change (pins: `re/export/stage30-evidence/pins-stage30.md` §#110, bytes).
- Both sites read the owner `+0x3c` of the **final** hex (aimed on a hit, the `00461ed0` scatter hex on a miss).
- Site 1 (`4907b9..4907d3`): own-owned → `je 490875`; otherwise `count > 0` runs the `00463840` notice loop,
  and `count == 0` takes `jle 490875`, the same target.
- Site 2 (`490bee..490c07`, code 0 only): own-owned → `je 490e57`; otherwise the 0x69 modal needs
  2 occupants (`490c0d`) and `004911e0` returns 0 on `count <= 0` (`49120c`), → `je 490e57`, the same target.
- So the owner byte has no effect on an empty final hex, and on an occupied one the owner equals the occupant's
  side by the load and move stamps (Stage 29 seed; `placeUnitInRosterOrder`, `movement_flow`, `retreat`,
  restore). The port's occupant test in `BattleScreenInput::finishIndirect` (`shell/screens/battle_screen_attack.cpp`)
  is equivalent on every final hex; a comment there cites this. An `ownerAt` swap was not made: it is
  behaviour-neutral. The one place in shipped code where owner and occupant could disagree, the grind's attacker move, is stamped
  from Stage 30 on (D2).

## Stage 32 — #125: the melee retreat check reads the attacker's real hex (2026-11-27)

Andy ruled the lifted read (Q15) an original defect for melee too, after the #51 ruling. DEVIATION row 9.

- **Port:** `MeleeExchange::retreatCheckWithAttackerOnBoard` (`rules/melee_resolution.cpp`) moves the lifted
  attacker back to the hex `liftAttacker` took it from, runs `retreatCheck`, and lifts it again. The retreat
  resolution (`00498be0`, which skips `g_ComboAttackerHex`) and the attacker's relocation still run with the
  attacker off the board, as in the original. Only the check's inputs change: the elevation delta and the
  opponent-hex terrain term of `00464f70`, and the attacker-as-shooter cell of the `4654d0` support-ratio shot
  (`4641cc`; cell −1 / −101).
- **Direction:** the zero cell is elevation 0, so the original gives every melee defender the term
  −elev(own hex) (squared with sign for Range ≤ 1). It held more often than intended.
- **Oracle replay:** with `AttackTestSeam::originalLiftedRetreatCheck` (the original's read) a2–a5 still
  reproduce the dumps exactly. With the port's read a2, a3 and a5 are unchanged; in a4 the defender 2021
  retreats 6959 → 6958 and the attacker 1010 captures 6959, where the dumped original holds.
- **Grinds:** the 21-run set (`grinds_s30.sh`) is byte-identical before and after.
- **Tests:** the two-defender exchange-2 fixtures (`melee_volley_test.cpp`) relied on a 1500-man primary
  defender holding against 4000. Against the real hex it breaks, so it now has 2500.
- Mutation check: `re/export/stage32-evidence/mutate_s32.py` (3 of 3 killed). A non-corpus case in
  `melee_volley_test.cpp` pins the deviation without game data.

### Charge icon lifetime (#276)

0048aba0 writes 4f4924 and repaints via 00490290 before the melee.
The selection at the wrapper tail (004175e0 → 0042af20) clears it after
the clips and notices. The port resolves first, so the HUD retains the
attacker's panel mode through presentation. Both human and computer
melees release it after the final notice. A refusal has no melee tail.

In 00476e60 the only input_HandleAttackClick call is in the common attack
arm. Selection at 4773b1 always precedes the Charge decision and possible
store at 477436. Case 8 calls 00435700, then builds a move (477238).
Case 0x49 appends a deferred end order or advances the turn (477373,
47737a). Neither skips selection to issue an attack. A refusal that keeps
the icon lit cannot arm a subsequent AI attack.

## Ending the battle on combat elimination (#177)

The combat tails call `0048f7a0` (the optional report) before deleting
the trapped units. See the exchanges above at `48c3dd`, `48c462`,
`48dd9b`, `48de20` and the ranged tail at `48f622`, `48f6b7`.
The delete at `0046c670` tests for an empty side, sets `[004ed160]`
and calls `004bf710` at `46c810`. This skips arrivals and accrual
(`4bf72d`, `4bf7b0`). A reinforcement still in the roster keeps
a side alive (`004c08b0`).

The first half flips before that check (`4bf7c7..4bf801`). If the
attacker lost its last unit, the new current side can still be alive
at `4bf869..4bf88a` and play on until `4c0790`. This is the same
extra half as a first-player elimination in the rally sweep. The
post-compaction side read at `46c7e4..46c7fb` can also miss a delete.

Apply the existing elimination rulings (#83 and #91) to the completed
attack. Keep the attack's presentation, including any retreat, clips
and report. Then test both sides before a queued exit (E after A in
`0044bd20`), auto-selection or another order. Use the same result and
campaign prompt as the board exit. The normal turn limit remains an
End Turn check. When both sides are empty, keep the neutral early-finish
grading from #211.

## Ranged predictions before fire (#67)

The combat lane reuses `predictDefenderPreFire`, `fireShot` and the existing
rout store. Exercise the two wrappers separately and test a mixed stack.

- Short `48e0b0..48e0d9` and long `48e9d3..48e9f9` write every defender's
  `00464330(D, A, 1)` before the shot. Short even precedes terrain damage.
  Neither wrapper has an accepted Charge or the melee rear cover state.
- A nonzero slot halves the amount before rounding (`48e1b8..48e1d0`,
  `48ead6..48eae9`, double `004ea490`). The same slot goes to severity
  (`48e220..48e232`, `48ec13..48ec23`), multiplying it by 1.25 for
  retreat or 1.5 for rout at `4629e6..462a00`.
- A later successful rout check still writes 2 and runs its stat effects.
  Short only runs the retreat check on a zero slot (`48e46d..48e483`),
  even if the attacker seed skipped the rout pass at `48e387`. Long
  rechecks a predicted retreat but keeps 2 (`48f1ee..48f205`).
  Ordinary return fire and the separate duel remain under #11.

## Shared forward fire (#67)

Use `shotFirePower` once for a nonempty target and pass each final amount to
`fireShot`. Check the draw count, first-slot surprise, stack choice and
independent spotting in a mixed stack. Leave return fire separate.

- Short loads the first defender at `48e116`, calls `004654d0` at `48e129`
  and scales EDI once for the attacker's initial outcome at `48e133..48e184`.
  The prediction and flank factors at `48e1bc..48e202` precede rounding.
  `48e216..48e21e` puts the result back in EDI and `48e2ee` loops to
  `48e1b8` with that amount for the next defender.
- Long loads the first defender at `48ea07` and calls `004654d0` at `48ea16`.
  `48ea2f` saves the result to `00519e68`. Every iteration reloads it at
  `48ea51`. After flank and prediction, `48eae9..48eb68` applies 0.75 to
  both targets or, for Just Artillery, 1.25 to Range > 1 and 0.25 to the
  other. A lone Range > 1 target gets 1.5. Indirect scaling uses each
  target's mark at `48eb98..48ebed` before rounding at `48ebfb`.
- Empty scatter still has no forward draw in the port. The counter-battery
  sequence and the ordinary return round are separate from this change.

## Ranged exchange and withdrawal (#67, #11)

One combat lane, in order. Reuse the firepower roll from Q16 at
`48e9a3` once per defender before the shared shot. Check short and
long fire separately. Split the short rout pass from retreat checks
(`48e387..48e47b`). Defer long defender movement until after both
sides' checks (`48f161..48f330`), refreshing each defender before
its check. Reuse the retreat resolver for the withdrawal at `48f3ea`
and keep its zero outcome on a successful move. Exercise the computer
answer at `4776e0` and the human question at `490cc4..490d16` after
the target choice. The duel and second attacker remain separate.

The unused defender amounts at `48e9ab` still advance the random
stream. Only their roll matters (Q16). Short goes straight to the
prediction pass at `48e0a4`.

### Artillery withdrawal (#11)

Use Q16's final hex and audience gates for both direct and indirect
orders. At `48eabb..48eac0` only a Range > 1 target gets the quarter
factor, before rounding. Withdrawal skips counterfire at `48edf0`.
A break takes its usual path. Otherwise `48f3dc..48f3f0` sends the
last standing gun to `00498be0` with its slot still zero. On success
record the move and captured supply (`498efd..498f0d`), with no
break history, break score, or flight. A trap changes the slot to
5 at `498e3b` and captures supplies and equipment at `498dc8`.

### Computer withdrawal answer (#11)

Q16 pins the audience and `4776e0` threshold. Use the defending seat
after scatter and stack choice. Roll once in 0..32767. The first Yes
is 31458, when the truncated percentage reaches 96. For the port's
two-computer campaigns use the same defending-seat answer as against
a human. The original's two-computer case remains unverified.

### Human withdrawal answer (#11)

`490bc9..490d16` asks the defender after impact and any 0x69 answer.
Keep the aimed hex, scatter and stack choice for both answers. Use
string 47 from the supplied resources. The port's Yes/No box omits
the separate title, as for Charge. During a computer turn suspend
order dispatch until the defender answers. No selects the normal
exchange and Yes passes withdrawal to the same order. 0x6b follows
in the same way (see below); the second attacking slot remains open.

### Counter-battery question and duel (#11)

**Question `0x6b` (`00490430`, `490d20..490e4d`).** It is reached
whenever `[0x4f9ee0]` is 0 after `490d16`, including when a class 9/10
unit in the hex skipped `0x6a` (`490cd8`), so it has its own gate. The
earlier rungs still apply: a hostile final hex (`490c00`) holding a
Range > 1 unit (`004911e0`, `490c59`). `490d34` zeroes `[0x4f9ee4]`.
The candidate is occupant 0, replaced by occupant 1 when the hex holds
two and occupant 1's Range is higher (`490d54..490dd0`; a tie keeps
occupant 0). If occupant 0 has Range < 2 the starting candidate is the
class flag `[esp+0x18]` (`490d8c`), a unit index; it is unreachable,
because `004911e0` then forces occupant 1 with the higher Range. The
candidate must be in formation 1 or class 11/12 (`490de2..490e09`),
within its Range of the attacker as measured by `[esp+0x2c]`, the
`00434080(attacker hex, aimed hex)` distance stored at `49055e` before
any scatter (`490e0b`), the attacker spotted (`+0xf4`, `490e1a`) and
the candidate's supply > 0 (`490e24`). Then `00483e50(0x6b, 2, 4,
string 389 "Artillery Duel Question", string 50 "Defender: Should we
counterfire the enemy's battery?")` (`490e40`); 6 sets `[0x4f9ee4]`
(`490e4d`). The computer answers 6 when `rand()*100 >> 15 <= 0x5a`
(`477711..477733`), its one draw after the `0x6a` draw.

**`[0x4f9ee4]` as argument 3 of `004654d0`.** Unused: with the frame
`sub esp,0x3c` plus four pushes, argument 3 is `[esp+0x58]`, and the
only argument reads are `[esp+0x50]`, `0x54`, `0x5c`, `0x60`, `0x64`
and the push-shifted `[esp+0x68]` at `46550d` (argument 6). The
decompile never references `param_3`. Nothing to port.

**Duel block (`48eda6..48f131`), per defender slot i.** It runs after
the attacker's terrain pair and supply −1 (`48ed55..48ed95`) and before
the checks (`48f137`). Entry: `[0x4f9ee4] != 0` (`48edb1`), that slot's
Range > 1 (`48edbe..48edea`), `[0x4f9ee0] == 0` (`48edf0`). No men,
formation or supply test: the order-time gates apply to the candidate
only, and a destroyed or supply-0 defender still fires (its
`004654d0` is 0 after one draw).
1. Clip `00403650(D[i], e70, 0)` (`48ee06`).
2. `DF = 004654d0(D[i], A0, [0x4f9ee4], 1, 1, 0)` (`48ee24`, one
   draw, stored `48ee2e`). Its scale-down block needs the shooter in
   formation 0 for both factors (`465699`, `4656c0`; see "Scale-down
   formation test (#456)").
3. ×0.25 / ×1/6 for DO[i] = 1 / 2, each rounded (`48ee31..48ee77`).
4. For each attacker slot j < `[0x519e7c]` (`48ee9b`):
   ×0.5 when `[0x519e40+4j]` ≠ 0 (`48eecb`; the defender outcome
   array indexed by the attacker slot, so DO[0] with one slot);
   by slot j's Range r: r > 1 and one slot ×1.5 (`4ea498`), r > 1 and
   two slots ×1.25 (`4ea4a0`), r ≤ 1 and two slots ×0.25
   (`48eee6..48ef36`); when D[i]'s weapon `Indirect?` (`+0x90`) is
   non-zero, LOS `00433350(D[i], e74)` against slot j's `+0xf4`:
   spotted without LOS ×0.7, unspotted ×0.4 or with LOS ×0.55
   (`48ef3a..48efc8`); round (`48efd6`, overwriting `ebx`, so slot 1
   starts from slot 0's rounded amount).
   `00462700(A[j], D[i], amount, AO[j], 0, 0)` (`48effd`: Prepared
   cover eligible); `00462a60(A[j], frac, 1, 99999, 0, &0x519e58[j])`
   (`48f044`: attacker counter, leader always rolled); hot-lead
   `004674e0`/`00467640(A[j], frac)` (`48f05b`, `48f070`); on a leader
   hit `00467c80(A[j], 99999, L, -2)` then `(D[i], A[j], L, -1)`.
5. When this gun's shots hit the leader (`[esp+0x1c]`, cleared per gun
   at `48ee79`, tested at `48f0c3`), clip `00403650(A0, e74, 6)`
   (`48f0d9`). Steps 1 and 5 therefore queue clips per gun, in slot order.
6. CR 0x1c on `[0x519e38 + 4*[0x519e7c]]` (`48f0e1..48f0fa`): the
   index is the inner counter after the loop, so with one slot it
   refreshes `0x519e3c`, which only the two-slot setup writes
   (`496086`) and which is otherwise stale (unit 0 at start). A0 is
   not refreshed here; its check refreshes it at `48f28c`.
7. D[i]'s supply −1 when positive (`48f110..48f11e`).

`0048e740` has no other defender fire at the attacker (Q16). The
short wrapper `0048dee0` has neither the block nor return fire.

**Port.** `counterBatteryCandidate` holds the question's gates and
`aiCounterBattery` the computer's draw; the shell asks after 0x6a
through the same pending defender question (`BattleScreenInput::
askCounterBattery`), so a human defender answers during a computer
turn and both computer seats roll. `resolveCounterBattery` is the
block over the attacker slots (A0, and A1 below). Like the bytes it never tests the
attacker's men, so a second gun still shoots at, rolls the leader of
and wears an attacker the first destroyed (`00462a60` calls `00462b80`
whatever the casualties, `462b46..462b63`). `AttackResult::
counterBatteryShots` lists each gun that fired, in slot order, with
whether its shots replaced the attacker's leader. The screen queues each
gun's counter-fire clip from that gun's own unit type, followed by the
attacker's leaderkilled clip when that gun's shots hit the leader (#459).
In a gun-and-infantry hex the gun sits in slot 1 (`495f9d..495fc0`), so
the clip does not use the primary defender. The 0x6b answer is not kept
for a later attack (see "A1 and `[0x4f9ee4]` persistence" below). The
screen draws the second animation pair (`490e6c..4911c7`, #308; av.md
"Ranged fire and impact"). `--grind-unit` asks neither artillery question, so
a ranged grind attacker takes no counter-battery fire.

Port bounds:
- Step 6, the CR 0x1c refresh of `[0x519e38 + 4*[0x519e7c]]`
  (`48f0e1..48f0fa`), is not ported (DEVIATION #470). With one slot it
  refreshes the stale `0x519e3c` (roster unit 0 from load, or the last
  A1); with two, DO[0]'s value read as a roster unit number.
- Computer against computer: the original appears to show the
  audience-2 boxes on every computer half. The port instead rolls the
  computer answer for the defending seat, as it has since #445.

#### A1 and `[0x4f9ee4]` persistence

Ruled B on #11 (2026-12-20); item 6 below is the re-read the port rests
on. **Port.** `resolveAttack` seeds A1 (`AttackResult::
secondAttackerIdx`) only when this attack's own 0x6b answer is Yes and
the attacker's hex holds two units. It then runs everything item 6
lists for it: the CR 1 refresh and Firepower terms, the duel with A0's
carried rounded amount (`resolveCounterBattery`), the check after A0's,
the resolution through `relocateBrokenAttacker`, the strip, `00462190`
(`comboMoraleAndVp`'s attacker slots), `0048f7a0` and the tail. A1's
x0.5 reads this attack's DO[1] when there are two defenders (ruling R1,
a faithful quirk); its seed is the mate's own `+0xac` (R3, as A0's,
#86). `AttackResult::attackerBreaks` lists each slot `00498990` broke,
in order, for the screen. DEVIATION (#470, deviations.md row 47): no
lingering answer and no A1 in melee or short attacks; DO[1] against a
lone gun reads 0; `48f0fa` is skipped (R2). Items 1-3 below describe
the original.

1. **The flag outlives the order.** `[0x4f9ee4]` (the 0x6b answer) is a
   process global. Writers:
   - `416c5e` zeroes it, with `[0x4f9ee0]`, `[0x4f9ee8]` and
     `[0x4f9ef0]`, at `416c58..416c79`. This happens only when the selected
     unit's Range ≥ 2, for every side including the AI (`47743f`), and
     before `00490430`, so a refused ranged order also clears it.
   - `490d34` zeroes it when the guns did not withdraw.
   - `490e4d` sets it on a Yes.
   - `44d3de` restores it from the order's command record (the same value).
   
   Melee and short orders never write it. Its 12 direct references lie
   in `00416c10`, `0044d2b0`, `0048e740`, `00490430`, `00495ea0` and
   `00496490`, and none of them is save or load code. A block copy that
   spans `0x4f9ee0` was not searched for. So it holds the last ranged order's answer through any number of
   melee and short attacks and across turns. In the original it also
   survives into the next battle of a session and across a load in the
   same session.
2. **Setup seeds A1 for every wrapper.** At `49601e..4960b8`, when
   `[0x4f9ee4] != 0` and the attacker's hex holds two units, the other
   occupant becomes A1. Setup sets `[0x519e3c]` to that unit and
   `[0x519e4c]` to its `+0xac`, and zeroes `0x519e5c`, `0x519e6c` and
   `0x519e8c`. It also sets `[0x519e7c]` to 2. This applies to the melee,
   short and long wrappers alike.
3. **Stale cells A1 reads:**
   - `0x519e3c` (A1's unit): the one-slot CR 0x1c at `48f0fa` refreshes
     it, so it holds the last A1, or unit 0 from program start.
   - `0x519e4c` (A1's outcome): read by melee's `48cd74` one-defender
     store and by the D1 volley's victim outcome. This is Stage 16
     ruling 3's bound, which the port stores and reads as 0.
   - `0x519e44` (DO[1]): the duel's ×0.5 for slot A1 reads it (`48eecb`
     indexes DO by attacker slot). Each wrapper's prediction loop writes
     DO only up to `[0x519e78]` (`48adf0`, `48c720`, `48e0ae`, `48e9cc`,
     each `mov [reg-4]` bounded by `cmp [0x519e78]`). Setup only reads
     `0x519e44`: `4960e9` is the class-3 collapse copy into `0x519e40`. So
     against a lone gun it holds DO[1] from the last two-defender attack,
     in any wrapper, as that attack's resolution left it.
   - With two slots, `48f0fa` refreshes `[0x519e38 + 8]` = `0x519e40`,
     which is DO[0]'s value (0, 1 or 2) used as a unit number: CR 0x1c on
     roster unit 0, 1 or 2.
4. **Readers of A1 outside `0048e740`:**
   - `00495ea0`: the stat9 refresh and Firepower-before sums at `496201`
     and `49627c`;
   - `00462190`: A1's casualty ratio and outcome weight;
   - `0048f7a0`: the after-report Firepower and Casualties;
   - `00498be0`: the attacker-slot trap marking at `498e58` and `498e75`.
     It is unreachable from `0048e740` (item 6);
   - `0048e740`'s tail: the attacker-slot loop deletes a slot whose
     `+0xac` is 5 (`48f6ad`/`48f6b7`, bounded at `48f6c3`, through
     `0046c670`). `48f618`/`48f622` is the defender loop (bounded at
     `48f62e`). The `0x519e7c` references at `48f8ab` and `48f94a` are
     `0048f7a0`'s report loops listed above.
   
   Inside `0048e740`, A1 takes the duel fire with the ×1.25 / ×0.25 stack
   terms. Slot 1 starts from slot 0's rounded amount, because `48efde`
   overwrites ebx. A1 also gets its own check (`48f25b`), resolution and
   relocation through `00498990(1)` (`48f41e`), break awards and history,
   and the `48f51b` strip.

   **Port.** `AttackResult` carries A1 beside A0: `secondAttackerIdx`,
   `secondAttackerOutcomeKind` (kSurrenderDestroy when the duel zeroed it,
   else its `00498990` kind) and one `attackerBreaks` entry per slot that
   `00498990` broke, A0 then A1. The shell presents each entry in that
   order: its flight's walk and notices up to the entry's
   `routFlightsEnd` / `routNoticesEnd`, or string 29 for a withdrawal
   (`498b21..498b53`), then its own Retreat clip (`498b38`, on the hex
   `00497550` placed it) or Rout clip (`497cdc`, on e70, only when the
   flight took the flight exit), with its own unit type. A destroyed A1
   queues no clip: no attacker surrender or destroy clip site exists in an
   attack (#474 covers A0's). The combat log writes one BRK line per
   broken slot, A0 then A1 (`attackerSlotOutcomes`).
5. **Network copy.** `00496490`'s second pair (`49694d`) runs only when
   `g_NetPlayerCount >= 2`.
6. **A1 inside one attack, re-read for ruling B (2026-12-20).**
   - Setup: `[0x519e7c]` starts at 1 (`496035`). With the flag set and
     the attacker's hex count `[+0x6363a0]` at 2 it becomes 2
     (`496074`), and the loop over both occupants (`49607a..4960b8`)
     skips A0 (`[0x6027a8]`, `49607c`). Each attacker slot gets
     `00467860` into `+0x7c` (`49620f`/`496224`) and then its
     Firepower-before term (`496274`, into `0x6026ac`), A0 then A1.
   - Duel terms: `004654d0(D, A0, ...)` (`48ee24`) reads victim terms
     from A0 only. The target factors key on the slot count
     (`48eeeb..48ef36`): with A1 present, a Range > 1 A0 takes ×1.25,
     not the lone ×1.5, and a Range ≤ 1 A1 takes ×0.25. A1's ×0.5 reads
     DO[1] (`48eecb`, `0x519e44`). That is this attack's own second
     defender when the hex holds two and stale against a lone gun. A1's
     severity slot is `[0x519e4c]` (`48efee`) and its casualties go to
     `0x519e5c` (`48f02a`). Hot lead (`48f05b`, `48f070`) and the leader
     history (`48f080..48f0a4`) take A1. A hit on A1's leader still
     queues the leaderkilled clip on A0 (`48f0d9`).
   - Marker: when `00462700`'s fraction exceeds 0.1 (`[0x4ea488]`),
     `48f016..48f022` runs `004b7ec0([esi+8], [0x519e74], 0)`. `esi` is
     the gun's defender-slot pointer (from `0x519e30`, `48edac`), so it
     marks `[0x519e38 + 4·gunSlot]`, not slot j: A0 for a gun in slot 0,
     and for a gun in slot 1 `0x519e3c`, which is A1 or, with one slot,
     the stale cell. It writes only the attacker hex's display id. The
     port models no `004b7ec0`.
   - Check (`48f25b..48f330`) runs only when a Range > 1 defender stood
     (`48f251`). It handles A0 completely, then A1, against the same
     D[L18]. Each slot gets CR 0x1c (`48f28c`), then `00463df0`. A rout
     sets slot 2 and `+0x74` (`48f2a7`, `48f2be`) and runs the marker
     `004b7ec0` on A0 for either slot (`48f2d0`). It then calls
     `004671a0(A_j, 0, 6)` and `hist(A_j, 99999, 0, 4)` and
     `hist(D[L18], A_j, 0, 5)`. A slot other than 2 then takes
     `00463f20` (`48f30e..48f323`).
   - Resolution (`48f42f..48f4cf`) runs per non-zero slot, after every
     defender:
     - slot 2: `+0xb0` 0 and `+0xac` 2, then `hist` codes 8/9;
     - slot 1: `hist` codes 6/7;
     - either slot then calls `00498990(j)`.
     
     `00498990` indexes `[0x519e38 + 4j]` and `[0x519e48 + 4j]`
     throughout (`4989b8`, `498a7b`, `498b21`, `498bb4`) from hex
     `[0x519e74]`. `004dca30` refuses an occupancy of 2 (`4dcaa5`), so
     the own-hex probe fails while both units are still on the hex.
     An A0 the duel destroyed has not been taken off the hex by then, so
     it counts too. Port bound: the port evicts a unit when its
     men reach 0 (`applyCasualtySeverity`), so A1 sees occupancy 1 there.
   - Strip (`48f51b`): every attacker slot must be non-zero.
   - `00462190` copies each slot's record (`4621b0..4621f8`). It weighs
     each slot's casualty ratio (`0x519e58 + 4j`: `46224a..4622a7`,
     `46250d..`) and its outcome (`0x519e48 + 4j`: `46231d..46238c`,
     `4625f9..462668`), rounding each slot separately.
   - `0048f7a0` adds each slot's Firepower-after (`48f914`) and trapped
     strength (`48f93e`).
   - Tail (`48f63e..48f6c9`): only A0's entry steps `+0xd4` (`48f65b`).
     Every slot whose `+0xac` is 5 is deleted (`48f6ad`/`48f6b7`). The
     selection is A0 only (`48f6cb..48f738`).
   - `00498be0`'s attacker marking (`498e54..498e79`) is unreachable from
     `0048e740`. It needs argument 2 non-zero (`ebx` from `[esp+0x24]`
     at `498c56`, tested at `498e1d`). `48f3ea` pushes `esi`, which is
     zeroed at `48f336`.

Example in player terms: your battery and an infantry regiment share a
hex. The battery shells an enemy battery, and the enemy answers Yes to
counterfire. In the original both of your units are hit: the battery at
×1.25 and the infantry at ×0.25. Each checks morale and can retreat. The
infantry's ×0.5 depends on whether the second defender of some earlier
two-unit attack, anyone's and at any time, was left retreating. Then,
until any player makes another ranged attack, even next turn, every melee
or short attack from a two-unit hex treats the attacker's stack mate as a
second attacker. Its morale is refreshed, it counts in the morale and VP
totals and the after-combat report, and a one-defender melee stores its
outcome instead of 0.

**#67 closure.** Every ranged-wrapper item of #67 is now ported:

| #67 item | Ported in |
|---|---|
| 1. No ordinary return fire in `0048e740` | this section (#11) |
| 2. Per-defender rear/surprise x1.5 (`48e1fa`/`48eaa9`) | 41ebce3 (#410) |
| 3. Own `00464330` pre-fire outcomes | 12edb8f (#425); order 7ea200f (#440), 9d8111b (#441), 1fa0348 (#442) |
| 4. `00462190` over every defender slot | 0284224 (#416) |
| 5. `464107` supply conjunct | 7313c32 (#412), `supplyRaisesThresholds` |
| 6. Ranged attacker check and difficulty | b864fca (Stage 17) |
| 7. Notice (490817) before `0x69` | cab6a4b (#402) |
| Lone-artillery x1.5 (`48eb50`) | f9a61ea (#411) |
| Shared forward roll (`48e21e`, Stage 29 lead) | 2e2aa91 (#428) |

### Scale-down formation test (#456)

`004654d0` enters its scale-down block when arg 4 is non-zero (`465685`), then tests the shooter's live
`+0xb0` for each factor: ×0.1 (`4ea1c8`) for Range > 1 only when `465699 cmp [unit+0xb0],0; jne`, and
×1/3 (`4ea350`) for class 1 or 2 only when `4656c0` passes the same test. `00465830` does the same under
its arg 3 (`465986`/`465990`, `4659a8..4659c5`; decomp lines 40-47). Call sites, from `--xref`:

| Function | Flag set (F arg 4 / H arg 3 = 1) | Flag 0 |
|---|---|---|
| `004654d0` (F) | `48adc4`, `48c7cd`, `48ca8c` (melee volleys), `48ee24` (counter-battery) | `4641cc`, `4645fc`, `46490f` (morale estimates), `46549c` (`00465420`, called from `4641ea`, `46461a`, `46492d`, all 0), `48b053`, `48e129`, `48e9a3`, `48ea16` |
| `00465830` (H) | `48b94a`, `48d385`, `48d6a5` | `48bbe4` |

`48e9a3`, `48ea16` and `48ee24` pass `[0x4f9ee4]` as arg 3; the flag is the literal arg 4.

Oracle check (HARDEE1 a2-a5, `re/extracted/dyntrace-oracle-w3/`): the defender, Hall's Bde, is class 1 in
formation 1. Its dumped DF0 (`[0x519e60]`, taken at `48adc4`) divided by the port's deterministic amount is
0.92, 1.14, 1.01 and 0.91, all inside the `(rand() % 40 + 80) * 0.01` term of `00466490`. With the x1/3 the
ratios would be 2.8 to 3.5. `melee_oracle_test.cpp` asserts this ("#456"). Port: `firePowerCore` applies each factor
only while the shooter's formation is 0, read when the shot is computed, and every call site passes its
literal flag (the counter-battery call passes true).
