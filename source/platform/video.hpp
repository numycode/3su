#pragma once

// Beatmap background video on New 3DS models, decoded by the MVD hardware
// H.264 decoder on a worker thread. The worker follows the song time it is
// given, renders each due frame to RGB565 and tiles it for the GPU; the
// main thread uploads the newest frame. Anything that fails (Old 3DS, no
// access to the MVD service, not H.264, too big) leaves failed() true and
// the caller shows the still background instead.

#include <3ds.h>

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace platform {

class VideoPlayer {
public:
    // Largest texture used; frames are decoded at most this size.
    static constexpr int kMaxTex = 512;

    ~VideoPlayer();
    // Start opening `path` (MP4/MOV, H.264). Returns false at once on models
    // without the hardware decoder.
    bool open(const std::string& path);
    void close();

    // Video time in ms (song time minus the Video event's offset).
    void setTime(double ms) { time_.store(ms); }

    // A new frame: tiled RGB565 of texW x texH, the picture in its top-left
    // width x height. Returns false when nothing new is ready.
    bool poll(std::vector<uint16_t>& pixels, int& width, int& height, int& texW, int& texH);

    bool failed() const { return failed_.load(); }
    const std::string& error() const { return error_; }

private:
    static void threadMain(void* arg);
    void run();
    bool fail(const std::string& why);

    std::string path_;
    Thread thread_ = nullptr;
    std::atomic<bool> quit_{false};
    std::atomic<bool> failed_{false};
    std::atomic<double> time_{-1e9};
    std::string error_;

    LightLock lock_;
    bool lockInit_ = false;
    std::vector<uint16_t> frame_; // under lock_
    bool frameReady_ = false;
    int width_ = 0, height_ = 0, texW_ = 0, texH_ = 0;
};

} // namespace platform
