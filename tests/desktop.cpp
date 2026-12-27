#include "desktop.hpp"

#include "theme.hpp"

#include <fstream>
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
    desktop.handle(Action::Back);
    desktop.handle(Action::Back);
    check(!desktop.power_menu && desktop.running,
          "Back on desktop does not quit or open power menu");
    desktop.handle(Action::Select);
    check(desktop.power_menu && desktop.power_selected == 0, "Open power menu");
    desktop.handle(Action::Down);
    check(desktop.power_selected == 1, "Power menu down");
    desktop.handle(Action::Back);
    check(!desktop.power_menu && desktop.running, "Cancel power menu");
    desktop.shortcut = 4;
    desktop.handle(Action::Accept);
    check(!desktop.running && desktop.power_request == PowerRequest::Shell,
          "Terminal exits to shell");
    desktop.running = true;
    desktop.power_request = PowerRequest::None;
    desktop.handle(Action::Select);
    desktop.handle(Action::Down);
    desktop.handle(Action::Accept);
    check(!desktop.running && desktop.power_request == PowerRequest::Reboot,
          "Power menu reboot");
    {
        auto tmp = std::filesystem::temp_directory_path() / "amaori-test-settings.json";
        std::filesystem::remove(tmp);
        Desktop a;
        a.load_settings(tmp);
        a.handle(Action::Next);
        a.handle(Action::Start);
        a.wallpaper = "examples/novels/asakusa/cover.jpg";
        a.save_settings();
        Desktop b;
        b.load_settings(tmp);
        check(b.theme == 1 && b.portuguese &&
                  b.wallpaper == "examples/novels/asakusa/cover.jpg",
              "Persist theme, language, and wallpaper");
        b.root = "examples";
        b.handle(Action::X);
        check(b.browser && !b.browser_entries.empty(), "Open wallpaper browser");
        b.handle(Action::Y);
        check(!b.browser && b.wallpaper.empty(), "Reset wallpaper to default");
        b.shortcut = 3;
        b.handle(Action::Accept);
        check(!b.running && b.power_request == PowerRequest::Launch &&
                  b.launch_target == "/opt/amaori/engines/351Files" &&
                  b.launch_arg == "examples",
              "Launch 351Files from Files shortcut");
        b.running = true;
        b.power_request = PowerRequest::None;
        b.shortcut = 5;
        b.handle(Action::Accept);
        check(b.settings_menu && b.settings_selected == 0, "Open Settings");
        b.handle(Action::Right);
        check(b.theme == 2, "Change theme in Settings");
        b.settings_selected = 7;
        b.handle(Action::Accept);
        check(b.flip_screen, "Toggle 180 flip in Settings");
        Desktop c;
        c.load_settings(tmp);
        check(c.flip_screen, "Persist 180 flip setting");
        b.handle(Action::Back);
        check(!b.settings_menu, "Close Settings");
        std::filesystem::remove(tmp);
    }
    return failures ? 1 : 0;
}
