#pragma once

#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "gamedata/spread.h"
#include "rules/org_chart.h"
#include "rules/rng.h"

namespace cwg2 {

// Leader casualty and replacement: the 00462b80 / 00462cf0 / 00462e60 family
// (re/notes/combat.md, "Live leader casualty and replacement chain"). This header
// never includes combat.h.

// 00462cf0's bands on live health: 0 and 1..40 replace (notice 0x78), 41..60 asks the
// leader's owner (Yes/No 0x67) and replaces on Yes, above 60 nothing.
enum class LeaderHealthBand { kNoEffect, kMortallyWounded, kForcedReplacement };
LeaderHealthBand leaderHealthBand(int health);

// 00462e60 for the org of `unitIdx` (BattleUnit::orgIdx, roster +0x08): tiers
// 004636b0, 004634e0 (with its refill), 00463390, 004632a0, 004631d0, then the mint
// 00462f90, each applied by 00463600. The mint draws once from `rng`. Returns false
// only when the unit has no resolved org (hand-built fixtures); otherwise a leader
// is always installed. Promotions skip candidates who would reopen a vacancy (#417).
bool selectAndReplaceLeader(BattleState& state, int unitIdx, Rng& rng);

// 00475450 (state_DrlCheckLeaderLevels, #457), asked before a human's move click submits: true
// when the health in the unit's 0044aed0 block (+0x78, 4754b1) is under 61. The block copies the
// unit's own leader record, or its attached org's commander's (44af19..44af54); 0044b8b0 reads
// +0x78 but writes only +0x68..+0x70. False for a unit with no resolved leader.
bool moveLeaderQuestionDue(const BattleState& state, int unitIdx);

// The Yes to moveLeaderQuestionDue's question. The original calls 00462e60(-1, unit) (4754e4), which
// replaces the unit's own org's leader even when the block read an attached org's commander.
// DEVIATION (#460): Yes replaces the leader the question was about. For an attached org other
// than the unit's own, its commander goes through the same tier chain as 00462e60(org, -1)
// (fillOrgCommand, 00463600 with no unit), and every unit whose own org it is and whose leader was
// the outgoing commander (its HQ unit, placed or pending) then takes the new commander, as 00463600
// writes the unit it is given. Otherwise this is selectAndReplaceLeader. Returns false when nothing could be replaced (no resolved org).
bool replaceMoveQuestionLeader(BattleState& state, int unitIdx, Rng& rng);

// Stage 40: 004ad5b0, the org-index entry to the same tier chain, with 004ad510 as its apply
// (pins-interlude §2.2, §8; pins-reload §4): org `orgIdx`'s commander becomes the chosen leader,
// its f18 slot takes him only if empty, and no unit is written; a tier-2 refill recurses through
// this entry. Callers: the hospital pass (on the parked BattleState, units present) and the
// reload's fillVacancies (a transient BattleState with no units). Returns false only for an
// invalid org. The same vacancy check applies here as in selectAndReplaceLeader.
// Stage 42: `writeF18` false is the Armory's dismissal, 00462e60(org, -1) (pins-armory-logic.md
// §6.2): the same tiers, applied by 00463600 with no unit, which never writes f18, in the refill
// recursion too.
bool fillOrgCommand(BattleState& state, int orgIdx, Rng& rng, bool writeF18 = true);

// Leader +0x88: the first org whose id is the leader's +0x84 (LeaderState::homeOrgId), or -1.
// The chain and the interlude read it only for leaders some org names.
int leaderOrgIdx(const BattleState& state, int leaderIdx);

// The leader row 00408b70 resolves a leader id to: the last row holding it (no break), or -1.
int lastLeaderRowWithId(const BattleState& state, int id);

inline bool validSide(int side) { return side == 0 || side == 1; }

// Org +0xd0 != 99999, "the org has a unit", as 00408b70 re-derives it from the units still in
// the battle (bounds at the definition). The tiers 3/4 and the interlude's promotions read it.
bool orgHasUnit(const BattleState& state, int orgIdx);

// 0041de30: the id the next leader minted for `side` gets. Its per-side counter starts
// at 40000 (side 0, 004ed154) or 80000 (side 1, 004ed158), the loader raises it to the
// side's largest leader id (4d99e7..4d9a2f) and every mint takes counter + 1, so it is
// one above the larger of the base and the side's largest id in `leaders`. Another side
// has no counter: kNoneId.
int nextMintedLeaderId(std::span<const LeaderState> leaders, int side);

// One 00462cf0 call that reached a band (health 0..60 after the wound), in volley order.
// The shell shows notice 0x78 for 0..40 and asks 0x67 for a human-owned 41..60.
struct LeaderCasualtyEvent {
    int unitIdx = -1;
    int leaderIdx = -1;  // the struck leader (the unit's leader before any replacement)
    int side = 0;        // the struck unit's side (+0xb4), which picks the text against g_CurrentPlayer
    int health = 0;      // after the wound
    bool asked = false;       // 41..60 with a human owner: the 0x67 box is shown
    bool unanswered = false;  // asked with no answer left in leaderAnswersThisAttack: resolved as Yes
    bool replaced = false;
    bool operator==(const LeaderCasualtyEvent&) const = default;
};

// For its lifetime, the 0x67 answers rollLeaderCasualty consumes (BattleState::leaderAnswersThisAttack).
class LeaderAnswerScope {
public:
    LeaderAnswerScope(BattleState& state, std::vector<bool> answers) : state_(state) {
        state_.leaderAnswersThisAttack = {std::move(answers), 0};
    }
    ~LeaderAnswerScope() { state_.leaderAnswersThisAttack = {}; }
    LeaderAnswerScope(const LeaderAnswerScope&) = delete;
    LeaderAnswerScope& operator=(const LeaderAnswerScope&) = delete;

private:
    BattleState& state_;
};

// 00462b80: rolls the casualty chance of `unitIdx`'s leader, round(100 * (S * 3 + 1500)
// / 6000 * severity [+ 0.05 on a rear attack] [* 0.5 for an HQ, class 4]) with S the
// effective strength on current men (+0xbc), against rand()%100 (462c29); on a hit it
// subtracts rand()%130 (462c49) from the leader's health, floored at 0, counts a kill or
// a wound, and applies 00462cf0 (`casualty`): every band sets +0x94; 0..40 replaces, and
// 41..60 replaces on the owner's Yes. A computer owner answers Yes with no draw
// (00477660 -> 4776c5); a human owner's answer is the next of leaderAnswersThisAttack, or
// Yes, marked unanswered, when none is left. A replacement sets +0x90 (except at health
// 0) and calls selectAndReplaceLeader. `rolled` reports the hit, `replaced` the
// replacement; both stay false when the unit has no resolved leader.
struct LeaderCasualtyOutcome {
    bool rolled = false;
    bool replaced = false;
    std::optional<LeaderCasualtyEvent> casualty;
};
LeaderCasualtyOutcome rollLeaderCasualty(BattleState& state, int unitIdx, double severity, bool rearAttack,
                                         const SpreadTable& unitTypes, Rng& rng);

}  // namespace cwg2
