#pragma once

#include <string>

namespace liveedit {

// The relay's default port. Kept here so the mod, the docs and the tests all
// agree on one number.
inline constexpr int kDefaultRelayPort = 3004;

// Turns whatever a player types or pastes into a base URL the transport can
// use. Ports, schemes and stray characters are the three things people get
// wrong when they are told to "enter the server address", so this accepts all
// the shapes people actually produce:
//
//   "192.168.1.20"                     -> "http://192.168.1.20:3004"
//   "192.168.1.20:3004"                -> "http://192.168.1.20:3004"
//   "http://192.168.1.20:3004/"        -> "http://192.168.1.20:3004"
//   "  \"192.168.1.20:3004/api/health\"" -> "http://192.168.1.20:3004"
//   "https://relay.example.com"        -> "https://relay.example.com"
//   "[::1]:3004"                       -> "http://[::1]:3004"
//
// A path is kept (a relay can live under one) unless it is just "/" or one of
// the relay's own "/api/..." endpoints. Plain http without a port gets the
// default port; https is left alone because it is served on 443.
std::string normaliseRelayUrl(std::string raw);

}  // namespace liveedit
