#include "renderer.hpp"

#include <SDL_image.h>
#include <algorithm>
#include <cstdio>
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

Renderer::Sprite Renderer::load_icon_sized(const std::string& name, int size) {
    return load_svg("assets/icons/lucide/" + name + ".svg", size, size);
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
                 load_icon("battery-full"),
                 load_icon("battery-charging")};
    for (auto name : {"palette",
                      "image",
                      "globe",
                      "sun",
                      "volume-2",
                      "volume-x",
                      "clock",
                      "usb",
                      "activity",
                      "power",
                      "rotate-cw",
                      "terminal",
                      "settings",
                      "folder",
                      "corner-left-up",
                      "cpu",
                      "hard-drive",
                      "chevron-right"}) {
        ui_icons.emplace(name, load_icon_sized(name, 18));
    }
}

void Renderer::paint(const Sprite& image, int x, int y, std::uint32_t color) {
    SDL_SetTextureColorMod(image.texture.get(),
                           Uint8(color >> 16),
                           Uint8(color >> 8),
                           Uint8(color));
    SDL_Rect rect{x, y, image.w, image.h};
    SDL_RenderCopy(canvas, image.texture.get(), nullptr, &rect);
}

void Renderer::paint_ui(const std::string& name, int x, int y, std::uint32_t color) {
    if (auto it = ui_icons.find(name); it != ui_icons.end())
        paint(it->second, x, y, color);
}

