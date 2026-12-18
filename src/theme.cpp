#include "theme.hpp"

#include "desktop.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <nlohmann/json.hpp>

namespace amaori {
namespace {
bool read_color(const std::string& color, std::uint32_t& value) {
    if (color.size() != 7 || color.front() != '#')
        return false;
    auto end = color.data() + color.size();
    auto result = std::from_chars(color.data() + 1, end, value, 16);
    return result.ec == std::errc{} && result.ptr == end;
}
} // namespace

Crop cover(int w, int h, const Theme& theme) {
    double scale = std::min(double(w) / width, double(h) / height);
    int cw = std::max(1, int(std::round(width * scale)));
    int ch = std::max(1, int(std::round(height * scale)));
    return {
        int((w - cw) * theme.focus[0]), int((h - ch) * theme.focus[1]), cw, ch};
}

std::expected<Theme, std::string>
load_theme(const std::filesystem::path& path) {
    std::ifstream file(path);
    if (!file)
        return std::unexpected("Missing theme file");
    try {
        auto json = nlohmann::json::parse(file);
        Theme theme;
        theme.name = json.at("name").get<std::string>();
        theme.wallpaper = json.value("wallpaper", std::string{});
        theme.focus = json.value("focus", theme.focus);
        if (!std::ranges::all_of(theme.focus, [](double v) {
                return v >= 0 && v <= 1;
            }))
            return std::unexpected("Focus outside [0,1]");
        const auto& colors = json.at("palette");
        if (colors.size() != theme.palette.size())
            return std::unexpected("Expected five colors");
        for (size_t i = 0; i < theme.palette.size(); ++i) {
            if (!read_color(colors.at(i).get<std::string>(), theme.palette[i]))
                return std::unexpected("Expected #RRGGBB");
        }
        auto foreground = json.value("foreground", "#F4EDDC");
        if (!read_color(foreground, theme.foreground) ||
            !read_color(json.value("selection", foreground), theme.selection))
            return std::unexpected("Expected #RRGGBB for desktop colors");
        double opacity = json.value("bar_opacity", 0.88);
        if (opacity < 0 || opacity > 1)
            return std::unexpected("Bar opacity outside [0,1]");
        theme.bar_alpha = static_cast<std::uint8_t>(std::round(opacity * 255));
        return theme;
    } catch (const nlohmann::json::exception& e) {
        return std::unexpected(e.what());
    }
}
} // namespace amaori
