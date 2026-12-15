# Day/night art reload at a turn advance and at load (Stage 36 pins)

Scope: #146 (the day/night art reload at a turn advance and at load) and #134
(the panel terrain thumbnail sheet). `FUN_0049b760` (the thumbnail sheet) and the
`004c0910` gate are pinned in `unit-panel-strip.md` ("Sheet: FUN_0049b760", Stage 35);
this note does not repeat them. It corrects two points there and in #146 (see
"Corrections" at the end). The two load-time quirks are deviations 10 and 11 (#151).

Method: bytes were read with capstone against `gamefiles/WIN95/Cwg2.exe`
(image base 0x400000). Call sites come from a raw `E8` scan of `.text`
(`calls.py`). Flag readers come from an imm32 scan of `.text` for `0x7d0d20`
(`xref.py`). Corpus data is `iso/CWG2DATA`.

### The reload block in `state_AdvanceTurnCampaign` (`004bf710`)

```
004bfbe6  test ebx,ebx ; jne 4c000e               battle ended -> skip everything below
004bfbee..004bfc25                                 zero two 0x800 text buffers [esp+0x18],[esp+0x818]
004bfc26  cmp [0x5f4958],eax(=0) ; jne 4bfc55      second half -> skip the gated block
004bfc2e  call 004c0910 ; test eax,eax ; je 4bfc55 no day/night change -> skip
004bfc37  call 00431570                            minimap 3x3 cells (overtil1 / noverti2)
004bfc3c  call 0049b760                            panel terrain thumbnails (terrain / nterrain)
004bfc41  push 1 ; call 00441cc0 ; add esp,4       render_LoadHexTiles(1)
004bfc4b  call 004b5370                            terrain-modifier cells (modifier / nmodifir)
004bfc50  call 00443dd0                            render_LoadMapBits (mapbits / nmapbits)
004bfc55  push 0 ; call 004a1320 ; add esp,4       render_LoadMainScreen(0)   <- NOT gated
004bfc5f  call 00454720                            copy palette 0x5f41a0 -> 0x503330 (0x300 bytes)
004bfc64..004bfc90                                 window-enable bookkeeping ([0x7e1730]/[0x7e1734]/[0x7e174c])
004bfc96  push [0x5f3dc0] ; call 0043cce0          state_ChangePhase(g_CurrentPhase); picks music by the flag
004bfcd5  push 1 ; call 00455050                   SendMessage(map hwnd 0x5f4ec4, 0x501, 1): map redraw
004bfcdf  call 004afef0 ; call 0042af20 ; call 004c4860   (004c4860 = ai_FormatGameDate, the title time string)
004bfcee..004bfd23                                 per-turn Night/Dawn/Dusk cue (flag 1/2/3), already ported
```

- **The gate** needs all of these:
  - `ebx == 0`, i.e. the battle has not ended (`4bf814`, `4bf885`);
  - `g_IsSecondHalfOfTurn [0x5f4958] == 0`;
  - `004c0910() != 0`, i.e. the night flag (`== 1`) differs between schedule rows `idx-1` and `idx`.

  It fires only at the start of a turn's first half, the only place the index
  moves (`4bf82a-4bf850`).
- **Gated calls, in order:** `00431570`, `0049b760`, `00441cc0(1)`, `004b5370`,
  `00443dd0`. None of them takes the flag as an argument; each re-reads
  `[0x7d0d20 + g_TurnScheduleIndex*0x14] == 1` itself (table below).
- **Ungated:** both skip branches land on `004bfc55`, so `render_LoadMainScreen(0)`
  and `FUN_00454720` run on **every advance that does not end the battle, in both
  halves**. The palette and background are therefore re-installed every half.
  Only a crossing changes which file is used.
- **`FUN_00454720` (`00454720-00454735`)** copies 0xc0 dwords (768 bytes) from the
  decoded CMAP `0x5f41a0` to `0x503330`. An imm32 scan of `.text` for
  `0x503300..0x503640` finds no other reference: the only hit is `0x503638` in
  `FUN_00453b10`/`FUN_004546a0`, a different variable. The port needs nothing for it.
- **The advance resets nothing else for the art:** no redraw flags, no surface
  frees and no minimap state outside the calls listed. The loaders free and
  replace their own cell buffers (`FUN_00473cd0` before each `FUN_004de010`).

### `render_LoadMainScreen` (`004a1320`)

- **Guard:** `g_FrameBuffer [0x5f4170] != 0` (`004a1320`).
- **File** (`004a132f-004a1370`), keyed by `[0x4feca8]` (the menu-bar / chrome
  layout toggle, `ui_RepositionChromeForMenuToggle` `004d2960`) and the flag
  `== 1` (`004a1342`, `004a135f`):

  | `[0x4feca8]` | flag == 1 | flag != 1 |
  |---|---|---|
  | 0 | `nmainscr.lbm` (`0x4fb2d8`) | `mainscrn.lbm` (`0x4fb2c8`) |
  | ≠0 | `nmainsc2.lbm` (`0x4fb2f8`) | `mainscr2.lbm` (`0x4fb2e8`) |

  Values 2 and 3 (dawn and dusk) count as day.
- **What it installs:**
  - `sprite_DecodeImage(file, [0x5f4154], 0x5f41a0)` decodes the pixels into the
    scratch buffer `0x5f4154` and the CMAP into `0x5f41a0` (`004a138b`).
  - It copies 0x12c00 dwords (640x480) into `g_FrameBuffer`. That is the
    background under every child window.
  - It calls `FUN_0043cf20(0)`, a one-shot scroll init guarded by `[0x4f1efc]`, and
    `render_ClampViewport` (`0049fde0`).
  - `render_SetPaletteRange(0x5f41a0, 10, 0xec)` (`004a13ec-004a13f8`) sets
    **entries 10..245 only**. Entries 0..9 and 246..255 are left alone.
- **Whose palette it touches.** `render_SetPaletteRange` (`004838f0`) writes the
  one global palette:
  - `AnimatePalette(g_Palette, …)`;
  - `WinGSetDIBColorTable` on `g_WinGDibA`, `g_WinGDibB`, `g_WinGScreenDib`,
    `g_WinGCompositeDib` and **`g_WinGOverviewDib`**, the minimap.

  Every indexed surface takes the new colours at once, including unit sprites,
  cursors, the chrome and the minimap. No per-asset re-palettize exists.
- **`param_1`.** When it is nonzero (`004a1400`), the function also calls
  `ui_RepositionChromeForMenuToggle` and
  `state_SetMapScroll(g_CameraScrollCol, g_CameraScrollRow)`. The advance passes 0.
- **Editor camera clamp** (`004a1421-004a143c`): a call to `004baac0`, an
  editor-only camera clamp. Nothing to port.
- **Tail** (`004a1441-004a1452`):
  - `FUN_004d2880(1)` sends message 0x503 (a repaint) to:
    - the button strip `0x5f28f4`;
    - UI windows 0x347 (`0x5f28fc`), 0x348 (the message bar `0x5f2918`) and 0x349
      (`0x5f4d7c`), per `ui_CreateUiWindow` `0043c8d0`;
    - both unit panels, `0x5e05f0` and `0x5e05f8`.
  - `FUN_00455050(1)` sends 0x501 (a full redraw) to the map window `0x5f4ec4`.
- **First call only:** `[0x4fec9c] != 0` runs `FUN_00486ae0(0)` (palette from
  `0x5f3e20`, black fill, present) and clears the flag. This is a startup
  one-shot, never taken at an advance.
- **Corpus CMAPs.**
  - MAINSCRN vs NMAINSCR: 73 entries differ (10-13, 18, 72-75, 160-191, 214-245),
    all inside 10..245.
  - MAINSCRN = MAINSCR2.
  - NMAINSCR vs NMAINSC2: entry 18 only.
  - MAINSCRN = SCRNPART = WEAPPART = HEX1, and = MAPBITS except entry 1.
  - The palette is only part of the night look. Across all 18 pages, HEX vs NHEX
    differ in 674,840 of 5,529,600 pixels (12.2%). Page 1 alone differs in 3,180.
- **The other loader, `FUN_004d2700`**, runs on every `state_AdvanceTurnLocal`
  (`004c4050`) advance. When `g_ScenarioLoaded == 0` it takes the overview
  branch, whose night test is a different table, `[0x5e01b0]+idx*0x10+0xc == 3`;
  otherwise it calls `render_LoadMainScreen`. The battle advance is
  `state_AdvanceTurnCampaign` (`004bf710`), so it is not on the battle path.

### The gated loaders: files and flag

Each loader reads `[0x7d0d20 + g_TurnScheduleIndex*0x14]` and tests `== 1`.

| loader | day file(s) | night file(s) | flag read | what it replaces |
|---|---|---|---|---|
| `00431570` (drlovr.c) | `overtil1.lbm` (`0x4f1138`) | `noverti2.lbm` (`0x4f1148`) | once | Cuts 18 pages × 9×8 **3×3** cells into `0x5f5730` (stride 0x28). `FUN_004316a0` then copies each TILEINFO row's 3×3 cell into `row+0x64`. **This is the minimap's tile table**: `FUN_00431da0` draws from `0x5f5730` (battlefield.md "Minimap per-hex color source"). It is not a map overlay. |
| `0049b760` | `terrain.lbm` | `nterrain.lbm` | once | 22 thumbnail cells at `0x518690` (Stage 35 pin) |
| `render_LoadHexTiles` `00441cc0` | `hex%d.lbm` / `half%d.lbm`, pages 1..18 | `nhex%d.lbm` / `nhalf%d.lbm` | per page, both loops | `g_TileCellsFull` 70×60 and `g_TileCellsHalf` 35×30, plus a per-row sprite for each map-used TILEINFO row (`FUN_004128b0` marks them). `param_1 = 1` frees the sheets after extraction. Its first step is `render_LoadTerrainMasks` (`00442490`). |
| ↳ `render_LoadTerrainMasks` `00442490` | `mask0/hmask0`, `mask1/hmask1`; `mask2-4/hmask2-4` | `nmask0/nhmask0`, `nmask1/nhmask1`; masks 2-4 have no night twin | per case | Mask cells at `0x5a8dd0`/`0x5acf90`. **The port has no mask consumer**, so there is nothing to reload. |
| `004b5370` (terrmod.c) | `modifier.lbm` + `halfmod.lbm` | `nmodifir.lbm` + `nhalfmod.lbm` | twice | `g_TerrainModCells` 9×8 70×60, plus half twins at `0x5160e0` |
| `render_LoadMapBits` `00443dd0` | `mapbits.lbm` + `halfbits.lbm` | `nmapbits.lbm` + `nhalfbit.lbm` | once (`00443dd0:29`) | All mapbits cell banks: box counters, org markers, pips, dug-in, move-range tiles |

Pixel diffs between each day/night pair in the corpus:

| pair | pixels that differ |
|---|---|
| MAPBITS / NMAPBITS | 7,953 |
| MODIFIER / NMODIFIR | 35,708 |
| HEX1 / NHEX1 | 3,180 |
| TERRAIN / NTERRAIN | 45,186 |
| OVERTIL1 / NOVERTI2 | 3,930 |
| HALFBITS / NHALFBIT | 21,796 |

`render_ReloadTileSprite` (`00441f70`) rebuilds a single tile sprite on demand
from `hex`/`nhex` by the same flag. That is the counterpart of the port's lazy
page decode.

### What is not reloaded at the crossing

All callers below are from the callgraph and the `E8` scan.

- **Unit sprites.** `sprite_LoadUnitSprites` is called only at startup
  (`004a0c60`). There are no night sheets. Night changes units through:
  - the palette;
  - `sprite_DrawUnit` (`004d9180:61`), which reads the flag at paint. At night,
    an unselected, unstacked, non-naval unit draws the mapbits box counter
    instead of its figure.
- **Leader and weapon portraits, SCRNPART and WEAPPART.** These load at startup
  only (`004a0c60`, `FUN_004554b0`). The figurine and card night frames are picked
  at paint (`0049da50`, `0049daf0`, `0049dbb0`, `0049dc70`; Stage 31).
- **Cursors** (`input_HideSpriteCursor` and related). These are indexed sprites
  with no loader in the block. They take the new palette only.
- **Message bar, button strip, unit panels.** None is reloaded. They are repainted
  by `FUN_004d2880(1)` inside `render_LoadMainScreen`, and take the palette
  through the WinG DIB colour tables.
- **Minimap.**
  - Its pixel source `0x5f5730` is rebuilt at the gate (`00431570`).
  - Its DIB colour table is updated by `render_SetPaletteRange` on every advance.
  - It repaints on 0x501 or 0x509 (`ui_DRLOverviewWndProc` → `FUN_00431da0`).
  - `render_LoadOverviewImage` (`004196f0`, `overview`/`novrview`) is the
    campaign overview, with callers `00419110` and `004d2700`. It is not on the
    battle path.
- **Paint-time readers of `0x7d0d20`.** This is the full imm32 list, 26
  functions. These need no reload:
  - `004d9180` (unit draw);
  - `0049da50`, `0049daf0`, `0049dbb0`, `0049dc70` (panel strip);
  - `00453a90` (UI-overlay sprite, day cell `[0x4f2c40]` vs night cell
    `[0x4f2c44]`; callers `004504f0`, `00452f80`, `004532d0`, `004b9420`);
  - `004c4bb0` (the turn-display button);
  - `0043cce0` (music, id 0xe at night, else 0x13).

  The rest are rules (`0045a960`, `0045df00`, `0045e100`, `00466610`,
  `00467c80`, `00490430`, `00491260`, `004a7bb0`), the advance itself, and the
  loaders above.
- **A second schedule table** at `[0x5e01b0]` (stride 0x10, `+0xc == 3`).
  - Readers: `render_DrawHexGridOverlay` `00451ea0` (transparent day/night cells, map-overlays.md),
    `audio_SpeechCommand` `004b09c0`, `004196f0`, `004d2700`, `004c4050`, and
    about 20 editor and UI functions.
  - It sits in `.bss`, and the imm32 scan finds only reads, so its writer is not
    pinned. It is a paint-time selector, not part of the reload. Outside scope.

### Load paths

| path | index set to | half after | direct loads, in order | then |
|---|---|---|---|---|
| startup `004a0c60` | 6 (8:30, day; TURNTIME is loaded by `loader_ReadSpreadTables` `004a0de0` → `00470580`) | 0 | `00431570` `004a0d9e`, `0049b760` `004a0da3`, **`render_LoadMapBits` `004a0db7`**, `004b5370` `004a0dbc` (no hex tiles, no main screen) | none |
| scenario `loader_ReadNscScenario` `00405080` (and `004057a0`, same block) | `ftime − 1` | 1 (phase 0x3a1) | `00431570` `0040565c`, `0049b760` `00405661`, `00441cc0(1)` `00405668`, `004b5370` `00405670`, `FUN_004b5660` | `state_AdvanceTurnCampaign(0)` |
| save `save_ReadGameIniSet` `0040bfa0` | saved idx (2nd-half save) or saved idx − 1 (1st-half save) | flipped: 0 or 1 | `00431570` `0040c567`, `0049b760` `0040c56c`, `00441cc0(1)` `0040c572`, `004b5370` `0040c57a` | `state_AdvanceTurnCampaign(0)` |

- Neither load path calls `render_LoadMapBits` or `render_LoadMainScreen`.
  `render_LoadMapBits` has exactly three call sites: `004a0db7` (startup),
  `004bfc50` (the gate) and `004d19d2` (editor, `state_ProcessMenuCommand`).
- **Palette after any load:** correct. The advance that every load runs reaches
  `004bfc55` (when `ebx == 0`), so `render_LoadMainScreen(0)` installs
  MAINSCRN or NMAINSCR for the live index.
- **Thumbnails, hex tiles, minimap cells and modifiers after a load:** correct,
  with one exception.
  - A second-half save loads at the saved index directly. The advance there goes
    0x3a0 → 0x3a1 and sets the half flag to 1, so the gate is skipped. Nothing
    needs correcting.
  - A first-half save loads at `idx−1`, then the advance increments the index and
    the gate corrects any mismatch. **The exception is a first-half save on the
    3:00 turn (index 0):**
    - `0040bfa0` decrements the index to −1, so the four loaders read the flag at
      `0x7d0d20 − 0x14 = 0x7d0d0c`.
    - That address is `g_UnitTypeTable` (`loader.md`: UNITTYPE `007d0d0c`; read at
      `0040c4b5` and `00405592`). It holds a heap pointer, which is never `== 1`.
      So the loaders load **day** art.
    - The advance moves the index to 0, and `004c0910` compares row 28 with row 0.
      Both are night, so the gate does not fire.
    - `render_LoadMainScreen` installs the **night** palette for index 0.
    - Result: day thumbnails, hex tiles, minimap cells and modifiers under the
      night palette for that one turn. The next advance (to index 1, dawn) fires
      the gate and reloads day art, so everything agrees again.
    - Index 0 is the turn before every return to day. Every crossing scenario
      reaches it except GAIN3, which ends at night. For example, CHANCE2H's turn 8.
- **Map bits after a load: not necessarily correct.**
  - They are reloaded only by the gate, so they keep whatever the process last
    loaded: the startup load (day) or the last crossing of an earlier battle in
    the same run.
  - Reachable stale cases:
    1. A second-half save made at night (indices 0, 27, 28), loaded in a fresh
       process: night palette and tiles, **day map bits**.
    2. A first-half save at index 28 (24:00), loaded fresh: the gate compares
       rows 27 and 28, both night, so it does not fire. Day map bits again.
    3. A new scenario started in a process whose **last crossing was to night**,
       for example after a battle that ended at night (CHANCE1, CHAT1/CHAT2H,
       GAIN3) or one quit during a night turn. The result is **night map bits
       under the day palette** until the first crossing.
       - `ftime = 1` scenarios are exempt. They load at row 0 (night), so the
         load's own advance (rows 0 → 1) fires the gate and reloads day map bits.
  - Visible effect: the box counters, org markers and pips are drawn from the
    wrong sheet. MAPBITS and NMAPBITS differ in 7,953 pixels.
- **Open rulings for Andy.** Both are cosmetic.
  1. **Stale map bits after a load.** These depend on the history of the
     process, so a deterministic port can only approximate them.
  2. **Day sheets on a reloaded 3:00 first-half save.** This lasts one turn and
     comes from the index −1 read of `g_UnitTypeTable`.

  Recommendation for both: do not port. Load everything from `isNight` at load.
  Record a `DEVIATION` row only if Andy calls them defects; otherwise note them as
  quirks that were not reproduced.

### Corpus: scenarios that cross day/night mid-battle

- Night is the flag `== 1` at TURNTIME rows 0 (3:00), 27 (20:00) and 28 (24:00).
  Row 1 (6:00) is flag 2 (dawn), and row 26 (19:00) is flag 3 (dusk); both count
  as day.
- No shipped `.SCF` starts at night: `ftime` ∈ 1..22.
- 84 of the 213 SCFs cross mid-battle. Turn counts use `scf.md`'s formula and
  date decode (`+1` for month and day, `+1861` for the year). Rotating the index
  `(ftime + turn − 1) % 29` puts night on turns where it lands on 27, 28 or 0.
- Families that cross (turn numbers are 1-based):

| family | to night / to day |
|---|---|
| 2MAN3, 2MAN4, 2MAN5H | 16 / 19 |
| 7PINES | 14 / 17 |
| ALLATO1-5 | 12 / 15 |
| BULL1, BULL2H | 20 / 23 |
| BULL3 | 26 / 29 |
| BULL4 | 26 / 29, 55 / 58 |
| BULL5 | 22 / 25, 51 / 54, 80 / 83 |
| CHANCE1 | 6 / 9, 35 (ends at night) |
| CHANCE2H-5 | 6 / 9 |
| CHAT1, CHAT2H | 24 / 27, 53 (ends at night) |
| CHAT3-5, CHICK1-5 | 24 / 27 |
| DALTON1-5, WILDER1-5, WASH2 | 22 / 25 |
| EWASH1, NHOPE1-5 | 26 / 29 |
| EWASH2, FRED1, HARPFIC1-2, SHILOH1-5, WASH1 | 27 / 30 |
| GAIN3 | 14 (ends at night, turn 14 of 15) |
| GETTY1, 3, 4, 5 | 27 / 30, 56 / 59 |
| GETTY2H | 23 / 26, 52 / 55 |
| HARP1-5, RESACA1-5 | 22 / 25, 51 / 54 |
| JONES1-5 | 10 / 13 |
| LWASH1-2 | 24 / 27 |
| STONES1-5 | 24 / 27, 53 / 56 |

- **Best test case: CHANCE2H**, the historical Chancellorsville (ftime 22, 34
  turns).
  - Turn 5 is 19:00 (dusk, flag 3, which counts as day).
  - Turn 6 is 20:00, night (crossing).
  - Turn 8 is 3:00 (night); turn 9 is 6:00 (dawn, flag 2, which counts as day;
    crossing back).
  - That is 5 advances (10 halves) to the first crossing and 3 more to the
    return.
- Runner-up: JONES4H (night at turn 10).
- **No night evidence beyond the code.** BULL1 and BULL2H (night at turn 20)
  appear in the oracle shots, but Stage 35 found that no shot shows a night turn,
  and `re/dumps` has only `dyntrace-oracle-w3`, with no night-flag or
  schedule-index hits. The night behaviour rests on the code alone. A capture of
  CHANCE2H turn 6 would be the first oracle evidence, if Andy wants it.

### The port before Stage 36

- **The port is indexed throughout.** `PaletteManager` holds the master palette,
  and `applyTo(fb)` runs once per frame in `main.cpp` before `toRGBA`. The single
  streaming texture is re-uploaded every frame. **Nothing is cached on the GPU**,
  so a palette swap shows on the next frame everywhere: map, sprites, cursor,
  minimap and HUD.
- **Battle-start art, picked once from `model_.night`** in `BattleScreen::enter`
  (`battle_screen.cpp` ~1589-1700):
  - Palette: `loadLbm(NMAINSCR | MAINSCRN).palette` → `ctx.palette.setMaster`.
    Only the palette is used; the port never draws MAINSCRN's pixels.
  - Palette-derived state that depends on it: `ctx.style.resolve`,
    `battlePalette_` (re-installed when an overlay closes, ~line 636),
    `turnModalStyle_`, `resupplyModalStyle_`, `menuBar_.resolve`, and
    `chrome_ = UnitChromeSet::generate(palette)` (nearestIndex rings).
  - `tiles_ = TileSet::load(paths, tileInfo_, night)`. Lazy per page. The minimap
    tier `minimapCellForTileId` is a downsample of these pages, so it follows
    `tiles_` (the port does not use OVERTIL1 or NOVERTI2).
  - `mods_ = ModifierCells::load(paths, night)`, MODIFIER/NMODIFIR, full zoom only.
  - `mapBits_ = MapBitsSet::load(paths, night)`, MAPBITS/NMAPBITS, full zoom only.
  - `hud_.load(paths, night)`, which picks TERRAIN or NTERRAIN once
    (`battle_hud.cpp` ~788).
- **Existing day/night pairs in the port:** NHEX, NMODIFIR, NMAPBITS, NTERRAIN and
  NMAINSCR. NHALF*, NHALFMOD and NHALFBIT are half-zoom and not used.
- **Not ported:** NMASK* (the port has no mask consumer) and NOVERTI2 (the port
  uses the downsample instead).
- **Holders.** `MapRenderer` keeps pointers to `tiles_`, `mods_`, `mapBits_` and
  `chrome_`, and `hud_.attachTileSet(&tiles_)` keeps one too. Assigning those
  members in place keeps every pointer valid. `CellRef`s are taken per paint.
- **Stale `model_.night` consumers.** `model_.night` is the flag for the
  battle's first turn:
  - **`map_renderer.cpp:571`**, the port's `sprite_DrawUnit` night branch (box
    counter vs figure). The original reads the flag at paint. In every shipped
    scenario the port never shows night box counters after dusk, and would keep
    showing them after dawn.
  - **`save.night = model_.night`** (`battle_screen.cpp:131`), restored by
    `battle_restore.cpp:220`. A save made after a crossing restores the
    battle-start art. The save already holds `state.turn`, so night can be
    recomputed from it.
  - `battleMusicList(model_.night, …)` runs in `enter()` only (~1755). The
    original re-picks the music at every advance (`004bfc9c` →
    `state_ChangePhase` `0043cce0`). For phases 0x3a0, 0x3a1, 0x3de and 0x3df
    there is no guard: it runs `audio_PlayMusicId(flag == 1 ? 0xe : 0x13)`
    (`0043cce0:21-35`, read in full). Ported in Stage 36 (below).
