# .MPF — Map Metadata

**Corpus:** 213 files in `SCENARIO/`. INI key=value, 3 keys, no sections.
**Loader:** `cwg2::loadMapInfo` / `parseMapInfo` (`engine/src/gamedata/scenario.cpp`), returning `MapInfo` (`engine/src/gamedata/scenario.h`).

| Key | Name | Type | Meaning | Evidence |
|---|---|---|---|---|
| `xsize` | `xsize` | int | map width in hex columns | Read_Map.wri: "Our Editor supports maps as small as 25x20 hexes, up to 100x100 hexes"; drives `.MHX` row count (`xsize × ysize`, corpus-verified — see mhx.md) |
| `ysize` | `ysize` | int | map height in hex rows | same |
| `description` | `description` | string | overview-map title, shown over the Overview Map in-game | Read_Scn.wri: "Enter the name of the map in the 'Overview Map Title'; this is the title that will appear on top of the Overview Map in the game" |

## Size bounds vs. the editor's stated limits

Read_Map.wri states the editor supports 25×20 minimum, 100×100 maximum, but also instructs mapmakers to "define the map to be one hex larger than the finished product" because "some hexes on the right and bottom are unplayable" — so shipped maps can legitimately reach 101×101 relative to the documented 100×100 ceiling, and can be one hex under the stated 25×20 floor along either axis if the "finished" (playable) size is smaller still. Corpus check (`engine/tests/corpus_gamedata_test.cpp`, "corpus: every MPF parses with sane dimensions") asserts the loose bound observed in shipped data: `xsize` ∈ [20,101], `ysize` ∈ [19,101].

**Open questions:** none. Structural format, fully understood.

**Status:** parsed ✓, semantics: full (3 of 3 keys).
