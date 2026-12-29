#include "renderer.hpp"

#include <SDL_image.h>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace amaori {
namespace {
SDL_Color rgb(std::uint32_t value) {
    return {Uint8(value >> 16), Uint8(value >> 8), Uint8(value), 255};
}

Texture load_wallpaper(SDL_Renderer* canvas,
                       const std::string& path,
                       const Theme& theme) {
    using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_FreeSurface)>;
    Texture result(nullptr, SDL_DestroyTexture);
    if (path.empty())
        return result;
    Surface image(IMG_Load(path.c_str()), SDL_FreeSurface);
    if (!image)
        return result;
    if (image->format->format != SDL_PIXELFORMAT_RGBA32)
        image.reset(
            SDL_ConvertSurfaceFormat(image.get(), SDL_PIXELFORMAT_RGBA32, 0));
    Surface native(SDL_CreateRGBSurfaceWithFormat(
                       0, width, height, 32, SDL_PIXELFORMAT_RGBA32),
                   SDL_FreeSurface);
    if (!image || !native)
        return result;
    auto [x, y, w, h] = cover(image->w, image->h, theme);
    SDL_Rect crop{x, y, w, h};
    if (SDL_SoftStretchLinear(image.get(), &crop, native.get(), nullptr) == 0)
        result.reset(SDL_CreateTextureFromSurface(canvas, native.get()));
    return result;
}
} // namespace

Renderer::Renderer(SDL_Renderer* renderer) : canvas(renderer) {
    load_desktop();
    SDL_SetRenderDrawBlendMode(canvas, SDL_BLENDMODE_BLEND);
}

void Renderer::box(int x, int y, int w, int h, int color, Uint8 alpha) {
    auto c = rgb(theme.palette[color]);
    SDL_SetRenderDrawColor(canvas, c.r, c.g, c.b, alpha);
    SDL_Rect rect{x, y, w, h};
    SDL_RenderFillRect(canvas, &rect);
}

void Renderer::label(
    const std::string& text, int x, int y, int color, int limit) {
    std::unique_ptr<SDL_Surface, decltype(&SDL_FreeSurface)> surface(
        TTF_RenderUTF8_Blended(
            font.get(), text.c_str(), rgb(theme.palette[color])),
        SDL_FreeSurface);
    if (!surface)
        return;
    Texture texture(SDL_CreateTextureFromSurface(canvas, surface.get()),
                    SDL_DestroyTexture);
    SDL_Rect source{0, 0, std::min(limit, surface->w), surface->h};
    SDL_Rect dest{x, y, source.w, source.h};
    SDL_RenderCopy(canvas, texture.get(), &source, &dest);
}

void Renderer::background() {
    box(0, 0, width, height, 3);
    if (wallpaper &&
        SDL_RenderCopy(canvas, wallpaper.get(), nullptr, nullptr) == 0)
        return;
    // A dusk landscape drawn in two-pixel steps.
    for (int y = -50; y <= 50; y += 2) {
        int radius = int(std::sqrt(2500 - y * y));
        box(442 - radius, 168 + y, radius * 2, 2, 4);
    }
    for (int i = 0; i < 16; ++i)
        box((i * 179) % 620,
            66 + (i * 37) % 137,
            24 + (i * 23) % 92,
            2 + i % 3,
            4,
            86);
    for (int x = 0; x < width; x += 2) {
        int ridge = 208 + int(24 * std::sin(x * .019) +
                              10 * std::sin(x * .046) + 4 * std::sin(x * .15));
        box(x, ridge, 2, 310 - ridge, 2);
        int shore =
            254 + int(23 * std::sin(x * .015 + 1) + 7 * std::sin(x * .05));
        box(x, shore, 2, 310 - shore, 1);
        if (x % 6 == 0) {
            int size = 10 + ((x * x + 13 * x) % 17);
            for (int j = 0; j < size; j += 2)
                box(x - j / 4, shore - size + j, j / 2 + 2, 2, 1);
        }
    }
    box(0, 310, width, 170, 2);
    for (int i = 0; i < 92; ++i) {
        int y = 312 + (i * 31) % 164;
        box((i * 83) % width, y, 12 + (i * 41) % 64, 2, 3, 120);
        box(394 + (i * 37) % 72, y, 8 + (i * 17) % 48, 2, 3);
    }
    for (int x = 0; x < width; x += 2) {
        int bank =
            398 + int(38 * std::sin(x * .008 - 1) + 3 * std::sin(x * .1));
        box(x, bank, 2, height - bank, 0);
    }
    for (int x : {562, 608, 212}) {
        int size = x == 562 ? 202 : 124;
        box(x - 3, 416 - size, 6, size, 0);
        for (int layer = 0; layer < 6; ++layer) {
            int length = 38 + layer * 10;
            for (int j = 0; j < length; j += 2) {
                int r = j / 2 + (j * 7) % 6;
                box(x - r, 392 - size + layer * size / 8 + j, 2 * r, 2, 0);
            }
        }
    }
}

