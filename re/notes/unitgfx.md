# Unit sprite / animation format — findings (Cwg2.exe, gbcw sources)

Stage 5 up-front investigation (2026-07-08) into the parent spec's
"sprite/animation format" risk; input to
docs/superpowers/specs/2026-07-08-cwg2-stage5-battle-rendering-design.md.
The named `FUN_`/`DAT_` addresses below are **not yet in the annotation DB** —
the Stage 5 RE-prep task annotates them with this note as evidence and
reconciles/cross-links with render.md. Addresses + paraphrase only.
Confidence tags: **confirmed** (decomp fully read + cross-checked / verified against
shipped art), **probable** (decomp read, one inference), **tentative** (partial read).

## TL;DR (the load-bearing conclusion)

There are **two parallel unit-render paths**, and the split is decided by
`g_ScenarioLoaded` in the top redraw dispatcher `FUN_004c4d00`:

- **Live gameplay (g_ScenarioLoaded != 0) — THIS is the port's path.** Map
  compositor `FUN_0045d100` → per-unit `FUN_004d9180` (unitdisp.c). Unit figures
  come from `sprite_LoadUnitSprites` (004d8c30) → the `g_UnitCells` array at
  **DAT_00507430**, drawn with `render_DrawTileCell` (00443730) →
  `render_CopyPixelRectTransparent` (color-0 transparent) into `g_FrameBuffer`
  (005f4170). Unit state read from **g_UnitDataTable** (roster records).
- **Map editor (g_ScenarioLoaded == 0).** `sprite_AnimateHexOverlays` (004c5690)
  + per-unit `FUN_00452c60` (DISPLAY.C) / `FUN_004c5c00` (ANIM.C), reading
  **g_UnitBattleData** and drawing via `sprite_PutSprite` from banks
  **DAT_005e0600 / DAT_005e0608**. Those banks are only ever null-initialised
  (004a0490) and read — no loader assigns them in the traced game code, i.e. this
  path is not exercised in normal play. **Confirmed** by the `g_ScenarioLoaded`
  branch in 004c4d00 (lines 65-70, 101-106, 138-143). The port can ignore the
  editor path entirely.

So: implement `FUN_0045d100` + `FUN_004d9180` + `sprite_LoadUnitSprites` +
`DAT_00507430`. The DISPLAY.C/ANIM figure path (00452c60, 004c5c00, and the
`sprite_PutSprite` unit calls) is editor-only and can be skipped.

---

## Q1. How the LBM sheets are cut into unit cells — `sprite_LoadUnitSprites` (004d8c30)

**Confirmed** (full decomp read + LBM dims verified with cwg2tool).

**16 sheets, 4 filename groups of 4:**

| group (switch on load index) | file | scale | axes set |
|---|---|---|---|
| cases 0-3 | `north%d.lbm` (%d = 1..4) | full 640×480 | side-slot=1, zoom=full |
| cases 4-7 | `N%d.lbm` (1..4) | half 320×240 | side-slot=1, zoom=half |
| cases 8-11 | `south%d.lbm` (1..4) | full 640×480 | side-slot=0, zoom=full |
| cases 12-15 | `S%d.lbm` (1..4) | half 320×240 | side-slot=0, zoom=half |

Dims verified: NORTH1-4/SOUTH1-4 = **640×480**, N1-4/S1-4 = **320×240**, all PBM
8-bit indexed. `north`/`south` is the **army/side** axis, NOT compass facing —
i.e. NORTH = Union (side 1), SOUTH = Confederate (side 0); `N`/`S` are the
half-scale (zoomed-out) twins of the same figures. (Confirmed by the draw path
using this slot as `unit.side`, Q2.)

**Scratch buffer:** `DAT_00514ab0 = alloc(0x4b000)` = 307200 = one 640×480×8bpp
sheet. Each sheet is decoded into it via `sprite_DecodeImage` (004b2e40, the shared
IFF decoder), cells are cut out, then the buffer is freed at the end. Half sheets
decode with row stride 0x140 (320); full with 0x280 (640).

