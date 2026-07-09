// Tests for BattleScreen (shell/screens/battle_screen.h, Stage 5 Task 10):
// palette install, the opening turn modal + auto-select, keyboard scroll,
// Escape/previousPhase, and the shared turnScheduleIsNight/battleTurnCount
// helpers. Screens are testable without SDL (Stage 4 precedent) — the
// Harness below builds a full synthetic PICS/SPREAD tree in a TempDir so
// BattleScreen::enter() exercises its real loaders end to end, and a
// synthetic ScenarioSet/roster built directly as C++ structs (map_renderer_
// test.cpp's pattern) so no .SCF/.MHX/.UDT parsing is needed for the model.
#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

#include "battle/battle_model.h"
#include "gamedata/game_set.h"
#include "gamedata/turn_schedule.h"
#include "platform/framebuffer.h"
#include "shell/screens/battle_screen.h"
#include "shell_test_util.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::test::RecordingScreenManager;
using cwg2::test::TempDir;

namespace {

// --- Minimal IFF PBM writer (lbm_test.cpp's in-memory pattern, written to
// disk here since BattleScreen's loaders read real files) ------------------

void pushBe16(std::vector<uint8_t>& v, uint16_t x) {
    v.push_back(uint8_t(x >> 8));
    v.push_back(uint8_t(x & 0xFF));
}
void pushBe32(std::vector<uint8_t>& v, uint32_t x) {
    pushBe16(v, uint16_t(x >> 16));
    pushBe16(v, uint16_t(x & 0xFFFF));
}
void pushTag(std::vector<uint8_t>& v, const char* tag) { v.insert(v.end(), tag, tag + 4); }
void pushChunk(std::vector<uint8_t>& v, const char* id, const std::vector<uint8_t>& body) {
    pushTag(v, id);
    pushBe32(v, uint32_t(body.size()));
    v.insert(v.end(), body.begin(), body.end());
    if (body.size() & 1) v.push_back(0);
}

// A w x h PBM (compression 0): the top half is `fillIndex`, the bottom half
// `fillIndex + 1` — both non-zero (a colorKey0 blit leaves a visible mark
// distinct from the framebuffer's fb.clear(0) background) AND distinct from
// each other, so the sheet is non-uniform even where a fully-populated hex
// grid tiles the whole viewport with no background gaps left showing (a
// solid-fill single-index cell would otherwise make "not all one index"
// trivially false regardless of whether terrain actually drew).
void writeMinimalLbm(const fs::path& path, int w, int h, uint8_t fillIndex) {
    std::vector<uint8_t> bmhd;
    pushBe16(bmhd, uint16_t(w));
    pushBe16(bmhd, uint16_t(h));
    pushBe16(bmhd, 0);
    pushBe16(bmhd, 0);
    bmhd.push_back(8);
    bmhd.push_back(0);
    bmhd.push_back(0);  // uncompressed
    bmhd.push_back(0);
    pushBe16(bmhd, 0);
    bmhd.push_back(10);
    bmhd.push_back(11);
    pushBe16(bmhd, uint16_t(w));
    pushBe16(bmhd, uint16_t(h));

    std::vector<uint8_t> cmap(256 * 3, 0);
    for (int i = 0; i < 256; ++i) {
        cmap[size_t(i) * 3 + 0] = uint8_t(i);
        cmap[size_t(i) * 3 + 1] = uint8_t(i);
        cmap[size_t(i) * 3 + 2] = uint8_t(i);
    }

    std::vector<uint8_t> body(size_t(w) * h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            body[size_t(y) * w + x] = uint8_t(y < h / 2 ? fillIndex : fillIndex + 1);

    std::vector<uint8_t> inner;
    pushTag(inner, "PBM ");
    pushChunk(inner, "BMHD", bmhd);
    pushChunk(inner, "CMAP", cmap);
    pushChunk(inner, "BODY", body);
    std::vector<uint8_t> bytes;
    pushTag(bytes, "FORM");
    pushBe32(bytes, uint32_t(inner.size()));
    bytes.insert(bytes.end(), inner.begin(), inner.end());

    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
}

void writeTextFile(const fs::path& path, const std::string& content) {
    std::ofstream f(path, std::ios::binary);
    f.write(content.data(), std::streamsize(content.size()));
}

// TILEINFO.TXT: one row, id 1 -> page 0, cellX 0, cellY 0 — matching
// HEX1.LBM's single 70x60 cell (tile_set_test.cpp's kMini row shape).
const std::string kTileInfoText =
    "ID\tTerrFx ID\tDescription\tPage\tX\tY\tPattern\tBasePat\tOverlay\t"
    "Road pat\tCoast\tStream\tRail\tWall\tFort\tRocky Knoll\r\n"
    "1\t1\tTest\t0\t0\t0\t9999999\t99\t0\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\t5555555\r\n";

// UNITTYPE.TXT: header only (map_renderer_test.cpp's blankUnitTypesTable) —
// MapRenderer's ctor only resolves column INDICES from the header; zero data
// rows is fine since this fixture doesn't exercise unit figure rendering.
const std::string kUnitTypeText = "ID\tGfx id#\tclass\tStack\t3Sizes?\r\n";

// TURNTIME.TXT (headerless, docs/formats/scf.md): 3 rows, index 0 = day
// (col1=0), index 2 = night (col1=1). ftime=0/ltime=1, same calendar day ->
// daySpan=0 -> turn count (1-0) + 0*3 + 1 = 2.
const std::string kTurnTimeText = "7:00\t0\r\n10:00\t0\r\n20:00\t1\r\n";

struct Harness {
    TempDir dir{"battle_screen"};
    AppContext ctx{};

    Harness() {
        fs::create_directories(dir / "PICS");
        fs::create_directories(dir / "SPREAD");
        for (const char* name : {"MAINSCRN.LBM", "NMAINSCR.LBM", "HEX1.LBM", "NHEX1.LBM",
                                  "SOUTH1.LBM", "SOUTH2.LBM", "SOUTH3.LBM", "SOUTH4.LBM",
                                  "NORTH1.LBM", "NORTH2.LBM", "NORTH3.LBM", "NORTH4.LBM",
                                  "MAPBITS.LBM", "NMAPBITS.LBM", "MODIFIER.LBM", "NMODIFIR.LBM"})
            writeMinimalLbm(dir / "PICS" / name, 70, 60, /*fillIndex=*/5);
        writeTextFile(dir / "SPREAD" / "TILEINFO.TXT", kTileInfoText);
        writeTextFile(dir / "SPREAD" / "UNITTYPE.TXT", kUnitTypeText);
        writeTextFile(dir / "SPREAD" / "TURNTIME.TXT", kTurnTimeText);
        ctx.paths = GameDataPaths{dir.path()};
    }
};

// A 30x30 map (plenty of scroll room — a 3x3 map's whole extent already fits
// the 640x480 viewport, so Camera's own clamp would pin scrollCol/Row at 0
// regardless of what the screen asks for), one unit per side, tileId 1
// everywhere (resolves to HEX1.LBM's sole cell via kTileInfoText above).
ScenarioSet makeSet() {
    ScenarioSet set;
    set.info.fullName = "Test Battle";
    set.info.firstTurn = GameDate{/*month=*/1, /*day=*/1, /*year=*/2000, /*hour=*/0};
    set.info.lastTurn = GameDate{/*month=*/1, /*day=*/1, /*year=*/2000, /*hour=*/1};
    set.map.info.xsize = 30;
    set.map.info.ysize = 30;
    set.map.hexes.assign(30 * 30, MapHex{});
    for (MapHex& h : set.map.hexes) {
        h.tileId = 1;
        h.u16 = 99999;      // no terrain mod
        h.labelId = 99999;  // no label
    }

    UnitRecord confed;
    confed.id = 1;
    confed.side = 0;
    confed.hexId = 505;  // col 5, row 5
    confed.arrivalTurn = 0;
    UnitRecord unionUnit;
    unionUnit.id = 2;
    unionUnit.side = 1;
    unionUnit.hexId = 1010;  // col 10, row 10
    unionUnit.arrivalTurn = 0;
    set.roster.units = {confed, unionUnit};
    set.placement = buildPlacement(set.roster.units);
    set.labels = buildMapLabels({});
    return set;
}

BattleModel makeTestModel(int side = 0, bool night = false) {
    BattleModel m;
    m.set = makeSet();
    m.playerSide = side;
    m.night = night;
    return m;
}

}  // namespace

TEST_CASE("phase() is GamePhase::Battle") {
    BattleScreen s(makeTestModel());
    CHECK(s.phase() == GamePhase::Battle);
}

TEST_CASE("wantsPaletteCycle is false") {
    BattleScreen s(makeTestModel());
    CHECK_FALSE(s.wantsPaletteCycle());
}

TEST_CASE("enter() installs the battle palette and composes a frame") {
    Harness h;
    BattleScreen s(makeTestModel());
    REQUIRE_NOTHROW(s.enter(h.ctx));

    // Stage 4 rule: palette entry 0 forced black on install (PaletteManager::
    // setMaster).
    const Color black = h.ctx.palette.master()[0];
    CHECK(black.r == 0);
    CHECK(black.g == 0);
    CHECK(black.b == 0);

    IndexedFramebuffer fb;
    s.render(h.ctx, fb);
    bool sawDifference = false;
    const uint8_t corner = fb.pixel(0, 0);
    for (int y = 0; y < IndexedFramebuffer::kHeight && !sawDifference; ++y) {
        for (int x = 0; x < IndexedFramebuffer::kWidth; ++x) {
            if (fb.pixel(x, y) != corner) {
                sawDifference = true;
                break;
            }
        }
    }
    CHECK(sawDifference);  // terrain drew something, not a uniform frame
}

TEST_CASE("opens with the turn modal; OK dismisses and selects the first player unit") {
    Harness h;
    BattleScreen s(makeTestModel(/*side=*/0));
    s.enter(h.ctx);

    REQUIRE(s.turnModalOpen());
    CHECK(s.turnModalMessage() ==
         "Confederate Commander: Prepare to issue orders.\nTurn 1 out of 2");
    CHECK_FALSE(s.model().selectedUnit.has_value());

    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    CHECK_FALSE(s.turnModalOpen());
    REQUIRE(s.model().selectedUnit.has_value());
    CHECK(*s.model().selectedUnit == 0);  // the Confederate unit, index 0
}

TEST_CASE("Union side sees the Union modal and selects the Union unit") {
    Harness h;
    BattleScreen s(makeTestModel(/*side=*/1));
    s.enter(h.ctx);

    CHECK(s.turnModalMessage() == "Union Commander: Prepare to issue orders.\nTurn 1 out of 2");
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
    REQUIRE(s.model().selectedUnit.has_value());
    CHECK(*s.model().selectedUnit == 1);  // the Union unit, index 1
}

TEST_CASE("arrow keys scroll one hex step; camera clamps") {
    Harness h;
    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss the modal first
    REQUIRE_FALSE(s.turnModalOpen());
    REQUIRE(s.camera() != nullptr);

    const int col0 = s.camera()->scrollCol();
    const int row0 = s.camera()->scrollRow();

    s.handleEvent(h.ctx, UiEvent::key(UiKey::Right));  // col+1 (input_ScrollMapView case 3)
    CHECK(s.camera()->scrollCol() == col0 + 1);
    CHECK(s.camera()->scrollRow() == row0);

    s.handleEvent(h.ctx, UiEvent::key(UiKey::Left));  // col-1 (case 4) — back to start
    CHECK(s.camera()->scrollCol() == col0);

    s.handleEvent(h.ctx, UiEvent::key(UiKey::Down));  // row+1 (case 2)
    CHECK(s.camera()->scrollRow() == row0 + 1);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Up));  // row-1 (case 1) — back to start
    CHECK(s.camera()->scrollRow() == row0);

    // Clamp: Home (NW: col-1,row-1) driven far past the map edge holds at 0.
    for (int i = 0; i < 40; ++i) s.handleEvent(h.ctx, UiEvent::key(UiKey::Home));
    CHECK(s.camera()->scrollCol() == 0);
    CHECK(s.camera()->scrollRow() == 0);
}