- **Already per-turn:** `BattleHud::nightNow` (`battle_hud.cpp:1061`, cached by
  turn) drives the figurines and cards. `BattleScreenInput::nightForRules` and
  `TurnController::isNight` (`rules/turn.cpp:162`) drive the rules.
- **The advance hook.** `BattleScreen::finishEndTurn` (`battle_screen.cpp:273`):
  - It returns early on `checkBattleEnd` or `result.battleEnd.over`. That matches
    the original's `ebx != 0` skip.
  - It then calls `playTurnScheduleCue(ctx, result)`, which already gates on
    `result.turnAdvanced` (the first-half rollover, where the index moves).
  - The AI path reaches it as well: `AiTurnDriver::endHalf` →
    `devFinishEndTurn`.
  - An open overlay pauses `update()` (~2162), so no crossing happens while an
    overlay owns the palette.

### Music at the advance: `state_ChangePhase` (`0043cce0`) and `audio_PlayMusicId` (`004aff50`)

- The advance calls `state_ChangePhase(g_CurrentPhase)` at `004bfc96`, after the
  ungated `render_LoadMainScreen`, so it runs on every non-ending advance in both
  halves. For phases 0x3a0, 0x3a1, 0x3de and 0x3df it calls
  `audio_PlayMusicId(0xe)` when `[0x7d0d20 + idx*0x14] == 1`, else
  `audio_PlayMusicId(0x13)` (`0043cce0:21-35`).
