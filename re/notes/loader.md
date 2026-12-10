# Loader lane — file-format loaders mapped against docs/formats

Binds every format in `docs/formats/INDEX.md` to the `Cwg2.exe` function that
parses its bytes. Addresses and paraphrase only; no decompiled bodies.

## How the data pipeline fits together

The runtime reads a scenario through **one INI manifest that names its parts**.
`loader_ReadNscScenario` (`00405080`, newscen.c) opens a `.NSC`, reads it line by
line, and for each `key=value` dispatches the value (a sibling filename) to a
per-format parser. Everything funnels through two shared helpers:

- `loader_ResolveDataFile` (`00473890`) — turns a bare filename into a full path
  by probing the data subdirs (`spread/ scenario/ savegame/ campaign/ netsaves/`;
  base index chooses which), existence-checks with retry, else error-dialog +
  WM_QUIT. **The common front door to every data-file open.**
- `loader_CountDataRows` (`00474dc0`) — pre-counts a tab table's data rows
  (first token an int in `(0, 1e6)`) so the row parser can size its allocation
  before reading.

Two file families:
- **Tab-separated roster/map tables** (`.UDT .LDR .ORG .MHX .MLB .TMD`,
  `SPREAD/*.TXT`): one record per line, `atoi` first token as id/filter, `strtok`
  on tab, comma sub-lists split by `loader_GetSubField` (`00475560`).
- **INI key=value** (`.NSC .SCF .MPF .CMP`, `data.dat`): per-line `key=value`
  match, first-N-char key compare, copy the value.

After a roster load, `loader_ResolveRosterRefs` (`00408b70`) links id
cross-references (unit→org/unittype/weapon/leader) into array indices.

## Format → loader coverage (every INDEX.md format)

| Format | Loader (addr) | Confidence | Notes / evidence |
|---|---|---|---|
| `.NSC` | `loader_ReadNscScenario` `00405080` | confirmed | manifest dispatcher; 8 keys match nsc.md exactly |
| `.SCF` | `loader_ReadScfMetadata` `00471f80` | confirmed | `filename`/`full_filename`/`description`… INI keys (scf.md) |
| `.MPF` | `loader_ReadMpfMapInfo` `004a08f0` | confirmed | `xsize`/`ysize`/`description` → `g_MapInfo` (mpf.md, 3/3 keys) |
| `.MHX` | `loader_ReadMhxHexGrid` `00413d10` | confirmed | 21 fields; comma-lists at 3/8/10/18; hex idx = col×100+row (mhx.md) |
| `.TMD` | `loader_ReadTmdTerrainMods` `00413880` | confirmed | **exactly 72 rows × 5 ints** — see tmd.md correction below |
| `.MLB` | `loader_ReadMlbLabels` `004136e0` | confirmed | id + text; embedded-CRLF empty labels tolerated (mlb.md) |
| `.UDT` | `loader_ReadUdtUnits` `00405ff0` | confirmed | 35 fields; str 2/3; field 16 6-digit split (udt.md). Task 18 flip: `00407be0` is the write-side per-save .UDT emitter (`save_WriteUdtUnits`, see [campaign.md](campaign.md)), not a post-load validator; "Bad .udt entry found" is the write-time skip of units with unresolvable org ids |
| `.LDR` | `loader_ReadLdrLeaders` `00407040` | confirmed | 19-col file, engine reads 18 (field 18 unused) (ldr.md) |
| `.ORG` | `loader_ReadOrgChart` `00406580` | confirmed | 25 fields; leaderPool int[4] at field 19 (org.md) |
| `.FTD` | `loader_ReadFtdTextScenario` `00471b30` (+ campaign-dir sibling `loader_ReadFtdTextCampaign` `00471a30`) | probable | raw-blob readers, located and named in Task 19 (rows reclaimed from ui.tsv): whole file read into a NUL-terminated blob at scenario-info +0x82c — still no field parser, by design (ftd.md) |
| `.OVW` | — (render/sprite lane) | deferred | PCX thumbnail; decoded by the shared image decoder (Task 11), not a loader-lane byte parser. Anchor for Task 11: the `.OVW` filename is carried by the `overview=` key (read at `004d3ff0`, also `.SAF`/`.CMP`); the only `%s.ovw` string ref is in `loader_DeleteScenarioFiles` (`004d53f0`, cleanup). No direct PCX load site found in the loader lane — Task 11 to locate via the `overview=` value / PCX signature |
| `.CMP` | `loader_ReadCmpCampaign` `004a6980` | confirmed | campaign/fullname/database(→.BTL)/portrait(→.MRT) keys (cmp.md) |
| `.BTL` | campaign lane `004a6590`/`004a6810` | confirmed | battle-outcome table; named in Task 18: `campaign_ReadBtlNextBattle`/`campaign_ReadBtlFirstBattle` (see [campaign.md](campaign.md)) |
| `.MRT` | — (render/sprite lane) | deferred | IFF `FORM…PBM ` 640×480 image; decoded by the shared `.LBM`/IFF decoder (Task 11). `loadsave.mrt`/`default.mrt` at `004d7ba0` |
| `.SAV`/`.SAF`/`.CPS` | save lane (Task 18); `.SAF` reuses `loader_ReadScfMetadata` `00471f80` | partial | `.SAF` is a `.SCF` superset (scf.md) — same parser handles it; `.SAV` manifest (nsc-superset keys) + `.CPS` (0 bytes) are save-lane |
| `SPREAD/*.TXT` | `loader_ReadSpreadTables` `004a0de0` (+ `004a10e0` tileinfo) | confirmed | reads all 13 tables; per-table parsers named below (spread.md) |
| `Data.dat` | `loader_ReadDataDat` `0047f660` | confirmed | Parse.c; `[Campaign]`/`[Battle]` sections (data-dat.md) |

