#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace liveedit::backup {

// Level backups taken before the mod destroys objects.
//
// "Replace mine" is the only action in this mod that throws away a player's
// work: it empties the open level and rebuilds it from the host's snapshot.
// Until now nothing kept a copy, so a wrong press - or a host who joined the
// wrong room - cost an unsaved level with no way back. The editor's objects
// are already available as save strings, so the backup is written from those
// before the erase, without needing to know where the .gmd lives.

// How many backups are kept. Older ones are deleted first.
inline constexpr std::size_t kKeep = 10;

// "<level>-<stamp>.gmd", made safe for a file name: only letters, digits,
// spaces, dashes and underscores survive, runs of spaces become one dash, and
// an empty or unusable name falls back to "level". `stamp` is used verbatim
// after the same filtering, so a caller can pass "2026-12-07-1642".
std::string fileName(std::string_view levelName, std::string_view stamp);

// The level's object save strings as one level string: every object ends with
// ';' and the result is what a .gmd stores under k4. Empty input is empty.
std::string levelString(std::vector<std::string> const& objects);

// How many of `existing` backups must be deleted so at most `keep` are left.
std::size_t pruneCount(std::size_t existing, std::size_t keep = kKeep);

}  // namespace liveedit::backup
