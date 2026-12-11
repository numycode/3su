#pragma once

// Difficulty-derived values (approach time, hit windows, circle radius,
// spinner requirements).
//
// Ported from osu!lazer (ppy/osu, MIT licence, commit 5d35787b):
//   osu.Game/Beatmaps/IBeatmapDifficultyInfo.cs           (DifficultyRange)
//   osu.Game.Rulesets.Osu/Objects/OsuHitObject.cs          (preempt, fade-in, scale)
//   osu.Game.Rulesets.Osu/Scoring/OsuHitWindows.cs         (hit windows)
//   osu.Game/Rulesets/Objects/Legacy/LegacyRulesetExtensions.cs (scale from CS)
//   osu.Game.Rulesets.Osu/Objects/Spinner.cs               (spins required)
// See THIRD_PARTY_NOTICES.md.

namespace core {

struct Beatmap;

// Same expression order as lazer so the floating-point results match.
inline double difficultyRange(double difficulty) { return (difficulty - 5.0) / 5.0; }

inline double difficultyRange(double difficulty, double min, double mid, double max) {
    if (difficulty > 5.0) return mid + (max - mid) * difficultyRange(difficulty);
    if (difficulty < 5.0) return mid + (mid - min) * difficultyRange(difficulty);
    return mid;
}

struct DifficultyAttributes {
    double preempt = 1200.0;    // ms before the hit time the object appears
    double fadeIn = 400.0;      // ms to fade in
    double window300 = 49.5;    // Great, +- ms
    double window100 = 99.5;    // Ok
    double window50 = 149.5;    // Meh
    double missWindow = 400.0;  // clicks earlier than this do nothing
    float scale = 0.5f;         // object scale (1 = 64 osu!px radius)
    double radius = 32.0;       // osu!px
    double clearRps = 2.5;      // spins per second needed to clear a spinner
    double completeRps = 6.33;  // spins per second for all bonus spins
};

DifficultyAttributes computeDifficulty(double cs, double ar, double od);
DifficultyAttributes computeDifficulty(const Beatmap& map);

// Spinner requirements for a spinner of `durationMs`.
int spinsRequired(const DifficultyAttributes& d, double durationMs);
int maximumBonusSpins(const DifficultyAttributes& d, double durationMs);
constexpr int kBonusSpinsGap = 2;

constexpr float kObjectRadius = 64.0f;
constexpr double kFollowAreaScale = 2.4; // DrawableSliderBall.FOLLOW_AREA
constexpr double kTailLeniency = -36.0;  // SliderEventGenerator.TAIL_LENIENCY

} // namespace core
