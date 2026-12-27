#include "renderer.hpp"

#include <SDL_image.h>
#include <algorithm>
#include <cmath>
#include <format>

namespace amaori {
namespace {
using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_FreeSurface)>;
constexpr int columns = Library::columns, rows = Library::rows;
constexpr int w = 100, h = 150, gap = 5, pitch = 164, top = 48;
constexpr SDL_Rect viewport{0, top - 4, width - 7, rows * pitch - 4};
static_assert(columns * (w + gap) + gap * 2 == width);

SDL_Rect slot(int index, int offset) {
    return {gap + index % columns * (w + gap),
            top + index / columns * pitch - offset,
            w,
            h};
}

std::string summary(const Title& item, bool genre) {
    std::string result = item.developer;
    auto append = [&](const std::string& part) {
        if (part.empty())
            return;
        if (!result.empty())
            result += "   ·   ";
        result += part;
    };
    append(item.year);
    if (genre)
        append(item.genre);
    return result;
}

// Keep only shelf-sized textures and a single full-size detail cover.
Texture load_cover(SDL_Renderer* canvas,
                   const std::filesystem::path& file,
                   int target_w,
                   int target_h) {
    Texture result(nullptr, SDL_DestroyTexture);
    const auto path = file.u8string();
    Surface image(IMG_Load(reinterpret_cast<const char*>(path.c_str())),
                  SDL_FreeSurface);
    if (!image)
        return result;
    if (image->format->format != SDL_PIXELFORMAT_RGBA32)
        image.reset(
            SDL_ConvertSurfaceFormat(image.get(), SDL_PIXELFORMAT_RGBA32, 0));
    if (!image)
        return result;
    const double scale =
        std::min(double(image->w) / target_w, double(image->h) / target_h);
    const int cw = std::max(1, int(std::round(target_w * scale)));
    const int ch = std::max(1, int(std::round(target_h * scale)));
    SDL_Rect crop{(image->w - cw) / 2, (image->h - ch) / 2, cw, ch};
    Surface small(SDL_CreateRGBSurfaceWithFormat(
                      0, target_w, target_h, 32, SDL_PIXELFORMAT_RGBA32),
                  SDL_FreeSurface);
    if (small &&
        SDL_SoftStretchLinear(image.get(), &crop, small.get(), nullptr) == 0)
        result.reset(SDL_CreateTextureFromSurface(canvas, small.get()));
    return result;
}
} // namespace

void Renderer::text(const std::string& value,
                    const Font& face,
                    SDL_Rect area,
                    std::uint32_t color,
                    int align,
                    bool wrap) {
    if (value.empty())
        return;
    const SDL_Color fg{
        Uint8(color >> 16), Uint8(color >> 8), Uint8(color), 255};
    // Bound the work for long user-provided titles and descriptions.
    auto str = value.substr(0, wrap ? 1024 : 256);
    auto trim = [&] {
        auto n = str.size() - 1;
        while (n && (str[n] & 0xc0) == 0x80)
            --n;
        str.resize(n);
    };
    if (str.size() < value.size()) {
        while (!str.empty() && (value[str.size()] & 0xc0) == 0x80)
            str.pop_back();
    }
    if (!wrap) {
        int length = 0;
        if (TTF_SizeUTF8(face.get(), str.c_str(), &length, nullptr) != 0)
            return;
        if (length > area.w || str.size() != value.size()) {
            int ellipsis = 0;
            TTF_SizeUTF8(face.get(), "…", &ellipsis, nullptr);
            while (!str.empty() && length + ellipsis > area.w) {
                trim();
                TTF_SizeUTF8(face.get(), str.c_str(), &length, nullptr);
            }
            str += "…";
        }
    }
    if (wrap)
        TTF_SetFontWrappedAlign(face.get(),
                                align == 0 ? TTF_WRAPPED_ALIGN_CENTER
                                           : TTF_WRAPPED_ALIGN_LEFT);
    Surface surface(wrap ? TTF_RenderUTF8_Blended_Wrapped(
                               face.get(), str.c_str(), fg, area.w)
                         : TTF_RenderUTF8_Blended(face.get(), str.c_str(), fg),
                    SDL_FreeSurface);
    if (!surface)
        return;
    Texture tex(SDL_CreateTextureFromSurface(canvas, surface.get()),
                SDL_DestroyTexture);
    if (!tex)
        return;
    int lines = std::max(1, area.h / TTF_FontLineSkip(face.get()));
    SDL_Rect src{
        0, 0, std::min(surface->w, area.w), std::min(surface->h, area.h)};
    if (wrap && surface->h > area.h)
        src.h = std::min(src.h, lines * TTF_FontLineSkip(face.get()));
    SDL_Rect dst{area.x + (align + 1) * (area.w - src.w) / 2,
                 area.y + (wrap ? 0 : (area.h - src.h) / 2),
                 src.w,
                 src.h};
    SDL_RenderCopy(canvas, tex.get(), &src, &dst);
}

