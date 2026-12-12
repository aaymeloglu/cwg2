# Unit sprite / animation format — findings (Cwg2.exe, gbcw sources)

Stage 5 up-front investigation (2026-07-08) into the parent spec's
"sprite/animation format" risk; input to
docs/superpowers/specs/2026-07-08-cwg2-stage5-battle-rendering-design.md.
**Annotated (Stage 5 Task 2, 2026-07-08):** this note's candidate functions and
their load-bearing globals (the unit-cell/sprite-sheet, camera/scroll, and
mapbits-bank addresses named throughout Q1/Q2/Q5) are now in the annotation DB
under resolved names — re/annotations/functions.d/{render,sprite,state,
input}.tsv and re/annotations/globals.d/{render,sprite}.tsv. A handful of
`DAT_`/`FUN_` addresses cited here purely for context (e.g. `DAT_005e1730`
the selected-unit global, `DAT_007d0d20` the turn-schedule table, the
editor-only `DAT_005e0600`/`DAT_005e0608` sprite banks) belong to other lanes
or tasks and remain unnamed; this note still uses their raw address form for
those. This note has been corrected in two places where the annotation
re-read the decomp differently than this note's original characterization
(Q2's draw-chain fallback direction, and 004b9990's role — see "Task 2 gap
resolutions" below). Addresses + paraphrase only.
Confidence tags: **confirmed** (decomp fully read + cross-checked / verified against
shipped art), **probable** (decomp read, one inference), **tentative** (partial read).

## TL;DR (the load-bearing conclusion)

There are **two parallel unit-render paths**, and the split is decided by
`g_ScenarioLoaded` in the top redraw dispatcher `render_RedrawDispatch`
(004c4d00):

- **Live gameplay (g_ScenarioLoaded != 0) — THIS is the port's path.** Map
  compositor `render_ComposeMapWindow` (0045d100) → per-unit `sprite_DrawUnit`
  (004d9180, unitdisp.c). Unit figures come from `sprite_LoadUnitSprites`
  (004d8c30) → the `g_UnitCells` array at **DAT_00507430**, drawn with
  `render_DrawTileCell` (00443730) → `render_CopyPixelRectTransparent`
  (color-0 transparent) into `g_FrameBuffer` (005f4170). Unit state read from
  **g_UnitDataTable** (roster records).
- **Map editor (g_ScenarioLoaded == 0).** `sprite_AnimateHexOverlays` (004c5690)
  + per-unit `FUN_00452c60` (DISPLAY.C) / `FUN_004c5c00` (ANIM.C), reading
  **g_UnitBattleData** and drawing via `sprite_PutSprite` from banks
  **DAT_005e0600 / DAT_005e0608**. Those banks are only ever null-initialised
  (004a0490) and read — no loader assigns them in the traced game code, i.e. this
  path is not exercised in normal play. **Confirmed** by the `g_ScenarioLoaded`
  branch in 004c4d00 (lines 65-70, 101-106, 138-143). The port can ignore the
  editor path entirely.

So: implement `render_ComposeMapWindow` + `sprite_DrawUnit` +
`sprite_LoadUnitSprites` + `DAT_00507430`. The DISPLAY.C/ANIM figure path
(00452c60, 004c5c00, and the `sprite_PutSprite` unit calls) is editor-only and
can be skipped.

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

**Selector `sprite_SelectUnitCell`** (004d9740) decodes a roster unit
(`g_UnitDataTable[u]`) into 6 indices (returned by pointer):

| index | value | source |
|---|---|---|
| gfxClass | `UnitType[typeIdx].(+0x38)` | `typeIdx = *(unit.unk_0x4+0x5c)` (the `unittype_addr` field); into g_UnitTypeTable (100-byte rows). **UNITTYPE.TXT column 5, "graphic id" — pinned Task 2 gap 1, docs/formats/spread.md** |
| side | `unit.side` (0/1) | selects south vs north sheets |
| zoom | `g_ZoomHalfFlag` (0/1) | full vs half sheet |
| state | `(state_CountHexUnitMatches/state_CountPlacementGateMatches == 2)?1:0` (004dce70/004dce10) | 2-way placement/adjacency state (004dce10 keyed on `unit.placementGate`, which Task 2 gap 2 identified as the same field loader_ReadUdtUnits documents as `arrivalTurn`, +0x98) |
| facing | `(unit.unk_0x9c+0x10==2)?2 : unit.unk_0x9c+0x14` | facing/orientation, range 0..3. Task 2 gap 2: the exact `.UDT` field number for this `+0x9c`-relative pair was not cleanly pinned (see "Task 2 gap resolutions" below). **CORRECTED (Stage 6 Task 2):** `unit.unk_0x9c+0x14` is the FORMATION storage field — `state_ApplyFormationChange` (0045dc00, the "Change Formation (%d)" writer, re/notes/orders.md §3b) writes it as a 2-way 0/1 boolean. This RESOLVES gameplay.md's live-capture tension with this row: the "state" axis above (004dce70, occupancy-keyed) and this "facing" axis (formation-keyed) are TWO INDEPENDENT dimensions of the same cellIndex, not competing readings of one bit — Stage 5 Task 9's `state=(occCount==2)` pin stands unchanged, and gameplay.md's "formation is the live driver of the art swap" observation is ALSO correct, via this separate `facing` axis. Formation only ever writes 0 or 1 here in normal play; the `unk_0x9c+0x10==2` override to facing=2 is ~~a distinct (artillery-limbered?) case, unrelated to the two formation states~~ **CORRECTION (Stage 10 Task 12b):** `unk_0x9c+0x10` here is the SAME absolute address as `unk_0xa4+8` in `sprite_SelectUnitCell` (004d9740:33) — two Ghidra-assigned local names for one read at raw record offset +0xac, not two different fields (a decompiler aliasing artifact, already noted at combat.md:2262/ai.md:1061). It IS `BattleUnit::outcomeCode`, not an artillery-limbered flag: `outcomeCode==2` means ROUTED. `sprite_SelectUnitCell` 004d9740:33-41 forces facing=2 AND subframe/tier=0 TOGETHER, in one atomic branch, and RETURNS EARLY — it never calls `sprite_UnitStrengthTier` for a routed unit at all (see the subframe row immediately below, and the cellIndex note further down).
| subframe | `(outcomeCode==2)?0 : sprite_UnitStrengthTier(unit)` (004d9880) — **the `outcomeCode==2` test is the SAME atomic branch as the facing row above, not a second independent check**; when it fires, subframe is forced 0 directly and `sprite_UnitStrengthTier`/004d9880 is never called at all (Stage 10 Task 12b) | **strength tier 0/1/2** — low / reduced / full, i.e. tier 0 = FEWEST figures, tier 2 = FULL/most, from unit strength vs `type.(+0x2c)`-derived threshold. **CORRECTED (Stage 6 pass-5 Item 5): the label was previously written "full / reduced / low" — exactly BACKWARDS, and that inverted paraphrase was ported into a real figure-count bug (a defender that took casualties APPEARED to gain soldiers). The tier index RISES WITH strength.** Pinned directly to 004d9880's comparison directions: with `iVar1 = FUN_00475180(unit)` ∝ current `strength` (men, monotone increasing) and `iVar2 = DAT_005073e0[class]/3`, the function returns 0 when `iVar1 <= iVar2` (low), 1 when `iVar2 < iVar1 <= iVar2*2` (reduced), 2 when `iVar1 > iVar2*2` (full). **UNITTYPE.TXT column 2, "class" — pinned Task 2 gap 1** |

**Cell index** (both `sprite_DrawUnit` 004d9180 line 53-55 and
`sprite_DrawUnitSingle` 0045cc50 line 23-26):
```
cellIndex = (((((gfxClass*2 + side)*2 + zoom)*2 + state)*4 + facing)*3 + subframe)
cell      = &DAT_00507430 + cellIndex*0x28
```
This exactly matches the loader layout: within a (side,zoom) sheet a class owns 24
cells = `[state:2][facing:4][subframe:3]`.

**Routed-unit pin (Stage 10 Task 12b):** a routed unit (`outcomeCode==2`)
never reaches this expression with an independently-computed facing and
subframe — `sprite_SelectUnitCell` (004d9740:33-41) short-circuits both to
facing=2/subframe=0 in one atomic branch and returns before this cellIndex
math runs with a live strength tier. This is load-bearing, not cosmetic: the
corpus (`iso/CWG2DATA/PICS/{NORTH,SOUTH}1.LBM`, every class/side/state
sampled) shows facing=2/subframe=0 is the ONLY facing-2 column any shipped
sheet populates with the running/scattering rout pose — subframe=1 is a
CASUALTY sprite there, and subframe=2 is fully blank (transparent) in every
sample. The loader's own per-cell gate (`004d8c30_sprite_LoadUnitSprites.c`
lines 138-142: `group(facing) != 6 || subframe < 1`) confirms this
structurally — it never extracts a facing==2/subframe>0 cell into
`g_UnitCells` for any unit class, on either side, so the original engine can
never select a subframe other than 0 at facing=2 in the first place. A
renderer that computes a routed unit's subframe from its live strength tier
(instead of forcing 0) will draw a corpse (tier 1) or nothing (tier 2) for
any routed unit that hasn't already been ground down to the lowest tier.

