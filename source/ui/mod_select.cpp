#include "mod_select.hpp"

#include <cstdio>

#include "sfx.hpp"

namespace ui {
namespace {

using core::Mod;

struct Section {
    const char* title;
    Rgba color;
    Mod mods[6];
    int count;
};

const Section kSections[] = {
    {"Difficulty Reduction", Rgba::hex(0xb2ff66), {Mod::Easy, Mod::NoFail, Mod::HalfTime}, 3},
    {"Difficulty Increase", Rgba::hex(0xff6666),
     {Mod::HardRock, Mod::SuddenDeath, Mod::Perfect, Mod::DoubleTime, Mod::Nightcore, Mod::Hidden}, 6},
    {"Automation", Rgba::hex(0x66ccff), {Mod::Relax, Mod::Autoplay}, 2},
};

constexpr float kTileW = 46.0f, kTileH = 30.0f, kTileGap = 4.0f, kLeft = 10.0f;
constexpr float kFirstSectionY = 22.0f, kTitleH = 13.0f, kSectionStep = kTitleH + kTileH + 6.0f;
constexpr float kDoneX = 214.0f, kDoneY = 200.0f, kDoneW = 96.0f, kDoneH = 32.0f;

struct Tile {
    Mod mod;
    float x, y;
};

int tiles(Tile* out) {
    int n = 0;
    float y = kFirstSectionY;
    for (const auto& s : kSections) {
        for (int i = 0; i < s.count; ++i) out[n++] = {s.mods[i], kLeft + i * (kTileW + kTileGap), y + kTitleH};
        y += kSectionStep;
    }
    return n;
}

} // namespace

Rgba modColor(core::Mod m) {
    for (const auto& s : kSections)
        for (int i = 0; i < s.count; ++i)
            if (s.mods[i] == m) return s.color;
    return theme::textDim;
}

float drawModTags(const core::ModSet& mods, float x, float y, float scale) {
    for (int i = 0; i < static_cast<int>(Mod::Count); ++i) {
        Mod m = static_cast<Mod>(i);
        if (!mods.has(m)) continue;
        float w = 28.0f * scale, h = 16.0f * scale;
        roundRect(x, y, w, h, 4 * scale, modColor(m));
        textCentered(core::modAcronym(m), x + w / 2, y + h / 2, 0.4f * scale, theme::background);
        x += w + 4.0f * scale;
    }
    return x;
}

bool ModSelectOverlay::update(core::ModSet& mods, u32 down, u32 repeat, bool touchDown, float tx, float ty) {
    if (!open_) return false;
    Tile t[16];
    int n = tiles(t);
    if (down & (KEY_B | KEY_X | KEY_START)) {
        open_ = false;
        platform::Sfx::get().play("menu-back");
        return true;
    }
    int cursorBefore = cursor_;
    uint32_t bitsBefore = mods.bits();
    if (repeat & kMenuRight) cursor_ = (cursor_ + 1) % n;
    if (repeat & kMenuLeft) cursor_ = (cursor_ + n - 1) % n;
    if (repeat & kMenuDown) {
        // Jump to the next section's first tile.
        int c = cursor_;
        while (c < n - 1 && t[c + 1].y == t[cursor_].y) ++c;
        cursor_ = (c + 1) % n;
    }
    if (repeat & kMenuUp) {
        int c = cursor_;
        while (c > 0 && t[c - 1].y == t[cursor_].y) --c;
        c = (c + n - 1) % n;
        while (c > 0 && t[c - 1].y == t[c].y) --c;
        cursor_ = c;
    }
    if (down & KEY_A) mods.toggle(t[cursor_].mod);
    if (down & KEY_Y) mods = core::ModSet{};
    if (touchDown) {
        for (int i = 0; i < n; ++i) {
            if (tx >= t[i].x && tx <= t[i].x + kTileW && ty >= t[i].y && ty <= t[i].y + kTileH) {
                cursor_ = i;
                mods.toggle(t[i].mod);
            }
        }
        if (tx >= kDoneX && tx <= kDoneX + kDoneW && ty >= kDoneY && ty <= kDoneY + kDoneH) open_ = false;
        if (tx >= kLeft && tx <= kLeft + 96 && ty >= kDoneY && ty <= kDoneY + kDoneH) mods = core::ModSet{};
    }
    if (!open_) platform::Sfx::get().play("menu-back");
    else if (mods.bits() != bitsBefore) platform::Sfx::get().play("menu-select");
    else if (cursor_ != cursorBefore) platform::Sfx::get().play("menu-hover");
    return true;
}

void ModSelectOverlay::draw(const core::ModSet& mods) const {
    if (!open_) return;
    // Slides up and fades in, like lazer's mod overlay.
    float e = easeOutQuint(static_cast<float>((svcGetSystemTick() - openTick_) / CPU_TICKS_PER_MSEC / 350.0));
    float dy = 28.0f * (1.0f - e);
    rect(0, 0, kBottomWidth, kScreenHeight, Rgba(0.06f, 0.06f, 0.08f, 0.96f * e));
    text("Mod Select", 10, 3 + dy, 0.55f, theme::text.fade(e));

    Tile t[16];
    int n = tiles(t);
    float y = kFirstSectionY;
    for (const auto& s : kSections) {
        text(s.title, kLeft, y + dy, 0.4f, s.color.fade(e));
        y += kSectionStep;
    }
    for (int i = 0; i < n; ++i) {
        bool on = mods.has(t[i].mod);
        Rgba c = modColor(t[i].mod);
        float ty = t[i].y + dy;
        skewRect(t[i].x, ty, kTileW, kTileH, 4.0f, (on ? c : theme::surface).fade(e));
        if (i == cursor_) {
            rect(t[i].x + 6, ty + kTileH - 3, kTileW - 12, 2, (on ? theme::background : c).fade(e));
        }
        textCentered(core::modAcronym(t[i].mod), t[i].x + 2 + kTileW / 2, ty + kTileH / 2, 0.5f,
                     (on ? theme::background : theme::textDim).fade(e));
    }

    // Selected mod name and the combined multiplier.
    text(core::modName(t[cursor_].mod), 10, 172 + dy, 0.45f, modColor(t[cursor_].mod).fade(e));
    char buf[48];
    double m = mods.scoreMultiplier();
    std::snprintf(buf, sizeof(buf), "Score multiplier %.2fx", m);
    text(buf, 310, 172 + dy, 0.45f, (m > 1.0 ? theme::ok : (m < 1.0 ? theme::miss : theme::text)).fade(e), Align::Right);

    skewRect(kLeft, kDoneY + dy, 96, kDoneH, 4.0f, theme::surface.fade(e));
    textCentered("Reset (Y)", kLeft + 50, kDoneY + dy + kDoneH / 2, 0.45f, theme::textDim.fade(e));
    skewRect(kDoneX, kDoneY + dy, kDoneW, kDoneH, 4.0f, theme::accent.fade(e));
    textCentered("Done (B)", kDoneX + 2 + kDoneW / 2, kDoneY + dy + kDoneH / 2, 0.5f, theme::background.fade(e));
}

} // namespace ui
