#pragma once

// The beatmap video behind gameplay on the top screen (New 3DS only): owns
// the decoder and its texture, and draws the newest frame covering the
// screen, dimmed like the background.

#include <citro2d.h>

#include <string>
#include <vector>

#include "video.hpp"

namespace ui {

class VideoView {
public:
    ~VideoView();
    // `offsetMs`: song time at which the video starts (the Video event's offset).
    void open(const std::string& path, double offsetMs);
    void close();
    // Call once per frame with the song time.
    void update(double songMs);
    // True once a frame has been shown and the decoder has not failed.
    bool showing() const { return active_ && hasFrame_ && !player_.failed(); }
    bool failed() const { return active_ && player_.failed(); }
    bool isOpen() const { return active_; }
    void draw(float dim);

private:
    platform::VideoPlayer player_;
    bool active_ = false;
    double offset_ = 0;
    C3D_Tex tex_;
    bool texOk_ = false;
    int texW_ = 0, texH_ = 0, width_ = 0, height_ = 0;
    bool hasFrame_ = false;
    std::vector<uint16_t> pixels_;
};

} // namespace ui
