#include <algorithm>
#include <cmath>
#include <cstdio>

#include "gfx.hpp"
#include "mod_select.hpp"
#include "background.hpp"
#include "screens.hpp"
#include "sfx.hpp"

namespace ui {
namespace {

constexpr double kTicksPerMs = static_cast<double>(SYSCLOCK_ARM11) / 1000.0;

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
    scroll_ = -1e9f; // snap to the selection on the next draw
    if (!songs.empty()) backgrounds().show(songs[static_cast<size_t>(ctx.selected)].backgroundPath());
    if (ctx.music.isOpen()) ctx.music.setVolume(ctx.settings.musicVolume * 0.7f);
    selectTick_ = svcGetSystemTick();
    previewPending_ = true;
}

void SongSelectScreen::select(AppContext& ctx, int index) {
    int n = static_cast<int>(ctx.library.songs.size());
    if (n == 0) return;
    index = std::clamp(index, 0, n - 1);
    if (index == ctx.selected) return;
    platform::Sfx::get().play("menu-hover");
    ctx.selected = index;
    backgrounds().show(ctx.library.songs[static_cast<size_t>(index)].backgroundPath());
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
    // Already playing this song's track (e.g. right after finishing it): keep going.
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
    // The track reached its end: start again from the preview point, as lazer loops it.
    if (ctx.audioOk && ctx.music.isOpen() && ctx.music.ended() && !ctx.library.songs.empty()) {
        const auto& song = ctx.library.songs[static_cast<size_t>(ctx.selected)];
        ctx.music.play(song.meta.previewTime >= 0 ? song.meta.previewTime : 0.0);
    }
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
        if (in.repeat & kMenuUp) select(ctx, ctx.selected - 1);
        if (in.repeat & kMenuDown) select(ctx, ctx.selected + 1);
        if (in.repeat & kMenuLeft) {
            // Jump to the previous song set.
            int i = ctx.selected;
            const std::string folder = songs[static_cast<size_t>(i)].folder;
            while (i > 0 && songs[static_cast<size_t>(i)].folder == folder) --i;
            const std::string prev = songs[static_cast<size_t>(i)].folder;
            while (i > 0 && songs[static_cast<size_t>(i - 1)].folder == prev) --i;
            select(ctx, i);
        }
        if (in.repeat & kMenuRight) {
            int i = ctx.selected;
            const std::string folder = songs[static_cast<size_t>(i)].folder;
            while (i < static_cast<int>(songs.size()) - 1 && songs[static_cast<size_t>(i)].folder == folder) ++i;
            select(ctx, i);
        }
    }

    if (in.down & KEY_X) {
        modSelect_.show();
        platform::Sfx::get().play("menu-select");
    }
    if (in.down & KEY_Y) {
        platform::Sfx::get().play("menu-select");
        mods.toggle(core::Mod::Autoplay);
        ctx.settings.mods = mods.bits();
    }
    if (in.repeat & KEY_L) ctx.settings.audioOffsetMs = std::max(-300, ctx.settings.audioOffsetMs - 5);
    if (in.repeat & KEY_R) ctx.settings.audioOffsetMs = std::min(300, ctx.settings.audioOffsetMs + 5);

    bool play = (in.down & KEY_A) != 0;
    if (in.touch.down) {
        const float tx = in.touch.x, ty = in.touch.y;
        if (kPlayButton.contains(tx, ty)) play = true;
        else if (kModsButton.contains(tx, ty)) {
            modSelect_.show();
            platform::Sfx::get().play("menu-select");
        }
        else if (kSettingsButton.contains(tx, ty)) return ScreenId::Settings;
        else if (kOffsetMinus.contains(tx, ty)) ctx.settings.audioOffsetMs = std::max(-300, ctx.settings.audioOffsetMs - 5);
        else if (kOffsetPlus.contains(tx, ty)) ctx.settings.audioOffsetMs = std::min(300, ctx.settings.audioOffsetMs + 5);
    }

    if (scroll_ > -1e8f) scroll_ += (targetScroll_ - scroll_) * 0.25f;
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
    backgrounds().drawTop(0.45f);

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
        // Carousel like lazer's: song sets as cards; the selected set opens
        // to list its difficulties. Positions are in pixels from the top of
        // the list; the selected row is kept at y = 120.
        const int n = static_cast<int>(songs.size());
        auto setStart = [&](int i) { return i == 0 || songs[static_cast<size_t>(i)].folder != songs[static_cast<size_t>(i - 1)].folder; };
        const std::string& selFolder = songs[static_cast<size_t>(ctx.selected)].folder;
        constexpr float kSetH = 40.0f, kSetGap = 4.0f, kRowH = 24.0f;

