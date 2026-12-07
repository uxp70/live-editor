#include "Diagnostics.hpp"

#include <cstdio>

namespace liveedit::diag {

namespace {

// One field of a pasted report: never empty, never longer than a chat line.
std::string shown(std::string const& value, std::size_t limit = 140) {
    if (value.empty()) return "-";
    if (value.size() <= limit) return value;
    std::string out = value.substr(0, limit > 3 ? limit - 3 : 0);
    while (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xC0) == 0x80) {
        out.pop_back();
    }
    // Do not leave half a UTF-8 sequence at the cut.
    if (!out.empty()) {
        auto lead = static_cast<unsigned char>(out.back());
        if ((lead & 0x80) != 0 && (lead & 0xC0) != 0xC0) out.pop_back();
    }
    out += "...";
    return out;
}

std::string seconds(float value) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.2f s", static_cast<double>(value));
    return buffer;
}

std::string millis(float value) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.1f ms", static_cast<double>(value));
    return buffer;
}

std::string whole(int value) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%d", value);
    return buffer;
}

}  // namespace

std::string report(Facts const& facts) {
    std::string out = "Live Editor ";
    out += shown(facts.version, 24);
    out += " session report\n";

    out += "platform: " + shown(facts.platform, 48);
    if (!facts.gdVersion.empty()) out += " (GD " + shown(facts.gdVersion, 24) + ")";
    out += "\n";

    out += "relay: " + shown(facts.relay, 96) + "\n";

    out += "state: " + shown(facts.state, 48);
    if (!facts.code.empty()) {
        out += " " + shown(facts.code, 8);
        if (!facts.roomTitle.empty()) out += " \"" + shown(facts.roomTitle, 40) + "\"";
        out += " - " + whole(facts.members) + (facts.members == 1 ? " player" : " players");
        out += facts.host ? " (you are the host)" : " (you are a guest)";
    }
    out += "\n";

    out += "objects: " + whole(facts.objects) + " tracked, " + whole(facts.outbox) +
           " outbox, " + whole(facts.deferred) + " deferred, " + whole(facts.claims) +
           " edit claims\n";

    out += "sync: poll " + seconds(facts.pollSeconds) + ", deep scan " + millis(facts.scanMs) +
           " (p95 " + millis(facts.scanP95Ms) + ")\n";

    out += "update: " + shown(facts.updateStatus, 120) + "\n";
    out += "status: " + shown(facts.status, 120) + "\n";
    out += "last error: " + shown(facts.error, 160) + "\n";
    return out;
}

}  // namespace liveedit::diag
