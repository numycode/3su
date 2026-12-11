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

} // namespace core