        // Pass 1: where is the selected row?
        float y = 0.0f, selY = 0.0f;
        for (int i = 0; i < n; ++i) {
            bool open = songs[static_cast<size_t>(i)].folder == selFolder;
            if (setStart(i)) y += kSetH + kSetGap;
            if (open) {
                if (i == ctx.selected) selY = y + kRowH / 2;
                y += kRowH;
            }
        }
        targetScroll_ = selY;
        if (scroll_ < -1e8f) scroll_ = selY;
        const float base = 120.0f - scroll_;

        // Pass 2: draw what is on screen.
        y = 0.0f;
        for (int i = 0; i < n; ++i) {
            const auto& s = songs[static_cast<size_t>(i)];
            bool open = s.folder == selFolder;
            Rgba accent = folderColor(s.folder);
            if (setStart(i)) {
                float top = base + y;
                y += kSetH + kSetGap;
                if (top < kScreenHeight && top + kSetH > 26) {
                    float x = open ? 14.0f : 30.0f;
                    float w = kTopWidth - x - 8.0f;
                    roundRect(x, top, w, kSetH, 8, open ? theme::surfaceHigh : theme::surface);
                    roundRect(x, top, 6, kSetH, 3, accent);
                    auto& title = titleCache_[static_cast<size_t>(i)];
                    auto& sub = subCache_[static_cast<size_t>(i)];
                    if (title.empty()) title = ellipsize(s.displayTitle(), 0.55f, 300.0f);
                    if (sub.empty()) sub = ellipsize(s.displayArtist() + "  \xC2\xB7  " + s.meta.creator, 0.42f, 300.0f);
                    text(title, x + 14, top + 4, 0.55f, open ? theme::text : theme::textDim);
                    text(sub, x + 14, top + 22, 0.42f, open ? accent : theme::textDim);
                    // Difficulty count, or BPM for the open set.
                    int count = 1;
                    while (i + count < n && songs[static_cast<size_t>(i + count)].folder == s.folder) ++count;
                    char buf[32];
                    if (open && s.meta.bpmMain > 0) std::snprintf(buf, sizeof(buf), "%.0f BPM", s.meta.bpmMain);
                    else std::snprintf(buf, sizeof(buf), "%d diff%s", count, count == 1 ? "" : "s");
                    text(buf, x + w - 8, top + 4, 0.4f, theme::textDim, Align::Right);
                }
            }
            if (!open) continue;
            float top = base + y;
            y += kRowH;
            if (top >= kScreenHeight || top + kRowH <= 26) continue;
            bool sel = i == ctx.selected;
            float x = 40.0f, w = kTopWidth - x - 8.0f;
            roundRect(x, top + 1, w, kRowH - 2, 6, sel ? theme::accent.withAlpha(0.9f) : theme::surface);
            Rgba fg = sel ? theme::background : theme::text;
            text(ellipsize(s.meta.version, 0.45f, 200.0f), x + 10, top + 5, 0.45f, fg);
            char buf[48];
            std::snprintf(buf, sizeof(buf), "CS%.1f AR%.1f OD%.1f", static_cast<double>(s.meta.circleSize), s.meta.ar(),
                          static_cast<double>(s.meta.overallDifficulty));
            text(buf, x + w - 8, top + 6, 0.38f, sel ? theme::background : theme::textDim, Align::Right);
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
    backgrounds().drawBottom(0.8f);
    if (!songs.empty()) {
        const auto& s = songs[static_cast<size_t>(ctx.selected)];
        const auto& m = s.meta;
        roundRect(8, 8, 304, 134, 10, theme::surface);
        text(ellipsize(s.displayTitle(), 0.55f, 284.0f), 18, 14, 0.55f, theme::text);
        text(ellipsize(s.displayArtist(), 0.45f, 284.0f), 18, 34, 0.45f, theme::textDim);
        std::string mapper = "[" + m.version + "]  mapped by " + m.creator;
        text(ellipsize(mapper, 0.42f, 180.0f), 18, 52, 0.42f, folderColor(s.folder));

        // Stats with mods applied, AR/OD at the playback rate (like lazer).
        core::ModSet mods = core::ModSet::fromBits(ctx.settings.mods);
        core::DifficultySettings ds = core::rateAdjustedForDisplay(core::adjustedDifficulty(m, mods), mods.rate());
        statBar(18, 72, "CS", ds.cs, theme::accentAlt);
        statBar(18, 88, "AR", ds.ar, theme::accent);
        statBar(18, 104, "OD", ds.od, theme::ok);
        statBar(18, 120, "HP", ds.hp, theme::meh);

        if (m.bpmMain > 0) {
            // With DT/HT the BPM changes with the rate, as in lazer.
            double r = mods.rate();
            if (std::fabs(m.bpmMax - m.bpmMin) < 0.5)
                std::snprintf(buf, sizeof(buf), "%.0f BPM", m.bpmMain * r);
            else
                std::snprintf(buf, sizeof(buf), "%.0f-%.0f (%.0f) BPM", m.bpmMin * r, m.bpmMax * r, m.bpmMain * r);
            text(buf, 302, 52, 0.42f, theme::textDim, Align::Right);
        }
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
