#include "gameplay.hpp"

#include <algorithm>
#include <cmath>

#include "curve.hpp"

namespace core {
namespace {
constexpr float kPi = 3.14159265358979f;
constexpr float kTwoPi = 2.0f * kPi;
const Vec2 kSpinnerCenter{kPlayfieldWidth / 2.0f, kPlayfieldHeight / 2.0f};
} // namespace

float ObjectState::rotations() const { return std::fabs(spinTotal) / kTwoPi; }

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
        if (o.type == ObjectType::Slider)
            combo += 2 + static_cast<int>(o.ticks.size()) + static_cast<int>(o.repeatTimes.size());
        else
            combo += 1;
    }
    return combo;
}

void Gameplay::load(const Beatmap& map, const GameplayOptions& options) {
    map_ = &map;
    diff_ = computeDifficulty(map);
    states_.assign(map.objects.size(), ObjectState{});
    for (size_t i = 0; i < map.objects.size(); ++i) {
        const HitObject& o = map.objects[i];
        if (o.type == ObjectType::Slider)
            states_[i].partsTotal = 2 + static_cast<int>(o.ticks.size()) + static_cast<int>(o.repeatTimes.size());
    }
    hitEvents_.clear();
    score_.reset(static_cast<int>(map.objects.size()), maxComboOf(map), map.hpDrainRate);
    score_.setNoFail(options.noFail);
    firstActive_ = 0;
    time_ = -1e9;
    penDown_ = false;
    buttonsDown_ = 0;
    finished_ = false;
}

float Gameplay::followRadius(bool wasTracking) const {
    return static_cast<float>(diff_.radius) * (wasTracking ? 2.4f : 1.0f);
}

void Gameplay::handle(const GameInput& in) {
    if (!map_ || finished_) return;
    advanceTo(in.time);
    switch (in.kind) {
    case GameInput::Kind::PenDown:
        penDown_ = true;
        penPos_ = in.pos;
        tryHit(in.time);
        break;
    case GameInput::Kind::PenMove:
        if (penDown_) {
            penPos_ = in.pos;
            spin(in.time, in.pos);
        }
        break;
    case GameInput::Kind::PenUp:
        penDown_ = false;
        for (auto& s : states_) s.hasAngle = false;
        break;
    case GameInput::Kind::ButtonDown:
        // A button press while the stylus touches the screen counts as an extra click.
        ++buttonsDown_;
        if (penDown_) tryHit(in.time);
        break;
    case GameInput::Kind::ButtonUp:
        buttonsDown_ = std::max(0, buttonsDown_ - 1);
        break;
    }
}

void Gameplay::update(double t) {
    if (!map_ || finished_) return;
    advanceTo(t);
}

void Gameplay::advanceTo(double t) {
    if (t < time_) t = time_;
    time_ = t;
    const auto& objs = map_->objects;
    for (size_t i = firstActive_; i < objs.size(); ++i) {
        if (objs[i].time - diff_.preempt > t) break;
        processObject(i, t);
    }
    while (firstActive_ < objs.size() && states_[firstActive_].result != Judgement::None) ++firstActive_;
    if (firstActive_ >= objs.size() || score_.state().failed) finished_ = true;
}

void Gameplay::judge(size_t index, Judgement j, double t, Vec2 pos, double offset, bool affectsCombo) {
    ObjectState& s = states_[index];
    if (s.result != Judgement::None) return;
    s.result = j;
    s.judgedAt = t;
    score_.applyJudgement(j, affectsCombo);
    hitEvents_.push_back(HitEvent{t, pos, j, static_cast<int>(index), offset});
}

bool Gameplay::sliderTracked(const HitObject& o, ObjectState& s, double t) {
    bool tracked = false;
    if (penDown_ && t >= o.time) {
        Vec2 ball = sliderBallPosition(o, t);
        tracked = distance(ball, penPos_) <= followRadius(s.tracking);
    }
    s.tracking = tracked;
    return tracked;
}

