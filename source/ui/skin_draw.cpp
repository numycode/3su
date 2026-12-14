#include "skin_draw.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "easing.hpp"
#include "skin.hpp"
#include "triangles.hpp"

namespace ui::look {
namespace {

using core::SkinKind;
using core::Vec2;

constexpr float kPi = 3.14159265358979f;
// osu.Framework Easing numbers.
constexpr int kEaseIn = 2, kOutQuad = 4, kInQuint = 12, kOutQuint = 13, kOutElasticHalf = 26;

float ease(int easing, double t) { return static_cast<float>(core::applyEasing(easing, std::clamp(t, 0.0, 1.0))); }
float clampf(double v) { return static_cast<float>(std::clamp(v, 0.0, 1.0)); }

// osu.Framework Color4Extensions.Darken: divides by 1 + amount.
Rgba darken(Rgba c, float amount) {
    float s = 1.0f / (1.0f + std::max(0.0f, amount));
    return Rgba(c.r * s, c.g * s, c.b * s, c.a);
}

// LegacySliderBody.lighten.
Rgba lighten(Rgba c, float amount) {
    amount *= 0.5f;
    return Rgba(std::min(1.0f, c.r * (1 + 0.5f * amount) + amount), std::min(1.0f, c.g * (1 + 0.5f * amount) + amount),
                std::min(1.0f, c.b * (1 + 0.5f * amount) + amount), c.a);
}

Rgba fromColor(const core::Color& c) { return Rgba(c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, 1.0f); }

bool isArgon(SkinKind k) { return k == SkinKind::Argon || k == SkinKind::ArgonPro; }

// Argon sizes, in object units where 128 is the circle's diameter
// (ArgonMainCirclePiece).
constexpr float kBorder = 128.0f * 2.0f / 58.0f;          // BORDER_THICKNESS
constexpr float kGradient = kBorder * 2.5f;                // GRADIENT_THICKNESS
constexpr float kOuterGradient = 128.0f - kBorder * 4.0f;  // OUTER_GRADIENT_SIZE
constexpr float kInnerGradient = kOuterGradient - kGradient * 2.0f;
constexpr float kInnerFill = kInnerGradient - kGradient * 2.0f;

void numberText(int number, Vec2 s, float size, Rgba c) {
    if (number <= 0 || c.a <= 0.0f) return;
    char buf[12];
    std::snprintf(buf, sizeof(buf), "%d", number);
    // The system font's digits are about 30 px tall at scale 1.
    textCentered(buf, s.x, s.y, size / 30.0f, c);
}

// --- Argon -----------------------------------------------------------------

void argonCircle(Vec2 s, float r, Rgba combo, float alpha, int number, bool sliderHead) {
    const float u = r / 64.0f; // screen px per object unit
    if (!sliderHead) circle(s.x, s.y, 63.5f * u, darken(combo, 4).fade(alpha));
    circleGradientV(s.x, s.y, kOuterGradient / 2 * u, combo.fade(alpha), darken(combo, 0.1f).fade(alpha));
    circleGradientV(s.x, s.y, kInnerGradient / 2 * u, darken(combo, 0.5f).fade(alpha),
                    darken(combo, 0.6f).fade(alpha));
    circle(s.x, s.y, kInnerFill / 2 * u, darken(combo, 4).fade(alpha));
    numberText(number, Vec2{s.x, s.y - 2.0f * u}, 40.0f * u, Rgba(1, 1, 1, alpha));
    ring(s.x, s.y, 64.0f * u, kBorder * u, Rgba(1, 1, 1, alpha), 40);
}

// ArgonMainCirclePiece's Hit state (hit lighting on, as lazer's default).
bool argonHit(Vec2 s, float r, Rgba combo, double ms) {
    constexpr double kFadeOut = 800, kFlashIn = 150, kResize = 400;
    constexpr float kShrink = 0.8f;
    if (ms >= kFadeOut) return false;
    const float u = r / 64.0f;
    const float all = 1.0f - ease(kOutQuad, ms / kFadeOut);
    const float fillsOut = 1.0f - ease(kOutQuint, ms / kFlashIn);

    // Flash: an additive glow in the combo colour, fading in.
    float flash = ease(kOutQuint, ms / kFlashIn) * all;
    if (flash > 0.01f) glow(s.x, s.y, 32.0f * u, (32.0f + 64.0f * 1.2f) * u, combo.withAlpha(flash));

    // Outer gradient: shrinks (with a slight delay), turns white, fades.
    double og = ms - kFlashIn / 12;
    float ogSize = kOuterGradient * (og > 0 ? 1.0f + (kShrink - 1.0f) * ease(kOutElasticHalf, og / kResize) : 1.0f);
    float toWhite = clampf(og / 80.0);
    float ogAlpha = og < 80 ? 1.0f : 1.0f - clampf((og - 80) / kFlashIn);
    if (ogAlpha * all > 0.0f)
        circleGradientV(s.x, s.y, ogSize / 2 * u, mix(combo, Rgba(1, 1, 1, 1), toWhite).fade(ogAlpha * all),
                        mix(darken(combo, 0.1f), Rgba(1, 1, 1, 1), toWhite).fade(ogAlpha * all));
    if (fillsOut > 0.0f) {
        circleGradientV(s.x, s.y, kInnerGradient / 2 * u, darken(combo, 0.5f).fade(fillsOut * all),
                        darken(combo, 0.6f).fade(fillsOut * all));
        circle(s.x, s.y, kInnerFill / 2 * u, darken(combo, 4).fade(fillsOut * all));
    }
    // Border: shrinks, and goes from white to the combo colour fading downwards.
    float borderSize = 128.0f + (128.0f * kShrink + kBorder - 128.0f) * ease(kOutElasticHalf, ms / kResize);
    float k = clampf(ms / kFadeOut);
    Rgba top = mix(Rgba(1, 1, 1, 1), combo.withAlpha(0.5f), k), bottom = mix(Rgba(1, 1, 1, 1), combo.withAlpha(0.0f), k);
    ringGradientV(s.x, s.y, borderSize / 2 * u, kBorder * u, top.fade(all), bottom.fade(all), 40);
    return true;
}

void argonBall(Vec2 b, float r, Rgba combo, float angle) {
    const float u = r / 64.0f;
    const float rad = kOuterGradient / 2 * u;
    circleGradientV(b.x, b.y, rad, combo, darken(combo, 0.5f));
    ring(b.x, b.y, rad, kGradient * u, Rgba(1, 1, 1, 1), 32);
    // The chevron (FontAwesome AngleRight) turns with the direction of travel.
    Vec2 d{std::cos(angle), std::sin(angle)}, n{-d.y, d.x};
    // AngleRight at 48 units scaled (0.6, 0.8): about 15 wide and 24 tall.
    Vec2 tip = b + d * (8.0f * u);
    Vec2 a = b - d * (7.0f * u) + n * (12.0f * u);
    Vec2 c = b - d * (7.0f * u) - n * (12.0f * u);
    line(a.x, a.y, tip.x, tip.y, std::max(1.5f, 5.0f * u), Rgba(1, 1, 1, 1));
    line(c.x, c.y, tip.x, tip.y, std::max(1.5f, 5.0f * u), Rgba(1, 1, 1, 1));
}

void argonFollow(Vec2 b, float r, Rgba combo, float scale, float a) {
    // 128 units scaled by the animation (FOLLOW_AREA 2.4 when tracking), additive; 4 unit border.
    const float u = r / 64.0f * scale;
    setAdditive(true);
    circleGradientV(b.x, b.y, 64.0f * u, combo.withAlpha(0.3f * a), darken(combo, 0.5f).withAlpha(0.3f * a));
    ringGradientV(b.x, b.y, 64.0f * u, 4.0f * u, combo.withAlpha(a), darken(combo, 0.5f).withAlpha(a), 48);
    setAdditive(false);
}

void argonReverse(Vec2 at, Vec2 dir, float r, Rgba combo, float alpha, double time) {
    const float u = r / 64.0f;
    float angle = std::atan2(dir.y, dir.x);
    // A 300 ms loop: the arrow grows to 1.3 in 35 ms and settles back over
    // 250 ms, while the edge piece moves 12 units back and returns.
    constexpr double kOut = 35, kIn = 250, kLoop = 300;
    double lt = std::fmod(std::max(0.0, time), kLoop);
    float k = lt < kOut ? ease(1, lt / kOut) : 1.0f - ease(1, (lt - kOut) / kIn); // Easing.Out
    float pulse = 1.0f + 0.3f * k;
    Vec2 n{-dir.y, dir.x};
    float w = 20.0f * u * pulse, h = 10.0f * u * pulse;
    // White pill (40x20).
    circle(at.x - dir.x * (w - h), at.y - dir.y * (w - h), h, Rgba(1, 1, 1, alpha));
    circle(at.x + dir.x * (w - h), at.y + dir.y * (w - h), h, Rgba(1, 1, 1, alpha));
    line(at.x - dir.x * (w - h), at.y - dir.y * (w - h), at.x + dir.x * (w - h), at.y + dir.y * (w - h), 2 * h,
         Rgba(1, 1, 1, alpha));
    // Double chevron (AngleDoubleRight, 16 units) in the darkened combo colour.
    Rgba ic = darken(combo, 4).withAlpha(alpha);
    float s = 3.5f * u * pulse, th = std::max(1.0f, 2.5f * u * pulse);
    for (float off : {-3.0f * u * pulse, 3.0f * u * pulse}) {
        Vec2 c = at + dir * off;
        Vec2 tip = c + dir * s;
        Vec2 a = c - dir * s + n * (s * 1.6f), b = c - dir * s - n * (s * 1.6f);
        line(a.x, a.y, tip.x, tip.y, th, ic);
        line(b.x, b.y, tip.x, tip.y, th, ic);
    }
    // The edge piece hugs the circle on the side the slider continues from.
    const Skin& sk = skin();
    Vec2 edge = at - dir * (12.0f * u * k);
    if (sk.has(LazerTex::RepeatEdge))
        sk.draw(LazerTex::RepeatEdge, edge.x, edge.y, kOuterGradient * u, Rgba(1, 1, 1, alpha), angle);
}

void argonCursor(Vec2 c, float scale) {
    // ArgonCursor: 6 unit ring with a pink gradient, a dark translucent fill,
    // a thin white inner ring and a small white centre.
    const float u = scale * 0.6f; // the cursor is about 36 units across at 0.6
    const float rad = 18.0f * u;
    const Rgba pink = Rgba::hex(0xFC618F), dark = Rgba::hex(0xBB1A41);
    circle(c.x, c.y, rad, darken(pink, 0.6f).withAlpha(0.4f));
    ringGradientV(c.x, c.y, rad, 6.0f * u, pink, dark, 24);
    ring(c.x, c.y, rad - 6.0f * u, std::max(1.0f, 2.0f * u), Rgba(1, 1, 1, 0.8f), 24);
    circle(c.x, c.y, std::max(1.2f, rad * 0.2f), Rgba(1, 1, 1, 1));
}

// --- Triangles (lazer's Default pieces) --------------------------------------

void trianglesCircle(Vec2 s, float r, Rgba combo, float alpha, int number) {
    const Skin& sk = skin();
    if (sk.has(LazerTex::Disc)) sk.draw(LazerTex::Disc, s.x, s.y, 2.0f * r, combo.fade(alpha));
    else circle(s.x, s.y, r, combo.fade(alpha));
    // RingPiece: 9 unit white border.
    ring(s.x, s.y, r, 9.0f * r / 64.0f, Rgba(1, 1, 1, alpha), 40);
    numberText(number, s, 32.0f * r / 64.0f, Rgba(1, 1, 1, alpha));
}

// MainCirclePiece Hit: a quick white flash, then the explode piece grows to
// 1.5x and fades over 800 ms.
bool trianglesHit(Vec2 s, float r, Rgba combo, double ms) {
    constexpr double kFlashIn = 40, kFlashOut = 100;
    if (ms >= kFlashIn + 800) return false;
    float scale = 1.0f + 0.5f * ease(kOutQuad, ms / 400.0);
    float all = ms < kFlashIn ? 1.0f : 1.0f - clampf((ms - kFlashIn) / 800.0);
    float rr = r * scale;
    if (ms < kFlashIn) trianglesCircle(s, rr, combo, 1.0f, 0);
    setAdditive(true);
    circle(s.x, s.y, rr, combo.withAlpha(0.2f * all)); // explode (triangles at 0.2)
    float flash = ms < kFlashIn ? 0.8f * clampf(ms / kFlashIn) : 0.8f * (1.0f - clampf((ms - kFlashIn) / kFlashOut));
    if (flash > 0.0f) circle(s.x, s.y, rr, Rgba(1, 1, 1, flash * all));
    setAdditive(false);
    return true;
}

void trianglesBall(Vec2 b, float r, Rgba combo) {
    circle(b.x, b.y, r, combo);
    ring(b.x, b.y, r, 10.0f * r / 64.0f, Rgba(1, 1, 1, 1), 32);
}

// ArgonSpinner / ArgonSpinnerDisc and its arcs and ticks.
void argonSpinner(const SpinnerLook& sp) {
    const float u = sp.size / 384.0f, a = sp.alpha;
    const Vec2 c = sp.c;
    // Disc and centre grow in (updateStateTransforms), then pop or shrink at the end.
    const double grow1 = sp.appear + sp.preempt / 2, grow2 = sp.appear + sp.preempt;
    auto staged = [&](float first, float second) {
        if (sp.t < grow1) return 0.0f;
        if (sp.t < grow2) return first * ease(kOutQuint, (sp.t - grow1) / (sp.preempt / 4));
        return first + (second - first) * ease(kOutQuint, (sp.t - grow2) / (sp.preempt / 2));
    };
    float disc = staged(0.2f, 1.0f), centre = staged(0.3f, 0.8f);
    if (sp.finished) {
        float k = clampf((sp.t - sp.judgedAt) / 320.0);
        disc *= sp.hit ? 1.0f + 0.2f * ease(1, k) : 1.0f - 0.2f * ease(2, k); // Easing.Out / Easing.In
    }
    if (disc <= 0.0f || a <= 0.0f) return;
    const float outer = sp.size / 2 * disc, inner = (sp.size / 2 - 8 * u) * disc;
    const bool complete = sp.progress >= 1.0f;
    const Rgba white(1, 1, 1, a);

    // Fill: only its pink edge glow shows, growing with progress (0.1 to 0.98).
    // shortcut: no damping of alpha or scale, and no flash per spin once complete
    float fillAlpha = (sp.tracking || complete ? 0.4f : 0.2f) * a;
    float fillR = inner * (0.1f + 0.88f * sp.progress);
    glow(c.x, c.y, fillR, fillR + 40 * u * disc, Rgba::hex(0xFC618F, fillAlpha));

    // Ticks: 25 rounded bars on 0.75 of the inner radius, turning with the spin
    // plus a slow ambient turn.
    double ambientEnd = sp.end - sp.start + sp.preempt;
    float ambient = static_cast<float>(25.0 * (sp.end - sp.start) / 2000.0 *
                                       std::clamp((sp.t - grow1) / std::max(1.0, ambientEnd), 0.0, 1.0)) *
                    kPi / 180.0f;
    if (sp.finished && sp.hit) ambient += kPi * clampf((sp.t - sp.judgedAt) / 320.0);
    for (int i = 0; i < 25; ++i) {
        float ang = i / 25.0f * 2 * kPi;
        // Position uses (sin, cos), so the bars run the other way round; then the spin turns them all.
        float px = std::sin(ang) * 0.75f * inner, py = std::cos(ang) * 0.75f * inner;
        float turn = sp.rotation + ambient;
        float x = px * std::cos(turn) - py * std::sin(turn), y = px * std::sin(turn) + py * std::cos(turn);
        float dir = (-i / 25.0f * 360.0f - 120.0f) * kPi / 180.0f + turn;
        float hx = std::cos(dir) * 12.5f * u * disc, hy = std::sin(dir) * 12.5f * u * disc;
        line(c.x + x - hx, c.y + y - hy, c.x + x + hx, c.y + y + hy, std::max(1.0f, 5.0f * u * disc), white.withAlpha(0.8f * a));
    }

    // Ring arcs, top and bottom (31%, 50% once complete), thin.
    float ringP = complete ? 0.5f : 0.31f, ringW = std::max(1.0f, inner * (complete ? 0.044f : 0.02f));
    arc(c.x, c.y, inner - ringW / 2, ringW, -kPi / 2 - ringP * kPi, 2 * kPi * ringP, white, 40);
    arc(c.x, c.y, inner - ringW / 2, ringW, kPi / 2 - ringP * kPi, 2 * kPi * ringP, white, 40);

    // Progress arcs on both sides: a 15% track, filled from the middle out.
    float barW = outer * 0.12f, barR = outer - barW / 2;
    for (float side : {0.0f, kPi}) {
        if (!complete) arc(c.x, c.y, barR, barW, side - 0.15f * kPi, 0.3f * kPi, white.withAlpha(0.25f * a), 24);
        float p = complete ? 0.0f : 0.15f * sp.progress;
        if (p > 0.0f) {
            arc(c.x, c.y, barR, barW, side - p * kPi, 2 * kPi * p, white, 24);
            setAdditive(true); // the fill's glow
            arc(c.x, c.y, barR, barW * 2.0f, side - p * kPi, 2 * kPi * p, Rgba(171 / 255.0f, 1, 1, 0.3f * a), 24);
            setAdditive(false);
        }
    }

    // Centre: two white rings, 80 units idle, 40 while spinning, scaled in.
    float cs = (sp.tracking && !sp.finished ? 40.0f : 80.0f) * u * centre;
    if (cs > 0.0f) {
        ring(c.x, c.y, cs * 0.4f, std::max(1.0f, 10.0f * u * centre), white, 32);
        ring(c.x, c.y, cs * 0.5f, std::max(1.0f, 3.0f * u * centre), white, 32);
    }
}

void trianglesFollow(Vec2 b, float r, float scale, float a) {
    // DefaultFollowCircle: orange 5 unit border, additive, fill at 0.2.
    const float u = r / 64.0f * scale;
    const Rgba orange(1.0f, 165 / 255.0f, 0.0f, 1.0f);
    setAdditive(true);
    circle(b.x, b.y, 64.0f * u, orange.withAlpha(0.2f * a));
    ring(b.x, b.y, 64.0f * u, 5.0f * u, orange.withAlpha(a), 48);
    setAdditive(false);
}

void trianglesReverse(Vec2 at, Vec2 dir, float r, float alpha, double time) {
    // DefaultReverseArrow: a ChevronRight icon at 0.35 of the circle, additive,
    // pulsing up to 1.3x.
    float pulse = 1.0f + 0.3f * (1.0f - ease(kOutQuint, std::fmod(time, 300.0) / 300.0));
    float s = 128.0f * 0.35f * 0.5f * r / 64.0f * pulse;
    Vec2 n{-dir.y, dir.x};
    Vec2 tip = at + dir * (s * 0.45f);
    Vec2 a = at - dir * (s * 0.35f) + n * (s * 0.8f), b = at - dir * (s * 0.35f) - n * (s * 0.8f);
    float th = std::max(1.5f, s * 0.35f);
    setAdditive(true);
    line(a.x, a.y, tip.x, tip.y, th, Rgba(1, 1, 1, alpha));
    line(b.x, b.y, tip.x, tip.y, th, Rgba(1, 1, 1, alpha));
    setAdditive(false);
}

void trianglesCursor(Vec2 c, float scale) {
    const float rad = 20.0f * scale * 0.6f;
    circle(c.x, c.y, rad, Rgba::hex(0xff66aa, 0.5f));
    ring(c.x, c.y, rad, std::max(1.5f, rad * 0.25f), Rgba(1, 1, 1, 1), 24);
}

// --- Legacy sprite skins -------------------------------------------------------

float skinUnit(float r) { return r / 64.0f; }

void legacyCircle(Vec2 s, float r, Rgba combo, float alpha, int number, bool sliderHead) {
    (void)sliderHead;
    const Skin& sk = skin();
    if (!(sk.has(Sprite::HitCircle) && sk.has(Sprite::HitCircleOverlay))) {
        trianglesCircle(s, r, combo, alpha, number);
        return;
    }
    float u = skinUnit(r);
    sk.draw(Sprite::HitCircle, s.x, s.y, u, combo.fade(alpha));
    auto drawNumber = [&] {
        if (number > 0 && !sk.drawNumber(number, s.x, s.y, u * 0.8f, Rgba(1, 1, 1, alpha)))
            numberText(number, s, 32.0f * u, Rgba(1, 1, 1, alpha));
    };
    if (!sk.ini().hitCircleOverlayAboveNumber) drawNumber();
    sk.draw(Sprite::HitCircleOverlay, s.x, s.y, u, Rgba(1, 1, 1, alpha));
    if (sk.ini().hitCircleOverlayAboveNumber) drawNumber();
}

// LegacyMainCirclePiece Hit: grows to 1.4x and fades over 240 ms.
bool legacyHit(Vec2 s, float r, Rgba combo, double ms) {
    constexpr double kDuration = 240;
    if (ms >= kDuration) return false;
    float k = ease(1, ms / kDuration); // Easing.Out
    legacyCircle(s, r * (1.0f + 0.4f * k), combo, 1.0f - k, 0, false);
    return true;
}

// LegacySliderBall: a dark base, the sliderb frames tinted (when the skin
// allows it, else the skin's ball colour), turned to the direction of
// travel and animated faster on faster sliders, and the shine on top.
void legacyBall(Vec2 b, float r, Rgba combo, float angle, double elapsed, double velocity) {
    const Skin& sk = skin();
    if (!sk.has(Sprite::SliderBall)) {
        trianglesBall(b, r, combo);
        return;
    }
    const float u = skinUnit(r);
    constexpr double kSixtyFrame = 1000.0 / 60.0;
    double delay = std::max(kSixtyFrame, velocity > 0.0 ? 0.15 / velocity * kSixtyFrame : kSixtyFrame);
    int frames = std::max(1, sk.sliderBallFrames());
    int frame = static_cast<int>(std::max(0.0, elapsed) / delay) % frames;
    const core::SkinIni& ini = sk.ini();
    Rgba tint = ini.allowSliderBallTint ? combo.withAlpha(1)
                : ini.sliderBall.set     ? fromColor(ini.sliderBall.c)
                                         : Rgba(1, 1, 1, 1);
    sk.draw(Sprite::SliderBallNd, b.x, b.y, u, Rgba(5 / 255.0f, 5 / 255.0f, 5 / 255.0f, 1));
    sk.draw(static_cast<Sprite>(static_cast<int>(Sprite::SliderBall) + frame), b.x, b.y, u, tint, angle);
    if (sk.has(Sprite::SliderBallSpec)) {
        setAdditive(true);
        sk.draw(Sprite::SliderBallSpec, b.x, b.y, u, Rgba(1, 1, 1, 1));
        setAdditive(false);
    }
}

} // namespace

void hitCircle(Vec2 s, float r, Rgba combo, float alpha, int number, bool sliderHead) {
    if (alpha <= 0.0f) return;
    SkinKind k = skin().kind();
    if (isArgon(k)) argonCircle(s, r, combo, alpha, number, sliderHead);
    else if (k == SkinKind::Triangles) trianglesCircle(s, r, combo, alpha, number);
    else legacyCircle(s, r, combo, alpha, number, sliderHead);
}

void kiaiFlash(Vec2 s, float r, Rgba combo, float flash) {
    if (flash <= 0.0f) return;
    SkinKind k = skin().kind();
    if (!isArgon(k) && k != SkinKind::Triangles) return; // shortcut: legacy skins' kiai flash is not ported
    setAdditive(true);
    circle(s.x, s.y, r, (isArgon(k) ? combo : Rgba()).withAlpha(flash));
    setAdditive(false);
}

void circleTriangles(Vec2 s, float r, Rgba combo, float alpha, uint32_t seed, double elapsedMs) {
    if (alpha <= 0.0f || skin().kind() != SkinKind::Triangles) return;
    core::CircleTriangle tris[core::kCircleTriangles];
    int n = core::circleTriangles(seed, elapsedMs, tris);
    const float u = r / 64.0f;
    Vec2 poly[3], clipped[3 + 32];
    setAdditive(true); // CirclePiece: TrianglesPiece additive at 0.5, tinted by the combo colour
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < 3; ++j) poly[j] = {s.x + (tris[i].v[j].x - 64.0f) * u, s.y + (tris[i].v[j].y - 64.0f) * u};
        int m = core::clipToDisc(poly, 3, s, r, clipped);
        Rgba c = scaleRgb(combo, tris[i].shade).withAlpha(0.5f * alpha);
        for (int j = 1; j + 1 < m; ++j)
            triangle(clipped[0].x, clipped[0].y, clipped[j].x, clipped[j].y, clipped[j + 1].x, clipped[j + 1].y, c);
    }
    setAdditive(false);
}

