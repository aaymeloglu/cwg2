#pragma once

#include <vector>

#include "rules/battle_state.h"
#include "rules/rng.h"

namespace cwg2 {

// Stage 8 W3 -- combat_DrlRollStatDamage (`00466b80`)'s own two directions:
// mode 0 (`kSubtract`) is the per-attack org/health DECREMENT package
// (combat.h's `applyTerrainStatDamage`/`applyHotLeadStatDamage`); mode 1 (`kAdd`) is the
// pre-existing Rest/DigIn stat buff's own "restore" direction
// (`orders.cpp`'s `applyRestDigInStatBuff`, hoisted to share this SAME
// roller rather than keeping a second private copy -- combat.md's own
// citation on this function names both callers). Kept as the original's own
// numeric encoding (0/1), not an arbitrary enum ordering, since
// `statDamageSuccessProbability`'s own difficulty-2 arm branches on the
// LITERAL `mode != 0` test below (raw-PE-verified) -- renaming/reordering
// the values would silently change that branch's meaning.
enum class StatDamageMode {
    kSubtract = 0,
    kAdd = 1,
};

// One stat-decrement call (Stage 16 T2; engineering decision 22): what the original's 00466b80
// was asked to do and what it did. `n` includes the day-phase boost; a call the port skips
// (N <= 0, unresolved terrain) is recorded with n = 0 (the original calls 00466b80 with N = 0).
enum class DecrementSource { kTerrain, kHotLead, kFoundBranch, kFormFatigue };
struct DecrementRecord {
    int unitIdx = -1;
    DecrementSource source = DecrementSource::kTerrain;
    // Terrain: 00466730/00466870's severityClass (2 formation fatigue, 3 defender, 4 attacker);
    // found branch: 5 (004671a0/00467340's kind argument); hot-lead: 3/4 is the port's role
    // label only -- 004674e0/00467640 take no kind argument.
    int kind = 0;
    int stat = 7;   // 7 (org, +0x74) or 8 (health, +0x78)
    int n = 0;
    int p = 0;
    int before = 0;
    int after = 0;
    bool operator==(const DecrementRecord&) const = default;
};
using DecrementLog = std::vector<DecrementRecord>;

// combat_DrlRollStatDamage's own difficulty-keyed per-point success
// probability P (combat.md's Stage 8 W3 section): difficulty 0 (Beginner,
// the owner's own confirmed setting) -> 65; 1 -> 50; 2 takes a real formula
// this pass grounds (raw-PE-confirmed constants), superseding the prior
// "DEFERRED, falls back to 65" reading (orders.cpp's own now-stale comment,
// updated alongside this): `rearAttackBonus - 20 +
// round((leaderU7 * g_FormulaSeverityRatioBias[2.0, 004ea1c0] + stat10 +
// stat11) * g_FormulaSeverityRatioScale[0.25, 004ea238])`.
// `rearAttackBonus` is 15 when ALL of: `mode != kSubtract` (the bonus is a
// mode==kAdd/restore-direction-only term in the real bytes -- it structurally
// never fires for this task's own decrement-package callers, which always
// pass kSubtract; kept faithful rather than special-cased away, since a
// future kAdd caller, e.g. the routed-rally settle bonus, legitimately needs
// it), `rearAttackEligible` (the caller's own pre-resolved "recent-attack
// hex-direction check via FUN_00434080" -- this port reuses the SAME
// `rearAttack` flag `combat_DrlCheckRearAttack`/`checkRearAttack` already
// produces elsewhere, not a fresh hex-direction recomputation), and the
// OTHER unit's formation==1 (also caller-resolved, since this function has
// no opponent handle of its own) -- else 0. `leaderU7` is
// `LeaderRecord::u7`/`LeaderState::u7` (roster.h's own citation: this
// function is u7's SECOND live reader, superseding the "sole reader...
// stays unported" note there), read via `combat_DrlBuildLeaderInfluenceBlock`
// the SAME way `leaderInfluenceValue` reads u6/u8 for its own slots. `stat10`/
// `stat11` are the unit's own roster +0x84/+0x88 fields.
int statDamageSuccessProbability(int difficulty, StatDamageMode mode, bool rearAttackEligible, int stat10,
                                 int stat11, int leaderU7);

// The shared per-point binomial itself (combat_DrlRollStatDamage's own
// Bernoulli loop, reused from orders.cpp's pre-existing binomialSuccesses):
// `n` independent `rng.roll(0,99) < p` trials, direction per `mode`.
// `kSubtract` floor-clamps the result at 1 (combat.md's own "floor-clamp 1
// on every write, no exceptions found across any of the 6 stat-writing
// functions" port-rule); `kAdd` has no ceiling here. The separate
// `FUN_00466640` leader/strength cap is ported as `applyRestDigInCap` in orders.cpp.
int rollStatDamage(int currentValue, int n, int p, StatDamageMode mode, Rng& rng);

// 00466b80 (combat_DrlRollStatDamage), Stage 16 T2b, owner ruling 7: srand(0) at 466cb3 before the
// loop on EVERY call and difficulty path (466bf0 jumps there for difficulty != 2), then N calls of
// 004df000, the MSVC LCG (seed * 0x343fd + 0x269ec3, (seed >> 16) & 0x7fff; 4df005..4df026),
// counting rand % 100 < p (466cd4 `cmp edx, ebx; jge`: strict). A pure function of (N, p): the
// decrement is f(N, p) and nothing is drawn from the game's stream. The reseed's effect on the rest
// of the CRT stream is NOT ported (port bound 7, re/notes/rng.md).
int statRollValue(int i);             // the i-th rand() after srand(0) (0-based), before the % 100
int statRollSuccesses(int n, int p);  // f(n, p)
// f(n, p) applied in `mode`'s direction; `kSubtract` floors at 1, `kAdd` has no ceiling.
int rollStatDamage(int currentValue, int n, int p, StatDamageMode mode);

// What every stat-decrement caller of 00466b80 needs besides its own N: the attack's difficulty
// (p, statDamageSuccessProbability), its 00466610 time-of-day boost (added to N when N > 0) and
// where to record the call (null: not recorded). Every member is set at the call site.
struct StatRollInputs {
    int difficulty;
    int timeOfDayBonus;
    DecrementLog* log;
};

// One decrement call: `unit.*stat` rolled down by N at p (floor 1), recorded in `log` when non-null
// -- the one body the terrain, hot-lead, found-branch and formation-fatigue callers share; each
// keeps only its own N. `stat` is &BattleUnit::stat7 (org) or &BattleUnit::stat8 (health).
void rollStatRecorded(BattleUnit& unit, int unitIdx, int BattleUnit::*stat, int n, int p, DecrementSource source,
                      int kind, DecrementLog* log, Rng& rng);

}  // namespace cwg2
