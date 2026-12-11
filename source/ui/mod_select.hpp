#pragma once

// Mod tags and the mod select overlay (bottom screen), laid out like lazer's
// mod select: sections for difficulty reduction, increase and automation,
// with the combined score multiplier.

#include "gfx.hpp"
#include "mods.hpp"

namespace ui {

Rgba modColor(core::Mod m);

// A row of small acronym tags starting at (x, y), left to right. Returns the end x.
float drawModTags(const core::ModSet& mods, float x, float y, float scale = 1.0f);

class ModSelectOverlay {
public:
    bool open() const { return open_; }
    void show() {
        open_ = true;
        cursor_ = 0;
        openTick_ = svcGetSystemTick();
    }
    void hide() { open_ = false; }

    // Returns true while open (it consumes the input). `mods` is edited in place.
    bool update(core::ModSet& mods, u32 down, u32 repeat, bool touchDown, float tx, float ty);
    void draw(const core::ModSet& mods) const;

private:
    bool open_ = false;
    int cursor_ = 0;
    u64 openTick_ = 0;
};

} // namespace ui