bool hitCircleHit(Vec2 s, float r, Rgba combo, double ms) {
    if (ms < 0.0) return true;
    SkinKind k = skin().kind();
    if (isArgon(k)) return argonHit(s, r, combo, ms);
    if (k == SkinKind::Triangles) return trianglesHit(s, r, combo, ms);
    return legacyHit(s, r, combo, ms);
}

bool hitCircleMiss(Vec2 s, float r, Rgba combo, double ms, int number) {
    // Lazer fades a missed circle out over 100-150 ms (with a small drop on
    // legacy skins); the same for every skin here.
    constexpr double kDuration = 150;
    if (ms >= kDuration) return false;
    float k = clampf(ms / kDuration);
    hitCircle(Vec2{s.x, s.y + 4.0f * k}, r, mix(combo, theme::miss, 0.4f), 1.0f - k, number, false);
    return true;
}

void approach(Vec2 s, float r, float scale, Rgba combo, float alpha) {
    if (alpha <= 0.0f) return;
    const Skin& sk = skin();
    if (sk.legacy() && sk.has(Sprite::ApproachCircle)) {
        sk.draw(Sprite::ApproachCircle, s.x, s.y, skinUnit(r) * scale, combo.withAlpha(alpha));
        return;
    }
    // DefaultApproachCircle (Argon uses it too): the texture's ring sits at
    // 118/128 of its size, so it is scaled up by 128/118.
    if (sk.has(LazerTex::ApproachCircle)) {
        sk.draw(LazerTex::ApproachCircle, s.x, s.y, 2.0f * r * scale * (128.0f / 118.0f), combo.withAlpha(alpha));
        return;
    }
    ring(s.x, s.y, r * scale, 2.0f, combo.withAlpha(alpha), 40);
}

