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

// Parses one release from the GitHub REST API (`/releases/latest`):
//
//   {
//     "tag_name": "v1.4.5",
//     "assets": [
//       { "name": "buffy.live-editor-windows-x64.geode",
//         "browser_download_url": "https://github.com/.../....geode",
//         "size": 442382, "digest": "sha256:..." }
//     ]
//   }
//
// The first `.geode` whose name says windows or android64 becomes that
// platform's package; everything else (the host zip, `.sha256` sidecars) is
// ignored. The digest is what the download is checked against.
Manifest parseRelease(std::string_view json);

// The file every build of this mod publishes for a platform ("windows",
// "android64"), or an empty string for a platform that ships no package.
// Release URLs are built from these names, so they are the one place the
// asset naming lives.
std::string releaseAssetName(std::string const& platform);

// Parses GitHub's releases Atom feed (`.../releases.atom`) into a manifest for
// the newest release. This is the fallback when the REST API is rate limited:
// the feed has no such limit, but it lists no assets either, so each package's
// URL is built from `downloadBase` (the repository's `/releases/download`) and
// the tag, and its SHA-256 comes from the asset's `.sha256` sidecar file.
Manifest parseAtomFeed(std::string_view xml, std::string_view downloadBase);

// Reads an asset's `.sha256` sidecar (`<hex>` or `<hex>  <name>`). Returns the
// lowercase hex, or an empty string when the text holds no SHA-256.
std::string parseChecksum(std::string_view text);

// Compares dotted numeric versions: "1.10.0" is newer than "1.9.9", "v1.4" and
// "1.4.0" are the same, and a pre-release suffix is ignored.
int compareVersions(std::string_view a, std::string_view b);

bool isNewer(std::string_view current, std::string_view candidate);

// Joins a relay base URL with the (possibly absolute) URL from a manifest.
std::string resolveUrl(std::string const& base, std::string const& path);

// The build for "windows" or "android64"; an empty package for anything else.
Package const& packageFor(Manifest const& manifest, std::string const& platform);

}  // namespace liveedit::update
