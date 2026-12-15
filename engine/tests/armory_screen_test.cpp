// Stage 42 lane C: the Armory screen (shell/screens/armory_screen.h), its stepper, commands, gates and
// cascade, the help bar and cursor filter, the tips modal, and the entries (re/export/stage42-evidence/
// pins-armory-screen.md, "AS"). Lane A's rules are stubs until the merge, so most tests drive the screen
// through fake ArmoryCalls over a hand-built org table; the one test that needs the real lists is
// [stage42-merge] and skips until then.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "assets/lbm.h"
#include "battle_screen_test_util.h"
#include "corpus_util.h"
#include "gamedata/game_set.h"
#include "gamedata/soundfx.h"
#include "gamedata/turn_schedule.h"
#include "rules/battle_state.h"
#include "rules/campaign_run.h"
#include "rules/campaign_writeback.h"
#include "shell/confirm_modal.h"
#include "shell/music_player.h"
#include "shell/prefs.h"
#include "shell/screen_manager.h"
#include "shell/screens/armory_screen.h"
#include "shell/screens/battle_hud.h"
#include "shell/screens/battle_screen.h"
#include "shell/screens/battle_screen_test_api.h"
#include "shell/screens/command_tent_screen.h"
#include "shell/screens/hospital_report_screen.h"
#include "shell_test_util.h"
#include "ui/font_atlas.h"
#include "ui/menu_bar.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::test::corpusDataRoot;
using cwg2::test::Harness;
using cwg2::test::installMenuFont;
using cwg2::test::pressHudButton;
using cwg2::test::makeTestModel;
using cwg2::test::RecordingScreenManager;
using cwg2::test::TempDir;

namespace {

// --- A hand-built army and fake rules ---------------------------------------------------------------

OrgRecord org(int id, int level, int side, int corps, int division, int unitType = 0, int weapon = 0) {
    OrgRecord o;
    o.id = id;
    o.orgLevel = level;
    o.side = side;
    o.corpsOrgId = corps;
    o.divisionOrgId = division;
    o.brigadeOrgId = level == 2 ? id : kNoneId;
    o.unitTypeId = unitType;
    o.weaponId = weapon;
    return o;
}

constexpr int kInf = 1, kCav = 5, kArt = 7;  // the fakes' unit types stand for UNITTYPE classes

// Two corps for side 0: A (divisions A1 with three brigades, A2 with one), B (B1 with two, B2 with none).
std::vector<OrgRecord> army() {
    return {
        org(100, 0, 0, 100, kNoneId),            // 0 corps A
        org(200, 0, 0, 200, kNoneId),            // 1 corps B
        org(110, 1, 0, 100, 110),                // 2 division A1
        org(120, 1, 0, 100, 120),                // 3 division A2
        org(210, 1, 0, 200, 210),                // 4 division B1
        org(111, 2, 0, 100, 110, kInf, 13),      // 5 A1 brigade x: infantry, current weapon 13
        org(112, 2, 0, 100, 110, kArt, 2),       // 6 A1 brigade y: artillery
        org(113, 2, 0, 100, 110, kInf, 0),       // 7 A1 brigade z
        org(121, 2, 0, 100, 120, kInf, 1),       // 8 A2 brigade
        org(211, 2, 0, 200, 210, kInf, 3),       // 9 B1 brigade x
        org(212, 2, 0, 200, 210, kCav, 4),       // 10 B1 brigade y: cavalry
        org(900, 0, 1, 900, kNoneId),            // 11 the other side's corps
        org(220, 1, 0, 200, 220),                // 12 division B2, no brigades
    };
}

struct FakeRules {
    int tradeIn = -100;
    std::set<int> dismissed;
    std::vector<std::pair<int, int>> purchases;  // (org id, weapon)
    std::vector<int> dismissals;                 // org indices
    int canDismissCalls = 0;

    ArmoryCalls calls() {
        ArmoryCalls c;
        c.corps = [](const std::vector<OrgRecord>& orgs, int side) {
            std::vector<int> r;
            for (int i = 0; i < int(orgs.size()); ++i)
                if (orgs[size_t(i)].orgLevel == 0 && orgs[size_t(i)].side == side) r.push_back(i);
            return r;
        };
        c.divisions = [](const std::vector<OrgRecord>& orgs, int corps) {
            std::vector<int> r;
            for (int i = 0; i < int(orgs.size()); ++i)
                if (orgs[size_t(i)].orgLevel == 1 && orgs[size_t(i)].corpsOrgId == orgs[size_t(corps)].id) r.push_back(i);
            return r;
        };
        c.brigades = [](const std::vector<OrgRecord>& orgs, const SpreadTable&, int side, int div, ArmoryFilter f) {
            std::vector<int> r;
            for (int i = 0; i < int(orgs.size()); ++i) {
                const OrgRecord& o = orgs[size_t(i)];
                if (o.orgLevel != 2 || o.side != side) continue;
                switch (f) {
                    case ArmoryFilter::kChain:
                        if (o.divisionOrgId == orgs[size_t(div)].id) r.push_back(i);
                        break;
                    case ArmoryFilter::kInfantry: if (o.unitTypeId == kInf) r.push_back(i); break;
                    case ArmoryFilter::kCavalry: if (o.unitTypeId == kCav) r.push_back(i); break;
                    case ArmoryFilter::kArtillery: if (o.unitTypeId == kArt) r.push_back(i); break;
                    case ArmoryFilter::kSpecialist: if (o.unitTypeId == 3) r.push_back(i); break;
                }
            }
            return r;
        };
        c.currentWeapon = [](const OrgRecord& b, const std::vector<CompactWeapon>&) { return b.weaponId; };
        // Infantry list weapons 0..13 (14 cards, two pages), artillery 2..3, cavalry 4.
        c.cards = [](const OrgRecord& b, const std::vector<int>&, const std::vector<CompactWeapon>&) {
            std::vector<int> r;
            if (b.unitTypeId == kInf)
                for (int w = 0; w < 14; ++w) r.push_back(w);
            if (b.unitTypeId == kArt) r = {2, 3};
            if (b.unitTypeId == kCav) r = {4};
            return r;
        };
        c.stock = [](const std::vector<OrgRecord>&, const std::vector<CompactWeapon>&, const SpreadTable&, int, int) {
            return std::vector<int>(20, 1);
        };
        c.tradeIn = [this](const OrgRecord&, int, const std::vector<CompactWeapon>&) { return tradeIn; };
        c.purchase = [this](OrgRecord& b, int w, std::vector<int>&, int& money, const std::vector<CompactWeapon>&,
                            bool mid) {
            if (mid) return ArmoryPurchase::kRefusedMidBattle;
            purchases.push_back({b.id, w});
            money += tradeIn;
            b.weaponId = w;
            return ArmoryPurchase::kDone;
        };
        c.canDismiss = [this](const CampaignRun&, int orgIdx, bool mid) {
            ++canDismissCalls;
            return !mid && orgIdx >= 0 && !dismissed.count(orgIdx);
        };
        c.dismiss = [this](CampaignRun&, int orgIdx) {
            dismissals.push_back(orgIdx);
            dismissed.insert(orgIdx);
            return true;
        };
        return c;
    }
};

// The click rects (AS §3.1), by id.
Rect rowRect(int id) {
    for (const ArmoryScreen::ClickRow& r : ArmoryScreen::clickRows())
        if (r.id == id) return r.rect;
    FAIL("no click row " << id);
    return {};
}
UiEvent downAt(const Rect& r) { return UiEvent::mouseDown(r.x + 2, r.y + 2); }

void click(ArmoryScreen& s, AppContext& ctx, int id) {
    const Rect r = rowRect(id);
    s.handleEvent(ctx, UiEvent::mouseDown(r.x + 2, r.y + 2));
    s.handleEvent(ctx, UiEvent::mouseUp(r.x + 2, r.y + 2));
}

// The stepper arrows: up at rel 2, down at rel 48 (AS §2.2).
constexpr int kStepperX[3] = {7, 106, 205};
UiEvent stepperDown(int w, bool down) { return UiEvent::mouseDown(kStepperX[w] + 4, 371 + (down ? 48 : 2)); }
UiEvent stepperUp(int w, bool down) { return UiEvent::mouseUp(kStepperX[w] + 4, 371 + (down ? 48 : 2)); }

// Holds a stepper arrow for one 200 ms step and releases it, then moves the mouse so the selection
// catches up.
void stepOnce(ArmoryScreen& s, AppContext& ctx, int w, bool down) {
    s.handleEvent(ctx, stepperDown(w, down));
    s.update(ctx, 0.25);  // the first tick after the press steps, 200 ms after any earlier step
    s.handleEvent(ctx, stepperUp(w, down));
    s.handleEvent(ctx, UiEvent::mouseMove(320, 200));
}

struct Fixture {
    TempDir dir{"armory_screen"};
    AppContext ctx{};
    RecordingScreenManager rec;
    Prefs prefs;
    FakeRules fake;

