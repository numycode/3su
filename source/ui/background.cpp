#include "background.hpp"

#include <algorithm>
#include <cstring>

#include "gfx.hpp"

namespace ui {
namespace {

constexpr double kFadeMs = 300.0;
constexpr int kTexW = platform::BackgroundLoader::kTexWidth;
constexpr int kTexH = platform::BackgroundLoader::kTexHeight;
constexpr int kImgW = platform::BackgroundLoader::kWidth;
constexpr int kImgH = platform::BackgroundLoader::kHeight;

double msSince(u64 tick) {
    return (static_cast<double>(svcGetSystemTick()) - static_cast<double>(tick)) / CPU_TICKS_PER_MSEC;
}

} // namespace

BackgroundView& backgrounds() {
    static BackgroundView view;
    return view;
}

void BackgroundView::setBlur(int radius) {
    radius = std::clamp(radius, 0, 16);
    if (radius == blur_) return;
    blur_ = radius;
    std::string base = basePath_;
    basePath_.clear();
    wanted_.clear();
    show(base);
}

void BackgroundView::show(const std::string& file) {
    basePath_ = file;
    const std::string path = file.empty() || blur_ == 0 ? file : file + '\x01' + std::to_string(blur_);
    if (path == wanted_) return;
    wanted_ = path;
    if (path.empty()) {
        // Fade out whatever is showing.
        if (cur_ >= 0) {
            prev_ = cur_;
            cur_ = -1;
            clearedTick_ = svcGetSystemTick();
        }
        loader_.request("");
        return;
    }
    if (cur_ >= 0 && slots_[cur_].path == path) return;
    loader_.request(path);
}

void BackgroundView::prepare() {
    std::string path;
    bool ok = false;
    if (loader_.poll(path, pixels_, ok) && path == wanted_ && !path.empty()) {
        if (!ok) {
            // Unreadable image: fade to no background.
            if (cur_ >= 0) {
                prev_ = cur_;
                cur_ = -1;
                clearedTick_ = svcGetSystemTick();
            }
        } else {
            // Upload into the slot that is not on screen at full opacity.
            int slot = cur_ < 0 ? (prev_ == 0 ? 1 : 0) : 1 - cur_;
            Slot& s = slots_[slot];
            if (!s.allocated) s.allocated = C3D_TexInit(&s.tex, kTexW, kTexH, GPU_RGB565);
            if (s.allocated && pixels_.size() == static_cast<size_t>(kTexW) * kTexH) {
                std::memcpy(s.tex.data, pixels_.data(), pixels_.size() * sizeof(uint16_t));
                C3D_TexFlush(&s.tex);
                C3D_TexSetFilter(&s.tex, GPU_LINEAR, GPU_LINEAR);
                s.path = path;
                s.shownTick = svcGetSystemTick();
                prev_ = cur_ >= 0 ? cur_ : (prev_ == slot ? -1 : prev_);
                cur_ = slot;
            }
        }
    }
    // Drop the old image once the new one (or the fade-out) is complete.
    if (prev_ >= 0) {
        bool done = cur_ >= 0 ? msSince(slots_[cur_].shownTick) >= kFadeMs : msSince(clearedTick_) >= kFadeMs;
        if (done) prev_ = -1;
    }
}

float BackgroundView::alphaOf(int slot) const {
    if (slot < 0) return 0.0f;
    if (slot == cur_) return static_cast<float>(std::min(1.0, msSince(slots_[slot].shownTick) / kFadeMs));
    // The previous image stays opaque under a fading-in image, and fades out alone.
    if (cur_ >= 0) return 1.0f;
    return static_cast<float>(std::max(0.0, 1.0 - msSince(clearedTick_) / kFadeMs));
}

void BackgroundView::draw(bool top, float dim, float alpha, float parallaxX) {
    for (int slot : {prev_, cur_}) {
        if (slot < 0) continue;
        float a = alphaOf(slot) * alpha;
        if (a <= 0.0f) continue;
        Tex3DS_SubTexture sub;
        if (top) {
            // A little wider than the screen leaves room for parallax.
            float margin = std::clamp(parallaxX, -8.0f, 8.0f);
            sub = {kImgW, kImgH, 0.0f, 1.0f, kImgW / static_cast<float>(kTexW), 1.0f - kImgH / static_cast<float>(kTexH)};
            C2D_Image img{&slots_[slot].tex, &sub};
            float scale = 1.04f;
            image(img, -kImgW * 0.02f + margin, -kImgH * 0.02f, a, dim, scale);
        } else {
            constexpr float x0 = (kImgW - 320) / 2.0f;
            sub = {320, kImgH, x0 / kTexW, 1.0f, (x0 + 320) / kTexW, 1.0f - kImgH / static_cast<float>(kTexH)};
            C2D_Image img{&slots_[slot].tex, &sub};
            image(img, 0, 0, a, dim);
        }
    }
}

void BackgroundView::drawTop(float dim, float alpha, float parallaxX) { draw(true, dim, alpha, parallaxX); }
void BackgroundView::drawBottom(float dim, float alpha) { draw(false, dim, alpha, 0.0f); }

} // namespace ui