bool Renderer::preview_wallpaper(const std::string& path) {
    auto image = load_wallpaper(canvas, path, theme);
    if (!image)
        return false;
    wallpaper = std::move(image);
    previewing = true;
    return true;
}

void Renderer::draw(const Desktop& desktop) {
    bool reload_wp = false;
    if (current != desktop.theme) {
        current = desktop.theme;
        auto result = load_theme(themes[current]);
        if (!result)
            SDL_Log("%s: %s", themes[current], result.error().c_str());
        theme = result.value_or(Theme{});
        reload_wp = true;
    }
    if (!previewing &&
        (reload_wp || !wallpaper_loaded || loaded_wallpaper != desktop.wallpaper)) {
        const auto& path =
            desktop.wallpaper.empty() ? theme.wallpaper : desktop.wallpaper;
        wallpaper = load_wallpaper(canvas, path, theme);
        loaded_wallpaper = desktop.wallpaper;
        wallpaper_loaded = true;
    }
    const bool flipping = desktop.flip_screen;
    if (flipping && !frame) {
        frame.reset(SDL_CreateTexture(canvas,
                                      SDL_PIXELFORMAT_RGBA8888,
                                      SDL_TEXTUREACCESS_TARGET,
                                      width,
                                      height));
        if (frame)
            SDL_SetTextureBlendMode(frame.get(), SDL_BLENDMODE_NONE);
    }
    const bool use_target = flipping && frame;
    if (use_target)
        SDL_SetRenderTarget(canvas, frame.get());

    auto finish = [&] {
        if (use_target) {
            SDL_SetRenderTarget(canvas, nullptr);
            SDL_RenderCopyEx(canvas,
                             frame.get(),
                             nullptr,
                             nullptr,
                             180.0,
                             nullptr,
                             SDL_FLIP_NONE);
        }
    };

    if (desktop.library) {
        draw_library(desktop);
        if (desktop.power_menu)
            draw_power_menu(desktop);
        if (desktop.osd_visible)
            draw_osd(desktop);
        if (desktop.mouse_visible)
            draw_cursor(desktop);
        finish();
        return;
    }
    if (collection != -1) {
        collection = -1;
        offset = destination = 0;
        covers.clear();
        large.reset();
        large_path.clear();
    }
    background();
    if (!desktop.hidden) {
        draw_status();
        draw_toolbar(desktop);
    }
    if (desktop.browser)
        draw_browser(desktop);
    if (desktop.settings_menu)
        draw_settings(desktop);
    if (desktop.wifi_open)
        draw_wifi(desktop);
    if (desktop.bt_open)
        draw_bt(desktop);
    if (desktop.stream_open)
        draw_stream(desktop);
    if (desktop.osk_open)
        draw_osk(desktop);
    if (desktop.monitor_open)
        draw_monitor(desktop);
    if (desktop.power_menu)
        draw_power_menu(desktop);
    if (desktop.osd_visible)
        draw_osd(desktop);
    if (desktop.mouse_visible)
        draw_cursor(desktop);
    finish();
}
} // namespace amaori