    explicit Fixture(bool showTips = false) {
        ctx.screens = &rec;
        prefs.hideWPInstructions = !showTips;
        ctx.prefs = &prefs;
        ctx.prefsPath = dir / "prefs.ini";
        CampaignRun run;
        run.side = 0;
        run.currentStem = "NoSuchBattle";
        run.army.orgs = army();
        run.endedBattle = EndedBattle{};
        run.endedBattle->yearIndex = 1;
        run.endedBattle->state.losses.weaponCostCaptured = {500, 77};
        ctx.campaign = std::move(run);
    }
    int money() const { return ctx.campaign->endedBattle->state.losses.weaponCostCaptured[0]; }

    std::unique_ptr<ArmoryScreen> between() {
        auto s = std::make_unique<ArmoryScreen>();
        s->setCalls(fake.calls());
        s->enter(ctx);
        return s;
    }
    std::unique_ptr<ArmoryScreen> midBattle(int* doneCount) {
        ArmoryMidBattle in;
        in.orgs = army();
        in.money = 850;
        in.side = 0;
        auto s = std::make_unique<ArmoryScreen>(std::move(in));
        s->setCalls(fake.calls());
        s->setOnDone([doneCount](AppContext&) { ++*doneCount; });
        s->enter(ctx);
        return s;
    }
};

}  // namespace

// --- The stepper (AS §2.2) --------------------------------------------------------------------------

TEST_CASE("armory stepper: the compact part geometry, the 200 ms repeat, the dead trough and the drag",
          "[stage42]") {
    ArmoryStepper st(205, 371);
    st.setMax(4);
    st.setPos(0);
    // 00447d00: inclusive x..x+9, y..y+52.
    CHECK(st.contains(205, 371));
    CHECK(st.contains(214, 423));
    CHECK_FALSE(st.contains(215, 400));
    CHECK_FALSE(st.contains(210, 424));
    // rel < 9 up, rel > 43 down; between, t = 30*pos/range + 5 against the thumb's 13 rows.
    CHECK(st.partAt(209, 371 + 8) == ArmoryStepper::kUp);
    CHECK(st.partAt(209, 371 + 44) == ArmoryStepper::kDown);
    CHECK(st.partAt(209, 371 + 43) == ArmoryStepper::kPageDown);  // t = 5: 5..17 thumb, then trough
    CHECK(st.partAt(209, 371 + 17) == ArmoryStepper::kThumb);
    CHECK(st.partAt(209, 371 + 18) == ArmoryStepper::kPageDown);
    st.setPos(4);  // t = 35: rel 35..47 thumb, below it the up trough
    CHECK(st.partAt(209, 371 + 34) == ArmoryStepper::kPageUp);
    CHECK(st.partAt(209, 371 + 35) == ArmoryStepper::kThumb);
    st.setMax(0);
    CHECK(st.partAt(209, 371 + 20) == ArmoryStepper::kNone);  // range 0: no thumb, no trough
    CHECK(st.partAt(209, 371 + 2) == ArmoryStepper::kUp);     // the arrows still hit

    // The repeat: the press moves nothing; then one step per 200 ms while held.
    st.setMax(4);
    st.setPos(0);
    st.press(209, 371 + 48);
    CHECK(st.pos() == 0);
    st.step(209, 371 + 48, 1000);
    CHECK(st.pos() == 1);
    st.step(209, 371 + 48, 1150);
    CHECK(st.pos() == 1);
    st.step(209, 371 + 48, 1200);  // not more than 200 ms after the stamp
    CHECK(st.pos() == 1);
    st.step(209, 371 + 48, 1201);
    CHECK(st.pos() == 2);
    // Off the pressed part the step does nothing, and back on it the repeat resumes.
    st.step(300, 300, 1500);
    CHECK(st.pos() == 2);
    CHECK(st.part() == ArmoryStepper::kNone);
    st.step(209, 371 + 48, 1800);
    CHECK(st.pos() == 3);
    st.step(209, 371 + 48, 2100);
    st.step(209, 371 + 48, 2400);
    CHECK(st.pos() == 4);  // at max, stays at max
    st.release(209, 371 + 48, 2500);
    CHECK_FALSE(st.captured());
    CHECK(st.pos() == 4);

    // The trough does nothing: the page is 0.
    st.setPos(0);
    st.press(209, 371 + 30);
    REQUIRE(st.part() == ArmoryStepper::kPageDown);
    st.step(209, 371 + 30, 5000);
    CHECK(st.pos() == 0);
    st.release(209, 371 + 30, 5100);

    // The drag: (9 + (rel - 16) * range) / 19, truncated toward zero (00448dc0).
    st.setPos(0);
    st.press(209, 371 + 12);
    REQUIRE(st.part() == ArmoryStepper::kThumb);
    st.step(209, 371 + 30, 6000);
    CHECK(st.pos() == (9 + 14 * 4) / 19);  // 3
    st.step(209, 371 + 12, 6300);
    CHECK(st.pos() == (9 - 4 * 4) / 19);  // -7/19 = 0
    st.release(209, 371 + 12, 6400);
    CHECK(st.pos() == 0);  // stepped since the press: the release does not step

    // A press and release in one frame (a trackpad tap): the release takes the step the original's idle
    // tick took between the two messages.
    st.setPos(1);
    st.press(209, 371 + 48);
    st.release(209, 371 + 48, 7000);
    CHECK(st.pos() == 2);
    CHECK_FALSE(st.captured());
    // Released off the pressed part: no step.
    st.press(209, 371 + 48);
    st.release(300, 300, 7500);
    CHECK(st.pos() == 2);
}

// --- Open, the cascade, and the open-selection reading ---------------------------------------------

TEST_CASE("armory: the open selects the first chain; card 0 until the first mouse event, then the current weapon",
          "[stage42]") {
    Fixture f;
    auto s = f.between();
    const ArmoryView& v = s->view();
    CHECK(v.corps == std::vector<int>{0, 1});
    CHECK(v.divisions == std::vector<int>{2, 3});
    CHECK(v.brigades == std::vector<int>{5, 6, 7});
    CHECK(v.corpsOrg == 0);
    CHECK(v.divisionOrg == 2);
    CHECK(v.brigadeOrg == 5);
    CHECK(v.cards.size() == 14);
    // 004cdf50 step 5: card 0 and page 0 override 004ce6a0's pick (AS §2.3).
    CHECK(v.selectedCard == 0);
    CHECK(v.page == 0);
    CHECK(s->stepper(0).max() == 1);
    CHECK(s->stepper(1).max() == 1);
    CHECK(s->stepper(2).max() == 2);

    // The first mouse event's hit-test re-runs the cascade (last seen -17): the brigade's current weapon,
    // 13, is selected and its page (12) shown.
    s->handleEvent(f.ctx, UiEvent::mouseMove(320, 200));
    CHECK(v.selectedCard == 13);
    CHECK(v.page == 12);
}

