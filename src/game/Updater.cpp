#include "Updater.hpp"

#include <Geode/Geode.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/utils/crypto.hpp>
#include <Geode/utils/file.hpp>
#include <Geode/utils/web.hpp>

#include "../core/Net.hpp"
#include "../core/Update.hpp"

#include <asp/fs.hpp>

#include <algorithm>
#include <cctype>
#include <functional>
#include <span>

using namespace geode::prelude;

namespace liveedit::update {

namespace {

// The public releases are the canonical update source: no relay has to be
// running, and every install checks the same place.
constexpr char const* kReleaseEndpoint =
    "https://api.github.com/repos/uxp70/live-editor/releases/latest";

// The same releases as an Atom feed, which GitHub serves without the REST API's
// per-IP limit. It lists no assets, so the packages are addressed by their
// published names and verified with the `.sha256` file beside each one.
constexpr char const* kFeedEndpoint =
    "https://github.com/uxp70/live-editor/releases.atom";
constexpr char const* kDownloadBase =
    "https://github.com/uxp70/live-editor/releases/download";

struct State {
    bool checked = false;
    bool busy = false;
    bool installed = false;
    bool prompted = false;
    // One check walks a chain of sources (GitHub API, relay, release feed).
    // These keep it from going round in circles when every one of them fails.
    bool relayTried = false;
    bool feedTried = false;
    // A check the player started from Server setup reports into that panel, so
    // it does not also pop the overlay's prompt.
    bool quiet = false;
    std::string status = "not checked yet";
    std::string availableVersion;
    std::string availableBase;
    Manifest pending;
};

State& state() {
    static State instance;
    return instance;
}

std::string platformKey() {
#if defined(GEODE_IS_WINDOWS)
    return "windows";
#elif defined(GEODE_IS_ANDROID64)
    return "android64";
#else
    // macOS and 32-bit Android builds are not part of the release packages, so
    // there is nothing to download.
    return std::string();
#endif
}

std::string currentVersion() {
    auto* mod = Mod::get();
    return mod ? mod->getVersion().toNonVString(false) : std::string();
}

bool sameDigest(std::string digest, std::string expected) {
    auto lower = [](std::string value) {
        std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });
        return value;
    };
    return lower(std::move(digest)) == lower(std::move(expected));
}

// An answer from the network is either an HTTP status or, when nothing answered
// at all, a transport error number that should never reach the player raw.
std::string httpFailure(int code) {
    return code <= 0 ? relayUnreachable(code)
                     : fmt::format("the update check failed (HTTP {})", code);
}

void fail(std::string message) {
    state().busy = false;
    state().status = std::move(message);
    log::warn("Live Editor update: {}", state().status);
}

// A check the player started from a button has no panel to report into, so its
// answer is shown as a notification. The automatic check stays quiet and keeps
// its result on the setup panel's footer and the editor button's badge.
void announceQuiet(std::string const& text, NotificationIcon icon) {
    auto& s = state();
    if (!s.quiet) return;
    s.quiet = false;
    Notification::create(fmt::format("Live Editor: {}", text), icon)->show();
}

// A newer release was found. Only offer it when this platform has a package
// with a checksum: asking and then failing would be worse than saying so.
void offer(std::string base, Manifest const& manifest) {
    auto& s = state();
    // Read here, then announced on the way out of every branch.
    bool quiet = s.quiet;
    s.busy = false;

    auto package = packageFor(manifest, platformKey());
    if (!package.valid()) {
        s.status = fmt::format("v{} is available - install it by hand", manifest.version);
        log::info("Live Editor update: {}", s.status);
        announceQuiet(s.status, NotificationIcon::Info);
        return;
    }
    if (package.sha256.empty()) {
        s.status = fmt::format("v{} is available but has no checksum", manifest.version);
        log::warn("Live Editor update: {}", s.status);
        announceQuiet(s.status, NotificationIcon::Warning);
        return;
    }

    if (s.availableVersion != manifest.version) s.prompted = quiet;
    s.availableVersion = manifest.version;
    s.availableBase = std::move(base);
    s.pending = manifest;
    s.status = fmt::format("v{} is available", manifest.version);
    log::info("Live Editor update: {}", s.status);
    announceQuiet(s.status, NotificationIcon::Info);
}

