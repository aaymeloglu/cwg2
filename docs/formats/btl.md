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
| 2,4,6,8,10 | `outcome[i].value` | string | **resolved Stage 3:** an id into the campaign's `End_battle_text` `.TXT` (the `id\ttext` table named by `.CMP`'s `End_battle_text` key, cmp.md); **`99999` = no end-battle text**. Shipped campaigns almost never populate it — hence the all-`99999` corpus | `Cwg2.exe` `004a6590` reads the token after each `next` stem; the victory-screen advance (`0042d020`, Pc_gener.c) shows the matching `.TXT` row in dialog 0x66 via `campaign_ReadEndBattleText` (`004aa330`, `"%s.txt"`) when the value ≠ 99999. `63_TENN.TXT`'s two real rows (cmp.md) are the one shipped use of the mechanism |

Rows beginning with `#BattleN` are **not** merely skipped comments — they are the reader's **seek markers**: the engine seeks `"#Battle%d"` for the current battle number before matching a row (see "Engine consumption" below). The parser keeps them: `BattleTable::markers` holds each marker's text and the index of the first data row below it, in file order, and each `BattleRow::section` is the `N` of the marker above it. The advance (`rules/campaign_run.cpp`, `advanceCampaign`) seeks the marker and scans the rows below it to the end of the file, as the original does.

## Corpus-verified quirks

- **`EC` sentinel:** "End Campaign" — a `next` value meaning this outcome ends the campaign rather than branching to another battle. Treated identically to the `99999` value-column sentinel: both mean "no further reference to resolve."
- **Multi-scenario outcomes:** some `next` fields name more than one scenario separated by whitespace (e.g. `"Cross1 HarpFic1"`, `"3Vicks4 Chick3h "`) when an outcome forks by a condition beyond the simple 5-way major/minor/draw split. Each whitespace-separated token resolves independently against the `.NSC` stem set.
- **Vestigial legend block:** 13 of the 17 files end with a fixed, byte-identical 5-row block whose `current` field is blank and whose outcome values are bare digits `"1".."5"` (confirmed byte-identical across e.g. `62_EAST.BTL` and `WILDERN.BTL`) — not real branching data, and skipped by treating an empty `current` as the marker.
- **One dead end, corrected (#179):** `ALLWEST.BTL`'s `#Battle9` row `2Vicks5` has `EC Stones4` in its Union Major column, but `Stones4`'s only row is under `#Battle3`, so a Union player who wins that battle reaches a failed lookup at battle 10. The parser reads the cell as `EC 3Vicks5` (the `#Battle8` copy of the row), keyed on the file name, section, row, column and the shipped text (`re/notes/deviations.md` row 13).
- **Every path, walked (Stage 39):** `re/export/stage39-evidence/btl_walk.py --counts --fix179` walks every campaign from both sides over every outcome column; `engine/tests/campaign_corpus_test.cpp` pins its per-side state, choice and end counts and checks that every reached stem has its `.NSC`/`.SCF`/`.ORG`/`.LDR`/`.UDT`.
- **Resolvable outcomes, pinned:** after excluding blank-`current` legend rows, `EC`/empty `next` values, and splitting multi-scenario fields, **14,301 outcome tokens** resolve against the corpus's `.NSC` stem set, zero exceptions (`engine/tests/corpus_gamedata_test.cpp`, "corpus: campaigns").

## Engine consumption (Stage 3, formalized from re/notes/campaign.md, Task 18)

The `.BTL` (named by `.CMP`'s `database` key) is read at two points in the campaign flow:

- **`campaign_ReadBtlFirstBattle` (`004a6810`):** at campaign start (`004d72d0`), seeks the first `"#Battle"` marker and reads the opening battle's stem.
- **`campaign_ReadBtlNextBattle` (`004a6590`):** at the victory-screen advance (`0042d020`, Pc_gener.c). It seeks the `"#Battle%d"` marker for the current battle number, then scans rows for one whose field 0 case-insensitively prefix-matches the current battle stem (`g_CampaignCurrBattleName`), tab-tokenizes, and for outcome *i* (1..5, from `campaign_ComputeBattleOutcome` `00430da0`) takes token `(i−1)×2+1` as the `next` stem(s) and the following token as the `value`. A multi-token *value* field is side-picked via `g_CampaignSideFlag` (`loader_GetSubField` on space); a single token is `atoi`'d.
- **Caller-side handling (`0042d020`):** `value ≠ 99999` → `campaign_ReadEndBattleText` (`004aa330`) shows the campaign `.TXT` row; `next` = end sentinel → campaign-end phase 0x3db; multi-token `next` → the battle-choice screen (phase 0x3e3), side-dependent pick via `campaign_PickNextBattleName` (`004aa150`).
- **Stage 39 precision** (`re/export/stage39-evidence/pins-flow.md` §3): the marker is `"#Battle<max(1, n)>"` with `n` already incremented, compared over its own length; the row match is `_strnicmp(line, stem, strlen(stem))` (the row starts with the stem, any case) from the marker to EOF, not bounded by the next marker. `004aa150`: the player lost (side 0: column ≥ 4; side 1: column ≤ 2; a draw is won for both) → the first space token; won → a single token, or the second token when the first or second starts with `EC`, else the whole field. Then an exact `EC`/`LC`/`WC` ends the campaign and more than one token is the choice. The port: `rules/campaign_run.cpp`.

**The vestigial legend block is unreachable at runtime:** the reader only examines rows *after* seeking the current `"#Battle%d"` marker and stops at the first `current`-stem match, so the trailing blank-`current` legend rows (values `1`..`5` — which do line up with the 5 outcome codes, supporting the "authoring template/legend" reading) are never matched. "The engine ignores this block" is the documented answer.

## Open questions

- ~~The `99999` value in every real (non-legend) outcome's second column is unexplained~~ — **resolved Stage 3** (see the `value` row and "Engine consumption" above): an `End_battle_text` `.TXT` id, `99999` = none.
- What the vestigial 5-row legend block was for *at authoring time* (an editor artifact? a campaign-creation template?) is still not established — but it is confirmed dead data at runtime (never reached by the seek-then-match reader).

**Status:** parsed ✓, semantics: **full** — structure/branching (`current`, `next`, `EC`/multi-scenario quirks) from Stage 2, the `value` column and `#BattleN` marker semantics code-confirmed Stage 3 (`004a6590`/`004a6810`/`0042d020`).
