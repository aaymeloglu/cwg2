# .SAV / .SAF / .CPS — Save Games

**Corpus:** 2 saves in `SAVEGAME/` (`TUTOR1`, `TUTOR2`), each with a `.SAV` manifest, a `.SAF` scenario-state file, and an empty `.CPS` placeholder, plus save-specific copies of `.MHX`/`.LDR`/`.UDT`/`.ORG`/`.OVW`.
**Loaders:** `.SAV` and `.SAF` are read with the generic `cwg2::loadIni` (`engine/src/assets/ini.h`); `.SAF` is additionally parsed with `cwg2::loadScenarioInfo` (`engine/src/gamedata/scenario.h`) since it is a `.SCF` superset.

## .SAV — manifest

INI key=value, 9 keys — `.NSC`'s 8 keys (see nsc.md) plus 2 more:

| Key | Meaning | Evidence |
|---|---|---|
| `savegame` | the `.SAF` filename (scenario + session state) | e.g. `savegame=tutor1.saf` |
| `maphex`, `leader`, `unitdata`, `org` | this save's **own** copies of the hex grid / leader / unit / org-chart state | e.g. `maphex=tutor1.mhx` — these files live in `SAVEGAME/`, distinct per save, because unit/leader/org state changes during play |
| `maplabel`, `terrmod`, `mapdesc` | the **original scenario's shared** map-label/terrain-modifier/map-metadata files | e.g. `maplabel=Tutorial.mlb` — these point back into `SCENARIO/` (`Tutorial.mlb`/`.tmd`/`.mpf`), not a per-save copy, because the map itself doesn't change between saves of the same scenario |
| `campsum` | the (always-empty) `.CPS` campaign-summary placeholder | e.g. `campsum=tutor1.cps` |

This split — some manifest targets are save-local, others point back at the shared scenario directory — is a genuine structural finding: a save is not a fully independent copy of a scenario, it's a delta (new unit/leader/org/hex state) layered on the original map assets.

## .SAF — scenario + session state