void checkRelay(std::string base);
void checkFeed(std::string const& relayBase);

// Some release assets have no digest in GitHub's API answer (older uploads, or
// a proxy that drops the field). Every package still publishes its hash in the
// `.sha256` file beside it, so read that rather than dropping the update
// without a word.
void fetchChecksum(Manifest manifest, std::string sidecar, std::function<void(Manifest)> done) {
    async::spawn(web::WebRequest().timeout(asp::Duration::fromSecs(15.0)).get(sidecar),
                 [manifest = std::move(manifest), sidecar, done = std::move(done)](
                     web::WebResponse response) mutable {
        auto hash = response.ok() ? parseChecksum(response.string().unwrapOr(std::string()))
                                  : std::string();
        if (hash.empty()) {
            log::warn("Live Editor update: no checksum at {}", sidecar);
        } else {
            auto platform = platformKey();
            if (platform == "windows") manifest.windows.sha256 = hash;
            else if (platform == "android64") manifest.android64.sha256 = hash;
        }
        done(std::move(manifest));
    });
}

// Every route failed: report it and leave the check retryable next session.
void giveUp(std::string message) {
    auto& s = state();
    s.busy = false;
    s.checked = false;
    s.status = std::move(message);
    log::warn("Live Editor update: {}", s.status);
    announceQuiet(s.status, NotificationIcon::Warning);
}

// The GitHub API refused this call for a reason that may not affect the other
// routes (usually the unauthenticated rate limit), so try the next source.
// A relay the player keeps beside them is tried first; otherwise the release
// feed, which needs no relay at all.
void tryNextSource(std::string const& relayBase, std::string message) {
    auto& s = state();
    if (!relayBase.empty() && !s.relayTried) {
        checkRelay(relayBase);
        return;
    }
    if (!s.feedTried) {
        log::info("Live Editor update: {} - trying the release feed", message);
        checkFeed(relayBase);
        return;
    }
    giveUp(std::move(message));
}

void checkGithub(std::string const& relayBase) {
    auto request = web::WebRequest().timeout(asp::Duration::fromSecs(15.0));
    request.header("Accept", "application/vnd.github+json");
    request.header("User-Agent", "live-editor-mod");

    async::spawn(request.get(kReleaseEndpoint),
                 [relayBase](web::WebResponse response) {
        auto& s = state();

        if (!response.ok()) {
            // 403 and 429 are what GitHub sends when this IP has used up its
            // unauthenticated API allowance. Nothing is wrong with the release,
            // only with this route, so the check keeps going instead of ending
            // the session with "failed".
            if (response.code() == 403 || response.code() == 429) {
                s.status = "GitHub is rate limiting - checking the release feed...";
                log::info("Live Editor update: GitHub HTTP {} - using the release feed",
                          response.code());
                checkFeed(relayBase);
                return;
            }
            tryNextSource(relayBase, httpFailure(response.code()));
            return;
        }

        auto manifest = parseRelease(response.string().unwrapOr(std::string()));
        if (!manifest.ok) {
            tryNextSource(relayBase, manifest.error);
            return;
        }

        if (!isNewer(currentVersion(), manifest.version)) {
            s.busy = false;
            s.status = "up to date";
            s.availableVersion.clear();
            s.pending = {};
            announceQuiet(s.status, NotificationIcon::Success);
            return;
        }

        auto const& package = packageFor(manifest, platformKey());
        if (package.valid() && package.sha256.empty() && !package.url.empty()) {
            s.status = fmt::format("v{} is available - reading its checksum...", manifest.version);
            log::info("Live Editor update: {}", s.status);
            auto sidecar = package.url + ".sha256";
            fetchChecksum(manifest, sidecar, [](Manifest filled) { offer(std::string(), filled); });
            return;
        }

        offer(std::string(), manifest);
    });
}

