#pragma once

#include <string>
#include <string_view>

namespace liveedit::update {

// One downloadable build from the relay's updates.json.
struct Package {
    std::string url;
    std::string sha256;
    long long size = 0;

    bool valid() const { return !url.empty(); }
};

// The relay's update manifest:
//
//   {
//     "latest": "1.4.0",
//     "files": {
//       "windows":   { "url": "/download/....geode", "sha256": "...", "size": 428930 },
//       "android64": { "url": "/download/....geode", "sha256": "...", "size": 407070 }
//     }
//   }
//
// Only "latest" is required. Parsing is deliberately forgiving: a hand-written
// manifest, an older relay, or a newer platform name must never crash the game
// or look like a broken update.
struct Manifest {
    bool ok = false;
    std::string error;
    std::string version;  // without the leading "v"
    Package windows;
    Package android64;
};

Manifest parseManifest(std::string_view json);

// Compares dotted numeric versions: "1.10.0" is newer than "1.9.9", "v1.4" and
// "1.4.0" are the same, and a pre-release suffix is ignored.
int compareVersions(std::string_view a, std::string_view b);

bool isNewer(std::string_view current, std::string_view candidate);

// Joins a relay base URL with the (possibly absolute) URL from a manifest.
std::string resolveUrl(std::string const& base, std::string const& path);

// The build for "windows" or "android64"; an empty package for anything else.
Package const& packageFor(Manifest const& manifest, std::string const& platform);

}  // namespace liveedit::update
