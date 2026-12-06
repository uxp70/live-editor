#pragma once

#include <string>

namespace liveedit::update {

// Checks GitHub for the newest release and, when it is newer than the installed
// mod, remembers it so the UI can ask the player to update. Accepting downloads
// the release's .geode, verifies its SHA-256 and replaces this mod's package;
// Geode unpacks the new build the next time the game starts.
//
// The check does not depend on one route: the GitHub API is tried first, then a
// relay's updates.json when the player has one, and finally GitHub's releases
// Atom feed, which is not limited like the API. A refused API call (GitHub's
// unauthenticated allowance, HTTP 403/429) therefore still finds new builds.
//
// Safe to call often: the check runs once per session unless `force` is set.
void checkForUpdates(bool force = false);

// Checks whatever the "auto-update" setting says, because the player just asked
// for it from Server setup. The result is left in status() for that panel.
void checkForUpdatesNow();

// True while a check or download is running, so a panel can wait for the answer.
bool busy();

// What the last check found, phrased to follow the version on the setup
// panel's footer: "up to date", "checking...", "v1.4.5 is available".
std::string const& status();

// The version a check found and is offering to install, or empty. The editor's
// update button shows its badge from this.
std::string const& availableVersion();

// The version waiting to be installed, once per session. Empty when there is
// nothing to ask about, the player already answered, or an install is running.
// Call from the game's main thread: the caller shows the prompt.
std::string takeUpdatePrompt();

// Downloads and installs the release offered by takeUpdatePrompt().
void installAvailable();

}  // namespace liveedit::update
