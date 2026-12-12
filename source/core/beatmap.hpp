#pragma once

// Beatmap model and .osu (standard mode) parser.
// Portable: no 3DS headers, so it builds and is unit tested on the host.
//
// Post-processing (combo information, slider events, stacking) is ported from
// osu!lazer (ppy/osu, MIT licence, commit 5d35787b):
//   osu.Game.Rulesets.Osu/Objects/OsuHitObject.cs        (UpdateComboInformation)
//   osu.Game.Rulesets.Osu/Objects/Slider.cs              (velocity, tick distance, nested objects)
//   osu.Game/Rulesets/Objects/SliderEventGenerator.cs    (ticks, repeats, tail)
//   osu.Game.Rulesets.Osu/Beatmaps/OsuBeatmapProcessor.cs (stacking)
// See THIRD_PARTY_NOTICES.md.

#include <cstdint>
#include <string>
#include <vector>

#include "vec2.hpp"

namespace core {

// osu! playfield size in osu!pixels.
constexpr float kPlayfieldWidth = 512.0f;
constexpr float kPlayfieldHeight = 384.0f;

struct Color {
    uint8_t r = 255, g = 255, b = 255;
};

struct TimingPoint {
    double time = 0.0;
    double beatLength = 500.0; // ms per beat (uninherited) or negative SV percent (inherited)
    int meter = 4;
    int sampleSet = 0;
    int sampleIndex = 0;
    int volume = 100;
    bool uninherited = true;
    bool kiai = false;
};

enum class ObjectType : uint8_t { Circle, Slider, Spinner };
enum class CurveType : uint8_t { Linear, Bezier, PerfectCircle, Catmull };

struct SliderTick {
    double time = 0.0;
    float progress = 0.0f; // 0..1 along the path (already direction-adjusted for the span)
    int span = 0;
};

// A slider's nested objects after the head, in judgement order.
struct SliderNested {
    enum class Kind : uint8_t { Tick, Repeat, Tail };
    Kind kind = Kind::Tick;
    double time = 0.0;
    float progress = 0.0f; // path progress (0..1)
    int span = 0;
};

// The hitSample field "normalSet:additionSet:index:volume:filename" (0 = inherit).
struct SampleSettings {
    int normalSet = 0;   // 0 auto, 1 normal, 2 soft, 3 drum
    int additionSet = 0;
    int index = 0;
    int volume = 0;      // percent
    std::string filename;
};

// A slider's head, repeats and tail each have their own sounds.
struct EdgeSound {
    int sounds = 0; // bit 1 whistle, 2 finish, 3 clap (same as hitSound)
    int normalSet = 0;
    int additionSet = 0;
};

struct BreakPeriod {
    double start = 0.0;
    double end = 0.0;
};

struct HitObject {
    ObjectType type = ObjectType::Circle;
    double time = 0.0;
    double endTime = 0.0; // == time for circles
    Vec2 pos;             // stack-adjusted position
    Vec2 rawPos;          // position as written in the file
    bool newCombo = false;
    int comboSkip = 0;
    int hitSound = 0; // bit 1 whistle, 2 finish, 3 clap
    SampleSettings samples;
    std::vector<EdgeSound> edges; // sliders: slides + 1 entries

    // Derived during post-processing.
    int comboIndex = 0;  // index into the combo colour list (combo index with offsets, 0-based)
    int comboNumber = 1; // number drawn on the circle
    bool lastInCombo = false;
    int stackHeight = 0;

    // Slider data.
    CurveType curveType = CurveType::Linear;
    std::vector<Vec2> controlPoints; // includes the head position as element 0
    int slides = 1;
    double pixelLength = 0.0;
    double spanDuration = 0.0;
    double velocity = 0.0;            // osu!px per ms
    std::vector<Vec2> path;           // sampled path (stack-adjusted), first point == pos
    std::vector<float> pathLength;    // cumulative length per path point
    std::vector<SliderTick> ticks;    // ticks for every span
    std::vector<double> repeatTimes;  // time of each reverse point
    std::vector<SliderNested> nested; // ticks, repeats and tail in judgement order

    // Spinner data.
    int spinsRequired = 1;
    int maximumBonusSpins = 0;

    Vec2 endPos() const;
    int spanCount() const { return slides; }
};

struct Beatmap {
    int formatVersion = 14;

    // [General]
    std::string audioFilename;
    int audioLeadIn = 0;
    int previewTime = -1;
    int mode = 0;
    float stackLeniency = 0.7f;
    int defaultSampleSet = 1;      // [General] SampleSet, for timing points without one
    int defaultSampleVolume = 100; // [General] SampleVolume

    // [Metadata]
    std::string title, titleUnicode, artist, artistUnicode, creator, version, source, tags;
    int beatmapId = 0;
    int beatmapSetId = -1;

    // [Difficulty]
    float hpDrainRate = 5.0f;
    float circleSize = 5.0f;
    float overallDifficulty = 5.0f;
    float approachRate = -1.0f; // < 0 means "same as OD" (old maps)
    double sliderMultiplier = 1.4;
    double sliderTickRate = 1.0;

    // [Events]
    std::string backgroundFile;
    std::vector<BreakPeriod> breaks;

    std::vector<TimingPoint> timingPoints;
    std::vector<HitObject> objects;
    std::vector<Color> comboColors;
    bool customComboColors = false; // the map set its own (else comboColors holds the default)

    // Counts, filled by the parser even in metadata-only mode when possible.
    int circleCount = 0, sliderCount = 0, spinnerCount = 0;
    double firstTimeMs = 0.0; // time of the first object
    double lastTimeMs = 0.0;  // start time of the last object (end time once fully parsed)
    double bpmMin = 0.0, bpmMax = 0.0, bpmMain = 0.0; // bpmMain: the BPM that lasts longest

    double ar() const { return approachRate < 0.0f ? overallDifficulty : approachRate; }
    double firstObjectTime() const { return objects.empty() ? 0.0 : objects.front().time; }
    double lastObjectEndTime() const;

    // Timing point lookup.
    const TimingPoint* uninheritedAt(double time) const;
    double sliderVelocityAt(double time) const; // SV multiplier (1.0 = no change)
    double beatLengthAt(double time) const;
    // Lazer's KiaiFlash on hit circles: the flash alpha (0..0.25) at `time`,
    // fading in 80 ms before each kiai beat and out over the rest of it.
    float kiaiFlash(double time) const;
};

struct ParseOptions {
    bool metadataOnly = false; // stop after [Difficulty]/[Events]; skip objects
};

// Parse .osu text. Returns false (and sets *error) when the file is unusable
// (not standard mode, no objects, malformed header).
bool parseBeatmap(const std::string& text, Beatmap& out, std::string* error = nullptr,
                  const ParseOptions& options = {});

// Recompute derived data (slider paths and nested objects, combos, spinner
// requirements, stacking) from the raw objects and difficulty. parseBeatmap
// calls this; mods call it again after changing difficulty or positions.
void postProcessBeatmap(Beatmap& map);

// Default combo colours used when the map defines none (original palette).
const std::vector<Color>& defaultComboColors();

} // namespace core
