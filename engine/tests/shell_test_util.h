#pragma once

#include <unistd.h>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

#include "gamedata/game_set.h"  // ScenarioSet, buildPlacement -- buildFixtureModel's own direct uses
#include "rules/battle_state.h"  // BattleUnit -- buildFixtureModel's own supply-stamp loop
#include "shell/screen_manager.h"
#include "shell/screens/ai_turn_driver.h"
#include "shell/screens/battle_screen.h"

namespace cwg2::test {

// RAII temp directory, lifted from game_set_test.cpp's pattern (that copy lives
// in an anonymous namespace, so the shell-screen tests get their own shared
// one here). Name is unique per process + call (pid + a process-wide counter)
// so `ctest -j` runs never collide; removed on destruction so a failed REQUIRE
// never leaks it.
class TempDir {
public:
    explicit TempDir(const std::string& label) {
        static std::atomic<int> counter{0};
        path_ = std::filesystem::temp_directory_path() /
                ("cwg2_" + label + "_" + std::to_string(::getpid()) + "_" +
                 std::to_string(counter.fetch_add(1)));
        std::filesystem::remove_all(path_);
        std::filesystem::create_directories(path_);
    }
    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path_, ec);  // best-effort; must not throw
    }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    const std::filesystem::path& path() const { return path_; }
    std::filesystem::path operator/(const std::string& child) const {
        return path_ / child;
    }

private:
    std::filesystem::path path_;
};

// A ScreenManager stub for driving shell-screen tests (Tasks 17-21). It carries
// a null factory (never builds a real screen graph) and overrides the two
// virtuals a screen calls to route or report: requestPhase() and showNotice().
// It records what it was asked for instead of acting, so a test can fire a
// button and assert on lastRequested / noticeShown without a live app loop.
class RecordingScreenManager : public ScreenManager {
public:
    RecordingScreenManager()
        : ScreenManager([](GamePhase) { return std::unique_ptr<Screen>{}; }) {}

    void requestPhase(GamePhase p) override {
        lastRequested = p;
        ++requestCount;
    }
    void showNotice(AppContext&, const std::string& message) override {
        noticeShown = true;
        noticeText = message;
    }
    GamePhase previousPhase() const override { return cannedPrevious; }

    // The caller a screen under test should return to (Options reads this).
    GamePhase cannedPrevious = GamePhase::ScenarioSelect;
    std::optional<GamePhase> lastRequested;
    int requestCount = 0;
    bool noticeShown = false;
    std::string noticeText;
};

// --- Synthetic asset writers (battle_screen_test.cpp's original pattern,
// shared once briefing_screen_test.cpp needed the same PICS/text fixtures)
// ------------------------------------------------------------------------
// Header-only (`inline`) since this file has no .cpp of its own and is
// included by multiple test translation units in the same binary.

namespace detail {
inline void pushBe16(std::vector<uint8_t>& v, uint16_t x) {
    v.push_back(uint8_t(x >> 8));
    v.push_back(uint8_t(x & 0xFF));
}
inline void pushBe32(std::vector<uint8_t>& v, uint32_t x) {
    pushBe16(v, uint16_t(x >> 16));
    pushBe16(v, uint16_t(x & 0xFFFF));
}
inline void pushTag(std::vector<uint8_t>& v, const char* tag) { v.insert(v.end(), tag, tag + 4); }
inline void pushChunk(std::vector<uint8_t>& v, const char* id, const std::vector<uint8_t>& body) {
    pushTag(v, id);
    pushBe32(v, uint32_t(body.size()));
    v.insert(v.end(), body.begin(), body.end());
    if (body.size() & 1) v.push_back(0);
}
}  // namespace detail

// Writes a minimal uncompressed IFF PBM (the game's only LBM variant) to
// `path`: a w x h, 8-bit indexed, grayscale-palette image whose top half is
// `fillIndex` and bottom half `fillIndex + 1` -- both non-zero (so a
// colorKey0 blit leaves a visible mark distinct from a framebuffer's
// fb.clear(0) background) and distinct from each other (so the sheet is
// non-uniform even where a fully-populated grid tiles the whole viewport
// with no background gaps showing).
inline void writeMinimalLbm(const std::filesystem::path& path, int w, int h,
                            uint8_t fillIndex) {
    std::vector<uint8_t> bmhd;
    detail::pushBe16(bmhd, uint16_t(w));
    detail::pushBe16(bmhd, uint16_t(h));
    detail::pushBe16(bmhd, 0);
    detail::pushBe16(bmhd, 0);
    bmhd.push_back(8);
    bmhd.push_back(0);
    bmhd.push_back(0);  // uncompressed
    bmhd.push_back(0);
    detail::pushBe16(bmhd, 0);
    bmhd.push_back(10);
    bmhd.push_back(11);
    detail::pushBe16(bmhd, uint16_t(w));
    detail::pushBe16(bmhd, uint16_t(h));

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
    detail::pushTag(inner, "PBM ");
    detail::pushChunk(inner, "BMHD", bmhd);
    detail::pushChunk(inner, "CMAP", cmap);
    detail::pushChunk(inner, "BODY", body);
    std::vector<uint8_t> bytes;
    detail::pushTag(bytes, "FORM");
    detail::pushBe32(bytes, uint32_t(inner.size()));
    bytes.insert(bytes.end(), inner.begin(), inner.end());

    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
}

