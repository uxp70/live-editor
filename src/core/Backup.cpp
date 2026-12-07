#include "Backup.hpp"

#include <algorithm>
#include <cctype>

namespace liveedit::backup {

namespace {

// A file name a player can recognise and a file system will accept on every
// platform the mod runs on: no separators, no colons, no leading dots.
std::string sanitise(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    bool lastDash = false;
    for (char raw : text) {
        auto c = static_cast<unsigned char>(raw);
        bool keep = std::isalnum(c) != 0 || c == '_' || c == '-';
        if (std::isspace(c) != 0) {
            if (!out.empty() && !lastDash) {
                out.push_back('-');
                lastDash = true;
            }
            continue;
        }
        if (!keep) continue;
        out.push_back(static_cast<char>(c));
        lastDash = (c == '-');
    }
    // Trim dashes the text may have started or ended with.
    while (!out.empty() && out.front() == '-') out.erase(out.begin());
    while (!out.empty() && out.back() == '-') out.pop_back();
    if (out.size() > 40) {
        out.resize(40);
        while (!out.empty() && out.back() == '-') out.pop_back();
    }
    return out;
}

}  // namespace

std::string fileName(std::string_view levelName, std::string_view stamp) {
    std::string name = sanitise(levelName);
    if (name.empty()) name = "level";

    std::string when = sanitise(stamp);
    if (when.empty()) return name + ".gmd";
    return name + "-" + when + ".gmd";
}

std::string levelString(std::vector<std::string> const& objects) {
    std::string out;
    for (auto const& object : objects) {
        if (object.empty()) continue;
        out += object;
        if (out.back() != ';') out.push_back(';');
    }
    return out;
}

std::size_t pruneCount(std::size_t existing, std::size_t keep) {
    if (keep == 0) return existing;
    if (existing <= keep) return 0;
    return existing - keep;
}

}  // namespace liveedit::backup