BodyStyle sliderBody(float r, Rgba combo, float alpha, Rgba under) {
    BodyStyle st;
    auto over = [&](Rgba c, float a) { return mix(under, c.withAlpha(1), std::clamp(a * alpha, 0.0f, 1.0f)); };
    const core::SkinKind k = skin().kind();
    if (isArgon(k)) {
        // ArgonSliderBody: path radius OUTER_GRADIENT_SIZE / 2, a border of
        // GRADIENT_THICKNESS in the combo colour, the body darkened.
        float body = k == SkinKind::ArgonPro ? 0.92f : 0.98f;
        float outer = kOuterGradient / 2 * r / 64.0f;
        st.passes = 2;
        st.radius[0] = outer;
        st.colour[0] = over(combo, 1.0f);
        st.radius[1] = outer - kGradient * r / 64.0f;
        st.colour[1] = over(darken(combo, 4), body);
    } else if (k == SkinKind::Triangles) {
        // DefaultDrawableSliderPath: white border (0.128 of the radius), the
        // combo colour from 0.8 opacity at the edge to 0.3 in the middle.
        st.passes = 3;
        st.radius[0] = r;
        st.colour[0] = over(Rgba(1, 1, 1, 1), 1.0f);
        st.radius[1] = r * (1.0f - 0.128f);
        st.colour[1] = over(combo, 0.8f);
        st.radius[2] = r * 0.45f;
        st.colour[2] = over(combo, 0.45f);
    } else {
        // LegacyDrawableSliderPath: border (0.1875), then Darken(0.1) at the
        // edge to lighten(0.5) in the middle, at 0.7 opacity.
        const core::SkinIni& ini = skin().ini();
        Rgba border = ini.sliderBorder.set ? fromColor(ini.sliderBorder.c) : Rgba(1, 1, 1, 1);
        Rgba track = ini.sliderTrack.set ? fromColor(ini.sliderTrack.c) : combo;
        const float edge = r * (59.0f / 64.0f); // inside the shadow
        st.passes = 3;
        st.radius[0] = edge;
        st.colour[0] = over(border, 1.0f);
        st.radius[1] = r * (1.0f - 0.1875f);
        st.colour[1] = over(darken(track, 0.1f), 0.7f);
        st.radius[2] = r * 0.45f;
        st.colour[2] = over(lighten(track, 0.5f), 0.7f);
    }
    return st;
}

