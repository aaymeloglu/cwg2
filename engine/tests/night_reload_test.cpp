// Stage 36 (#146): the day/night art follows the turn schedule at load and at every
// crossing (re/notes/night-reload.md). CHANCE2H, the historical Chancellorsville
// (ftime 22): turn 6 is 20:00 (night), turn 8 is 3:00 (night), turn 9 is 6:00 (dawn,
// which counts as day).
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>

#include "assets/lbm.h"
#include "battle_screen_test_util.h"
#include "corpus_util.h"
#include "gamedata/game_set.h"
#include "gamedata/gamedata_paths.h"
#include "gamedata/tileinfo.h"
#include "rules/turn.h"
#include "shell/battle_restore.h"
#include "shell/music_player.h"
#include "shell/save_file.h"
#include "shell/screens/battle_hud.h"
#include "shell/screens/battle_screen.h"
#include "shell/screens/battle_screen_test_api.h"
#include "shell_test_util.h"

namespace fs = std::filesystem;
using namespace cwg2;
using cwg2::test::corpusDataRoot;
using cwg2::test::Harness;
using cwg2::test::humanNoopHalf;
using cwg2::test::makeTestModel;

namespace {

bool samePalette(const std::array<Color, 256>& a, const std::array<Color, 256>& b) {
    for (size_t i = 0; i < a.size(); ++i)
        if (a[i].r != b[i].r || a[i].g != b[i].g || a[i].b != b[i].b) return false;
    return true;
}

// The master palette a MAINSCRN/NMAINSCR install leaves: the CMAP with the colour key, index 0,
// forced black (PaletteManager::setMaster).
std::array<Color, 256> installedPalette(const GameDataPaths& paths, bool night) {
    auto pal = loadLbm(paths.picsDir() / (night ? "NMAINSCR.LBM" : "MAINSCRN.LBM")).palette;
    pal[0] = Color{0, 0, 0};
    return pal;
}

std::vector<uint8_t> sheetPixels(const GameDataPaths& paths, const std::string& name) {
    return loadLbm(paths.picsDir() / name).pixels;
}

// The sheet behind the map's first hex's base tile, its HEX page name for `night`.
std::string hexPageName(const BattleScreen& s, const TileInfoTable& tileInfo, bool night) {
    const int row = tileInfo.rowForId(s.model().set.map.hexes.front().tileId);
    REQUIRE(row >= 0);
    return std::string(night ? "NHEX" : "HEX") + std::to_string(tileInfo.rows[size_t(row)].page + 1) + ".LBM";
}

// Every piece of the period art is the `night` one: the master palette (and the copy an overlay
// close restores), the hex tiles, the terrain modifiers and the map bits.
void checkPeriod(const BattleScreen& s, const AppContext& ctx, const TileInfoTable& tileInfo, bool night) {
    INFO("turn " << s.model().state.turn << ", expecting " << (night ? "night" : "day"));
    CHECK(s.model().night == night);
    const auto palette = installedPalette(ctx.paths, night);
    CHECK(samePalette(ctx.palette.master(), palette));
    const auto art = BattleScreenTestApi::periodArtForTest(s);
    CHECK(samePalette(art.battlePalette, palette));
    const auto tile = art.tiles.cellForTileId(s.model().set.map.hexes.front().tileId);
    REQUIRE(tile);
    CHECK(tile->sheet->pixels == sheetPixels(ctx.paths, hexPageName(s, tileInfo, night)));
    const auto mod = art.mods.cellForIndex(0);
    REQUIRE(mod);
    CHECK(mod->sheet->pixels == sheetPixels(ctx.paths, night ? "NMODIFIR.LBM" : "MODIFIER.LBM"));
    const auto counter = art.mapBits.counter(0);
    REQUIRE(counter);
    CHECK(counter->sheet->pixels == sheetPixels(ctx.paths, night ? "NMAPBITS.LBM" : "MAPBITS.LBM"));
}

// The map-bits sheet's address: a reload decodes into a fresh sheet before freeing the old one,
// so the address changes exactly when the art reloads.
const IndexedImage* mapBitsSheet(const BattleScreen& s) {
    const auto counter = BattleScreenTestApi::periodArtForTest(s).mapBits.counter(0);
    REQUIRE(counter);
    return counter->sheet;
}

int differingPixels(const IndexedFramebuffer& a, const IndexedFramebuffer& b) {
    int n = 0;
    for (int y = 0; y < IndexedFramebuffer::kHeight; ++y)
        for (int x = 0; x < IndexedFramebuffer::kWidth; ++x) n += a.pixel(x, y) != b.pixel(x, y);
    return n;
}

void playToTurn(BattleScreen& s, AppContext& ctx, int turn) {
    for (int guard = 0; s.model().state.turn < turn && guard < 4 * turn; ++guard) humanNoopHalf(s, ctx);
    REQUIRE(s.model().state.turn == turn);
    REQUIRE_FALSE(s.overlayOpen());
}

struct Chance2h {
    AppContext ctx;
    TileInfoTable tileInfo;
    Chance2h() {
        ctx.paths = GameDataPaths{corpusDataRoot() / "CWG2DATA"};
        tileInfo = loadTileInfo(ctx.paths.spreadDir() / "TILEINFO.TXT");
    }
    ScenarioSet scenario() const {
        return loadScenarioSet(ctx.paths, ctx.paths.scenarioDir() / "CHANCE2H.NSC");
    }
    bool nightAt(int turn) const {
        BattleState st;
        st.turn = turn;
        return TurnController::isNight(ctx.paths, scenario().info, st);
    }
};

bool corpusPresent() { return fs::exists(corpusDataRoot() / "CWG2DATA"); }

}  // namespace

