#pragma once

// Multiplayer glue between the screens and a core::net::Session: the local
// wireless link (UDS) or a 3su relay server for online rooms, the room
// search, finding the room's beatmap in the library and live scores.

#include <3ds.h>

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "netplay.hpp"
#include "relay_link.hpp"
#include "score.hpp"
#include "storage.hpp"
#include "uds_link.hpp"

namespace ui {

class Multiplayer {
public:
    ~Multiplayer();
    // Leaves any room and stops local wireless (before the app exits).
    void shutdown();

    static double nowMs();

    bool inRoom() const { return session_ != nullptr; }
    core::net::Session* session() { return session_.get(); }
    const core::net::Session* session() const { return session_.get(); }

    // Room search (local wireless). Runs on a worker thread.
    bool startScan(std::string* error);
    bool scanning() const { return scanBusy_; }
    bool scanDone() const { return scanFinished_; }
    const std::vector<platform::LanRoom>& rooms() const { return rooms_; }
    const std::string& scanError() const { return scanError_; }

    // ---- Online rooms (a 3su relay server; see server/README.md) ----
    bool connectOnline(const std::string& address, const std::string& playerName, std::string* error);
    void disconnectOnline();
    platform::RelayLink::State onlineState() const { return relay_.state(); }
    // The last error from the server ("" if none); cleared by the call.
    std::string takeOnlineError();
    void refreshOnlineRooms();
    const std::vector<core::relay::RoomListing>& onlineRooms() const { return relay_.client().rooms(); }
    bool hostOnline(bool isPublic, std::string* error);
    bool joinOnline(const std::string& code, std::string* error);
    // Waiting for the server to put us in a room.
    bool onlinePending() const { return onlinePending_; }
    bool isOnline() const { return online_; }
    // The library was reordered or rescanned: find the room's map again.
    void libraryChanged() { roomMd5_.clear(); roomSong_ = -1; }
    // A player whose connection dropped is getting back into the same room.
    bool rejoining() const { return !rejoinCode_.empty(); }
    // The room code to share with friends ("" outside an online room).
    std::string roomCode() const { return online_ && session_ ? relay_.client().roomCode() : std::string(); }

    // ---- Local wireless ----
    bool host(const std::string& playerName, std::string* error);
    bool join(size_t roomIndex, const std::string& playerName, std::string* error);
    // Leaves (or closes) the room and the network.
    void leave();
    // Why the last room ended, for the lobby ("" if none).
    std::string takeClosedReason();

    // Every frame, on any screen.
    void update(const platform::ScanResult& library);

    // The library index of the room's beatmap (-1 if this console lacks it).
    int roomSong() const { return roomSong_; }
    // Host: offer a song from the library as the room's map, with these mods.
    bool offerSong(const platform::ScanResult& library, int index, uint32_t mods);
    // Player: wants to be ready (sent once the map is found).
    void setReady(bool ready);
    bool wantsReady() const { return wantReady_; }

    // A round is starting: the play screen begins with its time zero at
    // `zeroTick` (svcGetSystemTick). True once per round.
    bool takeStart(u64& zeroTick);

    // Live score from the play screen; `state` Playing while it runs.
    void reportScore(const core::ScoreState& s, core::net::PlayerState state, bool force = false);

    // The console's user name, for the room.
    std::string defaultName();

private:
    static void scanThread(void* arg);
    void findRoomSong(const platform::ScanResult& library);

    void resetRoomState();

    platform::UdsLink link_;
    platform::RelayLink relay_;
    bool online_ = false;        // the session runs over relay_
    bool onlinePending_ = false; // asked the server for a room
    std::string onlineName_;
    std::string onlineAddress_;
    std::string rejoinCode_; // reconnect: the room to join again
    int rejoinTries_ = 0;
    double rejoinAt_ = 0.0;
    void updateRejoin();
    std::string defaultName_;
    std::unique_ptr<core::net::Session> session_;
    std::string closedReason_;

    Thread scanThread_ = nullptr;
    volatile bool scanBusy_ = false;
    volatile bool scanFinished_ = false;
    std::vector<platform::LanRoom> rooms_;
    std::string scanError_;

    std::string roomMd5_;  // map we looked up last
    int roomSong_ = -1;
    bool wantReady_ = false;
    std::string beaconTitle_;
    std::unordered_map<std::string, std::string> md5Cache_; // .osu path -> md5
};

} // namespace ui