- **An unchanged id does not restart.** `004aff71 cmp esi,[0x4fbb1c] ; jne 4aff7e`
  returns 0 when the id equals the current one (`g_CurrentMusicId`); `004aff7e`
  stores the new id. The id is stored **before** the 0x13 side remap, so a day
  half after a side flip (0x13 again) does not switch tunes either. Only a change
  between 0xe and 0x13, i.e. a day/night crossing, changes the music.
- Earlier guards: no music table (`[0x516d3c] == 0`) and id 99999 return at once.

### Port decisions (Stage 36)

- `BattleScreen::loadPeriodArt(ctx, night)` loads the whole day/night set
  (palette, palette-resolved styles, `chrome_`, `tiles_`, `mods_`, `mapBits_`)
  into locals and then installs it. It also decodes every HEX/NHEX page the map
  draws, as `render_LoadHexTiles(1)` does at the crossing, so a missing palette,
  modifier, mapbits or page file throws before anything changes. `enter()` calls
  it with `TurnController::isNight` for the current turn; `finishEndTurn` calls
  it after both battle-end returns, when the turn advanced and `isNight` differs
  from the live `BattleModel::night`. That is the `004c0910` condition: the port
  compares against the flag it last loaded, which equals row `idx-1` at a
  first-half start. At the crossing a load failure is logged to stderr and the
  current art stays (the original would have no such file missing); the half
  sequence goes on and the next advance tries again.
