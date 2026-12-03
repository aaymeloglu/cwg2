# Stage 36: night falls mid-battle (#146) and the night thumbnail sheet (#134)

Scope is fixed at #146 and #134. The pins are in `re/notes/night-reload.md`; the thumbnail sheet
loader `FUN_0049b760` is pinned in `re/notes/unit-panel-strip.md` ("Sheet", Stage 35).

Rulings (coordinator):
- Every day/night art loader follows `TurnController::isNight` for the current turn, at load and at
  each crossing. The two load-time quirks in #151 are not ported and get no DEVIATION; #151 stays
  open, and the load site names it in a comment.
- The music re-pick at every advance is in scope (`004bfc9c` → `0043cce0`; an unchanged id does
  not restart, `004aff71`).
- `BattleModel::night` becomes the live art flag. That fixes the map renderer's box-counter choice
  and the save's `night=` key. No save-format change: restore ignores the key and `enter()`
  recomputes it.
- Ported in the fix round (audit): the per-advance re-install of palette entries 10..245 (004bfc55), a harmless quirk whose only effect is a colour-cycle reset. A failed reload at a crossing keeps the old art.
- Stage 35 (merged during this stage, #157) paid S33-1 and S33-2; this stage is rebased on it.

There is one lane, worktree `/Users/aaymeloglu/git/cwg2-stage36`. Tasks run in order.

## Task 1: the thumbnail follows the turn schedule (#134)
- `BattleHud::load` decodes TERRAIN.LBM and NTERRAIN.LBM; it loses its `night` parameter.
- `drawUnitPanel` blits from the sheet its `night` argument (`nightNow`) picks. Touch only the
  load block and the one blit; the cell selector is Stage 35's.
- Pins: "Sheet: FUN_0049b760"; `night-reload.md` "Port decisions".
- Test: modelled on "compact strip: night is read per paint". Day and night sheets with different
  fills; the thumbnail comes from the night sheet on a night turn and the day sheet after, whatever
  cell is picked.

## Task 2: one period-art loader, at enter and at the crossing (#146)
- Factor the day/night block of `BattleScreen::enter` into `loadPeriodArt(ctx, night)`: palette
  (MAINSCRN / NMAINSCR), `battlePalette_`, the four style resolves, `chrome_`, `tiles_`, `mods_`,
  `mapBits_`, `model_.night`. Load into locals, then assign the members in place, so
  `MapRenderer`'s and the HUD's references stay valid and a missing sheet throws before anything
  changes (HEX pages stay lazy).
- `enter()` calls it with `isNight` for the current turn (the #151 comment goes here). The scenario
  select, `main.cpp --scenario` and restore stop setting `model.night`.
- `finishEndTurn`, after both battle-end returns: when `result.turnAdvanced` and `isNight` differs
  from `model_.night`, call it. Then re-pick the music (every non-ending advance), factored out of
  `enter()` as one helper.
- Comments: `BattleModel::night`, `nightForRules`, the map renderer's night branch, `SaveGame::night`.
- Pins: "The reload block", "The gated loaders", "Music at the advance", "Port decisions".
- Tests:
  - CHANCE2H corpus (hotseat, pinned seeds): ten halves to turn 6, then turn 9. At each crossing,
    the master palette and `battlePalette_` equal the period's MAINSCRN/NMAINSCR CMAP; the tile,
    modifier and mapbits sheets are the period's files; `model().night` flips; one reload per
    crossing (the map-bits sheet address changes only on a reload, checked one advance at a time);
    the frame drawn after dusk equals a battle loaded at that turn.
  - Save at turn 7 (night) with `night=` forged false, restore, enter: night art. Continue to
    turn 9: day art. And a day save forged night.
  - An overlay closed after dusk restores the night palette (corpus); the frame drawn after dusk
    equals a battle loaded at that turn. Synthetic: a non-ending advance re-picks the music (the
    no-files `MusicPlayer` self-disables).
- Mutation script (killable mutants on the new gate): invert the `!=`, pass `!night`, skip the
  `model_.night` update, skip the `battlePalette_` update, remove the call, and `enter()` reading
  the stored flag. Dropping `turnAdvanced` is equivalent (`isNight` depends only on the turn) and
  is reported as such.

## Review and audit
- One lane review (fidelity and quality), then the whole-stage audit against `004bf710`
  (`004bfbe6-004bfc96`), `004a1320`, `0043cce0` and `004aff50`.
