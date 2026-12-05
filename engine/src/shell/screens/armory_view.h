#pragma once

// Stage 42 seam (docs/superpowers/plans/2026-12-05-stage42-armory.md): the Armory's UI state, written
// by ArmoryScreen (lane C) and read by ArmoryPainter (lane D). Pins: re/export/stage42-evidence/
// pins-armory-screen.md ("AS") and pins-armory-paint.md ("AP").

#include <array>
#include <vector>

#include "gamedata/branch_rank.h"
#include "gamedata/roster.h"
#include "gamedata/spread.h"
#include "rules/armory.h"
#include "rules/campaign_army.h"

namespace cwg2 {

struct BattleState;
struct InterludeReport;

struct ArmoryView {
    bool midBattle = false;  // [0x4fe538]
    int side = 0;            // the human side
    int money = 0;           // 7d0fa8[side]
    int yearIndex = 0;       // 0..4

    // The tables. `leaders` is the BattleState whose leader rows the org commanders index (between
    // battles the parked state, mid-battle the live one). `deltas` is null mid-battle (all zero).
    const std::vector<OrgRecord>* orgs = nullptr;
    const BattleState* leaders = nullptr;
    const std::vector<CompactWeapon>* weapons = nullptr;  // CompactWeapon::tableRow indexes weaponTable
    const SpreadTable* weaponTable = nullptr;             // SPREAD/WEAPON.TXT
    const SpreadTable* unitTypes = nullptr;               // SPREAD/UNITTYPE.TXT
    const InterludeReport* deltas = nullptr;
    // Leader +4 / +0x7c (the slots' names and portraits): run.army.leaders between battles, roster.leaders
    // mid-battle; a leader past its end is a mint, read from BattleState::leaders.
    const std::vector<LeaderRecord>* leaderRecords = nullptr;
    const RankTable* ranks = nullptr;  // SPREAD/RANK.TXT: the ratings box's rank line (AP §6.2)

    // rules/armory.h's lists (org indices), the stock and the cards (weapon indices).
    std::vector<int> corps, divisions, brigades, stock, cards;
    int corpsPos = -1, divisionPos = -1, brigadePos = -1;  // [0x51547c/80/84]: list positions
    // [0x515470/74/78]: the slots' org indices, -1 for none. In a filter mode the corps and division are
    // the selected brigade's ancestors (+0x94/+0x9c), which need not be in the lists (AS §2.3).
    int corpsOrg = -1, divisionOrg = -1, brigadeOrg = -1;
    // Each stepper's pos (+0x24) and max (+0x20); min is 0. The thumb sprite 0x12 sits at
    // y = 371 + 9 + 30 * pos / max, and is not drawn when max == 0 (AP §6.4). The corps and division
    // steppers are drawn only in the chain mode.
    std::array<int, 3> thumbPos{};
    std::array<int, 3> thumbMax{};

    ArmoryFilter filter = ArmoryFilter::kChain;
    int page = 0;           // first card position on the page (multiple of 12)
    int selectedCard = -1;  // card position, [0x515494]

    std::array<bool, 3> slotPortrait{true, true, true};  // toggles 0x1e..0x20: portrait (1) or ratings box (0)
    bool brigadeExpanded = false;                        // toggle 0xb: 0 compact strip, 1 expanded block

    // The click id (0 done, 1/2 page, 7/8/9 Dismiss, 10 purchase) whose pressed frame the flash shows,
    // for its first 60 ms (AP §8); -1 otherwise.
    int pressedControl = -1;
};

}  // namespace cwg2