- `BattleModel::night` is the live art flag. The map renderer's box-counter
  choice and the save's `night=` key follow it. Restore ignores the saved key:
  `enter()` recomputes it from `state.turn`, so no save-format change is needed.
- The minimap follows `tiles_` (a downsample of the HEX pages; OVERTIL1/NOVERTI2
  are not ported), so the `00431570` reload needs no separate port.
- `BattleHud` decodes TERRAIN and NTERRAIN once and picks per paint by the
  turn-schedule flag (`nightNow`), the Stage 31 figurine pattern.
- Every non-ending advance, crossing or not, re-installs palette entries 10..245
  from the period's CMAP (`004bfc55` → `004a13ec`, `PaletteManager::setRange`
  over `battlePalette_`). Its only visible effect is resetting the 0x48-0x4b
  colour cycle (`render_SetPaletteRange` `004838f0` writes `0x4f8db4`, which
  `render_CyclePalette` `004837b0` rotates).
- The music is re-picked on every non-ending advance, after the art reload, from
  the live flag; `MusicPlayer::playList`'s same-list no-op is the port's
  `004aff71`.
- **Not reproduced (deviations 10 and 11, #151, ruled 2026-12-03):** the stale map bits after a load and the
  day sheets on a reloaded 3:00 first-half save ("Load paths" above). The port
  loads every sheet from `isNight` at load.

### Corrections to the Stage 35 sheet pins and #146


- **#146 lists `render_LoadMainScreen` inside the gate. It is not.** It runs on
  every non-ending advance (`004bfc55`, the landing point of both skip
  branches). The gated set is `00431570`, `0049b760`, `00441cc0(1)`, `004b5370`
  and `00443dd0`, in that order.
- **Stage 35's "index 0 first-half save" edge case is reachable mid-battle.** It
  was dismissed because `ftime` is at least 1, but every crossing scenario except
  GAIN3 passes index 0 (3:00) on the turn before dawn. Effect: one turn of day
  sheets under the night palette ("Load paths").
- **`FUN_00431570` is the minimap's 3×3 tile table** (`0x5f5730`), not map
  overlays.
- **Stage 35's net rule** ("after any load and any advance, sheet = NTERRAIN iff
  flag == 1") holds for `0049b760`, the hex tiles, the minimap cells, the
  modifiers and the palette. It **does not hold for `render_LoadMapBits`**, which
  no load path calls (see "Load paths").
