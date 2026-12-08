#pragma once

#include <SDL.h>

#include <memory>
#include <stdexcept>
#include <string>

namespace cwg2::sdl {

// Throwing RAII wrappers for the SDL objects the engine uses. Each create
// helper reports its own SDL_GetError so a failure names the actual culprit.

struct Init {
    explicit Init(Uint32 flags) : flags_(flags) {
        if (SDL_InitSubSystem(flags) != 0)
            throw std::runtime_error(std::string("SDL_InitSubSystem failed: ") + SDL_GetError());
    }
    ~Init() { SDL_QuitSubSystem(flags_); }
    Init(const Init&) = delete;
    Init& operator=(const Init&) = delete;

private:
    Uint32 flags_;
};

struct WindowDeleter {
    void operator()(SDL_Window* p) const { SDL_DestroyWindow(p); }
};
struct RendererDeleter {
    void operator()(SDL_Renderer* p) const { SDL_DestroyRenderer(p); }
};
struct TextureDeleter {
    void operator()(SDL_Texture* p) const { SDL_DestroyTexture(p); }
};

using WindowPtr = std::unique_ptr<SDL_Window, WindowDeleter>;
using RendererPtr = std::unique_ptr<SDL_Renderer, RendererDeleter>;
using TexturePtr = std::unique_ptr<SDL_Texture, TextureDeleter>;

inline WindowPtr createWindow(const char* title, int w, int h) {
    SDL_Window* p = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, w, h,
                                     SDL_WINDOW_ALLOW_HIGHDPI);
    if (!p) throw std::runtime_error(std::string("SDL_CreateWindow failed: ") + SDL_GetError());
    return WindowPtr(p);
}

inline RendererPtr createRenderer(SDL_Window* w) {
    SDL_Renderer* p =
        SDL_CreateRenderer(w, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!p) throw std::runtime_error(std::string("SDL_CreateRenderer failed: ") + SDL_GetError());
    return RendererPtr(p);
}

// Streaming texture: RGBA32 with nearest-neighbor scaling (crisp game pixels) unless the caller asks
// for another format or scale mode (the HD videos: BGRA32, linear).
inline TexturePtr createStreamingTexture(SDL_Renderer* r, int w, int h,
                                         Uint32 format = SDL_PIXELFORMAT_RGBA32,
                                         SDL_ScaleMode scale = SDL_ScaleModeNearest) {
    SDL_Texture* p = SDL_CreateTexture(r, format, SDL_TEXTUREACCESS_STREAMING, w, h);
    if (!p) throw std::runtime_error(std::string("SDL_CreateTexture failed: ") + SDL_GetError());
    SDL_SetTextureScaleMode(p, scale);
    return TexturePtr(p);
}

}  // namespace cwg2::sdl
