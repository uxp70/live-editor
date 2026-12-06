#pragma once

#include <string>

namespace liveedit::update {

// Checks GitHub for the newest release and, when it is newer than the installed
// mod, remembers it so the UI can ask the player to update. Accepting downloads
// the release's .geode, verifies its SHA-256 and replaces this mod's package;
// Geode unpacks the new build the next time the game starts.
//
// A relay's updates.json is only used when the GitHub API cannot be reached, so
// a host who keeps packages beside the relay still has a working update path.
//
// Safe to call often: the check runs once per session unless `force` is set.
void checkForUpdates(bool force = false);

// What the last check found, phrased to follow the version on the setup
// panel's footer: "up to date", "checking...", "v1.4.5 is available".
std::string const& status();

// The version waiting to be installed, once per session. Empty when there is
// nothing to ask about, the player already answered, or an install is running.
// Call from the game's main thread: the caller shows the prompt.
std::string takeUpdatePrompt();

// Downloads and installs the release offered by takeUpdatePrompt().
void installAvailable();

}  // namespace liveedit::update
