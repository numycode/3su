#include "relay_server.hpp"

#include <algorithm>

namespace relay {

using core::relay::Frame;
using core::relay::Type;

RelayServer::RelayServer(SendFn send, CloseFn close, Limits limits, uint64_t seed)
    : send_(std::move(send)), close_(std::move(close)), limits_(limits), rng_(seed) {}

bool RelayServer::accept(int conn, double nowMs) {
    if (static_cast<int>(conns_.size()) >= limits_.maxClients || conns_.count(conn)) return false;
    Conn c;
    c.lastSeen = c.connectedAt = c.tokensAt = nowMs;
    c.tokens = limits_.burstFrames;
    conns_.emplace(conn, std::move(c));
    return true;
}

void RelayServer::send(int conn, const Frame& f) { send_(conn, core::relay::encodeFrame(f)); }

void RelayServer::error(int conn, const std::string& message) {
    Frame f;
    f.type = Type::Error;
    f.text = message;
    send(conn, f);
}

void RelayServer::drop(int conn) {
    auto it = conns_.find(conn);
    if (it == conns_.end()) return;
    leaveRoom(conn, it->second);
    conns_.erase(it);
    close_(conn);
}

void RelayServer::disconnected(int conn) {
    auto it = conns_.find(conn);
    if (it == conns_.end()) return;
    leaveRoom(conn, it->second);
    conns_.erase(it);
}

bool RelayServer::allowFrame(Conn& c, double nowMs) {
    c.tokens = std::min(limits_.burstFrames, c.tokens + (nowMs - c.tokensAt) / 1000.0 * limits_.framesPerSecond);
    c.tokensAt = nowMs;
    if (c.tokens < 1.0) return false;
    c.tokens -= 1.0;
    return true;
}

void RelayServer::received(int conn, const void* data, size_t size, double nowMs) {
    auto it = conns_.find(conn);
    if (it == conns_.end()) return;
    Conn& c = it->second;
    c.lastSeen = nowMs;
    c.in.feed(data, size);
    std::string bytes;
    int dropped = 0;
    while (c.in.next(bytes)) {
        if (!allowFrame(c, nowMs)) {
            // Over the rate: drop the frame; a client that keeps flooding is cut off.
            if (++dropped > static_cast<int>(limits_.burstFrames)) {
                drop(conn);
                return;
            }
            continue;
        }
        Frame f;
        if (!core::relay::decodeFrame(bytes.data(), bytes.size(), f)) {
            error(conn, "Malformed message.");
            drop(conn);
            return;
        }
        frame(conn, c, f, nowMs);
        if (!conns_.count(conn)) return; // dropped while handling
    }
    if (c.in.error() || c.in.buffered() > 4 * core::relay::kMaxFrame) drop(conn);
}

void RelayServer::frame(int conn, Conn& c, const Frame& f, double nowMs) {
    if (!c.hello) {
        if (f.type != Type::Hello) {
            drop(conn);
            return;
        }
        if (f.version != core::relay::kRelayVersion) {
            error(conn, "This server runs another version of 3su. Update 3su to play online here.");
            drop(conn);
            return;
        }
        c.hello = true;
        c.name = f.text.empty() ? std::string("Player") : f.text;
        Frame w;
        w.type = Type::Welcome;
        send(conn, w);
        return;
    }
    switch (f.type) {
    case Type::Ping: {
        Frame p;
        p.type = Type::Pong;
        send(conn, p);
        break;
    }
    case Type::List: {
        Frame list;
        list.type = Type::Rooms;
        std::vector<const Room*> open;
        for (const auto& [code, r] : rooms_)
            if (r.isPublic && static_cast<int>(r.members.size()) < core::net::kMaxPlayers) open.push_back(&r);
        std::sort(open.begin(), open.end(), [](const Room* a, const Room* b) { return a->createdAt > b->createdAt; });
        for (const Room* r : open) {
            if (static_cast<int>(list.rooms.size()) >= core::relay::kMaxListedRooms) break;
            core::relay::RoomListing l;
            l.code = r->code;
            auto host = r->members.find(1);
            if (host != r->members.end()) {
                auto hc = conns_.find(host->second);
                if (hc != conns_.end()) l.hostName = hc->second.name;
            }
            l.title = r->title;
            l.players = static_cast<uint8_t>(r->members.size());
            l.maxPlayers = static_cast<uint8_t>(core::net::kMaxPlayers);
            list.rooms.push_back(l);
        }
        send(conn, list);
        break;
    }
    case Type::Create: {
        leaveRoom(conn, c);
        if (static_cast<int>(rooms_.size()) >= limits_.maxRooms) {
            error(conn, "The server has too many rooms right now. Try again later.");
            break;
        }
        Room r;
        r.code = newCode();
        r.title = f.text;
        r.isPublic = f.isPublic;
        r.createdAt = nowMs;
        r.members[1] = conn;
        c.room = r.code;
        c.node = 1;
        Frame j;
        j.type = Type::Joined;
        j.code = r.code;
        j.node = 1;
        j.hostNode = 1;
        send(conn, j);
        auto& stored = rooms_[r.code] = std::move(r);
        sendPeers(stored);
        break;
    }
    case Type::Join: {
        std::string code = core::relay::normalizeCode(f.text);
        auto it = rooms_.find(code);
        if (it == rooms_.end()) {
            error(conn, "No room with that code.");
            break;
        }
        if (c.room == code) break;
        Room& r = it->second;
        if (static_cast<int>(r.members.size()) >= core::net::kMaxPlayers) {
            error(conn, "That room is full.");
            break;
        }
        leaveRoom(conn, c);
        // Node ids are not reused within a room, so a late packet from a
        // player who left cannot be mistaken for a newcomer's.
        if (r.nextNode >= core::net::kBroadcast - 1) {
            error(conn, "That room is full.");
            break;
        }
        uint16_t node = r.nextNode++;
        r.members[node] = conn;
        c.room = code;
        c.node = node;
        Frame j;
        j.type = Type::Joined;
        j.code = code;
        j.node = node;
        j.hostNode = 1;
        send(conn, j);
        sendPeers(r);
        break;
    }
    case Type::Send: {
        auto it = rooms_.find(c.room);
        if (it == rooms_.end()) break;
        Frame d;
        d.type = Type::Data;
        d.node = c.node;
        d.payload = f.payload;
        std::string bytes = core::relay::encodeFrame(d);
        for (const auto& [node, member] : it->second.members) {
            if (node == c.node) continue;
            if (f.node == core::net::kBroadcast || f.node == node) send_(member, bytes);
        }
        break;
    }
    case Type::SetTitle: {
        auto it = rooms_.find(c.room);
        if (it != rooms_.end() && c.node == 1) it->second.title = f.text;
        break;
    }
    case Type::Leave: leaveRoom(conn, c); break;
    default: drop(conn); break; // relay-to-console types are not accepted
    }
}

void RelayServer::leaveRoom(int conn, Conn& c) {
    if (c.room.empty()) return;
    auto it = rooms_.find(c.room);
    c.room.clear();
    uint16_t node = c.node;
    c.node = 0;
    if (it == rooms_.end()) return;
    Room& r = it->second;
    r.members.erase(node);
    if (node == 1) {
        // The host left: the room is over for everyone.
        Frame closed;
        closed.type = Type::Closed;
        closed.text = "The host closed the room.";
        std::vector<int> others;
        for (const auto& [n, member] : r.members) others.push_back(member);
        rooms_.erase(it);
        for (int member : others) {
            auto mc = conns_.find(member);
            if (mc != conns_.end()) {
                mc->second.room.clear();
                mc->second.node = 0;
            }
            send(member, closed);
        }
        return;
    }
    (void)conn;
    sendPeers(r);
}

void RelayServer::sendPeers(const Room& r) {
    Frame p;
    p.type = Type::Peers;
    for (const auto& [node, member] : r.members) p.peers.push_back(node);
    for (const auto& [node, member] : r.members) send(member, p);
}

std::string RelayServer::newCode() {
    static const char alphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    for (;;) {
        std::string code;
        for (size_t i = 0; i < core::relay::kCodeLength; ++i) code += alphabet[rng_() % (sizeof(alphabet) - 1)];
        if (!rooms_.count(code)) return code;
    }
}

void RelayServer::tick(double nowMs) {
    std::vector<int> idle;
    for (const auto& [id, c] : conns_) {
        if (nowMs - c.lastSeen > limits_.idleTimeoutMs) idle.push_back(id);
        else if (!c.hello && nowMs - c.connectedAt > limits_.helloTimeoutMs) idle.push_back(id);
    }
    for (int id : idle) drop(id);
}

} // namespace relay
