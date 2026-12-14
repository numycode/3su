#include "storyboard_view.hpp"

#include <dirent.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "gfx.hpp"
#include "image_loader.hpp"
#include "sfx.hpp"

namespace ui {
namespace {

constexpr int kMaxSide = 512;          // texture side cap; the top screen is 400x240
constexpr size_t kMaxQueued = 6;       // decoded images waiting for upload
constexpr int kUploadsPerFrame = 3;
constexpr int kLookaheadMs = 3000;     // load images this long before their first use
constexpr double kFreeAfterMs = 200;   // free them this long after their last
constexpr float kScale = 0.5f;         // storyboard pixels (640x480) to top-screen pixels
constexpr float kOffsetX = (400.0f - 640.0f * kScale) / 2.0f;
constexpr size_t kMaxSamplesPreloaded = 48;

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool readText(const std::string& path, std::string& out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    out.clear();
    char buf[16384];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) {
        out.append(buf, n);
        if (out.size() > (16u << 20)) break; // absurd .osb: stop reading
    }
    std::fclose(f);
    return true;
}

size_t textureBudget() {
    bool isNew = false;
    APT_CheckNew3DS(&isNew);
    return isNew ? (12u << 20) : (6u << 20);
}

} // namespace

StoryboardView::~StoryboardView() { unload(); }

void StoryboardView::load(const std::string& folder, const std::string& osuText, int formatVersion) {
    unload();
    if (!lockInit_) {
        LightLock_Init(&lock_);
        lockInit_ = true;
    }
    folder_ = folder;
    osuText_ = osuText;
    formatVersion_ = formatVersion;
    quit_ = false;
    parsed_ = false;
    s32 prio = 0x30;
    svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    prio = std::clamp<s32>(prio + 1, 0x18, 0x3F);
    thread_ = threadCreate(&StoryboardView::threadMain, this, 64 * 1024, prio, -1, false);
}

void StoryboardView::unload() {
    if (thread_) {
        quit_ = true;
        threadJoin(thread_, U64_MAX);
        threadFree(thread_);
        thread_ = nullptr;
    }
    for (auto& [k, t] : textures_)
        if (t.ok) C3D_TexDelete(&t.tex);
    textures_.clear();
    textureBytes_ = 0;
    if (lockInit_) {
        LightLock_Lock(&lock_);
        done_.clear();
        resident_.clear();
        queuedBytes_ = 0;
        LightLock_Unlock(&lock_);
    }
    sb_ = core::Storyboard();
    uses_.clear();
    active_ = core::SbActiveSet();
    parsed_ = false;
    restart_ = false;
    lastPrepare_ = -1e18;
    samplesPreloaded_ = false;
    osuText_.clear();
    sampleIndex_ = 0;
    lastSampleTime_ = -1e18;
}

void StoryboardView::threadMain(void* arg) { static_cast<StoryboardView*>(arg)->run(); }

void StoryboardView::run() {
    core::Storyboard sb;
    core::parseStoryboard(osuText_, sb, formatVersion_);
    // The folder's storyboard file (lazer reads the one .osb next to the maps).
    if (DIR* d = opendir(folder_.c_str())) {
        while (dirent* e = readdir(d)) {
            std::string name = e->d_name;
            if (name.size() > 4 && lower(name.substr(name.size() - 4)) == ".osb") {
                std::string text;
                if (readText(folder_ + "/" + name, text)) core::parseStoryboard(text, sb, formatVersion_);
                break;
            }
        }
        closedir(d);
    }
    if (quit_) return;
    core::finalizeStoryboard(sb);
    uses_ = core::imageUses(sb);
    sb_ = std::move(sb);
    parsed_ = true;

    const size_t budget = textureBudget();
    size_t i = 0;
    while (!quit_) {
        if (restart_.exchange(false)) i = 0;
        if (i >= uses_.size()) { // all loaded; stay for a seek back
            svcSleepThread(20 * 1000 * 1000);
            continue;
        }
        const core::SbImageUse& u = uses_[i];
        const int now = playMs_;
        if (u.last < now) { // already over
            ++i;
            continue;
        }
        if (u.first > now + kLookaheadMs) { // not needed yet
            svcSleepThread(5 * 1000 * 1000);
            continue;
        }
        const std::string key = lower(u.path);
        LightLock_Lock(&lock_);
        bool resident = resident_.count(key) != 0;
        size_t queued = done_.size(), queuedBytes = queuedBytes_;
        LightLock_Unlock(&lock_);
        if (resident) {
            ++i;
            continue;
        }
        // Wait for room: the main thread uploads, and frees images after their last use.
        if (queued >= kMaxQueued || textureBytes_ + queuedBytes >= budget) {
            svcSleepThread(5 * 1000 * 1000);
            continue;
        }
        Decoded d;
        d.key = key;
        d.last = u.last;
        core::RgbaImage img;
        if (u.path.find("..") == std::string::npos &&
            platform::decodeImageRgba(folder_ + "/" + u.path, kMaxSide, img, d.w, d.h) && img.width > 0) {
            // No bigger than drawn: storyboard pixels times the largest scale, on the top screen.
            float drawn = std::max(d.w, d.h) * u.scale * kScale;
            int target = std::clamp(static_cast<int>(std::ceil(drawn)), 8, kMaxSide);
            if (std::max(img.width, img.height) > target) img = core::shrinkRgba(img, target);
            d.iw = img.width;
            d.ih = img.height;
            d.tw = core::textureSide(img.width);
            d.th = core::textureSide(img.height);
            d.tiled.resize(static_cast<size_t>(d.tw) * static_cast<size_t>(d.th));
            d.opaque = core::tileRgba16(img, d.tw, d.th, d.tiled.data());
            d.ok = true;
        }
        LightLock_Lock(&lock_);
        queuedBytes_ += d.tiled.size() * 2;
        resident_.insert(key);
        done_.push_back(std::move(d));
        LightLock_Unlock(&lock_);
        ++i;
    }
}