TEST_CASE("corpus: CHANCE2H's art reloads at dusk and at dawn, once per crossing (#146)", "[corpus][stage36]") {
    if (!corpusPresent()) SKIP("game data not present at " + (corpusDataRoot() / "CWG2DATA").string());
    Chance2h c;
    REQUIRE_FALSE(c.nightAt(5));
    REQUIRE(c.nightAt(6));
    REQUIRE(c.nightAt(8));
    REQUIRE_FALSE(c.nightAt(9));

    BattleScreen s(BattleModel(c.scenario()), /*rngSeed=*/11, /*aiRngSeed=*/23);
    s.enter(c.ctx);
    checkPeriod(s, c.ctx, c.tileInfo, false);
    const IndexedImage* daySheet = mapBitsSheet(s);

    // No reload on an advance that stays day. One advance at a time: a reload decodes the new sheet
    // while the old one is alive, so a single reload always moves the address.
    for (int turn = 2; turn <= 5; ++turn) {
        playToTurn(s, c.ctx, turn);
        CHECK(mapBitsSheet(s) == daySheet);
    }
    playToTurn(s, c.ctx, 6);
    checkPeriod(s, c.ctx, c.tileInfo, true);
    const IndexedImage* nightSheet = mapBitsSheet(s);
    CHECK(nightSheet != daySheet);

    // What is drawn after the reload (map, box counters, minimap, panel thumbnail) is what a battle
    // loaded straight into turn 6 draws.
    {
        SaveGame save = s.buildSaveGame();
        save.scenarioStem = "CHANCE2H";
        save.displayName = "DUSK";
        RestoredBattle restored = restoreBattle(save, c.scenario(), c.tileInfo);
        BattleScreen loaded(std::move(restored.model), 11, 23, &restored.screen);
        AppContext loadedCtx;
        loadedCtx.paths = c.ctx.paths;
        loaded.enter(loadedCtx);
        while (loaded.turnModalOpen()) loaded.handleEvent(loadedCtx, UiEvent::key(UiKey::Enter));
        REQUIRE_FALSE(s.turnModalOpen());
        IndexedFramebuffer crossed, fresh;
        s.render(c.ctx, crossed);
        loaded.render(loadedCtx, fresh);
        CHECK(differingPixels(crossed, fresh) == 0);
    }

    for (int turn = 7; turn <= 8; ++turn) {  // 20:00 -> 24:00 -> 3:00: no reload
        playToTurn(s, c.ctx, turn);
        CHECK(mapBitsSheet(s) == nightSheet);
    }
    checkPeriod(s, c.ctx, c.tileInfo, true);
    playToTurn(s, c.ctx, 9);
    checkPeriod(s, c.ctx, c.tileInfo, false);
    CHECK(mapBitsSheet(s) != nightSheet);
}

TEST_CASE("corpus: after dusk, closing an overlay restores the night palette (#146)", "[corpus][stage36]") {
    if (!corpusPresent()) SKIP("game data not present at " + (corpusDataRoot() / "CWG2DATA").string());
    Chance2h c;
    BattleScreen s(BattleModel(c.scenario()), /*rngSeed=*/11, /*aiRngSeed=*/23);
    s.enter(c.ctx);
    playToTurn(s, c.ctx, 6);
    while (s.turnModalOpen()) s.handleEvent(c.ctx, UiEvent::key(UiKey::Enter));
    const Rect btn = BattleHud::buttonRect(BattleHud::kTentButtonIndex, s.model().state.currentSide);
    s.handleEvent(c.ctx, UiEvent::mouseDown(btn.x + btn.w / 2, btn.y + btn.h / 2));
    REQUIRE(s.overlayOpen());
    const auto night = installedPalette(c.ctx.paths, true);
    REQUIRE_FALSE(samePalette(c.ctx.palette.master(), night));  // the tent installed its own backdrop's
    s.handleEvent(c.ctx, UiEvent::key(UiKey::Escape));
    REQUIRE_FALSE(s.overlayOpen());
    CHECK(samePalette(c.ctx.palette.master(), night));
}

