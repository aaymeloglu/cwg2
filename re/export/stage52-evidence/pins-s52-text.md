# Stage 52, lane text: pins

Tool: `re/export/stage15-evidence/disasm.py` (root checkout) over `gamefiles/WIN95/Cwg2.exe`; decomp under
`re/export/decomp/`.

## 1. description= is strcat'd verbatim (#278)

Every reader of `description=` matches the 12 bytes `"description="` (`0x4ed990`) case-sensitively at column 0
(`repe cmpsb`, ecx 0xc) of an `fgets` line (`004ddee0`, 499 bytes) from a file opened `"rt"` (`0x4eb268`, so
CRLF arrives as LF). Two readers then append the rest of the line (`line + 12`) to the end of a buffer with no
separator and no trimming, and strip every `\n` (`util_StripChar 00475020(buf, 10)`):

| reader | file | buffer | cleared | strcat |
|---|---|---|---|---|
| `loader_ReadScfMetadata` `00471f80` | `.SCF`/`.SAF` | `+0x46` | `471fce` | `4720b2..472101` |
| `00471c30` (briefing re-read) | `.SCF`/`.CMP` | `+0x46` | `471c7e` | `471d62..` |
| `loader_ReadCmpCampaign` `004a6980` | `.CMP` | `+0xec` | `4a69e3` | `4a6b6a..4a6bbf` |

So the description is the raw values concatenated: leading and trailing spaces kept, no space added.
Shipped data depends on this:
- BULL2H.SCF: "...first major " + "battle..." and "...35,000 poo" + "rly-trained...", and a line of trailing
  spaces after "th America."
- BULLRUN.CMP: "...would change with the" + " Bull Run Campaign".

Corpus scan (all 213 .SCF, 17 .CMP, SAVEGAME): no `description` line in another case or with leading
whitespace; no lone CR; no 0x1A byte (which would end an "rt" read early), so bytes minus CR/LF is exact; the longest concatenation is 448 bytes, well under the 2000-byte buffer
(`+0x46..+0x816`). The port's case-insensitive, trimmed key match therefore picks the same lines.

Not changed (same port result on the corpus):
- `.SCF` `text=` (`00471f80` → `+0x816`), `.CMP` `text=` (`004a6980` → `+0xb0`) and `.MPF` `description=`
  (`loader_ReadMpfMapInfo` `004a08f0` `4a09e4..` → `+8`) are strcpy'd, so the last line wins, untrimmed. Every
  shipped file has one such line with no edge whitespace, so the port's `joined()` gives the same string.
- `End_battle_text=` has no reader: no `end_battle` (any case) anywhere in the bytes of `Cwg2.exe`.

## 2. Ending Time and Turn on the casualty report (#257)

Already pinned in `re/notes/state.md` (report table, Ending Time paragraph). Checked here:
- `430a6d cmp [0x5f3dc0], 0x3dc; 430a77 jne 430b93`: both the Turn row (y `0x15e`) and the Ending Time row
  (y `0x17c`) are skipped unless g_CurrentPhase is 0x3dc. The end-of-battle report 0x3d7 has neither, matching
  gameplay.md §11's capture (rows end at "Victory Points").
- `430a9f`: `ui_ComputeTotalTurns 00470410(start block 0x4ec1ac, end block 0x4ec1cc)`; `430aaf`:
  `004704a0(&block, total)` steps the start block `total − 1` times (`00470510`).
- `00470510`: slot `+0x18` += 1; at `[0x7d0cec]` (g_NumTurns) slot := 0, day += 1; when
  `monthDays[month] (0x4ed108) <= day` day := 1 (`47053f`), month += 1; past 11 month := 0, year += 1.
- Format (`430b0a..430b5d`): `"%s %d, %d"` (`0x4f10d0`) of month name `0x4ed018 + 0x14 × month` ("January"..
  "December"), day + 1, year `[0x4ed138 + 4 × yearIdx]` (1861..1865); then string 232
  `"Ending Time : %s on %s"` with the TURNTIME row text `0x7d0d10 + 0x14 × slot`.

Corpus (python simulation of `00470410` + `004704a0` over all 213 .SCF, TURNTIME 29 rows): the original's
total equals the port's `battleTurnCount` everywhere. The stepped last date equals the .SCF `l*` fields except
in 11 scenarios that cross a month end, which show one day later (the quirk, ported as is):
7PINES (June 1 → "June 2, 1862"), JONES1-5 (Sept 1 → "September 2, 1864"), STONES1-5 (Jan 2 → "January 3, 1863").
