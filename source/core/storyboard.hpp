#pragma once

// Storyboards from a beatmap's [Events] section and its .osb file: sprites,
// animations and samples with their commands, evaluated at a given time.
//
// Parsing and command semantics are ported from osu!lazer's
// LegacyStoryboardDecoder, StoryboardSprite and StoryboardCommandGroup /
// StoryboardLoopingGroup (MIT, ppy Pty Ltd); see THIRD_PARTY_NOTICES.md.
// Trigger groups (T) run when gameplay fires them (StoryboardTriggerController):
// Passing, Failing, HitObjectHit and HitSound... triggers.

#include <cstdint>
#include <string>
#include <vector>

namespace core {

enum class SbLayer : uint8_t { Background = 0, Fail, Pass, Foreground, Overlay, Count };

// Legacy origins; the sprite's position is this point of its image.
enum class SbOrigin : uint8_t { TopLeft, TopCentre, TopRight, CentreLeft, Centre, CentreRight, BottomLeft, BottomCentre, BottomRight };

template <typename T>
struct SbCommand {
    double start = 0, end = 0;
    int easing = 0;
    T from{}, to{};
};

struct SbVec {
    float x = 0, y = 0;
};
struct SbColour {
    float r = 1, g = 1, b = 1;
};

// One property's commands, sorted by (start, end). Loops are expanded.
template <typename T>
struct SbTrack {
    std::vector<SbCommand<T>> cmds;
    bool empty() const { return cmds.empty(); }
};

struct SbTracks {
    SbTrack<float> mx, my, scale, rotation, alpha;
    SbTrack<SbVec> vscale;
    SbTrack<SbColour> colour;
    SbTrack<bool> additive, flipH, flipV;
    bool empty() const;
};

struct SbSprite {
    SbLayer layer = SbLayer::Foreground;
    SbOrigin origin = SbOrigin::TopLeft;
    std::string path; // relative to the beatmap folder, as written ('/' separators)
    float x = 0, y = 0;
    // Animations: path "a.png" with frameCount 3 uses a0.png, a1.png, a2.png.
    int frameCount = 0; // 0 for a plain sprite
    double frameDelay = 0;
    bool loopOnce = false;

    SbTracks tracks; // loops are merged in by finalizeStoryboard
    struct Loop {
        double start = 0;
        int iterations = 1;
        SbTracks tracks; // times relative to `start`
    };
    std::vector<Loop> loops; // emptied by finalizeStoryboard

    struct Trigger {
        std::string name;                  // "Passing", "HitSoundClap", ...
        double start = -1e300, end = 1e300; // when it can fire
        SbTracks tracks;                   // times relative to when it fires
    };
    std::vector<Trigger> triggers;
    // Runtime: the latest firings, oldest first (trigger index, time).
    std::vector<std::pair<uint16_t, double>> fired;

    double startTime = 0, endTime = 0; // when it can be visible (lazer's StartTime / EndTimeForDisplay)
    double animStart = 0;              // earliest command: where the animation starts

};

struct SbSample {
    double time = 0;
    SbLayer layer = SbLayer::Foreground;
    std::string path;
    int volume = 100;
};

// What the drawable looks like at a time (storyboard space: 640x480, or the
// 854-wide widescreen area starting at x = -107).
struct SbState {
    float x = 0, y = 0;
    float scaleX = 1, scaleY = 1;
    float rotation = 0; // radians, clockwise
    float alpha = 1;
    SbColour colour;
    bool additive = false, flipH = false, flipV = false;
};

struct Storyboard {
    std::vector<SbSprite> sprites; // file order (later ones draw on top within a layer)
    std::vector<SbSample> samples; // sorted by time
    std::string videoPath;         // from a Video event, if any
    double videoOffset = 0;
    bool widescreen = false;
    bool empty() const { return sprites.empty() && samples.empty() && videoPath.empty(); }
};

// Parse one file's text (a .osu or a .osb) into `sb`, appending. Variables
// ([Variables]) apply within that file. Bad lines are skipped.
// `formatVersion` matters for old animation frame delays (< 6).
void parseStoryboard(const std::string& text, Storyboard& sb, int formatVersion = 14);

// Finish after all files are parsed: sorts tracks, expands loops, computes
// start and end times and sorts samples.
void finalizeStoryboard(Storyboard& sb);

// Fire triggers at `time` (only within each trigger's own time range).
// kind: "Passing", "Failing" or "HitObjectHit".
void fireTriggers(Storyboard& sb, const char* kind, double time);
// HitSound triggers, for the samples one hit played.
struct SampleRequest;
void fireHitSoundTriggers(Storyboard& sb, const std::vector<SampleRequest>& samples, double time);
// Whether a HitSound trigger name matches these samples (lazer's
// HitSampleTriggerDefinition). False for names that are not HitSound ones.
bool hitSoundTriggerMatches(const std::string& name, const std::vector<SampleRequest>& samples);
void clearFiredTriggers(Storyboard& sb); // on restart

// The sprite's state at `time`. Before a property's first command the first
// command's start value applies. A fired trigger's commands take over a
// property from when they start until a later sprite command starts.
SbState evaluate(const SbSprite& s, double time);

// The animation frame shown at `time` (0 for plain sprites).
int animationFrame(const SbSprite& s, double time);

// "a.png", 2 -> "a2.png"
std::string animationFramePath(const std::string& path, int frame);

// Offset (fraction of width/height) of the origin point from the top left.
void originOffset(SbOrigin o, float& fx, float& fy);

// True if a sprite uses this file (case-insensitive, '\' or '/'), so the
// storyboard replaces the beatmap background (lazer: ReplacesBackground).
bool storyboardUsesFile(const Storyboard& sb, const std::string& file);

// --- For drawing on a small screen -------------------------------------------

// Upper bound of the sprite's drawn scale (Scale times VectorScale, trigger
// commands included), so its image can be kept no bigger than drawn.
float maxDrawScale(const SbSprite& s);

// One image file and when it is needed: the first start and last end of the
// sprites (or animation frames) that use it, and the largest scale drawn.
struct SbImageUse {
    std::string path; // as written by the first sprite that uses it
    double first = 0, last = 0;
    float scale = 1;
};
// Sorted by `first`; one entry per file (case-insensitive).
std::vector<SbImageUse> imageUses(const Storyboard& sb);

// The sprites that can be visible at a time, in file order, kept up to date
// as time moves forward (only sprites that start or end are touched); a step
// back of more than 50 ms rebuilds it.
class SbActiveSet {
public:
    const std::vector<uint32_t>& at(const Storyboard& sb, double time);

private:
    std::vector<uint32_t> byStart_, active_;
    size_t next_ = 0, built_ = 0; // built_: sprite count byStart_ was made for
    double last_ = -1e300;
};

} // namespace core
