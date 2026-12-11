#include "curve.hpp"

#include <algorithm>
#include <cmath>

namespace core {
namespace {

constexpr float kPi = 3.14159265358979f;

// Bezier via repeated de Casteljau evaluation. The step count scales with the
// control polygon length so short curves stay cheap on the 3DS.
void appendBezier(const std::vector<Vec2>& pts, std::vector<Vec2>& out) {
    if (pts.size() < 2) {
        if (!pts.empty()) out.push_back(pts[0]);
        return;
    }
    if (pts.size() == 2) {
        out.push_back(pts[0]);
        out.push_back(pts[1]);
        return;
    }
    float polyLen = 0.0f;
    for (size_t i = 1; i < pts.size(); ++i) polyLen += distance(pts[i - 1], pts[i]);
    int steps = std::clamp(static_cast<int>(polyLen / 4.0f), 8, 256);

    std::vector<Vec2> tmp(pts.size());
    for (int s = 0; s <= steps; ++s) {
        float t = static_cast<float>(s) / static_cast<float>(steps);
        tmp = pts;
        for (size_t k = tmp.size() - 1; k > 0; --k)
            for (size_t i = 0; i < k; ++i) tmp[i] = lerp(tmp[i], tmp[i + 1], t);
        out.push_back(tmp[0]);
    }
}

// Returns false when the three points do not define a usable circle.
bool appendPerfectCircle(const std::vector<Vec2>& pts, std::vector<Vec2>& out) {
    if (pts.size() != 3) return false;
    Vec2 a = pts[0], b = pts[1], c = pts[2];
    float d = 2.0f * (a.x * (b.y - c.y) + b.x * (c.y - a.y) + c.x * (a.y - b.y));
    if (std::fabs(d) < 1e-3f) return false; // colinear

    float aSq = a.lengthSq(), bSq = b.lengthSq(), cSq = c.lengthSq();
    Vec2 center{(aSq * (b.y - c.y) + bSq * (c.y - a.y) + cSq * (a.y - b.y)) / d,
                (aSq * (c.x - b.x) + bSq * (a.x - c.x) + cSq * (b.x - a.x)) / d};
    float radius = distance(a, center);
    if (radius > 10000.0f) return false;

    float startAngle = std::atan2(a.y - center.y, a.x - center.x);
    float endAngle = std::atan2(c.y - center.y, c.x - center.x);

    // Direction: the sign of the cross product of (b - a) and (c - b).
    Vec2 ab = b - a, bc = c - b;
    bool clockwise = (ab.x * bc.y - ab.y * bc.x) < 0.0f;
    // In screen space (y down) a positive cross means increasing angle.
    if (!clockwise) {
        while (endAngle < startAngle) endAngle += 2.0f * kPi;
    } else {
        while (endAngle > startAngle) endAngle -= 2.0f * kPi;
    }

    float arc = std::fabs(endAngle - startAngle) * radius;
    int steps = std::clamp(static_cast<int>(arc / 4.0f), 4, 256);
    for (int s = 0; s <= steps; ++s) {
        float t = startAngle + (endAngle - startAngle) * (static_cast<float>(s) / static_cast<float>(steps));
        out.push_back({center.x + std::cos(t) * radius, center.y + std::sin(t) * radius});
    }
    return true;
}

Vec2 catmull(Vec2 p0, Vec2 p1, Vec2 p2, Vec2 p3, float t) {
    float t2 = t * t, t3 = t2 * t;
    return Vec2{
        0.5f * (2 * p1.x + (-p0.x + p2.x) * t + (2 * p0.x - 5 * p1.x + 4 * p2.x - p3.x) * t2 +
                (-p0.x + 3 * p1.x - 3 * p2.x + p3.x) * t3),
        0.5f * (2 * p1.y + (-p0.y + p2.y) * t + (2 * p0.y - 5 * p1.y + 4 * p2.y - p3.y) * t2 +
                (-p0.y + 3 * p1.y - 3 * p2.y + p3.y) * t3)};
}

void appendCatmull(const std::vector<Vec2>& pts, std::vector<Vec2>& out) {
    for (size_t i = 0; i + 1 < pts.size(); ++i) {
        Vec2 v1 = i > 0 ? pts[i - 1] : pts[i];
        Vec2 v2 = pts[i];
        Vec2 v3 = pts[i + 1];
        Vec2 v4 = i + 2 < pts.size() ? pts[i + 2] : v3 + (v3 - v2);
        const int steps = 32;
        for (int s = 0; s <= steps; ++s) out.push_back(catmull(v1, v2, v3, v4, static_cast<float>(s) / steps));
    }
}

void appendLinear(const std::vector<Vec2>& pts, std::vector<Vec2>& out) {
    for (const Vec2& p : pts) out.push_back(p);
}

} // namespace

void buildSliderPath(CurveType type, const std::vector<Vec2>& cps, double expectedLength,
                     std::vector<Vec2>& outPoints, std::vector<float>& outLengths) {
    outPoints.clear();
    outLengths.clear();
    if (cps.empty()) return;

    std::vector<Vec2> raw;
    raw.reserve(64);

    switch (type) {
    case CurveType::PerfectCircle:
        if (appendPerfectCircle(cps, raw)) break;
        raw.clear();
        [[fallthrough]];
    case CurveType::Bezier: {
        // A repeated point ("red anchor") splits the curve into segments.
        std::vector<Vec2> segment{cps[0]};
        for (size_t i = 1; i < cps.size(); ++i) {
            if (cps[i] == cps[i - 1]) {
                appendBezier(segment, raw);
                segment.assign(1, cps[i]);
            } else {
                segment.push_back(cps[i]);
            }
        }
        appendBezier(segment, raw);
        break;
    }
    case CurveType::Catmull:
        appendCatmull(cps, raw);
        break;
    case CurveType::Linear:
    default:
        appendLinear(cps, raw);
        break;
    }

    // Drop consecutive duplicates.
    for (const Vec2& p : raw) {
        if (outPoints.empty() || distanceSq(outPoints.back(), p) > 1e-6f) outPoints.push_back(p);
    }
    if (outPoints.empty()) outPoints.push_back(cps[0]);

    // Cumulative lengths.
    outLengths.resize(outPoints.size());
    outLengths[0] = 0.0f;
    for (size_t i = 1; i < outPoints.size(); ++i)
        outLengths[i] = outLengths[i - 1] + distance(outPoints[i - 1], outPoints[i]);

    if (expectedLength <= 0.0) return;
    const float expected = static_cast<float>(expectedLength);
    float total = outLengths.back();

    if (total > expected) {
        // Trim to expected length.
        size_t i = 1;
        while (i < outLengths.size() && outLengths[i] < expected) ++i;
        if (i < outLengths.size()) {
            float segLen = outLengths[i] - outLengths[i - 1];
            float t = segLen > 0.0f ? (expected - outLengths[i - 1]) / segLen : 0.0f;
            outPoints[i] = lerp(outPoints[i - 1], outPoints[i], t);
            outLengths[i] = expected;
            outPoints.resize(i + 1);
            outLengths.resize(i + 1);
        }
    } else if (total < expected && outPoints.size() >= 2) {
        // Extend the last segment in its direction.
        Vec2 dir = (outPoints.back() - outPoints[outPoints.size() - 2]).normalized();
        outPoints.push_back(outPoints.back() + dir * (expected - total));
        outLengths.push_back(expected);
    } else if (outPoints.size() == 1 && expected > 0.0f) {
        // Degenerate single point: extend to the right so the slider still has a length.
        outPoints.push_back(outPoints[0] + Vec2{expected, 0.0f});
        outLengths.push_back(expected);
    }
}

Vec2 pathPositionAt(const std::vector<Vec2>& points, const std::vector<float>& lengths, float progress) {
    if (points.empty()) return {};
    if (points.size() == 1) return points[0];
    progress = std::clamp(progress, 0.0f, 1.0f);
    float target = progress * lengths.back();
    auto it = std::lower_bound(lengths.begin(), lengths.end(), target);
    size_t i = static_cast<size_t>(it - lengths.begin());
    if (i == 0) return points[0];
    if (i >= points.size()) return points.back();
    float segLen = lengths[i] - lengths[i - 1];
    float t = segLen > 0.0f ? (target - lengths[i - 1]) / segLen : 0.0f;
    return lerp(points[i - 1], points[i], t);
}

} // namespace core