void Renderer::jacket(const Desktop& desktop,
                      const Title& item,
                      SDL_Rect area,
                      bool active) {
    const auto [x, y, bw, bh] = area;
    SDL_Texture* cover = nullptr;
    const bool detail = bw != w;
    if (!item.cover.empty()) {
        if (detail) {
            if (large_path != item.cover) {
                large_path = item.cover;
                large = load_cover(canvas, item.cover, bw, bh);
            }
            cover = large.get();
        } else {
            auto [it, added] =
                covers.try_emplace(item.cover, nullptr, SDL_DestroyTexture);
            if (added)
                it->second = load_cover(canvas, item.cover, bw, bh);
            cover = it->second.get();
        }
    }
    box(x + 3, y + 3, bw, bh, 0, 160);
    if (!detail && active)
        box(x - 2, y - 2, bw + 4, bh + 5, 4);
    if (cover) {
        Uint8 value = active ? 255 : 213;
        SDL_SetTextureColorMod(cover, value, value, value);
        SDL_RenderCopy(canvas, cover, nullptr, &area);
    } else {
        // A cloth binding and a category glyph, even for unreadable covers.
        box(x, y, bw, bh, 0);
        box(x, y, bw, bh, 2, active ? 182 : 110);
        box(x + 8, y + 7, bw - 14, 1, 3);
        box(x + 8, y + bh - 8, bw - 14, 1, 3);
        paint(items[desktop.shortcut].icon,
              x + bw / 2 - 10,
              y + bh / 4 - 10,
              theme.palette[4]);
        text(item.title,
             detail ? heading : font,
             {x + 9, y + bh * 2 / 5, bw - 16, bh / 2},
             theme.foreground,
             0,
             true);
    }
    const int joint = bw / 25;
    box(x, y, 1, bh, 0, 92);
    box(x + 1, y, 1, bh, 4, 55);
    box(x + joint, y, 1, bh, 0, 90);
    box(x + joint + 1, y, 1, bh, 4, 65);
    box(x + bw - 1, y, 1, bh, 0, 80);
    if (desktop.favorites.contains(item.folder)) {
        const int half = detail ? 8 : 6;
        int left = x + bw - 3 * half;
        box(left - 1, y - 2, half * 2 + 2, half * 3 + 1, 0);
        box(left, y - 2, half * 2, half * 3, 3);
        for (int i = 0; i < half; ++i) {
            box(left, y + half * 3 - 2 + i, half - i, 1, 3);
            box(left + half + i, y + half * 3 - 2 + i, half - i, 1, 3);
        }
    }
}

void Renderer::draw_shelf(const Desktop& desktop) {
    const auto& view = desktop.shelf();
    const auto& item = *view.current();
    const int start = offset / pitch * columns;
    const int end = std::min(start + (rows + 1) * columns, view.size());
    std::erase_if(covers, [&](const auto& pair) {
        return std::none_of(view.titles.begin() + start,
                            view.titles.begin() + end,
                            [&](const Title& t) {
                                return t.cover == pair.first;
                            });
    });
    SDL_RenderSetClipRect(canvas, &viewport);
    for (int i = start; i < end; ++i) {
        const auto area = slot(i, offset);
        if (area.y >= viewport.y + viewport.h)
            break;
        if (i % columns == 0) {
            box(0, area.y + h, width - 9, 2, 2);
            box(0, area.y + h + 2, width - 9, 3, 0);
        }
        jacket(desktop, view.titles[i], area, i == view.selected);
    }
    SDL_RenderSetClipRect(canvas, nullptr);
    int total = (view.size() + columns - 1) / columns;
    if (total > rows) {
        constexpr int track = (rows - 1) * pitch + h + 3;
        int thumb = std::max(5, rows * track / total);
        int pos =
            int(double(offset) * (track - thumb) / ((total - rows) * pitch));
        box(width - 6, top, 3, track, 0);
        box(width - 6, top + pos, 3, thumb, 3);
    }
    auto line = summary(item, true);
    text(item.title,
         heading,
         {12, line.empty() ? 382 : 369, width - 24, 26},
         theme.foreground,
         0);
    text(line, font, {12, 396, width - 24, 24}, theme.palette[4], 0);
}