// Minimal RIFF/WAVE PCM writer for exercising WAV-consuming code against real
// files on disk (wav_test.cpp's makeWav builds the same bytes in memory only;
// that helper is private to its own TU, and both MusicPlayer/SfxPlayer load
// by path). Hoisted here from sfx_player_test.cpp once a second WAV-writing
// caller (Task 10, event WAVs) was expected imminently -- same idiom as the
// LBM writer above.
inline void writeMinimalWav(const std::filesystem::path& path, uint32_t rate, uint16_t channels,
                            uint16_t bits, const std::vector<uint8_t>& samples) {
    auto push16 = [](std::vector<uint8_t>& v, uint16_t x) {
        v.push_back(uint8_t(x & 0xFF));
        v.push_back(uint8_t(x >> 8));
    };
    auto push32 = [](std::vector<uint8_t>& v, uint32_t x) {
        v.push_back(uint8_t(x & 0xFF));
        v.push_back(uint8_t((x >> 8) & 0xFF));
        v.push_back(uint8_t((x >> 16) & 0xFF));
        v.push_back(uint8_t((x >> 24) & 0xFF));
    };
    auto pushTag = [](std::vector<uint8_t>& v, const char* tag) { v.insert(v.end(), tag, tag + 4); };

    std::vector<uint8_t> v;
    pushTag(v, "RIFF");
    push32(v, 0);  // RIFF size — parseWav doesn't rely on it
    pushTag(v, "WAVE");
    pushTag(v, "fmt ");
    push32(v, 16);
    push16(v, 1);  // PCM
    push16(v, channels);
    push32(v, rate);
    push32(v, rate * channels * (bits / 8));  // byte rate
    push16(v, uint16_t(channels * (bits / 8)));  // block align
    push16(v, bits);
    pushTag(v, "data");
    push32(v, uint32_t(samples.size()));
    v.insert(v.end(), samples.begin(), samples.end());

    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char*>(v.data()), std::streamsize(v.size()));
}

inline void writeTextFile(const std::filesystem::path& path, const std::string& content) {
    std::ofstream f(path, std::ios::binary);
    f.write(content.data(), std::streamsize(content.size()));
}

// --- Synthetic fonts for "which font did the screen actually pick" tests ---
// Two solid-ink sheets whose carved glyphs differ sharply in width (cellWidth
// 20 vs 6, both non-space so scanGlyphWidth clamps to the full cell) -- lets a
// test tell WHICH of ctx.menuFont/ctx.smallFont a screen actually drew with by
// measuring the rendered ink span, without exposing a screen's private font-
// choice helper. [Quality fold: hoisted from options_screen_test.cpp (the
// GH #24 fix's regression test, the original single copy) once
// load_save_screen_test.cpp needed the identical pair for the GH #7
// review-round follow-up (LoadSaveShellScreen's save-name field) rather than
// growing a second copy.]
inline FontAtlas wideSyntheticFont() {
    IndexedImage sheet;
    sheet.width = 640;
    sheet.height = 32;
    sheet.pixels.assign(size_t(sheet.width) * sheet.height, 1);
    for (auto& c : sheet.palette) c = Color{200, 200, 200};
    return FontAtlas::carve(sheet, FontAtlas::CarveSpec{0, 0, FontAtlas::kNoExtended, 0,
                                                         /*cellWidth=*/20, /*cellHeight=*/8,
                                                         /*lineAdvance=*/8, "wide-synthetic"});
}
inline FontAtlas narrowSyntheticFont() {
    IndexedImage sheet;
    sheet.width = 640;
    sheet.height = 32;
    sheet.pixels.assign(size_t(sheet.width) * sheet.height, 1);
    for (auto& c : sheet.palette) c = Color{200, 200, 200};
    return FontAtlas::carve(sheet, FontAtlas::CarveSpec{0, 0, FontAtlas::kNoExtended, 0,
                                                         /*cellWidth=*/6, /*cellHeight=*/6,
                                                         /*lineAdvance=*/6, "narrow-synthetic"});
}

// --- AiTurnDriver human-simulation helpers -----------------------------
// [Quality fold ledger item 10]: hoisted from ai_turn_test.cpp (was the
// single copy) so Task 15's own end-to-end test can reuse the identical
// human-simulation loop rather than growing a third copy.

