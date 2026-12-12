#pragma once

// TCP front end of the relay (POSIX sockets, one thread, poll()).

#include <atomic>
#include <cstdint>
#include <string>

#include "relay_server.hpp"

namespace relay {

struct Options {
    std::string bind = "0.0.0.0"; // or "::" for IPv6 (and IPv4 where the system maps it)
    uint16_t port = core::relay::kDefaultPort; // 0: any free port (tests)
    Limits limits;
    bool log = true; // one line per minute with counts (no addresses, no names)
};

// Runs until `stop` becomes true. `boundPort` (if set) receives the port
// once listening. Returns 0, or 1 when the socket cannot be set up.
int runRelay(const Options& options, const std::atomic<bool>& stop, std::atomic<int>* boundPort = nullptr);

} // namespace relay
