#include <algorithm>
#include <cmath>
#include <cstdio>

#include "curve.hpp"
#include "gfx.hpp"
#include "background.hpp"
#include "screens.hpp"
#include "sfx.hpp"

namespace ui {
namespace {

// The 512x384 osu! playfield on the 320x240 bottom screen. 0.625 would fill
// it exactly; a little smaller keeps edge circles fully visible. Set from
// the "Playfield size" setting when a map loads.
float kScale = 0.55f;
float kOffsetX = (kBottomWidth - core::kPlayfieldWidth * kScale) / 2.0f;
float kOffsetY = (kScreenHeight - core::kPlayfieldHeight * kScale) / 2.0f;

void setPlayfieldScale(int percent) {
    kScale = std::clamp(percent, 50, 62) / 100.0f;
    kOffsetX = (kBottomWidth - core::kPlayfieldWidth * kScale) / 2.0f;
    kOffsetY = (kScreenHeight - core::kPlayfieldHeight * kScale) / 2.0f;
}
constexpr double kTicksPerMs = static_cast<double>(SYSCLOCK_ARM11) / 1000.0;
constexpr float kPi = 3.14159265358979f;

core::Vec2 toScreen(core::Vec2 p) { return {kOffsetX + p.x * kScale, kOffsetY + p.y * kScale}; }
core::Vec2 toOsu(float sx, float sy) { return {(sx - kOffsetX) / kScale, (sy - kOffsetY) / kScale}; }

double msSince(u64 tick) { return (static_cast<double>(svcGetSystemTick()) - static_cast<double>(tick)) / kTicksPerMs; }

Rgba comboColor(const core::Beatmap& m, int index) {
    const core::Color& c = m.comboColors[static_cast<size_t>(index) % m.comboColors.size()];
    return Rgba(c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, 1.0f);
}

Rgba judgementColor(core::Judgement j) {
    switch (j) {
    case core::Judgement::Great: return theme::great;
    case core::Judgement::Ok: return theme::ok;
    case core::Judgement::Meh: return theme::meh;
    default: return theme::miss;
    }
}

float clamp01(double v) { return static_cast<float>(std::clamp(v, 0.0, 1.0)); }

void drawHitCircle(core::Vec2 s, float r, Rgba combo, float alpha, int number, float scale = 1.0f) {
    float rr = r * scale;
    circle(s.x, s.y, rr * 1.04f, Rgba(0, 0, 0, 0.35f * alpha));
    circle(s.x, s.y, rr, Rgba(1, 1, 1, alpha));
    circle(s.x, s.y, rr * 0.84f, mix(scaleRgb(combo, 0.55f), combo, 0.6f).fade(alpha));
    circle(s.x, s.y, rr * 0.62f, combo.fade(alpha));
    if (number > 0) {
        char buf[12];
        std::snprintf(buf, sizeof(buf), "%d", number);
        textCentered(buf, s.x, s.y, 0.028f * rr, Rgba(1, 1, 1, alpha));
    }
}

// Slider bodies are stamped circles in opaque colours (alpha is faked by
// mixing with the background), so overlapping stamps do not band.
void drawSliderBody(const core::HitObject& o, float r, Rgba combo, float alpha, float snake) {
    if (o.path.size() < 2) return;
    const float total = o.pathLength.back() * std::clamp(snake, 0.0f, 1.0f);
    Rgba border = mix(theme::background, Rgba(1, 1, 1, 1), alpha * 0.95f);
    Rgba body = mix(theme::background, mix(theme::background, combo, 0.35f), alpha);
    // Stamps overlap enough to look smooth up to about half a radius apart, so
    // long sliders get wider spacing instead of more stamps; and never spend
    // more than a share of what is left in the frame's vertex buffer.
    const int budget = static_cast<int>(std::min<size_t>(vertexBudgetLeft() / 4, 2 * 6 * 150)) / (2 * 6);
    const int maxStamps = std::max(8, budget);
    float spacing = std::max(2.0f, r * 0.3f) / kScale; // in osu!px
    spacing = std::max(spacing, total / static_cast<float>(maxStamps));
    int count = std::min(maxStamps, static_cast<int>(total / spacing) + 1);
    for (int pass = 0; pass < 2; ++pass) {
        float radius = pass == 0 ? r : r * 0.84f;
        Rgba c = pass == 0 ? border : body;
        for (int i = 0; i <= count; ++i) {
            float d = std::min(total, spacing * static_cast<float>(i));
            core::Vec2 p = toScreen(core::pathPositionAt(o.path, o.pathLength, d / o.pathLength.back()));
            circle(p.x, p.y, radius, c);
        }
    }
}

void drawReverseArrow(core::Vec2 at, core::Vec2 towards, float r, float alpha) {
    core::Vec2 dir = (towards - at).normalized();
    core::Vec2 n{-dir.y, dir.x};
    float s = r * 0.45f;
    core::Vec2 tip = at + dir * s;
    core::Vec2 a = at - dir * (s * 0.4f) + n * s;
    core::Vec2 b = at - dir * (s * 0.4f) - n * s;
    line(a.x, a.y, tip.x, tip.y, 2.5f, Rgba(1, 1, 1, alpha));
    line(b.x, b.y, tip.x, tip.y, 2.5f, Rgba(1, 1, 1, alpha));
}

} // namespace

bool PlayScreen::load(AppContext& ctx, const platform::SongEntry& song, std::string* error) {
    song_ = &song;
    std::string text;
    if (!platform::readTextFile(song.osuPath, text)) {
        if (error) *error = "cannot read " + song.osuPath;
        return false;
    }
    if (!core::parseBeatmap(text, map_, error)) return false;
    mods_ = core::ModSet::fromBits(ctx.settings.mods);
    setPlayfieldScale(ctx.settings.playfieldScalePercent);
    core::applyMods(map_, mods_);

    ctx.music.close();
    if (ctx.audioOk) {
        std::string audioError;
        if (!ctx.music.open(song.audioPath(), &audioError)) {
            if (error) *error = audioError;
            return false;
        }
        ctx.music.setVolume(ctx.settings.musicVolume);
    }
    // DT/NC/HT: the track plays at the mod rate and the song clock follows it.
    // (DT and HT change pitch too for now: keeping pitch needs time stretching.)
    ctx.music.setRate(mods_.rate());
    clock_.setRate(mods_.rate());
    autoplay_ = mods_.has(core::Mod::Autoplay);
    platform::Sfx::get().setVolume(ctx.settings.effectVolume);
    platform::Sfx::get().setBeatmapFolder(song.folder);
    backgrounds().show(song.backgroundPath());
    bgDim_ = 0.45f; // eases from the song select dim
    restart(ctx);
    return true;
}

void PlayScreen::restart(AppContext& ctx) {
    core::GameplayOptions opt;
    opt.mods = mods_;
    game_.load(map_, opt);
    if (autoplay_) autoInputs_ = core::generateAutoplay(map_);
    autoIndex_ = 0;
    drawStart_ = 0;
    state_ = State::Playing;
    shownHealth_ = 1.0f;
    lastCombo_ = 0;
    soundedResults_ = 0;
    soundCombo_ = 0;
    cursorVisible_ = false;
    padCursor_ = {core::kPlayfieldWidth / 2.0f, core::kPlayfieldHeight / 2.0f};
    padHeld_ = 0;
    padTick_ = 0;
    stylusDown_ = false;

    const auto& d = game_.difficulty();
    startTime_ = std::min({0.0, map_.firstObjectTime() - d.preempt - 1000.0, -static_cast<double>(map_.audioLeadIn)});
    endTime_ = map_.lastObjectEndTime();
    musicStarted_ = false;
    ctx.music.setVolume(ctx.settings.musicVolume);
    if (ctx.music.isOpen()) ctx.music.setPaused(true); // silent until the clock reaches 0
    if (startTime_ >= 0.0) {
        if (ctx.music.isOpen()) ctx.music.play(0.0);
        musicStarted_ = true;
    }
    clock_.reset(startTime_);
    raw_.clear();
    ctx.input.start();
    ctx.input.drain(raw_);
    raw_.clear();
}

void PlayScreen::leave(AppContext& ctx, bool keepMusic) {
    ctx.input.stop();
    // After a clear the track keeps playing into results and song select, like lazer.
    if (!keepMusic) ctx.music.close();
}

// Hit sounds for new results, like lazer's DrawableHitObject.PlaySamples:
// circles, slider edges and spinners play their samples when hit, slider
// ticks play "slidertick", spinner bonus ticks "spinnerbonus", and losing a
// combo above 20 plays "combobreak".
void PlayScreen::playHitSounds() {
    auto& sfx = platform::Sfx::get();
    const auto& results = game_.results();
    for (; soundedResults_ < results.size(); ++soundedResults_) {
        const core::JudgementResult& r = results[soundedResults_];
        if (r.objectIndex < 0 || static_cast<size_t>(r.objectIndex) >= map_.objects.size()) continue;
        const core::HitObject& o = map_.objects[static_cast<size_t>(r.objectIndex)];
        bool hit = r.type != core::HitResult::Miss && r.type != core::HitResult::None &&
                   r.type != core::HitResult::IgnoreMiss && r.type != core::HitResult::LargeTickMiss;
        if (!hit) continue;
        float pan = static_cast<float>((o.pos.x / 512.0 - 0.5) * 0.6);
        auto playAll = [&](int edge) {
            for (const auto& req : core::hitSamples(map_, o, edge)) sfx.play(req, pan);
        };
        switch (r.kind) {
        case core::JudgedKind::Circle:
        case core::JudgedKind::Spinner: playAll(-1); break;
        case core::JudgedKind::SliderHead: playAll(0); break;
        case core::JudgedKind::SliderTail: playAll(o.slides); break;
        case core::JudgedKind::SliderRepeat: {
            int edge = o.spanDuration > 0 ? static_cast<int>(std::lround((r.time - o.time) / o.spanDuration)) : 1;
            playAll(std::clamp(edge, 1, std::max(1, o.slides - 1)));
            break;
        }
        case core::JudgedKind::SliderTick: sfx.play(core::sliderTickSample(map_, o, r.time), pan); break;
        case core::JudgedKind::SpinnerBonusTick: sfx.play("spinnerbonus", 1.0f, pan); break;
        default: break;
        }
    }
    int combo = game_.score().combo;
    if (combo == 0 && soundCombo_ > 20) sfx.play("combobreak");
    soundCombo_ = combo;
}

double PlayScreen::gameTimeAt(u64 tick, const AppContext& ctx) const {
    // The offset is real time (output latency); in song time it scales with the rate.
    return clock_.at(tick) - ctx.settings.audioOffsetMs * mods_.rate();
}

bool PlayScreen::canSkip() const { return map_.firstObjectTime() - game_.difficulty().preempt - now_ > 3000.0; }

void PlayScreen::skipIntro(AppContext& ctx) {
    double target = map_.firstObjectTime() - game_.difficulty().preempt - 1500.0;
    if (target <= now_) return;
    if (ctx.music.isOpen()) {
        ctx.music.play(std::max(0.0, target));
        musicStarted_ = true;
    }
    clock_.reset(target);
}

void PlayScreen::togglePause(AppContext& ctx, bool pause) {
    if (pause) {
        state_ = State::Paused;
        pauseChoice_ = 0;
        clock_.setPaused(true);
        if (musicStarted_) ctx.music.setPaused(true);
    } else {
        state_ = State::Playing;
        clock_.setPaused(false);
        if (musicStarted_) ctx.music.setPaused(false);
        // Drop anything pressed while the menu was open.
        raw_.clear();
        ctx.input.drain(raw_);
        raw_.clear();
    }
}

// Circle pad cursor: the stick sets the cursor's speed (with a dead zone
// and a curve for fine aim near the centre); the C-stick on New models adds
// to it. Returns the movement in osu!px for `ms` milliseconds.
core::Vec2 padVelocityStep(double ms) {
    circlePosition cp{}, cs{};
    hidCircleRead(&cp);
    hidCstickRead(&cs);
    float x = (cp.dx + cs.dx) / 150.0f, y = -(cp.dy + cs.dy) / 150.0f;
    float len = std::sqrt(x * x + y * y);
    constexpr float kDead = 0.15f, kMaxSpeed = 1100.0f; // osu!px per second at full tilt
    if (len < kDead) return {0, 0};
    float k = std::min(1.0f, (len - kDead) / (1.0f - kDead));
    float speed = kMaxSpeed * k * k * (0.6f + 0.4f * k) / len;
    return {static_cast<float>(x * speed * ms / 1000.0), static_cast<float>(y * speed * ms / 1000.0)};
}

void PlayScreen::feedInputs(AppContext& ctx) {
    raw_.clear();
    ctx.input.drain(raw_);
    const bool pad = ctx.settings.padCursor && !autoplay_;
    if (pad) {
        u64 tick = svcGetSystemTick();
        double ms = padTick_ ? std::min(50.0, (tick - padTick_) / static_cast<double>(CPU_TICKS_PER_MSEC)) : 0.0;
        padTick_ = tick;
        core::Vec2 d = padVelocityStep(ms);
        padCursor_.x = std::clamp(padCursor_.x + d.x, -32.0f, core::kPlayfieldWidth + 32.0f);
        padCursor_.y = std::clamp(padCursor_.y + d.y, -32.0f, core::kPlayfieldHeight + 32.0f);
    }
    for (const auto& r : raw_) {
        core::GameInput in;
        in.time = gameTimeAt(r.tick, ctx);
        in.pos = toOsu(r.x, r.y);
        switch (r.kind) {
        case platform::RawInput::Kind::PenDown:
            in.kind = core::GameInput::Kind::PenDown;
            stylusDown_ = true;
            break;
        case platform::RawInput::Kind::PenMove: in.kind = core::GameInput::Kind::PenMove; break;
        case platform::RawInput::Kind::PenUp:
            in.kind = core::GameInput::Kind::PenUp;
            stylusDown_ = false;
            if (pad) {
                padCursor_ = game_.penPos(); // carry on from where the stylus left
                if (padHeld_ > 0) in.kind = core::GameInput::Kind::PenMove; // a held button keeps the press
            }
            break;
        case platform::RawInput::Kind::ButtonDown:
            if (pad && !stylusDown_) {
                // First held button presses at the cursor; more buttons are extra clicks.
                in.pos = padCursor_;
                in.kind = padHeld_++ == 0 ? core::GameInput::Kind::PenDown : core::GameInput::Kind::ButtonDown;
                break;
            }
            if (!ctx.settings.buttonsClick) continue;
            in.kind = core::GameInput::Kind::ButtonDown;
            break;
        case platform::RawInput::Kind::ButtonUp:
            in.kind = core::GameInput::Kind::ButtonUp;
            if (pad && padHeld_ > 0 && --padHeld_ == 0 && !stylusDown_) {
                in.pos = padCursor_;
                in.kind = core::GameInput::Kind::PenUp;
            }
            break;
        }
        if (!autoplay_) game_.handle(in);
    }
    if (pad && !stylusDown_ && padHeld_ > 0) {
        core::GameInput move;
        move.kind = core::GameInput::Kind::PenMove;
        move.time = now_;
        move.pos = padCursor_;
        game_.handle(move);
    }
    if (pad && stylusDown_) padCursor_ = game_.penPos();
    if (autoplay_) {
        while (autoIndex_ < autoInputs_.size() && autoInputs_[autoIndex_].time <= now_) {
            const auto& in = autoInputs_[autoIndex_++];
            game_.handle(in);
            cursor_ = in.pos;
        }
        cursorVisible_ = true;
    } else if (pad) {
        cursorVisible_ = true;
        cursor_ = stylusDown_ ? game_.penPos() : padCursor_;
    } else {
        cursorVisible_ = game_.penDown();
        cursor_ = game_.penPos();
    }
}

void PlayScreen::finish(AppContext& ctx) {
    PlayResult& r = ctx.lastResult;
    r.score = game_.score();
    r.failed = game_.failed();
    r.autoplay = autoplay_;
    r.mods = mods_;
    r.maxComboPossible = core::maxComboOf(map_);
    r.hitOffsets.clear();
    for (const auto& e : game_.hitEvents()) {
        if (e.judgement != core::Judgement::Miss && e.offset != 0.0) r.hitOffsets.push_back(e.offset);
    }
}

ScreenId PlayScreen::update(AppContext& ctx, const FrameInput& in) {
    if (state_ == State::Paused) {
        if (in.down & KEY_START) togglePause(ctx, false);
        if (in.repeat & kMenuUp) pauseChoice_ = (pauseChoice_ + 2) % 3;
        if (in.repeat & kMenuDown) pauseChoice_ = (pauseChoice_ + 1) % 3;
        int choice = -1;
        if (in.down & KEY_A) choice = pauseChoice_;
        if (in.down & KEY_B) choice = 0;
        if (in.touch.down) {
            for (int i = 0; i < 3; ++i) {
                float y = 60.0f + i * 44.0f;
                if (in.touch.x >= 60 && in.touch.x <= 260 && in.touch.y >= y && in.touch.y <= y + 36) choice = i;
            }
        }
        if (choice == 0) togglePause(ctx, false);
        else if (choice == 1) restart(ctx);
        else if (choice == 2) {
            leave(ctx);
            return ScreenId::SongSelect;
        }
        return ScreenId::Play;
    }

    now_ = gameTimeAt(svcGetSystemTick(), ctx);

    if (state_ == State::Playing) {
        if (in.down & KEY_START) {
            togglePause(ctx, true);
            return ScreenId::Play;
        }
        if ((in.down & KEY_SELECT) && canSkip()) skipIntro(ctx);

        double clockNow = clock_.now();
        if (!musicStarted_ && clockNow >= 0.0) {
            if (ctx.music.isOpen()) {
                ctx.music.play(clockNow);
            }
            musicStarted_ = true;
        }
        if (musicStarted_ && ctx.audioOk && ctx.music.playing()) {
            double audioMs = ctx.music.positionMs();
            ctx.clockDriftMs = audioMs - clock_.now();
            clock_.sync(audioMs);
        }

        now_ = gameTimeAt(svcGetSystemTick(), ctx);
        feedInputs(ctx);
        game_.update(now_);
        playHitSounds();

        if (game_.failed() && mods_.restartOnFail()) {
            restart(ctx); // Perfect restarts straight away, like lazer
            return ScreenId::Play;
        }
        if (game_.failed()) {
            state_ = State::Failed;
            stateTick_ = svcGetSystemTick();
        } else if (game_.finished()) {
            state_ = State::Finished;
            stateTick_ = svcGetSystemTick();
        }
    } else if (state_ == State::Failed) {
        // Fail animation: the music slows down and fades out, like lazer's.
        double t = msSince(stateTick_);
        double k = std::min(1.0, t / 1500.0);
        ctx.music.setVolume(ctx.settings.musicVolume * static_cast<float>(1.0 - k));
        ctx.music.setRate(mods_.rate() * (1.0 - 0.75 * k));
        if (t > 1800.0) {
            finish(ctx);
            leave(ctx);
            return ScreenId::Results;
        }
    } else if (state_ == State::Finished) {
        feedInputs(ctx); // keep the cursor alive
        if (now_ > endTime_ + 1200.0 || msSince(stateTick_) > 2500.0 || (in.down & KEY_A)) {
            finish(ctx);
            leave(ctx, true);
            return ScreenId::Results;
        }
    }
    return ScreenId::Play;
}

void PlayScreen::draw(AppContext& ctx) {
    // Background dimmed like lazer's default (70%), lighter during breaks.
    bool inBreak = false;
    for (const auto& b : map_.breaks) inBreak = inBreak || (now_ >= b.start && now_ < b.end);
    float target = inBreak ? 0.4f : 0.7f;
    bgDim_ += (target - bgDim_) * 0.08f;
    beginTop(theme::background);
    drawHud(ctx);
    beginBottom(theme::background);
    backgrounds().drawBottom(std::min(0.9f, bgDim_ + 0.15f)); // the playfield needs more contrast
    drawPlayfield(ctx);
    if (state_ == State::Paused) drawPauseMenu();
}

void PlayScreen::drawPlayfield(AppContext&) {
    const auto& objs = map_.objects;
    const auto& states = game_.states();
    const auto& d = game_.difficulty();
    const float r = static_cast<float>(d.radius) * kScale;
    const double t = now_;
    const bool hidden = mods_.has(core::Mod::Hidden);

    // Playfield frame.
    rect(kOffsetX - 2, kOffsetY - 2, core::kPlayfieldWidth * kScale + 4, core::kPlayfieldHeight * kScale + 4,
         Rgba::hex(0x191a22, backgrounds().hasImage() ? 0.5f : 1.0f));

    while (drawStart_ < objs.size() && states[drawStart_].finished &&
           states[drawStart_].judgedAt + 400.0 < t)
        ++drawStart_;

    size_t end = drawStart_;
    while (end < objs.size() && objs[end].time - d.preempt <= t) ++end;

    // Draw back to front so earlier objects end up on top.
    for (size_t k = end; k-- > drawStart_;) {
        const core::HitObject& o = objs[k];
        const core::ObjectState& s = states[k];
        Rgba combo = comboColor(map_, o.comboIndex);
        double appear = o.time - d.preempt;
        float fadeIn = clamp01((t - appear) / d.fadeIn);
        // Hidden (OsuModHidden): no approach circles; circles fade out early,
        // slider bodies fade out over the slider.
        float circleAlpha = hidden ? core::hiddenAlpha(core::hiddenFadeFor(o, d.preempt, false), appear, t) : fadeIn;
        core::Vec2 sp = toScreen(o.pos);

        if (o.type == core::ObjectType::Spinner) {
            if (s.finished && t - s.judgedAt > 300.0) continue;
            float a = fadeIn * (!s.finished ? 1.0f : 1.0f - clamp01((t - s.judgedAt) / 300.0));
            core::Vec2 c = toScreen({core::kPlayfieldWidth / 2, core::kPlayfieldHeight / 2});
            float required = static_cast<float>(std::max(1, o.spinsRequired));
            float progress = std::clamp(s.rotations() / required, 0.0f, 1.0f);
            float bigR = 100.0f;
            ring(c.x, c.y, bigR, 3.0f, Rgba(1, 1, 1, 0.35f * a), 48);
            arc(c.x, c.y, bigR + 2.0f, 5.0f, -kPi / 2, progress * 2 * kPi, theme::accent.fade(a), 48);
            float time01 = clamp01((t - o.time) / (o.endTime - o.time));
            if (!hidden) ring(c.x, c.y, bigR * (1.0f - time01) + 6.0f, 2.0f, theme::accentAlt.fade(a * 0.8f), 40);
            float ang = s.spinAngle - kPi / 2;
            circle(c.x + std::cos(ang) * 40.0f, c.y + std::sin(ang) * 40.0f, 8.0f, Rgba(1, 1, 1, a));
            circle(c.x, c.y, 10.0f, (progress >= 1.0f ? theme::great : theme::accent).fade(a));
            if (t < o.time + 800.0) textCentered("SPIN!", c.x, c.y - 30.0f, 0.7f, Rgba(1, 1, 1, a));
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%.1f / %.0f", s.rotations(), required);
            textCentered(buf, c.x, c.y + 40.0f, 0.5f, theme::textDim.fade(a));
            continue;
        }

        if (o.type == core::ObjectType::Slider) {
            float alpha = hidden ? core::hiddenAlpha(core::hiddenFadeFor(o, d.preempt, true), appear, t) : fadeIn;
            if (s.finished) alpha *= 1.0f - clamp01((t - s.judgedAt) / 200.0);
            if (s.finished && t - s.judgedAt > 200.0) continue;
            float snake = clamp01((t - appear) / (d.preempt / 3.0));
            if (alpha > 0.0f) drawSliderBody(o, r, combo, alpha, snake);

            // Ticks still to come in the current span.
            for (const auto& tick : o.ticks) {
                if (tick.time <= t) continue;
                if (tick.time > o.time + o.spanDuration * (std::max(0.0, std::floor((t - o.time) / o.spanDuration)) + 1))
                    continue;
                core::Vec2 tp = toScreen(core::pathPositionAt(o.path, o.pathLength, tick.progress));
                circle(tp.x, tp.y, r * 0.14f, Rgba(1, 1, 1, alpha));
            }

            // Reverse arrows.
            int span = t < o.time ? 0 : static_cast<int>((t - o.time) / std::max(1.0, o.spanDuration));
            if (span < o.slides - 1 && o.path.size() >= 2) {
                bool atEnd = (span % 2) == 0;
                core::Vec2 at = atEnd ? o.path.back() : o.path.front();
                core::Vec2 towards = atEnd ? o.path[o.path.size() - 2] : o.path[1];
                drawReverseArrow(toScreen(at), toScreen(towards), r, alpha);
            }

            // Ball and follow circle while active.
            if (t >= o.time && t <= o.endTime && !s.finished) {
                core::Vec2 ball = toScreen(core::sliderBallPosition(o, t));
                if (s.tracking) ring(ball.x, ball.y, r * 2.0f, 2.5f, combo.withAlpha(0.8f), 40);
                circle(ball.x, ball.y, r * 0.8f, Rgba(1, 1, 1, 1));
                circle(ball.x, ball.y, r * 0.66f, combo);
            }

            // Head circle until it is hit or missed.
            if (!s.headJudged) {
                drawHitCircle(sp, r, combo, circleAlpha, o.comboNumber);
                float approach = 1.0f + 3.0f * (1.0f - clamp01((t - appear) / d.preempt));
                if (!hidden) ring(sp.x, sp.y, r * approach, 2.0f, combo.fade(fadeIn), 40);
            } else if (s.headHit && t - s.headTime < 200.0) {
                float k = clamp01((t - s.headTime) / 200.0);
                drawHitCircle(sp, r, combo, 1.0f - k, 0, 1.0f + 0.4f * k);
            }
            continue;
        }

        // Circle.
        if (s.result == core::Judgement::None) {
            drawHitCircle(sp, r, combo, circleAlpha, o.comboNumber);
            float approach = 1.0f + 3.0f * (1.0f - clamp01((t - appear) / d.preempt));
            if (!hidden) ring(sp.x, sp.y, r * approach, 2.0f, combo.fade(fadeIn), 40);
        } else if (s.result != core::Judgement::Miss) {
            float k = clamp01((t - s.judgedAt) / 200.0);
            if (k < 1.0f) drawHitCircle(sp, r, combo, 1.0f - k, 0, 1.0f + 0.4f * k);
        } else {
            float k = clamp01((t - s.judgedAt) / 150.0);
            if (k < 1.0f) drawHitCircle(sp, r, mix(combo, theme::miss, 0.6f), 0.6f * (1.0f - k), o.comboNumber);
        }
    }

    // Judgement popups (Great is implied, so only the others show).
    const auto& events = game_.hitEvents();
    for (size_t i = events.size(); i-- > 0;) {
        const auto& e = events[i];
        double age = t - e.time;
        if (age > 600.0) break;
        if (age < 0.0 || e.judgement == core::Judgement::Great) continue;
        float k = clamp01(age / 600.0);
        core::Vec2 p = toScreen(e.pos);
        float scale = 0.55f + 0.1f * std::min(1.0f, k * 4.0f);
        textCentered(core::judgementName(e.judgement), p.x, p.y - k * 6.0f, scale,
                     judgementColor(e.judgement).fade(1.0f - k * k));
    }

    if (cursorVisible_) {
        core::Vec2 c = toScreen(cursor_);
        ring(c.x, c.y, 7.0f, 2.0f, Rgba(1, 1, 1, 0.9f), 20);
        circle(c.x, c.y, 2.5f, theme::accent);
    }

    if (state_ == State::Playing && canSkip()) {
        roundRect(236, 206, 78, 26, 6, theme::accent.withAlpha(0.9f));
        textCentered("Skip (SELECT)", 275, 219, 0.4f, Rgba(1, 1, 1, 1));
    }
}

void PlayScreen::drawHud(AppContext& ctx) {
    rectGradientV(0, 0, kTopWidth, kScreenHeight, theme::backgroundTop, theme::background);
    backgrounds().drawTop(bgDim_);
    const core::ScoreState& s = game_.score();

    // Health bar (hidden with No Fail unless the setting keeps it, like lazer).
    shownHealth_ += (static_cast<float>(s.health) - shownHealth_) * 0.2f;
    if (mods_.canFail() || ctx.settings.showHealthWhenNoFail) {
        roundRect(12, 12, 180, 8, 4, theme::surfaceHigh);
        Rgba hpColor = shownHealth_ < 0.25f ? theme::miss : theme::accent;
        if (shownHealth_ > 0.01f) roundRect(12, 12, 180 * shownHealth_, 8, 4, hpColor);
    }

    // Song info.
    std::string info = song_ ? (song_->meta.artist + " - " + song_->meta.title + " [" + song_->meta.version + "]") : "";
    text(ellipsize(info, 0.42f, 200.0f), 12, 26, 0.42f, theme::textDim);

    // Score and accuracy.
    text(formatScore(s.score), 388, 4, 0.95f, theme::text, Align::Right);
    text(formatPercent(s.accuracy), 388, 36, 0.6f, theme::text, Align::Right);

    // Combo with a small pulse on increase.
    if (s.combo > lastCombo_) comboPulse_ = now_;
    lastCombo_ = s.combo;
    float pulse = 1.0f + 0.15f * (1.0f - clamp01((now_ - comboPulse_) / 120.0));
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%dx", s.combo);
    text(buf, 12, 186 - 10.0f * (pulse - 1.0f), 1.1f * pulse, theme::text);

    // Judgement counts.
    const struct {
        const char* name;
        int count;
        Rgba color;
    } rows[] = {{"Great", s.great, theme::great}, {"Ok", s.ok, theme::ok}, {"Meh", s.meh, theme::meh}, {"Miss", s.miss, theme::miss}};
    for (int i = 0; i < 4 && ctx.settings.showJudgementCounts; ++i) {
        float y = 70.0f + i * 20.0f;
        text(rows[i].name, 330, y, 0.45f, rows[i].color, Align::Right);
        std::snprintf(buf, sizeof(buf), "%d", rows[i].count);
        text(buf, 388, y, 0.45f, theme::text, Align::Right);
    }

    // Hit error meter.
    const auto& d = game_.difficulty();
    if (ctx.settings.showHitErrorMeter) {
    const float cx = 200.0f, cy = 214.0f, half = 70.0f;
    float pxPerMs = half / static_cast<float>(d.window50);
    rect(cx - half, cy - 2, half * 2, 4, theme::meh.withAlpha(0.5f));
    rect(cx - d.window100 * pxPerMs, cy - 2, d.window100 * pxPerMs * 2, 4, theme::ok.withAlpha(0.6f));
    rect(cx - d.window300 * pxPerMs, cy - 2, d.window300 * pxPerMs * 2, 4, theme::great.withAlpha(0.7f));
    rect(cx - 1, cy - 7, 2, 14, Rgba(1, 1, 1, 0.9f));
    const auto& events = game_.hitEvents();
    int shown = 0;
    for (size_t i = events.size(); i-- > 0 && shown < 24;) {
        const auto& e = events[i];
        if (e.offset == 0.0 || e.judgement == core::Judgement::Miss) continue;
        double age = now_ - e.time;
        if (age > 6000.0) break;
        float x = cx + std::clamp(static_cast<float>(e.offset) * pxPerMs, -half, half);
        rect(x - 1, cy - 6, 2, 12, judgementColor(e.judgement).fade(1.0f - clamp01(age / 6000.0)));
        ++shown;
    }
    }

    // Progress.
    double first = map_.firstObjectTime();
    float progress = clamp01((now_ - first) / std::max(1.0, endTime_ - first));
    rect(0, 236, kTopWidth, 4, theme::surfaceHigh);
    rect(0, 236, kTopWidth * progress, 4, now_ < first ? theme::accentAlt : theme::accent);
    text(formatTime(now_ - first) + " / " + formatTime(endTime_ - first), 388, 216, 0.4f, theme::textDim, Align::Right);

    // Mods, and Easy's extra lives.
    float mx = drawModTags(mods_, 12.0f, 46.0f);
    if (mods_.extraLives() > 0) {
        std::snprintf(buf, sizeof(buf), "lives %d", game_.livesLeft());
        text(buf, mx + 2, 46, 0.42f, theme::textDim);
    }

    if (!ctx.audioOk) text("No audio: sdmc:/3ds/dspfirm.cdc missing", 12, 66, 0.4f, theme::meh);

    if (state_ == State::Failed) {
        float k = clamp01(msSince(stateTick_) / 400.0);
        rect(0, 0, kTopWidth, kScreenHeight, Rgba(0, 0, 0, 0.5f * k));
        textCentered("Failed", 200, 110, 1.4f, theme::miss.fade(k));
    } else if (state_ == State::Paused) {
        rect(0, 0, kTopWidth, kScreenHeight, Rgba(0, 0, 0, 0.6f));
        textCentered("Paused", 200, 110, 1.2f, theme::text);
    } else if (state_ == State::Finished) {
        float k = clamp01(msSince(stateTick_) / 600.0);
        textCentered("Cleared", 200, 120, 1.2f, theme::great.fade(k));
    }
}

void PlayScreen::drawPauseMenu() {
    rect(0, 0, kBottomWidth, kScreenHeight, Rgba(0, 0, 0, 0.7f));
    const char* labels[] = {"Continue", "Retry", "Quit"};
    const Rgba colors[] = {theme::great, theme::meh, theme::miss};
    for (int i = 0; i < 3; ++i) {
        float y = 60.0f + i * 44.0f;
        bool sel = i == pauseChoice_;
        roundRect(60, y, 200, 36, 8, sel ? theme::surfaceHigh : theme::surface);
        rect(60, y + 8, 4, 20, colors[i]);
        textCentered(labels[i], 160, y + 18, 0.6f, sel ? theme::text : theme::textDim);
    }
}

} // namespace ui
