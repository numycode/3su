// Tests for the online relay: the frame format, the relay's rules, a whole
// multiplayer round through it, its limits, and the real TCP server on
// localhost.

#include <arpa/inet.h>
#include <dirent.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "netplay.hpp"
#include "relay.hpp"
#include "relay_net.hpp"
#include "relay_server.hpp"

namespace {

int g_checks = 0, g_failures = 0;

#define CHECK(cond)                                                                   \
    do {                                                                              \
        ++g_checks;                                                                   \
        if (!(cond)) {                                                                \
            ++g_failures;                                                             \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);              \
        }                                                                             \
    } while (0)

using core::relay::Client;
using core::relay::Frame;
using core::relay::Type;

void testFrames() {
    std::printf("frames\n");
    {
        std::string h;
        uint16_t port = 0;
        CHECK(core::relay::parseServerAddress(" relay.example.net ", h, port) && h == "relay.example.net" && port == core::relay::kDefaultPort);
        CHECK(core::relay::parseServerAddress("10.0.0.2:4000", h, port) && h == "10.0.0.2" && port == 4000);
        CHECK(core::relay::parseServerAddress("[::1]:5", h, port) && h == "::1" && port == 5);
        CHECK(core::relay::parseServerAddress("fe80::1", h, port) && h == "fe80::1" && port == core::relay::kDefaultPort);
        CHECK(!core::relay::parseServerAddress("", h, port));
        CHECK(!core::relay::parseServerAddress("host:", h, port));
        CHECK(!core::relay::parseServerAddress("host:70000", h, port));
        CHECK(!core::relay::parseServerAddress("host:12a", h, port));
        CHECK(!core::relay::parseServerAddress("ho/st", h, port));
        CHECK(!core::relay::parseServerAddress(":80", h, port));
    }
    Frame rooms;
    rooms.type = Type::Rooms;
    for (int i = 0; i < 25; ++i)
        rooms.rooms.push_back({"ABCDE" + std::string(1, 'F' + (i % 10)), "host", std::string(200, 'x'), 3, 8});
    std::string bytes = core::relay::encodeFrame(rooms);
    CHECK(bytes.size() <= core::relay::kMaxFrame + 2);
    core::relay::StreamDecoder dec;
    for (char c : bytes) dec.feed(&c, 1); // one byte at a time
    std::string frame;
    CHECK(dec.next(frame));
    Frame back;
    CHECK(core::relay::decodeFrame(frame.data(), frame.size(), back));
    CHECK(back.rooms.size() == static_cast<size_t>(core::relay::kMaxListedRooms));
    CHECK(!back.rooms.empty() && back.rooms[0].title.size() == core::relay::kMaxTitleBytes && back.rooms[0].players == 3);
    CHECK(!dec.next(frame));

    Frame send;
    send.type = Type::Send;
    send.node = core::net::kBroadcast;
    send.payload = "packet";
    bytes = core::relay::encodeFrame(send) + core::relay::encodeFrame(send);
    dec.feed(bytes.data(), bytes.size());
    int n = 0;
    while (dec.next(frame)) {
        CHECK(core::relay::decodeFrame(frame.data(), frame.size(), back) && back.payload == "packet" &&
              back.node == core::net::kBroadcast);
        ++n;
    }
    CHECK(n == 2);
    // Truncated fields and trailing bytes are rejected.
    std::string body = core::relay::encodeFrame(rooms).substr(2);
    for (size_t k = 0; k < body.size(); k += 7) CHECK(!core::relay::decodeFrame(body.data(), k, back));
    std::string extra = core::relay::encodeFrame(Frame{}).substr(2) + "x";
    CHECK(!core::relay::decodeFrame(extra.data(), extra.size(), back));
    // A frame length over the limit is a stream error.
    core::relay::StreamDecoder bad;
    const char huge[2] = {static_cast<char>(0xFF), static_cast<char>(0xFF)};
    bad.feed(huge, 2);
    CHECK(!bad.next(frame) && bad.error());
    // An empty payload is not a packet.
    send.payload.clear();
    body = core::relay::encodeFrame(send).substr(2);
    CHECK(!core::relay::decodeFrame(body.data(), body.size(), back));

    CHECK(core::relay::validCode("K7QM2X") && !core::relay::validCode("K7QM2") && !core::relay::validCode("K7QM2O"));
    CHECK(core::relay::normalizeCode("k7q-m2 x") == "K7QM2X");
}

// The relay and some consoles wired together in memory.
struct Net {
    relay::RelayServer server;
    std::map<int, std::unique_ptr<Client>> clients;
    std::vector<int> closed;
    double now = 0;

