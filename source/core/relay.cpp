#include "relay.hpp"

#include <algorithm>
#include <cctype>

namespace core::relay {
namespace {

const char kCodeAlphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";

class Writer {
public:
    void u8(uint8_t v) { out.push_back(static_cast<char>(v)); }
    void u16(uint16_t v) {
        u8(static_cast<uint8_t>(v));
        u8(static_cast<uint8_t>(v >> 8));
    }
    void str(const std::string& s, size_t max) {
        std::string c = core::net::clampUtf8(s, std::min<size_t>(max, 255));
        u8(static_cast<uint8_t>(c.size()));
        out += c;
    }
    void bytes(const std::string& s) { out += s; }
    std::string out;
};

class Reader {
public:
    Reader(const uint8_t* p, size_t n) : p_(p), n_(n) {}
    bool u8(uint8_t& v) {
        if (pos_ + 1 > n_) return false;
        v = p_[pos_++];
        return true;
    }
    bool u16(uint16_t& v) {
        uint8_t a, b;
        if (!u8(a) || !u8(b)) return false;
        v = static_cast<uint16_t>(a | (b << 8));
        return true;
    }
    bool str(std::string& s, size_t max) {
        uint8_t len;
        if (!u8(len) || len > max || pos_ + len > n_) return false;
        s.assign(reinterpret_cast<const char*>(p_ + pos_), len);
        pos_ += len;
        return true;
    }
    void rest(std::string& s) {
        s.assign(reinterpret_cast<const char*>(p_ + pos_), n_ - pos_);
        pos_ = n_;
    }
    bool done() const { return pos_ == n_; }

private:
    const uint8_t* p_;
    size_t n_;
    size_t pos_ = 0;
};

constexpr size_t kMaxMessage = 120;

} // namespace

std::string encodeFrame(const Frame& f) {
    Writer w;
    w.u8(static_cast<uint8_t>(f.type));
    switch (f.type) {
    case Type::Hello:
        w.u8(f.version);
        w.str(f.text, core::net::kMaxNameBytes);
        break;
    case Type::Create:
        w.u8(f.isPublic ? 1 : 0);
        w.str(f.text, kMaxTitleBytes);
        break;
    case Type::SetTitle: w.str(f.text, kMaxTitleBytes); break;
    case Type::Join: w.str(f.text, kCodeLength); break;
    case Type::Send:
    case Type::Data:
        w.u16(f.node);
        w.bytes(f.payload.substr(0, core::net::kMaxPacket));
        break;
    case Type::Rooms: {
        size_t n = std::min<size_t>(f.rooms.size(), kMaxListedRooms);
        w.u8(static_cast<uint8_t>(n));
        for (size_t i = 0; i < n; ++i) {
            const RoomListing& r = f.rooms[i];
            w.str(r.code, kCodeLength);
            w.str(r.hostName, core::net::kMaxNameBytes);
            w.str(r.title, kMaxTitleBytes);
            w.u8(r.players);
            w.u8(r.maxPlayers);
        }
        break;
    }
    case Type::Joined:
        w.str(f.code, kCodeLength);
        w.u16(f.node);
        w.u16(f.hostNode);
        break;
    case Type::Peers: {
        size_t n = std::min<size_t>(f.peers.size(), core::net::kMaxPlayers);
        w.u8(static_cast<uint8_t>(n));
        for (size_t i = 0; i < n; ++i) w.u16(f.peers[i]);
        break;
    }
    case Type::Error:
    case Type::Closed: w.str(f.text, kMaxMessage); break;
    case Type::List:
    case Type::Leave:
    case Type::Ping:
    case Type::Welcome:
    case Type::Pong: break;
    }
    std::string out;
    uint16_t len = static_cast<uint16_t>(w.out.size());
    out.push_back(static_cast<char>(len & 0xFF));
    out.push_back(static_cast<char>(len >> 8));
    return out + w.out;
}

bool decodeFrame(const void* data, size_t size, Frame& out) {
    if (!data || size < 1 || size > kMaxFrame) return false;
    Reader r(static_cast<const uint8_t*>(data), size);
    uint8_t type;
    r.u8(type);
    Frame f;
    f.type = static_cast<Type>(type);
    switch (f.type) {
    case Type::Hello:
        if (!r.u8(f.version) || !r.str(f.text, core::net::kMaxNameBytes)) return false;
        break;
    case Type::Create: {
        uint8_t pub;
        if (!r.u8(pub) || pub > 1 || !r.str(f.text, kMaxTitleBytes)) return false;
        f.isPublic = pub == 1;
        break;
    }
    case Type::SetTitle:
        if (!r.str(f.text, kMaxTitleBytes)) return false;
        break;
    case Type::Join:
        if (!r.str(f.text, kCodeLength)) return false;
        break;
    case Type::Send:
    case Type::Data:
        if (!r.u16(f.node)) return false;
        r.rest(f.payload);
        if (f.payload.empty() || f.payload.size() > core::net::kMaxPacket) return false;
        break;
    case Type::Rooms: {
        uint8_t n;
        if (!r.u8(n) || n > kMaxListedRooms) return false;
        for (uint8_t i = 0; i < n; ++i) {
            RoomListing l;
            if (!r.str(l.code, kCodeLength) || !r.str(l.hostName, core::net::kMaxNameBytes) ||
                !r.str(l.title, kMaxTitleBytes) || !r.u8(l.players) || !r.u8(l.maxPlayers))
                return false;
            f.rooms.push_back(l);
        }
        break;
    }
    case Type::Joined:
        if (!r.str(f.code, kCodeLength) || !r.u16(f.node) || !r.u16(f.hostNode)) return false;
        break;
    case Type::Peers: {
        uint8_t n;
        if (!r.u8(n) || n > core::net::kMaxPlayers) return false;
        for (uint8_t i = 0; i < n; ++i) {
            uint16_t id;
            if (!r.u16(id)) return false;
            f.peers.push_back(id);
        }
        break;
    }
    case Type::Error:
    case Type::Closed:
        if (!r.str(f.text, kMaxMessage)) return false;
        break;
    case Type::List:
    case Type::Leave:
    case Type::Ping:
    case Type::Welcome:
    case Type::Pong: break;
    default: return false;
    }
    if (!r.done()) return false;
    out = std::move(f);
    return true;
}

void StreamDecoder::feed(const void* data, size_t size) {
    // Drop what was consumed before growing the buffer.
    if (pos_ > 0 && pos_ * 2 >= buf_.size()) {
        buf_.erase(0, pos_);
        pos_ = 0;
    }
    buf_.append(static_cast<const char*>(data), size);
}

bool StreamDecoder::next(std::string& frame) {
    if (error_ || buf_.size() - pos_ < 2) return false;
    size_t len = static_cast<uint8_t>(buf_[pos_]) | (static_cast<size_t>(static_cast<uint8_t>(buf_[pos_ + 1])) << 8);
    if (len == 0 || len > kMaxFrame) {
        error_ = true;
        return false;
    }
    if (buf_.size() - pos_ < 2 + len) return false;
    frame.assign(buf_, pos_ + 2, len);
    pos_ += 2 + len;
    if (pos_ == buf_.size()) {
        buf_.clear();
        pos_ = 0;
    }
    return true;
}

bool validCode(const std::string& code) {
    if (code.size() != kCodeLength) return false;
    for (char c : code)
        if (std::string(kCodeAlphabet).find(c) == std::string::npos || c == '\0') return false;
    return true;
}

std::string normalizeCode(const std::string& typed) {
    std::string out;
    for (char c : typed) {
        if (c == ' ' || c == '-') continue;
        out += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return out;
}

bool parseServerAddress(const std::string& text, std::string& host, uint16_t& port) {
    std::string t;
    for (char c : text)
        if (!std::isspace(static_cast<unsigned char>(c))) t += c;
    host.clear();
    port = kDefaultPort;
    if (t.empty() || t.size() > 253 + 7) return false;
    std::string portText;
    if (t[0] == '[') {
        size_t close = t.find(']');
        if (close == std::string::npos) return false;
        host = t.substr(1, close - 1);
        if (close + 1 < t.size()) {
            if (t[close + 1] != ':') return false;
            portText = t.substr(close + 2);
            if (portText.empty()) return false;
        }
    } else {
        size_t colon = t.find(':');
        if (colon != std::string::npos && t.find(':', colon + 1) != std::string::npos) {
            host = t; // a bare IPv6 address
        } else if (colon != std::string::npos) {
            host = t.substr(0, colon);
            portText = t.substr(colon + 1);
            if (portText.empty()) return false;
        } else {
            host = t;
        }
    }
    if (host.empty()) return false;
    for (char c : host)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-' || c == ':')) return false;
    if (!portText.empty()) {
        if (portText.size() > 5) return false;
        unsigned long v = 0;
        for (char c : portText) {
            if (!std::isdigit(static_cast<unsigned char>(c))) return false;
            v = v * 10 + static_cast<unsigned long>(c - '0');
        }
        if (v == 0 || v > 65535) return false;
        port = static_cast<uint16_t>(v);
    }
    return true;
}

// ---- Client --------------------------------------------------------------------

void Client::push(const Frame& f) {
    out_ += encodeFrame(f);
    sentSinceTick_ = true;
}

void Client::start(const std::string& playerName) {
    Frame f;
    f.type = Type::Hello;
    f.text = playerName;
    push(f);
}

std::string Client::takeOutgoing() {
    std::string out;
    out.swap(out_);
    return out;
}

void Client::tick(double nowMs) {
    if (sentSinceTick_) {
        lastSent_ = nowMs;
        sentSinceTick_ = false;
    }
    // The relay drops connections that stay silent for 30 s.
    if (state_ != State::Failed && nowMs - lastSent_ > 5000.0) {
        Frame f;
        f.type = Type::Ping;
        push(f);
        lastSent_ = nowMs;
        sentSinceTick_ = false;
    }
}

void Client::feed(const void* data, size_t size) {
    in_.feed(data, size);
    std::string bytes;
    while (in_.next(bytes)) {
        Frame f;
        if (decodeFrame(bytes.data(), bytes.size(), f)) handle(f);
    }
    if (in_.error()) markLost("The server sent something 3su does not understand.");
}

void Client::handle(const Frame& f) {
    switch (f.type) {
    case Type::Welcome:
        if (state_ == State::Connecting) state_ = State::Ready;
        break;
    case Type::Rooms:
        rooms_ = f.rooms;
        listNew_ = true;
        break;
    case Type::Joined:
        state_ = State::InRoom;
        code_ = f.code;
        self_ = f.node;
        host_ = f.hostNode;
        peers_.clear();
        inbox_.clear();
        closed_.clear();
        break;
    case Type::Peers: peers_ = f.peers; break;
    case Type::Data:
        if (state_ == State::InRoom && inbox_.size() < 256) inbox_.push_back({f.node, f.payload});
        break;
    case Type::Error: error_ = f.text; break;
    case Type::Closed:
        if (state_ == State::InRoom) state_ = State::Ready;
        closed_ = f.text.empty() ? std::string("The room closed.") : f.text;
        code_.clear();
        peers_.clear();
        break;
    default: break;
    }
}

void Client::markLost(const std::string& why) {
    state_ = State::Failed;
    if (error_.empty()) error_ = why;
    if (closed_.empty()) closed_ = why;
}

void Client::requestList() {
    Frame f;
    f.type = Type::List;
    push(f);
}

bool Client::listUpdated() {
    bool n = listNew_;
    listNew_ = false;
    return n;
}

void Client::createRoom(const std::string& title, bool isPublic) {
    Frame f;
    f.type = Type::Create;
    f.text = title;
    f.isPublic = isPublic;
    push(f);
}

void Client::joinRoom(const std::string& code) {
    Frame f;
    f.type = Type::Join;
    f.text = normalizeCode(code);
    push(f);
}

void Client::setTitle(const std::string& title) {
    Frame f;
    f.type = Type::SetTitle;
    f.text = title;
    push(f);
}

void Client::leaveRoom() {
    if (state_ != State::InRoom) return;
    Frame f;
    f.type = Type::Leave;
    push(f);
    state_ = State::Ready;
    code_.clear();
    peers_.clear();
    inbox_.clear();
}

std::vector<uint16_t> Client::peers() const {
    std::vector<uint16_t> out;
    for (uint16_t p : peers_)
        if (p != self_) out.push_back(p);
    return out;
}

void Client::send(uint16_t dst, const std::string& bytes) {
    if (state_ != State::InRoom || bytes.empty() || bytes.size() > core::net::kMaxPacket) return;
    Frame f;
    f.type = Type::Send;
    f.node = dst;
    f.payload = bytes;
    push(f);
}

bool Client::receive(uint16_t& src, std::string& bytes) {
    if (inbox_.empty()) return false;
    src = inbox_.front().first;
    bytes = std::move(inbox_.front().second);
    inbox_.pop_front();
    return true;
}

} // namespace core::relay
