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
- **drllos.c** (`00433440`) line-of-sight — placed as a module-seed tag only.
- **terrmod.c** (`004b4f40`) — was a module-seed tag; named in Task 19 as
  `ui_TerrainModDlgApply` (the scenario editor's terrain-mod apply: writes
  `g_TerrainMods[gCurTerrMod]` from 5 edit controls and stamps the hex's
  terrmod-index slot — see tmd.md/mhx.md field 16).

Addresses/paraphrase only; no decompiled bodies. Rows in
`functions.d/combat.tsv`, `globals.d/combat.tsv`, `comments.d/combat.tsv`.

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
melee/charge vs artillery-duel take different arms.

`combat_LoopThroughDefendersWithRule` (`00426eb0`) + `combat_ShortCircuitCheck`
(`00426e60`) are the helper pair that applies a rule to every defender in the
hex and aborts the sequence when `g_CombatAborted` (`004ee838`) is set.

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
| current strength (men) | +0x5e, `short` | +0xbc, `int` |
| current hex | +0x50 | +0x8c |
| side | +0x00, `byte` (0=Confed) | +0xb4, `int` |
| flags / dug-in | +0x54 (bit 0x40) | +0xd0 (`!= 0` test) |

So a Stage 6 port cannot use one `UnitRecord` shape for both paths: the local
engine works on a compacted on-board copy, the network engine on the full
roster record. The stat globals `g_CombatWeaponPwrTable`/`g_CombatLeaderTable`
likewise belong to the on-board path; the DRL path resolves stats off the
roster record. Reconcile both layouts before porting either engine.

## The two formulas Stage 6 must port exactly

### Fire power (FORMULA.C `f_fire_power_*`)

`combat_FirePowerAttackCalc` (`004c6240`) dispatches on unit class (byte +8) to:
`combat_FpInfDefendAndCavalry` (`004c65a0`), `combat_FpInfAttackAndCavalry`
(`004c6970`), `combat_FpCavDismountedAttack` (`004ca010`), or the artillery
`combat_WeapHthcf` (`004ca250`). Gated by supply (unit +0x68 != 0, else
firepower = 0, "Out of supply"). Shape:

```
firePower = f( leaderInfluence + experience + quality + morale,
               weaponPower, terrainCover, organization, health, numMen )
```

built as a product of stat-derived factors scaled by float constants
(`_DAT_004ea6e8/700/708/710`). See the `004c65a0` plate.

### Casualties (`combat_TakeEffectOfBeingShot` `004231c0`)

```
pct_casualties = ( firePower - cover*8*firePower*k1 ) / ( defenderStrength * k2 )
clamp to [0,1]
menKilled = round( pct_casualties * origMen ), modulated by _rand(), capped at origMen
unitStrength(+0x5e) -= menKilled ; killed/wounded split into per-side totals
```

`k1/k2` = `_DAT_004ea080` / `_DAT_004ea088`. Calls the game `_rand` at
`00486aa0`. See the `004231c0` plate.

## rand call-site inventory (game `_rand` = 00486aa0)

Combat-lane callers of `00486aa0` (from `callgraph.txt`):

| addr | function | role of the roll |
|---|---|---|
| `004231c0` | `combat_TakeEffectOfBeingShot` | casualty randomization (Combat.c) |
| `00423af0` | `combat_LeaderDeathCheck` | leader-death chance (Combat.c) |
| `00492e90` | `combat_DrlLeaderDeathCheck` | leader-death chance (combatrl.c) |
| `00493a80` | `combat_DrlTakeEffectOfBeingShot` | casualty randomization (combatrl.c) |
| `004c78a0`, `004c7b10`, `004c9200` | FORMULA.C (un-named interiors) | in-formula rolls; leave to detailed FORMULA pass (`004c9200` named `combat_MyRandom` in Task 18.5 — leaked name `f_my_random`; note the `g_fixed_random` `004fdc2c` override that forces a roll of 100 — see [net.md](net.md)) |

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
| +0x91 | (mounted/dismounted-ish flag) | +0x80 | history-stat accumulator |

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
  table (`g_CombatLeaderTable` `005f44c8`, influence at +0x2e). **Caveat:** the
  0x68 stride does not match loader `g_WeaponTable` (`007d0fc8`, 0xdc/rec) — the
  in-combat tables may be a derived/compacted view. Reconcile in Stage 6.
