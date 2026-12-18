#include "desktop.hpp"

#include "theme.hpp"

#include <iostream>

int main() {
    using namespace amaori;
    int failures = 0;
    auto check = [&](bool success, const char* name) {
        if (!success) {
            std::cerr << name << '\n';
            ++failures;
        }
    };
    for (auto path : themes)
        check(load_theme(path).has_value(), path);
    check(!load_theme("CMakeLists.txt"), "Invalid JSON");
    check(!load_theme("themes/missing.json"), "Missing theme");
    Theme theme;
    auto wide = cover(1920, 1080, theme);
    check(wide.x == 240 && wide.w == 1440 && wide.h == 1080, "Landscape");
    theme.focus[1] = 1;
    auto tall = cover(800, 1200, theme);
    check(tall.y == 600 && tall.h == 600 && tall.w == 800, "Portrait");
    auto exact = cover(640, 480, theme);
    check(exact.x == 0 && exact.y == 0 && exact.w == 640 && exact.h == 480,
          "Native");
    Desktop desktop;
    desktop.handle(Action::Up);
    check(desktop.shortcut == 0, "Ignore vertical input on desktop");
    desktop.handle(Action::Left);
    check(desktop.shortcut == 5, "Wrap");
    desktop.handle(Action::Previous);
    check(desktop.theme == 2, "Previous theme");
    desktop.handle(Action::Y);
    desktop.handle(Action::Right);
    check(desktop.hidden && desktop.shortcut == 5, "Hidden");
    desktop.handle(Action::Back);
    desktop.handle(Action::Right);
    desktop.handle(Action::Accept);
    check(desktop.library && desktop.shortcut == 0, "Library");
    desktop.titles.clear();
    desktop.handle(Action::Up);
    check(desktop.selected == 0, "Empty library");
    desktop.titles = {"First", "Second"};
    desktop.handle(Action::Right);
    check(desktop.shortcut == 0 && desktop.selected == 0, "Keep library focus");
    desktop.handle(Action::Up);
    check(desktop.selected == 1, "Library wrap");
    desktop.handle(Action::Back);
    check(!desktop.library && desktop.running, "Return");
    desktop.handle(Action::Right);
    check(std::string_view(desktop.title()) == "Games", "Default English");
    desktop.handle(Action::Start);
    check(std::string_view(desktop.title()) == "Jogos", "Brazilian Portuguese");
    desktop.handle(Action::Accept);
    auto local_titles = desktop.titles;
    desktop.handle(Action::Select);
    desktop.handle(Action::Start);
    check(desktop.library && desktop.selected == 0 &&
              desktop.titles == local_titles &&
              std::string_view(desktop.title()) == "Games",
          "Keep local library when switching languages");
    return failures ? 1 : 0;
}
