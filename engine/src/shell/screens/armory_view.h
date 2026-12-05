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
    // mid-battle; a leader past its end is a mint, read from BattleState::leaders (lane D).
    const std::vector<LeaderRecord>* leaderRecords = nullptr;
    const RankTable* ranks = nullptr;  // the ratings box's rank line (AP §6.2)

    // rules/armory.h's lists (org indices), the stock and the cards (weapon indices).
    std::vector<int> corps, divisions, brigades, stock, cards;
    int corpsPos = -1, divisionPos = -1, brigadePos = -1;  // [0x51547c/80/84]: list positions; -1 empty
    // [0x515470/74/78]: the corps, division and brigade org indices, -1 none. In a filter mode the corps and
    // division are the brigade's +0x94/+0x9c, not list entries (AS §2.3), so they are not the positions'.
    std::array<int, 3> slotOrg{-1, -1, -1};
    std::array<int, 3> thumbPos{};                         // each stepper's drawn thumb position (AS §2)

    ArmoryFilter filter = ArmoryFilter::kChain;
    int page = 0;           // first card position on the page (multiple of 12)
    int selectedCard = -1;  // card position, [0x515494]

    std::array<bool, 3> slotPortrait{true, true, true};  // toggles 0x1e..0x20: portrait (1) or ratings box (0)
    bool brigadeExpanded = false;                        // toggle 0xb: 0 compact strip, 1 expanded block

    int pressedControl = -1;  // the control id whose pressed frame the flash shows (AP §8), or -1
};

}  // namespace cwg2