void Gameplay::processObject(size_t i, double t) {
    const HitObject& o = map_->objects[i];
    ObjectState& s = states_[i];
    if (s.result != Judgement::None) return;

    switch (o.type) {
    case ObjectType::Circle:
        if (t > o.time + diff_.window50) judge(i, Judgement::Miss, o.time + diff_.window50, o.pos, 0.0, true);
        break;

    case ObjectType::Slider: {
        if (!s.headJudged && t > o.time + diff_.window50) {
            s.headJudged = true;
            s.headHit = false;
            s.headTime = o.time + diff_.window50;
            score_.applySliderPart(false, false);
        }
        // Ticks and repeats, in time order.
        while (true) {
            double tickTime = s.nextTick < o.ticks.size() ? o.ticks[s.nextTick].time : 1e18;
            double repTime = s.nextRepeat < o.repeatTimes.size() ? o.repeatTimes[s.nextRepeat] : 1e18;
            double next = std::min(tickTime, repTime);
            if (next > t) break;
            bool hit = sliderTracked(o, s, next);
            if (hit) ++s.partsHit;
            score_.applySliderPart(hit, false);
            if (tickTime <= repTime) ++s.nextTick;
            else ++s.nextRepeat;
        }
        if (!s.tailDone && t >= o.tailJudgeTime) {
            s.tailDone = true;
            bool hit = sliderTracked(o, s, o.tailJudgeTime);
            if (hit) ++s.partsHit;
            score_.applySliderPart(hit, true);
        }
        if (t >= o.time) sliderTracked(o, s, t);
        if (t >= o.endTime && s.tailDone) {
            int total = std::max(1, s.partsTotal);
            int hit = s.partsHit + (s.headHit ? 1 : 0);
            Judgement j = Judgement::Miss;
            if (hit == total) j = Judgement::Great;
            else if (hit * 2 >= total) j = Judgement::Ok;
            else if (hit > 0) j = Judgement::Meh;
            s.tracking = false;
            judge(i, j, o.endTime, o.endPos(), 0.0, false);
        }
        break;
    }

    case ObjectType::Spinner:
        if (t >= o.endTime) {
            double seconds = (o.endTime - o.time) / 1000.0;
            double required = std::max(1.0, seconds * diff_.spinnerRps);
            double ratio = s.rotations() / required;
            Judgement j = Judgement::Miss;
            if (ratio >= 1.0) j = Judgement::Great;
            else if (ratio >= 0.75) j = Judgement::Ok;
            else if (ratio >= 0.5) j = Judgement::Meh;
            judge(i, j, o.endTime, o.pos, 0.0, true);
        }
        break;
    }
}

void Gameplay::tryHit(double t) {
    const auto& objs = map_->objects;
    // Only the earliest object with an unjudged head can be hit (note lock).
    for (size_t i = firstActive_; i < objs.size(); ++i) {
        const HitObject& o = objs[i];
        ObjectState& s = states_[i];
        if (o.type == ObjectType::Spinner) continue;
        bool pending = o.type == ObjectType::Circle ? s.result == Judgement::None : !s.headJudged;
        if (!pending) continue;

        double offset = t - o.time;
        if (offset < -diff_.missWindow) return; // too early to matter
        if (distance(penPos_, o.pos) > diff_.radius) return;

        double a = std::fabs(offset);
        Judgement j = Judgement::Miss;
        if (a <= diff_.window300) j = Judgement::Great;
        else if (a <= diff_.window100) j = Judgement::Ok;
        else if (a <= diff_.window50) j = Judgement::Meh;

        if (o.type == ObjectType::Circle) {
            judge(i, j, t, o.pos, offset, true);
        } else {
            s.headJudged = true;
            s.headHit = j != Judgement::Miss;
            s.headTime = t;
            score_.applySliderPart(s.headHit, false);
            if (s.headHit) s.tracking = true;
        }
        return;
    }
}

void Gameplay::spin(double t, Vec2 pos) {
    const auto& objs = map_->objects;
    for (size_t i = firstActive_; i < objs.size(); ++i) {
        const HitObject& o = objs[i];
        if (o.time > t) break;
        if (o.type != ObjectType::Spinner || states_[i].result != Judgement::None) continue;
        ObjectState& s = states_[i];
        Vec2 d = pos - kSpinnerCenter;
        if (d.lengthSq() < 8.0f * 8.0f) {
            s.hasAngle = false; // too close to the centre to get a stable angle
            continue;
        }
        float angle = std::atan2(d.y, d.x);
        if (s.hasAngle) {
            float delta = angle - s.lastAngle;
            while (delta > kPi) delta -= kTwoPi;
            while (delta < -kPi) delta += kTwoPi;
            s.spinTotal += delta;
        }
        s.lastAngle = angle;
        s.hasAngle = true;
    }
}

std::vector<GameInput> generateAutoplay(const Beatmap& map) {
    std::vector<GameInput> out;
    const auto& objs = map.objects;
    const double step = 8.0;
    for (size_t i = 0; i < objs.size(); ++i) {
        const HitObject& o = objs[i];
        double nextStart = i + 1 < objs.size() ? objs[i + 1].time : 1e18;
        double releaseLimit = nextStart - 1.0;

        switch (o.type) {
        case ObjectType::Circle: {
            out.push_back({GameInput::Kind::PenDown, o.time, o.pos});
            out.push_back({GameInput::Kind::PenUp, std::min(o.time + 40.0, releaseLimit), o.pos});
            break;
        }
        case ObjectType::Slider: {
            out.push_back({GameInput::Kind::PenDown, o.time, o.pos});
            for (double t = o.time + step; t < o.endTime; t += step)
                out.push_back({GameInput::Kind::PenMove, t, sliderBallPosition(o, t)});
            out.push_back({GameInput::Kind::PenMove, o.endTime, o.endPos()});
            out.push_back({GameInput::Kind::PenUp, std::min(o.endTime + 10.0, releaseLimit), o.endPos()});
            break;
        }
        case ObjectType::Spinner: {
            const float r = 60.0f;
            const double rps = 6.0;
            auto at = [&](double t) {
                float a = static_cast<float>((t - o.time) / 1000.0 * rps) * kTwoPi;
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