void Renderer::draw_status() {
    box(0, 0, width, 26, 1, theme.bar_alpha);
    label("Amaori", 16, 3, 4);
    label(theme.name, 87, 3, 3, 190);
#ifndef _WIN32
    static int cached_bat = -1;
    static bool cached_chg = false;
    static Uint64 cached_at = 0;
    const Uint64 now_ticks = SDL_GetTicks64();
    if (cached_bat < 0 || now_ticks - cached_at >= 10000) {
        cached_at = now_ticks;
        cached_chg = false;
        if (FILE* f = std::fopen("/sys/class/power_supply/battery/voltage_now", "r")) {
            long uv = 0;
            if (std::fscanf(f, "%ld", &uv) == 1 && uv >= 2500000 && uv <= 4600000) {
                int mv = static_cast<int>(uv / 1000);
                if (FILE* sf = std::fopen("/sys/class/power_supply/battery/status", "r")) {
                    char st[32]{};
                    if (std::fscanf(sf, "%31s", st) == 1 && st[0] == 'C') {
                        cached_chg = true;
                        mv -= 100;
                    }
                    std::fclose(sf);
                }
                constexpr std::array<std::pair<int, int>, 11> curve = {{
                    {3450, 0}, {3580, 10}, {3670, 20}, {3720, 30}, {3760, 40},
                    {3800, 50}, {3850, 60}, {3920, 70}, {4010, 80}, {4100, 90},
                    {4200, 100},
                }};
                if (mv <= curve.front().first) {
                    cached_bat = 0;
                } else if (mv >= curve.back().first) {
                    cached_bat = 100;
                } else {
                    for (size_t i = 1; i < curve.size(); ++i) {
                        if (mv <= curve[i].first) {
                            int v0 = curve[i - 1].first, p0 = curve[i - 1].second;
                            int v1 = curve[i].first, p1 = curve[i].second;
                            cached_bat = p0 + (mv - v0) * (p1 - p0) / (v1 - v0);
                            break;
                        }
                    }
                }
            }
            std::fclose(f);
        }
    }
    int battery = cached_bat;
    bool charging = cached_chg;
    bool visible = battery >= 0;
    if (!visible) {
        auto state = SDL_GetPowerInfo(nullptr, &battery);
        charging = state == SDL_POWERSTATE_CHARGING;
        visible = state != SDL_POWERSTATE_NO_BATTERY &&
                  state != SDL_POWERSTATE_UNKNOWN && battery >= 0;
    }
#else
    int battery = -1;
    auto state = SDL_GetPowerInfo(nullptr, &battery);
    bool charging = state == SDL_POWERSTATE_CHARGING;
    bool visible = state != SDL_POWERSTATE_NO_BATTERY &&
                   state != SDL_POWERSTATE_UNKNOWN && battery >= 0;
#endif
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
        paint(batteries[charging       ? 3
                        : battery < 30 ? 0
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
    const std::string ok = desktop.accept_key();
    if (desktop.shortcut == 4)
        label(ok + "   Shell", 554, 444, 4);
    else
        label(ok + (desktop.portuguese ? "   Abrir" : "   Open"), 554, 444, 4);
}

void Renderer::draw_power_menu(const Desktop& desktop) {
    const bool pt = desktop.portuguese;
    const auto& colors = theme.palette;
    box(0, 0, width, height, 0, 175);
    box(168, 122, 304, 236, 4);
    box(170, 124, 300, 232, 1);
    paint_ui("power", 188, 141, colors[4]);
    text(pt ? "Energia" : "Power",
         heading,
         {214, 134, 240, 32},
         theme.foreground);
    box(186, 172, 268, 1, 2);
    const std::array<std::pair<const char*, const char*>, 3> options = {{
        {"power", pt ? "Desligar" : "Power off"},
        {"rotate-cw", pt ? "Reiniciar" : "Reboot"},
        {"terminal", pt ? "Sair para Shell" : "Exit to Shell"},
    }};
    for (int i = 0; i < 3; ++i) {
        const int y = 184 + i * 40;
        const bool active = i == desktop.power_selected;
        if (active)
            box(186, y, 268, 34, 4);
        const auto fg = active ? colors[0] : theme.foreground;
        paint_ui(options[i].first, 198, y + 8, active ? colors[0] : colors[4]);
        text(options[i].second, caption, {226, y, 218, 34}, fg);
    }
    const std::string hint = std::string(desktop.accept_key()) +
                             (pt ? " Confirmar   ·   " : " Confirm   ·   ") +
                             desktop.back_key() +
                             (pt ? " Cancelar" : " Cancel");
    text(hint, font, {170, 318, 300, 28}, colors[4], 0);
}

void Renderer::draw_browser(const Desktop& desktop) {
    const bool pt = desktop.portuguese;
    const auto& colors = theme.palette;
    box(0, 0, width, height, 0, 175);
    box(58, 44, 524, 392, 4);
    box(60, 46, 520, 388, 1);
    paint_ui("image", 76, 62, colors[4]);
    text(pt ? "Escolher wallpaper" : "Choose wallpaper",
         heading,
         {102, 56, 462, 30},
         theme.foreground);
    auto dir_u8 = desktop.browser_dir.generic_u8string();
    text(std::string(dir_u8.begin(), dir_u8.end()),
         font,
         {76, 86, 488, 22},
         colors[4]);
    box(76, 114, 488, 1, 2);
    constexpr int visible = 7;
    const int total = static_cast<int>(desktop.browser_entries.size());
    if (total == 0) {
        text(pt ? "Nenhuma imagem PNG/JPG aqui" : "No PNG/JPG images here",
             caption,
             {76, 220, 488, 30},
             colors[4],
             0);
    } else {
        const int end = std::min(total, desktop.browser_top + visible);
        for (int i = desktop.browser_top; i < end; ++i) {
            const int y = 124 + (i - desktop.browser_top) * 36;
            const bool active = i == desktop.browser_selected;
            if (active)
                box(76, y, 488, 32, 4);
            const auto& entry = desktop.browser_entries[i];
            const char* ic = entry.kind == FileEntry::Kind::Parent ? "corner-left-up"
                           : entry.kind == FileEntry::Kind::Dir    ? "folder"
                                                                   : "image";
            paint_ui(ic, 86, y + 7, active ? colors[0] : colors[4]);
            text(entry.label,
                 caption,
                 {112, y, 350, 32},
                 active ? colors[0] : theme.foreground);
            if (!entry.meta.empty())
                text(entry.meta,
                     font,
                     {466, y, 88, 32},
                     active ? colors[0] : colors[4],
                     1);
        }
    }
    box(76, 386, 488, 1, 2);
    const std::string hint =
        std::string(desktop.accept_key()) +
        (pt ? " Abrir   ·   " : " Open   ·   ") + "Y " +
        (pt ? "Padrão   ·   " : "Default   ·   ") +
        desktop.back_key() + (pt ? " Voltar" : " Back");
    text(hint, font, {76, 394, 488, 28}, colors[4], 0);
}

void Renderer::draw_settings(const Desktop& desktop) {
    const bool pt = desktop.portuguese;
    const auto& colors = theme.palette;
    box(0, 0, width, height, 0, 175);
    box(68, 34, 504, 412, 4);
    box(70, 36, 500, 408, 1);
    paint_ui("settings", 86, 50, colors[4]);
    text(pt ? "Configurações" : "Settings",
         heading,
         {112, 44, 440, 30},
         theme.foreground);
    box(86, 80, 468, 1, 2);

    auto now = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    char clock_buf[16]{};
    std::strftime(clock_buf, sizeof(clock_buf), "%H:%M", &local);

    const std::string wp_val =
        desktop.wallpaper.empty()
            ? (pt ? "Padrão do tema" : "Theme default")
            : std::filesystem::path(desktop.wallpaper).filename().string();
    const std::string usb_val =
        desktop.sys_usb_peripheral ? "PC (MTP+SSH)" : "Host (OTG)";

    struct Row {
        const char* icon;
        const char* name;
        std::string value;
        bool chevron;
    };
    const std::array<Row, 9> rows = {{
        {"palette",   pt ? "Tema" : "Theme", theme.name, false},
        {"image",     "Wallpaper", wp_val, true},
        {"globe",     pt ? "Idioma" : "Language", pt ? "Português (BR)" : "English", false},
        {"sun",       pt ? "Brilho" : "Brightness", std::to_string(desktop.sys_brightness) + "%", false},
        {desktop.sys_volume == 0 ? "volume-x" : "volume-2", "Volume", std::to_string(desktop.sys_volume) + "%", false},
        {"clock",     pt ? "Relógio" : "Clock", std::string(clock_buf) + "  (±1m / +1h)", false},
        {"usb",       pt ? "Modo USB" : "USB Mode", usb_val, false},
        {"rotate-cw", pt ? "Rotação" : "Rotation", desktop.flip_screen ? "180°" : "Normal", false},
        {"activity",  pt ? "Monitor do Sistema" : "System Monitor", pt ? "Ao vivo" : "Live", true},
    }};
    for (int i = 0; i < 9; ++i) {
        const int y = 88 + i * 34;
        const bool active = i == desktop.settings_selected;
        if (active)
            box(86, y, 468, 30, 4);
        paint_ui(rows[i].icon, 96, y + 6, active ? colors[0] : colors[4]);
        text(rows[i].name,
             caption,
             {122, y, 200, 30},
             active ? colors[0] : theme.foreground);
        const int val_w = rows[i].chevron ? 200 : 220;
        text(rows[i].value,
             caption,
             {324, y, val_w, 30},
             active ? colors[0] : colors[4],
             1);
        if (rows[i].chevron)
            paint_ui("chevron-right", 530, y + 6, active ? colors[0] : colors[4]);
    }

    box(86, 400, 468, 1, 2);
    const std::string hint =
        std::string("←/→ ") + (pt ? "Ajustar   ·   " : "Adjust   ·   ") +
        desktop.accept_key() + (pt ? " Selecionar   ·   " : " Select   ·   ") +
        desktop.back_key() + (pt ? " Voltar" : " Back");
    text(hint, font, {86, 408, 468, 26}, colors[4], 0);
}

void Renderer::draw_monitor(const Desktop& desktop) {
    const bool pt = desktop.portuguese;
    const auto& colors = theme.palette;
    const auto& m = desktop.monitor;
    box(0, 0, width, height, 0, 195);
    box(34, 24, 572, 432, 4);
    box(36, 26, 568, 428, 1);

    paint_ui("activity", 52, 40, colors[4]);
    text(pt ? "Monitor do Sistema" : "System Monitor",
         heading,
         {78, 34, 274, 28},
         theme.foreground);
    if (!m.uptime.empty())
        text((pt ? "Ativo " : "Up ") + m.uptime,
             font,
             {360, 38, 228, 22},
             colors[4],
             1);
    box(52, 68, 536, 1, 2);

    auto bar = [&](int x, int y, int w, int pct) {
        pct = std::clamp(pct, 0, 100);
        box(x, y, w, 8, 0);
        if (pct > 0)
            box(x, y, (w * pct) / 100, 8, 4);
    };

    // Left column: CPU
    paint_ui("cpu", 52, 79, colors[4]);
    char cpu_hdr[64];
    std::snprintf(cpu_hdr, sizeof(cpu_hdr), "CPU %d%% · %d MHz · %d°C",
                  m.cpu_total, m.cpu_mhz, m.cpu_temp_c);
    text(cpu_hdr, caption, {76, 76, 240, 24}, theme.foreground);
    for (int c = 0; c < 4; ++c) {
        int y = 106 + c * 24;
        char lbl[16];
        std::snprintf(lbl, sizeof(lbl), "C%d %3d%%", c, m.cpu_core[c]);
        text(lbl, font, {52, y, 76, 18}, colors[4]);
        bar(132, y + 6, 172, m.cpu_core[c]);
    }

    // Right column: RAM, ZRAM, Battery, Disk
    int ram_pct = m.mem_total_mb > 0 ? int(m.mem_used_mb * 100 / m.mem_total_mb) : 0;
    char ram_lbl[64];
    std::snprintf(ram_lbl, sizeof(ram_lbl), "RAM  %ld / %ld MB (%d%%)",
                  m.mem_used_mb, m.mem_total_mb, ram_pct);
    text(ram_lbl, font, {324, 78, 264, 20}, theme.foreground);
    bar(324, 100, 264, ram_pct);

    int sw_pct = m.swap_total_mb > 0 ? int(m.swap_used_mb * 100 / m.swap_total_mb) : 0;
    char sw_lbl[64];
    std::snprintf(sw_lbl, sizeof(sw_lbl), "ZRAM %ld / %ld MB (%d%%)",
                  m.swap_used_mb, m.swap_total_mb, sw_pct);
    text(sw_lbl, font, {324, 114, 264, 20}, colors[4]);
    bar(324, 136, 264, sw_pct);

    char bat_lbl[64];
    if (m.bat_pct >= 0) {
        std::snprintf(bat_lbl, sizeof(bat_lbl), "Bat %d%% · %.2fV · %d mA",
                      m.bat_pct, m.bat_v, m.bat_ma);
    } else {
        std::snprintf(bat_lbl, sizeof(bat_lbl), "Bat —");
    }
    text(bat_lbl, font, {324, 152, 264, 20}, theme.foreground);
    if (!m.disk_data.empty()) {
        paint_ui("hard-drive", 324, 175, colors[4]);
        text("/data: " + m.disk_data, font, {348, 174, 240, 20}, colors[4]);
    }

    // Processes table (mini top)
    box(52, 204, 536, 1, 2);
    text("PID", font, {56, 210, 64, 20}, colors[3]);
    text(pt ? "PROCESSO (TOP MEMÓRIA)" : "PROCESS (TOP MEMORY)",
         font,
         {130, 210, 320, 20},
         colors[3]);
    text("RAM", font, {460, 210, 124, 20}, colors[3], 1);
    box(52, 232, 536, 1, 2);

    for (size_t i = 0; i < m.procs.size() && i < 6; ++i) {
        const int y = 240 + int(i) * 26;
        if (i % 2 == 0)
            box(52, y, 536, 24, 0, 60);
        text(std::to_string(m.procs[i].pid), font, {56, y + 2, 64, 20}, colors[4]);
        text(m.procs[i].name, font, {130, y + 2, 320, 20}, theme.foreground);
        char rbuf[32];
        if (m.procs[i].rss_kb >= 1024)
            std::snprintf(rbuf, sizeof(rbuf), "%.1f MB", double(m.procs[i].rss_kb) / 1024.0);
        else
            std::snprintf(rbuf, sizeof(rbuf), "%ld KB", m.procs[i].rss_kb);
        text(rbuf, font, {460, y + 2, 124, 20}, colors[4], 1);
    }

    box(52, 408, 536, 1, 2);
    const std::string hint =
        std::string(desktop.back_key()) +
        (pt ? " Voltar   ·   Atualização ao vivo (1s)"
            : " Back   ·   Live refresh (1s)");
    text(hint, font, {52, 416, 536, 24}, colors[4], 0);
}

void Renderer::draw_osd(const Desktop& desktop) {
    const bool pt = desktop.portuguese;
    const auto& colors = theme.palette;
    const bool is_bri = desktop.osd_kind == "BRI";
    const int pct = std::clamp(desktop.osd_value, 0, 100);
    const std::string title = is_bri ? (pt ? "Brilho" : "Brightness") : "Volume";
    const char* ic = is_bri ? "sun" : (pct == 0 ? "volume-x" : "volume-2");
    box(188, 34, 264, 44, 4);
    box(190, 36, 260, 40, 1);
    paint_ui(ic, 202, 47, colors[4]);
    text(title + "  " + std::to_string(pct) + "%",
         font,
         {228, 39, 210, 20},
         theme.foreground);
    box(228, 62, 208, 6, 0);
    if (pct > 0)
        box(228, 62, (208 * pct) / 100, 6, 4);
}

void Renderer::draw_cursor(const Desktop& desktop) {
    const int x = desktop.mouse_x;
    const int y = desktop.mouse_y;
    for (int i = 0; i < 12; ++i) {
        int w = i < 8 ? (i + 1) : (i == 8 ? 5 : 3);
        box(x - 1, y + i - 1, w + 2, 3, 0);
    }
    for (int i = 0; i < 11; ++i) {
        int w = i < 8 ? (i + 1) : (i == 8 ? 4 : 2);
        box(x, y + i, w, 1, 4);
    }
}
} // namespace amaori
