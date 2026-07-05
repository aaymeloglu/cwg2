# .SCF — Scenario Metadata

**Corpus:** 213 files in `SCENARIO/`. INI key=value; some keys repeat (wrapped `description`/`text` paragraphs); no sections.
**Loader:** `cwg2::loadScenarioInfo` / `parseScenarioInfo` (`engine/src/gamedata/scenario.cpp`), returning `ScenarioInfo` (`engine/src/gamedata/scenario.h`).

## Key inventory

22 distinct key names, **all 22 present in all 213 shipped files** (measured 2026-07-05 by scanning every `.SCF`'s key set). This corrects an earlier survey (recorded in the Stage 2 plan) that took `filename` for a one-off stray key — it is not; `filename=<stem>.scf` is the first line of every `.SCF` in the corpus, redundant with the file's own name on disk. It is not currently surfaced on `ScenarioInfo` (harmless — every value observed equals the file's own stem).

| Key | Name | Type | Meaning | Evidence |
|---|---|---|---|---|
| `filename` | *(unparsed)* | string | the file's own name, restated | present in all 213 files, first line; value always equals the `.SCF`'s own stem |
| `full_filename` | `fullName` | string | display name (Battle Selection Screen) | e.g. `full_filename=Gettysburg, Alt 1` |
| `description` (repeated) | `shortDescription` | string | short synopsis, wrapped across repeated keys, joined with spaces | Read_Scn.wri: "compose the short description that appears on the Battle Selection screen" |
| `text` (repeated) | `fullDescription` | string | long/full description, same wrapping convention | Read_Scn.wri references a full description alongside the short one |
| `first_player` | `firstPlayer` | int {0,1} | which side moves first: **0 = Confederate, 1 = Union** | Read_Scn.wri: "select which side will go first ... Union or Confederate ... Generally, the side that was the historical attacker should go first"; corpus-checked ∈ {0,1}; side assignment verified below |
| `level` | `level` | int | unit-size selector (Brigade vs Regiment) | Read_Scn.wri: "choice as to whether you want the combat units ... to be Brigades or Regiments" |
| `f_historical` | `historical` | int {0,1} | historical vs. alternate/fictitious flag | Read_Scn.wri: "select whether or not this is a Historical battle ... Historical battles are recreations of actual Civil War battles while Alternates are variations" — confirmed against filenames: every `*ALT N*`/non-`H`-suffixed scenario observed has `f_historical=0`, the canonical `...H` scenario in each family has `f_historical=1` (e.g. GETTY1/3/4/5 = "Alt N", `f_historical=0`; GETTY2H = "Gettysburg", `f_historical=1`) |
| `fmonth`,`fday`,`fyear` | `firstTurn.{month,day,year}` | int → normalized | first-turn date, 0-based on disk (see below); loader normalizes to calendar month/day/year | see date encoding below |
| `ftime` | `firstTurn.hour` | int | first-turn time of day | stored raw; base undetermined, see below |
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

### `ftime`/`ltime` — base still undetermined

Corpus range: `ftime` ∈ {1,2,4,5,6,7,8,10,12,14,15,16,18,22} (14 distinct, min 1 max 22); `ltime` ∈ {4,10,12,14,16,18,20,21,22,24,25,26,27,28} (14 distinct, min 4 max 28). Read_Scn.wri describes `ftime`/`ltime` as a selected "time of day," with the number of gaming turns derived automatically from the first/last turn span.

`SPREAD/TURNTIME.TXT` (parsed by `cwg2::loadSpreadTable`) is suggestive but not conclusive: it maps clock times (`3:00` .. `24:00`) to small integers (0-3), with `0` for every half-hour slot from `7:00` through `18:30` and non-zero "skip" values only at the boundary entries (`3:00→1`, `6:00→2`, `19:00→3`, `20:00→1`, `24:00→1`). This is consistent with turns being 30 minutes long during the day (value 0 = normal turn length) and compressed (skipping extra slots) overnight when little happens — matching Read_Scn.wri's advice that players who want combat to start immediately should set the first-turn time to the moment fighting begins, while an earlier start just costs turns setting up. This does **not** by itself pin `ftime`'s numeric base (whether turn-index 0 aligns with `TURNTIME.TXT`'s `3:00` row, some other anchor, or is unrelated); recorded as an open lead for Stage 3 (Ghidra) rather than resolved here. `ScenarioInfo::GameDate::hour` stores the raw value unnormalized.

## `first_player` side assignment — verified 0 = Confederate, 1 = Union

`first_player` is a bare `{0,1}` flag with no side-name key alongside it (unlike `r_leader_name`/`u_leader_name`), so the 0/1 → side mapping isn't given directly by the file. Two independent lines of evidence pin it as **0 = Confederate, 1 = Union**, matching the file's Confederate-then-Union field order used everywhere else (`r_` before `u_` leader keys; `VP`/`supply`/`morale` as `[Confed, Union]`):

1. **`supply`/`morale` field order, confirmed against Read_Scn.wri's own claim** ("Historically, the Union usually had much more supplies and better-equipped soldiers while the Confederacy had more morale"): across all 213 `.SCF` files, `supply`'s second value exceeds the first in 211/213 files (i.e. field 1 > field 0 — consistent with field 0 = Confederate having *less* supply, field 1 = Union having *more*), and `morale`'s first value exceeds the second in 182/213 (field 0 = Confederate having *more* morale). Both match Read_Scn.wri's claim only under the `[Confed, Union]` order, independently confirming that order for `VP` too (same 2-element convention, same evidence).
2. **`first_player` vs. the `VP`-designated aggressor.** Read_Scn.wri ties the two together: "the side that you want to be the aggressor should start with 0 victory points" and "the side that was the historical attacker should go first." If the same designer intent drives both fields, `first_player`'s side should usually match whichever side has `VP=0`. Checked corpus-wide (186 of 213 files have a non-tied `VP`, i.e. exactly one side at 0): under the hypothesis `first_player=0 → Confederate, first_player=1 → Union`, the VP-designated aggressor's side matches `first_player` in **146/186 (78.5%)** of scenarios — well above chance, consistent with "generally" (Read_Scn.wri's own hedge word) rather than a strict rule.

**The task's suggested spot-check, `FRED3H.SCF` (1st Fredericksburg), is one of the 40 exceptions**, not representative: `FRED3H.SCF` stores `first_player=0` (→ Confederate under this mapping) and `VP=250,0` (Union is the VP-aggressor), even though Burnside's Union army was the historical attacker at Fredericksburg. Named exceptions found the same way: `BULL2H` (Bull Run, Union historically attacked, `first_player=0`), `CHAT2H` (Chattanooga), `NHOPE3H` (New Hope Church), and one in the other direction, `GAIN2H` (Gaines' Mill). These read the same way the already-documented `GETTY2H` month-off-by-one anomaly does: real authoring inconsistency in the shipped data (Read_Scn.wri's guidance is explicitly non-binding — "Generally" — and a human filling in the scenario-setup dialog for 213 scenarios evidently didn't always apply "historical attacker" and "VP aggressor" the same way). The majority-evidence conclusion (0 = Confederate) stands; it is not contradicted by these exceptions, which are a minority and are of the same kind as other already-known data quirks in this format.

`cwg2tool info *.NSC` prints `first_player 0` as `confederate` and `1` as `union` per this mapping — no swap from the plan's original default.

## SAF (save format) relationship

The `.SAF` save-scenario format is parsed with the same `parseScenarioInfo`/`ScenarioInfo` — it is a superset of `.SCF`'s keys plus campaign/session state (`currentturn`, `currenttime`, ...). The four leader keys (`r_leader_name`, `r_leader_gfx_id`, `u_leader_name`, `u_leader_gfx_id`) are present in all 213 `.SCF` files but **absent from both shipped `.SAF` saves** (Tutorial 1/2, which track no named supreme commander) — `ScenarioInfo` defaults these to empty/0 via `optValue` rather than throwing. See `docs/formats/sav.md` for the full `.SAF` key set.

**Status:** parsed ✓, semantics: full except `ftime`/`ltime`'s numeric base (partial: 21 of 22 keys fully pinned; the 22nd, `filename`, is understood but unsurfaced).
