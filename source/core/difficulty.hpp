#pragma once

// Difficulty-derived values (approach time, hit windows, circle radius).
// Formulas follow the public .osu / gameplay documentation.

namespace core {

struct Beatmap;

// Maps a 0..10 difficulty value onto min/mid/max (mid at 5).
inline double difficultyRange(double value, double min, double mid, double max) {
    if (value > 5.0) return mid + (max - mid) * (value - 5.0) / 5.0;
    if (value < 5.0) return mid - (mid - min) * (5.0 - value) / 5.0;
    return mid;
}

struct DifficultyAttributes {
    double preempt = 1200.0; // ms before hit time the object appears
    double fadeIn = 800.0;   // ms to fade in
    double window300 = 50.0; // +- ms
    double window100 = 100.0;
    double window50 = 150.0;
    double missWindow = 400.0; // clicks earlier than this are ignored
    double radius = 32.0;      // osu!px
    double spinnerRps = 2.5;   // rotations per second needed to clear a spinner
};

DifficultyAttributes computeDifficulty(double cs, double ar, double od);
DifficultyAttributes computeDifficulty(const Beatmap& map);

} // namespace core
