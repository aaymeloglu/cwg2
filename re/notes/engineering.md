# Engineering and captured forts

## Pins

- 004bad20 for class 2, 004bbbc0 and 004bbf30 probe the terrain operation
  on copies. The result, Dig In terrain flag and untouched full MP gate the
  order. 0044cda0 with works payload calls 004bc390 instead of 004bc690.
  004bc390 picks river before fort before abatis, then spends all MP.
- 004100d0 checks TRANSFX (00414700) for the combined terrain. 00410470
  chooses the first abatis tile whose BasePat list starts with zero or
  includes the cell's low byte at +34. 004102b0 removes it. 00499b40
  replaces a like overlay or fills a free slot. 00499bf0/00499c80 sort
  by terrain mask with empty slots last. 00412950 updates occupancy.
- 0040c920 tests the fort bit before the abatis bit. 0040ca10 drops
  fort overlays and clears the lead digit of MHX field 17 (+88, 00413d10).
  0040d710 sets it to 2, connects to intact and ruined neighbours and
  restores each reverse digit (4,5,6,1,2,3). Both passes retile adjacent
  fortifications, restoring the cells if any pattern fails.
- 0040d150 and 0040dad0 match intact and ruined tiles in file order.
  Compare BasePat, ground pattern (00499010 or 00499070, each actual
  digit reduced by one for the latter), road (004993f0) and Fort. Nine
  is a wildcard on either side except Fort, where only the tile has it.
  00412950 rebuilds the terrain word from resolved overlays, so capture
  replaces 0x10 with 0x20000.

## Computer orders (#87)

The computer selects its unit and calls `004bb9d0` at `476f16`. For a
class-2 unit this delegates to `004bbf30`, so the terrain must admit
works. When that succeeds `476f22..476f44` sends tier `0x411` and works
flag zero. The other works probe (`476f82`) follows a failed check.
The AI order dispatcher has already diverted routed and dug-in units.
`0044cda0` repeats the check before applying `004bc690` for flag zero
or `004bc390` for flag one. The human button uses flag one (`4baed2..4bafd9`).
Use the existing works probe for both seats and the ordinary supply
and recovery path for computer engineers.

## Engineer button (#87)

`004bad20` uses `004bbbc0` to paint the Engineer button and `004bbf30`
on a press. Both require an available operation, terrain permission
and untouched movement. Neither checks routed or dug-in status. A press
can therefore flash and submit a command which `004bb9d0` then refuses.
The submission flushes the pending undo snapshot (`44bbd5..44bc04`).
`0044cda0` skips work and sound on refusal but still calls `0044a670`.
This checks the costs of attacking, changing formation and moving. Only
a unit with no affordable action loses its remaining movement points.
Use the full grid bounds from `00474650` and the `00414e30` price with
enemy occupation and ZOC. This probe never enters the move flood, so
routed status, a full friendly stack and the playable map edge do not
suppress the price. An actual move still has to pass those checks.

## Plan

One terrain lane. Share mhxCodeDigits and the existing abatis helpers.
Use a local copy of the affected cells for the pre-check and commit.
Route human and computer orders through the same check and update the
capture tails. Save the net change and replay it on the loaded map before
resuming. Test failed probes, repeated changes, adjacency and saves.

## Campaign check

The bundled 17 campaigns ran to completion from both sides. Compared
with stage 57, 22 runs matched line for line. Twelve changed, including
these three with a different length or final battle result.

| Campaign and side | Stage 57 | With engineering |
|---|---|---|
| ALLWEST 0 | 17 battles, Major Defeat | 18 battles, Major Defeat |
| BIGWAR 0 | Minor Defeat | Draw |
| BIGWEST 0 | Major Defeat | Draw |

