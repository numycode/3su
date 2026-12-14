#include "image.hpp"

#include <algorithm>
#include <cmath>

namespace core {

RgbImage scaleCover(const uint8_t* rgb, int sw, int sh, int dw, int dh) {
    RgbImage out;
    if (!rgb || sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) return out;
    out.width = dw;
    out.height = dh;
    out.rgb.assign(static_cast<size_t>(dw) * static_cast<size_t>(dh) * 3, 0);

    // Source pixels per destination pixel, the same on both axes (cover).
    double scale = std::min(static_cast<double>(sw) / dw, static_cast<double>(sh) / dh);
    double x0 = (sw - dw * scale) * 0.5, y0 = (sh - dh * scale) * 0.5;

    if (scale >= 1.0) {
        // Box filter: average the source rectangle under each output pixel.
        for (int y = 0; y < dh; ++y) {
            int sy0 = std::clamp(static_cast<int>(y0 + y * scale), 0, sh - 1);
            int sy1 = std::clamp(static_cast<int>(y0 + (y + 1) * scale), sy0 + 1, sh);
            for (int x = 0; x < dw; ++x) {
                int sx0 = std::clamp(static_cast<int>(x0 + x * scale), 0, sw - 1);
                int sx1 = std::clamp(static_cast<int>(x0 + (x + 1) * scale), sx0 + 1, sw);
                unsigned sum[3] = {0, 0, 0};
                for (int sy = sy0; sy < sy1; ++sy) {
                    const uint8_t* p = rgb + (static_cast<size_t>(sy) * static_cast<size_t>(sw) + static_cast<size_t>(sx0)) * 3;
                    for (int sx = sx0; sx < sx1; ++sx, p += 3) {
                        sum[0] += p[0];
                        sum[1] += p[1];
                        sum[2] += p[2];
                    }
                }
                unsigned n = static_cast<unsigned>((sy1 - sy0) * (sx1 - sx0));
                uint8_t* d = &out.rgb[(static_cast<size_t>(y) * static_cast<size_t>(dw) + static_cast<size_t>(x)) * 3];
                for (int c = 0; c < 3; ++c) d[c] = static_cast<uint8_t>((sum[c] + n / 2) / n);
            }
        }
        return out;
    }
    // Bilinear for small sources.
    for (int y = 0; y < dh; ++y) {
        double fy = std::clamp(y0 + (y + 0.5) * scale - 0.5, 0.0, static_cast<double>(sh - 1));
        int iy = static_cast<int>(fy);
        int iy1 = std::min(iy + 1, sh - 1);
        double ty = fy - iy;
        for (int x = 0; x < dw; ++x) {
            double fx = std::clamp(x0 + (x + 0.5) * scale - 0.5, 0.0, static_cast<double>(sw - 1));
            int ix = static_cast<int>(fx);
            int ix1 = std::min(ix + 1, sw - 1);
            double tx = fx - ix;
            auto px = [&](int xx, int yy, int c) {
                return static_cast<double>(rgb[(static_cast<size_t>(yy) * static_cast<size_t>(sw) + static_cast<size_t>(xx)) * 3 + static_cast<size_t>(c)]);
            };
            uint8_t* d = &out.rgb[(static_cast<size_t>(y) * static_cast<size_t>(dw) + static_cast<size_t>(x)) * 3];
            for (int c = 0; c < 3; ++c) {
                double top = px(ix, iy, c) * (1 - tx) + px(ix1, iy, c) * tx;
                double bottom = px(ix, iy1, c) * (1 - tx) + px(ix1, iy1, c) * tx;
                d[c] = static_cast<uint8_t>(std::lround(top * (1 - ty) + bottom * ty));
            }
        }
    }
    return out;
}

int decodeScaleDenominator(int sw, int sh, int dw, int dh) {
    int denom = 1;
    while (denom < 8 && sw / (denom * 2) >= dw && sh / (denom * 2) >= dh) denom *= 2;
    return denom;
}

size_t tiledIndex(int x, int y, int texW) {
    // Pixel order inside an 8x8 tile is Morton (Z) order of (x, y).
    unsigned ux = static_cast<unsigned>(x), uy = static_cast<unsigned>(y);
    unsigned inTile = (ux & 1) | ((uy & 1) << 1) | ((ux & 2) << 1) | ((uy & 2) << 2) | ((ux & 4) << 2) | ((uy & 4) << 3);
    size_t tile = static_cast<size_t>(uy >> 3) * static_cast<size_t>(texW >> 3) + (ux >> 3);
    return (tile << 6) + inTile;
}

void tileRgb565(const RgbImage& img, int texW, int texH, uint16_t* out) {
    std::fill(out, out + static_cast<size_t>(texW) * static_cast<size_t>(texH), uint16_t{0});
    int w = std::min(img.width, texW), h = std::min(img.height, texH);
    for (int y = 0; y < h; ++y) {
        const uint8_t* p = &img.rgb[static_cast<size_t>(y) * static_cast<size_t>(img.width) * 3];
        for (int x = 0; x < w; ++x, p += 3) {
            uint16_t v = static_cast<uint16_t>(((p[0] >> 3) << 11) | ((p[1] >> 2) << 5) | (p[2] >> 3));
            out[tiledIndex(x, y, texW)] = v;
        }
    }
}

RgbaImage shrinkRgba(const RgbaImage& img, int maxSide) {
    if (img.width <= maxSide && img.height <= maxSide) return img;
    int big = std::max(img.width, img.height);
    RgbaImage out;
    out.width = std::max(1, (img.width * maxSide + big / 2) / big);
    out.height = std::max(1, (img.height * maxSide + big / 2) / big);
    out.rgba.assign(static_cast<size_t>(out.width) * static_cast<size_t>(out.height) * 4, 0);
    for (int dy = 0; dy < out.height; ++dy) {
        int y0 = dy * img.height / out.height;
        int y1 = std::max(y0 + 1, (dy + 1) * img.height / out.height);
        for (int dx = 0; dx < out.width; ++dx) {
            int x0 = dx * img.width / out.width;
            int x1 = std::max(x0 + 1, (dx + 1) * img.width / out.width);
            uint64_t r = 0, g = 0, b = 0, a = 0, n = 0;
            for (int y = y0; y < y1; ++y) {
                const uint8_t* p = &img.rgba[(static_cast<size_t>(y) * static_cast<size_t>(img.width) + static_cast<size_t>(x0)) * 4];
                for (int x = x0; x < x1; ++x, p += 4) {
                    r += uint64_t{p[0]} * p[3];
                    g += uint64_t{p[1]} * p[3];
                    b += uint64_t{p[2]} * p[3];
                    a += p[3];
                    ++n;
                }
            }
            uint8_t* q = &out.rgba[(static_cast<size_t>(dy) * static_cast<size_t>(out.width) + static_cast<size_t>(dx)) * 4];
            if (a > 0) {
                q[0] = static_cast<uint8_t>((r + a / 2) / a);
                q[1] = static_cast<uint8_t>((g + a / 2) / a);
                q[2] = static_cast<uint8_t>((b + a / 2) / a);
            }
            q[3] = static_cast<uint8_t>((a + n / 2) / n);
        }
    }
    return out;
}

int textureSide(int n) {
    int s = 8;
    while (s < n) s <<= 1;
    return s;
}

void tileRgba8(const RgbaImage& img, int texW, int texH, uint32_t* out) {
    std::fill(out, out + static_cast<size_t>(texW) * static_cast<size_t>(texH), uint32_t{0});
    int w = std::min(img.width, texW), h = std::min(img.height, texH);
    for (int y = 0; y < h; ++y) {
        const uint8_t* p = &img.rgba[static_cast<size_t>(y) * static_cast<size_t>(img.width) * 4];
        for (int x = 0; x < w; ++x, p += 4) {
            // Little-endian word R<<24 | G<<16 | B<<8 | A puts A, B, G, R in memory.
            out[tiledIndex(x, y, texW)] = (uint32_t{p[0]} << 24) | (uint32_t{p[1]} << 16) | (uint32_t{p[2]} << 8) | p[3];
        }
    }
}

bool tileRgba16(const RgbaImage& img, int texW, int texH, uint16_t* out) {
    std::fill(out, out + static_cast<size_t>(texW) * static_cast<size_t>(texH), uint16_t{0});
    bool opaque = true;
    for (size_t i = 3; i < img.rgba.size() && opaque; i += 4) opaque = img.rgba[i] == 255;
    int w = std::min(img.width, texW), h = std::min(img.height, texH);
    for (int y = 0; y < h; ++y) {
        const uint8_t* p = &img.rgba[static_cast<size_t>(y) * static_cast<size_t>(img.width) * 4];
        for (int x = 0; x < w; ++x, p += 4)
            out[tiledIndex(x, y, texW)] =
                opaque ? static_cast<uint16_t>(((p[0] >> 3) << 11) | ((p[1] >> 2) << 5) | (p[2] >> 3))
                       : static_cast<uint16_t>(((p[0] >> 4) << 12) | ((p[1] >> 4) << 8) | ((p[2] >> 4) << 4) | (p[3] >> 4));
    }
    return opaque;
}

void bleedTransparent(RgbaImage& img, int passes) {
    const int w = img.width, h = img.height;
    std::vector<uint8_t> filled(static_cast<size_t>(w) * static_cast<size_t>(h));
    for (size_t i = 0; i < filled.size(); ++i) filled[i] = img.rgba[i * 4 + 3] > 0;
    for (int pass = 0; pass < passes; ++pass) {
        std::vector<uint8_t> next = filled;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                size_t i = static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x);
                if (filled[i]) continue;
                int r = 0, g = 0, b = 0, n = 0;
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx) {
                        int nx = x + dx, ny = y + dy;
                        if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
                        size_t j = static_cast<size_t>(ny) * static_cast<size_t>(w) + static_cast<size_t>(nx);
                        if (!filled[j]) continue;
                        r += img.rgba[j * 4];
                        g += img.rgba[j * 4 + 1];
                        b += img.rgba[j * 4 + 2];
                        ++n;
                    }
                if (n == 0) continue;
                img.rgba[i * 4] = static_cast<uint8_t>(r / n);
                img.rgba[i * 4 + 1] = static_cast<uint8_t>(g / n);
                img.rgba[i * 4 + 2] = static_cast<uint8_t>(b / n);
                next[i] = 1;
            }
        filled.swap(next);
    }
}

