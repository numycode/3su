#include "gameplay.hpp"

#include <algorithm>
#include <cmath>

#include "curve.hpp"

namespace core {
namespace {

constexpr float kPi = 3.14159265358979f;
const Vec2 kSpinnerCenter{kPlayfieldWidth / 2.0f, kPlayfieldHeight / 2.0f};

bool isCircleLike(const HitObject& o) { return o.type != ObjectType::Spinner; }

JudgedKind nestedKind(SliderNested::Kind k) {
    switch (k) {
    case SliderNested::Kind::Tick: return JudgedKind::SliderTick;
    case SliderNested::Kind::Repeat: return JudgedKind::SliderRepeat;
    default: return JudgedKind::SliderTail;
    }
}

// HitWindows.ResultFor for OsuHitWindows.
HitResult resultFor(const DifficultyAttributes& d, double offset) {
    double a = std::fabs(offset);
    if (a <= d.window300) return HitResult::Great;
    if (a <= d.window100) return HitResult::Ok;
    if (a <= d.window50) return HitResult::Meh;
    if (a <= d.missWindow) return HitResult::Miss;
    return HitResult::None;
}

} // namespace

// ---- SpinnerSpinHistory -----------------------------------------------------

void SpinHistory::reportDelta(double, float delta) {
    // Rewind support from lazer is not needed: time only moves forward here.
    if (delta == 0.0f) return;
    totalAccumulatedRotation_ += delta;
    float current = totalAccumulatedRotation_ - totalAccumulatedRotationAtLastCompletion_;
    currentSpinMaxRotation_ = std::max(currentSpinMaxRotation_, std::fabs(current));
    while (currentSpinMaxRotation_ >= 360.0f) {
        int direction = current > 0 ? 1 : (current < 0 ? -1 : 0);
        ++completedSpins_;
        totalAccumulatedRotationAtLastCompletion_ += static_cast<float>(direction) * 360.0f;
        current = totalAccumulatedRotation_ - totalAccumulatedRotationAtLastCompletion_;
        currentSpinMaxRotation_ = std::fabs(current);
    }
}

// ---- Path helpers -----------------------------------------------------------

float sliderPathProgress(const HitObject& o, double time) {
    if (o.spanDuration <= 0.0) return 0.0f;
    double elapsed = (time - o.time) / o.spanDuration;
    if (elapsed <= 0.0) return 0.0f;
    if (elapsed >= o.slides) return (o.slides % 2 == 0) ? 0.0f : 1.0f;
    int span = static_cast<int>(elapsed);
    double p = elapsed - span;
    if (span & 1) p = 1.0 - p;
    return static_cast<float>(p);
}

Vec2 sliderBallPosition(const HitObject& o, double time) {
    return pathPositionAt(o.path, o.pathLength, sliderPathProgress(o, time));
}

int maxComboOf(const Beatmap& map) {
    int combo = 0;
    for (const auto& o : map.objects) {
        if (o.type == ObjectType::Slider) combo += 1 + static_cast<int>(o.nested.size());
        else combo += 1;
    }
    return combo;
}

std::vector<JudgementResult> simulatePerfectPlay(const Beatmap& map) {
    std::vector<JudgementResult> out;
    for (size_t i = 0; i < map.objects.size(); ++i) {
        const HitObject& o = map.objects[i];
        auto push = [&](JudgedKind kind, double time, bool top) {
            JudgementResult r;
            r.kind = kind;
            r.type = maxResultFor(kind);
            r.objectIndex = static_cast<int>(i);
            r.time = time;
            r.newCombo = top && o.newCombo;
            r.lastInCombo = top && o.lastInCombo;
            out.push_back(r);
        };
        switch (o.type) {
        case ObjectType::Circle: push(JudgedKind::Circle, o.time, true); break;
        case ObjectType::Slider:
            push(JudgedKind::SliderHead, o.time, false);
            for (const auto& n : o.nested) push(nestedKind(n.kind), n.time, false);
            push(JudgedKind::Slider, o.endTime, true);
            break;
        case ObjectType::Spinner: {
            int total = o.maximumBonusSpins + o.spinsRequired + kBonusSpinsGap;
            for (int k = 0; k < total; ++k) {
                double t = o.time + static_cast<float>(k + 1) / static_cast<float>(total) * (o.endTime - o.time);
                push(k < o.spinsRequired + kBonusSpinsGap ? JudgedKind::SpinnerTick : JudgedKind::SpinnerBonusTick, t, false);
            }
            push(JudgedKind::Spinner, o.endTime, true);
            break;
        }
        }
    }
    return out;
}

// ---- Gameplay -----------------------------------------------------------------

void Gameplay::load(const Beatmap& map, const GameplayOptions& options) {
    map_ = &map;
    diff_ = computeDifficulty(map);
    states_.assign(map.objects.size(), ObjectState{});
    hitEvents_.clear();
    results_.clear();
    state_ = ScoreState{};
    mods_ = options.mods;
    livesLeft_ = mods_.extraLives();
    std::vector<JudgementResult> perfect = simulatePerfectPlay(map);
    score_.setScoreMultiplier(mods_.scoreMultiplier());
    score_.reset(perfect);
    health_.reset(map, perfect);
    firstActive_ = 0;
    time_ = -1e9;
    started_ = false;
    penDown_ = false;
    finished_ = map.objects.empty();
}

void Gameplay::handle(const GameInput& in) {
    if (!map_ || finished_) return;
    advanceTo(in.time);
    double t = time_;
    switch (in.kind) {
    case GameInput::Kind::PenDown:
        penDown_ = true;
        penPos_ = in.pos;
        // 3su: a new touch starts a fresh spinner angle, so lifting and
        // touching elsewhere does not count as rotation.
        for (size_t i = firstActive_; i < states_.size(); ++i) states_[i].hasAngle = false;
        if (!mods_.has(Mod::Relax)) tryHit(t); // Relax: clicks come from relaxStep only
        break;
    case GameInput::Kind::PenMove:
        if (penDown_) penPos_ = in.pos;
        break;
    case GameInput::Kind::PenUp:
        penDown_ = false;
        break;
    case GameInput::Kind::ButtonDown:
        // 3su: a button press while the stylus touches counts as another click.
        if (penDown_ && !mods_.has(Mod::Relax)) tryHit(t);
        break;
    case GameInput::Kind::ButtonUp:
        break;
    }
    step(t);
}

void Gameplay::update(double t) {
    if (!map_ || finished_) return;
    advanceTo(t);
}

void Gameplay::advanceTo(double t) {
    if (!started_) {
        // Start stepping before the first object appears, so a single big
        // update() still walks through every judgement.
        double first = map_->objects.empty() ? t : map_->objects.front().time - diff_.preempt - kStepMs;
        time_ = std::min(t, first);
        started_ = true;
    }
    while (time_ + kStepMs < t && !finished_) step(time_ + kStepMs);
    if (t > time_ && !finished_) step(t);
}

void Gameplay::step(double t) {
    double previous = time_;
    time_ = std::max(time_, t);
    health_.drain(previous, time_, state_);
    if (mods_.has(Mod::Relax)) relaxStep(time_);

    const auto& objs = map_->objects;
    for (size_t i = firstActive_; i < objs.size(); ++i) {
        if (objs[i].time - diff_.preempt > time_) break;
        processObject(i, time_);
    }
    while (firstActive_ < objs.size() && states_[firstActive_].finished) ++firstActive_;
    if (firstActive_ >= objs.size() || state_.failed) finished_ = true;
}

void Gameplay::applyResult(size_t index, JudgedKind kind, HitResult type, double t, double offset, Vec2 pos) {
    const HitObject& o = map_->objects[index];
    JudgementResult r;
    r.kind = kind;
    r.type = type;
    r.objectIndex = static_cast<int>(index);
    r.time = t;
    r.offset = offset;
    r.pos = pos;
    bool top = kind == JudgedKind::Circle || kind == JudgedKind::Slider || kind == JudgedKind::Spinner;
    r.newCombo = top && o.newCombo;
    r.lastInCombo = top && o.lastInCombo;

    // The result that causes a fail still counts towards score.
    score_.apply(r, state_);
    health_.apply(r, state_);
    // HealthProcessor.meetsAnyFailCondition: the default (health) condition plus mod conditions.
    bool fail = state_.failed || modFailCondition(mods_, r);
    state_.failed = false;
    if (fail) triggerFailure();
    results_.push_back(r);

    Judgement j = toJudgement(type);
    if (j != Judgement::None)
        hitEvents_.push_back(HitEvent{t, pos, j, static_cast<int>(index), offset, false});
}

// Player.onFail with IApplicableFailOverride: No Fail cancels every fail; Easy
// refills health while it has extra lives left.
void Gameplay::triggerFailure() {
    if (!mods_.canFail()) return;
    if (livesLeft_ > 0) {
        --livesLeft_;
        ++state_.livesUsed;
        state_.health = 1.0;
        return;
    }
    state_.failed = true;
}

// OsuModRelax.Update: with the stylus on the screen, hovering a circle inside
// its hit window clicks it. (3su: a stylus has no hover, so "hovering" means
// touching; holding is the touch itself.)
void Gameplay::relaxStep(double t) {
    if (!penDown_) return;
    const auto& objs = map_->objects;
    const double radiusSq = diff_.radius * diff_.radius;
    bool requiresHit = false;
    for (size_t i = firstActive_; i < objs.size(); ++i) {
        const HitObject& o = objs[i];
        if (t < o.time - kRelaxLeniency) break;
        const ObjectState& s = states_[i];
        if (o.type == ObjectType::Spinner || s.headJudged) continue;
        if (distanceSq(penPos_, o.pos) > radiusSq) continue;
        // HitWindows.CanBeHit: not past the Meh window.
        if (t - o.time <= diff_.window50) requiresHit = true;
    }
    if (requiresHit) tryHit(t);
}

void Gameplay::finishObject(size_t index, double t) {
    ObjectState& s = states_[index];
    s.finished = true;
    s.judgedAt = t;
}

bool Gameplay::inFollowArea(const HitObject& o, double t, bool expanded) const {
    if (!penDown_) return false;
    double radius = diff_.radius * (expanded ? kFollowAreaScale : 1.0);
    double duration = o.endTime - o.time;
    double progress = duration > 0 ? std::clamp((t - o.time) / duration, 0.0, 1.0) : 0.0;
    Vec2 follow = sliderBallPosition(o, o.time + progress * duration);
    return distanceSq(follow, penPos_) <= radius * radius;
}

void Gameplay::updateTracking(size_t index, double t, bool validPosition) {
    const HitObject& o = map_->objects[index];
    ObjectState& s = states_[index];
    s.tracking = (!s.finished || t <= o.endTime) && validPosition && penDown_;
}

void Gameplay::judgeSliderNested(size_t index, size_t nestedIndex, bool hit, double t) {
    const HitObject& o = map_->objects[index];
    const SliderNested& n = o.nested[nestedIndex];
    JudgedKind kind = nestedKind(n.kind);
    HitResult type = hit ? maxResultFor(kind) : minResultFor(kind);
    Vec2 pos = pathPositionAt(o.path, o.pathLength, n.progress);
    applyResult(index, kind, type, t, t - n.time, pos);
}

void Gameplay::processObject(size_t i, double t) {
    const HitObject& o = map_->objects[i];
    ObjectState& s = states_[i];
    if (s.finished) return;
    switch (o.type) {
    case ObjectType::Circle:
        // DrawableHitCircle.CheckForResult: miss once it can no longer be hit.
        if (t - o.time > diff_.window50) {
            s.headJudged = true;
            s.headTime = t;
            s.result = Judgement::Miss;
            applyResult(i, JudgedKind::Circle, HitResult::Miss, t, t - o.time, o.pos);
            finishObject(i, t);
        }
        break;
    case ObjectType::Slider: processSlider(i, t); break;
    case ObjectType::Spinner: processSpinner(i, t); break;
    }
}

void Gameplay::processSlider(size_t i, double t) {
    const HitObject& o = map_->objects[i];
    ObjectState& s = states_[i];

    if (!s.headJudged && t - o.time > diff_.window50) {
        s.headJudged = true;
        s.headHit = false;
        s.headTime = t;
        s.result = Judgement::Miss;
        applyResult(i, JudgedKind::SliderHead, HitResult::Miss, t, t - o.time, o.pos);
    }

    // SliderInputManager.Update.
    updateTracking(i, t, inFollowArea(o, t, s.tracking));

    // SliderInputManager.TryJudgeNestedObject, in nested order.
    while (s.headJudged && s.nextNested < o.nested.size()) {
        const SliderNested& n = o.nested[s.nextNested];
        double offset = t - n.time;
        if (n.kind == SliderNested::Kind::Tail) {
            if (offset < kTailLeniency) break;
            if (s.tracking) judgeSliderNested(i, s.nextNested, true, t);
            else if (offset >= 0) judgeSliderNested(i, s.nextNested, false, t);
            else break;
        } else {
            if (offset < 0) break;
            judgeSliderNested(i, s.nextNested, s.tracking, t);
        }
        ++s.nextNested;
    }

    if (s.nextNested >= o.nested.size() && s.headJudged) {
        // DrawableSlider: the slider itself resolves once its tail has.
        applyResult(i, JudgedKind::Slider, HitResult::IgnoreHit, t, 0.0, o.endPos());
        s.tracking = false;
        finishObject(i, t);
    }
}

void Gameplay::processSpinner(size_t i, double t) {
    const HitObject& o = map_->objects[i];
    ObjectState& s = states_[i];
    if (t < o.time) return;

    // SpinnerRotationTracker.Update: rotation from the pointer angle around the centre.
    bool spinnable = o.time <= t && o.endTime > t;
    s.tracking = penDown_ && spinnable; // SpinnerRotationTracker.Tracking, for drawing
    if (penDown_) {
        Vec2 d = penPos_ - kSpinnerCenter;
        float thisAngle = -std::atan2(d.x, d.y) * 180.0f / kPi;
        float delta = s.hasAngle ? thisAngle - s.lastAngle : 0.0f;
        if (delta > 180.0f) delta -= 360.0f;
        if (delta < -180.0f) delta += 360.0f;
        if (spinnable) {
            s.spin.reportDelta(t, delta);
            s.spinAngle += delta * kPi / 180.0f;
        }
        s.lastAngle = thisAngle;
        s.hasAngle = true;
    }

    // DrawableSpinner.updateBonusScore: one tick per completed spin.
    const int totalTicks = o.maximumBonusSpins + o.spinsRequired + kBonusSpinsGap;
    const int requiredForBonus = o.spinsRequired + kBonusSpinsGap;
    while (s.ticksJudged < s.spin.completedSpins() && s.ticksJudged < totalTicks) {
        JudgedKind kind = s.ticksJudged < requiredForBonus ? JudgedKind::SpinnerTick : JudgedKind::SpinnerBonusTick;
        applyResult(i, kind, maxResultFor(kind), t, 0.0, o.pos);
        ++s.ticksJudged;
    }

    if (t < o.endTime) return;

    // DrawableSpinner.CheckForResult at the end time.
    while (s.ticksJudged < totalTicks) {
        JudgedKind kind = s.ticksJudged < requiredForBonus ? JudgedKind::SpinnerTick : JudgedKind::SpinnerBonusTick;
        applyResult(i, kind, HitResult::IgnoreMiss, t, 0.0, o.pos);
        ++s.ticksJudged;
    }
    double progress = o.spinsRequired == 0 ? 1.0 : s.spin.totalRotation() / 360.0 / o.spinsRequired;
    progress = std::clamp(progress, 0.0, 1.0);
    HitResult r = HitResult::Miss;
    if (progress >= 1.0) r = HitResult::Great;
    else if (progress > 0.9) r = HitResult::Ok;
    else if (progress > 0.75) r = HitResult::Meh;
    s.result = toJudgement(r);
    applyResult(i, JudgedKind::Spinner, r, t, 0.0, o.pos);
    finishObject(i, t);
}

void Gameplay::hitHead(size_t i, HitResult r, double t) {
    const HitObject& o = map_->objects[i];
    ObjectState& s = states_[i];
    s.headJudged = true;
    s.headHit = isHit(r);
    s.headTime = t;
    s.result = toJudgement(r);
    if (o.type == ObjectType::Circle) {
        applyResult(i, JudgedKind::Circle, r, t, t - o.time, o.pos);
        finishObject(i, t);
    } else {
        applyResult(i, JudgedKind::SliderHead, r, t, t - o.time, o.pos);
        postProcessHeadJudgement(i, t);
    }
}

// SliderInputManager.PostProcessHeadJudgement: settle nested objects a late head passed.
void Gameplay::postProcessHeadJudgement(size_t i, double t) {
    const HitObject& o = map_->objects[i];
    ObjectState& s = states_[i];
    if (!s.headHit) return;
    if (!inFollowArea(o, t, true)) return;

    const double radius = diff_.radius * kFollowAreaScale;
    const double duration = o.endTime - o.time;
    bool allTicksInRange = true;
    for (size_t k = s.nextNested; k < o.nested.size(); ++k) {
        if (o.nested[k].time > t) break;
        double progress = duration > 0 ? std::clamp((o.nested[k].time - o.time) / duration, 0.0, 1.0) : 0.0;
        Vec2 p = sliderBallPosition(o, o.time + progress * duration);
        if (distanceSq(p, penPos_) > radius * radius) {
            allTicksInRange = false;
            break;
        }
    }
    while (s.nextNested < o.nested.size() && o.nested[s.nextNested].time <= t) {
        judgeSliderNested(i, s.nextNested, allTicksInRange, t);
        ++s.nextNested;
    }
    updateTracking(i, t, allTicksInRange || inFollowArea(o, t, false));
}

// A click: the front-most (earliest) hovered circle that can still be hit
// receives it, then StartTimeOrderedHitPolicy decides whether it counts.
void Gameplay::tryHit(double t) {
    const auto& objs = map_->objects;
    const double radiusSq = diff_.radius * diff_.radius;
    size_t target = objs.size();
    for (size_t i = firstActive_; i < objs.size(); ++i) {
        const HitObject& o = objs[i];
        if (o.time - diff_.preempt > t) break;
        if (!isCircleLike(o) || states_[i].headJudged) continue;
        if (distanceSq(penPos_, o.pos) <= radiusSq) {
            target = i;
            break;
        }
    }
    if (target == objs.size()) return;

    const HitObject& o = objs[target];
    HitResult result = resultFor(diff_, t - o.time);

    // StartTimeOrderedHitPolicy.CheckHittable: the last earlier circle blocks
    // while it is unjudged and its time has not come yet.
    for (size_t k = target; k-- > 0;) {
        if (!isCircleLike(objs[k]) || objs[k].time >= o.time) continue;
        if (!states_[k].headJudged && t < objs[k].time) return; // shake
        break;
    }
    if (result == HitResult::None) return; // far too early: shake

    // StartTimeOrderedHitPolicy.HandleHit: miss every earlier unjudged circle.
    for (size_t k = firstActive_; k < target; ++k) {
        if (!isCircleLike(objs[k]) || states_[k].headJudged || objs[k].time >= o.time) continue;
        hitHead(k, HitResult::Miss, t);
    }
    hitHead(target, result, t);
}

// ---- Autoplay -------------------------------------------------------------------

std::vector<GameInput> generateAutoplay(const Beatmap& map) {
    std::vector<GameInput> out;
    const auto& objs = map.objects;
    const double step = 8.0;
    for (size_t i = 0; i < objs.size(); ++i) {
        const HitObject& o = objs[i];
        double nextStart = i + 1 < objs.size() ? objs[i + 1].time : 1e18;
        double releaseLimit = nextStart - 1.0;

        switch (o.type) {
        case ObjectType::Circle:
            out.push_back({GameInput::Kind::PenDown, o.time, o.pos});
            out.push_back({GameInput::Kind::PenUp, std::min(o.time + 40.0, releaseLimit), o.pos});
            break;
        case ObjectType::Slider:
            out.push_back({GameInput::Kind::PenDown, o.time, o.pos});
            for (double t = o.time + step; t < o.endTime; t += step)
                out.push_back({GameInput::Kind::PenMove, t, sliderBallPosition(o, t)});
            out.push_back({GameInput::Kind::PenMove, o.endTime, o.endPos()});
            out.push_back({GameInput::Kind::PenUp, std::min(o.endTime + 10.0, releaseLimit), o.endPos()});
            break;
        case ObjectType::Spinner: {
            const float r = 60.0f;
            const double rps = 8.0;
            auto at = [&](double t) {
                float a = static_cast<float>((t - o.time) / 1000.0 * rps) * 2.0f * kPi;
                return Vec2{kSpinnerCenter.x + std::cos(a) * r, kSpinnerCenter.y + std::sin(a) * r};
            };
            out.push_back({GameInput::Kind::PenDown, o.time, at(o.time)});
            for (double t = o.time + step; t < o.endTime; t += step)
                out.push_back({GameInput::Kind::PenMove, t, at(t)});
            out.push_back({GameInput::Kind::PenUp, std::min(o.endTime + 10.0, releaseLimit), at(o.endTime)});
            break;
        }
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const GameInput& a, const GameInput& b) { return a.time < b.time; });
    return out;
}

} // namespace core
