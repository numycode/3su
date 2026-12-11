#pragma once

// Beatmap model and .osu (standard mode) parser.
// Portable: no 3DS headers, so it builds and is unit tested on the host.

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

struct HitObject {
    ObjectType type = ObjectType::Circle;
    double time = 0.0;
    double endTime = 0.0; // == time for circles
    Vec2 pos;             // stack-adjusted position
    Vec2 rawPos;          // position as written in the file
    bool newCombo = false;
    int comboSkip = 0;
    int hitSound = 0;

    // Derived during post-processing.
    int comboIndex = 0;  // index into the combo colour list
    int comboNumber = 1; // number drawn on the circle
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
    double tailJudgeTime = 0.0;       // legacy "last tick" time (end judged slightly early)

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

    std::vector<TimingPoint> timingPoints;
    std::vector<HitObject> objects;
    std::vector<Color> comboColors;

    // Counts, filled by the parser even in metadata-only mode when possible.
    int circleCount = 0, sliderCount = 0, spinnerCount = 0;
    double firstTimeMs = 0.0; // time of the first object
    double lastTimeMs = 0.0;  // start time of the last object (end time once fully parsed)

    double ar() const { return approachRate < 0.0f ? overallDifficulty : approachRate; }
    double firstObjectTime() const { return objects.empty() ? 0.0 : objects.front().time; }
    double lastObjectEndTime() const;

    // Timing point lookup.
    const TimingPoint* uninheritedAt(double time) const;
    double sliderVelocityAt(double time) const; // SV multiplier (1.0 = no change)
    double beatLengthAt(double time) const;
};

struct ParseOptions {
    bool metadataOnly = false; // stop after [Difficulty]/[Events]; skip objects
};

// Parse .osu text. Returns false (and sets *error) when the file is unusable
// (not standard mode, no objects, malformed header).
bool parseBeatmap(const std::string& text, Beatmap& out, std::string* error = nullptr,
                  const ParseOptions& options = {});

// Default combo colours used when the map defines none (original palette).
const std::vector<Color>& defaultComboColors();

} // namespace core