TEST_CASE("armory: a held stepper moves its thumb; the selection follows only after the release", "[stage42]") {
    Fixture f;
    auto s = f.between();
    const ArmoryView& v = s->view();
    s->handleEvent(f.ctx, stepperDown(2, true));  // the brigade's down arrow
    REQUIRE(s->stepper(2).captured());
    s->update(f.ctx, 0.01);  // the first step
    CHECK(s->stepper(2).pos() == 1);
    s->update(f.ctx, 0.1);  // 100 ms later: no step
    CHECK(s->stepper(2).pos() == 1);
    s->update(f.ctx, 0.15);  // 250 ms after the first: the second step
    CHECK(s->stepper(2).pos() == 2);
    s->handleEvent(f.ctx, UiEvent::mouseMove(209, 419));  // still held: no cascade
    CHECK(v.brigadeOrg == 5);
    s->handleEvent(f.ctx, stepperUp(2, true));  // the release arrives while held: still none
    CHECK_FALSE(s->stepper(2).captured());
    CHECK(v.brigadeOrg == 5);
    s->handleEvent(f.ctx, UiEvent::mouseMove(320, 200));  // the next event applies the final position
    CHECK(v.brigadePos == 2);
    CHECK(v.brigadeOrg == 7);
    CHECK(v.selectedCard == 0);  // brigade z carries weapon 0
}

TEST_CASE("armory: a corps change selects the first division but leaves the division thumb (R1, faithful)",
          "[stage42]") {
    Fixture f;
    auto s = f.between();
    const ArmoryView& v = s->view();
    stepOnce(*s, f.ctx, 1, true);  // division A2
    REQUIRE(v.divisionOrg == 3);
    REQUIRE(s->stepper(1).pos() == 1);
    stepOnce(*s, f.ctx, 0, true);  // corps B, one division
    CHECK(v.corpsOrg == 1);
    CHECK(v.divisionOrg == 4);
    CHECK(v.divisionPos == 0);
    CHECK(s->stepper(1).pos() == 1);  // 004ce590 does not touch the division widget
    CHECK(s->stepper(1).max() == 1);  // B1, B2
    CHECK(v.brigades == std::vector<int>{9, 10});
    CHECK(s->stepper(2).pos() == 0);  // 004ce610 resets the brigade widget
}

// --- Filters, pages and cards (AS §3.2) -------------------------------------------------------------

TEST_CASE("armory: a filter lists the class across the army; its own button leaves it, keeping the stale corps",
          "[stage42]") {
    Fixture f;
    auto s = f.between();
    const ArmoryView& v = s->view();
    stepOnce(*s, f.ctx, 1, true);  // division A2, so leaving the filter has a chain to return to
    click(*s, f.ctx, 4);           // cavalry
    CHECK(v.filter == ArmoryFilter::kCavalry);
    CHECK(v.brigades == std::vector<int>{10});
    CHECK(v.brigadeOrg == 10);
    CHECK(v.corpsOrg == 1);      // the brigade's own chain (+0x94/+0x9c)
    CHECK(v.divisionOrg == 4);
    CHECK(s->stepper(0).max() == 0);  // the chain widgets are hidden
    CHECK(s->stepper(1).max() == 0);
    CHECK(v.page == 0);
    CHECK(s->sfxRows() == std::vector<size_t>{kSoundFxButpressRow});  // SFX 3, no flash
    CHECK_FALSE(s->flashing());

    click(*s, f.ctx, 5);  // artillery, straight from cavalry
    CHECK(v.filter == ArmoryFilter::kArtillery);
    CHECK(v.brigades == std::vector<int>{6});

    click(*s, f.ctx, 5);  // artillery again: back to the chain
    CHECK(v.filter == ArmoryFilter::kChain);
    CHECK(v.divisionOrg == 3);  // 004ce610([0x515480]) over the remembered division list
    CHECK(v.brigades == std::vector<int>{8});
    CHECK(v.corpsOrg == 0);  // artillery brigade 6's corps, which is also A; see the next check
    CHECK(s->stepper(0).max() == 1);
    CHECK(s->stepper(1).max() == 1);
    CHECK(s->stepper(1).pos() == 1);

    // The stale corps: leave a filter whose brigade sits in corps B while the chain is in corps A.
    click(*s, f.ctx, 4);  // cavalry: brigade 10, corps B
    REQUIRE(v.corpsOrg == 1);
    click(*s, f.ctx, 4);
    CHECK(v.filter == ArmoryFilter::kChain);
    CHECK(v.divisionOrg == 3);  // A2 again
    CHECK(v.corpsOrg == 1);     // still B: [0x515470] is not restored (AS §2.3)
}

TEST_CASE("armory: the page arrows flash for 60 + 60 ms before they act; a dead arrow does nothing",
          "[stage42]") {
    Fixture f;
    auto s = f.between();
    const ArmoryView& v = s->view();
    s->handleEvent(f.ctx, UiEvent::mouseMove(320, 200));  // the first hit-test: card 13, page 12
    REQUIRE(v.page == 12);
    click(*s, f.ctx, 2);  // next page at page 12 of 14 cards: nothing
    CHECK_FALSE(s->flashing());
    CHECK(s->sfxRows().empty());

    click(*s, f.ctx, 1);  // previous page
    REQUIRE(s->flashing());
    CHECK(s->sfxRows() == std::vector<size_t>{kSoundFxButpressRow});
    IndexedFramebuffer fb;
    s->render(f.ctx, fb);
    CHECK(v.pressedControl == 1);
    CHECK(v.page == 12);  // the press flash runs before the effect
    s->update(f.ctx, 0.07);
    s->render(f.ctx, fb);
    CHECK(v.pressedControl == -1);  // the normal frame's 60 ms
    CHECK(v.page == 12);
    s->update(f.ctx, 0.06);
    CHECK_FALSE(s->flashing());
    CHECK(v.page == 0);

    click(*s, f.ctx, 2);
    s->update(f.ctx, 0.13);
    CHECK(v.page == 12);
}

TEST_CASE("armory: a card click selects page + index when that card exists; input during a flash waits",
          "[stage42]") {
    Fixture f;
    auto s = f.between();
    const ArmoryView& v = s->view();
    s->handleEvent(f.ctx, UiEvent::mouseMove(320, 200));  // page 12, card 13
    click(*s, f.ctx, 0x12);
    CHECK(v.selectedCard == 12);
    click(*s, f.ctx, 0x14);  // page 12 + 2 = 14: past the 14 cards
    CHECK(v.selectedCard == 12);

    click(*s, f.ctx, 1);  // previous page: flashing
    REQUIRE(s->flashing());
    click(*s, f.ctx, 0x13);  // arrives during the flash
    CHECK(v.selectedCard == 12);
    s->update(f.ctx, 0.13);  // the page turns, then the queued click lands on the new page
    CHECK(v.page == 0);
    CHECK(v.selectedCard == 1);
}

TEST_CASE("armory: the toggles flip the portraits and the brigade panel, with no sound", "[stage42]") {
    Fixture f;
    auto s = f.between();
    const ArmoryView& v = s->view();
    click(*s, f.ctx, 0x1f);
    click(*s, f.ctx, 11);
    CHECK(v.slotPortrait == std::array<bool, 3>{true, false, true});
    CHECK(v.brigadeExpanded);
    CHECK(s->sfxRows().empty());
}

// --- Purchase and dismissal (AS §3.2, §6.3) ---------------------------------------------------------