    explicit Net(relay::Limits limits = {})
        : server([this](int conn, const std::string& bytes) { pending[conn] += bytes; },
                 [this](int conn) { closed.push_back(conn); }, limits, 42) {}

    std::map<int, std::string> pending;

    Client& connect(int id, const std::string& name) {
        auto c = std::make_unique<Client>();
        bool ok = server.accept(id, now);
        CHECK(ok);
        c->start(name);
        Client& ref = *c;
        clients[id] = std::move(c);
        return ref;
    }
    void pump() {
        for (int round = 0; round < 8; ++round) {
            bool moved = false;
            for (auto& [id, c] : clients) {
                if (std::find(closed.begin(), closed.end(), id) != closed.end()) continue;
                std::string out = c->takeOutgoing();
                if (!out.empty()) {
                    server.received(id, out.data(), out.size(), now);
                    moved = true;
                }
            }
            for (auto& [id, bytes] : pending) {
                if (bytes.empty()) continue;
                auto it = clients.find(id);
                if (it != clients.end()) it->second->feed(bytes.data(), bytes.size());
                bytes.clear();
                moved = true;
            }
            if (!moved) break;
        }
    }
    bool isClosed(int id) const { return std::find(closed.begin(), closed.end(), id) != closed.end(); }
};

void testRelayRules() {
    std::printf("relay rules\n");
    Net net;
    Client& host = net.connect(1, "Host");
    Client& alice = net.connect(2, "Alice");
    net.pump();
    CHECK(host.state() == Client::State::Ready && alice.state() == Client::State::Ready);

    host.createRoom("Artist - Title [Hard]", true);
    net.pump();
    CHECK(host.state() == Client::State::InRoom && core::relay::validCode(host.roomCode()));
    CHECK(host.selfId() == 1 && host.hostId() == 1);

    alice.requestList();
    net.pump();
    CHECK(alice.listUpdated() && alice.rooms().size() == 1);
    CHECK(alice.rooms()[0].code == host.roomCode() && alice.rooms()[0].hostName == "Host");
    CHECK(alice.rooms()[0].title == "Artist - Title [Hard]" && alice.rooms()[0].players == 1);

    alice.joinRoom("nope42");
    net.pump();
    CHECK(alice.error() == "No room with that code." && alice.state() == Client::State::Ready);
    alice.clearError();

    // Codes can be typed in lower case with a dash.
    std::string code = host.roomCode();
    for (char& c : code) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    alice.joinRoom(code.substr(0, 3) + "-" + code.substr(3));
    net.pump();
    CHECK(alice.state() == Client::State::InRoom && alice.selfId() == 2 && alice.hostId() == 1);
    CHECK(host.peers().size() == 1 && host.peers()[0] == 2);

    // A private room is not listed but can be joined by code.
    Client& bob = net.connect(3, "Bob");
    net.pump();
    bob.createRoom("secret", false);
    net.pump();
    std::string privateCode = bob.roomCode();
    Client& carol = net.connect(4, "Carol");
    net.pump();
    carol.requestList();
    net.pump();
    CHECK(carol.rooms().size() == 1); // only the host's public room
    carol.joinRoom(privateCode);
    net.pump();
    CHECK(carol.state() == Client::State::InRoom && carol.roomCode() == privateCode);

    // Packets only reach the room's own members.
    host.send(core::net::kBroadcast, "hello room");
    net.pump();
    uint16_t src;
    std::string bytes;
    CHECK(alice.receive(src, bytes) && src == 1 && bytes == "hello room");
    CHECK(!carol.receive(src, bytes));
    alice.send(1, "to host");
    net.pump();
    CHECK(host.receive(src, bytes) && src == 2 && bytes == "to host");

    // The host leaving closes the room for everyone in it.
    carol.leaveRoom();
    net.pump();
    bob.leaveRoom();
    net.pump();
    CHECK(net.server.rooms() == 1);
    net.clients.erase(1);
    net.server.disconnected(1);
    net.pump();
    CHECK(alice.state() == Client::State::Ready && alice.closedReason() == "The host closed the room.");
    CHECK(net.server.rooms() == 0);

    // Another relay version is turned away with a message.
    Client future;
    CHECK(net.server.accept(9, net.now));
    Frame hello;
    hello.type = Type::Hello;
    hello.version = 9;
    hello.text = "Future";
    std::string h = core::relay::encodeFrame(hello);
    net.server.received(9, h.data(), h.size(), net.now);
    CHECK(net.isClosed(9) && net.pending[9].find("another version") != std::string::npos);

    // Anything before Hello, or garbage, closes the connection.
    CHECK(net.server.accept(10, net.now));
    Frame ping;
    ping.type = Type::Ping;
    std::string p = core::relay::encodeFrame(ping);
    net.server.received(10, p.data(), p.size(), net.now);
    CHECK(net.isClosed(10));
    CHECK(net.server.accept(11, net.now));
    const char junk[] = "\x05\x00\xEE\x01\x02\x03\x04";
    net.server.received(11, junk, sizeof(junk) - 1, net.now);
    CHECK(net.isClosed(11));
}