void Renderer::draw_details(const Desktop& desktop, const Title& item) {
    bool pt = desktop.portuguese;
    const auto& colors = theme.palette;
    jacket(desktop, item, {24, 70, 220, 330}, true);
    int length = 0;
    if (item.title.size() > 256 ||
        TTF_SizeUTF8(display.get(), item.title.c_str(), &length, nullptr) != 0)
        length = 349;
    text(item.title,
         length > 348 ? heading : display,
         {270, 65, 348, 40},
         theme.foreground);
    text(summary(item, false), caption, {271, 106, 344, 28}, colors[3]);
    box(271, 145, 344, 1, 2);
    const auto empty = pt ? "Sem descrição." : "No description.";
    text(item.description.empty() ? empty : item.description,
         body,
         {271, 161, 344, 110},
         colors[4],
         -1,
         true);
    box(271, 277, 344, 1, 2);
    auto row = [&](int y, const char* name, const std::string& value) {
        text(name, caption, {271, y, 145, 28}, colors[3]);
        text(value.empty() ? "—" : value,
             caption,
             {420, y, 195, 28},
             theme.foreground,
             1);
    };
    row(284, pt ? "Gênero" : "Genre", item.genre);
    row(314, pt ? "Edição" : "Edition", item.edition);
    row(344, pt ? "Tempo de jogo" : "Play time", desktop.stats.play_time(item.folder, pt));
    row(374, pt ? "Última sessão" : "Last played", desktop.stats.last_session(item.folder));
}

void Renderer::draw_library(const Desktop& desktop) {
    const auto& view = desktop.shelf();
    const auto item = view.current();
    const auto& colors = theme.palette;
    const bool pt = desktop.portuguese;
    int next = view.top * pitch;
    auto now = SDL_GetTicks64();
    if (collection != desktop.shortcut || view.details ||
        offset / pitch * columns >= view.size()) {
        collection = desktop.shortcut;
        offset = destination = next;
    } else if (destination != next) {
        origin = offset;
        destination = next;
        started = now;
    }
    if (scrolling()) {
        constexpr int duration = 115;
        int left = duration - int(std::min<Uint64>(now - started, duration));
        offset = destination + int((origin - destination) *
                                   std::pow(double(left) / duration, 2));
    }
    box(0, 0, width, 36, 0);
    box(0, 36, width, 392, 1);
    box(0, 428, width, 52, 0);
    auto& icon = items[desktop.shortcut];
    paint(icon.icon, 20, 6, colors[4]);
    paint(pt ? icon.title_pt : icon.title, 55, 6, theme.foreground);
    auto key = [&](int x,
                   const char* button,
                   const char* action,
                   bool primary = false) {
        box(x, 443, 22, 22, primary ? 4 : 3);
        text(button, font, {x, 443, 22, 22}, colors[0], 0);
        text(action,
             caption,
             {x + 30, 439, std::min(152, width - x - 32), 30},
             theme.foreground);
    };
    key(22, desktop.back_key(), pt ? "Voltar" : "Back");
    if (!item) {
        text(pt ? "Biblioteca vazia" : "Empty library",
             heading,
             {18, 195, width - 36, 30},
             theme.foreground,
             0);
        auto path = desktop.directory().generic_u8string();
        text((pt ? "Adicione pastas em " : "Add folders to ") +
                 std::string(path.begin(), path.end()),
             caption,
             {16, 233, width - 32, 28},
             colors[4],
             0);
        return;
    }
    text(std::format("{:02}   /   {:02}", view.selected + 1, view.size()),
         caption,
         {384, 2, 233, 32},
         colors[4],
         1);
    bool marked = desktop.favorites.contains(item->folder);
    key(164,
        "X",
        marked ? (pt ? "Desmarcar" : "Unmark")
               : (pt ? "Favoritar" : "Favorite"));
    if (view.details) {
        if (item->has_launch) {
            const char* verb = desktop.shortcut == 2
                                   ? (pt ? "Abrir" : "Open")
                                   : (pt ? "Jogar" : "Play");
            key(504, desktop.accept_key(), verb, true);
        }
        draw_details(desktop, *item);
    } else {
        key(504, desktop.accept_key(), pt ? "Ver ficha" : "Details", true);
        draw_shelf(desktop);
    }
}

void Renderer::click(Desktop& desktop, int x, int y) {
    if (desktop.hidden || desktop.power_menu || desktop.browser ||
        desktop.settings_menu || desktop.monitor_open)
        return;
    if (desktop.flip_screen) {
        x = width - 1 - x;
        y = height - 1 - y;
    }
    if (!desktop.library) {
        if (y >= 428 && x >= 5 && x < 5 + 54 * int(items.size())) {
            desktop.shortcut = (x - 5) / 54;
            desktop.handle(Action::Accept);
        }
        return;
    }
    auto& view = desktop.shelf();
    if (y >= 428) {
        if (x < 130)
            desktop.handle(Action::Back);
        else if (x >= 150 && x < 315)
            desktop.handle(Action::X);
        else if (x >= 490)
            desktop.handle(Action::Accept);
        return;
    }
    const SDL_Point point{x, y};
    if (view.details || !SDL_PointInRect(&point, &viewport))
        return;
    const int first = offset / pitch * columns;
    for (int n = first; n < std::min(first + (rows + 1) * columns, view.size());
         ++n) {
        auto area = slot(n, offset);
        if (SDL_PointInRect(&point, &area)) {
            view.select(n);
            desktop.handle(Action::Accept);
            return;
        }
    }
}
} // namespace amaori
