# Stage 39+ campaign pins: shared brief

Andy, 2026-12-04: full campaigns, Armory included. The work ships as a sequence of PRs (skeleton → carryover +
campaign saves → Armory). This round pins the gate facts and PR 1; carryover detail and the Armory follow.

Process of record: `CLAUDE.md`. One pass per function; every claim cites addresses and is labelled
(bytes) / (decomp) / (corpus) / (oracle capture) / (inferred). Style: `re/export/stage38-evidence/pins-vp.md`.

Tools (root checkout only): `/Users/aaymeloglu/git/cwg2/re/export/stage15-evidence/disasm.py`
(`disasm.py START [END|+len]`), `/Users/aaymeloglu/git/cwg2/re/export/decomp/`, `re/export/callgraph.txt`,
`re/export/strings.txt`, `re/export/stage38-evidence/rsrc_string.py` (string resources by id). Exe:
`/Users/aaymeloglu/.wine-cwg2/drive_c/game/Cwg2.exe`. Data: `iso/CWG2DATA/CAMPAIGN/` (17 `.CMP` + `.BTL` `.FTD`
`.MRT` `.TXT`), `iso/CWG2DATA/SCENARIO/`, `gamefiles/WIN95/` (Data.dat, Civilwar.ini). Oracle captures:
`re/oracle/*.png` (05 campaign select, 43–47 tent/Armory, 59–60 endgame). The oracle has never completed a
campaign battle (no `camp*.sav` in either Wine prefix).

Leads, not facts: `re/notes/campaign.md` (Stage 3 decomp paraphrase), `re/notes/state.md` (campaign rows, 0x3d*
phases), `re/notes/shellflow.md`, `re/notes/gameplay.md` §4 (Armory), `docs/formats/{cmp,btl,data-dat,sav,udt,org,ldr}.md`.
Corpus note (coordinator): `Data.dat` has 2 `[Campaign]` sections, one with test ids (`TestId4`, "Campaign 2"),
against 17 `.CMP` campaigns — probably a vestige; confirm or refute from bytes.

Function ownership (one owner pins it; others cite the owner's file):
- `pins-flow.md`: 004d72d0, 004a6810, 004a6590, 004aa150, 004aa330, 004aa710, 00458d30, 0042d020's advance logic,
  00459790, 004804a0, 00480210, 004803e0, 0042c4a0's campaign entry, 00430da0's campaign part, the outcome index.
- `pins-screens.md`: the between-battle windows/wndprocs (0x3d7, 0x3d8, 0x3db, 0x3e3, side choice), 0042d6a0,
  00459f20, 00401c40, art/strings/music per screen.
- `pins-sweep.md`: every reader of the campaign flag and campaign globals outside the above.
- `pins-army.md`: 00458f60 (entry/exit tables only), 004598d0, the carry tables, g_UnitDbTable, the roster merge.
- `pins-armory-size.md`: shallow inventory of the Armory.

Do not commit; the coordinator commits the files together. Port code is in `engine/src/` (shell screens in
`shell/screens/`, gamedata loaders in `gamedata/`, battle state `rules/battle_state.h`, native save
`shell/save_file.*`, grade `computeBattleOutcome`).

## Status after round 1 (coordinator, 2026-12-04)

The leads above describe the dead `Data.dat`/`.scn` system for the most part; the live `.CMP` route is in
`pins-flow.md` §1 and §3. Andy declined an oracle session: every oracle ask in these files is unscheduled, and the
plan rests on bytes and corpus. Rulings: #179 (All West typo → `EC 3Vicks5`), #180 (reset totals at campaign
start), port's endgame movie removed (never played by the original).