void sliderBall(Vec2 ball, float r, Rgba combo, float angle, double elapsed, double velocity) {
    SkinKind k = skin().kind();
    if (isArgon(k)) argonBall(ball, r, combo, angle);
    else if (k == SkinKind::Triangles) trianglesBall(ball, r, combo);
    else legacyBall(ball, r, combo, angle, elapsed, velocity);
}

namespace {
bool lazerFollow() {
    SkinKind k = skin().kind();
    return isArgon(k) || k == SkinKind::Triangles;
}
constexpr float kFollowArea = 2.4f; // DrawableSliderBall.FOLLOW_AREA
constexpr int kOut = 1, kIn = 2;
} // namespace

float FollowAnim::Tween::at(double t) const {
    if (t < t0) return from;
    if (dur <= 0 || t >= t0 + dur) return to;
    return from + (to - from) * ease(easing, (t - t0) / dur);
}

float FollowAnim::scale(double t) const {
    return scale_[1].dur > 0 && t >= scale_[1].t0 ? scale_[1].at(t) : scale_[0].at(t);
}

float FollowAnim::alpha(double t) const { return std::clamp(alpha_.at(t), 0.0f, 1.0f); }

// A new transform starts from the current value and drops queued ones (osu-framework).
void FollowAnim::scaleTo(double t, float to, double dur, int easing) {
    scale_[0] = {t, dur, scale(t), to, easing};
    scale_[1] = {};
}

