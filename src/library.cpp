#include "library.hpp"

#include <algorithm>
#include <fstream>
#include <nlohmann/json.hpp>
#include <tuple>

namespace amaori {
namespace {
namespace fs = std::filesystem;

Title read_title(const fs::path& folder) {
    Title entry;
    entry.folder = folder;
    auto name = folder.filename().u8string();
    entry.title.assign(name.begin(), name.end());
    for (auto file : {"cover.jpg", "cover.png", "cover.jpeg"}) {
        std::error_code error;
        if (fs::is_regular_file(folder / file, error)) {
            entry.cover = folder / file;
            break;
        }
    }

    std::ifstream file(folder / "metadata.json");
    if (!file)
        return entry;
    const auto data = nlohmann::json::parse(file, nullptr, false);
    if (!data.is_object())
        return entry;
    auto field = [&](const char* key, std::string& value) {
        auto it = data.find(key);
        if (it == data.end() || !it->is_string())
            return;
        auto text = it->get<std::string>();
        for (char& c : text)
            if (static_cast<unsigned char>(c) < 32)
                c = ' ';
        if (text.find_first_not_of(' ') != std::string::npos)
            value = std::move(text);
    };
    field("title", entry.title);
    field("developer", entry.developer);
    field("genre", entry.genre);
    field("edition", entry.edition);
    field("description", entry.description);
    const auto year = data.find("year");
    if (year != data.end() && year->is_number_integer() && *year > 0 &&
        *year <= 9999)
        entry.year = year->dump();
    return entry;
}
} // namespace

bool Favorites::open(const fs::path& file) {
    storage.clear();
    entries.clear();
    std::error_code error;
    if (fs::exists(file, error)) {
        std::ifstream input(file);
        if (!input)
            return false;
        const auto data = nlohmann::json::parse(input, nullptr, false);
        if (!data.is_array() || !std::ranges::all_of(data, [](const auto& v) {
                return v.is_string();
            }))
            return false;
        for (const auto& value : data) {
            const auto& path = value.get_ref<const std::string&>();
            entries.emplace(std::u8string(path.begin(), path.end()));
        }
    }
    if (error)
        return false;
    storage = file;
    return true;
}

bool Favorites::toggle(const fs::path& folder) {
    if (!entries.erase(folder))
        entries.insert(folder);
    if (storage.empty())
        return true;
    auto list = nlohmann::json::array();
    for (const auto& entry : entries) {
        auto path = entry.generic_u8string();
        list.push_back(std::string(path.begin(), path.end()));
    }
    auto temporary = storage;
    temporary += ".tmp";
    std::error_code error;
    if (storage.has_parent_path())
        fs::create_directories(storage.parent_path(), error);
    if (error)
        return false;
    std::ofstream file(temporary);
    if (!file)
        return false;
    file << list.dump(4, ' ', false, nlohmann::json::error_handler_t::replace)
         << '\n';
    file.close();
    if (!file)
        return false;
    fs::rename(temporary, storage, error);
    return !error;
}

void Library::open(const fs::path& directory) {
    // Remember the folder even when a rescan changes the sort order.
    auto previous = current() ? current()->folder : fs::path{};
    details = false;
    titles.clear();
    std::error_code error;
    for (fs::directory_iterator it(directory, error), end; !error && it != end;
         it.increment(error)) {
        std::error_code status;
        if (it->is_directory(status))
            titles.push_back(read_title(it->path()));
    }
    std::ranges::sort(titles, [](const Title& a, const Title& b) {
        return std::tie(a.title, a.folder) < std::tie(b.title, b.folder);
    });
    auto found = std::ranges::find(titles, previous, &Title::folder);
    selected = 0;
    if (found == titles.end())
        top = 0;
    else
        select(static_cast<int>(found - titles.begin()));
}

void Library::select(int index) {
    if (index < 0 || index >= size())
        return;
    selected = index;
    const int row = selected / columns;
    const int last = (size() - 1) / columns;
    top = std::clamp(top,
                     std::max(0, row - rows + 1),
                     std::min(row, std::max(0, last - rows + 1)));
}

void Library::move(int dx, int dy) {
    if (dy > 0 && (selected / columns + 1) * columns < size())
        select(std::min(selected + columns, size() - 1));
    else
        select(selected + dx + dy * columns);
}

void Library::scroll(int lines) {
    if (titles.empty() || details)
        return;
    const int last = (size() - 1) / columns;
    top = std::clamp(top - lines, 0, std::max(0, last - rows + 1));
    int row = std::clamp(selected / columns, top, top + rows - 1);
    select(std::min(row * columns + selected % columns, size() - 1));
}
} // namespace amaori
