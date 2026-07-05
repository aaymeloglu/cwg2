# .OVW — Scenario Overview Map

**Corpus:** 215 files (213 in `SCENARIO/` + 2 in `SAVEGAME/`). PCX image, not tab/INI text.
**Loader:** `cwg2::loadPcx` (`engine/src/assets/pcx.cpp`, Stage 2 Task 4), returning `IndexedImage` (`engine/src/assets/indexed_image.h`).

Every one of the 215 shipped `.OVW` files was directly inspected (header fields, not just successful decode):

| Property | Observed | Corpus-wide |
|---|---|---|
| PCX version | `5` | all 215 |
| Encoding | `1` (RLE) | all 215 |
| Bits per pixel | `8` | all 215 |
| Planes | `1` | all 215 |
| `bytesPerLine` vs. width | equal (no row padding) | all 215, zero exceptions |
| Dimensions | 33 distinct (width, height) pairs, e.g. (75,60), (75,69), (75,72), (75,84), (75,105), (81,72), (87,69), (87,75), (90,72), (90,75), ... | varies per scenario map size |

`.OVW` is the small (tens-of-pixels) title-screen thumbnail of the scenario's overview map (title set by `.MPF`'s `description` key — see mpf.md), distinct from the full 640×480 `.MRT` campaign art (mrt.md). The Stage 1/2 `parsePcx` decoder (`engine/src/assets/pcx.cpp`) covers exactly this variant — version 5, RLE, 8bpp, 1 plane, 769-byte palette trailer — and rejects anything else loudly; no corpus file exercises a rejection path (all 215 are this one variant).

**Status:** parsed ✓, semantics: full (structural — image format and dimensions are fully characterized; pixel content itself, being a rendered map thumbnail, has no further "columns" to name).
