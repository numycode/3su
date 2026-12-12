#include "netplay.hpp"

#include <algorithm>
#include <cstring>

namespace core::net {
namespace {

class Writer {
public:
    void u8(uint8_t v) { out.push_back(static_cast<char>(v)); }
    void u16(uint16_t v) {
        u8(static_cast<uint8_t>(v));
        u8(static_cast<uint8_t>(v >> 8));
    }
    void u32(uint32_t v) {
        u16(static_cast<uint16_t>(v));
        u16(static_cast<uint16_t>(v >> 16));
    }
    void str(const std::string& s, size_t max) {
        std::string c = clampUtf8(s, max);
        u8(static_cast<uint8_t>(c.size()));
        out += c;
    }
    std::string out;
};

class Reader {
public:
    Reader(const uint8_t* p, size_t n) : p_(p), n_(n) {}
    bool u8(uint8_t& v) {
        if (pos_ + 1 > n_) return fail();
        v = p_[pos_++];
        return true;
    }
    bool u16(uint16_t& v) {
        uint8_t a, b;
        if (!u8(a) || !u8(b)) return false;
        v = static_cast<uint16_t>(a | (b << 8));
        return true;
    }
    bool u32(uint32_t& v) {
        uint16_t a, b;
        if (!u16(a) || !u16(b)) return false;
        v = static_cast<uint32_t>(a) | (static_cast<uint32_t>(b) << 16);
        return true;
    }
    bool str(std::string& s, size_t max) {
        uint8_t len;
        if (!u8(len)) return false;
        if (len > max || pos_ + len > n_) return fail();
        s.assign(reinterpret_cast<const char*>(p_ + pos_), len);
        pos_ += len;
        return true;
    }
    bool done() const { return ok_ && pos_ == n_; }

private:
    bool fail() {
        ok_ = false;
        return false;
    }
    const uint8_t* p_;
    size_t n_;
    size_t pos_ = 0;
    bool ok_ = true;
};

constexpr size_t kMd5Chars = 32;

void writeScore(Writer& w, const LiveScore& s) {
    w.u32(s.score);
    w.u16(s.combo);
    w.u16(s.maxCombo);
    w.u16(s.accuracy);
    w.u8(s.health);
    w.u16(s.great);
    w.u16(s.ok);
    w.u16(s.meh);
    w.u16(s.miss);
}

bool readScore(Reader& r, LiveScore& s) {
    return r.u32(s.score) && r.u16(s.combo) && r.u16(s.maxCombo) && r.u16(s.accuracy) && r.u8(s.health) &&
           r.u16(s.great) && r.u16(s.ok) && r.u16(s.meh) && r.u16(s.miss) && s.accuracy <= 10000;
}

bool validState(uint8_t v) { return v <= static_cast<uint8_t>(PlayerState::Quit); }

bool hexMd5(const std::string& s) {
    if (s.empty()) return true; // no map yet
    if (s.size() != kMd5Chars) return false;
    for (char c : s)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    return true;
}

} // namespace

bool LiveScore::operator==(const LiveScore& o) const {
    return score == o.score && combo == o.combo && maxCombo == o.maxCombo && accuracy == o.accuracy &&
           health == o.health && great == o.great && ok == o.ok && meh == o.meh && miss == o.miss;
}

const Player* RoomInfo::find(uint16_t id) const {
    for (const Player& p : players)
        if (p.id == id) return &p;
    return nullptr;
}

std::string clampUtf8(const std::string& s, size_t maxBytes) {
    if (s.size() <= maxBytes) return s;
    size_t n = maxBytes;
    // Step back over continuation bytes so a character is not cut in half.
    while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) --n;
    return s.substr(0, n);
}

