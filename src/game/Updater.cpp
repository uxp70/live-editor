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
#include <span>

using namespace geode::prelude;

namespace liveedit::update {

namespace {

struct State {
    bool checked = false;
    bool busy = false;
    bool installed = false;
    std::string status = "not checked yet";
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
    // macOS and 32-bit Android builds come from the CI workflow and are not
    // part of the packages the relay ships, so there is nothing to install.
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

void fail(std::string message) {
    state().busy = false;
    state().status = std::move(message);
    log::warn("Live Editor update: {}", state().status);
}

void installPackage(std::string const& base, Manifest const& manifest) {
    auto& s = state();
    auto package = packageFor(manifest, platformKey());

    if (!package.valid()) {
        s.busy = false;
        s.status = "the relay has no build for this platform";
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
            fail(fmt::format("the update download failed (HTTP {})", response.code()));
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
    if (base.empty()) {
        s.checked = true;
        s.status = "no relay address set";
        return;
    }

    s.checked = true;
    s.busy = true;
    s.status = "checking for a newer build...";

    async::spawn(web::WebRequest().timeout(asp::Duration::fromSecs(15.0)).get(base + "/updates.json"),
                 [base](web::WebResponse response) {
        auto& s = state();

        if (!response.ok()) {
            s.busy = false;
            // Not marked as checked: fixing the relay address in Server setup
            // must let the next check try again.
            s.checked = false;
            // A relay from before this feature simply has no update file.
            s.status = response.code() == 404
                ? "the relay has no update information"
                : fmt::format("the update check failed (HTTP {})", response.code());
            log::info("Live Editor update: {}", s.status);
            return;
        }

        auto manifest = parseManifest(response.string().unwrapOr(std::string()));
        if (!manifest.ok) {
            s.busy = false;
            s.checked = false;
            s.status = manifest.error;
            log::warn("Live Editor update: {}", s.status);
            return;
        }

        auto current = currentVersion();
        if (!isNewer(current, manifest.version)) {
            s.busy = false;
            s.status = "up to date";
            return;
        }

        s.busy = true;
        installPackage(base, manifest);
    });
}

std::string const& status() {
    return state().status;
}

}  // namespace liveedit::update
