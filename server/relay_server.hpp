#pragma once

// The relay's logic, without sockets: connections are numbers, and bytes go
// out through a callback. relay_net.cpp drives it with real TCP sockets; the
// tests drive it directly.
//
// The relay keeps rooms (a code, a host, up to 8 consoles) and forwards
// packets between the consoles in a room. It does not look inside them:
// the host console runs the room.

#include <cstdint>
#include <functional>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "relay.hpp"

namespace relay {

struct Limits {
    int maxClients = 512;
    int maxRooms = 128;
    size_t maxPendingBytes = 256 * 1024; // per connection, enforced by the socket layer
    double framesPerSecond = 120.0;      // sustained, per connection
    double burstFrames = 240.0;
    double idleTimeoutMs = 30000.0;      // consoles ping every 5 s
    double helloTimeoutMs = 10000.0;
    double closeGraceMs = 5000.0;        // a dropped connection gets this long to take its last bytes
};

class RelayServer {
public:
    using SendFn = std::function<void(int conn, const std::string& bytes)>;
    using CloseFn = std::function<void(int conn)>;

    RelayServer(SendFn send, CloseFn close, Limits limits = {}, uint64_t seed = std::random_device{}());

    // A new connection. False when the relay is full (the caller closes it).
    bool accept(int conn, double nowMs);
    void received(int conn, const void* data, size_t size, double nowMs);
    // The connection is gone (closed by the peer or by us).
    void disconnected(int conn);
    // Drops idle connections.
    void tick(double nowMs);

    size_t clients() const { return conns_.size(); }
    size_t rooms() const { return rooms_.size(); }
    const Limits& limits() const { return limits_; }

private:
    struct Conn {
        bool hello = false;
        std::string name;
        std::string room; // code, "" when not in a room
        uint16_t node = 0;
        double lastSeen = 0.0;
        double connectedAt = 0.0;
        double tokens = 0.0;
        double tokensAt = 0.0;
        core::relay::StreamDecoder in;
    };
    struct Room {
        std::string code, title;
        bool isPublic = true;
        uint16_t nextNode = 2;
        std::map<uint16_t, int> members; // node -> conn; node 1 is the host
        double createdAt = 0.0;
    };

    void frame(int conn, Conn& c, const core::relay::Frame& f, double nowMs);
    void send(int conn, const core::relay::Frame& f);
    void error(int conn, const std::string& message);
    void drop(int conn); // close and forget
    void leaveRoom(int conn, Conn& c);
    void sendPeers(const Room& r);
    std::string newCode();
    bool allowFrame(Conn& c, double nowMs);

    SendFn send_;
    CloseFn close_;
    Limits limits_;
    std::mt19937_64 rng_;
    std::map<int, Conn> conns_;
    std::map<std::string, Room> rooms_;
};

} // namespace relay
