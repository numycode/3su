#include "skin.hpp"

#include <png.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "image.hpp"

namespace ui {
namespace {

const char* const kUserSkin = "sdmc:/3ds/3su/skin/";
const char* const kBundledSkin = "romfs:/Skins/Legacy/";
constexpr size_t kMaxFileBytes = 4u << 20;
constexpr size_t kMaxPixels = 1024u * 1024u;

struct Def {
    const char* name;
    int maxSide; // texture budget: about the largest size it is drawn at
    const char* altName = nullptr; // tried when `name` is missing
};

const Def kDefs[] = {
    {"hitcircle", 64},       {"hitcircleoverlay", 64}, {"approachcircle", 128},
    {"sliderb0", 64, "sliderb"}, {"sliderb1", 64}, {"sliderb2", 64}, {"sliderb3", 64}, {"sliderb4", 64},
    {"sliderb5", 64},        {"sliderb6", 64},         {"sliderb7", 64},        {"sliderb8", 64},
    {"sliderb9", 64},        {"sliderb-nd", 64},       {"sliderb-spec", 64},
    {"sliderfollowcircle", 128}, {"sliderscorepoint", 16}, {"reversearrow", 64}, {"cursor", 64},
    {"default-0", 32},       {"default-1", 32},        {"default-2", 32},       {"default-3", 32},
    {"default-4", 32},       {"default-5", 32},        {"default-6", 32},       {"default-7", 32},
    {"default-8", 32},       {"default-9", 32},
};

static_assert(sizeof(kDefs) / sizeof(kDefs[0]) == static_cast<size_t>(Sprite::Count), "one Def per Sprite");

bool readFile(const std::string& path, std::vector<unsigned char>& out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    out.clear();
    unsigned char buf[16384];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) {
        out.insert(out.end(), buf, buf + n);
        if (out.size() > kMaxFileBytes) break;
    }
    std::fclose(f);
    return !out.empty() && out.size() <= kMaxFileBytes;
}

bool decodeRgba(const std::vector<unsigned char>& data, core::RgbaImage& out) {
    png_image img;
    std::memset(&img, 0, sizeof(img));
    img.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_memory(&img, data.data(), data.size())) return false;
    if (img.width == 0 || img.height == 0 || static_cast<size_t>(img.width) * img.height > kMaxPixels) {
        png_image_free(&img);
        return false;
    }
    img.format = PNG_FORMAT_RGBA;
    out.width = static_cast<int>(img.width);
    out.height = static_cast<int>(img.height);
    out.rgba.assign(PNG_IMAGE_SIZE(img), 0);
    if (!png_image_finish_read(&img, nullptr, out.rgba.data(), 0, nullptr)) {
        png_image_free(&img);
        return false;
    }
    return true;
}

// name@2x.png (half size at 1x) first, then name.png, in the user skin and
// then the bundled one.
bool loadSprite(const char* name, core::RgbaImage& img, float& legacyScale) {
    std::vector<unsigned char> data;
    for (const char* dir : {kUserSkin, kBundledSkin}) {
        for (int hd = 1; hd >= 0; --hd) {
            std::string path = std::string(dir) + name + (hd ? "@2x.png" : ".png");
            if (readFile(path, data) && decodeRgba(data, img)) {
                legacyScale = hd ? 0.5f : 1.0f;
                return true;
            }
        }
    }
    return false;
}

} // namespace

Skin& skin() {
    static Skin instance;
    return instance;
}

void Skin::load() {
    if (loaded_) return;
    loaded_ = true;
    for (int i = 0; i < static_cast<int>(Sprite::Count); ++i) {
        Entry& e = entries_[i];
        core::RgbaImage img;
        float legacyScale = 1.0f;
        if (!loadSprite(kDefs[i].name, img, legacyScale) &&
            !(kDefs[i].altName && loadSprite(kDefs[i].altName, img, legacyScale)))
            continue;
        e.legacyW = static_cast<float>(img.width) * legacyScale;
        e.legacyH = static_cast<float>(img.height) * legacyScale;
        img = core::shrinkRgba(img, kDefs[i].maxSide);
        core::bleedTransparent(img);
        int tw = core::textureSide(img.width), th = core::textureSide(img.height);
        if (!C3D_TexInit(&e.tex, static_cast<u16>(tw), static_cast<u16>(th), GPU_RGBA8)) continue;
        core::tileRgba8(img, tw, th, static_cast<uint32_t*>(e.tex.data));
        C3D_TexFlush(&e.tex);
        C3D_TexSetFilter(&e.tex, GPU_LINEAR, GPU_LINEAR);
        C3D_TexSetWrap(&e.tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
        e.sub.width = static_cast<u16>(img.width);
        e.sub.height = static_cast<u16>(img.height);
        e.sub.left = 0.0f;
        e.sub.top = 1.0f;
        e.sub.right = static_cast<float>(img.width) / static_cast<float>(tw);
        e.sub.bottom = 1.0f - static_cast<float>(img.height) / static_cast<float>(th);
        e.ok = true;
    }
}

void Skin::unload() {
    for (Entry& e : entries_) {
        if (e.ok) C3D_TexDelete(&e.tex);
        e.ok = false;
    }
    loaded_ = false;
}

bool Skin::has(Sprite s) const { return entries_[static_cast<int>(s)].ok; }

int Skin::sliderBallFrames() const {
    int n = 0;
    while (n < 10 && entries_[static_cast<int>(Sprite::SliderBall) + n].ok) ++n;
    return n;
}

void Skin::draw(Sprite s, float x, float y, float unit, Rgba tint, float angle) const {
    const Entry& e = entries_[static_cast<int>(s)];
    if (!e.ok) return;
    C2D_Image img{const_cast<C3D_Tex*>(&e.tex), &e.sub};
    sprite(img, x, y, e.legacyW * unit, e.legacyH * unit, angle, tint);
}

bool Skin::drawNumber(int n, float x, float y, float unit, Rgba tint) const {
    if (n < 0) return false;
    char buf[12];
    int len = std::snprintf(buf, sizeof(buf), "%d", n);
    float total = 0.0f;
    for (int i = 0; i < len; ++i) {
        const Entry& e = entries_[static_cast<int>(Sprite::Digit0) + (buf[i] - '0')];
        if (!e.ok) return false;
        total += e.legacyW * unit;
    }
    // Legacy skins space digits by HitCircleOverlap (default -2 at 1x).
    const float overlap = -2.0f * unit;
    total += overlap * static_cast<float>(len - 1);
    float cx = x - total / 2.0f;
    for (int i = 0; i < len; ++i) {
        const Entry& e = entries_[static_cast<int>(Sprite::Digit0) + (buf[i] - '0')];
        float w = e.legacyW * unit;
        draw(static_cast<Sprite>(static_cast<int>(Sprite::Digit0) + (buf[i] - '0')), cx + w / 2.0f, y, unit, tint);
        cx += w + overlap;
    }
    return true;
}

} // namespace ui