void testRelayLimits() {
    std::printf("relay limits\n");
    relay::Limits limits;
    limits.maxClients = 3;
    limits.maxRooms = 1;
    Net net(limits);
    Client& a = net.connect(1, "A");
    Client& b = net.connect(2, "B");
    net.connect(3, "C");
    CHECK(!net.server.accept(4, net.now)); // full
    net.pump();
    a.createRoom("one", true);
    net.pump();
    b.createRoom("two", true);
    net.pump();
    CHECK(b.state() == Client::State::Ready && b.error().find("too many rooms") != std::string::npos);

    // A flood gets dropped frames, then the connection cut.
    Frame ping;
    ping.type = Type::Ping;
    std::string flood;
    for (int i = 0; i < 1000; ++i) flood += core::relay::encodeFrame(ping);
    net.server.received(3, flood.data(), flood.size(), net.now);
    CHECK(net.isClosed(3));

    // Silent connections time out; pinging ones do not.
    for (int i = 0; i < 8; ++i) {
        net.now += 5000;
        a.tick(net.now);
        net.pump();
    }
    net.server.tick(net.now);
    CHECK(!net.isClosed(1) && net.isClosed(2));
}

// A whole round through the relay, with the same Session as local wireless.
void testRoundThroughRelay() {
    std::printf("round through relay\n");
    Net net;
    Client& h = net.connect(1, "Host");
    Client& a = net.connect(2, "Alice");
    Client& b = net.connect(3, "Bob");
    net.pump();
    h.createRoom("map", true);
    net.pump();
    a.joinRoom(h.roomCode());
    b.joinRoom(h.roomCode());
    net.pump();
    core::net::Session host(h, "Host"), alice(a, "Alice"), bob(b, "Bob");
    bool bobHere = true;
    auto run = [&](double ms) {
        for (double end = net.now + ms; net.now < end; net.now += 16) {
            host.update(net.now);
            alice.update(net.now);
            if (bobHere) bob.update(net.now);
            h.tick(net.now);
            a.tick(net.now);
            if (bobHere) b.tick(net.now);
            net.pump();
            net.server.tick(net.now);
        }
    };
    run(1500);
    CHECK(alice.joined() && bob.joined() && host.room().players.size() == 3);
    core::net::MapInfo map{std::string(32, 'c'), "Title", "Artist", "Insane", 0};
    CHECK(host.selectMap(map));
    run(300);
    alice.setReady(true, true);
    bob.setReady(true, true);
    run(600);
    CHECK(host.canStart() && host.start(net.now, 3000));
    double zh = 0, za = 0;
    uint32_t r = 0;
    CHECK(host.takeStart(zh, r));
    bool got = false;
    for (double end = net.now + 1000; net.now < end && !got; net.now += 16) {
        host.update(net.now);
        alice.update(net.now);
        bob.update(net.now);
        net.pump();
        got = alice.takeStart(za, r);
    }
    CHECK(got && std::fabs(za - zh) < 40.0);
    core::net::LiveScore s;
    s.score = 123456;
    alice.sendScore(s, core::net::PlayerState::Finished, net.now, true);
    bob.sendScore(s, core::net::PlayerState::Failed, net.now, true);
    host.sendScore(s, core::net::PlayerState::Finished, net.now, true);
    run(1000);
    CHECK(bob.room().phase == core::net::Phase::Results);
    CHECK(bob.room().find(2) && bob.room().find(2)->score.score == 123456);
    // Bob drops: the relay tells the host, the room carries on.
    bobHere = false;
    b.markLost("test");
    net.closed.push_back(3);
    net.server.disconnected(3);
    run(500);
    CHECK(host.room().players.size() == 2);
}

// The real server on a localhost port, with two TCP clients.
struct TcpClient {
    int fd = -1;
    Client c;
    bool open(int port, const std::string& name) {
        fd = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons(static_cast<uint16_t>(port));
        inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
        if (connect(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a)) != 0) return false;
        fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
        c.start(name);
        return true;
    }
    void pump() {
        std::string out = c.takeOutgoing();
        size_t off = 0;
        while (off < out.size()) {
            ssize_t w = send(fd, out.data() + off, out.size() - off, MSG_NOSIGNAL);
            if (w > 0) off += static_cast<size_t>(w);
            else std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        char buf[4096];
        for (;;) {
            ssize_t r = recv(fd, buf, sizeof(buf), 0);
            if (r > 0) c.feed(buf, static_cast<size_t>(r));
            else break;
        }
    }
    ~TcpClient() {
        if (fd >= 0) close(fd);
    }
};