So the record fields that pick the sprite: **unit type's gfx-class (UNITTYPE
`+0x38`)**, **side**, zoom, a placement state bit, **facing (0-3)**, and
**strength tier (0-2)**. Mounted/other class distinctions are folded into the
gfx-class column of the unit-type table.

**Draw chain (live path):**
```
render_RedrawDispatch (004c4d00, top redraw; g_ScenarioLoaded!=0)
  └─ render_ComposeMapWindow (0045d100, DISPLAY.C map compositor)
        walks the caller-supplied hex rect; per hex:
        ├─ render_DrawMapHex (00442890)  terrain (render.md)
        ├─ FUN_004b7a40                  (pre-unit hex decoration)
        └─ for i in 0..hex.unitOccupancy: unit = hex.unk_0x30[+0x20 + i*4]
              └─ sprite_DrawUnit(unit, g_FrameBuffer, &sx,&sy, col,row, 0)
```
`sprite_DrawUnit` (004d9180, unitdisp.c) then, per unit:
1. resolves screen pos via `render_HexToScreen` (00484800, Q5); computes
   `cellIndex`; draws either the **figure** cell (`g_UnitCells`/`DAT_00507430`,
   the multi-soldier sprite) or a generic **box/counter** mapbits cell
   (`DAT_005acbf0`/`DAT_005acb20`, index `side*0x28`) via
   `render_DrawTileCell(0, cell, fb, sx, sy, 0x280, clip)`.
   **Corrected in Task 2 (gap 7) — the branch direction in the original read
   above was inverted.** The actual condition draws the **figure** when the
   unit is the selected one, OR the turn-schedule slot is daytime
   (`DAT_007d0d20[idx].(+0) != 1` — that flag is *night*, tileinfo.md/Q3), OR
   `hex.unitOccupancy==2` (stacked), OR the type is naval, class 0xb/0xc; the
   **box/counter** is the `else` — i.e. it only appears for an ordinary,
   unselected, unstacked, non-naval unit during a *night* turn-schedule slot.
   **Column correction (Stage 5 Task 9 spec review, 2026-07-09):** the naval
   test at 004d9180:49 reads `*(int*)(unittype_addr*100 + 0x2c + g_UnitTypeTable)`
   — that is **UNITTYPE.TXT column 2, "class"** (+0x2c, the SAME column
   `sprite_UnitStrengthTier` indexes for the tier threshold, row 120 above),
   testing values `0xb`/`0xc`. This is a genuinely different column from
   **column 5, "Gfx id#"** (+0x38, row 115 above) that `sprite_SelectUnitCell`
   reads for sprite-sheet selection. The two columns' `0xb`/`0xc` values name
   *different* units: by class, `0xb`=Frigate and `0xc`=Gunboat/Mortar
   Gunboat (the actual naval ships — this note's original "naval 8/9/0xa"
   framing, sourced from the Gfx-id# column, described the WRONG axis for
   this specific condition and was ported into a real bug in Task 9's first
   pass before this review caught it); by Gfx id#, `0xb`/`0xc` are Heavy
   Artillery/Scout, which is irrelevant to this branch. Port code (Task 9)
   must read the "class" column here and keep "Gfx id#" only for cell
   selection — do not conflate the two again.
   In normal daytime play (the schedule flag is false for almost every turn)
   this branch always resolves to the figure, which is exactly what
   battlefield.md's oracle capture shows (both units of a 2-stack drawn as
   figures — occupancy==2 alone already forces the figure branch, but on a
   daytime turn every unit gets the figure regardless of stacking). No
   contradiction remains: the oracle session was daytime, so the box/counter
   path was simply never exercised.
