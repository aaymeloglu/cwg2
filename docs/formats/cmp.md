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
| `End_battle_text` | ignored | string | unused by the original | The battle table selects the message file. |

## The misleading key names

Both `database` and `portrait` are true, confirmed findings from this stage's corpus check, not guesses: every one of the 17 `.CMP` files' `database` value is a `.BTL` filename and every `portrait` value is a `.MRT` filename (`engine/tests/corpus_gamedata_test.cpp`, "corpus: campaigns"). Neither key name describes its target's actual role — `database` doesn't hold a database, and `portrait` doesn't hold a portrait (or even a portrait id; it's a filename, and the target is a full-screen campaign-overview image, not a face). `CampaignInfo` keeps the original field names (`database`, `portrait`) to match the file format rather than renaming them to their true roles, per this stage's naming convention (surface names follow the source key, semantics documented separately).

## End-battle messages

The engine derives the text filename from the `.BTL` name in `database`.
The `End_battle_text` key has no reader. Sixteen shipped files are empty.
`63_TENN.TXT` has two tab-separated ID and text rows, but every shipped
outcome uses 99999 and skips the message. See [the battle table](btl.md).
