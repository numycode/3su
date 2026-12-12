#include "multiplayer.hpp"

#include <algorithm>
#include <cctype>

#include "md5.hpp"
#include "mods.hpp"

namespace ui {
namespace {

std::string lowerCopy(const std::string& s) {
    std::string out = s;
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

} // namespace

Multiplayer::~Multiplayer() { shutdown(); }

void Multiplayer::shutdown() {
    if (scanThread_) {
        threadJoin(scanThread_, U64_MAX);
        threadFree(scanThread_);
        scanThread_ = nullptr;
    }
    leave();
    link_.shutdown();
    relay_.disconnect();
}

void Multiplayer::resetRoomState() {
    closedReason_.clear();
    roomMd5_.clear();
    roomSong_ = -1;
    wantReady_ = false;
    beaconTitle_.clear();
}

bool Multiplayer::connectOnline(const std::string& address, const std::string& playerName, std::string* error) {
    if (scanBusy_) return false;
    leave();
    link_.shutdown(); // local wireless and the internet do not mix
    onlineName_ = playerName;
    onlineAddress_ = address;
    onlinePending_ = false;
    rejoinCode_.clear();
    return relay_.connect(address, playerName, error);
}

void Multiplayer::disconnectOnline() {
    rejoinCode_.clear();
    leave();
    relay_.disconnect();
    onlinePending_ = false;
}

std::string Multiplayer::takeOnlineError() {
    std::string e = relay_.client().error();
    if (e.empty() && relay_.state() == platform::RelayLink::State::Failed) e = relay_.error();
    relay_.client().clearError();
    return e;
}

void Multiplayer::refreshOnlineRooms() {
    if (relay_.state() == platform::RelayLink::State::Online) relay_.client().requestList();
}

bool Multiplayer::hostOnline(bool isPublic, std::string* error) {
    if (relay_.state() != platform::RelayLink::State::Online || onlinePending_ || session_) {
        if (error) *error = "Not connected to the server.";
        return false;
    }
    relay_.client().clearError();
    relay_.client().createRoom(onlineName_ + "'s room", isPublic);
    onlinePending_ = true;
    return true;
}

bool Multiplayer::joinOnline(const std::string& code, std::string* error) {
    if (relay_.state() != platform::RelayLink::State::Online || onlinePending_ || session_) {
        if (error) *error = "Not connected to the server.";
        return false;
    }
    if (!core::relay::validCode(core::relay::normalizeCode(code))) {
        if (error) *error = "That is not a room code.";
        return false;
    }
    relay_.client().clearError();
    relay_.client().joinRoom(code);
    onlinePending_ = true;
    return true;
}

double Multiplayer::nowMs() { return static_cast<double>(svcGetSystemTick()) / (SYSCLOCK_ARM11 / 1000.0); }

void Multiplayer::scanThread(void* arg) {
    auto* self = static_cast<Multiplayer*>(arg);
    std::vector<platform::LanRoom> found;
    std::string error;
    // Two passes: a room that was just created can miss the first one.
    for (int pass = 0; pass < 2 && found.empty(); ++pass) {
        if (!self->link_.scan(found, &error)) break;
    }
    self->rooms_ = std::move(found);
    self->scanError_ = error;
    self->scanFinished_ = true;
    self->scanBusy_ = false;
}

bool Multiplayer::startScan(std::string* error) {
    if (scanBusy_ || session_) return false;
    relay_.disconnect();
    if (scanThread_) {
        threadJoin(scanThread_, U64_MAX);
        threadFree(scanThread_);
        scanThread_ = nullptr;
    }
    if (!link_.init(error)) return false;
    link_.close();
    rooms_.clear();
    scanError_.clear();
    scanFinished_ = false;
    scanBusy_ = true;
    s32 prio = 0x30;
    svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    scanThread_ = threadCreate(scanThread, this, 32 * 1024, prio + 1, -1, false);
    if (!scanThread_) {
        scanBusy_ = false;
        if (error) *error = "Cannot start the room search.";
        return false;
    }
    return true;
}

std::string Multiplayer::defaultName() {
    if (!defaultName_.empty()) return defaultName_;
    std::string error;
    std::string name;
    if (link_.init(&error)) name = link_.consoleUserName();
    defaultName_ = name.empty() ? "Player" : name;
    return defaultName_;
}

bool Multiplayer::host(const std::string& playerName, std::string* error) {
    if (scanBusy_) return false;
    leave();
    relay_.disconnect();
    if (!link_.init(error) || !link_.host(error)) return false;
    session_ = std::make_unique<core::net::Session>(link_, playerName);
    online_ = false;
    resetRoomState();
    link_.setBeaconInfo(playerName, "");
    return true;
}

bool Multiplayer::join(size_t roomIndex, const std::string& playerName, std::string* error) {
    if (scanBusy_ || roomIndex >= rooms_.size()) return false;
    leave();
    relay_.disconnect();
    if (!link_.init(error) || !link_.join(rooms_[roomIndex], error)) return false;
    session_ = std::make_unique<core::net::Session>(link_, playerName);
    online_ = false;
    resetRoomState();
    return true;
}

void Multiplayer::leave() {
    if (session_) {
        session_->leave();
        // Give the Leave frame a moment to go out before the network closes.
        for (int i = 0; i < 3; ++i) session_->update(nowMs());
        if (closedReason_.empty() && session_->closedReason() != "You left the room.")
            closedReason_ = session_->closedReason();
        session_.reset();
    }
    if (online_ || onlinePending_) {
        // Stay connected to the server, back in its lobby.
        relay_.client().leaveRoom();
        relay_.pump(nowMs());
        online_ = false;
        onlinePending_ = false;
    } else {
        link_.close();
    }
    roomSong_ = -1;
    roomMd5_.clear();
}

std::string Multiplayer::takeClosedReason() {
    std::string r = closedReason_;
    closedReason_.clear();
    return r;
}

void Multiplayer::findRoomSong(const platform::ScanResult& library) {
    const core::net::MapInfo& map = session_->room().map;
    if (map.md5 == roomMd5_) return;
    roomMd5_ = map.md5;
    roomSong_ = -1;
    if (map.empty()) return;
    // Only hash beatmaps whose metadata matches, so this stays quick on big
    // libraries.
    const std::string title = lowerCopy(map.title), version = lowerCopy(map.version);
    for (size_t i = 0; i < library.songs.size(); ++i) {
        const platform::SongEntry& s = library.songs[i];
        if (lowerCopy(s.meta.version) != version) continue;
        if (lowerCopy(s.meta.title) != title && lowerCopy(s.meta.titleUnicode) != title) continue;
        auto it = md5Cache_.find(s.osuPath);
        if (it == md5Cache_.end()) it = md5Cache_.emplace(s.osuPath, core::md5File(s.osuPath)).first;
        if (it->second == map.md5) {
            roomSong_ = static_cast<int>(i);
            return;
        }
    }
}

void Multiplayer::update(const platform::ScanResult& library) {
    if (relay_.state() != platform::RelayLink::State::Off) {
        relay_.pump(nowMs());
        core::relay::Client& c = relay_.client();
        if (onlinePending_) {
            if (c.state() == core::relay::Client::State::InRoom) {
                onlinePending_ = false;
                online_ = true;
                session_ = std::make_unique<core::net::Session>(c, onlineName_);
                resetRoomState();
            } else if (!c.error().empty() || relay_.state() == platform::RelayLink::State::Failed) {
                onlinePending_ = false; // the lobby shows takeOnlineError()
            }
        }
    }
    updateRejoin();
    if (!session_) return;
    session_->update(nowMs());
    if (online_ && relay_.state() == platform::RelayLink::State::Failed && !session_->closed()) {
        closedReason_ = relay_.error();
        // A player (not the host: its room is gone) tries to get back in.
        if (!session_->isHost() && !roomCode().empty()) {
            rejoinCode_ = roomCode();
            rejoinTries_ = 3;
            rejoinAt_ = nowMs();
            closedReason_ = "Lost the connection. Getting back into the room...";
        }
        session_.reset();
        online_ = false;
        roomSong_ = -1;
        roomMd5_.clear();
        return;
    }
    if (session_->closed()) {
        closedReason_ = session_->closedReason();
        session_.reset();
        if (online_) {
            relay_.client().leaveRoom();
            online_ = false;
        } else {
            link_.close();
        }
        roomSong_ = -1;
        roomMd5_.clear();
        return;
    }
    findRoomSong(library);
    if (session_->isHost()) {
        const auto& map = session_->room().map;
        std::string title = map.empty() ? std::string() : map.artist + " - " + map.title;
        if (title != beaconTitle_) {
            beaconTitle_ = title;
            if (online_) {
                const core::net::Player* me = session_->self();
                std::string listed = title.empty() ? (me ? me->name : std::string()) + "'s room" : title;
                relay_.client().setTitle(listed);
            } else {
                const core::net::Player* me = session_->self();
                link_.setBeaconInfo(me ? me->name : std::string(), title);
            }
        }
    } else if (session_->joined()) {
        session_->setReady(wantReady_, roomSong_ >= 0);
    }
}

void Multiplayer::updateRejoin() {
    using LS = platform::RelayLink::State;
    if (rejoinCode_.empty() || session_ || onlinePending_) return;
    LS st = relay_.state();
    if (st == LS::Online) {
        std::string code = rejoinCode_;
        rejoinCode_.clear();
        joinOnline(code, nullptr); // a new player id; mid-round, the host lets us in for the next round
        return;
    }
    if (st == LS::Connecting || nowMs() < rejoinAt_) return;
    if (rejoinTries_-- <= 0) {
        rejoinCode_.clear();
        relay_.disconnect();
        closedReason_ = "Could not get back into the room.";
        return;
    }
    relay_.disconnect();
    relay_.connect(onlineAddress_, onlineName_, nullptr);
    rejoinAt_ = nowMs() + 5000.0;
}

bool Multiplayer::offerSong(const platform::ScanResult& library, int index, uint32_t mods) {
    if (!session_ || !session_->isHost() || index < 0 || index >= static_cast<int>(library.songs.size())) return false;
    const platform::SongEntry& s = library.songs[static_cast<size_t>(index)];
    auto it = md5Cache_.find(s.osuPath);
    if (it == md5Cache_.end()) it = md5Cache_.emplace(s.osuPath, core::md5File(s.osuPath)).first;
    if (it->second.empty()) return false;
    core::net::MapInfo map;
    map.md5 = it->second;
    map.title = s.meta.title;
    map.artist = s.meta.artist;
    map.version = s.meta.version;
    // Autoplay would not be much of a match.
    core::ModSet set = core::ModSet::fromBits(mods);
    set.set(core::Mod::Autoplay, false);
    map.mods = set.bits();
    return session_->selectMap(map);
}

void Multiplayer::setReady(bool ready) {
    wantReady_ = ready;
    if (session_ && !session_->isHost()) session_->setReady(ready, roomSong_ >= 0);
}

bool Multiplayer::takeStart(u64& zeroTick) {
    if (!session_) return false;
    double zeroAt = 0.0;
    uint32_t round = 0;
    if (!session_->takeStart(zeroAt, round)) return false;
    double delayMs = std::max(0.0, zeroAt - nowMs());
    zeroTick = svcGetSystemTick() + static_cast<u64>(delayMs * (SYSCLOCK_ARM11 / 1000.0));
    wantReady_ = false;
    return true;
}

void Multiplayer::reportScore(const core::ScoreState& s, core::net::PlayerState state, bool force) {
    if (!session_) return;
    core::net::LiveScore l;
    l.score = static_cast<uint32_t>(std::clamp<int64_t>(s.score, 0, 0xFFFFFFFF));
    auto c16 = [](int v) { return static_cast<uint16_t>(std::clamp(v, 0, 0xFFFF)); };
    l.combo = c16(s.combo);
    l.maxCombo = c16(s.maxCombo);
    l.accuracy = static_cast<uint16_t>(std::clamp(s.accuracy, 0.0, 1.0) * 10000.0 + 0.5);
    l.health = static_cast<uint8_t>(std::clamp(s.health, 0.0, 1.0) * 255.0 + 0.5);
    l.great = c16(s.great);
    l.ok = c16(s.ok);
    l.meh = c16(s.meh);
    l.miss = c16(s.miss);
    session_->sendScore(l, state, nowMs(), force);
}

} // namespace ui