**Cell grid = the same hardcoded geometry as terrain hex tiles:**
- full: cell **70×60** (0x46×0x3c), sheet is a 9-col × 8-row grid (630×480).
- half: cell **35×30** (0x23×0x1e), sheet 9×8 (315×240).
Geometry is code-fixed (like render.md's terrain grid); there is no table.

**Per sheet = 4 unit gfx-classes.** File N of a group carries class-base
`local_10c` ∈ {0,4,8,0xc}; each sheet covers 4 consecutive classes (`local_10c`..
`local_10c+3`). So each army = 4 files × 4 classes = **16 gfx-classes**.

**Per (class): 24 logical cells**, from nested loops
`f0∈{0,1}` × `group∈{0,3,6,9}` × `sub∈{0,1,2}` = 2×4×3 = 24. Each class occupies
**2 sheet-rows** (row = `f0 + (class&3)*2`, so 4 classes × 2 = 8 rows). Column =
`sub+group` for groups 0/3/6 (cols 0..8) and fixed col 7 for group 9. A large
guard `if` gates most cells off per class (e.g. group 9 only when sub<1, etc.), so
simpler unit classes register fewer than 24 frames; only gated-in cells get a
pixel copy. For each gated-in cell the loader: (1) `render_RegisterTileCell`
(004436c0) records geometry into `DAT_00507430` (0x28-stride cell record); (2)
allocs a standalone `cellW*cellH` buffer, `render_CopyPixelRect` copies the cell
pixels out of the scratch sheet, and the pointer is stored at cell `+0x24` (the
same "extract to standalone buffer, then free the sheet" pattern as terrain,
render.md). A parallel pixel-pointer block lives at **DAT_00513730** (0x60 = 24
dwords per class-block).

**Two output arrays** (both indexed by the composite below):
- `g_UnitCells` **DAT_00507430** — 0x28-byte cell records (geometry + `+0x24`
  pixel ptr), the draw source.
- **DAT_00513730** — 24-dword pixel-pointer blocks per (class,side,zoom).

Layout per gfx-class = 96 cells = `[side:2][zoom:2] × 24`. Load index base
`= zoom + (sideSlot + classBase*2)*2`, ×0x3c0 (=24×0x28) per block, +0xf00 per class.

## Q2. Unit → sheet+cell mapping and the draw chain

**Confirmed** (full read of the selector, drawer, and compositor).

**Selector `FUN_004d9740`** decodes a roster unit (`g_UnitDataTable[u]`) into 6
indices (returned by pointer):

| index | value | source |
|---|---|---|
| gfxClass | `UnitType[typeIdx].(+0x38)` | `typeIdx = *(unit.unk_0x4+0x5c)`; into g_UnitTypeTable (100-byte rows) |
| side | `unit.side` (0/1) | selects south vs north sheets |
| zoom | `g_ZoomHalfFlag` (0/1) | full vs half sheet |
| state | `(FUN_004dce70/dce10 == 2)?1:0` | 2-way placement/adjacency state (dce10 keyed on `unit.placementGate`) |
| facing | `(unit.unk_0x9c+0x10==2)?2 : unit.unk_0x9c+0x14` | facing/orientation, range 0..3 |
| subframe | `(state case)?0 : FUN_004d9880(unit)` | **strength tier 0/1/2** — full / reduced / low, from unit strength vs `type.(+0x2c)`-derived threshold |

**Cell index** (both `FUN_004d9180` line 53-55 and `FUN_0045cc50` line 23-26):
```
cellIndex = (((((gfxClass*2 + side)*2 + zoom)*2 + state)*4 + facing)*3 + subframe)
cell      = &DAT_00507430 + cellIndex*0x28
```
This exactly matches the loader layout: within a (side,zoom) sheet a class owns 24
cells = `[state:2][facing:4][subframe:3]`.

So the record fields that pick the sprite: **unit type's gfx-class (UNITTYPE
`+0x38`)**, **side**, zoom, a placement state bit, **facing (0-3)**, and
**strength tier (0-2)**. Mounted/other class distinctions are folded into the
gfx-class column of the unit-type table.

