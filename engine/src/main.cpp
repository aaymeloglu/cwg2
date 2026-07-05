#include <SDL.h>

#include <cstdio>
#include <vector>

#include "platform/framebuffer.h"
#include "platform/sdl_raii.h"

using cwg2::Color;
using cwg2::IndexedFramebuffer;

namespace {

// 16x16 grid of 40x30-pixel cells, one per palette index, with an RGB ramp
// palette. Exists only to prove the indexed->RGBA->texture path end to end.
void fillTestPattern(IndexedFramebuffer& fb) {
    for (int i = 0; i < 256; ++i) {
        auto r = static_cast<uint8_t>((i % 16) * 17);
        auto g = static_cast<uint8_t>((i / 16) * 17);
        auto b = static_cast<uint8_t>(255 - (i % 16) * 17);
        fb.setPalette(i, Color{r, g, b});
    }
    for (int y = 0; y < IndexedFramebuffer::kHeight; ++y) {
        for (int x = 0; x < IndexedFramebuffer::kWidth; ++x) {
            fb.putPixel(x, y, static_cast<uint8_t>((y / 30) * 16 + (x / 40)));
        }
    }
}

}  // namespace

int main(int, char**) {
    try {
        cwg2::sdl::Init init(SDL_INIT_VIDEO);

        SDL_DisplayMode dm{};
        SDL_GetCurrentDisplayMode(0, &dm);
        int scale = cwg2::integerScaleFactor(dm.w, dm.h);
        // Leave headroom for the menu bar and dock.
        if (scale > 1 && IndexedFramebuffer::kHeight * scale > dm.h * 9 / 10) --scale;

        auto window = cwg2::sdl::createWindow("Civil War General 2",
                                              IndexedFramebuffer::kWidth * scale,
                                              IndexedFramebuffer::kHeight * scale);
        auto renderer = cwg2::sdl::createRenderer(window.get());
        auto texture = cwg2::sdl::createStreamingTexture(renderer.get(),
                                                         IndexedFramebuffer::kWidth,
                                                         IndexedFramebuffer::kHeight);

        IndexedFramebuffer fb;
        fillTestPattern(fb);
        std::vector<uint32_t> rgba;

        bool running = true;
        while (running) {
            SDL_Event e;
            while (SDL_PollEvent(&e)) {
                if (e.type == SDL_QUIT ||
                    (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE)) {
                    running = false;
                }
            }
            fb.toRGBA(rgba);
            SDL_UpdateTexture(texture.get(), nullptr, rgba.data(),
                              IndexedFramebuffer::kWidth * 4);
            SDL_RenderClear(renderer.get());
            SDL_RenderCopy(renderer.get(), texture.get(), nullptr, nullptr);
            SDL_RenderPresent(renderer.get());
        }
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "fatal: %s\n", e.what());
        return 1;
    }
}
