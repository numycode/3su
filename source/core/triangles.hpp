#pragma once

// The rising triangles inside Triangles-skin hit circles (lazer's
// TrianglesPiece on osu.Game/Graphics/Backgrounds/Triangles, MIT, see
// THIRD_PARTY_NOTICES.md). Worked out from the time alone, no state.

#include <cstdint>

#include "vec2.hpp"

namespace core {

struct CircleTriangle {
    Vec2 v[3];   // in the circle's 128 unit box, (0,0) top left
    float shade; // 0 black .. 1 white
};

constexpr int kCircleTriangles = 11; // AimCount for a 128x128 piece, TriangleScale 1.2, SpawnRatio 0.5

// The triangles still showing `elapsedMs` after the circle appeared; returns how many.
// shortcut: own random numbers, not .NET's Random(seed), so the pattern differs from lazer's.
int circleTriangles(uint32_t seed, double elapsedMs, CircleTriangle out[kCircleTriangles]);

// Clip a convex polygon (n <= 8) to a 32-sided disc; `out` holds at least n + 32 points.
int clipToDisc(const Vec2* in, int n, Vec2 centre, float radius, Vec2* out);

} // namespace core
