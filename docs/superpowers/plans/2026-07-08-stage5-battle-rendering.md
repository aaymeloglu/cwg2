# Stage 5 — Battle Rendering Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Any scenario loads and renders — staggered hex map, units with status markers, the at-start battle HUD, keyboard/edge scrolling, click-to-select updating the info panels — matched to the Wine oracle. No gameplay logic (Stage 6).

**Architecture:** Faithful outputs, clean mechanism (spec §Decisions): the original's draw order, coordinate math, and sprite-cell arithmetic transliterated from the decompilation into a new `engine/src/battle/` library (`HexGeometry`, `Camera`, `TileSet`, `UnitSpriteSet`, `MapBitsSet`, `MapRenderer`) plus a `BattleScreen` in the Stage 4 screen stack. Roster data joins `ScenarioSet`; rendering reads clean Stage 2 types only.

**Tech Stack:** C++20, SDL2, CMake, Catch2 v3 (existing); Ghidra 12.1.2 via PyGhidra (`re/scripts/ghidra_run.sh`) for the RE lane.

**Spec:** `docs/superpowers/specs/2026-07-08-cwg2-stage5-battle-rendering-design.md` — read it first.
**Key RE inputs:** `re/notes/unitgfx.md` (unit sprites + camera, NEW), `docs/formats/tileinfo.md`, `re/notes/render.md`, `docs/formats/mhx.md`, `docs/formats/udt.md`, `docs/oracle/empty-lists-fix.md`.

---

## Context primer (read before any task)

- Engine composes into `cwg2::IndexedFramebuffer` (`engine/src/platform/framebuffer.h`): 640×480 indexed + 256-color palette. Blit primitives: `engine/src/render/blit.h` — note `blitImageRect(fb, src, srcX, srcY, w, h, dstX, dstY, colorKey0)` already exists and is the workhorse for sheet-cell drawing. `PaletteManager` (`render/palette.h`) owns master/range/cycle.
- Shell: screens implement `cwg2::Screen` (`shell/screen.h`), pushed via `ScreenManager`; `AppContext` carries paths/palette/style/fonts/cursor/music/prefs. Screens invariant: **`enter()` must install the palette and `ctx.style.resolve()` against it before any chrome draws.**
- Gamedata: typed loaders in `engine/src/gamedata/` (scenario.h, map.h, roster.h, campaign.h, spread.h); aggregates in `game_set.h` (`loadScenarioSet` is loud-throw and Stage-5-only by design).
- Tests: Catch2, `engine/tests/*.cpp`, registered in `engine/CMakeLists.txt`. Corpus tests skip when `iso/` absent (CI). Build: `cmake -B engine/build -S engine && cmake --build engine/build -j` ; run: `ctest --test-dir engine/build --output-on-failure`. 304 tests green at branch cut.
- RE ground rules: `re/export*/`, `re/CWG2/`, `gamefiles/`, `iso/`, `re/oracle/` gitignored; `re/functions.txt` pristine (2403 lines, never changes); `re/functions-promoted.txt` (33 lines) is the second inventory; every named annotation carries evidence; **never paste decompiled bodies into committed files** — addresses, identifiers, constants, paraphrase only.
- Annotation gates (green at every commit): `python3 re/scripts/LintAnnotations.py re/annotations`; `python3 re/scripts/CheckCoverage.py re/functions.txt re/annotations --strict` (2403/2403); `python3 re/scripts/CheckCoverage.py re/functions-promoted.txt re/annotations --strict` (33/33); `python3 -m unittest discover -s re/scripts -p 'test_*.py'` (36 tests, NOT pytest).
- Ghidra cycle (Task 2): `re/scripts/ghidra_run.sh "$PWD/re/scripts/ApplyAnnotations.py" "$PWD/re/annotations"` then `.../ExportDecomp.py" "$PWD/re/export"`. PyGhidra lessons from Stage 4: guard with `if __name__ == "__main__"` (not `in globals()`); exceptions must reach a `BaseException → _die` guard or PyGhidra exits 0 on failure; project saves only on exit 0.
- Evidence-string convention: double quotes = verbatim `strings.txt` citations (lint-enforced); backticks = non-verbatim references.

## File structure (what Stage 5 creates/modifies)

```
re/notes/battlefield.md                 NEW  Task 1 oracle capture: battle-screen ground truth
docs/oracle/setup.md                    MOD  Task 1: fold in the GamePath fix outcome
re/notes/unitgfx.md                     MOD  Task 2: annotation cross-refs + gap resolutions
re/notes/render.md                      MOD  Task 2: cross-links to unitgfx.md; coord-writer note
re/annotations/functions.d/*.tsv        MOD  Task 2: ~14 new named rows (render/sprite/state/input)
re/annotations/globals.d/*.tsv          MOD  Task 2: unit-cell/scroll/mapbits globals
docs/formats/udt.md                     MOD  Task 4: note port rename landed
docs/formats/mlb.md                     MOD  Task 2: label placement mechanism (if pinned)

engine/src/gamedata/tileinfo.{h,cpp}    NEW  typed TILEINFO table + id→row resolution
engine/src/gamedata/roster.h            MOD  code-correct field names (unitTypeId, orgNodeId, …)
engine/src/gamedata/roster.cpp          MOD  same; new pinned columns (hexId, arrivalTurn, side)
engine/src/gamedata/game_set.{h,cpp}    MOD  roster + tileinfo + placement in ScenarioSet;
                                             case-insensitive sibling resolution
engine/src/battle/cell_ref.h            NEW  CellRef — shared sheet-rect currency
engine/src/battle/hex_geometry.{h,cpp}  NEW  (col,row)→px, inverse hit-test, visible window
engine/src/battle/camera.{h,cpp}        NEW  scroll position, pixel offsets, clamping
engine/src/battle/tile_set.{h,cpp}      NEW  hex/nhex sheets → cell refs per TILEINFO
engine/src/battle/unit_sprites.{h,cpp}  NEW  north/south sheets → unit cell refs
engine/src/battle/map_bits.{h,cpp}      NEW  mapbits marker/counter cells (+ modifier cells)
engine/src/battle/map_renderer.{h,cpp}  NEW  the compositor (terrain + units + labels)
engine/src/battle/battle_model.h        NEW  BattleModel: loaded scenario + placement + selection
engine/src/shell/screens/battle_screen.{h,cpp}  NEW  screen: input, camera, palette, music, turn modal
engine/src/shell/screens/battle_hud.{h,cpp}     NEW  dual unit panels, button strip, minimap window
engine/src/shell/screens/briefing_screen.{h,cpp} NEW post-capture: .FTD text, commanders, .OVW
engine/src/ui/widget.h                          MOD  UiEvent rightButton (Task 12)
engine/src/shell/game_phase.h           MOD  GamePhase::Battle (0x3a1 entry)
engine/src/shell/screens/scenario_select_screen.cpp  MOD  START → BattleScreen
engine/src/main.cpp                     MOD  --scenario <stem> [--side N] dev flag
engine/CMakeLists.txt                   MOD  new lib cwg2_battle; battle_screen into cwg2_shell
engine/tests/tileinfo_test.cpp          NEW
engine/tests/roster_resolve_test.cpp    NEW
engine/tests/hex_geometry_test.cpp      NEW
engine/tests/camera_test.cpp            NEW
engine/tests/tile_set_test.cpp          NEW
engine/tests/unit_sprites_test.cpp      NEW
engine/tests/map_bits_test.cpp          NEW
engine/tests/map_renderer_test.cpp      NEW
engine/tests/battle_screen_test.cpp     NEW
engine/tests/corpus_battle_test.cpp     NEW  all-213 full-load corpus gate
```

Library layering: `cwg2_battle` links PUBLIC `cwg2_render cwg2_gamedata`; `cwg2_shell` adds `cwg2_battle`. Battle units never include SDL; `BattleScreen` sees only `UiEvent`/`IndexedFramebuffer` like every screen.

Conventions for all battle tasks:

- All screen coordinates are absolute 640×480 framebuffer pixels.
- `CellRef { const IndexedImage* sheet; int srcX, srcY, w, h; }` (defined once in `battle/cell_ref.h`, included by TileSet/UnitSpriteSet/MapBitsSet/MapRenderer) is the shared "rectangle in a decoded sheet" currency; draw with `blitImageRect(fb, *sheet, srcX, srcY, w, h, dstX, dstY, /*colorKey0=*/true)` (terrain and unit cells are all color-0-transparent per render.md/unitgfx.md; the base-layer background fill makes key-0 invisible).
- Decomp shard lookup: `ls re/export/decomp | grep <addr>`; after Task 2's re-export, filenames carry the new applied names.

