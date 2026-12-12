#include "difficulty.hpp"

#include <algorithm>
#include <cmath>

#include "beatmap.hpp"

namespace core {

DifficultyAttributes computeDifficulty(double cs, double ar, double od) {
    DifficultyAttributes a;
    // OsuHitObject.ApplyDefaultsToSelf: preempt uses DifficultyRangeInt (truncation).
    a.preempt = static_cast<int>(difficultyRange(ar, 1800.0, 1200.0, 450.0));
    a.fadeIn = 400.0 * std::min(1.0, a.preempt / 450.0);

    // OsuHitWindows.SetDifficulty.
    a.window300 = std::floor(difficultyRange(od, 80.0, 50.0, 20.0)) - 0.5;
    a.window100 = std::floor(difficultyRange(od, 140.0, 100.0, 60.0)) - 0.5;
    a.window50 = std::floor(difficultyRange(od, 200.0, 150.0, 100.0)) - 0.5;
    a.missWindow = 400.0;

    // LegacyRulesetExtensions.CalculateScaleFromCircleSize(cs, applyFudge: true).
    const float brokenGamefieldRoundingAllowance = 1.00041f;
    a.scale = static_cast<float>(1.0f - 0.7f * difficultyRange(cs)) / 2.0f * brokenGamefieldRoundingAllowance;
    a.radius = kObjectRadius * a.scale;

    // Spinner.ApplyDefaultsToSelf.
    a.clearRps = difficultyRange(od, 90.0, 150.0, 225.0) / 60.0;
    a.completeRps = difficultyRange(od, 250.0, 380.0, 430.0) / 60.0;
    return a;
}

DifficultyAttributes computeDifficulty(const Beatmap& map) {
    return computeDifficulty(map.circleSize, map.ar(), map.overallDifficulty);
}

int spinsRequired(const DifficultyAttributes& d, double durationMs) {
    const double durationError = 0.0001;
    return static_cast<int>(std::min(d.clearRps * (durationMs / 1000.0) + durationError, 1e9));
}

int maximumBonusSpins(const DifficultyAttributes& d, double durationMs) {
    const double durationError = 0.0001;
    int complete = static_cast<int>(std::min(d.completeRps * (durationMs / 1000.0) + durationError, 1e9));
    return std::max(0, complete - spinsRequired(d, durationMs) - kBonusSpinsGap);
}

} // namespace core