void FollowAnim::fadeTo(double t, float to, double dur, int easing) { alpha_ = {t, dur, alpha(t), to, easing}; }

void FollowAnim::press(double t) {
    if (lazerFollow()) {
        if (alpha(t) < 1e-3f) scaleTo(t, 1, 0, 0);
        scaleTo(t, kFollowArea, 300, kOutQuint);
        fadeTo(t, 1, 300, kOutQuint);
    } else {
        // shortcut: lazer shortens these to the time left in the slider; full length here
        scaleTo(t, 1, 0, 0);
        scaleTo(t, 2, 180, kOut);
        fadeTo(t, 0, 0, 0);
        fadeTo(t, 1, 60, 0);
    }
}

void FollowAnim::release(double t) {
    if (!lazerFollow()) return;
    scaleTo(t, kFollowArea * 1.2f, 150, kOutQuint);
    fadeTo(t, 0, 150, kOutQuint);
}

void FollowAnim::tick(double t) {
    if (lazerFollow()) {
        if (scale(t) < kFollowArea * 0.98f) return;
        scaleTo(t, kFollowArea * 1.08f, 40, kOutQuint);
        scale_[1] = {t + 40, 200, kFollowArea * 1.08f, kFollowArea, kOutQuint};
    } else {
        if (scale(t) < 2.0f) return;
        scaleTo(t, 2.2f, 0, 0);
        scaleTo(t, 2.0f, 200, 0);
    }
}

