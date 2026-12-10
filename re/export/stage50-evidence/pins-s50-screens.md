# Stage 50 lane C pins: result-screen cursor (#183), briefing description fallback (#187)

One pass over the disassembly per function; decomp used for structure only where noted.

## 1. Result screen cursor (#183)

### 1.1 Which cursor, keyed on what (`0042d020` WM_CREATE, disasm)

- `42d097`: `[0x5f4e48] = 7` (UI mode 7) on WM_CREATE.
- `42d0ff..42d245`: outcome `eax` = `campaign_ComputeBattleOutcome()` stored to `[0x5023a0]`; side is
  `[0x4ed15c]` (g_CampaignSideFlag), the same global the art and music read:
  - `42d104` outcome == 3 → `42d129` `[0x583b40] = 0x27` (draw.lbm)
  - `42d143` outcome ≤ 2 (`jg` → >2 path): side 0 `42d18d` `= 0x19` (rebwin); side ≠ 0 `42d1bc` `= 0x1f` (unondef)
  - outcome ≥ 4: side 0 `42d20f` `= 0x17` (rebdef); side ≠ 0 `42d23b` `= 0x21` (unonwin)
- The cursor write is outside the `phase == 0x3d7` gate (`42d0b2`) that guards the music.
- Both stay set through stage 1 and stage 2; every exit of the second click (0x201, `42d3ca..`) writes
  `[0x583b40] = 0` and `[0x5f4e48] = 0` (decomp lines 192/293/300/307).
