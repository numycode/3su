#pragma once

// Gameplay pieces drawn the way the selected skin draws them: Argon and
// Argon Pro (ported from lazer's osu.Game.Rulesets.Osu/Skinning/Argon),
// Triangles (Skinning/Default) and the legacy sprite skins (Classic and user
// skins, Skinning/Legacy). Lazer code is MIT, see THIRD_PARTY_NOTICES.md.
//
// Positions are screen pixels; `r` is the hit circle radius on screen.

#include "gfx.hpp"
#include "score.hpp"
#include "vec2.hpp"

namespace ui::look {

// A hit circle (or slider head) waiting to be hit.
void hitCircle(core::Vec2 s, float r, Rgba combo, float alpha, int number, bool sliderHead);
// Kiai flash over a waiting circle (Argon: combo colour, Triangles: white),
// `flash` from Beatmap::kiaiFlash times the circle's alpha. Legacy skins: none.
void kiaiFlash(core::Vec2 s, float r, Rgba combo, float flash);
// Triangles skin: the rising triangles in a waiting circle, `elapsedMs`
// after it appeared, `seed` per object (its index).
void circleTriangles(core::Vec2 s, float r, Rgba combo, float alpha, uint32_t seed, double elapsedMs);
// The circle's hit animation, `ms` after the hit. False once finished.
bool hitCircleHit(core::Vec2 s, float r, Rgba combo, double ms);
// A missed circle fading out, `ms` after the miss. False once finished.
bool hitCircleMiss(core::Vec2 s, float r, Rgba combo, double ms, int number);
// Approach circle at `scale` times the circle size.
void approach(core::Vec2 s, float r, float scale, Rgba combo, float alpha);

// Slider body, drawn as stamped discs from the outside in: each pass is a
// radius and an opaque colour (alpha is faked by mixing with `under`).
struct BodyStyle {
    int passes = 0;
    float radius[3] = {};
    Rgba colour[3];
};
BodyStyle sliderBody(float r, Rgba combo, float alpha, Rgba under);

// The ball, `angle` the direction of travel, `elapsed` ms since the slider
// started, `velocity` in osu!px per ms (legacy frame rate).
void sliderBall(core::Vec2 ball, float r, Rgba combo, float angle, double elapsed, double velocity);
// The follow circle's scale and alpha over time (lazer's FollowCircle:
// Argon/Default animations, or LegacyFollowCircle for sprite skins).
class FollowAnim {
public:
    void press(double t);   // tracking starts
    void release(double t); // tracking stops before the end
    void tick(double t);    // a tick or repeat was hit
    void end(double t);     // the slider ended with a hit tail
    void miss(double t);    // a tick, repeat or the tail was missed
    float scale(double t) const;
    float alpha(double t) const;

private:
    struct Tween {
        double t0 = 0, dur = 0;
        float from = 0, to = 0;
        int easing = 0;
        float at(double t) const;
    };
    void scaleTo(double t, float to, double dur, int easing);
    void fadeTo(double t, float to, double dur, int easing);
    Tween scale_[2] = {{0, 0, 1, 1, 0}, {}}; // [1] runs after [0] (Then)
    Tween alpha_ = {0, 0, 0, 0, 0};
};
void followCircle(core::Vec2 ball, float r, Rgba combo, const FollowAnim& anim, double t);
void sliderTick(core::Vec2 p, float r, Rgba combo, float alpha);
// Repeat arrow at `at`, pointing along `dir` (unit vector). `time` drives the pulse.
void reverseArrow(core::Vec2 at, core::Vec2 dir, float r, Rgba combo, float alpha, double time);
// A spinner, centred at `c`, `size` screen px for lazer's 384 unit square.
struct SpinnerLook {
    core::Vec2 c;
    float size = 0;
    double t = 0, appear = 0, start = 0, end = 0, preempt = 0, judgedAt = 0;
    float alpha = 1, progress = 0, rotation = 0; // rotation: radians the player spun
    bool tracking = false, finished = false, hit = false;
};
// Draws the skin's own spinner; false if it has none (the caller draws the plain one).
bool spinner(const SpinnerLook& sp);
// Gameplay cursor; `scale` is the playfield scale (screen px per osu!px).
void cursor(core::Vec2 c, float scale);

// A judgement popup `age` ms after the hit, at playfield scale `unit` (screen
// px per osu! pixel). False if the skin has no own look (the caller draws text).
bool judgement(core::Vec2 p, core::Judgement j, double age, float unit, uint32_t seed, Rgba colour);

} // namespace ui::look
