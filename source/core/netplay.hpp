#pragma once

// Multiplayer rooms: the wire format, the room state the host keeps, and a
// session that runs either side over any packet transport (3DS local
// wireless, or the relay server for online play). The host is
// authoritative: it owns the room and sends its state to everyone; players
// send what they do (ready, scores) to the host.
//
// Everything here is plain C++ so the host tests and the relay server use
// the same code as the console.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace core::net {

constexpr uint8_t kProtocolVersion = 1;
constexpr size_t kMaxPacket = 1400;   // fits a UDS data frame (0x5C6 bytes)
constexpr int kMaxPlayers = 8;
constexpr uint16_t kBroadcast = 0xFFFF;
constexpr size_t kMaxNameBytes = 20;
constexpr size_t kMaxTextBytes = 80;  // map title, artist, difficulty name
constexpr size_t kMaxChatBytes = 100;

enum class Phase : uint8_t { Lobby = 0, Playing = 1, Results = 2 };
enum class PlayerState : uint8_t { Idle = 0, Playing = 1, Finished = 2, Failed = 3, Quit = 4 };

struct MapInfo {
    std::string md5; // of the .osu file, lowercase hex
    std::string title, artist, version;
    uint32_t mods = 0; // core::ModSet bits everyone plays with
    bool empty() const { return md5.empty(); }
    bool operator==(const MapInfo& o) const {
        return md5 == o.md5 && title == o.title && artist == o.artist && version == o.version && mods == o.mods;
    }
};

struct LiveScore {
    uint32_t score = 0;
    uint16_t combo = 0, maxCombo = 0;
    uint16_t accuracy = 10000; // hundredths of a percent
    uint8_t health = 255;
    uint16_t great = 0, ok = 0, meh = 0, miss = 0;
    bool operator==(const LiveScore& o) const;
};

struct Player {
    uint16_t id = 0;
    std::string name;
    bool ready = false;
    bool hasMap = false;
    PlayerState state = PlayerState::Idle;
    LiveScore score;
};

struct RoomInfo {
    Phase phase = Phase::Lobby;
    uint16_t hostId = 0;
    uint32_t round = 0; // increases with every start
    MapInfo map;
    std::vector<Player> players; // in join order, host first
    const Player* find(uint16_t id) const;
};

enum class MsgType : uint8_t {
    Hello = 1, // player -> host: name, protocol version
    Room = 2,  // host -> all: the whole room
    Ready = 3, // player -> host: ready, hasMap
    Start = 4, // host -> all: round, ms until time zero
    Score = 5, // player -> host: live score and state
    Leave = 6, // either way: leaving (host: room closed)
    Full = 7,  // host -> player: no room (full, or a different version)
    Chat = 8,  // player -> host: a line; host -> all: the line and who said it
};

struct Message {
    MsgType type = MsgType::Hello;
    uint8_t version = kProtocolVersion; // Hello
    std::string name;                   // Hello
    RoomInfo room;                      // Room
    bool ready = false, hasMap = false; // Ready
    uint32_t round = 0;                 // Start, Score
    uint32_t delayMs = 0;               // Start
    LiveScore score;                    // Score
    PlayerState state = PlayerState::Idle; // Score
    uint16_t from = 0;                  // Chat (from the host; players' own is ignored)
    std::string text;                   // Chat
};

struct ChatLine {
    uint16_t from = 0;
    std::string name, text;
};

// Bytes on the wire: "3S", version, type, then the fields. Strings are cut
// to their limits (on a UTF-8 boundary).
std::string encode(const Message& m);
// False for anything malformed, truncated, too long or of another version.
bool decode(const void* data, size_t size, Message& out);

std::string clampUtf8(const std::string& s, size_t maxBytes);

// The room as the host keeps it.
class Room {
public:
    Room() = default;
    Room(uint16_t hostId, const std::string& hostName);

    const RoomInfo& info() const { return info_; }
    // Changes with every edit, so callers know when to send the room again.
    uint32_t revision() const { return revision_; }

    // False when full or the id is taken. Joining during play waits for the next round.
    bool join(uint16_t id, const std::string& name);
    void leave(uint16_t id);
    bool has(uint16_t id) const { return info_.find(id) != nullptr; }