namespace {

// One box pass along a line of `n` pixels `stride` bytes apart.
void boxLine(uint8_t* p, int n, size_t stride, int r, std::vector<uint8_t>& tmp) {
    tmp.resize(static_cast<size_t>(n) * 3);
    const int win = 2 * r + 1;
    for (int c = 0; c < 3; ++c) {
        auto at = [&](int i) { return static_cast<int>(p[static_cast<size_t>(std::clamp(i, 0, n - 1)) * stride + static_cast<size_t>(c)]); };
        int sum = 0;
        for (int i = -r; i <= r; ++i) sum += at(i);
        for (int i = 0; i < n; ++i) {
            tmp[static_cast<size_t>(i) * 3 + static_cast<size_t>(c)] = static_cast<uint8_t>((sum + win / 2) / win);
            sum += at(i + r + 1) - at(i - r);
        }
    }
    for (int i = 0; i < n; ++i)
        for (int c = 0; c < 3; ++c)
            p[static_cast<size_t>(i) * stride + static_cast<size_t>(c)] = tmp[static_cast<size_t>(i) * 3 + static_cast<size_t>(c)];
}

} // namespace

void blurRgb(RgbImage& img, int radius) {
    if (radius <= 0 || img.width <= 0 || img.height <= 0) return;
    std::vector<uint8_t> tmp;
    const size_t row = static_cast<size_t>(img.width) * 3;
    for (int pass = 0; pass < 3; ++pass) {
        for (int y = 0; y < img.height; ++y) boxLine(&img.rgb[static_cast<size_t>(y) * row], img.width, 3, radius, tmp);
        for (int x = 0; x < img.width; ++x) boxLine(&img.rgb[static_cast<size_t>(x) * 3], img.height, row, radius, tmp);
    }
}

void tile565Raster(const uint16_t* src, int w, int h, int stride, int texW, int texH, uint16_t* out) {
    w = std::min(w, texW);
    h = std::min(h, texH);
    // Whole 8x8 tiles at a time: the Morton index only depends on the low bits.
    for (int y = 0; y < h; ++y) {
        const uint16_t* row = src + static_cast<size_t>(y) * static_cast<size_t>(stride);
        for (int x = 0; x < w; ++x) out[tiledIndex(x, y, texW)] = row[x];
    }
}

} // namespace core
