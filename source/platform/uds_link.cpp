#include "uds_link.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace platform {
namespace {

// Unique to 3su, so only other 3su consoles see the network.
constexpr u32 kCommId = 0x33537531; // "3Su1"
constexpr u8 kId8 = 1;              // network type: multiplayer room
constexpr u8 kDataChannel = 1;
// Not a secret: it only keeps other UDS software from joining by accident.
const char kPassphrase[] = "3su local multiplayer v1";
constexpr char kBeaconMagic[4] = {'3', 'S', 'U', '1'};

std::string resultText(const char* what, Result r) {
    char buf[96];
    std::snprintf(buf, sizeof(buf), "%s failed (0x%08lX).", what, static_cast<unsigned long>(r));
    return buf;
}

} // namespace

UdsLink::~UdsLink() { shutdown(); }

bool UdsLink::init(std::string* error) {
    if (inited_) return true;
    Result r = udsInit(0x3000, nullptr);
    if (R_FAILED(r)) {
        if (error) *error = resultText("Starting local wireless", r) + " Is the wireless switched on?";
        return false;
    }
    inited_ = true;
    return true;
}

void UdsLink::shutdown() {
    close();
    if (inited_) udsExit();
    inited_ = false;
}

bool UdsLink::host(std::string* error) {
    close();
    udsNetworkStruct net;
    udsGenerateDefaultNetworkStruct(&net, kCommId, kId8, static_cast<u8>(core::net::kMaxPlayers));
    Result r = udsCreateNetwork(&net, kPassphrase, sizeof(kPassphrase), &bind_, kDataChannel, UDS_DEFAULT_RECVBUFSIZE);
    if (R_FAILED(r)) {
        if (error) *error = resultText("Creating the room", r);
        return false;
    }
    active_ = true;
    hosting_ = true;
    statusTick_ = 0;
    return true;
}

bool UdsLink::scan(std::vector<LanRoom>& out, std::string* error) {
    out.clear();
    const size_t bufSize = 0x4000;
    void* buf = std::malloc(bufSize);
    if (!buf) return false;
    udsNetworkScanInfo* networks = nullptr;
    size_t total = 0;
    Result r = udsScanBeacons(buf, bufSize, &networks, &total, kCommId, kId8, nullptr, false);
    std::free(buf);
    if (R_FAILED(r)) {
        if (error) *error = resultText("Searching for rooms", r);
        return false;
    }
    for (size_t i = 0; i < total; ++i) {
        LanRoom room;
        room.network = networks[i].network;
        room.players = networks[i].network.total_nodes;
        room.maxPlayers = networks[i].network.max_nodes;
        char name[64] = {};
        if (udsCheckNodeInfoInitialized(&networks[i].nodes[0]) &&
            R_SUCCEEDED(udsGetNodeInfoUsername(&networks[i].nodes[0], name)))
            room.hostName = name;
        // Beacon appdata: magic, then "host name\0map title".
        u8 app[0xC8] = {};
        size_t size = 0;
        if (R_SUCCEEDED(udsGetNetworkStructApplicationData(&networks[i].network, app, sizeof(app), &size)) &&
            size > sizeof(kBeaconMagic) && std::memcmp(app, kBeaconMagic, sizeof(kBeaconMagic)) == 0) {
            std::string text(reinterpret_cast<const char*>(app + sizeof(kBeaconMagic)), size - sizeof(kBeaconMagic));
            size_t zero = text.find('\0');
            if (zero != std::string::npos) {
                if (zero > 0) room.hostName = text.substr(0, zero);
                room.title = text.substr(zero + 1);
                size_t end = room.title.find('\0');
                if (end != std::string::npos) room.title.resize(end);
            }
        }
        out.push_back(room);
    }
    std::free(networks);
    return true;
}