std::string encode(const Message& m) {
    Writer w;
    w.u8('3');
    w.u8('S');
    w.u8(kProtocolVersion);
    w.u8(static_cast<uint8_t>(m.type));
    switch (m.type) {
    case MsgType::Hello:
        w.u8(m.version);
        w.str(m.name, kMaxNameBytes);
        break;
    case MsgType::Room: {
        const RoomInfo& r = m.room;
        w.u8(static_cast<uint8_t>(r.phase));
        w.u16(r.hostId);
        w.u32(r.round);
        w.str(r.map.md5, kMd5Chars);
        w.str(r.map.title, kMaxTextBytes);
        w.str(r.map.artist, kMaxTextBytes);
        w.str(r.map.version, kMaxTextBytes);
        w.u32(r.map.mods);
        size_t n = std::min<size_t>(r.players.size(), kMaxPlayers);
        w.u8(static_cast<uint8_t>(n));
        for (size_t i = 0; i < n; ++i) {
            const Player& p = r.players[i];
            w.u16(p.id);
            w.str(p.name, kMaxNameBytes);
            w.u8(static_cast<uint8_t>((p.ready ? 1 : 0) | (p.hasMap ? 2 : 0)));
            w.u8(static_cast<uint8_t>(p.state));
            writeScore(w, p.score);
        }
        break;
    }
    case MsgType::Ready: w.u8(static_cast<uint8_t>((m.ready ? 1 : 0) | (m.hasMap ? 2 : 0))); break;
    case MsgType::Start:
        w.u32(m.round);
        w.u32(m.delayMs);
        break;
    case MsgType::Score:
        w.u32(m.round);
        w.u8(static_cast<uint8_t>(m.state));
        writeScore(w, m.score);
        break;
    case MsgType::Chat:
        w.u16(m.from);
        w.str(m.text, kMaxChatBytes);
        break;
    case MsgType::Leave:
    case MsgType::Full: break;
    }
    return w.out;
}

bool decode(const void* data, size_t size, Message& out) {
    if (!data || size < 4 || size > kMaxPacket) return false;
    const uint8_t* p = static_cast<const uint8_t*>(data);
    if (p[0] != '3' || p[1] != 'S') return false;
    Reader r(p + 2, size - 2);
    uint8_t version, type;
    r.u8(version);
    r.u8(type);
    // A Hello from another version still decodes, so the host can answer Full.
    if (version != kProtocolVersion && type != static_cast<uint8_t>(MsgType::Hello)) return false;
    Message m;
    m.type = static_cast<MsgType>(type);
    switch (m.type) {
    case MsgType::Hello:
        if (!r.u8(m.version) || !r.str(m.name, kMaxNameBytes)) return false;
        break;
    case MsgType::Room: {
        uint8_t phase, count;
        RoomInfo& room = m.room;
        if (!r.u8(phase) || phase > static_cast<uint8_t>(Phase::Results)) return false;
        room.phase = static_cast<Phase>(phase);
        if (!r.u16(room.hostId) || !r.u32(room.round)) return false;
        if (!r.str(room.map.md5, kMd5Chars) || !hexMd5(room.map.md5)) return false;
        if (!r.str(room.map.title, kMaxTextBytes) || !r.str(room.map.artist, kMaxTextBytes) ||
            !r.str(room.map.version, kMaxTextBytes) || !r.u32(room.map.mods))
            return false;
        if (!r.u8(count) || count > kMaxPlayers) return false;
        for (uint8_t i = 0; i < count; ++i) {
            Player pl;
            uint8_t flags, state;
            if (!r.u16(pl.id) || !r.str(pl.name, kMaxNameBytes) || !r.u8(flags) || !r.u8(state) || !validState(state) ||
                !readScore(r, pl.score))
                return false;
            pl.ready = flags & 1;
            pl.hasMap = flags & 2;
            pl.state = static_cast<PlayerState>(state);
            room.players.push_back(pl);
        }
        break;
    }
    case MsgType::Ready: {
        uint8_t flags;
        if (!r.u8(flags)) return false;
        m.ready = flags & 1;
        m.hasMap = flags & 2;
        break;
    }
    case MsgType::Start:
        if (!r.u32(m.round) || !r.u32(m.delayMs) || m.delayMs > 60000) return false;
        break;
    case MsgType::Score: {
        uint8_t state;
        if (!r.u32(m.round) || !r.u8(state) || !validState(state) || !readScore(r, m.score)) return false;
        m.state = static_cast<PlayerState>(state);
        break;
    }
    case MsgType::Chat:
        if (!r.u16(m.from) || !r.str(m.text, kMaxChatBytes)) return false;
        break;
    case MsgType::Leave:
    case MsgType::Full: break;
    default: return false;
    }
    if (!r.done()) return false;
    out = std::move(m);
    return true;
}

// ---- Room ----------------------------------------------------------------------

Room::Room(uint16_t hostId, const std::string& hostName) {
    info_.hostId = hostId;
    Player host;
    host.id = hostId;
    host.name = clampUtf8(hostName, kMaxNameBytes);
    info_.players.push_back(host);
}