2. leader/org attachment marker (`unit.unk_0xc0`): mapbits cells
   `DAT_005acdf0`/`DAT_005aca60` (+half twins), indexed `side*3 + pos`.
3. Times Defended markers (`unit+0xcc`, capped 3): mapbits `DAT_005a86f0`
   (`DAT_005ac640` half), index `(side*3+occ)*3 + n-1`.
4. dug-in / entrenched marker (`unit.dugInFlags`): mapbits `DAT_005a89c0`
   (`DAT_005ac940` half), index `side*3 + occ`.
5. `render_DrawUnitOutline` (004b9990, drldisp.c): **corrected in Task 2** —
   this is NOT a name/strength text label (the original read above was wrong).
   It draws the friendly-unit **selection-state hex outline** via
   `sprite_PutSpriteClipped` (sheet `DAT_005f4e90`/half `DAT_005acde0`, pixel
   table `DAT_005812f0`), frame `-4` (blue, at-rest) or `-1` (white, unit ==
   `DAT_005e1730` selected), gated on an order-phase `g_CurrentPhase` set and
   `unit.side==g_CurrentPlayer` — this is exactly battlefield.md's "blue at
   rest / white selected" friendly outline (Task 2 gap 6). The actual
   name/strength **text label** is `render_DrawMapLabel` (004b72f0) — a
   sibling drldisp.c function that sprintf's a string via `g_MapLabels+4`
   (`DAT_00604d34`) and blits with `render_CopyPixelRectTransparent` — but it
   draws **map place-name labels** (.MLB, keyed by the hex's own `.MHX` field
   9, Task 2 gap 4), not a per-unit name/strength readout; no per-unit
   name/strength label call site was found in this draw chain.

