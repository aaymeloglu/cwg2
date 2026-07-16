/*
 * re/types.h — CWG2 in-memory record layouts recovered from Stage 3 lane notes.
 *
 * One struct per recovered on-disk/in-memory record. Every field sits at the
 * exact byte offset the decompilation lane pinned; unrecovered spans are honest
 * `unk_<off>[N]` gap arrays, never invented field names. Each field line ends
 * with an offset comment of the form "@0xOFF" (lowercase hex) that
 * re/scripts/ApplyTypes.py parses to rebuild the struct inside Ghidra.
 *
 * Evidence is cited per struct as `note-file §section, anchor 0xADDR` (the
 * address of the offset table / assert / access site that pinned it). No
 * decompiled C bodies appear here — only addresses, identifiers, constants and
 * paraphrase.
 *
 * DO-NOT-MERGE HAZARD (combat.md §"DRL data-plumbing hazard"): there are THREE
 * distinct unit-record layouts and a Stage 6/8 port must NOT collapse them:
 *   - Cwg2UnitBattleRec  0xc8  on-board array   g_UnitBattleData 0x005e067c
 *   - Cwg2UnitRosterRec  0xf8  loader roster    g_UnitDataTable  0x007d0fc0
 *   - Cwg2UnitDbRec      0x66  campaign unit DB g_UnitDbTable    0x005f3e1c
 * The same logical field lives at different offsets AND different widths across
 * them — verified field-by-field, e.g. current strength is `short` @+0x5e in the
 * battle record but `int` @+0xbc in the roster record. They stay three structs.
 *
 * Pointer fields are typed uint32_t: the target is 32-bit x86, so a stored
 * pointer is 4 bytes; using a host `void*` would corrupt every sizeof on a
 * 64-bit build host. They are flagged "(ptr32)" in their comments.
 */
#ifndef CWG2_TYPES_H
#define CWG2_TYPES_H

#include <stdint.h>

/*
 * Cwg2UnitBattleRec — the on-board unit record the local Combat.c engine
 * reads/writes. sizeof 0xc8 (200-byte stride).
 * Evidence: combat.md §"The on-board unit struct (g_UnitBattleData, s_unit_data)",
 * anchor 0x005e067c; combat.md §"DRL data-plumbing hazard" offset table;
 * globals.d/combat.tsv row 005e067c. DENSE (14 pinned fields).
 * combat.md flags +0x91 as tentative ("mounted/dismounted-ish"); hex/flags/supply
 * widths inferred from the 4-byte span to the next pinned field.
 */
typedef struct {
    uint8_t  side;              /* @0x0  0 = Confederate */
    uint8_t  unk_0x1[7];        /* @0x1 */
    uint8_t  unitClass;         /* @0x8  0/1/2/3 */
    uint8_t  unk_0x9[0x37];     /* @0x9 */
    uint16_t weaponIdx;         /* @0x40 index into g_CombatWeaponPwrTable */
    uint16_t leaderIdx;         /* @0x42 index into g_CombatLeaderTable */
    uint8_t  unk_0x44[0xc];     /* @0x44 */
    int32_t  currentHex;        /* @0x50 col*100+row */
    uint8_t  flags;             /* @0x54 bit 0x10 = fired, bit 0x40 = dug-in */
    uint8_t  unk_0x55[9];       /* @0x55 */
    int16_t  strength;          /* @0x5e current men (short) */
    uint8_t  experience;        /* @0x60 */
    uint8_t  quality;           /* @0x61 */
    uint8_t  health;            /* @0x62 */
    uint8_t  organization;      /* @0x63 */
    uint8_t  morale;            /* @0x64 */
    uint8_t  unk_0x65[3];       /* @0x65 */
    int32_t  supply;            /* @0x68 supply count; 0 => "Out of supply" */
    uint16_t offenses;          /* @0x6c offenses-this-turn count */
    uint16_t defenses;          /* @0x6e defenses-this-turn count */
    uint8_t  unk_0x70[0x10];    /* @0x70 */
    int32_t  historyStat;       /* @0x80 history-stat accumulator */
    uint8_t  unk_0x84[0xd];     /* @0x84 */
    uint8_t  mountedFlag;       /* @0x91 mounted/dismounted-ish (tentative) */
    uint8_t  unk_0x92[0x36];    /* @0x92 */
} Cwg2UnitBattleRec;                            /* sizeof == 0xc8 */
typedef char cwg2_assert_UnitBattleRec[sizeof(Cwg2UnitBattleRec) == 0xc8 ? 1 : -1];