**Draw chain (live path):**
```
FUN_004c4d00 (top redraw; g_ScenarioLoaded!=0)
  └─ FUN_0045d100 (DISPLAY.C map compositor)
        walks a ±2-hex window around centre; per hex:
        ├─ render_DrawMapHex (00442890)  terrain (render.md)
        ├─ FUN_004b7a40                  (pre-unit hex decoration)
        └─ for i in 0..hex.unitOccupancy: unit = hex.unk_0x30[+0x20 + i*4]
              └─ FUN_004d9180(unit, g_FrameBuffer, &sx,&sy, col,row, 0)
```
`FUN_004d9180` (unitdisp.c) then, per unit:
1. resolves screen pos via `FUN_00484800` (Q5); computes `cellIndex`; body figure
   via `render_DrawTileCell(0, cell, fb, sx, sy, 0x280, clip)`.
   *Fallback:* if the unit is the selected one, or the turn-schedule entry
   `DAT_007d0d20[idx].(+0)!=1`, or `hex.unitOccupancy==2` (stacked), or the type
   is class 0xb/0xc, it draws a generic **box/counter** cell from mapbits
   (`DAT_005acbf0`/`DAT_005acb20`) at index `side*0x28` instead of the figure.
2. leader/org attachment marker (`unit.unk_0xc0`): mapbits cells
   `DAT_005acdf0`/`DAT_005aca60` (+half twins), indexed `side*3 + pos`.
3. stack-size pips (`unit.unk_0xc0+0xc`, capped 3): mapbits `DAT_005a86f0`
   (`DAT_005ac640` half), index `(side*3+occ)*3 + n-1`.
4. dug-in / entrenched marker (`unit.dugInFlags`): mapbits `DAT_005a89c0`
   (`DAT_005ac940` half), index `side*3 + occ`.
5. `FUN_004b9990` (drldisp.c): the unit name/strength **text label** (sibling of
   `FUN_004b72f0` which sprintf's a name string via `DAT_00604d34` and blits with
   `render_CopyPixelRectTransparent`).

`FUN_0045cc50` (drlmove.c) is the single-unit variant used by the move-animation
loop in 004c4d00; `FUN_004b9420` (drldisp.c) is a single-hex-plus-units redraw
(callers 0044a790/0044d4e0/0044d710/004c0320 — selection/hover refresh). All route
through `FUN_004d9180` → `DAT_00507430`.

## Q3. MASK*/HMASK*, mapbits, and color-remap art

**Confirmed** for masks/mapbits; **probable** for remap.

- **mask0-4.lbm / hmask0-4.lbm** (loader `FUN_00442490`, drlgraph.c): **terrain**
  tile masks for the 5 base terrain pages, NOT units. Decoded into 0x4b000 (full)
  / 0x12c00 (half=320×240×... ) scratch buffers; night variants `nmask*/nhmask*`
  are selected when the turn-schedule entry `DAT_007d0d20[idx]==1` (same night
  flag that switches `nhex/nhalf`, tileinfo.md). Dims: MASK0 640×480, HMASK0
  320×240 (verified). Not in the unit path.
- **mapbits.lbm / halfbits.lbm** (+ night `nmapbits`/`nhalfbit`), cutter
  `FUN_00443dd0`: these feed the **unit status overlays** listed in Q2 steps 1-4
  (`DAT_005ac*` / `DAT_005a8*` cell banks) — box/counter fallback, org/leader
  marker, stack pips, dug-in marker. So mapbits IS unit-adjacent (markers), while
  mask/hmask are terrain. MAPBITS.LBM = 640×480 (verified).
