#include <SDL.h>

#include <vector>

#include "platform/framebuffer.h"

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
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }

    SDL_DisplayMode dm{};
    SDL_GetCurrentDisplayMode(0, &dm);
    int scale = cwg2::integerScaleFactor(dm.w, dm.h);
    // Leave headroom for the menu bar and dock.
    if (scale > 1 && IndexedFramebuffer::kHeight * scale > dm.h * 9 / 10) {
        --scale;
    }

    SDL_Window* window = SDL_CreateWindow(
        "Civil War General 2", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        IndexedFramebuffer::kWidth * scale, IndexedFramebuffer::kHeight * scale,
        SDL_WINDOW_ALLOW_HIGHDPI);
    SDL_Renderer* renderer =
        SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    SDL_Texture* texture = SDL_CreateTexture(
        renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING,
        IndexedFramebuffer::kWidth, IndexedFramebuffer::kHeight);
    if (!window || !renderer || !texture) {
        SDL_Log("SDL setup failed: %s", SDL_GetError());
        return 1;
    }
    // Nearest-neighbor: keep game pixels crisp when the texture is scaled.
    SDL_SetTextureScaleMode(texture, SDL_ScaleModeNearest);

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
        SDL_UpdateTexture(texture, nullptr, rgba.data(),
                          IndexedFramebuffer::kWidth * 4);
        SDL_RenderClear(renderer);
        SDL_RenderCopy(renderer, texture, nullptr, nullptr);
        SDL_RenderPresent(renderer);
    }

    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