void FollowAnim::end(double t) {
    if (lazerFollow()) {
        scaleTo(t, 1, 300, kOutQuint);
        fadeTo(t, 0, 150, kOutQuint);
    } else {
        scaleTo(t, 1.6f, 200, kOut);
        fadeTo(t, 0, 200, kIn);
    }
}

void FollowAnim::miss(double t) {
    if (lazerFollow()) return; // OnSliderBreak is empty on Argon and Default
    scaleTo(t, 4, 100, 0);
    fadeTo(t, 0, 100, 0);
}

void followCircle(Vec2 ball, float r, Rgba combo, const FollowAnim& anim, double t) {
    float a = anim.alpha(t), sc = anim.scale(t);
    if (a <= 0.0f) return;
    const Skin& sk = skin();
    SkinKind k = sk.kind();
    // Legacy scale 2 is the sprite at its own size (LegacyFollowCircle halves the content).
    if (isArgon(k)) argonFollow(ball, r, combo, sc, a);
    else if (k == SkinKind::Triangles) trianglesFollow(ball, r, sc, a);
    else if (sk.has(Sprite::FollowCircle)) sk.draw(Sprite::FollowCircle, ball.x, ball.y, skinUnit(r) * sc / 2, Rgba(1, 1, 1, a));
    else ring(ball.x, ball.y, r * sc, 2.5f, combo.withAlpha(0.8f * a), 40);
}

