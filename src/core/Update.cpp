#include "Update.hpp"

#include "Json.hpp"

#include <algorithm>
#include <cctype>
#include <utility>
#include <vector>

namespace liveedit::update {

namespace {

std::string readString(Json const& object, char const* key) {
    auto const* value = object.find(key);
    if (!value || !value->isString()) return {};
    return value->asString();
}

// "v1.4.0-beta.2 build" -> {1, 4, 0}
std::vector<long long> versionParts(std::string_view text) {
    size_t i = 0;
    while (i < text.size() && (text[i] == ' ' || text[i] == '\t')) ++i;
    if (i < text.size() && (text[i] == 'v' || text[i] == 'V')) ++i;

    std::vector<long long> parts;
    long long value = 0;
    bool digits = false;

    for (; i < text.size(); ++i) {
        char c = text[i];
        if (c >= '0' && c <= '9') {
            // A ridiculously long number must not overflow into a wrong answer.
            if (value < 100000000LL) value = value * 10 + (c - '0');
            digits = true;
        } else if (c == '.') {
            parts.push_back(digits ? value : 0);
            value = 0;
            digits = false;
        } else {
            break;
        }
    }
    parts.push_back(digits ? value : 0);

    // "1.4" and "1.4.0" are the same release.
    while (parts.size() > 1 && parts.back() == 0) parts.pop_back();
    return parts;
}

Package readPackage(Json const& files, char const* key) {
    auto const* entry = files.find(key);
    if (!entry || !entry->isObject()) return {};

    Package package;
    package.url = readString(*entry, "url");
    package.sha256 = readString(*entry, "sha256");
    if (auto const* size = entry->find("size"); size && size->isNumber()) {
        package.size = size->asInt();
    }
    return package;
}

std::string platformFromAssetName(std::string name) {
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });

    auto const geode = std::string_view(".geode");
    if (name.size() < geode.size()
        || name.compare(name.size() - geode.size(), geode.size(), geode) != 0) {
        return {};
    }
    if (name.find("windows") != std::string::npos) return "windows";
    if (name.find("android64") != std::string::npos) return "android64";
    return {};
}

// GitHub reports an asset's hash as "sha256:<hex>".
std::string digestHex(std::string digest) {
    constexpr std::string_view prefix = "sha256:";
    if (digest.size() > prefix.size()
        && digest.compare(0, prefix.size(), prefix) == 0) {
        return digest.substr(prefix.size());
    }
    return {};
}

std::string trimCopy(std::string_view text) {
    size_t first = 0;
    size_t last = text.size();
    while (first < last && (text[first] == ' ' || text[first] == '\t'
                            || text[first] == '\r' || text[first] == '\n')) {
        ++first;
    }
    while (last > first && (text[last - 1] == ' ' || text[last - 1] == '\t'
                            || text[last - 1] == '\r' || text[last - 1] == '\n')) {
        --last;
    }
    return std::string(text.substr(first, last - first));
}

// The text inside the first `open`/`close` pair at or after `from`.
std::string between(std::string_view text, std::string_view open, std::string_view close,
                    size_t from = 0) {
    auto start = text.find(open, from);
    if (start == std::string_view::npos) return {};
    start += open.size();
    auto end = text.find(close, start);
    if (end == std::string_view::npos) return {};
    return std::string(text.substr(start, end - start));
}

std::string lowerCopy(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

bool isSha256(std::string const& text) {
    return text.size() == 64
        && std::all_of(text.begin(), text.end(), [](unsigned char c) {
               return std::isxdigit(c) != 0;
           });
}

}  // namespace

Manifest parseManifest(std::string_view json) {
    Manifest manifest;

    auto parsed = Json::parse(json);
    if (!parsed || !parsed->isObject()) {
        manifest.error = "the relay's update file is not JSON";
        return manifest;
    }

    manifest.version = readString(*parsed, "latest");
    if (manifest.version.empty()) manifest.version = readString(*parsed, "version");
    // Everything else reports versions without the tag; "v1.5.0" and "1.5.0"
    // are the same release and must not end up displayed as "vv1.5.0".
    if (!manifest.version.empty()
        && (manifest.version.front() == 'v' || manifest.version.front() == 'V')) {
        manifest.version.erase(manifest.version.begin());
    }

    Json const* files = parsed->find("files");
    if (!files || !files->isObject()) files = &*parsed;

    manifest.windows = readPackage(*files, "windows");
    if (!manifest.windows.valid()) manifest.windows = readPackage(*files, "win");

    manifest.android64 = readPackage(*files, "android64");
    if (!manifest.android64.valid()) manifest.android64 = readPackage(*files, "android");

    if (manifest.version.empty()) {
        manifest.error = "the relay's update file has no version";
        return manifest;
    }

    manifest.ok = true;
    return manifest;
}

