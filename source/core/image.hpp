#pragma once

// Image helpers for beatmap backgrounds: scale a decoded RGB image to fill a
// screen-sized area (cropping the overflow, like a "cover" fit) and convert
// it to the 3DS GPU's tiled RGB565 texture layout.

#include <cstdint>
#include <vector>

namespace core {

struct RgbImage {
    int width = 0, height = 0;
    std::vector<uint8_t> rgb; // width * height * 3, rows from the top
};

// Fill dw x dh with the centre of the source, scaled to cover (box filter
// when shrinking, bilinear when enlarging).
RgbImage scaleCover(const uint8_t* rgb, int sw, int sh, int dw, int dh);

// Largest JPEG decode denominator in {1, 2, 4, 8} that still leaves at least
// dw x dh pixels, so the decoder does most of the shrinking for free.
int decodeScaleDenominator(int sw, int sh, int dw, int dh);

// Morton-ordered 8x8 tiles, the layout the PICA200 samples. `out` has
// texW * texH entries (power-of-two sizes); the image goes in the top-left,
// row 0 at the start, matching a citro2d subtexture with top = 1.
void tileRgb565(const RgbImage& img, int texW, int texH, uint16_t* out);
size_t tiledIndex(int x, int y, int texW);
// The same for an already-RGB565 raster (w x h, `stride` pixels per row), as
// a hardware video decoder writes it. Texels outside the image are left as is.
void tile565Raster(const uint16_t* src, int w, int h, int stride, int texW, int texH, uint16_t* out);

// Blur in place: three box blur passes each way (close to a Gaussian with
// sigma about `radius`). Edges clamp. radius <= 0 leaves the image as is.
void blurRgb(RgbImage& img, int radius);

// Skin sprites keep their alpha channel.
struct RgbaImage {
    int width = 0, height = 0;
    std::vector<uint8_t> rgba; // width * height * 4, straight alpha, rows from the top
};

// Shrink so neither side exceeds maxSide (aspect kept, box filter with
// alpha-weighted colour so transparent edges don't darken). Smaller images
// are returned unchanged.
RgbaImage shrinkRgba(const RgbaImage& img, int maxSide);

// Give fully transparent texels the colour of their opaque neighbours (a
// few passes), so linear filtering at sprite edges doesn't pull in black.
void bleedTransparent(RgbaImage& img, int passes = 2);

// Smallest power of two >= n, at least 8 (the GPU's minimum texture side).
int textureSide(int n);

// RGBA8 in tiled order; each texel's bytes are A, B, G, R in memory.
void tileRgba8(const RgbaImage& img, int texW, int texH, uint32_t* out);

// Half the memory: RGB565 when every pixel is opaque (returns true), else
// RGBA4444 (returns false), in tiled order. For GPU_RGB565 / GPU_RGBA4.
bool tileRgba16(const RgbaImage& img, int texW, int texH, uint16_t* out);

} // namespace core