Parsed with the same `parseScenarioInfo`/`ScenarioInfo` used for `.SCF` (see scf.md) — same date encoding, same `description`/`text` wrapping — plus extensive session/campaign state keys not present in `.SCF`. Measured key set from the shipped `TUTOR1.SAF`/`TUTOR2.SAF` (both begin with a `filename=<stem>.scf` key, matching `.SCF`'s own convention):

`filename`, `full_filename`, `description`\*, `first_player`, `level`, `f_historical`, `supply`, `morale`, `VP`, `fmonth`, `fday`, `fyear`, `ftime`, `lmonth`, `lday`, `lyear`, `ltime`, `currentturn`, `currenttime`, `currentplayer`, `currentpart`, `currentunit`, `humanside`, `gametype`, `campaigngame`, `battlenum`, `campaign_name`, `play_level`, `FOW`, `LOS`, `LOF`, `time_limit`, `orig_VP`, `camp_killed`, `camp_wounded`, `camp_VPs`, `men_killed`, `men_wounded`, `ldrs_killed`, `ldrs_wounded`, `men_deserted`, `men_surrendered`, `supply_captured`, `weapons_captured`, `victory_pts`, `pts_from_VPs`, `overview`.

Notably **absent** from both shipped `.SAF` files: the four leader-name/gfx-id keys present in every `.SCF` (`r_leader_name`, `r_leader_gfx_id`, `u_leader_name`, `u_leader_gfx_id`) — both Tutorials track no named supreme commander. `ScenarioInfo` defaults these via `optValue` rather than throwing, so `loadScenarioInfo` serves both formats (`engine/src/gamedata/scenario.cpp`).

The session-state keys are largely self-describing (`currentturn`/`currenttime`/`currentplayer` — whose turn/time/side it is; the `camp_*`/`men_*`/`ldrs_*` pairs are running per-side casualty/desertion/capture tallies; `orig_VP`/`victory_pts`/`pts_from_VPs` track victory-point accounting separately from the scenario's starting `VP`; `overview` names the save's `.OVW` thumbnail) but were not individually corpus-verified beyond presence/non-emptiness (`engine/tests/corpus_gamedata_test.cpp` spot-checks `currentturn`) — a fuller accounting is Stage 3+ scope, since only 2 shipped saves exist to characterize the format against.

## .CPS — campaign summary

Both shipped `.CPS` files (`TUTOR1.CPS`, `TUTOR2.CPS`) are 0 bytes — an empty placeholder, matching the pattern also seen in `CAMPAIGN/*.TXT` (see cmp.md's one exception, `63_TENN.TXT`; no such exception exists among `.CPS` — both are unconditionally empty). No structure to parse; the corpus test asserts `fs::file_size(f) == 0`.

**Status:** parsed ✓, semantics: full for `.SAV`'s 9 keys and `.CPS`; `.SAF` is full for the `.SCF`-shared subset and structurally enumerated (all keys named) but not exhaustively corpus-verified for the campaign/session-state keys given only 2 sample files.

## Native port saves

The engine currently writes a separate version-9 INI format. This is not an
importer for original saves. `[save]` names the version, scenario stem and
display name; `[session]`, numbered unit/reinforcement/leader/`[org N]` sections,
`[vp]`, `[rng]`, `[stacks]`, `[map]` and optional AI sections hold the resumed state.
The native format reuses session key names where useful without claiming binary
or semantic equivalence for every original field.

Versions 1 to 9 are supported. Any other version is an error. Unknown keys are
ignored and absent optional fields retain defaults; malformed known numbers, invalid
sides/indices and inconsistent stack membership are errors. A future incompatible
format needs an explicit migration. Version 2 removes the per-unit `leaderpoolidx=`
and the per-leader `assigned=` keys (the org table's `poolidx=` and the leader chain's
derived "referenced" flag replace them); in a version-1 file they are ignored as
unknown keys. Version 3 (Stage 16) adds two per-unit keys: `attachedorgidx=`, the org
index the unit's `.UDT` f22 names (roster `+0xc4`, -1 for none), whose commander's
leader record `0044aed0` reads instead of the unit's own; and `defensesthisturn=`
(roster `+0xcc`, the count firepower term5 discounts, zeroed at every half start). A
version-1 or -2 unit takes the scenario's attached org (no writer of the attachment is
ported, so play never changed it) and 0 defenses: an old save taken mid-half loses
those counts. Version 4 (Stage 21, #61) adds `[map] abatisstripped=`, the ascending hex
ids whose Abatis a capture or a broken side stripped (`0040c920` -> `004102b0`); the
section is written only when the list is non-empty. Saves hold no hexes, so the restore
boundary re-applies the list to the scenario map (u2 bit `0x80000` and the Abatis
overlay slots, by TILEINFO) and rejects a hex that has no Abatis in the scenario. A
version-1 to -3 file has no strips. Version 5 (Stage 38) adds the live victory-hex state to `[vp]`:
`hexvp=hex:a:b,...`, the cell VP pairs (list8, `.MHX` field 8) the battle has written, and
`meleevpcount=hex:n,...`, the melee-attack counters (`+0xa4`, `.MHX` field 20), both ascending by hex;
a hex absent from them holds the scenario map's value. `pts_from_VPs=` is the accrual-only total
(`[0x7d0fb8]`). The original's save writes the hex grid back with fields 8 and 20 for the same state.
A version-1 to -4 file has none of the three: its hexes read the map and `pts_from_VPs` starts at 0.
Its `victory_pts=`/`vphexvalue=` were never seeded from the scenario's `VP=` pair, so they stay off by
that pair. Version 6 (Stage 39) adds `[campaign]` to a battle fought in a campaign: `cmp=` (the `.CMP`'s
own `campaign=` name), `side=`, `battlenum=`, `current=` (the battle's `.BTL` stem), `battles=` and one
`[campaignbattle <i>]` per history row (`name=` the scenario's full name, `column=` the side-absolute
`.BTL` column 1..5), and the campaign totals `killed=`/`wounded=`/`vp=` by side. `atbattleend=1` (absent = 0) marks a save taken at the battle-end prompt (string 651): the battle is over, so the load opens the result screen rather than the battle, since another End Turn would close the last half twice. Loading it re-reads
the `.CMP` and its `.BTL` and resumes the campaign; the battle's end then runs the campaign flow. This
is port-designed: the original's campaign checkpoint is its INI save-set plus the `.CPS` history file,
and its resume was not traced. A file older than 6, or a 6 without `[campaign]`, is a standalone battle.

The optional `[vp]` key `orig_VP=` preserves the AI's starting points (#171).
A file without the key takes the scenario's `VP=` pair on restore.

Version 10 carries river works in `[map]`. The optional key
`pontoonedits=` lists every bridge built or taken down, as hex IDs in the
order they happened; a hex repeats when it is built and later taken down.
Restore replays them on the fresh scenario map after the abatis and fort
edits. Earlier versions have no river works.

Version 9 preserves battle panel edits. The optional unit key `nameedit=`
holds a quoted name, including an intentional empty string. The last edit
to a shared organization also sets its `name=`. For leaders, `renamed=1`
marks an explicit edit to `name=`. Restore applies edits to the in-memory
roster after checking unit and organization links. Older saves have no
panel edits.

Version 8 carries engineering changes in `[map]`. The optional keys
`abatisbuilt=` and `ruinedforts=` use the same ascending, unique hex IDs
as `abatisstripped=`. Building and removing abatis on the same hex cancel
each other. Restore applies the net edits to the fresh scenario map and
regenerates the connected fort overlays. Earlier versions have no built
abatis or ruined forts beyond those in the scenario.

Version 7 (Stage 40) carries the campaign army. `[campaign]` gains `armyorgs=`/`armyleaders=` and one
`[armyorg <i>]`/`[armyleader <i>]` per record, in table order: every org and leader record of the
campaign's tables as of this battle's load (after the reload's regeneration and org->unit copy,
pins-reload §13), including those absent from the battle. Each holds the record's typed fields; the
file row (`raw`) is not saved. A battle-2+ save (`battlenum` >= 1) restores its battle over the saved
army and its `.UDT` with the org->unit copy, not over the scenario's files. `[leader <i>]` gains
`minted=` (`+0x98`), `woundedthisbattle=` (`+0x94`), `homeorgid=` (`+0x84`), `name=` (a mint's built
name) and `portrait=` (`+0x7c`, a mint's `rand()%20` portrait cell; 0 when absent), and `[org <i>]` gains `name=`; names are written in double quotes, since `.ORG` names can end in a
space. A version-6 campaign save holds no army and is refused. The port wrote these leader and org
keys from the Stage 40 seam on, so a version-6 file may carry them, and then keeps them. A standalone
file without them takes pins-writeback §9 (a)'s defaults: the scenario's org names, a leader row past the scenario's rows is a
mint, no leader is wounded this battle, and `+0x84` is the scenario's, then the last org naming the
leader in the saved table.

Stage 41 adds three unit keys under version 7, on `[unit <i>]` and `[reinforcement <i>]` alike, with no
version bump: `combatcounter=` (roster `+0xd4`, the combat counter the wrapper tails raise and the leader
box's pips draw; the original's `.SAF` writes it as `.udt` f26, `407eb8`), `menatremoval=` (port-only: the
men a unit had when the original deleted it from the roster while the port keeps the slot at 0 men, -1 for
none) and `menatstart=` (port-only: the unit's men when the battle was built). A file without them reads
counter 0, `menatremoval` -1 and `menatstart` equal to the saved `men=`. The restore keeps the saved values
over the scenario's seed. An older version-7 build ignores the keys and loses the counts; there is no
version bump.

Stage 44 adds two more unit keys under version 7, again with no bump: `fleemode=` (roster `+0xe4`, the rout
flight's mode: 0 none begun, 1 toward the HQ partner, 2 toward a supply hex) and `fleetarget=` (roster `+0xe8`,
the mode-2 target hex, 99999 for none). The original's `.SAF` writes them as `.udt` f30 and f34 (`00407be0`
`407ed8`, `407ef8`), and its loader clamps them (`00405ff0`): a mode outside 0..2 reads 0 and a hex outside
0..9999 reads 99999. The port's file rejects a value outside those domains. A file without the keys reads
(0, 99999). The same stage drops the per-unit `fleeing=` key, a flag nothing ever set; an older file's key is
ignored as unknown.

Stage 51 adds `reporttext0=` and `reporttext1=` to `[campaign]` under version 7, with no bump: each side's text
of the last hospital report (`004ab480`'s `%s%d.txt`), which the battle menu's Hospital Report (`0x9cd9`)
shows during the next battle. Each is one line in double quotes with `\\`, `\n`, `\r` and `\t` escaped. A file
without them reads empty texts, as an older build that ignores them shows an empty report; nothing else reads
the text. The same stage splits trapped and fleeing losses between `men_deserted=` and `men_surrendered=`
(#227); an older file's `men_surrendered=` holds both and loads as it is.

`[session] night=` records the day/night art flag at save time. Since Stage 36 (#146)
the file parser still reads it into `SaveGame::night`, but the restore does not use it:
the battle takes its art from the saved turn's TURNTIME row, so an older save whose key
went stale after a crossing loads correctly.

Stack membership excludes destroyed and off-board units. The serializer
records the live order in `[stacks]` and the parser reconstructs it for
validation and file round trips. Loading the battle then sorts every stack
by roster index (00412b90 at 40c492, #101). Later moves append as usual.

Before entering a loaded battle, the common UI/CLI restore boundary checks
roster/map/table references and both complete RNG streams. Invalid restoration
produces an error without replacing the current battle. The original oracle
defines gameplay behavior; these version/error rules belong to the port's own
file format.

Stage 15 adds `[org N]` sections (`orgs=` in `[session]`), `orgidx=` per unit and
`id=`/`branchid=`/`rankid=`/`rankidx=`/`outofaction=` per leader. A version-1 file
without org sections predates Stage 15; the restore boundary seeds it from the
scenario, which the port never changed before Stage 15. Seeding overwrites the org
table, every unit's `orgidx` and every authored leader's `side`, `branchid`, `rankid`
and `rankidx`, and derives what the old port's replacements imply: `outofaction` is the
scenario's flag, or set when the saved health is 1..60 (the old port replaced every
such leader, and the original sets `+0x90` on a replacement except at health 0); a pool
slot whose leader now leads a unit other than as that unit's scenario leader is emptied
(the original empties the slot of a leader it takes). Leader `health` is re-based:
those files started every leader at 100, so the damage taken is applied to the `.LDR`
f10 start, `max(0, f10 - (100 - saved))`. A unit the old port trapped (men 0, outcome
not 5) still counts for "org has a unit" and "leader referenced". Seeding runs exactly when the file is version 1 and
has no org table; a version-1 file with org sections (the interim Stage 15 format) is
restored unseeded. A version-2 file without org sections is rejected when the
scenario has `.ORG` rows. A file without an org table cannot hold minted leaders, so
a pre-Stage-15 save taken after a Stage 11 replacement minted a leader is rejected.
Re-basing converts the stored value only: a decision the old port made on the 100
scale (a leader-health band) can disagree with what the converted value would have
given, and only a replay of the battle reproduces the faithful state.
Leaders past the scenario's `.LDR` rows are minted replacements.

Each leader section stores `id=` (`.LDR` f0, or the id `0041de30` gave a minted
leader). A version-1 leader without it gets the scenario's id for an authored row and,
for a minted row in append order, the id the mint counter would have given it: one
above the larger of 40000 (side 0) or 80000 (side 1) and the largest id of that side
among the rows before it. In a version-2 file every authored leader's id must equal
the scenario's, and every minted leader's id must equal that counter value. A minted
row's `u6`-`u8` are not checked: a version-1 file may hold the old port's copied
values, and they survive a re-save as version 2. The original's counter lives for the
whole process, so reloading a save after a mint skips ids there; the port recomputes
the counter from the saved rows.

On restore every org and authored leader must equal the scenario's row except for the
fields play changes: an org's `commanderidx` and `poolidx`; a leader's `health` and
`outofaction`.