Manifest parseRelease(std::string_view json) {
    Manifest manifest;

    auto parsed = Json::parse(json);
    if (!parsed || !parsed->isObject()) {
        manifest.error = "the GitHub release is not JSON";
        return manifest;
    }

    manifest.version = readString(*parsed, "tag_name");
    if (manifest.version.empty()) manifest.version = readString(*parsed, "name");
    if (!manifest.version.empty()
        && (manifest.version.front() == 'v' || manifest.version.front() == 'V')) {
        manifest.version.erase(manifest.version.begin());
    }

    auto const* assets = parsed->find("assets");
    if (!assets || !assets->isArray()) {
        manifest.error = "the GitHub release lists no files";
        return manifest;
    }

    for (auto const& asset : assets->items()) {
        if (!asset.isObject()) continue;

        auto name = readString(asset, "name");
        auto platform = platformFromAssetName(name);
        if (platform.empty()) continue;

        Package package;
        package.url = readString(asset, "browser_download_url");
        if (package.url.empty()) package.url = readString(asset, "url");
        if (auto const* size = asset.find("size"); size && size->isNumber()) {
            package.size = size->asInt();
        }
        package.sha256 = digestHex(readString(asset, "digest"));
        if (!package.valid()) continue;

        auto& target = platform == "windows" ? manifest.windows : manifest.android64;
        // First match wins, so a release with several builds never mixes them.
        if (!target.valid()) target = std::move(package);
    }

    if (manifest.version.empty()) {
        manifest.error = "the GitHub release has no version";
        return manifest;
    }

    manifest.ok = true;
    return manifest;
}

std::string releaseAssetName(std::string const& platform) {
    if (platform == "windows") return "buffy.live-editor-windows-x64.geode";
    if (platform == "android64") return "buffy.live-editor-android64.geode";
    return {};
}

Manifest parseAtomFeed(std::string_view xml, std::string_view downloadBase) {
    Manifest manifest;

    // The feed is a list of releases, newest first. Only the first entry is
    // read: it is the current release, which is what an update check wants.
    auto entry = xml.find("<entry");
    if (entry == std::string_view::npos) {
        manifest.error = "the release feed lists no releases";
        return manifest;
    }

    // The id ends in the tag (`tag:github.com,2008:Repository/1234/v1.4.5`),
    // which stays right even when the release's title is a sentence.
    auto id = trimCopy(between(xml, "<id>", "</id>", entry));
    auto slash = id.find_last_of('/');
    auto tag = slash == std::string::npos ? std::string() : id.substr(slash + 1);
    tag = trimCopy(tag);

    // A title like "Live Editor v1.5.0" is the fallback when the id is odd, so
    // only a v followed by a digit counts - not every v in the sentence.
    if (tag.empty()) {
        auto title = trimCopy(between(xml, "<title>", "</title>", entry));
        for (size_t i = 0; i + 1 < title.size(); ++i) {
            if ((title[i] == 'v' || title[i] == 'V')
                && std::isdigit(static_cast<unsigned char>(title[i + 1]))) {
                tag = trimCopy(std::string_view(title).substr(i));
                break;
            }
        }
    }

    if (tag.empty()) {
        manifest.error = "the release feed has no version";
        return manifest;
    }

    manifest.version = tag;
    if (manifest.version.front() == 'v' || manifest.version.front() == 'V') {
        manifest.version.erase(manifest.version.begin());
    }
    if (manifest.version.empty() || !std::isdigit(static_cast<unsigned char>(manifest.version.front()))) {
        manifest.error = "the release feed has no version";
        return manifest;
    }

    auto base = std::string(downloadBase);
    while (!base.empty() && base.back() == '/') base.pop_back();

    auto add = [&](std::string const& platform, Package& target) {
        auto name = releaseAssetName(platform);
        if (name.empty()) return;
        target.url = base + "/" + tag + "/" + name;
    };
    add("windows", manifest.windows);
    add("android64", manifest.android64);

    manifest.ok = true;
    return manifest;
}

std::string parseChecksum(std::string_view text) {
    // Sidecars are written as "<hex>" or "<hex>  <file>"; take the first
    // whitespace-separated word and only accept a complete SHA-256.
    size_t i = 0;
    while (i < text.size() && std::isspace(static_cast<unsigned char>(text[i]))) ++i;
    size_t start = i;
    while (i < text.size() && !std::isspace(static_cast<unsigned char>(text[i]))) ++i;

    auto word = lowerCopy(std::string(text.substr(start, i - start)));
    return isSha256(word) ? word : std::string();
}

int compareVersions(std::string_view a, std::string_view b) {
    auto left = versionParts(a);
    auto right = versionParts(b);

    size_t count = std::max(left.size(), right.size());
    for (size_t i = 0; i < count; ++i) {
        long long l = i < left.size() ? left[i] : 0;
        long long r = i < right.size() ? right[i] : 0;
        if (l < r) return -1;
        if (l > r) return 1;
    }
    return 0;
}

bool isNewer(std::string_view current, std::string_view candidate) {
    return compareVersions(candidate, current) > 0;
}

std::string resolveUrl(std::string const& base, std::string const& path) {
    if (path.rfind("http://", 0) == 0 || path.rfind("https://", 0) == 0) return path;

    std::string root = base;
    while (!root.empty() && root.back() == '/') root.pop_back();

    std::string tail = path;
    while (!tail.empty() && tail.front() == '/') tail.erase(tail.begin());

    if (tail.empty()) return root;
    return root + "/" + tail;
}

Package const& packageFor(Manifest const& manifest, std::string const& platform) {
    if (platform == "windows") return manifest.windows;
    if (platform == "android64") return manifest.android64;

    static Package const none;
    return none;
}

}  // namespace liveedit::update