/*
 * Cwg2UnitRosterRec — the full .UDT roster record the loader allocates and the
 * DRL/combatrl.c engine reads directly. sizeof 0xf8 (248-byte stride).
 * Evidence: loader.md §"Struct sketches" (id@0, placement pair @dword 0x24/0x25);
 * combat.md §"DRL data-plumbing hazard" offset table (hex/side/strength/dug-in);
 * globals.d/loader.tsv row 007d0fc0. MED (9 pinned fields). Placement (col,row)
 * pair is distinct from the DRL current-hex field; occupancy is gated by
 * rec[0x26]==0 (loader.md).
 * RE-CORRECTED (Stage 6 Task 4.6 dyntrace, 2026-07-11, supersedes the Task 13
 * reading below): a live read-only memory dump across a real turn-2 attack
 * (Radford's CavBde vs Boone's Sharpshooters, re/extracted/dyntrace-2026-07-11/)
 * shows +0xbc is the field that actually DROPS with combat losses (Radford
 * 676->646, Boone 117->112) while +0xb8 stays static on both units across the
 * same turn -- the opposite of the Task 13 disassembly reading immediately
 * below. That reading correctly located the literal displacement (+0xbc is
 * what FUN_00475180's third multiplicand and its own min-1 "alive" floor
 * guard both read -- re-confirmed byte-for-byte, not disputed), but mislabeled
 * it: a "some living units never show 0" guard only makes sense testing a
 * MUTABLE current-strength field (a dead unit's current men hits 0; its
 * origMen, the static authorized size, never does) -- so the guarded field
 * must be current strength, not origMen, resolving the ambiguity the same
 * disassembly left open. `strength`/`origMen` are swapped AGAIN here (back to
 * this file's pre-Task-13 layout, now on solid dynamic evidence instead of a
 * guess): `origMen` @0xb8 (static, matches `.UDT` field 21), `strength`
 * (current, casualty-mutable) @0xbc (matches `.UDT` field 20 "men"). See
 * combat.md's "Dyntrace 2026-07-11" section for the full byte diff (all 43
 * roster records, only the two combatants' +0xbc moved) and its ENGINE-
 * DISPATCH verdict this pass also pins, SCOPED (2026-07-11 fix round): the
 * DRL/combatrl.c engine (this struct) is the ONLY combat-RESOLUTION engine
 * reachable during a real standalone battle -- Combat.c's on-board
 * `Cwg2UnitBattleRec` below is dead code for ATTACK resolution specifically
 * (its own dyntrace board dump is byte-identical modulo unk_ gap noise
 * across the same attack). This is NOT a claim that `Cwg2UnitBattleRec` is
 * unused overall: `state_PlaceDueReinforcements` (00446ae0) genuinely
 * writes it every turn-half for reinforcement placement (a separate,
 * NOT-proven-dead consumer -- see combat.md's Dyntrace section SCOPE note
 * and orders.md Sec.5c), and campaign battles were never tested this pass
 * (campaign.md's own carryover section treats this struct as live campaign
 * infrastructure -- Stage 8 must retest, not assume). **Flagged, not yet
 * fixed, for a later
 * ENGINE task**: `battle_hud.cpp`'s `displayedStrength()` (commit `3046aaa`)
 * reads `u.origMen` on the theory the badge is a fixed TOE-size display --
 * this dyntrace evidence says the badge's true data source (whichever `.UDT`
 * column the port's own loader calls "men", i.e. `UnitRecord::men`, column
 * 20) DOES move with casualties, so that commit likely has the port reading
 * the wrong field; re-verify against a live multi-turn corpus before
 * touching engine/ code.
 *
 * SUPERSEDED Task 13 reading (re/notes/battlefield.md "STRENGTH NUMBER"),
 * kept for the record: `strength`/`origMen` were previously swapped here
 * (this file had `strength` @0xbc with a 4-byte unk gap @0xb8).
 * loader_ReadUdtUnits (00405ff0.c:8) was read as unambiguous: ".UDT field 20
 * (men) -> +0xb8, field 21 (origMen) -> +0xbc" -- i.e. the CURRENT strength
 * the panel/combat code reads @0xb8, not @0xbc. That citation's literal
 * offsets were not wrong (see above), only which UDT field they were paired
 * with. The port itself never used this struct (it reads .UDT column 20
 * directly via gamedata/roster.h's own UnitRecord::men), so this has only
 * ever been a decompilation-note error, not a confirmed port bug -- but see
 * the flagged `displayedStrength()` question above, now live for Stage 6.
 */
