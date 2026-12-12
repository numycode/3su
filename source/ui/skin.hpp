#pragma once

// Gameplay skins. Argon, Argon Pro and Triangles are drawn in code
// (skin_draw.cpp, after lazer) with a few bundled textures; Classic and user
// skins are legacy sprite skins. A user skin (sdmc:/3ds/3su/skins/<name>/,
// imported from an .osk) falls back to Classic for anything it lacks, as in
// lazer. Classic still takes overrides from sdmc:/3ds/3su/skin/. The bundled
// files are the CC BY-NC set in RomFS (resources/osu-resources).

#include <citro2d.h>

#include <string>
#include <vector>

#include "gfx.hpp"
#include "skin_config.hpp"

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

// Textures the lazer skins use (Textures/Gameplay/osu in osu-resources).
enum class LazerTex { ApproachCircle, Disc, RepeatEdge, Count };

class Skin {
public:
    // Switches skin (loads lazily on the next load()). `userPath` is the
    // folder holding a user skin's files.
    void select(const core::SkinChoice& choice, const std::string& userPath);
    // Loads every sprite once (cheap after the first call).
    void load();
    void unload();

    core::SkinKind kind() const { return choice_.kind; }
    bool legacy() const { return choice_.kind == core::SkinKind::Classic || choice_.kind == core::SkinKind::User; }
    const core::SkinIni& ini() const { return ini_; }
    // The skin's combo colours (used when the beatmap has none of its own).
    const std::vector<core::Color>& comboColours() const;

    bool has(Sprite s) const;
    // Centred at (x, y); `unit` is screen pixels per legacy (1x) skin pixel.
    // `tint` multiplies the colour; its alpha is the sprite's opacity.
    void draw(Sprite s, float x, float y, float unit, Rgba tint, float angle = 0.0f) const;
    // Combo number from the skin's digits, `unit` as above.
    bool drawNumber(int n, float x, float y, float unit, Rgba tint) const;
    // Animation frames present from SliderBall on (0 if none).
    int sliderBallFrames() const;

    bool has(LazerTex t) const;
    // Centred at (x, y), `size` px across (the texture's longer side).
    void draw(LazerTex t, float x, float y, float size, Rgba tint, float angle = 0.0f) const;

    struct Entry {
        bool ok = false;
        C3D_Tex tex;
        Tex3DS_SubTexture sub;
        float legacyW = 0, legacyH = 0; // size at 1x
    };

private:

    Entry entries_[static_cast<int>(Sprite::Count)];
    Entry lazer_[static_cast<int>(LazerTex::Count)];
    core::SkinChoice choice_;
    std::string userPath_;
    core::SkinIni ini_;
    bool loaded_ = false;
};

Skin& skin();

// Selects and loads the skin a settings value names (core::parseSkinChoice),
// sounds included. A user skin whose folder is missing falls back to Argon;
// the choice actually used is returned.
core::SkinChoice applySkinSetting(const std::string& value);

} // namespace ui