The combined five-feature run matched the engineering-only log across
all 241 battles. A control build disabled the two engineer branches
in `checkDigIn` and `applyDigIn` and the fort branch in `captureWorks`. This leaves the old abatis removal and the new table reader
in place. The 34 runs then matched all 240 stage 57 battles exactly.
The control isolates the changed orders and fort handling. It does
not establish the Windows outcome for an entire campaign.

## River work (#333, 2026-12-19)

Ported in `rules/river_works.cpp` (`buildPontoon`, `dismantlePontoon`,
`workRiver`), `overlay::rebuildTerrainWord` and the river cases of
`rules/abatis_strip.cpp`. Bytes and decompiles in `re/export/decomp`.

- **Case order.** `004bbbc0`, `004bbf30` and `004bc390` classify the
  unit's own hex the same way: river without 0x2000 is case 0 (build,
  `00410550`); river with 0x2000 is case 1 (dismantle, `00410760`). Fort
  (case 4), no abatis (2) and abatis (3) are next. Rivers come first, so a
  river hex never reaches the abatis or fort cases. The two probes run the
  operation on the live map with a final argument of 0, then put back the
  seven cells with `00499cb0`. `004bbf30` also needs Dig In? (`00414c40`
  +0x20) on the hex. Its own refusals (notices 0x71 and 0x66, sound 0x41b)
  are dead for class 2: at 4bbfef it calls `004bbbc0`, which refuses the
  same cases silently first. On river rows Dig In? is 1 only for
  class 2 in formation 1 (TERRFX River and Pontoon), so only an Engineer
  in formation 1 can work a river.
- **Build, `00410550(col, row, rebuild)`.** Returns 0 when TRANSFX has no
  row for u2 | 0x2000 (`00414700`; the TRANSFX row's comment excludes
  rivers with road, major road or rail). It copies the seven cells, sets
  0x2000 in u2, and places a tile through `00410980`. It then retiles the
  hex with `004995a0`. On either failure it restores the cells and returns
  0. With `rebuild` it runs `00412950` on the centre only; see "Terrain
  word" below.
- **Tile choice, `00410980`.** The first TILEINFO row with 0x2000 whose
  BasePat starts with 0 or holds the cell's +0x34 byte (`u5 & 255`, as
  `baseMatches`), and whose Stream column passes `004990e0` against u13
  (+0x7c) and u2. That row goes in through `00499b40` (the port's
  `place`). TILEINFO has nine Pontoon rows (1168..1232). Each has
  BasePat 0 and a Stream pattern with lead digit 2 (river).
- **`004990e0(pats[4], code, u2)`.** It takes the first pattern whose digits
  1..6 match the code (9 is a wildcard on either side). It then tries all
  seven digits against all four patterns, with lead digit 1 if u2 has
  stream (0x20), 2 if river (0x40), 3 if either, and 4 if stream or no
  river; any match returns 1. With stream or river set, it otherwise
  returns 0. Without either it tries lead digit 0.
- **Dismantle, `00410760`.** Needs 0x2000. It clears the bit (`00474140`),
  drops every overlay with 0x2000 (`00499a90`, then `00499bf0` sort),
  retiles with `004995a0`, and restores on failure. Its rebuild loop is the
  build's, with the same one-cell bound (41090f..410968).
- **Retile, `004995a0(cell)`.** Ported; see "Overlay retile" below.
- **Terrain word, `00412950`** (4129cc..412a5f). Walks TILEINFO in file
  order. Every row whose id is the cell's base tile sets u2 to its mask (a
  Trees mask ORs instead). Once the base is seen and slot 0 is empty the
  walk stops (412a04..412a15). An overlay-class row whose id is in a slot
  ORs its mask in. It reproduces the .MHX word on all 615,462 shipped hexes.
  The build and dismantle run it on the centre cell only, which also puts
  its stack in roster order. Their loops (4106f5..41074e, 41090f..410968)
  step over the seven snapshots, 0xa8 bytes apart from frame+0x18, so the
  shape suggests all seven were intended. But the bound is taken as
  `lea ecx,[esp+0xd4]` with 0x14 bytes of arguments still pushed, which is
  frame+0xc0, the second snapshot, so each loop runs once. The Abatis pair
  has the same bound (`004100d0` at 410291, `004102b0` at 410451), so it
  also rebuilds the centre only; the fort path `0040d710` bounds its loop at
  frame+0x4e8 and rebuilds all seven. A
  harmless quirk, ported (coordinator ruling, run 2026-12-19): a neighbour's
  word cannot change, and the build's Engineer delete re-sorts every cell
  (`00412b90`).
