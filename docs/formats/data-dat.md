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
| `DataFile` | `[Battle]` | a `.scn` filename — **resolved Stage 3:** the binary scenario **container** (SCENARIO.C family), a different format from the `.NSC` text manifests, and the *only* loader the campaign flow uses to start a battle | e.g. `manassa1.scn`; see "The `.scn` question — resolved," below |
| `Directory` | `[Battle]` | subdirectory the battle's assets live in | e.g. `manassa1` |
| `idOfBattle` | `[Battle]` | this battle's own id, referenced by `[Campaign]` sections' `IdOfBattle` lists | e.g. `b_id_Manassa1` |
| `StartDate` | `[Battle]` | human-readable date string | e.g. `July 21, 1861` — not the `.SCF` 0-based numeric encoding (scf.md); this is free text |

## The `.scn` question — resolved (Stage 3, formalized from re/notes/campaign.md, Task 18)

`Data.dat` is read by `loader_ReadDataDat` (`Cwg2.exe` `0047f660`, Parse.c) into the battle/campaign tables (`g_CampaignBattleInfo` `005244b0`; the original `campaign_battle_info` symbol survives in asserts). The `DataFile` value is the battle's **binary scenario container**: `campaign_SelectBattle` (`00480210`) / `campaign_FindBattleById` (`004803e0`) map a battle id/stem to `scenario\<DataFile>`, and the campaign flow loads the battle **only** through the binary container reader `save_ReadScnFile` (`0041e500`, SCENARIO.C; via `0042c4a0`) — never through the `.NSC` text family. The container format (writer `save_WriteScnFile` `0041e200`): 0xd8 header + 0x94 section-offset directory + per-table sections, version magic **9999 = scenario / 0x1381 = saved game**; the same container carries `camp%04d.sav`/`modm%04d.sav` checkpoints and File-menu saves. So `Data.dat` is not pointing at an "older/alternate layout" — it drives the front-end New Game/campaign path, which runs on the binary `.scn` family, while the `iso/CWG2DATA/SCENARIO/*.NSC` text family is the scenario-editor/deltas layout this repo's Stage 2 loaders cover.

**Open questions:** where the `.scn` files physically live — none ship in the `iso/` capture; the campaign flow requires `scenario\<DataFile>` to exist (either the CD/install tree's `common\` layout per the install-path config `004a0c60`, or written by the in-game editor's "Saving scenario" mode of `0041e200`). Needs verification against a real install tree (re/notes/campaign.md, Stage 8 blocker-grade).

**Status:** parsed ✓ (as generic INI; section/key structure fully enumerated), semantics: full for the keys; the `.scn` format/consumer link is resolved (binary container, `0041e500`), with the on-disk provenance of the shipped `.scn` files still open.