- Hotseat: the side is g_CampaignSideFlag, as for the art and music (#259). The port feeds all three from
  `ReportInputs::side`, so #259's fix covers the cursor.

### 1.2 Id → frame (`0044e6c0`, `0044e8b0`, `0044e4f0`, `0044f3f0`, disasm)

- `0044e6c0` mode 7 (`44e714`): id = `[0x583b40]`, then `input_FindCursorDefIndex` (`44e729`).
- `0044e8b0`: linear scan of g_CursorShapeDefs (`[0x5f450c]`, stride 0x10) for the first `short` id
  equal to the argument, up to count `[0x5f4510]`; no match returns 0 (def 0).
- `0044e4f0` (`44e516..44e527`): `input_ShapeCursor(defs[idx].+0xc)`: the def's frame.
- `0044f3f0`: 45 `input_DefineCursorShape(id, 32, 32, frame)` calls at `44f4cf..44f78f` (stride 0x10),
  in order: ids 0..0x0c → frames 0,0,1..0x0b; 0x0e → 0x0c; 0x0d, 0x10, 0x0f → 0; 0x11 → 0x0e, 0x12 → 0x0f,
  0x11 → 0x10, 0x12 → 0x11 (duplicates; first wins); 0x13..0x2a → 0x12..0x29.
- Result ids: 0x17 → 22, 0x19 → 24, 0x1f → 30, 0x21 → 32, 0x27 → 38.

### 1.3 What the player sees (corpus)

- Frames 22, 24, 30, 32 and 38 of MOUSE02.LBM are byte-identical: one sabre, drawn only in palette
  indices 192..196 (MOUSE02's own palette has these black).
- The result art installs its palette over 10..245 (`render_SetPaletteRange(...,10,0xec)`), so the sabre
  takes the art's colours: on REBWIN, UNONWIN, UNONDEF, DRAW and every `*2` art, 192..196 are
  (15,15,15) (135,135,135) (191,191,191) (199,139,55) (255,231,103): a steel blade with a gold hilt.
  On REBDEF (stage 1 of a Confederate defeat) they are dark reds (15..51,0,0): a near-black sabre, which
  turns steel on REBDEF2 after the first click.
- Port before: the hand (frame 0) on the result screen.

### 1.4 Campaign end (`004015f0` → `004019b0`, disasm; fix round)

- `004015f0` WM_CREATE: `40168a` `input_HideSpriteCursor` (0044f200), `4016ac` `004019b0`, `4016b1`
  `[0x5f4e48] = 7`. WM_PAINT: `4016ca` `input_ShowSpriteCursor` (0044f1d0).
- `004019b0` on the grade (`esi`) and `[0x4ed15c]`: `401a6e` == 3 → `401a7a` 0x27; side 0: `401a92` ≤ 2 →
  `401a9e` 0x19, else `401ab4` 0x17; side ≠ 0: `401ac3` ≥ 4 → `401ac8` 0x21, else `401ae5` 0x1f. The same
  mapping as `0042d020` (side 1 tests `< 4`, equal once 3 is out). The port shares
  `ReportScreen::resultCursorId`.
- Hide/show: 0044f200 clears g_SpriteCursorActive and restores the pixels under the cursor; 0044f1d0 sets
  it again at the first WM_PAINT. The cursor is therefore off between WM_CREATE and the first paint, and
  reappears at the next cursor draw. Not ported (the port draws the cursor every frame), unasserted: when
  the first draw after the paint happens was not traced.

## 2. Briefing description fallback (#187)

### 2.1 Reads (`00449550`, disasm)

- Campaign battle 1 gate `449584..4495a2`: `[0x5811ac]` (campaign) && `[0x5811b4]` == 0 &&
  `[0x4fe46c]` == 0 && `[0x4fec98]` == 0 → `4495a4..4495af` `00471a30(info0, [0x517b20] .CMP text=)`,
  unconditionally (an empty name still goes to fopen and fails).
- Otherwise `4495bf..4495e9`: strlen of `+0x816` (text=); 0 → skip the read; else `0044960d`
  `00471b30(info, info+0x816)`.
- `449615..44963b`: `[0x5026ec] = +0x82c`; 0 → line count `[0x5026f8] = 0`, then `00449340`, which
  disables both scroll arrows when the count ≤ visible lines.

### 2.2 Clearing `+0x82c` before the read

- Campaign: `004493b0` re-reads the .SCF/.CMP through `00471c30` for every campaign briefing; `471c82`
  writes `dword [+0x82c] = 0` (decomp shows byte stores; the bytes are one dword store) and `471c7e`
  clears `+0x46`, which the reader then rewrites from description=.
- Standalone: `00471f80` (`471fd2`) clears it the same way before reading the .FTD at metadata load.
- So a failed read always leaves `+0x82c == 0`. A present 0-byte .FTD still allocates a blob: non-null,
  blank panel, no fallback.

### 2.3 Draw (`004496e0`, decomp, short)

- `+0x82c != 0` → `004d5cb0` the blob; else `004d5cb0(info + 0x46)`, the description=, same rect
  `0x4f2708`, same font, page `[0x502600]` (0, as the arrows are disabled).

### 2.4 Error box (`00471a30` / `00471b30` → `00483a60`, disasm at `471c55..471c5f` pattern)

- On fopen failure: `00483a60(0, "File not found" 0x4eb8fc, name, 0)`.
- `00483a60` is the generic internal-error box: MessageBoxA type 0x42 (Abort/Retry/Ignore, question
  icon), text built from "%s About to Cleanup for Shutdown..." and "\nFILE: (%s)\nLINE: (%d)".
  Abort shuts the game down; Retry hits `int3`; Ignore returns.
- Port: `showNotice("File not found: <name>")`, the precedent `campaign_flow.cpp` set for the same box.
- Not ported: `00471f80` also reads the .FTD when a scenario's metadata loads, so the original shows the
  box a second time at that point (scenario select). The port does not read .FTDs there.

### 2.5 description= join (out of scope, found here)

- `00471f80` strcats each `description=` value verbatim (from `local_1eb+3`) into `+0x46`, then strips
  `\n` (`util_StripChar(+0x46, 10)`); the .SCF is opened "rt" (`0x4eb268`), so `\r` is gone.
- The shipped lines are fixed-width chunks that split words: BULL2H.SCF line 3 ends "35,000 poo",
  line 4 starts "rly-trained". The port trims each value and joins with a space (`IniDoc::joined`),
  giving "poo rly-trained". This shows on the select screens and now in the fallback.