- **The command, `004bc390`.** After the operation it zeroes MP (4bc5d9).
  On a build (case 0 only) it takes the next queued unit (`0044a3e0`,
  4bc5e6), deletes the Engineer with `0046c670` (4bc5f5), and takes the
  next queued unit again from the first pick (4bc5fd), so the selection
  lands two queue steps on. `0046c670` rebuilds the queue (`00449cb0`,
  done flags cleared) and clears a selection equal to the Engineer
  (`004a7890`); from no selection the port's pick starts at the head of the
  queue (deviations.md row 27). The new selection is selected without
  centring (4bc660), and `0044cda0` then holds 300 ms (44ce55). Dismantling
  keeps the Engineer.
- **`004bc390`'s own tail.** Between the second pick and its end, case 0
  calls `0044a670` on the stale (deleted) index and, when it returns 0,
  `0044a630` on it (4bc616..4bc627), before `0044cda0`'s tail repeats the
  same test below. The port's one `closeUnitOrder` covers both, since the
  done flag is idempotent.
- **Works redraw and wait (#468).** Every operation past the editor gate
  (4bc3e8) reaches 4bc639. Cases 1–4 jump there at 4bc5e4. Case 0 has
  stored the second queue pick at 4bc604. `0047b610(-1)` at 4bc63b
  invalidates the current player's panel (47b64b..47b687, Unit1 for
  side 0, Unit2 for side 1). `00455050(1)` at 4bc645 sends the map
  window message 0x501 (455050..455073), which redraws and presents
  the map and updates the overview (45eb33..45eb3a, 45eff1..45f026).
  The port presents one frame for both. `Sleep(300)` at 4bc64d..4bc652
  always precedes `004175e0(-1, [5e1730])` at 4bc660. The second 300 ms
  wait at 44ce55 depends on visibility, independently of Auto-Select.
  Ordinary Dig In on either seat skips the works redraw and first wait.
  This includes the computer's flag-zero Engineer command at 476f22.
- **`0044cda0`'s tail** (44ce5d..44ceb4) re-reads the command's unit index.
  After the delete that index names the next roster record, of either side.
  When `0044a670` says it cannot act, its MP is set to 0 and its queue entry
  is flagged done (`0044a630`), and with Auto-Select on (and no autoplay)
  Skip is sent, which flags the new selection done and moves on. With no
  record after the Engineer the slot is stale with MP 0, so only the Skip
  follows. Ported faithfully (`BattleScreen::finishBridge`): ruled harmless
  quirk (coordinator, run 2026-12-19), though the record can be an enemy unit.
  The earlier pin's "no MP changes" was wrong.
- **The deleted Engineer.** `0046c670` records its men in its org through
  `004ae1d0` (f14 men, f23 the combat counter, f24 1) before the roster
  shift, as for a board exit. The port keeps them in `menAtRemoval` with
  outcome `kOutcomeExited` (`BattleState::deleteFromRoster`, shared with
  the board exit), so the write-back counts them the same way. A bridge by a
  side's last unit ends the battle (`0046c670`'s tail, DEVIATION #83 as for
  the board exit). Undo is cleared, as for every successful Dig In.
- **Saves.** Version 10 adds `[map] pontoonedits=`, every successful river
  work in order (a hex may repeat: build, then dismantle). The restore
  replays them after the Abatis and fort edits. No shipped river hex carries
  a fort, ruin or Abatis bit, so the two kinds never touch the same cell.
