#pragma once

// 3DS local wireless (UDS) as a core::net::Transport: host a network that
// other consoles running 3su can see, or scan for one and join it. No
// internet and no access point are involved.

#include <3ds.h>

#include <string>
#include <vector>

#include "netplay.hpp"

namespace platform {

struct LanRoom {
    std::string hostName; // from the beacon
    std::string title;    // the room's map, if one is chosen
    int players = 0, maxPlayers = 0;
    udsNetworkStruct network;
};

class UdsLink : public core::net::Transport {
public:
    ~UdsLink() override;

    // Starts UDS (once). False when the wireless is off or unavailable.
    bool init(std::string* error);
    void shutdown();

    bool host(std::string* error);
    // Blocking beacon scan (about a second); run it off the main thread.
    bool scan(std::vector<LanRoom>& out, std::string* error);
    bool join(const LanRoom& room, std::string* error);
    void close(); // leave or close the network (UDS stays initialised)
    // The host advertises the room's map in its beacon.
    void setBeaconInfo(const std::string& hostName, const std::string& title);
    // The console's user name (System Settings), "" if unknown.
    std::string consoleUserName() const;

    // core::net::Transport
    uint16_t selfId() const override;
    uint16_t hostId() const override { return UDS_HOST_NETWORKNODEID; }
    bool connected() const override;
    std::vector<uint16_t> peers() const override;
    void send(uint16_t dst, const std::string& bytes) override;
    bool receive(uint16_t& src, std::string& bytes) override;

private:
    bool inited_ = false;
    bool active_ = false;
    bool hosting_ = false;
    udsBindContext bind_{};
    mutable udsConnectionStatus status_{};
    mutable u64 statusTick_ = 0;
    const udsConnectionStatus& status() const;
};

} // namespace platform