TEST_CASE("armory: a purchase flashes, then pays the trade-in from the parked battle's money", "[stage42]") {
    Fixture f;
    auto s = f.between();
    s->handleEvent(f.ctx, UiEvent::mouseMove(320, 200));
    click(*s, f.ctx, 0x12);  // card 12, weapon 12
    click(*s, f.ctx, 10);
    REQUIRE(s->flashing());
    CHECK(f.fake.purchases.empty());
    f.ctx.campaign->info.fullName = "Eastern";
    CHECK(s->windowTitle(f.ctx) == "Civil War Generals II     Eastern    Army Supply = 500");
    s->update(f.ctx, 0.13);
    REQUIRE(f.fake.purchases.size() == 1);
    CHECK(f.fake.purchases[0] == std::pair<int, int>{111, 12});
    CHECK(f.money() == 400);
    CHECK(s->windowTitle(f.ctx) == "Civil War Generals II     Eastern    Army Supply = 400");
    // The painter's other inputs between battles: the carried leaders, the army tables' ranks.
    IndexedFramebuffer fb;
    s->render(f.ctx, fb);
    CHECK(s->view().leaderRecords == &f.ctx.campaign->army.leaders);
    CHECK(s->view().ranks != nullptr);
    CHECK(s->view().money == 400);
    CHECK(f.ctx.campaign->army.orgs[5].weaponId == 12);
    CHECK_FALSE(f.rec.noticeShown);
}

TEST_CASE("armory: a purchase money + trade-in cannot cover shows 220, with no sound and no flash", "[stage42]") {
    Fixture f;
    f.fake.tradeIn = -501;
    auto s = f.between();
    s->handleEvent(f.ctx, UiEvent::mouseMove(320, 200));
    click(*s, f.ctx, 10);
    CHECK(f.rec.noticeText == ArmoryScreen::kFundsRefusalText);
    CHECK_FALSE(s->flashing());
    CHECK(s->sfxRows().empty());
    CHECK(f.fake.purchases.empty());

    f.rec.noticeShown = false;
    f.fake.tradeIn = -500;  // equal is allowed (jns)
    click(*s, f.ctx, 10);
    CHECK_FALSE(f.rec.noticeShown);
    s->update(f.ctx, 0.13);
    CHECK(f.money() == 0);
}

TEST_CASE("armory: mid-battle a purchase shows 681 and writes nothing", "[stage42]") {
    Fixture f;
    int done = 0;
    auto s = f.midBattle(&done);
    CHECK(s->phase() == GamePhase::Battle);
    CHECK(s->view().midBattle);
    s->handleEvent(f.ctx, UiEvent::mouseMove(320, 200));
    click(*s, f.ctx, 10);
    CHECK(f.rec.noticeText == ArmoryScreen::kMidBattleRefusalText);
    CHECK_FALSE(s->flashing());
    s->update(f.ctx, 0.13);
    CHECK(f.fake.purchases.empty());
    CHECK(s->sfxRows().empty());
}

TEST_CASE("armory: Dismiss flashes and dismisses when its gate passes, and plays No_sir when it fails",
          "[stage42]") {
    Fixture f;
    auto s = f.between();
    click(*s, f.ctx, 9);  // the brigade leader
    REQUIRE(s->flashing());
    s->update(f.ctx, 0.13);
    CHECK(f.fake.dismissals == std::vector<int>{5});
    CHECK(s->sfxRows() == std::vector<size_t>{kSoundFxButpressRow});

    click(*s, f.ctx, 9);  // already dismissed this interlude
    CHECK_FALSE(s->flashing());
    CHECK(s->sfxRows() == std::vector<size_t>{kSoundFxButpressRow, kSoundFxNoSirRow});
    CHECK(f.fake.dismissals.size() == 1);

    click(*s, f.ctx, 7);  // the corps leader
    s->update(f.ctx, 0.13);
    CHECK(f.fake.dismissals == std::vector<int>{5, 0});
}

TEST_CASE("armory: mid-battle every Dismiss plays No_sir, with no gate call", "[stage42]") {
    Fixture f;
    int done = 0;
    auto s = f.midBattle(&done);
    for (int id : {7, 8, 9}) click(*s, f.ctx, id);
    CHECK(s->sfxRows() == std::vector<size_t>(3, kSoundFxNoSirRow));
    CHECK_FALSE(s->flashing());
    CHECK(f.fake.dismissals.empty());
    CHECK(s->helpIdAt(30, 445) == -1);  // help blank
    CHECK_FALSE(s->sabreAt(30, 445));   // the hand
    CHECK(f.fake.canDismissCalls == 0);
}

TEST_CASE("armory: a filter with no brigades leaves no brigade, and every brigade control goes dead",
          "[stage42]") {
    Fixture f;
    auto s = f.between();
    s->handleEvent(f.ctx, UiEvent::mouseMove(320, 200));  // card 13, page 12
    const ArmoryView& v = s->view();
    click(*s, f.ctx, 6);  // specialists: the fixture has none
    // 004ce6a0 over an empty list: -1, and the corps and division of the chain stay (the ancestor lookup
    // needs a brigade); the stale selection is left as it was.
    CHECK(v.filter == ArmoryFilter::kSpecialist);
    CHECK(v.brigades.empty());
    CHECK(v.brigadeOrg == -1);
    CHECK(v.corpsOrg == 0);
    CHECK(v.divisionOrg == 2);
    CHECK(v.cards.empty());
    CHECK(v.selectedCard == 13);
    CHECK(s->stepper(2).max() == 0);

    click(*s, f.ctx, 10);  // purchase: no card, nothing at all
    CHECK_FALSE(s->flashing());
    CHECK_FALSE(f.rec.noticeShown);
    CHECK(f.fake.purchases.empty());
    click(*s, f.ctx, 9);  // the brigade's Dismiss: no brigade, No_sir
    CHECK_FALSE(s->flashing());
    CHECK(s->sfxRows().back() == kSoundFxNoSirRow);
    click(*s, f.ctx, 7);  // the corps leader still goes
    REQUIRE(s->flashing());
    s->update(f.ctx, 0.13);
    CHECK(f.fake.dismissals == std::vector<int>{0});

    CHECK(s->helpIdAt(250, 400) == -1);  // 0xcbe, the brigade commander
    CHECK(s->helpIdAt(250, 350) == -1);  // 0xcbf, the current weapon
    CHECK_FALSE(s->sabreAt(250, 400));   // toggle 0x20 needs a brigade
}

TEST_CASE("armory: a press on the hidden corps arrow under a filter zeroes the chain and reselects the first "
          "filtered brigade",
          "[stage42]") {
    Fixture f;
    auto s = f.between();
    const ArmoryView& v = s->view();
    stepOnce(*s, f.ctx, 0, true);  // corps B
    stepOnce(*s, f.ctx, 1, true);  // division B2
    REQUIRE(v.corpsPos == 1);
    REQUIRE(v.divisionPos == 1);
    click(*s, f.ctx, 3);  // infantry: 5, 7, 8, 9
    REQUIRE(v.brigades == std::vector<int>{5, 7, 8, 9});
    stepOnce(*s, f.ctx, 2, true);
    stepOnce(*s, f.ctx, 2, true);
    REQUIRE(v.brigadeOrg == 8);
    REQUIRE(s->stepper(0).max() == 0);

    const size_t sounds = s->sfxRows().size();
    stepOnce(*s, f.ctx, 0, false);  // the hidden corps up arrow: pos 1 clamps to 0
    CHECK(s->stepper(0).pos() == 0);
    // 004ce590(0): both remembered chain indices zeroed, and the filtered build ignores the division.
    CHECK(v.corpsPos == 0);
    CHECK(v.divisionPos == 0);
    CHECK(v.filter == ArmoryFilter::kInfantry);
    CHECK(v.brigadeOrg == 5);
    CHECK(s->stepper(2).pos() == 0);
    CHECK(s->stepper(0).max() == 0);
    CHECK(s->sfxRows().size() == sounds);  // a press there plays nothing

    click(*s, f.ctx, 3);  // leaving lands on the zeroed indices: corps A, division A1
    CHECK(v.filter == ArmoryFilter::kChain);
    CHECK(s->stepper(0).pos() == 0);
    CHECK(s->stepper(1).pos() == 0);
    CHECK(v.divisionOrg == 2);
    CHECK(v.brigades == std::vector<int>{5, 6, 7});
}