bool spinner(const SpinnerLook& sp) {
    if (!isArgon(skin().kind())) return false; // shortcut: Triangles and legacy spinners not ported yet
    argonSpinner(sp);
    return true;
}

void sliderTick(Vec2 p, float r, Rgba combo, float alpha) {
    const Skin& sk = skin();
    SkinKind k = sk.kind();
    const float u = r / 64.0f;
    if (isArgon(k)) {
        // ArgonSliderScorePoint: a 12 unit ring, 3 unit border, combo colour.
        ring(p.x, p.y, 6.0f * u, std::max(1.0f, 3.0f * u), combo.withAlpha(alpha), 16);
    } else if (k == SkinKind::Triangles) {
        // DefaultSliderScorePoint: a 16 unit white circle with a 2 unit border, mostly see-through.
        circle(p.x, p.y, 8.0f * u, Rgba(1, 1, 1, 0.3f * alpha));
        ring(p.x, p.y, 8.0f * u, std::max(1.0f, 2.0f * u), Rgba(1, 1, 1, alpha), 16);
    } else if (sk.has(Sprite::SliderTick)) {
        sk.draw(Sprite::SliderTick, p.x, p.y, skinUnit(r), Rgba(1, 1, 1, alpha));
    } else {
        circle(p.x, p.y, r * 0.14f, Rgba(1, 1, 1, alpha));
    }
}