// The relay manifest is the older update path and the fallback when GitHub
// cannot be reached. A relay from before the feature simply has no file.
void checkRelay(std::string base) {
    auto& s = state();
    s.relayTried = true;

    async::spawn(web::WebRequest().timeout(asp::Duration::fromSecs(15.0)).get(base + "/updates.json"),
                 [base](web::WebResponse response) {
        auto& s = state();

        if (!response.ok()) {
            tryNextSource(base, response.code() == 404
                ? "the update check found no update information"
                : httpFailure(response.code()));
            return;
        }

        auto manifest = parseManifest(response.string().unwrapOr(std::string()));
        if (!manifest.ok) {
            tryNextSource(base, manifest.error);
            return;
        }

        if (!isNewer(currentVersion(), manifest.version)) {
            s.busy = false;
            s.status = "up to date";
            s.availableVersion.clear();
            s.pending = {};
            announceQuiet(s.status, NotificationIcon::Success);
            return;
        }

        offer(base, manifest);
    });
}

// The release feed needs no API allowance, which is what keeps the check
// working when GitHub has rate limited this IP. It names the newest release but
// no assets, so packages are addressed by their published names and their hash
// is read from the `.sha256` file next to each one.
void checkFeed(std::string const& relayBase) {
    auto& s = state();
    s.feedTried = true;

    auto request = web::WebRequest().timeout(asp::Duration::fromSecs(15.0));
    request.header("Accept", "application/atom+xml");

    async::spawn(request.get(kFeedEndpoint), [relayBase](web::WebResponse response) {
        auto& s = state();

        if (!response.ok()) {
            tryNextSource(relayBase, httpFailure(response.code()));
            return;
        }

        auto manifest = parseAtomFeed(response.string().unwrapOr(std::string()), kDownloadBase);
        if (!manifest.ok) {
            tryNextSource(relayBase, manifest.error);
            return;
        }

        if (!isNewer(currentVersion(), manifest.version)) {
            s.busy = false;
            s.status = "up to date";
            s.availableVersion.clear();
            s.pending = {};
            announceQuiet(s.status, NotificationIcon::Success);
            return;
        }

        auto const& package = packageFor(manifest, platformKey());
        if (!package.valid()) {
            // This platform ships no package: the offer says to install by hand.
            offer(std::string(), manifest);
            return;
        }

        auto sidecar = package.url + ".sha256";
        s.status = fmt::format("v{} is available - reading its checksum...", manifest.version);
        log::info("Live Editor update: {} ({})", s.status, sidecar);
        fetchChecksum(manifest, sidecar, [](Manifest filled) { offer(std::string(), filled); });
    });
}

