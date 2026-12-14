// Beatmap listing, after lazer's beatmap listing overlay: search Mino
// (catboy.best, a community mirror), hear a preview, and download sets
// without video into the songs folder. They are imported on the way back to
// song select. Nothing here talks to official osu! servers.

#include <sys/stat.h>
#include <dirent.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "background.hpp"
#include "gfx.hpp"
#include "net.hpp"
#include "screens.hpp"
#include "sfx.hpp"

namespace ui {
namespace {

struct Box {
    float x, y, w, h;
    bool contains(float px, float py) const { return px >= x && px <= x + w && py >= y && py <= y + h; }
};

void button(const Box& b, const char* label, Rgba fill, Rgba fg, float textScale = 0.42f) {
    skewRect(b.x + 2, b.y, b.w - 4, b.h, 4.0f, fill);
    textCentered(label, b.x + b.w / 2 + 2, b.y + b.h / 2, textScale, fg);
}

constexpr float kFooterY = 204.0f, kListTop = 26.0f, kRowH = 30.0f;
const Box kStatusChip{140, 3, 84, 18};
const Box kSortChip{228, 3, 86, 18};
const Box kSearchButton{4, 208, 76, 28};
const Box kPreviewButton{82, 208, 76, 28};
const Box kGetButton{160, 208, 80, 28};
const Box kBackButton{242, 208, 74, 28};

constexpr size_t kMaxSearchBytes = 4u << 20;
constexpr size_t kMaxSetBytes = 400u << 20;
constexpr size_t kMaxPreviewBytes = 4u << 20;
const char* const kCacheDir = "sdmc:/3ds/3su/cache";

double msSince(u64 tick) { return static_cast<double>(svcGetSystemTick() - tick) / CPU_TICKS_PER_MSEC; }

void clearCache() {
    DIR* d = opendir(kCacheDir);
    if (!d) return;
    while (dirent* e = readdir(d)) {
        std::string n = e->d_name;
        if (n == "." || n == "..") continue;
        std::remove((std::string(kCacheDir) + "/" + n).c_str());
    }
    closedir(d);
}

// Lazer's star rating spectrum and status colours (OsuColour.cs, commit 6de0188).
Rgba starColour(double stars) {
    static const struct { float at; unsigned hex; } kSpectrum[] = {
        {0.1f, 0xaaaaaa}, {0.1f, 0x4290fb}, {1.25f, 0x4fc0ff}, {2.0f, 0x4fffd5}, {2.5f, 0x7cff4f}, {3.3f, 0xf6f05c},
        {4.2f, 0xff8068}, {4.9f, 0xff4e6f}, {5.8f, 0xc645b8}, {6.7f, 0x6563de}, {7.7f, 0x18158e}, {9.0f, 0x000000}};
    float s = std::round(static_cast<float>(stars) * 100.0f) / 100.0f;
    if (s < kSpectrum[0].at) return Rgba::hex(kSpectrum[0].hex);
    for (size_t i = 1; i < std::size(kSpectrum); ++i)
        if (s < kSpectrum[i].at) {
            float t = (s - kSpectrum[i - 1].at) / (kSpectrum[i].at - kSpectrum[i - 1].at);
            return mix(Rgba::hex(kSpectrum[i - 1].hex), Rgba::hex(kSpectrum[i].hex), t);
        }
    return Rgba::hex(0x000000);
}

Rgba starTextColour(double stars) { return stars < 6.5 ? Rgba(0, 0, 0, 0.75f) : Rgba::hex(0xffd966); }

Rgba statusColour(const std::string& s) {
    if (s == "ranked" || s == "approved") return Rgba::hex(0xb3ff66);
    if (s == "loved") return Rgba::hex(0xff66ab);
    if (s == "qualified") return Rgba::hex(0x66ccff);
    if (s == "pending") return Rgba::hex(0xffd966);
    if (s == "wip") return Rgba::hex(0xff9966);
    return Rgba::hex(0x555555); // graveyard and unknown
}

// A small status pill, right-aligned at x; returns its left edge.
float statusPill(const std::string& status, float right, float y, float scale) {
    std::string label = status.empty() ? "unknown" : status;
    float w = textWidth(label, scale) + 8;
    roundRect(right - w, y, w, textHeight(scale) + 5, 3, statusColour(status));
    text(label, right - 4, y + 1, scale, status == "graveyard" || status.empty() ? theme::text : theme::background,
         Align::Right);
    return right - w;
}

// "1.2M", "34.5K", "812".
std::string shortCount(long long n) {
    char buf[24];
    if (n >= 1000000) std::snprintf(buf, sizeof(buf), "%.1fM", n / 1e6);
    else if (n >= 1000) std::snprintf(buf, sizeof(buf), "%.1fK", n / 1e3);
    else std::snprintf(buf, sizeof(buf), "%lld", n);
    return buf;
}

std::string formatLength(int sec) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%d:%02d", sec / 60, sec % 60);
    return buf;
}

} // namespace