typedef struct {
    int32_t  id;               /* @0x0  .UDT field 0 (unit id) */
    uint8_t  unk_0x4[0x88];    /* @0x4 */
    int32_t  currentHex;       /* @0x8c DRL engine current hex; .UDT field 12 hexId */
    int32_t  placementCol;     /* @0x90 placement column (dword idx 0x24) */
    int32_t  placementRow;     /* @0x94 placement row (dword idx 0x25) */
    int32_t  placementGate;    /* @0x98 rec[0x26]; ==0 => hex is occupied */
    int32_t  supply;           /* @0x9c supply count (fire-estimate/combat "out of supply" gate == 0) */
    int32_t  movePoints;       /* @0xa0 current MP; .UDT field 15 (udt.md) */
    uint8_t  unk_0xa4[0xc];    /* @0xa4 */
    int32_t  formation;        /* @0xb0 2-way formation/mounted boolean (orders.md 3b) */
    int32_t  side;             /* @0xb4 DRL side (0 = Confederate) */
    int32_t  origMen;          /* @0xb8 starting/authorized strength (static); .UDT field 21 "origMen" */
    int32_t  strength;         /* @0xbc DRL current men (int, casualty-mutable); .UDT field 20 "men" */
    uint8_t  unk_0xc0[0x10];   /* @0xc0 */
    int32_t  dugInFlags;       /* @0xd0 DRL dug-in (!= 0 test) */
    uint8_t  unk_0xd4[0x24];   /* @0xd4 */
} Cwg2UnitRosterRec;                            /* sizeof == 0xf8 */
typedef char cwg2_assert_UnitRosterRec[sizeof(Cwg2UnitRosterRec) == 0xf8 ? 1 : -1];

/*
 * Cwg2UnitDbRec — the campaign unit database record serialized into the binary
 * .scn/.sav container. sizeof 0x66 (102-byte stride).
 * Evidence: campaign.md §"Army carryover", anchor g_UnitDbTable 0x005f3e1c
 * (count g_NumUnitsInDb 005f4148); globals.d/campaign.tsv row 005f3e1c.
 * SPARSE — the lane pinned the stride and identity but NO internal field
 * offsets; the whole record is an honest opaque blob pending Stage 5/8 refinement.
 */
typedef struct {
    uint8_t  unk_0x0[0x66];    /* @0x0  no per-field offsets recovered */
} Cwg2UnitDbRec;                                /* sizeof == 0x66 */
typedef char cwg2_assert_UnitDbRec[sizeof(Cwg2UnitDbRec) == 0x66 ? 1 : -1];

/*
 * Cwg2AiOrderRec — one fixed-size AI order-queue record. sizeof 0x24 (9 dwords).
 * Evidence: ai.md §"The order queue" / §"Executor arms" / §"Order-record fields"
 * (Stage 7 Task 11 executor read), anchor g_AiOrderQueue 0x005b0880;
 * globals.d/ai.tsv row 005b0880. CORRECTED (Stage 7 Task 11): the prior
 * placement of unitNum @+0x14 was wrong — read from ai_GetCurrentOrderUnit's
 * OWN label, itself unverified against real usage. Direct evidence from FIVE
 * independent sites (ai_DrlExecuteOrder 00475b00, ai_DrlProcessOrderMessage
 * 00476e60, the queue writer ai_DrlAppendOrder 004a8580, the non-Drl twin
 * ai_ExecuteOrder 004c0be0, and ai_IsCurrentOrderUnitSelectable 004c2320's own
 * assert string `"global_current_ai_order->unit_num >0"` citing *param, i.e.
 * +0x0) shows unitNum lives at +0x0 and +0x14 is a target HEX (decoded via
 * util_HexIdToColRow, compared against unit.currentHex throughout). DENSE as
 * of this pass — 6 of 9 dwords pinned (2 opaque, 1 partially-characterized
 * multi-purpose field). The action code and the ai_TraceOrder phase code are
 * different enums that share values (ai.md caution) — do not conflate.
 */
