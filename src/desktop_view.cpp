#include "renderer.hpp"

#include <SDL_image.h>
#include <ctime>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string_view>

namespace amaori {
namespace {
constexpr SDL_Color white{255, 255, 255, 255};
constexpr int icon_size = 24;
} // namespace

Font Renderer::open_font(int size, bool semibold) {
    for (auto path : {"local/font.ttf",
                      semibold ? "C:/Windows/Fonts/seguisb.ttf"
                               : "C:/Windows/Fonts/segoeui.ttf",
                      "C:/Windows/Fonts/segoeui.ttf",
                      "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"}) {
        Font face(TTF_OpenFont(path, size), TTF_CloseFont);
        if (face)
            return face;
    }
    throw std::runtime_error("Place a TrueType font at local/font.ttf");
}

Renderer::Sprite Renderer::sprite(SDL_Surface* raw) {
    std::unique_ptr<SDL_Surface, decltype(&SDL_FreeSurface)> surface(
        raw, SDL_FreeSurface);
    if (!surface)
        throw std::runtime_error(SDL_GetError());
    Texture texture(SDL_CreateTextureFromSurface(canvas, surface.get()),
                    SDL_DestroyTexture);
    if (!texture)
        throw std::runtime_error(SDL_GetError());
    return {std::move(texture), surface->w, surface->h};
}

Renderer::Sprite Renderer::load_icon(const std::string& name) {
    return load_svg(
        "assets/icons/lucide/" + name + ".svg", icon_size, icon_size);
}

Renderer::Sprite Renderer::load_svg(const std::string& path, int w, int h) {
    std::ifstream file(path);
    if (!file) {
        std::unique_ptr<char, decltype(&SDL_free)> base(SDL_GetBasePath(),
                                                        SDL_free);
        if (base)
            file.open(std::filesystem::path(std::u8string_view(
                          reinterpret_cast<const char8_t*>(base.get()))) /
                      path);
    }
    if (!file)
        throw std::runtime_error("Missing asset: " + path);
    std::string svg(std::istreambuf_iterator<char>{file}, {});
    // Rasterize a white mask once so each theme can tint the same texture.
    constexpr std::string_view token = "currentColor";
    for (auto pos = svg.find(token); pos != std::string::npos;
         pos = svg.find(token))
        svg.replace(pos, token.size(), "#ffffff");
    std::unique_ptr<SDL_RWops, decltype(&SDL_RWclose)> stream(
        SDL_RWFromConstMem(svg.data(), static_cast<int>(svg.size())),
        SDL_RWclose);
    if (!stream)
        throw std::runtime_error(SDL_GetError());
    return sprite(IMG_LoadSizedSVG_RW(stream.get(), w, h));
}

void Renderer::load_desktop() {
    constexpr std::array names{"book-open",
                               "gamepad-2",
                               "layout-grid",
                               "folder",
                               "terminal",
                               "settings"};
    static_assert(names.size() == shortcuts.size());
    font = open_font(15, true);
    caption = open_font(16, true);
    body = open_font(17, false);
    heading = open_font(20, true);
    display = open_font(26, true);
    auto semibold = open_font(18, true);
    for (size_t i = 0; i < items.size(); ++i) {
        items[i].icon = load_icon(names[i]);
        items[i].title =
            sprite(TTF_RenderUTF8_Blended(semibold.get(), shortcuts[i], white));
        items[i].title_pt = sprite(
            TTF_RenderUTF8_Blended(semibold.get(), shortcuts_pt[i], white));
    }
    batteries = {load_icon("battery-low"),
                 load_icon("battery-medium"),
                 load_icon("battery-full")};
}

void Renderer::paint(const Sprite& image, int x, int y, std::uint32_t color) {
    SDL_SetTextureColorMod(image.texture.get(),
                           Uint8(color >> 16),
                           Uint8(color >> 8),
                           Uint8(color));
    SDL_Rect rect{x, y, image.w, image.h};
    SDL_RenderCopy(canvas, image.texture.get(), nullptr, &rect);
}

void Renderer::draw_status() {
    box(0, 0, width, 26, 1, theme.bar_alpha);
    label("Amaori", 16, 3, 4);
    label(theme.name, 87, 3, 3, 190);
    int battery = -1;
    auto state = SDL_GetPowerInfo(nullptr, &battery);
    bool visible = state != SDL_POWERSTATE_NO_BATTERY &&
                   state != SDL_POWERSTATE_UNKNOWN && battery >= 0;
    auto now = std::time(nullptr);
    char time[6]{};
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    std::strftime(time, sizeof(time), "%H:%M", &local);
    label(time, visible ? 498 : 584, 3, 4);
    if (visible)
        label(std::to_string(battery) + "%", 552, 3, 4);
    if (visible)
        paint(batteries[battery < 30   ? 0
                        : battery < 70 ? 1
                                       : 2],
              600,
              1,
              theme.palette[4]);
}

void Renderer::draw_toolbar(const Desktop& desktop) {
    box(0, 428, width, 52, 0, theme.bar_alpha);
    for (int i = 0; i < static_cast<int>(items.size()); ++i) {
        int x = 20 + i * 54;
        bool active = i == desktop.shortcut;
        paint(
            items[i].icon, x, 442, active ? theme.selection : theme.foreground);
        if (active)
            box(x, 472, icon_size, 2, 4);
    }
    auto& item = items[desktop.shortcut];
    paint(desktop.portuguese ? item.title_pt : item.title,
          356,
          442,
          theme.foreground);
    if (desktop.shortcut < 2)
        label(desktop.portuguese ? "A   Abrir" : "A   Open", 554, 444, 4);
    else if (desktop.shortcut == 5)
        label(desktop.portuguese ? "A   Tema" : "A   Theme", 544, 444, 4);
}
} // namespace amaori