**Key matching and `description=` (Stage 52, #278).** The `.SCF`, `.CMP` and `.MPF` readers (`00471f80`,
`00471c30`, `004a6980`, `004a08f0`) match each key case-sensitively at column 0 of an `fgets` line from a file
opened `"rt"`, and take the value as the rest of the line, untrimmed (`Data.dat`'s `0047f660` is not pinned).
`description=` is the one repeated key: `00471f80` (`4720b2..472101`, into `+0x46`), `00471c30` (`471d62..`,
`+0x46`) and `004a6980` (`4a6b6a..4a6bbf`, `+0xec`) strcat each value with no separator and then strip `\n`.
The shipped lines are fixed-width chunks that split words ("35,000 poo" + "rly-trained"), so the port
concatenates the raw values (`IniDoc::concatenated`). `.MPF` `description=` and `text=` are strcpy'd (last
line wins). Evidence: `re/export/stage52-evidence/pins-s52-text.md` §1.

**Acceptance:** every INDEX.md format has a row. 12 formats have a confirmed
loader-lane byte parser; `.SAF` reuses the `.SCF` parser; `.BTL`/`.SAV` are
located but left to the campaign/save lane (Task 18); `.OVW`/`.MRT` are image
decodes owned by render/sprite (Task 11); `.FTD`'s raw-blob readers were
located and named in Task 19 (`00471b30`/`00471a30`) — it still has no field
parser, by design.

### SPREAD/*.TXT per-table parsers (all called by `004a0de0`)

| Table | Parser | Row size | → global |
|---|---|---|---|
| TERRFX | `loader_ReadTerrFx` `00412e20` | — | — |
| TRANSFX | `loader_ReadTransFx` `00413550` | 0x10 | `007d05c0` |
| TILEINFO | `loader_ReadTileInfoRows` `004131e0` (via `loader_ReadTileInfo` `004a10e0`) | 0x70 | `g_TileInfoTable 007d05c4` |
| RANK | `loader_ReadRankTable` `00407390` | 0x2c | `g_RankTable 007d0ce0` |
| BRANCH | `loader_ReadBranchTable` `004074d0` | 0x18c | `g_BranchTable 007d0cd8` |
| UNITTYPE | `loader_ReadUnitTypeTable` `00406df0` | 0x64 | `g_UnitTypeTable 007d0d0c` |
| WEAPON | `loader_ReadWeaponTable` `00406960` | 0xdc | `g_WeaponTable 007d0fc8` |
| TURNTIME | `loader_ReadTurnTimeTable` `00470580` | — | `007d0cec/007d0d10` |
| MUSIC/SOUNDFX/VIDEO | `004aec30`/`004aee00`/`00403890` | — | audio/video lane (thin cue lists) |

## Loaded globals (see globals.d/loader.tsv)