`sprite_DrawUnitSingle` (0045cc50, drlmove.c) is the single-unit variant used by
the move-animation loop in `render_RedrawDispatch` (004c4d00); `render_RedrawHexUnits (004b9420)`
(drldisp.c) is a single-hex-plus-units redraw (callers
0044a790/0044d4e0/0044d710/004c0320 — selection/hover refresh) and is also the
site of the sibling **red selected-enemy** outline (frame 0xfb, gated on
`g_CurrentPhase` in {0x3a2,0x3a3} and hex==`DAT_005f2910`) — see Task 2 gap 6.
All figure draws route through `sprite_DrawUnit` → `DAT_00507430`.

## Q3. MASK*/HMASK*, mapbits, and color-remap art

**Confirmed** for masks/mapbits; **probable** for remap.

- **mask0-4.lbm / hmask0-4.lbm** (loader `render_LoadTerrainMasks` 00442490,
  drlgraph.c): **terrain** tile masks for the 5 base terrain pages, NOT units.
  Decoded into 0x4b000 (full) / 0x12c00 (half=320×240×... ) scratch buffers;
  night variants `nmask*/nhmask*` are selected when the turn-schedule entry
  `DAT_007d0d20[idx]==1` (same night flag that switches `nhex/nhalf`,
  tileinfo.md). Dims: MASK0 640×480, HMASK0 320×240 (verified). Not in the
  unit path.
- **mapbits.lbm / halfbits.lbm** (+ night `nmapbits`/`nhalfbit`), cutter
  `render_LoadMapBits` (00443dd0): these feed the **unit status overlays**
  listed in Q2 steps 1-4 (`DAT_005ac*` / `DAT_005a8*` cell banks) — box/counter
  fallback, org/leader marker, Times Defended markers, dug-in marker. So mapbits IS
  unit-adjacent (markers), while mask/hmask are terrain. MAPBITS.LBM = 640×480
  (verified).
- **c5color.lbm / u5color.lbm** (loader 004caeb0, pc_weap region) — Confederate /
  Union palette-remap tables, used by the unit-info / weapon panel, not the
  hex-map figures (which are pre-colored via separate north/south sheets).
- **remap.lbm** (loader 004d4ce0, load-save/cursor region) — general palette
  remap; not in the map-figure path.
- No side-color remap is applied to map unit figures: **the two armies use
  physically separate sheets** (north* vs south*), which is why there is no per-
  unit palette remap in `sprite_DrawUnit`.

