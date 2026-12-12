#include "image_loader.hpp"

#include <png.h>
#include <turbojpeg.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace platform {
namespace {

constexpr long kMaxFileBytes = 24 * 1024 * 1024;
constexpr size_t kMaxPngPixels = 2560u * 1600u; // RGB buffer of ~12 MB

bool fail(std::string* e, const std::string& msg) {
    if (e) *e = msg;
    return false;
}

bool readFile(const std::string& path, std::vector<unsigned char>& out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (size <= 0 || size > kMaxFileBytes) {
        std::fclose(f);
        return false;
    }
    out.resize(static_cast<size_t>(size));
    bool ok = std::fread(out.data(), 1, out.size(), f) == out.size();
    std::fclose(f);
    return ok;
}

bool decodeJpeg(const std::vector<unsigned char>& data, int w, int h, core::RgbImage& out, std::string* error) {
    tjhandle tj = tj3Init(TJINIT_DECOMPRESS);
    if (!tj) return fail(error, "jpeg init failed");
    bool ok = false;
    if (tj3DecompressHeader(tj, data.data(), data.size()) == 0) {
        int jw = tj3Get(tj, TJPARAM_JPEGWIDTH), jh = tj3Get(tj, TJPARAM_JPEGHEIGHT);
        int denom = core::decodeScaleDenominator(jw, jh, w, h);
        tjscalingfactor sf{1, denom};
        tj3SetScalingFactor(tj, sf);
        tj3Set(tj, TJPARAM_FASTUPSAMPLE, 1);
        int sw = TJSCALED(jw, sf), sh = TJSCALED(jh, sf);
        if (sw > 0 && sh > 0 && static_cast<size_t>(sw) * static_cast<size_t>(sh) <= kMaxPngPixels * 2) {
            std::vector<unsigned char> rgb(static_cast<size_t>(sw) * static_cast<size_t>(sh) * 3);
            // Warnings (a truncated file, say) still give a usable image.
            if (tj3Decompress8(tj, data.data(), data.size(), rgb.data(), sw * 3, TJPF_RGB) == 0 ||
                tj3GetErrorCode(tj) == TJERR_WARNING) {
                out = core::scaleCover(rgb.data(), sw, sh, w, h);
                ok = !out.rgb.empty();
            }
        }
    }
    if (!ok && error) *error = tj3GetErrorStr(tj);
    tj3Destroy(tj);
    return ok;
}

bool decodePng(const std::vector<unsigned char>& data, int w, int h, core::RgbImage& out, std::string* error) {
    png_image img;
    std::memset(&img, 0, sizeof(img));
    img.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_memory(&img, data.data(), data.size())) return fail(error, img.message);
    if (static_cast<size_t>(img.width) * img.height > kMaxPngPixels) {
        png_image_free(&img);
        return fail(error, "png too large");
    }
    img.format = PNG_FORMAT_RGB;
    std::vector<unsigned char> rgb(PNG_IMAGE_SIZE(img));
    png_color black{0, 0, 0};
    if (!png_image_finish_read(&img, &black, rgb.data(), 0, nullptr)) {
        png_image_free(&img);
        return fail(error, img.message);
    }
    out = core::scaleCover(rgb.data(), static_cast<int>(img.width), static_cast<int>(img.height), w, h);
    return !out.rgb.empty();
}

// Largest JPEG decode denominator that keeps the longer side >= maxSide.
int rgbaDenominator(int w, int h, int maxSide) {
    int big = std::max(w, h);
    int d = 1;
    while (d < 8 && big / (d * 2) >= maxSide) d *= 2;
    return d;
}

} // namespace