typedef struct {
    int32_t  unitNum;          /* @0x0  unit index (CORRECTED from +0x14, Stage 7 Task 11) */
    int32_t  action;           /* @0x4  order action code (2/3/4/5/6/7/0x47/0x48/0x49/0x4b/0x4c) */
    uint8_t  unk_0x8[4];       /* @0x8  written by ai_DrlAppendOrder param_2; no traced read this pass */
    uint8_t  unk_0xc[4];       /* @0xc  written by ai_DrlAppendOrder param_3; no traced read this pass */
    int32_t  auxTarget;        /* @0x10 multi-purpose: rest/dig-in (action 4) move-to hex; also
                                   written by ai_DrlAppendOrder param_4 (weapon range-class hint on
                                   attack-retry inserts, objdump-recovered at 0x477473-0x477486) */
    int32_t  targetHex;        /* @0x14 target hex id (CORRECTED, was mislabeled unitNum) */
    int32_t  skipFlag;         /* @0x18 nonzero -> ai_DrlGetNextOrder skips this order without
                                   dispatch; zeroed by ai_DrlAppendOrder at insertion; set-site(s)
                                   not traced this pass (tentative) */
    uint8_t  unk_0x1c[4];      /* @0x1c opaque; NOT zeroed by ai_DrlAppendOrder's insert (only
                                   +0x18 is), no traced read this pass */
    int32_t  groupIndex;       /* @0x20 "ptr_to_group" (ai_GetOrderGroup/ai_BuildCombatLine assert
                                   text); index into the group table DAT_005df2c0 (stride 0x4c,
                                   MAX_AI_GROUPS 0x32) read by ai_DrlBuildCombatLine/FUN_00476800
                                   for a staging hex / cached group target unit; written by
                                   ai_DrlAppendOrder param_7 */
} Cwg2AiOrderRec;                               /* sizeof == 0x24 */
typedef char cwg2_assert_AiOrderRec[sizeof(Cwg2AiOrderRec) == 0x24 ? 1 : -1];

/*
 * Cwg2SpriteCell — a GRAPHICS.C PutSprite cell; geometry travels with the cell
 * and the cell owns its own decoded pixels. sizeof 0x24.
 * Evidence: render.md §"Sprite-sheet access pattern" #1, anchor
 * sprite_PutSprite 0x004b4530 (also sprite_PutSpriteClipped 004b4760).
 * DENSE (5 pinned fields).
 */
typedef struct {
    uint8_t  unk_0x0[8];       /* @0x0 */
    int32_t  width;            /* @0x8 */
    int32_t  height;           /* @0xc */
    int32_t  transparency;     /* @0x10 0 = opaque block copy, else color-0 transparent */
    uint8_t  unk_0x14[8];      /* @0x14 */
    int32_t  totalCount;       /* @0x1c total cell count */
    uint32_t pixelData;        /* @0x20 (ptr32) decoded pixels */
} Cwg2SpriteCell;                               /* sizeof == 0x24 */
typedef char cwg2_assert_SpriteCell[sizeof(Cwg2SpriteCell) == 0x24 ? 1 : -1];

/*
 * Cwg2TileCell — a drlgraph tile-cell record; references a shared parent sheet
 * by (srcX,srcY,w,h) offset, plus a draw pointer to its extracted copy.
 * sizeof 0x28.
 * Evidence: render.md §"Sprite-sheet access pattern" #2, anchor
 * render_RegisterTileCell 0x004436c0; §Task-20 refinement (extracted copy
 * published to the cell's +0x24 draw pointer). SPARSE — only the +0x24 draw
 * pointer has a pinned exact offset; the srcX/srcY/w/h quad lives in the leading
 * block but their individual offsets are not pinned (render_RegisterTileCell
 * appends them, order unread).
 */
typedef struct {
    uint8_t  unk_0x0[0x24];    /* @0x0  srcX,srcY,w,h (individual offsets unpinned) */
    uint32_t drawPtr;          /* @0x24 (ptr32) extracted-cell pixels */
} Cwg2TileCell;                                 /* sizeof == 0x28 */
typedef char cwg2_assert_TileCell[sizeof(Cwg2TileCell) == 0x28 ? 1 : -1];