void BrowseScreen::enter(AppContext& ctx) {
    mkdir(kCacheDir, 0777);
    clearCache();
    message_.clear();
    downloaded_.clear();
    downloading_ = -1;
    mediaFor_ = -1;
    media_ = Media::None;
    scroll_ = 0.0f;
    ctx.music.close();
    backgrounds().show("");
    if (sets_.empty()) search(query_, false);
    else select(ctx, cursor_);
}

void BrowseScreen::leave(AppContext& ctx) {
    searchJob_.cancel();
    mediaJob_.cancel();
    downloadJob_.cancel(); // its ".part" file is removed
    while (searchJob_.running() || mediaJob_.running() || downloadJob_.running()) svcSleepThread(10 * 1000 * 1000);
    searchJob_.takeFinished();
    mediaJob_.takeFinished();
    downloadJob_.takeFinished();
    ctx.music.close();
    clearCache();
    if (!downloaded_.empty()) ctx.importPending = true;
}

void BrowseScreen::search(const std::string& query, bool more) {
    if (searchJob_.running()) return;
    std::string error;
    // By pages asked, not sets kept: sets without standard maps are dropped.
    int offset = more ? pagesAsked_ * core::listing::kPageSize : 0;
    if (!searchJob_.start(core::listing::searchUrl(query, offset, status_, sort_), "", kMaxSearchBytes, &error)) {
        message_ = error;
        return;
    }
    searchMore_ = more;
    if (!more) pagesAsked_ = 0;
    ++pagesAsked_;
}

bool BrowseScreen::inLibrary(const AppContext& ctx, int setId) const {
    const std::string prefix = "/" + std::to_string(setId) + " ";
    for (const auto& s : ctx.library.songs)
        if (s.folder.find(prefix) != std::string::npos) return true;
    return std::find(downloaded_.begin(), downloaded_.end(), setId) != downloaded_.end();
}

void BrowseScreen::select(AppContext& ctx, int index) {
    if (sets_.empty()) return;
    index = std::clamp(index, 0, static_cast<int>(sets_.size()) - 1);
    if (index != cursor_) platform::Sfx::get().play("menu-hover");
    cursor_ = index;
    selectTick_ = svcGetSystemTick();
    // The preview waits until the selection settles, so scrolling does not
    // start a download for every row.
    mediaJob_.cancel();
    mediaFor_ = sets_[static_cast<size_t>(index)].maps.back().id;
    media_ = Media::None;
    ctx.music.close();
}

void BrowseScreen::startMedia(AppContext& ctx) {
    if (mediaFor_ < 0 || mediaJob_.running()) return;
    std::string error;
    if (media_ == Media::None) {
        media_ = Media::Background;
        std::string path = std::string(kCacheDir) + "/bg" + std::to_string(mediaFor_) + ".img";
        if (!mediaJob_.start(core::listing::previewBackgroundUrl(mediaFor_), path, kMaxPreviewBytes, &error))
            mediaFor_ = -1;
    } else if (media_ == Media::Background && previewOn_ && ctx.audioOk) {
        media_ = Media::Audio;
        std::string path = std::string(kCacheDir) + "/preview" + std::to_string(mediaFor_) + ".mp3";
        if (!mediaJob_.start(core::listing::previewAudioUrl(mediaFor_), path, kMaxPreviewBytes, &error))
            mediaFor_ = -1;
    }
}