TEST_CASE("armory: the previous-page arrow at page 0 does nothing", "[stage42]") {
    Fixture f;
    auto s = f.between();
    s->handleEvent(f.ctx, UiEvent::mouseMove(320, 200));  // page 12
    click(*s, f.ctx, 1);
    s->update(f.ctx, 0.13);
    REQUIRE(s->view().page == 0);
    const size_t sounds = s->sfxRows().size();
    click(*s, f.ctx, 1);
    CHECK_FALSE(s->flashing());
    CHECK(s->sfxRows().size() == sounds);
    CHECK(s->view().page == 0);
}

TEST_CASE("armory: a replayed click that starts a flash keeps the rest of the queue", "[stage42]") {
    Fixture f;
    auto s = f.between();
    const ArmoryView& v = s->view();
    s->handleEvent(f.ctx, UiEvent::mouseMove(320, 200));  // page 12, card 13
    click(*s, f.ctx, 1);                                  // previous page: flashing
    REQUIRE(s->flashing());
    click(*s, f.ctx, 2);     // queued: next page, which flashes once page 0 is shown
    click(*s, f.ctx, 0x12);  // queued behind it: card 0 of whichever page is up
    s->update(f.ctx, 0.13);  // page 0; the replayed next page starts its own flash
    CHECK(v.page == 0);
    REQUIRE(s->flashing());
    CHECK(v.selectedCard == 13);
    s->update(f.ctx, 0.13);  // page 12, then the card click lands on it
    CHECK(v.page == 12);
    CHECK(v.selectedCard == 12);
}

TEST_CASE("armory: a stepper held when done's 399 opens is released by the button-up on the prompt",
          "[stage42]") {
    Fixture f;
    auto s = f.between();
    s->handleEvent(f.ctx, stepperDown(2, true));
    s->update(f.ctx, 0.01);
    REQUIRE(s->stepper(2).pos() == 1);
    s->handleEvent(f.ctx, UiEvent::key(UiKey::Enter));  // done -> 399, the arrow still held
    REQUIRE(s->confirmOpen());
    s->handleEvent(f.ctx, UiEvent::mouseUp(320, 240));  // released over the prompt
    CHECK_FALSE(s->stepper(2).captured());
    s->handleEvent(f.ctx, UiEvent::key(UiKey::Escape));  // No
    REQUIRE_FALSE(s->confirmOpen());
    for (int i = 0; i < 5; ++i) s->update(f.ctx, 0.25);
    CHECK(s->stepper(2).pos() == 1);

    // A right button-up does not release a hold.
    s->handleEvent(f.ctx, stepperDown(2, true));
    s->update(f.ctx, 0.01);
    UiEvent right = stepperUp(2, true);
    right.rightButton = true;
    s->handleEvent(f.ctx, right);
    CHECK(s->stepper(2).captured());
}

TEST_CASE("armory: a press and release in one frame steps the stepper once", "[stage42]") {
    Fixture f;
    auto s = f.between();
    s->handleEvent(f.ctx, stepperDown(2, true));
    s->handleEvent(f.ctx, stepperUp(2, true));  // no update between: a trackpad tap
    CHECK(s->stepper(2).pos() == 1);
    CHECK_FALSE(s->stepper(2).captured());
    s->handleEvent(f.ctx, UiEvent::mouseMove(320, 200));
    CHECK(s->view().brigadeOrg == 6);
}

// --- Done (AS §5.2, §6.1) ---------------------------------------------------------------------------