void testTcp() {
    std::printf("tcp\n");
    std::atomic<bool> stop{false};
    std::atomic<int> port{0};
    relay::Options o;
    o.bind = "127.0.0.1";
    o.port = 0;
    o.log = false;
    std::thread server([&] { relay::runRelay(o, stop, &port); });
    for (int i = 0; i < 200 && port == 0; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    CHECK(port != 0);
    TcpClient host, guest;
    CHECK(host.open(port, "Host") && guest.open(port, "Guest"));
    auto settle = [&](auto&& done) {
        for (int i = 0; i < 300 && !done(); ++i) {
            host.pump();
            guest.pump();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    };
    settle([&] { return host.c.state() == Client::State::Ready && guest.c.state() == Client::State::Ready; });
    CHECK(host.c.state() == Client::State::Ready);
    host.c.createRoom("tcp room", true);
    settle([&] { return host.c.state() == Client::State::InRoom; });
    guest.c.requestList();
    bool listed = false;
    settle([&] { return listed = guest.c.listUpdated(); });
    CHECK(listed && guest.c.rooms().size() == 1 && guest.c.rooms()[0].title == "tcp room");
    guest.c.joinRoom(host.c.roomCode());
    settle([&] { return guest.c.state() == Client::State::InRoom && !host.c.peers().empty(); });
    CHECK(guest.c.selfId() == 2 && host.c.peers().size() == 1);
    guest.c.send(1, "over tcp");
    uint16_t src = 0;
    std::string bytes;
    bool got = false;
    settle([&] { return got = host.c.receive(src, bytes); });
    CHECK(got && src == 2 && bytes == "over tcp");
    stop = true;
    server.join();
}

int openFds() {
    int n = 0;
    if (DIR* d = opendir("/proc/self/fd")) {
        while (readdir(d)) ++n;
        closedir(d);
    }
    return n;
}

// A dropped console that stops reading must not keep its socket forever.
void testTcpStalledPeer() {
    std::printf("tcp stalled peer\n");
    std::atomic<bool> stop{false};
    std::atomic<int> port{0};
    relay::Options o;
    o.bind = "127.0.0.1";
    o.port = 0;
    o.log = false;
    o.limits.framesPerSecond = o.limits.burstFrames = 1e6;
    o.limits.maxPendingBytes = 64u << 20; // keep the guest's backlog below the overflow cut
    o.limits.idleTimeoutMs = 300.0;
    o.limits.closeGraceMs = 300.0;
    std::thread server([&] { relay::runRelay(o, stop, &port); });
    for (int i = 0; i < 200 && port == 0; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    CHECK(port != 0);
    int baseline = openFds();
    TcpClient host, guest;
    CHECK(host.open(port, "Host") && guest.open(port, "Guest"));
    int small = 4096; // no receive autotuning: the guest's kernel takes little
    setsockopt(guest.fd, SOL_SOCKET, SO_RCVBUF, &small, sizeof(small));
    for (int i = 0; i < 300 && host.c.state() != Client::State::Ready; ++i) {
        host.pump();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    host.c.createRoom("stall", false);
    for (int i = 0; i < 300 && (host.c.state() != Client::State::InRoom || guest.c.state() != Client::State::InRoom); ++i) {
        host.pump();
        if (host.c.state() == Client::State::InRoom && guest.c.state() == Client::State::Ready) guest.c.joinRoom(host.c.roomCode());
        guest.pump();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    CHECK(guest.c.state() == Client::State::InRoom);
    // More than the server's kernel buffer holds, so bytes wait in the relay.
    std::string packet(core::net::kMaxPacket, 'z');
    for (int i = 0; i < 6000; ++i) {
        host.c.send(core::net::kBroadcast, packet);
        if (i % 50 == 0) host.pump();
    }
    host.pump();
    // Both go quiet: the relay drops them after the idle timeout plus the grace.
    std::this_thread::sleep_for(std::chrono::milliseconds(2000));
    CHECK(openFds() == baseline + 2); // only this side's two sockets are left
    stop = true;
    server.join();
}

} // namespace

int main() {
    testFrames();
    testRelayRules();
    testRelayLimits();
    testRoundThroughRelay();
    testTcp();
    testTcpStalledPeer();
    std::printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
