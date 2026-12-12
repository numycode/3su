#include "gfx.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace ui {
namespace {

C3D_RenderTarget* g_top = nullptr;
C3D_RenderTarget* g_bottom = nullptr;
C2D_TextBuf g_textBuf = nullptr;
C2D_TextBuf g_measureBuf = nullptr;
constexpr float kPi = 3.14159265358979f;
constexpr float kDepth = 0.5f;
// citro2d reserves 6 vertices per object; past the limit it silently drops
// shapes, so draw code checks vertexBudgetLeft() for its biggest spenders.
constexpr size_t kMaxObjects = 16384;
size_t g_vertices = 0;
FrameStats g_stats;

} // namespace

u32 Rgba::packed() const {
    auto c = [](float v) { return static_cast<u8>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
    return C2D_Color32(c(r), c(g), c(b), c(a));
}

Rgba mix(Rgba a, Rgba b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return Rgba(a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t);
}

Rgba scaleRgb(Rgba c, float s) { return Rgba(c.r * s, c.g * s, c.b * s, c.a); }

void init() {
    gfxInitDefault();
    C3D_Init(C3D_DEFAULT_CMDBUF_SIZE * 2);
    C2D_Init(kMaxObjects);
    C2D_Prepare();
    C2D_SetTintMode(C2D_TintMult); // image tints multiply (see image() and sprite())
    g_top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    g_bottom = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
    g_textBuf = C2D_TextBufNew(8192);
    g_measureBuf = C2D_TextBufNew(512);
}

void exit() {
    C2D_TextBufDelete(g_measureBuf);
    C2D_TextBufDelete(g_textBuf);
    C2D_Fini();
    C3D_Fini();
    gfxExit();
}

void beginFrame() {
    g_stats.cpuMs = C3D_GetProcessingTime();
    g_stats.gpuMs = C3D_GetDrawingTime();
    g_stats.vertices = static_cast<int>(g_vertices);
    g_vertices = 0;
    C2D_TextBufClear(g_textBuf);
    C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
}

void endFrame() { C3D_FrameEnd(0); }

void beginTop(Rgba clear) {
    C2D_TargetClear(g_top, clear.packed());
    C2D_SceneBegin(g_top);
}

void selectTop() { C2D_SceneBegin(g_top); }
void selectBottom() { C2D_SceneBegin(g_bottom); }

Rgba accentFor(const std::string& key) {
    unsigned h = 2166136261u;
    for (char c : key) h = (h ^ static_cast<unsigned char>(c)) * 16777619u;
    static const Rgba palette[] = {theme::accent, theme::accentAlt, theme::ok, theme::meh, Rgba::hex(0xb58cff),
                                   Rgba::hex(0xff9466)};
    return palette[h % (sizeof(palette) / sizeof(palette[0]))];
}

float clamp01(float t) { return std::clamp(t, 0.0f, 1.0f); }
float easeOutCubic(float t) {
    t = 1.0f - clamp01(t);
    return 1.0f - t * t * t;
}
float easeOutQuint(float t) {
    t = 1.0f - clamp01(t);
    return 1.0f - t * t * t * t * t;
}
float easeOutBack(float t) {
    t = clamp01(t) - 1.0f;
    constexpr float s = 1.70158f;
    return t * t * ((s + 1.0f) * t + s) + 1.0f;
}

void beginBottom(Rgba clear) {
    C2D_TargetClear(g_bottom, clear.packed());
    C2D_SceneBegin(g_bottom);
}

void rect(float x, float y, float w, float h, Rgba c) {
    if (w <= 0 || h <= 0 || c.a <= 0.0f) return;
    C2D_DrawRectSolid(x, y, kDepth, w, h, c.packed());
    g_vertices += 6;
}

void rectGradientV(float x, float y, float w, float h, Rgba top, Rgba bottom) {
    u32 t = top.packed(), b = bottom.packed();
    C2D_DrawRectangle(x, y, kDepth, w, h, t, t, b, b);
    g_vertices += 6;
}

void triangle(float x0, float y0, float x1, float y1, float x2, float y2, Rgba c) {
    u32 p = c.packed();
    C2D_DrawTriangle(x0, y0, p, x1, y1, p, x2, y2, p, kDepth);
    g_vertices += 3;
}

static void quarterFan(float cx, float cy, float r, float startAngle, Rgba c) {
    const int seg = 5;
    u32 p = c.packed();
    float step = (kPi / 2.0f) / seg;
    for (int i = 0; i < seg; ++i) {
        float a0 = startAngle + step * i, a1 = a0 + step;
        C2D_DrawTriangle(cx, cy, p, cx + std::cos(a0) * r, cy + std::sin(a0) * r, p, cx + std::cos(a1) * r,
                         cy + std::sin(a1) * r, p, kDepth);
    }
    g_vertices += 3 * seg;
}

void roundRect(float x, float y, float w, float h, float r, Rgba c) {
    if (c.a <= 0.0f) return;
    r = std::min(r, std::min(w, h) / 2.0f);
    if (r <= 0.5f) {
        rect(x, y, w, h, c);
        return;
    }
    rect(x + r, y, w - 2 * r, h, c);
    rect(x, y + r, r, h - 2 * r, c);
    rect(x + w - r, y + r, r, h - 2 * r, c);
    quarterFan(x + r, y + r, r, kPi, c);
    quarterFan(x + w - r, y + r, r, 1.5f * kPi, c);
    quarterFan(x + w - r, y + h - r, r, 0.0f, c);
    quarterFan(x + r, y + h - r, r, 0.5f * kPi, c);
}

void circle(float x, float y, float radius, Rgba c) {
    if (radius <= 0.0f || c.a <= 0.0f) return;
    C2D_DrawCircleSolid(x, y, kDepth, radius, c.packed());
    g_vertices += 6;
}

void arc(float x, float y, float radius, float thickness, float startAngle, float sweep, Rgba c, int segments) {
    if (radius <= 0.0f || thickness <= 0.0f || c.a <= 0.0f) return;
    u32 p = c.packed();
    float inner = std::max(0.0f, radius - thickness);
    // Small rings do not need many segments.
    segments = std::min(segments, std::max(12, static_cast<int>(radius * 0.9f)));
    int seg = std::max(2, static_cast<int>(segments * std::fabs(sweep) / (2.0f * kPi)));
    g_vertices += 6 * static_cast<size_t>(seg);
    float step = sweep / seg;
    float ca = std::cos(startAngle), sa = std::sin(startAngle);
    for (int i = 0; i < seg; ++i) {
        float a1 = startAngle + step * (i + 1);
        float cb = std::cos(a1), sb = std::sin(a1);
        float ox0 = x + ca * radius, oy0 = y + sa * radius;
        float ix0 = x + ca * inner, iy0 = y + sa * inner;
        float ox1 = x + cb * radius, oy1 = y + sb * radius;
        float ix1 = x + cb * inner, iy1 = y + sb * inner;
        C2D_DrawTriangle(ox0, oy0, p, ix0, iy0, p, ox1, oy1, p, kDepth);
        C2D_DrawTriangle(ix0, iy0, p, ix1, iy1, p, ox1, oy1, p, kDepth);
        ca = cb;
        sa = sb;
    }
}

void skewRect(float x, float y, float w, float h, float skew, Rgba c) {
    if (c.a <= 0.0f || w <= 0.0f || h <= 0.0f) return;
    u32 p = c.packed();
    // Top edge shifted right by `skew`, bottom edge at x.
    C2D_DrawTriangle(x + skew, y, p, x + skew + w, y, p, x, y + h, p, kDepth);
    C2D_DrawTriangle(x + skew + w, y, p, x + w, y + h, p, x, y + h, p, kDepth);
    g_vertices += 6;
}

// Images use citro2d's multiply tint mode (set in init): dimming towards
// black is a multiply by grey.
void image(const C2D_Image& img, float x, float y, float alpha, float dim, float scale) {
    if (alpha <= 0.0f || dim >= 1.0f) return;
    float k = 1.0f - std::clamp(dim, 0.0f, 1.0f);
    C2D_ImageTint tint;
    C2D_PlainImageTint(&tint, C2D_Color32f(k, k, k, std::clamp(alpha, 0.0f, 1.0f)), 1.0f);
    C2D_DrawImageAt(img, x, y, kDepth, &tint, scale, scale);
    g_vertices += 6;
}

void setAdditive(bool on) {
    C2D_Flush(); // the blend mode applies to whole batches
    GPU_BLENDFACTOR dst = on ? GPU_ONE : GPU_ONE_MINUS_SRC_ALPHA;
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, dst, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
}

void sprite(const C2D_Image& img, float cx, float cy, float w, float h, float angle, Rgba c) {
    if (c.a <= 0.0f || w <= 0.0f || h <= 0.0f) return;
    C2D_ImageTint tint;
    C2D_PlainImageTint(&tint, C2D_Color32f(std::clamp(c.r, 0.0f, 1.0f), std::clamp(c.g, 0.0f, 1.0f),
                                           std::clamp(c.b, 0.0f, 1.0f), std::clamp(c.a, 0.0f, 1.0f)),
                       1.0f);
    C2D_DrawImageAtRotated(img, cx, cy, kDepth, angle, &tint, w / img.subtex->width, h / img.subtex->height);
    g_vertices += 6;
}

void countVertices(size_t n) { g_vertices += n; }

size_t vertexBudgetLeft() { return kMaxObjects * 6 > g_vertices ? kMaxObjects * 6 - g_vertices : 0; }
const FrameStats& lastFrameStats() { return g_stats; }

void ring(float x, float y, float radius, float thickness, Rgba c, int segments) {
    arc(x, y, radius, thickness, 0.0f, 2.0f * kPi, c, segments);
}

void circleGradientV(float x, float y, float radius, Rgba top, Rgba bottom) {
    if (radius <= 0.0f || (top.a <= 0.0f && bottom.a <= 0.0f)) return;
    u32 t = top.packed(), b = bottom.packed();
    C2D_DrawCircle(x, y, kDepth, radius, t, t, b, b);
    g_vertices += 6;
}

void ringGradientV(float x, float y, float radius, float thickness, Rgba top, Rgba bottom, int segments) {
    if (radius <= 0.0f || thickness <= 0.0f || (top.a <= 0.0f && bottom.a <= 0.0f)) return;
    float inner = std::max(0.0f, radius - thickness);
    segments = std::min(segments, std::max(12, static_cast<int>(radius * 0.9f)));
    g_vertices += 6 * static_cast<size_t>(segments);
    // Colour at a height in the ring's bounding box.
    auto at = [&](float py) {
        float k = std::clamp((py - (y - radius)) / (2.0f * radius), 0.0f, 1.0f);
        return mix(top, bottom, k).packed();
    };
    const float step = 2.0f * kPi / segments;
    float ca = 1.0f, sa = 0.0f;
    for (int i = 0; i < segments; ++i) {
        float a1 = step * (i + 1);
        float cb = std::cos(a1), sb = std::sin(a1);
        float ox0 = x + ca * radius, oy0 = y + sa * radius;
        float ix0 = x + ca * inner, iy0 = y + sa * inner;
        float ox1 = x + cb * radius, oy1 = y + sb * radius;
        float ix1 = x + cb * inner, iy1 = y + sb * inner;
        C2D_DrawTriangle(ox0, oy0, at(oy0), ix0, iy0, at(iy0), ox1, oy1, at(oy1), kDepth);
        C2D_DrawTriangle(ix0, iy0, at(iy0), ix1, iy1, at(iy1), ox1, oy1, at(oy1), kDepth);
        ca = cb;
        sa = sb;
    }
}

void glow(float x, float y, float inner, float outer, Rgba c) {
    if (outer <= inner || c.a <= 0.0f) return;
    // Additive discs: each adds a little, so the middle ends up brightest.
    constexpr int kSteps = 4;
    setAdditive(true);
    for (int i = 0; i < kSteps; ++i) {
        float rad = outer - (outer - inner) * static_cast<float>(i) / kSteps;
        circle(x, y, rad, c.fade(1.0f / kSteps));
    }
    setAdditive(false);
}

void line(float x0, float y0, float x1, float y1, float thickness, Rgba c) {
    u32 p = c.packed();
    C2D_DrawLine(x0, y0, p, x1, y1, p, thickness, kDepth);
    g_vertices += 6;
}

void text(const std::string& s, float x, float y, float scale, Rgba c, Align align) {
    if (s.empty() || c.a <= 0.0f) return;
    C2D_Text t;
    C2D_TextParse(&t, g_textBuf, s.c_str());
    C2D_TextOptimize(&t);
    u32 flags = C2D_WithColor;
    if (align == Align::Center) flags |= C2D_AlignCenter;
    else if (align == Align::Right) flags |= C2D_AlignRight;
    C2D_DrawText(&t, flags, x, y, kDepth, scale, scale, c.packed());
}

float textWidth(const std::string& s, float scale) {
    if (s.empty()) return 0.0f;
    C2D_TextBufClear(g_measureBuf);
    C2D_Text t;
    C2D_TextParse(&t, g_measureBuf, s.c_str());
    float w = 0.0f, h = 0.0f;
    C2D_TextGetDimensions(&t, scale, scale, &w, &h);
    return w;
}

float textHeight(float scale) {
    static float unit = 0.0f;
    if (unit <= 0.0f) {
        C2D_TextBufClear(g_measureBuf);
        C2D_Text t;
        C2D_TextParse(&t, g_measureBuf, "0");
        float w = 0.0f;
        C2D_TextGetDimensions(&t, 1.0f, 1.0f, &w, &unit);
        if (unit <= 0.0f) unit = 30.0f;
    }
    return unit * scale;
}

void textCentered(const std::string& s, float cx, float cy, float scale, Rgba c) {
    text(s, cx, cy - textHeight(scale) * 0.5f, scale, c, Align::Center);
}

std::string ellipsize(const std::string& s, float scale, float maxWidth) {
    if (textWidth(s, scale) <= maxWidth) return s;
    std::string cut = s;
    while (!cut.empty()) {
        // Drop one UTF-8 code point.
        size_t i = cut.size() - 1;
        while (i > 0 && (static_cast<unsigned char>(cut[i]) & 0xC0) == 0x80) --i;
        cut.erase(i);
        if (textWidth(cut + "...", scale) <= maxWidth) return cut + "...";
    }
    return "...";
}

std::string formatScore(long long score) {
    char raw[32];
    std::snprintf(raw, sizeof(raw), "%07lld", score);
    std::string digits(raw), out;
    int n = static_cast<int>(digits.size());
    for (int i = 0; i < n; ++i) {
        out += digits[i];
        int left = n - i - 1;
        if (left > 0 && left % 3 == 0) out += ',';
    }
    return out;
}

std::string formatPercent(double v) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%.2f%%", v * 100.0);
    return buf;
}

std::string formatTime(double ms) {
    if (ms < 0) ms = 0;
    int total = static_cast<int>(ms / 1000.0);
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%d:%02d", total / 60, total % 60);
    return buf;
}

} // namespace ui
