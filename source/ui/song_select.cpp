#include <algorithm>
#include <cmath>
#include <cstdio>

#include "gfx.hpp"
#include "mod_select.hpp"
#include "screens.hpp"

namespace ui {
namespace {

constexpr double kTicksPerMs = static_cast<double>(SYSCLOCK_ARM11) / 1000.0;
constexpr float kCardHeight = 40.0f;
constexpr float kCardSpacing = 44.0f;

struct Box {
    float x, y, w, h;
    bool contains(float px, float py) const { return px >= x && px <= x + w && py >= y && py <= y + h; }
};

const Box kPlayButton{12, 196, 186, 36};
const Box kModsButton{206, 196, 102, 36};
const Box kOffsetMinus{196, 150, 28, 26};
const Box kSettingsButton{12, 150, 96, 26};
const Box kOffsetPlus{280, 150, 28, 26};

// A stable colour per song folder for the card accent strip.
Rgba folderColor(const std::string& folder) {
    unsigned h = 2166136261u;
    for (char c : folder) h = (h ^ static_cast<unsigned char>(c)) * 16777619u;
    static const Rgba palette[] = {theme::accent, theme::accentAlt, theme::ok, theme::meh, Rgba::hex(0xb58cff),
                                   Rgba::hex(0xff9466)};
    return palette[h % (sizeof(palette) / sizeof(palette[0]))];
}

void statBar(float x, float y, const char* label, float value, Rgba color) {
    text(label, x, y, 0.42f, theme::textDim);
    roundRect(x + 30, y + 5, 110, 6, 3, theme::surfaceHigh);
    float w = 110.0f * std::clamp(value / 10.0f, 0.0f, 1.0f);
    if (w > 1.0f) roundRect(x + 30, y + 5, w, 6, 3, color);
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%.1f", static_cast<double>(value));
    text(buf, x + 146, y, 0.42f, theme::text);
}

} // namespace

void SongSelectScreen::enter(AppContext& ctx) {
    const auto& songs = ctx.library.songs;
    titleCache_.assign(songs.size(), std::string());
    subCache_.assign(songs.size(), std::string());
    if (ctx.selected < 0 || ctx.selected >= static_cast<int>(songs.size())) ctx.selected = 0;
    if (!ctx.settings.lastSong.empty()) {
        for (size_t i = 0; i < songs.size(); ++i) {
            if (songs[i].osuPath == ctx.settings.lastSong) ctx.selected = static_cast<int>(i);
        }
    }
    scroll_ = static_cast<float>(ctx.selected);
    selectTick_ = svcGetSystemTick();
    previewPending_ = true;
}

void SongSelectScreen::select(AppContext& ctx, int index) {
    int n = static_cast<int>(ctx.library.songs.size());
    if (n == 0) return;
    index = std::clamp(index, 0, n - 1);
    if (index == ctx.selected) return;
    ctx.selected = index;
    selectTick_ = svcGetSystemTick();
    previewPending_ = true;
}

void SongSelectScreen::updatePreview(AppContext& ctx) {
    if (!previewPending_ || !ctx.audioOk || ctx.library.songs.empty()) return;
    double since = (static_cast<double>(svcGetSystemTick()) - static_cast<double>(selectTick_)) / kTicksPerMs;
    if (since < 350.0) return;
    previewPending_ = false;
    const auto& song = ctx.library.songs[static_cast<size_t>(ctx.selected)];
    std::string path = song.audioPath();
    if (ctx.music.isOpen() && ctx.music.path() == path && ctx.music.playing()) return;
    std::string err;
    if (!ctx.music.open(path, &err)) {
        ctx.message = err;
        return;
    }
    ctx.music.setVolume(ctx.settings.musicVolume * 0.7f);
    ctx.music.setRate(core::ModSet::fromBits(ctx.settings.mods).rate());
    double start = song.meta.previewTime >= 0 ? song.meta.previewTime : 0.0;
    ctx.music.play(start);
}

ScreenId SongSelectScreen::update(AppContext& ctx, const FrameInput& in) {
    auto& songs = ctx.library.songs;
    core::ModSet mods = core::ModSet::fromBits(ctx.settings.mods);
    if (modSelect_.update(mods, in.down, in.repeat, in.touch.down, in.touch.x, in.touch.y)) {
        if (mods.bits() != ctx.settings.mods) {
            ctx.settings.mods = mods.bits();
            if (ctx.music.isOpen()) ctx.music.setRate(mods.rate()); // hear the rate right away
        }
        return ScreenId::SongSelect;
    }
    if (in.down & KEY_START) return ScreenId::Quit;
    if (in.down & KEY_SELECT) return ScreenId::Settings;

    if (!songs.empty()) {
        if (in.repeat & KEY_DUP) select(ctx, ctx.selected - 1);
        if (in.repeat & KEY_DDOWN) select(ctx, ctx.selected + 1);
        if (in.repeat & KEY_DLEFT) {
            // Jump to the previous song set.
            int i = ctx.selected;
            const std::string folder = songs[static_cast<size_t>(i)].folder;
            while (i > 0 && songs[static_cast<size_t>(i)].folder == folder) --i;
            const std::string prev = songs[static_cast<size_t>(i)].folder;
            while (i > 0 && songs[static_cast<size_t>(i - 1)].folder == prev) --i;
            select(ctx, i);
        }
        if (in.repeat & KEY_DRIGHT) {
            int i = ctx.selected;
            const std::string folder = songs[static_cast<size_t>(i)].folder;
            while (i < static_cast<int>(songs.size()) - 1 && songs[static_cast<size_t>(i)].folder == folder) ++i;
            select(ctx, i);
        }
    }

    if (in.down & KEY_X) modSelect_.show();
    if (in.down & KEY_Y) {
        mods.toggle(core::Mod::Autoplay);
        ctx.settings.mods = mods.bits();
    }
    if (in.repeat & KEY_L) ctx.settings.audioOffsetMs = std::max(-300, ctx.settings.audioOffsetMs - 5);
    if (in.repeat & KEY_R) ctx.settings.audioOffsetMs = std::min(300, ctx.settings.audioOffsetMs + 5);

    bool play = (in.down & KEY_A) != 0;
    if (in.touch.down) {
        const float tx = in.touch.x, ty = in.touch.y;
        if (kPlayButton.contains(tx, ty)) play = true;
        else if (kModsButton.contains(tx, ty)) modSelect_.show();
        else if (kSettingsButton.contains(tx, ty)) return ScreenId::Settings;
        else if (kOffsetMinus.contains(tx, ty)) ctx.settings.audioOffsetMs = std::max(-300, ctx.settings.audioOffsetMs - 5);
        else if (kOffsetPlus.contains(tx, ty)) ctx.settings.audioOffsetMs = std::min(300, ctx.settings.audioOffsetMs + 5);
    }

    scroll_ += (static_cast<float>(ctx.selected) - scroll_) * 0.25f;
    updatePreview(ctx);

    if (play && !songs.empty()) {
        ctx.settings.lastSong = songs[static_cast<size_t>(ctx.selected)].osuPath;
        ctx.settings.save();
        return ScreenId::Play;
    }
    return ScreenId::SongSelect;
}

void SongSelectScreen::draw(AppContext& ctx) {
    const auto& songs = ctx.library.songs;

    // ---- Top screen: carousel ----
    beginTop(theme::background);
    rectGradientV(0, 0, kTopWidth, kScreenHeight, theme::backgroundTop, theme::background);

    if (songs.empty()) {
        textCentered("No beatmaps found", 200, 90, 0.8f, theme::text);
        textCentered("Put .osz files or beatmap folders in", 200, 125, 0.5f, theme::textDim);
        textCentered("sdmc:/3ds/3su/songs/", 200, 145, 0.5f, theme::accent);
        textCentered(".osz files are imported when 3su starts", 200, 165, 0.42f, theme::textDim);
        if (ctx.library.archives > 0) {
            char buf[96];
            std::snprintf(buf, sizeof(buf), "%d .osz file(s) were not imported (see message below)", ctx.library.archives);
            textCentered(buf, 200, 190, 0.42f, theme::meh);
        }
    } else {
        int first = std::max(0, static_cast<int>(std::floor(scroll_)) - 3);
        int last = std::min(static_cast<int>(songs.size()) - 1, static_cast<int>(std::ceil(scroll_)) + 3);
        for (int i = first; i <= last; ++i) {
            const auto& s = songs[static_cast<size_t>(i)];
            float d = static_cast<float>(i) - scroll_;
            float y = 128.0f + d * kCardSpacing - kCardHeight / 2.0f;
            if (y > kScreenHeight || y + kCardHeight < 28) continue;
            bool sel = i == ctx.selected;
            float x = 26.0f + std::fabs(d) * std::fabs(d) * 6.0f + (sel ? 0.0f : 14.0f);
            float w = kTopWidth - x - 10.0f;
            Rgba accent = folderColor(s.folder);
            roundRect(x, y, w, kCardHeight, 8, sel ? theme::surfaceHigh : theme::surface);
            roundRect(x, y, 6, kCardHeight, 3, accent);
            if (sel) {
                rect(x + 6, y, w - 14, 1.5f, accent.withAlpha(0.8f));
                rect(x + 6, y + kCardHeight - 1.5f, w - 14, 1.5f, accent.withAlpha(0.8f));
            }
            auto& title = titleCache_[static_cast<size_t>(i)];
            auto& sub = subCache_[static_cast<size_t>(i)];
            if (title.empty()) title = ellipsize(s.displayTitle(), 0.55f, 330.0f);
            if (sub.empty()) sub = ellipsize(s.displayArtist() + "  \xC2\xB7  " + s.meta.version, 0.42f, 330.0f);
            text(title, x + 14, y + 4, 0.55f, sel ? theme::text : theme::textDim);
            text(sub, x + 14, y + 22, 0.42f, sel ? accent : theme::textDim);
        }
    }

    // Header.
    rect(0, 0, kTopWidth, 26, Rgba::hex(0x101117, 0.92f));
    text("3su", 10, 3, 0.62f, theme::accent);
    text("song select", 46, 7, 0.45f, theme::textDim);
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%d beatmaps", static_cast<int>(songs.size()));
    text(buf, 390, 7, 0.45f, theme::textDim, Align::Right);

    // ---- Bottom screen: details and actions ----
    beginBottom(theme::background);
    if (!songs.empty()) {
        const auto& s = songs[static_cast<size_t>(ctx.selected)];
        const auto& m = s.meta;
        roundRect(8, 8, 304, 134, 10, theme::surface);
        text(ellipsize(s.displayTitle(), 0.55f, 284.0f), 18, 14, 0.55f, theme::text);
        text(ellipsize(s.displayArtist(), 0.45f, 284.0f), 18, 34, 0.45f, theme::textDim);
        std::string mapper = "[" + m.version + "]  mapped by " + m.creator;
        text(ellipsize(mapper, 0.42f, 284.0f), 18, 52, 0.42f, folderColor(s.folder));

        // Stats with mods applied, AR/OD at the playback rate (like lazer).
        core::ModSet mods = core::ModSet::fromBits(ctx.settings.mods);
        core::DifficultySettings ds = core::rateAdjustedForDisplay(core::adjustedDifficulty(m, mods), mods.rate());
        statBar(18, 72, "CS", ds.cs, theme::accentAlt);
        statBar(18, 88, "AR", ds.ar, theme::accent);
        statBar(18, 104, "OD", ds.od, theme::ok);
        statBar(18, 120, "HP", ds.hp, theme::meh);

        std::snprintf(buf, sizeof(buf), "%s", formatTime((m.lastTimeMs - m.firstTimeMs) / mods.rate()).c_str());
        text("length", 230, 72, 0.4f, theme::textDim);
        text(buf, 300, 70, 0.5f, theme::text, Align::Right);
        std::snprintf(buf, sizeof(buf), "%d", m.circleCount);
        text("circles", 230, 90, 0.4f, theme::textDim);
        text(buf, 300, 88, 0.5f, theme::text, Align::Right);
        std::snprintf(buf, sizeof(buf), "%d", m.sliderCount);
        text("sliders", 230, 108, 0.4f, theme::textDim);
        text(buf, 300, 106, 0.5f, theme::text, Align::Right);
        std::snprintf(buf, sizeof(buf), "%d", m.spinnerCount);
        text("spinners", 230, 126, 0.4f, theme::textDim);
        text(buf, 300, 124, 0.5f, theme::text, Align::Right);
    }

    // Offset control.
    roundRect(kSettingsButton.x, kSettingsButton.y, kSettingsButton.w, kSettingsButton.h, 6, theme::surface);
    textCentered("Settings", kSettingsButton.x + kSettingsButton.w / 2, kSettingsButton.y + kSettingsButton.h / 2, 0.45f,
                 theme::textDim);
    text("offset", 150, 156, 0.4f, theme::textDim);
    roundRect(kOffsetMinus.x, kOffsetMinus.y, kOffsetMinus.w, kOffsetMinus.h, 6, theme::surface);
    textCentered("-", kOffsetMinus.x + kOffsetMinus.w / 2, kOffsetMinus.y + kOffsetMinus.h / 2, 0.6f, theme::text);
    roundRect(kOffsetPlus.x, kOffsetPlus.y, kOffsetPlus.w, kOffsetPlus.h, 6, theme::surface);
    textCentered("+", kOffsetPlus.x + kOffsetPlus.w / 2, kOffsetPlus.y + kOffsetPlus.h / 2, 0.6f, theme::text);
    std::snprintf(buf, sizeof(buf), "%+d ms", ctx.settings.audioOffsetMs);
    textCentered(buf, 252, 163, 0.5f, theme::text);

    roundRect(kPlayButton.x, kPlayButton.y, kPlayButton.w, kPlayButton.h, 10,
              songs.empty() ? theme::surface : theme::accent);
    textCentered("Play  (A)", kPlayButton.x + kPlayButton.w / 2, kPlayButton.y + kPlayButton.h / 2, 0.62f,
                 songs.empty() ? theme::textDim : theme::background);
    {
        core::ModSet mods = core::ModSet::fromBits(ctx.settings.mods);
        const Box& b = kModsButton;
        roundRect(b.x, b.y, b.w, b.h, 10, theme::surface);
        if (mods.empty()) {
            textCentered("Mods  (X)", b.x + b.w / 2, b.y + b.h / 2, 0.5f, theme::textDim);
        } else {
            // Tags, shrunk to fit.
            int n = 0;
            for (int i = 0; i < static_cast<int>(core::Mod::Count); ++i) n += mods.has(static_cast<core::Mod>(i));
            float scale = std::min(1.0f, (b.w - 8.0f) / (n * 32.0f));
            drawModTags(mods, b.x + 4, b.y + b.h / 2 - 8.0f * scale, scale);
        }
    }

    if (!ctx.audioOk) text("No sound: dump DSP firmware to sdmc:/3ds/dspfirm.cdc", 14, 178, 0.38f, theme::meh);
    else if (!ctx.message.empty()) text(ellipsize(ctx.message, 0.38f, 296.0f), 14, 178, 0.38f, theme::miss);

    modSelect_.draw(core::ModSet::fromBits(ctx.settings.mods));
}

} // namespace ui
