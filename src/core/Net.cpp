#include "Net.hpp"

#include <algorithm>
#include <cctype>

namespace liveedit {

namespace {

bool isSpace(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

// Chat apps and clipboard managers love decorating an address with quotes or
// angle brackets; none of that belongs in a URL.
bool isWrapper(char c) {
    return c == '"' || c == '\'' || c == '<' || c == '>';
}

}  // namespace

std::string normaliseRelayUrl(std::string raw) {
    while (!raw.empty() && isSpace(raw.front())) raw.erase(raw.begin());
    while (!raw.empty() && (isSpace(raw.back()) || raw.back() == '/')) raw.pop_back();

    while (!raw.empty() && isWrapper(raw.front())) raw.erase(raw.begin());
    while (!raw.empty() && isWrapper(raw.back())) raw.pop_back();

    if (raw.empty()) return {};

    std::string scheme = "http";
    if (auto pos = raw.find("://"); pos != std::string::npos) {
        scheme = lower(raw.substr(0, pos));
        raw.erase(0, pos + 3);
    }

    // Split off a path so the port check below can look at the host alone.
    std::string path;
    if (auto slash = raw.find('/'); slash != std::string::npos) {
        path = raw.substr(slash);
        raw.erase(slash);
        if (path == "/" || path.rfind("/api", 0) == 0) path.clear();
        while (!path.empty() && path.back() == '/') path.pop_back();
    }

    // "user:pass@host" -> "host"; the relay needs no credentials.
    if (auto at = raw.rfind('@'); at != std::string::npos) raw.erase(0, at + 1);

    if (raw.empty()) return {};

    bool bracketed = raw.front() == '[';
    bool hasPort = bracketed ? raw.find("]:") != std::string::npos : raw.find(':') != std::string::npos;
    if (!hasPort && scheme == "http") {
        raw += ':';
        raw += std::to_string(kDefaultRelayPort);
    }

    return scheme + "://" + raw + path;
}

std::string relayUnreachable(int code) {
    // The transport gives the same number with either sign depending on the
    // platform; both mean the same failure.
    int error = code < 0 ? -code : code;
    switch (error) {
        case 3:
            return "That relay address is not valid.";
        case 6:
            // A free tunnel address dies with the tunnel or the relay, and the
            // saved one is then a name no DNS server knows. Point at the one
            // place that has the current address.
            return "Relay address not found. Copy the address it prints now.";
        case 7:
            return "The relay refused the connection. Is Start Relay open?";
        case 28:
            return "The relay did not answer in time. Try again.";
        case 35:
        case 51:
        case 53:
        case 54:
        case 58:
        case 60:
            return "The relay's secure connection failed. Check the address.";
        case 52:
            return "The relay closed the connection without an answer.";
        case 56:
            return "The connection to the relay broke. Try again.";
        default:
            return "Could not reach the relay. Check the server address.";
    }
}

}  // namespace liveedit