- **UNITTYPE combat-modifier columns feed terrain cover.** Terrain type per hex
  (grid `DAT_005e176a`/`DAT_005e176c`, stride 0x1c, indexed `row*0x32+col`)
  selects into the unit-type record (`FUN_00486870` base, stride 0x66) at +0x27
  (natural cover) or +0x2e (prepared/dug-in cover). That "cover" value is the
  `cover` operand in the casualty formula. This is the UNITTYPE "combat-modifier
  flags" columns (spread.md) in action.

## Where losses go — three accumulator sets (they are not the same counter)

A porter sees casualties written to three distinct groups of globals; they
count different things and coexist:

1. **Per-combat, keyed by combat role** — `g_AttackerCasualties` (`006026bc`)
   and `g_DefenderCasualties` (`006026c0`), rowed. `combat_TakeEffectOfBeingShot`
   adds this attack's men-lost to the *attacker* total when the attacker is the
   one being shot (param_3==0) and to the *defender* total when the defender is
   (param_3!=0); `combat_DoTheCombat` also adds an eliminated attacker's whole
   remaining strength to `g_AttackerCasualties`. These are the running totals for
   the current attack's bookkeeping (role-based, not side-based).
2. **Per-side battle totals, two sub-totals each** — Confederate
   `_DAT_005f413c`/`_DAT_005e1754`, Union `_DAT_005f4140`/`_DAT_005e1758`.
   `combat_TakeEffectOfBeingShot` adds to these keyed by the unit's *side* byte
   (not its combat role), as two `__ftol` sub-totals (killed vs wounded split,
   assignment unpinned — see open questions). Cumulative across the battle; these
   feed the after-action CONFEDERATE/UNION LOSSES report (state lane). Left
   un-rowed pending the killed/wounded pinning.
3. **Per-side elimination tally** — Confederate `_DAT_005f4184`, Union
   `_DAT_005f4188`. `combat_DoTheCombat` adds here *only* on the unit-eliminated
   path (attacker that cannot retreat, `combat_GetRetreatHex` == -1): the whole
   remaining strength of the destroyed unit, keyed by side. So an eliminated
   attacker's men land in set 1 (`g_AttackerCasualties`), set 2 (its side pair),
   and set 3 (its side elimination tally) at once. Left un-rowed.

So: set 1 = this-attack role totals (rowed), set 2 = per-side battle report
totals, set 3 = per-side "units wiped out" subset of set 2. Only set 1 is a
per-combat counter; sets 2 and 3 are cumulative per-side.

## Open questions / unresolved

- Killed-vs-wounded split (accumulator set 2 above): the two `__ftol` sub-totals
  per side (`005f413c`/`005e1754` Confederate, `005f4140`/`005e1758` Union) are a
  killed-vs-wounded split, but which is which needs the float constants. Un-rowed.
- The exact float constants (`_DAT_004ea080/088/6e8/700/708/710`) and the precise
  factor combination in the fire-power product are needed for a byte-exact Stage 6
  port — a focused FORMULA.C arithmetic pass (with the FPU ops) should extract
  them; only the *shape* is captured here.
- FORMULA.C interiors `004c78a0/004c7b10` (rand rolls) not individually
  named — left to that detailed pass. (`004c9200` named `combat_MyRandom` in
  Task 18.5 — leaked name `f_my_random`; note the `g_fixed_random` `004fdc2c`
  override that forces a roll of 100 — see [net.md](net.md).)
- `g_CombatType` (`004ee800`) value meanings (1..0xe) are inferred as
  fire/melee/charge/artillery families from the branch structure of
  `combat_DoTheCombat`; not individually pinned to labels.

## For the ai lane (Task 15)

The AI attacks through the **same** `combat_CanWeAttackThisHex` /
`combat_DoTheCombat` path the human uses (ai decides target + issues the order;
combat resolves it). `g_AttackingUnitNum`/`g_HexBeingAttacked` are the handoff
globals. AI fire-power *estimation* likely calls the FORMULA.C `f_fire_power_*`
functions directly to score candidate attacks — worth grepping ai modules for
callers of `004c6240`/`004c65a0`.
