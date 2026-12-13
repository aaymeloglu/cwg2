# Stage 40 (campaign PR 2: army carryover) pins: shared brief

Andy, 2026-12-04: full campaigns including the Armory, as three PRs. PR 1 (playable campaigns, #188) is merged.
This is PR 2: the army carries between battles.

The PR 2 work, as agreed in the PR sequence:
- the org/leader merge;
- the battle-end write-back;
- growth;
- the leader heal;
- the hospital report (0x3d8);
- regeneration;
- the map-only load for battles 2+;
- the campaign database in the native save.

PR 3 is the Armory (0x3da). In PR 2 the flow passes straight through it: command 0 runs the reload.

Process of record: `CLAUDE.md`. One pass per function. Every claim cites addresses and is labelled
(bytes), (decomp), (corpus) or (inferred). Style: `re/export/stage39-evidence/pins-army.md`.

**Start from what is already pinned. Do not re-derive it.**
- `re/export/stage39-evidence/pins-army.md` §0 (findings 4–12), §2.2 (the live route), §5–§9. This is the architecture
  and the first-pass reading of every function below.
- `pins-flow.md` and `pins-screens.md` (0x3d8 and the screens).
- `pins-sweep.md`, for campaign-flag readers in battle code.

This round goes one level deeper: exact field lists, roll order, RNG draw order, rounding, and the port map. Where you
contradict a Stage 39 pin, give the bytes.

**Tools** (root checkout paths):
- `/Users/aaymeloglu/git/cwg2/re/export/stage15-evidence/disasm.py` (`disasm.py START [END|+len]`)
- `/Users/aaymeloglu/git/cwg2/re/export/decomp/`
- `/Users/aaymeloglu/git/cwg2/re/export/callgraph.txt`
- `/Users/aaymeloglu/git/cwg2/re/export/strings.txt`
- `re/export/stage38-evidence/rsrc_string.py` (string resources by id)
- `re/export/stage39-evidence/scan_ranges.py` (operand scans)
- The exe: `/Users/aaymeloglu/.wine-cwg2/drive_c/game/Cwg2.exe`

**Data:**
- `iso/CWG2DATA/` (SCENARIO, CAMPAIGN)
- `gamefiles/WIN95/`
- `re/dumps/` (recorded oracle dumps; use them where they cover a case)

**Port:**
- `engine/src/gamedata/roster.*` (OrgRecord, LeaderRecord, loaders)
- `engine/src/gamedata/game_set.*` (resolveRoster)
- `engine/src/rules/battle_state.*`, `rules/leader_replacement.*` (Stage 15 chain tiers)
- `rules/campaign_run.*` and `shell/campaign_flow.*` (PR 1)
- `shell/save_file.*` (save v6)
- the port's CRT rand (grep `rng_RandCrt` / `CrtRand`)

Andy declined oracle sessions for this arc. Rest on bytes, decomp, corpus and dumps. List any open question code
cannot settle, with what you tried.

**Ownership** (one owner pins each function; others cite the owner's file):
- `pins-writeback.md`: the battle-end side and its prerequisites.
  - `004adf70`, `004ae1d0`, `004ae0a0`.
  - The unit-delete call of `004ae1d0` (#172).
  - Every writer of unit `+0xd4`, the per-unit combat counter (#140).
  - The minted-leader flag `+0x98` (writer `00462f90`).
  - Leader `+0x94` and `+0x84/+0x88`.
  - Any reader of org `+0xe0/+0xe4` (pins-army issue draft 4).
- `pins-interlude.md`: between the result screen and the Armory.
  - `004ab480`: the heal roll `004acc40`, plus `004acac0` and `004ac990`; the vacancy fill `004ad5b0` as called from
    here; the report files.
  - The 0x3d8 screen: `ui_HospitalReportWndProc` 00401000 and `state_ReadHospitalReportFile` 004013b0, with its art,
    strings, layout and buttons.
  - `004aab80`, `004aae70`, `004ab0f0`, `004ab390`/`3e0`/`430`.
  - What `[0x4ec1d4]` is, and what "total turns < 30" reads.
- `pins-reload.md`: the next battle's load.
  - `004aa7d0`, `004ade90`, `004ad770`, `004adf00`, `004ad6b0`.
  - The relinks `004ade50`/`004adbf0`/`004addd0`/`004adc20`/`004adca0`.
  - `004ad4d0`.
  - `004acd00`/`004acd40`/`004ad320`/`0046c0f0`, and `004ad3b0`.
  - `004ae240`, `004b5660`.
  - `00449ba0` → `004057a0`, against the port's `00405080` load: what battle 2+ reads from the map and what it keeps.

**Every file ends with:**
- a port map (original → port function or file; what to reuse, naming the existing helper; what is new);
- the RNG draw order for its part;
- what the native save must hold;
- issue drafts for anything out of scope.

Do not commit. The coordinator commits the files together.

**Additional ownership (coordinator, after review):**
- `pins-reload.md` also owns the Armory pass-through.
  - Read `ui_WeaponsWndProc` 004cb650's create path and command 0.
  - Find anything the reload (`004aa7d0`), the merge or the regeneration reads that the window sets up. Likely
    candidates: weapon stock `[0x516f4c]`, funds `[0x7d0fa8]`, `[0x4fe538]`.
  - State what a PR 2 pass-through must still do, and what can wait for the PR 3 Armory.
- `pins-interlude.md` also owns the sequence against PR 1's code (`shell/campaign_flow.cpp`,
  `shell/screens/battle_screen.cpp`):
  - The choice path runs `004adf70`/`004ab480` after the pick (`0045a550`), not after the result screen.
  - The campaign-end path (exact EC/LC/WC) skips the write-back. Confirm it in the bytes.
  - A string-651 save is taken before the write-back, so a resume from it must run the write-back exactly once.
  - Say where each step hooks into PR 1's flow.
- Save compatibility: the file that writes the "native save must hold" section for its tables also says what loading
  a v6 save taken in battle 2+ (no org/leader tables) should do. Offer the options; it is Andy's ruling.
- **#140/#172 prior notes.** `pins-writeback.md` cites what `re/notes/` and the Stage 31–38 evidence already pin for
  unit `+0xd4` and `004ae1d0`, and reads only what is new.
- **Executable evidence.** Each file names what the corpus can check executably; the model is
  `stage39-evidence/army_corpus.py`'s KernH → McDl merge counts. Write the scripts into this directory. A corpus check
  of that kind becomes the fidelity review for its behaviour.
- Run everything in the foreground.