## Q4. Animation — `sprite_AnimateHexOverlays` (004c5690, ANIM.C)

**Confirmed** (full read).

This is the **editor/pre-scenario** hex compositor (called from
`render_RedrawDispatch` 004c4d00 only when `g_ScenarioLoaded==0`); in live play
the equivalent work is `render_ComposeMapWindow` (0045d100). What it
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
walk-cycle. Movement is shown by the **move-animation compositor
`render_RedrawDispatch`** (004c4d00), which steps the unit along interpolated
hex positions (`local_4b0`/`local_258` arrays from `FUN_004c5ce0`), re-blitting
the single figure at each step (via `sprite_DrawUnitSingle`) with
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
| g_HexCellWidth (005f3994) | 0x46=70 | hex cell width |
| g_HexCellHeight (005f3996) | 0x3c=60 | hex cell height |
| g_HexStaggerX (005f399c) | 0x35=53 | **x stagger** (pixel pitch per hex column) |
| g_HexStaggerY (005f39a0) | 0x1e=30 | **y stagger** (half of 60; column-parity vertical offset & row half-pitch) |
| g_ViewportHalfSpanX/Y (005f3998/399a) | 4 / 4 | viewport hex half-span (recomputed by render_ClampViewport 0049fde0) |
| g_ScnHeaderBlock / DAT_005f4ed4 | 0x32=50 | editor grid extent (50×50) |

`render_ClampViewport` (0049fde0, LOADINFO.C) asserts `tile_info.x_stagger > 0`
/ `tile_info.y_stagger > 0` on these, computes viewport span, and clamps
scroll — confirming 53/30 as the stagger. This is a classic **offset/staggered
hex layout**: columns step 53px in x; odd/even columns offset 30px in y; full
row pitch 60px.

**Scroll setter — `state_SetMapScroll(scrollCol, scrollRow)`** (004845f0):
```
g_CameraScrollCol = scrollCol ; g_CameraScrollRow = scrollRow      (camera hex pos)
g_ScrollPixelX = 0x35*scrollCol - g_ScrollCenterX                  (x pixel scroll; 0x35→DAT_005acadc when half)
g_ScrollPixelY = 0x1e*scrollRow*2 - g_ScrollCenterY                (y pixel scroll)
```
`g_ScrollCenterX` (005f4520) / `g_ScrollCenterY` (005e05e0) are the x / y
centring offsets.

**Coordinate reader — `render_HexToScreen(col,row,&sx,&sy)`** (00484800, used
by every draw):
```
if g_ScenarioLoaded:                                  // live 100×100 map
  sx = g_MapHexGrid[col*100+row].screenX - g_ScrollPixelX - 5
  sy = g_MapHexGrid[col*100+row].screenY - (0x1e*g_CameraScrollRow*2 - g_ScrollCenterY) - 5
else:                                                 // editor 50×50 grid
  sx = DAT_005e1760[(col*50+row)*7]   - g_ScrollPixelX
  sy = DAT_005e1764[(col*50+row)*7]   - (same y term)
```
i.e. per-hex **absolute** pixel coords are precomputed and stored at hex `+0x64`
(screenX) / `+0x68` (screenY) in `g_MapHexGrid` (006363a4/a8); the reader just
subtracts the current pixel scroll (`g_ScrollPixelX` (005f414c) x;
`g_ScrollPixelY` (005f4178)-equivalent y, recomputed rather than read directly
— see the g_ScrollPixelY globals.d row) and a fixed **-5** sprite-origin bias
that centres the 70-wide cell over the 53-px column. `render_HexIdSplit`
(00484700) is the trivial hexId→(col,row) = (id/100, id%100) — a second,
render-lane-only compiled instance of the same math as the already-named
`util_HexIdToColRow` (00475530). `FUN_004848c0` (called from 004c4d00 /
00452c60) is the editor-grid coord twin.

**Inverse (pixel→hex) — `input_PixelToHex`** (004748d0, drlsupp.c): given a
pixel, scans the visible hex window (`screenX`/`screenY` +scroll, cell-rect
test with the 70×60 bounds ±0xf/+10 slack) and returns up to 3 candidate hexes
— the mouse hit-test. Used by `input_HitTestUnitsAtPixel` (00417a50).

