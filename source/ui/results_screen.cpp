// Results, after lazer's ranking screen: an accuracy ring that fills up over
// the rank ranges, the rank popping in once it is full, a rolling score, the
// judgement counts and a hit timing distribution graph.

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "background.hpp"
#include "gfx.hpp"
#include "mod_select.hpp"
#include "screens.hpp"
#include "sfx.hpp"

namespace ui {
namespace {

constexpr float kPi = 3.14159265358979f;
constexpr float kButtonY = 200.0f;
constexpr double kFillMs = 1300.0; // accuracy ring fill time

Rgba rankColor(core::Rank r) {
    switch (r) {
    case core::Rank::SS: return Rgba::hex(0xffe27a);
    case core::Rank::S: return Rgba::hex(0xffc94d);
    case core::Rank::A: return Rgba::hex(0x88da20);
    case core::Rank::B: return Rgba::hex(0x55aaff);
    case core::Rank::C: return Rgba::hex(0xb58cff);
    case core::Rank::D: return Rgba::hex(0xff5a5a);
    default: return theme::textDim;
    }
}

double msSince(u64 tick) { return (svcGetSystemTick() - tick) / static_cast<double>(CPU_TICKS_PER_MSEC); }

} // namespace

void ResultsScreen::enter(AppContext& ctx) {
    enterTick_ = svcGetSystemTick();
    rankSound_ = false;
    // Keep the best play on each map (not autoplay, not failed).
    const PlayResult& r = ctx.lastResult;
    newBest_ = false;
    if (!r.autoplay && !r.failed && ctx.selected >= 0 &&
        ctx.selected < static_cast<int>(ctx.library.songs.size())) {
        const auto& song = ctx.library.songs[static_cast<size_t>(ctx.selected)];
        newBest_ = ctx.records.submit(platform::recordKey(song), r.score.score,
                                      static_cast<int>(std::lround(r.score.accuracy * 10000)), r.score.maxCombo,
                                      core::rankName(r.score.rank()), r.mods.bits());
        if (newBest_) platform::saveRecords(ctx.records);
    }
}

ScreenId ResultsScreen::update(AppContext& ctx, const FrameInput& in) {
    // The first press only skips the animation.
    if (msSince(enterTick_) < kFillMs && (in.down & (KEY_A | KEY_B | KEY_X | KEY_START) || in.touch.down)) {
        enterTick_ -= static_cast<u64>(kFillMs * CPU_TICKS_PER_MSEC);
        return ScreenId::Results;
    }
    if (ctx.multiPlay.active) {
        // A multiplayer round: one way out, back to the room.
        bool room = (in.down & (KEY_A | KEY_B | KEY_START)) ||
                    (in.touch.down && in.touch.y >= kButtonY && in.touch.y <= kButtonY + 32);
        if (room || !(ctx.multi && ctx.multi->inRoom())) {
            ctx.multiPlay.active = false;
            return ctx.multi && ctx.multi->inRoom() ? ScreenId::Lobby : ScreenId::SongSelect;
        }
        return ScreenId::Results;
    }
    if (in.down & (KEY_B | KEY_START | KEY_A)) return ScreenId::SongSelect;
    if (in.down & KEY_X) return ScreenId::Play;
    if (in.touch.down && in.touch.y >= kButtonY && in.touch.y <= kButtonY + 32) {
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
    const double t = msSince(enterTick_);
    const float fill = easeOutQuint(static_cast<float>(t / kFillMs));
    char buf[64];

    // ---- Top: header, accuracy ring and rank, score ----
    beginTop(theme::background);
    rectGradientV(0, 0, kTopWidth, kScreenHeight, theme::backgroundTop, theme::background);
    backgrounds().drawTop(0.72f);
    {
        float e = easeOutCubic(static_cast<float>(t / 400.0));
        skewRect(-12, 0, 360 * e + 12, 44, 8.0f, Rgba(0, 0, 0, 0.45f));
        if (song) {
            text(ellipsize(song->displayTitle(), 0.6f, 330.0f), 12, 4, 0.6f, theme::text.fade(e));
            text(ellipsize(song->displayArtist() + "  [" + song->meta.version + "]  " + song->meta.creator, 0.42f, 330.0f),
                 12, 25, 0.42f, theme::textDim.fade(e));
        }
    }

    core::Rank rank = r.failed ? core::Rank::F : s.rank();
    Rgba rc = rankColor(rank);
    // ModHidden.AdjustRank: SS and S become their silver variants.
    if (r.mods.has(core::Mod::Hidden) && (rank == core::Rank::SS || rank == core::Rank::S))
        rc = rank == core::Rank::SS ? Rgba::hex(0xe8ecf2) : Rgba::hex(0xc0c6d0);

    const float cx = 100.0f, cy = 142.0f, radius = 68.0f;
    circle(cx, cy, radius + 10, Rgba(0, 0, 0, 0.35f));
    // Outer ring: the rank ranges (D < 70% < C < 80% < B < 90% < A < 95% < S < 100% = SS).
    const struct {
        double from, to;
        core::Rank rank;
    } ranges[] = {{0.0, 0.7, core::Rank::D}, {0.7, 0.8, core::Rank::C}, {0.8, 0.9, core::Rank::B},
                  {0.9, 0.95, core::Rank::A}, {0.95, 0.999, core::Rank::S}, {0.999, 1.0, core::Rank::SS}};
    for (const auto& g : ranges) {
        float a0 = -kPi / 2 + 2 * kPi * static_cast<float>(g.from) + 0.02f;
        float sweep = 2 * kPi * static_cast<float>(g.to - g.from) - 0.04f;
        arc(cx, cy, radius + 7, 4, a0, std::max(0.01f, sweep), rankColor(g.rank).fade(0.8f), 64);
    }
    // Inner ring: accuracy, filling up.
    arc(cx, cy, radius, 12, -kPi / 2, 2 * kPi, Rgba(1, 1, 1, 0.08f), 64);
    float acc = static_cast<float>(s.accuracy) * fill;
    if (acc > 0.002f) arc(cx, cy, radius, 12, -kPi / 2, 2 * kPi * acc, Rgba(1, 1, 1, 0.92f), 64);
    // Rank: pops in once the ring is full.
    float rt = static_cast<float>((t - kFillMs) / 450.0);
    if (rt > 0.0f) {
        if (!rankSound_) {
            bool low = rank == core::Rank::D || rank == core::Rank::F;
            platform::Sfx::get().play(low ? "rank-fail" : "rank-pass");
            rankSound_ = true;
        }
        float sc = 0.6f + 1.4f * easeOutBack(rt) * 0.9f;
        circle(cx, cy, (radius - 16) * clamp01(rt * 2), rc.withAlpha(0.18f));
        textCentered(core::rankName(rank), cx, cy, sc, rc.fade(clamp01(rt * 2)));
    } else {
        std::snprintf(buf, sizeof(buf), "%.2f%%", acc * 100.0);
        textCentered(buf, cx, cy, 0.7f, theme::text);
    }

    // Right column: score (rolling), accuracy, combo, mods.
    long long shownScore = static_cast<long long>(static_cast<double>(s.score) * fill);
    text(formatScore(shownScore), 388, 66, 1.1f, theme::text, Align::Right);
    float e2 = easeOutCubic(static_cast<float>((t - 300.0) / 500.0));
    text("accuracy", 200, 116, 0.42f, theme::textDim.fade(e2));
    text(formatPercent(s.accuracy), 388, 110, 0.65f, theme::text.fade(e2), Align::Right);
    text("max combo", 200, 144, 0.42f, theme::textDim.fade(e2));
    std::snprintf(buf, sizeof(buf), "%dx / %dx", s.maxCombo, r.maxComboPossible);
    text(buf, 388, 138, 0.65f, (s.maxCombo == r.maxComboPossible && s.miss == 0 ? theme::meh : theme::text).fade(e2),
         Align::Right);
    float tx = 200.0f;
    if (r.failed) {
        roundRect(tx, 180, 60, 20, 5, theme::miss);
        textCentered("FAILED", tx + 30, 190, 0.45f, theme::background);
        tx += 66.0f;
    }
    if (r.autoplay) {
        roundRect(tx, 180, 64, 20, 5, Rgba::hex(0x66ccff));
        textCentered("AUTOPLAY", tx + 32, 190, 0.4f, theme::background);
        tx += 70.0f;
    }
    if (newBest_) {
        roundRect(tx, 180, 70, 20, 5, theme::meh);
        textCentered("NEW BEST", tx + 35, 190, 0.4f, theme::background);
        tx += 76.0f;
    }
    drawModTags(r.mods, tx, 182.0f, 1.0f);

    // ---- Bottom: judgements, timing distribution, buttons ----
    beginBottom(theme::background);
    backgrounds().drawBottom(0.85f);
    const struct {
        const char* name;
        int count;
        Rgba color;
    } rows[] = {{"great", s.great, theme::great}, {"ok", s.ok, theme::ok}, {"meh", s.meh, theme::meh}, {"miss", s.miss, theme::miss}};
    for (int i = 0; i < 4; ++i) {
        float e = easeOutQuint(static_cast<float>((t - 80.0 * i) / 500.0));
        float x = 8.0f + i * 77.0f, y = 6.0f + 10.0f * (1.0f - e);
        roundRect(x, y, 73, 40, 7, theme::surface.fade(0.9f * e));
        rect(x + 8, y + 36, 57, 2, rows[i].color.fade(e));
        textCentered(rows[i].name, x + 36.5f, y + 11, 0.42f, rows[i].color.fade(e));
        std::snprintf(buf, sizeof(buf), "%d", static_cast<int>(rows[i].count * fill + 0.5f));
        textCentered(buf, x + 36.5f, y + 26, 0.6f, theme::text.fade(e));
    }

    const bool multi = ctx.multiPlay.active && ctx.multi && ctx.multi->session();
    if (multi) {
        // The room's scoreboard in place of the timing graph.
        const core::net::Session* ses = ctx.multi->session();
        roundRect(8, 52, 304, 140, 8, theme::surface.fade(0.9f));
        text(ses->room().phase == core::net::Phase::Results ? "room results" : "waiting for the others", 16, 56,
             0.42f, theme::textDim);
        drawStandings(ses->room(), ses->selfId(), 14, 74, 292, 6, 1.0f);
        roundRect(88, kButtonY, 144, 32, 8, theme::accent);
        textCentered("Room (A)", 160, kButtonY + 16, 0.5f, theme::background);
        return;
    }

    // Hit timing distribution (lazer's HitEventTimingDistributionGraph).
    const float gx = 8, gy = 52, gw = 304, gh = 112;
    roundRect(gx, gy, gw, gh, 8, theme::surface.fade(0.9f));
    double mean = 0.0, var = 0.0;
    if (!r.hitOffsets.empty()) {
        for (double o : r.hitOffsets) mean += o;
        mean /= static_cast<double>(r.hitOffsets.size());
        for (double o : r.hitOffsets) var += (o - mean) * (o - mean);
        var /= static_cast<double>(r.hitOffsets.size());
    }
    text("timing", gx + 8, gy + 4, 0.42f, theme::textDim);
    std::snprintf(buf, sizeof(buf), "%+.1f ms %s  -  UR %.1f", mean, mean < -1 ? "early" : mean > 1 ? "late" : "", std::sqrt(var) * 10.0);
    text(buf, gx + gw - 8, gy + 4, 0.42f, theme::text, Align::Right);
    const double range = r.window50 > 0.0 ? r.window50 : 150.0;
    constexpr int kBins = 41;
    int bins[kBins] = {};
    int peak = 1;
    for (double o : r.hitOffsets) {
        int b = static_cast<int>(std::lround((o / range) * (kBins / 2)) + kBins / 2);
        if (b < 0 || b >= kBins) continue;
        peak = std::max(peak, ++bins[b]);
    }
    const float barArea = gh - 40.0f, baseY = gy + gh - 16.0f, bw = (gw - 24.0f) / kBins;
    float grow = easeOutCubic(static_cast<float>((t - 200.0) / 900.0));
    for (int b = 0; b < kBins; ++b) {
        double off = std::fabs((b - kBins / 2) * range / (kBins / 2));
        Rgba c = off <= r.window300 ? theme::great : off <= r.window100 ? theme::ok : theme::meh;
        float h = bins[b] > 0 ? std::max(2.0f, barArea * bins[b] / peak * grow) : 1.0f;
        roundRect(gx + 12 + b * bw + 0.5f, baseY - h, std::max(1.0f, bw - 1.5f), h, std::min(2.0f, bw / 2), bins[b] ? c : c.fade(0.25f));
    }
    rect(gx + gw / 2 - 0.5f, gy + 22, 1, gh - 36, Rgba(1, 1, 1, 0.5f));
    text("early", gx + 10, baseY + 1, 0.36f, theme::textDim);
    text("late", gx + gw - 10, baseY + 1, 0.36f, theme::textDim, Align::Right);
    std::snprintf(buf, sizeof(buf), "slider ticks %d/%d  ends %d/%d", s.largeTickHit, s.largeTickHit + s.largeTickMiss,
                  s.sliderTailHit, s.sliderTailHit + s.sliderTailMiss);
    textCentered(buf, 160, 178, 0.38f, theme::textDim);

    roundRect(12, kButtonY, 144, 32, 8, theme::surfaceHigh);
    textCentered("Retry (X)", 84, kButtonY + 16, 0.5f, theme::text);
    roundRect(164, kButtonY, 144, 32, 8, theme::accent);
    textCentered("Back (B)", 236, kButtonY + 16, 0.5f, theme::background);
}

} // namespace ui
