# .BTL — Campaign Battle-Outcome Branching

**Corpus:** 17 files in `CAMPAIGN/`. Tab-separated, CRLF, header row + data rows, 11 canonical fields.
**Loader:** `cwg2::loadBattleTable` / `parseBattleTable` (`engine/src/gamedata/campaign.cpp`), returning `BattleTable` (`engine/src/gamedata/campaign.h`).

## Shape

The header row is fixed and validated verbatim against every shipped file:

```
Current Battle | Confed Major | CM text | Confed Minor | Cm text | Draw | Draw text | Union Minor | Um text | Union Major | UM text
```

i.e. one `current` battle column plus 5 outcome pairs (`next`, `value`) for the 5 possible battle results (decisive Confederate win, marginal Confederate win, draw, marginal Union win, decisive Union win) — `BattleRow::outcome` is a fixed 5-element array in that order.

| Field | Name | Type | Meaning | Evidence |
|---|---|---|---|---|
| 0 | `current` | string | the battle (scenario stem) this row branches from; blank on the vestigial legend rows (see below) | resolves against `.NSC` stems case-insensitively |
| 1,3,5,7,9 | `outcome[i].next` | string | the next battle's scenario stem, the `EC` ("End Campaign") sentinel, or (rarely) more than one stem separated by whitespace | see below |
| 2,4,6,8,10 | `outcome[i].value` | string | observed always `99999` in shipped branching rows; bare small integers (`"1".."5"`) on the vestigial legend rows | meaning of `99999` unresolved — see below |

Rows beginning with `#BattleN` (a comment) are skipped by the loader.

## Corpus-verified quirks

- **`EC` sentinel:** "End Campaign" — a `next` value meaning this outcome ends the campaign rather than branching to another battle. Treated identically to the `99999` value-column sentinel: both mean "no further reference to resolve."
- **Multi-scenario outcomes:** some `next` fields name more than one scenario separated by whitespace (e.g. `"Cross1 HarpFic1"`, `"3Vicks4 Chick3h "`) when an outcome forks by a condition beyond the simple 5-way major/minor/draw split. Each whitespace-separated token resolves independently against the `.NSC` stem set.
- **Vestigial legend block:** 13 of the 17 files end with a fixed, byte-identical 5-row block whose `current` field is blank and whose outcome values are bare digits `"1".."5"` (confirmed byte-identical across e.g. `62_EAST.BTL` and `WILDERN.BTL`) — not real branching data, and skipped by treating an empty `current` as the marker.
- **Resolvable outcomes, pinned:** after excluding blank-`current` legend rows, `EC`/empty `next` values, and splitting multi-scenario fields, **14,301 outcome tokens** resolve against the corpus's `.NSC` stem set, zero exceptions (`engine/tests/corpus_gamedata_test.cpp`, "corpus: campaigns").

## Open questions

- The `99999` value in every real (non-legend) outcome's second column is unexplained — every shipped branching row uses this exact constant, so it carries no per-row information in the current corpus (perhaps a designed-but-unused "victory point threshold" or "probability weight" field; the legend rows' `1`..`5` values hint at an intended small-integer domain that the shipped campaigns never populate).
- What the vestigial 5-row legend block was for (an editor artifact? a template left over from campaign creation?) is not established.

**Status:** parsed ✓, semantics: full for structure/branching (`current`, `next`, the `EC`/legend/multi-scenario quirks); the `value` column's meaning is open.