TEST_CASE("armory: between battles done asks 399 first; No stays; Yes flashes, then the reload", "[stage42]") {
    Fixture f;
    auto s = f.between();
    click(*s, f.ctx, 0);
    REQUIRE(s->confirmOpen());
    CHECK_FALSE(s->flashing());
    CHECK(s->sfxRows().empty());
    s->handleEvent(f.ctx, UiEvent::key(UiKey::Escape));  // No
    CHECK_FALSE(s->confirmOpen());
    CHECK_FALSE(s->flashing());
    s->update(f.ctx, 0.5);
    CHECK_FALSE(f.rec.lastRequested.has_value());
    CHECK(f.ctx.campaign.has_value());

    // Enter is the done button too (plan ruling 2), and Enter on 399 is Yes.
    s->handleEvent(f.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(s->confirmOpen());
    s->handleEvent(f.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(s->flashing());
    CHECK(s->sfxRows() == std::vector<size_t>{kSoundFxButpressRow});
    CHECK_FALSE(f.rec.lastRequested.has_value());
    s->update(f.ctx, 0.13);
    CHECK(s->done());
    // leaveArmory: the reload's stem lookup fails here (no corpus), which ends the campaign with a notice.
    CHECK(f.rec.noticeText.find("NoSuchBattle") != std::string::npos);
    CHECK(f.rec.lastRequested == GamePhase::MainMenu);
    CHECK_FALSE(f.ctx.campaign.has_value());
    // Done turns input and paint off: nothing touches the cleared run.
    s->handleEvent(f.ctx, UiEvent::mouseMove(320, 200));
    IndexedFramebuffer fb;
    s->render(f.ctx, fb);
}

TEST_CASE("armory: mid-battle done flashes and returns, with no 399", "[stage42]") {
    Fixture f;
    int done = 0;
    auto s = f.midBattle(&done);
    s->handleEvent(f.ctx, UiEvent::key(UiKey::Space));
    CHECK_FALSE(s->confirmOpen());
    REQUIRE(s->flashing());
    s->update(f.ctx, 0.05);
    CHECK(done == 0);
    s->update(f.ctx, 0.08);
    CHECK(done == 1);
    CHECK_FALSE(f.rec.lastRequested.has_value());
}

// --- The help bar and the cursor filter (AS §4) -----------------------------------------------------

TEST_CASE("armory: the help bar latches on entering an area, with 004cf890's blanks and swaps", "[stage42]") {
    Fixture f;
    auto s = f.between();
    s->handleEvent(f.ctx, UiEvent::mouseMove(610, 350));  // next page, at page 12 of 14 (the cascade)
    CHECK(s->helpText().empty());
    s->handleEvent(f.ctx, UiEvent::mouseMove(10, 350));  // previous page
    CHECK(s->helpText() == "Get previous page of information");
    click(*s, f.ctx, 1);
    s->update(f.ctx, 0.13);
    REQUIRE(s->view().page == 0);
    s->handleEvent(f.ctx, UiEvent::mouseMove(12, 352));  // same area: the text stays latched (#144)
    CHECK(s->helpText() == "Get previous page of information");
    s->handleEvent(f.ctx, UiEvent::mouseMove(320, 335));  // no area: blank
    CHECK(s->helpText().empty());
    s->handleEvent(f.ctx, UiEvent::mouseMove(10, 350));  // re-entered: now blank (page 0)
    CHECK(s->helpText().empty());

    s->handleEvent(f.ctx, UiEvent::mouseMove(85, 350));
    CHECK(s->helpText() == "Purchase Weapons for Infantry");
    click(*s, f.ctx, 3);
    s->handleEvent(f.ctx, UiEvent::mouseMove(320, 335));
    s->handleEvent(f.ctx, UiEvent::mouseMove(85, 350));
    CHECK(s->helpText() == "Purchase Weapons for All Unit Types");
    s->handleEvent(f.ctx, UiEvent::mouseMove(8, 400));  // the hidden corps scroller in a filter
    CHECK(s->helpText().empty());

    // The stat column blanks while the brigade panel is expanded; the edge row y = 389 is the first area's.
    s->handleEvent(f.ctx, UiEvent::mouseMove(300, 389));
    CHECK(s->helpText() == "Movement Points Remaining");
    click(*s, f.ctx, 11);
    s->handleEvent(f.ctx, UiEvent::mouseMove(300, 395));
    CHECK(s->helpText().empty());
    CHECK(s->helpIdAt(440, 380) == -1);  // no area
    CHECK(s->helpIdAt(450, 400) == 0xcc0);  // "Army Supply" has a help area but no cursor area
    CHECK_FALSE(s->sabreAt(450, 400));
}

TEST_CASE("armory: the sabre shows over enabled controls and the hidden scrollers, the hand elsewhere",
          "[stage42]") {
    Fixture f;
    auto s = f.between();
    s->handleEvent(f.ctx, UiEvent::mouseMove(320, 200));  // page 12
    CHECK(s->sabreAt(610, 445));       // done
    CHECK(s->sabreAt(10, 350));        // previous page
    CHECK_FALSE(s->sabreAt(610, 350)); // next page: none
    CHECK(s->sabreAt(30, 20));         // card 12 exists
    CHECK_FALSE(s->sabreAt(440, 20));  // card 14 does not
    CHECK(s->sabreAt(230, 445));       // Dismiss passes its gate
    CHECK_FALSE(s->sabreAt(320, 200)); // no cursor area
    CHECK(s->sabreAt(8, 400));         // a scroller strip: no click row covers it
}

// --- The tips modal (AS §5.1) -----------------------------------------------------------------------

TEST_CASE("armory: the tips show once per run, swallow input, and No sets hideWPInstructions", "[stage42]") {
    ArmoryScreen::resetTipsShownForTest();
    Fixture f(/*showTips=*/true);
    auto s = f.between();
    REQUIRE(s->tipsOpen());
    CHECK(std::string(s->tips()->message()) == ArmoryScreen::kTipsText);
    CHECK(s->tips()->leftLabel() == "No");
    s->handleEvent(f.ctx, UiEvent::mouseMove(320, 200));  // swallowed: no cascade under the modal
    CHECK(s->view().selectedCard == 0);
    s->handleEvent(f.ctx, UiEvent::key(UiKey::Escape));  // No
    CHECK_FALSE(s->tipsOpen());
    CHECK(f.prefs.hideWPInstructions);
    CHECK(Prefs::load(f.ctx.prefsPath).hideWPInstructions);
    s->handleEvent(f.ctx, UiEvent::mouseMove(320, 200));
    CHECK(s->view().selectedCard == 13);

    // Yes leaves the pref alone; and a second open in the same run shows nothing even so.
    ArmoryScreen::resetTipsShownForTest();
    Fixture g(/*showTips=*/true);
    auto t = g.between();
    REQUIRE(t->tipsOpen());
    t->handleEvent(g.ctx, UiEvent::key(UiKey::Enter));  // Yes
    CHECK_FALSE(g.prefs.hideWPInstructions);
    CHECK_FALSE(fs::exists(g.ctx.prefsPath));
    auto again = g.between();
    CHECK_FALSE(again->tipsOpen());
    int done = 0;
    CHECK_FALSE(g.midBattle(&done)->tipsOpen());

    // The pref alone hides them.
    ArmoryScreen::resetTipsShownForTest();
    Fixture h(/*showTips=*/false);
    CHECK_FALSE(h.between()->tipsOpen());
}

TEST_CASE("corpus: the tips text keeps its own 26 lines in the wider panel", "[corpus][stage42]") {
    const fs::path pics = corpusDataRoot() / "CWG2DATA" / "PICS";
    if (!fs::exists(pics / "FONTS.LBM")) SKIP("game data not present at " + pics.string());
    AppContext ctx{};
    ctx.menuFont = std::make_unique<FontAtlas>(FontAtlas::carve(loadLbm(pics / "FONTS.LBM"), kMenuFontSpec));
    IndexedFramebuffer fb;
    ConfirmModal m(ArmoryScreen::kTipsText);
    m.setPanelWidth(560);
    m.render(ctx, fb);
    CHECK(m.lineCount() == 26);
    CHECK(m.panelRect().h <= IndexedFramebuffer::kHeight);
    ConfirmModal narrow(ArmoryScreen::kTipsText);
    narrow.render(ctx, fb);
    CHECK(narrow.lineCount() > 26);  // the default 360 px re-wraps the long lines
}

// --- The entries (AS §6) ----------------------------------------------------------------------------

TEST_CASE("armory: the screen is GamePhase::Armory between battles, and plays the id-13 list there and mid-battle",
          "[stage42]") {
    Fixture f;
    auto screen = makeArmoryScreen(f.ctx);
    CHECK(screen->phase() == GamePhase::Armory);
    CHECK(phaseMusic(GamePhase::Armory) == nullptr);  // a four-tune row: the screen plays it

    // As battle_screen_test's music cases: a player over an empty directory self-disables on a
    // playList() and stays enabled on a stop().
    TempDir dir("armory_music");
    MusicPlayer music(dir / "no-such-music-subdir");
    f.ctx.music = &music;
    f.between();
    CHECK_FALSE(music.enabled());

    MusicPlayer silent(dir / "no-such-music-subdir");
    f.ctx.music = &silent;
    f.prefs.music = MusicMode::None;
    f.between();
    CHECK(silent.enabled());
    CHECK(silent.playlist().empty());

    // Mid-battle too: the tent and 0x9cd8 enter 0x3da through state_ChangePhase (#185).
    MusicPlayer battle(dir / "no-such-music-subdir");
    f.ctx.music = &battle;
    f.prefs.music = MusicMode::Historical;
    int done = 0;
    f.midBattle(&done);
    CHECK_FALSE(battle.enabled());
}

namespace {

BattleScreen& openBattle(Harness& h, std::unique_ptr<BattleScreen>& s, Prefs& prefs,
                         BattleModel model = makeTestModel()) {
    prefs.hideWPInstructions = true;
    h.ctx.prefs = &prefs;
    s = std::make_unique<BattleScreen>(std::move(model));
    s->enter(h.ctx);
    s->handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // the opening modal
    return *s;
}

TEST_CASE("Battle title follows the current turn, seat and pools (#213, #222)") {
    Harness h;
    Prefs prefs;
    std::unique_ptr<BattleScreen> holder;
    auto model = makeTestModel();
    model.set.info.firstTurn.year = 1863;
    auto& screen = openBattle(h, holder, prefs, std::move(model));
    auto& state = BattleScreenTestApi::modelForTest(screen).state;
    state.currentSide = -1;
    CHECK(screen.windowTitle(h.ctx) == Screen::kDefaultTitle);
    state.currentSide = 0;
    state.supplyPool = {21, 34};
    state.moralePool = {56, 78};
    CHECK(screen.windowTitle(h.ctx) == "CWG 2   January 1, 1863   7:00   Supply = 21, Army Morale = 56 ");
    state.currentSide = 1;
    CHECK(screen.windowTitle(h.ctx) == "CWG 2   January 1, 1863   7:00   Supply = 34, Army Morale = 78 ");
    ++state.turn;
    state.supplyPool[1] = -4;
    CHECK(screen.windowTitle(h.ctx) == "CWG 2   January 1, 1863   10:00   Supply = -4, Army Morale = 78 ");
    state.aiControlled[1] = true;
    CHECK(screen.windowTitle(h.ctx) == "Civil War Generals II");
    state.aiControlled[1] = false;
    screen.devOpenCommandTent(h.ctx);
    CHECK(screen.windowTitle(h.ctx) == "Civil War Generals II");
}

ArmoryScreen* armoryOverlay(const BattleScreen& s) {
    return dynamic_cast<ArmoryScreen*>(BattleScreenTestApi::overlayForTest(s));
}

void openWeaponPurchase(BattleScreen& s, AppContext& ctx) {
    REQUIRE(pressHudButton(s, ctx, BattleHud::kMenuButtonIndex));
    const Rect col = s.menuBar().headerRect(3);  // Officer's Reports
    s.handleEvent(ctx, UiEvent::mouseDown(col.x + col.w / 2, col.y + col.h / 2));
    const auto& entries = s.menuBar().columns()[3].entries;
    int entry = -1;
    for (int i = 0; i < int(entries.size()); ++i)
        if (entries[size_t(i)].command == menu_cmd::kWeaponPurchase) entry = i;
    REQUIRE(entry >= 0);
    const Rect r = s.menuBar().entryRect(3, entry);
    s.handleEvent(ctx, UiEvent::mouseDown(r.x + r.w / 2, r.y + r.h / 2));
}

}  // namespace

TEST_CASE("armory: the tent's Armory opens the view-only overlay, and its done returns to the tent",
          "[stage42]") {
    Harness h;
    Prefs prefs;
    RecordingScreenManager rec;
    h.ctx.screens = &rec;
    std::unique_ptr<BattleScreen> holder;
    BattleScreen& s = openBattle(h, holder, prefs);
    auto& model = BattleScreenTestApi::modelForTest(s);
    model.state.losses.weaponCostCaptured = {850, 3};
    model.set.info.fullName = "Manassas";
    s.devOpenCommandTent(h.ctx);
    const Rect a = CommandTentScreen::hotspotRect(TentHotspot::kArmory);
    s.handleEvent(h.ctx, UiEvent::mouseDown(a.x + a.w / 2, a.y + a.h / 2));
    s.handleEvent(h.ctx, UiEvent::mouseUp(a.x + a.w / 2, a.y + a.h / 2));
    ArmoryScreen* armory = armoryOverlay(s);
    REQUIRE(armory != nullptr);
    // The harness has no tent art (its load notice), but no Armory notice either.
    CHECK(rec.noticeText.find("Armory") == std::string::npos);
    CHECK(armory->phase() == GamePhase::Battle);
    IndexedFramebuffer fb;
    s.render(h.ctx, fb);
    CHECK(armory->view().midBattle);
    CHECK(armory->view().money == 850);
    CHECK(s.windowTitle(h.ctx) == "Civil War Generals II     Manassas    Army Supply = 850");
    CHECK(armory->view().leaders == &BattleScreenTestApi::modelForTest(s).state);
    CHECK(armory->view().leaderRecords == &BattleScreenTestApi::modelForTest(s).set.roster.leaders);
    CHECK(armory->view().ranks == &BattleScreenTestApi::modelForTest(s).set.ranks);

    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));  // done: the flash, no 399
    CHECK(armoryOverlay(s) != nullptr);
    s.update(h.ctx, 0.13);  // the forwarded tick ends the flash, and the transition applies
    CHECK(dynamic_cast<CommandTentScreen*>(BattleScreenTestApi::overlayForTest(s)) != nullptr);
}