TEST_CASE("Escape returns to previousPhase") {
    Harness h;
    RecordingScreenManager rec;
    rec.cannedPrevious = GamePhase::ScenarioSelect;
    h.ctx.screens = &rec;

    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));  // dismiss modal (it swallows Escape too)
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));
    CHECK(rec.lastRequested == GamePhase::ScenarioSelect);
}

TEST_CASE("Escape while the turn modal is open dismisses the modal, not the screen") {
    Harness h;
    RecordingScreenManager rec;
    h.ctx.screens = &rec;

    BattleScreen s(makeTestModel());
    s.enter(h.ctx);
    REQUIRE(s.turnModalOpen());
    s.handleEvent(h.ctx, UiEvent::key(UiKey::Escape));
    CHECK_FALSE(s.turnModalOpen());          // modal consumed the Escape
    CHECK_FALSE(rec.lastRequested.has_value());  // no phase change yet
}

TEST_CASE("a missing PICS/SPREAD tree shows a notice instead of crashing") {
    TempDir dir{"battle_screen_missing"};
    AppContext ctx{};
    RecordingScreenManager rec;
    ctx.screens = &rec;
    ctx.paths = GameDataPaths{dir.path()};  // empty: no PICS/, no SPREAD/
    // ctx.music is left null, so this doesn't cover "a failed enter() never
    // starts a track" (battle_screen.cpp only calls ctx.music->play() once
    // every risky load above has succeeded). MusicPlayer is concrete and
    // SDL-audio-backed, not an interface with a recording double the way
    // ScreenManager has RecordingScreenManager — even a real instance can't
    // distinguish "play() never called" from "play() called but failed for
    // lack of SDL_INIT_AUDIO" via playing() alone (both leave it empty), so
    // asserting on it here would be a placebo, not real coverage.

    BattleScreen s(makeTestModel());
    REQUIRE_NOTHROW(s.enter(ctx));
    CHECK(rec.noticeShown);
    CHECK_FALSE(s.turnModalOpen());  // never built — assetsLoaded_ stayed false

    IndexedFramebuffer fb;
    REQUIRE_NOTHROW(s.render(ctx, fb));  // camera_/renderer_ unset; must not crash
}

