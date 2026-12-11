#include "shell/screens/armory_screen.h"

#include <algorithm>
#include <exception>
#include <utility>

#include "rules/battle_state.h"
#include "rules/campaign_interlude.h"
#include "rules/campaign_run.h"
#include "shell/campaign_flow.h"
#include "shell/prefs.h"
#include "shell/screen_manager.h"
#include "shell/sfx_player.h"
#include "shell/ui_widget_list.h"
#include "ui/font_atlas.h"

namespace cwg2 {

namespace {

// The original's once-per-run flag for the tips modal, [0x4fe53c] (AS §5.1): set at the first open,
// never saved, so the tips can show again only in a new run of the program.
bool g_tipsShown = false;

// 0x4fe748: the three widgets' rects (AS §2.1).
constexpr std::array<int, 3> kStepperX{7, 106, 205};
constexpr int kStepperY = 371;

// MOUSE02 frames (AS §4.2): cursor id 6 is frame 5, a white sabre; elsewhere id 0, frame 0, the hand.
constexpr int kCursorHand = 0;
constexpr int kCursorSabre = 5;

// The message bar, MessageBarClass 0x348 at (301,439); input_DrawMsgBarText draws at +(20,6) (AS §4.1).
constexpr int kHelpTextX = 321, kHelpTextY = 445;

// The tips modal's panel: wide enough that 721 keeps its own line breaks (AS §5.1).
constexpr int kTipsPanelW = 560;

// The id-13 "Weapon Purchase" row of SPREAD/MUSIC.TXT, four tunes (AS §7; corpus).
const std::vector<std::string> kArmoryMusic{"INTMUSIC.WAV", "BATLCRY.WAV", "JOHNY.WAV", "INTMUSIC.WAV"};

// The help ids 004cf890 tests (AS §4.1).
constexpr int kHelpAllTypes = 0xcce;  // 670 "Purchase Weapons for All Unit Types"

// One message-bar area of state_BuildPhaseControls case 0x3da (0043d060, decomp lines 283-373), inclusive
// bounds, in registration order (the first match wins on a shared edge). `cursor` marks the 42 that also
// carry a sabre cursor area (all but 0xcbf, 0xcc0 and 0xcc1; AS §4.2).
struct HelpArea {
    int id;
    int x0, y0, x1, y1;
    const char* text;
    bool cursor = true;
};

std::vector<HelpArea> buildHelpAreas() {
    std::vector<HelpArea> a;
    constexpr int kCardX[3] = {24, 228, 432};
    constexpr int kCardY[4] = {18, 103, 188, 273};
    for (int row = 0; row < 4; ++row)
        for (int col = 0; col < 3; ++col)
            a.push_back({0xcc2 + row * 3 + col, kCardX[col], kCardY[row], kCardX[col] + 174, kCardY[row] + 46,
                         "Select a weapon to purchase"});  // 138
    a.push_back({0x803, 5, 345, 40, 367, "Get previous page of information"});  // 126
    a.push_back({0x802, 600, 345, 635, 367, "Get next page of information"});   // 125
    for (int i = 0; i < 3; ++i)
        a.push_back({0xccf + i, 21 + 100 * i, 440, 78 + 100 * i, 458, "Dismiss this Leader"});  // 141
    a.push_back({0x817, 82, 345, 108, 367, "Purchase Weapons for Infantry"});     // 134
    a.push_back({0x819, 109, 345, 135, 367, "Purchase Weapons for Cavalry"});     // 136
    a.push_back({0x818, 136, 345, 162, 367, "Purchase Weapons for Artillery"});   // 135
    a.push_back({0x81a, 163, 345, 189, 367, "Purchase Weapons for Specialists"}); // 137
    a.push_back({0xcbc, 21, 369, 90, 426, "Corps Commander, Press to Toggle Data"});  // 671
    a.push_back({0xcd2, 4, 369, 17, 382, "Previous Corps"});                          // 711
    a.push_back({0xcd3, 4, 415, 17, 428, "Next Corps"});                              // 708
    a.push_back({0xcd4, 4, 382, 17, 413, "Select a Corps"});                          // 709
    a.push_back({0xcbd, 121, 369, 190, 426, "Div. Commander, Press to Toggle Data"}); // 672
    a.push_back({0xcd5, 104, 369, 117, 382, "Previous Division"});                    // 714
    a.push_back({0xcd6, 104, 415, 117, 428, "Next Division"});                        // 712
    a.push_back({0xcd7, 104, 382, 117, 413, "Select a Division"});                    // 713
    a.push_back({0xcbe, 221, 369, 290, 426, "Unit Commander, Press To Toggle Data"}); // 673
    a.push_back({0xcd8, 204, 369, 217, 382, "Previous Brigade"});                     // 717
    a.push_back({0xcd9, 204, 415, 217, 428, "Next Brigade"});                         // 715
    a.push_back({0xcda, 204, 382, 217, 413, "Select a Brigade"});                     // 716
    a.push_back({0x408, 295, 371, 323, 389, "Movement Points Remaining"});            // 96
    a.push_back({0x40a, 295, 389, 323, 406, "Unit's Supply Points"});                 // 98
    a.push_back({0x409, 295, 406, 323, 423, "Unit's Firepower"});                     // 97
    a.push_back({0x402, 324, 371, 344, 423, "Unit's Organization"});                  // 101
    a.push_back({0x401, 352, 371, 372, 423, "Unit's Health"});                        // 100
    a.push_back({0x400, 380, 371, 400, 423, "Unit's Morale"});                        // 99
    a.push_back({0x403, 407, 371, 427, 423, "Unit Type"});                            // 102
    a.push_back({0xcbf, 203, 345, 377, 367, "Selected Brigade's Current Weapon", false});  // 674
    a.push_back({0xcc0, 442, 368, 505, 439, "Army Supply", false});                         // 675
    a.push_back({0x820, 508, 368, 573, 428, "Purchase the Selected Weapon"});               // 143
    a.push_back({0xcc1, 574, 368, 637, 439, "Bullet Cost for Full Supply", false});         // 676
    a.push_back({0x804, 600, 441, 635, 459, "Exit this screen and continue"});              // 127
    return a;
}

const std::vector<HelpArea>& helpAreas() {
    static const std::vector<HelpArea> kAreas = buildHelpAreas();
    return kAreas;
}

int helpAreaAt(int x, int y) {
    const std::vector<HelpArea>& a = helpAreas();
    for (size_t i = 0; i < a.size(); ++i)
        if (x >= a[i].x0 && x <= a[i].x1 && y >= a[i].y0 && y <= a[i].y1) return int(i);
    return -1;
}

const char* helpString(int id) {
    if (id == kHelpAllTypes) return "Purchase Weapons for All Unit Types";
    for (const HelpArea& a : helpAreas())
        if (a.id == id) return a.text;
    return "";
}

}  // namespace

// ---------------------------------------------------------------------------------------------------
// ArmoryStepper (AS §2.2; bytes 448b00..448e40)

bool ArmoryStepper::contains(int px, int py) const { return widgetHit(Rect{x_, y_, kW, kH}, px, py); }

int ArmoryStepper::partAt(int px, int py) const {
    if (!contains(px, py)) return kNone;
    const int rel = py - y_;
    if (rel < kW) return kUp;
    if (rel > kH - kW) return kDown;
    const int range = max_;  // max - min, min 0
    if (range == 0) return kNone;
    const int t = (kH - 2 * kW - 4) * pos_ / range + kW - 4;
    if (rel < t) return kPageUp;
    if (rel > t + 12) return kPageDown;
    return kThumb;
}

int ArmoryStepper::dragPos(int py) const {
    const int rel = py - y_;
    return ((kH - 33) / 2 + (rel - 16) * max_) / (kH - 33);  // + min (0); C truncation
}

void ArmoryStepper::press(int px, int py) {
    part_ = partAt(px, py);
    pressedPart_ = part_;
    captured_ = true;
    steppedSincePress_ = false;
}

void ArmoryStepper::step(int px, int py, double nowMs) {
    if (!captured_) return;
    if (!widgetRepeatDue(lastStepMs_, nowMs, kRepeatMs)) return;  // 004485b0
    steppedSincePress_ = true;
    if (part_ != kThumb) part_ = partAt(px, py);
    if (part_ != kNone && part_ != pressedPart_) part_ = kNone;
    int delta = 0;
    switch (part_) {
        case kUp: delta = -1; break;
        case kDown: delta = 1; break;
        case kPageUp:    // -page: the Armory's page +0x38 is 0, so the trough does nothing
        case kPageDown: delta = 0; break;
        case kThumb: delta = dragPos(py) - pos_; break;
        default: break;
    }
    // 00447c80: below min gives min, at or above max gives max.
    const int v = pos_ + delta;
    pos_ = v < 0 ? 0 : (v >= max_ ? max_ : v);
}

void ArmoryStepper::release(int px, int py, double nowMs) {
    if (captured_ && !steppedSincePress_) step(px, py, nowMs);
    part_ = kNone;
    pressedPart_ = kNone;
    captured_ = false;
}

// ---------------------------------------------------------------------------------------------------
// ArmoryCalls

ArmoryCalls ArmoryCalls::defaults() {
    ArmoryCalls c;
    c.corps = armoryCorps;
    c.divisions = armoryDivisions;
    c.brigades = armoryBrigades;
    c.currentWeapon = armoryCurrentWeapon;
    c.cards = armoryCards;
    c.stock = armoryStock;
    c.tradeIn = armoryTradeIn;
    c.purchase = armoryPurchase;
    c.canDismiss = armoryCanDismiss;
    c.dismiss = armoryDismiss;
    return c;
}

// ---------------------------------------------------------------------------------------------------
// ArmoryScreen

const std::vector<ArmoryScreen::ClickRow>& ArmoryScreen::clickRows() {
    static const std::vector<ClickRow> kRows = [] {
        // 0x4fe788, stride 0x28 (bytes). Rows 27-29 are all zero and never hit.
        std::vector<ClickRow> r{{0, {600, 441, 34, 17}},  {1, {5, 345, 35, 22}},   {2, {600, 345, 35, 22}},
                                {3, {82, 345, 26, 22}},   {5, {136, 345, 26, 22}}, {4, {109, 345, 26, 22}},
                                {6, {163, 345, 26, 22}},  {7, {21, 440, 57, 18}},  {8, {121, 440, 57, 18}},
                                {9, {221, 440, 57, 18}},  {10, {509, 367, 62, 58}}, {11, {292, 367, 143, 59}}};
        constexpr int kCardX[3] = {24, 228, 432};
        constexpr int kCardY[4] = {18, 103, 188, 273};
        for (int i = 0; i < 12; ++i) r.push_back({0x12 + i, {kCardX[i % 3], kCardY[i / 3], 180, 67}});
        for (int i = 0; i < 3; ++i) r.push_back({0x1e + i, {21 + 100 * i, 369, 69, 57}});
        return r;
    }();
    return kRows;
}

std::array<ArmoryStepper, 3> ArmoryScreen::makeSteppers() {
    return {ArmoryStepper(kStepperX[0], kStepperY), ArmoryStepper(kStepperX[1], kStepperY),
            ArmoryStepper(kStepperX[2], kStepperY)};
}

void ArmoryScreen::resetTipsShownForTest() { g_tipsShown = false; }

ArmoryScreen::ArmoryScreen() = default;

ArmoryScreen::ArmoryScreen(ArmoryMidBattle inputs) : midBattle_(true), mid_(std::move(inputs)) {}

std::unique_ptr<Screen> makeArmoryScreen(const AppContext&) { return std::make_unique<ArmoryScreen>(); }

std::string ArmoryScreen::windowTitle(AppContext& ctx) {
    const auto s = sources(ctx);
    if (!s.money) return kDefaultTitle;
    const auto& name = ctx.campaign ? ctx.campaign->info.fullName : mid_.scenarioName;
    return "Civil War Generals II     " + name + "    Army Supply = " + std::to_string(*s.money);
}

ArmoryScreen::Sources ArmoryScreen::sources(AppContext& ctx) {
    Sources s;
    s.orgs = &noOrgs_;
    if (midBattle_) {
        s.orgs = &mid_.orgs;
        s.state = mid_.state;
        s.money = &mid_.money;
        s.side = mid_.side;
        s.yearIndex = mid_.yearIndex;
        s.leaderRecords = mid_.leaderRecords;
        s.ranks = mid_.ranks;
        return s;
    }
    if (!ctx.campaign || !ctx.campaign->endedBattle) return s;
    CampaignRun& run = *ctx.campaign;
    EndedBattle& ended = *run.endedBattle;
    s.orgs = &run.army.orgs;
    s.state = &ended.state;
    s.side = run.side == 1 ? 1 : 0;
    // AL §1.4, plan ruling 4: the money between battles is the parked battle's 7d0fa8[side].
    s.money = &ended.state.losses.weaponCostCaptured[size_t(s.side)];
    s.deltas = &run.report;
    s.run = &run;
    s.yearIndex = ended.yearIndex;  // plan ruling 5
    s.leaderRecords = &run.army.leaders;
    s.ranks = &ranks_;
    return s;
}

void ArmoryScreen::selectCorps(const Sources& s, int i) {
    // 004ce590 (bytes): the clamp raises a negative index to 0 first, then lowers it to n - 1, so an empty
    // list leaves -1. A -1 returns before the widget's max is written.
    view_.corps = calls_.corps(*s.orgs, s.side);
    const int n = int(view_.corps.size());
    if (i < 0) i = 0;
    if (i >= n) i = n - 1;
    view_.corpsPos = i;
    if (i < 0) {
        view_.corpsOrg = view_.divisionOrg = view_.brigadeOrg = -1;
        return;
    }
    view_.corpsOrg = view_.corps[size_t(i)];
    view_.divisions = calls_.divisions(*s.orgs, view_.corpsOrg);
    selectDivision(s, 0);
    // R1 (plan ruling 2, faithful): the division widget's position is left alone.
    steppers_[0].setMax(view_.filter == ArmoryFilter::kChain ? n - 1 : 0);
}

void ArmoryScreen::selectDivision(const Sources& s, int i) {
    // 004ce610 (bytes): the same clamp over the division list 004ae790 last built.
    const int n = int(view_.divisions.size());
    if (i < 0) i = 0;
    if (i >= n) i = n - 1;
    view_.divisionPos = i;
    if (i < 0) {
        view_.divisionOrg = view_.brigadeOrg = -1;
        return;
    }
    view_.divisionOrg = view_.divisions[size_t(i)];
    view_.brigades = calls_.brigades(*s.orgs, unitTypes_, s.side, view_.divisionOrg, view_.filter);
    selectBrigade(s, 0);
    steppers_[2].setPos(0);
    steppers_[1].setMax(view_.filter == ArmoryFilter::kChain ? n - 1 : 0);
}

void ArmoryScreen::selectBrigade(const Sources& s, int i) {
    // 004ce6a0 (bytes 4ce6a0..4ce79e).
    const int n = int(view_.brigades.size());
    if (i < 0) i = 0;
    if (i >= n) i = n - 1;
    view_.brigadePos = i;
    if (i < 0) {
        // The page and the selected card are left as they were; the card count drops to 0.
        view_.brigadeOrg = -1;
    } else {
        view_.brigadeOrg = view_.brigades[size_t(i)];
        rebuildCards(s);
        // 004ce1a0(map[org +0x60]): the current weapon's card; then 004ce000(sel - sel % 12).
        const int current = calls_.currentWeapon((*s.orgs)[size_t(view_.brigadeOrg)], weapons_);
        const auto it = std::find(view_.cards.begin(), view_.cards.end(), current);
        const int sel = (current < 0 || it == view_.cards.end()) ? -1 : int(it - view_.cards.begin());
        view_.selectedCard = sel;
        view_.page = sel - sel % 12;  // C remainder: -1 gives page 0
    }
    rebuildCards(s);
    if (view_.filter != ArmoryFilter::kChain && view_.brigadeOrg >= 0) {
        // A filtered brigade shows its own chain: corps +0x94 and division +0x9c, the ancestor indices.
        const std::array<int, 3> chain = orgAncestorIndices(*s.orgs)[size_t(view_.brigadeOrg)];
        view_.corpsOrg = chain[0];
        view_.divisionOrg = chain[1];
        steppers_[0].setMax(0);
        steppers_[1].setMax(0);
    }
    steppers_[2].setMax(view_.brigadeOrg >= 0 ? n - 1 : 0);
}

void ArmoryScreen::rebuildCards(const Sources& s) {
    // 004cde90: no brigade, no cards.
    if (view_.brigadeOrg < 0)
        view_.cards.clear();
    else
        view_.cards = calls_.cards((*s.orgs)[size_t(view_.brigadeOrg)], view_.stock, weapons_);
}

void ArmoryScreen::cascadeCheck(const Sources& s) {
    // ui_WeaponsWndProc's prologue (decomp lines 17-28): each widget whose position moved since it was
    // last seen re-runs its step of the cascade (004cf6d0/700/730), corps first.
    for (int w = 0; w < 3; ++w) {
        const int pos = steppers_[size_t(w)].pos();
        if (pos == lastSeen_[size_t(w)]) continue;
        if (w == 0) selectCorps(s, pos);
        if (w == 1) selectDivision(s, pos);
        if (w == 2) selectBrigade(s, pos);
        lastSeen_[size_t(w)] = pos;
    }
}

void ArmoryScreen::enter(AppContext& ctx) {
    done_ = false;
    flash_ = {};
    tips_.reset();
    confirm399_.reset();
    clockMs_ = 0;
    helpArea_ = -1;
    helpText_.clear();
    sfxRows_.clear();
    steppers_ = makeSteppers();
    view_ = ArmoryView{};
    view_.midBattle = midBattle_;

    try {
        ArmyTables t = loadArmyTables(ctx.paths);
        unitTypes_ = std::move(t.unitTypes);
        weaponTable_ = std::move(t.weapons);
        ranks_ = std::move(t.ranks);
    } catch (const std::exception&) {
        unitTypes_ = SpreadTable{};
        weaponTable_ = SpreadTable{};
        ranks_ = RankTable{};
    }
    weapons_ = compactWeapons(weaponTable_);
    try {
        soundFx_ = loadSoundFx(ctx.paths.spreadDir() / "SOUNDFX.TXT");
    } catch (const std::exception&) {
        soundFx_ = SoundFxTable{};
    }
    // The art and its palette (render_SetPaletteRange(0x5f41a0, 10, 0xec)) are the painter's.
    painterLoaded_ = painter_.load(ctx);
    ctx.style.resolve(ctx.palette.master());
    modalStyle_.resolve(ctx.palette.master());

    // 004cdf50 (AS §2.3). Its zeroing of rows 0..99 of the dismissed flags is not ported: every flag is
    // already 0 at every open (AL §6.4, AS §2.3), so clearing all or none is the same.
    const Sources s = sources(ctx);
    viewRun_ = s.run;
    view_.stock = calls_.stock(*s.orgs, weapons_, unitTypes_, s.side, s.yearIndex);
    // The original runs 004ce590(0) before it resets the mode, so a second visit's first build uses the
    // last filter until the first hit-test repairs it. The port resets the mode first (AS §2.3).
    view_.filter = ArmoryFilter::kChain;
    selectCorps(s, 0);
    rebuildCards(s);
    view_.page = 0;
    view_.selectedCard = 0;  // overrides 004ce6a0's pick until the first hit-test (AS §2.3)
    view_.slotPortrait = {true, true, true};
    view_.brigadeExpanded = false;
    lastSeen_ = {-17, -17, -17};  // 0xffffffef: the first hit-test runs the whole cascade

    // Entering 0x3da plays music id 13 (0043cce0, AS §7), between battles and mid-battle alike: the tent's
    // hotspot 0x69 (004caeb0) and menu command 0x9cd8 (004d03b0, push 0x3da at 4d2332) both enter 0x3da through state_ChangePhase.
    // Leaving mid-battle re-enters the tent or the battle, which play their own (#185, pins R3).
    playMusicList(ctx, kArmoryMusic);
    if (ctx.cursor) ctx.cursor->setShape(kCursorHand);

    // The tips, string 721, after the first paint: once per run, unless hideWPInstructions is set
    // (bytes 4cb8f6..4cb93e). [0x4fe53c] is set whatever the answer.
    if (!(ctx.prefs && ctx.prefs->hideWPInstructions) && !g_tipsShown) {
        tips_ = std::make_unique<ConfirmModal>(kTipsText);
        tips_->setPanelWidth(kTipsPanelW);
        tips_->setStyle(&modalStyle_, modalStyle_.bodyTextInk());
    }
    g_tipsShown = true;
}

void ArmoryScreen::exit(AppContext& ctx) {
    if (ctx.cursor) ctx.cursor->setShape(kCursorHand);
}

void ArmoryScreen::playSfx(AppContext& ctx, size_t row) {
    sfxRows_.push_back(row);
    if (const std::string* wav = soundFx_.rowFilename(row))
        if (ctx.sfx) ctx.sfx->play(*wav);
}

void ArmoryScreen::startFlash(AppContext& ctx, int control, std::function<void(AppContext&)> effect) {
    // 004cf760's two 60 ms waits (AP §8), 00485090's shape: the sound, then the pressed and normal cuts.
    playSfx(ctx, kSoundFxButpressRow);
    flash_.start(control, std::move(effect));
}

int ArmoryScreen::slotOrg(int slot) const {
    return slot == 0 ? view_.corpsOrg : slot == 1 ? view_.divisionOrg : view_.brigadeOrg;
}

bool ArmoryScreen::canDismissSlot(int slot) const {
    // 004ce9d0/a30/a90: false mid-battle (there is no campaign run to dismiss in, AS §6.3); the rest of
    // the gate (an org of -1, the dismissed flag) is armoryCanDismiss's.
    if (midBattle_ || !viewRun_) return false;
    return calls_.canDismiss(*viewRun_, slotOrg(slot), false);
}

void ArmoryScreen::handleEvent(AppContext& ctx, const UiEvent& e) {
    if (done_) return;  // [0x5054f0]
    // A left button-up ends every hold before anything else sees it, so a modal or a flash that opened
    // mid-hold (the keyboard's done) cannot leave a stepper captured and stepping behind it. The cascade
    // does not run on this event: it arrives while the stepper is still held (AS §1).
    bool endedHold = false;
    if (e.type == UiEvent::MouseUp && !e.rightButton)
        for (ArmoryStepper& st : steppers_)
            if (st.captured()) {
                st.release(e.x, e.y, clockMs_);
                endedHold = true;
            }
    if (tips_) {
        tips_->handleEvent(ctx, e);
        if (tips_->dismissed()) {
            // A No writes hideWPInstructions=1 (00486b50); Escape is No here, a port choice (AS §5.1).
            if (!tips_->confirmed() && ctx.prefs) {
                ctx.prefs->hideWPInstructions = true;
                if (!ctx.prefsPath.empty()) ctx.prefs->save(ctx.prefsPath);
            }
            tips_.reset();
        }
        return;
    }
    if (confirm399_) {
        confirm399_->handleEvent(ctx, e);
        if (confirm399_->dismissed()) {
            const bool yes = confirm399_->confirmed();
            confirm399_.reset();
            // Anything but No (7) continues: the flash, then the reload (bytes 4cb9d4..4cba39).
            if (yes) startFlash(ctx, 0, [this](AppContext& c) { finishDone(c); });
        }
        return;
    }
    if (flash_.active()) {
        // 004cf760 blocks the thread for 120 ms; what arrives meanwhile is handled after it.
        flash_.defer(e);
        return;
    }

    const Sources s = sources(ctx);
    viewRun_ = s.run;

    if (e.type == UiEvent::KeyDown) {
        // The original Armory has no keyboard input (AS §1). Port choice (plan ruling 2): Escape, Enter and
        // Space act as the done button, through prompt 399 between battles.
        if (!e.isRepeat && (e.keycode == UiKey::Enter || e.keycode == UiKey::Escape || e.keycode == UiKey::Space))
            command(ctx, 0);
        return;
    }
    if (e.type != UiEvent::MouseMove && e.type != UiEvent::MouseDown && e.type != UiEvent::MouseUp) return;

    // AS §1's port rule: the cascade runs at every mouse event that arrives while no stepper is held, before
    // the event acts. A held stepper moves its thumb, and the selection catches up after the release.
    const auto held = std::find_if(steppers_.begin(), steppers_.end(),
                                   [](const ArmoryStepper& st) { return st.captured(); });
    if (held == steppers_.end() && !endedHold) cascadeCheck(s);

    mouseX_ = e.x;
    mouseY_ = e.y;
    switch (e.type) {
        case UiEvent::MouseMove:
            if (held != steppers_.end()) held->step(e.x, e.y, clockMs_);
            updateHover(e.x, e.y);
            if (ctx.cursor) ctx.cursor->setShape(sabreAt(e.x, e.y) ? kCursorSabre : kCursorHand);
            return;
        case UiEvent::MouseDown: {
            if (e.rightButton) return;  // WM_LBUTTONDOWN only
            // 004cf480 first: the first click row that holds the point (AS §3.1).
            for (const ClickRow& row : clickRows()) {
                if (!row.rect.contains(e.x, e.y)) continue;
                command(ctx, row.id);
                return;
            }
            // Then the widget list (00447d60): the press captures the widget under the point.
            for (ArmoryStepper& st : steppers_) {
                if (!st.contains(e.x, e.y)) continue;
                st.press(e.x, e.y);
                return;
            }
            return;
        }
        case UiEvent::MouseUp:  // the release is above
            return;
        default:
            return;
    }
}

void ArmoryScreen::update(AppContext& ctx, double dtSeconds) {
    clockMs_ += dtSeconds * 1000.0;
    if (done_) return;
    if (flash_.active()) {
        std::optional<ButtonPressFlash::Finished> finished = flash_.advance(dtSeconds);
        if (!finished) return;
        finished->effect(ctx);
        // What arrived during the flash, now (the original's queued messages). A replayed click that
        // starts another flash queues the rest behind it again.
        for (const UiEvent& q : finished->queued) {
            if (done_) break;
            handleEvent(ctx, q);
        }
        return;
    }
    if (tips_ || confirm399_) return;
    // main_IdleTick's 0x505 to the captured widget, at the cached mouse position (AS §2.2).
    for (ArmoryStepper& st : steppers_)
        if (st.captured()) st.step(mouseX_, mouseY_, clockMs_);
}

void ArmoryScreen::command(AppContext& ctx, int id) {
    // 0x508 (AS §3.2; decomp 004cb650).
    switch (id) {
        case 0:
            // Done. Between battles prompt 399 first; No does nothing (bytes 4cb9d4..4cb9f3).
            if (!midBattle_) {
                confirm399_ = std::make_unique<ConfirmModal>(kPurchaseCompleteText);
                confirm399_->setStyle(&modalStyle_, modalStyle_.bodyTextInk());
                return;
            }
            startFlash(ctx, 0, [this](AppContext& c) { finishDone(c); });
            return;
        case 1:  // 004ce010
            if (!canPagePrev()) return;
            startFlash(ctx, 1, [this](AppContext&) { view_.page = std::max(view_.page - 12, 0); });
            return;
        case 2:  // 004ce050
            if (!canPageNext()) return;
            startFlash(ctx, 2, [this](AppContext&) { view_.page += 12; });
            return;
        case 3: toggleFilter(ctx, ArmoryFilter::kInfantry); return;
        case 4: toggleFilter(ctx, ArmoryFilter::kCavalry); return;
        case 5: toggleFilter(ctx, ArmoryFilter::kArtillery); return;
        case 6: toggleFilter(ctx, ArmoryFilter::kSpecialist); return;
        case 7:
        case 8:
        case 9: dismiss(ctx, id - 7); return;
        case 10: purchase(ctx); return;
        case 11: view_.brigadeExpanded = !view_.brigadeExpanded; return;
        case 0x1e:
        case 0x1f:
        case 0x20: view_.slotPortrait[size_t(id - 0x1e)] = !view_.slotPortrait[size_t(id - 0x1e)]; return;
        default:
            // 0x12..0x1d, the cards (004cf540): select page + idx when that card exists.
            if (id >= 0x12 && id <= 0x1d && cardExists(id - 0x12)) view_.selectedCard = view_.page + (id - 0x12);
            return;
    }
}

void ArmoryScreen::toggleFilter(AppContext& ctx, ArmoryFilter f) {
    // Cases 3..6 (decomp): SFX 3, no flash. The active filter's own button leaves it.
    playSfx(ctx, kSoundFxButpressRow);
    const Sources s = sources(ctx);
    if (view_.filter == f) {
        // Restore both chain widgets from the remembered positions. The corps org is not restored: it stays
        // the last filtered brigade's corps until the corps bar moves (AS §2.3, faithful).
        steppers_[0].setMax(int(view_.corps.size()) - 1);
        steppers_[0].setPos(view_.corpsPos);
        steppers_[1].setMax(int(view_.divisions.size()) - 1);
        steppers_[1].setPos(view_.divisionPos);
        view_.filter = ArmoryFilter::kChain;
        selectDivision(s, view_.divisionPos);
    } else {
        // 004ae830(0, mode): every player brigade of the class; the division is not read.
        view_.filter = f;
        view_.brigades = calls_.brigades(*s.orgs, unitTypes_, s.side, 0, f);
        selectBrigade(s, 0);
        steppers_[2].setPos(0);
    }
    view_.page = 0;
}

void ArmoryScreen::purchase(AppContext& ctx) {
    // 004cf560 (AL §5.1): a selected card, then 681 mid-battle, then 220 when money + trade-in < 0. The
    // refusals are notices with no SFX and no flash.
    if (view_.selectedCard < 0 || view_.selectedCard >= int(view_.cards.size())) return;
    if (midBattle_) {
        if (ctx.screens) ctx.screens->showNotice(ctx, kMidBattleRefusalText);
        return;
    }
    const Sources s = sources(ctx);
    if (!s.money || view_.brigadeOrg < 0) return;
    const int weapon = view_.cards[size_t(view_.selectedCard)];
    const OrgRecord& brigade = (*s.orgs)[size_t(view_.brigadeOrg)];
    if (*s.money + calls_.tradeIn(brigade, weapon, weapons_) < 0) {
        if (ctx.screens) ctx.screens->showNotice(ctx, kFundsRefusalText);
        return;
    }
    const int org = view_.brigadeOrg;
    startFlash(ctx, 10, [this, org, weapon](AppContext& c) {
        const Sources src = sources(c);
        if (!src.money || org >= int(src.orgs->size())) return;
        calls_.purchase((*src.orgs)[size_t(org)], weapon, view_.stock, *src.money, weapons_, false);
    });
}

void ArmoryScreen::dismiss(AppContext& ctx, int slot) {
    // Cases 7/8/9: a false gate plays SFX 4 (No_sir); a true one flashes, then 004cea00/60/c0. No confirm
    // box (bytes 4cbe56..4cbe96).
    if (!canDismissSlot(slot)) {
        playSfx(ctx, kSoundFxNoSirRow);
        return;
    }
    const int org = slotOrg(slot);
    startFlash(ctx, 7 + slot, [this, org](AppContext& c) {
        if (Sources src = sources(c); src.run) calls_.dismiss(*src.run, org);
    });
}

void ArmoryScreen::finishDone(AppContext& ctx) {
    // [0x4f2908] = 0 and [0x5054f0] = 1: the cursor filter and the paint stop (AS §6.1).
    done_ = true;
    viewRun_ = nullptr;  // leaveArmory may end the run
    if (ctx.cursor) ctx.cursor->setShape(kCursorHand);
    if (midBattle_) {
        // From the tent: back to the tent; from Ctrl-W: back to the battle. The port has no speech channel
        // for 004b0d20 to stop.
        if (onDone_) onDone_(ctx);
        return;
    }
    leaveArmory(ctx);  // 004aa7d0, then 0x3e2
}

int ArmoryScreen::helpIdAt(int x, int y) const {
    const int area = helpAreaAt(x, y);
    if (area < 0) return -1;
    const int id = helpAreas()[size_t(area)].id;
    // 004cf890 (decomp): blank (-1, 004cf880) or swapped ids, evaluated on entering the area.
    const bool chain = view_.filter == ArmoryFilter::kChain;
    if ((id >= 0x400 && id <= 0x403) || (id >= 0x408 && id <= 0x40a)) return view_.brigadeExpanded ? -1 : id;
    if (id >= 0xcc2 && id <= 0xccd) return cardExists(id - 0xcc2) ? id : -1;
    switch (id) {
        case 0x803: return canPagePrev() ? id : -1;
        case 0x802: return canPageNext() ? id : -1;
        case 0x817: return view_.filter == ArmoryFilter::kInfantry ? kHelpAllTypes : id;
        case 0x819: return view_.filter == ArmoryFilter::kCavalry ? kHelpAllTypes : id;
        case 0x818: return view_.filter == ArmoryFilter::kArtillery ? kHelpAllTypes : id;
        case 0x81a: return view_.filter == ArmoryFilter::kSpecialist ? kHelpAllTypes : id;
        case 0xcbc: return view_.corpsOrg < 0 ? -1 : id;
        case 0xcbd: return view_.divisionOrg < 0 ? -1 : id;
        case 0xcbe:
        case 0xcd8:
        case 0xcd9:
        case 0xcda: return view_.brigadeOrg < 0 ? -1 : id;
        case 0xcbf: return (view_.selectedCard < 0 || view_.brigadeOrg < 0) ? -1 : id;
        case 0xccf:
        case 0xcd0:
        case 0xcd1: return canDismissSlot(id - 0xccf) ? id : -1;
        case 0xcd2:
        case 0xcd3:
        case 0xcd4: return (view_.corpsOrg < 0 || !chain) ? -1 : id;
        case 0xcd5:
        case 0xcd6:
        case 0xcd7: return (view_.divisionOrg < 0 || !chain) ? -1 : id;
        default: return id;
    }
}

void ArmoryScreen::updateHover(int x, int y) {
    // input_RouteMsgBarHover 0044fa80 dispatches only when the area changes, so the text is latched on
    // entry: a click that changes a gate leaves the old text until the pointer enters another area (#144).
    // Leaving every area blanks the bar.
    const int area = helpAreaAt(x, y);
    if (area == helpArea_) return;
    helpArea_ = area;
    const int id = helpIdAt(x, y);
    helpText_ = id < 0 ? std::string() : std::string(helpString(id));
}

bool ArmoryScreen::sabreAt(int x, int y) const {
    // The 42 cursor areas (input_AddCursorArea(..., 6, ...), inclusive), behind the filter 004cb520: the
    // first click row that holds the point decides; no row allows the sabre (AS §4.2).
    const int area = helpAreaAt(x, y);
    if (area < 0 || !helpAreas()[size_t(area)].cursor) return false;
    for (const ClickRow& row : clickRows()) {
        if (!row.rect.contains(x, y)) continue;
        switch (row.id) {
            case 1: return canPagePrev();
            case 2: return canPageNext();
            case 7:
            case 8:
            case 9: return canDismissSlot(row.id - 7);
            case 11:
            case 0x20: return view_.brigadeOrg >= 0;
            case 0x1e: return view_.corpsOrg >= 0;
            case 0x1f: return view_.divisionOrg >= 0;
            default:
                if (row.id >= 0x12 && row.id <= 0x1d) return cardExists(row.id - 0x12);
                return true;  // 0, 3..6, 10: enabled
        }
    }
    return true;
}

void ArmoryScreen::render(AppContext& ctx, IndexedFramebuffer& fb) {
    if (done_) return;  // the paint is off once done fires; the frame keeps what it showed
    const Sources s = sources(ctx);
    viewRun_ = s.run;
    view_.side = s.side;
    view_.money = s.money ? *s.money : 0;
    view_.yearIndex = s.yearIndex;
    view_.orgs = s.orgs;
    view_.leaders = s.state;
    view_.weapons = &weapons_;
    view_.weaponTable = &weaponTable_;
    view_.unitTypes = &unitTypes_;
    view_.deltas = s.deltas;
    view_.leaderRecords = s.leaderRecords;
    view_.ranks = s.ranks;
    for (size_t i = 0; i < 3; ++i) {
        view_.thumbPos[i] = steppers_[i].pos();
        view_.thumbMax[i] = steppers_[i].max();
    }
    view_.pressedControl = flash_.pressedShowing() ? flash_.button() : -1;

    if (painterLoaded_)
        painter_.paint(view_, fb);
    else
        fb.clear(0);
    if (ctx.menuFont && !helpText_.empty()) ctx.menuFont->drawTextPreserve(fb, kHelpTextX, kHelpTextY, helpText_);
    if (tips_) tips_->render(ctx, fb);
    if (confirm399_) confirm399_->render(ctx, fb);
}

}  // namespace cwg2