Player* Room::find(uint16_t id) {
    for (Player& p : info_.players)
        if (p.id == id) return &p;
    return nullptr;
}

bool Room::join(uint16_t id, const std::string& name) {
    if (find(id)) return false;
    if (info_.players.size() >= static_cast<size_t>(kMaxPlayers)) return false;
    Player p;
    p.id = id;
    p.name = clampUtf8(name, kMaxNameBytes);
    if (p.name.empty()) p.name = "Player " + std::to_string(id);
    info_.players.push_back(p);
    touch();
    return true;
}

void Room::leave(uint16_t id) {
    if (id == info_.hostId) return; // the host leaving closes the room instead
    auto it = std::find_if(info_.players.begin(), info_.players.end(), [&](const Player& p) { return p.id == id; });
    if (it == info_.players.end()) return;
    info_.players.erase(it);
    touch();
    checkRoundOver();
}

bool Room::selectMap(const MapInfo& map) {
    if (info_.phase == Phase::Playing || map.empty()) return false;
    info_.phase = Phase::Lobby;
    info_.map = map;
    info_.map.title = clampUtf8(map.title, kMaxTextBytes);
    info_.map.artist = clampUtf8(map.artist, kMaxTextBytes);
    info_.map.version = clampUtf8(map.version, kMaxTextBytes);
    for (Player& p : info_.players) {
        p.ready = false;
        p.hasMap = p.id == info_.hostId;
        p.state = PlayerState::Idle;
    }
    touch();
    return true;
}

void Room::setReady(uint16_t id, bool ready, bool hasMap) {
    Player* p = find(id);
    if (!p || info_.phase != Phase::Lobby) return;
    if (id == info_.hostId) hasMap = !info_.map.empty();
    ready = ready && hasMap;
    if (p->ready == ready && p->hasMap == hasMap) return;
    p->ready = ready;
    p->hasMap = hasMap;
    touch();
}

bool Room::canStart() const {
    if (info_.phase != Phase::Lobby || info_.map.empty()) return false;
    for (const Player& p : info_.players) {
        if (!p.hasMap) return false;
        if (p.id != info_.hostId && !p.ready) return false;
    }
    return true;
}

bool Room::start() {
    if (!canStart()) return false;
    info_.phase = Phase::Playing;
    ++info_.round;
    for (Player& p : info_.players) {
        p.state = PlayerState::Playing;
        p.score = LiveScore{};
        p.ready = false;
    }
    touch();
    return true;
}

void Room::score(uint16_t id, const LiveScore& s, PlayerState state) {
    Player* p = find(id);
    if (!p || info_.phase != Phase::Playing || p->state != PlayerState::Playing) return;
    if (state == PlayerState::Idle) return;
    if (p->score == s && p->state == state) return;
    p->score = s;
    p->state = state;
    touch();
    checkRoundOver();
}

void Room::checkRoundOver() {
    if (info_.phase != Phase::Playing) return;
    for (const Player& p : info_.players)
        if (p.state == PlayerState::Playing) return;
    info_.phase = Phase::Results;
    touch();
}

void Room::backToLobby() {
    if (info_.phase == Phase::Lobby) return;
    info_.phase = Phase::Lobby;
    for (Player& p : info_.players) {
        p.ready = false;
        p.state = PlayerState::Idle;
    }
    touch();
}

std::vector<Player> Room::standings() const {
    std::vector<Player> out = info_.players;
    std::stable_sort(out.begin(), out.end(), [](const Player& a, const Player& b) {
        bool ai = a.state == PlayerState::Idle, bi = b.state == PlayerState::Idle;
        if (ai != bi) return bi; // players in the round first
        return a.score.score > b.score.score;
    });
    return out;
}

// ---- Session -------------------------------------------------------------------

Session::Session(Transport& t, const std::string& playerName)
    : transport_(t), host_(t.selfId() == t.hostId()), name_(clampUtf8(playerName, kMaxNameBytes)) {
    if (host_) hostRoom_ = Room(t.selfId(), name_);
}

bool Session::joined() const { return host_ || clientRoom_.find(selfId()) != nullptr; }

void Session::sendTo(uint16_t dst, const Message& m) { transport_.send(dst, encode(m)); }

