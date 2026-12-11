#include "difficulty.hpp"

#include "beatmap.hpp"

namespace core {

DifficultyAttributes computeDifficulty(double cs, double ar, double od) {
    DifficultyAttributes a;
    a.preempt = difficultyRange(ar, 1800.0, 1200.0, 450.0);
    a.fadeIn = difficultyRange(ar, 1200.0, 800.0, 300.0);
    a.window300 = 80.0 - 6.0 * od;
    a.window100 = 140.0 - 8.0 * od;
    a.window50 = 200.0 - 10.0 * od;
    a.radius = 54.4 - 4.48 * cs;
    a.spinnerRps = difficultyRange(od, 1.5, 2.5, 3.75);
    return a;
}

DifficultyAttributes computeDifficulty(const Beatmap& map) {
    return computeDifficulty(map.circleSize, map.ar(), map.overallDifficulty);
}

} // namespace core
