#pragma once

// One HTTPS GET on a worker thread (libcurl + mbedTLS), with the server
// certificate checked against the bundled Mozilla CA list. The body goes to
// memory or, for downloads, to a file (written as ".part", renamed when
// complete). Used only for the beatmap mirror.

#include <3ds.h>

#include <cstdint>
#include <string>

namespace platform {

class HttpJob {
public:
    ~HttpJob();

    // Starts a request; false if one is still running or the network is off.
    // maxBytes caps the body (a larger answer fails).
    bool start(const std::string& url, const std::string& toFile, size_t maxBytes, std::string* error);
    void cancel();
    bool running() const { return thread_ && !finished_; }
    // True once, when the request has finished (ok or not).
    bool takeFinished();

    bool ok() const { return ok_; }
    long status() const { return status_; }
    const std::string& body() const { return body_; }
    const std::string& error() const { return error_; }
    uint64_t bytes() const { return bytes_; }
    uint64_t total() const { return total_; } // 0 when unknown

private:
    static void run(void* arg);
    void join();

    Thread thread_ = nullptr;
    volatile bool finished_ = false;
    volatile bool cancel_ = false;
    std::string url_, file_;
    size_t maxBytes_ = 0;
    bool ok_ = false;
    long status_ = 0;
    std::string body_, error_;
    volatile uint64_t bytes_ = 0, total_ = 0;
};

} // namespace platform