**Port implication:** the port does **not** need the original screenX/screenY
writer — the coords are fully recomputable from (col,row) with the 53/30 stagger
and centring offsets. The camera model is: camera = (scrollCol, scrollRow) clamped
by `render_ClampViewport`; pixel scroll = the two formulas above; per-hex screen =
`(53*col [+30 if col odd] , 30*row*2 [+ parity]) - scroll - 5`. The per-hex
`screenX`/`screenY` **writer remains unlocated** (Task 2 did not find it either
— grep still finds only readers); not blocking, per render.md's "recomputable
constants" conclusion (Q5, coord-writer lead closed as a non-blocking open
item — see render.md's cross-link update).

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

## Task 2 gap resolutions (2026-07-08)

1. **UNITTYPE gfx-class / strength-tier columns.** `loader_ReadUnitTypeTable`
   (00406df0) parses each row into a fixed 100-byte record. UNITTYPE.TXT
   column 5 (`graphic id`) lands at record `+0x38` — the gfx-class read by
   `sprite_SelectUnitCell`. Column 2 (`class`) lands at record `+0x2c` — the
   index into the strength-tier threshold table (`DAT_005073e0`) read by
   `sprite_UnitStrengthTier`. Column 13 (a `combat-modifier flags` column,
   `+0x5c`) gates whether the type has strength-tier art at all. Full column
   offset map recorded in docs/formats/spread.md.
2. **Facing/state roster offsets — partial.** `loader_ReadUdtUnits`
   (00405ff0)'s own header comment plus a byte-offset re-derivation from its
   case-switch (base `param_1+0x90`, `+0x3e`-int/`0xf8`-byte record stride)
   independently confirm: id `+0x00`, orgNodeId `+0x04`, name string `+0x0c`,
   commandStructure string `+0x34`, unitTypeId `+0x5c`, weaponId `+0x64`,
   leaderId `+0x6c`, hexCol/hexRow `+0x90`/`+0x94` (decoded from hexId
   `+0x8c`), **arrivalTurn `+0x98`**, movePoints `+0xa0`, the field-16
   digit-split `+0xa4..+0xa9`, side `+0xb4`, origMen `+0xb8`, men `+0xbc` (corrected Stage 30: this line had the
   two swapped; the 2026-07-11 dyntrace and `docs/formats/udt.md` give `+0xbc` = current men),
   attachedOrgId `+0xc0`. This resolves `state_CountPlacementGateMatches`
   (004dce10)'s third match field — **`unit.placementGate` (used by
   `sprite_DrawUnit`/004d9180 and `sprite_SelectUnitCell`/004d9740) is the
   same field the `.UDT` loader calls `arrivalTurn`** (a unit that hasn't
   "arrived" yet is placement-gated). The `unit.unk_0x9c+0x10`/`+0x14` facing
   pair could **not** be cleanly mapped to a `.UDT` field number in the time
   budgeted: the `unk_0x4`/`unk_0x9c` decompiler field names appear to alias
   to the roster record's own base address (the same pattern that makes
   `unit.unk_0x4+0x5c` read `unitTypeId` at absolute `+0x5c`, not `+0x4+0x5c`),
   which would put the facing pair at absolute `+0x10`/`+0x14` — inside the
   variable-length name-string region (`+0x0c`..`+0x34`), which doesn't
   cleanly line up with a single fixed column. Recorded as a genuine open
   sub-item rather than forcing a wrong answer; does not block the port
   (facing is already known to be a 0-3 value with a `==2` special case).
3. **g_TerrainModCells (005155a0) filler — resolved.** `FUN_004b5370`
   (terrmod.c) loads `modifier.lbm`/`nmodifir.lbm` (full, night-gated) and
   `halfmod.lbm`/`nhalfmod.lbm` (half) via `sprite_DecodeImage`, then cuts a
   9-row × 8-col grid of 70×60 (35×30 half) cells into `g_TerrainModCells`
   (005155a0) via `render_RegisterTileCell`/`render_CopyPixelRect` — 72 cells
   total, matching render.md's count exactly. Recorded in render.md.
