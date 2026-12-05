# Stage 42 whole-stage fidelity audit (audit42, at edf2c42; fix verified at a07d4ce)

**Result:** 0 blocking, 1 should-fix (fixed), 3 notes. Build and `ctest -j8` passed 2071/2071, then 2072/2072 after the fix.

## Should-fix S1 (fixed at a07d4ce, verified by the auditor)

**Finding.** The mid-battle Armory missed `0046c670`'s `004ae1d0` stores for units deleted in play (bytes `46c6e4..46c6f3`; stores at `4ae20c` f23, `4ae219` f24, `4ae237` f14). The Armory's strip (`004cc540` rows 7 and 11), the expanded block's "#Men" (`004ceb10`) and the underline cap read f14 (+0x8c). As a result, the port showed a brigade's build-time men after its unit was lost.

**Fix.**
- `storeUnitInOrg` is now `004ae1d0`'s one port, shared with the write-back.
- `recordMidBattleDeletes` runs it for each `removedFromRoster` slot on the screen's copy, after `rebuildFightFlags`.

**Verified:**
- the write-back is unchanged;
- the order is the original's (marks at load, then the delete stores);
- the slot set is exactly the ported deletes.

Deviation 20's row now names the shared store.

## Notes

- **N1.** The settle runs once per BattleScreen; the original's `00430da0` would re-run on a 0x3d7 re-entry. This is covered by the existing re-entry ruling for the campaign record (pins-flow §2).
- **N2.** The casualty credit uses the pre-existing `min(menKilled, men)` clamp. It cannot bind: severity is capped at 0.5, and strength ≤ men.
- **N3.** Only the Ctrl-W menu item is wired, not the keystroke: #219.

## Checked clean

**1. The money `[0x7d0fa8]`.** An abs32 and rep-stos scan found exactly five writers:
- the loaders' clears at `405510` and `4059c8`;
- the `.SAF` read at `40b3e6`;
- `00494750` at `494865`;
- the `00430da0` tail;
- the purchase at `4cf633`.

Each has a port counterpart or a filed bound: `497829` is #45, the supply arm is #210, the direction test is #211. The port zeroes the money at the same points as the original.

**2. The money's readers:**
- the `.SAF` write, the report, the title (#213), the Armory panel and the purchase;
- every path into the between-battles Armory sees the settled pair, including the 651 resume.

**3. f24, +0x5c and +0x60.**
- `004ae240` and `004ae0a0` match `armoryFightMarks` and `aggregateBrigade`.
- Nothing reads army f24 between a battle's build and its close.
- The reload reads neither f24 nor the delta tables.
- A purchase storing the id only is exact: the duplicated ids are HQ types with zero availability.

**4. The interlude:**
- a campaign end goes to 0x3db, with no write-back, 0x3d8 or 0x3da; the port matches;
- 0x3da opens once, after growth runs once;
- every `push 0x3da` site is accounted for;
- dismissals draw from the ended battle's Rng after growth and before the reload.

**5. `004cb650` and what it reaches.**
- Done between battles is the flash, then `004aa7d0` only.
- WM_DESTROY frees the buffer.
- Every other store is to an Armory-only global (checked by xref).

**6. The mid-battle entries:**
- the tent and Ctrl-W gates and their done paths are mirrored, with the palette restored;
- the original's mid-battle Armory changes no battle state.

**7. Dismissal.** `00462e60(org, -1)` matches end to end: the same tiers as `004ad5b0`, the `00463600` apply (no f18, unit −1) through the recursion, and the fold.

## Issue drafts

None new; everything out of scope is filed as #45 and #210–#219.
