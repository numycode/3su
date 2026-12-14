// Song select, laid out after lazer's: the selected beatmap's background with
// info "wedges" on the top screen (title, mapper, stats, difficulty bars),
// and the carousel of song sets with their difficulties on the touch screen,
// above a footer with Mods, Random, Options and Play.

#include <algorithm>
#include <cctype>
#include <map>
#include <cmath>
#include <cstdio>

#include "background.hpp"
#include "gfx.hpp"
#include "mod_select.hpp"
#include "screens.hpp"
#include "sfx.hpp"

namespace ui {
namespace {

constexpr double kTicksPerMs = static_cast<double>(SYSCLOCK_ARM11) / 1000.0;

double msSince(u64 tick) { return (static_cast<double>(svcGetSystemTick()) - static_cast<double>(tick)) / kTicksPerMs; }

struct Box {
    float x, y, w, h;
    bool contains(float px, float py) const { return px >= x && px <= x + w && py >= y && py <= y + h; }
};

// Bottom screen: carousel above the footer.
constexpr float kCarouselBottom = 204.0f;
constexpr float kSearchBarH = 22.0f; // the search and sort bar over the carousel's top
constexpr float kClearChipX = 172.0f; // "B: clear" chip, shown while searching
// Sort keys for a set, from its first difficulty (lazer's carousel sort modes).
const char* const kSortNames[] = {"folder", "title", "artist", "mapper", "bpm", "length"};
constexpr int kSortCount = 6;

std::string lowerCopy(std::string v) {
    for (char& c : v) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return v;
}
constexpr float kSetH = 38.0f, kSetGap = 4.0f, kDiffH = 26.0f, kAnchorY = 92.0f;
const Box kModsButton{4, 208, 52, 28};
const Box kRandomButton{56, 208, 50, 28};
const Box kMultiButton{106, 208, 48, 28};
const Box kGetButton{154, 208, 44, 28};
const Box kOptionsButton{198, 208, 52, 28};
const Box kPlayButton{250, 208, 66, 28};

// Difficulty colour inside a set, from easiest to hardest by AR + OD + CS
// (3su has no star rating yet, so this is a relative order only).
Rgba diffColor(int rank, int count) {
    static const Rgba ramp[] = {Rgba::hex(0x4fc0ff), Rgba::hex(0x7cff4f), Rgba::hex(0xf6f05c), Rgba::hex(0xff8068),
                                Rgba::hex(0xff3c71), Rgba::hex(0x6563de)};
    if (count <= 1) return ramp[1];
    float t = static_cast<float>(rank) / static_cast<float>(count - 1) * 5.0f;
    int i = std::min(4, static_cast<int>(t));
    return mix(ramp[i], ramp[i + 1], t - i);
}

float diffWeight(const core::Beatmap& m) {
    return static_cast<float>(m.ar()) + m.overallDifficulty + m.circleSize * 0.5f;
}

void statBar(float x, float y, const char* label, float value, float base, Rgba color) {
    text(label, x, y, 0.4f, theme::textDim);
    roundRect(x + 24, y + 5, 112, 5, 2.5f, Rgba(1, 1, 1, 0.12f));
    float w = 112.0f * clamp01(value / 10.0f);
    if (w > 1.0f) roundRect(x + 24, y + 5, w, 5, 2.5f, color);
    // Mods that raise or lower the value tint the number, like lazer.
    Rgba numColor = value > base + 0.05f ? Rgba::hex(0xff6666) : value < base - 0.05f ? Rgba::hex(0x88dd66) : theme::text;
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%.1f", static_cast<double>(value));
    text(buf, x + 142, y, 0.4f, numColor);
}

void button(const Box& b, const char* label, Rgba fill, Rgba fg, float textScale = 0.45f) {
    skewRect(b.x + 2, b.y, b.w - 4, b.h, 4.0f, fill);
    textCentered(label, b.x + b.w / 2 + 2, b.y + b.h / 2, textScale, fg);
}

} // namespace

void SongSelectScreen::enter(AppContext& ctx) {
    const auto& songs = ctx.library.songs;
    if (ctx.selected < 0 || ctx.selected >= static_cast<int>(songs.size())) ctx.selected = 0;
    sortLibrary(ctx); // the library may have been rescanned; also re-applies the search
    titleCache_.assign(songs.size(), std::string());
    subCache_.assign(songs.size(), std::string());
    if (!ctx.settings.lastSong.empty()) {
        for (size_t i = 0; i < songs.size(); ++i) {
            if (songs[i].osuPath == ctx.settings.lastSong) ctx.selected = static_cast<int>(i);
        }
    }
    scroll_ = -1e9f; // snap to the selection on the next frame
    freeScroll_ = false;
    fling_ = 0.0f;
    dragging_ = false;
    enterTick_ = svcGetSystemTick();
    random_ ^= static_cast<u32>(svcGetSystemTick());
    if (!songs.empty()) backgrounds().show(songs[static_cast<size_t>(ctx.selected)].backgroundPath());
    if (ctx.music.isOpen()) ctx.music.setVolume(ctx.settings.musicVolume * 0.7f);
    selectTick_ = svcGetSystemTick();
    previewPending_ = true;
}

void SongSelectScreen::select(AppContext& ctx, int index) {
    int n = static_cast<int>(ctx.library.songs.size());
    if (n == 0) return;
    index = std::clamp(index, 0, n - 1);
    freeScroll_ = false;
    if (index == ctx.selected) return;
    platform::Sfx::get().play("menu-hover");
    ctx.selected = index;
    backgrounds().show(ctx.library.songs[static_cast<size_t>(index)].backgroundPath());
    selectTick_ = svcGetSystemTick();
    previewPending_ = true;
}

void SongSelectScreen::selectSet(AppContext& ctx, int firstIndex) {
    // Like lazer, a set opens on its difficulty closest to the current one.
    const auto& songs = ctx.library.songs;
    const std::string& folder = songs[static_cast<size_t>(firstIndex)].folder;
    float want = diffWeight(songs[static_cast<size_t>(ctx.selected)].meta);
    int best = firstIndex;
    for (int i = firstIndex; i < static_cast<int>(songs.size()) && songs[static_cast<size_t>(i)].folder == folder; ++i) {
        if (std::fabs(diffWeight(songs[static_cast<size_t>(i)].meta) - want) <
            std::fabs(diffWeight(songs[static_cast<size_t>(best)].meta) - want))
            best = i;
    }
    select(ctx, best);
}

void SongSelectScreen::randomSet(AppContext& ctx) {
    const auto& songs = ctx.library.songs;
    if (songs.empty()) return;
    // First index of every other set.
    std::vector<int> sets;
    for (int i = 0; i < static_cast<int>(songs.size()); ++i) {
        if (!shown_.empty() && !shown_[static_cast<size_t>(i)]) continue;
        bool start = sets.empty() || songs[static_cast<size_t>(i)].folder != songs[static_cast<size_t>(sets.back())].folder;
        if (start && songs[static_cast<size_t>(i)].folder != songs[static_cast<size_t>(ctx.selected)].folder) sets.push_back(i);
    }
    if (sets.empty()) return;
    random_ = random_ * 1664525u + 1013904223u;
    selectSet(ctx, sets[(random_ >> 8) % sets.size()]);
}

int SongSelectScreen::step(const AppContext& ctx, int from, int dir) const {
    const int n = static_cast<int>(ctx.library.songs.size());
    for (int i = from + dir; i >= 0 && i < n; i += dir)
        if (shown_.empty() || shown_[static_cast<size_t>(i)]) return i;
    return -1;
}

void SongSelectScreen::applySearch(AppContext& ctx) {
    const auto& songs = ctx.library.songs;
    shown_.clear();
    if (search_.empty() || songs.empty()) return;
    // Every word must appear in the title, artist, mapper, difficulty or tags (lazer's filter).
    std::vector<std::string> words;
    for (size_t a = 0, b; a < search_.size(); a = b + 1) {
        b = search_.find(' ', a);
        if (b == std::string::npos) b = search_.size();
        if (b > a) words.push_back(lowerCopy(search_.substr(a, b - a)));
    }
    shown_.assign(songs.size(), 0);
    int first = -1;
    for (size_t i = 0; i < songs.size(); ++i) {
        const core::Beatmap& m = songs[i].meta;
        std::string hay = lowerCopy(m.title + " " + m.titleUnicode + " " + m.artist + " " + m.artistUnicode + " " +
                                    m.creator + " " + m.version + " " + m.source + " " + m.tags);
        bool all = true;
        for (const auto& w : words) all = all && hay.find(w) != std::string::npos;
        shown_[i] = all;
        if (all && first < 0) first = static_cast<int>(i);
    }
    if (first < 0) { // nothing matches: keep showing everything
        ctx.message = "No beatmaps match \"" + search_ + "\".";
        search_.clear();
        shown_.clear();
        return;
    }
    if (!shown_[static_cast<size_t>(ctx.selected)]) selectSet(ctx, first);
}

void SongSelectScreen::clearSearch() {
    search_.clear();
    shown_.clear();
    platform::Sfx::get().play("menu-back");
}

void SongSelectScreen::askSearch(AppContext& ctx) {
    std::string typed;
    if (!askText("Search (title, artist, mapper, difficulty, tags)", search_, 60, typed, false)) return;
    search_ = typed;
    applySearch(ctx);
}

void SongSelectScreen::sortLibrary(AppContext& ctx) {
    auto& songs = ctx.library.songs;
    if (songs.empty()) return;
    const int mode = std::clamp(ctx.settings.songSort, 0, kSortCount - 1);
    std::string selectedPath = songs[static_cast<size_t>(ctx.selected)].osuPath;
    struct Key {
        double num = 0;
        std::string str;
    };
    std::map<std::string, Key> keys; // per set, from its first difficulty
    for (const auto& s : songs) {
        if (keys.count(s.folder)) continue;
        Key k;
        const core::Beatmap& m = s.meta;
        switch (mode) {
        case 1: k.str = lowerCopy(m.title); break;
        case 2: k.str = lowerCopy(m.artist); break;
        case 3: k.str = lowerCopy(m.creator); break;
        case 4: k.num = m.bpmMain; break;
        case 5: k.num = m.lastTimeMs - m.firstTimeMs; break;
        default: break;
        }
        keys[s.folder] = k;
    }
    std::stable_sort(songs.begin(), songs.end(), [&](const platform::SongEntry& a, const platform::SongEntry& b) {
        if (a.folder == b.folder) return false; // difficulties keep their order
        const Key &ka = keys[a.folder], &kb = keys[b.folder];
        if (ka.num != kb.num) return ka.num < kb.num;
        if (ka.str != kb.str) return ka.str < kb.str;
        return a.folder < b.folder;
    });
    for (size_t i = 0; i < songs.size(); ++i)
        if (songs[i].osuPath == selectedPath) ctx.selected = static_cast<int>(i);
    titleCache_.assign(songs.size(), std::string());
    subCache_.assign(songs.size(), std::string());
    if (ctx.multi) ctx.multi->libraryChanged();
    applySearch(ctx);
}

void SongSelectScreen::updatePreview(AppContext& ctx) {
    if (!previewPending_ || !ctx.audioOk || ctx.library.songs.empty()) return;
    if (msSince(selectTick_) < 350.0) return;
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
    ctx.music.setTempo(core::ModSet::fromBits(ctx.settings.mods).tempo());
    ctx.music.setRate(core::ModSet::fromBits(ctx.settings.mods).pitchRate());
    double start = song.meta.previewTime >= 0 ? song.meta.previewTime : 0.0;
    ctx.music.play(start);
}

// Carousel rows in content coordinates (y from the top of the list).
namespace {
struct Row {
    bool set;  // set panel, or a difficulty of the open set
    int index; // song index (the set's first song for a set panel)
    float y, h;
};

// `shown`: per song, whether it passes the search (empty: all do).
void layoutRows(const std::vector<platform::SongEntry>& songs, const std::vector<uint8_t>& shown, int selected,
                std::vector<Row>& rows, float& selCenter, float& total) {
    rows.clear();
    const std::string& open = songs[static_cast<size_t>(selected)].folder;
    float y = kSearchBarH; // under the search and sort bar
    selCenter = 0.0f;
    std::string lastSet;
    bool openGap = false;
    for (int i = 0; i < static_cast<int>(songs.size()); ++i) {
        if (!shown.empty() && !shown[static_cast<size_t>(i)]) continue;
        const auto& s = songs[static_cast<size_t>(i)];
        if (rows.empty() || s.folder != lastSet) {
            if (openGap) y += kSetGap;
            openGap = false;
            lastSet = s.folder;
            rows.push_back({true, i, y, kSetH});
            y += kSetH + kSetGap;
        }
        if (s.folder == open) {
            if (i == selected) selCenter = y + kDiffH / 2;
            rows.push_back({false, i, y, kDiffH});
            y += kDiffH + 2.0f;
            openGap = true;
        }
    }
    if (openGap) y += kSetGap;
    total = y;
}

} // namespace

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
            if (ctx.music.isOpen()) { // hear the rate right away
                ctx.music.setTempo(mods.tempo());
                ctx.music.setRate(mods.pitchRate());
            }
        }
        dragging_ = false;
        return ScreenId::SongSelect;
    }
    if ((in.down & KEY_B) && !search_.empty()) {
        clearSearch(); // B first clears an active search, as Esc does in lazer
    } else if (ctx.multiPick) {
        // Choosing the room's map: B goes back to the room.
        if (in.down & (KEY_B | KEY_START)) return ScreenId::Lobby;
    } else {
        if (in.down & KEY_START) return ScreenId::Quit;
        if (in.down & KEY_SELECT) return ScreenId::Settings;
        if (in.down & KEY_B) return ScreenId::Lobby;
    }

    if (!songs.empty()) {
        if (in.repeat & kMenuUp) select(ctx, step(ctx, ctx.selected, -1));
        if (in.repeat & kMenuDown) select(ctx, step(ctx, ctx.selected, +1));
        if (in.repeat & (kMenuLeft | kMenuRight)) {
            // The previous or next song set that has a shown difficulty.
            int dir = (in.repeat & kMenuLeft) ? -1 : 1;
            const std::string folder = songs[static_cast<size_t>(ctx.selected)].folder;
            int i = ctx.selected;
            while ((i = step(ctx, i, dir)) != -1 && songs[static_cast<size_t>(i)].folder == folder) {
            }
            if (i >= 0) {
                const std::string other = songs[static_cast<size_t>(i)].folder;
                for (int j = i; (j = step(ctx, j, -1)) != -1 && songs[static_cast<size_t>(j)].folder == other;) i = j;
                selectSet(ctx, i);
            }
        }
    }

    if (in.down & KEY_X) {
        modSelect_.show();
        platform::Sfx::get().play("menu-select");
    }
    if (in.down & KEY_Y) askSearch(ctx);
    if ((in.repeat & (KEY_L | KEY_R)) && !songs.empty()) {
        // This map's own offset (lazer's beatmap offset); the global one is in Settings.
        int d = (in.repeat & KEY_L) ? -5 : 5;
        std::string key = platform::recordKey(songs[static_cast<size_t>(ctx.selected)]);
        ctx.records.setOffset(key, ctx.records.offset(key) + d);
        offsetTick_ = svcGetSystemTick();
        recordsDirty_ = true;
    }

    bool play = (in.down & KEY_A) != 0;

    // Touch: footer buttons, or drag/fling/tap the carousel.
    std::vector<Row> rows;
    float selCenter = 0.0f, total = 0.0f;
    if (!songs.empty()) layoutRows(songs, shown_, ctx.selected, rows, selCenter, total);
    const float maxScroll = std::max(0.0f, total - kCarouselBottom + 40.0f);
    if (in.touch.down) {
        const float tx = in.touch.x, ty = in.touch.y;
        if (ty < kSearchBarH) {
            if (tx >= 230) { // sort chip
                ctx.settings.songSort = (ctx.settings.songSort + 1) % kSortCount;
                sortLibrary(ctx);
                platform::Sfx::get().play("menu-select");
            } else if (tx >= kClearChipX && !search_.empty()) {
                clearSearch();
            } else {
                askSearch(ctx);
            }
        } else if (ty >= kCarouselBottom) {
            if (kPlayButton.contains(tx, ty)) play = true;
            else if (kModsButton.contains(tx, ty)) {
                modSelect_.show();
                platform::Sfx::get().play("menu-select");
            } else if (kRandomButton.contains(tx, ty)) randomSet(ctx);
            else if (kMultiButton.contains(tx, ty)) return ScreenId::Lobby;
            else if (kOptionsButton.contains(tx, ty) && !ctx.multiPick) return ScreenId::Settings;
            else if (kGetButton.contains(tx, ty) && !ctx.multiPick) return ScreenId::Browse;
        } else if (!songs.empty()) {
            dragging_ = true;
            fling_ = 0.0f;
            dragStartX_ = tx;
            dragStartY_ = dragLastY_ = ty;
            dragScroll0_ = scroll_;
            dragMoved_ = 0.0f;
        }
    }
    if (dragging_ && in.touch.held) {
        float dy = in.touch.y - dragStartY_;
        dragMoved_ = std::max(dragMoved_, std::fabs(dy));
        if (dragMoved_ > 6.0f) {
            freeScroll_ = true;
            scroll_ = std::clamp(dragScroll0_ - dy, -60.0f, maxScroll + 60.0f);
            fling_ = -(in.touch.y - dragLastY_);
        }
        dragLastY_ = in.touch.y;
    }
    if (dragging_ && in.touch.released) {
        dragging_ = false;
        if (dragMoved_ <= 6.0f) {
            // A tap: open a set, pick a difficulty, or play the selected one.
            float cy = dragStartY_ + scroll_;
            for (const Row& r : rows) {
                if (cy < r.y || cy > r.y + r.h) continue;
                if (r.set) {
                    if (songs[static_cast<size_t>(r.index)].folder != songs[static_cast<size_t>(ctx.selected)].folder)
                        selectSet(ctx, r.index);
                } else if (r.index == ctx.selected) {
                    play = true;
                } else {
                    select(ctx, r.index);
                }
                break;
            }
        }
    }

    // Scrolling: follow the selection unless the list was flung by touch.
    targetScroll_ = selCenter - kAnchorY;
    if (scroll_ < -1e8f) scroll_ = targetScroll_;
    if (freeScroll_ && !dragging_) {
        scroll_ += fling_;
        fling_ *= 0.93f;
        if (scroll_ < 0.0f) scroll_ += (0.0f - scroll_) * 0.25f;
        if (scroll_ > maxScroll) scroll_ += (maxScroll - scroll_) * 0.25f;
    } else if (!freeScroll_) {
        scroll_ += (targetScroll_ - scroll_) * 0.22f;
    }
    updatePreview(ctx);

    if (play && !songs.empty()) {
        ctx.settings.lastSong = songs[static_cast<size_t>(ctx.selected)].osuPath;
        ctx.settings.save();
        if (recordsDirty_) platform::saveRecords(ctx.records);
        recordsDirty_ = false;
        return ScreenId::Play;
    }
    return ScreenId::SongSelect;
}