bool UdsLink::join(const LanRoom& room, std::string* error) {
    close();
    Result r = 0;
    // Joining right after a scan sometimes fails once; try a few times.
    for (int attempt = 0; attempt < 5; ++attempt) {
        r = udsConnectNetwork(&room.network, kPassphrase, sizeof(kPassphrase), &bind_, UDS_BROADCAST_NETWORKNODEID,
                              UDSCONTYPE_Client, kDataChannel, UDS_DEFAULT_RECVBUFSIZE);
        if (R_SUCCEEDED(r)) break;
    }
    if (R_FAILED(r)) {
        if (error) *error = resultText("Joining the room", r);
        return false;
    }
    active_ = true;
    hosting_ = false;
    statusTick_ = 0;
    return true;
}

void UdsLink::close() {
    if (!active_) return;
    // Same order as the libctru UDS example: leave the network, then unbind.
    if (hosting_) udsDestroyNetwork();
    else udsDisconnectNetwork();
    udsUnbind(&bind_);
    active_ = false;
    hosting_ = false;
    std::memset(&status_, 0, sizeof(status_));
}

std::string UdsLink::consoleUserName() const {
    if (!inited_) return "";
    udsNodeInfo info;
    char name[64] = {};
    if (R_FAILED(udsGenerateNodeInfo(&info, nullptr)) || R_FAILED(udsGetNodeInfoUsername(&info, name))) return "";
    return name;
}

void UdsLink::setBeaconInfo(const std::string& hostName, const std::string& title) {
    if (!active_ || !hosting_) return;
    std::string data(kBeaconMagic, sizeof(kBeaconMagic));
    data += core::net::clampUtf8(hostName, 40);
    data += '\0';
    data += core::net::clampUtf8(title, 0xC8 - data.size() - 1);
    udsSetApplicationData(data.data(), data.size());
}

const udsConnectionStatus& UdsLink::status() const {
    // Asking NWM every call would be slow; a few times a second is plenty.
    u64 now = svcGetSystemTick();
    if (active_ && (statusTick_ == 0 || now - statusTick_ > SYSCLOCK_ARM11 / 4)) {
        udsConnectionStatus st;
        if (R_SUCCEEDED(udsGetConnectionStatus(&st))) status_ = st;
        statusTick_ = now;
    }
    return status_;
}

uint16_t UdsLink::selfId() const {
    if (!active_) return 0;
    if (hosting_) return UDS_HOST_NETWORKNODEID;
    return status().cur_NetworkNodeID;
}

bool UdsLink::connected() const {
    if (!active_) return false;
    const udsConnectionStatus& st = status();
    // Before the first status read, or while joining, the node id is 0.
    return hosting_ || st.cur_NetworkNodeID != 0 || statusTick_ == 0;
}

std::vector<uint16_t> UdsLink::peers() const {
    std::vector<uint16_t> out;
    if (!active_) return out;
    const udsConnectionStatus& st = status();
    uint16_t self = selfId();
    for (int bit = 0; bit < UDS_MAXNODES; ++bit) {
        uint16_t id = static_cast<uint16_t>(bit + 1);
        if ((st.node_bitmask & (1u << bit)) && id != self) out.push_back(id);
    }
    return out;
}

void UdsLink::send(uint16_t dst, const std::string& bytes) {
    if (!active_ || bytes.empty() || bytes.size() > UDS_DATAFRAME_MAXSIZE) return;
    Result r = udsSendTo(dst, kDataChannel, UDS_SENDFLAG_Default, bytes.data(), bytes.size());
    (void)r; // a lost frame is resent by the session
}

bool UdsLink::receive(uint16_t& src, std::string& bytes) {
    if (!active_) return false;
    static u8 buf[UDS_DATAFRAME_MAXSIZE];
    size_t actual = 0;
    u16 from = 0;
    if (R_FAILED(udsPullPacket(&bind_, buf, sizeof(buf), &actual, &from)) || actual == 0) return false;
    src = from;
    bytes.assign(reinterpret_cast<const char*>(buf), actual);
    return true;
}

} // namespace platform
