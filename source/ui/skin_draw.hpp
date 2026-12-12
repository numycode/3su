#pragma once

// Gameplay pieces drawn the way the selected skin draws them: Argon and
// Argon Pro (ported from lazer's osu.Game.Rulesets.Osu/Skinning/Argon),
// Triangles (Skinning/Default) and the legacy sprite skins (Classic and user
// skins, Skinning/Legacy). Lazer code is MIT, see THIRD_PARTY_NOTICES.md.
//
// Positions are screen pixels; `r` is the hit circle radius on screen.

#include "gfx.hpp"
#include "vec2.hpp"

namespace ui::look {

// A hit circle (or slider head) waiting to be hit.
void hitCircle(core::Vec2 s, float r, Rgba combo, float alpha, int number, bool sliderHead);
// Kiai flash over a waiting circle (Argon: combo colour, Triangles: white),
// `flash` from Beatmap::kiaiFlash times the circle's alpha. Legacy skins: none.
void kiaiFlash(core::Vec2 s, float r, Rgba combo, float flash);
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
void followCircle(core::Vec2 ball, float r, Rgba combo);
void sliderTick(core::Vec2 p, float r, Rgba combo, float alpha);
// Repeat arrow at `at`, pointing along `dir` (unit vector). `time` drives the pulse.
void reverseArrow(core::Vec2 at, core::Vec2 dir, float r, Rgba combo, float alpha, double time);
// Gameplay cursor; `scale` is the playfield scale (screen px per osu!px).
void cursor(core::Vec2 c, float scale);

} // namespace ui::look
