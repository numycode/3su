// 3su-relay: the small relay server for 3su's online multiplayer.
//
//   3su-relay [--bind ADDRESS] [--port PORT] [--max-clients N] [--max-rooms N] [--quiet]
//
// It keeps rooms (with codes and a public list) and forwards packets between
// the consoles in a room. It stores nothing on disk and logs only counts.

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "relay_net.hpp"

namespace {

std::atomic<bool> g_stop{false};

void onSignal(int) { g_stop = true; }

void usage() {
    std::printf("usage: 3su-relay [--bind ADDRESS] [--port PORT] [--max-clients N] [--max-rooms N] [--quiet]\n"
                "  --bind         address to listen on (default 0.0.0.0; use :: for IPv6)\n"
                "  --port         TCP port (default %u)\n"
                "  --max-clients  connections at once (default 512)\n"
                "  --max-rooms    rooms at once (default 128)\n"
                "  --quiet        no log lines\n",
                static_cast<unsigned>(core::relay::kDefaultPort));
}

bool number(const char* s, long lo, long hi, long& out) {
    char* end = nullptr;
    long v = std::strtol(s, &end, 10);
    if (!end || *end || v < lo || v > hi) return false;
    out = v;
    return true;
}

} // namespace

int main(int argc, char** argv) {
    relay::Options o;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        long v = 0;
        auto value = [&]() -> const char* { return i + 1 < argc ? argv[++i] : nullptr; };
        if (a == "--bind") {
            const char* s = value();
            if (!s) return usage(), 2;
            o.bind = s;
        } else if (a == "--port") {
            const char* s = value();
            if (!s || !number(s, 1, 65535, v)) return usage(), 2;
            o.port = static_cast<uint16_t>(v);
        } else if (a == "--max-clients") {
            const char* s = value();
            if (!s || !number(s, 1, 100000, v)) return usage(), 2;
            o.limits.maxClients = static_cast<int>(v);
        } else if (a == "--max-rooms") {
            const char* s = value();
            if (!s || !number(s, 1, 100000, v)) return usage(), 2;
            o.limits.maxRooms = static_cast<int>(v);
        } else if (a == "--quiet") {
            o.log = false;
        } else {
            usage();
            return a == "--help" || a == "-h" ? 0 : 2;
        }
    }
    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);
    std::signal(SIGPIPE, SIG_IGN);
    return relay::runRelay(o, g_stop);
}
