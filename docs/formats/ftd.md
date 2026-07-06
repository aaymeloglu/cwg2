# .FTD — Full Battle/Campaign Text

**Corpus:** 230 files (213 in `SCENARIO/` + 17 in `CAMPAIGN/`). Plain freeform text, not tab/INI structured — one per scenario and one per campaign, matching `.SCF`'s `text` key (scf.md) and `.CMP`'s `text` key (cmp.md) respectively.
**Loader:** none in `cwg2_gamedata` (Stage 2 scope was structured formats) — and, confirmed Stage 3, none in the original engine either: `Cwg2.exe` reads a `.FTD` as one raw blob, no field parser (see "Engine consumption" below).

## Structure

A title line, then one or more paragraphs. Line endings mix a plain `\r\n` terminator with runs of extra bare `\r` characters before it — e.g. `SAVAGE5.FTD` begins `Battle of Savage's Station, Alternate 5\r\r\r\r\r\n\r\r\r\r\r\n     The Union sends more troops...`. Observed across a 50-file sample: **always** this "multiple `\r` then one `\r\n`" pattern, never a bare `\r\n` alone between paragraphs — likely an artifact of whatever word-processor or export tool produced these files (plausibly the same lineage as the CD's `.wri` (Word for Windows) editing docs), not investigated further. Paragraphs are otherwise ordinary prose: full battle narratives, strategic advice for each side, and (for the scenario-level files) the same historical framing summarized in `.SCF`'s short `description`.

## Engine consumption (Stage 3, `Cwg2.exe`)

The scenario `.FTD` (named by `.SCF`'s `text=` key, scf.md) is read by `loader_ReadFtdTextScenario` (`00471b30`): chdir to the scenario data dir, open, `fseek` to end for the size, allocate size+2, `fread` the **whole file as one blob**, NUL-terminate, store the pointer at scenario-info struct +0x82c. The campaign `.FTD` (`.CMP`'s `text` key, cmp.md) has a byte-for-byte sibling for the campaign dir, `loader_ReadFtdTextCampaign` (`00471a30`, `fgetc` loop, same blob-and-pointer contract). Both are invoked eagerly from the `.SCF` parse (`00471f80`, on the `text=` key) and lazily from the battle/campaign description screen (`00449550`), which paginates the blob for display (`004d63b0`).

No byte of the content is interpreted beyond NUL termination — **the engine has no field-level reader for `.FTD` by design**, and the multi-`\r` runs are passed straight through to the text renderer (where they surface as blank line spacing). This settles the *engine* side of the line-ending question: the pattern carries no game meaning.

**Open questions:** the exact tool/encoding that produced the multi-`\r` line-ending pattern (an authoring-pipeline artifact; the engine, per above, ignores it); whether the count of leading `\r`s (2 vs. 4 vs. 5, observed in different files) carries meaning for the original authoring tool — for the game it demonstrably does not.

**Status:** parsed ✓ (as raw bytes; no field-level structure to parse), semantics: structural (freeform text, not a tabular/key-value format); engine consumption pinned (raw-blob readers `00471b30`/`00471a30`).
