#include "desktop.hpp"

#include <algorithm>

namespace amaori {
std::vector<std::string> scan_library(const std::filesystem::path& directory) {
    namespace fs = std::filesystem;
    std::vector<std::string> titles;
    std::error_code error;
    for (fs::directory_iterator it(directory, error), end; !error && it != end;
         it.increment(error)) {
        if (it->is_directory(error)) {
            auto title = it->path().filename().u8string();
            titles.emplace_back(title.begin(), title.end());
        }
    }
    std::ranges::sort(titles);
    return titles;
}

void Desktop::handle(Action action) {
    if (action == Action::Quit) {
        running = false;
        return;
    }
    if (action == Action::Y || (hidden && action == Action::Back)) {
        hidden = !hidden;
        return;
    }
    if (hidden)
        return;
    if (action == Action::Start) {
        portuguese = !portuguese;
        return;
    }
    switch (action) {
        case Action::Left:
        case Action::Right: {
            constexpr int count = static_cast<int>(shortcuts.size());
            if (!library)
                shortcut =
                    (shortcut + count + (action == Action::Left ? -1 : 1)) %
                    count;
            break;
        }
        case Action::Up:
        case Action::Down: {
            int count = static_cast<int>(titles.size());
            if (library && count)
                selected =
                    (selected + count + (action == Action::Up ? -1 : 1)) %
                    count;
            break;
        }
        case Action::Back:
            if (library)
                library = false;
            else
                running = false;
            break;
        case Action::Accept:
            if (!library && shortcut < 2) {
                titles = scan_library(shortcut == 0 ? "local/novels"
                                                    : "local/games");
                selected = 0;
                library = true;
            } else if (!library && shortcut == 5)
                handle(Action::Next);
            break;
        case Action::Previous:
        case Action::Next: {
            constexpr int count = static_cast<int>(themes.size());
            theme = (theme + count + (action == Action::Next ? 1 : -1)) % count;
            break;
        }
        default:
            break;
    }
}
} // namespace amaori
