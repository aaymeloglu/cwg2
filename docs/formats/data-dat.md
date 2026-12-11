# Data.dat — Battle/Campaign Launcher Manifest

**Corpus:** 1 file, `gamefiles/WIN95/Data.dat` (outside `iso/CWG2DATA/` — it ships alongside the executable, not in the data tree). INI key=value with sections; 2 `[Campaign]` sections and 20 `[Battle]` sections.
**Loader:** `cwg2::loadIni` (generic; no dedicated typed struct this stage).

It lists battle and campaign entries with a short/full description, each battle pointing at a `.scn` file plus a directory, not at the `iso/CWG2DATA/SCENARIO/*.NSC` layout this stage's loaders otherwise cover. The live `.CMP` campaigns never read it ("The `.scn` question" below). It was not more deeply integrated with `cwg2_gamedata` this stage; the corpus test (`engine/tests/corpus_gamedata_test.cpp`, "corpus: saves and Data.dat parse") only asserts the section counts.

## Keys (both section types)

| Key | Section | Meaning | Evidence |
|---|---|---|---|
| `idOfBattle` / `IdOfBattle` (repeated, mixed case) | `[Campaign]` | ids of the battles composing this campaign entry | case varies within the same file (`idOfBattle` and `IdOfBattle` both appear) — `IniDoc`'s case-insensitive key lookup (`assets/ini.h`) handles this without special-casing |
| `ShortDescription` | both | menu-list label | e.g. `Campaign 1`, `1st Manassas` |
| `FullDescription` (repeated) | both | separate strings in file order (0047f660 campaign array at 0052450c, 0047fcb0 battle case 5) | e.g. a several-paragraph historical summary for `b_id_Manassa1` |
| `DataFile` | `[Battle]` | a `.scn` filename — the binary scenario **container** (SCENARIO.C family), a different format from the `.NSC` text manifests. The live `.CMP` flow never loads it | e.g. `manassa1.scn`; see "The `.scn` question — resolved," below |
| `Directory` | `[Battle]` | subdirectory the battle's assets live in | e.g. `manassa1` |
| `idOfBattle` | `[Battle]` | this battle's own id, referenced by `[Campaign]` sections' `IdOfBattle` lists | e.g. `b_id_Manassa1` |
| `StartDate` | `[Battle]` | human-readable date string | e.g. `July 21, 1861` — not the `.SCF` 0-based numeric encoding (scf.md); this is free text |

## The `.scn` question — resolved (Stage 3, formalized from re/notes/campaign.md, Task 18)

`Data.dat` is read once at startup by `loader_ReadDataDat` (`Cwg2.exe` `0047f660`, Parse.c; called from `main_WinMain` at `43480d`) into the battle/campaign tables (`g_CampaignBattleInfo` `005244b0`; the original `campaign_battle_info` symbol survives in asserts). The `DataFile` value is the battle's **binary scenario container**: `campaign_SelectBattle` (`00480210`) / `campaign_FindBattleById` (`004803e0`) map a battle id/stem to `scenario\<DataFile>`, and `0042c4a0` loads it through the binary container reader `save_ReadScnFile` (`0041e500`, SCENARIO.C; `42c4c5`). The container format (writer `save_WriteScnFile` `0041e200`): 0xd8 header + 0x94 section-offset directory + per-table sections, version magic **9999 = scenario / 0x1381 = saved game**; the same container carries `camp%04d.sav`/`modm%04d.sav` checkpoints and File-menu saves, which `save_LoadGameBinary` (`0049e070`, `49e08f`) still reads.

**This is not the live campaign path** (Stage 39; `re/export/stage39-evidence/pins-flow.md` G1 and headline 1, §1.4; [re/notes/campaign.md](../../re/notes/campaign.md) "The campaign flow"). A `.CMP` campaign loads every battle through the `.NSC` text family: battle 1 through `loader_ReadNscScenario` (`00405080`), later battles through `loader_ReloadRosterDatabase` (`004aa7d0`) and then `004057a0` for the map. Neither `Data.dat` nor `save_ReadScnFile` is on that path. `0042c4a0` is called only from `00459790` (`45984b`, behind the never-entered 0x3d9 screen), the modem `004582b0` (`45839a`) and `004ddca0` (`4ddcff`, reached from the 0x3e0 wndproc and the modem), none of them on the `.CMP` flow (pins-flow §1.4). The `Data.dat` campaign family's own carryover and autosave sit behind `campaign_IsCampaignGame` (`00486960`: `g_GameType` 10..15, `486960..486971`), a value no code produces.

**Where the `.scn` files live — answered (Stage 39, campaign.md "Open questions"):** none ship, and nothing on the live path needs one. No `.scn` is in the `iso/` capture or `gamefiles/`, and no `DataFile` stem in `Data.dat` names a battle of any shipped `.BTL` (checked again Stage 48: the 20 stems match no `.BTL` token). The live `.CMP` flow reads `<stem>.nsc` and the `.org/.ldr/.udt/.scf` parts, which ship for every battle. Whether the CD layout (`common\` tree, install-path config `004a0c60`) or the editor ("Saving scenario" mode of `0041e200`) produced the `.scn` files does not matter to the `.CMP` flow.

**Status:** parsed ✓ (as generic INI; section/key structure fully enumerated), semantics: full for the keys; the `.scn` format/consumer link is resolved (binary container, `0041e500`, off the live `.CMP` flow, also used by binary saves); no `.scn` ships, and the live `.CMP` flow needs none.