Roster tables (per-scenario, freed+realloc'd on each load):
`g_UnitDataTable 007d0fc0` (0xf8/rec) + `g_NumUnits 007d0bd8`,
`g_OrgTable 007d0fc4` (0xe8/rec) + `g_NumOrgs 007d0bd4`,
`g_LeaderTable 007d0d04` (0xa0/rec) + `g_NumLeaders 007d0ce8`,
`g_MapHexGrid 00636340` (0x2a-dword/hex, indexed col×100+row),
`g_MapLabels 00604d30` + `g_NumMapLabels 0060f910`, `g_TerrainMods 007d05d0`,
`g_MapInfo 00518630`.
Rule tables (loaded once at startup): `g_UnitTypeTable`, `g_WeaponTable`
(+ `g_NumWeapons 007d24ec` = `num_of_weapons_in_db`), `g_RankTable`,
`g_BranchTable`, `g_TileInfoTable` (+ `g_NumTileInfo 006258b0`).
Assert strings confirm `gUnitDataTable`, `gOrgTable`, `gUnitTypeTable`,
`gNumOrgs`.

## Struct sketches (for Task 19 types.h consideration)

- **UnitRecord** — 0xf8 bytes (62 dwords). The .UDT `id` (field 0) is at record
  dword offset **0**. The hex placement is a *separate* (col,row) pair at record
  dword offset **0x90/0x94** (indices 0x24/0x25) — the parser computes the
  occupancy hex as `rec[0x24]*100 + rec[0x25]`, gated by `rec[0x26]==0`. So
  "offset 0" is only the id; do not conflate it with the placement pair. `name`
  string (case 2), `commandStructure` string (case 3), field-16 stored as 6
  individual digit **bytes** (not an int); resolved table indices are written
  next to the raw ids by `loader_ResolveRosterRefs`.
- **OrgRecord** — 0xe8 bytes (58 dwords). id @0, name/path strings (cases 1/2),
  leaderPool int[4] (case 19) at `+0xb0`.
- **LeaderRecord** — 0xa0 bytes (40 dwords). id, name/unitName strings, four
  {0,1} flags (fields 14-17). File has 19 cols; **engine consumes 18** (col 18
  is never read — matches ldr.md's unpinned field 18).
- **MapHex** — 0x2a-dword (168-byte) stride, addressed by `col*100 + row`. The
  4 comma sub-list fields (3/8/10/18) land in sub-arrays; the per-hex unit
  occupancy list lives at `+0x60` (`006363a0`), written by the UDT loader.
- **MapInfo** (.MPF) — `{int xsize; int ysize; char description[…];}`.
- **TerrainMod** (.TMD) — `int[5]`, a fixed 72-entry array.

## Corrections & findings

- **`docs/formats/tmd.md` updated** (this commit): the engine's `.TMD` reader
  `00413880` consumes **exactly 72 rows × 5 ints** and errors ("Not enough
  entries") if the file is shorter — pinning `.TMD` as a fixed 72-row table with
  the same shape as `SPREAD/TERRMOD.TXT`, not a variable-length instance list.
  Added a "Stage 3 cross-check" section citing the address.
- **`clusters.md` mislabel:** `004d53f0` is the scenario working-file **cleanup**
  (`DeleteFileA` on `%s.{pbm,sav,saf,mhx,udt,ldr,ovw,org,cps}`), not "the
  scenario file-set loader." The real loader is `loader_ReadNscScenario`
  (`00405080`). Kept `004d53f0` named `loader_DeleteScenarioFiles` with a note.
  Note it also touches the **save** working-set (`%s.sav`/`.saf`/`.cps`) and
  chdirs into the savegame/netsaves dir, so the save lane (Task 18) may want to
  re-home or co-own it.
- **`.LDR` field 18 unused:** the shipped engine reads only 18 of the 19 `.LDR`
  columns — corroborates ldr.md leaving field 18 unpinned.

## Phase 3 leads

- **Echelon-id / parentOrgId resolution (udt.md, org.md open question):**
  `loader_ResolveRosterRefs` (`00408b70`) is the site. It linear-searches a
  unit's `parentOrgId` against `g_OrgTable` ids; a hit stores the org's array
  index, a miss leaves the 99999 sentinel. The closed `UNITTYPE.TXT` id set
  ({1001-1012, 2001-2004}) that never resolves in the docs is exactly the set
  that falls through this search — so the engine treats those parents as
  unresolved placeholders, matching the docs' "engine-side echelon constants"
  hypothesis. Next: find where a *later* consumer special-cases the 99999
  org index vs. a real one (top-level command nodes).
  **Resolved in Task 19 — see udt.md/org.md; the mechanism described above is
  refuted.** The field is not `parentOrgId` at all: `.ORG` field 3 / `.UDT`
  field 4 are the node's/unit's **`UNITTYPE.TXT` id**, resolved by a plain
  linear search against `g_UnitTypeTable` only (no org fallback, no constant
  table, no 99999 fallthrough — every shipped value resolves). The real
  command chain is `.ORG` fields 15-17 (corps/division/brigade org ids); the
  Stage 2 "partial org resolution" was the org/leader id-space overlap.
- **UDT movement-points (udt.md field 15 lead):** the resolver copies the
  unit's weaponId → weapon index; a follow-on pass (not in this lane) likely
  reads `WEAPON.UnitType → UNITTYPE.MP` to seed current MP — trace consumers of
  `g_WeaponTable`/`g_UnitTypeTable` indices stored on the unit.
  **Resolved in Task 19 — see udt.md:** field 15 = `movePoints` (current MP);
  the per-turn refresh reads `UNITTYPE.MP` via the unit's resolved unit-type
  index (`004c0970`), and the movement path spends it (`00498220`).
- **`.SCF` first_player / date base (scf.md):** `loader_ReadScfMetadata`
  stores `first_player`, `ftime`/`ltime` raw. The `TURNTIME.TXT` table
  (`loader_ReadTurnTimeTable` `00470580` → `007d0cec`) is the lookup that would
  pin `ftime`'s numeric base — trace who indexes `007d0d10` by a turn's time.
  **Resolved in Task 19 — see scf.md:** `ftime`/`ltime` are decimal (`_atoi`),
  0-based `TURNTIME.TXT` row indices; `first_player` code-confirmed
  0 = Confederate (`00405080`/`004bf710` seed `g_CurrentPlayer`, header order
  `00401c40`).
- **`.BTL` value column / campaign branching (btl.md):** resolved in Task 18
  (campaign lane, `004a6590`/`004a6810`): the value column is an
  `End_battle_text` `.TXT` id and `99999` = none — see [campaign.md](campaign.md).