/*
 * Cwg2TileInfoRow — a SPREAD/TILEINFO.TXT record (terrain tile catalog).
 * sizeof 0x70. FULLY TILED / DENSE — all 16 file columns plus 4 runtime fields
 * are pinned to exact offsets.
 * Evidence: docs/formats/tileinfo.md §"Columns → engine record", anchor
 * loader_ReadTileInfoRows 0x004131e0; globals.d/loader.tsv row 007d05c4;
 * render.md Task-20 refinement (runtime extract pointers). Column tokens map to
 * offsets by parser case, NOT by file order (e.g. TerrFx col 1 -> +0x18).
 */
typedef struct {
    int32_t  id;               /* @0x0  col 0: public tile id */
    int32_t  page;             /* @0x4  col 3: 0-based sheet page (hex{page+1}.lbm) */
    int32_t  cellX;            /* @0x8  col 4: cell column 0..8 */
    int32_t  cellY;            /* @0xc  col 5: cell row 0..7 */
    int32_t  pattern;          /* @0x10 col 6: 7-digit neighbor-pattern code */
    uint8_t  basePat[4];       /* @0x14 col 7: up to 4 base-pattern bytes (default 99) */
    int32_t  terrFxMask;       /* @0x18 col 1: single-bit terrain-class mask */
    int32_t  overlayClass;     /* @0x1c col 8: overlay class (0 = base tile) */
    int32_t  roadPat[4];       /* @0x20 col 9: up to 4 road patterns */
    int32_t  coastPat;         /* @0x30 col 10: coast pattern */
    int32_t  streamPat[4];     /* @0x34 col 11: 4 stream subfields */
    int32_t  railPat[4];       /* @0x44 col 12: 4 rail subfields */
    int32_t  wallPat;          /* @0x54 col 13: wall pattern */
    int32_t  fortPat;          /* @0x58 col 14: fort pattern */
    int32_t  rockyKnollPat;    /* @0x5c col 15: rocky-knoll pattern */
    int32_t  mapUsedFlag;      /* @0x60 runtime: set for rows the current map uses */
    int32_t  unk_0x64;         /* @0x64 runtime: zeroed at load, role unpinned */
    uint32_t halfTilePixels;   /* @0x68 (ptr32) extracted 35x30 half-tile pixels */
    uint32_t fullTilePixels;   /* @0x6c (ptr32) extracted 70x60 full-tile pixels */
} Cwg2TileInfoRow;                              /* sizeof == 0x70 */
typedef char cwg2_assert_TileInfoRow[sizeof(Cwg2TileInfoRow) == 0x70 ? 1 : -1];

/*
 * Cwg2MapHexRec — one .MHX map-hex record. sizeof 0xa8 (0x2a dwords / 168 bytes),
 * addressed at index col*100+row. MED — base/overlay tile-row caches, unit
 * occupancy, precomputed screen coords, and the terrain-mod index are pinned.
 * Evidence: loader.md §"Struct sketches" (occupancy list @+0x60, 006363a0);
 * tileinfo.md col-0 row (base row idx @ hex +8, overlay row idxs @ hex +0x20..);
 * render.md §"Open questions/leads" (screen x @+0x64=006363a4, y @+0x68=006363a8);
 * mhx.md field 16 (terrModIdx @ dword 0x25 = +0x94 = 006363d4); globals.d/loader.tsv
 * row 00636340. Cached row indices are TILEINFO row indices, not raw tile ids.
 */
typedef struct {
    uint8_t  unk_0x0[8];           /* @0x0 */
    int32_t  baseTileRowIdx;       /* @0x8  cached TILEINFO row idx (field 1 tileId) */
    uint8_t  unk_0xc[0x14];        /* @0xc */
    int32_t  overlayTileRowIdx[4]; /* @0x20 cached TILEINFO row idxs (field 3 list3 overlays) */
    uint8_t  unk_0x30[0x30];       /* @0x30 */
    int32_t  unitOccupancy;        /* @0x60 unit-placement list head (006363a0) */
    int32_t  screenX;              /* @0x64 precomputed hex screen x (006363a4) */
    int32_t  screenY;              /* @0x68 precomputed hex screen y (006363a8) */
    uint8_t  unk_0x6c[0x28];       /* @0x6c */
    int32_t  terrModIdx;           /* @0x94 g_TerrainMods row idx, 99999 = none (006363d4) */
    uint8_t  unk_0x98[0x10];       /* @0x98 */
} Cwg2MapHexRec;                                /* sizeof == 0xa8 */
typedef char cwg2_assert_MapHexRec[sizeof(Cwg2MapHexRec) == 0xa8 ? 1 : -1];

#endif /* CWG2_TYPES_H */
