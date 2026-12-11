# Stage 56 lane rules: pins (#307, #218, #201)

Raw bytes via `re/export/stage15-evidence/disasm.py` (Cwg2.exe).

## #307 `input_ApplyRestCommand` 0044cbf0

The command record: `[esi]` unit, `[esi+4]` tier, `[esi+8]` flag (`0044c330(dest, unit, tier, flag, 1)` copies the
three words at `44c359..44c374`).

| Site | Fact |
|---|---|
| `44cc15` | `004bb690(unit)` pre-check; 0 skips to the end (`44cd37`). |
| `44cc2f..44cc51` | Voice `audio_PlayUnitSfx(unit, 6, 1)` only when `004b79b0(unit)` (visible) && `[esi+8] == 0` && `004c0a10() == 0` (ai_IsAutoPlayEnabled). |
| `44cc60` | `004bb760(unit, tier)` applies the rest, on every seat. |
| `44cc88..44ccc1` | When the selection is visible: `[esi+8] != 0` goes to the end; else, only if autoplay == 0, `004175e0(-1, sel)` (select-and-sync, reaches 0042af20: the Charge reset) and `00485680(300)` (the pause). |
| `44ccc4..44cd05` | The tail, when `[esi+8] == 0`: `0044a670(unit) == 0` and unit side == current side, MP := 0 and `0044a630` (no autoplay test; 0044a630 itself does nothing under autoplay). |
| `44cd0d..44cd31` | Auto-select: `[0x5f3e05] && [0x5f4e58] == 0` then WM_COMMAND 0x9c9e. |

Callers of `0044c330` and their flag: AI Rest arm `47712e`, `4771ad` (`[esp+0x24] := 0`), the Rest button `4bb17e`
(0), the idle-unit sweep `4c024c` (`[esp+0x20] := 1`, at `4c022d`). Only the sweep's is silent by the flag.

So a computer half's Rest has no voice, no select-and-sync (no Charge reset) and no pause. The computer's Rest is
preceded by the executor's own select (00476e60 case 5, input_SelectUnitAndSync), which resets Charge anyway,
so the missing reset in the handler changes nothing for the AI. The Dig In handler 0044cda0 has no autoplay test.

## #218 `loader_ResolveRosterRefs` 00408b70, unit pass (`408be9..408cbe`, unit stride 0xf8, esi = unit+4)

- `408bfc..408c2e`: for every org j (no break): `org.id == unit+4` (.UDT f1) -> unit+8 := j and org+0xd0 := unit;
  `org.id == unit+0xc0` (.UDT f22) -> unit+0xc4 := j and org+0xd0 := unit. Both joins are LAST-match, and
  org+0xd0 is written on every org with the id.
- `408c3e..408c53` (unit type +0x58), `408c64..408c7c` (weapon +0x60): first match (break).
- `408c92..408caf`: leader +0x68 -> +0x6c, no break (last match), +0x80 := 1 on every row.
- Org pass `408dd9..408e16` (ancestor ids +0x90/+0x98/+0xa0 -> +0x94/+0x9c/+0xa4): no break, last match.
- Leader pass `408e61..408e78` (+0x84 -> +0x88): first match (break). Not modelled by Roster's org map.

Port users of `Roster::orgIdToIndex_`: `orgIndex` (unit +8; battle_state, ai_planner, unit_cycle, battle_hud,
battle_screen) and `orgIndexById` (unit +0xc4). Both are the last-match joins above.

Corpus: `scan_org_ids.py` finds 0 repeated org ids in 215 .ORG files (scenarios and shipped saves). The campaign
merge (`mergeOrgs`) appends only on a by-id miss, so a campaign army never gains a duplicate. Nothing can
differ in play; the port follows the bytes (one line). Org +0xd0 on every duplicate is pinned, not ported.

## #201 the benched commander, remaining paths (not ported: needs a ruling)

Paths (bytes from #201 and pins-interlude; nothing new needed to state them):
1. Stale f18 after an in-battle tier-2 promotion: `00463600` writes only the org's commander (`463630`) and the
   unit's leader (`46366f`), never f18, so a brigade commander P promoted to his division keeps f18 on his
   brigade B, and B's refill Q commands it. At the reload, the division's file commander (the casualty,
   unavailable) takes the unavailable arm `4ad94b..4ad96c`: the division is vacated, P loses it. B's file
   commander is P: `004addd0(P)` finds B through f18 (flag 1), `4ad91a` `cmp eax,ebp; je 4ad99b` skips the
   install. P is f18 of B, so tier 5 never frees him and he is in no pool.
2. pins-interlude §11 draft 4: a healed wounded pool leader's fill `004acc40 -> 004ad5b0(+0x88)` runs the tier
   chain on his pool's org and displaces its healthy commander C, who is that org's f18. The next reload's
   relink takes the same `4ad91a` self hit.

Corpus count on this tree (temporary stderr counter in reloadRoster, reverted; benched = available, f18 of some
org, no org's commander, in no pool; both armies summed; the most over the run's reloads; columns are the
`--side` the headless run was given):

| campaign | --side 0 | --side 1 |
|---|---|---|
| 62_EAST | 17 | 18 |
| 63_TENN | 20 | 19 |
| ALL_WAR | 144 | 5 |
| ALLEAST | 44 | 47 |
| ALLWEST | 118 | 9 |
| ATLANTA | 133 | 127 |
| BIGEAST | 43 | 42 |
| BIGWAR | 57 | 52 |
| BIGWEST | 54 | 59 |
| BULLRUN | 0 | 0 |
| LEES1ST | 8 | 11 |
| LEES2ND | 12 | 12 |
| PENINSU | 14 | 10 |
| SHILOH | 1 | 1 |
| VALLEY | 0 | 0 |
| VICKS | 8 | 1 |
| WILDERN | (no reload) | (no reload) |

ALLWEST --side 0, both armies, per reload: 1 4 4 9 11 13 13 18 25 22 27 38 54 70 94 116 118.
