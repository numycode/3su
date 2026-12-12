#pragma once

// The beatmap background shared by song select, gameplay and results, like
// lazer's background stack: images load on a worker thread and cross-fade in.

#include <citro2d.h>

#include <string>

#include "image_loader.hpp"

namespace ui {

class BackgroundView {
public:
    // Show this image file ("" fades the background out).
    void show(const std::string& path);
    // Blur radius in top-screen pixels for images shown from now on (the
    // current image is reloaded blurred). Gameplay sets it from the settings.
    void setBlur(int radius);
    // Call once per frame after beginFrame(): uploads a finished image and
    // advances the cross-fade.
    void prepare();
    // Cover the top screen / the bottom screen (centre crop), dimmed towards
    // black by `dim` (0..1). Draws nothing without an image.
    void drawTop(float dim, float alpha = 1.0f, float parallaxX = 0.0f);
    void drawBottom(float dim, float alpha = 1.0f);
    bool hasImage() const { return cur_ >= 0 || prev_ >= 0; }
    const std::string& wanted() const { return basePath_; }

private:
    struct Slot {
        C3D_Tex tex;
        bool allocated = false;
        std::string path;
        u64 shownTick = 0;
    };
    float alphaOf(int slot) const;
    void draw(bool top, float dim, float alpha, float parallaxX);

    Slot slots_[2];
    int cur_ = -1, prev_ = -1;
    u64 clearedTick_ = 0; // when show("") was called while an image was up
    std::string wanted_;   // loader key: path, plus the blur radius after '\x01'
    std::string basePath_; // the image file
    int blur_ = 0;
    platform::BackgroundLoader loader_;
    std::vector<uint16_t> pixels_;
};

BackgroundView& backgrounds();

} // namespace ui
