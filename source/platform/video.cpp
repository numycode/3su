#include "video.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "image.hpp"
#include "mp4.hpp"

namespace platform {
namespace {

constexpr size_t kInBufSize = 1u << 20; // largest NAL unit fed to the decoder
constexpr int kMaxDecodeSide = 1024;    // bigger videos are not tried
constexpr double kSeekAheadMs = 3000.0; // further behind than this: jump to a keyframe
constexpr int kMaxCatchUpFrames = 6;    // frames decoded per wake while catching up

bool isNal(uint8_t first, int type) { return (first & 0x1F) == type; }

} // namespace

VideoPlayer::~VideoPlayer() { close(); }

bool VideoPlayer::open(const std::string& path) {
    close();
    bool isNew = false;
    APT_CheckNew3DS(&isNew);
    if (!isNew) {
        failed_ = true;
        error_ = "video needs a New 3DS";
        return false;
    }
    if (!lockInit_) {
        LightLock_Init(&lock_);
        lockInit_ = true;
    }
    path_ = path;
    quit_ = false;
    failed_ = false;
    error_.clear();
    time_ = -1e9;
    frameReady_ = false;
    s32 prio = 0x30;
    svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    prio = std::clamp<s32>(prio + 1, 0x18, 0x3F);
    // The New 3DS's extra core if the system lets us have it, else core 0.
    thread_ = threadCreate(&VideoPlayer::threadMain, this, 32 * 1024, prio, 2, false);
    if (!thread_) thread_ = threadCreate(&VideoPlayer::threadMain, this, 32 * 1024, prio, -1, false);
    if (!thread_) return fail("cannot start the video thread");
    return true;
}

void VideoPlayer::close() {
    if (thread_) {
        quit_ = true;
        threadJoin(thread_, U64_MAX);
        threadFree(thread_);
        thread_ = nullptr;
    }
    if (lockInit_) {
        LightLock_Lock(&lock_);
        frame_.clear();
        frame_.shrink_to_fit();
        frameReady_ = false;
        LightLock_Unlock(&lock_);
    }
}

bool VideoPlayer::fail(const std::string& why) {
    error_ = why;
    failed_ = true;
    return false;
}

bool VideoPlayer::poll(std::vector<uint16_t>& pixels, int& width, int& height, int& texW, int& texH) {
    if (!lockInit_ || !thread_) return false;
    LightLock_Lock(&lock_);
    bool ready = frameReady_;
    if (ready) {
        pixels.swap(frame_);
        width = width_;
        height = height_;
        texW = texW_;
        texH = texH_;
        frameReady_ = false;
    }
    LightLock_Unlock(&lock_);
    return ready;
}

void VideoPlayer::threadMain(void* arg) { static_cast<VideoPlayer*>(arg)->run(); }

void VideoPlayer::run() {
    FILE* f = std::fopen(path_.c_str(), "rb");
    if (!f) {
        fail("cannot open " + path_);
        return;
    }
    std::setvbuf(f, nullptr, _IOFBF, 64 * 1024);
    std::fseek(f, 0, SEEK_END);
    long fileSize = std::ftell(f);
    auto read = [f](uint64_t off, void* buf, size_t n) {
        if (std::fseek(f, static_cast<long>(off), SEEK_SET) != 0) return false;
        return std::fread(buf, 1, n, f) == n;
    };
    core::Mp4Video v;
    std::string err;
    if (fileSize <= 0 || !core::parseMp4(read, static_cast<uint64_t>(fileSize), v, &err)) {
        std::fclose(f);
        fail("video: " + err);
        return;
    }
    if (v.width <= 0 || v.height <= 0 || v.width > kMaxDecodeSide || v.height > kMaxDecodeSide) {
        std::fclose(f);
        fail("video is too large for the hardware decoder here");
        return;
    }

    // Output: the decoded size if it fits a 512x512 texture, otherwise scaled
    // down by the decoder (in steps of 8 pixels, keeping the aspect ratio).
    int outW = v.width, outH = v.height;
    if (outW > kMaxTex || outH > kMaxTex) {
        double s = std::min(static_cast<double>(kMaxTex) / outW, static_cast<double>(kMaxTex) / outH);
        outW = std::max(8, static_cast<int>(outW * s) / 8 * 8);
        outH = std::max(8, static_cast<int>(outH * s) / 8 * 8);
    }
    const int texW = core::textureSide(outW), texH = core::textureSide(outH);
    const std::vector<double> shows = core::presentationTimes(v);

    u8* inBuf = static_cast<u8*>(linearMemAlign(kInBufSize, 0x40));
    u16* outBuf = static_cast<u16*>(linearMemAlign(static_cast<size_t>(outW) * static_cast<size_t>(outH) * 2, 0x40));
    if (!inBuf || !outBuf) {
        if (inBuf) linearFree(inBuf);
        if (outBuf) linearFree(outBuf);
        std::fclose(f);
        fail("not enough memory for video");
        return;
    }
    Result rc = mvdstdInit(MVDMODE_VIDEOPROCESSING, MVD_INPUT_H264, MVD_OUTPUT_RGB565, MVD_DEFAULT_WORKBUF_SIZE, nullptr);
    if (R_FAILED(rc)) {
        linearFree(inBuf);
        linearFree(outBuf);
        std::fclose(f);
        char msg[64];
        std::snprintf(msg, sizeof(msg), "hardware video decoder unavailable (0x%08lX)", static_cast<unsigned long>(rc));
        fail(msg);
        return;
    }
    MVDSTD_Config config;
    mvdstdGenerateDefaultConfig(&config, static_cast<u32>(v.width), static_cast<u32>(v.height), static_cast<u32>(outW),
                                static_cast<u32>(outH), nullptr, reinterpret_cast<u32*>(outBuf), reinterpret_cast<u32*>(outBuf));

    // One NAL unit, with the "00 00 01" start code the decoder wants.
    auto feed = [&](const uint8_t* nal, size_t n, bool& frameOut) {
        frameOut = false;
        if (n + 3 > kInBufSize) return true; // skip absurd units
        inBuf[0] = 0;
        inBuf[1] = 0;
        inBuf[2] = 1;
        std::memcpy(inBuf + 3, nal, n);
        GSPGPU_FlushDataCache(inBuf, n + 3);
        Result r = mvdstdProcessVideoFrame(inBuf, n + 3, 0, nullptr);
        if (!MVD_CHECKNALUPROC_SUCCESS(r)) return false;
        // As in devkitPro's MVD example: a picture can be rendered unless the
        // unit was a parameter set or was not fully processed.
        frameOut = r != MVD_STATUS_PARAMSET && r != MVD_STATUS_INCOMPLETEPROCESSING;
        return true;
    };
    auto feedParams = [&]() {
        bool out;
        for (const auto& s : v.sps)
            if (!feed(s.data(), s.size(), out)) return false;
        for (const auto& p : v.pps)
            if (!feed(p.data(), p.size(), out)) return false;
        return true;
    };

    std::vector<uint8_t> sample;
    std::vector<uint16_t> tiled;
    size_t next = 0;    // next sample to feed, decode order
    size_t shown = 0;   // frames out so far: the next one shows at shows[shown]
    bool ok = feedParams();
    if (!ok) fail("the decoder refused the video's parameters");

    while (ok && !quit_) {
        double t = time_.load();
        if (next >= v.samples.size() || t < 0.0 || (shown < shows.size() && shows[shown] > t)) {
            svcSleepThread(4 * 1000 * 1000); // nothing due yet
            continue;
        }
        // Far behind (an intro skip): restart from the last keyframe before now.
        if (shown < shows.size() && t - shows[shown] > kSeekAheadMs) {
            size_t k = core::keyframeBefore(v, t);
            if (k > next) {
                next = k;
                shown = static_cast<size_t>(std::lower_bound(shows.begin(), shows.end(), v.samples[k].ptsMs) - shows.begin());
                ok = feedParams();
                if (!ok) break;
            }
        }
        for (int n = 0; n < kMaxCatchUpFrames && next < v.samples.size() && !quit_; ++n) {
            const core::Mp4Sample& s = v.samples[next++];
            sample.resize(s.size);
            if (!read(s.offset, sample.data(), sample.size())) {
                ok = fail("cannot read the video");
                break;
            }
            bool frameOut = false;
            for (auto [off, len] : core::splitNalUnits(sample.data(), sample.size(), v.nalLengthSize)) {
                uint8_t type = sample[off] & 0x1F;
                if (type == 9 || type == 12) continue; // access unit delimiters and filler
                bool out = false;
                if (!feed(&sample[off], len, out)) {
                    ok = fail("the hardware decoder stopped on this video");
                    break;
                }
                // A picture is out once a slice (type 1 or 5) went through.
                if (out && (isNal(sample[off], 1) || isNal(sample[off], 5))) frameOut = true;
            }
            if (!ok || !frameOut) continue;
            if (mvdstdRenderVideoFrame(&config, true) != MVD_STATUS_OK) continue;
            ++shown;
            double nextDue = shown < shows.size() ? shows[shown] : 1e18;
            if (nextDue <= t) continue; // a newer frame is already due: don't bother showing this one
            GSPGPU_InvalidateDataCache(outBuf, static_cast<u32>(outW * outH * 2));
            tiled.assign(static_cast<size_t>(texW) * static_cast<size_t>(texH), 0);
            core::tile565Raster(outBuf, outW, outH, outW, texW, texH, tiled.data());
            LightLock_Lock(&lock_);
            frame_.swap(tiled);
            width_ = outW;
            height_ = outH;
            texW_ = texW;
            texH_ = texH;
            frameReady_ = true;
            LightLock_Unlock(&lock_);
            break; // one shown frame per wake
        }
    }

    mvdstdExit();
    linearFree(inBuf);
    linearFree(outBuf);
    std::fclose(f);
}

} // namespace platform
