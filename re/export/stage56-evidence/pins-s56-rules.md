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
| `44cc88..44ccc1` | When the selection is visible: `[esi+8] != 0` goes to the end; else, only if autoplay == 0, `004175e0(-1, sel)` (select-and-sync, reaches 0042af20: the Charge reset) and `00485680(300)` (a 300 ms busy wait: `00485980` loops on timeGetTime, pumping `004afef0` every 50 ms). |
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

Corpus count (`bench_count.sh` over a build with `bench_instrument.patch`, reverted after; `bench_count.log`).
Benched = available (not out of action, health > 0), f18 of some org, no org's commander, in no pool; both
armies summed. The next battle's own .ORG/.LDR records hold 0 benched leaders in every campaign (`file_max=0`),
so every count is made by the campaign. Each of the 1342 leaders newly benched at a reload commanded, before
that reload, an org other than his f18 org, and lost that command at the reload: the stale-f18 path.

Worked case (ALLWEST --side 0, the reload into VNav3h, battle 3): E.P. Wood (60025), colonel and f18 of the
17th IL (60016), was promoted by tier 2 to Raith's Bde (60015) when Raith fell; F.M. Smith (60026, the 17th IL's
pool) took the regiment. VNAV3H.ORG names J. Raith for the brigade and Smith as the 17th IL's commander and f18;
Wood is not in VNav3h's files. The merge's update arm keeps the army's f18 (Wood); Raith, available again, takes
his brigade back (free arm); Smith's relink is a self hit. Wood ends healthy, f18 of the 17th IL, commanding
nothing and in no pool. Being f18 keeps him referenced, so tier 5 never frees him: benched for the campaign.
The 17th IL is not vacant (Smith holds it), contrary to #201's "leaves that org vacant" for this case; where the
battle-end vacate (#189) emptied the f18 org, the vacancy fill gives it to someone else (e.g. 20025's org 20016).

## Review item: does Rest, Dig In or Formation change a stat9 input after its own store? (#103)

`00467860`'s inputs (port `refreshUnitMorale`): stat7/8/10/11, the leader blend, men/origMen, the own-hex
terrain Morale term (TERRFX row by terrain, class and **formation**, `00414c40` reads `+0xb0`), historyStat.

- **Rest** `004bb760`: the buff, then the store `4bb859`; after it only MP. `0044cbf0` then credits history
  (`00467c80(unit, 99999, 0, 0xf)`, `44cc74`), which #42 has not ported, so the port's store is final today.
  When #42 lands: the original's re-store is the tail `004175e0` at `44ccaf`, human half only (autoplay gate).
- **Dig In** `004bc690`: the store `4bc76b`; the dug-in flag and MP are not inputs. Its history credit (kind
  `0xe`) is #42's too. No difference today.
- **Formation** `0045dc00`: the store `45de1e..45de2c` runs BEFORE the flip (`45de30..45de4f`), then the tail
  `45dee7 call 004175e0(-1, unit)` with no autoplay test. `004175e0` is `0044a790(-1, unit, 0)` then
  `0042af20` (`4175f6`, `4175fe`), and `0044a790` repaints the unit's panel synchronously (`44a8a0 call
  0049de60`), whose draw stores a refreshed stat9 (`49d31b` / `49c6e3`) with the NEW formation. The port
  refreshes only at the pre-flip point (`applyFormationToggle`) and `issueFormationToggle` does not
  re-store. TERRFX Morale differs between formations for 93 of 289 terrain x class keys, so stat9 can differ
  until the next store. **Yes: To file.**