ScreenId BrowseScreen::update(AppContext& ctx, const FrameInput& in) {
    auto& sfx = platform::Sfx::get();

    // Finished requests.
    if (searchJob_.takeFinished()) {
        std::vector<core::listing::RemoteSet> found;
        if (!searchJob_.ok()) {
            message_ = "Search failed: " + searchJob_.error();
        } else if (!core::listing::parseSearch(searchJob_.body(), found)) {
            message_ = "The mirror sent something 3su does not understand.";
        } else {
            endReached_ = found.empty();
            if (searchMore_) {
                for (auto& s : found)
                    if (std::none_of(sets_.begin(), sets_.end(), [&](const auto& o) { return o.id == s.id; }))
                        sets_.push_back(std::move(s));
            } else {
                sets_ = std::move(found);
                cursor_ = 0;
                scroll_ = 0.0f;
                if (sets_.empty()) message_ = "Nothing found.";
                else select(ctx, 0);
            }
        }
    }
    if (downloadJob_.takeFinished()) {
        if (downloadJob_.ok()) {
            downloaded_.push_back(downloading_);
            message_.clear();
            sfx.play("menu-confirm");
        } else {
            message_ = "Download failed: " + downloadJob_.error();
            sfx.play("menu-back");
        }
        downloading_ = -1;
    }
    if (mediaJob_.takeFinished() && mediaFor_ >= 0) {
        if (media_ == Media::Background) {
            std::string path = std::string(kCacheDir) + "/bg" + std::to_string(mediaFor_) + ".img";
            if (mediaJob_.ok()) backgrounds().show(path);
        } else if (media_ == Media::Audio && mediaJob_.ok()) {
            std::string path = std::string(kCacheDir) + "/preview" + std::to_string(mediaFor_) + ".mp3";
            std::string err;
            if (ctx.music.open(path, &err)) {
                ctx.music.setVolume(ctx.settings.musicVolume * 0.7f);
                ctx.music.setRate(1.0);
                ctx.music.setTempo(1.0);
                ctx.music.play(0.0);
            }
        }
        if (media_ == Media::Audio || !mediaJob_.ok()) mediaFor_ = -1; // done (or no preview for this one)
    }
    if (mediaFor_ >= 0 && msSince(selectTick_) > 400.0) startMedia(ctx);

    // Input.
    const int n = static_cast<int>(sets_.size());
    bool doSearch = (in.down & KEY_Y) != 0, get = (in.down & KEY_A) != 0, back = (in.down & KEY_B) != 0;
    bool preview = (in.down & KEY_X) != 0;
    bool nextStatus = (in.down & KEY_L) != 0, nextSort = (in.down & KEY_R) != 0;
    if (n > 0) {
        if (in.repeat & kMenuUp) select(ctx, cursor_ - 1);
        if (in.repeat & kMenuDown) select(ctx, cursor_ + 1);
        if (in.repeat & kMenuLeft) select(ctx, cursor_ - 5);
        if (in.repeat & kMenuRight) select(ctx, cursor_ + 5);
    }
    if (in.touch.down) {
        float tx = in.touch.x, ty = in.touch.y;
        if (kStatusChip.contains(tx, ty)) nextStatus = true;
        else if (kSortChip.contains(tx, ty)) nextSort = true;
        else if (kSearchButton.contains(tx, ty)) doSearch = true;
        else if (kPreviewButton.contains(tx, ty)) preview = true;
        else if (kGetButton.contains(tx, ty)) get = true;
        else if (kBackButton.contains(tx, ty)) back = true;
        else if (ty >= kListTop && ty < kFooterY) {
            int row = static_cast<int>((ty - kListTop + scroll_) / kRowH);
            if (row >= 0 && row < n) {
                if (row == cursor_) get = true;
                else select(ctx, row);
            }
        }
    }

    if (back) {
        if (downloadJob_.running()) {
            downloadJob_.cancel(); // first B stops the download
            return ScreenId::Browse;
        }
        leave(ctx);
        return ScreenId::SongSelect;
    }
    bool restart = false;
    if (doSearch) {
        std::string q;
        if (askText("Search beatmaps (title, artist, mapper)", query_, 100, q, false)) {
            query_ = q;
            restart = true;
        }
    }
    if (nextStatus) {
        using core::listing::StatusFilter;
        status_ = static_cast<StatusFilter>((static_cast<int>(status_) + 1) % static_cast<int>(StatusFilter::Count));
        restart = true;
    }
    if (nextSort) {
        using core::listing::SortOrder;
        sort_ = static_cast<SortOrder>((static_cast<int>(sort_) + 1) % static_cast<int>(SortOrder::Count));
        restart = true;
    }
    if (restart) {
        searchJob_.cancel();
        while (searchJob_.running()) svcSleepThread(5 * 1000 * 1000);
        searchJob_.takeFinished();
        message_.clear();
        search(query_, false);
        sfx.play("menu-select");
    }
    if (preview) {
        previewOn_ = !previewOn_;
        if (!previewOn_) ctx.music.close();
        else select(ctx, cursor_);
        sfx.play("menu-select");
    }
    if (get && n > 0 && !downloadJob_.running()) {
        const auto& set = sets_[static_cast<size_t>(cursor_)];
        if (inLibrary(ctx, set.id)) {
            message_ = "Already in your library.";
        } else {
            std::string error;
            std::string path = std::string(platform::kSongsDir) + "/" + core::listing::archiveName(set);
            if (downloadJob_.start(core::listing::downloadUrl(set.id), path, kMaxSetBytes, &error)) {
                downloading_ = set.id;
                message_.clear();
                sfx.play("menu-select");
            } else {
                message_ = error;
            }
        }
    }
    // Near the end of the list: fetch the next page.
    if (n > 0 && cursor_ >= n - 3 && !endReached_ && !searchJob_.running()) search(query_, true);

    // Keep the cursor on screen.
    float target = cursor_ * kRowH - (kFooterY - kListTop) / 2 + kRowH / 2;
    target = std::clamp(target, 0.0f, std::max(0.0f, n * kRowH - (kFooterY - kListTop)));
    scroll_ += (target - scroll_) * 0.3f;
    return ScreenId::Browse;
}

