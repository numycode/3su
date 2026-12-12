#include "triangles.hpp"

#include <algorithm>
#include <cmath>

namespace core {

namespace {

constexpr float kSize = 100, kVelocity = 50, kRatio = 0.866f, kScale = 1.2f, kBox = 128;

struct Rng {
    uint32_t s;
    float next() { // xorshift32, in [0, 1)
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return static_cast<float>(s >> 8) / 16777216.0f;
    }
};

} // namespace

int circleTriangles(uint32_t seed, double elapsedMs, CircleTriangle out[kCircleTriangles]) {
    Rng rng{seed * 2654435761u + 0x9E3779B9u};
    if (rng.s == 0) rng.s = 1;
    const float seconds = static_cast<float>(std::max(0.0, elapsedMs) / 1000.0);
    int count = 0;
    for (int i = 0; i < kCircleTriangles; ++i) {
        // Triangles.createTriangle: scale ~ normal(0.5, 0.16) * TriangleScale, at least 0.1.
        float u1 = 1 - rng.next(), u2 = 1 - rng.next();
        float normal = std::sqrt(-2.0f * std::log(u1)) * std::sin(2.0f * 3.14159265f * u2);
        float scale = std::max(kScale * (0.5f + 0.16f * normal), 0.1f);
        float x = rng.next();
        float maxOffset = kSize * scale * kRatio / kBox;
        float y = -maxOffset + rng.next() * (1 + maxOffset); // getRandomPosition(randomY: true)
        float shade = rng.next();
        // Rising at base_velocity, bigger ones faster; gone once past the top (CreateNewTriangles false).
        y -= std::max(0.5f, scale) * seconds * kVelocity / (kBox * kScale);
        if (y + maxOffset < 0) continue;
        float w = kSize * scale, h = w * kRatio;
        Vec2 apex{x * kBox, y * kBox};
        out[count++] = {{apex, {apex.x - w / 2, apex.y + h}, {apex.x + w / 2, apex.y + h}}, shade};
    }
    return count;
}

int clipToDisc(const Vec2* in, int n, Vec2 centre, float radius, Vec2* out) {
    constexpr int kSides = 32;
    Vec2 a[8 + kSides], b[8 + kSides];
    int m = std::min(n, 8);
    std::copy(in, in + m, a);
    const float apothem = radius; // the 32-gon just encloses the circle
    for (int k = 0; k < kSides && m > 0; ++k) {
        float ang = 2.0f * 3.14159265f * k / kSides;
        Vec2 nrm{std::cos(ang), std::sin(ang)};
        auto dist = [&](Vec2 p) { return (p.x - centre.x) * nrm.x + (p.y - centre.y) * nrm.y - apothem; };
        int o = 0;
        for (int i = 0; i < m; ++i) {
            Vec2 p = a[i], q = a[(i + 1) % m];
            float dp = dist(p), dq = dist(q);
            if (dp <= 0) b[o++] = p;
            if ((dp <= 0) != (dq <= 0)) b[o++] = lerp(p, q, dp / (dp - dq));
        }
        std::copy(b, b + o, a);
        m = o;
    }
    std::copy(a, a + m, out);
    return m;
}

} // namespace core