TEST_CASE("armory: Weapon Purchase Screen (Ctrl-W) opens the Armory over the battle, refused on the AI's half",
          "[stage42]") {
    Harness h;
    installMenuFont(h.ctx);
    Prefs prefs;
    std::unique_ptr<BattleScreen> holder;
    BattleScreen& s = openBattle(h, holder, prefs);
    openWeaponPurchase(s, h.ctx);
    REQUIRE(armoryOverlay(s) != nullptr);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    s.update(h.ctx, 0.13);
    CHECK_FALSE(s.overlayOpen());  // back to the battle

    std::unique_ptr<BattleScreen> holder2;
    BattleScreen& ai = openBattle(h, holder2, prefs);
    BattleScreenTestApi::setAiSide(ai, BattleScreenTestApi::modelForTest(ai).state.currentSide, true);
    openWeaponPurchase(ai, h.ctx);
    CHECK_FALSE(ai.overlayOpen());
}

TEST_CASE("armory: the Ctrl-W key is the Weapon Purchase command, AI-half refusal included (accelerator table "
          "107: VK 'W' + FCONTROL -> 0x9cd8; #219)",
          "[stage46]") {
    Harness h;
    installMenuFont(h.ctx);
    Prefs prefs;
    std::unique_ptr<BattleScreen> holder;
    BattleScreen& s = openBattle(h, holder, prefs);
    s.handleEvent(h.ctx, UiEvent::text('w'));  // a bare W is not the accelerator
    CHECK_FALSE(s.overlayOpen());
    s.handleEvent(h.ctx, UiEvent::ctrl('W'));
    CHECK(armoryOverlay(s) != nullptr);

    std::unique_ptr<BattleScreen> holder2;
    BattleScreen& ai = openBattle(h, holder2, prefs);
    BattleScreenTestApi::setAiSide(ai, BattleScreenTestApi::modelForTest(ai).state.currentSide, true);
    ai.handleEvent(h.ctx, UiEvent::ctrl('W'));
    CHECK_FALSE(ai.overlayOpen());
}

// #253: the Armory keys its side and money on g_CampaignSideFlag (4cc30c, 4cdf71, 4cf5bf), and Ctrl-W's
// 00486980(1) refuses it unless that flag is the current player (486980..486994), then 004869b0(1). The flag
// is the picked side, or in hotseat the current player (004bf710 4bf856..4bf864; pins-s48-shell.md §1-2).
namespace {
struct ArmoryOpen {
    bool tent = false, ctrlW = false;
    int side = -1, money = -1;
};
ArmoryOpen armoryOpens(std::array<bool, 2> ai, int playerSide, int currentSide) {
    ArmoryOpen out;
    for (const bool viaTent : {true, false}) {
        Harness h;
        installMenuFont(h.ctx);
        Prefs prefs;
        BattleModel m = makeTestModel(playerSide);
        m.state.aiControlled = ai;
        m.state.currentSide = currentSide;
        m.state.losses.weaponCostCaptured = {850, 3};
        std::unique_ptr<BattleScreen> holder;
        BattleScreen& s = openBattle(h, holder, prefs, std::move(m));
        REQUIRE(s.model().state.currentSide == currentSide);
        if (viaTent) {
            s.devOpenCommandTent(h.ctx);
            const Rect a = CommandTentScreen::hotspotRect(TentHotspot::kArmory);
            s.handleEvent(h.ctx, UiEvent::mouseDown(a.x + a.w / 2, a.y + a.h / 2));
            s.handleEvent(h.ctx, UiEvent::mouseUp(a.x + a.w / 2, a.y + a.h / 2));
        } else {
            s.handleEvent(h.ctx, UiEvent::ctrl('W'));
        }
        ArmoryScreen* armory = armoryOverlay(s);
        (viaTent ? out.tent : out.ctrlW) = armory != nullptr;
        if (!armory) continue;
        IndexedFramebuffer fb;
        s.render(h.ctx, fb);
        const int side = armory->view().side, money = int(armory->view().money);
        if (out.side >= 0) {  // both routes show the same army
            CHECK(side == out.side);
            CHECK(money == out.money);
        }
        out.side = side;
        out.money = money;
    }
    return out;
}
}  // namespace

TEST_CASE("#253: in hotseat the Armory shows the current player's army and money, from the tent and Ctrl-W",
          "[stage48]") {
    // Set up as the Confederates; the Union's half.
    const ArmoryOpen unionHalf = armoryOpens({false, false}, /*playerSide=*/0, /*currentSide=*/1);
    CHECK(unionHalf.tent);
    CHECK(unionHalf.ctrlW);
    CHECK(unionHalf.side == 1);
    CHECK(unionHalf.money == 3);
    const ArmoryOpen rebelHalf = armoryOpens({false, false}, /*playerSide=*/0, /*currentSide=*/0);
    CHECK(rebelHalf.side == 0);
    CHECK(rebelHalf.money == 850);
}

