#pragma once

// Which hit sound samples an object plays, following the .osu sample rules
// as lazer decodes them (LegacyBeatmapDecoder, ConvertHitObjectParser,
// LegacyHitSampleInfo):
//   - every hit plays "hitnormal" from the normal bank, plus "hitwhistle",
//     "hitfinish" and "hitclap" from the addition bank for the hitSound bits;
//   - a bank of 0 inherits: normal bank from the timing point, addition bank
//     from the normal bank;
//   - index and volume of 0 inherit from the timing point (sample control
//     points are looked up 5 ms late, like lazer's legacy leniency);
//   - a custom index > 0 lets the beatmap folder provide the file
//     ("soft-hitclap2.wav"); index 0 means skin/default only;
//   - a hitSample filename replaces the sounds with that one file.
// See THIRD_PARTY_NOTICES.md.

#include <string>
#include <vector>

#include "beatmap.hpp"

namespace core {

struct SampleRequest {
    std::string name;     // "soft-hitwhistle", "normal-slidertick", ...
    int index = 1;        // custom sample index (0: skin/default only)
    int volume = 100;     // percent
    std::string filename; // explicit file from the hitSample field, if any
};

const char* bankName(int sampleSet); // 1 normal, 2 soft, 3 drum (others: normal)

// Sounds for a circle (edge = -1), a slider edge (0 = head ... slides = tail),
// or a spinner's end (edge = -1).
std::vector<SampleRequest> hitSamples(const Beatmap& map, const HitObject& o, int edge = -1);
// A slider tick at `time`.
SampleRequest sliderTickSample(const Beatmap& map, const HitObject& o, double time);

// File names to try in the beatmap folder for a request, in order (may be empty).
std::vector<std::string> beatmapSampleFiles(const SampleRequest& r);

} // namespace core