void Session::update(double nowMs) {
    if (closed()) return;
    if (lastHeard_ < 0.0) lastHeard_ = nowMs;
    if (!transport_.connected()) {
        closed_ = host_ ? "The network closed." : "Lost the connection to the host.";
        return;
    }
    uint16_t src;
    std::string bytes;
    // Bounded so a flood cannot stall a frame.
    for (int i = 0; i < 64 && transport_.receive(src, bytes); ++i) {
        Message m;
        if (decode(bytes.data(), bytes.size(), m)) handle(src, m, nowMs);
        if (closed()) return;
    }
    if (host_) hostUpdate(nowMs);
    else clientUpdate(nowMs);
}

void Session::handle(uint16_t src, const Message& m, double nowMs) {
    if (host_) {
        if (src == selfId()) return;
        switch (m.type) {
        case MsgType::Hello:
            if (m.version != kProtocolVersion || (!hostRoom_.has(src) && !hostRoom_.join(src, m.name))) {
                Message full;
                full.type = MsgType::Full;
                sendTo(src, full);
            } else {
                lastRoomSent_ = -1e9; // answer with the room right away
                sentRevision_ = 0;
            }
            break;
        case MsgType::Ready: hostRoom_.setReady(src, m.ready, m.hasMap); break;
        case MsgType::Score:
            if (m.round == hostRoom_.info().round) hostRoom_.score(src, m.score, m.state);
            break;
        case MsgType::Leave: hostRoom_.leave(src); break;
        case MsgType::Chat: {
            if (!hostRoom_.has(src)) break;
            auto it = std::find_if(lastChat_.begin(), lastChat_.end(), [&](const auto& e) { return e.first == src; });
            if (it != lastChat_.end() && nowMs - it->second < kChatGapMs) break;
            if (it == lastChat_.end()) lastChat_.push_back({src, nowMs});
            else it->second = nowMs;
            if (!addChat(src, m.text)) break;
            Message out;
            out.type = MsgType::Chat;
            out.from = src;
            out.text = chat_.back().text;
            sendTo(kBroadcast, out);
            break;
        }
        default: break;
        }
        return;
    }
    if (src != transport_.hostId()) return;
    lastHeard_ = nowMs;
    switch (m.type) {
    case MsgType::Room:
        if (m.room.round != clientRoom_.round) lastState_ = PlayerState::Idle; // a new round
        clientRoom_ = m.room;
        break;
    case MsgType::Start:
        if (m.round > takenRound_ && m.round > pendingRound_) {
            pendingStart_ = true;
            pendingRound_ = m.round;
            pendingZeroAt_ = nowMs + m.delayMs;
        }
        break;
    case MsgType::Full: closed_ = "The room is full or runs another version of 3su."; break;
    case MsgType::Leave: closed_ = "The host closed the room."; break;
    case MsgType::Chat: addChat(m.from, m.text); break;
    default: break;
    }
}

bool Session::addChat(uint16_t from, const std::string& text) {
    std::string clean = clampUtf8(text, kMaxChatBytes);
    for (char& c : clean)
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7F) c = ' ';
    size_t a = clean.find_first_not_of(' '), b = clean.find_last_not_of(' ');
    if (a == std::string::npos) return false;
    const Player* p = room().find(from);
    chat_.push_back({from, p ? p->name : std::string("?"), clean.substr(a, b - a + 1)});
    if (chat_.size() > kChatLines) chat_.erase(chat_.begin());
    ++chatCount_;
    return true;
}

void Session::say(const std::string& text) {
    if (closed()) return;
    Message m;
    m.type = MsgType::Chat;
    m.from = selfId();
    m.text = clampUtf8(text, kMaxChatBytes);
    if (host_) {
        if (!addChat(selfId(), m.text)) return;
        m.text = chat_.back().text;
        sendTo(kBroadcast, m);
    } else {
        sendTo(transport_.hostId(), m); // shown once the host sends it back
    }
}

