#pragma once

// Online rooms: a TCP connection to a 3su relay server (server/ in this
// repository) that drives a core::relay::Client. The relay only forwards
// packets between consoles in a room; the host console runs the room.
// It never talks to any other service.

#include <3ds.h>

#include <memory>
#include <string>

#include "relay.hpp"

namespace platform {

class RelayLink {
public:
    enum class State { Off, Connecting, Online, Failed };

    ~RelayLink();

    // Starts connecting (DNS and connect run on a worker thread).
    bool connect(const std::string& address, const std::string& playerName, std::string* error);
    void disconnect();
    // Every frame: finishes the connection, moves bytes both ways.
    void pump(double nowMs);

    State state() const { return state_; }
    const std::string& error() const { return error_; }
    core::relay::Client& client() { return client_; }
    const core::relay::Client& client() const { return client_; }

    // Stops the socket service (before the app exits).
    static void shutdownSockets();

    struct Job; // the connect thread's state (relay_link.cpp)

private:
    void fail(const std::string& why);

    State state_ = State::Off;
    std::string error_;
    std::string name_;
    core::relay::Client client_;
    std::shared_ptr<Job> job_;
    int fd_ = -1;
    std::string pending_; // bytes the socket did not take yet
};

} // namespace platform