4. **Map-label drawing — resolved.** `render_DrawMapLabel` (004b72f0,
   caller `FUN_004b71f0`) and the hex-outline `render_DrawUnitOutline`
   (004b9990, was misread as the label draw — see Q2 correction above) are
   two different things. The actual placement mechanism: `.MHX` field 9
   (`u9`) is the hex's own `.MLB` label id (99999 = none), resolved once at
   load by `FUN_00412950` against `g_MapLabels`, cached per-hex. Full writeup
   in docs/formats/mlb.md "Label placement on the map"; mhx.md field 9's row
   updated to match.
5. **VP/objective flag markers — resolved.** Source field:
   `g_HexFlagGrid[hex]`'s low byte, bits `0x10` (side-0 capture) / `0x20`
   (side-1 capture) / `0x30` (either) — the same per-hex flag dword that
   drives the water/terrain-FX bits (`0x10000`+) read elsewhere
   (`FUN_004532d0`). `render_DrawHexGridOverlay` (00451ea0) draws the flag
   icon (`sprite_PutSprite`, sheets `DAT_004f2c40`/`DAT_004f2c44` selected by
   a turn-schedule weather field) whenever `DAT_005f4e4c` (a "show VP
   markers" toggle) is set and the hex's capture bits are unset (neutral), or
   during the `g_CurrentPhase==0x3b3` scoring phase keyed by
   `g_CurrentPlayer` and the specific `0x10`/`0x20` bit. Same sheet/mechanism
   family as the hex-outline chrome (gap 6). Recorded in render.md/battlefield.md.
6. **Hex outline chrome — resolved.** Outlines are **sprites**, not
   line-drawn hexagons. `render_DrawUnitOutline` (004b9990) draws the
   friendly at-rest (blue, frame `-4`) / selected (white, frame `-1`) outline
   from sheet `DAT_005f4e90`/half `DAT_005acde0` (pixel table
   `DAT_005812f0`) via `sprite_PutSpriteClipped`. The red selected-enemy
   outline (frame `0xfb`) is the analogous call in `render_RedrawHexUnits (004b9420)` (live
   single-hex-plus-units refresh), gated on `g_CurrentPhase` in
   {0x3a2,0x3a3} and hex == `DAT_005f2910` (the selected/target hex). Art
   source: an unnamed small UI-overlay sheet (loaded by `FUN_00454970` into
   `DAT_005f4e90`) shared with the hex grid (ink `0x76`, see battle-display.md) and
   the VP-flag icon (gap 5) — the exact `.lbm` filename for this sheet was
   not chased down (recorded as a follow-up for the fidelity pass, Task 13).
7. **Stacking re-read — resolved, corrects a real error.** See the Q2 draw-
   chain correction above: the branch direction in the original read was
   inverted. `sprite_DrawUnit` draws the **figure** (not the box/counter)
   when the unit is selected, OR the turn slot is daytime, OR the hex is
   stacked (`unitOccupancy==2`), OR the type is naval, class 0xb/0xc
   (UNITTYPE.TXT col 2 "class", +0x2c — see Q2's column-correction note
   above; col 5 "Gfx id#"/+0x38 is a different column used only for sprite-
   sheet selection); the box/counter is the fallback for an ordinary unit on
   a *night* slot only. battlefield.md's daytime 2-stack capture (both
   figures drawn) is fully explained without any remaining contradiction.

## Confidence summary & remaining gaps

- **Confirmed:** sheet cut geometry (Q1, verified vs LBM dims); selector +
  composite cell index + live draw chain (Q2, corrected); mask=terrain vs
  mapbits=unit-marker split (Q3); editor-vs-live path split (TL;DR); scroll
  math + geometry constants + coord reader/inverse (Q5); panel dims (Q6);
  UNITTYPE gfx-class/strength-tier columns, g_TerrainModCells filler, map-label
  placement, VP-flag source, hex-outline mechanism, and the stacking
  correction (gaps 1, 3-7 above).
- **Probable:** exact semantics of `facing` 0-3 direction encoding and its
  precise `.UDT` field number (gap 2, partial); c5color/u5color/remap usage
  outside the map.
- **Open gap:** the writer of per-hex `screenX/screenY` (+0x64/+0x68) — not
  located even after Task 2's pass; render.md tracks it as a non-blocking
  closed lead (coords are recomputable from the 53/30 stagger constants). The
  hex-outline/VP-flag sheet's exact `.lbm` filename (gap 6) — a fidelity-pass
  follow-up. Combat-flash animation (if any) lives in the combat/drlcmbt
  lane, not traced here.
