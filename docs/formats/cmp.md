# .CMP — Campaign Metadata

**Corpus:** 17 files in `CAMPAIGN/`. INI key=value; `description` repeats (wrapped paragraph), no sections.
**Loader:** `cwg2::loadCampaignInfo` / `parseCampaignInfo` (`engine/src/gamedata/campaign.cpp`), returning `CampaignInfo` (`engine/src/gamedata/campaign.h`).

| Key | Name | Type | Meaning | Evidence |
|---|---|---|---|---|
| `campaign` | `fileName` | string | the file's own name, restated (same convention as `.SCF`'s `filename` key) | present in all 17 files |
| `fullname` | `fullName` | string | campaign display name | corpus-checked non-empty |
| `database` | `database` | string | **misleadingly named** — points at the sibling `.BTL` (branch/outcome table), not a "database" in any generic sense | resolves to a real sibling file in all 17 campaigns (`fs::exists` corpus-checked) |
| `portrait` | `portrait` | string | **misleadingly named** — points at the sibling `.MRT` (the campaign's overview-map image), not a leader portrait id (the numeric portrait-id convention used elsewhere in the corpus, e.g. `r_leader_gfx_id`) | resolves to a real sibling file in all 17 campaigns; see mrt.md — `.MRT` is a 640×480 IFF PBM image, structurally unrelated to leader portraits |
| `r_leader_name` | `rebLeaderName` | string | Confederate supreme commander's name for the campaign | same convention as `.SCF` |
| `r_leader_gfx_id` | `rebLeaderGfxId` | int | Confederate commander's portrait/graphic id | same convention as `.SCF` |
| `u_leader_name` | `unionLeaderName` | string | Union supreme commander's name | same convention as `.SCF` |
| `u_leader_gfx_id` | `unionLeaderGfxId` | int | Union commander's portrait/graphic id | same convention as `.SCF` |
| `description` (repeated) | `description` | string | campaign synopsis, wrapped; concatenated verbatim (`004a6980` strcats each line) | same convention as `.SCF`'s `description` |
| `text` | `text` | string | single value in shipped data — points at the sibling `.FTD` (long-form campaign text) | see ftd.md |
| `End_battle_text` | `endBattleText` | string | points at a sibling `.TXT` in `CAMPAIGN/` | see below — **not always empty** |

## The misleading key names

Both `database` and `portrait` are true, confirmed findings from this stage's corpus check, not guesses: every one of the 17 `.CMP` files' `database` value is a `.BTL` filename and every `portrait` value is a `.MRT` filename (`engine/tests/corpus_gamedata_test.cpp`, "corpus: campaigns"). Neither key name describes its target's actual role — `database` doesn't hold a database, and `portrait` doesn't hold a portrait (or even a portrait id; it's a filename, and the target is a full-screen campaign-overview image, not a face). `CampaignInfo` keeps the original field names (`database`, `portrait`) to match the file format rather than renaming them to their true roles, per this stage's naming convention (surface names follow the source key, semantics documented separately).

## `CAMPAIGN/*.TXT` is not always empty

The Stage 2 plan's measured facts recorded all 17 `CAMPAIGN/*.TXT` files (the `End_battle_text` targets) as empty placeholders. This is **true for 16 of the 17**, but `63_TENN.TXT` (646 bytes) is a genuine exception: two tab-separated `id\ttext` rows of end-of-campaign flavor text, e.g. row `1001`: `"You have performed far worse than General Braxton Bragg, the historical army commander..."`. The other 16 campaigns' `.TXT` targets are confirmed empty. `CampaignInfo::endBattleText` parses whichever is present (empty string for the 16, joined text for `63_TENN`) — no special-casing needed since `IniDoc::joined` on an empty file naturally yields an empty string.

**Status:** parsed ✓, semantics: full (11 of 11 keys, including the two misleadingly-named ones and the one non-empty `End_battle_text` target).
