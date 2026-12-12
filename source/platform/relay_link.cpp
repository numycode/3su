#include "relay_link.hpp"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <malloc.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>

namespace platform {
namespace {

constexpr u32 kSocBufferSize = 0x40000;
u32* socBuffer = nullptr;
bool socReady = false;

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

} // namespace

// Shared between the main thread and the connect thread, which may outlive
// the link if the player backs out while it is still connecting.
struct RelayLink::Job {
    std::string host;
    uint16_t port = 0;
    LightLock lock;
    bool done = false;
    bool abandoned = false;
    int fd = -1;
    std::string error;
};

namespace {

void connectThread(void* arg) {
    auto* holder = static_cast<std::shared_ptr<RelayLink::Job>*>(arg);
    std::shared_ptr<RelayLink::Job> job = *holder;
    delete holder;

    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* res = nullptr;
    char portText[8];
    std::snprintf(portText, sizeof(portText), "%u", static_cast<unsigned>(job->port));
    int fd = -1;
    if (getaddrinfo(job->host.c_str(), portText, &hints, &res) != 0 || !res) {
        job->error = "Cannot find the server " + job->host + ".";
    } else {
        fd = socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
        if (fd < 0) {
            job->error = "Cannot open a connection.";
        } else if (::connect(fd, res->ai_addr, res->ai_addrlen) != 0) {
            job->error = "The server did not answer.";
            ::close(fd);
            fd = -1;
        }
        freeaddrinfo(res);
    }
    if (fd >= 0) {
        int one = 1;
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
        fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
    }
    LightLock_Lock(&job->lock);
    if (job->abandoned) {
        if (fd >= 0) ::close(fd);
    } else {
        job->fd = fd;
    }
    job->done = true;
    LightLock_Unlock(&job->lock);
}

} // namespace

RelayLink::~RelayLink() { disconnect(); }

void RelayLink::shutdownSockets() {
    if (socReady) {
        socExit();
        socReady = false;
    }
    // The buffer stays: the system may still hold it until socExit returns.
}

bool RelayLink::connect(const std::string& address, const std::string& playerName, std::string* error) {
    disconnect();
    std::string host;
    uint16_t port = 0;
    if (!core::relay::parseServerAddress(address, host, port)) {
        if (error) *error = "Set a server address in Settings first.";
        return false;
    }
    if (!startSockets(error)) return false;
    if (gethostid() == 0) {
        if (error) *error = "Not connected to the internet. Check the console's Wi-Fi.";
        return false;
    }
    job_ = std::make_shared<Job>();
    LightLock_Init(&job_->lock);
    job_->host = host;
    job_->port = port;
    auto* holder = new std::shared_ptr<Job>(job_);
    s32 prio = 0x30;
    svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    if (!threadCreate(connectThread, holder, 16 * 1024, prio + 1, -1, true)) {
        delete holder;
        job_.reset();
        if (error) *error = "Cannot start the connection.";
        return false;
    }
    client_ = core::relay::Client();
    name_ = playerName;
    pending_.clear();
    error_.clear();
    state_ = State::Connecting;
    return true;
}

void RelayLink::disconnect() {
    if (job_) {
        LightLock_Lock(&job_->lock);
        job_->abandoned = true;
        if (job_->done && job_->fd >= 0) ::close(job_->fd);
        LightLock_Unlock(&job_->lock);
        job_.reset();
    }
    if (fd_ >= 0) {
        if (client_.state() == core::relay::Client::State::InRoom) {
            client_.leaveRoom();
            std::string out = client_.takeOutgoing();
            ::send(fd_, out.data(), out.size(), 0);
        }
        ::close(fd_);
        fd_ = -1;
    }
    pending_.clear();
    state_ = State::Off;
}

void RelayLink::fail(const std::string& why) {
    client_.markLost(why);
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
    error_ = why;
    state_ = State::Failed;
}

void RelayLink::pump(double nowMs) {
    if (state_ == State::Connecting && job_) {
        LightLock_Lock(&job_->lock);
        bool done = job_->done;
        LightLock_Unlock(&job_->lock);
        if (!done) return;
        fd_ = job_->fd;
        std::string why = job_->error;
        job_.reset();
        if (fd_ < 0) {
            fail(why.empty() ? std::string("The server did not answer.") : why);
            return;
        }
        state_ = State::Online;
        client_.start(name_);
    }
    if (state_ != State::Online) return;

    char buf[2048];
    for (int i = 0; i < 16; ++i) {
        ssize_t n = ::recv(fd_, buf, sizeof(buf), 0);
        if (n > 0) {
            client_.feed(buf, static_cast<size_t>(n));
            continue;
        }
        if (n == 0) {
            fail("The server closed the connection.");
            return;
        }
        if (errno == EAGAIN || errno == EWOULDBLOCK) break;
        fail("Lost the connection to the server.");
        return;
    }
    if (client_.state() == core::relay::Client::State::Failed) {
        fail(client_.error());
        return;
    }
    client_.tick(nowMs);
    pending_ += client_.takeOutgoing();
    if (pending_.size() > 256 * 1024) {
        fail("The connection is too slow.");
        return;
    }
    while (!pending_.empty()) {
        ssize_t n = ::send(fd_, pending_.data(), pending_.size(), 0);
        if (n > 0) {
            pending_.erase(0, static_cast<size_t>(n));
            continue;
        }
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
        fail("Lost the connection to the server.");
        return;
    }
}

} // namespace platform
