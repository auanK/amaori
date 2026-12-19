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
    desktop.root = "examples";
    desktop.handle(Action::Accept);
    check(desktop.library && desktop.shortcut == 0, "Library");
    auto& novels = desktop.shelf();
    check(novels.size() == 3 && novels.current()->title == "Asakusa" &&
              novels.current()->year == "1857" &&
              !novels.current()->cover.empty(),
          "Read and sort local metadata");
    desktop.handle(Action::Right);
    check(desktop.shortcut == 0 && novels.selected == 1 &&
              novels.current()->cover.empty(),
          "Missing cover");
    desktop.handle(Action::Accept);
    desktop.handle(Action::X);
    check(novels.details &&
              desktop.favorites.contains(novels.current()->folder),
          "Favorite on details");
    desktop.handle(Action::Back);
    check(!novels.details && desktop.library && novels.selected == 1,
          "Back from details");
    desktop.handle(Action::Back);
    check(!desktop.library && desktop.running, "Return");
    desktop.handle(Action::Right);
    check(std::string_view(desktop.title()) == "Games", "Default English");
    desktop.handle(Action::Start);
    check(std::string_view(desktop.title()) == "Jogos", "Brazilian Portuguese");
    desktop.handle(Action::Accept);
    desktop.handle(Action::Start);
    check(desktop.library && desktop.shelf().selected == 0 &&
              desktop.shelf().size() == 2 &&
              std::string_view(desktop.title()) == "Games",
          "Keep local library when switching languages");
    desktop.handle(Action::Back);
    desktop.handle(Action::Left);
    desktop.handle(Action::Accept);
    check(novels.selected == 1, "Remember position per collection");
    novels.titles.clear();
    novels.selected = 0;
    desktop.handle(Action::Up);
    desktop.handle(Action::Accept);
    desktop.handle(Action::X);
    check(novels.selected == 0 && !novels.details, "Empty library");
    novels.titles.resize(15);
    for (int i = 0; i < 5; ++i)
        desktop.handle(Action::Right);
    desktop.handle(Action::Down);
    desktop.handle(Action::Right);
    check(novels.selected == 12 && novels.top == 1, "Scroll to next row");
    desktop.handle(Action::Left);
    desktop.handle(Action::Down);
    check(novels.selected == 14 && novels.top == 1, "Short last row");
    desktop.handle(Action::Right);
    desktop.handle(Action::Down);
    check(novels.selected == 14, "Stop at end");
    novels.scroll(1);
    check(novels.top == 0 && novels.selected == 8, "Scroll back");
    novels.move(0, -1);
    check(novels.selected == 2, "Stay in column");
    return failures ? 1 : 0;
}