---

### Task 1: Oracle fix + battle capture session (human-in-the-loop)

**This task needs Andy at the keyboard.** The implementer prepares, Andy drives, the implementer records ground truth live (the Stage 4 Task 1 pattern — shellflow.md is the format precedent).

**Files:**
- Create: `re/notes/battlefield.md`
- Modify: `docs/oracle/setup.md` (GamePath fix + outcome addendum), `re/notes/shellflow.md` (close the "oracle data caveat" note with a pointer)
- Output: `re/oracle/1x-*.png` screenshots (gitignored)

- [ ] **Step 1: Apply the oracle fix** (from `docs/oracle/empty-lists-fix.md`)

Edit the `GamePath` line in BOTH ini copies:

```bash
sed -i '' 's|^GamePath=.*|GamePath=c:\\cwg\\|' \
  ~/.wine-cwg2-whq/drive_c/windows/civilwar.ini \
  ~/.wine-cwg2-whq/drive_c/game/Civilwar.ini
grep -i GamePath ~/.wine-cwg2-whq/drive_c/windows/civilwar.ini   # expect: GamePath=c:\cwg\
ls ~/.wine-cwg2-whq/drive_c/cwg/SCENARIO/*.SCF | wc -l           # expect: 213
ls ~/.wine-cwg2-whq/drive_c/cwg/CAMPAIGN/*.CMP | wc -l           # expect: 17
```

- [ ] **Step 2: Launch and smoke-check** (Andy)

```bash
WINEPREFIX=~/.wine-cwg2-whq "$HOME/oracle-wine/Wine Stable.app/Contents/Resources/wine/bin/wine" \
  ~/.wine-cwg2-whq/drive_c/game/Cwg2.exe
```

BATTLES → both wells populate (expect ≈47 historical / ≈166 alternate); CAMPAIGNS → 17 entries. If lists stay empty, fall back to the symlink layout in empty-lists-fix.md; if still empty, STOP and report — the spec's Task-1 reorder decision is Andy's.

- [ ] **Step 3: Capture checklist** (Andy drives; implementer fills `re/notes/battlefield.md` rows live). Screenshots numbered `10-…` onward in `re/oracle/`. For each row record layout/text/color facts, never image data:

1. Battle select re-checks: Confederate flag click (crash gone?), faded-vs-full flag polarity, name-fill-on-select, selection updating the description panel. (Stage 4 carryover verifies.)
2. Start **BULL1** (small map) as Confederate. Capture the battle screen exactly as it opens: full-screen shot + note the at-start HUD inventory (which panels exist, their rects to the pixel using a magnifier shot of each corner), background art identity (MAINSCRN vs MAINSCR2 — compare vs `./engine/build/cwg2tool` LBM dumps), message-bar text, turn-display contents.
3. Scroll: each arrow key one step (note pixel delta per step), each map edge (note clamp behavior — where does the camera stop relative to the map bounds), screen-edge autoscroll on/off behavior.
4. Units: closeup shots of 3+ distinct unit types per side (note facing variety), a stacked hex, a dug-in unit, org/leader marker examples, the name/strength label (font, ink color, position relative to cell).
5. Selection: click a unit — panel contents per panel (name every visible field), the selected unit's on-map appearance (counter/box rule), repeat-click on a stacked hex (cycle?), click empty hex (deselect?).
6. Water hex: locate one (e.g. a river/coast scenario), watch ~10 s — describe the animation (what changes, roughly what period). Note whether any palette entries visibly cycle.
7. Start one large-map scenario (e.g. GETTY2H) — repeat rows 2–3 abbreviated (HUD identical? scroll clamps at 100×100 scale).
8. If any scenario starts at night (check `.SCF` `ftime` against TURNTIME rows ≥ evening; the implementer pre-computes 2 candidates), start one and capture the night art.
9. Zoom/overview: note (but do not exhaustively capture) what the zoom-out and overview look like — out of scope this stage, one shot each for the record.

- [ ] **Step 4: Write `re/notes/battlefield.md`** in the shellflow.md format (observation table + screenshot index + "consequences for the port" section naming exact rect constants for Tasks 10–12). Update `docs/oracle/setup.md` (fix applied, outcome) and shellflow.md (caveat closed, pointer to battlefield.md).

- [ ] **Step 5: Commit**

```bash
git add re/notes/battlefield.md re/notes/shellflow.md docs/oracle/setup.md
git commit -m "re: oracle GamePath fix verified; battle-screen ground truth captured (battlefield.md)"
```

---

### Task 2: RE prep — annotate the live battle-render lane

**Files:**
- Modify: `re/annotations/functions.d/render.tsv`, `sprite.tsv`, `state.tsv`, `input.tsv` (row moves/edits as tags dictate), `re/annotations/globals.d/render.tsv`, `sprite.tsv`
- Modify: `re/notes/unitgfx.md` (mark rows annotated; resolve gaps below), `re/notes/render.md` (cross-link + coord-writer/label updates), `docs/formats/mlb.md` (if label placement pinned)