// enter() always opens the turn-1 handover modal (battle_screen.cpp's own
// beginHalfModalSequence, called unconditionally regardless of who's AI).
// AiTurnDriver's OWN dismissIncomingHandoverModal() only ever runs from
// INSIDE planHalf(), so a test that injects a plan directly via
// setPlanForTest() (bypassing planHalf() entirely) must dismiss this ONE
// pre-existing modal itself first -- otherwise tick()'s own mid-half pause
// check (ai_turn_driver.h's own "MODALS (FIX ROUND)" citation) finds it
// still open and refuses to dispatch anything.
// Enter on the open modal. On the resupply ladder it starts the OK's press flash (#280); one update then
// runs the flash out and confirms, as the 120 ms would.
inline void pressEnter(BattleScreen& s, AppContext& ctx) {
    s.handleEvent(ctx, UiEvent::key(UiKey::Enter));
    if (s.resupplyModalOpen() && s.resupplyModal()->okPressActive()) s.update(ctx, 1.0);
}

inline void dismissEnterModal(BattleScreen& s, AppContext& ctx) {
    if (s.turnModalOpen()) s.handleEvent(ctx, UiEvent::key(UiKey::Enter));
}

// Runs tick() until the half ends, simulating a human who promptly clicks
// OK on every modal that opens along the way -- a genuine attack-result
// modal mid-half (ai_turn_driver.h's own "MODALS (FIX ROUND)" citation: the
// driver itself never auto-dismisses one of those; only the ONE
// incoming-handover modal is auto-answered, silently, inside planHalf()).
// This loop lives entirely in the CALLER -- it is explicitly playing the
// human's own role, not a hidden drain the driver performs on its own
// behalf.
inline int runFullHalfSimulatingHuman(AiTurnDriver& driver, BattleScreen& s, AppContext& ctx) {
    int ticks = 0;
    bool more = true;
    while (more) {
        more = driver.tick(ctx);
        ++ticks;
        if (more && s.turnModalOpen()) s.handleEvent(ctx, UiEvent::key(UiKey::Enter));
    }
    return ticks;
}

// Simulates a HUMAN half that does nothing but immediately end its turn --
// battle_screen_test.cpp's own established Ctrl+T-then-Enter pattern
// generalized into a drain loop. [Quality fold: hoisted from
// ai_battle_e2e_test.cpp (was the single copy) so ai_turn_test.cpp's own
// Wave 8 Task S tests -- which need to drive a vs-AI battle past a human
// half to reach the AI's SECOND half -- can reuse the identical helper
// rather than growing a second copy.] FIRST dismisses whatever the
// PRECEDING half's own transition left open (the incoming handover modal,
// possibly chained with an arrival notice -- beginHalfModalSequence's own
// "up to 3 entries" citation): handleEvent's own turnModal_ guard swallows
// every OTHER event, T included, while a modal owns input, so pressing T
// before this drain would silently no-op. Only once no modal is left open
// does T open the bulk-resupply modal, confirmed (at its default Full tier)
// by an Enter; further Enters drain whatever handover/arrival chain that
// end-turn itself queues for the NEXT side.
inline void humanNoopHalf(BattleScreen& s, AppContext& ctx, int guardTicks = 8) {
    int i = 0;
    while (s.turnModalOpen() && i++ < guardTicks) s.handleEvent(ctx, UiEvent::key(UiKey::Enter));
    s.handleEvent(ctx, UiEvent::ctrl('T'));
    while ((s.turnModalOpen() || s.resupplyModalOpen()) && i++ < guardTicks) pressEnter(s, ctx);
}

// --- Battle fixture model builder ---------------------------------------
// [Stage 8 Task 1, ledger 20]: hoisted from battle_screen_test.cpp, whose
// screen-level fixtures repeated this exact tail (buildPlacement, then wrap
// in a BattleModel, set playerSide, and -- since a synthetic UnitRecord
// carries no raw UDT blob, so BattleState::supply defaults to 0, which
// the ladder's supply rung rejects outright -- optionally stamp every
// unit's supply directly) roughly a dozen times, varying only in playerSide
// (always 0 in practice, but left open) and whether/what supply value the
// test needs. The org/roster construction itself stays at the call site:
// battle_screen_test.cpp's own resolveTestRoster() closes over that file's
// local kUnitTypeText/kWeaponText fixtures, so it can't be hoisted here
// without dragging file-local text blobs along -- only the placement+model
// tail is genuinely shared shape.
inline BattleModel buildFixtureModel(ScenarioSet set, int playerSide = 0, int supply = 0) {
    set.placement = buildPlacement(set.roster.units);
    BattleModel m(std::move(set));
    m.playerSide = playerSide;
    if (supply > 0) {
        for (BattleUnit& u : m.state.units) u.supply = supply;
    }
    return m;
}

// Stage 8 W1-C --combat-log diagnostics: the two small helpers every
// combat-log- or grind-reading test (battle_screen_test.cpp, charge_screen_test.cpp,
// melee_log_test.cpp) shares.
inline std::vector<std::string> readLines(const std::filesystem::path& path) {
    std::vector<std::string> lines;
    std::ifstream in(path);
    std::string line;
    while (std::getline(in, line)) lines.push_back(line);
    return lines;
}

inline std::vector<std::string> linesWithPrefix(const std::vector<std::string>& lines, const std::string& prefix) {
    std::vector<std::string> out;
    for (const std::string& l : lines)
        if (l.rfind(prefix, 0) == 0) out.push_back(l);
    return out;
}

}  // namespace cwg2::test
