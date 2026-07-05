# .MRT — Campaign Overview Art

**Corpus:** 21 files in `CAMPAIGN/`. IFF `FORM`/`PBM ` image, not tab/INI text.
**Loader:** `cwg2::loadLbm` (`engine/src/assets/lbm.cpp`, Stage 1) — the same IFF-chunk decoder used for `.LBM` files; `LbmImage` is an alias for `IndexedImage` (`engine/src/assets/indexed_image.h`).

Despite the "database"-adjacent naming in `.CMP` (the `portrait` key points here — see cmp.md), `.MRT` is not a database and not a leader portrait. It is a full-screen indexed-color image: every one of the 21 shipped files opens with `FORM....PBM ` (confirmed via direct chunk inspection) and every one's `BMHD` chunk reports **640×480**, matching the game's expected campaign-map display resolution. `cwg2::loadLbm` parses `PBM ` (planar bitmap) the same way it parses `ILBM` (interleaved bitmap) — both are IFF image forms distinguished only by that four-byte form type, and the corpus test (`engine/tests/corpus_gamedata_test.cpp`, "corpus: campaigns") confirms all 21 decode successfully with `width > 0`.

There are 21 `.MRT` files for 17 campaigns (`.CMP`); all 17 `portrait` keys resolve, and 4 files are unreferenced by any `.CMP`: `DEFAULT.MRT`, `LOADSAVE.MRT` (plausibly generic UI backdrops — a default campaign-select image and a load/save-screen background), and `1864EAST.MRT`, `2NDSHENA.MRT` (plausibly art for a cut or unshipped campaign — "1864 Eastern Theater" and "2nd Shenandoah" name no existing `.CMP`). Not investigated further this stage.

**Status:** parsed ✓, semantics: full (structurally — it is a campaign-overview image, not a portrait or database; internal pixel/palette semantics inherited unchanged from the `.LBM`/PBM decoder documented in Stage 1).
