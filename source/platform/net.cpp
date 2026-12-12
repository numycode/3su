#include "net.hpp"

#include <3ds.h>
#include <malloc.h>
#include <unistd.h>

namespace platform {
namespace {

constexpr u32 kSocBufferSize = 0x100000; // HTTP downloads want more than the relay alone
u32* socBuffer = nullptr;
bool socReady = false;

} // namespace

bool startSockets(std::string* error) {
    if (socReady) return true;
    if (!socBuffer) socBuffer = static_cast<u32*>(memalign(0x1000, kSocBufferSize));
    if (!socBuffer) {
        if (error) *error = "Not enough memory for the network.";
        return false;
    }
    if (R_FAILED(socInit(socBuffer, kSocBufferSize))) {
        if (error) *error = "The network is not available.";
        return false;
    }
    socReady = true;
    return true;
}

bool hasInternet() { return socReady && gethostid() != 0; }

void stopSockets() {
    if (!socReady) return;
    socExit();
    socReady = false;
    // The buffer stays allocated: it is reused if sockets start again.
}

const char* userAgent() { return "3su/" APP_VERSION " (+https://github.com/numycode/3su)"; }

} // namespace platform
