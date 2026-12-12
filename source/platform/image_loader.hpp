#pragma once

// Beatmap background images: JPEG (libjpeg-turbo, decoded at 1/2..1/8 scale
// when the file is big) or PNG (libpng), scaled to cover the top screen and
// tiled for the GPU on a background thread, so song select never stalls.

#include <3ds.h>

#include <cstdint>
#include <string>
#include <vector>

#include "image.hpp"

namespace platform {

// Decode an image file and scale it to cover w x h. JPEG or PNG by content.
bool decodeImageFile(const std::string& path, int w, int h, core::RgbImage& out, std::string* error = nullptr);

// Decode a JPEG or PNG with alpha, shrunk so neither side exceeds maxSide.
// origW/origH get the file's own size (what storyboards lay out with).
bool decodeImageRgba(const std::string& path, int maxSide, core::RgbaImage& out, int& origW, int& origH);

class BackgroundLoader {
public:
    static constexpr int kWidth = 400, kHeight = 240;   // top screen
    static constexpr int kTexWidth = 512, kTexHeight = 256;

    ~BackgroundLoader();
    // Ask for an image ("file", or "file\x01radius" for a blurred copy);
    // only the latest request is delivered.
    void request(const std::string& path);
    // A finished image for the latest request: tiled RGB565, kTexWidth x
    // kTexHeight. `ok` is false when the file could not be decoded.
    bool poll(std::string& path, std::vector<uint16_t>& pixels, bool& ok);

private:
    static void threadMain(void* arg);
    void run();

    Thread thread_ = nullptr;
    LightEvent event_;
    LightLock lock_;
    bool initialised_ = false;
    volatile bool quit_ = false;
    std::string pendingPath_;
    bool hasPending_ = false;
    unsigned generation_ = 0;
    std::string resultPath_;
    std::vector<uint16_t> result_;
    bool resultReady_ = false;
    bool resultOk_ = false;
    unsigned resultGeneration_ = 0;
};

} // namespace platform
