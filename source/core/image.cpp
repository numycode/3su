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

} // namespace core
