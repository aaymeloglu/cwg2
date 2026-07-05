# .NSC — Scenario Manifest

**Corpus:** 213 files in `SCENARIO/`. INI key=value, one value per key (no repeats, no sections).
**Loader:** `cwg2::loadScenarioManifest` / `parseScenarioManifest` (`engine/src/gamedata/scenario.cpp`), returning `ScenarioManifest` (`engine/src/gamedata/scenario.h`).

Names the seven sibling files (by filename, same stem as the `.NSC` itself in every shipped scenario) that together compose one scenario, plus the `.NSC`'s own key (`scenario`) which points at the `.SCF`.

| Key | Name | Type | Meaning | Evidence |
|---|---|---|---|---|
| `scenario` | `scenario` | string | `.SCF` filename — scenario metadata | present in all 213 files; `fs::exists` corpus-checked |
| `maplabel` | `maplabel` | string | `.MLB` filename — map text labels | present in all 213; existence-checked |
| `terrmod` | `terrmod` | string | `.TMD` filename — terrain modifier table | present in all 213; existence-checked |
| `maphex` | `maphex` | string | `.MHX` filename — the hex grid | present in all 213; existence-checked |
| `mapdesc` | `mapdesc` | string | `.MPF` filename — map dimensions/title | present in all 213; existence-checked |
| `leader` | `leader` | string | `.LDR` filename — leader roster | present in all 213; existence-checked |
| `unitdata` | `unitdata` | string | `.UDT` filename — unit roster | present in all 213; existence-checked |
| `org` | `org` | string | `.ORG` filename — command-structure chart | present in all 213; existence-checked |

All eight keys are required and present in every one of the 213 shipped `.NSC` files; every named target resolves to a sibling file in the same directory (`engine/tests/corpus_gamedata_test.cpp`, "corpus: every NSC manifest parses and its targets exist"). In the shipped data every target's stem matches the `.NSC`'s own stem (e.g. `2FRED1.NSC` names `2Fred1.scf`, `2Fred1.mlb`, ...) — filesystem case differs from the on-disk directory listing (uppercase) because the game ran on a case-insensitive filesystem; the loader does not assume case.

**Save-file counterpart:** `.SAV` carries the same eight keys plus `savegame` and `campsum` — see `docs/formats/sav.md`.

**Open questions:** none. Structural format, fully understood.

**Status:** parsed ✓, semantics: full (8 of 8 keys).
