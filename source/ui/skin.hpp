#pragma once

// Gameplay skin sprites. A user skin in sdmc:/3ds/3su/skin (name@2x.png or
// name.png) wins; otherwise the bundled CC BY-NC set in RomFS
// (resources/osu-resources/Skins/Legacy) is used. Without either, the play
// screen falls back to its own procedural drawing.

#include <citro2d.h>

#include "gfx.hpp"

namespace ui {

enum class Sprite {
    HitCircle,
    HitCircleOverlay,
    ApproachCircle,
    SliderBall, // frame 0; SliderBall + n for frames 0..9 (sliderb0..9)
    SliderBallLast = SliderBall + 9,
    SliderBallNd,   // dark base under the ball
    SliderBallSpec, // shine, drawn additively over the ball
    FollowCircle,
    SliderTick,
    ReverseArrow,
    Cursor,
    Digit0, // Digit0 + n for n in 0..9
    Count = Digit0 + 10,
};

class Skin {
public:
    // Loads every sprite once (cheap after the first call).
    void load();
    void unload();
    bool has(Sprite s) const;
    // Centred at (x, y); `unit` is screen pixels per legacy (1x) skin pixel.
    // `tint` multiplies the colour; its alpha is the sprite's opacity.
    void draw(Sprite s, float x, float y, float unit, Rgba tint, float angle = 0.0f) const;
    // Combo number from the default-N digits, `unit` as above.
    bool drawNumber(int n, float x, float y, float unit, Rgba tint) const;
    // Animation frames present from SliderBall on (0 if none).
    int sliderBallFrames() const;

private:
    struct Entry {
        bool ok = false;
        C3D_Tex tex;
        Tex3DS_SubTexture sub;
        float legacyW = 0, legacyH = 0; // size at 1x
    };
    Entry entries_[static_cast<int>(Sprite::Count)];
    bool loaded_ = false;
};

Skin& skin();

} // namespace ui
