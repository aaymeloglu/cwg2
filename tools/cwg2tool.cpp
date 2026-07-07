// cwg2tool — asset toolkit: view LBM pictures, play WAV audio, play SMK video,
// print format info. The manual companion to the corpus tests, and the
// format-debugging workhorse for Stage 2.
#include <SDL.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <vector>

#include "assets/lbm.h"
#include "assets/pcx.h"
#include "assets/smk_video.h"
#include "assets/wav.h"
#include "gamedata/campaign.h"
#include "gamedata/map.h"
#include "gamedata/roster.h"
#include "gamedata/scenario.h"
#include "platform/audio_output.h"
#include "platform/framebuffer.h"
#include "platform/sdl_raii.h"

namespace fs = std::filesystem;
using namespace cwg2;

namespace {

std::string lowerExt(const fs::path& p) {
    std::string e = p.extension().string();
    std::transform(e.begin(), e.end(), e.begin(),
                   [](unsigned char c) { return char(std::tolower(c)); });
    return e;
}

std::vector<uint32_t> expandRgba(const uint8_t* pixels, size_t count,
                                 const std::array<Color, 256>& palette) {
    std::vector<uint32_t> out(count);
    for (size_t i = 0; i < count; ++i) {
        out[i] = packRgba(palette[pixels[i]]);
    }
    return out;
}

IndexedImage loadAnyImage(const fs::path& p) {
    const std::string ext = lowerExt(p);
    if (ext == ".ovw" || ext == ".pcx") return loadPcx(p);
    return loadLbm(p);  // .lbm, .mrt (IFF PBM)
}

int displayScale(int srcW, int srcH) {
    SDL_DisplayMode dm{};
    SDL_GetCurrentDisplayMode(0, &dm);
    int scale = integerScaleFactor(srcW, srcH, dm.w, dm.h);
    if (scale > 1 && srcH * scale > dm.h * 9 / 10) --scale;  // menu bar/dock headroom
    return scale;
}

double wavSeconds(const WavSound& s) {
    return double(s.samples.size()) / (double(s.sampleRate) * s.channels * (s.bitsPerSample / 8));
}

int runView(const fs::path& file) {
    // Gather sibling images so left/right browses the directory.
    const fs::path dir = file.parent_path().empty() ? fs::path(".") : file.parent_path();
    std::vector<fs::path> files;
    for (const auto& entry : fs::directory_iterator(dir)) {
        if (!entry.is_regular_file()) continue;
        const std::string e = lowerExt(entry.path());
        if (e == ".lbm" || e == ".mrt" || e == ".ovw" || e == ".pcx")
            files.push_back(entry.path());
    }
    std::sort(files.begin(), files.end());
    if (files.empty()) {
        std::fprintf(stderr, "no image files in %s\n", dir.string().c_str());
        return 1;
    }
    size_t index = files.size();
    for (size_t i = 0; i < files.size(); ++i) {
        std::error_code ec;
        if (fs::equivalent(files[i], file, ec)) { index = i; break; }
    }
    if (index == files.size()) {
        std::fprintf(stderr, "%s not found in %s\n", file.string().c_str(), dir.string().c_str());
        return 1;
    }

    sdl::Init init(SDL_INIT_VIDEO);
    IndexedImage img = loadAnyImage(files[index]);
    int scale = displayScale(img.width, img.height);
    sdl::WindowPtr window = sdl::createWindow(files[index].filename().string().c_str(),
                                              img.width * scale, img.height * scale);
    sdl::RendererPtr renderer = sdl::createRenderer(window.get());
    sdl::TexturePtr texture =
        sdl::createStreamingTexture(renderer.get(), img.width, img.height);

    std::vector<uint32_t> rgba = expandRgba(img.pixels.data(), img.pixels.size(), img.palette);
    auto show = [&] {
        SDL_UpdateTexture(texture.get(), nullptr, rgba.data(), img.width * 4);
        SDL_RenderClear(renderer.get());
        SDL_RenderCopy(renderer.get(), texture.get(), nullptr, nullptr);
        SDL_RenderPresent(renderer.get());
    };
    show();

    bool running = true;
    while (running) {
        SDL_Event e;
        while (SDL_WaitEventTimeout(&e, 100)) {
            if (e.type == SDL_QUIT) {
                running = false;
            } else if (e.type == SDL_KEYDOWN) {
                const SDL_Keycode k = e.key.keysym.sym;
                if (k == SDLK_ESCAPE) {
                    running = false;
                } else if (k == SDLK_LEFT || k == SDLK_RIGHT) {
                    index = (k == SDLK_RIGHT) ? (index + 1) % files.size()
                                              : (index + files.size() - 1) % files.size();
                    img = loadAnyImage(files[index]);
                    scale = displayScale(img.width, img.height);
                    SDL_SetWindowSize(window.get(), img.width * scale, img.height * scale);
                    SDL_SetWindowTitle(window.get(), files[index].filename().string().c_str());
                    texture =
                        sdl::createStreamingTexture(renderer.get(), img.width, img.height);
                    rgba = expandRgba(img.pixels.data(), img.pixels.size(), img.palette);
                    show();
                }
            }
        }
        if (running) show();  // periodic repaint keeps the window fresh after expose/moves
    }
    return 0;
}

int runPlay(const fs::path& file) {
    const WavSound snd = loadWav(file);
    std::printf("%s: PCM %d Hz, %d ch, %d-bit, %.1fs\n", file.filename().string().c_str(),
                snd.sampleRate, snd.channels, snd.bitsPerSample, wavSeconds(snd));
    sdl::Init init(SDL_INIT_AUDIO);
    sdl::AudioOutput out(snd.sampleRate, snd.channels, snd.bitsPerSample);
    out.queue(snd.samples.data(), snd.samples.size());
    out.pause(false);
    while (out.queuedBytes() > 0) SDL_Delay(50);
    SDL_Delay(100);  // let the final device buffer drain audibly
    return 0;
}

// Wall-clock tick (ms) by which `framesShown` frames should be on screen. With
// an audio track, video is slaved to the audio device's actual drain — playedMs
// derives from (bytes queued so far − bytes still queued), so the two never
// drift apart no matter how the OS schedules us; without audio (bytesPerSec ==
// 0) it paces off `startTick` at the file's frame rate. Pure arithmetic, no SDL
// or global state, so Task 16 can lift it into shell/smk_player.cpp unchanged.
uint64_t videoFrameDeadline(long framesShown, double msPerFrame, uint64_t startTick,
                            uint64_t nowTick, long playedBytes, int bytesPerSec) {
    if (bytesPerSec <= 0)
        return startTick + uint64_t(double(framesShown) * msPerFrame);
    const double playedMs = double(playedBytes) * 1000.0 / double(bytesPerSec);
    const double wantMs = double(framesShown) * msPerFrame;
    if (playedMs >= wantMs) return nowTick;  // audio already past this frame — show now
    return nowTick + uint64_t(wantMs - playedMs);
}

int runVideo(const fs::path& file) {
    SmkVideo video(file);
    sdl::Init init(SDL_INIT_VIDEO | SDL_INIT_AUDIO);
    const int scale = displayScale(video.width(), video.height());
    sdl::WindowPtr window = sdl::createWindow(file.filename().string().c_str(),
                                              video.width() * scale, video.height() * scale);
    sdl::RendererPtr renderer = sdl::createRenderer(window.get());
    sdl::TexturePtr texture =
        sdl::createStreamingTexture(renderer.get(), video.width(), video.height());

    std::unique_ptr<sdl::AudioOutput> audio;
    int audioBytesPerSec = 0;  // 0 => no audio track; pace off the wall clock
    if (const auto t = video.audioTrack()) {
        audio = std::make_unique<sdl::AudioOutput>(t->sampleRate, t->channels, t->bitsPerSample);
        audioBytesPerSec = t->sampleRate * t->channels * (t->bitsPerSample / 8);
    }

    const double msPerFrame = 1000.0 / video.fps();
    const Uint64 start = SDL_GetTicks64();
    long audioQueued = 0;  // total bytes handed to the device, for the drain clock
    long frame = 0;
    bool running = true;
    while (running && video.nextFrame()) {
        if (audio) {
            const auto pcm = video.takeAudio();
            if (!pcm.empty()) {
                audio->queue(pcm.data(), pcm.size());
                audioQueued += long(pcm.size());
            }
            if (frame == 0) audio->pause(false);
        }
        const auto pal = video.palette();
        const auto rgba =
            expandRgba(video.pixels(), size_t(video.width()) * video.height(), pal);
        SDL_UpdateTexture(texture.get(), nullptr, rgba.data(), video.width() * 4);
        SDL_RenderClear(renderer.get());
        SDL_RenderCopy(renderer.get(), texture.get(), nullptr, nullptr);
        SDL_RenderPresent(renderer.get());
        ++frame;
        const long playedBytes = audio ? audioQueued - long(audio->queuedBytes()) : 0;
        const Uint64 target = videoFrameDeadline(frame, msPerFrame, start, SDL_GetTicks64(),
                                                 playedBytes, audioBytesPerSec);
        while (running) {  // pace to the frame deadline, staying responsive
            SDL_Event e;
            while (SDL_PollEvent(&e))
                if (e.type == SDL_QUIT ||
                    (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE))
                    running = false;
            const Uint64 now = SDL_GetTicks64();
            if (now >= target) break;
            SDL_Delay(Uint32(std::min<Uint64>(target - now, 5)));
        }
    }
    while (running && audio && audio->queuedBytes() > 0) SDL_Delay(20);
    return 0;
}

int runInfo(const fs::path& file) {
    const std::string ext = lowerExt(file);
    if (ext == ".lbm") {
        const LbmImage img = loadLbm(file);
        std::printf("%s: PBM %dx%d, 8-bit indexed, 256-entry palette\n",
                    file.filename().string().c_str(), img.width, img.height);
    } else if (ext == ".wav") {
        const WavSound snd = loadWav(file);
        std::printf("%s: PCM %d Hz, %d ch, %d-bit, %zu bytes (%.1fs)\n",
                    file.filename().string().c_str(), snd.sampleRate, snd.channels,
                    snd.bitsPerSample, snd.samples.size(), wavSeconds(snd));
    } else if (ext == ".smk") {
        SmkVideo v(file);
        std::printf("%s: SMK %dx%d, %ld frames, %.2f fps", file.filename().string().c_str(),
                    v.width(), v.height(), v.frameCount(), v.fps());
        if (const auto t = v.audioTrack())
            std::printf(", audio %d Hz %d ch %d-bit\n", t->sampleRate, t->channels,
                        t->bitsPerSample);
        else
            std::printf(", no audio\n");
    } else if (ext == ".ovw" || ext == ".pcx") {
        const IndexedImage img = loadPcx(file);
        std::printf("%s: PCX %dx%d, 8-bit indexed\n", file.filename().string().c_str(),
                    img.width, img.height);
    } else if (ext == ".mrt") {
        const IndexedImage img = loadLbm(file);
        std::printf("%s: IFF PBM %dx%d (campaign art)\n", file.filename().string().c_str(),
                    img.width, img.height);
    } else if (ext == ".nsc") {
        const ScenarioManifest m = loadScenarioManifest(file);
        const fs::path dir = file.parent_path();
        const ScenarioInfo s = loadScenarioInfo(dir / m.scenario);
        const MapInfo mi = loadMapInfo(dir / m.mapdesc);
        const auto units = loadUnits(dir / m.unitdata);
        const auto leaders = loadLeaders(dir / m.leader);
        std::printf("%s: \"%s\" — map %dx%d, %zu units, %zu leaders, first player %s\n",
                    file.filename().string().c_str(), s.fullName.c_str(), mi.xsize, mi.ysize,
                    units.size(), leaders.size(), s.firstPlayer == 0 ? "confederate" : "union");
    } else if (ext == ".cmp") {
        const CampaignInfo c = loadCampaignInfo(file);
        std::printf("%s: \"%s\" — %s vs %s, database %s\n", file.filename().string().c_str(),
                    c.fullName.c_str(), c.rebLeaderName.c_str(), c.unionLeaderName.c_str(),
                    c.database.c_str());
    } else {
        std::fprintf(stderr, "info: unsupported extension '%s'\n", ext.c_str());
        return 1;
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        std::fprintf(stderr,
                     "usage: cwg2tool <command> <file>\n"
                     "  view  <file.LBM|.OVW|.PCX|.MRT>  show picture; left/right browses directory\n"
                     "  play  <file.WAV>  play sound to completion\n"
                     "  video <file.SMK>  play video with audio\n"
                     "  info  <file>      print parsed format facts (.LBM/.WAV/.SMK/.OVW/.PCX/.MRT/.NSC/.CMP)\n");
        return 2;
    }
    const std::string cmd = argv[1];
    const fs::path file = argv[2];
    try {
        if (cmd == "view") return runView(file);
        if (cmd == "play") return runPlay(file);
        if (cmd == "video") return runVideo(file);
        if (cmd == "info") return runInfo(file);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
    std::fprintf(stderr, "unknown command '%s'\n", cmd.c_str());
    return 2;
}