void installPackage(std::string const& base, Manifest const& manifest) {
    auto& s = state();
    auto package = packageFor(manifest, platformKey());

    if (!package.valid()) {
        s.busy = false;
        s.status = "the release has no build for this platform";
        log::info("Live Editor update: {}", s.status);
        return;
    }

    // Never replace the running mod with bytes nobody can vouch for. Every
    // manifest the build writes carries a hash; one without it is not trusted.
    if (package.sha256.empty()) {
        s.busy = false;
        s.status = "no checksum for this platform";
        log::warn("Live Editor update: {}", s.status);
        return;
    }

    auto url = resolveUrl(base, package.url);
    auto version = manifest.version;
    s.status = fmt::format("downloading v{}...", version);
    log::info("Live Editor update: downloading v{} from {}", version, url);

    async::spawn(web::WebRequest().timeout(asp::Duration::fromSecs(180.0)).get(url),
                 [package = std::move(package), version = std::move(version)](web::WebResponse response) {
        auto& s = state();

        if (!response.ok()) {
            fail(response.code() <= 0
                ? relayUnreachable(response.code())
                : fmt::format("the update download failed (HTTP {})", response.code()));
            return;
        }

        auto data = std::move(response).data();
        if (data.empty()) {
            fail("the update download was empty");
            return;
        }
        if (package.size > 0 && static_cast<long long>(data.size()) != package.size) {
            fail("the update download was incomplete");
            return;
        }

        auto digest = geode::sha256(std::span<std::uint8_t const>(data.data(), data.size())).toString();
        if (!sameDigest(digest, package.sha256)) {
            fail("the update did not match its checksum, so it was not installed");
            return;
        }

        auto* mod = Mod::get();
        if (!mod) return;

        // Overwriting the running .geode is what an update means: Geode reads
        // this package at startup and unpacks it again when its timestamp has
        // changed, so the new build is what loads next launch.
        //
        // It is written beside the package, read back and hashed, and only then
        // renamed over it. Geode's "safe" writer deliberately falls back to a
        // plain write on Android, and a half-written .geode is a mod that
        // cannot be loaded at all - so this cannot be left to the writer.
        auto target = mod->getMetadata().getPath();
        asp::fs::Path staged = target;
        staged += ".update";

        if (!file::writeBinary(staged, data).isOk()) {
            (void)asp::fs::remove(staged);
            fail("could not write next to the mod");
            return;
        }

        auto onDisk = geode::sha256File(staged);
        if (!onDisk.isOk() || !sameDigest(onDisk.unwrap().toString(), package.sha256)) {
            (void)asp::fs::remove(staged);
            fail("the written update failed its checksum");
            return;
        }

        if (asp::fs::rename(staged, target).isOk()) {
            s.busy = false;
            s.installed = true;
            s.status = fmt::format("downloaded v{} - restart to apply it", version);
            Notification::create(
                fmt::format("Live Editor updated to v{} - restart Geometry Dash", version),
                NotificationIcon::Success)->show();
            log::info("Live Editor update: installed v{}", version);
            return;
        }
        (void)asp::fs::remove(staged);

        // Some platforms keep the package open while the game runs. Keep the
        // verified download so the player can install it themselves.
        auto folder = mod->getSaveDir() / "updates";
        (void)file::createDirectoryAll(folder);
        auto fallback = folder / fmt::format("live-editor-v{}.geode", version);
        if (file::writeBinarySafe(fallback, data).isOk()) {
            s.busy = false;
            s.status = fmt::format("saved v{} - see the updates folder", version);
            (void)file::openFolder(folder);
            Notification::create(
                fmt::format("Update v{} downloaded - drag it into geode/mods", version),
                NotificationIcon::Info)->show();
            log::info("Live Editor update: saved v{} for manual install", version);
            return;
        }

        fail("could not save the update");
    });
}

}  // namespace

void checkForUpdates(bool force) {
    auto& s = state();
    if (s.busy || s.installed) return;
    if (s.checked && !force) return;

    auto* mod = Mod::get();
    if (!mod) return;

    // A player can keep exactly the version they installed; the setup panel
    // then says so instead of claiming nothing was ever checked.
    if (!mod->getSettingValue<bool>("auto-update")) {
        s.checked = true;
        s.status = "automatic updates are off";
        return;
    }

    auto base = normaliseRelayUrl(mod->getSettingValue<std::string>("server-url"));

    s.checked = true;
    s.busy = true;
    s.relayTried = false;
    s.feedTried = false;
    s.quiet = false;
    s.status = "checking for a newer build...";

    checkGithub(base);
}

void checkForUpdatesNow() {
    auto& s = state();
    if (s.busy || s.installed) return;
    if (!Mod::get()) return;

    auto base = normaliseRelayUrl(Mod::get()->getSettingValue<std::string>("server-url"));

    s.checked = true;
    s.busy = true;
    s.relayTried = false;
    s.feedTried = false;
    // The panel that asked reports the answer itself, so no popup for this one.
    s.quiet = true;
    s.prompted = true;
    s.status = "checking for a newer build...";

    checkGithub(base);
}

std::string takeUpdatePrompt() {
    auto& s = state();
    if (s.availableVersion.empty() || s.prompted || s.busy || s.installed) return {};
    s.prompted = true;
    return s.availableVersion;
}

void installAvailable() {
    auto& s = state();
    if (s.busy || s.installed || !s.pending.ok || s.availableVersion.empty()) return;

    s.busy = true;
    auto manifest = s.pending;
    auto base = s.availableBase;
    s.pending = {};
    s.availableVersion.clear();
    s.availableBase.clear();

    installPackage(base, manifest);
}

bool busy() {
    return state().busy;
}

std::string const& status() {
    return state().status;
}

std::string const& availableVersion() {
    return state().availableVersion;
}

}  // namespace liveedit::update
