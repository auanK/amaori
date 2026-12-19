#ifndef AMAORI_LIBRARY_HPP
#define AMAORI_LIBRARY_HPP

#include <filesystem>
#include <set>
#include <string>
#include <vector>

namespace amaori {
class Favorites {
public:
    bool open(const std::filesystem::path& file);
    bool toggle(const std::filesystem::path& folder);
    bool contains(const std::filesystem::path& folder) const {
        return entries.contains(folder);
    }

private:
    std::filesystem::path storage;
    std::set<std::filesystem::path> entries;
};

struct Title {
    std::filesystem::path folder, cover;
    std::string title, developer, year, genre, edition, description;
};

struct Library {
    static constexpr int columns = 6, rows = 2;
    std::vector<Title> titles;
    int selected = 0;
    int top = 0;
    bool details = false;

    void open(const std::filesystem::path& directory);
    void select(int index);
    void move(int dx, int dy);
    void scroll(int lines);
    int size() const {
        return static_cast<int>(titles.size());
    }
    const Title* current() const {
        return titles.empty() ? nullptr : &titles[selected];
    }
};
} // namespace amaori
#endif
