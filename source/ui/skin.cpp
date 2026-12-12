#include "skin.hpp"

#include <png.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "image.hpp"
#include "sfx.hpp"
#include "skin_config.hpp"
#include "storage.hpp"

namespace ui {
namespace {

const char* const kClassicOverride = "sdmc:/3ds/3su/skin/";
const char* const kBundledSkin = "romfs:/Skins/Legacy/";
const char* const kLazerTextures = "romfs:/Textures/Gameplay/osu/";
const char* const kLazerTexNames[] = {"approachcircle", "disc", "repeat-edge-piece"};
constexpr int kLazerTexMaxSide = 128;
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

// name@2x.png (half size at 1x) first, then name.png, in `dir`.
bool loadSpriteIn(const std::string& dir, const std::string& name, core::RgbaImage& img, float& legacyScale) {
    std::vector<unsigned char> data;
    for (int hd = 1; hd >= 0; --hd) {
        std::string path = dir + name + (hd ? "@2x.png" : ".png");
        if (readFile(path, data) && decodeRgba(data, img)) {
            legacyScale = hd ? 0.5f : 1.0f;
            return true;
        }
    }
    return false;
}

bool upload(Skin::Entry& e, core::RgbaImage& img, int maxSide) {
    img = core::shrinkRgba(img, maxSide);
    core::bleedTransparent(img);
    int tw = core::textureSide(img.width), th = core::textureSide(img.height);
    if (!C3D_TexInit(&e.tex, static_cast<u16>(tw), static_cast<u16>(th), GPU_RGBA8)) return false;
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
    return true;
}

} // namespace

Skin& skin() {
    static Skin instance;
    return instance;
}

core::SkinChoice applySkinSetting(const std::string& value) {
    core::SkinChoice choice = core::parseSkinChoice(value);
    std::string userPath;
    if (choice.kind == core::SkinKind::User) {
        userPath = platform::skinFolderPath(platform::kSkinsDir, choice.userFolder);
        if (!platform::pathExists(userPath)) {
            choice = core::SkinChoice{}; // the folder is gone: back to the default
            userPath.clear();
        }
    }
    skin().select(choice, userPath);
    skin().load();
    platform::Sfx::get().setSkin(choice.kind, userPath);
    return choice;
}

void Skin::select(const core::SkinChoice& choice, const std::string& userPath) {
    if (choice == choice_ && userPath == userPath_) return;
    unload();
    choice_ = choice;
    userPath_ = userPath;
}

void Skin::load() {
    if (loaded_) return;
    loaded_ = true;
    ini_ = core::SkinIni{};
    std::vector<std::string> dirs;
    if (choice_.kind == core::SkinKind::User && !userPath_.empty()) {
        std::vector<unsigned char> data;
        if (readFile(userPath_ + "/skin.ini", data)) {
            core::parseSkinIni(std::string(data.begin(), data.end()), ini_);
        }
        dirs.push_back(userPath_ + "/");
    } else if (choice_.kind == core::SkinKind::Classic) {
        dirs.push_back(kClassicOverride);
    }
    if (choice_.kind == core::SkinKind::Classic) {
        // DefaultLegacySkin's configuration.
        ini_.allowSliderBallTint = true;
        ini_.sliderBall = {true, {2, 170, 255}};
    }
    dirs.push_back(kBundledSkin);

    if (legacy()) {
        for (int i = 0; i < static_cast<int>(Sprite::Count); ++i) {
            Entry& e = entries_[i];
            const Def& def = kDefs[i];
            std::string name = def.name;
            const bool digit = i >= static_cast<int>(Sprite::Digit0);
            if (digit) name = ini_.hitCirclePrefix + "-" + std::to_string(i - static_cast<int>(Sprite::Digit0));
            core::RgbaImage img;
            float legacyScale = 1.0f;
            bool found = false;
            for (const std::string& dir : dirs) {
                // The bundled skin only has the default digit prefix.
                std::string n = digit && dir == kBundledSkin ? std::string(def.name) : name;
                if (loadSpriteIn(dir, n, img, legacyScale) ||
                    (def.altName && loadSpriteIn(dir, def.altName, img, legacyScale))) {
                    found = true;
                    break;
                }
            }
            if (!found) continue;
            e.legacyW = static_cast<float>(img.width) * legacyScale;
            e.legacyH = static_cast<float>(img.height) * legacyScale;
            upload(e, img, def.maxSide);
        }
    }

    // The lazer textures are small and also back the approach circle of
    // Argon, so they are loaded for every skin.
    for (int i = 0; i < static_cast<int>(LazerTex::Count); ++i) {
        std::vector<unsigned char> data;
        core::RgbaImage img;
        if (!readFile(std::string(kLazerTextures) + kLazerTexNames[i] + ".png", data) || !decodeRgba(data, img))
            continue;
        lazer_[i].legacyW = static_cast<float>(img.width);
        lazer_[i].legacyH = static_cast<float>(img.height);
        upload(lazer_[i], img, kLazerTexMaxSide);
    }
}

const std::vector<core::Color>& Skin::comboColours() const {
    switch (choice_.kind) {
    case core::SkinKind::Argon:
    case core::SkinKind::ArgonPro: return core::argonComboColours();
    case core::SkinKind::User:
        if (!ini_.comboColours.empty()) return ini_.comboColours;
        return core::defaultSkinComboColours();
    default: return core::defaultSkinComboColours();
    }
}

bool Skin::has(LazerTex t) const { return lazer_[static_cast<int>(t)].ok; }

void Skin::draw(LazerTex t, float x, float y, float size, Rgba tint, float angle) const {
    const Entry& e = lazer_[static_cast<int>(t)];
    if (!e.ok) return;
    float longest = std::max(e.legacyW, e.legacyH);
    float w = size * e.legacyW / longest, h = size * e.legacyH / longest;
    C2D_Image img{const_cast<C3D_Tex*>(&e.tex), &e.sub};
    sprite(img, x, y, w, h, angle, tint);
}

void Skin::unload() {
    for (Entry& e : entries_) {
        if (e.ok) C3D_TexDelete(&e.tex);
        e.ok = false;
    }
    for (Entry& e : lazer_) {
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
    // Digits overlap by HitCircleOverlap legacy px (default -2, so 2 px
    // apart; lazer: Spacing = -overlap).
    const float overlap = -static_cast<float>(ini_.hitCircleOverlap) * unit;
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
