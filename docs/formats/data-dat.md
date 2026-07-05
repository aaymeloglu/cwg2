# Data.dat — Battle/Campaign Launcher Manifest

**Corpus:** 1 file, `gamefiles/WIN95/Data.dat` (outside `iso/CWG2DATA/` — it ships alongside the executable, not in the data tree). INI key=value with sections; 2 `[Campaign]` sections and 20 `[Battle]` sections.
**Loader:** `cwg2::loadIni` (generic; no dedicated typed struct this stage).

This is the front-end "New Game" menu's manifest — it lists every playable battle/campaign entry with a short/full description and points at a `.scn` file plus a directory, not at the `iso/CWG2DATA/SCENARIO/*.NSC` layout this stage's loaders otherwise cover. It was not more deeply integrated with `cwg2_gamedata` this stage; the corpus test (`engine/tests/corpus_gamedata_test.cpp`, "corpus: saves and Data.dat parse") only asserts the section counts.

## Keys (both section types)

| Key | Section | Meaning | Evidence |
|---|---|---|---|
| `idOfBattle` / `IdOfBattle` (repeated, mixed case) | `[Campaign]` | ids of the battles composing this campaign entry | case varies within the same file (`idOfBattle` and `IdOfBattle` both appear) — `IniDoc`'s case-insensitive key lookup (`assets/ini.h`) handles this without special-casing |
| `ShortDescription` | both | menu-list label | e.g. `Campaign 1`, `1st Manassas` |
| `FullDescription` (repeated) | both | wrapped multi-line blurb, joined like `.SCF`'s `description`/`text` | e.g. a several-paragraph historical summary for `b_id_Manassa1` |
| `DataFile` | `[Battle]` | a `.scn` filename (not `.NSC` — a different, unexamined format/naming convention from this stage's `SCENARIO/*.NSC` files) | e.g. `manassa1.scn` |
| `Directory` | `[Battle]` | subdirectory the battle's assets live in | e.g. `manassa1` |
| `idOfBattle` | `[Battle]` | this battle's own id, referenced by `[Campaign]` sections' `IdOfBattle` lists | e.g. `b_id_Manassa1` |
| `StartDate` | `[Battle]` | human-readable date string | e.g. `July 21, 1861` — not the `.SCF` 0-based numeric encoding (scf.md); this is free text |

**Open questions:** the relationship between `Data.dat`'s `DataFile`/`Directory` keys and the `iso/CWG2DATA/SCENARIO/*.NSC` layout actually parsed by `cwg2_gamedata` was not established — they may point at an older or alternate on-disk layout not present in this repo's `iso/` capture (`.scn` files were not found anywhere in the corpus). Left for Stage 3+ if `Data.dat` becomes load-bearing for the front-end menu.

**Status:** parsed ✓ (as generic INI; section/key structure fully enumerated), semantics: partial (keys are named and understood; the `.scn`/`Directory` link to the rest of the data tree is unresolved).
