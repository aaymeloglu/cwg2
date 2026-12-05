#include "shell/screens/armory_paint.h"

#include <algorithm>
#include <cstdlib>
#include <exception>
#include <string>

#include "assets/lbm.h"
#include "gamedata/branch_rank.h"
#include "render/blit.h"
#include "rules/battle_state.h"
#include "rules/campaign_interlude.h"
#include "rules/combat_basics.h"
#include "rules/orders.h"  // restCap
#include "rules/org_chart.h"
#include "shell/screen.h"
#include "shell/screens/battle_hud.h"
#include "ui/leader_portrait.h"
#include "ui/unit_panel_art.h"

namespace cwg2 {

namespace {

using namespace unit_panel_art;

// The WEAPPART sheet DAT_00505518, cut by 004ce090 from the table at 0x4fe540 {x, y, w, h, keyed}
// (bytes; AP §1.2). Keyed cuts treat colour 0 as transparent.
struct SheetCut {
    int x, y, w, h;
    bool keyed;
};
constexpr SheetCut kSheet[26] = {
    {0, 0, 183, 57, false},    {183, 0, 26, 22, false},   {209, 0, 26, 22, false},   {235, 0, 26, 22, false},
    {261, 0, 26, 22, false},   {287, 0, 26, 22, false},   {313, 0, 26, 22, false},   {339, 0, 26, 22, false},
    {365, 0, 26, 22, false},   {391, 0, 57, 18, false},   {448, 0, 57, 18, false},   {505, 0, 57, 18, false},
    {183, 29, 35, 22, false},  {218, 29, 35, 22, false},  {253, 29, 35, 22, false},  {288, 29, 35, 22, false},
    {0, 117, 183, 57, true},   {183, 117, 183, 57, true}, {366, 118, 9, 4, false},   {0, 420, 13, 58, false},
    {13, 420, 71, 58, false},  {557, 189, 63, 71, false}, {557, 117, 63, 71, false}, {0, 0, 182, 56, false},
    {0, 56, 65, 60, false},    {66, 56, 65, 60, false}};
enum SheetId : int {
    kCardFrame = 0,
    kFilterSelected = 1,  // 1..4, the inset frame; 5..8 normal
    kFilterNormal = 5,
    kDismiss = 9,
    kDismissPressed = 10,
    kDismissDisabled = 11,
    kPrevArrow = 0xc,
    kNextArrow = 0xd,
    // AP §8, the arrow quirk (bytes 4ce034/4ce036, 4ce076/4ce078): 0xe is the inset LEFT arrow and 0xf the
    // inset RIGHT one, and prev flashes 0xf, next 0xe. Harmless; ported.
    kInsetLeftArrow = 0xe,
    kInsetRightArrow = 0xf,
    kOutlineRed = 0x10,    // the brigade's current gun
    kOutlineWhite = 0x11,  // the selected card
    kThumb = 0x12,
    kSlotStrip = 0x13,
    kPortraitFrame = 0x14,
    kPanelRight = 0x15,
    kPanelLeft = 0x16,
    kPanelMiddle = 0x18,
    kPanelMiddlePressed = 0x19,
};

// WEAP_BIG (004ce090, AP §1.3): 174x22 opaque cells, cell i at (174*(i/21), 22*(i%21)). The art's pitch is
// 175, so columns 1-2 drift a pixel each: the original's cut, ported.
constexpr int kBigCellW = 0xae, kBigCellH = 0x16, kBigRows = 21, kBigCells = 63;
// MOUSE01's done cut (00453f70, AP §1.4): normal DAT_005812e6, pressed DAT_005812e0, 35x18 keyed.
constexpr CellXY kDoneSrc{0x1eb, 8}, kDonePressedSrc{0x1eb, 0x1e};
constexpr int kDoneW = 35, kDoneH = 18, kDoneX = 600, kDoneY = 0x1b9;

// The control ids of the click table (AS §3.1) whose pressed frame the flash shows (AP §8).
constexpr int kCtlDone = 0, kCtlPrev = 1, kCtlNext = 2, kCtlDismissFirst = 7, kCtlPurchase = 10;

// 004cc100 (AP §2): the price pictures, the arrows and the current gun.
constexpr int kPicturesY = 0x170, kPanelLeftX = 0x1ba, kPanelMiddleX = 0x1fc, kPanelRightX = 0x23e;
constexpr int kArrowY = 0x159, kPrevArrowX = 5, kNextArrowX = 600;
constexpr int kCurrentGunX = 0xcb, kCurrentGunY = 0x158, kCurrentBoxX = 0x18b;
constexpr int kCardsPerPage = 12;

// 004cc880 (AP §3.1): card origins, 3 columns 204 apart and 4 rows 85 apart.
constexpr int kCardX0 = 0x18, kCardY0 = 0x12, kCardDx = 0xcc, kCardDy = 0x55;

// 004cd1b0 (AP §5): the filters at x 0x52 + 27k, y 0x159. Button k shows its inset frame when the mode is
// kFilterMode[k]: infantry 1, cavalry 2, artillery 4, specialist 3.
constexpr int kFilterX0 = 0x52, kFilterDx = 27, kFilterY = 0x159;
constexpr ArmoryFilter kFilterMode[4] = {ArmoryFilter::kInfantry, ArmoryFilter::kCavalry, ArmoryFilter::kArtillery,
                                         ArmoryFilter::kSpecialist};

// 004cd3c0 (AP §6.1), per slot: the strip, the origin, the name clip and the sabre call.
constexpr int kSlotY = 0x171, kSlotNameY = 0x1ac, kSabreCallY = 0x192;
constexpr int kSlotStripX[3] = {5, 0x68, 0xcb};
constexpr int kSlotX[3] = {0x15, 0x79, 0xdd};
constexpr int kSlotNameRight[3] = {0x75, 0xd9, 0x13d};
constexpr int kSabreCallX[3] = {0x41, 0xa5, 0x109};
constexpr int kDismissY = 0x1b8;

// 004cd950 (AP §6.2): the box's value, delta and "??" columns and its last line.
constexpr int kBoxDeltaX = 0x31, kBoxUnknownX = 0x32, kBoxLastLineY = 0x3b, kBoxLastLineRight = 100;

// The list widgets (AS §2.1, §2.2): 9x52 at (7/106/205, 371); thumb at y + 9 + 30*pos/range.
constexpr int kListX[3] = {7, 106, 205};
constexpr int kListY = 371, kThumbTop = 9, kThumbTravel = 30;

// 004cc540 / 004ceb10 (AP §7): the plate origin and the two offsets the Armory moves.
constexpr int kStripX = 0x124, kStripY = 0x16f;
constexpr int kArmoryMpY = 8;           // battle kMpY 7
constexpr int kArmoryPipX = 0x19, kArmoryPipY = 0x1b;
constexpr int kArmoryStrengthBaseY = 0x2f;  // battle kStrengthBarBaseY 0x2e
constexpr int kStripNameX = 0x20, kStripNameY = 0x3d;
// 004ceb10's FP sits at +0x2e (raw-4ceb10.txt), the battle view's at +0x2f.
constexpr ExpandedStat kArmoryFpStat{"FP", 0x71, 0x2e, 0x7f, 2};
constexpr int kQualDeltaX = 0x51, kExpDeltaX = 0x7f;
// 004ceb10's weapon text branch: UNITTYPE ids 1006..1012 put the name on the upper line.
constexpr int kRangedTypeFirst = 1006, kRangedTypeLast = 1012;

// 004cce60's steps (decomp): singles 3 apart, then groups 5 apart, both leftward.
constexpr int kPipSingleLeft = 3, kPipGroupLeft = 5;

// FUN_004d5c80 -> 004d5cb0 (preserve ink, no kerning) in the rect left..right: 004d5cb0 breaks the text
// as wrapCentered does and places each line by its committed width w: align 0 at left, 1 at
// left + (right - left - w)/2, 2 at right - w. Every Armory rect is 10 px tall and its fonts 8 or 9, so only
// the first line fits (004d5cb0 stops at bottom < y + height).
enum class Align { kLeft = 0, kCentre = 1, kRight = 2 };
void drawInRect(IndexedFramebuffer& fb, const FontAtlas& font, int left, int right, int y, const std::string& s,
                Align a) {
    const std::vector<CenteredLine> lines = wrapCentered(font, s, right - left);
    if (lines.empty()) return;
    const int w = lines[0].width;
    const int x = a == Align::kLeft ? left : a == Align::kCentre ? left + (right - left - w) / 2 : right - w;
    font.drawTextPreserve(fb, x, y, lines[0].text, /*kern=*/false);
}

// 004cc2d0: the decimal digit count of |v|, 1 for 0.
int digitCount(int v) { return int(std::to_string(std::abs(v)).size()); }

const CompactWeapon* weaponAt(const ArmoryView& v, int weapon) {
    if (!v.weapons || weapon < 0 || size_t(weapon) >= v.weapons->size()) return nullptr;
    return &(*v.weapons)[size_t(weapon)];
}

// A WEAPON.TXT column of a compact weapon (g_WeaponTable's record field).
int weaponInt(const ArmoryView& v, int weapon, const char* header) {
    const CompactWeapon* w = weaponAt(v, weapon);
    if (!w || !v.weaponTable) return 0;
    return cellIntAt(*v.weaponTable, w->tableRow, findColumn(*v.weaponTable, header), 0);
}
std::string weaponString(const ArmoryView& v, int weapon, const char* header) {
    const CompactWeapon* w = weaponAt(v, weapon);
    if (!w || !v.weaponTable) return {};
    return cellStringAt(*v.weaponTable, w->tableRow, findColumn(*v.weaponTable, header), "");
}

// org +0x58: the UNITTYPE row of the org's type id, by 00408b70's first-match search; -1 none.
int unitTypeRow(const ArmoryView& v, const OrgRecord& org) {
    if (!v.unitTypes) return -1;
    const int id = findColumn(*v.unitTypes, "ID");
    for (size_t r = 0; r < v.unitTypes->rows.size(); ++r)
        if (cellIntAt(*v.unitTypes, int(r), id, -1) == org.unitTypeId) return int(r);
    return -1;
}
int unitTypeInt(const ArmoryView& v, const OrgRecord& org, const char* header, int fallback) {
    const int row = unitTypeRow(v, org);
    return row < 0 ? fallback : cellIntAt(*v.unitTypes, row, findColumn(*v.unitTypes, header), fallback);
}

// [0x515470/74/78]: slot k's org index, -1 for none.
int slotOrg(const ArmoryView& v, int k) {
    const int orgs[3] = {v.corpsOrg, v.divisionOrg, v.brigadeOrg};
    return orgs[k];
}

const OrgRecord* orgAt(const ArmoryView& v, int org) {
    if (!v.orgs || org < 0 || size_t(org) >= v.orgs->size()) return nullptr;
    return &(*v.orgs)[size_t(org)];
}

// org +0x68: the commander's BattleState::leaders index, -1 for a vacant command.
int commanderOf(const ArmoryView& v, int org) {
    if (!v.leaders || org < 0 || size_t(org) >= v.leaders->orgs.size()) return -1;
    const int idx = v.leaders->orgs[size_t(org)].commanderIdx;
    return idx >= 0 && size_t(idx) < v.leaders->leaders.size() ? idx : -1;
}
int commanderU6(const ArmoryView& v, int org) {
    const int idx = commanderOf(v, org);
    return idx < 0 ? 0 : v.leaders->leaders[size_t(idx)].u6;
}

// leader +4 and +0x7c: the file record's name and portrait, or a mint's own (past the records, as
// battle_hud.cpp reads a mint).
const std::string& leaderName(const ArmoryView& v, int idx) {
    if (v.leaderRecords && size_t(idx) < v.leaderRecords->size()) return (*v.leaderRecords)[size_t(idx)].name;
    return v.leaders->leaders[size_t(idx)].name;
}
int leaderPortrait(const ArmoryView& v, int idx) {
    if (v.leaderRecords && size_t(idx) < v.leaderRecords->size())
        return (*v.leaderRecords)[size_t(idx)].portraitGfxId;
    return v.leaders->leaders[size_t(idx)].portraitGfxId;
}

}  // namespace

ArmoryDerived armoryDerive(const ArmoryView& v) {
    ArmoryDerived d;
    const OrgRecord* brigade = orgAt(v, v.brigadeOrg);
    if (!brigade || !v.weapons) return d;
    d.currentWeapon = armoryCurrentWeapon(*brigade, *v.weapons);
    if (v.selectedCard >= 0 && size_t(v.selectedCard) < v.cards.size()) {
        const int w = v.cards[size_t(v.selectedCard)];
        d.tradeIn = armoryTradeIn(*brigade, w, *v.weapons);
        d.fullSupply = armoryFullSupplyCost(*brigade, w, *v.weapons);
    }
    return d;
}

std::array<ArmoryStatLine, 2> armoryStatBoxLines(int range, int power, int handToHand) {
    // 4ccf7f: Range > 1 takes the "R" / "AP" branch.
    // DEVIATION (#216): 004ccf30's "AP" reads +0x60 HandtoHand (4cd05e) where every other screen's "AP" reads
    // +0x5c Power (004ceb10 4cec54, the battle view); Andy ruled to show Power, so a player comparing guns
    // sees one AP value (re/notes/deviations.md row 23). Both of 004ccf30's callers take it: the cards and
    // the current gun's box (004ccf30(-1, ...)).
    if (range > 1) return {{{"R", range}, {"AP", power}}};
    return {{{"WP", power}, {"HH", handToHand}}};
}

int armoryOrgFirePower(const OrgRecord& org, int commanderU6, int power, int range) {
    const double a = double(commanderU6 + org.f8 + org.f9 + org.f10) * 0.01;  // 004ae9f0
    int s = organizationStrength(org.f6, org.f7, org.men);                      // 004aeb70
    double p = double(power);
    if (range <= 1) p *= 0.01;                                // 4ae98a jle; 0.01 at 4ea5a0
    else s = roundHalfAway(double(s) * 0.1111111111111111);  // 4ea5a8
    return roundHalfAway(double(s) * p * a * 0.01);
}

int armoryOrgMorale(const OrgRecord& org, int commanderU6, int moraleEffect) {
    // 2.0 / 1.5 / 1.5 / 2.5 / 2.5 at 004ea5c0/b8/b8/b0/b0, 0.1 at 004ea5c8; the attrition term is
    // round(0) = 0.
    const int base = roundHalfAway((double(org.f10) * 2.0 + double(org.f9) * 1.5 + double(commanderU6) * 1.5 +
                                    double(org.f7) * 2.5 + double(org.f6) * 2.5) *
                                   0.1);
    return std::clamp(moraleEffect + base, 1, 99);
}

int armorySabreValue(const LeaderState& leader) {
    // fild sum; fmul 0.1 (4ea7b0); fild health; fmul k (4ea7b8); fmulp; __ftol truncates.
    const int sum = 4 * leader.u6 + 3 * (leader.u7 + leader.u8);
    const double v = (double(sum) * 0.1) * (double(leader.health) * 0.010101010101010102);
    return std::clamp(int(v) * 10, 0, 1000);
}

bool ArmoryPainter::load(AppContext& ctx) {
    loaded_ = false;
    try {
        const auto pics = ctx.paths.picsDir();
        backdrop_ = loadLbm(pics / "WEAPPURC.LBM");
        weapPart_ = loadLbm(pics / "WEAPPART.LBM");
        weapBig_ = loadLbm(pics / "WEAP_BIG.LBM");
        weapSml_ = loadLbm(pics / "WEAP_SML.LBM");
        scrnPart_ = loadLbm(pics / "SCRNPART.LBM");
        mouse01_ = loadLbm(pics / "MOUSE01.LBM");
        portraits_[0] = loadLbm(pics / "CLEADER.LBM");
        portraits_[1] = loadLbm(pics / "ULEADER.LBM");
        const IndexedImage fonts = loadLbm(pics / "FONTS.LBM");
        menuFont_ = FontAtlas::carve(fonts, kMenuFontSpec);
        smallFont_ = FontAtlas::carve(fonts, kSmallFontSpec);
    } catch (const std::exception&) {
        return false;
    }
    // render_SetPaletteRange(0x5f41a0, 10, 0xec) with WEAP_BIG's CMAP (AP §1.1). Index 0 (WEAPPURC's rows
    // 460-479) shows black; nothing the Armory blits uses 1..9 or 246..255.
    std::array<Color, 256> pal = weapBig_.palette;
    pal[0] = Color{0, 0, 0};
    ctx.palette.setRange(pal, 10, 0xec);
    ctx.palette.setRange(pal, 0, 1);
    ctx.style.resolve(ctx.palette.master());
    loaded_ = true;
    return true;
}

void ArmoryPainter::sprite(IndexedFramebuffer& fb, int id, int x, int y) const {
    const SheetCut& c = kSheet[id];
    blitImageRect(fb, weapPart_, c.x, c.y, c.w, c.h, x, y, c.keyed);
}

void ArmoryPainter::paint(const ArmoryView& v, const ArmoryDerived& d, IndexedFramebuffer& fb) const {
    if (!loaded_) return;
    // WM_PAINT copies the backdrop whole, then calls 004cc100.
    blitImage(fb, backdrop_, 0, 0);

    // 1. The price pictures, always.
    sprite(fb, kPanelLeft, kPanelLeftX, kPicturesY);
    sprite(fb, v.pressedControl == kCtlPurchase ? kPanelMiddlePressed : kPanelMiddle, kPanelMiddleX, kPicturesY);
    sprite(fb, kPanelRight, kPanelRightX, kPicturesY);

    // 2. With a brigade: the page's cards, the arrows that can page, the current gun and its stat box.
    const int count = int(v.cards.size());
    if (orgAt(v, v.brigadeOrg)) {
        for (int pos = v.page; pos < std::min(v.page + kCardsPerPage, count); ++pos) drawCard(fb, v, d, pos);
        if (v.page > 0) sprite(fb, v.pressedControl == kCtlPrev ? kInsetRightArrow : kPrevArrow, kPrevArrowX, kArrowY);
        if (v.page + kCardsPerPage < count)
            sprite(fb, v.pressedControl == kCtlNext ? kInsetLeftArrow : kNextArrow, kNextArrowX, kArrowY);
        if (const auto cell = weaponPictureCell(weaponInt(v, d.currentWeapon, "Graphic ID")); cell && *cell < kBigCells)
            blitImageRect(fb, weapBig_, kBigCellW * (*cell / kBigRows), kBigCellH * (*cell % kBigRows), kBigCellW,
                          kBigCellH, kCurrentGunX, kCurrentGunY);
        drawStatBox(fb, v, d.currentWeapon, kCurrentBoxX, kCurrentGunY, /*raise=*/true);
    }

    // 3. The filter buttons (004cd1b0).
    for (int k = 0; k < 4; ++k) {
        const bool on = v.filter == kFilterMode[k];
        sprite(fb, (on ? kFilterSelected : kFilterNormal) + k, kFilterX0 + kFilterDx * k, kFilterY);
    }

    // 4. The price panels (004cc300).
    drawPrices(fb, v, d);
    // 5. The leader slots and the dismiss buttons (004cd3c0).
    drawLeaderSlots(fb, v);
    // 6. The brigade's stat block: the compact plate and 004cc540, or 004ceb10.
    if (orgAt(v, v.brigadeOrg)) {
        if (v.brigadeExpanded) drawExpandedBlock(fb, v, d);
        else drawCompactStrip(fb, v, d);
    }
    // 7. The list widgets (FUN_00448120).
    drawListThumbs(fb, v);
    // 8. Done.
    const CellXY done = v.pressedControl == kCtlDone ? kDonePressedSrc : kDoneSrc;
    blitImageRect(fb, mouse01_, done.x, done.y, kDoneW, kDoneH, kDoneX, kDoneY, /*colorKey0=*/true);
}

// 004cc880(pos), AP §3.1.
void ArmoryPainter::drawCard(IndexedFramebuffer& fb, const ArmoryView& v, const ArmoryDerived& d, int pos) const {
    const int s = pos - v.page;
    const int cx = kCardX0 + kCardDx * (s % 3), cy = kCardY0 + kCardDy * (s / 3);
    const int w = v.cards[size_t(pos)];
    const FontAtlas& font = *smallFont_;

    // 1. 004cc960: the frame, then one outline; the selected card's white wins over the current gun's red.
    sprite(fb, kCardFrame, cx, cy);
    if (pos == v.selectedCard) sprite(fb, kOutlineWhite, cx, cy);
    else if (w == d.currentWeapon) sprite(fb, kOutlineRed, cx, cy);
    // 2. 004cc9f0: the WEAP_BIG cell at +4,+4.
    if (const auto cell = weaponPictureCell(weaponInt(v, w, "Graphic ID")); cell && *cell < kBigCells)
        blitImageRect(fb, weapBig_, kBigCellW * (*cell / kBigRows), kBigCellH * (*cell % kBigRows), kBigCellW,
                      kBigCellH, cx + 4, cy + 4);
    // 3. 004ccbf0: the full name (col 3), clipped to +0x71.
    font.drawTextPreserveClipped(fb, cx + 5, cy + 0x1e, weaponString(v, w, "Weapon Name"), cx + 0x71);
    // 4. 004ccc50: "%s %d" of string 718 and 004ce1f0(w), the stock when the weapon's type and side are the
    // brigade's, else 0.
    const OrgRecord* brigade = orgAt(v, v.brigadeOrg);
    const CompactWeapon* cw = weaponAt(v, w);
    const bool ours = brigade && cw && cw->unitTypeId == brigade->unitTypeId && cw->side == brigade->side;
    const int avail = ours && size_t(w) < v.stock.size() ? v.stock[size_t(w)] : 0;
    font.drawTextPreserve(fb, cx + 8, cy + 0x2a, "Avail: " + std::to_string(avail));
    // 5-6. 004cccc0 / 004ccd70: "$" at +0x6f, then the bullet cost (+0x6c) and the price (+0x70)
    // right-aligned by 004d5bc0 at +0x89 (right bound +0x88). One line always fits the rect from +0x72: the
    // widest shipped price, 3 digits, is 18 px in 5e0660 (corpus WEAPON.TXT, max cost 564, bullet 37).
    font.drawTextPreserve(fb, cx + 0x6f, cy + 0x2a, "$");
    drawTextRightAligned(fb, font, cx + 0x89, cy + 0x2a, std::to_string(cw ? cw->bulletCost : 0));
    font.drawTextPreserve(fb, cx + 0x6f, cy + 0x1e, "$");
    drawTextRightAligned(fb, font, cx + 0x89, cy + 0x1e, std::to_string(cw ? cw->cost : 0));
    // 7. 004cce20: the Full Supply pips.
    drawPips(fb, v.side, cx + 0x69, cy + 0x27, cw ? cw->fullSupply : 0);
    // 8. The stat box.
    drawStatBox(fb, v, w, cx + 0x8e, cy + 0x1c, /*raise=*/false);
}

// 004ccf30(weapon, x, y, raise), AP §3.2: line 1 in (x+2..x+0x23, y+2), line 2 in (x+2..x+0x23, y'+0xe) with
// y' = y - 3 when raised; each a label at align 0 and "%d" at align 2.
void ArmoryPainter::drawStatBox(IndexedFramebuffer& fb, const ArmoryView& v, int weapon, int x, int y,
                                bool raise) const {
    const FontAtlas& font = *smallFont_;
    const std::array<ArmoryStatLine, 2> lines =
        armoryStatBoxLines(weaponInt(v, weapon, "Range"), weaponInt(v, weapon, "Power"),
                           weaponInt(v, weapon, "HandtoHand"));
    const int left = x + 2, right = x + 0x23;
    const int y1 = y + 2, y2 = (raise ? y - 3 : y) + 0xe;
    for (int i = 0; i < 2; ++i) {
        const int ly = i == 0 ? y1 : y2;
        drawInRect(fb, font, left, right, ly, lines[i].label, Align::kLeft);
        drawInRect(fb, font, left, right, ly, std::to_string(lines[i].value), Align::kRight);
    }
}

// 004cce60(x, y, n), AP §3.3: n % 5 singles at x, x-3, ..., then n / 5 groups continuing leftward 5 apart
// (decomp: the pen steps -3 after each single, -5 after each group). The battle strip runs the other way.
void ArmoryPainter::drawPips(IndexedFramebuffer& fb, int side, int x, int y, int n) const {
    int pen = x;
    for (int i = 0; i < n % 5; ++i, pen -= kPipSingleLeft)
        blitImageRect(fb, scrnPart_, kPipSingleSrcX[side], kPipSrcY, kPipW, kPipH, pen, y, /*colorKey0=*/true);
    for (int i = 0; i < n / 5; ++i, pen -= kPipGroupLeft)
        blitImageRect(fb, scrnPart_, kPipFullSrcX[side], kPipSrcY, kPipW, kPipH, pen, y, /*colorKey0=*/true);
}

// 004cc300, AP §4.
void ArmoryPainter::drawPrices(IndexedFramebuffer& fb, const ArmoryView& v, const ArmoryDerived& d) const {
    const FontAtlas& font = *menuFont_;
    drawInRect(fb, font, 0x1bc, 0x1f6, 0x1ac, "$" + std::to_string(v.money), Align::kRight);
    drawInRect(fb, font, 0x1dc, 0x254, 0x165, "Purchase:", Align::kCentre);  // string 706
    if (!d.tradeIn || !d.fullSupply) return;
    // The trade-in: |v| in 10 digit cells at (0x1fc, 0x1ac), yellow-green for a refund or zero, orange for a
    // cost; then its "$" right-aligned to 0x237 - 6 * digits.
    const int t = *d.tradeIn;
    drawPanelNumber(fb, *smallFont_, 0x1fc, 0x1ac, std::abs(t), 10, t < 0 ? kOrangeDigitStripX : kGreenDigitStripX);
    const int dx = 6 * digitCount(t);
    drawInRect(fb, font, 0x22d - dx, 0x237 - dx, 0x1ac, "$", Align::kRight);
    drawInRect(fb, font, 0x240, 0x27a, 0x1ac, "$" + std::to_string(*d.fullSupply), Align::kRight);
}

// 004cd3c0, AP §6.1.
void ArmoryPainter::drawLeaderSlots(IndexedFramebuffer& fb, const ArmoryView& v) const {
    for (int k = 0; k < 3; ++k) {
        const int org = slotOrg(v, k);
        if (!orgAt(v, org)) continue;
        // The corps and division strips draw in mode 0 only (4cd3d0, 4cd543); the brigade's always (4cd6e4).
        if (k == 2 || v.filter == ArmoryFilter::kChain) sprite(fb, kSlotStrip, kSlotStripX[k], kSlotY);
        const int x = kSlotX[k];
        if (!v.slotPortrait[size_t(k)]) {
            drawRatingsBox(fb, v, org, x, kSlotY);
            continue;
        }
        sprite(fb, kPortraitFrame, x, kSlotY);
        const int leader = commanderOf(v, org);
        if (leader < 0) continue;  // the original reads leader row 99999; never for a listed org
        // render_DrawTileCell at the origin, no inset; the sheet is the campaign side's.
        blitLeaderPortrait(fb, portraits_[size_t(v.side)], leaderPortrait(v, leader), x, kSlotY);
        menuFont_->drawTextPreserveClipped(fb, x, kSlotNameY, leaderName(v, leader), kSlotNameRight[k]);
        // 004cd2b0: full sabres from y + 10 upward 0xb apart, then the half, at x + 2.
        const LeaderRatingMarks marks = ratingMarksOf(armorySabreValue(v.leaders->leaders[size_t(leader)]));
        int y = kSabreCallY + 10;
        auto mark = [&](const CellXY& src) {
            blitImageRect(fb, scrnPart_, src.x, src.y, kSabreW, kSabreH, kSabreCallX[k] + 2, y, /*colorKey0=*/true);
            y -= kSabreStepY;
        };
        for (int i = 0; i < marks.full; ++i) mark(kSabreFullSrc[v.side]);
        if (marks.half) mark(kSabreHalfSrc[v.side]);
    }
    // The dismiss buttons (4cd830..4cd943), between battles only. The gate (004ce9d0/a30/a90) is the delta
    // table's dismissed flag; an org of -1 fails it (AS §3.2, "Dismiss with nothing selected").
    if (v.midBattle) return;
    for (int k = 0; k < 3; ++k) {
        const int org = slotOrg(v, k);
        const bool gate = v.deltas && org >= 0 && size_t(org) < v.deltas->orgDeltas.size() &&
                          !v.deltas->orgDeltas[size_t(org)].dismissed;
        const int id = !gate ? kDismissDisabled : v.pressedControl == kCtlDismissFirst + k ? kDismissPressed : kDismiss;
        sprite(fb, id, kSlotX[k], kDismissY);
    }
}

// 004cd950(L, x, y, dismissed), AP §6.2: the battle box's plate and rows, with raw values, a Hlth delta at
// +0x31 always, "??" when dismissed, no pips, and the rank or org line.
void ArmoryPainter::drawRatingsBox(IndexedFramebuffer& fb, const ArmoryView& v, int org, int x, int y) const {
    const CellXY plate = kPortraitPlateSrc[0][1];  // DAT_004f2cae, both sides
    blitImageRect(fb, scrnPart_, plate.x, plate.y, kPortraitPlateW, kPortraitPlateH, x, y);
    const int idx = commanderOf(v, org);
    if (idx < 0) return;  // the original reads leader row 99999; never for a listed org
    const LeaderState& L = v.leaders->leaders[size_t(idx)];
    const bool dismissed = v.deltas && size_t(org) < v.deltas->orgDeltas.size() &&
                           v.deltas->orgDeltas[size_t(org)].dismissed;
    const LeaderDelta delta = v.deltas && size_t(idx) < v.deltas->leaderDeltas.size()
                                  ? v.deltas->leaderDeltas[size_t(idx)]
                                  : LeaderDelta{};
    const FontAtlas& font = *smallFont_;
    const int values[4] = {L.u6, L.u7, L.u8, L.health};
    const int deltas[4] = {delta.u6, delta.u7, delta.u8, delta.heal};
    for (int row = 0; row < 4; ++row) {
        const int ry = y + kLeaderBoxRowY[row];
        drawTextRightAligned(fb, font, x + kLeaderBoxLabelX, ry, kLeaderBoxLabels[row]);
        if (dismissed) {
            drawTextRightAligned(fb, font, x + kBoxUnknownX, ry, "??");
            continue;
        }
        drawPanelNumber(fb, font, x + kLeaderBoxValueX, ry, values[row], 2);
        if (const int dv = deltas[row]; dv != 0)
            drawPanelNumber(fb, font, x + kBoxDeltaX, ry, dv, 2, dv >= 0 ? kOliveDigitStripX : kRedDigitStripX);
    }
    // The last line, clipped to x + 100: the rank name when the leader's org (+0x88) is a brigade, else that
    // org's name; nothing for an org of 99999 (the original reads row 99999).
    const std::optional<int> c = firstOrgWithId(*v.leaders, L.homeOrgId);
    const OrgRecord* home = c ? orgAt(v, *c) : nullptr;
    if (!home) return;
    std::string line = home->name;
    if (home->orgLevel == 2) {
        line.clear();
        if (v.ranks && L.rankIdx >= 0 && size_t(L.rankIdx) < v.ranks->rows.size() &&
            v.ranks->rows[size_t(L.rankIdx)].raw.size() > 1)
            line = v.ranks->rows[size_t(L.rankIdx)].raw[1];
    }
    menuFont_->drawTextPreserveClipped(fb, x, y + kBoxLastLineY, line, x + kBoxLastLineRight);
}

// The compact plate and 004cc540 (+004cca60, 004ccb70), AP §7.1: the battle strip from the org record,
// with the campaign side's cells, the battle tiers by day, and the four differences marked.
void ArmoryPainter::drawCompactStrip(IndexedFramebuffer& fb, const ArmoryView& v, const ArmoryDerived& d) const {
    const int org = v.brigadeOrg;
    const OrgRecord& o = *orgAt(v, org);
    const int side = v.side;
    const int sx = kStripX, sy = kStripY;
    const FontAtlas& font = *smallFont_;
    const CellXY plate = kPlateSrc[0][0];  // DAT_004f2cb5, left compact, both sides
    blitImageRect(fb, scrnPart_, plate.x, plate.y, kPlateW, kPlateH, sx, sy);

    for (const IconCell& c : kIconCells)
        blitImageRect(fb, scrnPart_, kIconSrcX[side], c.srcY, kIconW, c.h, sx + kIconDstX, sy + c.dstY);
    if (const int mp = unitTypeInt(v, o, "MP", kMovePointsHidden); mp < kMovePointsHidden)
        drawPanelNumber(fb, font, sx + kMpX, sy + kArmoryMpY, mp, 3);  // != battle +7
    drawPips(fb, side, sx + kArmoryPipX, sy + kArmoryPipY, o.f11);    // right to left, != battle
    const int u6 = commanderU6(v, org);
    const int fp = armoryOrgFirePower(o, u6, weaponInt(v, d.currentWeapon, "Power"), weaponInt(v, d.currentWeapon, "Range"));
    drawPanelNumber(fb, font, sx + kFpX, sy + kFpY, fp, 3);

    // Figurines org, health, morale by the battle tiers with no night offset (004ce8d0/890/800).
    const int morale = armoryOrgMorale(o, u6, weaponInt(v, d.currentWeapon, "Morale effect"));
    const struct {
        Figurine kind;
        int frame;
    } figs[3] = {{kOrgFig, orgFigurineFrame(o.f6, false)},
                 {kHealthFig, healthFigurineFrame(o.f7, false)},
                 {kMoraleFig, moraleFigurineFrame(morale, false)}};
    for (const auto& f : figs)
        blitImageRect(fb, weapPart_, kFigurineGroupX[side][f.kind] + f.frame * kWeapCellW, kFigurineDayY,
                      kWeapCellW, kWeapCellH, sx + kFigurineX[f.kind], sy + kFigurineY);
    // The type card: UNITTYPE Gfx id (col 5) clamped 0..3, != battle col 14 (AP §7.1, a harmless quirk).
    const int card = std::clamp(unitTypeInt(v, o, "Gfx id#", 0), 0, 3);
    blitImageRect(fb, weapPart_, kCardBaseX[side] + card * kWeapCellW, kCardDayY, kWeapCellW, kWeapCellH, sx + kCardX,
                  sy + kCardY);
    drawPanelNumber(fb, font, sx + kStrengthNumX, sy + kStrengthNumY, o.f14, 4);  // +0x8c raw, != battle
    menuFont_->drawTextPreserve(fb, sx + kStripNameX, sy + kStripNameY, o.name);

    // 004cca60: the meter frames, then org, health and morale fills, all by the 0047a0c0 tiers (!= battle
    // morale, 0047a030).
    for (const int mx : kMeterX)
        blitImageRect(fb, scrnPart_, kMeterFrameSrcX, kStripCellSrcY, kMeterFrameW, kMeterFrameH, sx + mx,
                      sy + kMeterFrameY);
    const int fills[3] = {o.f6, o.f7, morale};
    for (int i = 0; i < 3; ++i)
        stampVerticalBar(fb, scrnPart_, kMeterFillSrcX + 3 * meterFillTier(fills[i]), kMeterFrameW, fills[i],
                         sx + kMeterX[i], sy + kMeterBaseY);
    // 004ccb70: men (+0x8c) then 004ce910's effective strength, over the original men (+0x88), base +0x2f.
    stampVerticalBar(fb, scrnPart_, kStrengthMenSrcX, kStrengthW, strengthBarValue(o.f14, o.men),
                     sx + kStrengthBarX, sy + kArmoryStrengthBaseY);
    stampVerticalBar(fb, scrnPart_, kStrengthEffSrcX, kStrengthW,
                     strengthBarValue(organizationStrength(o.f6, o.f7, o.f14), o.men), sx + kStrengthBarX,
                     sy + kArmoryStrengthBaseY);
}

// 004ceb10, AP §7.2 (bytes, raw-4ceb10.txt): the battle expanded block from the org record.
void ArmoryPainter::drawExpandedBlock(IndexedFramebuffer& fb, const ArmoryView& v, const ArmoryDerived& d) const {
    const int org = v.brigadeOrg;
    const OrgRecord& o = *orgAt(v, org);
    const int sx = kStripX, sy = kStripY;
    const FontAtlas& font = *smallFont_;
    const CellXY plate = kPlateSrc[0][1];  // DAT_004f2cb6, left expanded, both sides
    blitImageRect(fb, scrnPart_, plate.x, plate.y, kPlateW, kPlateH, sx, sy);

    // The weapon: WEAP_SML cell, then the text branch on the weapon's UnitType (+8), not on Range.
    const int w = d.currentWeapon;
    if (const auto cell = weaponPictureCell(weaponInt(v, w, "Graphic ID")); cell)
        blitImageRect(fb, weapSml_, kWeapSmlCellW * (*cell / kWeapSmlRows), kWeapSmlCellH * (*cell % kWeapSmlRows),
                      kWeapSmlCellW, kWeapSmlCellH, sx + kWeapPicX, sy + kWeapPicY, /*colorKey0=*/true);
    const CompactWeapon* cw = weaponAt(v, w);
    const bool ranged = cw && cw->unitTypeId >= kRangedTypeFirst && cw->unitTypeId <= kRangedTypeLast;
    const int power = weaponInt(v, w, "Power");
    const std::string upper = ranged ? "R " + std::to_string(weaponInt(v, w, "Range")) : std::to_string(power);
    const std::string lower =
        ranged ? "AP " + std::to_string(power) : std::to_string(weaponInt(v, w, "HandtoHand"));
    font.drawTextPreserve(fb, sx + kWeapNameX, sy + (ranged ? kWeapUpperY : kWeapLowerY), weaponString(v, w, "Nickname"));
    drawTextRightAligned(fb, font, sx + kWeapNumX, sy + kWeapUpperY, upper);
    drawTextRightAligned(fb, font, sx + kWeapNumX, sy + kWeapLowerY, lower);

    // Labels (align 0), values (black digits), and the Qual / Exp deltas (olive or red, when nonzero).
    auto stat = [&](const ExpandedStat& st, std::optional<int> value) {
        font.drawTextPreserve(fb, sx + st.labelX, sy + st.labelY, st.label, /*kern=*/false);
        if (value) drawPanelNumber(fb, font, sx + st.valueX, sy + st.labelY, *value, st.width);
    };
    auto delta = [&](int dx, int dy, int dv) {
        if (dv != 0) drawPanelNumber(fb, font, sx + dx, sy + dy, dv, 2, dv >= 0 ? kOliveDigitStripX : kRedDigitStripX);
    };
    const int u6 = commanderU6(v, org);
    const OrgDelta od = v.deltas && size_t(org) < v.deltas->orgDeltas.size() ? v.deltas->orgDeltas[size_t(org)]
                                                                               : OrgDelta{};
    stat(kOrgStat, o.f6);
    stat(kHlthStat, o.f7);
    stat(kMorStat, armoryOrgMorale(o, u6, weaponInt(v, w, "Morale effect")));
    stat(kQualStat, o.f9);
    delta(kQualDeltaX, kQualStat.labelY, od.f9);
    stat(kExpStat, o.f10);
    delta(kExpDeltaX, kExpStat.labelY, od.f10);
    stat(kMenStat, o.men);
    drawPanelNumber(fb, font, sx + kMenNowX, sy + kMenStat.labelY, o.f14, kMenStat.width);
    const int mp = unitTypeInt(v, o, "MP", kMovePointsHidden);
    stat(kMpStat, mp < kMovePointsHidden ? std::optional<int>(mp) : std::nullopt);
    stat(kSpStat, o.f11);
    stat(kArmoryFpStat, armoryOrgFirePower(o, u6, power, weaponInt(v, w, "Range")));

    // The underlines: Org / Hlth equal to the rest cap (restCap; 0.5 / 1.4 at 4ea7d8 / 4ea7e0) over the
    // org's raw commander u7 (+0x6c), the original men (+0x88) and the men (+0x8c).
    const int idx = commanderOf(v, org);
    if (const std::optional<int> cap = idx < 0 ? std::nullopt : restCap(v.leaders->leaders[size_t(idx)].u7, o.men, o.f14)) {
        const struct {
            int value, y;
        } marks[2] = {{o.f6, kOrgStat.labelY}, {o.f7, kHlthStat.labelY}};
        for (const auto& m : marks)
            if (m.value == *cap)
                font.drawTextPreserve(fb, sx + kUnderlineX, sy + m.y + kUnderlineDy,
                                      std::string(std::to_string(m.value).size(), '-'), /*kern=*/false);
    }
    // The last line: the org's field 2 (+0x2c), the command-structure string, kerned.
    if (o.raw.size() > 2) menuFont_->drawTextPreserve(fb, sx + kStripNameX, sy + kStripNameY, o.raw[2]);
}

// FUN_00448120 over the three widgets (AS §2.2, AP §6.4): the thumb only, at y + 9 + 30*pos/max (min is 0),
// none when max is 0. Lists 0 and 1 only in mode 0.
void ArmoryPainter::drawListThumbs(IndexedFramebuffer& fb, const ArmoryView& v) const {
    for (int k = 0; k < 3; ++k) {
        if (k < 2 && v.filter != ArmoryFilter::kChain) continue;
        const int max = v.thumbMax[size_t(k)];
        if (max == 0) continue;
        sprite(fb, kThumb, kListX[k], kListY + kThumbTop + kThumbTravel * v.thumbPos[size_t(k)] / max);
    }
}

}  // namespace cwg2
