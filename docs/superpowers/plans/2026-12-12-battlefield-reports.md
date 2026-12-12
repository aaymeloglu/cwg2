# Battlefield reports

One lane owns the shared menu state, map pass and BattleScreen wiring.

1. R1. Connect Reports and unmodified F2 through F12 to the same toggles.
   Mirror the ticks through MenuBar. Retain the developer screenshot on
   Shift+F12 in battle and F12 outside battle.
2. R2 and R3. Use the map renderer's visible cells and first occupant.
   Use unitFullMp, unitFireEstimate, roundHalfAway, terrainEffectSum and
   vpPairAt. Paint the MAPBITS value mode and menu-font numbers. Gate the
   existing label pass.
3. R1 through R3. Exercise menu clicks, keys, exclusivity, terrain,
   occupancy, visibility, live values, clipping and art. Mutate the new
   gates and compare the campaign sweep to the Stage 57 baseline.
