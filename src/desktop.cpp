#include "desktop.hpp"

#include <cstdio>

namespace amaori {
void Desktop::handle(Action action) {
    if (action == Action::Quit) {
        running = false;
        return;
    }
    if (!library &&
        (action == Action::Y || (hidden && action == Action::Back))) {
        hidden = !hidden;
        return;
    }
    if (hidden)
        return;
    if (action == Action::Start) {
        portuguese = !portuguese;
        return;
    }
    if (action == Action::Previous || action == Action::Next) {
        constexpr int count = static_cast<int>(themes.size());
        theme = (theme + count + (action == Action::Next ? 1 : -1)) % count;
        return;
    }
    if (library) {
        auto& view = shelf();
        switch (action) {
            case Action::Left:
                view.move(-1, 0);
                break;
            case Action::Right:
                view.move(1, 0);
                break;
            case Action::Up:
                view.move(0, -1);
                break;
            case Action::Down:
                view.move(0, 1);
                break;
            case Action::Back:
                if (view.details)
                    view.details = false;
                else
                    library = false;
                break;
            case Action::Accept:
                view.details = view.current() != nullptr;
                break;
            case Action::X:
                if (auto item = view.current();
                    item && !favorites.toggle(item->folder))
                    std::fputs(
                        "Could not save favorites. Changes are in memory.\n",
                        stderr);
                break;
            default:
                break;
        }
        return;
    }
    switch (action) {
        case Action::Left:
        case Action::Right: {
            constexpr int count = static_cast<int>(shortcuts.size());
            shortcut =
                (shortcut + count + (action == Action::Left ? -1 : 1)) % count;
            break;
        }
        case Action::Back:
            running = false;
            break;
        case Action::Accept:
            if (shortcut < 2) {
                shelf().open(directory());
                library = true;
            } else if (shortcut == 5)
                handle(Action::Next);
            break;
        default:
            break;
    }
}
} // namespace amaori