void reverseArrow(Vec2 at, Vec2 dir, float r, Rgba combo, float alpha, double time) {
    if (alpha <= 0.0f) return;
    const Skin& sk = skin();
    SkinKind k = sk.kind();
    if (isArgon(k)) argonReverse(at, dir, r, combo, alpha, time);
    else if (k == SkinKind::Triangles) trianglesReverse(at, dir, r, alpha, time);
    else if (sk.has(Sprite::ReverseArrow))
        sk.draw(Sprite::ReverseArrow, at.x, at.y, skinUnit(r), Rgba(1, 1, 1, alpha), std::atan2(dir.y, dir.x));
    else trianglesReverse(at, dir, r, alpha, time);
}

void cursor(Vec2 c, float scale) {
    const Skin& sk = skin();
    SkinKind k = sk.kind();
    if (isArgon(k)) argonCursor(c, scale);
    else if (k == SkinKind::Triangles) trianglesCursor(c, scale);
    else if (sk.has(Sprite::Cursor)) sk.draw(Sprite::Cursor, c.x, c.y, scale * 0.6f, Rgba(1, 1, 1, 1));
    else trianglesCursor(c, scale);
}

// ArgonJudgementPiece: additive text that fades in and grows, a burst of
// rings for hits, and a drop for misses. Argon Pro hides Great.
bool judgement(Vec2 p, core::Judgement j, double age, float unit, uint32_t seed, Rgba colour) {
    const SkinKind k = skin().kind();
    if (!isArgon(k)) return false;
    if (age < 0 || age >= 1000 || (j == core::Judgement::Great && k == SkinKind::ArgonPro)) return true;
    const char* label = j == core::Judgement::Great ? "GREAT"
                        : j == core::Judgement::Ok  ? "OK"
                        : j == core::Judgement::Meh ? "MEH"
                                                    : "MISS";
    // Bold 20 px font: caps about 14 units tall; the system font's are about 30 px at scale 1.
    // 3su: never below 0.38 so it stays readable on the 3DS.
    const float textScale = std::max(0.38f, 14.0f * unit / 30.0f);
    if (j == core::Judgement::Miss) {
        if (age >= 800) return true;
        // shortcut: lazer also tilts the text by 40 degrees; the system font draws upright only.
        float sc = age < 100 ? 1.6f - 0.6f * ease(kEaseIn, age / 100) : 1.0f;
        float drop = 100.0f * unit * ease(kInQuint, age / 800);
        textCentered(label, p.x, p.y + drop, textScale * sc, colour.withAlpha(1.0f - static_cast<float>(age / 800)));
        return true;
    }
    const float piece = 1.0f - clampf(age / 800);
    setAdditive(true);
    // Ring explosion: small (9) and large (14) rings flying out from the centre.
    int small = 4, large = 0;
    float travel = 52.0f;
    if (j == core::Judgement::Meh) small = 3, travel *= 0.3f;
    else if (j == core::Judgement::Ok) travel *= 0.6f;
    else large = 4;
    const float ringAlpha = piece * (1.0f - ease(kOutQuint, age / 1000));
    const float move = ease(kOutQuint, age / 600);
    uint32_t rng = seed * 2654435761u + 1u;
    auto next = [&rng] {
        rng = rng * 1664525u + 1013904223u;
        return static_cast<float>(rng >> 8) / 16777216.0f;
    };
    for (int i = 0; i < small + large; ++i) {
        float dir = next() * 2.0f * kPi, dist = travel * (0.5f + 0.5f * next());
        float d = dist * (0.3f + 0.7f * move) * unit;
        float size = (i < small ? 9.0f : 14.0f) / 2 * unit;
        if (ringAlpha > 0.01f)
            ring(p.x + std::cos(dir) * d, p.y + std::sin(dir) * d, size, std::min(size, 4.0f * unit),
                 colour.withAlpha(ringAlpha), 12);
    }
    float textAlpha = piece * ease(kOutQuint, age / 300);
    float grow = 1.0f + 0.2f * ease(kOutQuint, age / 1800);
    textCentered(label, p.x, p.y, textScale * grow, colour.withAlpha(textAlpha));
    setAdditive(false);
    return true;
}

} // namespace ui::look
