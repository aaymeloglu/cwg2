# Stage 48 pins, notes lane (#250)

All facts are (bytes) from `gamefiles/WIN95/Cwg2.exe`, read with `re/export/stage15-evidence/disasm.py`,
`re/export/stage39-evidence/va.py` and `re/export/stage39-evidence/string_slot.py`, unless marked otherwise.
`xref_abs32.py LO HI` (this directory) lists every code-section instruction whose absolute operand falls in
`[LO, HI)`.

## 1. The report painter `004306e0(target, outcome)`

Callers: the 0x3dc wndproc `0042cdd0` (`004306e0(g_FrameBuffer, 0)` after `BeginPaint`) and the 0x3d7 wndproc
`0042d020` (`004306e0(target, [0x5023a0])`), `WM_PAINT` (decomp).

Fonts (arg 2 of the text helper `004d5760`, a struct with glyph width at `+0`, height at `+4`): 0x3dc
`[0x5f4128]`/`[0x5f4144]`, otherwise `[0x5f2904]`/`[0x5e05fc]` (`4306ff..43071f`).

Labels: `004d5760(str, font, target, x, y, 0, 0)`. Values: `00430d00(target, conf, union, 0x181, y, 0x1b3, y, font)`.
Slot = (addr − `0x5e0ab0`)/4; id from `0041a570`'s `push slot; push id; call 0x41cb10` pairs.

| y | label addr | slot → id | text | value read | read at |
|---|---|---|---|---|---|
| `0x64` x `0x16f` | `5e0e24` | 221 → 221 | Conf. | — | `430730` |
| `0x64` x `0x1a5` | `5e0e28` | 222 → 222 | Union | — | `430747` |
| `0x82` | `5e0e2c` | 223 → 223 | Men Killed | `[7d0f70]`/`[7d0f74]` | `4308a1..4308c4` |
| `0x96` | `5e0e30` | 224 → 224 | Men Wounded | `[7d0f78]`/`[7d0f7c]` | `4308cc..4308f0` |
| `0xaa` | `5e0e34` | 225 → 225 | Leaders Killed | `[7d0f80]`/`[7d0f84]` | `4308f8..43091c` |
| `0xbe` | `5e1108` | 406 → **405** (`41beff push 0x196; 41bf04 push 0x195`) | Leaders Wounded | `[7d0f88]`/`[7d0f8c]` | `430924..430948` |
| `0xd2` | `5e0e38` | 226 → 226 | Men Deserted | `[7d0f90]`/`[7d0f94]` | `430950..430974` |
| `0xe6` | `5e0e3c` | 227 → 227 | Men Surrendered | `[7d0f98]`/`[7d0f9c]` | `43097c..4309a0` |
| `0xfa` | `5e0e40` | 228 → 228 | Supply Captured | `[7d0fa0]`/`[7d0fa4]` | `4309a8..4309cc` |
| `0x10e` | `5e0e44` | 229 → 229 | Weapon Cost Captured | `[7d0fa8]`/`[7d0fac]` | `4309d4..4309f8` |
| `0x122` | 0x3dc `5e1234`, else `5e1270` (`430852..430875`) | 481 → 650; 496 → 666 | Value of Controlled Victory Hexes; Victory Points from Victory Hexes | 0x3dc: `00430c70(0)`, `00430c70(1)` (`4306ec..4306fd`); else `[7d0fb8]`/`[7d0fbc]` | `430a00..430a3a` |
| `0x136` | `5e0e48` | 230 → 230 | Victory Points | `[7d0fb0]`/`[7d0fb4]` | `430a42..430a65` |
| `0x15e` (0x3dc only) | `5e0e4c` | 231 → 231 | Turn %d of %d | `[0x5f291c]`, `00470410()` | `430a9f..430afa` |
| `0x17c` (0x3dc only) | `5e0e50` | 232 → 232 | Ending Time : %s on %s | below | `430aaf..430b80` |
| `0x46` (0x3d7 only) | sentence by `outcome`, `g_CampaignSideFlag [0x4ed15c]` | — | — | `00430fc0` | `430b93..430c4b`; `430c53` stores `outcome` → `[0x4ed164]` |