void Session::hostUpdate(double nowMs) {
    // Players whose console left the network.
    std::vector<uint16_t> peers = transport_.peers();
    std::vector<uint16_t> gone;
    for (const Player& p : hostRoom_.info().players)
        if (p.id != selfId() && std::find(peers.begin(), peers.end(), p.id) == peers.end()) gone.push_back(p.id);
    for (uint16_t id : gone) hostRoom_.leave(id);

    bool changed = hostRoom_.revision() != sentRevision_;
    if ((changed && nowMs - lastRoomSent_ >= 100.0) || nowMs - lastRoomSent_ >= 1000.0) {
        Message m;
        m.type = MsgType::Room;
        m.room = hostRoom_.info();
        sendTo(kBroadcast, m);
        sentRevision_ = hostRoom_.revision();
        lastRoomSent_ = nowMs;
    }
    if (startRound_ != 0 && startRound_ == hostRoom_.info().round && nowMs < startZeroAt_ &&
        nowMs - lastStartSent_ >= 200.0) {
        Message m;
        m.type = MsgType::Start;
        m.round = startRound_;
        m.delayMs = static_cast<uint32_t>(startZeroAt_ - nowMs);
        sendTo(kBroadcast, m);
        lastStartSent_ = nowMs;
    }
}

void Session::clientUpdate(double nowMs) {
    if (nowMs - lastHeard_ > kTimeoutMs) {
        closed_ = joined() ? "Lost the connection to the host." : "The host did not answer.";
        return;
    }
    if (!joined()) {
        if (nowMs - lastHello_ >= 500.0) {
            Message m;
            m.type = MsgType::Hello;
            m.name = name_;
            sendTo(transport_.hostId(), m);
            lastHello_ = nowMs;
        }
        return;
    }
    const Player* me = self();
    // The final state must reach the host even if a frame is lost.
    if (me && clientRoom_.phase == Phase::Playing && lastState_ != PlayerState::Idle &&
        lastState_ != PlayerState::Playing && me->state != lastState_ && nowMs - lastScoreSent_ >= 500.0)
        sendScore(lastScore_, lastState_, nowMs, true);
    if (me && clientRoom_.phase == Phase::Lobby) {
        bool ready = wantReady_ && haveMap_;
        if ((me->ready != ready || me->hasMap != haveMap_) && nowMs - lastReadySent_ >= 300.0) {
            Message m;
            m.type = MsgType::Ready;
            m.ready = ready;
            m.hasMap = haveMap_;
            sendTo(transport_.hostId(), m);
            lastReadySent_ = nowMs;
        }
    }
}

bool Session::selectMap(const MapInfo& map) {
    if (!host_) return false;
    return hostRoom_.selectMap(map);
}

bool Session::start(double nowMs, uint32_t delayMs) {
    if (!host_ || !hostRoom_.start()) return false;
    startRound_ = hostRoom_.info().round;
    startZeroAt_ = nowMs + delayMs;
    lastStartSent_ = -1e9;
    // The room goes out first so players see the round before the start.
    lastRoomSent_ = -1e9;
    hostUpdate(nowMs);
    pendingStart_ = true;
    pendingRound_ = startRound_;
    pendingZeroAt_ = startZeroAt_;
    return true;
}

void Session::backToLobby() {
    if (host_) hostRoom_.backToLobby();
}

void Session::setReady(bool ready, bool hasMap) {
    bool changed = ready != wantReady_ || hasMap != haveMap_;
    wantReady_ = ready;
    haveMap_ = hasMap;
    if (host_) hostRoom_.setReady(selfId(), ready, hasMap);
    else if (changed) lastReadySent_ = -1e9; // send on the next update
}

void Session::sendScore(const LiveScore& s, PlayerState state, double nowMs, bool force) {
    lastScore_ = s;
    lastState_ = state;
    if (!force && nowMs - lastScoreSent_ < 250.0) return;
    lastScoreSent_ = nowMs;
    if (host_) {
        hostRoom_.score(selfId(), s, state);
        return;
    }
    Message m;
    m.type = MsgType::Score;
    m.round = clientRoom_.round;
    m.score = s;
    m.state = state;
    sendTo(transport_.hostId(), m);
}

void Session::leave() {
    if (closed()) return;
    Message m;
    m.type = MsgType::Leave;
    sendTo(host_ ? kBroadcast : transport_.hostId(), m);
    closed_ = "You left the room.";
}

bool Session::takeStart(double& zeroAtMs, uint32_t& round) {
    if (!pendingStart_ || pendingRound_ <= takenRound_) return false;
    pendingStart_ = false;
    takenRound_ = pendingRound_;
    zeroAtMs = pendingZeroAt_;
    round = pendingRound_;
    return true;
}

} // namespace core::net