The candidate set (all currently `FUN_`-named, tag-only, or unnamed; evidence = unitgfx.md's reads, re-verified in the decomp before each row is written): `004c4d00` (top redraw dispatcher), `0045d100` (live map compositor), `004d9180` (per-unit draw), `004d9740` (unit sprite selector), `004d9880` (strength tier), `004dce70`/`004dce10` (state-bit helpers), `004845f0` (scroll setter), `0049fde0` (viewport span/clamp), `00484800` (hex→screen reader), `00484700` (hexId split), `004748d0` (pixel→hex hit-test), `00442490` (mask loader), `00443dd0` (mapbits cutter), `004b9990`/`004b72f0` (label/text draws), `0045cc50` (single-unit variant). Globals: `00507430` g_UnitCells, `00513730`, `00514ab0`, the `005ac*`/`005a8*` mapbits banks, scroll globals `005e0688`/`005e068c`/`005f414c`/`005f4178`/`005f4520`/`005e05e0`, geometry constants `005f3994`–`005f39a0`.

- [ ] **Step 1: Verify each candidate in the decomp and write rows.** For every function: open its shard, confirm the unitgfx.md characterization, write the TSV row (`name`, tag, confidence, evidence — quote a verbatim string where one exists, e.g. the drlgraph/unitdisp assert paths; else backtick-cite the mechanism). Naming follows `<subsystem>_<CamelCase>`: e.g. `render_RedrawDispatch` (004c4d00), `render_ComposeMapWindow` (0045d100), `sprite_DrawUnit` (004d9180), `sprite_SelectUnitCell` (004d9740), `sprite_UnitStrengthTier` (004d9880), `state_SetMapScroll` (004845f0), `render_ClampViewport` (0049fde0), `render_HexToScreen` (00484800), `render_HexIdToColRow` (00484700), `input_PixelToHex` (004748d0), `render_LoadTerrainMasks` (00442490), `render_LoadMapBits` (00443dd0). Keep the existing tag ownership rules (functions.d file = tag).

- [ ] **Step 2: Resolve the four targeted gaps** (read the shards; record answers in unitgfx.md / render.md / mlb.md):

1. **UNITTYPE gfx-class column:** read `00406df0` (loader_ReadUnitTypeTable) — which UNITTYPE.TXT column lands at record +0x38 (and which at +0x2c, the strength-tier threshold input). Deliverable: column indices/names, noted in unitgfx.md and spread.md's UNITTYPE section.
2. **Facing/state sources in the roster record:** read `00405ff0` (loader_ReadUdtUnits) enough to map roster offsets `+0x9c…` (facing block) and the `004dce70`/`004dce10` inputs to `.UDT` field indices. Deliverable: field indices in unitgfx.md (they drive Task 4's typed columns and Task 9's draw).
3. **g_TerrainModCells filler:** find who fills `005155a0` (72-cell terrain-mod sprite bank). Candidate art: `MODIFIER.LBM`/`NMODIFIR.LBM` (grep `re/export/strings.txt` for `modifier`). Deliverable: loader address + sheet + cell grid in render.md. If genuinely unlocatable, record that and Task 7 ships without the mod-sprite layer (documented, capture-diff will show the gap).
4. **Map-label drawing:** confirm `004b72f0`/`004b9990` draw `.MLB` labels (the `DAT_00604d34` ≈ g_MapLabels+4 lead) and find the label→hex placement source (which `.MHX` field or table anchors a label's position — candidate: the `u9` field, 98.8% sentinel). Deliverable: mechanism note in mlb.md + render.md. **Post-capture: labels are REQUIRED** (prominent on every battle shot — battlefield.md); if the placement genuinely resists pinning, escalate to the coordinator rather than dropping them.
5. **VP/objective flag markers** (battlefield.md: flag-on-pole sprite at e.g. Stone Bridge, side-colored): find the hex data source (candidate: an `.MHX` field — `u9`? the `g_HexFlagGrid` bits?) and the flag art/cells. Deliverable: source + art note in battlefield.md/render.md; Task 9 draws them.
6. **Hex outline chrome** (blue at-rest friendly / white selected friendly / red selected enemy — battlefield.md): find whether outlines are sprites (mapbits/mask cells?) or line-drawn, and the draw site. Deliverable: note + art source for Task 9.
7. **Stacking re-read:** the capture shows a 2-stack drawing BOTH figure sets (battlefield.md **[CONTRADICTS]** flag) — re-read `sprite_DrawUnit` 004d9180's counter-fallback conditions and correct unitgfx.md (what actually triggers the box/counter, if anything at battle start).

- [ ] **Step 3: Lint + coverage locally**

```bash
python3 re/scripts/LintAnnotations.py re/annotations
python3 re/scripts/CheckCoverage.py re/functions.txt re/annotations --strict
python3 re/scripts/CheckCoverage.py re/functions-promoted.txt re/annotations --strict
python3 -m unittest discover -s re/scripts -p 'test_*.py'
```
Expected: all pass; coverage 2403/2403 and 33/33 (naming existing rows changes no counts).

- [ ] **Step 4: Ghidra apply + re-export cycle**

```bash
re/scripts/ghidra_run.sh "$PWD/re/scripts/ApplyAnnotations.py" "$PWD/re/annotations"
re/scripts/ghidra_run.sh "$PWD/re/scripts/ExportDecomp.py" "$PWD/re/export"
git diff --stat re/functions.txt        # MUST be empty
ls re/export/decomp | grep 0045d100     # now carries the applied name
```

- [ ] **Step 5: Update notes.** unitgfx.md header: annotation-pending note → done; add the four gap resolutions. render.md: cross-link unitgfx.md from the sprite-sheet section; close (or update) the "who fills per-hex screen coordinates" open lead with the recomputable-constants conclusion.

- [ ] **Step 6: Commit**

```bash
git add re/annotations re/notes/unitgfx.md re/notes/render.md docs/formats/mlb.md
git commit -m "re: annotate live battle-render lane (compositor, unit draw/select, camera, mapbits)"
```

---

### Task 3: Typed TileInfo table

**Files:**
- Create: `engine/src/gamedata/tileinfo.h`, `engine/src/gamedata/tileinfo.cpp`
- Test: `engine/tests/tileinfo_test.cpp`
- Modify: `engine/CMakeLists.txt` (tileinfo.cpp into cwg2_gamedata; test file)

- [ ] **Step 1: Write the failing tests**

```cpp
#include <catch2/catch_test_macros.hpp>
#include "gamedata/tileinfo.h"
using namespace cwg2;

static std::string kMini =
    "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
    "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
    "440\t1\tCity\t6\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n"
    "not-a-row\t\t\t\t\t\t\t\t\t\t\t\t\t\t\t\r\n"   // skipped: id not int in (0,10000)
    "880\t256\tRail Bridge\t12\t1\t0\t9999999\t99\t1\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";

TEST_CASE("parseTileInfo keeps engine-filtered rows and maps columns") {
    auto t = parseTileInfo(reinterpret_cast<const uint8_t*>(kMini.data()), kMini.size(),
                           "TILEINFO.TXT");
    REQUIRE(t.rows.size() == 2);
    REQUIRE(t.rows[0].id == 440);
    REQUIRE(t.rows[0].page == 6);
    REQUIRE(t.rows[0].cellX == 0);
    REQUIRE(t.rows[0].cellY == 0);
    REQUIRE(t.rows[0].overlayClass == 0);
    REQUIRE(t.rows[1].id == 880);
    REQUIRE(t.rows[1].terrFx == 256);          // the water-route bit 0x100
    REQUIRE(t.rows[1].overlayClass == 1);
}

TEST_CASE("rowForId resolves ids and misses cleanly") {
    auto t = parseTileInfo(reinterpret_cast<const uint8_t*>(kMini.data()), kMini.size(),
                           "TILEINFO.TXT");
    REQUIRE(t.rowForId(880) == 1);
    REQUIRE(t.rowForId(12345) == -1);
}
```

And in `engine/tests/corpus_battle_test.cpp` (create the file now with just this; later tasks append):

```cpp
#include <catch2/catch_test_macros.hpp>
#include "gamedata/tileinfo.h"
#include "test_util.h"   // repo-root/corpus-skip helpers used by existing corpus tests
using namespace cwg2;

TEST_CASE("corpus: TILEINFO loads with the documented shape") {
    auto spread = corpusSpreadDirOrSkip();   // match the existing corpus tests' skip pattern
    auto t = loadTileInfo(spread / "TILEINFO.TXT");
    std::set<int> ids;
    for (auto& r : t.rows) ids.insert(r.id);
    REQUIRE(ids.size() == 1311);             // docs/formats/tileinfo.md corpus count
    // the four pixel-verified rows (tileinfo.md):
    auto check = [&](int id, int page, int x, int y) {
        int row = t.rowForId(id);
        REQUIRE(row >= 0);
        REQUIRE(t.rows[row].page == page);
        REQUIRE(t.rows[row].cellX == x);
        REQUIRE(t.rows[row].cellY == y);
    };
    check(440, 6, 0, 0); check(472, 6, 4, 0); check(880, 12, 1, 0); check(1160, 16, 0, 0);
    // the embedded stray header loads as the sole id-479 record, degenerate 0/0/0
    int r479 = t.rowForId(479);
    REQUIRE(r479 >= 0);
    REQUIRE(t.rows[r479].page == 0);
}
```

(Adapt the skip-helper include to whatever `engine/tests/corpus_gamedata_test.cpp` actually uses — copy its pattern verbatim.)

- [ ] **Step 2: Run to verify failure** — `ctest --test-dir engine/build -R tileinfo --output-on-failure` fails to build (header absent).

- [ ] **Step 3: Implement**

`engine/src/gamedata/tileinfo.h`:

```cpp
#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace cwg2 {

// Typed view of SPREAD/TILEINFO.TXT, mirroring the original engine's record
// (loader_ReadTileInfoRows 004131e0; docs/formats/tileinfo.md). Only the
// columns battle rendering consumes are typed; the pattern-matcher columns
// stay untyped until the auto-tiler matters (it never does for rendering —
// .MHX rows carry resolved tile ids already).
struct TileInfoRow {
    int id = 0;             // col 0, joined by .MHX tileId/list3
    uint32_t terrFx = 0;    // col 1, single-bit terrain-class mask (0x100 = animated water)
    int page = 0;           // col 3, 0-based sheet page -> hex{page+1}.lbm
    int cellX = 0;          // col 4, 0..8
    int cellY = 0;          // col 5, 0..7
    int overlayClass = 0;   // col 8, 0 = base tile
};

struct TileInfoTable {
    std::vector<TileInfoRow> rows;
    // Row index for a tile id, -1 if absent — the once-per-load resolution the
    // original caches per hex (00412950).
    int rowForId(int id) const;

private:
    friend TileInfoTable parseTileInfo(const uint8_t*, size_t, const std::string&);
    std::unordered_map<int, int> idToRow_;
};

TileInfoTable parseTileInfo(const uint8_t* data, size_t size, const std::string& name);
TileInfoTable loadTileInfo(const std::filesystem::path& path);

}  // namespace cwg2
```

`tileinfo.cpp`: parse via the existing `parseSpreadTable`, then per row apply the engine's own filter (first cell parses as int in (0, 10000), else skip — tileinfo.md "rows whose first field is not an integer in (0,10000) are skipped"); non-parsing numeric cells degrade to 0 (`atoi` semantics — the id-479 embedded-header quirk must load, not throw; use the lenient int-parse helper from `parse_util.h`, NOT the throwing one). First id wins on duplicate ids (linear-search-first semantics of `00412950`).

- [ ] **Step 4: Run tests** — `ctest --test-dir engine/build -R "tileinfo|corpus" --output-on-failure` → PASS (corpus test runs only with `iso/` present).

- [ ] **Step 5: Commit** — `git commit -m "feat(gamedata): typed TILEINFO table with id->row resolution"`

---

### Task 4: Roster into ScenarioSet — code-correct names, placement, occupancy

**Files:**
- Modify: `engine/src/gamedata/roster.h`, `roster.cpp` (rename + new typed columns)
- Modify: `engine/src/gamedata/game_set.h`, `game_set.cpp` (roster + tileinfo in the set; case-insensitive siblings)
- Modify: `docs/formats/udt.md` (the "port-side follow-up" rename note → done)
- Test: `engine/tests/roster_resolve_test.cpp`; extend `engine/tests/corpus_battle_test.cpp`

- [ ] **Step 1: Rename UnitRecord fields to the code-correct semantics** (udt.md status line pins these; the old names are Stage 2 artifacts):
  - `leaderId` (field 1) → `orgNodeId` — the unit's own org node.
  - `parentOrgId` (field 4) → `unitTypeId` — the UNITTYPE.TXT id.
  - Add typed columns: `leaderId` (field 6), `hexId` (field 12, `col*100+row`, 99999 = off-board), `arrivalTurn` (field 13), `movePoints` (field 15), `side` (field 19, 0=Confederate).
  Update `roster.cpp` accordingly. **Do not touch the "bad list entry" message** (test-pinned, Stage 4 Task 8 note). Fix every consumer the rename breaks (grep `parentOrgId`, `leaderId` across engine/ and tools/) — the compiler is the checklist. Update udt.md's status note.

- [ ] **Step 2: Write failing tests** for the resolution + placement layer:

```cpp
#include <catch2/catch_test_macros.hpp>
#include "gamedata/game_set.h"
using namespace cwg2;

// Synthetic 2-unit roster over a 2x2 map; helpers write the sibling files into
// a TempDir (the Stage 4 test precedent — see game_set_test.cpp's TempDir use).
TEST_CASE("resolveRoster links unit -> unittype/weapon/leader/org indices") {
    // unit 10: unitTypeId 1001, weaponId 5, leaderId 7, orgNodeId 900
    // tables contain those ids at known positions
    auto set = loadTestScenarioSet(/* helper builds TempDir fixture */);
    const auto& u = set.roster.units[0];
    REQUIRE(set.roster.unitTypeIndex(u) == 0);
    REQUIRE(set.roster.leaderIndex(u) == 0);
    REQUIRE(set.roster.orgIndex(u) == 0);
}

TEST_CASE("placement: at-start units land on their hex; late arrivals and off-board don't") {
    // unit A hexId=102 arrivalTurn=0 -> on hex (1,2)
    // unit B hexId=102 arrivalTurn=3 -> absent (reinforcement)
    // unit C hexId=99999             -> absent (off-board)
    auto set = loadTestScenarioSet(...);
    auto occ = set.placement.unitsAt(1, 2);
    REQUIRE(occ.size() == 1);
    REQUIRE(set.roster.units[occ[0]].id == /*A's id*/ 10);
}

TEST_CASE("sibling resolution is case-insensitive") {
    // manifest says "bull1.MHX", disk file is "BULL1.mhx" -> loads
}
```

Write real fixtures (the existing `game_set_test.cpp` shows the TempDir + file-writing pattern; follow it exactly). Corpus additions to `corpus_battle_test.cpp`:

```cpp
TEST_CASE("corpus: all 213 scenarios full-load with roster, placement, tiles") {
    // for every .NSC: loadScenarioSet -> REQUIRE no throw;
    // every at-start unit's hexId decodes to col<xsize, row<ysize;
    // every hex tileId and non-sentinel list3 id resolves in TileInfoTable;
    // count scenarios where any placement/resolution anomaly occurs == 0.
}
```

- [ ] **Step 3: Extend `ScenarioSet`** (game_set.h):

```cpp
struct Roster {
    std::vector<UnitRecord> units;
    std::vector<LeaderRecord> leaders;
    std::vector<OrgRecord> orgs;
    // Resolved array indices, -1 when the id doesn't resolve (loud in tests;
    // rendering treats -1 as "skip decoration", never a crash):
    int unitTypeIndex(const UnitRecord&) const;   // vs SPREAD/UNITTYPE ids
    int weaponIndex(const UnitRecord&) const;     // vs SPREAD/WEAPON ids
    int leaderIndex(const UnitRecord&) const;     // vs sibling .LDR
    int orgIndex(const UnitRecord&) const;        // vs sibling .ORG
    // internal id->index maps built once at load (loader_ResolveRosterRefs
    // 00408b70 semantics: plain per-table linear id search)
};

struct Placement {
    // hex (col,row) -> indices into roster.units, at-start only:
    // hexId != 99999 && arrivalTurn == 0 (udt.md col 12/13; VERIFY the
    // arrival gate against the 00405ff0/004131e0-adjacent placement code and
    // the Task 1 capture's unit counts — if the original gates differently,
    // follow the original and update this comment + udt.md).
    const std::vector<int>& unitsAt(int col, int row) const;  // empty vector ref if none
};

struct ScenarioSet {
    ScenarioManifest manifest;
    ScenarioInfo info;
    ScenarioMap map;
    Roster roster;          // NEW
    Placement placement;    // NEW
};
```

`loadScenarioSet` gains: roster loads (`.UDT`/`.LDR`/`.ORG` via manifest names), spread tables handle (UNITTYPE/WEAPON via existing `loadSpreadTable`, TileInfo via Task 3 — pass `const GameDataPaths&`'s spreadDir; this finally uses the parameter the header said was "kept for" exactly this), placement build, and **case-insensitive sibling resolution**: a `resolveSibling(dir, name)` helper that returns the exact-case path if present else scans the directory for a case-insensitive match (throws the loud not-found error naming both attempts). Route ALL manifest-sibling opens through it.

- [ ] **Step 4: Run tests** — target tests + full `ctest` (304+ green; nothing existing may regress from the rename).

- [ ] **Step 5: Commit** — `git commit -m "feat(gamedata): roster+placement in ScenarioSet; code-correct UDT names; case-insensitive siblings"`

---

### Task 5: HexGeometry + Camera

**Files:**
- Create: `engine/src/battle/hex_geometry.h`, `hex_geometry.cpp`, `camera.h`, `camera.cpp`
- Test: `engine/tests/hex_geometry_test.cpp`, `engine/tests/camera_test.cpp`
- Modify: `engine/CMakeLists.txt` (new `add_library(cwg2_battle src/battle/hex_geometry.cpp src/battle/camera.cpp)`, PUBLIC include `src`, links PUBLIC `cwg2_render cwg2_gamedata`; tests)

- [ ] **Step 1: Read the pinned math** — unitgfx.md Q5 (constants 70/60/53/30, scroll formulas, −5 bias) and the `004845f0`/`0049fde0`/`00484800` shards (Task 2 renamed them). Record the column-parity direction you read (which parity gets the +30) in a header comment with the address citation.

- [ ] **Step 2: Write failing tests**

```cpp
#include <catch2/catch_test_macros.hpp>
#include "battle/hex_geometry.h"
using namespace cwg2;

TEST_CASE("hex absolute coordinates follow the 53/30 stagger") {
    REQUIRE(HexGeometry::absX(0) == 0);
    REQUIRE(HexGeometry::absX(1) == 53);
    REQUIRE(HexGeometry::absX(10) == 530);
    // row pitch 60; odd columns offset by 30 (VERIFY parity in step 1; flip
    // both these assertions and the impl together if the decomp says even):
    REQUIRE(HexGeometry::absY(0, 0) == 0);
    REQUIRE(HexGeometry::absY(0, 1) == 60);
    REQUIRE(HexGeometry::absY(1, 0) == 30);
    REQUIRE(HexGeometry::absY(1, 1) == 90);
}

TEST_CASE("hexId split matches col*100+row") {
    REQUIRE(HexGeometry::colOf(102) == 1);
    REQUIRE(HexGeometry::rowOf(102) == 2);
}

TEST_CASE("pixelToHex inverts hexToScreen inside the cell body") {
    Camera cam(/*mapCols=*/30, /*mapRows=*/30);
    cam.scrollTo(10, 10);
    auto [sx, sy] = hexToScreen(cam, 12, 9);
    auto hit = pixelToHex(cam, sx + 35, sy + 30);   // cell centre
    REQUIRE(hit.has_value());
    REQUIRE(hit->col == 12);
    REQUIRE(hit->row == 9);
}

TEST_CASE("camera clamps at all four edges") {
    Camera cam(25, 20);
    cam.scrollTo(-5, -5);
    REQUIRE(cam.scrollCol() >= 0);
    REQUIRE(cam.scrollRow() >= 0);
    cam.scrollTo(999, 999);
    REQUIRE(cam.scrollCol() <= cam.maxScrollCol());
    REQUIRE(cam.scrollRow() <= cam.maxScrollRow());
    // scroll steps move exactly one hex per call
    int c = cam.scrollCol();
    cam.scrollBy(-1, 0);
    REQUIRE(cam.scrollCol() == c - 1);
}
```

- [ ] **Step 3: Implement**

`hex_geometry.h`:

```cpp
#pragma once
#include <optional>
namespace cwg2 {

class Camera;

// The original's staggered hex layout (re/notes/unitgfx.md Q5; constants from
// FUN_004a0250(1), scroll math from state_SetMapScroll 004845f0, reader
// render_HexToScreen 00484800). Cells are 70x60; columns advance 53 px in x;
// <parity read in step 1> columns sit 30 px lower; a fixed -5 bias centres the
// 70-wide cell over the 53-px column pitch.
struct HexGeometry {
    static constexpr int kCellW = 70, kCellH = 60;
    static constexpr int kXPitch = 53, kYHalf = 30;
    static constexpr int kOriginBias = -5;
    static int absX(int col) { return kXPitch * col; }
    static int absY(int col, int row) { return kYHalf * (row * 2 + (col & 1)); }
    static int colOf(int hexId) { return hexId / 100; }
    static int rowOf(int hexId) { return hexId % 100; }
};

struct HexRef { int col = 0, row = 0; };
struct ScreenXY { int x = 0, y = 0; };

ScreenXY hexToScreen(const Camera&, int col, int row);
// Scans the visible window for the cell whose body contains (px,py) — the
// port of input_PixelToHex 004748d0 (topmost/last-drawn candidate wins; the
// original's ±slack is applied when Task 12 pins it from the shard).
std::optional<HexRef> pixelToHex(const Camera&, int px, int py);

}  // namespace cwg2
```

`camera.h`: `Camera(int mapCols, int mapRows)`; `scrollTo/scrollBy/scrollCol/scrollRow/maxScrollCol/maxScrollRow`; `pixelOffsetX() = kXPitch*scrollCol - kCenterX`, `pixelOffsetY() = kYHalf*scrollRow*2 - kCenterY`. The centring constants `kCenterX`/`kCenterY` (the original's `DAT_005f4520`/`DAT_005e05e0`) and the exact max-scroll bounds are **capture-pinned**: read them off Task 1's known-scroll screenshots (where hex (scrollCol,scrollRow) lands on screen) and the edge-clamp shots; cite `re/notes/battlefield.md` in the comment. Until Task 1 lands, use 0/0 and viewport-fits bounds — the tests above don't depend on the centring values, only on clamping monotonicity and step size.

- [ ] **Step 4: Run tests** → PASS. **Step 5: Commit** — `git commit -m "feat(battle): HexGeometry + Camera (53/30 stagger, clamped scroll)"`

---

### Task 6: TileSet

**Files:**
- Create: `engine/src/battle/tile_set.h`, `tile_set.cpp`
- Test: `engine/tests/tile_set_test.cpp`; extend corpus test
- Modify: `engine/CMakeLists.txt`

- [ ] **Step 1: Write failing tests**

```cpp
#include <catch2/catch_test_macros.hpp>
#include "battle/tile_set.h"
using namespace cwg2;

TEST_CASE("cell rect formula: (70*X, 60*Y, 70, 60) on page sheet") {
    // synthetic table with one row; synthetic 640x480 sheet injected via the
    // test-only ctor (see header) so no corpus files are needed
    TileInfoTable t = ...;  // id 5 -> page 0, cellX 4, cellY 0
    IndexedImage sheet; sheet.width = 640; sheet.height = 480;
    sheet.pixels.assign(640 * 480, 0);
    sheet.pixels[3 * 640 + 283] = 42;        // inside cell (4,0): x=280..349,y=0..59
    TileSet ts = TileSet::forTest(t, {std::move(sheet)});
    auto c = ts.cellForTileId(5);
    REQUIRE(c.has_value());
    REQUIRE(c->srcX == 280);
    REQUIRE(c->srcY == 0);
    REQUIRE(c->w == 70);
    REQUIRE(c->h == 60);
    REQUIRE(c->sheet->pixels[3 * 640 + 283] == 42);
    REQUIRE_FALSE(ts.cellForTileId(999).has_value());
}
```

Corpus addition: load the real TileSet (day), then for the four pixel-verified tileinfo.md rows check the cell rect is non-degenerate and the cell's pixels are not all one index (a real sprite, matching the doc's eyeball verification).

- [ ] **Step 2: Implement**

```cpp
#pragma once
#include <array>
#include <memory>
#include <optional>
#include <vector>
#include "assets/indexed_image.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/tileinfo.h"

namespace cwg2 {

struct CellRef {
    const IndexedImage* sheet = nullptr;
    int srcX = 0, srcY = 0, w = 0, h = 0;
};

// Terrain hex cells: hex{1..18}.lbm (nhex at night) cut on the fixed 9x8 grid
// of 70x60 cells; a TILEINFO row addresses cell (page, X, Y) -> pixel rect
// (70*X, 60*Y) (docs/formats/tileinfo.md). We keep decoded sheets and blit
// sub-rects — the original's extract-then-free (render_ExtractTileSprite
// 004422c0) was a memory optimization with identical pixel output.
class TileSet {
public:
    // Loads lazily: a page's sheet is decoded on first use. night selects the
    // nhex family (turn-schedule night flag; docs/formats/tileinfo.md).
    static TileSet load(const GameDataPaths&, const TileInfoTable&, bool night);
    static TileSet forTest(TileInfoTable, std::vector<IndexedImage> pages);

    std::optional<CellRef> cellForTileId(int tileId);
    // The battle master palette source is pinned in Task 10 (MAINSCRN.LBM);
    // sheets share it — expose page 0's CMAP for verification only.
    const std::array<Color, 256>& sheetPalette();

private:
    TileInfoTable table_;
    GameDataPaths paths_;
    bool night_ = false;
    std::vector<std::unique_ptr<IndexedImage>> pages_;  // index = page, null until loaded
};

}  // namespace cwg2
```

Loader: page → `hex{page+1}.lbm` / `nhex{page+1}.lbm` in picsDir(), via existing `loadLbm`; throw the loader's loud error upward (BattleScreen turns it into a notice). `cellForTileId`: `rowForId` → page/X/Y → CellRef.

- [ ] **Step 3: Run tests** → PASS. **Step 4: Commit** — `git commit -m "feat(battle): TileSet — hex sheet cells per TILEINFO grid addresses"`

---

### Task 7: MapRenderer — terrain layer

**Files:**
- Create: `engine/src/battle/map_renderer.h`, `map_renderer.cpp`, `engine/src/battle/battle_model.h`
- Test: `engine/tests/map_renderer_test.cpp`
- Modify: `engine/CMakeLists.txt`

- [ ] **Step 1: Read the compositor order** — the `0045d100` shard (per-hex: base tile → `004b7a40` decoration → units) and `render_DrawMapHex` 00442890 via render.md/tileinfo.md (base → up-to-4 overlays → terrain-mod cell). Record the hex iteration order (row-major? column-major? it decides overlap at cell edges — cells are 70 wide on a 53 pitch, so **draw order matters**; cite the shard in a map_renderer.cpp comment).

- [ ] **Step 2: `battle_model.h`** — the loaded-state bundle screens and renderer share:

```cpp
#pragma once
#include <optional>
#include "gamedata/game_set.h"

namespace cwg2 {

// Everything the battle screen renders from. Owns the loaded set; selection is
// an index into set.roster.units (nullopt = none).
struct BattleModel {
    ScenarioSet set;
    int playerSide = 0;                    // chosen army (0=Confederate)
    bool night = false;                    // first-turn schedule night flag
    std::optional<int> selectedUnit;
};

}  // namespace cwg2
```

- [ ] **Step 3: Write the failing test** (terrain only; synthetic 2×2 map through `TileSet::forTest`):

```cpp
TEST_CASE("terrain compose: base tile pixels land at the hex's screen position") {
    // map 2x2, all hexes tileId 5 -> the synthetic cell from tile_set_test;
    // camera at (0,0), no centring. Hex (1,0) -> screen (53-5, 30-5).
    MapRenderer r(...);
    IndexedFramebuffer fb; fb.clear(0);
    r.renderTerrain(fb, cam, model, /*animFrame=*/0);
    REQUIRE(fb.pixel(48 + 3 /*cell-local x=3? use a marked pixel*/, ...) == 42);
    // overlay draws after base: hex with list3 = {overlayId,99999,...} shows
    // the overlay's marked pixel over the base's at the same cell-local spot
}
```

Use two distinct marked pixels (base cell vs overlay cell) so the assertion pins layering, not just presence. Also: a hex whose `terrModIdx != 99999` draws the mod cell last (skip this assertion if Task 2 gap 3 came back unlocatable).

- [ ] **Step 4: Implement `renderTerrain`** — iterate the visible hex window (from Camera + HexGeometry, padded one cell each side) in the original's order; per hex: `cellForTileId(hex.tileId)` blit at `hexToScreen(...) + kOriginBias` (colorKey0=true); then each non-sentinel `list3` overlay id in file order; then the terrain-mod cell for `terrModIdx != 99999` (source per Task 2 gap 3; 72-cell bank in `MapBitsSet` or its own small set — put it where the pinned loader says it lives). Water: **static** (post-capture amendment — the oracle battle frame shows no water animation and no palette cycling, battlefield.md; drop the `animFrame` parameter, compose page-8/TerrFx-0x100 tiles exactly once like any other tile via whatever static path the `00442c70` shard implies). **Map labels:** draw label text after the terrain layers per Task 2 gap 4's pinned placement (font/ink per the `004b72f0` shard + battlefield.md's gold drop-shadow observation — labels are REQUIRED post-capture). `renderTerrain` never throws — missing tile ids skip (corpus proves there are none, but a hand-edited scenario must not crash the frame).

- [ ] **Step 5: Run tests; commit** — `git commit -m "feat(battle): MapRenderer terrain layer (base/overlay/mod, original draw order)"`

---

### Task 8: UnitSpriteSet + MapBitsSet

**Files:**
- Create: `engine/src/battle/unit_sprites.h`, `unit_sprites.cpp`, `map_bits.h`, `map_bits.cpp`
- Test: `engine/tests/unit_sprites_test.cpp`, `engine/tests/map_bits_test.cpp`
- Modify: `engine/CMakeLists.txt`

- [ ] **Step 1: Read** unitgfx.md Q1/Q2 + the (renamed) `sprite_LoadUnitSprites` and `render_LoadMapBits` shards. Pin the mapbits bank layout (which cell rows/cols are counters, org markers, pips, dug-in — the cutter's loop bounds give the grid).

- [ ] **Step 2: Failing tests**

```cpp
#include <catch2/catch_test_macros.hpp>
#include "battle/unit_sprites.h"
using namespace cwg2;

TEST_CASE("unit cell rect: class row-pair + facing/sub column layout") {
    // Sheet layout (unitgfx.md Q1): class&3 -> rows (state + (class&3)*2);
    // col = facing<3 ? facing*3+sub : 7. Cells 70x60 on the 640x480 sheet.
    UnitSpriteSet us = UnitSpriteSet::forTest(...);  // 8 synthetic sheets
    auto c = us.cell(/*gfxClass=*/0, /*side=*/0, /*state=*/0, /*facing=*/0, /*tier=*/0);
    REQUIRE(c.has_value());
    REQUIRE(c->srcX == 0);
    REQUIRE(c->srcY == 0);
    auto c2 = us.cell(0, 0, /*state=*/1, /*facing=*/2, /*tier=*/1);
    REQUIRE(c2->srcX == 70 * 7);       // facing 2, sub 1 -> col 2*3+1=7
    REQUIRE(c2->srcY == 60 * 1);       // state 1, class 0 -> row 1
    auto c3 = us.cell(/*gfxClass=*/5, 0, 0, /*facing=*/3, /*tier=*/0);
    REQUIRE(c3->sheet == us.sheetForTest(0, /*fileIndex=*/1));  // class 5 -> file 2 of the group
    REQUIRE(c3->srcX == 70 * 7);       // facing 3 (group 9) -> fixed col 7
    REQUIRE(c3->srcY == 60 * ((5 & 3) * 2));
}

TEST_CASE("side selects the sheet family") {
    // side 0 -> south sheets, side 1 -> north (unitgfx.md: army axis)
}
```

(If Step 1's shard read contradicts any coordinate here, fix test AND impl together and note the correction in unitgfx.md.)

- [ ] **Step 3: Implement.** `UnitSpriteSet::load(paths)`: decode `south1..4.lbm` (side 0) and `north1..4.lbm` (side 1) — full zoom only; file index within side = `gfxClass / 4`; expose `cell(gfxClass, side, state, facing, tier)` returning the rect (always computable; blank art cells are naturally transparent). Range-check inputs, `nullopt` out of range. `MapBitsSet::load(paths, night)`: decode `mapbits.lbm`/`nmapbits.lbm`, expose the banks Step 1 pinned:

```cpp
class MapBitsSet {
public:
    static MapBitsSet load(const GameDataPaths&, bool night);
    CellRef counter(int side) const;                       // box/counter fallback
    CellRef orgMarker(int side, int pos) const;            // side*3+pos (unitgfx.md)
    CellRef stackPip(int side, int occ, int n) const;      // (side*3+occ)*3 + n-1
    CellRef dugInMarker(int side, int occ) const;          // side*3+occ
    CellRef terrainModCell(int modIdx) const;              // 72-slot bank, if Task 2 pinned
                                                           //   its filler here; else omit
};
```

Bank cell rects come from the cutter's pinned grid (Step 1) — hardcode with the address citation, and add one test per bank asserting its rect against the pinned grid.

- [ ] **Step 4: Run tests; commit** — `git commit -m "feat(battle): UnitSpriteSet + MapBitsSet (pinned cell layouts)"`

---

### Task 9: MapRenderer — unit layer

**Files:**
- Modify: `engine/src/battle/map_renderer.{h,cpp}`
- Test: extend `engine/tests/map_renderer_test.cpp`

- [ ] **Step 1: Read the (renamed) `sprite_DrawUnit` 004d9180 shard** — exact sub-draw order (figure/counter → org marker → pips → dug-in → label) and each marker's pixel offset from the cell origin. Also `sprite_SelectUnitCell` 004d9740 for the selector inputs (Task 2 pinned the roster fields).

- [ ] **Step 2: Failing tests** (synthetic model; marked pixels per layer):

```cpp
TEST_CASE("unit figure draws at its hex; markers stack in original order") { ... }
TEST_CASE("stacked hex (2 occupants) draws BOTH figures, offset vertically") { ... }
TEST_CASE("hex outlines: blue at-rest friendly, white selected, red selected enemy") { ... }
TEST_CASE("dug-in unit draws the entrenchment (shovel) marker") { ... }
TEST_CASE("VP flag marker draws at its hex in the owning side's art") { ... }
TEST_CASE("strength tier: men below the type threshold picks tier 1/2 cell") { ... }
```

Each test = build a tiny BattleModel with the relevant unit fields, render, assert the layer's marked pixel. Write them for real (the synthetic-sheet helpers from Tasks 6/8 make each ~15 lines).

- [ ] **Step 3: Implement `renderUnits`** in the per-hex loop after terrain (matching `0045d100`): per occupant — selector (gfxClass from `roster.unitTypeIndex` → UNITTYPE gfx column (Task 2 gap 1); side; state bit (Task 2 gap 2, default 0 if unpinned — note it); facing from the pinned roster field; tier from men vs threshold) → figure `CellRef`. **Stacked hexes draw every occupant's figures, vertically offset (battlefield.md; the oracle shows no counter/box at battle start — apply whatever narrower fallback Task 2 gap 7's re-read established, or none).** Then: hex outline chrome per unit state (art/site per Task 2 gap 6; colors blue/white/red per battlefield.md), dug-in shovel marker, org/leader marker, stack pips if the re-read confirms them, VP flag markers (Task 2 gap 5), then the name/strength label per the `004b9990` shard (font choice + ink verified against Task 1 captures — expect `ctx.smallFont` / drawTextPreserve; the renderer takes a `const FontAtlas&` parameter, no AppContext dependency).

- [ ] **Step 4: Run tests; commit** — `git commit -m "feat(battle): unit layer — figures, counter rule, markers, labels"`

---

### Task 10: BattleScreen + app wiring

**Files:**
- Create: `engine/src/shell/screens/battle_screen.h`, `battle_screen.cpp`
- Modify: `engine/src/shell/game_phase.h` (add `Battle`), `engine/src/shell/screens/scenario_select_screen.cpp` (START), `engine/src/main.cpp` (`--scenario`), `engine/CMakeLists.txt`
- Test: `engine/tests/battle_screen_test.cpp`

- [ ] **Step 1: Failing tests** (screens are testable without SDL — Stage 4 precedent in the screen tests):

```cpp
TEST_CASE("enter() installs the battle palette and composes a frame") {
    AppContext ctx{};  // no SDL, synthetic paths via TempDir fixture
    BattleScreen s(makeTestModel());
    s.enter(ctx);
    IndexedFramebuffer fb;
    s.render(ctx, fb);
    // background not all one index; palette entry 0 forced black (Stage 4 rule)
}
TEST_CASE("opens with the turn modal; OK dismisses and selects the first player unit") {
    // modal text: "<Side> Commander: Prepare to issue orders." + "Turn 1 out of N"
    // (battlefield.md); N from the scf.md turn-count formula. After OK:
    // model.selectedUnit == first at-start unit of playerSide.
}
TEST_CASE("arrow keys scroll one hex step; camera clamps") { ... }
TEST_CASE("Escape returns to previousPhase") { ... }
TEST_CASE("phase() is GamePhase::Battle") { ... }
```

- [ ] **Step 2: `GamePhase::Battle`** — add with the evidence comment: entry value 0x3a1, what `loader_ReadNscScenario` 00405080 sets on scenario load (state.md); 0x3a0/0x3a1 = side 0/side 1 turn halves (subsystem-map §3).

- [ ] **Step 3: Implement BattleScreen.**
  - ctor takes a ready `BattleModel` (loading happens BEFORE the screen swap so failures stay on the select screen).
  - `enter()`: master palette = `MAINSCRN.LBM` (or the variant battlefield.md pinned) CMAP via `ctx.palette.setMaster` (+ index-0-black rule is already in setMaster); `ctx.style.resolve` not needed unless a notice shows — resolve anyway (cheap, invariant-safe); build TileSet/UnitSpriteSet/MapBitsSet (throw → caller shows notice, screen never half-enters); center camera on the first at-start unit of `playerSide` (matches the post-OK auto-select behavior, battlefield.md); **show the turn modal** ("<Side> Commander: Prepare to issue orders." / "Turn 1 out of N", wood-styled NoticeBox variant; OK dismisses and selects the first player unit); cursor = **sword over the map, hand over the bottom bar** (battlefield.md); music per MUSIC.TXT battle row (read the cue sheet like MainMenu does; ear-check deferred to fidelity).
  - `handleEvent()`: Up/Down/Left/Right/PageUp/PageDown → `cam.scrollBy` per the original's key→direction mapping (`input_ScrollKeyToDir` 00484660 semantics — arrows scroll, read the shard for diagonal/page behavior); Escape → `ctx.screens` back to ScenarioSelect (previousPhase pattern from OptionsScreen); mouse handled in Task 12.
  - `update(dt)`: edge-scroll — mouse within 2 px of a framebuffer edge scrolls that direction at the original's cadence (`input_EdgeScrollTick` 004d2eb0; read the shard for the margin/repeat; capture-verify). (No water animation — battlefield.md.)
  - `render()`: terrain + units via MapRenderer, then HUD chrome (Task 11 fills panels; until then blit the raw background so the screen is viewable).
  - `wantsPaletteCycle()`: **false** (post-capture: no palette cycling is visible on the battle screen — battlefield.md "Animation / palette").
- [ ] **Step 4: Wire START** (scenario_select_screen.cpp): on START with a selected battle + side — `loadScenarioSet` in a try/catch; catch → `NoticeBox` with the thrown message, stay; success → build `BattleModel{set, side, night}` (night from `info.firstTurn.hour` indexing the TURNTIME schedule's night flag — load TURNTIME via spread; the exact column per tileinfo.md's "turn-schedule entry field == 1" note and the `007d0d20 +0x0` read in unitgfx.md) → push BattleScreen. (Task 10.5 reroutes this through the BriefingScreen; wiring direct-to-battle first keeps this task independently verifiable.)
- [ ] **Step 5: `--scenario <stem> [--side 0|1]`** in main.cpp: after data-path resolve, if present — find the `.NSC` case-insensitively in scenarioDir(), full-load, on success skip intro/credits/menu and start on BattleScreen; on failure print the loader's message to stderr and exit 2.
- [ ] **Step 6: Run all tests; manual boot check** — `./engine/build/cwg2 --data iso/CWG2DATA --scenario BULL1` shows a scrollable battlefield (visual pass is Task 13's job; this step just proves it runs).
- [ ] **Step 7: Commit** — `git commit -m "feat(shell): BattleScreen — palette, scroll input, START + --scenario entry"`

---

### Task 10.5: BriefingScreen (post-capture addition)

**Files:**
- Create: `engine/src/shell/screens/briefing_screen.h`, `briefing_screen.cpp`
- Modify: `engine/src/shell/screens/scenario_select_screen.cpp` (START → briefing; plus the two select-screen fidelity fixes), `engine/src/shell/screens/campaign_select_screen.cpp` only if its START path shares the wiring, `engine/CMakeLists.txt`
- Test: `engine/tests/briefing_screen_test.cpp`

Ground truth: battlefield.md "Flow" section + 11-briefing-screen.png. The screen between select-START and the battle: left wood panel with the scrollable `.FTD` briefing text (title line + paragraphs, gold down-arrow scroll button), right wood panel with the gold battle nameplate, the two `.SCF` commanders (portraits from their `gfx_id` — RE-verify the portrait sheet: candidates CLEADER.LBM/ULEADER.LBM; grep strings.txt and eyeball with cwg2tool), the `.OVW` thumbnail, and a small gold `start` button.

- [ ] **Step 1: Pin the art + phase.** Find the briefing screen's backdrop art (wood panels — likely a PICS LBM; compare 11-briefing-screen.png against cwg2tool dumps) and its `g_CurrentPhase` constant (a 0x3d2–0x3e4 setup phase; check `state_BuildPhaseControls` 0043d060's switch for a case that builds start-button click regions). Record both in battlefield.md.
- [ ] **Step 2: Failing tests** — enter() with a test ScenarioSet renders the `.FTD` first line at the text origin; commander names render under the portrait slots; `start` (click or Enter) pushes BattleScreen; BACK/Escape returns to the select screen.
- [ ] **Step 3: Implement.** `BriefingScreen(BattleModel ready)` — it receives the already-loaded model (the select screen loads on START as in Task 10 step 4) and hands it to BattleScreen on start, so a briefing BACK costs nothing. `.FTD` text: load via the manifest's scenario stem + `.ftd` (the scf.md `text=` key names it), render with menuFont line-wrapped into the left panel, scroll button + PageUp/Down/wheel scrolls. Portraits: blit from the pinned sheet by gfx id. `.OVW`: decode via `loadPcx`, blit at the pinned rect.
- [ ] **Step 4: Select-screen fidelity fixes (same commit):** on selection, decode the entry's `.OVW` and blit it in the center column (replacing the at-rest bridge etching area per 10-battle-select-populated.png); selected flag draws the full-color plate (polarity pinned — battlefield.md S1; drop any faded-flag TODO left from Stage 4).
- [ ] **Step 5: Run tests; commit** — `git commit -m "feat(shell): BriefingScreen (.FTD text, commanders, .OVW) + select-screen OVW preview and flag polarity"`

---

### Task 11: HUD panels (capture-pinned)

**Files:**
- Modify: `engine/src/shell/screens/battle_screen.{h,cpp}` (panel rendering; a small `BattleHud` helper class in the same files is fine — split to `battle_hud.{h,cpp}` if battle_screen.cpp passes ~500 lines)
- Test: extend `engine/tests/battle_screen_test.cpp`

Ground truth: battlefield.md "Bottom bar" + "Minimap window" sections (the
at-start HUD is ONE bottom wood bar + a floating minimap window — no top bar,
no separate message bar).

- [ ] **Step 1: Transcribe battlefield.md's HUD facts** into named constants (`kBottomBarRect`, `kLeftPanelRect`, `kRightPanelRect`, `kMessageStripRect`, button plate rects, minimap default rect) — measure off the 2× Retina screenshots (divide by 2; battlefield.md "Open items" scale note) and the panel wndprocs' blit rects in the decomp (`ui_Unit1WndProc` 00478500 / `ui_Unit2WndProc` 0044df70 / `ui_ButtonBar*` — CreateWindow rects in `ui_RegisterUiWindows`/`ui_CreateUiWindow` callers pin them exactly; prefer the decomp numbers, verify against shots). Chrome art: identify the bottom-bar wood + plates source (PANEL.LBM / SCRNPART.LBM — eyeball with cwg2tool against the shots).
- [ ] **Step 2: Failing tests** — with a Confederate unit selected: left panel shows leader name + org text at the pinned origin (FontAtlas ink-pixel assert, Stage 4 origin-pin pattern), boot number = unit movePoints, strength number = unit men; with a Union unit also selected: right panel populated independently; message strip renders the hover hint fed to it; minimap: unit dots at map-proportional positions, viewport rect CLAMPED inside the minimap rect at an edge camera (the deliberate divergence — battlefield.md).
- [ ] **Step 3: Implement the bottom bar** — `BattleHud` class (own files `battle_hud.{h,cpp}`): two `UnitPanel`s (Confederate left / Union right, independently persistent per battlefield.md): leader portrait (sheet per Task 10.5's portrait-source pin or the unit-panel's own portrait bank — RE-verify; if the source resists, draw every other field and file the portrait as a fidelity follow-up), boot/movement + rifle/ammo numbers (movePoints + the ammo field Task 2's UDT offset map identifies — if unpinned, render movePoints only and note it), figurine strip (unit-type figures from the sheet the decomp pins — likely WEAPPART/SCRNPART cells), boxed strength number (men), name+org text line, terrain thumbnail (the unit's hex terrain view — art source per decomp; defer to fidelity if unpinned). Button strip: blit the plate art, hover sets the message strip to the pinned hint strings (battlefield.md's verbatim table); all buttons inert. Message strip: center text, idle = selection-context hint per capture.
- [ ] **Step 4: Implement the minimap window** — floating, draggable by title bar (title = `.MPF` description upper-cased; blue focused / gray unfocused per battlefield.md), whole-map terrain thumbnail (scale the map: render terrain cells at minimap scale OR blit the `.OVW` — compare 13-*.png against the scenario's `.OVW` with cwg2tool to decide which the original uses; record the answer in battlefield.md), blue/red unit dots, white viewport rect clamped inside the window, click-inside recenters the camera. No close control.
- [ ] **Step 5: Run tests; commit** — `git commit -m "feat(shell): battle HUD — dual unit panels, button strip + hints, minimap window"`

---

### Task 12: Selection

**Files:**
- Modify: `engine/src/battle/hex_geometry.cpp` (hit-test slack per shard), `engine/src/shell/screens/battle_screen.{h,cpp}`
- Test: extend `engine/tests/battle_screen_test.cpp` + `hex_geometry_test.cpp`

**Selection is RIGHT-click** (battlefield.md — left-click is the Stage 6 order gesture and stays inert). `UiEvent` has no button distinction today: extend it first.

- [ ] **Step 1: Extend UiEvent + app loop** — add `bool rightButton` to `UiEvent` (default false; `mouseDown(x, y, /*right=*/bool)` factory overload keeps every existing call site compiling) and translate `SDL_BUTTON_RIGHT` in main.cpp's event loop. Existing widgets ignore right-button downs (add the guard in `WidgetGroup::handleEvent`'s hit-test path: right-clicks route to the screen, not to widget focus/capture — one test in widget tests).
- [ ] **Step 2: Pin the hit-test details** — the (renamed) `input_PixelToHex` 004748d0 shard: candidate scan order, the ±0xf/+10 slack rects, multi-candidate resolution. Update `pixelToHex` + its tests to match. **Task 5 carry-over:** at a map's true top edge, strict 70×60 containment leaves a triangular no-hit notch in odd columns' first 25 px (documented in the Task 5 coverage test's comment); confirm the ported slack covers it (that is what softens the edge in the original) and move the full-coverage test back to scrollTo(0,0) if it now passes there.
- [ ] **Step 3: Failing tests** — right-click on a unit's hex selects it (model.selectedUnit set; the matching side's panel rebinds — enemy selection fills the Union panel); repeat right-click on a 2-stack cycles occupants; right-click on empty hex does NOT clear (battlefield.md); left-click on the map does nothing; selected unit's hex outline turns white (friendly) / red (enemy) — outline chrome unit-tested in Task 9, here assert the screen wires selection state through; message strip shows the context hints ("LC - Move selected unit to this location" with a friendly selection over open ground; "LC Attack unit, RC Select unit" hovering an enemy; "LC for Data, RC Select stacked unit" hovering an own stack — verbatim strings from battlefield.md).
- [ ] **Step 4: Implement** — right MouseDown → `pixelToHex` → occupant selection per capture semantics (cycle on repeat; both side panels persistent); hover → message-strip hint selection; cursor stays sword over map / hand over bar (Task 10 set the split; keep it correct over the minimap + modal).
- [ ] **Step 5: Run tests; commit** — `git commit -m "feat(shell): battle selection — right-click hit-test, stack cycling, panel + hint binding"`

---

### Task 13: Fidelity pass + stage wrap-up + PR

**Files:**
- Modify: whatever the diffs demand; `re/notes/battlefield.md` (verdict rows)

- [ ] **Step 1: Pixel diff harness runs** (scratch tool, not committed — the Stage 4 Task 19/22 precedent): compose frames at battlefield.md's captured camera positions for BULL1 + the large scenario; diff tile layer, then units, then HUD against the captures. Fix divergences (stagger parity, centring constants, draw order, marker offsets are the likely suspects). Record per-layer verdicts in battlefield.md.
- [ ] **Step 2: Live session with Andy** (side-by-side vs oracle): scroll feel + clamps, selection behavior + hint strings, panel contents field-by-field, briefing screen, minimap drag/recenter/focus colors, turn modal, music ear-check, plus battlefield.md's "Open items" (menu-bar toggle probe, terrain stipple artifact-or-art, briefing BACK). Water/palette animation already verdicted: none (battlefield.md).
- [ ] **Step 3: Full gate sweep**

```bash
cmake --build engine/build -j && ctest --test-dir engine/build --output-on-failure
python3 re/scripts/LintAnnotations.py re/annotations
python3 re/scripts/CheckCoverage.py re/functions.txt re/annotations --strict
python3 re/scripts/CheckCoverage.py re/functions-promoted.txt re/annotations --strict
python3 -m unittest discover -s re/scripts -p 'test_*.py'
git status --porcelain   # no strays (screenshots/bmp/scratch tools)
```

- [ ] **Step 4: PR** — branch `stage5-battle-rendering` → main, body: deliverable statement, per-task summary, gate results, backlog list (anything deferred with reasons: zoom/overview, secondary panels, unpinned label placement if so, portrait follow-ups, animation gaps). Andy merges.

---

## Self-review checklist (run before handing the plan over)

Covered spec sections → tasks (as amended post-capture): oracle fix/capture → T1; RE prep (+VP flags, outlines, stacking re-read) → T2; typed TileInfo → T3; roster/placement/case-insensitive → T4; HexGeometry/Camera → T5; TileSet → T6; terrain+static water+mod compose+map labels → T7; UnitSpriteSet/MapBitsSet → T8; unit layer/stacking/outlines/markers/VP flags/labels → T9; BattleScreen/turn modal/palette/scroll/entry/--scenario/music/night/notices → T10; BriefingScreen + select-screen fixes → T10.5; HUD (dual panels, button strip, minimap) → T11; right-click selection → T12; fidelity+PR → T13. Error handling: T4 (loud siblings), T7 (frame never throws), T10 (notice on load failure, exit 2 on bad stem). Every gate named in the primer is exercised in T2 and T13.
