#pragma once

// Drawing helpers on top of citro2d, plus the UI theme.

#include <citro2d.h>

#include <string>

namespace ui {

// Menu directions: D-pad, circle pad, and the C-stick on New models.
constexpr u32 kMenuUp = KEY_UP | KEY_CSTICK_UP;
constexpr u32 kMenuDown = KEY_DOWN | KEY_CSTICK_DOWN;
constexpr u32 kMenuLeft = KEY_LEFT | KEY_CSTICK_LEFT;
constexpr u32 kMenuRight = KEY_RIGHT | KEY_CSTICK_RIGHT;

constexpr float kTopWidth = 400.0f;
constexpr float kBottomWidth = 320.0f;
constexpr float kScreenHeight = 240.0f;

struct Rgba {
    float r, g, b, a;
    constexpr Rgba(float r_ = 1, float g_ = 1, float b_ = 1, float a_ = 1) : r(r_), g(g_), b(b_), a(a_) {}
    static constexpr Rgba hex(unsigned v, float a = 1.0f) {
        return Rgba(((v >> 16) & 0xFF) / 255.0f, ((v >> 8) & 0xFF) / 255.0f, (v & 0xFF) / 255.0f, a);
    }
    Rgba withAlpha(float na) const { return Rgba(r, g, b, na); }
    Rgba fade(float f) const { return Rgba(r, g, b, a * f); }
    u32 packed() const;
};

Rgba mix(Rgba a, Rgba b, float t); // t=0 -> a, t=1 -> b
Rgba scaleRgb(Rgba c, float s);

// Original dark theme with a lazer-like feel.
namespace theme {
inline constexpr Rgba background = Rgba::hex(0x14151b);
inline constexpr Rgba backgroundTop = Rgba::hex(0x1b1c25);
inline constexpr Rgba surface = Rgba::hex(0x22232e);
inline constexpr Rgba surfaceHigh = Rgba::hex(0x2e3040);
inline constexpr Rgba text = Rgba::hex(0xf2f2f7);
inline constexpr Rgba textDim = Rgba::hex(0x9b9db0);
inline constexpr Rgba accent = Rgba::hex(0xff6fa8);
inline constexpr Rgba accentAlt = Rgba::hex(0x6fc3ff);
inline constexpr Rgba great = Rgba::hex(0x66ccff);
inline constexpr Rgba ok = Rgba::hex(0xb3d944);
inline constexpr Rgba meh = Rgba::hex(0xffcc22);
inline constexpr Rgba miss = Rgba::hex(0xed3a4a);
} // namespace theme

// Timing of the previous frame (citro3d) and how many vertices it drew.
struct FrameStats {
    float cpuMs = 0.0f, gpuMs = 0.0f;
    int vertices = 0;
};
const FrameStats& lastFrameStats();
size_t vertexBudgetLeft(); // vertices left in this frame's citro2d buffer
void countVertices(size_t n); // for drawing done directly with citro2d

// Frame lifecycle.
void init();
void exit();
void beginFrame();
void endFrame();
void beginTop(Rgba clear);
void beginBottom(Rgba clear);
void selectTop();    // draw on the top screen again without clearing it
void selectBottom(); // same for the bottom screen

// Shapes.
void rect(float x, float y, float w, float h, Rgba c);
void rectGradientV(float x, float y, float w, float h, Rgba top, Rgba bottom);
void roundRect(float x, float y, float w, float h, float r, Rgba c);
void circle(float x, float y, float radius, Rgba c);
void ring(float x, float y, float radius, float thickness, Rgba c, int segments = 32);
void arc(float x, float y, float radius, float thickness, float startAngle, float sweep, Rgba c, int segments = 32);
void line(float x0, float y0, float x1, float y1, float thickness, Rgba c);
// Vertical gradients (top colour to bottom colour), like lazer's GradientVertical.
void circleGradientV(float x, float y, float radius, Rgba top, Rgba bottom);
void ringGradientV(float x, float y, float radius, float thickness, Rgba top, Rgba bottom, int segments = 32);
// A soft additive glow: concentric discs fading out from `inner` to `outer` radius.
void glow(float x, float y, float inner, float outer, Rgba c);
void triangle(float x0, float y0, float x1, float y1, float x2, float y2, Rgba c);
// Parallelogram leaning right by `skew` px over its height, like lazer's wedges.
void skewRect(float x, float y, float w, float h, float skew, Rgba c);
// A texture image at (x, y), darkened towards black by `dim` (0..1).
void image(const C2D_Image& img, float x, float y, float alpha = 1.0f, float dim = 0.0f, float scale = 1.0f);
// Centred at (cx, cy), drawn w x h, rotated by `angle` (radians), colour
// multiplied by `c` (c.a is the opacity).
void sprite(const C2D_Image& img, float cx, float cy, float w, float h, float angle, Rgba c);
// Additive blending for what is drawn until setAdditive(false).
void setAdditive(bool on);

// Text (system font). `align`: 0 left, 1 centre, 2 right. y is the top edge.
enum class Align { Left, Center, Right };
void text(const std::string& s, float x, float y, float scale, Rgba c, Align align = Align::Left);
float textWidth(const std::string& s, float scale);
float textHeight(float scale); // height of a line of digits at `scale`
// Draws text centred on (cx, cy).
void textCentered(const std::string& s, float cx, float cy, float scale, Rgba c);
// Truncates with "..." to fit maxWidth.
std::string ellipsize(const std::string& s, float scale, float maxWidth);

// A stable accent colour for a key (song folder), from the theme palette.
Rgba accentFor(const std::string& key);

// Easing (t in 0..1), as in lazer's transforms.
float easeOutCubic(float t);
float easeOutQuint(float t);
float easeOutBack(float t); // overshoots a little, for pop-ins
float clamp01(float t);

// Formatting helpers.
std::string formatScore(long long score); // 1,234,567
std::string formatPercent(double v);      // 98.76%
std::string formatTime(double ms);        // 3:07

} // namespace ui
