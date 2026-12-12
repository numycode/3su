#include "video_view.hpp"

#include <algorithm>
#include <cstring>

#include "gfx.hpp"

namespace ui {

VideoView::~VideoView() { close(); }

void VideoView::open(const std::string& path, double offsetMs) {
    close();
    offset_ = offsetMs;
    active_ = player_.open(path) || player_.failed();
}

void VideoView::close() {
    player_.close();
    if (texOk_) C3D_TexDelete(&tex_);
    texOk_ = false;
    hasFrame_ = false;
    active_ = false;
    pixels_.clear();
}

void VideoView::update(double songMs) {
    if (!active_ || player_.failed()) return;
    player_.setTime(songMs - offset_);
    int w, h, tw, th;
    if (!player_.poll(pixels_, w, h, tw, th)) return;
    if (pixels_.size() != static_cast<size_t>(tw) * static_cast<size_t>(th)) return;
    if (texOk_ && (tw != texW_ || th != texH_)) {
        C3D_TexDelete(&tex_);
        texOk_ = false;
    }
    if (!texOk_) {
        texOk_ = C3D_TexInit(&tex_, static_cast<u16>(tw), static_cast<u16>(th), GPU_RGB565);
        if (!texOk_) return;
        C3D_TexSetFilter(&tex_, GPU_LINEAR, GPU_LINEAR);
        C3D_TexSetWrap(&tex_, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
        texW_ = tw;
        texH_ = th;
    }
    std::memcpy(tex_.data, pixels_.data(), pixels_.size() * sizeof(uint16_t));
    C3D_TexFlush(&tex_);
    width_ = w;
    height_ = h;
    hasFrame_ = true;
}

void VideoView::draw(float dim) {
    if (!showing() || !texOk_ || width_ <= 0 || height_ <= 0) return;
    // Cover the 400x240 top screen, cropping the overflow (centre).
    const float sw = static_cast<float>(kTopWidth), sh = static_cast<float>(kScreenHeight);
    float scale = std::max(sw / width_, sh / height_);
    float visW = sw / scale, visH = sh / scale; // in video pixels
    float x0 = (width_ - visW) / 2.0f, y0 = (height_ - visH) / 2.0f;
    Tex3DS_SubTexture sub{static_cast<u16>(visW), static_cast<u16>(visH), x0 / texW_, 1.0f - y0 / texH_,
                          (x0 + visW) / texW_, 1.0f - (y0 + visH) / texH_};
    C2D_Image img{&tex_, &sub};
    sprite(img, sw / 2.0f, sh / 2.0f, sw, sh, 0.0f, Rgba(1 - dim, 1 - dim, 1 - dim, 1));
}

} // namespace ui