Ending Time (0x3dc only). With E = esp after `430aa4 add esp,0x40`: `004704a0(&B, total)` where
`total = 00470410()` (`430a9f`, `ebp`), B copied to E+0x10 (`430ab4..430ac2`). Then the day is `[E+0x14]` = B+4
(`430b03`, `inc` at `430b0a`), the year index `[E+0x18]` = B+8 (`430aff`, table `0x4ed138` = 1861..1865), the month
`[E+0x10]` = B+0 (`430b14`, names at `0x4ed018`, stride 0x14), format `0x4f10d0` = `"%s %d, %d"`; the time text is
`0x7d0d10 + 0x14 × [E+0x28]` = B+0x18 (`430b40..430b55`). `004704a0` copies `0x4ec1ac` (the `.SCF` first-turn block)
and applies `00470510` `total − 1` times; `00470510` increments B+0x18, wrapping at `g_NumTurns` into the day,
the day into the month (lengths `0x4ed108`: 31 28 31 30 31 30 31 31 30 31 30 31), the month past 11 into the year
(decomp). So the row shows the time and date of the scenario's last turn.

## 2. Writers of the tallies (`xref_abs32.py 7d0f6c 7d0fc0`)

| tally | in-battle writer |
|---|---|
| `7d0f70` | `462b18 add [ebx+0x7d0f70], eax` (`00462a60`) |
| `7d0f78` | `462b2c add [ebx+0x7d0f78], eax` (`00462a60`) |
| `7d0f80` | `462ca4 inc [ebx*4+0x7d0f80]` (`00462b80`, health 0) |
| `7d0f88` | `462cc3 inc [ebx*4+0x7d0f88]` (`00462b80`, otherwise) |
| `7d0f90` | `497c03 add [ebx*4+0x7d0f90], ebp`; `498dbd add [edx*4+0x7d0f90], ebp` |
| `7d0f98` | `497be8 add [ebx*4+0x7d0f98], ebp`; `498d4b add [edx*4+0x7d0f98], ebp` |
| `7d0fa0` | `4947a8` |
| `7d0fa8` | `494865`; also `4cf633` |
| `7d0fb0` | `44d045` (board exit), `46248e`, `4626dc` (`00462190`), `0045a8a0` via `45a903 add [edi*4+0x7d0fb0], eax` |
| `7d0fb8` | `0045a8a0` via `45a911 add [edi*4+0x7d0fb8], eax` |

Others: zeroing from `0x7d0f70` at `4054fc`, `4059b4` (`mov edi, 0x7d0f70`; battle loaders, campaign.md); seeds of
`7d0fb0/b4` at `40551d`, `4059d5`; `.SAF` write in `save_WriteSafState` from `40a2d0`; `.SAF` read in
`save_ReadSafState` `40b242..40b45e` (`[esi*4 + base−4]` after `inc esi`, so `40b242` is the `7d0f70` pair).
Readers outside the painter: `00430da0` `430f7b/430f81` (campaign totals). Which meaning `7d0f90` vs `7d0f98`
carries in the port is #227; not settled here.

## 3. `campaign_FinishBattle 00458d30` before `video_PlayEndgameSmk` (`458d30..458e75`)

`458d4a call 0x4d2d10` (args −1, 0); `458d5c call [0x7e1854]` (args `[0x5f417c]`, 0, 0); `458d62 call 0x486960`;
`458d69 je 0x458e75`. `00458f60` (`458e65`) and `00459a10` (`458e70`) are inside the skipped block. `00486960`
returns 1 iff `g_GameType [0x5f4e70]` ∈ [10, 15] (`486960..486971`).

## 4. `.scn` route

`--xref`: `0047f660` ← `43480d` (`main_WinMain`); `0042c4a0` ← `45839a`, `45984b`, `4ddcff`; `0041e500` ←
`42c4c5` (`0042c4a0`), `49e08f` (`save_LoadGameBinary`). Corpus: `gamefiles/WIN95/Data.dat` (identical to
WIN31) names 20 `DataFile` stems; none occurs as a token in any `iso/CWG2DATA/CAMPAIGN/*.BTL`; no `*.scn` under
`iso/` or `gamefiles/`.