TEST_CASE("#253: vs the AI the Armory keeps the human's army; Ctrl-W follows the tent's menu gate", "[stage48]") {
    const ArmoryOpen human = armoryOpens({false, true}, /*playerSide=*/0, /*currentSide=*/0);
    CHECK(human.ctrlW);
    CHECK(human.side == 0);
    CHECK(human.money == 850);
    CHECK_FALSE(armoryOpens({true, false}, /*playerSide=*/1, /*currentSide=*/0).ctrlW);  // the AI's half
    // Both sides AI: the flag is the picked side, and 004869b0(1) passes side 0's half only.
    CHECK(armoryOpens({true, true}, /*playerSide=*/0, /*currentSide=*/0).ctrlW);
    CHECK_FALSE(armoryOpens({true, true}, /*playerSide=*/1, /*currentSide=*/0).ctrlW);
    CHECK_FALSE(armoryOpens({true, true}, /*playerSide=*/1, /*currentSide=*/1).ctrlW);
}

namespace {
bool samePalette(const std::array<Color, 256>& a, const std::array<Color, 256>& b) {
    return std::equal(a.begin(), a.end(), b.begin(),
                      [](const Color& x, const Color& y) { return x.r == y.r && x.g == y.g && x.b == y.b; });
}
}  // namespace

TEST_CASE("armory: closing the mid-battle Armory, to the battle or to the tent, restores the battle palette",
          "[stage42]") {
    for (const bool fromTent : {false, true}) {
        INFO((fromTent ? "from the tent" : "from Ctrl-W"));
        Harness h;
        installMenuFont(h.ctx);
        Prefs prefs;
        std::unique_ptr<BattleScreen> holder;
        BattleScreen& s = openBattle(h, holder, prefs);
        const std::array<Color, 256> battle = h.ctx.palette.master();
        if (fromTent) {
            s.devOpenCommandTent(h.ctx);
            const Rect a = CommandTentScreen::hotspotRect(TentHotspot::kArmory);
            s.handleEvent(h.ctx, UiEvent::mouseDown(a.x + a.w / 2, a.y + a.h / 2));
            s.handleEvent(h.ctx, UiEvent::mouseUp(a.x + a.w / 2, a.y + a.h / 2));
        } else {
            openWeaponPurchase(s, h.ctx);
        }
        REQUIRE(armoryOverlay(s) != nullptr);
        // What ArmoryPainter::load does: WEAP_BIG's CMAP over 10..245.
        std::array<Color, 256> weapBig = battle;
        for (int i = 10; i < 246; ++i) weapBig[size_t(i)] = Color{uint8_t(i), 1, 2};
        h.ctx.palette.setRange(weapBig, 10, 0xec);
        REQUIRE_FALSE(samePalette(h.ctx.palette.master(), battle));

        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // done
        s.update(h.ctx, 0.13);
        CHECK(armoryOverlay(s) == nullptr);
        CHECK(s.overlayOpen() == fromTent);
        CHECK(samePalette(h.ctx.palette.master(), battle));  // the harness tent has no art to install over it
    }
}

// --- With lane A's rules ----------------------------------------------------------------------------

TEST_CASE("corpus: over BULL1's own army the open selects a brigade and the first mouse event its current weapon",
          "[corpus][stage42][stage42-merge]") {
    const fs::path root = corpusDataRoot() / "CWG2DATA";
    if (!fs::exists(root / "SCENARIO" / "BULL1.NSC")) SKIP("game data not present at " + root.string());
    AppContext ctx{};
    ctx.paths = GameDataPaths{root};
    Prefs prefs;
    prefs.hideWPInstructions = true;
    ctx.prefs = &prefs;
    const ScenarioSet set = loadScenarioSet(ctx.paths, findScenarioManifestByStem(ctx.paths, "BULL1"));
    const BattleModel model = cwg2::test::buildFixtureModel(set, 0);
    // As BattleScreen::openArmory builds it.
    ArmoryMidBattle in;
    in.orgs = set.roster.orgs;
    rebuildFightFlags(in.orgs, model.state, model.state.scenarioLevel);
    REQUIRE_FALSE(armoryCorps(in.orgs, 0).empty());
    in.state = &model.state;
    in.yearIndex = yearIndexAtTurn(ctx.paths, set.info, model.state.turn);
    in.leaderRecords = &set.roster.leaders;
    in.ranks = &set.ranks;
    ArmoryScreen s(std::move(in));
    s.enter(ctx);
    const ArmoryView& v = s.view();
    IndexedFramebuffer fb;
    s.render(ctx, fb);
    CHECK(v.leaderRecords == &set.roster.leaders);
    CHECK(v.ranks == &set.ranks);
    REQUIRE(v.brigadeOrg >= 0);
    REQUIRE_FALSE(v.cards.empty());
    CHECK(v.selectedCard == 0);
    s.handleEvent(ctx, UiEvent::mouseMove(320, 200));
    const int current = armoryCurrentWeapon(set.roster.orgs[size_t(v.brigadeOrg)],
                                            compactWeapons(loadArmyTables(ctx.paths).weapons));
    const auto it = std::find(v.cards.begin(), v.cards.end(), current);
    // 004ce6a0: the current weapon's card, or -1 (and page 0) when it is not offered.
    const int expected = it == v.cards.end() ? -1 : int(it - v.cards.begin());
    CHECK(v.selectedCard == expected);
    CHECK(v.page == expected - expected % 12);
}

// #193: the battle menu's Hospital Report (0x9cd9, Ctrl-H) beside Weapon Purchase (0x9cd8), which shares
// its shape (004d03b0 4d234b..4d23b1): g_IsCampaignGame, then 00486980(1); [0x4fe538] = 1 and 0x3d8.
TEST_CASE("hospital report from the battle menu: campaign only (0041f880 greys it), the menu gates, the side's "
          "text, and done back to the battle with no growth (00401000 cmd 3, [0x4fe538] set; #193)",
          "[stage51][hospital]") {
    Harness h;
    installMenuFont(h.ctx);
    Prefs prefs;
    {
        std::unique_ptr<BattleScreen> holder;
        BattleScreen& s = openBattle(h, holder, prefs);
        CHECK_FALSE(s.menuBar().enabled(menu_cmd::kHospitalReport));
        s.handleEvent(h.ctx, UiEvent::ctrl('H'));  // the handler's own g_IsCampaignGame test (4d234b)
        CHECK_FALSE(s.overlayOpen());
    }
    for (const int side : {0, 1}) {
        INFO("player side " << side);
        h.ctx.campaign = CampaignRun{};
        h.ctx.campaign->side = side;
        h.ctx.campaign->report.text = {"Confederate report\n", "Union report\n"};
        BattleModel m = makeTestModel(side);
        m.state.currentSide = side;
        std::unique_ptr<BattleScreen> holder;
        BattleScreen& s = openBattle(h, holder, prefs, std::move(m));
        CHECK(s.menuBar().enabled(menu_cmd::kHospitalReport));
        s.handleEvent(h.ctx, UiEvent::text('h'));  // a bare H is not the accelerator
        CHECK_FALSE(s.overlayOpen());
        s.handleEvent(h.ctx, UiEvent::ctrl('H'));
        auto* report = dynamic_cast<HospitalReportScreen*>(BattleScreenTestApi::overlayForTest(s));
        REQUIRE(report != nullptr);
        CHECK(report->text() == h.ctx.campaign->report.text[size_t(side)]);
        // Done: no growth and no Armory. continueAfterHospitalReport would find no parked battle here and
        // abandon the campaign.
        s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
        CHECK_FALSE(s.overlayOpen());
        CHECK(h.ctx.campaign.has_value());
    }
    {
        h.ctx.campaign = CampaignRun{};
        std::unique_ptr<BattleScreen> holder;
        BattleScreen& ai = openBattle(h, holder, prefs);
        BattleScreenTestApi::setAiSide(ai, BattleScreenTestApi::modelForTest(ai).state.currentSide, true);
        ai.handleEvent(h.ctx, UiEvent::ctrl('H'));  // 00486980(1) refuses it on the computer's half
        CHECK_FALSE(ai.overlayOpen());
    }
    h.ctx.campaign.reset();
}