- **c5color.lbm / u5color.lbm** (loader 004caeb0, pc_weap region) — Confederate /
  Union palette-remap tables, used by the unit-info / weapon panel, not the
  hex-map figures (which are pre-colored via separate north/south sheets).
- **remap.lbm** (loader 004d4ce0, load-save/cursor region) — general palette
  remap; not in the map-figure path.
- No side-color remap is applied to map unit figures: **the two armies use
  physically separate sheets** (north* vs south*), which is why there is no per-
  unit palette remap in `FUN_004d9180`.

## Q4. Animation — `sprite_AnimateHexOverlays` (004c5690, ANIM.C)

**Confirmed** (full read).

This is the **editor/pre-scenario** hex compositor (called from 004c4d00 only when
`g_ScenarioLoaded==0`); in live play the equivalent work is `FUN_0045d100`. What it
animates:
- **Animated hex overlays** from `g_AnimSpriteSheets` (0x48=72 cells per sheet:
  `sprite(idx%0x48, sheet=idx/0x48)`), plus terrain-effect banks `DAT_005e0610`
  and `DAT_005e061c/DAT_005e0620` selected by the `g_HexFlagGrid` bits
  `0x10000..0x800000` (8 sub-cases → sprite subindex 0-3). This is the
  water/terrain-FX animation matching tileinfo.md's TerrFx bit 0x100 water route
  (render_ComposeAnimTileCell 00442c70 in the live path).
- Per-unit figures via `FUN_00452c60` (editor path, g_UnitBattleData).

**No unit-figure animation loop exists** beyond the strength-tier column
(subframe, Q2) and facing selection — units are static per state; there is no
walk-cycle. Movement is shown by the **move-animation compositor `FUN_004c4d00`**,
which steps the unit along interpolated hex positions (`local_4b0`/`local_258`
arrays from `FUN_004c5ce0`), re-blitting the single figure at each step with
`util_DelayMs(DAT_005f3df3)` between frames and save/restore of the background
rect (`FUN_004b4a80`/`FUN_004b3de0`). Combat flashes, if any, are not in these
functions (would be in combat/drlcmbt lane — not traced here).

Frame timing: the whole map redraw is driven from the idle tick / msg 0x501 (see
render.md), not a fixed animation clock; move steps use `DAT_005f3df3` ms delay.

## Q5. Hex → screen coordinates and the scroll/camera model

**Confirmed** for the read/scroll math and geometry constants; **the per-hex
coordinate WRITER remains unlocated** (as render.md already flagged).

**Geometry constants** — `FUN_004a0250(1)` (full-zoom setup):
| global | value | meaning |
|---|---|---|
| DAT_005f3994 | 0x46=70 | hex cell width |
| DAT_005f3996 | 0x3c=60 | hex cell height |
| DAT_005f399c | 0x35=53 | **x stagger** (pixel pitch per hex column) |
| DAT_005f39a0 | 0x1e=30 | **y stagger** (half of 60; column-parity vertical offset & row half-pitch) |
| DAT_005f3998 / 399a | 4 / 4 | viewport hex half-span (recomputed by 0049fde0) |
| g_ScnHeaderBlock / DAT_005f4ed4 | 0x32=50 | editor grid extent (50×50) |

`FUN_0049fde0` (LOADINFO.C) asserts `tile_info_x_stagger>0` / `y_stagger>0` on
these, computes viewport span, and clamps scroll — confirming 53/30 as the
stagger. This is a classic **offset/staggered hex layout**: columns step 53px in
x; odd/even columns offset 30px in y; full row pitch 60px.

**Scroll setter — `FUN_004845f0(scrollCol, scrollRow)`:**
```
DAT_005e0688 = scrollCol ; DAT_005e068c = scrollRow          (camera hex pos)
DAT_005f414c = 0x35*scrollCol - DAT_005f4520                 (x pixel scroll; 0x35→DAT_005acadc when half)
DAT_005f4178 = 0x1e*scrollRow*2 - DAT_005e05e0               (y pixel scroll)
```
`DAT_005f4520` / `DAT_005e05e0` are the x / y centring offsets.