// --- turnScheduleIsNight / battleTurnCount --------------------------------

TEST_CASE("turnScheduleIsNight reads the TURNTIME.TXT second column") {
    Harness h;
    CHECK_FALSE(turnScheduleIsNight(h.ctx.paths, 0));  // "7:00\t0"
    CHECK_FALSE(turnScheduleIsNight(h.ctx.paths, 1));  // "10:00\t0"
    CHECK(turnScheduleIsNight(h.ctx.paths, 2));        // "20:00\t1"
    CHECK_FALSE(turnScheduleIsNight(h.ctx.paths, -1));  // out of range -> false, no throw
    CHECK_FALSE(turnScheduleIsNight(h.ctx.paths, 99));
}

TEST_CASE("battleTurnCount applies the scf.md formula") {
    Harness h;
    ScenarioInfo info;
    info.firstTurn = GameDate{6, 1, 1862, 4};
    info.lastTurn = GameDate{6, 3, 1862, 10};  // 2 calendar days later
    // (10-4) + 2*3 + 1 = 13 (kTurnTimeText has 3 rows -> g_NumTurns = 3).
    CHECK(battleTurnCount(h.ctx.paths, info) == 13);
}

// --- Corpus: real BULL1 ground truth (battlefield.md "Turn 1 out of 48") --

