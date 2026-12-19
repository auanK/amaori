#ifndef AMAORI_DESKTOP_HPP
#define AMAORI_DESKTOP_HPP

#include "library.hpp"

#include <array>
#include <filesystem>

namespace amaori {
inline constexpr int width = 640, height = 480;
inline constexpr std::array shortcuts{
    "Visual Novels", "Games", "Apps", "Files", "Terminal", "Settings"};
inline constexpr std::array shortcuts_pt{"Visual Novels",
                                         "Jogos",
                                         "Aplicativos",
                                         "Arquivos",
                                         "Terminal",
                                         "Configurações"};
static_assert(shortcuts_pt.size() == shortcuts.size());
inline constexpr std::array themes{
    "themes/autumn.json", "themes/courtyard.json", "themes/sakura.json"};

enum class Action {
    Up,
    Down,
    Left,
    Right,
    Accept,
    Back,
    X,
    Y,
    Previous,
    Next,
    Start,
    Select,
    Quit,
    None
};

struct Desktop {
    int shortcut = 0;
    int theme = 0;
    bool hidden = false;
    bool library = false;
    bool running = true;
    bool portuguese = false;
    const char* title() const {
        return (portuguese ? shortcuts_pt : shortcuts)[shortcut];
    }
    std::filesystem::path root = "local";
    std::array<Library, 2> collections;
    Favorites favorites;
    Library& shelf() {
        return collections.at(shortcut);
    }
    const Library& shelf() const {
        return collections.at(shortcut);
    }
    std::filesystem::path directory() const {
        return root / (shortcut == 0 ? "novels" : "games");
    }
    void handle(Action action);
};
} // namespace amaori
#endif
