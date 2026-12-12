#include "relay_net.hpp"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>

namespace relay {
namespace {

double nowMs() {
    using namespace std::chrono;
    return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}

bool nonBlocking(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    return flags >= 0 && fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

int openListener(const Options& o, std::string& error) {
    bool v6 = o.bind.find(':') != std::string::npos;
    int fd = socket(v6 ? AF_INET6 : AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        error = std::string("socket: ") + std::strerror(errno);
        return -1;
    }
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    int rc;
    if (v6) {
        int zero = 0;
        setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &zero, sizeof(zero));
        sockaddr_in6 a{};
        a.sin6_family = AF_INET6;
        a.sin6_port = htons(o.port);
        if (inet_pton(AF_INET6, o.bind.c_str(), &a.sin6_addr) != 1) {
            error = "bad bind address";
            close(fd);
            return -1;
        }
        rc = bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a));
    } else {
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons(o.port);
        if (inet_pton(AF_INET, o.bind.c_str(), &a.sin_addr) != 1) {
            error = "bad bind address";
            close(fd);
            return -1;
        }
        rc = bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a));
    }
    if (rc != 0 || listen(fd, 64) != 0 || !nonBlocking(fd)) {
        error = std::string("bind/listen: ") + std::strerror(errno);
        close(fd);
        return -1;
    }
    return fd;
}

int localPort(int fd) {
    sockaddr_storage a{};
    socklen_t len = sizeof(a);
    if (getsockname(fd, reinterpret_cast<sockaddr*>(&a), &len) != 0) return 0;
    if (a.ss_family == AF_INET6) return ntohs(reinterpret_cast<sockaddr_in6*>(&a)->sin6_port);
    return ntohs(reinterpret_cast<sockaddr_in*>(&a)->sin_port);
}

struct Socket {
    std::string out;
    bool closing = false; // close once `out` is flushed (after an error message)
    double closingAt = 0.0; // or after Limits::closeGraceMs, if the peer stops reading
};

} // namespace

int runRelay(const Options& options, const std::atomic<bool>& stop, std::atomic<int>* boundPort) {
    std::string error;
    int listener = openListener(options, error);
    if (listener < 0) {
        std::fprintf(stderr, "3su-relay: %s\n", error.c_str());
        return 1;
    }
    if (boundPort) *boundPort = localPort(listener);
    if (options.log) std::printf("3su-relay: listening on %s port %d\n", options.bind.c_str(), localPort(listener));
    std::fflush(stdout);

    std::map<int, Socket> sockets;
    std::vector<int> toClose;
    RelayServer server(
        [&](int conn, const std::string& bytes) {
            auto it = sockets.find(conn);
            if (it == sockets.end() || it->second.closing) return;
            if (it->second.out.size() + bytes.size() > options.limits.maxPendingBytes) {
                // The console is not reading: let it go rather than buffer forever.
                toClose.push_back(conn);
                return;
            }
            it->second.out += bytes;
        },
        [&](int conn) {
            auto it = sockets.find(conn);
            if (it != sockets.end() && !it->second.closing) {
                it->second.closing = true; // flush the error first
                it->second.closingAt = nowMs();
            }
        },
        options.limits);

    double lastLog = nowMs();
    std::vector<pollfd> fds;
    std::vector<char> buf(16384);
    while (!stop.load()) {
        fds.clear();
        fds.push_back({listener, POLLIN, 0});
        for (auto& [fd, s] : sockets) {
            short events = POLLIN;
            if (!s.out.empty()) events |= POLLOUT;
            fds.push_back({fd, events, 0});
        }
        int n = poll(fds.data(), fds.size(), 200);
        if (n < 0 && errno != EINTR) break;
        double now = nowMs();

        if (fds[0].revents & POLLIN) {
            for (;;) {
                int fd = accept(listener, nullptr, nullptr);
                if (fd < 0) break;
                int one = 1;
                setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
                if (!nonBlocking(fd) || !server.accept(fd, now)) {
                    close(fd);
                    continue;
                }
                sockets[fd] = Socket{};
            }
        }
        for (size_t i = 1; i < fds.size(); ++i) {
            int fd = fds[i].fd;
            auto it = sockets.find(fd);
            if (it == sockets.end()) continue;
            bool gone = (fds[i].revents & (POLLERR | POLLHUP | POLLNVAL)) != 0;
            if (fds[i].revents & POLLIN) {
                ssize_t r = recv(fd, buf.data(), buf.size(), 0);
                if (r > 0) server.received(fd, buf.data(), static_cast<size_t>(r), now);
                else if (r == 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) gone = true;
            }
            it = sockets.find(fd);
            if (it == sockets.end()) continue;
            if (!it->second.out.empty() && (fds[i].revents & POLLOUT)) {
                ssize_t w = send(fd, it->second.out.data(), it->second.out.size(), MSG_NOSIGNAL);
                if (w > 0) it->second.out.erase(0, static_cast<size_t>(w));
                else if (w < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) gone = true;
            }
            if (gone) toClose.push_back(fd);
            else if (it->second.closing && it->second.out.empty()) toClose.push_back(fd);
        }
        server.tick(now);
        for (auto& [fd, s] : sockets)
            if (s.closing && (s.out.empty() || now - s.closingAt > options.limits.closeGraceMs)) toClose.push_back(fd);
        for (int fd : toClose) {
            if (!sockets.count(fd)) continue;
            server.disconnected(fd);
            sockets.erase(fd);
            close(fd);
        }
        toClose.clear();
        if (options.log && now - lastLog > 60000.0) {
            std::printf("3su-relay: %zu connections, %zu rooms\n", server.clients(), server.rooms());
            std::fflush(stdout);
            lastLog = now;
        }
    }
    for (auto& [fd, s] : sockets) close(fd);
    close(listener);
    return 0;
}

} // namespace relay
