#include "input.hpp"
#include "renderer.hpp"

#include <SDL_image.h>

namespace {
bool preview(int scale) {
    using namespace amaori;
    std::unique_ptr<SDL_Surface, decltype(&SDL_FreeSurface)> surface(
        SDL_CreateRGBSurfaceWithFormat(
            0, width * scale, height * scale, 32, SDL_PIXELFORMAT_RGBA32),
        SDL_FreeSurface);
    if (!surface)
        return false;
    std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> canvas(
        SDL_CreateSoftwareRenderer(surface.get()), SDL_DestroyRenderer);
    if (!canvas || SDL_RenderSetLogicalSize(canvas.get(), width, height) != 0)
        return false;
    Renderer renderer(canvas.get());
    Desktop desktop;
    SDL_Event event{};
    event.type = SDL_KEYDOWN;
    for (auto key : {SDLK_UNKNOWN,
                     SDLK_q,
                     SDLK_e,
                     SDLK_e,
                     SDLK_RIGHT,
                     SDLK_RETURN,
                     SDLK_ESCAPE,
                     SDLK_q,
                     SDLK_y}) {
        event.key.keysym.sym = key;
        desktop.handle(translate(event));
        renderer.draw(desktop);
        SDL_RenderPresent(canvas.get());
        auto file = std::to_string(scale) + "x-" +
                    std::to_string(desktop.theme) + "-" + std::to_string(key) +
                    ".png";

        if (IMG_SavePNG(surface.get(), file.c_str()) != 0)
            return false;
    }
    event.key.keysym.sym = SDLK_x;
    if (translate(event) != Action::X ||
        !renderer.preview_wallpaper(std::to_string(scale) + "x-0-121.png") ||
        renderer.preview_wallpaper("missing.png"))
        return false;
    desktop.handle(Action::Y);
    // Compare theme colors without changing the selected wallpaper.
    for (size_t i = 0; i < themes.size(); ++i) {
        renderer.draw(desktop);
        SDL_RenderPresent(canvas.get());
        auto path = std::to_string(scale) + "x-wallpaper-" +
                    std::to_string(desktop.theme) + ".png";
        if (IMG_SavePNG(surface.get(), path.c_str()) != 0)
            return false;
        desktop.handle(Action::Next);
    }
    desktop.handle(Action::Next);
    if (desktop.hidden || desktop.shortcut != 1 || desktop.library ||
        desktop.theme != 1)
        return false;

    // A 1920 x 1080 image should lose exactly 240 pixels on each side.
    std::unique_ptr<SDL_Surface, decltype(&SDL_FreeSurface)> wide(
        SDL_CreateRGBSurfaceWithFormat(
            0, 1920, 1080, 32, SDL_PIXELFORMAT_RGBA32),
        SDL_FreeSurface);
    if (!wide)
        return false;
    SDL_Rect center{240, 0, 1440, 1080};
    SDL_FillRect(wide.get(), nullptr, 0xff0000ff);
    SDL_FillRect(wide.get(), &center, 0xffffffff);
    if (IMG_SavePNG(wide.get(), "wide.png") ||
        !renderer.preview_wallpaper("wide.png"))
        return false;
    // All icons stay aligned. Only the active icon has an underline.
    auto pixel = [&](int x, int y) {
        auto row =
            static_cast<Uint8*>(surface->pixels) + y * scale * surface->pitch;
        return reinterpret_cast<Uint32*>(row)[x * scale];
    };
    auto white_at = [&](int x, int y) {
        return pixel(x, y) == 0xffffffff;
    };
    for (int step = 0; step < int(shortcuts.size()); ++step) {
        renderer.draw(desktop);
        SDL_RenderPresent(canvas.get());
        for (int i = 0; i < int(shortcuts.size()); ++i) {
            int x = 20 + 54 * i;
            auto background = pixel(4, 450);
            bool icon = false;
            for (int row = 442; row < 466; ++row)
                for (int col = x; col < x + 24; ++col)
                    icon |= pixel(col, row) != background;
            bool underlined = pixel(x + 12, 472) != background;
            if (!icon || underlined != (desktop.shortcut == i) ||
                !white_at(1, 240) || !white_at(x, 427) || white_at(300, 10) ||
                white_at(300, 428))
                return false;
        }
        event.type = SDL_CONTROLLERBUTTONDOWN;
        event.cbutton.button = SDL_CONTROLLER_BUTTON_DPAD_RIGHT;
        desktop.handle(translate(event));
        if (desktop.shortcut != (step + 2) % int(shortcuts.size()))
            return false;
    }
    desktop.handle(Action::Y);
    renderer.draw(desktop);
    SDL_RenderPresent(canvas.get());
    auto pixels = static_cast<Uint32*>(surface->pixels);
    for (int i = 0; i < surface->w * surface->h; ++i)
        if (pixels[i] != 0xffffffff)
            return false;
    if (scale == 1) {
        for (int y = 0; y < height; y += 8) {
            for (int x = 0; x < width; x += 8) {
                SDL_Rect tile{x, y, 8, 8};
                SDL_FillRect(surface.get(),
                             &tile,
                             (x + y) % 16 && y < 320 ? 0xffffffff : 0xff000000);
            }
        }
        if (IMG_SavePNG(surface.get(), "checker.png") ||
            !renderer.preview_wallpaper("checker.png"))
            return false;
        desktop.handle(Action::Y);
        renderer.draw(desktop);
        SDL_RenderPresent(canvas.get());
        if (IMG_SavePNG(surface.get(), "contrast.png"))
            return false;
    }
    return true;
}
} // namespace
int main() {
    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO) != 0 || TTF_Init() != 0)
        return 1;
    bool ok = preview(1) && preview(2);
    if (!ok)
        SDL_Log("%s", SDL_GetError());
    TTF_Quit();
    SDL_Quit();
    return ok ? 0 : 1;
}
