#pragma once

// Short sound effects (hit sounds, menu sounds) played on NDSP channels
// 8..23, next to the music stream on channel 0.
//
// A sound is looked up in this order:
//   1. the beatmap's own folder (when the beatmap asks for it, see
//      core::beatmapSampleFiles),
//   2. the user skin's folder (or, for Classic, sdmc:/3ds/3su/skin/),
//   3. the bundled samples of the chosen skin (core::skinSoundPaths),
//   4. 3su's own synthesized defaults (core::synthesizeDefault).

#include <3ds.h>

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "hitsounds.hpp"
#include "skin_config.hpp"

namespace platform {

struct Sound {
    int16_t* data = nullptr; // linear memory, interleaved PCM16
    u32 frames = 0;
    int channels = 1;
    int rate = 44100;
};

class Sfx {
public:
    static Sfx& get();

    void setVolume(float v) { volume_ = v; }
    float volume() const { return volume_; }

    // Menu and gameplay sounds by name ("menu-select", "combobreak", ...).
    void play(const std::string& name, float volume = 1.0f, float pan = 0.0f);
    // A beatmap hit sample: beatmap folder first, then skin, then default.
    void play(const core::SampleRequest& r, float pan = 0.0f);

    // A storyboard sample: a file in the beatmap folder (subfolders allowed).
    // preload() loads it now so playing it later does not touch the SD card.
    void playBeatmapFile(const std::string& relPath, float volume);
    void preloadBeatmapFile(const std::string& relPath);

    // Skin sounds come from this skin from now on (drops cached ones).
    void setSkin(core::SkinKind kind, const std::string& userPath);

    // Beatmap samples come from this folder until the next call (or clear).
    void setBeatmapFolder(const std::string& folder);
    void clearBeatmapSounds();
    void stopAll();

private:
    Sfx() = default;
    const Sound* skinSound(const std::string& name);
    const Sound* beatmapSound(const std::string& file);
    const Sound* beatmapPathSound(const std::string& relPath);
    void start(const Sound* s, float volume, float pan);

    std::unordered_map<std::string, Sound> skin_;    // name -> sound (data null: none)
    std::unordered_map<std::string, Sound> beatmap_; // lowercase file -> sound
    std::unordered_set<std::string> beatmapFiles_;   // lowercase names in the folder
    std::unordered_set<std::string> skinFiles_;
    bool skinListed_ = false;
    core::SkinKind kind_ = core::SkinKind::Argon;
    std::string userPath_;
    std::string folder_;
    float volume_ = 0.8f;

    static constexpr int kFirstChannel = 8;
    static constexpr int kVoices = 16;
    ndspWaveBuf waveBufs_[kVoices] = {};
    const Sound* playing_[kVoices] = {};
    int next_ = 0;
};

} // namespace platform
