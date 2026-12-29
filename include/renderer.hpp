#ifndef AMAORI_RENDERER_HPP
#define AMAORI_RENDERER_HPP
#include "desktop.hpp"
#include "theme.hpp"

#include <SDL.h>
#include <SDL_ttf.h>
#include <map>
#include <memory>
namespace amaori {
using Texture = std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)>;
using Font = std::unique_ptr<TTF_Font, decltype(&TTF_CloseFont)>;

class Renderer {
public:
    explicit Renderer(SDL_Renderer* renderer);
    void draw(const Desktop& desktop);
    bool scrolling() const {
        return offset != destination;
    }
    void click(Desktop& desktop, int x, int y);
    bool preview_wallpaper(const std::string& path);

private:
    struct Sprite {
        Texture texture{nullptr, SDL_DestroyTexture};
        int w = 0;
        int h = 0;
    };
    struct Shortcut {
        Sprite icon;
        Sprite title;
        Sprite title_pt;
    };
    std::array<Shortcut, shortcuts.size()> items;
    std::array<Sprite, 4> batteries;
    std::map<std::string, Sprite> ui_icons;
    SDL_Renderer* canvas;
    Font open_font(int size, bool semibold);
    Font font{nullptr, TTF_CloseFont}, caption{nullptr, TTF_CloseFont},
        body{nullptr, TTF_CloseFont}, heading{nullptr, TTF_CloseFont},
        display{nullptr, TTF_CloseFont};
    Texture wallpaper{nullptr, SDL_DestroyTexture};
    Texture frame{nullptr, SDL_DestroyTexture};
    bool previewing = false;
    std::string loaded_wallpaper;
    bool wallpaper_loaded = false;
    Theme theme;
    int current = -1;
    void background();
    void box(int x, int y, int w, int h, int color, Uint8 alpha = 255);
    void
    label(const std::string& text, int x, int y, int color, int limit = width);
    Sprite sprite(SDL_Surface* surface);
    Sprite load_svg(const std::string& path, int w, int h);
    Sprite load_icon(const std::string& name);
    Sprite load_icon_sized(const std::string& name, int size);
    void load_desktop();
    void paint(const Sprite& sprite, int x, int y, std::uint32_t color);
    void paint_ui(const std::string& name, int x, int y, std::uint32_t color);
    void draw_status();
    void draw_toolbar(const Desktop& desktop);
    void draw_power_menu(const Desktop& desktop);
    void draw_browser(const Desktop& desktop);
    void draw_settings(const Desktop& desktop);
    void draw_wifi(const Desktop& desktop);
    void draw_osk(const Desktop& desktop);
    void draw_bt(const Desktop& desktop);
    void draw_stream(const Desktop& desktop);
    void draw_monitor(const Desktop& desktop);
    void draw_osd(const Desktop& desktop);
    void draw_cursor(const Desktop& desktop);
    void draw_library(const Desktop& desktop);
    void draw_shelf(const Desktop& desktop);
    void draw_details(const Desktop& desktop, const Title& title);
    void jacket(const Desktop& desktop,
                const Title& title,
                SDL_Rect area,
                bool active);
    void text(const std::string& value,
              const Font& face,
              SDL_Rect area,
              std::uint32_t color,
              int align = -1,
              bool wrap = false);
    std::map<std::filesystem::path, Texture> covers;
    Texture large{nullptr, SDL_DestroyTexture};
    std::filesystem::path large_path;
    int collection = -1, offset = 0, origin = 0, destination = 0;
    Uint64 started = 0;
};
} // namespace amaori
#endif
