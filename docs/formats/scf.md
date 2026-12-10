# .SCF — Scenario Metadata

**Corpus:** 213 files in `SCENARIO/`. INI key=value; `description` repeats (wrapped paragraphs; `text` does not — see its row); no sections.
**Loader:** `cwg2::loadScenarioInfo` / `parseScenarioInfo` (`engine/src/gamedata/scenario.cpp`), returning `ScenarioInfo` (`engine/src/gamedata/scenario.h`).

## Key inventory

22 distinct key names, **all 22 present in all 213 shipped files** (measured 2026-07-05 by scanning every `.SCF`'s key set). This corrects an earlier survey (recorded in the Stage 2 plan) that took `filename` for a one-off stray key — it is not; `filename=<stem>.scf` is the first line of every `.SCF` in the corpus, redundant with the file's own name on disk. It is not currently surfaced on `ScenarioInfo` (harmless — every value observed equals the file's own stem).

| Key | Name | Type | Meaning | Evidence |
|---|---|---|---|---|
| `filename` | *(unparsed)* | string | the file's own name, restated | present in all 213 files, first line; value always equals the `.SCF`'s own stem |
| `full_filename` | `fullName` | string | display name (Battle Selection Screen) | e.g. `full_filename=Gettysburg, Alt 1` |
| `description` (repeated) | `shortDescription` | string | short synopsis, wrapped across repeated keys; the lines are fixed-width chunks that split words, so they are concatenated verbatim (no separator, no trimming), as `00471f80` strcats them | Read_Scn.wri: "compose the short description that appears on the Battle Selection screen" |
| `text` | `fullDescription` | string | **corrected 2026-07-06:** not a wrapped in-file description — it is the **filename of the sibling `.FTD`** holding the long battle text (single-valued `text=<stem>.ftd` in all 213 files, measured; same convention as `.CMP`'s `text` key) | corpus scan 2026-07-06; `Cwg2.exe` `00471f80` copies the value to struct+0x816 and immediately reads that file whole via the `.FTD` blob reader `00471b30` (ftd.md) |
| `first_player` | `firstPlayer` | int {0,1} | which side moves first: **0 = Confederate, 1 = Union** | Read_Scn.wri: "select which side will go first ... Union or Confederate ... Generally, the side that was the historical attacker should go first"; corpus-checked ∈ {0,1}; side assignment verified below |
| `level` | `level` | int | unit-size selector (Brigade vs Regiment) | Read_Scn.wri: "choice as to whether you want the combat units ... to be Brigades or Regiments" |
| `f_historical` | `historical` | int {0,1} | historical vs. alternate/fictitious flag | Read_Scn.wri: "select whether or not this is a Historical battle ... Historical battles are recreations of actual Civil War battles while Alternates are variations" — confirmed against filenames: every `*ALT N*`/non-`H`-suffixed scenario observed has `f_historical=0`, the canonical `...H` scenario in each family has `f_historical=1` (e.g. GETTY1/3/4/5 = "Alt N", `f_historical=0`; GETTY2H = "Gettysburg", `f_historical=1`) |
| `fmonth`,`fday`,`fyear` | `firstTurn.{month,day,year}` | int → normalized | first-turn date, 0-based on disk (see below); loader normalizes to calendar month/day/year | see date encoding below |
| `ftime` | `firstTurn.hour` | int | first-turn time of day: **0-based row index into `SPREAD/TURNTIME.TXT`** (resolved Stage 3, see below) | `Cwg2.exe` `00471f80` (parse), `004717a0`/`00470f90` (editor provenance), `00405080` (consumption) |
| `lmonth`,`lday`,`lyear`,`ltime` | `lastTurn.*` | same as first* | last-turn date/time | same encoding |
| `supply` | `supply` | `[int,int]` | opening supply, per side (Confed, Union — see VP note) | Read_Scn.wri: "select the opening amounts of Supply, Morale and Victory Points for both sides" |
| `morale` | `morale` | `[int,int]` | opening morale, per side | same |
| `VP` | `vp` | `[int,int]` | opening victory points, per side | Read_Scn.wri: "the side that you want to be the aggressor should start with 0 victory points, while the defender has > 0" |
| `r_leader_name` | `rebLeaderName` | string | Confederate supreme commander's display name | Read_Scn.wri "Commanders" dialog; `r_` = rebel/Confederate throughout the corpus |
| `r_leader_gfx_id` | `rebLeaderGfxId` | int | Confederate commander's portrait/graphic id | paired with `r_leader_name` |
| `u_leader_name` | `unionLeaderName` | string | Union supreme commander's display name | `u_` = Union |
| `u_leader_gfx_id` | `unionLeaderGfxId` | int | Union commander's portrait/graphic id | paired with `u_leader_name` |

Corpus check (`engine/tests/corpus_gamedata_test.cpp`, "corpus: every SCF parses"): all 213 files parse; `fullName` non-empty; `firstPlayer` ∈ {0,1}; `firstTurn.year` ∈ [1861,1866]; `firstTurn.month` ∈ [1,12]; `firstTurn.day` ∈ [1,31]; `vp`/`supply`/`morale` each have exactly 2 elements.

## Date encoding — 0-based, verified corpus-wide

`fyear`/`lyear` are **offsets from 1861** (not the calendar year); `fmonth`/`fday` (and `lmonth`/`lday`) are **0-based** month and day. `ScenarioInfo`'s `GameDate` holds normalized values (month 1-12, day 1-31, real year); the raw-to-normalized transform is `+1` for month/day, `+1861` for year (`scenario.cpp`, `toYear`).

Evidence (all confirmed directly against the shipped files, 2026-07-05):

| Battle | Stored `fmonth`/`fday`/`fyear` | 0-based decode | Historical date |
|---|---|---|---|
| `BULL1.SCF`/`BULL2H.SCF` ("Bull Run") | `6`/`20`/`0` | July 21, 1861 | July 21, 1861 ✓ |
| `ANTI1.SCF`/`ANTI2H.SCF` ("Antietam") | `8`/`16`/`1` | Sept 17, 1862 | Sept 17, 1862 ✓ |
| `GETTY1.SCF` ("Gettysburg, Alt 1") | `6`/`0`/`2` | July 1, 1863 | July 1, 1863 ✓ |

`fday=0` (impossible under 1-based day numbering) and the exact match against three well-known historical dates across two different year offsets pin the encoding unambiguously.

### The GETTY2H anomaly — resolved

`GETTY2H.SCF` (`full_filename=Gettysburg`, `f_historical=1` — the canonical, non-alternate scenario for the whole battle) stores `fmonth=5`/`lmonth=5`, i.e. **June** under the 0-based decode — one month off from its four `GETTY1`/`GETTY3`/`GETTY4`/`GETTY5` ("Alt 1/3/4/5") siblings, which all correctly store `fmonth=6`/`lmonth=6` (July) for the same three-day battle (`fday=0`→`lday=2`, July 1–3, in every file including GETTY2H).

This does **not** indicate a different date encoding for this file: the Bull Run/Antietam/GETTY-Alt-N cross-checks above independently confirm the 0-based scheme corpus-wide, and GETTY2H's own day-of-month and year fields decode consistently (`fday=0`, `lday=2`, `fyear=lyear=2` → 1863, matching its siblings). The month field alone is off by one. This is best explained as an isolated data-entry error in the shipped `GETTY2H.SCF` — the designer(s) apparently mistyped the 0-based month for this one file when assembling the "definitive" historical scenario from its four alternates. The loader applies the same `+1` transform uniformly; the anomaly lives in the shipped data, not in decoding logic, and is not corrected (there is no principled way to know the "right" value was 6 rather than a genuine one-month scenario shift without external confirmation, though the battle's universal fame as a July event makes an authoring slip the overwhelmingly likely explanation).

### `ftime`/`ltime` — resolved (Stage 3, code-confirmed): 0-based row indices into `SPREAD/TURNTIME.TXT`

Corpus range: `ftime` ∈ {1,2,4,5,6,7,8,10,12,14,15,16,18,22} (14 distinct, min 1 max 22); `ltime` ∈ {4,10,12,14,16,18,20,21,22,24,25,26,27,28} (14 distinct, min 4 max 28). Read_Scn.wri describes `ftime`/`ltime` as a selected "time of day," with the number of gaming turns derived automatically from the first/last turn span.

**Answer (from `Cwg2.exe`):** both values are **0-based row indices into `SPREAD/TURNTIME.TXT`**, the 29-row daily turn schedule. Evidence chain:

- **Parse:** `loader_ReadScfMetadata` (`00471f80`) reads both keys with plain `_atoi` (decimal — no hex/base-16 parsing anywhere in the chain) into the scenario-info struct (`ftime` @ struct+0x86c, `ltime` @ +0x88c; the live instance sits at `g_CurrentSaveStem` `004eb958`). `TURNTIME.TXT` itself is loaded by `loader_ReadTurnTimeTable` (`00470580`, also `_atoi`/decimal) into a 0x14-byte-per-row array at `007d0d10` — each row stores the time *string* (e.g. `"7:30"`), its own 0-based row index (@+0xc, stamped by the loader's row counter), and the second column's int (@+0x10); row count 29 → `g_NumTurns` (`007d0cec`).
- **Provenance (why the shipped values are 0-based):** the scenario editor's first/last-turn-time comboboxes are filled 1:1 from the table rows in file order (`004717a0`, CB_ADDSTRING of each row's time string, no extra items) and the OK handler copies the row at CB_GETCURSEL — including its 0-based index field, which is what lands in `ftime`/`ltime` — back into the struct (`00470f90`). Corpus ranges fit indices 0..28 exactly: `ltime`'s max of 28 is the last row (`24:00`) of the 29-row table.
- **Consumption:** at scenario load the running clock slot `g_TurnScheduleIndex` (`005e0624`) is seeded `ftime − 1` (`00405080`, `004057a0`; consistent with a pre-increment at first turn start — the editor's fresh-scenario init seeds it to `ftime` directly, `00470e70`) and rotated `(i+1) % g_NumTurns` per turn (`004bf710`, `004c4050`). The title-bar date/time line prints TURNTIME row `[g_TurnScheduleIndex]`'s time string (`ai_FormatGameDate` `004c4860`). Total battle length in turns = `(ltime − ftime) + daySpan × g_NumTurns + 1` (`00470410`; consumed by the end-of-battle check `004c0750` and duplicated, with a 364-vs-365 days-per-year discrepancy, in the editor's validation `004702d0` — "The last turn is before the first").
- **`TURNTIME.TXT` second-column correction:** the earlier "turn-skip count" reading is wrong. The turn advance reads row+0x10 and values 1–3 trigger a time-of-day **audio cue** at turn start (`004bf710` @`004bfd0e` region: `1|2|3 → audio_StartSample`); night compression is expressed by the row *spacing* itself (`3:00 → 6:00 → half-hour steps → 19:00 → 20:00 → 24:00`), not by any per-row skip value.

`ScenarioInfo::GameDate::hour` stores the raw value unnormalized (correct — it is an index, not an hour; a port-side rename to `turnTimeIndex` would better match the semantics).

## `first_player` side assignment — verified 0 = Confederate, 1 = Union (code-confirmed Stage 3)

`first_player` is a bare `{0,1}` flag with no side-name key alongside it (unlike `r_leader_name`/`u_leader_name`), so the 0/1 → side mapping isn't given directly by the file. Two independent lines of evidence pin it as **0 = Confederate, 1 = Union**, matching the file's Confederate-then-Union field order used everywhere else (`r_` before `u_` leader keys; `VP`/`supply`/`morale` as `[Confed, Union]`):

1. **`supply`/`morale` field order, confirmed against Read_Scn.wri's own claim** ("Historically, the Union usually had much more supplies and better-equipped soldiers while the Confederacy had more morale"): across all 213 `.SCF` files, `supply`'s second value exceeds the first in 211/213 files (i.e. field 1 > field 0 — consistent with field 0 = Confederate having *less* supply, field 1 = Union having *more*), and `morale`'s first value exceeds the second in 182/213 (field 0 = Confederate having *more* morale). Both match Read_Scn.wri's claim only under the `[Confed, Union]` order, independently confirming that order for `VP` too (same 2-element convention, same evidence).
2. **`first_player` vs. the `VP`-designated aggressor.** Read_Scn.wri ties the two together: "the side that you want to be the aggressor should start with 0 victory points" and "the side that was the historical attacker should go first." If the same designer intent drives both fields, `first_player`'s side should usually match whichever side has `VP=0`. Checked corpus-wide (186 of 213 files have a non-tied `VP`, i.e. exactly one side at 0): under the hypothesis `first_player=0 → Confederate, first_player=1 → Union`, the VP-designated aggressor's side matches `first_player` in **146/186 (78.5%)** of scenarios — well above chance, consistent with "generally" (Read_Scn.wri's own hedge word) rather than a strict rule.

**The task's suggested spot-check, `FRED3H.SCF` (1st Fredericksburg), is one of the 40 exceptions**, not representative: `FRED3H.SCF` stores `first_player=0` (→ Confederate under this mapping) and `VP=250,0` (Union is the VP-aggressor), even though Burnside's Union army was the historical attacker at Fredericksburg. Named exceptions found the same way: `BULL2H` (Bull Run, Union historically attacked, `first_player=0`), `CHAT2H` (Chattanooga), `NHOPE3H` (New Hope Church), and one in the other direction, `GAIN2H` (Gaines' Mill). These read the same way the already-documented `GETTY2H` month-off-by-one anomaly does: real authoring inconsistency in the shipped data (Read_Scn.wri's guidance is explicitly non-binding — "Generally" — and a human filling in the scenario-setup dialog for 213 scenarios evidently didn't always apply "historical attacker" and "VP aggressor" the same way). The majority-evidence conclusion (0 = Confederate) stands; it is not contradicted by these exceptions, which are a minority and are of the same kind as other already-known data quirks in this format.

### Stage 3 (Ghidra) confirmation — the statistical pin is now code-confirmed

Traced in `Cwg2.exe` (2026-07-06):

- **Consumer:** `loader_ReadScfMetadata` (`00471f80`) stores `first_player` at scenario-info struct +0x830 (live global `004ec188`). At scenario load, `loader_ReadNscScenario` (`00405080`, also the reload path `004057a0`) seeds **`g_CurrentPlayer` (`005f3164`) = `first_player`** — the side that moves first. The turn driver `state_AdvanceTurnCampaign` (`004bf710`) then re-seeds `g_CurrentPlayer = first_player` at each new turn's first half-phase (0x3a0) and flips to `!first_player` for the second half-phase (0x3a1) — so `first_player`'s side plays the first half of *every* turn, not just turn 1.
- **Side mapping (player 0 = Confederate):** the battle report writer `state_FormatBattleReport` (`00401c40`) prints the header `"Confederate Victory Points  Union Victory Points"` directly over the side-indexed VP pair (`004ed180`, `004ed184`) in that order — pinning index 0 = Confederate at code level. Consistently, the battle-outcome scorer (`00430da0`) computes the outcome from the side-0/side-1 battle-VP ratio (`007d0fb0`/`007d0fb4`, side-0-favoring ratio → outcome 1 = decisive Confederate win, matching `.BTL`'s Confed-major-first column order, btl.md) and accumulates side 0 into `004ed180`; the title bar (`ai_FormatGameDate` `004c4860`) shows player 0 with `supply[0]`/`morale[0]` — the pair order already corpus-pinned as `[Confed, Union]` above.
- The scenario editor writes the flag from a two-radio-button group (`00470f90`: `first_player = (radio 0x43c checked ? 0 : 1)`), consistent with a Confederate/Union radio pair in the resource script.

`cwg2tool info *.NSC` prints `first_player 0` as `confederate` and `1` as `union` per this mapping — no swap from the plan's original default.

### Date-encoding cross-check (Stage 3)

The 0-based `fmonth`/`fday`/`fyear` encoding verified corpus-wide above is also 0-based *by construction*: the scenario editor stores each of the six date fields as the raw `CB_GETCURSEL` (0-based combobox selection index) of its month/day/year dropdown (`00470f90`, `004ec1ac`.. block), and the loader `_atoi`s them back with no offset (`00471f80`). The `+1`/`+1861` normalization lives entirely in display code (e.g. `ai_FormatGameDate` `004c4860`: month-name table indexed by raw month, `day + 1` printed).

## SAF (save format) relationship

The `.SAF` save-scenario format is parsed with the same `parseScenarioInfo`/`ScenarioInfo` — it is a superset of `.SCF`'s keys plus campaign/session state (`currentturn`, `currenttime`, ...). The four leader keys (`r_leader_name`, `r_leader_gfx_id`, `u_leader_name`, `u_leader_gfx_id`) are present in all 213 `.SCF` files but **absent from both shipped `.SAF` saves** (Tutorial 1/2, which track no named supreme commander) — `ScenarioInfo` defaults these to empty/0 via `optValue` rather than throwing. See `docs/formats/sav.md` for the full `.SAF` key set.

**Status:** parsed ✓, semantics: **full** (22 of 22 keys: `ftime`/`ltime` resolved Stage 3 as 0-based `TURNTIME.TXT` row indices, `first_player` upgraded to code-confirmed; `filename` remains understood-but-unsurfaced on `ScenarioInfo`).