void SongSelectScreen::draw(AppContext& ctx) {
    const auto& songs = ctx.library.songs;
    core::ModSet mods = core::ModSet::fromBits(ctx.settings.mods);
    char buf[96];

    // ---- Top screen: background and the beatmap info wedges ----
    beginTop(theme::background);
    rectGradientV(0, 0, kTopWidth, kScreenHeight, theme::backgroundTop, theme::background);
    backgrounds().drawTop(0.3f);
    // Toolbar.
    rect(0, 0, kTopWidth, 20, Rgba(0, 0, 0, 0.55f));
    text("3su", 8, 1, 0.55f, theme::accent);
    text(ctx.multiPick ? "choose the room's map" : "song select", 40, 4, 0.42f,
         ctx.multiPick ? theme::accent : theme::textDim);
    std::snprintf(buf, sizeof(buf), "%d beatmaps", static_cast<int>(songs.size()));
    text(buf, 392, 4, 0.42f, theme::textDim, Align::Right);

    if (songs.empty()) {
        textCentered("No beatmaps found", 200, 70, 0.8f, theme::text);
        textCentered("Put .osz files or beatmap folders in", 200, 100, 0.5f, theme::textDim);
        textCentered(std::string(platform::kSongsDir) + "/", 200, 120, 0.5f, theme::accent);
        textCentered(".osz files are imported when 3su starts", 200, 140, 0.42f, theme::textDim);
        textCentered("Skins (.osk) go in", 200, 158, 0.42f, theme::textDim);
        textCentered(std::string(platform::kSkinsDir) + "/", 200, 172, 0.42f, theme::accent);
        textCentered("or tap Get to download beatmaps", 200, 190, 0.42f, theme::accentAlt);
        if (ctx.library.archives > 0) {
            std::snprintf(buf, sizeof(buf), "%d .osz file(s) were not imported (see below)", ctx.library.archives);
            textCentered(buf, 200, 206, 0.42f, theme::meh);
        }
    } else {
        const auto& s = songs[static_cast<size_t>(ctx.selected)];
        const auto& m = s.meta;
        Rgba accent = accentFor(s.folder);
        // The wedges slide in when the selection changes, like lazer's BeatmapInfoWedge.
        float e = easeOutQuint(static_cast<float>(msSince(selectTick_) / 450.0));
        float slide = -24.0f * (1.0f - e);

        skewRect(-16 + slide, 28, 330, 86, 12.0f, Rgba(0, 0, 0, 0.6f * e));
        rect(slide, 28, 3, 86, accent.fade(e));
        text(ellipsize(s.displayTitle(), 0.68f, 300.0f), 12 + slide, 32, 0.68f, theme::text.fade(e));
        text(ellipsize(s.displayArtist(), 0.5f, 300.0f), 12 + slide, 56, 0.5f, theme::text.fade(0.85f * e));
        // Difficulty chip and mapper.
        int count = 0, rank = 0;
        for (int i = 0; i < static_cast<int>(songs.size()); ++i) {
            if (songs[static_cast<size_t>(i)].folder != s.folder) continue;
            ++count;
            if (diffWeight(songs[static_cast<size_t>(i)].meta) < diffWeight(m)) ++rank;
        }
        Rgba dc = diffColor(rank, count);
        std::string version = ellipsize(m.version, 0.42f, 150.0f);
        float vw = textWidth(version, 0.42f) + 14.0f;
        roundRect(12 + slide, 80, vw, 17, 8.5f, dc.fade(e));
        text(version, 19 + slide, 82, 0.42f, theme::background.fade(e));
        text(ellipsize("mapped by " + m.creator, 0.42f, 280.0f - vw), 18 + vw + slide, 82, 0.42f, theme::textDim.fade(e));

        // Stats wedge: length, BPM and object counts at the playback rate.
        double rate = mods.rate();
        skewRect(-16 + slide * 1.3f, 120, 300, 22, 6.0f, Rgba(0, 0, 0, 0.5f * e));
        std::string bpm;
        if (m.bpmMain > 0) {
            char b[32];
            if (std::fabs(m.bpmMax - m.bpmMin) < 0.5) std::snprintf(b, sizeof(b), "%.0f", m.bpmMain * rate);
            else std::snprintf(b, sizeof(b), "%.0f-%.0f", m.bpmMin * rate, m.bpmMax * rate);
            bpm = b;
        }
        std::snprintf(buf, sizeof(buf), "length %s   bpm %s   circles %d   sliders %d   spinners %d",
                      formatTime((m.lastTimeMs - m.firstTimeMs) / rate).c_str(), bpm.empty() ? "-" : bpm.c_str(),
                      m.circleCount, m.sliderCount, m.spinnerCount);
        text(ellipsize(buf, 0.38f, 290.0f), 10 + slide * 1.3f, 124, 0.38f, theme::text.fade(e));

        // Difficulty bars with mods applied (lazer's AdvancedStats).
        core::DifficultySettings base{m.circleSize, static_cast<float>(m.ar()), m.overallDifficulty, m.hpDrainRate};
        core::DifficultySettings ds = core::rateAdjustedForDisplay(core::adjustedDifficulty(m, mods), rate);
        skewRect(-16 + slide * 1.6f, 148, 200, 78, 10.0f, Rgba(0, 0, 0, 0.5f * e));
        float bx = 8 + slide * 1.6f;
        statBar(bx, 152, "CS", ds.cs, base.cs, theme::accentAlt.fade(e));
        statBar(bx, 170, "HP", ds.hp, base.hp, theme::meh.fade(e));
        statBar(bx, 188, "OD", ds.od, base.od, theme::ok.fade(e));
        statBar(bx, 206, "AR", ds.ar, base.ar, theme::accent.fade(e));

        if (!mods.empty()) drawModTags(mods, 222.0f, 206.0f, 0.95f);

        // Local best on this map.
        if (const core::MapRecord* best = ctx.records.find(platform::recordKey(s)); best && best->played()) {
            text("your best", 392, 150, 0.38f, theme::textDim.fade(e), Align::Right);
            text(formatScore(best->score), 392, 162, 0.55f, theme::text.fade(e), Align::Right);
            std::snprintf(buf, sizeof(buf), "%.2f%%  %s", best->accuracy / 100.0, best->rank.c_str());
            text(buf, 392, 180, 0.42f, theme::meh.fade(e), Align::Right);
        }
    }
    // Offset toast (L/R).
    if (offsetTick_ && msSince(offsetTick_) < 1500.0) {
        float a = 1.0f - clamp01(static_cast<float>((msSince(offsetTick_) - 1100.0) / 400.0));
        roundRect(286, 26, 108, 20, 6, Rgba(0, 0, 0, 0.7f * a));
        std::snprintf(buf, sizeof(buf), "map offset %+d ms",
                      songs.empty() ? 0 : ctx.records.offset(platform::recordKey(songs[static_cast<size_t>(ctx.selected)])));
        textCentered(buf, 340, 36, 0.42f, theme::text.fade(a));
    }

    // ---- Bottom screen: carousel and footer ----
    beginBottom(theme::background);
    backgrounds().drawBottom(0.72f);
    if (!songs.empty()) {
        std::vector<Row> rows;
        float selCenter = 0.0f, total = 0.0f;
        layoutRows(songs, shown_, ctx.selected, rows, selCenter, total);
        const std::string& open = songs[static_cast<size_t>(ctx.selected)].folder;
        float enter = easeOutQuint(static_cast<float>(msSince(enterTick_) / 500.0));
        const float xin = 40.0f * (1.0f - enter);
        // Difficulty ranks inside the open set, for the colour dots.
        std::vector<float> openWeights;
        for (const Row& r : rows)
            if (!r.set) openWeights.push_back(diffWeight(songs[static_cast<size_t>(r.index)].meta));

        for (const Row& r : rows) {
            float top = r.y - scroll_;
            if (top > kCarouselBottom || top + r.h < 0) continue;
            const auto& s = songs[static_cast<size_t>(r.index)];
            Rgba accent = accentFor(s.folder);
            // Panels away from the middle lean right a little, like lazer's carousel curve.
            float curve = std::fabs(top + r.h / 2 - kAnchorY) * 0.06f;
            if (r.set) {
                bool isOpen = s.folder == open;
                float x = (isOpen ? 6.0f : 14.0f) + curve + xin, w = kBottomWidth - x - 4.0f;
                roundRect(x, top, w, kSetH, 7, isOpen ? Rgba::hex(0x2a2c3a, 0.95f) : Rgba::hex(0x1c1d26, 0.88f));
                roundRect(x, top, 5, kSetH, 2.5f, accent);
                auto& title = titleCache_[static_cast<size_t>(r.index)];
                auto& sub = subCache_[static_cast<size_t>(r.index)];
                if (title.empty()) title = ellipsize(s.displayTitle(), 0.5f, 250.0f);
                if (sub.empty()) sub = ellipsize(s.displayArtist() + "  \xC2\xB7  " + s.meta.creator, 0.4f, 250.0f);
                text(title, x + 12, top + 4, 0.5f, isOpen ? theme::text : Rgba(0.85f, 0.86f, 0.9f));
                text(sub, x + 12, top + 21, 0.4f, isOpen ? accent : theme::textDim);
                // Difficulty dots for closed sets.
                if (!isOpen) {
                    int n = 0;
                    while (r.index + n < static_cast<int>(songs.size()) && songs[static_cast<size_t>(r.index + n)].folder == s.folder) ++n;
                    for (int k = 0; k < std::min(n, 8); ++k)
                        circle(x + w - 10 - k * 9, top + 9, 3, diffColor(n - 1 - k, n).fade(0.9f));
                }
            } else {
                bool sel = r.index == ctx.selected;
                float x = 26.0f + curve + xin, w = kBottomWidth - x - 4.0f;
                int rank = 0;
                float wgt = diffWeight(s.meta);
                for (float ow : openWeights) rank += ow < wgt;
                Rgba dc = diffColor(rank, static_cast<int>(openWeights.size()));
                roundRect(x, top, w, kDiffH, 6, sel ? Rgba::hex(0x3a3d52, 0.97f) : Rgba::hex(0x22232e, 0.9f));
                if (sel) roundRect(x, top + kDiffH - 2, w, 2, 1, dc);
                circle(x + 12, top + kDiffH / 2, 5, dc);
                text(ellipsize(s.meta.version, 0.45f, 150.0f), x + 24, top + 5, 0.45f, sel ? theme::text : theme::textDim);
                std::snprintf(buf, sizeof(buf), "AR%.1f OD%.1f", s.meta.ar(), static_cast<double>(s.meta.overallDifficulty));
                text(buf, x + w - 8, top + 7, 0.36f, sel ? theme::text : theme::textDim, Align::Right);
            }
        }
        // Scroll position.
        if (total > kCarouselBottom) {
            float h = std::max(12.0f, kCarouselBottom * kCarouselBottom / (total + 40.0f));
            float y = clamp01(scroll_ / std::max(1.0f, total - kCarouselBottom + 40.0f)) * (kCarouselBottom - h);
            roundRect(kBottomWidth - 3, y, 2, h, 1, Rgba(1, 1, 1, 0.25f));
        }
    } else {
        textCentered(ctx.message.empty() ? "Nothing to play yet" : ellipsize(ctx.message, 0.4f, 300.0f), 160, 100, 0.45f,
                     ctx.message.empty() ? theme::textDim : theme::miss);
    }

    // Search and sort bar over the top of the carousel.
    rect(0, 0, 320, kSearchBarH, Rgba::hex(0x101117, 0.9f));
    if (search_.empty()) {
        text("Y: search", 8, 4, 0.42f, theme::textDim);
    } else {
        int count = 0;
        for (uint8_t v : shown_) count += v;
        char found[24];
        std::snprintf(found, sizeof(found), "  (%d)", count);
        text(ellipsize("search: " + search_, 0.42f, 120) + found, 8, 4, 0.42f, theme::accentAlt);
        roundRect(kClearChipX, 3, 56, 16, 8, theme::surfaceHigh);
        textCentered("B: clear", kClearChipX + 28, 11, 0.4f, theme::text);
    }
    roundRect(232, 3, 84, 16, 8, theme::surface);
    textCentered(std::string("sort: ") + kSortNames[std::clamp(ctx.settings.songSort, 0, kSortCount - 1)], 274, 11,
                 0.4f, theme::text);

    // Footer, like lazer's: Mods, Random, Multi, Get (beatmap listing), Options, and Play.
    rect(0, kCarouselBottom, kBottomWidth, kScreenHeight - kCarouselBottom, Rgba(0, 0, 0, 0.75f));
    rect(0, kCarouselBottom, kBottomWidth, 1, Rgba(1, 1, 1, 0.08f));
    if (mods.empty()) {
        button(kModsButton, "Mods (X)", Rgba::hex(0x2e3040), theme::text, 0.4f);
    } else {
        const Box& b = kModsButton;
        skewRect(b.x + 2, b.y, b.w - 4, b.h, 4.0f, Rgba::hex(0x3a3d52));
        int n = 0;
        for (int i = 0; i < static_cast<int>(core::Mod::Count); ++i) n += mods.has(static_cast<core::Mod>(i));
        float scale = std::min(0.8f, (b.w - 10.0f) / (n * 32.0f));
        drawModTags(mods, b.x + 6, b.y + b.h / 2 - 8.0f * scale, scale);
    }
    button(kRandomButton, "Random", Rgba::hex(0x2e3040), theme::text, 0.36f);
    button(kMultiButton, ctx.multiPick ? "Room" : "Multi", Rgba::hex(0x2e3040), theme::text, 0.36f);
    button(kGetButton, "Get", Rgba::hex(0x2e3040), ctx.multiPick ? theme::textDim : theme::text, 0.36f);
    button(kOptionsButton, "Options", Rgba::hex(0x2e3040), ctx.multiPick ? theme::textDim : theme::text, 0.36f);
    button(kPlayButton, ctx.multiPick ? "Pick (A)" : "Play (A)", songs.empty() ? theme::surface : theme::accent,
           songs.empty() ? theme::textDim : theme::background, 0.5f);

    if (!ctx.audioOk) text("No sound: dump DSP firmware to sdmc:/3ds/dspfirm.cdc", 8, 190, 0.36f, theme::meh);
    else if (!ctx.message.empty() && !songs.empty()) text(ellipsize(ctx.message, 0.36f, 300.0f), 8, 190, 0.36f, theme::miss);

    modSelect_.draw(mods);
}

} // namespace ui