bool decodeImageRgba(const std::string& path, int maxSide, core::RgbaImage& out, int& origW, int& origH) {
    std::vector<unsigned char> data;
    if (!readFile(path, data)) return false;
    out = {};
    if (data.size() > 3 && data[0] == 0xFF && data[1] == 0xD8) {
        tjhandle tj = tj3Init(TJINIT_DECOMPRESS);
        if (!tj) return false;
        bool ok = false;
        if (tj3DecompressHeader(tj, data.data(), data.size()) == 0) {
            origW = tj3Get(tj, TJPARAM_JPEGWIDTH);
            origH = tj3Get(tj, TJPARAM_JPEGHEIGHT);
            tjscalingfactor sf{1, rgbaDenominator(origW, origH, maxSide)};
            tj3SetScalingFactor(tj, sf);
            tj3Set(tj, TJPARAM_FASTUPSAMPLE, 1);
            int sw = TJSCALED(origW, sf), sh = TJSCALED(origH, sf);
            if (sw > 0 && sh > 0 && static_cast<size_t>(sw) * static_cast<size_t>(sh) <= kMaxPngPixels) {
                out.width = sw;
                out.height = sh;
                out.rgba.resize(static_cast<size_t>(sw) * static_cast<size_t>(sh) * 4);
                ok = tj3Decompress8(tj, data.data(), data.size(), out.rgba.data(), sw * 4, TJPF_RGBA) == 0 ||
                     tj3GetErrorCode(tj) == TJERR_WARNING;
            }
        }
        tj3Destroy(tj);
        if (!ok) return false;
    } else if (data.size() > 8 && std::memcmp(data.data(), "\x89PNG", 4) == 0) {
        png_image img;
        std::memset(&img, 0, sizeof(img));
        img.version = PNG_IMAGE_VERSION;
        if (!png_image_begin_read_from_memory(&img, data.data(), data.size())) return false;
        if (img.width == 0 || img.height == 0 || static_cast<size_t>(img.width) * img.height > kMaxPngPixels) {
            png_image_free(&img);
            return false;
        }
        img.format = PNG_FORMAT_RGBA;
        origW = static_cast<int>(img.width);
        origH = static_cast<int>(img.height);
        out.width = origW;
        out.height = origH;
        out.rgba.resize(PNG_IMAGE_SIZE(img));
        if (!png_image_finish_read(&img, nullptr, out.rgba.data(), 0, nullptr)) {
            png_image_free(&img);
            return false;
        }
    } else {
        return false;
    }
    out = core::shrinkRgba(out, maxSide);
    core::bleedTransparent(out);
    return true;
}

bool decodeImageFile(const std::string& path, int w, int h, core::RgbImage& out, std::string* error) {
    std::vector<unsigned char> data;
    if (!readFile(path, data)) return fail(error, "cannot read " + path);
    // Trust the content, not the extension: ".jpg" backgrounds are often PNGs.
    if (data.size() > 3 && data[0] == 0xFF && data[1] == 0xD8) return decodeJpeg(data, w, h, out, error);
    if (data.size() > 8 && std::memcmp(data.data(), "\x89PNG", 4) == 0) return decodePng(data, w, h, out, error);
    return fail(error, "not a JPEG or PNG image");
}

BackgroundLoader::~BackgroundLoader() {
    if (!thread_) return;
    quit_ = true;
    LightEvent_Signal(&event_);
    threadJoin(thread_, U64_MAX);
    threadFree(thread_);
}

void BackgroundLoader::request(const std::string& path) {
    if (!initialised_) {
        LightEvent_Init(&event_, RESET_ONESHOT);
        LightLock_Init(&lock_);
        initialised_ = true;
    }
    LightLock_Lock(&lock_);
    pendingPath_ = path;
    hasPending_ = true;
    ++generation_;
    LightLock_Unlock(&lock_);
    if (!thread_) {
        // Below the main thread: decoding uses the time the main thread
        // spends waiting for vblank, so it never delays a frame.
        s32 prio = 0x30;
        svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
        prio = std::clamp<s32>(prio + 1, 0x18, 0x3F);
        thread_ = threadCreate(&BackgroundLoader::threadMain, this, 64 * 1024, prio, -1, false);
    }
    LightEvent_Signal(&event_);
}

bool BackgroundLoader::poll(std::string& path, std::vector<uint16_t>& pixels, bool& ok) {
    if (!initialised_) return false;
    LightLock_Lock(&lock_);
    bool ready = resultReady_ && resultGeneration_ == generation_;
    if (ready) {
        path = resultPath_;
        pixels.swap(result_);
        ok = resultOk_;
        resultReady_ = false;
    }
    LightLock_Unlock(&lock_);
    return ready;
}

void BackgroundLoader::threadMain(void* arg) { static_cast<BackgroundLoader*>(arg)->run(); }

void BackgroundLoader::run() {
    std::vector<uint16_t> tiled;
    while (!quit_) {
        LightEvent_Wait(&event_);
        if (quit_) break;
        LightLock_Lock(&lock_);
        if (!hasPending_) {
            LightLock_Unlock(&lock_);
            continue;
        }
        std::string path = pendingPath_;
        unsigned gen = generation_;
        hasPending_ = false;
        LightLock_Unlock(&lock_);

        // "file\x01radius" asks for a blurred copy.
        std::string file = path;
        int blur = 0;
        size_t mark = path.find('\x01');
        if (mark != std::string::npos) {
            file = path.substr(0, mark);
            blur = std::atoi(path.c_str() + mark + 1);
        }
        core::RgbImage img;
        bool ok = !file.empty() && decodeImageFile(file, kWidth, kHeight, img);
        if (ok && blur > 0) core::blurRgb(img, blur);
        tiled.assign(static_cast<size_t>(kTexWidth) * kTexHeight, 0);
        if (ok) core::tileRgb565(img, kTexWidth, kTexHeight, tiled.data());

        LightLock_Lock(&lock_);
        resultPath_ = path;
        result_.swap(tiled);
        resultOk_ = ok;
        resultGeneration_ = gen;
        resultReady_ = true;
        LightLock_Unlock(&lock_);
    }
}

} // namespace platform