**Coordinate reader — `FUN_00484800(col,row,&sx,&sy)`** (used by every draw):
```
if g_ScenarioLoaded:                                  // live 100×100 map
  sx = g_MapHexGrid[col*100+row].screenX - DAT_005f414c - 5
  sy = g_MapHexGrid[col*100+row].screenY - (0x1e*DAT_005e068c*2 - DAT_005e05e0) - 5
else:                                                 // editor 50×50 grid
  sx = DAT_005e1760[(col*50+row)*7]   - DAT_005f414c
  sy = DAT_005e1764[(col*50+row)*7]   - (same y term)
```
i.e. per-hex **absolute** pixel coords are precomputed and stored at hex `+0x64`
(screenX) / `+0x68` (screenY) in `g_MapHexGrid` (006363a4/a8); the reader just
subtracts the current pixel scroll (`DAT_005f414c` x, `DAT_005f4178`-equivalent y)
and a fixed **-5** sprite-origin bias that centres the 70-wide cell over the 53-px
column. `FUN_00484700` is the trivial hexId→(col,row) = (id/100, id%100).
`FUN_004848c0` (called from 004c4d00 / 00452c60) is the editor-grid coord twin.

**Inverse (pixel→hex) — `FUN_004748d0`** (drlsupp.c): given a pixel, scans the
visible hex window (`screenX`/`screenY` +scroll, cell-rect test with the 70×60
bounds ±0xf/+10 slack) and returns up to 3 candidate hexes — the mouse hit-test.
Used by `input_HitTestUnitsAtPixel` (00417a50).

**Port implication:** the port does **not** need the original screenX/screenY
writer — the coords are fully recomputable from (col,row) with the 53/30 stagger
and centring offsets. The camera model is: camera = (scrollCol, scrollRow) clamped
by `FUN_0049fde0`; pixel scroll = the two formulas above; per-hex screen =
`(53*col [+30 if col odd] , 30*row*2 [+ parity]) - scroll - 5`. (Exact parity/row
formula should be confirmed against the writer if found; **open gap**: the
function that fills hex `+0x64/+0x68` at map load was not located — grep finds only
readers, so it writes via an untyped `+0x64` offset. render.md lists this as the
same open state-lane item.)

## Q6. Info-panel / full-screen art (one line each, dims verified)

All PBM 8-bit indexed, 256-color:
- **PANEL.LBM** — 640×480. Info/command panel chrome (the bottom/side UI frame).
- **SCRNPART.LBM** — 640×480. Screen-partition / composite UI part sheet
  (cut into sub-regions like weappart/scrnpart pair at 004554b0).
- **MAINSCRN.LBM** — 640×480. Main play-screen background (loaded by drlinit
  004a1320 into g_FrameBuffer; render.md `render_LoadMainScreen`). Night twin
  `nmainscr.lbm`.
- **MAINSCR2.LBM** — 640×480. Alternate main-screen background variant (`nmainsc2`
  night twin); same loader set (004a1320 / 004d2700).

---

## Confidence summary & remaining gaps

- **Confirmed:** sheet cut geometry (Q1, verified vs LBM dims); selector +
  composite cell index + live draw chain (Q2); mask=terrain vs mapbits=unit-marker
  split (Q3); editor-vs-live path split (TL;DR); scroll math + geometry constants +
  coord reader/inverse (Q5); panel dims (Q6).
- **Probable:** exact semantics of the `state` bit (placement/adjacency) and
  `facing` 0-3 direction encoding; c5color/u5color/remap usage outside the map.
- **Open gap:** the writer of per-hex `screenX/screenY` (+0x64/+0x68) — not
  located; render.md already tracks it. Not blocking: coords are recomputable from
  the 53/30 stagger constants. Combat-flash animation (if any) lives in the
  combat/drlcmbt lane, not traced here.
