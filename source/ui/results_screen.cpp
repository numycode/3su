#include <algorithm>
#include <cmath>
#include <cstdio>

#include "gfx.hpp"
#include "mod_select.hpp"
#include "background.hpp"
#include "screens.hpp"

namespace ui {
namespace {

Rgba rankColor(core::Rank r) {
    switch (r) {
    case core::Rank::SS: return Rgba::hex(0xffe27a);
    case core::Rank::S: return Rgba::hex(0xffc94d);
    case core::Rank::A: return theme::ok;
    case core::Rank::B: return theme::great;
    case core::Rank::C: return Rgba::hex(0xb58cff);
    case core::Rank::D: return theme::miss;
    default: return theme::textDim;
    }
}

const float kButtonY = 196.0f;

} // namespace

ScreenId ResultsScreen::update(AppContext&, const FrameInput& in) {
    if (in.down & (KEY_B | KEY_START)) return ScreenId::SongSelect;
    if (in.down & KEY_X) return ScreenId::Play;
    if (in.down & KEY_A) return ScreenId::SongSelect;
    if (in.touch.down && in.touch.y >= kButtonY && in.touch.y <= kButtonY + 36) {
        if (in.touch.x >= 12 && in.touch.x < 156) return ScreenId::Play;
        if (in.touch.x >= 164 && in.touch.x <= 308) return ScreenId::SongSelect;
    }
    return ScreenId::Results;
}

void ResultsScreen::draw(AppContext& ctx) {
    const PlayResult& r = ctx.lastResult;
    const core::ScoreState& s = r.score;
    const auto& songs = ctx.library.songs;
    const platform::SongEntry* song =
        songs.empty() ? nullptr : &songs[static_cast<size_t>(std::clamp(ctx.selected, 0, static_cast<int>(songs.size()) - 1))];

    beginTop(theme::background);
    rectGradientV(0, 0, kTopWidth, kScreenHeight, theme::backgroundTop, theme::background);
    backgrounds().drawTop(0.65f);
    if (song) {
        text(ellipsize(song->displayTitle(), 0.6f, 376.0f), 12, 8, 0.6f, theme::text);
        text(ellipsize(song->displayArtist() + "  [" + song->meta.version + "]", 0.45f, 376.0f), 12, 30, 0.45f,
             theme::textDim);
    }

    core::Rank rank = r.failed ? core::Rank::F : s.rank();
    Rgba rc = rankColor(rank);
    // ModHidden.AdjustRank: SS and S become their silver variants.
    if (r.mods.has(core::Mod::Hidden) && (rank == core::Rank::SS || rank == core::Rank::S))
        rc = rank == core::Rank::SS ? Rgba::hex(0xe8ecf2) : Rgba::hex(0xc0c6d0);
    circle(90, 136, 62, rc.withAlpha(0.18f));
    ring(90, 136, 62, 5, rc, 48);
    textCentered(core::rankName(rank), 90, 136, 1.9f, rc);

    text(formatScore(s.score), 380, 66, 1.15f, theme::text, Align::Right);
    text("accuracy", 180, 116, 0.45f, theme::textDim);
    text(formatPercent(s.accuracy), 380, 110, 0.7f, theme::text, Align::Right);
    text("max combo", 180, 146, 0.45f, theme::textDim);
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%dx / %dx", s.maxCombo, r.maxComboPossible);
    text(buf, 380, 140, 0.7f, theme::text, Align::Right);

    float tx = 180.0f;
    if (r.failed) {
        roundRect(tx, 180, 60, 20, 5, theme::miss);
        textCentered("FAILED", tx + 30, 190, 0.45f, theme::background);
        tx += 66.0f;
    }
    drawModTags(r.mods, tx, 182.0f, 1.1f);

    // ---- Bottom screen ----
    beginBottom(theme::background);
    backgrounds().drawBottom(0.85f);
    const struct {
        const char* name;
        int count;
        Rgba color;
    } rows[] = {{"Great", s.great, theme::great}, {"Ok", s.ok, theme::ok}, {"Meh", s.meh, theme::meh}, {"Miss", s.miss, theme::miss}};
    for (int i = 0; i < 4; ++i) {
        float x = 12.0f + (i % 2) * 152.0f;
        float y = 10.0f + (i / 2) * 50.0f;
        roundRect(x, y, 144, 42, 8, theme::surface);
        rect(x, y + 8, 4, 26, rows[i].color);
        text(rows[i].name, x + 14, y + 12, 0.5f, rows[i].color);
        std::snprintf(buf, sizeof(buf), "%d", rows[i].count);
        text(buf, x + 134, y + 9, 0.7f, theme::text, Align::Right);
    }

    // Timing stats.
    double mean = 0.0, var = 0.0;
    if (!r.hitOffsets.empty()) {
        for (double o : r.hitOffsets) mean += o;
        mean /= static_cast<double>(r.hitOffsets.size());
        for (double o : r.hitOffsets) var += (o - mean) * (o - mean);
        var /= static_cast<double>(r.hitOffsets.size());
    }
    roundRect(12, 112, 296, 72, 8, theme::surface);
    text("average hit error", 24, 120, 0.45f, theme::textDim);
    std::snprintf(buf, sizeof(buf), "%+.1f ms %s", mean, mean < -1 ? "(early)" : mean > 1 ? "(late)" : "");
    text(buf, 296, 118, 0.5f, theme::text, Align::Right);
    text("unstable rate", 24, 140, 0.45f, theme::textDim);
    std::snprintf(buf, sizeof(buf), "%.1f", std::sqrt(var) * 10.0);
    text(buf, 296, 138, 0.5f, theme::text, Align::Right);
    text("slider ticks / ends", 24, 160, 0.45f, theme::textDim);
    std::snprintf(buf, sizeof(buf), "%d/%d  %d/%d", s.largeTickHit, s.largeTickHit + s.largeTickMiss, s.sliderTailHit,
                  s.sliderTailHit + s.sliderTailMiss);
    text(buf, 296, 158, 0.5f, theme::text, Align::Right);

    roundRect(12, kButtonY, 144, 36, 10, theme::surfaceHigh);
    textCentered("Retry (X)", 84, kButtonY + 18, 0.55f, theme::text);
    roundRect(164, kButtonY, 144, 36, 10, theme::accent);
    textCentered("Back (B)", 236, kButtonY + 18, 0.55f, theme::background);
}

} // namespace ui
