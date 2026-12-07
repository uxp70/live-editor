#pragma once

#include <string>

namespace liveedit::diag {

// A session report the player can copy into a chat.
//
// Every bug in this mod so far has been diagnosed from a screenshot and a
// guess, because the game gives the maintainer nothing else: no version, no
// relay address, no numbers. This turns the session's own state into a short
// block of text that can be pasted into a message, with no token, no password
// and no level content in it - only facts that are already visible in the
// mod's own panels.

struct Facts {
    std::string version;
    std::string platform;
    std::string gdVersion;
    std::string relay;
    std::string state;
    std::string code;
    std::string roomTitle;
    bool host = false;
    int members = 0;
    int objects = 0;
    int outbox = 0;
    int deferred = 0;
    int claims = 0;
    // How long a poll is holding open, and how long a deep scan takes.
    float pollSeconds = 0.f;
    float scanMs = 0.f;
    float scanP95Ms = 0.f;
    std::string updateStatus;
    std::string status;
    std::string error;
};

// The report, one fact per line. Missing values print as "-" instead of a
// blank, so a pasted report never has a line someone has to guess about.
std::string report(Facts const& facts);

}  // namespace liveedit::diag