TEST_CASE("corpus: a restore takes the art from the saved turn, not the save's night key (#146, #151)",
          "[corpus][stage36]") {
    if (!corpusPresent()) SKIP("game data not present at " + (corpusDataRoot() / "CWG2DATA").string());
    Chance2h c;
    BattleScreen s(BattleModel(c.scenario()), /*rngSeed=*/11, /*aiRngSeed=*/23);
    s.enter(c.ctx);
    playToTurn(s, c.ctx, 7);

    // The save's key is the live flag; a forged (or pre-Stage-36, stale) key is ignored.
    const auto saveOf = [](const BattleScreen& screen) {
        SaveGame save = screen.buildSaveGame();
        save.scenarioStem = "CHANCE2H";  // the caller's job (buildSaveGame's own note)
        save.displayName = "NIGHT";
        return save;
    };
    SaveGame nightSave = saveOf(s);
    CHECK(nightSave.night);
    nightSave.night = false;
    RestoredBattle restored = restoreBattle(nightSave, c.scenario(), c.tileInfo);
    BattleScreen back(std::move(restored.model), 11, 23, &restored.screen);
    back.enter(c.ctx);
    checkPeriod(back, c.ctx, c.tileInfo, true);

    // The restored battle crosses back to day on schedule.
    playToTurn(back, c.ctx, 9);
    checkPeriod(back, c.ctx, c.tileInfo, false);

    SaveGame daySave = saveOf(back);
    CHECK_FALSE(daySave.night);
    daySave.night = true;
    RestoredBattle restoredDay = restoreBattle(daySave, c.scenario(), c.tileInfo);
    BattleScreen backDay(std::move(restoredDay.model), 11, 23, &restoredDay.screen);
    backDay.enter(c.ctx);
    checkPeriod(backDay, c.ctx, c.tileInfo, false);
}

TEST_CASE("an advance that does not end the battle re-picks the battle music (004bfc96, #146)", "[stage36]") {
    // MusicPlayer self-disables when playList() finds none of its files; attached after enter(),
    // it shows whether the advance itself asked for the music.
    Harness h;
    Prefs prefs;
    prefs.music = MusicMode::Historical;
    h.ctx.prefs = &prefs;
    BattleScreen s(makeTestModel(/*side=*/0));
    s.enter(h.ctx);
    MusicPlayer music(h.dir.path() / "no-such-music-subdir");
    h.ctx.music = &music;
    REQUIRE(music.enabled());
    s.devFinishEndTurn(h.ctx);
    REQUIRE(s.model().state.turn == 1);  // the first half's end: no battle end, no turn advance
    CHECK_FALSE(music.enabled());
}

TEST_CASE("a crossing with a missing night file keeps the day art and the half sequence goes on (#146)",
          "[stage36]") {
    for (const char* missing : {"", "NMAPBITS.LBM", "NHEX1.LBM", "NMAINSCR.LBM"}) {
        DYNAMIC_SECTION("missing: " << (*missing ? missing : "nothing")) {
            Harness h;
            if (*missing) fs::remove(h.dir / "PICS" / missing);
            BattleModel m = makeTestModel();
            m.set.info.lastTurn.hour = 2;  // three turns; Harness TURNTIME row 2 (turn 3) is night
            BattleScreen s(std::move(m), /*rngSeed=*/11, /*aiRngSeed=*/23);
            s.enter(h.ctx);
            const IndexedImage* daySheet = mapBitsSheet(s);
            for (int half = 0; half < 3; ++half) s.devFinishEndTurn(h.ctx);
            REQUIRE(s.model().state.turn == 2);
            while (s.turnModalOpen()) s.handleEvent(h.ctx, UiEvent::key(UiKey::Enter));
            REQUIRE_NOTHROW(s.devFinishEndTurn(h.ctx));  // the crossing into turn 3
            REQUIRE(s.model().state.turn == 3);
            CHECK(s.turnModalOpen());  // beginHalfModalSequence still ran
            CHECK(s.model().night == !*missing);
            CHECK((mapBitsSheet(s) == daySheet) == bool(*missing));
        }
    }
}

TEST_CASE("corpus: every advance re-installs palette entries 10..245, resetting the colour cycle (004bfc55)",
          "[corpus][stage36]") {
    if (!corpusPresent()) SKIP("game data not present at " + (corpusDataRoot() / "CWG2DATA").string());
    Chance2h c;
    BattleScreen s(BattleModel(c.scenario()), /*rngSeed=*/11, /*aiRngSeed=*/23);
    s.enter(c.ctx);
    const auto day = installedPalette(c.ctx.paths, false);
    c.ctx.palette.cycleStep();  // render_CyclePalette 004837b0 rotates 0x48..0x4b
    REQUIRE_FALSE(samePalette(c.ctx.palette.master(), day));
    humanNoopHalf(s, c.ctx);  // turn 1's first half ends: no crossing
    REQUIRE(s.model().state.turn == 1);
    CHECK(samePalette(c.ctx.palette.master(), day));
}
