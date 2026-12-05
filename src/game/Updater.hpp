#pragma once

#include <string>

namespace liveedit::update {

// Checks the relay for a newer build and, when there is one, downloads it,
// verifies its SHA-256 and replaces this mod's .geode file in place. Geode
// unpacks the new package the next time the game starts.
//
// The relay already has to be reachable for the mod to be useful, and it ships
// next to the packages, so it doubles as the update source: whoever hosts the
// room updates their dist/ folder once and every player's client picks it up.
//
// Safe to call often: the check runs once per session unless `force` is set.
void checkForUpdates(bool force = false);

// What the last check found, phrased to follow the version on the setup
// panel's footer: "up to date", "checking for a newer build...",
// "the update check failed (HTTP 404)".
std::string const& status();

}  // namespace liveedit::update
