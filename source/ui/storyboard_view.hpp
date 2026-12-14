#pragma once

// Plays a beatmap's storyboard on the top screen, like lazer's
// DrawableStoryboard: the .osu's own [Events] plus the folder's .osb are
// parsed on a worker thread, which then decodes each image just before it
// is first needed (a few seconds ahead), shrunk to the size it is drawn at,
// as a 16-bit texture, within a memory budget. The main thread uploads a few
// per frame and frees each one after its last use; sprites whose image is
// not ready yet are skipped. Only sprites active at the time are visited.

#include <3ds.h>
#include <citro2d.h>

#include <atomic>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "hitsounds.hpp"
#include "image.hpp"
#include "storyboard.hpp"

namespace ui {

class StoryboardView {
public:
    ~StoryboardView();
    // Start loading for a beatmap (folder, the .osu text and its format version).
    void load(const std::string& folder, const std::string& osuText, int formatVersion);
    // Stop the worker and free every texture.
    void unload();

    // Upload finished images and free spent ones; call once per frame before drawing.
    void prepare(double time);
    // Play storyboard samples between the last call and `time` (no sound on a seek back).
    void playSamples(double time, bool passing);
    void resetSamples(double time); // also forgets fired triggers
    // A scored hit at `time` and the samples it played (HitObjectHit and HitSound triggers).
    void hitTriggers(double time, const std::vector<core::SampleRequest>& samples);

    // Layers below the HUD (Background, Fail or Pass, Foreground), or the
    // Overlay layer above it. `dim` darkens like the background dim.
    void drawLayers(double time, bool passing, float dim);
    void drawOverlay(double time, float dim);

    bool ready() const { return parsed_; }
    bool hasSprites() const { return parsed_ && !sb_.sprites.empty(); }
    // The storyboard draws the beatmap background itself (lazer: ReplacesBackground).
    bool replacesBackground(const std::string& backgroundFile) const;
    const core::Storyboard& storyboard() const { return sb_; }

private:
    struct Tex {
        C3D_Tex tex;
        Tex3DS_SubTexture sub;
        float w = 0, h = 0; // the image file's own size, in storyboard pixels
        double last = 0;    // freed after this time
        size_t bytes = 0;
        bool ok = false;
    };
    struct Decoded {
        std::string key;
        std::vector<uint16_t> tiled; // tw x th, RGB565 or RGBA4444
        int tw = 0, th = 0, iw = 0, ih = 0; // texture and image sizes
        int w = 0, h = 0;                    // the file's own size
        bool opaque = false, ok = false;
        double last = 0;
    };

    static void threadMain(void* arg);
    void run();
    void drawRange(double time, bool passing, float dim, bool overlay);
    const Tex* texture(const std::string& relPath);

    std::string folder_, osuText_;
    int formatVersion_ = 14;
    core::Storyboard sb_;           // owned by the worker until parsed_ is set
    std::atomic<bool> parsed_{false};
    std::atomic<bool> quit_{false};
    Thread thread_ = nullptr;
    LightLock lock_;
    bool lockInit_ = false;
    std::vector<core::SbImageUse> uses_; // set by the worker before parsed_
    std::vector<Decoded> done_;     // decoded, waiting for upload (under lock_)
    std::unordered_set<std::string> resident_; // keys queued or uploaded (under lock_)
    size_t queuedBytes_ = 0;        // under lock_
    std::atomic<size_t> textureBytes_{0};
    std::atomic<int> playMs_{0};
    std::atomic<bool> restart_{false}; // the time went back: look at every image again
    double lastPrepare_ = -1e18;
    std::unordered_map<std::string, Tex> textures_; // lowercase relative path
    core::SbActiveSet active_;
    bool samplesPreloaded_ = false;
    size_t sampleIndex_ = 0;
    double lastSampleTime_ = -1e18;
    bool lastPassing_ = true; // lazer starts passing
};

} // namespace ui