    // Host only, in the lobby: choosing a map clears everyone's ready.
    bool selectMap(const MapInfo& map);
    void setReady(uint16_t id, bool ready, bool hasMap);
    // Every player has the map and every player but the host is ready.
    bool canStart() const;
    bool start();
    // A score or state from a player in the current round.
    void score(uint16_t id, const LiveScore& s, PlayerState state);
    // Results -> lobby (host).
    void backToLobby();

    // Players by score (highest first), for the scoreboard.
    std::vector<Player> standings() const;

private:
    Player* find(uint16_t id);
    void touch() { ++revision_; }
    void checkRoundOver();

    RoomInfo info_;
    uint32_t revision_ = 1;
};

// A packet transport between the players of one room. Ids are the
// transport's node ids; the host's id is hostId().
class Transport {
public:
    virtual ~Transport() = default;
    virtual uint16_t selfId() const = 0;
    virtual uint16_t hostId() const = 0;
    virtual bool connected() const = 0;
    // Ids of the other nodes on the network (the host uses it to notice
    // players who dropped).
    virtual std::vector<uint16_t> peers() const = 0;
    virtual void send(uint16_t dst, const std::string& bytes) = 0; // kBroadcast: everyone
    virtual bool receive(uint16_t& src, std::string& bytes) = 0;
};

// One side of a room over a transport. Call update() every frame with a
// monotonic time in ms.
class Session {
public:
    Session(Transport& t, const std::string& playerName);

    bool isHost() const { return host_; }
    uint16_t selfId() const { return transport_.selfId(); }
    // Players: in the room (the host has sent a room listing us).
    bool joined() const;
    const RoomInfo& room() const { return host_ ? hostRoom_.info() : clientRoom_; }
    const Player* self() const { return room().find(selfId()); }
    // Why the session ended ("" while it runs).
    const std::string& closedReason() const { return closed_; }
    bool closed() const { return !closed_.empty(); }

    void update(double nowMs);

    // Host.
    bool selectMap(const MapInfo& map);
    bool canStart() const { return host_ && hostRoom_.canStart(); }
    bool start(double nowMs, uint32_t delayMs = 3000);
    void backToLobby();

    // Everyone (the host too).
    void setReady(bool ready, bool hasMap);
    void sendScore(const LiveScore& s, PlayerState state, double nowMs, bool force = false);
    void leave();
    // Chat in the room. Control characters become spaces; blank lines are dropped.
    // shortcut: lines are sent once, so on local wireless a lost frame loses the line.
    void say(const std::string& text);
    const std::vector<ChatLine>& chat() const { return chat_; } // oldest first, the last kChatLines
    uint32_t chatCount() const { return chatCount_; }             // lines ever received, to spot new ones
    static constexpr size_t kChatLines = 8;
    static constexpr double kChatGapMs = 1000.0; // the host drops faster lines from one player

    // A start for a round we have not started yet: true once, with the local
    // time (ms, same clock as update) at which time zero is.
    bool takeStart(double& zeroAtMs, uint32_t& round);

    static constexpr double kTimeoutMs = 8000.0;

private:
    void handle(uint16_t src, const Message& m, double nowMs);
    void hostUpdate(double nowMs);
    void clientUpdate(double nowMs);
    void sendTo(uint16_t dst, const Message& m);
    bool addChat(uint16_t from, const std::string& text); // false for a blank line

    Transport& transport_;
    bool host_ = false;
    std::string name_;
    Room hostRoom_;
    RoomInfo clientRoom_;
    std::string closed_;

    double lastHeard_ = -1.0;    // client: last packet from the host
    double lastHello_ = -1e9;
    double lastRoomSent_ = -1e9;
    uint32_t sentRevision_ = 0;
    double lastScoreSent_ = -1e9;
    LiveScore lastScore_;
    PlayerState lastState_ = PlayerState::Idle;
    bool wantReady_ = false, haveMap_ = false;
    double lastReadySent_ = -1e9;

    // Start: the host repeats it until time zero, in case a frame is lost.
    uint32_t startRound_ = 0;
    double startZeroAt_ = 0.0;
    double lastStartSent_ = -1e9;
    uint32_t takenRound_ = 0;
    bool pendingStart_ = false;
    double pendingZeroAt_ = 0.0;
    uint32_t pendingRound_ = 0;

    std::vector<ChatLine> chat_;
    uint32_t chatCount_ = 0;
    std::vector<std::pair<uint16_t, double>> lastChat_; // host: per player
};

} // namespace core::net
