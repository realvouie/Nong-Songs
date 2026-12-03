#pragma once

#include <string>

namespace nong {

inline constexpr char const* JUKEBOX_ID = "fleym.nongd";
inline constexpr char const* GITHUB_REPO = "realvouie/Nong-Songs";

// True while Jukebox is installed and running. Nong Songs then goes dormant: every hook
// passes straight through and the song button is hidden, so the two mods never fight.
// When Jukebox is removed or disabled, Nong Songs is automatically active again.
bool isDormant();

// "v1.2.3" for the running mod.
std::string currentVersionString();

// The part of changelog.md for one version ("v1.1.0"), or the whole file if `version` is empty.
std::string changelogFor(std::string const& version);

// Shows the changelog in a popup (newest versions first).
void showChangelog();

// Called once per session from the main menu.
void runStartupChecks();

}  // namespace nong
