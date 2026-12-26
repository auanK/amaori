#ifndef AMAORI_THEME_HPP
#define AMAORI_THEME_HPP

#include <array>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <string>

namespace amaori {
struct Theme {
    std::string name = "Autumn";
    std::array<std::uint32_t, 5> palette{
        0x29251E, 0x363025, 0x736047, 0xBBA071, 0xE8D8BC};
    std::string wallpaper;
    std::uint32_t foreground = 0xF4EDDC;
    std::uint32_t selection = foreground;
    std::uint8_t bar_alpha = 224;
    std::array<double, 2> focus{0.5, 0.5};
};
struct Crop {
    int x, y, w, h;
};
Crop cover(int w, int h, const Theme& theme);
std::expected<Theme, std::string> load_theme(const std::filesystem::path& path);
} // namespace amaori
#endif
