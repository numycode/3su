#pragma once

// Slider path generation: linear, bezier (with red anchors), perfect circle
// and catmull curves, trimmed or extended to the expected pixel length.

#include <vector>

#include "beatmap.hpp"
#include "vec2.hpp"

namespace core {

// Builds the sampled path for `controlPoints` and trims/extends it to
// `expectedLength`. Writes points and cumulative lengths.
void buildSliderPath(CurveType type, const std::vector<Vec2>& controlPoints, double expectedLength,
                     std::vector<Vec2>& outPoints, std::vector<float>& outLengths);

// Position at `progress` (0..1) along a path built by buildSliderPath.
Vec2 pathPositionAt(const std::vector<Vec2>& points, const std::vector<float>& lengths, float progress);

} // namespace core
