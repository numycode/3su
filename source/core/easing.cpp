#include "easing.hpp"

#include <cmath>

namespace core {
namespace {

constexpr double kPi = 3.14159265358979323846;
const double kElasticConst = 2 * kPi / 0.3;
const double kElasticConst2 = 0.3 / 4;
constexpr double kBackConst = 1.70158;
constexpr double kBackConst2 = kBackConst * 1.525;
constexpr double kBounceConst = 1 / 2.75;
// Offsets so the curves start exactly at 0 and end exactly at 1.
const double kExpoOffset = std::pow(2.0, -10.0);
const double kElasticOffsetFull = std::pow(2.0, -11.0);
const double kElasticOffsetHalf = std::pow(2.0, -10.0) * std::sin((0.5 - kElasticConst2) * kElasticConst);
const double kElasticOffsetQuarter = std::pow(2.0, -10.0) * std::sin((0.25 - kElasticConst2) * kElasticConst);
const double kInOutElasticOffset = std::pow(2.0, -10.0) * std::sin((1 - kElasticConst2 * 1.5) * kElasticConst / 1.5);

double outBounce(double t) {
    if (t < kBounceConst) return 7.5625 * t * t;
    if (t < 2 * kBounceConst) {
        t -= 1.5 * kBounceConst;
        return 7.5625 * t * t + 0.75;
    }
    if (t < 2.5 * kBounceConst) {
        t -= 2.25 * kBounceConst;
        return 7.5625 * t * t + 0.9375;
    }
    t -= 2.625 * kBounceConst;
    return 7.5625 * t * t + 0.984375;
}

} // namespace

// Numbering of osu-framework's Easing enum, which the file format uses.
double applyEasing(int easing, double t) {
    if (t <= 0.0) return 0.0;
    if (t >= 1.0) return 1.0;
    double u;
    switch (easing) {
    default:
    case 0: return t; // None
    case 2:           // In
    case 3: return t * t; // InQuad
    case 1:               // Out
    case 4: return t * (2 - t); // OutQuad
    case 5:
        if (t < 0.5) return t * t * 2;
        u = t - 1;
        return u * u * -2 + 1;
    case 6: return t * t * t;
    case 7: u = t - 1; return u * u * u + 1;
    case 8:
        if (t < 0.5) return t * t * t * 4;
        u = t - 1;
        return u * u * u * 4 + 1;
    case 9: return t * t * t * t;
    case 10: u = t - 1; return 1 - u * u * u * u;
    case 11:
        if (t < 0.5) return t * t * t * t * 8;
        u = t - 1;
        return u * u * u * u * -8 + 1;
    case 12: return t * t * t * t * t;
    case 13: u = t - 1; return u * u * u * u * u + 1;
    case 14:
        if (t < 0.5) return t * t * t * t * t * 16;
        u = t - 1;
        return u * u * u * u * u * 16 + 1;
    case 15: return 1 - std::cos(t * kPi * 0.5);
    case 16: return std::sin(t * kPi * 0.5);
    case 17: return 0.5 - 0.5 * std::cos(kPi * t);
    case 18: return std::pow(2.0, 10 * (t - 1)) + kExpoOffset * (t - 1);
    case 19: return -std::pow(2.0, -10 * t) + 1 + kExpoOffset * t;
    case 20:
        if (t < 0.5) return 0.5 * (std::pow(2.0, 20 * t - 10) + kExpoOffset * (2 * t - 1));
        return 1 - 0.5 * (std::pow(2.0, -20 * t + 10) + kExpoOffset * (-2 * t + 1));
    case 21: return 1 - std::sqrt(1 - t * t);
    case 22: u = t - 1; return std::sqrt(1 - u * u);
    case 23:
        u = t * 2;
        if (u < 1) return 0.5 - 0.5 * std::sqrt(1 - u * u);
        u -= 2;
        return 0.5 * std::sqrt(1 - u * u) + 0.5;
    case 24:
        return -std::pow(2.0, -10 + 10 * t) * std::sin((1 - kElasticConst2 - t) * kElasticConst) +
               kElasticOffsetFull * (1 - t);
    case 25: return std::pow(2.0, -10 * t) * std::sin((t - kElasticConst2) * kElasticConst) + 1 - kElasticOffsetFull * t;
    case 26:
        return std::pow(2.0, -10 * t) * std::sin((0.5 * t - kElasticConst2) * kElasticConst) + 1 - kElasticOffsetHalf * t;
    case 27:
        return std::pow(2.0, -10 * t) * std::sin((0.25 * t - kElasticConst2) * kElasticConst) + 1 -
               kElasticOffsetQuarter * t;
    case 28:
        u = t * 2;
        if (u < 1)
            return -0.5 * (std::pow(2.0, -10 + 10 * u) * std::sin((1 - kElasticConst2 * 1.5 - u) * kElasticConst / 1.5) -
                           kInOutElasticOffset * (1 - u));
        u -= 1;
        return 0.5 * (std::pow(2.0, -10 * u) * std::sin((u - kElasticConst2 * 1.5) * kElasticConst / 1.5) -
                      kInOutElasticOffset * u) +
               1;
    case 29: return t * t * ((kBackConst + 1) * t - kBackConst);
    case 30: u = t - 1; return u * u * ((kBackConst + 1) * u + kBackConst) + 1;
    case 31:
        u = t * 2;
        if (u < 1) return 0.5 * (u * u * ((kBackConst2 + 1) * u - kBackConst2));
        u -= 2;
        return 0.5 * (u * u * ((kBackConst2 + 1) * u + kBackConst2) + 2);
    case 32: return 1 - outBounce(1 - t);
    case 33: return outBounce(t);
    case 34:
        if (t < 0.5) return 0.5 - 0.5 * outBounce(1 - t * 2);
        return outBounce((t - 0.5) * 2) * 0.5 + 0.5;
    case 35: u = t - 1; return u * std::pow(u, 10) + 1; // OutPow10
    }
}

} // namespace core
