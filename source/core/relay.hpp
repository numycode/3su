#pragma once

// Online multiplayer through 3su's own relay server (server/ in this repo).
// The relay only keeps a list of rooms and forwards packets between the
// consoles in a room; the room itself still runs on the host console with
// core::net::Session, exactly as on local wireless. 3su never talks to any
// official osu! server.
//
// Wire format over TCP: frames of [u16 little-endian length][type][fields].

#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "netplay.hpp"

namespace core::relay {

constexpr uint8_t kRelayVersion = 1;
constexpr size_t kMaxFrame = 4096;     // the room list is the largest frame (about 3 KB)
constexpr size_t kCodeLength = 6;      // room codes like "K7QM2X"
inline constexpr char kCodeAlphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"; // no I, O, 0, 1
constexpr size_t kMaxTitleBytes = 120; // the room's map, for the list
constexpr int kMaxListedRooms = 20;
constexpr uint16_t kDefaultPort = 27461;

enum class Type : uint8_t {
    // Console -> relay.
    Hello = 1,      // version, player name
    List = 2,       // public rooms, please
    Create = 3,     // title, public?
    Join = 4,       // room code
    Send = 5,       // destination node, packet
    Leave = 6,      // leave the room (stay connected)
    Ping = 7,
    SetTitle = 8,   // host: the room's map changed
    // Relay -> console.
    Welcome = 101,
    Rooms = 102,    // list of public rooms
    Joined = 103,   // room code, own node id, host node id
    Peers = 104,    // node ids in the room (on every change)
    Data = 105,     // source node, packet
    Error = 106,    // message (for the player)
    Closed = 107,   // the room closed (the host left)
    Pong = 108,
};

struct RoomListing {
    std::string code, hostName, title;
    uint8_t players = 0, maxPlayers = 0;
};

struct Frame {
    Type type = Type::Ping;
    uint8_t version = kRelayVersion; // Hello
    std::string text;                // Hello: name; Create/SetTitle: title; Join: code; Error/Closed: message
    bool isPublic = true;            // Create
    uint16_t node = 0;               // Send: destination; Data: source; Joined: own id
    uint16_t hostNode = 0;           // Joined
    std::string code;                // Joined
    std::string payload;             // Send, Data
    std::vector<RoomListing> rooms;  // Rooms
    std::vector<uint16_t> peers;     // Peers
};

// One frame with its length prefix.
std::string encodeFrame(const Frame& f);
// Fields of one frame (without the length prefix). False if malformed.
bool decodeFrame(const void* data, size_t size, Frame& out);

// Splits a TCP byte stream into frames.
class StreamDecoder {
public:
    void feed(const void* data, size_t size);
    // Next complete frame (without its prefix). Sets error() on a bad length.
    bool next(std::string& frame);
    bool error() const { return error_; }
    size_t buffered() const { return buf_.size() - pos_; }

private:
    std::string buf_;
    size_t pos_ = 0;
    bool error_ = false;
};

// Room codes: unambiguous capitals and digits (no I, O, 0, 1).
bool validCode(const std::string& code);
std::string normalizeCode(const std::string& typed); // upper case, spaces and dashes dropped
// "host", "host:port" or "[v6]:port"; the port defaults to kDefaultPort.
bool parseServerAddress(const std::string& text, std::string& host, uint16_t& port);

// The console side of the relay protocol, independent of sockets: feed it the
// bytes received, send what outgoing() returns. In a room it is a
// core::net::Transport for a core::net::Session.
class Client : public core::net::Transport {
public:
    enum class State { Connecting, Ready, InRoom, Failed };

    void start(const std::string& playerName); // after the connection opens
    void feed(const void* data, size_t size);
    // Bytes to write to the socket; cleared by the call.
    std::string takeOutgoing();
    void tick(double nowMs); // pings while idle

    State state() const { return state_; }
    const std::string& error() const { return error_; }
    void clearError() { error_.clear(); }

    void requestList();
    bool listUpdated(); // a new list arrived since the last call
    const std::vector<RoomListing>& rooms() const { return rooms_; }
    void createRoom(const std::string& title, bool isPublic);
    void joinRoom(const std::string& code);
    void setTitle(const std::string& title);
    void leaveRoom();
    const std::string& roomCode() const { return code_; }
    // Why the room closed, if it did ("" otherwise).
    const std::string& closedReason() const { return closed_; }
    void markLost(const std::string& why); // the socket broke

    // core::net::Transport
    uint16_t selfId() const override { return self_; }
    uint16_t hostId() const override { return host_; }
    bool connected() const override { return state_ == State::InRoom; }
    std::vector<uint16_t> peers() const override;
    void send(uint16_t dst, const std::string& bytes) override;
    bool receive(uint16_t& src, std::string& bytes) override;

private:
    void push(const Frame& f);
    void handle(const Frame& f);

    State state_ = State::Connecting;
    std::string out_;
    StreamDecoder in_;
    std::string error_, closed_;
    std::vector<RoomListing> rooms_;
    bool listNew_ = false;
    std::string code_;
    uint16_t self_ = 0, host_ = 0;
    std::vector<uint16_t> peers_;
    std::deque<std::pair<uint16_t, std::string>> inbox_;
    double lastSent_ = 0.0;
    bool sentSinceTick_ = false;
};

} // namespace core::relay
