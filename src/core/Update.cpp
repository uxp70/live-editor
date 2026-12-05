#include "Update.hpp"

#include "Json.hpp"

#include <algorithm>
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
