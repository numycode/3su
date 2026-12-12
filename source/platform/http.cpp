#include "http.hpp"

#include <curl/curl.h>

#include <unistd.h>

#include <cstdio>

#include "cacert_pem.h" // data/cacert.pem (Mozilla CA list via certifi, MPL-2.0)
#include "listing.hpp"
#include "net.hpp"

namespace platform {
namespace {

bool curlReady = false;

struct Sink {
    std::string* body;
    FILE* file;
    size_t maxBytes;
    size_t written = 0;
    bool tooBig = false;
};

size_t onData(char* data, size_t size, size_t n, void* user) {
    auto* s = static_cast<Sink*>(user);
    size_t len = size * n;
    if (s->written + len > s->maxBytes) {
        s->tooBig = true;
        return 0;
    }
    if (s->file) {
        if (std::fwrite(data, 1, len, s->file) != len) return 0;
    } else {
        s->body->append(data, len);
    }
    s->written += len;
    return len;
}

} // namespace

HttpJob::~HttpJob() {
    cancel();
    join();
}

void HttpJob::join() {
    if (!thread_) return;
    threadJoin(thread_, U64_MAX);
    threadFree(thread_);
    thread_ = nullptr;
}

void HttpJob::cancel() { cancel_ = true; }

bool HttpJob::takeFinished() {
    if (!thread_ || !finished_) return false;
    join();
    return true;
}

struct Progress {
    volatile bool* cancel;
    volatile uint64_t* bytes;
    volatile uint64_t* total;
};

static int onProgress(void* user, curl_off_t dlTotal, curl_off_t dlNow, curl_off_t, curl_off_t) {
    auto* p = static_cast<Progress*>(user);
    *p->bytes = static_cast<uint64_t>(dlNow);
    *p->total = static_cast<uint64_t>(dlTotal);
    return *p->cancel ? 1 : 0;
}

bool HttpJob::start(const std::string& url, const std::string& toFile, size_t maxBytes, std::string* error) {
    if (running()) return false;
    join();
    if (!startSockets(error)) return false;
    if (!hasInternet()) {
        if (error) *error = "Not connected to the internet. Check the console's Wi-Fi.";
        return false;
    }
    if (!curlReady) {
        if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
            if (error) *error = "Cannot start the web client.";
            return false;
        }
        curlReady = true;
    }
    url_ = url;
    file_ = toFile;
    maxBytes_ = maxBytes;
    ok_ = false;
    status_ = 0;
    body_.clear();
    error_.clear();
    bytes_ = 0;
    total_ = 0;
    cancel_ = false;
    finished_ = false;
    s32 prio = 0x30;
    svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    // TLS handshakes want a big stack.
    thread_ = threadCreate(run, this, 128 * 1024, prio + 1, -1, false);
    if (!thread_) {
        if (error) *error = "Cannot start the download.";
        return false;
    }
    return true;
}

void HttpJob::run(void* arg) {
    auto* self = static_cast<HttpJob*>(arg);
    CURL* c = curl_easy_init();
    if (!c) {
        self->error_ = "Cannot start the web client.";
        self->finished_ = true;
        return;
    }
    FILE* f = nullptr;
    std::string part = self->file_.empty() ? std::string() : self->file_ + ".part";
    if (!part.empty()) {
        f = std::fopen(part.c_str(), "wb");
        if (!f) {
            curl_easy_cleanup(c);
            self->error_ = "Cannot write to the SD card.";
            self->finished_ = true;
            return;
        }
        std::setvbuf(f, nullptr, _IOFBF, 64 * 1024);
    }
    Sink sink{&self->body_, f, self->maxBytes_};
    Progress prog{&self->cancel_, &self->bytes_, &self->total_};
    curl_blob ca{const_cast<u8*>(cacert_pem), cacert_pem_size, CURL_BLOB_NOCOPY};
    char curlError[CURL_ERROR_SIZE] = {};
    curl_easy_setopt(c, CURLOPT_USERAGENT, userAgent());
    curl_easy_setopt(c, CURLOPT_CAINFO_BLOB, &ca);
    curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR, "https");
    curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS_STR, "https");
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 0L); // followed below, only to Mino's hosts
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 20L);
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 64L); // bytes/s ...
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 30L);  // ... for this long, then give up
    curl_easy_setopt(c, CURLOPT_BUFFERSIZE, 64L * 1024);
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, onData);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &sink);
    curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, onProgress);
    curl_easy_setopt(c, CURLOPT_XFERINFODATA, &prog);
    curl_easy_setopt(c, CURLOPT_ERRORBUFFER, curlError);
    std::string url = self->url_;
    CURLcode rc = CURLE_OK;
    bool refused = false;
    for (int hop = 0; hop < 5; ++hop) {
        if (!core::listing::allowedUrl(url)) {
            refused = true;
            break;
        }
        curl_easy_setopt(c, CURLOPT_URL, url.c_str());
        rc = curl_easy_perform(c);
        curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &self->status_);
        char* next = nullptr;
        if (rc != CURLE_OK || self->status_ < 300 || self->status_ >= 400 ||
            curl_easy_getinfo(c, CURLINFO_REDIRECT_URL, &next) != CURLE_OK || !next)
            break;
        url = next;
        // A redirect's own body is dropped.
        sink.written = 0;
        self->body_.clear();
        if (f) {
            std::fflush(f);
            std::rewind(f);
            ftruncate(fileno(f), 0);
        }
    }
    curl_easy_cleanup(c);

    bool fileOk = true;
    if (f) fileOk = std::fclose(f) == 0;
    if (rc == CURLE_OK && self->status_ == 200 && fileOk) {
        self->ok_ = true;
        if (!part.empty()) {
            std::remove(self->file_.c_str());
            if (std::rename(part.c_str(), self->file_.c_str()) != 0) {
                self->ok_ = false;
                self->error_ = "Cannot write to the SD card.";
            }
        }
    } else {
        if (refused) self->error_ = "The mirror sent the download somewhere 3su does not go.";
        else if (self->cancel_) self->error_ = "Cancelled.";
        else if (sink.tooBig) self->error_ = "The answer is too big.";
        else if (rc == CURLE_OK) self->error_ = "The mirror answered " + std::to_string(self->status_) + ".";
        else self->error_ = curlError[0] ? curlError : curl_easy_strerror(rc);
    }
    if (!self->ok_ && !part.empty()) std::remove(part.c_str());
    self->finished_ = true;
}

} // namespace platform