namespace {
fs::path corpusDataRoot() {
    if (const char* env = std::getenv("CWG2_DATA")) return fs::path(env);
    return fs::path(CWG2_REPO_ROOT) / "iso" / "CWG2DATA";
}
}  // namespace

TEST_CASE("corpus: BULL1's real ftime/ltime/dates produce battlefield.md's captured turn count",
         "[corpus]") {
    const fs::path root = corpusDataRoot();
    if (!fs::exists(root)) SKIP("game data not present at " + root.string());

    const GameDataPaths paths{root};
    const ScenarioInfo info = loadScenarioInfo(paths.scenarioDir() / "BULL1.SCF");
    // Hand-computed from the shipped BULL1.SCF (ftime=8, ltime=26, fday=20,
    // lday=21, same month/year -> daySpan=1) and the shipped 29-row
    // TURNTIME.TXT: (26-8) + 1*29 + 1 = 48 — battlefield.md's captured
    // "Turn 1 out of 48". Hardcoded, not re-derived through battleTurnCount's
    // own machinery.
    CHECK(battleTurnCount(paths, info) == 48);
    // BULL1's ftime=8 row ("10:00") is daytime — matches battlefield.md's
    // "This session was daytime" (unitgfx.md Q2).
    CHECK_FALSE(turnScheduleIsNight(paths, info.firstTurn.hour));
}