void StoryboardView::prepare(double time) {
    if (!thread_ || !lockInit_) return;
    playMs_ = static_cast<int>(std::clamp(time, -1e9, 1e9));
    if (time < lastPrepare_ - 500.0) restart_ = true; // a seek back (restart): images may be needed again
    lastPrepare_ = time;
    if (parsed_ && !samplesPreloaded_) {
        // Load the storyboard's samples now, not in the middle of the song.
        samplesPreloaded_ = true;
        std::unordered_set<std::string> seen;
        for (const auto& s : sb_.samples)
            if (seen.size() < kMaxSamplesPreloaded && seen.insert(lower(s.path)).second)
                platform::Sfx::get().preloadBeatmapFile(s.path);
    }
    // Free images whose last use is over.
    for (auto it = textures_.begin(); it != textures_.end();) {
        if (it->second.last >= time - kFreeAfterMs) {
            ++it;
            continue;
        }
        if (it->second.ok) C3D_TexDelete(&it->second.tex);
        textureBytes_ -= it->second.bytes;
        LightLock_Lock(&lock_);
        resident_.erase(it->first);
        LightLock_Unlock(&lock_);
        it = textures_.erase(it);
    }
    for (int n = 0; n < kUploadsPerFrame; ++n) {
        Decoded d;
        LightLock_Lock(&lock_);
        bool have = !done_.empty();
        if (have) {
            d = std::move(done_.front());
            done_.erase(done_.begin());
            queuedBytes_ -= d.tiled.size() * 2;
        }
        LightLock_Unlock(&lock_);
        if (!have) break;
        Tex& t = textures_[d.key];
        t.last = d.last; // a failed image stays as a placeholder until then, so it is not retried
        if (!d.ok) continue;
        if (!C3D_TexInit(&t.tex, static_cast<u16>(d.tw), static_cast<u16>(d.th), d.opaque ? GPU_RGB565 : GPU_RGBA4))
            continue;
        std::memcpy(t.tex.data, d.tiled.data(), d.tiled.size() * 2);
        C3D_TexFlush(&t.tex);
        C3D_TexSetFilter(&t.tex, GPU_LINEAR, GPU_LINEAR);
        C3D_TexSetWrap(&t.tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
        t.sub = {static_cast<u16>(d.iw), static_cast<u16>(d.ih), 0.0f, 1.0f,
                 static_cast<float>(d.iw) / static_cast<float>(d.tw),
                 1.0f - static_cast<float>(d.ih) / static_cast<float>(d.th)};
        t.w = static_cast<float>(d.w);
        t.h = static_cast<float>(d.h);
        t.bytes = d.tiled.size() * 2;
        t.ok = true;
        textureBytes_ += t.bytes;
    }
}

const StoryboardView::Tex* StoryboardView::texture(const std::string& relPath) {
    auto it = textures_.find(lower(relPath));
    return it != textures_.end() && it->second.ok ? &it->second : nullptr;
}

bool StoryboardView::replacesBackground(const std::string& backgroundFile) const {
    if (!parsed_ || backgroundFile.empty()) return false;
    // The background path is absolute; compare the part inside the folder.
    std::string rel = backgroundFile;
    if (rel.size() > folder_.size() + 1 && rel.compare(0, folder_.size(), folder_) == 0) rel = rel.substr(folder_.size() + 1);
    return core::storyboardUsesFile(sb_, rel);
}

void StoryboardView::resetSamples(double time) {
    sampleIndex_ = 0;
    if (parsed_)
        while (sampleIndex_ < sb_.samples.size() && sb_.samples[sampleIndex_].time < time) ++sampleIndex_;
    lastSampleTime_ = time;
    lastPassing_ = true;
    if (parsed_) core::clearFiredTriggers(sb_);
}

void StoryboardView::hitTriggers(double time, const std::vector<core::SampleRequest>& samples) {
    if (!parsed_) return;
    core::fireTriggers(sb_, "HitObjectHit", time);
    if (!samples.empty()) core::fireHitSoundTriggers(sb_, samples, time);
}

void StoryboardView::playSamples(double time, bool passing) {
    if (!parsed_) return;
    if (time < lastSampleTime_) {
        resetSamples(time);
        return;
    }
    if (passing != lastPassing_) core::fireTriggers(sb_, passing ? "Passing" : "Failing", time);
    lastPassing_ = passing;
    auto& sfx = platform::Sfx::get();
    while (sampleIndex_ < sb_.samples.size() && sb_.samples[sampleIndex_].time <= time) {
        const core::SbSample& s = sb_.samples[sampleIndex_++];
        if (s.layer == core::SbLayer::Fail && passing) continue;
        if (s.layer == core::SbLayer::Pass && !passing) continue;
        if (time - s.time > 200.0) continue; // long past (after a skip): stay quiet
        sfx.playBeatmapFile(s.path, std::clamp(s.volume, 0, 100) / 100.0f);
    }
    lastSampleTime_ = time;
}

void StoryboardView::drawRange(double time, bool passing, float dim, bool overlay) {
    if (!parsed_) return;
    const float k = 1.0f - std::clamp(dim, 0.0f, 1.0f);
    bool additive = false;
    const std::vector<uint32_t>& active = active_.at(sb_, time);
    auto drawLayer = [&](core::SbLayer layer) {
        for (uint32_t index : active) {
            const core::SbSprite& s = sb_.sprites[index];
            if (s.layer != layer || time < s.startTime || time > s.endTime) continue;
            if (vertexBudgetLeft() < 12) return;
            core::SbState st = core::evaluate(s, time);
            if (st.alpha <= 0.001f || st.scaleX == 0.0f || st.scaleY == 0.0f) continue;
            const std::string& path =
                s.frameCount > 0 ? core::animationFramePath(s.path, core::animationFrame(s, time)) : s.path;
            const Tex* t = texture(path);
            if (!t) continue;
            if (st.additive != additive) {
                additive = st.additive;
                setAdditive(additive);
            }
            Tex3DS_SubTexture sub = t->sub;
            if (st.flipH) std::swap(sub.left, sub.right);
            if (st.flipV) std::swap(sub.top, sub.bottom);
            C2D_Image img{const_cast<C3D_Tex*>(&t->tex), &sub};
            float fx, fy;
            core::originOffset(s.origin, fx, fy);
            C2D_DrawParams p;
            p.pos.w = t->w * st.scaleX * kScale;
            p.pos.h = t->h * st.scaleY * kScale;
            p.pos.x = kOffsetX + st.x * kScale;
            p.pos.y = st.y * kScale;
            p.center.x = fx * p.pos.w;
            p.center.y = fy * p.pos.h;
            p.depth = 0.5f;
            p.angle = st.rotation;
            C2D_ImageTint tint;
            C2D_PlainImageTint(&tint, C2D_Color32f(st.colour.r * k, st.colour.g * k, st.colour.b * k, st.alpha), 1.0f);
            C2D_DrawImage(img, &p, &tint);
            countVertices(6);
        }
    };
    // Like lazer, a storyboard that is not widescreen is cut to its 4:3 area
    // (x 40..360 on the top screen). The area is centred, so the scissor is
    // the same whichever way the framebuffer is rotated.
    const bool mask = !sb_.widescreen;
    if (mask) {
        C2D_Flush();
        C3D_SetScissor(GPU_SCISSOR_NORMAL, 0, static_cast<u32>(kOffsetX), 240,
                       static_cast<u32>(kOffsetX + 640.0f * kScale));
    }
    if (overlay) {
        drawLayer(core::SbLayer::Overlay);
    } else {
        drawLayer(core::SbLayer::Background);
        drawLayer(passing ? core::SbLayer::Pass : core::SbLayer::Fail);
        drawLayer(core::SbLayer::Foreground);
    }
    if (additive) setAdditive(false);
    if (mask) {
        C2D_Flush();
        C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
    }
}

void StoryboardView::drawLayers(double time, bool passing, float dim) { drawRange(time, passing, dim, false); }
void StoryboardView::drawOverlay(double time, float dim) { drawRange(time, true, dim, true); }

} // namespace ui
