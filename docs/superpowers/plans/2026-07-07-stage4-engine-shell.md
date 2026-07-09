# Stage 4 — Engine Shell Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Title screen and menus navigable — intro movies, title/main menu, scenario select, campaign select, options, load/save shell — with correct palettes, sprite cursor, and transitions; plus the Stage 4 RE lane (resource dump, LAB_ force-promotion, types.h, lint upgrades) and carried-over cleanups.

**Architecture:** Clean screen-stack (`ScreenManager` + `Screen` per menu) over the existing 640×480 8-bit `IndexedFramebuffer`; retained-mode widget toolkit laid out from dumped dialog templates, drawn through a `WidgetStyle` interface (`Win95Style` now, themable later — issue #3). `GamePhase` documents the mapping to the original `g_CurrentPhase` constants. RE ground truth (oracle capture + PE resource dump) lands first and feeds the screen tasks.

**Tech Stack:** C++20, SDL2, CMake, Catch2 v3 (existing); Python 3 + `pefile` (resource dump, local-only venv); Ghidra 12.1.2 via PyGhidra (`re/scripts/ghidra_run.sh`).

**Spec:** `docs/superpowers/specs/2026-07-07-cwg2-stage4-engine-shell-design.md` — read it first.

---

## Context primer (read before any task)

- The engine composes into `cwg2::IndexedFramebuffer` (`engine/src/platform/framebuffer.h`): 640×480 indexed pixels + 256 `Color` palette, `toRGBA()` → SDL streaming texture, integer-scaled (see `engine/src/main.cpp` for the present loop pattern).
- Asset decoders (all throwing, loud-fail): `parseLbm/loadLbm` (`assets/lbm.h`, returns `IndexedImage`), `parseWav/loadWav` (`assets/wav.h`), `SmkVideo` (`assets/smk_video.h`), `IniDoc` (`assets/ini.h`), typed gamedata loaders (`gamedata/scenario.h`, `gamedata/campaign.h`). `GameDataPaths` (`gamedata/gamedata_paths.h`) locates the data dirs.
- Tests: Catch2, `engine/tests/*.cpp`, registered in `engine/CMakeLists.txt` (`cwg2_tests` target, `CWG2_REPO_ROOT` define). Corpus tests skip when `gamefiles/`/`iso/` are absent (CI). Build: `cmake -B engine/build -S engine && cmake --build engine/build -j` ; run: `ctest --test-dir engine/build --output-on-failure`.
- RE ground rules: `re/export/` and `re/CWG2/` are **gitignored**; `re/functions.txt` is the **pristine** 2403-line auto-analysis inventory and must never change; every named annotation carries evidence; **never paste decompiled C bodies into committed files** — addresses, identifiers, constants, paraphrase only.
- Annotation DB: `re/annotations/{functions.d,globals.d,comments.d}/*.tsv` + `subsystems.txt`; schema in `re/annotations/README.md`. Gates (all must stay green at every commit): `python3 re/scripts/LintAnnotations.py re/annotations`, `python3 re/scripts/CheckCoverage.py re/functions.txt re/annotations --strict`, `python3 -m unittest discover -s re/scripts -p 'test_*.py'` (26 tests; CI runs the same — there is no pytest here), plus the engine build + ctest (87 tests).
- Ghidra cycle: `re/scripts/ghidra_run.sh "$PWD/re/scripts/ApplyAnnotations.py" "$PWD/re/annotations"` then `re/scripts/ghidra_run.sh "$PWD/re/scripts/ExportDecomp.py" "$PWD/re/export"`. Regeneration story: `re/README.md`.
- Key RE references for this stage: `re/notes/ui.md` (screen inventory, dialog templates, LAB_ tables), `re/notes/render.md` (palette, fonts), `re/notes/av.md` (sprite cursor, SMK brackets), `re/notes/state.md` (phase machine), `docs/re/subsystem-map.md` (overview).

## File structure (what Stage 4 creates/modifies)

```
re/scripts/dump_resources.py        NEW  PE resource dumper (pefile; local venv)
re/scripts/PromoteLabProcs.py       NEW  PyGhidra script: force-promote LAB_ procs
re/scripts/ApplyTypes.py            NEW  PyGhidra script: apply re/types.h structs
re/types.h                          NEW  recovered struct definitions (evidence-cited)
re/functions-promoted.txt           NEW  second inventory: promoted dialog/window procs
re/annotations/functions.d/ui-dlgprocs.tsv  NEW  rows for promoted procs
re/notes/resources.md               NEW  resource-dump findings (templates→screens pinned)
re/notes/shellflow.md               NEW  oracle capture: boot→menu flow ground truth
re/notes/fonts.md                   NEW  font-atlas carving rules (from decomp read)
re/oracle/                          NEW  gitignored oracle screenshots
.github/workflows/ci.yml            MOD  second CheckCoverage invocation (promoted inventory)
re/scripts/LintAnnotations.py       MOD  quote-verbatim + stale-name checks
re/scripts/test_lint_annotations.py MOD  tests for the new checks

engine/src/render/blit.{h,cpp}      NEW  rect/blit primitives into IndexedFramebuffer
engine/src/render/palette.{h,cpp}   NEW  PaletteManager (master/range/cycle)
engine/src/ui/font_atlas.{h,cpp}    NEW  FontAtlas carved from fonts.lbm/font5.lbm
engine/src/ui/dialog_units.{h,cpp}  NEW  dialog-unit→pixel conversion
engine/src/ui/widget.{h,cpp}        NEW  Rect, UiEvent, Widget, WidgetGroup (focus/dispatch)
engine/src/ui/style.h               NEW  WidgetStyle interface
engine/src/ui/win95_style.{h,cpp}   NEW  Win95 chrome implementation
engine/src/ui/label.{h,cpp} button.{h,cpp} scrollbar.{h,cpp}      NEW
engine/src/ui/listbox.{h,cpp} editbox.{h,cpp} combobox.{h,cpp}
              radiogroup.{h,cpp} checkbox.{h,cpp}                 NEW
engine/src/ui/cursor.{h,cpp}        NEW  SpriteCursor (mouse01/02.lbm frames)
engine/src/shell/game_phase.h       NEW  GamePhase enum + original-constant mapping
engine/src/shell/screen.h           NEW  Screen interface, AppContext
engine/src/shell/screen_manager.{h,cpp} NEW  exit-before-enter, music trigger, modal notice
engine/src/shell/music_player.{h,cpp}   NEW  looping WAV streamer on AudioOutput
engine/src/shell/smk_player.{h,cpp}     NEW  blocking SMK playback (skippable) + palette bracket
engine/src/shell/prefs.{h,cpp}          NEW  options persistence
engine/src/shell/screens/title_screen.{h,cpp} main_menu_screen.{h,cpp}
    scenario_select_screen.{h,cpp} campaign_select_screen.{h,cpp}
    options_screen.{h,cpp} load_save_screen.{h,cpp}               NEW
engine/src/main.cpp                 MOD  real app loop (data path, preload, intro, screens)
engine/src/gamedata/gamedata_paths.h MOD  picsDir()/musicDir()/soundDir()/videoDir()
engine/src/gamedata/game_set.{h,cpp} NEW  aggregate Scenario/Campaign loaders + validation
engine/tests/…                      NEW  one test file per new unit (named below per task)
engine/CMakeLists.txt               MOD  new libs cwg2_render, cwg2_ui, cwg2_shell; test files
```

Widget-toolkit conventions (all widget tasks follow these):

- Coordinates are absolute 640×480 framebuffer pixels; `Rect{x,y,w,h}`.
- Palette-index colors only; `Win95Style` resolves its chrome colors against the active palette at screen enter via `nearestIndex()` (Task 9).
- Event flow: `WidgetGroup::handleEvent` hit-tests mouse events (topmost wins, mouse-capture between down/up), routes key events to the focused widget, handles Tab/Shift-Tab focus traversal itself. Return `true` = consumed.
- Widgets never call SDL; they see only `UiEvent`, `IndexedFramebuffer`, `WidgetStyle`, `FontAtlas`.

---

### Task 1: Oracle flow capture (ground truth, human-in-the-loop)

**This task needs Andy at the keyboard** (the Wine oracle is a GUI). The implementer prepares the checklist and processes the results; Andy drives the game and captures.

**Files:**
- Create: `re/notes/shellflow.md`
- Create: `re/oracle/` (screenshots; add `re/oracle/` to `.gitignore` — original art never gets committed)
- Modify: `.gitignore`

- [ ] **Step 1: Add `re/oracle/` to `.gitignore`**

Append the line `re/oracle/` to the repo-root `.gitignore` (keep the existing entries; there are already `re/export/`, `re/CWG2/`, `gamefiles/`, `iso/` lines — match their style).

- [ ] **Step 2: Write the capture checklist into `re/notes/shellflow.md` (skeleton)**

Create the file with this skeleton — the capture session fills the observation columns:

```markdown
# Shell flow — oracle capture (Stage 4 ground truth)

Boot→menu flow of the original under the Wine oracle. Screenshots live in
re/oracle/ (gitignored — original art). This note records *facts a
reimplementation needs*: flow order, per-screen contents, cursor shapes,
palette/transition behavior. Text and layout facts only; no image data.

## Capture checklist (one row per observation; fill during the session)

| # | observation | result |
|---|---|---|
| 1 | Intro movie order and skip behavior (key? click? per-movie or whole sequence?) | |
| 2 | What appears after intro: title art file? straight to main menu? | |
| 3 | Main menu: exact button/menu items, order, which are enabled | |
| 4 | Menu bar contents (File/Options/… every item, grayed state) | |
| 5 | Scenario select: layout, list contents/order, description behavior, buttons | |
| 6 | Campaign select: same | |
| 7 | Options screen(s): every control, its default, where reachable from | |
| 8 | Load/save screen: layout, list contents, buttons | |
| 9 | Cursor shape per screen/region (arrow/wait/game sprite; when does the sprite cursor appear?) | |
| 10 | Transitions: fade vs cut on each screen change; palette visibly swaps? | |
| 11 | Palette cycling visible anywhere in the shell (water/flag shimmer)? | |
| 12 | Music: which track plays on title/menus; does it change per screen? | |
| 13 | Window title, initial window size behavior | |

## Screenshot index

| file (re/oracle/) | screen |
|---|---|
```

- [ ] **Step 3: Run the capture session with Andy**

Andy launches the oracle (Whisky/Kegworks wrapper from Stage 0) and walks: boot → intro (once unskipped, once skipped) → title/main menu → each in-scope screen (scenario select, campaign select, options, load/save) → cancel paths back. For each screen: `screencapture -i re/oracle/NN-name.png` (macOS interactive capture). Record every checklist row in `shellflow.md` as it's observed. Screenshot each distinct cursor shape too (zoom later).

- [ ] **Step 4: Fill in shellflow.md observations + screenshot index**

Every checklist row filled ("not observed" is an acceptable value with a reason). Add a short "Consequences for the port" section at the bottom: title/main-menu split or single screen, transition style to implement, music track filenames (match against `iso/CWG2DATA/MUSIC/` listing), options set for `Prefs` (Task 21).

- [ ] **Step 5: Commit**

```bash
git add .gitignore re/notes/shellflow.md
git commit -m "re: oracle capture of boot→menu shell flow (Stage 4 ground truth)"
```

---

### Task 2: PE resource dump

**Files:**
- Create: `re/scripts/dump_resources.py`
- Create: `re/notes/resources.md`
- Modify: `.gitignore` (add `re/export-resources/` if not covered; the raw dump directory)

- [ ] **Step 1: Set up a local venv with pefile (not committed, not in CI)**

```bash
python3 -m venv /tmp/cwg2-re-venv
/tmp/cwg2-re-venv/bin/pip install pefile
```

(The script is a one-shot analysis tool; CI never runs it. Its docstring documents this invocation.)

- [ ] **Step 2: Write `re/scripts/dump_resources.py`**

The script walks the PE resource directory of `gamefiles/WIN95/Cwg2.exe` and writes one readable text file per resource into an output dir (default `re/export-resources/`, gitignored):

- `RT_DIALOG` (type 5): parse **DLGTEMPLATE** (this is a 1997 MSVC binary — classic templates, not DLGTEMPLATEEX; verify: first DWORD is `style`, not `0xFFFF0001` signature; if any template is EX, parse that variant too). Per template emit: resource id, style, x/y/cx/cy (dialog units), menu ref, class ref, title, font (if DS_SETFONT: point size + face name), then each DLGITEMTEMPLATE: style, x/y/cx/cy, control id, class (ordinals: 0x0080 Button, 0x0081 Edit, 0x0082 Static, 0x0083 ListBox, 0x0084 ScrollBar, 0x0085 ComboBox; else class string), title/text. **Alignment rule:** items are DWORD-aligned; the sz_Or_Ord arrays after the header are WORD sequences (0x0000 = none, 0xFFFF = ordinal follows).
- `RT_MENU` (type 4): parse MENUHEADER + normal MENUITEMTEMPLATE tree (flags word: MF_POPUP 0x10, MF_END 0x80, MF_GRAYED 0x01…; popup items have no id word). Emit the tree with ids and labels.
- `RT_STRING` (type 6): 16-string bundles, Pascal-style UTF-16 lengths; emit `id<TAB>string`.
- `RT_ACCELERATOR` (type 9): ACCEL entries (flags, key, cmd id).
- `RT_GROUP_CURSOR`/`RT_CURSOR`, `RT_GROUP_ICON`/`RT_ICON`, `RT_BITMAP`, `RT_VERSION`: just inventory (id, size) — no pixel extraction needed.

Structure: `main(exe_path, out_dir)`; use `pefile.PE(...)`, walk `DIRECTORY_ENTRY_RESOURCE`; one `parse_dialog(data) -> str`, `parse_menu(data) -> str`, `parse_strings(data, bundle_id) -> str` each pure-bytes-in/text-out so they're testable by eye on hexdumps. Loud failure per resource (print id + exception) without aborting the whole dump.

- [ ] **Step 3: Run the dump**

```bash
echo "re/export-resources/" >> .gitignore
/tmp/cwg2-re-venv/bin/python re/scripts/dump_resources.py gamefiles/WIN95/Cwg2.exe re/export-resources
ls re/export-resources | head -50
```

Expected: one `.txt` per dialog/menu/string-table/accelerator resource. Dialog templates should include ids matching `re/notes/ui.md`'s registration table (0x67, 0x76, 0x7c, 0x7e, 0x7f, 0x82, 0x83, 0x8d, 0x94, 0x95, 0x96, 0x9b, 0x9c, 0x9e, 0xa1, 0xb8, 0xbe, 0xc3, 0xc4).

- [ ] **Step 4: Write `re/notes/resources.md`**

Evidence-cited findings note (this is committed; control ids/positions/labels are constants and paraphrase — fine; no art):

- Table: **template id → screen name (now pinned) → controls** (id, class, x/y/cx/cy in dialog units, label text). Reconcile against `ui.md`'s guess table; note every guess confirmed/corrected.
- The main menu-bar resource: full item tree with command ids — cross-reference ids against `state_ProcessMenuCommand`'s `switch(0x9c41..0x9cf2)` range (state.md) and the editor-toggle pair 0x66/0x67.
- Dialog font(s) (face + point size per template) — this feeds the dialog-unit conversion (Task 12): record for each template the DS_SETFONT font; the Win32 rule is `pixelsX = MulDiv(du, baseX, 4)`, `pixelsY = MulDiv(du, baseY, 8)` where baseX/baseY come from the font's average char width/height. Compute and record baseX/baseY per template (measure from the oracle screenshots if ambiguous: a control with known du width vs its on-screen pixel width at 640×480).
- String table + accelerator findings relevant to the shell (menu accelerators, UI strings).
- Update `re/notes/ui.md`: replace the "screen guess" column values with pinned names where the dump settles them (add a line citing resources.md).

- [ ] **Step 5: Commit**

```bash
git add .gitignore re/scripts/dump_resources.py re/notes/resources.md re/notes/ui.md
git commit -m "re: PE resource dump — dialog templates, menus, strings; template→screen table pinned"
```

---

### Task 3: LintAnnotations upgrades — quote-verbatim + stale-name checks

**Files:**
- Modify: `re/scripts/LintAnnotations.py`
- Modify: `re/scripts/test_lint_annotations.py`
- Modify: `re/annotations/comments.d/*.tsv` (whatever the stale-name check flags — expected ~4 rows per the Stage 3 PR body)

Read `re/scripts/LintAnnotations.py` and `test_lint_annotations.py` first — follow their existing structure (a `lint(ann_dir)` returning problems list; tests build tiny fixture dirs under `tmp_path`).

- [ ] **Step 1: Write failing tests for both checks**

Add to `re/scripts/test_lint_annotations.py` (adapt fixture-building helpers to match the file's existing ones — reuse them if present):

```python
def test_quote_verbatim_check_flags_unmatched_quote(tmp_path):
    # evidence quotes "Foo Bar" but strings.txt only has "Foo Baz"
    ann = make_ann_dir(tmp_path)  # existing helper (or build minimal dirs inline)
    write_fragment(ann, "functions.d/x.tsv",
        "address\tname\tsubsystem\tconfidence\tevidence\n"
        '00401000\tui_Thing\tui\tconfirmed\tstring "Foo Bar" at 00401000\n')
    strings = tmp_path / "strings.txt"
    strings.write_text('00500000 1 "Foo Baz" 00401000\n')
    problems = lint(str(ann), strings_txt=str(strings))
    assert any("Foo Bar" in p and "strings.txt" in p for p in problems)

def test_quote_verbatim_check_passes_matching_quote(tmp_path):
    ann = make_ann_dir(tmp_path)
    write_fragment(ann, "functions.d/x.tsv",
        "address\tname\tsubsystem\tconfidence\tevidence\n"
        '00401000\tui_Thing\tui\tconfirmed\tstring "Foo Baz" at 00401000\n')
    strings = tmp_path / "strings.txt"
    strings.write_text('00500000 1 "Foo Baz" 00401000\n')
    problems = lint(str(ann), strings_txt=str(strings))
    assert not [p for p in problems if "Foo Baz" in p]

def test_quote_check_skipped_without_strings_file(tmp_path):
    # CI has no re/export; lint must not require it
    ann = make_ann_dir(tmp_path)
    write_fragment(ann, "functions.d/x.tsv",
        "address\tname\tsubsystem\tconfidence\tevidence\n"
        '00401000\tui_Thing\tui\tconfirmed\tstring "anything" here\n')
    problems = lint(str(ann), strings_txt=None)
    assert not [p for p in problems if "strings.txt" in p]

def test_stale_name_check_flags_named_addr_referenced_as_fun(tmp_path):
    # comments refer to FUN_00401000 but functions.d names that address
    ann = make_ann_dir(tmp_path)
    write_fragment(ann, "functions.d/x.tsv",
        "address\tname\tsubsystem\tconfidence\tevidence\n"
        '00401000\tui_Thing\tui\tconfirmed\tevidence here\n')
    write_fragment(ann, "comments.d/x.tsv",
        "address\tkind\tcomment\n"
        "00402000\tplate\tcalls FUN_00401000 for things\n")
    problems = lint(str(ann))
    assert any("FUN_00401000" in p and "ui_Thing" in p for p in problems)

def test_stale_name_check_allows_unnamed_fun_refs(tmp_path):
    ann = make_ann_dir(tmp_path)
    write_fragment(ann, "functions.d/x.tsv",
        "address\tname\tsubsystem\tconfidence\tevidence\n"
        "00401000\t\tui\ttentative\t\n")
    write_fragment(ann, "comments.d/x.tsv",
        "address\tkind\tcomment\n"
        "00402000\tplate\tcalls FUN_00401000 for things\n")
    problems = lint(str(ann))
    assert not [p for p in problems if "FUN_00401000" in p]
```

Mirror the same two stale-name cases for `DAT_`/globals.d (`DAT_00500000` referenced in a comment while `globals.d` names that address).

- [ ] **Step 2: Run tests, verify the new ones fail**

```bash
python3 -m unittest discover -s re/scripts -p 'test_*.py' -v
```

Expected: existing tests pass, new tests FAIL (lint lacks the checks / the `strings_txt` parameter).

- [ ] **Step 3: Implement the two checks**

In `LintAnnotations.py`:

- `lint(ann_dir, strings_txt=None)`. In `main()`, default `strings_txt` to `<ann_dir>/../export/strings.txt` **if that file exists**, else `None` (CI has no export; the check must degrade silently — that's the schema's existing caveat, now enforced only when checkable).
- **Quote-verbatim:** for every `evidence` field in `functions.d`/`globals.d` rows, extract double-quoted substrings (`re.findall(r'"([^"]*)"', evidence)`); each must occur as a substring of the strings.txt text (`grep -F` semantics: plain `in` against the file content, matching the DB rule that quotes use strings.txt's escaped form). Report fragment, address, and the failing quote.
- **Stale-name:** build `named = {addr for functions.d rows with non-empty name} | {addr for globals.d rows with non-empty name}` and a name lookup. Scan all three fragment dirs' `evidence`/`comment` fields for `\b(FUN|DAT|LAB)_([0-9a-f]{8})\b`; if the address is in `named`, report `"<file>: <addr>: stale ref FUN_xxxxxxxx — that address is named ui_Thing"`. (`LAB_` refs whose address is never in functions.d/globals.d stay legal — ui.md's tables depend on that.)

- [ ] **Step 4: Run tests, verify all pass**

```bash
python3 -m unittest discover -s re/scripts -p 'test_*.py'
```

Expected: all pass (26 existing + new).

- [ ] **Step 5: Run the upgraded lint on the real DB; fix what it flags**

```bash
python3 re/scripts/LintAnnotations.py re/annotations
```

Expected: the ~4 stale `FUN_`/`DAT_` comment refs from the Stage 3 PR body are reported (plus anything else). Fix each flagged comment row in `re/annotations/comments.d/*.tsv` by replacing the stale `FUN_xxxxxxxx`/`DAT_xxxxxxxx` with the current name (look it up in the reporting message). Re-run until clean. **Do not touch `re/functions.txt`.** (The fixed plates reach Ghidra in Task 5's apply cycle.)

**Quote-marker convention (decided mid-execution, 2026-07-07):** a dry run showed the real DB uses double quotes for both verbatim string-constant citations AND non-verbatim references (prose fragments, `<...>`-placeholder reconstructions, IFF FourCCs like `CMAP`/`BODY` that never appear in strings.txt) — 12 rows total. The convention is now: **double quotes are reserved for verbatim strings.txt citations (lint-enforced); backticks mark non-verbatim references.** Convert those 12 flagged quotes to backticks (content unchanged, marker only), and document the convention in `re/annotations/README.md`'s evidence rules. No allowlists; the check stays strict.

- [ ] **Step 6: Run all gates, commit**

```bash
python3 re/scripts/LintAnnotations.py re/annotations
python3 re/scripts/CheckCoverage.py re/functions.txt re/annotations --strict
python3 -m unittest discover -s re/scripts -p 'test_*.py'
git add re/scripts/LintAnnotations.py re/scripts/test_lint_annotations.py re/annotations/comments.d/
git commit -m "re: lint gains quote-verbatim + stale-name checks; fix stale plate refs they caught"
```

---

### Task 4: Author `re/types.h` + the type-application script

Struct recovery from the Stage 3 sketches. **Authoring only** — application to the Ghidra project happens in Task 5's cycle.

**Files:**
- Create: `re/types.h`
- Create: `re/scripts/ApplyTypes.py`

- [ ] **Step 1: Collect the struct sketches**

Read the layout evidence in `re/notes/combat.md` (three unit-record layouts: `g_UnitBattleData` stride 0xc8 with its offset table; loader roster `g_UnitDataTable` stride 0xf8; campaign `g_UnitDbTable` stride 0x66; in-combat stat tables stride 0x68; weapon table 0xdc) and `re/notes/loader.md` (per-table row layouts the loader lane pinned — tile-info 0x70 rows, map hex 0x2a-dword records, etc.), plus `re/notes/ai.md`'s 0x24-byte AI order record. Also `re/notes/render.md`'s 0x24/0x28 sprite-cell records.

- [ ] **Step 2: Write `re/types.h`**

One C header, compilable stand-alone (`typedef`s only, no includes beyond `<stdint.h>`), one struct per recovered layout. Rules:

- Struct names: `Cwg2<Thing>` (e.g. `Cwg2UnitBattleRec`, `Cwg2UnitRosterRec`, `Cwg2UnitDbRec`, `Cwg2AiOrderRec`, `Cwg2SpriteCell`, `Cwg2TileCell`, `Cwg2TileInfoRow`, `Cwg2MapHexRec`).
- Every known field at its exact offset with the lane note's name; unknown gaps as `uint8_t unk_<off>[N];`. A `_Static_assert(sizeof(...) == 0xNN, "...")`-style size comment (Ghidra ignores it; keep as comment `/* sizeof == 0xc8 */`).
- Each struct has a header comment citing its evidence (note file + the address of the offset table/assert that pinned it). **The three unit layouts stay three structs** — combat.md's do-not-merge hazard, restated in the file comment.

- [ ] **Step 3: Write `re/scripts/ApplyTypes.py`**

PyGhidra script (same harness conventions as `ApplyAnnotations.py` — read that file first and mirror its program-open/save pattern). It parses `re/types.h` with a small regex-based reader (fields: `type name; // @0xOFF` — pick a strict comment convention and use it in types.h: every field line ends with `/* @0xOFF */`), builds each struct via `ghidra.program.model.data.StructureDataType` (explicit `insertAtOffset`), registers them in a "cwg2" category of the program DTM, and applies each to its known global: `g_UnitBattleData` 005e067c (array-of-struct pointer target), `g_UnitDataTable` 007d0fc0, `g_UnitDbTable` 005f3e1c, `g_AiOrderQueue` 005b0880, `g_TileInfoTable` 007d05c4, `g_MapHexGrid` 00636340 — apply as pointer-to-struct or struct[] as each global's row in `globals.d` documents. Idempotent: delete + recreate the category on re-run.

- [ ] **Step 4: Sanity-check types.h parses**

```bash
cc -fsyntax-only -include stdint.h re/types.h && echo OK
python3 - <<'EOF'
import re
src = open('re/types.h').read()
fields = re.findall(r'/\* @0x([0-9a-f]+) \*/', src)
print(len(fields), "annotated fields")
assert fields, "field offset comments missing"
EOF
```

Expected: `OK` and a nonzero field count.

- [ ] **Step 5: Commit**

```bash
git add re/types.h re/scripts/ApplyTypes.py
git commit -m "re: types.h struct recovery from Stage 3 sketches + PyGhidra apply script"
```

---

### Task 5: The Ghidra cycle — force-promotion, types, apply, re-export, promoted inventory

One batched re-export cycle closing the Stage 3 LAB_ gap. **Everything under `re/export*/` and `re/CWG2/` stays gitignored; `re/functions.txt` must be byte-identical before/after.**

**Files:**
- Create: `re/scripts/PromoteLabProcs.py`
- Create: `re/functions-promoted.txt`
- Modify: `.github/workflows/ci.yml`
- Modify: `re/README.md` (document the promotion step in the regeneration story)
- Modify: `re/annotations/README.md` (document the second inventory)

- [ ] **Step 1: Write `re/scripts/PromoteLabProcs.py`**

PyGhidra script (mirror `ApplyAnnotations.py` harness conventions). Input: a list of addresses — **the union of the two LAB_ tables in `re/notes/ui.md`** (dialog procs: 0045b3c0, 0045b820, 004b4c70, 0047bbe0, 0044d8d0, 0044d810, 004cb410, 004d01a0, 0041cca0, 004d3150, 004b5900, 004a06c0, 0046b2d0, 00445cd0, 0046fa50, 004d9a40, 0040c680, 004b5770, 0041a4c0; class wndprocs: 004cfb20, 00478500, 0044df70, 0042c5a0, 004bac90, 0048a080, 004c3c10, 004cabf0, 0042c660, 004d4580, 0047c2b0, 004b1910, 00431240; plus av.md's SmackerWinClass 00404510). Keep the list in the script as a table with a comment per address naming its source table row. For each: if already a function, skip with a log line; else `createFunction(addr)` (`ghidra.program.model.listing.FunctionManager` via the flat API `createFunction(addr, None)`); log created/failed. After the pass, print a summary count and **write the promoted inventory** to stdout-adjacent file argument: lines `"<addr8> <current-ghidra-name> <size>"` matching `re/functions.txt`'s format.

- [ ] **Step 2: Run the full cycle**

```bash
re/scripts/ghidra_run.sh "$PWD/re/scripts/PromoteLabProcs.py" "$PWD/re/functions-promoted.txt"
re/scripts/ghidra_run.sh "$PWD/re/scripts/ApplyAnnotations.py" "$PWD/re/annotations"
re/scripts/ghidra_run.sh "$PWD/re/scripts/ApplyTypes.py" "$PWD/re/types.h"
re/scripts/ghidra_run.sh "$PWD/re/scripts/ExportDecomp.py" "$PWD/re/export"
```

(Order amended per Task 4: **ApplyTypes runs AFTER ApplyAnnotations** — it depends on the global labels being present in the program.)

Expected: promotion summary ≈ 33 created (some may already exist or fail — log and count; investigate any failure: a LAB_ that won't promote gets a note, not a silent skip). ApplyAnnotations must succeed with the Task 3-fixed plates.

- [ ] **Step 3: Verify the invariants**

```bash
git diff --stat re/functions.txt            # MUST be empty
wc -l re/functions-promoted.txt             # ≈ 33
ls re/export/decomp | grep -ci "DlgProc\|LAB_" || true   # promoted bodies now exported
grep -c "" re/functions.txt                 # still 2403
```

`re/functions.txt` unchanged is a hard gate. `re/functions-promoted.txt` is the **explicit new baseline** for the promoted set (spec: "no silent changes").

- [ ] **Step 4: Wire the promoted inventory into CI**

In `.github/workflows/ci.yml`, after the existing CheckCoverage line, add:

```yaml
      - name: Annotation coverage (promoted functions)
        run: python3 re/scripts/CheckCoverage.py re/functions-promoted.txt re/annotations --strict
```

(CheckCoverage already takes any inventory file; rows for promoted addresses satisfy it once Task 6 lands. **Ordering note:** commit this CI change in the same commit as Task 6's rows, or CI fails in between — see Step 6.)

- [ ] **Step 5: Document**

- `re/README.md`: add a "Promoted functions" subsection to the regeneration story: after auto-analysis, run `PromoteLabProcs.py` (then types, then annotations, then export); `re/functions.txt` stays the pristine auto-analysis inventory; `re/functions-promoted.txt` is the promoted inventory with its own strict-coverage gate.
- `re/annotations/README.md`: document `functions.d/ui-dlgprocs.tsv` (Task 6) and the second inventory under the Commands section (add the second CheckCoverage invocation).

- [ ] **Step 6: Commit (hold the CI edit for Task 6's commit if running gates between tasks)**

```bash
python3 re/scripts/LintAnnotations.py re/annotations
python3 re/scripts/CheckCoverage.py re/functions.txt re/annotations --strict
git add re/scripts/PromoteLabProcs.py re/functions-promoted.txt re/README.md re/annotations/README.md
git commit -m "re: force-promote LAB_ dialog/window procs; promoted inventory + regeneration docs"
```

(The `ci.yml` hunk is staged in Task 6's commit so the promoted-coverage gate turns on only when rows exist.)

---

### Task 6: Annotate the promoted procs; per-screen behavior notes

**Files:**
- Create: `re/annotations/functions.d/ui-dlgprocs.tsv`
- Modify: `re/notes/ui.md` (promoted-proc names replace LAB_ refs; behavior findings)
- Modify: `.github/workflows/ci.yml` (the Task 5 Step 4 hunk lands here)

- [ ] **Step 1: Read the promoted decompilations**

For every address in `re/functions-promoted.txt`, read `re/export/decomp/<addr>_*.c`. For the Stage 4 screens, extract (into notes — **paraphrase only**): which controls each dialog proc reads/writes on which messages, what OK/Cancel do, which globals gate behavior, where each proc transitions phase (`state_ChangePhase` calls / `g_CurrentPhase` writes).

- [ ] **Step 2: Write the annotation rows**

`re/annotations/functions.d/ui-dlgprocs.tsv`, header `address	name	subsystem	confidence	evidence`. One row per promoted address:

- Dialog procs: `ui_<Screen>DlgProc` — the suffix reserved by ui.md (e.g. `ui_ScenSelectDlgProc` for 0046fa50 if the dump + decomp confirm template 0x9b = scenario dialog). Evidence: template id from resources.md + a control-id or string match in the decomp.
- Class wndprocs: `ui_<Panel>WndProc` names where evidence supports (e.g. `main_FrameWndProc` for 004cfb20 — keep the `main` tag for the frame; `video_SmackerWndProc` for 00404510 tagged `video`), else tag-only rows with the right subsystem.
- Confidence per the DB rules; every name has evidence.

- [ ] **Step 3: Update ui.md**

Replace the two LAB_ tables' "cannot be annotated" caveats: procs are now functions with rows; keep the tables but add the assigned names. Add a short "Dialog proc behavior (Stage 4 read)" section per in-scope screen summarizing Step 1 findings with addresses.

- [ ] **Step 4: Run all gates**

```bash
python3 re/scripts/LintAnnotations.py re/annotations
python3 re/scripts/CheckCoverage.py re/functions.txt re/annotations --strict
python3 re/scripts/CheckCoverage.py re/functions-promoted.txt re/annotations --strict
python3 -m unittest discover -s re/scripts -p 'test_*.py'
```

All green — the promoted gate goes green exactly now.

- [ ] **Step 5: Re-apply + re-export so names appear in the project**

```bash
re/scripts/ghidra_run.sh "$PWD/re/scripts/ApplyAnnotations.py" "$PWD/re/annotations"
re/scripts/ghidra_run.sh "$PWD/re/scripts/ExportDecomp.py" "$PWD/re/export"
git diff --stat re/functions.txt   # still empty
```

- [ ] **Step 6: Commit (includes the CI gate)**

```bash
git add re/annotations/functions.d/ui-dlgprocs.tsv re/notes/ui.md .github/workflows/ci.yml
git commit -m "re: name promoted dialog/window procs with evidence; promoted-coverage CI gate on"
```

---

### Task 7: Aggregate gamedata loaders with in-library validation

The "Stage 4 needs it" carryover: one call that loads a whole scenario/campaign set with the MHX↔MPF cross-checks that currently live only in corpus tests.

**Files:**
- Create: `engine/src/gamedata/game_set.h`, `engine/src/gamedata/game_set.cpp`
- Test: `engine/tests/game_set_test.cpp`
- Modify: `engine/CMakeLists.txt` (add game_set.cpp to cwg2_gamedata; add test file)
- Modify: `engine/src/gamedata/gamedata_paths.h` (add pics/music/sound/video dirs)

- [ ] **Step 1: Extend GameDataPaths**

```cpp
    std::filesystem::path picsDir() const { return root / "PICS"; }
    std::filesystem::path musicDir() const { return root / "MUSIC"; }
    std::filesystem::path soundDir() const { return root / "SOUND"; }
    std::filesystem::path videoDir() const { return root / "VIDEO"; }
```

- [ ] **Step 2: Write the failing tests**

`engine/tests/game_set_test.cpp` — follow `corpus_gamedata_test.cpp`'s corpus-skip pattern (`CWG2_REPO_ROOT`, skip if `iso/CWG2DATA` absent):

```cpp
#include <catch2/catch_test_macros.hpp>
#include "gamedata/game_set.h"
// + the corpus-root helper used by the existing corpus tests (copy its pattern)

TEST_CASE("listScenarios enumerates every .NSC with its .SCF metadata") {
    auto root = corpusRootOrSkip();
    cwg2::GameDataPaths paths{root};
    auto list = cwg2::listScenarios(paths);
    REQUIRE(list.size() == 213);
    for (auto& e : list) {
        REQUIRE(!e.info.fullName.empty());
        REQUIRE(!e.manifestPath.empty());
    }
}

TEST_CASE("loadScenarioSet cross-validates MHX against MPF dimensions") {
    auto root = corpusRootOrSkip();
    cwg2::GameDataPaths paths{root};
    auto list = cwg2::listScenarios(paths);
    // Full-set load is the corpus test's job; here prove the seam on a few.
    for (size_t i = 0; i < 3; ++i) {
        auto set = cwg2::loadScenarioSet(paths, list[i].manifestPath);
        REQUIRE(set.map.info.xsize > 0);
        REQUIRE(set.map.hexes.size() ==
                static_cast<size_t>(set.map.info.xsize * set.map.info.ysize));
    }
}

TEST_CASE("loadScenarioSet fails loudly on a manifest naming a missing file") {
    auto root = corpusRootOrSkip();
    // synthesize: copy a real .NSC to tmp, point one entry at a nonexistent file
    // (build the tmp dir with std::filesystem; reuse a real scenario's siblings)
    // REQUIRE_THROWS_WITH(..., ContainsSubstring("missing")) naming the file.
}

TEST_CASE("listCampaigns enumerates all .CMP files with battle tables") {
    auto root = corpusRootOrSkip();
    cwg2::GameDataPaths paths{root};
    auto list = cwg2::listCampaigns(paths);
    REQUIRE(list.size() == 17);
    for (auto& c : list) REQUIRE(!c.info.fullName.empty());
}
```

Exact loader-type internals: `game_set.h` declares

```cpp
namespace cwg2 {

struct ScenarioListEntry {
    std::filesystem::path manifestPath;  // the .NSC
    ScenarioInfo info;                   // parsed from the sibling .SCF
};

// MapData: whatever the existing map.h exposes for .MPF+.MHX — reuse those
// types; see engine/src/gamedata/map.h before writing this.
struct ScenarioSet {
    ScenarioManifest manifest;
    ScenarioInfo info;
    MapData map;          // adjust to map.h's real aggregate
    // roster/org handles arrive in Stage 5; YAGNI now
};

struct CampaignListEntry {
    std::filesystem::path cmpPath;
    CampaignInfo info;
    BattleTable battles;
};

std::vector<ScenarioListEntry> listScenarios(const GameDataPaths&);
ScenarioSet loadScenarioSet(const GameDataPaths&, const std::filesystem::path& manifestPath);
std::vector<CampaignListEntry> listCampaigns(const GameDataPaths&);

}  // namespace cwg2
```

**Adjust `ScenarioSet`/`MapData` member names to `engine/src/gamedata/map.h`'s actual types** (read it first — the test's `set.map.hexes.size()` line must use the real accessor). The MHX↔MPF validation moves from the corpus test into `loadScenarioSet`: hex count must equal `xsize*ysize`, else throw naming both files and both numbers. Then update the corpus test to call `loadScenarioSet` for every scenario (it keeps its exhaustive role, now through the library seam — dedup, don't duplicate).

- [ ] **Step 3: Run tests, verify failure**

```bash
cmake -B engine/build -S engine && cmake --build engine/build -j 2>&1 | tail -5
```

Expected: compile FAILURE (game_set.h missing).

- [ ] **Step 4: Implement game_set.cpp**

`listScenarios`: iterate `paths.scenarioDir()` for `.NSC` (case-insensitive — the corpus mixes cases; check how existing corpus tests match extensions and reuse), `loadScenarioManifest`, then `loadScenarioInfo` on the manifest's `scenario` sibling (same dir). Sort by `info.fullName` (the list the UI shows). `loadScenarioSet`: manifest → scf + mpf + mhx loads via existing loaders, cross-checks, return. `listCampaigns`: iterate `campaignDir()` `.CMP`, `loadCampaignInfo` + `loadBattleTable` from `info.database` sibling; sort by fullName.

- [ ] **Step 5: Run tests + full suite**

```bash
cmake --build engine/build -j && ctest --test-dir engine/build --output-on-failure
```

Expected: all pass (87 + new).

- [ ] **Step 6: Commit**

```bash
git add engine/src/gamedata/game_set.* engine/src/gamedata/gamedata_paths.h engine/tests/game_set_test.cpp engine/tests/corpus_gamedata_test.cpp engine/CMakeLists.txt
git commit -m "feat: aggregate scenario/campaign loaders with in-library MHX↔MPF validation"
```

---

### Task 8: Misc carryover cleanups (Stage 1–2 review debt)

One batch, no behavior changes. Each bullet is small; do them in this order, running the full test suite after each file-level change (`cmake --build engine/build -j && ctest --test-dir engine/build --output-on-failure`).

**Files:**
- Create: `engine/src/assets/parse_util.h` (shared toInt + case-insensitive equals)
- Modify: `engine/src/assets/table.cpp`, `ini.cpp`, `spread.cpp` (if helpers duplicated there), `engine/src/gamedata/scenario.cpp`, `campaign.cpp`, `roster.cpp`
- Modify: `engine/src/assets/ini.h` (public member naming), `engine/src/assets/smk_video.cpp` (fps guard, SMK_ERROR portability), `engine/src/platform/sdl_raii.h` + new `engine/src/platform/sdl_audio_raii.h` if the namespace split warrants it
- Modify: `engine/CMakeLists.txt` (dup-library link warning)
- Modify: `engine/tests/*` (try/catch → Catch2 throw matchers)
- Modify: `tools/cwg2tool.cpp` (audio-clock video pacing)

- [ ] **Step 1: `parse_util.h` — dedup toInt + case-insensitive equals**

Grep first: `grep -rn "from_chars" engine/src | cut -d: -f1 | sort -u` and `grep -rn "keyEquals\|headerEquals\|tolower" engine/src/assets`. Write one header:

```cpp
#pragma once
#include <charconv>
#include <stdexcept>
#include <string>
#include <string_view>

namespace cwg2 {

// Whole-string base-10 integer; throws with `context` on any junk —
// replaces the per-file from_chars copies (table/scenario/campaign/spread/roster).
int parseInt(std::string_view s, const std::string& context);

// ASCII case-insensitive equality — replaces ini keyEquals / spread headerEquals.
bool equalsIgnoreCase(std::string_view a, std::string_view b);

}  // namespace cwg2
```

Implement in a new `parse_util.cpp` (added to `cwg2_assets`), port each duplicate call site, delete the local copies. Error text must keep each caller's current file/line context (check the existing messages — tests may assert on them).

- [ ] **Step 2: Test style — try/catch → Catch2 matchers**

`grep -rn "catch (" engine/tests` — rewrite each hand-rolled try/catch assertion as `REQUIRE_THROWS_WITH(expr, ContainsSubstring("..."))` (`#include <catch2/matchers/catch_matchers_string.hpp>`, `using Catch::Matchers::ContainsSubstring`).

- [ ] **Step 3: IniDoc member naming**

`ini.h` exposes `name_`, `sectionName_`, `entries_`, `children_` as public with private-style underscores. Rename to `name`, `sectionName`, `entries`, `children` (public aggregate style, matching `IndexedImage`); update all users (`grep -rn "sectionName_\|entries_\|children_" engine tools`).

- [ ] **Step 4: SmkVideo fps guard + SMK_ERROR portability**

In `smk_video.cpp`: guard `fps()` against a zero/negative frame interval from the file (throw at open: "invalid frame rate"); replace any `char`-typed comparison against `SMK_ERROR` with the libsmacker return type (`s8`/`int` per smacker.h — signedness of plain char differs on arm64).

- [ ] **Step 5: cwg2::sdl namespace split + dup-library warning + video pacing**

- If `audio_output.h` sits in `cwg2` while window/renderer RAII sits in `cwg2::sdl`, move `AudioOutput` into `cwg2::sdl` (or add the alias the Stage 2 review asked for — check the review phrasing in the carryover memory; the goal is one consistent platform namespace).
- Fix the duplicate-library ld warning: `grep -n "target_link_libraries" engine/CMakeLists.txt` — cwg2_tests links `cwg2_platform` both directly and via `cwg2_assets`'s PUBLIC; drop the direct duplicates.
- `tools/cwg2tool.cpp` SMK playback: pace frames off the audio clock when an audio track exists (queuedBytes drain rate), falling back to `fps()` wall-clock otherwise. (This pattern gets reused by Task 17's SmkPlayer — write it as a small reusable helper in cwg2tool for now; Task 17 lifts it.)

- [ ] **Step 6: Full suite + commit**

```bash
cmake --build engine/build -j && ctest --test-dir engine/build --output-on-failure
git add -A engine tools
git commit -m "chore: Stage 1–2 review carryovers — parse_util dedup, test matchers, IniDoc naming, SMK guards, link/namespace cleanups"
```

---

### Task 9: Blit primitives + PaletteManager

**Files:**
- Create: `engine/src/render/blit.h`, `engine/src/render/blit.cpp`
- Create: `engine/src/render/palette.h`, `engine/src/render/palette.cpp`
- Test: `engine/tests/blit_test.cpp`, `engine/tests/palette_test.cpp`
- Modify: `engine/CMakeLists.txt` (new `cwg2_render` lib: blit.cpp palette.cpp, links PUBLIC cwg2_platform cwg2_assets; add tests)

- [ ] **Step 1: Pin the cycle semantics from the decomp**

Read `re/export/decomp/004837b0_render_CyclePalette.c` (filename carries the applied name after Task 5's export; find with `ls re/export/decomp | grep 004837b0`). Record in a comment in `palette.h`: rotation direction over entries 0x48–0x4b and step trigger. If `re/export` is unavailable, implement forward rotation (0x48←0x49←0x4a←0x4b←0x48) and leave a `// TODO(oracle): verify direction` — the fidelity pass (Task 23) checks it visually.

- [ ] **Step 2: Write failing tests**

`engine/tests/palette_test.cpp`:

```cpp
#include <catch2/catch_test_macros.hpp>
#include "render/palette.h"
using namespace cwg2;

static std::array<Color, 256> ramp() {
    std::array<Color, 256> p{};
    for (int i = 0; i < 256; ++i) p[i] = {uint8_t(i), uint8_t(255 - i), 0};
    return p;
}

TEST_CASE("setMaster + applyTo installs all 256 entries") {
    PaletteManager pm;
    pm.setMaster(ramp());
    IndexedFramebuffer fb;
    pm.applyTo(fb);
    REQUIRE(fb.palette(0).r == 0);
    REQUIRE(fb.palette(255).r == 255);
    REQUIRE(fb.palette(10).g == 245);
}

TEST_CASE("setRange patches only [start, start+count)") {
    PaletteManager pm;
    pm.setMaster(ramp());
    std::array<Color, 256> other{};
    for (auto& c : other) c = {9, 9, 9};
    pm.setRange(other, 100, 8);
    REQUIRE(pm.color(99).r == 99);
    REQUIRE(pm.color(100).r == 9);
    REQUIRE(pm.color(107).r == 9);
    REQUIRE(pm.color(108).r == 108);
}

TEST_CASE("cycleStep permutes exactly entries 0x48..0x4b and is a 4-cycle") {
    PaletteManager pm;
    pm.setMaster(ramp());
    auto before = std::array{pm.color(0x48), pm.color(0x49), pm.color(0x4a), pm.color(0x4b)};
    pm.cycleStep();
    REQUIRE(pm.color(0x47).r == 0x47);   // untouched below
    REQUIRE(pm.color(0x4c).r == 0x4c);   // untouched above
    // one step moved everything
    REQUIRE(pm.color(0x48).r != before[0].r);
    pm.cycleStep(); pm.cycleStep(); pm.cycleStep();
    REQUIRE(pm.color(0x48).r == before[0].r);   // period 4
    REQUIRE(pm.color(0x4b).r == before[3].r);
}

TEST_CASE("from6Bit expands VGA 0..63 by <<2") {
    REQUIRE(from6Bit(63, 0, 32).r == 252);
    REQUIRE(from6Bit(63, 0, 32).b == 128);
}
```

`engine/tests/blit_test.cpp`:

```cpp
#include <catch2/catch_test_macros.hpp>
#include "render/blit.h"
using namespace cwg2;

static IndexedImage patch3x2(uint8_t base) {
    IndexedImage img;
    img.width = 3; img.height = 2;
    img.pixels = {base, uint8_t(base+1), uint8_t(base+2),
                  uint8_t(base+3), uint8_t(base+4), uint8_t(base+5)};
    return img;
}

TEST_CASE("blitImage copies pixels at destination") {
    IndexedFramebuffer fb; fb.clear(0);
    blitImage(fb, patch3x2(10), 5, 7);
    REQUIRE(fb.pixel(5, 7) == 10);
    REQUIRE(fb.pixel(7, 8) == 15);
    REQUIRE(fb.pixel(4, 7) == 0);
}

TEST_CASE("blitImage clips at framebuffer edges without writing out of bounds") {
    IndexedFramebuffer fb; fb.clear(0);
    blitImage(fb, patch3x2(10), 638, 479);   // 1 col x 1 row visible... (3x2 at corner)
    REQUIRE(fb.pixel(638, 479) == 10);
    REQUIRE(fb.pixel(639, 479) == 11);
    blitImage(fb, patch3x2(20), -1, -1);     // negative clip
    REQUIRE(fb.pixel(0, 0) == 24);           // src(1,1) lands at dst(0,0)
}

TEST_CASE("colorKey0 skips index-0 source pixels") {
    IndexedFramebuffer fb; fb.clear(7);
    IndexedImage img = patch3x2(0);          // first pixel is 0
    blitImage(fb, img, 0, 0, /*colorKey0=*/true);
    REQUIRE(fb.pixel(0, 0) == 7);            // transparent
    REQUIRE(fb.pixel(1, 0) == 1);
}

TEST_CASE("fillRect and drawFrame draw and clip") {
    IndexedFramebuffer fb; fb.clear(0);
    fillRect(fb, 10, 10, 4, 3, 5);
    REQUIRE(fb.pixel(10, 10) == 5);
    REQUIRE(fb.pixel(13, 12) == 5);
    REQUIRE(fb.pixel(14, 10) == 0);
    drawFrame(fb, 20, 20, 5, 5, 6);          // 1px outline
    REQUIRE(fb.pixel(20, 20) == 6);
    REQUIRE(fb.pixel(22, 22) == 0);          // hollow
    fillRect(fb, 630, 470, 100, 100, 9);     // clips silently
    REQUIRE(fb.pixel(639, 479) == 9);
}
```

- [ ] **Step 3: Run to verify failure**

```bash
cmake -B engine/build -S engine 2>&1 | tail -2 && cmake --build engine/build -j 2>&1 | tail -3
```

Expected: FAIL — headers missing.

- [ ] **Step 4: Implement**

`blit.h`:

```cpp
#pragma once
#include "assets/indexed_image.h"
#include "platform/framebuffer.h"

namespace cwg2 {
// All primitives clip against the framebuffer bounds; negative x/y legal.
void blitImage(IndexedFramebuffer& fb, const IndexedImage& src, int dstX, int dstY,
               bool colorKey0 = false);
void blitImageRect(IndexedFramebuffer& fb, const IndexedImage& src, int srcX, int srcY,
                   int w, int h, int dstX, int dstY, bool colorKey0 = false);
void fillRect(IndexedFramebuffer& fb, int x, int y, int w, int h, uint8_t color);
void drawFrame(IndexedFramebuffer& fb, int x, int y, int w, int h, uint8_t color);
void hLine(IndexedFramebuffer& fb, int x, int y, int w, uint8_t color);
void vLine(IndexedFramebuffer& fb, int x, int y, int h, uint8_t color);
}  // namespace cwg2
```

`blitImage` = `blitImageRect(fb, src, 0, 0, src.width, src.height, dstX, dstY, key)`. `blitImageRect` computes the clipped intersection first, then one row-`memcpy` per line (or per-pixel when `colorKey0`). `drawFrame` = 2 hLine + 2 vLine.

`palette.h`:

```cpp
#pragma once
#include <array>
#include "platform/framebuffer.h"

namespace cwg2 {

inline Color from6Bit(uint8_t r, uint8_t g, uint8_t b) {
    return {uint8_t(r << 2), uint8_t(g << 2), uint8_t(b << 2)};
}

// Master palette state, mirroring the original's PALETTE.C behavior:
// render_SetPalette 00483610 (install once), render_SetPaletteRange 004838f0
// (patch a slice after a background swap), render_CyclePalette 004837b0
// (rotate entries 0x48..0x4b — direction per the decomp read, see cpp).
class PaletteManager {
public:
    void setMaster(const std::array<Color, 256>& pal);
    void setRange(const std::array<Color, 256>& pal, int start, int count);
    void cycleStep();
    void applyTo(IndexedFramebuffer& fb) const;
    Color color(int index) const;

    static constexpr int kCycleFirst = 0x48;
    static constexpr int kCycleLast = 0x4b;

private:
    std::array<Color, 256> master_{};
};

// Index of the palette entry nearest to `c` (Euclidean RGB). Used by
// Win95Style to resolve chrome colors against whatever palette is active.
uint8_t nearestIndex(const std::array<Color, 256>& pal, Color c);

}  // namespace cwg2
```

Add a `nearestIndex` test in palette_test.cpp: a palette with a pure gray at a known index; `REQUIRE(nearestIndex(pal, {191,192,193}) == thatIndex);`.

- [ ] **Step 5: CMake — new cwg2_render library**

```cmake
add_library(cwg2_render src/render/blit.cpp src/render/palette.cpp)
target_include_directories(cwg2_render PUBLIC src)
target_compile_options(cwg2_render PRIVATE -Wall -Wextra)
target_link_libraries(cwg2_render PUBLIC cwg2_platform cwg2_assets)
```

Add `tests/blit_test.cpp tests/palette_test.cpp` to `cwg2_tests` and `cwg2_render` to its link list.

- [ ] **Step 6: Run tests, expect green; commit**

```bash
cmake --build engine/build -j && ctest --test-dir engine/build --output-on-failure
git add engine/src/render engine/tests/blit_test.cpp engine/tests/palette_test.cpp engine/CMakeLists.txt
git commit -m "feat: blit primitives + PaletteManager (master/range/cycle, 6-bit expand)"
```

---

### Task 10: FontAtlas

**Files:**
- Create: `re/notes/fonts.md` (carving rules — RE read first)
- Create: `engine/src/ui/font_atlas.h`, `engine/src/ui/font_atlas.cpp`
- Test: `engine/tests/font_atlas_test.cpp`
- Modify: `engine/CMakeLists.txt` (new `cwg2_ui` lib starts here: font_atlas.cpp; links PUBLIC cwg2_render)

- [ ] **Step 1: RE read — how the original carves fonts**

Read `re/export/decomp/` for `render_LoadFonts` (0049fa20), `render_BuildFont` (004d55c0, proportional), `render_BuildFontFixed` (004d6480, fixed-cell). Extract (paraphrase into `re/notes/fonts.md`): which sheet regions each named font occupies, how glyph boundaries are detected (separator color? fixed cell size + per-glyph width scan?), the glyph range (256 entries per 0x80c descriptor = 2 ints + 256 pointers + widths?), baseline/height per font, which palette index is glyph ink vs background. List the font names/ids the shell screens use (cross-ref: which font ids the promoted dialog procs / panel draws pass — grep the decomp callers of the text-draw entry). Also record where `fonts.lbm`/`font5.lbm` live on disk (`find iso gamefiles -iname 'font*.lbm'`).

- [ ] **Step 2: Write failing tests**

`engine/tests/font_atlas_test.cpp` — corpus-gated (needs the real fonts.lbm; skip pattern as in corpus tests):

```cpp
#include <catch2/catch_test_macros.hpp>
#include "assets/lbm.h"
#include "ui/font_atlas.h"
using namespace cwg2;

TEST_CASE("carve produces 256 glyphs with sane metrics") {
    auto sheet = loadLbm(corpusFontsLbmOrSkip());   // helper per corpus pattern
    // Carve the shell's primary menu font — exact CarveSpec constants come
    // from re/notes/fonts.md (Step 1); cite the note in a comment.
    FontAtlas f = FontAtlas::carve(sheet, kMenuFontSpec);
    REQUIRE(f.height() > 4);
    REQUIRE(f.height() < 40);
    REQUIRE(f.glyphWidth('A') > 0);
    REQUIRE(f.glyphWidth(' ') > 0);
    REQUIRE(f.textWidth("AB") == f.glyphWidth('A') + f.glyphWidth('B') + f.spacing());
}

TEST_CASE("drawText writes ink pixels and respects color override") {
    auto sheet = loadLbm(corpusFontsLbmOrSkip());
    FontAtlas f = FontAtlas::carve(sheet, kMenuFontSpec);
    IndexedFramebuffer fb; fb.clear(0);
    f.drawText(fb, 10, 10, "A", 200);
    bool anyInk = false;
    for (int y = 10; y < 10 + f.height(); ++y)
        for (int x = 10; x < 10 + f.glyphWidth('A'); ++x)
            if (fb.pixel(x, y) == 200) anyInk = true;
    REQUIRE(anyInk);
}

TEST_CASE("textWidth of empty string is zero; unknown glyphs fall back") {
    auto sheet = loadLbm(corpusFontsLbmOrSkip());
    FontAtlas f = FontAtlas::carve(sheet, kMenuFontSpec);
    REQUIRE(f.textWidth("") == 0);
    REQUIRE(f.textWidth("\x01") >= 0);   // control char: fallback width, no crash
}
```

- [ ] **Step 3: Implement**

`font_atlas.h`:

```cpp
#pragma once
#include <array>
#include <string>
#include <string_view>
#include "assets/indexed_image.h"
#include "platform/framebuffer.h"

namespace cwg2 {

// One carved font: per-glyph source rects into a private pixel copy.
// Carving rules recovered from render_BuildFont 004d55c0 /
// render_BuildFontFixed 004d6480 — see re/notes/fonts.md.
class FontAtlas {
public:
    struct CarveSpec {
        // Fill from re/notes/fonts.md: sheet origin, row layout, cell size or
        // separator convention, glyph count, ink index, per-font id/name.
        int sheetX = 0, sheetY = 0;
        int cellW = 0, cellH = 0;      // fixed-cell fonts; 0 = proportional scan
        int count = 256;
        uint8_t inkIndex = 1;          // per fonts.md
        const char* name = "";
    };

    static FontAtlas carve(const IndexedImage& sheet, const CarveSpec& spec);

    int height() const;
    int spacing() const;               // inter-glyph advance gap, per fonts.md
    int glyphWidth(unsigned char ch) const;
    int textWidth(std::string_view s) const;
    // Draws with glyph ink remapped to `color`; background transparent.
    void drawText(IndexedFramebuffer& fb, int x, int y, std::string_view s,
                  uint8_t color) const;

private:
    struct Glyph { int x = 0, y = 0, w = 0; };
    std::array<Glyph, 256> glyphs_{};
    IndexedImage pixels_;              // private copy of the carved region
    int height_ = 0;
    int spacing_ = 1;
};

// The named specs the shell uses (constants per re/notes/fonts.md).
extern const FontAtlas::CarveSpec kMenuFontSpec;
extern const FontAtlas::CarveSpec kSmallFontSpec;

}  // namespace cwg2
```

Define the two `CarveSpec` constants in `font_atlas.cpp` with the values from fonts.md, each with a citing comment. If Step 1 shows the original uses per-glyph width scanning (proportional), implement the same scan; the spec struct's exact fields may shift to match reality — **fonts.md is authoritative, adjust the struct to it**, keeping the public draw/measure API above.

- [ ] **Step 4: CMake**

```cmake
add_library(cwg2_ui src/ui/font_atlas.cpp)
target_include_directories(cwg2_ui PUBLIC src)
target_compile_options(cwg2_ui PRIVATE -Wall -Wextra)
target_link_libraries(cwg2_ui PUBLIC cwg2_render)
```

Add the test file; link `cwg2_ui` into `cwg2_tests`.

- [ ] **Step 5: Run tests (with corpus present), commit**

```bash
cmake --build engine/build -j && ctest --test-dir engine/build --output-on-failure
git add re/notes/fonts.md engine/src/ui/font_atlas.* engine/tests/font_atlas_test.cpp engine/CMakeLists.txt
git commit -m "feat: FontAtlas carved from fonts.lbm per recovered carving rules"
```

---

### Task 11: Dialog units, Widget core, WidgetGroup

**Files:**
- Create: `engine/src/ui/dialog_units.h`, `engine/src/ui/dialog_units.cpp`
- Create: `engine/src/ui/widget.h`, `engine/src/ui/widget.cpp`
- Create: `engine/src/ui/style.h` (interface only — implementations Task 12)
- Test: `engine/tests/dialog_units_test.cpp`, `engine/tests/widget_test.cpp`
- Modify: `engine/CMakeLists.txt`

- [ ] **Step 1: Write failing tests**

`engine/tests/dialog_units_test.cpp`:

```cpp
#include <catch2/catch_test_macros.hpp>
#include "ui/dialog_units.h"
using namespace cwg2;

TEST_CASE("dialog units convert via MulDiv semantics") {
    // Win32: px = MulDiv(du, base, 4) horizontally, MulDiv(du, base, 8) vertically.
    DialogUnits du{8, 16};             // baseX=8, baseY=16 (from resources.md per template)
    REQUIRE(du.toPixelsX(4) == 8);
    REQUIRE(du.toPixelsY(8) == 16);
    REQUIRE(du.toPixelsX(7) == 14);
    REQUIRE(du.toPixelsY(14) == 28);
    Rect r = du.toPixels(10, 20, 40, 14);
    REQUIRE(r.x == 20); REQUIRE(r.y == 40);
    REQUIRE(r.w == 80); REQUIRE(r.h == 28);
}

TEST_CASE("MulDiv rounds to nearest like Win32") {
    DialogUnits du{6, 13};             // MS Sans Serif 8 typical bases
    // MulDiv rounds half away from zero: (3*6+2)/4 = 5
    REQUIRE(du.toPixelsX(3) == 5);
    REQUIRE(du.toPixelsY(3) == 5);     // (3*13+4)/8 = 5 (round 4.875)
}
```

`engine/tests/widget_test.cpp` (uses a trivial RecorderWidget — no style needed for logic tests):

```cpp
#include <catch2/catch_test_macros.hpp>
#include "ui/widget.h"
using namespace cwg2;

namespace {
struct RecorderWidget : Widget {
    int downs = 0, ups = 0, keys = 0;
    bool wantFocus;
    explicit RecorderWidget(Rect r, bool focusable = true) : wantFocus(focusable) { bounds = r; }
    bool focusable() const override { return wantFocus && enabled && visible; }
    void render(IndexedFramebuffer&, const WidgetStyle&, const FontAtlas&) const override {}
    bool handleEvent(const UiEvent& e) override {
        if (e.type == UiEvent::MouseDown) { ++downs; return true; }
        if (e.type == UiEvent::MouseUp)   { ++ups; return true; }
        if (e.type == UiEvent::KeyDown)   { ++keys; return true; }
        return false;
    }
};
}  // namespace

TEST_CASE("mouse events route to the widget under the cursor") {
    WidgetGroup g;
    auto* a = g.add(std::make_unique<RecorderWidget>(Rect{0, 0, 10, 10}));
    auto* b = g.add(std::make_unique<RecorderWidget>(Rect{20, 0, 10, 10}));
    g.handleEvent(UiEvent::mouseDown(25, 5));
    REQUIRE(a->downs == 0);
    REQUIRE(b->downs == 1);
}

TEST_CASE("mouse capture: up goes to the widget that got the down") {
    WidgetGroup g;
    auto* a = g.add(std::make_unique<RecorderWidget>(Rect{0, 0, 10, 10}));
    g.handleEvent(UiEvent::mouseDown(5, 5));
    g.handleEvent(UiEvent::mouseUp(300, 300));   // released far away
    REQUIRE(a->ups == 1);
}

TEST_CASE("mouse down sets focus on focusable widgets") {
    WidgetGroup g;
    auto* a = g.add(std::make_unique<RecorderWidget>(Rect{0, 0, 10, 10}));
    auto* b = g.add(std::make_unique<RecorderWidget>(Rect{20, 0, 10, 10}));
    g.handleEvent(UiEvent::mouseDown(5, 5));
    REQUIRE(g.focused() == a);
    g.handleEvent(UiEvent::mouseDown(25, 5));
    REQUIRE(g.focused() == b);
}

TEST_CASE("Tab cycles focus, Shift-Tab reverses, disabled/invisible skipped") {
    WidgetGroup g;
    auto* a = g.add(std::make_unique<RecorderWidget>(Rect{0, 0, 10, 10}));
    auto* b = g.add(std::make_unique<RecorderWidget>(Rect{20, 0, 10, 10}));
    auto* c = g.add(std::make_unique<RecorderWidget>(Rect{40, 0, 10, 10}));
    b->enabled = false;
    g.handleEvent(UiEvent::key(UiKey::Tab));
    REQUIRE(g.focused() == a);
    g.handleEvent(UiEvent::key(UiKey::Tab));
    REQUIRE(g.focused() == c);               // b skipped
    g.handleEvent(UiEvent::key(UiKey::Tab));
    REQUIRE(g.focused() == a);               // wraps
    g.handleEvent(UiEvent::key(UiKey::Tab, /*shift=*/true));
    REQUIRE(g.focused() == c);
}

TEST_CASE("key events go to the focused widget only") {
    WidgetGroup g;
    auto* a = g.add(std::make_unique<RecorderWidget>(Rect{0, 0, 10, 10}));
    auto* b = g.add(std::make_unique<RecorderWidget>(Rect{20, 0, 10, 10}));
    g.handleEvent(UiEvent::mouseDown(25, 5));    // focus b
    g.handleEvent(UiEvent::key(UiKey::Left));
    REQUIRE(a->keys == 0);
    REQUIRE(b->keys == 1);
}

TEST_CASE("find by id") {
    WidgetGroup g;
    auto w = std::make_unique<RecorderWidget>(Rect{0, 0, 1, 1});
    w->id = 42;
    g.add(std::move(w));
    REQUIRE(g.find(42) != nullptr);
    REQUIRE(g.find(99) == nullptr);
}
```

- [ ] **Step 2: Run, verify compile failure**

- [ ] **Step 3: Implement**

`widget.h`:

```cpp
#pragma once
#include <memory>
#include <vector>
#include "platform/framebuffer.h"

namespace cwg2 {

class WidgetStyle;
class FontAtlas;

struct Rect {
    int x = 0, y = 0, w = 0, h = 0;
    bool contains(int px, int py) const {
        return px >= x && px < x + w && py >= y && py < y + h;
    }
};

// Keyboard keys the shell cares about — decoupled from SDL keycodes; the app
// loop translates. Extend only when a widget needs a key.
enum class UiKey {
    None, Tab, Enter, Escape, Space, Left, Right, Up, Down,
    Home, End, PageUp, PageDown, Backspace, Delete, Char,
};

struct UiEvent {
    enum Type { MouseMove, MouseDown, MouseUp, KeyDown, TextChar } type;
    int x = 0, y = 0;          // mouse events: framebuffer coordinates
    UiKey key = UiKey::None;   // KeyDown
    bool shift = false;
    char ch = 0;               // TextChar: printable ASCII

    static UiEvent mouseMove(int x, int y) { return {MouseMove, x, y}; }
    static UiEvent mouseDown(int x, int y) { return {MouseDown, x, y}; }
    static UiEvent mouseUp(int x, int y) { return {MouseUp, x, y}; }
    static UiEvent key(UiKey k, bool shift = false) {
        UiEvent e{KeyDown}; e.key = k; e.shift = shift; return e;
    }
    static UiEvent text(char c) { UiEvent e{TextChar}; e.ch = c; return e; }
};

class Widget {
public:
    virtual ~Widget() = default;
    Rect bounds;
    int id = 0;                // control id from the dialog template, or 0
    bool enabled = true, visible = true, focused = false;

    virtual void render(IndexedFramebuffer&, const WidgetStyle&,
                        const FontAtlas&) const = 0;
    virtual bool handleEvent(const UiEvent&) { return false; }
    virtual bool focusable() const { return false; }
};

// Owns widgets; dispatches events (hit-test + capture + focus) and renders
// in add-order (later = on top).
class WidgetGroup {
public:
    template <typename W>
    W* add(std::unique_ptr<W> w) {
        W* raw = w.get();
        widgets_.push_back(std::move(w));
        return raw;
    }
    bool handleEvent(const UiEvent& e);
    void render(IndexedFramebuffer&, const WidgetStyle&, const FontAtlas&) const;
    Widget* find(int id);
    Widget* focused();
    void setFocus(Widget* w);

private:
    void moveFocus(int direction);
    std::vector<std::unique_ptr<Widget>> widgets_;
    Widget* focused_ = nullptr;
    Widget* captured_ = nullptr;
};

}  // namespace cwg2
```

`widget.cpp` dispatch rules: MouseDown → topmost visible+enabled widget containing the point gets the event; set capture; if `focusable()`, focus it (clear old `focused` flag, set new). MouseMove/MouseUp → captured widget if any, else hit-test; MouseUp clears capture. KeyDown Tab → `moveFocus(shift ? -1 : +1)` over focusable widgets in add-order, wrapping. Other keys/TextChar → focused widget. Render skips `!visible`.

`dialog_units.h`:

```cpp
#pragma once
#include "ui/widget.h"

namespace cwg2 {

// Win32 dialog-template units → pixels. base values per template come from
// re/notes/resources.md (DS_SETFONT face/size → average char extents).
struct DialogUnits {
    int baseX = 8, baseY = 16;
    int toPixelsX(int du) const;   // MulDiv(du, baseX, 4), round-half-away
    int toPixelsY(int du) const;   // MulDiv(du, baseY, 8)
    Rect toPixels(int x, int y, int w, int h) const;
};

}  // namespace cwg2
```

`style.h` (interface only; widgets reference it, Task 12 implements):

```cpp
#pragma once
#include <string>
#include "platform/framebuffer.h"
#include "ui/widget.h"

namespace cwg2 {

class FontAtlas;

// How chrome is drawn. Win95Style is the Stage 4 implementation; a themed
// skin can be swapped in later (issue #3) without touching widgets.
class WidgetStyle {
public:
    virtual ~WidgetStyle() = default;
    virtual void drawPanel(IndexedFramebuffer&, Rect) const = 0;          // raised dialog body
    virtual void drawButtonFace(IndexedFramebuffer&, Rect, bool pressed,
                                bool focused, bool enabled) const = 0;
    virtual void drawSunkenField(IndexedFramebuffer&, Rect) const = 0;    // edit/list wells
    virtual void drawRadio(IndexedFramebuffer&, Rect, bool selected) const = 0;
    virtual void drawCheckbox(IndexedFramebuffer&, Rect, bool checked) const = 0;
    virtual void drawScrollTrack(IndexedFramebuffer&, Rect) const = 0;
    virtual void drawScrollThumb(IndexedFramebuffer&, Rect) const = 0;
    virtual void drawSelectionBar(IndexedFramebuffer&, Rect) const = 0;   // list highlight
    virtual uint8_t textColor(bool enabled) const = 0;
    virtual uint8_t selectedTextColor() const = 0;
};

}  // namespace cwg2
```

- [ ] **Step 4: CMake + run tests green**

Add `src/ui/widget.cpp src/ui/dialog_units.cpp` to `cwg2_ui`; tests to `cwg2_tests`.

- [ ] **Step 5: Commit**

```bash
git add engine/src/ui engine/tests/dialog_units_test.cpp engine/tests/widget_test.cpp engine/CMakeLists.txt
git commit -m "feat: widget core (events, focus, capture), dialog-unit conversion, style interface"
```

---

### Task 12: Win95Style + Label, Button, ScrollBar

**Files:**
- Create: `engine/src/ui/win95_style.h`, `engine/src/ui/win95_style.cpp`
- Create: `engine/src/ui/label.h/.cpp`, `engine/src/ui/button.h/.cpp`, `engine/src/ui/scrollbar.h/.cpp`
- Test: `engine/tests/win95_style_test.cpp`, `engine/tests/button_test.cpp`, `engine/tests/scrollbar_test.cpp`
- Modify: `engine/CMakeLists.txt`

- [ ] **Step 1: Failing tests**

`win95_style_test.cpp`:

```cpp
#include <catch2/catch_test_macros.hpp>
#include "render/palette.h"
#include "ui/win95_style.h"
using namespace cwg2;

static std::array<Color, 256> vgaPalette() {
    std::array<Color, 256> p{};
    p[0] = {0, 0, 0}; p[7] = {192, 192, 192}; p[8] = {128, 128, 128};
    p[15] = {255, 255, 255}; p[1] = {0, 0, 128};
    return p;
}

TEST_CASE("resolve maps chrome colors to nearest palette entries") {
    Win95Style s;
    s.resolve(vgaPalette());
    IndexedFramebuffer fb; fb.clear(0);
    s.drawButtonFace(fb, {10, 10, 40, 20}, false, false, true);
    REQUIRE(fb.pixel(20, 15) == 7);          // face = silver
    REQUIRE(fb.pixel(10, 10) == 15);         // top-left highlight = white
    REQUIRE(fb.pixel(49, 29) == 0);          // bottom-right shadow = black outer
}

TEST_CASE("pressed button inverts the bevel") {
    Win95Style s; s.resolve(vgaPalette());
    IndexedFramebuffer fb; fb.clear(0);
    s.drawButtonFace(fb, {10, 10, 40, 20}, true, false, true);
    REQUIRE(fb.pixel(10, 10) != 15);         // highlight no longer top-left
}

TEST_CASE("sunken field has dark top-left, light bottom-right") {
    Win95Style s; s.resolve(vgaPalette());
    IndexedFramebuffer fb; fb.clear(7);
    s.drawSunkenField(fb, {10, 10, 40, 20});
    REQUIRE(fb.pixel(10, 10) == 8);          // gray shadow top-left
    REQUIRE(fb.pixel(49, 29) == 15);         // white bottom-right
    REQUIRE(fb.pixel(20, 15) == 15);         // well interior = white
}
```

`button_test.cpp` (needs a real FontAtlas only for render — logic tests use a stub style; declare `struct NullStyle : WidgetStyle` with empty draws and index-0 colors, and construct FontAtlas-free logic tests by splitting render assertions into the corpus-gated section):

```cpp
#include <catch2/catch_test_macros.hpp>
#include "ui/button.h"
using namespace cwg2;

TEST_CASE("click fires on down+up inside; not on up outside") {
    int fired = 0;
    Button b({10, 10, 50, 20}, "OK", [&] { ++fired; });
    b.handleEvent(UiEvent::mouseDown(15, 15));
    REQUIRE(b.pressed());
    b.handleEvent(UiEvent::mouseUp(15, 15));
    REQUIRE(fired == 1);
    b.handleEvent(UiEvent::mouseDown(15, 15));
    b.handleEvent(UiEvent::mouseUp(200, 200));   // capture routes it here; outside = no fire
    REQUIRE(fired == 1);
    REQUIRE(!b.pressed());
}

TEST_CASE("Space/Enter fire when focused; disabled button never fires") {
    int fired = 0;
    Button b({0, 0, 10, 10}, "Go", [&] { ++fired; });
    b.focused = true;
    b.handleEvent(UiEvent::key(UiKey::Space));
    b.handleEvent(UiEvent::key(UiKey::Enter));
    REQUIRE(fired == 2);
    b.enabled = false;
    b.handleEvent(UiEvent::key(UiKey::Space));
    b.handleEvent(UiEvent::mouseDown(5, 5));
    b.handleEvent(UiEvent::mouseUp(5, 5));
    REQUIRE(fired == 2);
}
```

`scrollbar_test.cpp`:

```cpp
#include <catch2/catch_test_macros.hpp>
#include "ui/scrollbar.h"
using namespace cwg2;

TEST_CASE("scrollbar maps position to range and clamps") {
    ScrollBar sb({620, 40, 16, 200}, /*vertical=*/true);
    sb.setRange(0, 100, /*page=*/10);
    REQUIRE(sb.value() == 0);
    sb.setValue(55);
    REQUIRE(sb.value() == 55);
    sb.setValue(1000);
    REQUIRE(sb.value() == 100);
    sb.setValue(-5);
    REQUIRE(sb.value() == 0);
}

TEST_CASE("arrow clicks step by 1, track clicks page") {
    int changed = 0;
    ScrollBar sb({620, 40, 16, 200}, true);
    sb.setRange(0, 100, 10);
    sb.onChange = [&](int) { ++changed; };
    sb.handleEvent(UiEvent::mouseDown(628, 235));  // bottom arrow (last 16px)
    sb.handleEvent(UiEvent::mouseUp(628, 235));
    REQUIRE(sb.value() == 1);
    sb.handleEvent(UiEvent::mouseDown(628, 200));  // track below thumb
    sb.handleEvent(UiEvent::mouseUp(628, 200));
    REQUIRE(sb.value() == 11);                     // paged
    REQUIRE(changed == 2);
}
```

- [ ] **Step 2: Run, verify failure; implement**

`win95_style.h`:

```cpp
#pragma once
#include <array>
#include "ui/style.h"

namespace cwg2 {

// Win95 chrome drawn with palette indices resolved at screen enter —
// game palettes carry grays; resolve() picks nearest entries (Task 9's
// nearestIndex) for: face 192,192,192; highlight 255,255,255; shadow
// 128,128,128; darkShadow 0,0,0; selection 0,0,128; selectedText 255,255,255.
class Win95Style : public WidgetStyle {
public:
    void resolve(const std::array<Color, 256>& palette);
    // ... overrides of every WidgetStyle method ...
private:
    uint8_t face_ = 0, highlight_ = 0, shadow_ = 0, dark_ = 0,
            selection_ = 0, selectedText_ = 0, text_ = 0, disabledText_ = 0;
};

}  // namespace cwg2
```

Bevel recipe (classic Win95, used by drawButtonFace/drawPanel; sunken swaps the pairs): outer top-left `highlight_`, outer bottom-right `dark_`; inner top-left `face_`… — concretely for a raised button: 1px `highlight_` top+left, 1px `dark_` bottom+right, 1px `shadow_` inset bottom+right, interior `face_`. Pressed: `shadow_` top+left, `highlight_` bottom+right, interior `face_`, content nudged +1,+1 (widgets handle the nudge). Focus: 1px dotted `dark_` rect inset 3px (dot = every other pixel).

`button.h`:

```cpp
#pragma once
#include <functional>
#include <string>
#include "ui/widget.h"

namespace cwg2 {

class Button : public Widget {
public:
    Button(Rect r, std::string label, std::function<void()> onClick);
    bool focusable() const override { return true; }
    bool handleEvent(const UiEvent&) override;
    void render(IndexedFramebuffer&, const WidgetStyle&, const FontAtlas&) const override;
    bool pressed() const { return pressed_; }

private:
    std::string label_;
    std::function<void()> onClick_;
    bool pressed_ = false;
};

}  // namespace cwg2
```

`handleEvent`: MouseDown inside → `pressed_=true`, consume. MouseUp → if `pressed_ && bounds.contains(x,y) && enabled` fire; always `pressed_=false`. KeyDown Space/Enter when `enabled` → fire. `render`: `style.drawButtonFace(...)` then centered label via `font.drawText` in `style.textColor(enabled)` (+1,+1 when pressed).

`Label`: text + optional right-align flag; render = drawText only, never focusable. `ScrollBar`: vertical-only behavior is enough if the dumped templates show no horizontal bars — check resources.md; keep the `vertical` flag either way. Geometry: 16px arrows at both ends, proportional thumb (`max(12, trackLen*page/(range+page))`), thumb drag via capture (MouseMove while captured updates value), arrows ±1, track ±page. `onChange` fires on every value change.

- [ ] **Step 3: Tests green; commit**

```bash
cmake --build engine/build -j && ctest --test-dir engine/build --output-on-failure
git add engine/src/ui engine/tests/win95_style_test.cpp engine/tests/button_test.cpp engine/tests/scrollbar_test.cpp engine/CMakeLists.txt
git commit -m "feat: Win95Style chrome + Label/Button/ScrollBar widgets"
```

---

### Task 13: ListBox, EditBox, ComboBox, RadioGroup, Checkbox

**Files:**
- Create: `engine/src/ui/listbox.h/.cpp`, `editbox.h/.cpp`, `combobox.h/.cpp`, `radiogroup.h/.cpp`, `checkbox.h/.cpp`
- Test: `engine/tests/listbox_test.cpp`, `engine/tests/editbox_test.cpp`, `engine/tests/combobox_test.cpp`, `engine/tests/radio_checkbox_test.cpp`
- Modify: `engine/CMakeLists.txt`

- [ ] **Step 1: Failing tests**

`listbox_test.cpp`:

```cpp
#include <catch2/catch_test_macros.hpp>
#include "ui/listbox.h"
using namespace cwg2;

static ListBox make(int items, int visibleRows) {
    ListBox lb({10, 10, 200, visibleRows * ListBox::kRowHeight + 4});
    std::vector<std::string> v;
    for (int i = 0; i < items; ++i) v.push_back("item " + std::to_string(i));
    lb.setItems(v);
    return lb;
}

TEST_CASE("selection follows click; onSelect fires with index") {
    auto lb = make(20, 8);
    int sel = -1;
    lb.onSelect = [&](int i) { sel = i; };
    lb.handleEvent(UiEvent::mouseDown(20, 12 + 2 * ListBox::kRowHeight));
    REQUIRE(lb.selected() == 2);
    REQUIRE(sel == 2);
}

TEST_CASE("arrows move selection and scroll it into view") {
    auto lb = make(20, 8);
    lb.setSelected(7);
    lb.handleEvent(UiEvent::key(UiKey::Down));
    REQUIRE(lb.selected() == 8);
    REQUIRE(lb.topIndex() == 1);              // scrolled to keep 8 visible
    lb.handleEvent(UiEvent::key(UiKey::End));
    REQUIRE(lb.selected() == 19);
    lb.handleEvent(UiEvent::key(UiKey::Home));
    REQUIRE(lb.selected() == 0);
    REQUIRE(lb.topIndex() == 0);
}

TEST_CASE("double-click fires onActivate") {
    auto lb = make(5, 8);
    int act = -1;
    lb.onActivate = [&](int i) { act = i; };
    lb.handleEvent(UiEvent::mouseDown(20, 12));
    lb.handleEvent(UiEvent::mouseUp(20, 12));
    UiEvent dbl = UiEvent::mouseDown(20, 12);  // WidgetGroup tags double-clicks:
    dbl.isDouble = true;                       // see widget.h addition below
    lb.handleEvent(dbl);
    REQUIRE(act == 0);
}

TEST_CASE("empty list: keys and clicks are safe no-ops") {
    ListBox lb({0, 0, 100, 100});
    lb.handleEvent(UiEvent::key(UiKey::Down));
    lb.handleEvent(UiEvent::mouseDown(5, 5));
    REQUIRE(lb.selected() == -1);
}
```

(Add `bool isDouble = false;` to `UiEvent` in widget.h and double-click detection to the app loop later — SDL supplies `e.button.clicks`.)

`editbox_test.cpp`:

```cpp
#include <catch2/catch_test_macros.hpp>
#include "ui/editbox.h"
using namespace cwg2;

TEST_CASE("typing inserts at caret; backspace/delete edit") {
    EditBox eb({0, 0, 100, 18});
    eb.focused = true;
    for (char c : std::string("abc")) eb.handleEvent(UiEvent::text(c));
    REQUIRE(eb.text() == "abc");
    eb.handleEvent(UiEvent::key(UiKey::Left));
    eb.handleEvent(UiEvent::text('X'));
    REQUIRE(eb.text() == "abXc");
    eb.handleEvent(UiEvent::key(UiKey::Backspace));
    REQUIRE(eb.text() == "abc");
    eb.handleEvent(UiEvent::key(UiKey::Home));
    eb.handleEvent(UiEvent::key(UiKey::Delete));
    REQUIRE(eb.text() == "bc");
}

TEST_CASE("maxLength stops input; setText clamps caret") {
    EditBox eb({0, 0, 100, 18});
    eb.setMaxLength(3);
    eb.focused = true;
    for (char c : std::string("abcdef")) eb.handleEvent(UiEvent::text(c));
    REQUIRE(eb.text() == "abc");
    eb.setText("xy");
    eb.handleEvent(UiEvent::key(UiKey::End));
    eb.handleEvent(UiEvent::text('z'));
    REQUIRE(eb.text() == "xyz");
}
```

`combobox_test.cpp` (dropdown = internal ListBox; closed shows selection):

```cpp
#include <catch2/catch_test_macros.hpp>
#include "ui/combobox.h"
using namespace cwg2;

TEST_CASE("open on click, select closes and fires") {
    ComboBox cb({10, 10, 120, 18}, /*dropRows=*/4);
    cb.setItems({"one", "two", "three"});
    int sel = -1;
    cb.onSelect = [&](int i) { sel = i; };
    REQUIRE(!cb.open());
    cb.handleEvent(UiEvent::mouseDown(120, 15));   // arrow zone
    REQUIRE(cb.open());
    // dropdown occupies rows below; click row 1
    cb.handleEvent(UiEvent::mouseDown(20, 28 + 1 * ComboBox::kRowHeight + 2));
    REQUIRE(!cb.open());
    REQUIRE(cb.selected() == 1);
    REQUIRE(sel == 1);
}

TEST_CASE("Escape closes without changing selection") {
    ComboBox cb({10, 10, 120, 18}, 4);
    cb.setItems({"one", "two"});
    cb.setSelected(0);
    cb.handleEvent(UiEvent::mouseDown(120, 15));
    cb.handleEvent(UiEvent::key(UiKey::Escape));
    REQUIRE(!cb.open());
    REQUIRE(cb.selected() == 0);
}
```

`radio_checkbox_test.cpp`:

```cpp
#include <catch2/catch_test_macros.hpp>
#include "ui/checkbox.h"
#include "ui/radiogroup.h"
using namespace cwg2;

TEST_CASE("radio group enforces single selection") {
    RadioGroup rg;
    rg.addOption({0, 0, 80, 14}, "Confederate");
    rg.addOption({0, 20, 80, 14}, "Union");
    rg.setSelected(0);
    rg.handleEvent(UiEvent::mouseDown(5, 25));
    REQUIRE(rg.selectedIndex() == 1);
}

TEST_CASE("checkbox toggles on click and space") {
    Checkbox cb({0, 0, 90, 14}, "Music");
    REQUIRE(!cb.checked());
    cb.handleEvent(UiEvent::mouseDown(5, 5));
    cb.handleEvent(UiEvent::mouseUp(5, 5));
    REQUIRE(cb.checked());
    cb.focused = true;
    cb.handleEvent(UiEvent::key(UiKey::Space));
    REQUIRE(!cb.checked());
}
```

- [ ] **Step 2: Implement**

Public interfaces (headers; implementations follow the tested behavior):

```cpp
// listbox.h
class ListBox : public Widget {
public:
    static constexpr int kRowHeight = 13;   // adjust to menu font height+2 at integration
    explicit ListBox(Rect r);
    void setItems(std::vector<std::string> items);
    const std::vector<std::string>& items() const;
    int selected() const;                   // -1 = none
    void setSelected(int i);                // clamps; scrolls into view
    int topIndex() const;
    std::function<void(int)> onSelect;      // selection changed
    std::function<void(int)> onActivate;    // double-click / Enter
    bool focusable() const override { return true; }
    bool handleEvent(const UiEvent&) override;
    void render(IndexedFramebuffer&, const WidgetStyle&, const FontAtlas&) const override;
private:
    std::vector<std::string> items_;
    int selected_ = -1, top_ = 0;
    ScrollBar scrollbar_;                   // owned; rendered when items overflow
};
```

`EditBox`: `text()/setText/setMaxLength`, caret index, printable-ASCII filter (`ch >= 0x20 && ch < 0x7f`), render = sunken field + text + caret line when focused. `ComboBox`: closed rect + arrow button zone (right 16px); `open()` expands a dropdown rect below (bounds grow — WidgetGroup hit-tests the expanded bounds while open; implement by overriding `bounds`-based checks inside `handleEvent` since events route by capture once open: **on open, ComboBox takes group capture** — grab it by consuming MouseDown and relying on the group's capture until close). `RadioGroup`: owns option rects+labels (not separate Widgets — one widget, multiple circles), `selectedIndex()`, `onChange`. `Checkbox`: like Button with a checked bit, `onChange`.

Keep every widget file under ~150 lines; shared drawing goes through WidgetStyle only.

- [ ] **Step 3: Tests green; commit**

```bash
cmake --build engine/build -j && ctest --test-dir engine/build --output-on-failure
git add engine/src/ui engine/tests/listbox_test.cpp engine/tests/editbox_test.cpp engine/tests/combobox_test.cpp engine/tests/radio_checkbox_test.cpp engine/CMakeLists.txt
git commit -m "feat: ListBox/EditBox/ComboBox/RadioGroup/Checkbox widgets"
```

---

### Task 14: SpriteCursor

**Files:**
- Create: `engine/src/ui/cursor.h`, `engine/src/ui/cursor.cpp`
- Test: `engine/tests/cursor_test.cpp`
- Modify: `engine/CMakeLists.txt`

- [ ] **Step 1: RE facts**

From `re/notes/av.md`: the in-game cursor is a game-drawn sprite; `input_LoadCursors` (0044f3f0) builds a **0x2e-frame 32×32 sheet from `mouse01.lbm` + `mouse02.lbm`**. Locate the files: `find iso gamefiles -iname 'mouse0*.lbm'`. Read the `input_LoadCursors` decomp for: frames per file, sheet layout (grid dims), and any hotspot table; record findings as a comment block in cursor.h (paraphrase + addresses). Cross-check shape ids used by the shell against `input_CursorIdForUiMode` callers and shellflow.md's cursor observations. If hotspots aren't recoverable from the decomp, default to (0,0) and note it for the fidelity pass.

- [ ] **Step 2: Failing tests** (corpus-gated)

```cpp
#include <catch2/catch_test_macros.hpp>
#include "ui/cursor.h"
using namespace cwg2;

TEST_CASE("loads 0x2e frames of 32x32") {
    auto cur = SpriteCursor::load(corpusPicsDirOrSkip());
    REQUIRE(cur.frameCount() == 0x2e);
}

TEST_CASE("draw composites the shape with color-key transparency at hotspot") {
    auto cur = SpriteCursor::load(corpusPicsDirOrSkip());
    IndexedFramebuffer fb; fb.clear(123);
    cur.setShape(0);
    cur.draw(fb, 100, 100);
    // at least one pixel changed inside the 32x32 box, and at least one
    // stayed 123 (transparency exists in every cursor shape)
    int changed = 0, kept = 0;
    for (int y = 100; y < 132; ++y)
        for (int x = 100; x < 132; ++x)
            (fb.pixel(x, y) == 123 ? kept : changed)++;
    REQUIRE(changed > 0);
    REQUIRE(kept > 0);
}

TEST_CASE("draw clips at screen edges") {
    auto cur = SpriteCursor::load(corpusPicsDirOrSkip());
    IndexedFramebuffer fb; fb.clear(0);
    cur.draw(fb, 630, 470);    // must not assert/crash
    cur.draw(fb, -10, -10);
    SUCCEED();
}
```

- [ ] **Step 3: Implement**

```cpp
#pragma once
#include <filesystem>
#include <vector>
#include "assets/indexed_image.h"
#include "platform/framebuffer.h"

namespace cwg2 {

// The game-drawn mouse cursor: 0x2e 32x32 frames cut from mouse01/mouse02.lbm
// (input_LoadCursors 0044f3f0; sheet layout per the decomp read — see cpp).
class SpriteCursor {
public:
    static SpriteCursor load(const std::filesystem::path& picsDir);
    int frameCount() const;
    void setShape(int index);            // clamps
    int shape() const;
    void draw(IndexedFramebuffer& fb, int x, int y) const;  // x,y = hotspot position

private:
    std::vector<IndexedImage> frames_;   // 32x32 each
    std::vector<std::pair<int, int>> hotspots_;
    int shape_ = 0;
};

}  // namespace cwg2
```

Cut frames per the Step 1 layout; draw via `blitImage(..., colorKey0=true)` offset by the hotspot.

- [ ] **Step 4: Tests green; commit**

```bash
cmake --build engine/build -j && ctest --test-dir engine/build --output-on-failure
git add engine/src/ui/cursor.* engine/tests/cursor_test.cpp engine/CMakeLists.txt
git commit -m "feat: SpriteCursor — 0x2e game cursor shapes from mouse01/02.lbm"
```

---

### Task 15: Shell core — GamePhase, Screen, ScreenManager, MusicPlayer, app loop

**Files:**
- Create: `engine/src/shell/game_phase.h`, `engine/src/shell/screen.h`, `engine/src/shell/screen_manager.h/.cpp`, `engine/src/shell/music_player.h/.cpp`, `engine/src/shell/notice.h/.cpp`
- Modify: `engine/src/main.cpp`
- Test: `engine/tests/screen_manager_test.cpp`
- Modify: `engine/CMakeLists.txt` (new `cwg2_shell` lib; `cwg2` executable links platform+render+ui+shell+gamedata+sdl)

- [ ] **Step 1: game_phase.h**

```cpp
#pragma once

namespace cwg2 {

// Port-side phase names with their original g_CurrentPhase (005f3dc0)
// counterparts where one exists (docs/re/subsystem-map.md §3; per-screen
// ground truth is the switch in state_BuildPhaseControls 0043d060).
// The original setup/summary screens live in 0x3d2–0x3e4; the exact
// constant for each shell screen is recorded as it is pinned during the
// screen tasks (re/notes/shellflow.md + resources.md).
enum class GamePhase {
    Intro,            // main_RunIntro 004311d0 (pre-phase; no enum value)
    Title,            // post-intro main screen
    MainMenu,         // startup modeless dialog, template 0x7e (ui.md)
    ScenarioSelect,   // scendlg.c screens (ui_ScenSelectDlg 0046f340)
    CampaignSelect,
    Options,
    LoadSaveShell,    // LoadSaveClass window (ui_LoadSaveCreate 004d51d0)
    Quit,
};

}  // namespace cwg2
```

- [ ] **Step 2: screen.h — Screen + AppContext**

```cpp
#pragma once
#include <memory>
#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "platform/framebuffer.h"
#include "render/palette.h"
#include "shell/game_phase.h"
#include "ui/cursor.h"
#include "ui/font_atlas.h"
#include "ui/widget.h"
#include "ui/win95_style.h"

namespace cwg2 {

class ScreenManager;
class MusicPlayer;
struct Prefs;

// Everything a screen may touch. Owned by main(); screens borrow.
struct AppContext {
    GameDataPaths paths;
    PaletteManager palette;
    Win95Style style;
    SpriteCursor cursor;
    std::unique_ptr<FontAtlas> menuFont;
    std::unique_ptr<FontAtlas> smallFont;
    ScreenManager* screens = nullptr;
    MusicPlayer* music = nullptr;
    Prefs* prefs = nullptr;
    bool quitRequested = false;
};

class Screen {
public:
    virtual ~Screen() = default;
    virtual GamePhase phase() const = 0;
    // enter() loads backgrounds, patches the palette, resolves style colors,
    // builds widgets. exit() runs before the next screen's enter()
    // (state_ChangePhase 0043cce0 ordering: ExitPhase then Activate).
    virtual void enter(AppContext&) = 0;
    virtual void exit(AppContext&) {}
    virtual void handleEvent(AppContext&, const UiEvent&) = 0;
    virtual void update(AppContext&, double dtSeconds) {}
    virtual void render(AppContext&, IndexedFramebuffer&) = 0;
    // The app loop steps PaletteManager::cycleStep() on a timer only while
    // the active screen returns true (render_CyclePalette is background-driven
    // in the original; shell screens opt in per shellflow.md row 11).
    virtual bool wantsPaletteCycle() const { return false; }
};

}  // namespace cwg2
```

- [ ] **Step 3: screen_manager.h/.cpp + notice**

```cpp
#pragma once
#include <functional>
#include <memory>
#include <string>
#include "shell/screen.h"

namespace cwg2 {

// Owns the screen stack's single active screen + an optional modal notice
// box. Transitions are deferred to endOfFrame so a button callback can
// request a phase change without destroying the widgets under its feet.
class ScreenManager {
public:
    using Factory = std::function<std::unique_ptr<Screen>(GamePhase)>;
    explicit ScreenManager(Factory f);

    void requestPhase(GamePhase p);       // takes effect at applyPending()
    void applyPending(AppContext&);       // exit old → enter new (+ music trigger)
    Screen* current();

    // Modal notice (the in-engine error/boundary dialog — spec Error handling).
    // While open it swallows all events; OK (click/Enter/Escape) closes it.
    void showNotice(AppContext&, const std::string& message);
    bool noticeOpen() const;

    void handleEvent(AppContext&, const UiEvent&);
    void update(AppContext&, double dt);
    void render(AppContext&, IndexedFramebuffer&);

private:
    Factory factory_;
    std::unique_ptr<Screen> current_;
    GamePhase pending_ = GamePhase::Intro;
    bool hasPending_ = false;
    std::unique_ptr<class NoticeBox> notice_;
};

}  // namespace cwg2
```

`NoticeBox` (`notice.h/.cpp`): a centered panel (`style.drawPanel`), word-wrapped message text, one OK Button; built with the widget toolkit. `showNotice` also gets used for asset-load failures: screens wrap risky loads in try/catch and call `showNotice(ctx, e.what())` instead of crashing (per the spec's error-handling section).

The music trigger in `applyPending`: after `enter()`, ask the new screen's phase for its track via a small table in screen_manager.cpp (`phaseMusic(GamePhase) -> const char*` filename or nullptr, values from shellflow.md row 12); if it differs from what MusicPlayer is playing, switch (nullptr = keep playing — matches the original's behavior of continuous menu music unless the phase says otherwise; verify against shellflow.md and adjust the table, not the mechanism).

Test (`screen_manager_test.cpp`) with two stub screens recording call order:

```cpp
#include <catch2/catch_test_macros.hpp>
#include "shell/screen_manager.h"
using namespace cwg2;

namespace {
std::vector<std::string> calls;
struct StubScreen : Screen {
    GamePhase ph;
    explicit StubScreen(GamePhase p) : ph(p) {}
    GamePhase phase() const override { return ph; }
    void enter(AppContext&) override { calls.push_back("enter"); }
    void exit(AppContext&) override { calls.push_back("exit"); }
    void handleEvent(AppContext&, const UiEvent&) override { calls.push_back("event"); }
    void render(AppContext&, IndexedFramebuffer&) override {}
};
}  // namespace

TEST_CASE("transition runs exit before enter, deferred to applyPending") {
    calls.clear();
    AppContext ctx{};   // default-constructible for tests: paths empty, no fonts
    ScreenManager sm([](GamePhase p) { return std::make_unique<StubScreen>(p); });
    sm.requestPhase(GamePhase::Title);
    sm.applyPending(ctx);
    REQUIRE(calls == std::vector<std::string>{"enter"});
    sm.requestPhase(GamePhase::MainMenu);
    REQUIRE(calls.size() == 1);          // nothing yet — deferred
    sm.applyPending(ctx);
    REQUIRE(calls == std::vector<std::string>{"enter", "exit", "enter"});
}

TEST_CASE("open notice swallows events until dismissed") {
    calls.clear();
    AppContext ctx{};
    ScreenManager sm([](GamePhase p) { return std::make_unique<StubScreen>(p); });
    sm.requestPhase(GamePhase::Title);
    sm.applyPending(ctx);
    // Notice needs style/fonts for render but not for event logic; showNotice
    // with a null font is legal for tests (it only builds on first render).
    sm.showNotice(ctx, "boom");
    sm.handleEvent(ctx, UiEvent::mouseMove(1, 1));
    REQUIRE(calls.back() == "enter");    // screen never saw the event
    sm.handleEvent(ctx, UiEvent::key(UiKey::Escape));   // dismiss
    REQUIRE(!sm.noticeOpen());
    sm.handleEvent(ctx, UiEvent::mouseMove(1, 1));
    REQUIRE(calls.back() == "event");
}
```

(Design `AppContext`/NoticeBox so this compiles without SDL or corpus files: NoticeBox lays out lazily on first render; the music table tolerates `music == nullptr`.)

- [ ] **Step 4: MusicPlayer**

```cpp
#pragma once
#include <filesystem>
#include <memory>
#include <string>
#include "assets/wav.h"
#include "platform/audio_output.h"

namespace cwg2 {

// Looping menu-music streamer. One WAV at a time, chunked into AudioOutput
// so stop() is responsive (~250ms chunks); loops until stopped.
class MusicPlayer {
public:
    explicit MusicPlayer(std::filesystem::path musicDir);
    void play(const std::string& wavName);   // no-op if already playing it
    void stop();
    void setEnabled(bool on);                // Prefs toggle; false stops current
    const std::string& playing() const;      // empty = none
    void pump();                             // call once per frame: refill queue

private:
    std::filesystem::path dir_;
    std::string playing_;
    WavSound sound_;
    size_t cursorBytes_ = 0;
    std::unique_ptr<AudioOutput> out_;
    bool enabled_ = true;
};

}  // namespace cwg2
```

`pump()`: while `out_->queuedBytes() < 1 second of audio`, queue the next chunk, wrapping to 0 at the end (loop). `play()` recreates `out_` to match the WAV's format. Wrap file errors: a missing music file logs to stderr and disables itself — music failure must never kill the shell.

- [ ] **Step 5: main.cpp — the real app loop**

Replace the test-pattern main:

```cpp
#include <SDL.h>
#include <cstdio>
#include "gamedata/gamedata_paths.h"
#include "shell/screen.h"
#include "shell/screen_manager.h"
#include "shell/music_player.h"
#include "shell/prefs.h"          // Task 20; until then omit prefs wiring
#include "platform/sdl_raii.h"
// + screen factory header (screens/all_screens.h aggregating the screen ctors)

int main(int argc, char** argv) {
    // --data <dir> required (or CWG2_DATA env var). Refuse to start otherwise:
    //   "cwg2: no game data. Pass --data /path/to/CWG2DATA (the directory
    //    containing SCENARIO/, CAMPAIGN/, PICS/...)."
    // Validate: dir exists && SCENARIO/ && PICS/ subdirs exist, else same message
    // plus what was missing. Exit code 2.
    ...
}
```

Loop skeleton (per frame): translate SDL events → `UiEvent` (mouse coords divided by the integer scale; `SDL_MOUSEBUTTONDOWN` with `clicks >= 2` sets `isDouble`; SDL_TEXTINPUT → `UiEvent::text` per char; keydown map: SDLK_TAB/RETURN/ESCAPE/SPACE/arrows/HOME/END/PAGEUP/PAGEDOWN/BACKSPACE/DELETE → UiKey) → `screens.handleEvent`; `screens.update(dt)`; palette cycle tick if the active screen asked for it (a `bool wantsPaletteCycle()` default-false virtual on Screen; step every 150ms — verify rate in fidelity pass); `screens.render(ctx, fb)`; `ctx.cursor.draw(fb, mouseX, mouseY)`; `ctx.palette.applyTo(fb)`; `fb.toRGBA` → texture → present (reuse the existing scale/present code). `music->pump()` each frame. `SDL_ShowCursor(SDL_DISABLE)` inside the window. F12 writes `cwg2-shot-NNN.bmp` via `SDL_SaveBMP` of the current texture-sized surface (fidelity-pass tooling; build the surface from the rgba vector).

Startup order (mirrors WinMain where it matters): parse/validate data path → SDL init → preload (menu+small fonts via FontAtlas, SpriteCursor, Prefs when Task 20 lands) → `screens.requestPhase(Intro)` → loop until `ctx.quitRequested` or SDL_QUIT.

The screen Factory instantiates the real screens (Tasks 16–21). Until those land, register only what exists (this task compiles with a placeholder TitleScreen from Task 16 — **do Tasks 15+16 as one PR-visible pair if the build must stay green between tasks: land Task 15 with the factory returning a minimal internal `BlankScreen`** that clears the framebuffer and quits on Escape, replaced in Task 16).

- [ ] **Step 6: CMake, build, test, commit**

```cmake
add_library(cwg2_shell src/shell/screen_manager.cpp src/shell/music_player.cpp src/shell/notice.cpp)
target_include_directories(cwg2_shell PUBLIC src)
target_compile_options(cwg2_shell PRIVATE -Wall -Wextra)
target_link_libraries(cwg2_shell PUBLIC cwg2_ui cwg2_gamedata cwg2_sdl)
```

`cwg2` executable links `cwg2_shell`. Run full suite + `./engine/build/cwg2 --data iso/CWG2DATA` (blank screen, Escape quits, no crash).

```bash
git add engine/src/shell engine/src/main.cpp engine/tests/screen_manager_test.cpp engine/CMakeLists.txt
git commit -m "feat: shell core — GamePhase, ScreenManager (exit-before-enter, notice), MusicPlayer, app loop"
```

---

### Task 16: Intro sequence + Title screen + SmkPlayer

**Files:**
- Create: `engine/src/shell/smk_player.h/.cpp`, `engine/src/shell/screens/intro_screen.h/.cpp`, `engine/src/shell/screens/title_screen.h/.cpp`
- Modify: the screen factory in main.cpp (Intro + Title real; BlankScreen deleted)
- Test: `engine/tests/smk_player_test.cpp` (logic only; playback is manual)

- [ ] **Step 1: SmkPlayer**

Blocking, skippable SMK playback into the SDL window (palette bracket semantics of video_EnterVideoMode 00403aa0 / video_ExitVideoMode 004040f0 are automatic here: the video uses its own per-frame palette on its own texture; the framebuffer palette is untouched, and the next screen's enter() re-applies its own):

```cpp
#pragma once
#include <filesystem>
#include <functional>

namespace cwg2 {

struct SmkPlayResult { bool skipped = false; bool fileMissing = false; };

// Plays one SMK to the given SDL renderer/texture pair, pacing off the audio
// clock when the file has audio (the Task 8 cwg2tool helper, lifted here),
// else off fps() wall-clock. pollSkip is called between frames; returning
// true stops playback (any key / mouse click — the caller decides).
// A missing/corrupt file returns {.fileMissing=true} — callers show a notice
// or skip silently per screen policy; intro policy: skip silently, the
// original tolerates missing videos (video pref gate DAT_005f3e09, av.md).
SmkPlayResult playSmk(const std::filesystem::path& file, SDL_Renderer*,
                      std::function<bool()> pollSkip);

}  // namespace cwg2
```

(Implementation reuses `SmkVideo` + `AudioOutput`; creates its own streaming texture at the video's dimensions, letterboxed center at the window scale. Lift the audio-clock pacing helper from cwg2tool per Task 8 Step 5 — move it here, make cwg2tool call this.)

Logic test (no corpus): `playSmk` on a nonexistent path returns `fileMissing` and doesn't throw.

- [ ] **Step 2: IntroScreen**

Per shellflow.md row 1 (order + skip behavior). Behavior: on `enter`, nothing; `update` drives a tiny state machine: play `intro1.smk` then `intro2.smk` from `paths.videoDir()` (filenames per main_RunIntro 004311d0 / av.md; confirm against shellflow.md), each via `playSmk` with pollSkip = any key/click drains SDL events. Then `screens->requestPhase(GamePhase::Title)`. Note: `playSmk` blocks — IntroScreen calls it from `update()` directly; the app loop simply doesn't run while a movie plays (matches the original's private pump). Skip semantics per shellflow.md (per-movie vs whole-sequence — implement what the capture recorded).

- [ ] **Step 3: TitleScreen**

Per shellflow.md rows 2–3. Loads the title background (filename per shellflow — mainscrn.lbm or a dedicated title art; `paths.picsDir()`), `palette.setMaster(image palette)`, `style.resolve(...)`, blits background in `render`. Advances to MainMenu per the captured behavior (immediately, on key/click, or merged with MainMenu — if shellflow shows title and main menu are one screen, TitleScreen becomes that screen and MainMenu's widgets live here; record the decision in the screen header comment citing shellflow.md).

Error handling: background load failure → `showNotice` with the parser's message; screen renders flat black behind the notice (never crash).

- [ ] **Step 4: Manual verification + commit**

```bash
cmake --build engine/build -j && ctest --test-dir engine/build --output-on-failure
./engine/build/cwg2 --data iso/CWG2DATA   # intro plays, skippable; title shows with correct palette
git add engine/src/shell engine/tests/smk_player_test.cpp tools/cwg2tool.cpp engine/CMakeLists.txt engine/src/main.cpp
git commit -m "feat: intro movie sequence (skippable) + title screen with palette install"
```

---

## CAPTURE RESCOPE (2026-07-08) — read before Tasks 17–21

The Task 1 oracle capture (re/notes/shellflow.md — AUTHORITATIVE, wins over
everything below) rewrote the screen tasks' ground truth:

- **There is no separate title screen.** TITLE.LBM + six overlay buttons
  (LOAD SAVED GAME · CAMPAIGNS · BATTLES / MULTI PLAYER · EDITOR · QUIT) IS
  the main menu. A multi-page CREDITS screen sits between the intro movies
  and the menu (Task 16b builds it; TitleScreen is replaced).
- **Task 17** builds MainMenuScreen from TITLE.LBM + buttons per shellflow
  row 3 — NOT from template 0x7e/0x65 (both were dialog red herrings).
  Cursor: hand default, SWORD on button hover. MULTI PLAYER/EDITOR disabled.
- **Tasks 18/19 are parchment IN-ENGINE screens, not Win95 dialogs**
  (shellflow rows 5–6): full-screen parchment art with gold list wells,
  army-flag pickers, instruction panel, OPTIONS/BACK/START, bottom status
  bar. Hunt PICS for the background LBMs; draw list text/flags/status over
  them. Win95Style does NOT apply; reuse widget logic with screen-specific
  drawing (or a ParchmentStyle). The plan's template-0x9b-derived layout
  below is superseded.
- **Task 20 (Options) stays a Win95Style dialog** (the one genuine Win32
  dialog, template 0xbe) but is opened from the battle/campaign screens'
  OPTIONS button, NOT the main menu. Control set + captured defaults:
  shellflow row 7 (note the pre-battle greyed groups).
- **Task 21 (load/save)** is the wood "Load a Game" panel over the menu art
  (shellflow row 8): name field + gold list, Delete/Back/Load.
- Music: one looping track across credits/menu/select screens (identify the
  file from the music table at Task 17; ear-check at fidelity). Transitions:
  hard cuts. No palette cycling in the shell.

### Task 17: Main menu screen

**Files:**
- Create: `engine/src/shell/screens/main_menu_screen.h/.cpp`
- Modify: screen factory
- Test: `engine/tests/main_menu_test.cpp`

- [ ] **Step 1: Ground truth**

Layout source: **template 0x7e** (the startup modeless dialog, `DAT_005e1750`, proc promoted+named in Task 6) in `re/notes/resources.md` + shellflow.md row 3. Build the widget tree from the dumped template: for each DLGITEMTEMPLATE make the matching widget at `DialogUnits{baseX,baseY}.toPixels(x,y,cx,cy)` with the template's control id and label. Buttons route:

| control (expected per ui.md/shellflow — reconcile with the dump) | action |
|---|---|
| New scenario / play | `requestPhase(ScenarioSelect)` |
| Campaign | `requestPhase(CampaignSelect)` |
| Load game | `requestPhase(LoadSaveShell)` |
| Options | `requestPhase(Options)` |
| Exit | `ctx.quitRequested = true` (confirm dialog if shellflow shows one) |

Multiplayer/editor controls present in the template: create them **disabled** (grayed) with a header comment citing the spec's out-of-scope list.

- [ ] **Step 2: Test**

`main_menu_test.cpp` builds the screen with a stub AppContext (no fonts needed if render isn't called; widget construction from the static layout table must not require corpus files — the layout table is compile-time constants from resources.md):

```cpp
TEST_CASE("main menu buttons request the right phases") {
    AppContext ctx{};
    RecordingScreenManager sm;      // tiny stub: records requestPhase args
    ctx.screens = &sm;
    MainMenuScreen m;
    m.enter(ctx);                   // builds widgets; background load is try/catch'd
    m.clickButton(kIdNewScenario);  // test hook: fire widget id's onClick
    REQUIRE(sm.lastRequested == GamePhase::ScenarioSelect);
    m.clickButton(kIdExit);
    REQUIRE(ctx.quitRequested);
}
```

(`clickButton(id)` is a small public test seam on screens that own a WidgetGroup: `find(id)` → downcast Button → invoke. Declare it once in a shared `screens/screen_test_hooks.h` if it repeats. `RecordingScreenManager`: make ScreenManager's `requestPhase` **and** `showNotice` virtual; the stub subclasses ScreenManager with a null factory and records `GamePhase lastRequested` and `bool noticeShown` — Tasks 18–21's tests use both fields.)

**Menu bar note:** the original frame window also carries a Win32 menu bar (`state_ProcessMenuCommand` 004d03b0); the approved spec's screen list does not include an in-shell menu bar — its shell-relevant commands (save/load, options, exit) are reachable through the menu screens. If shellflow.md shows the menu bar is prominent in the shell phases, record the divergence in the Task 22 comparison table and the PR follow-ups — do not silently grow scope here.

- [ ] **Step 3: Implement, verify manually, commit**

Background per shellflow (the menu overlays the title art). Escape = Exit path. Run the app: navigate title → main menu; all five routes reach their (still-blank-until-later-tasks) targets — register temporary BlankScreens in the factory for not-yet-built phases so navigation is honest, replaced task by task.

```bash
git add engine/src/shell/screens engine/tests/main_menu_test.cpp engine/src/main.cpp engine/CMakeLists.txt
git commit -m "feat: main menu screen from dumped template 0x7e; routes to all shell phases"
```

---

### Task 18: Scenario select screen

**Files:**
- Create: `engine/src/shell/screens/scenario_select_screen.h/.cpp`
- Modify: screen factory
- Test: `engine/tests/scenario_select_test.cpp`

- [ ] **Step 1: Ground truth**

Template per resources.md (scenario dialog — 0x9b modeless per ui.md's table, plus `ui_ScenSelectDlg` 0046f340's controls: **LstFullName** listbox, **EdtDescription** description box) + Task 6's dialog-proc behavior notes (what selection updates, what OK checks) + shellflow.md row 5.

- [ ] **Step 2: Failing test** (corpus-gated for the data part)

```cpp
TEST_CASE("scenario list populates sorted from the corpus and selection updates description") {
    auto ctx = corpusAppContextOrSkip();   // helper: AppContext with real paths
    RecordingScreenManager sm; ctx.screens = &sm;
    ScenarioSelectScreen s;
    s.enter(ctx);
    auto* lb = s.testListBox();            // test seam
    REQUIRE(lb->items().size() == 213);
    lb->setSelected(0);
    std::string descAt0 = s.testDescriptionText();
    REQUIRE(!descAt0.empty());
    lb->setSelected(5);
    REQUIRE(s.testDescriptionText() != descAt0);   // description follows selection
}

TEST_CASE("OK on a selection hits the Stage 5 boundary notice") {
    auto ctx = corpusAppContextOrSkip();
    RecordingScreenManager sm; ctx.screens = &sm;
    ScenarioSelectScreen s;
    s.enter(ctx);
    s.testListBox()->setSelected(0);
    s.clickButton(kIdOk);
    REQUIRE(sm.noticeShown);               // "Battle loading arrives in Stage 5."
    REQUIRE(sm.lastRequested != GamePhase::Quit);   // stayed put
}

TEST_CASE("Cancel returns to main menu") {
    auto ctx = corpusAppContextOrSkip();
    RecordingScreenManager sm; ctx.screens = &sm;
    ScenarioSelectScreen s;
    s.enter(ctx);
    s.clickButton(kIdCancel);
    REQUIRE(sm.lastRequested == GamePhase::MainMenu);
}
```

- [ ] **Step 3: Implement**

`enter`: background+palette per shellflow; `listScenarios(ctx.paths)` (Task 7) → ListBox items = `info.fullName`; `onSelect` → description Label/EditBox(readonly) text = `info.shortDescription` (check the dialog-proc notes: original may show fullDescription — follow the notes); OK → **boundary notice** (`showNotice(ctx, "This is the Stage 4 shell — battle loading arrives in Stage 5.")`) and remember nothing; Cancel/Escape → MainMenu. Double-click on list = OK (`onActivate`). Data errors (a bad .SCF among 213) must not kill the screen: `listScenarios` failures per-entry are logged + skipped — **adjust Task 7's listScenarios** if it currently throws on first bad file: it should collect `std::vector<std::string> problems` (exposed for the notice) rather than abort the listing; per-file loud errors, whole-listing resilience (spec: runtime asset errors surface as dialogs, never crashes).

- [ ] **Step 4: Full suite + manual run + commit**

```bash
git add engine/src/shell/screens engine/tests/scenario_select_test.cpp engine/src/gamedata/game_set.* engine/src/main.cpp engine/CMakeLists.txt
git commit -m "feat: scenario select — 213 scenarios listed with descriptions; Stage 5 boundary"
```

---

### Task 19: Campaign select screen

Same shape as Task 18. **Files:** `engine/src/shell/screens/campaign_select_screen.h/.cpp`, test `engine/tests/campaign_select_test.cpp`, factory hookup.

- [ ] **Step 1: Ground truth** — resources.md template for the campaign screen (per ui.md the campaign flow runs through Pc_games/newscen-region dialogs; Task 6's notes say which promoted proc is the campaign screen; shellflow.md row 6 is authoritative for what the user actually sees).

- [ ] **Step 2: Tests** — mirror Task 18: `listCampaigns` → 17 items sorted by fullName; selection updates description; OK → boundary notice ("Campaign play arrives in Stage 8" — wording keyed to the roadmap); Cancel → MainMenu.

- [ ] **Step 3: Implement + commit**

```bash
git add engine/src/shell/screens engine/tests/campaign_select_test.cpp engine/src/main.cpp engine/CMakeLists.txt
git commit -m "feat: campaign select — 17 campaigns listed; Stage 8 boundary notice"
```

---

### Task 20: Options screen + Prefs

**Files:**
- Create: `engine/src/shell/prefs.h/.cpp`, `engine/src/shell/screens/options_screen.h/.cpp`
- Test: `engine/tests/prefs_test.cpp`, `engine/tests/options_screen_test.cpp`
- Modify: screen factory, main.cpp (load Prefs at startup; apply music toggle)

- [ ] **Step 1: Prefs**

The knob set comes from shellflow.md row 7 (expected ballpark from the RE notes: music on/off, sound fx on/off, combat video clips on/off — the DAT_005f3e09 gate — plus whatever the capture shows, e.g. scroll speed). Persistence: our own INI at `~/Library/Application Support/CWG2/prefs.ini` (macOS-idiomatic; the original wrote Civilwar.ini — we read the original's `gamefiles/WIN95/Civilwar.ini` **defaults** if present at first run, per-key mapping documented in prefs.cpp).

```cpp
#pragma once
#include <filesystem>

namespace cwg2 {

struct Prefs {
    bool music = true;
    bool soundFx = true;
    bool combatVideos = true;
    // extend to exactly the shellflow.md row-7 set

    static std::filesystem::path defaultPath();          // ~/Library/Application Support/CWG2/prefs.ini
    static Prefs load(const std::filesystem::path&);     // missing file = defaults
    void save(const std::filesystem::path&) const;       // creates parent dirs
};

}  // namespace cwg2
```

Tests: round-trip save/load to a tmp dir; missing file yields defaults; malformed file yields defaults + no throw (prefs are never fatal).

Writing INI: `save` emits `key=value` lines directly (IniDoc stays read-only; a 10-line writer beats widening the parser).

- [ ] **Step 2: OptionsScreen**

Checkboxes (Task 13) per knob, laid out per the dumped options template if one exists, else per the oracle screenshot geometry (cite which source in the header). OK → `prefs->save`, apply live (music toggle calls `music->setEnabled`), back to MainMenu. Cancel → discard edits (edit a local copy, assign on OK). Tests: toggling then OK persists (tmp path in test AppContext); Cancel discards.

- [ ] **Step 3: Implement + commit**

```bash
git add engine/src/shell engine/tests/prefs_test.cpp engine/tests/options_screen_test.cpp engine/src/main.cpp engine/CMakeLists.txt
git commit -m "feat: options screen + prefs persistence (music/sfx/video toggles)"
```

---

### Task 21: Load/save shell screen

**Files:** `engine/src/shell/screens/load_save_screen.h/.cpp`, test `engine/tests/load_save_screen_test.cpp`, factory hookup.

- [ ] **Step 1: Ground truth** — ui.md: LoadSaveClass window, 640×440 CreateWindowExA (`ui_LoadSaveCreate` 004d51d0), i.e. an in-engine window, not a template dialog; Task 6 notes for `LAB_004d4580`'s promoted proc behavior; shellflow.md row 8 for visible layout.

- [ ] **Step 2: Tests** — list populates from `paths.saveDir()` (the shipped SAVEGAME dir has the two tutorial .SAF saves — assert `>= 2` entries when corpus present, exact names per `ls iso/CWG2DATA/SAVEGAME`); Load with a selection → boundary notice ("Save/load arrives in Stage 8"); Save → same notice; Cancel/Escape → MainMenu; empty save dir renders with an empty list, buttons disabled except Cancel.

- [ ] **Step 3: Implement + commit**

```bash
git add engine/src/shell/screens engine/tests/load_save_screen_test.cpp engine/src/main.cpp engine/CMakeLists.txt
git commit -m "feat: load/save shell — save list navigable; Stage 8 boundary notices"
```

---

### Task 22: Fidelity pass + stage wrap-up + PR

**Files:**
- Modify: whatever the pass finds (screens/styles/palette timing)
- Modify: `re/notes/shellflow.md` (append the comparison table), `README.md` (Stage 4 status + run instructions)

- [ ] **Step 1: Side-by-side comparison (Andy in the loop)**

For each screen: run `./engine/build/cwg2 --data iso/CWG2DATA`, F12-capture, compare against the Task 1 oracle screenshot. Append to shellflow.md a table: screen | matches | divergences | disposition (fixed here / accepted / deferred-with-issue). Check specifically: palette correctness (skin tones/uniforms on portraits-bearing screens are the tell), palette cycling rate if any shell screen shows it, cursor shapes per region, transition style, font shapes/spacing, widget geometry vs the dumped templates.

- [ ] **Step 2: Fix what the pass finds**

Each fix follows TDD where testable (geometry/palette math); visual-only fixes get a shellflow.md note. Commit per coherent fix batch: `fix: fidelity — <what>`.

- [ ] **Step 3: Full gate sweep**

```bash
cmake --build engine/build -j && ctest --test-dir engine/build --output-on-failure
python3 re/scripts/LintAnnotations.py re/annotations
python3 re/scripts/CheckCoverage.py re/functions.txt re/annotations --strict
python3 re/scripts/CheckCoverage.py re/functions-promoted.txt re/annotations --strict
python3 -m unittest discover -s re/scripts -p 'test_*.py'
git status --short   # clean, everything committed
```

- [ ] **Step 4: README + memory + PR**

- README: Stage 4 row → done; add the `cwg2 --data` run line.
- Update the stage4-progress memory (done tasks, follow-ups).
- PR: base main, head stage4-engine-shell. Body: deliverable statement, screen inventory with oracle-comparison summary, RE-lane summary (promoted count, types applied, lint checks added, new CI gate), carryovers closed, and a **Stage 5 follow-ups** section (anything deferred during the fidelity pass, the palette-cycle rate if unverified, hotspot table if defaulted). Andy merges.

```bash
gh pr create --base main --title "Stage 4: engine shell — title & menus navigable, palettes/cursors/transitions" --body-file /tmp/pr-body.md
```

---

## Plan-wide reminders

- Fresh implementer subagent per task; two-stage review after each (spec-compliance reviewer, then superpowers:code-reviewer); fix loops until both pass; commit per task.
- Every commit leaves ALL gates green (engine ctest + the three annotation gates + the re/scripts unittest suite).
- `re/functions.txt` byte-identical at every commit. `re/export*/`, `re/CWG2/`, `re/oracle/`, `gamefiles/`, `iso/` never committed.
- No decompiled C bodies in committed files — addresses, identifiers, constants, paraphrase.
- Tasks 1–2 are ground truth for Tasks 16–21: when a screen task's static layout table disagrees with resources.md/shellflow.md, the notes win and the discrepancy gets recorded in the task's commit message.
