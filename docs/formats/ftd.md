# .FTD — Full Battle/Campaign Text

**Corpus:** 230 files (213 in `SCENARIO/` + 17 in `CAMPAIGN/`). Plain freeform text, not tab/INI structured — one per scenario and one per campaign, matching `.SCF`'s `text` key (scf.md) and `.CMP`'s `text` key (cmp.md) respectively.
**Loader:** none yet (Stage 2 scope was structured formats; `.FTD` is read as raw text, not parsed by `cwg2_gamedata`).

## Structure

A title line, then one or more paragraphs. Line endings mix a plain `\r\n` terminator with runs of extra bare `\r` characters before it — e.g. `SAVAGE5.FTD` begins `Battle of Savage's Station, Alternate 5\r\r\r\r\r\n\r\r\r\r\r\n     The Union sends more troops...`. Observed across a 50-file sample: **always** this "multiple `\r` then one `\r\n`" pattern, never a bare `\r\n` alone between paragraphs — likely an artifact of whatever word-processor or export tool produced these files (plausibly the same lineage as the CD's `.wri` (Word for Windows) editing docs), not investigated further. Paragraphs are otherwise ordinary prose: full battle narratives, strategic advice for each side, and (for the scenario-level files) the same historical framing summarized in `.SCF`'s short `description`.

**Open questions:** the exact tool/encoding that produced the multi-`\r` line-ending pattern; whether the count of leading `\r`s (2 vs. 4 vs. 5, observed in different files) carries meaning (e.g. paragraph-style/indent level) or is incidental.

**Status:** parsed ✓ (as raw bytes; no field-level structure to parse), semantics: structural (freeform text, not a tabular/key-value format).