- **The computer's works.** Its action 4 (`00476e60` case 4) asks
  `004bb9d0` (→ `004bbf30`) and submits an ordinary Dig In (#87). When
  `004bb9d0` refuses and `004bbf30` passes, which is a dug-in Engineer
  (`004bbf30` has no dug-in test), it submits 'D' with works flag 1
  (476f7c..476fb0), so the original's computer can build, dismantle, ruin or
  lay Abatis. Only `ai_DrlRedirectEngineer` (`00439a90`) gets there: it
  scores its own hex with `00437750` (439b27), checks formation 1, and calls
  `00476e60` with action 4 (439b4a), skipping `00475b00`'s dug-in → Rest
  gate. The port's computer does no works, because that redirect tree is
  unported (#17). The probe still matters to the ordinary Dig In: on a
  buildable river hex a deployed computer Engineer may now dig in, as in the
  original. In the headless sweep
  on main fc3b6f5 this happens only in Bull2H: the Confederate Engineer
  (roster 27) digs in on river hexes 4229 (turn 15) and 4332 (turn 31). That
  moves the four campaigns that open with Bull2H (BIGEAST and BIGWAR, both
  sides); every other campaign is unchanged
  (`re/export/pontoon-evidence/headless_sweep_pontoon_probes.log`).
  `00437750` (the AI's fortification scorer, #17) classifies only case 0
  (river without a pontoon) and the Abatis cases 2 and 3 (4377c8..437892);
  cases 1 and 4 cannot arise there. The scenario editor (`004159f0` 0x15)
  uses both river functions too.
- **Corpus** (`re/export/pontoon-evidence/survey_rivers.py`, CD data).
  14,344 river hexes in 162 of 213 scenarios. 62 already carry a pontoon,
  952 have no TRANSFX row, and 1,836 have no pontoon tile under `004990e0`.
  11,494 are buildable. Run through the port
  (`river_works_corpus_test.cpp`): 11,474 builds whose dismantle restores
  the cell, 20 whose dismantle picks another River row variant (McDowell
  hexes 306, 1000, 1001 and 1006; all mask 0x40), 62 dismantles that the
  rebuild restores. No retile fails, the probe always agrees with the
  operation, and no neighbour's word changes. Other overlays on river hexes: 0x8000 (1,676),
  0x100 (387), 0x200 (339), 0x80 (150), 0x400 (90), 0x1000 (80) and
  0x800 (25).

## Overlay retile (#333 PR A, 2026-12-19)

`retileOverlays` (`rules/overlay_retile.cpp`) ports `004995a0` and every
selector it calls. Nothing calls it yet: its only callers in the original
are the pontoon pair (`00410550`, `00410760`, PR B) and the scenario editor.
The #338 fieldwork does not use it. `004100d0` and `004102b0` call `00410470`
and `00499a90` directly, and `0040ca10` and `0040d710` call `0040d150` and
`0040dad0` directly (callgraph). They keep their own paths.

- **Dispatch** (`4995c0`..`4996db`). Fewer than one overlay returns 1. The
  cell is copied and its four slots emptied (`00499550`), and each former
  slot is placed again in slot order by exact class: 0x20 `004a4250`,
  0x10 `0040d150`, 0x80 `0040eb80(.., 1)`, 0x40 `004a4c10`,
  0x100/0x200/0x4000 roads, 0x800 `004a6010`, 0x400 `004a5600`, 0x2000
  `00410980`, 0x1000 `004a3570`, 0x8000 `00411380(.., 0)`, 0x20000 `0040dad0`
  and 0x80000 `00410470`. There is no case for 0x10000 (Rocky Knoll) or
  0x40000 (Tree/Swamp), so those overlays are not put back. Codes come from
  the copy: stream and river use +0x7c, fort and ruin +0x88, coast +0x78,
  rail +0x80, wall +0x84 and roads +0x74. A city base (u2 & 2) makes a
  stream's lead digit 5 and a rail's 3. A road tile whose first Road pat
  leads with 5 sets a flag that is never reset. While it is set, a 0x100
  slot goes to `004a2920` instead of `004a25a0`. The first failing selector
  fails the retile. The caller restores the cells (`00499cb0`).
- **Selectors.** Each takes the first TILEINFO row in file order that passes
  its tests, places it with `00499b40`, and writes its code back. The tests
  read the live cell, and `00499b40` leaves u2 alone. TILEINFO offsets are
  Pattern +0x10, terrFx +0x18, Overlay +0x1c, Road +0x20, Coast +0x30,
  Stream +0x34, Rail +0x44, Wall +0x54 and Fort +0x58, all checked in bytes
  at `40ed8e`..`40ee96` and `4a27a0`..`4a27e3`. The tests:
  - `004a4250` (stream) and `004a5600` (rail): Pattern, then Coast or the
    road, stream and Coast columns, then their own column against the code
    (`00499460`).
  - `004a4c10` (river), `004a6010` (unbuilt rail) and `004a3570` (wall): the
    same, except that with no connected side (code sides all 0) they clear
    their bit and set the first passing row of any class as the base tile.
    The stream and rail selectors instead drop their overlays and keep the
    base.
  - `004a25a0` (roads): on a road hex only road rows. It checks Wall,
    checks Fort on a fortified hex, and puts trees back.
  - `004a2920` (city road): leads the code with 5, marks a connected city
    neighbour 3, checks no Pattern and writes no code.
  - `0040eb80` (coast): allows the ground pattern one higher (`00499070`).
    In its Coast column only the tile's 9 is a wildcard.
  - Fort and ruin (`0040d150`, `0040dad0`): a lead digit 0 admits rows of any
    class, and a zero code drops the class first.
  - `00411380` (trees): sets a trees base tile when the hex has no road,
    stream, river, rail or wall. Otherwise it places an overlay row.
    `004118b0` handles swamp. `00411660` runs before the stream, river, rail,
    unbuilt-rail and wall selectors re-place trees that were alone, and
    before the road selector re-places any trees. It puts the first passing
    grass row under the trees.
- **TILEINFO lists.** `00475560` fills all four list entries and reads 0
  past the last comma (docs/formats/tileinfo.md). The loader now matches
  it. No shipped hex has base byte 0, so the extra zeros change no
  BasePat test. The fort rows' `{x, 0, 0, 0}` Road pat now also matches a
  hex with no road. The campaign sweep is unchanged.
- **Corpus** (`[corpus]` test in `overlay_retile_corpus_test.cpp`; reasons in
  `re/export/pontoon-evidence/retile_diagnose.log`). The 213 scenarios have
  207,007 overlay hexes. Retiled one at a time, 202,686 come back unchanged.
  - 3,346 lose a slot with no case: 2,956 Tree/Swamp and 390 Rocky Knoll.
  - 651 fail. In each, an authored row fails its own selector's test on the
    authored cell:
    - coast ground pattern or Coast column: 396;
    - a stream's Coast column: 103;
    - a road, bridge or rail Coast column: 102 (in 49 the coast row also
      fails its Road test);
    - no TRANSFX row for the hex's word: 40;
    - a Major Road's stream test: 10.
  - 284 keep the slot classes but change a tile. In 283 the authored row
    fails a test: Coast column 192, BasePat 90, stream test 1. In TUTORIAL
    hex 2608 the authored row passes, but an earlier row passes too.
  - 40 change the base tile through `00411660`. The authored Trees or Grass
    base fails its test.

  The MHX terrain word equals `00412950`'s rebuild on all 207,007 hexes
  (`terrain_word_rebuild.log`), so the retile reads the word the original
  reads. 39 of the differing hexes carry the river bit (25 variants, 9
  failures, 5 base changes). A pontoon order there will see these
  results.