void BrowseScreen::draw(AppContext& ctx) {
    const double t = static_cast<double>(svcGetSystemTick()) / CPU_TICKS_PER_MSEC;

    // ---- Top: the selected set ----
    beginTop(theme::background);
    rectGradientV(0, 0, kTopWidth, kScreenHeight, theme::backgroundTop, theme::background);
    backgrounds().drawTop(0.55f);
    rect(0, 0, kTopWidth, 26, Rgba::hex(0x101117, 0.92f));
    text("3su", 10, 3, 0.62f, theme::accent);
    text("browse", 46, 7, 0.45f, theme::textDim);
    text("beatmaps from Mino (catboy.best)", kTopWidth - 10, 7, 0.4f, theme::textDim, Align::Right);

    if (!sets_.empty()) {
        const auto& s = sets_[static_cast<size_t>(cursor_)];
        roundRect(10, 34, kTopWidth - 20, 64, 8, Rgba(0, 0, 0, 0.6f));
        text(ellipsize(s.title, 0.62f, 290), 20, 38, 0.62f, theme::text);
        text(ellipsize(s.artist, 0.46f, 370), 20, 60, 0.46f, theme::textDim);
        char buf[128];
        statusPill(s.status, kTopWidth - 18, 40, 0.4f);
        std::snprintf(buf, sizeof(buf), "mapped by %s   %s plays   %s favs   %.0f bpm   %s", s.creator.c_str(),
                      shortCount(s.playCount).c_str(), shortCount(s.favourites).c_str(), s.bpm,
                      formatLength(s.lengthSec).c_str());
        text(ellipsize(buf, 0.4f, 370), 20, 78, 0.4f, theme::textDim);
        float y = 104;
        for (size_t i = 0; i < s.maps.size() && i < 6; ++i) {
            const auto& m = s.maps[i];
            roundRect(10, y, kTopWidth - 20, 17, 5, Rgba(0, 0, 0, 0.55f));
            // Star rating pill, coloured like lazer's.
            std::snprintf(buf, sizeof(buf), "%.2f*", m.stars);
            roundRect(14, y + 2, 50, 13, 6, starColour(m.stars));
            textCentered(buf, 39, y + 8.5f, 0.38f, starTextColour(m.stars));
            text(ellipsize(m.version, 0.4f, 300), 70, y + 1, 0.4f, theme::text);
            y += 19;
        }
        if (s.maps.size() > 6) {
            std::snprintf(buf, sizeof(buf), "+%d more", static_cast<int>(s.maps.size() - 6));
            text(buf, 18, y + 1, 0.38f, theme::textDim);
        }
    } else if (searchJob_.running()) {
        textCentered("Searching", 200, 110, 0.6f, theme::text);
    } else {
        textCentered("Find beatmaps to play", 200, 90, 0.7f, theme::text);
        textCentered("Y: search    A: download    X: preview on/off", 200, 120, 0.45f, theme::textDim);
        textCentered("L: status filter    R: sort", 200, 140, 0.45f, theme::textDim);
    }
    if (downloading_ >= 0) {
        uint64_t got = downloadJob_.bytes(), total = downloadJob_.total();
        roundRect(10, 196, kTopWidth - 20, 34, 6, Rgba(0, 0, 0, 0.75f));
        char buf[80];
        if (total > 0) std::snprintf(buf, sizeof(buf), "Downloading  %.1f / %.1f MB", got / 1048576.0, total / 1048576.0);
        else std::snprintf(buf, sizeof(buf), "Downloading  %.1f MB", got / 1048576.0);
        text(buf, 20, 199, 0.42f, theme::text);
        text("B: stop", kTopWidth - 20, 199, 0.4f, theme::textDim, Align::Right);
        roundRect(20, 218, kTopWidth - 40, 6, 3, theme::surfaceHigh);
        if (total > 0) {
            float w = (kTopWidth - 40) * static_cast<float>(std::min(1.0, static_cast<double>(got) / total));
            if (w > 6) roundRect(20, 218, w, 6, 3, theme::accent);
        } else {
            float phase = static_cast<float>(std::fmod(t / 1000.0, 1.0));
            rect(20 + (kTopWidth - 60) * phase, 218, 20, 6, theme::accent);
        }
    } else if (!message_.empty()) {
        roundRect(10, 204, kTopWidth - 20, 24, 6, theme::miss.withAlpha(0.3f));
        textCentered(ellipsize(message_, 0.42f, kTopWidth - 30), 200, 216, 0.42f, theme::text);
    }

    // ---- Bottom: results ----
    beginBottom(theme::background);
    for (size_t i = 0; i < sets_.size(); ++i) {
        float y = kListTop + static_cast<float>(i) * kRowH - scroll_;
        if (y + kRowH < kListTop || y > kFooterY) continue;
        const auto& s = sets_[i];
        bool sel = static_cast<int>(i) == cursor_;
        roundRect(6, y, 308, kRowH - 2, 6, sel ? theme::surfaceHigh : theme::surface);
        if (sel) rect(6, y + 5, 3, kRowH - 12, theme::accent);
        text(ellipsize(s.title, 0.45f, 190), 16, y + 2, 0.45f, theme::text);
        text(ellipsize(s.artist + " // " + s.creator, 0.36f, 190), 16, y + 15, 0.36f, theme::textDim);
        // Right side, like lazer's cards: status and plays, then a dot per difficulty in its star colour.
        const char* tag = nullptr;
        Rgba tagColor = theme::textDim;
        if (s.id == downloading_) tag = "downloading";
        else if (inLibrary(ctx, s.id)) { tag = "in library"; tagColor = theme::great; }
        float pillLeft = statusPill(s.status, 306, y + 2, 0.34f);
        if (tag) text(tag, pillLeft - 4, y + 2, 0.34f, tagColor, Align::Right);
        else text(shortCount(s.playCount) + " plays", pillLeft - 4, y + 2, 0.34f, theme::textDim, Align::Right);
        const size_t dots = std::min<size_t>(s.maps.size(), 14);
        for (size_t d = 0; d < dots; ++d)
            circle(306 - 3 - static_cast<float>(dots - 1 - d) * 7, y + 21, 2.8f, starColour(s.maps[d].stars));
        if (s.maps.size() > dots) text("+", 306 - 3 - dots * 7.0f, y + 15, 0.34f, theme::textDim, Align::Right);
    }
    rect(0, 0, kBottomWidth, kListTop - 2, theme::background); // rows scroll under the header
    text(query_.empty() ? std::string("All beatmaps") : ellipsize("\"" + query_ + "\"", 0.45f, 112), 10, 5, 0.45f,
         theme::accent);
    roundRect(kStatusChip.x, kStatusChip.y, kStatusChip.w, kStatusChip.h, 9, theme::surfaceHigh);
    textCentered(std::string("L: ") + core::listing::statusFilterName(status_), kStatusChip.x + kStatusChip.w / 2,
                 kStatusChip.y + kStatusChip.h / 2, 0.36f, theme::text);
    roundRect(kSortChip.x, kSortChip.y, kSortChip.w, kSortChip.h, 9, theme::surfaceHigh);
    textCentered(std::string("R: ") + core::listing::sortOrderName(sort_), kSortChip.x + kSortChip.w / 2,
                 kSortChip.y + kSortChip.h / 2, 0.36f, theme::text);
    if (searchJob_.running()) {
        float a = static_cast<float>(std::fmod(t / 1000.0, 1.0)) * 6.2832f;
        arc(130, 12, 6, 2, a, 4.2f, theme::accent, 16);
    }
    rect(0, kFooterY, kBottomWidth, kScreenHeight - kFooterY, Rgba(0, 0, 0, 0.8f));
    button(kSearchButton, "Search (Y)", theme::surfaceHigh, theme::text);
    button(kPreviewButton, previewOn_ ? "Sound (X)" : "Muted (X)", theme::surfaceHigh,
           previewOn_ ? theme::text : theme::textDim);
    bool canGet = !sets_.empty() && downloading_ < 0;
    button(kGetButton, "Get (A)", canGet ? theme::accent : theme::surface, canGet ? theme::background : theme::textDim);
    button(kBackButton, "Back (B)", theme::surfaceHigh, theme::text);
}

} // namespace ui
